#include "steps.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/eval_double.h>
#include <symengine/series_generic.h>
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

bool depends(const Expr &f, const Var &x)
{
    return SymEngine::has_symbol(*f, *x);
}

Expr substitute(const Expr &f, const Var &x, const Expr &value)
{
    const SymEngine::map_basic_basic replacement{{x, value}};
    return SymEngine::subs(f, replacement);
}

// d/du of a one-argument function at `u`, with the rule family it belongs
// to; null for functions without a table entry.
Expr outer_derivative(const Expr &f, const Expr &u, const char *&rule)
{
    const auto square = SymEngine::pow(u, SymEngine::integer(2));
    if (is_a<SymEngine::Sin>(*f)) {
        rule = "trig_rule";
        return SymEngine::cos(u);
    }
    if (is_a<SymEngine::Cos>(*f)) {
        rule = "trig_rule";
        return SymEngine::neg(SymEngine::sin(u));
    }
    if (is_a<SymEngine::Tan>(*f)) {
        rule = "trig_rule";
        return SymEngine::add(SymEngine::one, SymEngine::pow(SymEngine::tan(u), SymEngine::integer(2)));
    }
    if (is_a<SymEngine::Log>(*f)) {
        rule = "log_rule";
        return SymEngine::div(SymEngine::one, u);
    }
    if (is_a<SymEngine::ASin>(*f)) {
        rule = "inverse_trig_rule";
        return SymEngine::div(SymEngine::one, SymEngine::sqrt(SymEngine::sub(SymEngine::one, square)));
    }
    if (is_a<SymEngine::ACos>(*f)) {
        rule = "inverse_trig_rule";
        return SymEngine::neg(
            SymEngine::div(SymEngine::one, SymEngine::sqrt(SymEngine::sub(SymEngine::one, square)))
        );
    }
    if (is_a<SymEngine::ATan>(*f)) {
        rule = "inverse_trig_rule";
        return SymEngine::div(SymEngine::one, SymEngine::add(SymEngine::one, square));
    }
    if (is_a<SymEngine::Sinh>(*f)) {
        rule = "hyperbolic_rule";
        return SymEngine::cosh(u);
    }
    if (is_a<SymEngine::Cosh>(*f)) {
        rule = "hyperbolic_rule";
        return SymEngine::sinh(u);
    }
    if (is_a<SymEngine::Tanh>(*f)) {
        rule = "hyperbolic_rule";
        return SymEngine::sub(SymEngine::one, SymEngine::pow(SymEngine::tanh(u), SymEngine::integer(2)));
    }
    if (is_a<SymEngine::Abs>(*f)) {
        rule = "absolute_value_rule";
        return SymEngine::div(f, u);
    }
    return Expr();
}

// SymEngine keeps 1 - x**2 for abs(x**2 - 1).
Expr inside_of_abs(const Expr &abs)
{
    const auto inside = down_cast<const SymEngine::Abs &>(*abs).get_arg();
    return starts_negative(inside) ? distributed(SymEngine::minus_one, inside) : inside;
}

Expr with_plain_powers_of_abs(const Expr &f, const Var &x)
{
    SymEngine::map_basic_basic plain;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*f)) {
        const auto args = power->get_args();
        if (!is_a<SymEngine::Abs>(*args.front()) || !is_a<SymEngine::Integer>(*args.back()) || !depends(args.front(), x)) {
            continue;
        }
        const auto &exponent = down_cast<const SymEngine::Integer &>(*args.back());
        const auto left = exponent.as_integer_class() % 2 == 0 ? SymEngine::zero
            : exponent.is_positive() ? SymEngine::one : SymEngine::minus_one;
        plain[power] = SymEngine::mul(
            SymEngine::pow(args.front(), left),
            SymEngine::pow(inside_of_abs(args.front()), SymEngine::sub(args.back(), left))
        );
    }
    return plain.empty() ? f : f->xreplace(plain);
}

bool is_unknown_function(const Expr &f)
{
    if (!is_a<SymEngine::FunctionSymbol>(*f)) {
        return false;
    }
    const auto &name = down_cast<const SymEngine::FunctionSymbol &>(*f).get_name();
    return name != "factorial" && name != "binomial" && name != "gcd" && name != "lcm" && name != "lambertw";
}

// y(x), whose derivative is only its name.
bool is_function_of(const Expr &f, const Var &x)
{
    return is_unknown_function(f) && f->get_args().size() == 1 && eq(*f->get_args().front(), *x);
}

