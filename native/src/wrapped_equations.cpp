#include "wrapped_equations.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <numeric>
#include <optional>

#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{

std::string equation_str(const Expr &lhs, const Expr &rhs)
{
    return str(lhs) + " = " + str(rhs);
}

void collect_even_powers(const Expr &expr, const Expr &atom, SymEngine::map_basic_basic &powers, const Expr &square)
{
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        if (SymEngine::eq(*power.get_base(), *atom) && SymEngine::is_a<SymEngine::Integer>(*power.get_exp())) {
            const auto n = SymEngine::down_cast<const SymEngine::Integer &>(*power.get_exp()).as_int();
            if (n % 2 == 0) {
                powers[expr] = SymEngine::pow(square, SymEngine::integer(n / 2));
                return;
            }
        }
    }
    for (const auto &arg : expr->get_args()) {
        collect_even_powers(arg, atom, powers, square);
    }
}

namespace
{

template <typename IsPart>
Expr without_zero_coefficients(const Expr &sum, const IsPart &is_variable)
{
    if (!SymEngine::is_a<SymEngine::Add>(*sum)) {
        return sum;
    }
    SymEngine::map_basic_basic coefficients;
    for (const auto &term : sum->get_args()) {
        Expr coefficient = SymEngine::one;
        Expr rest = SymEngine::one;
        for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
            auto &part = is_variable(factor) ? rest : coefficient;
            part = SymEngine::mul(part, factor);
        }
        const auto found = coefficients.emplace(rest, SymEngine::zero).first;
        found->second = SymEngine::add(found->second, coefficient);
    }
    Expr left = sum;
    for (const auto &[rest, coefficient] : coefficients) {
        if (!SymEngine::is_a_Number(*coefficient) && is_zero_to_100_digits(coefficient)) {
            left = SymEngine::expand(SymEngine::sub(left, SymEngine::mul(rest, coefficient)));
        }
    }
    return left;
}

} // namespace

// Without the terms in x whose coefficient is 0 but is not written as one, such
// as log(4) - 2*log(2).
Expr without_hidden_zeros(const Expr &sum, const Var &x)
{
    return without_zero_coefficients(sum, [&](const Expr &factor) { return SymEngine::has_symbol(*factor, *x); });
}

Expr without_hidden_zeros(const Expr &sum)
{
    if (SymEngine::is_a_Number(*sum)) {
        return sum;
    }
    if (SymEngine::free_symbols(*sum).empty()) {
        return is_zero_to_100_digits(sum) ? Expr(SymEngine::zero) : sum;
    }
    return without_zero_coefficients(sum, [](const Expr &factor) { return !SymEngine::free_symbols(*factor).empty(); });
}

// -2.0 as -2 when it is a zero of the polynomial, which rational_root does not
// find if its coefficients are too large.
Expr exact_root(const Expr &poly, const Var &u, const Expr &decimal)
{
    constexpr long max_denominator = 100;
    const auto value = SymEngine::eval_double(*decimal);
    for (long denominator = 1; denominator <= max_denominator && std::abs(value) < 1e6; ++denominator) {
        const auto numerator = std::round(value * static_cast<double>(denominator));
        if (std::abs(value - numerator / static_cast<double>(denominator)) < 1e-12) {
            const auto fraction = SymEngine::div(
                SymEngine::integer(static_cast<long>(numerator)), SymEngine::integer(denominator)
            );
            const auto left = SymEngine::expand(SymEngine::subs(poly, {{u, fraction}}));
            return is_zero_to_100_digits(left) ? fraction : decimal;
        }
    }
    return decimal;
}

