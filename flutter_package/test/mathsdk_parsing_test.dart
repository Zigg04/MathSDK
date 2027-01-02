import 'package:mathsdk/mathsdk.dart';
import 'package:test/test.dart';

void main() {
  late MathSdk sdk;

  MathStepData? dataOf(List<MathStep> steps, String rule) =>
      steps.firstWhere((step) => step.rule == rule).data;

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

    test('solveSystem maps a free variable to itself', () {
      expect(
        sdk.solveSystem(equations: 'x + y = 1;2*x + 2*y = 2', variables: 'x,y'),
        {'x': '-y + 1', 'y': 'y'},
      );
      expect(
        () =>
            sdk.solveSystem(equations: 'x + y = 1;x + y = 2', variables: 'x,y'),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR,
          ),
        ),
      );
    });

    test('solveNumericRoots returns the roots as doubles', () {
      expect(
        sdk.solveNumericRoots(
          equation: 'x^2 = 2',
          variable: 'x',
          lower: '-pi',
          upper: 'pi',
        ),
        [-1.4142135623731, 1.4142135623731],
      );
    });

    test('approximateIntegral tells how many digits are right', () {
      MathApproximation approximate(String f, String a, String b) =>
          sdk.approximateIntegral(
            expression: f,
            variable: 'x',
            lowerBound: a,
            upperBound: b,
          );

      expect(approximate('exp(-x^2)', '0', '1'), (
        value: '0.746824132812',
        digits: 12,
      ));
      expect(
        () => approximate('exp(x^2)/x', '0', '1'),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR,
          ),
        ),
      );
    });

    test('approximateIntegrals adds the errors of every integral', () {
      const area = 'Integral(exp(-x^2), x, 0, 1)';
      final sum = sdk.approximateIntegrals('$area + Integral(x, x, 0, 1)');
      expect(double.parse(sum.value), closeTo(1.246824132812427, 1e-11));
      expect(sum.digits, greaterThanOrEqualTo(11));
      for (final (expression, status) in [
        ('a*$area', MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED),
        (
          '$area + Integral(1/x, x, -1, 1)',
          MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR,
        ),
      ]) {
        expect(
          () => sdk.approximateIntegrals(expression),
          throwsA(
            isA<MathSdkException>().having((e) => e.status, 'status', status),
          ),
        );
      }
    });

    test('sampleCurve breaks the curve where it does not exist', () {
      List<List<({double x, double y})>> sample(String f, String a, String b) =>
          sdk.sampleCurve(expression: f, variable: 'x', lower: a, upper: b);

      final [left, right] = sample('1/x', '-1', '1');
      expect(left.first, (x: -1.0, y: -1.0));
      expect(left.last.y, lessThan(-1000));
      expect(right.first.y, greaterThan(1000));
      expect(right.last, (x: 1.0, y: 1.0));

      expect(sample('sqrt(x)', '-4', '4').single.first, (x: 0.0, y: 0.0));
      expect(sample('sqrt(-1 - x^2)', '-4', '4'), isEmpty);
      expect(
        () => sample('x + y', '-4', '4'),
        throwsA(
          isA<MathSdkException>().having(
            (error) => error.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_INVALID_ARGUMENT,
          ),
        ),
      );
    });

    test('solveInequalityIntervals returns each interval with its ends', () {
      expect(
        sdk.solveInequalityIntervals(inequality: 'x^2 >= 4', variable: 'x'),
        [
          (lower: '-oo', upper: '-2', lowerClosed: false, upperClosed: true),
          (lower: '2', upper: 'oo', lowerClosed: true, upperClosed: false),
        ],
      );
      expect(
        sdk.solveInequalityIntervals(inequality: 'x^2 < 0', variable: 'x'),
        isEmpty,
      );
      expect(
        () => sdk.solveInequalityIntervals(inequality: 'x = 1', variable: 'x'),
        throwsA(
          isA<MathSdkException>().having(
            (error) => error.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_INVALID_ARGUMENT,
          ),
        ),
      );
    });

    test('solveTrigonometricFamilies returns each value with its period', () {
      expect(
        sdk.solveTrigonometricFamilies(equation: 'sin(x) = 1/2', variable: 'x'),
        [
          (value: '(1/6)*pi', period: '2*pi'),
          (value: '(5/6)*pi', period: '2*pi'),
        ],
      );
      expect(
        sdk.solveTrigonometricFamilies(equation: 'sin(x) = 0', variable: 'x'),
        [(value: '0', period: 'pi')],
      );
    });

    test('solveParametricRoots returns each value with its conditions', () {
      final roots = sdk.solveParametricRoots(
        equation: 'a*x = b',
        variable: 'x',
      );
      expect(roots.map((root) => root.value), ['b/a', 'x']);
      expect(roots.map((root) => root.conditions), [
        ['a != 0'],
        ['a = 0', 'b = 0'],
      ]);
      expect(
        sdk.solveParametricRoots(
          equation: 'sqrt(x) = -a^2 - 1',
          variable: 'x',
        ),
        isEmpty,
      );
    });

    test('solveParametricRoots gives the period of a periodic solution', () {
      final roots = sdk.solveParametricRoots(
        equation: 'sin(x) = a*cos(x)',
        variable: 'x',
      );
      expect(roots.single.value, 'atan(a)');
      expect(roots.single.period, 'pi');
      expect(roots.single.conditions, isEmpty);
      expect(
        sdk
            .solveParametricRoots(equation: 'x*exp(x) = a', variable: 'x')
            .map((root) => (root.value, root.period)),
        [('lambertw(a)', null), ('lambertw(a, -1)', null)],
      );
    });

    test('solveParametricRoots names a part of the solutions of degree 4', () {
      final roots = sdk.solveParametricRoots(
        equation: 'x^4 - x = a^2',
        variable: 'x',
      );
      expect(roots.map((root) => root.value), [
        '(1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*m**(-1/2))',
        '(1/2)*sqrt(m) + (-1/2)*sqrt(-m + 2*m**(-1/2))',
      ]);
      expect(roots.first.where, {
        'm':
            '-(-1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3) + '
            '(1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3)',
      });
      expect(
        sdk
            .solveParametricRoots(equation: 'sqrt(x) = a', variable: 'x')
            .single
            .where,
        isEmpty,
      );
    });

    test('solveParametricRootsWithSteps ends in the conditions', () {
      final (roots, steps) = sdk.solveParametricRootsWithSteps(
        equation: 'sqrt(x) = a',
        variable: 'x',
      );
      expect(roots.single.value, 'a**2');
      expect(roots.single.conditions, ['a >= 0']);
      expect(steps.map((step) => step.rule), [
        'root_domain',
        'sign_condition',
        'raise_both_sides',
        'parameter_conditions',
      ]);
      expect(steps.last.after, 'x = a**2 if a >= 0');
    });

    test('solveRoots finds every root of an equation that mixes functions', () {
      expect(sdk.solveRoots(equation: 'x^2 = 2^x', variable: 'x'), [
        '-0.766664695962123',
        '2',
        '4',
      ]);
    });

    test('solveInequalityIntervalsWithSteps ends in the intervals', () {
      final (intervals, steps) = sdk.solveInequalityIntervalsWithSteps(
        inequality: '(x - 1)/(x + 2) <= 0',
        variable: 'x',
      );
      expect(intervals, [
        (lower: '-2', upper: '1', lowerClosed: false, upperClosed: true),
      ]);
      expect(steps.map((step) => step.rule), [
        'domain_restriction',
        'related_equation',
        'add_both_sides',
        'simplify',
        'verify_solution',
        'sign_table',
        'include_endpoints',
      ]);
      expect(steps.last.after, '(-2, 1]');
    });

    test('solveTrigonometricFamiliesWithSteps ends in the families', () {
      final (families, steps) = sdk.solveTrigonometricFamiliesWithSteps(
        equation: 'sin(x) = 0',
        variable: 'x',
      );
      expect(families, [(value: '0', period: 'pi')]);
      expect(steps.map((step) => step.rule), [
        'general_solution',
        'simplify_families',
      ]);
      expect(steps.last.after, 'x = k*pi');
    });

    test('steps carry their data as typed values', () {
      final (_, quadratic) = sdk.solveRootsWithSteps(
        equation: 'x^2 - 5*x + 6 = 0',
        variable: 'x',
      );
      expect(
        dataOf(quadratic, 'identify_coefficients'),
        isA<MathCoefficients>()
            .having((data) => data.a, 'a', '1')
            .having((data) => data.b, 'b', '-5')
            .having((data) => data.c, 'c', '6'),
      );
      expect(
        dataOf(quadratic, 'discriminant'),
        isA<MathDiscriminant>()
            .having((data) => data.value, 'value', '1')
            .having((data) => data.sign, 'sign', MathSign.positive),
      );
      expect(dataOf(quadratic, 'quadratic_formula'), isNull);

      final (_, addition) = sdk.evaluateWithSteps('99 + 1');
      expect(
        dataOf(addition, 'add'),
        isA<MathColumnAddition>().having((data) => data.columns, 'columns', [
          (top: 9, bottom: 1, write: 0, carry: 1),
          (top: 9, bottom: null, write: 0, carry: 1),
        ]),
      );

      final (_, subtraction) = sdk.evaluateWithSteps('834 - 478');
      expect(
        dataOf(subtraction, 'subtract'),
        isA<MathColumnSubtraction>().having(
          (data) => data.columns.first,
          'first column',
          (top: 4, bottom: 8, write: 6, borrow: 1),
        ),
      );

      expect(
        dataOf(sdk.evaluateWithSteps('3.5 + 1.25').$2, 'add'),
        isA<MathColumnAddition>()
            .having((data) => data.decimals, 'decimals', 2)
            .having(
              (data) => data.columns.first,
              'first column',
              (top: null, bottom: 5, write: 5, carry: 0),
            ),
      );
      expect(
        dataOf(sdk.evaluateWithSteps('12 - 30').$2, 'subtract'),
        isA<MathColumnSubtraction>()
            .having((data) => data.isSwapped, 'isSwapped', isTrue)
            .having((data) => data.decimals, 'decimals', 0)
            .having((data) => data.columns, 'columns', [
              (top: 0, bottom: 2, write: 8, borrow: 1),
              (top: 3, bottom: 1, write: 1, borrow: 0),
            ]),
      );

      final (_, system) = sdk.solveSystemWithSteps(
        equations: 'x + y = 1',
        variables: 'x,y',
      );
      expect(
        dataOf(system, 'read_solution'),
        isA<MathFreeVariables>().having((data) => data.names, 'names', ['y']),
      );

      final (_, inequality) = sdk.solveInequalityIntervalsWithSteps(
        inequality: '(x - 1)/(x + 2) <= 0',
        variable: 'x',
      );
      expect(
        dataOf(inequality, 'sign_table'),
        isA<MathSignTable>().having((data) => data.intervals, 'intervals', [
          (interval: '(-oo, -2)', test: '-3', sign: MathSign.positive),
          (interval: '(-2, 1)', test: '0', sign: MathSign.negative),
          (interval: '(1, oo)', test: '2', sign: MathSign.positive),
        ]),
      );

      final (_, trigonometric) = sdk.solveTrigonometricFamiliesWithSteps(
        equation: 'cos(x) = -1/2',
        variable: 'x',
      );
      expect(
        dataOf(trigonometric, 'general_solution'),
        isA<MathReferenceAngle>().having(
          (data) => data.angle,
          'angle',
          '(2/3)*pi',
        ),
      );
    });

    test('a long division carries its layout', () {
      final (_, division) = sdk.polynomialDivisionWithSteps(
        dividend: 'x^3 - 2*x^2 + 4',
        divisor: 'x^2 + 1',
        variable: 'x',
      );
      final layout = division.last.data! as MathLongDivision;
      expect(layout.dividend, ['1', '-2', '0', '4']);
      expect(layout.divisor, ['1', '0', '1']);
      expect(layout.quotient, ['1', '-2']);
      expect(layout.rounds.first.product, ['1', '0', '1', null]);
      expect(layout.rounds.first.rest, [null, '-2', '-1', '4']);
      expect(layout.rounds.last.product, [null, '-2', '0', '-2']);
      expect(layout.rounds.last.rest, [null, null, '-1', '6']);

      final (_, integral) = sdk.integralWithSteps(
        expression: 'x^2/(x + 1)',
        variable: 'x',
      );
      expect(integral.first.data, isA<MathLongDivision>());

      final (_, roots) = sdk.solveRootsWithSteps(
        equation: 'x^3 - 6*x^2 + 11*x - 6 = 0',
        variable: 'x',
      );
      expect(
        dataOf(roots, 'polynomial_division'),
        isA<MathLongDivision>().having(
          (data) => data.dividend,
          'dividend',
          ['1', '-6', '11', '-6'],
        ),
      );
    });

    test('integration by parts says what u and dv are', () {
      for (final (integrand, u, dv) in [
        ('x*exp(x)', 'x', 'exp(x)'),
        ('x*log(x)', 'log(x)', 'x'),
        ('log(x)', 'log(x)', '1'),
      ]) {
        final (_, steps) = sdk.integralWithSteps(
          expression: integrand,
          variable: 'x',
        );
        expect(
          dataOf(steps, 'integration_by_parts'),
          isA<MathIntegrationByParts>()
              .having((data) => data.u, 'u', u)
              .having((data) => data.dv, 'dv', dv),
        );
      }
    });

    test('limit steps carry what each rule used', () {
      List<MathStep> stepsOf(String expression, String target, [int side = 0]) {
        final (_, steps) = sdk.limitWithSteps(
          expression: expression,
          variable: 'x',
          target: target,
          direction: side,
        );
        return steps;
      }

      expect(
        dataOf(stepsOf('log(x)/x', 'oo'), 'lhopital_rule'),
        isA<MathLhopital>()
            .having((data) => data.numerator, 'numerator', 'log(x)')
            .having((data) => data.denominator, 'denominator', 'x')
            .having((data) => data.numeratorDerivative, 'top', 'x**(-1)')
            .having((data) => data.denominatorDerivative, 'bottom', '1'),
      );
      for (final (side, sign) in [
        (1, MathSign.positive),
        (-1, MathSign.negative),
      ]) {
        expect(
          dataOf(stepsOf('1/(x - 2)', '2', side), 'nonzero_over_zero'),
          isA<MathInfiniteQuotient>()
              .having((data) => data.numerator, 'numerator', '1')
              .having((data) => data.denominator, 'denominator', 'x - 2')
              .having((data) => data.sign, 'sign', sign),
        );
      }
      final quotient = stepsOf('(3*x**2 + 1)/(x**2 - 5)', 'oo');
      expect(
        dataOf(quotient, 'divide_by_highest_power'),
        isA<MathHighestPower>().having((data) => data.power, 'power', 'x**2'),
      );
      expect(
        dataOf(quotient, 'limit_of_each_part'),
        isA<MathLimitParts>().having((data) => data.parts, 'parts', [
          (expression: '3 + x**(-2)', value: '3'),
          (expression: '1 - 5*x**(-2)', value: '1'),
        ]),
      );
      final squeezed = stepsOf('x*sin(1/x)', '0');
      expect(
        dataOf(squeezed, 'squeeze_bounds'),
        isA<MathSqueezeBounds>()
            .having((data) => data.bounded, 'bounded', 'sin(x**(-1))')
            .having((data) => data.bound, 'bound', '1')
            .having((data) => data.lower, 'lower', '-abs(x)')
            .having((data) => data.upper, 'upper', 'abs(x)'),
      );
      expect(
        dataOf(squeezed, 'squeeze_theorem'),
        isA<MathSqueezedLimit>()
            .having((data) => data.lower, 'lower', '-abs(x)')
            .having((data) => data.upper, 'upper', 'abs(x)')
            .having((data) => data.value, 'value', '0'),
      );
    });

    test('arithmetic steps say where they act in the whole expression', () {
      final (_, steps) = sdk.evaluateWithSteps('(2+3)*(2+3)');
      expect(
        [
          for (final MathStep(:context!) in steps)
            (
              context.before,
              context.beforeRange,
              context.after,
              context.afterRange,
            ),
        ],
        [
          (
            '(2 + 3)*(2 + 3)',
            (start: 0, end: 7),
            '5*(2 + 3)',
            (start: 0, end: 1),
          ),
          ('5*(2 + 3)', (start: 2, end: 9), '5*5', (start: 2, end: 3)),
          ('5*5', (start: 0, end: 3), '25', (start: 0, end: 2)),
        ],
      );
    });

    test('only the range of a step changes, and the value is kept', () {
      for (final expression in [
        '2*(3 + 4) - 5',
        '5 - (3 - 8)',
        '5 + (1 - 4)*4',
        '-(2 - 5)*3',
        '7 - -(2 - 5)*3',
        '-2**2 + (1 - 3)**2',
        '2**(3 - 5)',
        '2*(6/4)',
        '12/(2*3)/(4/2)',
        '8/(4*(1 - 3))',
        '1/2 + 1/3*(4 - 1)',
        '2 - (2/3 - 5/6)',
        '3*(sqrt(72) - 1)',
        'sqrt(3*(5 - 2)) + 4',
        '2*log(8) - (1 - 4)',
        '(1 - 4)**(1 + 1)*2',
        'x*(2 + 3) - (1 - 4)*x**2',
        '(x + 1)*(2 - 5)/(3 + x)',
        '3 + 2*x + 4*x',
      ]) {
        final (_, steps) = sdk.evaluateWithSteps(expression);
        final placed = [
          for (final step in steps)
            if (step.context case final context?) (step, context),
        ];
        expect(placed, isNotEmpty, reason: expression);
        for (final (step, context) in placed) {
          final MathStepContext(:before, :beforeRange, :after, :afterRange) =
              context;
          final reason = '$expression: $before -> $after';
          String outside(String text, MathRange range) =>
              text.replaceRange(range.start, range.end, '_');
          expect(
            outside(before, beforeRange),
            outside(after, afterRange),
            reason: reason,
          );
          expect(
            sdk
                .equivalence(
                  expressionA: before.substring(
                    beforeRange.start,
                    beforeRange.end,
                  ),
                  expressionB: step.before,
                  variable: 'x',
                )
                .equivalent,
            isTrue,
            reason: reason,
          );
          expect(
            after.substring(afterRange.start, afterRange.end),
            anyOf(step.after, '(${step.after})'),
            reason: reason,
          );
          for (final whole in [before, after]) {
            expect(
              sdk
                  .equivalence(
                    expressionA: whole,
                    expressionB: expression,
                    variable: 'x',
                  )
                  .equivalent,
              isTrue,
              reason: reason,
            );
          }
        }
      }
    });

    test('each step starts where the previous one ended', () {
      for (final expression in [
        '2*(6/4)',
        '2*(1/2 + 1/3)',
        '2*(3 + 4) - 5',
        '5 + (1 - 4)*4',
        '7 - -(2 - 5)*3',
        '-2**2 + (1 - 3)**2',
        '12/(2*3)/(4/2)',
        '8/(4*(1 - 3))',
        '1/2 + 1/3*(4 - 1)',
        '3*(sqrt(72) - 1)',
        '(1/2)**(1 + 1)*(2/3)',
        '-4 + 1/(1 - 3)',
        'sqrt(12) + 1 + 4',
      ]) {
        final (_, steps) = sdk.evaluateWithSteps(expression);
        final contexts = [for (final step in steps) ?step.context];
        for (var i = 1; i < contexts.length; i++) {
          expect(
            contexts[i].before,
            contexts[i - 1].after,
            reason: '$expression, step ${i + 1}',
          );
        }
      }
    });

    test('a system shows the steps of the method asked for', () {
      List<MathStep> steps(MathSystemMethod method) {
        final (solution, steps) = sdk.solveSystemWithSteps(
          equations: '2*x + y = 5; x - y = 1',
          variables: 'x,y',
          method: method,
        );
        expect(solution, {'x': '2', 'y': '1'});
        return steps;
      }

      final added = steps(MathSystemMethod.elimination).first;
      expect(added.rule, 'add_equations');
      expect(added.before, '2*x + y = 5, x - y = 1');
      expect(added.after, '3*x = 6');

      final substituted = steps(
        MathSystemMethod.substitution,
      ).firstWhere((step) => step.rule == 'substitute_expression');
      expect(substituted.operand, 'y = -2*x + 5');
      expect(substituted.after, 'x - (-2*x + 5) = 1');
    });

    test('a quadratic equation shows the steps of the method asked for', () {
      List<MathStep> steps(String equation, MathQuadraticMethod method) {
        final (roots, steps) = sdk.solveRootsWithSteps(
          equation: equation,
          variable: 'x',
          method: method,
        );
        expect(roots, sdk.solveRoots(equation: equation, variable: 'x'));
        return steps;
      }

      final factored = steps(
        'x^2 + 5*x + 6 = 0',
        MathQuadraticMethod.factoring,
      );
      final pair = factored[0].data! as MathFactorPair;
      expect((pair.product, pair.sum), ('6', '5'));
      expect(pair.pairs, [('1', '6'), ('2', '3')]);
      final area = factored[1].data! as MathAreaModel;
      expect(area.cells, ['x**2', '2*x', '3*x', '6']);
      expect(area.across, ['x', '2']);
      expect(area.down, ['x', '3']);

      final difference =
          steps('4*x^2 - 25 = 0', MathQuadraticMethod.factoring)
                  .firstWhere(
                    (step) => step.rule == 'factor_difference_of_squares',
                  )
                  .data!
              as MathSquaredTerms;
      expect((difference.first, difference.second), ('2*x', '5'));

      final completed = steps(
        'x^2 + 6*x = 7',
        MathQuadraticMethod.completingSquare,
      ).first;
      expect(completed.operand, '9');
      final square = completed.data! as MathCompletedSquare;
      expect((square.linear, square.half, square.square), ('6', '3', '9'));

      expect(
        steps(
          'x^2 + 5*x + 6 = 0',
          MathQuadraticMethod.quadraticFormula,
        ).map((step) => step.rule),
        contains('quadratic_formula'),
      );
      expect(
        () => steps('x^2 + x = 1', MathQuadraticMethod.factoring),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED,
          ),
        ),
      );
    });

    test('a determinant shows the steps of the method asked for', () {
      for (final method in MathDeterminantMethod.values) {
        final (result, steps) = sdk.determinantWithSteps(
          matrix: '3;3;2,1,3,0,4,1,5,2,6',
          method: method,
        );
        expect(result, '-11', reason: '$method');
        expect(steps.last.after, '-11', reason: '$method');
      }
      final (_, steps) = sdk.determinantWithSteps(
        matrix: '3;3;2,1,3,0,4,1,5,2,6',
        method: MathDeterminantMethod.sarrus,
      );
      expect((steps.first.data! as MathAugmentedMatrix).columns, 3);
      final falling = steps[1].data! as MathDiagonalProducts;
      expect(falling.diagonals, [
        ['2', '4', '6'],
        ['1', '1', '5'],
        ['3', '0', '2'],
      ]);
      expect(falling.products, ['48', '5', '0']);
    });

    test('a limit and an integral show the steps of the method asked for', () {
      for (final (expression, target, method, rule) in [
        ('(x^2 - 4)/(x - 2)', '2', MathLimitMethod.factoring, 'factor'),
        (
          '(sqrt(x + 1) - 1)/x',
          '0',
          MathLimitMethod.conjugate,
          'multiply_by_conjugate',
        ),
        (
          '(2*x + 1)/(x - 3)',
          'oo',
          MathLimitMethod.highestPower,
          'divide_by_highest_power',
        ),
        ('sin(3*x)/x', '0', MathLimitMethod.notableLimit, 'notable_limit'),
        ('sin(3*x)/x', '0', MathLimitMethod.lhopital, 'lhopital_rule'),
      ]) {
        final (result, steps) = sdk.limitWithSteps(
          expression: expression,
          variable: 'x',
          target: target,
          method: method,
        );
        expect(
          result,
          sdk.limit(expression: expression, variable: 'x', target: target),
        );
        expect(steps.map((step) => step.rule), contains(rule));
      }

      for (final (expression, method, rule) in [
        ('(2*x + 1)^5', MathIntegralMethod.substitution, 'change_variable'),
        ('x*exp(x)', MathIntegralMethod.byParts, 'integration_by_parts'),
        (
          '1/(x^2 - 1)',
          MathIntegralMethod.partialFractions,
          'partial_fractions',
        ),
        ('(x + 1)^2', MathIntegralMethod.expansion, 'expand'),
      ]) {
        final (result, steps) = sdk.integralWithSteps(
          expression: expression,
          variable: 'x',
          method: method,
        );
        expect(result, sdk.integral(expression: expression, variable: 'x'));
        expect(steps.map((step) => step.rule), contains(rule));
        expect(steps.last.after, result);
      }
      final (_, expanded) = sdk.integralWithSteps(
        expression: '(x + 1)^2',
        variable: 'x',
        method: MathIntegralMethod.expansion,
      );
      expect((expanded.last.data! as MathJoinedConstant).constant, '-1/3');
      expect(
        () => sdk.integralWithSteps(
          expression: '1/(2*x - 1)^2',
          variable: 'x',
          lowerBound: '0',
          upperBound: '1',
          method: MathIntegralMethod.substitution,
        ),
        throwsA(isA<MathSdkException>()),
      );
    });

    test('solveNonlinearSystemPairs lists every pair', () {
      expect(
        sdk.solveNonlinearSystemPairs(
          equations: 'x*y = 6; x + y = 5',
          variables: 'x,y',
        ),
        [
          {'x': '2', 'y': '3'},
          {'x': '3', 'y': '2'},
        ],
      );
      expect(
        sdk.solveNonlinearSystemPairs(
          equations: 'x^2 + y^2 = 1; x + y = 2',
          variables: 'x,y',
        ),
        isEmpty,
      );
      expect(
        () => sdk.solveNonlinearSystemPairs(
          equations: 'x^2 + y^2 = 4; 2*x^2 + 2*y^2 = 8',
          variables: 'x,y',
        ),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED,
          ),
        ),
      );
    });

    test('a nonlinear system ends its steps by pairing the values', () {
      final (pairs, steps) = sdk.solveNonlinearSystemPairsWithSteps(
        equations: 'x^2 + y^2 = 5; x - y = 1',
        variables: 'x,y',
      );
      expect(pairs, [
        {'x': '-1', 'y': '-2'},
        {'x': '2', 'y': '1'},
      ]);
      expect(
        steps
            .firstWhere((step) => step.rule == 'substitute_expression')
            .operand,
        'x = y + 1',
      );
      expect(
        steps.firstWhere((step) => step.rule == 'pair_solutions').after,
        'x = -1, y = -2, x = 2, y = 1',
      );
    });

    test('steps that already show the whole line have no context', () {
      final (_, equation) = sdk.solveRootsWithSteps(
        equation: '2*x + 3 = 11',
        variable: 'x',
      );
      expect(equation.map((step) => step.context), everyElement(isNull));

      final (_, substitution) = sdk.substituteWithSteps(
        expression: 'x^2 + x',
        variable: 'x',
        value: '3',
      );
      expect(substitution.first.rule, 'substitute');
      expect(substitution.first.context, isNull);
      expect(substitution[1].context?.after, '9 + 3');
    });

    test('a rule lists the steps it combines', () {
      final (_, steps) = sdk.derivativeWithSteps(
        expression: 'x^3 - 3*x',
        variable: 'x',
      );
      expect(steps.last.rule, 'sum_rule');
      expect(steps.last.parts, [0, 1]);
      expect(steps.first.parts, isEmpty);
    });

    test('primeFactorization returns each prime with its exponent', () {
      expect(sdk.primeFactorization('360'), [
        (prime: 2, exponent: 3),
        (prime: 3, exponent: 2),
        (prime: 5, exponent: 1),
      ]);
      expect(sdk.primeFactorization('1'), isEmpty);
    });

    test('polynomialDivision returns the quotient and the remainder', () {
      expect(
        sdk.polynomialDivision(
          dividend: 'x^2',
          divisor: 'x + 1',
          variable: 'x',
        ),
        (quotient: 'x - 1', remainder: '1'),
      );
      expect(
        () => sdk.polynomialDivision(
          dividend: 'x^2',
          divisor: '0',
          variable: 'x',
        ),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_DIVISION_BY_ZERO,
          ),
        ),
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

    test('implicitDerivative differentiates both sides and solves', () {
      final (result, steps) = sdk.implicitDerivativeWithSteps(
        equation: 'x^2 + y^2 = 1',
      );
      expect(result, '-x/y');
      expect(sdk.implicitDerivative(equation: 'x^2 + y^2 = 1'), result);
      expect(
        rules(steps),
        containsAllInOrder([
          'differentiate_both_sides',
          'sum_rule',
          'differentiated_sides',
          'gather_derivative',
          'divide_both_sides',
        ]),
      );
      expect(steps.last.after, 'Derivative(y, x) = -x/y');
      expect(
        sdk.implicitDerivative(
          equation: 'x^2 + y^2 = 1',
          variable: 'y',
          dependent: 'x',
          order: 2,
        ),
        '-1/x**3',
      );
      expect(
        () => sdk.implicitDerivative(equation: 'x^2 + y^2 = -1'),
        throwsA(isA<MathSdkException>()),
      );
    });

    test('solveTrigonometricIntervals gives one turn', () {
      final (solution, steps) = sdk.solveTrigonometricIntervalsWithSteps(
        inequality: 'sin(x) >= 1/2',
        variable: 'x',
      );
      expect(solution.period, '2*pi');
      expect(solution.intervals, [
        (
          lower: '(1/6)*pi',
          upper: '(5/6)*pi',
          lowerClosed: true,
          upperClosed: true,
        ),
      ]);
      expect(steps, isNotEmpty);
      expect(
        sdk
            .solveTrigonometricIntervals(
              inequality: 'sin(x) > 2',
              variable: 'x',
            )
            .intervals,
        isEmpty,
      );
    });

    test('studyFunction gives each part of the study', () {
      final (study, steps) = sdk.studyFunctionWithSteps(
        expression: 'x^3 - 3*x',
      );
      expect(study.domain.single.lower, '-oo');
      expect(study.period, isNull);
      expect(study.symmetry, MathSymmetry.odd);
      expect(study.zeros, ['-sqrt(3)', '0', 'sqrt(3)']);
      expect(study.maxima, [(x: '-1', y: '2')]);
      expect(study.minima, [(x: '1', y: '-2')]);
      expect(study.decreasing, [
        (lower: '-1', upper: '1', lowerClosed: false, upperClosed: false),
      ]);
      expect(study.inflections, [(x: '0', y: '0')]);
      expect(study.unknown, isEmpty);
      expect(
        dataOf(steps, 'function_symmetry'),
        isA<MathSymmetryData>().having(
          (data) => data.symmetry,
          'symmetry',
          MathSymmetry.odd,
        ),
      );
      expect(
        dataOf(steps, 'local_maximum'),
        isA<MathPointData>().having((data) => data.point, 'point', (
          x: '-1',
          y: '2',
        )),
      );
      expect(
        dataOf(steps, 'monotonicity'),
        isA<MathSignTable>().having(
          (data) => [for (final row in data.intervals) row.sign],
          'signs',
          [MathSign.positive, MathSign.negative, MathSign.positive],
        ),
      );
    });

    test('studyFunctionWithSteps gives the slope of an oblique asymptote', () {
      final (_, steps) = sdk.studyFunctionWithSteps(
        expression: '(2*x^2 - 3*x + 1)/x',
      );
      expect(
        dataOf(steps, 'oblique_asymptote'),
        isA<MathObliqueAsymptote>()
            .having((data) => data.slope, 'slope', '2')
            .having((data) => data.offset, 'offset', '-3'),
      );
    });

    test('studyFunction says how a function breaks and what is not known', () {
      final hole = sdk.studyFunction(expression: '(x^2 - 9)/(x - 3)');
      expect(hole.discontinuities, [
        (x: '3', kind: MathDiscontinuityKind.removable, left: '6', right: '6'),
      ]);
      expect(hole.asymptotes, [
        (line: 'x + 3', toward: 'oo'),
        (line: 'x + 3', toward: '-oo'),
      ]);
      final partial = sdk.studyFunction(expression: 'sin(x) + 1/(x - 1)');
      expect(partial.zeros, isNull);
      expect(partial.increasing, isNull);
      expect(partial.verticalAsymptotes, ['1']);
      expect(partial.unknown, contains('monotonicity'));
      expect(
        () => sdk.studyFunctionWithSteps(expression: 'sqrt(-1 - x^2)'),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR,
          ),
        ),
      );
    });

    test('eigenvaluesOf gives each value with its vectors', () {
      final (found, steps) = sdk.eigenvaluesOfWithSteps('2;2;2,1,1,2');
      expect(found.polynomial, 't**2 - 4*t + 3');
      expect(found.variable, 't');
      expect(found.isDiagonalizable, isTrue);
      expect([for (final each in found.values) each.value], ['1', '3']);
      expect(found.values.first.multiplicity, 1);
      expect(found.values.first.vectors, [
        ['1', '-1'],
      ]);
      expect(steps.first.rule, 'characteristic_matrix');
      expect(
        steps.last.data,
        isA<MathEigenspace>().having((e) => e.eigenvalue, 'eigenvalue', '3'),
      );
      expect(sdk.eigenvaluesOf('2;2;1,1,0,1').isDiagonalizable, isFalse);
      expect(
        () => sdk.eigenvaluesOf('2;2;a,1,1,2'),
        throwsA(
          isA<MathSdkException>().having(
            (e) => e.status,
            'status',
            MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED,
          ),
        ),
      );
    });

    test('a 3x3 system is reduced row by row', () {
      const equations = 'x+y+2*z=9; 2*x+4*y-3*z=1; 3*x+6*y-5*z=0';
      final (solution, steps) = sdk.solveSystemWithSteps(
        equations: equations,
        variables: 'x,y,z',
      );
      expect(solution, {'x': '1', 'y': '2', 'z': '3'});
      expect(
        steps.first.data,
        isA<MathAugmentedMatrix>().having((e) => e.columns, 'columns', 3),
      );
      expect(
        steps[1].data,
        isA<MathRowOperation>()
            .having((e) => e.row, 'row', 2)
            .having((e) => e.withRow, 'withRow', 1)
            .having((e) => e.factor, 'factor', '-2')
            .having((e) => e.columns, 'columns', 3),
      );
      final (_, cramer) = sdk.solveSystemWithSteps(
        equations: equations,
        variables: 'x,y,z',
        method: MathSystemMethod.cramer,
      );
      expect(cramer.last.rule, 'cramer_rule');
      final (_, rows) = sdk.solveSystemWithSteps(
        equations: 'x + y = 3; x - y = 1',
        variables: 'x,y',
        method: MathSystemMethod.gaussJordan,
      );
      expect(rows.first.rule, 'augmented_matrix');
    });

    test('a large determinant ends in its diagonal', () {
      final (value, steps) = sdk.matrixOpWithSteps(
        operation: 'determinant',
        matrixA: '5;5;2,0,0,0,0,0,3,0,0,0,0,0,1,0,0,0,0,0,1,0,0,0,0,0,5',
      );
      expect(value, '30');
      expect(
        steps.single.data,
        isA<MathDiagonal>().having((e) => e.entries, 'entries', [
          '2', '3', '1', '1', '5', //
        ]),
      );
    });

    test('what has no answer throws the steps that show it', () {
      expect(
        () => sdk.solveSystemWithSteps(
          equations: 'x + y = 1; x + y = 2',
          variables: 'x,y',
        ),
        throwsA(
          isA<MathSdkNoAnswerException>()
              .having((e) => e.steps.last.rule, 'rule', 'inconsistent_row')
              .having((e) => e.steps.last.after, 'after', '0 = 1')
              .having(
                (e) => e,
                'not an integral',
                isNot(isA<MathSdkDivergentIntegralException>()),
              ),
        ),
      );
      expect(
        () => sdk.matrixOpWithSteps(
          operation: 'inverse',
          matrixA: '2;2;1,2,2,4',
        ),
        throwsA(
          isA<MathSdkNoAnswerException>().having(
            (e) => e.steps.last.rule,
            'rule',
            'singular_matrix',
          ),
        ),
      );
    });

    test('solveDifferential separates the variables', () {
      final general = sdk.solveDifferential(equation: 'Derivative(y, x) = x*y');
      expect(general.implicit, 'log(abs(y)) = (1/2)*x**2 + C');
      expect(general.constant, 'C');
      expect(general.solutions.single.value, 'C*exp((1/2)*x**2)');
      expect(general.constantSolutions, ['0']);

      final (one, steps) = sdk.solveDifferentialWithSteps(
        equation: 'Derivative(y, x) = x*y',
        initialX: '0',
        initialY: '3',
      );
      expect(one.constant, isNull);
      expect(one.solutions.single.value, '3*exp((1/2)*x**2)');
      expect(
        dataOf(steps, 'use_initial_condition'),
        isA<MathPointData>().having((data) => data.point, 'point', (
          x: '0',
          y: '3',
        )),
      );

      final unknown = sdk.solveDifferential(
        equation: 'Derivative(y, x) = cos(y)^2',
      );
      expect(unknown.constantSolutions, isNull);
      expect(unknown.solutions.single.period, 'pi');
    });

    test('nth_term_test says whether the sign alternates', () {
      for (final (term, alternates) in [
        ('(-1)^n*n/(n + 1)', true),
        ('n/(n + 1)', false),
      ]) {
        final (_, steps) = sdk.convergenceOfSeriesWithSteps(
          term: term,
          start: 1,
        );
        expect(
          dataOf(steps, 'nth_term_test'),
          isA<MathSeriesTest>().having(
            (data) => data.alternates,
            'alternates',
            alternates,
          ),
        );
      }
    });

    test('convergenceOfSeries names the test that decides', () {
      final (geometric, steps) = sdk.convergenceOfSeriesWithSteps(
        term: '(1/2)^n',
        start: 0,
      );
      expect(geometric, (
        convergence: MathConvergence.absolute,
        test: 'geometric_series',
        sum: '2',
      ));
      expect(
        dataOf(steps, 'geometric_series'),
        isA<MathSeriesTest>()
            .having((data) => data.converges, 'converges', isTrue)
            .having((data) => data.values, 'values', {
              'ratio': '1/2',
              'first': '1',
              'sum': '2',
            }),
      );
      expect(
        sdk.convergenceOfSeries(term: '(-1)^n/n').convergence,
        MathConvergence.conditional,
      );
      expect(
        sdk.convergenceOfSeries(term: '1/n'),
        (
          convergence: MathConvergence.divergent,
          test: 'p_series',
          sum: null,
        ),
      );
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

    test('prime factorization divides by one prime at a time', () {
      final (factors, steps) = sdk.primeFactorizationWithSteps('12');
      expect(factors, sdk.primeFactorization('12'));
      expect(rules(steps), [
        'divide_by_prime',
        'divide_by_prime',
        'divide_by_prime',
        'prime_factorization',
      ]);
      expect([for (final step in steps) step.operand], ['2', '2', '3', null]);
      expect(steps.last.after, '2**2*3');
    });

    test('polynomial division goes one term of the quotient at a time', () {
      final (result, steps) = sdk.polynomialDivisionWithSteps(
        dividend: 'x^2',
        divisor: 'x + 1',
        variable: 'x',
      );
      expect(result, (quotient: 'x - 1', remainder: '1'));
      expect(rules(steps), [
        'divide_leading_terms',
        'multiply_by_divisor',
        'subtract_product',
        'divide_leading_terms',
        'multiply_by_divisor',
        'subtract_product',
        'polynomial_division',
      ]);
    });

    test('improper integral takes a limit at the infinite bound', () {
      final (result, steps) = sdk.integralWithSteps(
        expression: 'exp(-x)',
        variable: 'x',
        lowerBound: '0',
        upperBound: 'oo',
      );
      expect(result, '1');
      expect(
        rules(steps),
        containsAllInOrder([
          'limit_at_upper_bound',
          'evaluate_lower_bound',
          'subtract_bounds',
        ]),
      );
    });

    test('an integral by partial fractions finds its coefficients', () {
      final (result, steps) = sdk.integralWithSteps(
        expression: '1/(x^2 + x)',
        variable: 'x',
      );
      expect(result, 'log(abs(x)) - log(abs(x + 1)) + C');
      expect(
        rules(steps),
        containsAllInOrder([
          'factor_denominator',
          'partial_fractions_form',
          'clear_denominators',
          'find_coefficients',
          'partial_fractions',
          'sum_rule',
        ]),
      );
      final found = steps.firstWhere(
        (step) => step.rule == 'find_coefficients',
      );
      expect(found.after, 'A = 1, B = -1');
    });

    test('a change of variable has its steps in the new variable', () {
      final (_, steps) = sdk.integralWithSteps(
        expression: 'atan(6*x + 1)',
        variable: 'x',
      );
      expect(steps.first.rule, 'change_variable');
      expect(steps.first.before, 'u = 6*x + 1');
      expect(steps.first.after, '(1/6)*Integral(atan(u), u)');
      final back = steps[steps.length - 2];
      expect(back.rule, 'linear_substitution');
      expect(back.before, 'Integral(atan(6*x + 1), x)');
      expect(back.parts, [steps.length - 3]);
    });

    MathSdkException failure(String expression, String lower, String upper) {
      try {
        sdk.integralWithSteps(
          expression: expression,
          variable: 'x',
          lowerBound: lower,
          upperBound: upper,
        );
      } on MathSdkException catch (error) {
        return error;
      }
      fail('$expression from $lower to $upper has a value');
    }

    test('an integral that diverges says where and why', () {
      final error = failure('(x+1)/(2*x-6)', '6', '2');
      expect(error.status, MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR);
      final steps = (error as MathSdkDivergentIntegralException).steps;

      expect(steps.first.rule, 'singular_point');
      expect(steps.first.before, '2*x - 6 = 0');
      expect(steps.first.after, 'x = 3');
      expect(
        steps.first.data,
        isA<MathSingularPoint>()
            .having((data) => data.point, 'point', '3')
            .having(
              (data) => data.position,
              'position',
              MathPointPosition.inside,
            ),
      );
      final limit = steps[steps.length - 2];
      expect(limit.rule, 'limit_at_singular_point');
      expect(limit.before, 'Limit((1/2)*x + 2*log(abs(2*x - 6)), x, 3)');
      expect(
        limit.data,
        isA<MathOneSidedLimit>()
            .having((data) => data.point, 'point', '3')
            .having((data) => data.direction, 'direction', 1)
            .having((data) => data.value, 'value', '-oo'),
      );
      expect(steps.last.rule, 'integral_diverges');
      expect(steps.last.after, 'Diverges');
      expect(steps.last.data, isA<MathSingularPoint>());
    });

    test('an integral that diverges at a bound or without a limit', () {
      List<MathStep> stepsOf(String expression, String lower, String upper) =>
          (failure(expression, lower, upper)
                  as MathSdkDivergentIntegralException)
              .steps;

      expect(
        stepsOf('1/x', '0', '1').first.data,
        isA<MathSingularPoint>().having(
          (data) => data.position,
          'position',
          MathPointPosition.lowerBound,
        ),
      );
      expect(
        stepsOf('1/x', '1', 'oo').last.data,
        isA<MathSingularPoint>()
            .having((data) => data.point, 'point', 'oo')
            .having(
              (data) => data.position,
              'position',
              MathPointPosition.upperBound,
            ),
      );
      final oscillating = stepsOf('sin(x)', '0', 'oo');
      expect(
        oscillating[oscillating.length - 2].data,
        isA<MathOneSidedLimit>().having((data) => data.value, 'value', isNull),
      );
      expect(rules(stepsOf('exp(x)/x', '-1', '1')), [
        'singular_point',
        'integral_diverges',
      ]);
    });

    test('an integrand that is not real is not a divergent integral', () {
      final error = failure('sqrt(x)', '-1', '1');
      expect(error.status, MathSdkStatus.MATHSDK_STATUS_DOMAIN_ERROR);
      expect(error, isNot(isA<MathSdkDivergentIntegralException>()));
      expect(
        failure('exp(x^2)', '0', '1').status,
        MathSdkStatus.MATHSDK_STATUS_NOT_IMPLEMENTED,
      );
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
