![MathSDK](https://raw.githubusercontent.com/Zigg04/MathSDK/main/docs/mathsdk-banner.png)

[![pub package](https://img.shields.io/pub/v/mathsdk.svg)](https://pub.dev/packages/mathsdk)
[![MIT license](https://img.shields.io/badge/license-MIT-blue.svg)](https://github.com/Zigg04/MathSDK/blob/main/LICENSE)

A native symbolic math engine (SymEngine-backed) exposed to Flutter via
`dart:ffi`. Exact evaluation, substitution, derivatives, equation solving,
limits, integrals, series, matrices, and separable ODEs — each with a
step-by-step trace of how the result was reached.

This is the Flutter binding for [MathSDK](https://github.com/Zigg04/MathSDK)
— the C ABI itself, its design constraints, and its evolution rules are
documented in that repository. This package adds nothing to the math the
native library supports; it only makes the ABI callable from Dart.

## Features

- **Exact results.** Values come back as strings, so `3/2` and `x + 1` stay
  exact instead of turning into a `double`.
- **Calculus and algebra.** Evaluation, substitution, numeric evaluation,
  derivatives, limits, integrals, series, single-variable equations, linear
  systems, matrix operations, separable ODEs, and equivalence of two
  expressions.
- **Step-by-step traces.** Every operation can also return the `MathStep`s
  that led to its result, each with `before`, `after`, and `rule`.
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
  print(sdk.solve(equation: 'x^2 - 4 = 0', variable: 'x')); // ["-2","2"]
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

sdk.solveNumericRoots(equation: 'cos(x) = x', variable: 'x', lower: '0', upper: '1');
                                                     // [0.739085133215161]

sdk.sampleCurve(expression: '1/x', variable: 'x', lower: '-1', upper: '1');
// two stretches of (x: …, y: …) points, one per branch, ready to draw

sdk.solveInequalityIntervals(inequality: 'x^2 >= 4', variable: 'x');
// [(lower: '-oo', upper: '-2', lowerClosed: false, upperClosed: true),
//  (lower: '2', upper: 'oo', lowerClosed: true, upperClosed: false)]

sdk.solveTrigonometricFamilies(equation: 'sin(x) = 1/2', variable: 'x');
// [(value: '(1/6)*pi', period: '2*pi'), (value: '(5/6)*pi', period: '2*pi')]

sdk.primeFactorization('360');
// [(prime: 2, exponent: 3), (prime: 3, exponent: 2), (prime: 5, exponent: 1)]

sdk.polynomialDivision(dividend: 'x^2', divisor: 'x + 1', variable: 'x');
// (quotient: 'x - 1', remainder: '1')

final inverse = sdk.matrix(operation: 'inverse', matrixA: '2;2;1,2,3,4');
inverse[(row: 0, column: 0)];                             // '-2'

sdk.equivalence(
  expressionA: '(x^2 - 1)/(x - 1)',
  expressionB: 'x + 1',
  variable: 'x',
);                                    // equivalent: true, differAt: ['1']
```

Entries stay as strings because they are exact values — `3/2` and `x + 1` do
not survive a `double`. The original `solve`, `solveLinearSystem`, `matrixOp`,
`solveNumeric`, `sample`, `solveInequality`, `solveTrigonometric`, `primeFactors`,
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

Every operation has a step-by-step variant: `evaluateWithSteps`,
`substituteWithSteps`, `derivativeWithSteps`, `solveRootsWithSteps`,
`solveSystemWithSteps`, `limitWithSteps`, `integralWithSteps`,
`seriesWithSteps`, `matrixOpWithSteps`, `odeSolveSeparableWithSteps`,
`solveInequalityIntervalsWithSteps`, `solveTrigonometricFamiliesWithSteps`,
`primeFactorizationWithSteps` and `polynomialDivisionWithSteps`.
Each returns exactly what the plain call returns, plus the `MathStep`s that
led there. The raw `*Steps` methods return the trace as JSON.
`solveSystemWithSteps` uses Cramer's rule, or the `method` it is given:
`MathSystemMethod.elimination` or `MathSystemMethod.substitution`.

Some steps carry values to lay out yourself in `MathStep.data`, a sealed
`MathStepData`: `MathCoefficients` and `MathDiscriminant` in a quadratic,
`MathColumnAddition` and `MathColumnSubtraction` for column arithmetic,
`MathFreeVariables` in a system, `MathSignTable` in an inequality,
`MathReferenceAngle` in a trigonometric equation, `MathLongDivision` where
one polynomial is divided by another, and `MathOneSidedLimit` and
`MathSingularPoint` in a definite integral. It is `null` on the rest.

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

`evaluateAsync`, `derivativeAsync`, `solveAsync`, `integralAsync`,
`seriesAsync`, and `matrixOpAsync` are available. For cheap calls the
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
- License: MIT. The native library statically links SymEngine (MIT) and
  Boost (Boost Software License 1.0); see
  [THIRD_PARTY_NOTICES.md](https://github.com/Zigg04/MathSDK/blob/main/THIRD_PARTY_NOTICES.md).
