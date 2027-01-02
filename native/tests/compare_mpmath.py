import argparse
import ast
import copy
import ctypes
import functools
import json
import multiprocessing
import os
import random
import re
import sys
import threading
import time
from collections import Counter, namedtuple
from concurrent.futures import ThreadPoolExecutor
from decimal import Decimal
from fractions import Fraction
from itertools import groupby, pairwise, product
from pathlib import Path

from mpmath import fp, mp

ROOT = Path(__file__).resolve().parents[2]
LIBRARY = ROOT / ".build/sdk/windows-x64/Release/mathsdk.dll"

GOOD, FALSE, MISSING, UNSOLVED = "good", "false", "missing", "unsolved"
UNCHECKED, ERROR, CRASH, HANG = "unchecked", "error", "crash", "hang"
VERDICTS = [GOOD, FALSE, MISSING, UNSOLVED, UNCHECKED, ERROR, CRASH, HANG]
FAILURES = {FALSE, MISSING, ERROR, CRASH, HANG}

OK, DIVISION_BY_ZERO, DOMAIN_ERROR, NOT_IMPLEMENTED = 0, 3, 4, 5
STATUS = {
    0: "OK", 1: "INVALID_ARGUMENT", 2: "PARSE_ERROR", 3: "DIVISION_BY_ZERO",
    4: "DOMAIN_ERROR", 5: "NOT_IMPLEMENTED", 100: "INTERNAL_ERROR",
}

mp.dps = 60


class Undefined(Exception):
    pass


class Unreadable(Exception):
    pass


Mode = namedtuple("Mode", "m eps real")
EXACT = Mode(mp, 1e-40, True)
NEAR = Mode(mp, 1e-30, True)
LOOSE = Mode(mp, 1e-10, True)
PLAIN = Mode(mp, 0, True)
ROUGH = Mode(fp, 1e-13, True)


@functools.lru_cache(4096)
def parse(text):
    try:
        text = re.sub(r"(?<![\w.])0+(?=\d)", "", text.strip().replace("^", "**"))
        text = re.sub(r"(?<![\w.])(\d+)(?=(?!e\d)[A-Za-z_])", r"\1*", text)
        return ast.parse(text, mode="eval").body
    except (SyntaxError, ValueError, RecursionError) as error:
        raise Unreadable(text) from error


@functools.lru_cache(65536)
def rational(node):
    if isinstance(node, ast.Constant):
        return Fraction(repr(node.value))
    if isinstance(node, ast.UnaryOp):
        value = rational(node.operand)
        return None if value is None else -value
    if isinstance(node, ast.BinOp):
        a, b = rational(node.left), rational(node.right)
        if a is None or b is None:
            return None
        if isinstance(node.op, ast.Add):
            return a + b
        if isinstance(node.op, ast.Sub):
            return a - b
        if isinstance(node.op, ast.Mult):
            return a * b
        if isinstance(node.op, ast.Div) and b != 0:
            return a / b
        if b.denominator == 1 and abs(b) < 1000 and (a != 0 or b > 0):
            return a ** int(b)
    return None


def is_complex(value):
    return isinstance(value, (complex, mp.mpc))


def tidy(value, mode):
    if is_complex(value):
        if abs(value.imag) <= mode.eps * abs(value):
            return value.real
        if mode.real:
            raise Undefined
    return value


def add(a, b, mode):
    total = a + b
    return mode.m.mpf(0) if abs(total) <= mode.eps * (abs(a) + abs(b)) else total


def power(base, exponent, mode):
    if base == 0:
        if exponent < 0:
            raise Undefined
        return mode.m.mpf(0 if exponent else 1)
    if exponent.denominator == 1:
        return base ** int(exponent)
    value = mode.m.mpf(exponent.numerator) / exponent.denominator
    if not is_complex(base) and base < 0:
        if exponent.denominator % 2:
            root = mode.m.power(-base, value)
            return root if exponent.numerator % 2 == 0 else -root
        if mode.real:
            raise Undefined
        return mode.m.power(mode.m.mpc(base), value)
    return mode.m.power(base, value)


def apply(name, args, mode):
    m, a = mode.m, args[0]
    if name in ("log", "ln"):
        if a == 0 or (mode.real and a < 0):
            raise Undefined
        value = m.mpf(0) if abs(a - 1) <= mode.eps else m.log(a)
        return value / apply("log", args[1:], mode) if len(args) == 2 else value
    if name == "factorial":
        if a < 0 or a != int(a):
            raise Undefined
        return m.factorial(a)
    if name in ("tan", "sec", "cot", "csc"):
        sine, cosine = apply("sin", args, mode), apply("cos", args, mode)
        above, below = {
            "tan": (sine, cosine), "sec": (1, cosine),
            "cot": (cosine, sine), "csc": (1, sine),
        }[name]
        if below == 0:
            raise Undefined
        return above / below
    if name in ("sin", "cos"):
        value = getattr(m, name)(a)
        return m.mpf(0) if abs(value) <= mode.eps * max(1, abs(a)) else value
    if name in ("asin", "acos") and mode.real and abs(a) > 1:
        if abs(a) - 1 > 10 * mode.eps:
            raise Undefined
        a = m.mpf(1 if a > 0 else -1)
    if name == "lambertw":
        branch = int(args[1]) if len(args) == 2 else 0
        if mode.real:
            if a * m.e < -1:
                if a * m.e + 1 < -10 * mode.eps:
                    raise Undefined
                return m.mpf(-1)
            if branch == -1 and a >= 0:
                raise Undefined
        return m.lambertw(a, branch)
    if name == "abs":
        return abs(a)
    if name in ("sign", "ceiling", "floor") and is_complex(a):
        raise Undefined
    if name == "ceiling":
        return m.ceil(a)
    of_reciprocal = {"asec": "acos", "acsc": "asin", "asech": "acosh", "acsch": "asinh", "acoth": "atanh"}
    if name in of_reciprocal:
        if a == 0:
            raise Undefined
        return apply(of_reciprocal[name], [1 / a], mode)
    if name == "acot":
        return m.pi / 2 - m.atan(a)
    if name == "atanh" and abs(a) == 1:
        raise Undefined
    if name in ("exp", "asin", "acos", "atan", "sinh", "cosh", "tanh", "gamma", "floor", "sign", "asinh", "acosh", "atanh"):
        return getattr(m, name)(a)
    raise Unreadable(name)


def evaluate(node, env, mode):
    m = mode.m
    if isinstance(node, ast.Constant):
        return m.mpf(node.value if isinstance(node.value, int) else repr(node.value))
    if isinstance(node, ast.Name):
        if node.id in env:
            return env[node.id]
        if node.id == "pi":
            return +m.pi
        if node.id in ("E", "e"):
            return +m.e
        if node.id == "I":
            return m.mpc(0, 1)
        raise Unreadable(node.id)
    if isinstance(node, ast.UnaryOp):
        return -evaluate(node.operand, env, mode)
    if isinstance(node, ast.Call):
        if node.func.id == "sqrt":
            value = power(evaluate(node.args[0], env, mode), Fraction(1, 2), mode)
        else:
            args = [evaluate(arg, env, mode) for arg in node.args]
            value = apply(node.func.id, args, mode)
        return tidy(value, mode)
    if not isinstance(node, ast.BinOp):
        raise Unreadable(ast.dump(node)[:60])
    a = evaluate(node.left, env, mode)
    if isinstance(node.op, ast.Pow):
        exponent = rational(node.right)
        if exponent is not None:
            return tidy(power(a, exponent, mode), mode)
        b = evaluate(node.right, env, mode)
        if a == 0 and not is_complex(b) and b > 0:
            return m.mpf(0)
        if a == 0 or (mode.real and a < 0):
            raise Undefined
        return tidy(m.power(a, b), mode)
    b = evaluate(node.right, env, mode)
    if isinstance(node.op, ast.Mult):
        return tidy(a * b, mode)
    if isinstance(node.op, ast.Div):
        if b == 0:
            raise Undefined
        return tidy(a / b, mode)
    return tidy(add(a, b if isinstance(node.op, ast.Add) else -b, mode), mode)


def attempt(function, x, mode):
    try:
        return function(x, mode)
    except Undefined:
        return None
    except OverflowError:
        return attempt(function, mp.mpf(x), EXACT) if mode.m is fp else None


def split(equation):
    left, _, right = equation.partition("=")
    return parse(left), parse(right or "0")


def gap(sides, env, mode):
    left, right = (evaluate(side, env, mode) for side in sides)
    return tidy(add(left, -right, mode), mode)


def same(a, b, tolerance=1e-9):
    return abs(a - b) <= tolerance * (1 + abs(a))


def nice(x):
    close = Fraction(int(mp.nint(x * 27720)), 27720)
    value = mp.mpf(close.numerator) / close.denominator
    return value if abs(x - value) < 5e-15 * max(abs(x), 0.2) else x


Survey = namedtuple("Survey", "roots breaks filled")


def halve(function, low, high, sign, mode, steps):
    y = None
    for _ in range(steps):
        middle = (low + high) / 2
        if middle in (low, high):
            break
        y = attempt(function, middle, mode)
        if not y:
            return middle, middle, y
        if (y > 0) == (sign > 0):
            low = middle
        else:
            high = middle
    return low, high, y


def survey(function, points, special):
    def value(x):
        y = attempt(function, x, ROUGH)
        return attempt(function, mp.mpf(x), EXACT) if y == 0 else y

    roots, breaks, filled = [], [], False

    def settle(x):
        x = nice(x)
        y = attempt(function, x, Mode(mp, 1e-15 / max(1, abs(x)), True))
        (breaks if y is None or abs(y) > 1e-8 else roots).append(x)

    samples, previous = [], None
    for x in points:
        y = value(x)
        x = mp.mpf(x)
        if previous and (previous[1] is None) != (y is None):
            inside, outside = (previous[0], x) if y is None else (x, previous[0])
            for _ in range(170):
                middle = (inside + outside) / 2
                if attempt(function, middle, PLAIN) is None:
                    outside = middle
                else:
                    inside = middle
            settle(outside)
            breaks.append(nice(outside))
            samples.append((inside, attempt(function, inside, EXACT)))
        samples.append((x, y))
        previous = (x, y)

    for zero, group in groupby(samples, key=lambda sample: sample[1] == 0):
        group = list(group)
        if zero and len(group) == 1:
            settle(group[0][0])
        elif zero and len(group) > 2 and min(abs(x) for x, _ in group) < 30:
            filled = True

    samples = [sample for sample in samples if sample[1] != 0]
    for (x0, y0), (x1, y1) in pairwise(samples):
        if y0 is None or y1 is None or (y0 > 0) == (y1 > 0):
            continue
        steps = 170
        if float(x0) == x0 and float(x1) == x1:
            low, high, _ = halve(function, float(x0), float(x1), y0, ROUGH, 40)
            width = high - low
            ends = [attempt(function, mp.mpf(x), PLAIN) for x in (low - width, high + width)]
            if None not in ends and (ends[0] > 0) == (y0 > 0) != (ends[1] > 0):
                if min(map(abs, ends)) > 1e6 * (1 + abs(y0) + abs(y1)):
                    breaks.append(nice(mp.mpf(low)))
                    continue
                x0, x1, steps = mp.mpf(low - width), mp.mpf(high + width), 130
        low, high, _ = halve(function, x0, x1, y0, PLAIN, steps)
        settle((low + high) / 2)

    for (x0, y0), (_, y1), (x2, y2) in zip(samples, samples[1:], samples[2:]):
        if None in (y0, y1, y2) or not (y0 > 0) == (y1 > 0) == (y2 > 0):
            continue
        if abs(y1) > min(abs(y0), abs(y2)):
            continue
        for mode, steps, limit in ((ROUGH, 60, 1e-6), (EXACT, 260, 1e-25)):
            low, high = (float(x0), float(x2)) if mode is ROUGH else (x0, x2)
            for _ in range(steps):
                a, b = low + (high - low) / 3, high - (high - low) / 3
                fa, fb = attempt(function, a, mode), attempt(function, b, mode)
                if fa is None or fb is None:
                    break
                low, high = (low, b) if abs(fa) < abs(fb) else (a, high)
            y = attempt(function, (low + high) / 2, mode)
            if y is None or abs(y) > limit * max(abs(y0), abs(y2)):
                break
        else:
            settle((low + high) / 2)

    for x in special:
        if attempt(function, x, NEAR) == 0:
            roots.append(x)
    return Survey(distinct(roots), distinct(breaks), filled)


def distinct(values):
    result = []
    for value in sorted(values):
        if not result or not same(result[-1], value):
            result.append(value)
    return result


GRID = sorted(
    [step * 0.05 + 0.0137 for step in range(-600, 600)]
    + [sign * 1.0123 * 1.3**k for sign in (-1, 1) for k in range(-50, 158)]
)
SPECIAL = sorted(
    {mp.mpf(n) for n in range(-60, 61)}
    | {mp.mpf(n) / d for d in (2, 3, 4, 5) for n in range(-6 * d, 6 * d + 1)}
)
CIRCLE = [step * 0.0137 + 0.0011 for step in range(-3, 925)]
ANGLES = [mp.pi * n / 24 for n in range(0, 97)]


def between(low, high, steps=800):
    width = float(high - low)
    points = [float(low) + width * (step + 0.37) / steps for step in range(steps)]
    return points, [x for x in SPECIAL + ANGLES if low <= x <= high] + [low, high]


def poly_add(p, q, sign=1):
    size = max(len(p), len(q))
    pad = lambda r: r + [Fraction(0)] * (size - len(r))
    return trim([a + sign * b for a, b in zip(pad(p), pad(q))])


def poly_mul(p, q):
    result = [Fraction(0)] * (len(p) + len(q))
    for i, a in enumerate(p):
        for j, b in enumerate(q):
            result[i + j] += a * b
    return trim(result)


def poly_divmod(p, q):
    quotient, rest = [Fraction(0)] * max(1, len(p)), list(p)
    while len(rest) >= len(q):
        shift, factor = len(rest) - len(q), rest[-1] / q[-1]
        quotient[shift] = factor
        rest = trim([a - (factor * q[i - shift] if i >= shift else 0)
                     for i, a in enumerate(rest)][:-1])
    return trim(quotient), rest


def poly_gcd(p, q):
    while q:
        p, q = q, poly_divmod(p, q)[1]
    return p


def trim(p):
    while p and abs(p[-1]) < Fraction(1, 10**40):
        p = p[:-1]
    return p


def names_of(node):
    return {part.id for part in ast.walk(node) if isinstance(part, ast.Name)}


def fixed(node):
    value = rational(node)
    if value is not None:
        return value
    try:
        return Fraction(mp.nstr(evaluate(node, {}, EXACT), 58))
    except (Undefined, ValueError) as error:
        raise Unreadable from error


def fraction_form(node, name):
    one = [Fraction(1)]
    if isinstance(node, ast.Name) and node.id == name:
        return [Fraction(0), Fraction(1)], one, one
    if name not in names_of(node):
        return trim([fixed(node)]), one, one
    if isinstance(node, ast.UnaryOp):
        n, d, z = fraction_form(node.operand, name)
        return [-a for a in n], d, z
    if not isinstance(node, ast.BinOp):
        raise Unreadable
    n1, d1, z1 = fraction_form(node.left, name)
    if isinstance(node.op, ast.Pow):
        exponent = rational(node.right)
        if exponent is None or exponent.denominator != 1 or abs(exponent) > 64:
            raise Unreadable
        if exponent < 0:
            n1, d1, z1 = d1, n1, poly_mul(z1, n1)
        n, d = one, one
        for _ in range(abs(int(exponent))):
            n, d = poly_mul(n, n1), poly_mul(d, d1)
        return n, d, z1
    n2, d2, z2 = fraction_form(node.right, name)
    z = poly_mul(z1, z2)
    if isinstance(node.op, ast.Mult):
        return poly_mul(n1, n2), poly_mul(d1, d2), z
    if isinstance(node.op, ast.Div):
        return poly_mul(n1, d2), poly_mul(d1, n2), poly_mul(z, n2)
    sign = 1 if isinstance(node.op, ast.Add) else -1
    return poly_add(poly_mul(n1, d2), poly_mul(n2, d1), sign), poly_mul(d1, d2), z


def irrational_roots(sides, name):
    for node in (node for side in sides for node in ast.walk(side)):
        is_root = isinstance(node, ast.BinOp) and isinstance(node.op, ast.Pow) and not isinstance(node.right, ast.Constant)
        if (isinstance(node, ast.Call) or is_root) and name in names_of(node):
            return None

    def value(x):
        return gap(sides, {name: mp.mpc(x)}, Mode(mp, 1e-40, False))

    def fitted(x):
        return mp.polyval(coefficients, x)

    points = [mp.mpf(k) / 7 + 3 for k in range(5)]
    try:
        matrix = mp.matrix([[x ** k for k in range(4, -1, -1)] for x in points])
        coefficients = list(mp.lu_solve(matrix, mp.matrix([value(x) for x in points])))
        if any(abs(fitted(x) - value(x)) > 1e-30 for x in (mp.mpf(5) / 3, mp.mpf(-9) / 4)):
            return None
    except (Undefined, Unreadable):
        return None
    while coefficients and abs(coefficients[0]) < 1e-35:
        coefficients.pop(0)
    if len(coefficients) < 2:
        return None
    roots = []
    for root in mp.polyroots(coefficients, maxsteps=500, extraprec=400):
        root = tidy(root, Mode(mp, 1e-12, False))
        try:
            value(root)
        except Undefined:
            continue
        if not any(same(root, other) for other in roots):
            roots.append(root)
    return Survey(roots, [], False)


def polynomial_roots(sides, name):
    try:
        n1, d1, z1 = fraction_form(sides[0], name)
        n2, d2, z2 = fraction_form(sides[1], name)
    except Unreadable:
        return irrational_roots(sides, name)
    n, z = poly_add(poly_mul(n1, d2), poly_mul(n2, d1), -1), poly_mul(z1, z2)
    if not z:
        return Survey([], [], False)
    if not n:
        return Survey([], [], True)
    while len(common := poly_gcd(n, z)) > 1:
        n = poly_divmod(n, common)[0]
    n = poly_divmod(n, poly_gcd(n, [k * a for k, a in enumerate(n)][1:]))[0]
    if len(n) < 2:
        return Survey([], [], False)
    coefficients = [mp.mpf(a.numerator) / a.denominator for a in reversed(n)]
    roots = mp.polyroots(coefficients, maxsteps=500, extraprec=400)
    excluded = [mp.mpf(a.numerator) / a.denominator for a in reversed(z)]
    return Survey([tidy(root, Mode(mp, 1e-25, False)) for root in roots
                   if abs(mp.polyval(excluded, root)) > 1e-25], [], False)


def number(text, env=None, real=False):
    return evaluate(parse(text), env or {}, Mode(mp, 1e-40, real))


def holds(sides, env, approximate):
    mode = Mode(mp, 1e-10 if approximate else 1e-30, not any(map(is_complex, env.values())))
    try:
        return gap(sides, env, mode) == 0
    except Undefined:
        return False


def solves(sides, env, name, approximate):
    if holds(sides, env, approximate):
        return True
    if not approximate or is_complex(env[name]):
        return False
    step = mp.mpf("1e-10") * (1 + abs(env[name]))
    near = [attempt(lambda x, mode: gap(sides, {**env, name: x}, mode), env[name] + d, EXACT)
            for d in (-step, step)]
    return None not in near and near[0] * near[1] <= 0 and max(map(abs, near)) < 1


def show(value):
    return mp.nstr(value, 12)


def check_solve(args, text):
    equation, name = args
    sides, answers = split(equation), json.loads(text)
    values = [number(answer) for answer in answers]
    expected = polynomial_roots(sides, name)
    for i, value in enumerate(values):
        if is_complex(value) and not expected:
            return FALSE, f"{answers[i]} is not real"
        if not solves(sides, {name: value}, name, "." in answers[i]):
            return FALSE, f"{answers[i]} does not solve it"
        if any(same(value, other) for other in values[:i]):
            return FALSE, f"{answers[i]} is repeated"
    expected = expected or survey(lambda x, mode: gap(sides, {name: x}, mode), GRID, SPECIAL)
    return compare(expected, lambda root: any(same(root, value) for value in values))


def compare(expected, is_listed):
    if expected.filled:
        return MISSING, "a whole interval solves it"
    for root in expected.roots:
        if not is_listed(root):
            return MISSING, f"{show(root)} is missing"
    return GOOD, ""


def check_solve_numeric(args, text):
    equation, name, lower, upper = args
    sides, values = split(equation), [mp.mpf(value) for value in json.loads(text)]
    low, high = number(lower), number(upper)
    for i, value in enumerate(values):
        if not solves(sides, {name: value}, name, True):
            return FALSE, f"{show(value)} does not solve it"
        if not low - 1e-9 <= value <= high + 1e-9 or (i and value <= values[i - 1]):
            return FALSE, f"{show(value)} is out of bounds or out of order"
    found = survey(lambda x, mode: gap(sides, {name: x}, mode), *between(low, high))
    return compare(found, lambda root: any(same(root, value) for value in values))


