#ifndef MATHSDK_STEPS_H
#define MATHSDK_STEPS_H

#include <complex>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#ifndef BOOST_ALL_NO_LIB
#define BOOST_ALL_NO_LIB
#endif
#include <boost/json.hpp>

#include <symengine/basic.h>
#include <symengine/matrix.h>
#include <symengine/series_generic.h>
#include <symengine/sets.h>
#include <symengine/symbol.h>

namespace mathsdk
{

using Expr = SymEngine::RCP<const SymEngine::Basic>;
using Var = SymEngine::RCP<const SymEngine::Symbol>;

// Ordered `{rule, before, after}` record of how a result was reached.
// `before` and `after` use MathSDK's expression syntax, extended with
// `lhs = rhs`, comma-separated lists, `Derivative(f, x)`,
// `Integral(f, x)`, `Limit(f, x, a)`, `Matrix([[...]])`, `det(M)`,
// `EmptySet`, inequalities, interval unions such as `(-oo, -1] U {3}` and
// periodic families `x = a + k*p`, so a client can typeset every step.
class StepTrace
{
public:
    // Steps whose sides only differ in whitespace are dropped unless forced.
    void add(
        const std::string &rule,
        const std::string &before,
        const std::string &after,
        bool force = false
    );
    // A step that applies an operation with [operand] to both sides, such as
    // dividing by `9`; the operand is reported so clients can name it.
    void operation(
        const std::string &rule,
        const std::string &before,
        const std::string &after,
        const std::string &operand
    );
    void set_parts(std::size_t step, std::vector<std::size_t> parts);
    void set_after(std::size_t step, std::string after);
    void set_data(std::size_t step, boost::json::object data);
    const boost::json::object &data(std::size_t step) const;
    void set_context(std::size_t step, boost::json::object context);
    void replace_text(const std::string &from, const std::string &to);
    void append(const StepTrace &other);
    void truncate(std::size_t size);
    void drop_repeated(std::size_t from);
    void clear();
    bool empty() const;
    std::size_t size() const;
    bool has(const std::string &rule, std::size_t from = 0) const;
    std::string to_json() const;

private:
    struct Step {
        std::string rule;
        std::string before;
        std::string after;
        std::string operand;
        std::vector<std::size_t> parts;
        boost::json::object data;
        boost::json::object context;
    };
    std::vector<Step> steps_;
};

void check_power(const Expr &base, const Expr &exponent);
// 1, -1, I or -I to a whole power, which SymEngine does not compute past the size
// of a `long`. Null for the rest.
Expr power_of_unit(const Expr &base, const Expr &exponent);
Expr parse(const std::string &text);
// Throws NotImplementedError for a text that would end the stack.
void check_nesting(const std::string &text);
Expr substitute_real(const Expr &expr, const SymEngine::map_basic_basic &values);
Expr in_school_form(const Expr &expr);
Expr with_expanded_arguments(const Expr &expr);
std::string str(const Expr &expr);
std::vector<Expr> printed_terms(const Expr &sum);
bool starts_negative(const Expr &expr);
// 2*(a + b) as 2*a + 2*b, which SymEngine leaves as a product.
Expr distributed(const Expr &number, const Expr &sum);
std::string digits_of(const Expr &expr, unsigned digits);
// To 30 digits, or nothing when it is not a real number.
std::optional<double> rough_value(const Expr &expr);
// With the real cube root of -8 where eval_complex_double takes a complex one.
std::complex<double> complex_value(const Expr &expr);
// `long` has 32 bits in Windows and in some phones, too few for 10**12.
inline Expr whole_number(double value)
{
    return SymEngine::integer(SymEngine::integer_class(value));
}
// 2.5 for 5/2, with all its digits right even where doubles lose them, as in
// 10**6 - sqrt(10**12 - 1).
Expr decimal_of(const Expr &value);
inline constexpr char out_of_range[] = "a decimal is too large or too small for a double";
// The same for a root of a polynomial, which may be complex.
Expr decimal_root(const Expr &poly, const Var &x, const Expr &root);
inline constexpr char fills_an_interval[] = "the solutions fill an interval; only isolated roots are listed";
// The real roots of a polynomial in x, rounded to decimals.
std::vector<Expr> decimal_roots(const Expr &poly, const Var &x);
// The same ones as fractions with 145 digits, to check them.
std::vector<Expr> precise_roots(const Expr &poly, const Var &x);
// 2.25 as 9/4, the number that was typed.
Expr typed_fraction(double value);
// The same in the text, before log(0.2) is read as a decimal.
std::string decimals_as_fractions(const std::string &text);
// 1/5 for 0.2, and the rest as they are.
Expr typed_exponent(const Expr &exponent);
// "-2.25e+01" as -45/2.
Expr fraction_from(const std::string &decimal);
Expr without_decimals(const Expr &expr);
bool is_zero_to_100_digits(const Expr &value);
enum class ZeroInLetters { never, sometimes, always };
// sqrt(a**2) - a is 0 for some values of a. It tries values, so it is never proof.
ZeroInLetters zero_in_letters(const Expr &expr);
// Whether f is real and 0 at a point, which is `rounded` when it comes from
// `precise_roots`.
bool is_zero_at(const Expr &f, const Var &x, const Expr &point, bool rounded = false);
// What the text needs to be real: denominators that are not 0, radicands of
// even roots that are not negative and positive arguments of logarithms.
// `real` is what any root or logarithm is taken of. `poles` are not 0 either, as
// cos(x) for tan(x), nor are `others`, which say nothing to a reader, as 1/x**x.
struct TypedDomain
{
    std::vector<Expr> denominators;
    std::vector<Expr> radicands;
    std::vector<Expr> logarithms;
    std::vector<Expr> real;
    std::vector<Expr> poles;
    std::vector<Expr> others;
    // Calls to functions that it is not known where they have a value.
    std::vector<Expr> unknown;
};
// Throws NotImplementedError when one of the unknowns is inside such a function.
TypedDomain typed_domain(const std::string &text, const std::vector<Var> &unknowns);
// For the functions that take no letters. It throws too when one was cancelled next
// to an unknown, as `a` in x + sqrt(a*x) - sqrt(a*x) = 3.
TypedDomain typed_domain_without_letters(const std::string &text, const std::vector<Var> &unknowns);
// Each root found in doubles, next to `root` or in a step where f does not change
// sign, with 15 digits and only where the domain has it.
std::optional<std::string> polished_root(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double root,
    double lo,
    double hi
);
// The end of the points where f is real, `reach` or less from `edge`, when f is 0
// there, as 1/3 in sqrt(3*x - 1) = 0. The other side is towards `outside`.
std::optional<std::string> root_at_edge(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double edge,
    double outside,
    double reach
);
// f at a point where doubles may be only rounding noise. Nothing when it is a
// function known only in doubles.
std::optional<double> precise_value_at(const Expr &f, const Var &x, double point);
bool is_lower_lambert(const SymEngine::Basic &node);
double lambert_value(double z, bool is_lower);
std::vector<std::string> roots_in_dip(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double lo,
    double middle,
    double hi
);
// A step with the conditions of `typed_domain`, as x >= 0 for sqrt(x)**2 = -4,
// where the root was cancelled while parsing.
void trace_cancelled_domain(const std::string &equation, const Var &x, StepTrace &steps);
// The same for an expression, whatever its letters.
TypedDomain domain_of(const Expr &expr);
bool is_defined_at(const TypedDomain &domain, const Var &x, const Expr &point, bool rounded = false);
// A number: `rounded` when only 145 of its digits are known.
struct RealPoint
{
    Expr value;
    bool rounded = false;
};
// As it is written in a result: a decimal when it is `rounded`.
Expr printed_value(const RealPoint &point);
// The sign of f next to a point, or nothing when it is not real there. Close to
// a `singular` one, where a root is 0, the digits left are fewer.
std::optional<int> sign_near(const Expr &f, const Var &x, const RealPoint &point, bool singular = false);
// The one zero of f between two numbers, from a negative value to a positive one
// when it `rises`.
Expr precise_zero(const Expr &f, const Expr &slope, const Var &x, const Expr &from, const Expr &to, bool rises);
// 1/3, sqrt(2), pi/4, log(2) or exp(2) for a number with the same digits, or
// null.
Expr exact_form(const Expr &precise);
// What the integral of |f| from `from` on is at most, for one that decreases as
// fast as exp(-y); `from` is at least 3.
std::optional<double> tail_bound(const Expr &f, const Var &y, double from);
// x*(x - 1) for x!/(x - 2)!, with factorials or as gamma(x + 1)/gamma(x - 1).
Expr without_factorial_quotients(const Expr &expr);
// The same with its steps, up to `result`. False when there is none.
bool trace_factorial_quotients(const Expr &expr, const std::string &result, StepTrace &trace);
// Throws NotImplementedError for a number of more than 100 digits, where adding 1
// is lost in 150 of them.
void check_digits(const Expr &f);
// Whether f(point) has a term so small next to the others that a 0 to 145 digits
// says nothing, as 2**x in 2**x + abs(x) = 1545 at -1545.
bool hides_small_term(const Expr &f, const Var &x, const Expr &point);
// Whether f is not 0, or not real, at any y >= from; `from` is at least 3.
bool has_no_zero_beyond(const Expr &f, const Var &y, double from);
// Every real zero of f, in increasing order. Throws NotImplementedError when
// they cannot be proven to be all within the budget, as when there are
// infinitely many.
struct RealZeros
{
    std::vector<RealPoint> zeros;
    // Where a root, an absolute value, a logarithm or a denominator is 0.
    std::vector<RealPoint> breakpoints;
    // Two numbers that every zero is between, or null when f is never real.
    Expr lower;
    Expr upper;
};
RealZeros real_zeros(const Expr &f, const Var &x, int budget = 2500);
// Whether f is made only of what real_zeros knows. It may still not find them.
bool is_known_to_real_zeros(const Expr &f, const Var &x);
// The same without its interval, faster for p + q*sqrt(r) and with less budget
// for the rest. A zero may come more than once.
RealZeros zeros_and_breakpoints(const Expr &f, const Var &x);
// f without absolute values or odd roots of negative numbers, as it is between
// two breakpoints: abs(x) is -x on the left of 0.
Expr without_signs(Expr f, const Var &x, const Expr &middle);
// The roots of f from `lower` to `upper`, as math_sdk_solve_numeric.
std::vector<std::string> numeric_roots(
    const Expr &f,
    const TypedDomain &domain,
    const Var &x,
    double lower,
    double upper
);
bool split_square(const Expr &radicand, long long &outside, long long &inside);
bool perfect_power(const Expr &value, long long &base, int &exponent);
std::string canonical(const std::string &expression);
bool same_text(const std::string &a, const std::string &b);
bool equivalent(const Expr &a, const Expr &b);
bool is_finite_value(const Expr &value);
// The expansion of f around x = 0, without the stack overflow of SymEngine for
// abs(x + sqrt(2)) or factorial(x).
SymEngine::RCP<const SymEngine::UnivariateSeries> series_at_zero(const Expr &f, const Var &x, unsigned precision);
// The same with every term below x**order, compared with f next to 0. Throws
// NotImplementedError when they do not agree.
SymEngine::RCP<const SymEngine::UnivariateSeries> checked_series(const Expr &f, const Var &x, int order);
// Whether f - sum is a multiple of x**order on both sides of 0, or nothing when f
// is not real there. `lost` is how many powers of x cancel inside f.
std::optional<bool> is_expansion(const Expr &f, const Expr &sum, const Var &x, int order, int lost);
void check_coefficient(const Expr &coefficient);
bool is_atom(const std::string &text);
std::string wrap(const std::string &text);
std::string replace_symbol(
    const std::string &text,
    const std::string &name,
    const std::string &value
);
std::string matrix_str(const SymEngine::DenseMatrix &matrix);
std::string derivative_str(const Expr &f, const Var &x);
Expr derivative_of(const Expr &f, const Var &x);
std::string integral_str(const Expr &f, const Var &x);
std::string roots_str(const Var &x, const std::vector<Expr> &roots);

void trace_evaluation(
    const std::string &expression,
    const std::string &result,
    StepTrace &trace
);

void trace_derivative(const Expr &f, const Var &x, int order, StepTrace &trace);

// dy/dx, or its derivative for order 2, from an equation of x and y. Throws when
// no point of its curve is found where y has a derivative.
std::string implicit_derivative(const std::string &equation, const Var &x, const Var &y, int order, StepTrace *trace);

// Whether a series converges, as math_sdk_series_convergence writes it.
std::string series_convergence(const Expr &term, const TypedDomain &domain, const Var &n, long start, StepTrace *trace);

// The solutions of a separable equation as math_sdk_ode_solve writes them, through
// x0 and y0 when they are not null.
std::string differential_equation_solution(
    const std::string &equation,
    const Var &x,
    const Var &y,
    const Expr &x0,
    const Expr &y0,
    StepTrace *trace
);

// `side` is only written when it is not the one that was asked for.
std::string limit_str(const std::string &f, const Var &x, const Expr &target, int side = 0);

void trace_limit(
    const Expr &f,
    const Var &x,
    const Expr &target,
    int side,
    int told_side,
    const std::string &result,
    StepTrace &trace
);

// The limit of f as `math_sdk_limit` gives it, or nothing when there is none.
std::optional<Expr> limit_value(const Expr &f, const Var &x, const Expr &target, int side);
// Made of functions that are continuous where they have a value, and with one
// at the target in every part.
bool is_continuous_at(const Expr &f, const Var &x, const Expr &target);
enum class LimitMethod { any, factoring, conjugate, highest_power, notable_limit, lhopital };
// With the steps of class: parts, squeeze, conjugate and L'Hopital's rule. False,
// and no steps, when they do not lead to `value`. `told_side` is the one written.
bool trace_limit_by_rules(
    const Expr &f,
    const Var &x,
    const Expr &target,
    int side,
    int told_side,
    const Expr &value,
    StepTrace &trace,
    LimitMethod method = LimitMethod::any
);
bool notable_limit(
    const Expr &f,
    const Var &x,
    const Expr &target,
    const std::string &limit,
    const std::string &result,
    StepTrace &trace
);
bool cancel_common_root(
    Expr numerator,
    Expr denominator,
    const Var &x,
    const Expr &target,
    int side,
    const std::string &result,
    StepTrace &trace
);

void trace_series(
    const Expr &f,
    const Var &x,
    const Expr &point,
    int order,
    const Expr &expansion,
    const std::string &result,
    StepTrace &trace
);

// Where `f` goes as `x` approaches `target`, a number from the side of
// `direction` or an infinity. `value` is only set for `limit`, and may be oo.
struct EndBehavior
{
    enum Kind { limit, oscillates, unknown } kind;
    Expr value;
};

EndBehavior behavior_toward(const Expr &f, const Var &x, const Expr &target, int direction);

std::vector<Expr> typed_denominators(const std::string &text);
void sort_values(std::vector<Expr> &values);
bool excluded_values(const Expr &expr, const std::string &typed, const Var &x, std::vector<Expr> &values);
bool binomial_roots(const Expr &poly, const Var &x, std::vector<Expr> &roots);
// Without the general formulas of a cubic and a quartic. False when they are needed.
bool simple_roots(const Expr &poly, const Var &x, std::vector<Expr> &roots);
std::vector<Expr> polynomial_roots(const Expr &poly, const Var &x);
bool real_root(const Expr &root, double &value);
std::vector<Expr> real_roots(const Expr &poly, const Var &x);

Expr exponential_of(const Expr &exponent);
Expr logarithm(const Expr &value, const Expr &base);
struct Substitution
{
    Expr defined_as;
    Expr base;
    Expr exponent;
    SymEngine::map_basic_basic replacements;
};
bool find_substitution(const Expr &f, const Var &x, const Var &t, Substitution &out);
bool is_hyperbolic(const SymEngine::Basic &function);
// (exp(x) + exp(-x))/2 for cosh(x), and so on.
Expr in_exponentials(const SymEngine::OneArgFunction &function);
bool exponential_roots(
    const std::string &equation,
    const Expr &zero_form,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
);
bool logarithmic_roots(
    const std::string &equation,
    const Expr &zero_form,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
);

// The real solutions of an equation with roots, absolute values, logarithms
// and exponentials of x. False when it has anything else.
bool radical_roots(
    const std::string &equation,
    const Expr &zero_form,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
);

// The same for two sides that have no decimals, where `domain` is real. Throws
// when they cannot be found, as when they fill an interval.
std::vector<RealPoint> radical_zeros(
    const Expr &lhs,
    const Expr &rhs,
    const TypedDomain &domain,
    const Var &x,
    StepTrace *trace,
    bool verify = true
);

// The real solutions of any other equation of x, as decimals when they are not
// recognized. Throws when they cannot be proven to be all.
bool mixed_roots(
    const std::string &equation,
    const Expr &zero_form,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
);

// log(a) - log(b) = 1 as a = exp(1)*b, for the terms of zero_form that have x.
struct WithoutLogarithms
{
    std::vector<Expr> arguments;
    Expr left;
    Expr right;
};

std::optional<WithoutLogarithms> without_logarithms(const Expr &zero_form, const Var &x);

// `wrappers` are the outermost expressions, such as sqrt(x), abs(x) and 2**x,
// that keep lhs = rhs from being solved as a polynomial. The solutions of the
// equations returned include every one of lhs = rhs, and others that have to be
// discarded by checking them in it. Nothing when there is no way.
using Equations = std::vector<std::pair<Expr, Expr>>;
std::optional<Equations> equal_powers(
    const Expr &lhs,
    const Expr &rhs,
    const SymEngine::set_basic &wrappers,
    const Var &x,
    bool prefers_kernel,
    StepTrace *trace
);
std::optional<Equations> simpler_equations(
    const Expr &lhs,
    const Expr &rhs,
    const SymEngine::set_basic &wrappers,
    std::vector<Expr> &denominators,
    const Var &x,
    bool exact_only,
    StepTrace *trace
);
std::vector<Expr> zero_factors(const Expr &lhs, const Expr &rhs, const Var &x, StepTrace *trace);
// sin, cos and tan of x.
void collect_trigonometric(const Expr &expr, const Var &x, SymEngine::set_basic &atoms);
void collect_even_powers(const Expr &expr, const Expr &atom, SymEngine::map_basic_basic &powers, const Expr &square);
void trace_real_domain(
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace &trace
);
bool is_root_of(const Expr &expr, const Var &x);
std::vector<Expr> readable_roots(const Expr &poly, const Var &u);
Expr without_hidden_zeros(const Expr &sum, const Var &x);
Expr without_hidden_zeros(const Expr &sum);
std::string equation_str(const Expr &lhs, const Expr &rhs);

std::pair<Expr, Expr> sides(const std::string &equation);
bool solved_for(const Expr &lhs, const Expr &rhs, const Var &x);
bool linear_in(const Expr &expr, const Var &x, Expr &slope, Expr &offset);

struct RootFamily
{
    Expr value;
    Expr period;
};

std::vector<RootFamily> trigonometric_families(
    const std::string &equation,
    TypedDomain domain,
    const Var &x,
    StepTrace *trace
);
// Null when they do not repeat: x is also outside sin, cos and tan, or the turns are
// not a multiple of one another, as in sin(x) + sin(pi*x).
Expr common_period(const std::vector<Expr> &exprs, const Var &x);
Var integer_symbol(const Var &x, const SymEngine::set_basic &letters = {});
// The `letters` of the equation are not used for the whole number k.
std::string families_str(const std::vector<RootFamily> &families, const Var &x, const SymEngine::set_basic &letters = {});
// The part from 0 to the period, as one number once there is a decimal in it.
Expr reduced(const Expr &value, const Expr &period);
// sec(x), csc(x) and cot(x) by the sine and the cosine, and what they divide by.
void replace_reciprocals(Expr &lhs, Expr &rhs, std::vector<Expr> &denominators, const Var &x, StepTrace *trace);
// An equation written with one function of one angle, such as sin(x), or tan(x)
// for a*sin(x) = b*cos(x), or with u for sin(x) + cos(x). Where the tangent has
// no value the equation is `leading` = 0: when it is, the ones of `undefined` =
// `at` are solutions too. A null kernel is an equation in one angle that may
// have a common factor.
struct SingleFunction
{
    Expr kernel;
    Expr lhs;
    Expr rhs;
    Expr undefined;
    Expr at;
    Expr leading;
};
// Nothing when there is no way, as with x outside sin, cos and tan. `others`
// are written with the same angle, and sin(x) + cos(x) as u.
std::optional<SingleFunction> in_single_function(
    Expr lhs,
    Expr rhs,
    std::vector<Expr> &others,
    const Var &x,
    const Var &u,
    StepTrace *trace
);
// x*exp(x) - exp(x) as the pair exp(x) and x - 1; null for no common factor.
std::pair<Expr, Expr> without_common_factor(const Expr &sum, const Var &x);

// A null bound is -oo or oo.
struct RealInterval
{
    Expr lower;
    Expr upper;
    bool lower_closed;
    bool upper_closed;
};

struct Inequality
{
    Expr lhs;
    Expr rhs;
    std::string relation;
    TypedDomain domain;
    std::string text;
};

struct CurvePoint
{
    double x;
    double y;
};

std::function<double(double)> compiled_function(
    const Expr &f,
    const Var &x,
    const std::function<double(double)> &exact
);

std::vector<std::vector<CurvePoint>> sample_curve(
    const std::function<double(double)> &f,
    double lower,
    double upper,
    int count
);

std::vector<RealInterval> inequality_solution(const Inequality &inequality, const Var &x, StepTrace *trace);
std::string intervals_str(const std::vector<RealInterval> &intervals);

// What each interval adds to itself to give the next ones.
struct PeriodicIntervals
{
    Expr period;
    std::vector<RealInterval> intervals;
};

PeriodicIntervals trigonometric_inequality_solution(const Inequality &inequality, const Var &x, StepTrace *trace);
// Where f changes its sign, 0 or has no value. Without a period, gap i is the one
// before point i; with it, the one after, and the points are the ones of a turn.
struct SignChart
{
    struct Point
    {
        RealPoint place;
        Expr value;
        std::optional<int> sign;
    };
    Expr period;
    std::vector<Point> points;
    std::vector<std::optional<int>> gaps;
    std::vector<Expr> tests;
};

// `turn` is a period of f, or null for one that has none.
SignChart sign_chart(const Expr &f, const TypedDomain &domain, const Var &x, const Expr &turn);
std::vector<RealInterval> intervals_where(
    const SignChart &chart,
    const std::vector<bool> &gap_is_in,
    const std::vector<bool> &point_is_in
);
// What the domain needs, as "x - 1 != 0", each with the rule that says it.
std::vector<std::pair<const char *, std::string>> domain_conditions(const TypedDomain &domain, const Var &x);
// The study of a function as math_sdk_study writes it.
std::string function_study(const Expr &f, const TypedDomain &domain, const Var &x, bool in_decimals, StepTrace *trace);
// "((1/6)*pi + 2*k*pi, (5/6)*pi + 2*k*pi)".
std::string intervals_str(const PeriodicIntervals &solution, const Var &x);

int polynomial_degree(const Expr &poly, const Var &x);
std::vector<Expr> distinct_roots(const std::vector<Expr> &roots);
std::string ordered(const Expr &expr, const Var &x);
Expr divide_by_root(const Expr &poly, const Var &x, const Expr &root);

// `data` lays the long division out in columns; see math_sdk_divide_polynomials.
struct PolynomialDivision
{
    Expr quotient;
    Expr remainder;
    boost::json::object data;
};

// Throws NotImplementedError outside exact polynomials in `x` of degree 64 or
// less, and DivisionByZeroError for a zero divisor.
PolynomialDivision divide_polynomials(const Expr &dividend, const Expr &divisor, const Var &x, StepTrace *trace);
Expr expand_polynomial(const Expr &poly, const Var &x);

// Indexed by power, with a nonzero last entry; empty for 0.
std::vector<Expr> coefficients_of(const Expr &poly, const Var &x);
Expr polynomial_from(const std::vector<Expr> &coefficients, const Var &x);
bool small_integer(const Expr &value, long long &out);
std::vector<long long> divisors(long long n);
// Null when no rational root is found.
Expr rational_root(const Expr &poly, const Var &x, const std::vector<Expr> &coefficients);

// x**3 - 2 for x**6 - 5*x**3 + 6. Null when there is none.
Expr binomial_factor(const Expr &poly, const Var &x);
// Of a polynomial without rational roots. Null when none is found.
Expr quadratic_factor(const Expr &poly, const Var &x);

// constant * base**exponent * ..., where every base is linear, or a quadratic
// without rational roots. One with parameters has to be linear as typed.
struct Factorization
{
    struct Factor {
        Expr base;
        int exponent;
    };
    Expr constant;
    std::vector<Factor> factors;

