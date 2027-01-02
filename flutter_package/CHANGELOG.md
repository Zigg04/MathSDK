# Changelog

## 0.10.0

- **Choose the method of the steps:** `solveRootsWithSteps`, `limitWithSteps` and
  `integralWithSteps` take a `method`, and the new `determinantWithSteps` needs one.
  A quadratic by factoring, completing the square or the formula
  (`MathQuadraticMethod`); a limit by factoring, conjugate, highest power, notable
  limit or L'Hopital (`MathLimitMethod`); an integral by substitution, parts, partial
  fractions or expansion (`MathIntegralMethod`); a determinant by Sarrus, cofactors
  or row reduction (`MathDeterminantMethod`). One that does not solve the problem
  throws `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- **New `solveMethodSteps`, `limitMethodSteps`, `integralMethodSteps` and
  `determinantMethodSteps`,** the same as raw strings.
- New rules: `factor_pair`, `split_middle_term`, `group_terms`,
  `factor_difference_of_squares`, `solve_each_equation`,
  `complete_square_both_sides`, `perfect_square_trinomial`, `repeat_columns`,
  `falling_diagonals`, `rising_diagonals`, `subtract_diagonals`,
  `form_notable_limits` and `join_constant`.
- **New `MathFactorPair`, `MathAreaModel`, `MathSquaredTerms`, `MathCompletedSquare`,
  `MathDiagonalProducts` and `MathJoinedConstant`** in `MathStep.data`. An exhaustive
  `switch` over `MathStepData` needs a case for them, and for `MathObliqueAsymptote`.
- **Fixed `studyFunctionWithSteps` with an oblique asymptote,** such as
  `(x^2 + 1)/x`, which threw `MATHSDK_STATUS_PARSE_ERROR`. The step now has a
  `MathObliqueAsymptote`.
- **Roots of a quadratic join their square roots:** `sqrt(57)`, where it was
  `sqrt(3)*sqrt(19)`.
- **Fixed false solutions of cubics:** `solveRoots` gave 0 for `x**3 = a` and
  `x**3 = sqrt(2)`, and missed three solutions of `x**4 = a*x`.
- **Fixed a hang** with `(x - b - 1)**4 = a` and similar quartics.
- `solveInequality` answers `x**3 > sqrt(2)`, and `4**x = 32*2**(-x)` is `5/3`.
- `series` of `acot(sqrt(x))` or `acsch(x)` at `0`, which has no whole powers, throws
  `MATHSDK_STATUS_NOT_IMPLEMENTED` and not a division by zero.
- The steps of `x**3 = a` and `x**4 = a` use `nth_root_both_sides` instead of a
  single `solve_polynomial`.

## 0.9.0

- **New `eigenvaluesOf`, `eigenvaluesOfWithSteps` and `eigen`:** the eigenvalues of
  a matrix with their multiplicity and eigenvectors, its characteristic polynomial
  and whether it is diagonalizable. New rules: `characteristic_matrix`,
  `characteristic_equation`, `use_eigenvalue` and `read_eigenvectors`.
- **Gauss-Jordan row by row:** `solveSystemWithSteps` with three or more variables
  or without a unique solution, and `matrixOpWithSteps` with an inverse from 3x3 on
  or a determinant from 5x5 on. New rules: `swap_rows`, `scale_row`,
  `add_row_multiple`, `join_identity`, `read_inverse`, `triangular_determinant`,
  `inconsistent_row` and `singular_matrix`. `gauss_jordan` no longer appears.
- **New `MathSystemMethod.gaussJordan` and `MathSystemMethod.cramer`.** An
  exhaustive `switch` over `MathSystemMethod` needs a case for them.
- **New `MathSdkNoAnswerException`,** with the steps that show why a system has no
  solution or a matrix no inverse. `MathSdkDivergentIntegralException` is one of
  them, and both are still a `MathSdkException`.
- **New `MathAugmentedMatrix`, `MathRowOperation`, `MathDiagonal` and
  `MathEigenspace`** in `MathStep.data`. An exhaustive `switch` over `MathStepData`
  needs a case for them.
- **New `studyFunction`, `studyFunctionWithSteps` and `study`:** what a function
  does, as a `MathFunctionStudy`: domain, period, symmetry, zeros, discontinuities,
  asymptotes, where it grows, maxima and minima, concavity and inflections. What
  MathSDK cannot prove is null and named in `unknown`. There are 16 new rules, from
  `function_domain` to `inflection_point`.
- **New `solveDifferential`, `solveDifferentialWithSteps` and `solveOde`:** a
  separable equation as it is written, `Derivative(y, x) = x*y`, solved for `y`,
  also through a point. New rules: `isolate_derivative`, `write_as_product`,
  `constant_solutions`, `remove_logarithms`, `use_initial_condition`,
  `substitute_constant` and `solve_for_function`.
- **New `convergenceOfSeries`, `convergenceOfSeriesWithSteps` and
  `seriesConvergence`:** whether a series converges and with which test. New rules:
  `geometric_series`, `split_series`, `sum_of_series`, `telescoping_series`,
  `nth_term_test`, `p_series`, `root_test`, `ratio_test`, `limit_comparison_test`,
  `integral_test`, `comparison_test` and `alternating_series_test`.
- **New `solveTrigonometricIntervals`, `solveTrigonometricIntervalsWithSteps` and
  `solveTrigonometricInequality`:** `sin(x) > 1/2` as its period and the intervals
  of one turn.
- **Inequalities with exponentials and logarithms:** `2^x > 8` and
  `log(x - 1) < 2` in `solveInequalityIntervals`.
- **New `MathPointData`, `MathSymmetryData`, `MathDiscontinuityData` and
  `MathSeriesTest`** in `MathStep.data`. An exhaustive `switch` over `MathStepData`
  needs a case for them.
- **New `MathSeriesTest.alternates`,** whether the sign of the terms alternates in
  `nth_term_test`.
- **Fixed:** `3|x|` could close the app and is a parse error; `gamma(25/2)` and
  the other half-integers from there on had a wrong value; `gamma(10**8)`,
  `zeta(100000)` and others like them did not end; `1e-400` was read as `0`; and
  some limits with a jump, such as `atan(1/x) + 2*x + 50` at `0`, had a value.
- **Fixed:** inequalities with numbers over 1e308, or too close for a double, could
  miss an interval, and `x^pi > 1` crashed.
- **New `implicitDerivative` and `implicitDerivativeWithSteps`:** `dy/dx` where
  an equation relates `x` and `y`, `-x/y` for `x^2 + y^2 = 1`, or the second
  derivative with `order: 2`. The steps have five new rules:
  `differentiate_both_sides`, `differentiated_sides`, `gather_derivative`,
  `substitute_derivative` and `use_equation`.
- **New `approximateIntegral`, `integralNumeric` and `integralNumericAsync`:** a
  definite integral in decimals, also when it has no elementary antiderivative.
  `exp(-x^2)` from `0` to `1` is `(value: '0.746824132812', digits: 12)`, where
  `digits` counts the figures that are proven right.
- **New `approximateIntegrals`, `evaluateIntegrals` and
  `evaluateIntegralsAsync`:** the same for an expression with definite integrals,
  such as `Integral(exp(-x^2), x, 0, 1) + 1`.
- **Steps of limits as in class:** L'Hôpital's rule, the conjugate, the squeeze
  theorem and the limit of each part, in place of a series. New rules:
  `lhopital_rule`, `multiply_by_conjugate`, `difference_of_squares`,
  `squeeze_bounds`, `squeeze_theorem`, `nonzero_over_zero`,
  `limit_of_each_part`, `product_as_quotient` and `power_as_exponential`. A limit
  from one side says it, `Limit(1/(x - 2), x, 2, 1)`, and one at infinity ends
  in `limit_of_each_part` where it ended in `vanishing_terms`.
- **New `MathLhopital`, `MathInfiniteQuotient`, `MathLimitParts`,
  `MathHighestPower`, `MathSqueezeBounds` and `MathSqueezedLimit`** in
  `MathStep.data` of those steps. An exhaustive `switch` over `MathStepData`
  needs a case for them.
- **Quotients of factorials:** `factorial(x)/factorial(x - 2)` is `x*(x - 1)`,
  with the new rule `expand_factorial`.
- **Fixed:** the derivative of `sqrt(x + abs(x))` had no value for negative `x`,
  numbers over 1e308 or under 1e-307 gave false roots, and expressions with many
  levels could take more than 15 seconds.
- **Faster `sampleCurve`:** about 11 times on a mid-range phone, with the same
  points.
- **Faster `solveNumericRoots`:** about 13 times on a mid-range phone.
- **Fixed:** `solveNumericRoots` returned poles and jumps as roots, such as
  `-63*pi/2` for `tan(x) = x` from `-100` to `100`.
- **More integrals with the root of a quadratic:** over a power of the
  variable, as in `sqrt(x**2 - 4)/x**2`, and with parameters, as in
  `sqrt(a**2 - x**2)`.
- **Integrals with the root of a quotient:** `sqrt((1 - x)/x)`.
- **Limits at the edge of the domain:** without a `direction`, `limit` uses the
  side where the expression has values. `sqrt(x)` at `0` is `0`, and the steps
  start with the new rule `one_sided_domain`, with `MathOneSidedLimit` in `data`
  and `x >= 0` in `operand`. On a side without values, as for `sqrt(x)` at `-1`,
  it throws `DOMAIN_ERROR`: `sqrt(x)/sqrt(x)` had a limit there.
- **More limits:** `floor(x)`, `ceiling(x)` and `sign(x)` where they jump,
  `1/x**(1/3)` at `0` from the left, `atanh(x)` at `1` and `lambertw(x)` at
  `-exp(-1)`.
- **Fixed:** `limit` threw `DOMAIN_ERROR` for `acosh(x)`, `asec(x)` and
  `floor(x)/x` at `oo`, as if they had no limit. They are `oo`, `(1/2)*pi` and `1`.
- **Fixed:** `acot` of a negative number had two values, `(3/4)*pi` for
  `acot(-1)` and `-0.785398163397448` for `acot(-1.0)`. It goes from `0` to `pi`
  everywhere, and `solveNumericRoots` finds the root of `acot(x) = 2`.
- **New `MathIntegrationByParts`** in `MathStep.data`, with the parts `u` and
  `dv` of an `integration_by_parts` step: `x` and `exp(x)` for `x*exp(x)`. An
  exhaustive `switch` over `MathStepData` needs a case for it.
- **Definite integrals of an absolute value:** `abs(x**2 - 4)` from `0` to `3`
  is `23/3`. The steps have three new rules: `absolute_value_zeros`,
  `split_absolute_value` and `add_pieces`.
- **More trigonometric equations:** `sin(2*x) = cos(x)`, `sin(x)*cos(x) = 0`,
  `sin(x) = cos(x)`, `sin(x) + cos(x) = 1`, `tan(x) = 2*sin(x)`,
  `2*sin(x)*cos(x) = 1/2`, `sin(x)**3 = cos(x)` and
  `sin(x) + cos(x) + sin(x)*cos(x) = 1`. The families of one result can have
  different periods. The steps have new rules:
  `multiple_angle_identity`, `common_factor`, `zero_product`,
  `divide_by_cosine`, `isolate_sine_and_cosine`, `divide_by_amplitude`,
  `angle_of_coefficients`, `angle_sum_identity`, `tangent_identity`,
  `double_angle_identity`, `sum_and_product_identity`, `undo_substitution`,
  `half_angle_identity` and `check_half_turn`.
- **Trigonometric equations with roots, absolute values, exponents and
  logarithms:** `sqrt(sin(x)) + cos(x) = 1`, `abs(sin(x)) = 1/2`,
  `2**sin(x) = 1/2` and `log(sin(x)) = -1`, and also `csc(x) = 2`. The steps
  have new rules: `root_domain`, `isolate_root`, `raise_both_sides`,
  `remove_absolute_value`, `logarithm_both_sides`, `check_solutions`,
  `numeric_search` and `reciprocal_identity`.
- **Equations with roots and absolute values:** `solveRoots` solves
  `sqrt(x + 7) = x - 5`, `x**(2/3) = 4` and `abs(x - 1) = 2*x`. It returns only
  the real solutions, each one checked in the equation. When a whole interval
  solves it, as in `abs(x) = x`, it throws `NOT_IMPLEMENTED`. The steps have
  five more new rules: `eliminate_root`, `reject_solution`, `always_true`,
  `decimals_to_fractions` and `write_as_decimal`.
- **Polynomials of degree 5 or more:** `solveRoots` solves `x**5 - x = 0`,
  `x**6 - 7*x**3 - 8 = 0` and `x**5 - 32 = 0`, with all their complex roots,
  when rational roots and quadratic factors split them, and throws
  `NOT_IMPLEMENTED` when they do not, as `x**5 - x - 1 = 0`. The steps show the
  factoring.
- **Inequalities with roots and absolute values:** `solveInequalityIntervals`
  solves `abs(x - 1) < 3`, `sqrt(x) < 2` and `abs(x) >= x`. The intervals of
  `MathSignTable` leave out where the inequality is not real, and may be
  closed, as `[0, 4)` for `sqrt(x) < 2`. The steps have two new rules:
  `domain_intervals` and `equality_intervals`.
- **More equations with exponentials and logarithms:** `2**x = 3**x` and
  `log(x)**2 = 1`.
- **Equations that mix functions:** `solveRoots` solves `sqrt(x) + sin(x) = 1`,
  `log(x) + x = 2` and `x**2 = 2**x`, as decimals when there is no exact form.
  It returns all the real solutions or throws `NOT_IMPLEMENTED`. The steps have
  a new rule: `search_interval`.
- **Equations with letters:** `solveParametricRoots` and
  `solveParametricRootsWithSteps` give each solution with what it needs of the
  letters: `sqrt(x) = a` is `a**2` with `['a >= 0']`. `solveParametric` and
  `solveParametricSteps` return the JSON. The steps have three new rules:
  `sign_condition`, `special_case` and `parameter_conditions`.
  - `sin(x) = a` gives `asin(a)` and `pi - asin(a)`, with the `period` `2*pi`
    and `['a >= -1', 'a <= 1']`. `period` is `null` when a solution does not
    repeat. New rules: `range_condition` and `equal_angles`.
  - `x**3 - 3*x = a` is solved with the formula of degree 3. New rule:
    `cubic_formula`.
  - `x**4 - x = a` is solved with the one of degree 4. Its solutions have an
    `m`, and `where` says what it is: `{'m': '...'}`. It is empty for any other
    solution. New rules: `resolvent_cubic` and `repeated_solution`.
  - `x*exp(x) = a` gives `lambertw(a)` and `lambertw(a, -1)`, the two branches
    of Lambert's W, which `evaluateDigits` can evaluate. New rules:
    `isolate_logarithm`, `lambert_form` and `lambert_w`.
- **Nonlinear systems of two equations:** `solveNonlinearSystemPairs` and
  `solveNonlinearSystemPairsWithSteps` give each real solution as a `Map`:
  `x*y = 6; x + y = 5` is `{x: 2, y: 3}` and `{x: 3, y: 2}`. The list is empty
  when there is none. Infinitely many solutions, such as those of a circle,
  throw `NOT_IMPLEMENTED`, unless one variable is free, which maps to itself.
  `solveNonlinearSystem` and `solveNonlinearSystemSteps` return the JSON. The
  steps have a new rule: `pair_solutions`.
- **Decimals in trigonometric solutions:** a `value` is a decimal, such as
  `0.972029621539945`, when its exact form has cube roots of sums or does not
  exist.
- **Fewer trigonometric families:** the ones evenly spaced are joined, so
  `cos(2*x) = cos(x)` is one family with the period `(2/3)*pi` and not three.
- **Simpler results:** `exp(log(2))` is now `2`, and `log(sqrt(2)/2)` is
  `(-1/2)*log(2)`.
- **Fixed:** `1/sqrt(-x**2 + 5*x - 6)` and other integrands that are only real
  on a short interval were `NOT_IMPLEMENTED`.
- **Fixed:** a power such as `9**(9**9)` did not end. One of more than 100000
  digits throws `NOT_IMPLEMENTED`, also when it appears on the way, as in the
  `limit` of `x**(9**9)` at `2`, and so does `(x + 1)**100000 = 1`.
- **Fixed:** an expression with thousands of nested functions or of terms closed
  the program. More than 100 levels, or 1000 operations in a row, throws
  `NOT_IMPLEMENTED`.
- **Fixed:** `sqrt(8)*sin(x) = 2*sqrt(2)` had no solutions.
- **Fixed:** `solveInequalityIntervals` gave negative numbers as solutions of
  `sqrt(x)**2 < 4`.
- **Fixed:** the steps of an equation with the same term on both sides, such as
  `x**2 + x = x**2 + 3`, were only one, `solve`.
- **Fixed:** `solveRoots` returned solutions that do not exist when something
  cancels: `x*(2**x - 1)/x = 0`, `sqrt(x)**2 = -4`,
  `x + tan(x) - tan(x) = pi/2`. The same for `solveNumeric`, with
  `x + log(x) - log(x) = -1`, `solveTrigonometric`, with
  `sin(x) + log(sin(x)) - log(sin(x)) = -1/2`, and `solveLinearSystem`, with
  `x**2/x + y = 2; x - y = -2`, which throws `DOMAIN_ERROR`. When a function that
  is not known cancels, as in `x + f(x) - f(x) = 1`, it is `NOT_IMPLEMENTED`.
- **Fixed:** `2x**2/x = 0` had the solution `0`. A number next to a variable is
  now read as `2*x` is, also in the domain.
- **Fixed:** `solveRoots` returned solutions that zero a denominator when the
  equation has letters. `(x**3 - a*x**2)/x = 0` is `a`, and
  `x**2 - (a + 1)*x + a = 0` is now `1` and `a`, without roots. It throws
  `NOT_IMPLEMENTED` when a solution needs more of the letters than a denominator
  that is not 0; `solveParametricRoots` gives the conditions. When it only needs
  that, or a coefficient that is not 0, the steps end with `parameter_conditions`:
  `x = 3 if a != 3` for `(x - 3)/(x - a) = 0`, and `x = b/a if a != 0` for
  `a*x = b`.
- **Fixed:** `(1 - sqrt(3))**(1/3)` was taken as complex. It is the real root,
  as that of `-8` already was.
- **Fixed:** `derivative` of `abs(x)` is `abs(x)/x` and not
  `Derivative(abs(x), x)`. New rule: `absolute_value_rule`. That of `floor(x)`
  or `factorial(x)` is `NOT_IMPLEMENTED`.
- **Fixed:** `limit` and `series` closed the program with `1/factorial(n)`,
  `f(x)` or `gamma(2*a)*x`. They are `NOT_IMPLEMENTED`.
- **Fixed:** wrong solutions with decimals. `x**2 - 0.2*x + 0.01 = 0` had two
  roots next to `0.1`, `x**3 = 0.008` had none that was right, and the same
  happened in inequalities and in trigonometric equations. They are solved as
  fractions, so the steps start with `decimals_to_fractions` and end with
  `write_as_decimal`, except in a linear equation. `2**x = 0.5` is now `-1.0`.
- **Fixed:** decimals are added, multiplied and divided without error in every
  operation: `0.1 + 0.2 - 0.3` is `0` and not `5.55e-17`, `100.1 - 100` is `0.1`
  and `floor((0.1 + 0.7)*10)` is `8`. `1/(x - 3)` at `3.0` throws
  `DIVISION_BY_ZERO`, as at `3`.
- **Fixed:** a number with a zero in front was read in base 8: `010 + 1` was `9`
  and is `11`.
- **Fixed:** `(-8.0)**(1/3)` is `-2.0`, as with `-8`, and not a complex number.
  `x**0.2` is the same as `x**(1/5)` below 0, also in graphs, and `sqrt(-4.0)` is
  `2.0*I`.
- **Fixed:** on Windows and on 32-bit Android, inequalities with large numbers
  gave wrong intervals: `x**2 > 10**20` had none.
- **Fixed:** `sqrt(18)*x < 3*sqrt(2)*x` has no solution, and it was `x > 0`.
- **Fixed:** `series` lost terms when the expression divides by the variable, as
  in `cos(x)/x**2` and `1/sin(x)`. It throws `NOT_IMPLEMENTED` when the expansion
  cannot be confirmed, as for `sin(1/x)`, `gamma(x)` and `erf(x)/x`.
- **Fixed:** `seriesWithSteps` did not end with nested roots, such as
  `sqrt(sqrt(x + 5) + sqrt(x))` around `1` to order 5.
- **Fixed:** `solveNumericRoots` missed roots at the edge of the domain or next
  to a pole, as those of `sqrt(3*x - 1) = 0` and `1/(3*x - 1) = 5000`.
- **Fixed:** `solveNumericRoots` and `solveTrigonometricFamilies` returned no
  solutions for `lambertw(x) = 1`, which is `e`, and for functions they cannot
  calculate, such as `zeta(x) = 2`, which throw `NOT_IMPLEMENTED`.
  `sampleCurve` draws `lambertw` too.
- **Fixed:** a whole number of more than 308 digits next to a decimal closed the
  program, as `0.5*x` at `7**502`.
- **Fixed:** `substitute` gave `zoo*E` for `E*(1/x)` at `0`, which throws
  `DIVISION_BY_ZERO`, and `-I` for `sqrt(1/x)` at `-1`, which is `I`.
- **Fixed:** `equivalent` threw `INTERNAL_ERROR` with an exponential in a
  denominator. It is `NOT_IMPLEMENTED`.
- **Singular matrices:** `inverse` throws `DOMAIN_ERROR` instead of
  `NOT_IMPLEMENTED`.
- **Steps that move a negative term:** `x - y = 1` now has `add_both_sides` with
  `y`, and not `subtract_both_sides` with `-y`.
- **Linear systems with letters:** the steps end with `parameter_conditions`,
  which says when the solution holds. It and the `inverse` with letters are
  written as one fraction, such as `d/(a*d - b*c)`.

## 0.8.0

- **New `polynomialDivision` and `polynomialDivisionWithSteps`** (raw calls
  `dividePolynomials` and `dividePolynomialsSteps`): the quotient and the
  remainder of two polynomials.
- **New `MathLongDivision`** in `MathStep.data`, with the layout of a long
  division. It comes in every `polynomial_division` step, also when solving
  an equation or an integral. An exhaustive `switch` over `MathStepData`
  needs a case for it.
- **Integrals up to infinity:** `integral` takes `oo` and `-oo` as bounds, and
  bounds where the integrand is undefined. `exp(-x)` from `0` to `oo` is `1`.
- **New `MathSdkDivergentIntegralException`**, a `MathSdkException` that
  `integralWithSteps` and `integralSteps` throw when a definite integral
  diverges. Its `steps` show the point, the antiderivative and its limit. An
  integrand that is not real between the bounds, such as `sqrt(x)` from `-1`
  to `1`, still throws a plain `MathSdkException`, and `integral` throws the
  same one for both.
- **New `MathSingularPoint` and `MathOneSidedLimit`** in `MathStep.data`: the
  point where the integral diverges, and the limit of the antiderivative. An
  exhaustive `switch` over `MathStepData` needs a case for each.
- **More integrals:** quotients of polynomials such as `x^2/(x + 1)`, partial
  fractions such as `1/(x*(x + 1))`, logarithms and inverse functions such as
  `log(x)^2`, `atan(x)` and `x*asin(x)`, powers and products of trigonometric
  and hyperbolic functions, `exp(x)*sin(x)`, and roots such as
  `sqrt(4 - x^2)`.
- **Changes of variable with their own steps:** `change_variable` introduces
  `u`, and the steps after it are in `u` until the substitution that comes
  back to `x`. Code that shows the steps should expect a variable that is not
  in the problem.
- **More limits:** `log(x)/x`, `(1 + 1/x)^x` and `atan(x)` at `oo`, or
  `x*log(x)` at `0` from the right.
- New rules in the steps: `divide_leading_terms`, `multiply_by_divisor`,
  `subtract_product`, `split_fraction`, `limit_at_upper_bound`,
  `limit_at_lower_bound`, `factor_denominator`, `partial_fractions_form`,
  `find_coefficients`, `partial_fractions`, `complete_square`,
  `reduction_formula`, `change_variable`, `cyclic_by_parts`,
  `solve_for_integral`, `pythagorean_identity`, `product_to_sum`,
  `exponential_form`, `inverse_hyperbolic_rule`, `singular_point`,
  `limit_at_singular_point` and `integral_diverges`. `expand`,
  `polynomial_division`, `clear_denominators`, `cancel_common_factor`,
  `power_reduction` and `hyperbolic_rule` now also appear in integrals.
- **Changed:** an absolute value is written `abs(x - 1)`, where it was
  `abs(-x + 1)`.
- **Changed:** a definite integral without a known antiderivative reports a
  pole or a stretch where it is not real as `MATHSDK_STATUS_DOMAIN_ERROR`,
  where it was `MATHSDK_STATUS_NOT_IMPLEMENTED`: `exp(x)/x` from `-1` to `1`.
- **Fixed:** the app no longer closes when an absolute value has an irrational
  value at the point of a limit, a series or an integral: `abs(x + pi)` at
  `2`.
- **Fixed:** inequalities such as `x^4 - x^2 - 1 > 0` closed the app or had a
  wrong solution. Those whose roots have no exact real form, such as
  `x^4 - x^3 + 5*x^2 + 3*x - 3 <= 0`, throw `MATHSDK_STATUS_NOT_IMPLEMENTED`.

## 0.7.1

### Fixed

- The Android libraries are aligned to 16 KB pages, which Google Play requires
  of 64-bit apps. Earlier releases were aligned to 4 KB.

## 0.7.0

- **New `sampleCurve`** (raw call `sample`): the points of a curve ready to
  draw, in one call. It breaks the curve where it does not exist and at
  asymptotes and jumps, and adds points where it bends:
  `sampleCurve(expression: '1/x', variable: 'x', lower: '-1', upper: '1')`
  has two stretches.
- **New `decimals` in `MathColumnAddition` and `MathColumnSubtraction`, and
  `isSwapped` in the second:** `3.5 + 1.25` and `12 - 30` now carry column
  data, where they had none. Code that draws columns must place the decimal
  point and the minus sign.
- **Fixed:** `solveNumericRoots` and `solveNumeric` find the roots where the
  two sides touch without crossing, such as `1` in `(x - 1)^2 = 0`, and two
  roots very close to each other. They were missing from the list.
- **Fixed:** `substitute` and `evaluate` throw
  `MATHSDK_STATUS_NOT_IMPLEMENTED` for a decimal that lands on a pole, such
  as `1/(x - 3)` at `3.0`, instead of returning `inf.0`, which no other call
  reads.

## 0.6.0

- **New `MathStep.context`:** where a step of `evaluateWithSteps` or
  `substituteWithSteps` acted, as the whole expression before and after it
  and the `MathRange` that changed in each. It is `null` where `before` and
  `after` are already whole, such as in an equation. Each context starts with
  the text the previous one ended with.
- **New `MathStep.parts`:** the indexes of the earlier steps that a rule such
  as `sum_rule` or `chain_rule` combines. They were in the raw JSON only.
- **New `method` in `solveSystemWithSteps`:** the steps by
  `MathSystemMethod.elimination` or `.substitution` instead of Cramer's rule,
  for two equations in two variables with rational coefficients and a unique
  solution. `MathStep.operand` names the equality a substitution used, such
  as `x = 2`. The raw call is `solveLinearSystemMethodSteps`.
- **Fixed:** `limit` answers at a symbolic target (`sin(x)/x` at `a` is
  `sin(a)/a`) instead of failing with an internal error.
- **Fixed:** `evaluateNumeric` throws `MATHSDK_STATUS_NOT_IMPLEMENTED` for a
  value too large for a `double`, such as `2^100000`, instead of returning
  infinity.
- **Fixed:** `solve` throws `MATHSDK_STATUS_NOT_IMPLEMENTED` when the equation
  does not contain the variable, such as `y^2 = 9` for `x`, instead of
  returning no roots.

## 0.5.0

- **New `solveNumeric`, `solveNumericAsync` and the typed
  `solveNumericRoots`:** the real roots of any equation between two bounds,
  with 15 significant digits, where `solve` has no exact roots.
  `solveNumericRoots(equation: 'cos(x) = x', variable: 'x', lower: '0',
  upper: '1')` is `[0.739085133215161]`. A root where the two sides touch
  without crossing, such as that of `(x - 1)^2 = 0`, is not found.
- **New `solveInequality`, `solveInequalitySteps` and the typed
  `solveInequalityIntervals` and `solveInequalityIntervalsWithSteps`:** the
  solution of a polynomial or rational inequality as `MathInterval`s with
  exact bounds, and a trace that ends in a sign table. `solveInequalityIntervals(inequality: 'x^2 >= 4', variable: 'x')`
  is `[(lower: '-oo', upper: '-2', lowerClosed: false, upperClosed: true),
  (lower: '2', upper: 'oo', lowerClosed: true, upperClosed: false)]`.
- **New `solveTrigonometric`, `solveTrigonometricSteps` and the typed
  `solveTrigonometricFamilies` and `solveTrigonometricFamiliesWithSteps`:**
  the general solution of a trigonometric equation as `MathRootFamily`s,
  `value + k*period`, and a trace through the general solution of each
  value. `solveTrigonometricFamilies(equation: 'sin(x) = 1/2',
  variable: 'x')` is
  `[(value: '(1/6)*pi', period: '2*pi'), (value: '(5/6)*pi', period: '2*pi')]`.
- **New `MathStep.data`:** the values a step lays out, as a sealed
  `MathStepData` to switch over: `MathCoefficients` (`identify_coefficients`),
  `MathDiscriminant` (`discriminant`, with a `MathSign` when it is a number),
  `MathColumnAddition` and `MathColumnSubtraction` (column arithmetic in
  `add` and `subtract`), `MathFreeVariables` (`read_solution`),
  `MathSignTable` (`sign_table`) and `MathReferenceAngle`
  (`general_solution`). They were in the raw JSON only; a step without them
  has `null`.
- **New `evaluateDigits`:** a value to 1 to 100 significant digits.
  `evaluateDigits('pi', digits: 32)` is
  `3.1415926535897932384626433832795`. A value whose digits cannot be
  confirmed, or a decimal such as `0.1`, throws
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- **New `primeFactors` and `primeFactorsSteps`, with the typed
  `primeFactorization` and `primeFactorizationWithSteps`:** the prime
  factorization of an integer from 1 to 10^12. `primeFactorization('360')` is
  `[(prime: 2, exponent: 3), (prime: 3, exponent: 2), (prime: 5, exponent: 1)]`.
- **`factorial`, `binomial`, `gcd` and `lcm` are computed in every
  expression** once their arguments are integers: `evaluate('gcd(12, 18)')`
  is `6`. They used to stay unevaluated.
- **`solveLinearSystem` and `solveSystem` solve systems without a unique
  solution** when the coefficients are rational: each free variable maps to
  itself, `{'x': '-y + 1', 'y': 'y'}` for `x + y = 1`. An inconsistent system
  throws `MATHSDK_STATUS_DOMAIN_ERROR` instead of
  `MATHSDK_STATUS_NOT_IMPLEMENTED`, and a system with more or fewer
  equations than variables no longer throws
  `MATHSDK_STATUS_INVALID_ARGUMENT`.
- **`solve`, `solveRoots` and their steps solve exponential and logarithmic
  equations** that reduce to polynomial or rational ones:
  `solveRoots(equation: '4^x - 3*2^x + 2 = 0', variable: 'x')` is
  `['0', '1']`, and `log(x) + log(x + 3) = log(10)` is `['2']`. They threw
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- **`equivalent` and `equivalence` recognize trigonometric and hyperbolic
  identities:** `sin(x)^2 + cos(x)^2` against `1`, `sin(2*x)` against
  `2*sin(x)*cos(x)` and `cosh(x)^2 - sinh(x)^2` against `1` are equivalent
  instead of throwing `MATHSDK_STATUS_NOT_IMPLEMENTED`. A pair that is not
  an identity is never reported as equivalent. `tan(x)` against
  `sin(x)/cos(x)` still throws, because the zeros of `cos(x)` are not a
  finite list.

## 0.4.2

Corrections: results and status codes change only where they were wrong.

- **Fixed: `solveSteps` left `1.0*x` after dividing by a decimal
  coefficient.** `0.5*x + 2 = 7` ended in `1.0*x = 10.0`; it now ends in
  `x = 10.0`. `1.5*x = 0.5*x + 2` no longer divides both sides by `1.0`, and
  `0.5*x**2 = 8` takes the square root of `x**2 = 16.0`. The roots are the
  same.
- **An unexpected native failure throws with
  `MATHSDK_STATUS_INTERNAL_ERROR`** instead of
  `MATHSDK_STATUS_NOT_IMPLEMENTED`, so a bug no longer looks like an
  unsupported input.
- `evaluateNumeric` of an expression with free symbols, such as `x + 1`,
  still throws with `MATHSDK_STATUS_NOT_IMPLEMENTED`, now with the message
  `Expression has free symbols`.

## 0.4.1

Corrections: 0.4.0 could return a wrong result as if it were right, or
crash the app. Results and status codes change only where they were wrong.

- **Fixed: `integral` of `x**2/(x + 1)`, `x*log(x + 1)` and similar crashed
  the app** with a native stack overflow. They now throw `MathSdkException`
  with `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- **Fixed: wrong definite integrals.** `integral` from `0` to `2` of
  `tan(x)` returned `-log(-cos(2))` across the pole at `pi/2`, and `sqrt(x)`
  from `-1` to `1` returned `2/3 + 2/3*I`. A definite integral across a
  pole, at a bound that is a pole, or where the integrand is not real now
  throws with `MATHSDK_STATUS_DOMAIN_ERROR` (`1/x` from `0` to `1` threw
  `MATHSDK_STATUS_NOT_IMPLEMENTED`). Every definite value is also checked by
  numerical integration; one that cannot be confirmed throws
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.
- **`integral` accepts bounds in either order and equal bounds:** `x^2` from
  `1` to `0` is `-1/3`, from `1` to `1` is `0`. Both threw
  `MATHSDK_STATUS_INVALID_ARGUMENT`.
