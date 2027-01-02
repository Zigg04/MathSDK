# Changelog

All notable changes to MathSDK are documented in this file.

## [0.10.0] - 2027-01-01

### Added

- `math_sdk_solve_method_steps`: the steps of an equation of the second degree by
  `"factoring"`, `"completing_square"` or `"quadratic_formula"`. New step rules:
  `factor_pair`, `split_middle_term`, `group_terms`, `factor_difference_of_squares`,
  `solve_each_equation`, `complete_square_both_sides` and
  `perfect_square_trinomial`. Their `data` has what it takes to draw them: the pairs
  of numbers that were tried, and the rectangle of four areas.
- `math_sdk_determinant_method_steps`: the steps of a determinant by `"sarrus"`,
  `"cofactors"` or `"row_reduction"`. New step rules: `repeat_columns`,
  `falling_diagonals`, `rising_diagonals` and `subtract_diagonals`.
- `math_sdk_limit_method_steps`: the steps of an indeterminate form by
  `"factoring"`, `"conjugate"`, `"highest_power"`, `"notable_limit"` or
  `"lhopital"`. New step rule: `form_notable_limits`, from `sin(3*x)/x` to
  `(sin(3*x)/(3*x))*3`.
- `math_sdk_integral_method_steps`: the steps of an integral by `"substitution"`,
  `"by_parts"`, `"partial_fractions"` or `"expansion"`. New step rule:
  `join_constant`, when the method leads to an antiderivative that differs in a
  number.
- `compare_mpmath.py` checks the steps of a chosen method one by one.

### Fixed

- `solve` of a cubic that is a cube plus a constant gave a false answer when the
  constant was not rational: `x**3 = a` and `x**3 = sqrt(2)` had 0 as a solution,
  and `x**4 = a*x` was missing three. `x**3 = a` is now `a**(1/3)` and its two
  complex companions. Also when the 0 that makes it a cube is only seen in digits,
  as in `sqrt(3 + 2*sqrt(2)) - 1 - sqrt(2)`, and in quartics.
- `solve` of `(x - b - 1)**4 = a`, and of other quartics with sums of letters or of
  radicals as coefficients, did not end.
- `solve_inequality` with such a cubic, `x**3 > sqrt(2)`, which was not
  implemented.
- `4**x = 32*2**(-x)` is `5/3`, and no longer `log(32**(1/3))/log(2)`.
- `series` of what has no expansion in whole powers next to an inverse function,
  such as `acot(sqrt(x))` or `acsch(x)` at `0`, is `MATHSDK_STATUS_NOT_IMPLEMENTED`.
  It was `MATHSDK_STATUS_DIVISION_BY_ZERO` or `MATHSDK_STATUS_DOMAIN_ERROR`.

### Changed

- The steps of `x**3 = a` and `x**4 = a` isolate the power and take the root of
  both sides, `nth_root_both_sides`, where there was a single `solve_polynomial`.
- The roots of a quadratic join their square roots: `x*(3*x + 3) = 4` is
  `-1/2 + (1/6)*sqrt(57)`, where it was `-1/2 + (1/6)*sqrt(3)*sqrt(19)`. Also in the
  steps, and in the bounds of inequalities and domains.

## [0.9.0] - 2027-01-01

### Added

- `math_sdk_eigen` and `math_sdk_eigen_steps`: the characteristic polynomial of a
  matrix up to 8x8 with rational entries, its eigenvalues, also complex, how many
  times each one is repeated, a basis of its eigenvectors, and whether the matrix
  is diagonalizable. New step rules: `characteristic_matrix`,
  `characteristic_equation`, `use_eigenvalue` and `read_eigenvectors`.
- Gauss-Jordan elimination row by row, with `swap_rows`, `scale_row` and
  `add_row_multiple` and the rows and the factor in `data`: in the steps of a
  system with three or more variables, where there was Cramer's rule, and of one
  without a unique solution, where the whole elimination was a single
  `gauss_jordan` step, which no longer appears. Also in those of an inverse from
  3x3 on, with `join_identity` and `read_inverse`, which had none above 4x4, and of
  a determinant from 5x5 on, with `triangular_determinant`, which was a single step.
  It needs rational numbers and goes up to 10 rows.
- `math_sdk_solve_linear_system_method_steps` with `"gauss_jordan"` and `"cramer"`.
- Steps of a system without a solution, up to `inconsistent_row` (`0 = 5`), and of
  the inverse of a matrix that has none, up to `singular_matrix`. They come with
  `MATHSDK_STATUS_DOMAIN_ERROR`, as those of a divergent integral.
- `math_sdk_study` and `math_sdk_study_steps`: what a function of one variable
  does. Domain, period, symmetry, zeros, discontinuities and their kind, vertical,
  horizontal and oblique asymptotes, where it grows, its local maxima and minima,
  concavity and inflections. What is not proven is listed in `unknown`. New step
  rules: `function_domain`, `function_period`, `function_symmetry`, `y_intercept`,
  `x_intercepts`, `discontinuity`, `vertical_asymptote`, `horizontal_asymptote`,
  `oblique_asymptote`, `first_derivative`, `monotonicity`, `local_maximum`,
  `local_minimum`, `second_derivative`, `concavity` and `inflection_point`.
- `math_sdk_ode_solve` and `math_sdk_ode_solve_steps`: a separable differential
  equation as it is written, `Derivative(y, x) = x*y`, solved for `y`, with the
  constant solutions that separating loses and an optional initial condition. New
  step rules: `isolate_derivative`, `write_as_product`, `constant_solutions`,
  `remove_logarithms`, `use_initial_condition`, `substitute_constant` and
  `solve_for_function`.
- `math_sdk_series_convergence` and `math_sdk_series_convergence_steps`: whether
  a series converges, absolutely or not, the test that decides, and its sum when it
  is geometric or telescoping. New step rules: `geometric_series`, `split_series`,
  `sum_of_series`, `telescoping_series`, `nth_term_test`, `p_series`, `root_test`,
  `ratio_test`, `limit_comparison_test`, `integral_test`, `comparison_test` and
  `alternating_series_test`.
- `math_sdk_solve_trigonometric_inequality` and its `_steps`: an inequality that
  repeats, such as `sin(x) > 1/2`, as its period and the intervals of one turn.
- `solve_inequality` with exponentials, logarithms and inverse trigonometric
  functions, such as `2**x > 8` or `log(x - 1) < 2`, and mixed with trigonometric
  functions when the bounds are not infinitely many, as `x + sin(x) > 0`.
- `integral` of an exponential with a sum in the exponent, next to its derivative:
  `exp(x**2 - 2*x)*(x - 1)`.
- `limit` of what goes to 0 as slowly as `1/log(x)**(1/3)`.
- `math_sdk_implicit_derivative` and `math_sdk_implicit_derivative_steps`: the
  first or second derivative of a variable that an equation relates to another,
  `-x/y` and `-1/y**3` for `x**2 + y**2 = 1`. The steps differentiate both sides
  and solve for `Derivative(y, x)`, with the new rules
  `differentiate_both_sides`, `differentiated_sides`, `gather_derivative`,
  `substitute_derivative` and `use_equation`.
- `math_sdk_integral_numeric`: a definite integral in decimals, also when it has
  no elementary antiderivative. `exp(-x**2)` from `0` to `1` is
  `{"value":"0.746824132812","digits":12}`, and the bounds may be `oo`. The
  digits are proven with bounds of the integrand on every part of the interval.
- `math_sdk_evaluate_integrals`: the same for an expression with definite
  integrals, each one as `Integral(f, x, a, b)`. `Integral(exp(-x**2), x, 0, 1) + 1`
  is `{"value":"1.74682413281","digits":12}`, where `digits` counts what the
  errors of all the integrals add up to.
- The steps of a `limit` use the rules of a first course where they were a
  series or the only step `limit`: `lhopital_rule`, `multiply_by_conjugate`,
  `difference_of_squares`, `squeeze_bounds`, `squeeze_theorem`,
  `nonzero_over_zero`, `limit_of_each_part`, `product_as_quotient` and
  `power_as_exponential`. `indeterminate_form` can also be `oo/oo`, `0*oo`,
  `oo - oo` or `1**oo`, and `divide_by_highest_power` has the `power` in `data`.
- `evaluate` simplifies quotients of factorials: `factorial(x)/factorial(x - 2)`
  is `x*(x - 1)`, with the new step rule `expand_factorial`, and `equivalent`
  knows that they are equal.
- `docs/COVERAGE.md`: what is solved and what is not yet, by kind of problem.
- `integral` covers the root of a quadratic over a power of the variable:
  `sqrt(x**2 - 4)/x**2`, `1/(x*sqrt(x**2 + x + 1))` and
  `1/(x**2*sqrt(a**2 + x**2))` were `MATHSDK_STATUS_NOT_IMPLEMENTED`. The steps
  use the rules `reduction_formula`, `change_variable` and `u_substitution`.
- `data` in every `integration_by_parts` step: `u`, the part that is
  differentiated, and `dv`, the one that is integrated, as
  `{"u": "x", "dv": "exp(x)"}` for `x*exp(x)`.
- `integral` of the root of a quadratic with parameters: `sqrt(a**2 - x**2)`
  and `1/sqrt(x**2 + a)`. The coefficient of the square has to be a number.
