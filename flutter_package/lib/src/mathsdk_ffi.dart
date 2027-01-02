import 'dart:ffi';
import 'dart:io';
import 'dart:isolate';

import 'package:ffi/ffi.dart';

import 'bindings_generated.dart';
import 'mathsdk_exception.dart';

extension on String {
  Pointer<Char> toNativeChar() => toNativeUtf8(allocator: calloc).cast<Char>();
}

extension on Pointer<Char> {
  /// Reads a native UTF-8 string. Throws instead of dereferencing null, so a
  /// native contract violation surfaces as a Dart exception, not a segfault.
  String readDartString() {
    if (this == nullptr) {
      throw const MathSdkException(
        status: MathSdkStatus.MATHSDK_STATUS_INTERNAL_ERROR,
        message: 'MathSDK returned OK but wrote no result string.',
      );
    }
    return cast<Utf8>().toDartString();
  }
}

/// Idiomatic Dart wrapper over the MathSDK native C ABI.
///
/// Translates every call into a Dart value or a [MathSdkException].
///
/// There is nothing to close. The native library stays loaded for the life
/// of the process, and each method frees the native memory it allocates
/// before returning, including when it throws.
///
/// ## Isolates
///
/// [MathSdk.open] returns the same instance every time within one isolate,
/// so calling it repeatedly is free. Each isolate gets its own instance —
/// do not pass a [MathSdk] across isolate boundaries, it is not sendable.
/// Call [MathSdk.open] again inside the isolate instead; the underlying
/// native library is thread-safe and shared.
///
/// ## Blocking
///
/// Every method here is synchronous and runs on the calling thread. Heavy
/// symbolic work (high-order [series], large [matrixOp], [integral]) can
/// take long enough to drop frames if called on the UI isolate. Use the
/// [MathSdkAsync] extension to run those on a background isolate.
final class MathSdk {
  MathSdk._(this._bindings);

  static MathSdk? _instance;

  /// Returns this isolate's [MathSdk], loading the native library on first
  /// call. Subsequent calls in the same isolate return the same instance.
  factory MathSdk.open() =>
      _instance ??= MathSdk._(MathSdkBindings(_openLibrary()));

  final MathSdkBindings _bindings;

  static DynamicLibrary _openLibrary() {
    if (Platform.isAndroid || Platform.isLinux) {
      return DynamicLibrary.open('libmathsdk.so');
    }
    if (Platform.isWindows) {
      return DynamicLibrary.open('mathsdk.dll');
    }
    if (Platform.isIOS || Platform.isMacOS) {
      return DynamicLibrary.process();
    }
    throw UnsupportedError('MathSDK is not available on this platform.');
  }

  /// The linked native MathSDK's version string.
  String get version => _bindings.math_sdk_version().readDartString();

  /// Parses and canonicalizes an exact expression (arithmetic, fractions,
  /// powers, roots, constants, symbolic expressions).
  String evaluate(String expression) {
    return _withOneStringResult(
      expression,
      (nativeExpression, resultOut, errorOut) =>
          _bindings.math_sdk_evaluate(nativeExpression, resultOut, errorOut),
    );
  }

