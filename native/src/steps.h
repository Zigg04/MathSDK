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
std::string str(const Expr &expr);
std::vector<Expr> printed_terms(const Expr &sum);
std::string digits_of(const Expr &expr, unsigned digits);
std::optional<std::string> polished_root(const Expr &f, const Var &x, double lo, double hi);
std::vector<std::string> roots_in_dip(const Expr &f, const Var &x, double lo, double hi);
bool split_square(const Expr &radicand, long long &outside, long long &inside);
bool perfect_power(const Expr &value, long long &base, int &exponent);
std::string canonical(const std::string &expression);
bool same_text(const std::string &a, const std::string &b);
bool equivalent(const Expr &a, const Expr &b);
bool is_finite_value(const Expr &value);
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

std::vector<Expr> typed_denominators(const std::string &text);
void sort_values(std::vector<Expr> &values);
bool excluded_values(const Expr &expr, const std::string &typed, const Var &x, std::vector<Expr> &values);
bool binomial_roots(const Expr &poly, const Var &x, std::vector<Expr> &roots);
std::vector<Expr> polynomial_roots(const Expr &poly, const Var &x);
bool real_root(const Expr &root, double &value);
std::vector<Expr> real_roots(const Expr &poly, const Var &x);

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
