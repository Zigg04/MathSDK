#include "mathsdk/math_sdk.h"
#include "steps.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <tuple>

#include <symengine/add.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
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

[[noreturn]] void not_known(const char *reason)
{
    throw SymEngine::NotImplementedError(reason);
}

// A null value is a limit that does not exist.
Expr limit_of(const Expr &f, const Var &x, const Expr &target, int side)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_limit(
        str(f).c_str(), str(x).c_str(), str(target).c_str(), side, &result, &error
    );
    const std::string text = result == nullptr ? "" : result;
    std::free(result);
    std::free(error);
    if (status == MATHSDK_STATUS_DOMAIN_ERROR) {
        return Expr();
    }
    if (status != MATHSDK_STATUS_OK) {
        not_known("a limit of the function is not known");
    }
    return parse(text);
}

bool is_infinite(const Expr &value)
{
    return !value.is_null() && SymEngine::is_a<SymEngine::Infty>(*value);
}

bool is_finite(const Expr &value)
{
    return !value.is_null() && !is_infinite(value);
}

bool same_limit(const Expr &a, const Expr &b)
{
    if (a.is_null() || b.is_null()) {
        return false;
    }
    return is_infinite(a) || is_infinite(b) ? SymEngine::eq(*a, *b) : equivalent(a, b);
}

// Nothing when it is neither proven nor seen to be false.
std::optional<bool> is_same_function(const Expr &a, const Expr &b, const Var &x)
{
    const auto difference = SymEngine::sub(a, b);
    for (const auto &[numerator, denominator] : {std::pair{1, 3}, {7, 5}, {-11, 7}, {23, 9}, {-5, 2}, {17, 2}, {-41, 4}}) {
        if (sign_near(difference, x, {SymEngine::rational(numerator, denominator)}).value_or(0) != 0) {
            return false;
        }
    }
    return equivalent(a, b) ? std::optional<bool>(true) : std::nullopt;
}

// -x**(1/3) for (-x)**(1/3), which is a real root, and -atan(x) for atan(-x).
Expr with_signs_outside(Expr expr)
{
    SymEngine::map_basic_basic outside;
    for (const auto &each : SymEngine::atoms<SymEngine::ASin, SymEngine::ATan>(*expr)) {
        const auto inside = each->get_args().front();
        if (SymEngine::could_extract_minus(*inside)) {
            const auto positive = SymEngine::expand(SymEngine::neg(inside));
            outside[each] = SymEngine::neg(
                SymEngine::is_a<SymEngine::ASin>(*each) ? SymEngine::asin(positive) : SymEngine::atan(positive)
            );
        }
    }
    for (const auto &each : SymEngine::atoms<SymEngine::Pow>(*expr)) {
        const auto base = each->get_args().front();
        const auto exponent = each->get_args().back();
        if (!SymEngine::is_a<SymEngine::Rational>(*exponent) || !SymEngine::could_extract_minus(*base)) {
            continue;
        }
        const auto &parts = SymEngine::down_cast<const SymEngine::Rational &>(*exponent);
        if (parts.get_den()->as_integer_class() % 2 != 0) {
            const auto power = SymEngine::pow(SymEngine::expand(SymEngine::neg(base)), exponent);
            outside[each] = parts.get_num()->as_integer_class() % 2 != 0 ? SymEngine::neg(power) : power;
        }
    }
    return SymEngine::xreplace(expr, outside);
}

// 3/2 for log(exp(3/2)).
Expr with_plain_logarithms(const Expr &value)
{
    SymEngine::map_basic_basic plain;
    for (const auto &each : SymEngine::atoms<SymEngine::Log>(*value)) {
        const auto inside = each->get_args().front();
        if (SymEngine::is_a<SymEngine::Pow>(*inside) && SymEngine::eq(*inside->get_args().front(), *SymEngine::E)
            && rough_value(inside->get_args().back())) {
            plain[each] = inside->get_args().back();
        }
    }
    return SymEngine::xreplace(value, plain);
}

