#include "mathsdk/math_sdk.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>


#ifndef BOOST_ALL_NO_LIB
#define BOOST_ALL_NO_LIB
#endif
#include <boost/json/src.hpp>
#include <boost/math/quadrature/gauss_kronrod.hpp>
#include <boost/math/quadrature/tanh_sinh.hpp>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
#include <symengine/functions.h>
#include <symengine/infinity.h>
#include <symengine/matrix.h>
#include <symengine/mul.h>
#include <symengine/parser.h>
#include <symengine/real_double.h>
#include <symengine/series_generic.h>
#include <symengine/sets.h>
#include <symengine/solve.h>
#include <symengine/subs.h>
#include <symengine/symbol.h>
#include <symengine/symengine_exception.h>
#include <symengine/test_visitors.h>
#include <symengine/visitor.h>

#include "steps.h"
#include "symbolic_integral.h"

#ifndef MATHSDK_VERSION
#define MATHSDK_VERSION "0.1.0"
#endif

namespace
{

using mathsdk::StepTrace;

char *copy_string(const char *value) noexcept
{
    const auto size = std::strlen(value);
    auto *copy = static_cast<char *>(std::malloc(size + 1));
    if (copy == nullptr) {
        return nullptr;
    }

    std::memcpy(copy, value, size + 1);
    return copy;
}

bool is_blank(const char *value) noexcept
{
    if (value == nullptr) {
        return true;
    }

    for (const auto *cursor = value; *cursor != '\0'; ++cursor) {
        if (!std::isspace(static_cast<unsigned char>(*cursor))) {
            return false;
        }
    }
    return true;
}

MathSdkStatus write_error(
    MathSdkStatus status,
    const char *message,
    char **out_error
) noexcept
{
    *out_error = copy_string(message);
    return *out_error == nullptr ? MATHSDK_STATUS_INTERNAL_ERROR : status;
}

MathSdkStatus map_symengine_status(symengine_exceptions_t status) noexcept
{
    switch (status) {
    case SYMENGINE_PARSE_ERROR:
        return MATHSDK_STATUS_PARSE_ERROR;
    case SYMENGINE_DIV_BY_ZERO:
        return MATHSDK_STATUS_DIVISION_BY_ZERO;
    case SYMENGINE_DOMAIN_ERROR:
        return MATHSDK_STATUS_DOMAIN_ERROR;
    case SYMENGINE_NOT_IMPLEMENTED:
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    default:
        return MATHSDK_STATUS_INTERNAL_ERROR;
    }
}

// Records how `after` was reached from `before`. A detailed trace that
// fails or comes out empty falls back to a single step, so a successful
// computation never loses its result to its explanation.
template <class Detail>
void explain(
    StepTrace *trace,
    const char *rule,
    const std::string &before,
    const std::string &after,
    Detail &&detail
) noexcept
{
    if (trace == nullptr) {
        return;
    }
    try {
        detail(*trace);
    } catch (...) {
        trace->clear();
    }
    if (trace->empty()) {
        try {
            trace->add(mathsdk::same_text(before, after) ? "identity" : rule, before, after, true);
        } catch (...) {
        }
    }
}

// Runs `compute` with a fresh trace and returns that trace in `out_steps`
// alongside the result `compute` wrote.
template <class Compute>
MathSdkStatus with_steps(
    char **out_result,
    char **out_steps,
    char **out_error,
    Compute &&compute
) noexcept
{
    if (out_result == nullptr || out_steps == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }
    *out_steps = nullptr;

    try {
        StepTrace trace;
        const auto status = compute(&trace);
        if (status != MATHSDK_STATUS_OK) {
            return status;
        }
        const auto json = trace.to_json();
        *out_steps = copy_string(json.c_str());
    } catch (...) {
    }
    if (*out_steps == nullptr) {
        std::free(*out_result);
        *out_result = nullptr;
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unable to allocate result", out_error);
    }
    return MATHSDK_STATUS_OK;
}

MathSdkStatus write_result(const std::string &result, char **out_result, char **out_error) noexcept
{
    *out_result = copy_string(result.c_str());
    return *out_result == nullptr
        ? write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unable to allocate result", out_error)
        : MATHSDK_STATUS_OK;
}

// A decimal that lands on a pole gives a double infinity, which prints as
// `-inf.0`: no other call could read that back.
MathSdkStatus reject_non_finite(const mathsdk::Expr &value, char **out_error)
{
    if (!SymEngine::is_a<SymEngine::RealDouble>(*value)) {
        return MATHSDK_STATUS_OK;
    }
    const double number = SymEngine::down_cast<const SymEngine::RealDouble &>(*value).as_double();
    if (std::isnan(number)) {
        return write_error(MATHSDK_STATUS_DOMAIN_ERROR, "Expression is undefined", out_error);
    }
    if (std::isinf(number)) {
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "The result is not a finite double", out_error);
    }
    return MATHSDK_STATUS_OK;
}

MathSdkStatus symengine_canonicalize(
    const char *expression,
    std::string &out_canonical,
    char **out_error
) noexcept
{
    try {
        const auto parsed = mathsdk::parse(expression);
        if (SymEngine::eq(*parsed, *SymEngine::ComplexInf)) {
            return write_error(
                MATHSDK_STATUS_DIVISION_BY_ZERO,
                "Division by zero",
                out_error
            );
        }
        if (SymEngine::eq(*parsed, *SymEngine::Nan)) {
            return write_error(
                MATHSDK_STATUS_DOMAIN_ERROR,
                "Expression is undefined",
                out_error
            );
        }
        if (const auto status = reject_non_finite(parsed, out_error); status != MATHSDK_STATUS_OK) {
            return status;
        }
        out_canonical = mathsdk::str(parsed);
        return MATHSDK_STATUS_OK;
    } catch (SymEngine::SymEngineException &error) {
        return write_error(
            map_symengine_status(error.error_code()),
            error.what(),
            out_error
        );
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(
            MATHSDK_STATUS_INTERNAL_ERROR,
            "Unknown native error",
            out_error
        );
    }
}

std::vector<std::string> split(const std::string &text, char delimiter)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto pos = text.find(delimiter, start);
        const auto end = pos == std::string::npos ? text.size() : pos;
        parts.push_back(text.substr(start, end - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return parts;
}

bool is_linear(const SymEngine::RCP<const SymEngine::Basic> &equation, const SymEngine::vec_sym &symbols)
{
    for (const auto &symbol : symbols) {
        const auto slope = SymEngine::diff(equation, symbol);
        for (const auto &other : symbols) {
            if (SymEngine::has_symbol(*slope, *other)) {
                return false;
            }
        }
    }
    return true;
}

SymEngine::RCP<const SymEngine::Basic> parse_zero_form(const std::string &equation)
{
    const auto eq_pos = equation.find('=');
    const auto lhs_str = equation.substr(0, eq_pos);
    const auto rhs_str = eq_pos == std::string::npos
        ? std::string("0")
        : equation.substr(eq_pos + 1);
    return SymEngine::sub(mathsdk::parse(lhs_str), mathsdk::parse(rhs_str));
}

unsigned parse_dimension(const std::string &text)
{
    try {
        return static_cast<unsigned>(std::stoul(text));
    } catch (const std::invalid_argument &) {
        throw std::invalid_argument("rows and cols must be numbers, got \"" + text + "\"");
    } catch (const std::out_of_range &) {
        throw std::invalid_argument("rows/cols value out of range: \"" + text + "\"");
    }
}

SymEngine::DenseMatrix parse_matrix(const std::string &text)
{
    const auto parts = split(text, ';');
    if (parts.size() != 3) {
        throw std::invalid_argument(
            "matrix must be \"rows;cols;v0,v1,...,vN\""
        );
    }
    const auto rows = parse_dimension(parts[0]);
    const auto cols = parse_dimension(parts[1]);
    if (rows == 0 || cols == 0) {
        throw std::invalid_argument("rows and cols must be positive");
    }

    SymEngine::vec_basic values;
    for (const auto &value : split(parts[2], ',')) {
        values.push_back(mathsdk::parse(value));
    }
    if (values.size() != static_cast<std::size_t>(rows) * cols) {
        throw std::invalid_argument("value count does not match rows*cols");
    }

    return SymEngine::DenseMatrix(rows, cols, values);
}

std::string serialize_matrix(const SymEngine::DenseMatrix &matrix)
{
    std::string result = std::to_string(matrix.nrows()) + ";"
        + std::to_string(matrix.ncols()) + ";";
    for (unsigned i = 0; i < matrix.nrows(); ++i) {
        for (unsigned j = 0; j < matrix.ncols(); ++j) {
            if (i != 0 || j != 0) {
                result += ",";
            }
            result += mathsdk::str(matrix.get(i, j));
        }
    }
    return result;
}

MathSdkStatus compute_evaluate(
    const char *expression,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "Expression cannot be empty",
            out_error
        );
    }

    std::string canonical;
    const auto status = symengine_canonicalize(expression, canonical, out_error);
    if (status != MATHSDK_STATUS_OK) {
        return status;
    }

    explain(trace, "simplify", expression, canonical, [&](StepTrace &steps) {
        mathsdk::trace_evaluation(expression, canonical, steps);
    });
    return write_result(canonical, out_result, out_error);
}

