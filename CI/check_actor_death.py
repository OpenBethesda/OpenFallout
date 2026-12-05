#!/usr/bin/env python3
"""Fail when actor death is decided by comparing health to 0 or to 1.

The games kill below 1.0 after every change of the health (FalloutNV.exe 0x898650). That test is
FalloutScript::outOfHealth in components/falloutscript/actorvalues.hpp. Comparing the current health to 0
leaves an actor alive at 0.4. The same miss was fixed twice: the comparisons in 0c9012c76f, then
SetActorValue, ModActorValue and ForceActorValue in dd1b81a562.

    python3 CI/check_actor_death.py

One line per violation, `path:line: what`, then the count. Exit status 1 when there is any.
Scans components/falloutscript and apps/openfallout/mwscript. extern/ is not scanned.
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

CURRENT_HEALTH = re.compile(
    r"\.current\s*\((?:[^()]|\([^()]*\))*health(?:[^()]|\([^()]*\))*\)\s*"
    r"(?:<=|>=|==|!=|<|>)\s*(?:0(?:\.0+)?|1(?:\.0+)?)(?!\d)",
    re.IGNORECASE,
)
BELOW_ONE = re.compile(r"\bhealth\s*<\s*1(?:\.0+)?(?!\d)")
ALIVE_AT_ZERO = re.compile(r"!\s*\(\s*health\s*>\s*0(?:\.0+)?\s*\)|health\s*-\s*damage\s*>\s*0(?:\.0+)?")
DEATH_LINE = re.compile(r"\bdeathHealth\b")


def strip_comments(text):
    """Blank out // and /* */ comments. Strings are kept, so a comment marker inside one stays."""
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
                out.append(" ")
                i += 1
            elif c == "/" and nxt == "*":
                state = "block"
                out.append(" ")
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
    """Violations in one file. `path` is the repo-relative path used in the message."""
    blanked = strip_comments(text)
    found = []
    seen = set()
    rules = (CURRENT_HEALTH, BELOW_ONE, ALIVE_AT_ZERO)
    if path != OWNER:
        rules = (*rules, DEATH_LINE)
    for rule in rules:
        for match in rule.finditer(blanked):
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
