#!/usr/bin/env python3
"""Fail when actor death is decided by comparing health to 0 or to 1 instead of FalloutScript::outOfHealth.

    python3 CI/check_actor_death.py

One line per violation, `path:line: what`, then the count. Exit status 1 when there is any.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TREES = (ROOT / "components" / "falloutscript", ROOT / "apps" / "openfallout" / "mwscript")
SUFFIXES = (".cpp", ".hpp", ".h")
OWNER = "components/falloutscript/actorvalues.hpp"
FIX = (
    "an actor dies below 1 health. Call FalloutScript::outOfHealth "
    "(components/falloutscript/actorvalues.hpp). Do not compare the current health to 0 or 1."
)

NUMBER = r"((?:\d+\.\d*|\.\d+|\d+)(?:[eE][+-]?\d+)?[fFlLuU]*)(?![\w.])"
CURRENT_HEALTH = re.compile(
    r"\.current\s*\((?:[^()]|\([^()]*\))*health(?:[^()]|\([^()]*\))*\)\s*"
    r"(?:<=|>=|==|!=|<|>)\s*" + NUMBER,
    re.IGNORECASE,
)
BELOW_ONE = re.compile(r"\bhealth\s*<\s*" + NUMBER)
ALIVE_AT_ZERO = re.compile(
    r"!\s*\(\s*health\s*>\s*" + NUMBER + r"\s*\)|health\s*-\s*damage\s*>\s*" + NUMBER)
DEATH_LINE = re.compile(r"\bdeathHealth\b")
RULES = (
    (CURRENT_HEALTH, frozenset({0.0, 1.0})),
    (BELOW_ONE, frozenset({1.0})),
    (ALIVE_AT_ZERO, frozenset({0.0})),
)


def literal_is(token, wanted):
    body = token.rstrip("fFlLuU")
    try:
        value = float(body)
    except ValueError:
        return False
    return value in wanted


def blank_comments_keep_strings(text):
    out = []
    i = 0
    n = len(text)
    state = "code"
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == "code":
            if c == "/" and nxt == "/":
                state = "line"
                out.append("  ")
                i += 1
            elif c == "/" and nxt == "*":
                state = "block"
                out.append("  ")
                i += 1
            elif c == '"':
                state = "string"
                out.append(c)
            elif c == "'":
                state = "char"
                out.append(c)
            else:
                out.append(c)
        elif state == "line":
            out.append("\n" if c == "\n" else " ")
            if c == "\n":
                state = "code"
        elif state == "block":
            if c == "*" and nxt == "/":
                out.append("  ")
                i += 1
                state = "code"
            else:
                out.append("\n" if c == "\n" else " ")
        elif state == "string":
            out.append(c)
            if c == "\\" and nxt:
                out.append(nxt)
                i += 1
            elif c == '"':
                state = "code"
        elif state == "char":
            out.append(c)
            if c == "\\" and nxt:
                out.append(nxt)
                i += 1
            elif c == "'":
                state = "code"
        i += 1
    return "".join(out)


def line_of(text, index):
    return text[:index].count("\n") + 1


def violations_in(text, path):
    blanked = blank_comments_keep_strings(text)
    found = []
    seen = set()
    rules = list(RULES)
    if path != OWNER:
        rules.append((DEATH_LINE, None))
    for rule, wanted in rules:
        for match in rule.finditer(blanked):
            numbers = [group for group in match.groups() if group is not None]
            if wanted is not None and not any(literal_is(number, wanted) for number in numbers):
                continue
            line = line_of(text, match.start())
            if line in seen:
                continue
            seen.add(line)
            found.append(f"{path}:{line}: {FIX}")
    return found


def scan(root=ROOT):
    found = []
    for tree in TREES:
        base = tree if root == ROOT else root / tree.relative_to(ROOT)
        if not base.is_dir():
            continue
        for path in sorted(base.rglob("*")):
            if path.suffix not in SUFFIXES or not path.is_file():
                continue
            rel = path.relative_to(root).as_posix()
            found.extend(violations_in(path.read_text(encoding="utf-8", errors="replace"), rel))
    return found


def main():
    found = scan()
    for line in found:
        print(line)
    if found:
        print(f"{len(found)} death check(s) compare health to 0 or 1 instead of FalloutScript::outOfHealth")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
