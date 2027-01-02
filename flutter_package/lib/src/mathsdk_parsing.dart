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

typedef MathApproximation = ({String value, int digits});

typedef MathRootFamily = ({String value, String period});

typedef MathParametricRoot = ({
  String value,
  String? period,
  List<String> conditions,
  Map<String, String> where,
});

/// The intervals of one turn of an inequality that repeats every [period].
typedef MathPeriodicIntervals = ({String period, List<MathInterval> intervals});

typedef MathPoint = ({String x, String y});

enum MathSymmetry { even, odd, none }

enum MathDiscontinuityKind { removable, jump, infinite }

/// Where a function breaks. [left] and [right] are its limits there, or null
/// where it has no limit on that side.
typedef MathDiscontinuity = ({
  String x,
  MathDiscontinuityKind kind,
  String? left,
  String? right,
});

/// A line that the function comes close to, toward `oo` or `-oo`: [line] is
/// `2` when it is horizontal, and `x + 3` when it is oblique.
typedef MathAsymptote = ({String line, String toward});

/// What a function does, from [MathSdkTyped.studyFunction].
///
/// A null field other than [period] and [yIntercept] is one that MathSDK could
/// not find, and its name is in [unknown]. An empty list means there is none.
/// With a [period], everything is given for one turn.
final class MathFunctionStudy {
  const MathFunctionStudy({
    required this.domain,
    required this.period,
    required this.symmetry,
    required this.yIntercept,
    required this.zeros,
    required this.discontinuities,
    required this.verticalAsymptotes,
    required this.asymptotes,
    required this.increasing,
    required this.decreasing,
    required this.constant,
    required this.maxima,
    required this.minima,
    required this.concaveUp,
    required this.concaveDown,
    required this.inflections,
    required this.unknown,
  });

  final List<MathInterval> domain;
  final String? period;
  final MathSymmetry? symmetry;

  /// The value at 0, or null when it has none there. When it is not known,
  /// [unknown] has `y_intercept`.
  final String? yIntercept;
  final List<String>? zeros;
  final List<MathDiscontinuity>? discontinuities;
  final List<String>? verticalAsymptotes;
  final List<MathAsymptote>? asymptotes;
  final List<MathInterval>? increasing;
  final List<MathInterval>? decreasing;
  final List<MathInterval>? constant;
  final List<MathPoint>? maxima;
  final List<MathPoint>? minima;
  final List<MathInterval>? concaveUp;
  final List<MathInterval>? concaveDown;
  final List<MathPoint>? inflections;

  /// Among `symmetry`, `y_intercept`, `zeros`, `discontinuities`, `asymptotes`,
  /// `monotonicity` and `concavity`.
  final List<String> unknown;
}

/// The solutions of a separable equation, from
/// [MathSdkTyped.solveDifferential].
final class MathDifferentialSolution {
  const MathDifferentialSolution({
    required this.implicit,
    required this.constant,
    required this.solutions,
    required this.constantSolutions,
  });

  /// The equation of both integrals, such as `log(abs(y)) = (1/2)*x**2 + C`.
  final String implicit;

  /// The letter of the constant, or null with an initial condition.
  final String? constant;

  /// Each one is a solution where its conditions hold. Empty when `y` cannot
  /// be solved for, and [implicit] is then the answer.
  final List<({String value, List<String> conditions, String? period})>
  solutions;

  /// The numbers that are a solution too, or null when they are not known.
  final List<String>? constantSolutions;
}

/// [multiplicity] is how many times the characteristic polynomial has [value],
/// and [vectors] are as many independent eigenvectors as there are.
typedef MathEigenvalue = ({
  String value,
  int multiplicity,
  List<List<String>> vectors,
});

/// The eigenvalues of a matrix, from [MathSdkTyped.eigenvaluesOf].
typedef MathEigenvalues = ({
  /// `det(A - t*I)`, in [variable].
  String polynomial,
  String variable,

  /// The real ones in increasing order, and then the complex ones.
  List<MathEigenvalue> values,

  /// Whether there are as many independent vectors as rows, counting the ones of
  /// complex eigenvalues.
  bool isDiagonalizable,
});

enum MathConvergence { absolute, conditional, divergent }

/// Whether a series converges, from [MathSdkTyped.convergenceOfSeries].
typedef MathSeriesConvergence = ({
  MathConvergence convergence,

  /// The test that decides, such as `ratio_test`.
  String test,

  /// Only of geometric and telescoping series that converge.
  String? sum,
});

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