  /// [evaluate], plus a JSON reduction trace of the steps taken to reach the
  /// result.
  (String result, String stepsJson) evaluateSteps(String expression) {
    final nativeExpression = expression.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final stepsOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_evaluate_steps(
        nativeExpression,
        resultOut,
        stepsOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return (
        resultOut.value.readDartString(),
        stepsOut.value.readDartString(),
      );
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(stepsOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(resultOut);
      calloc.free(stepsOut);
      calloc.free(errorOut);
    }
  }

  /// Replaces every occurrence of [variable] in [expression] with [value]
  /// (numeric or symbolic), then canonicalizes the result.
  String substitute({
    required String expression,
    required String variable,
    required String value,
  }) {
    final nativeExpression = expression.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativeValue = value.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_substitute(
        nativeExpression,
        nativeVariable,
        nativeValue,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(nativeVariable);
      calloc.free(nativeValue);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Evaluates [expression] to a [double]. No arbitrary precision — this
  /// build has no MPFR.
  double evaluateNumeric(String expression) {
    final nativeExpression = expression.toNativeChar();
    final resultOut = calloc<Double>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_evaluate_numeric(
        nativeExpression,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value;
    } finally {
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Derivative of [expression] with respect to [variable], of the given
  /// [order].
  ///
  /// [order] must be between 1 and 10; anything else throws a
  /// [MathSdkException] with [MathSdkStatus.MATHSDK_STATUS_INVALID_ARGUMENT].
  String derivative({
    required String expression,
    required String variable,
    int order = 1,
  }) {
    final nativeExpression = expression.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_derivative(
        nativeExpression,
        nativeVariable,
        order,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(nativeVariable);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// The derivative of [dependent] with respect to [variable] where [equation]
  /// relates the two, such as `-x/y` for `x^2 + y^2 = 1`. With [order] 2, the
  /// second one: `-1/y**3`. Any other letter is a constant.
  ///
  /// Throws a [MathSdkException] with
  /// [MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR] when [dependent] is not in the
  /// equation, and with [MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED] when no
  /// point of the curve is found where it has a derivative, as in
  /// `x^2 + y^2 = -1`.
  String implicitDerivative({
    required String equation,
    String variable = 'x',
    String dependent = 'y',
    int order = 1,
  }) {
    final nativeEquation = equation.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativeDependent = dependent.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_implicit_derivative(
        nativeEquation,
        nativeVariable,
        nativeDependent,
        order,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeEquation);
      calloc.free(nativeVariable);
      calloc.free(nativeDependent);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Solves a single-variable [equation] for [variable]. Finite root sets
  /// only.
  String solve({required String equation, required String variable}) {
    final nativeEquation = equation.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_solve(
        nativeEquation,
        nativeVariable,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeEquation);
      calloc.free(nativeVariable);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Solves a linear system of [equations] for [variables]. Without a unique
  /// solution, each free variable maps to itself; with none it throws. With
  /// letters in the coefficients, it holds where their determinant is not 0.
  String solveLinearSystem({
    required String equations,
    required String variables,
  }) {
    final nativeEquations = equations.toNativeChar();
    final nativeVariables = variables.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_solve_linear_system(
        nativeEquations,
        nativeVariables,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeEquations);
      calloc.free(nativeVariables);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// The real solutions of a system of two [equations] in two [variables] that
  /// does not have to be linear, as a JSON array with an object for each one.
  String solveNonlinearSystem({
    required String equations,
    required String variables,
  }) {
    final nativeEquations = equations.toNativeChar();
    final nativeVariables = variables.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_solve_nonlinear_system(
        nativeEquations,
        nativeVariables,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeEquations);
      calloc.free(nativeVariables);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Limit of [expression] as [variable] approaches [target]. [direction] is `0` for two-sided, negative for
  /// left-sided, positive for right-sided. Two-sided, where the expression only
  /// has values on one side, as `sqrt(x)` at `0`, it is the limit from that one.
  String limit({
    required String expression,
    required String variable,
    required String target,
    int direction = 0,
  }) {
    final nativeExpression = expression.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativeTarget = target.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_limit(
        nativeExpression,
        nativeVariable,
        nativeTarget,
        direction,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(nativeVariable);
      calloc.free(nativeTarget);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Indefinite integral of [expression] with respect to [variable], or
  /// the definite integral when both [lowerBound] and [upperBound] are
  /// given. Verified by differentiating the result back.
  String integral({
    required String expression,
    required String variable,
    String? lowerBound,
    String? upperBound,
  }) {
    final nativeExpression = expression.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativeLower = lowerBound?.toNativeChar();
    final nativeUpper = upperBound?.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_integral(
        nativeExpression,
        nativeVariable,
        nativeLower ?? nullptr,
        nativeUpper ?? nullptr,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(nativeVariable);
      if (nativeLower != null) calloc.free(nativeLower);
      if (nativeUpper != null) calloc.free(nativeUpper);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Taylor/Laurent expansion of [expression] around [aroundPoint], up to
  /// the given [order].
  ///
  /// [order] must be between 1 and 20; anything else throws a
  /// [MathSdkException] with [MathSdkStatus.MATHSDK_STATUS_INVALID_ARGUMENT].
  String series({
    required String expression,
    required String variable,
    required String aroundPoint,
    int order = 4,
  }) {
    final nativeExpression = expression.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativePoint = aroundPoint.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_series(
        nativeExpression,
        nativeVariable,
        nativePoint,
        order,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(nativeVariable);
      calloc.free(nativePoint);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Runs [operation] (determinant, inverse, transpose, addition,
  /// multiplication) on dense matrix [matrixA], and [matrixB] when the
  /// operation needs a second operand.
  String matrixOp({
    required String operation,
    required String matrixA,
    String? matrixB,
  }) {
    final nativeOperation = operation.toNativeChar();
    final nativeMatrixA = matrixA.toNativeChar();
    final nativeMatrixB = matrixB?.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_matrix_op(
        nativeOperation,
        nativeMatrixA,
        nativeMatrixB ?? nullptr,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeOperation);
      calloc.free(nativeMatrixA);
      if (nativeMatrixB != null) calloc.free(nativeMatrixB);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Closed-form solution of the separable first-order ODE
  /// `dy/dx = fOfX(xVariable) * gOfY(yVariable)`.
  String odeSolveSeparable({
    required String fOfX,
    required String gOfY,
    required String xVariable,
    required String yVariable,
  }) {
    final nativeF = fOfX.toNativeChar();
    final nativeG = gOfY.toNativeChar();
    final nativeX = xVariable.toNativeChar();
    final nativeY = yVariable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_ode_solve_separable(
        nativeF,
        nativeG,
        nativeX,
        nativeY,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeF);
      calloc.free(nativeG);
      calloc.free(nativeX);
      calloc.free(nativeY);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String equivalent({
    required String expressionA,
    required String expressionB,
    required String variable,
  }) {
    final nativeA = expressionA.toNativeChar();
    final nativeB = expressionB.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_equivalent(
        nativeA,
        nativeB,
        nativeVariable,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeA);
      calloc.free(nativeB);
      calloc.free(nativeVariable);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String solveNumeric({
    required String equation,
    required String variable,
    required String lower,
    required String upper,
  }) {
    final nativeEquation = equation.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativeLower = lower.toNativeChar();
    final nativeUpper = upper.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_solve_numeric(
        nativeEquation,
        nativeVariable,
        nativeLower,
        nativeUpper,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeEquation);
      calloc.free(nativeVariable);
      calloc.free(nativeLower);
      calloc.free(nativeUpper);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String integralNumeric({
    required String expression,
    required String variable,
    required String lowerBound,
    required String upperBound,
  }) {
    final nativeExpression = expression.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativeLower = lowerBound.toNativeChar();
    final nativeUpper = upperBound.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_integral_numeric(
        nativeExpression,
        nativeVariable,
        nativeLower,
        nativeUpper,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(nativeVariable);
      calloc.free(nativeLower);
      calloc.free(nativeUpper);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String evaluateIntegrals(String expression) {
    final nativeExpression = expression.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_evaluate_integrals(
        nativeExpression,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// The curve [expression] between [lower] and [upper] as the raw JSON
  /// string; `sampleCurve` parses it.
  ///
  /// It evaluates the expression some hundreds of times in one native call.
  String sample({
    required String expression,
    required String variable,
    required String lower,
    required String upper,
    int points = 200,
  }) {
    final nativeExpression = expression.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final nativeLower = lower.toNativeChar();
    final nativeUpper = upper.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_sample(
        nativeExpression,
        nativeVariable,
        nativeLower,
        nativeUpper,
        points,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeExpression);
      calloc.free(nativeVariable);
      calloc.free(nativeLower);
      calloc.free(nativeUpper);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String solveInequality({
    required String inequality,
    required String variable,
  }) {
    final nativeInequality = inequality.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_solve_inequality(
        nativeInequality,
        nativeVariable,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeInequality);
      calloc.free(nativeVariable);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// Solves an [inequality] that repeats, such as `sin(x) > 1/2`. Returns JSON
  /// with the period and the intervals of one turn; prefer
  /// [MathSdkTyped.solveTrigonometricIntervals].
  String solveTrigonometricInequality({
    required String inequality,
    required String variable,
  }) => _withResult(
    [inequality, variable],
    (args, resultOut, errorOut) =>
        _bindings.math_sdk_solve_trigonometric_inequality(
          args[0],
          args[1],
          resultOut,
          errorOut,
        ),
  );

  /// Studies [expression] as a function of [variable]: domain, symmetry, zeros,
  /// asymptotes, where it grows and how it bends. Returns JSON; prefer
  /// [MathSdkTyped.studyFunction].
  String study({required String expression, required String variable}) =>
      _withResult(
        [expression, variable],
        (args, resultOut, errorOut) =>
            _bindings.math_sdk_study(args[0], args[1], resultOut, errorOut),
      );

  /// Finds the eigenvalues and eigenvectors of a square [matrix] with rational
  /// entries, written as in [matrixOp]. Returns JSON; prefer
  /// [MathSdkTyped.eigenvaluesOf].
  String eigen(String matrix) => _withResult(
    [matrix],
    (args, resultOut, errorOut) =>
        _bindings.math_sdk_eigen(args[0], resultOut, errorOut),
  );

  /// Solves a separable differential [equation], written with
  /// `Derivative(y, x)`, through the point of [initialX] and [initialY] when
  /// they are given. Returns JSON; prefer [MathSdkTyped.solveDifferential].
  String solveOde({
    required String equation,
    String xVariable = 'x',
    String yVariable = 'y',
    String? initialX,
    String? initialY,
  }) => _withResult(
    [equation, xVariable, yVariable, initialX, initialY],
    (args, resultOut, errorOut) => _bindings.math_sdk_ode_solve(
      args[0],
      args[1],
      args[2],
      args[3],
      args[4],
      resultOut,
      errorOut,
    ),
  );

  /// Whether the sum of [term] from [start] to infinity converges. Returns
  /// JSON; prefer [MathSdkTyped.convergenceOfSeries].
  String seriesConvergence({
    required String term,
    String variable = 'n',
    int start = 1,
  }) => _withResult(
    [term, variable, '$start'],
    (args, resultOut, errorOut) => _bindings.math_sdk_series_convergence(
      args[0],
      args[1],
      args[2],
      resultOut,
      errorOut,
    ),
  );

  String solveParametric({required String equation, required String variable}) {
    final nativeEquation = equation.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_solve_parametric(
        nativeEquation,
        nativeVariable,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeEquation);
      calloc.free(nativeVariable);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String solveTrigonometric({
    required String equation,
    required String variable,
  }) {
    final nativeEquation = equation.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_solve_trigonometric(
        nativeEquation,
        nativeVariable,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeEquation);
      calloc.free(nativeVariable);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String evaluateDigits(String expression, {required int digits}) {
    return _withOneStringResult(
      expression,
      (nativeExpression, resultOut, errorOut) =>
          _bindings.math_sdk_evaluate_digits(
            nativeExpression,
            digits,
            resultOut,
            errorOut,
          ),
    );
  }

  String primeFactors(String number) {
    return _withOneStringResult(
      number,
      (nativeNumber, resultOut, errorOut) =>
          _bindings.math_sdk_prime_factors(nativeNumber, resultOut, errorOut),
    );
  }

  String dividePolynomials({
    required String dividend,
    required String divisor,
    required String variable,
  }) {
    final nativeDividend = dividend.toNativeChar();
    final nativeDivisor = divisor.toNativeChar();
    final nativeVariable = variable.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = _bindings.math_sdk_divide_polynomials(
        nativeDividend,
        nativeDivisor,
        nativeVariable,
        resultOut,
        errorOut,
      );
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeDividend);
      calloc.free(nativeDivisor);
      calloc.free(nativeVariable);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  /// [substitute], plus a JSON trace of the steps taken.
  ///
  /// Every `*Steps` method returns exactly what its plain counterpart
  /// returns, alongside a JSON array of `{before, after, rule}` steps. See
  /// [MathSdkTyped] for variants that parse the trace into [MathStep]s.
  (String result, String stepsJson) substituteSteps({
    required String expression,
    required String variable,
    required String value,
  }) => _withSteps(
    [expression, variable, value],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_substitute_steps(
          args[0],
          args[1],
          args[2],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [derivative], plus a JSON trace of the differentiation rules applied.
  (String result, String stepsJson) derivativeSteps({
    required String expression,
    required String variable,
    int order = 1,
  }) => _withSteps(
    [expression, variable],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_derivative_steps(
          args[0],
          args[1],
          order,
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [implicitDerivative], plus a JSON trace: both sides are differentiated and
  /// `Derivative(y, x)` is solved for.
  (String result, String stepsJson) implicitDerivativeSteps({
    required String equation,
    String variable = 'x',
    String dependent = 'y',
    int order = 1,
  }) => _withSteps(
    [equation, variable, dependent],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_implicit_derivative_steps(
          args[0],
          args[1],
          args[2],
          order,
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [solve], plus a JSON trace of how the roots were found.
  (String result, String stepsJson) solveSteps({
    required String equation,
    required String variable,
  }) => _withSteps(
    [equation, variable],
    (args, resultOut, stepsOut, errorOut) => _bindings.math_sdk_solve_steps(
      args[0],
      args[1],
      resultOut,
      stepsOut,
      errorOut,
    ),
  );

  /// [solve] for an equation of the second degree, plus a JSON trace of
  /// [method]: `factoring`, `completing_square` or `quadratic_formula`.
  (String result, String stepsJson) solveMethodSteps({
    required String equation,
    required String variable,
    required String method,
  }) => _withSteps(
    [equation, variable, method],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_method_steps(
          args[0],
          args[1],
          args[2],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [solveLinearSystem], plus a JSON trace of Gauss-Jordan elimination with
  /// three or more variables and rational coefficients, or when the solution is
  /// not unique, and of Cramer's rule otherwise.
  ///
  /// Throws a [MathSdkNoAnswerException] when the system has no solution.
  (String result, String stepsJson) solveLinearSystemSteps({
    required String equations,
    required String variables,
  }) => _withSteps(
    [equations, variables],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_linear_system_steps(
          args[0],
          args[1],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [solveNonlinearSystem], plus a JSON trace by elimination or substitution.
  (String result, String stepsJson) solveNonlinearSystemSteps({
    required String equations,
    required String variables,
  }) => _withSteps(
    [equations, variables],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_nonlinear_system_steps(
          args[0],
          args[1],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [solveLinearSystem], plus a JSON trace of [method]: `gauss_jordan`, with
  /// rational coefficients; `cramer`, with a unique solution; or `elimination` or
  /// `substitution`, for two equations in two variables with rational
  /// coefficients and a unique solution.
  (String result, String stepsJson) solveLinearSystemMethodSteps({
    required String equations,
    required String variables,
    required String method,
  }) => _withSteps(
    [equations, variables, method],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_linear_system_method_steps(
          args[0],
          args[1],
          args[2],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [limit], plus a JSON trace of how the limit was evaluated.
  (String result, String stepsJson) limitSteps({
    required String expression,
    required String variable,
    required String target,
    int direction = 0,
  }) => _withSteps(
    [expression, variable, target],
    (args, resultOut, stepsOut, errorOut) => _bindings.math_sdk_limit_steps(
      args[0],
      args[1],
      args[2],
      direction,
      resultOut,
      stepsOut,
      errorOut,
    ),
  );

  /// [limit], plus a JSON trace of [method]: `factoring`, `conjugate`,
  /// `highest_power`, `notable_limit` or `lhopital`.
  (String result, String stepsJson) limitMethodSteps({
    required String expression,
    required String variable,
    required String target,
    required String method,
    int direction = 0,
  }) => _withSteps(
    [expression, variable, target, method],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_limit_method_steps(
          args[0],
          args[1],
          args[2],
          direction,
          args[3],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [integral], plus a JSON trace of the integration rules applied.
  ///
  /// Throws a [MathSdkDivergentIntegralException] when the definite integral
  /// diverges.
  (String result, String stepsJson) integralSteps({
    required String expression,
    required String variable,
    String? lowerBound,
    String? upperBound,
  }) => _withSteps(
    [expression, variable, lowerBound, upperBound],
    (args, resultOut, stepsOut, errorOut) => _bindings.math_sdk_integral_steps(
      args[0],
      args[1],
      args[2],
      args[3],
      resultOut,
      stepsOut,
      errorOut,
    ),
    isIntegral: true,
  );

  /// [integral], plus a JSON trace of [method]: `substitution`, `by_parts`,
  /// `partial_fractions` or `expansion`.
  (String result, String stepsJson) integralMethodSteps({
    required String expression,
    required String variable,
    required String method,
    String? lowerBound,
    String? upperBound,
  }) => _withSteps(
    [expression, variable, lowerBound, upperBound, method],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_integral_method_steps(
          args[0],
          args[1],
          args[2],
          args[3],
          args[4],
          resultOut,
          stepsOut,
          errorOut,
        ),
    isIntegral: true,
  );

  /// [series], plus a JSON trace of the Taylor terms.
  (String result, String stepsJson) seriesSteps({
    required String expression,
    required String variable,
    required String aroundPoint,
    int order = 4,
  }) => _withSteps(
    [expression, variable, aroundPoint],
    (args, resultOut, stepsOut, errorOut) => _bindings.math_sdk_series_steps(
      args[0],
      args[1],
      args[2],
      order,
      resultOut,
      stepsOut,
      errorOut,
    ),
  );

  /// [matrixOp], plus a JSON trace of the operation.
  ///
  /// Throws a [MathSdkNoAnswerException] when the matrix has no inverse.
  (String result, String stepsJson) matrixOpSteps({
    required String operation,
    required String matrixA,
    String? matrixB,
  }) => _withSteps(
    [operation, matrixA, matrixB],
    (args, resultOut, stepsOut, errorOut) => _bindings.math_sdk_matrix_op_steps(
      args[0],
      args[1],
      args[2],
      resultOut,
      stepsOut,
      errorOut,
    ),
  );

  /// The determinant of [matrixOp], plus a JSON trace of [method]: `sarrus`, for
  /// a 3x3 matrix; `cofactors`, for a 3x3 or 4x4 one; or `row_reduction`, with
  /// rational entries.
  (String result, String stepsJson) determinantMethodSteps({
    required String matrix,
    required String method,
  }) => _withSteps(
    [matrix, method],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_determinant_method_steps(
          args[0],
          args[1],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  /// [odeSolveSeparable], plus a JSON trace of the separation and both
  /// integrations.
  (String result, String stepsJson) odeSolveSeparableSteps({
    required String fOfX,
    required String gOfY,
    required String xVariable,
    required String yVariable,
  }) => _withSteps(
    [fOfX, gOfY, xVariable, yVariable],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_ode_solve_separable_steps(
          args[0],
          args[1],
          args[2],
          args[3],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  (String result, String stepsJson) solveInequalitySteps({
    required String inequality,
    required String variable,
  }) => _withSteps(
    [inequality, variable],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_inequality_steps(
          args[0],
          args[1],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  (String result, String stepsJson) solveTrigonometricInequalitySteps({
    required String inequality,
    required String variable,
  }) => _withSteps(
    [inequality, variable],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_trigonometric_inequality_steps(
          args[0],
          args[1],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  (String result, String stepsJson) studySteps({
    required String expression,
    required String variable,
  }) => _withSteps(
    [expression, variable],
    (args, resultOut, stepsOut, errorOut) => _bindings.math_sdk_study_steps(
      args[0],
      args[1],
      resultOut,
      stepsOut,
      errorOut,
    ),
  );

  (String result, String stepsJson) eigenSteps(String matrix) => _withSteps(
    [matrix],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_eigen_steps(args[0], resultOut, stepsOut, errorOut),
  );

  (String result, String stepsJson) solveOdeSteps({
    required String equation,
    String xVariable = 'x',
    String yVariable = 'y',
    String? initialX,
    String? initialY,
  }) => _withSteps(
    [equation, xVariable, yVariable, initialX, initialY],
    (args, resultOut, stepsOut, errorOut) => _bindings.math_sdk_ode_solve_steps(
      args[0],
      args[1],
      args[2],
      args[3],
      args[4],
      resultOut,
      stepsOut,
      errorOut,
    ),
  );

  (String result, String stepsJson) seriesConvergenceSteps({
    required String term,
    String variable = 'n',
    int start = 1,
  }) => _withSteps(
    [term, variable, '$start'],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_series_convergence_steps(
          args[0],
          args[1],
          args[2],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  (String result, String stepsJson) solveParametricSteps({
    required String equation,
    required String variable,
  }) => _withSteps(
    [equation, variable],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_parametric_steps(
          args[0],
          args[1],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  (String result, String stepsJson) solveTrigonometricSteps({
    required String equation,
    required String variable,
  }) => _withSteps(
    [equation, variable],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_solve_trigonometric_steps(
          args[0],
          args[1],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  (String result, String stepsJson) primeFactorsSteps(String number) =>
      _withSteps(
        [number],
        (args, resultOut, stepsOut, errorOut) =>
            _bindings.math_sdk_prime_factors_steps(
              args[0],
              resultOut,
              stepsOut,
              errorOut,
            ),
      );

  (String result, String stepsJson) dividePolynomialsSteps({
    required String dividend,
    required String divisor,
    required String variable,
  }) => _withSteps(
    [dividend, divisor, variable],
    (args, resultOut, stepsOut, errorOut) =>
        _bindings.math_sdk_divide_polynomials_steps(
          args[0],
          args[1],
          args[2],
          resultOut,
          stepsOut,
          errorOut,
        ),
  );

  (String result, String stepsJson) _withSteps(
    List<String?> arguments,
    MathSdkStatus Function(
      List<Pointer<Char>> args,
      Pointer<Pointer<Char>> resultOut,
      Pointer<Pointer<Char>> stepsOut,
      Pointer<Pointer<Char>> errorOut,
    )
    call, {
    bool isIntegral = false,
  }) {
    final nativeArgs = <Pointer<Char>>[
      for (final argument in arguments) argument?.toNativeChar() ?? nullptr,
    ];
    final resultOut = calloc<Pointer<Char>>();
    final stepsOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = call(nativeArgs, resultOut, stepsOut, errorOut);
      if (status == MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR &&
          stepsOut.value != nullptr) {
        final message = errorOut.value.readDartString();
        final stepsJson = stepsOut.value.readDartString();
        throw isIntegral
            ? MathSdkDivergentIntegralException(
                message: message,
                stepsJson: stepsJson,
              )
            : MathSdkNoAnswerException(message: message, stepsJson: stepsJson);
      }
      _throwIfError(status, errorOut);
      return (
        resultOut.value.readDartString(),
        stepsOut.value.readDartString(),
      );
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(stepsOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      for (final nativeArg in nativeArgs) {
        if (nativeArg != nullptr) calloc.free(nativeArg);
      }
      calloc.free(resultOut);
      calloc.free(stepsOut);
      calloc.free(errorOut);
    }
  }

  String _withResult(
    List<String?> arguments,
    MathSdkStatus Function(
      List<Pointer<Char>> args,
      Pointer<Pointer<Char>> resultOut,
      Pointer<Pointer<Char>> errorOut,
    )
    call,
  ) {
    final nativeArgs = <Pointer<Char>>[
      for (final argument in arguments) argument?.toNativeChar() ?? nullptr,
    ];
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = call(nativeArgs, resultOut, errorOut);
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      for (final nativeArg in nativeArgs) {
        if (nativeArg != nullptr) calloc.free(nativeArg);
      }
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  String _withOneStringResult(
    String input,
    MathSdkStatus Function(
      Pointer<Char> input,
      Pointer<Pointer<Char>> resultOut,
      Pointer<Pointer<Char>> errorOut,
    )
    call,
  ) {
    final nativeInput = input.toNativeChar();
    final resultOut = calloc<Pointer<Char>>();
    final errorOut = calloc<Pointer<Char>>();

    try {
      final status = call(nativeInput, resultOut, errorOut);
      _throwIfError(status, errorOut);
      return resultOut.value.readDartString();
    } finally {
      _bindings.math_sdk_free_string(resultOut.value);
      _bindings.math_sdk_free_string(errorOut.value);
      calloc.free(nativeInput);
      calloc.free(resultOut);
      calloc.free(errorOut);
    }
  }

  void _throwIfError(MathSdkStatus status, Pointer<Pointer<Char>> errorOut) {
    if (status == MathSdkStatus.MATHSDK_STATUS_OK) {
      return;
    }
    final message = errorOut.value == nullptr
        ? 'MathSDK failed with status ${status.name}.'
        : errorOut.value.readDartString();
    throw MathSdkException(status: status, message: message);
  }
}

/// Background-isolate variants of the heavier [MathSdk] operations.
///
/// Each method runs the synchronous call on a fresh isolate via
/// [Isolate.run], so the calling isolate stays responsive. Arguments and
/// results are plain [String]s, so they cross the isolate boundary freely;
/// the [MathSdk] itself never does — every closure calls [MathSdk.open]
/// inside the background isolate.
///
/// A [MathSdkException] thrown natively is rethrown here unchanged.
///
/// Spawning the isolate costs roughly 25–30 ms, which dwarfs most calls, so
/// reach for these only when the input is genuinely heavy. Measured on a
/// desktop release build, for scale:
///
/// | Call                              | Cost     |
/// | --------------------------------- | -------- |
/// | `evaluate('2 + 3 * 4')`           | 0.01 ms  |
/// | `derivative('x^3', order: 2)`     | 0.01 ms  |
/// | `evaluate` over 400 fractions     | 3.1 ms   |
/// | `solve('x^4 - 10*x^2 + 9 = 0')`   | 9.2 ms   |
/// | `series(order: 20)`               | 16.8 ms  |
///
/// A 60 fps frame has a 16.7 ms budget, so a short [evaluate] is some three
/// orders of magnitude cheaper synchronously, while a high-order [series]
/// blows the whole frame on its own. Mobile devices are slower than these
/// numbers; measure on the hardware you target.
extension MathSdkAsync on MathSdk {
  /// [MathSdk.evaluate] on a background isolate.
  Future<String> evaluateAsync(String expression) =>
      Isolate.run(() => MathSdk.open().evaluate(expression));

  /// [MathSdk.derivative] on a background isolate.
  Future<String> derivativeAsync({
    required String expression,
    required String variable,
    int order = 1,
  }) => Isolate.run(
    () => MathSdk.open().derivative(
      expression: expression,
      variable: variable,
      order: order,
    ),
  );

  /// [MathSdk.solve] on a background isolate.
  Future<String> solveAsync({
    required String equation,
    required String variable,
  }) => Isolate.run(
    () => MathSdk.open().solve(equation: equation, variable: variable),
  );

  Future<String> solveNumericAsync({
    required String equation,
    required String variable,
    required String lower,
    required String upper,
  }) => Isolate.run(
    () => MathSdk.open().solveNumeric(
      equation: equation,
      variable: variable,
      lower: lower,
      upper: upper,
    ),
  );

  Future<String> integralNumericAsync({
    required String expression,
    required String variable,
    required String lowerBound,
    required String upperBound,
  }) => Isolate.run(
    () => MathSdk.open().integralNumeric(
      expression: expression,
      variable: variable,
      lowerBound: lowerBound,
      upperBound: upperBound,
    ),
  );

  Future<String> evaluateIntegralsAsync(String expression) =>
      Isolate.run(() => MathSdk.open().evaluateIntegrals(expression));

  /// [MathSdk.integral] on a background isolate.
  Future<String> integralAsync({
    required String expression,
    required String variable,
    String? lowerBound,
    String? upperBound,
  }) => Isolate.run(
    () => MathSdk.open().integral(
      expression: expression,
      variable: variable,
      lowerBound: lowerBound,
      upperBound: upperBound,
    ),
  );

  /// [MathSdk.series] on a background isolate.
  Future<String> seriesAsync({
    required String expression,
    required String variable,
    required String aroundPoint,
    int order = 4,
  }) => Isolate.run(
    () => MathSdk.open().series(
      expression: expression,
      variable: variable,
      aroundPoint: aroundPoint,
      order: order,
    ),
  );

  /// [MathSdk.matrixOp] on a background isolate.
  Future<String> matrixOpAsync({
    required String operation,
    required String matrixA,
    String? matrixB,
  }) => Isolate.run(
    () => MathSdk.open().matrixOp(
      operation: operation,
      matrixA: matrixA,
      matrixB: matrixB,
    ),
  );
}
