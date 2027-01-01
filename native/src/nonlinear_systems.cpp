#include "nonlinear_systems.h"

#include <algorithm>
#include <cstdlib>
#include <map>

#include <symengine/add.h>
#include <symengine/eval_double.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

#include "parametric_equations.h"
#include "wrapped_equations.h"

namespace mathsdk
{

namespace
{

constexpr char infinitely_many[] =
    "the system has infinitely many solutions that are not one variable in terms of the other";

struct Equation
{
    Expr lhs;
    Expr rhs;

    Expr zero() const { return SymEngine::expand(SymEngine::sub(lhs, rhs)); }
    std::string str() const { return equation_str(lhs, rhs); }
    Equation at(const Expr &symbol, const Expr &value) const
    {
        const SymEngine::map_basic_basic values{{symbol, value}};
        return {
            SymEngine::expand(with_expanded_arguments(substitute_real(lhs, values))),
            SymEngine::expand(with_expanded_arguments(substitute_real(rhs, values))),
        };
    }
};

bool is_zero(const Expr &value)
{
    return SymEngine::eq(*value, *SymEngine::zero) || is_zero_to_100_digits(value);
}

double number(const Expr &value)
{
    return SymEngine::eval_double(*value);
}

// 3*x*y - 5 as 3 for x*y and -5 for 1.
SymEngine::map_basic_basic terms_of(const Expr &sum)
{
    SymEngine::map_basic_basic terms;
    for (const auto &term : SymEngine::is_a<SymEngine::Add>(*sum) ? sum->get_args() : SymEngine::vec_basic{sum}) {
        Expr coefficient = SymEngine::one;
        Expr rest = term;
        if (SymEngine::is_a_Number(*term)) {
            std::swap(coefficient, rest);
        } else if (SymEngine::is_a<SymEngine::Mul>(*term)) {
            coefficient = SymEngine::down_cast<const SymEngine::Mul &>(*term).get_coef();
            rest = SymEngine::div(term, coefficient);
        }
        terms[rest] = coefficient;
    }
    return terms;
}

Expr numerator_of(const Expr &expr)
{
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(expr, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    return SymEngine::expand(numerator);
}

// 2**(x + 1) as 2*2**x, so that it can be cancelled with another 2**x.
Expr without_shifted_exponents(const Expr &expr)
{
    if (SymEngine::is_a<SymEngine::Pow>(*expr) && !SymEngine::is_a_Number(*expr->get_args().back())) {
        const auto args = expr->get_args();
        const auto shift = terms_of(SymEngine::expand(args.back())).count(SymEngine::one) > 0
            ? terms_of(SymEngine::expand(args.back())).at(SymEngine::one)
            : Expr(SymEngine::zero);
        return SymEngine::mul(
            SymEngine::pow(args.front(), shift),
            SymEngine::pow(args.front(), SymEngine::sub(SymEngine::expand(args.back()), shift))
        );
    }
    SymEngine::map_basic_basic children;
    for (const auto &arg : expr->get_args()) {
        const auto changed = without_shifted_exponents(arg);
        if (!SymEngine::eq(*changed, *arg)) {
            children[arg] = changed;
        }
    }
    return children.empty() ? expr : SymEngine::expand(expr->xreplace(children));
}

// The first 100 digits as a fraction.
Expr hundred_digits(const Expr &value)
{
    auto text = digits_of(value, 100);
    const auto e = text.find('e');
    long exponent = e == std::string::npos ? 0 : std::stol(text.substr(e + 1));
    text = text.substr(0, e);
    if (const auto point = text.find('.'); point != std::string::npos) {
        exponent -= static_cast<long>(text.size() - point - 1);
        text.erase(point, 1);
    }
    return SymEngine::mul(
        SymEngine::integer(SymEngine::integer_class(text)),
        SymEngine::pow(SymEngine::integer(10), SymEngine::integer(exponent))
    );
}

// The fraction with a small denominator that has the same digits, or null.
Expr fraction_of(const Expr &value)
{
    const auto rounded = hundred_digits(SymEngine::add(value, SymEngine::integer(1000000)));
    if (!SymEngine::is_a<SymEngine::Rational>(*rounded)) {
        return SymEngine::sub(rounded, SymEngine::integer(1000000));
    }
    auto a = SymEngine::down_cast<const SymEngine::Rational &>(*rounded).get_num()->as_integer_class();
    auto b = SymEngine::down_cast<const SymEngine::Rational &>(*rounded).get_den()->as_integer_class();
    SymEngine::integer_class p(1);
    SymEngine::integer_class previous_p(0);
    SymEngine::integer_class q(0);
    SymEngine::integer_class previous_q(1);
    const SymEngine::integer_class largest(1000000000000);
    const SymEngine::integer_class negligible = b / largest / largest / largest;
    while (b > negligible) {
        const SymEngine::integer_class part = a / b;
        const SymEngine::integer_class rest = a % b;
        const SymEngine::integer_class next_p = part * p + previous_p;
        const SymEngine::integer_class next_q = part * q + previous_q;
        if (next_q > largest) {
            break;
        }
        previous_p = p;
        previous_q = q;
        p = next_p;
        q = next_q;
        a = b;
        b = rest;
    }
    const auto found = SymEngine::sub(
        SymEngine::div(SymEngine::integer(p), SymEngine::integer(q)), SymEngine::integer(1000000)
    );
    return is_zero_to_100_digits(SymEngine::sub(value, found)) ? found : Expr();
}

// 5/2 - sqrt(21)/2 for 2/(5 + sqrt(21)): the half sum and the half difference
// with the same expression for -sqrt(21) are fractions. Null for anything else.
Expr with_one_root(const Expr &value)
{
    const auto half = SymEngine::div(SymEngine::one, SymEngine::integer(2));
    SymEngine::set_basic roots;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*value)) {
        const auto args = power->get_args();
        if (SymEngine::is_a<SymEngine::Integer>(*args.front())) {
            roots.insert(SymEngine::pow(args.front(), half));
        } else if (!SymEngine::is_a<SymEngine::Integer>(*args.back())) {
            return Expr();
        }
    }
    if (roots.empty()) {
        return Expr();
    }
    const auto root = SymEngine::mul(SymEngine::vec_basic(roots.begin(), roots.end()));
    const auto &first = *roots.begin();
    const auto other = SymEngine::subs(value, {
        {first, SymEngine::neg(first)},
        {SymEngine::div(SymEngine::one, first), SymEngine::neg(SymEngine::div(SymEngine::one, first))},
    });
    const auto sum = fraction_of(SymEngine::div(SymEngine::add(value, other), SymEngine::integer(2)));
    const auto difference = sum.is_null() ? sum : fraction_of(
        SymEngine::div(SymEngine::sub(value, other), SymEngine::mul(SymEngine::integer(2), root))
    );
    return difference.is_null() ? difference : SymEngine::add(sum, SymEngine::mul(difference, root));
}

// How hard a number is to read: by its length, and with a root below last.
std::size_t complexity(const Expr &value)
{
    const auto powers = SymEngine::atoms<SymEngine::Pow>(*value);
    const bool divides = std::any_of(powers.begin(), powers.end(), [](const auto &power) {
        const auto args = power->get_args();
        return !SymEngine::eq(*args.front(), *SymEngine::E) && str(args.back())[0] == '-';
    });
    return str(value).size() + (divides ? 1000 : 0);
}

// sqrt(5/2 - sqrt(21)/2) for 1/sqrt(5/2 + sqrt(21)/2).
Expr tidy(const Expr &value)
{
    constexpr std::size_t short_enough = 9;
    auto best = in_school_form(SymEngine::expand(with_expanded_arguments(value)));
    if (SymEngine::is_a_Number(*best) || str(best).size() <= short_enough) {
        return best;
    }
    const auto rough = rough_value(best);
    if (!rough) {
        return best;
    }
    const auto magnitude = *rough < 0 ? SymEngine::neg(best) : best;
    const auto square = SymEngine::expand(SymEngine::pow(magnitude, SymEngine::integer(2)));
    const auto shortens = [&](const auto &form) {
        try {
            auto other = form();
            if (other.is_null()) {
                return false;
            }
            other = in_school_form(SymEngine::expand(*rough < 0 ? SymEngine::neg(other) : other));
            if (complexity(other) >= complexity(best) || !is_zero_to_100_digits(SymEngine::sub(other, best))) {
                return false;
            }
            best = other;
            return true;
        } catch (const SymEngine::SymEngineException &) {
            return false;
        }
    };
    if (!shortens([&] { return with_one_root(magnitude); })) {
        shortens([&] {
            const auto inside = with_one_root(square);
            return inside.is_null() ? inside : SymEngine::sqrt(inside);
        });
        shortens([&] { return exact_form(magnitude); });
    }
    return best;
}

// As a decimal when no one can read it.
RealPoint readable(const Expr &value)
{
    constexpr std::size_t max_length = 70;
    const auto best = tidy(value);
    return str(best).size() <= max_length ? RealPoint{best} : RealPoint{hundred_digits(best), true};
}

// The text with a value for a variable, without parentheses around a whole side.
std::string replaced_in(const Equation &equation, const Var &x, const Expr &value)
{
    std::string out;
    for (const auto &side : {equation.lhs, equation.rhs}) {
        out += out.empty() ? "" : " = ";
        out += SymEngine::eq(*side, *x) ? str(value) : replace_symbol(str(side), x->get_name(), str(value));
    }
    return out;
}

class System
{
public:
    System(const std::array<Var, 2> &unknowns, StepTrace *trace) : unknowns_(unknowns), trace_(trace) {}

