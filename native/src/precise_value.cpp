#include "steps.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>
#include <regex>
#include <type_traits>

#include <boost/math/constants/constants.hpp>
#include <boost/math/special_functions/lambert_w.hpp>
#include <boost/math/tools/minima.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_complex.hpp>
#include <symengine/add.h>
#include <symengine/complex_double.h>
#include <symengine/constants.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/integer.h>
#include <symengine/mul.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace mathsdk
{
namespace
{

using Coarse = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<120>>;
using Fine = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<150>>;

using Coarser = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<700>>;
using Finer = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<1000>>;

// What was lost since it was last cleared: a term too small for the sum it is in,
// as exp(-400) in 1 + exp(-400), or digits that two terms do not share.
struct Lost
{
    bool term = false;
    bool digits = false;
};
thread_local Lost lost;

// From what size on a T leaves out the smaller part of a sum.
template <class T>
int kept_digits()
{
    return std::numeric_limits<T>::digits10 - 50;
}

template <class T>
bool is_lost_beside(const T &small, const T &large)
{
    return small != 0 && ilogb(small) < ilogb(large) - 3.3 * kept_digits<T>();
}

template <class T>
T sum_of(const std::vector<T> &terms)
{
    T sum = 0;
    T largest = 0;
    for (const auto &term : terms) {
        sum += term;
        largest = std::max<T>(largest, abs(term));
    }
    if (boost::multiprecision::isfinite(largest) && largest != 0) {
        lost.term = lost.term || std::any_of(terms.begin(), terms.end(), [&](const auto &term) { return is_lost_beside<T>(term, largest); });
        lost.digits = lost.digits || sum == 0 || is_lost_beside<T>(sum, largest);
    }
    return sum;
}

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
    const auto typed = typed_exponent(power.get_exp());
    const auto &exponent = *typed;
    if (SymEngine::eq(*power.get_base(), *SymEngine::E)) {
        return exp(value_of<T>(exponent, at));
    }
    const T base = value_of<T>(*power.get_base(), at);
    if (SymEngine::is_a<SymEngine::Rational>(exponent)) {
        const auto &fraction = SymEngine::down_cast<const SymEngine::Rational &>(exponent);
        if (fraction.get_den()->as_integer_class() == 2) {
            return pow(T(sqrt(base)), value_of<T>(*fraction.get_num(), at));
        }
        if (base < 0 && fraction.get_den()->as_integer_class() % 2 != 0) {
            const T root = pow(-base, value_of<T>(exponent, at));
            return fraction.get_num()->as_integer_class() % 2 != 0 ? T(-root) : root;
        }
    }
    const T power_of = value_of<T>(exponent, at);
    // Boost calls itself without end for a NaN with a minus sign.
    return isnan(power_of) ? power_of : T(pow(base, power_of));
}

// Not a number outside of its domain.
template <class T>
T lambert_value(const T &z, bool lower)
{
    namespace policies = boost::math::policies;
    static const policies::policy<
        policies::domain_error<policies::ignore_error>,
        policies::overflow_error<policies::ignore_error>,
        policies::promote_double<false>>
        quiet;
    return lower ? boost::math::lambert_wm1(z, quiet) : boost::math::lambert_w0(z, quiet);
}

template <class T>
T function_value(const SymEngine::OneArgFunction &function, const Substitution<T> *at)
{
    const T x = value_of<T>(*function.get_arg(), at);
    // sin(10**200) needs 200 digits of pi, and tanh(1000) is 1 to 800.
    const auto code = function.get_type_code();
    const bool is_hyperbolic = code == SymEngine::SYMENGINE_TANH || code == SymEngine::SYMENGINE_COTH;
    if (boost::multiprecision::isfinite(x) && x != 0
        && (is_hyperbolic ? abs(x) > kept_digits<T>()
                          : SymEngine::is_a_sub<SymEngine::TrigFunction>(function) || code == SymEngine::SYMENGINE_ATAN
                              ? ilogb(x) > 3.3 * kept_digits<T>() : false)) {
        lost.term = true;
    }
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
    case SymEngine::SYMENGINE_ACOT:
        return atan2(T(1), x);
    case SymEngine::SYMENGINE_SINH:
        return sinh(x);
    case SymEngine::SYMENGINE_COSH:
        return cosh(x);
    case SymEngine::SYMENGINE_TANH:
        return tanh(x);
    case SymEngine::SYMENGINE_COTH:
        return 1 / tanh(x);
    case SymEngine::SYMENGINE_SECH:
        return 1 / cosh(x);
    case SymEngine::SYMENGINE_CSCH:
        return 1 / sinh(x);
    case SymEngine::SYMENGINE_ASINH:
        return asinh(x);
    case SymEngine::SYMENGINE_ACOSH:
        return x < 1 ? std::numeric_limits<T>::quiet_NaN() : T(acosh(x));
    case SymEngine::SYMENGINE_ATANH:
        return abs(x) < 1 ? T(atanh(x)) : std::numeric_limits<T>::quiet_NaN();
    case SymEngine::SYMENGINE_LOG:
        return log(x);
    case SymEngine::SYMENGINE_ABS:
        return abs(x);
    case SymEngine::SYMENGINE_LAMBERTW:
        return lambert_value<T>(x, false);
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
        std::vector<T> terms;
        for (const auto &arg : node.get_args()) {
            terms.push_back(value_of<T>(*arg, at));
        }
        return sum_of(terms);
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
    if (is_lower_lambert(node)) {
        return lambert_value<T>(value_of<T>(*node.get_args().front(), at), true);
    }
    if (SymEngine::is_a_Complex(node) || SymEngine::eq(node, *SymEngine::I)) {
        throw SymEngine::NotImplementedError("Expression has no real value");
    }
    throw SymEngine::NotImplementedError(node.__str__() + " is not computed to more digits");
}

// tanh(1000) - 1 is 0 to any digits computed. floor(exp(1)) - 2 is 0.
bool is_exactly_zero(const Expr &expr)
{
    SymEngine::map_basic_basic whole;
    for (const auto &part : SymEngine::atoms<SymEngine::Floor, SymEngine::Ceiling>(*expr)) {
        whole[part] = SymEngine::integer(SymEngine::integer_class(value_of<Fine>(*part, nullptr).str(0, std::ios_base::fixed)));
    }
    return SymEngine::eq(*SymEngine::xreplace(expr, whole), *SymEngine::zero);
}

// The two values to those digits, or nothing where they differ or something that may
// matter was lost. What is left out of the last operation does not.
template <class Low, class High>
std::optional<std::string> agreed(const Expr &expr, unsigned digits, bool &is_lost)
{
    const auto value = [&](auto zero) {
        using T = decltype(zero);
        if (!SymEngine::is_a<SymEngine::Add>(*expr)) {
            const T whole = value_of<T>(*expr, nullptr);
            if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*expr) && !SymEngine::is_a_sub<SymEngine::TrigFunction>(*expr)) {
                lost = {};
                value_of<T>(*expr->get_args().front(), nullptr);
            }
            return whole;
        }
        T sum = 0;
        for (const auto &arg : expr->get_args()) {
            sum += value_of<T>(*arg, nullptr);
        }
        return sum;
    };
    lost = {};
    const High fine = value(High(0));
    is_lost = lost.term || (lost.digits && std::is_same_v<High, Fine>);
    if (!boost::multiprecision::isfinite(fine)) {
        throw SymEngine::NotImplementedError("Expression has no real value");
    }
    const auto shown = fine.str(digits);
    if (is_lost || (fine == 0 && !is_exactly_zero(expr)) || value(Low(0)).str(digits) != shown) {
        return std::nullopt;
    }
    return shown;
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
    bool is_lost = false;
    auto shown = agreed<Coarse, Fine>(expr, digits, is_lost);
    if (is_lost) {
        shown = agreed<Coarser, Finer>(expr, digits, is_lost);
    }
    if (!shown) {
        throw SymEngine::NotImplementedError(
            "Expression cannot be computed to " + std::to_string(digits) + " digits"
        );
    }
    return *shown;
}

