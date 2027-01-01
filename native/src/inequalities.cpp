#include "wrapped_equations.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <iterator>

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
namespace
{

struct CriticalPoint
{
    Expr value;
    double approx;
    bool included;
    RealPoint place;
};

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
        return whole_number(std::min(std::ceil(upper) - 1, std::nextafter(upper, -HUGE_VAL)));
    }
    const double next = std::max(std::floor(lower) + 1, std::nextafter(lower, HUGE_VAL));
    if (next < upper) {
        return whole_number(next);
    }
    const auto sum = SymEngine::add(points[i - 1].value, points[i].value);
    return SymEngine::expand(SymEngine::div(sum, SymEngine::integer(2)));
}

int sign_at(const Expr &numerator, const Expr &denominator, const Var &x, const Expr &at)
{
    const auto sign = sign_near(SymEngine::div(numerator, denominator), x, {at});
    if (!sign) {
        throw SymEngine::NotImplementedError("the sign of the inequality is not found everywhere");
    }
    return *sign;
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

namespace
{

bool is_even_root(const Expr &expr, const Var &x)
{
    return is_root_of(expr, x) && !SymEngine::is_a<SymEngine::Abs>(*expr)
        && SymEngine::down_cast<const SymEngine::Rational &>(*expr->get_args().back()).get_den()->as_integer_class() % 2 == 0;
}

bool has_only_roots(const Expr &expr, const Var &x)
{
    if (!SymEngine::has_symbol(*expr, *x)) {
        return rough_value(expr).has_value();
    }
    const auto args = expr->get_args();
    if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
        return has_only_roots(args.front(), x)
            && (SymEngine::is_a<SymEngine::Integer>(*args.back()) || SymEngine::is_a<SymEngine::Rational>(*args.back()));
    }
    if (!SymEngine::is_a<SymEngine::Add>(*expr) && !SymEngine::is_a<SymEngine::Mul>(*expr)
        && !SymEngine::is_a<SymEngine::Abs>(*expr)) {
        return SymEngine::eq(*expr, *x);
    }
    return std::all_of(args.begin(), args.end(), [&](const auto &arg) { return has_only_roots(arg, x); });
}

Expr with_absolute_squares(const Expr &f, const Var &x)
{
    SymEngine::map_basic_basic rewritten;
    for (const auto &each : SymEngine::atoms<SymEngine::Pow>(*f)) {
        const auto base = each->get_args().front();
        if (!is_root_of(each, x) || !SymEngine::is_polynomial(*base, {x}) || polynomial_degree(base, x) != 2) {
            continue;
        }
        const auto by_power = coefficients_of(SymEngine::expand(base), x);
        const auto inside = SymEngine::add(
            SymEngine::mul(by_power[2], x), SymEngine::div(by_power[1], SymEngine::integer(2))
        );
        const auto rest = SymEngine::sub(SymEngine::mul(inside, inside), SymEngine::mul(by_power[2], base));
        if (SymEngine::eval_double(*by_power[2]) > 0 && SymEngine::eq(*SymEngine::expand(rest), *SymEngine::zero)) {
            const auto exponent = each->get_args().back();
            rewritten[each] = SymEngine::div(
                SymEngine::pow(SymEngine::abs(inside), SymEngine::mul(SymEngine::integer(2), exponent)),
                SymEngine::pow(by_power[2], exponent)
            );
        }
    }
    return SymEngine::xreplace(f, rewritten);
}

std::vector<CriticalPoint> in_order(const std::vector<RealPoint> &places, const Var &x)
{
    std::vector<CriticalPoint> points;
    for (const auto &place : places) {
        const auto same = std::find_if(points.begin(), points.end(), [&](const auto &each) {
            return is_zero_at(SymEngine::sub(x, each.place.value), x, place.value, place.rounded || each.place.rounded);
        });
        if (same == points.end()) {
            points.push_back({printed_value(place), SymEngine::eval_double(*place.value), false, place});
        } else if (same->place.rounded && !place.rounded) {
            *same = {place.value, same->approx, false, place};
        }
    }
    std::sort(points.begin(), points.end(), [](const auto &a, const auto &b) { return a.approx < b.approx; });
    return points;
}

// Every point where f may start or stop being 0, along with others.
std::vector<RealPoint> zeros_and_edges(const Expr &f, const Var &x)
{
    if (!SymEngine::has_symbol(*f, *x)) {
        return {};
    }
    try {
        return radical_zeros(f, SymEngine::zero, domain_of(f), x, nullptr);
    } catch (const std::exception &) {
    }
    try {
        return real_zeros(f, x).zeros;
    } catch (const std::exception &) {
    }
    const auto squared = with_absolute_squares(f, x);
    std::vector<RealPoint> found;
    for (const auto &each : SymEngine::atoms<SymEngine::Abs, SymEngine::Pow>(*squared)) {
        const auto args = each->get_args();
        if (!SymEngine::is_a<SymEngine::Pow>(*each) || !SymEngine::is_a<SymEngine::Integer>(*args.back())
            || SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).is_negative()) {
            const auto edges = zeros_and_edges(args.front(), x);
            found.insert(found.end(), edges.begin(), edges.end());
        }
    }
    const auto domain = domain_of(squared);
    for (const auto *expressions : {&domain.denominators, &domain.radicands, &domain.logarithms}) {
        for (const auto &each : *expressions) {
            const auto edges = zeros_and_edges(each, x);
            found.insert(found.end(), edges.begin(), edges.end());
        }
    }
    const auto points = in_order(found, x);
    for (std::size_t i = 0; i <= points.size(); ++i) {
        const double lower = i == 0 ? (points.empty() ? 0 : points.front().approx) - 5 : points[i - 1].approx;
        const double upper = i == points.size() ? lower + 5 : points[i].approx;
        const auto part = [&](double fraction) { return typed_fraction(lower + fraction * (upper - lower)); };
        if (!is_defined_at(domain, x, part(0.4871))) {
            continue;
        }
        const auto here = SymEngine::expand(without_signs(squared, x, part(0.4871)));
        if (sign_near(here, x, {part(0.3719)}) == 0 && sign_near(here, x, {part(0.4871)}) == 0
            && sign_near(here, x, {part(0.6143)}) == 0) {
            continue;
        }
        std::vector<RealPoint> zeros;
        try {
            zeros = radical_zeros(here, SymEngine::zero, domain_of(here), x, nullptr);
        } catch (const std::exception &) {
            zeros = real_zeros(here, x).zeros;
        }
        std::copy_if(zeros.begin(), zeros.end(), std::back_inserter(found), [&](const auto &zero) {
            const double value = SymEngine::eval_double(*zero.value);
            return (i == 0 || value > lower) && (i == points.size() || value < upper);
        });
    }
    return found;
}

} // namespace

