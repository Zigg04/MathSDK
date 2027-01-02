#include "mathsdk/math_sdk.h"

#include <iostream>
#include <string>
#include <utility>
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

    bool has(const std::string &text) const { return steps.find(text) != std::string::npos; }

    std::string rules() const
    {
        static const std::string mark = "\"rule\":\"";
        std::string out;
        for (auto at = steps.find(mark); at != std::string::npos; at = steps.find(mark, at + 1)) {
            const auto start = at + mark.size();
            out += (out.empty() ? "" : " ") + steps.substr(start, steps.find('"', start) - start);
        }
        return out;
    }
};

template <class Call>
Answer ask(Call &&call)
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

Answer solve(const char *equation, const char *method, const char *variable = "x")
{
    return ask([&](char **value, char **steps, char **error) {
        return math_sdk_solve_method_steps(equation, variable, method, value, steps, error);
    });
}

std::string plain_solve(const char *equation, const char *variable = "x")
{
    char *value = nullptr;
    char *error = nullptr;
    math_sdk_solve(equation, variable, &value, &error);
    const std::string out = value != nullptr ? value : "";
    math_sdk_free_string(value);
    math_sdk_free_string(error);
    return out;
}

void expect_steps(
    const std::string &what, const Answer &answer, const std::string &plain, const std::vector<std::string> &texts
)
{
    check(
        answer.status == MATHSDK_STATUS_OK && answer.value == plain && !plain.empty(),
        what + " is " + answer.value + " and not " + plain
    );
    for (const auto &text : texts) {
        check(answer.has(text), what + " has no " + text + " in " + answer.steps);
    }
}

