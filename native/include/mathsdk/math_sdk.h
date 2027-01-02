#ifndef MATHSDK_MATH_SDK_H
#define MATHSDK_MATH_SDK_H

#if defined(_WIN32)
#if defined(MATHSDK_BUILD)
#define MATHSDK_API __declspec(dllexport)
#else
#define MATHSDK_API __declspec(dllimport)
#endif
#elif defined(__GNUC__)
#define MATHSDK_API __attribute__((visibility("default")))
#else
#define MATHSDK_API
#endif

#ifdef __cplusplus
#define MATHSDK_NOEXCEPT noexcept
extern "C" {
#else
#define MATHSDK_NOEXCEPT
#endif

/**
 * Result code returned by every MathSDK entry point.
 *
 * `MATHSDK_STATUS_OK` means the call wrote `out_result`. Every other value
 * means it wrote `out_error` instead and left `out_result` untouched.
 * `MATHSDK_STATUS_NOT_IMPLEMENTED` means the input is outside this version's
 * supported rule set, not that the call failed.
 */
typedef enum MathSdkStatus {
    /** The call succeeded and wrote `out_result`. */
    MATHSDK_STATUS_OK = 0,
    /** A required argument was null, empty, or malformed. */
    MATHSDK_STATUS_INVALID_ARGUMENT = 1,
    /** The expression could not be parsed. */
    MATHSDK_STATUS_PARSE_ERROR = 2,
    /** The computation required a division by zero. */
    MATHSDK_STATUS_DIVISION_BY_ZERO = 3,
    /** The input is outside the mathematical domain of the operation. */
    MATHSDK_STATUS_DOMAIN_ERROR = 4,
    /** The input is outside this version's supported rule set. */
    MATHSDK_STATUS_NOT_IMPLEMENTED = 5,
    /** An unexpected internal failure. Report this as a bug. */
    MATHSDK_STATUS_INTERNAL_ERROR = 100
} MathSdkStatus;

MATHSDK_API const char *math_sdk_version(void) MATHSDK_NOEXCEPT;

/*
 * Computes or simplifies `expression`. A power of numbers of more than 100000
 * digits, such as `9**(9**9)`, is MATHSDK_STATUS_NOT_IMPLEMENTED, here and in
 * every function that reads an expression. `x**(9**9)` is not computed, and
 * `1**(9**9)` is 1. So are an expression nested more than 100 levels deep, one
 * with more than 1000 operations in a row, and one with too many terms once it is
 * multiplied out, such as `(x + 1)**100000 = 1`.
 *
 * Decimals are added, multiplied and divided as the fractions they stand for:
 * `0.1 + 0.2 - 0.3` is `0` and `1/(0.1 + 0.2 - 0.3)` is
 * MATHSDK_STATUS_DIVISION_BY_ZERO.
 */
MATHSDK_API MathSdkStatus math_sdk_evaluate(
    const char *expression,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Step-by-step variants.
 *
 * Every `math_sdk_<operation>_steps` function takes the same inputs as
 * `math_sdk_<operation>`, writes the exact same `out_result` and returns the
 * same status, and on success also writes `out_steps`: a JSON array of
 * `{"rule", "before", "after"}` objects describing how the result was
 * reached, in order. Free it with `math_sdk_free_string`. On an error
 * `out_steps` is null, except for an integral that diverges, a linear system
 * without a solution and a matrix without an inverse. A step that applies
 * an operation to both sides of an equation (`subtract_both_sides`,
 * `add_both_sides`, `multiply_both_sides`, `divide_both_sides`) also carries
 * an `operand` naming what was applied, such as `"9"`, and the substitutions
 * in a system the equality used, such as `"x = 2"`. Some steps also carry
 * `data`, an object with values a client may lay out itself, such as the
 * coefficients of `identify_coefficients` or the sign table of `sign_table`.
 *
 * An `add` or `subtract` step between two non-negative numbers, whole or
 * decimal, carries `data.columns`, one object per column starting at the
 * last place: `top` and `bottom` are the digits of each number, `null` where
 * it has none, `write` is the digit written below, and `carry` in a sum or
 * `borrow` in a difference is 1 when the column passes one to the next or
 * takes one from it. A carry out of the last column is written in front.
 * `data.decimals` is how many of the columns are right of the decimal point,
 * and is absent when none is. `data.swapped` is `true` when the difference
 * is negative, and absent otherwise: the columns then subtract the first
 * number from the second, with the second on top, and the result takes a
 * minus sign, so `12 - 30` carries the columns of `30 - 12`.
 *
 * A rule that combines earlier steps, such as `sum_rule` in a derivative,
 * carries `parts`, their zero-based indexes in the array.
 *
 * The arithmetic steps of `math_sdk_evaluate_steps` and
 * `math_sdk_substitute_steps` work on one part of the expression, which is
 * all their `before` and `after` show. They also carry `context`: the whole
 * expression `before` and `after` the step, and in `before_range` and
 * `after_range` the `[start, end)` byte offsets of the part that changed,
 * with its parentheses. The text outside the two ranges is the same, and
 * each context starts with the text the previous one ended with, so the part
 * can be written differently there than in the step: `(-3)*4` for `-3*4`.
 *
 * `rule` is a stable snake_case identifier such as `power_rule`,
 * `quotient_rule`, `discriminant` or `cofactor_expansion`. `before` and
 * `after` use MathSDK's expression syntax, extended with `lhs = rhs`,
 * `lhs != rhs` (a value the variable cannot take),
 * comma-separated lists, `Derivative(f, x)`, `Integral(f, x)`,
 * `Integral(f, x, a, b)`, `Limit(f, x, a)`, `Matrix([[a, b], [c, d]])`,
 * `det(M)`, `adj(M)`, `transpose(M)`, `EmptySet`, inequalities such as
 * `x**2 - 4 > 0`, unions of intervals such as `(-oo, -1] U [3, oo)` and
 * `{0}`, and periodic families such as `x = (1/6)*pi + 2*k*pi`, where `k` is
 * any integer (`n` when the variable is `k`).
 *
 * The trace is always non-empty. When an input falls outside the detailed
 * rule set, the trace is a single step from the input to the result.
 */
MATHSDK_API MathSdkStatus math_sdk_evaluate_steps(
    const char *expression,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;


MATHSDK_API MathSdkStatus math_sdk_substitute(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_substitute_steps(
    const char *expression,
    const char *variable,
    const char *value,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_evaluate_numeric(
    const char *expression,
    double *out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_derivative(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_derivative_steps(
    const char *expression,
    const char *variable,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * The derivative of `dependent` with respect to `variable`, or the second one with
 * `order` 2, where an equation relates the two: `-x/y` for `x**2 + y**2 = 1` with
 * `x` and `y`, and `-1/y**3` for its second one. Any other letter is a constant.
 * The result is in terms of both, and holds at the points of the curve where it
 * has a value. Decimals are taken as fractions, also in the result.
 *
 * MATHSDK_STATUS_DOMAIN_ERROR: `dependent` is not in the equation, or cancels.
 * MATHSDK_STATUS_NOT_IMPLEMENTED: no point of the curve is found where the
 * dependent variable has a derivative, as in `x**2 + y**2 = -1`, which has no real
 * point, `x**2 + y**2 = 0`, which has one, and `(x - y)**2 = 0`, where the rule
 * gives 0/0.
 *
 * The steps write the derivative that is looked for as `Derivative(y, x)`, and the
 * second one as `Derivative(y, x, x)`. Besides the ones of
 * `math_sdk_derivative_steps` they have these rules:
 * - `differentiate_both_sides`, from `x**2 + y**2 = 1` to
 *   `Derivative(x**2 + y**2, x) = Derivative(1, x)`.
 * - `differentiated_sides`, from there to `2*y*Derivative(y, x) + 2*x = 0`. Its
 *   `parts` are the steps that differentiate each side.
 * - `gather_derivative`, to `2*y*Derivative(y, x) = -2*x`: the terms with the
 *   derivative on the left and the others on the right.
 * - `substitute_derivative`, in the second one: puts the first derivative, which
 *   goes in `operand`, where it appears.
 * - `use_equation`, from `Derivative(y, x, x) = -(x**2 + y**2)/y**3` to
 *   `Derivative(y, x, x) = -1/y**3`, with `x**2 + y**2 = 1` in `operand`.
 * One of more than 2000 characters is MATHSDK_STATUS_NOT_IMPLEMENTED.
 */
MATHSDK_API MathSdkStatus math_sdk_implicit_derivative(
    const char *equation,
    const char *variable,
    const char *dependent,
    int order,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_implicit_derivative_steps(
    const char *equation,
    const char *variable,
    const char *dependent,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the roots as a JSON array, `["-2", "2"]`. Solves polynomial and
 * rational equations, and equations with roots, absolute values, exponentials
 * and logarithms that reduce to them: `4**x - 3*2**x + 2 = 0` through
 * `t = 2**x`, `log(x) + log(x + 3) = log(10)` through `x*(x + 3) = 10`, and
 * `sqrt(x + 7) = x - 5` through `x + 7 = (x - 5)**2`. Those only have their
 * real roots, and none of the ones that such a step adds: the last one is
 * `["9"]`, without 2. A root is a decimal, such as `0.430159709001947` for
 * `x**(2/3) + x = 1`, when it has no exact form or the equation has decimals.
 * An equation that does not reduce, such as `sqrt(x) + sin(x) = 1` or
 * `x**2 = 2**x`, has all its real roots too: they are searched in an interval
 * that is shown to have them all.
 * A polynomial of degree 5 to 64 is solved by its factors, with its complex
 * roots: `x**5 - x = 0` through `x*(x**4 - 1) = 0`. The factors it finds are a
 * power of the variable, those of a rational root of the variable or of a power
 * of it, and quadratic ones. When one of degree 5 or more is left, as in
 * `(x - 1)*(x**5 - x - 1) = 0`, it is MATHSDK_STATUS_NOT_IMPLEMENTED: the roots
 * that were found are not returned alone.
 * MATHSDK_STATUS_NOT_IMPLEMENTED: an equation that every value of an interval
 * solves, such as `abs(x) = x`; one with infinitely many roots, such as
 * `sin(x) = 0`, or whose roots cannot be shown to be all; and one whose roots
 * need a condition on a letter, such as `sqrt(x) = a`, which
 * `math_sdk_solve_parametric` solves. `math_sdk_solve_numeric` finds real roots
 * between two bounds, and `math_sdk_solve_trigonometric` the general solution
 * of `sin(x) = 0`.
 *
 * The one condition that a root may need here is that a denominator, or what the
 * equation is divided by, is not 0: the root of `(x - 3)/(x - a) = 0` is `3`, and
 * its steps end with `parameter_conditions`, from `x = 3` to `x = 3 if a != 3`.
 * That of `a*x = b` is `b/a`, and they end with `x = b/a if a != 0`. A
 * denominator that is typed and stays in the root is not repeated: that of
 * `x + 1/a = 2` has no condition. They do not say what the letters need for a
 * root to be real, as `a >= 0` for `x**2 = a`.
 *
 * Every function that solves takes the domain from the text, also of what cancels:
 * `x + log(x) - log(x) = -1` has no solution. When what cancels has a function
 * that is not known, as `f(x) - f(x)`, it is MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * The steps of a polynomial of degree 5 or more use `common_factor`
 * (`x**5 - x = 0` -> `x*(x**4 - 1) = 0`), `factor` (`x**6 - 7*x**3 - 8 = 0` ->
 * `(x**3 + 1)*(x**3 - 8) = 0`) and `zero_product` (that product ->
 * `x**3 + 1 = 0, x**3 - 8 = 0`), and then the ones of each factor.
 *
 * The steps of an equation with roots, absolute values, exponentials and
 * logarithms have the rules that `math_sdk_solve_trigonometric` lists for them,
 * with equations in place of families, and these:
 * - `eliminate_root`, for a root that is there with two powers, as after
 *   raising `x**(1/3) + (x + 7)**(1/3) = 3` to the third: multiplies by the
 *   conjugates, and gives the root that goes in `operand`.
 * - `reject_solution`, from `sqrt(2 + 7) = 2 - 5` to `3 != -3`: why a solution
 *   that `check_solutions` drops is not one.
 * - `always_true`, for an equation that became `0 = 0`.
 * - `decimals_to_fractions` first, from `sqrt(x) = 1.5` to `sqrt(x) = 3/2`, and
 *   `write_as_decimal` last, from `x = 9/4` to `x = 2.25`. Any equation with
 *   decimals has them, except a linear one, which is solved as typed.
 * - `search_interval`, from `sqrt(x) + sin(x) = 1` to `x >= 0, x <= 5`: where
 *   all the roots are. `numeric_search` finds them there, and
 *   `verify_solution` puts an exact one in the equation: `4**2 = 2**4` ->
 *   `16 = 16`.
 */
MATHSDK_API MathSdkStatus math_sdk_solve(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_solve_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * `math_sdk_solve` with the steps of a chosen `method` for an equation of the
 * second degree: `"factoring"`, `"completing_square"` or `"quadratic_formula"`.
 * The roots are those of `math_sdk_solve`. One that is not of the second degree,
 * once its denominators are cleared, is MATHSDK_STATUS_NOT_IMPLEMENTED, and so is
 * one that the method does not solve: factoring is for rational roots, or for
 * letters such as those of `x**2 - a**2 = 0`, and there is no square to complete
 * without a term in `x`.
 *
 * Factoring has these steps:
 * - `factor_pair`, from `x**2 + 5*x + 6 = 0` to `2*3 = 6, 2 + 3 = 5`: two numbers
 *   that multiply to `data.product`, `a*c`, and add to `data.sum`, `b`.
 *   `data.pairs` has the last ones that were tried, and the one that works at the
 *   end.
 * - `split_middle_term`, to `x**2 + 2*x + 3*x + 6 = 0`. `data.cells` are its four
 *   terms, the areas of a rectangle with the sides `data.across` and `data.down`,
 *   `x` and `2` by `x` and `3`, row by row.
 * - `group_terms`, to `x*(x + 2) + 3*(x + 2) = 0`, and `common_factor`, to
 *   `(x + 2)*(x + 3) = 0`.
 * - `factor_difference_of_squares` in place of those, from `4*x**2 - 25 = 0` to
 *   `(2*x - 5)*(2*x + 5) = 0`, with `2*x` and `5` in `data.first` and
 *   `data.second`.
 * - `zero_product`, to `x + 2 = 0, x + 3 = 0`, and `solve_each_equation`, to
 *   `x = -2, x = -3`.
 *
 * Completing the square has these:
 * - `complete_square_both_sides`, from `x**2 + 6*x = 7` to
 *   `x**2 + 6*x + 9 = 7 + 9`: adds `operand`, the square of half the coefficient
 *   of `x`, with `6`, `3` and `9` in `data.linear`, `data.half` and
 *   `data.square`.
 * - `perfect_square_trinomial`, from `x**2 + 6*x + 9 = 16` to `(x + 3)**2 = 16`,
 *   with `x` and `3` in `data.first` and `data.second`.
 * - `square_root_both_sides`, to `x + 3 = -sqrt(16), x + 3 = sqrt(16)`, and
 *   `solve_each_equation`, from `x + 3 = -4, x + 3 = 4` to `x = -7, x = 1`.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_method_steps(
    const char *equation,
    const char *variable,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes `{"x": "2", "y": "1"}`. A system without a unique solution, or with
 * more or fewer equations than variables, is row reduced when its
 * coefficients are rational: with infinitely many solutions each free
 * variable maps to itself (`{"x": "1 - y", "y": "y"}`), and with none it is
 * MATHSDK_STATUS_DOMAIN_ERROR. With parameters or decimals such a system is
 * MATHSDK_STATUS_NOT_IMPLEMENTED. With letters in the coefficients, the
 * solution holds where their determinant is not 0, as the steps say, and where
 * no denominator that was typed is. A system whose only solution is where
 * something typed has no value, as `x**2/x + y = 2; x - y = -2`, has none.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_linear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_solve_linear_system_steps(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * `math_sdk_solve_linear_system` with the steps of a chosen `method`,
 * `"elimination"`, `"substitution"`, `"gauss_jordan"` or `"cramer"`.
 * `math_sdk_solve_linear_system_steps` uses Gauss-Jordan with three or more
 * variables and rational coefficients, or without a unique solution, and Cramer's
 * rule otherwise. Elimination and substitution are for two equations in two
 * variables with rational coefficients and a unique solution; `"cramer"` for as
 * many equations as variables and a unique solution, and `"gauss_jordan"` for
 * rational coefficients. Any other solvable system is
 * MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * Gauss-Jordan has a step for each row operation: `swap_rows`, `scale_row` and
 * `add_row_multiple`, which adds `data.factor` times the row `data.with` to the
 * row `data.row`, both counted from 1. `data.columns` is how many columns are on
 * the left of the bar. A system without a solution ends in `inconsistent_row`,
 * and its steps come with MATHSDK_STATUS_DOMAIN_ERROR.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_linear_system_method_steps(
    const char *equations,
    const char *variables,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Two equations in two variables that do not have to be linear. Writes the
 * real solutions, sorted, or `[]`:
 * `[{"x": "2", "y": "3"}, {"x": "3", "y": "2"}]` for `x*y = 6; x + y = 5`.
 * A value is a decimal when it has no short exact form or when the system has
 * decimals. When one variable can take any value it maps to itself,
 * `[{"x": "-y + 1", "y": "y"}]`. Infinitely many solutions that are not like
 * that, such as those of a circle, other letters and more equations or
 * variables are MATHSDK_STATUS_NOT_IMPLEMENTED, as is a system that does not
 * reduce to one equation in one variable.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_nonlinear_system(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_solve_nonlinear_system_steps(
    const char *equations,
    const char *variables,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the limit as `variable` approaches `target`: an expression, `oo` or
 * `-oo`. The target may be `oo` or `-oo` too. `direction` is -1 from the left,
 * 0 from both sides and 1 from the right, and is ignored at an infinity. A
 * limit that does not exist, because the two sides differ or because the
 * function keeps oscillating, is MATHSDK_STATUS_DOMAIN_ERROR. One that changes
 * with the sign of a parameter, such as `exp(a*x)` at `oo` or `sqrt(a*x)` at `0`
 * from the right, is MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * The limit is that of the points where the expression has a real value: at `0`,
 * `sqrt(x)` is `0` from both sides, the limit from the right, and the steps
 * start with `one_sided_domain`, `Limit(sqrt(x), x, 0)` to
 * `Limit(sqrt(x), x, 0, 1)`, with the condition `x >= 0` in `operand` and
 * `data.point`, `data.direction` and `data.value`. Where it has no values on the
 * side that was asked for, or on any, as `sqrt(x)` at `-1`, it is
 * MATHSDK_STATUS_DOMAIN_ERROR.
 *
 * The steps name each indeterminate form first (`0/0`, `oo - oo`, `1**oo`) and
 * then use the rules of a first course: factoring, the conjugate, the highest
 * power, the squeeze theorem, L'Hopital's rule. docs/SYNTAX.md lists them. When
 * a side was asked for, every limit in the steps says it. A limit that takes
 * more than 4 derivatives has the steps of its series, or the only step `limit`.
 */
MATHSDK_API MathSdkStatus math_sdk_limit(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_limit_steps(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * `math_sdk_limit` with the steps of a chosen `method` for its indeterminate
 * form: `"factoring"`, `"conjugate"`, `"highest_power"`, `"notable_limit"` or
 * `"lhopital"`. The method comes first, and the others may finish what it leaves,
 * except for L'Hopital's rule, which is only used when it is the one chosen. A
 * limit that does not need the method, as that of `x**2` at `2`, or does not have
 * it, is MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * The notable limits are those of `sin(u)/u`, `tan(u)/u`, `asin(u)/u`,
 * `atan(u)/u`, `(exp(u) - 1)/u`, `(a**u - 1)/u`, `log(1 + u)/u` and
 * `(1 - cos(u))/u**2` when `u` tends to 0, and that of `(1 + u)**(1/u)`, which is
 * `E`. `form_notable_limits` writes the expression with them, from `sin(3*x)/x`
 * to `(sin(3*x)/(3*x))*3`; `notable_limit` gives the limit of each one, and
 * `limit_of_each_part` puts them together.
 */
MATHSDK_API MathSdkStatus math_sdk_limit_method_steps(
    const char *expression,
    const char *variable,
    const char *target,
    int direction,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;


/*
 * Writes an antiderivative and `+ C` when both bounds are null, and a value
 * otherwise. A bound may be `oo` or `-oo`, or a point where the integrand is
 * undefined, such as `0` for `log(x)`: the steps then have a limit of the
 * antiderivative (`limit_at_upper_bound`, `limit_at_lower_bound`) in place of
 * its value (`evaluate_upper_bound`, `evaluate_lower_bound`). An integral that
 * diverges or runs where the integrand is not real is
 * MATHSDK_STATUS_DOMAIN_ERROR.
 *
 * When it diverges, and only then, `math_sdk_integral_steps` writes `out_steps`
 * along with that status:
 * - `singular_point`, `2*x - 6 = 0` to `x = 3`, with `data.point` and
 *   `data.position`: `inside`, `lower_bound` or `upper_bound`. It is left out
 *   at `oo` and `-oo`.
 * - The steps of the antiderivative and its limit from one side, enough for the
 *   integral to diverge: `limit_at_singular_point`, `limit_at_lower_bound` or
 *   `limit_at_upper_bound`, with `data.point`, `data.direction` as in
 *   `math_sdk_limit` and `data.value`, which is null when the limit does not
 *   exist. They are left out when there is no antiderivative or its limit is
 *   unknown.
 * - `integral_diverges`, from the integral to `Diverges`, with `data.point` and
 *   `data.position`.
 *
 * An integrand outside the table of rules is rewritten until the table covers
 * it, and the steps say how:
 * - `polynomial_division`, `split_fraction`, `expand`, `complete_square` and
 *   `cancel_common_factor`.
 * - Partial fractions: `factor_denominator`, `partial_fractions_form`,
 *   `clear_denominators`, `find_coefficients` and `partial_fractions`.
 * - `power_reduction`, `pythagorean_identity`, `product_to_sum` and
 *   `exponential_form`, which writes `sinh(x)` with `exp(x)`.
 * - `change_variable`, from `u = 6*x + 1` to `(1/6)*Integral(atan(u), u)`. The
 *   steps that follow are in `u`, up to the `linear_substitution` or
 *   `u_substitution` that comes back to `x`. A change that takes a single step
 *   has only the latter. The new variable is the first of `u`, `t`, `w`, `v`
 *   and `s` that is not in the integrand.
 * - `integration_by_parts`, with `data.u`, the part that is differentiated, and
 *   `data.dv`, the one that is integrated, without `dx`: `x` and `exp(x)` for
 *   `x*exp(x)`, `log(x)` and `1` for `log(x)`. `u` is the logarithm or the
 *   inverse function when there is one, and the polynomial otherwise. They name
 *   the parts of `u*v - Integral(v*du)`, so `u` can be `u**2` after
 *   `change_variable`.
 * - `cyclic_by_parts`, whose `after` has the same integral again, as
 *   `exp(x)*sin(x) - exp(x)*cos(x) - Integral(exp(x)*sin(x), x)`, and
 *   `solve_for_integral`, which solves for it.
 * - Absolute values, only between bounds: `absolute_value_zeros`, from
 *   `x - 1 = 0` to `x = 1`; `split_absolute_value`, into one integral for each
 *   piece; the steps of each piece; and `add_pieces`, from `(1/2) + 2` to `5/2`.
 *
 * MATHSDK_STATUS_NOT_IMPLEMENTED covers the integrals without an elementary
 * antiderivative, such as the one of `exp(x**2)`, and some that have one, such
 * as those of `1/(x**4 + 1)` and `1/(x**3 - 2)`: their denominators have no
 * factors with rational coefficients.
 */
MATHSDK_API MathSdkStatus math_sdk_integral(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_integral_steps(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * `math_sdk_integral` with the steps of a chosen `method`: `"substitution"`,
 * `"by_parts"`, `"partial_fractions"` or `"expansion"`, which multiplies out a
 * polynomial of up to 7 terms. The method is for the integrand, or for the terms of
 * a sum that have it, and the integrals it leads to are done as in
 * `math_sdk_integral_steps`. One without the method is
 * MATHSDK_STATUS_NOT_IMPLEMENTED, and so is substitution for what comes from the
 * table, such as `x**3` or `sin(x)`. Substitution always names its variable with
 * `change_variable`: `u = 2*x + 1` for `(2*x + 1)**5`.
 *
 * The result is that of `math_sdk_integral`. A method can lead to an
 * antiderivative that differs from it in a number, and then the last step is
 * `join_constant`, from `(1/3)*x**3 + x**2 + x + C` to `(1/3)*(x + 1)**3 + C`,
 * with that number, `-1/3`, in `data.constant`. An integral that diverges has no
 * steps here.
 */
MATHSDK_API MathSdkStatus math_sdk_integral_method_steps(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the value of a definite integral in decimals, also when it has no
 * elementary antiderivative: `{"value":"0.746824132812","digits":12}` for
 * `exp(-x**2)` from 0 to 1. The value differs from the integral in less than one
 * unit of the figure number `digits`, from 3 to 15; zeros at the end are counted
 * but not written, so `{"value":"2.5","digits":12}` is 2.50000000000. It is
 * proven with bounds of the integrand on every part of the interval, not
 * estimated. A bound may be `oo` or `-oo`.
 *
 * One without a value is MATHSDK_STATUS_DOMAIN_ERROR, as in math_sdk_integral.
 * MATHSDK_STATUS_NOT_IMPLEMENTED covers the integrals with other variables and
 * those whose first 3 figures cannot be proven.
 */
MATHSDK_API MathSdkStatus math_sdk_integral_numeric(
    const char *expression,
    const char *variable,
    const char *lower_bound,
    const char *upper_bound,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the value in decimals of an expression with definite integrals, each one
 * as `Integral(f, x, a, b)`: `{"value":"1.74682413281","digits":12}` for
 * `Integral(exp(-x**2), x, 0, 1) + 1`. The result is read as that of
 * math_sdk_integral_numeric, and `digits` counts what the errors of all the
 * integrals add up to. An integral with an exact value adds none.
 *
 * An integral without a value is MATHSDK_STATUS_DOMAIN_ERROR, also when it is
 * cancelled or multiplied by 0. MATHSDK_STATUS_NOT_IMPLEMENTED covers other
 * letters, an integral inside another one, values that are not real, and those
 * whose first 3 figures cannot be proven, as in a difference too close to 0.
 */
MATHSDK_API MathSdkStatus math_sdk_evaluate_integrals(
    const char *expression,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the expansion in powers of `variable - around_point`, with every term
 * below `order`: `x**(-1) + (1/6)*x + (7/360)*x**3 + O(x**4)` for `1/sin(x)`
 * around 0 to order 4. One without such an expansion, as `sin(1/x)` around 0,
 * or that is different on each side, as `sqrt(x**2 + x**3)`, is
 * MATHSDK_STATUS_NOT_IMPLEMENTED, and so is one that divides by the variable and
 * has a function whose digits are not computed, such as `gamma(x)`.
 */
MATHSDK_API MathSdkStatus math_sdk_series(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_series_steps(
    const char *expression,
    const char *variable,
    const char *around_point,
    int order,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;


/*
 * `operation` is `"determinant"`, `"inverse"`, `"transpose"`, `"add"` or
 * `"multiply"`, and a matrix is `"rows;cols;v0,v1,..."`, row by row. With
 * rational entries the steps of an inverse from 3x3 on, and of a determinant from
 * 5x5 on, are row operations, up to 10x10. A matrix without an inverse is
 * MATHSDK_STATUS_DOMAIN_ERROR, and its steps end in `singular_matrix`.
 */
MATHSDK_API MathSdkStatus math_sdk_matrix_op(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_matrix_op_steps(
    const char *operation,
    const char *matrix_a,
    const char *matrix_b,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * The determinant of `math_sdk_matrix_op` with the steps of a chosen `method`:
 * `"sarrus"` for a 3x3 matrix, `"cofactors"` for a 3x3 or 4x4 one, and
 * `"row_reduction"` for rational entries, from 2x2 to 10x10. Any other matrix is
 * MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * Sarrus's rule has these steps: `repeat_columns`, from `det(Matrix([[2, 1, 3],
 * ...]))` to the matrix with its first two columns again on the right of
 * `data.columns`; `falling_diagonals`, from `2*4*6 + 1*1*5 + 3*0*2` to `53`, and
 * `rising_diagonals`, with the entries of each one in `data.diagonals` and their
 * products in `data.products`; and `subtract_diagonals`, from `53 - 64` to `-11`.
 */
MATHSDK_API MathSdkStatus math_sdk_determinant_method_steps(
    const char *matrix,
    const char *method,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Eigenvalues and eigenvectors of a square matrix up to 8x8 with rational
 * entries; a decimal is read as a fraction. For `2;2;2,1,1,2`:
 * `{"polynomial": "t**2 - 4*t + 3", "variable": "t", "eigenvalues": [{"value":
 * "1", "multiplicity": 1, "vectors": [["1", "-1"]]}, {"value": "3",
 * "multiplicity": 1, "vectors": [["1", "1"]]}], "diagonalizable": true}`.
 *
 * `polynomial` is det(A - t*I). The real eigenvalues come first and in increasing
 * order, and `multiplicity` is how many times the polynomial has each one.
 * `vectors` are a basis of its eigenspace, without fractions or common factors.
 * `diagonalizable` counts the complex eigenvalues too. An eigenvalue that only
 * has a long exact form is a decimal, as are its vectors. It is
 * MATHSDK_STATUS_NOT_IMPLEMENTED with letters or roots in the entries, and with
 * two or more pairs of complex eigenvalues without a short exact form.
 *
 * The steps are `characteristic_matrix`, the ones of the determinant up to 3x3,
 * `characteristic_equation`, the ones that solve it, and for each eigenvalue
 * `use_eigenvalue`, its row operations and `read_eigenvectors`, with
 * `data.eigenvalue`.
 */
MATHSDK_API MathSdkStatus math_sdk_eigen(
    const char *matrix,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_eigen_steps(
    const char *matrix,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_ode_solve_separable(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_ode_solve_separable_steps(
    const char *f_of_x,
    const char *g_of_y,
    const char *x_variable,
    const char *y_variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Solves a separable differential equation for y, as a JSON object. `equation`
 * has the derivative as `Derivative(y, x)`, which does not need to be alone:
 * `x*Derivative(y, x) = y`.
 *
 * - `implicit`: the equation of both integrals, `log(abs(y)) = (1/2)*x**2 + C`.
 * - `constant`: the letter of the constant, `C`, or the next of `K`, `C1` and `C2`
 *   that the equation does not use. Null with an initial condition.
 * - `solutions`: y as `{"value": "C*exp((1/2)*x**2)", "conditions": []}`, for any
 *   value of the constant, which is not always the one of `implicit`. Each one is a
 *   solution where its `conditions` hold, as `C + x >= 0`. With a `period`, adding
 *   any multiple of it gives others. It is `[]` when y cannot be solved for, and
 *   `implicit` is then the answer.
 * - `constant_solutions`: the numbers that are a solution, such as `0`, which
 *   dividing by the part of y loses. Null when they are not known.
 *
 * With `initial_x` and `initial_y`, both or neither null, it is the solution with
 * that value there: `{"implicit": "log(abs(y)) = (1/2)*x**2 + log(3)", "constant":
 * null, "solutions": [{"value": "3*exp((1/2)*x**2)", "conditions": []}],
 * "constant_solutions": []}` for `0` and `3`. It holds as far as it goes without a
 * break on both sides of `initial_x`. Where the equation has no value it is
 * MATHSDK_STATUS_DOMAIN_ERROR.
 *
 * The equation may have other letters, as `Derivative(y, t) = k*y`. One that is
 * not separable, that has an integral that math_sdk_integral does not find, or
 * that may have more than one solution through the initial condition, as
 * `Derivative(y, x) = y**(2/3)` from `0`, is MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * The steps are `isolate_derivative`, `write_as_product` (`x*y + y` ->
 * `(x + 1)*y`), `constant_solutions`, `separate_variables`, the ones of both
 * integrals, `integrate_both_sides`, `remove_logarithms` (to `y = C*exp(...)`),
 * `use_initial_condition` (to `C = 3`, with `x` and `y` in `data`),
 * `substitute_constant` and `solve_for_function`.
 */
MATHSDK_API MathSdkStatus math_sdk_ode_solve(
    const char *equation,
    const char *x_variable,
    const char *y_variable,
    const char *initial_x,
    const char *initial_y,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_ode_solve_steps(
    const char *equation,
    const char *x_variable,
    const char *y_variable,
    const char *initial_x,
    const char *initial_y,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Says whether the sum of `term` from the whole number `start` to infinity
 * converges, as `{"convergence": "absolute", "test": "ratio_test", "sum": null}` for
 * `2**n/factorial(n)` from `0`.
 *
 * - `convergence`: `absolute`, `conditional` (it converges, and the sum of its
 *   absolute values does not) or `divergent`. A series of positive terms that
 *   converges is `absolute`.
 * - `test`: the one that decides, which is the rule of the last step.
 * - `sum`: of a geometric series that converges, of a sum of them or of a
 *   telescoping series, as `1` for `1/(n*(n + 1))` from `1`. Null for the rest.
 *
 * The tests, in the order they are tried, are `sum_of_series` (several geometric
 * series, after a `split_series`), `geometric_series`, `nth_term_test`,
 * `telescoping_series` (after its partial fractions), `p_series`, `root_test`, `ratio_test`, `limit_comparison_test`, `integral_test`,
 * `comparison_test` and, for a sign that alternates, `alternating_series_test`.
 * With a `(-1)**n` they look at the absolute values, and then at the sign only when
 * those diverge.
 *
 * A step has the name of its test. `before` is what it looks at, `after` what it
 * gives, and `data` has `converges` and the numbers of the test: `ratio`, `first` and
 * `sum`; `alternates`; `p`; `limit`; `with` and `p`; `from`; `with`;
 * `decreases_from`. The steps of its limit or integral are before it.
 *
 * It is MATHSDK_STATUS_DOMAIN_ERROR when a term has no value, as `1/(n - 3)` from
 * `1`. A term with other letters, or that no test decides, as `sin(n)/n`, is
 * MATHSDK_STATUS_NOT_IMPLEMENTED.
 */
MATHSDK_API MathSdkStatus math_sdk_series_convergence(
    const char *term,
    const char *variable,
    const char *start,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_series_convergence_steps(
    const char *term,
    const char *variable,
    const char *start,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes `{"equivalent": true|false, "differ_at": [...]}`. `equivalent`
 * means both expressions take the same value wherever both are defined;
 * `differ_at` lists the values of `variable` where only one of them is
 * defined, e.g. `["1"]` for `(x**2 - 1)/(x - 1)` against `x + 1`.
 *
 * Warning: only denominators restrict the domain; square roots and
 * logarithms are not compared. Trigonometric and hyperbolic identities,
 * such as `sin(2*x)` against `2*sin(x)*cos(x)`, are recognized. A
 * comparison this function cannot decide, such as `sqrt(x**2)` against
 * `abs(x)`, is MATHSDK_STATUS_NOT_IMPLEMENTED, never a wrong answer.
 */
MATHSDK_API MathSdkStatus math_sdk_equivalent(
    const char *expression_a,
    const char *expression_b,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the real roots of `equation` for `variable` between `lower` and
 * `upper`, both real numbers such as `0` or `2*pi`, as decimals in increasing
 * order: `["0.739085133215161"]` for `cos(x) = x` between `0` and `1`. Use it
 * where math_sdk_solve has no exact roots. Each root is refined at 150 digits
 * and written to 15; with a function such as `gamma`, refined only in double
 * precision, the last digit can be off. A value where something typed is not
 * defined is never a root, even if it cancels: `x + log(x) - log(x) = -1` has
 * none. Solutions that fill an interval, such as `x = abs(x)`, and a function
 * with no numeric values, such as `zeta`, are MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * A root where the two sides touch without crossing, such as that of
 * `(x - 1)**2 = 0`, is listed once.
 *
 * Warning: the interval is sampled in 1000 steps. Three or more roots within
 * one step, one where the sides touch in an equation with a function such as
 * `gamma`, and one on a peak narrower than a step can be missed. An equation
 * that is only a large power, as `sin(x)**(9**9) = 1`, is solved by its root
 * and has all of them. Next to a pole or to the edge of the domain it is
 * sampled closer, so `sqrt(x) = 0` and `1/x = 5000` have their root, but not
 * where roots or poles pile up without end, as those of `sin(1/x)` do.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_numeric(
    const char *equation,
    const char *variable,
    const char *lower,
    const char *upper,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the points of the curve `expression` between `lower` and `upper`,
 * both real numbers such as `-3` or `2*pi`, ready to be joined with straight
 * lines: a JSON array of stretches from left to right, each an array of
 * `[x, y]` pairs of numbers in increasing `x`. `1/x` between `-1` and `1` has
 * two, one per branch, and `sqrt(x)` between `-4` and `4` one that starts at
 * `[0, 0]`. The curve does not exist, or breaks at an asymptote or a jump,
 * between one stretch and the next, and does not exist before the first or
 * after the last where they fall short of the bounds; `[]` means it exists
 * nowhere. A single missing point, such as `x = 1` in
 * `(x**2 - 1)/(x - 1)`, does not break it.
 *
 * `points`, from 2 to 2000, are taken evenly, and more are added where the
 * curve bends and at the ends of each stretch. Toward an asymptote a stretch
 * stops within a five-hundredth of a step from it, so its last values can be
 * far larger than the rest: choose the visible heights from the others.
 *
 * Warning: a gap or an asymptote is found by its values, so one narrower
 * than a step, `(upper - lower)/(points - 1)`, can be missed.
 */
MATHSDK_API MathSdkStatus math_sdk_sample(
    const char *expression,
    const char *variable,
    const char *lower,
    const char *upper,
    int points,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the real solution of `inequality` with one of <, <=, > or >= as a JSON
 * array of intervals in increasing order:
 * `x**2 - 4 > 0` is `[{"lower": "-oo", "upper": "-2", "lower_closed": false,
 * "upper_closed": false}, {"lower": "2", "upper": "oo", "lower_closed": false,
 * "upper_closed": false}]`, `x**2 <= 0` is the single point
 * `[{"lower": "0", "upper": "0", "lower_closed": true, "upper_closed": true}]`
 * and `x**2 < 0` is `[]`. Bounds are exact, such as `sqrt(2)`, and a zero of
 * a denominator is never part of the solution, nor a value that leaves a
 * negative number in an even root: `sqrt(x) < 2` is from `0`, included, to `4`.
 * An equation, a chain such as `1 < x < 3`, or a missing comparison is
 * MATHSDK_STATUS_INVALID_ARGUMENT; parameters, other functions, and polynomial
 * or rational inequalities with bounds that are roots of a polynomial of
 * degree 3 or more without an exact real form are
 * MATHSDK_STATUS_NOT_IMPLEMENTED. With roots, absolute values, exponentials,
 * logarithms or inverse trigonometric functions those bounds are decimals, and
 * so are all of them when the inequality has decimals. With sin, cos or tan it
 * is solved when its bounds are not infinitely many, as in `x + sin(x) > 0`;
 * math_sdk_solve_trigonometric_inequality solves the ones that repeat. The
 * steps bring it to `p/q > 0`
 * (`move_terms`, `common_denominator`), exclude the zeros of `q`
 * (`domain_restriction`), solve `p = 0` (`related_equation`), test one value
 * in each interval between the zeros of `p` and `q` (`sign_table`, whose
 * `data.intervals` lists each interval with its `test` value and its `sign`)
 * and add the zeros of `p` that the relation allows (`include_endpoints`).
 *
 * With roots or absolute values, the steps say what the inequality needs to be
 * real (`domain_restriction`, `root_domain`) and where it is so
 * (`domain_intervals`, `x**2 - 4 >= 0` to `(-oo, -2] U [2, oo)`), solve the
 * equation of both sides as they are, as `abs(x - 1) = 3` (`related_equation`),
 * and test the intervals. The ones of `data.intervals` leave out where it is
 * not real and are closed at an end where it is real and not 0: `[0, 4)` for
 * `sqrt(x) < 2`, and `[0, 0]` for a point on its own. When the equation holds
 * in a whole interval, as in `abs(x) >= x`, `equality_intervals` gives it and
 * its `sign` is `zero`.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_inequality(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_solve_inequality_steps(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * The same for an inequality that repeats, with the variable only inside sin,
 * cos, tan, sec, csc and cot, as a JSON object with the intervals of one turn
 * and its `period`, both exact: `sin(x) > 1/2` is `{"period": "2*pi",
 * "intervals": [{"lower": "(1/6)*pi", "upper": "(5/6)*pi", "lower_closed":
 * false, "upper_closed": false}]}`, which is every
 * `((1/6)*pi + 2*k*pi, (5/6)*pi + 2*k*pi)` with a whole k. The intervals are in
 * increasing order. The lower bound is negative in one that goes around 0, as
 * the `-(1/3)*pi` of `cos(x) > 1/2`. No value is `"intervals": []`, and every
 * one is a single interval from `-oo` to `oo`.
 *
 * It is MATHSDK_STATUS_NOT_IMPLEMENTED when the variable is anywhere else, as in
 * `x + sin(x) > 0`, which math_sdk_solve_inequality solves, when the turns have
 * no common period, as in `sin(x) + sin(pi*x) > 0`, and when
 * math_sdk_solve_trigonometric does not solve its equation. The steps are the
 * ones of that function for the equation (`related_equation`), one test in each
 * interval of a turn (`sign_table`) and the ends that the relation allows
 * (`include_endpoints`).
 */
MATHSDK_API MathSdkStatus math_sdk_solve_trigonometric_inequality(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_solve_trigonometric_inequality_steps(
    const char *inequality,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * The study of a function of one variable, as a JSON object:
 *
 * - `domain`: its intervals, as the ones of math_sdk_solve_inequality.
 * - `period`: null, or its smallest period, as `2*pi`. With a period, everything
 *   else is the part of one turn, and each point and interval repeats by adding
 *   `k*period` for every whole k.
 * - `symmetry`: `even`, `odd` or `none`. A domain that is not the same on both
 *   sides of 0 has none.
 * - `y_intercept`: its value at 0, or null when it has none. `zeros`: where it
 *   is 0.
 * - `discontinuities`: the points without a value inside the domain, as
 *   `{"x": "3", "kind": "removable", "left": "6", "right": "6"}`, with the limit
 *   from each side. The kind is `removable` when both are the same number, `jump`
 *   when they are two, and `infinite` when one of them is `oo` or `-oo`.
 * - `vertical_asymptotes`: the value of the variable in each one. `asymptotes`:
 *   the lines it tends to far away, as `{"line": "x + 1", "toward": "oo"}`, which
 *   are horizontal without the variable.
 * - `increasing`, `decreasing` and `constant`: open intervals. `maxima` and
 *   `minima`: its local ones, as `{"x": "0", "y": "1"}`, inside the domain: an end
 *   of it, as 0 in `sqrt(x)`, is not one.
 * - `concave_up` and `concave_down`: open intervals. `inflections`: where the
 *   concavity changes and the graph has a tangent, which may be vertical. A corner,
 *   as the ones of `abs(x**2 - 1)`, is not one.
 * - `unknown`: what was not proven, among `symmetry`, `y_intercept`,
 *   `zeros`, `discontinuities`, `asymptotes`, `monotonicity` and `concavity`. Its keys are
 *   then missing and everything else is still right.
 *
 * The values are exact, and decimals when they have no exact form or when the
 * function has decimals. It is MATHSDK_STATUS_NOT_IMPLEMENTED when the domain is
 * not found, and with any other letter.
 *
 * There is a step for each of them: `function_domain`, `function_period`,
 * `function_symmetry` (f(-x), with `data.symmetry`), `y_intercept`,
 * `x_intercepts`, `discontinuity`, `vertical_asymptote`, `horizontal_asymptote`,
 * `oblique_asymptote`, `first_derivative`, `monotonicity`, `local_maximum`,
 * `local_minimum`, `second_derivative`, `concavity` and `inflection_point`. The
 * `data` of a point has its `x` and `y`, and the one of `monotonicity` and
 * `concavity` the sign of the derivative in each of its `intervals`, as
 * `sign_table`.
 */
MATHSDK_API MathSdkStatus math_sdk_study(
    const char *expression,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_study_steps(
    const char *expression,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the general solution of a trigonometric equation as a JSON array of
 * families, each meaning `variable = value + k*period` for every integer k,
 * with `value` in [0, period) and in increasing order: `sin(x) = 1/2` is
 * `[{"value": "(1/6)*pi", "period": "2*pi"}, {"value": "(5/6)*pi", "period": "2*pi"}]`
 * and `sin(x) = 0` is `[{"value": "0", "period": "pi"}]`. Each family has its
 * own period. Every sin, cos and tan must have the same argument `a*x + b`,
 * with `a` rational, and the equation must be polynomial or rational in one of
 * them, such as `2*cos(x)**2 - cos(x) - 1 = 0`; with both sin and cos, one of
 * them only in even powers, which are rewritten with
 * `sin(x)**2 = 1 - cos(x)**2`. These are reduced to that form:
 * - sin and cos of multiples of an angle, up to 6 times, such as
 *   `sin(2*x) = cos(x)`: `multiple_angle_identity`, to
 *   `2*sin(x)*cos(x) = cos(x)`.
 * - A product, or a sum with a common factor: `common_factor`, to
 *   `cos(x)*(-1 + 2*sin(x)) = 0`, and `zero_product`, to
 *   `cos(x) = 0, -1 + 2*sin(x) = 0`. The steps of each factor follow, one after
 *   the other, and the last `simplify_families` joins their solutions.
 * - `a*sin(x) + b*cos(x) = 0`: `divide_by_cosine`, from `sin(x) = cos(x)` to
 *   `tan(x) = 1`, with `cos(x)` in `operand`.
 * - `a*sin(x) + b*cos(x) = c`: `isolate_sine_and_cosine`, unless it is already
 *   so; `divide_by_amplitude`, by `sqrt(a**2 + b**2)`, in `operand`;
 *   `angle_of_coefficients`, to
 *   `cos((1/4)*pi)*sin(x) + sin((1/4)*pi)*cos(x) = (1/2)*sqrt(2)`, only when
 *   the angle is a multiple of pi; and `angle_sum_identity`, to
 *   `sin(x + (1/4)*pi) = (1/2)*sqrt(2)`. When `a` and `b` have different signs
 *   the last two are in the cosine of the sum.
 * - `sin(x)*cos(x)`, such as `2*sin(x)*cos(x) = 1/2`: `double_angle_identity`,
 *   to `sin(2*x) = 1/2`.
 * - sin and cos with only even degrees, or only odd ones, such as
 *   `sin(x)**3 = cos(x)`: `pythagorean_identity`, which takes every term to the
 *   same degree with `sin(x)**2 + cos(x)**2`, and `divide_by_cosine`, with
 *   `cos(x)**3` in `operand`, to an equation in `tan(x)`.
 * - An equation that is the same with sin and cos swapped, such as
 *   `sin(x) + cos(x) + sin(x)*cos(x) = 1`: `sum_and_product_identity`, which
 *   writes it with `sin(x) + cos(x)`; `substitution`, of `u` for that sum; and
 *   `undo_substitution`, from `u = 1, u = -3` to
 *   `sin(x) + cos(x) = 1, sin(x) + cos(x) = -3`. It may be the difference.
 * - Any other in sin and cos, up to degree 16, such as
 *   `sin(2*x) - cos(x) + 1 = 0`: `half_angle_identity`, which writes it with
 *   `tan((1/2)*x)`, and `clear_denominators`. That tangent has no value where
 *   `x` is pi, so `check_half_turn` ends in `x = pi + 2*k*pi` when it is a
 *   solution, or in `x != pi + 2*k*pi`.
 * - tan with sin or cos, such as `tan(x) = 2*sin(x)`: `tangent_identity`, to
 *   `sin(x)/cos(x) = 2*sin(x)`, and `clear_denominators`. The
 *   `domain_restriction` is `cos(x) != 0`.
 * - sec, csc and cot: `reciprocal_identity`, from `csc(x) = 2` to
 *   `sin(x)**(-1) = 2`.
 *
 * Sin, cos and tan may also be inside a root, an absolute value, an exponent or
 * a logarithm. `root_domain` lists what the roots need, such as `sin(x) >= 0`,
 * and `domain_restriction` what the logarithms do, such as `sin(x) > 0`. Then:
 * - When every `x` is in the same one, as in `sin(x) - sqrt(sin(x)) = 0` or
 *   `4**sin(x) - 3*2**sin(x) + 2 = 0`: `substitution`, of `u` for it, and
 *   `undo_substitution`. It is undone with `raise_both_sides`, from
 *   `sqrt(sin(x)) = 1/2` to `sin(x) = 1/4`, with the power in `operand`;
 *   `remove_absolute_value`, from `abs(sin(x)) = 1/2` to
 *   `sin(x) = 1/2, sin(x) = -1/2`; `equate_exponents`; or `remove_logarithms`.
 * - Any other root or absolute value, up to 4: `isolate_root`, from
 *   `sqrt(sin(x)) + cos(x) = 1` to `sqrt(sin(x)) = 1 - cos(x)`, and
 *   `raise_both_sides` or `remove_absolute_value`.
 * - A sum of logarithms: `remove_logarithms`, from
 *   `log(sin(x)) - log(cos(x)) = 0` to `sin(x) = cos(x)`.
 * - Powers of two bases: `logarithm_both_sides`, from `2**sin(x) = 3**cos(x)` to
 *   `log(2)*sin(x) = log(3)*cos(x)`; or `equate_exponents`, of only one.
 * - `check_solutions` drops the families that do not solve the equation as it
 *   was typed, which these steps can add. It is left out when all of them do.
 *   After `domain_restriction` or `root_domain`, it drops the ones where
 *   something that cancels is not defined, as `sqrt(cos(x))` in
 *   `sin(x) + sqrt(cos(x)) - sqrt(cos(x)) = 1/2`.
 * - Any other in which `x` is only inside sin, cos and tan, such as
 *   `exp(sin(x)) = 2 - sin(x)`: one step, `numeric_search`, with the solutions
 *   found over one period, as math_sdk_solve_numeric does.
 *
 * A `value` is a decimal, such as `0.972029621539945` for
 * `sin(x)**3 = cos(x)`, when it comes from `numeric_search` or from a root that
 * needs the formulas for degree 3 or 4, or that has none. It is computed in
 * double precision, so its last digit can be off.
 *
 * `sin(x) = 2` is `[]`. These are MATHSDK_STATUS_NOT_IMPLEMENTED: `x` outside
 * sin, cos and tan, as in `sin(x) = x`; an equation that every value solves,
 * such as `sin(x)**2 + cos(x)**2 = 1`, or every one of an interval, such as
 * `abs(sin(x)) = sin(x)`; one that may have infinitely many solutions in
 * one period, such as `sin(tan(x)) = 0`; and one that `numeric_search` could
 * miss solutions of: an angle that goes around more than 50 times in a period,
 * as in `sin(1001*x) = cos(x)`, or an exponent above 1000. The steps
 * rewrite even powers (`pythagorean_identity`), substitute `u = cos(x)`
 * (`substitution`) and solve for `u`, drop the values outside [-1, 1]
 * (`discard_roots`), write the general solution of each
 * (`general_solution`, with `data.reference_angle`), solve it for the
 * variable (`solve_for_variable`), and reduce the families to [0, period)
 * and merge the ones evenly spaced (`simplify_families`): `cos(4*x) = cos(3*x)`
 * is `x = (2/7)*k*pi`.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_trigonometric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_solve_trigonometric_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Solves an equation with letters other than the variable, for any real values
 * of them, and writes to `out_result` a JSON array with each real solution and
 * what it needs of the letters: `sqrt(x) = a` gives
 * `[{"value":"a**2","conditions":["a >= 0"]}]`.
 *
 * A solution is one when all of its `conditions` hold, and always when there
 * are none; for values of the letters that meet no condition the equation has
 * no real solution. A condition is `lhs >= rhs`, or the same with `>`, `<=`,
 * `<`, `=` or `!=`. The ones on a single letter are solved, `a >= -1/4`; the
 * rest are given as an expression compared with 0, `-4*a*c + b**2 >= 0`.
 *
 * The values of the letters where the general formula does not hold come
 * last: `a*x**2 + 2*x = 1` has `1/2` for `a = 0`. When the value is the
 * variable itself, every x that meets the conditions is a solution: `a*x = a`
 * gives `1` for `a != 0` and `x` for `a = 0`.
 *
 * A solution that repeats has a `period` as well, and stands for
 * `value + k*period` with any integer k: `sin(x) = a` gives `asin(a)` and
 * `pi - asin(a)`, both with the period `2*pi`, for `a >= -1` and `a <= 1`.
 *
 * The solutions of a polynomial of degree 4 repeat a number many times, so it
 * has a name, `m`, or the next of `n`, `w` and `z` that the equation does not
 * use, and `where` says what it is: `x**4 - x = a**2` gives
 * `{"value":"(1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*m**(-1/2))","conditions":[],
 * "where":{"m":"..."}}`. The conditions may have it too.
 *
 * The letters may be in polynomials up to degree 4, or that factor or reduce
 * to them, and inside roots, absolute values, exponentials, logarithms and
 * trigonometric functions. The unknown may also be next to its own exponential
 * or logarithm, as in `x*exp(x) = a`: the values are written with
 * `lambertw(a)`, the w >= -1 with `w*exp(w) = a`, and `lambertw(a, -1)`, the
 * w <= -1, which `math_sdk_evaluate_digits` can evaluate.
 *
 * A decimal is read as the fraction that was typed. A polynomial of degree 5 or
 * more that does not factor, `x**5 - x = a`, a mix without a formula,
 * `sqrt(x) + sin(x) = a`, and a solution too long to be read are
 * MATHSDK_STATUS_NOT_IMPLEMENTED. Once every letter has a value,
 * `math_sdk_solve_numeric` finds their solutions in an interval, and
 * `math_sdk_solve` all the ones of a mix.
 *
 * The steps have the rules of `math_sdk_solve` and
 * `math_sdk_solve_trigonometric`, and `sign_condition` (`sqrt(x) = a` ->
 * `a >= 0`), `range_condition` (`sin(x) = a` -> `a >= -1, a <= 1`),
 * `special_case` (the equation with the value of a letter that is in
 * `operand`), `nth_root_both_sides` (`(x - a)**3 = b` -> `x - a = b**(1/3)`),
 * `equal_angles` (`cos(2*x) = cos(a + x)` ->
 * `a + x = 2*x + 2*k*pi, a + x = -2*x + 2*k*pi`),
 * `cubic_formula` (after `identify_coefficients` with the `p` and `q` of
 * `x**3 + p*x + q = 0`), `resolvent_cubic` (after `identify_coefficients` with
 * the `p`, `q` and `r` of `x**4 + p*x**2 + q*x + r = 0`, the equation of `m`,
 * which `cubic_formula` solves as `m = ... if a > 0, m = ... if a < 0`),
 * `repeated_solution` (the ones of degree 4 where two or three are the same),
 * `isolate_logarithm` (`x + log(x) = a` ->
 * `log(x) = a - x`), `lambert_form` (`exp(x) = a*x` ->
 * `(-x)*exp(-x) = -1/a`), `lambert_w` (`x*exp(x) = a` -> `x = lambertw(a),
 * x = lambertw(a, -1)`) and `parameter_conditions` (`x = a**2` ->
 * `x = a**2 if a >= 0`, with ` and ` between two conditions). A name that the
 * steps bring in is never one of the letters: the integer `k` is `n` in
 * `cos(x) = k`.
 */
MATHSDK_API MathSdkStatus math_sdk_solve_parametric(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_solve_parametric_steps(
    const char *equation,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the value of `expression` to `digits` significant digits, from 1 to
 * 100: `3.1415926535897932384626433832795` for `pi` and 32, `0.125` for
 * `1/8`, `1.606938044e+60` for `2**200` and 10. It is computed at two
 * precisions, and a value they do not agree on to `digits` digits, such as a
 * difference that is exactly 0 without being simplified to 0, is
 * MATHSDK_STATUS_NOT_IMPLEMENTED rather than noise. So is a decimal such as
 * `0.1`, which is approximate: write `1/10`.
 */
MATHSDK_API MathSdkStatus math_sdk_evaluate_digits(
    const char *expression,
    int digits,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the prime factorization of `number`, an integer from 1 to 10**12,
 * as `[{"prime": "2", "exponent": 3}, {"prime": "3", "exponent": 2},
 * {"prime": "5", "exponent": 1}]` for `360`, primes in increasing order, and
 * `[]` for `1`. Below 1 it is MATHSDK_STATUS_DOMAIN_ERROR, above 10**12
 * MATHSDK_STATUS_NOT_IMPLEMENTED. The steps divide by one prime at a time
 * (`divide_by_prime`, with the prime as `operand`) and end with
 * `prime_factorization`.
 */
MATHSDK_API MathSdkStatus math_sdk_prime_factors(
    const char *number,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_prime_factors_steps(
    const char *number,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

/*
 * Writes the quotient and the remainder of `dividend` by `divisor`,
 * polynomials in `variable`: `{"quotient": "x - 1", "remainder": "1"}` for
 * `x**2` by `x + 1`. Coefficients may be fractions, radicals or parameters;
 * a parameter that leads the divisor is taken as nonzero. The zero
 * polynomial as divisor is MATHSDK_STATUS_DIVISION_BY_ZERO. Decimals, other
 * functions, a divisor led by a sum such as `(a + 1)*x`, and a degree above
 * 64 are MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * The steps are those of long division: in each round, the next term of the
 * quotient (`divide_leading_terms`), that term times the divisor
 * (`multiply_by_divisor`) and what is left (`subtract_product`), and a last
 * `polynomial_division` with the quotient and the remainder over the divisor.
 *
 * `polynomial_division`, also in an integral and in an equation solved by
 * its rational roots, carries the whole layout in `data`: the coefficients
 * of `dividend`, `divisor` and `quotient`, highest power first, and `rounds`,
 * one object each with the `product` that is subtracted and the `rest`. Both
 * have one entry per column of the dividend, `null` where nothing is written.
 */
MATHSDK_API MathSdkStatus math_sdk_divide_polynomials(
    const char *dividend,
    const char *divisor,
    const char *variable,
    char **out_result,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API MathSdkStatus math_sdk_divide_polynomials_steps(
    const char *dividend,
    const char *divisor,
    const char *variable,
    char **out_result,
    char **out_steps,
    char **out_error
) MATHSDK_NOEXCEPT;

MATHSDK_API void math_sdk_free_string(char *value) MATHSDK_NOEXCEPT;

#ifdef __cplusplus
}
#endif

#undef MATHSDK_NOEXCEPT

#endif
