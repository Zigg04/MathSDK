#include "interval.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <limits>

#include <symengine/integer.h>
#include <symengine/symengine_exception.h>

namespace mathsdk
{
namespace
{

constexpr double infinity = std::numeric_limits<double>::infinity();
constexpr double pi = 3.14159265358979323846;

// The C library is off by less than 4 units in the last place, which are less
// than 1e-15 of the value. A 0 is only the result of an operation that is, and an
// infinity may be a number that does not fit.
double below(double value, double error = 1e-15)
{
    if (value == infinity) {
        return DBL_MAX;
    }
    if (value == 0 || std::isinf(value)) {
        return value;
    }
    if (std::abs(value) <= DBL_MIN) {
        return value > 0 ? 0 : -2 * DBL_MIN;
    }
    return value - std::abs(value) * error;
}

double above(double value, double error = 1e-15)
{
    return -below(-value, error);
}

double times(double a, double b)
{
    const double product = a == 0 || b == 0 ? 0 : a * b;
    return product == 0 && a != 0 && b != 0 ? ((a < 0) == (b < 0) ? DBL_MIN : -DBL_MIN) : product;
}

// What a power or a quotient of it leaves at 0, when it is not one.
double not_zero(double value, double of)
{
    return value != 0 || of == 0 ? value : of < 0 ? -DBL_MIN : DBL_MIN;
}

bool is_point(const Interval &x)
{
    return x.lower == x.upper && std::isfinite(x.lower);
}

// Whether offset + 2*k*pi is in x for a whole k.
bool reaches(const Interval &x, double offset)
{
    return std::floor((x.upper - offset) / (2 * pi) + 1e-9) >= std::ceil((x.lower - offset) / (2 * pi) - 1e-9);
}

Interval wave(const Interval &x, double (*f)(double), double top)
{
    constexpr double largest = 1e6;
    if (!(x.lower > -largest && x.upper < largest)) {
        return {-1, 1};
    }
    const double a = f(x.lower);
    const double b = f(x.upper);
    return {
        reaches(x, top + pi) ? -1 : std::max(-1.0, below(std::min(a, b))),
        reaches(x, top) ? 1 : std::min(1.0, above(std::max(a, b))),
    };
}

} // namespace

Interval point(double value)
{
    return {value, value};
}

Interval interval_of(const Expr &constant)
{
    if (SymEngine::is_a<SymEngine::Integer>(*constant)) {
        const double value = std::strtod(constant->__str__().c_str(), nullptr);
        return std::abs(value) < 1e15 ? point(value) : Interval{below(value), above(value)};
    }
    if (is_zero_to_100_digits(constant)) {
        return point(0);
    }
    const auto digits = digits_of(constant, 20);
    const double value = not_zero(std::strtod(digits.c_str(), nullptr), digits.front() == '-' ? -1 : 1);
    return {below(value), above(value)};
}

Interval up_to(const Interval &value)
{
    return {std::min(0.0, value.lower), std::max(0.0, value.upper)};
}

Interval intersection(const Interval &a, const Interval &b)
{
    const double lower = std::max(a.lower, b.lower);
    return {lower, std::max(lower, std::min(a.upper, b.upper))};
}

Interval operator+(const Interval &a, const Interval &b)
{
    if (is_point(a) && is_point(b)) {
        const double sum = a.lower + b.lower;
        const double part = sum - a.lower;
        if ((a.lower - (sum - part)) + (b.lower - part) == 0) {
            return point(sum);
        }
    }
    const double lower = a.lower + b.lower;
    const double upper = a.upper + b.upper;
    return {std::isnan(lower) ? -infinity : below(lower), std::isnan(upper) ? infinity : above(upper)};
}

Interval operator-(const Interval &a)
{
    return {-a.upper, -a.lower};
}

Interval operator*(const Interval &a, const Interval &b)
{
    if (is_point(a) && is_point(b)) {
        const double product = a.lower * b.lower;
        if (std::fma(a.lower, b.lower, -product) == 0 && (std::abs(product) > 1e-280 || a.lower == 0 || b.lower == 0)) {
            return point(product);
        }
    }
    const auto [lower, upper] = std::minmax({
        times(a.lower, b.lower), times(a.lower, b.upper), times(a.upper, b.lower), times(a.upper, b.upper)
    });
    return {below(lower), above(upper)};
}

Interval whole_power(const Interval &base, long exponent)
{
    if (is_point(base) && (std::abs(base.lower) == 1 || (base.lower == 0 && exponent > 0))) {
        return point(exponent % 2 == 0 ? std::abs(base.lower) : base.lower);
    }
    if (exponent < 0) {
        const auto power = whole_power(base, -exponent);
        if (power.lower < 0 && power.upper > 0) {
            return {-infinity, infinity};
        }
        const bool is_negative = power.lower < 0;
        return {
            power.upper == 0 ? -infinity : below(not_zero(1 / power.upper, power.upper)),
            power.lower == 0 ? (is_negative ? -infinity : infinity) : above(not_zero(1 / power.lower, power.lower)),
        };
    }
    const double error = 1e-15 * static_cast<double>(exponent);
    const bool is_odd = exponent % 2 != 0;
    const auto power_of = [&](double x) {
        return not_zero(std::pow(x, static_cast<double>(exponent)), is_odd ? x : std::abs(x));
    };
    const double a = power_of(base.lower);
    const double b = power_of(base.upper);
    if (is_odd) {
        return {a > 0 ? below(a, error) : -above(-a, error), above(b, error)};
    }
    const bool crosses = base.has_zero();
    return {crosses ? 0 : below(std::min(a, b), error), above(std::max(a, b), error)};
}

Interval real_power(const Interval &base, double exponent)
{
    if (exponent == 0) {
        return point(1);
    }
    const auto power_of = [&](double x) { return not_zero(std::pow(x, exponent), exponent < 0 ? 1 : x); };
    double a = power_of(std::max(0.0, base.lower));
    double b = power_of(std::max(0.0, base.upper));
    if (exponent < 0) {
        std::swap(a, b);
    }
    // The exponent may be rounded, as 1/3 is.
    const auto error = [](double value) {
        return 2e-15 * (1 + (value > 0 && std::isfinite(value) ? std::abs(std::log(value)) : 0));
    };
    return {below(a, error(a)), above(b, error(b))};
}

Interval exponential(const Interval &x)
{
    if (is_point(x) && x.lower == 0) {
        return point(1);
    }
    return {below(std::exp(x.lower)), std::max(DBL_MIN, above(std::exp(x.upper)))};
}

Interval natural_logarithm(const Interval &x)
{
    return {below(std::log(std::max(0.0, x.lower))), above(std::log(std::max(0.0, x.upper)))};
}

Interval sine(const Interval &x)
{
    return wave(x, std::sin, pi / 2);
}

Interval cosine(const Interval &x)
{
    if (is_point(x) && x.lower == 0) {
        return point(1);
    }
    return wave(x, std::cos, 0);
}

Interval arctangent(const Interval &x)
{
    return {below(std::atan(x.lower)), above(std::atan(x.upper))};
}

Interval arcsine(const Interval &x)
{
    return {below(std::asin(std::max(-1.0, x.lower))), above(std::asin(std::min(1.0, x.upper)))};
}

Interval arccosine(const Interval &x)
{
    return {below(std::acos(std::min(1.0, x.upper))), above(std::acos(std::max(-1.0, x.lower)))};
}

} // namespace mathsdk
