#include "symbolic_integral.h"

#include <algorithm>
#include <cmath>
#include <iterator>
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

RCP<const Basic> integrate(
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

bool always_positive(const RCP<const Basic> &expr, const RCP<const Symbol> &x)
{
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

RCP<const Basic> arctangent(const RCP<const Basic> &base, const RCP<const Symbol> &x)
{
    const SymEngine::map_basic_basic at_zero{{x, SymEngine::zero}};
    const auto constant = SymEngine::expand(SymEngine::subs(base, at_zero));
    const auto square = SymEngine::div(
        SymEngine::diff(SymEngine::diff(base, x), x),
        SymEngine::integer(2)
    );
    const auto rebuilt = SymEngine::add(constant, SymEngine::mul(square, SymEngine::pow(x, SymEngine::integer(2))));
    if (!is_positive_number(constant) || !is_positive_number(square)
        || !SymEngine::eq(*SymEngine::expand(SymEngine::sub(base, rebuilt)), *SymEngine::zero)) {
        return SymEngine::RCP<const Basic>();
    }
    return SymEngine::div(
        SymEngine::atan(SymEngine::mul(x, SymEngine::sqrt(SymEngine::div(square, constant)))),
        SymEngine::sqrt(SymEngine::mul(constant, square))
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
    return noted(
        trace,
        SymEngine::eq(*arg, *x) ? rule : "linear_substitution",
        expr,
        x,
        linear_substitution(arg, x, table)
    );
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
            const auto arctan = arctangent(base, x);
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

RCP<const Basic> substitution(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace, int depth)
{
    static const auto u = SymEngine::symbol("__mathsdk_u");
    for (const auto &factor : expr->get_args()) {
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
            const auto ratio = SymEngine::div(SymEngine::div(expr, factor), SymEngine::diff(inner, x));
            if (depends_on(ratio, x)) {
                continue;
            }
            const SymEngine::map_basic_basic to_u{{inner, u}};
            const auto outer = SymEngine::subs(factor, to_u);
            if (depends_on(outer, x)) {
                continue;
            }
            const auto antiderivative = integrate(outer, u, nullptr, depth + 1);
            if (antiderivative.is_null()) {
                continue;
            }
            const SymEngine::map_basic_basic back{{u, inner}};
            return noted(
                trace,
                "u_substitution",
                expr,
                x,
                SymEngine::mul(ratio, without_positive_abs(SymEngine::subs(antiderivative, back), x))
            );
        }
    }
    return SymEngine::RCP<const Basic>();
}

RCP<const Basic> by_parts(const RCP<const Basic> &expr, const RCP<const Symbol> &x, StepTrace *trace, int depth)
{
    const SymEngine::set_basic variables{x};
    RCP<const Basic> polynomial = SymEngine::one;
    RCP<const Basic> other = SymEngine::one;
    for (const auto &factor : expr->get_args()) {
        if (SymEngine::is_polynomial(*factor, variables)) {
            polynomial = SymEngine::mul(polynomial, factor);
        } else {
            other = SymEngine::mul(other, factor);
        }
    }
    if (!depends_on(polynomial, x) || !depends_on(other, x)) {
        return SymEngine::RCP<const Basic>();
    }
    const bool logarithm = SymEngine::is_a<SymEngine::Log>(*other);
    const auto u = logarithm ? other : polynomial;
    std::vector<std::size_t> parts;
    const auto v = integrate_part(logarithm ? polynomial : other, x, trace, depth, parts);
    if (v.is_null()) {
        return SymEngine::RCP<const Basic>();
    }
    const auto rest = integrate_part(
        SymEngine::expand(SymEngine::mul(SymEngine::diff(without_abs(u, x), x), v)), x, trace, depth, parts
    );
    if (rest.is_null()) {
        return SymEngine::RCP<const Basic>();
    }
    return noted(trace, "integration_by_parts", expr, x, SymEngine::sub(SymEngine::mul(u, v), rest), parts);
}

// tan = sin/cos and sin(2*x) = 2*sin(x)*cos(x) are beyond SymEngine's
// simplifier, so a derivative that does not reduce to the integrand
// symbolically must still match it at several sample points.
bool agree_numerically(const RCP<const Basic> &a, const RCP<const Basic> &b)
{
    const double samples[] = {0.3183098862, 0.7071067812, 1.2247448714, -0.5772156649, 2.1972245773};
    const auto symbols = SymEngine::free_symbols(*SymEngine::sub(a, b));
    int compared = 0;
    for (std::size_t i = 0; i < 5; ++i) {
        SymEngine::map_basic_basic at;
        auto k = i;
        for (const auto &symbol : symbols) {
            at[symbol] = SymEngine::real_double(samples[k++ % 5]);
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

RCP<const Basic> integrate(
    const RCP<const Basic> &expr,
    const RCP<const Symbol> &x,
    StepTrace *trace,
    int depth
)
{
    // Integration by parts can lead back to the integral it started from, as
    // x**2/(x + 1) does, so the recursion stops at a fixed depth.
    constexpr int max_depth = 32;
    if (depth > max_depth) {
        return SymEngine::RCP<const Basic>();
    }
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
            return substituted.is_null() ? by_parts(expr, x, trace, depth) : substituted;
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
            SymEngine::mul(constant_part, variable_integral),
            parts
        );
    }

    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &pow_expr = SymEngine::down_cast<const SymEngine::Pow &>(*expr);
        return integrate_pow(expr, pow_expr.get_base(), pow_expr.get_exp(), x, trace);
    }

    return integrate_one_arg_function(expr, x, trace);
}

} // namespace

SymEngine::RCP<const SymEngine::Basic> try_integrate(
    const SymEngine::RCP<const SymEngine::Basic> &expr,
    const SymEngine::RCP<const SymEngine::Symbol> &variable,
    StepTrace *trace
)
{
    const auto candidate = integrate(expr, variable, trace, 0);
    if (candidate.is_null()) {
        return candidate;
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

} // namespace mathsdk