MathSdkStatus compute_substitute(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(value)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, and value are all required",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto parsed_value = mathsdk::parse(value);

        const SymEngine::map_basic_basic replacement{{parsed_var, parsed_value}};
        const auto substituted = mathsdk::substitute_real(parsed_expr, replacement);

        if (SymEngine::eq(*substituted, *SymEngine::ComplexInf)) {
            return write_error(MATHSDK_STATUS_DIVISION_BY_ZERO, "Division by zero", out_error);
        }
        if (SymEngine::eq(*substituted, *SymEngine::Nan)) {
            return write_error(MATHSDK_STATUS_DOMAIN_ERROR, "Expression is undefined", out_error);
        }

        if (const auto status = reject_non_finite(substituted, out_error); status != MATHSDK_STATUS_OK) {
            return status;
        }

        const auto result = mathsdk::str(substituted);
        explain(trace, "substitute", mathsdk::str(parsed_expr), result, [&](StepTrace &steps) {
            const auto replaced = mathsdk::replace_symbol(
                mathsdk::str(parsed_expr),
                mathsdk::str(parsed_var),
                mathsdk::str(parsed_value)
            );
            steps.add("substitute", mathsdk::str(parsed_expr), replaced, true);
            mathsdk::trace_evaluation(replaced, result, steps);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_derivative(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression and variable are required",
            out_error
        );
    }
    if (order < 1 || order > 10) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "order must be between 1 and 10",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        auto derived = parsed_expr;
        for (int i = 0; i < order; ++i) {
            derived = SymEngine::diff(derived, symbol);
        }

        const auto result = mathsdk::str(derived);
        explain(
            trace,
            "differentiate",
            mathsdk::derivative_str(parsed_expr, symbol),
            result,
            [&](StepTrace &steps) { mathsdk::trace_derivative(parsed_expr, symbol, order, steps); }
        );
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

std::string roots_json(const std::vector<mathsdk::Expr> &roots)
{
    boost::json::array json_roots;
    for (const auto &root : roots) {
        json_roots.push_back(boost::json::string(mathsdk::str(root)));
    }
    return boost::json::serialize(json_roots);
}

MathSdkStatus solve_transcendental(
    const std::string &equation,
    const mathsdk::Expr &zero_form,
    const mathsdk::Var &symbol,
    char **out_result,
    char **out_error,
    StepTrace *trace
)
{
    std::vector<mathsdk::Expr> roots;
    for (const auto solver : {&mathsdk::exponential_roots, &mathsdk::logarithmic_roots}) {
        if (solver(equation, zero_form, symbol, roots, nullptr)) {
            explain(trace, "solve", equation, mathsdk::roots_str(symbol, roots), [&](StepTrace &steps) {
                std::vector<mathsdk::Expr> same_roots;
                solver(equation, zero_form, symbol, same_roots, &steps);
            });
            return write_result(roots_json(roots), out_result, out_error);
        }
    }
    return write_error(
        MATHSDK_STATUS_NOT_IMPLEMENTED,
        "Only polynomial and rational equations, and exponential and logarithmic "
        "equations that reduce to them, are supported",
        out_error
    );
}

MathSdkStatus compute_solve(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const auto zero_form = parse_zero_form(equation);
        const auto simplified = SymEngine::expand(zero_form);
        if (!SymEngine::has_symbol(*simplified, *symbol) && !SymEngine::free_symbols(*simplified).empty()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "the equation does not contain the variable; solve it for one that it does",
                out_error
            );
        }
        // SymEngine turns non-polynomial terms such as sqrt(x) into constant
        // coefficients, so it reports sqrt(x) = 3 as having no solution.
        SymEngine::RCP<const SymEngine::Basic> numerator, denominator;
        SymEngine::as_numer_denom(zero_form, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        const SymEngine::set_basic variables{symbol};
        if (!SymEngine::is_polynomial(*numerator, variables)
            || !SymEngine::is_polynomial(*denominator, variables)) {
            return solve_transcendental(equation, zero_form, symbol, out_result, out_error, trace);
        }
        const auto solution_set = SymEngine::solve(zero_form, symbol);

        std::vector<mathsdk::Expr> roots;
        if (!SymEngine::is_a<SymEngine::EmptySet>(*solution_set)) {
            if (!SymEngine::is_a<SymEngine::FiniteSet>(*solution_set)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "Solution set is infinite or symbolic; only finite root sets are supported",
                    out_error
                );
            }
            for (const auto &root : solution_set->get_args()) {
                roots.push_back(root);
            }
        }

        // Cardano's formula buries rational roots of cubics and quartics in
        // nested radicals; factoring them out first returns `1, 2, 3`.
        const auto expanded = SymEngine::expand(numerator);
        std::vector<mathsdk::Expr> factored;
        if (mathsdk::binomial_roots(expanded, symbol, factored)
            || (mathsdk::polynomial_degree(expanded, symbol) >= 3
                && mathsdk::factor_polynomial_roots(expanded, symbol, factored, nullptr))) {
            roots = factored;
        }
        // A root of the numerator that also zeroes a denominator, including
        // one cancelled while parsing, is not a solution of the equation.
        auto denominators = mathsdk::typed_denominators(equation);
        denominators.push_back(denominator);
        std::vector<mathsdk::Expr> valid;
        for (const auto &root : mathsdk::distinct_roots(roots)) {
            const SymEngine::map_basic_basic at{{symbol, root}};
            const bool defined = std::none_of(denominators.begin(), denominators.end(), [&](const auto &each) {
                return mathsdk::equivalent(SymEngine::subs(each, at), SymEngine::zero);
            });
            if (defined) {
                valid.push_back(root);
            }
        }
        roots = valid;

        explain(
            trace,
            "solve",
            std::string(equation),
            mathsdk::roots_str(symbol, roots),
            [&](StepTrace &steps) { mathsdk::trace_solve(equation, symbol, zero_form, roots, steps); }
        );

        return write_result(roots_json(roots), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

bool rational_entries(const SymEngine::DenseMatrix &matrix)
{
    for (unsigned i = 0; i < matrix.nrows(); ++i) {
        for (unsigned j = 0; j < matrix.ncols(); ++j) {
            const auto entry = matrix.get(i, j);
            if (!SymEngine::is_a<SymEngine::Integer>(*entry) && !SymEngine::is_a<SymEngine::Rational>(*entry)) {
                return false;
            }
        }
    }
    return true;
}

// Only exact rational entries are row reduced: a pivot that is a parameter
// or a rounded decimal could be zero without the elimination noticing.
MathSdkStatus solve_by_row_reduction(
    const char *equations,
    const SymEngine::DenseMatrix &coefficients,
    const SymEngine::DenseMatrix &constants,
    const SymEngine::vec_sym &symbols,
    char **out_result,
    char **out_error,
    StepTrace *trace
)
{
    if (!rational_entries(coefficients) || !rational_entries(constants)) {
        return write_error(
            MATHSDK_STATUS_NOT_IMPLEMENTED,
            "a system without a unique solution, or with more or fewer equations than variables, is only solved with rational coefficients",
            out_error
        );
    }
    const auto rows = coefficients.nrows();
    const auto columns = coefficients.ncols();
    SymEngine::DenseMatrix augmented(rows, columns + 1);
    for (unsigned i = 0; i < rows; ++i) {
        for (unsigned j = 0; j < columns; ++j) {
            augmented.set(i, j, coefficients.get(i, j));
        }
        augmented.set(i, columns, constants.get(i, 0));
    }
    SymEngine::DenseMatrix reduced(rows, columns + 1);
    SymEngine::vec_uint pivots;
    SymEngine::reduced_row_echelon_form(augmented, reduced, pivots);
    if (!pivots.empty() && pivots.back() == columns) {
        return write_error(
            MATHSDK_STATUS_DOMAIN_ERROR,
            "the system has no solution: its equations are inconsistent",
            out_error
        );
    }

    std::vector<bool> is_pivot(columns, false);
    for (const auto pivot : pivots) {
        is_pivot[pivot] = true;
    }
    SymEngine::vec_sym free_variables;
    for (unsigned j = 0; j < columns; ++j) {
        if (!is_pivot[j]) {
            free_variables.push_back(symbols[j]);
        }
    }
    SymEngine::vec_basic solution(symbols.begin(), symbols.end());
    for (std::size_t row = 0; row < pivots.size(); ++row) {
        auto value = reduced.get(static_cast<unsigned>(row), columns);
        for (unsigned j = 0; j < columns; ++j) {
            if (!is_pivot[j]) {
                value = SymEngine::sub(value, SymEngine::mul(reduced.get(static_cast<unsigned>(row), j), symbols[j]));
            }
        }
        solution[pivots[row]] = value;
    }

    boost::json::object result_obj;
    std::string summary;
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        result_obj[symbols[i]->get_name()] = mathsdk::str(solution[i]);
        if (is_pivot[i] || pivots.empty()) {
            summary += (summary.empty() ? "" : ", ") + symbols[i]->get_name() + " = " + mathsdk::str(solution[i]);
        }
    }
    explain(trace, "solve_system", std::string(equations), summary, [&](StepTrace &steps) {
        mathsdk::trace_row_reduction(split(equations, ';'), augmented, reduced, free_variables, summary, steps);
    });
    return write_result(boost::json::serialize(result_obj), out_result, out_error);
}

MathSdkStatus compute_solve_linear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error,
    StepTrace *trace,
    const char *method = nullptr
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equations) || is_blank(variables)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equations and variables are required",
            out_error
        );
    }

    const bool substitution = method != nullptr && std::string(method) == "substitution";
    if (method != nullptr && !substitution && std::string(method) != "elimination") {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "method must be \"elimination\" or \"substitution\"",
            out_error
        );
    }

    try {
        SymEngine::vec_sym symbols;
        for (const auto &name : split(variables, ',')) {
            const auto parsed_var = mathsdk::parse(name);
            if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "each variable must be a single symbol, e.g. \"x,y\"",
                    out_error
                );
            }
            symbols.push_back(SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var));
        }

        SymEngine::vec_basic system;
        for (const auto &equation : split(equations, ';')) {
            system.push_back(parse_zero_form(equation));
        }

        for (const auto &equation : system) {
            if (!is_linear(equation, symbols)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "only linear systems are supported; every equation must be linear in the variables",
                    out_error
                );
            }
        }

        const auto matrix_form = SymEngine::linear_eqns_to_matrix(system, symbols);
        if (method != nullptr
            && (system.size() != 2 || symbols.size() != 2 || !rational_entries(matrix_form.first)
                || !rational_entries(matrix_form.second))) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "elimination and substitution are only traced for two equations in two variables with rational coefficients",
                out_error
            );
        }
        if (!matrix_form.first.is_square() || mathsdk::equivalent(matrix_form.first.det(), SymEngine::zero)) {
            const auto status = solve_by_row_reduction(
                equations,
                matrix_form.first,
                matrix_form.second,
                symbols,
                out_result,
                out_error,
                trace
            );
            if (method == nullptr || status != MATHSDK_STATUS_OK) {
                return status;
            }
            std::free(*out_result);
            *out_result = nullptr;
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "elimination and substitution are only traced for a system with a unique solution",
                out_error
            );
        }

        const auto solution = SymEngine::linsolve(system, symbols);
        if (solution.size() != symbols.size()) {
            return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "linsolve returned an unexpected result", out_error);
        }

        boost::json::object result_obj;
        std::string summary;
        for (std::size_t i = 0; i < symbols.size(); ++i) {
            result_obj[symbols[i]->get_name()] = mathsdk::str(solution[i]);
            summary += (i == 0 ? "" : ", ") + symbols[i]->get_name() + " = " + mathsdk::str(solution[i]);
        }
        explain(trace, "solve_system", std::string(equations), summary, [&](StepTrace &steps) {
            if (method != nullptr) {
                mathsdk::trace_system_method(split(equations, ';'), symbols, solution, substitution, steps);
                return;
            }
            mathsdk::trace_linear_system(split(equations, ';'), system, symbols, solution, steps);
        });
        return write_result(boost::json::serialize(result_obj), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

SymEngine::map_basic_basic sample_parameters(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const SymEngine::RCP<const SymEngine::Basic> &target = SymEngine::zero
)
{
    SymEngine::map_basic_basic parameters;
    double sample = 0.6180339887;
    auto symbols = SymEngine::free_symbols(*f);
    const auto target_symbols = SymEngine::free_symbols(*target);
    symbols.insert(target_symbols.begin(), target_symbols.end());
    for (const auto &symbol : symbols) {
        if (!SymEngine::eq(*symbol, *x)) {
            parameters[symbol] = SymEngine::real_double(sample);
            sample += 0.7071067812;
        }
    }
    return parameters;
}

// SymEngine's series expansion silently mis-expands a function whose
// argument has a pole at the point, e.g. atan(1/x) at 0 "tends" to 0, so a
// limit is reported only when evaluating near the target agrees with it.
bool limit_confirmed_numerically(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const SymEngine::RCP<const SymEngine::Basic> &target,
    int direction,
    const SymEngine::RCP<const SymEngine::Basic> &limit
)
{
    const auto parameters = sample_parameters(f, x, target);
    const auto value_at = [&](const SymEngine::RCP<const SymEngine::Basic> &expr, double point) {
        auto values = parameters;
        values[x] = SymEngine::real_double(point);
        return SymEngine::eval_double(*mathsdk::substitute_real(expr, values));
    };

    std::vector<std::vector<double>> sides;
    if (SymEngine::is_a_sub<SymEngine::Infty>(*target)) {
        const double sign = SymEngine::down_cast<const SymEngine::Infty &>(*target).is_positive() ? 1.0 : -1.0;
        sides.push_back({sign * 1e2, sign * 1e3, sign * 1e4});
    } else {
        const auto a = SymEngine::eval_double(*SymEngine::subs(target, parameters));
        for (const double side : {1.0, -1.0}) {
            if (direction == 0 || direction == side) {
                sides.push_back({a + side * 1e-2, a + side * 1e-3, a + side * 1e-4});
            }
        }
    }

    const bool infinite = SymEngine::is_a_sub<SymEngine::Infty>(*limit);
    try {
        for (const auto &points : sides) {
            std::vector<double> values;
            for (const auto point : points) {
                values.push_back(value_at(f, point));
                if (!std::isfinite(values.back())) {
                    return false;
                }
            }
            if (infinite) {
                const double sign = SymEngine::down_cast<const SymEngine::Infty &>(*limit).is_positive() ? 1.0 : -1.0;
                for (std::size_t i = 0; i < values.size(); ++i) {
                    if (values[i] * sign <= 0 || (i > 0 && std::abs(values[i]) <= std::abs(values[i - 1]))) {
                        return false;
                    }
                }
                if (std::abs(values.back()) < 10 * std::abs(values.front())) {
                    return false;
                }
                continue;
            }
            const auto expected = SymEngine::eval_double(*SymEngine::subs(limit, parameters));
            for (std::size_t i = 1; i < values.size(); ++i) {
                if (std::abs(values[i] - expected) > std::abs(values[i - 1] - expected) + 1e-12) {
                    return false;
                }
            }
            if (std::abs(values.back() - expected) > 0.05 * std::max(1.0, std::abs(expected))) {
                return false;
            }
        }
    } catch (const std::exception &) {
        return false;
    }
    return true;
}

MathSdkStatus compute_limit(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(target)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, and target are required",
            out_error
        );
    }
    if (direction < -1 || direction > 1) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "direction must be -1, 0, or 1",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        const auto target_value = mathsdk::parse(target);
        if (SymEngine::has_symbol(*target_value, *symbol)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "target cannot contain the variable of the limit",
                out_error
            );
        }

        static const auto h = SymEngine::symbol("__mathsdk_limit_h");
        auto approach = SymEngine::add(target_value, h);
        // Substituting `oo + h` lets SymEngine's infinity arithmetic answer,
        // and it reports 1**oo as 1: (1 + 1/x)**x would "tend" to 1, not E.
        if (SymEngine::is_a_sub<SymEngine::Infty>(*target_value)) {
            const auto &infinity = SymEngine::down_cast<const SymEngine::Infty &>(*target_value);
            if (!infinity.is_positive() && !infinity.is_negative()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "target must be a number, oo or -oo",
                    out_error
                );
            }
            approach = SymEngine::div(infinity.is_positive() ? SymEngine::one : SymEngine::minus_one, h);
            direction = 1;
        }
        const auto explained = [&](const SymEngine::RCP<const SymEngine::Basic> &value) {
            if (!limit_confirmed_numerically(parsed_expr, symbol, target_value, direction, value)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "the limit could not be confirmed by evaluating near the target",
                    out_error
                );
            }
            const auto result = mathsdk::str(value);
            explain(
                trace,
                "limit",
                "Limit(" + mathsdk::str(parsed_expr) + ", " + symbol->get_name() + ", "
                    + mathsdk::str(target_value) + ")",
                result,
                [&](StepTrace &steps) {
                    mathsdk::trace_limit(parsed_expr, symbol, target_value, result, steps);
                }
            );
            return write_result(result, out_result, out_error);
        };

        // The series at a symbolic point keeps terms such as 1 + a - (a + 1).
        if (!SymEngine::is_a_sub<SymEngine::Infty>(*target_value) && !SymEngine::free_symbols(*target_value).empty()) {
            const SymEngine::map_basic_basic at_target{{symbol, target_value}};
            const auto direct = SymEngine::subs(parsed_expr, at_target);
            if (mathsdk::is_finite_value(direct)) {
                return explained(direct);
            }
        }

        const SymEngine::map_basic_basic shift{{symbol, approach}};
        const auto shifted = SymEngine::subs(parsed_expr, shift);

        constexpr unsigned prec = 12;
        const auto series = SymEngine::UnivariateSeries::series(shifted, h->get_name(), prec);

        int min_order = 0;
        for (const auto &term : series->as_dict()) {
            min_order = std::min(min_order, term.first);
        }
        for (int order = min_order; order < static_cast<int>(prec); ++order) {
            const auto coeff = series->get_coeff(order);
            if (SymEngine::eq(*coeff, *SymEngine::zero)) {
                continue;
            }
            if (SymEngine::has_symbol(*coeff, *h) || SymEngine::eq(*coeff, *SymEngine::Nan)
                || SymEngine::is_a_sub<SymEngine::Infty>(*coeff)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "the series could not isolate a finite leading term",
                    out_error
                );
            }
            if (order == 0) {
                return explained(coeff);
            }
            if (order > 0) {
                return explained(SymEngine::zero);
            }

            if (!SymEngine::free_symbols(*coeff).empty()) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "the sign of the leading term depends on a parameter",
                    out_error
                );
            }
            const auto coeff_sign = SymEngine::eval_double(*coeff) >= 0.0 ? 1 : -1;
            if (direction == 0 && order % 2 != 0) {
                const auto right = coeff_sign > 0 ? SymEngine::Inf : SymEngine::NegInf;
                const auto left = coeff_sign > 0 ? SymEngine::NegInf : SymEngine::Inf;
                if (!limit_confirmed_numerically(parsed_expr, symbol, target_value, 1, right)
                    || !limit_confirmed_numerically(parsed_expr, symbol, target_value, -1, left)) {
                    return write_error(
                        MATHSDK_STATUS_NOT_IMPLEMENTED,
                        "the limit could not be confirmed by evaluating near the target",
                        out_error
                    );
                }
                return write_error(
                    MATHSDK_STATUS_DOMAIN_ERROR,
                    "the limit does not exist: it tends to oo on one side and -oo on the other",
                    out_error
                );
            }
            const auto side_sign = (order % 2 != 0 && direction == -1) ? -1 : 1;
            const auto is_positive = (coeff_sign * side_sign) > 0;
            return explained(is_positive ? SymEngine::Inf : SymEngine::NegInf);
        }

        return write_error(
            MATHSDK_STATUS_NOT_IMPLEMENTED,
            "limit is zero to the computed precision, or the series could not "
            "isolate a leading term; this function only covers finite-order "
            "Taylor/Laurent expansions",
            out_error
        );
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

