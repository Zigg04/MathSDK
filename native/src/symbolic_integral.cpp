#include "symbolic_integral.h"
#include "integral_rules.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{

namespace
{

using SymEngine::Basic;
using SymEngine::RCP;
using SymEngine::Symbol;

bool depends_on(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    return SymEngine::has_symbol(*expr, *x);
}

RCP<const Basic> noted(
    StepTrace *trace,
    const char *rule,
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    const RCP<const Basic> &result,
    std::vector<std::size_t> parts = {}
)
{
    if (trace != nullptr && !result.is_null()) {
        trace->add(rule, integral_str(expr, x), str(result), true);
        if (!parts.empty()) {
            trace->set_parts(trace->size() - 1, std::move(parts));
        }
    }
    return result;
}

void note_by_parts(StepTrace *trace, const RCP<const Basic> &u, const RCP<const Basic> &dv)
{
    if (trace != nullptr) {
        trace->set_data(trace->size() - 1, {{"u", str(u)}, {"dv", str(dv)}});
    }
}

RCP<const Basic> integrate(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
);

RCP<const Basic> integrate_by_basic_rules(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
);

RCP<const Basic> integrate_part(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth,
    std::vector<std::size_t> &parts
)
{
    const auto before = trace == nullptr ? 0 : trace->size();
    const auto result = integrate(expr, x, trace, depth + 1);
    if (trace != nullptr && trace->size() > before) {
        parts.push_back(trace->size() - 1);
    }
    return result;
}

RCP<const Symbol> new_variable(const RCP<const Basic> &expr)
{
    for (const auto *name : {"u", "t", "w", "v", "s"}) {
        const auto variable = SymEngine::symbol(name);
        if (!depends_on(expr, variable)) {
            return variable;
        }
    }
    return SymEngine::symbol("__mathsdk_u");
}

RCP<const Basic> power_rule(const RCP<const Basic> &base, const RCP<const Basic> &exponent)
{
    const auto new_exponent = SymEngine::add(exponent, SymEngine::one);
    return SymEngine::div(SymEngine::pow(base, new_exponent), new_exponent);
}

RCP<const Basic> linear_coefficient_inverse(
    const RCP<const Basic> &arg,
    const RCP<const Symbol> &x
)
{
    if (SymEngine::eq(*arg, *x)) {
        return SymEngine::one;
    }
    const auto derivative = SymEngine::diff(arg, x);
    if (depends_on(derivative, x)) {
        return SymEngine::RCP<const Basic>();
    }
    if (SymEngine::eq(*derivative, *SymEngine::zero)) {
        return SymEngine::RCP<const Basic>();
    }
    return SymEngine::div(SymEngine::one, derivative);
}


RCP<const Basic> linear_substitution(
    const RCP<const Basic> &arg,
    const RCP<const Symbol> &x,
    const RCP<const Basic> &table_antiderivative_of_arg
)
{
    const auto inverse_slope = linear_coefficient_inverse(arg, x);
    if (inverse_slope.is_null()) {
        return SymEngine::RCP<const Basic>();
    }
    return SymEngine::mul(inverse_slope, table_antiderivative_of_arg);
}

bool is_positive_number(const RCP<const Basic> &value)
{
    return SymEngine::is_a_Number(*value)
        && SymEngine::down_cast<const SymEngine::Number &>(*value).is_positive();
}

// a*x**2 + b*x + c with numbers as coefficients.
struct Quadratic
{
    RCP<const Basic> a;
    RCP<const Basic> b;
    RCP<const Basic> c;
    RCP<const Basic> discriminant;

    bool never_zero() const
    {
        return is_positive_number(SymEngine::neg(discriminant));
    }

    bool has_rational_roots() const
    {
        return SymEngine::is_a_Number(*SymEngine::sqrt(discriminant)) && !never_zero();
    }
};

std::optional<Quadratic> as_quadratic(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    if (!SymEngine::is_a<SymEngine::Add>(*expr) || !SymEngine::is_polynomial(*expr, SymEngine::set_basic{x})) {
        return std::nullopt;
    }
    std::vector<RCP<const Basic>> found;
    try {
        found = coefficients_of(expr, x);
    } catch (const SymEngine::NotImplementedError &) {
        return std::nullopt;
    }
    if (found.size() != 3 || !std::all_of(found.begin(), found.end(), [](const auto &each) {
            return SymEngine::is_a_Number(*each) && !SymEngine::is_a_Complex(*each);
        })) {
        return std::nullopt;
    }
    const auto discriminant = SymEngine::sub(
        SymEngine::mul(found[1], found[1]), SymEngine::mul(SymEngine::integer(4), SymEngine::mul(found[0], found[2]))
    );
    return Quadratic{found[2], found[1], found[0], discriminant};
}

bool always_positive(const RCP<const Basic> &expr, const RCP<const Symbol> &x);

bool never_negative(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto exponent = SymEngine::down_cast<const SymEngine::Pow &>(*expr).get_exp();
        const auto half = SymEngine::div(exponent, SymEngine::integer(2));
        const bool even_root = SymEngine::is_a<SymEngine::Rational>(*exponent)
            && SymEngine::down_cast<const SymEngine::Rational &>(*exponent).get_den()->as_integer_class() % 2 == 0;
        if (even_root || SymEngine::is_a<SymEngine::Integer>(*half)) {
            return true;
        }
    }
    if (SymEngine::is_a<SymEngine::Mul>(*expr)) {
        const auto factors = expr->get_args();
        return std::all_of(factors.begin(), factors.end(), [&](const auto &factor) { return never_negative(factor, x); });
    }
    return always_positive(expr, x);
}

bool always_positive(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    if (is_positive_number(expr) || SymEngine::is_a<SymEngine::Cosh>(*expr)) {
        return true;
    }
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto base = SymEngine::down_cast<const SymEngine::Pow &>(*expr).get_base();
        return is_positive_number(base) || SymEngine::eq(*base, *SymEngine::E);
    }
    if (SymEngine::is_a<SymEngine::Add>(*expr)) {
        const auto terms = expr->get_args();
        if (std::all_of(terms.begin(), terms.end(), [&](const auto &term) { return never_negative(term, x); })
            && std::any_of(terms.begin(), terms.end(), [&](const auto &term) { return always_positive(term, x); })) {
            return true;
        }
    }
    if (const auto quadratic = as_quadratic(expr, x)) {
        return is_positive_number(quadratic->a) && quadratic->never_zero();
    }
    const auto expanded = SymEngine::expand(expr);
    if (!SymEngine::is_a<SymEngine::Add>(*expanded)) {
        return false;
    }
    const auto &sum = SymEngine::down_cast<const SymEngine::Add &>(*expanded);
    if (!is_positive_number(sum.get_coef())) {
        return false;
    }
    for (const auto &term : sum.get_dict()) {
        if (!term.second->is_positive() || !SymEngine::is_a<SymEngine::Pow>(*term.first)) {
            return false;
        }
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*term.first);
        const auto half = SymEngine::div(power.get_exp(), SymEngine::integer(2));
        if (!SymEngine::eq(*power.get_base(), *x) || !SymEngine::is_a<SymEngine::Integer>(*half)
            || !is_positive_number(half)) {
            return false;
        }
    }
    return true;
}

