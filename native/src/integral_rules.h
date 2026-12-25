#ifndef MATHSDK_INTEGRAL_RULES_H
#define MATHSDK_INTEGRAL_RULES_H

#include <optional>
#include <vector>

#include "steps.h"

namespace mathsdk
{

// The integral is direct + factor*Integral(rest). `rest` is null when the
// formula closes the integral, and the integrand itself when it comes back.
struct IntegralFormula
{
    const char *rule;
    Expr direct;
    Expr factor;
    Expr rest;
};

std::optional<IntegralFormula> integral_formula(const Expr &f, const Var &x);

struct RewrittenIntegrand
{
    const char *rule;
    Expr integrand;
};

std::optional<RewrittenIntegrand> rewritten_integrand(const Expr &f, const Var &x);

// The integral is factor*Integral(integrand, u), where u = inner.
struct NewVariable
{
    Expr factor;
    Expr integrand;
    Expr inner;
};

std::vector<NewVariable> new_variables(const Expr &f, const Var &x, const Var &u);

// leading*(x**2 + root**2), or leading*(x**2 - root**2) when it has roots,
// with a parameter in it.
struct ParametricQuadratic
{
    Expr leading;
    Expr root;
    bool has_roots;
};

std::optional<ParametricQuadratic> parametric_quadratic(const Expr &poly, const Var &x);

} // namespace mathsdk

#endif