// The real roots, as decimals when only the formula for degree 3 or 4 has
// them: it leaves cube roots that no one can read.
std::vector<Expr> readable_roots(const Expr &poly, const Var &u)
{
    auto rest = SymEngine::expand(poly);
    if (polynomial_degree(rest, u) <= 2) {
        return real_roots(rest, u);
    }
    std::vector<Expr> roots;
    if (const auto factored = factorization(rest, u)) {
        for (const auto &factor : factored->factors) {
            const auto each = real_roots(factor.base, u);
            roots.insert(roots.end(), each.begin(), each.end());
        }
        return roots;
    }

    const auto coefficients = coefficients_of(rest, u);
    std::size_t step = 0;
    for (std::size_t power = 1; power < coefficients.size(); ++power) {
        step = SymEngine::eq(*coefficients[power], *SymEngine::zero) ? step : std::gcd(step, power);
    }
    if (step > 1) {
        std::vector<Expr> of_power;
        for (std::size_t power = 0; power < coefficients.size(); power += step) {
            of_power.push_back(coefficients[power]);
        }
        const auto index = SymEngine::div(SymEngine::one, SymEngine::integer(static_cast<long>(step)));
        for (const auto &power : readable_roots(polynomial_from(of_power, u), u)) {
            const auto value = SymEngine::eval_double(*power);
            if (value >= 0) {
                roots.push_back(SymEngine::pow(power, index));
            }
            if (step % 2 == 0 ? value > 0 : value < 0) {
                roots.push_back(SymEngine::neg(SymEngine::pow(value < 0 ? SymEngine::neg(power) : power, index)));
            }
        }
        return roots;
    }

    for (auto degree = polynomial_degree(rest, u); degree > 2; --degree) {
        const auto root = rational_root(rest, u, coefficients_of(rest, u));
        if (root.is_null()) {
            break;
        }
        roots.push_back(root);
        rest = divide_by_root(rest, u, root);
    }
    auto others = roots.empty() ? decimal_roots(rest, u) : readable_roots(rest, u);
    if (roots.empty()) {
        for (auto &root : others) {
            root = exact_root(rest, u, root);
        }
    }
    roots.insert(roots.end(), others.begin(), others.end());
    return distinct_roots(roots);
}

bool is_root_of(const Expr &expr, const Var &x)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        return false;
    }
    return SymEngine::is_a<SymEngine::Abs>(*expr)
        || (SymEngine::is_a<SymEngine::Pow>(*expr)
            && SymEngine::is_a<SymEngine::Rational>(*SymEngine::down_cast<const SymEngine::Pow &>(*expr).get_exp()));
}

namespace
{

// Not for 2**(-x), which is never 1/0.
bool has_denominator(const Expr &expr, const Var &x)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        return false;
    }
    const auto args = expr->get_args();
    const bool is_power = SymEngine::is_a<SymEngine::Pow>(*expr);
    if (is_power && SymEngine::is_a_Number(*args.back())
        && SymEngine::down_cast<const SymEngine::Number &>(*args.back()).is_negative()) {
        return true;
    }
    return (is_power || SymEngine::is_a<SymEngine::Add>(*expr) || SymEngine::is_a<SymEngine::Mul>(*expr))
        && std::any_of(args.begin(), args.end(), [&](const auto &arg) { return has_denominator(arg, x); });
}

} // namespace

std::pair<Expr, Expr> without_common_factor(const Expr &sum, const Var &x)
{
    const auto term = sum->get_args().back();
    for (auto factor : SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term}) {
        if (SymEngine::is_a<SymEngine::Pow>(*factor) && SymEngine::is_a<SymEngine::Integer>(*factor->get_args().back())) {
            factor = factor->get_args().front();
        }
        auto rest = SymEngine::expand(SymEngine::div(sum, factor));
        // 3**(x + 1)/3**(x + 1) keeps the exponent x + 1 - (x + 1).
        SymEngine::map_basic_basic constants;
        bool divides = false;
        for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*rest)) {
            const auto exponent = power->get_args().back();
            const auto simplest = SymEngine::expand(exponent);
            if (SymEngine::has_symbol(*exponent, *x) && !SymEngine::has_symbol(*simplest, *x)) {
                constants[power] = SymEngine::pow(power->get_args().front(), simplest);
            }
            // as_numer_denom does not put 2**(-x - 2) below.
            const auto slope = SymEngine::diff(simplest, x);
            divides = divides || (SymEngine::is_a_Number(*slope) && SymEngine::down_cast<const SymEngine::Number &>(*slope).is_negative());
        }
        rest = constants.empty() ? rest : rest->xreplace(constants);
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(rest, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        if (SymEngine::has_symbol(*factor, *x) && !divides && !SymEngine::has_symbol(*denominator, *x) && !has_denominator(rest, x)) {
            return {factor, rest};
        }
    }
    return {};
}

