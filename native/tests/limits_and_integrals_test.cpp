#include "mathsdk/math_sdk.h"

#include <cmath>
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

Answer answer_of(const std::function<MathSdkStatus(char **, char **, char **)> &call)
{
    char *value = nullptr;
    char *steps = nullptr;
    char *error = nullptr;
    Answer out{call(&value, &steps, &error), "", ""};
    out.value = value != nullptr ? value : "";
    out.steps = steps != nullptr ? steps : "";
    check((error == nullptr) == (out.status == MATHSDK_STATUS_OK), "an error only without a result");
    math_sdk_free_string(value);
    math_sdk_free_string(steps);
    math_sdk_free_string(error);
    return out;
}

std::string rules_of(const std::string &steps)
{
    const std::string key = "\"rule\":\"";
    std::string rules;
    for (auto at = steps.find(key); at != std::string::npos; at = steps.find(key, at + 1)) {
        const auto start = at + key.size();
        rules += (rules.empty() ? "" : " ") + steps.substr(start, steps.find('"', start) - start);
    }
    return rules;
}

struct Limit
{
    const char *expression;
    const char *target;
    int direction;
    const char *value;
    const char *rules;
    // A part of the steps.
    const char *told;
};

void check_limits()
{
    const std::vector<Limit> limits{
        {"(exp(x) - 1 - x)/x**2", "0", 0, "1/2",
         "indeterminate_form lhopital_rule indeterminate_form lhopital_rule direct_substitution",
         R"j("data":{"numerator":"-1 - x + exp(x)","denominator":"x**2","numerator_derivative":"-1 + exp(x)","denominator_derivative":"2*x"})j"},
        {"x*log(x)", "0", 0, "0",
         "one_sided_domain indeterminate_form product_as_quotient indeterminate_form lhopital_rule simplify direct_substitution",
         R"j("after":"(-oo)/oo")j"},
        {"x**x", "0", 1, "1",
         "indeterminate_form power_as_exponential indeterminate_form product_as_quotient indeterminate_form lhopital_rule simplify "
         "direct_substitution limit_of_each_part",
         R"j("after":"0**0")j"},
        {"(1 + 1/x)**x", "oo", 0, "E",
         "indeterminate_form power_as_exponential indeterminate_form product_as_quotient indeterminate_form lhopital_rule simplify "
         "indeterminate_form divide_by_highest_power limit_of_each_part limit_of_each_part",
         R"j("after":"1**oo")j"},
        {"1/x - 1/sin(x)", "0", 0, "0",
         "indeterminate_form common_denominator indeterminate_form lhopital_rule indeterminate_form lhopital_rule direct_substitution",
         R"j("after":"oo - oo")j"},
        {"(sqrt(x + 4) - 2)/x", "0", 0, "1/4",
         "indeterminate_form multiply_by_conjugate difference_of_squares cancel_common_factor direct_substitution",
         R"j("operand":"2 + sqrt(x + 4)")j"},
        {"atan(x)/(sqrt(x + 4) - 2)", "0", 0, "4",
         "indeterminate_form multiply_by_conjugate difference_of_squares indeterminate_form lhopital_rule direct_substitution",
         R"j("operand":"2 + sqrt(x + 4)")j"},
        {"sqrt(x**2 + x) - x", "oo", 0, "1/2",
         "indeterminate_form multiply_by_conjugate difference_of_squares indeterminate_form divide_by_highest_power limit_of_each_part",
         R"j("data":{"power":"x"})j"},
        {"x*sin(1/x)", "0", 0, "0", "squeeze_bounds squeeze_theorem",
         R"j("after":"-abs(x) <= x*sin(x**(-1)) <= abs(x)")j"},
        {"1/(x - 2)", "2", 1, "oo", "nonzero_over_zero", R"j("before":"Limit((x - 2)**(-1), x, 2, 1)")j"},
        {"1/(x - 2)", "2", -1, "-oo", "nonzero_over_zero", R"j("data":{"numerator":"1","denominator":"x - 2","sign":-1})j"},
        {"1/x**8 + 1", "0", 0, "oo", "limit_of_each_part", R"j("parts":[{"expression":"x**(-8)","value":"oo"}])j"},
        {"(3*x**2 + 1)/(x**2 - 5)", "oo", 0, "3", "indeterminate_form divide_by_highest_power limit_of_each_part",
         R"j("data":{"power":"x**2"})j"},
    };
    for (const auto &limit : limits) {
        const auto found = answer_of([&](char **out, char **steps, char **error) {
            return math_sdk_limit_steps(limit.expression, "x", limit.target, limit.direction, out, steps, error);
        });
        const auto label = std::string("limit of ") + limit.expression;
        check(found.status == MATHSDK_STATUS_OK && found.value == limit.value, label + " is " + found.value);
        check(rules_of(found.steps) == limit.rules, label + " has the rules " + rules_of(found.steps));
        check(found.steps.find(limit.told) != std::string::npos, label + " says " + limit.told + ": " + found.steps);
    }
}