- `integral` of the roots of a quotient of two linear expressions, such as
  `sqrt((1 - x)/x)`, with the root as the new variable.
- Definite `integral` of an absolute value: `abs(sin(x) - cos(x))` from `0` to
  `2*pi` is `4*sqrt(2)`. The interval is split where the inside changes sign,
  which has to be found exactly; the inside may have roots, as
  `abs(sqrt(x) - 1)`, a common factor, as `abs(x*exp(x) - exp(x))`, or sines and
  cosines of multiples of an angle, as `abs(sin(2*x) - cos(x))`. Three new step
  rules: `absolute_value_zeros`, `split_absolute_value` and `add_pieces`. The
  indefinite `abs(x)` and parameters inside, such as `abs(x - a)`, are still
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `solve_trigonometric` of equations with multiples of an angle, such as
  `sin(2*x) = cos(x)`, with a common factor or a product, such as
  `sin(x)*cos(x) = 0`, of `a*sin(x) + b*cos(x) = c`, such as
  `sin(x) + cos(x) = 1`, with tan next to sin or cos, such as
  `tan(x) = 2*sin(x)`, and of any other polynomial in sin and cos up to degree
  16, such as `2*sin(x)*cos(x) = 1/2`, `sin(x)**3 = cos(x)`,
  `sin(x) + cos(x) + sin(x)*cos(x) = 1` and `sin(2*x) - cos(x) + 1 = 0`. New
  step rules: `multiple_angle_identity`,
  `common_factor`, `zero_product`, `divide_by_cosine`,
  `isolate_sine_and_cosine`, `divide_by_amplitude`, `angle_of_coefficients`,
  `angle_sum_identity`, `tangent_identity`, `double_angle_identity`,
  `sum_and_product_identity`, `undo_substitution`, `half_angle_identity` and
  `check_half_turn`. The families of one result can now have different periods.
- `solve_trigonometric` of equations with sin, cos or tan inside a root, an
  absolute value, an exponent or a logarithm: `sqrt(sin(x)) + cos(x) = 1` is
  `2*k*pi` and `(1/2)*pi + 2*k*pi`. The solutions that raising to a power adds
  are dropped. When there is no exact way, as for `exp(sin(x)) = 2 - sin(x)`,
  the solutions are searched over one period and written as decimals. New step
  rules: `root_domain`, `isolate_root`, `raise_both_sides`,
  `remove_absolute_value`, `logarithm_both_sides`, `check_solutions` and
  `numeric_search`.
- `solve_trigonometric` of equations with sec, csc and cot, such as
  `csc(x) = 2`, with the new step rule `reciprocal_identity`.
- `solve` of equations with roots and absolute values of the variable:
  `sqrt(x + 7) = x - 5` is `9`, `x**(2/3) = 4` is `-8` and `8`, and
  `abs(x - 1) = 2*x` is `1/3`. Only the real solutions are returned, in
  increasing order, and each one is checked in the equation as it was typed.
  An equation that a whole interval solves, such as `abs(x) = x`, is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`. The steps use the rules above and the new
  ones `eliminate_root`, `reject_solution`, `always_true`,
  `decimals_to_fractions` and `write_as_decimal`.
- `solve` of more equations with exponentials and logarithms: `2**x = 3**x`,
  `2**(3*x) = 2**(3 - 2*x)`, `log(x)**2 = 1` and `(x - 3)*(2**x - 4) = 0`.
- `solve` of equations that mix functions and do not reduce to a polynomial:
  `sqrt(x) + sin(x) = 1` is `0.387286068205564`, `log(x) + x = 2` is
  `1.55714559899761` and `x**2 = 2**x` is `-0.766664695962123`, `2` and `4`.
  All the real solutions are returned: how the functions grow bounds the
  interval where they are, and the derivatives show that none is left out. When
  that cannot be shown, or there are infinitely many, as for
  `sqrt(x)*sin(x) = 0`, it is `MATHSDK_STATUS_NOT_IMPLEMENTED`. New step rule:
  `search_interval`.
- `math_sdk_solve_parametric` and `math_sdk_solve_parametric_steps` solve an
  equation with letters and give what each solution needs of them:
  `sqrt(x) = a` is `a**2` if `a >= 0`, and `a*x = b` is `b/a` if `a != 0` and
  every `x` if `a = 0` and `b = 0`. New step rules: `sign_condition`,
  `special_case` and `parameter_conditions`. They also solve:
  - Trigonometric equations, with the `period` of the solutions that repeat:
    `sin(x) = a` is `asin(a)` and `pi - asin(a)`, with the period `2*pi`, if
    `a >= -1` and `a <= 1`. New step rules: `range_condition` and
    `equal_angles`.
  - Polynomials of degree 3 that do not factor, with Cardano's formula, or with
    the cosines when there are three real solutions: `x**3 - 3*x = a`. New step
    rule: `cubic_formula`.
  - Polynomials of degree 4, with Ferrari's method when they do not factor:
    `x**4 - x = a` has two solutions if `a > (-3/8)*2**(1/3)` and one if they
    are the same. The number that they repeat has a name, and `where` in the
    result says what it is. New step rules: `resolvent_cubic` and
    `repeated_solution`.
  - The unknown next to its own exponential or logarithm, with Lambert's W:
    `x*exp(x) = a` is `lambertw(a)` if `a >= -exp(-1)`, and `lambertw(a, -1)`
    if also `a < 0`. New step rules: `isolate_logarithm`, `lambert_form` and
    `lambert_w`.

  A polynomial of degree 5 or more that does not factor, a mix without a
  formula, such as `sqrt(x) + sin(x) = a`, and a solution too long to be read
  are `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `math_sdk_evaluate_numeric` and `math_sdk_evaluate_digits` of `lambertw(z)`,
  and of `lambertw(z, -1)` for the lower branch.
- `solve` of polynomials of degree 5 to 64 in expanded form, by their rational
  roots and quadratic factors: `x**5 - x = 0` is `0`, `1`, `-1`, `I` and `-I`,
  and `x**6 - 7*x**3 - 8 = 0` and `x**5 - 32 = 0` have all their complex roots
  too. The steps are those of the factoring, with the rules `common_factor`,
  `factor`, `zero_product`, `rational_root_test` and `polynomial_division`. One
  with a factor of degree 5 or more that is not split, such as
  `(x - 1)*(x**5 - x - 1) = 0`, or two of degree 3 without rational roots, is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`. So `solve_inequality` of
  `x**5 - 3*x > 0` and `integral` of `abs(x**5 - 4*x)` from `-2` to `2` have an
  answer too.
- `solve_inequality` with roots and absolute values of the variable:
  `abs(x - 1) < 3` is from `-2` to `4`, `sqrt(x) < 2` from `0`, included, to
  `4`, and `sqrt(x**3 - x**2) >= 0` is `0` and from `1` on. They may be inside
  one another, in a denominator, or equal in a whole interval, as in
  `abs(x) >= x`. The intervals of `sign_table`
  leave out where the inequality is not real, and may be closed, as `[0, 4)`.
  New step rules: `domain_intervals` and `equality_intervals`.
- `math_sdk_solve_nonlinear_system` and `math_sdk_solve_nonlinear_system_steps`
  solve two equations in two variables that do not have to be linear:
  `x*y = 6; x + y = 5` is `x = 2, y = 3` and `x = 3, y = 2`. They may also have
  roots, absolute values, exponentials and logarithms, as
  `log(x) + log(y) = 0; x + y = 2`. All the real solutions are returned, each
  one checked in the system as it was typed. A system with no solutions is `[]`,
  and one like `x**2 - y**2 = 0; x - y = 0` is `x = y, y = y`. Other infinite
  sets, such as a circle, other letters and more than two equations are
  `MATHSDK_STATUS_NOT_IMPLEMENTED`. The steps are those of the elimination or
  the substitution and of each equation in one variable. New step rule:
  `pair_solutions`.
- `solve` of equations with letters when their solutions hold for any values of
  them: `abs(x - a) = 3` is `a - 3` and `a + 3`, and `log(x) = a` is `exp(a)`.
  Otherwise, as for `sqrt(x) = a`, it is `MATHSDK_STATUS_NOT_IMPLEMENTED` and
  the message names `math_sdk_solve_parametric`. When what a root needs is that a
  denominator, or what the equation is divided by, is not 0, the steps end with
  `parameter_conditions`: the root of `(x - 3)/(x - a) = 0` is `x = 3 if a != 3`,
  and that of `a*x = b` is `x = b/a if a != 0`. Those of `solve_linear_system`
  say it too.
- `limit` at the edge of the domain. Without a side, it is the limit from the one
  where the expression has values: `sqrt(x)` at `0` is `0` and `log(x)` is `-oo`.
  The steps start with the new rule `one_sided_domain`. It also covers `asin(x)`
  and `acosh(x)` at `1`, and `x**(1/3)` at `0`, which has both sides. `sqrt(a*x)`
  at `0` is `0` for any `a`; from one side it depends on the sign of `a`, and is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `limit` with `floor`, `ceiling` and `sign`: `floor(x)` at `2` is `1` from the
  left and `2` from the right, and `x*floor(1/x)` at `0` is `1`. With an odd root
  of a negative number: `1/x**(1/3)` at `0` is `-oo` from the left. With the
  inverse functions where they end or go to infinity: `atanh(x)` at `1` is `oo`,
  `acos(x)/sqrt(1 - x)` at `1` is `sqrt(2)`, and `acosh(x) - log(x)` at `oo` is
  `log(2)`. And with `lambertw`: at `-exp(-1)` it is `-1`.

### Changed

- The steps of a `limit` from one side say it: `Limit(1/(x - 2), x, 2, 1)`.
- A `limit` at `oo` ends in `limit_of_each_part`, with the value of each part,
  where it ended in `vanishing_terms`.
- `sample` compiles the expression once instead of substituting `x` at every
  point: 11 times faster in the median of 209 curves on a Redmi Note 11, with
  the same points. An expression with a function it does not compile, such as
  `gamma`, takes the time it did.
- `solve_numeric`, and `solve_trigonometric` when it has to search, are 13 times
  faster in the median of 243 equations on a Redmi Note 11. A root is refined
  with 4 values at 150 digits, where it took about 80. Square roots at that
  precision are no longer computed as powers, which also makes `solve` of
  equations such as `sqrt(x) + sin(x) = 1` 3 times faster.
- On Android, C++ allocations go through mimalloc `v3.7.3`. On a Redmi Note 11,
  61 exercises are 1.29 times faster on average, with the same results; the
  library grows by 0.24 MB on `arm64-v8a`.
- Results without variables write `exp(log(2))` as `2` and `log(sqrt(2)/2)` as
  `(-1/2)*log(2)`.
- `solve_trigonometric` writes as a decimal a `value` that needs the formulas
  for degree 3 or 4: `sin(x)**3 + sin(x) = 1` was an `asin` of cube roots, and
  is `0.750942130529291` and `2.3906505230605`. Those with three real roots,
  such as `8*sin(x)**3 - 6*sin(x) + 1 = 0`, were
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `solve_trigonometric` joins families evenly spaced over their period, not
  only two: `cos(2*x) = cos(x)` is `(2/3)*k*pi`.
- A solution that is a multiple of pi is written as one: `(1/8)*pi` instead of
  `atan(-1 + sqrt(2))`.
- `solve` writes `10**(2*x) = 10**(4 - 4*x)` as `2/3` instead of
  `log(10000**(1/6))/log(10)`.
- The step `solve_polynomial` lists the real roots of an inequality without the
  complex ones.
- The step `rational_root_test` also finds the roots of polynomials whose first
  or last coefficient has more than nine digits.
- `matrix_op` `inverse` of a singular matrix is `MATHSDK_STATUS_DOMAIN_ERROR`,
  because it does not exist. It was `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- The steps of `solve_linear_system` with letters in the coefficients end with
  `parameter_conditions`, which says when the solution holds: that of
  `x + a*y = 1; x - y = 2` needs `a != -1`.