RELATIONS = {
    "<": lambda y: y < 0, "<=": lambda y: y <= 0, ">": lambda y: y > 0,
    ">=": lambda y: y >= 0, "=": lambda y: y == 0, "!=": lambda y: y != 0,
}


def relation(text):
    left, sign, right = re.split(r"(<=|>=|!=|<|>|=)", text)
    return (parse(left), parse(right)), RELATIONS[sign]


def check_solve_inequality(args, text):
    inequality, name = args
    sides, test = relation(inequality)
    bound = lambda value: {"oo": mp.inf, "-oo": -mp.inf}.get(value) or number(value, real=True)
    ranges = [(bound(r["lower"]), bound(r["upper"]), r["lower_closed"], r["upper_closed"])
              for r in json.loads(text)]
    ends = [end for r in ranges for end in r[:2]]
    if ends != sorted(ends):
        return FALSE, "the intervals are not in order"
    if any(low == high and not (left and right) for low, high, left, right in ranges):
        return FALSE, "an interval is empty"
    if any(left and low == -mp.inf or right and high == mp.inf for low, high, left, right in ranges):
        return FALSE, "an interval includes infinity"
    mode = LOOSE if "." in text else NEAR
    function = lambda x, m: gap(sides, {name: x}, m)
    found = survey(function, GRID, SPECIAL)
    marks = distinct([end for end in ends if abs(end) < mp.inf] + found.roots + found.breaks)
    points = marks + SPECIAL[::3] + [mp.mpf("-1e7"), mp.mpf("1e7")]
    points += [(a + b) / 2 for a, b in pairwise(marks)]
    points += [mark + d * mp.mpf("1e-6") * (1 + abs(mark)) for mark in marks for d in (-1, 1)]
    # A bound and a root found next to it are the same point, and only one is exact.
    for x in (next((end for end in ends if same(x, end)), x) for x in points):
        inside = any(
            low < x < high and not same(x, low) and not same(x, high)
            or (left and same(x, low)) or (right and same(x, high))
            for low, high, left, right in ranges)
        y = attempt(function, x, mode if x in ends else NEAR)
        if inside != (y is not None and test(y)):
            return (FALSE, f"{show(x)} is not a solution") if inside else (
                MISSING, f"{show(x)} is missing")
    return GOOD, ""


def check_solve_trigonometric(args, text):
    equation, name = args
    sides, families = split(equation), json.loads(text)
    listed = []
    for family in families:
        value, period = number(family["value"], real=True), number(family["period"], real=True)
        if not 0 <= value < period:
            return FALSE, f"{family['value']} is outside [0, {family['period']})"
        for k in range(-3, 4):
            if not solves(sides, {name: value + k * period}, name, "." in family["value"]):
                return FALSE, f"{family['value']} + {k}*{family['period']} does not solve it"
        listed.append((value, period))
    turns = lambda x, value, period: abs((x - value) / period - mp.nint((x - value) / period))
    for i, (value, period) in enumerate(listed):
        for k in range(12):
            if any(turns(value + k * period, *other) < 1e-9 for other in listed[:i]):
                return FALSE, f"{families[i]['value']} is repeated"
    found = survey(lambda x, mode: gap(sides, {name: x}, mode), CIRCLE, ANGLES)
    return compare(found, lambda x: any(turns(x, *family) < 1e-8 for family in listed))


def check_solve_trigonometric_inequality(args, text):
    inequality, name = args
    sides, test = relation(inequality)
    solution = json.loads(text)
    period = number(solution["period"], real=True)
    if solution["intervals"] and solution["intervals"][0]["lower"] == "-oo":
        ranges = [(-mp.inf, mp.inf, False, False)]
    else:
        ranges = [(number(r["lower"], real=True), number(r["upper"], real=True), r["lower_closed"], r["upper_closed"])
                  for r in solution["intervals"]]
    if any(not (low < high <= low + period or low == high and left and right)
           for low, high, left, right in ranges if low > -mp.inf):
        return FALSE, "an interval is empty or longer than the period"
    ranges = [(low + k * period, high + k * period, left, right)
              for low, high, left, right in ranges for k in range(-3, int(15 / period) + 3)]
    ends = sorted(end for r in ranges for end in r[:2] if 0 <= end < 13)
    function = lambda x, m: gap(sides, {name: x}, m)
    found = survey(function, CIRCLE, ANGLES)
    marks = distinct(ends + found.roots + found.breaks)
    points = marks + ANGLES + [(a + b) / 2 for a, b in pairwise(marks)]
    points += [mark + d * mp.mpf("1e-6") for mark in marks for d in (-1, 1)]
    for x in (next((end for end in ends + ANGLES if same(x, end)), x) for x in points):
        inside = any(low < x < high and not same(x, low) and not same(x, high)
                     or (left and same(x, low)) or (right and same(x, high)) for low, high, left, right in ranges)
        y = attempt(function, x, LOOSE if "." in text and x in ends else NEAR)
        if inside != (y is not None and test(y)):
            return (FALSE, f"{show(x)} is not a solution") if inside else (MISSING, f"{show(x)} is missing")
    return GOOD, ""


WINDOW = 12


def study_points(marks):
    marks = distinct([-WINDOW, *marks, WINDOW])
    return [low + (high - low) * part for low, high in pairwise(marks)
            for part in (mp.mpf("1e-7"), mp.mpf("0.21"), mp.mpf("0.5"), mp.mpf("0.83"), 1 - mp.mpf("1e-7"))]


# The distances to the limit get smaller, or the values larger, closer to it.
def tends(function, near, limit):
    values = [attempt(function, near(k), PLAIN) for k in (8, 14, 20)]
    if None in values:
        return False
    if abs(limit) == mp.inf:
        return all(value * mp.sign(limit) > 0 for value in values) and abs(values[1]) > abs(values[0]) + 1 < abs(values[2]) - 1
    gaps = [abs(value - limit) for value in values]
    return gaps[2] < 1e-12 or gaps[0] > gaps[1] > gaps[2] and gaps[2] < 0.1


def check_study(args, text):
    expression, name = args
    function = curve(expression, name)
    at = lambda x: attempt(function, x, NEAR)
    if text is None:
        return (FALSE, "it has real values") if any(at(mp.mpf(x)) is not None for x in GRID) else (GOOD, "")
    found = json.loads(text)
    period = number(found["period"], real=True) if found["period"] else None
    if period is not None and period <= 0:
        return FALSE, "the period is not positive"
    turns = range(-int(40 / period) - 2, int(40 / period) + 3) if period else [0]
    moved = lambda x, k: x + k * period if k else x
    value = lambda text: {"oo": mp.inf, "-oo": -mp.inf}.get(text) or number(text, real=True)
    places = lambda key: [moved(value(x), k) for x in found[key] for k in turns]
    ranges = lambda key: sorted(
        (moved(value(r["lower"]), k), moved(value(r["upper"]), k), r["lower_closed"], r["upper_closed"])
        for r in found[key] for k in (turns if r["lower"] != "-oo" or r["upper"] != "oo" else [0]))
    points = lambda key: {moved(value(p["x"]), k): value(p["y"]) for p in found[key] for k in turns}
    within = lambda x, intervals: any(low < x < high for low, high, *_ in intervals)
    tolerance = 1e-10 if "." in text else 1e-25
    listed = lambda x, values: any(same(x, each, max(tolerance, 1e-12)) for each in values)

    domain = ranges("domain")
    shown = [key for key in ("increasing", "decreasing", "constant", "concave_up", "concave_down") if key in found]
    marks = [end for intervals in (domain, *map(ranges, shown)) for interval in intervals for end in interval[:2]
             if abs(end) < WINDOW]
    points_between = study_points(marks)
    for x in points_between:
        if within(x, domain) != (at(x) is not None):
            return FALSE, f"{show(x)} is on the wrong side of the domain"
    for low, high, left, right in domain:
        for end, closed in ((low, left), (high, right)):
            if abs(end) < WINDOW and "." not in text and closed != (at(end) is not None):
                return FALSE, f"the domain is wrong at {show(end)}"
    inside = [x for x in points_between if within(x, domain)]

    if period:
        if any(not same(at(x), at(x + period), 1e-20) for x in inside if at(x + period) is not None):
            return FALSE, "it does not repeat with the period"
        for part in (2, 3, 5):
            if all(at(x + period / part) is not None and same(at(x), at(x + period / part), 1e-20) for x in inside):
                return FALSE, "the period is not the smallest"
    if "symmetry" in found:
        pairs = [(at(x), at(-x)) for x in inside + ([] if "." in text else marks)]
        kinds = {"even": lambda a, b: a is b or None not in (a, b) and same(a, b, 1e-20),
                 "odd": lambda a, b: a is b is None or None not in (a, b) and same(a, -b, 1e-20)}
        for kind, holds_for in kinds.items():
            if (found["symmetry"] == kind) != all(holds_for(*pair) for pair in pairs):
                if not (found["symmetry"] == "even" and not any(a for a, _ in pairs)):
                    return FALSE, f"it is {found['symmetry']}, not {kind}, or the other way round"
    if "y_intercept" in found:
        expected, shown = at(mp.mpf(0)), found["y_intercept"]
        if (expected is None) != (shown is None) or expected is not None and not same(expected, value(shown), tolerance):
            return FALSE, "the value at 0 is wrong"
    if "zeros" in found:
        zeros = places("zeros")
        seen = survey(function, GRID, SPECIAL)
        for x in zeros:
            if abs(x) < WINDOW and (y := attempt(function, x, LOOSE)) != 0 and (y is None or abs(y) > 1e-9):
                return FALSE, f"{show(x)} is not a zero"
        for x in seen.roots:
            if abs(x) < WINDOW and not any(same(x, zero) for zero in zeros) and at(x) is not None:
                return MISSING, f"the zero {show(x)} is missing"

    side = lambda x, sign: lambda k: x + sign * mp.mpf(10) ** -k
    holes = [b[0] for a, b in pairwise(domain) if same(a[1], b[0], 1e-20) and abs(b[0]) < WINDOW]
    if "discontinuities" in found:
        breaks = {moved(value(d["x"]), k): d for d in found["discontinuities"] for k in turns}
        for x in holes:
            if not listed(x, breaks):
                return MISSING, f"the discontinuity at {show(x)} is missing"
        for x, each in breaks.items():
            if abs(x) > WINDOW or "." in text:
                continue
            left, right = value(each["left"]), value(each["right"])
            if not listed(x, holes) or not tends(function, side(x, -1), left) or not tends(function, side(x, 1), right):
                return FALSE, f"the discontinuity at {show(x)} is wrong"
            kind = "infinite" if mp.inf in (abs(left), abs(right)) else "removable" if same(left, right, 1e-20) else "jump"
            if kind != each["kind"]:
                return FALSE, f"the discontinuity at {show(x)} is {kind}"
    if "asymptotes" in found:
        vertical = places("vertical_asymptotes")
        ends = [(end, sign, closed) for low, high, left, right in domain
                for end, sign, closed in ((low, 1, left), (high, -1, right)) if abs(end) < WINDOW]
        grows = lambda x, sign: any(tends(function, side(x, sign), limit) for limit in (mp.inf, -mp.inf))
        for x, sign, closed in ends:
            if "." not in text and not closed and grows(x, sign) and not listed(x, vertical):
                return MISSING, f"the asymptote at {show(x)} is missing"
        for x in vertical:
            if abs(x) < WINDOW and "." not in text and not any(grows(end, sign) for end, sign, _ in ends if same(x, end)):
                return FALSE, f"there is no asymptote at {show(x)}"
        for toward, sign in (("oo", 1), ("-oo", -1)):
            lines = [a["line"] for a in found["asymptotes"] if a["toward"] == toward]
            far = lambda k: sign * mp.mpf(10) ** (k * mp.mpf("0.6"))
            if lines:
                straight = curve(lines[0], name)
                if not tends(lambda x, m: function(x, m) - straight(x, m), far, mp.mpf(0)):
                    return FALSE, f"it does not tend to {lines[0]}"
            elif not period and None not in (values := [attempt(function, far(k), PLAIN) for k in (18, 20, 22)]):
                x = [far(k) for k in (18, 20, 22)]
                m = (values[2] - values[1]) / (x[2] - x[1])
                offsets = [y - m * each for y, each in zip(values, x)]
                if abs(m) < 1e9 and max(offsets) - min(offsets) < 1e-6 * (1 + abs(offsets[2])) and abs(offsets[2]) < 1e6:
                    return MISSING, "an asymptote is missing"

    def sampled(interval):
        low, high = max(interval[0], -WINDOW), min(interval[1], WINDOW)
        return [low + (high - low) * mp.mpf(k) / 9 for k in range(1, 9)] if low < high else []

    if "increasing" in found:
        for key, test in (("increasing", lambda a, b: a < b), ("decreasing", lambda a, b: a > b),
                          ("constant", lambda a, b: same(a, b, 1e-20))):
            for interval in ranges(key):
                heights = [at(x) for x in sampled(interval)]
                if any(a is None or b is None or not test(a, b) for a, b in pairwise(heights)):
                    return FALSE, f"it is not {key} from {show(interval[0])} to {show(interval[1])}"
        parts = ranges("increasing") + ranges("decreasing") + ranges("constant")
        if any(not within(x, parts) for x in inside):
            return MISSING, "an interval of growth is missing"
        for key, first, second in (("maxima", "increasing", "decreasing"), ("minima", "decreasing", "increasing")):
            listed_points = points(key)
            expected = [a[1] for a in ranges(first) for b in ranges(second)
                        if same(a[1], b[0], max(tolerance, 1e-20)) and abs(a[1]) < WINDOW and within(a[1], domain)]
            if any(not listed(x, listed_points) for x in expected):
                return MISSING, f"one of the {key} is missing"
            for x, y in listed_points.items():
                if abs(x) < WINDOW and (not listed(x, expected) or not same(attempt(function, x, LOOSE), y, 1e-10)):
                    return FALSE, f"{show(x)} is not one of the {key}"
    if "concave_up" in found:
        up, down = ranges("concave_up"), ranges("concave_down")
        bend = lambda a, b: (at(a) + at(b)) / 2 - at((a + b) / 2)
        for intervals, sign in ((up, 1), (down, -1)):
            for interval in intervals:
                xs = sampled(interval)
                if any(bend(a, b) * sign <= 0 for a, b in [*pairwise(xs), *zip(xs[:1], xs[-1:])]):
                    return FALSE, f"the concavity is wrong from {show(interval[0])} to {show(interval[1])}"
        for x in inside:
            h = mp.mpf("1e-9")
            if not within(x, up + down) and abs(bend(x - h, x + h)) > 1e-40:
                return MISSING, f"the concavity at {show(x)} is missing"
        bends = points("inflections")
        for a, b in [(a, b) for a in up + down for b in up + down if same(a[1], b[0], max(tolerance, 1e-20))]:
            x, h = a[1], mp.mpf("1e-12")
            if abs(x) > WINDOW or not within(x, domain) or at(x) is None or (a in up) == (b in up):
                continue
            left, right = ((attempt(function, x + s * h, PLAIN) - attempt(function, x + s * 2 * h, PLAIN)) / (-s * h) for s in (-1, 1))
            smooth = same(left, right, 1e-3) or min(abs(left), abs(right)) > 1e3 and left * right > 0
            if smooth != listed(x, bends):
                return FALSE, f"{show(x)} is an inflection or it is not"
        for x, y in bends.items():
            if abs(x) < WINDOW and not same(attempt(function, x, LOOSE), y, 1e-10):
                return FALSE, f"the height at {show(x)} is wrong"
    return (UNSOLVED, "not known: " + ", ".join(found["unknown"])) if found["unknown"] else (GOOD, "")


@mp.workdps(200)
def check_ode_solve(args, text):
    equation, x, y, x0, y0 = args
    sides = split(equation.replace(f"Derivative({y}, {x})", "slope"))
    source = random.Random(equation)
    letters = letters_of(*sides) - {x, y, "slope"}
    if x0 is not None:
        letters |= letters_of(parse(x0), parse(y0))
    low = mp.mpf(-3) if x0 is None else mp.mpf("0.2")
    gaps = lambda env, t, height, slope: gap(sides, {**env, x: t, y: height, "slope": slope}, PLAIN)
    if text is None:
        env = {letter: mp.mpf(source.uniform(0.2, 3)) for letter in letters}
        try:
            at = [gaps(env, evaluate(parse(x0), env, NEAR), evaluate(parse(y0), env, NEAR), mp.mpf(k)) for k in (0, 1)]
            return (GOOD, "") if abs(at[1] - at[0]) < 1e-20 else (FALSE, "it has a value at the initial condition")
        except Undefined:
            return GOOD, ""

    # sqrt(1 - y**2) at y = a needs a <= 1.
    def letters_at_start():
        for _ in range(40):
            env = {letter: mp.mpf(source.uniform(low, 3)) for letter in letters}
            try:
                if x0 is not None:
                    gaps(env, evaluate(parse(x0), env, NEAR), evaluate(parse(y0), env, NEAR), mp.mpf(0))
                return env
            except Undefined:
                pass
        raise Undefined

    found = json.loads(text)
    constant = found["constant"]
    left, right = split(found["implicit"])
    checked = 0
    for _ in range(40):
        env = letters_at_start()
        t, height = mp.mpf(source.uniform(-4, 4)), mp.mpf(source.uniform(-4, 4))
        try:
            rest = gap(sides, {**env, x: t, y: height, "slope": mp.mpf(0)}, PLAIN)
            slope = -rest / (gap(sides, {**env, x: t, y: height, "slope": mp.mpf(1)}, PLAIN) - rest)
        except (Undefined, ZeroDivisionError):
            continue
        if x0 is not None and found["constant_solutions"]:
            continue
        env[constant] = mp.mpf(0)
        across = mp_slope(lambda u: evaluate(left, {**env, y: u}, PLAIN), height)
        along = mp_slope(lambda u: evaluate(right, {**env, x: u}, PLAIN), t)
        if across is None or along is None or not same(across * slope, along, 1e-15):
            return FALSE, f"the implicit solution does not hold at {show(t)}, {show(height)}"
        checked += 1
    for value in found["constant_solutions"] or []:
        for _ in range(6):
            env = {letter: mp.mpf(source.uniform(low, 3)) for letter in letters}
            t = mp.mpf(source.uniform(-4, 4))
            try:
                if abs(gaps(env, t, evaluate(parse(value), env, PLAIN), mp.mpf(0))) > 1e-20:
                    return FALSE, f"{value} is not a solution"
            except Undefined:
                pass
    for solution in found["solutions"]:
        node, held = parse(solution["value"]), 0
        for _ in range(60):
            env = letters_at_start()
            if constant:
                env[constant] = mp.mpf(source.uniform(-3, 3))
            t = mp.mpf(source.uniform(-4, 4))
            curve_at = lambda u: evaluate(node, {**env, x: u}, PLAIN)
            try:
                if any(not test(gap(pair, {**env, x: t}, PLAIN)) for pair, test in map(relation, solution["conditions"])):
                    continue
                away = abs(gaps(env, t, curve_at(t), mp.diff(curve_at, t)))
            except (Undefined, ZeroDivisionError):
                continue
            if away > 1e-15 * (1 + abs(mp.diff(curve_at, t))):
                return FALSE, f"{solution['value']} does not hold at {show(t)}"
            held += 1
        if held < 3:
            return UNCHECKED, "too few points where it is defined"
        if x0 is not None:
            env = letters_at_start()
            start = {**env, x: evaluate(parse(x0), env, NEAR)}
            if not same(evaluate(node, start, NEAR), evaluate(parse(y0), env, NEAR), 1e-20):
                return FALSE, f"{solution['value']} does not go through the initial condition"
    if x0 is not None and not found["constant_solutions"]:
        env = letters_at_start()
        start = {**env, x: evaluate(parse(x0), env, NEAR), y: evaluate(parse(y0), env, NEAR)}
        if not same(evaluate(left, start, NEAR), evaluate(right, start, NEAR), 1e-20):
            return FALSE, "the implicit solution does not go through the initial condition"
    return (GOOD, "") if checked > 2 or found["constant_solutions"] else (UNCHECKED, "too few points")


