#include "mathsdk/math_sdk.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>


#ifndef BOOST_ALL_NO_LIB
#define BOOST_ALL_NO_LIB
#endif
#include <boost/json/src.hpp>

#include <symengine/add.h>
#include <symengine/constants.h>
#include <symengine/derivative.h>
#include <symengine/eval_double.h>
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
        const auto substituted = SymEngine::subs(parsed_expr, replacement);

        if (SymEngine::eq(*substituted, *SymEngine::ComplexInf)) {
            return write_error(MATHSDK_STATUS_DIVISION_BY_ZERO, "Division by zero", out_error);
        }
        if (SymEngine::eq(*substituted, *SymEngine::Nan)) {
            return write_error(MATHSDK_STATUS_DOMAIN_ERROR, "Expression is undefined", out_error);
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
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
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
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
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
        // SymEngine turns non-polynomial terms such as sqrt(x) into constant
        // coefficients, so it reports sqrt(x) = 3 as having no solution.
        SymEngine::RCP<const SymEngine::Basic> numerator, denominator;
        SymEngine::as_numer_denom(zero_form, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        const SymEngine::set_basic variables{symbol};
        if (!SymEngine::is_polynomial(*numerator, variables)
            || !SymEngine::is_polynomial(*denominator, variables)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "Only polynomial and rational equations are supported",
                out_error
            );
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
        // A root of the numerator that also zeroes the denominator is not a
        // solution of the original equation.
        std::vector<mathsdk::Expr> valid;
        for (const auto &root : mathsdk::distinct_roots(roots)) {
            const SymEngine::map_basic_basic at{{symbol, root}};
            if (!mathsdk::equivalent(SymEngine::subs(denominator, at), SymEngine::zero)) {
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

        boost::json::array json_roots;
        for (const auto &root : roots) {
            json_roots.push_back(boost::json::string(mathsdk::str(root)));
        }
        return write_result(boost::json::serialize(json_roots), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

MathSdkStatus compute_solve_linear_system(
    const char *equations,
    const char *variables,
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

    if (is_blank(equations) || is_blank(variables)) {
        return write_error(
            MATHSDK_STATUS_INVALID_ARGUMENT,
            "equations and variables are required",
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

        if (system.size() != symbols.size()) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "the number of equations must match the number of variables",
                out_error
            );
        }

        const auto matrix_form = SymEngine::linear_eqns_to_matrix(system, symbols);
        const auto determinant = matrix_form.first.det();
        if (SymEngine::eq(*determinant, *SymEngine::zero)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "system has no unique solution (inconsistent or underdetermined)",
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
            mathsdk::trace_linear_system(split(equations, ';'), system, symbols, solution, steps);
        });
        return write_result(boost::json::serialize(result_obj), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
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
    SymEngine::map_basic_basic parameters;
    double sample = 0.6180339887;
    for (const auto &symbol : SymEngine::free_symbols(*f)) {
        if (!SymEngine::eq(*symbol, *x)) {
            parameters[symbol] = SymEngine::real_double(sample);
            sample += 0.7071067812;
        }
    }
    const auto value_at = [&](const SymEngine::RCP<const SymEngine::Basic> &expr, double point) {
        auto values = parameters;
        values[x] = SymEngine::real_double(point);
        return SymEngine::eval_double(*SymEngine::subs(expr, values));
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
        const SymEngine::map_basic_basic shift{{symbol, approach}};
        const auto shifted = SymEngine::subs(parsed_expr, shift);

        constexpr unsigned prec = 12;
        const auto series = SymEngine::UnivariateSeries::series(shifted, h->get_name(), prec);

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

        constexpr int min_order = -6;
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

            if (direction == 0 && order % 2 != 0) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "limit diverges with a sign that differs by side; request a one-sided limit",
                    out_error
                );
            }
            const auto coeff_sign = SymEngine::eval_double(*coeff) >= 0.0 ? 1 : -1;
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
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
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
        const auto lower_value = SymEngine::eval_double(*lower);
        const auto upper_value = SymEngine::eval_double(*upper);
        if (lower_value >= upper_value) {
            return write_error(
                MATHSDK_STATUS_INVALID_ARGUMENT,
                "lower_bound must be strictly less than upper_bound",
                out_error
            );
        }

        SymEngine::RCP<const SymEngine::Basic> numerator;
        SymEngine::RCP<const SymEngine::Basic> denominator;
        SymEngine::as_numer_denom(parsed_expr, SymEngine::outArg(numerator), SymEngine::outArg(denominator));
        if (!SymEngine::eq(*denominator, *SymEngine::one)) {
            const auto singularities = SymEngine::solve(denominator, symbol);
            if (SymEngine::is_a<SymEngine::FiniteSet>(*singularities)) {
                for (const auto &root : singularities->get_args()) {
                    try {
                        const auto root_value = SymEngine::eval_double(*root);
                        if (root_value >= lower_value && root_value <= upper_value) {
                            return write_error(
                                MATHSDK_STATUS_NOT_IMPLEMENTED,
                                "integrand has a singularity inside the interval",
                                out_error
                            );
                        }
                    } catch (const std::exception &) {
                    }
                }
            }
        }

        const SymEngine::map_basic_basic at_upper{{symbol, upper}};
        const SymEngine::map_basic_basic at_lower{{symbol, lower}};
        const auto value_at_upper = SymEngine::subs(antiderivative, at_upper);
        const auto value_at_lower = SymEngine::subs(antiderivative, at_lower);
        const auto definite_value = SymEngine::sub(value_at_upper, value_at_lower);

        if (SymEngine::eq(*definite_value, *SymEngine::ComplexInf)
            || SymEngine::eq(*definite_value, *SymEngine::Nan)) {
            return write_error(
                MATHSDK_STATUS_NOT_IMPLEMENTED,
                "definite integral is unbounded or undefined on this interval",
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
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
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
            if (exponent < 0 || exponent >= order) {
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
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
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
            const auto result = mathsdk::str(a.det());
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
            if (SymEngine::eq(*a.det(), *SymEngine::zero)) {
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
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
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
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

// A difference that does not reduce to 0 can still be 0 through an identity
// SymEngine does not apply, such as sin(x)**2 + cos(x)**2 = 1, so two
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
            const auto left = SymEngine::eval_double(*SymEngine::subs(a, at));
            const auto right = SymEngine::eval_double(*SymEngine::subs(b, at));
            const auto scale = std::max({1.0, std::abs(left), std::abs(right)});
            if (std::isfinite(left) && std::isfinite(right) && std::abs(left - right) > 1e-9 * scale) {
                return true;
            }
        } catch (const std::exception &) {
        }
    }
    return false;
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
        *out_result = SymEngine::eval_double(*parsed);
        return MATHSDK_STATUS_OK;
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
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

        bool equivalent = true;
        boost::json::array differ_at;
        if (!SymEngine::eq(*a, *b)) {
            equivalent = mathsdk::equivalent(a, b);
            if (!equivalent && !differ_numerically(a, b)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "could not decide whether the expressions are equivalent",
                    out_error
                );
            }
            std::vector<mathsdk::Expr> excluded_a;
            std::vector<mathsdk::Expr> excluded_b;
            if (!mathsdk::excluded_values(a, symbol, excluded_a)
                || !mathsdk::excluded_values(b, symbol, excluded_b)) {
                return write_error(
                    MATHSDK_STATUS_NOT_IMPLEMENTED,
                    "could not find every value where the expressions are undefined",
                    out_error
                );
            }
            std::vector<mathsdk::Expr> differing;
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
            for (const auto &value : differing) {
                differ_at.push_back(boost::json::string(mathsdk::str(value)));
            }
        }

        boost::json::object result;
        result["equivalent"] = equivalent;
        result["differ_at"] = differ_at;
        return write_result(boost::json::serialize(result), out_result, out_error);
    } catch (SymEngine::SymEngineException &error) {
        return write_error(map_symengine_status(error.error_code()), error.what(), out_error);
    } catch (const std::exception &error) {
        return write_error(MATHSDK_STATUS_NOT_IMPLEMENTED, error.what(), out_error);
    } catch (...) {
        return write_error(MATHSDK_STATUS_INTERNAL_ERROR, "Unknown native error", out_error);
    }
}

void math_sdk_free_string(char *value) noexcept
{
    std::free(value);
}
