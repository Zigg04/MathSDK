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

Answer matrix(const char *operation, const char *a)
{
    return ask([&](char **value, char **steps, char **error) {
        return math_sdk_matrix_op_steps(operation, a, nullptr, value, steps, error);
    });
}

Answer linear_system(const char *equations, const char *variables, const char *method = nullptr)
{
    return ask([&](char **value, char **steps, char **error) {
        return method == nullptr
            ? math_sdk_solve_linear_system_steps(equations, variables, value, steps, error)
            : math_sdk_solve_linear_system_method_steps(equations, variables, method, value, steps, error);
    });
}

Answer eigen(const char *a)
{
    return ask([&](char **value, char **steps, char **error) { return math_sdk_eigen_steps(a, value, steps, error); });
}

void expect(const std::string &what, const Answer &answer, const std::string &value)
{
    check(answer.status == MATHSDK_STATUS_OK && answer.value == value, what + " is " + answer.value);
}

struct Case
{
    const char *first;
    const char *second;
    const char *value;
};

// The reviews of chapters 1 and 2 of Anton's book.
void test_anton()
{
    const std::vector<Case> matrices{
        {"2;2;-4,2,3,3", "-18", "2;2;-1/6,1/9,1/6,2/9"},
        {"2;2;7,-1,-2,-6", "-44", "2;2;3/22,-1/44,-1/22,-7/44"},
        {"3;3;-1,5,2,0,2,-1,-3,1,1", "24", "3;3;1/8,-1/8,-3/8,1/8,5/24,-1/24,1/4,-7/12,-1/12"},
        {"3;3;-1,-2,-3,-4,-5,-6,-7,-8,-9", "0", ""},
        {"3;3;3,0,-1,1,1,1,0,4,2", "-10", "3;3;1/5,2/5,-1/10,1/5,-3/5,2/5,-2/5,6/5,-3/10"},
        {"3;3;-5,1,4,3,0,2,1,-2,2", "-48", "3;3;-1/12,5/24,-1/24,1/12,7/24,-11/24,1/8,3/16,1/16"},
        {"4;4;3,6,0,1,-2,3,1,4,1,0,-1,1,-9,2,-2,2", "329",
         "4;4;10/329,-2/329,52/329,-27/329,55/329,-11/329,-43/329,16/329,-3/47,10/47,-25/47,-6/47,-31/329,72/329,102/329,-15/329"},
        {"4;4;-1,-2,-3,-4,4,3,2,1,1,2,3,4,-4,-3,-2,-1", "0", ""},
        {"5;5;0,0,0,0,-3,0,0,0,-4,0,0,0,-1,0,0,0,2,0,0,0,5,0,0,0,0", "-120",
         "5;5;0,0,0,0,1/5,0,0,0,1/2,0,0,0,-1,0,0,0,-1/4,0,0,0,-1/3,0,0,0,0"},
    };
    for (const auto &each : matrices) {
        expect(std::string("determinant ") + each.first, matrix("determinant", each.first), each.second);
        const auto inverse = matrix("inverse", each.first);
        if (*each.value != '\0') {
            expect(std::string("inverse ") + each.first, inverse, each.value);
        } else {
            check(
                inverse.status == MATHSDK_STATUS_DOMAIN_ERROR && inverse.has("singular_matrix"),
                std::string("steps of a matrix without an inverse: ") + each.first
            );
        }
    }

    const std::vector<Case> systems{
        {"3*x - y + 4*w = 1; 2*x + 3*z + 3*w = -1", "x,y,z,w",
         "{\"x\":\"(-3/2)*w + (-3/2)*z - 1/2\",\"y\":\"(-1/2)*w + (-9/2)*z - 5/2\",\"z\":\"z\",\"w\":\"w\"}"},
        {"x + 4*y = -1; -2*x - 8*y = 2; 3*x + 12*y = -3", "x,y", "{\"x\":\"-4*y - 1\",\"y\":\"y\"}"},
        {"2*x - 4*y + z = 6; -4*x + 3*z = -1; y - z = 3", "x,y,z", "{\"x\":\"-17/2\",\"y\":\"-26/3\",\"z\":\"-35/3\"}"},
        {"3*x + y = -2; -9*x - 3*y = 6; 6*x + 2*y = 1", "x,y", ""},
        {"3/5*u - 4/5*v = x; 4/5*u + 3/5*v = y", "u,v", "{\"u\":\"(3/5)*x + (4/5)*y\",\"v\":\"(-4/5)*x + (3/5)*y\"}"},
        {"x + y + z = 9; x + 5*y + 10*z = 44", "x,y,z", "{\"x\":\"(5/4)*z + 1/4\",\"y\":\"(-9/4)*z + 35/4\",\"z\":\"z\"}"},
        {"a*x + b*z = 2; a*x + a*y + 4*z = 4; a*y + 2*z = b", "x,y,z",
         "{\"x\":\"-b/a + 2*a**(-1)\",\"y\":\"b/a - 2*a**(-1)\",\"z\":\"1\"}"},
        {"a - b - 6 = -3; -2 + b + 2*c = -1; a - 3 - 2*c = -3", "a,b,c", "{\"a\":\"2\",\"b\":\"-1\",\"c\":\"1\"}"},
        {"a + b + c = 2; a - b + c = 6; 4*a + 2*b + c = 3", "a,b,c", "{\"a\":\"1\",\"b\":\"-2\",\"c\":\"3\"}"},
        {"-x + y + 3*z = 1; y + z = 2; x - z = 0", "x,y,z", "{\"x\":\"-1\",\"y\":\"3\",\"z\":\"-1\"}"},
        {"-x + y + 3*z = -3; y + z = 1; x - z = 5", "x,y,z", "{\"x\":\"6\",\"y\":\"0\",\"z\":\"1\"}"},
        {"3*x + z - x - 2*y = 2; 3*y + w - 4*x = -2; -x + 2*z - z - 2*w = 5; -y + 2*w - 4*z = 4", "x,y,z,w",
         "{\"x\":\"-113/37\",\"y\":\"-160/37\",\"z\":\"-20/37\",\"w\":\"-46/37\"}"},
    };
    for (const auto &each : systems) {
        const auto answer = linear_system(each.first, each.second);
        if (*each.value != '\0') {
            expect(each.first, answer, each.value);
        } else {
            check(
                answer.status == MATHSDK_STATUS_DOMAIN_ERROR && answer.has("\"after\":\"0 = 5\""),
                std::string("steps of a system without a solution: ") + answer.steps
            );
        }
    }
    check(
        linear_system("x + y + z = 4; z = 2; (a**2 - 4)*z = a - 2", "x,y,z").status == MATHSDK_STATUS_NOT_IMPLEMENTED,
        "a system that only has a solution for some values of a letter"
    );
}

