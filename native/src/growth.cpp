#include "interval.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <map>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

struct Unsettled : std::runtime_error
{
    Unsettled() : std::runtime_error("the size of the expression is not known") {}
};

// Such as sqrt(3 - y) from y = 4 on.
struct NotReal : std::runtime_error
{
    NotReal() : std::runtime_error("the expression is not real") {}
};

struct Largest
{
    bool operator()(const Expr &a, const Expr &b) const
    {
        return SymEngine::eval_double(*a) > SymEngine::eval_double(*b);
    }
};

// exp(sum of c*y**k) * y**power * log(y)**logs, with each c by its k > 0.
struct Scale
{
    std::map<Expr, Expr, Largest> exponent;
    Expr power = SymEngine::zero;
    Expr logs = SymEngine::zero;
};

// A value within `factor` times the scale. It is `exact` times the scale when
// that is known, and then two of them can cancel out.
struct Term
{
    Interval factor;
    Expr exact;
    Scale scale;
};

// By decreasing scale, and empty for 0.
using Growth = std::vector<Term>;

int sign_of_constant(const Expr &constant)
{
    const auto value = interval_of(constant);
    return value.lower > 0 ? 1 : value.upper < 0 ? -1 : 0;
}

Term exact_term(const Expr &constant, const Scale &scale = {})
{
    return {interval_of(constant), constant, scale};
}

// a * b**times
Scale combined(const Scale &a, const Scale &b, const Expr &times)
{
    const auto with = [&](const Expr &x, const Expr &y) {
        return SymEngine::expand(SymEngine::add(x, SymEngine::mul(y, times)));
    };
    Scale out{a.exponent, with(a.power, b.power), with(a.logs, b.logs)};
    for (const auto &[k, c] : b.exponent) {
        const auto found = out.exponent.find(k);
        const auto sum = with(found == out.exponent.end() ? Expr(SymEngine::zero) : found->second, c);
        out.exponent[k] = sum;
        if (sign_of_constant(sum) == 0) {
            out.exponent.erase(k);
        }
    }
    return out;
}

// Which one is larger once y is large enough.
int compare(const Scale &a, const Scale &b)
{
    const auto ratio = combined(a, b, SymEngine::minus_one);
    if (!ratio.exponent.empty()) {
        return sign_of_constant(ratio.exponent.begin()->second);
    }
    const auto by_power = sign_of_constant(ratio.power);
    return by_power != 0 ? by_power : sign_of_constant(ratio.logs);
}

// The size of the scale at y.
Interval size_at(const Scale &scale, const Interval &y)
{
    auto exponent = point(0);
    for (const auto &[k, c] : scale.exponent) {
        exponent = exponent + interval_of(c) * real_power(y, SymEngine::eval_double(*k));
    }
    exponent = exponent + interval_of(scale.power) * natural_logarithm(y)
        + interval_of(scale.logs) * natural_logarithm(natural_logarithm(y));
    return exponential(exponent);
}

class GrowthFrom
{
public:
    GrowthFrom(const Var &y, double from)
        : y_(y)
        , from_(from)
    {
    }

    // Every value that the terms from `first` on can add up to, over a scale
    // that is not smaller than theirs.
    Interval bounds(const Growth &growth, std::size_t first, const Scale &scale) const
    {
        auto sum = point(0);
        for (auto i = first; i < growth.size(); ++i) {
            const auto ratio = combined(growth[i].scale, scale, SymEngine::minus_one);
            const bool same = ratio.exponent.empty() && sign_of_constant(ratio.power) == 0 && sign_of_constant(ratio.logs) == 0;
            sum = sum + growth[i].factor * (same ? point(1) : Interval{0, largest(ratio)});
        }
        return sum;
    }