// The factors that make lhs = rhs true when one of them is 0, for a product or
// a sum with a common factor. Empty for any other equation.
std::vector<Expr> zero_factors(const Expr &lhs, const Expr &rhs, const Var &x, StepTrace *trace)
{
    Expr zero = SymEngine::sub(lhs, rhs);
    if (has_denominator(zero, x)) {
        return {};
    }
    if (SymEngine::is_a<SymEngine::Add>(*zero)) {
        zero = SymEngine::expand(zero);
    }
    std::vector<Expr> factors;
    auto product = str(zero);
    if (SymEngine::is_a<SymEngine::Add>(*zero)) {
        const auto [factor, rest] = without_common_factor(zero, x);
        if (factor.is_null()) {
            return {};
        }
        factors = {factor, rest};
        product = wrap(str(factor)) + "*" + wrap(str(rest));
    } else if (SymEngine::is_a<SymEngine::Mul>(*zero)) {
        factors = zero->get_args();
    } else if (SymEngine::is_a<SymEngine::Pow>(*zero)) {
        factors = {zero};
    }
    std::vector<Expr> bases;
    std::string each_zero;
    for (auto factor : factors) {
        if (SymEngine::is_a<SymEngine::Pow>(*factor)) {
            factor = SymEngine::down_cast<const SymEngine::Pow &>(*factor).get_base();
        }
        if (SymEngine::has_symbol(*factor, *x)) {
            bases.push_back(factor);
            each_zero += (each_zero.empty() ? "" : ", ") + str(factor) + " = 0";
        }
    }
    if (trace != nullptr && !bases.empty()) {
        auto current = equation_str(lhs, rhs);
        const auto step = [&](const std::string &rule, const std::string &after) {
            if (current != after) {
                trace->add(rule, current, after, true);
                current = after;
            }
        };
        step(SymEngine::eq(*rhs, *SymEngine::zero) ? "expand" : "move_terms", str(zero) + " = 0");
        step("common_factor", product + " = 0");
        step("zero_product", each_zero);
    }
    return bases;
}

namespace
{

bool is_exactly_zero(const Expr &value)
{
    return equivalent(value, SymEngine::zero) || is_zero_to_100_digits(value);
}

} // namespace

std::string equations_str(const Equations &equations)
{
    std::string out;
    for (const auto &[lhs, rhs] : equations) {
        out += (out.empty() ? "" : ", ") + equation_str(lhs, rhs);
    }
    return out.empty() ? "EmptySet" : out;
}

std::optional<Kernel> kernel_of(const Expr &zero_form, const SymEngine::set_basic &wrappers, const Var &x, const Var &u)
{
    const auto first = *wrappers.begin();
    if (is_root_of(first, x) && !SymEngine::is_a<SymEngine::Abs>(*first)) {
        const auto base = first->get_args().front();
        auto index = SymEngine::integer(1);
        for (const auto &root : wrappers) {
            if (!is_root_of(root, x) || SymEngine::is_a<SymEngine::Abs>(*root)
                || !SymEngine::eq(*root->get_args().front(), *base)) {
                return std::nullopt;
            }
            index = SymEngine::lcm(*index, *SymEngine::down_cast<const SymEngine::Rational &>(*root->get_args().back()).get_den());
        }
        Kernel kernel{SymEngine::pow(base, SymEngine::div(SymEngine::one, index)), {{base, SymEngine::pow(u, index)}}};
        for (const auto &root : wrappers) {
            kernel.replacements[root] = SymEngine::pow(u, SymEngine::mul(root->get_args().back(), index));
        }
        return kernel;
    }
    if (wrappers.size() == 1) {
        Kernel kernel{first, {}};
        if (SymEngine::is_a<SymEngine::Abs>(*first)) {
            // x**2 - 3*abs(x) + 2 is u**2 - 3*u + 2.
            collect_even_powers(
                zero_form, first->get_args().front(), kernel.replacements, SymEngine::pow(u, SymEngine::integer(2))
            );
        } else if (!SymEngine::is_a<SymEngine::Log>(*first)
                   && (!SymEngine::is_a<SymEngine::Pow>(*first) || SymEngine::has_symbol(*first->get_args().front(), *x))) {
            return std::nullopt;
        }
        kernel.replacements[first] = u;
        return kernel;
    }
    static const auto v = SymEngine::symbol("__mathsdk_atom");
    SymEngine::set_basic atoms;
    collect_trigonometric(zero_form, x, atoms);
    const auto atom = atoms.empty() ? Expr(x) : *atoms.begin();
    Substitution substitution;
    if (atoms.size() > 1 || !find_substitution(SymEngine::subs(zero_form, {{atom, v}}), v, u, substitution)) {
        return std::nullopt;
    }
    Kernel kernel{SymEngine::subs(substitution.defined_as, {{v, atom}}), {}};
    for (const auto &[power, in_u] : substitution.replacements) {
        kernel.replacements[SymEngine::subs(power, {{v, atom}})] = in_u;
    }
    return kernel;
}