    void solve(const Equation &first, const Equation &second, int depth)
    {
        constexpr int max_depth = 6;
        if (depth > max_depth) {
            throw SymEngine::NotImplementedError("the system does not reduce to one equation in one variable");
        }
        const std::array<std::pair<const Equation *, const Equation *>, 2> orders{{{&first, &second}, {&second, &first}}};
        for (const auto &[equation, other] : orders) {
            if (is_constant(*equation) && !is_zero(equation->zero())) {
                add("contradiction", equation->str(), "EmptySet");
                return;
            }
        }
        for (const auto &[equation, other] : orders) {
            if (is_constant(*equation)) {
                add("always_true", equation->str(), "0 = 0");
                curve(*other);
                return;
            }
        }
        for (const auto &[equation, other] : orders) {
            for (const int i : {0, 1}) {
                if (has(*equation, 1 - i)) {
                    continue;
                }
                const auto known = zeros(*equation, i);
                if (has(*other, i)) {
                    for (const auto &value : known) {
                        back_substitute(*other, i, value);
                    }
                } else if (!known.empty()) {
                    for (const auto &value : zeros(*other, 1 - i)) {
                        for (const auto &each : known) {
                            add_pair(i, each, value);
                        }
                    }
                }
                return;
            }
        }

        int best_cost = unreadable;
        const Equation *isolated = &first;
        int variable = 0;
        for (const auto *equation : {&first, &second}) {
            for (const int i : {0, 1}) {
                if (const auto each = cost(*equation, i, equation == &first ? second : first); each < best_cost) {
                    best_cost = each;
                    isolated = equation;
                    variable = i;
                }
            }
        }
        const auto &other = isolated == &first ? second : first;
        Expr slope;
        Expr offset;
        const bool is_ready = best_cost == 0 && linear_in(other.zero(), unknowns_[variable], slope, offset);
        if (!is_ready) {
            if (const auto combined = without_one_variable(first, second)) {
                solve(*combined, first.str().size() <= second.str().size() ? first : second, depth + 1);
                return;
            }
        }
        if (best_cost >= with_cases) {
            if (const auto combined = easier_combination(first, second, std::min(best_cost, best_cost < unreadable ? with_cases : unreadable))) {
                solve(*combined, best_cost < unreadable ? *isolated : first, depth + 1);
                return;
            }
        }
        isolate(*isolated, variable, other);
    }

