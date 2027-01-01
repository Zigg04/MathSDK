#include "mathsdk/math_sdk.h"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

// The exercises are those of the reviews of chapters 1, 2, 3, 4, 5, 7 and 8 and of
// section 8.6 of Louis Leithold, "El Cálculo", 7th edition (pages 95, 192, 289, 398,
// 504, 634, 736 and 697), with the variable renamed to x. Those that ask for a proof,
// a graph or a word problem are left out.
// The expected values were computed with mpmath or by hand, not with MathSDK.

namespace
{

enum Coverage { solved, pending, diverges };

struct Antiderivative {
    int chapter;
    int exercise;
    const char *integrand;
    Coverage coverage;
};

struct DefiniteIntegral {
    int chapter;
    int exercise;
    const char *integrand;
    const char *lower;
    const char *upper;
    double expected;
    Coverage coverage;
};

struct Limit {
    int chapter;
    int exercise;
    const char *expression;
    const char *target;
    int direction;
    double expected;
};

struct Derivative {
    int chapter;
    int exercise;
    const char *expression;
    int order;
    double x;
    double expected;
};

// At a point of the curve.
struct ImplicitDerivative {
    int chapter;
    int exercise;
    const char *equation;
    double x;
    double y;
    double expected;
};

struct TaylorPolynomial {
    int chapter;
    int exercise;
    const char *expression;
    const char *around;
    int degree;
    double x;
    double expected;
};

struct Study {
    int chapter;
    int exercise;
    const char *expression;
    const char *part;
    Coverage coverage;
};

// The sum is 0 for a series whose sum the book does not ask for.
struct Series {
    int exercise;
    const char *term;
    const char *start;
    const char *convergence;
    double sum;
    Coverage coverage;
};

const double pi = std::acos(-1.0);
const double infinity = std::numeric_limits<double>::infinity();

const std::vector<Antiderivative> antiderivatives = {
    {7, 1, "tan(4*x)**2*cos(4*x)**4", solved},
    {7, 2, "(5*x**2-3)/(x**3-x)", solved},
    {7, 3, "exp(x)/sqrt(4-exp(x))", solved},
    {7, 4, "1/(x**2*sqrt(a**2+x**2))", solved},
    {7, 5, "atan(sqrt(x))", solved},
    {7, 6, "1/(2*x**2+5*x+3)", solved},
    {7, 7, "cos(x/3)**2", solved},
    {7, 8, "(sqrt(x+1)+1)/(sqrt(x+1)-1)", solved},
    {7, 9, "(x**2+1)/(x-1)**3", solved},
    {7, 10, "1/(sqrt(x)+1)", solved},
    {7, 11, "sin(x)*sin(3*x)", solved},
    {7, 12, "cos(x)*cos(2*x)", solved},
    {7, 13, "1/(x+x**(4/3))", solved},
    {7, 14, "x*sqrt(2*x-x**2)", solved},
    {7, 15, "(sec(3*x)+csc(3*x))**2", solved},
    {7, 16, "1/sqrt(exp(x)-1)", solved},
    {7, 17, "(2*x**3+11*x+8)/(x**3+4*x**2+4*x)", solved},
    {7, 18, "x**3*exp(3*x)", solved},
    {7, 19, "(x**4+1)/(x**4-1)", solved},
    {7, 20, "sqrt(x**2-4)/x**2", solved},
    {7, 21, "sin(3*x)**4*cos(3*x)**2", solved},
    {7, 22, "x*sin(2*x)**2", solved},
    {7, 23, "1/sqrt(3-4*x-x**2)", solved},
    {7, 24, "(4*x**2+x-2)/(x**3-5*x**2+8*x-4)", solved},
    {7, 25, "x**3*cos(x**2)", solved},
    {7, 26, "x/(9+16*x**4)", solved},
    {7, 27, "exp(x/2)*cos(2*x)", solved},
    {7, 28, "1/(x**(5/8)-x**(1/8))", solved},
    {7, 29, "sin(x)*cos(x)/(4+sin(x)**4)", solved},
    {7, 30, "1/(x*sqrt(x**2+x+1))", solved},
    {7, 31, "sin(x)/(1+cos(x)**2)", solved},
    {7, 32, "1/(x*log(x)*(log(x)-1))", solved},
    {7, 33, "sqrt(4*x-x**2)", solved},
    {7, 34, "1/sqrt(1-x+3*x**2)", solved},
    {7, 35, "1/(x**3+x)", solved},
    {7, 36, "1/(5+4*cos(2*x))", solved},
    {7, 37, "exp(x)/sqrt(4-9*exp(2*x))", solved},
    {7, 38, "(sqrt(x)-1)/(sqrt(x)+1)", solved},
    {7, 39, "cot(3*x)**2*csc(3*x)**4", solved},
    {7, 40, "1/(x*sqrt(5*x-6-x**2))", solved},
    {7, 41, "x**2*asin(x)", solved},
    {7, 42, "cot(x)/(3+2*sin(x))", solved},
    {7, 43, "1/(sin(x)-2*csc(x))", solved},
    {7, 44, "cos(x)*log(sin(x))", solved},
    {7, 45, "cos(3*x)/(sin(3*x)*sqrt(sin(3*x)**2-1/4))", solved},
    {7, 46, "tan(x)*sin(x)", solved},
    {7, 47, "asin(sqrt(2*x))/sqrt(1-2*x)", solved},
    {7, 48, "log(x**2+1)", solved},
    {7, 49, "1/(5+4*sec(x))", solved},
    {7, 50, "1/(2+2*sin(x)+cos(x))", solved},
    {7, 51, "sin(n*x)**5", solved},
    {7, 52, "tan(x)**n*sec(x)**4", pending},
    {7, 53, "x**n*log(x)", solved},
    {7, 54, "sqrt(tan(x))", pending},
    {4, 1, "2*x**3-x**2+3", solved},
    {4, 2, "5*x*(2+3*x**2)**8", solved},
    {4, 3, "x**4*sqrt(x**5-1)", solved},
    {4, 4, "sqrt(x)*(1+x**2)", solved},
    {4, 5, "x/sqrt(2*x+3)", solved},
    {4, 6, "x**3*sqrt(x**2+3)", solved},
    {4, 7, "tan(3*x)**2", solved},
    {4, 8, "x*csc(x**2)**2", solved},
    {4, 9, "(5*cos(x)**2-3*tan(x))/cos(x)", solved},
    {4, 10, "sin(2*x)**3*cot(2*x)", solved},
    {5, 35, "3*exp(2*x)/(1+exp(2*x))", solved},
    {5, 36, "exp(x**2-2*x)*(x-1)", solved},
    {5, 37, "exp(3*x)+2**(3*x)", solved},
    {5, 38, "10**log(x**2)/x", solved},
    {5, 39, "exp(x)*2**exp(x)", solved},
    {5, 40, "(10**x+1)/(10**x-1)", solved},
    {5, 41, "4*x/sqrt(1-x**4)", solved},
    {5, 42, "1/(9*exp(x)+exp(-x))", solved},
    {5, 43, "1/(x**2+2*x+10)", solved},
    {5, 44, "1/sqrt(5+4*x-x**2)", solved},
    {5, 45, "1/sqrt(exp(2*x)-8)", solved},
    {5, 46, "x*coth(x**2/2)", solved},
    {5, 47, "tanh(3*x)**2", solved},
    {5, 48, "cosh(x)/sqrt(sinh(x))", solved},
};

const std::vector<DefiniteIntegral> definite_integrals = {
    {7, 55, "sqrt(2+2*cos(x))", "0", "pi", 4.0, solved},
    {7, 56, "sqrt((1-x)/x)", "1/2", "1", 0.28539816339744831, solved},
    {7, 57, "(2*x**2+x+4)/(x**3+4*x**2)", "1", "2", 0.86464311358790925, solved},
    {7, 58, "1/(exp(x)+exp(-x))", "0", "1", 0.43288474161982931, solved},
    {7, 59, "x**3/sqrt(4+x**2)", "0", "2", 1.5620971670050799, solved},
    {7, 60, "sin(x)**3*cos(x)**3", "0", "pi/2", 0.083333333333333333, solved},
    {7, 61, "x**2/(16-x**2)**(3/2)", "-2", "2*sqrt(3)", 0.73860474996360644, solved},
    {7, 62, "x*exp(x)/(1+x)**2", "0", "1", 0.35914091422952262, pending},
    {7, 63, "sec(x)**4", "0", "pi/4", 1.3333333333333333, solved},
    {7, 64, "(1-x)/(x**2+3*x+2)", "0", "2", 0.11778303565638345, solved},
    {7, 65, "cot(2*x)**3", "pi/12", "pi/8", 0.32671320486001367, solved},
    {7, 66, "2*x + x**2", "0", "2", 6.6666666666666667, solved},
    {7, 67, "sqrt(2*x+x**2)", "0", "1", 1.0735718591064689, solved},
    {7, 68, "log(x)**2", "1", "2", 0.18831730559662161, solved},
    {7, 69, "(2*x**2-2*x+1)/(x**3+x)", "sqrt(3)/3", "1", 0.22843992278983816, solved},
    {7, 70, "x**3/sqrt(2-x**2)", "sqrt(2)/2", "1", 0.17045064042071691, solved},
    {7, 71, "log(sqrt(exp(1)*x))/log(10)", "1", "10", 5.0, solved},
    {7, 72, "abs(sin(x)-cos(x))", "0", "2*pi", 5.6568542494923802, solved},
    {7, 73, "(x+2)/(x+1)**2", "1", "2", 0.57213177477483105, solved},
    {7, 74, "x*exp(x**2)*cos(x**2)", "0", "sqrt(pi/2)", (std::exp(pi / 2) - 1) / 4, solved},
    {7, 75, "abs(cos(x)**3)", "0", "pi", 1.3333333333333333, solved},
    {7, 76, "abs(tan(x)**5)", "-pi/4", "pi/4", 0.19314718055994531, solved},
    {7, 77, "2*x/(x**3-x**2-x+1)", "0", "1/2", 0.45069385566594515, solved},
    {7, 78, "x**3*sqrt(1+x**2)", "0", "1", 0.32189514164974601, solved},
    {7, 79, "x/sqrt(1-4*x**4)", "0", "1/2", 0.13089969389957472, solved},
    {7, 80, "1/cos(3*x)**4", "0", "pi/12", 0.44444444444444444, solved},
    {7, 81, "1/(12+13*cos(x))", "0", "pi/2", 0.081093021621632876, solved},
    {7, 82, "sin(x/2)/(1+cos(x/2))", "2*pi/3", "pi", 0.81093021621632876, solved},
    {7, 83, "sqrt(4-sqrt(x))", "0", "16", 17.066666666666667, solved},
    {7, 84, "1/((x+2)*sqrt(x+1))", "0", "3", 0.64350110879328439, solved},
    {7, 119, "1/(2*x+3)", "-2", "0", 0.0, diverges},
    {7, 120, "1/sqrt(exp(x))", "0", "oo", 2.0, solved},
    {7, 121, "1/(x-2)**2", "-oo", "0", 0.5, solved},
    {7, 122, "x/sqrt(x-2)", "2", "4", 7.5424723326565069, solved},
    {4, 11, "x**2", "2", "4", 18.666666666666667, solved},
    {4, 12, "x**3", "0", "3", 20.25, solved},
    {4, 13, "x**3-1", "1", "2", 2.75, solved},
    {4, 14, "x**2+2", "-3", "2", 21.666666666666667, solved},
    {4, 15, "12*x/(x**2-1)**2", "2", "3", 1.25, solved},
    {4, 16, "2*x**3*sqrt(x**2+2)", "-5", "5", 0.0, solved},
    {4, 17, "sin(2*x)/cos(2*x)**2", "0", "pi/6", 0.5, solved},
    {4, 18, "sin(x/2)**2*cos(x/2)", "pi/3", "pi", 0.58333333333333333, solved},
    {4, 19, "x**2/sqrt(x+2)", "-1", "7", 43.466666666666667, solved},
    {4, 20, "x/sqrt(5-x)", "1", "2", 0.81026020611564832, solved},
    {4, 21, "tan(x/3)**2+sec(x/3)**2", "0", "pi/2", 1.893305288342858, solved},
    {4, 22, "(1-cos(x))*csc(x)**2", "pi/6", "pi/3", 0.30940107675850306, solved},
    {4, 55, "abs(x-2)**3", "-3", "3", 156.5, solved},
    {4, 56, "x*abs(x-3)", "-2", "2", -5.3333333333333333, solved},
    {5, 49, "x**2*exp(x**3)", "0", "2", 993.31932901390942, solved},
    {5, 50, "(exp(2*x)+1)**2", "0", "1", 20.78859360721671, solved},
    {5, 51, "x**(1/3)/(x**(4/3)+4)", "1", "8", 1.039720770839918, solved},
    {5, 52, "(4*x**(-3)+2)/(x**(-2)-x)", "1/3", "1/2", 1.8134425617160087, solved},
    {5, 53, "exp(2*x)/(exp(x)-5)", "0", "log(2)", -0.43841036225890464, solved},
    {5, 54, "1/(x*log(x))", "E", "exp(2)", 0.69314718055994531, solved},
    {5, 55, "(x+2)/sqrt(4*x-x**2)", "1", "2", 1.8264459099620728, solved},
    {5, 56, "(2*x+6)/(x**2+2*x+5)", "-1", "1", 2.2639435073548419, solved},
    {5, 57, "sqrt(cosh(x)**2-1)", "0", "1", 0.54308063481524378, pending},
    {5, 58, "sech(x/2)**2", "0", "2", 1.5231883119115298, solved},
};

const std::vector<Limit> limits = {
    {7, 91, "atan(x)/x", "0", 0, 1.0},
    {7, 92, "tan(x)/x", "0", 0, 1.0},
    {7, 93, "(x**3-8)/(x**3-2*x**2+4*x-8)", "2", 0, 1.5},
    {7, 94, "cos(pi*x)/(2*x-1)", "1/2", 0, -pi / 2},
    {7, 95, "sin(2*x)/(x-sin(5*x))", "0", 0, -0.5},
    {7, 96, "(x**3-3*x+2)/(2*x**3-3*x**2+4*x-3)", "1", 0, 0.0},
    {7, 97, "log(x-2)/(x-3)", "3", 0, 1.0},
    {7, 98, "x**2/(exp(x)-1)", "0", 0, 0.0},
    {7, 99, "log(sin(x))/log(cot(x))", "0", 1, -1.0},
    {7, 100, "log(x)/x", "oo", 0, 0.0},
    {7, 101, "x/exp(x)", "oo", 0, 0.0},
    {7, 102, "x**tan(x)", "0", 1, 1.0},
    {7, 103, "(sin(x)**2)**tan(x)", "pi/2", 0, 1.0},
    {7, 104, "x*exp(2*x)", "-oo", 0, 0.0},
    {7, 105, "tan(2*x)/sin(x)**2", "0", 1, infinity},
    {7, 106, "1/(1-sin(x))-1/cos(x)**2", "pi/2", 0, infinity},
    {7, 107, "csc(x)**2-x**(-2)", "0", 0, 1.0 / 3},
    {7, 108, "(exp(1)-(1+x)**(1/x))/x", "0", 0, std::exp(1.0) / 2},
    {7, 110, "x*log((x+1)/(x-1))", "oo", 0, 2.0},
    {7, 111, "(1+4*x)**(3/x)", "0", -1, std::exp(12.0)},
    {7, 112, "(1+exp(2*x))**(-2/x)", "oo", 0, std::exp(-4.0)},
    {7, 113, "log(log(x))/log(x-log(x))", "oo", 0, 0.0},
    {7, 114, "(x-atan(x))/(4*x**3)", "0", 0, 1.0 / 12},
    {7, 115, "(tan(x)+3)/(sec(x)-1)", "pi/2", 0, 1.0},
    {7, 116, "(sin(x)/x)**(1/x)", "0", 0, 1.0},
    {7, 117, "(exp(x)-x)**(1/x)", "oo", 0, std::exp(1.0)},
    {1, 27, "3*x**2-4*x+5", "2", 0, 9.0},
    {1, 28, "(x**2-x-6)/(x**2-5*x-14)", "-2", 0, 0.55555555555555556},
    {1, 29, "(x**2-9)/(x+3)", "-3", 0, -6.0},
    {1, 30, "(x**2-4)/(3*x**3+6)", "1", 0, -0.33333333333333333},
    {1, 31, "((4*x**2+4*x-3)/(4*x**2-1))**(1/3)", "1/2", 0, 1.2599210498948732},
    {1, 32, "(1-sqrt(1+x))/x", "0", 0, -0.5},
    {1, 33, "(sqrt(9-x)-3)/x", "0", 0, -0.16666666666666667},
    {1, 34, "sqrt((5*x+4)/(x-5))", "-4", 0, 1.3333333333333333},
    {1, 35, "(2*x**2-x-3)/(3*x**2+8*x+5)", "-1", 0, -2.5},
    {1, 36, "sqrt((x-3)/(x**3-27))", "3", 0, 0.19245008972987525},
    {1, 37, "(2*sqrt(x)-6)/(x-9)", "9", 0, 0.33333333333333333},
    {1, 38, "sqrt(25-x**2)/(x-5)", "5", -1, -infinity},
    {1, 39, "(5-sqrt(4+3*x))/(7-x)", "7", 0, 0.3},
    {1, 40, "(x**2-5)/(2*x**3-3*x**2)", "0", -1, infinity},
    {1, 42, "(sqrt(x-1)-2)/(x-5)", "5", 0, 0.25},
    {1, 45, "abs(x-1)/(x-1)", "1", -1, -1.0},
    {1, 45, "abs(x-1)/(x-1)", "1", 1, 1.0},
    {1, 49, "2*x/(16-x**2)", "-4", -1, infinity},
    {1, 49, "2*x/(16-x**2)", "-4", 1, -infinity},
    {1, 50, "(x-1)/(x**2-4)", "-2", -1, -infinity},
    {1, 50, "(x-1)/(x**2-4)", "-2", 1, infinity},
    {1, 51, "2*x/(16-x**2)", "4", -1, infinity},
    {1, 51, "2*x/(16-x**2)", "4", 1, -infinity},
    {1, 52, "(x-1)/(x**2-4)", "2", -1, -infinity},
    {1, 52, "(x-1)/(x**2-4)", "2", 1, infinity},
    {1, 53, "sqrt(x-4)/(x-5)**2", "5", 0, infinity},
    {1, 53, "(4-x)/sqrt(x-5)", "5", 1, -infinity},
    {1, 54, "sqrt(3-x)/(x+2)**2", "-2", 0, infinity},
    {1, 54, "(x-3)/sqrt(x+2)", "-2", 1, -infinity},
    {1, 55, "x/sin(3*x)", "0", 0, 0.33333333333333333},
    {1, 56, "x**2/(1-cos(x))", "0", 0, 2.0},
    {1, 57, "sin(5*x)/sin(2*x)", "0", 0, 2.5},
    {1, 58, "(1-cos(3*x))/sin(3*x)", "0", 0, 0.0},
    {1, 59, "(1-cos(x)**2)/x", "0", 0, 0.0},
    {1, 60, "4*x/tan(x)", "0", 0, 4.0},
    {1, 61, "csc(3*x)/cot(x)", "0", 0, 0.33333333333333333},
    {1, 62, "(2*x**2-3*x)/(2*sin(x))", "0", 0, -1.5},
    {1, 75, "(x**2+2*x-8)/(x**2+3*x-4)", "-4", 0, 1.2},
    {1, 79, "(abs(4-x)-3)/(x-1)", "1", 0, -1.0},
    {1, 80, "(2-sqrt(x+4))/x", "0", 0, -0.25},
    {1, 81, "x/(sqrt(x+9)-3)", "0", 0, 6.0},
    {1, 82, "(x-1)/(x**(1/3)-1)", "1", 0, 3.0},
    {5, 62, "coth(x)", "oo", 0, 1.0},
    {5, 62, "csch(x)", "oo", 0, 0.0},
    {8, 9, "(exp(-x**2/2)-cos(x))/x**4", "0", 1, 0.083333333333333333},
    {8, 11, "3*x/(x+2)", "oo", 0, 3.0},
    {8, 13, "(x**2-1)/(x**2+1)", "oo", 0, 1.0},
    {8, 14, "x**2/log(x+1)", "oo", 0, infinity},
    {8, 16, "(x+3*x**2)/(4+2*x**3)", "oo", 0, 0.0},
    {8, 17, "(1+1/x)**(2*x)", "oo", 0, 7.3890560989306502},
    {8, 18, "(x+2)**2/(x+4)-(x+2)**2/x", "oo", 0, -4.0},
    {8, 19, "5/(x**2+4)", "oo", 0, 0.0},
    {8, 20, "6*x/(2*x-1)", "oo", 0, 3.0},
    {8, 21, "(3-4*x)/(1+2*x)", "oo", 0, -2.0},
    {8, 22, "3/(x+1)", "oo", 0, 0.0},
    {8, 23, "3*x/2**(x-1)", "oo", 0, 0.0},
};

const std::vector<Derivative> derivatives = {
    {2, 1, "5*x**3-7*x**2+2*x-3", 1, 1.3, 9.15},
    {2, 2, "5*(x**4+3*x**7)", 1, 0.7, 19.213145},
    {2, 3, "x**2/4+4/x**2", 1, 1.3, -2.9913290851160674},
    {2, 4, "4/x**2-3/x**4", 1, 1.3, -0.40938019300121467},
    {2, 5, "2*x**(1/2)-1/2*x**(-1/2)", 1, 1.3, 1.0457230230199194},
    {2, 6, "(x**2-4*x+4)/(x-1)", 1, 2.5, 0.55555555555555556},
    {2, 7, "(3*x**2-4)*(4*x**3+x-1)", 1, 0.7, -12.904},
    {2, 8, "(x**4-2*x)*(4*x**2+2*x+5)", 1, 0.7, -14.06532},
    {2, 9, "(x**3+1)/(x**3-1)", 1, 1.7, -1.1324770178679925},
    {2, 10, "x**2/(x**3+8)", 1, 1.3, 0.17257266333950796},
    {2, 11, "(2*x**3-3*x+7)**4", 1, 0.7, -41.83252081344},
    {2, 12, "(4*x**4-4*x**2+1)**(-1/3)", 1, 1.3, -0.81711620374260648},
    {2, 13, "(x**2-1)**(3/2)*(x**2-4)**(1/2)", 1, 2.5, 45.8257569495584},
    {2, 14, "(x**4-x)**(-3)*(5-x**2)**(-1)", 1, 1.7, -0.010949039839745906},
    {2, 15, "(x+1)*sin(x)-x*cos(x)", 1, 0.7, 1.6305595994032167},
    {2, 16, "sin(3*x)**2", 1, 0.7, -2.6147273172407642},
    {2, 17, "sqrt(tan(4*x))", 1, 0.3, 9.4974407634481706},
    {2, 18, "x*cos(1/x)", 1, 0.7, 1.5558931492165175},
    {2, 19, "sin(cos(3*x))-sin(x)*cos(3*x)", 1, 0.7, -0.21215737292911598},
    {2, 20, "tan(2*x)*sec(x)+tan(2*sec(x))", 1, 0.3, 5.8932850646046613},
    {2, 21, "(2*x/(x**2+1))**2", 1, 0.7, 0.86337485856039498},
    {2, 22, "sqrt(x/(4-x**2))", 1, 0.7, 0.40804367527965074},
    {2, 23, "tan(x)/(1+x)", 1, 0.7, 0.71410938979384772},
    {2, 24, "(1+x**2)/sin(x)", 1, 0.7, -0.57277273998937766},
    {2, 41, "sqrt(3-2*x)", 3, 0.7, -0.92644853325245488},
    {5, 13, "log(cos(3*x))", 1, 0.3, -3.7804746526510174},
    {5, 13, "log((x**2+1)**2)", 1, 0.7, 1.8791946308724832},
    {5, 14, "cos(3*log(x))", 1, 1.3, -1.6345478069009779},
    {5, 14, "log(x**2)**2", 1, 1.3, 1.6145493197999449},
    {5, 15, "sin(exp(4*x))", 1, 0.3, -13.069398838861003},
    {5, 15, "2**tan(x)", 1, 0.7, 2.1243978779898985},
    {5, 16, "exp(sin(4*x))", 1, 0.3, 3.6810946380685251},
    {5, 16, "tan(2**x)", 1, 0.3, 7.6883224630541913},
    {5, 17, "atan(exp(x))", 1, 0.7, 0.39835272999643751},
    {5, 17, "exp(acot(x))", 1, 0.7, -1.7529397618356703},
    {5, 18, "acos(3**x)", 1, -0.7, -0.57460430715781075},
    {5, 18, "3**asin(x)", 1, 0.3, 1.6095300811340533},
    {5, 19, "sinh(2*x)**3", 1, 0.7, 46.799647265219504},
    {5, 19, "cosh(2*x**3)", 1, 0.7, 2.1787902061759435},
    {5, 20, "tanh(log(x))", 1, 1.3, 0.71861914567239259},
    {5, 20, "log(coth(x))", 1, 0.7, -1.0502538586854659},
    {5, 21, "sech(tan(x))", 1, 0.7, -0.8533831591041745},
    {5, 21, "tanh(sec(x))", 1, 0.7, 0.2798750598410105},
    {5, 22, "asinh(x**2)", 1, 0.7, 1.2571864222085239},
    {5, 22, "atanh(2*x)", 1, 0.3, 3.125},
    {5, 23, "log(((1+x)/(1-x))**2, 10)", 1, 0.3, 1.9089867336406674},
    {5, 24, "log(sqrt((2*x+1)/(x-3)))", 1, 3.7, -0.59523809523809524},
    {5, 25, "sin(x)**(2*x)", 1, 0.7, 0.42290401516613496},
    {5, 26, "x**(3/log(x))", 1, 1.3, 0.0},
    {5, 27, "acosh(sqrt(x))", 1, 1.7, 0.45834924851410565},
    {5, 28, "asec(sqrt(x**2+1))", 1, 0.7, 0.67114093959731544},
    {5, 29, "acos(tanh(2*x))", 1, 0.3, -1.6871013752436133},
    {5, 30, "acoth(csc(x))", 1, 0.7, 1.3074592597335939},
    {5, 31, "x**3*(x**2+1)**2*(x-1)**4", 1, 0.7, -0.0442155861},
    {5, 32, "sqrt(4-x**2)/(x**6+8)**(1/3)", 1, 0.7, -0.22451040957802613},
};

const std::vector<ImplicitDerivative> implicit_derivatives = {
    {2, 25, "4*x**2+4*y**2-y**3=0", 0.7, 4.1157089016402498, 0.31299765096447213},
    {2, 26, "x*y**2+2*y**3=x-2*y", 0.7, 0.29422875550375963, 0.31160776677995597},
    {2, 27, "tan(x)+tan(y)=x*y", 0.7, -0.99439171282872338, -1.0139813133356774},
    {2, 28, "sin(x+y)+sin(x-y)=1", 0.7, 0.68228299311307748, 1.4613209248582635},
    {2, 36, "x-y=sqrt(x+y)", 3.0, 1.0, 0.6},
    {2, 37, "2*x**3+2*y**3-9*x*y=0", 2.0, 1.0, 1.25},
    {2, 44, "7*y**2-x*y**3=4", 3.0, 2.0, -1.0},
    {5, 59, "y*exp(x)+x*exp(y)+x+y=0", 0.7, -0.38959179191852968, -0.25596931171951539},
};

const std::vector<TaylorPolynomial> taylor_polynomials = {
    {8, 1, "sin(x)**2", "0", 5, 0.1, 0.0099666666666666667},
    {8, 2, "exp(x**2)", "0", 4, 0.1, 1.01005},
    {8, 3, "x**(-1/2)", "9", 4, 9.1, 0.33149677207964995},
    {8, 4, "(1+x**2)**(-1)", "1", 3, 1.1, 0.4525},
    {8, 5, "x*exp(x)", "0", 6, 0.1, 0.11051709166666667},
    {8, 6, "x*cos(x)", "pi/4", 5, 0.88539816339744831, 0.56044049314621982},
};

const std::vector<Study> studies = {
    {1, 7, "2*x**3-3*x", R"("symmetry":"odd")", solved},
    {1, 7, "5*x**4+2*x**2-1", R"("symmetry":"even")", solved},
    {1, 7, "3*x**5-2*x**3+x**2-x", R"("symmetry":"none")", solved},
    {1, 7, "(x**2+1)/(x**3-x)", R"("symmetry":"odd")", solved},
    {1, 8, "(x**3-2*x)/(x**2-1)", R"("symmetry":"odd")", solved},
    {1, 8, "x/abs(x)", R"("symmetry":"odd")", solved},
    {1, 8, "x**(1/3)/x", R"("symmetry":"even")", solved},
    {1, 9, "sqrt(x**2-16)", R"("domain":[{"lower":"-oo","upper":"-4","lower_closed":false,"upper_closed":true},{"lower":"4","upper":"oo","lower_closed":true,"upper_closed":false}])", solved},
    {1, 9, "sqrt(16-x**2)", R"("domain":[{"lower":"-4","upper":"4","lower_closed":true,"upper_closed":true}])", solved},
    {1, 63, "(x+8)/(x-4)", R"("vertical_asymptotes":["4"])", solved},
    {1, 64, "(3*x-2)/(x-2)", R"("vertical_asymptotes":["2"])", solved},
    {1, 65, "1-1/x**2", R"("vertical_asymptotes":["0"])", solved},
    {1, 66, "-2/(x**2-x-6)", R"("vertical_asymptotes":["-2","3"])", solved},
    {1, 67, "5*x**2/(x**2-4)", R"("vertical_asymptotes":["-2","2"])", solved},
    {1, 68, "2*x**2/(x**2-1)", R"("vertical_asymptotes":["-1","1"])", solved},
    {1, 69, "(x+2)/(x**2+x-2)", R"("discontinuities":[{"x":"-2","kind":"removable","left":"-1/3","right":"-1/3"},{"x":"1","kind":"infinite","left":"-oo","right":"oo"}])", solved},
    {1, 70, "(x**4-1)/(x**2-1)", R"("discontinuities":[{"x":"-1","kind":"removable","left":"2","right":"2"},{"x":"1","kind":"removable","left":"2","right":"2"}])", solved},
    {1, 78, "abs(2*x-6)/(2*x-6)", R"("discontinuities":[{"x":"3","kind":"jump","left":"-1","right":"1"}])", solved},
    {3, 25, "x**3+3*x**2-4", R"("maxima":[{"x":"-2","y":"0"}],"minima":[{"x":"0","y":"-4"}])", solved},
    {3, 37, "x**3+3*x**2-4", R"("inflections":[{"x":"-1","y":"-2"}])", solved},
    {3, 26, "x**3+2*x**2+x-5", R"("maxima":[{"x":"-1","y":"-5"}],"minima":[{"x":"-1/3","y":"-139/27"}])", solved},
    {3, 38, "x**3+2*x**2+x-5", R"("inflections":[{"x":"-2/3","y":"-137/27"}])", solved},
    {3, 27, "(x-3)**(5/3)+1", R"("maxima":[],"minima":[])", solved},
    {3, 39, "(x-3)**(5/3)+1", R"("inflections":[{"x":"3","y":"1"}])", solved},
    {3, 28, "(x+2)**(4/3)-3", R"("maxima":[],"minima":[{"x":"-2","y":"-3"}])", solved},
    {3, 40, "(x+2)**(4/3)-3", R"("inflections":[])", solved},
    {3, 31, "(x+1)**(2/3)*(x-3)**2", R"("maxima":[{"x":"0","y":"9"}],"minima":[{"x":"-1","y":"0"},{"x":"3","y":"0"}])", solved},
    {3, 32, "x*sqrt(25-x**2)", R"("y":"25/2"}],"minima":[{"x":")", solved},
    {3, 44, "x*sqrt(25-x**2)", R"("inflections":[{"x":"0","y":"0"}])", solved},
    {3, 33, "(x-4)**2*(x+2)**3", R"("maxima":[{"x":"8/5","y":"839808/3125"}],"minima":[{"x":"4","y":"0"}])", solved},
    {3, 34, "(x-1)**3*(x-3)", R"("maxima":[],"minima":[{"x":"5/2","y":"-27/16"}])", solved},
    {3, 34, "(x-1)**3*(x-3)", R"("inflections":[{"x":"1","y":"0"},{"x":"2","y":"-1"}])", solved},
    {3, 29, "x-tan(x)", R"("maxima":[],"minima":[])", pending},
};

const std::vector<Series> series = {
    {1, "3/4**(n+1)", "1", "absolute", 0.25, solved},
    {2, "log((2*n-1)/(2*n+1))", "1", "divergent", 0.0, solved},
    {3, "(3/4)**n", "1", "absolute", 3.0, solved},
    {4, "exp(-2*n)", "1", "absolute", 0.15651764274966565, solved},
    {5, "(n-1)/(n+1)", "1", "divergent", 0.0, solved},
    {7, "sin(pi/3)**n", "0", "absolute", 7.4641016151377546, solved},
    {8, "cos(pi/3)**n", "0", "absolute", 2.0, solved},
    {9, "1/((3*n-1)*(3*n+2))", "1", "absolute", 0.16666666666666667, solved},
    {10, "3/2*(1/5)**n", "1", "absolute", 0.375, solved},
    {12, "1/4**n+1/3**n", "1", "absolute", 0.83333333333333333, solved},
    {13, "2/(n**2+6*n)", "1", "absolute", 0.81666666666666667, solved},
    {14, "1/(2*n+1)**3", "1", "absolute", 0.0, solved},
    {15, "cos(pi/(2*n**2-1))", "1", "divergent", 0.0, solved},
    {16, "(3+sin(n))/n**2", "1", "absolute", 0.0, solved},
    {17, "factorial(n)**2/factorial(2*n)", "1", "absolute", 0.0, solved},
    {18, "n/sqrt(3*n+2)", "1", "divergent", 0.0, solved},
    {19, "(-1)**n*log(1/n)", "1", "divergent", 0.0, solved},
    {20, "(-1)**(n+1)/(1+sqrt(n))", "1", "conditional", 0.0, solved},
    {21, "1/(n*log(n)**2)", "2", "absolute", 0.0, solved},
    {22, "log(n)/n**2", "1", "absolute", 0.0, solved},
    {23, "2/(5*n)-3/(2*n)", "1", "divergent", 0.0, solved},
    {24, "factorial(n)/10**n", "0", "divergent", 0.0, solved},
    {25, "1/(1+2*log(n))", "1", "divergent", 0.0, solved},
    {26, "abs(sec(n))/n**(3/4)", "1", "", 0.0, pending},
    {27, "cos(n)/n**3", "1", "absolute", 0.0, solved},
    {28, "n*3**(-n**2)", "1", "absolute", 0.0, solved},
    {29, "1/(2**n+sin(n))", "1", "", 0.0, pending},
    {30, "(n+2)**2/factorial(n+3)", "1", "absolute", 0.0, solved},
    {31, "(-1)**n*n**2/3**n", "0", "absolute", 0.0, solved},
    {32, "(-1)**n*5**(2*n+1)/factorial(2*n+1)", "0", "absolute", 0.0, solved},
    {33, "(-1)**(n-1)/(n+1)**(3/4)", "1", "conditional", 0.0, solved},
    {34, "(-1)**(n-1)*6**n/5**(n+1)", "1", "divergent", 0.0, solved},
    {35, "(-1)**n*factorial(n)/(10*n)", "1", "divergent", 0.0, solved},
    {36, "(-1)**n*sqrt(2*n-1)/n", "1", "conditional", 0.0, solved},
    {37, "(-1)**(n-1)*2**(3*n)/n**n", "1", "absolute", 0.0, solved},
    {38, "(-1)**(n-1)/log(n+2)**n", "1", "absolute", 0.0, solved},
};

int failures = 0;

void check(bool condition, const std::string &message)
{
    if (condition) {
        return;
    }

    std::cerr << "FAIL: " << message << '\n';
    ++failures;
}

struct Answer {
    MathSdkStatus status;
    std::string text;
};

Answer take(MathSdkStatus status, char *result, char *error)
{
    const char *text = result != nullptr ? result : error;
    Answer answer{status, text != nullptr ? text : ""};
    math_sdk_free_string(result);
    math_sdk_free_string(error);
    return answer;
}

template <typename Exercise>
std::string named(const Exercise &exercise)
{
    return "chapter " + std::to_string(exercise.chapter) + ", exercise " + std::to_string(exercise.exercise);
}

Answer integrate(const char *integrand, const char *lower, const char *upper)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_integral(integrand, "x", lower, upper, &result, &error);
    return take(status, result, error);
}

