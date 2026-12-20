# MathSDK syntax

This is the language every MathSDK function reads and writes: the input
expressions, the result strings, and the `before` / `after` strings of a step
trace. It is the contract a host builds on, whether the text comes from a
keyboard, an OCR model or a language model. Everything here was checked
against the library; where SymEngine's parser behaves surprisingly, the
surprise is listed under [Pitfalls](#pitfalls).

## Expressions

| Element | Syntax | Notes |
| --- | --- | --- |
| Integer | `42` | Exact, arbitrary size. |
| Fraction | `1/3` | Exact rational. |
| Decimal | `0.5`, `1e3`, `2.5e-1` | Inexact (`double`). One decimal makes the whole result inexact: `1/2 + 0.5` is `1.0`. |
| Symbol | `x`, `x2`, `x_1`, `theta` | Letters, digits and `_`, starting with a letter. |
| Constants | `pi`, `E` (also `e`), `I`, `oo` | `I` is the imaginary unit, `oo` is infinity. |
| Power | `x**2`, `x^2` | Both forms are accepted; results use `**`. |
| Product, quotient | `2*x`, `x/2` | |
| Sum, difference, negation | `x + 1`, `x - 1`, `-x` | |
| Implicit product | `2x` | Only a number directly followed by a symbol. |
| Grouping | `(x + 1)*(x - 1)` | |
| Function | `sin(x)`, `log(x, 2)` | See the list below. |
| Relation | `x < 1`, `x <= 1`, `x > 1`, `x >= 1`, `x == 1`, `x != 1` | Parsed and canonicalized (`x > 1` → `1 < x`), but no operation solves them. |

Functions with known rules: `sin`, `cos`, `tan`, `cot`, `sec`, `csc`, `asin`,
`acos`, `atan`, `sinh`, `cosh`, `tanh`, `exp`, `log` (natural logarithm; `ln`
is accepted and becomes `log`), `log(a, b)` (base `b`, kept as
`log(a)/log(b)`), `sqrt`, `abs`, `floor` and `gamma`.

`=` is not part of an expression. It only appears in the equation arguments of
`math_sdk_solve*` and `math_sdk_solve_linear_system*`, and in step strings.

## Pitfalls

| Input | What happens | What the host should do |
| --- | --- | --- |
| `x(x+1)` | A call to an unknown function named `x`, not a product. | Send `x*(x+1)`. |
| `2(x+1)`, `2 x`, `x y` | Syntax error. | Send an explicit `*`. |
| `sen(x)` or any unknown name | An undefined function, **no error**. | Normalize names before calling (`sen` → `sin`, as ADR 0001 does for the AI). |
| `cbrt(8)`, `factorial(5)` | Stay unevaluated. | Send `8**(1/3)` and `gamma(6)`. |
| `(-8)**(1/3)` | `-2`: an odd root of a negative number is the real root, also when a value is substituted (`x**(1/3)` at `-8`) or an integral is evaluated at its bounds. An even root stays complex: `sqrt(-4)` is `2*I`. | Nothing; send `(-8)**(1/3)` as typed. |
| `5!`, `3 % 2` | Unknown token. | Not supported. |
| `x/x`, `1/(1/x)`, `exp(x)*exp(-x)` | Simplified while parsing to `1`, `x`, `1`. | `math_sdk_solve*` and `math_sdk_equivalent` still read the denominators of the typed text, so `x**2/x = 0` has no solution. A text with an implicit product such as `2x` loses them: send `2*x`. |

Parsing also drops the original parentheses and term order: results are
always written in the canonical form described below, never as typed.

## Operation inputs

| Argument | Syntax |
| --- | --- |
| `variable` | A single symbol, e.g. `x`. Anything else is `MATHSDK_STATUS_INVALID_ARGUMENT`. |
| Equation (`math_sdk_solve*`) | `lhs = rhs`, or a bare expression meaning `expression = 0`. |
| System (`math_sdk_solve_linear_system*`) | Equations separated by `;`, variables by `,`: `2*x + y = 5; x - y = 1` with `x,y`. |
| Matrix (`math_sdk_matrix_op*`) | `rows;cols;v0,v1,...` in row-major order: `2;2;1,2,3,4`. |
| Limit `direction` | `-1` from the left, `0` both sides, `1` from the right. |

## Results

| Function | Result |
| --- | --- |
| `evaluate`, `substitute`, `derivative` | An expression. |
| `evaluate_numeric` | A `double`, not a string. |
| `solve` | A JSON array of roots, `["2","3"]`, or `[]`. Not sorted. Complex roots appear as `-1 + 2*I`. |
| `solve_linear_system` | A JSON object, `{"x":"2","y":"1"}`. |
| `limit` | An expression, `oo` or `-oo`. |
| `integral` | `F + C` when indefinite, a value when definite. Bounds may come in either order. A definite integral across a pole, or where the integrand is not real, is `MATHSDK_STATUS_DOMAIN_ERROR`. The antiderivative of `1/u` is `log(abs(u))`, without `abs` when `u` is always positive: `log(abs(x)) + C`, `(1/2)*log(x**2 + 1) + C`. |
| `series` | Terms in increasing powers of `x - a`, then the remainder: `1 + x + (1/2)*x**2 + O(x**3)`, `exp(2) + exp(2)*(x - 2) + O((x - 2)**2)`. |
| `matrix_op` | A matrix as `rows;cols;values`, or a value for `determinant`. |
| `ode_solve_separable` | `G(y) = F(x) + C`, such as `log(abs(y)) = (1/2)*x**2 + C`. |
| `equivalent` | `{"equivalent": true, "differ_at": ["1"]}`; see the header for what it compares. |

Results are written in one canonical form:

- A polynomial sum lists the highest power first and the constant last:
  `15*x - 4`, `x**2 + 3*x + C`. Other sums keep SymEngine's order:
  `1 - 2*sqrt(2)`, `2*x*sin(x) + x**2*cos(x)`.
- Square roots of integers have their square factors taken out:
  `6*sqrt(2)`, never `sqrt(72)`.
- Fractions are exact and a fractional coefficient is parenthesized:
  `(1/3)*x**3`, `(-1/6)*x**3`.
- A reciprocal of a non-polynomial base can appear as a negative power:
  `x**(-1)`, `(x**2 - 1)**(-1)`.

## Step strings

Every `*_steps` function writes a JSON array of steps:

```json
{"rule": "subtract_both_sides", "before": "2*x + 3 = 11", "after": "2*x + 3 - 3 = 11 - 3", "operand": "3"}
```

`rule` is a stable snake_case name. `operand` appears only on
`subtract_both_sides`, `add_both_sides`, `multiply_both_sides` and
`divide_both_sides`. `before` and `after` are display strings: an
expression, or one of these forms.

| Form | Example | Used by |
| --- | --- | --- |
| Equation | `2*x = 8` | Equation steps. |
| Excluded value | `x != 2` | `domain_restriction`. |
| List, separated by `, ` | `x = 2, x = 3`, `a = 1, b = -5, c = 6`, `x != -1, x != 1` | Several roots, coefficients or excluded values. |
| Empty set | `EmptySet` | `contradiction`. |
| Derivative | `Derivative(x**2, x)` | Derivative rules. |
| Integral | `Integral(x**2, x)`, `Integral(x**2, x, 0, 1)` | Integral rules. |
| Limit | `Limit(sin(x)/x, x, 0)` | Limit rules. |
| Indeterminate form | `0/0` | `indeterminate_form`. |
| Series remainder | `1/2 + (1/6)*h + O(h**2)` | `series_expansion`. |
| Matrix | `Matrix([[1, 2], [3, 4]])`, `det(M)`, `adj(M)`, `transpose(M)` | Matrix and system steps. |

A display string shows the work as a student writes it, so it is not always
canonical (`2*x + 3 - 3 = 11 - 3`, `sqrt(36*2)`, `(-5)**2 - 4*1*6`) and not
always valid input for `math_sdk_evaluate` (equations, lists, `0/0`).

## Not representable yet

- Inequalities as something to solve, and intervals as results.
- Infinite or conditional solution sets, such as the general solution of
  `sin(x) = 0`.
- Domains from square roots and logarithms; only denominators are tracked.
- The original parentheses and term order of the input.
- The position of a parse error: errors carry a message, not a location.
