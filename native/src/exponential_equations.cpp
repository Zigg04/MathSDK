#include "steps.h"

#include <algorithm>
#include <cmath>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

bool is_rational_number(const Expr &value)
{
    return SymEngine::is_a<SymEngine::Integer>(*value) || SymEngine::is_a<SymEngine::Rational>(*value);
}

SymEngine::vec_basic terms_of(const Expr &sum)
{
    return SymEngine::is_a<SymEngine::Add>(*sum) ? sum->get_args() : SymEngine::vec_basic{sum};
}

bool root_and_power(const Expr &base, Expr &root, Expr &power)
{
    if (SymEngine::eq(*base, *SymEngine::E)) {
        root = base;
        power = SymEngine::one;
        return true;
    }
    if (SymEngine::is_a<SymEngine::Integer>(*base)) {
        if (SymEngine::down_cast<const SymEngine::Integer &>(*base).as_integer_class() < 2) {
            return false;
        }
        long long smallest = 0;
        int exponent = 0;
        if (perfect_power(base, smallest, exponent)) {
            root = SymEngine::integer(smallest);
            power = SymEngine::integer(exponent);
        } else {
            root = base;
            power = SymEngine::one;
        }
        return true;
    }
    if (SymEngine::is_a<SymEngine::Rational>(*base)) {
        const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(*base);
        Expr inner;
        if (!SymEngine::eq(*fraction.get_num(), *SymEngine::one) || !root_and_power(fraction.get_den(), root, inner)) {
            return false;
        }
        power = SymEngine::neg(inner);
        return true;
    }
    if (SymEngine::is_a<SymEngine::Pow>(*base)) {
        const auto &inner_power = SymEngine::down_cast<const SymEngine::Pow &>(*base);
        Expr inner;
        if (!is_rational_number(inner_power.get_exp()) || !root_and_power(inner_power.get_base(), root, inner)) {
            return false;
        }
        power = SymEngine::mul(inner, inner_power.get_exp());
        return true;
    }
    return false;
}

void collect_powers(const Expr &expr, const Var &x, SymEngine::set_basic &powers)
{
    if (SymEngine::is_a<SymEngine::Pow>(*expr)
        && SymEngine::has_symbol(*SymEngine::down_cast<const SymEngine::Pow &>(*expr).get_exp(), *x)) {
        powers.insert(expr);
        return;
    }
    for (const auto &arg : expr->get_args()) {
        collect_powers(arg, x, powers);
    }
}

} // namespace

// SymEngine leaves log(8)/log(2) as it is, so 2**x = 8 would not give x = 3.
Expr logarithm(const Expr &value, const Expr &base)
{
    if (SymEngine::eq(*base, *SymEngine::E)) {
        return SymEngine::log(value);
    }
    const double estimate = std::log(SymEngine::eval_double(*value)) / std::log(SymEngine::eval_double(*base));
    for (long denominator = 1; denominator <= 12; ++denominator) {
        const double scaled = estimate * static_cast<double>(denominator);
        if (std::abs(scaled) < 1e9 && std::abs(scaled - std::round(scaled)) < 1e-9) {
            const auto exponent = SymEngine::Rational::from_two_ints(
                static_cast<long>(std::round(scaled)),
                denominator
            );
            if (is_zero_to_100_digits(SymEngine::sub(SymEngine::pow(base, exponent), value))) {
                return exponent;
            }
            break;
        }
    }
    return SymEngine::div(SymEngine::log(value), SymEngine::log(base));
}

namespace
{

bool positive_constant(const Expr &base)
{
    if (!SymEngine::free_symbols(*base).empty()) {
        return false;
    }
    const double value = SymEngine::eval_double(*base);
    if (std::abs(value - 1) < 1e-9 && is_zero_to_100_digits(SymEngine::sub(base, SymEngine::one))) {
        throw SymEngine::NotImplementedError(str(base) + " is 1, which has no logarithm to divide by");
    }
    return value > 0;
}

} // namespace