Expr differentiate(const Expr &f, const Var &x, StepTrace &trace)
{
    if (!depends(f, x)) {
        return SymEngine::zero;
    }
    if (eq(*f, *x)) {
        return SymEngine::one;
    }
    if (is_function_of(f, x)) {
        return derivative_of(f, x);
    }

    Expr result;
    const char *rule = "differentiate";
    std::vector<std::size_t> parts;
    const auto derive = [&](const Expr &part) {
        const auto before = trace.size();
        const auto derivative = differentiate(part, x, trace);
        if (trace.size() > before) {
            parts.push_back(trace.size() - 1);
        }
        return derivative;
    };
    if (is_a<SymEngine::Add>(*f)) {
        result = SymEngine::zero;
        for (const auto &term : printed_terms(f)) {
            result = SymEngine::add(result, derive(term));
        }
        rule = "sum_rule";
    } else if (is_a<SymEngine::Mul>(*f)) {
        Expr constant = SymEngine::one;
        Expr variable = SymEngine::one;
        for (const auto &factor : f->get_args()) {
            if (depends(factor, x)) {
                variable = SymEngine::mul(variable, factor);
            } else {
                constant = SymEngine::mul(constant, factor);
            }
        }
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        if (!eq(*constant, *SymEngine::one)) {
            result = SymEngine::mul(constant, derive(variable));
            rule = "constant_multiple";
        } else if (depends(denominator, x)) {
            const auto du = derive(numerator);
            const auto dv = derive(denominator);
            result = SymEngine::div(
                SymEngine::sub(SymEngine::mul(du, denominator), SymEngine::mul(numerator, dv)),
                SymEngine::pow(denominator, SymEngine::integer(2))
            );
            rule = "quotient_rule";
        } else {
            const auto factors = f->get_args();
            result = SymEngine::zero;
            for (std::size_t i = 0; i < factors.size(); ++i) {
                auto term = derive(factors[i]);
                for (std::size_t j = 0; j < factors.size(); ++j) {
                    if (j != i) {
                        term = SymEngine::mul(term, factors[j]);
                    }
                }
                result = SymEngine::add(result, term);
            }
            rule = "product_rule";
        }
    } else if (is_a<SymEngine::Pow>(*f)) {
        const auto &power = down_cast<const SymEngine::Pow &>(*f);
        const auto base = power.get_base();
        const auto exponent = power.get_exp();
        if (depends(base, x) && !depends(exponent, x)) {
            const auto outer = SymEngine::mul(
                exponent,
                SymEngine::pow(base, SymEngine::sub(exponent, SymEngine::one))
            );
            if (eq(*base, *x)) {
                result = outer;
                rule = "power_rule";
            } else {
                result = SymEngine::mul(outer, derive(base));
                rule = "chain_rule";
            }
        } else if (!depends(base, x)) {
            const auto outer = eq(*base, *SymEngine::E)
                ? f
                : SymEngine::mul(f, SymEngine::log(base));
            if (eq(*exponent, *x)) {
                result = outer;
                rule = "exponential_rule";
            } else {
                result = SymEngine::mul(outer, derive(exponent));
                rule = "chain_rule";
            }
        } else {
            result = derivative_of(f, x);
        }
    } else if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*f)) {
        const auto u = is_a<SymEngine::Abs>(*f)
            ? inside_of_abs(f)
            : down_cast<const SymEngine::OneArgFunction &>(*f).get_arg();
        const auto outer = outer_derivative(f, u, rule);
        if (outer.is_null()) {
            result = derivative_of(f, x);
            rule = "differentiate";
        } else if (eq(*u, *x)) {
            result = outer;
        } else {
            result = SymEngine::mul(outer, derive(u));
            rule = "chain_rule";
        }
    } else {
        result = derivative_of(f, x);
    }

    trace.add(rule, derivative_str(f, x), str(result), true);
    if (!parts.empty()) {
        trace.set_parts(trace.size() - 1, parts);
    }
    return result;
}

template <class Series>
std::string series_text(const Series &series, const Var &h, unsigned precision)
{
    std::string text;
    int shown = 0;
    int last = 0;
    int lowest = 0;
    for (const auto &term : series->as_dict()) {
        lowest = std::min(lowest, term.first);
    }
    for (int order = lowest; order < static_cast<int>(precision) && shown < 3; ++order) {
        const auto coefficient = series->get_coeff(order);
        if (eq(*coefficient, *SymEngine::zero)) {
            continue;
        }
        check_coefficient(coefficient);
        const auto term = SymEngine::mul(coefficient, SymEngine::pow(h, SymEngine::integer(order)));
        text += (text.empty() ? "" : " + ") + str(term);
        ++shown;
        last = order;
    }
    return text + " + O(" + h->get_name() + "**" + std::to_string(last + 1) + ")";
}

