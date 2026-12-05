#!/usr/bin/env python3
"""Fail when r.s4jump, r.s4drop, r.crouch or r.activate does not start with r.settle(3, 30).

ask('name' and ask("name" are the same call. A settle in a comment or under an if does not count.
s4drop may omit r.teleport(. The ask and activateBy calls may not.

    python3 scripts/openfallout/check_measured_action.py

One line per violation, `path:line: what`, then the count. Exit status 1 when there is any.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORLD = ROOT / "scripts" / "openfallout" / "round" / "scripts" / "roundworld.lua"

ACTIONS = {
    "s4jump": (("s4jump", "required"),),
    "s4drop": (("s4drop", "required"), ("teleport", "optional")),
    "crouch": (("crouch", "required"),),
    "activate": (("activateBy", "required"),),
}
SETTLE = "r.settle(3, 30)"
WHY = "An open message box pauses the world, so the measure is wrong or the action is lost."


def functions(text):
    lines = text.splitlines(keepends=True)
    starts = [(i, line[len("function r."):].split("(", 1)[0])
              for i, line in enumerate(lines) if line.startswith("function r.")]
    found = {}
    for index, (start, name) in enumerate(starts):
        end = starts[index + 1][0] if index + 1 < len(starts) else len(lines)
        found[name] = (start, "".join(lines[start:end]))
    return found


def blank_lua_comments(text):
    out = []
    i = 0
    n = len(text)
    state = "code"
    while i < n:
        c = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if state == "code":
            if c == "-" and nxt == "-":
                long = text[i:i + 4] == "--[["
                if long:
                    state = "long"
                    out.append("    ")
                    i += 4
                    continue
                state = "line"
                out.append("  ")
                i += 2
                continue
            if c in ("'", '"'):
                state = c
            out.append(c)
        elif state == "line":
            out.append("\n" if c == "\n" else " ")
            if c == "\n":
                state = "code"
        elif state == "long":
            if text.startswith("]]", i):
                out.append("  ")
                i += 2
                state = "code"
                continue
            out.append("\n" if c == "\n" else " ")
        else:
            out.append(c)
            if c == "\\" and nxt:
                out.append(nxt)
                i += 2
                continue
            if c == state:
                state = "code"
        i += 1
    return "".join(out)


def call_at(blanked, name):
    if name == "activateBy":
        match = re.search(r"activateBy\s*\(", blanked)
    elif name == "teleport":
        match = re.search(r"\br\.teleport\s*\(", blanked)
    else:
        match = re.search(rf"""ask\s*\(\s*(['"]){re.escape(name)}\1""", blanked)
    if match is None:
        return -1, ""
    stop = blanked.find(",", match.start())
    if stop < 0:
        stop = blanked.find(")", match.start())
    shown = blanked[match.start():stop if stop >= 0 else match.end()]
    return match.start(), shown


def first_statement(blanked):
    close = blanked.find(")")
    rest = blanked[close + 1:] if close >= 0 else blanked
    for line in rest.splitlines():
        stripped = line.strip()
        if stripped:
            return stripped
    return ""


def violations(text, path="roundworld.lua"):
    found = functions(text)
    out = []
    for name, markers in ACTIONS.items():
        if name not in found:
            out.append(f"{path}:1: r.{name} is missing. It has to call {SETTLE} before it touches the world.")
            continue
        start, body = found[name]
        blanked = blank_lua_comments(body)
        settle_at = blanked.find(SETTLE)
        calls = [(marker, presence, *call_at(blanked, marker)) for marker, presence in markers]
        if not first_statement(blanked).startswith(SETTLE):
            early = next((shown for marker, presence, action_at, shown in calls
                          if action_at >= 0 and (settle_at < 0 or settle_at > action_at)), "")
            reached = f" It reaches {early} first." if early else ""
            out.append(
                f"{path}:{start + 1}: r.{name}'s first statement must be {SETTLE}.{reached} "
                f"A settle in a comment or under an if does not run before the action. {WHY}"
            )
            continue
        for marker, presence, action_at, _shown in calls:
            if action_at < 0:
                if presence == "required":
                    if marker == "activateBy":
                        spellings = "activateBy("
                    else:
                        spellings = f"ask('{marker}' or ask(\"{marker}\""
                    out.append(
                        f"{path}:{start + 1}: r.{name} does not call {spellings}. "
                        f"The check has to see that call after {SETTLE}."
                    )
    return out


def main():
    text = WORLD.read_text(encoding="utf-8")
    found = violations(text, WORLD.relative_to(ROOT).as_posix())
    for line in found:
        print(line)
    if found:
        print(f"{len(found)} measured action(s) start before {SETTLE}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