// P and Q for a quotient of polynomials, and nulls for the rest.
std::pair<Expr, Expr> as_quotient(const Expr &f, const Var &x)
{
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    numerator = without_hidden_zeros(SymEngine::expand(numerator), x);
    denominator = without_hidden_zeros(SymEngine::expand(denominator), x);
    if (!SymEngine::is_polynomial(*numerator, {x}) || !SymEngine::is_polynomial(*denominator, {x})) {
        return {};
    }
    return {numerator, denominator};
}

class Study
{
public:
    Study(const Expr &f, const TypedDomain &typed, const Var &x, bool in_decimals, StepTrace *trace)
        : f_(f), x_(x), in_decimals_(in_decimals), trace_(trace), domain_(typed)
    {
        for (const auto *not_zero : {&typed.poles, &typed.others}) {
            domain_.denominators.insert(domain_.denominators.end(), not_zero->begin(), not_zero->end());
        }
        const auto parsed = domain_of(f);
        for (const auto list : {&TypedDomain::denominators, &TypedDomain::radicands, &TypedDomain::logarithms}) {
            auto &all = domain_.*list;
            for (const auto &each : parsed.*list) {
                if (std::none_of(all.begin(), all.end(), [&](const auto &other) { return SymEngine::eq(*other, *each); })) {
                    all.push_back(each);
                }
            }
        }
        std::tie(numerator_, denominator_) = as_quotient(f, x);
    }

    std::string run()
    {
        find_domain();
        known("symmetry", [&] { find_symmetry(); });
        known("y_intercept", [&] { find_y_intercept(); });
        known("zeros", [&] { find_zeros(); });
        known("discontinuities", [&] { find_discontinuities(); });
        known("asymptotes", [&] { find_asymptotes(); });
        known("monotonicity", [&] { find_monotonicity(); });
        known("concavity", [&] { find_concavity(); });
        result_["unknown"] = unknown_;
        return boost::json::serialize(result_);
    }

private:
    // What is not proven is left out with its steps, and the rest is still right.
    template <class Find> void known(const char *name, Find &&find)
    {
        const auto result = result_;
        const auto steps = trace_ == nullptr ? 0 : trace_->size();
        try {
            find();
        } catch (const std::exception &) {
            result_ = result;
            if (trace_ != nullptr) {
                trace_->truncate(steps);
            }
            unknown_.push_back(boost::json::string(name));
        }
    }

    void step(const char *rule, const std::string &before, const std::string &after, boost::json::object data = {})
    {
        if (trace_ == nullptr) {
            return;
        }
        trace_->add(rule, before, after, true);
        if (!data.empty()) {
            trace_->set_data(trace_->size() - 1, std::move(data));
        }
    }

    std::string shown(const Expr &value) const
    {
        const bool is_exact = is_infinite(value) || (!period_.is_null() && SymEngine::is_a_Number(*SymEngine::div(value, SymEngine::pi)));
        return str(!in_decimals_ || is_exact ? value : decimal_of(value));
    }

    std::string shown(const Expr &slope, const Expr &offset) const
    {
        const auto in = [&](const Expr &value) { return in_decimals_ ? decimal_of(value) : value; };
        return ordered(SymEngine::add(SymEngine::mul(in(slope), x_), in(offset)), x_);
    }

    boost::json::array json(const std::vector<RealInterval> &intervals) const
    {
        boost::json::array out;
        for (const auto &each : intervals) {
            out.push_back(boost::json::object{
                {"lower", each.lower.is_null() ? "-oo" : shown(each.lower)},
                {"upper", each.upper.is_null() ? "oo" : shown(each.upper)},
                {"lower_closed", each.lower_closed},
                {"upper_closed", each.upper_closed},
            });
        }
        return out;
    }

    std::string text(std::vector<RealInterval> intervals) const
    {
        for (auto &each : intervals) {
            for (auto *bound : {&each.lower, &each.upper}) {
                *bound = bound->is_null() ? *bound : parse(shown(*bound));
            }
        }
        return intervals_str({period_, intervals}, x_);
    }

    bool repeats() const
    {
        return !period_.is_null();
    }

    std::size_t before(const SignChart &chart, std::size_t point) const
    {
        return repeats() ? (point + chart.points.size() - 1) % chart.points.size() : point;
    }

    std::size_t after(std::size_t point) const
    {
        return repeats() ? point : point + 1;
    }

