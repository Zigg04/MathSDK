#include "integral_rules.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <map>
#include <numeric>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/functions.h>
#include <symengine/mul.h>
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

using SymEngine::add;
using SymEngine::div;
using SymEngine::down_cast;
using SymEngine::eq;
using SymEngine::integer;
using SymEngine::is_a;
using SymEngine::minus_one;
using SymEngine::mul;
using SymEngine::neg;
using SymEngine::one;
using SymEngine::pow;
using SymEngine::sub;

bool depends(const Expr &expr, const Var &x)
{
    return SymEngine::has_symbol(*expr, *x);
}

SymEngine::vec_basic factors_of(const Expr &f)
{
    return is_a<SymEngine::Mul>(*f) ? f->get_args() : SymEngine::vec_basic{f};
}

std::pair<Expr, Expr> base_and_exponent(const Expr &factor)
{
    if (is_a<SymEngine::Pow>(*factor)) {
        const auto &power = down_cast<const SymEngine::Pow &>(*factor);
        return {power.get_base(), power.get_exp()};
    }
    return {factor, one};
}

Expr argument(const Expr &function)
{
    return down_cast<const SymEngine::OneArgFunction &>(*function).get_arg();
}

struct Line
{
    Expr slope;
    Expr intercept;
};

std::optional<Line> as_line(const Expr &expr, const Var &x)
{
    const auto slope = SymEngine::diff(expr, x);
    if (!depends(expr, x) || depends(slope, x)) {
        return std::nullopt;
    }
    return Line{slope, SymEngine::expand(sub(expr, mul(slope, x)))};
}

Expr square(const Expr &expr)
{
    return pow(expr, integer(2));
}

template <class Predicate>
void collect(const Expr &expr, const Predicate &wanted, std::vector<Expr> &found)
{
    if (wanted(expr)) {
        if (std::none_of(found.begin(), found.end(), [&](const auto &each) { return eq(*each, *expr); })) {
            found.push_back(expr);
        }
        return;
    }
    for (const auto &arg : expr->get_args()) {
        collect(arg, wanted, found);
    }
}

bool is_circular(const Expr &expr)
{
    return is_a<SymEngine::Sin>(*expr) || is_a<SymEngine::Cos>(*expr) || is_a<SymEngine::Tan>(*expr)
        || is_a<SymEngine::Cot>(*expr) || is_a<SymEngine::Sec>(*expr) || is_a<SymEngine::Csc>(*expr);
}

// sin(angle)**sine * cos(angle)**cosine, which is what any product of powers
// of the six functions of one angle comes down to.
struct CircularPowers
{
    Expr angle;
    int sine = 0;
    int cosine = 0;
};

std::optional<CircularPowers> circular_powers(const Expr &f, const Var &x)
{
    CircularPowers found;
    for (const auto &factor : factors_of(f)) {
        const auto [base, power] = base_and_exponent(factor);
        long long exponent = 0;
        if (!is_circular(base) || !small_integer(power, exponent) || std::abs(exponent) > 32
            || (!found.angle.is_null() && !eq(*found.angle, *argument(base)))) {
            return std::nullopt;
        }
        found.angle = argument(base);
        const auto times = static_cast<int>(exponent);
        if (is_a<SymEngine::Sin>(*base)) {
            found.sine += times;
        } else if (is_a<SymEngine::Cos>(*base)) {
            found.cosine += times;
        } else if (is_a<SymEngine::Tan>(*base)) {
            found.sine += times;
            found.cosine -= times;
        } else if (is_a<SymEngine::Cot>(*base)) {
            found.sine -= times;
            found.cosine += times;
        } else if (is_a<SymEngine::Sec>(*base)) {
            found.cosine -= times;
        } else {
            found.sine -= times;
        }
    }
    return as_line(found.angle, x) ? std::optional(found) : std::nullopt;
}

Expr log_abs(const Expr &expr)
{
    return SymEngine::log(SymEngine::abs(expr));
}

std::optional<IntegralFormula> closed(const char *rule, const Expr &antiderivative)
{
    return IntegralFormula{rule, antiderivative, SymEngine::zero, Expr()};
}

std::optional<IntegralFormula> circular_formula(const Expr &f, const Var &x)
{
    const auto powers = circular_powers(f, x);
    if (!powers) {
        return std::nullopt;
    }
    const auto &angle = powers->angle;
    const auto is = [&](int sine, int cosine) { return powers->sine == sine && powers->cosine == cosine; };
    Expr table;
    if (is(0, -1)) {
        table = log_abs(add(SymEngine::sec(angle), SymEngine::tan(angle)));
    } else if (is(-1, 0)) {
        table = neg(log_abs(add(SymEngine::csc(angle), SymEngine::cot(angle))));
    } else if (is(-1, 1)) {
        table = log_abs(SymEngine::sin(angle));
    } else if (is(0, -2)) {
        table = SymEngine::tan(angle);
    } else if (is(-2, 0)) {
        table = neg(SymEngine::cot(angle));
    } else if (is(1, -2)) {
        table = SymEngine::sec(angle);
    } else if (is(-2, 1)) {
        table = neg(SymEngine::csc(angle));
    } else {
        return std::nullopt;
    }
    return closed(eq(*angle, *x) ? "trig_rule" : "linear_substitution", div(table, as_line(angle, x)->slope));
}

