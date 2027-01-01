#include "steps.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{

namespace
{

using SymEngine::down_cast;
using SymEngine::eq;
using SymEngine::is_a;
using SymEngine::Number;
using Exact = SymEngine::RCP<const Number>;

// The expression is outside what an expansion can settle.
struct Unsettled : std::runtime_error
{
    Unsettled() : std::runtime_error("the behavior at the limit point is not known") {}
};

struct Term;

// exp(exponent) * t**power * log(t)**log_power * log(log(t))**loglog_power as
// t grows without bound. Two different sizes always have a ratio that tends
// to 0 or to infinity.
struct Size
{
    std::vector<Term> exponent;
    Exact power = SymEngine::zero;
    Exact log_power = SymEngine::zero;
    Exact loglog_power = SymEngine::zero;
};

// `waves` counts the bounded factors without a limit, such as sin(t), that
// multiply the term. With more than one it is not known what they add up to.
struct Term
{
    Expr coefficient;
    Size size;
    int waves = 0;
};

// Terms from largest to smallest, then a remainder no larger than a constant
// times `error`, or exactly nothing when there is no `error`.
struct Expansion
{
    std::vector<Term> terms;
    std::optional<Size> error;
};

constexpr int series_terms = 8;
constexpr std::size_t kept_terms = 24;

// Whether what is left of a sum could be rounding error: its terms, exact but
// not simplified, may cancel out.
bool may_cancel(const Expr &value, double left)
{
    double size = 0;
    if (is_a<SymEngine::Add>(*value)) {
        for (const auto &term : value->get_args()) {
            size += std::abs(SymEngine::eval_complex_double(*term));
        }
    }
    return !(left > 1e-10 * size);
}

// How many parts it has, up to `most`.
std::size_t size_of(const Expr &value, std::size_t most)
{
    std::size_t size = 1;
    for (const auto &arg : value->get_args()) {
        size += size < most ? size_of(arg, most - size) : 0;
    }
    return size;
}

Expr settled(const Expr &value)
{
    // The coefficients of sqrt(1 + sqrt(1 + ...)) grow without end.
    constexpr std::size_t most = 600;
    if (size_of(value, most) >= most) {
        throw Unsettled();
    }
    const auto simple = in_school_form(substitute_real(SymEngine::expand(value), {}));
    if (eq(*simple, *SymEngine::zero) || !SymEngine::free_symbols(*simple).empty()) {
        return simple;
    }
    const auto approximate = SymEngine::eval_complex_double(*simple);
    if (may_cancel(simple, std::abs(approximate)) || !std::isfinite(std::abs(approximate))) {
        throw Unsettled();
    }
    return simple;
}

int sign_of(const Expr &value)
{
    if (!SymEngine::free_symbols(*value).empty()) {
        throw Unsettled();
    }
    const auto approximate = SymEngine::eval_complex_double(*value);
    if (std::abs(approximate.imag()) > 1e-12 * std::abs(approximate.real())
        || may_cancel(value, std::abs(approximate.real()))) {
        throw Unsettled();
    }
    return approximate.real() > 0 ? 1 : -1;
}

int sign_of(const Exact &value)
{
    return value->is_zero() ? 0 : value->is_negative() ? -1 : 1;
}

std::vector<Term> combined(std::vector<Term> terms);

std::vector<Term> scaled(std::vector<Term> terms, const Expr &factor)
{
    for (auto &term : terms) {
        term.coefficient = SymEngine::mul(term.coefficient, factor);
    }
    return terms;
}

std::vector<Term> joined(std::vector<Term> a, const std::vector<Term> &b)
{
    a.insert(a.end(), b.begin(), b.end());
    return combined(std::move(a));
}

int compare(const Size &a, const Size &b)
{
    const auto difference = joined(a.exponent, scaled(b.exponent, SymEngine::minus_one));
    if (!difference.empty()) {
        return sign_of(difference.front().coefficient);
    }
    for (const auto member : {&Size::power, &Size::log_power, &Size::loglog_power}) {
        const auto sign = sign_of((a.*member)->sub(*(b.*member)));
        if (sign != 0) {
            return sign;
        }
    }
    return 0;
}

std::vector<Term> combined(std::vector<Term> terms)
{
    std::vector<Term> out;
    for (auto &term : terms) {
        std::size_t at = 0;
        int order = -1;
        while (at < out.size() && (order = compare(out[at].size, term.size)) > 0) {
            ++at;
        }
        if (at == out.size() || order < 0) {
            out.insert(out.begin() + static_cast<std::ptrdiff_t>(at), std::move(term));
        } else if (out[at].waves == 0 && term.waves == 0) {
            out[at].coefficient = SymEngine::add(out[at].coefficient, term.coefficient);
        } else {
            out[at].waves += term.waves;
        }
    }
    for (auto &term : out) {
        term.coefficient = term.waves == 0 ? settled(term.coefficient) : term.coefficient;
    }
    out.erase(
        std::remove_if(out.begin(), out.end(), [](const Term &term) {
            return eq(*term.coefficient, *SymEngine::zero);
        }),
        out.end()
    );
    return out;
}

Size times(const Size &a, const Size &b)
{
    return {
        joined(a.exponent, b.exponent),
        a.power->add(*b.power),
        a.log_power->add(*b.log_power),
        a.loglog_power->add(*b.loglog_power),
    };
}

Size raised(const Size &size, const Exact &exponent)
{
    return {
        combined(scaled(size.exponent, exponent)),
        size.power->mul(*exponent),
        size.log_power->mul(*exponent),
        size.loglog_power->mul(*exponent),
    };
}

std::optional<Size> larger(const std::optional<Size> &a, const std::optional<Size> &b)
{
    if (!a || !b) {
        return a ? a : b;
    }
    return compare(*a, *b) < 0 ? b : a;
}

std::optional<Size> largest(const Expansion &e)
{
    return e.terms.empty() ? e.error : e.terms.front().size;
}

Expansion tidy(std::vector<Term> terms, std::optional<Size> error)
{
    Expansion out{combined(std::move(terms)), std::move(error)};
    if (out.terms.size() > kept_terms) {
        out.error = larger(out.error, out.terms[kept_terms].size);
        out.terms.resize(kept_terms);
    }
    while (out.error && !out.terms.empty() && compare(out.terms.back().size, *out.error) <= 0) {
        out.terms.pop_back();
    }
    return out;
}

Expansion constant(const Expr &value)
{
    return tidy({{value, {}, 0}}, {});
}

Expansion sum(const Expansion &a, const Expansion &b)
{
    auto terms = a.terms;
    terms.insert(terms.end(), b.terms.begin(), b.terms.end());
    return tidy(std::move(terms), larger(a.error, b.error));
}

Expansion product(const Expansion &a, const Expansion &b)
{
    std::vector<Term> terms;
    for (const auto &left : a.terms) {
        for (const auto &right : b.terms) {
            const auto waves = left.waves + right.waves;
            terms.push_back({SymEngine::mul(left.coefficient, right.coefficient), times(left.size, right.size), waves});
        }
    }
    std::optional<Size> error;
    if (a.error && largest(b)) {
        error = times(*a.error, *largest(b));
    }
    if (b.error && largest(a)) {
        error = larger(error, times(*b.error, *largest(a)));
    }
    return tidy(std::move(terms), std::move(error));
}

bool vanishes(const Expansion &e)
{
    const auto top = largest(e);
    return !top || compare(*top, {}) < 0;
}

// sum of coefficients[k] * small**k, for a `small` that tends to 0.
Expansion power_series(const std::vector<Expr> &coefficients, const Expansion &small)
{
    if (!vanishes(small)) {
        throw Unsettled();
    }
    auto out = constant(coefficients.back());
    for (auto k = coefficients.size() - 1; k-- > 0;) {
        out = sum(product(out, small), constant(coefficients[k]));
    }
    if (const auto top = largest(small)) {
        out = tidy(out.terms, larger(out.error, raised(*top, SymEngine::integer(static_cast<long>(coefficients.size())))));
    }
    return out;
}

// e = leading * (1 + rest)
Expansion rest_over_leading(const Expansion &e)
{
    const auto &leading = e.terms.front();
    const Expansion inverse{
        {{SymEngine::div(SymEngine::one, leading.coefficient), raised(leading.size, SymEngine::minus_one), 0}},
        {},
    };
    return product({std::vector<Term>(e.terms.begin() + 1, e.terms.end()), e.error}, inverse);
}

const Term &leading_term(const Expansion &e)
{
    if (e.terms.empty() || e.terms.front().waves > 0) {
        throw Unsettled();
    }
    return e.terms.front();
}

Expansion raise(const Expansion &base, const Expr &exponent)
{
    if (!is_a<SymEngine::Integer>(*exponent) && !is_a<SymEngine::Rational>(*exponent)) {
        throw Unsettled();
    }
    const auto power = SymEngine::rcp_static_cast<const Number>(exponent);
    const auto &leading = leading_term(base);
    auto front_coefficient = SymEngine::pow(leading.coefficient, exponent);
    if (is_a<SymEngine::Rational>(*exponent) && sign_of(leading.coefficient) < 0) {
        const auto &fraction = down_cast<const SymEngine::Rational &>(*exponent);
        if (fraction.get_den()->as_integer_class() % 2 == 0) {
            throw Unsettled();
        }
        // The real root: (-8)**(1/3) is -2.
        front_coefficient = SymEngine::pow(SymEngine::neg(leading.coefficient), exponent);
        if (fraction.get_num()->as_integer_class() % 2 != 0) {
            front_coefficient = SymEngine::neg(front_coefficient);
        }
    }
    std::vector<Expr> binomials{SymEngine::one};
    for (int k = 1; k < series_terms; ++k) {
        binomials.push_back(SymEngine::div(
            SymEngine::mul(binomials.back(), SymEngine::sub(exponent, SymEngine::integer(k - 1))),
            SymEngine::integer(k)
        ));
    }
    const Expansion front{{{front_coefficient, raised(leading.size, power), 0}}, {}};
    return product(front, power_series(binomials, rest_over_leading(base)));
}

Expansion logarithm(const Expansion &e)
{
    const auto &leading = leading_term(e);
    if (sign_of(leading.coefficient) < 0 || !leading.size.loglog_power->is_zero()) {
        throw Unsettled();
    }
    auto terms = leading.size.exponent;
    terms.push_back({SymEngine::log(leading.coefficient), {}, 0});
    terms.push_back({leading.size.power, {{}, SymEngine::zero, SymEngine::one, SymEngine::zero}, 0});
    terms.push_back({leading.size.log_power, {{}, SymEngine::zero, SymEngine::zero, SymEngine::one}, 0});
    std::vector<Expr> coefficients{SymEngine::zero};
    for (int k = 1; k < series_terms; ++k) {
        coefficients.push_back(SymEngine::div(SymEngine::integer(k % 2 == 0 ? -1 : 1), SymEngine::integer(k)));
    }
    return sum(tidy(std::move(terms), {}), power_series(coefficients, rest_over_leading(e)));
}

Expansion exponential(const Expansion &e)
{
    if (e.error && compare(*e.error, {}) >= 0) {
        throw Unsettled();
    }
    Size size;
    Expr factor = SymEngine::one;
    Expansion small{{}, e.error};
    for (const auto &term : e.terms) {
        const auto order = compare(term.size, {});
        if (order < 0) {
            small.terms.push_back(term);
            continue;
        }
        if (term.waves > 0 || !term.size.exponent.empty()) {
            throw Unsettled();
        }
        const bool rational = is_a<SymEngine::Integer>(*term.coefficient) || is_a<SymEngine::Rational>(*term.coefficient);
        const bool only_logs = term.size.power->is_zero();
        if (order == 0) {
            factor = exponential_of(term.coefficient);
        } else if (only_logs && rational && term.size.log_power->is_one() && term.size.loglog_power->is_zero()) {
            size.power = SymEngine::rcp_static_cast<const Number>(term.coefficient);
        } else if (only_logs && rational && term.size.log_power->is_zero() && term.size.loglog_power->is_one()) {
            size.log_power = SymEngine::rcp_static_cast<const Number>(term.coefficient);
        } else if (only_logs && sign_of(term.size.log_power->sub(*SymEngine::one)) <= 0) {
            throw Unsettled();
        } else {
            size.exponent.push_back(term);
        }
    }
    std::vector<Expr> coefficients{SymEngine::one};
    for (int k = 1; k < series_terms; ++k) {
        coefficients.push_back(SymEngine::div(coefficients.back(), SymEngine::integer(k)));
    }
    return product({{{factor, size, 0}}, {}}, power_series(coefficients, small));
}

Expansion function_near(const SymEngine::OneArgFunction &function, const Expr &point, const Expansion &small)
{
    const auto y = SymEngine::symbol("__mathsdk_y");
    const SymEngine::map_basic_basic at_point{{y, point}};
    auto derivative = function.create(y);
    Expr factorial = SymEngine::one;
    std::vector<Expr> coefficients;
    for (int k = 0; k < series_terms; ++k) {
        if (k > 0) {
            derivative = SymEngine::diff(derivative, y);
            factorial = SymEngine::mul(factorial, SymEngine::integer(k));
        }
        const auto value = SymEngine::subs(derivative, at_point);
        if (!is_finite_value(value)) {
            throw Unsettled();
        }
        coefficients.push_back(SymEngine::div(value, factorial));
    }
    return power_series(coefficients, small);
}

Expansion expansion_of(const Expr &expr, const Var &t);

// An inverse function written with others that have an expansion where it is not
// analytic, at the ends of its domain. `toward` is the limit of its argument.
std::optional<Expr> at_the_end(const SymEngine::OneArgFunction &function, const Expr &toward)
{
    const Expr one = SymEngine::one;
    const auto u = function.get_arg();
    const auto half = SymEngine::rational(1, 2);
    const bool at_one = eq(*toward, *one);
    const bool at_minus_one = eq(*toward, *SymEngine::minus_one);
    const auto twice = [](const Expr &value) { return SymEngine::mul(SymEngine::integer(2), value); };
    const auto root_of_half = [&](const Expr &value) { return SymEngine::sqrt(SymEngine::mul(half, value)); };
    if (is_a<SymEngine::ATanh>(function) && (at_one || at_minus_one)) {
        return SymEngine::mul(
            half, SymEngine::sub(SymEngine::log(SymEngine::add(one, u)), SymEngine::log(SymEngine::sub(one, u)))
        );
    }
    if (is_a<SymEngine::ACos>(function) && at_one) {
        return twice(SymEngine::asin(root_of_half(SymEngine::sub(one, u))));
    }
    if (is_a<SymEngine::ACos>(function) && at_minus_one) {
        return SymEngine::sub(SymEngine::pi, twice(SymEngine::asin(root_of_half(SymEngine::add(one, u)))));
    }
    if (is_a<SymEngine::ASin>(function) && (at_one || at_minus_one)) {
        return SymEngine::sub(SymEngine::mul(half, SymEngine::pi), SymEngine::acos(u));
    }
    if (is_a<SymEngine::ACosh>(function) && at_one) {
        return twice(SymEngine::asinh(root_of_half(SymEngine::sub(u, one))));
    }
    return std::nullopt;
}

// asinh(u) or acosh(u) for a u that goes to infinity with that sign.
Expr as_logarithm(const SymEngine::OneArgFunction &function, int sign)
{
    if (is_a<SymEngine::ACosh>(function) && sign < 0) {
        throw Unsettled();
    }
    const auto u = function.get_arg();
    const auto one = SymEngine::integer(is_a<SymEngine::ASinh>(function) ? 1 : -1);
    const auto root = SymEngine::sqrt(SymEngine::add(SymEngine::pow(u, SymEngine::integer(2)), one));
    const auto side = SymEngine::integer(sign);
    return SymEngine::mul(side, SymEngine::log(SymEngine::add(SymEngine::mul(side, u), root)));
}

std::optional<Expr> of_reciprocal(const SymEngine::OneArgFunction &function)
{
    const auto v = SymEngine::div(SymEngine::one, function.get_arg());
    switch (function.get_type_code()) {
    case SymEngine::SYMENGINE_ASEC:
        return SymEngine::acos(v);
    case SymEngine::SYMENGINE_ACSC:
        return SymEngine::asin(v);
    case SymEngine::SYMENGINE_ASECH:
        return SymEngine::acosh(v);
    case SymEngine::SYMENGINE_ACSCH:
        return SymEngine::asinh(v);
    case SymEngine::SYMENGINE_ACOTH:
        return SymEngine::atanh(v);
    default:
        return std::nullopt;
    }
}

// floor(u) or ceiling(u), which is u and something between -1 and 1 when u goes
// to infinity.
Expansion rounded_to_whole(const SymEngine::OneArgFunction &function, const Expansion &argument, bool bounded)
{
    if (!bounded) {
        return tidy(argument.terms, larger(argument.error, Size{}));
    }
    const auto point = vanishes(argument) ? Expr(SymEngine::zero) : leading_term(argument).coefficient;
    const auto whole = function.create(point);
    if (!is_a<SymEngine::Integer>(*whole)) {
        throw Unsettled();
    }
    const auto rest = sum(argument, constant(SymEngine::neg(point)));
    // floor(2.0) is 2.
    if (!SymEngine::is_number_and_zero(*SymEngine::sub(whole, point)) || !largest(rest)) {
        return constant(whole);
    }
    const auto sign = sign_of(leading_term(rest).coefficient);
    const bool is_floor = is_a<SymEngine::Floor>(function);
    return constant(SymEngine::add(whole, SymEngine::integer(is_floor ? std::min(sign, 0) : std::max(sign, 0))));
}

Expansion expansion_of_function(const SymEngine::OneArgFunction &function, const Var &t)
{
    if (const auto same = of_reciprocal(function)) {
        return expansion_of(*same, t);
    }
    const auto argument = expansion_of(function.get_arg(), t);
    if (is_a<SymEngine::Log>(function)) {
        return logarithm(argument);
    }
    if (is_a<SymEngine::Abs>(function)) {
        const auto sign = sign_of(leading_term(argument).coefficient);
        return sign > 0 ? argument : product(argument, constant(SymEngine::minus_one));
    }
    if (is_a<SymEngine::Sign>(function)) {
        return constant(SymEngine::integer(sign_of(leading_term(argument).coefficient)));
    }
    const bool vanishing = vanishes(argument);
    const bool bounded = vanishing || compare(leading_term(argument).size, {}) == 0;
    if (is_a<SymEngine::Floor>(function) || is_a<SymEngine::Ceiling>(function)) {
        return rounded_to_whole(function, argument, bounded);
    }
    // As a fraction, their poles are zeros of the denominator.
    const auto fraction = [&](const Expr &numerator, const Expr &denominator) {
        return product(expansion_of(numerator, t), raise(expansion_of(denominator, t), SymEngine::minus_one));
    };
    const auto sine = SymEngine::sin(function.get_arg());
    const auto cosine = SymEngine::cos(function.get_arg());
    if (bounded && is_a<SymEngine::Tan>(function)) {
        return fraction(sine, cosine);
    }
    if (bounded && is_a<SymEngine::Cot>(function)) {
        return fraction(cosine, sine);
    }
    if (bounded && (is_a<SymEngine::Sec>(function) || is_a<SymEngine::Csc>(function))) {
        return raise(expansion_of(is_a<SymEngine::Sec>(function) ? cosine : sine, t), SymEngine::minus_one);
    }
    if (vanishing) {
        return function_near(function, SymEngine::zero, argument);
    }
    const auto &leading = leading_term(argument);
    if (bounded) {
        const auto point = leading.coefficient;
        if (const auto same = at_the_end(function, point)) {
            return expansion_of(*same, t);
        }
        return function_near(function, point, sum(argument, constant(SymEngine::neg(point))));
    }
    if (is_a<SymEngine::Sin>(function) || is_a<SymEngine::Cos>(function)) {
        // sin(pi*floor(x)) is always 0.
        if (!SymEngine::atoms<SymEngine::Floor, SymEngine::Ceiling>(*function.get_arg()).empty()) {
            return {{}, Size{}};
        }
        return {{{SymEngine::one, {}, 1}}, {}};
    }
    if (is_a<SymEngine::ATan>(function)) {
        const auto half_turn = SymEngine::mul(SymEngine::integer(sign_of(leading.coefficient)), SymEngine::pi);
        const auto inverse = function_near(function, SymEngine::zero, raise(argument, SymEngine::minus_one));
        return sum(
            constant(SymEngine::div(half_turn, SymEngine::integer(2))),
            product(inverse, constant(SymEngine::minus_one))
        );
    }
    if (is_a<SymEngine::ACot>(function)) {
        const auto quarter = SymEngine::div(SymEngine::pi, SymEngine::integer(2));
        return expansion_of(SymEngine::sub(quarter, SymEngine::atan(function.get_arg())), t);
    }
    if (is_a<SymEngine::ASinh>(function) || is_a<SymEngine::ACosh>(function)) {
        return expansion_of(as_logarithm(function, sign_of(leading.coefficient)), t);
    }
    if (is_hyperbolic(function)) {
        return expansion_of(in_exponentials(function), t);
    }
    throw Unsettled();
}

Expansion expansion_of(const Expr &expr, const Var &t)
{
    if (!SymEngine::has_symbol(*expr, *t)) {
        return constant(expr);
    }
    if (eq(*expr, *t)) {
        return {{{SymEngine::one, {{}, SymEngine::one, SymEngine::zero, SymEngine::zero}, 0}}, {}};
    }
    if (is_a<SymEngine::Add>(*expr) || is_a<SymEngine::Mul>(*expr)) {
        const auto combine = is_a<SymEngine::Add>(*expr) ? sum : product;
        const auto args = expr->get_args();
        auto out = expansion_of(args.front(), t);
        for (std::size_t i = 1; i < args.size(); ++i) {
            out = combine(out, expansion_of(args[i], t));
        }
        return out;
    }
    if (is_a<SymEngine::Pow>(*expr)) {
        const auto &power = down_cast<const SymEngine::Pow &>(*expr);
        const auto exponent = power.get_exp();
        if (!SymEngine::has_symbol(*exponent, *t)) {
            return raise(expansion_of(power.get_base(), t), exponent);
        }
        const auto logarithm_of_base = eq(*power.get_base(), *SymEngine::E)
            ? constant(SymEngine::one)
            : logarithm(expansion_of(power.get_base(), t));
        return exponential(product(expansion_of(exponent, t), logarithm_of_base));
    }
    if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*expr)) {
        return expansion_of_function(down_cast<const SymEngine::OneArgFunction &>(*expr), t);
    }
    throw Unsettled();
}

} // namespace