Expr inside_absolute(const Expr &absolute)
{
    const auto inside = absolute->get_args().front();
    return starts_negative(inside) ? distributed(SymEngine::minus_one, inside) : inside;
}

namespace
{

// sqrt(a) = 3 as a = 9, abs(a) = 3 as a = 3 and a = -3, 2**a = 3 as
// a = log(3)/log(2). Empty when it has no solution.
Equations unwrapped(const Expr &kernel, const Expr &value, StepTrace *trace)
{
    const auto number = is_exactly_zero(value) ? 0 : SymEngine::eval_double(*value);
    const auto inside = kernel->get_args().front();
    Equations equations;
    std::string rule;
    std::string operand;
    if (SymEngine::is_a<SymEngine::Abs>(*kernel)) {
        rule = "remove_absolute_value";
        if (number >= 0) {
            equations.emplace_back(inside_absolute(kernel), value);
        }
        if (number > 0) {
            equations.emplace_back(inside_absolute(kernel), SymEngine::neg(value));
        }
    } else if (SymEngine::is_a<SymEngine::Log>(*kernel)) {
        rule = "remove_logarithms";
        equations.emplace_back(inside, exponential_of(value));
    } else if (SymEngine::is_a<SymEngine::Rational>(*kernel->get_args().back())) {
        const auto index = SymEngine::div(SymEngine::one, kernel->get_args().back());
        rule = "raise_both_sides";
        operand = str(index);
        if (number >= 0 || SymEngine::down_cast<const SymEngine::Integer &>(*index).as_int() % 2 != 0) {
            equations.emplace_back(inside, SymEngine::expand(SymEngine::pow(value, index)));
        }
    } else {
        rule = "equate_exponents";
        if (number > 0) {
            equations.emplace_back(kernel->get_args().back(), logarithm(value, inside));
        }
    }
    if (trace != nullptr && !equations.empty()) {
        trace->operation(rule, equation_str(kernel, value), equations_str(equations), operand);
    }
    return equations;
}

// Solves the equation for its kernel. Nothing when a solution is a decimal and
// `exact_only`: what is solved with it could not be checked to more digits.
std::optional<Equations> by_kernel(
    const Expr &lhs,
    const Expr &rhs,
    const Kernel &kernel,
    const Var &x,
    const Var &u,
    bool exact_only,
    StepTrace *trace
)
{
    const auto left = SymEngine::subs(lhs, kernel.replacements);
    const auto right = SymEngine::subs(rhs, kernel.replacements);
    const auto in_u = SymEngine::sub(left, right);
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(in_u, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    numerator = SymEngine::expand(numerator);
    if (SymEngine::has_symbol(*in_u, *x) || !SymEngine::is_polynomial(*numerator, {u})) {
        return std::nullopt;
    }
    numerator = without_hidden_zeros(numerator, u);
    if (!SymEngine::has_symbol(*numerator, *u)) {
        return std::nullopt;
    }
    std::vector<Expr> roots;
    for (const auto &root : readable_roots(numerator, u)) {
        if (!is_exactly_zero(SymEngine::subs(denominator, {{u, root}}))) {
            roots.push_back(in_school_form(polynomial_degree(numerator, u) == 1 ? SymEngine::expand(root) : root));
        }
    }
    std::vector<Expr> possible;
    std::copy_if(roots.begin(), roots.end(), std::back_inserter(possible), [&](const auto &root) {
        return !unwrapped(kernel.expr, root, nullptr).empty();
    });
    const bool has_decimals = std::any_of(possible.begin(), possible.end(), [](const auto &root) {
        return !SymEngine::atoms<SymEngine::RealDouble>(*root).empty();
    });
    if (exact_only && has_decimals) {
        return std::nullopt;
    }
    if (trace != nullptr) {
        const bool direct = solved_for(left, right, u);
        const auto listed = [&](const Expr &name, const std::vector<Expr> &values) {
            Equations equations;
            for (const auto &value : values) {
                equations.emplace_back(name, value);
            }
            return equations_str(equations);
        };
        if (!direct) {
            const auto text = ordered(left, u) + " = " + ordered(right, u);
            trace->operation("substitution", equation_str(lhs, rhs), text, u->get_name() + " = " + str(kernel.expr));
            trace_solve(text, u, in_u, roots, *trace);
        }
        if (possible.size() < roots.size()) {
            const auto name = direct ? kernel.expr : Expr(u);
            trace->add("discard_roots", listed(name, roots), listed(name, possible), true);
        }
        if (!direct && !possible.empty()) {
            trace->add("undo_substitution", listed(u, possible), listed(kernel.expr, possible), true);
        }
    }
    Equations equations;
    for (const auto &root : possible) {
        const auto each = unwrapped(kernel.expr, root, trace);
        equations.insert(equations.end(), each.begin(), each.end());
    }
    return equations;
}

// 3*2**sin(x) as log(3) + log(2)*sin(x). Null when it is not positive or has x
// outside the exponents.
Expr logarithm_of_powers(const Expr &product, const Var &x, SymEngine::set_basic &bases)
{
    Expr sum = SymEngine::zero;
    Expr constant = SymEngine::one;
    for (const auto &factor : SymEngine::is_a<SymEngine::Mul>(*product) ? product->get_args() : SymEngine::vec_basic{product}) {
        if (!SymEngine::has_symbol(*factor, *x)) {
            constant = SymEngine::mul(constant, factor);
        } else if (SymEngine::is_a<SymEngine::Pow>(*factor) && SymEngine::free_symbols(*factor->get_args().front()).empty()) {
            const auto base = factor->get_args().front();
            bases.insert(base);
            sum = SymEngine::add(sum, SymEngine::mul(factor->get_args().back(), SymEngine::log(base)));
        } else {
            return Expr();
        }
    }
    return SymEngine::eval_double(*constant) > 0 ? SymEngine::add(sum, SymEngine::log(constant)) : Expr();
}

void collect_roots(const Expr &expr, const Var &x, SymEngine::set_basic &roots)
{
    if (is_root_of(expr, x)) {
        roots.insert(expr);
    } else if (SymEngine::is_a<SymEngine::Add>(*expr) || SymEngine::is_a<SymEngine::Mul>(*expr)
               || SymEngine::is_a<SymEngine::Pow>(*expr)) {
        for (const auto &arg : expr->get_args()) {
            collect_roots(arg, x, roots);
        }
    }
}

// The product of a + b*r + c*r**2 and its conjugates, which has no r, for
// r**3 = inside.
Expr product_of_conjugates(const std::vector<Expr> &by_power, const Expr &inside)
{
    const auto size = static_cast<unsigned>(by_power.size());
    SymEngine::DenseMatrix times(size, size);
    for (unsigned row = 0; row < size; ++row) {
        for (unsigned power = 0; power < size; ++power) {
            const bool wraps = row + power >= size;
            times.set(row, (row + power) % size, wraps ? SymEngine::mul(by_power[power], inside) : by_power[power]);
        }
    }
    return SymEngine::expand(SymEngine::det_berkowitz(times));
}

std::optional<IsolatedRoot> isolated(const Expr &zero, const SymEngine::set_basic &roots, const Expr &chosen)
{
    static const auto r = SymEngine::symbol("__mathsdk_root");
    const bool is_absolute = SymEngine::is_a<SymEngine::Abs>(*chosen);
    const auto inside = chosen->get_args().front();
    SymEngine::map_basic_basic hidden;
    long index = 1;
    if (is_absolute) {
        hidden[chosen] = r;
        index = 2;
    } else {
        std::vector<Expr> powers;
        for (const auto &root : roots) {
            if (SymEngine::is_a<SymEngine::Pow>(*root) && SymEngine::eq(*root->get_args().front(), *inside)) {
                const auto &exponent = SymEngine::down_cast<const SymEngine::Rational &>(*root->get_args().back());
                powers.push_back(root);
                index = std::lcm(index, static_cast<long>(exponent.get_den()->as_int()));
            }
        }
        for (const auto &root : powers) {
            hidden[root] = SymEngine::pow(r, SymEngine::mul(root->get_args().back(), SymEngine::integer(index)));
        }
    }
    const auto in_r = SymEngine::expand(SymEngine::subs(zero, hidden));
    if (!SymEngine::is_polynomial(*in_r, {r})) {
        return std::nullopt;
    }
    const auto coefficients = coefficients_of(in_r, r);
    std::vector<Expr> by_power(index, SymEngine::zero);
    for (std::size_t i = 0; i < coefficients.size(); ++i) {
        const auto times = static_cast<long>(i) / index * (is_absolute ? 2 : 1);
        auto &sum = by_power[i % index];
        sum = SymEngine::expand(
            SymEngine::add(sum, SymEngine::mul(coefficients[i], SymEngine::pow(inside, SymEngine::integer(times))))
        );
    }
    long power = 0;
    for (long i = 1; i < index; ++i) {
        if (!SymEngine::eq(*by_power[i], *SymEngine::zero)) {
            if (power != 0) {
                const auto root = SymEngine::pow(inside, SymEngine::div(SymEngine::one, SymEngine::integer(index)));
                return IsolatedRoot{SymEngine::zero, root, SymEngine::zero, inside, 0, index, by_power};
            }
            power = i;
        }
    }
    const auto exponent = SymEngine::div(SymEngine::integer(power), SymEngine::integer(index));
    const auto root = is_absolute ? chosen : SymEngine::pow(inside, exponent);
    const auto factor = power == 0 ? Expr(SymEngine::zero) : by_power[power];
    const auto rest = SymEngine::neg(by_power[0]);
    return IsolatedRoot{factor, root, rest, inside, power, index, {}};
}

} // namespace

std::optional<IsolatedRoot> easiest_root(const Expr &zero, const Var &x, bool with_conjugates)
{
    constexpr std::size_t max_roots = 4;
    constexpr std::size_t max_conjugates = 6;
    SymEngine::set_basic roots;
    collect_roots(zero, x, roots);
    if (roots.empty() || roots.size() > max_roots) {
        return std::nullopt;
    }
    // An absolute value first, because it does not raise the degree.
    const auto cost = [&](const IsolatedRoot &each) {
        return (SymEngine::is_a<SymEngine::Abs>(*each.root) ? 0 : 2) + (SymEngine::has_symbol(*each.factor, *x) ? 1 : 0)
            + 4 * each.by_power.size();
    };
    std::optional<IsolatedRoot> best;
    for (const auto &root : roots) {
        const auto each = isolated(zero, roots, root);
        const bool allowed = each && (with_conjugates || each->by_power.empty()) && each->by_power.size() <= max_conjugates;
        if (allowed && (!best || cost(*each) < cost(*best))) {
            best = each;
        }
    }
    return best;
}

namespace
{

// Leaves the equation without one of its roots or absolute values.
std::optional<Equations> without_a_root(
    const Expr &lhs,
    const Expr &rhs,
    const Var &x,
    bool with_conjugates,
    StepTrace *trace
)
{
    auto best = easiest_root(SymEngine::expand(SymEngine::sub(lhs, rhs)), x, with_conjugates);
    if (!best) {
        return std::nullopt;
    }
    auto current = equation_str(lhs, rhs);
    if (!best->by_power.empty()) {
        const Equations equations{{product_of_conjugates(best->by_power, best->inside), SymEngine::zero}};
        if (trace != nullptr) {
            trace->operation("eliminate_root", current, equations_str(equations), str(best->root));
        }
        return equations;
    }
    if (best->power == 0) {
        const Equations equations{{SymEngine::neg(best->rest), SymEngine::zero}};
        if (trace != nullptr) {
            trace->add("remove_absolute_value", current, equations_str(equations), true);
        }
        return equations;
    }
    if (!SymEngine::has_symbol(*best->factor, *x)) {
        best->rest = SymEngine::expand(SymEngine::div(best->rest, best->factor));
        best->factor = SymEngine::one;
    } else if (starts_negative(best->factor)) {
        best->rest = SymEngine::expand(SymEngine::neg(best->rest));
        best->factor = SymEngine::expand(SymEngine::neg(best->factor));
    }
    const auto alone = equation_str(SymEngine::mul(best->factor, best->root), best->rest);
    if (trace != nullptr && current != alone) {
        trace->add("isolate_root", current, alone, true);
        current = alone;
    }
    if (SymEngine::is_a<SymEngine::Abs>(*best->root)) {
        // abs(a) = 2*abs(b) is a = 2*b or a = -2*b.
        for (const auto &other : SymEngine::atoms<SymEngine::Abs>(*best->rest)) {
            const auto times = SymEngine::expand(SymEngine::div(best->rest, other));
            if (!SymEngine::has_symbol(*times, *x)) {
                best->rest = SymEngine::expand(SymEngine::mul(times, inside_absolute(other)));
                break;
            }
        }
        const auto left = SymEngine::mul(best->factor, inside_absolute(best->root));
        Equations equations{{left, best->rest}};
        if (!SymEngine::eq(*best->rest, *SymEngine::zero)) {
            equations.emplace_back(left, SymEngine::expand(SymEngine::neg(best->rest)));
        }
        if (trace != nullptr) {
            trace->add("remove_absolute_value", current, equations_str(equations), true);
        }
        return equations;
    }
    const auto index = SymEngine::integer(best->index);
    const Equations equations{{
        SymEngine::mul(
            SymEngine::pow(best->factor, index), SymEngine::pow(best->inside, SymEngine::integer(best->power))
        ),
        SymEngine::pow(best->rest, index),
    }};
    if (trace != nullptr) {
        trace->operation("raise_both_sides", current, equations_str(equations), str(index));
    }
    return equations;
}

// What the roots and the logarithms of the equation need to be real.
void collect_domain(const Expr &expr, const Var &x, std::string &roots, std::string &logarithms)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        return;
    }
    const auto args = expr->get_args();
    const auto add = [&](std::string &all, const std::string &relation) {
        const auto one = str(args.front()) + relation;
        if ((", " + all + ", ").find(", " + one + ", ") == std::string::npos) {
            all += (all.empty() ? "" : ", ") + one;
        }
    };
    if (SymEngine::is_a<SymEngine::Log>(*expr)) {
        add(logarithms, " > 0");
    } else if (is_root_of(expr, x) && !SymEngine::is_a<SymEngine::Abs>(*expr)) {
        const auto &exponent = SymEngine::down_cast<const SymEngine::Rational &>(*args.back());
        const bool always = SymEngine::is_a<SymEngine::Abs>(*args.front()) && !exponent.is_negative();
        if (exponent.get_den()->as_integer_class() % 2 == 0 && !always) {
            add(roots, exponent.is_negative() ? " > 0" : " >= 0");
        }
    }
    for (const auto &arg : args) {
        collect_domain(arg, x, roots, logarithms);
    }
}

} // namespace

