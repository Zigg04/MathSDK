import 'dart:convert';

import 'bindings_generated.dart';
import 'mathsdk_exception.dart';
import 'mathsdk_ffi.dart';

/// A dense matrix of exact expressions, as returned by [MathSdkTyped.matrix].
///
/// Entries are kept as the strings MathSDK produced (`3/2`, `-2`, `x + 1`),
/// because they are exact values that a [double] cannot represent.
final class MathMatrix {
  /// Copies [values], so a later change to the caller's list cannot mutate
  /// this matrix.
  MathMatrix({
    required this.rowCount,
    required this.columnCount,
    required List<String> values,
  }) : _values = List.unmodifiable(values);

  /// Parses MathSDK's `rows;columns;v0,v1,...` matrix encoding.
  ///
  /// Throws a [MathSdkException] with
  /// [MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR] if [encoded] is malformed.
  factory MathMatrix.parse(String encoded) {
    final parts = encoded.split(';');
    if (parts.length != 3) {
      throw MathSdkException(
        status: MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
        message: 'Expected "rows;columns;values", got: $encoded',
      );
    }
    final rowCount = int.tryParse(parts[0].trim());
    final columnCount = int.tryParse(parts[1].trim());
    if (rowCount == null || columnCount == null) {
      throw MathSdkException(
        status: MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
        message: 'Matrix dimensions are not integers: $encoded',
      );
    }
    final values = parts[2].split(',').map((value) => value.trim()).toList();
    if (values.length != rowCount * columnCount) {
      throw MathSdkException(
        status: MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
        message:
            'Expected ${rowCount * columnCount} entries for a '
            '${rowCount}x$columnCount matrix, got ${values.length}.',
      );
    }
    return MathMatrix(
      rowCount: rowCount,
      columnCount: columnCount,
      values: values,
    );
  }

  final int rowCount;
  final int columnCount;
  final List<String> _values;

  /// The entry at [row] and [column], both zero-based.
  String operator [](({int row, int column}) position) {
    final (:row, :column) = position;
    RangeError.checkValidIndex(row, this, 'row', rowCount);
    RangeError.checkValidIndex(column, this, 'column', columnCount);
    return _values[row * columnCount + column];
  }

  /// The entries in row-major order. The returned list is unmodifiable.
  List<String> get values => _values;

  /// The entries grouped one list per row. The lists are unmodifiable.
  List<List<String>> get rows => List.unmodifiable([
    for (var row = 0; row < rowCount; row++)
      List<String>.unmodifiable(
        _values.sublist(row * columnCount, (row + 1) * columnCount),
      ),
  ]);

  /// Re-encodes this matrix in the form [MathSdk.matrixOp] accepts.
  String encode() => '$rowCount;$columnCount;${_values.join(',')}';

  @override
  String toString() => 'MathMatrix(${rowCount}x$columnCount, $_values)';
}

/// One step of a `*WithSteps` trace, such as [MathSdkTyped.evaluateWithSteps].
///
/// [before] and [after] use MathSDK's expression syntax, extended with
/// `lhs = rhs`, `lhs != rhs` (a value the variable cannot take),
/// comma-separated lists, `Derivative(f, x)`, `Integral(f, x)`,
/// `Integral(f, x, a, b)`, `Limit(f, x, a)`, `Matrix([[a, b], [c, d]])`,
/// `det(M)`, `adj(M)`, `transpose(M)` and `EmptySet`.
final class MathStep {
  const MathStep({
    required this.before,
    required this.after,
    required this.rule,
    this.operand,
  });

  /// The expression as it stood before this step.
  final String before;

  /// What that expression became.
  final String after;

  /// The stable snake_case name of the rule applied, such as `add`,
  /// `power_rule`, `quotient_rule`, `discriminant` or `cofactor_expansion`.
  final String rule;

  /// What a both-sides operation applied, such as `9` for
  /// `divide_both_sides`; `null` for every other step.
  final String? operand;

  @override
  String toString() => 'MathStep($before -> $after, $rule)';
}