std::optional<double> rough_value(const Expr &expr)
{
    using Rough = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<30>>;
    try {
        const auto value = static_cast<double>(value_of<Rough>(*expr, nullptr));
        return std::isfinite(value) ? std::optional(value) : std::nullopt;
    } catch (const SymEngine::SymEngineException &) {
        return std::nullopt;
    }
}

std::complex<double> complex_value(const Expr &expr)
{
    SymEngine::map_basic_basic real;
    for (const auto &power : SymEngine::atoms<SymEngine::Pow>(*expr)) {
        if (const auto value = rough_value(power)) {
            real[power] = SymEngine::real_double(*value);
        }
    }
    return SymEngine::eval_complex_double(*SymEngine::subs(expr, real));
}

Expr decimal_of(const Expr &value)
{
    if (is_zero_to_100_digits(value)) {
        return SymEngine::zero;
    }
    const auto precise = rough_value(value);
    const double decimal = precise ? *precise : SymEngine::eval_double(*value);
    // Below it, a double has fewer digits, down to none: 1e-400 is 0.
    if (!std::isfinite(decimal) || std::abs(decimal) < std::numeric_limits<double>::min()) {
        throw SymEngine::NotImplementedError(out_of_range);
    }
    return SymEngine::real_double(decimal);
}

// Cardano's formula goes through complex numbers even when the root is real, so
// what doubles leave of them is improved in the polynomial.
Expr decimal_root(const Expr &poly, const Var &x, const Expr &root)
{
    if (rough_value(root)) {
        return decimal_of(root);
    }
    using Complex = boost::multiprecision::cpp_complex_50;
    const auto start = complex_value(root);
    Complex value(start.real(), start.imag());
    try {
        std::vector<Complex::value_type> coefficients;
        for (const auto &coefficient : coefficients_of(poly, x)) {
            coefficients.emplace_back(value_of<Fine>(*coefficient, nullptr));
        }
        for (int step = 0; step < 60; ++step) {
            Complex height = 0;
            Complex slope = 0;
            for (auto coefficient = coefficients.rbegin(); coefficient != coefficients.rend(); ++coefficient) {
                slope = slope * value + height;
                height = height * value + *coefficient;
            }
            if (abs(slope) == 0) {
                break;
            }
            const Complex change = height / slope;
            value -= change;
            if (abs(change) <= 1e-40 * abs(value)) {
                break;
            }
        }
    } catch (const SymEngine::SymEngineException &) {
    }
    const auto size = 1e-12 * abs(value);
    const auto real = static_cast<double>(value.real());
    const auto imaginary = static_cast<double>(value.imag());
    if (abs(value.imag()) <= size) {
        return SymEngine::real_double(real);
    }
    return SymEngine::complex_double({abs(value.real()) <= size ? 0.0 : real, imaginary});
}