struct RealPoint
{
    SymEngine::RCP<const SymEngine::Basic> exact;
    double value;
};

bool within(double value, double lo, double hi)
{
    const auto slack = 1e-12 * std::max({1.0, std::abs(lo), std::abs(hi)});
    return value >= lo - slack && value <= hi + slack;
}

bool real_roots_between(
    const SymEngine::RCP<const SymEngine::Basic> &polynomial,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double lo,
    double hi,
    std::vector<RealPoint> &points
)
{
    const auto roots = SymEngine::solve(polynomial, x);
    if (!SymEngine::is_a<SymEngine::FiniteSet>(*roots)) {
        return false;
    }
    for (const auto &root : roots->get_args()) {
        const auto value = SymEngine::eval_complex_double(*root);
        if (std::abs(value.imag()) <= 1e-12 * std::max(1.0, std::abs(value.real()))
            && within(value.real(), lo, hi)) {
            points.push_back({root, value.real()});
        }
    }
    return true;
}

bool trig_poles_between(
    const SymEngine::Basic &trig,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double lo,
    double hi,
    std::vector<RealPoint> &points
)
{
    const auto arg = SymEngine::down_cast<const SymEngine::OneArgFunction &>(trig).get_arg();
    const auto slope = SymEngine::diff(arg, x);
    const SymEngine::map_basic_basic at_zero{{x, SymEngine::zero}};
    const auto intercept = SymEngine::subs(arg, at_zero);
    if (!SymEngine::free_symbols(*slope).empty() || !SymEngine::free_symbols(*intercept).empty()
        || SymEngine::eq(*slope, *SymEngine::zero)) {
        return false;
    }
    const bool cosine_zero = SymEngine::is_a<SymEngine::Tan>(trig) || SymEngine::is_a<SymEngine::Sec>(trig);
    SymEngine::RCP<const SymEngine::Basic> offset = SymEngine::zero;
    if (cosine_zero) {
        offset = SymEngine::div(SymEngine::pi, SymEngine::integer(2));
    }
    const auto slope_value = SymEngine::eval_double(*slope);
    const auto intercept_value = SymEngine::eval_double(*intercept);
    const auto offset_value = SymEngine::eval_double(*offset);
    const auto pi = std::acos(-1.0);
    const auto first = slope_value * lo + intercept_value;
    const auto last = slope_value * hi + intercept_value;
    const auto k_min = std::ceil((std::min(first, last) - offset_value) / pi - 1e-12);
    const auto k_max = std::floor((std::max(first, last) - offset_value) / pi + 1e-12);
    if (std::abs(k_min) > 1e15 || std::abs(k_max) > 1e15) {
        return false;
    }
    // One confirmed pole is enough, and the quadrature catches the rest.
    for (auto k = k_min; k <= k_max && k < k_min + 64; ++k) {
        const auto exact = SymEngine::div(
            SymEngine::sub(
                SymEngine::add(offset, SymEngine::mul(SymEngine::integer(static_cast<long long>(k)), SymEngine::pi)),
                intercept
            ),
            slope
        );
        points.push_back({exact, SymEngine::eval_double(*exact)});
    }
    return true;
}