void test_factoring()
{
    const auto expect = [](const char *equation, const std::vector<std::string> &texts) {
        expect_steps(std::string(equation) + " by factoring", solve(equation, "factoring"), plain_solve(equation), texts);
    };
    expect("x**2 + 5*x + 6 = 0", {
        "\"after\":\"2*3 = 6, 2 + 3 = 5\",\"rule\":\"factor_pair\",\"data\":{\"product\":\"6\",\"sum\":\"5\","
        "\"pairs\":[[\"1\",\"6\"],[\"2\",\"3\"]]}",
        "\"after\":\"x**2 + 2*x + 3*x + 6 = 0\",\"rule\":\"split_middle_term\",\"data\":{\"cells\":[\"x**2\",\"2*x\","
        "\"3*x\",\"6\"],\"across\":[\"x\",\"2\"],\"down\":[\"x\",\"3\"]}",
        "\"after\":\"x*(x + 2) + 3*(x + 2) = 0\",\"rule\":\"group_terms\"",
        "\"after\":\"(x + 2)*(x + 3) = 0\",\"rule\":\"common_factor\"",
        "\"after\":\"x + 2 = 0, x + 3 = 0\",\"rule\":\"zero_product\"",
        "\"after\":\"x = -2, x = -3\",\"rule\":\"solve_each_equation\"",
        "verify_solution",
    });
    check(
        solve("x**2 + 5*x + 6 = 0", "factoring").rules()
            == "factor_pair split_middle_term group_terms common_factor zero_product solve_each_equation "
               "verify_solution verify_solution",
        "the steps by factoring: " + solve("x**2 + 5*x + 6 = 0", "factoring").rules()
    );
    expect("x**2 - x = 6", {
        "\"after\":\"x**2 - x - 6 = 0\",\"rule\":\"move_terms\"",
        "\"after\":\"(-3)*2 = -6, -3 + 2 = -1\"", "\"pairs\":[[\"-6\",\"1\"],[\"-3\",\"2\"]]",
        "x**2 - 3*x + 2*x - 6 = 0", "x*(x - 3) + 2*(x - 3) = 0", "(x - 3)*(x + 2) = 0",
    });
    expect("x**2 - 7*x + 12 = 0", {"(-4)*(-3) = 12, -4 + (-3) = -7", "x*(x - 4) - 3*(x - 4) = 0", "(x - 4)*(x - 3) = 0"});
    expect("6*x**2 + 11*x + 4 = 0", {
        "3*8 = 24, 3 + 8 = 11", "6*x**2 + 3*x + 8*x + 4 = 0", "3*x*(2*x + 1) + 4*(2*x + 1) = 0", "(2*x + 1)*(3*x + 4) = 0",
        "x = -1/2, x = -4/3",
    });
    expect("2*x**2 - 7*x + 3 = 0", {"(x - 3)*(2*x - 1) = 0", "x = 3, x = 1/2"});
    expect("2*x**2 + 10*x + 12 = 0", {"\"rule\":\"divide_both_sides\",\"operand\":\"2\"", "x**2 + 5*x + 6 = 0", "(x + 2)*(x + 3) = 0"});
    expect("-x**2 + 5*x - 6 = 0", {"\"rule\":\"multiply_both_sides\",\"operand\":\"-1\"", "(x - 3)*(x - 2) = 0"});
    expect("x**2/2 + 5*x/6 + 1/3 = 0", {"\"rule\":\"multiply_both_sides\",\"operand\":\"6\"", "3*x**2 + 5*x + 2 = 0", "x*(3*x + 2) + 1*(3*x + 2) = 0", "(3*x + 2)*(x + 1) = 0"});
    expect("x**2 + 6*x + 9 = 0", {"(x + 3)**2 = 0", "\"after\":\"x + 3 = 0\",\"rule\":\"zero_product\"", "x = -3"});
    expect("4*x**2 - 12*x + 9 = 0", {"(2*x - 3)**2 = 0", "x = 3/2"});
    expect("x**2 = 5*x", {"\"after\":\"x*(x - 5) = 0\",\"rule\":\"common_factor\"", "x = 0, x - 5 = 0", "x = 0, x = 5"});
    expect("3*x**2 - 12*x = 0", {"x*(x - 4) = 0"});
    expect("x**2 - 9 = 0", {
        "\"after\":\"(x - 3)*(x + 3) = 0\",\"rule\":\"factor_difference_of_squares\",\"data\":{\"first\":\"x\",\"second\":\"3\"}",
        "x = 3, x = -3",
    });
    expect("4*x**2 = 25", {"(2*x - 5)*(2*x + 5) = 0", "x = 5/2, x = -5/2"});
    expect("5*x**2 = 0", {"\"before\":\"x**2 = 0\",\"after\":\"x = 0\",\"rule\":\"zero_product\""});
    expect("0 = x**2 + 5*x + 6", {"swap_sides", "(x + 2)*(x + 3) = 0"});
    expect("(x + 1)*(x + 2) = 12", {"expand", "x**2 + 3*x - 10 = 0", "(x - 2)*(x + 5) = 0"});
    expect("x**2 + a*x = 0", {"x*(x + a) = 0", "x = -a"});
    expect("x**2 - a**2 = 0", {"(x - a)*(x + a) = 0"});
    expect("x**2 - (a + b)*x + a*b = 0", {"(-a)*(-b) = a*b", "x*(x - a) - b*(x - a) = 0", "(x - a)*(x - b) = 0"});
    expect("0.5*x**2 + 2*x = 0", {"decimals_to_fractions", "x*(x + 4) = 0", "write_as_decimal"});
    expect("x**2 + 10*x - 3000 = 0", {"(-50)*60 = -3000", "(x - 50)*(x + 60) = 0"});
    expect("1/x + 1/(x + 1) = 3/2", {"domain_restriction", "clear_denominators", "3*x**2 - x - 2 = 0", "(x - 1)*(3*x + 2) = 0"});
    expect("(x**2 - 4)/(x - 2) = 0", {"(x - 2)*(x + 2) = 0", "discard_roots"});

    for (const auto *equation : {"x**2 + x + 1 = 0", "x**2 - 2 = 0", "x**2 + 4 = 0", "x**2 + 5*x + 5 = 0", "x**2 + sqrt(2)*x + 1/2 = 0", "a*x**2 + b*x + c = 0"}) {
        check(solve(equation, "factoring").status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(equation) + " is not factored");
    }
}