# The quotient of two terms very far away, and when it is 1 how it gets there
# (Raabe, then Bertrand), tells by itself whether the series converges.
@mp.workdps(260)
def check_series_convergence(args, text):
    term, n, start = args
    first = int(start)
    # (-1)**n is a real number only with the number written in it.
    at = lambda k: evaluate(parse(re.sub(rf"\b{n}\b", f"({k})", term)), {}, PLAIN)
    try:
        for k in range(first, first + 60):
            at(k)
    except (Undefined, ZeroDivisionError):
        return (GOOD, "") if text is None else (FALSE, f"the term {k} has no value")
    if text is None:
        return FALSE, "every term has a value"
    found = json.loads(text)
    far = 10 ** 30
    try:
        here, there = at(far), at(far + 1)
    except (Undefined, OverflowError):
        return UNCHECKED, "a term far away is not found"
    if here == 0 or there == 0:
        return UNCHECKED, "the terms are 0 far away"
    quotient = abs(there / here)
    if abs(quotient - 1) > 1e-12:
        converges = to_zero = quotient < 1
    else:
        power = far * (1 - quotient)
        logs = (power - 1) * mp.log(far)
        converges = logs > 1.01 if abs(power - 1) < 0.1 else power > 1
        to_zero = power > 0.1 or power * mp.log(far) > 0.01
    alternates = mp.sign(here) != mp.sign(there)
    truth = "absolute" if converges else "conditional" if alternates and to_zero else "divergent"
    if found["convergence"] != truth:
        return FALSE, f"it is {truth}"
    if found["sum"] is not None:
        if abs(at(first + 4000)) < 1e-20:
            total = mp.fsum(at(k) for k in range(first, first + 4000))
        else:
            with mp.workdps(30):
                total = mp.nsum(lambda k: at(int(k)), [first, mp.inf])
        if not same(evaluate(parse(found["sum"]), {}, NEAR), total, 1e-12):
            return FALSE, f"the sum is {show(total)}"
    return GOOD, ""


def mp_slope(function, x):
    try:
        return mp.diff(function, x)
    except Undefined:
        return None


LETTER_VALUES = [mp.mpf(v) for v in (0, 1, -1, 2, -3, 5, -6, 8)] + [mp.mpf(1) / 2, -mp.mpf(4) / 3]


def letters_of(*nodes):
    functions = {part.func for node in nodes for part in ast.walk(node)
                 if isinstance(part, ast.Call)}
    return {part.id for node in nodes for part in ast.walk(node)
            if isinstance(part, ast.Name) and part not in functions} - {"pi", "E", "e", "I"}


def special_letters(sides, name, letters, solutions):
    for condition in sorted({c for solution in solutions for c in solution["conditions"]}):
        pair, _ = relation(condition)
        if len(own := letters_of(*pair)) == 1 and own <= letters:
            edges = survey(lambda x, mode: gap(pair, {**dict.fromkeys(own, x)}, mode),
                           GRID[::6], SPECIAL[::5]).roots
            for value in [edge + d for edge in edges[:3] for d in (-1, 0, 1)]:
                yield {**dict.fromkeys(letters, LETTER_VALUES[3]), **dict.fromkeys(own, value)}
    for letter in letters:
        env = dict.fromkeys(letters, mp.mpf(0))
        at = lambda x: lambda value, mode: gap(sides, {**env, letter: value, name: x}, mode)
        for value in survey(at(0.7), GRID[::6], SPECIAL[::5]).roots:
            if attempt(at(mp.mpf(19) / 10), value, NEAR) == 0:
                yield {**env, letter: value}


def check_solve_parametric(args, text):
    equation, name = args
    sides, solutions = split(equation), json.loads(text)
    letters = letters_of(*sides) - {name}
    trials = list(product(LETTER_VALUES, repeat=len(letters)))
    if len(trials) > 14:
        alike = [trial for trial in trials if len(set(map(abs, trial))) == 1]
        trials = alike[:3] + random.Random(equation).sample(trials, 11)
    trials = [dict(zip(sorted(letters), trial)) for trial in trials]
    trials += special_letters(sides, name, letters, solutions)

    def allowed(solution, env):
        try:
            for condition in solution["conditions"]:
                pair, test = relation(condition)
                if not test(gap(pair, env, NEAR)):
                    return False
            return True
        except Undefined:
            return False

    points = (CIRCLE[::4], ANGLES) if re.search(r"(sin|cos|tan)\(", equation) else (
        GRID[::3], SPECIAL[::2])
    for env in trials:
        case = ", ".join(f"{letter} = {show(value)}" for letter, value in env.items())
        listed, everything = [], []
        for solution in solutions:
            if solution["value"] == name:
                everything.append(solution)
                for x in SPECIAL[::7] + [mp.sqrt(2)]:
                    point = {**env, name: x}
                    if allowed(solution, point) and not holds(sides, point, False):
                        return FALSE, f"{case}: {show(x)} does not solve it"
                continue
            local = dict(env)
            try:
                for letter, value in solution.get("where", {}).items():
                    local[letter] = number(value, env, real=True)
            except Undefined:
                pass
            if not allowed(solution, local):
                continue
            try:
                value = number(solution["value"], local, real=True)
            except Undefined:
                return FALSE, f"{case}: {solution['value']} is not real"
            period = number(solution["period"], env, real=True) if "period" in solution else None
            for k in range(-2, 3) if period else (0,):
                x = value + k * (period or 0)
                if not holds(sides, {**env, name: x}, "." in solution["value"]):
                    return FALSE, f"{case}: {solution['value']} is {show(x)}, not a solution"
            listed.append((value, period))
        rough = {letter: float(value) for letter, value in env.items()}
        found = survey(lambda x, mode: gap(sides, {**(rough if mode is ROUGH else env), name: x},
                                           mode), *points)

        def is_listed(root):
            return any(allowed(solution, {**env, name: root}) for solution in everything) or any(
                same(root, value) if period is None
                else abs((root - value) / period - mp.nint((root - value) / period)) < 1e-8
                for value, period in listed)

        if found.filled and everything:
            found = found._replace(filled=False)
        verdict, reason = compare(found, is_listed)
        if verdict != GOOD:
            return verdict, f"{case}: {reason}"
    return GOOD, ""


def trial_points(text, *functions):
    source = random.Random(text)
    points = [mp.mpf(source.uniform(*window)) for window in
              ((-1, 1), (0, 1), (0, 1), (1, 3), (-3, -1), (3, 9), (-9, -4), (0, 4), (9, 40),
               (1, 2), (-40, -9), (-3, 0), (5, 20), (-20, -5))]
    return [x for x in points if all(steady(function, x) for function in functions)]


def steady(function, x):
    values = []
    for digits in (60, 100):
        with mp.workdps(digits):
            values.append(attempt(function, x, PLAIN))
    return None not in values and same(*values, 1e-25)


# A decimal is written with 15 digits, and a sum of them may cancel some.
def agree(text, pairs, needed=2):
    tolerance = 1e-10 if "." in text else 1e-15
    checked = 0
    for x, expected, actual in pairs:
        if expected is None:
            continue
        if actual is None:
            return FALSE, f"undefined at {show(x)}, where it should be {show(expected)}"
        if not same(expected, actual, tolerance):
            return FALSE, f"{show(actual)} at {show(x)}, where it should be {show(expected)}"
        checked += 1
    return (GOOD, "") if checked >= needed else (UNCHECKED, "too few points where it is defined")


def curve(text, name):
    node = parse(text)
    return lambda x, mode: evaluate(node, {name: x}, mode)


def slope(function, x, order=1):
    try:
        return mp.diff(lambda t: function(t, PLAIN), x, order)
    except Undefined:
        return None


def check_derivative(args, text):
    expression, name, order = args
    if text is None:
        return check_evaluate([expression], text)
    function, result = curve(expression, name), curve(text, name)
    return agree(text, ((x, slope(function, x, order), attempt(result, x, PLAIN))
                 for x in trial_points(expression, function)))


# The y of the curve at x, next to `near`.
def height(sides, env, x, y, near):
    def off(value):
        return gap(sides, {**env, x: x_value, y: value}, PLAIN)

    x_value = env[x]
    try:
        root = mp.findroot(off, near, tol=1e-90, maxsteps=60)
        return root if not is_complex(root) and abs(root) < 1000 and abs(off(root)) < 1e-40 else None
    except (Undefined, ValueError, ZeroDivisionError):
        return None


def curve_points(sides, letters, x, y):
    source = random.Random(ast.dump(sides[0]))
    for _ in range(40):
        env = {letter: mp.mpf(source.uniform(0.5, 4)) for letter in letters}
        env[x] = mp.mpf(source.choice([source.uniform(-3, 3), source.uniform(0, 1), source.uniform(-12, 12)]))
        root = height(sides, env, x, y, mp.mpf(source.uniform(-5, 5)))
        if root is not None:
            yield env, root


def check_implicit_derivative(args, text):
    equation, x, y, order = args
    sides = split(equation)
    letters = sorted(letters_of(*sides) - {x, y})
    if text is None:
        for env, root in curve_points(sides, letters, x, y):
            if abs(mp.diff(lambda v: gap(sides, {**env, y: v}, PLAIN), root)) > 1e-20:
                return FALSE, f"y depends on x at x = {show(env[x])}, y = {show(root)}"
        return GOOD, ""
    result, step, pairs = parse(text), mp.mpf("1e-15"), []
    for env, root in curve_points(sides, letters, x, y):
        beside = [height(sides, {**env, x: env[x] + side * step}, x, y, root) for side in (-1, 1)]
        if None in beside or max(abs(each - root) for each in beside) > 1e-10:
            continue
        left, right = beside
        expected = (right - left) / (2 * step) if order == 1 else (right - 2 * root + left) / step**2
        try:
            actual = evaluate(result, {**env, y: root}, PLAIN)
        except Undefined:
            continue
        pairs.append((env[x], expected, actual))
        if len(pairs) == 6:
            break
    return agree("0.1", pairs)


def check_integral(args, text, agrees=None):
    expression, name, lower, upper = args
    function = curve(expression, name)
    if lower is None:
        if text is None or not text.endswith(" + C"):
            return FALSE, "it has no + C"
        primitive = curve(text[:-4], name)
        return agree(text, ((x, attempt(function, x, PLAIN), slope(primitive, x))
                     for x in trial_points(expression, function)))

    bounds = [{"oo": mp.inf, "-oo": -mp.inf}.get(b) or number(b) for b in (lower, upper)]
    low, high = sorted(bounds)
    sign = 1 if bounds[0] <= bounds[1] else -1
    marks = [low, high]
    for node in ast.walk(parse(expression)):
        parts = []
        if isinstance(node, ast.BinOp) and isinstance(node.op, (ast.Div, ast.Pow)):
            parts = [node.right if isinstance(node.op, ast.Div) else node.left]
        elif isinstance(node, ast.Call) and node.func.id in ("log", "sqrt", "abs", "tan"):
            inner = node.args[0]
            parts = [inner if node.func.id != "tan"
                     else ast.Call(ast.Name("cos"), [inner], [])]
        for part in parts:
            window = max(low, mp.mpf(-60)), min(high, mp.mpf(60))
            found = survey(lambda x, mode, part=part: evaluate(part, {name: x}, mode),
                           *between(*window))
            marks += found.roots + found.breaks
    marks = distinct([x for x in marks if low <= x <= high and abs(x) < mp.inf])
    marks = [-mp.inf] * (low == -mp.inf) + marks + [mp.inf] * (high == mp.inf)
    if low == high:
        marks = []

    reason, unsure = "", False
    for a, b in pairwise(marks):
        middle = (a + b) / 2 if abs(a) < mp.inf and abs(b) < mp.inf else (
            a + 1 if abs(a) < mp.inf else b - 1 if abs(b) < mp.inf else mp.mpf(0))
        if attempt(function, middle, EXACT) is None:
            reason = f"it is not real at {show(middle)}"
            break
        for end, inward in ((a, 1), (b, -1)):
            sizes = []
            for distance in (mp.mpf("1e-12"), mp.mpf("1e-24")):
                x = end + inward * distance if abs(end) < mp.inf else -inward / distance
                span = distance if abs(end) < mp.inf else 1 / distance
                sizes.append(abs(attempt(function, x, PLAIN) or 0) * span)
            if sizes[1] > sizes[0] * mp.mpf("0.2") and sizes[1] > mp.mpf("1e-60"):
                if abs(end) == mp.inf and re.search(r"(sin|cos)\(", expression):
                    unsure = True
                else:
                    reason = reason or f"it diverges at {show(end)}"
    if unsure and not reason:
        return UNCHECKED, "it oscillates"
    if text is None:
        return (GOOD, "") if reason else (FALSE, "it converges")
    if reason:
        return FALSE, reason
    with mp.workdps(40):
        value, error = mp.quad(lambda x: attempt(function, x, PLAIN) or 0, marks,
                               error=True) if marks else (mp.mpf(0), 0)
    if agrees is None:
        actual = attempt(lambda _, mode: number(text, real=True), 0, EXACT)
        is_right = actual is not None and same(actual, sign * value)
    else:
        is_right = agrees(sign * value)
    if is_right:
        return GOOD, ""
    if error > 1e-12:
        return UNCHECKED, "the numeric integral is not precise enough"
    return FALSE, f"it should be {show(sign * value)}"


def shows(text, value):
    answer = json.loads(text)
    shown, digits = mp.mpf(answer["value"]), answer["digits"]
    size = mp.floor(mp.log10(abs(shown))) if shown else 0
    return 3 <= digits <= 15 and abs(shown - value) < mp.mpf(10) ** (size - digits + 1)


def check_integral_numeric(args, text):
    return check_integral(args, text, None if text is None else lambda value: shows(text, value))


def check_evaluate_integrals(args, text):
    values, reasons = {}, []

    class Values(ast.NodeTransformer):
        def visit_Call(self, node):
            if node.func.id != "Integral":
                return self.generic_visit(node)
            name, found = f"integral{len(values)}", []
            # It never agrees, to hear when the value is not precise enough.
            kind, reason = check_integral([ast.unparse(each) for each in node.args], "",
                                          lambda value: found.append(value) or False)
            if kind == UNCHECKED or not found:
                reasons.append((kind, reason))
            values[name] = found[0] if found else mp.mpf(1)
            return ast.Name(name)

    outline = Values().visit(copy.deepcopy(parse(args[0])))
    for kind, reason in reasons:
        return (UNCHECKED, reason) if kind == UNCHECKED else (GOOD if text is None else FALSE, reason)
    if text is None:
        return FALSE, "every integral converges"
    value = evaluate(outline, values, Mode(mp, 1e-40, True))
    return (GOOD, "") if shows(text, value) else (FALSE, f"it should be {show(value)}")


def check_limit(args, text):
    expression, name, target, direction = args
    function = curve(expression, name)
    source = random.Random(expression)
    infinite = target in ("oo", "-oo")
    center = mp.mpf(0) if infinite else number(target)
    if infinite:
        sides = [1 if target == "oo" else -1]
        scales = [mp.mpf(10) ** k for k in (4, 8, 16, 32)]
    else:
        sides = [direction] if direction else [-1, 1]
        scales = [mp.mpf(10) ** -k for k in (3, 6, 12, 24)]
    with mp.workdps(180):
        tables = [[[attempt(function, center + side * scale * source.uniform(1, 2), PLAIN)
                    for _ in range(8)] for scale in scales] for side in sides]
        claim = None if text is None else mp.inf if text == "oo" else (
            -mp.inf if text == "-oo" else number(text, real=True))
    # The limit is that of the points where the function has a value.
    tables = [table for table in tables if any(y is not None for row in table[1:] for y in row)]
    if not tables:
        return (GOOD if text is None else FALSE), "it is not defined around the target"
    if any(y is None for table in tables for row in table[1:] for y in row):
        return UNCHECKED, "it is not defined at every point next to the target"

    def tends(table, value):
        if abs(value) == mp.inf:
            lows = [min(y * mp.sign(value) for y in row) for row in table]
            if lows[-1] <= 0:
                return False
            return True if lows[1] < lows[2] < lows[3] and lows[3] > 10 else None
        errors = [max(abs(y - value) for y in row) for row in table]
        if errors[3] < 1e-12 * (1 + abs(value)):
            return True
        if errors[3] > 0.3 * min(errors[:2]) or errors[3] > 0.9 * errors[2]:
            return False
        return True if errors[3] < 1e-2 * (1 + abs(value)) else None

    if text is not None:
        for table in tables:
            verdict = tends(table, claim)
            if verdict is None:
                return UNCHECKED, "it moves too slowly"
            if not verdict:
                return FALSE, f"it takes the value {show(table[3][0])} near the target"
        return GOOD, ""
    guesses = [mp.inf, -mp.inf] + [table[3][0] for table in tables]
    if any(all(tends(table, guess) for table in tables) for guess in guesses):
        return FALSE, f"it tends to {show(tables[0][3][0])}"
    return GOOD, ""


def check_series(args, text):
    expression, name, center, order = args
    match = re.fullmatch(r"(?:(.*) \+ )?O\((.*)\)", text)
    if not match:
        return FALSE, "it has no remainder"
    function, partial = curve(expression, name), curve(match[1] or "0", name)
    around = number(center)
    if not same(curve(match[2], name)(around + 2, PLAIN), 2**order):
        return FALSE, f"the remainder is not O(h**{order})"
    ratios = []
    with mp.workdps(200):
        for side in (1, -1):
            for size in (mp.mpf("1e-6"), mp.mpf("1e-12")):
                y = attempt(function, around + side * size, PLAIN)
                if y is None:
                    return UNCHECKED, "it is not defined next to the point"
                ratios.append(abs(y - partial(around + side * size, PLAIN)) / size**order)
    if any(near > 1e5 and near > 100 * far for far, near in (ratios[:2], ratios[2:])):
        return FALSE, f"the difference is not O(h**{order})"
    return GOOD, ""


def rank(rows):
    rows, result = [list(row) for row in rows], 0
    for column in range(len(rows[0]) if rows else 0):
        pivot = next((r for r in range(result, len(rows)) if rows[r][column]), None)
        if pivot is None:
            continue
        rows[result], rows[pivot] = rows[pivot], rows[result]
        for r in range(result + 1, len(rows)):
            factor = rows[r][column] / rows[result][column]
            rows[r] = [a - factor * b for a, b in zip(rows[r], rows[result])]
        result += 1
    return result


def check_solve_linear_system(args, text):
    system, names = [split(part) for part in args[0].split(";")], args[1].split(",")
    exact = lambda value: Fraction(mp.nstr(value, 40)).limit_denominator(10**6)
    rows = []
    for sides in system:
        at = lambda chosen: gap(sides, {n: mp.mpf(n == chosen) for n in names}, EXACT)
        constant = at(None)
        rows.append([exact(at(n) - constant) for n in names] + [exact(-constant)])
    known = rank([row[:-1] for row in rows])
    solvable = known == rank(rows)
    if text is None:
        return (FALSE, "it has solutions") if solvable else (GOOD, "")
    if not solvable:
        return FALSE, "it has no solution"
    solution = json.loads(text)
    free = [n for n in names if solution[n] == n]
    if len(free) != len(names) - known:
        return MISSING, f"it has {len(names) - known} free variables, not {len(free)}"
    env = {n: mp.mpf(7 * i + 3) / 11 for i, n in enumerate(free)}
    env = {n: number(solution[n], env) for n in names}
    if all(holds(sides, env, "." in text) for sides in system):
        return GOOD, ""
    return FALSE, "it does not solve the system"


def check_solve_nonlinear_system(args, text):
    system, names = [split(part) for part in args[0].split(";")], args[1].split(",")
    solutions = json.loads(text)

    def values_of(solution, env):
        free = {n: env[n] for n in names if solution[n] == n}
        return {n: number(solution[n], free, real=True) for n in names}

    for solution in solutions:
        for trial in (0.7, 2.3, -1.9):
            try:
                env = values_of(solution, {n: mp.mpf(trial) for n in names})
            except Undefined:
                continue
            if not all(holds(sides, env, "." in str(solution)) for sides in system):
                return FALSE, f"{solution} does not solve it"
            if not any(solution[n] == n for n in names):
                break

    def both(point, mode):
        return [gap(sides, dict(zip(names, point)), mode) for sides in system]

    def newton(point, mode, steps, step):
        for _ in range(steps):
            f = both(point, mode)
            columns = []
            for i in range(2):
                moved = list(point)
                moved[i] += step
                columns.append([(a - b) / step for a, b in zip(both(moved, mode), f)])
            (a, c), (b, d) = columns
            determinant = a * d - b * c
            if determinant == 0:
                raise Undefined
            point = [point[0] - (d * f[0] - b * f[1]) / determinant,
                     point[1] - (a * f[1] - c * f[0]) / determinant]
        return point

    source = random.Random(args[0])
    for _ in range(80):
        start = [source.uniform(-1, 1) * source.choice((1, 4, 12)) for _ in range(2)]
        try:
            point = newton(start, ROUGH, 25, 1e-7)
            if not max(map(abs, both(point, ROUGH))) < 1e-7 or max(map(abs, point)) > 1e6:
                continue
            for steps in (7, 60):
                point = newton([mp.mpf(value) for value in point], PLAIN, steps, mp.mpf("1e-30"))
                size = max(map(abs, both(point, PLAIN)))
                if size < 1e-30 or size > 1e-10:
                    break
            if size > 1e-30:
                continue
        except (Undefined, OverflowError, ZeroDivisionError):
            continue
        env = dict(zip(names, point))
        for solution in solutions:
            try:
                listed = values_of(solution, env)
            except Undefined:
                continue
            if all(same(env[n], listed[n], 1e-8) for n in names):
                break
        else:
            return MISSING, ", ".join(f"{n} = {show(env[n])}" for n in names) + " is missing"
    return GOOD, ""