// Exercises 4 and 5 of chapter 8 of Rudin's book.
void test_rudin()
{
    const std::vector<std::vector<const char *>> limits{
        {"(b**x - 1)/x", "x", "0", "log(b)"},
        {"log(1 + x)/x", "x", "0", "1"},
        {"(1 + x)**(1/x)", "x", "0", "E"},
        {"(1 + x/n)**n", "n", "oo", "exp(x)"},
        {"(E - (1 + x)**(1/x))/x", "x", "0", "(1/2)*E"},
        {"n/log(n)*(n**(1/n) - 1)", "n", "oo", "1"},
        {"(tan(x) - x)/(x*(1 - cos(x)))", "x", "0", "2/3"},
        {"(x - sin(x))/(tan(x) - x)", "x", "0", "1/2"},
    };
    for (const auto &each : limits) {
        expect(each[0], ask([&](char **value, char **, char **error) {
            return math_sdk_limit(each[0], each[1], each[2], 0, value, error);
        }), each[3]);
    }
}

void test_row_operations()
{
    const char *const system = "x + y + 2*z = 9; 2*x + 4*y - 3*z = 1; 3*x + 6*y - 5*z = 0";
    const std::string by_rows =
        "augmented_matrix add_row_multiple add_row_multiple scale_row add_row_multiple scale_row add_row_multiple "
        "add_row_multiple add_row_multiple read_solution";
    const auto answer = linear_system(system, "x,y,z");
    check(answer.rules() == by_rows, "rules of Gauss-Jordan: " + answer.rules());
    check(answer.has("{\"row\":2,\"with\":1,\"factor\":\"-2\",\"columns\":3}"), "data of a row operation: " + answer.steps);
    check(linear_system(system, "x,y,z", "cramer").has("cramer_rule"), "a 3x3 system by Cramer");
    check(
        linear_system("x + y = 3; x - y = 1", "x,y", "gauss_jordan").rules()
            == "augmented_matrix add_row_multiple scale_row add_row_multiple read_solution",
        "a 2x2 system by rows"
    );
    check(linear_system("x + y = 3; x - y = 1", "x,y").has("cramer_rule"), "a 2x2 system stays with Cramer");
    check(
        linear_system("x + y = 1; 2*x + 2*y = 2", "x,y", "gauss_jordan").status == MATHSDK_STATUS_OK,
        "many solutions by rows"
    );
    check(
        linear_system("x + y = 1; 2*x + 2*y = 2", "x,y", "cramer").status == MATHSDK_STATUS_NOT_IMPLEMENTED,
        "many solutions by Cramer"
    );
    check(
        linear_system("a*x + y = 1; x + y = 2", "x,y", "gauss_jordan").status == MATHSDK_STATUS_NOT_IMPLEMENTED,
        "a pivot with a letter could be 0"
    );
    check(
        linear_system("x + y = 1; x - y = 2", "x,y", "other").status == MATHSDK_STATUS_INVALID_ARGUMENT,
        "an unknown method"
    );

    const auto inconsistent = linear_system("x + y = 1; x + y = 2", "x,y");
    check(
        inconsistent.status == MATHSDK_STATUS_DOMAIN_ERROR
            && inconsistent.rules() == "augmented_matrix add_row_multiple inconsistent_row",
        "steps of a 2x2 system without a solution: " + inconsistent.rules()
    );

    const auto determinant = matrix("determinant", "5;5;0,1,2,3,4,1,0,1,2,3,2,1,0,1,2,3,2,1,0,1,4,3,2,1,0");
    expect("a 5x5 determinant", determinant, "32");
    check(determinant.has("\"before\":\"-det(Matrix([[1, 0, 1, 2, 3]"), "three swaps change the sign: " + determinant.steps);
    check(matrix("determinant", "2;2;a,b,c,d").status == MATHSDK_STATUS_OK, "a determinant with letters");
    check(
        matrix("inverse", "3;3;a,0,0,0,1,0,0,0,1").has("adjugate"),
        "an inverse with letters stays with the adjugate"
    );
    check(
        matrix("inverse", "2;2;1,2,2,4").rules() == "determinant_2x2 singular_matrix",
        "a 2x2 matrix without an inverse"
    );
}

