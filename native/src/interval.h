#ifndef MATHSDK_INTERVAL_H
#define MATHSDK_INTERVAL_H

#include "steps.h"

#include <map>

namespace mathsdk
{

// Every value an expression can take, rounded outwards: a number outside is
// proven not to be one of them. The ends may be infinite.
struct Interval
{
    double lower;
    double upper;

    bool has_zero() const
    {
        return lower <= 0 && upper >= 0;
    }
};

Interval point(double value);
// The value of a constant, which is exact when it is a small integer.
Interval interval_of(const Expr &constant);
// From 0 to a value on either side of it.
Interval up_to(const Interval &value);
Interval intersection(const Interval &a, const Interval &b);
Interval operator+(const Interval &a, const Interval &b);
Interval operator-(const Interval &a);
Interval operator*(const Interval &a, const Interval &b);
Interval whole_power(const Interval &base, long exponent);
// Only for a base that is not negative.
Interval real_power(const Interval &base, double exponent);
Interval exponential(const Interval &x);
Interval natural_logarithm(const Interval &x);
Interval sine(const Interval &x);
Interval cosine(const Interval &x);
Interval arctangent(const Interval &x);
Interval arcsine(const Interval &x);
Interval arccosine(const Interval &x);

// The integral of f. `cuts` are points where f may be 0/0. Throws
// NotImplementedError when it cannot be bounded.
Interval integral_bounds(
    const Expr &f,
    const Var &x,
    const Expr &lower,
    const Expr &upper,
    const std::vector<Expr> &cuts
);
// An expression with the bounds of each of its symbols. Throws
// NotImplementedError too.
Interval value_bounds(const Expr &expr, const std::map<std::string, Interval> &symbols);
// Any number inside as a decimal, off by less than one unit of the last of its
// digits, and how many they are. Throws NotImplementedError for fewer than 3.
std::pair<std::string, int> proven_digits(const Interval &value);

} // namespace mathsdk

#endif