void collect_abs(const RCP<const Basic> &expr, const RCP<const Symbol> &x, SymEngine::map_basic_basic &found)
{
    if (SymEngine::is_a<SymEngine::Abs>(*expr) && depends_on(expr, x)) {
        found[expr] = SymEngine::down_cast<const SymEngine::Abs &>(*expr).get_arg();
    }
    for (const auto &arg : expr->get_args()) {
        collect_abs(arg, x, found);
    }
}

RCP<const Basic> without_abs(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    SymEngine::map_basic_basic found;
    collect_abs(expr, x, found);
    return SymEngine::subs(expr, found);
}

RCP<const Basic> without_positive_abs(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    SymEngine::map_basic_basic found;
    collect_abs(expr, x, found);
    for (auto each = found.begin(); each != found.end();) {
        each = always_positive(each->second, x) ? std::next(each) : found.erase(each);
    }
    return SymEngine::subs(expr, found);
}

// sqrt(10)/5 for 2/5: one radical, where sqrt(2)/sqrt(5) would not cancel
// with it.
RCP<const Basic> single_root(const RCP<const Basic> &value)
{
    RCP<const Basic> numerator;
    RCP<const Basic> denominator;
    SymEngine::as_numer_denom(value, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    return SymEngine::div(SymEngine::sqrt(SymEngine::mul(numerator, denominator)), denominator);
}

// 1/(a*x**2 + b*x + c) without real roots, by writing the denominator as
// a*(x + shift)**2 + rest.
RCP<const Basic> arctangent(const RCP<const Basic> &base, const RCP<const Symbol> &x, StepTrace *trace)
{
    const auto quadratic = as_quadratic(base, x);
    if (!quadratic || !quadratic->never_zero()) {
        return SymEngine::RCP<const Basic>();
    }
    if (!is_positive_number(quadratic->a)) {
        const auto opposite = arctangent(SymEngine::expand(SymEngine::neg(base)), x, trace);
        return SymEngine::neg(opposite);
    }
    const auto &a = quadratic->a;
    const auto shift = SymEngine::div(quadratic->b, SymEngine::mul(SymEngine::integer(2), a));
    const auto rest = SymEngine::sub(quadratic->c, SymEngine::mul(a, SymEngine::mul(shift, shift)));
    auto line = SymEngine::add(x, shift);
    if (trace != nullptr && !SymEngine::eq(*line, *x)) {
        const auto square = wrap(ordered(line, x)) + "**2 + " + str(rest);
        trace->add(
            "complete_square",
            ordered(base, x),
            SymEngine::eq(*a, *SymEngine::one) ? square : wrap(str(a)) + "*" + square,
            true
        );
    }
    const auto area = SymEngine::mul(rest, a);
    const auto root = single_root(area);
    auto scale = SymEngine::div(root, rest);
    if (SymEngine::is_a<SymEngine::Rational>(*shift)) {
        const auto denominator = SymEngine::down_cast<const SymEngine::Rational &>(*shift).get_den();
        line = SymEngine::expand(SymEngine::mul(denominator, line));
        scale = SymEngine::div(scale, denominator);
    }
    return SymEngine::mul(SymEngine::div(root, area), SymEngine::atan(SymEngine::mul(line, scale)));
}

// 1/q**n for a quadratic q without rational roots, from 1/q**(n - 1).
RCP<const Basic> quadratic_reduction(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
    long long exponent = 0;
    const auto quadratic = as_quadratic(power.get_base(), x);
    if (!quadratic || quadratic->has_rational_roots() || !small_integer(power.get_exp(), exponent) || exponent > -2) {
        return SymEngine::RCP<const Basic>();
    }
    std::vector<std::size_t> parts;
    const auto lower = SymEngine::pow(power.get_base(), SymEngine::integer(exponent + 1));
    const auto rest = integrate_part(lower, x, trace, depth, parts);
    if (rest.is_null()) {
        return rest;
    }
    const auto n = -exponent;
    const auto scale = SymEngine::mul(SymEngine::integer(1 - n), quadratic->discriminant);
    const auto slope = SymEngine::expand(SymEngine::diff(power.get_base(), x));
    const auto direct = SymEngine::mul(SymEngine::expand(SymEngine::div(slope, scale)), lower);
    const auto factor = SymEngine::div(SymEngine::mul(SymEngine::integer(2 * (2 * n - 3)), quadratic->a), scale);
    return noted(
        trace, "reduction_formula", expr, x, SymEngine::add(direct, distributed(factor, rest)), parts
    );
}

// Functions whose derivative has only powers, so integration by parts
// differentiates them, and their whole powers.
bool simplifies_by_differentiating(const RCP<const Basic> &f)
{
    if (SymEngine::is_a<SymEngine::Pow>(*f)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*f);
        return SymEngine::is_a<SymEngine::Integer>(*power.get_exp()) && is_positive_number(power.get_exp())
            && simplifies_by_differentiating(power.get_base());
    }
    return SymEngine::is_a<SymEngine::Log>(*f) || SymEngine::is_a<SymEngine::ATan>(*f)
        || SymEngine::is_a<SymEngine::ACot>(*f) || SymEngine::is_a<SymEngine::ASin>(*f)
        || SymEngine::is_a<SymEngine::ACos>(*f) || SymEngine::is_a<SymEngine::ASinh>(*f)
        || SymEngine::is_a<SymEngine::ACosh>(*f) || SymEngine::is_a<SymEngine::ATanh>(*f);
}

bool has_inverse_function(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    if (!depends_on(expr, x)) {
        return false;
    }
    const auto args = expr->get_args();
    return simplifies_by_differentiating(expr)
        || std::any_of(args.begin(), args.end(), [&](const auto &arg) { return has_inverse_function(arg, x); });
}

