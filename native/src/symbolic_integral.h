#ifndef MATHSDK_SYMBOLIC_INTEGRAL_H
#define MATHSDK_SYMBOLIC_INTEGRAL_H

#include <symengine/basic.h>
#include <symengine/symbol.h>

#include "steps.h"

namespace mathsdk
{

enum class IntegralMethod { any, substitution, by_parts, partial_fractions, expansion };

// With a method, null also when no term of the integrand has it.
SymEngine::RCP<const SymEngine::Basic> try_integrate(
    const SymEngine::RCP<const SymEngine::Basic> &expr,
    const SymEngine::RCP<const SymEngine::Symbol> &variable,
    StepTrace *trace = nullptr,
    IntegralMethod method = IntegralMethod::any
);

// a - b for two antiderivatives of the same function, or null when it is not seen
// to be a number.
SymEngine::RCP<const SymEngine::Basic> constant_between(
    const SymEngine::RCP<const SymEngine::Basic> &a,
    const SymEngine::RCP<const SymEngine::Basic> &b,
    const SymEngine::RCP<const SymEngine::Symbol> &variable
);

} // namespace mathsdk

#endif
