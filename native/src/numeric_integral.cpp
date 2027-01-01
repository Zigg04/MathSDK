#include "interval.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

using SymEngine::is_a;

// A narrower panel may not have the problem, or it is at one of its ends.
struct Unbounded : std::runtime_error
{
    Unbounded() : std::runtime_error("the integrand has no bounds on the panel") {}
};

struct NotCovered : std::runtime_error
{
    NotCovered() : std::runtime_error("the integrand is not covered") {}
};

// A larger tolerance may need fewer, for fewer digits.
struct TooManyPanels : std::runtime_error
{
    TooManyPanels() : std::runtime_error("the integral needs too many panels") {}
};

Interval over(const Interval &a, const Interval &b)
{
    if (b.has_zero()) {
        throw Unbounded();
    }
    if (a.lower == a.upper && b.lower == b.upper) {
        const double ratio = a.lower / b.lower;
        if (std::isfinite(ratio) && std::fma(ratio, b.lower, -a.lower) == 0 && (ratio != 0 || a.lower == 0)) {
            return point(ratio);
        }
    }
    return a * whole_power(b, -1);
}

bool is_zero(const Interval &value)
{
    return value.lower == 0 && value.upper == 0;
}

// f(center + t) = sum of terms[k]*t**k + rest*t**terms.size() for every t in
// `range`. A term that is exactly 0 is known to be.
struct Model
{
    std::vector<Interval> terms;
    Interval rest;
};

class Panel
{
public:
    Panel(const Var &x, const Expr &center, const Interval &range, std::size_t order)
        : x_(x)
        , center_(center)
        , range_(range)
        , order_(order)
    {
    }

    // Of an expression without x, with the bounds of its symbols.
    Interval value(const Expr &expr, const std::map<std::string, Interval> &symbols)
    {
        for (const auto &[name, size] : symbols) {
            known_.emplace(SymEngine::symbol(name), constant(size));
        }
        return of(expr).terms.front();
    }

    Interval integral(const Expr &f)
    {
        const auto model = of(f);
        auto sum = point(0);
        const auto power = [&](std::size_t k) {
            const auto whole = static_cast<long>(k + 1);
            return over(
                whole_power(point(range_.upper), whole) + -whole_power(point(range_.lower), whole),
                point(static_cast<double>(k + 1))
            );
        };
        for (std::size_t k = 0; k < model.terms.size(); ++k) {
            sum = sum + model.terms[k] * power(k);
        }
        const auto order = static_cast<long>(model.terms.size());
        const auto size = whole_power(range_, order);
        return sum + model.rest * size * point(range_.upper) + -(model.rest * size * point(range_.lower));
    }

private:
    Interval range_power(std::size_t k) const
    {
        return k == 0 ? point(1) : whole_power(range_, static_cast<long>(k));
    }

    Interval bounds(const Model &a) const
    {
        auto sum = a.rest * range_power(a.terms.size());
        for (std::size_t k = 0; k < a.terms.size(); ++k) {
            sum = sum + a.terms[k] * range_power(k);
        }
        return sum;
    }

    Model constant(const Interval &value) const
    {
        Model out{std::vector<Interval>(order_, point(0)), point(0)};
        out.terms.front() = value;
        return out;
    }

    Model shortened(const Model &a, std::size_t order) const
    {
        Model out{{a.terms.begin(), a.terms.begin() + static_cast<std::ptrdiff_t>(order)}, point(0)};
        out.rest = a.rest * range_power(a.terms.size() - order);
        for (auto k = order; k < a.terms.size(); ++k) {
            out.rest = out.rest + a.terms[k] * range_power(k - order);
        }
        return out;
    }

    Model sum(const Model &left, const Model &right) const
    {
        const auto order = std::min(left.terms.size(), right.terms.size());
        auto out = shortened(left, order);
        const auto other = shortened(right, order);
        for (std::size_t k = 0; k < order; ++k) {
            out.terms[k] = is_zero(other.terms[k]) ? out.terms[k]
                : is_zero(out.terms[k]) ? other.terms[k] : out.terms[k] + other.terms[k];
        }
        out.rest = out.rest + other.rest;
        return out;
    }

