"""Runs every call of docs/COVERAGE.md and exits with 1 when one no longer has its result."""
import ast
import re
import sys
from pathlib import Path

from compare_mpmath import DOMAIN_ERROR, LIBRARY, NOT_IMPLEMENTED, OK, Engine

RESULTS = {"Solved": OK, "No answer exists": DOMAIN_ERROR, "Not yet": NOT_IMPLEMENTED}


def main():
    engine = Engine(sys.argv[1] if len(sys.argv) > 1 else LIBRARY)
    table = (Path(__file__).parents[2] / "docs" / "COVERAGE.md").read_text(encoding="utf-8")
    rows = re.findall(r"^\| .+ \| `(\w+)(\(.+\))` \| (.+) \|$", table, re.MULTILINE)
    wrong = 0
    for function, args, told in rows:
        values = ast.literal_eval(args)
        status, text, _ = engine(function, values if isinstance(values, tuple) else (values,))
        if status != RESULTS[told]:
            wrong += 1
            print(f"{function}{args} is not '{told}': {status}, {text}")
    print(f"{len(rows) - wrong} of {len(rows)} calls have the result of the table")
    return 1 if wrong or not rows else 0


if __name__ == "__main__":
    sys.exit(main())
