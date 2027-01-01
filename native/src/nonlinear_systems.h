#ifndef MATHSDK_NONLINEAR_SYSTEMS_H
#define MATHSDK_NONLINEAR_SYSTEMS_H

#include <array>

#include "steps.h"

namespace mathsdk
{

// The values of the two variables. One that can be any number is the variable
// itself, and then the other may be in terms of it.
using SystemSolution = std::array<RealPoint, 2>;

// The real solutions of two equations in two variables, sorted. Throws when they
// cannot all be found, as when they are the points of a circle.
std::vector<SystemSolution> system_solutions(
    const std::vector<std::string> &equations,
    const std::array<Var, 2> &unknowns,
    StepTrace *trace
);
// x = 2, y = 3, x = 3, y = 2
std::string system_solutions_str(const std::vector<SystemSolution> &pairs, const std::array<Var, 2> &unknowns);
boost::json::array system_solutions_json(const std::vector<SystemSolution> &pairs, const std::array<Var, 2> &unknowns);

} // namespace mathsdk

#endif
