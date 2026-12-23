#include "steps.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <symengine/add.h>
#include <symengine/complex.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/mul.h>
#include <symengine/integer.h>
#include <symengine/parser.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/real_double.h>
#include <symengine/solve.h>
#include <symengine/subs.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

namespace mathsdk
{

namespace
{

using SymEngine::DenseMatrix;
using SymEngine::eq;

DenseMatrix minor_of(const DenseMatrix &matrix, unsigned row, unsigned column)
{
    const auto n = matrix.nrows();
    DenseMatrix minor(n - 1, n - 1);
    for (unsigned i = 0, r = 0; i < n; ++i) {
        if (i == row) {
            continue;
        }
        for (unsigned j = 0, c = 0; j < n; ++j) {
            if (j == column) {
                continue;
            }
            minor.set(r, c++, matrix.get(i, j));
        }
        ++r;
    }
    return minor;
}

std::string column_str(const SymEngine::vec_sym &symbols)
{
    std::string out = "Matrix([";
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        out += (i == 0 ? "[" : ", [") + symbols[i]->get_name() + "]";
    }
    return out + "])";
}

std::string entrywise(
    const DenseMatrix &a,
    const DenseMatrix *b,
    bool product
)
{
    const auto rows = a.nrows();
    const auto columns = product ? b->ncols() : a.ncols();
    std::string out = "Matrix([";
    for (unsigned i = 0; i < rows; ++i) {
        out += i == 0 ? "[" : ", [";
        for (unsigned j = 0; j < columns; ++j) {
            std::string entry;
            if (product) {
                for (unsigned k = 0; k < a.ncols(); ++k) {
                    entry += (k == 0 ? "" : " + ") + wrap(str(a.get(i, k))) + "*"
                        + wrap(str(b->get(k, j)));
                }
            } else {
                entry = str(a.get(i, j)) + " + " + wrap(str(b->get(i, j)));
            }
            out += (j == 0 ? "" : ", ") + entry;
        }
        out += "]";
    }
    return out + "])";
}

std::string typed_equations(const std::vector<std::string> &equations)
{
    std::string typed;
    for (const auto &equation : equations) {
        const auto equals = equation.find('=');
        typed += (typed.empty() ? "" : ", ")
            + (equals == std::string::npos
                ? canonical(equation) + " = 0"
                : canonical(equation.substr(0, equals)) + " = "
                    + canonical(equation.substr(equals + 1)));
    }
    return typed;
}

} // namespace

int polynomial_degree(const Expr &poly, const Var &x)
{
    int degree = 0;
    for (auto derivative = poly; SymEngine::has_symbol(*derivative, *x); ++degree) {
        if (degree > 64) {
            throw std::runtime_error("degree too large");
        }
        derivative = SymEngine::diff(derivative, x);
    }
    return degree;
}

std::vector<Expr> distinct_roots(const std::vector<Expr> &roots)
{
    std::vector<Expr> out;
    for (const auto &root : roots) {
        bool seen = false;
        for (const auto &kept : out) {
            seen = seen || equivalent(root, kept);
        }
        if (!seen) {
            out.push_back(root);
        }
    }
    return out;
}