namespace
{

// Two secant steps from a point next to a root, each between two points where f has
// opposite signs. Nothing for a flat root.
std::optional<Fine> root_next_to(const std::function<Fine(const Fine &)> &at, Fine root)
{
    for (const double reach : {1e-10, 1e-18}) {
        const Fine a = root - reach * abs(root);
        const Fine b = root + reach * abs(root);
        const Fine f_a = at(a);
        const Fine f_b = at(b);
        if (!(f_a * f_b < 0)) {
            return std::nullopt;
        }
        root = a - f_a * (b - a) / (f_b - f_a);
    }
    return root;
}

std::optional<Fine> root_between(const std::function<Fine(const Fine &)> &at, Fine a, Fine b)
{
    Fine f_a = at(a);
    Fine f_b = at(b);
    if (!boost::multiprecision::isfinite(f_a) || !boost::multiprecision::isfinite(f_b) || f_a == 0 || f_b == 0
        || (f_a < 0) == (f_b < 0)) {
        return std::nullopt;
    }
    if (a < 0 && 0 < b && abs(at(Fine(0))) < 1e-100 * abs(f_b - f_a)) {
        return Fine(0);
    }
    for (int step = 0; step < 200 && b - a > 1e-25 * (abs(a) + abs(b)); ++step) {
        if (step == 20) {
            if (const auto near = root_next_to(at, a - f_a * (b - a) / (f_b - f_a))) {
                return near;
            }
        }
        const Fine mid = (a + b) / 2;
        const Fine f_mid = at(mid);
        if (!boost::multiprecision::isfinite(f_mid)) {
            return std::nullopt;
        }
        if (f_mid == 0) {
            return mid;
        }
        if ((f_mid < 0) == (f_a < 0)) {
            a = mid;
            f_a = f_mid;
        } else {
            b = mid;
            f_b = f_mid;
        }
    }
    return Fine((a + b) / 2);
}

// Across a pole or a jump f changes sign without getting smaller next to it.
bool jumps_at(const std::function<Fine(const Fine &)> &at, const Fine &point)
{
    const auto height = [&](const Fine &distance) {
        return Fine(abs(at(point - distance * abs(point))) + abs(at(point + distance * abs(point))));
    };
    return point != 0 && 2 * height(Fine("1e-24")) > height(Fine("1e-14"));
}

// Between two turning points a polynomial is 0 at most once, and at one of
// them only where it touches the axis. `p` is indexed by power.
std::vector<Fine> zeros_of(const std::vector<Fine> &p)
{
    if (p.size() < 2) {
        return {};
    }
    const Fine tiny("1e-70");
    const auto at = [&](const Fine &point) {
        Fine value = 0;
        Fine size = 0;
        for (auto i = p.size(); i-- > 0;) {
            value = value * point + p[i];
            size = size * abs(point) + abs(p[i]);
        }
        return abs(value) < tiny * size ? Fine(0) : value;
    };
    // Newton's method takes a simple zero from the 70 digits of the bisection to
    // the 150 there are: the sixth root of an error of 1e-70 is not small.
    const auto polished = [&](Fine zero, int steps) {
        for (int step = 0; step < steps; ++step) {
            Fine value = 0;
            Fine slope = 0;
            for (auto i = p.size(); i-- > 0;) {
                slope = slope * zero + value;
                value = value * zero + p[i];
            }
            const Fine change = slope == 0 ? Fine(0) : Fine(value / slope);
            if (steps == 3 && abs(change) > Fine("1e-50") * (1 + abs(zero))) {
                break;
            }
            zero -= change;
        }
        return zero;
    };
    std::vector<Fine> slope;
    Fine bound = 1;
    for (std::size_t i = 1; i < p.size(); ++i) {
        slope.push_back(p[i] * i);
        bound = std::max(bound, Fine(1 + abs(p[i - 1] / p.back())));
    }
    auto points = zeros_of(slope);
    points.push_back(bound);

    std::vector<Fine> zeros;
    Fine from = -bound;
    Fine f_from = at(from);
    for (const auto &to : points) {
        const Fine f_to = at(to);
        if (f_to == 0) {
            zeros.push_back(to);
        } else if (f_from != 0 && (f_from < 0) != (f_to < 0)) {
            Fine a = from;
            Fine b = to;
            const Fine margin = Fine("1e-55") * bound;
            for (int step = 1; b - a > tiny * bound; ++step) {
                const Fine mid = (a + b) / 2;
                ((at(mid) < 0) == (f_from < 0) ? a : b) = mid;
                if (step % 16 != 0) {
                    continue;
                }
                const Fine near = polished(mid, 6);
                if (a < near - margin && near + margin < b && at(near - margin) * f_from > 0 && at(near + margin) * f_from < 0) {
                    a = b = near;
                }
            }
            zeros.push_back(polished((a + b) / 2, 3));
        }
        from = to;
        f_from = f_to;
    }
    return zeros;
}

std::function<Fine(const Fine &)> evaluator(const Expr &f, const Var &x)
{
    return [&f, &x](const Fine &point) {
        const Substitution<Fine> substitution{*x, point};
        return value_of<Fine>(*f, &substitution);
    };
}

double double_at(const Expr &f, const Var &x, double point)
{
    try {
        return SymEngine::eval_double(*SymEngine::subs(f, {{x, SymEngine::real_double(point)}}));
    } catch (const SymEngine::SymEngineException &) {
        return std::numeric_limits<double>::quiet_NaN();
    }
}

// Whether something typed has no value at a root, which is known up to `error`
// times its size: what is 0 there is much less than right next to it, and that
// makes (x**2 - 1)/(x - 1) = 2 have a hole at 1 and not a root. With a function
// known only in doubles the search stops short of the hole, so a denominator that
// changes sign within the same step counts too.
bool is_outside(const TypedDomain &domain, const Var &x, const Fine &root, double error, double lo, double hi)
{
    const Fine away = 1e5 * error * (root == 0 ? Fine(hi) - lo : Fine(abs(root)));
    const auto any = [&](const std::vector<Expr> &expressions, const auto &fails) {
        return std::any_of(expressions.begin(), expressions.end(), [&](const auto &each) {
            const auto at = [&](const Fine &point) {
                try {
                    return evaluator(each, x)(point);
                } catch (const SymEngine::SymEngineException &) {
                    return Fine(double_at(each, x, static_cast<double>(point)));
                }
            };
            const Fine before = at(root - away);
            const Fine after = at(root + away);
            // Rounding may leave sqrt(x**2 - 2) next to its first value, which is not a
            // number, and x**x next to -2, where it is 1/4.
            Fine value = at(root);
            for (const Fine &other : {Fine(root - away / 1e4), Fine(root + away / 1e4), Fine(root.str(15))}) {
                value = boost::multiprecision::isnan(value) ? at(other) : value;
            }
            const Fine beside = boost::multiprecision::isnan(before) || abs(after) < abs(before) ? after : before;
            return fails(value, value == 0 || abs(value) < abs(beside) / 10, at);
        });
    };
    const auto is_zero_or_unreal = [](const Fine &value, bool is_zero, const auto &) {
        return is_zero || boost::multiprecision::isnan(value);
    };
    return any(domain.denominators, [&](const Fine &, bool is_zero, const auto &at) { return is_zero || at(lo) * at(hi) < 0; })
        || any(domain.poles, is_zero_or_unreal)
        || any(domain.others, is_zero_or_unreal)
        || any(domain.logarithms, [](const Fine &value, bool is_zero, const auto &) { return is_zero || value <= 0; })
        || any(domain.radicands, [](const Fine &value, bool is_zero, const auto &) { return !is_zero && value < -1e-100; });
}

} // namespace

