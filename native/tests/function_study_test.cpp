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

Answer study(const char *function)
{
    char *value = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    Answer out{math_sdk_study_steps(function, "x", &value, &steps, &error), "", ""};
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
    const char *function;
    std::vector<const char *> parts;
};

const std::vector<Case> cases{
    {"(x**2 - 9)/(x - 3)", {
        R"("discontinuities":[{"x":"3","kind":"removable","left":"6","right":"6"}])",
        R"("vertical_asymptotes":[],"asymptotes":[{"line":"x + 3","toward":"oo"},{"line":"x + 3","toward":"-oo"}])",
        R"("symmetry":"none")",
        R"("unknown":[])",
    }},
    {"abs(x - 2)/(x - 2)", {
        R"("discontinuities":[{"x":"2","kind":"jump","left":"-1","right":"1"}])",
        R"("constant":[{"lower":"-oo","upper":"2","lower_closed":false,"upper_closed":false},{"lower":"2")",
    }},
    {"1/x", {
        R"("discontinuities":[{"x":"0","kind":"infinite","left":"-oo","right":"oo"}])",
        R"("y_intercept":null,"zeros":[])",
        R"("symmetry":"odd")",
    }},
    // A hole only on one side of 0 takes the symmetry of x**2 away.
    {"x**2*(x - 1)/(x - 1)", {R"("symmetry":"none")", R"("minima":[{"x":"0","y":"0"}])"}},
    {"x**4", {
        R"("concave_up":[{"lower":"-oo","upper":"oo","lower_closed":false,"upper_closed":false}])",
        R"("inflections":[])",
    }},
    // A corner is not an inflection, and a vertical tangent is.
    {"abs(x**2 - 1)", {R"("minima":[{"x":"-1","y":"0"},{"x":"1","y":"0"}])", R"("inflections":[])"}},
    // Nor does the graph curve up across one.
    {"x**2 - abs(x)", {
        R"("concave_up":[{"lower":"-oo","upper":"0","lower_closed":false,"upper_closed":false},{"lower":"0","upper":"oo")",
    }},
    {"cos(x) + abs(sin(x))", {
        R"("concave_up":[{"lower":"(3/4)*pi","upper":"pi","lower_closed":false,"upper_closed":false},{"lower":"pi","upper":"(5/4)*pi")",
    }},
    {"x**(1/3)", {R"("symmetry":"odd")", R"("inflections":[{"x":"0","y":"0"}])", R"("maxima":[],"minima":[])"}},
    {"sqrt(4 - x**2)", {
        R"("domain":[{"lower":"-2","upper":"2","lower_closed":true,"upper_closed":true}])",
        R"("maxima":[{"x":"0","y":"2"}],"minima":[])",
    }},
    {"x*log(x)", {R"~("minima":[{"x":"exp(-1)","y":"-exp(-1)"}])~", R"("vertical_asymptotes":[])"}},
    {"1/(1 + exp(1/x))", {R"("kind":"jump","left":"1","right":"0")", R"({"line":"1/2","toward":"oo"})"}},
    {"sin(x)**2", {R"("period":"pi","symmetry":"even")", R"("maxima":[{"x":"(1/2)*pi","y":"1"}])"}},
    {"sin(1 - x)", {R"("period":"2*pi")", R"("zeros":["1","1 + pi"])"}},
    {"sin(x)**2 + cos(x)**2", {R"("period":null)", R"("asymptotes":[{"line":"1","toward":"oo"})"}},
    {"sec(x)", {R"("maxima":[{"x":"pi","y":"-1"}],"minima":[{"x":"0","y":"1"}])"}},
    {"0.5*x**2 - 0.3*x", {R"("minima":[{"x":"0.3","y":"-0.045"}])"}},
    {"sin(x)/x", {R"("kind":"removable","left":"1","right":"1")", R"("unknown":["zeros","monotonicity","concavity"])"}},
};

void check_steps()
{
    const auto steps = study("x**3 - 3*x").steps;
    std::size_t at = 0;
    for (const auto *rule : {
             "function_domain", "function_symmetry", "y_intercept", "x_intercepts", "first_derivative",
             "monotonicity", "local_maximum", "local_minimum", "second_derivative", "concavity", "inflection_point"
         }) {
        const auto found = steps.find("\"rule\":\"" + std::string(rule) + "\"", at);
        check(found != std::string::npos, std::string(rule) + " is missing or out of order");
        at = found == std::string::npos ? at : found;
    }
    check(
        steps.find(R"~({"interval":"(-1, 1)","test":"0","sign":"negative"})~") != std::string::npos,
        "the table of signs of the derivative"
    );
}

} // namespace

int main()
{
    for (const auto &[function, parts] : cases) {
        const auto answer = study(function);
        check(answer.status == MATHSDK_STATUS_OK, std::string(function) + " is not studied");
        for (const auto *part : parts) {
            check(answer.value.find(part) != std::string::npos, std::string(function) + " has no " + part + ": " + answer.value);
        }
    }
    check(study("sqrt(-1 - x**2)").status == MATHSDK_STATUS_DOMAIN_ERROR, "a function without real values");
    for (const auto *function : {"a*x", "floor(x)", "x**x"}) {
        check(study(function).status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(function) + " is not known");
    }
    check_steps();
    if (failures == 0) {
        std::cout << "Function studies passed\n";
    }
    return failures == 0 ? 0 : 1;
}