EndBehavior behavior_toward(const Expr &f, const Var &x, const Expr &target, int direction)
{
    try {
        const auto t = SymEngine::symbol("__mathsdk_t");
        Expr approach = t;
        if (SymEngine::is_a_sub<SymEngine::Infty>(*target)) {
            if (down_cast<const SymEngine::Infty &>(*target).is_negative()) {
                approach = SymEngine::neg(t);
            }
        } else {
            approach = SymEngine::add(target, SymEngine::div(SymEngine::integer(direction), t));
        }
        const SymEngine::map_basic_basic replacement{{x, approach}};
        // expand() loses the 3 of -1/(3*(1 + 1/t) - 3) unless it is expanded
        // from the inside first.
        const auto near = with_expanded_arguments(SymEngine::subs(f, replacement));
        const auto expansion = expansion_of(SymEngine::expand(near), t);
        if (vanishes(expansion)) {
            return {EndBehavior::limit, SymEngine::zero};
        }
        if (expansion.terms.empty() || expansion.terms.front().waves > 1) {
            return {EndBehavior::unknown, {}};
        }
        const auto &top = expansion.terms.front();
        if (top.waves == 1) {
            return {EndBehavior::oscillates, {}};
        }
        if (compare(top.size, {}) == 0) {
            return {EndBehavior::limit, top.coefficient};
        }
        return {EndBehavior::limit, sign_of(top.coefficient) > 0 ? SymEngine::Inf : SymEngine::NegInf};
    } catch (const std::exception &) {
        return {EndBehavior::unknown, {}};
    }
}

} // namespace mathsdk