- **The antiderivative of `1/u` is `log(abs(u))`:** `1/x` gives
  `log(abs(x)) + C`, `tan(x)` gives `-log(abs(cos(x))) + C`, and
  `odeSolveSeparable` of `x*y` gives `log(abs(y)) = (1/2)*x**2 + C`. `abs`
  is left out when `u` is always positive: `x/(x^2 + 1)` gives
  `(1/2)*log(x**2 + 1) + C`. Over negative values, `1/x` from `-2` to `-1`
  is `-log(2)` instead of `-(log(2) + I*pi) + I*pi`.
- **Fixed: `solveLinearSystem` solved non-linear systems as if they were
  linear** (`sin(x) + y = 1; x - y = 0` returned `x = -(-1 + sin(x))`). It
  now throws with `MATHSDK_STATUS_NOT_IMPLEMENTED`. A matrix whose
  determinant is zero only after expanding, such as
  `[[1 + sqrt(2), 1], [3 + 2*sqrt(2), 1 + sqrt(2)]]`, is now singular:
  `matrixOp` no longer inverts it, and its determinant is `0`.
- **Fixed: `series` dropped negative powers:** `1/x + x` was
  `x + O(x**3)`; it is now `x**(-1) + x + O(x**3)`.
- **Fixed limits:** `1/x**8 + 1` at `0` now tends to `oo`, and a two-sided
  limit that tends to `oo` on one side and `-oo` on the other, such as `1/x`
  at `0`, throws with `MATHSDK_STATUS_DOMAIN_ERROR` because it does not
  exist (it threw `MATHSDK_STATUS_NOT_IMPLEMENTED`).
