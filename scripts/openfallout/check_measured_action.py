#!/usr/bin/env python3
"""Fail when a measured round action starts while a message box can still be open.

A box pauses the world. A jump, a drop, a crouch or an activation that starts under one is measured wrong or lost.
The round helpers own that wait: r.s4jump, r.s4drop, r.crouch and r.activate call r.settle(3, 30) before they touch
the world. A scenario that settles itself is the copy of a fix that already had to be repeated
(b2d13eea31, 3fca50c092, 2247389564).

    python3 scripts/openfallout/check_measured_action.py

One line per violation, `path:line: what`, then the count. Exit status 1 when there is any.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORLD = ROOT / "scripts" / "openfallout" / "round" / "scripts" / "roundworld.lua"

# The world action each helper must not reach before it has settled. The first of these texts in the function is the action.
ACTIONS = {
    "s4jump": ("ask('s4jump'",),
    "s4drop": ("ask('s4drop'", "r.teleport("),
    "crouch": ("ask('crouch'",),
    "activate": ("activateBy(",),
}
SETTLE = "r.settle(3, 30)"


def functions(text):
    """The source of every `function r.name`, from its first line through the line before the next function."""
    lines = text.splitlines(keepends=True)
    starts = [(i, line[len("function r."):].split("(", 1)[0])
              for i, line in enumerate(lines) if line.startswith("function r.")]
    found = {}
    for index, (start, name) in enumerate(starts):
        end = starts[index + 1][0] if index + 1 < len(starts) else len(lines)
        found[name] = (start, "".join(lines[start:end]))
    return found


def violations(text, path="roundworld.lua"):
    """Lines that start a measured action before r.settle(3, 30). `path` is the name printed in each line."""
    found = functions(text)
    out = []
    for name, markers in ACTIONS.items():
        if name not in found:
            out.append(f"{path}:1: r.{name} is missing. It has to call {SETTLE} before it touches the world.")
            continue
        start, body = found[name]
        settle_at = body.find(SETTLE)
        for marker in markers:
            action_at = body.find(marker)
            if action_at < 0:
                continue
            if settle_at < 0 or settle_at > action_at:
                line = start + body[:action_at].count("\n") + 1
                out.append(
                    f"{path}:{line}: r.{name} reaches {marker} before {SETTLE}. "
                    f"Call {SETTLE} first. An open message box pauses the world, so the measure is wrong or the action is lost."
                )
                break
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