    Model product(const Model &left, const Model &right) const
    {
        const auto order = std::min(left.terms.size(), right.terms.size());
        const auto a = shortened(left, order);
        const auto b = shortened(right, order);
        std::vector<Interval> all(2 * order, point(0));
        for (std::size_t i = 0; i < order; ++i) {
            for (std::size_t j = 0; j < order && !is_zero(a.terms[i]); ++j) {
                if (!is_zero(b.terms[j])) {
                    all[i + j] = all[i + j] + a.terms[i] * b.terms[j];
                }
            }
        }
        Model out{{all.begin(), all.begin() + static_cast<std::ptrdiff_t>(order)}, a.rest * bounds(b)};
        auto first = a;
        first.rest = point(0);
        out.rest = out.rest + b.rest * bounds(first);
        for (auto k = order; k < all.size(); ++k) {
            out.rest = out.rest + all[k] * range_power(k - order);
        }
        return out;
    }

    Model scaled(const Model &a, const Interval &by) const
    {
        auto out = a;
        for (auto &term : out.terms) {
            term = is_zero(term) ? term : term * by;
        }
        out.rest = out.rest * by;
        return out;
    }

    // g(u) from what the k-th derivative of g over k! is, at a point or on an
    // interval.
    template <class Taylor>
    Model composed(const Model &u, const Taylor &taylor) const
    {
        auto small = u;
        const auto center = u.terms.front();
        small.terms.front() = point(0);
        const auto order = u.terms.size();
        const auto whole = intersection(bounds(u), {-std::numeric_limits<double>::max(), std::numeric_limits<double>::max()});
        Model out{std::vector<Interval>(order, point(0)), point(0)};
        out.terms.front() = taylor(center, 0);
        auto power = small;
        for (std::size_t k = 1; k < order; ++k) {
            out = sum(out, scaled(power, taylor(center, k)));
            power = product(power, small);
        }
        // small**order is all in the rest.
        out.rest = out.rest + taylor(whole, order) * power.rest;
        for (const auto &term : power.terms) {
            if (!is_zero(term)) {
                throw NotCovered();
            }
        }
        return out;
    }

    static Interval factorial(std::size_t k)
    {
        auto out = point(1);
        for (std::size_t i = 2; i <= k; ++i) {
            out = out * point(static_cast<double>(i));
        }
        return out;
    }

    Model exponential_of(const Model &u) const
    {
        return composed(u, [](const Interval &at, std::size_t k) { return over(exponential(at), factorial(k)); });
    }

    Model wave(const Model &u, bool is_sine) const
    {
        return composed(u, [&](const Interval &at, std::size_t k) {
            const auto turn = (k + (is_sine ? 0 : 1)) % 4;
            const auto value = turn % 2 == 0 ? sine(at) : cosine(at);
            return over(turn >= 2 ? -value : value, factorial(k));
        });
    }

    // The derivative is cos(y)**k*sin(k*(y + pi/2))*(k - 1)! for y = atan(at).
    Model arctangent_of(const Model &u) const
    {
        const auto quarter = interval_of(SymEngine::div(SymEngine::pi, SymEngine::integer(2)));
        return composed(u, [&](const Interval &at, std::size_t k) {
            if (k == 0) {
                return arctangent(at);
            }
            const auto times = point(static_cast<double>(k));
            const auto size = real_power(point(1) + whole_power(at, 2), -0.5 * static_cast<double>(k));
            return over(size * sine(times * (arctangent(at) + quarter)), times);
        });
    }

    Model logarithm_of(const Model &u) const
    {
        if (!(bounds(u).lower > 0 && u.terms.front().lower > 0)) {
            throw Unbounded();
        }
        return composed(u, [](const Interval &at, std::size_t k) {
            if (k == 0) {
                return natural_logarithm(at);
            }
            const auto times = static_cast<double>(k);
            return over(whole_power(at, -static_cast<long>(k)), point(k % 2 == 0 ? -times : times));
        });
    }

    std::size_t zeros_of(const Model &a) const
    {
        std::size_t zeros = 0;
        while (zeros < a.terms.size() && is_zero(a.terms[zeros])) {
            ++zeros;
        }
        return zeros;
    }