struct Integral
{
    const char *expression;
    const char *lower;
    const char *upper;
    MathSdkStatus status;
    // From mpmath with 30 digits.
    double value;
    int digits;
};

struct Decimal
{
    double value;
    int digits;
};

void check_decimal(const std::string &found, const Decimal &expected, const std::string &label)
{
    const std::string start = "{\"value\":\"";
    const std::string middle = "\",\"digits\":";
    const auto at = found.find(middle);
    check(found.rfind(start, 0) == 0 && at != std::string::npos, label);
    const auto shown = std::stod(found.substr(start.size()));
    const auto told = std::stoi(found.substr(at + middle.size()));
    check(told >= expected.digits, label);
    check(std::abs(shown - expected.value) <= 10 * std::abs(expected.value) * std::pow(10.0, -told), label);
}

void check_integrals()
{
    constexpr auto ok = MATHSDK_STATUS_OK;
    const std::vector<Integral> integrals{
        {"exp(-x**2)", "0", "1", ok, 0.7468241328124270, 12},
        {"exp(-x**2)", "1", "0", ok, -0.7468241328124270, 12},
        {"exp(-x**2)", "-oo", "oo", ok, 1.7724538509055160, 12},
        {"x**2", "0", "1", ok, 1.0 / 3, 15},
        {"cos(x**2)", "0", "1", ok, 0.9045242379002721, 12},
        {"sin(x)/x", "-1", "1", ok, 1.8921661407343660, 12},
        {"x/sin(x)", "0", "1", ok, 1.0597627933483058, 12},
        {"sqrt(sin(x))", "0", "pi", ok, 2.3962804694711844, 12},
        {"1/sqrt(1 - x**4)", "0", "1", ok, 1.3110287771460599, 12},
        {"1/(x**4 + 1)", "0", "oo", ok, 1.1107207345395916, 10},
        // From 0 on, the size of the sine was taken for its value at 0.
        {"abs(sin(x**2))", "0", "1", ok, 0.3102683017233811, 12},
        {"1e6*exp(-x**2) + 0.1", "0", "1", ok, 746824.2328124270, 12},
        {"exp(-x**2)/(x - 1)", "0", "2", MATHSDK_STATUS_DOMAIN_ERROR, 0, 0},
        {"sqrt(x)*exp(-x**2)", "-1", "1", MATHSDK_STATUS_DOMAIN_ERROR, 0, 0},
        {"a*exp(-x**2)", "0", "1", MATHSDK_STATUS_NOT_IMPLEMENTED, 0, 0},
        {"exp(-x**2)", "0", "a", MATHSDK_STATUS_NOT_IMPLEMENTED, 0, 0},
        {"exp(-1/x**2)", "1", "3", ok, 1.4657672858701852, 11},
        {"exp(x**2)", "0", "oo", MATHSDK_STATUS_NOT_IMPLEMENTED, 0, 0},
        {"sin(x)/x", "0", "oo", MATHSDK_STATUS_NOT_IMPLEMENTED, 0, 0},
    };
    for (const auto &integral : integrals) {
        const auto found = answer_of([&](char **out, char **, char **error) {
            return math_sdk_integral_numeric(integral.expression, "x", integral.lower, integral.upper, out, error);
        });
        const auto label = std::string("integral of ") + integral.expression + " is " + found.value;
        check(found.status == integral.status, label + " with status " + std::to_string(found.status));
        if (found.status != ok || integral.status != ok) {
            continue;
        }
        check_decimal(found.value, {integral.value, integral.digits}, label);
    }

    constexpr auto missing = MATHSDK_STATUS_NOT_IMPLEMENTED;
    const struct
    {
        const char *expression;
        MathSdkStatus status;
        double value;
        int digits;
    } sums[] = {
        {"Integral(exp(-x**2), x, 0, 1) + 1", ok, 1.746824132812427, 12},
        {"Integral(exp(-x**2), x, 0, 1) + Integral(cos(t**2), t, 0, 1)", ok, 1.6513483707126991, 11},
        {"2*Integral(exp(-x**2), x, 0, 1) - Integral(cos(t**2), t, 0, 1)/3", ok, 1.1921401863247634, 11},
        {"Integral(exp(-x**2), x, 0, 1) + Integral(x**2, x, 0, 1) - pi", ok, -2.0614351874440329, 11},
        {"Integral(x, x, 0, 1) + Integral(1/x, x, 1, 2)", ok, 1.1931471805599453, 15},
        {"sqrt(Integral(exp(-x**2), x, 0, 1))*Integral(cos(t**2), t, 0, 1) + exp(Integral(cos(t**2), t, 0, 1))", ok, 3.2524368355478866, 11},
        {"Integral(exp(-x**2), x, 0, 1)**2/Integral(cos(t**2), t, 0, 1)", ok, 0.61661839670075011, 11},
        {"Integral(exp(-x**2), x, 0, 1) - Integral(exp(-x**2), x, 0, 1)", ok, 0.0, 15},
        {"0.5*Integral(exp(-x**2), x, 0, 1) + 0.25", ok, 0.62341206640621351, 11},
        {"Integral(exp(-x**2), x, 0, 1) - 0.7468241", ok, 3.2812427025399467e-8, 4},
        {"Integral(exp(-x**2), x, 0, 1) - 0.74682413281242702", missing, 0, 0},
        {"a + Integral(exp(-x**2), x, 0, 1)", missing, 0, 0},
        {"I*Integral(exp(-x**2), x, 0, 1)", missing, 0, 0},
        {"sqrt(-Integral(exp(-x**2), x, 0, 1))", missing, 0, 0},
        {"1/(Integral(sin(x**3)*exp(x**2), x, -1, 1))", missing, 0, 0},
        {"Integral(Integral(exp(-x**2), x, 0, 1), y, 0, 1)", missing, 0, 0},
        {"Integral(exp(-x**2), x, 0, 1) + Integral(1/x, x, -1, 1)", MATHSDK_STATUS_DOMAIN_ERROR, 0, 0},
        {"0*Integral(1/x, x, -1, 1)", MATHSDK_STATUS_DOMAIN_ERROR, 0, 0},
        {"Integral(1/x, x, 0, 1) - Integral(1/x, x, 0, 1)", MATHSDK_STATUS_DOMAIN_ERROR, 0, 0},
    };
    for (const auto &sum : sums) {
        const auto found = answer_of([&](char **out, char **, char **error) {
            return math_sdk_evaluate_integrals(sum.expression, out, error);
        });
        const auto label = std::string(sum.expression) + " is " + found.value;
        check(found.status == sum.status, label + " with status " + std::to_string(found.status));
        if (found.status == ok && sum.status == ok) {
            check_decimal(found.value, {sum.value, sum.digits}, label);
        }
    }
}