Answer limit_of(const Limit &limit)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_limit(
        limit.expression, "x", limit.target, limit.direction, &result, &error
    );
    return take(status, result, error);
}

std::string replace(const std::string &expression, const char *variable, const std::string &value)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_substitute(
        expression.c_str(), variable, value.c_str(), &result, &error
    );
    const auto answer = take(status, result, error);
    return answer.status == MATHSDK_STATUS_OK ? answer.text : "";
}

std::optional<double> number(const std::string &expression)
{
    if (expression == "oo") {
        return infinity;
    }
    if (expression == "-oo") {
        return -infinity;
    }
    double value = 0.0;
    char *error = nullptr;
    const auto status = math_sdk_evaluate_numeric(expression.c_str(), &value, &error);
    math_sdk_free_string(error);
    return status == MATHSDK_STATUS_OK ? std::optional<double>(value) : std::nullopt;
}

std::string precise(double value)
{
    std::ostringstream out;
    out << std::setprecision(17) << value;
    return out.str();
}

std::optional<double> value_at(const std::string &expression, double x)
{
    return number(replace(expression, "x", precise(x)));
}

bool is_close(double actual, double expected, double tolerance)
{
    return actual == expected
        || std::abs(actual - expected) <= tolerance * (1.0 + std::abs(expected));
}

