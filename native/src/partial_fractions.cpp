#include "steps.h"

#include <algorithm>
#include <numeric>

#include <symengine/add.h>
#include <symengine/integer.h>
#include <symengine/matrix.h>
#include <symengine/mul.h>
#include <symengine/ntheory.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/visitor.h>

namespace mathsdk
{

namespace
{

using SymEngine::down_cast;
using SymEngine::eq;
using SymEngine::is_a;

bool all_rational(const std::vector<Expr> &values)
{
    return std::all_of(values.begin(), values.end(), [](const Expr &value) {
        return is_a<SymEngine::Integer>(*value) || is_a<SymEngine::Rational>(*value);
    });
}

// What has to be divided out for the coefficients to be integers without a
// common factor and the first one positive.
Expr content_of(const std::vector<Expr> &coefficients)
{
    auto shared = SymEngine::integer(0);
    auto multiple = SymEngine::integer(1);
    for (const auto &coefficient : coefficients) {
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(coefficient, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        shared = SymEngine::gcd(*shared, down_cast<const SymEngine::Integer &>(*numerator));
        multiple = SymEngine::lcm(*multiple, down_cast<const SymEngine::Integer &>(*denominator));
    }
    const auto content = SymEngine::div(shared, multiple);
    const auto &leading = down_cast<const SymEngine::Number &>(*coefficients.back());
    return leading.is_negative() ? SymEngine::neg(content) : content;
}

// Kronecker's method for a polynomial with integer coefficients and no
// rational root: the leading coefficient of a factor a*x**2 + b*x + c, and
// its value at any integer, divide those of the polynomial.
Expr quadratic_factor(const Expr &poly, const std::vector<Expr> &coefficients, const Var &x)
{
    long long leading = 0;
    long long constant = 0;
    // With small_integer below 10**9, 2**31 times that still fits.
    if (coefficients.size() > 31) {
        return Expr();
    }
    const long long points[] = {1, -1, 2, -2};
    long long at[] = {0, 0, 0, 0};
    std::vector<long long> numbers;
    for (auto power = coefficients.size(); power-- > 0;) {
        if (!small_integer(coefficients[power], constant)) {
            return Expr();
        }
        leading = power + 1 == coefficients.size() ? constant : leading;
        numbers.push_back(constant);
        for (int i = 0; i < 4; ++i) {
            at[i] = at[i] * points[i] + constant;
        }
    }
    // The remainder times a power of `a`, modulo a prime: dividing the polynomials
    // themselves takes a thousand times longer.
    const auto may_divide = [&](long long a, long long b, long long c) {
        for (int i = 1; i < 4; ++i) {
            const auto value = (a * points[i] + b) * points[i] + c;
            if (value == 0 || at[i] % value != 0) {
                return false;
            }
        }
        constexpr long long prime = 2147483647;
        a %= prime;
        b %= prime;
        c %= prime;
        long long of_x = 0;
        long long alone = 0;
        long long scale = 1;
        for (const auto number : numbers) {
            scale = scale * a % prime;
            const auto next = (a * alone - b * of_x) % prime;
            alone = (scale * number - c * of_x) % prime;
            of_x = next;
        }
        return of_x == 0 && alone == 0;
    };
    const auto as = divisors(leading);
    const auto cs = divisors(constant);
    const auto values = divisors(at[0]);
    if (as.size() * cs.size() * values.size() > 200000) {
        return Expr();
    }
    for (const auto a : as) {
        for (const auto c_size : cs) {
            for (const auto c : {c_size, -c_size}) {
                for (const auto value_size : values) {
                    for (const auto value : {value_size, -value_size}) {
                        const auto b = value - a - c;
                        if (!may_divide(a, b, c)) {
                            continue;
                        }
                        const auto candidate = polynomial_from(
                            {SymEngine::integer(c), SymEngine::integer(b), SymEngine::integer(a)}, x
                        );
                        if (eq(*divide_polynomials(poly, candidate, x, nullptr).remainder, *SymEngine::zero)) {
                            return candidate;
                        }
                    }
                }
            }
        }
    }
    return Expr();
}

bool split_into_factors(Expr poly, const Var &x, std::vector<Expr> &bases)
{
    while (true) {
        const auto coefficients = coefficients_of(poly, x);
        const auto degree = coefficients.size() - 1;
        if (degree == 0) {
            return true;
        }
        const auto root = degree == 1 ? Expr() : rational_root(poly, x, coefficients);
        if (root.is_null() && degree <= 2) {
            bases.push_back(poly);
            return true;
        }
        Expr factor;
        if (root.is_null()) {
            factor = quadratic_factor(poly, coefficients, x);
            if (factor.is_null()) {
                return false;
            }
        } else {
            Expr numerator;
            Expr denominator;
            SymEngine::as_numer_denom(root, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
            factor = SymEngine::sub(SymEngine::mul(denominator, x), numerator);
        }
        bases.push_back(factor);
        poly = divide_polynomials(poly, factor, x, nullptr).quotient;
    }
}

std::string power_str(const Expr &base, int exponent, const Var &x)
{
    const auto text = wrap(ordered(base, x));
    return exponent == 1 ? text : text + "**" + std::to_string(exponent);
}

std::string product_str(const std::vector<Factorization::Factor> &factors, const Var &x)
{
    std::string out;
    for (const auto &factor : factors) {
        if (factor.exponent > 0) {
            out += (out.empty() ? "" : "*") + power_str(factor.base, factor.exponent, x);
        }
    }
    return out;
}

// One fraction of the decomposition: unknowns/base**exponent, where
// `cofactor` is what the whole denominator has besides base**exponent.
struct Fraction
{
    Expr base;
    int exponent;
    std::vector<Factorization::Factor> cofactor;
    std::vector<std::string> names;
    std::vector<Expr> values;
};

Expr multiplied(const std::vector<Factorization::Factor> &factors)
{
    Expr product = SymEngine::one;
    for (const auto &factor : factors) {
        product = SymEngine::mul(product, SymEngine::pow(factor.base, SymEngine::integer(factor.exponent)));
    }
    return product;
}

// For different linear factors, each unknown is what the rest of the
// fraction is worth at the root of its factor, also with parameters.
void cover_up(const Expr &numerator, const Var &x, std::vector<Fraction> &fractions)
{
    for (auto &fraction : fractions) {
        const auto line = coefficients_of(fraction.base, x);
        const SymEngine::map_basic_basic at_root{{x, SymEngine::neg(SymEngine::div(line[0], line[1]))}};
        Expr others = SymEngine::one;
        for (const auto &factor : fraction.cofactor) {
            if (factor.exponent > 0) {
                others = SymEngine::mul(others, SymEngine::expand(SymEngine::subs(factor.base, at_root)));
            }
        }
        if (eq(*others, *SymEngine::zero)) {
            throw SymEngine::NotImplementedError("Two factors of the denominator are the same");
        }
        fraction.values = {SymEngine::div(SymEngine::expand(SymEngine::subs(numerator, at_root)), others)};
    }
}

// Matches the coefficients of every power of `x` on both sides.
void match_coefficients(const Expr &numerator, const Var &x, std::vector<Fraction> &fractions)
{
    unsigned size = 0;
    for (const auto &fraction : fractions) {
        size += static_cast<unsigned>(fraction.names.size());
    }
    SymEngine::DenseMatrix system(size, size + 1);
    SymEngine::zeros(system);
    const auto fill = [&](unsigned column, const Expr &poly) {
        const auto coefficients = coefficients_of(poly, x);
        for (unsigned power = 0; power < coefficients.size(); ++power) {
            system.set(power, column, coefficients[power]);
        }
    };
    unsigned column = 0;
    for (const auto &fraction : fractions) {
        const auto cofactor = multiplied(fraction.cofactor);
        if (fraction.names.size() == 2) {
            fill(column++, SymEngine::mul(x, cofactor));
        }
        fill(column++, cofactor);
    }
    fill(size, numerator);
    SymEngine::DenseMatrix reduced(size, size + 1);
    SymEngine::vec_uint pivots;
    SymEngine::reduced_row_echelon_form(system, reduced, pivots);
    unsigned row = 0;
    for (auto &fraction : fractions) {
        for (std::size_t i = 0; i < fraction.names.size(); ++i) {
            fraction.values.push_back(reduced.get(row++, size));
        }
    }
}

} // namespace

Expr binomial_factor(const Expr &poly, const Var &x)
{
    const auto coefficients = coefficients_of(poly, x);
    std::size_t step = 0;
    for (std::size_t power = 1; power < coefficients.size(); ++power) {
        step = eq(*coefficients[power], *SymEngine::zero) ? step : std::gcd(step, power);
    }
    if (step < 2) {
        return Expr();
    }
    std::vector<Expr> of_power;
    for (std::size_t power = 0; power < coefficients.size(); power += step) {
        of_power.push_back(coefficients[power]);
    }
    const auto root = rational_root(polynomial_from(of_power, x), x, of_power);
    if (root.is_null()) {
        return Expr();
    }
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(root, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    const auto power = SymEngine::pow(x, SymEngine::integer(static_cast<long>(step)));
    return SymEngine::sub(SymEngine::mul(denominator, power), numerator);
}

Expr quadratic_factor(const Expr &poly, const Var &x)
{
    const auto coefficients = coefficients_of(poly, x);
    if (!all_rational(coefficients)) {
        return Expr();
    }
    const auto primitive = SymEngine::expand(SymEngine::div(poly, content_of(coefficients)));
    return quadratic_factor(primitive, coefficients_of(primitive, x), x);
}

Expr Factorization::product() const
{
    return SymEngine::mul(constant, multiplied(factors));
}

std::string Factorization::str(const Var &x) const
{
    const auto product = product_str(factors, x);
    if (eq(*constant, *SymEngine::one)) {
        return product;
    }
    return (eq(*constant, *SymEngine::minus_one) ? "-" : wrap(mathsdk::str(constant)) + "*") + product;
}

std::optional<Factorization> factorization(const Expr &poly, const Var &x)
{
    Factorization out{SymEngine::one, {}};
    const auto typed = is_a<SymEngine::Mul>(*poly) ? poly->get_args() : SymEngine::vec_basic{poly};
    for (const auto &factor : typed) {
        if (!SymEngine::has_symbol(*factor, *x)) {
            out.constant = SymEngine::mul(out.constant, factor);
            continue;
        }
        Expr base = factor;
        long long exponent = 1;
        if (is_a<SymEngine::Pow>(*factor)) {
            const auto &power = down_cast<const SymEngine::Pow &>(*factor);
            base = power.get_base();
            if (!small_integer(power.get_exp(), exponent) || exponent < 1 || exponent > 1000) {
                return std::nullopt;
            }
        }
        const auto coefficients = coefficients_of(base, x);
        std::vector<Expr> bases;
        if (all_rational(coefficients)) {
            const auto content = content_of(coefficients);
            out.constant = SymEngine::mul(out.constant, SymEngine::pow(content, SymEngine::integer(exponent)));
            if (!split_into_factors(SymEngine::expand(SymEngine::div(base, content)), x, bases)) {
                return std::nullopt;
            }
        } else if (coefficients.size() == 2) {
            bases.push_back(base);
        } else {
            return std::nullopt;
        }
        for (const auto &each : bases) {
            const auto same = std::find_if(out.factors.begin(), out.factors.end(), [&](const auto &kept) {
                return eq(*kept.base, *each);
            });
            if (same == out.factors.end()) {
                out.factors.push_back({each, static_cast<int>(exponent)});
            } else {
                same->exponent += static_cast<int>(exponent);
            }
        }
    }
    return out;
}

Expr partial_fractions(const Expr &numerator, const Factorization &denominator, const Var &x, StepTrace *trace)
{
    // C is the constant of integration, E and I are numbers.
    std::string letters = "ABDFGHJKLMNPQRSTUVWXYZ";
    for (const auto &symbol : SymEngine::free_symbols(*SymEngine::mul(numerator, multiplied(denominator.factors)))) {
        const auto name = down_cast<const SymEngine::Symbol &>(*symbol).get_name();
        if (name.size() == 1) {
            letters.erase(std::remove(letters.begin(), letters.end(), name[0]), letters.end());
        }
    }
    const auto top = SymEngine::expand(SymEngine::div(numerator, denominator.constant));
    std::vector<Fraction> fractions;
    std::size_t used = 0;
    bool simple = true;
    bool rational = all_rational(coefficients_of(top, x));
    for (std::size_t i = 0; i < denominator.factors.size(); ++i) {
        const auto &factor = denominator.factors[i];
        const auto coefficients = coefficients_of(factor.base, x);
        const auto unknowns = coefficients.size() - 1;
        simple = simple && unknowns == 1 && factor.exponent == 1;
        rational = rational && all_rational(coefficients);
        for (int exponent = 1; exponent <= factor.exponent; ++exponent) {
            Fraction fraction{factor.base, exponent, denominator.factors, {}, {}};
            fraction.cofactor[i].exponent -= exponent;
            for (std::size_t k = 0; k < unknowns; ++k) {
                if (used == letters.size()) {
                    throw SymEngine::NotImplementedError("Too many partial fractions");
                }
                fraction.names.push_back(std::string(1, letters[used++]));
            }
            fractions.push_back(std::move(fraction));
        }
    }
    if (simple) {
        cover_up(top, x, fractions);
    } else if (rational) {
        match_coefficients(top, x, fractions);
    } else {
        throw SymEngine::NotImplementedError("Partial fractions with parameters need different linear factors");
    }

    Expr sum = SymEngine::zero;
    std::string form;
    std::string cleared;
    std::string solution;
    std::string shown;
    for (const auto &fraction : fractions) {
        Expr value = fraction.values.back();
        auto unknown = fraction.names.back();
        if (fraction.names.size() == 2) {
            value = SymEngine::add(SymEngine::mul(fraction.values.front(), x), value);
            unknown = "(" + fraction.names.front() + "*" + x->get_name() + " + " + unknown + ")";
        }
        sum = SymEngine::add(
            sum, SymEngine::div(value, SymEngine::pow(fraction.base, SymEngine::integer(fraction.exponent)))
        );
        if (!eq(*value, *SymEngine::zero)) {
            const auto top_text = ordered(value, x);
            const bool negative = top_text[0] == '-' && !is_a<SymEngine::Add>(*value);
            shown += shown.empty() ? "" : negative ? " - " : " + ";
            shown += wrap(negative && shown != "" ? ordered(SymEngine::neg(value), x) : top_text) + "/"
                + power_str(fraction.base, fraction.exponent, x);
        }
        form += (form.empty() ? "" : " + ") + unknown + "/" + power_str(fraction.base, fraction.exponent, x);
        cleared += (cleared.empty() ? "" : " + ") + unknown + "*" + product_str(fraction.cofactor, x);
        for (std::size_t i = 0; i < fraction.names.size(); ++i) {
            solution += (solution.empty() ? "" : ", ") + fraction.names[i] + " = " + str(fraction.values[i]);
        }
    }
    if (trace != nullptr) {
        const auto whole = wrap(ordered(top, x)) + "/(" + product_str(denominator.factors, x) + ")";
        const auto equation = ordered(top, x) + " = " + cleared;
        trace->add("partial_fractions_form", whole, form, true);
        trace->add("clear_denominators", whole + " = " + form, equation, true);
        trace->add("find_coefficients", equation, solution, true);
        trace->add("partial_fractions", whole, shown, true);
    }
    return sum;
}

} // namespace mathsdk