void check_values()
{
    const auto evaluated = [](const char *expression) {
        return answer_of([&](char **out, char **steps, char **error) {
            return math_sdk_evaluate_steps(expression, out, steps, error);
        });
    };
    const auto factorials = evaluated("factorial(x)/factorial(x - 2)");
    check(factorials.value == "x*(x - 1)", "x!/(x - 2)! is " + factorials.value);
    check(rules_of(factorials.steps) == "expand_factorial cancel_common_factor", "x!/(x - 2)!: " + factorials.steps);
    check(factorials.steps.find(R"j("operand":"x >= 2")j") != std::string::npos, "x!/(x - 2)! needs x >= 2");
    check(evaluated("gamma(n + 1)/(gamma(3)*gamma(n - 1))").value == "(1/2)*n*(n - 1)", "n over 2");
    check(evaluated("factorial(x)/factorial(x + 1)").value == "(x + 1)**(-1)", "x!/(x + 1)!");
    check(evaluated("factorial(x)/factorial(y)").value == "factorial(x)/factorial(y)", "x!/y! stays");
    check(evaluated("1**(10**12)").value == "1", "1 to a power over 64 bits");
    check(evaluated("I**(10**12 + 1)").value == "I", "I to a power over 64 bits");

    const auto solved = [](const char *equation) {
        return answer_of([&](char **out, char **, char **error) { return math_sdk_solve(equation, "x", out, error); });
    };
    for (const auto *equation : {"1e-320*x = 1", "1e400*x = 1", "1e300*x = 1e-100"}) {
        check(solved(equation).status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string("out of range: ") + equation);
    }
    check(solved("0.5*x = 0.0").value == R"(["0"])", "0.0 is in range: " + solved("0.5*x = 0.0").value);
    check(solved("x + 0e-400 = 1").status == MATHSDK_STATUS_OK, "0e-400 is 0");
    check(solved("1e-300*x = 0").value == R"j(["0"])j", "0 is in range: " + solved("1e-300*x = 0").value);
    // 3*2**(-1545) is not 0, so -1545 is only close to the root.
    const auto close = solved("3*2**x + abs(x) = 1545");
    check(close.value == R"j(["-1545.0","9"])j", "a term too small to be seen: " + close.value);

    const auto peak = answer_of([](char **out, char **, char **error) {
        return math_sdk_solve_numeric("sin(x)**(9**9) = 1", "x", "0", "3", out, error);
    });
    check(peak.value == R"j(["1.5707963267949"])j", "a root in a narrow peak: " + peak.value);

    for (const auto *expression : {"sqrt(x + abs(x))", "sqrt(x + sqrt(x**2))"}) {
        const auto derived = answer_of([&](char **out, char **, char **error) {
            return math_sdk_derivative(expression, "x", 1, out, error);
        });
        const auto at_minus_one = answer_of([&](char **out, char **, char **error) {
            return math_sdk_substitute(derived.value.c_str(), "x", "-1", out, error);
        });
        check(at_minus_one.value == "0", std::string(expression) + " is 0 for x < 0: " + derived.value);
    }
}

