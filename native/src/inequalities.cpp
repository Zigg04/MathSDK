#include "steps.h"

#include <algorithm>
#include <cmath>

#include <symengine/eval_double.h>
#include <symengine/integer.h>
#include <symengine/real_double.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

struct CriticalPoint
{
    Expr value;
    double approx;
    bool included;
};

void require_polynomial(const Expr &poly, const Var &x)
{
    if (!SymEngine::is_polynomial(*poly, SymEngine::set_basic{x})) {
        throw SymEngine::NotImplementedError("Only polynomial and rational inequalities are supported");
    }
}

std::vector<CriticalPoint> critical_points(
    const std::vector<Expr> &zeros,
    const std::vector<Expr> &excluded,
    bool inclusive
)
{
    std::vector<CriticalPoint> points;
    for (const auto &zero : zeros) {
        points.push_back({zero, SymEngine::eval_double(*zero), inclusive});
    }
    for (const auto &value : excluded) {
        points.push_back({value, SymEngine::eval_double(*value), false});
    }
    std::sort(points.begin(), points.end(), [](const auto &a, const auto &b) { return a.approx < b.approx; });
    std::vector<CriticalPoint> distinct;
    for (const auto &point : points) {
        if (!distinct.empty() && equivalent(distinct.back().value, point.value)) {
            distinct.back().included = distinct.back().included && point.included;
        } else {
            distinct.push_back(point);
        }
    }
    return distinct;
}

// The value a student would pick to test the gap before point i: 0 when it
// lies inside, otherwise an integer, and the midpoint only between two points
// with no integer in between.
Expr test_value(const std::vector<CriticalPoint> &points, std::size_t i)
{
    const double lower = i == 0 ? -HUGE_VAL : points[i - 1].approx;
    const double upper = i == points.size() ? HUGE_VAL : points[i].approx;
    if (lower < 0 && 0 < upper) {
        return SymEngine::zero;
    }
    if (i == 0) {
        return SymEngine::integer(static_cast<long>(std::ceil(upper) - 1));
    }
    const double next = std::floor(lower) + 1;
    if (next < upper) {
        return SymEngine::integer(static_cast<long>(next));
    }
    const auto sum = SymEngine::add(points[i - 1].value, points[i].value);
    return SymEngine::expand(SymEngine::div(sum, SymEngine::integer(2)));
}

double sign_at(const Expr &numerator, const Expr &denominator, const Var &x, const Expr &at)
{
    const SymEngine::map_basic_basic point{{x, SymEngine::real_double(SymEngine::eval_double(*at))}};
    return SymEngine::eval_double(*SymEngine::subs(numerator, point))
        / SymEngine::eval_double(*SymEngine::subs(denominator, point));
}

std::vector<RealInterval> joined(
    const std::vector<CriticalPoint> &points,
    const std::vector<bool> &gaps,
    bool with_points
)
{
    std::vector<RealInterval> intervals;
    bool open = false;
    for (std::size_t i = 0; i <= points.size(); ++i) {
        if (gaps[i] && !open) {
            intervals.push_back({i == 0 ? Expr() : points[i - 1].value, Expr(), false, false});
            open = true;
        }
        if (i == points.size()) {
            break;
        }
        const bool point = with_points && points[i].included;
        if (point && !open) {
            intervals.push_back({points[i].value, Expr(), true, false});
            open = true;
        }
        if (open && !(point && gaps[i + 1])) {
            intervals.back().upper = points[i].value;
            intervals.back().upper_closed = point;
            open = false;
        }
    }
    return intervals;
}

std::string interval_str(const Expr &lower, const Expr &upper, bool lower_closed, bool upper_closed)
{
    return std::string(lower_closed ? "[" : "(") + (lower.is_null() ? "-oo" : str(lower)) + ", "
        + (upper.is_null() ? "oo" : str(upper)) + (upper_closed ? "]" : ")");
}

} // namespace

