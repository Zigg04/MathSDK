#include "mathsdk/math_sdk.h"

#include <functional>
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

using Solver = MathSdkStatus (*)(const char *, const char *, char **, char **, char **);

Answer answer_of(Solver solve, const char *inequality)
{
    char *value = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    Answer out{solve(inequality, "x", &value, &steps, &error), "", ""};
    out.value = value != nullptr ? value : "";
    out.steps = steps != nullptr ? steps : "";
    check((error == nullptr) == (out.status == MATHSDK_STATUS_OK), "an error only without a result");
    math_sdk_free_string(value);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
    return out;
}

// [{"lower":"0","upper":"4","lower_closed":true,"upper_closed":false}] as "[0, 4)".
std::string intervals_of(const std::string &json)
{
    const auto field = [&](const std::string &name, std::size_t &at) {
        const auto key = "\"" + name + "\":";
        at = json.find(key, at);
        if (at == std::string::npos) {
            return std::string();
        }
        at += key.size();
        const bool is_text = json[at] == '"';
        const auto start = at + (is_text ? 1 : 0);
        return json.substr(start, json.find_first_of(is_text ? "\"" : ",}", start) - start);
    };
    std::string out;
    std::size_t at = 0;
    for (;;) {
        const auto lower = field("lower", at);
        if (at == std::string::npos) {
            return out.empty() ? "EmptySet" : out;
        }
        const auto upper = field("upper", at);
        const auto lower_closed = field("lower_closed", at);
        const auto upper_closed = field("upper_closed", at);
        out += (out.empty() ? "" : " U ") + std::string(lower_closed == "true" ? "[" : "(") + lower + ", " + upper
            + (upper_closed == "true" ? "]" : ")");
    }
}

std::string period_of(const std::string &json)
{
    const std::string key = "\"period\":\"";
    const auto start = json.find(key) + key.size();
    return json.substr(start, json.find('"', start) - start);
}

void check_exponentials_and_logarithms()
{
    const std::vector<std::pair<const char *, const char *>> solved{
        {"exp(x)*(x - 1) > 0", "(1, oo)"},
        {"2**x > 8", "(3, oo)"},
        {"(1/2)**x < 4", "(-2, oo)"},
        {"exp(2*x) - 3*exp(x) + 2 < 0", "(0, log(2))"},
        {"exp(x) < 0", "EmptySet"},
        {"exp(x) >= x + 1", "(-oo, oo)"},
        {"log(x) <= 2", "(0, exp(2)]"},
        {"log(x - 1) + log(x + 2) < log(10)", "(1, 3)"},
        {"log(x, 1/2) > 3", "(0, 1/8)"},
        {"1/log(x) > 1", "(1, E)"},
        {"log(x)**2 >= 4", "(0, exp(-2)] U [exp(2), oo)"},
        {"log(x**2) > 0", "(-oo, -1) U (1, oo)"},
        {"sqrt(log(x)) < 2", "[1, exp(4))"},
        {"sqrt(4 - 2**x) >= 1", "(-oo, log(3)/log(2)]"},
        {"abs(log(x)) >= log(x)", "(0, oo)"},
        {"abs(log(x)) - log(x) - x + 1 > 0", "(0, 1)"},
        {"x**2 < 2**x", "(-0.766664695962123, 2) U (4, oo)"},
        {"log(x)/log(x) > 0", "(0, 1) U (1, oo)"},
        {"(exp(x) - 1)/(x - 2) <= 0", "[0, 2)"},
        {"atan(x) > pi/4", "(1, oo)"},
        {"acos(x) < pi/3", "(1/2, 1]"},
        {"x + sin(x) > 0", "(0, oo)"},
        {"sin(x) > 2", "EmptySet"},
        {"exp(0.5*x) > 2.5", "(1.83258146374831, oo)"},
        // Next to 0, and with numbers of many digits.
        {"abs(x) > 1/10**20", "(-oo, -1/100000000000000000000) U (1/100000000000000000000, oo)"},
        {"sqrt(x) > 1/10**18", "(1/1000000000000000000000000000000000000, oo)"},
        {"exp(x) > 10**20", "(log(100000000000000000000), oo)"},
    };
    for (const auto &[inequality, expected] : solved) {
        const auto answer = answer_of(math_sdk_solve_inequality_steps, inequality);
        const auto got = intervals_of(answer.value);
        check(answer.status == MATHSDK_STATUS_OK && got == expected, std::string(inequality) + " is " + got);
        check(answer.steps.size() > 2, std::string(inequality) + " has steps");
    }
    for (const auto *inequality : {
             "sin(x) > 1/2", "x**x > 1", "x**pi > 2", "gamma(x) > 1", "floor(x) > exp(x)", "exp(x) > a",
             "exp(x) > 10**140", "abs(x - 10**200) > 1",
         }) {
        const auto answer = answer_of(math_sdk_solve_inequality_steps, inequality);
        check(answer.status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(inequality) + " is not supported");
    }
}