// A single power, such as 2**(x + 1) or 2**(x**2 - 3*x), becomes t itself.
// Several powers of one base become powers of t = base**(x/q), so that
// 4**x and 2**(x + 1) are t**2 and 2*t with t = 2**x.
bool find_substitution(const Expr &f, const Var &x, const Var &t, Substitution &out)
{
    SymEngine::set_basic powers;
    collect_powers(f, x, powers);
    if (powers.empty()) {
        return false;
    }
    if (powers.size() == 1) {
        const auto &atom = *powers.begin();
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*atom);
        if (!positive_constant(power.get_base())
            || !SymEngine::is_polynomial(*power.get_exp(), SymEngine::set_basic{x})) {
            return false;
        }
        out = Substitution{atom, power.get_base(), power.get_exp(), {{atom, t}}};
        return true;
    }

    struct Rate
    {
        Expr atom;
        Expr factor;
        Expr rate;
    };
    Expr common;
    std::vector<Rate> rates;
    SymEngine::integer_class scale = 1;
    for (const auto &atom : powers) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*atom);
        Expr root;
        Expr power_of_root;
        Expr slope;
        Expr offset;
        if (!root_and_power(power.get_base(), root, power_of_root) || !linear_in(power.get_exp(), x, slope, offset)) {
            return false;
        }
        if (common.is_null()) {
            common = root;
        } else if (!SymEngine::eq(*common, *root)) {
            return false;
        }
        const auto rate = SymEngine::mul(power_of_root, slope);
        if (SymEngine::is_a<SymEngine::Rational>(*rate)) {
            const auto denominator = SymEngine::down_cast<const SymEngine::Rational &>(*rate).get_den();
            scale = SymEngine::lcm(*SymEngine::integer(scale), *denominator)->as_integer_class();
        }
        rates.push_back({atom, SymEngine::pow(root, SymEngine::mul(power_of_root, offset)), rate});
    }
    const auto q = SymEngine::integer(scale);
    out.base = common;
    out.exponent = SymEngine::div(x, q);
    out.defined_as = SymEngine::pow(common, out.exponent);
    for (const auto &each : rates) {
        out.replacements[each.atom] = SymEngine::mul(each.factor, SymEngine::pow(t, SymEngine::mul(each.rate, q)));
    }
    return true;
}

// exp(log(10)) stays as written in SymEngine; 10 is what the step shows.
Expr exponential_of(const Expr &exponent)
{
    Expr result = SymEngine::one;
    for (const auto &term : terms_of(SymEngine::expand(exponent))) {
        if (SymEngine::is_a<SymEngine::Log>(*term)) {
            result = SymEngine::mul(result, SymEngine::down_cast<const SymEngine::Log &>(*term).get_arg());
            continue;
        }
        if (SymEngine::is_a<SymEngine::Mul>(*term) && term->get_args().size() == 2) {
            const auto &args = term->get_args();
            const auto coefficient = is_rational_number(args[0]) ? args[0] : args[1];
            const auto other = is_rational_number(args[0]) ? args[1] : args[0];
            if (is_rational_number(coefficient) && SymEngine::is_a<SymEngine::Log>(*other)) {
                result = SymEngine::mul(
                    result,
                    SymEngine::pow(SymEngine::down_cast<const SymEngine::Log &>(*other).get_arg(), coefficient)
                );
                continue;
            }
        }
        result = SymEngine::mul(result, SymEngine::exp(term));
    }
    return result;
}

bool solved_for(const Expr &lhs, const Expr &rhs, const Var &x)
{
    return SymEngine::eq(*lhs, *x) && !SymEngine::has_symbol(*rhs, *x);
}

std::pair<Expr, Expr> sides(const std::string &equation)
{
    const auto equals = equation.find('=');
    const auto lhs = parse(equation.substr(0, equals));
    const Expr rhs = equals == std::string::npos ? Expr(SymEngine::zero) : parse(equation.substr(equals + 1));
    return {lhs, rhs};
}

bool linear_in(const Expr &expr, const Var &x, Expr &slope, Expr &offset)
{
    slope = SymEngine::diff(expr, x);
    if (!is_rational_number(slope) || SymEngine::eq(*slope, *SymEngine::zero)) {
        return false;
    }
    offset = SymEngine::expand(SymEngine::sub(expr, SymEngine::mul(slope, x)));
    return !SymEngine::has_symbol(*offset, *x);
}

// For t = 8**(1/5), mixed_roots gives x = 3/5 instead of log(8**(1/5))/log(2).
static bool has_high_root(const Expr &value)
{
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*value)) {
        const auto exponent = SymEngine::down_cast<const SymEngine::Pow &>(*power).get_exp();
        if (SymEngine::is_a<SymEngine::Rational>(*exponent)
            && SymEngine::down_cast<const SymEngine::Rational &>(*exponent).get_den()->as_integer_class() > 2) {
            return true;
        }
    }
    return false;
}