- **Fixed: `evaluateNumeric` returned `NaN`** for an expression without a
  real value, such as `asin(2)`. It now throws with
  `MATHSDK_STATUS_NOT_IMPLEMENTED`, like `sqrt(-4)`.
- **Odd roots of negative numbers are real everywhere:** `substitute` of
  `x**(1/3)` at `-8` is `-2` (it was `2*(-1)**(1/3)`), and so are integrals
  evaluated at their bounds. `abs` of a constant with a known sign is
  resolved: `abs(-pi)` is `pi`.
- **Fixed: `solve` and `equivalent` lost denominators that cancel while
  parsing.** `x**2/x = 0` returned `["0"]`, where the equation is
  undefined; it now has no solution, and `solveSteps` adds `x != 0`.
  `(x*(x + 1))/x` against `x + 1` now differs at `0`. Write products with
  `*` (`2*x`, not `2x`) for this to work.
- `integral` with a bound that is not a number, such as `a`, throws with
  `MATHSDK_STATUS_NOT_IMPLEMENTED` instead of
  `MATHSDK_STATUS_INTERNAL_ERROR`, and definite integrals such as
  `1/(x*log(x))` from `2` to `3` or `1/sqrt(1 - x)` from `0` to `1`, which
  threw `MATHSDK_STATUS_INTERNAL_ERROR`, are now computed.