enum MathSystemMethod {
  elimination('elimination'),
  substitution('substitution'),
  gaussJordan('gauss_jordan'),
  cramer('cramer');

  const MathSystemMethod(this.nativeName);

  final String nativeName;
}

enum MathQuadraticMethod {
  factoring('factoring'),
  completingSquare('completing_square'),
  quadraticFormula('quadratic_formula');

  const MathQuadraticMethod(this.nativeName);

  final String nativeName;
}

enum MathLimitMethod {
  factoring('factoring'),
  conjugate('conjugate'),
  highestPower('highest_power'),
  notableLimit('notable_limit'),
  lhopital('lhopital');

  const MathLimitMethod(this.nativeName);

  final String nativeName;
}

enum MathIntegralMethod {
  substitution('substitution'),
  byParts('by_parts'),
  partialFractions('partial_fractions'),
  expansion('expansion');

  const MathIntegralMethod(this.nativeName);

  final String nativeName;
}

enum MathDeterminantMethod {
  sarrus('sarrus'),
  cofactors('cofactors'),
  rowReduction('row_reduction');

  const MathDeterminantMethod(this.nativeName);

  final String nativeName;
}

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

/// The two numbers of `factor_pair`, which multiply to [product] and add to
/// [sum].
final class MathFactorPair extends MathStepData {
  const MathFactorPair({
    required this.product,
    required this.sum,
    required this.pairs,
  });

  final String product;
  final String sum;

  /// The pairs that were tried. The last one works.
  final List<(String, String)> pairs;
}

/// The four terms of `split_middle_term`, as the areas of a rectangle with two
/// rows and two columns.
final class MathAreaModel extends MathStepData {
  const MathAreaModel({
    required this.cells,
    required this.across,
    required this.down,
  });

  /// The areas, row by row.
  final List<String> cells;

  /// The sides above the columns.
  final List<String> across;

  /// The sides beside the rows.
  final List<String> down;
}

/// What is squared in `factor_difference_of_squares` and
/// `perfect_square_trinomial`: `2*x` and `5` in `4*x**2 - 25`.
final class MathSquaredTerms extends MathStepData {
  const MathSquaredTerms({required this.first, required this.second});

  final String first;
  final String second;
}

/// The [square] of `complete_square_both_sides`: that of [half], which is half
/// of the coefficient [linear].
final class MathCompletedSquare extends MathStepData {
  const MathCompletedSquare({
    required this.linear,
    required this.half,
    required this.square,
  });

  final String linear;
  final String half;
  final String square;
}

/// The diagonals of Sarrus's rule, each one with the product of its entries.
final class MathDiagonalProducts extends MathStepData {
  const MathDiagonalProducts({required this.diagonals, required this.products});

  final List<List<String>> diagonals;
  final List<String> products;
}

/// The number that `join_constant` takes into `C`.
final class MathJoinedConstant extends MathStepData {
  const MathJoinedConstant(this.constant);

  final String constant;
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

/// The parts of `integration_by_parts`, from the formula `u*v - Integral(v*du)`.
///
/// They are not variables: after `change_variable` the integral can be in one
/// called `u`, and then [u] is `u` or `u**2`.
final class MathIntegrationByParts extends MathStepData {
  const MathIntegrationByParts({required this.u, required this.dv});

  /// The part that is differentiated, such as `log(x)` in `x*log(x)`.
  final String u;

  /// The part that is integrated, without `dx`: `x` in `x*log(x)`, and `1` in
  /// `log(x)`.
  final String dv;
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
/// `limit_at_upper_bound` and `limit_at_singular_point`, and that of an
/// expression that only has values on one side in `one_sided_domain`.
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

  /// `oo` or `-oo` when it is infinite, and `null` when the limit does
  /// not exist because the function keeps oscillating.
  final String? value;
}

/// Why a quotient is infinite in `nonzero_over_zero`: [numerator] is the value
/// it tends to, [denominator] the expression that tends to 0, and [sign] the
/// sign of [denominator] next to the point.
final class MathInfiniteQuotient extends MathStepData {
  const MathInfiniteQuotient({
    required this.numerator,
    required this.denominator,
    required this.sign,
  });

  final String numerator;
  final String denominator;
  final MathSign sign;
}

/// The limits that `limit_of_each_part` puts together.
final class MathLimitParts extends MathStepData {
  const MathLimitParts(this.parts);

