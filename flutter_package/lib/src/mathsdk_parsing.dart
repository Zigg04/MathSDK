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

typedef MathInterval = ({
  String lower,
  String upper,
  bool lowerClosed,
  bool upperClosed,
});

typedef MathRootFamily = ({String value, String period});

/// One step of a `*WithSteps` trace, such as [MathSdkTyped.evaluateWithSteps].
///
/// [before] and [after] use MathSDK's expression syntax, extended with
/// `lhs = rhs`, `lhs != rhs` (a value the variable cannot take),
/// comma-separated lists, `Derivative(f, x)`, `Integral(f, x)`,
/// `Integral(f, x, a, b)`, `Limit(f, x, a)`, `Matrix([[a, b], [c, d]])`,
/// `det(M)`, `adj(M)`, `transpose(M)`, `EmptySet`, inequalities such as
/// `x**2 - 4 > 0`, unions of intervals such as `(-oo, -1] U [3, oo)` and
/// `{0}`, and periodic families such as `x = (1/6)*pi + 2*k*pi`, where `k` is
/// any integer.
final class MathStep {
  const MathStep({
    required this.before,
    required this.after,
    required this.rule,
    this.operand,
    this.data,
    this.context,
    this.parts = const [],
  });

  /// The expression as it stood before this step.
  final String before;

  /// What that expression became.
  final String after;

  /// The stable snake_case name of the rule applied, such as `add`,
  /// `power_rule`, `quotient_rule`, `discriminant` or `cofactor_expansion`.
  final String rule;

  /// What a both-sides operation applied, such as `9` for
  /// `divide_both_sides`, or the equality a substitution in a system used,
  /// such as `x = 2`; `null` for every other step.
  final String? operand;

  final MathStepData? data;

  /// Where the step acted in the whole expression; `null` when [before] and
  /// [after] are not part of a larger one.
  final MathStepContext? context;

  /// The positions in the trace of the earlier steps this rule combines, such
  /// as the derivative of each term for `sum_rule`; empty for every other
  /// step.
  final List<int> parts;

  @override
  String toString() => 'MathStep($before -> $after, $rule)';
}

/// A range of a string, for `substring(start, end)`.
typedef MathRange = ({int start, int end});

/// The whole expression around a [MathStep], before and after it.
///
/// The ranges cover the part that changed, with its parentheses; the text
/// outside them is the same in [before] and [after]. Each context starts with
/// the text the previous one ended with, so the part can be written differently
/// there than in [MathStep.before]: `(-3)*4` for `-3*4`.
final class MathStepContext {
  const MathStepContext({
    required this.before,
    required this.beforeRange,
    required this.after,
    required this.afterRange,
  });

  final String before;
  final MathRange beforeRange;
  final String after;
  final MathRange afterRange;
}

enum MathSign { negative, zero, positive }

enum MathSystemMethod { elimination, substitution }

sealed class MathStepData {
  const MathStepData();
}

final class MathCoefficients extends MathStepData {
  const MathCoefficients({required this.a, required this.b, required this.c});

  final String a;
  final String b;
  final String c;
}

final class MathDiscriminant extends MathStepData {
  const MathDiscriminant({required this.value, required this.sign});

  final String value;
  final MathSign? sign;
}

final class MathFreeVariables extends MathStepData {
  const MathFreeVariables(this.names);

  final List<String> names;
}

final class MathColumnAddition extends MathStepData {
  const MathColumnAddition(this.columns, {this.decimals = 0});

  /// The columns from the last place to the first.
  final List<({int? top, int? bottom, int write, int carry})> columns;

  /// How many of [columns] are right of the decimal point.
  final int decimals;
}

final class MathColumnSubtraction extends MathStepData {
  const MathColumnSubtraction(
    this.columns, {
    this.decimals = 0,
    this.isSwapped = false,
  });

  /// The columns from the last place to the first.
  final List<({int? top, int? bottom, int write, int borrow})> columns;

  /// How many of [columns] are right of the decimal point.
  final int decimals;

  /// Whether the result is negative: [columns] then subtract the first number
  /// from the second, `30 - 12` for `12 - 30`, and the result takes a minus
  /// sign.
  final bool isSwapped;
}

final class MathSignTable extends MathStepData {
  const MathSignTable(this.intervals);

  final List<({String interval, String test, MathSign sign})> intervals;
}

final class MathReferenceAngle extends MathStepData {
  const MathReferenceAngle(this.angle);

  final String angle;
}