def matrix(text):
    if text.count(";") != 2:
        raise Unreadable(text)
    rows, columns, values = text.split(";")
    values, columns = [rational(parse(value)) for value in values.split(",")], int(columns)
    if len(values) != int(rows) * columns:
        raise Unreadable(text)
    return [values[i * columns:(i + 1) * columns] for i in range(int(rows))]


def check_matrix_op(args, text):
    operation, a, b = args
    a, b = matrix(a), matrix(b) if b else None
    times = lambda p, q: [[sum(x * y for x, y in zip(row, column)) for column in zip(*q)]
                          for row in p]
    if operation == "inverse":
        if text is None:
            return (FALSE, "it has an inverse") if rank(a) == len(a) else (GOOD, "")
        identity = [[Fraction(i == j) for j in range(len(a))] for i in range(len(a))]
        good = times(a, matrix(text)) == identity
    elif text is None:
        good = False
    elif operation == "determinant":
        good = determinant(a) == rational(parse(text))
    elif operation == "transpose":
        good = matrix(text) == [list(row) for row in zip(*a)]
    elif operation == "add":
        good = matrix(text) == [[x + y for x, y in zip(p, q)] for p, q in zip(a, b)]
    else:
        good = matrix(text) == times(a, b)
    return (GOOD, "") if good else (FALSE, "the result is another one")


def check_eigen(args, text):
    rows, found = matrix(args[0]), json.loads(text)
    size, exact = len(rows), "." not in text
    tolerance = mp.mpf("1e-25") if exact else mp.mpf("1e-9")
    less = lambda x: [[a - x * (i == j) for j, a in enumerate(row)] for i, row in enumerate(rows)]
    polynomial = lambda x: rational(parse(re.sub(r"\bt\b", f"({x})", found["polynomial"])))
    if any(polynomial(x) != determinant(less(Fraction(x))) for x in range(-size, size + 1)):
        return FALSE, "the characteristic polynomial is another one"
    values = [(number(each["value"]), each["multiplicity"], each["vectors"]) for each in found["eigenvalues"]]
    if sum(times for _, times, _ in values) != size:
        return MISSING, "the eigenvalues are not as many as the rows"
    for x in (mp.mpf("0.37"), mp.mpf("-2.71")):
        product = mp.fprod((value - x) ** times for value, times, _ in values)
        exactly = mp.mpf(determinant(less(Fraction(str(x)))).numerator) / determinant(less(Fraction(str(x)))).denominator
        if abs(product - exactly) > tolerance * (1 + abs(exactly)):
            return FALSE, "an eigenvalue or its multiplicity is wrong"
    real = [mp.re(value) for value, _, _ in values if abs(mp.im(value)) < tolerance]
    if real != sorted(real) or any(abs(mp.im(value)) > tolerance for value, _, _ in values[:len(real)]):
        return FALSE, "they are not in order"
    for value, _, vectors in values:
        vectors = [[mp.mpmathify(number(entry)) for entry in vector] for vector in vectors]
        for vector in vectors:
            largest = max(map(abs, vector))
            if largest == 0 or any(
                    abs(mp.fsum(mp.mpf(a.numerator) / a.denominator * x for a, x in zip(row, vector)) - value * y)
                    > tolerance * largest * 1000 for row, y in zip(rows, vector)):
                return FALSE, f"a vector of {show(value)} does not meet its equation"
        shifted = mp.matrix([[mp.mpf(a.numerator) / a.denominator - value * (i == j) for j, a in enumerate(row)]
                             for i, row in enumerate(rows)])
        nullity = sum(abs(x) < 1e-9 for x in mp.svd_c(shifted, compute_uv=False))
        independent = sum(abs(x) > 1e-9 for x in mp.svd_c(
            mp.matrix(vectors + [[0] * size] * (size - len(vectors))), compute_uv=False))
        if independent != len(vectors):
            return FALSE, f"the vectors of {show(value)} are not independent"
        if nullity != len(vectors):
            return MISSING, f"{show(value)} has {nullity} independent vectors"
    if found["diagonalizable"] != (sum(len(vectors) for *_, vectors in values) == size):
        return FALSE, "whether it is diagonalizable is wrong"
    return GOOD, ""


def determinant(rows):
    if not rows:
        return 1
    return sum((-1) ** j * a * determinant([row[:j] + row[j + 1:] for row in rows[1:]])
               for j, a in enumerate(rows[0]) if a)


def check_evaluate(args, text):
    expression = args[0]
    if "x" in names_of(parse(expression)):
        if text is None:
            points = [attempt(curve(expression, "x"), x, EXACT) for x in trial_points(expression)]
            return (GOOD, "") if set(points) == {None} else (FALSE, "it is defined")
        function, result = curve(expression, "x"), curve(text, "x")
        return agree(text, ((x, attempt(function, x, PLAIN), attempt(result, x, PLAIN))
                     for x in trial_points(expression, function)))
    return check_value(expression, {}, text)


def check_value(expression, env, text):
    try:
        expected = number(expression, env)
    except Undefined:
        # SymEngine cancels x/x while it reads, as docs/SYNTAX.md says.
        return (GOOD, "") if text is None else (
            UNCHECKED if env else FALSE, "it is undefined as typed")
    if text is None:
        return FALSE, "it is defined"
    if same(expected, number(text), 1e-10 if "." in text else 1e-25):
        return GOOD, ""
    return FALSE, f"it should be {show(expected)}"


def check_substitute(args, text):
    expression, name, value = args
    return check_value(expression, {name: number(value)}, text)


def check_evaluate_digits(args, text):
    expression, digits = args
    if text is None:
        return check_value(expression, {}, text)
    expected, actual = number(expression), mp.mpf(text)
    unit = mp.mpf(10) ** (mp.floor(mp.log10(abs(expected))) + 1 - digits) if expected else 0
    if abs(expected - actual) <= 0.6 * unit:
        return GOOD, ""
    return FALSE, f"it should be {mp.nstr(expected, digits)}"


def check_equivalent(args, text):
    a, b, name = args
    f, g, answer = curve(a, name), curve(b, name), json.loads(text)
    values = [(attempt(f, x, EXACT), attempt(g, x, EXACT)) for x in trial_points(a + b, f, g)]
    if len(values) < 2:
        return UNCHECKED, "too few points where both are defined"
    if answer["equivalent"] != all(same(p, q, 1e-30) for p, q in values):
        return FALSE, "they are different" if answer["equivalent"] else "they are the same"
    if re.search(r"sqrt|log|/\d+\)", a + b):
        return GOOD, ""
    listed = [nice(number(value)) if "." in value else number(value) for value in answer["differ_at"]]
    one_sided = lambda x: (attempt(f, x, NEAR) is None) != (attempt(g, x, NEAR) is None)
    for x in listed:
        if not one_sided(x):
            return FALSE, f"they do not differ at {show(x)}"
    if answer["equivalent"]:
        for x in SPECIAL:
            if one_sided(x) and not any(same(x, y) for y in listed):
                return MISSING, f"they differ at {show(x)}"
    return GOOD, ""


# The call without a method that gives the same result.
def plain_call(function, args):
    if function == "determinant_method":
        return "matrix_op", ("determinant", args[0], None)
    return function.removesuffix("_method"), args[:-1]


def with_determinants(text):
    return re.sub(r"det\(Matrix\((\[\[.*?\]\])\)\)", lambda m: f"({determinant(rows_of(m[1]))})", text)


def rows_of(text):
    return [[rational(entry) for entry in row.elts] for row in parse(text).elts]


def same_number(before, after):
    return check_value(before, {}, after)


# It is true when each of the equations has an answer, and no root that is not one.
def has_these_roots(text, name, answers):
    reached = set()
    for equation in text.split(", "):
        sides = split(equation)
        here = {i for i, answer in enumerate(answers) if solves(sides, {name: number(answer)}, name, "." in answer)}
        roots = polynomial_roots(sides, name)
        if not here or (roots and name in names_of(sides[0]) | names_of(sides[1]) and len(roots.roots) != len(here)):
            return FALSE, f"{equation} does not have those roots"
        reached |= here
    return (GOOD, "") if len(reached) == len(answers) else (FALSE, f"{text} loses a root")


def check_solve_step(step, steps, args, result):
    before, after = step["before"], step["after"]
    if step["rule"] == "identify_coefficients":
        a, b, c = (part.partition(" = ")[2] for part in after.split(", "))
        gap_is = f"({before.partition('=')[0]}) - ({before.partition('=')[2]}) - (({a})*x**2 + ({b})*x + ({c}))"
        return check_evaluate([gap_is.replace(args[1], "x")], "0")
    if "=" not in before:
        kind, reason = same_number(before, "0" if "=" in after else after) if "=" not in after else (GOOD, "")
        return kind, reason
    for text in (before, after):
        kind, reason = has_these_roots(text, args[1], json.loads(result))
        if kind != GOOD:
            return kind, reason
    return GOOD, ""


def check_matrix_op_step(step, steps, args, result):
    before, after = (with_determinants(step[side]) for side in ("before", "after"))
    if "Matrix" not in after:
        return same_number(before, after)
    rows, data = rows_of(after[7:-1]), step["data"]
    start = rows_of(re.search(r"Matrix\((.*?\]\])\)", step["before"])[1])
    if step["rule"] == "repeat_columns":
        expected = [row + row[:data["columns"] - 1] for row in start]
    else:
        i, j = data["row"] - 1, data["with"] - 1
        expected = [list(row) for row in start]
        if step["rule"] == "swap_rows":
            expected[i], expected[j] = expected[j], expected[i]
        else:
            factor = rational(parse(data["factor"]))
            expected[i] = [a + factor * b for a, b in zip(start[i], start[j])]
    return (GOOD, "") if rows == expected else (FALSE, "other rows")


def limit_args(text):
    parts = text[6:-1].split(", ")
    side = 0 if parts[-2].isidentifier() and parts[-2] != "oo" else int(parts.pop())
    return ", ".join(parts[:-2]), parts[-2], parts[-1], side


def near_points(target, side):
    source = random.Random(target)
    if target in ("oo", "-oo"):
        return [mp.mpf(source.uniform(50, 90)) * (1 if target == "oo" else -1) for _ in range(4)]
    return [number(target) + (side or 1) * mp.mpf(source.uniform(0.001, 0.02)) for _ in range(4)]


def check_limit_step(step, steps, args, result):
    before, after = step["before"], step["after"]
    if step["rule"] == "indeterminate_form":
        infinite = r"(oo|\(-oo\)|-oo)"
        if not re.fullmatch(rf"0/0|{infinite}/{infinite}|0\*{infinite}|oo - oo|1\*\*{infinite}|0\*\*0|oo\*\*0", after):
            return FALSE, "it is not an indeterminate form"
        following = steps[steps.index(step) + 1]["before"]
        return (GOOD, "") if following in (before, limit_args(before)[0]) else (FALSE, "the next step is about another limit")
    if not before.startswith("Limit("):
        return check_evaluate([before], after)
    f, *at = limit_args(before)
    if not after.startswith("Limit("):
        return check_limit((f, *at), after)
    g, *there = limit_args(after)
    if at[:2] != there[:2] or (at[2] != there[2] and step["rule"] != "one_sided_domain"):
        return FALSE, "another target"
    points = near_points(at[1], there[2])
    if step["rule"] == "lhopital_rule":
        data, name = step["data"], at[0]
        pairs = [(f, f"({data['numerator']})/({data['denominator']})"),
                 (g, f"({data['numerator_derivative']})/({data['denominator_derivative']})")]
        for part in ("numerator", "denominator"):
            function, derivative = curve(data[part], name), curve(data[f"{part}_derivative"], name)
            kind, reason = agree("", ((x, slope(function, x), attempt(derivative, x, PLAIN)) for x in points))
            if kind != GOOD:
                return kind, reason
    else:
        pairs = [(f, g)]
    for one, other in pairs:
        kind, reason = agree("", ((x, attempt(curve(one, at[0]), x, PLAIN), attempt(curve(other, at[0]), x, PLAIN)) for x in points))
        if kind != GOOD:
            return kind, reason
    return GOOD, ""


def check_integral_step(step, steps, args, result):
    before, after = (re.sub(r" \+ C$", "", step[side]) for side in ("before", "after"))
    integral = re.compile(r"Integral\((.*), (\w+)\)$")
    if step["rule"] in ("partial_fractions_form", "clear_denominators", "find_coefficients"):
        found = next(each["after"] for each in steps[steps.index(step):] if each["rule"] == "find_coefficients")
        values = {part[0]: f"({part[4:]})" for part in found.split(", ")} | {"u": "x"}
        equations = {"partial_fractions_form": [f"{before} = {after}"], "clear_denominators": [before, after],
                     "find_coefficients": [before]}[step["rule"]]
        for equation in equations:
            left, right = (re.sub(r"\b[A-Zu]\b", lambda m: values.get(m[0], m[0]), side) for side in equation.split(" = "))
            kind, reason = check_evaluate([right], left)
            if kind != GOOD:
                return kind, reason
        return GOOD, ""
    if step["rule"] == "change_variable":
        scale, outer = after.split("Integral(", 1)
        outer, name = outer[:-1].rsplit(", ", 1)
        _, inner = before.split(" = ", 1)
        scale = scale.rstrip("*") or "1"
        inner_curve, outer_curve = curve(inner, "x"), curve(f"({'-1' if scale == '-' else scale})*({outer})", name)
        integrands = [args[0]] + [found[1] for each in steps if (found := integral.match(each["before"]))]
        for text in integrands:
            whole = curve(text, "x")
            try:
                points = trial_points(text, whole, inner_curve)
                pairs = [(x, attempt(whole, x, PLAIN), attempt(outer_curve, attempt(inner_curve, x, PLAIN), PLAIN)
                          * slope(inner_curve, x)) for x in points]
            except (Unreadable, TypeError):
                continue
            if agree(text, pairs)[0] == GOOD:
                return GOOD, ""
        return FALSE, "it is not the integrand of any integral"
    if before.startswith("Limit("):
        return check_limit(limit_args(before), after)
    found = integral.match(before)
    if found and step["rule"] != "cyclic_by_parts":
        return check_integral((found[1], found[2], None, None), after + " + C")
    if found:
        direct, _, rest = after.partition("Integral(")
        sign, _, scale = direct.rstrip("*").rpartition(" - ")
        again = curve(f"(1 + {scale or '1'})*({found[1]})", found[2])
        return agree(sign, ((x, attempt(again, x, PLAIN), slope(curve(sign, found[2]), x))
                            for x in trial_points(found[1], again)))
    name = "u" if re.search(r"\bu\b", before + after) else "x"
    if step["rule"] == "join_constant" or "+ C" in step["before"]:
        a, b = curve(before, name), curve(after, name)
        return agree(before + after, ((x, slope(a, x), slope(b, x)) for x in trial_points(before, a, b)))
    return check_evaluate([re.sub(r"\bu\b", "x", before)], re.sub(r"\bu\b", "x", after))


def check_method(function, args, text):
    plain, known = plain_call(function, args)
    if text is None:
        return CHECKS[plain](known, None)
    answer = json.loads(text)
    result, steps = answer["result"], answer["steps"]
    verdict, reason = CHECKS[plain](known, result)
    if verdict in FAILURES:
        return verdict, reason
    if not steps:
        return FALSE, "it has no steps"
    for step in steps:
        kind, fault = globals()[f"check_{plain}_step"](step, steps, known, result)
        if kind in (FALSE, MISSING):
            return FALSE, f"{step['rule']}, {step['before']} -> {step['after']}: {fault}"
        if kind == UNCHECKED:
            verdict, reason = UNCHECKED, f"{step['rule']}, {step['before']} -> {step['after']}: {fault}"
    last = [step for step in steps if step["rule"] != "verify_solution"][-1]["after"]
    ends = (sorted(part.partition(" = ")[2] for part in last.split(", ")) == sorted(json.loads(result))
            if plain == "solve" else last == result)
    return (verdict, reason) if ends else (FALSE, f"the steps end in {last}")


def check_solve_method(args, text):
    return check_method("solve_method", args, text)


def check_determinant_method(args, text):
    return check_method("determinant_method", args, text)


def check_limit_method(args, text):
    return check_method("limit_method", args, text)


def check_integral_method(args, text):
    return check_method("integral_method", args, text)


CHECKS = {name[6:]: check for name, check in list(globals().items())
          if name.startswith("check_")}
CAN_FAIL = {"derivative", "implicit_derivative", "integral", "integral_numeric", "evaluate_integrals", "limit", "matrix_op",
            "solve_linear_system", "evaluate", "substitute",
            "evaluate_digits", "study", "ode_solve", "series_convergence", "limit_method", "integral_method"}


def judge(function, args, status, text):
    if status == NOT_IMPLEMENTED:
        return UNSOLVED, text
    if status in (DOMAIN_ERROR, DIVISION_BY_ZERO) and function in CAN_FAIL:
        text = None
    elif status != OK:
        return ERROR, text
    elif re.search(r"\b(nan|inf|zoo)\b", text):
        return FALSE, "it is not a number"
    try:
        return CHECKS[function](args, text)
    except Unreadable as error:
        return FALSE, f"it cannot be read: {error}"
    except Exception as error:
        return UNCHECKED, f"{type(error).__name__}: {error}"


def nonzero(r, limit=6):
    return r.choice([n for n in range(-limit, limit + 1) if n])


def coefficient(value):
    value = Fraction(value)
    return str(value) if value.denominator == 1 else f"({value})"


def poly(coefficients, name="x"):
    text = ""
    for k in range(len(coefficients) - 1, -1, -1):
        c = Fraction(coefficients[k])
        if c == 0:
            continue
        unit = "" if k == 0 else name if k == 1 else f"{name}**{k}"
        size = coefficient(abs(c))
        body = size if not unit else unit if abs(c) == 1 else f"{size}*{unit}"
        text += (" - " if c < 0 else " + ") + body if text else ("-" if c < 0 else "") + body
    return text or "0"


def line(r, limit=5):
    return poly([r.randint(-limit, limit), nonzero(r, 3)])


def quadratic(r):
    return poly([r.randint(-6, 6), r.randint(-5, 5), nonzero(r, 3)])


def planted(r, degree):
    p, root = [Fraction(nonzero(r, 2))], Fraction(0)
    for _ in range(degree):
        if r.random() < 0.7:
            root = Fraction(r.randint(-5, 5), r.choice((1, 1, 1, 2, 3)))
        p = poly_mul(p, [-root * root.denominator, Fraction(root.denominator)])
    return poly(p)


def in_decimals(r):
    p = [Fraction(nonzero(r, 8), 4)]
    for _ in range(r.randint(1, 4)):
        p = poly_mul(p, r.choice([[Fraction(r.randint(-20, 20), 10), 1], [Fraction(1, 5), 0, 1]]))
    p[0] += r.choice([0, 0, Fraction(3, 10)])
    return re.sub(r"\((\d+)/(\d+)\)", lambda m: str(Decimal(m[1]) / Decimal(m[2])), poly(p))


def algebraic(r):
    n, m, k = r.randint(-6, 9), nonzero(r), r.randint(2, 7)
    a, b = r.randint(-5, 5), nonzero(r, 5)
    return r.choice([
        lambda: (planted(r, r.randint(1, 5)), "0"),
        lambda: (quadratic(r), line(r)),
        lambda: (poly([r.randint(-4, 4) for _ in range(r.randint(3, 4))] + [1]), str(n)),
        lambda: (f"({planted(r, 2)})/({planted(r, 1)})", str(n)),
        lambda: (f"({poly(poly_mul([-a, 1], [-b, 1]))})/({poly([-a, 1])})",
                 r.choice([str(n), str(a - b), "0"])),
        lambda: (f"x**{k}/x**{r.randint(1, 3)}", str(r.choice([0, n]))),
        lambda: (f"{m}/({line(r)}) + {k}/({line(r)})", str(n)),
        lambda: (f"1/(1/({line(r)}))", str(n)),
        lambda: (f"sqrt({line(r)})", line(r)),
        lambda: (f"sqrt({line(r)}) {r.choice('+-')} sqrt({line(r)})", str(n)),
        lambda: (f"sqrt({quadratic(r)})", r.choice([line(r), str(n)])),
        lambda: (f"sqrt({line(r)})**2", r.choice([line(r), str(n)])),
        lambda: (f"({line(r)})*sqrt({line(r)})", "0"),
        lambda: (f"x**({r.randint(1, 5)}/{k})", str(n)),
        lambda: (f"({line(r)})**({r.choice(['1/3', '2/3', '3/2', '-1/2', '2/5'])})", str(n)),
        lambda: (f"abs({line(r)})", r.choice([line(r), str(n)])),
        lambda: (f"abs({line(r)}) {r.choice('+-')} abs({line(r)})", str(n)),
        lambda: (f"abs({quadratic(r)})", r.choice([line(r), str(n)])),
        lambda: (f"abs(x)/x", str(r.choice([1, -1, n]))),
        lambda: (f"sqrt({k * k * 2})*x", f"{k}*sqrt(2)*x + {n}"),
        lambda: (f"x**2 - sqrt({k})*x", str(n)),
        lambda: (f"{k / 4}*x**2 + {a}*x", f"{n / 5}"),
        lambda: (in_decimals(r), "0"),
        lambda: (in_decimals(r), "0"),
        lambda: (f"x**2 - {k}*x", r.choice(["10**10", "10**20"])),
        lambda: (f"{10**k + 1}*sqrt(x)", f"x + {10**k}"),
        lambda: (f"(x - {k})/(x**2 - {k * k})", str(r.choice([0, n]))),
        lambda: (f"x**{r.randint(4, 6)} - {k}*x**2", str(r.choice([0, n]))),
    ])()


