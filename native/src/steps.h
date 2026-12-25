#ifndef MATHSDK_STEPS_H
#define MATHSDK_STEPS_H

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
    void set_data(std::size_t step, boost::json::object data);
    void set_context(std::size_t step, boost::json::object context);
    void append(const StepTrace &other);
    void truncate(std::size_t size);
    void clear();
    bool empty() const;
    std::size_t size() const;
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

Expr parse(const std::string &text);
Expr substitute_real(const Expr &expr, const SymEngine::map_basic_basic &values);
Expr in_school_form(const Expr &expr);
Expr with_expanded_arguments(const Expr &expr);
std::string str(const Expr &expr);
std::vector<Expr> printed_terms(const Expr &sum);
// 2*(a + b) as 2*a + 2*b, which SymEngine leaves as a product.
Expr distributed(const Expr &number, const Expr &sum);
std::string digits_of(const Expr &expr, unsigned digits);
std::optional<std::string> polished_root(const Expr &f, const Var &x, double lo, double hi);
std::vector<std::string> roots_in_dip(const Expr &f, const Var &x, double lo, double hi);
bool split_square(const Expr &radicand, long long &outside, long long &inside);
bool perfect_power(const Expr &value, long long &base, int &exponent);
std::string canonical(const std::string &expression);
bool same_text(const std::string &a, const std::string &b);
bool equivalent(const Expr &a, const Expr &b);
bool is_finite_value(const Expr &value);
// The expansion of f around x = 0, without the stack overflow of SymEngine for
// abs(x + sqrt(2)).
SymEngine::RCP<const SymEngine::UnivariateSeries> series_at_zero(const Expr &f, const Var &x, unsigned precision);
bool is_atom(const std::string &text);
std::string wrap(const std::string &text);
std::string replace_symbol(
    const std::string &text,
    const std::string &name,
    const std::string &value
);
std::string matrix_str(const SymEngine::DenseMatrix &matrix);
std::string derivative_str(const Expr &f, const Var &x);
std::string integral_str(const Expr &f, const Var &x);
std::string roots_str(const Var &x, const std::vector<Expr> &roots);

void trace_evaluation(
    const std::string &expression,
    const std::string &result,
    StepTrace &trace
);

void trace_derivative(const Expr &f, const Var &x, int order, StepTrace &trace);

void trace_limit(
    const Expr &f,
    const Var &x,
    const Expr &target,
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
std::vector<Expr> polynomial_roots(const Expr &poly, const Var &x);
bool real_root(const Expr &root, double &value);
std::vector<Expr> real_roots(const Expr &poly, const Var &x);

Expr exponential_of(const Expr &exponent);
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
    const std::vector<Expr> &denominators,
    const Var &x,
    StepTrace *trace
);
std::string families_str(const std::vector<RootFamily> &families, const Var &x);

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
    std::vector<Expr> denominators;
};

struct CurvePoint
{
    double x;
    double y;
};

std::vector<std::vector<CurvePoint>> sample_curve(
    const std::function<double(double)> &f,
    double lower,
    double upper,
    int count
);

std::vector<RealInterval> inequality_solution(const Inequality &inequality, const Var &x, StepTrace *trace);
std::string intervals_str(const std::vector<RealInterval> &intervals);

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
// a factor has no rational root.
bool factor_polynomial_roots(
    const Expr &poly,
    const Var &x,
    std::vector<Expr> &roots,
    StepTrace *trace
);

void trace_solve(
    const std::string &equation,
    const Var &x,
    const Expr &zero_form,
    const std::vector<Expr> &roots,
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

void trace_matrix_op(
    const std::string &operation,
    const SymEngine::DenseMatrix &a,
    const SymEngine::DenseMatrix *b,
    const std::string &result,
    StepTrace &trace
);

} // namespace mathsdk

#endif