std::vector<std::pair<const char *, std::string>> domain_conditions(const TypedDomain &domain, const Var &x)
{
    std::string restriction;
    std::string positive;
    std::string roots;
    const auto add = [&](std::string &all, const Expr &expr, const char *relation) {
        const auto one = str(expr) + relation;
        if (SymEngine::has_symbol(*expr, *x) && (", " + all + ", ").find(", " + one + ", ") == std::string::npos) {
            all += (all.empty() ? "" : ", ") + one;
        }
    };
    SymEngine::set_basic divides;
    for (const auto &each : domain.denominators) {
        if (is_even_root(each, x)) {
            divides.insert(each->get_args().front());
        } else {
            add(restriction, each, " != 0");
        }
    }
    for (const auto &each : domain.logarithms) {
        add(positive, each, " > 0");
    }
    for (const auto &each : domain.radicands) {
        if (divides.count(each) != 0) {
            add(roots, each, " > 0");
        } else if (!SymEngine::is_a<SymEngine::Abs>(*each)) {
            add(roots, each, " >= 0");
        }
    }
    std::vector<std::pair<const char *, std::string>> conditions{
        {"domain_restriction", restriction}, {"domain_restriction", positive}, {"root_domain", roots}
    };
    conditions.erase(
        std::remove_if(conditions.begin(), conditions.end(), [](const auto &each) { return each.second.empty(); }),
        conditions.end()
    );
    return conditions;
}