// x for exp(log(x)) and for log(exp(x)), which SymEngine keeps.
RCP<const Basic> without_inverse_pairs(const RCP<const Basic> &expr)
{
    SymEngine::map_basic_basic simpler;
    for (const auto &arg : expr->get_args()) {
        const auto each = without_inverse_pairs(arg);
        if (!SymEngine::eq(*each, *arg)) {
            simpler[arg] = each;
        }
    }
    const auto inside = simpler.empty() ? expr : SymEngine::subs(expr, simpler);
    if (SymEngine::is_a<SymEngine::Pow>(*inside)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*inside);
        if (SymEngine::eq(*power.get_base(), *SymEngine::E)
            && !SymEngine::atoms<SymEngine::Log>(*power.get_exp()).empty()) {
            return exponential_of(power.get_exp());
        }
    }
    if (SymEngine::is_a<SymEngine::Log>(*inside)) {
        auto arg = SymEngine::down_cast<const SymEngine::Log &>(*inside).get_arg();
        if (SymEngine::is_a<SymEngine::Abs>(*arg)) {
            arg = SymEngine::down_cast<const SymEngine::Abs &>(*arg).get_arg();
        }
        if (SymEngine::is_a<SymEngine::Pow>(*arg)) {
            const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*arg);
            if (SymEngine::eq(*power.get_base(), *SymEngine::E)) {
                return power.get_exp();
            }
        }
    }
    return inside;
}

void collect_simpler_sums(const RCP<const Basic> &expr, const RCP<const Symbol> &x, SymEngine::map_basic_basic &found)
{
    if (SymEngine::is_a<SymEngine::Add>(*expr) && depends_on(expr, x)) {
        RCP<const Basic> numerator;
        RCP<const Basic> denominator;
        SymEngine::as_numer_denom(expr, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        const auto top = SymEngine::expand(numerator);
        if (!depends_on(top, x)) {
            found[expr] = SymEngine::div(top, denominator);
            return;
        }
    }
    for (const auto &arg : expr->get_args()) {
        collect_simpler_sums(arg, x, found);
    }
}

// 1/x for 1 + (1 - x)/x
RCP<const Basic> with_simpler_sums(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    SymEngine::map_basic_basic found;
    collect_simpler_sums(expr, x, found);
    return SymEngine::subs(expr, found);
}

// The integrals one call has under way, or has given up on. Integration by
// parts and changes of variable can lead back to one of them.
struct Search
{
    SymEngine::set_basic tried;
    int integrals = 0;
    // For the integrand and its terms, and not for the integrals they lead to.
    IntegralMethod method = IntegralMethod::any;
    bool is_method_used = false;
    bool names_variable = false;
};

thread_local Search search;

// The integral of factor*outer(inner)*inner' from the one of outer(u), whose
// steps are only written when it takes more than one or its method was chosen.
RCP<const Basic> integrate_in_new_variable(
    const char *rule,
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    const RCP<const Basic> &factor,
    const RCP<const Basic> &outer,
    const RCP<const Symbol> &u,
    const RCP<const Basic> &inner,
    StepTrace *trace,
    int depth
)
{
    StepTrace steps;
    const bool names_variable = std::exchange(search.names_variable, false);
    const auto antiderivative = integrate(outer, u, trace == nullptr ? nullptr : &steps, depth + 1);
    search.names_variable = names_variable;
    if (antiderivative.is_null()) {
        return antiderivative;
    }
    std::vector<std::size_t> parts;
    if (steps.size() > 1 || (names_variable && !steps.empty())) {
        const auto scale = SymEngine::eq(*factor, *SymEngine::one) ? ""
            : SymEngine::eq(*factor, *SymEngine::minus_one)      ? "-"
                                                                 : wrap(str(factor)) + "*";
        trace->add("change_variable", u->get_name() + " = " + str(inner), scale + integral_str(outer, u), true);
        trace->append(steps);
        parts.push_back(trace->size() - 1);
    }
    const auto in_x = without_inverse_pairs(with_simpler_sums(SymEngine::subs(antiderivative, {{u, inner}}), x));
    auto result = distributed(factor, without_positive_abs(in_x, x));
    if (SymEngine::is_a<SymEngine::Add>(*result)) {
        result = SymEngine::sub(result, SymEngine::down_cast<const SymEngine::Add &>(*result).get_coef());
    }
    return noted(trace, rule, expr, x, result, std::move(parts));
}

// log(2*x + 1)**2 or atan(2*x + 1), from the integral of log(x)**2 or atan(x).
RCP<const Basic> linear_change(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace, int depth)
{
    const auto u = new_variable(expr);
    auto inner = expr;
    while (SymEngine::is_a<SymEngine::Pow>(*inner)) {
        inner = SymEngine::down_cast<const SymEngine::Pow &>(*inner).get_base();
    }
    const auto line = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*inner).get_arg();
    const auto inverse_slope = linear_coefficient_inverse(line, x);
    if (SymEngine::eq(*line, *x) || inverse_slope.is_null()) {
        return SymEngine::RCP<const Basic>();
    }
    return integrate_in_new_variable(
        "linear_substitution", expr, x, inverse_slope, SymEngine::subs(expr, {{line, u}}), u, line, trace, depth
    );
}

RCP<const Basic> integrate_one_arg_function(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace
)
{
    if (!SymEngine::is_a_sub<SymEngine::OneArgFunction>(*expr)) {
        return SymEngine::RCP<const Basic>();
    }
    auto arg = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*expr).get_arg();
    RCP<const Basic> table;
    const char *rule = "trig_rule";
    if (SymEngine::is_a<SymEngine::Sin>(*expr)) {
        table = SymEngine::neg(SymEngine::cos(arg));
    } else if (SymEngine::is_a<SymEngine::Cos>(*expr)) {
        table = SymEngine::sin(arg);
    } else if (SymEngine::is_a<SymEngine::Tan>(*expr)) {
        table = SymEngine::neg(SymEngine::log(SymEngine::abs(SymEngine::cos(arg))));
    } else if (SymEngine::is_a<SymEngine::Log>(*expr)) {
        if (SymEngine::is_a<SymEngine::Abs>(*arg)) {
            arg = SymEngine::down_cast<const SymEngine::Abs &>(*arg).get_arg();
        }
        table = SymEngine::sub(SymEngine::mul(arg, expr), arg);
        rule = "integration_by_parts";
    } else {
        return SymEngine::RCP<const Basic>();
    }
    const bool is_direct = SymEngine::eq(*arg, *x);
    const auto result = noted(
        trace,
        is_direct ? rule : "linear_substitution",
        expr,
        x,
        linear_substitution(arg, x, table)
    );
    if (is_direct && SymEngine::is_a<SymEngine::Log>(*expr)) {
        note_by_parts(trace, expr, SymEngine::one);
    }
    return result;
}