namespace
{

// The k-th derivative at 0 over k!: exact for polynomials. SymEngine's own
// `coeff` hangs when [poly] is a lone term such as `x` or `9`.
Expr coefficient_of(const Expr &poly, const Var &x, int power)
{
    auto derivative = SymEngine::expand(poly);
    Expr factorial = SymEngine::one;
    for (int k = 1; k <= power; ++k) {
        derivative = SymEngine::diff(derivative, x);
        factorial = SymEngine::mul(factorial, SymEngine::integer(k));
    }
    const SymEngine::map_basic_basic at_zero{{x, SymEngine::zero}};
    return SymEngine::div(SymEngine::expand(SymEngine::subs(derivative, at_zero)), factorial);
}

std::vector<Expr> linear_roots(const Expr &a, const Expr &b, const Var &x, StepTrace *trace)
{
    const auto root = SymEngine::div(SymEngine::neg(b), a);
    if (trace != nullptr) {
        trace->add(
            "isolate_variable",
            str(SymEngine::mul(a, x)) + " = " + str(SymEngine::neg(b)),
            x->get_name() + " = " + str(root),
            true
        );
    }
    return {root};
}

bool is_negative_number(const Expr &value)
{
    return SymEngine::is_a_Number(*value)
        && SymEngine::down_cast<const SymEngine::Number &>(*value).is_negative();
}

// A decimal coefficient divided by itself is the float `1.0`, which SymEngine
// keeps in front of the term (`1.0*x`), so it is not `eq` to one.
bool is_unit(const Expr &value)
{
    return eq(*value, *SymEngine::one)
        || (SymEngine::is_a<SymEngine::RealDouble>(*value)
            && SymEngine::down_cast<const SymEngine::RealDouble &>(*value).as_double() == 1.0);
}

std::vector<Expr> quadratic_roots(
    const Expr &a,
    const Expr &b,
    const Expr &c,
    const Var &x,
    StepTrace *trace
)
{
    const auto discriminant = SymEngine::sub(
        SymEngine::pow(b, SymEngine::integer(2)),
        SymEngine::mul(SymEngine::integer(4), SymEngine::mul(a, c))
    );
    const auto root = SymEngine::sqrt(discriminant);
    const auto twice_a = SymEngine::mul(SymEngine::integer(2), a);
    const auto roots = distinct_roots({
        SymEngine::expand(SymEngine::div(SymEngine::sub(SymEngine::neg(b), root), twice_a)),
        SymEngine::expand(SymEngine::div(SymEngine::add(SymEngine::neg(b), root), twice_a)),
    });
    if (trace != nullptr) {
        const auto poly = SymEngine::add(
            SymEngine::add(SymEngine::mul(a, SymEngine::pow(x, SymEngine::integer(2))), SymEngine::mul(b, x)),
            c
        );
        trace->add(
            "identify_coefficients",
            ordered(poly, x) + " = 0",
            "a = " + str(a) + ", b = " + str(b) + ", c = " + str(c),
            true
        );
        trace->set_data(trace->size() - 1, {{"a", str(a)}, {"b", str(b)}, {"c", str(c)}});
        trace->add(
            "discriminant",
            wrap(str(b)) + "**2 - 4*" + wrap(str(a)) + "*" + wrap(str(c)),
            str(discriminant),
            true
        );
        boost::json::object discriminant_data{{"value", str(discriminant)}};
        if (SymEngine::is_a_Number(*discriminant)) {
            const auto &number = SymEngine::down_cast<const SymEngine::Number &>(*discriminant);
            discriminant_data["sign"] = number.is_zero() ? "zero" : number.is_negative() ? "negative" : "positive";
        }
        trace->set_data(trace->size() - 1, std::move(discriminant_data));
        if (is_negative_number(discriminant)) {
            trace->add("no_real_roots", "sqrt(" + str(discriminant) + ")", str(root), true);
        }
        const auto formula = [&](const char *sign) {
            return x->get_name() + " = (" + str(SymEngine::neg(b)) + " " + sign + " sqrt("
                + str(discriminant) + "))/" + wrap(str(twice_a));
        };
        trace->add("quadratic_formula", formula("-") + ", " + formula("+"), roots_str(x, roots), true);
    }
    return roots;
}

bool small_integer(const Expr &value, long long &out)
{
    if (!SymEngine::is_a<SymEngine::Integer>(*value)) {
        return false;
    }
    try {
        out = SymEngine::down_cast<const SymEngine::Integer &>(*value).as_int();
    } catch (...) {
        return false;
    }
    return out > -1000000000LL && out < 1000000000LL;
}

std::vector<long long> divisors(long long n)
{
    n = n < 0 ? -n : n;
    std::vector<long long> out;
    for (long long i = 1; i * i <= n; ++i) {
        if (n % i == 0) {
            out.push_back(i);
            if (i != n / i) {
                out.push_back(n / i);
            }
        }
    }
    return out;
}

bool is_root(const Expr &poly, const Var &x, const Expr &candidate)
{
    const SymEngine::map_basic_basic at{{x, candidate}};
    return eq(*SymEngine::expand(SymEngine::subs(poly, at)), *SymEngine::zero);
}

Expr rational_root(const Expr &poly, const Var &x, const std::vector<Expr> &coefficients)
{
    int lowest = 0;
    while (eq(*coefficients[lowest], *SymEngine::zero)) {
        ++lowest;
    }
    if (lowest > 0) {
        return SymEngine::zero;
    }

    Expr scale = SymEngine::one;
    for (const auto &coefficient : coefficients) {
        if (!SymEngine::is_a<SymEngine::Integer>(*coefficient)
            && !SymEngine::is_a<SymEngine::Rational>(*coefficient)) {
            return Expr();
        }
        Expr numerator;
        Expr denominator;
        SymEngine::as_numer_denom(coefficient, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        scale = SymEngine::mul(scale, denominator);
    }
    long long constant = 0;
    long long leading = 0;
    if (!small_integer(SymEngine::mul(coefficients.front(), scale), constant)
        || !small_integer(SymEngine::mul(coefficients.back(), scale), leading)) {
        return Expr();
    }
    const auto ps = divisors(constant);
    const auto qs = divisors(leading);
    if (ps.size() * qs.size() > 2000) {
        return Expr();
    }
    for (const auto p : ps) {
        for (const auto q : qs) {
            for (const auto sign : {1LL, -1LL}) {
                const auto candidate = SymEngine::div(SymEngine::integer(sign * p), SymEngine::integer(q));
                if (is_root(poly, x, candidate)) {
                    return candidate;
                }
            }
        }
    }
    return Expr();
}

} // namespace

Expr divide_by_root(const Expr &poly, const Var &x, const Expr &root)
{
    const auto expanded = SymEngine::expand(poly);
    Expr carry = SymEngine::zero;
    Expr quotient = SymEngine::zero;
    for (int k = polynomial_degree(expanded, x); k >= 1; --k) {
        carry = SymEngine::add(coefficient_of(expanded, x, k), SymEngine::mul(carry, root));
        quotient = SymEngine::add(quotient, SymEngine::mul(carry, SymEngine::pow(x, SymEngine::integer(k - 1))));
    }
    return SymEngine::expand(quotient);
}

// `9*x - 9` rather than SymEngine's `-9 + 9*x`: highest power of `x` first,
// the way equations are written by hand.
std::string ordered(const Expr &expr, const Var &x)
{
    const SymEngine::set_basic variables{x};
    if (!SymEngine::is_polynomial(*expr, variables)) {
        return str(expr);
    }
    const auto expanded = SymEngine::expand(expr);
    std::string out;
    for (int power = polynomial_degree(expanded, x); power >= 0; --power) {
        const auto coefficient = coefficient_of(expanded, x, power);
        if (eq(*coefficient, *SymEngine::zero)) {
            continue;
        }
        if (!SymEngine::is_a_Number(*coefficient)) {
            return str(expr);
        }
        const bool negative =
            SymEngine::down_cast<const SymEngine::Number &>(*coefficient).is_negative();
        const auto magnitude = negative ? SymEngine::neg(coefficient) : coefficient;
        std::string term;
        if (power == 0) {
            term = str(magnitude);
        } else {
            if (!is_unit(magnitude)) {
                term = wrap(str(magnitude)) + "*";
            }
            term += x->get_name();
            if (power > 1) {
                term += "**" + std::to_string(power);
            }
        }
        if (out.empty()) {
            out = (negative ? "-" : "") + term;
        } else {
            out += (negative ? " - " : " + ") + term;
        }
    }
    return out.empty() ? "0" : out;
}

namespace
{

std::string term_str(const std::string &term)
{
    return term.find(' ') != std::string::npos || term[0] == '-' ? "(" + term + ")" : term;
}

std::string equation_str(const Expr &lhs, const Expr &rhs, const Var &x)
{
    return ordered(lhs, x) + " = " + ordered(rhs, x);
}

// Removes `coefficient * x**power` from where it stands by applying the
// opposite operation to both sides, then simplifies.
void cancel_on_both_sides(
    Expr &lhs,
    Expr &rhs,
    const Expr &coefficient,
    int power,
    const Var &x,
    StepTrace &trace
)
{
    const auto term = SymEngine::mul(coefficient, SymEngine::pow(x, SymEngine::integer(power)));
    const bool subtract = !SymEngine::is_a_Number(*coefficient)
        || !SymEngine::down_cast<const SymEngine::Number &>(*coefficient).is_negative();
    const auto operand = ordered(subtract ? term : SymEngine::neg(term), x);
    const auto sign = subtract ? " - " : " + ";
    const auto shown = ordered(lhs, x) + sign + term_str(operand) + " = " + ordered(rhs, x) + sign
        + term_str(operand);
    trace.operation(
        subtract ? "subtract_both_sides" : "add_both_sides",
        equation_str(lhs, rhs, x),
        shown,
        operand
    );
    lhs = SymEngine::expand(SymEngine::sub(lhs, term));
    rhs = SymEngine::expand(SymEngine::sub(rhs, term));
    trace.add("simplify", shown, equation_str(lhs, rhs, x), true);
}

void multiply_both_sides(Expr &lhs, Expr &rhs, const Expr &factor, const Var &x, StepTrace &trace)
{
    const auto shown = wrap(ordered(lhs, x)) + "*" + wrap(str(factor)) + " = "
        + wrap(ordered(rhs, x)) + "*" + wrap(str(factor));
    trace.operation("multiply_both_sides", equation_str(lhs, rhs, x), shown, str(factor));
    lhs = SymEngine::expand(SymEngine::mul(lhs, factor));
    rhs = SymEngine::expand(SymEngine::mul(rhs, factor));
    trace.add("simplify", shown, equation_str(lhs, rhs, x), true);
}

void divide_both_sides(Expr &lhs, Expr &rhs, const Expr &divisor, const Var &x, StepTrace &trace)
{
    const auto shown = wrap(ordered(lhs, x)) + "/" + wrap(str(divisor)) + " = "
        + wrap(ordered(rhs, x)) + "/" + wrap(str(divisor));
    trace.operation("divide_both_sides", equation_str(lhs, rhs, x), shown, str(divisor));
    lhs = SymEngine::expand(SymEngine::div(lhs, divisor));
    rhs = SymEngine::expand(SymEngine::div(rhs, divisor));
    trace.add("simplify", shown, equation_str(lhs, rhs, x), true);
}

// Leaves `x**power` alone on the left: its terms move left, constants move
// right, and its coefficient is divided out.
void isolate_power(Expr &lhs, Expr &rhs, int power, const Var &x, StepTrace &trace)
{
    if (eq(*coefficient_of(lhs, x, power), *SymEngine::zero)) {
        trace.add("swap_sides", equation_str(lhs, rhs, x), equation_str(rhs, lhs, x), true);
        std::swap(lhs, rhs);
    }
    const auto on_right = coefficient_of(rhs, x, power);
    if (!eq(*on_right, *SymEngine::zero)) {
        cancel_on_both_sides(lhs, rhs, on_right, power, x, trace);
    }
    const auto constant = coefficient_of(lhs, x, 0);
    if (!eq(*constant, *SymEngine::zero)) {
        cancel_on_both_sides(lhs, rhs, constant, 0, x, trace);
    }
    const auto coefficient = coefficient_of(lhs, x, power);
    if (is_unit(coefficient)) {
        return;
    }
    if (SymEngine::is_a<SymEngine::Rational>(*coefficient) || eq(*coefficient, *SymEngine::minus_one)) {
        multiply_both_sides(lhs, rhs, SymEngine::div(SymEngine::one, coefficient), x, trace);
    } else {
        divide_both_sides(lhs, rhs, coefficient, x, trace);
    }
}

std::vector<Expr> solve_linear(Expr lhs, Expr rhs, const Var &x, StepTrace &trace)
{
    isolate_power(lhs, rhs, 1, x, trace);
    return {rhs};
}

std::vector<Expr> solve_quadratic(Expr lhs, Expr rhs, const Var &x, StepTrace &trace)
{
    const auto zero_form = SymEngine::expand(SymEngine::sub(lhs, rhs));
    const auto b = coefficient_of(zero_form, x, 1);
    if (!eq(*b, *SymEngine::zero)) {
        if (!eq(*rhs, *SymEngine::zero)) {
            trace.add("move_terms", equation_str(lhs, rhs, x), ordered(zero_form, x) + " = 0", true);
        }
        return quadratic_roots(coefficient_of(zero_form, x, 2), b, coefficient_of(zero_form, x, 0), x, &trace);
    }

    isolate_power(lhs, rhs, 2, x, trace);
    const auto root = SymEngine::sqrt(rhs);
    if (is_negative_number(rhs)) {
        trace.add("no_real_roots", "sqrt(" + str(rhs) + ")", str(root), true);
    }
    const auto roots = distinct_roots({SymEngine::neg(root), root});
    const auto both = x->get_name() + " = -sqrt(" + str(rhs) + "), " + x->get_name() + " = sqrt("
        + str(rhs) + ")";
    trace.add("square_root_both_sides", equation_str(lhs, rhs, x), both, true);
    trace.add("simplify", both, roots_str(x, roots));
    return roots;
}

} // namespace

bool factor_polynomial_roots(
    const Expr &poly,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
)
{
    auto current = SymEngine::expand(poly);
    auto degree = polynomial_degree(current, x);
    std::vector<Expr> found;
    while (degree > 2) {
        std::vector<Expr> coefficients;
        for (int k = 0; k <= degree; ++k) {
            coefficients.push_back(coefficient_of(current, x, k));
        }
        const auto root = rational_root(current, x, coefficients);
        if (root.is_null()) {
            return false;
        }
        if (trace != nullptr && !eq(*root, *SymEngine::zero)) {
            trace->add(
                "rational_root_test",
                replace_symbol(ordered(current, x), x->get_name(), str(root)),
                "0",
                true
            );
        }

        const auto next = divide_by_root(current, x, root);
        if (trace != nullptr) {
            trace->add(
                "polynomial_division",
                wrap(ordered(current, x)) + "/" + wrap(ordered(SymEngine::sub(x, root), x)),
                ordered(next, x),
                true
            );
        }
        found.push_back(root);
        current = next;
        --degree;
    }

    std::vector<Expr> rest;
    if (degree == 2) {
        rest = quadratic_roots(
            coefficient_of(current, x, 2),
            coefficient_of(current, x, 1),
            coefficient_of(current, x, 0),
            x,
            trace
        );
    } else if (degree == 1) {
        rest = linear_roots(coefficient_of(current, x, 1), coefficient_of(current, x, 0), x, trace);
    }
    found.insert(found.end(), rest.begin(), rest.end());
    roots = distinct_roots(found);
    return true;
}

void check_roots(
    const std::vector<Expr> &candidates,
    const std::vector<Expr> &roots,
    const Var &x,
    StepTrace &trace
)
{
    for (const auto &root : roots) {
        bool found = false;
        for (const auto &candidate : candidates) {
            found = found || equivalent(root, candidate);
        }
        if (!found) {
            throw std::runtime_error("solve trace disagrees with the result");
        }
    }
    if (roots.size() < distinct_roots(candidates).size()) {
        trace.add("discard_roots", roots_str(x, candidates), roots_str(x, roots), true);
    }
}

namespace
{

bool is_real(const Expr &value)
{
    if (SymEngine::is_a<SymEngine::Complex>(*value)) {
        return false;
    }
    for (const auto &arg : value->get_args()) {
        if (!is_real(arg)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::vector<Expr> polynomial_roots(const Expr &poly, const Var &x)
{
    const auto expanded = SymEngine::expand(poly);
    std::vector<Expr> roots;
    if (!SymEngine::has_symbol(*expanded, *x)) {
        return roots;
    }
    if (binomial_roots(expanded, x, roots)
        || (polynomial_degree(expanded, x) >= 3 && factor_polynomial_roots(expanded, x, roots, nullptr))) {
        return distinct_roots(roots);
    }
    const auto solved = SymEngine::solve(expanded, x);
    if (!SymEngine::is_a<SymEngine::FiniteSet>(*solved)) {
        throw SymEngine::NotImplementedError("the polynomial " + str(expanded) + " has no exact roots");
    }
    for (const auto &root : solved->get_args()) {
        roots.push_back(root);
    }
    return distinct_roots(roots);
}

// A root that is real but written with I, such as a Cardano root of
// t**3 - 3*t + 1, cannot be shown as a real solution.
bool real_root(const Expr &root, double &value)
{
    const auto approx = SymEngine::eval_complex_double(*root);
    const bool numerically_real = std::abs(approx.imag()) <= 1e-12 * (1 + std::abs(approx.real()));
    if (!is_real(root)) {
        if (numerically_real) {
            throw SymEngine::NotImplementedError(
                "a real root is only known through complex radicals; math_sdk_solve_numeric finds it as a decimal"
            );
        }
        return false;
    }
    value = approx.real();
    return true;
}

std::vector<Expr> real_roots(const Expr &poly, const Var &x)
{
    std::vector<Expr> roots;
    for (const auto &root : polynomial_roots(poly, x)) {
        double value = 0;
        if (real_root(root, value)) {
            roots.push_back(root);
        }
    }
    return roots;
}

namespace
{

void trace_domain(
    const std::string &equation,
    const std::string &typed,
    const Expr &zero_form,
    const Var &x,
    StepTrace &trace
)
{
    std::vector<Expr> excluded;
    if (!excluded_values(zero_form, typed, x, excluded)) {
        return;
    }
    std::string restriction;
    for (const auto &value : excluded) {
        restriction += (restriction.empty() ? "" : ", ") + x->get_name() + " != " + str(value);
    }
    if (!restriction.empty()) {
        trace.add("domain_restriction", equation, restriction, true);
    }
}

void verify_roots(
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &roots,
    const Var &x,
    StepTrace &trace
)
{
    if (trace.empty()) {
        return;
    }
    const auto equation = str(lhs) + " = " + str(rhs);
    for (const auto &root : roots) {
        if (!is_real(root)) {
            continue;
        }
        const SymEngine::map_basic_basic at{{x, root}};
        const auto left = SymEngine::expand(SymEngine::subs(lhs, at));
        const auto right = SymEngine::expand(SymEngine::subs(rhs, at));
        if (equivalent(left, right)) {
            trace.add(
                "verify_solution",
                replace_symbol(equation, x->get_name(), str(root)),
                str(right) + " = " + str(right),
                true
            );
        }
    }
}

} // namespace

void sort_values(std::vector<Expr> &values)
{
    const bool numbers = std::all_of(values.begin(), values.end(), [](const Expr &value) {
        return SymEngine::is_a_Number(*value);
    });
    if (numbers) {
        std::sort(values.begin(), values.end(), [](const Expr &a, const Expr &b) {
            return is_negative_number(SymEngine::sub(a, b));
        });
    }
}

bool excluded_values(const Expr &expr, const std::string &typed, const Var &x, std::vector<Expr> &values)
{
    values.clear();
    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(expr, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    auto denominators = typed_denominators(typed);
    denominators.push_back(denominator);
    for (const auto &each : denominators) {
        if (!SymEngine::has_symbol(*each, *x)) {
            continue;
        }
        const auto solved = SymEngine::solve(each, x);
        if (!SymEngine::is_a<SymEngine::FiniteSet>(*solved)) {
            return false;
        }
        for (const auto &value : solved->get_args()) {
            if (is_real(value)) {
                values.push_back(value);
            }
        }
    }
    values = distinct_roots(values);
    sort_values(values);
    return true;
}

bool binomial_roots(const Expr &poly, const Var &x, std::vector<Expr> &roots)
{
    const auto expanded = SymEngine::expand(poly);
    const auto degree = polynomial_degree(expanded, x);
    if (degree < 3) {
        return false;
    }
    const auto leading = coefficient_of(expanded, x, degree);
    const auto constant = coefficient_of(expanded, x, 0);
    const auto rational = [](const Expr &value) {
        return SymEngine::is_a<SymEngine::Integer>(*value) || SymEngine::is_a<SymEngine::Rational>(*value);
    };
    if (!rational(leading) || !rational(constant) || eq(*constant, *SymEngine::zero)
        || !equivalent(expanded, SymEngine::add(SymEngine::mul(leading, SymEngine::pow(x, SymEngine::integer(degree))), constant))) {
        return false;
    }
    const auto power = SymEngine::div(SymEngine::neg(constant), leading);
    const bool positive = !is_negative_number(power);
    const auto radius = SymEngine::pow(
        positive ? power : SymEngine::neg(power),
        SymEngine::div(SymEngine::one, SymEngine::integer(degree))
    );
    std::vector<Expr> real;
    std::vector<Expr> complex;
    for (int k = 0; k < degree; ++k) {
        const auto angle = SymEngine::div(
            SymEngine::mul(SymEngine::pi, SymEngine::integer(2 * k + (positive ? 0 : 1))),
            SymEngine::integer(degree)
        );
        const auto root = SymEngine::expand(
            SymEngine::mul(radius, SymEngine::add(SymEngine::cos(angle), SymEngine::mul(SymEngine::I, SymEngine::sin(angle))))
        );
        const SymEngine::map_basic_basic at{{x, root}};
        if (!equivalent(SymEngine::subs(expanded, at), SymEngine::zero)) {
            return false;
        }
        (is_real(root) ? real : complex).push_back(root);
    }
    roots = real;
    roots.insert(roots.end(), complex.begin(), complex.end());
    return true;
}

void trace_solve(
    const std::string &equation,
    const Var &x,
    const Expr &zero_form,
    const std::vector<Expr> &roots,
    StepTrace &trace
)
{
    const auto equals = equation.find('=');
    const auto lhs = mathsdk::parse(equation.substr(0, equals));
    const Expr rhs = equals == std::string::npos
        ? Expr(SymEngine::zero)
        : mathsdk::parse(equation.substr(equals + 1));

    trace_domain(str(lhs) + " = " + str(rhs), equation, zero_form, x, trace);

    if (SymEngine::is_polynomial(*zero_form, SymEngine::set_basic{x})) {
        const auto expanded_lhs = SymEngine::expand(lhs);
        const auto expanded_rhs = SymEngine::expand(rhs);
        if (!eq(*expanded_lhs, *lhs) || !eq(*expanded_rhs, *rhs)) {
            trace.add(
                "expand",
                str(lhs) + " = " + str(rhs),
                equation_str(expanded_lhs, expanded_rhs, x)
            );
        }
        const auto degree = polynomial_degree(SymEngine::expand(zero_form), x);
        if (degree == 1 || degree == 2) {
            const auto candidates = degree == 1
                ? solve_linear(expanded_lhs, expanded_rhs, x, trace)
                : solve_quadratic(expanded_lhs, expanded_rhs, x, trace);
            check_roots(candidates, roots, x, trace);
            verify_roots(lhs, rhs, roots, x, trace);
            return;
        }
    }

    if (equals != std::string::npos) {
        trace.add("move_terms", equation_str(lhs, rhs, x), ordered(zero_form, x) + " = 0");
    }

    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(zero_form, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    if (!eq(*denominator, *SymEngine::one)) {
        const auto fraction = wrap(ordered(numerator, x)) + "/" + wrap(ordered(denominator, x)) + " = 0";
        if (SymEngine::is_a<SymEngine::Add>(*zero_form)) {
            trace.add("common_denominator", ordered(zero_form, x) + " = 0", fraction);
        }
        trace.add("clear_denominators", fraction, ordered(numerator, x) + " = 0");
    }
    const auto expanded = SymEngine::expand(numerator);

    const auto degree = polynomial_degree(expanded, x);
    std::vector<Expr> candidates;
    if (degree == 0) {
        trace.add("contradiction", str(expanded) + " = 0", "EmptySet", true);
    } else if (degree == 1) {
        candidates = solve_linear(expanded, SymEngine::zero, x, trace);
    } else if (degree == 2) {
        candidates = quadratic_roots(
            coefficient_of(expanded, x, 2),
            coefficient_of(expanded, x, 1),
            coefficient_of(expanded, x, 0),
            x,
            &trace
        );
    } else if (binomial_roots(expanded, x, candidates)) {
        Expr left = expanded;
        Expr right = SymEngine::zero;
        isolate_power(left, right, degree, x, trace);
        trace.add("nth_root_both_sides", equation_str(left, right, x), roots_str(x, candidates), true);
    } else if (!factor_polynomial_roots(expanded, x, candidates, &trace)) {
        const auto solved = SymEngine::solve(expanded, x);
        if (!SymEngine::is_a<SymEngine::FiniteSet>(*solved)) {
            throw std::runtime_error("no finite root set to trace");
        }
        for (const auto &root : solved->get_args()) {
            candidates.push_back(root);
        }
        trace.add("solve_polynomial", ordered(expanded, x) + " = 0", roots_str(x, candidates), true);
    }
    check_roots(candidates, roots, x, trace);
    verify_roots(lhs, rhs, roots, x, trace);
}

Expr trace_determinant(const DenseMatrix &matrix, StepTrace &trace)
{
    const auto n = matrix.nrows();
    if (n == 1) {
        return matrix.get(0, 0);
    }
    const auto label = "det(" + matrix_str(matrix) + ")";
    if (n == 2) {
        const auto value = SymEngine::sub(
            SymEngine::mul(matrix.get(0, 0), matrix.get(1, 1)),
            SymEngine::mul(matrix.get(0, 1), matrix.get(1, 0))
        );
        trace.add(
            "determinant_2x2",
            wrap(str(matrix.get(0, 0))) + "*" + wrap(str(matrix.get(1, 1))) + " - "
                + wrap(str(matrix.get(0, 1))) + "*" + wrap(str(matrix.get(1, 0))),
            str(value),
            true
        );
        return value;
    }
    if (n > 4) {
        const auto value = matrix.det();
        trace.add("determinant", label, str(value), true);
        return value;
    }

    std::string expansion;
    std::string combination;
    Expr value = SymEngine::zero;
    std::vector<Expr> minors;
    for (unsigned j = 0; j < n; ++j) {
        const auto sign = j % 2 == 0 ? (j == 0 ? "" : " + ") : " - ";
        expansion += sign + wrap(str(matrix.get(0, j))) + "*det("
            + matrix_str(minor_of(matrix, 0, j)) + ")";
    }
    trace.add("cofactor_expansion", label, expansion, true);
    for (unsigned j = 0; j < n; ++j) {
        const auto minor = trace_determinant(minor_of(matrix, 0, j), trace);
        const auto sign = j % 2 == 0 ? (j == 0 ? "" : " + ") : " - ";
        combination += sign + wrap(str(matrix.get(0, j))) + "*" + wrap(str(minor));
        const auto term = SymEngine::mul(matrix.get(0, j), minor);
        value = j % 2 == 0 ? SymEngine::add(value, term) : SymEngine::sub(value, term);
    }
    trace.add("combine_cofactors", combination, str(value), true);
    return value;
}

void trace_linear_system(
    const std::vector<std::string> &equations,
    const SymEngine::vec_basic &system,
    const SymEngine::vec_sym &symbols,
    const SymEngine::vec_basic &solution,
    StepTrace &trace
)
{
    const auto matrix_form = SymEngine::linear_eqns_to_matrix(system, symbols);
    const auto &a = matrix_form.first;
    const auto &b = matrix_form.second;

    trace.add(
        "matrix_form",
        typed_equations(equations),
        matrix_str(a) + "*" + column_str(symbols) + " = " + matrix_str(b),
        true
    );

    const auto determinant = trace_determinant(a, trace);
    if (!equivalent(determinant, a.det())) {
        throw std::runtime_error("determinant trace disagrees with SymEngine");
    }
    for (unsigned i = 0; i < symbols.size(); ++i) {
        auto replaced = a;
        for (unsigned row = 0; row < a.nrows(); ++row) {
            replaced.set(row, i, b.get(row, 0));
        }
        const auto numerator = trace_determinant(replaced, trace);
        const auto value = SymEngine::div(numerator, determinant);
        if (!equivalent(value, solution[i])) {
            throw std::runtime_error("Cramer's rule disagrees with SymEngine");
        }
        const auto &name = symbols[i]->get_name();
        trace.add(
            "cramer_rule",
            name + " = " + wrap(str(numerator)) + "/" + wrap(str(determinant)),
            name + " = " + str(solution[i]),
            true
        );
    }
}

void trace_row_reduction(
    const std::vector<std::string> &equations,
    const DenseMatrix &augmented,
    const DenseMatrix &reduced,
    const SymEngine::vec_sym &free_variables,
    const std::string &solution,
    StepTrace &trace
)
{
    trace.add("augmented_matrix", typed_equations(equations), matrix_str(augmented), true);
    trace.add("gauss_jordan", matrix_str(augmented), matrix_str(reduced), true);
    trace.add("read_solution", matrix_str(reduced), solution, true);
    if (!free_variables.empty()) {
        boost::json::array names;
        for (const auto &symbol : free_variables) {
            names.push_back(boost::json::string(symbol->get_name()));
        }
        boost::json::object data;
        data["free_variables"] = std::move(names);
        trace.set_data(trace.size() - 1, std::move(data));
    }
}

void trace_matrix_op(
    const std::string &operation,
    const DenseMatrix &a,
    const DenseMatrix *b,
    const std::string &result,
    StepTrace &trace
)
{
    if (operation == "determinant") {
        const auto value = trace_determinant(a, trace);
        if (!equivalent(value, a.det())) {
            throw std::runtime_error("determinant trace disagrees with SymEngine");
        }
        trace.add("simplify", str(value), result);
    } else if (operation == "inverse") {
        const auto n = a.nrows();
        if (n > 4) {
            throw std::runtime_error("no detailed inverse trace above 4x4");
        }
        const auto determinant = trace_determinant(a, trace);
        DenseMatrix adjugate(n, n);
        for (unsigned i = 0; i < n; ++i) {
            for (unsigned j = 0; j < n; ++j) {
                const Expr minor = n == 1 ? Expr(SymEngine::one) : minor_of(a, j, i).det();
                adjugate.set(i, j, (i + j) % 2 == 0 ? minor : SymEngine::neg(minor));
            }
        }
        trace.add("adjugate", "adj(" + matrix_str(a) + ")", matrix_str(adjugate), true);
        trace.add(
            "scale_by_inverse_determinant",
            "1/" + wrap(str(determinant)) + "*" + matrix_str(adjugate),
            result,
            true
        );
    } else if (operation == "transpose") {
        trace.add("transpose", "transpose(" + matrix_str(a) + ")", result, true);
    } else if (operation == "add") {
        trace.add("add_entries", entrywise(a, b, false), result, true);
    } else if (operation == "multiply") {
        trace.add("multiply_rows_by_columns", entrywise(a, b, true), result, true);
    }
}

} // namespace mathsdk
