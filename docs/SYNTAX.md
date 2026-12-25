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
| Relation | `x < 1`, `x <= 1`, `x > 1`, `x >= 1`, `x == 1`, `x != 1` | `math_sdk_solve_inequality` solves one with `<`, `<=`, `>` or `>=`. Elsewhere they are only parsed and canonicalized (`x > 1` → `1 < x`). |

Functions with known rules: `sin`, `cos`, `tan`, `cot`, `sec`, `csc`, `asin`,
`acos`, `atan`, `sinh`, `cosh`, `tanh`, `exp`, `log` (natural logarithm; `ln`
is accepted and becomes `log`), `log(a, b)` (base `b`, kept as
`log(a)/log(b)`), `sqrt`, `abs`, `floor` and `gamma`. `factorial(n)`,
`binomial(n, k)`, `gcd(a, b, ...)` and `lcm(a, b, ...)` are computed once
their arguments are integers, typed or substituted: `gcd(12, 18)` is `6`, but
`gcd(x, 4)` stays as typed. `factorial` and `binomial` take `n` up to `1000`;
a negative argument is `MATHSDK_STATUS_DOMAIN_ERROR`.

`=` is not part of an expression. It only appears in the equation arguments of
`math_sdk_solve*` and `math_sdk_solve_linear_system*`, and in step strings.

## Pitfalls

| Input | What happens | What the host should do |
| --- | --- | --- |
| `x(x+1)` | A call to an unknown function named `x`, not a product. | Send `x*(x+1)`. |
| `2(x+1)`, `2 x`, `x y` | Syntax error. | Send an explicit `*`. |
| `sen(x)` or any unknown name | An undefined function, **no error**. | Normalize names before calling (`sen` → `sin`, as ADR 0001 does for the AI). |
| `cbrt(8)` | Stays unevaluated. | Send `8**(1/3)`. |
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
| Inequality (`math_sdk_solve_inequality`) | `lhs < rhs` with exactly one of `<`, `<=`, `>`, `>=`: `(x - 1)/(x + 2) <= 0`. A chain such as `1 < x < 3` is `MATHSDK_STATUS_INVALID_ARGUMENT`: solve `1 < x` and `x < 3`. |
| Bounds (`math_sdk_solve_numeric`, `math_sdk_sample`) | `lower` and `upper` are real numbers with `lower < upper`, such as `0` and `2*pi`. |
| Points (`math_sdk_sample`) | An integer from `2` to `2000`. |
| Digits (`math_sdk_evaluate_digits`) | An integer from `1` to `100`. |
| System (`math_sdk_solve_linear_system*`) | Equations separated by `;`, variables by `,`: `2*x + y = 5; x - y = 1` with `x,y`. |
| Number (`math_sdk_prime_factors*`) | An integer from `1` to `10**12`, such as `360` or `2**10`. |
| Matrix (`math_sdk_matrix_op*`) | `rows;cols;v0,v1,...` in row-major order: `2;2;1,2,3,4`. |
| Polynomials (`math_sdk_divide_polynomials*`) | `dividend` and `divisor`, polynomials in `variable` of degree at most `64`, without decimals: `x**3 - 2*x**2 + 4` by `x**2 + 1`. |
| Limit `target` | An expression, `oo` or `-oo`. |
| Limit `direction` | `-1` from the left, `0` both sides, `1` from the right; ignored at `oo` and `-oo`. |
| Integral bounds | Both or neither. Each is an expression, `oo` or `-oo`. |

## Results