def transcendental(r):
    n, m, k = r.randint(-6, 9), nonzero(r), r.randint(2, 7)
    base = r.choice(["2", "3", "5", "10", "(1/2)"])
    p, q = r.randint(-3, 9), r.randint(1, 9)
    return r.choice([
        lambda: (f"{base}**({line(r)})", str(n)),
        lambda: (f"{base}**(2*x) - {p + q}*{base}**x + {p * q}".replace("+ -", "- "), "0"),
        lambda: (f"{base}**({line(r)})", f"{r.choice([base, '4', '3'])}**({line(r)})"),
        lambda: (f"exp({line(r)})", str(n)),
        lambda: (f"exp(x) + {k}*exp(-x)", str(n)),
        lambda: (f"log({line(r)})", str(r.randint(-3, 3))),
        lambda: (f"log({line(r)}) + log({line(r)})", r.choice(["0", f"log({k})"])),
        lambda: (f"log({line(r)}) - log({line(r)})", r.choice(["0", "1", f"log({k})"])),
        lambda: (f"log(x)**2 - {p + q}*log(x) + {p * q}".replace("+ -", "- "), "0"),
        lambda: (f"log(x**2 + {k})", f"log({k * 2}*x)"),
        lambda: (f"log({quadratic(r)}, {k})", str(r.randint(0, 2))),
        lambda: (f"x*({base}**x - 1)/x", "0"),
        lambda: (f"x*exp({r.choice(['x', '-x', '2*x'])})", r.choice(["0", f"{n}/4"])),
        lambda: (f"({line(r)})*exp(x)", "0"),
        lambda: (f"({line(r)})*log({line(r)})", "0"),
        lambda: (in_decimals(r).replace("x", f"{base}**x"), "0"),
        lambda: (in_decimals(r).replace("x", "log(x)"), "0"),
        lambda: ("exp(x)", line(r)),
        lambda: ("log(x)", line(r)),
        lambda: (f"x*log(x)", f"{n}/3"),
        lambda: (f"x**2", f"{k}**x"),
        lambda: ("sqrt(x) + sin(x)", str(n)),
        lambda: ("cos(x)", line(r)),
        lambda: (f"atan({line(r)})", str(r.choice([0, 1, 2]))),
        lambda: (f"exp(sqrt(x))", str(n)),
        lambda: (f"sqrt(log(x) + {k})", str(r.randint(-1, 4))),
        lambda: (f"abs(log(x))", str(r.randint(-1, 3))),
    ])()


def equation(r):
    return " = ".join(r.choice([algebraic, algebraic, transcendental])(r))


def trigonometric(r):
    f, g = r.choice(["sin", "cos", "tan"]), r.choice(["sin", "cos"])
    nice_value = r.choice(["0", "1", "-1", "1/2", "-1/2", "sqrt(2)/2", "sqrt(3)/2",
                           "-sqrt(3)/2", "1/3", "2", "sqrt(3)"])
    angle = r.choice(["x", "x", "2*x", "3*x", "x/2", "2*x + pi/3", "x - pi/4"])
    a, b, c = nonzero(r, 4), nonzero(r, 4), r.randint(-4, 4)
    k = r.randint(2, 4)
    return r.choice([
        lambda: f"{f}({angle}) = {nice_value}",
        lambda: f"{a}*{f}({angle}) + {b} = {c}",
        lambda: f"{poly([c, b, a]).replace('x', f'{g}(x)')} = 0",
        lambda: f"{f}({angle})**2 = {r.choice(['1/4', '1/2', '3/4', '1', '3'])}",
        lambda: f"{a}*sin(x) + {b}*cos(x) = 0",
        lambda: f"{a}*sin(x) + {b}*cos(x) = {c}",
        lambda: f"sin(x) + cos(x) = {r.choice(['1', '-1', 'sqrt(2)', '0', '2'])}",
        lambda: f"{g}({k}*x) = {r.choice(['sin', 'cos'])}(x)",
        lambda: f"{g}({k}*x) = {g}({k + 1}*x)",
        lambda: f"{a}*sin(x)**2 + {b}*cos(x) = {c}",
        lambda: f"{f}(x)*{g}(x) = {r.choice(['0', '1/2', '1/4'])}",
        lambda: f"{g}(x)/(1 - {r.choice(['sin', 'cos'])}(x)) = {r.choice(['0', '1', '-1'])}",
        lambda: f"tan(x) = {a}*sin(x)",
        lambda: f"tan(x)**2 - {k}*tan(x) = 0",
        lambda: f"tan({k}*x) = tan(x)",
        lambda: f"abs({g}(x)) = {nice_value}",
        lambda: f"sqrt({g}(x)) = {nice_value}",
        lambda: f"exp({g}(x)) = {r.choice(['1', '2', 'E', '1/2'])}",
        lambda: f"{k}**{g}(x) = {r.choice(['1', '2', '1/2'])}",
        lambda: f"exp({g}(x)) = {k} - {g}(x)",
        lambda: f"log({g}(x)) = {r.choice(['0', '-1', '1'])}",
        lambda: f"{in_decimals(r).replace('x', f'{g}(x)')} = 0",
        lambda: f"{k / 10}*{f}(x) + {k / 5}*{f}(x) = {3 * k / 10:.1f}",
        lambda: f"sin(x)*cos(x)/cos(x) = {nice_value}",
        lambda: f"sin(x)**3 = {r.choice(['cos(x)', 'sin(x)', '1/8'])}",
    ])()


def studied(r):
    n, m, k = nonzero(r), r.randint(1, 5), r.randint(1, 3)
    a, b = r.randint(-4, 4), r.randint(-4, 4)
    trig = trigonometric(r).split(" = ")[0]
    return r.choice([
        lambda: planted(r, r.randint(1, 5)),
        lambda: planted(r, r.randint(2, 4)),
        lambda: f"({planted(r, r.randint(0, 3))})/({planted(r, r.randint(1, 2))})",
        lambda: f"({planted(r, r.randint(1, 3))})/({quadratic(r)})",
        lambda: f"({poly(poly_mul([-a, 1], [-b, 1]))})/({poly([-a, 1])})",
        lambda: f"{n}/({line(r)}) + {line(r)}",
        lambda: f"abs({line(r)})/({line(r)})",
        lambda: f"abs(x - {m})/(x - {m}) + {line(r)}",
        lambda: f"abs({quadratic(r)})",
        lambda: f"abs({line(r)}) {r.choice('+-')} abs({line(r)})",
        lambda: f"sqrt({quadratic(r)})",
        lambda: f"({line(r)})*sqrt({line(r)})",
        lambda: f"x*sqrt({m * m} - x**2)",
        lambda: f"sqrt({line(r)})/({line(r)})",
        lambda: f"x**({r.choice(['1/3', '2/3', '4/3', '5/3', '3/2', '1/2', '-1/3'])}) + {line(r)}",
        lambda: f"x**({r.choice(['1/3', '2/3'])})*({line(r)})",
        lambda: f"({line(r)})*exp({nonzero(r, 3)}*x)",
        lambda: f"x**{k}*exp(-x)",
        lambda: f"exp({quadratic(r)})",
        lambda: f"exp(x)/({line(r)})",
        lambda: f"{n}/(1 + {m}*exp({nonzero(r, 2)}*x))",
        lambda: f"exp({n}/x)",
        lambda: f"1/(1 + exp({n}/x))",
        lambda: f"x**{k}*log(x)",
        lambda: f"log(x)/x**{k}",
        lambda: f"log({quadratic(r)})",
        lambda: f"{line(r)} + {n}*log(x)",
        lambda: f"atan({line(r)})",
        lambda: f"atan({n}/x)",
        lambda: f"asin({line(r, 2)})",
        lambda: trig, lambda: trig, lambda: trig,
        lambda: f"{r.choice(['sec', 'csc', 'cot'])}({r.choice(['x', '2*x', 'x/2'])})",
        lambda: f"sin({m} - {k}*x)",
        lambda: f"{in_decimals(r)}",
    ])()


def series_term(r):
    a, b, m = r.randint(1, 5), r.randint(-4, 6), r.randint(1, 4)
    p = r.choice(["1/2", "1", "2", "3", "3/2", "1/3", "4/3", "5/4"])
    shifted = f"({a}*n {b:+d})"
    base = r.choice(["1/2", "2/3", "3/2", str(m), f"{m}/{a}", "1/3", "E/3", "pi/3", "sqrt(2)/2"])
    term = r.choice([
        f"1/n**({p})", f"1/{shifted}**({p})", f"{shifted}/(n**{m} + {a})", f"{shifted}/({a}*n**2 - {m})", f"n**{m}*({base})**n",
        f"({base})**n", f"{a}*({base})**(n {b:+d})", f"({base})**n/n**({p})", f"({base})**n/factorial(n)", f"factorial(n)/n**{m}",
        f"n**{m}/factorial(n)", "n**n/factorial(n)", f"{m}**n*factorial(n)/n**n", f"factorial(n)**2*{m}**n/factorial(2*n)",
        f"factorial(2*n)/({a}**n*factorial(n)**2)", f"factorial(n + {m})/factorial(n + {a})", f"(n/({a}*n + {m}))**n",
        f"(n/(n + {m}))**n", f"(n/(n + {m}))**(n**2)", f"({a}*n/({m}*n + 1))**n", f"log(n)/n**({p})", f"1/(n*log(n)**({p}))",
        f"1/log(n)**{m}", "1/log(n)**n", f"log(n)**{m}/n", f"sin({a}/n)", f"sin({a}/n)/n**({p})", f"1 - cos({a}/n)", f"n**{m}*sin(1/n)",
        f"log(1 + {a}/n)", f"log(1 + {a}/n**2)", f"exp(-{a}*n)", f"n**{m}*exp(-n)", "n*exp(-n**2)", f"exp({a}/n)/n**({p})",
        f"atan(n)/(n**2 + {a})", f"1/(n*(n + {a}))", f"1/(n**2 {b:+d})", f"sqrt(n + {a}) - sqrt(n)", f"(sqrt(n + {a}) - sqrt(n))/n",
        f"sqrt(n)/({a}*n + {m})", f"sqrt(n**2 + {a})/n**({p})", f"1/({m}**n + {a})", f"({m}**n + 1)/{a + 1}**n", f"({m}**n + n)/({a}**n + n**2)",
        f"n**({p})/(n**{m} + 1)", f"{shifted}/{a}", f"1/sqrt(n**{m} + {a})", f"(1 + {b}/n)**n", "n**(1/n)", "1/n**n", "1/n**(1 + 1/n)",
        f"{a}/((n + {m})*(n + {m + a}))", f"1/(n*(n + 1)*(n + {m + 1}))", f"{a}**n/{a + 3}**n + 1/{m + 1}**n",
        f"(n + {a})/(n*(n + {m})*(n + 5))", f"(3 + {a}*sin(n))/n**{m}", f"1/((2*n + 1)*(2*n + {2 * a + 1}))",
        f"({a} - (-2)**n)/{m + 2}**n",
        f"({a} - n)/n**{m}", f"{m}**(2*n)/{a + 4}**n", f"exp(1/n) - 1", f"1/(n + sqrt(n))", f"1/(n*sqrt(n + {a}))", "log(n)/sqrt(n)",
    ])
    sign = r.choice(["", "", "(-1)**n*", "(-1)**(n + 1)*", "cos(n*pi)*", "(-1)**(3*n)*"])
    # 0**0 has no value for the SDK, and is 1 for mpmath.
    starts = ["1", "1", "2", "2", "3", "5"] + ([] if re.search(r"n[^()]*\)*\*\*\(*(1/)?n", term) else ["0"])
    return f"{sign}({term})", "n", r.choice(starts)


def separable(r):
    n, m, k = nonzero(r), r.randint(1, 4), r.randint(2, 3)
    of_x = r.choice(["1", str(n), "x", line(r), f"x**{k}", "1/x", "exp(x)", f"cos({m}*x)", "sin(x)", "exp(-x)",
                     f"1/({line(r)})", "sqrt(x)", f"1/(x**2 + {m})", "x*exp(x)", "k", "k*x", "2*x/(x**2 + 1)"])
    of_y = r.choice(["y", "y", "y", f"(y - {n})", f"(y + {m})", "y**2", "1/y", "y**3", "exp(y)", "exp(-y)", "(1 + y**2)",
                     f"(y**2 + {m * m})", "sqrt(y)", f"y*({m} - y)", "y*(1 - y)", "(y**2 - 1)", f"1/y**{k}", "y*log(y)",
                     f"({line(r).replace('x', 'y')})", "cos(y)**2", "sqrt(1 - y**2)", "1/cos(y)", "(y + 1)/y", "1", "tan(y)"])
    slope = "Derivative(y, x)"
    equation = r.choice([
        f"{slope} = ({of_x})*{of_y}", f"{slope} = ({of_x})*{of_y}", f"{slope} = ({of_x})*{of_y}",
        f"{slope} = ({of_x})/({of_y})", f"x*{slope} = {of_y}", f"{slope} - ({of_x})*{of_y} = 0",
        f"{slope} = x*y + {n}*y", f"{slope} = exp(x + y)", f"({of_y})*{slope} = {of_x}", f"{slope} = x*y + x - y - 1",
    ])
    start = (None, None) if r.random() < 0.5 else (r.choice(["0", "1", "2", "1/2", "pi"]), r.choice(
        ["0", "1", "2", "-1", "1/2", "1/3", "3", "a", "0.5"]))
    return equation, "x", "y", *start


def parametric(r):
    n, m, k = nonzero(r), nonzero(r, 4), r.randint(2, 5)
    return r.choice([
        f"a*x + {n} = b", f"a*x + {n} = b*x + {m}", f"a*x**2 + {n}*x + {m} = 0",
        "x**2 + a*x + b = 0", f"x**2 = a", f"a**2*x = a", f"(x - a)/(x - {k}) = {n}",
        f"x**2/(x - a) = {n}", f"{n}/(x - a) + {m}/(x + a) = 1", f"{n}/(x - a) = b",
        f"sqrt({n}*x + a) = {m}", f"sqrt(x + {k}) = a", "sqrt(x) = a*x", "sqrt(x - a) = x",
        f"sqrt(a*x) = {k}", f"sqrt(x**2 + a) = x + {n}", f"abs({n}*x + {m}) = a",
        f"abs(x - a) = abs(x + {n})", f"abs(x - a) = {n}*x", f"abs(x) + x = a",
        f"{k}**x = a", f"exp(a*x) = {k}", f"{k}**(2*x) + {k}**x = a", f"a**x = {k}",
        f"log({n}*x + a) = {r.randint(0, 2)}", f"log(x) + log(x + a) = log({k})",
        f"log(a*x) = b", f"log(x)**2 = a", "x**3 = a", "x**3 + a*x = 0", f"x**3 - {k}*x = a",
        f"x**4 + a*x**2 = {n}", f"x**({r.choice(['1/3', '2/3', '3/2', '1/4'])}) = a",
        f"sin({k}*x) = a", f"{k}*cos(x) = a", f"a*sin(x) = {n}", "a*sin(x) + b*cos(x) = 0",
        f"sin(x)**2 = a", f"tan({k}*x) = a", "cos(x + a) = 0", "x*exp(x) = a", "exp(x) = a*x",
        f"x*(x - a)/x = {n}", "(x**2 - a**2)/(x - a) = 0", "(x - a)*(x - b) = 0",
        f"(x - a)*sqrt(x - {k}) = 0", f"sqrt(x)**2 = a", f"a*x = a*{n}",
    ])


def inner(r):
    return r.choice(["x", "x", f"{r.randint(2, 4)}*x", line(r), "x**2", "sqrt(x)"])


def expression(r, depth=2):
    if depth == 0 or r.random() < 0.15:
        return r.choice(["x", str(r.randint(1, 5)), f"x**{r.randint(2, 4)}", line(r),
                         f"sqrt({inner(r)})", "1/x"])
    a, b = expression(r, depth - 1), expression(r, depth - 1)
    f = r.choice(["sin", "cos", "tan", "exp", "log", "sqrt", "atan", "acot", "abs"])
    return r.choice([
        f"({a}) + ({b})", f"({a}) - ({b})", f"({a})*({b})", f"({a})*({b})", f"({a})/({b})",
        f"{f}({a})", f"{f}({a})", f"({a})**{r.choice([2, 3, '(1/2)', '(-1)', '(2/3)'])}",
    ])


def integrand(r):
    k, m, n = r.randint(1, 4), r.randint(1, 5), nonzero(r)
    f = r.choice(["sin", "cos"])
    one = lambda: r.choice([
        quadratic(r), f"{n}/({line(r)})", f"({line(r)})/({quadratic(r)})", f"1/({quadratic(r)})",
        f"1/({line(r)})**{r.randint(2, 3)}", f"{n}/x**{r.randint(1, 3)}", f"sqrt({line(r)})",
        f"1/sqrt({line(r)})", f"x**({n}/{r.randint(2, 5)})", f"exp({line(r)})",
        f"x**{r.randint(1, 2)}*exp({n}*x)", f"x*{f}({k}*x)", f"exp({n}*x)*{f}({k}*x)",
        f"{f}({line(r)})", f"{f}(x)**{r.randint(2, 4)}", f"sin(x)**{k}*cos(x)**{m}", "tan(x)",
        f"tan({k}*x)", f"log({line(r)})", f"x**{k}*log(x)", f"log(x)**{r.randint(1, 2)}/x",
        f"x*exp({n}*x**2)", f"x/sqrt(x**2 + {m})", f"1/sqrt({m * m} - x**2)",
        f"1/(x**2 + {m})", f"{r.choice(['atan', 'acot'])}({k}*x)", f"x**{r.randint(2, 4)}/(x**2 - {m})",
        f"({planted(r, 1)})/({planted(r, 3)})", f"abs({line(r)})", f"exp(x)/(exp(x) + {m})",
        f"sqrt({m * m} - x**2)", f"{f}(x)/({m} + {r.choice(['sin', 'cos'])}(x))", "1/(x*log(x))",
        f"x*sqrt({line(r)})", f"{m}**x", "sqrt(x)*(x + 1)", "sinh(x)", f"sin({k}*x)*cos({m}*x)",
    ])
    return f"{one()} + {one()}" if r.random() < 0.25 else one()


def definite(r):
    bounds = r.choice([("0", "1"), ("0", "2"), ("-1", "1"), ("1", "3"), ("-2", "2"), ("0", "pi"),
                       ("0", "pi/2"), ("1", "oo"), ("-oo", "oo"), ("0", "oo"), ("2", "0"),
                       ("1", "E"), ("-3", "-1"), ("1/2", "4"), ("-pi/4", "pi/4")])
    return (integrand(r), "x", *bounds)


def approximate(r):
    a, b = r.randint(1, 3), r.randint(1, 3)
    bounds = r.choice([("0", "1"), ("0", "2"), ("1", "3"), ("2", "0"), ("0", "pi/2"), ("-1", "1/2")])
    text = r.choice([
        f"exp(-{a}*x**2)", f"cos({a}*x**2 + {b})", f"sin({a}*x)/x", f"sqrt({b} + x**4)", f"exp({a}*x)/(x + {b})",
        f"x/sin(x/{a})", f"abs(sin(x**2) - x/{b})", f"exp(sin({a}*x))", f"log(x + {a})*sin(x)", f"sqrt(sin(x/{a}))",
        f"atan(x**{a + 1})*exp(x/{b})", f"1/(x**4 + {a})", f"tanh(x**2)/(x + {b})", f"1/(x - {b}/{a}/2)*exp(x)",
        f"x**x*{a}", f"exp(-1/x**2)/{b}", integrand(r),
    ])
    return r.choice([(text, "x", *bounds)] * 5 + [
        (f"exp(-{a}*x**2)*cos({b}*x)", "x", "0", "oo"), (f"1/(x**4 + {a})", "x", "-oo", "oo"),
        (f"x**{a}/(x**6 + x**2 + {b})", "x", "0", "oo"),
    ])


