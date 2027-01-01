#ifndef MATHSDK_WRAPPED_EQUATIONS_H
#define MATHSDK_WRAPPED_EQUATIONS_H

#include "steps.h"

namespace mathsdk
{

// The outermost expressions that keep the equation from being rational in x.
void collect_wrappers(const Expr &expr, const Var &x, SymEngine::set_basic &wrappers);

// The one expression that has every x of the equation, and what each of its
// parts is in u: 4**sin(x) is u**2 for u = 2**sin(x).
struct Kernel
{
    Expr expr;
    SymEngine::map_basic_basic replacements;
};
std::optional<Kernel> kernel_of(const Expr &zero_form, const SymEngine::set_basic &wrappers, const Var &x, const Var &u);

// The equation solved for the roots of `inside`, as factor*root = rest with
// root**index = inside**power; abs(a) is the square root of a**2. The power is
// 0 when only squares of abs(a) are left, and `by_power` is what multiplies
// each one when there are several.
struct IsolatedRoot
{
    Expr factor;
    Expr root;
    Expr rest;
    Expr inside;
    long power;
    long index;
    std::vector<Expr> by_power;
};
// The root of zero = 0 that is easiest to isolate.
std::optional<IsolatedRoot> easiest_root(const Expr &zero, const Var &x, bool with_conjugates);

// zero_form = 0 without the denominators that have x, and what they are.
std::optional<std::pair<Expr, Expr>> without_denominators(const Expr &zero_form, const Var &x);

// SymEngine keeps abs(x - 1) as abs(1 - x), which is written as abs(x - 1).
Expr inside_absolute(const Expr &absolute);
std::string equations_str(const Equations &equations);

} // namespace mathsdk

#endif