bool matches(const Answer &answer, double expected)
{
    const auto actual = answer.status == MATHSDK_STATUS_OK ? number(answer.text) : std::nullopt;
    return actual.has_value() && is_close(*actual, expected, 1e-9);
}

void check_pending(const Answer &answer, const std::string &label)
{
    check(
        answer.status == MATHSDK_STATUS_NOT_IMPLEMENTED,
        label + " is no longer pending, mark it as solved: " + answer.text
    );
}

void check_antiderivative(const Antiderivative &exercise)
{
    const auto label = named(exercise) + ", integral of "
        + exercise.integrand;
    const auto answer = integrate(exercise.integrand, nullptr, nullptr);
    if (exercise.coverage == pending) {
        check_pending(answer, label);
        return;
    }

    check(answer.status == MATHSDK_STATUS_OK, label + ": " + answer.text);
    if (answer.status != MATHSDK_STATUS_OK) {
        return;
    }

    const auto integrand = replace(replace(exercise.integrand, "n", "3"), "a", "2");
    const auto antiderivative = replace(replace(replace(answer.text, "n", "3"), "a", "2"), "C", "0");
    const double h = 1e-4;
    int compared = 0;
    for (const double x : {-2.7, -1.3, -0.8, -0.45, 0.07, 0.13, 0.31, 0.37, 0.62, 0.9, 1.4, 2.3, 2.6, 3.3, 4.6}) {
        const auto expected = value_at(integrand, x);
        if (!expected || !value_at(integrand, x - h) || !value_at(integrand, x + h)) {
            continue;
        }
        ++compared;
        const auto before = value_at(antiderivative, x - h);
        const auto after = value_at(antiderivative, x + h);
        check(
            before && after && is_close((*after - *before) / (2 * h), *expected, 1e-4),
            label + " at " + std::to_string(x) + ": got [" + answer.text + "]"
        );
    }
    check(compared >= 2, label + " is compared at two points or more");
}