bool exponential_roots(
    const std::string &equation,
    const Expr &zero_form,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
)
{
    const auto t = SymEngine::symbol(x->get_name() == "t" ? "u" : "t");
    Substitution substitution;
    if (SymEngine::free_symbols(*zero_form).size() != 1 || !find_substitution(zero_form, x, t, substitution)) {
        return false;
    }
    const auto in_t = SymEngine::subs(zero_form, substitution.replacements);
    if (SymEngine::has_symbol(*in_t, *x)) {
        return false;
    }
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(in_t, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    numerator = without_hidden_zeros(SymEngine::expand(numerator), t);
    if (!SymEngine::is_polynomial(*numerator, SymEngine::set_basic{t})) {
        return false;
    }
    if (SymEngine::eq(*numerator, *SymEngine::zero)) {
        throw SymEngine::NotImplementedError("every value of " + x->get_name() + " is a solution");
    }

    std::vector<Expr> t_roots;
    std::vector<Expr> positive;
    const bool is_high_degree = polynomial_degree(numerator, t) > 4;
    for (const auto &root : polynomial_roots(numerator, t)) {
        if (equivalent(SymEngine::subs(denominator, {{t, root}}), SymEngine::zero)) {
            continue;
        }
        t_roots.push_back(root);
        double value = 0;
        if (real_root(root, value) && value > 0) {
            if (is_high_degree && has_high_root(root)) {
                throw SymEngine::NotImplementedError("the polynomial " + str(numerator) + " has no simple roots");
            }
            positive.push_back(root);
        }
    }

    roots.clear();
    std::vector<std::pair<Expr, std::vector<Expr>>> exponent_equations;
    for (const auto &root : positive) {
        const auto value = logarithm(root, substitution.base);
        const auto solved = real_roots(SymEngine::sub(substitution.exponent, value), x);
        exponent_equations.emplace_back(value, solved);
        roots.insert(roots.end(), solved.begin(), solved.end());
    }
    roots = distinct_roots(roots);

    if (trace != nullptr) {
        const auto [lhs, rhs] = sides(equation);
        const auto lhs_t = SymEngine::subs(lhs, substitution.replacements);
        const auto rhs_t = SymEngine::subs(rhs, substitution.replacements);
        const bool by_sides = !SymEngine::has_symbol(*lhs_t, *x) && !SymEngine::has_symbol(*rhs_t, *x);
        const auto in_t_text = by_sides
            ? ordered(lhs_t, t) + " = " + ordered(rhs_t, t)
            : ordered(numerator, t) + " = 0";
        trace->operation(
            "substitution",
            str(lhs) + " = " + str(rhs),
            in_t_text,
            t->get_name() + " = " + str(substitution.defined_as)
        );
        if (!by_sides || !solved_for(lhs_t, rhs_t, t)) {
            trace_solve(in_t_text, t, by_sides ? SymEngine::sub(lhs_t, rhs_t) : numerator, t_roots, *trace);
        }
        if (positive.size() < t_roots.size()) {
            trace->add("discard_roots", roots_str(t, t_roots), roots_str(t, positive), true);
        }
        for (std::size_t i = 0; i < positive.size(); ++i) {
            const auto &[value, solved] = exponent_equations[i];
            const auto exponent_equation = str(substitution.exponent) + " = " + str(value);
            trace->add(
                "equate_exponents",
                str(substitution.defined_as) + " = " + str(positive[i]),
                exponent_equation,
                true
            );
            if (!solved_for(substitution.exponent, value, x)) {
                trace_solve(exponent_equation, x, SymEngine::sub(substitution.exponent, value), solved, *trace);
            }
        }
    }
    return true;
}

std::optional<WithoutLogarithms> without_logarithms(const Expr &zero_form, const Var &x)
{
    std::vector<std::pair<Expr, Expr>> logs;
    Expr constant = SymEngine::zero;
    for (const auto &term : terms_of(SymEngine::expand(zero_form))) {
        if (!SymEngine::has_symbol(*term, *x)) {
            constant = SymEngine::add(constant, term);
            continue;
        }
        Expr coefficient = SymEngine::one;
        Expr argument;
        const auto factors = SymEngine::is_a<SymEngine::Mul>(*term) ? term->get_args() : SymEngine::vec_basic{term};
        for (const auto &factor : factors) {
            if (argument.is_null() && SymEngine::is_a<SymEngine::Log>(*factor)) {
                argument = SymEngine::down_cast<const SymEngine::Log &>(*factor).get_arg();
            } else if (SymEngine::has_symbol(*factor, *x)) {
                return std::nullopt;
            } else {
                coefficient = SymEngine::mul(coefficient, factor);
            }
        }
        if (argument.is_null() || !SymEngine::has_symbol(*argument, *x)) {
            return std::nullopt;
        }
        logs.emplace_back(coefficient, argument);
    }
    if (logs.empty()) {
        return std::nullopt;
    }

    const auto first = logs.front().first;
    SymEngine::integer_class scale = 1;
    std::vector<Expr> ratios;
    for (const auto &[coefficient, argument] : logs) {
        const auto ratio = SymEngine::div(coefficient, first);
        if (!is_rational_number(ratio)) {
            return std::nullopt;
        }
        if (SymEngine::is_a<SymEngine::Rational>(*ratio)) {
            const auto denominator = SymEngine::down_cast<const SymEngine::Rational &>(*ratio).get_den();
            scale = SymEngine::lcm(*SymEngine::integer(scale), *denominator)->as_integer_class();
        }
        ratios.push_back(ratio);
    }
    const auto q = SymEngine::integer(scale);
    Expr left = SymEngine::one;
    Expr right = exponential_of(SymEngine::mul(q, SymEngine::div(SymEngine::neg(constant), first)));
    for (std::size_t i = 0; i < logs.size(); ++i) {
        const auto power = SymEngine::mul(ratios[i], q);
        if (SymEngine::down_cast<const SymEngine::Number &>(*power).is_positive()) {
            left = SymEngine::mul(left, SymEngine::pow(logs[i].second, power));
        } else {
            right = SymEngine::mul(right, SymEngine::pow(logs[i].second, SymEngine::neg(power)));
        }
    }
    std::vector<Expr> arguments;
    for (const auto &log : logs) {
        arguments.push_back(log.second);
    }
    return WithoutLogarithms{arguments, left, right};
}

bool logarithmic_roots(
    const std::string &equation,
    const Expr &zero_form,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
)
{
    if (SymEngine::free_symbols(*zero_form).size() != 1) {
        return false;
    }
    const auto simpler = without_logarithms(zero_form, x);
    if (!simpler) {
        return false;
    }
    const auto &[arguments, left, right] = *simpler;
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(
        SymEngine::sub(left, right),
        SymEngine::outArg(numerator),
        SymEngine::outArg(denominator)
    );
    numerator = without_hidden_zeros(SymEngine::expand(numerator), x);
    if (!SymEngine::is_polynomial(*numerator, SymEngine::set_basic{x})) {
        return false;
    }
    if (SymEngine::eq(*numerator, *SymEngine::zero)) {
        throw SymEngine::NotImplementedError(
            "every value of " + x->get_name() + " where the logarithms are defined is a solution"
        );
    }

    const auto candidates = real_roots(numerator, x);
    roots.clear();
    for (const auto &root : candidates) {
        const bool defined = std::all_of(simpler->arguments.begin(), simpler->arguments.end(), [&](const auto &argument) {
            return is_defined_at({{}, {}, {argument}, {}}, x, root);
        });
        if (defined) {
            roots.push_back(root);
        }
    }

    if (trace != nullptr) {
        std::string domain;
        for (const auto &argument : arguments) {
            domain += (domain.empty() ? "" : ", ") + str(argument) + " > 0";
        }
        const auto [lhs, rhs] = sides(equation);
        const auto typed = str(lhs) + " = " + str(rhs);
        const auto without_logs = str(left) + " = " + str(right);
        trace->add("domain_restriction", typed, domain, true);
        trace->add("remove_logarithms", typed, without_logs, true);
        if (!solved_for(left, right, x)) {
            trace_solve(without_logs, x, SymEngine::sub(left, right), candidates, *trace);
        }
        if (roots.size() < candidates.size()) {
            trace->add("discard_roots", roots_str(x, candidates), roots_str(x, roots), true);
        }
    }
    return true;
}

} // namespace mathsdk
