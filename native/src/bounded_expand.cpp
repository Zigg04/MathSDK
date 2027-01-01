// SymEngine cuts an exponent to 32 bits and then writes every term, and
// (x + 1)**(10**5) does not end. This is its own expand without that;
// CMakeLists.txt leaves the original out.
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace SymEngine
{

static unsigned long expandable(const integer_class &exponent, std::size_t terms)
{
    constexpr unsigned long max_work = 2500000;
    double count = 1;
    if (exponent <= max_work) {
        const auto n = mp_get_d(exponent);
        for (std::size_t i = 1; i < terms && count * n <= max_work; ++i) {
            count *= (n + static_cast<double>(i)) / static_cast<double>(i);
        }
        if (count * n <= max_work) {
            return mp_get_ui(exponent);
        }
    }
    throw NotImplementedError("the expanded form has too many terms");
}

} // namespace SymEngine

#define mp_get_ui(exponent) expandable(exponent, base_dict.size())
// The original expands the denominator of a fraction twice, and 50 of them one
// inside another do not end.
#define div(one, power) div(one, n == -1 ? _base : power)
#include <symengine/expand.cpp>