std::optional<IntegralFormula> hyperbolic_formula(const Expr &f, const Var &x)
{
    const auto [base, power] = base_and_exponent(f);
    long long exponent = 0;
    if (!is_hyperbolic(*base) || !small_integer(power, exponent)) {
        return std::nullopt;
    }
    const auto angle = argument(base);
    const auto line = as_line(angle, x);
    if (!line) {
        return std::nullopt;
    }
    const bool sinh = is_a<SymEngine::Sinh>(*base);
    const bool cosh = is_a<SymEngine::Cosh>(*base);
    Expr table;
    if (exponent == 1 && sinh) {
        table = SymEngine::cosh(angle);
    } else if (exponent == 1 && cosh) {
        table = SymEngine::sinh(angle);
    } else if (exponent == 1 && is_a<SymEngine::Tanh>(*base)) {
        table = SymEngine::log(SymEngine::cosh(angle));
    } else if (exponent == 1 && is_a<SymEngine::Coth>(*base)) {
        table = log_abs(SymEngine::sinh(angle));
    } else if ((exponent == 2 && is_a<SymEngine::Sech>(*base)) || (exponent == -2 && cosh)) {
        table = SymEngine::tanh(angle);
    } else if ((exponent == 2 && is_a<SymEngine::Csch>(*base)) || (exponent == -2 && sinh)) {
        table = neg(SymEngine::coth(angle));
    } else {
        return std::nullopt;
    }
    return closed(eq(*angle, *x) ? "hyperbolic_rule" : "linear_substitution", div(table, line->slope));
}

// exp(a*x)*sin(b*x): by parts twice, the integral comes back.
std::optional<IntegralFormula> cyclic_formula(const Expr &f, const Var &x)
{
    const auto factors = factors_of(f);
    if (factors.size() != 2) {
        return std::nullopt;
    }
    for (int i = 0; i < 2; ++i) {
        const auto &wave = factors[i];
        const auto [base, exponent] = base_and_exponent(factors[1 - i]);
        const bool sine = is_a<SymEngine::Sin>(*wave);
        if ((!sine && !is_a<SymEngine::Cos>(*wave)) || depends(base, x)) {
            continue;
        }
        const auto growth = as_line(exponent, x);
        const auto turn = as_line(argument(wave), x);
        if (!growth || !turn) {
            continue;
        }
        const auto rate = mul(SymEngine::log(base), growth->slope);
        const auto &angle = argument(wave);
        const auto exponential = factors[1 - i];
        const auto ratio = div(turn->slope, square(rate));
        const auto other = sine ? mul(neg(ratio), SymEngine::cos(angle)) : mul(ratio, SymEngine::sin(angle));
        return IntegralFormula{
            "cyclic_by_parts",
            add(div(mul(exponential, wave), rate), mul(exponential, other)),
            neg(square(div(turn->slope, rate))),
            f,
        };
    }
    return std::nullopt;
}

bool is_real_and_exact(const Expr &expr)
{
    return !SymEngine::is_a_Number(*expr)
        || (down_cast<const SymEngine::Number &>(*expr).is_exact() && !is_a<SymEngine::Complex>(*expr));
}

bool is_negative_number(const Expr &expr)
{
    return SymEngine::is_a_Number(*expr) && down_cast<const SymEngine::Number &>(*expr).is_negative();
}

// Null when expr is not a square as it is written.
Expr root_of_square(const Expr &expr)
{
    if (SymEngine::is_a_Number(*expr)) {
        return down_cast<const SymEngine::Number &>(*expr).is_positive() ? SymEngine::sqrt(expr) : Expr();
    }
    if (is_a<SymEngine::Pow>(*expr)) {
        const auto [base, exponent] = base_and_exponent(expr);
        const auto half = div(exponent, integer(2));
        return is_a<SymEngine::Integer>(*half) ? pow(base, half) : Expr();
    }
    if (is_a<SymEngine::Mul>(*expr)) {
        Expr root = one;
        for (const auto &factor : expr->get_args()) {
            const auto each = root_of_square(factor);
            if (each.is_null()) {
                return each;
            }
            root = mul(root, each);
        }
        return root;
    }
    return Expr();
}

// 2*abs(a) for 4*a**2.
Expr positive_root(const Expr &expr)
{
    const auto root = SymEngine::is_a_Number(*expr) ? Expr() : root_of_square(expr);
    if (root.is_null()) {
        return SymEngine::sqrt(expr);
    }
    const Expr number = is_a<SymEngine::Mul>(*root) ? Expr(down_cast<const SymEngine::Mul &>(*root).get_coef()) : Expr(one);
    return mul(number, SymEngine::abs(div(root, number)));
}