## 0.4.0

- **Fixed: the Android build failed with Android Gradle Plugin 9**
  (`DefaultAndroidLibrarySourceSet_Decorated cannot be cast`, required since
  Flutter 3.50). The prebuilt `libmathsdk.so` is now added through the
  Android variant API.
- **New `equivalent` and `equivalence`** compare two expressions in a
  variable. `equivalence` returns `(equivalent: bool, differAt: List<String>)`:
  `(x^2 - 1)/(x - 1)` against `x + 1` is equivalent but differs at `1`,
  where only the first is undefined. A comparison the engine cannot decide,
  such as `sin(x)^2 + cos(x)^2` against `1`, throws `MathSdkException` with
  `MATHSDK_STATUS_NOT_IMPLEMENTED` instead of answering wrong.
- **`solveSteps` checks its solutions.** Each real root ends the trace with
  a `verify_solution` step that substitutes it back into the equation
  (`2*4 + 3 = 11` → `11 = 11`). Code that takes the last step as the
  answer should skip `verify_solution` steps.
- **`solveSteps` names the excluded values first** when `x` is in a
  denominator: `domain_restriction`, e.g. `x/(x - 2) = 3` → `x != 2`.
  `MathStep.before` and `after` can now contain `lhs != rhs`.
- **Results read the way they are written by hand.** Polynomials come out
  highest power first and constant last: `15*x - 4` instead of
  `-4 + 15*x`, and `integral` of `2*x + 3` is `x**2 + 3*x + C`. Other sums
  keep their order, e.g. `1 - 2*sqrt(2)`.