  final List<({String expression, String value})> parts;
}

/// What `divide_by_highest_power` divides by, such as `x**2`.
final class MathHighestPower extends MathStepData {
  const MathHighestPower(this.power);

  final String power;
}

/// The two derivatives of `lhopital_rule`.
final class MathLhopital extends MathStepData {
  const MathLhopital({
    required this.numerator,
    required this.denominator,
    required this.numeratorDerivative,
    required this.denominatorDerivative,
  });

  final String numerator;
  final String denominator;
  final String numeratorDerivative;
  final String denominatorDerivative;
}

/// The bounds of `squeeze_bounds`: the size of [bounded], such as `sin(1/x)`,
/// is never more than [bound], so the expression stays from [lower] to
/// [upper].
final class MathSqueezeBounds extends MathStepData {
  const MathSqueezeBounds({
    required this.bounded,
    required this.bound,
    required this.lower,
    required this.upper,
  });

  final String bounded;
  final String bound;
  final String lower;
  final String upper;
}

/// The [value] that [lower] and [upper] both tend to in `squeeze_theorem`.
final class MathSqueezedLimit extends MathStepData {
  const MathSqueezedLimit({
    required this.lower,
    required this.upper,
    required this.value,
  });

  final String lower;
  final String upper;
  final String value;
}

/// A point of the curve, in `y_intercept`, `local_maximum`, `local_minimum`,
/// `inflection_point` and `use_initial_condition`.
final class MathPointData extends MathStepData {
  const MathPointData(this.point);

  final MathPoint point;
}

final class MathSymmetryData extends MathStepData {
  const MathSymmetryData(this.symmetry);

  final MathSymmetry symmetry;
}

final class MathDiscontinuityData extends MathStepData {
  const MathDiscontinuityData(this.discontinuity);

  final MathDiscontinuity discontinuity;
}

/// The asymptote `y = slope*x + offset`.
final class MathObliqueAsymptote extends MathStepData {
  const MathObliqueAsymptote({required this.slope, required this.offset});

  final String slope;
  final String offset;
}

/// What the test of a series looks at. [values] has the numbers of each test:
/// `ratio`, `first` and `sum` of a geometric series; `p`; `limit`; `with`, the
/// term it is compared with; `from`, where the integral starts; or
/// `decreases_from`.
final class MathSeriesTest extends MathStepData {
  const MathSeriesTest({
    required this.converges,
    required this.values,
    this.alternates = false,
  });

  /// What the test says of the series it looks at, which is that of the
  /// absolute values when the sign alternates.
  final bool converges;
  final Map<String, String> values;

  /// Whether the sign of the terms alternates, in `nth_term_test`.
  final bool alternates;
}

/// A matrix with a bar after its first [columns]: a system next to its right
/// side, or a matrix next to the identity.
final class MathAugmentedMatrix extends MathStepData {
  const MathAugmentedMatrix(this.columns);

  final int columns;
}

/// What a step does with a [row] of a matrix, counted from 1: it swaps it
/// [withRow], multiplies it by [factor], or adds [factor] times [withRow] to it.
/// With neither, the step only looks at the row.
final class MathRowOperation extends MathStepData {
  const MathRowOperation({
    required this.row,
    this.withRow,
    this.factor,
    this.columns,
  });

  final int row;
  final int? withRow;
  final String? factor;

  /// How many columns are on the left of the bar, if there is one.
  final int? columns;
}

/// The diagonal of a triangular matrix, whose product is the determinant, with
/// the other sign after an odd number of swaps.
final class MathDiagonal extends MathStepData {
  const MathDiagonal(this.entries);

  final List<String> entries;
}

/// The eigenvalue of the vectors that a step reads.
final class MathEigenspace extends MathStepData {
  const MathEigenspace(this.eigenvalue);

  final String eigenvalue;
}

extension MathSdkNoAnswerSteps on MathSdkNoAnswerException {
  List<MathStep> get steps => _decodeSteps(stepsJson, 'steps');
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

  /// [MathSdk.solveNonlinearSystem], as a variable-to-value map for each
  /// solution.
  List<Map<String, String>> solveNonlinearSystemPairs({
    required String equations,
    required String variables,
  }) => _decodePairs(
    solveNonlinearSystem(equations: equations, variables: variables),
    'solveNonlinearSystem',
  );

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