namespace
{

// The sign of f at a point, or nothing where it is not real.
using Sign = std::optional<int>;

// The signs at the points and in the gap before each one, and after the last.
struct Signs
{
    std::vector<CriticalPoint> points;
    std::vector<Sign> at_points;
    std::vector<Sign> gaps;
    std::vector<Expr> tests;
};

Signs signs_of(const Expr &f, TypedDomain domain, const Var &x)
{
    check_digits(f);
    const auto parsed = domain_of(f);
    std::vector<Expr> parts{f};
    for (const auto list : {&TypedDomain::denominators, &TypedDomain::radicands, &TypedDomain::logarithms}) {
        auto &expressions = domain.*list;
        expressions.insert(expressions.end(), (parsed.*list).begin(), (parsed.*list).end());
        parts.insert(parts.end(), expressions.begin(), expressions.end());
    }
    std::vector<RealPoint> places;
    for (const auto &each : SymEngine::set_basic(parts.begin(), parts.end())) {
        if (!has_only_roots(each, x) && !is_known_to_real_zeros(each, x)) {
            throw SymEngine::NotImplementedError("it has a function or a power that is not supported");
        }
        const auto zeros = zeros_and_edges(each, x);
        places.insert(places.end(), zeros.begin(), zeros.end());
    }
    Signs found{in_order(places, x), {}, {}, {}};
    auto &points = found.points;
    auto &at_points = found.at_points;
    auto &signs = found.gaps;
    auto &tests = found.tests;

    const auto sign_of = [&](const RealPoint &place) -> Sign {
        if (!is_defined_at(domain, x, place.value, place.rounded)) {
            return std::nullopt;
        }
        auto sign = sign_near(f, x, place, true);
        if (!sign) {
            // Where f is real only at the point, rounding leaves the root of a
            // negative number instead of the one of 0.
            SymEngine::map_basic_basic zeros;
            for (const auto &each : SymEngine::atoms<SymEngine::Pow>(*f)) {
                if (is_even_root(each, x) && is_zero_at(each->get_args().front(), x, place.value, place.rounded)) {
                    zeros[each] = SymEngine::zero;
                }
            }
            sign = sign_near(SymEngine::xreplace(f, zeros), x, place, true);
        }
        if (!sign) {
            throw SymEngine::NotImplementedError("the sign of the inequality is not found everywhere");
        }
        return sign;
    };
    const auto find_signs = [&] {
        at_points.clear();
        signs.clear();
        tests.clear();
        for (std::size_t i = 0; i <= points.size(); ++i) {
            tests.push_back(test_value(points, i));
            const auto test = without_decimals(tests.back());
            signs.push_back(sign_of({test}));
            if (signs.back() == 0 && hides_small_term(f, x, test)) {
                throw SymEngine::NotImplementedError("the sign of the inequality is not found everywhere");
            }
            if (i < points.size()) {
                at_points.push_back(sign_of(points[i].place));
            }
        }
    };
    find_signs();
    std::vector<CriticalPoint> kept;
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (at_points[i] != signs[i] || at_points[i] != signs[i + 1]) {
            kept.push_back(points[i]);
        }
    }
    points = kept;
    find_signs();
    return found;
}

