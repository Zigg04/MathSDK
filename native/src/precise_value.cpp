#include "steps.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include <boost/math/constants/constants.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

using Coarse = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<120>>;
using Fine = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<150>>;

template <class T>
struct Substitution
{
    const SymEngine::Basic &symbol;
    T value;
};

template <class T>
T constant_value(const SymEngine::Basic &node)
{
    namespace constants = boost::math::constants;
    if (SymEngine::eq(node, *SymEngine::pi)) {
        return constants::pi<T>();
    }
    if (SymEngine::eq(node, *SymEngine::E)) {
        return constants::e<T>();
    }
    if (SymEngine::eq(node, *SymEngine::EulerGamma)) {
        return constants::euler<T>();
    }
    if (SymEngine::eq(node, *SymEngine::Catalan)) {
        return constants::catalan<T>();
    }
    if (SymEngine::eq(node, *SymEngine::GoldenRatio)) {
        return constants::phi<T>();
    }
    throw SymEngine::NotImplementedError(node.__str__() + " has no known value");
}

template <class T>
T value_of(const SymEngine::Basic &node, const Substitution<T> *at);

template <class T>
T power_value(const SymEngine::Pow &power, const Substitution<T> *at)
{
    const auto &exponent = *power.get_exp();
    if (SymEngine::eq(*power.get_base(), *SymEngine::E)) {
        return exp(value_of<T>(exponent, at));
    }
    const T base = value_of<T>(*power.get_base(), at);
    if (base < 0 && SymEngine::is_a<SymEngine::Rational>(exponent)) {
        const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(exponent);
        if (fraction.get_den()->as_integer_class() % 2 != 0) {
            const T root = pow(-base, value_of<T>(exponent, at));
            return fraction.get_num()->as_integer_class() % 2 != 0 ? T(-root) : root;
        }
    }
    return pow(base, value_of<T>(exponent, at));
}

template <class T>
T function_value(const SymEngine::OneArgFunction &function, const Substitution<T> *at)
{
    const T x = value_of<T>(*function.get_arg(), at);
    switch (function.get_type_code()) {
    case SymEngine::SYMENGINE_SIN:
        return sin(x);
    case SymEngine::SYMENGINE_COS:
        return cos(x);
    case SymEngine::SYMENGINE_TAN:
        return tan(x);
    case SymEngine::SYMENGINE_COT:
        return 1 / tan(x);
    case SymEngine::SYMENGINE_SEC:
        return 1 / cos(x);
    case SymEngine::SYMENGINE_CSC:
        return 1 / sin(x);
    case SymEngine::SYMENGINE_ASIN:
        return asin(x);
    case SymEngine::SYMENGINE_ACOS:
        return acos(x);
    case SymEngine::SYMENGINE_ATAN:
        return atan(x);
    case SymEngine::SYMENGINE_SINH:
        return sinh(x);
    case SymEngine::SYMENGINE_COSH:
        return cosh(x);
    case SymEngine::SYMENGINE_TANH:
        return tanh(x);
    case SymEngine::SYMENGINE_LOG:
        return log(x);
    case SymEngine::SYMENGINE_ABS:
        return abs(x);
    case SymEngine::SYMENGINE_FLOOR:
        return floor(x);
    case SymEngine::SYMENGINE_CEILING:
        return ceil(x);
    default:
        throw SymEngine::NotImplementedError(function.__str__() + " is not computed to more digits");
    }
}

// A decimal typed in an equation was already rounded to a double. Solving
// reads it back as typed, so x**2 - 0.2*x + 0.01 still touches 0 at 0.1,
// while a value asked for to more digits rejects it.
template <class T>
T value_of(const SymEngine::Basic &node, const Substitution<T> *at)
{
    if (at != nullptr && SymEngine::eq(node, at->symbol)) {
        return at->value;
    }
    if (SymEngine::is_a<SymEngine::Integer>(node)) {
        return T(node.__str__());
    }
    if (SymEngine::is_a<SymEngine::Rational>(node)) {
        const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(node);
        return T(fraction.get_num()->__str__()) / T(fraction.get_den()->__str__());
    }
    if (SymEngine::is_a<SymEngine::RealDouble>(node)) {
        if (at == nullptr) {
            throw SymEngine::NotImplementedError("decimals are approximate: write 0.1 as 1/10");
        }
        const double value = SymEngine::down_cast<const SymEngine::RealDouble &>(node).as_double();
        char text[32];
        std::snprintf(text, sizeof text, "%.15g", value);
        return std::strtod(text, nullptr) == value ? T(text) : T(value);
    }
    if (SymEngine::is_a<SymEngine::Constant>(node)) {
        return constant_value<T>(node);
    }
    if (SymEngine::is_a<SymEngine::Add>(node)) {
        T sum = 0;
        for (const auto &arg : node.get_args()) {
            sum += value_of<T>(*arg, at);
        }
        return sum;
    }
    if (SymEngine::is_a<SymEngine::Mul>(node)) {
        T product = 1;
        for (const auto &arg : node.get_args()) {
            product *= value_of<T>(*arg, at);
        }
        return product;
    }
    if (SymEngine::is_a<SymEngine::Pow>(node)) {
        return power_value<T>(SymEngine::down_cast<const SymEngine::Pow &>(node), at);
    }
    if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(node)) {
        return function_value<T>(SymEngine::down_cast<const SymEngine::OneArgFunction &>(node), at);
    }
    if (SymEngine::is_a_Complex(node) || SymEngine::eq(node, *SymEngine::I)) {
        throw SymEngine::NotImplementedError("Expression has no real value");
    }
    throw SymEngine::NotImplementedError(node.__str__() + " is not computed to more digits");
}