// In doubles, x - sin(x) near its root 0 or the expanded (x - 1)**5 near 1
// is rounding noise, and bisection lands anywhere in that noise. At 150
// digits the noise is far below the 15 digits written.
std::optional<std::string> polished_root(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double root,
    double lo,
    double hi
)
{
    try {
        const auto at = evaluator(f, x);
        const auto near = root_next_to(at, Fine(root));
        if (const auto found = near ? near : root_between(at, Fine(lo), Fine(hi))) {
            return (!near && jumps_at(at, *found)) || is_outside(domain, x, *found, 1e-25, lo, hi)
                ? std::nullopt : std::optional(double_style(found->str(15)));
        }
    } catch (const SymEngine::SymEngineException &) {
    }
    return is_outside(domain, x, Fine(root), 1e-15, lo, hi)
        ? std::nullopt : std::optional(str(SymEngine::real_double(root)));
}

std::optional<std::string> root_at_edge(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double edge,
    double outside,
    double reach
)
{
    try {
        const auto at = evaluator(f, x);
        const Fine away = outside < edge ? -Fine(reach) : Fine(reach);
        Fine out = edge + away;
        Fine in = edge - away;
        if (boost::multiprecision::isfinite(at(out)) || !boost::multiprecision::isfinite(at(in))) {
            return std::nullopt;
        }
        const auto value_within = [&](const Fine &distance) {
            while (abs(in - out) > distance) {
                const Fine middle = (in + out) / 2;
                (boost::multiprecision::isfinite(at(middle)) ? in : out) = middle;
            }
            return Fine(abs(at(in)));
        };
        const Fine before = value_within(1e-30 * Fine(reach));
        const Fine stop = in;
        const Fine after = value_within(1e-60 * Fine(reach));
        const bool is_on_it = after == 0 && in == stop;
        const Fine root = abs(in) < 1e-50 * Fine(reach) ? Fine(0) : in;
        if (!(is_on_it || after < before / 100) || is_outside(domain, x, root, 1e-25, edge - reach, edge + reach)) {
            return std::nullopt;
        }
        return double_style(root.str(15));
    } catch (const SymEngine::SymEngineException &) {
        return std::nullopt;
    }
}