    std::vector<SystemSolution> pairs;

private:
    // How hard it is to write one variable in terms of the other. From
    // `with_cases` on it takes more than one formula or a denominator.
    static constexpr int with_functions = 4;
    static constexpr int with_cases = 5;
    static constexpr int unreadable = 9;

    std::array<Var, 2> unknowns_;
    StepTrace *trace_;

    void add(const std::string &rule, const std::string &before, const std::string &after) const
    {
        if (trace_ != nullptr) {
            trace_->add(rule, before, after, true);
        }
    }

    void simplify(const std::string &rule, const std::string &before, const std::string &after) const
    {
        if (trace_ != nullptr) {
            trace_->add(rule, before, after);
        }
    }

    bool has(const Expr &expr, int i) const { return SymEngine::has_symbol(*expr, *unknowns_[i]); }
    bool has(const Equation &equation, int i) const { return has(equation.zero(), i); }
    bool is_constant(const Equation &equation) const { return !has(equation, 0) && !has(equation, 1); }

    std::string value_str(int i, const Expr &value) const { return unknowns_[i]->get_name() + " = " + str(value); }

    void add_pair(int i, const RealPoint &value, const RealPoint &other)
    {
        SystemSolution pair;
        pair[i] = value;
        pair[1 - i] = other;
        pairs.push_back(pair);
    }

    int cost(const Equation &equation, int i, const Equation &other) const
    {
        const auto &x = unknowns_[i];
        const SymEngine::set_basic both{unknowns_[0], unknowns_[1]};
        const auto zero = equation.zero();
        if (!has(zero, i)) {
            return unreadable;
        }
        Expr slope;
        Expr offset;
        if (linear_in(zero, x, slope, offset) && !has(slope, 1 - i)) {
            // y = 6 - 2**x makes 2**(x + y) = 32 harder.
            Expr other_slope;
            Expr other_offset;
            if (!SymEngine::is_polynomial(*zero, both) && !linear_in(other.zero(), x, other_slope, other_offset)) {
                return with_functions;
            }
            if (solved_for(equation.lhs, equation.rhs, x) || solved_for(equation.rhs, equation.lhs, x)) {
                return 0;
            }
            return SymEngine::eq(*slope, *SymEngine::one) ? 1 : SymEngine::eq(*slope, *SymEngine::minus_one) ? 2 : 3;
        }
        const auto numerator = numerator_of(zero);
        if (!SymEngine::is_polynomial(*numerator, both)) {
            return has_plain_formula(equation, i) ? with_functions - 1 : unreadable;
        }
        if (polynomial_degree(numerator, x) == 1) {
            return with_cases + 1;
        }
        return root_in_letters(numerator, x) ? with_cases : unreadable;
    }

    // Such as x = 5 - y for 2**(x + y) = 32.
    bool has_plain_formula(const Equation &equation, int i) const
    {
        try {
            const auto roots = parametric_roots(equation.str(), unknowns_[i], nullptr);
            return roots.size() == 1 && !has(roots[0].value, i) && roots[0].period.is_null() && roots[0].name.is_null()
                && SymEngine::is_polynomial(*roots[0].value, {unknowns_[1 - i]});
        } catch (const SymEngine::NotImplementedError &) {
            return false;
        }
    }

    // x + y = 5 for 5 - y = x.
    Equation standard(const Equation &equation) const
    {
        Expr constant = SymEngine::zero;
        for (const auto &[term, coefficient] : terms_of(equation.zero())) {
            if (!has(term, 0) && !has(term, 1)) {
                constant = SymEngine::add(constant, SymEngine::mul(term, coefficient));
            }
        }
        Equation result{SymEngine::sub(equation.zero(), constant), SymEngine::neg(constant)};
        if (mathsdk::str(result.lhs)[0] == '-' && !SymEngine::eq(*result.lhs, *equation.lhs)) {
            result = times(result, SymEngine::minus_one);
        }
        return result;
    }

