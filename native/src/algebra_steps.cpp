#include "steps.h"

#include <stdexcept>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/mul.h>
#include <symengine/integer.h>
#include <symengine/parser.h>
#include <symengine/pow.h>
#include <symengine/rational.h>
#include <symengine/solve.h>
#include <symengine/subs.h>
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

Expr coefficient_of(const Expr &poly, const Var &x, int power)
{
    return SymEngine::coeff(*poly, *x, *SymEngine::integer(power));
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
        SymEngine::div(SymEngine::sub(SymEngine::neg(b), root), twice_a),
        SymEngine::div(SymEngine::add(SymEngine::neg(b), root), twice_a),
    });
    if (trace != nullptr) {
        trace->add(
            "discriminant",
            wrap(str(b)) + "**2 - 4*" + wrap(str(a)) + "*" + wrap(str(c)),
            str(discriminant),
            true
        );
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
                replace_symbol(str(current), x->get_name(), str(root)),
                "0",
                true
            );
        }

        std::vector<Expr> quotient(degree);
        Expr carry = SymEngine::zero;
        for (int k = degree; k >= 1; --k) {
            carry = SymEngine::add(coefficients[k], SymEngine::mul(carry, root));
            quotient[k - 1] = carry;
        }
        Expr next = SymEngine::zero;
        for (int k = 0; k < degree; ++k) {
            next = SymEngine::add(next, SymEngine::mul(quotient[k], SymEngine::pow(x, SymEngine::integer(k))));
        }
        if (trace != nullptr) {
            trace->add(
                "polynomial_division",
                wrap(str(current)) + "/" + wrap(str(SymEngine::sub(x, root))),
                str(next),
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

void trace_solve(
    const std::string &equation,
    const Var &x,
    const Expr &zero_form,
    const std::vector<Expr> &roots,
    StepTrace &trace
)
{
    const auto equals = equation.find('=');
    if (equals != std::string::npos) {
        trace.add(
            "move_terms",
            canonical(equation.substr(0, equals)) + " = "
                + canonical(equation.substr(equals + 1)),
            str(zero_form) + " = 0"
        );
    }

    Expr numerator;
    Expr denominator;
    SymEngine::as_numer_denom(zero_form, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    if (!eq(*denominator, *SymEngine::one)) {
        trace.add("clear_denominators", str(zero_form) + " = 0", str(numerator) + " = 0");
    }
    const auto expanded = SymEngine::expand(numerator);
    trace.add("expand", str(numerator) + " = 0", str(expanded) + " = 0");

    const auto degree = polynomial_degree(expanded, x);
    std::vector<Expr> candidates;
    if (degree == 0) {
        trace.add("contradiction", str(expanded) + " = 0", "EmptySet", true);
    } else if (degree == 1) {
        candidates = linear_roots(coefficient_of(expanded, x, 1), coefficient_of(expanded, x, 0), x, &trace);
    } else if (degree == 2) {
        candidates = quadratic_roots(
            coefficient_of(expanded, x, 2),
            coefficient_of(expanded, x, 1),
            coefficient_of(expanded, x, 0),
            x,
            &trace
        );
    } else if (!factor_polynomial_roots(expanded, x, candidates, &trace)) {
        const auto solved = SymEngine::solve(expanded, x);
        if (!SymEngine::is_a<SymEngine::FiniteSet>(*solved)) {
            throw std::runtime_error("no finite root set to trace");
        }
        for (const auto &root : solved->get_args()) {
            candidates.push_back(root);
        }
        trace.add("solve_polynomial", str(expanded) + " = 0", roots_str(x, candidates), true);
    }

    for (const auto &root : roots) {
        bool found = false;
        for (const auto &candidate : candidates) {
            found = found || equivalent(root, candidate);
        }
        if (!found) {
            throw std::runtime_error("solve trace disagrees with the result");
        }
    }
    if (roots.size() < candidates.size()) {
        trace.add("discard_roots", roots_str(x, candidates), roots_str(x, roots), true);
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

    std::string typed;
    for (const auto &equation : equations) {
        const auto equals = equation.find('=');
        typed += (typed.empty() ? "" : ", ")
            + (equals == std::string::npos
                ? canonical(equation) + " = 0"
                : canonical(equation.substr(0, equals)) + " = "
                    + canonical(equation.substr(equals + 1)));
    }
    trace.add(
        "matrix_form",
        typed,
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