    // What the integral of the scale from `from` on is at most, or nothing when
    // it does not decrease as fast as exp(-y).
    std::optional<double> tail(const Scale &scale) const
    {
        const Interval y{from_, std::numeric_limits<double>::infinity()};
        if (scale.exponent.empty()) {
            return std::nullopt;
        }
        const double top = SymEngine::eval_double(*scale.exponent.begin()->first);
        const auto slope = slope_of(scale, y, top);
        if (top < 1 || !(slope.upper < 0)) {
            return std::nullopt;
        }
        return (size_at(scale, point(from_)) * whole_power(-point(slope.upper) * real_power(point(from_), top - 1), -1)).upper;
    }

    Growth of(const Expr &expr) const
    {
        if (!SymEngine::has_symbol(*expr, *y_)) {
            return sum({exact_term(expr)});
        }
        if (SymEngine::eq(*expr, *y_)) {
            return {exact_term(SymEngine::one, {{}, SymEngine::one, SymEngine::zero})};
        }
        const auto args = expr->get_args();
        const bool is_sum = SymEngine::is_a<SymEngine::Add>(*expr);
        if (is_sum || SymEngine::is_a<SymEngine::Mul>(*expr)) {
            // One part that is not real is enough, whatever the size of the rest.
            std::vector<Growth> parts;
            for (const auto &arg : args) {
                try {
                    parts.push_back(of(arg));
                } catch (const Unsettled &) {
                }
            }
            if (parts.size() < args.size()) {
                throw Unsettled();
            }
            Growth out = is_sum ? Growth{} : Growth{exact_term(SymEngine::one)};
            for (const auto &part : parts) {
                if (is_sum) {
                    out.insert(out.end(), part.begin(), part.end());
                } else {
                    out = product(out, part);
                }
            }
            return is_sum ? sum(out) : out;
        }
        if (SymEngine::is_a<SymEngine::Pow>(*expr)) {
            if (!SymEngine::has_symbol(*args.back(), *y_)) {
                return power(of(args.front()), args.back());
            }
            return exponential_of_growth(product(of(args.back()), of(SymEngine::log(args.front()))));
        }
        if (SymEngine::is_a<SymEngine::Log>(*expr)) {
            return logarithm_of_growth(of(args.front()));
        }
        if (SymEngine::is_a<SymEngine::Abs>(*expr)) {
            return absolute(of(args.front()));
        }
        return function(*expr, of(args.front()));
    }

private:
    static Interval slope_of(const Scale &scale, const Interval &y, double top)
    {
        auto slope = (interval_of(scale.power) + interval_of(scale.logs) * whole_power(natural_logarithm(y), -1))
            * real_power(y, -top);
        for (const auto &[k, c] : scale.exponent) {
            slope = slope + interval_of(c) * interval_of(k) * real_power(y, SymEngine::eval_double(*k) - top);
        }
        return slope;
    }

    // The largest size from `from` on of a scale that only decreases. The slope
    // is that of its logarithm, times y and over the largest power in it.
    double largest(const Scale &ratio) const
    {
        const Interval y{from_, std::numeric_limits<double>::infinity()};
        const double top = ratio.exponent.empty() ? 0 : SymEngine::eval_double(*ratio.exponent.begin()->first);
        if (slope_of(ratio, y, top).upper > 0) {
            throw Unsettled();
        }
        return size_at(ratio, point(from_)).upper;
    }

    Growth sum(Growth terms) const
    {
        constexpr std::size_t kept = 8;
        Growth out;
        for (auto &term : terms) {
            std::size_t at = 0;
            int order = -1;
            while (at < out.size() && (order = compare(out[at].scale, term.scale)) > 0) {
                ++at;
            }
            if (at == out.size() || order < 0) {
                out.insert(out.begin() + static_cast<std::ptrdiff_t>(at), std::move(term));
                continue;
            }
            auto &same = out[at];
            if (same.exact.is_null() || term.exact.is_null()) {
                same = {same.factor + term.factor, {}, same.scale};
            } else {
                same = exact_term(SymEngine::expand(SymEngine::add(same.exact, term.exact)), same.scale);
            }
        }
        out.erase(
            std::remove_if(out.begin(), out.end(), [](const Term &term) {
                return term.factor.lower == 0 && term.factor.upper == 0;
            }),
            out.end()
        );
        if (out.size() > kept) {
            const Term rest{bounds(out, kept - 1, out[kept - 1].scale), {}, out[kept - 1].scale};
            out.resize(kept - 1);
            out.push_back(rest);
        }
        return out;
    }