def integral_sum(r):
    def one():
        text, *rest = r.choice([approximate, approximate, definite])(r)
        return f"Integral({', '.join([text, *rest])})"
    a, b = one(), one()
    k, m = nonzero(r), nonzero(r)
    return r.choice([
        f"{a} + {m}", f"{a} + {b}", f"{k}*{a} - {b}/{abs(m)}", f"{a} - pi/{abs(m)}", f"{a} + {b} + {one()}",
        f"0.{abs(k)}*{a} + {m}", f"{a}*{b}", f"{a}/({b})", f"sqrt(({a})**2 + 1)", f"({a} - {m})**2", f"{a} - {a}",
    ])


def limit(r):
    a, b, k = nonzero(r), nonzero(r), r.randint(1, 4)
    c = r.randint(-3, 3)
    zero = poly([-c, 1])
    side = r.choice([0, 0, -1, 1])
    local = [
        (f"({poly(poly_mul([-c, 1], [a, b]))})/({poly(poly_mul([-c, 1], [b, a]))})", c),
        (f"{a}/({zero})**{k}", c), (f"abs({zero})/({zero})", c), (f"({zero})*log(abs({zero}))", c),
        (f"(sqrt({poly([k * k - c, 1])}) - {k})/({zero})", c), (f"exp({a}/({zero}))", c),
        (f"atan({a}/({zero}))", c), (f"({zero})*sin(1/({zero}))", c), (f"cos({a}/({zero}))", c),
        (f"sin({a}*x)/({b}*x)", 0), (f"(exp({a}*x) - 1)/({b}*x)", 0),
        (f"(1 - cos({a}*x))/x**{r.randint(1, 3)}", 0), (f"(tan(x) - x)/x**{r.randint(2, 4)}", 0),
        (f"log(1 + {a}*x)/x", 0), (f"(1 + {a}*x)**(1/x)", 0), ("1/x - 1/sin(x)", 0),
        (f"(exp(x) - 1 - x)/x**{r.randint(1, 3)}", 0), (f"{a}/x**8 + {b}", 0),
        (f"tan(x)", "pi/2"), (expression(r), c), (expression(r), 0),
        (f"sqrt({a}*({zero}))", c), (f"log({a}*({zero}))", c), (f"({zero})*log({a}*({zero}))", c),
        (f"({zero})**{k}/sqrt({a}*({zero}))", c), (f"sqrt({k}*{k} - x**2)", r.choice([k, -k])),
        (f"asin(x/{k})", r.choice([k, -k])), (f"sqrt({a}*({zero})**2*(x - {c + b}))", c),
        (f"sin(sqrt({a}*({zero})))/sqrt({a}*({zero}))", c), ("x**x", 0), (f"({zero})**(1/{k + 1})", c),
        (f"sqrt({a}*({zero}))*sin(1/({zero}))", c), (f"log({a}*({zero}))*cos(1/({zero}))", c),
        (f"sqrt({expression(r)})", c), (f"log({expression(r)})", c),
        (f"atanh(x/{k})", r.choice([k, -k])), (f"asec(x/{k})", r.choice([k, -k])),
        (f"acos(x/{k})/sqrt({k} - x)", k), (f"acosh(x/{k})/sqrt(x - {k})", k),
        (f"{a}/({zero})**({b}/{2 * k + 1})", c), (f"(x**(1/3) + {k})/(x + {k ** 3})", -k ** 3),
        ("lambertw(x)", "-exp(-1)"), (f"lambertw({a}*x)/x", 0),
        (f"{r.choice(['floor', 'ceiling'])}({a}*x/{k})", c), (f"({zero})*floor({a}/({zero}))", c),
        (f"sign({zero})*sqrt(abs({zero}))", c), (f"{expression(r)} + sign({zero})", c),
    ]
    far = [
        f"({quadratic(r)})/({quadratic(r)})", f"({line(r)})/({quadratic(r)})",
        f"({quadratic(r)})/({line(r)})", f"sqrt(x**2 + {a}*x) - x", f"(1 + {a}/x)**({b}*x)",
        f"x**{k}*exp({a}*x)", f"log(x)/x**(1/{k + 1})", "sin(x)/x", f"cos({k}*x)", "x*sin(1/x)",
        f"atan({a}*x)", f"sqrt({k}*x**2 + 1)/x", "x*sin(x)", f"abs(x)/({line(r)})",
        "exp(-x)*cos(x)", f"({k}**x + 1)/({k + 1}**x)", "x**(1/x)", expression(r),
        f"acosh({a}*x) - log(abs(x))", f"asinh({a}*x)", f"asinh({a}*x)/log(abs(x))", f"floor({a}*x)/x",
        f"asec({a}*x)", f"x*acsc({a}*x)", f"x*acoth({a}*x)", f"(x**3 + {a}*x**2)**(1/3) - x",
    ]
    if r.random() < 0.4:
        return r.choice(far), "x", r.choice(["oo", "-oo"]), 0
    text, target = r.choice(local)
    return text, "x", str(target), side


def series(r):
    k = r.randint(1, 3)
    text, point = r.choice([
        (f"exp({k}*x)", 0), (f"sin({k}*x)", 0), ("cos(x)", 0), (f"log(1 + {k}*x)", 0),
        ("tan(x)", 0), ("1/(1 - x)", 0), ("exp(x)*sin(x)", 0), (f"1/x**{k}", 0),
        ("1/sin(x)", 0), (f"cos(x)/x**{k}", 0), ("sqrt(1 + x)", 0), ("log(x)", 1),
        ("exp(x)", 1), (f"sqrt(x)", 1), ("1/x", 2), ("atan(x)", 0), ("sin(x)/x", 0),
        (f"(x**2 + {k})/(x - {k})", 0), ("exp(sin(x))", 0), (expression(r), r.choice([0, 1])),
    ])
    return text, "x", str(point), r.randint(1, 6)


def linear_system(r):
    size = r.randint(2, 4)
    names = "xyzw"[:size]
    rows = [[r.randint(-4, 4) for _ in range(size + 1)] for _ in range(size + (r.random() < 0.2))]
    if r.random() < 0.4:
        factors = [r.randint(-2, 2) for _ in rows[:-1]]
        rows[-1] = [sum(f * row[j] for f, row in zip(factors, rows)) for j in range(size + 1)]
        rows[-1][-1] += r.choice([0, 0, 1])
    if size > 2 and r.random() < 0.2:
        rows.pop()
    text = "; ".join(" + ".join(f"{c}*{n}" for c, n in zip(row, names)).replace("+ -", "- ")
                     + f" = {row[-1]}" for row in rows)
    return text, ",".join(names)


def nonlinear_system(r):
    a, b, k = nonzero(r, 4), nonzero(r, 4), r.randint(1, 6)
    line_xy = f"{a}*x + {b}*y = {r.randint(-6, 6)}".replace("+ -", "- ")
    curves = [f"x*y = {a * b}", f"x**2 + y**2 = {k * k + 1}", f"y = x**2 - {k}", f"x**2 - y**2 = {k}",
              f"x**2 + x*y = {a}", f"y**2 = {k}*x", f"x**2 + y**2 = {k}", f"x/y = {k}",
              f"1/x + 1/y = {a}", f"sqrt(x) + y = {k}", f"abs(x) + y = {k}", "x**2 = y**2",
              f"x**2*y = {a}", f"x**3 - y = 0", f"2**x + y = {k}", f"x*y = 0", f"log(x) + y = {k}"]
    return "; ".join([r.choice(curves), r.choice([line_xy, line_xy, r.choice(curves)])]), "x,y"


def implicit_equation(r):
    a, b, k = nonzero(r, 4), nonzero(r, 4), r.randint(1, 9)
    terms = [f"{a}*x**2", f"{b}*y**2", "x*y", f"{a}*x", f"{b}*y", "y**3", "x**3", "x**2*y", "x*y**2", "x/y",
             "sin(y)", "cos(x*y)", "exp(y)", "exp(x*y)", "log(y)", "sqrt(y)", "sqrt(x)", "(x + y)**2", "(x - y)**3",
             "abs(y)", "x*sin(y)", "y*exp(x)", "y**(1/3)", "x**(2/3)", "1/y", "tan(y)", "atan(x*y)", "a*y", "x**2/a**2",
             "sqrt(x**2 + y**2)", "log(x + y)", "2**y", "x**y", "(x**2 + y**2)**2", "1/(x + y)", "sqrt(y)**2", "y**2/y"]
    left = " + ".join(r.sample(terms, r.choice([1, 2, 2, 3])))
    right = r.choice([str(k), str(k), "0", "a", *r.sample(terms, 2)])
    return f"{left} = {right}".replace("+ -", "- "), *r.choice([("x", "y"), ("x", "y"), ("y", "x")])


def matrix_op(r):
    operation = r.choice(["add", "multiply", "inverse", "inverse", "determinant", "transpose"])
    size, other = r.randint(1, 4), r.randint(1, 3)
    entry = lambda: str(Fraction(r.randint(-5, 5), r.choice([1, 1, 1, 2, 3])))
    build = lambda rows, columns: f"{rows};{columns};" + ",".join(
        entry() for _ in range(rows * columns))
    if operation in ("inverse", "determinant"):
        if size > 1 and r.random() < 0.3:
            row = [r.randint(-3, 3) for _ in range(size)]
            rows = [row, [2 * value for value in row]] + [
                [r.randint(-3, 3) for _ in range(size)] for _ in range(size - 2)]
            return operation, f"{size};{size};" + ",".join(str(v) for w in rows for v in w), None
        return operation, build(size, size), None
    if operation == "transpose":
        return operation, build(size, other), None
    return operation, build(size, other), build(size, other) if operation == "add" else (
        build(other, r.randint(1, 3)))


def eigen(r):
    size = r.choice([1, 2, 2, 3, 3, 3, 4, 4, 5, 6])
    entry = lambda: str(Fraction(r.randint(-4, 4), r.choice([1, 1, 1, 1, 2])))
    rows = [[entry() for _ in range(size)] for _ in range(size)]
    kind = r.choice(["any", "any", "symmetric", "triangular", "blocks", "similar"])
    if kind == "similar":
        values = [r.choice([1, 1, 2, -1, 0]) for _ in range(size)]
        rows = [[values[i] * (i == j) + (j == i + 1 and values[i] == values[j]) * r.randint(0, 1)
                 for j in range(size)] for i in range(size)]
        for _ in range(size if size > 1 else 0):
            i, j = r.sample(range(size), 2)
            k = nonzero(r, 2)
            rows[i] = [a + k * b for a, b in zip(rows[i], rows[j])]
            for row in rows:
                row[j] -= k * row[i]
    for i in range(size):
        for j in range(size):
            if kind == "symmetric" and j < i:
                rows[i][j] = rows[j][i]
            if kind == "triangular" and j < i or kind == "blocks" and i // 2 != j // 2:
                rows[i][j] = 0
    return f"{size};{size};" + ",".join(str(a) for row in rows for a in row)


def large_matrix(r):
    size, low = r.choice([5, 5, 6, 7]), r.choice([1, 3, 6])
    rows = [[r.randint(-low, low) for _ in range(size)] for _ in range(size)]
    if r.random() < 0.3:
        rows[r.randrange(1, size)] = [a + b for a, b in zip(rows[0], rows[-1])]
    return r.choice(["inverse", "determinant"]), f"{size};{size};" + ",".join(str(a) for row in rows for a in row), None


def constant(r):
    a, b, k = nonzero(r, 9), nonzero(r, 9), r.randint(2, 40)
    angle = f"{nonzero(r, 11)}*pi/{r.choice([1, 2, 3, 4, 5, 6, 12])}"
    part = lambda: r.choice([
        f"({a}/{abs(b)})", f"sqrt({k})", f"sqrt({k}/{abs(b)})", f"{r.choice(['sin', 'cos'])}({angle})",
        f"({a})**({b})", f"({-k})**({r.choice(['1/3', '2/3', '1/5', '-1/3'])})", f"log({k})",
        f"exp({r.randint(-3, 3)})", f"abs({a})", f"log({k}, 2)", f"atan({r.choice([1, -1, 0, 3])})",
        f"{k}**(1/{r.randint(2, 4)})", f"(1 + sqrt({k}))**{r.randint(2, 3)}", "pi",
    ])
    text = part()
    for _ in range(r.randint(0, 3)):
        text = f"({text}) {r.choice('+-**/')} ({part()})"
    return text


def equivalent(r):
    a, b, k = nonzero(r, 4), nonzero(r, 4), r.randint(2, 3)
    left, right = r.choice([
        (f"({poly([a, 1])})*({poly([b, 1])})", poly(poly_mul([a, 1], [b, 1]))),
        (f"({poly(poly_mul([a, 1], [b, 1]))})/({poly([a, 1])})", poly([b, 1])),
        ("sin(x)**2 + cos(x)**2", "1"), ("sin(2*x)", "2*sin(x)*cos(x)"),
        ("cos(2*x)", "1 - 2*sin(x)**2"), ("tan(x)", "sin(x)/cos(x)"),
        (f"{a}/x + {b}/x", f"{a + b}/x"), (f"1/(1/({line(r)}))", None), ("exp(2*x)", "exp(x)**2"),
        (f"(x + {k})**2", f"x**2 + {k * k}"), (f"({line(r)})/({line(r)})", None),
        ("sqrt(x**2)", "x"), (f"log(x**{k})", f"{k}*log(x)"), (expression(r), expression(r)),
    ])
    right = right or r.choice([left[5:-1] if left.startswith("1/(1/") else left, line(r)])
    return left, right + r.choice(["", "", "", f" + {k}"]), "x"


# 3*x**2 + 1/2 as 0.3*x**2 + 1/2, or as 00.3*x**2 + 1/2.
def written_in_decimals(r):
    family = r.choice(["evaluate", "substitute", "equivalent", "derivative", "integral", "definite", "limit",
                       "numeric", "parametric", "linear_system", "nonlinear_system"])
    function, text, *rest = FAMILIES[family](r)
    return function, re.sub(r"(?<![\w./*])\d{1,2}(?![\w./]|\*\*)",
                            lambda m: r.choice(["", "", "0"]) + str(Decimal(m[0]) / r.choice([1, 10, 10])), text), *rest


# 3*x**2 + 1/2 as 3x**2 + 1/2.
def without_product_signs(r):
    family = r.choice(["evaluate", "equivalent", "definite", "algebraic", "transcendental", "numeric",
                       "inequality", "trigonometric", "parametric", "linear_system", "nonlinear_system"])
    function, text, *rest = FAMILIES[family](r)
    return function, re.sub(r"(?<![\w./*^])(\d+)\*(?=[a-z]\w*\b(?!\())", r"\1", text), *rest


def irrational_polynomial(r):
    number = lambda: r.choice(["sqrt(2)", "2*sqrt(2)", "sqrt(3)", "pi", "E", "(1 + sqrt(2))", "3**(1/3)", "2", "1/3"])
    inside = r.choice(["x", "x", f"(x - {number()})", f"(x + {number()} - 1)"])
    degree = r.choice([3, 3, 4])
    lower = [f"{r.choice(['+', '-'])} {number()}*{inside}**{k}" for k in range(1, degree) if r.random() < 0.3]
    return " ".join([r.choice(["", "2*", "sqrt(2)*"]) + f"{inside}**{degree}", *lower, "=", number()])


def chosen_quadratic(r):
    a = coefficient(Fraction(nonzero(r, 4), r.choice([1, 1, 1, 2, 3])))
    shifted = f"{a}*(x + {r.randint(-4, 4)})**2"
    left, right = r.choice([
        (planted(r, 2), "0"), (planted(r, 2), "0"), (quadratic(r), line(r)), (quadratic(r), "0"),
        (f"{a}*x**2 + {coefficient(Fraction(r.randint(-9, 9), 2))}*x", str(r.randint(-5, 5))),
        (shifted, str(r.randint(-9, 9))), (f"x*({line(r)})", str(r.randint(-5, 5))),
        (f"x**2 + {r.choice(['sqrt(2)', 'pi', '0.5', '1.2'])}*x", str(r.randint(-3, 3))),
        (f"({line(r)})*({line(r)})", "0"), (f"{r.randint(1, 5) ** 2}*x**2", str(r.randint(1, 9) ** 2)),
    ])
    return f"{left} = {right}", "x", r.choice(["factoring", "completing_square", "quadratic_formula"])


def chosen_determinant(r):
    method = r.choice(["sarrus", "cofactors", "row_reduction"])
    size = 3 if method == "sarrus" else r.choice([3, 4]) if method == "cofactors" else r.randint(2, 5)
    entries = [str(Fraction(r.randint(-5, 5), r.choice([1, 1, 1, 2, 3]))) for _ in range(size * size)]
    return f"{size};{size};" + ",".join(entries), method


def chosen_limit(r):
    a, b, k = nonzero(r), nonzero(r, 4), r.randint(1, 4)
    c, m = r.randint(-3, 3), r.randint(1, 5)
    method = r.choice(["factoring", "conjugate", "highest_power", "notable_limit", "lhopital"])
    zero = poly([-c, 1])
    small = r.choice(["x", f"{m}*x", f"{a}*x", f"x**{k}"])
    pieces = [f"sin({small})", f"tan({m}*x)", f"(exp({small}) - 1)", f"log(1 + {m}*x)", f"(1 - cos({a}*x))",
              f"atan({m}*x)", f"asin({a}*x)", f"({k + 1}**x - 1)"]
    near, far = {
        "factoring": ([f"({poly(poly_mul([-c, 1], [a, b]))})/({poly(poly_mul([-c, 1], [b, a]))})",
                       f"(x**3 - {c ** 3})/({zero})", f"({poly(poly_mul([-c, 1], [-c, 1]))})/({zero})"], None),
        "conjugate": ([f"(sqrt({poly([k * k - c, 1])}) - {k})/({zero})", f"({zero})/(sqrt({poly([k * k - c, 1])}) - {k})"],
                      [f"sqrt(x**2 + {a}*x) - x", f"sqrt(x**2 + {a}) - sqrt(x**2 + {b})", f"sqrt(x + {m}) - sqrt(x)"]),
        "highest_power": (None, [f"({quadratic(r)})/({quadratic(r)})", f"({line(r)})/({quadratic(r)})",
                                 f"({quadratic(r)})/({line(r)})", f"sqrt({k}*x**2 + 1)/({line(r)})"]),
        "notable_limit": ([f"{r.choice(pieces)}/({b}*x)", f"{r.choice(pieces)}/{r.choice(pieces)}", f"x/{r.choice(pieces)}",
                           f"{r.choice(pieces)}*{r.choice(pieces)}/x**2", f"(1 + {a}*x)**({b}/x)", f"cos({m}*x)**(1/x**2)"],
                          [f"(1 + {a}/x)**({b}*x)", f"x*sin({a}/x)", f"(({line(r)})/({line(r)}))**x"]),
        "lhopital": ([f"{r.choice(pieces)}/({b}*x)", f"{r.choice(pieces)}/{r.choice(pieces)}", f"(exp(x) - 1 - x)/x**{k}",
                      f"(tan(x) - x)/x**{m}", "x*log(x)"], [f"log(x)/x**(1/{k})", f"x**{k}*exp(-x)", f"({k}**x)/x"]),
    }[method]
    if near is None or far is not None and r.random() < 0.4:
        return r.choice(far), "x", r.choice(["oo", "oo", "-oo"]), 0, method
    local = method in ("factoring", "conjugate")
    return r.choice(near), "x", str(c) if local else "0", r.choice([0, 0, 0, 1, -1]), method


def chosen_integral(r):
    function, *args = ("integral", *definite(r)) if r.random() < 0.3 else ("integral", integrand(r), "x", None, None)
    k, m = r.randint(1, 4), r.randint(2, 4)
    if r.random() < 0.3:
        args[0] = r.choice([f"({line(r)})**{m}", f"x*({line(r)})**{m}", f"(x**2 + {k})**{m}*x", f"x**{k}*({quadratic(r)})",
                            f"x**{k}*exp({m}*x)", f"x**2*cos({m}*x)", f"({line(r)})/({planted(r, 2)})"])
    return *args, r.choice(["substitution", "by_parts", "partial_fractions", "expansion"])