/// Typed accessors over the raw strings the native ABI returns.
///
/// The methods on [MathSdk] hand back exactly what the C ABI produced, which
/// for several calls is JSON or a packed matrix encoding. These variants parse
/// that at the boundary so callers do not each repeat a `jsonDecode` and hope
/// the shape matches.
///
/// Every method throws a [MathSdkException] with
/// [MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR] if the native output does not
/// have the documented shape.
extension MathSdkTyped on MathSdk {
  /// [MathSdk.solve], with the roots parsed out of the JSON array.
  List<String> solveRoots({
    required String equation,
    required String variable,
  }) {
    final raw = solve(equation: equation, variable: variable);
    return _decodeList(raw, 'solve');
  }

  /// [MathSdk.solveLinearSystem], as a variable-to-value map.
  Map<String, String> solveSystem({
    required String equations,
    required String variables,
  }) {
    final raw = solveLinearSystem(equations: equations, variables: variables);
    final decoded = _decode(raw, 'solveLinearSystem');
    if (decoded is! Map) {
      throw _parseError('solveLinearSystem', 'a JSON object', raw);
    }
    return {
      for (final entry in decoded.entries) '${entry.key}': '${entry.value}',
    };
  }

  /// [MathSdk.matrixOp], with the result parsed into a [MathMatrix].
  ///
  /// Pass a [MathMatrix] operand with [MathMatrix.encode].
  MathMatrix matrix({
    required String operation,
    required String matrixA,
    String? matrixB,
  }) {
    final raw = matrixOp(
      operation: operation,
      matrixA: matrixA,
      matrixB: matrixB,
    );
    return MathMatrix.parse(raw);
  }

  ({bool equivalent, List<String> differAt}) equivalence({
    required String expressionA,
    required String expressionB,
    required String variable,
  }) {
    final raw = equivalent(
      expressionA: expressionA,
      expressionB: expressionB,
      variable: variable,
    );
    return switch (_decode(raw, 'equivalent')) {
      {
        'equivalent': final bool equivalent,
        'differ_at': final List<Object?> differAt,
      } =>
        (
          equivalent: equivalent,
          differAt: [for (final value in differAt) '$value'],
        ),
      _ => throw _parseError(
        'equivalent',
        'an object with "equivalent" and "differ_at"',
        raw,
      ),
    };
  }

  /// [MathSdk.evaluateSteps], with the trace parsed into [MathStep]s.
  (String result, List<MathStep> steps) evaluateWithSteps(String expression) {
    final (result, stepsJson) = evaluateSteps(expression);
    return (result, _decodeSteps(stepsJson, 'evaluateSteps'));
  }

  /// [MathSdk.substituteSteps], with the trace parsed into [MathStep]s.
  (String result, List<MathStep> steps) substituteWithSteps({
    required String expression,
    required String variable,
    required String value,
  }) {
    final (result, stepsJson) = substituteSteps(
      expression: expression,
      variable: variable,
      value: value,
    );
    return (result, _decodeSteps(stepsJson, 'substituteSteps'));
  }

  /// [MathSdk.derivativeSteps], with the trace parsed into [MathStep]s.
  (String result, List<MathStep> steps) derivativeWithSteps({
    required String expression,
    required String variable,
    int order = 1,
  }) {
    final (result, stepsJson) = derivativeSteps(
      expression: expression,
      variable: variable,
      order: order,
    );
    return (result, _decodeSteps(stepsJson, 'derivativeSteps'));
  }

  /// [MathSdk.solveSteps], with the roots and the trace parsed.
  (List<String> roots, List<MathStep> steps) solveRootsWithSteps({
    required String equation,
    required String variable,
  }) {
    final (result, stepsJson) = solveSteps(
      equation: equation,
      variable: variable,
    );
    return (
      _decodeList(result, 'solveSteps'),
      _decodeSteps(stepsJson, 'solveSteps'),
    );
  }