RCP<const Basic> power_reduction(const RCP<const Basic> &base, const RCP<const Symbol> &x)
{
    const bool sine = SymEngine::is_a<SymEngine::Sin>(*base);
    if (!sine && !SymEngine::is_a<SymEngine::Cos>(*base)) {
        return SymEngine::RCP<const Basic>();
    }
    const auto arg = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*base).get_arg();
    const auto inverse_slope = linear_coefficient_inverse(arg, x);
    if (inverse_slope.is_null()) {
        return SymEngine::RCP<const Basic>();
    }
    const auto wave = SymEngine::div(
        SymEngine::mul(inverse_slope, SymEngine::sin(SymEngine::mul(SymEngine::integer(2), arg))),
        SymEngine::integer(4)
    );
    const auto half = SymEngine::div(x, SymEngine::integer(2));
    return sine ? SymEngine::sub(half, wave) : SymEngine::add(half, wave);
}

RCP<const Basic> integrate_pow(
    const RCP<const Basic> &expr,
    const RCP<const Basic> &base,
    const RCP<const Basic> &exponent,
    const RCP<const Symbol> &x,
    StepTrace *trace
)
{
    if (!depends_on(base, x) && depends_on(exponent, x)) {
        const auto inverse_slope = linear_coefficient_inverse(exponent, x);
        if (inverse_slope.is_null()) {
            return SymEngine::RCP<const Basic>();
        }
        const auto original = SymEngine::pow(base, exponent);
        const auto rule = SymEngine::eq(*exponent, *x) ? "exponential_rule" : "linear_substitution";
        if (SymEngine::eq(*base, *SymEngine::E)) {
            return noted(trace, rule, expr, x, SymEngine::mul(inverse_slope, original));
        }
        return noted(
            trace,
            rule,
            expr,
            x,
            SymEngine::mul(inverse_slope, SymEngine::div(original, SymEngine::log(base)))
        );
    }

    if (depends_on(base, x) && !depends_on(exponent, x)) {
        if (SymEngine::eq(*base, *x)) {
            if (SymEngine::eq(*exponent, *SymEngine::minus_one)) {
                return noted(trace, "log_rule", expr, x, SymEngine::log(SymEngine::abs(x)));
            }
            return noted(trace, "power_rule", expr, x, power_rule(base, exponent));
        }
        if (SymEngine::eq(*exponent, *SymEngine::minus_one)) {
            const auto arctan = arctangent(base, x, trace);
            if (!arctan.is_null()) {
                return noted(trace, "inverse_trig_rule", expr, x, arctan);
            }
        }
        if (SymEngine::eq(*exponent, *SymEngine::integer(2))) {
            const auto reduced = power_reduction(base, x);
            if (!reduced.is_null()) {
                return noted(trace, "power_reduction", expr, x, reduced);
            }
        }
        const auto inverse_slope = linear_coefficient_inverse(base, x);
        if (inverse_slope.is_null()) {
            return SymEngine::RCP<const Basic>();
        }
        if (SymEngine::eq(*exponent, *SymEngine::minus_one)) {
            return noted(trace, "linear_substitution", expr, x, SymEngine::mul(inverse_slope, SymEngine::log(SymEngine::abs(base))));
        }
        return noted(
            trace,
            "linear_substitution",
            expr,
            x,
            SymEngine::mul(inverse_slope, power_rule(base, exponent))
        );
    }

    return SymEngine::RCP<const Basic>();
}

bool is_fraction_of_polynomials(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    const SymEngine::set_basic variables{x};
    RCP<const Basic> numerator;
    RCP<const Basic> denominator;
    SymEngine::as_numer_denom(expr, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    return depends_on(denominator, x) && SymEngine::is_polynomial(*numerator, variables)
        && SymEngine::is_polynomial(*denominator, variables);
}

// 1/2 for (x + 1)/(2*x + 2), which SymEngine does not cancel.
RCP<const Basic> simplest_ratio(const RCP<const Basic> &ratio, const RCP<const Symbol> &x)
{
    RCP<const Basic> numerator;
    RCP<const Basic> denominator;
    SymEngine::as_numer_denom(ratio, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    const auto cancelled = SymEngine::div(numerator, denominator);
    if (!depends_on(cancelled, x) || !is_fraction_of_polynomials(ratio, x)) {
        return depends_on(cancelled, x) ? ratio : cancelled;
    }
    try {
        const auto top = coefficients_of(numerator, x);
        const auto bottom = coefficients_of(denominator, x);
        if (top.size() != bottom.size()) {
            return ratio;
        }
        const auto constant = SymEngine::div(top.back(), bottom.back());
        const auto difference = SymEngine::expand(SymEngine::sub(numerator, SymEngine::mul(constant, denominator)));
        return SymEngine::eq(*difference, *SymEngine::zero) ? constant : ratio;
    } catch (const SymEngine::NotImplementedError &) {
        return ratio;
    }
}

RCP<const Basic> substitution(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace, int depth)
{
    const auto u = new_variable(expr);
    const auto factors = expr->get_args();
    for (const auto &factor : factors) {
        // Dividing by exp(x**2 - 2*x) does not cancel it.
        RCP<const Basic> rest = SymEngine::one;
        for (const auto &other : factors) {
            rest = other == factor ? rest : SymEngine::mul(rest, other);
        }
        std::vector<RCP<const Basic>> inners;
        if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*factor)) {
            inners.push_back(SymEngine::down_cast<const SymEngine::OneArgFunction &>(*factor).get_arg());
        } else if (SymEngine::is_a<SymEngine::Pow>(*factor)) {
            const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*factor);
            inners.push_back(depends_on(power.get_base(), x) ? power.get_base() : power.get_exp());
        }
        inners.push_back(factor);
        for (const auto &inner : inners) {
            if (!depends_on(inner, x) || !linear_coefficient_inverse(inner, x).is_null()) {
                continue;
            }
            const auto ratio = simplest_ratio(SymEngine::div(rest, SymEngine::diff(inner, x)), x);
            if (depends_on(ratio, x)) {
                continue;
            }
            const SymEngine::map_basic_basic to_u{{inner, u}};
            const auto outer = SymEngine::subs(factor, to_u);
            if (depends_on(outer, x)) {
                continue;
            }
            const auto result = integrate_in_new_variable(
                "u_substitution", expr, x, ratio, outer, u, inner, trace, depth
            );
            if (!result.is_null()) {
                return result;
            }
        }
    }
    return SymEngine::RCP<const Basic>();
}