// polynomial*q**(k/2)/x**pole for a quadratic q:
// Q*sqrt(q) + Integral(A/sqrt(q) + B/(x*sqrt(q))), where Q has powers of 1/x
// when there is a pole.
std::optional<IntegralFormula> radical_formula(const Expr &f, const Var &x)
{
    Expr quadratic;
    Expr polynomial = one;
    long long twice_exponent = 0;
    long long pole = 0;
    for (const auto &factor : factors_of(f)) {
        const auto [base, exponent] = base_and_exponent(factor);
        long long times = 0;
        if (is_a<SymEngine::Rational>(*exponent)) {
            if (!quadratic.is_null() || !small_integer(mul(exponent, integer(2)), twice_exponent)) {
                return std::nullopt;
            }
            quadratic = base;
        } else if (eq(*base, *x) && small_integer(exponent, times) && times < 0) {
            pole = -times;
        } else {
            polynomial = mul(polynomial, factor);
        }
    }
    if (quadratic.is_null() || twice_exponent < (pole > 0 ? -1 : -3) || twice_exponent > 9 || pole > 32
        || !depends(quadratic, x)
        || !SymEngine::is_polynomial(*quadratic, {x}) || !SymEngine::is_polynomial(*polynomial, {x})) {
        return std::nullopt;
    }
    const auto q = coefficients_of(quadratic, x);
    if (q.size() != 3 || !SymEngine::is_a_Number(*q[2]) || !std::all_of(q.begin(), q.end(), is_real_and_exact)) {
        return std::nullopt;
    }
    const auto &a = q[2];
    const auto &b = q[1];
    const auto &c = q[0];
    const auto discriminant = SymEngine::expand(sub(mul(b, b), mul(integer(4), mul(a, c))));
    if (eq(*discriminant, *SymEngine::zero)) {
        return std::nullopt;
    }
    const auto root = SymEngine::sqrt(quadratic);
    const auto slope = add(mul(integer(2), mul(a, x)), b);

    if (twice_exponent == -3) {
        const auto p = coefficients_of(polynomial, x);
        if (p.size() > 2) {
            return std::nullopt;
        }
        const Expr p1 = p.size() == 2 ? p[1] : Expr(SymEngine::zero);
        const auto left = sub(p[0], div(mul(p1, b), mul(integer(2), a)));
        const auto top = sub(neg(div(p1, a)), mul(div(mul(integer(2), left), discriminant), slope));
        return closed("reduction_formula", div(SymEngine::expand(top), root));
    }

    const auto whole = expand_polynomial(mul(polynomial, pow(quadratic, integer((twice_exponent + 1) / 2))), x);
    const auto p = coefficients_of(whole, x);
    if (p.size() > 33) {
        return std::nullopt;
    }
    if (p.size() == 1 && pole == 0) {
        const bool opens_up = down_cast<const SymEngine::Number &>(*a).is_positive();
        const bool negative = is_negative_number(discriminant);
        if (!opens_up && negative) {
            return std::nullopt;
        }
        const auto scale = SymEngine::sqrt(opens_up ? a : neg(a));
        if (!opens_up) {
            const auto sine = SymEngine::expand(div(neg(slope), positive_root(discriminant)));
            return closed("inverse_trig_rule", div(SymEngine::asin(sine), scale));
        }
        const auto inside = add(add(x, div(b, mul(integer(2), a))), div(root, scale));
        return closed("inverse_hyperbolic_rule", div(negative ? SymEngine::log(inside) : log_abs(inside), scale));
    }

    // The integrand is the sum of the terms known(j)*x**j over sqrt(q), and
    // the derivative of x**j*sqrt(q) is
    // (a*(j + 1)*x**(j + 1) + b*(j + 1/2)*x**j + c*j*x**(j - 1))/sqrt(q).
    const auto half = div(one, integer(2));
    const auto top = static_cast<long long>(p.size()) - 1 - pole;
    const auto known = [&](long long j) {
        return j < -pole || j > top ? Expr(SymEngine::zero) : p[static_cast<std::size_t>(j + pole)];
    };
    std::map<long long, Expr> outside;
    const auto taken = [&](const Expr &coefficient, long long j) {
        const auto found = outside.find(j);
        return found == outside.end() ? Expr(SymEngine::zero) : mul(coefficient, found->second);
    };
    const auto left = [&](long long j) {
        const auto k = integer(j);
        const auto rest = sub(sub(known(j), taken(mul(a, k), j - 1)), taken(mul(b, add(k, half)), j));
        return SymEngine::expand(sub(rest, taken(mul(c, add(k, one)), j + 1)));
    };
    for (auto j = top; j >= 1; --j) {
        outside[j - 1] = div(left(j), mul(a, integer(j)));
    }
    const bool through_zero = eq(*c, *SymEngine::zero);
    for (auto j = -pole; j <= (through_zero ? -1 : -2); ++j) {
        if (through_zero) {
            outside[j] = div(left(j), mul(b, add(integer(j), half)));
        } else {
            outside[j + 1] = div(left(j), mul(c, integer(j + 1)));
        }
    }
    const auto over_root = left(0);
    const auto over_root_and_x = pole == 0 ? Expr(SymEngine::zero) : left(-1);
    std::vector<Expr> numerator;
    const auto lowest = outside.empty() ? 0 : std::min(outside.begin()->first, 0LL);
    for (auto j = lowest; !outside.empty() && j <= outside.rbegin()->first; ++j) {
        numerator.push_back(taken(one, j));
    }
    if (std::all_of(numerator.begin(), numerator.end(), [](const auto &each) { return eq(*each, *SymEngine::zero); })) {
        return std::nullopt;
    }
    const auto direct = mul(mul(polynomial_from(numerator, x), pow(x, integer(lowest))), root);
    const auto first = pow(quadratic, neg(half));
    const auto second = div(first, x);
    if (eq(*over_root_and_x, *SymEngine::zero)) {
        return eq(*over_root, *SymEngine::zero)
            ? closed("reduction_formula", direct)
            : IntegralFormula{"reduction_formula", direct, over_root, first};
    }
    if (eq(*over_root, *SymEngine::zero)) {
        return IntegralFormula{"reduction_formula", direct, over_root_and_x, second};
    }
    return IntegralFormula{
        "reduction_formula", direct, one, add(mul(over_root, first), mul(over_root_and_x, second))
    };
}

