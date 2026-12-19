import 'package:mathsdk/mathsdk.dart';
import 'package:test/test.dart';

void main() {
  late MathSdk sdk;

  setUpAll(() {
    sdk = MathSdk.open();
  });

  group('typed accessors', () {
    test('solveRoots returns the roots as a list', () {
      final roots = sdk.solveRoots(equation: 'x^2 - 4 = 0', variable: 'x');
      expect(roots, unorderedEquals(['2', '-2']));
    });

    test('solveSystem returns a variable map', () {
      expect(
        sdk.solveSystem(equations: '2*x + y = 5;x - y = 1', variables: 'x,y'),
        {'x': '2', 'y': '1'},
      );
    });

    test('matrix parses dimensions and entries', () {
      final inverse = sdk.matrix(operation: 'inverse', matrixA: '2;2;1,2,3,4');
      expect(inverse.rowCount, 2);
      expect(inverse.columnCount, 2);
      expect(inverse[(row: 0, column: 0)], '-2');
      expect(inverse[(row: 1, column: 1)], '-1/2');
      expect(inverse.rows, [
        ['-2', '1'],
        ['3/2', '-1/2'],
      ]);
    });

    test('matrix round-trips through encode', () {
      final matrix = MathMatrix.parse('2;2;1,2,3,4');
      expect(matrix.encode(), '2;2;1,2,3,4');
      expect(
        sdk.matrix(operation: 'transpose', matrixA: matrix.encode()).encode(),
        '2;2;1,3,2,4',
      );
    });

    test('evaluateWithSteps parses the reduction trace', () {
      final (result, steps) = sdk.evaluateWithSteps('2 + 3 * 4');
      expect(result, '14');
      expect(steps, isNotEmpty);
      expect(steps.first.rule, isNotEmpty);
      expect(steps.last.after, '14');
    });
  });

  group('MathMatrix.parse', () {
    test('accepts a single entry', () {
      final matrix = MathMatrix.parse('1;1;7');
      expect(matrix.values, ['7']);
      expect(matrix[(row: 0, column: 0)], '7');
    });

    test('keeps symbolic entries verbatim', () {
      expect(MathMatrix.parse('1;2;x + 1,2/3').values, ['x + 1', '2/3']);
    });

    test('rejects a missing section', () {
      expect(
        () => MathMatrix.parse('2;2'),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_PARSE_ERROR,
          ),
        ),
      );
    });

    test('rejects non-integer dimensions', () {
      expect(
        () => MathMatrix.parse('a;2;1,2'),
        throwsA(isA<MathSdkException>()),
      );
    });

    test('rejects a wrong entry count', () {
      expect(
        () => MathMatrix.parse('2;2;1,2,3'),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.message,
            'message',
            contains('Expected 4 entries'),
          ),
        ),
      );
    });

    test('exposed collections are unmodifiable', () {
      final matrix = MathMatrix.parse('1;2;1,2');
      expect(() => matrix.values.add('3'), throwsUnsupportedError);
      expect(() => matrix.rows.first.add('3'), throwsUnsupportedError);
    });

    test('copies the caller list instead of aliasing it', () {
      final source = ['1', '2'];
      final matrix = MathMatrix(rowCount: 1, columnCount: 2, values: source);
      source[0] = 'mutated';
      expect(matrix.values, ['1', '2']);
    });

    test('rejects out-of-range access', () {
      final matrix = MathMatrix.parse('1;1;7');
      expect(() => matrix[(row: 1, column: 0)], throwsRangeError);
      expect(() => matrix[(row: 0, column: 1)], throwsRangeError);
    });
  });

  group('step-by-step', () {
    List<String> rules(List<MathStep> steps) => [
      for (final step in steps) step.rule,
    ];

    test('every *Steps call returns the same result as the plain call', () {
      expect(
        sdk.derivativeSteps(expression: 'x^3', variable: 'x').$1,
        sdk.derivative(expression: 'x^3', variable: 'x'),
      );
      expect(
        sdk.integralSteps(expression: 'x^2', variable: 'x').$1,
        sdk.integral(expression: 'x^2', variable: 'x'),
      );
      expect(
        sdk.limitSteps(expression: 'sin(x)/x', variable: 'x', target: '0').$1,
        sdk.limit(expression: 'sin(x)/x', variable: 'x', target: '0'),
      );
      expect(
        sdk
            .seriesSteps(expression: 'exp(x)', variable: 'x', aroundPoint: '0')
            .$1,
        sdk.series(expression: 'exp(x)', variable: 'x', aroundPoint: '0'),
      );
    });

    test('derivative names the rules it applies', () {
      final (result, steps) = sdk.derivativeWithSteps(
        expression: '3*x^2 + sin(2*x)',
        variable: 'x',
      );
      expect(result, '6*x + 2*cos(2*x)');
      expect(
        rules(steps),
        containsAllInOrder([
          'power_rule',
          'constant_multiple',
          'chain_rule',
          'sum_rule',
        ]),
      );
      expect(steps.last.after, result);
    });

    test('solve shows the quadratic formula and parses the roots', () {
      final (roots, steps) = sdk.solveRootsWithSteps(
        equation: 'x^2 - 5*x + 6 = 0',
        variable: 'x',
      );
      expect(roots, ['2', '3']);
      expect(
        rules(steps),
        containsAllInOrder(['discriminant', 'quadratic_formula']),
      );
    });

    test('equation steps apply one operation to both sides', () {
      final (roots, steps) = sdk.solveRootsWithSteps(
        equation: '2*x + 4 = 12',
        variable: 'x',
      );
      expect(roots, ['4']);
      expect(rules(steps), [
        'subtract_both_sides',
        'simplify',
        'divide_both_sides',
        'simplify',
        'verify_solution',
      ]);
      expect(steps.first.operand, '4');
      expect(steps[2].operand, '2');
      expect(steps[1].operand, isNull);
      expect(steps[3].after, 'x = 4');
      expect(steps.last.before, '2*4 + 4 = 12');
      expect(steps.last.after, '12 = 12');
    });

    test('solve system shows Cramer rule', () {
      final (solution, steps) = sdk.solveSystemWithSteps(
        equations: 'x + y = 3;x - y = 1',
        variables: 'x,y',
      );
      expect(solution, {'x': '2', 'y': '1'});
      expect(rules(steps).where((rule) => rule == 'cramer_rule'), hasLength(2));
    });

    test('definite integral evaluates both bounds', () {
      final (result, steps) = sdk.integralWithSteps(
        expression: 'x^2',
        variable: 'x',
        lowerBound: '0',
        upperBound: '1',
      );
      expect(result, '1/3');
      expect(
        rules(steps),
        containsAllInOrder([
          'power_rule',
          'evaluate_upper_bound',
          'evaluate_lower_bound',
          'subtract_bounds',
        ]),
      );
    });

    test('matrix determinant expands by cofactors', () {
      final (result, steps) = sdk.matrixOpWithSteps(
        operation: 'determinant',
        matrixA: '3;3;1,2,3,0,1,4,5,6,0',
      );
      expect(result, '1');
      expect(rules(steps).first, 'cofactor_expansion');
    });

    test('substitute and ode traces start where the problem does', () {
      expect(
        sdk
            .substituteWithSteps(expression: 'x^2', variable: 'x', value: '3')
            .$2
            .first
            .rule,
        'substitute',
      );
      expect(
        sdk
            .odeSolveSeparableWithSteps(
              fOfX: 'x',
              gOfY: 'y',
              xVariable: 'x',
              yVariable: 'y',
            )
            .$2
            .first
            .rule,
        'separate_variables',
      );
    });

    test('errors match the plain call', () {
      expect(
        () => sdk.derivativeSteps(expression: 'x', variable: '2'),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_INVALID_ARGUMENT,
          ),
        ),
      );
    });
  });
}