// Without abs only where it is differentiated: the derivative of
// log(abs(x))**2 is 2*log(abs(x))/x.
RCP<const Basic> derivative_of(const RCP<const Basic> &u, const RCP<const Symbol> &x)
{
    if (SymEngine::is_a<SymEngine::Pow>(*u) && simplifies_by_differentiating(u)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*u);
        const auto lower = SymEngine::pow(power.get_base(), SymEngine::sub(power.get_exp(), SymEngine::one));
        return SymEngine::mul(SymEngine::mul(power.get_exp(), lower), derivative_of(power.get_base(), x));
    }
    return SymEngine::diff(without_abs(u, x), x);
}

// x*exp(sqrt(x)) and x/(1 + sqrt(x)) are simpler in u = sqrt(x).
bool has_inner_root(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    const auto args = expr->get_args();
    return std::any_of(args.begin(), args.end(), [&](const auto &arg) {
        const bool is_root = SymEngine::is_a<SymEngine::Pow>(*arg) && depends_on(arg, x)
            && SymEngine::is_a<SymEngine::Rational>(*SymEngine::down_cast<const SymEngine::Pow &>(*arg).get_exp());
        return (is_root && !SymEngine::is_a<SymEngine::Mul>(*expr)) || has_inner_root(arg, x);
    });
}

RCP<const Basic> by_parts(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace, int depth)
{
    if (is_fraction_of_polynomials(expr, x)) {
        return SymEngine::RCP<const Basic>();
    }
    const SymEngine::set_basic variables{x};
    const auto factors = SymEngine::is_a<SymEngine::Mul>(*expr) ? expr->get_args() : SymEngine::vec_basic{expr};
    const auto inverse = std::find_if(factors.begin(), factors.end(), [&](const auto &factor) {
        return depends_on(factor, x) && simplifies_by_differentiating(factor);
    });
    RCP<const Basic> u = SymEngine::one;
    RCP<const Basic> dv = SymEngine::one;
    for (auto factor = factors.begin(); factor != factors.end(); ++factor) {
        const bool differentiated = inverse == factors.end() ? SymEngine::is_polynomial(**factor, variables)
                                                             : factor == inverse;
        auto &side = differentiated ? u : dv;
        side = SymEngine::mul(side, *factor);
    }
    // x*sqrt((1 - x)/x) is simpler in u = sqrt((1 - x)/x), and
    // (x + 1)*sqrt(x**2 + 1)/x**2 with the formula for these roots.
    bool has_pole = false;
    bool has_root = false;
    bool has_root_of_fraction = false;
    for (const auto &factor : factors) {
        if (SymEngine::is_a<SymEngine::Pow>(*factor)) {
            const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*factor);
            const bool is_root = SymEngine::is_a<SymEngine::Rational>(*power.get_exp());
            has_root = has_root || is_root;
            has_root_of_fraction = has_root_of_fraction || (is_root && is_fraction_of_polynomials(power.get_base(), x));
            has_pole = has_pole || (SymEngine::eq(*power.get_base(), *x) && !SymEngine::is_polynomial(*factor, variables));
        }
    }
    const bool has_better_rule = has_root_of_fraction || (has_pole && has_root) || has_inner_root(dv, x);
    if (!depends_on(u, x) || (inverse == factors.end() && (!depends_on(dv, x) || has_better_rule))) {
        return SymEngine::RCP<const Basic>();
    }
    std::vector<std::size_t> parts;
    const auto v = integrate_part(dv, x, trace, depth, parts);
    // With another one of these functions in v, the integral left is no
    // simpler, and integrating it by parts leads back here.
    if (v.is_null() || (inverse != factors.end() && has_inverse_function(v, x))) {
        return SymEngine::RCP<const Basic>();
    }
    const auto left = SymEngine::mul(derivative_of(u, x), v);
    const auto rest = integrate_part(
        is_fraction_of_polynomials(left, x) ? left : SymEngine::expand(left), x, trace, depth, parts
    );
    if (rest.is_null()) {
        return SymEngine::RCP<const Basic>();
    }
    const auto result = noted(
        trace,
        "integration_by_parts",
        expr,
        x,
        SymEngine::add(SymEngine::mul(u, v), distributed(SymEngine::minus_one, rest)),
        parts
    );
    note_by_parts(trace, u, dv);
    return result;
}

void note_factors(
    StepTrace *trace,
    const RCP<const Basic> &denominator,
    const Factorization &factored,
    const RCP<const Symbol> &x
)
{
    if (trace != nullptr) {
        const bool typed_as_product = SymEngine::is_a<SymEngine::Mul>(*denominator)
            || SymEngine::is_a<SymEngine::Pow>(*denominator);
        trace->add(
            "factor_denominator",
            typed_as_product ? str(denominator) : ordered(denominator, x),
            factored.str(x),
            true
        );
    }
}

// A fraction whose numerator has a lower degree than its denominator.
RCP<const Basic> split_proper_fraction(
    const RCP<const Basic> &top,
    const RCP<const Basic> &denominator,
    const RCP<const Symbol> &x,
    StepTrace *trace
)
{
    auto base = denominator;
    long long exponent = 1;
    if (SymEngine::is_a<SymEngine::Pow>(*denominator)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*denominator);
        base = power.get_base();
        if (!small_integer(power.get_exp(), exponent)) {
            return SymEngine::RCP<const Basic>();
        }
    }
    if (const auto factored = factorization(denominator, x)) {
        const bool several = factored->factors.size() > 1;
        if (several || factored->factors.front().exponent != exponent) {
            const auto product = factored->product();
            if (!SymEngine::eq(*product, *denominator)) {
                note_factors(trace, denominator, *factored, x);
            }
            return several ? partial_fractions(top, *factored, x, trace) : SymEngine::div(top, product);
        }
    } else if (SymEngine::is_a<SymEngine::Mul>(*denominator)) {
        return SymEngine::RCP<const Basic>();
    }

    const auto fraction = SymEngine::div(top, denominator);
    RCP<const Basic> sum;
    if (polynomial_degree(top, x) >= polynomial_degree(base, x)) {
        // (2*x + 3)/(x + 1)**2 = 2/(x + 1) + 1/(x + 1)**2
        const auto division = divide_polynomials(top, base, x, nullptr);
        sum = SymEngine::add(
            SymEngine::div(division.quotient, SymEngine::div(denominator, base)),
            SymEngine::div(division.remainder, denominator)
        );
    } else if (const auto quadratic = as_quadratic(base, x)) {
        const auto line = coefficients_of(top, x);
        if (line.size() == 2) {
            // (x + 3)/(x**2 + 2*x + 5), where (2*x + 2)/2 is the part that a
            // substitution integrates.
            const auto slope = SymEngine::expand(SymEngine::diff(base, x));
            const auto part = SymEngine::expand(
                SymEngine::mul(slope, SymEngine::div(line[1], SymEngine::mul(SymEngine::integer(2), quadratic->a)))
            );
            sum = SymEngine::add(
                SymEngine::div(part, denominator),
                SymEngine::div(SymEngine::expand(SymEngine::sub(top, part)), denominator)
            );
        } else if (exponent == 1 && !quadratic->never_zero()) {
            // 1/(x**2 - 2), whose roots are only known as radicals.
            const auto root = single_root(quadratic->discriminant);
            const auto twice = SymEngine::mul(SymEngine::integer(2), quadratic->a);
            Factorization factored{quadratic->a, {}};
            for (const auto &each : {root, SymEngine::neg(root)}) {
                const auto minus_zero = SymEngine::expand(SymEngine::div(SymEngine::sub(quadratic->b, each), twice));
                factored.factors.push_back({SymEngine::add(x, minus_zero), 1});
            }
            note_factors(trace, denominator, factored, x);
            return partial_fractions(top, factored, x, trace);
        }
    }
    if (trace != nullptr && !sum.is_null() && !SymEngine::eq(*sum, *fraction)) {
        trace->add("split_fraction", str(fraction), str(sum), true);
    }
    return sum;
}