    // `turn_` is the period that is read in the text, which may be several times
    // the one of f, as 2*pi for sin(x)**2.
    SignChart chart_of(const Expr &f) const
    {
        return chart_of(f, domain_);
    }

    SignChart chart_of(const Expr &f, const TypedDomain &domain) const
    {
        auto chart = sign_chart(f, domain, x_, turn_);
        if (!repeats()) {
            return chart;
        }
        const double period = SymEngine::eval_double(*period_);
        std::size_t kept = 0;
        while (kept < chart.points.size() && SymEngine::eval_double(*chart.points[kept].value) < period * (1 - 1e-12)) {
            ++kept;
        }
        const auto times = std::lround(SymEngine::eval_double(*turn_) / period);
        if (kept * static_cast<std::size_t>(times) != chart.points.size()) {
            not_known("the signs do not repeat with the function");
        }
        chart.points.resize(kept);
        chart.gaps.resize(std::max<std::size_t>(kept, 1));
        chart.tests.resize(chart.gaps.size());
        chart.period = period_;
        return chart;
    }

    bool is_defined(const RealPoint &place) const
    {
        return is_defined_at(domain_, x_, place.value, place.rounded);
    }

    // f is made of functions that are continuous where they have a value, so it
    // only breaks where it has none.
    void find_domain()
    {
        if (!is_known_to_real_zeros(f_, x_)) {
            not_known("the function has a part that is not supported");
        }
        check_digits(f_);
        auto plain = f_;
        Expr nothing = SymEngine::zero;
        replace_reciprocals(plain, nothing, domain_.denominators, x_, nullptr);
        std::vector<Expr> parts{plain};
        for (const auto *list : {&domain_.denominators, &domain_.radicands, &domain_.logarithms}) {
            parts.insert(parts.end(), list->begin(), list->end());
        }
        turn_ = common_period(parts, x_);
        period_ = turn_;
        real_ = chart_of(SymEngine::one);
        if (std::none_of(real_.gaps.begin(), real_.gaps.end(), [](const auto &gap) { return gap.has_value(); })) {
            throw SymEngine::DomainError("the function has no real values in any interval");
        }
        if (repeats()) {
            find_period();
        }
        std::vector<bool> gaps;
        std::vector<bool> points;
        for (const auto &gap : real_.gaps) {
            gaps.push_back(gap.has_value());
        }
        for (const auto &point : real_.points) {
            points.push_back(point.sign.has_value());
        }
        const auto intervals = intervals_where(real_, gaps, points);
        result_["domain"] = json(intervals);
        result_["period"] = repeats() ? boost::json::value(str(period_)) : boost::json::value();

        std::string conditions;
        for (const auto &[rule, condition] : domain_conditions(domain_, x_)) {
            conditions += (conditions.empty() ? "" : ", ") + condition;
        }
        if (!conditions.empty()) {
            step("function_domain", conditions, text(intervals));
        } else {
            step("function_domain", str(f_), text(intervals));
        }
        if (repeats()) {
            step("function_period", str(f_), str(period_));
        }
    }

    void find_period()
    {
        // sin(x)**2 + cos(x)**2 repeats with any period.
        const auto at_zero = real_.points.empty() ? substitute_real(f_, {{x_, SymEngine::zero}}) : f_;
        if (real_.points.empty() && is_same_function(f_, at_zero, x_) == true) {
            f_ = at_zero;
            turn_ = Expr();
            period_ = Expr();
            real_ = chart_of(SymEngine::one);
            return;
        }
        constexpr int max_parts = 24;
        const long primes[] = {2, 3, 5, 7, 11, 13};
        for (std::size_t i = 0, parts = 0; i < std::size(primes) && parts < max_parts; ++parts) {
            const auto times = primes[i];
            const auto part = SymEngine::div(period_, SymEngine::integer(times));
            const auto moved = substitute_real(f_, {{x_, SymEngine::add(x_, part)}});
            if (!maps_to_itself([&](double value) { return value + SymEngine::eval_double(*part); }, false)) {
                ++i;
                continue;
            }
            const auto repeats = is_same_function(f_, with_expanded_arguments(moved), x_);
            if (!repeats) {
                not_known("the period of the function is not known");
            }
            if (*repeats) {
                period_ = part;
            } else {
                ++i;
            }
        }
        real_ = chart_of(SymEngine::one);
    }

