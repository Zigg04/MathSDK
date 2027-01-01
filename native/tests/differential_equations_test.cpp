#include "mathsdk/math_sdk.h"

#include <iostream>
#include <string>
#include <vector>

namespace
{

int failures = 0;

void check(bool condition, const std::string &message)
{
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

struct Answer
{
    MathSdkStatus status;
    std::string value;
    std::string steps;
};

Answer solve(const char *equation, const char *x0 = nullptr, const char *y0 = nullptr)
{
    char *value = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    Answer out{math_sdk_ode_solve_steps(equation, "x", "y", x0, y0, &value, &steps, &error), "", ""};
    out.value = value != nullptr ? value : "";
    out.steps = steps != nullptr ? steps : "";
    check((error == nullptr) == (out.status == MATHSDK_STATUS_OK), "an error only without a result");
    math_sdk_free_string(value);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
    return out;
}

struct Case
{
    const char *equation;
    const char *x0;
    const char *y0;
    std::vector<const char *> parts;
};

const std::vector<Case> cases{
    {"Derivative(y, x) = x*y", nullptr, nullptr, {
        R"~("implicit":"log(abs(y)) = (1/2)*x**2 + C","constant":"C")~",
        R"~("value":"C*exp((1/2)*x**2)","conditions":[])~",
        R"~("constant_solutions":["0"])~",
    }},
    {"Derivative(y, x) = x*y", "0", "3", {
        R"~("constant":null)~", R"~("value":"3*exp((1/2)*x**2)")~", R"~("constant_solutions":[])~",
    }},
    {"Derivative(y, x) = -x/y", nullptr, nullptr, {
        R"~("value":"sqrt(-x**2 + 2*C)","conditions":["(-1/2)*x**2 + C >= 0"])~",
        R"~("value":"-sqrt(-x**2 + 2*C)")~",
    }},
    {"Derivative(y, x) = y**2", "0", "1", {R"~("value":"-1/(x - 1)","conditions":["x - 1 != 0"])~"}},
    {"Derivative(y, x) = k*y", nullptr, nullptr, {R"~("value":"C*exp(k*x)")~"}},
    // y = 0 is lost in y' = x, and it is not one where the equation divides by y.
    {"y*Derivative(y, x) = x*y", nullptr, nullptr, {R"~("constant_solutions":["0"])~", R"~("value":"(1/2)*x**2 + C")~"}},
    {"y*Derivative(y, x) = x*y", "0", "1", {R"~("value":"(1/2)*x**2 + 1")~"}},
    {"x*y*Derivative(y, x) = y**2 - y", nullptr, nullptr, {R"~("constant_solutions":["0","1"])~"}},
    {"Derivative(y, x)/y = x", nullptr, nullptr, {R"~("constant_solutions":[])~"}},
    {"Derivative(y, x) = y**2/y", nullptr, nullptr, {R"~("constant_solutions":[])~"}},
    {"Derivative(y, x) = sqrt(y)**2", nullptr, nullptr, {R"~("value":"C*exp(x)","conditions":["C >= 0"])~"}},
    // The letter of the constant is one that the equation does not have.
    {"Derivative(y, x) = C*y", nullptr, nullptr, {R"~("constant":"K")~"}},
};

// The steps in the order of the names, which may have others between them.
void check_steps(const Answer &answer, const std::vector<const char *> &rules, const std::string &name)
{
    std::size_t at = 0;
    for (const auto *rule : rules) {
        at = answer.steps.find("\"rule\":\"" + std::string(rule) + "\"", at);
        check(at != std::string::npos, name + " has no step " + rule + " in its place: " + answer.steps);
        if (at == std::string::npos) {
            return;
        }
    }
}

} // namespace

int main()
{
    for (const auto &[equation, x0, y0, parts] : cases) {
        const auto answer = solve(equation, x0, y0);
        check(answer.status == MATHSDK_STATUS_OK, std::string(equation) + " is not solved");
        for (const auto *part : parts) {
            check(answer.value.find(part) != std::string::npos, std::string(equation) + " has no " + part + ": " + answer.value);
        }
    }
    check(solve("Derivative(y, x) = x + y").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "an equation that is not separable");
    // y = 0 and y = x**3/27 go through the same point.
    check(solve("Derivative(y, x) = y**(2/3)", "0", "0").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "two solutions");
    check(solve("y*Derivative(y, x) = x*y", "0", "0").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "y = 0 and y = x**2/2");
    check(solve("Derivative(y, x) = sqrt(y)**2", "0", "-1").status == MATHSDK_STATUS_DOMAIN_ERROR, "the root of a negative number");
    check(solve("Derivative(y, x) = y/x", "0", "1").status == MATHSDK_STATUS_DOMAIN_ERROR, "no value at the initial point");
    check(solve("Derivative(y, x) = x*y", "0").status == MATHSDK_STATUS_INVALID_ARGUMENT, "one initial value alone");
    check(solve("x*y").status == MATHSDK_STATUS_INVALID_ARGUMENT, "no equation");
    check_steps(
        solve("x*Derivative(y, x) = y", "1", "2"),
        {"isolate_derivative", "separate_variables", "integrate_both_sides", "use_initial_condition"},
        "x*y' = y"
    );
    check_steps(
        solve("Derivative(y, x) = x*y + y"),
        {"write_as_product", "constant_solutions", "separate_variables", "integrate_both_sides", "remove_logarithms"},
        "y' = x*y + y"
    );
    if (failures == 0) {
        std::cout << "Differential equations passed\n";
    }
    return failures == 0 ? 0 : 1;
}
