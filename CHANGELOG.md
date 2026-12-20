# Changelog

All notable changes to MathSDK are documented in this file.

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