void check_definite_integral(const DefiniteIntegral &exercise)
{
    const auto label = named(exercise) + ", integral of "
        + exercise.integrand + " from " + exercise.lower + " to " + exercise.upper;
    const auto answer = integrate(exercise.integrand, exercise.lower, exercise.upper);
    if (exercise.coverage == pending) {
        check_pending(answer, label);
    } else if (exercise.coverage == diverges) {
        check(answer.status == MATHSDK_STATUS_DOMAIN_ERROR, label + " diverges: " + answer.text);
    } else {
        check(
            matches(answer, exercise.expected),
            label + ": got [" + answer.text + "] expected " + std::to_string(exercise.expected)
        );
    }
}

void check_limit(const Limit &exercise)
{
    const auto answer = limit_of(exercise);
    check(
        matches(answer, exercise.expected),
        named(exercise) + ", limit of " + exercise.expression
            + " at " + exercise.target + ": got [" + answer.text + "] expected "
            + std::to_string(exercise.expected)
    );
}

void check_derivative(const Derivative &exercise)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_derivative(exercise.expression, "x", exercise.order, &result, &error);
    const auto answer = take(status, result, error);
    const auto value = status == MATHSDK_STATUS_OK ? value_at(answer.text, exercise.x) : std::nullopt;
    check(
        value && is_close(*value, exercise.expected, 1e-9),
        named(exercise) + ", derivative of " + exercise.expression + ": got [" + answer.text + "]"
    );
}