- The steps that isolate a term with a negative coefficient add it to both
  sides: `x - y = 1` has `add_both_sides` with the operand `y` instead of
  `subtract_both_sides` with `-y`. This changes `solve_parametric`, `solve` with
  letters and linear systems by substitution. The results are the same.
- `solve_linear_system` and `inverse` with letters write each value as one
  fraction: `(2*a + 1)/(a + 1)` instead of `(-2*a - 1)/(-a - 1)`, and
  `d/(a*d - b*c)` instead of fractions inside fractions. The inverse of a
  rotation is its transpose.

### Fixed

- An absolute value written with bars next to something, such as `3|x|`, read
  invalid memory and could close the program. It is `MATHSDK_STATUS_PARSE_ERROR`.
- `gamma` of a half-integer from `25/2` on overflowed and had a wrong value:
  that one is `(316234143225/4096)*sqrt(pi)`. So did that of `-25/2`.
- `uppergamma(0, x)`, and that of any negative whole number, answered
  `lowergamma`, which is another function.
- `gamma(10**8)`, `zeta(100000)`, `uppergamma(-100000 - 1/2, x)` and others like
  them did not end, used up the memory or overflowed the stack. They have a limit now, and a
  whole number that does not fit where one is needed, as in `gamma(10**30)`, was
  `MATHSDK_STATUS_INTERNAL_ERROR`. Both are `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `1e-400` was read as `0`. It is `MATHSDK_STATUS_NOT_IMPLEMENTED`, as `1e400`.
- `limit` of a jump inside some longer expressions, such as
  `atan(1/x) + 2*x + 50` at `0`, had the value of one side for both.
- A definite integral with a very small value, such as that of
  `(1/10**7)/(5 + 4*cos(x))` from `0` to `2*pi`, could be `0`, and one whose domain cancels while parsing, such as `sqrt(x)**2` from `-1` to `1`,
  had a value. It is `MATHSDK_STATUS_DOMAIN_ERROR`.
- `evaluate_digits` and every check done with decimals could lose all the digits:
  `(1 + exp(-400))**exp(400)` was `1` and is `2.71828182845905`, and
  `cos(10**200)` was `1` and is `-0.246387175559267`.
  It repeats the calculation with up to 1000 digits, and answers
  `MATHSDK_STATUS_NOT_IMPLEMENTED` if that is not enough.
- `equivalent` said that two equal expressions are different when doubles
  separate them, such as `10**12*(sqrt(x**2 - 2*x + 1) - abs(x - 1))` and `0`.
- `solve_trigonometric` compared with a tolerance: `sin(x) = 1 + 1/10**20` had
  a solution.
- `ode_solve_separable` accepted `y` in `f_of_x` and `x` in `g_of_y`, and mixed up
  its constant with a `C` of the equation.
- `solve_inequality` with numbers over `1e308`, or that a double cannot tell
  apart, could leave an interval out or add one. It now compares at two precisions,
  and answers `MATHSDK_STATUS_NOT_IMPLEMENTED` with more than 100 digits.
- An inequality with a power whose exponent is an irrational number, such as
  `x**pi > 1`, crashed.
- The derivative of `sqrt(x + abs(x))` and `sqrt(x + sqrt(x**2))` was `0/0` for
  every negative `x`, where it is `0`.
- `1**(10**12)`, `I**(10**12)` and `x**(10**12)` at `1` were
  `MATHSDK_STATUS_INTERNAL_ERROR`.
- A number that a double does not hold, as in `1e-320*x = 1` or `1e400*x = 1`,
  gave `nan` or `MATHSDK_STATUS_INTERNAL_ERROR`, and `1e300*x = 1e-100` gave `0`.
  They are `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `solve_numeric` had no roots for `sin(x)**(9**9) = 1`, whose peaks are narrower
  than its samples.
- Expressions with many levels did not end in 15 seconds: the limit of 15 square
  roots one inside another, an equation with 50 fractions, or
  `sin(49*x) = sin(x)/2`.
- Decimals were computed as doubles inside `solve`, `solve_inequality` and
  `solve_trigonometric`, and whole answers were wrong: `x**2 - 0.2*x + 0.01 = 0`
  had two roots next to `0.1`, `x**3 = 0.008` had roots of about `4e-07`,
  `0.1*sin(x) + 0.2*sin(x) = 0.3` missed `(1/2)*pi`, and
  `x**2 - 0.2*x + 0.01 <= 0` was an interval and not one point. They are now
  solved as fractions, and only the result is written as decimals. `2**x = 0.5`
  is `-1.0` and not `-0.693147180559945/log(2)`, and `sin(0.5*x) = 1` and
  `x**3 > 0.008` are solved. The steps start with `decimals_to_fractions` and end
  with `write_as_decimal`, except in a linear equation.
- Decimals were added as doubles in every operation: `0.1 + 0.2 - 0.3` was
  `5.55111512312578e-17`, `100.1 - 100` was `0.0999999999999943`,
  `floor((0.1 + 0.7)*10)` was `7`, `1/(0.1 + 0.2 - 0.3)` was `1.8e+16` and
  `equivalent` did not know that `0.1*x + 0.2*x` is `0.3*x`. Sums, products,
  quotients and whole powers are now those of the fractions that were typed, and
  a difference that is 0 is `0`: `1/(x - 3)` at `3.0` is
  `MATHSDK_STATUS_DIVISION_BY_ZERO`, as at `3`.
- `limit` said that some limits do not exist when they do: `acosh(x)`, `asec(x)`
  and `floor(x)/x` at `oo` were `MATHSDK_STATUS_DOMAIN_ERROR`, and are `oo`,
  `(1/2)*pi` and `1`.
- `acot` of a negative number had two values: `acot(-1)` was `(3/4)*pi` and
  `acot(-1.0)` was `-0.785398163397448`. It now goes from `0` to `pi` everywhere,
  as `pi/2 - atan(x)` does. `solve_numeric` did not find the root of
  `acot(x) = 2`, `equivalent` said that `acot(x)` and `pi/2 - atan(x)` are
  different, and `acot(-oo)` was `0` and is `pi`.
- `limit` had a value where the expression has none: `sqrt(x)/sqrt(x)` at `-1`,
  or at `0` from the left, was `1`. It is `MATHSDK_STATUS_DOMAIN_ERROR`.
- A number with a zero in front was read in base 8: `010 + 1` was `9` and is
  `11`.