void check_trigonometric()
{
    struct Periodic
    {
        const char *inequality;
        const char *period;
        const char *intervals;
    };
    const std::vector<Periodic> solved{
        {"sin(x) > 1/2", "2*pi", "((1/6)*pi, (5/6)*pi)"},
        {"cos(x) > 1/2", "2*pi", "((-1/3)*pi, (1/3)*pi)"},
        {"sin(x) >= 1", "2*pi", "[(1/2)*pi, (1/2)*pi]"},
        {"sin(x) <= 1", "2*pi", "(-oo, oo)"},
        {"sin(x) > 1", "2*pi", "EmptySet"},
        {"sin(x) <= 0", "2*pi", "[pi, 2*pi]"},
        {"tan(x) > 1", "pi", "((1/4)*pi, (1/2)*pi)"},
        {"cot(x) < 1", "pi", "((1/4)*pi, pi)"},
        {"sec(x) > 2", "2*pi", "((1/3)*pi, (1/2)*pi) U ((3/2)*pi, (5/3)*pi)"},
        {"sin(x)**2 > 1/2", "pi", "((1/4)*pi, (3/4)*pi)"},
        {"sin(2*x) > cos(x)", "2*pi", "((1/6)*pi, (1/2)*pi) U ((5/6)*pi, (3/2)*pi)"},
        {"sin(x/2 + 1) > 0", "4*pi", "(-2, -2 + 2*pi)"},
        {"sqrt(sin(x)) < 1/2", "2*pi", "[0, asin(1/4)) U (pi - asin(1/4), pi]"},
        {"sqrt(sin(x) - 1) >= 0", "2*pi", "[(1/2)*pi, (1/2)*pi]"},
        {"sin(x)/sin(x) > 0", "pi", "(0, pi)"},
        {"tan(x)*cos(x) > 0", "2*pi", "(0, (1/2)*pi) U ((1/2)*pi, pi)"},
        {"sin(x) > 0.5", "2*pi", "((1/6)*pi, (5/6)*pi)"},
        {"sin(x)**3 < cos(x)", "2*pi", "(-2.16956303204985, 0.972029621539945)"},
    };
    for (const auto &[inequality, period, expected] : solved) {
        const auto answer = answer_of(math_sdk_solve_trigonometric_inequality_steps, inequality);
        const auto got = intervals_of(answer.value);
        check(
            answer.status == MATHSDK_STATUS_OK && got == expected && period_of(answer.value) == period,
            std::string(inequality) + " is " + got + " every " + period_of(answer.value)
        );
    }
    for (const auto *inequality : {
             "x > 1", "x + sin(x) > 0", "sin(x) + sin(pi*x) > 0", "sin(x**2) > 0", "sin(x) > a", "floor(sin(x)) > 0",
         }) {
        const auto answer = answer_of(math_sdk_solve_trigonometric_inequality_steps, inequality);
        check(answer.status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(inequality) + " does not repeat");
    }
    check(
        answer_of(math_sdk_solve_trigonometric_inequality_steps, "sin(x) = 1").status == MATHSDK_STATUS_INVALID_ARGUMENT,
        "an equation is not an inequality"
    );

    const auto steps = answer_of(math_sdk_solve_trigonometric_inequality_steps, "sin(x) >= 1/2").steps;
    for (const auto *told : {
             R"j("before":"sin(x) >= 1/2","after":"sin(x) = 1/2","rule":"related_equation")j",
             R"j({"interval":"((1/6)*pi, (5/6)*pi)","test":"(1/2)*pi","sign":"positive"})j",
             R"j("after":"[(1/6)*pi + 2*k*pi, (5/6)*pi + 2*k*pi]","rule":"include_endpoints")j",
         }) {
        check(steps.find(told) != std::string::npos, std::string("the steps have ") + told);
    }
}

// A tolerance that did not look at the size of the numbers gave a root that is not
// one, and dropped others.
void check_equations_of_any_size()
{
    const std::vector<std::pair<const char *, const char *>> solved{
        {"abs(x + 1/10**17) = x", "[]"},
        {"abs(x - 3) = 1/10**17", "[\"300000000000000001/100000000000000000\",\"299999999999999999/100000000000000000\"]"},
        {"sqrt(sqrt(sqrt(x) - 1)) = 0", "[\"1\"]"},
    };
    for (const auto &[equation, expected] : solved) {
        const auto answer = answer_of(math_sdk_solve_steps, equation);
        check(answer.value == expected, std::string(equation) + " is " + answer.value);
    }
    for (const auto *equation : {"abs(x - 10**200) = 1", "abs(exp(x)) = 10**140"}) {
        check(
            answer_of(math_sdk_solve_steps, equation).status == MATHSDK_STATUS_NOT_IMPLEMENTED,
            std::string(equation) + " cannot be checked"
        );
    }
}

} // namespace

int main()
{
    check_exponentials_and_logarithms();
    check_trigonometric();
    check_equations_of_any_size();
    if (failures == 0) {
        std::cout << "Inequalities passed\n";
    }
    return failures == 0 ? 0 : 1;
}