std::optional<IntegralFormula> parametric_formula(const Expr &f, const Var &x)
{
    if (!is_a<SymEngine::Pow>(*f) || !eq(*base_and_exponent(f).second, *minus_one)) {
        return std::nullopt;
    }
    const auto quadratic = parametric_quadratic(base_and_exponent(f).first, x);
    if (!quadratic || quadratic->has_roots) {
        return std::nullopt;
    }
    return closed(
        "inverse_trig_rule",
        div(SymEngine::atan(div(x, quadratic->root)), mul(quadratic->leading, quadratic->root))
    );
}

Expr power_of(const Expr &base, int exponent)
{
    return pow(base, integer(exponent));
}

// sin**2 = 1 - cos**2 in the other direction when `sine` is false.
Expr with_one_function(const CircularPowers &powers, bool sine)
{
    const auto &replaced = sine ? powers.sine : powers.cosine;
    const auto &kept = sine ? powers.cosine : powers.sine;
    const auto function = sine ? SymEngine::cos(powers.angle) : SymEngine::sin(powers.angle);
    const auto reciprocal = sine ? SymEngine::sec(powers.angle) : SymEngine::csc(powers.angle);
    Expr sum = SymEngine::zero;
    const auto expanded = SymEngine::expand(power_of(sub(one, square(SymEngine::symbol("__mathsdk_c"))), replaced / 2));
    const auto coefficients = coefficients_of(expanded, SymEngine::symbol("__mathsdk_c"));
    for (std::size_t i = 0; i < coefficients.size(); ++i) {
        const auto exponent = kept + static_cast<int>(i);
        const auto power = exponent < 0 ? power_of(reciprocal, -exponent) : power_of(function, exponent);
        sum = add(sum, mul(coefficients[i], power));
    }
    return sum;
}

std::optional<RewrittenIntegrand> rewritten_circular(const Expr &f, const Var &x)
{
    const auto powers = circular_powers(f, x);
    if (!powers || powers->sine % 2 != 0 || powers->cosine % 2 != 0) {
        return std::nullopt;
    }
    const auto [angle, sine, cosine] = *powers;
    if (sine >= 0 && cosine >= 0) {
        const auto wave = SymEngine::cos(SymEngine::expand(mul(integer(2), angle)));
        const auto half = div(one, integer(2));
        return RewrittenIntegrand{
            "power_reduction",
            SymEngine::expand(mul(
                power_of(sub(half, mul(half, wave)), sine / 2), power_of(add(half, mul(half, wave)), cosine / 2)
            )),
        };
    }
    if (sine + cosine >= 0) {
        return RewrittenIntegrand{"pythagorean_identity", with_one_function(*powers, sine > 0)};
    }
    return std::nullopt;
}

// sin(2*x)*cos(3*x)
std::optional<RewrittenIntegrand> product_to_sum(const Expr &f, const Var &x)
{
    Expr first;
    Expr second;
    for (const auto &factor : factors_of(f)) {
        const auto [base, power] = base_and_exponent(factor);
        long long exponent = 0;
        if (!(is_a<SymEngine::Sin>(*base) || is_a<SymEngine::Cos>(*base)) || !small_integer(power, exponent)
            || exponent < 1 || exponent > 8 || !as_line(argument(base), x)) {
            return std::nullopt;
        }
        if (first.is_null()) {
            first = base;
        } else if (second.is_null() && !eq(*argument(first), *argument(base))) {
            second = base;
        }
    }
    if (first.is_null() || second.is_null()) {
        return std::nullopt;
    }
    if (is_a<SymEngine::Cos>(*first)) {
        std::swap(first, second);
    }
    const auto plus = SymEngine::expand(add(argument(first), argument(second)));
    const auto minus = SymEngine::expand(sub(argument(first), argument(second)));
    Expr sum;
    if (is_a<SymEngine::Cos>(*first)) {
        sum = add(SymEngine::cos(minus), SymEngine::cos(plus));
    } else if (is_a<SymEngine::Sin>(*second)) {
        sum = sub(SymEngine::cos(minus), SymEngine::cos(plus));
    } else {
        sum = add(SymEngine::sin(plus), SymEngine::sin(minus));
    }
    const auto left = div(div(f, first), second);
    return RewrittenIntegrand{"product_to_sum", SymEngine::expand(mul(div(sum, integer(2)), left))};
}