- A negative decimal took the complex root where a whole number takes the real
  one: `(-8.0)**(1/3)` was `1.0 + 1.73205080756888*I` and is `-2.0`, as `(-8)**(1/3)`
  is `-2`. `0.2` as an exponent is `1/5` everywhere: `x**0.2` at `-32` is `-2.0`,
  and `sample`, `solve_numeric` and definite integrals reach it too.
  `sqrt(-4.0)` is `2.0*I`, without `1.22e-16` in front, and `(-3)**2.0` is `9.0`.
- Decimals with fewer right digits than written: the small root of
  `x**2 - 1000000.5*x + 1 = 0` was `1.00000761449337e-06`, and it is
  `9.9999950000125e-07`.
- Large whole numbers overflowed where `long` has 32 bits, as in Windows and
  32-bit Android: `x**2 > 10**20` was `[]` and `sin(x + 10**11) = 0` had wrong
  values.
- `solve_inequality` took for a real term one whose coefficient is 0 without
  being written as one: `sqrt(18)*x < 3*sqrt(2)*x` was `x > 0`, and it has no
  solution. With one in a denominator the bounds were `zoo`.
- `series` lost terms of an expression that divides by the variable:
  `cos(x)/x**2` to order 1 had no `-1/2`, and `1/sin(x)` had `(1/36)*x**3` where
  it is `(7/360)*x**3`. Now the result is compared with the expression next to
  the point, and what cannot be confirmed is `MATHSDK_STATUS_NOT_IMPLEMENTED`:
  `sin(1/x)`, which has no expansion, `sqrt(x**2 + x**3)`, which is different on
  each side, and also `gamma(x)` and `erf(x)/x`.
- `series` of a root that has no expansion, such as `sqrt(x)/sqrt(x**2)` at `0`,
  could be `MATHSDK_STATUS_DIVISION_BY_ZERO`. It is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `series_steps` did not end with nested roots, such as
  `sqrt(sqrt(x + 5) + sqrt(x))` around `1` to order 5.
- `solve_numeric` missed the roots at the edge of the domain and next to an edge
  or a pole: `sqrt(3*x - 1) = 0` was `[]`, `log(x) = 3*x - 5` did not have
  `0.00687843098855439`, and `1/(3*x - 1) = 5000` did not have `0.3334`.
- A whole number of more than 308 digits next to a decimal closed the program:
  `0.5*x` at `7**502`, or a system with both. It is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- A result with a division by zero inside was written with `zoo`: `E*(1/x)` at
  `0` was `zoo*E` and is `MATHSDK_STATUS_DIVISION_BY_ZERO`.
- `substitute` gave the wrong root of a negative number when SymEngine rewrote
  the expression: `sqrt(1/x)` at `-1` was `-I` and is `I`.
- `equivalent` was `MATHSDK_STATUS_INTERNAL_ERROR` with an exponential in a
  denominator, such as `1/(exp(x) + 1)`. It is `MATHSDK_STATUS_NOT_IMPLEMENTED`.
  With a root as a factor there, such as `x**2/x**(3/2)` against `sqrt(x)`, it
  now answers.
- `solve_numeric` and `solve_trigonometric` returned solutions where a root or a
  logarithm that cancels is not defined: `x + log(x) - log(x) = -1` was `-1.0`
  and `sin(x) + log(sin(x)) - log(sin(x)) = -1/2` was `(7/6)*pi + 2*k*pi`. Both
  are `[]`. They, and `solve`, did the same with `tan`, `sec`, `cot`, `csc`,
  `log(a, b)`, `gamma`, `loggamma`, `lambertw` and powers such as `x**pi`:
  `x + tan(x) - tan(x) = pi/2` has no solution. So did `solve_linear_system`,
  where `x**2/x + y = 2; x - y = -2` was `x = 0, y = 2` and is
  `MATHSDK_STATUS_DOMAIN_ERROR`.
- Every function that solves took for a solution one where a function that is not
  known cancels: `x + f(x) - f(x) = 1` was `1`. It is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`, because `f(1)` may not exist.
- A text with a number next to a variable lost its denominators, roots and
  logarithms: `2x**2/x = 0` was `0` and `sqrt(2x)**2 = -4` was `-2`. Neither has
  a solution, as with `2*x`.
- `solve_numeric` and `solve_trigonometric` answered `[]` when they could not
  calculate a function: `lambertw(x) = 1` is `2.71828182845905` and
  `lambertw(sin(x)) = 0` is `k*pi`. `sample` draws `lambertw` too. A function
  with no numeric values, such as `zeta` or `factorial`, is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `solve_numeric` listed as a root a pole next to one, such as `-63*pi/2` for
  `tan(x) = x` from `-100` to `100`, and a jump, such as `pi/2` for
  `atan(sec(x)) = x`. It also left out some where one side jumps: `floor(x) = x`
  from `-3` to `3` did not have `2`.
- `evaluate_digits` answered `0` for a value too small to be told from it, such
  as `tanh(1000) - 1`. It is `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `solve_inequality` left out what a root or a logarithm needs when it cancels:
  `sqrt(x)**2 < 4` had negative numbers in its solution.
- A power of numbers of more than 100000 digits, such as `9**(9**9)`, did not
  end. It is `MATHSDK_STATUS_NOT_IMPLEMENTED` at once in every function that
  reads an expression, and when `substitute` makes it. `9**99999`, `x**(9**9)`,
  `1**(9**9)` and `(-1)**(10**12)` work as before. The same for one that appears
  on the way, as in `2**x*2**(10**9 - x)` or the `limit` and the `series` of
  `x**(9**9)` at `2`, and for a power of a sum with too many terms, as in
  `(x + 1)**100000 = 1`. `solve_inequality` of `x**(9**9) > 1` was
  `MATHSDK_STATUS_INTERNAL_ERROR`.
- An expression nested thousands of times, such as 3000 sines one inside another,
  or a sum of thousands of terms overflowed the stack and closed the program.
  More than 100 levels, or 1000 operations in a row, is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- Some equations of degree 4 whose roots are nested radicals, such as
  `x**4 + x + 1 = 0`, had only one step, `solve`.
- `integral` no longer rejects an integrand that is only real on a short
  interval, such as `1/sqrt(-x**2 + 5*x - 6)`, which is `asin(2*x - 5) + C`,
  nor its value between the roots of the quadratic.
- `solve_trigonometric` answered `[]` when a root was 1 or -1 only after
  simplifying it: `sqrt(8)*sin(x) = 2*sqrt(2)` is `(1/2)*pi + 2*k*pi`.
- An equation with the same term on both sides, such as `x**2 + x = x**2 + 3` or
  `1 - x = (1 - x/2)**2`, had only one step, `solve`. The first steps now cancel
  that term.
- `solve` returned roots that zero a denominator cancelled while parsing when
  the equation had exponentials or logarithms: `x*(2**x - 1)/x = 0` and
  `(x + 1)*log(x + 2)/(x + 1) = 0` have no solution. The same for the domain of
  a cancelled root or logarithm: `sqrt(x)**2 = -4` was `-4`.