std::vector<RealInterval> root_inequality_solution(const Inequality &inequality, const Var &x, StepTrace *trace)
{
    const bool below = inequality.relation[0] == '<';
    const bool inclusive = inequality.relation.size() == 2;
    const auto relation = " " + inequality.relation + " ";
    const auto &lhs = inequality.lhs;
    const auto &rhs = inequality.rhs;
    const auto f = SymEngine::sub(lhs, rhs);
    const auto &domain = inequality.domain;
    auto found = signs_of(f, domain, x);
    auto &points = found.points;
    const auto &at_points = found.at_points;
    const auto &signs = found.gaps;
    const auto &tests = found.tests;

    const auto holds = [&](const Sign &sign) {
        return sign && (*sign == 0 ? inclusive : below ? *sign < 0 : *sign > 0);
    };
    const auto where = [&](const auto &gap_is_in, const auto &point_is_in) {
        std::vector<bool> gaps;
        for (const auto &sign : signs) {
            gaps.push_back(gap_is_in(sign));
        }
        for (std::size_t i = 0; i < points.size(); ++i) {
            points[i].included = point_is_in(at_points[i]);
        }
        return joined(points, gaps, true);
    };
    const auto intervals = where(holds, holds);
    if (trace == nullptr) {
        return intervals;
    }

    const auto typed = str(lhs) + relation + str(rhs);
    const auto conditions = domain_conditions(domain, x);
    if (!conditions.empty()) {
        const auto parsed = domain_of(f).radicands;
        const SymEngine::set_basic kept_roots(parsed.begin(), parsed.end());
        const bool is_cancelled = std::any_of(domain.radicands.begin(), domain.radicands.end(), [&](const auto &each) {
            return kept_roots.count(each) == 0;
        });
        std::string all;
        for (const auto &[rule, condition] : conditions) {
            trace->add(rule, is_cancelled ? inequality.text : typed, condition, true);
            all += (all.empty() ? "" : ", ") + condition;
        }
        const auto is_real = [](const Sign &sign) { return sign.has_value(); };
        const auto real = where(is_real, is_real);
        trace->add("domain_intervals", all, intervals_str(real), true);
        if (real.empty()) {
            return intervals;
        }
    }
    if (SymEngine::has_symbol(*f, *x)) {
        const auto equation = equation_str(lhs, rhs);
        trace->add("related_equation", typed, equation, true);
        const auto solved_from = trace->size();
        try {
            radical_zeros(lhs, rhs, domain, x, trace);
        } catch (const std::exception &error) {
            if (std::string(error.what()) == fills_an_interval) {
                const auto is_zero = [](const Sign &sign) { return sign == 0; };
                trace->add("equality_intervals", equation, intervals_str(where(is_zero, is_zero)), true);
            } else {
                std::vector<Expr> zeros;
                for (std::size_t i = 0; i < points.size(); ++i) {
                    if (at_points[i] == 0) {
                        zeros.push_back(points[i].value);
                    }
                }
                trace->truncate(solved_from);
                trace->add("numeric_search", equation, roots_str(x, zeros), true);
            }
        }
    }
    auto current = typed;
    if (!SymEngine::eq(*rhs, *SymEngine::zero)) {
        const auto moved = ordered(distributed(SymEngine::minus_one, rhs), x);
        const bool is_negative = moved[0] == '-';
        const auto left = SymEngine::eq(*lhs, *SymEngine::zero)
            ? moved
            : str(lhs) + (is_negative ? " - " + moved.substr(1) : " + " + moved);
        trace->add("move_terms", typed, left + relation + "0");
        current = left + relation + "0";
    }
    boost::json::array table;
    const auto add_row = [&](const std::string &interval, const Expr &test, int sign) {
        table.push_back(boost::json::object{
            {"interval", interval},
            {"test", str(test)},
            {"sign", sign == 0 ? "zero" : sign < 0 ? "negative" : "positive"},
        });
    };
    const auto keeps_sign = [&](std::size_t i) { return at_points[i].value_or(0) != 0; };
    for (std::size_t i = 0; i <= points.size(); ++i) {
        const bool has_upper = i < points.size();
        if (signs[i]) {
            const auto lower = i == 0 ? Expr() : points[i - 1].value;
            const auto upper = has_upper ? points[i].value : Expr();
            add_row(interval_str(lower, upper, i > 0 && keeps_sign(i - 1), has_upper && keeps_sign(i)), tests[i], *signs[i]);
        }
        if (has_upper && at_points[i] && !signs[i] && !signs[i + 1]) {
            add_row(interval_str(points[i].value, points[i].value, true, true), points[i].value, *at_points[i]);
        }
    }
    const auto by_sign = intervals_str(where(holds, [&](const Sign &sign) { return holds(sign) && *sign != 0; }));
    trace->add("sign_table", current, by_sign, true);
    trace->set_data(trace->size() - 1, boost::json::object{{"intervals", table}});
    trace->add("include_endpoints", by_sign, intervals_str(intervals));
    return intervals;
}

} // namespace