- **Square roots are simplified.** `sqrt(72)` is `6*sqrt(2)`, and roots such
  as `1 + (-1/2)*sqrt(32)` now come out as `1 - 2*sqrt(2)`. The steps show
  it as `factor_radicand` (`sqrt(72)` → `sqrt(36*2)`) and
  `extract_square_factor` (→ `6*sqrt(2)`).
- New `no_real_roots` step in `solveSteps` when the discriminant, or the
  value of `x**2`, is negative (`sqrt(-16)` → `4*I`), so the app can say
  the equation has no real solution. The roots are still returned.
- `series` around a point other than `0` reads in powers of `(x - a)` and
  its `O` term is parenthesized: `... + O((x - 2)**3)` instead of
  `O(-2 + x**3)`.
- **Fixed: `integral` of `1/(1 + x^2)` threw
  `MATHSDK_STATUS_NOT_IMPLEMENTED`.** `1/(a + b*x**2)` with `a, b > 0` is
  now integrated as an arctangent (`inverse_trig_rule`).
- **Fixed: a step that only reorders a subtraction**, such as
  `15*x - 4` → `-4 + 15*x` labelled `subtract`, is no longer reported.
- **Fixed: `solveSteps` collapsed to a single `solve` step** for equations
  such as `1/(x^2 - 1) = 1`, whose roots it wrote as `(1/2)*sqrt(8)` while
  the solver wrote `sqrt(2)`. The `quadratic_formula` step also ends on
  simplified roots: `x = 1 - 2*sqrt(2)` instead of
  `x = (1/2)*(2 - 4*sqrt(2))`.