void check_implicit_derivative(const ImplicitDerivative &exercise)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_implicit_derivative(exercise.equation, "x", "y", 1, &result, &error);
    const auto answer = take(status, result, error);
    const auto value = status == MATHSDK_STATUS_OK
        ? value_at(replace(answer.text, "y", precise(exercise.y)), exercise.x)
        : std::nullopt;
    check(
        value && is_close(*value, exercise.expected, 1e-9),
        named(exercise) + ", dy/dx of " + exercise.equation + ": got [" + answer.text + "]"
    );
}

void check_taylor_polynomial(const TaylorPolynomial &exercise)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_series(exercise.expression, "x", exercise.around, exercise.degree + 1, &result, &error);
    const auto answer = take(status, result, error);
    const auto polynomial = answer.text.substr(0, answer.text.find(" + O("));
    const auto value = status == MATHSDK_STATUS_OK ? number(replace(polynomial, "x", precise(exercise.x))) : std::nullopt;
    check(
        value && is_close(*value, exercise.expected, 1e-9),
        named(exercise) + ", polynomial of " + exercise.expression + ": got [" + answer.text + "]"
    );
}

void check_study(const Study &exercise)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_study(exercise.expression, "x", &result, &error);
    const auto answer = take(status, result, error);
    const auto label = named(exercise) + ", study of " + exercise.expression;
    if (exercise.coverage == pending) {
        check_pending(answer, label);
        return;
    }
    check(
        status == MATHSDK_STATUS_OK && answer.text.find(exercise.part) != std::string::npos,
        label + " has no " + exercise.part + ": " + answer.text
    );
}