- `solve` returned roots that zero a denominator when the equation has letters:
  `(x**3 - a*x**2)/x = 0` is `a`, and it was `a/2 - sqrt(a**2)/2` and
  `a/2 + sqrt(a**2)/2`, which are 0 and `a`. The root of a square is now taken
  out, so `x**2 - (a + 1)*x + a = 0` is `1` and `a`, and `x**3 - a**3 = 0` starts
  with `a`. When it cannot be told whether a root is one, as in
  `(x**2 - (sqrt(a) + 1)*x + sqrt(a))/(x - 1) = 0`, it is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`; `solve_parametric` gives the conditions.
- `solve` and `solve_trigonometric` took for a real term one whose coefficient
  is 0 without being written as one: `sqrt(8)*x = 2*sqrt(2)*x + 1` divided by 0
  and `4**x = 2**(2*x + 1)` was `MATHSDK_STATUS_NOT_IMPLEMENTED`. Neither has a
  solution.
- `solve` answered `[]` when a logarithm needed a number too small for a
  double: `log(x) = -800` is `exp(-800)`.
- `solve_trigonometric` of an equation where a sine or a cosine cancels, such as
  `1 + cos(x) = cos(x) + sin(x)`, was `MATHSDK_STATUS_DOMAIN_ERROR`.
- An odd root of a negative constant that is not a number, such as
  `(1 - sqrt(3))**(1/3)`, was taken as complex. It is the real root, as that of
  `-8` already was.
- `derivative` returned `Derivative(abs(x), x)` for `abs(x)`. It is `abs(x)/x`,
  for real values, with the new step rule `absolute_value_rule`, and
  `x*abs(x)` is `2*abs(x)`. Functions without a derivative here, such as
  `floor(x)` and `factorial(x)`, are `MATHSDK_STATUS_NOT_IMPLEMENTED`; an
  unknown `f(x)` is still `Derivative(f(x), x)`.
- `limit` and `series` overflowed the stack and closed the program with
  `1/factorial(n)`, `f(x)`, `max(a, b)*x`, `abs(a*b)*x` or `gamma(2*a)*x`. They
  are `MATHSDK_STATUS_NOT_IMPLEMENTED`, and so is the `series` of `floor(x)` and
  `sign(x)`, which had derivatives left to do.

## [0.8.0] - 2026-12-25

### Added

- `math_sdk_divide_polynomials` and `math_sdk_divide_polynomials_steps`: the
  quotient and the remainder of two polynomials, with the steps of the long
  division. `x**2` by `x + 1` is `{"quotient":"x - 1","remainder":"1"}`.
- `data` in every `polynomial_division` step, also in `solve`: the
  coefficients of the dividend, the divisor and the quotient, and the product
  and the rest of each round.
- `integral` takes `oo` and `-oo` as bounds, and bounds where the integrand
  is undefined: `exp(-x)` from `0` to `oo` is `1` and `log(x)` from `0` to
  `1` is `-1`. The rules `limit_at_upper_bound` and `limit_at_lower_bound`
  show the limit, and carry it in `data`.
- `math_sdk_integral_steps` explains an integral that diverges: it returns
  `MATHSDK_STATUS_DOMAIN_ERROR`, as `math_sdk_integral` does, and also writes
  `out_steps`. The new rules are `singular_point`, `limit_at_singular_point`
  and `integral_diverges`, with the point in `data`. An integrand that is not
  real on part of the interval has the same status and no steps.
- `integral` divides polynomials, splits fractions and multiplies out:
  `x**2/(x + 1)`, `(x + 1)/(x**2 + 1)` and `x*(x + 1)` were
  `MATHSDK_STATUS_NOT_IMPLEMENTED`. The new rules in its steps are
  `polynomial_division`, `split_fraction` and `expand`.
- `integral` does partial fractions, over the rationals and with the roots of
  a quadratic: `1/(x*(x + 1))`, `1/(x**2 - 2)` and
  `(x + 3)/(x**2 + 2*x + 5)**2`. The rules are `factor_denominator`,
  `partial_fractions_form`, `clear_denominators`, `find_coefficients`,
  `partial_fractions`, `complete_square`, `cancel_common_factor` and
  `reduction_formula`.
- `integral` integrates by parts the products and powers of logarithms and
  inverse functions: `log(x)/x**2`, `log(x)**2`, `atan(x)` and `x*asin(x)`.
  An integral that comes back, such as the one of `exp(x)*sin(x)`, has the
  rules `cyclic_by_parts` and `solve_for_integral`.
- `integral` covers products and powers of the six trigonometric functions,
  the hyperbolic functions, a polynomial times a power of the root of a
  quadratic, such as `sqrt(4 - x**2)`, and the changes of variable to a power,
  a root, an exponential, a logarithm or the tangent of half the angle. The
  rules are `power_reduction`, `pythagorean_identity`, `product_to_sum`,
  `exponential_form`, `hyperbolic_rule` and `inverse_hyperbolic_rule`.
- `change_variable` in the steps of `integral`: `u = 6*x + 1` and the integral
  in `u`, followed by its steps, for a change that takes more than one.
- `limit` of the hyperbolic functions at `oo` and `-oo`: `tanh(x)` at `oo` is
  `1`.
- `limit` compares how fast each part grows where a series does not exist:
  `log(x)/x`, `(1 + 1/x)**x` and `atan(x)` at `oo`, or `x*log(x)` at `0`
  from the right. A function that keeps oscillating, such as `sin(x)` at
  `oo`, is `MATHSDK_STATUS_DOMAIN_ERROR`.

### Changed

- The antiderivative of `x/(x + 1)` is `x - log(abs(x + 1)) + C`, by
  polynomial division. It was written with one more constant.
- An absolute value is written with its first term positive: `abs(x - 1)`,
  where it was `abs(-x + 1)`.
- `integral` drops the absolute value of a logarithm whose argument is always
  positive, as in `log(1 + exp(x))`.
- `integral` of `cos(x)/sin(x)` across `0` is `MATHSDK_STATUS_DOMAIN_ERROR`,
  because it diverges. It was `MATHSDK_STATUS_NOT_IMPLEMENTED`, like the other
  quotients by a sine or a cosine.
- A definite integral without a known antiderivative is
  `MATHSDK_STATUS_DOMAIN_ERROR` when it has a pole or is not real between its
  bounds: `exp(x)/x` from `-1` to `1`. It was `MATHSDK_STATUS_NOT_IMPLEMENTED`.

### Fixed

- `limit`, `series` and `integral` no longer end the process with a stack
  overflow when an absolute value has an irrational value at the point:
  `abs(x + pi)` at `2`.
- `solve_inequality` no longer takes the square root of a negative number,
  such as `sqrt(1/2 - sqrt(5)/2)`, for a real root. `x**4 - x**2 - 1 > 0`
  ended the process, and others of the kind had a wrong solution.
- `solve_inequality` is `MATHSDK_STATUS_NOT_IMPLEMENTED` for quartics whose
  real roots are only known through complex radicals, such as
  `x**4 - x**3 + 5*x**2 + 3*x - 3 <= 0`. Some of them came out as every
  number or none.

## [0.7.1] - 2026-12-24

### Fixed

- The Android libraries are aligned to 16 KB pages, which Google Play requires
  of 64-bit apps. Earlier releases were aligned to 4 KB.

## [0.7.0] - 2026-12-23

### Added

- `math_sdk_sample`: the points of a curve between two bounds, in stretches
  ready to be joined with straight lines. It breaks the curve where it does
  not exist and at asymptotes and jumps, and adds points where it bends:
  `1/x` between `-1` and `1` has two stretches, and `sqrt(x)` between `-4`
  and `4` one that starts at `[0, 0]`.
- `data.columns` in the `add` and `subtract` steps of decimals, with
  `data.decimals`, the number of columns right of the point, and of
  differences with a negative result, with `data.swapped`: `12 - 30` carries
  the columns of `30 - 12`. A sum the engine rounds to 15 digits has none.
  The C header documents `data.columns`.

### Fixed

- `math_sdk_solve_numeric` finds the roots where the two sides touch without
  crossing, such as `1` in `(x - 1)**2 = 0` and `pi/2` in `sin(x) = 1`, and
  two roots within one step of the search. They were missing from the list.
- `math_sdk_substitute` and `math_sdk_evaluate` return
  `MATHSDK_STATUS_NOT_IMPLEMENTED` when a decimal gives an infinite double,
  such as `1/(x - 3)` at `3.0`, instead of `MATHSDK_STATUS_OK` with `inf.0`,
  which `math_sdk_evaluate_numeric` rejected with
  `MATHSDK_STATUS_PARSE_ERROR`.

## [0.6.0] - 2026-12-23

### Added

- `context` in the arithmetic steps of `math_sdk_evaluate_steps` and
  `math_sdk_substitute_steps`: the whole expression before and after the step
  and the range that changed in each. The `3 + 4` of `2*(3 + 4) - 5` is
  `[2, 9)` there and becomes the `[2, 3)` of `2*7 - 5`. Each context starts
  with the text the previous one ended with.

- `math_sdk_solve_linear_system_method_steps`: the steps of a system by
  `elimination` or `substitution`, as a student writes them, for two
  equations in two variables with rational coefficients and a unique
  solution. `2*x + y = 5; x - y = 1` adds up to `3*x = 6`.
  `math_sdk_solve_linear_system_steps` still traces Cramer's rule.

### Fixed

- The `multiply` step keeps the parentheses of a fraction on its right:
  `2*(6/4)` goes on as `2*(3/2)`, not `2*3/2`.
- `math_sdk_limit` answers at a symbolic target: `sin(x)/x` at `a` is
  `sin(a)/a`, where every such limit without a cancellation was
  `MATHSDK_STATUS_INTERNAL_ERROR`. Its trace is a `direct_substitution`. A
  target that contains the variable of the limit is
  `MATHSDK_STATUS_INVALID_ARGUMENT`.
- `math_sdk_evaluate_numeric` returns `MATHSDK_STATUS_NOT_IMPLEMENTED` for a
  value too large for a `double`, such as `2**100000`, instead of
  `MATHSDK_STATUS_OK` with infinity.
- `math_sdk_solve` returns `MATHSDK_STATUS_NOT_IMPLEMENTED` for an equation
  in other variables, such as `y**2 = 9` solved for `x`, instead of `[]` with
  a `contradiction` step: whether it holds depends on `y`.

## [0.5.0] - 2026-12-22

### Added

- `math_sdk_solve_numeric`: the real roots of any equation between two
  bounds, as decimals, where `math_sdk_solve` has no exact roots:
  `cos(x) = x` between `0` and `1` is `["0.739085133215161"]`, and
  `x**5 - x - 1 = 0` is `["1.16730397826142"]`. It samples the interval in
  1000 steps, bisects each sign change, and refines the root at 150 digits so
  that the 15 written are right even where doubles are only noise, such as
  `x - sin(x) = 0` at `0`. A sign change across a pole or a jump, such as
  `tan(x)` at `pi/2`, and a root that zeroes a denominator are not roots.
  Solutions that fill an interval are `MATHSDK_STATUS_NOT_IMPLEMENTED`. A root
  where the two sides touch without crossing, such as that of
  `(x - 1)**2 = 0`, is not found.
- `math_sdk_solve_inequality` and `math_sdk_solve_inequality_steps`: the
  real solution of a polynomial or rational inequality with `<`, `<=`, `>` or
  `>=`, as a JSON array of intervals with exact bounds: `x**2 - 4 > 0` is
  `[{"lower":"-oo","upper":"-2","lower_closed":false,"upper_closed":false},{"lower":"2","upper":"oo","lower_closed":false,"upper_closed":false}]`,
  `(x - 1)/(x + 2) <= 0` is `(-2, 1]` and `x**2 <= 0` is the single point
  `[0, 0]`. The sign is tested between consecutive critical points, so a
  root of even multiplicity, such as `-1` in `x**2 + 2*x + 1 > 0`, splits
  the solution instead of being missed. A zero of a denominator, including
  one cancelled while parsing, is never part of the solution. Parameters,
  other functions, and bounds known only through complex radicals are
  `MATHSDK_STATUS_NOT_IMPLEMENTED`. The steps exclude the zeros of the
  denominator (`domain_restriction`), solve the related equation
  (`related_equation`), build the sign table with one test value per
  interval (`sign_table`, the table in `data.intervals`) and add the
  endpoints the relation allows (`include_endpoints`), as
  `(-oo, -1] U [3, oo)`.
- `math_sdk_solve_trigonometric` and `math_sdk_solve_trigonometric_steps`:
  the general solution of an equation in
  `sin`, `cos` or `tan` of one argument `a*x + b`, as families
  `x = value + k*period`: `sin(x) = 1/2` is
  `[{"value":"(1/6)*pi","period":"2*pi"},{"value":"(5/6)*pi","period":"2*pi"}]`
  and `sin(x) = 0` is `[{"value":"0","period":"pi"}]`, families half a period
  apart merged. The equation may be polynomial in the function, such as
  `2*cos(x)**2 - cos(x) - 1 = 0`, and mix `sin` and `cos` when one of them
  appears only in even powers, rewritten with
  `sin(x)**2 = 1 - cos(x)**2`. It does not use SymEngine's `solve_trig`,
  which returns `sin(x) = 1/2` with wrong solutions. A zero of a denominator,
  including one cancelled while parsing, is excluded. The steps apply the
  Pythagorean identity (`pythagorean_identity`), substitute `u = cos(x)` and
  solve for `u`, write each general solution as
  `x = (1/3)*pi + 2*k*pi, x = (-1/3)*pi + 2*k*pi` (`general_solution`, with
  `data.reference_angle`), solve for the variable when the argument is not
  `x` (`solve_for_variable`), and reduce and merge the families
  (`simplify_families`), as `x = 2*k*pi, x = pi + 2*k*pi` into `x = k*pi`.
- `math_sdk_evaluate_digits`: the value of an expression to 1 to 100
  significant digits, with Boost.Multiprecision instead of MPFR: `pi` to 32
  digits is `3.1415926535897932384626433832795`. It is computed at 120 and
  150 digits and written only when both agree, so a difference that cancels
  to 0 without being simplified is `MATHSDK_STATUS_NOT_IMPLEMENTED` instead of
  noise. A decimal such as `0.1` is also `MATHSDK_STATUS_NOT_IMPLEMENTED`: it
  is already rounded, so write `1/10`. It adds about 285 KB to the Windows
  library.
- `math_sdk_prime_factors` and `math_sdk_prime_factors_steps`: the prime
  factorization of an integer from 1 to 10**12, as
  `[{"prime":"2","exponent":3},{"prime":"3","exponent":2},{"prime":"5","exponent":1}]`
  for `360`. The steps divide by one prime at a time (`divide_by_prime`)
  and end with `prime_factorization`, `360` → `2**3*3**2*5`. It factors by
  trial division instead of with SymEngine's `prime_factor_multiplicities`,
  which fills a process-wide prime sieve without a lock.
- `factorial(n)`, `binomial(n, k)`, `gcd(a, b, ...)` and `lcm(a, b, ...)` are
  computed in every function once their arguments are integers, typed or
  substituted: `gcd(12, 18)` is `6` and `factorial(x)` at `5` is `120`. They
  were undefined functions, so `factorial(5)` stayed `factorial(5)`.
  `factorial` and `binomial` take `n` up to `1000`; a negative argument is
  `MATHSDK_STATUS_DOMAIN_ERROR`, a larger `n`
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.

### Changed

- `math_sdk_solve_linear_system` solves a system with rational coefficients
  that has no unique solution, or more or fewer equations than variables, by
  Gauss-Jordan elimination. With infinitely many solutions each free
  variable maps to itself: `x + y = 1` for `x,y` is
  `{"x":"-y + 1","y":"y"}`. Such a system was
  `MATHSDK_STATUS_NOT_IMPLEMENTED`, or `MATHSDK_STATUS_INVALID_ARGUMENT` when
  the counts differed. An inconsistent system, `x + y = 1; x + y = 2`, is now
  `MATHSDK_STATUS_DOMAIN_ERROR`. With parameters or decimals it is still
  `MATHSDK_STATUS_NOT_IMPLEMENTED`: a pivot such as `a` could be `0`. Its
  steps are `augmented_matrix`, `gauss_jordan` and `read_solution`, which
  lists the free variables in `data.free_variables`. A system with a unique
  solution keeps Cramer's rule.

- `math_sdk_solve` solves exponential and logarithmic equations that reduce
  to polynomial or rational ones, with exact roots: `4**x - 3*2**x + 2 = 0`
  is `["0","1"]` through `t = 2**x`, `2**x = 3` is `["log(3)/log(2)"]`, and
  `log(x) + log(x + 3) = log(10)` is `["2"]`, without the `-5` at which
  `log(x)` is undefined. They were `MATHSDK_STATUS_NOT_IMPLEMENTED`. The
  steps substitute (`substitution`, with the power in `operand`), solve for
  `t` and equate the exponents (`equate_exponents`); for logarithms they
  state the domain (`domain_restriction`), remove the logarithms
  (`remove_logarithms`) and drop the roots outside the domain
  (`discard_roots`). Powers of different bases, such as `2**x = 3**x`, and an
  equation that every value solves are still
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.

- `math_sdk_equivalent` recognizes trigonometric and hyperbolic identities:
  `sin(x)**2 + cos(x)**2` against `1`, `sin(2*x)` against
  `2*sin(x)*cos(x)`, `sin(x + y)` against
  `sin(x)*cos(y) + cos(x)*sin(y)` and `cosh(x)**2 - sinh(x)**2` against `1`
  are equivalent. They were `MATHSDK_STATUS_NOT_IMPLEMENTED`. The
  difference is rewritten with complex exponentials and must expand to
  exactly `0`, so a pair that is not an identity is never reported as
  equivalent. `tan(x)` against `sin(x)/cos(x)` is still
  `MATHSDK_STATUS_NOT_IMPLEMENTED`: the zeros of `cos(x)`, where only one
  of them is defined, are not a finite list.

## [0.4.2] - 2026-12-20

### Fixed

- `math_sdk_solve_steps` left the float `1.0` in front of the variable after
  dividing by a decimal coefficient: `0.5*x + 2 = 7` ended in
  `1.0*x = 10.0`, and `1.5*x = 0.5*x + 2` also divided both sides by `1.0`.
  The last step is now `x = 10.0`, the extra division is gone, and
  `0.5*x**2 = 8` takes its square root from `x**2 = 16.0`. The roots are
  unchanged. Steps print a `1.0` coefficient the way they print `1`.
- An unexpected native failure (a `std::exception` that is not a SymEngine
  error) was reported as `MATHSDK_STATUS_NOT_IMPLEMENTED`, so a bug looked
  like an unsupported input. It is now `MATHSDK_STATUS_INTERNAL_ERROR`, as
  the header documents.
- `math_sdk_evaluate_numeric` of an expression with free symbols, such as
  `x + 1`, is still `MATHSDK_STATUS_NOT_IMPLEMENTED`, now with the message
  `Expression has free symbols`. A SymEngine error it raises keeps its own
  status instead of becoming `MATHSDK_STATUS_NOT_IMPLEMENTED`.

## [0.4.1] - 2026-12-19

### Changed

- `math_sdk_integral` writes the antiderivative of `1/u` as `log(abs(u))`,
  valid on both sides of the zero of `u`: `1/x` is `log(abs(x)) + C`,
  `tan(x)` is `-log(abs(cos(x))) + C`, and `math_sdk_ode_solve_separable`
  of `x*y` is `log(abs(y)) = (1/2)*x**2 + C`. `abs` is left out when `u` is
  a polynomial in even powers of `x` with positive coefficients:
  `x/(x**2 + 1)` is `(1/2)*log(x**2 + 1) + C`. `log(abs(u))` with `u`
  linear can be integrated too.
- `math_sdk_integral` accepts bounds in either order and equal bounds:
  `x**2` from `1` to `0` is `-1/3`, and from `1` to `1` is `0`. It was
  `MATHSDK_STATUS_INVALID_ARGUMENT`.
- A definite integral that does not exist is now
  `MATHSDK_STATUS_DOMAIN_ERROR`: when the integrand has a pole in the
  interval or at a bound (a zero of a polynomial denominator, or of `tan`,
  `sec`, `csc` or `cot` with a linear argument), so `1/x` from `0` to `1`,
  which was `MATHSDK_STATUS_NOT_IMPLEMENTED`; or when it is not real on part
  of the interval. A bound that is not finite, a domain that depends on a
  parameter, and a value that numerical integration does not confirm are
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `abs` of a constant whose sign is known is resolved: `abs(-pi)` is `pi`,
  `log(abs(x))` at `-E` is `1`, and the integral of `tan(x)` from `0` to `1`
  is `-log(cos(1))`.

### Fixed

- `math_sdk_solve_linear_system` solved a system that is not linear as if it
  were: `sin(x) + y = 1; x - y = 0` returned `x = -(-1 + sin(x))`, and
  `x*y = 1` was `MATHSDK_STATUS_INTERNAL_ERROR`. An equation that is not
  linear in the variables is now `MATHSDK_STATUS_NOT_IMPLEMENTED`. Symbols
  that are not variables are still accepted as parameters.
- A determinant that is zero only after expanding, such as that of
  `[[1 + sqrt(2), 1], [3 + 2*sqrt(2), 1 + sqrt(2)]]`, was taken as nonzero:
  `math_sdk_matrix_op` returned an inverse of that singular matrix,
  `math_sdk_solve_linear_system` a solution of a system without one, and
  `determinant` the unreduced `-(3 + 2*sqrt(2)) + (1 + sqrt(2))**2`. Such a
  matrix is now singular, and its determinant is `0`.
- `math_sdk_series` dropped the terms with negative powers of a Laurent
  series: `1/x + x` was `x + O(x**3)`. It now writes them first:
  `x**(-1) + x + O(x**3)`.
- `math_sdk_limit` read a pole of order higher than 6 as its next term:
  `1/x**8 + 1` at `0` was found to tend to `1` and then rejected as
  unconfirmed. It now tends to `oo`, and the `series_expansion` step shows
  the `h**(-8)` term.
- A two-sided limit that tends to `oo` on one side and `-oo` on the other,
  such as `1/x` at `0`, is now `MATHSDK_STATUS_DOMAIN_ERROR`, since the limit
  does not exist, instead of `MATHSDK_STATUS_NOT_IMPLEMENTED`. A leading
  term whose sign depends on a parameter, as in `a/x`, is
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `math_sdk_evaluate_numeric` returned `MATHSDK_STATUS_OK` with `NaN` for an
  expression without a real value, such as `asin(2)`. It is now
  `MATHSDK_STATUS_NOT_IMPLEMENTED`, like `sqrt(-4)` and `log(-1)`.
- `math_sdk_integral` with a bound that is not a number, such as `a`, was
  `MATHSDK_STATUS_INTERNAL_ERROR`. It is now
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- An odd root of a negative number was the real root only when typed:
  `math_sdk_evaluate` of `(-8)**(1/3)` was `-2`, but
  `math_sdk_substitute` of `x**(1/3)` at `-8` was `2*(-1)**(1/3)`, and the
  integral of `x**(1/3)` from `-8` to `0` was `12*(-1)**(1/3)`. Substituting
  a value and evaluating an integral at its bounds now take the real root
  too (`-2` and `-12`), and so do the numeric checks behind
  `math_sdk_limit`, `math_sdk_integral` and `math_sdk_equivalent`. An even
  root stays complex: `sqrt(-4)` is `2*I`.
- SymEngine cancels while parsing, so `math_sdk_solve` solved `x**2/x = 0`
  as `x = 0` and returned `["0"]`, where the equation is undefined, and
  `math_sdk_equivalent` found no value where `(x*(x + 1))/x` and `x + 1`
  differ. Both now also read the denominators of the typed text: the
  equation has no solution, its trace adds `x != 0` and discards `x = 0`,
  and the expressions differ at `0`. A text with an implicit product such
  as `2x` keeps only the denominators left after parsing.
- `math_sdk_integral` returned wrong definite integrals over an interval
  where the integrand has a pole or is not real: `tan(x)` from `0` to `2`
  was `-log(-cos(2))` across the pole at `pi/2`, `sqrt(x)` from `-1` to `1`
  was `2/3 + 2/3*I`, and `log(x + 1)` from `-1` to `1` was
  `nan + 2*log(2)`. These are now `MATHSDK_STATUS_DOMAIN_ERROR`, or
  `MATHSDK_STATUS_NOT_IMPLEMENTED` when the value cannot be confirmed, and
  every definite integral is checked against numerical integration
  (Boost.Math `tanh_sinh`, with Gauss-Kronrod for oscillating integrands).
- A definite integral whose denominator is not a polynomial, such as
  `1/(x*log(x))` from `2` to `3` or `1/sqrt(1 - x)` from `0` to `1`, was
  `MATHSDK_STATUS_INTERNAL_ERROR`. It is now computed, and so is an
  integrable singularity inside the interval: `x**(-2/3)` from `-1` to `1`
  is `6`.
- `math_sdk_integral` of `x**2/(x + 1)`, `x*log(x + 1)` and similar crashed
  the process with a stack overflow: integration by parts kept leading back
  to the same integral. It is now `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- A definite integral of `1/x` over negative values went through complex
  logarithms: from `-2` to `-1` it was `-(log(2) + I*pi) + I*pi`. It is now
  `-log(2)`.