- New README and pub.dev topics.

## 0.3.2

- **Step traces follow the method taught in school.**
  - Quadratics name their coefficients first: the new
    `identify_coefficients` step (`x**2 - 5*x + 6 = 0` →
    `a = 1, b = -5, c = 6`) comes before the discriminant.
  - Adding or subtracting numeric fractions goes through a common
    denominator: `common_denominator`, `add_numerators` or
    `subtract_numerators`, then `simplify_fraction`.
  - A `0/0` limit of a quotient of polynomials factors out `x - a` and
    cancels it (`factor`, `cancel_common_factor`, `direct_substitution`)
    instead of expanding a series. `sin(x)/x`, `tan(x)/x`, `(exp(x) - 1)/x`,
    `log(1 + x)/x` and `(1 - cos(x))/x**2` at `0` are recognized as notable
    limits (`notable_limit`).
  - An equation with `x` in a denominator is written over a common
    denominator before clearing it, and the resulting linear equation is
    solved with both-sides steps.
- No API changes: results are the same, only the traces gain steps.

## 0.3.1

- **Equation steps now read like a student's work.** Linear equations, and
  quadratics without an `x` term, are solved by applying the same operation
  to both sides: `9*x = 9` becomes `(9*x)/9 = 9/9` and then `x = 1`, instead
  of `-9 + 9*x = 0`. New rules: `subtract_both_sides`, `add_both_sides`,
  `multiply_both_sides` (used for fractional and `-1` coefficients),
  `divide_both_sides`, `swap_sides` and `square_root_both_sides`.