// A fraction of polynomials, as a sum the rules above can integrate term by
// term; null when it is not one, or is already as simple as it gets.
RCP<const Basic> as_simpler_sum(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace)
{
    RCP<const Basic> numerator;
    RCP<const Basic> denominator;
    SymEngine::as_numer_denom(expr, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    if (SymEngine::is_a<SymEngine::Mul>(*denominator)) {
        for (const auto &factor : denominator->get_args()) {
            if (!depends_on(factor, x)) {
                numerator = SymEngine::div(numerator, factor);
                denominator = SymEngine::div(denominator, factor);
            }
        }
    }
    RCP<const Basic> sum;
    try {
        const auto top = expand_polynomial(numerator, x);
        const auto bottom = expand_polynomial(denominator, x);
        if (!depends_on(bottom, x)) {
            sum = SymEngine::expand(SymEngine::div(top, bottom));
            if (trace != nullptr && !SymEngine::eq(*sum, *expr)) {
                trace->add("expand", str(expr), str(sum), true);
            }
        } else if (polynomial_degree(top, x) < polynomial_degree(bottom, x)) {
            sum = split_proper_fraction(top, denominator, x, trace);
            const auto fraction = SymEngine::div(top, denominator);
            if (sum.is_null() && !SymEngine::eq(*fraction, *expr)) {
                // (x - 3/2)/(2*x - 3)**2, where a factor cancels.
                sum = fraction;
                if (trace != nullptr) {
                    trace->add("cancel_common_factor", str(expr), str(sum), true);
                }
            }
        } else {
            auto division = divide_polynomials(top, bottom, x, nullptr);
            sum = SymEngine::add(division.quotient, SymEngine::div(division.remainder, denominator));
            if (trace != nullptr && !SymEngine::eq(*sum, *expr)) {
                trace->add("polynomial_division", str(expr), str(sum), true);
                trace->set_data(trace->size() - 1, std::move(division.data));
            }
        }
    } catch (const SymEngine::NotImplementedError &) {
        return SymEngine::RCP<const Basic>();
    }
    return sum.is_null() || SymEngine::eq(*sum, *expr) ? SymEngine::RCP<const Basic>() : sum;
}

// tan = sin/cos and sin(2*x) = 2*sin(x)*cos(x) are beyond SymEngine's
// simplifier, so a derivative that does not reduce to the integrand
// symbolically must still match it at several sample points.
bool agree_numerically(const RCP<const Basic> &a, const RCP<const Basic> &b)
{
    // Those after the fifth are for integrands that exist on a small part of
    // the line, such as sqrt(1 - 9*x**2) or 1/sqrt(x**2 - 4).
    const double samples[] = {
        0.3183098862, 0.7071067812, 1.2247448714, -0.5772156649, 2.1972245773,
        3.3166247904, 5.4772255751, -4.6904157598, 11.180339887, -9.4339811321, 0.0931694990, -0.1716067245,
        0.2113248654, -0.3849001794, 0.5176380902, -0.8164965809, -1.3779643187, 1.7320508075, 0.0217944947,
        -0.0316227766, 0.0571428571, -2.6457513110,
    };
    constexpr std::size_t listed = std::size(samples);
    constexpr std::size_t swept = 120;
    constexpr std::size_t count = listed + 2 * swept;
    // Then a sweep of the line and a finer one near 0, for 1/sqrt(-x**2 + 5*x - 6),
    // which only exists between 2 and 3.
    const auto sample = [&](std::size_t i) {
        if (i < listed) {
            return samples[i];
        }
        const auto k = static_cast<double>((i - listed) % swept);
        return i < listed + swept ? -12.0710678118 + 0.2 * k : -3.0355339059 + 0.05 * k;
    };
    const auto symbols = SymEngine::free_symbols(*SymEngine::sub(a, b));
    int compared = 0;
    for (std::size_t i = 0; i < count && (i < 5 || compared < 3); ++i) {
        SymEngine::map_basic_basic at;
        auto k = i;
        for (const auto &symbol : symbols) {
            at[symbol] = SymEngine::real_double(sample(k++ % count));
        }
        try {
            const auto left = SymEngine::eval_double(*substitute_real(a, at));
            const auto right = SymEngine::eval_double(*substitute_real(b, at));
            if (!std::isfinite(left) || !std::isfinite(right)) {
                continue;
            }
            if (std::abs(left - right) > 1e-9 * std::max({1.0, std::abs(left), std::abs(right)})) {
                return false;
            }
            ++compared;
        } catch (const std::exception &) {
        }
    }
    return compared >= 3;
}

RCP<const Basic> integrate_by_formula(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    const auto formula = integral_formula(expr, x);
    if (!formula) {
        return SymEngine::RCP<const Basic>();
    }
    if (formula->rest.is_null()) {
        return noted(trace, formula->rule, expr, x, formula->direct);
    }
    if (SymEngine::eq(*formula->rest, *expr)) {
        if (trace != nullptr) {
            const auto times = SymEngine::neg(formula->factor);
            const auto scale = SymEngine::eq(*times, *SymEngine::one) ? "" : wrap(str(times)) + "*";
            const auto integral = integral_str(expr, x);
            const auto returned = str(formula->direct) + " - " + scale + integral;
            trace->add(formula->rule, integral, returned, true);
        }
        const auto result = SymEngine::expand(
            SymEngine::div(formula->direct, SymEngine::sub(SymEngine::one, formula->factor))
        );
        return noted(trace, "solve_for_integral", expr, x, result);
    }
    std::vector<std::size_t> parts;
    const auto rest = integrate_part(formula->rest, x, trace, depth, parts);
    if (rest.is_null()) {
        return rest;
    }
    return noted(
        trace, formula->rule, expr, x, SymEngine::add(formula->direct, distributed(formula->factor, rest)), parts
    );
}

RCP<const Basic> integrate_by_other_rules(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    const auto from_formula = integrate_by_formula(expr, x, trace, depth);
    if (!from_formula.is_null()) {
        return from_formula;
    }
    const auto before = trace == nullptr ? 0 : trace->size();
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        const auto quadratic = parametric_quadratic(power.get_base(), x);
        if (quadratic && quadratic->has_roots && SymEngine::eq(*power.get_exp(), *SymEngine::minus_one)) {
            const Factorization factored{
                quadratic->leading,
                {{SymEngine::sub(x, quadratic->root), 1}, {SymEngine::add(x, quadratic->root), 1}},
            };
            note_factors(trace, power.get_base(), factored, x);
            return integrate(partial_fractions(SymEngine::one, factored, x, trace), x, trace, depth + 1);
        }
    }
    if (const auto rewritten = rewritten_integrand(expr, x)) {
        if (trace != nullptr) {
            trace->add(rewritten->rule, str(expr), str(rewritten->integrand), true);
        }
        const auto result = integrate(rewritten->integrand, x, trace, depth + 1);
        if (!result.is_null()) {
            return result;
        }
    }
    const auto u = new_variable(expr);
    for (const auto &variable : new_variables(expr, x, u)) {
        if (trace != nullptr) {
            trace->truncate(before);
        }
        const auto result = integrate_in_new_variable(
            "u_substitution", expr, x, variable.factor, variable.integrand, u, variable.inner, trace, depth
        );
        if (!result.is_null()) {
            return result;
        }
    }
    return SymEngine::RCP<const Basic>();
}

