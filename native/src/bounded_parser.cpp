// SymEngine works powers out while it parses, and 9**(9**9) never ends. It also
// reads 010 in base 8, and 0.1 as a double, which leaves 5.55e-17 in
// 0.1 + 0.2 - 0.3. This is its own parser without that; CMakeLists.txt leaves
// the original out.
#include "steps.h"

#include <symengine/complex_double.h>
#include <symengine/logic.h>
#include <symengine/ntheory_funcs.h>
#include <symengine/parser/parser.h>
#include <symengine/parser/tokenizer.h>
#include <symengine/pow.h>
#include <symengine/real_double.h>
#include <symengine/real_mpfr.h>
#include <symengine/utilities/stream_fmt.h>
#include <fast_float/fast_float.h>

#include <cctype>
#include <cmath>
#include <type_traits>

namespace SymEngine
{

static RCP<const Number> exact_value(const Number &number);
static RCP<const Number> decimal(const RCP<const Number> &exact);

static RCP<const Number> exact_power(const Number &base, const Number &exponent);

// Longer fractions are dropped and only the double is left.
constexpr std::size_t max_length = 600;

// SymEngine takes it for a double, but its arithmetic is the one of the
// fraction that was typed.
template <class Double>
class Decimal : public Double
{
public:
    template <class Value>
    Decimal(Value value, const RCP<const Number> &exact) : Double(value), exact(exact) {}

    const RCP<const Number> exact;