void trace_real_domain(
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace &trace
)
{
    std::string restriction;
    for (const auto &each : SymEngine::set_basic(denominators.begin(), denominators.end())) {
        if (SymEngine::has_symbol(*each, *x)) {
            restriction += (restriction.empty() ? "" : ", ") + str(each) + " != 0";
        }
    }
    std::string roots;
    std::string logarithms;
    collect_domain(SymEngine::sub(lhs, rhs), x, roots, logarithms);
    for (const auto &[rule, domain] : {
             std::pair{"domain_restriction", restriction},
             std::pair{"domain_restriction", logarithms},
             std::pair{"root_domain", roots},
         }) {
        if (!domain.empty()) {
            trace.add(rule, equation_str(lhs, rhs), domain, true);
        }
    }
}

// 2**a = 3*2**b by its exponents, or by the logarithms of both sides when the
// bases are not the same one.
std::optional<Equations> equal_powers(
    const Expr &lhs,
    const Expr &rhs,
    const SymEngine::set_basic &wrappers,
    const Var &x,
    bool prefers_kernel,
    StepTrace *trace
)
{
    static const auto u = SymEngine::symbol("__mathsdk_kernel");
    const auto zero_form = SymEngine::sub(lhs, rhs);
    const auto expanded = SymEngine::expand(zero_form);
    if (!SymEngine::is_a<SymEngine::Add>(*expanded) || expanded->get_args().size() != 2
        || (prefers_kernel && kernel_of(zero_form, wrappers, x, u))) {
        return std::nullopt;
    }
    for (const auto &positive : expanded->get_args()) {
        SymEngine::set_basic bases;
        auto left = logarithm_of_powers(positive, x, bases);
        auto right = logarithm_of_powers(SymEngine::expand(SymEngine::sub(positive, expanded)), x, bases);
        if (left.is_null() || right.is_null()) {
            continue;
        }
        const bool shared = bases.size() == 1;
        if (shared) {
            const auto base = SymEngine::log(*bases.begin());
            left = SymEngine::expand(SymEngine::div(left, base));
            right = SymEngine::expand(SymEngine::div(right, base));
        }
        if (trace != nullptr) {
            trace->add(
                shared ? "equate_exponents" : "logarithm_both_sides",
                equation_str(lhs, rhs),
                equation_str(left, right),
                true
            );
        }
        return Equations{{left, right}};
    }
    return std::nullopt;
}