bool divide_by_highest_power(
    const Expr &f,
    const Var &x,
    const Expr &target,
    const std::string &limit,
    const std::string &result,
    StepTrace &trace
)
{
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    const SymEngine::set_basic variables{x};
    if (!depends(denominator, x) || !SymEngine::is_polynomial(*numerator, variables)
        || !SymEngine::is_polynomial(*denominator, variables)) {
        return false;
    }
    const auto power = SymEngine::pow(x, SymEngine::integer(polynomial_degree(SymEngine::expand(denominator), x)));
    const auto top = SymEngine::expand(SymEngine::div(numerator, power));
    const auto bottom = SymEngine::expand(SymEngine::div(denominator, power));
    const auto divided = "Limit(" + wrap(str(top)) + "/" + wrap(str(bottom)) + ", " + x->get_name() + ", "
        + str(target) + ")";
    trace.add("divide_by_highest_power", limit, divided, true);
    trace.add("vanishing_terms", divided, result, true);
    return true;
}

void reciprocal_substitution(
    const Expr &f,
    const Var &x,
    const Expr &target,
    const std::string &result,
    StepTrace &trace
)
{
    const auto t = SymEngine::symbol(SymEngine::has_symbol(*f, *SymEngine::symbol("t")) ? "u" : "t");
    const bool positive = SymEngine::down_cast<const SymEngine::Infty &>(*target).is_positive();
    const auto approach = SymEngine::div(positive ? SymEngine::one : SymEngine::minus_one, t);
    const auto shifted = substitute(f, x, approach);
    trace.add("reciprocal_substitution", x->get_name() + " = " + str(approach), str(shifted), true);

    constexpr unsigned precision = 12;
    const auto series = series_at_zero(shifted, t, precision);
    const auto expansion = series_text(series, t, precision);
    trace.add("series_expansion", str(shifted), expansion, true);
    trace.add("leading_term", expansion, result, true);
}

} // namespace

bool notable_limit(
    const Expr &f,
    const Var &x,
    const Expr &target,
    const std::string &limit,
    const std::string &result,
    StepTrace &trace
)
{
    if (!eq(*target, *SymEngine::zero)) {
        return false;
    }
    const std::pair<Expr, Expr> forms[] = {
        {SymEngine::div(SymEngine::sin(x), x), SymEngine::one},
        {SymEngine::div(SymEngine::tan(x), x), SymEngine::one},
        {SymEngine::div(SymEngine::sub(SymEngine::exp(x), SymEngine::one), x), SymEngine::one},
        {SymEngine::div(SymEngine::log(SymEngine::add(SymEngine::one, x)), x), SymEngine::one},
        {
            SymEngine::div(SymEngine::sub(SymEngine::one, SymEngine::cos(x)), SymEngine::pow(x, SymEngine::integer(2))),
            SymEngine::rational(1, 2),
        },
    };
    for (const auto &[form, value] : forms) {
        if (equivalent(f, form) && same_text(str(value), result)) {
            trace.add("notable_limit", limit, result, true);
            return true;
        }
    }
    return false;
}

bool cancel_common_root(
    Expr numerator,
    Expr denominator,
    const Var &x,
    const Expr &target,
    int side,
    const std::string &result,
    StepTrace &trace
)
{
    const SymEngine::set_basic variables{x};
    if (!SymEngine::is_polynomial(*numerator, variables) || !SymEngine::is_polynomial(*denominator, variables)) {
        return false;
    }
    const auto vanishes = [&](const Expr &poly) {
        return polynomial_degree(poly, x) > 0
            && eq(*SymEngine::expand(substitute(poly, x, target)), *SymEngine::zero);
    };
    const auto fraction = [&](const Expr &top, const Expr &bottom) {
        return eq(*bottom, *SymEngine::one) ? ordered(top, x)
                                            : wrap(ordered(top, x)) + "/" + wrap(ordered(bottom, x));
    };
    const auto factor = ordered(SymEngine::sub(x, target), x);
    const auto times = [&](const Expr &rest) {
        return eq(*rest, *SymEngine::one) ? factor : wrap(factor) + "*" + wrap(ordered(rest, x));
    };

    StepTrace steps;
    while (vanishes(numerator) && vanishes(denominator)) {
        const auto top = divide_by_root(numerator, x, target);
        const auto bottom = divide_by_root(denominator, x, target);
        const auto factored = wrap(times(top)) + "/" + wrap(times(bottom));
        steps.add("factor", fraction(numerator, denominator), factored, true);
        numerator = top;
        denominator = bottom;
        steps.add("cancel_common_factor", factored, fraction(numerator, denominator), true);
    }
    if (steps.empty() || vanishes(denominator)) {
        return false;
    }
    const auto value = substitute(SymEngine::div(numerator, denominator), x, target);
    if (!same_text(str(value), result)) {
        return false;
    }
    steps.add(
        "direct_substitution",
        limit_str(fraction(numerator, denominator), x, target, side),
        result,
        true
    );
    trace.append(steps);
    return true;
}