/// The layout of a long division, as coefficients with the highest power
/// first.
final class MathLongDivision extends MathStepData {
  const MathLongDivision({
    required this.dividend,
    required this.divisor,
    required this.quotient,
    required this.rounds,
  });

  final List<String> dividend;
  final List<String> divisor;
  final List<String> quotient;

  /// The product subtracted in each round and what is left, with one entry per
  /// column of [dividend] and `null` where nothing is written.
  final List<({List<String?> product, List<String?> rest})> rounds;
}

enum MathPointPosition { lowerBound, inside, upperBound }

/// Where a definite integral diverges. It comes in `singular_point`, the
/// point where the integrand is undefined, and in `integral_diverges`, where
/// [point] may also be `oo` or `-oo`.
final class MathSingularPoint extends MathStepData {
  const MathSingularPoint({required this.point, required this.position});

  final String point;
  final MathPointPosition position;
}

/// The limit of an antiderivative in `limit_at_lower_bound`,
/// `limit_at_upper_bound` and `limit_at_singular_point`.
final class MathOneSidedLimit extends MathStepData {
  const MathOneSidedLimit({
    required this.point,
    required this.direction,
    required this.value,
  });

  final String point;

  /// `-1` from the left and `1` from the right, as in [MathSdk.limit]; `0` at
  /// an infinity.
  final int direction;

  /// `oo` or `-oo` when the integral diverges, and `null` when the limit does
  /// not exist because the function keeps oscillating.
  final String? value;
}

/// The parsed steps of an integral that diverges.
extension MathSdkDivergentIntegralSteps on MathSdkDivergentIntegralException {
  List<MathStep> get steps => _decodeSteps(stepsJson, 'integralSteps');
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

  List<double> solveNumericRoots({
    required String equation,
    required String variable,
    required String lower,
    required String upper,
  }) {
    final raw = solveNumeric(
      equation: equation,
      variable: variable,
      lower: lower,
      upper: upper,
    );
    return [
      for (final root in _decodeList(raw, 'solveNumeric'))
        double.tryParse(root) ??
            (throw _parseError('solveNumeric', 'decimal roots', raw)),
    ];
  }

  /// The curve [expression] between [lower] and [upper], ready to be joined
  /// with straight lines: one list of points per stretch, from left to right.
  ///
  /// The curve does not exist, or breaks at an asymptote or a jump, between
  /// one stretch and the next: `1/x` between -1 and 1 has two. It is empty
  /// when the curve exists nowhere. Toward an asymptote the last values can be
  /// far larger than the rest, so choose the visible heights from the others.
  ///
  /// [points], from 2 to 2000, are taken evenly and more are added where the
  /// curve bends. A gap narrower than a step can be missed.
  List<List<({double x, double y})>> sampleCurve({
    required String expression,
    required String variable,
    required String lower,
    required String upper,
    int points = 200,
  }) {
    final raw = sample(
      expression: expression,
      variable: variable,
      lower: lower,
      upper: upper,
      points: points,
    );
    final stretches = _decode(raw, 'sample');
    if (stretches is! List) {
      throw _parseError('sample', 'a JSON array', raw);
    }
    return [
      for (final stretch in stretches)
        [
          if (stretch is! List)
            throw _parseError('sample', 'lists of points', raw)
          else
            for (final point in stretch)
              switch (point) {
                [final num x, final num y] => (
                  x: x.toDouble(),
                  y: y.toDouble(),
                ),
                _ => throw _parseError('sample', '[x, y] points', raw),
              },
        ],
    ];
  }

  List<MathInterval> solveInequalityIntervals({
    required String inequality,
    required String variable,
  }) {
    final raw = solveInequality(inequality: inequality, variable: variable);
    return _decodeIntervals(raw, 'solveInequality');
  }

  (List<MathInterval> intervals, List<MathStep> steps)
  solveInequalityIntervalsWithSteps({
    required String inequality,
    required String variable,
  }) {
    final (result, stepsJson) = solveInequalitySteps(
      inequality: inequality,
      variable: variable,
    );
    return (
      _decodeIntervals(result, 'solveInequalitySteps'),
      _decodeSteps(stepsJson, 'solveInequalitySteps'),
    );
  }

  List<MathRootFamily> solveTrigonometricFamilies({
    required String equation,
    required String variable,
  }) {
    final raw = solveTrigonometric(equation: equation, variable: variable);
    return _decodeFamilies(raw, 'solveTrigonometric');
  }