void test_completing_the_square()
{
    const auto expect = [](const char *equation, const std::vector<std::string> &texts) {
        expect_steps(
            std::string(equation) + " by completing the square", solve(equation, "completing_square"), plain_solve(equation), texts
        );
    };
    expect("x**2 + 6*x - 7 = 0", {
        "\"rule\":\"add_both_sides\",\"operand\":\"7\"", "x**2 + 6*x = 7",
        "\"before\":\"x**2 + 6*x = 7\",\"after\":\"x**2 + 6*x + 9 = 7 + 9\",\"rule\":\"complete_square_both_sides\","
        "\"operand\":\"9\",\"data\":{\"linear\":\"6\",\"half\":\"3\",\"square\":\"9\"}",
        "\"before\":\"x**2 + 6*x + 9 = 16\",\"after\":\"(x + 3)**2 = 16\",\"rule\":\"perfect_square_trinomial\","
        "\"data\":{\"first\":\"x\",\"second\":\"3\"}",
        "\"before\":\"(x + 3)**2 = 16\",\"after\":\"x + 3 = -sqrt(16), x + 3 = sqrt(16)\",\"rule\":\"square_root_both_sides\"",
        "\"after\":\"x + 3 = -4, x + 3 = 4\",\"rule\":\"simplify\"",
        "\"after\":\"x = -7, x = 1\",\"rule\":\"solve_each_equation\"",
    });
    expect("x**2 + 6*x = 7", {"(x + 3)**2 = 16"});
    expect("6*x + x**2 = 7 - 2*x", {"add_both_sides\",\"operand\":\"2*x\"", "(x + 4)**2 = 23"});
    expect("x**2 - 4*x + 1 = 0", {"(x - 2)**2 = 3", "x - 2 = -sqrt(3), x - 2 = sqrt(3)"});
    expect("x**2 + 5*x + 6 = 0", {"\"half\":\"5/2\",\"square\":\"25/4\"", "(x + 5/2)**2 = 1/4", "x + 5/2 = -1/2, x + 5/2 = 1/2"});
    expect("2*x**2 - 8*x - 10 = 0", {"\"rule\":\"divide_both_sides\",\"operand\":\"2\"", "x**2 - 4*x = 5", "(x - 2)**2 = 9"});
    expect("-x**2 + 2*x + 3 = 0", {"\"rule\":\"multiply_both_sides\",\"operand\":\"-1\"", "(x - 1)**2 = 4"});
    expect("x**2/3 + 2*x = 9", {"(x + 3)**2 = 36"});
    expect("x**2 + 6*x + 9 = 0", {"(x + 3)**2 = 0", "\"after\":\"x + 3 = 0\",\"rule\":\"square_root_both_sides\"", "x = -3"});
    expect("x**2 + 2*x + 5 = 0", {"(x + 1)**2 = -4", "no_real_roots", "x + 1 = -2*I, x + 1 = 2*I"});
    expect("x**2 + 2*a*x = b", {"\"half\":\"a\",\"square\":\"a**2\"", "(x + a)**2 = a**2 + b"});
    expect("a*x**2 + b*x + c = 0", {"complete_square_both_sides", "perfect_square_trinomial", "parameter_conditions"});
    expect("7 = x**2 + 6*x", {"swap_sides", "(x + 3)**2 = 16"});
    expect("x**2 + 0.5*x = 1.5", {"decimals_to_fractions", "(x + 1/4)**2 = 25/16", "write_as_decimal"});
    expect("x + 1/x = 3", {"clear_denominators", "(x - 3/2)**2 = 5/4"});
    check(solve("x**2 = 9", "completing_square").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "there is no square to complete in x**2 = 9");
}

void test_formula()
{
    for (const auto *equation : {"x**2 + 5*x + 6 = 0", "x**2 = 9", "3*x**2 = 5*x", "x**2 + x + 1 = 0", "2*x**2 - 0.5 = 0"}) {
        expect_steps(
            std::string(equation) + " by the formula", solve(equation, "quadratic_formula"), plain_solve(equation),
            {"identify_coefficients", "discriminant", "quadratic_formula"}
        );
    }
    check(
        solve("x**2 + 5*x + 6 = 0", "quadratic_formula").steps.find("factor_pair") == std::string::npos,
        "the formula does not factor"
    );
}