  /// [MathSdk.solveLinearSystemSteps], with the solution and the trace
  /// parsed.
  (Map<String, String> solution, List<MathStep> steps) solveSystemWithSteps({
    required String equations,
    required String variables,
  }) {
    final (result, stepsJson) = solveLinearSystemSteps(
      equations: equations,
      variables: variables,
    );
    final decoded = _decode(result, 'solveLinearSystemSteps');
    if (decoded is! Map) {
      throw _parseError('solveLinearSystemSteps', 'a JSON object', result);
    }
    return (
      {for (final entry in decoded.entries) '${entry.key}': '${entry.value}'},
      _decodeSteps(stepsJson, 'solveLinearSystemSteps'),
    );
  }

  /// [MathSdk.limitSteps], with the trace parsed into [MathStep]s.
  (String result, List<MathStep> steps) limitWithSteps({
    required String expression,
    required String variable,
    required String target,
    int direction = 0,
  }) {
    final (result, stepsJson) = limitSteps(
      expression: expression,
      variable: variable,
      target: target,
      direction: direction,
    );
    return (result, _decodeSteps(stepsJson, 'limitSteps'));
  }

  /// [MathSdk.integralSteps], with the trace parsed into [MathStep]s.
  (String result, List<MathStep> steps) integralWithSteps({
    required String expression,
    required String variable,
    String? lowerBound,
    String? upperBound,
  }) {
    final (result, stepsJson) = integralSteps(
      expression: expression,
      variable: variable,
      lowerBound: lowerBound,
      upperBound: upperBound,
    );
    return (result, _decodeSteps(stepsJson, 'integralSteps'));
  }

  /// [MathSdk.seriesSteps], with the trace parsed into [MathStep]s.
  (String result, List<MathStep> steps) seriesWithSteps({
    required String expression,
    required String variable,
    required String aroundPoint,
    int order = 4,
  }) {
    final (result, stepsJson) = seriesSteps(
      expression: expression,
      variable: variable,
      aroundPoint: aroundPoint,
      order: order,
    );
    return (result, _decodeSteps(stepsJson, 'seriesSteps'));
  }

  /// [MathSdk.matrixOpSteps], with the trace parsed into [MathStep]s.
  ///
  /// The result stays raw: `determinant` returns a scalar, the other
  /// operations a matrix that [MathMatrix.parse] reads.
  (String result, List<MathStep> steps) matrixOpWithSteps({
    required String operation,
    required String matrixA,
    String? matrixB,
  }) {
    final (result, stepsJson) = matrixOpSteps(
      operation: operation,
      matrixA: matrixA,
      matrixB: matrixB,
    );
    return (result, _decodeSteps(stepsJson, 'matrixOpSteps'));
  }

  /// [MathSdk.odeSolveSeparableSteps], with the trace parsed into
  /// [MathStep]s.
  (String result, List<MathStep> steps) odeSolveSeparableWithSteps({
    required String fOfX,
    required String gOfY,
    required String xVariable,
    required String yVariable,
  }) {
    final (result, stepsJson) = odeSolveSeparableSteps(
      fOfX: fOfX,
      gOfY: gOfY,
      xVariable: xVariable,
      yVariable: yVariable,
    );
    return (result, _decodeSteps(stepsJson, 'odeSolveSeparableSteps'));
  }
}

List<MathStep> _decodeSteps(String stepsJson, String call) {
  final decoded = _decode(stepsJson, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', stepsJson);
  }
  return [
    for (final step in decoded)
      if (step is Map)
        MathStep(
          before: '${step['before']}',
          after: '${step['after']}',
          rule: '${step['rule']}',
          operand: switch (step['operand']) {
            final Object operand => '$operand',
            null => null,
          },
        )
      else
        throw _parseError(call, 'objects in the array', stepsJson),
  ];
}

Object? _decode(String raw, String call) {
  try {
    return jsonDecode(raw);
  } on FormatException catch (e) {
    throw MathSdkException(
      status: MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
      message: '$call did not return valid JSON: ${e.message}',
    );
  }
}

List<String> _decodeList(String raw, String call) {
  final decoded = _decode(raw, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', raw);
  }
  return [for (final value in decoded) '$value'];
}

MathSdkException _parseError(String call, String expected, String raw) {
  return MathSdkException(
    status: MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
    message: '$call was expected to return $expected, got: $raw',
  );
}