struct DomainParts
{
    std::vector<SymEngine::RCP<const SymEngine::Basic>> radicands;
    std::vector<SymEngine::RCP<const SymEngine::Basic>> branch_bases;
    std::vector<SymEngine::RCP<const SymEngine::Basic>> trigs;
};

void collect_domain_parts(const SymEngine::Basic &node, DomainParts &parts)
{
    if (SymEngine::is_a<SymEngine::Pow>(node)) {
        const auto &power = SymEngine::down_cast<const SymEngine::Pow &>(node);
        if (SymEngine::is_a<SymEngine::Rational>(*power.get_exp())) {
            parts.branch_bases.push_back(power.get_base());
            if (SymEngine::down_cast<const SymEngine::Rational &>(*power.get_exp()).get_den()->as_integer_class() % 2 == 0) {
                parts.radicands.push_back(power.get_base());
            }
        }
    } else if (SymEngine::is_a<SymEngine::Log>(node)) {
        const auto arg = SymEngine::down_cast<const SymEngine::Log &>(node).get_arg();
        parts.branch_bases.push_back(arg);
        if (!SymEngine::is_a<SymEngine::Abs>(*arg)) {
            parts.radicands.push_back(arg);
        }
    } else if (SymEngine::is_a<SymEngine::Tan>(node) || SymEngine::is_a<SymEngine::Sec>(node)
        || SymEngine::is_a<SymEngine::Csc>(node) || SymEngine::is_a<SymEngine::Cot>(node)) {
        parts.trigs.push_back(node.rcp_from_this());
    }
    for (const auto &arg : node.get_args()) {
        collect_domain_parts(*arg, parts);
    }
}

std::complex<double> value_at(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double point,
    const SymEngine::map_basic_basic &parameters
)
{
    auto values = parameters;
    values[x] = SymEngine::real_double(point);
    try {
        return SymEngine::eval_complex_double(*mathsdk::substitute_real(f, values));
    } catch (const SymEngine::SymEngineException &) {
        return std::numeric_limits<double>::quiet_NaN();
    }
}

bool is_complex(const std::complex<double> &value)
{
    return std::isfinite(value.real()) && std::isfinite(value.imag())
        && std::abs(value.imag()) > 1e-12 * std::max(1.0, std::abs(value.real()));
}

// SymEngine keeps tan(1 + 2*(-1/2 + pi/4 + h)) as written, so the series
// would not see that it is tan(pi/2 + 2*h).
SymEngine::RCP<const SymEngine::Basic> with_expanded_arguments(const SymEngine::RCP<const SymEngine::Basic> &expr)
{
    if (SymEngine::is_a_sub<SymEngine::OneArgFunction>(*expr)) {
        const auto &function = SymEngine::down_cast<const SymEngine::OneArgFunction &>(*expr);
        return function.create(SymEngine::expand(with_expanded_arguments(function.get_arg())));
    }
    SymEngine::map_basic_basic children;
    for (const auto &arg : expr->get_args()) {
        const auto expanded = with_expanded_arguments(arg);
        if (!SymEngine::eq(*expanded, *arg)) {
            children[arg] = expanded;
        }
    }
    return children.empty() ? expr : SymEngine::subs(expr, children);
}

// A pole is read from the Laurent series at the point, as math_sdk_limit
// does, and confirmed by evaluating toward it from inside the interval.
MathSdkStatus pole_at(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const RealPoint &point,
    double hi
)
{
    static const auto h = SymEngine::symbol("__mathsdk_pole_h");
    try {
        const SymEngine::map_basic_basic shift{{x, SymEngine::add(point.exact, h)}};
        const auto series = SymEngine::UnivariateSeries::series(
            with_expanded_arguments(SymEngine::subs(f, shift)),
            h->get_name(),
            4
        );
        int order = 0;
        for (const auto &term : series->as_dict()) {
            if (term.first < order && !SymEngine::eq(*term.second, *SymEngine::zero)) {
                order = term.first;
            }
        }
        if (order == 0) {
            return MATHSDK_STATUS_OK;
        }
        const auto direction = point.value < hi ? 1 : -1;
        const auto sign = SymEngine::eval_double(*series->get_coeff(order)) > 0 ? 1 : -1;
        const auto side_sign = direction == -1 && order % 2 != 0 ? -sign : sign;
        const auto infinity = side_sign > 0 ? SymEngine::Inf : SymEngine::NegInf;
        return limit_confirmed_numerically(f, x, point.exact, direction, infinity)
            ? MATHSDK_STATUS_DOMAIN_ERROR
            : MATHSDK_STATUS_NOT_IMPLEMENTED;
    } catch (const std::exception &) {
        return MATHSDK_STATUS_NOT_IMPLEMENTED;
    }
}