void test_solve_methods()
{
    expect_steps(
        "the last step is the result as it is written", solve("(1/3)*x**2 - 3*x = 2", "quadratic_formula"),
        plain_solve("(1/3)*x**2 - 3*x = 2"),
        {"\"after\":\"x = 9/2 + (-1/2)*sqrt(105), x = 9/2 + (1/2)*sqrt(105)\",\"rule\":\"quadratic_formula\""}
    );
    expect_steps(
        "the last step is the result as it is written", solve("x**2 + pi*x = 3", "completing_square"), plain_solve("x**2 + pi*x = 3"),
        {"\"after\":\"x = (-1/2)*sqrt(12 + pi**2) + (-1/2)*pi, x = (1/2)*sqrt(12 + pi**2) + (-1/2)*pi\",\"rule\":\"simplify\""}
    );
    check(
        plain_solve("x*(3*x + 3) = 4") == "[\"-1/2 + (1/6)*sqrt(57)\",\"-1/2 + (-1/6)*sqrt(57)\"]",
        "one square root and not two: " + plain_solve("x*(3*x + 3) = 4")
    );
    for (const auto *method : {"factoring", "completing_square", "quadratic_formula"}) {
        for (const auto *equation : {"2*x + 4 = 0", "x**3 - x = 0", "sin(x)**2 = 1/4", "x**4 - 5*x**2 + 4 = 0", "sqrt(x) = 3"}) {
            check(
                solve(equation, method).status == MATHSDK_STATUS_NOT_IMPLEMENTED,
                std::string(equation) + " is not of the second degree, by " + method
            );
        }
    }
    check(solve("x**2 = 9", "guess").status == MATHSDK_STATUS_INVALID_ARGUMENT, "unknown method");
    check(solve("x**2 = 9", nullptr).status == MATHSDK_STATUS_INVALID_ARGUMENT, "no method");
    check(solve("", "factoring").status == MATHSDK_STATUS_INVALID_ARGUMENT, "no equation");
    expect_steps("t**2 - 3*t + 2 = 0", solve("t**2 - 3*t + 2 = 0", "factoring", "t"), plain_solve("t**2 - 3*t + 2 = 0", "t"), {"(t - 2)*(t - 1) = 0"});
}

void test_determinants()
{
    const auto determinant = [](const char *matrix, const char *method) {
        return ask([&](char **value, char **steps, char **error) {
            return math_sdk_determinant_method_steps(matrix, method, value, steps, error);
        });
    };
    const auto sarrus = determinant("3;3;2,1,3,0,4,1,5,2,6", "sarrus");
    expect_steps("a determinant by Sarrus", sarrus, "-11", {
        "\"after\":\"Matrix([[2, 1, 3, 2, 1], [0, 4, 1, 0, 4], [5, 2, 6, 5, 2]])\",\"rule\":\"repeat_columns\",\"data\":{\"columns\":3}",
        "\"before\":\"2*4*6 + 1*1*5 + 3*0*2\",\"after\":\"53\",\"rule\":\"falling_diagonals\",\"data\":{\"diagonals\":"
        "[[\"2\",\"4\",\"6\"],[\"1\",\"1\",\"5\"],[\"3\",\"0\",\"2\"]],\"products\":[\"48\",\"5\",\"0\"]}",
        "\"before\":\"5*4*3 + 2*1*2 + 6*0*1\",\"after\":\"64\",\"rule\":\"rising_diagonals\"",
        "\"before\":\"53 - 64\",\"after\":\"-11\",\"rule\":\"subtract_diagonals\"",
    });
    expect_steps("a determinant by cofactors", determinant("3;3;2,1,3,0,4,1,5,2,6", "cofactors"), "-11", {"cofactor_expansion", "combine_cofactors"});
    expect_steps("a determinant by rows", determinant("3;3;2,1,3,0,4,1,5,2,6", "row_reduction"), "-11", {"add_row_multiple", "triangular_determinant"});
    expect_steps("a determinant that is 0 by Sarrus", determinant("3;3;1,2,3,4,5,6,7,8,9", "sarrus"), "0", {"225 - 225"});
    expect_steps("a determinant that is 0 by rows", determinant("3;3;1,2,3,4,5,6,7,8,9", "row_reduction"), "0", {"triangular_determinant"});
    expect_steps("a determinant with letters by Sarrus", determinant("3;3;a,0,0,0,b,0,0,0,c", "sarrus"), "a*b*c", {"a*b*c + 0*0*0 + 0*0*0"});
    expect_steps("negative entries", determinant("3;3;-1,2,0,3,-4,1,0,5,-2", "sarrus"), "9", {"(-1)*(-4)*(-2)"});
    for (const auto &[matrix, method] : std::vector<std::pair<const char *, const char *>>{
             {"2;2;1,2,3,4", "sarrus"}, {"4;4;1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1", "sarrus"}, {"2;2;1,2,3,4", "cofactors"},
             {"3;3;a,0,0,0,b,0,0,0,c", "row_reduction"}}) {
        check(determinant(matrix, method).status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(matrix) + " by " + method);
    }
    check(determinant("2;3;1,2,3,4,5,6", "sarrus").status == MATHSDK_STATUS_INVALID_ARGUMENT, "not square");
    check(determinant("2;2;1,2,3,4", "guess").status == MATHSDK_STATUS_INVALID_ARGUMENT, "unknown method");
}

