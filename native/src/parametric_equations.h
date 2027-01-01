#ifndef MATHSDK_PARAMETRIC_EQUATIONS_H
#define MATHSDK_PARAMETRIC_EQUATIONS_H

#include "steps.h"

namespace mathsdk
{

// A solution for the values of the letters that meet every condition, such as
// a**2 with a >= 0 for sqrt(x) = a. When the value is x itself, every x that
// meets them is a solution. With a period, which may be null, so is
// value + k*period for any integer k. A `name`, which may be null, stands in the
// value for its definition: sqrt(m)/2, where m is a long formula.
struct ParametricRoot
{
    Expr value;
    Expr period;
    std::vector<std::string> conditions;
    Expr name;
    Expr definition;
};

// The numerator and the denominator of a root of a polynomial in v that is a
// polynomial in the letters too: a and 1 for x**3 - a**3. Nothing when there is
// none.
std::optional<std::pair<Expr, Expr>> root_in_letters(const Expr &poly, const Var &v);
// q for q**2, also when it is written as a sum, such as a**2 - 2*a*b + b**2.
// Null when it is not a square.
Expr square_root_of(const Expr &square);
// The real solutions for any real values of the letters other than x.
std::vector<ParametricRoot> parametric_roots(const std::string &equation, const Var &x, StepTrace *trace);
SymEngine::set_basic symbols_of(const std::string &equation);
Expr fraction_in_letters(const Expr &expr);
std::vector<std::string> nonzero_conditions(const std::vector<Expr> &values);
// What must not be 0 for a root of solve to hold: a != 3 at 3 for
// (x - 3)/(x - a) = 0, and a != 0 at b/a for a*x = b, or at 1 for a*x = a.
std::vector<std::string> root_conditions(const Expr &root, const TypedDomain &domain, const Expr &poly, const Var &x);
// What the letters need for everything typed to have a value at a solution, as
// a >= 0 at 3 for x + sqrt(a*x) - sqrt(a*x) = 3, besides what the equation needs
// for any other. Nothing when no values of them are enough.
std::optional<std::vector<std::string>> conditions_at(const TypedDomain &domain, const SymEngine::map_basic_basic &solution);
Expr with_pythagorean_identity(const Expr &expr);
// x = a**2 if a >= 0
std::string parametric_roots_str(const std::vector<ParametricRoot> &roots, const Var &x, const SymEngine::set_basic &letters);

} // namespace mathsdk

#endif