## [0.4.0] - 2026-12-19

### Added

- `math_sdk_equivalent`: compares two expressions in a variable and writes
  `{"equivalent": bool, "differ_at": [...]}`. `equivalent` means they take
  the same value wherever both are defined; `differ_at` lists the values
  where only one is defined, so `(x**2 - 1)/(x - 1)` against `x + 1` is
  equivalent but differs at `1`. Equivalence is proved symbolically and a
  difference is confirmed numerically, so an identity SymEngine cannot apply
  (`sin(x)**2 + cos(x)**2` against `1`) is `MATHSDK_STATUS_NOT_IMPLEMENTED`,
  never a wrong "different". Only denominators restrict the domain.
- `docs/SYNTAX.md`: the syntax of expressions, results and step strings, and
  the parser's pitfalls (`x(x+1)` is a function call, unknown names such as
  `sen(x)` are accepted as undefined functions).
- `math_sdk_solve_steps` checks each real root at the end of the trace
  with a `verify_solution` step: it substitutes the root into the equation
  and shows both sides agree (`2*4 + 3 = 11` → `11 = 11`). Complex roots
  are not checked, and an equation that is already solved (`x = 5`) keeps
  its single `identity` step.
- `math_sdk_solve_steps` starts an equation with `x` in a denominator with a
  `domain_restriction` step listing the values that make a denominator zero,
  in increasing order (`x/(x - 2) = 3` → `x != 2`). Steps can now contain
  `lhs != rhs`.

