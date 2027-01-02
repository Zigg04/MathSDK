#include "mathsdk/math_sdk.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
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

    check(status == expected, std::string(expression) + " error status");
    check(result == nullptr, std::string(expression) + " error result");
    check(error != nullptr, std::string(expression) + " error message");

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

void expect_implicit(const char *equation, const char *first, const char *second, const char *x = "x", const char *y = "y")
{
    for (const int order : {1, 2}) {
        const auto *expected = order == 1 ? first : second;
        expect_trace(std::string(equation) + " implicit", [&](char **r, char **s, char **e) {
            return math_sdk_implicit_derivative_steps(equation, x, y, order, r, s, e);
        }, expected, {});
    }
}

void expect_implicit_error(const char *equation, MathSdkStatus expected, const char *x = "x", const char *y = "y", int order = 1)
{
    expect_trace_error(std::string(equation) + " implicit", [&](char **r, char **s, char **e) {
        return math_sdk_implicit_derivative_steps(equation, x, y, order, r, s, e);
    }, expected);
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

// `solve` does not sort its roots, and some come in another order on arm64.
std::vector<std::string> sorted_roots(const std::string &json)
{
    std::vector<std::string> roots;
    for (std::size_t start = json.find('"'); start != std::string::npos;) {
        const auto end = json.find('"', start + 1);
        roots.push_back(json.substr(start, end - start));
        start = end == std::string::npos ? end : json.find('"', end + 1);
    }
    std::sort(roots.begin(), roots.end());
    return roots;
}

void expect_solve_exact(const char *equation, const char *expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve(equation, "x", &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(equation) + " solve status: " + (error == nullptr ? "" : error));
    check(
        result != nullptr && sorted_roots(result) == sorted_roots(expected),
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

struct ParametricRow
{
    const char *value;
    std::initializer_list<const char *> conditions;
    const char *period = nullptr;
    const char *definition_of_m = nullptr;
};

std::string parametric_json(std::initializer_list<ParametricRow> roots)
{
    std::string json = "[";
    for (const auto &[value, conditions, period, definition_of_m] : roots) {
        json += std::string(json.size() == 1 ? "" : ",") + "{\"value\":\"" + value + "\","
            + (period == nullptr ? "" : std::string("\"period\":\"") + period + "\",") + "\"conditions\":[";
        for (const char *condition : conditions) {
            json += std::string(json.back() == '[' ? "" : ",") + "\"" + condition + "\"";
        }
        json += definition_of_m == nullptr ? "]}" : std::string("],\"where\":{\"m\":\"") + definition_of_m + "\"}}";
    }
    return json + "]";
}

void expect_parametric(const char *equation, const std::string &expected)
{
    char *result = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_parametric(equation, "x", &result, &error);
    check(
        status == MATHSDK_STATUS_OK && result != nullptr && expected == result,
        std::string(equation) + " parametric result: " + (result == nullptr ? (error == nullptr ? "null" : error) : result)
    );
    math_sdk_free_string(result);
    math_sdk_free_string(error);

    const auto steps_status = math_sdk_solve_parametric_steps(equation, "x", &result, &steps, &error);
    check(
        steps_status == MATHSDK_STATUS_OK && result != nullptr && expected == result && steps != nullptr
            && std::strlen(steps) > 2 && std::strstr(steps, "\"solve_parametric\"") == nullptr
            && std::strstr(steps, "__mathsdk") == nullptr,
        std::string(equation) + " parametric steps: " + (steps == nullptr ? "null" : steps)
    );
    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_parametric_error(const char *equation, MathSdkStatus expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_parametric(equation, "x", &result, &error);
    check(status == expected && result == nullptr && error != nullptr, std::string(equation) + " parametric error status");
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

std::string pairs_json(std::initializer_list<std::pair<const char *, const char *>> pairs)
{
    std::string json;
    for (const auto &[x, y] : pairs) {
        json += std::string(json.empty() ? "" : ",") + "{\"x\":\"" + x + "\",\"y\":\"" + y + "\"}";
    }
    return "[" + json + "]";
}

void expect_system(const char *equations, const std::string &expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_nonlinear_system(equations, "x,y", &result, &error);

    check(status == MATHSDK_STATUS_OK, std::string(equations) + " system status");
    const std::string actual = result == nullptr ? "null" : result;
    check(actual == expected, std::string(equations) + " system: expected " + expected + ", got " + actual);
    math_sdk_free_string(result);
    math_sdk_free_string(error);

    char *steps = nullptr;
    math_sdk_solve_nonlinear_system_steps(equations, "x,y", &result, &steps, &error);
    const std::string traced = result == nullptr ? "null" : result;
    check(traced == expected, std::string(equations) + " system steps: expected " + expected + ", got " + traced);
    const std::string trace = steps == nullptr ? "" : steps;
    check(
        !trace.empty() && trace.find("\"solve_system\"") == std::string::npos,
        std::string(equations) + " system without steps: " + trace
    );
    math_sdk_free_string(result);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
}

void expect_system_error(const char *equations, const char *variables, MathSdkStatus expected)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_solve_nonlinear_system(equations, variables, &result, &error);

    check(status == expected, std::string(equations) + " system error status " + std::to_string(status));
    check(result == nullptr && error != nullptr, std::string(equations) + " system error message");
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

    check(status == MATHSDK_STATUS_OK, std::string(expression) + " limit status" + (error == nullptr ? "" : std::string(": ") + error));
    check(error == nullptr, std::string(expression) + " limit error");
    if (result != nullptr) {
        check(std::strcmp(result, expected) == 0, std::string(expression) + " limit value: " + result);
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

void check_what_was_false()
{
    for (const auto *expression : {"3|x|", "x|y", "x&y", "~x"}) {
        expect_error(expression, MATHSDK_STATUS_PARSE_ERROR);
    }
    expect_result("~(x < 1)", "1 <= x");
    for (const auto *expression : {
             "gamma(10**8)", "gamma(10**30)", "gamma(10**8 + 1/2)", "beta(10**8, 2)", "lowergamma(100000, x)",
             "uppergamma(-100000 - 1/2, x)", "lowergamma(-100000 - 1/2, x)", "zeta(100000)", "polygamma(0, 10**7)", "polygamma(0, 10**7 + 1/2)",
             "primepi(10**10)", "primorial(10**8)"}) {
        expect_error(expression, MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_substitute_error("gamma(x + 1)", "x", "10**8", MATHSDK_STATUS_NOT_IMPLEMENTED);
    // 3*5*...*23 does not fit in an int.
    expect_result("gamma(25/2)", "(316234143225/4096)*sqrt(pi)");
    expect_result("gamma(-25/2)", "(-8192/7905853580625)*sqrt(pi)");
    expect_result("uppergamma(0, x)", "uppergamma(0, x)");
    expect_error("1e-400", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_error("1/1e-400", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_error("1e-200*1e-200", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric("(1 + exp(-40))**exp(40)", 2.718281828459045);
    expect_numeric("10**10*(sqrt(10**20 + 1) - 10**10)", 0.5);
    expect_numeric("cos(10**200)", -0.24638717555926673);

    expect_trigonometric("cot(x) = 10**11", families_json({{"atan(1/100000000000)", "pi"}}));
    expect_trigonometric("csc(x) = 10**11", families_json({
        {"asin(1/100000000000)", "2*pi"}, {"pi - asin(1/100000000000)", "2*pi"},
    }));
    expect_trigonometric("sin(x) = 1/10**12", families_json({
        {"asin(1/1000000000000)", "2*pi"}, {"pi - asin(1/1000000000000)", "2*pi"},
    }));
    expect_trigonometric("sin(x) = 1 + 1/10**20", "[]");
    expect_trigonometric("2*sqrt(2)*sin(x) = sqrt(8)", families_json({{"(1/2)*pi", "2*pi"}}));
    expect_parametric("x**3 = -8*a**3", parametric_json({{"-2*a", {}}}));
    for (const auto *letter : {"A", "a"}) {
        const std::string name = letter;
        char *result = nullptr;
        char *error = nullptr;
        math_sdk_solve_parametric(("x**3 + " + name + "*x + " + name + " = 0").c_str(), "x", &result, &error);
        const std::string expected = "{\"value\":\"0\",\"conditions\":[\"" + name + " = 0\"]}";
        check(result != nullptr && std::strstr(result, expected.c_str()) != nullptr, "x = 0 when " + name + " = 0");
        math_sdk_free_string(result);
        math_sdk_free_string(error);
    }
    expect_ode_error("y", "1", "x", "y", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_ode_error("1", "x*y", "x", "y", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_ode("C", "y", "x", "y", "log(abs(y)) = C*x + K");
    for (const auto *identity : {
             "cosh(x)**2 - sinh(x)**2 = 1", "sinh(x) + cosh(x) = exp(x)", "((sqrt(2) + 1)*(sqrt(2) - 1))**x = 1"}) {
        expect_solve_error(identity, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_solve_exact("((sqrt(2) + 1)*(sqrt(2) - 1))**x = 2", "[]");
    expect_solve_exact(
        "(10000*x - 3719)*(10000*x - 6143)*(2**x + x**2 + abs(x) + abs(x - 1)) = 0", R"(["0.3719","0.6143"])"
    );
    expect_equivalent_error("10**12*(sqrt(x**2 - 2*x + 1) - abs(x - 1))", "0", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
}

int main()
{
    check_what_was_false();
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
    for (const char *expression : {
             "9**(9**9)", "9**9**9", "9**(-9**9)", "(1/3)**(9**9)", "10**100000", "2**1000000", "2^(10^30)", "pow(9, 9**9)",
             "(1 + I)**(9**9)", "(2*x)**(9**9)", "sqrt(2)**(9**9)", "factorial(1000)**1000", "x + 9**(9**9)",
         }) {
        expect_error(expression, MATHSDK_STATUS_NOT_IMPLEMENTED);
        expect_steps_error(expression, MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_result("10**99999/10**99998", "10");
    expect_result("9**99999/9**99997", "81");
    expect_result("x**(9**9)", "x**387420489");
    expect_result("(x + 1)**(9**9)", "(x + 1)**387420489");
    expect_result("1**(9**9)", "1");
    expect_result("0**(9**9)", "0");
    expect_result("(-1)**(10**12)", "1");
    expect_result("(-1)**(10**12 + 1)", "-1");
    expect_steps("(-1)**(10**12)", "1", 2);
    expect_error("binomial(-2, 1)", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_result("sqrt(16)", "4");
    expect_error("", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_error("2 +", MATHSDK_STATUS_PARSE_ERROR);
    expect_error("1/0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_error("0/0", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_error("E*(1/0)", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_error("oo - oo", MATHSDK_STATUS_DOMAIN_ERROR);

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
    expect_steps("0.1 + 0.2 - 0.3", "0", 2);
    expect_steps("0.1 + 0.2 - 0.3 + pi", "pi", 3);
    expect_steps("100.1 - 100", "0.1", 1);
    expect_steps("1.1**2 - 1.21", "0", 2);
    expect_steps("floor((0.1 + 0.7)*10)", "8", 3);
    expect_steps("010 + 1", "11", 1);
    expect_steps("08 + 007", "15", 1);
    expect_steps_error("1/(0.1 + 0.2 - 0.3)", MATHSDK_STATUS_DIVISION_BY_ZERO);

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
    expect_substitute_error("x**(9**9)", "x", "9", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_substitute_error("9**x", "x", "9**9", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_trace_error("substitute into a huge power", [](char **r, char **s, char **e) {
        return math_sdk_substitute_steps("x**(9**9)", "x", "9", r, s, e);
    }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_substitute_error("E*(1/x)", "x", "0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_substitute_error("0.5*x", "x", "7**502", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_substitute_error("1/(x - 3)", "x", "3.0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_substitute_error("log(x)", "x", "0.0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_substitute_error("1/(x - 0.3)", "x", "0.1 + 0.2", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_substitute("0.1 + 0.2 - x", "x", "0.3", "0");
    expect_substitute("0.1*I + 0.2*I - x*I", "x", "0.3", "0");
    expect_substitute("0.5 + 0.5*x", "x", "1", "1.0");
    expect_substitute("0.1/0.3 - x", "x", "1/3", "0");
    expect_substitute("010x + 0010.50", "x", "0100", "1010.5");
    expect_substitute("x + 1", "x", "0300000000000000000000", "300000000000000000001");
    expect_substitute("x010 + 0.05", "x010", "0.08", "0.13");
    expect_substitute("1.1**x", "x", "5000", "9.19233389907065e+206");
    expect_steps("(-8.0)**(1/3)", "-2.0", 1);
    expect_steps("(1.5 - 9.5)**(2/3)", "4.0", 2);
    expect_steps("(-32)**0.4", "4.0", 1);
    expect_steps("(sqrt(2.25) - 9.5)**(-1/3)", "-0.5", 3);
    expect_steps("sqrt(-4.0)", "2.0*I", 1);
    expect_steps("(-4.0)**(3/2)", "-8.0*I", 1);
    expect_steps("(-3)**2.0", "9.0", 1);
    expect_substitute("x**0.2", "x", "-32", "-2.0");
    expect_substitute("x**0.4", "x", "-32.0", "4.0");
    expect_substitute("sqrt(1/x)", "x", "-1", "I");
    expect_substitute("x**(9**9)", "x", "-1", "-1");
    expect_substitute("x**(9**9)", "x", "y", "y**387420489");

    expect_numeric("1/4", 0.25);
    expect_numeric("2^10", 1024.0);
    expect_numeric("sqrt(2)", 1.4142135623730951);
    expect_numeric("lambertw(1)", 0.5671432904097838);
    expect_numeric_error("", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_numeric_error("2 +", MATHSDK_STATUS_PARSE_ERROR);
    expect_numeric_error("1/0", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_numeric_error("x + 1", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric_error("asin(2)", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric_error("2**100000", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_numeric_error("9**(9**9)", MATHSDK_STATUS_NOT_IMPLEMENTED);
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

    expect_implicit("x**2 + y**2 = 1", "-x/y", "-1/y**3");
    expect_implicit("x**3 + y**3 = 6*x*y", "(-x**2 + 2*y)/(y**2 - 2*x)", "-16*x*y/(y**2 - 2*x)**3");
    expect_implicit("x*y = 1", "-y/x", "2/x**3");
    expect_implicit("x**2 + y**2 = 1", "-y/x", "-1/x**3", "y", "x");
    expect_implicit("x**2/a**2 + y**2/b**2 = 1", "-b**2*x/(a**2*y)", "-b**4/(a**2*y**3)");
    expect_implicit("sin(y) = x", "1/cos(y)", "sin(y)/cos(y)**3");
    expect_implicit("sqrt(x) + sqrt(y) = 1", "-sqrt(y)/sqrt(x)", "1/(2*x**(3/2))");
    expect_implicit("(x + y)**3 = x", "(1 - 3*(x + y)**2)/(3*(x + y)**2)", "-2/(9*(x + y)**5)");
    expect_implicit("0.5*x**2 + 1.2*y**2 = 1", "-5*x/(12*y)", "-25/(72*y**3)");
    expect_implicit("(x - 50)**2 + (y + 80)**2 = 1/4", "(-x + 50)/(y + 80)", "-1/(4*(y + 80)**3)");
    expect_implicit("2x + 3y = 6", "-2/3", "0");
    expect_implicit("y = x**2", "2*x", "2");
    expect_implicit("y = 3", "0", "0");
    expect_implicit("x**2 = y**2", "x/y", "0");
    expect_implicit("cos(x*y) = 0", "-y/x", "2*y/x**2");
    for (const auto *equation : {"x**2 = 1", "x + y - y = 1", "sqrt(8)*y - 2*sqrt(2)*y + x = 1"}) {
        expect_implicit_error(equation, MATHSDK_STATUS_DOMAIN_ERROR);
    }
    for (const auto *equation : {
             "x**2 + y**2 = -1", "x**2 + y**2 = 0", "(x - y)**2 = 0", "(x - 1)*(y**2 + 1) = 0", "floor(y) = x",
             "x*sqrt(-y**2 - 1)/sqrt(-y**2 - 1) = y", "x + y + f(x) - f(x) = 1", "I*y = x",
         }) {
        expect_implicit_error(equation, MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_implicit_error("(x + y)**2 + x**2/a**2 = 0", MATHSDK_STATUS_NOT_IMPLEMENTED, "x", "y", 2);
    for (const auto *equation : {"", "x + y", "x = y = 1", "x < y", "x + y >= 1"}) {
        expect_implicit_error(equation, MATHSDK_STATUS_INVALID_ARGUMENT);
    }
    expect_implicit_error("x + y = 1", MATHSDK_STATUS_INVALID_ARGUMENT, "x", "x");
    expect_implicit_error("x + y = 1", MATHSDK_STATUS_INVALID_ARGUMENT, "x", "2");
    expect_implicit_error("x + y = 1", MATHSDK_STATUS_INVALID_ARGUMENT, "x", "y", 3);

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
             {"x*2^x = 1", "[\"0.641185744504986\"]"},
             {"log(x) + x = 2", "[\"1.55714559899761\"]"},
             {"log(x) = a", "[\"exp(a)\"]"},
         }) {
        expect_solve_exact(equation, expected);
    }
    expect_solve_error("2^x = a", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("log(2*x) - log(x) = log(2)", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_solve_error("4^x = 2^(2*x)", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    for (const auto &[equation, expected] : std::vector<std::pair<const char *, const char *>>{
             {"x**5 - x = 0", "[\"0\",\"1\",\"-1\",\"I\",\"-I\"]"},
             {"2*x**5 = 2*x", "[\"0\",\"1\",\"-1\",\"I\",\"-I\"]"},
             {"x**5 - 15*x**4 + 85*x**3 - 225*x**2 + 274*x - 120 = 0", "[\"1\",\"2\",\"3\",\"4\",\"5\"]"},
             {"x**5 = 0", "[\"0\"]"},
             {"x**2 - 0.2*x + 0.01 = 0", "[\"0.1\"]"},
             {"x**3 = 0.008", "[\"0.2\",\"-0.1 + 0.173205080756888*I\",\"-0.1 - 0.173205080756888*I\"]"},
             {"x**3 - 3.1*x + 1 = 0", "[\"-1.90399855137321\",\"0.334672670657686\",\"1.56932588071553\"]"},
             {"0.75*x**2 = -1.2", "[\"-1.26491106406735*I\",\"1.26491106406735*I\"]"},
             {"0.1*x + 0.2*x - 0.3*x = 1", "[]"},
             {"2.5x**2/x = 0", "[]"},
             {"x**2 - 1000000.5*x + 1 = 0", "[\"9.9999950000125e-07\",\"1000000.499999\"]"},
             {"x**3 - 1000.5*x + 1 = 0", "[\"-31.6311810461511\",\"31.6301815459003\",\"0.000999500250873065\"]"},
             {"2**(2*x) - 0.2*2**x + 0.01 = 0", "[\"-3.32192809488736\"]"},
             {"sqrt(x) = 1.5 - x/1000000", "[\"2.24999325002531\"]"},
             {"log(x) = 0.5*a", "[\"exp(0.5*a)\"]"},
             {"1/2.5x**2 = 10", "[\"0.2\",\"-0.2\"]"},
             {"x**5 - 4*x**4 + 4*x**3 = 0", "[\"0\",\"2\"]"},
             {"x**7 - 2*x**5 = 0", "[\"0\",\"-sqrt(2)\",\"sqrt(2)\"]"},
             {"(x**5 - x)/(x - 1) = 0", "[\"0\",\"-1\",\"I\",\"-I\"]"},
             {"x**6 + 3*x**5 = 3*x**5 + 64",
              "[\"2\",\"-2\",\"1 + I*sqrt(3)\",\"-1 + I*sqrt(3)\",\"-1 - I*sqrt(3)\",\"1 - I*sqrt(3)\"]"},
             {"x**6 + x**5 + 3*x**4 + 2*x**3 + 3*x**2 + x + 1 = 0",
              "[\"-I\",\"I\",\"-1/2 - 1/2*I*sqrt(3)\",\"-1/2 + 1/2*I*sqrt(3)\"]"},
         }) {
        expect_solve_exact(equation, expected);
    }
    for (const char *equation : {
             "x**5 - x - 1 = 0", "(x - 1)*(x**5 - x - 1) = 0", "x**7 - x**3 - x**2 = 0", "x**65 - x = 0", "x**(9**9) = 2",
         }) {
        expect_solve_error(equation, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
        expect_trace_error(std::string("solve ") + equation, [equation](char **r, char **s, char **e) {
            return math_sdk_solve_steps(equation, "x", r, s, e);
        }, MATHSDK_STATUS_NOT_IMPLEMENTED);
    }

    for (const auto &[equation, expected] : std::vector<std::pair<const char *, const char *>>{
             {"sqrt(x) = 3", "[\"9\"]"},
             {"sqrt(x) = -3", "[]"},
             {"sqrt(x) + x = 1", "[\"3/2 + (-1/2)*sqrt(5)\"]"},
             {"sqrt(x + 7) = x - 5", "[\"9\"]"},
             {"sqrt(x + 1) + sqrt(x) = 3", "[\"16/9\"]"},
             {"sqrt(2*x + 3) - sqrt(x + 1) = 1", "[\"-1\",\"3\"]"},
             {"sqrt(x + 5) + sqrt(x) = 1", "[]"},
             {"sqrt(x^2 - 9) = 4", "[\"-5\",\"5\"]"},
             {"sqrt(x + sqrt(x)) = 2", "[\"9/2 + (-1/2)*sqrt(17)\"]"},
             {"x - 5*sqrt(x) + 6 = 0", "[\"4\",\"9\"]"},
             {"x*sqrt(x - 1) = 0", "[\"1\"]"},
             {"(x + 1)*sqrt(x) = 0", "[\"0\"]"},
             {"1/sqrt(x) = 2", "[\"1/4\"]"},
             {"sqrt(x) = sqrt(-x)", "[\"0\"]"},
             // Both sides are negative, so it is not sqrt(x)/sqrt(x + 1).
             {"sqrt(x/(x + 1)) = 2", "[\"-4/3\"]"},
             {"x^(1/3) = -2", "[\"-8\"]"},
             {"x^(2/3) = 4", "[\"-8\",\"8\"]"},
             {"x^(2/3) - x^(1/3) - 6 = 0", "[\"-8\",\"27\"]"},
             {"(x + 1)^(1/3) + (x - 1)^(1/3) = 0", "[\"0\"]"},
             {"x^(2/3) + x = 1", "[\"0.430159709001947\"]"},
             {"x^3 + sqrt(x) = 2", "[\"1\"]"},
             {"abs(x) = 3", "[\"-3\",\"3\"]"},
             {"abs(x) = -3", "[]"},
             {"abs(x - 1) = 2*x", "[\"1/3\"]"},
             {"abs(2*x - 3) = abs(x + 1)", "[\"2/3\",\"4\"]"},
             {"abs(x) + abs(x - 2) = 4", "[\"-1\",\"3\"]"},
             {"abs(x) + abs(x - 2) = -2", "[]"},
             {"x^2 - 3*abs(x) + 2 = 0", "[\"-2\",\"-1\",\"1\",\"2\"]"},
             {"x*abs(x) = 4", "[\"2\"]"},
             {"sqrt(x^2) = 3", "[\"-3\",\"3\"]"},
             {"log(abs(x)) = 2", "[\"-exp(2)\",\"exp(2)\"]"},
             {"abs(log(x)) = 400", "[\"exp(-400)\",\"exp(400)\"]"},
             {"exp(sqrt(x)) = 2", "[\"log(2)**2\"]"},
             {"log(x)^2 = 1", "[\"exp(-1)\",\"E\"]"},
             {"log(x) = -800", "[\"exp(-800)\"]"},
             {"2^x = 3^x", "[\"0\"]"},
             {"2^(3*x) = 2^(3 - 2*x)", "[\"3/5\"]"},
             {"10^(2*x) = 10^(4 - 4*x)", "[\"2/3\"]"},
             {"2^(6*x) - 5*2^x = 0", "[\"(1/5)*log(5)/log(2)\"]"},
             // log(4) - 2*log(2) and sqrt(8) - 2*sqrt(2) are 0.
             {"4^x = 2^(2*x + 1)", "[]"},
             {"sqrt(8)*x = 2*sqrt(2)*x + 1", "[]"},
             {"log(sqrt(8)*x) = log(2*sqrt(2)*x + 1)", "[]"},
             {"sqrt(3 + 2*sqrt(2))*x + sqrt(x) = (1 + sqrt(2))*x + 2", "[\"4\"]"},
             {"2^(x + 4) = 4^(2*x - 3)", "[\"10/3\"]"},
             {"4^x = 32*2^(-x)", "[\"5/3\"]"},
             {"(x - 3)*((1/2)^x - 4) = 0", "[\"-2\",\"3\"]"},
             {"sqrt(x) = 1.5", "[\"2.25\"]"},
             {"sqrt(x + 1.5) = x", "[\"1.8228756555323\"]"},
             // SymEngine cancels these roots and denominators while parsing.
             {"sqrt(x)^2 = -4", "[]"},
             {"sqrt(x)^2 = 4", "[\"4\"]"},
             {"x + log(x, 2) - log(x, 2) = -1", "[]"},
             {"x + tan(x) - tan(x) = pi/2", "[]"},
             {"x + tan(x) - tan(x) = pi", "[\"pi\"]"},
             {"x + x^pi - x^pi = -2", "[]"},
             {"x + x^x - x^x = -1/2", "[]"},
             {"x + x^a - x^a = 3", "[\"3\"]"},
             {"log(x) - log(x) + x = -1", "[]"},
             {"x*(2^x - 1)/x = 0", "[]"},
             {"2^x*(2^x - 1)/(2^x - 1) = 1", "[]"},
             {"(x + 1)*log(x + 2)/(x + 1) = 0", "[]"},
             {"(x - 4)*sqrt(x)/(x - 4) = 2", "[]"},
             {"2^x*(2^x - 3)/(2^x - 3) = 3", "[]"},
             // The rounding of the root is not small once its sixth root is taken.
             {"sqrt((-x - 2)^(1/3)) = sqrt(-x - 1) + 4*x + 7", "[\"-2\"]"},
             {"(x^2 - 5)^(1/6) = 0", "[\"-sqrt(5)\",\"sqrt(5)\"]"},
             {"(x^2 - 5)^(1/8) = 0", "[\"-sqrt(5)\",\"sqrt(5)\"]"},
             {"(x - 1)^2*sqrt((x^2 + 1)^2) = -(x - 1)^2*(x^2 + 1)", "[\"1\"]"},
             {"abs(x)^(1/2) = (x - 2 - (x + 1))^(2/3)", "[\"-4.32674871092223\",\"4.32674871092223\"]"},
             // The absolute value of what is in the root is not another power of it.
             {"sqrt(x + 1) + abs(x + 1) = 2", "[\"0\"]"},
             {"x*abs(x) + sqrt(x) = 2", "[\"1\"]"},
             {"abs(x - a) = 3", "[\"a - 3\",\"a + 3\"]"},
             {"sqrt(x) + sin(x) = 1", "[\"0.387286068205564\"]"},
             {"sqrt(x) = log(x) + 1", "[\"1\",\"12.3402023625439\"]"},
             {"cos(x) = x", "[\"0.739085133215161\"]"},
             {"x^2 = 2^x", "[\"-0.766664695962123\",\"2\",\"4\"]"},
             {"exp(x) = x + 1", "[\"0\"]"},
             {"exp(x) = x", "[]"},
             {"abs(x) + cos(x) = 2", "[\"-2.9882689255905\",\"2.9882689255905\"]"},
         }) {
        expect_solve_exact(equation, expected);
    }
    for (const char *equation : {
             "9^(x + 1) = 3^(2*x + 2)", "sqrt(8)*x = 2*sqrt(2)*x", "sqrt(8)*sqrt(x) = 2*sqrt(2)*sqrt(x)", "abs(x) = x", "abs(x) + abs(x - 2) = 2", "sqrt((x - 1)^2) = 1 - x",
             "sqrt(x) = a", "sqrt(x) = I", "sqrt(x)*sin(x) = 0", "abs(x) + sin(x) = x",
         }) {
        expect_solve_error(equation, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }

    expect_parametric("sqrt(x) = a", parametric_json({{"a**2", {"a >= 0"}}}));
    expect_parametric("sqrt(x) = -a", parametric_json({{"a**2", {"a <= 0"}}}));
    expect_parametric("sqrt(x) = a^2 + 1", parametric_json({{"a**4 + 2*a**2 + 1", {}}}));
    expect_parametric("sqrt(x) = -a^2", parametric_json({{"0", {"a = 0"}}}));
    expect_parametric("sqrt(x) = -a^2 - 1", "[]");
    expect_parametric("sqrt(x) = 0.5*a", parametric_json({{"(1/4)*a**2", {"a >= 0"}}}));
    expect_parametric("sqrt(x) = 3", parametric_json({{"9", {}}}));
    expect_parametric("log(x) + log(x + a) = log(0.2)", parametric_json({{"(-1/2)*a + (1/10)*sqrt(25*a**2 + 20)", {}}}));
    expect_parametric("log(x) = log(0.2) + a", parametric_json({{"(1/5)*exp(a)", {}}}));
    expect_parametric("exp(x) = a*exp(0.2)", parametric_json({{"log(a*exp(1/5))", {"a > 0"}}}));
    expect_parametric("a*x = sin(0.2)", parametric_json({{"sin(1/5)/a", {"a != 0"}}}));
    expect_parametric("a*x = 2**0.5", parametric_json({{"sqrt(2)/a", {"a != 0"}}}));
    expect_parametric("x^2 + 2*x + a = 1", parametric_json({{"-1 + sqrt(-a + 2)", {"a <= 2"}}, {"-1 - sqrt(-a + 2)", {"a <= 2"}}}));
    expect_parametric("x + y = 3", parametric_json({{"-y + 3", {}}}));
    expect_parametric("a*x = b", parametric_json({{"b/a", {"a != 0"}}, {"x", {"a = 0", "b = 0"}}}));
    expect_parametric("a*x = 1", parametric_json({{"a**(-1)", {"a != 0"}}}));
    expect_parametric("a*x^2 + b*x + c = 0", parametric_json({{"(1/2)*(-b + sqrt(-4*a*c + b**2))/a", {"a != 0", "-4*a*c + b**2 >= 0"}}, {"(1/2)*(-b - sqrt(-4*a*c + b**2))/a", {"a != 0", "-4*a*c + b**2 >= 0"}}, {"-c/b", {"a = 0", "b != 0"}}, {"x", {"a = 0", "b = 0", "c = 0"}}}));
    expect_parametric("a*x^2 + 2*a*x + 2*a = 0", parametric_json({{"x", {"a = 0"}}}));
    expect_parametric("(x^2 - a^2)/(x - a) = 0", parametric_json({{"-a", {"a != 0"}}}));
    expect_parametric("sqrt(x + a) = x", parametric_json({{"1/2 + (-1/2)*sqrt(4*a + 1)", {"a >= -1/4", "a <= 0"}}, {"1/2 + (1/2)*sqrt(4*a + 1)", {"a >= -1/4"}}}));
    expect_parametric("sqrt(x + a) + sqrt(x) = 2", parametric_json({{"(1/16)*a**2 + (-1/2)*a + 1", {"a >= -4", "a <= 4"}}}));
    expect_parametric("sqrt(x - a) = sqrt(x)", parametric_json({{"x", {"a = 0", "x >= 0"}}}));
    expect_parametric("sqrt(x/a) = 2", parametric_json({{"4*a", {"a != 0"}}}));
    expect_parametric("x^(2/3) = a", parametric_json({{"a**(3/2)", {"a >= 0"}}, {"-a**(3/2)", {"a >= 0"}}}));
    expect_parametric("(x - a)^3 = b", parametric_json({{"a + b**(1/3)", {}}}));
    expect_parametric("abs(x - a) = b", parametric_json({{"a - b", {"b >= 0"}}, {"a + b", {"b >= 0"}}}));
    expect_parametric("abs(x) = x + a", parametric_json({{"(-1/2)*a", {"a >= 0"}}, {"x", {"a = 0", "x >= 0"}}}));
    expect_parametric("abs(x - a) + abs(x) = 4", parametric_json({{"(1/2)*a - 2", {"a >= -4", "a <= 4"}}, {"(1/2)*a + 2", {"a >= -4", "a <= 4"}}, {"x", {"a = 4", "x >= 0", "x <= 4"}}, {"x", {"a = -4", "x >= -4", "x <= 0"}}}));
    expect_parametric("abs(a*x)*abs(x + 2) = 2*a", parametric_json({{"-1 + sqrt(3)", {"a > 0"}}, {"-1 - sqrt(3)", {"a > 0"}}, {"x", {"a = 0"}}}));
    expect_parametric("2^x = a", parametric_json({{"log(a)/log(2)", {"a > 0"}}}));
    expect_parametric("a^x = 2", parametric_json({{"log(2)/log(a)", {"a > 0", "a != 1"}}}));
    expect_parametric("a^x = b", parametric_json({{"log(b)/log(a)", {"a > 0", "a != 1", "b > 0"}}, {"x", {"a = 1", "b = 1"}}}));
    expect_parametric("2^x = a*3^x", parametric_json({{"log(a)/(log(2) - log(3))", {"a > 0"}}}));
    expect_parametric("exp(2*x) + a*exp(x) + 1 = 0", parametric_json({{"log((-1/2)*a + (1/2)*sqrt(a**2 - 4))", {"a <= -2"}}, {"log((-1/2)*a + (-1/2)*sqrt(a**2 - 4))", {"a <= -2"}}}));
    expect_parametric("log(x) = a", parametric_json({{"exp(a)", {}}}));
    expect_parametric("log(x - a) + log(x) = 0", parametric_json({{"(1/2)*a + (1/2)*sqrt(a**2 + 4)", {}}}));
    expect_parametric("sqrt(b*x + 1) + abs(b*x + 1) = a", parametric_json({
        {"(1/2)*(-1 + 2*a - sqrt(4*a + 1))/b", {"a >= 0", "b != 0"}}, {"x", {"a = 2", "b = 0"}},
    }));
    // The common factor sqrt(2*x + 1) would leave sqrt(x + 1/2)/sqrt(2*x + 1) forever.
    expect_parametric("sqrt(x + 1/2) = -sqrt(2)/2*sqrt(2*x + 1)", parametric_json({{"-1/2", {}}}));
    expect_parametric("sqrt(x + 1/2) = sqrt(2)/2*sqrt(2*x + 1)", parametric_json({{"x", {"x >= -1/2"}}}));
    // sqrt((a - 1)*x + 1/a) is not sqrt(a*(a - 1)*x + 1)/sqrt(a) for a < 0.
    expect_parametric("sqrt((a - 1)*x + 1/a)/(2 - x) = 1", parametric_json({
        {"(-1/2)*(-3*a - a**2 + sqrt(a**4 + 6*a**3 - 7*a**2 + 4*a))/a", {"-a + a**2 - sqrt(a**4 + 6*a**3 - 7*a**2 + 4*a) != 0", "a**4 + 6*a**3 - 7*a**2 + 4*a >= 0"}},
        {"(-1/2)*(-3*a - a**2 - sqrt(a**4 + 6*a**3 - 7*a**2 + 4*a))/a", {"-a + a**2 + sqrt(a**4 + 6*a**3 - 7*a**2 + 4*a) != 0", "-a*sqrt(a**4 + 6*a**3 - 7*a**2 + 4*a) + a**2 - a**3 >= 0", "a**4 + 6*a**3 - 7*a**2 + 4*a >= 0"}},
    }));

    expect_parametric("sin(x) = a", parametric_json({{"asin(a)", {"a >= -1", "a <= 1"}, "2*pi"}, {"pi - asin(a)", {"a >= -1", "a <= 1"}, "2*pi"}}));
    expect_parametric("sin(x)^2 = a", parametric_json({{"asin(sqrt(a))", {"a >= 0", "a <= 1"}, "pi"}, {"-asin(sqrt(a))", {"a >= 0", "a <= 1"}, "pi"}}));
    expect_parametric("sin(x)^2 = a^2 + 2", "[]");
    expect_parametric("cot(x) = a", parametric_json({{"(1/2)*pi - atan(a)", {}, "pi"}}));
    expect_parametric("sin(a*x) = 1", parametric_json({{"(1/2)*pi/a", {"a != 0"}, "2*pi/a"}}));
    expect_parametric("sin(x) = a*cos(x)", parametric_json({{"atan(a)", {}, "pi"}}));
    expect_parametric("a^2*sin(x) + cos(x) = 0", parametric_json({{"-atan(a**(-2))", {"a != 0"}, "pi"}, {"(1/2)*pi", {"a = 0"}, "pi"}}));
    expect_parametric("sin(x + a) = cos(x)", parametric_json({{"(-1/2)*a + (1/4)*pi", {}, "pi"}, {"x", {"-1 + sin(a) = 0"}}}));
    expect_parametric("tan(x)*(sin(x) - a) = 0", parametric_json({
        {"0", {}, "pi"}, {"asin(a)", {"a > -1", "a < 1"}, "2*pi"}, {"pi - asin(a)", {"a > -1", "a < 1"}, "2*pi"},
    }));

    expect_parametric("x^3 - 3*x = a", parametric_json({
        {"-((-1/2)*a + sqrt((1/4)*a**2 - 1))**(1/3) + ((1/2)*a + sqrt((1/4)*a**2 - 1))**(1/3)", {"a**2 - 4 > 0"}},
        {"2*cos((1/3)*acos((1/2)*a))", {"a >= -2", "a <= 2"}},
        {"-2*cos((1/3)*pi + (1/3)*acos((1/2)*a))", {"a >= -2", "a <= 2"}},
        {"-2*sin((1/6)*pi + (1/3)*acos((1/2)*a))", {"a >= -2", "a <= 2"}},
    }));
    expect_parametric("x^3 - (a + b)*x^2 + a*b*x = 0", parametric_json({{"0", {}}, {"a", {}}, {"b", {}}}));
    expect_parametric("x^3 - a*x^2 - x + a = 0", parametric_json({{"1", {}}, {"-1", {}}, {"a", {}}}));
    // A cube root of a negative number was not a real one here.
    expect_parametric("exp(x)^3 - 3*exp(x) = 3", parametric_json({{"log((3/2 + (-1/2)*sqrt(5))**(1/3) + (3/2 + (1/2)*sqrt(5))**(1/3))", {}}}));

    expect_parametric("x*exp(x) = a", parametric_json({{"lambertw(a)", {"a >= -exp(-1)"}}, {"lambertw(a, -1)", {"a >= -exp(-1)", "a < 0"}}}));
    expect_parametric("x*exp(x) = -1", "[]");
    expect_parametric("x*2^x = 8", parametric_json({{"2", {}}}));
    expect_parametric("x + log(x) = a", parametric_json({{"lambertw(exp(a))", {}}}));
    expect_parametric("x*log(x) = a", parametric_json({{"exp(lambertw(a))", {"a >= -exp(-1)"}}, {"exp(lambertw(a, -1))", {"a >= -exp(-1)", "a < 0"}}}));
    expect_parametric("x^2*exp(x) = a", parametric_json({
        {"2*lambertw((1/2)*sqrt(a))", {"a >= 0"}},
        {"2*lambertw((-1/2)*sqrt(a))", {"a >= 0", "a <= 4*exp(-2)"}},
        {"2*lambertw((-1/2)*sqrt(a), -1)", {"a > 0", "a <= 4*exp(-2)"}},
    }));
    expect_parametric("x*exp(a*x) = 1", parametric_json({
        {"lambertw(a)/a", {"a >= -exp(-1)", "a != 0"}}, {"lambertw(a, -1)/a", {"a >= -exp(-1)", "a < 0"}}, {"1", {"a = 0"}},
    }));
    expect_parametric("log(x + 1) = a*x", parametric_json({
        {"0", {}}, {"-1 - lambertw(-a*exp(-a))/a", {"a > 1"}}, {"-1 - lambertw(-a*exp(-a), -1)/a", {"a > 0", "a < 1"}},
    }));
    expect_parametric("(x + 1)*3^(x + 1) = (a - 1)*(x + 1)", parametric_json({{"-1", {}}, {"log((1/3)*a - 1/3)/log(3)", {"a > 1"}}}));
    expect_parametric("x*3^(x + 1) = 3^(x + 1)", parametric_json({{"1", {}}}));

    const char *m_of_a = "-(-1/2 + sqrt((64/27)*a**3 + 1/4))**(1/3) + (1/2 + sqrt((64/27)*a**3 + 1/4))**(1/3)";
    expect_parametric("x^4 - x = a", parametric_json({
        {"(1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*m**(-1/2))", {"a > (-3/8)*2**(1/3)"}, nullptr, m_of_a},
        {"(1/2)*sqrt(m) + (-1/2)*sqrt(-m + 2*m**(-1/2))", {"a > (-3/8)*2**(1/3)"}, nullptr, m_of_a},
        {"(1/2)*2**(1/3)", {"a = (-3/8)*2**(1/3)"}},
    }));
    // The root is 0 for a = 0, which has no logarithm.
    expect_parametric("exp(4*x) + exp(x) = a^2", parametric_json({
        {"log((-1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*m**(-1/2)))", {"a != 0"}, nullptr,
         "-(-1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3) + (1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3)"},
    }));
    expect_parametric("x^4 + a*x = 3", parametric_json({
        {"(-1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*a/sqrt(m))", {"a > 0"}, nullptr,
         "-((-1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3) + ((1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3)"},
        {"(-1/2)*sqrt(m) + (-1/2)*sqrt(-m + 2*a/sqrt(m))", {"a > 0"}, nullptr,
         "-((-1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3) + ((1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3)"},
        {"(1/2)*sqrt(m) + (1/2)*sqrt(-m - 2*a/sqrt(m))", {"a < 0"}, nullptr,
         "-((-1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3) + ((1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3)"},
        {"(1/2)*sqrt(m) + (-1/2)*sqrt(-m - 2*a/sqrt(m))", {"a < 0"}, nullptr,
         "-((-1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3) + ((1/2)*a**2 + sqrt((1/4)*a**4 + 64))**(1/3)"},
        {"3**(1/4)", {"a = 0"}},
        {"-3**(1/4)", {"a = 0"}},
    }));
    expect_parametric("(x^2 + a*x + 1)*(x^2 - a*x + 3) = 0", parametric_json({
        {"(1/2)*a + (1/2)*sqrt(a**2 - 12)", {"a**2 - 12 >= 0"}}, {"(1/2)*a + (-1/2)*sqrt(a**2 - 12)", {"a**2 - 12 >= 0"}},
        {"(-1/2)*a + (1/2)*sqrt(a**2 - 4)", {"a**2 - 4 >= 0"}}, {"(-1/2)*a + (-1/2)*sqrt(a**2 - 4)", {"a**2 - 4 >= 0"}},
    }));
    expect_parametric("(a*x + 1)^3*(x + 2) = 0", parametric_json({{"-2", {}}, {"-1/a", {"a != 0"}}}));
    // The letters may have the names of the unknowns that the steps bring in.
    expect_parametric("x^2 = t", parametric_json({{"sqrt(t)", {"t >= 0"}}, {"-sqrt(t)", {"t >= 0"}}}));
    expect_parametric("x^4 + t*x^2 = 1", parametric_json({{"sqrt((-1/2)*t + (1/2)*sqrt(t**2 + 4))", {}}, {"-sqrt((-1/2)*t + (1/2)*sqrt(t**2 + 4))", {}}}));
    expect_parametric("sin(x)^2 = t", parametric_json({{"asin(sqrt(t))", {"t >= 0", "t <= 1"}, "pi"}, {"-asin(sqrt(t))", {"t >= 0", "t <= 1"}, "pi"}}));

    for (const char *equation : {"sqrt(x) + sin(x) = a", "x^5 - x = a", "(x - a)*exp(x) = 3*(x + 1)", "sin(2*x) = b*cos(x + a)"}) {
        expect_parametric_error(equation, MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_parametric_error("sqrt(x) = = a", MATHSDK_STATUS_PARSE_ERROR);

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
    expect_inequality("x^5 - 3*x > 0", intervals_json({{"-3**(1/4)", "0", false, false}, {"3**(1/4)", "oo", false, false}}));
    expect_inequality("abs(x - 1) < 3", intervals_json({{"-2", "4", false, false}}));
    expect_inequality("abs(2*x + 3) >= 5", intervals_json({{"-oo", "-4", false, true}, {"1", "oo", true, false}}));
    expect_inequality("abs(x - 1) < -2", "[]");
    expect_inequality("abs(x^2 - 4) <= 3*x", intervals_json({{"1", "4", true, true}}));
    expect_inequality("abs(x - 1)/(x + 2) < 1", intervals_json({{"-oo", "-2", false, false}, {"-1/2", "oo", false, false}}));
    expect_inequality("abs(x) - abs(x) < 1", intervals_json({{"-oo", "oo", false, false}}));
    expect_inequality("abs(x) > x", intervals_json({{"-oo", "0", false, false}}));
    expect_inequality("abs(x) >= x", intervals_json({{"-oo", "oo", false, false}}));
    expect_inequality("abs(x - 1) + abs(x - 3) <= 2", intervals_json({{"1", "3", true, true}}));
    expect_inequality("sqrt(x) < 2", intervals_json({{"0", "4", true, false}}));
    expect_inequality("sqrt(x) > 1", intervals_json({{"1", "oo", false, false}}));
    expect_inequality("sqrt(x) > -3", intervals_json({{"0", "oo", true, false}}));
    expect_inequality("sqrt(x) <= 1.5", intervals_json({{"0", "2.25", true, true}}));
    expect_inequality("sqrt(x + 7) < x - 5", intervals_json({{"9", "oo", false, false}}));
    expect_inequality("sqrt(x^2 - 4) < 3", intervals_json({{"-sqrt(13)", "-2", false, true}, {"2", "sqrt(13)", true, false}}));
    expect_inequality("sqrt(x - 1) > sqrt(5 - x)", intervals_json({{"3", "5", false, true}}));
    expect_inequality("1/sqrt(x) > 2", intervals_json({{"0", "1/4", false, false}}));
    expect_inequality("sqrt(x)^2 < 4", intervals_json({{"0", "4", true, false}}));
    expect_inequality("sqrt(-x^2 - 1) < 5", "[]");
    expect_inequality("sqrt(x^3 - x^2) >= 0", intervals_json({{"0", "0", true, true}, {"1", "oo", true, false}}));
    expect_inequality("sqrt(abs(x^2 + x - 5)/(2*x - 6)) >= 1", intervals_json({{"3", "oo", false, false}}));
    expect_inequality("5/sqrt(sqrt(x^2 + x - 9)/(-x - 2)) > 4", intervals_json({{"-oo", "-1/2 + (-1/2)*sqrt(37)", false, false}}));
    expect_inequality("sqrt(x^2 - 2*x + 1) > x - 1", intervals_json({{"-oo", "1", false, false}}));
    expect_inequality("sqrt(18)*x <= 3*sqrt(2)*x", intervals_json({{"-oo", "oo", false, false}}));
    expect_inequality("sqrt(18)*x < 3*sqrt(2)*x", "[]");
    expect_inequality("x**2 - 0.2*x + 0.01 <= 0", intervals_json({{"0.1", "0.1", true, true}}));
    expect_inequality("x**3 > 0.008", intervals_json({{"0.2", "oo", false, false}}));
    expect_inequality("sqrt(x)*1000001 < x + 1000000", intervals_json({{"0", "1", true, false}, {"1000000000000", "oo", false, false}}));
    expect_inequality("x**2 < 10**20", intervals_json({{"-10000000000", "10000000000", false, false}}));
    expect_inequality("x**2 - 2*10**9*x + 10**18 - 1 < 0", intervals_json({{"999999999", "1000000001", false, false}}));
    expect_inequality("x/(sqrt(18)*x - 3*sqrt(2)*x + 2) > 0", intervals_json({{"0", "oo", false, false}}));
    expect_inequality_error("1/(sqrt(18)*x - 3*sqrt(2)*x) > 0", "x", MATHSDK_STATUS_DIVISION_BY_ZERO);
    expect_inequality("sqrt(abs(x) - 2) >= 1", intervals_json({{"-oo", "-3", false, true}, {"3", "oo", true, false}}));
    expect_inequality("x^(1/3) < -2", intervals_json({{"-oo", "-8", false, false}}));
    expect_inequality("sqrt(x^5 - x - 1) < 2", intervals_json({{"1.16730397826142", "1.45190287145171", true, false}}));
    for (const auto *invalid : {"x = 1", "x == 1", "x != 1", "1 < x < 3", "x <> 1", "x =< 1", "x", ""}) {
        expect_inequality_error(invalid, "x", MATHSDK_STATUS_INVALID_ARGUMENT);
    }
    expect_inequality_error("x > 1", "2", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_inequality_error("x^2 >", "x", MATHSDK_STATUS_PARSE_ERROR);
    for (const auto *unsupported : {"x - a > 0", "abs(x) < a", "sin(x) > 0", "abs(sin(x)) < 1", "x**x > 1", "sqrt(x) < sqrt(-1)", "x^3 - 3*x + 1 > 0"}) {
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
        families_json({{"0", "(2/3)*pi"}})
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
    expect_trigonometric(
        "sin(2*x) = cos(x)",
        families_json({{"(1/6)*pi", two_pi}, {"(1/2)*pi", "pi"}, {"(5/6)*pi", two_pi}})
    );
    expect_trigonometric(
        "sin(2*x) = sin(x)",
        families_json({{"0", "pi"}, {"(1/3)*pi", two_pi}, {"(5/3)*pi", two_pi}})
    );
    expect_trigonometric("cos(2*x) = cos(x)", families_json({{"0", "(2/3)*pi"}}));
    expect_trigonometric("cos(4*x) = cos(3*x)", families_json({{"0", "(2/7)*pi"}}));
    expect_trigonometric("cos(5*x) = cos(x)", families_json({{"0", "(1/3)*pi"}, {"(1/2)*pi", "pi"}}));
    expect_trigonometric("sin(3*x) = cos(x)", families_json({{"(1/8)*pi", "(1/2)*pi"}, {"(1/4)*pi", "pi"}}));
    expect_trigonometric(
        "sin(x) + cos(x) + sin(x)*cos(x) = 1",
        families_json({{"0", two_pi}, {"(1/2)*pi", two_pi}})
    );
    expect_trigonometric("sin(x)^3 + cos(x)^3 = 1", families_json({{"0", two_pi}, {"(1/2)*pi", two_pi}}));
    expect_trigonometric(
        "sin(x) + sin(x)*cos(x) = 1 + cos(x)",
        families_json({{"(1/2)*pi", two_pi}, {"pi", two_pi}})
    );
    expect_trigonometric("sin(x)^3 = cos(x)", families_json({{"0.972029621539945", "pi"}}));
    expect_trigonometric("sin(x)^3 + sin(x) = 1", families_json({{"0.750942130529291", two_pi}, {"2.3906505230605", two_pi}}));
    expect_trigonometric("sin(x) + cos(x) + tan(x) = 1", families_json({{"0", two_pi}, {"4.3045698586786", two_pi}}));
    expect_trigonometric("sin(2*x) - cos(x) + 1 = 0", families_json({{"0", two_pi}, {"5.06762364144188", two_pi}}));
    expect_trigonometric(
        "4*sin(x)^3 - 3*sin(x) = 1/2",
        families_json({{"(7/18)*pi", "(2/3)*pi"}, {"(11/18)*pi", "(2/3)*pi"}})
    );
    expect_trigonometric(
        "2*sin(2*x) + sqrt(2)*cos(x) = -1",
        families_json({
            {"1.75904792742275", two_pi},
            {"3.24400811782716", two_pi},
            {"5.20712007891692", two_pi},
            {"(7/4)*pi", two_pi},
        })
    );
    expect_trigonometric(
        "sin(x)*cos(x) + cos(x) + 2*sin(x) = -1",
        families_json({{"pi", two_pi}, {"5.59012178672341", two_pi}})
    );
    expect_trigonometric(
        "sin(x) = sin(x/2)",
        families_json({{"0", two_pi}, {"(2/3)*pi", "4*pi"}, {"(10/3)*pi", "4*pi"}})
    );
    expect_trigonometric("sin(3*x) = sin(x)", families_json({{"0", "pi"}, {"(1/4)*pi", "(1/2)*pi"}}));
    expect_trigonometric("sin(2*x) = 2*sin(x)^2", families_json({{"0", "pi"}, {"(1/4)*pi", "pi"}}));
    expect_trigonometric("sin(x) = cos(x)", families_json({{"(1/4)*pi", "pi"}}));
    expect_trigonometric("sqrt(3)*sin(x) + cos(x) = 0", families_json({{"(5/6)*pi", "pi"}}));
    expect_trigonometric("sin(x)*cos(x) = 0", families_json({{"0", "(1/2)*pi"}}));
    expect_trigonometric("sin(x) + cos(x) = 1", families_json({{"0", two_pi}, {"(1/2)*pi", two_pi}}));
    expect_trigonometric("1 + cos(x) = cos(x) + sin(x)", families_json({{"(1/2)*pi", two_pi}}));
    expect_trigonometric("abs(1 + cos(x)) = cos(x) + sin(x)", families_json({{"(1/2)*pi", two_pi}}));
    expect_trigonometric("sin(x) = 1 + cos(x)", families_json({{"(1/2)*pi", two_pi}, {"pi", two_pi}}));
    expect_trigonometric("cos(x) - sin(x) = 1", families_json({{"0", two_pi}, {"(3/2)*pi", two_pi}}));
    expect_trigonometric("sin(2*x) + cos(2*x) = 1", families_json({{"0", "pi"}, {"(1/4)*pi", "pi"}}));
    expect_trigonometric("sin(x) + cos(x) = 2", "[]");
    expect_trigonometric("2*sin(x) + 2*cos(x) = 2*sqrt(2)", families_json({{"(1/4)*pi", two_pi}}));
    expect_trigonometric("sqrt(8)*sin(x) = 2*sqrt(2)", families_json({{"(1/2)*pi", two_pi}}));
    expect_trigonometric(
        "sqrt(12)*sin(x)^2 + 2*sin(x)*cos(x) = 2*sqrt(3)",
        families_json({{"(1/3)*pi", "pi"}, {"(1/2)*pi", "pi"}})
    );
    expect_trigonometric("3*sin(x) + 4*cos(x) = 5", families_json({{"(1/2)*pi - atan(4/3)", two_pi}}));
    const auto twelfths = families_json({{"(1/12)*pi", "pi"}, {"(5/12)*pi", "pi"}});
    expect_trigonometric("2*sin(x)*cos(x) = 1/2", twelfths);
    expect_trigonometric("1/(sin(x)*cos(x)) = 4", twelfths);
    expect_trigonometric("tan(x) + cos(x)/sin(x) = 4", twelfths);
    expect_trigonometric("sin(x)*cos(x) = 1", "[]");
    expect_trigonometric("(sin(x) + cos(x))^2 = 1", families_json({{"0", "(1/2)*pi"}}));
    expect_trigonometric("sin(x)^2 + sin(x)*cos(x) = 1", families_json({{"(1/4)*pi", "pi"}, {"(1/2)*pi", "pi"}}));
    expect_trigonometric(
        "sin(x)^2 - 3*sin(x)*cos(x) + 2*cos(x)^2 = 0",
        families_json({{"(1/4)*pi", "pi"}, {"atan(2)", "pi"}})
    );
    // The denominator repeats every 2*pi and sin(2*x) every pi.
    expect_trigonometric(
        "(sin(x)*cos(x) - 1/2)/(sin(x) - sqrt(2)/2) = 0",
        families_json({{"(5/4)*pi", two_pi}})
    );
    expect_trigonometric("sin(2*x) = 2*sin(x)*cos(x) + 1", "[]");
    const std::pair<const char *, const char *> not_named{"pi - asin((1/5)*sqrt(5)) - atan(1/2)", two_pi};
    expect_trigonometric("2*sin(x) + cos(x) = 1", families_json({{"0", two_pi}, not_named}));
    expect_trigonometric("(2*sin(x) + cos(x) - 1)/sin(x) = 0", families_json({not_named}));
    expect_trigonometric(
        "tan(x) = 2*sin(x)",
        families_json({{"0", "pi"}, {"(1/3)*pi", two_pi}, {"(5/3)*pi", two_pi}})
    );
    expect_trigonometric("tan(x) = sin(2*x)", families_json({{"0", "pi"}, {"(1/4)*pi", "(1/2)*pi"}}));
    expect_trigonometric("tan(2*x) = tan(x)", families_json({{"0", "pi"}}));
    expect_trigonometric("tan(x) = 1/cos(x)", "[]");
    expect_trigonometric("1/cos(x) = 1 + tan(x)", families_json({{"0", two_pi}}));
    expect_trigonometric("sin(2*x)/(1 + cos(x)) = sin(x)", families_json({{"0", two_pi}}));
    expect_trigonometric("sin(2*x)*cos(x)^(-1) = 0", families_json({{"0", "pi"}}));
    expect_trigonometric("tan(x)*cos(x) = 0", families_json({{"0", "pi"}}));
    expect_trigonometric(
        "sin(3*x)*cos(2*x) = 0",
        families_json({{"0", "(1/3)*pi"}, {"(1/4)*pi", "(1/2)*pi"}})
    );
    expect_trigonometric("sin(x)^2/sin(x) = 0", "[]");
    expect_trigonometric("sin(x) = 2", "[]");
    const auto start_and_quarter = families_json({{"0", two_pi}, {"(1/2)*pi", two_pi}});
    const auto sixths = families_json({{"(1/6)*pi", "pi"}, {"(5/6)*pi", "pi"}});
    expect_trigonometric("sqrt(sin(x)) + cos(x) = 1", start_and_quarter);
    expect_trigonometric("sin(x)^(1/4) + cos(x) = 1", start_and_quarter);
    expect_trigonometric("sqrt(1 - cos(x)) = sin(x)", start_and_quarter);
    expect_trigonometric("sqrt(cos(x) + sqrt(sin(x))) = 1", start_and_quarter);
    expect_trigonometric("sqrt(1 + sin(x)) + sqrt(1 - sin(x)) = 2", families_json({{"0", "pi"}}));
    expect_trigonometric("sqrt(3)*sqrt(sin(x)) = sqrt(cos(x))", families_json({{"atan(1/3)", two_pi}}));
    expect_trigonometric("sin(x)^(1/3) = -1/2", families_json({{"pi - asin(-1/8)", two_pi}, {"2*pi + asin(-1/8)", two_pi}}));
    expect_trigonometric("sin(x)*sqrt(cos(x)) = 0", families_json({{"0", two_pi}, {"(1/2)*pi", "pi"}}));
    expect_trigonometric("sqrt(cos(x)) = -1", "[]");
    expect_trigonometric("abs(sin(x)) = 1/2", sixths);
    expect_trigonometric("sqrt(sin(x)^2) = 1/2", sixths);
    expect_trigonometric("abs(sin(x)) = cos(x)", families_json({{"(1/4)*pi", two_pi}, {"(7/4)*pi", two_pi}}));
    expect_trigonometric("abs(sin(x)) + abs(cos(x)) = 1", families_json({{"0", "(1/2)*pi"}}));
    expect_trigonometric("2^sin(x) = 1/2", families_json({{"(3/2)*pi", two_pi}}));
    expect_trigonometric("2^sin(x) = 0", "[]");
    expect_trigonometric("4^sin(x) - 3*2^sin(x) + 2 = 0", families_json({{"0", "pi"}, {"(1/2)*pi", two_pi}}));
    expect_trigonometric("2^sin(x) = 3^cos(x)", families_json({{"atan(log(3)/log(2))", "pi"}}));
    expect_trigonometric("2^sin(x) = 2^cos(x)", families_json({{"(1/4)*pi", "pi"}}));
    expect_trigonometric("log(sin(x)) = 0", families_json({{"(1/2)*pi", two_pi}}));
    expect_trigonometric("log(sin(x)) - log(cos(x)) = 0", families_json({{"(1/4)*pi", two_pi}}));
    expect_trigonometric("csc(x) = 2", families_json({{"(1/6)*pi", two_pi}, {"(5/6)*pi", two_pi}}));
    expect_trigonometric("sec(x) + tan(x) = 1", families_json({{"0", two_pi}}));
    expect_trigonometric("cot(x) = 0", families_json({{"(1/2)*pi", "pi"}}));
    expect_trigonometric(
        "exp(sin(x)) = 2 - sin(x)",
        families_json({{"0.458779786077868", two_pi}, {"2.68281286751193", two_pi}})
    );
    expect_trigonometric("cos(pi*sin(x)) = 0", sixths);
    expect_trigonometric("sin(x) + log(sin(x)) - log(sin(x)) = -1/2", "[]");
    expect_trigonometric("sin(x) + sqrt(cos(x)) - sqrt(cos(x)) = 1/2", families_json({{"(1/6)*pi", two_pi}}));
    expect_trigonometric("sin(x)*sqrt(cos(x))^2 = 0", families_json({
        {"0", two_pi}, {"(1/2)*pi", "pi"}
    }));
    expect_trigonometric("sin(x) + sqrt(cos(x/2)) - sqrt(cos(x/2)) = 1", families_json({{"(1/2)*pi", "4*pi"}}));
    expect_trigonometric("cos(x) + tan(x) - tan(x) = 0", "[]");
    expect_trigonometric("0.1*sin(x) + 0.2*sin(x) = 0.3", families_json({{"(1/2)*pi", "2*pi"}}));
    expect_trigonometric("sin(x)**2 - 0.2*sin(x) + 0.01 = 0", families_json({{"0.10016742116156", "2*pi"}, {"3.04142523242823", "2*pi"}}));
    expect_trigonometric("sin(x + 10**11) = 0", families_json({
        {"-100000000000 + 31830988619*pi", "2*pi"}, {"-100000000000 + 31830988620*pi", "2*pi"}
    }));
    expect_trigonometric(
        "sin(x) + cos(x) + acos(cos(x) - 1/2) = 1 + acos(cos(x) - 1/2)",
        families_json({{"0", two_pi}, {"(1/2)*pi", two_pi}})
    );
    expect_trigonometric("exp(sin(x)) + log(sin(x)) - log(sin(x)) = 1/2", "[]");
    expect_trigonometric("lambertw(sin(x)) = 0", families_json({{"0", "pi"}}));
    expect_trigonometric_error("zeta(sin(x)) = 1", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_trigonometric(
        "exp(sin(x)) + log(cos(x)) - log(cos(x)) = 2 - sin(x)", families_json({{"0.458779786077868", two_pi}})
    );
    expect_trigonometric("sin(x)^17 + cos(x) = 1", families_json({
        {"0", two_pi}, {"1.44579641200932", two_pi}, {"(1/2)*pi", two_pi}
    }));
    for (const auto *unsupported : {
             "sin(x)^2 + cos(x)^2 = 1",
             "sin(2*x) = 2*sin(x)*cos(x)",
             "abs(sin(x)) = sin(x)",
             "sin(tan(x)) = 0",
             "sqrt(sin(x)) = x",
             "sqrt(sin(x)) + a = 1",
             "sin(2*x) = x",
             "sin(x) = x",
             "sin(x^2) = 0",
             "x^2 = 1",
             "x*sin(x)/x = 0",
             "sin(a*x) = 0",
             "sin(x) + sqrt(x) - sqrt(x) = 0",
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
    expect_trace("solve absolute value inequality", [](char **r, char **s, char **e) {
        return math_sdk_solve_inequality_steps("abs(x - 1) <= 3", "x", r, s, e);
    },
        intervals_json({{"-2", "4", true, true}}).c_str(),
        {"related_equation", "remove_absolute_value", "move_terms", "sign_table", "include_endpoints"});
    expect_trace("solve root inequality", [](char **r, char **s, char **e) {
        return math_sdk_solve_inequality_steps("sqrt(x^2 - 4) < 3", "x", r, s, e);
    },
        intervals_json({{"-sqrt(13)", "-2", false, true}, {"2", "sqrt(13)", true, false}}).c_str(),
        {"root_domain", "domain_intervals", "related_equation", "raise_both_sides", "move_terms", "sign_table"});
    expect_trace("solve inequality that is an equality in an interval", [](char **r, char **s, char **e) {
        return math_sdk_solve_inequality_steps("abs(x) >= x", "x", r, s, e);
    },
        intervals_json({{"-oo", "oo", false, false}}).c_str(),
        {"related_equation", "always_true", "equality_intervals", "sign_table", "include_endpoints"});
    expect_trace("solve radical equation with a factorable polynomial", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("(3*x + 3)^(1/3) - (x + 1)^2 = x - 2", "x", r, s, e);
    },
        "[\"-2.73205080756888\",\"0.732050807568877\"]",
        {"isolate_root", "raise_both_sides", "move_terms", "solve_polynomial"});
    for (const auto &[inequality, fragment] : std::vector<std::pair<const char *, const char *>>{
             {"sqrt(x) < 2", "{\"interval\":\"[0, 4)\",\"test\":\"1\",\"sign\":\"negative\"}"},
             {"sqrt(x) < 2", "\"before\":\"x >= 0\",\"after\":\"[0, oo)\",\"rule\":\"domain_intervals\""},
             {"sqrt(x) < 2", "\"after\":\"[0, 4)\",\"rule\":\"sign_table\""},
             {"sqrt(x^3 - x^2) < 5", "{\"interval\":\"[0, 0]\",\"test\":\"0\",\"sign\":\"negative\"}"},
             {"abs(x) >= x", "{\"interval\":\"(0, oo)\",\"test\":\"1\",\"sign\":\"zero\"}"},
             {"abs(x) >= x", "\"after\":\"[0, oo)\",\"rule\":\"equality_intervals\""},
             {"sqrt(x)^2 < 4", "\"before\":\"sqrt(x)^2 < 4\",\"after\":\"x >= 0\",\"rule\":\"root_domain\""},
             {"(x - 1)*(x^4 + x + 1) > 0", "\"rule\":\"solve_polynomial\""},
             {"x*sqrt(x) + abs(x^5 - x - 1) > 3", "\"after\":\"x = 1.30692212074726\",\"rule\":\"numeric_search\""},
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

    expect_trace("solve an equation with a letter", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("sqrt(x) = a", "x", r, s, e);
    },
        parametric_json({{"a**2", {"a >= 0"}}}).c_str(),
        {"root_domain", "sign_condition", "raise_both_sides", "parameter_conditions"});
    expect_trace("solve an equation with a special value of a letter", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("a*x = a", "x", r, s, e);
    },
        parametric_json({{"1", {"a != 0"}}, {"x", {"a = 0"}}}).c_str(),
        {"divide_both_sides", "simplify", "special_case", "always_true", "parameter_conditions"});
    expect_trace("solve a sine with a letter", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("sin(2*x) = a", "x", r, s, e);
    },
        parametric_json({{"(1/2)*asin(a)", {"a >= -1", "a <= 1"}, "pi"}, {"(1/2)*pi + (-1/2)*asin(a)", {"a >= -1", "a <= 1"}, "pi"}}).c_str(),
        {"range_condition", "general_solution", "solve_for_variable", "parameter_conditions"});
    expect_trace("solve two sines with a letter", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("sin(2*x) = sin(x + a)", "x", r, s, e);
    },
        parametric_json({{"a", {}, "2*pi"}, {"(-1/3)*a + (1/3)*pi", {}, "(2/3)*pi"}}).c_str(),
        {"equal_angles", "solve_for_variable"});
    expect_trace("solve a cubic with a letter", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("x^3 + 3*x^2 + (a^2 + 3)*x = 0", "x", r, s, e);
    },
        parametric_json({{"0", {}}}).c_str(),
        {"polynomial_division", "quadratic_formula", "discard_roots"});
    expect_trace("simplify the solutions of an equation with a letter", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("x^4 - sin(a)*x^3 = 0", "x", r, s, e);
    },
        parametric_json({{"0", {}}, {"sin(a)", {}}}).c_str(),
        {"polynomial_division", "quadratic_formula", "simplify"});
    for (const auto &[equation, roots] : std::vector<std::pair<const char *, const char *>>{
             {"(x^3 - a*x^2)/x = 0", "[\"a\"]"},
             {"(x^3 - a*x^2)/(x - a) = 0", "[\"0\"]"},
             {"x^3 - a*x^2 = 0", "[\"0\",\"a\"]"},
             {"(x^2 - (a + 1)*x + a)/(x - 1) = 0", "[\"a\"]"},
             {"(x^2 - a^2)/(x - a) = 0", "[\"-a\"]"},
             {"x^2/(x - a) = a^2/(x - a)", "[\"-a\"]"},
             {"(a*x^2 - (a^2 + 1)*x + a)/(x - a) = 0", "[\"a**(-1)\"]"},
             {"(x^3 - 6*a*x^2 + 11*a^2*x - 6*a^3)/(x - 2*a) = 0", "[\"a\",\"3*a\"]"},
             {"(a*x^3 - (3*a + 1)*x^2 + (2*a + 3)*x - 2)/(a*x - 1) = 0", "[\"1\",\"2\"]"},
             {"(x^2 - exp(2*a))/(x - exp(a)) = 0", "[\"-sqrt(exp(2*a))\"]"},
             {"(x^2 - a)/(x - 1) = 0", "[\"sqrt(a)\",\"-sqrt(a)\"]"},
         }) {
        expect_solve_exact(equation, roots);
    }
    for (const auto &[equation, roots] : std::vector<std::pair<const char *, const char *>>{
             {"x^3 = a", "[\"a**(1/3)\",\"a**(1/3)*(-1/2 + 1/2*I*sqrt(3))\",\"a**(1/3)*(-1/2 - 1/2*I*sqrt(3))\"]"},
             {"x^3 = -a", "[\"-a**(1/3)\",\"-a**(1/3)*(-1/2 + 1/2*I*sqrt(3))\",\"-a**(1/3)*(-1/2 - 1/2*I*sqrt(3))\"]"},
             {"a*x^3 = b", "[\"(b/a)**(1/3)\",\"(-1/2 + 1/2*I*sqrt(3))*(b/a)**(1/3)\",\"(-1/2 - 1/2*I*sqrt(3))*(b/a)**(1/3)\"]"},
             {"x^3 = sqrt(2)", "[\"2**(1/6)\",\"2**(1/6)*(-1/2 + 1/2*I*sqrt(3))\",\"2**(1/6)*(-1/2 - 1/2*I*sqrt(3))\"]"},
             {"x^3 = 2*sqrt(2)", "[\"sqrt(2)\",\"sqrt(2)*(-1/2 + 1/2*I*sqrt(3))\",\"sqrt(2)*(-1/2 - 1/2*I*sqrt(3))\"]"},
             {"(x - b - 1)^3 = a",
              "[\"1 + b + a**(1/3)\",\"1 + b + a**(1/3)*(-1/2 + 1/2*I*sqrt(3))\",\"1 + b + a**(1/3)*(-1/2 - 1/2*I*sqrt(3))\"]"},
             {"x^4 - a*x = 0", "[\"0\",\"a**(1/3)\",\"a**(1/3)*(-1/2 + 1/2*I*sqrt(3))\",\"a**(1/3)*(-1/2 - 1/2*I*sqrt(3))\"]"},
             {"(x - b - 1)^4 = a",
              "[\"1 + b + sqrt(sqrt(a))\",\"1 + b - sqrt(sqrt(a))\",\"1 + b + sqrt(-sqrt(a))\",\"1 + b - sqrt(-sqrt(a))\"]"},
             // A 0 that only its digits show: sqrt(3 + 2*sqrt(2)) is 1 + sqrt(2).
             {"x^3 - 3*x^2 + (2 + sqrt(3 + 2*sqrt(2)) - sqrt(2))*x = a",
              "[\"1 + (a + sqrt(2) - sqrt(3 + 2*sqrt(2)))**(1/3)\","
              "\"1 + (-1/2 + 1/2*I*sqrt(3))*(a + sqrt(2) - sqrt(3 + 2*sqrt(2)))**(1/3)\","
              "\"1 + (-1/2 - 1/2*I*sqrt(3))*(a + sqrt(2) - sqrt(3 + 2*sqrt(2)))**(1/3)\"]"},
         }) {
        expect_solve_exact(equation, roots);
    }
    expect_inequality("x^3 > sqrt(2)", intervals_json({{"2**(1/6)", "oo", false, false}}));
    {
        char *result = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("x^3 = a", "x", &result, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(trace.find("\"rule\":\"nth_root_both_sides\"") != std::string::npos, "x^3 = a takes the cube root: " + trace);
        check(trace.find("\"rule\":\"solve_polynomial\"") == std::string::npos, "x^3 = a needs no formula: " + trace);
        math_sdk_free_string(result);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_solve_error("(x^2 - (sqrt(a) + 1)*x + sqrt(a))/(x - 1) = 0", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_trace("solve a fraction with a letter", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("(x^2 - (a + 1)*x + a)/(x - 1) = 0", "x", r, s, e);
    },
        "[\"a\"]",
        {"domain_restriction", "clear_denominators", "discriminant", "quadratic_formula", "discard_roots"});
    expect_trace("solve a cubic by its formula", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("x^3 + 3*x^2 + (a^2 + 4)*x + 1 = 0", "x", r, s, e);
    },
        parametric_json({
            {"-1 + ((-1/2)*(-a**2 - 1) + sqrt((1/27)*a**6 + (13/36)*a**4 + (11/18)*a**2 + 31/108))**(1/3) - ((1/2)*(-a**2 - 1) + sqrt((1/27)*a**6 + (13/36)*a**4 + (11/18)*a**2 + 31/108))**(1/3)", {}},
        }).c_str(),
        {"substitution", "identify_coefficients", "cubic_formula", "undo_substitution"});
    expect_trace("solve a quartic by its formula", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("x^4 - x = a^2", "x", r, s, e);
    },
        parametric_json({
            {"(1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*m**(-1/2))", {}, nullptr,
             "-(-1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3) + (1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3)"},
            {"(1/2)*sqrt(m) + (-1/2)*sqrt(-m + 2*m**(-1/2))", {}, nullptr,
             "-(-1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3) + (1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3)"},
        }).c_str(),
        {"identify_coefficients", "resolvent_cubic", "cubic_formula", "factor", "quadratic_formula"});
    expect_parametric("tan(2*x)^4 - tan(2*x) = a^2", parametric_json({
        {"(1/2)*atan((1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*m**(-1/2)))", {}, "(1/2)*pi",
         "-(-1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3) + (1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3)"},
        {"(1/2)*atan((1/2)*sqrt(m) + (-1/2)*sqrt(-m + 2*m**(-1/2)))", {}, "(1/2)*pi",
         "-(-1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3) + (1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3)"},
    }));
    expect_trace("solve a sine of a letter called k", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("cos(x) = k", "x", r, s, e);
    },
        parametric_json({{"acos(k)", {"k >= -1", "k <= 1"}, "2*pi"}, {"-acos(k)", {"k >= -1", "k <= 1"}, "2*pi"}}).c_str(),
        {"range_condition", "general_solution", "parameter_conditions"});
    expect_trace("solve a variable times its exponential", [](char **r, char **s, char **e) {
        return math_sdk_solve_parametric_steps("exp(x) = a*x", "x", r, s, e);
    },
        parametric_json({{"-lambertw(-1/a)", {"a != 0", "-a*E + a**2 >= 0"}}, {"-lambertw(-1/a, -1)", {"a >= E"}}}).c_str(),
        {"lambert_form", "range_condition", "lambert_w", "solve_for_variable", "parameter_conditions"});
    expect_trace("solve a root next to a sine", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("sqrt(x) + sin(x) = 1", "x", r, s, e);
    }, "[\"0.387286068205564\"]", {"root_domain", "search_interval", "numeric_search"});
    expect_trace("solve a power next to an exponential", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^2 = 2^x", "x", r, s, e);
    }, "[\"-0.766664695962123\",\"2\",\"4\"]",
        {"search_interval", "numeric_search", "verify_solution", "verify_solution"});

    expect_trace("solve trigonometric equation with the Pythagorean identity", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("2*sin(x)^2 + 3*cos(x) - 3 = 0", "x", r, s, e);
    },
        families_json({{"0", "2*pi"}, {"(1/3)*pi", "2*pi"}, {"(5/3)*pi", "2*pi"}}).c_str(),
        {"pythagorean_identity", "substitution", "quadratic_formula", "general_solution", "general_solution",
         "simplify_families"});
    expect_trace("solve trigonometric equation in 2*x", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(2*x) = sqrt(3)/2", "x", r, s, e);
    }, families_json({{"(1/6)*pi", "pi"}, {"(1/3)*pi", "pi"}}).c_str(), {"general_solution", "solve_for_variable"});
    expect_trace("solve trigonometric equation with a double angle", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(2*x) = cos(x)", "x", r, s, e);
    },
        families_json({{"(1/6)*pi", "2*pi"}, {"(1/2)*pi", "pi"}, {"(5/6)*pi", "2*pi"}}).c_str(),
        {"multiple_angle_identity", "move_terms", "common_factor", "zero_product", "general_solution",
         "simplify_families", "substitution", "general_solution", "simplify_families"});
    expect_trace("solve trigonometric equation by its amplitude", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x) = 1 - cos(x)", "x", r, s, e);
    },
        families_json({{"0", "2*pi"}, {"(1/2)*pi", "2*pi"}}).c_str(),
        {"isolate_sine_and_cosine", "divide_by_amplitude", "angle_of_coefficients", "angle_sum_identity",
         "general_solution", "solve_for_variable"});
    expect_trace("solve trigonometric equation with a tangent", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("tan(x) = 2*sin(x)", "x", r, s, e);
    },
        families_json({{"0", "pi"}, {"(1/3)*pi", "2*pi"}, {"(5/3)*pi", "2*pi"}}).c_str(),
        {"domain_restriction", "tangent_identity", "move_terms", "clear_denominators", "common_factor", "zero_product",
         "general_solution", "simplify_families"});
    expect_trace("solve trigonometric equation with a sine times a cosine", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("2*sin(x)*cos(x) = 1/2", "x", r, s, e);
    },
        families_json({{"(1/12)*pi", "pi"}, {"(5/12)*pi", "pi"}}).c_str(),
        {"double_angle_identity", "general_solution", "solve_for_variable"});
    expect_trace("solve trigonometric equation of second degree", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x)^2 - 3*sin(x)*cos(x) + 2*cos(x)^2 = 0", "x", r, s, e);
    },
        families_json({{"(1/4)*pi", "pi"}, {"atan(2)", "pi"}}).c_str(),
        {"divide_by_cosine", "substitution", "quadratic_formula", "general_solution", "general_solution"});
    for (const auto &[equation, operand] : std::vector<std::pair<std::string, std::string>>{
             {"sin(x)^2 - 3*sin(x)*cos(x) + 2*cos(x)^2 = 0", "cos(x)**2"},
             {"sqrt(sin(x)^2 - 3*sin(x)*cos(x) + 2*cos(x)^2) = 0", "cos(x)**2"},
             {"sin(x)^3 = cos(x)", "cos(x)**3"},
             {"sin(x) = cos(x)", "cos(x)"},
         }) {
        char *families = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_trigonometric_steps(equation.c_str(), "x", &families, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("\"rule\":\"divide_by_cosine\",\"operand\":\"" + operand + "\"") != std::string::npos,
            equation + " is divided by " + operand + ": " + trace
        );
        math_sdk_free_string(families);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("solve trigonometric equation of odd degree", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x)^3 = cos(x)", "x", r, s, e);
    },
        families_json({{"0.972029621539945", "pi"}}).c_str(),
        {"move_terms", "pythagorean_identity", "divide_by_cosine", "substitution", "solve_polynomial",
         "general_solution"});
    expect_trace("solve trigonometric equation by the sum of sine and cosine", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x) + cos(x) + sin(x)*cos(x) = 1", "x", r, s, e);
    },
        families_json({{"0", "2*pi"}, {"(1/2)*pi", "2*pi"}}).c_str(),
        {"sum_and_product_identity", "substitution", "quadratic_formula", "undo_substitution", "angle_sum_identity",
         "general_solution", "discard_roots"});
    expect_trace("solve trigonometric equation by the half angle", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(2*x) - cos(x) + 1 = 0", "x", r, s, e);
    },
        families_json({{"0", "2*pi"}, {"5.06762364144188", "2*pi"}}).c_str(),
        {"multiple_angle_identity", "half_angle_identity", "clear_denominators", "substitution", "solve_polynomial",
         "general_solution", "simplify_families", "check_half_turn"});
    expect_trace("solve trigonometric equation with a root", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sqrt(sin(x)) + cos(x) = 1", "x", r, s, e);
    },
        families_json({{"0", "2*pi"}, {"(1/2)*pi", "2*pi"}}).c_str(),
        {"root_domain", "isolate_root", "raise_both_sides", "half_angle_identity", "general_solution",
         "check_half_turn"});
    expect_trace("solve trigonometric equation with two roots", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sqrt(1 + sin(x)) + sqrt(1 - sin(x)) = 2", "x", r, s, e);
    },
        families_json({{"0", "pi"}}).c_str(),
        {"root_domain", "isolate_root", "raise_both_sides", "isolate_root", "raise_both_sides", "substitution",
         "general_solution"});
    expect_trace("solve trigonometric equation with an absolute value", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("abs(sin(x)) = 1/2", "x", r, s, e);
    },
        families_json({{"(1/6)*pi", "pi"}, {"(5/6)*pi", "pi"}}).c_str(),
        {"remove_absolute_value", "general_solution", "simplify_families"});
    expect_trace("solve trigonometric equation with exponents", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("4^sin(x) = 2^sin(x)", "x", r, s, e);
    },
        families_json({{"0", "pi"}}).c_str(),
        {"substitution", "discard_roots", "undo_substitution", "equate_exponents", "general_solution"});
    expect_trace("solve trigonometric equation with logarithms", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("log(sin(x)) - log(cos(x)) = 0", "x", r, s, e);
    },
        families_json({{"(1/4)*pi", "2*pi"}}).c_str(),
        {"domain_restriction", "remove_logarithms", "divide_by_cosine", "general_solution", "check_solutions"});
    expect_trace("solve trigonometric equation without an exact way", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("log(sin(x)) + cos(x) = 0", "x", r, s, e);
    },
        families_json({{"0.411398219659126", "2*pi"}, {"(1/2)*pi", "2*pi"}}).c_str(),
        {"domain_restriction", "numeric_search"});
    expect_trace("solve trigonometric equation with a cosecant", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("csc(x) = 2", "x", r, s, e);
    },
        families_json({{"(1/6)*pi", "2*pi"}, {"(5/6)*pi", "2*pi"}}).c_str(),
        {"reciprocal_identity", "domain_restriction", "substitution", "general_solution"});
    expect_trace("solve trigonometric equation by its tangent", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x) = cos(x)", "x", r, s, e);
    }, families_json({{"(1/4)*pi", "pi"}}).c_str(), {"divide_by_cosine", "general_solution"});
    expect_trace("solve trigonometric equation with a cancelled denominator", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x)^2/sin(x) = 0", "x", r, s, e);
    }, "[]", {"domain_restriction", "general_solution", "discard_roots"});
    expect_trace("solve trigonometric equation with a cancelled root", [](char **r, char **s, char **e) {
        return math_sdk_solve_trigonometric_steps("sin(x) + sqrt(cos(x)) - sqrt(cos(x)) = 1/2", "x", r, s, e);
    }, families_json({{"(1/6)*pi", "2*pi"}}).c_str(), {"general_solution", "root_domain", "check_solutions"});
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
             {"sin(x) - cos(x) = 1", "\"after\":\"cos((1/4)*pi)*cos(x) - sin((1/4)*pi)*sin(x) = (-1/2)*sqrt(2)\""},
             {"tan(x) = 2*sin(x)", "\"after\":\"cos(x) != 0\",\"rule\":\"domain_restriction\""},
             {"sin(2*x) - cos(x) + 1 = 0", "\"after\":\"x != pi + 2*k*pi\",\"rule\":\"check_half_turn\""},
             {"sin(x)*cos(x) + cos(x) + 2*sin(x) = -1",
              "\"after\":\"x = pi + 2*k*pi\",\"rule\":\"check_half_turn\""},
             {"sin(x) + cos(x) + sin(x)*cos(x) = 1",
              "\"after\":\"sin(x) + cos(x) = 1, sin(x) + cos(x) = -3\",\"rule\":\"undo_substitution\""},
             {"sin(2*x) = cos(x)", "\"after\":\"2*sin(x)*cos(x) = cos(x)\",\"rule\":\"multiple_angle_identity\""},
             {"sin(2*x) = cos(x)", "\"after\":\"cos(x)*(-1 + 2*sin(x)) = 0\",\"rule\":\"common_factor\""},
             {"sin(2*x) = cos(x)", "\"after\":\"cos(x) = 0, -1 + 2*sin(x) = 0\",\"rule\":\"zero_product\""},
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
    expect_linear_system_error("x + 0.5*y = 7**502;x - y = 1", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_error("x**2 + y = 3;x - y = 1", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_error(
        "(1 + sqrt(2))*x + y = 1;(3 + 2*sqrt(2))*x + (1 + sqrt(2))*y = 2",
        "x,y",
        MATHSDK_STATUS_NOT_IMPLEMENTED
    );
    expect_linear_system_contains("a*x + y = 1;x - y = 0", "x,y", {"\"x\":", "a"});

    expect_system("x*y = 6; x + y = 5", pairs_json({{"2", "3"}, {"3", "2"}}));
    expect_system("x**2 + y**2 = 5; x - y = 1", pairs_json({{"-1", "-2"}, {"2", "1"}}));
    expect_system("x**2 + y**2 = 5; x**2 - y**2 = 3", pairs_json({{"-2", "-1"}, {"-2", "1"}, {"2", "-1"}, {"2", "1"}}));
    expect_system("x**2 + y**2 = 13; x*y = 6", pairs_json({{"-3", "-2"}, {"-2", "-3"}, {"2", "3"}, {"3", "2"}}));
    expect_system(
        "x**2 + x*y + 2*y**2 = 44; 2*x**2 - x*y + y**2 = 16",
        pairs_json({{"-2", "-4"}, {"-sqrt(2)", "-3*sqrt(2)"}, {"sqrt(2)", "3*sqrt(2)"}, {"2", "4"}})
    );
    expect_system("y = x**2; y = x + 2", pairs_json({{"-1", "1"}, {"2", "4"}}));
    expect_system("x**3 + y**3 = 35; x**2*y + x*y**2 = 30", pairs_json({{"2", "3"}, {"3", "2"}}));
    expect_system("x*y = 1; x**2 + y**2 = 7", pairs_json({
        {"-3/2 + (-1/2)*sqrt(5)", "-3/2 + (1/2)*sqrt(5)"},
        {"-3/2 + (1/2)*sqrt(5)", "-3/2 + (-1/2)*sqrt(5)"},
        {"3/2 + (-1/2)*sqrt(5)", "3/2 + (1/2)*sqrt(5)"},
        {"3/2 + (1/2)*sqrt(5)", "3/2 + (-1/2)*sqrt(5)"},
    }));
    expect_system("x**2 + 2*x*y - y**2 + x = 3; x**2 - x*y + 2*y**2 - y = 5", pairs_json({
        {"-2.24747349176531", "-0.0441122638659429"},
        {"-1.50857665221196", "-1.30113900137168"},
        {"1.13927288394729", "1.99668660680366"},
        {"1.78344392669665", "-0.484768674899371"},
    }));
    expect_system("1/x + 1/y = 5/6; x + y = 5", pairs_json({{"2", "3"}, {"3", "2"}}));
    expect_system("(x - 2)/(y - 1) = 1; x*y = 2", pairs_json({{"-1", "-2"}}));
    expect_system("sqrt(x) + sqrt(y) = 5; x + y = 13", pairs_json({{"4", "9"}, {"9", "4"}}));
    expect_system("sqrt(x) + y = 1; x - y = 5", pairs_json({{"4", "-1"}}));
    expect_system("2**x + 3**y = 17; 2**(x + 1) - 3**(y + 1) = -11", pairs_json({{"3", "2"}}));
    expect_system("2**(x + y) = 32; 2**x + y = 6", pairs_json({{"0", "5"}, {"1", "4"}}));
    expect_system("log(x) - log(y) = log(3); x + y = 8", pairs_json({{"6", "2"}}));
    expect_system("abs(x) + y = 3; x + y = 1", pairs_json({{"-1", "2"}}));
    expect_system("0.5*x + y = 2; x*y = 1.5", pairs_json({{"1.0", "1.5"}, {"3.0", "0.5"}}));
    expect_system("2*x + y = 5; x - y = 1", pairs_json({{"2", "1"}}));
    expect_system("x**2 + y**2 = 2; x + y = 2", pairs_json({{"1", "1"}}));
    expect_system("x**2 + y**2 = 1; x + y = 2", "[]");
    expect_system("x**2 + y**2 = 4; x**2 + y**2 = 9", "[]");
    expect_system("x + y = 1; 2*x + 2*y = 2", pairs_json({{"-y + 1", "y"}}));
    expect_system("x*y = 6; 2*x*y = 12", pairs_json({{"6/y", "y"}}));
    expect_system("x**2*y = -1; log(x) + y = 6", pairs_json({{"403.431272222067", "-6.14413685202901e-06"}}));
    expect_system("x**3 - y = 0; 2*x + 2*y = 2", pairs_json({{"0.682327803828019", "0.317672196171981"}}));
    expect_system("(x - y)*(x + y) = 0; (x - y)*(x - 2) = 0", pairs_json({{"y", "y"}, {"2", "-2"}}));
    expect_system("y*(x - 1) = 0; x**2 + y**2 = 4", pairs_json({{"-2", "0"}, {"1", "-sqrt(3)"}, {"1", "sqrt(3)"}, {"2", "0"}}));
    expect_system_error("x**2 + y**2 = 4; 2*x**2 + 2*y**2 = 8", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_system_error("x/y = 1; 2*x = 2*y", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_system_error("a*x + y = 1; x*y = 2", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_system_error("x*y = 6; x + y = 5; x = 2", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_system_error("sin(x) = 0; x + y = 1", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_system_error("x*y = 6; x + y = 5", "x,x", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_system_error("x*y = 6; x + y = 5", "x,2*y", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_system_error("", "x,y", MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_system_error("x*y = ; x + y = 5", "x,y", MATHSDK_STATUS_PARSE_ERROR);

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
    for (const auto &[expression, target, expected] : std::initializer_list<std::array<const char *, 3>>{
             {"sqrt(x)", "0", "0"},
             {"log(x)", "0", "-oo"},
             {"x*log(x)", "0", "0"},
             {"sqrt(x - 2)", "2", "0"},
             {"sqrt(2 - x)", "2", "0"},
             {"1/sqrt(x)", "0", "oo"},
             {"sqrt(x)/x**2", "0", "oo"},
             {"1/log(x)", "0", "0"},
             {"x**x", "0", "1"},
             {"x**(3/2)", "0", "0"},
             {"x**0.5", "0", "0"},
             {"x**(1/3)", "0", "0"},
             {"sin(sqrt(x))/sqrt(x)", "0", "1"},
             {"sqrt(1 - x**2)", "1", "0"},
             {"sqrt(1 - x**2)", "-1", "0"},
             {"asin(x)", "1", "(1/2)*pi"},
             {"asin(x)", "-1", "(-1/2)*pi"},
             {"acos(x)", "1", "0"},
             {"acosh(x)", "1", "0"},
             {"log(log(x))", "1", "-oo"},
             {"sqrt(sin(x))", "0", "0"},
             {"sqrt(tan(x))", "pi/2", "oo"},
             {"sqrt(x - a)", "a", "0"},
             {"sqrt(x) + a", "0", "a"},
             {"x + log(x) - log(x)", "0", "0"},
             {"sqrt(x)/(x*sqrt(x))", "0", "oo"},
             {"sqrt(x**2)", "0", "0"},
             {"log(x**2)", "0", "-oo"},
             {"(sqrt(x) - 2)/(x - 4)", "4", "1/4"},
             {"atanh(x)", "1", "oo"},
             {"atanh(x)", "-1", "-oo"},
             {"acoth(x)", "1", "oo"},
             {"asech(x)", "0", "oo"},
             {"asech(x)", "1", "0"},
             {"asec(x)", "1", "0"},
             {"asec(x)", "-1", "pi"},
             {"acos(x)/sqrt(1 - x)", "1", "sqrt(2)"},
             {"(pi - acos(x))/sqrt(1 + x)", "-1", "sqrt(2)"},
             {"(asin(x) - pi/2)/sqrt(1 - x)", "1", "-sqrt(2)"},
             {"acosh(x)/sqrt(x - 1)", "1", "sqrt(2)"},
             {"atanh(x) + log(1 - x)/2", "1", "(1/2)*log(2)"},
             {"lambertw(x)", "-exp(-1)", "-1"},
             {"lambertw(x)/x", "0", "1"},
             {"1/(x - 1)**(2/3)", "1", "oo"},
             {"-1/x**(4/5)", "0", "-oo"},
             {"(x**(1/3) + 2)/(x + 8)", "-8", "1/12"},
             {"x**(2/3)/(sqrt(x**2 + 1) - 1)", "0", "oo"},
             {"sqrt(a*x)", "0", "0"},
             {"sqrt(b - a*x) + 1", "b/a", "1"},
             {"floor(1 - exp(-x))", "oo", "0"},
             {"sin(floor(x))/x", "oo", "0"},
             {"sqrt(x)*sign(x)", "0", "0"},
             {"x*floor(1/x)", "0", "1"},
             {"floor(x)", "5/2", "2"},
             {"acosh(x)", "oo", "oo"},
             {"acosh(x) - log(x)", "oo", "log(2)"},
             {"asinh(x) + log(-x)", "-oo", "-log(2)"},
             {"asec(x)", "oo", "(1/2)*pi"},
             {"acsc(x)", "-oo", "0"},
             {"x*acsc(x)", "oo", "1"},
             {"acoth(x)", "oo", "0"},
             {"floor(x)/x", "oo", "1"},
             {"(x**3 - x)**(1/3) - x", "-oo", "0"},
             {"(x**3 + x**2)**(1/3) - x", "-oo", "1/3"},
             {"acot(x)", "0", "(1/2)*pi"},
             {"acot(x)", "-oo", "pi"},
             {"x*acot(x)", "oo", "1"},
         }) {
        expect_limit(expression, "x", target, 0, expected);
    }
    for (const auto &[expression, target, direction] :
         std::initializer_list<std::tuple<const char *, const char *, int>>{
             {"sqrt(x)", "0", -1},
             {"sqrt(x)", "-1", 0},
             {"log(x)", "-1", 1},
             {"sqrt(x)", "-oo", 0},
             {"sqrt(x)/sqrt(x)", "0", -1},
             {"sqrt(x)/sqrt(x)", "-1", 0},
             {"sqrt(x) + sqrt(-x)", "0", 0},
             {"sqrt(x**2*(x - 1))", "0", 0},
             {"sin(1/x)*log(x)", "0", 0},
             {"asin(x)", "2", 0},
             {"1/x**(1/3)", "0", 0},
             {"floor(x)", "2", 0},
             {"sign(x)", "0", 0},
             {"atanh(x)", "1", 1},
             {"sin(1/x)*floor(x)", "0", 0},
         }) {
        expect_limit_error(expression, "x", target, direction, MATHSDK_STATUS_DOMAIN_ERROR);
    }
    expect_limit("sqrt(x)*sin(1/x)", "x", "0", 0, "0");
    expect_limit("exp(-1/sqrt(x))", "x", "0", 1, "0");
    expect_limit("1/x**(1/3)", "x", "0", -1, "-oo");
    expect_limit("1/x**(1/3)", "x", "0", 1, "oo");
    expect_limit("floor(x)", "x", "2", -1, "1");
    expect_limit("floor(x)", "x", "2", 1, "2");
    expect_limit("ceiling(x)", "x", "2", -1, "2");
    expect_limit("ceiling(x)", "x", "2", 1, "3");
    expect_limit("floor(-x)", "x", "2", 1, "-3");
    expect_limit("floor(0.5*x)", "x", "4", -1, "1");
    expect_limit("sign(x)", "x", "0", -1, "-1");
    expect_limit_error("x**a", "x", "0", 1, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sqrt(a*x)", "x", "0", 1, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sqrt(a*x**2)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sqrt(a*x) + sqrt(b*x)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sqrt(a*x) + sqrt(x)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sqrt(a*x - x**2)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("log(a*x)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sqrt(a*x) - sqrt(a*x) + abs(x)/x", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("floor(x)", "x", "a", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("floor(x + a)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sign(x)", "x", "a", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("sin(pi*floor(x))", "x", "oo", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit("floor(a) + x", "x", "0", 0, "floor(a)");
    expect_limit_error("sqrt(x) + f(x)", "x", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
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
    expect_integral_error("x**(9**9)", "x", "0", "2", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral("abs(x**5 - 4*x)", "x", "-2", "2", "16");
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
    expect_integral("abs(x)", "x", "-1", "2", "5/2");
    expect_integral("abs(x)", "x", "2", "-1", "-5/2");
    expect_integral("a*abs(x)", "x", "-1", "2", "(5/2)*a");
    expect_integral("abs(x**2 - 4)", "x", "0", "3", "23/3");
    expect_integral("abs(x) + abs(x - 1)", "x", "-1", "2", "5");
    expect_integral("abs(abs(x) - 1)", "x", "-2", "3", "7/2");
    expect_integral("abs(exp(x) - 2)", "x", "0", "1", "-5 + 4*log(2) + E");
    expect_integral("abs(cot(x))", "x", "pi/4", "3*pi/4", "log(2)");
    expect_integral("abs((x - 1)/(x + 1))", "x", "0", "2", "4*log(2) - 2*log(3)");
    expect_integral("1/sqrt(abs(x))", "x", "-1", "4", "6");
    expect_integral("exp(-abs(x))", "x", "-oo", "oo", "2");
    expect_integral("abs(sqrt(x) - 1)", "x", "0", "4", "2");
    expect_integral("abs(x - sqrt(x + 2))", "x", "-1", "7", "13");
    expect_integral("abs(x**(1/3) - 1)", "x", "-1", "8", "25/4");
    expect_integral("abs(x*exp(x) - exp(x))", "x", "0", "2", "-2 + 2*E");
    expect_integral("abs(x*log(x) - log(x))", "x", "1/2", "1", "5/16 + (-3/8)*log(2)");
    expect_integral("abs(sin(2*x) - cos(x))", "x", "0", "pi/2", "1/2");
    expect_integral("abs(sin(2*x) - sin(x))", "x", "0", "pi", "5/2");
    expect_integral("abs(cos(2*x) - cos(x))", "x", "0", "2*pi/3", "(3/4)*sqrt(3)");
    expect_integral("abs(sin(x) - sin(x/2))", "x", "0", "2*pi", "5");
    expect_integral_error("abs(sqrt(x) - 1)", "x", "-1", "4", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("abs(x)", "x", nullptr, nullptr, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("abs(x - a)", "x", "0", "3", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("abs(cos(x) - x)", "x", "0", "1", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("abs(sin(x)^3 - cos(x))", "x", "4", "7", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("abs(sin(x))", "x", "0", "oo", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_integral_error("abs(x)/(1 + x**2)", "x", "-oo", "oo", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_integral_error("abs(tan(x))", "x", "0", "pi", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_trace("integral of an absolute value", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("abs(x - 1)", "x", "0", "3", r, s, e);
    }, "5/2", {"absolute_value_zeros", "split_absolute_value", "evaluate_upper_bound", "subtract_bounds", "add_pieces"});
    {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_integral_steps("abs(x - 1)", "x", "0", "3", &value, &steps, &error);
        const std::string text(steps == nullptr ? "" : steps);
        check(
            text.find(R"j("before":"x - 1 = 0","after":"x = 1","rule":"absolute_value_zeros")j") != std::string::npos
                && text.find(R"j("after":"Integral(-x + 1, x, 0, 1) + Integral(x - 1, x, 1, 3)")j") != std::string::npos,
            "the steps of abs(x - 1) were: " + text
        );
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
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
    expect_integral("1/(x**2*sqrt(a**2 + x**2))", "x", nullptr, nullptr, "-sqrt(a**2 + x**2)/(a**2*x) + C");
    expect_integral("sqrt(a**2 - x**2)", "x", nullptr, nullptr, "(1/2)*a**2*asin(x/abs(a)) + (1/2)*x*sqrt(a**2 - x**2) + C");
    expect_integral("sqrt(x**2 + a)", "x", nullptr, nullptr, "(1/2)*a*log(abs(x + sqrt(x**2 + a))) + (1/2)*x*sqrt(x**2 + a) + C");
    expect_integral("sqrt(x**2 - 4)/x**2", "x", nullptr, nullptr, "-sqrt(x**2 - 4)/x + log(abs(x + sqrt(x**2 - 4))) + C");
    expect_integral("(x + 1)/(x**2*sqrt(x**2 + 1))", "x", nullptr, nullptr, "-sqrt(x**2 + 1)/x + (-1/2)*log(1 + sqrt(x**2 + 1)) + (1/2)*log(abs(-1 + sqrt(x**2 + 1))) + C");
    expect_integral("1/(x*sqrt(x**2 - 2*x))", "x", nullptr, nullptr, "sqrt(x**2 - 2*x)/x + C");
    expect_integral("sqrt((1 - x)/x)", "x", nullptr, nullptr, "x*sqrt((-x + 1)/x) - atan(sqrt((-x + 1)/x)) + C");
    expect_integral("1/sqrt(-x**2 + 5*x - 6)", "x", nullptr, nullptr, "asin(2*x - 5) + C");
    expect_integral("1/sqrt(-x**2 + 5*x - 6)", "x", "2", "3", "pi");
    expect_integral("1/(x*sqrt(-x**2 + 5*x - 6))", "x", "2", "3", "(1/6)*sqrt(6)*pi");
    expect_integral("1/(x**2*sqrt(x**2 + 1))", "x", "1", "oo", "-1 + sqrt(2)");
    expect_integral("sqrt((1 - x)/x)", "x", "0", "1", "(1/2)*pi");
    expect_integral_error("sqrt(x**2 + x + 1)/x", "x", "-1", "1", MATHSDK_STATUS_DOMAIN_ERROR);
    expect_trace("root of a quadratic over x", [](char **r, char **s, char **e) {
        return math_sdk_integral_steps("1/(x*sqrt(x**2 + x - 6))", "x", nullptr, nullptr, r, s, e);
    }, "(1/6)*sqrt(6)*atan((1/12)*sqrt(6)*(x - 12)/sqrt(x**2 + x - 6)) + C", {"u_substitution", "add_constant"});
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
    expect_series_contains("cos(x)/x**2", "x", "0", 1, {"x**(-2) - 1/2 + O(x**1)"});
    expect_series_contains("1/sin(x)", "x", "0", 4, {"x**(-1) + (1/6)*x + (7/360)*x**3 + O(x**4)"});
    expect_series_contains("1/tan(x)", "x", "0", 6, {"x**(-1) + (-1/3)*x + (-1/45)*x**3 + (-2/945)*x**5 + O(x**6)"});
    expect_series_contains("x**3/sin(x)**3", "x", "0", 5, {"1 + (1/2)*x**2 + (17/120)*x**4 + O(x**5)"});
    for (const auto *no_expansion : {"sin(1/x)", "atan(1/x)", "sin(x**4 + 1/x)", "sqrt(x**2 + x**3)", "acot(sqrt(x))", "acoth(sqrt(x))"}) {
        expect_series_error(no_expansion, "x", "0", 4, MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_series_error("x", "2", "0", 3, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_series_error("x", "x", "0", 0, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_series_error("x", "x", "0", 21, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_series_error("", "x", "0", 3, MATHSDK_STATUS_INVALID_ARGUMENT);
    expect_series_error("factorial(x)", "x", "0", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_error("f(1)*x", "x", "0", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_error("max(a, b)*x", "x", "0", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_error("conjugate(x)", "x", "0", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_error("floor(x + 1/2)", "x", "0", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_error("gamma(2*a)*x", "x", "0", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit("sign(x)", "x", "1", 0, "1");
    expect_limit("tanh(exp(3)/atan(x**2))", "x", "1", 0, "tanh(4*exp(3)/pi)");
    expect_limit_error("1/factorial(n)", "n", "oo", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("binomial(n, 2)/n**2", "n", "oo", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("(f(x + h) - f(x))/h", "h", "0", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);

    expect_derivative("abs(x)", "x", 1, "abs(x)/x");
    expect_derivative("abs(x)", "x", 2, "0");
    expect_derivative("abs(x)**3", "x", 1, "3*x*abs(x)");
    expect_derivative("1/abs(x)", "x", 1, "-1/(x*abs(x))");
    expect_derivative("log(abs(x))", "x", 1, "x**(-1)");
    expect_derivative("abs(x**2 - 1)", "x", 1, "2*x*abs(x**2 - 1)/(x**2 - 1)");
    expect_derivative("f(x)", "x", 1, "Derivative(f(x), x)");
    expect_derivative_error("floor(x)", "x", 1, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_derivative_error("factorial(x)", "x", 1, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_derivative_error("abs(I*x)", "x", 1, MATHSDK_STATUS_NOT_IMPLEMENTED);

    expect_matrix("determinant", "2;2;1,2,3,4", nullptr, "-2");
    expect_matrix("transpose", "2;2;1,2,3,4", nullptr, "2;2;1,3,2,4");
    expect_matrix("add", "2;2;1,2,3,4", "2;2;5,6,7,8", "2;2;6,8,10,12");
    expect_matrix("multiply", "2;2;1,0,0,1", "2;2;5,6,7,8", "2;2;5,6,7,8");
    expect_matrix("determinant", "2;2;1+sqrt(2),1,3+2*sqrt(2),1+sqrt(2)", nullptr, "0");
    expect_matrix_error("inverse", "2;2;1+sqrt(2),1,3+2*sqrt(2),1+sqrt(2)", nullptr, MATHSDK_STATUS_DOMAIN_ERROR);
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
    expect_matrix_error("inverse", "2;2;1,2,2,4", nullptr, MATHSDK_STATUS_DOMAIN_ERROR);
    expect_matrix(
        "inverse",
        "2;2;a,b,c,d",
        nullptr,
        "2;2;d/(a*d - b*c),-b/(a*d - b*c),-c/(a*d - b*c),a/(a*d - b*c)"
    );
    expect_matrix(
        "inverse",
        "3;3;cos(t),-sin(t),0,sin(t),cos(t),0,0,0,1",
        nullptr,
        "3;3;cos(t),sin(t),0,-sin(t),cos(t),0,0,0,1"
    );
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
             {"0.5*x**2 = 8", "\"before\":\"x**2 = 16\""},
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
    expect_trace("solve a decimal quadratic", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^2 - 0.2*x + 0.01 = 0", "x", r, s, e);
    }, "[\"0.1\"]", {"decimals_to_fractions", "write_as_decimal"});
    expect_trace("solve exponential equation", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("4^x - 3*2^x + 2 = 0", "x", r, s, e);
    }, "[\"0\",\"1\"]", {"substitution", "equate_exponents", "equate_exponents"});
    expect_trace("solve exponential equation with a discarded root", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("4^x - 2^(x+1) = 0", "x", r, s, e);
    }, "[\"1\"]", {"substitution", "discard_roots", "equate_exponents"});
    expect_trace("solve logarithmic equation", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("log(x) + log(x + 3) = log(10)", "x", r, s, e);
    }, "[\"2\"]", {"domain_restriction", "remove_logarithms", "discard_roots"});
    expect_trace("solve radical equation", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("sqrt(x + 7) = x - 5", "x", r, s, e);
    }, "[\"9\"]", {"root_domain", "raise_both_sides", "expand", "quadratic_formula", "reject_solution", "check_solutions",
                   "verify_solution"});
    expect_trace("solve radical equation by substitution", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x - 5*sqrt(x) + 6 = 0", "x", r, s, e);
    }, "[\"4\",\"9\"]", {"root_domain", "substitution", "quadratic_formula", "undo_substitution", "raise_both_sides"});
    expect_trace("solve two square roots", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("sqrt(x + 1) + sqrt(x) = 3", "x", r, s, e);
    }, "[\"16/9\"]", {"root_domain", "isolate_root", "raise_both_sides", "isolate_root", "raise_both_sides"});
    expect_trace("solve two cube roots", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("(x + 7)^(1/3) + x^(1/3) = 3", "x", r, s, e);
    }, "[\"1\"]", {"isolate_root", "raise_both_sides", "eliminate_root", "verify_solution"});
    expect_trace("solve absolute value equation", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("abs(x - 1) = 2*x", "x", r, s, e);
    }, "[\"1/3\"]", {"remove_absolute_value", "reject_solution", "check_solutions", "verify_solution"});
    expect_trace("solve radical equation with decimals", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("sqrt(x) = 1.5", "x", r, s, e);
    }, "[\"2.25\"]", {"decimals_to_fractions", "root_domain", "raise_both_sides", "write_as_decimal"});
    for (const auto &equations : {"exp(x) = exp(0.2); x*y = 1", "log(x) = log(0.2); x*y = 1", "x*y = sqrt(0.2); x = 2"}) {
        char *pairs = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_nonlinear_system_steps(equations, "x,y", &pairs, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(
            trace.find("decimals_to_fractions") != std::string::npos && trace.find("0000000000") == std::string::npos,
            std::string("a function of a decimal stays exact in ") + equations + ": " + trace
        );
        math_sdk_free_string(pairs);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("solve with a cancelled root", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("sqrt(x)^2 = -4", "x", r, s, e);
    }, "[]", {"root_domain", "discard_roots"});
    expect_trace("solve with a cancelled tangent", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x + tan(x) - tan(x) = pi/2", "x", r, s, e);
    }, "[]", {"domain_restriction", "discard_roots"});
    expect_trace("solve with a cancelled denominator", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x*(2^x - 1)/x = 0", "x", r, s, e);
    }, "[]", {"equate_exponents", "discard_roots"});
    for (const auto &[equation, fragment] : std::vector<std::pair<const char *, const char *>>{
             {"sqrt(x + 7) = x - 5", "\"before\":\"sqrt(2 + 7) = 2 - 5\",\"after\":\"3 != -3\",\"rule\":\"reject_solution\""},
             {"sqrt(x + 7) = x - 5", "\"before\":\"x = 2, x = 9\",\"after\":\"x = 9\",\"rule\":\"check_solutions\""},
             {"abs(x - 1) = 2*x", "\"after\":\"x - 1 = 2*x, x - 1 = -2*x\""},
             {"sqrt(x)^2 = -4", "\"after\":\"x >= 0\""},
             {"2^x = 3^x", "\"after\":\"x = 0\""},
         }) {
        char *roots = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps(equation, "x", &roots, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(trace.find(fragment) != std::string::npos, std::string(equation) + " trace has " + fragment + ": " + trace);
        math_sdk_free_string(roots);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("solve pure quadratic", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("2*x^2 - 8 = 0", "x", r, s, e);
    }, "[\"2\",\"-2\"]", {"add_both_sides", "divide_both_sides", "square_root_both_sides"});
    expect_trace("solve with the same square on both sides", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x^2 + x = x^2 + 3", "x", r, s, e);
    }, "[\"3\"]", {"subtract_both_sides", "verify_solution"});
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
    expect_trace("solve a quintic with a common factor", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x**5 - x = 0", "x", r, s, e);
    }, "[\"0\",\"1\",\"-1\",\"I\",\"-I\"]", {"common_factor", "zero_product", "nth_root_both_sides", "verify_solution"});
    expect_trace("solve a quintic by its rational roots", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x**5 - 15*x**4 + 85*x**3 - 225*x**2 + 274*x - 120 = 0", "x", r, s, e);
    }, "[\"1\",\"2\",\"3\",\"4\",\"5\"]", {
        "rational_root_test", "polynomial_division", "rational_root_test", "polynomial_division",
        "rational_root_test", "polynomial_division", "quadratic_formula", "verify_solution",
    });
    expect_trace("solve a sextic in x**3", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x**6 - 7*x**3 - 8 = 0", "x", r, s, e);
    }, "[\"-1\",\"1/2 + 1/2*I*sqrt(3)\",\"1/2 - 1/2*I*sqrt(3)\",\"2\",\"-1 + I*sqrt(3)\",\"-1 - I*sqrt(3)\"]", {
        "factor", "zero_product", "nth_root_both_sides", "nth_root_both_sides", "verify_solution",
    });
    expect_trace("solve a fifth root", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("x**5 - 32 = 0", "x", r, s, e);
    }, "[\"2\",\"2*I*sin((2/5)*pi) + 2*cos((2/5)*pi)\",\"-2*sin((3/10)*pi) + 2*I*cos((3/10)*pi)\","
       "\"-2*I*sin((1/5)*pi) - 2*cos((1/5)*pi)\",\"2*sin((1/10)*pi) - 2*I*cos((1/10)*pi)\"]", {
        "add_both_sides", "nth_root_both_sides", "verify_solution",
    });
    expect_trace("solve a quintic by a quadratic factor", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("(x**2 + x + 1)*(x**2 - 3)*(x - 2) = 0", "x", r, s, e);
    }, "[\"2\",\"-1/2 - 1/2*I*sqrt(3)\",\"-1/2 + 1/2*I*sqrt(3)\",\"-sqrt(3)\",\"sqrt(3)\"]", {
        "expand", "rational_root_test", "polynomial_division", "factor", "zero_product", "quadratic_formula",
        "square_root_both_sides", "verify_solution",
    });
    expect_trace("linear system", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_steps("x + y = 3; x - y = 1", "x,y", r, s, e);
    }, "{\"x\":\"2\",\"y\":\"1\"}", {"matrix_form", "determinant_2x2", "cramer_rule", "cramer_rule"});
    expect_trace("underdetermined linear system", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_steps("x + y = 1; 2*x + 2*y = 2", "x,y", r, s, e);
    }, "{\"x\":\"-y + 1\",\"y\":\"y\"}", {"augmented_matrix", "add_row_multiple", "read_solution"});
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
    expect_trace("a hyperbola and a line by substitution", [](char **r, char **s, char **e) {
        return math_sdk_solve_nonlinear_system_steps("x*y = 6; x + y = 5", "x,y", r, s, e);
    }, "[{\"x\":\"2\",\"y\":\"3\"},{\"x\":\"3\",\"y\":\"2\"}]", {
        "subtract_both_sides", "simplify", "substitute_expression", "expand", "move_terms", "identify_coefficients",
        "discriminant", "quadratic_formula", "substitute_value", "simplify", "substitute_value", "simplify",
        "pair_solutions", "verify_solution", "verify_solution", "verify_solution", "verify_solution",
    });
    expect_trace("a circle and a hyperbola by elimination", [](char **r, char **s, char **e) {
        return math_sdk_solve_nonlinear_system_steps("x**2 + y**2 = 1; 2*x**2 - y**2 = 2", "x,y", r, s, e);
    }, "[{\"x\":\"-1\",\"y\":\"0\"},{\"x\":\"1\",\"y\":\"0\"}]", {
        "add_equations", "divide_both_sides", "simplify", "square_root_both_sides", "simplify", "substitute_value",
        "simplify", "pair_solutions", "verify_solution",
    });
    expect_trace("a system without solutions", [](char **r, char **s, char **e) {
        return math_sdk_solve_nonlinear_system_steps("x**2 + y**2 = 4; x**2 + y**2 = 9", "x,y", r, s, e);
    }, "[]", {"subtract_equations", "contradiction"});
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
        return math_sdk_solve_linear_system_method_steps("x + y = 3; x - y = 1", "x,y", "guess", r, s, e);
    }, MATHSDK_STATUS_INVALID_ARGUMENT);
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
        numeric("acot(x) = 2", "-5", "5", "[\"-0.457657554360286\"]");
        numeric("cos(x) = x", "0", "1", "[\"0.739085133215161\"]");
        numeric("x^5 - x - 1 = 0", "-10", "10", "[\"1.16730397826142\"]");
        numeric("exp(x) = 3*x", "0", "2", "[\"0.619061286735945\",\"1.51213455165784\"]");
        numeric("x^3 - 3*x + 1 = 0", "-3", "3", "[\"-1.87938524157182\",\"0.347296355333861\",\"1.53208888623796\"]");
        numeric("sin(x) = 0", "-1", "7", "[\"0.0\",\"3.14159265358979\",\"6.28318530717959\"]");
        numeric("sin(x) = 0", "-1", "2", "[\"0.0\"]");
        numeric("sqrt(3*x - 1) = 0", "-5", "5", "[\"0.333333333333333\"]");
        numeric("(-2*x + 2)*sqrt(3*x - 3) = 0", "-20", "3/2", "[\"1.0\"]");
        numeric("(-x + 2)*sqrt(x + 1) = 0", "-20", "3/2", "[\"-1.0\"]");
        numeric("(3*x - 1)^(3/2) = 0", "-5", "5", "[\"0.333333333333333\"]");
        numeric("exp(-1/x) = 0", "-20", "3/2", "[]");
        numeric("sqrt(1 - 3*x)*(x + 2) = 0", "-5", "5", "[\"-2.0\",\"0.333333333333333\"]");
        numeric("sqrt(3*x - 1) = 1/100000", "-5", "5", "[\"0.333333333366667\"]");
        numeric("sqrt(3*x - 1) = -1/100000", "-5", "5", "[]");
        numeric("(2*x - 5)^(-1/2) = 9", "-5", "5", "[\"2.50617283950617\"]");
        numeric("log(x) = 3*x - 5", "-5", "5", "[\"0.00687843098855439\",\"1.87646284671743\"]");
        numeric("log(x) = -20", "-5", "5", "[\"2.06115362243856e-09\"]");
        numeric("1/(3*x - 1) = 5000", "-5", "5", "[\"0.3334\"]");
        numeric("sin(1/x) = 2", "-5", "5", "[]");
        numeric("(sin(x) - 1/2)^2 = 1/10^30", "0", "1", "[\"0.523598775598298\",\"0.5235987755983\"]");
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
        numeric("x^0.2 = -2", "-40", "1", "[\"-32.0\"]");
        numeric("x^2 - 0.2*x + 0.01 = 0", "-1", "2.01", "[\"0.1\"]");
        numeric("abs(x - 1) = 0", "-pi", "4", "[\"1.0\"]");
        numeric("sin(x) = 1", "0", "10", "[\"1.5707963267949\",\"7.85398163397448\"]");
        numeric("cos(x) = 1 - x^2/2 + x^4", "-1", "2.01", "[\"0.0\"]");
        numeric("x^2*(x - 2) = 0", "-pi", "4", "[\"0.0\",\"2.0\"]");
        numeric("(x - 1)*(x - 1.0001) = 0", "-pi", "4", "[\"1.0\",\"1.0001\"]");
        numeric("(x - 1)^2 + 1/10^12 = 0", "-pi", "4", "[]");
        numeric("x^2 = -1/10^12", "-1", "2.01", "[]");
        numeric("(x - 1)^3/(x - 1) = 0", "-pi", "4", "[]");
        numeric("tan(x) = x", "10001", "10002", "[\"10001.2601127157\"]");
        numeric("atan(sec(x)) = x", "-20", "20", "[]");
        numeric("floor(x) + sec(x) = x", "-10", "10", "[]");
        numeric("atan(floor(cos(x))) = x", "-3", "3", "[]");
        numeric("floor(x) = x", "-3", "3", "[\"-3.0\",\"-2.0\",\"-1.0\",\"0.0\",\"1.0\",\"2.0\",\"3.0\"]");
        numeric("(tan(x) - 2)^2 = -1/10^20", "-100", "100", "[]");
        numeric("exp(cot(x)) = 0", "-10", "10", "[]");
        numeric("(sqrt(x) + 7/10)^3 = 0", "0", "5", "[]");
        numeric("sinh(abs(x)) = x", "-pi", "4", "[\"0.0\"]");
        numeric("abs(sqrt(x)) = 0", "-pi", "4", "[\"0.0\"]");
        numeric("-abs(sqrt(x)) = 0", "-pi", "4", "[\"0.0\"]");
        numeric("sin(exp(log(x))) = 1", "-5", "2", "[\"1.5707963267949\"]");
        numeric("x^2 - 2/5*x - 72/5 = 0", "-pi", "4", "[\"4.0\"]");
        numeric("x + log(x) - log(x) = -1", "-5", "5", "[]");
        numeric("x + log(x) - log(x) = 1", "-5", "5", "[\"1.0\"]");
        numeric("x + log(x, 2) - log(x, 2) = -1", "-5", "5", "[]");
        numeric("x + sqrt(x)^2 = -2", "-5", "5", "[]");
        numeric("x*sqrt(x)/sqrt(x) = -1", "-5", "5", "[]");
        numeric("x*sqrt(x)/sqrt(x) = 0", "-pi", "4", "[]");
        numeric("x + asin(x) - asin(x) = 2", "-5", "5", "[]");
        numeric("x + atanh(x) - atanh(x) = 2", "-5", "5", "[]");
        numeric("x + acosh(x) - acosh(x) = -2", "-5", "5", "[]");
        numeric("x + asec(x) - asec(x) = 1/2", "-5", "5", "[]");
        numeric("x + lambertw(x) - lambertw(x) = -2", "-5", "5", "[]");
        numeric("x + lambertw(x, -1) - lambertw(x, -1) = 1", "-5", "5", "[]");
        numeric("x + gamma(x) - gamma(x) = -2", "-5", "5", "[]");
        numeric("x + gamma(x) - gamma(x) = -1/2", "-5", "5", "[\"-0.5\"]");
        numeric("x + factorial(x) - factorial(x) = -2", "-5", "5", "[]");
        numeric("x + tan(x) - tan(x) = pi/2", "-5", "5", "[]");
        numeric("x + cot(x) - cot(x) = pi", "-5", "5", "[]");
        numeric("(1 - sin(x))*tan(x) = 0", "1", "2", "[]");
        numeric("x + acos(x/3 - 1/2) = acos(-1/2)", "-1.1", "1.3", "[\"0.0\"]");
        numeric("log(x) = -30", "1/10^14", "1", "[\"9.35762296884017e-14\"]");
        numeric("log(x - 1) = -15", "1 + 1/10^9", "2", "[\"1.00000030590232\"]");
        numeric("x*asin(3 - x^2)/asin(3 - x^2) = sqrt(2)", "-5", "5", "[\"1.4142135623731\"]");
        numeric("x^2 - 2 + tan(sqrt(x^2 - 2)) - tan(sqrt(x^2 - 2)) = 0", "0", "5", "[\"1.4142135623731\"]");
        numeric("x^2 + log(sqrt(x^2 - 2)) - log(sqrt(x^2 - 2)) = 2", "-5", "5", "[]");
        numeric("x + (abs(x) - 1)^x - (abs(x) - 1)^x = -1", "-5", "5", "[]");
        numeric("x + (abs(x) - 1)^x - (abs(x) - 1)^x = 1", "-5", "5", "[\"1.0\"]");
        numeric("log(cot(x)) = 4", "0", "1", "[\"0.0183135912300817\"]");
        numeric("x + x^pi - x^pi = -2", "-5", "5", "[]");
        numeric("x + x^(-pi) - x^(-pi) = 0", "-5", "4", "[]");
        numeric("x + x^x - x^x = -1/2", "-5", "5", "[]");
        numeric("x + (-2)^x - (-2)^x = 1/2", "-5", "5", "[]");
        numeric("x + x^x - x^x = -2", "-5", "5", "[\"-2.0\"]");
        numeric("x^3 + 8 + x^x - x^x = 0", "-5", "5", "[\"-2.0\"]");
        numeric("x + log(x - 1) - log(x - 1) = 1 + 1/10^12", "0", "3", "[\"1.000000000001\"]");
        numeric("x + x^(1/3) - x^(1/3) = -2", "-5", "5", "[\"-2.0\"]");
        numeric("x^2 - 2 + sqrt(x^2 - 2)^2 = 0", "-5", "5", "[\"-1.4142135623731\",\"1.4142135623731\"]");
        numeric("x^3 - 2*10^12 + sqrt(x^3 - 2*10^12)^2 = 0", "1", "20000", "[\"12599.2104989487\"]");
        numeric("x^2 - 2 + log(x^2 - 2) - log(x^2 - 2) = 0", "-5", "5", "[]");
        numeric("x - 10^4*sqrt(2) + log(x - 10^4*sqrt(2)) - log(x - 10^4*sqrt(2)) = 0", "14142.1", "14142.2", "[]");
        numeric("lambertw(x) = 1", "0", "5", "[\"2.71828182845905\"]");
        numeric("lambertw(x) = -1/2", "-2", "2", "[\"-0.303265329856317\"]");
        numeric("lambertw(x) = -1", "-2", "2", "[\"-0.367879441171442\"]");
        numeric("lambertw(x) = -2", "-2", "2", "[]");
        numeric("lambertw(x) = 1", "-5", "-1", "[]");
        numeric("lambertw(x, -1) = -2", "-2", "2", "[\"-0.270670566473225\"]");
        numeric("lambertw(x, -1) = -30", "-1", "1", "[\"-2.80728689065205e-12\"]");
        numeric("lambertw(x, -1) = 1", "-2", "2", "[]");
        numeric("sqrt(x) + lambertw(x) = 3", "-5", "5", "[\"3.49733138553706\"]");
        numeric("lambertw(lambertw(x)) = 1/2", "-5", "5", "[\"1.87989035774004\"]");
        numeric("x = lambertw(1)", "0", "1", "[\"0.567143290409784\"]");
        numeric("x + lambertw(x) = 1 + lambertw(x)", "-5", "5", "[\"1.0\"]");
        numeric("x + lambertw(x) = -1 + lambertw(x)", "-5", "5", "[]");
        numeric("gamma(sqrt(x)) = 2", "-5", "-1", "[]");
        numeric("2x^2/x = 0", "-1", "1", "[]");
        numeric("sqrt(2x)^2 = -4", "-5", "5", "[]");
        numeric("x + loggamma(x) - loggamma(x) = 0", "-5", "5", "[]");
        numeric("x + loggamma(x) - loggamma(x) = 2", "-5", "5", "[\"2.0\"]");
        numeric("x^x^x^x = 1", "1/2", "3/2", "[\"1.0\"]");
        numeric("x^x^x^x = 1", "-1", "-1/2", "[]");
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
             {"zeta(x) = 2", "0", "4", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"factorial(x) = 2", "0", "5", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x + f(x) - f(x) = 1", "-5", "5", MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"x + sqrt(a*x) - sqrt(a*x) = 3", "-5", "5", MATHSDK_STATUS_NOT_IMPLEMENTED},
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
                 {"2*x**(1/3)", "-3", "3", 1},
                 {"atan(1/floor(x))", "-2.5", "2.5", 5},
                 {"sqrt(x)*sqrt(x - 1)", "-3", "3", 2},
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
        const auto starts_at = [&](const char *expression, const char *lower, double expected) {
            const auto stretches = sample(expression, lower, "8");
            return !stretches.empty() && std::abs(stretches[0].front().second - expected) < 1e-12;
        };
        check(starts_at("lambertw(x)", "0", 0), "sample draws lambertw");
        check(!sample("x^0.2", "-2", "-1").empty(), "sample draws the odd root of a negative number");
        check(sample("lambertw(x)", "-5", "-1").empty(), "sample leaves out lambertw where it is not real");
        check(starts_at("2*x**(1/3)", "-8", -4), "sample takes the real root of a negative number in a product");
        check(starts_at("sqrt(x)*sqrt(x - 9)", "-16", -20), "sample multiplies two roots that are not real");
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
             {"zeta(x)", "0", "4", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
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
             {"exp(x)", "1000.0"}, {"2*x", "1e400"}}) {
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
             {"9**99999", 20, "1.9801651964581312744e+95423"},
             {"factorial(30)", 5, "2.6525e+32"},
             {"exp(pi*sqrt(163))", 40, "262537412640768743.9999999999992500725972"},
             {"exp(pi*sqrt(163)) - 640320^3 - 744", 10, "-7.499274028e-13"},
             {"E", 20, "2.7182818284590452354"},
             {"log(10)", 20, "2.302585092994045684"},
             {"atan(1)*4 - pi + 1", 5, "1"},
             {"(1 - pi)^(1/3)", 12, "-1.28897834971"},
             {"floor(exp(1)) - 2", 10, "0"},
             {"lambertw(1)", 40, "0.5671432904097838729999686622103555497538"},
             {"acot(-2)", 30, "2.67794504458898712224838715182"},
             {"acot(10^12)", 15, "1e-12"},
             {"lambertw(-1/10, -1)", 40, "-3.577152063957297218409391963511994880402"},
             {"lambertw(-exp(-1) + 10^(-60))", 34, "-0.9999999999999999999999999999976684"},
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
             {"lambertw(-1/2)", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"lambertw(1, -1)", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"9**(9**9)", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"gamma(1/3)", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"tanh(1000) - 1", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
             {"sqrt(10^400 + 1) - 10^200", 10, MATHSDK_STATUS_NOT_IMPLEMENTED},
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
    expect_trace("limit where only one side has values", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("sqrt(x)", "x", "0", 0, r, s, e);
    }, "0", {"one_sided_domain", "direct_substitution"});
    expect_trace("limit from the only side that has values, by growth", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("x*log(x)", "x", "0", 0, r, s, e);
    }, "0", {"one_sided_domain", "product_as_quotient", "lhopital_rule"});
    expect_trace("limit of 0**0 is not a substitution", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("x**x", "x", "0", 0, r, s, e);
    }, "1", {"one_sided_domain", "power_as_exponential", "lhopital_rule"});
    expect_trace("limit from the side that was asked for", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("sqrt(x)", "x", "0", 1, r, s, e);
    }, "0", {"direct_substitution"});
    for (const auto &[expression, target, told] : std::initializer_list<std::array<const char *, 3>>{
             {"sqrt(x)", "0",
              R"j([{"before":"Limit(sqrt(x), x, 0)","after":"Limit(sqrt(x), x, 0, 1)","rule":"one_sided_domain","operand":"x >= 0","data":{"point":"0","direction":1,"value":"0"}},{"before":"Limit(sqrt(x), x, 0, 1)","after":"0","rule":"direct_substitution"}])j"},
             {"log(2 - x)", "2", R"j("operand":"-x + 2 > 0","data":{"point":"2","direction":-1,"value":"-oo"}})j"},
             {"1/sqrt(x)", "0", R"j("operand":"x > 0")j"},
             {"sqrt(x)/x", "0", R"j("operand":"x > 0")j"},
             {"x**x", "0", R"j("operand":"x > 0")j"},
             {"(x**2 - 4)/(x - 2) + log(x - 2) - log(x - 2)", "2",
              R"j({"before":"Limit(x + 2, x, 2, 1)","after":"4","rule":"direct_substitution"}])j"},
         }) {
        char *value = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_limit_steps(expression, "x", target, 0, &value, &steps, &error);
        const std::string trace = steps == nullptr ? "" : steps;
        check(trace.find(told) != std::string::npos, std::string("the side of ") + expression + ": " + trace);
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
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
    expect_trace("limit by derivatives", [](char **r, char **s, char **e) {
        return math_sdk_limit_steps("(exp(x) - 1 - x)/x^2", "x", "0", 0, r, s, e);
    }, "1/2", {"indeterminate_form", "lhopital_rule", "indeterminate_form", "lhopital_rule", "direct_substitution"});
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
        return math_sdk_derivative_steps("gamma(x)", "x", 1, r, s, e);
    }, "gamma(x)*polygamma(0, x)", {"differentiate"});
    expect_trace("linear system with letters", [](char **r, char **s, char **e) {
        return math_sdk_solve_linear_system_steps("a*x + b*y = p; c*x + d*y = q", "x,y", r, s, e);
    }, R"json({"x":"(-b*q + d*p)/(a*d - b*c)","y":"(a*q - c*p)/(a*d - b*c)"})json", {"cramer_rule", "parameter_conditions"});
    {
        char *result = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_linear_system_steps("x + a*y = 1; x - y = 2", "x,y", &result, &steps, &error);
        const std::string shown = steps == nullptr ? "" : steps;
        check(
            shown.find("x = (2*a + 1)/(a + 1) if a != -1, y = -1/(a + 1) if a != -1") != std::string::npos,
            "linear system with a letter says when it holds: " + shown
        );
        math_sdk_free_string(result);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_trace("derivative of an absolute value", [](char **r, char **s, char **e) {
        return math_sdk_derivative_steps("x*abs(x)", "x", 1, r, s, e);
    }, "2*abs(x)", {"absolute_value_rule", "product_rule"});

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

        math_sdk_series_steps("sqrt(sqrt(x + 5) + sqrt(x))", "x", "1", 5, &value, &steps, &error);
        check(steps != nullptr && std::string(steps).find("assemble_series") != std::string::npos, "series steps with nested roots end");
        math_sdk_free_string(value);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
        value = steps = error = nullptr;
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
            pole_trace.find("\"expression\":\"x**(-8)\",\"value\":\"oo\"") != std::string::npos,
            "the limit trace tells the part that has a pole: " + pole_trace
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
    }, "3", {"divide_by_highest_power", "limit_of_each_part"});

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
        for (const auto &[equation, order, fragment] : std::initializer_list<std::tuple<const char *, int, const char *>>{
                 {"x**2 + y**2 = 1", 1, "\"after\":\"2*y*Derivative(y, x) + 2*x = 0\",\"rule\":\"differentiated_sides\",\"parts\":[3,4]"},
                 {"x**2 + y**2 = 1", 1, "\"after\":\"2*y*Derivative(y, x) = -2*x\",\"rule\":\"gather_derivative\""},
                 {"x**2 + y**2 = 1", 1, "\"rule\":\"divide_both_sides\",\"operand\":\"2*y\""},
                 {"x**2 + y**2 = 1", 1, "\"after\":\"Derivative(y, x) = -x/y\",\"rule\":\"simplify\"}]"},
                 {"x**3 + y**3 = 6*x*y", 1, "\"after\":\"Derivative(y, x)*(3*y**2 - 6*x) = -3*x**2 + 6*y\",\"rule\":\"common_factor\""},
                 {"x = sin(y)", 1, "\"after\":\"cos(y)*Derivative(y, x) = 1\",\"rule\":\"gather_derivative\""},
                 {"0.5*x**2 + y**2 = 1", 1, "\"rule\":\"decimals_to_fractions\""},
                 {"x**2 + y**2 = 1", 2, "\"rule\":\"substitute_derivative\",\"operand\":\"Derivative(y, x) = -x/y\""},
                 {"x**2 + y**2 = 1", 2, "\"after\":\"Derivative(y, x, x) = -1/y**3\",\"rule\":\"use_equation\",\"operand\":\"x**2 + y**2 = 1\"}]"},
             }) {
            contains(equation, [equation = equation, order = order](char **r, char **s, char **e) {
                return math_sdk_implicit_derivative_steps(equation, "x", "y", order, r, s, e);
            }, fragment);
        }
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
        for (const char *part : {
                 "\"after\":\"(-y + 5)*y = 6\",\"rule\":\"substitute_expression\",\"operand\":\"x = -y + 5\"",
                 "\"before\":\"x*y = 6, x + y = 5\",\"after\":\"x = 2, y = 3, x = 3, y = 2\",\"rule\":\"pair_solutions\"",
             }) {
            contains("system", [](char **r, char **s, char **e) {
                return math_sdk_solve_nonlinear_system_steps("x*y = 6; x + y = 5", "x,y", r, s, e);
            }, part);
        }
        contains("a sum inside a logarithm", [](char **r, char **s, char **e) {
            return math_sdk_solve_nonlinear_system_steps("log(x) + log(y) = 0; x + y = 2", "x,y", r, s, e);
        }, "\"after\":\"log(-y + 2) + log(y) = 0\"");
        contains("integration by parts parts", [](char **r, char **s, char **e) {
            return math_sdk_integral_steps("x*exp(x)", "x", nullptr, nullptr, r, s, e);
        }, "\"rule\":\"integration_by_parts\",\"parts\":[0,1],\"data\":{\"u\":\"x\",\"dv\":\"exp(x)\"}}");
        for (const auto &[integrand, data] : std::vector<std::pair<const char *, const char *>>{
                 {"log(x)", "{\"u\":\"log(x)\",\"dv\":\"1\"}"},
                 {"log(x)**2", "{\"u\":\"log(x)**2\",\"dv\":\"1\"}"},
                 {"x*log(x)", "{\"u\":\"log(x)\",\"dv\":\"x\"}"},
                 {"atan(x)", "{\"u\":\"atan(x)\",\"dv\":\"1\"}"},
                 {"(x**2 + 1)*cos(2*x)", "{\"u\":\"x**2 + 1\",\"dv\":\"cos(2*x)\"}"},
                 {"exp(sqrt(x))", "{\"u\":\"u\",\"dv\":\"exp(u)\"}"},
             }) {
            contains(std::string("u and dv of ") + integrand, [integrand = integrand](char **r, char **s, char **e) {
                return math_sdk_integral_steps(integrand, "x", nullptr, nullptr, r, s, e);
            }, std::string("\"data\":") + data);
        }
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
    expect_result("log(sqrt(2)/2)", "(-1/2)*log(2)");
    expect_result("exp(log(2))", "2");
    expect_result("exp(-2*log(3))", "1/9");
    expect_result("exp(log(x))", "exp(log(x))");
    expect_result("log(6)", "log(6)");
    expect_trace("logarithm of a power", [](char **r, char **s, char **e) {
        return math_sdk_evaluate_steps("(log(8)/log(2))", r, s, e);
    }, "3", {"log_of_power", "divide"});

    expect_equivalent("2*(x + 1)", "2*x + 2", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent_error("acot(x)", "pi/2 - atan(x)", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_equivalent("acot(x)", "atan(1/x)", "{\"equivalent\":false,\"differ_at\":[\"0\"]}");
    expect_result("acot(-1)", "(3/4)*pi");
    expect_result("acot(-1.0)", "2.35619449019234");
    expect_result("acot(1000.0)", "0.000999999666666867");
    expect_result("acot(-oo)", "pi");
    expect_result("acot(oo)", "0");
    expect_substitute("acot(x)", "x", "-2.0", "2.67794504458899");
    expect_numeric("acot(-2)", 2.677945044588987);
    expect_integral("acot(x)", "x", "-1", "1", "pi");
    expect_equivalent("(x^2 - 1)/(x - 1)", "x + 1", "{\"equivalent\":true,\"differ_at\":[\"1\"]}");
    expect_equivalent("1/x + 1/(x - 2)", "(2*x - 2)/(x*(x - 2))", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("x^2/x^(3/2)", "sqrt(x)", "{\"equivalent\":true,\"differ_at\":[\"0\"]}");
    expect_equivalent("sqrt(2*x)/(x*(x + 2))", "x", "{\"equivalent\":false,\"differ_at\":[\"-2\",\"0\"]}");
    expect_equivalent("1/(x^2 - 1)", "1", "{\"equivalent\":false,\"differ_at\":[\"-1\",\"1\"]}");
    expect_equivalent("x/(x^2 + 1)", "x/(1 + x^2)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("(x + 1)^2", "x^2 + 1", "{\"equivalent\":false,\"differ_at\":[]}");
    expect_equivalent("x + 1", "x - 1", "{\"equivalent\":false,\"differ_at\":[]}");
    expect_equivalent("sqrt(8)", "2*sqrt(2)", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent("0.1*x + 0.2*x", "0.3*x", "{\"equivalent\":true,\"differ_at\":[]}");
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
    expect_equivalent("1/(sqrt(18)*x - 3*sqrt(2)*x + 2)", "1/2", "{\"equivalent\":true,\"differ_at\":[]}");
    expect_equivalent_error("1/(exp(x) + 1)", "exp(-x)/(1 + exp(-x))", "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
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
        return math_sdk_solve_steps("sin(x) = 0", "x", r, s, e);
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

    // What cancels while parsing still says where the equation has a value.
    for (const auto &[equation, roots] : std::initializer_list<std::pair<const char *, const char *>>{
             {"2x**2/x = 0", "[]"},
             {"2x**3/x = 8", "[\"2\",\"-2\"]"},
             {"sqrt(2x)**2 = -4", "[]"},
             {"x + log(2x) - log(2x) = -1", "[]"},
             {"x + gamma(x) - gamma(x) = -2", "[]"},
             {"x + gamma(x) - gamma(x) = -1/2", "[\"-1/2\"]"},
             {"x**2 + gamma(x) - gamma(x) = 1", "[\"1\"]"},
             {"x + loggamma(x) - loggamma(x) = 0", "[]"},
             {"x + loggamma(x) - loggamma(x) = 2", "[\"2\"]"},
             {"x + f(a) - f(a) = 1", "[\"1\"]"},
             {"(x - 3)/(x - a) = 0", "[\"3\"]"},
             {"x + sqrt(x - a) - sqrt(x - a) = a + 1", "[\"a + 1\"]"},
             {"x + sqrt(a*x) - sqrt(a*x) = 0", "[\"0\"]"},
             {"0.5*x**3 + 0.6*x**2 + 0.1*x - 0.18 = 0",
              "[\"0.414331766691562\",\"-0.807165883345781 + 0.466210434977865*I\","
              "\"-0.807165883345781 - 0.466210434977865*I\"]"},
         }) {
        expect_solve_exact(equation, roots);
    }
    for (const auto *equation : {
             "x + zeta(x) - zeta(x) = 1", "x + f(x) - f(x) = 1", "x + sqrt(a*x) - sqrt(a*x) = 3",
             "x + log(a*x) - log(a*x) = 3", "sqrt(x)**2 = a", "(x + 1)**(10**5) = 1", "(x + 1)**(9**9) = 0",
         }) {
        expect_solve_error(equation, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_trace("solve says what the letters of a cancelled denominator need", [](char **r, char **s, char **e) {
        return math_sdk_solve_steps("(x - 3)/(x - a) = 0", "x", r, s, e);
    }, "[\"3\"]", {"domain_restriction", "clear_denominators", "verify_solution", "parameter_conditions"});
    for (const auto &[equation, told] : std::initializer_list<std::pair<const char *, const char *>>{
             {"a*x = b", "x = b/a if a != 0"},
             {"a*x + b = 0", "x = -b/a if a != 0"},
             {"a*x = a", "x = 1 if a != 0"},
             {"(a + b)*x = a + b", "x = 1 if a + b != 0"},
             {"(a + b)*x**2 = a + b", "x = 1 if a + b != 0"},
             {"0.5*a*x = 1.2", "x = 2.4/a if a != 0"},
             {"0.5*a*x**2 = 2", "x = 2/sqrt(a) if a != 0"},
             {"a*x**2 = a", "x = -1 if a != 0, x = 1 if a != 0"},
             {"(a*x - 1)*(x - 2) = 0", "x = a**(-1) if a != 0, x = 2"},
             {"a*x**2 + b*x + c = 0", "- 4*c/a) if a != 0, x = "},
             {"a/x = b", "x = a/b if a != 0 and b != 0"},
             {"(x**2 - a)/(x - 1) = 0", "x = sqrt(a) if a != 1, x = -sqrt(a)"},
             {"(x**2 - a)/(x + 1) = 0", "x = sqrt(a), x = -sqrt(a) if a != 1"},
             {"(x**2 - 2*x - a)/(x - 3) = 0", "x = 1 + (1/2)*sqrt(4*a + 4) if a != 3"},
             {"(x - 3)/(x - sqrt(a)) = 0", "x = 3 if a >= 0 and a != 9"},
             {"(a**2 - x)/(a - 1) = 0", "x = a**2 if a != 1"},
             {"x/a = b", "x = a*b if a != 0"},
             {"a*x/a = 3", "x = 3 if a != 0"},
             {"x**2 = a", nullptr},
             {"x + 1/a = 2", nullptr},
             {"x + a = 2", nullptr},
         }) {
        char *result = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps(equation, "x", &result, &steps, &error);
        const std::string solved = steps == nullptr ? "" : steps;
        const bool is_told = solved.find("parameter_conditions") != std::string::npos;
        check(
            told == nullptr ? !solved.empty() && !is_told : is_told && solved.find(told) != std::string::npos,
            std::string("conditions of solve for ") + equation + ": " + solved
        );
        math_sdk_free_string(result);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    {
        char *result = nullptr;
        char *steps = nullptr;
        char *error = nullptr;
        math_sdk_solve_steps("(x - 3)/(x - a) = 0", "x", &result, &steps, &error);
        const std::string solved = steps == nullptr ? "" : steps;
        check(solved.find("\"after\":\"x = 3 if a != 3\"") != std::string::npos, "solve with a condition: " + solved);
        math_sdk_free_string(result);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);

        math_sdk_solve_linear_system_steps(
            "x + 1/(x - a) - 1/(x - a) = 2; x + y = 5", "x,y", &result, &steps, &error
        );
        const std::string system = steps == nullptr ? "" : steps;
        check(
            system.find("\"after\":\"x = 2 if a != 2, y = 3 if a != 2\"") != std::string::npos,
            "linear system with a condition: " + system
        );
        math_sdk_free_string(result);
        math_sdk_free_string(steps);
        math_sdk_free_string(error);
    }
    expect_inequality("sqrt(2x)**2 < 4", intervals_json({{"0", "2", true, false}}));
    expect_inequality("x + loggamma(x) - loggamma(x) > -3", intervals_json({{"0", "oo", false, false}}));
    for (const auto *inequality : {
             "x + gamma(x) - gamma(x) > -3", "x + f(x) - f(x) > -3", "x + 1/(x - a) - 1/(x - a) > 3", "x**(9**9) > 1",
         }) {
        expect_inequality_error(inequality, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_trigonometric("sin(x) + loggamma(sin(x)) - loggamma(sin(x)) = 0", "[]");
    for (const auto *equation : {
             "f(sin(x)) = 1", "sin(x) + sqrt(a*sin(x)) - sqrt(a*sin(x)) = 1",
             "sin(x) + 1/(sin(x) - a) - 1/(sin(x) - a) = 1", "sin(x)**1000001 = 1", "sin(x)**(9**9) = 1",
             "exp(1000000*(sin(x) - 1)) + sin(x) = 2", "sin(1001*x) = cos(x)", "sin(x/100001) = cos(x)",
             "sin((9**9)*x) = cos(x)", "sqrt(sin(100001*x)) = cos(x)", "sin(1000*sin(x)) = 1/2",
         }) {
        expect_trigonometric_error(equation, "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_parametric("x + loggamma(x) - loggamma(x) = a", parametric_json({{"a", {"a > 0"}}}));
    expect_parametric("2x**2/x = a", parametric_json({{"(1/2)*a", {"a != 0"}}}));
    expect_parametric("x**(1/100000000) = a", parametric_json({{"a**100000000", {"a >= 0"}}}));
    expect_parametric_error("x + gamma(x) - gamma(x) = a", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_parametric_error("x**(9**9) = a", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_linear_system_contains(
        "x + log(x) - log(x) + y = 0; x - y = 4", "x,y", {"\"x\":\"2\"", "\"y\":\"-2\""}
    );
    for (const auto *system : {
             "x + log(x) - log(x) + y = 0; x - y = -4", "x + gamma(x) - gamma(x) + y = 0; x - y = -4",
             "x**2/x + y = 2; x - y = -2", "2x**2/x + y = 2; x - y = -2",
         }) {
        expect_linear_system_error(system, "x,y", MATHSDK_STATUS_DOMAIN_ERROR);
    }
    for (const auto *system : {
             "x + f(x) - f(x) + y = 0; x - y = 4", "x + y + log(x) - log(x) = 1; 2*x + 2*y = 2",
             "x + log(x) - log(x) + y = a; x - y = 0",
         }) {
        expect_linear_system_error(system, "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_system("x + gamma(x) - gamma(x) = -2; x*y = 4", "[]");
    expect_system("x + gamma(x) - gamma(x) = 2; x*y = 4", pairs_json({{"2", "2"}}));
    expect_system("x + loggamma(x) - loggamma(x) = -2; x*y = 4", "[]");
    expect_system_error("x + f(x) - f(x) = 2; x*y = 4", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_system_error("x + sqrt(a*x) - sqrt(a*x) = 2; x*y = 4", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_system_error("x**(9**9) + y = 1; x - y = 2", "x,y", MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("x**(9**9)", "x", "2", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit_error("(1/x)**(9**9)", "x", "2", 0, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_limit("x**(9**9)", "x", "0", 0, "0");
    expect_series_error("x**(9**9)", "x", "2", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_error("(2 + sin(x))**(9**9)", "x", "0", 3, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_error("sqrt(x)/sqrt(x**2)", "x", "0", 1, MATHSDK_STATUS_NOT_IMPLEMENTED);
    expect_series_contains("cos(x)**(9**9)", "x", "0", 3, {"(-387420489/2)*x**2"});
    expect_error("2**x*2**(10**9 - x)", MATHSDK_STATUS_NOT_IMPLEMENTED);
    const auto around = [](const char *open, int times, const char *close) {
        std::string text;
        for (int i = 0; i < times; ++i) {
            text += open;
        }
        text += "x";
        for (int i = 0; i < times; ++i) {
            text += close;
        }
        return text;
    };
    for (const auto &[open, close] : std::initializer_list<std::pair<const char *, const char *>>{
             {"sin(", ")"}, {"(", ")"}, {"-", ""}, {"x**", ""}, {"", "+x"},
         }) {
        const auto deep = around(open, 5000, close);
        const auto equation = "sin(x)*(" + deep + ") = 0";
        expect_error(deep.c_str(), MATHSDK_STATUS_NOT_IMPLEMENTED);
        expect_solve_error((deep + " = 1").c_str(), "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
        expect_trigonometric_error(equation.c_str(), "x", MATHSDK_STATUS_NOT_IMPLEMENTED);
    }
    expect_result(around("(", 90, ")").c_str(), "x");
    expect_result(around("", 900, "+x").c_str(), "901*x");

    if (failures == 0) {
        std::cout << "MathSDK native tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