bool is_lower_lambert(const SymEngine::Basic &node)
{
    return SymEngine::is_a<SymEngine::FunctionSymbol>(node) && node.get_args().size() == 2
        && SymEngine::down_cast<const SymEngine::FunctionSymbol &>(node).get_name() == "lambertw"
        && SymEngine::eq(*node.get_args().back(), *SymEngine::minus_one);
}

double lambert_value(double z, bool is_lower)
{
    return lambert_value<double>(z, is_lower);
}

std::optional<double> precise_value_at(const Expr &f, const Var &x, double point)
{
    try {
        const Fine value = evaluator(f, x)(Fine(point));
        const Fine size = abs(value);
        if (value == 0 || !boost::multiprecision::isfinite(value)) {
            return static_cast<double>(value);
        }
        // exp(-1000) is not 0, which would be a root.
        using Limits = std::numeric_limits<double>;
        const Fine held = std::clamp(size, Fine((Limits::min)()), Fine((Limits::max)()));
        return static_cast<double>(value < 0 ? Fine(-held) : held);
    } catch (const SymEngine::SymEngineException &) {
        return std::nullopt;
    }
}

// Between two points where f has the same sign, walks to where it is closest
// to 0. It either gets there, as (x - 1)**2 does, or goes past it, and then
// there is a root on each side. A curve that only comes close, such as
// (x - 1)**2 + 1e-12, has none, which doubles could not tell apart.
std::vector<std::string> roots_in_dip(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double lo,
    double middle,
    double hi
)
{
    try {
        const auto at = evaluator(f, x);
        const Fine f_a = at(Fine(lo));
        const Fine f_b = at(Fine(hi));
        const bool is_below = f_a < 0 || f_b < 0;
        const auto size = [](const Fine &value) { return boost::multiprecision::isfinite(value) ? Fine(abs(value)) : Fine(0); };
        const Fine scale = std::max(size(f_a), size(f_b));
        std::optional<Fine> past;
        const auto height = [&](const Fine &point) {
            if (past || point < lo) {
                return scale;
            }
            const Fine value = is_below ? Fine(-at(point)) : at(point);
            if (value < -1e-60 * scale) {
                past = point;
            }
            return boost::multiprecision::isfinite(value) ? value : scale;
        };
        // The search tries hi and then the point at 0.618 of the way to it, which
        // is the middle one from this start: any other may be past a pole.
        const Fine start = lo < middle && middle < hi ? hi - (Fine(hi) - middle) * 2.618 : Fine(lo);
        constexpr int bits = 90;
        const auto [closest, lowest] = boost::math::tools::brent_find_minima(height, start, Fine(hi), bits);
        if (past) {
            std::vector<std::string> roots;
            for (const auto &[from, to] : {std::pair(Fine(lo), *past), std::pair(*past, Fine(hi))}) {
                const auto root = root_between(at, from, to);
                if (root && !jumps_at(at, *root) && !is_outside(domain, x, *root, 1e-25, lo, hi)) {
                    roots.push_back(double_style(root->str(15)));
                }
            }
            return roots;
        }
        const bool is_zero = lo <= 0 && 0 <= hi && abs(closest) < 1e-20 * (Fine(hi) - lo);
        if (is_outside(domain, x, is_zero ? Fine(0) : closest, 1e-25, lo, hi)) {
            return {};
        }
        const auto shown = is_zero ? std::string("0.0") : double_style(closest.str(15));
        const Fine here = abs(at(Fine(shown)));
        const auto beside = [&, closest = closest](double reach) {
            const Fine away = reach * (Fine(hi) - lo);
            return std::pair(Fine(abs(at(closest - away))), Fine(abs(at(closest + away))));
        };
        // f may be not a number on one side, as sqrt(x) is, and that is no reason to
        // leave the root out.
        const auto [just_before, just_after] = beside(1e-20);
        if (here == 0 && just_before != 0 && just_after != 0) {
            return {shown};
        }
        const auto [before, after] = beside(1e-4);
        const bool stays_away = lowest >= 1e-16 * scale || lowest > 1e-16 * before || lowest > 1e-16 * after;
        const bool jumps = before > 1e4 * after || after > 1e4 * before || here > before + after;
        return stays_away || jumps ? std::vector<std::string>{} : std::vector{shown};
    } catch (const SymEngine::SymEngineException &) {
        return {};
    }
}

namespace
{

std::vector<Fine> zeros_of_polynomial(const Expr &poly, const Var &x)
{
    std::vector<Fine> coefficients;
    for (const auto &each : coefficients_of(poly, x)) {
        coefficients.push_back(evaluator(each, x)(Fine(0)));
    }
    return zeros_of(coefficients);
}

} // namespace

Expr fraction_from(const std::string &decimal)
{
    const auto e = decimal.find_first_of("eE");
    auto digits = decimal.substr(0, e);
    long exponent = e == std::string::npos ? 0 : std::stol(decimal.substr(e + 1));
    const auto point = digits.find('.');
    if (point != std::string::npos) {
        exponent -= static_cast<long>(digits.size() - point - 1);
        digits.erase(point, 1);
    }
    // Boost reads a whole number that starts with 0 in base 8.
    const std::size_t sign = digits[0] == '-';
    digits.erase(sign, std::min(digits.find_first_not_of('0', sign), digits.size() - 1) - sign);
    return SymEngine::mul(
        SymEngine::integer(SymEngine::integer_class(digits)),
        SymEngine::pow(SymEngine::integer(10), SymEngine::integer(exponent))
    );
}