    static Equation times(const Equation &equation, const Expr &factor)
    {
        return {
            SymEngine::expand(SymEngine::mul(equation.lhs, factor)),
            SymEngine::expand(SymEngine::mul(equation.rhs, factor)),
        };
    }

    // first*first_factor - second*second_factor, or their sum.
    struct Combination
    {
        Expr first_factor;
        Expr second_factor;
        bool adds;
        Equation result;

        std::size_t size() const
        {
            return str(first_factor).size() + str(second_factor).size() + result.str().size();
        }
    };

    // The one where a term with these coefficients is no longer there.
    static Combination cancel(const Equation &first, const Equation &second, const Expr &a, const Expr &b)
    {
        Expr p;
        Expr q;
        SymEngine::as_numer_denom(SymEngine::div(a, b), SymEngine::outArg(p), SymEngine::outArg(q));
        const bool adds = number(p) < 0;
        const auto second_factor = adds ? SymEngine::neg(p) : p;
        const auto top = times(first, q);
        const auto bottom = times(second, adds ? second_factor : SymEngine::neg(second_factor));
        return {q, second_factor, adds, {SymEngine::add(top.lhs, bottom.lhs), SymEngine::add(top.rhs, bottom.rhs)}};
    }

    void trace_combination(const Equation &first, const Equation &second, const Combination &combination) const
    {
        if (trace_ == nullptr) {
            return;
        }
        std::string both;
        for (const auto &[typed, factor] : {std::pair{&first, combination.first_factor}, std::pair{&second, combination.second_factor}}) {
            const auto ordered = standard(*typed);
            simplify("standard_form", typed->str(), ordered.str());
            const auto scaled = times(ordered, factor);
            if (!SymEngine::eq(*factor, *SymEngine::one)) {
                trace_->operation("multiply_equation", ordered.str(), scaled.str(), str(factor));
            }
            both += (both.empty() ? "" : ", ") + scaled.str();
        }
        add(combination.adds ? "add_equations" : "subtract_equations", both, combination.result.str());
    }

    // The equation left by adding or subtracting the two when everything that
    // has one of the variables goes away: x**2 = 4 for x**2 + y**2 = 5 and
    // x**2 - y**2 = 3.
    std::optional<Equation> without_one_variable(const Equation &first, const Equation &second) const
    {
        const auto top = standard(first);
        const auto bottom = standard(second);
        std::optional<Combination> best;
        for (const int i : {1, 0}) {
            const auto ours = terms_of(top.lhs);
            const auto theirs = terms_of(bottom.lhs);
            const auto match = std::find_if(ours.begin(), ours.end(), [&](const auto &term) {
                return has(term.first, i) && theirs.count(term.first) > 0;
            });
            if (match == ours.end()) {
                continue;
            }
            const auto combination = cancel(top, bottom, match->second, theirs.at(match->first));
            if (!has(combination.result.zero(), i) && (!best || combination.size() < best->size())) {
                best = combination;
            }
        }
        if (!best) {
            return std::nullopt;
        }
        trace_combination(first, second, *best);
        return best->result;
    }

    // The same when only one term goes away, for two polynomials: 2*x*y = 4 for
    // x**2 + x*y + y**2 = 7 and x**2 - x*y + y**2 = 3.
    std::optional<Equation> easier_combination(const Equation &first, const Equation &second, int highest) const
    {
        const SymEngine::set_basic both{unknowns_[0], unknowns_[1]};
        const auto top = standard(first);
        const auto bottom = standard(second);
        if (!SymEngine::is_polynomial(*top.lhs, both) || !SymEngine::is_polynomial(*bottom.lhs, both)) {
            return std::nullopt;
        }
        std::optional<Combination> best;
        int lowest = highest;
        const auto theirs = terms_of(bottom.zero());
        for (const auto &[term, coefficient] : terms_of(top.zero())) {
            const auto match = theirs.find(term);
            if (match == theirs.end()) {
                continue;
            }
            const auto combination = cancel(top, bottom, coefficient, match->second);
            const auto each = std::min(cost(combination.result, 0, first), cost(combination.result, 1, first));
            if (each < lowest || (best && each == lowest && combination.size() < best->size())) {
                lowest = each;
                best = combination;
            }
        }
        if (!best) {
            return std::nullopt;
        }
        trace_combination(first, second, *best);
        return best->result;
    }

    std::vector<RealPoint> zeros(const Equation &equation, int i) const
    {
        const auto &x = unknowns_[i];
        const auto zero = equation.zero();
        const auto domain = domain_of(SymEngine::sub(equation.lhs, equation.rhs));
        if (trace_ != nullptr) {
            SymEngine::set_basic wrappers;
            collect_wrappers(zero, x, wrappers);
            if (!wrappers.empty()) {
                trace_real_domain(equation.lhs, equation.rhs, domain.denominators, x, *trace_);
            }
        }
        const auto start = trace_ == nullptr ? 0 : trace_->size();
        std::vector<RealPoint> found;
        if (exponential_zeros(equation, i, found)) {
            return found;
        }
        try {
            found = radical_zeros(equation.lhs, equation.rhs, domain, x, trace_, false);
        } catch (const SymEngine::NotImplementedError &error) {
            if (std::string(error.what()) == fills_an_interval) {
                throw SymEngine::NotImplementedError(infinitely_many);
            }
            found = real_zeros(zero, x).zeros;
            if (trace_ != nullptr) {
                trace_->truncate(start);
                add("numeric_search", equation.str(), points_str(i, found));
            }
        }
        for (auto &each : found) {
            each = each.rounded ? each : readable(each.value);
        }
        return found;
    }