    // Whether the places where f starts, ends or has no value go to others alike.
    bool maps_to_itself(const std::function<double(double)> &moved, bool turns_around) const
    {
        struct Edge { double value; bool left; bool here; bool right; };
        std::vector<Edge> edges;
        for (std::size_t i = 0; i < real_.points.size(); ++i) {
            edges.push_back({
                SymEngine::eval_double(*real_.points[i].place.value),
                real_.gaps[before(real_, i)].has_value(),
                real_.points[i].sign.has_value(),
                real_.gaps[after(i)].has_value(),
            });
        }
        return std::all_of(edges.begin(), edges.end(), [&](const Edge &edge) {
            const auto image = moved(edge.value);
            return std::any_of(edges.begin(), edges.end(), [&](const Edge &other) {
                auto apart = image - other.value;
                if (repeats()) {
                    apart = std::remainder(apart, SymEngine::eval_double(*real_.period));
                }
                return std::abs(apart) <= 1e-12 * std::max(1.0, std::abs(image)) && edge.here == other.here
                    && edge.left == (turns_around ? other.right : other.left)
                    && edge.right == (turns_around ? other.left : other.right);
            });
        });
    }

    void find_symmetry()
    {
        const auto opposite = with_signs_outside(with_expanded_arguments(substitute_real(f_, {{x_, SymEngine::neg(x_)}})));
        const auto name = [&]() -> std::string {
            if (!maps_to_itself([](double value) { return -value; }, true)) {
                return "none";
            }
            const auto plain = with_signs_outside(f_);
            const auto even = is_same_function(opposite, plain, x_);
            if (even == true) {
                return "even";
            }
            const auto odd = is_same_function(opposite, SymEngine::neg(plain), x_);
            if (odd == true) {
                return "odd";
            }
            if (!even || !odd) {
                not_known("the symmetry of the function is not known");
            }
            return "none";
        }();
        result_["symmetry"] = name;
        step("function_symmetry", str(f_), str(opposite), {{"symmetry", name}});
    }

    Expr value_at(const RealPoint &place) const
    {
        const auto value = with_plain_logarithms(substitute_real(f_, {{x_, place.value}}));
        if (place.rounded) {
            return decimal_of(value);
        }
        const auto expanded = SymEngine::expand(value);
        const auto &shorter = str(expanded).size() < str(value).size() ? expanded : value;
        if (!is_finite_value(shorter)) {
            not_known("a value of the function is not known");
        }
        return shorter;
    }

    boost::json::object point_at(const SignChart::Point &point) const
    {
        return {{"x", shown(point.value)}, {"y", shown(value_at(point.place))}};
    }

    void find_y_intercept()
    {
        const RealPoint origin{SymEngine::zero};
        boost::json::value at_zero;
        if (is_defined(origin)) {
            at_zero = shown(value_at(origin));
            step("y_intercept", str(f_), std::string(at_zero.as_string()), {{"x", "0"}, {"y", at_zero}});
        }
        result_["y_intercept"] = at_zero;
    }

    void find_zeros()
    {
        boost::json::array zeros;
        if (SymEngine::has_symbol(*f_, *x_)) {
            const auto chart = chart_of(f_);
            if (std::any_of(chart.gaps.begin(), chart.gaps.end(), [](const auto &gap) { return gap == 0; })) {
                not_known("the function is 0 in an interval");
            }
            std::string all;
            for (const auto &point : chart.points) {
                if (point.sign == 0) {
                    zeros.push_back(boost::json::string(shown(point.value)));
                    all += (all.empty() ? "" : ", ") + x_->get_name() + " = " + shown(point.value);
                }
            }
            step("x_intercepts", str(f_) + " = 0", zeros.empty() ? "EmptySet" : all);
        } else if (is_zero_to_100_digits(f_)) {
            not_known("the function is 0 in an interval");
        }
        result_["zeros"] = zeros;
    }

    bool is_gap_real(std::size_t gap) const
    {
        return real_.gaps[gap].has_value();
    }