std::optional<RewrittenIntegrand> rewritten_hyperbolic(const Expr &f, const Var &x)
{
    std::vector<Expr> functions;
    collect(f, [](const Expr &each) { return is_hyperbolic(*each); }, functions);
    if (functions.empty()
        || !std::all_of(functions.begin(), functions.end(), [&](const auto &each) { return as_line(argument(each), x); })) {
        return std::nullopt;
    }
    if (is_a<SymEngine::Pow>(*f) && eq(*base_and_exponent(f).second, *integer(2))) {
        const auto &base = functions.front();
        const auto twice = SymEngine::cosh(SymEngine::expand(mul(integer(2), argument(base))));
        const auto half = div(one, integer(2));
        if (is_a<SymEngine::Sinh>(*base) || is_a<SymEngine::Cosh>(*base)) {
            const Expr shift = is_a<SymEngine::Sinh>(*base) ? neg(half) : Expr(half);
            return RewrittenIntegrand{"power_reduction", add(mul(half, twice), shift)};
        }
        if (is_a<SymEngine::Tanh>(*base)) {
            return RewrittenIntegrand{"pythagorean_identity", sub(one, square(SymEngine::sech(argument(base))))};
        }
        if (is_a<SymEngine::Coth>(*base)) {
            return RewrittenIntegrand{"pythagorean_identity", add(one, square(SymEngine::csch(argument(base))))};
        }
    }
    SymEngine::map_basic_basic exponentials;
    for (const auto &function : functions) {
        exponentials[function] = in_exponentials(down_cast<const SymEngine::OneArgFunction &>(*function));
    }
    return RewrittenIntegrand{"exponential_form", SymEngine::expand(SymEngine::subs(f, exponentials))};
}

bool has_big_power_of_sum(const Expr &expr)
{
    if (is_a<SymEngine::Pow>(*expr)) {
        const auto [base, power] = base_and_exponent(expr);
        long long exponent = 0;
        if (is_a<SymEngine::Add>(*base) && small_integer(power, exponent) && std::abs(exponent) > 8) {
            return true;
        }
    }
    const auto args = expr->get_args();
    return std::any_of(args.begin(), args.end(), has_big_power_of_sum);
}

std::optional<NewVariable> circular_variable(const Expr &f, const Var &x, const Var &u)
{
    const auto powers = circular_powers(f, x);
    if (!powers) {
        return std::nullopt;
    }
    const auto [angle, sine, cosine] = *powers;
    const auto scale = div(one, as_line(angle, x)->slope);
    const auto rational = [&](const Expr &base, int exponent, int other) {
        const auto power = power_of(base, exponent);
        return mul(exponent > 0 ? SymEngine::expand(power) : power, power_of(u, other));
    };
    const auto unit = sub(one, square(u));
    const bool sine_odd = sine % 2 != 0;
    const bool cosine_odd = cosine % 2 != 0;
    // A positive odd power leaves a polynomial in the other function.
    if (sine_odd && (sine > 0 || !cosine_odd || cosine < 0)) {
        return NewVariable{neg(scale), rational(unit, (sine - 1) / 2, cosine), SymEngine::cos(angle)};
    }
    if (cosine_odd) {
        return NewVariable{scale, rational(unit, (cosine - 1) / 2, sine), SymEngine::sin(angle)};
    }
    if (sine + cosine > -2) {
        return std::nullopt;
    }
    const auto left = -(sine + cosine) / 2 - 1;
    const auto unit_plus = add(one, square(u));
    if (cosine >= 0) {
        return NewVariable{neg(scale), rational(unit_plus, left, cosine), SymEngine::cot(angle)};
    }
    return NewVariable{scale, rational(unit_plus, left, sine), SymEngine::tan(angle)};
}

// x**3*exp(x**2) as (1/2)*u*exp(u)
std::optional<NewVariable> power_variable(const Expr &f, const Var &x, const Var &u)
{
    std::vector<Expr> powers;
    const auto is_power = [&](const Expr &each) {
        const auto [base, exponent] = base_and_exponent(each);
        return eq(*base, *x) && is_a<SymEngine::Integer>(*exponent);
    };
    for (long long k = 6; k >= 2; --k) {
        const auto left = mul(f, pow(x, integer(1 - k)));
        powers.clear();
        collect(left, is_power, powers);
        SymEngine::map_basic_basic in_u;
        for (const auto &each : powers) {
            const auto exponent = div(base_and_exponent(each).second, integer(k));
            if (is_a<SymEngine::Integer>(*exponent)) {
                in_u[each] = pow(u, exponent);
            }
        }
        if (powers.empty() || in_u.size() != powers.size()) {
            continue;
        }
        const auto outer = SymEngine::subs(left, in_u);
        if (!depends(outer, x)) {
            return NewVariable{div(one, integer(k)), outer, pow(x, integer(k))};
        }
    }
    return std::nullopt;
}