    // u**(p/q). At a point where u is 0, such as that of t**2*(1 + t), it is
    // t**(2*p/q)*(1 + t)**(p/q) when that is a whole power.
    Model power(const Model &base, long p, long q) const
    {
        if (p == 0) {
            return constant(point(1));
        }
        const auto zeros = static_cast<long>(zeros_of(base));
        if (static_cast<std::size_t>(zeros) == base.terms.size()) {
            throw NotCovered();
        }
        if (zeros == 0) {
            return plain_power(base, p, q);
        }
        if (zeros * p % q != 0 || (q != 1 && range_.lower < 0)) {
            throw Unbounded();
        }
        const Model rest{{base.terms.begin() + zeros, base.terms.end()}, base.rest};
        auto out = plain_power(rest, p, q);
        const auto shift = zeros * p / q;
        if (shift > 0) {
            out.terms.insert(out.terms.begin(), static_cast<std::size_t>(shift), point(0));
            return out;
        }
        // Divided by a power of t: what follows has to cancel it.
        return {std::move(out.terms), out.rest};
    }

    Model plain_power(const Model &base, long p, long q) const
    {
        if (q == 1 && p > 0 && p <= 64) {
            auto out = base;
            for (long i = 1; i < p; ++i) {
                out = product(out, base);
            }
            return out;
        }
        const auto size = bounds(base);
        const bool is_negative = base.terms.front().upper < 0 && size.upper < 0;
        if (!(size.lower > 0 && base.terms.front().lower > 0) && !(is_negative && q % 2 != 0)) {
            throw Unbounded();
        }
        const auto exponent = static_cast<double>(p) / static_cast<double>(q);
        const auto positive = is_negative ? scaled(base, point(-1)) : base;
        const auto out = composed(positive, [&](const Interval &at, std::size_t k) {
            auto binomial = point(1);
            const auto whole = over(point(static_cast<double>(p)), point(static_cast<double>(q)));
            for (std::size_t i = 0; i < k; ++i) {
                binomial = over(
                    binomial * (whole + point(-static_cast<double>(i))), point(static_cast<double>(i + 1))
                );
            }
            return binomial * real_power(at, exponent - static_cast<double>(k));
        });
        return is_negative && p % 2 != 0 ? scaled(out, point(-1)) : out;
    }

    // Every part of a product, with the powers of t that divide it apart: they
    // have to be cancelled by those of the other ones, as in sin(t)/t.
    Model quotient(const SymEngine::vec_basic &factors)
    {
        auto top = constant(point(1));
        std::ptrdiff_t shift = 0;
        for (const auto &factor : factors) {
            Model part;
            const auto args = factor->get_args();
            const bool is_power = is_a<SymEngine::Pow>(*factor) && SymEngine::is_a_Number(*args.back());
            const auto exponent = is_power ? fraction_of(args.back()) : std::pair<long, long>{1, 1};
            if (is_power && exponent.first < 0) {
                const auto base = of(args.front());
                const auto zeros = static_cast<long>(zeros_of(base));
                part = power(base, exponent.first, exponent.second);
                shift += zeros * -exponent.first / exponent.second;
            } else {
                part = is_power ? power(of(args.front()), exponent.first, exponent.second) : of(factor);
            }
            top = product(top, part);
        }
        if (shift > 0) {
            if (static_cast<std::ptrdiff_t>(zeros_of(top)) < shift
                || static_cast<std::ptrdiff_t>(top.terms.size()) <= shift) {
                throw Unbounded();
            }
            top.terms.erase(top.terms.begin(), top.terms.begin() + shift);
        }
        return top;
    }

    static std::pair<long, long> fraction_of(const Expr &exponent)
    {
        const auto small = [](const SymEngine::integer_class &value) {
            if (SymEngine::mp_abs(value) > 1000) {
                throw NotCovered();
            }
            return static_cast<long>(SymEngine::mp_get_si(value));
        };
        if (is_a<SymEngine::Integer>(*exponent)) {
            return {small(SymEngine::down_cast<const SymEngine::Integer &>(*exponent).as_integer_class()), 1};
        }
        if (is_a<SymEngine::Rational>(*exponent)) {
            const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(*exponent);
            return {small(fraction.get_num()->as_integer_class()), small(fraction.get_den()->as_integer_class())};
        }
        throw NotCovered();
    }