    Expr product() const;
    std::string str(const Var &x) const;
};

// Empty when a factor of degree 3 or more has no rational root and no
// quadratic factor, such as x**4 + 1.
std::optional<Factorization> factorization(const Expr &poly, const Var &x);

// numerator/denominator as a sum with one base in each denominator, for two or
// more factors and a numerator of lower degree. Throws NotImplementedError.
Expr partial_fractions(const Expr &numerator, const Factorization &denominator, const Var &x, StepTrace *trace);

// Finds every root of a polynomial with rational coefficients by testing
// rational candidates and dividing them out down to a quadratic. False when
// a factor has no rational root. Above degree 4 it also tries other factors, and
// it is false when one of degree 5 or more cannot be split.
bool factor_polynomial_roots(
    const Expr &poly,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
);

enum class QuadraticMethod { any, factoring, completing_square, formula };

// Throws NotImplementedError when the quadratic does not have the chosen method.
void trace_solve(
    const std::string &equation,
    const Var &x,
    const Expr &zero_form,
    const std::vector<Expr> &roots,
    StepTrace &trace,
    bool verify = true,
    QuadraticMethod method = QuadraticMethod::any
);

void verify_roots(
    const Expr &lhs,
    const Expr &rhs,
    const std::vector<Expr> &roots,
    const Var &x,
    StepTrace &trace
);

void trace_linear_system(
    const std::vector<std::string> &equations,
    const SymEngine::vec_basic &system,
    const SymEngine::vec_sym &symbols,
    const SymEngine::vec_basic &solution,
    StepTrace &trace
);

void trace_system_method(
    const std::vector<std::string> &equations,
    const SymEngine::vec_sym &symbols,
    const SymEngine::vec_basic &solution,
    bool substitution,
    StepTrace &trace
);

void trace_row_reduction(
    const std::vector<std::string> &equations,
    const SymEngine::DenseMatrix &augmented,
    const SymEngine::DenseMatrix &reduced,
    const SymEngine::vec_sym &free_variables,
    const std::string &solution,
    StepTrace &trace
);

Expr trace_determinant(const SymEngine::DenseMatrix &matrix, StepTrace &trace);
enum class DeterminantMethod { sarrus, cofactors, row_reduction };
// Throws NotImplementedError when the matrix does not have the chosen method.
Expr trace_determinant_by(DeterminantMethod method, const SymEngine::DenseMatrix &matrix, StepTrace &trace);
bool rational_entries(const SymEngine::DenseMatrix &matrix);
std::string typed_equations(const std::vector<std::string> &equations);
// The three below write a step for each row operation, and need rational entries.
Expr trace_determinant_by_rows(const SymEngine::DenseMatrix &a, StepTrace &trace);
void trace_inverse_by_rows(const SymEngine::DenseMatrix &a, const SymEngine::DenseMatrix *inverse, StepTrace &trace);

void trace_matrix_op(
    const std::string &operation,
    const SymEngine::DenseMatrix &a,
    const SymEngine::DenseMatrix *b,
    const SymEngine::DenseMatrix *inverse,
    const std::string &result,
    StepTrace &trace
);

// As math_sdk_eigen writes them. Throws NotImplementedError.
std::string eigenvalues(const SymEngine::DenseMatrix &a, StepTrace *trace);

} // namespace mathsdk

#endif