  MathApproximation approximateIntegral({
    required String expression,
    required String variable,
    required String lowerBound,
    required String upperBound,
  }) => _approximation(
    'integralNumeric',
    integralNumeric(
      expression: expression,
      variable: variable,
      lowerBound: lowerBound,
      upperBound: upperBound,
    ),
  );

  /// The value of an [expression] with definite integrals written as
  /// `Integral(f, x, a, b)`, such as `Integral(exp(-x^2), x, 0, 1) + 1`.
  MathApproximation approximateIntegrals(String expression) =>
      _approximation('evaluateIntegrals', evaluateIntegrals(expression));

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

  /// The intervals where a trigonometric [inequality] holds, in one turn.
  MathPeriodicIntervals solveTrigonometricIntervals({
    required String inequality,
    required String variable,
  }) => _decodePeriodicIntervals(
    solveTrigonometricInequality(inequality: inequality, variable: variable),
    'solveTrigonometricInequality',
  );

  (MathPeriodicIntervals solution, List<MathStep> steps)
  solveTrigonometricIntervalsWithSteps({
    required String inequality,
    required String variable,
  }) {
    const call = 'solveTrigonometricInequalitySteps';
    final (result, stepsJson) = solveTrigonometricInequalitySteps(
      inequality: inequality,
      variable: variable,
    );
    return (
      _decodePeriodicIntervals(result, call),
      _decodeSteps(stepsJson, call),
    );
  }

  /// Studies [expression] as a function of [variable].
  ///
  /// Throws a [MathSdkException] with
  /// [MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED] when its domain is not
  /// found, and with [MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR] when it has no
  /// real value anywhere.
  MathFunctionStudy studyFunction({
    required String expression,
    String variable = 'x',
  }) =>
      _decodeStudy(study(expression: expression, variable: variable), 'study');

  (MathFunctionStudy study, List<MathStep> steps) studyFunctionWithSteps({
    required String expression,
    String variable = 'x',
  }) {
    final (result, stepsJson) = studySteps(
      expression: expression,
      variable: variable,
    );
    return (
      _decodeStudy(result, 'studySteps'),
      _decodeSteps(stepsJson, 'studySteps'),
    );
  }

  /// The eigenvalues and eigenvectors of a square [matrix], in the form of
  /// [MathMatrix.encode].
  ///
  /// Throws a [MathSdkException] with
  /// [MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED] with letters or roots in the
  /// entries, above 8x8, and with two or more pairs of complex eigenvalues
  /// without a short exact form.
  MathEigenvalues eigenvaluesOf(String matrix) =>
      _decodeEigen(eigen(matrix), 'eigen');

  (MathEigenvalues eigenvalues, List<MathStep> steps) eigenvaluesOfWithSteps(
    String matrix,
  ) {
    final (result, stepsJson) = eigenSteps(matrix);
    return (
      _decodeEigen(result, 'eigenSteps'),
      _decodeSteps(stepsJson, 'eigenSteps'),
    );
  }

  /// Solves a separable differential [equation] such as
  /// `Derivative(y, x) = x*y`, through the point of [initialX] and [initialY]
  /// when both are given.
  MathDifferentialSolution solveDifferential({
    required String equation,
    String xVariable = 'x',
    String yVariable = 'y',
    String? initialX,
    String? initialY,
  }) => _decodeDifferential(
    solveOde(
      equation: equation,
      xVariable: xVariable,
      yVariable: yVariable,
      initialX: initialX,
      initialY: initialY,
    ),
    'solveOde',
  );

  (MathDifferentialSolution solution, List<MathStep> steps)
  solveDifferentialWithSteps({
    required String equation,
    String xVariable = 'x',
    String yVariable = 'y',
    String? initialX,
    String? initialY,
  }) {
    final (result, stepsJson) = solveOdeSteps(
      equation: equation,
      xVariable: xVariable,
      yVariable: yVariable,
      initialX: initialX,
      initialY: initialY,
    );
    return (
      _decodeDifferential(result, 'solveOdeSteps'),
      _decodeSteps(stepsJson, 'solveOdeSteps'),
    );
  }

  /// Whether the sum of [term] from [start] to infinity converges, and with
  /// which test.
  MathSeriesConvergence convergenceOfSeries({
    required String term,
    String variable = 'n',
    int start = 1,
  }) => _decodeConvergence(
    seriesConvergence(term: term, variable: variable, start: start),
    'seriesConvergence',
  );