    Model of(const Expr &f)
    {
        const auto found = known_.find(f);
        if (found != known_.end()) {
            return found->second;
        }
        auto model = computed(f);
        // The value at the center, where rounding may hide that it is 0. A model
        // with one term may have the bounds of the whole panel there.
        if (model.terms.size() > 1 && model.terms.front().has_zero() && !is_zero(model.terms.front())
            && is_zero_to_100_digits(SymEngine::subs(f, {{x_, center_}}))) {
            model.terms.front() = point(0);
        }
        if (!std::isfinite(model.rest.lower) || !std::isfinite(model.rest.upper)) {
            throw Unbounded();
        }
        return known_.emplace(f, std::move(model)).first->second;
    }

    Model computed(const Expr &f)
    {
        if (SymEngine::free_symbols(*f).empty()) {
            return constant(interval_of(f));
        }
        if (SymEngine::eq(*f, *x_)) {
            auto out = constant(interval_of(center_));
            out.terms[1] = point(1);
            return out;
        }
        const auto args = f->get_args();
        if (is_a<SymEngine::Add>(*f)) {
            auto out = of(args.front());
            for (std::size_t i = 1; i < args.size(); ++i) {
                out = sum(out, of(args[i]));
            }
            return out;
        }
        if (is_a<SymEngine::Mul>(*f)) {
            return quotient(args);
        }
        if (is_a<SymEngine::Pow>(*f)) {
            if (SymEngine::is_a_Number(*args.back())) {
                return quotient({f});
            }
            const auto exponent = of(args.back());
            return exponential_of(
                SymEngine::eq(*args.front(), *SymEngine::E) ? exponent : product(exponent, logarithm_of(of(args.front())))
            );
        }
        if (args.size() != 1) {
            throw NotCovered();
        }
        const auto u = args.front();
        const auto half = SymEngine::rational(1, 2);
        const auto exponential = [&](int sign) { return SymEngine::exp(SymEngine::mul(SymEngine::integer(sign), u)); };
        switch (f->get_type_code()) {
        case SymEngine::SYMENGINE_SIN:
            return wave(of(u), true);
        case SymEngine::SYMENGINE_COS:
            return wave(of(u), false);
        case SymEngine::SYMENGINE_TAN:
            return quotient({SymEngine::sin(u), reciprocal(SymEngine::cos(u))});
        case SymEngine::SYMENGINE_COT:
            return quotient({SymEngine::cos(u), reciprocal(SymEngine::sin(u))});
        case SymEngine::SYMENGINE_SEC:
            return of(reciprocal(SymEngine::cos(u)));
        case SymEngine::SYMENGINE_CSC:
            return of(reciprocal(SymEngine::sin(u)));
        case SymEngine::SYMENGINE_LOG:
            return logarithm_of(of(u));
        case SymEngine::SYMENGINE_ATAN:
            return arctangent_of(of(u));
        case SymEngine::SYMENGINE_ASIN:
            return arctangent_of(quotient({u, SymEngine::pow(
                SymEngine::sub(SymEngine::one, SymEngine::pow(u, SymEngine::integer(2))), SymEngine::rational(-1, 2)
            )}));
        case SymEngine::SYMENGINE_ACOS:
            return of(SymEngine::sub(SymEngine::mul(half, SymEngine::pi), SymEngine::asin(u)));
        case SymEngine::SYMENGINE_SINH:
            return of(SymEngine::mul(half, SymEngine::sub(exponential(1), exponential(-1))));
        case SymEngine::SYMENGINE_COSH:
            return of(SymEngine::mul(half, SymEngine::add(exponential(1), exponential(-1))));
        case SymEngine::SYMENGINE_TANH:
            return of(SymEngine::sub(SymEngine::one, SymEngine::mul(
                SymEngine::integer(2), reciprocal(SymEngine::add(SymEngine::one, SymEngine::exp(SymEngine::mul(SymEngine::integer(2), u))))
            )));
        case SymEngine::SYMENGINE_ABS: {
            const auto inside = of(u);
            const auto size = bounds(inside);
            if (size.lower >= 0) {
                return inside;
            }
            if (size.upper <= 0) {
                return scaled(inside, point(-1));
            }
            // Where it changes sign, only its size: enough on a narrow panel.
            return {{{0, std::max(-size.lower, size.upper)}}, point(0)};
        }
        default:
            throw NotCovered();
        }
    }