std::string with(const std::string &polynomial, const std::string &values, bool diagonalizable)
{
    return "{\"polynomial\":\"" + polynomial + "\",\"variable\":\"t\",\"eigenvalues\":[" + values
        + "],\"diagonalizable\":" + (diagonalizable ? "true" : "false") + "}";
}

std::string value(const std::string &text, int multiplicity, const std::string &vectors)
{
    return "{\"value\":\"" + text + "\",\"multiplicity\":" + std::to_string(multiplicity) + ",\"vectors\":[" + vectors + "]}";
}

void test_eigen()
{
    const auto symmetric = eigen("2;2;2,1,1,2");
    expect("eigen 2x2", symmetric, with(
        "t**2 - 4*t + 3", value("1", 1, "[\"1\",\"-1\"]") + "," + value("3", 1, "[\"1\",\"1\"]"), true
    ));
    check(
        symmetric.rules()
            == "characteristic_matrix determinant_2x2 expand characteristic_equation identify_coefficients discriminant "
               "quadratic_formula use_eigenvalue add_row_multiple read_eigenvectors use_eigenvalue swap_rows "
               "add_row_multiple read_eigenvectors",
        "steps of eigen: " + symmetric.rules()
    );
    expect("eigen with a double eigenvalue and two vectors", eigen("3;3;0,0,-2,1,2,1,1,0,3"), with(
        "-t**3 + 5*t**2 - 8*t + 4",
        value("1", 1, "[\"2\",\"-1\",\"-1\"]") + "," + value("2", 2, "[\"0\",\"1\",\"0\"],[\"1\",\"0\",\"-1\"]"),
        true
    ));
    expect("eigen that is not diagonalizable", eigen("2;2;1,1,0,1"), with(
        "t**2 - 2*t + 1", value("1", 2, "[\"1\",\"0\"]"), false
    ));
    expect("complex eigenvalues", eigen("2;2;0,-1,1,0"), with(
        "t**2 + 1", value("I", 1, "[\"I\",\"1\"]") + "," + value("-I", 1, "[\"I\",\"-1\"]"), true
    ));
    expect("decimal entries", eigen("2;2;0.5,0.25,0,1"), with(
        "t**2 - (3/2)*t + 1/2", value("1/2", 1, "[\"1\",\"0\"]") + "," + value("1", 1, "[\"1\",\"2\"]"), true
    ));
    const auto roots = eigen("2;2;1,2,3,4");
    check(
        roots.value.find("\"5/2 + (-1/2)*sqrt(33)\",\"multiplicity\":1,\"vectors\":[[\"3 + sqrt(33)\",\"-6\"]]")
            != std::string::npos,
        "eigenvalues with a root: " + roots.value
    );
    const auto rounded = eigen("3;3;0,0,2,1,0,0,0,1,0");
    check(
        rounded.value.find("{\"value\":\"1.25992104989487\",\"multiplicity\":1,\"vectors\":[[\"1.5874010519682\",\"1.25992104989487\",\"1\"]]}")
                != std::string::npos
            && rounded.value.find("-0.629960524947437 + 1.09112363597172*I") != std::string::npos,
        "eigenvalues without a short exact form: " + rounded.value
    );
    // (t**3 - 2)*(t**3 - 3)
    check(eigen("6;6;0,0,2,0,0,0,1,0,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,3,0,0,0,1,0,0,0,0,0,0,1,0").status != MATHSDK_STATUS_INTERNAL_ERROR,
        "two factors without rational roots");
    check(eigen("2;2;a,1,1,2").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "a letter in the matrix");
    check(eigen("2;2;sqrt(2),1,1,2").status == MATHSDK_STATUS_NOT_IMPLEMENTED, "a root in the matrix");
    check(eigen("2;3;1,2,3,4,5,6").status == MATHSDK_STATUS_INVALID_ARGUMENT, "a matrix that is not square");
    check(eigen("").status == MATHSDK_STATUS_INVALID_ARGUMENT, "an empty matrix");
    check(eigen("2;2;1,2").status == MATHSDK_STATUS_INVALID_ARGUMENT, "a matrix with missing entries");
}

} // namespace

int main()
{
    test_anton();
    test_rudin();
    test_row_operations();
    test_eigen();
    if (failures != 0) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "linear algebra: all passed\n";
    return 0;
}