    // Where the denominator is 0 and the numerator is not, the sign next to the
    // point says the infinity.
    Expr limit_beside(const SignChart::Point &point, int side) const
    {
        if (numerator_.is_null()) {
            if (point.place.rounded) {
                not_known("a limit at a root without an exact form is not known");
            }
            return limit_of(f_, x_, point.value, side);
        }
        if (is_zero_at(denominator_, x_, point.place.value, point.place.rounded)
            && !is_zero_at(numerator_, x_, point.place.value, point.place.rounded)) {
            const auto chart = chart_of(f_);
            for (std::size_t i = 0; i < chart.points.size(); ++i) {
                if (is_zero_at(SymEngine::sub(x_, chart.points[i].place.value), x_, point.place.value, point.place.rounded)) {
                    const auto sign = chart.gaps[side < 0 ? before(chart, i) : after(i)];
                    return sign == -1 ? Expr(SymEngine::NegInf) : sign == 1 ? Expr(SymEngine::Inf) : limit_of(f_, x_, point.value, side);
                }
            }
        }
        if (point.place.rounded) {
            not_known("a limit at a root without an exact form is not known");
        }
        return limit_of(f_, x_, point.value, side);
    }

    void find_discontinuities()
    {
        boost::json::array found;
        for (std::size_t i = 0; i < real_.points.size(); ++i) {
            const auto &point = real_.points[i];
            if (point.sign || !is_gap_real(before(real_, i)) || !is_gap_real(after(i))) {
                continue;
            }
            const auto left = limit_beside(point, -1);
            const auto right = limit_beside(point, 1);
            if (left.is_null() || right.is_null()) {
                not_known("the function oscillates next to a point");
            }
            const bool is_removable = is_finite(left) && is_finite(right) && same_limit(left, right);
            const auto *kind = is_infinite(left) || is_infinite(right) ? "infinite" : is_removable ? "removable" : "jump";
            const boost::json::object one{
                {"x", shown(point.value)}, {"kind", kind}, {"left", shown(left)}, {"right", shown(right)}
            };
            found.push_back(one);
            const auto at = parse(shown(point.value));
            const auto sides = same_limit(left, right)
                ? limit_str(str(f_), x_, at) + " = " + shown(left)
                : limit_str(str(f_), x_, at, -1) + " = " + shown(left) + ", " + limit_str(str(f_), x_, at, 1) + " = " + shown(right);
            step("discontinuity", str(f_), sides, one);
        }
        result_["discontinuities"] = found;
    }

    void find_asymptotes()
    {
        boost::json::array vertical;
        for (std::size_t i = 0; i < real_.points.size(); ++i) {
            const auto &point = real_.points[i];
            if (point.sign) {
                continue;
            }
            for (const int side : {-1, 1}) {
                if (!is_gap_real(side < 0 ? before(real_, i) : after(i))) {
                    continue;
                }
                const auto limit = limit_beside(point, side);
                if (limit.is_null()) {
                    not_known("the function oscillates next to a point");
                }
                if (is_infinite(limit)) {
                    vertical.push_back(boost::json::string(shown(point.value)));
                    step(
                        "vertical_asymptote",
                        limit_str(str(f_), x_, parse(shown(point.value)), side) + " = " + shown(limit),
                        x_->get_name() + " = " + shown(point.value)
                    );
                    break;
                }
            }
        }
        boost::json::array others;
        for (const int side : {1, -1}) {
            if (repeats() || !is_gap_real(side < 0 ? 0 : real_.gaps.size() - 1)) {
                continue;
            }
            const auto infinity = side < 0 ? Expr(SymEngine::NegInf) : Expr(SymEngine::Inf);
            auto limit = limit_of(f_, x_, infinity, 0);
            Expr slope = SymEngine::zero;
            if (is_infinite(limit)) {
                slope = limit_of(SymEngine::div(f_, x_), x_, infinity, 0);
                if (!is_finite(slope) || equivalent(slope, SymEngine::zero)) {
                    continue;
                }
                limit = limit_of(SymEngine::sub(f_, SymEngine::mul(slope, x_)), x_, infinity, 0);
            }
            if (!is_finite(limit)) {
                continue;
            }
            const auto line = shown(slope, limit);
            others.push_back(boost::json::object{{"line", line}, {"toward", side < 0 ? "-oo" : "oo"}});
            if (SymEngine::eq(*slope, *SymEngine::zero)) {
                step("horizontal_asymptote", limit_str(str(f_), x_, infinity) + " = " + shown(limit), "y = " + line);
            } else {
                step(
                    "oblique_asymptote",
                    limit_str(str(SymEngine::div(f_, x_)), x_, infinity) + " = " + shown(slope),
                    "y = " + line,
                    {{"slope", shown(slope)}, {"offset", shown(limit)}}
                );
            }
        }
        result_["vertical_asymptotes"] = vertical;
        result_["asymptotes"] = others;
    }