    static Expr reciprocal(const Expr &value)
    {
        return SymEngine::pow(value, SymEngine::minus_one);
    }

    const Var &x_;
    const Expr &center_;
    Interval range_;
    std::size_t order_;
    std::map<Expr, Model, SymEngine::RCPBasicKeyLess> known_;
};

constexpr std::size_t order = 18;

Expr exact_double(double value)
{
    int exponent = 0;
    const auto digits = std::ldexp(std::frexp(value, &exponent), 53);
    return SymEngine::mul(
        whole_number(digits), SymEngine::pow(SymEngine::integer(2), SymEngine::integer(exponent - 53))
    );
}

class Integrator
{
public:
    Integrator(const Expr &f, const Var &x, double tolerance)
        : f_(f)
        , x_(x)
        , tolerance_(tolerance)
    {
    }

    // Between two numbers that a double may not be exactly.
    Interval between(const Expr &from, const Expr &to)
    {
        const double a = SymEngine::eval_double(*from);
        const double b = SymEngine::eval_double(*to);
        scale_ = b - a;
        const double middle = a + (b - a) / 2;
        level_ = size_between(a, b);
        return at_end(from, middle, 1) + at_end(to, middle, -1);
    }

private:
    // From an end to the middle, or back. The first panel starts exactly at the
    // end, where the integrand may be 0/0 or sqrt(0).
    Interval at_end(const Expr &end, double middle, int side)
    {
        const auto width = std::abs(middle - SymEngine::eval_double(*end));
        for (const long index : {1, 2, 3, 4, 6}) {
            // x = end + side*s**index makes a power of s from a root of x.
            const auto s = SymEngine::symbol("__mathsdk_s");
            const auto power = SymEngine::integer(index);
            const auto place = SymEngine::add(end, SymEngine::mul(SymEngine::integer(side), SymEngine::pow(s, power)));
            const auto g = index == 1 ? SymEngine::expand(SymEngine::subs(f_, {{x_, place}}))
                : SymEngine::mul({
                      SymEngine::subs(f_, {{x_, place}}), power,
                      SymEngine::pow(s, SymEngine::integer(index - 1)),
                  });
            const Expr zero = SymEngine::zero;
            for (int k = 0; k < 24; ++k) {
                const double near = std::ldexp(std::pow(width, 1.0 / static_cast<double>(index)), -k);
                try {
                    const auto first = Panel(s, zero, {0, near}, order).integral(g);
                    if (!is_narrow_enough(first, 1)) {
                        continue;
                    }
                    // The rest is in x: from end + side*near**index to the middle.
                    const auto from = SymEngine::add(
                        end, SymEngine::mul(SymEngine::integer(side), SymEngine::pow(exact_double(near), power))
                    );
                    return first + rest(from, middle, side);
                } catch (const Unbounded &) {
                }
            }
        }
        throw SymEngine::NotImplementedError("the integrand has a point next to a bound that is not covered");
    }

    // About how large the integral of |f| is. It only decides when to stop.
    double size_between(double a, double b) const
    {
        constexpr int samples = 64;
        double sum = 0;
        for (int i = 0; i < samples; ++i) {
            const auto at = SymEngine::real_double(a + (b - a) * (i + 0.5) / samples);
            try {
                const double value = std::abs(SymEngine::eval_double(*SymEngine::subs(f_, {{x_, at}})));
                sum += std::isfinite(value) ? value : 0;
            } catch (const std::exception &) {
            }
        }
        const double size = sum * (b - a) / samples;
        return size > 0 ? size : 1;
    }

    // `share` is the part of the interval that the panel is.
    bool is_narrow_enough(const Interval &found, double share) const
    {
        const double size = std::max(std::abs(found.lower), std::abs(found.upper));
        return found.upper - found.lower <= tolerance_ * std::max(size, level_ * std::max(share, 1e-3));
    }

