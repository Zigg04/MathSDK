#include "wrapped_equations.h"

#include <algorithm>
#include <cmath>

#include <symengine/add.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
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

void collect_wrappers(const Expr &expr, const Var &x, SymEngine::set_basic &wrappers)
{
    if (!SymEngine::has_symbol(*expr, *x) || SymEngine::eq(*expr, *x)) {
        return;
    }
    if (SymEngine::is_a<SymEngine::Add>(*expr) || SymEngine::is_a<SymEngine::Mul>(*expr)
        || (SymEngine::is_a<SymEngine::Pow>(*expr) && SymEngine::is_a<SymEngine::Integer>(*expr->get_args().back()))) {
        for (const auto &arg : expr->get_args()) {
            collect_wrappers(arg, x, wrappers);
        }
    } else {
        wrappers.insert(expr);
    }
}

namespace
{

struct Candidate
{
    Expr value;
    // A fraction with 145 digits when the value is a decimal.
    Expr precise;

    bool rounded() const
    {
        return SymEngine::is_a<SymEngine::RealDouble>(*value);
    }
};

struct Search
{
    std::vector<Candidate> candidates;
    // Whether the equation became one that is true for every x, such as
    // abs(x) = x, whose solutions are an interval.
    bool always_true = false;
};

double number(const Expr &value)
{
    return SymEngine::eval_double(*value);
}

// Whether expr is made of powers, logarithms and absolute values with real
// constants.
bool is_real_algebra(const Expr &expr, const Var &x)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        try {
            return std::isfinite(number(expr));
        } catch (const SymEngine::SymEngineException &) {
            return false;
        }
    }
    const auto args = expr->get_args();
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        const auto &exponent = args.back();
        const bool is_exponential = SymEngine::has_symbol(*exponent, *x);
        const bool allowed = is_exponential
            ? !SymEngine::has_symbol(*args.front(), *x) && number(args.front()) > 0
            : SymEngine::is_a<SymEngine::Integer>(*exponent) || SymEngine::is_a<SymEngine::Rational>(*exponent);
        if (!allowed) {
            return false;
        }
    } else if (!SymEngine::is_a<SymEngine::Add>(*expr) && !SymEngine::is_a<SymEngine::Mul>(*expr)
               && !SymEngine::is_a<SymEngine::Log>(*expr) && !SymEngine::is_a<SymEngine::Abs>(*expr)) {
        return SymEngine::eq(*expr, *x);
    }
    return std::all_of(args.begin(), args.end(), [&](const auto &arg) { return is_real_algebra(arg, x); });
}

void collect_rational_roots(
    const Expr &lhs,
    const Expr &rhs,
    const Expr &numerator,
    const Expr &denominator,
    const Var &x,
    Search &search,
    StepTrace *trace
)
{
    constexpr int max_degree = 16;
    const auto degree = polynomial_degree(numerator, x);
    if (degree > max_degree) {
        throw SymEngine::NotImplementedError("the equation becomes a polynomial of a degree that is too high");
    }
    std::vector<Expr> roots;
    for (const auto &root : readable_roots(numerator, x)) {
        if (!is_zero_to_100_digits(SymEngine::subs(denominator, {{x, root}}))) {
            roots.push_back(in_school_form(degree == 1 ? SymEngine::expand(root) : root));
        }
    }
    if (trace != nullptr && !solved_for(lhs, rhs, x)) {
        trace_solve(equation_str(lhs, rhs), x, SymEngine::sub(lhs, rhs), roots, *trace, false);
    }
    std::vector<Expr> precise;
    for (const auto &root : roots) {
        Candidate candidate{root, root};
        if (candidate.rounded()) {
            if (precise.empty()) {
                precise = precise_roots(numerator, x);
            }
            candidate.precise = *std::min_element(precise.begin(), precise.end(), [&](const auto &a, const auto &b) {
                return std::abs(number(a) - number(root)) < std::abs(number(b) - number(root));
            });
        }
        search.candidates.push_back(candidate);
    }
}

