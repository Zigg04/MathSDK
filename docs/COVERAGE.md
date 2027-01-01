# What MathSDK solves

Each row is a call that `native/tests/check_coverage.py` runs, so this table is
what the library does and not what it is meant to do. **Solved** is
`MATHSDK_STATUS_OK`, **No answer exists** is `MATHSDK_STATUS_DOMAIN_ERROR` (the
integral diverges, the limit does not exist) and **Not yet** is
`MATHSDK_STATUS_NOT_IMPLEMENTED`: the problem may have an answer, and MathSDK
does not give one it cannot verify.

What each result looks like is in [SYNTAX.md](SYNTAX.md).

## Equations

| Kind | Call | Result |
| --- | --- | --- |
| Linear | `solve("2*x + 3 = 7", "x")` | Solved |
| Quadratic, real or complex roots | `solve("2*x**2 - 3*x - 5 = 0", "x")` | Solved |
| Cubic and quartic | `solve("x**3 - 6*x**2 + 11*x - 6 = 0", "x")` | Solved |
| Degree 5 to 64 that factors | `solve("x**6 - 7*x**3 - 8 = 0", "x")` | Solved |
| Degree 5 or more that does not | `solve("x**5 - x - 1 = 0", "x")` | Not yet |
| The same, real roots in an interval | `solve_numeric("x**5 - x - 1 = 0", "x", "-10", "10")` | Solved |
| Rational | `solve("(x - 1)/(x + 2) = 3/x", "x")` | Solved |
| With roots | `solve("sqrt(x + 7) = x - 5", "x")` | Solved |
| With absolute values | `solve("abs(2*x - 1) = 5", "x")` | Solved |
| Exponential | `solve("4**x - 3*2**x + 2 = 0", "x")` | Solved |
| Logarithmic | `solve("log(x) + log(x + 3) = log(10)", "x")` | Solved |
| Mixed, all its real roots in decimals | `solve("x**2 = 2**x", "x")` | Solved |
| Solutions that fill an interval | `solve("abs(x) = x", "x")` | Not yet |
| With letters | `solve_parametric("a*x**2 + b*x + c = 0", "x")` | Solved |
| With letters, trigonometric | `solve_parametric("sin(x) = a", "x")` | Solved |
| Trigonometric, general solution | `solve_trigonometric("2*sin(x)**2 + sin(x) - 1 = 0", "x")` | Solved |
| Trigonometric with several angles | `solve_trigonometric("sin(3*x) = sin(x)/2", "x")` | Solved |
| Trigonometric mixed with others | `solve_trigonometric("exp(sin(x)) = 2 - sin(x)", "x")` | Solved |
| The variable also outside | `solve_trigonometric("x*sin(x) = 1", "x")` | Not yet |
| An angle that is not linear | `solve_trigonometric("sin(x**2) = 0", "x")` | Not yet |

## Inequalities

| Kind | Call | Result |
| --- | --- | --- |
| Polynomial | `solve_inequality("x**2 - 5*x + 6 < 0", "x")` | Solved |
| Rational | `solve_inequality("(x - 1)/(x + 2) >= 0", "x")` | Solved |
| With absolute values | `solve_inequality("abs(x - 2) < 3", "x")` | Solved |
| With roots | `solve_inequality("sqrt(x + 1) > x - 1", "x")` | Solved |
| Polynomial without exact roots | `solve_inequality("x**5 - x - 1 > 0", "x")` | Not yet |
| Exponential or logarithmic | `solve_inequality("2**x > 8", "x")` | Solved |
| Trigonometric, one turn of its solution | `solve_trigonometric_inequality("sin(x) > 1/2", "x")` | Solved |
| The variable also outside | `solve_inequality("x + sin(x) > 0", "x")` | Solved |
| With letters | `solve_inequality("a*x > 1", "x")` | Not yet |

## Systems and matrices

| Kind | Call | Result |
| --- | --- | --- |
| Linear, one solution | `solve_linear_system("x + y = 3; x - y = 1", "x,y")` | Solved |
| Linear, infinitely many | `solve_linear_system("x + y + z = 6; 2*x - y + z = 3", "x,y,z")` | Solved |
| Linear without solution | `solve_linear_system("x + y = 1; x + y = 2", "x,y")` | No answer exists |
| Two equations, not linear | `solve_nonlinear_system("x**2 + y**2 = 25; y = x + 1", "x,y")` | Solved |
| Three equations, not linear | `solve_nonlinear_system("x**2 + y**2 + z**2 = 3; x*y*z = 1; x + y + z = 3", "x,y,z")` | Not yet |
| Determinant | `matrix_op("determinant", "3;3;1,2,3,0,1,4,5,6,0", None)` | Solved |
| Inverse | `matrix_op("inverse", "2;2;1,2,3,4", None)` | Solved |
| Inverse of a singular matrix | `matrix_op("inverse", "2;2;1,2,2,4", None)` | No answer exists |
| Product | `matrix_op("multiply", "2;2;1,2,3,4", "2;1;5,6")` | Solved |
| Eigenvalues and eigenvectors | `eigen("3;3;0,0,-2,1,2,1,1,0,3")` | Solved |
| Complex eigenvalues | `eigen("2;2;0,-1,1,0")` | Solved |
| Eigenvalues without a short exact form | `eigen("3;3;1,2,3,4,5,6,7,8,10")` | Solved |
| Two pairs of complex ones without it | `eigen("4;4;-2,-2,1,-2,-4,3,2,1,1,-1,3,-4,3,4,4,-3")` | Not yet |
| Eigenvalues of a matrix with letters | `eigen("2;2;a,1,1,2")` | Not yet |
| A system that only has a solution for some letters | `solve_linear_system("x + y + z = 4; z = 2; (a**2 - 4)*z = a - 2", "x,y,z")` | Not yet |