    // Between a number that is not a double and one that is. Moving the end by
    // a rounding error adds a panel as narrow as that error.
    Interval rest(const Expr &from, double to, int side)
    {
        double start = SymEngine::eval_double(*from);
        const bool is_done = (to - start) * side <= 0;
        start = is_done ? to : start;
        const auto gap = interval_of(SymEngine::sub(exact_double(start), from));
        const double reach = std::max(std::abs(gap.lower), std::abs(gap.upper));
        const auto panels = is_done ? point(0) : side > 0 ? smooth(start, to, 0) : smooth(to, start, 0);
        if (reach == 0) {
            return panels;
        }
        const auto size = Panel(x_, exact_double(start), {-reach, reach}, 2).integral(f_);
        const auto most = std::max(std::abs(size.lower), std::abs(size.upper));
        return panels + Interval{-most, most};
    }

    Interval smooth(double a, double b, int depth)
    {
        if (++panels_ > 1000) {
            throw TooManyPanels();
        }
        const double middle = a + (b - a) / 2;
        const bool is_narrow = !(middle > a && middle < b) || depth > 45;
        try {
            const auto found = Panel(x_, exact_double(middle), {a - middle, b - middle}, order).integral(f_);
            if (is_narrow_enough(found, is_narrow ? 1 : (b - a) / scale_)) {
                return found;
            }
        } catch (const Unbounded &) {
        }
        if (is_narrow) {
            throw SymEngine::NotImplementedError("the integrand has a point inside the interval that is not covered");
        }
        return smooth(a, middle, depth + 1) + smooth(middle, b, depth + 1);
    }

    const Expr &f_;
    const Var &x_;
    double tolerance_;
    double scale_ = 1;
    double level_ = 1;
    int panels_ = 0;
};

} // namespace

namespace
{

bool is_polynomial(const Expr &f, const Var &x)
{
    const auto args = f->get_args();
    if (is_a<SymEngine::Pow>(*f) && is_a<SymEngine::Integer>(*args.back())) {
        return SymEngine::down_cast<const SymEngine::Integer &>(*args.back()).is_positive() && is_polynomial(args.front(), x);
    }
    return SymEngine::eq(*f, *x) || !SymEngine::has_symbol(*f, *x)
        || ((is_a<SymEngine::Add>(*f) || is_a<SymEngine::Mul>(*f))
            && std::all_of(args.begin(), args.end(), [&](const Expr &arg) { return is_polynomial(arg, x); }));
}

Interval integral_within(
    const Expr &f, const Var &x, const Expr &lower, const Expr &upper, const std::vector<Expr> &cuts, double tolerance
)
{
    // From -oo with -x, and up to oo in two parts: one proven to be too small.
    const auto is_infinite = [](const Expr &bound) { return SymEngine::is_a_sub<SymEngine::Infty>(*bound); };
    auto total = point(0);
    const auto add_part = [&](const Expr &g, const Expr &from, const Expr &to, bool is_mirrored) {
        std::vector<Expr> places{from};
        const double a = SymEngine::eval_double(*from);
        const double b = SymEngine::eval_double(*to);
        auto points = cuts;
        if (is_mirrored) {
            std::reverse(points.begin(), points.end());
            std::transform(points.begin(), points.end(), points.begin(), [](const Expr &cut) { return SymEngine::neg(cut); });
        }
        for (const auto &cut : points) {
            const double at = SymEngine::eval_double(*cut);
            if (at > std::max(a, SymEngine::eval_double(*places.back())) && at < b) {
                places.push_back(cut);
            }
        }
        places.push_back(to);
        for (std::size_t i = 1; i < places.size(); ++i) {
            total = total + Integrator(g, x, tolerance).between(places[i - 1], places[i]);
        }
    };
    const auto add_tail = [&](const Expr &g, const Expr &from, bool is_mirrored) {
        const double start = std::max(3.0, std::ceil(SymEngine::eval_double(*from)) + 1);
        for (double end = start; end < 1e4; end *= 1.5) {
            const auto size = tail_bound(g, x, std::ceil(end));
            if (size && *size < 1e-16) {
                add_part(g, from, whole_number(std::ceil(end)), is_mirrored);
                total = total + Interval{-*size, *size};
                return;
            }
        }
        // 1/(x**4 + 1) from N on is 1/(u**4 + 1)*u**2, with u = 1/x, from 0 to 1/N.
        const auto inverse = SymEngine::pow(x, SymEngine::minus_one);
        Expr top;
        Expr bottom;
        SymEngine::as_numer_denom(SymEngine::subs(g, {{x, inverse}}), SymEngine::outArg(top), SymEngine::outArg(bottom));
        bottom = SymEngine::expand(SymEngine::mul(bottom, SymEngine::pow(x, SymEngine::integer(2))));
        top = SymEngine::expand(top);
        if (!is_polynomial(top, x) || !is_polynomial(bottom, x)) {
            throw SymEngine::NotImplementedError("the integrand does not decrease fast enough towards infinity");
        }
        double last = start;
        for (const auto &cut : cuts) {
            last = std::max(last, std::ceil(std::abs(SymEngine::eval_double(*cut))) + 1);
        }
        const auto middle = whole_number(last);
        add_part(g, from, middle, is_mirrored);
        total = total + Integrator(SymEngine::div(top, bottom), x, tolerance)
                            .between(SymEngine::zero, SymEngine::div(SymEngine::one, middle));
    };
    const auto mirrored = SymEngine::subs(f, {{x, SymEngine::neg(x)}});
    try {
        if (is_infinite(lower) && is_infinite(upper)) {
            add_tail(f, SymEngine::zero, false);
            add_tail(mirrored, SymEngine::zero, true);
        } else if (is_infinite(upper)) {
            add_tail(f, lower, false);
        } else if (is_infinite(lower)) {
            add_tail(mirrored, SymEngine::neg(upper), true);
        } else {
            add_part(f, lower, upper, false);
        }
    } catch (const NotCovered &error) {
        throw SymEngine::NotImplementedError(error.what());
    } catch (const Unbounded &error) {
        throw SymEngine::NotImplementedError(error.what());
    }
    return total;
}

} // namespace