bool is_finite_value(const Expr &value)
{
    if (eq(*value, *SymEngine::Nan) || SymEngine::is_a_sub<SymEngine::Infty>(*value)) {
        return false;
    }
    const auto args = value->get_args();
    return std::all_of(args.begin(), args.end(), is_finite_value);
}

namespace
{

// The derivative of (v + |v|)**p, or of (v - |v|)**p, for 0 < p < 1: p*(v + |v|)**p*v'/v.
// The chain rule divides by v + |v|, which is 0 on a whole side, where the
// derivative is 0 and not undefined. Null for the rest.
Expr derivative_of_flat_side(const Expr &power, const Var &x)
{
    const auto args = power->get_args();
    const auto &base = args.front();
    const auto &p = args.back();
    if (!is_a<SymEngine::Rational>(*p) || !is_a<SymEngine::Add>(*base) || base->get_args().size() != 2
        || down_cast<const SymEngine::Rational &>(*p).is_negative()
        || !down_cast<const SymEngine::Rational &>(*SymEngine::sub(p, SymEngine::one)).is_negative()) {
        return Expr();
    }
    const auto terms = base->get_args();
    const auto square = [](const Expr &term) {
        SymEngine::map_basic_basic plain;
        for (const auto &each : SymEngine::atoms<SymEngine::Abs>(*term)) {
            const auto squared = SymEngine::pow(each, SymEngine::integer(2));
            plain[squared] = SymEngine::pow(each->get_args().front(), SymEngine::integer(2));
        }
        return SymEngine::expand(SymEngine::pow(term, SymEngine::integer(2))->xreplace(plain));
    };
    if (!eq(*square(terms.front()), *square(terms.back()))) {
        return Expr();
    }
    const auto &v = str(terms.front()).size() < str(terms.back()).size() ? terms.front() : terms.back();
    return SymEngine::mul({p, power, SymEngine::div(derivative_of(v, x), v)});
}

} // namespace

Expr derivative_of(const Expr &f, const Var &x)
{
    SymEngine::map_basic_basic named;
    SymEngine::map_basic_basic meaning;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*f)) {
        const auto derivative = derivative_of_flat_side(power, x);
        if (derivative.is_null()) {
            continue;
        }
        const auto name = SymEngine::function_symbol("_side" + std::to_string(named.size()), x);
        named[power] = name;
        meaning[name] = power;
        meaning[SymEngine::diff(name, x)] = derivative;
    }
    if (!named.empty()) {
        return derivative_of(f->xreplace(named), x)->xreplace(meaning);
    }
    const auto raw = SymEngine::diff(f, x);
    SymEngine::map_basic_basic known;
    for (const auto &each : SymEngine::atoms<SymEngine::Derivative>(*raw)) {
        const auto inside = down_cast<const SymEngine::Derivative &>(*each).get_arg();
        if (is_unknown_function(inside)) {
            continue;
        }
        if (!is_a<SymEngine::Abs>(*inside) || each->get_args().size() != 2) {
            throw SymEngine::NotImplementedError("the derivative of " + str(inside) + " is not supported");
        }
        const auto u = inside_of_abs(inside);
        if (!SymEngine::atoms<SymEngine::Complex>(*u).empty()) {
            throw SymEngine::NotImplementedError("the derivative of an absolute value is only supported for real values");
        }
        known[each] = SymEngine::mul(SymEngine::div(inside, u), derivative_of(u, x));
    }
    return with_plain_powers_of_abs(known.empty() ? raw : raw->xreplace(known), x);
}

void trace_derivative(const Expr &f, const Var &x, int order, StepTrace &trace)
{
    auto current = f;
    for (int i = 0; i < order; ++i) {
        if (!depends(current, x)) {
            trace.add("constant_rule", derivative_str(current, x), "0", true);
            return;
        }
        const auto ours = differentiate(current, x, trace);
        const auto official = derivative_of(current, x);
        if (!equivalent(with_plain_powers_of_abs(ours, x), official)) {
            throw std::runtime_error("derivative trace disagrees with SymEngine");
        }
        trace.add("rewrite", str(ours), str(official));
        current = official;
    }
}

