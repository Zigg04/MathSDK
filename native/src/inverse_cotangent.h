#ifndef MATHSDK_INVERSE_COTANGENT_H
#define MATHSDK_INVERSE_COTANGENT_H

#include <cmath>
#include <complex>

namespace mathsdk
{

// Between 0 and pi, as pi/2 - atan(x), which loses the digits of a large x.
inline double acot(double x)
{
    return std::atan2(1.0, x);
}

inline std::complex<double> acot(const std::complex<double> &z)
{
    return z.imag() == 0 ? acot(z.real()) : std::acos(0.0) - std::atan(z);
}

} // namespace mathsdk

#endif