// Adds every real solution of lhs = rhs, along with others that are not.
void collect_candidates(
    const Expr &lhs,
    const Expr &rhs,
    const Var &x,
    int depth,
    Search &search,
    StepTrace *trace
)
{
    constexpr int max_depth = 12;
    constexpr std::size_t max_terms = 40;
    const auto expanded = SymEngine::expand(SymEngine::sub(lhs, rhs));
    const auto zero = without_hidden_zeros(expanded, x);
    // sqrt(x - (x + 3)) is the root of a negative number once expanded.
    if (!is_real_algebra(zero, x)) {
        throw SymEngine::NotImplementedError("the equation has a constant that is not real or is too large");
    }
    if (!SymEngine::eq(*zero, *expanded)) {
        if (trace != nullptr) {
            trace->add("move_terms", equation_str(lhs, rhs), str(zero) + " = 0", true);
        }
        return collect_candidates(zero, SymEngine::zero, x, depth, search, trace);
    }
    SymEngine::set_basic wrappers;
    collect_wrappers(zero, x, wrappers);
    if (wrappers.empty()) {
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(zero, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        numerator = without_hidden_zeros(SymEngine::expand(numerator), x);
        if (SymEngine::has_symbol(*numerator, *x)) {
            collect_rational_roots(lhs, rhs, numerator, denominator, x, search, trace);
            return;
        }
        const bool holds = is_zero_to_100_digits(numerator);
        search.always_true = search.always_true || holds;
        if (trace != nullptr) {
            trace->add(
                holds ? "always_true" : "contradiction",
                equation_str(lhs, rhs),
                holds ? "0 = 0" : "EmptySet",
                true
            );
        }
        return;
    }
    // An exponential never goes away by raising to a power.
    const bool has_others = std::any_of(wrappers.begin(), wrappers.end(), [&](const auto &each) { return !is_root_of(each, x); });
    const bool is_hopeless = has_others && SymEngine::is_a<SymEngine::Add>(*zero) && zero->get_args().size() > max_terms;
    if (depth < max_depth && !is_hopeless) {
        const auto solve_each = [&](const Equations &equations) {
            for (const auto &[left, right] : equations) {
                collect_candidates(left, right, x, depth + 1, search, trace);
            }
        };
        if (const auto equations = equal_powers(lhs, rhs, wrappers, x, false, trace)) {
            return solve_each(*equations);
        }
        Equations factors;
        for (const auto &factor : zero_factors(lhs, rhs, x, trace)) {
            factors.emplace_back(factor, SymEngine::zero);
        }
        if (!factors.empty()) {
            return solve_each(factors);
        }
        std::vector<Expr> denominators;
        if (const auto equations = simpler_equations(lhs, rhs, wrappers, denominators, x, true, trace)) {
            return solve_each(*equations);
        }
    }
    throw SymEngine::NotImplementedError("the equation does not reduce to a polynomial in " + x->get_name());
}

// Sorted, and each value once: the exact one, or the shortest.
std::vector<Candidate> distinct(std::vector<Candidate> candidates)
{
    std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        return number(a.precise) < number(b.precise);
    });
    const auto same = [](const Candidate &a, const Candidate &b) {
        const double distance = std::abs(number(a.precise) - number(b.precise));
        return a.rounded() || b.rounded() ? distance <= 1e-12 * std::max(1.0, std::abs(number(a.precise)))
                                          : is_zero_to_100_digits(SymEngine::sub(a.value, b.value));
    };
    const auto cost = [](const Candidate &each) { return str(each.value).size() + (each.rounded() ? 1000 : 0); };
    std::vector<Candidate> found;
    for (const auto &candidate : candidates) {
        if (found.empty() || !same(found.back(), candidate)) {
            found.push_back(candidate);
        } else if (cost(candidate) < cost(found.back())) {
            found.back() = candidate;
        }
    }
    return found;
}

// Where something inside a root, an absolute value or a logarithm, or a
// denominator, changes sign.
void collect_breakpoints(const Expr &expr, const Var &x, std::vector<Candidate> &points)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        return;
    }
    const auto args = expr->get_args();
    const bool is_power = SymEngine::is_a<SymEngine::Pow>(*expr) && !SymEngine::has_symbol(*args.back(), *x);
    if (is_root_of(expr, x) || SymEngine::is_a<SymEngine::Log>(*expr)
        || (is_power && SymEngine::down_cast<const SymEngine::Number &>(*args.back()).is_negative())) {
        Search search;
        collect_candidates(args.front(), SymEngine::zero, x, 0, search, nullptr);
        points.insert(points.end(), search.candidates.begin(), search.candidates.end());
    }
    for (const auto &arg : args) {
        collect_breakpoints(arg, x, points);
    }
}

// For an equation that became one that is always true: either it is so between
// two of its breakpoints, and then its solutions cannot be listed, or only
// some of the breakpoints may be solutions.
void add_breakpoints(const Expr &zero_form, const TypedDomain &domain, const Var &x, Search &search)
{
    std::vector<Candidate> points;
    collect_breakpoints(zero_form, x, points);
    for (const auto *expressions : {&domain.denominators, &domain.radicands, &domain.logarithms}) {
        for (const auto &each : *expressions) {
            collect_breakpoints(SymEngine::log(each), x, points);
        }
    }
    points = distinct(points);
    std::vector<double> ends{points.empty() ? -5.0 : number(points.front().precise) - 5};
    for (const auto &point : points) {
        ends.push_back(number(point.precise));
    }
    ends.push_back(ends.back() + 10);
    for (std::size_t i = 1; i < ends.size(); ++i) {
        const auto holds = [&](double part) {
            const auto point = typed_fraction(ends[i - 1] + part * (ends[i] - ends[i - 1]));
            return is_zero_at(zero_form, x, point) && is_defined_at(domain, x, point);
        };
        if (holds(0.3719) && holds(0.6143)) {
            throw SymEngine::NotImplementedError(fills_an_interval);
        }
    }
    search.candidates.insert(search.candidates.end(), points.begin(), points.end());
}

