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

Answer converges(const char *term, const char *start)
{
    char *value = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    Answer out{math_sdk_series_convergence_steps(term, "n", start, &value, &steps, &error), "", ""};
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
    const char *term;
    const char *start;
    const char *convergence;
    const char *test;
    const char *sum;
};

const std::vector<Case> cases{
    {"(1/2)**n", "0", "absolute", "geometric_series", "\"2\""},
    {"3*(-2/3)**n", "0", "absolute", "geometric_series", "\"9/5\""},
    {"2**(2*n)/5**n", "1", "absolute", "geometric_series", "\"4\""},
    {"1/4**n + 1/3**n", "1", "absolute", "sum_of_series", "\"5/6\""},
    {"1/(n*(n + 1))", "1", "absolute", "telescoping_series", "\"1\""},
    {"1/((3*n - 1)*(3*n + 2))", "1", "absolute", "telescoping_series", "\"1/6\""},
    // Its parts are not a whole number of terms apart.
    {"1/(n*(2*n + 1))", "1", "absolute", "limit_comparison_test", "null"},
    {"(3 + sin(n))/n**2", "1", "absolute", "comparison_test", "null"},
    {"(-1)**n", "1", "divergent", "geometric_series", "null"},
    {"(-1)**n*n/(n + 1)", "1", "divergent", "nth_term_test", "null"},
    {"1/n", "1", "divergent", "p_series", "null"},
    {"1/n**(3/2)", "1", "absolute", "p_series", "null"},
    {"(n/(2*n + 1))**n", "1", "absolute", "root_test", "null"},
    {"2**n/factorial(n)", "0", "absolute", "ratio_test", "null"},
    {"factorial(n)/n**n", "1", "absolute", "ratio_test", "null"},
    // A ratio over 1 says it for the series with the sign too.
    {"(-1)**n*n**n/factorial(n)", "1", "divergent", "ratio_test", "null"},
    {"1/(2*n - 1)", "1", "divergent", "limit_comparison_test", "null"},
    {"sin(1/n)", "1", "divergent", "limit_comparison_test", "null"},
    {"log(n)/n**2", "1", "absolute", "limit_comparison_test", "null"},
    {"1/(n*log(n))", "2", "divergent", "integral_test", "null"},
    {"1/(n*log(n)**(4/3))", "2", "absolute", "integral_test", "null"},
    {"sin(n)/n**2", "1", "absolute", "comparison_test", "null"},
    {"(-1)**n/n", "1", "conditional", "alternating_series_test", "null"},
    {"cos(n*pi)/sqrt(n)", "1", "conditional", "alternating_series_test", "null"},
    {"(-1)**n*sin(1/n)", "1", "conditional", "alternating_series_test", "null"},
    {"(-1)**n/n**2", "1", "absolute", "p_series", "null"},
    // (-1)**1 is the first term, and has a value with a whole exponent.
    {"(1 - 2/n)**n", "1", "divergent", "nth_term_test", "null"},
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
    for (const auto &[term, start, convergence, test, sum] : cases) {
        const auto answer = converges(term, start);
        const auto expected = R"({"convergence":")" + std::string(convergence) + R"(","test":")" + test + R"(","sum":)" + sum + "}";
        check(answer.status == MATHSDK_STATUS_OK, std::string(term) + " is not decided");
        check(answer.value == expected, std::string(term) + " is " + answer.value);
        check_steps(answer, {test}, term);
    }
    for (const auto *term : {"1/(n - 3)", "log(n - 5)/n", "(n - 3)/(n - 3)/n", "1/sin(n*pi)"}) {
        check(converges(term, "1").status == MATHSDK_STATUS_DOMAIN_ERROR, std::string(term) + " has a term without value");
    }
    for (const auto *term : {"sin(n)/n", "x/n", "factorial(2*n)/(4**n*factorial(n)**2)"}) {
        check(converges(term, "1").status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(term) + " is not known");
    }
    check(converges("1/n", "1/2").status == MATHSDK_STATUS_INVALID_ARGUMENT, "the first number is a whole one");
    check_steps(converges("(-1)**n/n", "1"), {"p_series", "alternating_series_test"}, "the absolute values, then the sign");
    if (failures == 0) {
        std::cout << "Series convergence passed\n";
    }
    return failures == 0 ? 0 : 1;
}
