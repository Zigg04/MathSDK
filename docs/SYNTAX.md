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
| Integer | `42` | Exact, arbitrary size. Zeros in front do not count: `010` is `10`. |
| Fraction | `1/3` | Exact rational. |
| Decimal | `0.5`, `1e3`, `2.5e-1` | Sums, products, quotients and whole powers are exact, as with the fraction that was typed: `0.1 + 0.2 - 0.3` is `0`. Anything else, such as `sqrt(0.5)`, is a `double`. One decimal makes the whole result a decimal, with at most 15 digits: `1/2 + 0.5` is `1.0`. One that a `double` does not hold, such as `1e-400`, is `MATHSDK_STATUS_NOT_IMPLEMENTED`. |
| Symbol | `x`, `x2`, `x_1`, `theta` | Letters, digits and `_`, starting with a letter. |
| Constants | `pi`, `E` (also `e`), `I`, `oo` | `I` is the imaginary unit, `oo` is infinity. |
| Power | `x**2`, `x^2` | Both forms are accepted; results use `**`. |
| Product, quotient | `2*x`, `x/2` | |
| Sum, difference, negation | `x + 1`, `x - 1`, `-x` | |
| Implicit product | `2x` | Only a number directly followed by a symbol. |
| Grouping | `(x + 1)*(x - 1)` | |
| Function | `sin(x)`, `log(x, 2)` | See the list below. |
| Relation | `x < 1`, `x <= 1`, `x > 1`, `x >= 1`, `x == 1`, `x != 1` | `math_sdk_solve_inequality` and `math_sdk_solve_trigonometric_inequality` solve one with `<`, `<=`, `>` or `>=`. Elsewhere they are only parsed and canonicalized (`x > 1` → `1 < x`). |

Functions with known rules: `sin`, `cos`, `tan`, `cot`, `sec`, `csc`, `asin`,
`acos`, `atan`, `acot` (from `0` to `pi`: `acot(-1)` is `(3/4)*pi`), `sinh`,
`cosh`, `tanh`, `exp`, `log` (natural logarithm; `ln`
is accepted and becomes `log`), `log(a, b)` (base `b`, kept as
`log(a)/log(b)`), `sqrt`, `abs`, `floor`, `gamma` and `lambertw(z)`, the
`w >= -1` with `w*exp(w) = z`; `lambertw(z, -1)` is the `w <= -1`, for `z` from
`-exp(-1)` to `0`. `factorial(n)`,
`binomial(n, k)`, `gcd(a, b, ...)` and `lcm(a, b, ...)` are computed once
their arguments are integers, typed or substituted: `gcd(12, 18)` is `6`, but
`gcd(x, 4)` stays as typed. `factorial` and `binomial` take `n` up to `1000`;
a negative argument is `MATHSDK_STATUS_DOMAIN_ERROR`. `gamma`, `beta`, `zeta`,
`polygamma`, the incomplete gammas, `primepi` and `primorial` have a limit too:
`gamma(1001)` is computed, and `gamma(10**8)` is `MATHSDK_STATUS_NOT_IMPLEMENTED`. A power of numbers is
computed up to 100000 digits: `9**99999` is, and `9**(9**9)` is
`MATHSDK_STATUS_NOT_IMPLEMENTED`. `x**(9**9)` stays as typed. So is an expression
nested more than 100 levels deep, as `sin(sin(...))` or `x**x**...`, or with more
than 1000 operations in a row.

`=` is not part of an expression. It only appears in the equation arguments of
`math_sdk_solve*`, systems included, and in step strings.

## Pitfalls