MathSdkStatus check_interval(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    double lo,
    double hi,
    std::string &reason,
    std::vector<double> &edges
)
{
    const auto parameters = sample_parameters(f, x);
    SymEngine::RCP<const SymEngine::Basic> numerator;
    SymEngine::RCP<const SymEngine::Basic> denominator;
    SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
    std::vector<SymEngine::RCP<const SymEngine::Basic>> factors;
    if (SymEngine::is_a<SymEngine::Mul>(*denominator)) {
        for (const auto &factor : denominator->get_args()) {
            factors.push_back(factor);
        }
    } else {
        factors.push_back(denominator);
    }
    DomainParts domain;
    collect_domain_parts(*f, domain);
    const auto &radicands = domain.radicands;

    auto parts = factors;
    parts.insert(parts.end(), domain.branch_bases.begin(), domain.branch_bases.end());
    parts.insert(parts.end(), domain.trigs.begin(), domain.trigs.end());
    for (const auto &part : parts) {
        for (const auto &symbol : SymEngine::free_symbols(*part)) {
            if (!SymEngine::eq(*symbol, *x)) {
                reason = "whether the integral exists depends on a parameter";
                return MATHSDK_STATUS_NOT_IMPLEMENTED;
            }
        }
    }

    const SymEngine::set_basic variables{x};
    std::vector<RealPoint> zeros;
    for (const auto &base : domain.branch_bases) {
        if (SymEngine::is_polynomial(*base, variables)) {
            real_roots_between(base, x, lo, hi, zeros);
        }
    }
    std::vector<double> samples{lo, hi};
    for (int i = 1; i < 64; ++i) {
        samples.push_back(lo + (hi - lo) * i / 64);
    }
    edges = {lo, hi};
    for (const auto &zero : zeros) {
        edges.push_back(zero.value);
    }
    std::sort(edges.begin(), edges.end());
    for (std::size_t i = 1; i < edges.size(); ++i) {
        samples.push_back((edges[i - 1] + edges[i]) / 2);
    }
    const auto undefined_at = [&](double sample) {
        return is_complex(value_at(f, x, sample, parameters))
            || std::any_of(radicands.begin(), radicands.end(), [&](const auto &radicand) {
                   const auto value = value_at(radicand, x, sample, parameters);
                   return is_complex(value) || value.real() < -1e-12;
               });
    };
    for (const auto sample : samples) {
        if (undefined_at(sample)) {
            reason = "the integrand is not real on part of the interval";
            return MATHSDK_STATUS_DOMAIN_ERROR;
        }
    }

    std::vector<RealPoint> poles;
    for (const auto &factor : factors) {
        if (SymEngine::has_symbol(*factor, *x) && SymEngine::is_polynomial(*factor, variables)
            && !real_roots_between(factor, x, lo, hi, poles)) {
            reason = "could not find where the integrand is undefined";
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
    }
    for (const auto &trig : domain.trigs) {
        if (!trig_poles_between(*trig, x, lo, hi, poles)) {
            reason = "could not find where the integrand is undefined";
            return MATHSDK_STATUS_NOT_IMPLEMENTED;
        }
    }
    for (const auto &pole : poles) {
        const auto status = pole_at(f, x, pole, hi);
        if (status == MATHSDK_STATUS_DOMAIN_ERROR) {
            reason = "the integrand has a pole at " + mathsdk::str(pole.exact) + ", so the integral diverges";
            return status;
        }
        if (status != MATHSDK_STATUS_OK) {
            reason = "could not tell whether the integrand has a pole at " + mathsdk::str(pole.exact);
            return status;
        }
        edges.push_back(pole.value);
    }
    std::sort(edges.begin(), edges.end());
    return MATHSDK_STATUS_OK;
}

double integrate_numerically(
    const std::function<double(double)> &integrand,
    double from,
    double to,
    double &error,
    double &l1
)
{
    auto value = std::numeric_limits<double>::quiet_NaN();
    error = std::numeric_limits<double>::infinity();
    try {
        boost::math::quadrature::tanh_sinh<double> tanh_sinh;
        double tanh_sinh_error = 0.0;
        double tanh_sinh_l1 = 0.0;
        const auto estimate = tanh_sinh.integrate(integrand, from, to, 1e-10, &tanh_sinh_error, &tanh_sinh_l1);
        if (std::isfinite(estimate)) {
            value = estimate;
            error = tanh_sinh_error;
            l1 = tanh_sinh_l1;
        }
    } catch (const std::exception &) {
    }
    if (error <= 1e-8 * std::max(1.0, l1)) {
        return value;
    }
    try {
        double kronrod_error = 0.0;
        double kronrod_l1 = 0.0;
        const auto estimate = boost::math::quadrature::gauss_kronrod<double, 61>::integrate(
            integrand, from, to, 15, 1e-10, &kronrod_error, &kronrod_l1
        );
        if (std::isfinite(estimate) && kronrod_error < error) {
            value = estimate;
            error = kronrod_error;
            l1 = kronrod_l1;
        }
    } catch (const std::exception &) {
    }
    return value;
}

// An antiderivative that is wrong on this interval, or a singularity the
// checks above cannot see, shows as a quadrature that disagrees with it.
// tanh_sinh copes with singular endpoints, so the interval is split where
// the integrand may be singular; Gauss-Kronrod takes over when it oscillates.
bool confirmed_by_quadrature(
    const SymEngine::RCP<const SymEngine::Basic> &f,
    const SymEngine::RCP<const SymEngine::Symbol> &x,
    const std::vector<double> &edges,
    double sign,
    const SymEngine::RCP<const SymEngine::Basic> &value
)
{
    const auto parameters = sample_parameters(f, x);
    try {
        const auto expected = SymEngine::eval_complex_double(*SymEngine::subs(value, parameters));
        if (is_complex(expected)) {
            return false;
        }
        const auto integrand = [&](double t) {
            const auto y = value_at(f, x, t, parameters);
            return y.imag() == 0.0 ? y.real() : std::numeric_limits<double>::quiet_NaN();
        };
        double quadrature = 0.0;
        double error = 0.0;
        double l1 = 0.0;
        for (std::size_t i = 1; i < edges.size(); ++i) {
            if (edges[i] > edges[i - 1]) {
                double piece_error = 0.0;
                double piece_l1 = 0.0;
                quadrature += sign * integrate_numerically(integrand, edges[i - 1], edges[i], piece_error, piece_l1);
                error += piece_error;
                l1 += piece_l1;
            }
        }
        const auto scale = std::max(1.0, l1);
        return std::isfinite(quadrature) && error <= 1e-6 * scale
            && std::abs(quadrature - expected.real()) <= 1e-6 * scale;
    } catch (const std::exception &) {
        return false;
    }
}

MathSdkStatus compute_integral(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression and variable are required",
            out_error
        );
    }
    const bool has_lower = !is_blank(lower_bound);
    const bool has_upper = !is_blank(upper_bound);
    if (has_lower != has_upper) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "lower_bound and upper_bound must both be provided or both omitted",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        StepTrace antiderivative_steps;
        const auto antiderivative = mathsdk::try_integrate(
            parsed_expr,
            symbol,
            trace == nullptr ? nullptr : &antiderivative_steps
        );
        if (antiderivative.is_null()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "No antiderivative found with the supported rule set "
                "(power rule, exp/log, sin/cos/tan, arctan, sin**2/cos**2, linearity, "
                "linear and u-substitution, integration by parts)",
                out_error
            );
        }
        const auto integral = mathsdk::integral_str(parsed_expr, symbol);

        if (!has_lower) {
            const auto result = mathsdk::str(antiderivative) + " + C";
            explain(trace, "integrate", integral, result, [&](StepTrace &steps) {
                steps = antiderivative_steps;
                steps.add("add_constant", mathsdk::str(antiderivative), result, true);
            });
            return write_result(result, out_result, out_error);
        }

        const auto lower = mathsdk::parse(lower_bound);
        const auto upper = mathsdk::parse(upper_bound);
        if (!SymEngine::free_symbols(*lower).empty() || !SymEngine::free_symbols(*upper).empty()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "lower_bound and upper_bound must be numbers",
                out_error
            );
        }
        const auto lower_value = SymEngine::eval_double(*lower);
        const auto upper_value = SymEngine::eval_double(*upper);
        if (!std::isfinite(lower_value) || !std::isfinite(upper_value)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "lower_bound and upper_bound must be finite",
                out_error
            );
        }
        std::string reason;
        std::vector<double> edges;
        const auto domain = check_interval(
            parsed_expr,
            symbol,
            std::min(lower_value, upper_value),
            std::max(lower_value, upper_value),
            reason,
            edges
        );
        if (domain != MATHSDK_STATUS_OK) {
            return write_error(domain, reason.c_str(), out_error);
        }

        const SymEngine::map_basic_basic at_upper{{symbol, upper}};
        const SymEngine::map_basic_basic at_lower{{symbol, lower}};
        const auto value_at_upper = mathsdk::substitute_real(antiderivative, at_upper);
        const auto value_at_lower = mathsdk::substitute_real(antiderivative, at_lower);
        const auto definite_value = SymEngine::sub(value_at_upper, value_at_lower);

        if (SymEngine::eq(*definite_value, *SymEngine::ComplexInf)
            || SymEngine::eq(*definite_value, *SymEngine::Nan)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "definite integral is unbounded or undefined on this interval",
                out_error
            );
        }
        if (lower_value != upper_value
            && !confirmed_by_quadrature(
                parsed_expr, symbol, edges, lower_value < upper_value ? 1.0 : -1.0, definite_value
            )) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "the value could not be confirmed by numerical integration",
                out_error
            );
        }

        const auto result = mathsdk::str(definite_value);
        explain(
            trace,
            "integrate",
            "Integral(" + mathsdk::str(parsed_expr) + ", " + symbol->get_name() + ", "
                + mathsdk::str(lower) + ", " + mathsdk::str(upper) + ")",
            result,
            [&](StepTrace &steps) {
                steps = antiderivative_steps;
                const auto name = symbol->get_name();
                const auto f = mathsdk::str(antiderivative);
                steps.add(
                    "evaluate_upper_bound",
                    mathsdk::replace_symbol(f, name, mathsdk::str(upper)),
                    mathsdk::str(value_at_upper),
                    true
                );
                steps.add(
                    "evaluate_lower_bound",
                    mathsdk::replace_symbol(f, name, mathsdk::str(lower)),
                    mathsdk::str(value_at_lower),
                    true
                );
                steps.add(
                    "subtract_bounds",
                    mathsdk::wrap(mathsdk::str(value_at_upper)) + " - "
                        + mathsdk::wrap(mathsdk::str(value_at_lower)),
                    result,
                    true
                );
            }
        );
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_series(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(around_point)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, and around_point are required",
            out_error
        );
    }
    if (order < 1 || order > 20) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "order must be between 1 and 20",
            out_error
        );
    }

    try {
        const auto parsed_expr = mathsdk::parse(expression);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        const auto point = mathsdk::parse(around_point);

        static const auto h = SymEngine::symbol("__mathsdk_series_h");
        const SymEngine::map_basic_basic shift{{symbol, SymEngine::add(point, h)}};
        const auto shifted = SymEngine::subs(parsed_expr, shift);

        const auto prec = static_cast<unsigned>(order) + 1;
        const auto series = SymEngine::UnivariateSeries::series(shifted, h->get_name(), prec);

        const SymEngine::RCP<const SymEngine::Basic> offset = SymEngine::eq(*point, *SymEngine::zero)
            ? SymEngine::RCP<const SymEngine::Basic>(symbol)
            : SymEngine::sub(symbol, point);

        std::map<int, SymEngine::RCP<const SymEngine::Basic>> terms;
        for (const auto &[exponent, coefficient] : series->as_dict()) {
            if (exponent >= order) {
                continue;
            }
            terms[exponent] = SymEngine::mul(coefficient, SymEngine::pow(offset, SymEngine::integer(exponent)));
        }

        SymEngine::RCP<const SymEngine::Basic> expansion = SymEngine::zero;
        std::string shown;
        for (const auto &[exponent, term] : terms) {
            if (SymEngine::eq(*term, *SymEngine::zero)) {
                continue;
            }
            expansion = SymEngine::add(expansion, term);
            const auto text = mathsdk::str(term);
            if (shown.empty()) {
                shown = text;
            } else {
                shown += text[0] == '-' ? " - " + text.substr(1) : " + " + text;
            }
        }

        const auto order_term = "O(" + mathsdk::wrap(mathsdk::str(offset)) + "**" + std::to_string(order) + ")";
        const auto result = shown.empty() ? order_term : shown + " + " + order_term;

        explain(trace, "series_expansion", mathsdk::str(parsed_expr), result, [&](StepTrace &steps) {
            mathsdk::trace_series(parsed_expr, symbol, point, order, expansion, result, steps);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_matrix_op(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(operation) || is_blank(matrix_a)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "operation and matrix_a are required",
            out_error
        );
    }

    const std::string op(operation);
    const bool needs_b = (op == "add" || op == "multiply");
    if (needs_b && is_blank(matrix_b)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "matrix_b is required for \"add\" and \"multiply\"",
            out_error
        );
    }

    try {
        const auto a = parse_matrix(matrix_a);
        const auto finish = [&](const std::string &result, const std::string &shown, const SymEngine::DenseMatrix *b) {
            explain(trace, op.c_str(), mathsdk::matrix_str(a), shown, [&](StepTrace &steps) {
                mathsdk::trace_matrix_op(op, a, b, shown, steps);
            });
            return write_result(result, out_result, out_error);
        };

        if (op == "determinant") {
            if (!a.is_square()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "determinant requires a square matrix",
                    out_error
                );
            }
            const auto determinant = a.det();
            const auto result = mathsdk::equivalent(determinant, SymEngine::zero) ? "0" : mathsdk::str(determinant);
            return finish(result, result, nullptr);
        }

        if (op == "inverse") {
            if (!a.is_square()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "inverse requires a square matrix",
                    out_error
                );
            }
            if (mathsdk::equivalent(a.det(), SymEngine::zero)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "matrix is singular; no inverse exists",
                    out_error
                );
            }
            SymEngine::DenseMatrix result(a.nrows(), a.ncols());
            a.inv(result);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), nullptr);
        }

        if (op == "transpose") {
            SymEngine::DenseMatrix result(a.ncols(), a.nrows());
            a.transpose(result);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), nullptr);
        }

        if (op == "add") {
            const auto b = parse_matrix(matrix_b);
            if (a.nrows() != b.nrows() || a.ncols() != b.ncols()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "add requires matrices of the same dimensions",
                    out_error
                );
            }
            SymEngine::DenseMatrix result(a.nrows(), a.ncols());
            a.add_matrix(b, result);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), &b);
        }

        if (op == "multiply") {
            const auto b = parse_matrix(matrix_b);
            if (a.ncols() != b.nrows()) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    "multiply requires A.cols == B.rows",
                    out_error
                );
            }
            SymEngine::DenseMatrix result(a.nrows(), b.ncols());
            a.mul_matrix(b, result);
            return finish(serialize_matrix(result), mathsdk::matrix_str(result), &b);
        }

        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "operation must be one of: determinant, inverse, transpose, add, multiply",
            out_error
        );
    } catch (const std::invalid_argument &error) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, error.what(), out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_ode_solve_separable(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(f_of_x) || is_blank(g_of_y) || is_blank(x_variable) || is_blank(y_variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "f_of_x, g_of_y, x_variable, and y_variable are all required",
            out_error
        );
    }

    try {
        const auto parsed_x = mathsdk::parse(x_variable);
        const auto parsed_y = mathsdk::parse(y_variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_x)
            || !SymEngine::is_a<SymEngine::Symbol>(*parsed_y)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "x_variable and y_variable must each be a single symbol",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_x);
        const auto y = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_y);
        if (SymEngine::eq(*x, *y)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "x_variable and y_variable must be different symbols",
                out_error
            );
        }

        const auto parsed_g = mathsdk::parse(g_of_y);
        if (SymEngine::eq(*parsed_g, *SymEngine::zero)) {
            return write_error(
                MATHSDK_STATUS_DIVISION_BY_ZERO,
                "g_of_y cannot be identically zero",
                out_error
            );
        }
        StepTrace integration_steps;
        auto *integration_trace = trace == nullptr ? nullptr : &integration_steps;
        const auto inverse_g = SymEngine::div(SymEngine::one, parsed_g);
        const auto y_side = mathsdk::try_integrate(inverse_g, y, integration_trace);
        if (y_side.is_null()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not integrate 1/g_of_y with respect to y_variable "
                "using the supported rule set",
                out_error
            );
        }

        const auto parsed_f = mathsdk::parse(f_of_x);
        const auto x_side = mathsdk::try_integrate(parsed_f, x, integration_trace);
        if (x_side.is_null()) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not integrate f_of_x with respect to x_variable "
                "using the supported rule set",
                out_error
            );
        }

        const auto result = mathsdk::str(y_side) + " = " + mathsdk::str(x_side) + " + C";
        const auto equation = "Derivative(" + y->get_name() + ", " + x->get_name() + ") = "
            + mathsdk::wrap(mathsdk::str(parsed_f)) + "*" + mathsdk::wrap(mathsdk::str(parsed_g));
        const auto separated = mathsdk::integral_str(inverse_g, y) + " = "
            + mathsdk::integral_str(parsed_f, x);
        explain(trace, "separate_and_integrate", equation, result, [&](StepTrace &steps) {
            steps.add("separate_variables", equation, separated, true);
            steps.append(integration_steps);
            steps.add("integrate_both_sides", separated, result, true);
        });
        return write_result(result, out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

double real_value_at(const mathsdk::Expr &f, const mathsdk::Var &x, double point)
{
    const auto value = value_at(f, x, point, {});
    return is_complex(value) ? std::numeric_limits<double>::quiet_NaN() : value.real();
}

bool real_bound(const char *text, double &out)
{
    try {
        const auto value = mathsdk::parse(text);
        if (!SymEngine::free_symbols(*value).empty()) {
            return false;
        }
        out = SymEngine::eval_double(*value);
        return std::isfinite(out);
    } catch (const SymEngine::SymEngineException &) {
        return false;
    }
}

// A root where a denominator is also 0 is a hole of the equation, such as
// x = 1 in (x**2 - 1)/(x - 1) = 2. Near a hole f cancels to noise and the
// search stops short of it, so a denominator that changes sign within the
// same step counts too.
bool zeroes_a_denominator(
    const std::vector<mathsdk::Expr> &denominators,
    const mathsdk::Var &x,
    double root,
    double lo,
    double hi
)
{
    return std::any_of(denominators.begin(), denominators.end(), [&](const mathsdk::Expr &denominator) {
        const double at_lo = real_value_at(denominator, x, lo);
        const double at_hi = real_value_at(denominator, x, hi);
        return (at_lo < 0 && at_hi > 0) || (at_lo > 0 && at_hi < 0)
            || std::abs(real_value_at(denominator, x, root)) <= 1e-9 * std::max(std::abs(at_lo), std::abs(at_hi));
    });
}

// A sign change across a pole or a jump, such as tan(x) at pi/2, closes on a
// point where the value is far from 0, so it is not reported as a root.
std::optional<double> crossing(const mathsdk::Expr &f, const mathsdk::Var &x, double lo, double hi, double f_lo, double f_hi)
{
    const double a = lo;
    const double b = hi;
    const double scale = std::max({1.0, std::abs(f_lo), std::abs(f_hi)});
    for (int step = 0; step < 100; ++step) {
        const double mid = lo + (hi - lo) / 2;
        if (mid <= lo || mid >= hi) {
            break;
        }
        const double f_mid = real_value_at(f, x, mid);
        if (!std::isfinite(f_mid)) {
            return std::nullopt;
        }
        if (f_mid == 0) {
            return mid;
        }
        if ((f_mid < 0) == (f_lo < 0)) {
            lo = mid;
            f_lo = f_mid;
        } else {
            hi = mid;
        }
    }
    double root = lo + (hi - lo) / 2;
    const double f_root = real_value_at(f, x, root);
    if (!std::isfinite(f_root) || std::abs(f_root) > 1e-8 * scale) {
        return std::nullopt;
    }
    if (a < 0 && 0 < b && std::abs(root) < 1e-10 && std::abs(real_value_at(f, x, 0)) <= std::abs(f_root)) {
        root = 0;
    }
    return root;
}

MathSdkStatus compute_solve_numeric(
    const char *equation,
    const char *variable,
    const char *lower,
    const char *upper,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable) || is_blank(lower) || is_blank(upper)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation, variable, lower and upper are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        double a = 0;
        double b = 0;
        if (!real_bound(lower, a) || !real_bound(upper, b) || !(a < b)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "lower and upper must be real numbers with lower < upper",
                out_error
            );
        }
        const auto f = parse_zero_form(equation);
        for (const auto &symbol : SymEngine::free_symbols(*f)) {
            if (!SymEngine::eq(*symbol, *x)) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    ("the equation can only contain " + x->get_name()).c_str(),
                    out_error
                );
            }
        }
        mathsdk::Expr numerator;
        mathsdk::Expr denominator;
        SymEngine::as_numer_denom(f, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        auto denominators = mathsdk::typed_denominators(equation);
        denominators.push_back(denominator);

        constexpr int intervals = 1000;
        std::vector<double> points(intervals + 1);
        std::vector<double> values(intervals + 1);
        double largest = -1;
        for (int k = 0; k <= intervals; ++k) {
            points[k] = a + (b - a) * k / intervals;
            values[k] = real_value_at(f, x, points[k]);
            if (std::isfinite(values[k])) {
                largest = std::max(largest, std::abs(values[k]));
            }
            if (k > 0 && values[k] == 0 && values[k - 1] == 0) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "the solutions fill an interval; only isolated roots are listed",
                    out_error
                );
            }
        }
        if (largest >= 0 && largest <= 1e-12) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "every value tried is a solution; only isolated roots are listed",
                out_error
            );
        }

        boost::json::array json_roots;
        const auto keep = [&](double root, int from, int to) {
            if (!zeroes_a_denominator(denominators, x, root, points[from], points[to])) {
                const auto polished = mathsdk::polished_root(f, x, points[from], points[to]);
                json_roots.push_back(boost::json::string(
                    polished ? *polished : mathsdk::str(SymEngine::real_double(root))
                ));
            }
        };
        // Whether f may reach 0 between the neighbors of k without changing
        // sign at any of them. Within a step it falls about as much as it
        // does from one point to the next.
        const auto dips = [&](int k, int from, int to) {
            const double y = std::abs(values[k]);
            const double before = std::abs(values[from]);
            const double after = std::abs(values[to]);
            return std::isfinite(before) && std::isfinite(y) && std::isfinite(after)
                && (values[from] < 0) == (values[k] < 0) && (values[to] < 0) == (values[k] < 0)
                && values[from] != 0 && values[to] != 0
                && (from == k || y < before) && y <= after && y <= 4 * (std::max(before, after) - y);
        };
        for (int k = 0; k <= intervals; ++k) {
            const int from = std::max(k - 1, 0);
            const int to = std::min(k + 1, intervals);
            if (values[k] != 0 && dips(k, from, to)) {
                for (const auto &root : mathsdk::roots_in_dip(f, x, points[from], points[to])) {
                    if (!zeroes_a_denominator(denominators, x, std::stod(root), points[from], points[to])) {
                        json_roots.push_back(boost::json::string(root));
                    }
                }
            }
            if (values[k] == 0) {
                keep(points[k], std::max(k - 1, 0), std::min(k + 1, intervals));
                continue;
            }
            if (k < intervals && std::isfinite(values[k]) && std::isfinite(values[k + 1]) && values[k + 1] != 0
                && (values[k] < 0) != (values[k + 1] < 0)) {
                if (const auto root = crossing(f, x, points[k], points[k + 1], values[k], values[k + 1])) {
                    keep(*root, k, k + 1);
                }
            }
        }
        return write_result(boost::json::serialize(json_roots), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_sample(
    const char *expression,
    const char *variable,
    const char *lower,
    const char *upper,
    int points,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression) || is_blank(variable) || is_blank(lower) || is_blank(upper)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression, variable, lower and upper are required",
            out_error
        );
    }
    if (points < 2 || points > 2000) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "points must be between 2 and 2000", out_error);
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto x = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);
        double a = 0;
        double b = 0;
        if (!real_bound(lower, a) || !real_bound(upper, b) || !(a < b)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "lower and upper must be real numbers with lower < upper",
                out_error
            );
        }
        const auto f = mathsdk::parse(expression);
        if (SymEngine::is_a_Boolean(*f)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "expression cannot be an equation or an inequality",
                out_error
            );
        }
        for (const auto &symbol : SymEngine::free_symbols(*f)) {
            if (!SymEngine::eq(*symbol, *x)) {
                return write_error(
                    MATHSDK_STATUS_INVALID_ARGUMENT,
                    ("the expression can only contain " + x->get_name()).c_str(),
                    out_error
                );
            }
        }
        const auto stretches = mathsdk::sample_curve(
            [&](double point) { return real_value_at(f, x, point); }, a, b, points
        );
        if (stretches.empty()) {
            // Throws for a function with no numeric value here, which would
            // otherwise read as one that is nowhere defined.
            SymEngine::eval_complex_double(
                *mathsdk::substitute_real(f, {{x, SymEngine::real_double(a + (b - a) * 0.382)}})
            );
        }
        boost::json::array json;
        for (const auto &stretch : stretches) {
            boost::json::array pairs;
            for (const auto &point : stretch) {
                pairs.push_back(boost::json::array{point.x, point.y});
            }
            json.push_back(std::move(pairs));
        }
        return write_result(boost::json::serialize(json), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

std::string bound_str(const mathsdk::Expr &bound, const char *infinity)
{
    return bound.is_null() ? infinity : mathsdk::str(bound);
}

MathSdkStatus compute_solve_inequality(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(inequality) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "inequality and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const std::string text(inequality);
        const auto relation = text.find_first_of("<>");
        const std::size_t length = relation != std::string::npos && text.compare(relation + 1, 1, "=") == 0 ? 2 : 1;
        if (relation == std::string::npos
            || text.find_first_of("<>=!", relation + length) != std::string::npos
            || text.find_first_of("=!") < relation) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "the inequality needs exactly one of <, <=, > or >=",
                out_error
            );
        }
        const auto lhs_text = text.substr(0, relation);
        const auto rhs_text = text.substr(relation + length);
        mathsdk::Inequality problem{
            mathsdk::parse(lhs_text),
            mathsdk::parse(rhs_text),
            text.substr(relation, length),
            mathsdk::typed_denominators(lhs_text),
        };
        const auto symbols = SymEngine::free_symbols(*SymEngine::sub(problem.lhs, problem.rhs));
        const auto other_symbol = std::find_if(symbols.begin(), symbols.end(), [&](const auto &each) {
            return !SymEngine::eq(*each, *symbol);
        });
        if (other_symbol != symbols.end()) {
            const auto message = "the solution depends on " + mathsdk::str(*other_symbol)
                + "; the inequality can only contain " + symbol->get_name();
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, message.c_str(), out_error);
        }

        const auto rhs_denominators = mathsdk::typed_denominators(rhs_text);
        problem.denominators.insert(problem.denominators.end(), rhs_denominators.begin(), rhs_denominators.end());
        const auto intervals = mathsdk::inequality_solution(problem, symbol, nullptr);
        explain(
            trace,
            "solve_inequality",
            text,
            mathsdk::intervals_str(intervals),
            [&](StepTrace &steps) { mathsdk::inequality_solution(problem, symbol, &steps); }
        );

        boost::json::array json_intervals;
        for (const auto &interval : intervals) {
            json_intervals.push_back(boost::json::object{
                {"lower", bound_str(interval.lower, "-oo")},
                {"upper", bound_str(interval.upper, "oo")},
                {"lower_closed", interval.lower_closed},
                {"upper_closed", interval.upper_closed},
            });
        }
        return write_result(boost::json::serialize(json_intervals), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_solve_trigonometric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(equation) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equation and variable are required",
            out_error
        );
    }

    try {
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const auto denominators = mathsdk::typed_denominators(equation);
        const auto families = mathsdk::trigonometric_families(equation, denominators, symbol, nullptr);
        explain(
            trace,
            "solve_trigonometric",
            std::string(equation),
            mathsdk::families_str(families, symbol),
            [&](StepTrace &steps) { mathsdk::trigonometric_families(equation, denominators, symbol, &steps); }
        );
        boost::json::array json_families;
        for (const auto &family : families) {
            json_families.push_back(boost::json::object{
                {"value", mathsdk::str(family.value)},
                {"period", mathsdk::str(family.period)},
            });
        }
        return write_result(boost::json::serialize(json_families), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_evaluate_digits(
    const char *expression,
    int digits,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression)) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "Expression cannot be empty", out_error);
    }
    if (digits < 1 || digits > 100) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "digits must be from 1 to 100", out_error);
    }

    try {
        const auto parsed = mathsdk::parse(expression);
        if (SymEngine::eq(*parsed, *SymEngine::ComplexInf)) {
            return write_error(MATHSDK_STATUS_DIVISION_BY_ZERO, "Division by zero", out_error);
        }
        if (SymEngine::eq(*parsed, *SymEngine::Nan)) {
            return write_error(MATHSDK_STATUS_DOMAIN_ERROR, "Expression is undefined", out_error);
        }
        return write_result(mathsdk::digits_of(parsed, static_cast<unsigned>(digits)), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

std::vector<std::pair<unsigned long long, unsigned>> prime_factorization(unsigned long long n)
{
    std::vector<std::pair<unsigned long long, unsigned>> factors;
    for (unsigned long long p = 2; p * p <= n; ++p) {
        unsigned exponent = 0;
        for (; n % p == 0; n /= p) {
            ++exponent;
        }
        if (exponent > 0) {
            factors.emplace_back(p, exponent);
        }
    }
    if (n > 1) {
        factors.emplace_back(n, 1);
    }
    return factors;
}

// Trial division up to 10**12 stays under a million divisions. SymEngine's
// own factorization fills a process-wide prime sieve without a lock, which
// two isolates calling at once would race on.
MathSdkStatus compute_prime_factors(
    const char *number,
    char **out_result,
    char **out_error,
    StepTrace *trace
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(number)) {
        return write_error(MATHSDK_STATUS_INVALID_ARGUMENT, "number is required", out_error);
    }

    try {
        const auto parsed = mathsdk::parse(number);
        if (!SymEngine::is_a<SymEngine::Integer>(*parsed)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "number must be an integer, e.g. \"360\"",
                out_error
            );
        }
        const auto &integer = SymEngine::down_cast<const SymEngine::Integer &>(*parsed);
        if (!integer.is_positive()) {
            return write_error(
                MATHSDK_STATUS_DOMAIN_ERROR,
                "only integers greater than 0 have a prime factorization",
                out_error
            );
        }
        if (integer.as_integer_class() > 1000000000000LL) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "numbers above 10**12 are not factored",
                out_error
            );
        }
        const auto value = std::stoull(integer.__str__());
        const auto factors = prime_factorization(value);

        boost::json::array json_factors;
        std::string product;
        for (const auto &[prime, exponent] : factors) {
            boost::json::object entry;
            entry["prime"] = std::to_string(prime);
            entry["exponent"] = exponent;
            json_factors.push_back(std::move(entry));
            product += (product.empty() ? "" : "*") + std::to_string(prime)
                + (exponent > 1 ? "**" + std::to_string(exponent) : "");
        }
        const auto shown = product.empty() ? std::string("1") : product;
        explain(trace, "prime_factorization", std::to_string(value), shown, [&](StepTrace &steps) {
            auto rest = value;
            for (const auto &[prime, exponent] : factors) {
                for (unsigned i = 0; i < exponent; ++i) {
                    steps.operation(
                        "divide_by_prime",
                        std::to_string(rest),
                        std::to_string(rest / prime),
                        std::to_string(prime)
                    );
                    rest /= prime;
                }
            }
            steps.add("prime_factorization", std::to_string(value), shown, true);
        });
        return write_result(boost::json::serialize(json_factors), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// A difference that does not reduce to 0 can still be 0 through an identity
// SymEngine does not apply, such as sqrt(x**2) = abs(x), so two
// expressions are reported as different only where they evaluate apart.
bool differ_numerically(
    const SymEngine::RCP<const SymEngine::Basic> &a,
    const SymEngine::RCP<const SymEngine::Basic> &b
)
{
    const double samples[] = {0.6180339887, 1.4142135624, -2.2360679775};
    const auto symbols = SymEngine::free_symbols(*SymEngine::sub(a, b));
    for (std::size_t i = 0; i < 3; ++i) {
        SymEngine::map_basic_basic at;
        auto k = i;
        for (const auto &symbol : symbols) {
            at[symbol] = SymEngine::real_double(samples[k++ % 3]);
        }
        try {
            const auto left = SymEngine::eval_double(*mathsdk::substitute_real(a, at));
            const auto right = SymEngine::eval_double(*mathsdk::substitute_real(b, at));
            const auto scale = std::max({1.0, std::abs(left), std::abs(right)});
            if (std::isfinite(left) && std::isfinite(right) && std::abs(left - right) > 1e-9 * scale) {
                return true;
            }
        } catch (const std::exception &) {
        }
    }
    return false;
}

bool same_terms(const std::vector<mathsdk::Expr> &a, const std::vector<mathsdk::Expr> &b)
{
    const auto covered = [](const auto &terms, const auto &by) {
        return std::all_of(terms.begin(), terms.end(), [&](const auto &term) {
            return std::any_of(by.begin(), by.end(), [&](const auto &other) { return SymEngine::eq(*term, *other); });
        });
    };
    return covered(a, b) && covered(b, a);
}

bool differing_domain(
    const mathsdk::Expr &a,
    const std::string &typed_a,
    const mathsdk::Expr &b,
    const std::string &typed_b,
    const mathsdk::Var &x,
    std::vector<mathsdk::Expr> &differing
)
{
    std::vector<mathsdk::Expr> excluded_a;
    std::vector<mathsdk::Expr> excluded_b;
    if (!mathsdk::excluded_values(a, typed_a, x, excluded_a) || !mathsdk::excluded_values(b, typed_b, x, excluded_b)) {
        return false;
    }
    const auto add_unshared = [&](const auto &values, const auto &others) {
        for (const auto &value : values) {
            bool shared = false;
            for (const auto &other : others) {
                shared = shared || mathsdk::equivalent(value, other);
            }
            if (!shared) {
                differing.push_back(value);
            }
        }
    };
    add_unshared(excluded_a, excluded_b);
    add_unshared(excluded_b, excluded_a);
    mathsdk::sort_values(differing);
    return true;
}

} // namespace

