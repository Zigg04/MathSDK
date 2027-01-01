#ifndef MATHSDK_POWER_LIMIT_H
#define MATHSDK_POWER_LIMIT_H

// SymEngine works out a power of whole numbers of any size, and 2**(10**9) does
// not end. CMakeLists.txt includes this before every file, also in SymEngine, so
// that none of them can start one.

#include <cmath>
#include <limits>
#include <string>
#include <symengine/mp_class.h>
#include <symengine/symengine_exception.h>

namespace SymEngine
{

inline void bounded_pow_ui(integer_class &res, const integer_class &base, unsigned long n)
{
    // Those of 100000 digits, and up to twice as many for a base such as 3.
    constexpr double max_bits = 332193;
    using Limb = boost::multiprecision::limb_type;
    const auto times = static_cast<double>(n);
    const auto limbs = static_cast<double>(base.backend().size());
    if (limbs * std::numeric_limits<Limb>::digits * times > max_bits) {
        const integer_class size = mp_abs(base);
        if (size > 1 && static_cast<double>(boost::multiprecision::msb(size)) * times > max_bits) {
            throw NotImplementedError("a power is only computed up to 100000 digits");
        }
    }
    mp_pow_ui(res, base, n);
}

void bounded_pow_ui(rational_class &res, const rational_class &base, unsigned long n);

} // namespace SymEngine

namespace mathsdk
{

inline void check_size(double size, double largest, const char *name)
{
    if (!(std::abs(size) <= largest)) {
        throw SymEngine::NotImplementedError(std::string(name) + " of a number this large is not computed");
    }
}

} // namespace mathsdk

#define mp_pow_ui bounded_pow_ui

#endif