// (2*x + 1)**5 and sin(3*x), with the variable that the table leaves unsaid.
RCP<const Basic> linear_variable(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace, int depth)
{
    RCP<const Basic> line = SymEngine::one;
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        line = depends_on(power.get_base(), x) ? power.get_base() : power.get_exp();
        if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*line)) {
            line = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*line).get_arg();
        }
    } else if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*expr)) {
        line = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*expr).get_arg();
    }
    const auto inverse_slope = SymEngine::eq(*line, *x) ? SymEngine::RCP<const Basic>() : linear_coefficient_inverse(line, x);
    if (inverse_slope.is_null()) {
        return inverse_slope;
    }
    const auto u = new_variable(expr);
    const auto outer = SymEngine::subs(expr, {{line, u}});
    return depends_on(outer, x) ? SymEngine::RCP<const Basic>()
                                : integrate_in_new_variable("u_substitution", expr, x, inverse_slope, outer, u, line, trace, depth);
}

// x**3, 2**x and sin(x), where a new variable would only be a detour.
bool is_in_table(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
    const auto args = expr->get_args();
    return SymEngine::is_a<SymEngine::Pow>(*expr)
        ? SymEngine::eq(*args.front(), *x) || SymEngine::eq(*args.back(), *x)
        : (SymEngine::is_a<SymEngine::Sin>(*expr) || SymEngine::is_a<SymEngine::Cos>(*expr)) && SymEngine::eq(*args.front(), *x);
}

RCP<const Basic> by_new_variable(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace, int depth)
{
    if (is_in_table(expr, x)) {
        return SymEngine::RCP<const Basic>();
    }
    search.names_variable = true;
    auto result = SymEngine::is_a<SymEngine::Mul>(*expr) ? substitution(expr, x, trace, depth)
                                                         : linear_variable(expr, x, trace, depth);
    const auto u = new_variable(expr);
    for (const auto &variable : result.is_null() ? new_variables(expr, x, u) : std::vector<NewVariable>{}) {
        // sin(x)**2 has an identity, and the tangent of half the angle is for fractions.
        if (SymEngine::is_a<SymEngine::Tan>(*variable.inner) && rewritten_integrand(expr, x)) {
            continue;
        }
        result = integrate_in_new_variable(
            "u_substitution", expr, x, variable.factor, variable.integrand, u, variable.inner, trace, depth
        );
        if (!result.is_null()) {
            break;
        }
    }
    search.names_variable = false;
    return result;
}

// The sum that `rule` writes, integrated term by term.
RCP<const Basic> as_sum_by(
    const char *rule,
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    constexpr std::size_t max_terms = 7;
    StepTrace steps;
    const auto sum = as_simpler_sum(expr, x, &steps);
    if (sum.is_null() || !steps.has(rule)
        || (SymEngine::is_polynomial(*sum, {x}) && sum->get_args().size() > max_terms)) {
        return SymEngine::RCP<const Basic>();
    }
    if (trace != nullptr) {
        trace->append(steps);
    }
    return integrate(sum, x, trace, depth + 1);
}

RCP<const Basic> integrate_by_method(
    IntegralMethod method,
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    switch (method) {
    case IntegralMethod::substitution:
        return by_new_variable(expr, x, trace, depth);
    case IntegralMethod::by_parts: {
        const auto formula = integral_formula(expr, x);
        return formula && std::string(formula->rule) == "cyclic_by_parts" ? integrate_by_formula(expr, x, trace, depth)
                                                                         : by_parts(expr, x, trace, depth);
    }
    case IntegralMethod::partial_fractions:
        return as_sum_by("partial_fractions", expr, x, trace, depth);
    case IntegralMethod::expansion:
        return as_sum_by("expand", expr, x, trace, depth);
    default:
        return SymEngine::RCP<const Basic>();
    }
}