// sqrt(2 + 7) = 2 - 5 as 3 != -3, for the solutions that are not of lhs = rhs.
void trace_rejected(const Expr &lhs, const Expr &rhs, const Expr &value, const Var &x, StepTrace &trace)
{
    const SymEngine::map_basic_basic at{{x, value}};
    const auto left = SymEngine::expand(substitute_real(lhs, at));
    const auto right = SymEngine::expand(substitute_real(rhs, at));
    if (SymEngine::is_a_Number(*left) && SymEngine::is_a_Number(*right) && !SymEngine::is_a_Complex(*left)
        && !SymEngine::is_a_Complex(*right) && is_finite_value(left) && is_finite_value(right)
        && !SymEngine::eq(*left, *right)) {
        trace.add(
            "reject_solution",
            replace_symbol(str(lhs) + " = " + str(rhs), x->get_name(), str(value)),
            str(left) + " != " + str(right),
            true
        );
    }
}

} // namespace

Expr printed_value(const RealPoint &point)
{
    return point.rounded ? decimal_of(point.value) : point.value;
}

Expr without_decimals(const Expr &expr)
{
    SymEngine::map_basic_basic fractions;
    for (const auto &decimal : SymEngine::atoms<SymEngine::RealDouble>(*expr)) {
        fractions[decimal] = typed_fraction(SymEngine::down_cast<const SymEngine::RealDouble &>(*decimal).as_double());
    }
    return SymEngine::subs(expr, fractions);
}

std::vector<RealPoint> radical_zeros(
    const Expr &lhs,
    const Expr &rhs,
    const TypedDomain &domain,
    const Var &x,
    StepTrace *trace,
    bool verify
)
{
    const auto zero_form = SymEngine::sub(lhs, rhs);
    Search search;
    collect_candidates(lhs, rhs, x, 0, search, trace);
    if (search.always_true) {
        add_breakpoints(zero_form, domain, x, search);
    }
    const auto candidates = distinct(search.candidates);
    std::vector<Expr> found;
    std::vector<Expr> valid;
    std::vector<RealPoint> zeros;
    for (const auto &each : candidates) {
        found.push_back(each.value);
        if (is_zero_at(zero_form, x, each.precise, each.rounded())
            && is_defined_at(domain, x, each.precise, each.rounded())) {
            valid.push_back(each.value);
            zeros.push_back({each.precise, each.rounded()});
        } else if (trace != nullptr && SymEngine::is_a_Number(*each.value) && !each.rounded()) {
            trace_rejected(lhs, rhs, each.value, x, *trace);
        }
    }
    // An equation that became one that is always true is no longer the way to
    // find its isolated solutions, so any that is seen to be missing is told.
    if (search.always_true) {
        const auto lower = (candidates.empty() ? 0 : number(candidates.front().precise)) - 20;
        const auto upper = (candidates.empty() ? 0 : number(candidates.back().precise)) + 20;
        for (const auto &text : numeric_roots(zero_form, domain, x, lower, upper)) {
            const bool listed = std::any_of(valid.begin(), valid.end(), [&](const auto &root) {
                return std::abs(number(root) - std::stod(text)) < 1e-6;
            });
            if (!listed) {
                throw SymEngine::NotImplementedError("not every solution of the equation is found exactly");
            }
        }
    }
    if (trace != nullptr) {
        if (valid.size() < found.size()) {
            trace->add("check_solutions", roots_str(x, found), roots_str(x, valid), true);
        }
        if (verify) {
            verify_roots(lhs, rhs, valid, x, *trace);
        }
    }
    return zeros;
}

bool radical_roots(
    const std::string &equation,
    const Expr &,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
)
{
    const auto [lhs, rhs] = sides(equation);
    if (!is_real_algebra(SymEngine::sub(lhs, rhs), x)) {
        return false;
    }
    check_digits(SymEngine::sub(lhs, rhs));
    const auto domain = typed_domain(equation, {x});
    if (trace != nullptr) {
        trace_real_domain(lhs, rhs, domain.denominators, x, *trace);
    }
    roots.clear();
    for (const auto &zero : radical_zeros(lhs, rhs, domain, x, trace)) {
        roots.push_back(printed_value(zero));
    }
    return true;
}

} // namespace mathsdk
