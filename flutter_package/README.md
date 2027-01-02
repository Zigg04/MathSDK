![MathSDK](https://raw.githubusercontent.com/Zigg04/MathSDK/main/docs/mathsdk-banner.png)

[![pub package](https://img.shields.io/pub/v/mathsdk.svg)](https://pub.dev/packages/mathsdk)
[![MIT license](https://img.shields.io/badge/license-MIT-blue.svg)](https://github.com/Zigg04/MathSDK/blob/main/LICENSE)

**MathSDK** — A native mathematical engine for symbolic computation, numerical
analysis and structured mathematical reasoning.

This package exposes it to Flutter via `dart:ffi`: equations, inequalities,
systems, derivatives, limits, integrals, series, matrices, differential equations
and the study of a function, with a step-by-step trace of how each result was
reached.

This is the Flutter binding for [MathSDK](https://github.com/Zigg04/MathSDK)
— the C ABI itself, its design constraints, and its evolution rules are
documented in that repository. This package adds nothing to the math the
native library supports; it only makes the ABI callable from Dart.

## Features

- **Exact results.** Values come back as strings, so `3/2` and `x + 1` stay
  exact instead of turning into a `double`.
- **Algebra.** Equations, also trigonometric and with letters, inequalities,
  linear systems, nonlinear systems of two equations, matrices, eigenvalues and
  eigenvectors, polynomial division, and equivalence of two expressions.
- **Calculus.** Derivatives, also implicit, limits, integrals, series and their
  convergence, separable differential equations, and the study of a function:
  domain, asymptotes, maxima and minima, concavity and inflections.
- **Numbers and graphs.** Roots in an interval, definite integrals with the digits
  that are proven right, and points of a curve ready to draw.
- **Step-by-step traces.** Every symbolic operation can also return the `MathStep`s
  that led to its result, each with `before`, `after`, and `rule`. Where there are
  several methods, such as factoring, completing the square and the quadratic
  formula, you choose one.
- **Typed results.** Roots as a `List`, systems as a `Map`, matrices with
  indexed entries, equivalence as a record.
- **Background isolates.** Async variants of the heavier operations keep the
  UI responsive.
- **Typed errors.** Failures throw a `MathSdkException` with a
  `MathSdkStatus`, never a silent error code.

## Getting started

```shell
flutter pub add mathsdk
```

Your app needs Android `minSdk` 24 or higher, and network access on the first
build to download the native library (see [Platform support](#platform-support)).

## Usage

```dart
import 'package:mathsdk/mathsdk.dart';

void main() {
  final sdk = MathSdk.open();

  print(sdk.evaluate('2 + 3 * 4')); // 14
  print(sdk.derivative(expression: 'x^3', variable: 'x')); // 3*x**2
  print(sdk.implicitDerivative(equation: 'x^2 + y^2 = 1')); // -x/y
  print(sdk.solve(equation: 'x^2 - 4 = 0', variable: 'x')); // ["2","-2"]
}
```

[SYNTAX.md](https://github.com/Zigg04/MathSDK/blob/main/docs/SYNTAX.md)
describes the expressions every call reads and writes: inputs, results, step
strings, and the parser's pitfalls.

A runnable app is in the [example](https://github.com/Zigg04/MathSDK/tree/main/flutter_package/example).

## Typed results

Several calls return JSON or a packed matrix encoding as a raw `String`,
exactly as the C ABI produced it. Typed accessors parse that for you:

```dart
sdk.solveRoots(equation: 'x^2 - 4 = 0', variable: 'x');   // ['2', '-2']
sdk.solveSystem(equations: '2*x + y = 5;x - y = 1', variables: 'x,y');
                                                          // {'x': '2', 'y': '1'}
sdk.solveSystem(equations: 'x + y = 1;2*x + 2*y = 2', variables: 'x,y');
                                                     // {'x': '-y + 1', 'y': 'y'}

sdk.solveNonlinearSystemPairs(equations: 'x*y = 6;x + y = 5', variables: 'x,y');
                                 // [{'x': '2', 'y': '3'}, {'x': '3', 'y': '2'}]

sdk.solveNumericRoots(equation: 'cos(x) = x', variable: 'x', lower: '0', upper: '1');
                                                     // [0.739085133215161]

sdk.approximateIntegral(
  expression: 'exp(-x^2)',
  variable: 'x',
  lowerBound: '0',
  upperBound: '1',
);                                    // value: '0.746824132812', digits: 12

sdk.approximateIntegrals('Integral(exp(-x^2), x, 0, 1) + 1');
                                      // value: '1.74682413281', digits: 12

sdk.sampleCurve(expression: '1/x', variable: 'x', lower: '-1', upper: '1');
// two stretches of (x: …, y: …) points, one per branch, ready to draw

sdk.solveInequalityIntervals(inequality: 'x^2 >= 4', variable: 'x');
// [(lower: '-oo', upper: '-2', lowerClosed: false, upperClosed: true),
//  (lower: '2', upper: 'oo', lowerClosed: true, upperClosed: false)]

sdk.solveTrigonometricFamilies(equation: 'sin(x) = 1/2', variable: 'x');
// [(value: '(1/6)*pi', period: '2*pi'), (value: '(5/6)*pi', period: '2*pi')]

sdk.solveTrigonometricIntervals(inequality: 'sin(x) > 1/2', variable: 'x');
// (period: '2*pi', intervals: [(lower: '(1/6)*pi', upper: '(5/6)*pi', …)])

final study = sdk.studyFunction(expression: 'x^3 - 3*x');
study.maxima;                         // [(x: '-1', y: '2')]
study.symmetry;                       // MathSymmetry.odd
study.unknown;                        // [], everything was found

sdk.solveDifferential(equation: 'Derivative(y, x) = x*y')
    .solutions.single.value;          // 'C*exp((1/2)*x**2)'

sdk.convergenceOfSeries(term: '(-1)^n/n');
// (convergence: MathConvergence.conditional,
//  test: 'alternating_series_test', sum: null)

sdk.solveParametricRoots(equation: 'sqrt(x) = a', variable: 'x');
// [(value: 'a**2', period: null, conditions: ['a >= 0'], where: {})]

sdk.solveParametricRoots(equation: 'sin(x) = a', variable: 'x');
// [(value: 'asin(a)', period: '2*pi', conditions: ['a >= -1', 'a <= 1'], where: {}),
//  (value: 'pi - asin(a)', period: '2*pi', conditions: ['a >= -1', 'a <= 1'], where: {})]

sdk.primeFactorization('360');
// [(prime: 2, exponent: 3), (prime: 3, exponent: 2), (prime: 5, exponent: 1)]

sdk.polynomialDivision(dividend: 'x^2', divisor: 'x + 1', variable: 'x');
// (quotient: 'x - 1', remainder: '1')

final eigen = sdk.eigenvaluesOf('2;2;2,1,1,2');
eigen.values.last;                    // (value: '3', multiplicity: 1, vectors: [['1', '1']])
eigen.isDiagonalizable;               // true

final inverse = sdk.matrix(operation: 'inverse', matrixA: '2;2;1,2,3,4');
inverse[(row: 0, column: 0)];                             // '-2'

sdk.equivalence(
  expressionA: '(x^2 - 1)/(x - 1)',
  expressionB: 'x + 1',
  variable: 'x',
);                                    // equivalent: true, differAt: ['1']
```

Entries stay as strings because they are exact values — `3/2` and `x + 1` do
not survive a `double`. The original `solve`, `solveLinearSystem`,
`solveNonlinearSystem`, `matrixOp`, `eigen`,
`solveNumeric`, `integralNumeric`, `evaluateIntegrals`, `sample`, `solveInequality`, `solveTrigonometric`,
`solveTrigonometricInequality`, `study`, `solveOde`, `seriesConvergence`,
`solveParametric`, `primeFactors`,
`dividePolynomials` and the `*Steps` methods still return the raw strings.

## Step-by-step traces

```dart
final (result, steps) = sdk.evaluateWithSteps('2 + 3 * 4');
steps.first.rule;                                         // 'multiply'

final (derivative, rules) = sdk.derivativeWithSteps(
  expression: '3*x^2 + sin(2*x)',
  variable: 'x',
);
rules.map((step) => step.rule);
// (power_rule, constant_multiple, constant_multiple, chain_rule, sum_rule)
```

Every symbolic operation has a step-by-step variant: `evaluateWithSteps`,
`substituteWithSteps`, `derivativeWithSteps`, `implicitDerivativeWithSteps`,
`solveRootsWithSteps`,
`solveSystemWithSteps`, `solveNonlinearSystemPairsWithSteps`,
`limitWithSteps`, `integralWithSteps`,
`seriesWithSteps`, `matrixOpWithSteps`, `determinantWithSteps`,
`odeSolveSeparableWithSteps`,
`solveInequalityIntervalsWithSteps`, `solveTrigonometricFamiliesWithSteps`,
`solveTrigonometricIntervalsWithSteps`, `studyFunctionWithSteps`,
`eigenvaluesOfWithSteps`,
`solveDifferentialWithSteps`, `convergenceOfSeriesWithSteps`,
`solveParametricRootsWithSteps`,
`primeFactorizationWithSteps` and `polynomialDivisionWithSteps`.
Each returns exactly what the plain call returns, plus the `MathStep`s that
led there. The raw `*Steps` methods return the trace as JSON.
`solveSystemWithSteps` uses Cramer's rule with two variables and Gauss-Jordan
elimination with more, or the `method` it is given: `MathSystemMethod.gaussJordan`,
`cramer`, `elimination` or `substitution`.

### Choosing the method

`solveRootsWithSteps`, `limitWithSteps`, `integralWithSteps` and
`determinantWithSteps` also take a `method`. The result is the same, and the steps
are those of the method:

```dart
final (roots, steps) = sdk.solveRootsWithSteps(
  equation: 'x^2 + 5*x + 6 = 0',
  variable: 'x',
  method: MathQuadraticMethod.factoring,
);
steps.first.after;                          // '2*3 = 6, 2 + 3 = 5'
```

| Call | `method` |
| --- | --- |
| `solveRootsWithSteps`, of the second degree | `MathQuadraticMethod.factoring`, `completingSquare`, `quadraticFormula` |
| `limitWithSteps` | `MathLimitMethod.factoring`, `conjugate`, `highestPower`, `notableLimit`, `lhopital` |
| `integralWithSteps` | `MathIntegralMethod.substitution`, `byParts`, `partialFractions`, `expansion` |
| `determinantWithSteps` | `MathDeterminantMethod.sarrus`, `cofactors`, `rowReduction` |

A method that does not solve the problem, such as factoring for `x^2 - 2 = 0`, throws
`MATHSDK_STATUS_NOT_IMPLEMENTED`. To know which ones to offer, ask for each.

### Values to lay out

Some steps carry values to lay out yourself in `MathStep.data`, a sealed
`MathStepData`: `MathCoefficients` and `MathDiscriminant` in a quadratic,
`MathColumnAddition` and `MathColumnSubtraction` for column arithmetic,
`MathFreeVariables` in a system, `MathSignTable` in an inequality,
`MathReferenceAngle` in a trigonometric equation, `MathLongDivision` where
one polynomial is divided by another, `MathIntegrationByParts` in an
integration by parts, `MathOneSidedLimit` in a limit at the edge of the
domain and in a definite integral, and `MathSingularPoint` in the latter. In a
limit there are also `MathLhopital`, `MathInfiniteQuotient`, `MathLimitParts`,
`MathHighestPower`, `MathSqueezeBounds` and `MathSqueezedLimit`; in the study of
a function, `MathPointData`, `MathSymmetryData`, `MathDiscontinuityData` and
`MathObliqueAsymptote`; and in a series, `MathSeriesTest`; and with matrices, `MathAugmentedMatrix`,
`MathRowOperation`, `MathDiagonal` and `MathEigenspace`. With a chosen method there
are `MathFactorPair`, `MathAreaModel`, `MathSquaredTerms` and `MathCompletedSquare` in
a quadratic, `MathDiagonalProducts` in Sarrus's rule, and `MathJoinedConstant` in an
integral. It is `null` on the rest.

A definite integral that diverges has no result, but it has steps:

```dart
try {
  sdk.integralWithSteps(
    expression: '1/x',
    variable: 'x',
    lowerBound: '-1',
    upperBound: '1',
  );
} on MathSdkDivergentIntegralException catch (error) {
  for (final step in error.steps) {
    print('${step.rule}: ${step.before} -> ${step.after}');
  }
}
```

An integrand that is not real between the bounds, such as `sqrt(x)` from `-1`
to `1`, throws a plain `MathSdkException` with the same status.

A system without a solution and a matrix without an inverse have steps too, in a
`MathSdkNoAnswerException`.

`MathStep.context` places a step of `evaluateWithSteps` or
`substituteWithSteps` in the whole expression, with the range that changed,
and `MathStep.parts` lists the earlier steps a derivative or integral rule
combines.

```dart
final (_, steps) = sdk.solveInequalityIntervalsWithSteps(
  inequality: '(x - 1)/(x + 2) <= 0',
  variable: 'x',
);
for (final step in steps) {
  if (step.data case MathSignTable(:final intervals)) {
    intervals.first;
    // (interval: '(-oo, -2)', test: '-3', sign: MathSign.positive)
  }
}
```

## Errors

Every call throws a `MathSdkException` (carrying a typed `MathSdkStatus`) on
failure instead of returning an error code. Check `status` to distinguish
"not supported by this rule set" from a genuine input error:

```dart
try {
  sdk.integral(expression: input, variable: 'x');
} on MathSdkException catch (error) {
  if (error.status == MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED) {
    // Valid input, outside this version's supported rule set.
  } else {
    // Parse error, domain error, division by zero, ...
  }
}
```

## Running off the UI isolate

Every method on `MathSdk` is synchronous and runs on the calling thread.
Heavy symbolic work can take long enough to drop frames. The `MathSdkAsync`
extension runs the heavier operations on a background isolate:

```dart
final result = await sdk.integralAsync(expression: 'x^2', variable: 'x');
```

`evaluateAsync`, `derivativeAsync`, `solveAsync`, `solveNumericAsync`,
`integralAsync`, `integralNumericAsync`, `evaluateIntegralsAsync`, `seriesAsync`,
and `matrixOpAsync` are available. For cheap calls the
synchronous method is faster — spawning an isolate costs more than the math.

## Instances and isolates

`MathSdk.open()` returns the same instance every time within an isolate, so
calling it repeatedly is free. There is nothing to close: the native library
stays loaded for the life of the process, and every method frees the native
memory it allocates before returning, including when it throws.

A `MathSdk` is not sendable across isolates. Call `MathSdk.open()` again
inside the isolate — the native library is thread-safe and shared.

## Platform support

Android only in this version, for `arm64-v8a`, `armeabi-v7a`, and `x86_64`,
with `minSdk` 24. iOS is not yet validated; see the
[MathSDK repository](https://github.com/Zigg04/MathSDK#verified-targets) for
current platform status.

The native library is not bundled in this package. When your app builds,
Gradle downloads the prebuilt `libmathsdk.so` for each ABI from the matching
[GitHub release](https://github.com/Zigg04/MathSDK/releases) — no NDK or
CMake toolchain needed, and no multi-minute SymEngine compile. Your build
machine needs network access on the first build.

Each library is checked against the `SHA256SUMS` published with the release,
so a truncated or altered download fails the build instead of reaching your
users' devices. Verified libraries are cached under the Gradle home and
shared across projects, so `flutter clean` does not force a re-download.

If you depend on MathSDK by `path:` from a checkout of the repository, the
native sources are present and Gradle compiles them from source instead, so
local native changes are picked up.

## Coverage and known limitations

[COVERAGE.md](https://github.com/Zigg04/MathSDK/blob/main/docs/COVERAGE.md) lists
what is solved and what is not yet, by kind of problem.

Every function documents its exact coverage and ceiling in
[`math_sdk.h`](https://github.com/Zigg04/MathSDK/blob/main/native/include/mathsdk/math_sdk.h)
— for example, `integral` covers a table of rules (powers, exp/log,
trigonometric, hyperbolic and inverse functions, roots of quadratics,
substitution, integration by parts, polynomial division, partial fractions)
verified by differentiating the result back, not a general symbolic
integrator. Read the header comment for the function you're calling before
assuming it covers your case;
`MATHSDK_STATUS_NOT_IMPLEMENTED` means exactly that — outside this version's
supported rule set — not a bug.

## More information

- [Changelog](https://github.com/Zigg04/MathSDK/blob/main/flutter_package/CHANGELOG.md)
- [Expression syntax](https://github.com/Zigg04/MathSDK/blob/main/docs/SYNTAX.md)
- [Issue tracker](https://github.com/Zigg04/MathSDK/issues)
- License: MIT. The native library statically links SymEngine (MIT),
  Boost (Boost Software License 1.0) and, on Android, mimalloc (MIT); see
  [THIRD_PARTY_NOTICES.md](https://github.com/Zigg04/MathSDK/blob/main/THIRD_PARTY_NOTICES.md).
