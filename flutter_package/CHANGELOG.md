# Changelog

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