    // With the steps for exponentials, which are the ones taught.
    bool exponential_zeros(const Equation &equation, int i, std::vector<RealPoint> &found) const
    {
        const auto &x = unknowns_[i];
        const auto zero = equation.zero();
        if (SymEngine::is_polynomial(*numerator_of(zero), {x})) {
            return false;
        }
        std::vector<Expr> roots;
        StepTrace steps;
        try {
            if (!exponential_roots(equation.str(), zero, x, roots, trace_ == nullptr ? nullptr : &steps)) {
                return false;
            }
        } catch (const SymEngine::NotImplementedError &) {
            return false;
        }
        std::vector<RealPoint> exact;
        for (const auto &root : roots) {
            const bool has_decimals = !SymEngine::atoms<SymEngine::RealDouble>(*root).empty();
            if (!has_decimals && !rough_value(root)) {
                continue;
            }
            exact.push_back(has_decimals ? RealPoint{root, true} : readable(root));
            if (exact.back().rounded) {
                return false;
            }
        }
        found = exact;
        if (trace_ != nullptr) {
            trace_->append(steps);
        }
        return true;
    }

    std::string points_str(int i, const std::vector<RealPoint> &points) const
    {
        std::vector<Expr> values;
        for (const auto &point : points) {
            values.push_back(printed_value(point));
        }
        return roots_str(unknowns_[i], values);
    }

    // The same for an equation where only 145 digits of the coefficients are
    // known. A root that is there twice may then be none or two.
    std::vector<RealPoint> rounded_zeros(const Equation &equation, int i) const
    {
        const auto &x = unknowns_[i];
        const auto numerator = numerator_of(equation.zero());
        std::vector<RealPoint> found;
        if (!SymEngine::is_polynomial(*numerator, {x})) {
            for (const auto &zero : real_zeros(equation.zero(), x).zeros) {
                found.push_back({zero.value, true});
            }
            return found;
        }
        const auto is_tiny = [](const Expr &value) { return std::abs(number(value)) < 1e-60; };
        auto coefficients = coefficients_of(numerator, x);
        for (auto &coefficient : coefficients) {
            coefficient = is_tiny(coefficient) ? Expr(SymEngine::zero) : coefficient;
        }
        const auto poly = SymEngine::expand(polynomial_from(coefficients, x));
        if (is_zero(poly)) {
            throw SymEngine::NotImplementedError(infinitely_many);
        }
        if (!has(poly, i)) {
            return found;
        }
        for (const auto &root : precise_roots(poly, x)) {
            found.push_back({root, true});
        }
        if (const auto slope = SymEngine::expand(poly->diff(x)); has(slope, i)) {
            for (const auto &root : precise_roots(slope, x)) {
                if (is_tiny(SymEngine::subs(poly, {{x, root}}))) {
                    found.push_back({root, true});
                }
            }
        }
        return found;
    }

    // Finds the other variable in an equation where one is already known.
    void back_substitute(const Equation &equation, int known, const RealPoint &value)
    {
        const auto &x = unknowns_[known];
        const int other = 1 - known;
        const auto printed = printed_value(value);
        Equation left;
        try {
            left = equation.at(x, value.value);
        } catch (const SymEngine::DivisionByZeroError &) {
        }
        if (left.lhs.is_null() || !is_finite_value(left.lhs) || !is_finite_value(left.rhs)) {
            add("discard_roots", value_str(known, printed), "EmptySet");
            return;
        }
        const auto shown = value.rounded ? equation.at(x, printed) : left;
        if (trace_ != nullptr && has(equation, known)) {
            const auto replaced = replaced_in(equation, x, printed);
            trace_->operation("substitute_value", equation.str(), replaced, value_str(known, printed));
            simplify("simplify", replaced, shown.str());
        }
        if (!has(left, other)) {
            if (is_zero(left.zero())) {
                add("always_true", left.str(), "0 = 0");
                add_pair(known, value, {unknowns_[other]});
            } else {
                add("contradiction", shown.str(), "EmptySet");
            }
            return;
        }
        if (!value.rounded) {
            for (const auto &found : zeros(left, other)) {
                add_pair(known, value, found);
            }
            return;
        }
        const auto found = rounded_zeros(left, other);
        add("solve_polynomial", shown.str(), points_str(other, found));
        for (const auto &each : found) {
            add_pair(known, value, each);
        }
    }