| Input | What happens | What the host should do |
| --- | --- | --- |
| `x(x+1)` | A call to an unknown function named `x`, not a product. | Send `x*(x+1)`. |
| `2(x+1)`, `2 x`, `x y` | Syntax error. | Send an explicit `*`. |
| `sen(x)` or any unknown name | An undefined function, **no error**. | Normalize names before calling (`sen` → `sin`, as ADR 0001 does for the AI). |
| `cbrt(8)` | Stays unevaluated. | Send `8**(1/3)`. |
| `(-8)**(1/3)` | `-2`: an odd root of a negative number is the real root, also when a value is substituted (`x**(1/3)` at `-8`) or an integral is evaluated at its bounds. A decimal exponent is the fraction it stands for: `x**0.2` is `x**(1/5)`. An even root stays complex: `sqrt(-4)` is `2*I`. | Nothing; send `(-8)**(1/3)` as typed. |
| `5!`, `3 % 2` | Unknown token. | Not supported. |
| `\|x\|` | Syntax error: `\|`, `&` and `~` only join conditions. | Send `abs(x)`. |
| `x/x`, `1/(1/x)`, `exp(x)*exp(-x)` | Simplified while parsing to `1`, `x`, `1`. | `math_sdk_solve*` and `math_sdk_equivalent` still read the denominators of the typed text, so `x**2/x = 0` has no solution. `math_sdk_solve*` also reads its roots, logarithms and other functions: `sqrt(x)**2 = -4` has none, and `x + f(x) - f(x) = 1` is `MATHSDK_STATUS_NOT_IMPLEMENTED`, because it is not known where `f(x)` has a value. An `integral` between bounds reads all of them too: that of `sqrt(x)**2` from `-1` to `1` is `MATHSDK_STATUS_DOMAIN_ERROR`. |

Parsing also drops the original parentheses and term order: results are
always written in the canonical form described below, never as typed.

## Operation inputs

| Argument | Syntax |
| --- | --- |
| `variable` | A single symbol, e.g. `x`. Anything else is `MATHSDK_STATUS_INVALID_ARGUMENT`. |
| Equation (`math_sdk_solve*`) | `lhs = rhs`, or a bare expression meaning `expression = 0`. |
| Inequality (`math_sdk_solve_inequality`, `math_sdk_solve_trigonometric_inequality`) | `lhs < rhs` with exactly one of `<`, `<=`, `>`, `>=`: `(x - 1)/(x + 2) <= 0`, `abs(x - 1) < 3`, `sqrt(x) < 2`. A chain such as `1 < x < 3` is `MATHSDK_STATUS_INVALID_ARGUMENT`: solve `1 < x` and `x < 3`. |
| Differential equation (`math_sdk_ode_solve`) | `lhs = rhs` with `Derivative(y, x)`: `x*Derivative(y, x) = y`. `initial_x` and `initial_y` are both null or both numbers or letters. |
| Separable equation (`math_sdk_ode_solve_separable*`) | `f_of_x` without `y_variable` and `g_of_y` without `x_variable`; otherwise it is `MATHSDK_STATUS_INVALID_ARGUMENT`. |
| Term of a series (`math_sdk_series_convergence`) | An expression of `variable`, with `start`, the first whole number: `(-1)**n/n` from `1`. |
| Bounds (`math_sdk_solve_numeric`, `math_sdk_sample`) | `lower` and `upper` are real numbers with `lower < upper`, such as `0` and `2*pi`. |
| Points (`math_sdk_sample`) | An integer from `2` to `2000`. |
| Digits (`math_sdk_evaluate_digits`) | An integer from `1` to `100`. |
| System (`math_sdk_solve_linear_system*`, `math_sdk_solve_nonlinear_system*`) | Equations separated by `;`, variables by `,`: `2*x + y = 5; x - y = 1` with `x,y`. A nonlinear one has two equations and two variables. |
| Number (`math_sdk_prime_factors*`) | An integer from `1` to `10**12`, such as `360` or `2**10`. |
| Matrix (`math_sdk_matrix_op*`, `math_sdk_eigen*`) | `rows;cols;v0,v1,...` in row-major order: `2;2;1,2,3,4`. |
| Polynomials (`math_sdk_divide_polynomials*`) | `dividend` and `divisor`, polynomials in `variable` of degree at most `64`, without decimals: `x**3 - 2*x**2 + 4` by `x**2 + 1`. |
| Limit `target` | An expression, `oo` or `-oo`. |
| Limit `direction` | `-1` from the left, `0` both sides, `1` from the right; ignored at `oo` and `-oo`. |
| Integral bounds | Both or neither. Each is an expression, `oo` or `-oo`. |

## Results