### Changed

- Results and steps write polynomials the way they are written by hand:
  highest power first, constant last. `12*x + 3*x - 4` evaluates to
  `15*x - 4` instead of `-4 + 15*x`, and `math_sdk_integral` of `2*x + 3`
  is `x**2 + 3*x + C` instead of `3*x + x**2 + C`. Sums that are not
  polynomials keep SymEngine's order, e.g. `1 - 2*sqrt(2)` or
  `2*x*sin(x) + x**2*cos(x)`.
- Square roots of integers come out with their square factors taken out:
  `sqrt(72)` is `6*sqrt(2)`, and the roots of `x**2 - 2*x - 7 = 0` are
  `1 - 2*sqrt(2)` and `1 + 2*sqrt(2)` instead of `1 + (-1/2)*sqrt(32)`.
  `math_sdk_evaluate_steps` shows it in two steps: `factor_radicand`
  (`sqrt(72)` → `sqrt(36*2)`) and `extract_square_factor` (→ `6*sqrt(2)`).
- `math_sdk_solve_steps` adds a `no_real_roots` step, such as `sqrt(-16)` →
  `4*I`, when the discriminant or the value of `x**2` is negative, so a
  client can say the equation has no real solution. The result still lists
  the complex roots.
- `math_sdk_series` writes the expansion in increasing powers of `x - a`,
  the same way its trace does:
  `exp(2) + exp(2)*(x - 2) + (1/2)*exp(2)*(x - 2)**2 + O((x - 2)**3)`.

### Fixed

- The Flutter package's Android build failed with Android Gradle Plugin 9
  (`DefaultAndroidLibrarySourceSet_Decorated cannot be cast`), which Flutter
  3.50 requires. The prebuilt `libmathsdk.so` is now added to each variant
  through `androidComponents` instead of `sourceSets`.
- `math_sdk_integral` integrates `1/(a + b*x**2)` with `a, b > 0` as an
  arctangent (`inverse_trig_rule`): `1/(1 + x**2)` → `atan(x) + C`. 0.2.0
  listed `1/(1+x^2)` as covered, but it returned
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `math_sdk_evaluate_steps` and `math_sdk_substitute_steps` no longer report
  a step that only reorders a subtraction, such as `15*x - 4` → `-4 + 15*x`
  labelled `subtract`.
- `math_sdk_series` around a point other than `0` wrote its `O` term without
  parentheses: `O(-2 + x**3)` instead of `O((x - 2)**3)`.
- `math_sdk_solve_steps` fell back to a single `solve` step when its own
  roots and SymEngine's differed only in how a square root was written,
  such as `(1/2)*sqrt(8)` and `sqrt(2)` for `1/(x**2 - 1) = 1`.
- The `quadratic_formula` step ends on simplified roots: `x = 1 - 2*sqrt(2)`
  instead of `x = (1/2)*(2 - 4*sqrt(2))`.
- A build directory kept reporting the previous version after
  `flutter_package/pubspec.yaml` was bumped, until CMake was configured
  again by hand. Changing the pubspec now reconfigures the build.

## [0.3.2] - 2026-11-01

### Changed