RCP<const Basic> integrate(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    constexpr int max_depth = 32;
    constexpr int max_integrals = 500;
    if (depth > max_depth || ++search.integrals > max_integrals) {
        return SymEngine::RCP<const Basic>();
    }
    const bool has_constant = [&] {
        const auto args = SymEngine::is_a<SymEngine::Mul>(*expr) ? expr->get_args() : SymEngine::vec_basic{};
        return std::any_of(args.begin(), args.end(), [&](const auto &arg) { return !depends_on(arg, x); });
    }();
    if (!depends_on(expr, x) || SymEngine::is_a<SymEngine::Add>(*expr) || has_constant) {
        return integrate_by_basic_rules(expr, x, trace, depth);
    }
    if (search.method != IntegralMethod::any) {
        const auto method = std::exchange(search.method, IntegralMethod::any);
        const auto start = trace == nullptr ? 0 : trace->size();
        auto chosen = integrate_by_method(method, expr, x, trace, depth);
        if (!chosen.is_null()) {
            search.is_method_used = true;
        } else {
            if (trace != nullptr) {
                trace->truncate(start);
            }
            chosen = integrate(expr, x, trace, depth);
        }
        search.method = method;
        return chosen;
    }
    static const auto any_variable = SymEngine::symbol("__mathsdk_any");
    const auto key = SymEngine::subs(expr, {{x, any_variable}});
    if (!search.tried.insert(key).second) {
        return SymEngine::RCP<const Basic>();
    }
    const auto before = trace == nullptr ? 0 : trace->size();
    auto result = integrate_by_basic_rules(expr, x, trace, depth);
    if (result.is_null()) {
        if (trace != nullptr) {
            trace->truncate(before);
        }
        result = integrate_by_other_rules(expr, x, trace, depth);
    }
    if (!result.is_null()) {
        search.tried.erase(key);
    }
    return result;
}

RCP<const Basic> integrate_by_basic_rules(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    if (!depends_on(expr, x)) {
        return noted(trace, "constant_rule", expr, x, SymEngine::mul(expr, x));
    }
    if (SymEngine::eq(*expr, *x)) {
        return noted(
            trace,
            "power_rule",
            expr,
            x,
            SymEngine::div(SymEngine::pow(x, SymEngine::integer(2)), SymEngine::integer(2))
        );
    }

    if (SymEngine::is_a<SymEngine::Add>(*expr)) {
        RCP<const Basic> sum = SymEngine::zero;
        std::vector<std::size_t> parts;
        for (const auto &term : printed_terms(expr)) {
            const auto term_integral = integrate_part(term, x, trace, depth, parts);
            if (term_integral.is_null()) {
                return SymEngine::RCP<const Basic>();
            }
            sum = SymEngine::add(sum, term_integral);
        }
        return noted(trace, "sum_rule", expr, x, sum, parts);
    }

    if (SymEngine::is_a<SymEngine::Mul>(*expr)) {
        RCP<const Basic> constant_part = SymEngine::one;
        RCP<const Basic> variable_part = SymEngine::one;
        for (const auto &factor : expr->get_args()) {
            if (depends_on(factor, x)) {
                variable_part = SymEngine::mul(variable_part, factor);
            } else {
                constant_part = SymEngine::mul(constant_part, factor);
            }
        }
        if (SymEngine::eq(*variable_part, *SymEngine::one)) {
            return noted(trace, "constant_rule", expr, x, SymEngine::mul(expr, x));
        }
        if (SymEngine::eq(*constant_part, *SymEngine::one)) {
            const auto substituted = substitution(expr, x, trace, depth);
            if (!substituted.is_null()) {
                return substituted;
            }
            const auto sum = as_simpler_sum(expr, x, trace);
            return sum.is_null() ? by_parts(expr, x, trace, depth) : integrate(sum, x, trace, depth + 1);
        }
        std::vector<std::size_t> parts;
        const auto variable_integral = integrate_part(variable_part, x, trace, depth, parts);
        if (variable_integral.is_null()) {
            return SymEngine::RCP<const Basic>();
        }
        return noted(
            trace,
            "constant_multiple",
            expr,
            x,
            distributed(constant_part, variable_integral),
            parts
        );
    }

    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &pow_expr = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        const auto integral = integrate_pow(expr, pow_expr.get_base(), pow_expr.get_exp(), x, trace);
        if (!integral.is_null()) {
            return integral;
        }
        if (simplifies_by_differentiating(expr)) {
            const auto changed = linear_change(expr, x, trace, depth);
            return changed.is_null() ? by_parts(expr, x, trace, depth) : changed;
        }
        const auto reduced = quadratic_reduction(expr, x, trace, depth);
        if (!reduced.is_null()) {
            return reduced;
        }
        const auto sum = as_simpler_sum(expr, x, trace);
        return sum.is_null() ? sum : integrate(sum, x, trace, depth + 1);
    }

    const auto integral = integrate_one_arg_function(expr, x, trace);
    if (!integral.is_null() || !simplifies_by_differentiating(expr)) {
        return integral;
    }
    const auto changed = linear_change(expr, x, trace, depth);
    return changed.is_null() ? by_parts(expr, x, trace, depth) : changed;
}

} // namespace

SymEngine::RCP<const SymEngine::Basic> try_integrate(
    const SymEngine::RCP<const SymEngine::Basic> &expr,
    const SymEngine::RCP<const SymEngine::Symbol> &variable,
    StepTrace *trace,
    IntegralMethod method
)
{
    search = Search();
    search.method = method;
    const auto candidate = integrate(expr, variable, trace, 0);
    if (candidate.is_null() || (method != IntegralMethod::any && !search.is_method_used)) {
        return SymEngine::RCP<const SymEngine::Basic>();
    }

    // SymEngine leaves the derivative of abs unevaluated, and log(abs(u))
    // has the same derivative as log(u), so the check drops abs on both sides.
    const auto check = SymEngine::diff(without_abs(candidate, variable), variable);
    const auto integrand = without_abs(expr, variable);
    const auto difference = SymEngine::expand(SymEngine::sub(check, integrand));
    if (!SymEngine::eq(*difference, *SymEngine::zero) && !equivalent(check, integrand)
        && !agree_numerically(check, integrand)) {
        return SymEngine::RCP<const SymEngine::Basic>();
    }
    return candidate;
}

SymEngine::RCP<const SymEngine::Basic> constant_between(
    const SymEngine::RCP<const SymEngine::Basic> &a,
    const SymEngine::RCP<const SymEngine::Basic> &b,
    const SymEngine::RCP<const SymEngine::Symbol> &variable
)
{
    const auto difference = SymEngine::expand(SymEngine::sub(a, b));
    if (!depends_on(difference, variable)) {
        return difference;
    }
    if (equivalent(a, b)) {
        return SymEngine::zero;
    }
    for (const auto point : {0, 1, 2, -1}) {
        try {
            const auto value = SymEngine::expand(substitute_real(difference, {{variable, SymEngine::integer(point)}}));
            if (is_finite_value(value) && agree_numerically(a, SymEngine::add(b, value))) {
                return value;
            }
        } catch (const SymEngine::SymEngineException &) {
        }
    }
    return SymEngine::RCP<const SymEngine::Basic>();
}

} // namespace mathsdk