- Those steps carry the new `MathStep.operand`, naming what was applied,
  such as `9`.
- Equation steps write polynomials with the highest power first
  (`x**2 - 5*x + 6`), as written by hand.

## 0.3.0

- **Step-by-step solutions for every operation.** Each call now has a
  `*Steps` variant returning the same result plus a JSON trace of
  `{before, after, rule}` steps, and a typed `*WithSteps` variant in
  `MathSdkTyped` that parses the trace into `MathStep`s:
  `substitute`, `derivative`, `solve` (`solveRootsWithSteps`),
  `solveLinearSystem` (`solveSystemWithSteps`), `limit`, `integral`,
  `series`, `matrixOp` and `odeSolveSeparable`. Rules are stable
  snake_case names such as `power_rule`, `chain_rule`, `quotient_rule`,
  `discriminant`, `quadratic_formula`, `rational_root_test`,
  `cramer_rule`, `cofactor_expansion` and `direct_substitution`. The trace
  is never empty: input outside the detailed rules gets a single step.
- `evaluateSteps` / `evaluateWithSteps` now trace any expression
  `evaluate` accepts, including symbols, constants and functions, instead
  of throwing `MATHSDK_STATUS_NOT_IMPLEMENTED` outside plain arithmetic.
  Steps that only reorder terms are no longer reported.