    RCP<const Number> add(const Number &other) const override
    {
        const auto typed = exact_value(other);
        return typed.is_null() ? Double::add(other) : decimal(exact->add(*typed));
    }
    RCP<const Number> sub(const Number &other) const override
    {
        const auto typed = exact_value(other);
        return typed.is_null() ? Double::sub(other) : decimal(exact->sub(*typed));
    }
    RCP<const Number> rsub(const Number &other) const override
    {
        const auto typed = exact_value(other);
        return typed.is_null() ? Double::rsub(other) : decimal(typed->sub(*exact));
    }
    RCP<const Number> mul(const Number &other) const override
    {
        const auto typed = exact_value(other);
        return typed.is_null() ? Double::mul(other) : decimal(exact->mul(*typed));
    }
    RCP<const Number> div(const Number &other) const override
    {
        const auto typed = exact_value(other);
        return typed.is_null() || typed->is_zero() ? Double::div(other) : decimal(exact->div(*typed));
    }
    RCP<const Number> rdiv(const Number &other) const override
    {
        const auto typed = exact_value(other);
        return typed.is_null() || exact->is_zero() ? Double::rdiv(other) : decimal(typed->div(*exact));
    }
    RCP<const Number> pow(const Number &other) const override
    {
        const auto typed = exact_value(other);
        const auto power = typed.is_null() ? typed : exact_power(*exact, *typed);
        return power.is_null() ? Double::pow(other) : power;
    }
    RCP<const Number> rpow(const Number &other) const override
    {
        const auto typed = exact_value(other);
        const auto power = typed.is_null() ? typed : exact_power(*typed, *exact);
        return power.is_null() ? Double::rpow(other) : power;
    }
};

static RCP<const Number> exact_value(const Number &number)
{
    if (const auto *real = dynamic_cast<const Decimal<RealDouble> *>(&number)) {
        return real->exact;
    }
    if (const auto *complex = dynamic_cast<const Decimal<ComplexDouble> *>(&number)) {
        return complex->exact;
    }
    return number.is_exact() && (is_a_Complex(number) || is_a<Integer>(number) || is_a<Rational>(number))
        ? rcp_static_cast<const Number>(number.rcp_from_this())
        : RCP<const Number>();
}

static std::size_t length(const Number &exact)
{
    return exact.__str__().size();
}

static double rounded(const RCP<const Number> &exact)
{
    return is_a<Integer>(*exact) ? mp_get_d(down_cast<const Integer &>(*exact).as_integer_class())
                                 : mp_get_d(down_cast<const Rational &>(*exact).as_rational_class());
}

// 1e-400 is 0 in a double, and 1/1e-400 is not a division by zero.
static void check_double(double value)
{
    if (value == 0 || !std::isfinite(value)) {
        throw NotImplementedError("a decimal is too small or too large for a double");
    }
}

static RCP<const Number> decimal(const RCP<const Number> &exact)
{
    if (exact->is_zero()) {
        return exact;
    }
    if (is_a<Complex>(*exact)) {
        const auto &complex = down_cast<const Complex &>(*exact);
        const std::complex<double> value(rounded(complex.real_part()), rounded(complex.imaginary_part()));
        if (length(*exact) > max_length) {
            return complex_double(value);
        }
        return make_rcp<const Decimal<ComplexDouble>>(value, exact);
    }
    const auto value = rounded(exact);
    check_double(value);
    if (length(*exact) > max_length) {
        return real_double(value);
    }
    return make_rcp<const Decimal<RealDouble>>(value, exact);
}

// (-8.0)**(1/3) is -2.0, as substitute_real does with whole numbers, and
// (-4.0)**(1/2) is 2.0*I without what a double leaves in the real part.
static RCP<const Number> negative_power(double base, const Rational &exponent)
{
    const auto index = exponent.get_den()->as_integer_class();
    const auto times = exponent.get_num();
    const RCP<const Number> size = real_double(std::pow(-base, mp_get_d(exponent.as_rational_class())));
    if (index % 2 != 0) {
        return times->as_integer_class() % 2 == 0 ? size : size->mul(*minus_one);
    }
    return index == 2 ? size->mul(down_cast<const Number &>(*pow(I, times))) : real_double(base)->pow(exponent);
}

static RCP<const Number> exact_power(const Number &base, const Number &exponent)
{
    if (is_a<Integer>(exponent) && !base.is_zero()) {
        const auto times = std::abs(mp_get_d(down_cast<const Integer &>(exponent).as_integer_class()));
        if (times * static_cast<double>(length(base)) <= 1e5) {
            return decimal(base.pow(exponent));
        }
    }
    if (is_a<Rational>(exponent) && !is_a<Complex>(base) && base.is_negative()) {
        return negative_power(rounded(rcp_static_cast<const Number>(base.rcp_from_this())), down_cast<const Rational &>(exponent));
    }
    return RCP<const Number>();
}

static RCP<const Number> typed_decimal(const std::string &text, double value)
{
    if (text.substr(0, text.find_first_of("eE")).find_first_of("123456789") == std::string::npos) {
        return zero;
    }
    check_double(value);
    if (text.size() > max_length) {
        return real_double(value);
    }
    return make_rcp<const Decimal<RealDouble>>(value, rcp_static_cast<const Number>(mathsdk::fraction_from(text)));
}

static RCP<const Basic> bounded_pow(const RCP<const Basic> &base, const RCP<const Basic> &exponent)
{
    mathsdk::check_power(base, exponent);
    if (const auto unit = mathsdk::power_of_unit(base, exponent); !unit.is_null()) {
        return unit;
    }
    if (is_a<RealDouble>(*base) && down_cast<const RealDouble &>(*base).is_negative() && is_a<Rational>(*exponent)) {
        return negative_power(down_cast<const RealDouble &>(*base).as_double(), down_cast<const Rational &>(*exponent));
    }
    return pow(base, exponent);
}

// The parser takes what is next to |, & and ~ for a condition, also the 3 in 3|x|.
template <class To, class From>
static RCP<To> parsed_cast(const RCP<From> &value)
{
    if (std::is_same_v<To, const Boolean> && !is_a_sub<Boolean>(*value)) {
        throw ParseError("|, & and ~ are only between conditions: an absolute value is abs(x)");
    }
    return rcp_static_cast<To>(value);
}

static std::string without_leading_zeros(const std::string &number)
{
    std::size_t zeros = 0;
    while (zeros + 1 < number.size() && number[zeros] == '0' && std::isdigit(static_cast<unsigned char>(number[zeros + 1]))) {
        ++zeros;
    }
    return number.substr(zeros);
}

} // namespace SymEngine

#define pow bounded_pow
#define real_double(value) typed_decimal(expr, value)
#include <symengine/parser/parser.cpp>
#undef real_double
#define parse_numeric(text) parse_numeric(SymEngine::without_leading_zeros(text))
#define parse_implicit_mul(text) parse_implicit_mul(SymEngine::without_leading_zeros(text))
#define rcp_static_cast parsed_cast
#include <symengine/parser/parser.tab.cc>