The rank of a matrix has no operation yet.

## Calculus

| Kind | Call | Result |
| --- | --- | --- |
| Derivative of order 1 to 10 | `derivative("x**2*sin(3*x)", "x", 2)` | Solved |
| Derivative of `x**x`, `abs`, inverse functions | `derivative("x**x", "x", 1)` | Solved |
| Derivative of `floor` | `derivative("floor(x)", "x", 1)` | Not yet |
| Derivative of an equation, `dy/dx` | `implicit_derivative("x**2 + y**2 = 1", "x", "y", 1)` | Solved |
| Its second derivative | `implicit_derivative("x**2 + y**2 = 1", "x", "y", 2)` | Solved |
| Of an equation without real points | `implicit_derivative("x**2 + y**2 = -1", "x", "y", 1)` | Not yet |
| Limit by substitution or cancelling | `limit("(x**2 - 4)/(x - 2)", "x", "2", 0)` | Solved |
| Limit of an indeterminate form | `limit("(1 + 1/x)**x", "x", "oo", 0)` | Solved |
| Limit of a bounded factor | `limit("x*sin(1/x)", "x", "0", 0)` | Solved |
| Sides that differ | `limit("abs(x)/x", "x", "0", 0)` | No answer exists |
| Limit that depends on a letter | `limit("x**a", "x", "oo", 0)` | Not yet |
| Limit of a factorial | `limit("factorial(x)/x**x", "x", "oo", 0)` | Not yet |
| Integral by parts | `integral("x**3*exp(x)", "x", None, None)` | Solved |
| Integral by trigonometric rules | `integral("sin(x)**2*cos(x)**3", "x", None, None)` | Solved |
| Integral by partial fractions | `integral("1/(x**2 - 1)", "x", None, None)` | Solved |
| Integral with the root of a quadratic | `integral("sqrt(4 - x**2)", "x", None, None)` | Solved |
| Denominator without rational factors | `integral("1/(x**4 + 1)", "x", None, None)` | Not yet |
| Without an elementary antiderivative | `integral("exp(-x**2)", "x", "0", "1")` | Not yet |
| The same, in decimals | `integral_numeric("exp(-x**2)", "x", "0", "1")` | Solved |
| The same up to infinity | `integral_numeric("exp(-x**2)", "x", "-oo", "oo")` | Solved |
| A sum with integrals, in decimals | `evaluate_integrals("Integral(exp(-x**2), x, 0, 1) + 1")` | Solved |
| Decimals where it keeps oscillating | `integral_numeric("sin(x)/x", "x", "0", "oo")` | Not yet |
| Decimals next to a logarithm that is infinite | `integral_numeric("log(x)*sin(x)", "x", "0", "1")` | Not yet |
| Improper integral | `integral("1/x**2", "x", "1", "oo")` | Solved |
| Integral that diverges | `integral("1/x", "x", "0", "1")` | No answer exists |
| Series | `series("exp(x)*cos(x)", "x", "0", 5)` | Solved |
| Laurent series | `series("1/sin(x)", "x", "0", 4)` | Solved |
| Series in fractional powers | `series("sqrt(x)", "x", "0", 3)` | Not yet |
| Separable differential equation | `ode_solve_separable("x", "y", "x", "y")` | Solved |
| The same as it is written, for `y` | `ode_solve("Derivative(y, x) = x*y", "x", "y", None, None)` | Solved |
| Through a point | `ode_solve("Derivative(y, x) = x*y", "x", "y", "0", "3")` | Solved |
| One that is not separable | `ode_solve("Derivative(y, x) = x + y", "x", "y", None, None)` | Not yet |
| Study of a function | `study("(x**2 - 9)/(x - 3)", "x")` | Solved |
| Of one without a real value | `study("sqrt(-1 - x**2)", "x")` | No answer exists |
| Of one with letters | `study("a*x**2", "x")` | Not yet |
| Whether a series converges | `series_convergence("(-1)**n/n", "n", "1")` | Solved |
| With factorials | `series_convergence("2**n/factorial(n)", "n", "0")` | Solved |
| Sum of a geometric series | `series_convergence("(1/2)**n", "n", "0")` | Solved |
| A series that no test decides | `series_convergence("sin(n)/n", "n", "1")` | Not yet |
| A power series | `series_convergence("x**n/n", "n", "1")` | Not yet |

Differential equations of second order, finite sums, sequences, probability and
vectors have no function yet.

## Expressions

| Kind | Call | Result |
| --- | --- | --- |
| Exact arithmetic | `evaluate("2/3 + 5/6")` | Solved |
| Quotient of factorials | `evaluate("factorial(x)/factorial(x - 2)")` | Solved |
| Up to 100 digits | `evaluate_digits("sqrt(2) + pi", 50)` | Solved |
| Whether two expressions are equal | `equivalent("(x**2 - 1)/(x - 1)", "x + 1", "x")` | Solved |
| Prime factors, up to 10**12 | `prime_factors("360")` | Solved |
| Division of polynomials | `divide_polynomials("x**3 - 1", "x - 1", "x")` | Solved |
| Numbers a double does not hold | `solve("1e400*x = 1", "x")` | Not yet |
