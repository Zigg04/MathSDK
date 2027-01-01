#ifndef MATHSDK_BOOST_USER_CONFIG_H
#define MATHSDK_BOOST_USER_CONFIG_H

// Boost includes this before anything else, also inside SymEngine. It rounds an
// integer to a double with float_next, which throws for one that is too large,
// from a function that is noexcept: the process ended. Here it is infinity.

#include <cmath>
#include <limits>

namespace boost
{
namespace math
{

inline double float_next(const double &value)
{
    return std::nextafter(value, std::numeric_limits<double>::infinity());
}

} // namespace math
} // namespace boost

#endif