void check_series(const Series &exercise)
{
    char *result = nullptr;
    char *error = nullptr;
    const auto status = math_sdk_series_convergence(exercise.term, "n", exercise.start, &result, &error);
    const auto answer = take(status, result, error);
    const auto label = "section 8.6, exercise " + std::to_string(exercise.exercise) + ", series of " + exercise.term;
    if (exercise.coverage == pending) {
        check_pending(answer, label);
        return;
    }
    const auto expected = R"({"convergence":")" + std::string(exercise.convergence) + R"(",)";
    check(status == MATHSDK_STATUS_OK && answer.text.rfind(expected, 0) == 0, label + ": " + answer.text);
    if (exercise.sum != 0.0) {
        const std::string key = R"("sum":")";
        const auto at = answer.text.find(key);
        const auto text = at == std::string::npos ? "" : answer.text.substr(at + key.size());
        const auto sum = number(text.substr(0, text.find('"')));
        check(sum && is_close(*sum, exercise.sum, 1e-9), label + " has another sum: " + answer.text);
    }
}

} // namespace

int main()
{
    int total = 0;
    int unsolved = 0;
    for (const auto &exercise : antiderivatives) {
        check_antiderivative(exercise);
        ++total;
        unsolved += exercise.coverage == pending;
    }
    for (const auto &exercise : definite_integrals) {
        check_definite_integral(exercise);
        ++total;
        unsolved += exercise.coverage == pending;
    }
    for (const auto &exercise : limits) {
        check_limit(exercise);
        ++total;
    }
    for (const auto &exercise : derivatives) {
        check_derivative(exercise);
        ++total;
    }
    for (const auto &exercise : implicit_derivatives) {
        check_implicit_derivative(exercise);
        ++total;
    }
    for (const auto &exercise : taylor_polynomials) {
        check_taylor_polynomial(exercise);
        ++total;
    }
    for (const auto &exercise : studies) {
        check_study(exercise);
        ++total;
        unsolved += exercise.coverage == pending;
    }
    for (const auto &exercise : series) {
        check_series(exercise);
        ++total;
        unsolved += exercise.coverage == pending;
    }

    std::cout << "Leithold: " << total - unsolved << " of " << total
              << " exercises covered, " << unsolved << " pending\n";
    return failures == 0 ? 0 : 1;
}
