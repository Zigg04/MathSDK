![MathSDK](docs/mathsdk-banner.png)

[![pub package](https://img.shields.io/pub/v/mathsdk.svg)](https://pub.dev/packages/mathsdk)
[![MIT license](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

**MathSDK** — A native mathematical engine for symbolic computation, numerical
analysis and structured mathematical reasoning.

It is written in C++ and can be embedded in any app. SymEngine is the primary
symbolic core. Capabilities not provided by SymEngine are implemented as C++
modules inside this SDK, without a Python or SymPy runtime fallback.

Every symbolic operation can also return the steps that led to its result, as
`{before, after, rule}` records, so an app can show the work and not only the
answer. MathSDK answers only what it can check; the rest is
`MATHSDK_STATUS_NOT_IMPLEMENTED`.

## Features

- Exact evaluation of arithmetic, fractions, powers, roots, constants and
  symbolic expressions
- Substitution and numeric evaluation, up to 100 digits
- Derivatives of order 1 to 10, implicit derivatives, one- or two-sided limits,
  indefinite and definite integrals, Taylor/Laurent series
- Definite integrals in decimals, with the digits that are proven right, also
  without an elementary antiderivative
- The study of a function: domain, symmetry, discontinuities, asymptotes, where
  it grows, maxima and minima, concavity and inflections
- Single-variable equations, also trigonometric, with letters, and in decimals in
  an interval; linear systems, and nonlinear ones of two equations
- Inequalities, also those that repeat, such as `sin(x) > 1/2`
- Convergence of series, with the test that decides
- Separable first-order differential equations, with an initial condition
- Determinant, inverse, transpose, addition and multiplication of matrices,
  Gauss-Jordan elimination, eigenvalues and eigenvectors
- Long division of polynomials and prime factors
- Points of a curve, ready to draw
- Equivalence of two expressions, including the values where only one of them
  is defined
- A step-by-step trace for every symbolic operation, by the method you choose where
  there are several: factoring, completing the square or the quadratic formula,
  Sarrus's rule or cofactors, and the ways to do a limit, an integral or a linear
  system
- A stable, exception-free C ABI that any language with a C FFI can call

## Quick start (Flutter)

```shell
flutter pub add mathsdk
```

```dart
import 'package:mathsdk/mathsdk.dart';

void main() {
  final sdk = MathSdk.open();

  print(sdk.evaluate('2 + 3 * 4')); // 14
  print(sdk.derivative(expression: 'x^3', variable: 'x')); // 3*x**2
  print(sdk.solveRoots(equation: 'x^2 - 4 = 0', variable: 'x')); // [2, -2]
}
```

The [package README](flutter_package/README.md) covers typed results, step
traces, errors and running off the UI isolate.

## Architecture

```text
Any host application (Dart, Kotlin, Swift, C++, ...)
    |
    | FFI / direct linkage
    v
Public C ABI: native/include/mathsdk/math_sdk.h
    |
    v
C++ facade: native/src/math_sdk.cpp
    |
    +-- SymEngine (private symbolic core)
    +-- MathSDK C++ modules (added only when product scope needs them)
```

Only the C ABI is stable and public. SymEngine types, exceptions, allocation,
and headers never cross the SDK boundary. Each returned string is owned by the
caller and released with `math_sdk_free_string`.

The build produces one shared library on Android and desktop. On Apple
platforms it produces a static library meant to be linked into a host app and
opened through the platform's own dynamic-library APIs (e.g. Dart's
`DynamicLibrary.process()`).

## Current API

| Function | What it does |
| --- | --- |
| `math_sdk_version` | Returns the SDK's version string. |
| `math_sdk_evaluate` | Parses and canonicalizes an exact expression (arithmetic, fractions, powers, roots, constants, symbolic expressions). |
| `math_sdk_evaluate_steps` | `math_sdk_evaluate`, plus a JSON reduction trace of the steps taken. |
| `math_sdk_substitute` | Substitutes a symbol with a value (numeric or symbolic), then canonicalizes. |
| `math_sdk_evaluate_numeric` | Evaluates to a `double`. |
| `math_sdk_evaluate_digits` | Evaluates to 1–100 significant digits, computed at two precisions so that no digit shown is noise. |
| `math_sdk_derivative` | Derivative with respect to a symbol, of order 1 to 10. |
| `math_sdk_implicit_derivative` | First or second derivative of a variable that an equation relates to another, such as `-x/y` for `x**2 + y**2 = 1`. |
| `math_sdk_solve` | Single-variable equation solving: polynomial and rational equations, and those with roots, absolute values, exponentials and logarithms, such as `sqrt(x + 7) = x - 5` or `sqrt(x) + sin(x) = 1`; finite root sets only. |
| `math_sdk_solve_parametric` | Solves an equation with letters, such as `sqrt(x) = a`, `sin(x) = a`, `x*exp(x) = a`, `x**3 + a*x = b` or `x**4 + a*x = 3`, and gives the conditions on them that each solution needs, such as `a >= 0`. |
| `math_sdk_solve_numeric` | Real roots of any equation in an interval, as decimals with 15 significant digits, where `math_sdk_solve` has no exact roots. |
| `math_sdk_sample` | Points of a curve between two bounds, in stretches ready to draw: broken where the curve does not exist and at asymptotes, with more points where it bends. |
| `math_sdk_solve_inequality` | Inequalities with `<`, `<=`, `>` or `>=`, polynomial, rational or with roots, absolute values, exponentials and logarithms, such as `sqrt(x) < 2` or `2**x > 8`, as a JSON array of intervals with exact bounds. |
| `math_sdk_solve_trigonometric_inequality` | An inequality that repeats, such as `sin(x) > 1/2`, as its period and the intervals of one turn. |
| `math_sdk_study` | What a function does: domain, symmetry, intercepts, discontinuities, asymptotes, where it grows, maxima and minima, concavity and inflections. |
| `math_sdk_solve_trigonometric` | General solution of an equation in one of `sin`, `cos` or `tan` of `a*x + b`, or that reduces to one, such as `sin(2*x) = cos(x)` or `sqrt(sin(x)) + cos(x) = 1`, as families `value + k*period`. |
| `math_sdk_solve_linear_system` | Linear systems; with rational coefficients, also those without a unique solution, by Gauss-Jordan elimination (each free variable maps to itself; an inconsistent system is `MATHSDK_STATUS_DOMAIN_ERROR`). |
| `math_sdk_solve_nonlinear_system` | Real solutions of two equations in two variables that do not have to be linear, such as `x**2 + y**2 = 25; x*y = 12`, by elimination or substitution, as a JSON array of pairs. |
| `math_sdk_limit` | Limit of an expression at a point, one- or two-sided, or at an infinity. |
| `math_sdk_integral` | Indefinite or definite integral over a fixed rule table (powers, exp/log, trigonometric, hyperbolic and inverse functions, roots of quadratics, substitution, integration by parts, polynomial division, partial fractions; absolute values between bounds), verified by differentiating the result back. A definite value is also checked by numerical integration. Bounds may be `oo` or `-oo`; an integral that diverges or runs where the integrand is not real is `MATHSDK_STATUS_DOMAIN_ERROR`, and its `_steps` variant explains why it diverges. |
| `math_sdk_integral_numeric` | A definite integral in decimals, also without an elementary antiderivative, such as that of `exp(-x**2)`, with the number of digits that are proven right. |
| `math_sdk_evaluate_integrals` | An expression with definite integrals in decimals, such as `Integral(exp(-x**2), x, 0, 1) + 1`, with the number of digits that are proven right. |
| `math_sdk_series` | Taylor/Laurent expansion of an expression around a point. |
| `math_sdk_matrix_op` | Determinant, inverse, transpose, addition, multiplication on dense matrices. The inverse of a singular matrix is `MATHSDK_STATUS_DOMAIN_ERROR`. |
| `math_sdk_eigen` | Characteristic polynomial, eigenvalues and eigenvectors of a matrix up to 8x8 with rational entries, and whether it is diagonalizable. |
| `math_sdk_ode_solve_separable` | Closed-form solution of a separable first-order ODE. |
| `math_sdk_ode_solve` | A separable first-order equation as it is written, such as `Derivative(y, x) = x*y`, solved for `y`, with an optional initial condition. |
| `math_sdk_series_convergence` | Whether a series converges, absolutely or not, the test that decides, and the sum of geometric and telescoping ones. |
| `math_sdk_prime_factors` | Prime factorization of an integer from 1 to 10¹². |
| `math_sdk_divide_polynomials` | Quotient and remainder of two polynomials, with the layout of the long division in the steps. |
| `math_sdk_solve_linear_system_method_steps` | The steps of a system by `gauss_jordan` or `cramer`, or, with two equations in two variables, by `elimination` or `substitution`. |
| `math_sdk_solve_method_steps` | The steps of an equation of the second degree by `factoring`, `completing_square` or `quadratic_formula`. |
| `math_sdk_limit_method_steps` | The steps of an indeterminate form by `factoring`, `conjugate`, `highest_power`, `notable_limit` or `lhopital`. |
| `math_sdk_integral_method_steps` | The steps of an integral by `substitution`, `by_parts`, `partial_fractions` or `expansion`. |
| `math_sdk_determinant_method_steps` | The steps of a determinant by `sarrus`, `cofactors` or `row_reduction`. |
| `math_sdk_*_steps` | A step-by-step variant of each of these operations (`substitute`, `derivative`, `implicit_derivative`, `solve`, `solve_parametric`, `solve_linear_system`, `solve_nonlinear_system`, `solve_inequality`, `solve_trigonometric_inequality`, `solve_trigonometric`, `study`, `limit`, `integral`, `series`, `matrix_op`, `eigen`, `ode_solve_separable`, `ode_solve`, `series_convergence`, `prime_factors`, `divide_polynomials`) that returns the same result plus a JSON array of `{before, after, rule}` steps. |
| `math_sdk_equivalent` | Whether two expressions take the same value where both are defined, and the values where only one of them is defined. |
| `math_sdk_free_string` | Releases a string returned by any of the above. |

## Documentation

- [`docs/COVERAGE.md`](docs/COVERAGE.md) — what is solved and what is not yet, by
  kind of problem. `native/tests/check_coverage.py` runs every call of it.
- [`native/include/mathsdk/math_sdk.h`](native/include/mathsdk/math_sdk.h) —
  each function's exact coverage, ceiling, and error behavior, as a comment
  directly above its declaration. Read that comment before assuming a
  function covers your case.
- [`docs/SYNTAX.md`](docs/SYNTAX.md) — the expressions every function reads
  and writes, including the step strings and the parser's pitfalls.
- [`docs/CONSUMERS.md`](docs/CONSUMERS.md) — conventions for any consumer of
  the C ABI: ownership rules, status-code translation, and what not to depend
  on.
- [`CHANGELOG.md`](CHANGELOG.md) — what each release added and what it
  deliberately left out.
- [`validation/README.md`](validation/README.md) — cross-platform toolchain
  findings and dependency setup.

## Language bindings

MathSDK exposes nothing beyond the C ABI in `native/include/mathsdk/math_sdk.h`
— any host capable of calling a C function can consume it without
modification. This repository maintains one official binding:

- **Flutter/Dart** — [`flutter_package/`](flutter_package/), published on
  pub.dev as [`mathsdk`](https://pub.dev/packages/mathsdk). It is a federated
  Flutter plugin (`ffiPlugin: true`). Installed from pub.dev, its Android
  build downloads the prebuilt `libmathsdk.so` for each ABI from the matching
  [GitHub release](https://github.com/Zigg04/MathSDK/releases) and checks it
  against the release's `SHA256SUMS`. Used as a `path:` dependency from a
  checkout of this repository, it compiles the native library from source
  with CMake instead. See its README for usage and the current platform
  support matrix.

To write a binding for another language or framework (JNI/Kotlin, Swift via a
bridging header, direct C++ linkage, ...), follow
[`docs/CONSUMERS.md`](docs/CONSUMERS.md).

## Build from source

Install the pinned dependencies as described in
[`validation/README.md`](validation/README.md), then configure the SDK from
the repository root.

Windows x64:

```powershell
$cmake = "$env:LOCALAPPDATA\Android\Sdk\cmake\3.22.1\bin\cmake.exe"
& $cmake -S . -B .build\sdk\windows-x64 `
  -G 'Visual Studio 17 2022' -A x64
& $cmake --build .build\sdk\windows-x64 `
  --config Release --target mathsdk_test --parallel
& "$env:LOCALAPPDATA\Android\Sdk\cmake\3.22.1\bin\ctest.exe" `
  --test-dir .build\sdk\windows-x64 `
  -C Release --output-on-failure
```

Compare that build with [mpmath](https://mpmath.org), which needs Python 3.10 or
later:

```powershell
python -m pip install mpmath
python native\tests\compare_mpmath.py --seed 7
python native\tests\check_coverage.py
python native\tests\compare_mpmath.py --case solve "x**2/x = 0" x
```

It asks for about 1,400 random answers and checks each one numerically, without
MathSDK: that every solution solves the equation as it was typed and that none
is missing. It takes about a minute and exits with 1 when an answer is false,
misses a solution, crashes or hangs. `unsolved` counts
`MATHSDK_STATUS_NOT_IMPLEMENTED`, and `unchecked` the answers it could not
decide. It checks the steps of a chosen method one by one; of the others, only that
they come with the same result.
Run it with `--self-test` after changing the script.

Android, repeated for each ABI (`arm64-v8a`, `armeabi-v7a`, `x86_64`):

```powershell
$sdk = "$env:LOCALAPPDATA\Android\Sdk"
$cmake = "$sdk\cmake\3.22.1\bin\cmake.exe"
$ndk = "$sdk\ndk\28.2.13676358"
$abi = 'arm64-v8a'
& $cmake -S . -B ".build\sdk\android-$abi" -G Ninja `
  -DCMAKE_TOOLCHAIN_FILE="$ndk\build\cmake\android.toolchain.cmake" `
  -DANDROID_ABI=$abi -DANDROID_PLATFORM=android-24 `
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
& $cmake --build ".build\sdk\android-$abi" `
  --target mathsdk_test --parallel
```

## Verified targets

| Target | Native library | Consumed end-to-end |
| --- | --- | --- |
| Windows x64 | Pass | Pass (native test suite) |
| Linux x64 | Pass | Pass (native and Dart test suites, in CI) |
| Android `arm64-v8a` | Pass | Pass (via `flutter_package`, packaged into a running app) |
| Android `armeabi-v7a` | Pass | Pass (native test suite, on a phone) |
| Android `x86_64` | Pass | Pass (via `flutter_package`, packaged into a running app) |
| iOS device/simulator | Pending macOS/Xcode | Pending |

The Android library exports only the `math_sdk_*` functions declared in the
public header and depends only on `libm.so`, `libdl.so`, and `libc.so`.

## Design constraints

- SymEngine `v0.14.0`, Boost `1.80.0` and mimalloc `v3.7.3` remain pinned.
- On Android, C++ allocations go through mimalloc; other platforms use the
  system allocator.
- `boostmp` is the only integer backend; GMP is not part of the runtime.
- SymEngine is built thread-safe and linked statically into MathSDK.
- The exported ABI is C-compatible and exception-free.
- New mathematical modules stay private C++ code until a product operation
  requires a new C function.
- Android and iOS contain no Python or SymPy fallback.

## Evolution rules

- Public functions represent product operations such as `evaluate` or `solve`;
  the API does not mirror SymEngine's class hierarchy.
- The C++ facade owns input validation, exception translation, and output
  allocation. Mathematical modules do not know about any particular host
  runtime or FFI mechanism.
- Modules remain stateless unless measurements show that a persistent native
  context is necessary.
- There is no internal plugin registry or generic command dispatcher. A module
  and a C function are added only for a confirmed calculator capability.
- ABI additions are backward compatible; existing status values and function
  signatures are never repurposed.

## License

MIT — see [`LICENSE`](LICENSE). MathSDK statically links SymEngine (MIT),
Boost (Boost Software License 1.0) and, on Android, mimalloc (MIT); their
notices are reproduced in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
