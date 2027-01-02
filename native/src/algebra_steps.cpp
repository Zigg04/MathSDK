#include "parametric_equations.h"
#include "steps.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <tuple>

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

} // namespace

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

int polynomial_degree(const Expr &poly, const Var &x)
{
    int degree = 0;
    for (auto derivative = poly; SymEngine::has_symbol(*derivative, *x); ++degree) {
        if (degree > 64) {
            throw SymEngine::NotImplementedError("Polynomials of degree above 64 are not supported");
        }
        derivative = SymEngine::diff(derivative, x);
    }
    return degree;
}

static bool are_apart(const Expr &a, const Expr &b)
{
    try {
        const auto value = complex_value(a);
        return std::abs(value - complex_value(b)) > 1e-6 * (1 + std::abs(value));
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

// sqrt(57) for sqrt(3)*sqrt(19), which is how SymEngine leaves sqrt(19/3).
static Expr with_joined_roots(const Expr &value)
{
    if (SymEngine::is_a<SymEngine::Add>(*value)) {
        Expr sum = SymEngine::zero;
        for (const auto &term : value->get_args()) {
            sum = SymEngine::add(sum, with_joined_roots(term));
        }
        return sum;
    }
    if (!SymEngine::is_a<SymEngine::Mul>(*value)) {
        return value;
    }
    Expr inside = SymEngine::one;
    Expr rest = SymEngine::one;
    for (const auto &factor : value->get_args()) {
        const bool is_root = SymEngine::is_a<SymEngine::Pow>(*factor)
            && eq(*factor->get_args().back(), *SymEngine::rational(1, 2))
            && SymEngine::is_a<SymEngine::Integer>(*factor->get_args().front());
        auto &side = is_root ? inside : rest;
        side = SymEngine::mul(side, is_root ? factor->get_args().front() : factor);
    }
    return SymEngine::mul(rest, SymEngine::sqrt(inside));
}

std::vector<Expr> distinct_roots(const std::vector<Expr> &roots)
{
    std::vector<Expr> out;
    for (const auto &root : roots) {
        bool seen = false;
        for (const auto &kept : out) {
            seen = seen || (!are_apart(root, kept) && equivalent(root, kept));
        }
        if (!seen) {
            out.push_back(with_joined_roots(root));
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

bool is_rational(const Expr &value)
{
    return SymEngine::is_a<SymEngine::Integer>(*value) || SymEngine::is_a<SymEngine::Rational>(*value);
}

// A decimal coefficient divided by itself is the float `1.0`, which SymEngine
// keeps in front of the term (`1.0*x`), so it is not `eq` to one.
bool is_unit(const Expr &value)
{
    return eq(*value, *SymEngine::one)
        || (SymEngine::is_a<SymEngine::RealDouble>(*value)
            && SymEngine::down_cast<const SymEngine::RealDouble &>(*value).as_double() == 1.0);
}

// a/b for a**2/b**2. Null without letters or when it is not a square.
Expr root_of_square_in_letters(const Expr &value)
{
    if (SymEngine::free_symbols(*value).empty()) {
        return Expr();
    }
    Expr top;
    Expr bottom;
    SymEngine::as_numer_denom(value, SymEngine::outArg(top), SymEngine::outArg(bottom));
    const auto over = square_root_of(SymEngine::expand(top));
    const auto under = square_root_of(SymEngine::expand(bottom));
    return over.is_null() || under.is_null() ? Expr() : SymEngine::div(over, under);
}

Expr discriminant_of(const Expr &a, const Expr &b, const Expr &c)
{
    return SymEngine::sub(
        SymEngine::pow(b, SymEngine::integer(2)),
        SymEngine::mul(SymEngine::integer(4), SymEngine::mul(a, c))
    );
}

std::vector<Expr> quadratic_roots(
    const Expr &a,
    const Expr &b,
    const Expr &c,
    const Var &x,
    StepTrace *trace
)
{
    auto discriminant = discriminant_of(a, b, c);
    auto root = root_of_square_in_letters(discriminant);
    const bool is_square = !root.is_null();
    if (is_square) {
        discriminant = SymEngine::pow(root, SymEngine::integer(2));
    } else {
        root = SymEngine::sqrt(discriminant);
    }
    const auto twice_a = SymEngine::mul(SymEngine::integer(2), a);
    const auto over_twice_a = [&](const Expr &top) {
        const auto value = SymEngine::div(top, twice_a);
        return is_square ? fraction_in_letters(value) : SymEngine::expand(value);
    };
    const auto roots = distinct_roots({
        over_twice_a(SymEngine::sub(SymEngine::neg(b), root)),
        over_twice_a(SymEngine::add(SymEngine::neg(b), root)),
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

} // namespace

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

static bool is_root(const Expr &poly, const Var &x, const Expr &candidate)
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
    const auto last = SymEngine::mul(coefficients.back(), scale);
    const bool is_small = small_integer(SymEngine::mul(coefficients.front(), scale), constant) && small_integer(last, leading);
    const auto ps = is_small ? divisors(constant) : std::vector<long long>{};
    const auto qs = is_small ? divisors(leading) : std::vector<long long>{};
    if (!is_small || ps.size() * qs.size() > 2000) {
        // A rational root times the leading coefficient is a whole number.
        for (const auto &root : precise_roots(poly, x)) {
            const auto half = SymEngine::rational(1, 2);
            const auto candidate = SymEngine::div(SymEngine::floor(SymEngine::add(SymEngine::mul(root, last), half)), last);
            if (is_root(poly, x, candidate)) {
                return candidate;
            }
        }
        return Expr();
    }
    constexpr std::size_t few = 30;
    const bool is_filtered = ps.size() * qs.size() > few;
    const auto near = is_filtered ? decimal_roots(poly, x) : std::vector<Expr>{};
    const auto is_near = [&](double value) {
        return std::any_of(near.begin(), near.end(), [&](const auto &root) {
            return std::abs(SymEngine::eval_double(*root) - value) <= 1e-9 * (1 + std::abs(value));
        });
    };
    for (const auto p : ps) {
        for (const auto q : qs) {
            for (const auto sign : {1LL, -1LL}) {
                if (is_filtered && !is_near(static_cast<double>(sign * p) / static_cast<double>(q))) {
                    continue;
                }
                const auto candidate = SymEngine::div(SymEngine::integer(sign * p), SymEngine::integer(q));
                if (is_root(poly, x, candidate)) {
                    return candidate;
                }
            }
        }
    }
    return Expr();
}

Expr divide_by_root(const Expr &poly, const Var &x, const Expr &root)
{
    const auto expanded = SymEngine::expand(poly);
    Expr carry = SymEngine::zero;
    Expr quotient = SymEngine::zero;
    for (int k = polynomial_degree(expanded, x); k >= 1; --k) {
        carry = fraction_in_letters(SymEngine::add(coefficient_of(expanded, x, k), SymEngine::mul(carry, root)));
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
    const bool subtract = SymEngine::is_a<SymEngine::Add>(*coefficient) || str(coefficient)[0] != '-';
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

// `quotient` is the left side without its divisor, which decimals leave as 1.0*x.
void divide_both_sides(Expr &lhs, Expr &rhs, const Expr &divisor, const Expr &quotient, const Var &x, StepTrace &trace)
{
    const auto shown = wrap(ordered(lhs, x)) + "/" + wrap(str(divisor)) + " = "
        + wrap(ordered(rhs, x)) + "/" + wrap(str(divisor));
    trace.operation("divide_both_sides", equation_str(lhs, rhs, x), shown, str(divisor));
    lhs = quotient;
    rhs = SymEngine::expand(SymEngine::div(rhs, divisor));
    trace.add("simplify", shown, equation_str(lhs, rhs, x), true);
}

void divide_out_coefficient(Expr &lhs, Expr &rhs, const Expr &coefficient, const Expr &quotient, const Var &x, StepTrace &trace)
{
    if (is_unit(coefficient)) {
        return;
    }
    if (SymEngine::is_a<SymEngine::Rational>(*coefficient) || eq(*coefficient, *SymEngine::minus_one)) {
        multiply_both_sides(lhs, rhs, SymEngine::div(SymEngine::one, coefficient), x, trace);
    } else {
        divide_both_sides(lhs, rhs, coefficient, quotient, x, trace);
    }
}

void move_to_left(Expr &lhs, Expr &rhs, int degree, const Var &x, StepTrace &trace)
{
    for (int each = degree; each > 0; --each) {
        const auto on_right = coefficient_of(rhs, x, each);
        if (!eq(*on_right, *SymEngine::zero)) {
            cancel_on_both_sides(lhs, rhs, on_right, each, x, trace);
        }
    }
    const auto constant = coefficient_of(lhs, x, 0);
    if (!eq(*constant, *SymEngine::zero)) {
        cancel_on_both_sides(lhs, rhs, constant, 0, x, trace);
    }
}

void swap_sides(Expr &lhs, Expr &rhs, const Var &x, StepTrace &trace)
{
    trace.add("swap_sides", equation_str(lhs, rhs, x), equation_str(rhs, lhs, x), true);
    std::swap(lhs, rhs);
}

// Leaves `x**power` alone on the left: its terms move left, constants move
// right, and its coefficient is divided out.
void isolate_power(Expr &lhs, Expr &rhs, int power, const Var &x, StepTrace &trace)
{
    if (eq(*coefficient_of(lhs, x, power), *SymEngine::zero)) {
        swap_sides(lhs, rhs, x, trace);
    }
    move_to_left(lhs, rhs, std::max(polynomial_degree(rhs, x), power), x, trace);
    divide_out_coefficient(
        lhs, rhs, coefficient_of(lhs, x, power), SymEngine::pow(x, SymEngine::integer(power)), x, trace
    );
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
    const auto exact = root_of_square_in_letters(rhs);
    const auto root = exact.is_null() ? SymEngine::sqrt(rhs) : exact;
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

Expr exact_root(const Expr &square)
{
    const auto in_letters = root_of_square_in_letters(square);
    if (!in_letters.is_null()) {
        return in_letters;
    }
    const auto root = SymEngine::sqrt(square);
    return is_rational(root) ? root : Expr();
}

// 2*3 = 6, 2 + 3 = 5
std::string pair_str(const Expr &m, const Expr &n, const Expr &product, const Expr &sum)
{
    return wrap(str(m)) + "*" + wrap(str(n)) + " = " + str(product) + ", " + str(m) + " + " + wrap(str(n)) + " = " + str(sum);
}

// The pairs that multiply to `product`, with the signs that `sum` asks for, up to
// the one that adds to it.
boost::json::array tried_pairs(const Expr &product, const Expr &sum, const Expr &m, const Expr &n)
{
    constexpr std::size_t shown = 8;
    std::vector<std::pair<long long, long long>> pairs;
    long long whole = 0;
    long long total = 0;
    if (small_integer(product, whole) && small_integer(sum, total)) {
        auto found = divisors(whole);
        std::sort(found.begin(), found.end());
        const long long side = total < 0 ? -1 : 1;
        for (const auto each : found) {
            const auto other = (whole < 0 ? -whole : whole) / each;
            const auto small = (whole < 0 ? -side : side) * each;
            pairs.push_back(std::minmax(small, side * other));
            if (small + side * other == total) {
                break;
            }
        }
    }
    if (pairs.empty()) {
        return {{str(m), str(n)}};
    }
    boost::json::array out;
    for (auto i = pairs.size() > shown ? pairs.size() - shown : 0; i < pairs.size(); ++i) {
        out.push_back({std::to_string(pairs[i].first), std::to_string(pairs[i].second)});
    }
    return out;
}

std::string sum_str(const std::vector<std::string> &terms)
{
    std::string out;
    for (const auto &term : terms) {
        const bool negative = term[0] == '-';
        out += out.empty() ? term : (negative ? " - " : " + ") + (negative ? term.substr(1) : term);
    }
    return out;
}

// x - a, with the variable first also next to letters.
std::string line_str(const Expr &line, const Var &x)
{
    const auto constant = coefficient_of(line, x, 0);
    const auto first = str(SymEngine::mul(coefficient_of(line, x, 1), x));
    return eq(*constant, *SymEngine::zero) ? first : sum_str({first, str(constant)});
}

std::vector<Expr> roots_of_factors(const std::vector<Expr> &factors, const std::string &product, const Var &x, StepTrace &trace)
{
    std::string equations;
    std::vector<Expr> roots;
    for (const auto &factor : factors) {
        equations += (equations.empty() ? "" : ", ") + line_str(factor, x) + " = 0";
        roots.push_back(SymEngine::expand(SymEngine::div(
            SymEngine::neg(coefficient_of(factor, x, 0)), coefficient_of(factor, x, 1)
        )));
    }
    trace.add("zero_product", product, equations, true);
    trace.add("solve_each_equation", equations, roots_str(x, roots));
    return roots;
}

// Leaves whole coefficients without a common factor, and that of x**2 positive.
void clear_coefficients(Expr &poly, const Var &x, StepTrace &trace)
{
    const auto coefficients = coefficients_of(poly, x);
    if (!std::all_of(coefficients.begin(), coefficients.end(), is_rational)) {
        return;
    }
    Expr zero = SymEngine::zero;
    SymEngine::RCP<const SymEngine::Integer> times = SymEngine::integer(1);
    for (const auto &each : coefficients) {
        Expr top;
        Expr bottom;
        SymEngine::as_numer_denom(each, SymEngine::outArg(top), SymEngine::outArg(bottom));
        times = SymEngine::lcm(*times, SymEngine::down_cast<const SymEngine::Integer &>(*bottom));
    }
    if (!is_unit(times)) {
        multiply_both_sides(poly, zero, times, x, trace);
    }
    SymEngine::RCP<const SymEngine::Integer> common = SymEngine::integer(0);
    for (const auto &each : coefficients_of(poly, x)) {
        common = SymEngine::gcd(*common, SymEngine::down_cast<const SymEngine::Integer &>(*each));
    }
    const Expr divisor = is_negative_number(coefficient_of(poly, x, 2)) ? SymEngine::neg(common) : Expr(common);
    divide_out_coefficient(poly, zero, divisor, SymEngine::expand(SymEngine::div(poly, divisor)), x, trace);
}

std::vector<Expr> solve_by_factoring(Expr lhs, Expr rhs, const Var &x, StepTrace &trace)
{
    if (!SymEngine::has_symbol(*lhs, *x)) {
        swap_sides(lhs, rhs, x, trace);
    }
    auto poly = SymEngine::expand(SymEngine::sub(lhs, rhs));
    if (!eq(*rhs, *SymEngine::zero)) {
        trace.add("move_terms", equation_str(lhs, rhs, x), equation_str(poly, SymEngine::zero, x), true);
    }
    clear_coefficients(poly, x, trace);
    const auto a = coefficient_of(poly, x, 2);
    const auto b = coefficient_of(poly, x, 1);
    const auto c = coefficient_of(poly, x, 0);
    const auto shown = equation_str(poly, SymEngine::zero, x);
    const auto times = [&](const Expr &first, const Expr &second) {
        return wrap(line_str(first, x)) + "*" + wrap(line_str(second, x));
    };
    const auto line = [&](const Expr &slope, const Expr &constant) {
        return SymEngine::add(SymEngine::mul(slope, x), constant);
    };

    if (eq(*c, *SymEngine::zero)) {
        if (eq(*b, *SymEngine::zero)) {
            return roots_of_factors({x}, shown, x, trace);
        }
        const auto rest = line(a, b);
        const auto product = times(x, rest) + " = 0";
        trace.add("common_factor", shown, product, true);
        return roots_of_factors({x, rest}, product, x, trace);
    }
    if (eq(*b, *SymEngine::zero)) {
        const auto first = exact_root(a);
        const auto second = exact_root(SymEngine::neg(c));
        if (first.is_null() || second.is_null()) {
            throw SymEngine::NotImplementedError("the equation has no rational factors");
        }
        const auto less = line(first, SymEngine::neg(second));
        const auto more = line(first, second);
        const auto product = times(less, more) + " = 0";
        trace.add("factor_difference_of_squares", shown, product, true);
        trace.set_data(trace.size() - 1, {{"first", str(SymEngine::mul(first, x))}, {"second", str(second)}});
        return roots_of_factors({less, more}, product, x, trace);
    }

    const bool has_letters = SymEngine::free_symbols(*poly).size() > 1;
    const auto root = exact_root(SymEngine::expand(discriminant_of(a, b, c)));
    if (root.is_null() || (has_letters ? !is_unit(a) : !is_rational(a) || !is_rational(b) || !is_rational(c))) {
        throw SymEngine::NotImplementedError("the equation has no rational factors");
    }
    const auto half = SymEngine::rational(1, 2);
    const auto m = SymEngine::expand(SymEngine::mul(half, SymEngine::sub(b, root)));
    const auto n = SymEngine::expand(SymEngine::mul(half, SymEngine::add(b, root)));
    const auto product = SymEngine::expand(SymEngine::mul(a, c));
    trace.add("factor_pair", shown, pair_str(m, n, product, b), true);
    trace.set_data(trace.size() - 1, {{"product", str(product)}, {"sum", str(b)}, {"pairs", tried_pairs(product, b, m, n)}});

    const Expr common = is_unit(a) ? a
                                   : Expr(SymEngine::gcd(
                                         SymEngine::down_cast<const SymEngine::Integer &>(*a),
                                         SymEngine::down_cast<const SymEngine::Integer &>(*m)
                                     ));
    const Expr over = SymEngine::mul(common, x);
    const auto under = SymEngine::expand(SymEngine::div(SymEngine::mul(n, common), a));
    const auto slope = SymEngine::div(a, common);
    const auto constant = SymEngine::expand(SymEngine::div(m, common));
    const auto first = line(slope, constant);
    const auto second = line(common, under);
    const auto cell = [&](const Expr &coefficient, int power) {
        return ordered(SymEngine::mul(coefficient, SymEngine::pow(x, SymEngine::integer(power))), x);
    };
    const std::vector<std::string> cells{cell(a, 2), cell(m, 1), cell(n, 1), cell(c, 0)};
    const auto split = sum_str(cells) + " = 0";
    trace.add("split_middle_term", shown, split, true);
    trace.set_data(trace.size() - 1, {
        {"cells", boost::json::value_from(cells)},
        {"across", {str(SymEngine::mul(slope, x)), str(constant)}},
        {"down", {str(over), str(under)}},
    });
    const auto group = [&](const Expr &outside) {
        const auto text = str(outside);
        return (SymEngine::is_a<SymEngine::Add>(*outside) ? wrap(text) : text) + "*" + wrap(line_str(first, x));
    };
    const auto grouped = sum_str({group(over), group(under)}) + " = 0";
    trace.add("group_terms", split, grouped, true);
    const bool is_square = eq(*first, *second);
    const auto factored = (is_square ? wrap(line_str(first, x)) + "**2" : times(first, second)) + " = 0";
    trace.add("common_factor", grouped, factored, true);
    return roots_of_factors(is_square ? std::vector<Expr>{first} : std::vector<Expr>{first, second}, factored, x, trace);
}

std::vector<Expr> solve_by_completing_square(Expr lhs, Expr rhs, const Var &x, StepTrace &trace)
{
    if (eq(*coefficient_of(SymEngine::expand(SymEngine::sub(lhs, rhs)), x, 1), *SymEngine::zero)) {
        throw SymEngine::NotImplementedError("the equation has no term to complete the square with");
    }
    if (eq(*coefficient_of(lhs, x, 2), *SymEngine::zero)) {
        swap_sides(lhs, rhs, x, trace);
    }
    move_to_left(lhs, rhs, 2, x, trace);
    const auto a = coefficient_of(lhs, x, 2);
    divide_out_coefficient(lhs, rhs, a, SymEngine::expand(SymEngine::div(lhs, a)), x, trace);

    const auto b = coefficient_of(lhs, x, 1);
    const auto half = SymEngine::expand(SymEngine::div(b, SymEngine::integer(2)));
    const auto square = SymEngine::expand(SymEngine::pow(half, SymEngine::integer(2)));
    const auto before = equation_str(lhs, rhs, x);
    lhs = SymEngine::add(lhs, square);
    const auto added = ordered(lhs, x) + " = " + str(rhs) + " + " + term_str(str(square));
    trace.operation("complete_square_both_sides", before, added, str(square));
    trace.set_data(trace.size() - 1, {{"linear", str(b)}, {"half", str(half)}, {"square", str(square)}});
    rhs = SymEngine::expand(SymEngine::add(rhs, square));
    const auto line = SymEngine::add(x, half);
    const auto simple = equation_str(lhs, rhs, x);
    trace.add("simplify", added, simple);
    const auto squared = wrap(line_str(line, x)) + "**2 = " + str(rhs);
    trace.add("perfect_square_trinomial", simple, squared, true);
    trace.set_data(trace.size() - 1, {{"first", x->get_name()}, {"second", str(half)}});

    const auto equals = [&](const std::string &value) { return line_str(line, x) + " = " + value; };
    if (eq(*rhs, *SymEngine::zero)) {
        trace.add("square_root_both_sides", squared, equals("0"), true);
        const std::vector<Expr> roots{SymEngine::neg(half)};
        trace.add("solve_each_equation", equals("0"), roots_str(x, roots), true);
        return roots;
    }
    const auto exact = root_of_square_in_letters(rhs);
    const auto root = exact.is_null() ? SymEngine::sqrt(rhs) : exact;
    if (is_negative_number(rhs)) {
        trace.add("no_real_roots", "sqrt(" + str(rhs) + ")", str(root), true);
    }
    const auto both = equals("-sqrt(" + str(rhs) + ")") + ", " + equals("sqrt(" + str(rhs) + ")");
    const auto known = equals(str(SymEngine::neg(root))) + ", " + equals(str(root));
    trace.add("square_root_both_sides", squared, both, true);
    trace.add("simplify", both, known);
    const auto roots = distinct_roots({
        SymEngine::expand(SymEngine::sub(SymEngine::neg(half), root)), SymEngine::expand(SymEngine::sub(root, half)),
    });
    trace.add("solve_each_equation", known, roots_str(x, roots), true);
    return roots;
}

std::vector<Expr> solve_quadratic_by(QuadraticMethod method, const Expr &lhs, const Expr &rhs, const Var &x, StepTrace &trace)
{
    if (method == QuadraticMethod::factoring) {
        return solve_by_factoring(lhs, rhs, x, trace);
    }
    if (method == QuadraticMethod::completing_square) {
        return solve_by_completing_square(lhs, rhs, x, trace);
    }
    const auto zero_form = SymEngine::expand(SymEngine::sub(lhs, rhs));
    if (!eq(*rhs, *SymEngine::zero)) {
        trace.add("move_terms", equation_str(lhs, rhs, x), equation_str(zero_form, SymEngine::zero, x), true);
    }
    return quadratic_roots(
        coefficient_of(zero_form, x, 2), coefficient_of(zero_form, x, 1), coefficient_of(zero_form, x, 0), x, &trace
    );
}

void trace_binomial(const Expr &poly, const Var &x, const std::vector<Expr> &roots, StepTrace &trace)
{
    const auto degree = polynomial_degree(poly, x);
    Expr left = poly;
    Expr right = SymEngine::zero;
    isolate_power(left, right, degree, x, trace);
    trace.add("nth_root_both_sides", equation_str(left, right, x), roots_str(x, roots), true);
}

// Also a for x**3 - a**3.
Expr root_to_divide_out(const Expr &poly, const Var &x, const std::vector<Expr> &coefficients)
{
    const auto root = rational_root(poly, x, coefficients);
    if (!root.is_null()) {
        return root;
    }
    const auto found = root_in_letters(SymEngine::expand(poly), x);
    if (!found) {
        return Expr();
    }
    return fraction_in_letters(SymEngine::div(found->first, found->second));
}

Expr divide_out(const Expr &poly, const Var &x, const Expr &root, StepTrace *trace)
{
    const auto quotient = divide_by_root(poly, x, root);
    if (trace == nullptr) {
        return quotient;
    }
    if (!eq(*root, *SymEngine::zero)) {
        trace->add("rational_root_test", replace_symbol(ordered(poly, x), x->get_name(), str(root)), "0", true);
    }
    const auto divisor = SymEngine::sub(x, root);
    trace->add(
        "polynomial_division", wrap(ordered(poly, x)) + "/" + wrap(ordered(divisor, x)), ordered(quotient, x), true
    );
    trace->set_data(trace->size() - 1, divide_polynomials(poly, divisor, x, nullptr).data);
    return quotient;
}

bool roots_by_factors(const Expr &poly, const Var &x, std::vector<Expr> &roots, StepTrace &trace)
{
    const auto add = [&](const std::vector<Expr> &found) {
        roots.insert(roots.end(), found.begin(), found.end());
        return true;
    };
    const auto coefficients = coefficients_of(poly, x);
    const auto degree = coefficients.size() - 1;
    if (degree <= 2) {
        return add(degree == 1 ? solve_linear(poly, SymEngine::zero, x, trace) : solve_quadratic(poly, SymEngine::zero, x, trace));
    }
    std::size_t lowest = 0;
    while (eq(*coefficients[lowest], *SymEngine::zero)) {
        ++lowest;
    }
    std::vector<Expr> found{SymEngine::zero};
    if (lowest == degree || binomial_roots(poly, x, found)) {
        trace_binomial(poly, x, found, trace);
        return add(found);
    }
    const Expr power = SymEngine::pow(x, SymEngine::integer(static_cast<long>(lowest)));
    auto factor = lowest > 0 ? power : binomial_factor(poly, x);
    if (factor.is_null()) {
        const auto root = root_to_divide_out(poly, x, coefficients);
        if (!root.is_null()) {
            roots.push_back(root);
            return roots_by_factors(divide_out(poly, x, root, &trace), x, roots, trace);
        }
        factor = quadratic_factor(poly, x);
    }
    if (!factor.is_null()) {
        const auto rest = lowest > 0
            ? polynomial_from({coefficients.begin() + static_cast<std::ptrdiff_t>(lowest), coefficients.end()}, x)
            : divide_polynomials(poly, factor, x, nullptr).quotient;
        const auto product = wrap(ordered(factor, x)) + "*" + wrap(ordered(rest, x)) + " = 0";
        trace.add(lowest > 0 ? "common_factor" : "factor", ordered(poly, x) + " = 0", product, true);
        trace.add("zero_product", product, ordered(factor, x) + " = 0, " + ordered(rest, x) + " = 0", true);
        return roots_by_factors(factor, x, roots, trace) && roots_by_factors(rest, x, roots, trace);
    }
    if (degree > 4) {
        return false;
    }
    const auto solved = SymEngine::solve(poly, x);
    if (!SymEngine::is_a<SymEngine::FiniteSet>(*solved)) {
        return false;
    }
    found = solved->get_args();
    trace.add("solve_polynomial", ordered(poly, x) + " = 0", roots_str(x, found), true);
    return add(found);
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
    if (degree > 4) {
        std::vector<Expr> all;
        StepTrace steps;
        if (!roots_by_factors(current, x, all, steps)) {
            return false;
        }
        roots = distinct_roots(all);
        if (trace != nullptr) {
            trace->append(steps);
        }
        return true;
    }
    std::vector<Expr> found;
    while (degree > 2) {
        std::vector<Expr> coefficients;
        for (int k = 0; k <= degree; ++k) {
            coefficients.push_back(coefficient_of(current, x, k));
        }
        const auto root = root_to_divide_out(current, x, coefficients);
        if (root.is_null()) {
            return false;
        }
        found.push_back(root);
        current = divide_out(current, x, root, trace);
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

namespace
{

// Read off the structure, so (x + 1)**100000 is turned down before anything
// expands it.
double degree_bound(const Expr &poly, const Var &x)
{
    if (eq(*poly, *x)) {
        return 1;
    }
    double bound = 0;
    if (SymEngine::is_a<SymEngine::Pow>(*poly)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(*poly);
        const auto base = degree_bound(power.get_base(), x);
        return base == 0 ? 0 : base * SymEngine::eval_double(*power.get_exp());
    }
    for (const auto &arg : poly->get_args()) {
        const auto inner = degree_bound(arg, x);
        bound = SymEngine::is_a<SymEngine::Mul>(*poly) ? bound + inner : std::max(bound, inner);
    }
    return bound;
}

bool has_decimal(const Expr &expr)
{
    if (SymEngine::is_a_Number(*expr)) {
        return !SymEngine::down_cast<const SymEngine::Number &>(*expr).is_exact();
    }
    const auto args = expr->get_args();
    return std::any_of(args.begin(), args.end(), has_decimal);
}

} // namespace

std::vector<Expr> coefficients_of(const Expr &poly, const Var &x)
{
    const auto expanded = expand_polynomial(poly, x);
    std::vector<Expr> coefficients;
    if (!eq(*expanded, *SymEngine::zero)) {
        for (int power = 0; power <= polynomial_degree(expanded, x); ++power) {
            coefficients.push_back(coefficient_of(expanded, x, power));
        }
    }
    return coefficients;
}

Expr polynomial_from(const std::vector<Expr> &coefficients, const Var &x)
{
    Expr sum = SymEngine::zero;
    for (std::size_t power = 0; power < coefficients.size(); ++power) {
        sum = SymEngine::add(
            sum,
            SymEngine::mul(coefficients[power], SymEngine::pow(x, SymEngine::integer(static_cast<long>(power))))
        );
    }
    return sum;
}

namespace
{

// One entry per power, highest first; null above the polynomial and below
// `lowest`, where long division writes nothing.
boost::json::array coefficient_row(const std::vector<Expr> &coefficients, std::size_t width, std::size_t lowest)
{
    boost::json::array row;
    for (auto power = width; power-- > 0;) {
        if (power < coefficients.size() && power >= lowest) {
            row.push_back(boost::json::value(str(coefficients[power])));
        } else if (power == 0 && coefficients.empty()) {
            row.push_back(boost::json::value("0"));
        } else {
            row.push_back(nullptr);
        }
    }
    return row;
}

std::string division_str(const std::string &quotient, const std::string &remainder, const std::string &divisor)
{
    if (remainder == "0") {
        return quotient;
    }
    const bool negative = remainder[0] == '-' && remainder.find(' ') == std::string::npos;
    return quotient + (negative ? " - " + wrap(remainder.substr(1)) : " + " + wrap(remainder)) + "/" + wrap(divisor);
}

} // namespace

Expr expand_polynomial(const Expr &poly, const Var &x)
{
    if (!SymEngine::is_polynomial(*poly, SymEngine::set_basic{x})) {
        throw SymEngine::NotImplementedError("Only polynomials can be divided");
    }
    if (degree_bound(poly, x) > 64) {
        throw SymEngine::NotImplementedError("Polynomials of degree above 64 are not supported");
    }
    return SymEngine::expand(poly);
}

PolynomialDivision divide_polynomials(const Expr &dividend, const Expr &divisor, const Var &x, StepTrace *trace)
{
    if (has_decimal(dividend) || has_decimal(divisor)) {
        throw SymEngine::NotImplementedError("Decimal coefficients are approximate: write 1/2 instead of 0.5");
    }
    auto rest = coefficients_of(dividend, x);
    const auto by = coefficients_of(divisor, x);
    if (by.empty()) {
        throw SymEngine::DivisionByZeroError("Division by zero");
    }
    if (SymEngine::is_a<SymEngine::Add>(*by.back())) {
        throw SymEngine::NotImplementedError("The leading coefficient of the divisor must be a single term");
    }

    const auto shown = [&](const std::vector<Expr> &coefficients) {
        return ordered(polynomial_from(coefficients, x), x);
    };
    const auto leading = [&](const std::vector<Expr> &coefficients) {
        auto term = std::vector<Expr>(coefficients.size(), SymEngine::zero);
        term.back() = coefficients.back();
        return shown(term);
    };
    const auto width = rest.size();
    const auto dividend_text = shown(rest);
    const auto divisor_text = shown(by);
    PolynomialDivision division;
    division.data["dividend"] = coefficient_row(rest, std::max<std::size_t>(width, 1), 0);
    division.data["divisor"] = coefficient_row(by, by.size(), 0);

    std::vector<Expr> quotient(width < by.size() ? 0 : width - by.size() + 1, SymEngine::zero);
    boost::json::array rounds;
    while (rest.size() >= by.size()) {
        const auto power = rest.size() - by.size();
        std::vector<Expr> term(power + 1, SymEngine::zero);
        term[power] = quotient[power] = SymEngine::expand(SymEngine::div(rest.back(), by.back()));
        std::vector<Expr> product(power, SymEngine::zero);
        for (const auto &coefficient : by) {
            product.push_back(SymEngine::expand(SymEngine::mul(term[power], coefficient)));
        }
        const std::vector<Expr> before = rest;
        rest.pop_back();
        for (std::size_t i = 0; i < rest.size(); ++i) {
            rest[i] = SymEngine::expand(SymEngine::sub(rest[i], product[i]));
        }
        while (!rest.empty() && eq(*rest.back(), *SymEngine::zero)) {
            rest.pop_back();
        }
        if (trace != nullptr) {
            trace->add("divide_leading_terms", wrap(leading(before)) + "/" + wrap(leading(by)), shown(term), true);
            trace->add("multiply_by_divisor", wrap(shown(term)) + "*" + wrap(divisor_text), shown(product), true);
            trace->add("subtract_product", shown(before) + " - " + wrap(shown(product)), shown(rest), true);
        }
        rounds.push_back({
            {"product", coefficient_row(product, width, power)},
            {"rest", coefficient_row(rest, width, 0)},
        });
    }
    division.data["quotient"] = coefficient_row(quotient, std::max<std::size_t>(quotient.size(), 1), 0);
    division.data["rounds"] = std::move(rounds);
    division.quotient = polynomial_from(quotient, x);
    division.remainder = polynomial_from(rest, x);
    if (trace != nullptr && !quotient.empty()) {
        trace->add(
            "polynomial_division",
            wrap(dividend_text) + "/" + wrap(divisor_text),
            division_str(shown(quotient), shown(rest), divisor_text),
            true
        );
        trace->set_data(trace->size() - 1, division.data);
    }
    return division;
}

namespace
{

constexpr long letter_tries = 24;

SymEngine::map_basic_basic tried_values(const SymEngine::set_basic &letters, long k)
{
    SymEngine::map_basic_basic values;
    for (const auto &letter : letters) {
        const auto top = (k * 37 + static_cast<long>(values.size()) * 53 + 59) % 97 - 48;
        // Never a round number: sqrt(a) - 1 is 0 for a = 1.
        values[letter] = SymEngine::div(SymEngine::integer(101 * top + 37), SymEngine::integer(101 * (3 + k % 5) + 2));
    }
    return values;
}

// Whether 1 - sqrt(2 - a) - (2 - sqrt(8 - 4*a))/2 can be 0, by its values where
// the letters make it real. True too when none of those tried does.
bool may_be_zero(const Expr &expr, const Var &x)
{
    const auto letters = SymEngine::free_symbols(*expr);
    bool is_ever_real = letters.empty();
    for (long k = 0; k < letter_tries && !letters.empty(); ++k) {
        const auto sign = sign_near(expr->subs(tried_values(letters, k)), x, {SymEngine::zero});
        if (sign && *sign == 0) {
            return true;
        }
        is_ever_real = is_ever_real || sign;
    }
    return !is_ever_real;
}

bool is_always_one_of(const Expr &candidate, const std::vector<Expr> &roots, const Var &x)
{
    Expr product = SymEngine::one;
    for (const auto &root : roots) {
        product = SymEngine::mul(product, SymEngine::sub(candidate, root));
    }
    const auto letters = SymEngine::free_symbols(*product);
    bool is_ever_real = false;
    for (long k = 0; k < (letters.empty() ? 1 : letter_tries); ++k) {
        const auto sign = sign_near(product->subs(tried_values(letters, k)), x, {SymEngine::zero});
        if (sign && *sign != 0) {
            return false;
        }
        is_ever_real = is_ever_real || sign;
    }
    return is_ever_real;
}

} // namespace

ZeroInLetters zero_in_letters(const Expr &expr)
{
    const auto letters = SymEngine::free_symbols(*expr);
    bool is_ever_zero = false;
    bool is_ever_not = letters.empty();
    for (long k = 0; k < letter_tries && !letters.empty(); ++k) {
        try {
            const auto size = std::abs(SymEngine::eval_complex_double(*expr->subs(tried_values(letters, k))));
            is_ever_zero = is_ever_zero || size < 1e-7;
            is_ever_not = is_ever_not || size >= 1e-7;
        } catch (const SymEngine::SymEngineException &) {
        }
    }
    return !is_ever_zero ? ZeroInLetters::never : is_ever_not ? ZeroInLetters::sometimes : ZeroInLetters::always;
}

static bool is_same_root(const Expr &root, const Expr &candidate)
{
    return !are_apart(root, candidate)
        && (equivalent(root, candidate) || is_zero_to_100_digits(SymEngine::sub(root, candidate)));
}

void check_roots(
    const std::vector<Expr> &candidates,
    const std::vector<Expr> &roots,
    const Var &x,
    StepTrace &trace
)
{
    bool is_simplified = false;
    for (const auto &root : roots) {
        bool found = std::any_of(candidates.begin(), candidates.end(), [&](const auto &candidate) { return is_same_root(root, candidate); });
        if (!found) {
            is_simplified = true;
            found = std::any_of(candidates.begin(), candidates.end(), [&](const auto &candidate) {
                return may_be_zero(SymEngine::sub(root, candidate), x);
            });
        }
        if (!found) {
            throw std::runtime_error("solve trace disagrees with the result");
        }
    }
    const auto distinct = distinct_roots(candidates);
    const bool is_shorter = roots.size() < distinct.size();
    is_simplified = is_simplified && std::all_of(distinct.begin(), distinct.end(), [&](const auto &candidate) {
        return !is_shorter || is_always_one_of(candidate, roots, x);
    });
    if (is_simplified && roots.size() <= distinct.size()) {
        trace.add("simplify", roots_str(x, candidates), roots_str(x, roots), true);
    } else if (is_shorter) {
        trace.add("discard_roots", roots_str(x, candidates), roots_str(x, roots), true);
    }
}

// x = 1 + sqrt(3)*sqrt(35) as x = 1 + sqrt(105), when that is the result.
static void write_as_result(const std::vector<Expr> &found, const std::vector<Expr> &roots, const Var &x, StepTrace &trace)
{
    std::vector<Expr> written;
    for (const auto &each : found) {
        const auto same = std::find_if(roots.begin(), roots.end(), [&](const auto &root) { return is_same_root(root, each); });
        if (same == roots.end()) {
            return;
        }
        written.push_back(*same);
    }
    trace.add("simplify", roots_str(x, found), roots_str(x, written));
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

bool simple_roots(const Expr &poly, const Var &x, std::vector<Expr> &roots)
{
    const auto degree = polynomial_degree(poly, x);
    const bool is_factored = degree >= 3
        || (degree == 2
            && !root_of_square_in_letters(
                    discriminant_of(coefficient_of(poly, x, 2), coefficient_of(poly, x, 1), coefficient_of(poly, x, 0))
            ).is_null());
    return binomial_roots(poly, x, roots) || (is_factored && factor_polynomial_roots(poly, x, roots, nullptr));
}

std::vector<Expr> polynomial_roots(const Expr &poly, const Var &x)
{
    const auto expanded = SymEngine::expand(poly);
    std::vector<Expr> roots;
    if (!SymEngine::has_symbol(*expanded, *x)) {
        return roots;
    }
    if (simple_roots(expanded, x, roots)) {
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
    const auto approx = complex_value(root);
    // The radicals of a quartic cancel out: a real root of
    // x**4 - x**3 + 5*x**2 + 3*x - 3 comes with an imaginary part of 2e-11.
    const bool numerically_real = std::abs(approx.imag()) <= 1e-6 * (1 + std::abs(approx.real()));
    if (!numerically_real) {
        return false;
    }
    if (!is_real(root) || !std::isfinite(SymEngine::eval_double(*root))) {
        throw SymEngine::NotImplementedError(
            "a real root is only known through complex radicals; math_sdk_solve_numeric finds it as a decimal"
        );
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

} // namespace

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
        if (!is_real(root) || (has_decimal(root) && !has_decimal(lhs) && !has_decimal(rhs))) {
            continue;
        }
        const SymEngine::map_basic_basic at{{x, root}};
        const auto left = SymEngine::expand(substitute_real(lhs, at));
        const auto right = SymEngine::expand(substitute_real(rhs, at));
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
    for (std::size_t i = 0; i < denominators.size(); ++i) {
        SymEngine::as_numer_denom(denominators[i], SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        const auto parts = numerator->get_args();
        if (SymEngine::is_a<SymEngine::Mul>(*numerator)) {
            denominators.insert(denominators.end(), parts.begin(), parts.end());
            continue;
        }
        if (SymEngine::is_a<SymEngine::Pow>(*numerator) && SymEngine::is_a_Number(*parts[1])) {
            denominators.push_back(parts[0]);
            continue;
        }
        const auto each = without_hidden_zeros(SymEngine::expand(numerator), x);
        if (!SymEngine::has_symbol(*each, *x)) {
            continue;
        }
        if (!SymEngine::is_polynomial(*each, {x})) {
            return false;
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
    if (!is_rational(leading) || !is_rational(constant) || eq(*constant, *SymEngine::zero)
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
    StepTrace &trace,
    bool verify,
    QuadraticMethod method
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
            const auto candidates = degree == 1 ? solve_linear(expanded_lhs, expanded_rhs, x, trace)
                : method != QuadraticMethod::any ? solve_quadratic_by(method, expanded_lhs, expanded_rhs, x, trace)
                                                 : solve_quadratic(expanded_lhs, expanded_rhs, x, trace);
            check_roots(candidates, roots, x, trace);
            if (method != QuadraticMethod::any) {
                write_as_result(candidates, roots, x, trace);
            }
            if (verify) {
                verify_roots(lhs, rhs, roots, x, trace);
            }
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
    } else if (degree == 2 && method != QuadraticMethod::any) {
        candidates = solve_quadratic_by(method, expanded, SymEngine::zero, x, trace);
    } else if (degree == 2) {
        candidates = quadratic_roots(
            coefficient_of(expanded, x, 2),
            coefficient_of(expanded, x, 1),
            coefficient_of(expanded, x, 0),
            x,
            &trace
        );
    } else if (binomial_roots(expanded, x, candidates)) {
        trace_binomial(expanded, x, candidates, trace);
    } else {
        const auto start = trace.size();
        bool is_factored = (degree <= 4 || std::none_of(roots.begin(), roots.end(), has_decimal))
            && factor_polynomial_roots(expanded, x, candidates, &trace);
        // The formula for degree 4 has 2000 characters, too many for roots that
        // are not in the result.
        const auto is_long = [](const auto &candidate) { return str(candidate).size() > 150; };
        if (is_factored && degree > 4 && roots.size() < candidates.size()
            && std::any_of(candidates.begin(), candidates.end(), is_long)) {
            trace.truncate(start);
            is_factored = false;
        }
        if (!is_factored) {
            candidates = roots;
            const auto coefficients = coefficients_of(expanded, x);
            if (degree <= 4 && std::all_of(coefficients.begin() + 1, coefficients.end() - 1, [](const auto &each) {
                    return eq(*each, *SymEngine::zero);
                })) {
                trace_binomial(expanded, x, candidates, trace);
            } else {
                trace.add("solve_polynomial", ordered(expanded, x) + " = 0", roots_str(x, candidates), true);
            }
        }
    }
    check_roots(candidates, roots, x, trace);
    if (method != QuadraticMethod::any) {
        write_as_result(candidates, roots, x, trace);
    }
    if (verify) {
        verify_roots(lhs, rhs, roots, x, trace);
    }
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
    if (n > 4 && n <= 10 && rational_entries(matrix)) {
        return trace_determinant_by_rows(matrix, trace);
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

static Expr trace_sarrus(const DenseMatrix &matrix, StepTrace &trace)
{
    DenseMatrix wide(3, 5);
    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned j = 0; j < 5; ++j) {
            wide.set(i, j, matrix.get(i, j % 3));
        }
    }
    trace.add("repeat_columns", "det(" + matrix_str(matrix) + ")", matrix_str(wide), true);
    trace.set_data(trace.size() - 1, {{"columns", 3}});
    const auto diagonals = [&](const char *rule, bool rises) {
        std::string products;
        boost::json::array listed;
        boost::json::array values;
        Expr sum = SymEngine::zero;
        for (unsigned j = 0; j < 3; ++j) {
            std::string product;
            boost::json::array entries;
            Expr value = SymEngine::one;
            for (unsigned i = 0; i < 3; ++i) {
                const auto entry = wide.get(rises ? 2 - i : i, j + i);
                product += (i == 0 ? "" : "*") + wrap(str(entry));
                entries.emplace_back(str(entry));
                value = SymEngine::mul(value, entry);
            }
            products += (j == 0 ? "" : " + ") + product;
            listed.push_back(std::move(entries));
            values.emplace_back(str(value));
            sum = SymEngine::add(sum, value);
        }
        trace.add(rule, products, str(sum), true);
        trace.set_data(trace.size() - 1, {{"diagonals", std::move(listed)}, {"products", std::move(values)}});
        return sum;
    };
    const auto falling = diagonals("falling_diagonals", false);
    const auto rising = diagonals("rising_diagonals", true);
    const auto value = SymEngine::sub(falling, rising);
    trace.add("subtract_diagonals", wrap(str(falling)) + " - " + wrap(str(rising)), str(value), true);
    return value;
}

Expr trace_determinant_by(DeterminantMethod method, const DenseMatrix &matrix, StepTrace &trace)
{
    const auto n = matrix.nrows();
    if (method == DeterminantMethod::sarrus && n == 3) {
        return trace_sarrus(matrix, trace);
    }
    if (method == DeterminantMethod::cofactors && (n == 3 || n == 4)) {
        return trace_determinant(matrix, trace);
    }
    if (method == DeterminantMethod::row_reduction && n >= 2 && n <= 10 && rational_entries(matrix)) {
        return trace_determinant_by_rows(matrix, trace);
    }
    throw SymEngine::NotImplementedError("the determinant does not have that method");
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

namespace
{

// `a*x + b*y = c`
struct LinearEquation
{
    Expr a;
    Expr b;
    Expr c;

    const Expr &of(int variable) const { return variable == 0 ? a : b; }
};

struct TwoByTwo
{
    const std::vector<std::string> &equations;
    const SymEngine::vec_sym &symbols;
    const SymEngine::vec_basic &solution;
    StepTrace &trace;

    std::string value_str(int variable) const
    {
        return symbols[variable]->get_name() + " = " + str(solution[variable]);
    }

    std::string linear_str(const LinearEquation &equation) const
    {
        const auto x_term = ordered(SymEngine::mul(equation.a, symbols[0]), symbols[0]);
        const auto y_term = ordered(SymEngine::mul(equation.b, symbols[1]), symbols[1]);
        std::string left;
        if (is_zero(equation.b)) {
            left = x_term;
        } else if (is_zero(equation.a)) {
            left = y_term;
        } else {
            left = x_term + (y_term[0] == '-' ? " - " + y_term.substr(1) : " + " + y_term);
        }
        return left + " = " + str(equation.c);
    }

    static bool is_zero(const Expr &value) { return eq(*value, *SymEngine::zero); }

    LinearEquation times(const LinearEquation &equation, const Expr &factor) const
    {
        if (is_unit(factor)) {
            return equation;
        }
        const LinearEquation result{
            SymEngine::mul(equation.a, factor),
            SymEngine::mul(equation.b, factor),
            SymEngine::mul(equation.c, factor),
        };
        trace.operation("multiply_equation", linear_str(equation), linear_str(result), str(factor));
        return result;
    }

    LinearEquation standard(int index) const
    {
        const auto sides = mathsdk::sides(equations[index]);
        const auto zero_form = SymEngine::expand(SymEngine::sub(sides.first, sides.second));
        LinearEquation result{
            coefficient_of(zero_form, symbols[0], 1),
            coefficient_of(zero_form, symbols[1], 1),
            SymEngine::zero,
        };
        const auto left = SymEngine::add(
            SymEngine::mul(result.a, symbols[0]),
            SymEngine::mul(result.b, symbols[1])
        );
        result.c = SymEngine::expand(SymEngine::sub(left, zero_form));
        if (!eq(*sides.first, *left) || !eq(*sides.second, *result.c)) {
            trace.add("standard_form", typed_equations({equations[index]}), linear_str(result));
        }
        SymEngine::RCP<const SymEngine::Integer> common = SymEngine::one;
        for (const auto &value : {result.a, result.b, result.c}) {
            Expr numerator;
            Expr denominator;
            SymEngine::as_numer_denom(value, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
            common = SymEngine::lcm(*common, SymEngine::down_cast<const SymEngine::Integer &>(*denominator));
        }
        return times(result, common);
    }

    void solve(const Expr &lhs, const Expr &rhs, int variable) const
    {
        const auto roots = solve_linear(lhs, rhs, symbols[variable], trace);
        if (!equivalent(roots.at(0), solution[variable])) {
            throw std::runtime_error("the traced method disagrees with SymEngine");
        }
    }

    void solve(const LinearEquation &equation, int variable) const
    {
        solve(SymEngine::mul(equation.of(variable), symbols[variable]), equation.c, variable);
    }

    // Puts the value already found for the other variable into `equation`.
    void back_substitute(const LinearEquation &equation, int variable) const
    {
        const int known = 1 - variable;
        if (is_zero(equation.of(known))) {
            solve(equation, variable);
            return;
        }
        const auto before = linear_str(equation);
        const auto shown = replace_symbol(before, symbols[known]->get_name(), str(solution[known]));
        trace.operation("substitute_value", before, shown, value_str(known));
        const auto lhs = SymEngine::add(
            SymEngine::mul(equation.of(known), solution[known]),
            SymEngine::mul(equation.of(variable), symbols[variable])
        );
        trace.add("simplify", shown, equation_str(lhs, equation.c, symbols[variable]));
        solve(lhs, equation.c, variable);
    }

    void verify() const
    {
        const SymEngine::map_basic_basic at{{symbols[0], solution[0]}, {symbols[1], solution[1]}};
        for (const auto &equation : equations) {
            auto shown = typed_equations({equation});
            for (int i = 0; i < 2; ++i) {
                shown = replace_symbol(shown, symbols[i]->get_name(), str(solution[i]));
            }
            const auto value = str(SymEngine::expand(SymEngine::subs(sides(equation).second, at)));
            trace.add("verify_solution", shown, value + " = " + value, true);
        }
    }

    void by_elimination() const
    {
        const LinearEquation first = standard(0);
        const LinearEquation second = standard(1);
        for (const int variable : {0, 1}) {
            for (const auto *equation : {&first, &second}) {
                if (is_zero(equation->of(1 - variable))) {
                    solve(*equation, variable);
                    back_substitute(equation == &first ? second : first, 1 - variable);
                    return;
                }
            }
        }

        struct Plan
        {
            int eliminated = 0;
            bool adds = false;
            Expr first_factor;
            Expr second_factor;
            std::tuple<int, long long, bool> cost;
        };
        std::optional<Plan> best;
        for (const int variable : {1, 0}) {
            const auto p = SymEngine::abs(first.of(variable));
            const auto q = SymEngine::abs(second.of(variable));
            const auto common = SymEngine::lcm(
                SymEngine::down_cast<const SymEngine::Integer &>(*p),
                SymEngine::down_cast<const SymEngine::Integer &>(*q)
            );
            Plan plan;
            plan.eliminated = variable;
            plan.adds = is_negative_number(first.of(variable)) != is_negative_number(second.of(variable));
            plan.first_factor = SymEngine::div(common, p);
            plan.second_factor = SymEngine::div(common, q);
            plan.cost = {
                (is_unit(plan.first_factor) ? 0 : 1) + (is_unit(plan.second_factor) ? 0 : 1),
                common->as_int(),
                !plan.adds,
            };
            if (!best || plan.cost < best->cost) {
                best = plan;
            }
        }

        const auto top = times(first, best->first_factor);
        const auto bottom = times(second, best->second_factor);
        const auto combine = [&](const Expr &a, const Expr &b) {
            return best->adds ? SymEngine::add(a, b) : SymEngine::sub(a, b);
        };
        const LinearEquation combined{
            combine(top.a, bottom.a),
            combine(top.b, bottom.b),
            combine(top.c, bottom.c),
        };
        trace.add(
            best->adds ? "add_equations" : "subtract_equations",
            linear_str(top) + ", " + linear_str(bottom),
            linear_str(combined),
            true
        );
        const int kept = 1 - best->eliminated;
        solve(combined, kept);
        const auto size = [&](const LinearEquation &equation) {
            return SymEngine::down_cast<const SymEngine::Integer &>(
                *SymEngine::abs(equation.of(best->eliminated))
            ).as_int();
        };
        back_substitute(size(second) < size(first) ? second : first, best->eliminated);
    }

    // The unknown that takes the least work to isolate: one alone on a side,
    // then one with coefficient 1, -1, and any other.
    std::pair<int, int> easiest() const
    {
        std::pair<int, int> best{0, 0};
        int lowest = 5;
        for (int index = 0; index < 2; ++index) {
            const auto sides = mathsdk::sides(equations[index]);
            const auto zero_form = SymEngine::expand(SymEngine::sub(sides.first, sides.second));
            for (int variable = 0; variable < 2; ++variable) {
                const auto &x = symbols[variable];
                const auto coefficient = coefficient_of(zero_form, x, 1);
                if (is_zero(coefficient)) {
                    continue;
                }
                const bool alone = (eq(*sides.first, *x) && !SymEngine::has_symbol(*sides.second, *x))
                    || (eq(*sides.second, *x) && !SymEngine::has_symbol(*sides.first, *x));
                const int cost = alone ? 0
                    : is_zero(coefficient_of(zero_form, symbols[1 - variable], 1)) ? 1
                    : is_unit(coefficient) ? 2
                    : eq(*coefficient, *SymEngine::minus_one) ? 3
                    : 4;
                if (cost < lowest) {
                    lowest = cost;
                    best = {index, variable};
                }
            }
        }
        return best;
    }

    void by_substitution() const
    {
        const auto [index, isolated] = easiest();
        const int other = 1 - isolated;
        const auto &x = symbols[isolated];
        const auto &y = symbols[other];
        const auto source = sides(equations[index]);
        const auto value = solve_linear(
            SymEngine::expand(source.first), SymEngine::expand(source.second), x, trace
        ).at(0);
        const auto formula = x->get_name() + " = " + str(value);

        const auto target = sides(equations[1 - index]);
        const SymEngine::map_basic_basic at{{x, value}};
        const auto lhs = SymEngine::expand(SymEngine::subs(target.first, at));
        const auto rhs = SymEngine::expand(SymEngine::subs(target.second, at));
        const auto before = typed_equations({equations[1 - index]});
        auto shown = before;
        if (SymEngine::has_symbol(*target.first, *x) || SymEngine::has_symbol(*target.second, *x)) {
            shown = replace_symbol(before, x->get_name(), str(value));
            trace.operation("substitute_expression", before, shown, formula);
        }
        trace.add("expand", shown, equation_str(lhs, rhs, y));
        solve(lhs, rhs, other);

        if (SymEngine::has_symbol(*value, *y)) {
            const auto placed = replace_symbol(formula, y->get_name(), str(solution[other]));
            trace.operation("substitute_value", formula, placed, value_str(other));
            trace.add("simplify", placed, value_str(isolated));
        }
        if (!equivalent(SymEngine::subs(value, {{y, solution[other]}}), solution[isolated])) {
            throw std::runtime_error("the traced method disagrees with SymEngine");
        }
    }
};

} // namespace

void trace_system_method(
    const std::vector<std::string> &equations,
    const SymEngine::vec_sym &symbols,
    const SymEngine::vec_basic &solution,
    bool substitution,
    StepTrace &trace
)
{
    const TwoByTwo system{equations, symbols, solution, trace};
    if (substitution) {
        system.by_substitution();
    } else {
        system.by_elimination();
    }
    system.verify();
}

void trace_matrix_op(
    const std::string &operation,
    const DenseMatrix &a,
    const DenseMatrix *b,
    const DenseMatrix *inverse,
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
        if (n > 2 && rational_entries(a)) {
            trace_inverse_by_rows(a, inverse, trace);
            return;
        }
        if (n > 4) {
            throw std::runtime_error("no detailed inverse trace above 4x4");
        }
        const auto determinant = trace_determinant(a, trace);
        if (inverse == nullptr) {
            trace.add("simplify", str(determinant), "0");
            trace.add("singular_matrix", matrix_str(a), "det(" + matrix_str(a) + ") = 0", true);
            return;
        }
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