    Growth product(const Growth &a, const Growth &b) const
    {
        Growth terms;
        for (const auto &left : a) {
            for (const auto &right : b) {
                const auto scale = combined(left.scale, right.scale, SymEngine::one);
                if (left.exact.is_null() || right.exact.is_null()) {
                    terms.push_back({left.factor * right.factor, {}, scale});
                } else {
                    terms.push_back(exact_term(SymEngine::expand(SymEngine::mul(left.exact, right.exact)), scale));
                }
            }
        }
        return sum(terms);
    }

    // value + slope*small + second*small**2, where `second` is half of what the
    // second derivative can be between the point and small.
    Growth taylor(const Expr &value, const Expr &slope, const Interval &second, const Growth &small) const
    {
        auto terms = product({exact_term(slope)}, small);
        const auto squares = product({{second, {}, {}}}, product(small, small));
        terms.insert(terms.end(), squares.begin(), squares.end());
        terms.push_back(exact_term(value));
        return sum(terms);
    }

    // The terms after the first one, over it.
    Growth over_first(const Growth &growth) const
    {
        const auto &first = growth.front();
        const auto scale = combined({}, first.scale, SymEngine::minus_one);
        const Term inverse = first.exact.is_null()
            ? Term{whole_power(first.factor, -1), {}, scale}
            : exact_term(SymEngine::div(SymEngine::one, first.exact), scale);
        return product({growth.begin() + 1, growth.end()}, {inverse});
    }

    // What the terms add up to, for ones that tend to 0.
    Interval size_of_small(const Growth &small) const
    {
        const auto size = bounds(small, 0, {});
        if (!(size.lower > -0.9 && size.upper < 1e3)) {
            throw Unsettled();
        }
        return up_to(size);
    }

    Growth power(const Growth &base, const Expr &exponent) const
    {
        const bool is_whole = SymEngine::is_a<SymEngine::Integer>(*exponent);
        const bool is_fraction = SymEngine::is_a<SymEngine::Rational>(*exponent);
        const double value = SymEngine::eval_double(*exponent);
        if (base.empty()) {
            if (value < 0) {
                throw Unsettled();
            }
            return {};
        }
        const bool even_root = !is_whole
            && (!is_fraction || SymEngine::down_cast<const SymEngine::Rational &>(*exponent).get_den()->as_integer_class() % 2 == 0);
        const bool odd_result = is_whole
            ? SymEngine::down_cast<const SymEngine::Integer &>(*exponent).as_integer_class() % 2 != 0
            : is_fraction && SymEngine::down_cast<const SymEngine::Rational &>(*exponent).get_num()->as_integer_class() % 2 != 0;
        const auto &first = base.front();
        const auto scale = combined({}, first.scale, exponent);
        if (first.factor.has_zero()) {
            const auto size = bounds(base, 0, first.scale);
            if (even_root && size.upper < 0) {
                throw NotReal();
            }
            if (value < 0 || std::abs(value) > 1e3) {
                throw Unsettled();
            }
            if (is_whole) {
                return {{whole_power(size, static_cast<long>(value)), {}, scale}};
            }
            const double upper = real_power({0, std::max(0.0, size.upper)}, value).upper;
            const double below = real_power({0, std::max(0.0, -size.lower)}, value).upper;
            return {{even_root ? Interval{0, upper} : odd_result ? Interval{-below, upper} : Interval{0, std::max(upper, below)}, {}, scale}};
        }
        if (is_whole && value > 0 && value <= 6) {
            auto out = base;
            for (int i = 1; i < value; ++i) {
                out = product(out, base);
            }
            return out;
        }
        const bool is_negative = first.factor.upper < 0;
        if (is_negative && even_root) {
            if (bounds(base, 0, first.scale).upper < 0) {
                throw NotReal();
            }
            throw Unsettled();
        }
        const bool changes = is_negative && odd_result;
        Term front{{}, {}, scale};
        if (first.exact.is_null()) {
            const auto size = real_power(is_negative ? -first.factor : first.factor, value);
            front.factor = changes ? -size : size;
        } else {
            const auto size = SymEngine::pow(is_negative ? SymEngine::neg(first.exact) : first.exact, exponent);
            front = exact_term(changes ? SymEngine::neg(size) : size, scale);
        }
        const auto small = over_first(base);
        const auto near = point(1) + size_of_small(small);
        const auto second = point(value * (value - 1) / 2) * real_power(near, value - 2) * Interval{1 - 1e-12, 1 + 1e-12};
        return product({front}, taylor(SymEngine::one, exponent, second, small));
    }