  (List<MathRootFamily> families, List<MathStep> steps)
  solveTrigonometricFamiliesWithSteps({
    required String equation,
    required String variable,
  }) {
    final (result, stepsJson) = solveTrigonometricSteps(
      equation: equation,
      variable: variable,
    );
    return (
      _decodeFamilies(result, 'solveTrigonometricSteps'),
      _decodeSteps(stepsJson, 'solveTrigonometricSteps'),
    );
  }

  List<({int prime, int exponent})> primeFactorization(String number) {
    return _decodePrimeFactors(primeFactors(number), 'primeFactors');
  }

  (List<({int prime, int exponent})> factors, List<MathStep> steps)
  primeFactorizationWithSteps(String number) {
    final (result, stepsJson) = primeFactorsSteps(number);
    return (
      _decodePrimeFactors(result, 'primeFactorsSteps'),
      _decodeSteps(stepsJson, 'primeFactorsSteps'),
    );
  }

  ({String quotient, String remainder}) polynomialDivision({
    required String dividend,
    required String divisor,
    required String variable,
  }) {
    return _decodeDivision(
      dividePolynomials(
        dividend: dividend,
        divisor: divisor,
        variable: variable,
      ),
      'dividePolynomials',
    );
  }

  (({String quotient, String remainder}) result, List<MathStep> steps)
  polynomialDivisionWithSteps({
    required String dividend,
    required String divisor,
    required String variable,
  }) {
    final (result, stepsJson) = dividePolynomialsSteps(
      dividend: dividend,
      divisor: divisor,
      variable: variable,
    );
    return (
      _decodeDivision(result, 'dividePolynomialsSteps'),
      _decodeSteps(stepsJson, 'dividePolynomialsSteps'),
    );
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
  ///
  /// With a [method], the steps of [MathSdk.solveLinearSystemMethodSteps]
  /// instead of Cramer's rule.
  (Map<String, String> solution, List<MathStep> steps) solveSystemWithSteps({
    required String equations,
    required String variables,
    MathSystemMethod? method,
  }) {
    final (result, stepsJson) = method == null
        ? solveLinearSystemSteps(equations: equations, variables: variables)
        : solveLinearSystemMethodSteps(
            equations: equations,
            variables: variables,
            method: method.name,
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
  ///
  /// Throws a [MathSdkDivergentIntegralException], with its own steps, when
  /// the definite integral diverges.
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
          data: _decodeStepData(step['data'], call, stepsJson),
          context: _decodeStepContext(step['context'], call, stepsJson),
          parts: switch (step['parts']) {
            null => const [],
            final List<Object?> parts when parts.every((part) => part is int) =>
              List.unmodifiable(parts.cast<int>()),
            _ => throw _parseError(call, 'step indexes', stepsJson),
          },
        )
      else
        throw _parseError(call, 'objects in the array', stepsJson),
  ];
}

MathStepContext? _decodeStepContext(Object? context, String call, String raw) =>
    switch (context) {
      null => null,
      {
        'before': final String before,
        'before_range': [final int beforeStart, final int beforeEnd],
        'after': final String after,
        'after_range': [final int afterStart, final int afterEnd],
      } =>
        MathStepContext(
          before: before,
          beforeRange: (start: beforeStart, end: beforeEnd),
          after: after,
          afterRange: (start: afterStart, end: afterEnd),
        ),
      _ => throw _parseError(call, 'a step context', raw),
    };

MathStepData? _decodeStepData(Object? data, String call, String raw) {
  MathSign sign(String name) =>
      MathSign.values.asNameMap()[name] ??
      (throw _parseError(call, 'a sign', raw));

  return switch (data) {
    null => null,
    {'a': final String a, 'b': final String b, 'c': final String c} =>
      MathCoefficients(a: a, b: b, c: c),
    {'point': final String point, 'position': final String position} =>
      MathSingularPoint(
        point: point,
        position: switch (position) {
          'lower_bound' => MathPointPosition.lowerBound,
          'upper_bound' => MathPointPosition.upperBound,
          'inside' => MathPointPosition.inside,
          _ => throw _parseError(call, 'a position in the interval', raw),
        },
      ),
    {
      'point': final String point,
      'direction': final int direction,
      'value': final String? value,
    } =>
      MathOneSidedLimit(point: point, direction: direction, value: value),
    {'value': final String value, 'sign': final String name} =>
      MathDiscriminant(value: value, sign: sign(name)),
    {'value': final String value} => MathDiscriminant(value: value, sign: null),
    {'free_variables': final List<Object?> names} => MathFreeVariables(
      List.unmodifiable([for (final name in names) '$name']),
    ),
    {'columns': final List<Object?> columns} => _decodeColumns(
      columns,
      decimals: data['decimals'] as int? ?? 0,
      isSwapped: data['swapped'] == true,
      call,
      raw,
    ),
    {'intervals': final List<Object?> rows} => MathSignTable(
      List.unmodifiable([
        for (final row in rows)
          switch (row) {
            {
              'interval': final String interval,
              'test': final String test,
              'sign': final String name,
            } =>
              (interval: interval, test: test, sign: sign(name)),
            _ => throw _parseError(call, 'sign table rows', raw),
          },
      ]),
    ),
    {'reference_angle': final String angle} => MathReferenceAngle(angle),
    {
      'dividend': final List<Object?> dividend,
      'divisor': final List<Object?> divisor,
      'quotient': final List<Object?> quotient,
      'rounds': final List<Object?> rounds,
    } =>
      MathLongDivision(
        dividend: List.unmodifiable(dividend.cast<String>()),
        divisor: List.unmodifiable(divisor.cast<String>()),
        quotient: List.unmodifiable(quotient.cast<String>()),
        rounds: List.unmodifiable([
          for (final round in rounds)
            switch (round) {
              {
                'product': final List<Object?> product,
                'rest': final List<Object?> rest,
              } =>
                (
                  product: List<String?>.unmodifiable(product),
                  rest: List<String?>.unmodifiable(rest),
                ),
              _ => throw _parseError(call, 'long division rounds', raw),
            },
        ]),
      ),
    _ => throw _parseError(call, 'known step data', raw),
  };
}

MathStepData _decodeColumns(
  List<Object?> columns,
  String call,
  String raw, {
  required int decimals,
  required bool isSwapped,
}) {
  final additions = [
    for (final column in columns)
      switch (column) {
        {
          'top': final int? top,
          'bottom': final int? bottom,
          'write': final int write,
          'carry': final int carry,
        } =>
          (top: top, bottom: bottom, write: write, carry: carry),
        _ => null,
      },
  ].nonNulls;
  if (additions.length == columns.length) {
    return MathColumnAddition(
      List.unmodifiable(additions),
      decimals: decimals,
    );
  }
  final subtractions = [
    for (final column in columns)
      switch (column) {
        {
          'top': final int? top,
          'bottom': final int? bottom,
          'write': final int write,
          'borrow': final int borrow,
        } =>
          (top: top, bottom: bottom, write: write, borrow: borrow),
        _ => null,
      },
  ].nonNulls;
  if (subtractions.length == columns.length) {
    return MathColumnSubtraction(
      List.unmodifiable(subtractions),
      decimals: decimals,
      isSwapped: isSwapped,
    );
  }
  throw _parseError(call, 'columns with a carry or a borrow', raw);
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

List<({int prime, int exponent})> _decodePrimeFactors(String raw, String call) {
  final decoded = _decode(raw, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', raw);
  }
  return [
    for (final factor in decoded)
      switch (factor) {
        {'prime': final String prime, 'exponent': final int exponent}
            when int.tryParse(prime) != null =>
          (prime: int.parse(prime), exponent: exponent),
        _ => throw _parseError(call, 'prime and exponent pairs', raw),
      },
  ];
}

({String quotient, String remainder}) _decodeDivision(
  String raw,
  String call,
) => switch (_decode(raw, call)) {
  {'quotient': final String quotient, 'remainder': final String remainder} => (
    quotient: quotient,
    remainder: remainder,
  ),
  _ => throw _parseError(call, 'a quotient and a remainder', raw),
};

List<MathInterval> _decodeIntervals(String raw, String call) {
  final decoded = _decode(raw, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', raw);
  }
  return [
    for (final interval in decoded)
      switch (interval) {
        {
          'lower': final String lower,
          'upper': final String upper,
          'lower_closed': final bool lowerClosed,
          'upper_closed': final bool upperClosed,
        } =>
          (
            lower: lower,
            upper: upper,
            lowerClosed: lowerClosed,
            upperClosed: upperClosed,
          ),
        _ => throw _parseError(call, 'intervals', raw),
      },
  ];
}

List<MathRootFamily> _decodeFamilies(String raw, String call) {
  final decoded = _decode(raw, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', raw);
  }
  return [
    for (final family in decoded)
      switch (family) {
        {'value': final String value, 'period': final String period} => (
          value: value,
          period: period,
        ),
        _ => throw _parseError(call, 'root families', raw),
      },
  ];
}

MathSdkException _parseError(String call, String expected, String raw) {
  return MathSdkException(
    status: MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
    message: '$call was expected to return $expected, got: $raw',
  );
}