const char *math_sdk_version(void) noexcept
{
    return MATHSDK_VERSION;
}

MathSdkStatus math_sdk_evaluate(
    const char *expression,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_evaluate(expression, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_evaluate_steps(
    const char *expression,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_evaluate(expression, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_substitute(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_substitute(expression, variable, value, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_substitute_steps(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_substitute(expression, variable, value, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_evaluate_numeric(
    const char *expression,
    double *out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = 0.0;
    *out_error = nullptr;

    if (is_blank(expression)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "Expression cannot be empty",
            out_error
        );
    }

    SymEngine::RCP<const SymEngine::Basic> parsed;
    try {
        parsed = mathsdk::parse(expression);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }

    if (SymEngine::eq(*parsed, *SymEngine::ComplexInf)) {
        return write_error(MATHSDK_STATUS_DIVISION_BY_ZERO, "Division by zero", out_error);
    }
    if (SymEngine::eq(*parsed, *SymEngine::Nan)) {
        return write_error(MATHSDK_STATUS_DOMAIN_ERROR, "Expression is undefined", out_error);
    }

    try {
        if (!SymEngine::free_symbols(*parsed).empty()) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "Expression has free symbols", out_error);
        }
        const auto value = SymEngine::eval_double(*parsed);
        if (std::isnan(value)) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "Expression has no real value", out_error);
        }
        if (std::isinf(value)) {
            return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, "Expression is too large for a double", out_error);
        }
        *out_result = value;
        return MATHSDK_STATUS_OK;
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus math_sdk_derivative(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_derivative(expression, variable, order, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_derivative_steps(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_derivative(expression, variable, order, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve(equation, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve(equation, variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_linear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_linear_system(equations, variables, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_linear_system_steps(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_linear_system(equations, variables, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_linear_system_method_steps(
    const char *equations,
    const char *variables,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_linear_system(
            equations, variables, out_result, out_error, trace, method == nullptr ? "" : method
        );
    });
}

MathSdkStatus math_sdk_limit(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_limit(expression, variable, target, direction, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_limit_steps(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_limit(expression, variable, target, direction, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_integral(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_integral(expression, variable, lower_bound, upper_bound, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_integral_steps(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_integral(expression, variable, lower_bound, upper_bound, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_series(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_series(expression, variable, around_point, order, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_series_steps(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_series(expression, variable, around_point, order, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_matrix_op(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_matrix_op(operation, matrix_a, matrix_b, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_matrix_op_steps(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_matrix_op(operation, matrix_a, matrix_b, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_ode_solve_separable(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_ode_solve_separable(f_of_x, g_of_y, x_variable, y_variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_ode_solve_separable_steps(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_ode_solve_separable(f_of_x, g_of_y, x_variable, y_variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_equivalent(
    const char *expression_a,
    const char *expression_b,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    if (out_result == nullptr || out_error == nullptr) {
        return MATHSDK_STATUS_INVALID_ARGUMENT;
    }

    *out_result = nullptr;
    *out_error = nullptr;

    if (is_blank(expression_a) || is_blank(expression_b) || is_blank(variable)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "expression_a, expression_b, and variable are required",
            out_error
        );
    }

    try {
        const auto a = mathsdk::parse(expression_a);
        const auto b = mathsdk::parse(expression_b);
        const auto parsed_var = mathsdk::parse(variable);
        if (!SymEngine::is_a<SymEngine::Symbol>(*parsed_var)) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "variable must be a single symbol, e.g. \"x\"",
                out_error
            );
        }
        const auto symbol = SymEngine::rcp_static_cast<const SymEngine::Symbol>(parsed_var);

        const bool equivalent = SymEngine::eq(*a, *b) || mathsdk::equivalent(a, b);
        if (!equivalent && !differ_numerically(a, b)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not decide whether the expressions are equivalent",
                out_error
            );
        }
        std::vector<mathsdk::Expr> differing;
        const bool same_domain = SymEngine::eq(*a, *b)
            && same_terms(mathsdk::typed_denominators(expression_a), mathsdk::typed_denominators(expression_b));
        if (!same_domain && !differing_domain(a, expression_a, b, expression_b, symbol, differing)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "could not find every value where the expressions are undefined",
                out_error
            );
        }
        boost::json::array differ_at;
        for (const auto &value : differing) {
            differ_at.push_back(boost::json::string(mathsdk::str(value)));
        }

        boost::json::object result;
        result["equivalent"] = equivalent;
        result["differ_at"] = differ_at;
        return write_result(boost::json::serialize(result), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus math_sdk_solve_numeric(
    const char *equation,
    const char *variable,
    const char *lower,
    const char *upper,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_numeric(equation, variable, lower, upper, out_result, out_error);
}

MathSdkStatus math_sdk_sample(
    const char *expression,
    const char *variable,
    const char *lower,
    const char *upper,
    int points,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_sample(expression, variable, lower, upper, points, out_result, out_error);
}

MathSdkStatus math_sdk_solve_inequality(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_inequality(inequality, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_inequality_steps(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_inequality(inequality, variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_solve_trigonometric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_solve_trigonometric(equation, variable, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_solve_trigonometric_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_solve_trigonometric(equation, variable, out_result, out_error, trace);
    });
}

MathSdkStatus math_sdk_evaluate_digits(
    const char *expression,
    int digits,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_evaluate_digits(expression, digits, out_result, out_error);
}

MathSdkStatus math_sdk_prime_factors(
    const char *number,
    char **out_result,
    char **out_error
) noexcept
{
    return compute_prime_factors(number, out_result, out_error, nullptr);
}

MathSdkStatus math_sdk_prime_factors_steps(
    const char *number,
    char **out_result,
    char **out_steps,
    char **out_error
) noexcept
{
    return with_steps(out_result, out_steps, out_error, [&](StepTrace *trace) {
        return compute_prime_factors(number, out_result, out_error, trace);
    });
}

void math_sdk_free_string(char *value) noexcept
{
    std::free(value);
}