// cos(x)/(1 + sin(x)**2) as 1/(1 + u**2)
std::optional<NewVariable> function_variable(const Expr &f, const Var &x, const Var &u)
{
    std::vector<Expr> functions;
    collect(f, is_circular, functions);
    SymEngine::map_basic_basic in_sines;
    for (const auto &function : functions) {
        const auto sine = SymEngine::sin(argument(function));
        const auto cosine = SymEngine::cos(argument(function));
        in_sines[function] = is_a<SymEngine::Tan>(*function) ? div(sine, cosine)
            : is_a<SymEngine::Cot>(*function)                ? div(cosine, sine)
            : is_a<SymEngine::Sec>(*function)                ? div(one, cosine)
            : is_a<SymEngine::Csc>(*function)                ? div(one, sine)
                                                             : function;
    }
    const auto in_two = SymEngine::subs(f, in_sines);
    for (const auto &function : functions) {
        const auto angle = argument(function);
        const auto line = as_line(angle, x);
        if (!line) {
            continue;
        }
        for (const auto &[inner, slope] : {
                 std::pair<Expr, Expr>{SymEngine::sin(angle), SymEngine::cos(angle)},
                 std::pair<Expr, Expr>{SymEngine::cos(angle), neg(SymEngine::sin(angle))},
             }) {
            const auto outer = SymEngine::subs(div(in_two, slope), {{inner, u}});
            if (!depends(outer, x)) {
                return NewVariable{div(one, line->slope), outer, inner};
            }
        }
    }
    return std::nullopt;
}

// x*log(x + 1)**2 as (u - 1)*log(u)**2
std::optional<NewVariable> shifted_variable(const Expr &f, const Var &x, const Var &u)
{
    std::vector<Expr> logarithms;
    collect(f, [](const Expr &each) { return is_a<SymEngine::Log>(*each); }, logarithms);
    if (logarithms.size() != 1 || has_big_power_of_sum(f)) {
        return std::nullopt;
    }
    const auto inner = argument(logarithms.front());
    const auto line = as_line(inner, x);
    if (!line || eq(*inner, *x)) {
        return std::nullopt;
    }
    const auto old = div(sub(u, line->intercept), line->slope);
    const auto outer = SymEngine::subs(SymEngine::subs(f, {{logarithms.front(), SymEngine::log(u)}}), {{x, old}});
    return NewVariable{div(one, line->slope), SymEngine::expand(outer), inner};
}

struct LineRatio
{
    Line top;
    Line bottom;
    Expr determinant;
};

// (1 - x)/x, and also 1 - x over 1.
std::optional<LineRatio> as_line_ratio(const Expr &expr, const Var &x)
{
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*expr)) {
        if (is_a<SymEngine::Rational>(*power->get_args().back()) && depends(power, x)) {
            return std::nullopt;
        }
    }
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(expr, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    const auto line = [&](const Expr &each) {
        return depends(each, x) ? as_line(each, x) : std::optional(Line{SymEngine::zero, each});
    };
    const auto top = line(numerator);
    const auto bottom = line(denominator);
    if (!top || !bottom) {
        return std::nullopt;
    }
    const auto determinant = SymEngine::expand(
        sub(mul(top->slope, bottom->intercept), mul(top->intercept, bottom->slope))
    );
    return eq(*determinant, *SymEngine::zero) ? std::nullopt : std::optional(LineRatio{*top, *bottom, determinant});
}

// 1/(x*sqrt(q)) as 2/(u**2 - 4*c), for q = a*x**2 + b*x + c.
std::optional<NewVariable> quadratic_root_variable(const Expr &f, const Var &x, const Var &u)
{
    const auto [quadratic, exponent] = base_and_exponent(mul(f, x));
    if (!eq(*exponent, *div(minus_one, integer(2))) || !SymEngine::is_polynomial(*quadratic, {x})) {
        return std::nullopt;
    }
    const auto q = coefficients_of(quadratic, x);
    if (q.size() != 3 || eq(*q[0], *SymEngine::zero)) {
        return std::nullopt;
    }
    const auto twice = mul(integer(2), q[0]);
    return NewVariable{
        integer(2),
        div(one, sub(square(u), mul(integer(2), twice))),
        div(add(mul(q[1], x), twice), SymEngine::sqrt(quadratic)),
    };
}

// sqrt(x) and the other roots of one linear expression, or of the quotient of
// two.
int depth_of_roots(const Expr &f, const Var &x)
{
    if (!depends(f, x)) {
        return 0;
    }
    int depth = 0;
    const auto args = f->get_args();
    for (const auto &arg : args) {
        depth = std::max(depth, depth_of_roots(arg, x));
    }
    return depth + (is_a<SymEngine::Pow>(*f) && is_a<SymEngine::Rational>(*args.back()));
}