namespace
{

// Rounding may leave the radicand of sqrt(sin(x)) below 0 at pi, and then the
// root is real only right next to it.
struct Neighborhood
{
    Fine center;
    std::vector<Fine> margins;
    Fine tolerance;
};

bool has_decimals(const Expr &f, const Expr &point)
{
    return !SymEngine::atoms<SymEngine::RealDouble>(*SymEngine::add(f, point)).empty();
}

Neighborhood around(const Expr &f, const Var &x, const Expr &point, bool rounded)
{
    const Fine center = evaluator(point, x)(Fine(0));
    if (rounded) {
        return {center, {Fine("1e-130"), Fine("1e-60")}, Fine("1e-12")};
    }
    if (!has_decimals(f, point)) {
        return {center, {Fine("1e-140")}, Fine("1e-15")};
    }
    return {center, {Fine("1e-12")}, Fine("1e-5")};
}

std::optional<Fine> value_near(const Expr &f, const Var &x, const Neighborhood &place)
{
    try {
        const auto at = evaluator(f, x);
        std::vector<Fine> points{place.center};
        for (const auto &margin : place.margins) {
            points.push_back(place.center + margin);
            points.push_back(place.center - margin);
        }
        for (const auto &point : points) {
            const Fine value = at(point);
            if (!boost::multiprecision::isnan(value)) {
                return value;
            }
        }
    } catch (const SymEngine::SymEngineException &) {
    }
    return std::nullopt;
}

} // namespace

std::vector<Expr> decimal_roots(const Expr &poly, const Var &x)
{
    std::vector<Expr> roots;
    for (const auto &zero : zeros_of_polynomial(poly, x)) {
        roots.push_back(SymEngine::real_double(static_cast<double>(zero)));
    }
    return roots;
}

std::vector<Expr> precise_roots(const Expr &poly, const Var &x)
{
    std::vector<Expr> roots;
    for (const auto &zero : zeros_of_polynomial(poly, x)) {
        roots.push_back(fraction_from(zero.str(145, std::ios_base::scientific)));
    }
    return roots;
}

Expr typed_fraction(double value)
{
    char text[40];
    std::snprintf(text, sizeof text, "%.14e", value);
    if (std::strtod(text, nullptr) != value) {
        std::snprintf(text, sizeof text, "%.16e", value);
    }
    return fraction_from(text);
}

// "0.5*x = 1.2" as "(1/2)*x = (6/5)". A decimal with its letter is a single
// factor, so 1/2.5x is 1/((5/2)*x), except that a power only takes the letter.
std::string decimals_as_fractions(const std::string &text)
{
    static const std::regex decimal(
        R"(((?:\b\d+\.\d*|\.\d+)(?:[eE][+-]?\d+)?|\b\d+[eE][+-]?\d+)([A-Za-z_]\w*)?(\s*(?:\*\*|\^))?)"
    );
    std::string out;
    auto from = text.begin();
    for (std::sregex_iterator match(text.begin(), text.end(), decimal), end; match != end; ++match) {
        const auto letter = (*match)[2].str();
        const auto power = (*match)[3].str();
        out.append(from, (*match)[0].first);
        from = (*match)[0].second;
        const double value = std::strtod((*match)[1].str().c_str(), nullptr);
        const bool is_zero = (*match)[1].str().find_first_of("123456789") >= (*match)[1].str().find_first_of("eE");
        if (!std::isfinite(value) || (!is_zero && std::abs(value) < std::numeric_limits<double>::min())) {
            throw SymEngine::NotImplementedError(out_of_range);
        }
        const auto fraction = "(" + str(typed_fraction(value)) + ")";
        const auto last = out.find_last_not_of(' ');
        if (letter.empty()) {
            out += fraction + power;
        } else if (power.empty()) {
            out += "(" + fraction + "*" + letter + ")";
        } else if (last == std::string::npos || std::string("/*^").find(out[last]) == std::string::npos) {
            out += fraction + "*" + letter + power;
        } else {
            out += match->str();
        }
    }
    return out.append(from, text.end());
}

Expr typed_exponent(const Expr &exponent)
{
    return SymEngine::is_a<SymEngine::RealDouble>(*exponent)
        ? typed_fraction(SymEngine::down_cast<const SymEngine::RealDouble &>(*exponent).as_double()) : exponent;
}

std::optional<bool> is_expansion(const Expr &f, const Expr &sum, const Var &x, int order, int lost)
{
    constexpr int known_digits = 145;
    constexpr int spent_digits = 110;
    const int digits = std::min(spent_digits / (order + lost + 1) - 1, 12);
    if (digits < 1) {
        return std::nullopt;
    }
    const auto at = evaluator(f, x);
    const auto sum_at = evaluator(sum, x);
    int real_sides = 0;
    bool agrees = true;
    try {
        for (const int side : {1, -1}) {
            const auto gap = [&](int zeros, Fine &noise) {
                const Fine h = pow(Fine(10), -zeros);
                const Fine value = at(side * h);
                const Fine size = pow(h, order);
                noise = abs(value) * pow(Fine(10), zeros * lost - known_digits) / size;
                return Fine(abs(value - sum_at(side * h)) / size);
            };
            Fine noise;
            const Fine far = gap(digits, noise);
            const Fine near = gap(digits + 1, noise);
            real_sides += boost::multiprecision::isnan(far) || boost::multiprecision::isnan(near) ? 0 : 1;
            agrees = agrees && boost::multiprecision::isfinite(near) && near <= 2 * far + noise;
        }
    } catch (const SymEngine::SymEngineException &) {
        return std::nullopt;
    }
    return real_sides == 0 ? std::nullopt : std::optional(agrees);
}