Interval integral_bounds(
    const Expr &f, const Var &x, const Expr &lower, const Expr &upper, const std::vector<Expr> &cuts
)
{
    if (SymEngine::eq(*lower, *upper)) {
        return point(0);
    }
    for (const double tolerance : {1e-13, 1e-10, 1e-7}) {
        try {
            return integral_within(f, x, lower, upper, cuts, tolerance);
        } catch (const TooManyPanels &) {
        }
    }
    throw SymEngine::NotImplementedError("the integral needs too many panels");
}

Interval value_bounds(const Expr &expr, const std::map<std::string, Interval> &symbols)
{
    try {
        return Panel(SymEngine::symbol(""), SymEngine::zero, point(0), 1).value(expr, symbols);
    } catch (const NotCovered &error) {
        throw SymEngine::NotImplementedError(error.what());
    } catch (const Unbounded &) {
        throw SymEngine::NotImplementedError("the expression could not be bounded");
    }
}

std::pair<std::string, int> proven_digits(const Interval &total)
{
    if (is_zero(total)) {
        return {"0", 15};
    }
    const double value = total.lower + (total.upper - total.lower) / 2;
    const double error = std::max(total.upper - value, value - total.lower) * (1 + 1e-10) + 1e-300;
    if (!std::isfinite(value) || !std::isfinite(error)) {
        throw SymEngine::NotImplementedError("the integral could not be bounded");
    }
    // The most digits whose rounding, added to the error, moves the last one
    // by less than a unit.
    for (int digits = 12; digits >= 3; --digits) {
        char text[40];
        std::snprintf(text, sizeof text, "%.*e", digits - 1, value);
        const double shown = std::strtod(text, nullptr);
        const double unit = std::pow(10.0, std::floor(std::log10(std::max(std::abs(shown), 1e-300))) - digits + 1);
        if (error + std::abs(shown - value) < unit) {
            return {str(SymEngine::real_double(shown)), digits};
        }
    }
    throw SymEngine::NotImplementedError("the value is too close to 0 to know its digits");
}

} // namespace mathsdk