    // Every solution of an equation that is the whole system.
    void curve(const Equation &equation)
    {
        if (is_constant(equation)) {
            add_pair(0, {unknowns_[0]}, {unknowns_[1]});
            return;
        }
        for (const int i : {0, 1}) {
            if (!has(equation, i)) {
                continue;
            }
            const auto start = trace_ == nullptr ? 0 : trace_->size();
            const auto roots = parametric_roots(equation.str(), unknowns_[i], trace_);
            const bool is_simple = std::all_of(roots.begin(), roots.end(), [&](const auto &root) {
                return root.period.is_null() && root.name.is_null()
                    && (has(root.value, i) ? !only_value(root.conditions, unknowns_[1 - i]).is_null()
                                           : has_clear_conditions(root, 1 - i, roots));
            });
            if (is_simple) {
                for (const auto &root : roots) {
                    if (has(root.value, i)) {
                        add_pair(i, {unknowns_[i]}, {only_value(root.conditions, unknowns_[1 - i])});
                    } else {
                        add_pair(i, {root.value}, {unknowns_[1 - i]});
                    }
                }
                return;
            }
            if (trace_ != nullptr) {
                trace_->truncate(start);
            }
        }
        throw SymEngine::NotImplementedError(infinitely_many);
    }

    // Whether nothing is lost without the conditions: 6/y already has no value
    // for y = 0, and where another root says that any x is a solution, so is 1.
    bool has_clear_conditions(const ParametricRoot &root, int i, const std::vector<ParametricRoot> &roots) const
    {
        const auto &y = unknowns_[i];
        const auto start = y->get_name() + " != ";
        return std::all_of(root.conditions.begin(), root.conditions.end(), [&](const auto &condition) {
            if (condition.compare(0, start.size(), start) != 0) {
                return false;
            }
            const auto excluded = parse(condition.substr(start.size()));
            Expr numerator;
            Expr denominator;
            SymEngine::as_numer_denom(root.value, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
            return is_zero(SymEngine::subs(denominator, {{y, excluded}}))
                || std::any_of(roots.begin(), roots.end(), [&](const auto &other) {
                       const auto only = only_value(other.conditions, y);
                       return has(other.value, 1 - i) && !only.is_null() && is_zero(SymEngine::sub(only, excluded));
                   });
        });
    }

    // 2 for the condition y = 2.
    Expr only_value(const std::vector<std::string> &conditions, const Var &y) const
    {
        const auto start = y->get_name() + " = ";
        for (const auto &condition : conditions) {
            if (condition.compare(0, start.size(), start) == 0) {
                return parse(condition.substr(start.size()));
            }
        }
        return Expr();
    }

    void isolate(const Equation &equation, int i, const Equation &other)
    {
        const auto &x = unknowns_[i];
        const auto &y = unknowns_[1 - i];
        for (const auto &root : parametric_roots(equation.str(), x, trace_)) {
            const bool is_free = SymEngine::eq(*root.value, *x);
            const auto only = only_value(root.conditions, y);
            if (!root.period.is_null() || !root.name.is_null() || (is_free && only.is_null())) {
                throw SymEngine::NotImplementedError("the system does not reduce to one equation in one variable");
            }
            if (is_free) {
                back_substitute(other, 1 - i, {only});
                continue;
            }
            const auto value = substitute_real(root.value, {{y, y}});
            if (!only.is_null()) {
                place(i, value, {only});
                continue;
            }
            const auto cleared = without_quotient(other, i, value);
            const auto left = cleared ? *cleared : other.at(x, value);
            if (trace_ != nullptr) {
                const auto replaced = replaced_in(other, x, value);
                trace_->operation("substitute_expression", other.str(), replaced, value_str(i, value));
                simplify(cleared ? "clear_denominators" : "expand", replaced, left.str());
            }
            const auto numerator = numerator_of(left.zero());
            if (is_zero(numerator)) {
                if (!root.conditions.empty()) {
                    throw SymEngine::NotImplementedError(infinitely_many);
                }
                add("always_true", left.str(), "0 = 0");
                add_pair(i, {value}, {y});
            } else if (!has(numerator, 1 - i)) {
                add("contradiction", left.str(), "EmptySet");
            } else {
                for (const auto &each : zeros(left, 1 - i)) {
                    place(i, value, each);
                }
            }
        }
    }

    // A polynomial where x = p/q with q a sum, multiplied by the powers of q
    // that it needs: expanding the fractions first takes hundreds of characters.
    std::optional<Equation> without_quotient(const Equation &equation, int i, const Expr &value) const
    {
        const auto &x = unknowns_[i];
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(value, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        denominator = SymEngine::expand(denominator);
        const auto zero = equation.zero();
        const SymEngine::set_basic both{unknowns_[0], unknowns_[1]};
        if (!SymEngine::is_a<SymEngine::Add>(*denominator) || !has(denominator, 1 - i)
            || !SymEngine::is_polynomial(*denominator, both) || !SymEngine::is_polynomial(*zero, both)) {
            return std::nullopt;
        }
        const auto coefficients = coefficients_of(zero, x);
        Expr sum = SymEngine::zero;
        for (std::size_t power = 0; power < coefficients.size(); ++power) {
            const auto rest = coefficients.size() - 1 - power;
            sum = SymEngine::add(sum, SymEngine::mul({
                coefficients[power],
                SymEngine::pow(numerator, SymEngine::integer(static_cast<long>(power))),
                SymEngine::pow(denominator, SymEngine::integer(static_cast<long>(rest))),
            }));
        }
        return Equation{SymEngine::expand(sum), SymEngine::zero};
    }

    // x = 5 - y at a value of y.
    void place(int i, const Expr &formula, const RealPoint &known)
    {
        const auto &y = unknowns_[1 - i];
        const auto at = [&](const Expr &value) { return substitute_real(formula, {{y, value}}); };
        RealPoint found;
        try {
            found.value = at(known.value);
        } catch (const SymEngine::DivisionByZeroError &) {
            return;
        }
        if (!is_finite_value(found.value) || !rough_value(found.value)) {
            return;
        }
        found.rounded = known.rounded && has(formula, 1 - i);
        found = found.rounded ? found : readable(found.value);
        if (trace_ != nullptr && has(formula, 1 - i)) {
            const auto shown = value_str(i, formula);
            const auto printed = printed_value(known);
            const auto replaced = replaced_in({unknowns_[i], formula}, y, printed);
            trace_->operation("substitute_value", shown, replaced, value_str(1 - i, printed));
            simplify("simplify", replaced, value_str(i, printed_value(found)));
        }
        add_pair(i, found, known);
    }
};

// Moves both variables along a line that no equation follows, so that a root
// of something that is 0 in the solution is real right next to it.
class Checker
{
public:
    Checker(const std::array<Var, 2> &unknowns, const std::vector<std::string> &equations) : unknowns_(unknowns)
    {
        for (const auto &equation : equations) {
            const auto exact = decimals_as_fractions(equation);
            const auto [lhs, rhs] = sides(exact);
            zeros_.push_back(SymEngine::sub(lhs, rhs));
            const auto typed = typed_domain_without_letters(exact, {unknowns[0], unknowns[1]});
            for (const auto &[from, to] : {
                     std::pair{&typed.denominators, &domain_.denominators},
                     std::pair{&typed.poles, &domain_.poles},
                     std::pair{&typed.others, &domain_.others},
                     std::pair{&typed.radicands, &domain_.radicands},
                     std::pair{&typed.logarithms, &domain_.logarithms},
                 }) {
                for (const auto &each : *from) {
                    if (SymEngine::has_symbol(*each, *unknowns[0]) || SymEngine::has_symbol(*each, *unknowns[1])) {
                        to->push_back(each);
                    }
                }
            }
        }
    }

    bool is_solution(const SystemSolution &pair) const
    {
        const bool rounded = pair[0].rounded || pair[1].rounded;
        const auto t = SymEngine::symbol("__mathsdk_t");
        const SymEngine::map_basic_basic at{
            {unknowns_[0], SymEngine::add(pair[0].value, t)},
            {unknowns_[1], SymEngine::add(pair[1].value, SymEngine::mul(t, SymEngine::rational(7919, 104729)))},
        };
        auto domain = domain_;
        for (auto *expressions : {&domain.denominators, &domain.poles, &domain.others, &domain.radicands, &domain.logarithms}) {
            for (auto &each : *expressions) {
                each = SymEngine::subs(each, at);
            }
        }
        return is_defined_at(domain, t, SymEngine::zero, rounded)
            && std::all_of(zeros_.begin(), zeros_.end(), [&](const auto &zero) {
                   return is_zero_at(SymEngine::subs(zero, at), t, SymEngine::zero, rounded);
               });
    }

    // The same for infinitely many: x = 1 - y in log(x + y) = 0. Throws when only
    // some of them are, as with x = y in x/y = 1.
    bool is_free_solution(const SystemSolution &pair) const
    {
        const SymEngine::map_basic_basic at{{unknowns_[0], pair[0].value}, {unknowns_[1], pair[1].value}};
        const auto holds = [&](const std::vector<Expr> &expressions, const auto &allowed) {
            return std::all_of(expressions.begin(), expressions.end(), [&](const auto &each) {
                const auto value = SymEngine::expand(SymEngine::subs(each, at));
                if (!SymEngine::free_symbols(*value).empty()) {
                    throw SymEngine::NotImplementedError(infinitely_many);
                }
                const auto rough = is_zero(value) ? std::optional(0.0) : rough_value(value);
                return rough && allowed(*rough);
            });
        };
        return holds(domain_.denominators, [](double value) { return value != 0; })
            && holds(domain_.poles, [](double value) { return value != 0; })
            && holds(domain_.others, [](double value) { return value != 0; })
            && holds(domain_.radicands, [](double value) { return value >= 0; })
            && holds(domain_.logarithms, [](double value) { return value > 0; });
    }

private:
    std::array<Var, 2> unknowns_;
    SymEngine::vec_basic zeros_;
    TypedDomain domain_;
};

bool is_free(const SystemSolution &pair)
{
    return !SymEngine::free_symbols(*pair[0].value).empty() || !SymEngine::free_symbols(*pair[1].value).empty();
}

bool is_same(const Expr &a, const Expr &b, bool rounded)
{
    return rounded ? std::abs(number(a) - number(b)) <= 1e-12 * std::max(1.0, std::abs(number(a)))
                   : is_zero(SymEngine::sub(a, b));
}

// Whether the pair is one more point of `other`, which may have a free variable.
bool is_in(const SystemSolution &pair, const SystemSolution &other, const std::array<Var, 2> &unknowns)
{
    const bool rounded = pair[0].rounded || pair[1].rounded || other[0].rounded || other[1].rounded;
    const SymEngine::map_basic_basic at{{unknowns[0], pair[0].value}, {unknowns[1], pair[1].value}};
    return is_same(SymEngine::subs(other[0].value, at), pair[0].value, rounded)
        && is_same(SymEngine::subs(other[1].value, at), pair[1].value, rounded);
}

std::vector<SystemSolution> distinct(std::vector<SystemSolution> pairs, const std::array<Var, 2> &unknowns)
{
    const auto first_free = std::stable_partition(pairs.begin(), pairs.end(), is_free);
    std::sort(first_free, pairs.end(), [](const auto &a, const auto &b) {
        const auto left = number(a[0].value);
        const auto right = number(b[0].value);
        return std::abs(left - right) > 1e-12 * std::max(1.0, std::abs(left)) ? left < right
                                                                              : number(a[1].value) < number(b[1].value);
    });
    std::vector<SystemSolution> found;
    for (const auto &pair : pairs) {
        const auto same = std::find_if(found.begin(), found.end(), [&](const auto &other) {
            return is_free(pair) ? SymEngine::eq(*pair[0].value, *other[0].value) && SymEngine::eq(*pair[1].value, *other[1].value)
                                 : is_in(pair, other, unknowns);
        });
        if (same == found.end()) {
            found.push_back(pair);
        } else if (!is_free(*same)) {
            for (const int i : {0, 1}) {
                if ((*same)[i].rounded && !pair[i].rounded) {
                    (*same)[i] = pair[i];
                }
            }
        }
    }
    return found;
}

} // namespace

std::string system_solutions_str(const std::vector<SystemSolution> &pairs, const std::array<Var, 2> &unknowns)
{
    std::string out;
    for (const auto &pair : pairs) {
        for (const int i : {0, 1}) {
            out += (out.empty() ? "" : ", ") + unknowns[i]->get_name() + " = " + str(printed_value(pair[i]));
        }
    }
    return out.empty() ? "EmptySet" : out;
}

boost::json::array system_solutions_json(const std::vector<SystemSolution> &pairs, const std::array<Var, 2> &unknowns)
{
    boost::json::array out;
    for (const auto &pair : pairs) {
        boost::json::object each;
        for (const int i : {0, 1}) {
            each[unknowns[i]->get_name()] = str(printed_value(pair[i]));
        }
        out.push_back(each);
    }
    return out;
}

std::vector<SystemSolution> system_solutions(
    const std::vector<std::string> &equations,
    const std::array<Var, 2> &unknowns,
    StepTrace *trace
)
{
    std::string typed_text;
    std::string text;
    std::vector<Equation> system;
    bool has_decimals = false;
    for (const auto &equation : equations) {
        const auto [lhs, rhs] = sides(equation);
        const auto [exact_lhs, exact_rhs] = sides(decimals_as_fractions(equation));
        system.push_back({exact_lhs, exact_rhs});
        has_decimals = has_decimals || !SymEngine::eq(*lhs, *system.back().lhs) || !SymEngine::eq(*rhs, *system.back().rhs);
        typed_text += (typed_text.empty() ? "" : ", ") + equation_str(lhs, rhs);
        text += (text.empty() ? "" : ", ") + system.back().str();
    }
    if (trace != nullptr && has_decimals) {
        trace->add("decimals_to_fractions", typed_text, text, true);
    }
    const auto typed = system;
    for (auto &equation : system) {
        const Equation changed{without_shifted_exponents(equation.lhs), without_shifted_exponents(equation.rhs)};
        if (trace != nullptr) {
            trace->add("expand", equation.str(), changed.str());
        }
        equation = changed;
    }

    System solver(unknowns, trace);
    solver.solve(system[0], system[1], 0);

    const Checker checker(unknowns, equations);
    const auto candidates = distinct(solver.pairs, unknowns);
    std::vector<SystemSolution> pairs;
    for (const auto &pair : candidates) {
        if (is_free(pair) ? checker.is_free_solution(pair) : checker.is_solution(pair)) {
            pairs.push_back(pair);
        }
    }
    const auto exact = pairs;
    if (has_decimals) {
        for (auto &pair : pairs) {
            for (auto &each : pair) {
                each = is_free(pair) ? each : RealPoint{decimal_of(each.value)};
            }
        }
    }
    if (trace == nullptr) {
        return pairs;
    }

    const auto shown = system_solutions_str(exact, unknowns);
    if (pairs.size() < candidates.size()) {
        trace->add("check_solutions", system_solutions_str(candidates, unknowns), shown, true);
    }
    if (pairs.size() > 1) {
        trace->add("pair_solutions", text, shown, true);
    }
    for (const auto &pair : exact) {
        if (is_free(pair) || pair[0].rounded || pair[1].rounded) {
            continue;
        }
        const SymEngine::map_basic_basic at{{unknowns[0], pair[0].value}, {unknowns[1], pair[1].value}};
        for (const auto &equation : typed) {
            auto replaced = equation.str();
            for (const int i : {0, 1}) {
                replaced = replace_symbol(replaced, unknowns[i]->get_name(), str(pair[i].value));
            }
            const auto value = str(tidy(substitute_real(equation.rhs, at)));
            trace->add("verify_solution", replaced, value + " = " + value, true);
        }
    }
    if (has_decimals && !pairs.empty()) {
        trace->add("write_as_decimal", shown, system_solutions_str(pairs, unknowns));
    }
    return pairs;
}

} // namespace mathsdk