std::optional<std::pair<Expr, Expr>> without_denominators(const Expr &zero_form, const Var &x)
{
    // As they are typed, because sqrt(2*(x + 1)/x) is not sqrt(2 + 2/x) here.
    SymEngine::set_basic wrappers;
    collect_wrappers(zero_form, x, wrappers);
    // sqrt(x/(x + 1)) is not sqrt(x)/sqrt(x + 1) when both are negative, so the
    // roots are hidden from as_numer_denom.
    SymEngine::map_basic_basic hidden;
    SymEngine::map_basic_basic shown;
    for (const auto &root : wrappers) {
        if (is_root_of(root, x)) {
            const auto name = SymEngine::symbol("__mathsdk_root_" + std::to_string(hidden.size()));
            const bool below = SymEngine::is_a<SymEngine::Pow>(*root)
                && SymEngine::down_cast<const SymEngine::Number &>(*root->get_args().back()).is_negative();
            hidden[root] = below ? SymEngine::div(SymEngine::one, name) : Expr(name);
            shown[name] = below ? SymEngine::div(SymEngine::one, root) : root;
        }
    }
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(
        SymEngine::subs(zero_form, hidden), SymEngine::outArg(numerator), SymEngine::outArg(denominator)
    );
    denominator = SymEngine::subs(denominator, shown);
    if (!SymEngine::has_symbol(*denominator, *x)) {
        return std::nullopt;
    }
    return std::pair{SymEngine::expand(SymEngine::subs(numerator, shown)), denominator};
}