| Function | Result |
| --- | --- |
| `evaluate`, `substitute`, `derivative` | An expression. |
| `evaluate_numeric` | A `double`, not a string. |
| `solve` | A JSON array of roots, `["2","3"]`, or `[]`. Not sorted. Complex roots appear as `-1 + 2*I`; roots of exponential and logarithmic equations are real and exact, `log(3)/log(2)`, `exp(2)`. |
| `solve_numeric` | A JSON array of decimals in increasing order, `["-1.4142135623731","1.4142135623731"]`, or `[]`; a root that is a whole number is written as `3.0`. |
| `sample` | A JSON array of stretches from left to right, each an array of `[x, y]` pairs of numbers, or `[]`: `1/x` between `-1` and `1` has two. |
| `solve_inequality` | A JSON array of intervals in increasing order, `[{"lower":"-2","upper":"1","lower_closed":false,"upper_closed":true}]`, or `[]`. Unbounded ends are `-oo` and `oo`, always open; a single point is an interval whose ends are equal and closed. |
| `solve_trigonometric` | A JSON array of families `x = value + k*period`, by increasing `value` in `[0, period)`: `[{"value":"(1/6)*pi","period":"2*pi"},{"value":"(5/6)*pi","period":"2*pi"}]`, or `[]`. Families half a period apart are merged, so `sin(x) = 0` is `[{"value":"0","period":"pi"}]`. |
| `evaluate_digits` | A decimal with at most `digits` significant digits and no trailing zeros: `0.125`, `2.302585092994045684` for `log(10)` at 20, `1.606938044e+60` for `2**200` at 10. |
| `solve_linear_system` | A JSON object, `{"x":"2","y":"1"}`. With infinitely many solutions each free variable maps to itself: `{"x":"-y + 1","y":"y"}`. |
| `limit` | An expression, `oo` or `-oo`. When the two sides differ or the function keeps oscillating, as `sin(x)` at `oo`, it is `MATHSDK_STATUS_DOMAIN_ERROR`. |
| `integral` | `F + C` when indefinite, a value when definite. Bounds may come in either order. A definite integral that diverges or runs where the integrand is not real is `MATHSDK_STATUS_DOMAIN_ERROR`; only the first has [steps](#an-integral-that-diverges). The antiderivative of `1/u` is `log(abs(u))`, without `abs` when `u` is always positive: `log(abs(x)) + C`, `(1/2)*log(x**2 + 1) + C`. |
| `series` | Terms in increasing powers of `x - a`, then the remainder: `1 + x + (1/2)*x**2 + O(x**3)`, `exp(2) + exp(2)*(x - 2) + O((x - 2)**2)`. |
| `matrix_op` | A matrix as `rows;cols;values`, or a value for `determinant`. |
| `ode_solve_separable` | `G(y) = F(x) + C`, such as `log(abs(y)) = (1/2)*x**2 + C`. |
| `prime_factors` | A JSON array of primes in increasing order with their exponents, `[{"prime":"2","exponent":3},{"prime":"3","exponent":2}]`; `[]` for `1`. |
| `divide_polynomials` | A JSON object, `{"quotient":"x - 1","remainder":"1"}` for `x**2` by `x + 1`. |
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
`divide_both_sides`. Some steps carry `data` with values to lay out:
`sign_table` lists each interval with its `test` value and `sign`, and
`general_solution` gives the `reference_angle`. A rule that combines earlier
steps, such as `sum_rule`, lists their zero-based indexes in `parts`. `before` and `after` are display strings: an
expression, or one of these forms.

| Form | Example | Used by |
| --- | --- | --- |
| Equation | `2*x = 8` | Equation steps. |
| Excluded value | `x != 2`, `sin(x) != 0` | `domain_restriction`. |
| Inequality | `x**2 - 2*x - 3 >= 0` | Inequality steps. |
| Interval union | `(-oo, -1] U [3, oo)`, `(-2, 1)`, `{0}` | `sign_table`, `include_endpoints`. |
| Periodic family | `x = (1/6)*pi + 2*k*pi`, `x = k*pi` | Trigonometric steps; `k` is any integer, `n` when the variable is `k`. |
| List, separated by `, ` | `x = 2, x = 3`, `a = 1, b = -5, c = 6`, `x != -1, x != 1` | Several roots, coefficients or excluded values. |
| Empty set | `EmptySet` | `contradiction`. |
| Derivative | `Derivative(x**2, x)` | Derivative rules. |
| Integral | `Integral(x**2, x)`, `Integral(x**2, x, 0, 1)` | Integral rules. |
| Change of variable | `u = 6*x + 1` before, `(1/6)*Integral(atan(u), u)` after | `change_variable`. The next steps are in `u`. |
| Integral that comes back | `exp(x)*sin(x) - exp(x)*cos(x) - Integral(exp(x)*sin(x), x)` | `cyclic_by_parts`. |
| Unknown coefficients | `A/x + B/(x + 1)`, `A = 1, B = -1` | Partial fractions. The letters skip `C`, `E`, `I` and those of the integrand. |
| Limit | `Limit(sin(x)/x, x, 0)` | Limit rules. |
| No value | `Diverges`, `DoesNotExist` | `integral_diverges`, and a limit of an antiderivative that keeps oscillating. |
| Indeterminate form | `0/0` | `indeterminate_form`. |
| Series remainder | `1/2 + (1/6)*h + O(h**2)` | `series_expansion`. |
| Matrix | `Matrix([[1, 2], [3, 4]])`, `det(M)`, `adj(M)`, `transpose(M)` | Matrix and system steps. |

The arithmetic steps of `evaluate` and `substitute` show only the part they
work out, and carry the whole expression in `context`:

```json
{"before": "3 + 4", "after": "7", "rule": "add",
 "context": {"before": "2*(3 + 4) - 5", "before_range": [2, 9],
             "after": "2*7 - 5", "after_range": [2, 3]}}
```

A range is `[start, end)` and includes the parentheses of the part, so the text
outside it is the same before and after. The whole expression is printed from
the parsed input, without its spacing or redundant parentheses.

Each `context` starts with the exact text the previous one ended with, so the
steps read as one expression that evolves. The part can therefore be written
differently there than in the step's own `before`, which is canonical:
`5 + (-3)*4` in the context of `-3*4`, or `2*sqrt(3) + 1` for `1 + 2*sqrt(3)`.

A display string shows the work as a student writes it, so it is not always
canonical (`2*x + 3 - 3 = 11 - 3`, `sqrt(36*2)`, `(-5)**2 - 4*1*6`) and not
always valid input for `math_sdk_evaluate` (equations, lists, `0/0`).

### An integral that diverges

`math_sdk_integral_steps` returns `MATHSDK_STATUS_DOMAIN_ERROR` and still
writes `out_steps` when the integral diverges. When the integrand is not real
on part of the interval, as `sqrt(x)` from `-1` to `1`, the status is the same
and `out_steps` is null. These are the steps of `(x + 1)/(2*x - 6)` from `6`
to `2`, without the ones of the antiderivative:

```json
{"rule": "singular_point", "before": "2*x - 6 = 0", "after": "x = 3",
 "data": {"point": "3", "position": "inside"}}
{"rule": "limit_at_singular_point",
 "before": "Limit((1/2)*x + 2*log(abs(2*x - 6)), x, 3)", "after": "-oo",
 "data": {"point": "3", "direction": 1, "value": "-oo"}}
{"rule": "integral_diverges",
 "before": "Integral((x + 1)/(2*x - 6), x, 6, 2)", "after": "Diverges",
 "data": {"point": "3", "position": "inside"}}
```

| Rule | When | `data` |
| --- | --- | --- |
| `singular_point` | A finite point where a denominator, or the argument of a logarithm, is zero. | `point` and `position`: `inside`, `lower_bound` or `upper_bound`, by the bounds as they were typed. |
| `limit_at_singular_point`, `limit_at_lower_bound`, `limit_at_upper_bound` | The antiderivative is known, and so is its limit. One side is enough. | `point`; `direction`, `-1` from the left, `1` from the right and `0` at `oo` or `-oo`; `value`, `oo` or `-oo`, or `null` when the limit does not exist. |
| `integral_diverges` | Always, the last one. | `point` and `position`. `point` may be `oo` or `-oo`. |

`point` is exact, such as `sqrt(2)` or `(1/2)*pi`. It is a decimal when the
exact root needs complex numbers, as `0.347296355333861` for
`x**3 - 3*x + 1`.

An integral that converges can also have `limit_at_lower_bound` and
`limit_at_upper_bound`, with the same `data` and a finite `value`.

## Not representable yet

- Solution sets that depend on a parameter, or that every value satisfies;
  infinite sets only as the periodic families of
  `math_sdk_solve_trigonometric`.
- Domains from square roots, and from logarithms outside the logarithmic
  equations of `math_sdk_solve*`; only denominators are tracked.
- The original parentheses and term order of the input.
- The position of a parse error: errors carry a message, not a location.