Answer limit(const char *f, const char *target, const char *method, int direction = 0)
{
    return ask([&](char **value, char **steps, char **error) {
        return math_sdk_limit_method_steps(f, "x", target, direction, method, value, steps, error);
    });
}

void test_limits()
{
    const auto expect = [](const char *f, const char *target, const char *method, const char *value,
                           const std::vector<std::string> &texts, int direction = 0) {
        expect_steps(std::string("the limit of ") + f + " by " + method, limit(f, target, method, direction), value, texts);
    };
    expect("(x**2 - 4)/(x - 2)", "2", "factoring", "4", {"indeterminate_form", "cancel_common_factor"});
    expect("(x**2 - 4)/(x - 2)", "2", "lhopital", "4", {"lhopital_rule", "\"numerator_derivative\":\"2*x\""});
    expect("(sqrt(x + 4) - 2)/x", "0", "conjugate", "1/4", {"multiply_by_conjugate"});
    expect("(sqrt(x + 4) - 2)/x", "0", "lhopital", "1/4", {"lhopital_rule"});
    expect("(3*x**2 + 1)/(5*x**2 - x)", "oo", "highest_power", "3/5", {"divide_by_highest_power"});
    expect("(3*x**2 + 1)/(5*x**2 - x)", "oo", "lhopital", "3/5", {"lhopital_rule"});
    expect("sqrt(x**2 + x) - x", "oo", "conjugate", "1/2", {"multiply_by_conjugate", "divide_by_highest_power"});
    expect("x*log(x)", "0", "lhopital", "0", {"product_as_quotient", "lhopital_rule"}, 1);
    expect("1/(x - 1) - 2/(x**2 - 1)", "1", "factoring", "1/2", {"common_denominator", "cancel_common_factor"});

    expect("sin(x)/x", "0", "notable_limit", "1", {"\"rule\":\"notable_limit\""});
    expect("sin(3*x)/x", "0", "notable_limit", "3", {
        "\"before\":\"Limit(sin(3*x)/x, x, 0)\",\"after\":\"Limit((sin(3*x)/(3*x))*3, x, 0)\",\"rule\":\"form_notable_limits\"",
        "\"before\":\"Limit(sin(3*x)/(3*x), x, 0)\",\"after\":\"1\",\"rule\":\"notable_limit\"",
        "\"after\":\"3\",\"rule\":\"limit_of_each_part\"",
    });
    expect("sin(3*x)/sin(5*x)", "0", "notable_limit", "3/5", {"(sin(3*x)/(3*x))/(sin(5*x)/(5*x))*(3/5)"});
    expect("x/sin(x)", "0", "notable_limit", "1", {"1/(sin(x)/x)"});
    expect("(1 - cos(2*x))/x**2", "0", "notable_limit", "2", {"((1 - cos(2*x))/(4*x**2))*4", "\"after\":\"1/2\",\"rule\":\"notable_limit\""});
    expect("(1 - cos(x))/x", "0", "notable_limit", "0", {"((1 - cos(x))/(x**2))*x"});
    expect("(exp(2*x) - 1)/x", "0", "notable_limit", "2", {"((-1 + exp(2*x))/(2*x))*2"});
    expect("(2**x - 1)/x", "0", "notable_limit", "log(2)", {"notable_limit"});
    expect("tan(4*x)/(2*x)", "0", "notable_limit", "2", {"(tan(4*x)/(4*x))*2"});
    expect("log(1 + 5*x)/x", "0", "notable_limit", "5", {"(log(5*x + 1)/(5*x))*5"});
    expect("sin(x - 2)/(x**2 - 4)", "2", "notable_limit", "1/4", {"(sin(x - 2)/(x - 2))*((x - 2)/(x**2 - 4))", "cancel_common_factor"});
    expect("x*tan(x)/(sin(2*x)*log(1 + x))", "0", "notable_limit", "1/2", {"(tan(x)/x)/((log(x + 1)/x)*(sin(2*x)/(2*x)))*(1/2)"});
    expect("x**2/(1 - cos(3*x))", "0", "notable_limit", "2/9", {"1/((1 - cos(3*x))/(9*x**2))*(1/9)"});
    expect("sin(x)**2/x**2", "0", "notable_limit", "1", {"(sin(x)/x)**2"});
    expect("x*sin(6/x)", "oo", "notable_limit", "6", {"\"after\":\"0*oo\"", "(sin(6/x)/(6/x))*6"});
    expect("x*(exp(1/x) - 1)", "-oo", "notable_limit", "1", {"\"after\":\"0*(-oo)\""});
    expect("(1 + 1/x)**x", "oo", "notable_limit", "E", {"\"after\":\"1**oo\"", "\"rule\":\"notable_limit\""});
    expect("(1 + 3/x)**(2*x)", "oo", "notable_limit", "exp(6)", {"form_notable_limits", "\"after\":\"E\",\"rule\":\"notable_limit\""});
    expect("((x + 2)/(x - 1))**x", "oo", "notable_limit", "exp(3)", {"form_notable_limits", "divide_by_highest_power"});
    expect("cos(x)**(1/x**2)", "0", "notable_limit", "exp(-1/2)", {"form_notable_limits", "((-1 + cos(x))/x**2)"});

    for (const auto *method : {"factoring", "conjugate", "highest_power", "notable_limit", "lhopital"}) {
        check(limit("x**2", "2", method).status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string("x**2 needs no method, as ") + method);
        check(limit("1/x", "0", method).status == MATHSDK_STATUS_DOMAIN_ERROR, std::string("1/x has no limit by ") + method);
    }
    check(limit("sin(x)/x", "0", "factoring").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "sin(x)/x is not factored");
    check(limit("x*log(x)", "0", "conjugate", 1).status == MATHSDK_STATUS_NOT_IMPLEMENTED, "x*log(x) has no conjugate");
    check(limit("sin(x)/x", "0", "guess").status == MATHSDK_STATUS_INVALID_ARGUMENT, "unknown method");
    check(limit("sin(x)/x", "0", nullptr).status == MATHSDK_STATUS_INVALID_ARGUMENT, "no method");
}