void check_what_doubles_hide()
{
    const auto limit = [](const char *expression, int direction) {
        return answer_of([&](char **out, char **, char **error) {
            return math_sdk_limit(expression, "x", "0", direction, out, error);
        });
    };
    check(limit("atan(1/x) + 2*x + 50", 0).status == MATHSDK_STATUS_DOMAIN_ERROR, "atan(1/x) has two limits at 0");
    check(limit("atan(1/x) + 2*x + 50", 1).value == "50 + (1/2)*pi", "atan(1/x) on the right");
    check(limit("atan(1/x)/100 + x", -1).value == "(-1/200)*pi", "atan(1/x) on the left");

    const auto integral = [](const char *expression, const char *from, const char *to) {
        return answer_of([&](char **out, char **, char **error) {
            return math_sdk_integral(expression, "x", from, to, out, error);
        });
    };
    check(integral("(1/10**7)/(5 + 4*cos(x))", "0", "2*pi").value != "0", "a small integral is not 0");
    check(integral("sqrt(x)**2", "-1", "1").status == MATHSDK_STATUS_DOMAIN_ERROR, "sqrt(x)**2 is not real from -1");
    check(integral("sqrt(x)**2", "0", "1").value == "1/2", "sqrt(x)**2 from 0");

    const auto approximate = [](const char *expression, const char *from, const char *to) {
        return answer_of([&](char **out, char **, char **error) {
            return math_sdk_integral_numeric(expression, "x", from, to, out, error);
        });
    };
    check(approximate("x**pi*exp(-x)", "1", "oo").status != MATHSDK_STATUS_INTERNAL_ERROR, "a power that is not a fraction");
    check(
        approximate("x**sqrt(2)*exp(-x)", "1", "oo").value == R"j({"value":"1.04448967718","digits":12})j",
        "x**sqrt(2)*exp(-x): " + approximate("x**sqrt(2)*exp(-x)", "1", "oo").value
    );
    for (const auto *expression : {"cos(x)/(x + 10)**400", "10**400*cos(x)/(x + 10)**400"}) {
        check(approximate(expression, "0", "1").status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(expression) + " is not 0");
    }

    const auto digits = [](const char *expression) {
        return answer_of([&](char **out, char **, char **error) {
            return math_sdk_evaluate_digits(expression, 20, out, error);
        });
    };
    check(digits("(1 + exp(-400))**exp(400)").value == "2.7182818284590452354", "a term too small for 150 digits");
    check(digits("log(1 + exp(-1000))*exp(1000) + 1").value == "2", "another one");
    check(digits("cos(10**200)").value == "-0.24638717555926673433", "an angle of 200 digits");
    check(digits("tanh(1000)").value == "1", "tanh(1000) to 20 digits");
    check(digits("(1 - tanh(1000))*exp(2000) + 5").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "1 - tanh(1000) is lost");

    check(answer_of([](char **out, char **, char **error) {
        return math_sdk_solve_numeric("x = 5", "x", "-1e308", "1e308", out, error);
    }).status == MATHSDK_STATUS_NOT_IMPLEMENTED, "an interval longer than any double");
}