    boost::json::object table_of(const SignChart &chart) const
    {
        boost::json::array table;
        const auto value = [&](const Expr &each) {
            return shown(SymEngine::atoms<SymEngine::RealDouble>(*each).empty() ? each : Expr(SymEngine::real_double(SymEngine::eval_double(*each))));
        };
        const auto size = chart.points.size();
        for (std::size_t i = 0; i < chart.gaps.size(); ++i) {
            if (!chart.gaps[i]) {
                continue;
            }
            std::string lower = "-oo";
            std::string upper = "oo";
            if (repeats() && size > 0) {
                lower = value(chart.points[i].value);
                upper = value(
                    i + 1 < size ? chart.points[i + 1].value
                                 : SymEngine::expand(SymEngine::add(chart.points.front().value, period_))
                );
            } else if (!repeats()) {
                lower = i == 0 ? lower : value(chart.points[i - 1].value);
                upper = i == size ? upper : value(chart.points[i].value);
            }
            table.push_back(boost::json::object{
                {"interval", "(" + lower + ", " + upper + ")"},
                {"test", value(chart.tests[i])},
                {"sign", *chart.gaps[i] == 0 ? "zero" : *chart.gaps[i] < 0 ? "negative" : "positive"},
            });
        }
        return {{"intervals", table}};
    }

    // The open intervals where the sign is the one asked for, as one across the
    // points that `joins` lets through.
    std::vector<RealInterval> where_sign(const SignChart &chart, int sign, const std::vector<bool> &joins) const
    {
        std::vector<bool> gaps;
        std::vector<bool> points;
        for (const auto &gap : chart.gaps) {
            gaps.push_back(gap == sign);
        }
        for (std::size_t i = 0; i < chart.points.size(); ++i) {
            points.push_back(joins[i] && gaps[before(chart, i)] && gaps[after(i)]);
        }
        return intervals_where(chart, gaps, points);
    }

    void find_slope()
    {
        if (!slope_.is_null()) {
            return;
        }
        slope_ = derivative_of(f_, x_);
        if (!numerator_.is_null()) {
            const auto product = [](const Expr &a, const Expr &b) { return SymEngine::mul(a, b); };
            slope_numerator_ = without_hidden_zeros(SymEngine::expand(SymEngine::sub(
                product(SymEngine::diff(numerator_, x_), denominator_),
                product(numerator_, SymEngine::diff(denominator_, x_))
            )), x_);
        }
    }

    Expr over_power_of_denominator(const Expr &numerator, int power) const
    {
        return SymEngine::div(numerator, SymEngine::pow(denominator_, SymEngine::integer(power)));
    }

    void find_monotonicity()
    {
        find_slope();
        const auto chart = chart_of(numerator_.is_null() ? slope_ : over_power_of_denominator(slope_numerator_, 2));
        step("first_derivative", derivative_str(f_, x_), str(slope_));
        std::vector<bool> defined;
        for (const auto &point : chart.points) {
            defined.push_back(is_defined(point.place));
        }
        const auto rises = where_sign(chart, 1, defined);
        const auto falls = where_sign(chart, -1, defined);
        const auto stays = where_sign(chart, 0, defined);
        result_["increasing"] = json(rises);
        result_["decreasing"] = json(falls);
        result_["constant"] = json(stays);
        auto data = table_of(chart);
        data["increasing"] = text(rises);
        data["decreasing"] = text(falls);
        data["constant"] = text(stays);
        step("monotonicity", str(slope_), text(rises), data);

        boost::json::array maxima;
        boost::json::array minima;
        for (std::size_t i = 0; i < chart.points.size(); ++i) {
            const auto left = chart.gaps[before(chart, i)];
            const auto right = chart.gaps[after(i)];
            if (!defined[i] || left.value_or(0) * right.value_or(0) != -1) {
                continue;
            }
            const auto point = point_at(chart.points[i]);
            const bool is_maximum = *left > 0;
            (is_maximum ? maxima : minima).push_back(point);
            step(is_maximum ? "local_maximum" : "local_minimum", str(f_), std::string(point.at("y").as_string()), point);
        }
        result_["maxima"] = maxima;
        result_["minima"] = minima;
    }

