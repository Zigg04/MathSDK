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
 * `out_steps` is null, except in `math_sdk_integral_steps` for an integral
 * that diverges. A step that applies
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
 * Writes the roots as a JSON array, `["-2", "2"]`. Solves polynomial and
 * rational equations, and exponential and logarithmic equations that reduce
 * to them: `4**x - 3*2**x + 2 = 0` through `t = 2**x`, and
 * `log(x) + log(x + 3) = log(10)` through `x*(x + 3) = 10`, keeping only the
 * roots where every logarithm is defined. Other equations, such as
 * `2**x = 3**x` or `sin(x) = 0`, are MATHSDK_STATUS_NOT_IMPLEMENTED;
 * `math_sdk_solve_numeric` finds their real roots between two bounds, and
 * `math_sdk_solve_trigonometric` the general solution of `sin(x) = 0`.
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
 * Writes `{"x": "2", "y": "1"}`. A system without a unique solution, or with
 * more or fewer equations than variables, is row reduced when its
 * coefficients are rational: with infinitely many solutions each free
 * variable maps to itself (`{"x": "1 - y", "y": "y"}`), and with none it is
 * MATHSDK_STATUS_DOMAIN_ERROR. With parameters or decimals such a system is
 * MATHSDK_STATUS_NOT_IMPLEMENTED.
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
 * `"elimination"` or `"substitution"`, where
 * `math_sdk_solve_linear_system_steps` uses Cramer's rule. For two equations
 * in two variables with rational coefficients and a unique solution; any
 * other solvable system is MATHSDK_STATUS_NOT_IMPLEMENTED.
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
 * Writes the limit as `variable` approaches `target`: an expression, `oo` or
 * `-oo`. The target may be `oo` or `-oo` too. `direction` is -1 from the left,
 * 0 from both sides and 1 from the right, and is ignored at an infinity. A
 * limit that does not exist, because the two sides differ or because the
 * function keeps oscillating, is MATHSDK_STATUS_DOMAIN_ERROR. One that changes
 * with the sign of a parameter, such as `exp(a*x)` at `oo`, is
 * MATHSDK_STATUS_NOT_IMPLEMENTED.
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
 * - `cyclic_by_parts`, whose `after` has the same integral again, as
 *   `exp(x)*sin(x) - exp(x)*cos(x) - Integral(exp(x)*sin(x), x)`, and
 *   `solve_for_integral`, which solves for it.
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
 * precision, the last digit can be off. A value where only one side is
 * defined is never a root, and solutions that fill an interval, such as
 * `x = abs(x)`, are MATHSDK_STATUS_NOT_IMPLEMENTED.
 *
 * A root where the two sides touch without crossing, such as that of
 * `(x - 1)**2 = 0`, is listed once.
 *
 * Warning: the interval is sampled in 1000 steps. Three or more roots within
 * one step, a root where one side stops being defined, such as that of
 * `sqrt(x) = 0`, and one where they touch in an equation with a function such
 * as `gamma` can be missed.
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
 * Writes the real solution of `inequality`, polynomial or rational with one
 * of <, <=, > or >=, as a JSON array of intervals in increasing order:
 * `x**2 - 4 > 0` is `[{"lower": "-oo", "upper": "-2", "lower_closed": false,
 * "upper_closed": false}, {"lower": "2", "upper": "oo", "lower_closed": false,
 * "upper_closed": false}]`, `x**2 <= 0` is the single point
 * `[{"lower": "0", "upper": "0", "lower_closed": true, "upper_closed": true}]`
 * and `x**2 < 0` is `[]`. Bounds are exact, such as `sqrt(2)`, and a zero of
 * a denominator is never part of the solution. An equation, a chain such as
 * `1 < x < 3`, or a missing comparison is MATHSDK_STATUS_INVALID_ARGUMENT;
 * parameters, other functions, and bounds that are roots of a polynomial of
 * degree 3 or more without an exact real form are
 * MATHSDK_STATUS_NOT_IMPLEMENTED. The steps bring it to `p/q > 0`
 * (`move_terms`, `common_denominator`), exclude the zeros of `q`
 * (`domain_restriction`), solve `p = 0` (`related_equation`), test one value
 * in each interval between the zeros of `p` and `q` (`sign_table`, whose
 * `data.intervals` lists each interval with its `test` value and its `sign`)
 * and add the zeros of `p` that the relation allows (`include_endpoints`).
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
 * Writes the general solution of a trigonometric equation as a JSON array of
 * families, each meaning `variable = value + k*period` for every integer k,
 * with `value` in [0, period) and in increasing order: `sin(x) = 1/2` is
 * `[{"value": "(1/6)*pi", "period": "2*pi"}, {"value": "(5/6)*pi", "period": "2*pi"}]`
 * and `sin(x) = 0` is `[{"value": "0", "period": "pi"}]`. Every sin, cos and
 * tan must have the same argument `a*x + b`, with `a` rational, and the
 * equation must be polynomial or rational in one of them, such as
 * `2*cos(x)**2 - cos(x) - 1 = 0`; with both sin and cos, one of them only in
 * even powers, which are rewritten with `sin(x)**2 = 1 - cos(x)**2`.
 * `sin(x) = 2` is `[]`. Other equations, and an identity such as
 * `sin(x)**2 + cos(x)**2 = 1`, are MATHSDK_STATUS_NOT_IMPLEMENTED. The steps
 * rewrite even powers (`pythagorean_identity`), substitute `u = cos(x)`
 * (`substitution`) and solve for `u`, drop the values outside [-1, 1]
 * (`discard_roots`), write the general solution of each
 * (`general_solution`, with `data.reference_angle`), solve it for the
 * variable (`solve_for_variable`), and reduce the families to [0, period)
 * and merge them (`simplify_families`).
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