std::optional<Equations> simpler_equations(
    const Expr &lhs,
    const Expr &rhs,
    const SymEngine::set_basic &wrappers,
    std::vector<Expr> &denominators,
    const Var &x,
    bool exact_only,
    StepTrace *trace
)
{
    const auto zero_form = SymEngine::sub(lhs, rhs);
    if (const auto simpler = without_logarithms(zero_form, x)) {
        if (trace != nullptr) {
            trace->add("remove_logarithms", equation_str(lhs, rhs), equation_str(simpler->left, simpler->right), true);
        }
        return Equations{{simpler->left, simpler->right}};
    }

    const auto u = SymEngine::symbol(x->get_name() == "u" ? "t" : "u");
    if (const auto kernel = kernel_of(zero_form, wrappers, x, u)) {
        if (const auto equations = by_kernel(lhs, rhs, *kernel, x, u, exact_only, trace)) {
            return equations;
        }
    }

    if (const auto cleared = without_denominators(zero_form, x)) {
        if (trace != nullptr) {
            trace->add("clear_denominators", equation_str(lhs, rhs), str(cleared->first) + " = 0", true);
        }
        denominators.push_back(cleared->second);
        return Equations{{cleared->first, SymEngine::zero}};
    }
    return without_a_root(lhs, rhs, x, exact_only, trace);
}

} // namespace mathsdk