Answer integral(const char *f, const char *method, const char *lower = nullptr, const char *upper = nullptr)
{
    return ask([&](char **value, char **steps, char **error) {
        return math_sdk_integral_method_steps(f, "x", lower, upper, method, value, steps, error);
    });
}

void test_integrals()
{
    const auto expect = [](const char *f, const char *method, const std::vector<std::string> &texts, const char *lower = nullptr,
                           const char *upper = nullptr) {
        char *value = nullptr;
        char *error = nullptr;
        math_sdk_integral(f, "x", lower, upper, &value, &error);
        const std::string plain = value != nullptr ? value : "";
        math_sdk_free_string(value);
        math_sdk_free_string(error);
        const auto answer = integral(f, method, lower, upper);
        expect_steps(std::string("the integral of ") + f + " by " + method, answer, plain, texts);
        check(
            answer.steps.rfind("\"after\":\"" + plain + "\"") != std::string::npos
                && answer.steps.rfind("\"after\":\"" + plain + "\"") == answer.steps.rfind("\"after\":"),
            std::string("the last step of ") + f + " by " + method + " is not " + plain + " in " + answer.steps
        );
    };
    expect("(2*x + 1)**5", "substitution", {
        "\"before\":\"u = 2*x + 1\",\"after\":\"(1/2)*Integral(u**5, u)\",\"rule\":\"change_variable\"", "power_rule", "u_substitution",
    });
    expect("sin(3*x)", "substitution", {"u = 3*x", "(1/3)*Integral(sin(u), u)"});
    expect("exp(2*x)", "substitution", {"u = 2*x"});
    expect("x*(x**2 + 1)**3", "substitution", {"u = x**2 + 1", "(1/2)*Integral(u**3, u)"});
    expect("x*(x**2 + 1)**3", "expansion", {"\"rule\":\"expand\"", "x**7", "join_constant", "\"data\":{\"constant\":\"-1/8\"}"});
    expect("(x + 1)**2", "expansion", {"x**2 + 2*x + 1", "join_constant"});
    expect("x*exp(x)", "by_parts", {"integration_by_parts", "\"data\":{\"u\":\"x\",\"dv\":\"exp(x)\"}"});
    expect("log(x)", "by_parts", {"\"data\":{\"u\":\"log(x)\",\"dv\":\"1\"}"});
    expect("exp(x)*sin(x)", "by_parts", {"cyclic_by_parts", "solve_for_integral"});
    expect("x*sqrt(x + 1)", "by_parts", {"integration_by_parts"});
    expect("x*sqrt(x + 1)", "substitution", {"change_variable"});
    expect("x/(x**2 - 1)", "substitution", {"u = x**2 - 1"});
    expect("x/(x**2 - 1)", "partial_fractions", {"factor_denominator", "\"rule\":\"partial_fractions\""});
    expect("sin(x)*cos(x)", "substitution", {"change_variable"});
    expect("tan(x)", "substitution", {"u = cos(x)"});
    expect("sin(x)**3", "substitution", {"u = cos(x)"});
    expect("1/(1 + cos(x))", "substitution", {"u = tan((1/2)*x)"});
    expect("1/x + cos(2*x)", "substitution", {"log_rule", "u = 2*x"});
    expect("x*exp(x) + x**2", "by_parts", {"integration_by_parts", "sum_rule"});
    expect("3*x*exp(x)", "by_parts", {"integration_by_parts", "constant_multiple"});
    expect("x*(x**2 + 1)**3", "substitution", {"evaluate_upper_bound", "subtract_bounds"}, "0", "1");
    expect("x*(x**2 + 1)**3", "expansion", {"\"rule\":\"expand\"", "subtract_bounds"}, "0", "1");
    expect("x*exp(-x)", "by_parts", {"integration_by_parts", "limit_at_upper_bound"}, "0", "oo");
    check(integral("x*(x**2 + 1)**3", "expansion", "0", "1").value == "15/8", "the same value by another path");

    for (const auto &[f, method] : std::vector<std::pair<const char *, const char *>>{
             {"x*exp(x)", "substitution"}, {"x**2", "substitution"}, {"x**2", "by_parts"}, {"x**2", "expansion"},
             {"sin(x)", "partial_fractions"}, {"(x + 1)**20", "expansion"}, {"exp(x**2)", "by_parts"},
             {"1/x", "substitution"}, {"x**(-3)", "substitution"}, {"2**x", "substitution"}, {"sin(x)", "substitution"},
             {"sin(x)**2", "substitution"}, {"sin(x)**2*cos(x)**4", "substitution"}}) {
        check(integral(f, method).status == MATHSDK_STATUS_NOT_IMPLEMENTED, std::string(f) + " by " + method);
    }
    check(integral("(2*x - 1)**(-2)", "substitution", "0", "1").status == MATHSDK_STATUS_DOMAIN_ERROR, "a divergent integral by a method");
    check(integral("x*exp(x)", "guess").status == MATHSDK_STATUS_INVALID_ARGUMENT, "unknown method");
    check(integral("", "by_parts").status == MATHSDK_STATUS_INVALID_ARGUMENT, "no integrand");
}

} // namespace

int main()
{
    test_determinants();
    test_limits();
    test_integrals();
    test_factoring();
    test_completing_the_square();
    test_formula();
    test_solve_methods();
    if (failures == 0) {
        std::cout << "All chosen method tests passed\n";
    }
    return failures == 0 ? 0 : 1;
}