    Growth exponential_of_growth(const Growth &growth) const
    {
        Scale scale;
        Growth front{exact_term(SymEngine::one)};
        Growth small;
        for (const auto &term : growth) {
            const auto order = compare(term.scale, {});
            if (order < 0) {
                small.push_back(term);
            } else if (order == 0) {
                front = {term.exact.is_null() ? Term{exponential(term.factor), {}, {}}
                                              : exact_term(exponential_of(term.exact))};
            } else if (term.exact.is_null() || !term.scale.exponent.empty()) {
                throw Unsettled();
            } else if (sign_of_constant(term.scale.logs) == 0) {
                scale.exponent[term.scale.power] = term.exact;
            } else if (sign_of_constant(term.scale.power) == 0 && SymEngine::eq(*term.scale.logs, *SymEngine::one)) {
                scale.power = term.exact;
            } else {
                throw Unsettled();
            }
        }
        const auto second = exponential(size_of_small(small)) * point(0.5);
        const auto rest = taylor(SymEngine::one, SymEngine::one, second, small);
        return product(product(front, {exact_term(SymEngine::one, scale)}), rest);
    }

    Growth logarithm_of_growth(const Growth &growth) const
    {
        if (growth.empty()) {
            throw NotReal();
        }
        const auto &first = growth.front();
        if (first.factor.upper < 0 && bounds(growth, 0, first.scale).upper < 0) {
            throw NotReal();
        }
        if (first.factor.lower <= 0 || sign_of_constant(first.scale.logs) != 0) {
            throw Unsettled();
        }
        Growth terms;
        for (const auto &[k, c] : first.scale.exponent) {
            terms.push_back(exact_term(c, {{}, k, SymEngine::zero}));
        }
        terms.push_back(exact_term(first.scale.power, {{}, SymEngine::zero, SymEngine::one}));
        terms.push_back(
            first.exact.is_null() ? Term{natural_logarithm(first.factor), {}, {}}
                                  : exact_term(SymEngine::log(first.exact))
        );
        const auto small = over_first(growth);
        const auto second = point(-0.5) * whole_power(point(1) + size_of_small(small), -2);
        const auto rest = taylor(SymEngine::zero, SymEngine::one, second, small);
        terms.insert(terms.end(), rest.begin(), rest.end());
        return sum(terms);
    }

    Growth absolute(const Growth &growth) const
    {
        if (growth.empty()) {
            return growth;
        }
        // 4 - y is negative only from y = 4 on, though -y always is.
        const auto size = bounds(growth, 0, growth.front().scale);
        if (size.lower > 0) {
            return growth;
        }
        if (size.upper < 0) {
            return product({exact_term(SymEngine::minus_one)}, growth);
        }
        return {{{0, std::max(-size.lower, size.upper)}, {}, growth.front().scale}};
    }