// None of these ended in 15 seconds.
void check_nested()
{
    const auto nested = [](const std::string &open, const std::string &close, int times) {
        std::string text = "x";
        for (int i = 0; i < times; ++i) {
            text = open + text + close;
        }
        return text;
    };
    const auto roots = nested("sqrt(1+", ")", 15);
    check(answer_of([&](char **out, char **, char **error) {
        return math_sdk_limit(roots.c_str(), "x", "0", 0, out, error);
    }).status == MATHSDK_STATUS_OK, "limit of nested roots");
    check(answer_of([&](char **out, char **, char **error) {
        return math_sdk_integral(roots.c_str(), "x", nullptr, nullptr, out, error);
    }).status == MATHSDK_STATUS_NOT_IMPLEMENTED, "integral of nested roots");
    check(answer_of([&](char **out, char **, char **error) {
        return math_sdk_equivalent(nested("sin(", ")", 15).c_str(), nested("sin(", ")", 14).c_str(), "x", out, error);
    }).value == R"j({"equivalent":false,"differ_at":[]})j", "nested sines");
    check(answer_of([&](char **out, char **, char **error) {
        return math_sdk_solve((nested("1/(1+", ")", 50) + " = 1/2").c_str(), "x", out, error);
    }).value == "[]", "nested fractions");
    check(answer_of([](char **out, char **, char **error) {
        return math_sdk_solve_trigonometric("sin(49*x) = sin(x)/2", "x", out, error);
    }).status == MATHSDK_STATUS_OK, "sin(49*x)");
}

} // namespace

int main()
{
    check_limits();
    check_integrals();
    check_values();
    check_what_doubles_hide();
    check_nested();
    if (failures == 0) {
        std::cout << "Limits and integrals passed\n";
    }
    return failures == 0 ? 0 : 1;
}