    // Whether the graph has a tangent at a point of f, vertical or not. By the mean
    // value theorem it is the one that the slopes of both sides tend to.
    bool has_tangent(const SignChart::Point &point, const TypedDomain &domain, bool may_be_vertical) const
    {
        if (is_defined_at(domain, x_, point.place.value, point.place.rounded)) {
            return true;
        }
        if (point.place.rounded) {
            not_known("the slope at a root without an exact form is not known");
        }
        const auto left = limit_of(slope_, x_, point.value, -1);
        const auto right = limit_of(slope_, x_, point.value, 1);
        if (left.is_null() || right.is_null()) {
            not_known("the slope oscillates next to a point");
        }
        return same_limit(left, right) && (may_be_vertical || is_finite(left));
    }

    void find_concavity()
    {
        find_slope();
        const auto second = derivative_of(slope_, x_);
        auto charted = second;
        if (!numerator_.is_null()) {
            charted = over_power_of_denominator(without_hidden_zeros(SymEngine::expand(SymEngine::sub(
                SymEngine::mul(SymEngine::diff(slope_numerator_, x_), denominator_),
                SymEngine::mul({SymEngine::integer(2), slope_numerator_, SymEngine::diff(denominator_, x_)})
            )), x_), 3);
        }
        // abs(x) has a corner at 0, where the second derivative may not change its sign.
        const auto domain = domain_of(slope_);
        auto of_slope = domain_;
        for (const auto list : {&TypedDomain::denominators, &TypedDomain::radicands, &TypedDomain::logarithms}) {
            (of_slope.*list).insert((of_slope.*list).end(), (domain.*list).begin(), (domain.*list).end());
        }
        const auto chart = chart_of(charted, of_slope);
        step("second_derivative", derivative_str(slope_, x_), str(second));
        std::vector<bool> is_smooth;
        boost::json::array inflections;
        std::vector<boost::json::object> steps;
        for (std::size_t i = 0; i < chart.points.size(); ++i) {
            const auto &point = chart.points[i];
            const auto turn = chart.gaps[before(chart, i)].value_or(0) * chart.gaps[after(i)].value_or(0);
            const bool has_value = turn != 0 && is_defined(point.place);
            is_smooth.push_back(turn > 0 && has_value && has_tangent(point, domain, false));
            if (turn < 0 && has_value && has_tangent(point, domain, true)) {
                steps.push_back(point_at(point));
                inflections.push_back(steps.back());
            }
        }
        const auto up = where_sign(chart, 1, is_smooth);
        const auto down = where_sign(chart, -1, is_smooth);
        result_["concave_up"] = json(up);
        result_["concave_down"] = json(down);
        result_["inflections"] = inflections;
        auto data = table_of(chart);
        data["concave_up"] = text(up);
        data["concave_down"] = text(down);
        step("concavity", str(second), text(up), data);
        for (const auto &point : steps) {
            step("inflection_point", str(f_), std::string(point.at("y").as_string()), point);
        }
    }

    Expr f_;
    Var x_;
    bool in_decimals_;
    StepTrace *trace_;
    TypedDomain domain_;
    Expr numerator_;
    Expr denominator_;
    Expr slope_;
    Expr slope_numerator_;
    Expr turn_;
    Expr period_;
    SignChart real_;
    boost::json::object result_;
    boost::json::array unknown_;
};

} // namespace

std::string function_study(const Expr &f, const TypedDomain &domain, const Var &x, bool in_decimals, StepTrace *trace)
{
    return Study(f, domain, x, in_decimals, trace).run();
}

} // namespace mathsdk