    Growth function(const SymEngine::Basic &function, const Growth &argument) const
    {
        const bool is_sine = SymEngine::is_a<SymEngine::Sin>(function);
        const bool is_wave = is_sine || SymEngine::is_a<SymEngine::Cos>(function);
        if (!is_wave && !SymEngine::is_a<SymEngine::ATan>(function) && !SymEngine::is_a<SymEngine::ASin>(function)
            && !SymEngine::is_a<SymEngine::ACos>(function)) {
            throw Unsettled();
        }
        const auto order = argument.empty() ? -1 : compare(argument.front().scale, {});
        if (order > 0 && is_wave) {
            return {{{-1, 1}, {}, {}}};
        }
        if (order > 0) {
            const auto &first = argument.front();
            const auto size = bounds(argument, 0, first.scale);
            if (size.has_zero()) {
                throw Unsettled();
            }
            const double least = std::min(std::abs(size.lower), std::abs(size.upper)) * (1 - 1e-12)
                / largest(combined({}, first.scale, SymEngine::minus_one));
            if (SymEngine::is_a<SymEngine::ATan>(function)) {
                const auto far = arctangent({least, std::numeric_limits<double>::infinity()});
                return {{size.lower > 0 ? far : -far, {}, {}}};
            }
            if (least > 1) {
                throw NotReal();
            }
            throw Unsettled();
        }
        const bool has_constant = order == 0;
        const Growth small(argument.begin() + (has_constant ? 1 : 0), argument.end());
        const auto size = size_of_small(small);
        const auto near = has_constant ? argument.front().factor + size : size;
        if (!has_constant || !argument.front().exact.is_null()) {
            const Expr center = has_constant ? argument.front().exact : Expr(SymEngine::zero);
            const auto two = SymEngine::integer(2);
            const auto near_squared = whole_power(near, 2);
            if (is_wave) {
                const auto value = is_sine ? SymEngine::sin(center) : SymEngine::cos(center);
                const auto slope = is_sine ? SymEngine::cos(center) : SymEngine::neg(SymEngine::sin(center));
                return taylor(value, slope, point(-0.5) * (is_sine ? sine(near) : cosine(near)), small);
            }
            if (SymEngine::is_a<SymEngine::ATan>(function)) {
                const auto slope = SymEngine::div(SymEngine::one, SymEngine::add(SymEngine::one, SymEngine::pow(center, two)));
                const auto second = -near * whole_power(point(1) + near_squared, -2);
                return taylor(SymEngine::atan(center), slope, second, small);
            }
            const auto room = point(1) + -near_squared;
            if (room.lower > 0) {
                const bool is_arcsine = SymEngine::is_a<SymEngine::ASin>(function);
                const auto slope = SymEngine::pow(
                    SymEngine::sub(SymEngine::one, SymEngine::pow(center, two)), SymEngine::rational(-1, 2)
                );
                const auto second = point(0.5) * near * real_power(room, -1.5);
                return is_arcsine ? taylor(SymEngine::asin(center), slope, second, small)
                                  : taylor(SymEngine::acos(center), SymEngine::neg(slope), -second, small);
            }
        }
        if (is_wave) {
            return {{is_sine ? sine(near) : cosine(near), {}, {}}};
        }
        if (SymEngine::is_a<SymEngine::ATan>(function)) {
            return {{arctangent(near), {}, {}}};
        }
        if (near.lower > 1 || near.upper < -1) {
            throw NotReal();
        }
        if (SymEngine::is_a<SymEngine::ASin>(function)) {
            return {{arcsine(near), {}, {}}};
        }
        return {{arccosine(near), {}, {}}};
    }

    const Var &y_;
    double from_;
};

} // namespace

std::optional<double> tail_bound(const Expr &f, const Var &y, double from)
{
    try {
        const GrowthFrom growth(y, from);
        const auto terms = growth.of(f);
        if (terms.empty()) {
            return 0;
        }
        const auto &scale = terms.front().scale;
        const auto size = growth.bounds(terms, 0, scale);
        const auto tail = growth.tail(scale);
        return tail ? std::optional(*tail * std::max(std::abs(size.lower), std::abs(size.upper)) * (1 + 1e-12)) : std::nullopt;
    } catch (const std::exception &) {
        return std::nullopt;
    }
}

bool has_no_zero_beyond(const Expr &f, const Var &y, double from)
{
    try {
        const GrowthFrom growth(y, from);
        const auto terms = growth.of(f);
        return !terms.empty() && !growth.bounds(terms, 0, terms.front().scale).has_zero();
    } catch (const NotReal &) {
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

} // namespace mathsdk