- **Fixed: `solve` returned roots that make a denominator zero**, such as
  `x = 1` for `(x^2 - 1)/(x - 1) = 0`. They are now discarded.
- **Fixed: `series` included the term of the same degree as its `O` term**,
  e.g. `exp(x)` with `order: 3` returned `... + (1/6)*x**3 + O(x**3)`. It now
  stops below the `O` term.
- `solve` now returns exact rational roots for cubic and higher
  polynomials when every factor has one, e.g. `1, 2, 3` for
  `x^3 - 6*x^2 + 11*x - 6 = 0` instead of nested Cardano radicals.

## 0.2.1

- **Fixed: `solve` and `solveRoots` reported no solution for equations the
  native solver cannot handle**, such as `sqrt(x) = 3` or `exp(x) = 1`, and
  dropped roots of products such as `x*sqrt(x - 1) = 0`. Equations that are
  not polynomial or rational in the variable now throw a `MathSdkException`
  with `MATHSDK_STATUS_NOT_IMPLEMENTED`.

## 0.2.0

- **Fixed: the package could not build when installed from pub.dev.** The
  Android build referenced native sources above the package directory, which
  the published archive does not contain. Gradle now downloads a prebuilt
  `libmathsdk.so` per ABI from the matching GitHub release, and still builds
  from source for `path:` dependencies on a repository checkout.
- Added `armeabi-v7a` alongside `arm64-v8a` and `x86_64`. Only the ABIs
  your build actually targets are downloaded.
- `MathSdk.open()` is now a per-isolate singleton instead of loading the
  library and resolving symbols again on every call.
- Added the `MathSdkAsync` extension: `evaluateAsync`, `derivativeAsync`,
  `solveAsync`, `integralAsync`, `seriesAsync`, and `matrixOpAsync` run on a
  background isolate so heavy symbolic work does not block the UI isolate.
- Added typed accessors so callers stop hand-parsing the native output:
  `solveRoots`, `solveSystem`, `matrix` (returning `MathMatrix`), and
  `evaluateWithSteps` (returning `MathStep`s). The raw-string methods are
  unchanged.
- Documented the `order` limits on `derivative` (1-10) and `series` (1-20),
  which the native library enforces.
- Documented the measured cost of each operation on `MathSdkAsync`, so the
  choice between the synchronous and background-isolate variants is based on
  numbers rather than guesswork.
- Prebuilt libraries are verified against the `SHA256SUMS` published with the
  release. A truncated or altered download now fails the build with a clear
  message instead of being packaged into the APK and failing at runtime.
- Prebuilt libraries are cached under the Gradle home instead of `build/`, so
  `flutter clean` no longer forces a re-download on every build.
- Fixed `MathSdk.version` reporting `0.1.0`. The version now comes from
  `pubspec.yaml` alone, instead of being repeated in the native CMake build
  and the Android Gradle build.
- A native call that reports success without writing a result now throws
  `MathSdkException` instead of dereferencing a null pointer.
- Documented `MathSdkStatus` and each of its values, plus instance lifetime
  and isolate behaviour.

## 0.1.1

Added dartdoc comments to the public API and shortened the package
description. No functional changes.

## 0.1.0

Initial release. Wraps MathSDK's native C ABI (native/include/mathsdk/math_sdk.h)
via `dart:ffi`:

- `evaluate`, `evaluateSteps` — exact expression evaluation, with a
  step-by-step reduction trace for the arithmetic subset.
- `substitute`, `evaluateNumeric` — variable substitution and numeric
  (double) evaluation.
- `derivative`, `integral`, `series`, `limit` — calculus operations, each
  documented in the native header with its exact coverage and ceiling.
- `solve`, `solveLinearSystem` — equation and linear system solving.
- `matrixOp` — determinant, inverse, transpose, add, multiply.
- `odeSolveSeparable` — separable first-order ODEs only.

Android only in this version (Gradle `externalNativeBuild` compiles the
native library from source — no prebuilt binaries are shipped or copied by
hand). iOS/desktop support is tracked separately; see the root MathSDK
repository's README for platform status.