std::vector<RealInterval> inequality_solution(const Inequality &inequality, const Var &x, StepTrace *trace)
{
    const bool below = inequality.relation[0] == '<';
    const bool inclusive = inequality.relation.size() == 2;
    const auto visible = [&](const Expr &expr) { return without_hidden_zeros(SymEngine::expand(expr), x); };
    auto difference = SymEngine::sub(inequality.lhs, inequality.rhs);
    if (!SymEngine::eq(*visible(difference), *SymEngine::expand(difference))) {
        difference = visible(difference);
    }
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(difference, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    numerator = visible(numerator);
    denominator = visible(denominator);

    auto excluding = inequality.domain.denominators;
    excluding.push_back(denominator);
    std::transform(excluding.begin(), excluding.end(), excluding.begin(), visible);
    if (std::any_of(excluding.begin(), excluding.end(), [](const auto &each) { return SymEngine::eq(*each, *SymEngine::zero); })) {
        throw SymEngine::DivisionByZeroError("Division by zero");
    }
    const auto is_polynomial = [&](const auto &each) { return SymEngine::is_polynomial(*each, {x}); };
    const auto has_variable = [&](const auto &each) { return SymEngine::has_symbol(*each, *x); };
    const auto &radicands = inequality.domain.radicands;
    const auto &logarithms = inequality.domain.logarithms;
    if (!is_polynomial(numerator) || !std::all_of(excluding.begin(), excluding.end(), is_polynomial)
        || std::any_of(radicands.begin(), radicands.end(), has_variable)
        || std::any_of(logarithms.begin(), logarithms.end(), has_variable)) {
        return root_inequality_solution(inequality, x, trace);
    }

    auto zeros = real_roots(numerator, x);
    sort_values(zeros);
    std::vector<Expr> excluded;
    for (const auto &each : excluding) {
        const auto roots = real_roots(each, x);
        excluded.insert(excluded.end(), roots.begin(), roots.end());
    }
    excluded = distinct_roots(excluded);
    sort_values(excluded);
    const auto points = critical_points(zeros, excluded, inclusive);

    std::vector<Expr> tests;
    std::vector<int> signs;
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

namespace
{

[[noreturn]] void sign_not_found()
{
    throw SymEngine::NotImplementedError("the sign of the inequality is not found everywhere");
}

// A point of one turn where the sign may change. There is none where f has no value.
struct Turning
{
    Expr value;
    double approx;
    Sign sign;
    bool is_zero;
    bool is_excluded;
};

bool is_decimal(const Expr &value)
{
    return !SymEngine::atoms<SymEngine::RealDouble>(*value).empty();
}

// The points of the families from 0 to the period.
std::vector<Expr> in_one_turn(const std::vector<RootFamily> &families, const Expr &period)
{
    constexpr int max_points = 200;
    std::vector<Expr> values;
    for (const auto &family : families) {
        Expr times;
        Expr per;
        SymEngine::as_numer_denom(
            SymEngine::div(period, family.period), SymEngine::outArg(times), SymEngine::outArg(per)
        );
        long long count = 0;
        if (!small_integer(times, count) || count > max_points) {
            throw SymEngine::NotImplementedError("the inequality changes too many times in a period");
        }
        for (long long i = 0; i < count; ++i) {
            const auto shift = SymEngine::mul(whole_number(static_cast<double>(i)), family.period);
            values.push_back(reduced(SymEngine::add(family.value, shift), period));
        }
    }
    return values;
}

std::vector<Turning> without_repeated(std::vector<Turning> points, const Var &x)
{
    constexpr double close = 1e-9;
    std::sort(points.begin(), points.end(), [](const auto &a, const auto &b) { return a.approx < b.approx; });
    std::vector<Turning> distinct;
    for (const auto &point : points) {
        if (distinct.empty() || point.approx - distinct.back().approx > close) {
            distinct.push_back(point);
            continue;
        }
        auto &same = distinct.back();
        if (!is_decimal(same.value) && !is_decimal(point.value)
            && !is_zero_at(SymEngine::sub(x, same.value), x, point.value)) {
            throw SymEngine::NotImplementedError("two bounds of the inequality are too close");
        }
        same.value = is_decimal(same.value) ? point.value : same.value;
        same.is_zero = same.is_zero || point.is_zero;
        same.is_excluded = same.is_excluded || point.is_excluded;
    }
    return distinct;
}

Expr in_decimals(const Expr &value)
{
    return is_decimal(value) ? Expr(SymEngine::real_double(SymEngine::eval_double(*value))) : value;
}

// The signs of tan(x) in a turn of 2*pi are the ones of pi twice.
void keep_one_turn(std::vector<Turning> &points, std::vector<Sign> &gaps, std::vector<Expr> &tests, Expr &period)
{
    const auto size = points.size();
    for (auto times = size; times > 1; --times) {
        if (size % times != 0) {
            continue;
        }
        const auto kept = size / times;
        const auto shift = SymEngine::div(period, SymEngine::integer(static_cast<long>(times)));
        bool repeats = true;
        for (std::size_t i = 0; repeats && i + kept < size; ++i) {
            const auto difference = SymEngine::expand(
                SymEngine::sub(SymEngine::add(points[i].value, shift), points[i + kept].value)
            );
            repeats = gaps[i] == gaps[i + kept] && points[i].sign == points[i + kept].sign
                && std::abs(SymEngine::eval_double(*difference)) < 1e-9
                && (is_decimal(difference) || equivalent(difference, SymEngine::zero));
        }
        if (repeats) {
            points.resize(kept);
            gaps.resize(kept);
            tests.resize(kept);
            period = shift;
            return;
        }
    }
}

// Joins the gaps after each point and the points that hold, going once around.
PeriodicIntervals around_the_turn(
    const std::vector<Turning> &points,
    const Expr &period,
    const std::vector<bool> &gap_is_in,
    const std::vector<bool> &point_is_in
)
{
    PeriodicIntervals found{period, {}};
    const auto size = points.size();
    std::size_t start = 0;
    while (start < size && point_is_in[start] && gap_is_in[(start + size - 1) % size]) {
        ++start;
    }
    if (start == size) {
        if (size > 0 || gap_is_in.front()) {
            found.intervals.push_back({Expr(), Expr(), false, false});
        }
        return found;
    }
    const auto value_of = [&](std::size_t i) {
        const auto &value = points[i % size].value;
        return i < size ? value : in_decimals(SymEngine::expand(SymEngine::add(value, period)));
    };
    bool open = false;
    for (auto i = start; i < start + size; ++i) {
        const bool point = point_is_in[i % size];
        const bool gap = gap_is_in[i % size];
        if (open && !(point && gap)) {
            found.intervals.back().upper = value_of(i);
            found.intervals.back().upper_closed = point;
        }
        if (open ? gap && !point : gap || point) {
            found.intervals.push_back({value_of(i), value_of(i), point, point && !gap});
        }
        open = gap;
    }
    if (open) {
        found.intervals.back().upper = value_of(start + size);
        found.intervals.back().upper_closed = false;
    }

    const double turn = SymEngine::eval_double(*period);
    for (auto &each : found.intervals) {
        // (-pi/3, pi/3), and not (5*pi/3, 7*pi/3), for cos(x) > 1/2.
        if (SymEngine::eval_double(*each.upper) > turn * (1 + 1e-12)) {
            for (auto *bound : {&each.lower, &each.upper}) {
                *bound = in_decimals(SymEngine::expand(SymEngine::sub(*bound, period)));
            }
        }
    }
    auto &intervals = found.intervals;
    std::sort(intervals.begin(), intervals.end(), [](const auto &a, const auto &b) {
        return SymEngine::eval_double(*a.lower) < SymEngine::eval_double(*b.lower);
    });
    return found;
}

// The signs at the points of a turn and in the gap after each one.
struct TurnSigns
{
    Expr period;
    std::vector<Turning> points;
    std::vector<Sign> gaps;
    std::vector<Expr> tests;
};

// `turn` is a period to use in place of the one of f, or null.
TurnSigns signs_in_a_turn(const Expr &lhs, const Expr &rhs, TypedDomain domain, const Var &x, const Expr &turn)
{
    auto left = lhs;
    auto right = rhs;
    replace_reciprocals(left, right, domain.denominators, x, nullptr);
    const auto f = SymEngine::sub(left, right);
    check_digits(f);

    const auto parsed = domain_of(f);
    std::vector<Expr> parts{f};
    for (const auto list : {&TypedDomain::denominators, &TypedDomain::radicands, &TypedDomain::logarithms}) {
        auto &expressions = domain.*list;
        expressions.insert(expressions.end(), (parsed.*list).begin(), (parsed.*list).end());
        parts.insert(parts.end(), expressions.begin(), expressions.end());
    }
    for (const auto &each : parts) {
        if (!is_known_to_real_zeros(each, x)) {
            throw SymEngine::NotImplementedError("it has a function or a power that is not supported");
        }
    }
    TurnSigns found{turn.is_null() ? common_period(parts, x) : turn, {}, {}, {}};
    auto &period = found.period;
    auto &points = found.points;
    auto &gaps = found.gaps;
    auto &tests = found.tests;
    if (period.is_null()) {
        throw SymEngine::NotImplementedError(
            x->get_name() + " has to be inside sin, cos and tan, and repeat: math_sdk_solve_inequality solves the others"
        );
    }

    const auto equation = equation_str(lhs, rhs);
    const auto add_points = [&](const std::vector<RootFamily> &families, bool is_zero, bool is_excluded) {
        for (const auto &value : in_one_turn(families, period)) {
            points.push_back({value, SymEngine::eval_double(*value), std::nullopt, is_zero, is_excluded});
        }
    };
    if (SymEngine::has_symbol(*f, *x)) {
        add_points(trigonometric_families(equation, domain, x, nullptr), true, false);
    }
    for (const auto *list : {&domain.denominators, &domain.logarithms, &domain.radicands}) {
        for (const auto &each : SymEngine::set_basic(list->begin(), list->end())) {
            if (SymEngine::has_symbol(*each, *x)) {
                add_points(
                    trigonometric_families(equation_str(each, SymEngine::zero), {}, x, nullptr), false,
                    list != &domain.radicands
                );
            }
        }
    }
    points = without_repeated(points, x);

    const auto sign_of = [&](const Expr &value) -> Sign {
        if (!is_defined_at(domain, x, value)) {
            return std::nullopt;
        }
        const auto sign = sign_near(f, x, {value}, true);
        if (!sign) {
            sign_not_found();
        }
        return sign;
    };
    for (auto &point : points) {
        if (point.is_excluded) {
            continue;
        }
        if (point.is_zero) {
            point.sign = 0;
        } else if (is_decimal(point.value)) {
            sign_not_found();
        } else {
            point.sign = sign_of(point.value);
        }
    }
    for (std::size_t i = 0; i < std::max<std::size_t>(points.size(), 1); ++i) {
        const auto next = i + 1 < points.size()
            ? points[i + 1].value : points.empty() ? period : SymEngine::add(points.front().value, period);
        const auto from = points.empty() ? Expr(SymEngine::zero) : points[i].value;
        const auto middle = SymEngine::expand(SymEngine::div(SymEngine::add(from, next), SymEngine::integer(2)));
        tests.push_back(middle);
        gaps.push_back(sign_of(is_decimal(middle) ? typed_fraction(SymEngine::eval_double(*middle)) : middle));
        if (gaps.back() == 0) {
            sign_not_found();
        }
    }
    return found;
}

} // namespace

SignChart sign_chart(const Expr &f, const TypedDomain &domain, const Var &x, const Expr &turn)
{
    SignChart chart;
    if (turn.is_null()) {
        const auto found = signs_of(f, domain, x);
        for (std::size_t i = 0; i < found.points.size(); ++i) {
            chart.points.push_back({found.points[i].place, found.points[i].value, found.at_points[i]});
        }
        chart.gaps = found.gaps;
        chart.tests = found.tests;
        return chart;
    }
    const auto found = signs_in_a_turn(f, SymEngine::zero, domain, x, turn);
    for (const auto &point : found.points) {
        chart.points.push_back({{point.value, is_decimal(point.value)}, point.value, point.sign});
    }
    chart.period = found.period;
    chart.gaps = found.gaps;
    chart.tests = found.tests;
    return chart;
}

std::vector<RealInterval> intervals_where(
    const SignChart &chart,
    const std::vector<bool> &gap_is_in,
    const std::vector<bool> &point_is_in
)
{
    if (chart.period.is_null()) {
        std::vector<CriticalPoint> points;
        for (std::size_t i = 0; i < chart.points.size(); ++i) {
            points.push_back({chart.points[i].value, 0, point_is_in[i], chart.points[i].place});
        }
        return joined(points, gap_is_in, true);
    }
    std::vector<Turning> points;
    for (const auto &point : chart.points) {
        points.push_back({point.value, 0, point.sign, false, false});
    }
    return around_the_turn(points, chart.period, gap_is_in, point_is_in).intervals;
}

std::string intervals_str(const PeriodicIntervals &solution, const Var &x)
{
    if (solution.period.is_null() || solution.intervals.empty() || solution.intervals.front().lower.is_null()) {
        return intervals_str(solution.intervals);
    }
    const auto turns = str(SymEngine::mul(integer_symbol(x), solution.period));
    const auto bound = [&](const Expr &value) {
        return SymEngine::eq(*value, *SymEngine::zero) ? turns : str(value) + " + " + turns;
    };
    std::string out;
    for (const auto &each : solution.intervals) {
        out += out.empty() ? "" : " U ";
        out += SymEngine::eq(*each.lower, *each.upper)
            ? "{" + bound(each.lower) + "}"
            : std::string(each.lower_closed ? "[" : "(") + bound(each.lower) + ", " + bound(each.upper)
                + (each.upper_closed ? "]" : ")");
    }
    return out;
}

PeriodicIntervals trigonometric_inequality_solution(const Inequality &inequality, const Var &x, StepTrace *trace)
{
    const bool below = inequality.relation[0] == '<';
    const bool inclusive = inequality.relation.size() == 2;
    const auto relation = " " + inequality.relation + " ";
    const auto &lhs = inequality.lhs;
    const auto &rhs = inequality.rhs;
    auto [period, points, gaps, tests] = signs_in_a_turn(lhs, rhs, inequality.domain, x, Expr());
    keep_one_turn(points, gaps, tests, period);

    const auto holds = [&](const Sign &sign) {
        return sign && (*sign == 0 ? inclusive : below ? *sign < 0 : *sign > 0);
    };
    std::vector<bool> gap_holds;
    std::vector<bool> point_holds;
    std::vector<bool> is_not_zero;
    std::transform(gaps.begin(), gaps.end(), std::back_inserter(gap_holds), holds);
    for (const auto &point : points) {
        point_holds.push_back(holds(point.sign));
        is_not_zero.push_back(point_holds.back() && *point.sign != 0);
    }
    const auto solution = around_the_turn(points, period, gap_holds, point_holds);
    if (trace == nullptr) {
        return solution;
    }

    const auto f = SymEngine::sub(lhs, rhs);
    const auto equation = equation_str(lhs, rhs);
    const auto typed = str(lhs) + relation + str(rhs);
    if (SymEngine::has_symbol(*f, *x)) {
        trace->add("related_equation", typed, equation, true);
        trigonometric_families(equation, inequality.domain, x, trace);
    }
    boost::json::array table;
    for (std::size_t i = 0; i < gaps.size() && !points.empty(); ++i) {
        if (!gaps[i]) {
            continue;
        }
        const auto upper = i + 1 < points.size()
            ? points[i + 1].value : in_decimals(SymEngine::expand(SymEngine::add(points.front().value, period)));
        table.push_back(boost::json::object{
            {"interval", interval_str(points[i].value, upper, false, false)},
            {"test", str(in_decimals(tests[i]))},
            {"sign", *gaps[i] < 0 ? "negative" : "positive"},
        });
    }
    const auto by_sign = intervals_str(around_the_turn(points, period, gap_holds, is_not_zero), x);
    trace->add("sign_table", typed, by_sign, true);
    if (!table.empty()) {
        trace->set_data(trace->size() - 1, boost::json::object{{"intervals", table}});
    }
    trace->add("include_endpoints", by_sign, intervals_str(solution, x));
    return solution;
}

} // namespace mathsdk
