#include "mathsdk/math_sdk.h"

#include <cmath>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace
{

int failures = 0;

void check(bool condition, const std::string &message)
{
    if (condition) {
        return;
    }

    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

void expect_result(const char *expression, const char *expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_evaluate(expression, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " status");
    check(error == nullptr, std::string(expression) + " error");
    check(result != nullptr, std::string(expression) + " result allocation");
    if (result != nullptr) {
        check(std::strcmp(result, expected) == 0, std::string(expression) + " value");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_error(const char *expression, MathSdkStatus expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_evaluate(expression, &result, &error);

    check(status == expected, "error status");
    check(result == nullptr, "error result");
    check(error != nullptr, "error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_steps(
    const char *expression,
    const char *expected_result,
    int expected_step_count
)
{
    char *result = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_evaluate_steps(expression, &result, &steps, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " steps status");
    check(error == nullptr, std::string(expression) + " steps error");
    if (result != nullptr) {
        check(
            std::strcmp(result, expected_result) == 0,
            std::string(expression) + " steps result value"
        );
    } else {
        check(false, std::string(expression) + " steps result allocation");
    }
    if (steps != nullptr) {
        const std::string steps_str(steps);
        int rule_count = 0;
        std::size_t pos = 0;
        while ((pos = steps_str.find("\"rule\"", pos)) != std::string::npos) {
            ++rule_count;
            pos += 6;
        }
        check(
            rule_count == expected_step_count,
            std::string(expression) + " steps count (expected "
                + std::to_string(expected_step_count) + ", got "
                + std::to_string(rule_count) + "): " + steps_str
        );
        check(steps_str.front() == '[' && steps_str.back() == ']',
            std::string(expression) + " steps is a JSON array");
    } else {
        check(false, std::string(expression) + " steps allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

using StepsCall = std::function<MathSdkStatus(char **, char **, char **)>;


void expect_trace(
    const std::string &label,
    const StepsCall &call,
    const char *expected_result,
    std::initializer_list<const char *> rules
)
{
    char *result = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    const auto status = call(&result, &steps, &error);

    check(status == MATHSDK_STATUS_OK, label + " steps status");
    check(error == nullptr, label + " steps error");
    if (result != nullptr) {
        check(
            std::strcmp(result, expected_result) == 0,
            label + " steps result: " + result
        );
    } else {
        check(false, label + " steps result allocation");
    }
    if (steps != nullptr) {
        const std::string trace(steps);
        std::size_t position = 0;
        for (const auto *rule : rules) {
            const auto found = trace.find(std::string("\"rule\":\"") + rule + "\"", position);
            check(found != std::string::npos, label + " has " + rule + " in order: " + trace);
            if (found != std::string::npos) {
                position = found + 1;
            }
        }
    } else {
        check(false, label + " steps allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_trace_error(const std::string &label, const StepsCall &call, MathSdkStatus expected)
{
    char *result = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    const auto status = call(&result, &steps, &error);

    check(status == expected, label + " steps error status");
    check(result == nullptr, label + " steps error result");
    check(steps == nullptr, label + " steps error steps");
    check(error != nullptr, label + " steps error message");

    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_steps_error(const char *expression, MathSdkStatus expected)
{
    char *result = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_evaluate_steps(expression, &result, &steps, &error);

    check(status == expected, std::string(expression) + " steps error status");
    check(result == nullptr, std::string(expression) + " steps error result");
    check(steps == nullptr, std::string(expression) + " steps error steps");
    check(error != nullptr, std::string(expression) + " steps error message");

    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_substitute(
    const char *expression,
    const char *variable,
    const char *value,
    const char *expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_substitute(expression, variable, value, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " substitute status");
    check(error == nullptr, std::string(expression) + " substitute error");
    if (result != nullptr) {
        check(std::strcmp(result, expected) == 0, std::string(expression) + " substitute value");
    } else {
        check(false, std::string(expression) + " substitute result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_substitute_error(
    const char *expression,
    const char *variable,
    const char *value,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_substitute(expression, variable, value, &result, &error);

    check(status == expected, std::string(expression) + " substitute error status");
    check(result == nullptr, std::string(expression) + " substitute error result");
    check(error != nullptr, std::string(expression) + " substitute error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_numeric(const char *expression, double expected)
{
    double result = 0.0;
    char *error = nullptr;
    const auto status = math_sdk_evaluate_numeric(expression, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " numeric status");
    check(error == nullptr, std::string(expression) + " numeric error");
    check(std::abs(result - expected) < 1e-9, std::string(expression) + " numeric value");

    math_sdk_free_string(error);
}

void expect_numeric_error(const char *expression, MathSdkStatus expected)
{
    double result = 0.0;
    char *error = nullptr;
    const auto status = math_sdk_evaluate_numeric(expression, &result, &error);

    check(status == expected, std::string(expression) + " numeric error status");
    check(error != nullptr, std::string(expression) + " numeric error message");

    math_sdk_free_string(error);
}

void expect_derivative(
    const char *expression,
    const char *variable,
    int order,
    const char *expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_derivative(expression, variable, order, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " derivative status");
    check(error == nullptr, std::string(expression) + " derivative error");
    if (result != nullptr) {
        check(std::strcmp(result, expected) == 0, std::string(expression) + " derivative value");
    } else {
        check(false, std::string(expression) + " derivative result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_derivative_error(
    const char *expression,
    const char *variable,
    int order,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_derivative(expression, variable, order, &result, &error);

    check(status == expected, std::string(expression) + " derivative error status");
    check(result == nullptr, std::string(expression) + " derivative error result");
    check(error != nullptr, std::string(expression) + " derivative error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_solve_contains(
    const char *equation,
    const char *variable,
    std::initializer_list<const char *> expected_roots
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve(equation, variable, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(equation) + " solve status");
    check(error == nullptr, std::string(equation) + " solve error");
    if (result != nullptr) {
        const std::string result_str(result);
        for (const auto *root : expected_roots) {
            check(
                result_str.find(root) != std::string::npos,
                std::string(equation) + " solve contains " + root + ": " + result_str
            );
        }
    } else {
        check(false, std::string(equation) + " solve result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_solve_exact(const char *equation, const char *expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve(equation, "x", &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(equation) + " solve status: " + (error == nullptr ? "" : error));
    check(
        result != nullptr && std::strcmp(result, expected) == 0,
        std::string(equation) + " solve result: " + (result == nullptr ? "null" : result)
    );

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

std::string intervals_json(std::initializer_list<std::tuple<const char *, const char *, bool, bool>> intervals)
{
    std::string json = "[";
    for (const auto &[lower, upper, lower_closed, upper_closed] : intervals) {
        json += std::string(json.size() > 1 ? "," : "") + "{\"lower\":\"" + lower + "\",\"upper\":\"" + upper
            + "\",\"lower_closed\":" + (lower_closed ? "true" : "false")
            + ",\"upper_closed\":" + (upper_closed ? "true" : "false") + "}";
    }
    return json + "]";
}

void expect_inequality(const char *inequality, const std::string &expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_inequality(inequality, "x", &result, &error);

    check(
        status == MATHSDK_STATUS_OK,
        std::string(inequality) + " inequality status: " + (error == nullptr ? "" : error)
    );
    check(
        result != nullptr && expected == result,
        std::string(inequality) + " inequality result: " + (result == nullptr ? "null" : result)
    );
    math_sdk_free_string(result);
    math_sdk_free_string(error);

    char *steps = nullptr;
    const auto steps_status = math_sdk_solve_inequality_steps(inequality, "x", &result, &steps, &error);
    check(
        steps_status == MATHSDK_STATUS_OK && result != nullptr && expected == result
            && steps != nullptr && std::strlen(steps) > 2,
        std::string(inequality) + " inequality steps keep the result"
    );
    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_inequality_error(const char *inequality, const char *variable, MathSdkStatus expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_inequality(inequality, variable, &result, &error);

    check(status == expected, std::string(inequality) + " inequality error status");
    check(result == nullptr && error != nullptr, std::string(inequality) + " inequality error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

std::string families_json(std::initializer_list<std::pair<const char *, const char *>> families)
{
    std::string json = "[";
    for (const auto &[value, period] : families) {
        json += std::string(json.size() > 1 ? "," : "") + "{\"value\":\"" + value + "\",\"period\":\"" + period
            + "\"}";
    }
    return json + "]";
}

void expect_trigonometric(const char *equation, const std::string &expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_trigonometric(equation, "x", &result, &error);

    check(
        status == MATHSDK_STATUS_OK,
        std::string(equation) + " trigonometric status: " + (error == nullptr ? "" : error)
    );
    check(
        result != nullptr && expected == result,
        std::string(equation) + " trigonometric result: " + (result == nullptr ? "null" : result)
    );
    math_sdk_free_string(result);
    math_sdk_free_string(error);

    char *steps = nullptr;
    const auto steps_status = math_sdk_solve_trigonometric_steps(equation, "x", &result, &steps, &error);
    check(
        steps_status == MATHSDK_STATUS_OK && result != nullptr && expected == result
            && steps != nullptr && std::strlen(steps) > 2,
        std::string(equation) + " trigonometric steps keep the result"
    );
    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_trigonometric_error(const char *equation, const char *variable, MathSdkStatus expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_trigonometric(equation, variable, &result, &error);

    check(status == expected, std::string(equation) + " trigonometric error status");
    check(result == nullptr && error != nullptr, std::string(equation) + " trigonometric error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_solve_error(
    const char *equation,
    const char *variable,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve(equation, variable, &result, &error);

    check(status == expected, std::string(equation) + " solve error status");
    check(error != nullptr, std::string(equation) + " solve error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_linear_system_contains(
    const char *equations,
    const char *variables,
    std::initializer_list<const char *> expected_fragments
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_linear_system(equations, variables, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(equations) + " linear system status");
    check(error == nullptr, std::string(equations) + " linear system error");
    if (result != nullptr) {
        const std::string result_str(result);
        for (const auto *fragment : expected_fragments) {
            check(
                result_str.find(fragment) != std::string::npos,
                std::string(equations) + " linear system contains " + fragment + ": " + result_str
            );
        }
    } else {
        check(false, std::string(equations) + " linear system result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_linear_system_error(
    const char *equations,
    const char *variables,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_linear_system(equations, variables, &result, &error);

    check(status == expected, std::string(equations) + " linear system error status");
    check(error != nullptr, std::string(equations) + " linear system error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_limit(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    const char *expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_limit(expression, variable, target, direction, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " limit status");
    check(error == nullptr, std::string(expression) + " limit error");
    if (result != nullptr) {
        check(std::strcmp(result, expected) == 0, std::string(expression) + " limit value");
    } else {
        check(false, std::string(expression) + " limit result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_limit_error(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_limit(expression, variable, target, direction, &result, &error);

    check(status == expected, std::string(expression) + " limit error status");
    check(error != nullptr, std::string(expression) + " limit error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_integral(
    const char *expression,
    const char *variable,
    const char *lower,
    const char *upper,
    const char *expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_integral(expression, variable, lower, upper, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " integral status");
    check(error == nullptr, std::string(expression) + " integral error");
    if (result != nullptr) {
        check(
            std::strcmp(result, expected) == 0,
            std::string(expression) + " integral value: got [" + result
                + "] expected [" + expected + "]"
        );
    } else {
        check(false, std::string(expression) + " integral result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_integral_error(
    const char *expression,
    const char *variable,
    const char *lower,
    const char *upper,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_integral(expression, variable, lower, upper, &result, &error);

    check(status == expected, std::string(expression) + " integral error status");
    check(error != nullptr, std::string(expression) + " integral error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_divergence(
    const char *expression,
    const char *lower,
    const char *upper,
    std::initializer_list<const char *> fragments
)
{
    expect_integral_error(expression, "x", lower, upper, MATHSDK_STATUS_DOMAIN_ERROR);

    const auto label = std::string(expression) + " from " + lower + " to " + upper;
    char *result = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_integral_steps(expression, "x", lower, upper, &result, &steps, &error);
    check(status == MATHSDK_STATUS_DOMAIN_ERROR, label + " divergence status");
    check(result == nullptr, label + " divergence result");
    check(error != nullptr, label + " divergence message");
    const std::string trace(steps == nullptr ? "" : steps);
    std::size_t position = 0;
    for (const auto *fragment : fragments) {
        const auto found = trace.find(fragment, position);
        check(found != std::string::npos, label + " has " + fragment + " in order: " + trace);
        position = found == std::string::npos ? position : found + 1;
    }
    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_series_contains(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    std::initializer_list<const char *> expected_fragments
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_series(expression, variable, around_point, order, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " series status");
    check(error == nullptr, std::string(expression) + " series error");
    if (result != nullptr) {
        const std::string result_str(result);
        for (const auto *fragment : expected_fragments) {
            check(
                result_str.find(fragment) != std::string::npos,
                std::string(expression) + " series contains " + fragment + ": " + result_str
            );
        }
    } else {
        check(false, std::string(expression) + " series result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_series_error(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_series(expression, variable, around_point, order, &result, &error);

    check(status == expected, std::string(expression) + " series error status");
    check(error != nullptr, std::string(expression) + " series error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_matrix(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    const char *expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_matrix_op(operation, matrix_a, matrix_b, &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(operation) + " matrix status");
    check(error == nullptr, std::string(operation) + " matrix error");
    if (result != nullptr) {
        check(
            std::strcmp(result, expected) == 0,
            std::string(operation) + " matrix value: got [" + result + "] expected [" + expected + "]"
        );
    } else {
        check(false, std::string(operation) + " matrix result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_matrix_error(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_matrix_op(operation, matrix_a, matrix_b, &result, &error);

    check(status == expected, std::string(operation) + " matrix error status");
    check(error != nullptr, std::string(operation) + " matrix error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_ode(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    const char *expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_ode_solve_separable(
        f_of_x, g_of_y, x_variable, y_variable, &result, &error
    );

    check(status == MATHSDK_STATUS_OK, std::string(f_of_x) + " ode status");
    check(error == nullptr, std::string(f_of_x) + " ode error");
    if (result != nullptr) {
        check(
            std::strcmp(result, expected) == 0,
            std::string(f_of_x) + " ode value: got [" + result + "] expected [" + expected + "]"
        );
    } else {
        check(false, std::string(f_of_x) + " ode result allocation");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_ode_error(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    MathSdkStatus expected
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_ode_solve_separable(
        f_of_x, g_of_y, x_variable, y_variable, &result, &error
    );

    check(status == expected, std::string(f_of_x) + " ode error status");
    check(error != nullptr, std::string(f_of_x) + " ode error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_antiderivative(const char *integrand, const char *expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_integral(integrand, "x", nullptr, nullptr, &result, &error);
    const auto label = std::string("integral of ") + integrand;
    check(status == MATHSDK_STATUS_OK, label + " status: " + (error ? error : ""));

    if (result != nullptr) {
        std::string antiderivative(result);
        const auto constant = antiderivative.rfind(" + C");
        check(constant != std::string::npos, label + " ends with + C: " + antiderivative);
        antiderivative = antiderivative.substr(0, constant);
        char *comparison = nullptr;
        char *comparison_error = nullptr;
        math_sdk_equivalent(antiderivative.c_str(), expected, "x", &comparison, &comparison_error);
        check(
            comparison != nullptr
                && std::string(comparison).rfind("{\"equivalent\":true", 0) == 0,
            label + ": got [" + antiderivative + "] expected [" + expected + "]"
        );
        math_sdk_free_string(comparison);
        math_sdk_free_string(comparison_error);
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_division(const char *dividend, const char *divisor, const char *quotient, const char *remainder)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_divide_polynomials(dividend, divisor, "x", &result, &error);
    const auto expected = std::string("{\"quotient\":\"") + quotient + "\",\"remainder\":\"" + remainder + "\"}";
    check(
        status == MATHSDK_STATUS_OK && result != nullptr && expected == result,
        std::string("(") + dividend + ")/(" + divisor + "): got " + (result ? result : (error ? error : "(null)"))
            + ", expected " + expected
    );
    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_limit_correct_or_unsupported(
    const char *expression,
    const char *target,
    const char *correct,
    int direction = 0
)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_limit(expression, "x", target, direction, &result, &error);
    const auto label = std::string("limit ") + expression + " at " + target;

    if (status == MATHSDK_STATUS_OK) {
        check(
            result != nullptr && std::strcmp(result, correct) == 0,
            label + ": got [" + (result ? result : "(null)") + "] expected [" + correct + "]"
        );
    } else {
        check(status == MATHSDK_STATUS_NOT_IMPLEMENTED, label + " fails only as NOT_IMPLEMENTED");
    }

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_equivalent(const char *a, const char *b, const char *expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_equivalent(a, b, "x", &result, &error);
    const auto label = std::string(a) + " vs " + b;

    check(status == MATHSDK_STATUS_OK, label + " equivalent status: " + (error ? error : ""));
    check(
        result != nullptr && std::strcmp(result, expected) == 0,
        label + " equivalent: got [" + (result ? result : "(null)") + "] expected [" + expected + "]"
    );

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

void expect_equivalent_error(const char *a, const char *b, const char *variable, MathSdkStatus expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_equivalent(a, b, variable, &result, &error);
    const auto label = std::string(a) + " vs " + b;

    check(status == expected, label + " equivalent error status");
    check(result == nullptr, label + " equivalent error result");
    check(error != nullptr, label + " equivalent error message");

    math_sdk_free_string(result);
    math_sdk_free_string(error);
}

} // namespace

int main()
{
    check(std::strcmp(math_sdk_version(), MATHSDK_EXPECTED_VERSION) == 0, "SDK version");
    expect_result("2 + 3 * 4", "14");
    expect_result("1/3 + 1/6", "1/2");
    expect_result("2*x + 3*x", "5*x");
    expect_result("2^10", "1024");
    expect_result("gcd(12, 18)", "6");
    expect_result("gcd(-12, 18, 30)", "6");
    expect_result("lcm(4, 6, 10)", "60");
    expect_result("factorial(5)", "120");
    expect_result("factorial(0)", "1");
    expect_result("binomial(5, 2)", "10");
    expect_result("binomial(3, 5)", "0");
    expect_result("factorial(gcd(12, 18)) + 1", "721");
    expect_result("gcd(x, 4)", "gcd(x, 4)");
    expect_error("factorial(-1)", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_error("factorial(1001)", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_error("binomial(-2, 1)", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_result("sqrt(16)", "4");
    expect_error("", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_error("2 +", MATHSDK_STATUS_PARSE_ERROR);
    expect_error("1/0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_error("0/0", MATHSDK_STATUS_DOMAIN_ERROR);

    char *error = nullptr;
    check(
        math_sdk_evaluate("1", nullptr, &error)
            == MATHSDK_STATUS_INVALID_ARGUMENT,
        "null result pointer"
    );
    math_sdk_free_string(error);


    expect_steps("2 + 3 * 4", "14", 2);
    expect_steps("1/3 + 1/6", "1/2", 3);
    expect_steps("2^10", "1024", 1);
    expect_steps("sqrt(16)", "4", 1);
    expect_steps("(2 + 3) * 4", "20", 2);
    expect_steps("7", "7", 1);
    expect_steps(
        "1/3037000500 + 1/3037000501", "6074001001/9223372040037250500", 2
    );
    expect_steps("sqrt(2)", "sqrt(2)", 1);
    expect_steps("2*x + 3*x", "5*x", 1);

    expect_steps_error("", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_steps_error("2 +", MATHSDK_STATUS_PARSE_ERROR);
    expect_steps_error("1/0", MATHSDK_STATUS_DIVISION_BY_ZERO);

    char *steps_null_check_error = nullptr;
    check(
        math_sdk_evaluate_steps("1", nullptr, nullptr, &steps_null_check_error)
            == MATHSDK_STATUS_INVALID_ARGUMENT,
        "evaluate_steps null result pointer"
    );
    math_sdk_free_string(steps_null_check_error);

    expect_substitute("x^2 + 2*x + 1", "x", "3", "16");
    expect_substitute("x**(1/3)", "x", "-8", "-2");
    expect_substitute("log(abs(x))", "x", "-E", "1");
    expect_substitute("factorial(x) + gcd(x, 4)", "x", "5", "121");
    expect_substitute("(-factorial(x))**(1/3)", "x", "2", "-2**(1/3)");
    expect_substitute("x**(2/3) + 1", "x", "-8", "5");
    expect_substitute("sqrt(x)", "x", "-4", "2*I");
    {
        char *substituted = nullptr;
        char *canonical = nullptr;
        char *error = nullptr;
        math_sdk_substitute("x + y", "x", "5", &substituted, &error);
        math_sdk_evaluate("5 + y", &canonical, &error);
        check(
            substituted != nullptr && canonical != nullptr
                && std::strcmp(substituted, canonical) == 0,
            "x + y substitute matches evaluate(5 + y)"
        );
        math_sdk_free_string(substituted);
        math_sdk_free_string(canonical);
        math_sdk_free_string(error);
    }
    expect_substitute_error("x", "x", "1/0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_substitute_error("x", "2", "1", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_substitute_error("", "x", "1", MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_numeric("1/4", 0.25);
    expect_numeric("2^10", 1024.0);
    expect_numeric("sqrt(2)", 1.4142135623730951);
    expect_numeric_error("", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_numeric_error("2 +", MATHSDK_STATUS_PARSE_ERROR);
    expect_numeric_error("1/0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_numeric_error("x + 1", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric_error("asin(2)", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric_error("2**100000", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric_error("-exp(1000)", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric("2**100000/2**99999", 2.0);
    expect_numeric_error("acos(3)", MATHSDK_STATUS_NOT_IMPLEMENTED);

    {
        char *derived = nullptr;
        char *canonical = nullptr;
        char *error = nullptr;
        math_sdk_derivative("x^2 + 2*x", "x", 1, &derived, &error);
        math_sdk_evaluate("2*x + 2", &canonical, &error);
        check(
            derived != nullptr && canonical != nullptr
                && std::strcmp(derived, canonical) == 0,
            "x^2 + 2*x derivative matches evaluate(2*x + 2)"
        );
        math_sdk_free_string(derived);
        math_sdk_free_string(canonical);
        math_sdk_free_string(error);
    }
    expect_derivative("x^3", "x", 2, "6*x");
    expect_derivative("5", "x", 1, "0");
    expect_derivative_error("x^2", "2", 1, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_derivative_error("x^2", "x", 0, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_derivative_error("x^2", "x", 11, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_derivative_error("", "x", 1, MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_solve_contains("x^2 - 4 = 0", "x", {"-2", "2"});
    expect_solve_contains("x - 5 = 0", "x", {"5"});
    expect_solve_contains("x^2 + 1 = 0", "x", {"I"});
    expect_solve_error("x^2", "2", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_solve_error("", "x", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_solve_error("y^2 = 9", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("x + y = x + 2", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("sin(x) = 0", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_contains("1/x = 2", "x", {"1/2"});
    expect_solve_contains("(x + 1)*(x - 2) = 0", "x", {"-1", "2"});
    expect_solve_error("sqrt(x) = 3", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    for (const auto &[equation, expected] : std::vector<std::pair<const char *, const char *>>{
             {"2^(x+1) = 8", "[\"2\"]"},
             {"exp(x) = 1", "[\"0\"]"},
             {"4^x - 3*2^x + 2 = 0", "[\"0\",\"1\"]"},
             {"3^(2*x) - 4*3^x + 3 = 0", "[\"0\",\"1\"]"},
             {"exp(2*x) - 5*exp(x) + 6 = 0", "[\"log(2)\",\"log(3)\"]"},
             {"2^x = 3", "[\"log(3)/log(2)\"]"},
             {"2^x + 2^(-x) = 5/2", "[\"1\",\"-1\"]"},
             {"9^x = 27", "[\"3/2\"]"},
             {"(1/2)^x = 8", "[\"-3\"]"},
             {"sqrt(2)^x = 4", "[\"4\"]"},
             {"2^(x/2) = 4", "[\"4\"]"},
             {"4^x - 2^(x+1) = 0", "[\"1\"]"},
             {"2^(x^2 - 3*x) = 1/4", "[\"1\",\"2\"]"},
             {"exp(x) = -1", "[]"},
             {"log(x) + log(x + 3) = log(10)", "[\"2\"]"},
             {"log(x, 10) = 2", "[\"100\"]"},
             {"log(x) = 2", "[\"exp(2)\"]"},
             {"log(x) - log(x - 1) = log(2)", "[\"2\"]"},
             {"log(x^2) = 2*log(3)", "[\"3\",\"-3\"]"},
             {"log(x, 2) + log(x - 2, 2) = 3", "[\"4\"]"},
             {"log(x - 5) = log(1 - x)", "[]"},
         }) {
        expect_solve_exact(equation, expected);
    }
    expect_solve_error("2^x = 3^x", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("2^x = a", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("x*2^x = 1", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("log(x)^2 = 1", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("log(x) + x = 2", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("log(x) = a", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("log(2*x) - log(x) = log(2)", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("4^x = 2^(2*x)", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);

    expect_inequality("x^2 - 4 > 0", intervals_json({{"-oo", "-2", false, false}, {"2", "oo", false, false}}));
    expect_inequality("x^2 - 4 >= 0", intervals_json({{"-oo", "-2", false, true}, {"2", "oo", true, false}}));
    expect_inequality("x^2 - 4 < 0", intervals_json({{"-2", "2", false, false}}));
    expect_inequality("x^2 <= 0", intervals_json({{"0", "0", true, true}}));
    expect_inequality("x^2 < 0", "[]");
    expect_inequality("x^2 + 1 > 0", intervals_json({{"-oo", "oo", false, false}}));
    expect_inequality("x - x >= 0", intervals_json({{"-oo", "oo", false, false}}));
    expect_inequality("(x - 1)/(x + 2) <= 0", intervals_json({{"-2", "1", false, true}}));
    expect_inequality("1/x > 2", intervals_json({{"0", "1/2", false, false}}));
    expect_inequality("x^2 > 2", intervals_json({{"-oo", "-sqrt(2)", false, false}, {"sqrt(2)", "oo", false, false}}));
    expect_inequality("(x - 1)^2*(x - 3) >= 0", intervals_json({{"1", "1", true, true}, {"3", "oo", true, false}}));
    expect_inequality("x^3 - 6*x^2 + 11*x - 6 < 0", intervals_json({{"-oo", "1", false, false}, {"2", "3", false, false}}));
    expect_inequality("2*x + 1 < x - 3", intervals_json({{"-oo", "-4", false, false}}));
    expect_inequality("x^2 >= 2*x + 3", intervals_json({{"-oo", "-1", false, true}, {"3", "oo", true, false}}));
    expect_inequality("x^2/x >= 0", intervals_json({{"0", "oo", false, false}}));
    expect_inequality("(x^2 - 1)/(x - 1) > 0", intervals_json({{"-1", "1", false, false}, {"1", "oo", false, false}}));
    expect_inequality("x <= 1", intervals_json({{"-oo", "1", false, true}}));
    expect_inequality("x^4 - x^2 - 1 > 0", intervals_json({
        {"-oo", "-sqrt(1/2 + (1/2)*sqrt(5))", false, false}, {"sqrt(1/2 + (1/2)*sqrt(5))", "oo", false, false},
    }));
    expect_inequality("0.5*x > 1", intervals_json({{"2.0", "oo", false, false}}));
    for (const auto *invalid : {"x = 1", "x == 1", "x != 1", "1 < x < 3", "x <> 1", "x =< 1", "x", ""}) {
        expect_inequality_error(invalid, "x", MATHSDK_STATUS_INVALID_ARGUMENT);
    }
    expect_inequality_error("x > 1", "2", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_inequality_error("x^2 >", "x", MATHSDK_STATUS_PARSE_ERROR);
    for (const auto *unsupported : {"x - a > 0", "sin(x) > 0", "sqrt(x) > 1", "x^3 - 3*x + 1 > 0"}) {
        expect_inequality_error(unsupported, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }

    const auto two_pi = "2*pi";
    expect_trigonometric("sin(x) = 1/2", families_json({{"(1/6)*pi", two_pi}, {"(5/6)*pi", two_pi}}));
    expect_trigonometric("sin(x) = 0", families_json({{"0", "pi"}}));
    expect_trigonometric("cos(x) = 0", families_json({{"(1/2)*pi", "pi"}}));
    expect_trigonometric("cos(x) = 1", families_json({{"0", two_pi}}));
    expect_trigonometric("tan(x) = 1", families_json({{"(1/4)*pi", "pi"}}));
    expect_trigonometric("tan(x) = -sqrt(3)", families_json({{"(2/3)*pi", "pi"}}));
    expect_trigonometric("sin(x)^2 = 1/4", families_json({{"(1/6)*pi", "pi"}, {"(5/6)*pi", "pi"}}));
    expect_trigonometric(
        "2*cos(x)^2 - cos(x) - 1 = 0",
        families_json({{"0", two_pi}, {"(2/3)*pi", two_pi}, {"(4/3)*pi", two_pi}})
    );
    expect_trigonometric(
        "2*sin(x)^2 + 3*cos(x) - 3 = 0",
        families_json({{"0", two_pi}, {"(1/3)*pi", two_pi}, {"(5/3)*pi", two_pi}})
    );
    expect_trigonometric("sin(2*x) = sqrt(3)/2", families_json({{"(1/6)*pi", "pi"}, {"(1/3)*pi", "pi"}}));
    expect_trigonometric("sin(3*x) = 0", families_json({{"0", "(1/3)*pi"}}));
    expect_trigonometric("cos(x/2) = -1", families_json({{"2*pi", "4*pi"}}));
    expect_trigonometric("cos(-2*x) = 1/2", families_json({{"(1/6)*pi", "pi"}, {"(5/6)*pi", "pi"}}));
    expect_trigonometric("sin(x + pi/3) = 1/2", families_json({{"(1/2)*pi", two_pi}, {"(11/6)*pi", two_pi}}));
    expect_trigonometric("sin(-x) = 1/2", families_json({{"(7/6)*pi", two_pi}, {"(11/6)*pi", two_pi}}));
    expect_trigonometric("sin(x) = 1/3", families_json({{"asin(1/3)", two_pi}, {"pi - asin(1/3)", two_pi}}));
    expect_trigonometric("1/sin(x) = 2", families_json({{"(1/6)*pi", two_pi}, {"(5/6)*pi", two_pi}}));
    expect_trigonometric("sin(x)^2/sin(x) = 0", "[]");
    expect_trigonometric("sin(x) = 2", "[]");
    for (const auto *unsupported : {
             "sin(x)^2 + cos(x)^2 = 1",
             "sin(x) = cos(x)",
             "sin(2*x) = sin(x)",
             "sin(x) = x",
             "sin(x^2) = 0",
             "x^2 = 1",
             "x*sin(x)/x = 0",
             "sin(a*x) = 0",
         }) {
        expect_trigonometric_error(unsupported, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_trigonometric_error("sin(x) = 0", "2", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_trigonometric_error("", "x", MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_trace("solve rational inequality", [](char **r, char **s, char **e) {
        return math_sdk_solve_inequality_steps("(x - 1)/(x + 2) <= 0", "x", r, s, e);
    },
        intervals_json({{"-2", "1", false, true}}).c_str(),
        {"domain_restriction", "related_equation", "sign_table", "include_endpoints"});
    expect_trace("solve quadratic inequality", [](char **r, char **s, char **e) {
        return math_sdk_solve_inequality_steps("x^2 >= 2*x + 3", "x", r, s, e);
    },
        intervals_json({{"-oo", "-1", false, true}, {"3", "oo", true, false}}).c_str(),
        {"move_terms", "related_equation", "quadratic_formula", "sign_table", "include_endpoints"});
    for (const auto &[inequality, fragment] : std::vector<std::pair<const char *, const char *>>{
             {"(x - 1)/(x + 2) <= 0", "{\"interval\":\"(-2, 1)\",\"test\":\"0\",\"sign\":\"negative\"}"},
             {"(x - 1)/(x + 2) <= 0", "\"before\":\"(-2, 1)\",\"after\":\"(-2, 1]\""},
             {"x^2 <= 0", "\"before\":\"EmptySet\",\"after\":\"{0}\""},
             {"x^2 > 2", "\"after\":\"(-oo, -sqrt(2)) U (sqrt(2), oo)\",\"rule\":\"sign_table\""},
             {"x^2 + 1 > 0", "{\"interval\":\"(-oo, oo)\",\"test\":\"0\",\"sign\":\"positive\"}"},
         }) {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_inequality_steps(inequality, "x", &roots, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find(fragment) != std::string::npos,
            std::string(inequality) + " trace has " + fragment + ": " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace_error("inequality steps for an equation", [](char **r, char **s, char **e) {
        return math_sdk_solve_inequality_steps("x = 1", "x", r, s, e);
    }, MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_trace("solve trigonometric equation with the Pythagorean identity", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("2*sin(x)^2 + 3*cos(x) - 3 = 0", "x", r, s, e);
    },
        families_json({{"0", "2*pi"}, {"(1/3)*pi", "2*pi"}, {"(5/3)*pi", "2*pi"}}).c_str(),
        {"pythagorean_identity", "substitution", "quadratic_formula", "general_solution", "general_solution",
         "simplify_families"});
    expect_trace("solve trigonometric equation in 2*x", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(2*x) = sqrt(3)/2", "x", r, s, e);
    }, families_json({{"(1/6)*pi", "pi"}, {"(1/3)*pi", "pi"}}).c_str(), {"general_solution", "solve_for_variable"});
    expect_trace("solve trigonometric equation with a cancelled denominator", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x)^2/sin(x) = 0", "x", r, s, e);
    }, "[]", {"domain_restriction", "general_solution", "discard_roots"});
    expect_trace("solve trigonometric equation without solutions", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x) = 2", "x", r, s, e);
    }, "[]", {"discard_roots"});
    for (const auto &[equation, fragment] : std::vector<std::pair<const char *, const char *>>{
             {"sin(x) = 0",
              "\"before\":\"x = 2*k*pi, x = pi + 2*k*pi\",\"after\":\"x = k*pi\",\"rule\":\"simplify_families\""},
             {"cos(x) = -1/2",
              "\"after\":\"x = (2/3)*pi + 2*k*pi, x = (-2/3)*pi + 2*k*pi\",\"rule\":\"general_solution\","
              "\"data\":{\"reference_angle\":\"(2/3)*pi\"}"},
             {"tan(x) = 1", "\"after\":\"x = (1/4)*pi + k*pi\""},
         }) {
        char *families = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_trigonometric_steps(equation, "x", &families, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find(fragment) != std::string::npos,
            std::string(equation) + " trace has " + fragment + ": " + trace
        );
        math_sdk_free_string(families);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace_error("trigonometric steps outside the rule set", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x) = x", "x", r, s, e);
    }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("x*sqrt(x - 1) = 0", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_inequality_error("x^4 - x^3 + 5*x^2 + 3*x - 3 <= 0", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);

    expect_linear_system_contains("2*x + y = 5;x - y = 1", "x,y", {"\"x\":\"2\"", "\"y\":\"1\""});
    expect_linear_system_error("x + y = 1;x + y = 2", "x,y", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_linear_system_contains("x + y = 1", "x,y", {"{\"x\":\"-y + 1\",\"y\":\"y\"}"});
    expect_linear_system_contains("x + y = 1;2*x + 2*y = 2", "x,y", {"{\"x\":\"-y + 1\",\"y\":\"y\"}"});
    expect_linear_system_contains(
        "x + y + z = 6;x - y = 0;2*x + z = 6",
        "x,y,z",
        {"{\"x\":\"(-1/2)*z + 3\",\"y\":\"(-1/2)*z + 3\",\"z\":\"z\"}"}
    );
    expect_linear_system_contains("x + y = 3;x - y = 1;2*x + y = 5", "x,y", {"{\"x\":\"2\",\"y\":\"1\"}"});
    expect_linear_system_error("x + y = 3;x - y = 1;x = 5", "x,y", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_linear_system_error("x/2 + y = 1;x + 2*y = 3", "x,y", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_linear_system_error("a*x + y = 1;a*x + y = 2", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_error("0.5*x + y = 1;x + 2*y = 2", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_error("", "x", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_linear_system_error("sin(x) + y = 1;x - y = 0", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_error("x*y = 1;x + y = 2", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_error("x**2 + y = 3;x - y = 1", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_error(
        "(1 + sqrt(2))*x + y = 1;(3 + 2*sqrt(2))*x + (1 + sqrt(2))*y = 2",
        "x,y",
        MATHSDK_STATUS_NOT_IMPLEMENTED
    );
    expect_linear_system_contains("a*x + y = 1;x - y = 0", "x,y", {"\"x\":", "a"});

    expect_limit("x + 1", "x", "2", 0, "3");
    expect_limit("sin(x)/x", "x", "0", 0, "1");
    expect_limit("1/x^2", "x", "0", 0, "oo");
    expect_limit("1/x", "x", "0", 1, "oo");
    expect_limit("1/x", "x", "0", -1, "-oo");
    expect_limit_error("1/x", "x", "0", 0, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_limit("1/x**8 + 1", "x", "0", 0, "oo");
    expect_limit("-1/x**7", "x", "0", 1, "-oo");
    expect_limit_error("x", "2", "0", 0, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_limit_error("x**2", "x", "x + 1", 0, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_limit("sin(x)/x", "x", "a", 0, "sin(a)/a");
    expect_limit("x**2", "x", "a", 0, "a**2");
    expect_limit("sin(x)/x", "x", "a + 1", 0, "sin(a + 1)/(a + 1)");
    expect_limit("log(x)", "x", "a*b", 0, "log(a*b)");
    expect_limit("(x**2 - a**2)/(x - a)", "x", "a", 0, "2*a");
    expect_limit("x*log(x)", "x", "0", 1, "0");
    expect_limit("log(x)", "x", "0", 1, "-oo");
    expect_limit("sqrt(x)", "x", "0", 1, "0");
    expect_limit("exp(1/x)", "x", "0", 1, "oo");
    expect_limit("exp(1/x)", "x", "0", -1, "0");
    expect_limit("exp(-1/x**2)", "x", "0", 0, "0");
    expect_limit("x**x", "x", "0", 1, "1");
    expect_limit("atan(1/x)", "x", "0", 1, "(1/2)*pi");
    expect_limit("exp(-x)", "x", "oo", 0, "0");
    expect_limit("exp(x)", "x", "-oo", 0, "0");
    expect_limit("exp(x)", "x", "oo", 0, "oo");
    expect_limit("x**5*exp(-x)", "x", "oo", 0, "0");
    expect_limit("exp(x)/x**5", "x", "oo", 0, "oo");
    expect_limit("log(x)", "x", "oo", 0, "oo");
    expect_limit("log(x)/x", "x", "oo", 0, "0");
    expect_limit("1/log(x)", "x", "oo", 0, "0");
    expect_limit("x/log(x)", "x", "oo", 0, "oo");
    expect_limit("atan(x)", "x", "oo", 0, "(1/2)*pi");
    expect_limit("atan(x)", "x", "-oo", 0, "(-1/2)*pi");
    expect_limit("(1 + 1/x)**x", "x", "oo", 0, "E");
    expect_limit("(1 + 2/x)**(3*x)", "x", "oo", 0, "exp(6)");
    expect_limit("sqrt(x**2 + x) - x", "x", "oo", 0, "1/2");
    expect_limit("x*log(1 + 1/x)", "x", "oo", 0, "1");
    expect_limit("log(x) - log(x + 1)", "x", "oo", 0, "0");
    expect_limit("log(2*x) - log(x)", "x", "oo", 0, "log(2)");
    expect_limit("x**(1/x)", "x", "oo", 0, "1");
    expect_limit("(2**x + 3**x)**(1/x)", "x", "oo", 0, "3");
    expect_limit("sin(x)/x", "x", "oo", 0, "0");
    expect_limit("x*sin(1/x)", "x", "oo", 0, "1");
    expect_limit("exp(x)/(exp(x) + 1)", "x", "oo", 0, "1");
    expect_limit("a*exp(-x) + b", "x", "oo", 0, "b");
    expect_limit_error("sin(x)", "x", "oo", 0, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_limit_error("x*cos(x)", "x", "oo", 0, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_limit_error("sin(1/x)", "x", "0", 0, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_limit_error("exp(1/x)", "x", "0", 0, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_limit_error("atan(1/x)", "x", "0", 0, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_limit_error("log(x)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("exp(a*x)", "x", "oo", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sin(x)**2 + cos(x)**2 + sin(x)", "x", "oo", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("", "x", "0", 0, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_limit_error("x", "x", "0", 2, MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_integral("x^2", "x", nullptr, nullptr, "(1/3)*x**3 + C");
    expect_integral("2*x + 3", "x", nullptr, nullptr, "x**2 + 3*x + C");
    expect_integral("cos(2*x)", "x", nullptr, nullptr, "(1/2)*sin(2*x) + C");
    expect_integral("x^2", "x", "0", "3", "9");
    expect_integral("1/x", "x", "1", "2", "log(2)");
    expect_integral("1/x", "x", nullptr, nullptr, "log(abs(x)) + C");
    expect_integral("1/x", "x", "-2", "-1", "-log(2)");
    expect_integral("1/(1 - x)", "x", "2", "3", "-log(2)");
    expect_integral("1/x", "x", "1", "E", "1");
    expect_integral("tan(x)", "x", "0", "1", "-log(cos(1))");
    expect_integral("x/(x**2 + 1)", "x", nullptr, nullptr, "(1/2)*log(x**2 + 1) + C");
    expect_integral("1/(2*x + 3)", "x", nullptr, nullptr, "(1/2)*log(abs(2*x + 3)) + C");
    expect_integral("tan(x)", "x", nullptr, nullptr, "-log(abs(cos(x))) + C");
    expect_integral("x**(1/3)", "x", "-8", "0", "-12");
    expect_integral("x^2", "x", "1", "0", "-1/3");
    expect_integral("x^2", "x", "1", "1", "0");
    expect_integral("1/sqrt(x)", "x", "0", "1", "2");
    expect_integral("x**(1/3)", "x", "-1", "8", "45/4");
    expect_integral("tan(x)", "x", "2", "4", "log(-cos(2)) - log(-cos(4))");
    expect_integral("a*x", "x", "0", "1", "(1/2)*a");
    expect_integral("cos(1000*x)", "x", "0", "3", "(1/1000)*sin(3000)");
    expect_integral("x**(-2/3)", "x", "-1", "1", "6");
    expect_integral("1/sqrt(1 - x)", "x", "0", "1", "2");
    expect_integral("1/(x*log(x))", "x", "2", "3", "-log(log(2)) + log(log(3))");
    expect_integral("log(x + 1)", "x", "-1", "1", "-2 + 2*log(2)");
    expect_integral("log(x)", "x", "0", "1", "-1");
    expect_integral("x*log(x)", "x", "0", "1", "-1/4");
    expect_integral("log(x)", "x", "1", "0", "1");
    expect_integral("exp(1/x)/x**2", "x", "-1", "0", "exp(-1)");
    expect_integral("exp(-x)", "x", "0", "oo", "1");
    expect_integral("x**2*exp(-x)", "x", "0", "oo", "2");
    expect_integral("x*exp(-x**2)", "x", "0", "oo", "1/2");
    expect_integral("x*exp(-x**2)", "x", "-oo", "oo", "0");
    expect_integral("1/x**2", "x", "1", "oo", "1");
    expect_integral("1/x**2", "x", "-oo", "-2", "1/2");
    expect_integral("1/x**2", "x", "oo", "1", "-1");
    expect_integral("x**(-3/2)", "x", "4", "oo", "1");
    expect_integral("1/(x**2 + 1)", "x", "-oo", "oo", "pi");
    expect_integral("1/(x**2 + 4)", "x", "0", "oo", "(1/4)*pi");
    expect_integral("1/(x*log(x)**2)", "x", "E", "oo", "1");
    expect_integral("2**(-x)", "x", "0", "oo", "log(2)**(-1)");
    expect_integral("1/x - 1/(x + 1)", "x", "1", "oo", "log(2)");
    expect_integral("a*exp(-x)", "x", "0", "oo", "a");
    expect_integral("x**2/(x + 1)**5", "x", "0", "oo", "1/12");
    expect_integral_error("1/x", "x", "1", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/sqrt(x)", "x", "1", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("x", "x", "-oo", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("exp(x)", "x", "0", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("sin(x)", "x", "0", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("x*sin(x)", "x", "0", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x*log(x))", "x", "2", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x*log(x))", "x", "1", "2", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("exp(1/x)/x**2", "x", "0", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x - 1000000000)**2", "x", "0", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/x**2", "x", "-1", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("sqrt(5 - x)", "x", "0", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("tan(x)", "x", "0", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("exp(-a*x)", "x", "0", "oo", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("exp(-x)", "x", "0", "zoo", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_trace("improper integral", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("exp(-x)", "x", "0", "oo", r, s, e);
    }, "1", {"linear_substitution", "limit_at_upper_bound", "evaluate_lower_bound", "subtract_bounds"});
    expect_trace("integral to a singular bound", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("log(x)", "x", "0", "1", r, s, e);
    }, "-1", {"integration_by_parts", "evaluate_upper_bound", "limit_at_lower_bound", "subtract_bounds"});
    for (const auto &[lower, upper] : {std::pair("6", "2"), std::pair("2", "6")}) {
        expect_divergence("(x+1)/(2*x-6)", lower, upper, {
            R"j([{"before":"2*x - 6 = 0","after":"x = 3","rule":"singular_point","data":{"point":"3","position":"inside"}})j",
            R"j("rule":"polynomial_division")j",
            R"j("before":"Limit((1/2)*x + 2*log(abs(2*x - 6)), x, 3)","after":"-oo","rule":"limit_at_singular_point","data":{"point":"3","direction":)j",
            R"j("value":"-oo"}})j",
            R"j("after":"Diverges","rule":"integral_diverges","data":{"point":"3","position":"inside"}}])j",
        });
    }
    expect_divergence("1/x", "-1", "1", {
        R"j("before":"x = 0","after":"x = 0","rule":"singular_point")j",
        R"j("rule":"limit_at_singular_point")j", R"j("direction":-1,"value":"-oo")j", R"j("position":"inside"}}])j",
    });
    expect_divergence("1/x", "0", "1", {
        R"j("position":"lower_bound")j", R"j("rule":"limit_at_lower_bound")j", R"j("direction":1,"value":"-oo")j",
        R"j("before":"Integral(x**(-1), x, 0, 1)","after":"Diverges","rule":"integral_diverges","data":{"point":"0","position":"lower_bound"}}])j",
    });
    expect_divergence("1/x", "1", "0", {
        R"j("position":"upper_bound")j", R"j("rule":"limit_at_upper_bound")j", R"j("direction":1,"value":"-oo")j",
        R"j("position":"upper_bound"}}])j",
    });
    expect_divergence("1/x", "1", "oo", {
        R"j([{"before":"Integral(x**(-1), x)")j", R"j("before":"Limit(log(abs(x)), x, oo)","after":"oo","rule":"limit_at_upper_bound")j",
        R"j("data":{"point":"oo","direction":0,"value":"oo"})j", R"j("data":{"point":"oo","position":"upper_bound"}}])j",
    });
    expect_divergence("1/x", "oo", "1", {
        R"j("rule":"limit_at_lower_bound")j", R"j("data":{"point":"oo","position":"lower_bound"}}])j",
    });
    expect_divergence("sin(x)", "0", "oo", {
        R"j("after":"DoesNotExist","rule":"limit_at_upper_bound")j", R"j("value":null)j", R"j("rule":"integral_diverges")j",
    });
    expect_divergence("1/(x**2 - 2)", "0", "2", {
        R"j("before":"x**2 - 2 = 0","after":"x = sqrt(2)")j", R"j("rule":"limit_at_singular_point")j", R"j("value":"-oo")j",
    });
    expect_divergence("cot(2*x)**(-2)", "pi/6", "pi/3", {
        R"j("before":"cot(2*x) = 0","after":"x = (1/4)*pi")j", R"j("rule":"limit_at_singular_point")j", R"j("value":"oo")j",
    });
    // No antiderivative: the point, without a limit.
    expect_divergence("exp(x)/x", "-1", "1", {
        R"j([{"before":"x = 0")j", R"j("position":"inside"}},{"before":"Integral(exp(x)/x, x, -1, 1)")j",
    });
    expect_divergence("1/(x**3 - 2)", "1", "2", {
        R"j([{"before":"x**3 - 2 = 0","after":"x = 2**(1/3)")j", R"j("position":"inside"}},{"before":"Integral((x**3 - 2)**(-1), x, 1, 2)")j",
    });
    // A root that only complex radicals write exactly is a decimal.
    expect_divergence("1/(x**3 - 3*x + 1)", "0", "1", {
        R"j("before":"x**3 - 3*x + 1 = 0","after":"x = 0.347296)j", R"j("rule":"integral_diverges")j",
    });
    expect_divergence("1/(x**4 - x**3 + 5*x**2 + 3*x - 3)", "0", "1", {
        R"j("after":"x = 0.5393171166)j", R"j("rule":"integral_diverges")j",
    });
    for (const auto *not_real : {"sqrt(x)", "log(x)"}) {
        expect_trace_error(not_real, [&](char **r, char **s, char **e) {
            return math_sdk_integral_steps(not_real, "x", "-1", "1", r, s, e);
        }, MATHSDK_STATUS_DOMAIN_ERROR);
    }
    expect_trace_error("exp(x**2)", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("exp(x**2)", "x", "0", "1", r, s, e);
    }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("tan(x)", "x", "0", "2", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("tan(2*x + 1)", "x", "0", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("sqrt(x)", "x", "-1", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("x*sqrt(1 - x**2)", "x", "-2", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("x*sqrt(x**2 - 1/1000000)", "x", "-2", "3", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("log(x)", "x", "-1", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(2*x + 1)", "x", "-1", "0", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x - 2)**2", "x", "0", "2", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/x", "x", "0", "0", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x - a)", "x", "0", "1", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("1/(x*log(x))", "x", "1/2", "2", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("cos(x)/sin(x)", "x", "-1", "2", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/x^2", "x", "-1", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x-5)", "x", "0", nullptr, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_integral_error("1/x", "x", "0", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/x", "x", "-1", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("exp(x**2)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("sin(x)/x", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_antiderivative("x**2/(x + 1)", "(1/2)*x**2 - x + log(abs(x + 1))");
    expect_antiderivative("x/(x + 1)", "x - log(abs(x + 1))");
    expect_antiderivative("x**2/(x + 1)**2", "x - 2*log(abs(x + 1)) - 1/(x + 1)");
    expect_antiderivative("x/(x + 1)**2", "log(abs(x + 1)) + 1/(x + 1)");
    expect_antiderivative("x**4/(2*x + 1)**3", "(1/16)*x**2 - (3/16)*x + (3/16)*log(abs(2*x + 1)) + (1/8)/(2*x + 1) - (1/64)/(2*x + 1)**2");
    expect_antiderivative("(x**2 - 1)/(x - 1)", "(1/2)*x**2 + x");
    expect_antiderivative("(x**3 + 1)/(x**2 + 1)", "(1/2)*x**2 - (1/2)*log(x**2 + 1) + atan(x)");
    expect_antiderivative("(2*x + 3)/(x**2 + 4)", "log(x**2 + 4) + (3/2)*atan((1/2)*x)");
    expect_antiderivative("x**2/(x + a)", "(1/2)*x**2 - a*x + a**2*log(abs(x + a))");
    expect_antiderivative("x*log(x + 1)", "(1/2)*x**2*log(x + 1) - (1/4)*x**2 + (1/2)*x - (1/2)*log(abs(x + 1))");
    expect_antiderivative("x*(x + 1)", "(1/3)*x**3 + (1/2)*x**2");
    expect_antiderivative("(x**2 + 1)**2", "(1/5)*x**5 + (2/3)*x**3 + x");
    expect_integral("x**2/(x + 1)", "x", "0", "1", "-1/2 + log(2)");
    expect_integral("(x**2 - 1)/(x - 1)", "x", "0", "2", "4");
    expect_integral_error("x**2/(x + 1)", "x", "-2", "0", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_antiderivative("1/(x*(x + 1))", "log(abs(x)) - log(abs(x + 1))");
    expect_antiderivative("x**2/(x**2 - 1)", "x + (1/2)*log(abs(x - 1)) - (1/2)*log(abs(x + 1))");
    expect_antiderivative("1/(2*x**2 - 2)", "(1/4)*log(abs(x - 1)) - (1/4)*log(abs(x + 1))");
    expect_antiderivative("(3*x + 5)/(x**2*(x**2 + 1))", "3*log(abs(x)) - 5/x - (3/2)*log(x**2 + 1) - 5*atan(x)");
    expect_antiderivative("1/(x**4 + 5*x**2 + 4)", "(1/3)*atan(x) - (1/6)*atan((1/2)*x)");
    expect_antiderivative("1/(x**3 + 1)", "(1/3)*log(abs(x + 1)) - (1/6)*log(x**2 - x + 1) + (1/3)*sqrt(3)*atan((1/3)*sqrt(3)*(2*x - 1))");
    expect_antiderivative("1/(x**2 - 2)", "(1/4)*sqrt(2)*log(abs(x - sqrt(2))) - (1/4)*sqrt(2)*log(abs(x + sqrt(2)))");
    expect_antiderivative("1/(x**2 + 2*x + 1)", "-1/(x + 1)");
    expect_antiderivative("1/(x**2 + 2*x + 5)", "(1/2)*atan((1/2)*(x + 1))");
    expect_antiderivative("1/(-x**2 - 1)", "-atan(x)");
    expect_antiderivative("(x + 3)/(x**2 + 2*x + 5)", "(1/2)*log(x**2 + 2*x + 5) + atan((1/2)*(x + 1))");
    expect_antiderivative("(x + 1)/(x**2 + 1)**2", "(1/2)*(x - 1)/(x**2 + 1) + (1/2)*atan(x)");
    expect_antiderivative("1/(x**2 - 4)**2", "(1/32)*log(abs(x + 2)) - (1/32)*log(abs(x - 2)) - (1/8)*x/(x**2 - 4)");
    expect_antiderivative("(2*x**2 - 6*x - 8)/(2*x - 3)**3", "(1/4)*log(abs(2*x - 3)) + (25/8)/(2*x - 3)**2");
    expect_antiderivative("1/((x + a)*(x + b))", "log(abs(x + a))/(b - a) + log(abs(x + b))/(a - b)");
    expect_integral("1/(x*(x + 1))", "x", "1", "oo", "log(2)");
    expect_integral_error("1/(x**5 - 5*x**3 + 4*x)", "x", "1/2", "3/2", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x**2 - 2)", "x", "0", "2", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x**2 + 3*x + 1)", "x", "-oo", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("x/(27*x**7 - 54*x**6 + 36*x**5 - 8*x**4)", "x", "-1", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(x**4 + 1)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("1/(x**3 - 2)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("1/((x + a)**2*(x + b))", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_antiderivative("log(x)/x**2", "-log(x)/x - 1/x");
    expect_antiderivative("log(x)**2", "x*log(x)**2 - 2*x*log(x) + 2*x");
    expect_antiderivative("log(abs(x))**2", "x*log(abs(x))**2 - 2*x*log(abs(x)) + 2*x");
    expect_antiderivative("log(2*x + 1)**2", "(x + 1/2)*log(2*x + 1)**2 - (2*x + 1)*log(2*x + 1) + 2*x");
    expect_antiderivative("log(x**2 + 1)", "x*log(x**2 + 1) - 2*x + 2*atan(x)");
    expect_antiderivative("log(x)/(x + 1)**2", "-log(x)/(x + 1) + log(abs(x)) - log(abs(x + 1))");
    expect_antiderivative("sqrt(x)*log(x)", "(2/3)*x**(3/2)*log(x) - (4/9)*x**(3/2)");
    expect_antiderivative("atan(x)", "x*atan(x) - (1/2)*log(x**2 + 1)");
    expect_antiderivative("atan(2*x + 1)", "(x + 1/2)*atan(2*x + 1) - (1/4)*log((2*x + 1)**2 + 1)");
    expect_antiderivative("x*atan(x)", "(1/2)*x**2*atan(x) - (1/2)*x + (1/2)*atan(x)");
    expect_antiderivative("atan(x)/x**2", "-atan(x)/x + log(abs(x)) - (1/2)*log(x**2 + 1)");
    expect_antiderivative("asin(x)", "x*asin(x) + sqrt(1 - x**2)");
    expect_integral("1/(2*x**2 + 5)", "x", nullptr, nullptr, "(1/10)*sqrt(10)*atan((1/5)*sqrt(10)*x) + C");
    expect_integral("1/((a - x)*(b - x))", "x", nullptr, nullptr,
                    "-log(abs(a - x))/(-a + b) - log(abs(b - x))/(a - b) + C");
    expect_integral("log(x)**2", "x", "0", "1", "2");
    expect_integral("log(x)/x**2", "x", "1", "oo", "1");
    expect_integral("atan(x)", "x", "0", "1", "(-1/2)*log(2) + (1/4)*pi");
    expect_integral_error("log(x)/(x + 1)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("log(x)*exp(x)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_antiderivative("sin(x)**3", "(1/3)*cos(x)**3 - cos(x)");
    expect_antiderivative("sin(x)**2*cos(x)**2", "(1/8)*x - (1/32)*sin(4*x)");
    expect_antiderivative("tan(x)**2", "tan(x) - x");
    expect_integral("tan(x)**3", "x", nullptr, nullptr, "(1/2)*cos(x)**(-2) + log(abs(cos(x))) + C");
    expect_antiderivative("1/cos(x)", "log(abs(tan(x) + sec(x)))");
    expect_antiderivative("1/sin(x)**2", "-cot(x)");
    expect_antiderivative("1/cos(x)**4", "tan(x) + (1/3)*tan(x)**3");
    expect_antiderivative("sec(3*x)*tan(3*x)", "(1/3)*sec(3*x)");
    expect_antiderivative("sin(2*x)*cos(3*x)", "(1/2)*cos(x) - (1/10)*cos(5*x)");
    expect_antiderivative("exp(x)*sin(x)", "(1/2)*exp(x)*sin(x) - (1/2)*exp(x)*cos(x)");
    expect_antiderivative("x*exp(x)*cos(x)", "(1/2)*x*exp(x)*(sin(x) + cos(x)) - (1/2)*exp(x)*sin(x)");
    expect_antiderivative("sqrt(4 - x**2)", "(1/2)*x*sqrt(4 - x**2) + 2*asin((1/2)*x)");
    expect_antiderivative("sqrt(1 - 100*x**2)", "(1/2)*x*sqrt(1 - 100*x**2) + (1/20)*asin(10*x)");
    expect_antiderivative("1/sqrt(x**2 + 1)", "log(x + sqrt(x**2 + 1))");
    expect_antiderivative("1/sqrt(x**2 - 4)", "log(abs(x + sqrt(x**2 - 4)))");
    expect_antiderivative("1/(x**2 + 1)**(3/2)", "x/sqrt(x**2 + 1)");
    expect_antiderivative("x*asin(x)", "(1/2)*x**2*asin(x) + (1/4)*x*sqrt(1 - x**2) - (1/4)*asin(x)");
    expect_antiderivative("x*log(x + 1)",
                          "(1/2)*x**2*log(x + 1) - (1/2)*log(abs(x + 1)) - (1/4)*x**2 + (1/2)*x");
    expect_antiderivative("atan(sqrt(x))", "(x + 1)*atan(sqrt(x)) - sqrt(x)");
    expect_antiderivative("1/(1 + sqrt(x))", "2*sqrt(x) - 2*log(1 + sqrt(x))");
    expect_antiderivative("exp(sqrt(x))", "2*sqrt(x)*exp(sqrt(x)) - 2*exp(sqrt(x))");
    expect_antiderivative("exp(x)/(exp(2*x) + 1)", "atan(exp(x))");
    expect_integral("exp(2*x + 1)", "x", nullptr, nullptr, "(1/2)*exp(2*x + 1) + C");
    expect_integral("sin(log(x))", "x", nullptr, nullptr, "(1/2)*x*sin(log(x)) + (-1/2)*x*cos(log(x)) + C");
    expect_integral("1/(exp(x) + 1)", "x", nullptr, nullptr, "x - log(1 + exp(x)) + C");
    expect_antiderivative("1/(exp(x) + 1)", "x - log(1 + exp(x))");
    expect_antiderivative("sin(log(x))", "(1/2)*x*sin(log(x)) - (1/2)*x*cos(log(x))");
    expect_antiderivative("x**3*exp(x**2)", "(1/2)*x**2*exp(x**2) - (1/2)*exp(x**2)");
    expect_antiderivative("x/(x**4 + 1)", "(1/2)*atan(x**2)");
    expect_antiderivative("cos(x)/(1 + sin(x)**2)", "atan(sin(x))");
    expect_antiderivative("1/(1 + cos(x))", "tan((1/2)*x)");
    expect_antiderivative("sinh(2*x)", "(1/2)*cosh(2*x)");
    expect_antiderivative("tanh(x)", "log(cosh(x))");
    expect_antiderivative("1/cosh(x)**2", "tanh(x)");
    expect_antiderivative("sinh(x)**2", "(1/4)*sinh(2*x) - (1/2)*x");
    expect_antiderivative("1/(x**2 + a**2)", "atan(x/a)/a");
    expect_antiderivative("1/(x**2 - a**2)", "(1/2)*log(abs(a - x))/a - (1/2)*log(abs(a + x))/a");
    expect_antiderivative("exp(a*x)*sin(b*x)", "exp(a*x)*(a*sin(b*x) - b*cos(b*x))/(a**2 + b**2)");
    expect_integral("sqrt(4 - x**2)", "x", "-2", "2", "2*pi");
    expect_integral("1/sqrt(1 - x**2)", "x", "-1", "1", "pi");
    expect_integral("sin(x)**3", "x", "0", "pi", "4/3");
    expect_integral("exp(-x)*sin(x)", "x", "0", "oo", "1/2");
    expect_integral("1/cosh(x)**2", "x", "-oo", "oo", "2");
    expect_integral("1/(5 + 4*cos(x))", "x", "0", "pi", "(1/3)*pi");
    expect_integral_error("1/cos(x)**2", "x", "0", "pi", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("1/(5 + 4*cos(x))", "x", "0", "2*pi", MATHSDK_STATUS_NOT_IMPLEMENTED);
    for (const auto *f : {"1/(x**4 + 1)", "1/(x**3 - 2)", "exp(x**2)", "sin(x)/x", "1/log(x)", "x*tan(x)", "sqrt(tan(x))",
                          "sin(x**2)", "exp(x)/x", "log(sin(x))", "sqrt(1 + x**3)", "x**x"}) {
        expect_integral_error(f, "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_trace("integral that comes back", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("exp(2*x)*sin(3*x)", "x", nullptr, nullptr, r, s, e);
    }, "(2/13)*exp(2*x)*sin(3*x) + (-3/13)*exp(2*x)*cos(3*x) + C", {"cyclic_by_parts", "solve_for_integral", "add_constant"});
    expect_trace("integral of an odd power of a sine", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("sin(x)**3", "x", nullptr, nullptr, r, s, e);
    }, "(1/3)*cos(x)**3 - cos(x) + C", {"change_variable", "power_rule", "sum_rule", "u_substitution", "add_constant"});
    expect_trace("integral of a square of a tangent", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("tan(x)**2", "x", nullptr, nullptr, r, s, e);
    }, "-x + tan(x) + C", {"pythagorean_identity", "constant_rule", "trig_rule", "sum_rule", "add_constant"});
    expect_trace("integral of a product of two angles", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("sin(2*x)*cos(3*x)", "x", nullptr, nullptr, r, s, e);
    }, "(1/2)*cos(x) + (-1/10)*cos(5*x) + C", {"product_to_sum", "trig_rule", "linear_substitution", "sum_rule"});
    expect_trace("integral of a root of a quadratic", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("sqrt(x**2 + 1)", "x", nullptr, nullptr, r, s, e);
    }, "(1/2)*x*sqrt(x**2 + 1) + (1/2)*log(x + sqrt(x**2 + 1)) + C", {
        "inverse_hyperbolic_rule", "reduction_formula", "add_constant"
    });
    expect_trace("integral of a hyperbolic product", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("exp(x)*sinh(x)", "x", nullptr, nullptr, r, s, e);
    }, "(-1/2)*x + (1/4)*exp(2*x) + C", {"exponential_form", "sum_rule", "add_constant"});
    expect_trace("integral of one step in a new variable", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("log(6*x + 1)", "x", nullptr, nullptr, r, s, e);
    }, "(1/6)*((6*x + 1)*log(6*x + 1) - (6*x + 1)) + C", {"linear_substitution", "add_constant"});
    expect_trace("integral of several steps in a new variable", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("atan(6*x + 1)", "x", nullptr, nullptr, r, s, e);
    }, "(1/6)*(6*x + 1)*atan(6*x + 1) + (-1/12)*log(1 + (6*x + 1)**2) + C", {
        "change_variable", "constant_rule", "u_substitution", "integration_by_parts", "linear_substitution", "add_constant"
    });
    expect_trace("integral of an expression that already has a u", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("u*cos(x)*atan(sin(x))", "x", nullptr, nullptr, r, s, e);
    }, "u*(sin(x)*atan(sin(x)) + (-1/2)*log(1 + sin(x)**2)) + C", {"change_variable", "integration_by_parts", "u_substitution"});
    expect_trace("integral by partial fractions", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("1/(x**2 - 1)", "x", nullptr, nullptr, r, s, e);
    }, "(1/2)*log(abs(x - 1)) + (-1/2)*log(abs(x + 1)) + C", {
        "factor_denominator", "partial_fractions_form", "clear_denominators", "find_coefficients", "partial_fractions",
        "linear_substitution", "constant_multiple", "sum_rule", "add_constant"
    });
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_integral_steps("1/(x**2*(x**2 + 1))", "x", nullptr, nullptr, &value, &steps, &error);
        const std::string expected =
            "{\"before\":\"1/(x**2*(x**2 + 1))\",\"after\":\"A/x + B/x**2 + (D*x + F)/(x**2 + 1)\","
            "\"rule\":\"partial_fractions_form\"},"
            "{\"before\":\"1/(x**2*(x**2 + 1)) = A/x + B/x**2 + (D*x + F)/(x**2 + 1)\","
            "\"after\":\"1 = A*x*(x**2 + 1) + B*(x**2 + 1) + (D*x + F)*x**2\",\"rule\":\"clear_denominators\"},"
            "{\"before\":\"1 = A*x*(x**2 + 1) + B*(x**2 + 1) + (D*x + F)*x**2\","
            "\"after\":\"A = 0, B = 1, D = 0, F = -1\",\"rule\":\"find_coefficients\"},"
            "{\"before\":\"1/(x**2*(x**2 + 1))\",\"after\":\"1/x**2 - 1/(x**2 + 1)\",\"rule\":\"partial_fractions\"}";
        check(steps != nullptr && std::string(steps).find(expected) != std::string::npos,
              std::string("partial fraction steps: ") + (steps ? steps : "(null)"));
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_integral_error("x**100/(x + 1)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("x*(x**2 + 1)**100000*(x + 1)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_trace("integral by polynomial division", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("x**2/(x + 1)", "x", nullptr, nullptr, r, s, e);
    }, "-x + (1/2)*x**2 + log(abs(x + 1)) + C", {"polynomial_division", "sum_rule", "add_constant"});
    expect_trace("integral of a split fraction", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("(x + 1)/(x**2 + 1)", "x", nullptr, nullptr, r, s, e);
    }, "(1/2)*log(x**2 + 1) + atan(x) + C", {"split_fraction", "u_substitution", "inverse_trig_rule", "sum_rule"});
    expect_trace("integral of a product of polynomials", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("x*(x + 1)", "x", nullptr, nullptr, r, s, e);
    }, "(1/3)*x**3 + (1/2)*x**2 + C", {"expand", "power_rule", "sum_rule"});

    expect_division("x**2", "x + 1", "x - 1", "1");
    expect_division("x**3 - 2*x**2 + 4", "x - 3", "x**2 + x + 3", "13");
    expect_division("2*x**4 - 3*x**2 + x - 5", "x**2 + 1", "2*x**2 - 5", "x");
    expect_division("x**3 - 1", "x - 1", "x**2 + x + 1", "0");
    expect_division("x**2 + 1", "2*x + 1", "(1/2)*x - 1/4", "5/4");
    expect_division("(1/2)*x**2 + 1", "x + 1", "(1/2)*x - 1/2", "3/2");
    expect_division("x + 1", "x**2", "0", "x + 1");
    expect_division("6*x**2 + 4", "2", "3*x**2 + 2", "0");
    expect_division("0", "x", "0", "0");
    expect_division("x**2 - a**2", "x - a", "a + x", "0");
    expect_division("x**2 + 1", "a*x", "x/a", "1");
    expect_division("(x + 1)**2 - x**2", "x", "2", "1");
    for (const auto &[dividend, divisor, variable, expected] :
         std::initializer_list<std::tuple<const char *, const char *, const char *, MathSdkStatus>>{
             {"x**2", "0", "x", MATHSDK_STATUS_DIVISION_BY_ZERO},
             {"x**2", "x - x", "x", MATHSDK_STATUS_DIVISION_BY_ZERO},
             {"sin(x)", "x", "x", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x**2", "1/x", "x", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"0.5*x**2", "x + 1", "x", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x**2", "(a + 1)*x", "x", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x**65", "x + 1", "x", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"(x**2 + 1)**1000000", "x + 1", "x", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x**2", "x + 1", "2", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"", "x + 1", "x", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x**2", "", "x", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x**2 +", "x", "x", MATHSDK_STATUS_PARSE_ERROR},
         }) {
        const std::string top = dividend, bottom = divisor, name = variable;
        expect_trace_error("division of \"" + top + "\" by \"" + bottom + "\"", [=](char **r, char **s, char **e) {
            return math_sdk_divide_polynomials_steps(top.c_str(), bottom.c_str(), name.c_str(), r, s, e);
        }, expected);
    }
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_divide_polynomials_steps("x**3 - 2*x**2 + 4", "x**2 + 1", "x", &value, &steps, &error);
        const std::string expected =
            "[{\"before\":\"(x**3)/(x**2)\",\"after\":\"x\",\"rule\":\"divide_leading_terms\"},"
            "{\"before\":\"x*(x**2 + 1)\",\"after\":\"x**3 + x\",\"rule\":\"multiply_by_divisor\"},"
            "{\"before\":\"x**3 - 2*x**2 + 4 - (x**3 + x)\",\"after\":\"-2*x**2 - x + 4\",\"rule\":\"subtract_product\"},"
            "{\"before\":\"(-2*x**2)/(x**2)\",\"after\":\"-2\",\"rule\":\"divide_leading_terms\"},"
            "{\"before\":\"(-2)*(x**2 + 1)\",\"after\":\"-2*x**2 - 2\",\"rule\":\"multiply_by_divisor\"},"
            "{\"before\":\"-2*x**2 - x + 4 - (-2*x**2 - 2)\",\"after\":\"-x + 6\",\"rule\":\"subtract_product\"},"
            "{\"before\":\"(x**3 - 2*x**2 + 4)/(x**2 + 1)\",\"after\":\"x - 2 + (-x + 6)/(x**2 + 1)\","
            "\"rule\":\"polynomial_division\",\"data\":{\"dividend\":[\"1\",\"-2\",\"0\",\"4\"],"
            "\"divisor\":[\"1\",\"0\",\"1\"],\"quotient\":[\"1\",\"-2\"],\"rounds\":["
            "{\"product\":[\"1\",\"0\",\"1\",null],\"rest\":[null,\"-2\",\"-1\",\"4\"]},"
            "{\"product\":[null,\"-2\",\"0\",\"-2\"],\"rest\":[null,null,\"-1\",\"6\"]}]}}]";
        check(steps != nullptr && expected == steps, std::string("long division steps: ") + (steps ? steps : "(null)"));
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_integral("x**8*exp(x)", "x", "0", "1", "-40320 + 14833*E");
    expect_antiderivative("x*log(abs(x))", "(1/2)*x**2*log(abs(x)) - (1/4)*x**2");
    expect_integral_error("", "x", nullptr, nullptr, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_integral_error("x^2", "2", nullptr, nullptr, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_integral_error("exp(x)", "x", "0", "a", MATHSDK_STATUS_NOT_IMPLEMENTED);

    expect_series_contains("sin(x)", "x", "0", 4, {"x", "x**3"});
    expect_series_contains("1/(1-x)", "x", "0", 3, {"1", "x", "x**2"});
    expect_series_contains("x^2 + 1", "x", "0", 3, {"x**2", "1"});
    expect_series_contains("1/x + x", "x", "0", 3, {"x**(-1) + x + O(x**3)"});
    expect_series_contains("cos(x)/x", "x", "0", 4, {"x**(-1) + (-1/2)*x + (1/24)*x**3 + O(x**4)"});
    expect_series_contains("1/(x - 2)", "x", "2", 2, {"(x - 2)**(-1) + O((x - 2)**2)"});
    expect_series_error("x", "2", "0", 3, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_series_error("x", "x", "0", 0, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_series_error("x", "x", "0", 21, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_series_error("", "x", "0", 3, MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_matrix("determinant", "2;2;1,2,3,4", nullptr, "-2");
    expect_matrix("transpose", "2;2;1,2,3,4", nullptr, "2;2;1,3,2,4");
    expect_matrix("add", "2;2;1,2,3,4", "2;2;5,6,7,8", "2;2;6,8,10,12");
    expect_matrix("multiply", "2;2;1,0,0,1", "2;2;5,6,7,8", "2;2;5,6,7,8");
    expect_matrix("determinant", "2;2;1+sqrt(2),1,3+2*sqrt(2),1+sqrt(2)", nullptr, "0");
    expect_matrix_error("inverse", "2;2;1+sqrt(2),1,3+2*sqrt(2),1+sqrt(2)", nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    {
        char *inverse = nullptr;
        char *error = nullptr;
        math_sdk_matrix_op("inverse", "2;2;1,2,3,4", nullptr, &inverse, &error);
        check(inverse != nullptr, "inverse matrix result allocation");
        if (inverse != nullptr) {
            char *identity_check = nullptr;
            math_sdk_matrix_op("multiply", "2;2;1,2,3,4", inverse, &identity_check, &error);
            check(
                identity_check != nullptr
                    && std::strcmp(identity_check, "2;2;1,0,0,1") == 0,
                std::string("inverse * original == identity: ")
                    + (identity_check ? identity_check : "(null)")
            );
            math_sdk_free_string(identity_check);
        }
        math_sdk_free_string(inverse);
        math_sdk_free_string(error);
    }
    expect_matrix_error("inverse", "2;2;1,2,2,4", nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_matrix_error("determinant", "2;3;1,2,3,4,5,6", nullptr, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_matrix_error("add", "2;2;1,2,3,4", "3;3;1,2,3,4,5,6,7,8,9", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_matrix_error("multiply", "2;2;1,2,3,4", "3;2;1,2,3,4,5,6", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_matrix_error("bogus", "2;2;1,2,3,4", nullptr, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_matrix_error("determinant", "", nullptr, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_matrix_error(
        "determinant", "99999999999999999999;2;1,2,3,4", nullptr,
        MATHSDK_STATUS_INVALID_ARGUMENT
    );
    expect_matrix_error("determinant", "abc;2;1,2,3,4", nullptr, MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_ode("x", "y", "x", "y", "log(abs(y)) = (1/2)*x**2 + C");
    expect_ode("x", "1", "x", "y", "y = (1/2)*x**2 + C");
    expect_ode_error("exp(x**2)", "1", "x", "y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_ode_error("x", "0", "x", "y", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_ode_error("x", "y", "x", "x", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_ode_error("x", "y", "2", "y", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_ode_error("", "y", "x", "y", MATHSDK_STATUS_INVALID_ARGUMENT);

    expect_solve_contains("(x^2 - 1)/(x - 1) = 0", "x", {"-1"});
    expect_solve_contains("x^3 - 6*x^2 + 11*x - 6 = 0", "x", {"\"1\"", "\"2\"", "\"3\""});
    {
        char *roots = nullptr;
        char *error = nullptr;
        math_sdk_solve("(x^2 - 1)/(x - 1) = 0", "x", &roots, &error);
        check(
            roots != nullptr && std::strcmp(roots, "[\"-1\"]") == 0,
            "a root that zeroes the denominator is discarded"
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(error);

        char *series = nullptr;
        math_sdk_series("exp(x)", "x", "0", 3, &series, &error);
        check(
            series != nullptr && std::strcmp(series, "1 + x + (1/2)*x**2 + O(x**3)") == 0,
            "series stops below its O-term"
        );
        math_sdk_free_string(series);
        math_sdk_free_string(error);
    }

    expect_trace("evaluate", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("2 + 3 * 4", r, s, e);
    }, "14", {"multiply", "add"});
    expect_trace("substitute", [](char **r, char **s, char **e) {
        return math_sdk_substitute_steps("x^2 + 2*x + 1", "x", "3", r, s, e);
    }, "16", {"substitute", "power", "multiply", "add", "add"});
    expect_trace("derivative sum", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("3*x**2 + sin(2*x)", "x", 1, r, s, e);
    }, "6*x + 2*cos(2*x)", {"power_rule", "constant_multiple", "chain_rule", "sum_rule"});
    expect_trace("derivative product", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("x*exp(x)", "x", 1, r, s, e);
    }, "x*exp(x) + exp(x)", {"exponential_rule", "product_rule"});
    expect_trace("derivative quotient", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("x/(x + 1)", "x", 1, r, s, e);
    }, "-x/(x + 1)**2 + (x + 1)**(-1)", {"quotient_rule"});
    expect_trace("derivative second order", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("x**3", "x", 2, r, s, e);
    }, "6*x", {"power_rule", "constant_multiple"});
    expect_trace("derivative constant", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("5", "x", 1, r, s, e);
    }, "0", {"constant_rule"});
    expect_trace("solve linear", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("4*x = 5", "x", r, s, e);
    }, "[\"5/4\"]", {"divide_both_sides", "simplify"});
    expect_trace("solve both sides", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("2*x + 4 = 12", "x", r, s, e);
    }, "[\"4\"]", {"subtract_both_sides", "simplify", "divide_both_sides", "simplify"});
    expect_trace("solve fractional coefficient", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x/2 + 1 = 4", "x", r, s, e);
    }, "[\"6\"]", {"subtract_both_sides", "multiply_both_sides"});
    expect_trace("solve x on the right", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("4 = 2*x + 1", "x", r, s, e);
    }, "[\"3/2\"]", {"swap_sides", "subtract_both_sides", "divide_both_sides"});
    for (const auto &[equation, last] : std::vector<std::pair<const char *, const char *>>{
             {"0.5*x + 2 = 7", "\"after\":\"x = 10.0\""},
             {"1.5*x = 0.5*x + 2", "\"after\":\"x = 2\",\"rule\":\"simplify\""},
             {"0.5*x**2 = 8", "\"before\":\"x**2 = 16.0\""},
         }) {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps(equation, "x", &roots, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find(last) != std::string::npos && trace.find("1.0*x") == std::string::npos
                && trace.find("\"operand\":\"1.0\"") == std::string::npos,
            std::string("a decimal coefficient leaves x alone in ") + equation + ": " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("solve exponential equation", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("4^x - 3*2^x + 2 = 0", "x", r, s, e);
    }, "[\"0\",\"1\"]", {"substitution", "equate_exponents", "equate_exponents"});
    expect_trace("solve exponential equation with a discarded root", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("4^x - 2^(x+1) = 0", "x", r, s, e);
    }, "[\"1\"]", {"substitution", "discard_roots", "equate_exponents"});
    expect_trace("solve logarithmic equation", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("log(x) + log(x + 3) = log(10)", "x", r, s, e);
    }, "[\"2\"]", {"domain_restriction", "remove_logarithms", "discard_roots"});
    expect_trace("solve pure quadratic", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("2*x^2 - 8 = 0", "x", r, s, e);
    }, "[\"2\",\"-2\"]", {"add_both_sides", "divide_both_sides", "square_root_both_sides"});
    {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("2*x + 4 = 12", "x", &roots, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"operand\":\"4\"") != std::string::npos
                && trace.find("\"operand\":\"2\"") != std::string::npos
                && trace.find("-9 + ") == std::string::npos,
            "both-sides steps report their operand: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("solve quadratic", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^2 - 5*x + 6 = 0", "x", r, s, e);
    }, "[\"2\",\"3\"]", {"identify_coefficients", "discriminant", "quadratic_formula"});
    {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("x^2 - 5*x + 6 = 0", "x", &roots, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"before\":\"x**2 - 5*x + 6 = 0\"") != std::string::npos
                && trace.find("\"after\":\"a = 1, b = -5, c = 6\"") != std::string::npos,
            "quadratic names its coefficients: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("solve with x in a denominator", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("1/x + 2 = 5", "x", r, s, e);
    }, "[\"1/3\"]", {
        "move_terms",
        "common_denominator",
        "clear_denominators",
        "subtract_both_sides",
        "divide_both_sides",
    });
    expect_trace("solve rational", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("(x^2 - 1)/(x - 1) = 0", "x", r, s, e);
    }, "[\"-1\"]", {"clear_denominators", "quadratic_formula", "discard_roots"});
    expect_trace("solve cubic", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^3 - 6*x^2 + 11*x - 6 = 0", "x", r, s, e);
    }, "[\"1\",\"2\",\"3\"]", {"rational_root_test", "polynomial_division", "quadratic_formula"});
    expect_trace("linear system", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_steps("x + y = 3; x - y = 1", "x,y", r, s, e);
    }, "{\"x\":\"2\",\"y\":\"1\"}", {"matrix_form", "determinant_2x2", "cramer_rule", "cramer_rule"});
    expect_trace("underdetermined linear system", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_steps("x + y = 1; 2*x + 2*y = 2", "x,y", r, s, e);
    }, "{\"x\":\"-y + 1\",\"y\":\"y\"}", {"augmented_matrix", "gauss_jordan", "read_solution"});
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_linear_system_steps("x + y = 1; 2*x + 2*y = 2", "x,y", &value, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"after\":\"Matrix([[1, 1, 1], [0, 0, 0]])\"") != std::string::npos
                && trace.find("\"after\":\"x = -y + 1\"") != std::string::npos
                && trace.find("\"data\":{\"free_variables\":[\"y\"]}") != std::string::npos,
            "underdetermined system shows the reduced matrix and its free variable: " + trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("system by elimination", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_method_steps("3*x + 2*y = 12; 5*x - 3*y = 1", "x,y", "elimination", r, s, e);
    }, "{\"x\":\"2\",\"y\":\"3\"}", {
        "multiply_equation",
        "multiply_equation",
        "add_equations",
        "divide_both_sides",
        "simplify",
        "substitute_value",
        "simplify",
        "subtract_both_sides",
        "simplify",
        "divide_both_sides",
        "simplify",
        "verify_solution",
        "verify_solution",
    });
    expect_trace("system by substitution", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_method_steps("y = 2*x + 1; 3*x + y = 11", "x,y", "substitution", r, s, e);
    }, "{\"x\":\"2\",\"y\":\"5\"}", {
        "substitute_expression",
        "expand",
        "subtract_both_sides",
        "simplify",
        "divide_both_sides",
        "simplify",
        "substitute_value",
        "simplify",
        "verify_solution",
        "verify_solution",
    });
    expect_trace_error("inconsistent system by elimination", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_method_steps("x + y = 1; x + y = 2", "x,y", "elimination", r, s, e);
    }, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_trace_error("dependent system by elimination", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_method_steps("x + y = 1; 2*x + 2*y = 2", "x,y", "elimination", r, s, e);
    }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_trace_error("three equations by substitution", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_method_steps("x + y = 3; x - y = 1; 2*x + y = 5", "x,y", "substitution", r, s, e);
    }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_trace_error("unknown system method", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_method_steps("x + y = 3; x - y = 1", "x,y", "cramer", r, s, e);
    }, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_trace_error("inconsistent linear system", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_steps("x + y = 1; x + y = 2", "x,y", r, s, e);
    }, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_trace("prime factors", [](char **r, char **s, char **e) {
        return math_sdk_prime_factors_steps("360", r, s, e);
    }, "[{\"prime\":\"2\",\"exponent\":3},{\"prime\":\"3\",\"exponent\":2},{\"prime\":\"5\",\"exponent\":1}]", {
        "divide_by_prime",
        "divide_by_prime",
        "divide_by_prime",
        "divide_by_prime",
        "divide_by_prime",
        "divide_by_prime",
        "prime_factorization",
    });
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_prime_factors_steps("360", &value, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("{\"before\":\"360\",\"after\":\"180\",\"rule\":\"divide_by_prime\",\"operand\":\"2\"}") != std::string::npos
                && trace.find("{\"before\":\"360\",\"after\":\"2**3*3**2*5\",\"rule\":\"prime_factorization\"}") != std::string::npos,
            "prime factors divide by each prime and end with the product: " + trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    {
        const auto plain = [](const char *number, const char *expected) {
            char *value = nullptr;
            char *error = nullptr;
            const auto status = math_sdk_prime_factors(number, &value, &error);
            check(
                status == MATHSDK_STATUS_OK && value != nullptr && std::strcmp(value, expected) == 0,
                std::string("prime factors of ") + number + ": " + (value ? value : (error ? error : "(null)"))
            );
            math_sdk_free_string(value);
            math_sdk_free_string(error);
        };
        plain("1", "[]");
        plain("97", "[{\"prime\":\"97\",\"exponent\":1}]");
        plain("2**10", "[{\"prime\":\"2\",\"exponent\":10}]");
        plain(
            "600851475143",
            "[{\"prime\":\"71\",\"exponent\":1},{\"prime\":\"839\",\"exponent\":1},"
            "{\"prime\":\"1471\",\"exponent\":1},{\"prime\":\"6857\",\"exponent\":1}]"
        );
        plain("999999999989", "[{\"prime\":\"999999999989\",\"exponent\":1}]");
    }
    for (const auto &[number, expected] : std::initializer_list<std::pair<const char *, MathSdkStatus>>{
             {"0", MATHSDK_STATUS_DOMAIN_ERROR},
             {"-12", MATHSDK_STATUS_DOMAIN_ERROR},
             {"1000000000001", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"3/2", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"", MATHSDK_STATUS_INVALID_ARGUMENT},
         }) {
        const std::string input = number;
        expect_trace_error("prime factors of \"" + input + "\"", [input](char **r, char **s, char **e) {
            return math_sdk_prime_factors_steps(input.c_str(), r, s, e);
        }, expected);
    }
    {
        const auto numeric = [](const char *equation, const char *lower, const char *upper, const char *expected) {
            char *value = nullptr;
            char *error = nullptr;
            const auto status = math_sdk_solve_numeric(equation, "x", lower, upper, &value, &error);
            check(
                status == MATHSDK_STATUS_OK && value != nullptr && std::strcmp(value, expected) == 0,
                std::string("solve numeric ") + equation + ": " + (value ? value : (error ? error : "(null)"))
            );
            math_sdk_free_string(value);
            math_sdk_free_string(error);
        };
        numeric("cos(x) = x", "0", "1", "[\"0.739085133215161\"]");
        numeric("x^5 - x - 1 = 0", "-10", "10", "[\"1.16730397826142\"]");
        numeric("exp(x) = 3*x", "0", "2", "[\"0.619061286735945\",\"1.51213455165784\"]");
        numeric("x^3 - 3*x + 1 = 0", "-3", "3", "[\"-1.87938524157182\",\"0.347296355333861\",\"1.53208888623796\"]");
        numeric("sin(x) = 0", "-1", "7", "[\"0.0\",\"3.14159265358979\",\"6.28318530717959\"]");
        numeric("sin(x) = 0", "-1", "2", "[\"0.0\"]");
        numeric("x^2 = 2", "-pi", "pi", "[\"-1.4142135623731\",\"1.4142135623731\"]");
        numeric("sqrt(x) = 2", "-10", "10", "[\"4.0\"]");
        numeric("x^2 = -1", "-5", "5", "[]");
        numeric("tan(x) = 0", "1", "2", "[]");
        numeric("1/(x - 1) = 0", "0", "2", "[]");
        numeric("(x^2 - 1)/(x - 1) = 2", "0", "3", "[]");
        numeric("x^2/x = 0", "-1", "1", "[]");
        numeric("floor(x) = 1/2", "0", "2", "[]");
        numeric("x - sin(x) = 0", "-1", "2", "[\"0.0\"]");
        numeric("x^5 - 5*x^4 + 10*x^3 - 10*x^2 + 5*x - 1 = 0", "0", "3", "[\"1.0\"]");
        numeric("0.5*x = 1.25", "0", "5", "[\"2.5\"]");
        numeric("gamma(x) = 2", "1", "4", "[\"3.0\"]");
        numeric("(x - 1)^2 = 0", "-pi", "4", "[\"1.0\"]");
        numeric("(x - 1)^2 = 0", "-10", "10", "[\"1.0\"]");
        numeric("x^2 - 2*x + 1 = 0", "-pi", "4", "[\"1.0\"]");
        numeric("(x - 1)^6 = 0", "-pi", "4", "[\"1.0\"]");
        numeric("x^2 = 0", "-1", "2.01", "[\"0.0\"]");
        numeric("x^2 - 0.2*x + 0.01 = 0", "-1", "2.01", "[\"0.1\"]");
        numeric("abs(x - 1) = 0", "-pi", "4", "[\"1.0\"]");
        numeric("sin(x) = 1", "0", "10", "[\"1.5707963267949\",\"7.85398163397448\"]");
        numeric("cos(x) = 1 - x^2/2 + x^4", "-1", "2.01", "[\"0.0\"]");
        numeric("x^2*(x - 2) = 0", "-pi", "4", "[\"0.0\",\"2.0\"]");
        numeric("(x - 1)*(x - 1.0001) = 0", "-pi", "4", "[\"1.0\",\"1.0001\"]");
        numeric("(x - 1)^2 + 1/10^12 = 0", "-pi", "4", "[]");
        numeric("x^2 = -1/10^12", "-1", "2.01", "[]");
        numeric("(x - 1)^3/(x - 1) = 0", "-pi", "4", "[]");
    }
    for (const auto &[equation, lower, upper, expected] : std::initializer_list<std::tuple<const char *, const char *, const char *, MathSdkStatus>>{
             {"x = abs(x)", "-1", "1", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"sin(x)^2 + cos(x)^2 = 1", "0", "1", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x = x", "0", "1", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x = 1", "1", "1", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x = 1", "2", "1", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x = 1", "a", "1", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x = 1", "-oo", "1", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x = 1", "I", "1", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x = y", "0", "1", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"", "0", "1", MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x +", "0", "1", MATHSDK_STATUS_PARSE_ERROR},
         }) {
        char *value = nullptr;
        char *error = nullptr;
        const auto status = math_sdk_solve_numeric(equation, "x", lower, upper, &value, &error);
        check(
            status == expected && value == nullptr && error != nullptr,
            std::string("solve numeric error ") + equation + " [" + lower + ", " + upper + "]: "
                + (value ? value : (error ? error : "(null)"))
        );
        math_sdk_free_string(value);
        math_sdk_free_string(error);
    }
    {
        using Stretches = std::vector<std::vector<std::pair<double, double>>>;
        const auto sample = [](const char *expression, const char *lower, const char *upper) {
            char *value = nullptr;
            char *error = nullptr;
            const auto status = math_sdk_sample(expression, "x", lower, upper, 200, &value, &error);
            check(
                status == MATHSDK_STATUS_OK && value != nullptr,
                std::string("sample ") + expression + ": " + (error ? error : "(null)")
            );
            Stretches stretches;
            const char *cursor = value == nullptr ? "" : value;
            for (int depth = 0; *cursor != '\0';) {
                if (*cursor == '[') {
                    if (++depth == 2) {
                        stretches.emplace_back();
                    } else if (depth == 3) {
                        char *end = nullptr;
                        const double x = std::strtod(cursor + 1, &end);
                        const double y = std::strtod(end + 1, &end);
                        stretches.back().push_back({x, y});
                        cursor = end;
                        continue;
                    }
                } else if (*cursor == ']') {
                    --depth;
                }
                ++cursor;
            }
            math_sdk_free_string(value);
            math_sdk_free_string(error);
            return stretches;
        };
        for (const auto &[expression, lower, upper, count] :
             std::initializer_list<std::tuple<const char *, const char *, const char *, std::size_t>>{
                 {"1/x", "-1", "1", 2},
                 {"1/x", "-1", "2", 2},
                 {"1/x**2", "-1", "1", 2},
                 {"1/(x - 0.337)**2", "-1", "1", 2},
                 {"log(abs(x))", "-1", "1.3", 2},
                 {"tan(x)", "-2*pi", "2*pi", 5},
                 {"1/(x**2 - 4)", "-5", "5", 3},
                 {"(x**2 + 1)/(x - 3)*sin(2*x)", "-6", "6", 2},
                 {"exp(1/x)", "-1", "1", 2},
                 {"floor(x)", "-2.5", "2.5", 6},
                 {"sqrt(x**2 - 1)", "-3", "3", 2},
                 {"sqrt(x)", "-4", "4", 1},
                 {"(x**2 - 1)/(x - 1)", "0", "2.01", 1},
                 {"(x**2 - 1)/(x - 1)", "0", "1.99", 1},
                 {"(1 - cos(x))/x**2", "-1", "1", 1},
                 {"sin(x)/x", "-10", "10", 1},
                 {"x**(1/3)", "-3", "3", 1},
                 {"x**(2/3)", "-3", "3.1", 1},
                 {"atan(1000*x)", "-1", "1.3", 1},
                 {"sin(x)**2 + cos(x)**2", "-3", "3", 1},
                 {"5", "-3", "3", 1},
                 {"sqrt(-1 - x**2)", "-3", "3", 0},
             }) {
            const auto stretches = sample(expression, lower, upper);
            bool ordered = true;
            double last = -1e300;
            for (const auto &stretch : stretches) {
                for (const auto &[x, y] : stretch) {
                    ordered = ordered && x > last && std::isfinite(y);
                    last = x;
                }
            }
            check(
                stretches.size() == count && ordered,
                std::string("sample ") + expression + " has " + std::to_string(stretches.size()) + " stretches"
            );
        }
        const auto root = sample("sqrt(x)", "-3.7", "4");
        check(
            !root.empty() && root[0].front() == std::pair{0.0, 0.0} && root[0].back() == std::pair{4.0, 2.0},
            "sample sqrt(x) starts at the origin"
        );
        const auto tangent = sample("tan(x)", "-1", "2");
        check(
            tangent.size() == 2 && tangent[0].back().second > 1000 && tangent[1].front().second < -1000,
            "sample tan(x) follows both branches to the asymptote"
        );
        check(sample("sin(20*x)", "-3", "3")[0].size() > 200, "sample adds points where the curve bends");
    }
    for (const auto &[expression, lower, upper, points, expected] :
         std::initializer_list<std::tuple<const char *, const char *, const char *, int, MathSdkStatus>>{
             {"x", "0", "1", 1, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x", "0", "1", 2001, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x", "1", "1", 10, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x", "0", "oo", 10, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x + y", "0", "1", 10, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x < 1", "0", "1", 10, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"", "0", "1", 10, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"x +", "0", "1", 10, MATHSDK_STATUS_PARSE_ERROR},
             {"zeta(x)", "2", "4", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
         }) {
        char *value = nullptr;
        char *error = nullptr;
        const auto status = math_sdk_sample(expression, "x", lower, upper, points, &value, &error);
        check(
            status == expected && value == nullptr && error != nullptr,
            std::string("sample error ") + expression + ": " + (value ? value : (error ? error : "(null)"))
        );
        math_sdk_free_string(value);
        math_sdk_free_string(error);
    }
    for (const auto &[expression, at] : std::initializer_list<std::pair<const char *, const char *>>{
             {"1/(x - 3)", "3.0"}, {"log(x)", "0.0"}, {"exp(x)", "1000.0"}}) {
        char *value = nullptr;
        char *error = nullptr;
        const auto status = math_sdk_substitute(expression, "x", at, &value, &error);
        check(
            status == MATHSDK_STATUS_NOT_IMPLEMENTED && value == nullptr,
            std::string("substitute without a finite value: ") + (value ? value : "(null)")
        );
        math_sdk_free_string(value);
        math_sdk_free_string(error);
    }
    for (const auto &[expression, digits, expected] : std::initializer_list<std::tuple<const char *, int, const char *>>{
             {"pi", 32, "3.1415926535897932384626433832795"},
             {"sqrt(2)", 50, "1.4142135623730950488016887242096980785696718753769"},
             {"1/8", 50, "0.125"},
             {"2^200", 10, "1.606938044e+60"},
             {"factorial(30)", 5, "2.6525e+32"},
             {"exp(pi*sqrt(163))", 40, "262537412640768743.9999999999992500725972"},
             {"exp(pi*sqrt(163)) - 640320^3 - 744", 10, "-7.499274028e-13"},
             {"E", 20, "2.7182818284590452354"},
             {"log(10)", 20, "2.302585092994045684"},
             {"atan(1)*4 - pi + 1", 5, "1"},
             {"(1 - pi)^(1/3)", 12, "-1.28897834971"},
         }) {
        char *value = nullptr;
        char *error = nullptr;
        const auto status = math_sdk_evaluate_digits(expression, digits, &value, &error);
        check(
            status == MATHSDK_STATUS_OK && value != nullptr && std::strcmp(value, expected) == 0,
            std::string("digits of ") + expression + ": " + (value ? value : (error ? error : "(null)"))
        );
        math_sdk_free_string(value);
        math_sdk_free_string(error);
    }
    for (const auto &[expression, digits, expected] : std::initializer_list<std::tuple<const char *, int, MathSdkStatus>>{
             {"sin(pi/7)^2 + cos(pi/7)^2 - 1", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"0.1", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x + 1", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"log(-1)", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"asin(2)", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"gamma(1/3)", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"1/0", 10, MATHSDK_STATUS_DIVISION_BY_ZERO},
             {"pi", 0, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"pi", 101, MATHSDK_STATUS_INVALID_ARGUMENT},
             {"", 10, MATHSDK_STATUS_INVALID_ARGUMENT},
         }) {
        char *value = nullptr;
        char *error = nullptr;
        const auto status = math_sdk_evaluate_digits(expression, digits, &value, &error);
        check(
            status == expected && value == nullptr && error != nullptr,
            std::string("digits error ") + expression + ": " + (value ? value : (error ? error : "(null)"))
        );
        math_sdk_free_string(value);
        math_sdk_free_string(error);
    }
    expect_trace("limit direct", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("x^2 + 1", "x", "2", 0, r, s, e);
    }, "5", {"direct_substitution"});
    expect_trace("limit notable", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("sin(x)/x", "x", "0", 0, r, s, e);
    }, "1", {"indeterminate_form", "notable_limit"});
    expect_trace("limit notable cosine", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("(1 - cos(x))/x^2", "x", "0", 0, r, s, e);
    }, "1/2", {"indeterminate_form", "notable_limit"});
    expect_trace("limit by factoring", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("(x^2 - 4)/(x - 2)", "x", "2", 0, r, s, e);
    }, "4", {"indeterminate_form", "factor", "cancel_common_factor", "direct_substitution"});
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_limit_steps("(x^2 - 4)/(x - 2)", "x", "2", 0, &value, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"after\":\"((x - 2)*(x + 2))/(x - 2)\"") != std::string::npos
                && trace.find("\"after\":\"x + 2\"") != std::string::npos
                && trace.find("series_expansion") == std::string::npos,
            "limit factors out x - 2: " + trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("limit at a symbolic point", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("sin(x)/x", "x", "a", 0, r, s, e);
    }, "sin(a)/a", {"direct_substitution"});
    expect_trace("limit with a double root", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("(x^2 - 2*x + 1)/(x^2 - 1)", "x", "1", 0, r, s, e);
    }, "0", {"indeterminate_form", "factor", "cancel_common_factor", "direct_substitution"});
    expect_trace("limit by series", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("(exp(x) - 1 - x)/x^2", "x", "0", 0, r, s, e);
    }, "1/2", {"indeterminate_form", "shift_variable", "series_expansion", "leading_term"});
    expect_trace("add fractions", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("2/3 + 5/6", r, s, e);
    }, "3/2", {"common_denominator", "add_numerators", "simplify_fraction"});
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_evaluate_steps("2/3 + 5/6", &value, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"after\":\"4/6 + 5/6\"") != std::string::npos
                && trace.find("\"after\":\"9/6\"") != std::string::npos,
            "fractions are added over 6: " + trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("add fractions with one denominator", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("1/4 + 1/4", r, s, e);
    }, "1/2", {"add_numerators", "simplify_fraction"});
    expect_trace("subtract fractions", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("5/6 - 1/3", r, s, e);
    }, "1/2", {"common_denominator", "subtract_numerators", "simplify_fraction"});
    expect_trace("add an integer and a fraction", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("2 + 1/3", r, s, e);
    }, "7/3", {"common_denominator", "add_numerators"});
    expect_steps("1/2 - 3/4", "-1/4", 2);
    expect_trace("integral indefinite", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("3*x**2 + cos(2*x)", "x", nullptr, nullptr, r, s, e);
    }, "x**3 + (1/2)*sin(2*x) + C",
        {"power_rule", "constant_multiple", "linear_substitution", "sum_rule", "add_constant"});
    expect_trace("integral definite", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("x**2", "x", "0", "1", r, s, e);
    }, "1/3", {"power_rule", "evaluate_upper_bound", "evaluate_lower_bound", "subtract_bounds"});
    expect_trace("series", [](char **r, char **s, char **e) {
        return math_sdk_series_steps("exp(x)", "x", "0", 3, r, s, e);
    }, "1 + x + (1/2)*x**2 + O(x**3)", {"evaluate_at_point", "derivative", "taylor_term", "assemble_series"});
    expect_trace("determinant", [](char **r, char **s, char **e) {
        return math_sdk_matrix_op_steps("determinant", "3;3;1,2,3,0,1,4,5,6,0", nullptr, r, s, e);
    }, "1", {"cofactor_expansion", "determinant_2x2", "combine_cofactors"});
    expect_trace("inverse", [](char **r, char **s, char **e) {
        return math_sdk_matrix_op_steps("inverse", "2;2;1,2,3,4", nullptr, r, s, e);
    }, "2;2;-2,1,3/2,-1/2", {"determinant_2x2", "adjugate", "scale_by_inverse_determinant"});
    expect_trace("matrix multiply", [](char **r, char **s, char **e) {
        return math_sdk_matrix_op_steps("multiply", "2;2;1,2,3,4", "2;1;5,6", r, s, e);
    }, "2;1;17,39", {"multiply_rows_by_columns"});
    expect_trace("ode", [](char **r, char **s, char **e) {
        return math_sdk_ode_solve_separable_steps("x", "y", "x", "y", r, s, e);
    }, "log(abs(y)) = (1/2)*x**2 + C", {"separate_variables", "log_rule", "power_rule", "integrate_both_sides"});
    expect_trace("fallback outside the rule table", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("abs(x)", "x", 1, r, s, e);
    }, "Derivative(abs(x), x)", {"differentiate"});

    expect_result("1 + x", "x + 1");
    expect_result("3 - x^2 + 2*x", "-x**2 + 2*x + 3");
    expect_steps("12*x + 3*x - 4", "15*x - 4", 1);
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_substitute_steps("x**2 - 3*x", "x", "a + 1", &value, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"rule\":\"subtract\"") == std::string::npos,
            "reordering a sum is not a subtract step: " + trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_series_steps("exp(x)", "x", "2", 3, &value, &steps, &error);
        const std::string series = value == nullptr ? "" : value;
        const std::string series_trace = steps == nullptr ? "" : steps;
        check(
            series == "exp(2) + exp(2)*(x - 2) + (1/2)*exp(2)*(x - 2)**2 + O((x - 2)**3)",
            "series around 2 reads in powers of (x - 2): " + series
        );
        check(
            series_trace.find(
                "\"before\":\"exp(2) + exp(2)*(x - 2) + (1/2)*exp(2)*(x - 2)**2\",\"after\":\""
                + series + "\""
            ) != std::string::npos,
            "series terms are written the same way in the trace and the result: " + series_trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_limit_steps("1/x**8 + 1", "x", "0", 0, &value, &steps, &error);
        const std::string pole_trace = steps == nullptr ? "" : steps;
        check(
            pole_trace.find("\"after\":\"h**(-8) + 1") != std::string::npos,
            "the limit trace expands from the pole's own order: " + pole_trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("solve keeps the typed order", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("2*(x+1) = 3*x - 4", "x", r, s, e);
    }, "[\"6\"]", {"expand", "subtract_both_sides"});
    {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("2*(x+1) = 3*x - 4", "x", &roots, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"before\":\"2*(x + 1) = 3*x - 4\"") != std::string::npos,
            "expand shows the equation in school order: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }

    expect_integral("1/(1 + x^2)", "x", nullptr, nullptr, "atan(x) + C");
    expect_integral("3/(x^2 + 1)", "x", nullptr, nullptr, "3*atan(x) + C");
    expect_integral("1/(x^2 + 4)", "x", nullptr, nullptr, "(1/2)*atan((1/2)*x) + C");
    expect_integral("1/(1 - x^2)", "x", nullptr, nullptr, "(-1/2)*log(abs(x - 1)) + (1/2)*log(abs(x + 1)) + C");
    expect_trace("integral arctangent", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("1/(1 + x^2)", "x", nullptr, nullptr, r, s, e);
    }, "atan(x) + C", {"inverse_trig_rule", "add_constant"});

    expect_result("sqrt(72)", "6*sqrt(2)");
    expect_result("sqrt(-8)", "2*I*sqrt(2)");
    expect_result("sqrt(16)", "4");
    expect_solve_contains("x^2 - 2*x - 7 = 0", "x", {"\"1 - 2*sqrt(2)\"", "\"1 + 2*sqrt(2)\""});
    expect_trace("simplify a square root", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("sqrt(72)", r, s, e);
    }, "6*sqrt(2)", {"factor_radicand", "extract_square_factor"});
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_evaluate_steps("sqrt(72)", &value, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"after\":\"sqrt(36*2)\"") != std::string::npos
                && trace.find("\"after\":\"6*sqrt(2)\"") != std::string::npos,
            "72 is split into 36*2: " + trace
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }

    expect_trace("quadratic without real roots", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^2 + 2*x + 5 = 0", "x", r, s, e);
    }, "[\"-1 + 2*I\",\"-1 - 2*I\"]",
        {"identify_coefficients", "discriminant", "no_real_roots", "quadratic_formula"});
    expect_trace("pure quadratic without real roots", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^2 + 1 = 0", "x", r, s, e);
    }, "[\"-I\",\"I\"]", {"subtract_both_sides", "no_real_roots", "square_root_both_sides"});
    {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("x^2 + 2*x + 5 = 0", "x", &roots, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"before\":\"sqrt(-16)\",\"after\":\"4*I\"") != std::string::npos,
            "no_real_roots shows the square root of the discriminant: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("x^2 - 5*x + 6 = 0", "x", &roots, &steps, &error);
        const std::string real = steps == nullptr ? "" : steps;
        check(real.find("no_real_roots") == std::string::npos, "real roots have no no_real_roots step");
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }

    expect_trace("solve verifies its solution", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("2*x + 3 = 11", "x", r, s, e);
    }, "[\"4\"]", {"subtract_both_sides", "divide_both_sides", "verify_solution"});
    {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("2*x + 3 = 11", "x", &roots, &steps, &error);
        std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("{\"before\":\"2*4 + 3 = 11\",\"after\":\"11 = 11\",\"rule\":\"verify_solution\"}")
                != std::string::npos,
            "the root is substituted back into the equation: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("x^2 - 5*x + 6 = 0", "x", &roots, &steps, &error);
        trace = steps == nullptr ? "" : steps;
        check(
            trace.find("{\"before\":\"2**2 - 5*2 + 6 = 0\",\"after\":\"0 = 0\",\"rule\":\"verify_solution\"}")
                    != std::string::npos
                && trace.find("{\"before\":\"3**2 - 5*3 + 6 = 0\",\"after\":\"0 = 0\",\"rule\":\"verify_solution\"}")
                    != std::string::npos,
            "every root is verified: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("x^2 - 2*x - 7 = 0", "x", &roots, &steps, &error);
        trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"after\":\"x = 1 - 2*sqrt(2), x = 1 + 2*sqrt(2)\",\"rule\":\"quadratic_formula\"")
                != std::string::npos,
            "the quadratic formula ends on simplified roots: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("x = 5", "x", &roots, &steps, &error);
        trace = steps == nullptr ? "" : steps;
        check(
            trace == "[{\"before\":\"x = 5\",\"after\":\"x = 5\",\"rule\":\"identity\"}]",
            "an equation that is already solved is not verified: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("x^2 + 1 = 0", "x", &roots, &steps, &error);
        trace = steps == nullptr ? "" : steps;
        check(trace.find("verify_solution") == std::string::npos, "complex roots are not verified: " + trace);
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }

    expect_trace("rational equation names its domain", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("1/x + 2 = 5", "x", r, s, e);
    }, "[\"1/3\"]", {"domain_restriction", "move_terms", "clear_denominators", "verify_solution"});
    expect_trace("radical roots keep their detailed trace", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("1/(x^2 - 1) = 1", "x", r, s, e);
    }, "[\"sqrt(2)\",\"-sqrt(2)\"]", {"clear_denominators", "quadratic_formula", "verify_solution"});
    expect_trace("domain before discarding a root", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("(x^2 - 1)/(x - 1) = 0", "x", r, s, e);
    }, "[\"-1\"]", {"domain_restriction", "clear_denominators", "discard_roots", "verify_solution"});
    expect_trace("a denominator cancelled while parsing keeps its domain", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x**2/x = 0", "x", r, s, e);
    }, "[]", {"domain_restriction", "discard_roots"});
    expect_trace("a negative power cancelled while parsing keeps its domain", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x**2*x**(-1) = 0", "x", r, s, e);
    }, "[]", {"domain_restriction", "discard_roots"});
    expect_trace("a cancelled denominator on the right keeps its domain", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("2*x = x**2/x", "x", r, s, e);
    }, "[]", {"domain_restriction", "discard_roots"});
    {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("1/x + 2 = 5", "x", &roots, &steps, &error);
        std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.rfind("[{\"before\":\"2 + x**(-1) = 5\",\"after\":\"x != 0\",\"rule\":\"domain_restriction\"}", 0)
                == 0,
            "the domain comes first: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("1/(x^2 - 1) = 1", "x", &roots, &steps, &error);
        trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"after\":\"x != -1, x != 1\",\"rule\":\"domain_restriction\"") != std::string::npos,
            "every excluded value is listed in order: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("1/(x^2 + 1) = 1", "x", &roots, &steps, &error);
        trace = steps == nullptr ? "" : steps;
        check(
            trace.find("domain_restriction") == std::string::npos,
            "a denominator without real roots restricts nothing: " + trace
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_steps("2*x + 3 = 11", "x", &roots, &steps, &error);
        trace = steps == nullptr ? "" : steps;
        check(trace.find("domain_restriction") == std::string::npos, "polynomials have no domain step: " + trace);
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }

    expect_limit("1/x", "x", "oo", 0, "0");
    expect_limit("(3*x**2 + 1)/(x**2 - 5)", "x", "oo", 0, "3");
    expect_limit("(2*x + 1)/(x**2 + 1)", "x", "oo", 0, "0");
    expect_limit("x**3/(x + 1)", "x", "oo", 0, "oo");
    expect_limit("x**3/(x + 1)", "x", "-oo", 0, "oo");
    expect_limit("atan(6*x + 1)", "x", "oo", 0, "(1/2)*pi");
    expect_limit("tanh(x)", "x", "oo", 0, "1");
    expect_limit("tanh(x)", "x", "-oo", 0, "-1");
    expect_limit("cosh(x)/exp(x)", "x", "oo", 0, "1/2");
    expect_limit("abs(x + pi)", "x", "2", 1, "2 + pi");
    expect_limit("100 + log(x)", "x", "0", 1, "-oo");
    expect_limit("-1/(3*x + 2) - log(abs(3*x + 2))", "x", "-2/3", -1, "oo");
    expect_limit("log(abs(x + sqrt(2)))", "x", "-2", 0, "log(2 - sqrt(2))");
    expect_limit("(1 - 2*x**3)/(x**3 + x)", "x", "-oo", 0, "-2");
    expect_limit_correct_or_unsupported("(1 + 1/x)**x", "oo", "E");
    expect_limit_correct_or_unsupported("(1 + 2/x)**x", "oo", "exp(2)");
    expect_limit_correct_or_unsupported("(1 + 1/x)**(2*x)", "oo", "exp(2)");
    expect_limit_correct_or_unsupported("sqrt(x**2 + x) - x", "oo", "1/2");
    expect_limit_correct_or_unsupported("x**(1/x)", "oo", "1");
    expect_limit_correct_or_unsupported("atan(x)", "oo", "(1/2)*pi");
    expect_limit_correct_or_unsupported("sqrt(x**2 + x) - x", "2", "-2 + sqrt(6)");
    expect_limit_correct_or_unsupported("atan(1/x)", "0", "(1/2)*pi", 1);
    expect_limit_correct_or_unsupported("atan(1/x)", "0", "(-1/2)*pi", -1);
    expect_limit_correct_or_unsupported("sin(a*x)/x", "0", "a");
    expect_trace("limit at infinity divides by the highest power", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("(3*x**2 + 1)/(x**2 - 5)", "x", "oo", 0, r, s, e);
    }, "3", {"divide_by_highest_power", "vanishing_terms"});

    {
        const auto contains = [](const std::string &label, const StepsCall &call, const std::string &fragment) {
            char *result = nullptr;
            char *steps = nullptr;
            char *error = nullptr;
            call(&result, &steps, &error);
            const std::string trace = steps == nullptr ? "" : steps;
            check(trace.find(fragment) != std::string::npos, label + " has " + fragment + ": " + trace);
            math_sdk_free_string(result);
            math_sdk_free_string(steps);
            math_sdk_free_string(error);
        };
        contains("product rule parts", [](char **r, char **s, char **e) {
            return math_sdk_derivative_steps("x**2*sin(x)", "x", 1, r, s, e);
        }, "\"rule\":\"product_rule\",\"parts\":[0,1]}");
        contains("derivative sum parts", [](char **r, char **s, char **e) {
            return math_sdk_derivative_steps("3*x**2 + sin(2*x)", "x", 1, r, s, e);
        }, "\"rule\":\"sum_rule\",\"parts\":[1,3]}");
        contains("integral sum parts", [](char **r, char **s, char **e) {
            return math_sdk_integral_steps("3*x**2 + cos(2*x)", "x", nullptr, nullptr, r, s, e);
        }, "\"rule\":\"sum_rule\",\"parts\":[1,2]}");
        contains("parts shift when a trace is appended", [](char **r, char **s, char **e) {
            return math_sdk_ode_solve_separable_steps("3*x**2", "1", "x", "y", r, s, e);
        }, "\"rule\":\"constant_multiple\",\"parts\":[2]}");
        contains("integration by parts parts", [](char **r, char **s, char **e) {
            return math_sdk_integral_steps("x*exp(x)", "x", nullptr, nullptr, r, s, e);
        }, "\"rule\":\"integration_by_parts\",\"parts\":[0,1]}");
        contains("the new variable of an integral", [](char **r, char **s, char **e) {
            return math_sdk_integral_steps("atan(6*x + 1)", "x", nullptr, nullptr, r, s, e);
        }, "{\"before\":\"u = 6*x + 1\",\"after\":\"(1/6)*Integral(atan(u), u)\",\"rule\":\"change_variable\"}");
        contains("the integral that comes back", [](char **r, char **s, char **e) {
            return math_sdk_integral_steps("exp(2*x)*sin(3*x)", "x", nullptr, nullptr, r, s, e);
        }, "(-3/4)*exp(2*x)*cos(3*x) - (9/4)*Integral(exp(2*x)*sin(3*x), x)\",\"rule\":\"cyclic_by_parts\"}");
        contains("the new variable is not one of the expression", [](char **r, char **s, char **e) {
            return math_sdk_integral_steps("atan(u*x + t)", "x", nullptr, nullptr, r, s, e);
        }, "\"before\":\"w = u*x + t\"");
        contains("a step inside parentheses names its place", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("2*(3 + 4) - 5", r, s, e);
        }, "\"context\":{\"before\":\"2*(3 + 4) - 5\",\"before_range\":[2,9],\"after\":\"2*7 - 5\",\"after_range\":[2,3]}");
        contains("the second of two equal terms has its own place", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("(2 + 3)*(2 + 3)", r, s, e);
        }, "\"context\":{\"before\":\"5*(2 + 3)\",\"before_range\":[2,9],\"after\":\"5*5\",\"after_range\":[2,3]}");
        contains("a negative value keeps the parentheses around it", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("5 + (1 - 4)*4", r, s, e);
        }, "\"context\":{\"before\":\"5 + (1 - 4)*4\",\"before_range\":[4,11],\"after\":\"5 + (-3)*4\",\"after_range\":[4,8]}");
        contains("a fraction keeps its parentheses in the next step", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("2*(6/4)", r, s, e);
        }, "{\"before\":\"2*(3/2)\",\"after\":\"3\"");
        contains("quadratic coefficients data", [](char **r, char **s, char **e) {
            return math_sdk_solve_steps("x^2 - 5*x + 6 = 0", "x", r, s, e);
        }, "\"rule\":\"identify_coefficients\",\"data\":{\"a\":\"1\",\"b\":\"-5\",\"c\":\"6\"}}");
        contains("discriminant data", [](char **r, char **s, char **e) {
            return math_sdk_solve_steps("x^2 - 5*x + 6 = 0", "x", r, s, e);
        }, "\"rule\":\"discriminant\",\"data\":{\"value\":\"1\",\"sign\":\"positive\"}}");
        contains("negative discriminant data", [](char **r, char **s, char **e) {
            return math_sdk_solve_steps("x^2 + 2*x + 5 = 0", "x", r, s, e);
        }, "\"data\":{\"value\":\"-16\",\"sign\":\"negative\"}");
        contains("column addition data", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("478 + 356", r, s, e);
        }, "\"rule\":\"add\",\"data\":{\"columns\":["
           "{\"top\":8,\"bottom\":6,\"write\":4,\"carry\":1},"
           "{\"top\":7,\"bottom\":5,\"write\":3,\"carry\":1},"
           "{\"top\":4,\"bottom\":3,\"write\":8,\"carry\":0}]}}");
        contains("column addition with a shorter number", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("99 + 1", r, s, e);
        }, "\"columns\":[{\"top\":9,\"bottom\":1,\"write\":0,\"carry\":1},"
           "{\"top\":9,\"bottom\":null,\"write\":0,\"carry\":1}]");
        contains("column subtraction data", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("834 - 478", r, s, e);
        }, "\"rule\":\"subtract\",\"data\":{\"columns\":["
           "{\"top\":4,\"bottom\":8,\"write\":6,\"borrow\":1},"
           "{\"top\":3,\"bottom\":7,\"write\":5,\"borrow\":1},"
           "{\"top\":8,\"bottom\":4,\"write\":3,\"borrow\":0}]}}");
        contains("negative difference data", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("12 - 30", r, s, e);
        }, "\"data\":{\"columns\":["
           "{\"top\":0,\"bottom\":2,\"write\":8,\"borrow\":1},"
           "{\"top\":3,\"bottom\":1,\"write\":1,\"borrow\":0}],\"swapped\":true}");
        contains("decimal addition data", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("3.5 + 1.25", r, s, e);
        }, "\"data\":{\"columns\":["
           "{\"top\":null,\"bottom\":5,\"write\":5,\"carry\":0},"
           "{\"top\":5,\"bottom\":2,\"write\":7,\"carry\":0},"
           "{\"top\":3,\"bottom\":1,\"write\":4,\"carry\":0}],\"decimals\":2}");
        contains("decimal subtraction data", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("5 - 1.25", r, s, e);
        }, "\"data\":{\"columns\":["
           "{\"top\":null,\"bottom\":5,\"write\":5,\"borrow\":1},"
           "{\"top\":null,\"bottom\":2,\"write\":7,\"borrow\":1},"
           "{\"top\":5,\"bottom\":1,\"write\":3,\"borrow\":0}],\"decimals\":2}");
        contains("negative decimal difference data", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("0.5 - 10.25", r, s, e);
        }, "],\"decimals\":2,\"swapped\":true}");
        contains("decimals that carry into a new column", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("99.9 + 0.1", r, s, e);
        }, "{\"top\":9,\"bottom\":null,\"write\":0,\"carry\":1}],\"decimals\":1}");
        contains("decimals that cancel", [](char **r, char **s, char **e) {
            return math_sdk_evaluate_steps("0.5 - 0.5", r, s, e);
        }, "\"decimals\":1}");
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_evaluate_steps("123456789012.5 + 0.0625", &value, &steps, &error);
        const std::string rounded = steps == nullptr ? "" : steps;
        check(rounded.find("columns") == std::string::npos, "a rounded sum has no columns: " + rounded);
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }

    {
        char *roots = nullptr;
        char *error = nullptr;
        math_sdk_solve("x^3 = 2", "x", &roots, &error);
        const std::string cube = roots == nullptr ? "" : roots;
        check(cube.rfind("[\"2**(1/3)\",", 0) == 0, "x^3 = 2 lists the real cube root first: " + cube);
        math_sdk_free_string(roots);
        math_sdk_free_string(error);

        math_sdk_solve("x^3 + 2 = 0", "x", &roots, &error);
        const std::string negative = roots == nullptr ? "" : roots;
        check(negative.rfind("[\"-2**(1/3)\",", 0) == 0, "x^3 = -2 has the real root -2**(1/3): " + negative);
        math_sdk_free_string(roots);
        math_sdk_free_string(error);

        math_sdk_solve("x^4 = 2", "x", &roots, &error);
        const std::string fourth = roots == nullptr ? "" : roots;
        check(
            fourth.rfind("[\"2**(1/4)\",\"-2**(1/4)\",", 0) == 0,
            "x^4 = 2 lists both real roots first: " + fourth
        );
        math_sdk_free_string(roots);
        math_sdk_free_string(error);
    }
    expect_trace("pure power equation takes the n-th root", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^3 - 2 = 0", "x", r, s, e);
    }, "[\"2**(1/3)\",\"1/2*I*2**(1/3)*sqrt(3) + (-1/2)*2**(1/3)\",\"-1/2*I*2**(1/3)*sqrt(3) + (-1/2)*2**(1/3)\"]",
        {"add_both_sides", "nth_root_both_sides", "verify_solution"});

    expect_antiderivative("1/(2*x + 1)", "(1/2)*log(abs(2*x + 1))");
    expect_antiderivative("1/(3 - x)", "-log(abs(3 - x))");
    expect_result("abs(1 - x)", "abs(x - 1)");
    expect_result("abs(x - x**2)", "abs(x**2 - x)");
    expect_result("abs(b - a)", "abs(a - b)");
    expect_antiderivative("tan(x)", "-log(abs(cos(x)))");
    expect_antiderivative("tan(2*x)", "(-1/2)*log(abs(cos(2*x)))");
    expect_antiderivative("2*x*cos(x**2)", "sin(x**2)");
    expect_antiderivative("x*exp(x**2)", "(1/2)*exp(x**2)");
    expect_antiderivative("2*x/(x**2 + 1)", "log(x**2 + 1)");
    expect_antiderivative("x*(x**2 + 1)**3", "(1/8)*(x**2 + 1)**4");
    expect_antiderivative("cos(x)*sin(x)**2", "(1/3)*sin(x)**3");
    expect_antiderivative("1/(x*log(x))", "log(abs(log(x)))");
    expect_antiderivative("x/(x + 1)", "x - log(abs(x + 1))");
    expect_antiderivative("log(abs(x))", "x*log(abs(x)) - x");
    expect_antiderivative("x*exp(x)", "x*exp(x) - exp(x)");
    expect_antiderivative("x*sin(x)", "sin(x) - x*cos(x)");
    expect_antiderivative("x**2*exp(x)", "x**2*exp(x) - 2*x*exp(x) + 2*exp(x)");
    expect_antiderivative("x*log(x)", "(1/2)*x**2*log(x) - (1/4)*x**2");
    expect_antiderivative("log(x)", "x*log(x) - x");
    expect_antiderivative("sin(x)**2", "(1/2)*x - (1/4)*sin(2*x)");
    expect_antiderivative("cos(3*x)**2", "(1/2)*x + (1/12)*sin(6*x)");
    expect_trace("integral by substitution", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("2*x*cos(x**2)", "x", nullptr, nullptr, r, s, e);
    }, "sin(x**2) + C", {"u_substitution", "add_constant"});
    expect_trace("integral by parts", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("x*exp(x)", "x", nullptr, nullptr, r, s, e);
    }, "x*exp(x) - exp(x) + C", {"integration_by_parts", "add_constant"});

    expect_result("(-8)^(1/3)", "-2");
    expect_result("((-8)^(1/(3)))", "-2");
    expect_result("(-2)^(1/3)", "-2**(1/3)");
    expect_result("(-8)^(2/3)", "4");
    expect_result("(-32)^(-1/5)", "-1/2");
    expect_result("sqrt(-4)", "2*I");
    expect_numeric("(-8)^(1/3)", -2.0);
    expect_result("(log(8)/log(2))", "3");
    expect_result("log(100)/log(10)", "2");
    expect_result("log(8)/log(4)", "3/2");
    expect_result("log(8)", "3*log(2)");
    expect_result("log(6)", "log(6)");
    expect_trace("logarithm of a power", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("(log(8)/log(2))", r, s, e);
    }, "3", {"log_of_power", "divide"});

    expect_equivalent("2*(x + 1)", "2*x + 2", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("(x^2 - 1)/(x - 1)", "x + 1", "{\"equivalent\":true,\"differ_at\":[\"1\"]}");
    expect_equivalent("1/x + 1/(x - 2)", "(2*x - 2)/(x*(x - 2))", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("1/(x^2 - 1)", "1", "{\"equivalent\":false,\"differ_at\":[\"-1\",\"1\"]}");
    expect_equivalent("x/(x^2 + 1)", "x/(1 + x^2)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("(x + 1)^2", "x^2 + 1", "{\"equivalent\":false,\"differ_at\":[]}");
    expect_equivalent("x + 1", "x - 1", "{\"equivalent\":false,\"differ_at\":[]}");
    expect_equivalent("sqrt(8)", "2*sqrt(2)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("1/2", "0.5", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("(x*(x + 1))/x", "x + 1", "{\"equivalent\":true,\"differ_at\":[\"0\"]}");
    expect_equivalent("x/x", "1", "{\"equivalent\":true,\"differ_at\":[\"0\"]}");
    expect_equivalent("x + y", "y + x", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("1/sin(x)", "1/sin(x)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("sin(x)", "cos(x)", "{\"equivalent\":false,\"differ_at\":[]}");
    expect_equivalent("sin(x)^2 + cos(x)^2", "1", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("sin(2*x)", "2*sin(x)*cos(x)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("cos(x)^4 - sin(x)^4", "cos(2*x)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("sin(x + y)", "sin(x)*cos(y) + cos(x)*sin(y)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("sin(3*x)", "3*sin(x) - 4*sin(x)^3", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("cosh(x)^2 - sinh(x)^2", "1", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("sin(2*x)", "2*sin(x)", "{\"equivalent\":false,\"differ_at\":[]}");
    expect_equivalent("sin(x)^2", "sin(x^2)", "{\"equivalent\":false,\"differ_at\":[]}");
    expect_equivalent_error("sqrt(x^2)", "abs(x)", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_equivalent_error("tan(x)", "sin(x)/cos(x)", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_equivalent_error("1/sin(x)", "1", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_equivalent_error("x", "x", "2", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_equivalent_error("", "x", "x", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_equivalent_error("x +", "x", "x", MATHSDK_STATUS_PARSE_ERROR);

    expect_trace_error("derivative bad variable", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("x", "2", 1, r, s, e);
    }, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_trace_error("integral no rule", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("exp(x**2)", "x", nullptr, nullptr, r, s, e);
    }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_trace_error("solve non-polynomial", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("sqrt(x) = 3", "x", r, s, e);
    }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    {
        char *result = nullptr;
        char *error = nullptr;
        check(
            math_sdk_derivative_steps("x", "x", 1, &result, nullptr, &error)
                == MATHSDK_STATUS_INVALID_ARGUMENT,
            "steps call with a null steps pointer"
        );
        math_sdk_free_string(result);
        math_sdk_free_string(error);
    }

    if (failures == 0) {
        std::cout << "MathSDK native tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