std::string limit_str(const std::string &f, const Var &x, const Expr &target, int side)
{
    return "Limit(" + f + ", " + x->get_name() + ", " + str(target)
        + (side == 0 ? "" : ", " + std::to_string(side)) + ")";
}

void trace_limit(
    const Expr &f,
    const Var &x,
    const Expr &target,
    int side,
    int told_side,
    const std::string &result,
    StepTrace &trace
)
{
    const auto limit = limit_str(str(f), x, target, told_side);
    if (trace_limit_by_rules(f, x, target, side, told_side, parse(result), trace)) {
        return;
    }
    if (!is_finite_value(target)) {
        if (!divide_by_highest_power(f, x, target, limit, result, trace)) {
            reciprocal_substitution(f, x, target, result, trace);
        }
        return;
    }

    const auto direct = substitute(f, x, target);
    if (is_finite_value(direct)) {
        trace.add("direct_substitution", limit, str(direct), true);
        return;
    }

    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    trace.add(
        "indeterminate_form",
        limit,
        wrap(str(substitute(numerator, x, target))) + "/"
            + wrap(str(substitute(denominator, x, target))),
        true
    );
    if (notable_limit(f, x, target, limit, result, trace)
        || cancel_common_root(numerator, denominator, x, target, told_side, result, trace)) {
        return;
    }

    const auto h = SymEngine::symbol(SymEngine::has_symbol(*f, *SymEngine::symbol("h")) ? "u" : "h");
    const auto shifted = substitute(f, x, SymEngine::add(target, h));
    trace.add(
        "shift_variable",
        x->get_name() + " = " + str(SymEngine::add(target, h)),
        str(shifted),
        true
    );

    constexpr unsigned precision = 12;
    const auto series = series_at_zero(shifted, h, precision);
    const auto expansion = series_text(series, h, precision);
    trace.add("series_expansion", str(shifted), expansion, true);
    trace.add("leading_term", expansion, result, true);
}

void trace_series(
    const Expr &f,
    const Var &x,
    const Expr &point,
    int order,
    const Expr &expansion,
    const std::string &result,
    StepTrace &trace
)
{
    const Expr offset = eq(*point, *SymEngine::zero) ? Expr(x) : SymEngine::sub(x, point);
    Expr derivative = f;
    Expr factorial = SymEngine::one;
    Expr sum = SymEngine::zero;
    std::string terms;
    for (int k = 0; k < order; ++k) {
        if (k > 0) {
            const auto next = derivative_of(derivative, x);
            trace.add("derivative", derivative_str(derivative, x), str(next), true);
            derivative = next;
            factorial = SymEngine::mul(factorial, SymEngine::integer(k));
        }
        const auto value = substitute(derivative, x, point);
        if (!is_finite_value(value)) {
            throw std::runtime_error("not analytic at the expansion point");
        }
        trace.add(
            "evaluate_at_point",
            replace_symbol(str(derivative), x->get_name(), str(point)),
            str(value)
        );
        if (eq(*value, *SymEngine::zero)) {
            continue;
        }
        const auto term = SymEngine::mul(
            SymEngine::div(value, factorial),
            SymEngine::pow(offset, SymEngine::integer(k))
        );
        if (k == 1) {
            trace.add("taylor_term", wrap(str(value)) + "*" + wrap(str(offset)), str(term));
        } else if (k > 1) {
            trace.add(
                "taylor_term",
                wrap(str(value)) + "/" + str(factorial) + "*" + wrap(str(offset))
                    + "**" + std::to_string(k),
                str(term)
            );
        }
        sum = SymEngine::add(sum, term);
        terms += (terms.empty() ? "" : " + ") + str(term);
    }
    // Proving that two sums of nested roots are the same can take forever.
    const auto differs_at = [&](int k) {
        const SymEngine::map_basic_basic at{{x, SymEngine::add(point, SymEngine::integer(k))}};
        const auto value = SymEngine::eval_complex_double(*SymEngine::subs(sum, at));
        return !(std::abs(value - SymEngine::eval_complex_double(*SymEngine::subs(expansion, at))) <= 1e-9 * (1 + std::abs(value)));
    };
    bool is_same = true;
    if (SymEngine::free_symbols(*SymEngine::sub(SymEngine::add(sum, expansion), offset)).size() > 1) {
        is_same = equivalent(sum, expansion);
    } else {
        for (int k = 1; k <= order; ++k) {
            is_same = is_same && !differs_at(k);
        }
    }
    if (!is_same) {
        throw std::runtime_error("series trace disagrees with SymEngine");
    }
    trace.add("assemble_series", terms.empty() ? "0" : terms, result, true);
}

} // namespace mathsdk