std::string double_style(std::string text)
{
    return text.find_first_of(".e") == std::string::npos ? text + ".0" : text;
}

} // namespace

// Each value is computed at two precisions and returned only when both round
// to the same digits: a difference that cancels, such as one that is exactly
// 0 without SymEngine noticing, never shows digits that are noise.
std::string digits_of(const Expr &expr, unsigned digits)
{
    if (!SymEngine::free_symbols(*expr).empty()) {
        throw SymEngine::NotImplementedError("Expression has free symbols");
    }
    const auto fine = value_of<Fine>(*expr, nullptr);
    if (!boost::multiprecision::isfinite(fine)) {
        throw SymEngine::NotImplementedError("Expression has no real value");
    }
    const auto shown = fine.str(digits);
    if (value_of<Coarse>(*expr, nullptr).str(digits) != shown) {
        throw SymEngine::NotImplementedError(
            "Expression cannot be computed to " + std::to_string(digits) + " digits"
        );
    }
    return shown;
}

namespace
{

std::optional<std::string> root_between(const std::function<Fine(const Fine &)> &at, Fine a, Fine b)
{
    Fine f_a = at(a);
    const Fine f_b = at(b);
    if (!boost::multiprecision::isfinite(f_a) || !boost::multiprecision::isfinite(f_b) || f_a == 0 || f_b == 0
        || (f_a < 0) == (f_b < 0)) {
        return std::nullopt;
    }
    if (a < 0 && 0 < b && at(Fine(0)) == 0) {
        return std::string("0.0");
    }
    for (int step = 0; step < 200 && b - a > 1e-25 * (abs(a) + abs(b)); ++step) {
        const Fine mid = (a + b) / 2;
        const Fine f_mid = at(mid);
        if (!boost::multiprecision::isfinite(f_mid)) {
            return std::nullopt;
        }
        if (f_mid == 0) {
            return double_style(mid.str(15));
        }
        if ((f_mid < 0) == (f_a < 0)) {
            a = mid;
            f_a = f_mid;
        } else {
            b = mid;
        }
    }
    return double_style(Fine((a + b) / 2).str(15));
}

std::function<Fine(const Fine &)> evaluator(const Expr &f, const Var &x)
{
    return [&f, &x](const Fine &point) {
        const Substitution<Fine> substitution{*x, point};
        return value_of<Fine>(*f, &substitution);
    };
}

} // namespace

// In doubles, x - sin(x) near its root 0 or the expanded (x - 1)**5 near 1
// is rounding noise, and bisection lands anywhere in that noise. At 150
// digits the noise is far below the 15 digits written.
std::optional<std::string> polished_root(const Expr &f, const Var &x, double lo, double hi)
{
    try {
        return root_between(evaluator(f, x), Fine(lo), Fine(hi));
    } catch (const SymEngine::SymEngineException &) {
        return std::nullopt;
    }
}

// Between two points where f has the same sign, walks to where it is closest
// to 0. It either gets there, as (x - 1)**2 does, or goes past it, and then
// there is a root on each side. A curve that only comes close, such as
// (x - 1)**2 + 1e-12, has none, which doubles could not tell apart.
std::vector<std::string> roots_in_dip(const Expr &f, const Var &x, double lo, double hi)
{
    try {
        const auto at = evaluator(f, x);
        Fine a(lo);
        Fine b(hi);
        const Fine f_a = at(a);
        const Fine scale = std::max(Fine(abs(f_a)), Fine(abs(at(b))));
        const auto height = [&](const Fine &point) { return f_a < 0 ? Fine(-at(point)) : at(point); };
        const Fine golden = (sqrt(Fine(5)) - 1) / 2;
        Fine left = b - golden * (b - a);
        Fine right = a + golden * (b - a);
        Fine f_left = height(left);
        Fine f_right = height(right);
        const Fine width = 1e-25 * (b - a);
        while (b - a > width) {
            if (!boost::multiprecision::isfinite(f_left) || !boost::multiprecision::isfinite(f_right)) {
                return {};
            }
            const bool is_left = f_left < f_right;
            const Fine lowest = is_left ? f_left : f_right;
            if (lowest < -1e-60 * scale) {
                const Fine past = is_left ? left : right;
                const auto first = root_between(at, Fine(lo), past);
                const auto second = root_between(at, past, Fine(hi));
                return first && second ? std::vector{*first, *second} : std::vector<std::string>{};
            }
            if (is_left) {
                b = right;
                right = left;
                f_right = f_left;
                left = b - golden * (b - a);
                f_left = height(left);
            } else {
                a = left;
                left = right;
                f_left = f_right;
                right = a + golden * (b - a);
                f_right = height(right);
            }
        }
        const Fine closest = (a + b) / 2;
        if (height(closest) > 1e-20 * scale) {
            return {};
        }
        if (lo < 0 && 0 < hi && abs(closest) < 1e-20 * (Fine(hi) - lo)) {
            return {"0.0"};
        }
        return {double_style(closest.str(15))};
    } catch (const SymEngine::SymEngineException &) {
        return {};
    }
}

} // namespace mathsdk