FAMILIES = {
    "evaluate": lambda r: ("evaluate", r.choice([constant, expression])(r)),
    "evaluate_digits": lambda r: ("evaluate_digits", constant(r), r.choice([5, 20, 40])),
    "substitute": lambda r: ("substitute", expression(r), "x",
                             r.choice(["0", "1", "-1", "2", "-8", "1/2", "-2/3", "4", "pi"])),
    "equivalent": lambda r: ("equivalent", *equivalent(r)),
    "derivative": lambda r: ("derivative", expression(r), "x", r.choice([1, 1, 1, 2, 3])),
    "implicit_derivative": lambda r: ("implicit_derivative", *implicit_equation(r), r.choice([1, 1, 2])),
    "integral": lambda r: ("integral", integrand(r), "x", None, None),
    "definite": lambda r: ("integral", *definite(r)),
    "approximate": lambda r: ("integral_numeric", *approximate(r)),
    "integral_sum": lambda r: ("evaluate_integrals", integral_sum(r)),
    "limit": lambda r: ("limit", *limit(r)),
    "series": lambda r: ("series", *series(r)),
    "algebraic": lambda r: ("solve", " = ".join(algebraic(r)), "x"),
    "irrational": lambda r: ("solve", irrational_polynomial(r), "x"),
    "transcendental": lambda r: ("solve", " = ".join(transcendental(r)), "x"),
    "numeric": lambda r: ("solve_numeric", equation(r), "x",
                          *r.choice([("-5", "5"), ("0", "10"), ("-1", "2*pi"), ("-20", "3/2")])),
    "inequality": lambda r: ("solve_inequality",
                             f" {r.choice(['<', '<=', '>', '>='])} ".join(algebraic(r)), "x"),
    "mixed_inequality": lambda r: ("solve_inequality",
                                   f" {r.choice(['<', '<=', '>', '>='])} ".join(transcendental(r)), "x"),
    "trigonometric": lambda r: ("solve_trigonometric", trigonometric(r), "x"),
    "trigonometric_inequality": lambda r: ("solve_trigonometric_inequality",
                                           trigonometric(r).replace("=", r.choice(["<", "<=", ">", ">="])), "x"),
    "convergence": lambda r: ("series_convergence", *series_term(r)),
    "ode": lambda r: ("ode_solve", *separable(r)),
    "study": lambda r: ("study", studied(r), "x"),
    "parametric": lambda r: ("solve_parametric", parametric(r), "x"),
    "linear_system": lambda r: ("solve_linear_system", *linear_system(r)),
    "nonlinear_system": lambda r: ("solve_nonlinear_system", *nonlinear_system(r)),
    "matrix": lambda r: ("matrix_op", *matrix_op(r)),
    "large_matrix": lambda r: ("matrix_op", *large_matrix(r)),
    "eigen": lambda r: ("eigen", eigen(r)),
    "quadratic_method": lambda r: ("solve_method", *chosen_quadratic(r)),
    "determinant_method": lambda r: ("determinant_method", *chosen_determinant(r)),
    "limit_method": lambda r: ("limit_method", *chosen_limit(r)),
    "integral_method": lambda r: ("integral_method", *chosen_integral(r)),
    "decimals": written_in_decimals,
    "implicit": without_product_signs,
}

HOLE = (
    '{"domain":[{"lower":"-oo","upper":"3","lower_closed":false,"upper_closed":false},{"lower":"3","upper":"oo'
    '","lower_closed":false,"upper_closed":false}],"period":null,"symmetry":"none","y_intercept":"3","zeros":['
    '"-3"],"discontinuities":[{"x":"3","kind":"removable","left":"6","right":"6"}],"vertical_asymptotes":[],"a'
    'symptotes":[{"line":"x + 3","toward":"oo"},{"line":"x + 3","toward":"-oo"}],"increasing":[{"lower":"-oo",'
    '"upper":"3","lower_closed":false,"upper_closed":false},{"lower":"3","upper":"oo","lower_closed":false,"up'
    'per_closed":false}],"decreasing":[],"constant":[],"maxima":[],"minima":[],"concave_up":[],"concave_down":'
    '[],"inflections":[],"unknown":[]}'
)
WAVE = (
    '{"domain":[{"lower":"-oo","upper":"oo","lower_closed":false,"upper_closed":false}],"period":"2*pi","symme'
    'try":"odd","y_intercept":"0","zeros":["0","pi"],"discontinuities":[],"vertical_asymptotes":[],"asymptotes'
    '":[],"increasing":[{"lower":"(-1/2)*pi","upper":"(1/2)*pi","lower_closed":false,"upper_closed":false}],"d'
    'ecreasing":[{"lower":"(1/2)*pi","upper":"(3/2)*pi","lower_closed":false,"upper_closed":false}],"constant"'
    ':[],"maxima":[{"x":"(1/2)*pi","y":"1"}],"minima":[{"x":"(3/2)*pi","y":"-1"}],"concave_up":[{"lower":"pi",'
    '"upper":"2*pi","lower_closed":false,"upper_closed":false}],"concave_down":[{"lower":"0","upper":"pi","low'
    'er_closed":false,"upper_closed":false}],"inflections":[{"x":"0","y":"0"},{"x":"pi","y":"0"}],"unknown":[]'
    '}'
)


def told(result, *steps):
    return json.dumps({"result": result, "steps": [
        {"rule": rule, "before": before, "after": after, "data": data[0] if data else {}}
        for rule, before, after, *data in steps]})


FACTORED = ("zero_product", "(x - 2)*(x + 3) = 0", "x - 2 = 0, x + 3 = 0")
SOLVED = ("solve_each_equation", "x - 2 = 0, x + 3 = 0", "x = 2, x = -3")
SUBSTITUTED = ("u_substitution", "Integral(x*cos(x**2), x)", "(1/2)*sin(x**2)")
WITH_CONSTANT = ("add_constant", "(1/2)*sin(x**2)", "(1/2)*sin(x**2) + C")

KNOWN = [
    (GOOD, "solve_method", ("x**2 + x = 6", "x", "factoring"), OK, told('["2","-3"]', FACTORED, SOLVED)),
    (FALSE, "solve_method", ("x**2 + x = 6", "x", "factoring"), OK,
     told('["2","-3"]', ("split_middle_term", "x**2 + x - 6 = 0", "x**2 + 3*x - 3*x - 6 = 0"), FACTORED, SOLVED)),
    (FALSE, "solve_method", ("x**2 + x = 6", "x", "factoring"), OK,
     told('["2","-3"]', ("factor_pair", "x**2 + x - 6 = 0", "3*(-2) = -6, 3 - 2 = 2"), FACTORED, SOLVED)),
    (FALSE, "solve_method", ("x**2 + x = 6", "x", "factoring"), OK, told('["2","-3"]', FACTORED)),
    (FALSE, "solve_method", ("x**2 + x = 6", "x", "factoring"), OK, told('["2","-3"]')),
    (GOOD, "determinant_method", ("3;3;1,2,3,4,5,6,7,8,10", "sarrus"), OK,
     told("-3", ("falling_diagonals", "1*5*10 + 2*6*7 + 3*4*8", "230"), ("subtract_diagonals", "230 - 233", "-3"))),
    (FALSE, "determinant_method", ("3;3;1,2,3,4,5,6,7,8,10", "sarrus"), OK,
     told("-3", ("falling_diagonals", "1*5*10 + 2*6*7 + 3*4*8", "231"), ("subtract_diagonals", "230 - 233", "-3"))),
    (FALSE, "determinant_method", ("2;2;1,2,3,4", "row_reduction"), OK,
     told("-2", ("add_row_multiple", "Matrix([[1, 2], [3, 4]])", "Matrix([[1, 2], [0, 2]])", {"row": 2, "with": 1, "factor": "-3"}),
          ("triangular_determinant", "det(Matrix([[1, 2], [0, -2]]))", "-2"))),
    (GOOD, "limit_method", ("sin(3*x)/x", "x", "0", 0, "notable_limit"), OK,
     told("3", ("form_notable_limits", "Limit(sin(3*x)/x, x, 0)", "Limit((sin(3*x)/(3*x))*3, x, 0)"),
          ("notable_limit", "Limit(sin(3*x)/(3*x), x, 0)", "1"), ("limit_of_each_part", "Limit((sin(3*x)/(3*x))*3, x, 0)", "3"))),
    (FALSE, "limit_method", ("sin(3*x)/x", "x", "0", 0, "notable_limit"), OK,
     told("3", ("form_notable_limits", "Limit(sin(3*x)/x, x, 0)", "Limit((sin(3*x)/(3*x))*2, x, 0)"),
          ("limit_of_each_part", "Limit((sin(3*x)/(3*x))*3, x, 0)", "3"))),
    (FALSE, "limit_method", ("x**2/x", "x", "0", 0, "lhopital"), OK,
     told("0", ("lhopital_rule", "Limit(x**2/x, x, 0)", "Limit((3*x)/1, x, 0)",
                {"numerator": "x**2", "denominator": "x", "numerator_derivative": "3*x", "denominator_derivative": "1"}),
          ("direct_substitution", "Limit(3*x, x, 0)", "0"))),
    (GOOD, "integral_method", ("x*cos(x**2)", "x", None, None, "substitution"), OK,
     told("(1/2)*sin(x**2) + C", ("change_variable", "u = x**2", "(1/2)*Integral(cos(u), u)"), SUBSTITUTED, WITH_CONSTANT)),
    (FALSE, "integral_method", ("x*cos(x**2)", "x", None, None, "substitution"), OK,
     told("(1/2)*sin(x**2) + C", ("change_variable", "u = x**2", "2*Integral(cos(u), u)"), SUBSTITUTED, WITH_CONSTANT)),
    (FALSE, "integral_method", ("1/(x*(x + 1))", "x", None, None, "partial_fractions"), OK,
     told("log(abs(x)) - log(abs(x + 1)) + C", ("find_coefficients", "1 = A*(x + 1) + B*x", "A = 1, B = 1"),
          ("add_constant", "log(abs(x)) - log(abs(x + 1))", "log(abs(x)) - log(abs(x + 1)) + C"))),
    (GOOD, "eigen", ("2;2;2,1,1,2",), OK,
     '{"polynomial":"t**2 - 4*t + 3","variable":"t","eigenvalues":[{"value":"1","multiplicity":1,"vectors":[["1","-1"]]},{"value":"3","multiplicity":1,"vectors":[["1","1"]]}],"diagonalizable":true}'),
    (FALSE, "eigen", ("2;2;2,1,1,2",), OK,
     '{"polynomial":"t**2 - 4*t + 3","variable":"t","eigenvalues":[{"value":"1","multiplicity":1,"vectors":[["1","1"]]},{"value":"3","multiplicity":1,"vectors":[["1","1"]]}],"diagonalizable":true}'),
    (FALSE, "eigen", ("2;2;2,1,1,2",), OK,
     '{"polynomial":"t**2 - 4*t + 3","variable":"t","eigenvalues":[{"value":"3","multiplicity":1,"vectors":[["1","1"]]},{"value":"1","multiplicity":1,"vectors":[["1","-1"]]}],"diagonalizable":true}'),
    (MISSING, "eigen", ("2;2;2,1,1,2",), OK,
     '{"polynomial":"t**2 - 4*t + 3","variable":"t","eigenvalues":[{"value":"1","multiplicity":1,"vectors":[["1","-1"]]}],"diagonalizable":true}'),
    (FALSE, "eigen", ("2;2;1,1,0,1",), OK,
     '{"polynomial":"t**2 - 2*t + 1","variable":"t","eigenvalues":[{"value":"1","multiplicity":2,"vectors":[["1","0"]]}],"diagonalizable":true}'),
    (MISSING, "eigen", ("2;2;1,0,0,1",), OK,
     '{"polynomial":"t**2 - 2*t + 1","variable":"t","eigenvalues":[{"value":"1","multiplicity":2,"vectors":[["1","0"]]}],"diagonalizable":false}'),
    (GOOD, "eigen", ("2;2;0,-1,1,0",), OK,
     '{"polynomial":"t**2 + 1","variable":"t","eigenvalues":[{"value":"I","multiplicity":1,"vectors":[["I","1"]]},{"value":"-I","multiplicity":1,"vectors":[["I","-1"]]}],"diagonalizable":true}'),
    (GOOD, "series_convergence", ("(1/2)**n", "n", "0"), OK, '{"convergence":"absolute","test":"geometric_series","sum":"2"}'),
    (FALSE, "series_convergence", ("(1/2)**n", "n", "1"), OK, '{"convergence":"absolute","test":"geometric_series","sum":"2"}'),
    (FALSE, "series_convergence", ("1/n", "n", "1"), OK, '{"convergence":"absolute","test":"p_series","sum":null}'),
    (GOOD, "series_convergence", ("1/(n*log(n)**2)", "n", "2"), OK, '{"convergence":"absolute","test":"integral_test","sum":null}'),
    (FALSE, "series_convergence", ("1/(n*log(n))", "n", "2"), OK, '{"convergence":"absolute","test":"integral_test","sum":null}'),
    (FALSE, "series_convergence", ("(-1)**n/n", "n", "1"), OK, '{"convergence":"absolute","test":"ratio_test","sum":null}'),
    (FALSE, "series_convergence", ("1/n", "n", "1"), DOMAIN_ERROR, None),
    (GOOD, "ode_solve", ("Derivative(y, x) = x*y", "x", "y", None, None), OK,
     '{"implicit":"log(abs(y)) = x**2/2 + C","constant":"C","constant_solutions":["0"],'
     '"solutions":[{"value":"C*exp(x**2/2)","conditions":[]}]}'),
    (FALSE, "ode_solve", ("Derivative(y, x) = x*y", "x", "y", None, None), OK,
     '{"implicit":"log(abs(y)) = x**2/2 + C","constant":"C","constant_solutions":["1"],"solutions":[]}'),
    (FALSE, "ode_solve", ("Derivative(y, x) = x*y", "x", "y", None, None), OK,
     '{"implicit":"log(abs(y)) = x**2 + C","constant":"C","constant_solutions":["0"],"solutions":[]}'),
    (FALSE, "ode_solve", ("Derivative(y, x) = x*y", "x", "y", None, None), OK,
     '{"implicit":"log(abs(y)) = x**2/2 + C","constant":"C","constant_solutions":["0"],'
     '"solutions":[{"value":"exp(x**2/2) + C","conditions":[]}]}'),
    (FALSE, "ode_solve", ("Derivative(y, x) = x*y", "x", "y", "0", "3"), OK,
     '{"implicit":"log(abs(y)) = x**2/2 + log(3)","constant":null,"constant_solutions":[],'
     '"solutions":[{"value":"2*exp(x**2/2)","conditions":[]}]}'),
    (GOOD, "ode_solve", ("x*Derivative(y, x) = sqrt(1 - y**2)", "x", "y", "pi", "a"), OK,
     '{"implicit":"asin(y) = log(abs(x)) - log(pi) + asin(a)","constant":null,"constant_solutions":[],'
     '"solutions":[{"value":"sin(log(abs(x)) - log(pi) + asin(a))",'
     '"conditions":["log(abs(x)) - log(pi) + asin(a) >= -pi/2","log(abs(x)) - log(pi) + asin(a) <= pi/2"]}]}'),
    (FALSE, "ode_solve", ("Derivative(y, x) = sqrt(y)", "x", "y", None, None), OK,
     '{"implicit":"2*sqrt(y) = x + C","constant":"C","constant_solutions":["0"],'
     '"solutions":[{"value":"(x + C)**2/4","conditions":[]}]}'),
    (GOOD, "study", ("(x**2 - 9)/(x - 3)", "x"), OK, HOLE),
    (FALSE, "study", ("(x**2 - 9)/(x - 3)", "x"), OK, HOLE.replace("removable", "jump")),
    (FALSE, "study", ("(x**2 - 9)/(x - 3)", "x"), OK, HOLE.replace('"none"', '"odd"')),
    (FALSE, "study", ("(x**2 - 9)/(x - 3)", "x"), OK, HOLE.replace("x + 3", "x + 2")),
    (FALSE, "study", ("(x**2 - 9)/(x - 3)", "x"), OK, HOLE.replace('"increasing"', '"falling"').replace(
        '"decreasing"', '"increasing"').replace('"falling"', '"decreasing"')),
    (MISSING, "study", ("(x**2 - 9)/(x - 3)", "x"), OK, HOLE.replace('"zeros":["-3"]', '"zeros":[]')),
    (GOOD, "study", ("sin(x)", "x"), OK, WAVE),
    (FALSE, "study", ("sin(x)", "x"), OK, WAVE.replace('"period":"2*pi"', '"period":"pi"')),
    (FALSE, "study", ("sin(2*x)", "x"), OK, WAVE),
    (FALSE, "study", ("sin(x)", "x"), OK, WAVE.replace('"y":"1"', '"y":"2"')),
    (MISSING, "study", ("sin(x)", "x"), OK, WAVE.replace('{"x":"(1/2)*pi","y":"1"}', "")),
    (FALSE, "study", ("sin(x)", "x"), OK, WAVE.replace('{"x":"pi","y":"0"}', '{"x":"1","y":"0"}')),
    (GOOD, "study", ("sqrt(-1 - x**2)", "x"), DOMAIN_ERROR, ""),
    (FALSE, "study", ("sqrt(1 - x**2)", "x"), DOMAIN_ERROR, ""),
    (GOOD, "equivalent", ("1/(1/(-3*x + 0.4))", "-3*x - 2", "x"), OK,
     '{"equivalent":false,"differ_at":["0.133333333333333"]}'),
    (GOOD, "equivalent", ("1/(1/(0.3*x + 5))", "3*x + 7", "x"), OK,
     '{"equivalent":false,"differ_at":["-16.6666666666667"]}'),
    (GOOD, "evaluate", ("010 + 0.1 + 0.2 - 0.3",), OK, "10.0"),
    (FALSE, "evaluate", ("0.1 + 0.2 - 0.3",), OK, "1.0"),
    (GOOD, "derivative", ("sqrt(0.2*x)", "x", 2), OK, "-0.111803398874989/x**(3/2)"),
    (FALSE, "derivative", ("sqrt(0.2*x)", "x", 2), OK, "-0.1118033/x**(3/2)"),
    (GOOD, "implicit_derivative", ("x**2 + y**2 = 4", "x", "y", 1), OK, "-x/y"),
    (FALSE, "implicit_derivative", ("x**2 + y**2 = 4", "x", "y", 1), OK, "x/y"),
    (GOOD, "implicit_derivative", ("x**2 + y**2 = a", "x", "y", 2), OK, "-a/y**3"),
    (FALSE, "implicit_derivative", ("x**2 + y**2 = 4", "x", "y", 2), OK, "-1/y**3"),
    (FALSE, "implicit_derivative", ("x + y = 4", "x", "y", 1), DOMAIN_ERROR, ""),
    (GOOD, "implicit_derivative", ("x + y - y = 4", "x", "y", 1), DOMAIN_ERROR, ""),
    (FALSE, "solve", ("x**2/x = 0", "x"), OK, '["0"]'),
    (FALSE, "solve", ("sqrt(x)**2 = -4", "x"), OK, '["-4"]'),
    (FALSE, "solve", ("2x**2/x = 0", "x"), OK, '["0"]'),
    (GOOD, "solve", ("2x**2/x = 6", "x"), OK, '["3"]'),
    (FALSE, "solve", ("x*(2**x - 1)/x = 0", "x"), OK, '["0"]'),
    (FALSE, "solve", ("sqrt(x + 7) = x - 5", "x"), OK, '["2", "9"]'),
    (FALSE, "solve", ("sqrt(x) = -3", "x"), OK, '["9"]'),
    (FALSE, "solve", ("x**2 = 4", "x"), OK, '["2", "2", "-2"]'),
    (MISSING, "solve", ("(x - 1)*(x**5 - x - 1) = 0", "x"), OK, '["1"]'),
    (MISSING, "solve", ("x**(2/3) = 4", "x"), OK, '["8"]'),
    (MISSING, "solve", ("x*(x - 1) = x", "x"), OK, '["2"]'),
    (MISSING, "solve", ("abs(x) = x", "x"), OK, '["0"]'),
    (MISSING, "solve", ("x**2 = 2**x", "x"), OK, '["2", "4"]'),
    (MISSING, "solve", ("(log(x) - 1)**2 = 0", "x"), OK, "[]"),
    (MISSING, "solve", ("sqrt(x) = 0", "x"), OK, "[]"),
    (GOOD, "solve", ("x**2/x = 0", "x"), OK, "[]"),
    (GOOD, "solve", ("x**3 = 8", "x"), OK, '["2", "-1 + I*sqrt(3)", "-1 - I*sqrt(3)"]'),
    (FALSE, "solve", ("x**3 = sqrt(2)", "x"), OK, '["0"]'),
    (MISSING, "solve", ("x**3 = sqrt(2)", "x"), OK, '["2**(1/6)"]'),
    (GOOD, "solve", ("x**3 = sqrt(2)", "x"), OK,
     '["2**(1/6)", "2**(1/6)*(-1/2 + 1/2*I*sqrt(3))", "2**(1/6)*(-1/2 - 1/2*I*sqrt(3))"]'),
    (GOOD, "solve", ("x**(2/3) + x = 1", "x"), OK, '["0.430159709001947"]'),
    (GOOD, "solve", ("x**2 = 2**x", "x"), OK, '["2", "4", "-0.766664695962123"]'),
    (GOOD, "solve", ("(x**2 - 2*x + 1)/(x - 1) = 0", "x"), OK, "[]"),
    (GOOD, "solve_numeric", ("(x**2 - 2*x + 1)/(x - 1) = 0", "x", "-5", "5"), OK, "[]"),
    (UNSOLVED, "solve", ("x = x", "x"), NOT_IMPLEMENTED, "infinite"),
    (ERROR, "solve", ("x = 1", "x"), 100, "internal"),
    (MISSING, "solve_numeric", ("(x - 1)**2 = 0", "x", "0", "3"), OK, "[]"),
    (FALSE, "solve_numeric", ("1/x = 0", "x", "-1", "1"), OK, '["0.0"]'),
    (MISSING, "solve_numeric", ("sqrt(3*x - 1) = 0", "x", "-5", "5"), OK, "[]"),
    (MISSING, "solve", ("x**2 - 0.2*x + 0.01 = 0", "x"), OK,
     '["0.099999998682911","0.100000001317089"]'),
    (GOOD, "solve", ("x**2 - 0.2*x + 0.01 = 0", "x"), OK, '["0.1"]'),
    (FALSE, "solve_inequality", ("sqrt(x)**2 < 4", "x"), OK,
     '[{"lower":"-oo","upper":"4","lower_closed":false,"upper_closed":false}]'),
    (FALSE, "solve_inequality", ("x**2 + 2*x + 1 > 0", "x"), OK,
     '[{"lower":"-oo","upper":"oo","lower_closed":false,"upper_closed":false}]'),
    (MISSING, "solve_inequality", ("sqrt(x**3 - x**2) >= 0", "x"), OK,
     '[{"lower":"1","upper":"oo","lower_closed":true,"upper_closed":false}]'),
    (FALSE, "solve_inequality", ("sqrt(18)*x >= 3*sqrt(2)*x + 6", "x"), OK,
     '[{"lower":"zoo","upper":"zoo","lower_closed":true,"upper_closed":true}]'),
    (GOOD, "solve_trigonometric_inequality", ("sin(x) > 1/2", "x"), OK,
     '{"period":"2*pi","intervals":[{"lower":"pi/6","upper":"5*pi/6","lower_closed":false,"upper_closed":false}]}'),
    (FALSE, "solve_trigonometric_inequality", ("sin(x) >= 1/2", "x"), OK,
     '{"period":"pi","intervals":[{"lower":"pi/6","upper":"5*pi/6","lower_closed":true,"upper_closed":true}]}'),
    (MISSING, "solve_trigonometric_inequality", ("sin(x) >= 1/2", "x"), OK,
     '{"period":"2*pi","intervals":[{"lower":"pi/6","upper":"5*pi/6","lower_closed":false,"upper_closed":true}]}'),
    (GOOD, "solve_inequality", ("exp(x)*(x - 1) > 0", "x"), OK,
     '[{"lower":"1","upper":"oo","lower_closed":false,"upper_closed":false}]'),
    (FALSE, "solve_inequality", ("x < 1", "x"), OK,
     '[{"lower":"-oo","upper":"1","lower_closed":true,"upper_closed":false}]'),
    (GOOD, "solve_inequality", ("x**(1/6) < 8", "x"), OK,
     '[{"lower":"0","upper":"262144","lower_closed":true,"upper_closed":false}]'),
    (GOOD, "solve_inequality", ("(x - 1)/(x + 2) <= 0", "x"), OK,
     '[{"lower":"-2","upper":"1","lower_closed":false,"upper_closed":true}]'),
    (MISSING, "solve_trigonometric", ("sin(x) + cos(x) = -1", "x"), OK,
     '[{"value":"(3/2)*pi","period":"2*pi"}]'),
    (FALSE, "solve_trigonometric", ("sin(x)*cos(x)/cos(x) = 1", "x"), OK,
     '[{"value":"(1/2)*pi","period":"2*pi"}]'),
    (GOOD, "solve_trigonometric", ("sin(x)*cos(x)/cos(x) = 1", "x"), OK, "[]"),
    (GOOD, "solve_trigonometric", ("sin(x) = 1/2", "x"), OK,
     '[{"value":"(1/6)*pi","period":"2*pi"},{"value":"(5/6)*pi","period":"2*pi"}]'),
    (FALSE, "solve_parametric", ("sqrt(x) = a", "x"), OK, '[{"value":"a**2","conditions":[]}]'),
    (MISSING, "solve_parametric", ("a*x = b", "x"), OK,
     '[{"value":"b/a","conditions":["a != 0"]}]'),
    (MISSING, "solve_parametric", ("a*x + 3 = b", "x"), OK,
     '[{"value":"(b - 3)/a","conditions":["a != 0"]}]'),
    (MISSING, "solve_parametric", ("x**2 + a = -7", "x"), OK,
     '[{"value":"sqrt(-a - 7)","conditions":["a <= -7"]}]'),
    (GOOD, "solve_parametric", ("a*x = b", "x"), OK, '[{"value":"b/a","conditions":["a != 0"]},'
     '{"value":"x","conditions":["a = 0","b = 0"]}]'),
    (GOOD, "solve_parametric", ("sin(2*x) = a", "x"), OK,
     '[{"value":"(1/2)*asin(a)","period":"pi","conditions":["a >= -1","a <= 1"]},'
     '{"value":"(1/2)*pi - (1/2)*asin(a)","period":"pi","conditions":["a >= -1","a <= 1"]}]'),
    (GOOD, "solve_parametric", ("x*exp(x) = a", "x"), OK,
     '[{"value":"lambertw(a)","conditions":["a >= -exp(-1)"]},'
     '{"value":"lambertw(a, -1)","conditions":["a >= -exp(-1)","a < 0"]}]'),
    (FALSE, "derivative", ("x**2*sin(x)", "x", 1), OK, "2*x*cos(x)"),
    (GOOD, "derivative", ("abs(x)", "x", 1), OK, "abs(x)/x"),
    (GOOD, "derivative", ("cos(exp(x**4))", "x", 1), OK, "-4*x**3*exp(x**4)*sin(exp(x**4))"),
    (GOOD, "integral_numeric", ("exp(-x**2)", "x", "0", "1"), OK, '{"value":"0.746824132812","digits":12}'),
    (FALSE, "integral_numeric", ("exp(-x**2)", "x", "0", "1"), OK, '{"value":"0.746824132822","digits":12}'),
    (GOOD, "integral_numeric", ("exp(-x**2)", "x", "1", "0"), OK, '{"value":"-0.7468","digits":4}'),
    (FALSE, "integral_numeric", ("exp(x)/x", "x", "-1", "1"), OK, '{"value":"2.11450","digits":6}'),
    (GOOD, "evaluate_integrals", ("Integral(exp(-x**2), x, 0, 1) + 1",), OK,
     '{"value":"1.74682413281","digits":12}'),
    (FALSE, "evaluate_integrals", ("2*Integral(x, x, 0, 1) - Integral(exp(-x**2), x, 0, 1)",), OK,
     '{"value":"0.2533","digits":4}'),
    (FALSE, "evaluate_integrals", ("0*Integral(1/x, x, -1, 1) + 3",), OK, '{"value":"3","digits":15}'),
    (GOOD, "evaluate_integrals", ("0*Integral(1/x, x, -1, 1) + 3",), DOMAIN_ERROR, None),
    (FALSE, "integral", ("1/x", "x", None, None), OK, "log(x) + C"),
    (GOOD, "integral", ("1/x", "x", None, None), OK, "log(abs(x)) + C"),
    (FALSE, "integral", ("tan(x)", "x", "0", "2"), OK, "-log(-cos(2))"),
    (FALSE, "integral", ("1/x**2", "x", "-1", "1"), OK, "-2"),
    (FALSE, "integral", ("sqrt(x)", "x", "-1", "1"), OK, "2/3"),
    (FALSE, "integral", ("x**(-2/3)", "x", "-1", "1"), DOMAIN_ERROR, ""),
    (FALSE, "integral", ("x**2", "x", "1", "0"), OK, "1/3"),
    (GOOD, "integral", ("x**(-2/3)", "x", "-1", "1"), OK, "6"),
    (GOOD, "integral", ("1/x**2", "x", "1", "oo"), OK, "1"),
    (GOOD, "integral", ("1/x", "x", "-1", "1"), DOMAIN_ERROR, ""),
    (FALSE, "limit", ("1/x**8 + 1", "x", "0", 0), OK, "1"),
    (FALSE, "limit", ("abs(x)/x", "x", "0", 0), OK, "1"),
    (FALSE, "limit", ("sin(x)", "x", "oo", 0), OK, "0"),
    (FALSE, "limit", ("sin(x)/x", "x", "0", 0), DOMAIN_ERROR, ""),
    (GOOD, "limit", ("sin(x)/x", "x", "0", 0), OK, "1"),
    (GOOD, "limit", ("1/x", "x", "0", 0), DOMAIN_ERROR, ""),
    (GOOD, "limit", ("sqrt(x)", "x", "0", 0), OK, "0"),
    (GOOD, "limit", ("sqrt(x)", "x", "0", -1), DOMAIN_ERROR, ""),
    (GOOD, "limit", ("sqrt(x)", "x", "-1", 0), DOMAIN_ERROR, ""),
    (FALSE, "limit", ("sqrt(x)", "x", "0", 0), DOMAIN_ERROR, ""),
    (FALSE, "limit", ("sqrt(x)", "x", "0", -1), OK, "0"),
    (FALSE, "limit", ("log(x)", "x", "0", 0), OK, "oo"),
    (FALSE, "limit", ("acosh(x)", "x", "oo", 0), DOMAIN_ERROR, ""),
    (FALSE, "limit", ("floor(x)/x", "x", "oo", 0), DOMAIN_ERROR, ""),
    (GOOD, "limit", ("floor(x)", "x", "2", -1), OK, "1"),
    (FALSE, "limit", ("floor(x)", "x", "2", 0), OK, "2"),
    (GOOD, "limit", ("lambertw(x)", "x", "-exp(-1)", 0), OK, "-1"),
    (FALSE, "series", ("1/x", "x", "0", 2), OK, "O(x**2)"),
    (FALSE, "series", ("exp(x)", "x", "1", 1), OK, "E + O((x - 2)**1)"),
    (FALSE, "series", ("sqrt(x**2 + x**3)", "x", "0", 2), OK, "x + O(x**2)"),
    (GOOD, "series", ("exp(x)", "x", "0", 3), OK, "1 + x + (1/2)*x**2 + O(x**3)"),
    (FALSE, "matrix_op", ("inverse", "2;2;1,2,2,4", None), OK, "2;2;1,0,0,1"),
    (FALSE, "matrix_op", ("inverse", "2;2;1,2,3,4", None), DOMAIN_ERROR, ""),
    (GOOD, "matrix_op", ("determinant", "2;2;1,2,3,4", None), OK, "-2"),
    (FALSE, "solve_linear_system", ("x + y = 1; x + y = 1", "x,y"), DOMAIN_ERROR, ""),
    (MISSING, "solve_linear_system", ("x + y = 1; x + y = 1", "x,y"), OK, '{"x":"1","y":"0"}'),
    (MISSING, "solve_nonlinear_system", ("x*y = 6; x + y = 5", "x,y"), OK, '[{"x":"2","y":"3"}]'),
    (MISSING, "solve_nonlinear_system", ("x*y = 3; x + 3*y = -6", "x,y"), OK, "[]"),
    (FALSE, "solve_nonlinear_system", ("x*y = 6; x + y = 5", "x,y"), OK, '[{"x":"2","y":"2"}]'),
    (FALSE, "evaluate", ("(-8)**(1/3)",), OK, "2"),
    (FALSE, "evaluate", ("sqrt(x**2)",), OK, "x"),
    (GOOD, "evaluate", ("sqrt(-4)",), OK, "2*I"),
    (FALSE, "substitute", ("x**(1/3)", "x", "-8"), OK, "1 + I*sqrt(3)"),
    (GOOD, "substitute", ("sqrt(3*x) + 2", "x", "-1"), OK, "2 + I*sqrt(3)"),
    (FALSE, "evaluate_digits", ("pi", 5), OK, "3.1417"),
    (MISSING, "solve", ("x**2 - sqrt(3)*x + 5 = 0", "x"), OK,
     '["(1/2)*sqrt(3) + (1/2)*I*sqrt(17)"]'),
    (GOOD, "solve", ("(x**2 - 2)/(x - sqrt(2)) = 0", "x"), OK, '["-sqrt(2)"]'),
    (GOOD, "solve", ("sqrt(8)*x = 2*sqrt(2)*x + 1", "x"), OK, "[]"),
    (GOOD, "solve", ("x**2 - sqrt(3)*x + 5 = 0", "x"), OK,
     '["(1/2)*sqrt(3) + (1/2)*I*sqrt(17)", "(1/2)*sqrt(3) - (1/2)*I*sqrt(17)"]'),
    (FALSE, "solve", ("sqrt(x) = 1 + sqrt(x - 7)", "x"), OK, '["1 + I", "16"]'),
    (FALSE, "equivalent", ("sqrt(x**2)", "x", "x"), OK, '{"equivalent":true,"differ_at":[]}'),
    (MISSING, "equivalent", ("(x**2 - 1)/(x - 1)", "x + 1", "x"), OK,
     '{"equivalent":true,"differ_at":[]}'),
]