std::string intervals_str(const std::vector<RealInterval> &intervals)
{
    if (intervals.empty()) {
        return "EmptySet";
    }
    std::string out;
    for (const auto &interval : intervals) {
        out += out.empty() ? "" : " U ";
        const bool point = !interval.lower.is_null() && !interval.upper.is_null()
            && SymEngine::eq(*interval.lower, *interval.upper);
        out += point
            ? "{" + str(interval.lower) + "}"
            : interval_str(interval.lower, interval.upper, interval.lower_closed, interval.upper_closed);
    }
    return out;
}

std::vector<RealInterval> inequality_solution(const Inequality &inequality, const Var &x, StepTrace *trace)
{
    const bool below = inequality.relation[0] == '<';
    const bool inclusive = inequality.relation.size() == 2;
    const auto difference = SymEngine::sub(inequality.lhs, inequality.rhs);
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(difference, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    numerator = SymEngine::expand(numerator);
    denominator = SymEngine::expand(denominator);
    require_polynomial(numerator, x);

    auto zeros = real_roots(numerator, x);
    sort_values(zeros);
    auto excluding = inequality.denominators;
    excluding.push_back(denominator);
    std::vector<Expr> excluded;
    for (const auto &each : excluding) {
        require_polynomial(each, x);
        const auto roots = real_roots(each, x);
        excluded.insert(excluded.end(), roots.begin(), roots.end());
    }
    excluded = distinct_roots(excluded);
    sort_values(excluded);
    const auto points = critical_points(zeros, excluded, inclusive);

    std::vector<Expr> tests;
    std::vector<double> signs;
    std::vector<bool> gaps;
    for (std::size_t i = 0; i <= points.size(); ++i) {
        tests.push_back(test_value(points, i));
        signs.push_back(sign_at(numerator, denominator, x, tests.back()));
        gaps.push_back(signs.back() == 0 ? inclusive : (below ? signs.back() < 0 : signs.back() > 0));
    }
    const auto intervals = joined(points, gaps, true);

    if (trace != nullptr) {
        const auto relation = " " + inequality.relation + " ";
        auto current = str(inequality.lhs) + relation + str(inequality.rhs);
        if (!SymEngine::eq(*inequality.rhs, *SymEngine::zero)) {
            const auto moved = ordered(difference, x) + relation + "0";
            trace->add("move_terms", current, moved);
            current = moved;
        }
        if (!SymEngine::eq(*denominator, *SymEngine::one)) {
            const auto fraction = wrap(ordered(numerator, x)) + "/" + wrap(ordered(denominator, x)) + relation + "0";
            trace->add("common_denominator", current, fraction);
            current = fraction;
        }
        if (!excluded.empty()) {
            std::string restriction;
            for (const auto &value : excluded) {
                restriction += (restriction.empty() ? "" : ", ") + x->get_name() + " != " + str(value);
            }
            trace->add("domain_restriction", current, restriction, true);
        }
        if (SymEngine::has_symbol(*numerator, *x)) {
            const auto equation = ordered(numerator, x) + " = 0";
            trace->add("related_equation", current, equation, true);
            trace_solve(equation, x, numerator, zeros, *trace);
        }

        boost::json::array table;
        for (std::size_t i = 0; i <= points.size(); ++i) {
            const auto lower = i == 0 ? Expr() : points[i - 1].value;
            const auto upper = i == points.size() ? Expr() : points[i].value;
            table.push_back(boost::json::object{
                {"interval", interval_str(lower, upper, false, false)},
                {"test", str(tests[i])},
                {"sign", signs[i] == 0 ? "zero" : signs[i] < 0 ? "negative" : "positive"},
            });
        }
        const auto by_sign = intervals_str(joined(points, gaps, false));
        trace->add("sign_table", current, by_sign, true);
        trace->set_data(trace->size() - 1, boost::json::object{{"intervals", table}});
        trace->add("include_endpoints", by_sign, intervals_str(intervals));
    }
    return intervals;
}

} // namespace mathsdk