std::optional<NewVariable> root_variable(const Expr &f, const Var &x, const Var &u)
{
    // Each one doubles the degree of what is left to integrate.
    constexpr int most_roots = 6;
    if (depth_of_roots(f, x) > most_roots) {
        return std::nullopt;
    }
    std::vector<Expr> roots;
    collect(f, [&](const Expr &each) {
        const auto [base, exponent] = base_and_exponent(each);
        return is_a<SymEngine::Rational>(*exponent) && depends(base, x) && as_line_ratio(base, x);
    }, roots);
    if (roots.empty()) {
        return std::nullopt;
    }
    const auto inner = base_and_exponent(roots.front()).first;
    long long index = 1;
    for (const auto &root : roots) {
        const auto [base, exponent] = base_and_exponent(root);
        long long denominator = 0;
        if (!eq(*base, *inner)
            || !small_integer(down_cast<const SymEngine::Rational &>(*exponent).get_den(), denominator)
            || denominator > 12) {
            return std::nullopt;
        }
        index = std::lcm(index, denominator);
    }
    if (index > 12) {
        return std::nullopt;
    }
    const auto [top, bottom, determinant] = *as_line_ratio(inner, x);
    SymEngine::map_basic_basic in_u;
    for (const auto &root : roots) {
        in_u[root] = pow(u, mul(base_and_exponent(root).second, integer(index)));
    }
    const auto power = pow(u, integer(index));
    const bool flip = !eq(*bottom.slope, *SymEngine::zero) && !SymEngine::could_extract_minus(*bottom.slope);
    const Expr sign = flip ? minus_one : one;
    const auto under = SymEngine::expand(mul(sign, sub(top.slope, mul(bottom.slope, power))));
    const auto old = div(mul(sign, sub(mul(bottom.intercept, power), top.intercept)), under);
    auto outer = SymEngine::subs(f, in_u);
    outer = SymEngine::subs(outer, {{inner, power}});
    outer = SymEngine::subs(outer, {{x, old}});
    const auto scale = div(determinant, square(under));
    const bool is_line = !depends(scale, u);
    return NewVariable{
        mul(integer(index), is_line ? scale : determinant),
        mul(mul(outer, pow(u, integer(index - 1))), is_line ? Expr(one) : pow(under, integer(-2))),
        pow(inner, div(one, integer(index))),
    };
}

// exp(x)/(exp(2*x) + 1) as 1/(u**2 + 1)
std::optional<NewVariable> exponential_variable(const Expr &f, const Var &x, const Var &u)
{
    std::vector<Expr> exponentials;
    collect(f, [&](const Expr &each) {
        const auto [base, exponent] = base_and_exponent(each);
        return is_a<SymEngine::Pow>(*each) && !depends(base, x) && depends(exponent, x);
    }, exponentials);
    if (exponentials.empty()) {
        return std::nullopt;
    }
    const auto base = base_and_exponent(exponentials.front()).first;
    long long numerator = 0;
    long long denominator = 1;
    std::vector<Line> lines;
    for (const auto &each : exponentials) {
        const auto line = as_line(base_and_exponent(each).second, x);
        long long top = 0;
        long long bottom = 1;
        if (!eq(*base_and_exponent(each).first, *base) || !line || !SymEngine::is_a_Number(*line->slope)) {
            return std::nullopt;
        }
        if (is_a<SymEngine::Rational>(*line->slope)) {
            const auto &slope = down_cast<const SymEngine::Rational &>(*line->slope);
            if (!small_integer(slope.get_num(), top) || !small_integer(slope.get_den(), bottom)) {
                return std::nullopt;
            }
        } else if (!small_integer(line->slope, top)) {
            return std::nullopt;
        }
        if (std::abs(top) > 64 || bottom > 64 || denominator > 4096) {
            return std::nullopt;
        }
        const auto common = std::lcm(denominator, bottom);
        numerator = std::gcd(numerator * (common / denominator), top * (common / bottom));
        denominator = common;
        lines.push_back(*line);
    }
    const auto step = div(integer(numerator), integer(denominator));
    SymEngine::map_basic_basic in_u;
    for (std::size_t i = 0; i < exponentials.size(); ++i) {
        in_u[exponentials[i]] = mul(pow(base, lines[i].intercept), pow(u, div(lines[i].slope, step)));
    }
    const auto outer = SymEngine::subs(f, in_u);
    if (depends(outer, x)) {
        return std::nullopt;
    }
    return NewVariable{div(one, mul(step, SymEngine::log(base))), div(outer, u), pow(base, mul(step, x))};
}

// sin(log(x)) as sin(u)*exp(u)
std::optional<NewVariable> logarithm_variable(const Expr &f, const Var &x, const Var &u)
{
    std::vector<Expr> logarithms;
    collect(f, [](const Expr &each) { return is_a<SymEngine::Log>(*each); }, logarithms);
    if (logarithms.size() != 1) {
        return std::nullopt;
    }
    const auto line = as_line(argument(logarithms.front()), x);
    if (!line) {
        return std::nullopt;
    }
    const auto old = div(sub(exponential_of(u), line->intercept), line->slope);
    const auto outer = SymEngine::subs(SymEngine::subs(f, {{logarithms.front(), u}}), {{x, old}});
    return NewVariable{div(one, line->slope), mul(outer, exponential_of(u)), logarithms.front()};
}