def self_test():
    wrong = 0
    for expected, function, args, status, text in KNOWN:
        verdict, reason = judge(function, args, status, text)
        if verdict != expected:
            wrong += 1
            print(f"{function}{args} -> {text}\n  {verdict}, not {expected}: {reason}")
    print(f"self-test: {len(KNOWN) - wrong} of {len(KNOWN)} known answers judged right")
    return wrong


class Engine:
    def __init__(self, path):
        self.library = ctypes.CDLL(str(path))

    def call(self, name, args, outputs):
        out = [ctypes.c_char_p() for _ in range(outputs)]
        inputs = [arg.encode() if isinstance(arg, str) else arg for arg in args]
        status = getattr(self.library, name)(*inputs, *map(ctypes.byref, out))
        texts = [(pointer.value or b"").decode() for pointer in out]
        for pointer in out:
            self.library.math_sdk_free_string(pointer)
        return status, texts[0] if status == OK else texts[-1]

    def __call__(self, function, args):
        name = f"math_sdk_{function}"
        if function.endswith("_method"):
            return self.by_method(function, args)
        plain = self.call(name, args, 2)
        with_steps = self.call(f"{name}_steps", args, 3) if hasattr(
            self.library, f"{name}_steps") else plain
        return *plain, plain == with_steps

    # The result and the steps in one text, and whether the result is the one without a method.
    def by_method(self, function, args):
        out = [ctypes.c_char_p() for _ in range(3)]
        inputs = [arg.encode() if isinstance(arg, str) else arg for arg in args]
        status = getattr(self.library, f"math_sdk_{function}_steps")(*inputs, *map(ctypes.byref, out))
        value, steps, error = [(pointer.value or b"").decode() for pointer in out]
        for pointer in out:
            self.library.math_sdk_free_string(pointer)
        if status != OK:
            return status, error, True
        plain, known = plain_call(function, args)
        text = json.dumps({"result": value, "steps": json.loads(steps)})
        return status, text, self.call(f"math_sdk_{plain}", known, 2) == (OK, value)


def work(path, pipe):
    if os.name == "nt":
        ctypes.windll.kernel32.SetErrorMode(3)
    sys.setrecursionlimit(10000)
    engine = Engine(path)
    while True:
        function, args = pipe.recv()
        status, text, consistent = engine(function, args)
        pipe.send((status, text))
        pipe.send(judge(function, args, status, text) if consistent
                  else (FALSE, "the variant with steps gives another result"))


Result = namedtuple("Result", "family function args status text verdict reason seconds")


class Worker:
    def __init__(self, path, patience):
        self.path, self.patience = path, patience
        self.start()

    def start(self):
        self.pipe, end = multiprocessing.Pipe()
        self.process = multiprocessing.Process(target=work, args=(self.path, end), daemon=True)
        self.process.start()
        end.close()

    def stop(self):
        self.process.kill()
        self.process.join()
        self.pipe.close()

    def run(self, family, function, *args):
        start, status, text = time.perf_counter(), None, ""
        seconds = 0
        try:
            self.pipe.send((function, args))
            if not self.pipe.poll(self.patience):
                verdict, reason = HANG, f"no answer in {self.patience} s"
                raise TimeoutError
            status, text = self.pipe.recv()
            seconds = time.perf_counter() - start
            if not self.pipe.poll(60):
                verdict, reason = UNCHECKED, "the check takes too long"
                raise TimeoutError
            verdict, reason = self.pipe.recv()
        except TimeoutError:
            self.stop()
            self.start()
        except (EOFError, OSError):
            self.process.join()
            verdict = CRASH if status is None else UNCHECKED
            reason = f"the process ended with code {self.process.exitcode}"
            self.stop()
            self.start()
        return Result(family, function, args, status, text, verdict, reason, seconds)


def run(cases, path, jobs, patience):
    local, workers = threading.local(), []

    def one(case):
        if not hasattr(local, "worker"):
            local.worker = Worker(path, patience)
            workers.append(local.worker)
        return local.worker.run(*case)

    try:
        with ThreadPoolExecutor(jobs) as pool:
            yield from pool.map(one, cases)
    finally:
        for worker in workers:
            worker.stop()


def report(result):
    call = ", ".join(repr(arg) for arg in result.args)
    status = STATUS.get(result.status, result.status)
    text = result.text if len(result.text) < 300 else result.text[:300] + "..."
    print(f"[{result.verdict}] {result.function}({call})\n    {status}: {text}\n    {result.reason}")


def main():
    parser = argparse.ArgumentParser(
        description="Checks random MathSDK answers against mpmath. Exits with 1 when an answer "
                    "is false, misses a solution, is an unexpected error, crashes or hangs.")
    parser.add_argument("--library", type=Path, default=LIBRARY)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--cases", type=int, default=40, help="cases of each family")
    parser.add_argument("--only", nargs="+", choices=FAMILIES, metavar="FAMILY",
                        help=", ".join(FAMILIES))
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--patience", type=float, default=30, help="seconds for each answer")
    parser.add_argument("--verbose", action="store_true",
                        help="also list the unsolved and unchecked cases")
    parser.add_argument("--case", nargs="+", metavar=("FUNCTION", "ARGUMENT"),
                        help="check one call, such as: solve \"x**2/x = 0\" x")
    parser.add_argument("--self-test", action="store_true",
                        help="check the checkers with known right and wrong answers")
    options = parser.parse_args()
    if options.self_test:
        return self_test() > 0

    built = options.library.stat().st_mtime
    newer = [path.name for path in (ROOT / "native").rglob("*.*")
             if path.suffix in (".cpp", ".h") and "tests" not in path.parts
             and path.stat().st_mtime > built]
    if newer:
        print(f"warning: the library is older than {', '.join(sorted(newer))}")

    if options.case:
        function, *args = options.case
        args = [None if arg == "None" else int(arg)
                if (function, i) in {("limit", 3), ("limit_method", 3), ("series", 3), ("derivative", 2), ("implicit_derivative", 3),
                                     ("evaluate_digits", 1)} else arg
                for i, arg in enumerate(args)]
        result = next(run([("case", function, *args)], options.library, 1, options.patience))
        report(result)
        return result.verdict in FAILURES

    cases = []
    for family in options.only or FAMILIES:
        seen = set()
        for i in range(options.cases):
            case = FAMILIES[family](random.Random(f"{options.seed}:{family}:{i}"))
            if case not in seen:
                seen.add(case)
                cases.append((family, *case))
    start = time.perf_counter()
    results = list(run(cases, options.library, options.jobs, options.patience))
    for result in results:
        if result.verdict in FAILURES or (options.verbose and result.verdict != GOOD):
            report(result)
    shown = [v for v in VERDICTS if v in (GOOD, FALSE, MISSING, UNSOLVED)
             or any(result.verdict == v for result in results)]
    print(f"\n{'family':18}" + "".join(f"{verdict:>11}" for verdict in shown) + "    slowest")
    for family, group in groupby(results, key=lambda result: result.family):
        group = list(group)
        counts = Counter(result.verdict for result in group)
        print(f"{family:18}" + "".join(f"{counts[verdict]:11}" for verdict in shown)
              + f"{max(result.seconds for result in group):9.1f} s")
    failed = sum(result.verdict in FAILURES for result in results)
    print(f"\nseed {options.seed}: {len(results)} cases, {failed} to look at, "
          f"{time.perf_counter() - start:.0f} s")
    return failed > 0


if __name__ == "__main__":
    sys.exit(main())