| Function | Result |
| --- | --- |
| `evaluate`, `substitute` | An expression. |
| `derivative` | An expression, for real values of the variable: that of `abs(x)` is `abs(x)/x`. That of an unknown function stays as `Derivative(f(x), x)`; that of `floor(x)` or `factorial(x)` is `MATHSDK_STATUS_NOT_IMPLEMENTED`. |
| `implicit_derivative` | An expression in both variables, as one fraction: `(-x**2 + 2*y)/(y**2 - 2*x)` for `x**3 + y**3 = 6*x*y`. Decimals are read as fractions, also in the result. |
| `evaluate_numeric` | A `double`, not a string. |
| `solve` | A JSON array of roots, `["2","3"]`, or `[]`. Not sorted. Complex roots appear as `-1 + 2*I`, and with sines and cosines when they have no simpler form, `2*I*sin((2/5)*pi) + 2*cos((2/5)*pi)` for `x**5 = 32`; equations with roots, absolute values, exponentials or logarithms of the variable only have their real ones, `log(3)/log(2)`, `exp(2)`. A root is a decimal, `0.430159709001947` for `x**(2/3) + x = 1` or `0.387286068205564` for `sqrt(x) + sin(x) = 1`, when it has no exact form, or when the equation has decimals. Those are read as fractions, so `x**2 - 0.2*x + 0.01 = 0` is `["0.1"]`. |
| `solve_numeric` | A JSON array of decimals in increasing order, `["-1.4142135623731","1.4142135623731"]`, or `[]`; a root that is a whole number is written as `3.0`. Roots that pile up without end, as those of `sin(1/x) = 0` next to `0`, are not all listed. A function with no numeric values, such as `zeta` or `factorial`, is `MATHSDK_STATUS_NOT_IMPLEMENTED`. |
| `sample` | A JSON array of stretches from left to right, each an array of `[x, y]` pairs of numbers, or `[]`: `1/x` between `-1` and `1` has two. |
| `solve_inequality` | A JSON array of intervals in increasing order, `[{"lower":"-2","upper":"1","lower_closed":false,"upper_closed":true}]`, or `[]`. Unbounded ends are `-oo` and `oo`, always open; a single point is an interval whose ends are equal and closed. |
| `solve_trigonometric_inequality` | A JSON object with the intervals of one turn, `{"period":"2*pi","intervals":[{"lower":"(1/6)*pi","upper":"(5/6)*pi","lower_closed":false,"upper_closed":false}]}`. Every value is one interval from `-oo` to `oo`, and none is `[]`. |
| `study` | A JSON object with the keys `domain`, `period`, `symmetry`, `y_intercept`, `zeros`, `discontinuities`, `vertical_asymptotes`, `asymptotes`, `increasing`, `decreasing`, `constant`, `maxima`, `minima`, `concave_up`, `concave_down`, `inflections` and `unknown`. A key that could not be found is missing and named in `unknown`. The header says what each one holds. |
| `solve_trigonometric` | A JSON array of families `x = value + k*period`, by increasing `value` in `[0, period)`: `[{"value":"(1/6)*pi","period":"2*pi"},{"value":"(5/6)*pi","period":"2*pi"}]`, or `[]`. Families evenly spaced over their period are merged, so `sin(x) = 0` is `[{"value":"0","period":"pi"}]`. A `value` without a readable exact form is a decimal, such as `0.972029621539945` for `sin(x)**3 = cos(x)` or `0.458779786077868` for `exp(sin(x)) = 2 - sin(x)`, and so is one that is not a multiple of pi when the equation has decimals. Each family has its own period: `sin(2*x) = cos(x)` has two of `2*pi` and one of `pi`. |
| `solve_parametric` | A JSON array of solutions with their conditions, `[{"value":"a**2","conditions":["a >= 0"]}]` for `sqrt(x) = a`, or `[]`. All the conditions of a solution have to hold; each one is `lhs >= rhs`, or the same with `>`, `<=`, `<`, `=` or `!=`. The value is the variable itself when every value of it that meets the conditions is a solution: `{"value":"x","conditions":["a = 0","b = 0"]}` for `a*x = b`. A solution that repeats has a `period` too, and stands for `value + k*period`: `{"value":"asin(a)","period":"2*pi","conditions":["a >= -1","a <= 1"]}` for `sin(x) = a`. A solution of a polynomial of degree 4 can have a `where` too, with what the name of a number in its value and conditions stands for: `{"value":"(1/2)*sqrt(m) + (1/2)*sqrt(-m + 2*m**(-1/2))","conditions":[],"where":{"m":"-(-1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3) + (1/2 + sqrt((64/27)*a**6 + 1/4))**(1/3)"}}` for `x**4 - x = a**2`. |
| `evaluate_digits` | A decimal with at most `digits` significant digits and no trailing zeros: `0.125`, `2.302585092994045684` for `log(10)` at 20, `1.606938044e+60` for `2**200` at 10. |
| `solve_linear_system` | A JSON object, `{"x":"2","y":"1"}`. With infinitely many solutions each free variable maps to itself: `{"x":"-y + 1","y":"y"}`. With letters in the coefficients it is the solution where their determinant is not 0, as the last [step](#step-strings) says. |
| `solve_nonlinear_system` | A JSON array with each real solution, sorted: `[{"x":"2","y":"3"},{"x":"3","y":"2"}]` for `x*y = 6; x + y = 5`, or `[]`. A value is a decimal when it has no short exact form or when the system has decimals. A variable that can take any value maps to itself: `[{"x":"-y + 1","y":"y"}]`. |
| `limit` | An expression, `oo` or `-oo`. When the two sides differ or the function keeps oscillating, as `sin(x)` at `oo`, it is `MATHSDK_STATUS_DOMAIN_ERROR`. Only the points where the expression has a real value count: `sqrt(x)` at `0` from both sides is `0`, the limit from the right, and at `-1` it is `MATHSDK_STATUS_DOMAIN_ERROR`. `sqrt(a*x)` at `0` is `0` whichever side that is; from one side it depends on the sign of `a`, and is `MATHSDK_STATUS_NOT_IMPLEMENTED`. |
| `integral_numeric` | A JSON object, `{"value":"0.746824132812","digits":12}` for `exp(-x**2)` from `0` to `1`: the value is off by less than one unit of the figure number `digits`, from 3 to 15. Zeros at the end are counted but not written, so `2.5` with 12 digits is `2.50000000000`. An integral without a value is `MATHSDK_STATUS_DOMAIN_ERROR`. |
| `evaluate_integrals` | The same object for an expression with definite integrals written as `Integral(f, x, a, b)`: `{"value":"1.74682413281","digits":12}` for `Integral(exp(-x**2), x, 0, 1) + 1`. `digits` counts what the errors of all the integrals add up to. One integral without a value makes it `MATHSDK_STATUS_DOMAIN_ERROR`, also when it is cancelled or multiplied by `0`. |
| `integral` | `F + C` when indefinite, a value when definite. Bounds may come in either order. A definite integral that diverges or runs where the integrand is not real is `MATHSDK_STATUS_DOMAIN_ERROR`; only the first has [steps](#an-integral-that-diverges). The antiderivative of `1/u` is `log(abs(u))`, without `abs` when `u` is always positive: `log(abs(x)) + C`, `(1/2)*log(x**2 + 1) + C`. |
| `series` | Terms in increasing powers of `x - a`, then the remainder: `1 + x + (1/2)*x**2 + O(x**3)`, `exp(2) + exp(2)*(x - 2) + O((x - 2)**2)`. Every term below the remainder is there; `sin(1/x)` at `0`, which has no expansion, is `MATHSDK_STATUS_NOT_IMPLEMENTED`. |
| `matrix_op` | A matrix as `rows;cols;values`, or a value for `determinant`. The `inverse` of a singular matrix is `MATHSDK_STATUS_DOMAIN_ERROR`. |
| `eigen` | A JSON object with `polynomial`, which is `det(A - t*I)`, its `variable`, `eigenvalues`, and `diagonalizable`. Each eigenvalue has its `value`, `multiplicity` and `vectors`: `{"value":"3","multiplicity":1,"vectors":[["1","1"]]}`. The real ones come first, in increasing order. One without a short exact form is a decimal, `-0.629960524947437 + 1.09112363597172*I`. |
| `ode_solve_separable` | `G(y) = F(x) + C`, such as `log(abs(y)) = (1/2)*x**2 + C`. The constant is another letter when the equation already has `C`. |
| `ode_solve` | A JSON object, `{"implicit":"log(abs(y)) = (1/2)*x**2 + C","constant":"C","solutions":[{"value":"C*exp((1/2)*x**2)","conditions":[]}],"constant_solutions":["0"]}` for `Derivative(y, x) = x*y`. `solutions` is `[]` when `y` cannot be solved for. `conditions` has what the constant needs, such as `C >= 0` for `Derivative(y, x) = sqrt(y)**2`. |
| `series_convergence` | A JSON object, `{"convergence":"absolute","test":"geometric_series","sum":"2"}` for `(1/2)**n` from `0`. `convergence` is `absolute`, `conditional` or `divergent`, and `sum` is null when it is not known. |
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

`rule` is a stable snake_case name. `operand` is what a step applies to both
sides, on `subtract_both_sides`, `add_both_sides`, `multiply_both_sides`,
`divide_both_sides`, `complete_square_both_sides`, `divide_by_cosine`,
`divide_by_amplitude` and
`raise_both_sides`, where it is the power; the root that `eliminate_root` takes
out; the definition of the new
variable, `u = sin(x)`, on `substitution`; the value of a letter, `a = 0`,
on `special_case`; and what fails on the other side, `x >= 0`, on
`one_sided_domain`, the first step of a limit from both sides where the
expression only has values on one. Some steps carry `data` with values to lay out:
`sign_table` lists each interval with its `test` value and `sign`, and
`general_solution` gives the `reference_angle`. `integration_by_parts` gives
the part `u` that is differentiated and the part `dv` that is integrated,
`{"u": "x", "dv": "exp(x)"}` for `x*exp(x)`. A rule that combines earlier
steps, such as `sum_rule`, lists their zero-based indexes in `parts`. `before` and `after` are display strings: an
expression, or one of these forms.

| Form | Example | Used by |
| --- | --- | --- |
| Equation | `2*x = 8` | Equation steps. |
| Excluded value | `x != 2`, `sin(x) != 0` | `domain_restriction`. |
| Two different numbers | `3 != -3` | `reject_solution`, from `sqrt(2 + 7) = 2 - 5`. |
| Inequality | `x**2 - 2*x - 3 >= 0` | Inequality steps. |
| Condition to be real | `sin(x) >= 0`, `sin(x) > 0, cos(x) > 0` | `root_domain` for roots, `domain_restriction` for logarithms. |
| Condition on a letter | `a >= 0`, `a >= -1, a <= 1` | `sign_condition`: what the other side of `sqrt(x) = a` needs. `range_condition`: the values that the left side of `sin(x) = a` or `x*exp(x) = a` can take. |
| Solution with conditions | `x = a**2 if a >= 0`, `x = b/a if a != 0, x = x if a = 0 and b = 0` | `parameter_conditions`. `x = x` stands for every `x`. In `math_sdk_solve` they only say what is not 0, a denominator or what the equation is divided by: `x = 3 if a != 3` for `(x - 3)/(x - a) = 0`, and `x = b/a if a != 0` for `a*x = b`. A denominator that is typed and stays in the root is not repeated: the root of `x + 1/a = 2` has none, and that of `x/a = b` is `x = a*b if a != 0`. They do not say what a root needs to be real: those of `x**2 = a` have none. A system of equations repeats them for each variable: `x = (2*a + 1)/(a + 1) if a != -1, y = -1/(a + 1) if a != -1`. `cubic_formula` and `repeated_solution` write the solutions of each case of a polynomial of degree 4 the same way. |
| Interval to search | `x >= 0, x <= 5` | `search_interval`. |
| Interval union | `(-oo, -1] U [3, oo)`, `(-2, 1)`, `{0}` | `sign_table`, `include_endpoints`; `domain_intervals`, where an inequality with roots is real; `equality_intervals`, where its two sides are equal in a whole interval. |
| Periodic family | `x = (1/6)*pi + 2*k*pi`, `x = k*pi` | Trigonometric steps; `k` is any integer, `n` when the equation has a `k`. |
| List, separated by `, ` | `x = 2, x = 3`, `a = 1, b = -5, c = 6`, `x != -1, x != 1` | Several roots, coefficients or excluded values. |
| Solutions of a system | `x = 2, y = 3, x = 3, y = 2` | `pair_solutions`, and `check_solutions` in a system: the pairs one after another, each with both variables. |
| Empty set | `EmptySet` | `contradiction`, `discard_roots`, `check_solutions`. |
| Derivative | `Derivative(x**2, x)` | Derivative rules. |
| Derivative of a variable | `Derivative(y, x)`, `Derivative(y, x, x)` | Steps of `implicit_derivative`: `dy/dx` and the second one, as in `2*y*Derivative(y, x) = -2*x`. `differentiate_both_sides`, `differentiated_sides`, whose `parts` are the last step of each side, `gather_derivative`, `substitute_derivative`, with the first derivative in `operand`, and `use_equation`, with the equation in `operand`. |
| Integral | `Integral(x**2, x)`, `Integral(x**2, x, 0, 1)` | Integral rules. |
| Change of variable | `u = 6*x + 1` before, `(1/6)*Integral(atan(u), u)` after | `change_variable`. The next steps are in `u`. |
| Integral that comes back | `exp(x)*sin(x) - exp(x)*cos(x) - Integral(exp(x)*sin(x), x)` | `cyclic_by_parts`. |
| Unknown coefficients | `A/x + B/(x + 1)`, `A = 1, B = -1` | Partial fractions. The letters skip `C`, `E`, `I` and those of the integrand. |
| Limit | `Limit(sin(x)/x, x, 0)`, `Limit(sqrt(x), x, 0, 1)` | Limit rules. The fourth value is the side, `-1` or `1`, when it was asked for or `one_sided_domain` chose it. |
| No value | `Diverges`, `DoesNotExist` | `integral_diverges`, and a limit of an antiderivative that keeps oscillating. |
| Indeterminate form | `0/0`, `oo/oo`, `(-oo)/oo`, `0*oo`, `oo - oo`, `1**oo`, `0**0`, `oo**0` | `indeterminate_form`. |
| Bounds of a function | `-abs(x) <= x*sin(x**(-1)) <= abs(x)` | `squeeze_bounds`. |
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

### A quadratic by a chosen method

`math_sdk_solve_method_steps` with `"factoring"`, for `x**2 + 5*x + 6 = 0`:

| Rule | From | To | `data` |
| --- | --- | --- | --- |
| `factor_pair` | The equation | `2*3 = 6, 2 + 3 = 5` | `product`, `a*c`; `sum`, `b`; `pairs`, the last ones tried, `[["1", "6"], ["2", "3"]]`, with the one that works at the end |
| `split_middle_term` | The equation | `x**2 + 2*x + 3*x + 6 = 0` | `cells`, the four terms, as the areas of a rectangle of sides `across`, `["x", "2"]`, and `down`, `["x", "3"]`, row by row |
| `group_terms` | `x**2 + 2*x + 3*x + 6 = 0` | `x*(x + 2) + 3*(x + 2) = 0` | |
| `common_factor` | `x*(x + 2) + 3*(x + 2) = 0` | `(x + 2)*(x + 3) = 0` | |
| `factor_difference_of_squares` | `4*x**2 - 25 = 0`, in place of the four above | `(2*x - 5)*(2*x + 5) = 0` | `first` and `second`, `2*x` and `5` |
| `zero_product` | `(x + 2)*(x + 3) = 0` | `x + 2 = 0, x + 3 = 0` | |
| `solve_each_equation` | `x + 2 = 0, x + 3 = 0` | `x = -2, x = -3` | |

And with `"completing_square"`, for `x**2 + 6*x - 7 = 0`, once the number is on the
other side:

| Rule | From | To | `data` |
| --- | --- | --- | --- |
| `complete_square_both_sides` | `x**2 + 6*x = 7` | `x**2 + 6*x + 9 = 7 + 9` | `linear`, `6`; `half`, `3`; and `square`, `9`, which is also the `operand` |
| `perfect_square_trinomial` | `x**2 + 6*x + 9 = 16` | `(x + 3)**2 = 16` | `first` and `second`, `x` and `3` |
| `square_root_both_sides` | `(x + 3)**2 = 16` | `x + 3 = -sqrt(16), x + 3 = sqrt(16)` | |
| `solve_each_equation` | `x + 3 = -4, x + 3 = 4` | `x = -7, x = 1` | |

### Sarrus's rule

`math_sdk_determinant_method_steps` with `"sarrus"`, for
`3;3;2,1,3,0,4,1,5,2,6`:

| Rule | From | To | `data` |
| --- | --- | --- | --- |
| `repeat_columns` | `det(Matrix([[2, 1, 3], [0, 4, 1], [5, 2, 6]]))` | The matrix with its first two columns again on the right | `columns`, `3`, how many are on the left of them |
| `falling_diagonals`, `rising_diagonals` | `2*4*6 + 1*1*5 + 3*0*2` | `53` | `diagonals`, the entries of each one, and `products`, `["48", "5", "0"]` |
| `subtract_diagonals` | `53 - 64` | `-11` | |

### Rows of a matrix

A system with three or more variables, one without a unique solution, an inverse
from 3x3 on and a determinant from 5x5 on are reduced row by row, when their
numbers are rational. The sides of these steps are the whole matrix, and `data`
says what changes, with the rows counted from 1:

| Rule | `data` |
| --- | --- |
| `augmented_matrix`, `join_identity`, `read_inverse` | `columns`, how many are on the left of the bar |
| `swap_rows` | `row` and `with` |
| `scale_row` | `row` and the `factor` that multiplies it |
| `add_row_multiple` | `row`, and the `factor` and the row `with` that it multiplies before it is added |
| `inconsistent_row` | The `row` that says `0 = 5`; the system has no solution |
| `singular_matrix` | The `row` of zeros, when there are row operations; the matrix has no inverse |
| `triangular_determinant` | `diagonal`, whose product is the determinant. `-det(M)` after an odd number of swaps |

`math_sdk_eigen_steps` starts with `characteristic_matrix` (`A` -> `A - t*I`) and
`characteristic_equation`, solves it, and for each eigenvalue has `use_eigenvalue`
(the matrix with its value, which is the `operand`, as `t = 3`), its row operations
and `read_eigenvectors`, with `eigenvalue` in `data`. There are no row operations
for an eigenvalue that is a decimal.

### A study, a series and a differential equation

`math_sdk_study_steps` has one step for each thing it finds:

| Rule | From | To |
| --- | --- | --- |
| `function_domain` | What the function needs, `x - 1 != 0` | `(-oo, 1) U (1, oo)` |
| `function_period` | The function | Its period |
| `function_symmetry` | `f(x)` | `f(-x)`, with `symmetry` in `data` |
| `y_intercept`, `local_maximum`, `local_minimum`, `inflection_point` | The function | Its value, with the point `x`, `y` in `data` |
| `x_intercepts` | `f(x) = 0` | `x = 0, x = 3` or `EmptySet` |
| `discontinuity` | The function | The limit from each side, with `x`, `kind`, `left` and `right` in `data` |
| `vertical_asymptote`, `horizontal_asymptote`, `oblique_asymptote` | A limit and its value | `x = 1`, `y = 2`, `y = x + 2`; the oblique one with its `slope` and `offset`, `1` and `2`, in `data` |
| `first_derivative`, `second_derivative` | `Derivative(f, x)` | The derivative |
| `monotonicity`, `concavity` | The derivative | Where it is positive, with the table of signs in `data` |

An interval of a function that repeats is written with `k`:
`((-1/2)*pi + k*pi, (1/2)*pi + k*pi)`.

The last step of `math_sdk_series_convergence_steps` has the name of the test that
decides, and the `data` of every test says what it found in `converges`:

| Rule | From | To |
| --- | --- | --- |
| `geometric_series` | `Sum((1/2)**n, n, 0, oo)` | `r = 1/2` |
| `split_series` | `Sum(4**(-n) + 3**(-n), n, 1, oo)` | A sum of two series |
| `sum_of_series` | `(1/3) + (1/2)` | `5/6` |
| `telescoping_series` | The sum of its partial fractions | Its sum |
| `nth_term_test` | `Limit(n/(n + 1), n, oo)` | `1` |
| `p_series` | `Sum(n**(-2), n, 1, oo)` | `p = 2` |
| `ratio_test`, `root_test` | The limit of the quotient, or of the root | Its value |
| `limit_comparison_test` | The limit of the quotient with `1/n**p`, which is `with` in `data` | Its value |
| `integral_test` | `Integral(1/n, n, 1, oo)` | Its value, or `oo` |
| `comparison_test` | `abs(sin(n)/n**2)` | The larger term, `n**(-2)` |
| `alternating_series_test` | `Limit(1/n, n, oo)` | `0` |

With a sign that alternates, they look at the absolute values first.

`math_sdk_ode_solve_steps` goes from the equation to `y`: `isolate_derivative`,
`write_as_product` (`x*y + y` -> `(x + 1)*y`), `constant_solutions`,
`separate_variables`, the steps of both integrals, `integrate_both_sides`,
`remove_logarithms` (`log(abs(y)) = x + C` -> `y = C*exp(x)`),
`use_initial_condition` (`3 = C` -> `C = 3`, with the point in `data`),
`substitute_constant` and `solve_for_function`.

### A limit

The steps of a limit go from one `Limit(...)` to another with the same value,
and to the value itself at the end. `(exp(x) - 1 - x)/x**2` at `0` is
`indeterminate_form`, `lhopital_rule`, twice, and `direct_substitution`:

```json
{"rule": "lhopital_rule",
 "before": "Limit((-1 - x + exp(x))/x**2, x, 0)",
 "after": "Limit((-1 + exp(x))/(2*x), x, 0)",
 "data": {"numerator": "-1 - x + exp(x)", "denominator": "x**2",
          "numerator_derivative": "-1 + exp(x)", "denominator_derivative": "2*x"}}
```

| Rule | What it does | `operand` or `data` |
| --- | --- | --- |
| `indeterminate_form` | Says why the value cannot be read yet: `0/0`, `1**oo`. | |
| `nonzero_over_zero` | `1/(x - 2)` at `2` from the right is `oo`. | `numerator` and `denominator`; `sign`, `-1` or `1`, that of `denominator` next to the point. |
| `limit_of_each_part` | The value from those of its parts, `3` from `(3 + x**(-2))/(1 - 5*x**(-2))` at `oo`. | `parts`, a list of `expression` and `value`. |
| `divide_by_highest_power` | Divides above and below. | `power`, such as `x**2`. |
| `multiply_by_conjugate`, `difference_of_squares` | Takes a root out of a difference. | `operand` is the conjugate, `2 + sqrt(x + 4)`. |
| `lhopital_rule` | Differentiates above and below. | `numerator`, `denominator`, `numerator_derivative` and `denominator_derivative`. |
| `product_as_quotient` | `x*log(x)` as `log(x)/(x**(-1))`. | |
| `form_notable_limits` | `sin(3*x)/x` as `(sin(3*x)/(3*x))*3`. Only with the method `"notable_limit"`. | |
| `notable_limit` | `1` for `sin(x)/x`. After `form_notable_limits`, the limit of each part: `E` for `(1 + 2/x)**(x/2)`. | |
| `power_as_exponential` | `x**x` as `exp(x*log(x))`. The next steps are the limit of the exponent. | |
| `squeeze_bounds`, `squeeze_theorem` | A bounded factor times one that tends to 0. | `bounded`, `bound`, `lower` and `upper`; then `lower`, `upper` and `value`. |

`common_denominator`, `combine_logarithms`, `common_factor`,
`reciprocal_identity`, `remove_absolute_value`, `cancel_common_factor` and
`simplify` are those of the other functions, on the expression inside `Limit`.

### A quotient of factorials

`factorial(x)/factorial(x - 2)` is `x*(x - 1)`. `expand_factorial` writes the
larger one until the smaller one, `x*(x - 1)*factorial(x - 2)/factorial(x - 2)`,
with the condition `x >= 2` in `operand`, and `cancel_common_factor` cancels it.

### The constant of an integral

With a chosen method, an antiderivative can differ from the one that
`math_sdk_integral` returns in a number. The last step is then `join_constant`, and
the number is in `data`:

```json
{"rule": "join_constant", "before": "(1/3)*x**3 + x**2 + x + C",
 "after": "(1/3)*(x + 1)**3 + C", "data": {"constant": "-1/3"}}
```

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
`limit_at_upper_bound`, with the same `data` and a finite `value`. So does
`one_sided_domain`, with the side in `direction`.

## Not representable yet

- Solution sets that every value satisfies, or a whole interval, outside
  `math_sdk_solve_parametric`; infinite sets only as the periodic families of
  `math_sdk_solve_trigonometric`, or as a free variable of a system.
- Domains from square roots and logarithms outside the equations of
  `math_sdk_solve*`; only denominators are tracked.
- The original parentheses and term order of the input.
- The position of a parse error: errors carry a message, not a location.