  (MathSeriesConvergence result, List<MathStep> steps)
  convergenceOfSeriesWithSteps({
    required String term,
    String variable = 'n',
    int start = 1,
  }) {
    final (result, stepsJson) = seriesConvergenceSteps(
      term: term,
      variable: variable,
      start: start,
    );
    return (
      _decodeConvergence(result, 'seriesConvergenceSteps'),
      _decodeSteps(stepsJson, 'seriesConvergenceSteps'),
    );
  }

  List<MathParametricRoot> solveParametricRoots({
    required String equation,
    required String variable,
  }) {
    final raw = solveParametric(equation: equation, variable: variable);
    return _decodeParametricRoots(raw, 'solveParametric');
  }

  (List<MathParametricRoot> roots, List<MathStep> steps)
  solveParametricRootsWithSteps({
    required String equation,
    required String variable,
  }) {
    final (result, stepsJson) = solveParametricSteps(
      equation: equation,
      variable: variable,
    );
    return (
      _decodeParametricRoots(result, 'solveParametricSteps'),
      _decodeSteps(stepsJson, 'solveParametricSteps'),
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

  /// [MathSdk.implicitDerivativeSteps], with the trace parsed into
  /// [MathStep]s.
  (String result, List<MathStep> steps) implicitDerivativeWithSteps({
    required String equation,
    String variable = 'x',
    String dependent = 'y',
    int order = 1,
  }) {
    final (result, stepsJson) = implicitDerivativeSteps(
      equation: equation,
      variable: variable,
      dependent: dependent,
      order: order,
    );
    return (result, _decodeSteps(stepsJson, 'implicitDerivativeSteps'));
  }

  /// [MathSdk.solveSteps], with the roots and the trace parsed.
  ///
  /// With a [method], the steps of [MathSdk.solveMethodSteps].
  (List<String> roots, List<MathStep> steps) solveRootsWithSteps({
    required String equation,
    required String variable,
    MathQuadraticMethod? method,
  }) {
    final (result, stepsJson) = method == null
        ? solveSteps(equation: equation, variable: variable)
        : solveMethodSteps(
            equation: equation,
            variable: variable,
            method: method.nativeName,
          );
    return (
      _decodeList(result, 'solveSteps'),
      _decodeSteps(stepsJson, 'solveSteps'),
    );
  }

  /// [MathSdk.solveLinearSystemSteps], with the solution and the trace
  /// parsed.
  ///
  /// With a [method], the steps of [MathSdk.solveLinearSystemMethodSteps].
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
            method: method.nativeName,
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

  /// [MathSdk.solveNonlinearSystemSteps], with the solutions and the trace
  /// parsed.
  (List<Map<String, String>> pairs, List<MathStep> steps)
  solveNonlinearSystemPairsWithSteps({
    required String equations,
    required String variables,
  }) {
    final (result, stepsJson) = solveNonlinearSystemSteps(
      equations: equations,
      variables: variables,
    );
    return (
      _decodePairs(result, 'solveNonlinearSystemSteps'),
      _decodeSteps(stepsJson, 'solveNonlinearSystemSteps'),
    );
  }

  /// [MathSdk.limitSteps], with the trace parsed into [MathStep]s.
  ///
  /// With a [method], the steps of [MathSdk.limitMethodSteps].
  (String result, List<MathStep> steps) limitWithSteps({
    required String expression,
    required String variable,
    required String target,
    int direction = 0,
    MathLimitMethod? method,
  }) {
    final (result, stepsJson) = method == null
        ? limitSteps(
            expression: expression,
            variable: variable,
            target: target,
            direction: direction,
          )
        : limitMethodSteps(
            expression: expression,
            variable: variable,
            target: target,
            direction: direction,
            method: method.nativeName,
          );
    return (result, _decodeSteps(stepsJson, 'limitSteps'));
  }

  /// [MathSdk.integralSteps], with the trace parsed into [MathStep]s, or
  /// [MathSdk.integralMethodSteps] with a [method].
  ///
  /// Throws a [MathSdkDivergentIntegralException], with its own steps, when
  /// the definite integral diverges.
  (String result, List<MathStep> steps) integralWithSteps({
    required String expression,
    required String variable,
    String? lowerBound,
    String? upperBound,
    MathIntegralMethod? method,
  }) {
    final (result, stepsJson) = method == null
        ? integralSteps(
            expression: expression,
            variable: variable,
            lowerBound: lowerBound,
            upperBound: upperBound,
          )
        : integralMethodSteps(
            expression: expression,
            variable: variable,
            lowerBound: lowerBound,
            upperBound: upperBound,
            method: method.nativeName,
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

  /// [MathSdk.determinantMethodSteps], with the trace parsed into [MathStep]s.
  (String result, List<MathStep> steps) determinantWithSteps({
    required String matrix,
    required MathDeterminantMethod method,
  }) {
    final (result, stepsJson) = determinantMethodSteps(
      matrix: matrix,
      method: method.nativeName,
    );
    return (result, _decodeSteps(stepsJson, 'determinantMethodSteps'));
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

List<Map<String, String>> _decodePairs(String raw, String call) {
  final decoded = _decode(raw, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', raw);
  }
  return [
    for (final pair in decoded)
      if (pair is Map)
        {for (final entry in pair.entries) '${entry.key}': '${entry.value}'}
      else
        throw _parseError(call, 'a JSON object for each solution', raw),
  ];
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
  List<String> texts(List<Object?> values) =>
      List.unmodifiable(values.cast<String>());
  MathSign sign(String name) =>
      MathSign.values.asNameMap()[name] ??
      (throw _parseError(call, 'a sign', raw));

  return switch (data) {
    null => null,
    {'converges': final bool converges} => MathSeriesTest(
      converges: converges,
      alternates: data['alternates'] == true,
      values: Map.unmodifiable({
        for (final MapEntry(:key, :value) in data.entries)
          if (value is String) '$key': value,
      }),
    ),
    {'kind': _, 'x': _} => MathDiscontinuityData(
      _decodeDiscontinuity(data, call, raw),
    ),
    {'x': final String x, 'y': final String y} => MathPointData((x: x, y: y)),
    {'symmetry': final String symmetry} => MathSymmetryData(
      _named(MathSymmetry.values, symmetry, call, raw),
    ),
    {'slope': final String slope, 'offset': final String offset} =>
      MathObliqueAsymptote(slope: slope, offset: offset),
    {'a': final String a, 'b': final String b, 'c': final String c} =>
      MathCoefficients(a: a, b: b, c: c),
    {
      'product': final String product,
      'sum': final String sum,
      'pairs': final List<Object?> pairs,
    } =>
      MathFactorPair(
        product: product,
        sum: sum,
        pairs: List.unmodifiable([
          for (final pair in pairs)
            switch (pair) {
              [final String first, final String second] => (first, second),
              _ => throw _parseError(call, 'pairs of numbers', raw),
            },
        ]),
      ),
    {
      'cells': final List<Object?> cells,
      'across': final List<Object?> across,
      'down': final List<Object?> down,
    } =>
      MathAreaModel(
        cells: texts(cells),
        across: texts(across),
        down: texts(down),
      ),
    {'first': final String first, 'second': final String second} =>
      MathSquaredTerms(first: first, second: second),
    {
      'linear': final String linear,
      'half': final String half,
      'square': final String square,
    } =>
      MathCompletedSquare(linear: linear, half: half, square: square),
    {
      'diagonals': final List<Object?> diagonals,
      'products': final List<Object?> products,
    } =>
      MathDiagonalProducts(
        diagonals: List.unmodifiable([
          for (final diagonal in diagonals)
            switch (diagonal) {
              final List<Object?> entries => texts(entries),
              _ => throw _parseError(call, 'the entries of a diagonal', raw),
            },
        ]),
        products: texts(products),
      ),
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
    {
      'numerator': final String numerator,
      'denominator': final String denominator,
      'sign': final int side,
    } =>
      MathInfiniteQuotient(
        numerator: numerator,
        denominator: denominator,
        sign: side < 0 ? MathSign.negative : MathSign.positive,
      ),
    {'parts': final List<Object?> parts} => MathLimitParts(
      List.unmodifiable([
        for (final part in parts)
          switch (part) {
            {
              'expression': final String expression,
              'value': final String value,
            } =>
              (expression: expression, value: value),
            _ => throw _parseError(call, 'the parts of a limit', raw),
          },
      ]),
    ),
    {'power': final String power} => MathHighestPower(power),
    {
      'numerator': final String numerator,
      'denominator': final String denominator,
      'numerator_derivative': final String numeratorDerivative,
      'denominator_derivative': final String denominatorDerivative,
    } =>
      MathLhopital(
        numerator: numerator,
        denominator: denominator,
        numeratorDerivative: numeratorDerivative,
        denominatorDerivative: denominatorDerivative,
      ),
    {
      'bounded': final String bounded,
      'bound': final String bound,
      'lower': final String lower,
      'upper': final String upper,
    } =>
      MathSqueezeBounds(
        bounded: bounded,
        bound: bound,
        lower: lower,
        upper: upper,
      ),
    {
      'lower': final String lower,
      'upper': final String upper,
      'value': final String value,
    } =>
      MathSqueezedLimit(lower: lower, upper: upper, value: value),
    {'value': final String value, 'sign': final String name} =>
      MathDiscriminant(value: value, sign: sign(name)),
    {'value': final String value} => MathDiscriminant(value: value, sign: null),
    {'free_variables': final List<Object?> names} => MathFreeVariables(
      List.unmodifiable([for (final name in names) '$name']),
    ),
    {'row': final int row} => MathRowOperation(
      row: row,
      withRow: data['with'] as int?,
      factor: data['factor'] as String?,
      columns: data['columns'] as int?,
    ),
    {'columns': final int columns} => MathAugmentedMatrix(columns),
    {'diagonal': final List<Object?> entries} => MathDiagonal(
      List.unmodifiable(entries.cast<String>()),
    ),
    {'eigenvalue': final String eigenvalue} => MathEigenspace(eigenvalue),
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
    {'u': final String u, 'dv': final String dv} => MathIntegrationByParts(
      u: u,
      dv: dv,
    ),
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
    {'constant': final String constant} => MathJoinedConstant(constant),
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
    return MathColumnAddition(List.unmodifiable(additions), decimals: decimals);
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

MathApproximation _approximation(String call, String raw) =>
    switch (_decode(raw, call)) {
      {'value': final String value, 'digits': final int digits} => (
        value: value,
        digits: digits,
      ),
      _ => throw _parseError(call, 'an object with "value" and "digits"', raw),
    };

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

T _named<T extends Enum>(
  List<T> values,
  String name,
  String call,
  String raw,
) =>
    values.asNameMap()[name] ??
    (throw _parseError(call, 'one of $values', raw));

MathPeriodicIntervals _decodePeriodicIntervals(String raw, String call) =>
    switch (_decode(raw, call)) {
      {'period': final String period, 'intervals': final List<Object?> rows} =>
        (period: period, intervals: _intervalsOf(rows, call, raw)),
      _ => throw _parseError(call, 'a period and its intervals', raw),
    };

MathDiscontinuity _decodeDiscontinuity(Object? json, String call, String raw) =>
    switch (json) {
      {
        'x': final String x,
        'kind': final String kind,
        'left': final String? left,
        'right': final String? right,
      } =>
        (
          x: x,
          kind: _named(MathDiscontinuityKind.values, kind, call, raw),
          left: left,
          right: right,
        ),
      _ => throw _parseError(call, 'a discontinuity', raw),
    };

MathFunctionStudy _decodeStudy(String raw, String call) {
  final json = _decode(raw, call);
  if (json is! Map<String, Object?>) {
    throw _parseError(call, 'a JSON object', raw);
  }
  List<Object?>? list(String key) => switch (json[key]) {
    null => null,
    final List<Object?> values => values,
    _ => throw _parseError(call, 'a list in $key', raw),
  };
  List<String>? texts(String key) =>
      list(key)?.map((value) => '$value').toList(growable: false);
  List<MathInterval>? intervals(String key) => switch (list(key)) {
    null => null,
    final rows => _intervalsOf(rows, call, raw),
  };
  List<MathPoint>? points(String key) => switch (list(key)) {
    null => null,
    final rows => [
      for (final row in rows)
        switch (row) {
          {'x': final String x, 'y': final String y} => (x: x, y: y),
          _ => throw _parseError(call, 'points in $key', raw),
        },
    ],
  };
  final discontinuities = list('discontinuities');
  final asymptotes = list('asymptotes');
  return MathFunctionStudy(
    domain: intervals('domain') ?? (throw _parseError(call, 'a domain', raw)),
    period: json['period'] as String?,
    symmetry: switch (json['symmetry']) {
      final String name => _named(MathSymmetry.values, name, call, raw),
      _ => null,
    },
    yIntercept: json['y_intercept'] as String?,
    zeros: texts('zeros'),
    discontinuities: discontinuities == null
        ? null
        : [
            for (final each in discontinuities)
              _decodeDiscontinuity(each, call, raw),
          ],
    verticalAsymptotes: texts('vertical_asymptotes'),
    asymptotes: asymptotes == null
        ? null
        : [
            for (final each in asymptotes)
              switch (each) {
                {'line': final String line, 'toward': final String toward} => (
                  line: line,
                  toward: toward,
                ),
                _ => throw _parseError(call, 'asymptotes', raw),
              },
          ],
    increasing: intervals('increasing'),
    decreasing: intervals('decreasing'),
    constant: intervals('constant'),
    maxima: points('maxima'),
    minima: points('minima'),
    concaveUp: intervals('concave_up'),
    concaveDown: intervals('concave_down'),
    inflections: points('inflections'),
    unknown: texts('unknown') ?? const [],
  );
}

MathEigenvalues _decodeEigen(String raw, String call) =>
    switch (_decode(raw, call)) {
      {
        'polynomial': final String polynomial,
        'variable': final String variable,
        'eigenvalues': final List<Object?> values,
        'diagonalizable': final bool isDiagonalizable,
      } =>
        (
          polynomial: polynomial,
          variable: variable,
          values: [
            for (final each in values)
              switch (each) {
                {
                  'value': final String value,
                  'multiplicity': final int multiplicity,
                  'vectors': final List<Object?> vectors,
                } =>
                  (
                    value: value,
                    multiplicity: multiplicity,
                    vectors: [
                      for (final vector in vectors)
                        List<String>.from(vector! as List<Object?>),
                    ],
                  ),
                _ => throw _parseError(call, 'an eigenvalue', raw),
              },
          ],
          isDiagonalizable: isDiagonalizable,
        ),
      _ => throw _parseError(call, 'eigenvalues', raw),
    };

MathDifferentialSolution _decodeDifferential(String raw, String call) =>
    switch (_decode(raw, call)) {
      {
        'implicit': final String implicit,
        'constant': final String? constant,
        'solutions': final List<Object?> solutions,
        'constant_solutions': final List<Object?>? constantSolutions,
      } =>
        MathDifferentialSolution(
          implicit: implicit,
          constant: constant,
          solutions: List.unmodifiable([
            for (final solution in solutions)
              switch (solution) {
                {
                  'value': final String value,
                  'conditions': final List<Object?> conditions,
                } =>
                  (
                    value: value,
                    conditions: [for (final each in conditions) '$each'],
                    period: solution['period'] as String?,
                  ),
                _ => throw _parseError(call, 'solutions', raw),
              },
          ]),
          constantSolutions: constantSolutions == null
              ? null
              : [for (final each in constantSolutions) '$each'],
        ),
      _ => throw _parseError(call, 'the solutions of an equation', raw),
    };

MathSeriesConvergence _decodeConvergence(String raw, String call) =>
    switch (_decode(raw, call)) {
      {
        'convergence': final String convergence,
        'test': final String test,
        'sum': final String? sum,
      } =>
        (
          convergence: _named(MathConvergence.values, convergence, call, raw),
          test: test,
          sum: sum,
        ),
      _ => throw _parseError(call, 'whether a series converges', raw),
    };

List<MathInterval> _decodeIntervals(String raw, String call) {
  final decoded = _decode(raw, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', raw);
  }
  return _intervalsOf(decoded, call, raw);
}

List<MathInterval> _intervalsOf(List<Object?> rows, String call, String raw) =>
    [
      for (final interval in rows)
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

List<MathParametricRoot> _decodeParametricRoots(String raw, String call) {
  final decoded = _decode(raw, call);
  if (decoded is! List) {
    throw _parseError(call, 'a JSON array', raw);
  }
  return [
    for (final root in decoded)
      switch (root) {
        {
          'value': final String value,
          'conditions': final List<dynamic> conditions,
        }
            when root['period'] is String? &&
                root['where'] is Map<String, Object?>? &&
                conditions.every((condition) => condition is String) =>
          (
            value: value,
            period: root['period'] as String?,
            conditions: conditions.cast<String>(),
            where: {
              ...?(root['where'] as Map<String, Object?>?)
                  ?.cast<String, String>(),
            },
          ),
        _ => throw _parseError(call, 'roots with conditions', raw),
      },
  ];
}

MathSdkException _parseError(String call, String expected, String raw) {
  return MathSdkException(
    status: MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
    message: '$call was expected to return $expected, got: $raw',
  );
}