// 1/(1 + cos(x)), a fraction in the tangent of half the angle.
std::optional<NewVariable> half_angle_variable(const Expr &f, const Var &x, const Var &u)
{
    std::vector<Expr> functions;
    collect(f, is_circular, functions);
    if (functions.empty() || has_big_power_of_sum(f)) {
        return std::nullopt;
    }
    const auto angle = argument(functions.front());
    const auto line = as_line(angle, x);
    if (!line) {
        return std::nullopt;
    }
    const auto twice = mul(integer(2), u);
    const auto plus = add(one, square(u));
    const auto minus = sub(one, square(u));
    SymEngine::map_basic_basic in_u;
    for (const auto &function : functions) {
        if (!eq(*argument(function), *angle)) {
            return std::nullopt;
        }
        in_u[function] = is_a<SymEngine::Sin>(*function) ? div(twice, plus)
            : is_a<SymEngine::Cos>(*function)            ? div(minus, plus)
            : is_a<SymEngine::Tan>(*function)            ? div(twice, minus)
            : is_a<SymEngine::Cot>(*function)            ? div(minus, twice)
            : is_a<SymEngine::Sec>(*function)            ? div(plus, minus)
                                                         : div(plus, twice);
    }
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(
        div(SymEngine::subs(f, in_u), plus), SymEngine::outArg(numerator), SymEngine::outArg(denominator)
    );
    if (depends(numerator, x) || depends(denominator, x)) {
        return std::nullopt;
    }
    return NewVariable{
        div(integer(2), line->slope),
        div(SymEngine::expand(numerator), SymEngine::expand(denominator)),
        SymEngine::tan(div(angle, integer(2))),
    };
}

template <class Found, class... Rules>
std::optional<Found> first_of(const Expr &f, const Var &x, Rules... rules)
{
    std::optional<Found> found;
    static_cast<void>(((found = rules(f, x)).has_value() || ...));
    return found;
}

} // namespace

bool is_hyperbolic(const SymEngine::Basic &function)
{
    return is_a<SymEngine::Sinh>(function) || is_a<SymEngine::Cosh>(function) || is_a<SymEngine::Tanh>(function)
        || is_a<SymEngine::Coth>(function) || is_a<SymEngine::Sech>(function) || is_a<SymEngine::Csch>(function);
}

Expr in_exponentials(const SymEngine::OneArgFunction &function)
{
    const auto up = exponential_of(function.get_arg());
    const auto down = exponential_of(neg(function.get_arg()));
    const auto sum = add(up, down);
    const auto difference = sub(up, down);
    const auto two = integer(2);
    return is_a<SymEngine::Sinh>(function) ? div(difference, two)
        : is_a<SymEngine::Cosh>(function)  ? div(sum, two)
        : is_a<SymEngine::Tanh>(function)  ? div(difference, sum)
        : is_a<SymEngine::Coth>(function)  ? div(sum, difference)
        : is_a<SymEngine::Sech>(function)  ? div(two, sum)
                                           : div(two, difference);
}

std::optional<ParametricQuadratic> parametric_quadratic(const Expr &poly, const Var &x)
{
    if (!SymEngine::is_polynomial(*poly, {x}) || SymEngine::free_symbols(*poly).size() < 2) {
        return std::nullopt;
    }
    const auto found = coefficients_of(poly, x);
    if (found.size() != 3 || !eq(*found[1], *SymEngine::zero)) {
        return std::nullopt;
    }
    const auto ratio = div(found[0], found[2]);
    const bool has_roots = SymEngine::could_extract_minus(*ratio);
    const auto root = root_of_square(has_roots ? neg(ratio) : ratio);
    return root.is_null() ? std::nullopt : std::optional(ParametricQuadratic{found[2], root, has_roots});
}

std::optional<IntegralFormula> integral_formula(const Expr &f, const Var &x)
{
    return first_of<IntegralFormula>(
        f, x, circular_formula, hyperbolic_formula, cyclic_formula, radical_formula, parametric_formula
    );
}

std::optional<RewrittenIntegrand> rewritten_integrand(const Expr &f, const Var &x)
{
    if (!has_big_power_of_sum(f)) {
        const auto expanded = SymEngine::expand(f);
        if (is_a<SymEngine::Add>(*expanded) && !eq(*expanded, *f)) {
            return RewrittenIntegrand{"expand", expanded};
        }
    }
    return first_of<RewrittenIntegrand>(f, x, rewritten_circular, product_to_sum, rewritten_hyperbolic);
}

std::vector<NewVariable> new_variables(const Expr &f, const Var &x, const Var &u)
{
    std::vector<NewVariable> found;
    for (const auto rule : {circular_variable, function_variable, power_variable, shifted_variable, root_variable,
                            quadratic_root_variable, exponential_variable, logarithm_variable, half_angle_variable}) {
        if (auto variable = rule(f, x, u)) {
            found.push_back(std::move(*variable));
        }
    }
    return found;
}

} // namespace mathsdk