void check_digits(const Expr &f)
{
    constexpr std::size_t limit = 100;
    for (const auto &each : SymEngine::atoms<SymEngine::Integer, SymEngine::Rational>(*f)) {
        if (each->__str__().size() > limit) {
            throw SymEngine::NotImplementedError("a number has too many digits to check the result");
        }
    }
}

bool hides_small_term(const Expr &f, const Var &x, const Expr &point)
{
    if (!SymEngine::is_a<SymEngine::Add>(*f)) {
        return false;
    }
    try {
        Fine largest = 0;
        Fine smallest = std::numeric_limits<Fine>::infinity();
        for (const auto &term : f->get_args()) {
            const Fine size = abs(value_of<Fine>(*SymEngine::subs(term, {{x, point}}), nullptr));
            if (size > 0) {
                largest = std::max(largest, size);
                smallest = std::min(smallest, size);
            }
        }
        return smallest < largest * Fine("1e-100");
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

namespace
{

// 0 when the digits left at two precisions are different, or not a number,
// because then they are what rounding leaves of a 0. exp(-400) has the same
// ones in both.
int sign_of(const Coarse &coarse, const Fine &fine)
{
    if (fine == 0 || !(abs(Fine(coarse) - fine) <= abs(fine) / 1000)) {
        return 0;
    }
    return fine < 0 ? -1 : 1;
}

template <class T>
T value_at(const Expr &f, const Var &x, const Expr &point)
{
    const Substitution<T> unused{*x, T(0)};
    const Substitution<T> substitution{*x, value_of<T>(*point, &unused)};
    return value_of<T>(*f, &substitution);
}

// 0 when only rounding is left of f, null when it is not a number at the point.
std::optional<int> exact_sign_at(const Expr &f, const Var &x, const Expr &point)
{
    try {
        const auto coarse = value_at<Coarse>(f, x, point);
        const auto fine = value_at<Fine>(f, x, point);
        if (!boost::multiprecision::isnan(coarse) && !boost::multiprecision::isnan(fine)) {
            return sign_of(coarse, fine);
        }
    } catch (const SymEngine::SymEngineException &) {
    }
    return std::nullopt;
}

} // namespace

bool is_zero_at(const Expr &f, const Var &x, const Expr &point, bool rounded)
{
    const auto place = around(f, x, point, rounded);
    const auto sign = rounded || has_decimals(f, point) ? std::nullopt : exact_sign_at(f, x, point);
    if (sign) {
        return *sign == 0;
    }
    const auto value = value_near(f, x, place);
    return value && abs(*value) < place.tolerance;
}

namespace
{

// The sign of f at a point, or nothing when it is not real there.
std::optional<int> sign_at(const Expr &f, const Var &x, const Expr &point, bool rounded)
{
    const auto place = around(f, x, point, rounded);
    const auto value = value_near(f, x, place);
    if (!value) {
        return std::nullopt;
    }
    if (rounded) {
        return abs(*value) < Fine("1e-30") ? 0 : *value < 0 ? -1 : 1;
    }
    if (has_decimals(f, point)) {
        return *value > 0 ? 1 : *value < -place.margins.front() ? -1 : 0;
    }
    if (const auto sign = exact_sign_at(f, x, point)) {
        return sign;
    }
    return abs(*value) < place.tolerance ? 0 : *value < 0 ? -1 : 1;
}

} // namespace

bool is_defined_at(const TypedDomain &domain, const Var &x, const Expr &point, bool rounded)
{
    const auto holds = [&](const std::vector<Expr> &expressions, const auto &allowed) {
        return std::all_of(expressions.begin(), expressions.end(), [&](const auto &each) {
            if (!SymEngine::has_symbol(*each, *x)) {
                return true;
            }
            const auto sign = sign_at(each, x, point, rounded);
            return sign && allowed(*sign);
        });
    };
    return holds(domain.denominators, [](int sign) { return sign != 0; })
        && holds(domain.poles, [](int sign) { return sign != 0; })
        && holds(domain.others, [](int sign) { return sign != 0; })
        && holds(domain.radicands, [](int sign) { return sign >= 0; })
        && holds(domain.logarithms, [](int sign) { return sign > 0; });
}

std::optional<int> sign_near(const Expr &f, const Var &x, const RealPoint &point, bool singular)
{
    try {
        const auto coarse = value_at<Coarse>(f, x, point.value);
        const auto fine = value_at<Fine>(f, x, point.value);
        if (!point.rounded && !boost::multiprecision::isnan(coarse) && !boost::multiprecision::isnan(fine)) {
            return sign_of(coarse, fine);
        }
        const auto value = value_near(f, x, around(f, x, point.value, true));
        if (!value) {
            return std::nullopt;
        }
        return abs(*value) < Fine(singular ? "1e-30" : "1e-100") ? 0 : *value < 0 ? -1 : 1;
    } catch (const SymEngine::SymEngineException &) {
        return std::nullopt;
    }
}

namespace
{

// Newton's method, which doubles the digits each time, so the first steps and
// the slope need only half of them. Nothing when it leaves the interval or does
// not settle.
std::optional<Fine> newton(
    const Expr &f,
    const Expr &slope,
    const Var &x,
    Fine zero,
    const Fine &a,
    const Fine &b,
    const Fine &enough
)
{
    using Half = boost::multiprecision::number<boost::multiprecision::cpp_bin_float<75>>;
    const auto at = evaluator(f, x);
    const auto roughly = [&](const Expr &expr) {
        const Substitution<Half> substitution{*x, Half(zero)};
        return Fine(value_of<Half>(*expr, &substitution));
    };
    for (int step = 0; step < 12; ++step) {
        const Fine change = (step < 3 ? roughly(f) : at(zero)) / roughly(slope);
        zero -= change;
        if (!(zero > a && zero < b)) {
            return std::nullopt;
        }
        if (step >= 3 && abs(change) < enough) {
            return zero;
        }
    }
    return std::nullopt;
}

} // namespace

Expr precise_zero(const Expr &f, const Expr &slope, const Var &x, const Expr &from, const Expr &to, bool rises)
{
    const auto at = evaluator(f, x);
    const auto roughly_at = compiled_function(f, x, [&](double point) { return double_at(f, x, point); });
    Fine a = evaluator(from, x)(Fine(0));
    Fine b = evaluator(to, x)(Fine(0));
    const Fine enough = Fine("1e-142") * (1 + abs(a) + abs(b));
    double low = static_cast<double>(a);
    double high = static_cast<double>(b);
    for (int step = 0; step < 60; ++step) {
        const double middle = low + (high - low) / 2;
        const double value = roughly_at(middle);
        if (std::isnan(value)) {
            break;
        }
        ((value < 0) == rises ? low : high) = middle;
    }
    auto zero = newton(f, slope, x, Fine(low + (high - low) / 2), a, b, enough);
    for (int step = 1; !zero && b - a > enough; ++step) {
        const Fine middle = (a + b) / 2;
        const Fine value = at(middle);
        if (value == 0) {
            zero = middle;
            break;
        }
        ((value < 0) == rises ? a : b) = middle;
        if (step % 40 == 0) {
            zero = newton(f, slope, x, (a + b) / 2, a, b, enough);
        }
    }
    return fraction_from((zero ? *zero : Fine((a + b) / 2)).str(145, std::ios_base::scientific));
}

namespace
{

// The solution of a*x**2 + b*x + c = 0 with small whole numbers that has the
// same digits, or null.
Expr small_algebraic(const Fine &value)
{
    constexpr int largest = 100;
    const double v = static_cast<double>(value);
    if (!(std::abs(v) < 1e4)) {
        return Expr();
    }
    for (int a = 0; a <= largest; ++a) {
        for (int b = a == 0 ? 1 : -largest; b <= largest; ++b) {
            const double c = -(a * v * v + b * v);
            const double whole = std::round(c);
            if (std::abs(c - whole) > 1e-13 * (1 + a * v * v + std::abs(b * v))
                || abs(Fine((a * value + b) * value + whole)) > Fine("1e-100")) {
                continue;
            }
            if (a == 0) {
                return SymEngine::div(whole_number(-whole), SymEngine::integer(b));
            }
            const auto root = SymEngine::sqrt(whole_number(1.0 * b * b - 4.0 * a * whole));
            const bool is_upper = 2 * a * value + b > 0;
            return in_school_form(SymEngine::expand(SymEngine::div(
                SymEngine::add(SymEngine::integer(-b), is_upper ? root : SymEngine::neg(root)), SymEngine::integer(2 * a)
            )));
        }
    }
    return Expr();
}

} // namespace

Expr exact_form(const Expr &precise)
{
    const auto value = value_of<Fine>(*precise, nullptr);
    if (abs(value) < Fine("1e-100")) {
        return SymEngine::zero;
    }
    if (const auto plain = small_algebraic(value); !plain.is_null()) {
        return plain;
    }
    if (const auto turns = small_algebraic(value / constant_value<Fine>(*SymEngine::pi)); !turns.is_null()) {
        return SymEngine::mul(turns, SymEngine::pi);
    }
    if (const auto power = abs(value) < 10 ? small_algebraic(exp(value)) : Expr(); !power.is_null()) {
        return in_school_form(SymEngine::log(power));
    }
    if (const auto exponent = value > 0 ? small_algebraic(log(value)) : Expr(); !exponent.is_null()) {
        return SymEngine::exp(exponent);
    }
    return Expr();
}

// The cube root of a 0 that rounding leaves at 1e-150 is 1e-50.
bool is_zero_to_100_digits(const Expr &value)
{
    try {
        const auto fine = value_of<Fine>(*value, nullptr);
        return abs(fine) < Fine("1e-20") && sign_of(value_of<Coarse>(*value, nullptr), fine) == 0;
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

} // namespace mathsdk