- Step traces follow the method taught in school:
  - Quadratics name their coefficients first (`identify_coefficients`:
    `x**2 - 5*x + 6 = 0` → `a = 1, b = -5, c = 6`) before the discriminant.
  - `math_sdk_evaluate_steps` adds and subtracts numeric fractions over a
    common denominator: `common_denominator`, `add_numerators` or
    `subtract_numerators`, then `simplify_fraction`.
  - `math_sdk_limit_steps` resolves a `0/0` quotient of polynomials by
    factoring out `x - a` and cancelling it (`factor`,
    `cancel_common_factor`, `direct_substitution`), and recognizes the
    notable limits `sin(x)/x`, `tan(x)/x`, `(exp(x) - 1)/x`,
    `log(1 + x)/x` and `(1 - cos(x))/x**2` at `0` (`notable_limit`). The
    series expansion remains the fallback.
  - `math_sdk_solve_steps` writes an equation with `x` in a denominator over
    a common denominator before clearing it, and solves the resulting
    linear equation with both-sides steps.

## [0.3.1] - 2026-10-19

### Changed

- `math_sdk_solve_steps` solves linear equations, and quadratics without a
  linear term, by applying one operation to both sides at a time, and
  writes polynomials with the highest power first. Both-sides steps carry an
  `operand` field.

## [0.3.0] - 2026-10-18

### Added

- Step-by-step variants of every operation: `math_sdk_substitute_steps`,
  `math_sdk_derivative_steps`, `math_sdk_solve_steps`,
  `math_sdk_solve_linear_system_steps`, `math_sdk_limit_steps`,
  `math_sdk_integral_steps`, `math_sdk_series_steps`,
  `math_sdk_matrix_op_steps` and `math_sdk_ode_solve_separable_steps`. Each
  writes the same `out_result` and status as its plain counterpart, plus a
  JSON array of `{before, after, rule}` steps in `out_steps`. The plain and
  step variants share one implementation, so they cannot drift apart. A
  detailed trace that does not apply falls back to a single step; a
  successful computation never fails because of its explanation.

### Changed

- `math_sdk_evaluate_steps` traces anything `math_sdk_evaluate` accepts,
  not only arithmetic. Each subexpression is reduced by SymEngine, so the
  trace always ends on `math_sdk_evaluate`'s own result.
- `math_sdk_solve` factors out rational roots of cubic and higher
  polynomials before falling back to SymEngine, so such roots come back
  exact (`1`, `2`, `3`) instead of as nested radicals.

### Fixed

- `math_sdk_solve` no longer returns roots that make a denominator zero.
- `math_sdk_series` no longer includes the term of the same degree as its
  `O` term.

## [0.2.1] - 2026-09-27

### Fixed

- `math_sdk_solve` returned `"[]"` (no solution) for equations it cannot
  solve, e.g. `sqrt(x) = 3` or `exp(x) = 1`, and dropped roots of products
  such as `x*sqrt(x - 1) = 0`: SymEngine converts non-polynomial terms into
  constant coefficients. Equations whose numerator or denominator is not a
  polynomial in the variable now return `MATHSDK_STATUS_NOT_IMPLEMENTED`.

## [0.2.0] - 2026-09-18

### Added

- `math_sdk_evaluate_steps`: reduction trace for the same arithmetic subset
  `math_sdk_evaluate` covers, as a JSON array of `{before, after, rule}`
  steps. Cross-checked against `math_sdk_evaluate`'s own result before
  returning; disagreement is `MATHSDK_STATUS_INTERNAL_ERROR`, never a
  silently wrong trace.
- `math_sdk_substitute`: substitutes a symbol with a value (numeric or
  symbolic) in an expression, then canonicalizes.
- `math_sdk_evaluate_numeric`: evaluates an expression to a `double`. No
  arbitrary-precision path — SymEngine is built without MPFR
  (`HAVE_SYMENGINE_MPFR` undefined), so this is `double` precision only.
- `math_sdk_derivative`: derivative with respect to a symbol, any order
  (repeated `SymEngine::diff`), order clamped to `[1, 10]`.
- `math_sdk_solve`: single-variable equation solving (`lhs = rhs` or a bare
  zero-form expression). Returns a JSON array of roots for a finite solution
  set, `"[]"` for no solution. Infinite, symbolic, or otherwise non-finite
  solution sets (trigonometric equations, condition sets, etc.) return
  `MATHSDK_STATUS_NOT_IMPLEMENTED` rather than a lossy partial answer.
- `math_sdk_solve_linear_system`: linear systems (`;`-separated equations,
  `,`-separated variable names). Guarded by a determinant check on the
  coefficient matrix before solving — SymEngine's own systems-solving code
  does not handle inconsistent or underdetermined systems safely (an
  unguarded call on a singular system crashes); singular systems now return
  `MATHSDK_STATUS_NOT_IMPLEMENTED` instead.
- `math_sdk_limit`: one- or two-sided limit of an expression at a point, via
  series expansion (substitute `x = target + h`, expand in `h` around zero,
  read the lowest-order nonzero term) rather than L'Hopital — this also
  covers indeterminate forms without iterating a derivative that might never
  converge. Covers functions with a finite-order Taylor/Laurent series at the
  target; mixed asymptotic scales and non-analytic functions are
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- `math_sdk_integral`: indefinite and definite integration over a fixed rule
  table (power rule, exp/log, sin/cos, `1/x`, `1/(1+x^2)`), linearity, and
  substitution for a linear inner argument. Every candidate antiderivative is
  verified by differentiating it back and comparing against the original
  integrand — a gap in the rule table is `MATHSDK_STATUS_NOT_IMPLEMENTED`,
  never a wrong answer. Definite integrals check for a singularity inside
  the interval (including its endpoints) before evaluating via the
  fundamental theorem of calculus.
- `math_sdk_series`: Taylor/Laurent expansion of an expression around a
  point, up to a given order, using the same series-expansion machinery as
  `math_sdk_limit`.
- `math_sdk_matrix_op`: determinant, inverse, transpose, addition, and
  multiplication on dense matrices (serialized as a flat
  `"rows;cols;v0,...,vN"` string — no opaque matrix type crosses the ABI).
  Inverse is guarded by a determinant check before calling into SymEngine,
  for the same reason as `math_sdk_solve_linear_system`.
- `math_sdk_ode_solve_separable`: closed-form solution of a first-order ODE
  already factored by the caller as `dy/dx = f(x) * g(y)`. Internally
  integrates `1/g(y)` and `f(x)` separately using the same rule-based
  integrator behind `math_sdk_integral`, so it inherits that integrator's
  exact coverage and verification. Linear, homogeneous, and exact first-order
  ODEs are out of scope for this version — they need integration techniques
  (by parts, partial fractions) or a variable-substitution engine this SDK
  does not implement yet.

### Fixed

- A parallel (multi-core) build under `CMAKE_BUILD_TYPE=Debug` could fail
  with `Teuchos_config.h file not found`. SymEngine defaults to
  `WITH_SYMENGINE_RCP=OFF` in Debug builds, which pulls in a vendored
  Teuchos::RCP implementation; that vendored code links against Teuchos
  without declaring a build-order dependency on its own generated
  configuration header, so a sufficiently parallel build could compile
  sources that need the header before it existed. Fixed by forcing
  `WITH_SYMENGINE_RCP=ON` in every build configuration, which avoids Teuchos
  entirely.

### Known limitations

- `math_sdk_evaluate_numeric` has no precision knob (no MPFR in this build).
- `math_sdk_solve` only returns finite root sets; trigonometric and other
  symbolic solution forms are out of scope until a richer output contract is
  designed.
- `math_sdk_integral` and `math_sdk_ode_solve_separable` cover a fixed rule
  table, not general symbolic integration (no integration by parts, no
  partial fractions, no trigonometric substitution).
- `math_sdk_ode_solve_separable` only covers the separable case; linear,
  homogeneous, and exact first-order ODEs are not supported.

## [0.1.0] - 2026-09-05

Initial release.

### Added

- Public C ABI (`native/include/mathsdk/math_sdk.h`): `math_sdk_version`,
  `math_sdk_evaluate`, `math_sdk_free_string`.
- `math_sdk_evaluate` parses and canonicalizes exact expressions covering
  arithmetic, fractions, powers, roots, constants, and symbolic expressions
  via a pinned SymEngine `v0.14.0` core (`INTEGER_CLASS=boostmp`, Boost
  `1.80.0`, no GMP).
- Typed error reporting through `MathSdkStatus` (invalid argument, parse
  error, division by zero, domain error, not implemented, internal error) —
  no exception ever crosses the ABI boundary.
- CMake build producing a shared library on Android/Windows and a static
  library on Apple platforms, with hidden SymEngine symbol visibility.
- Native test suite (`native/tests/math_sdk_test.cpp`) covering success,
  parse errors, division by zero, domain errors, and null-pointer misuse.
- Cross-platform toolchain validation for Windows x64 and Android
  (`arm64-v8a`, `x86_64`); iOS validation pending macOS/Xcode access.

### Known limitations

- No `solve` or other product operation beyond `evaluate` yet — added only
  when a confirmed calculator capability needs one.
- iOS has not been built or executed; treat it as unsupported until
  `validation/README.md`'s iOS gate passes.
- No continuous integration yet; verified targets are validated manually per
  the table in `README.md`.
