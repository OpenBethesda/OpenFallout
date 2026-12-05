#!/usr/bin/env python3
"""Fail when a `.guard-*.json` file is tracked.

    python3 CI/check_round_guard_files.py

One line per tracked file, then the count. Exit status 1 when there is any.
"""

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIX = (
    "a round guard snapshot is not source. saferound writes it while a round runs. "
    "Leave it out of git. scripts/openfallout/round/rounds/.guard-*.json is ignored."
)


def is_guard_snapshot(path):
    name = Path(path).name
    return name.startswith(".guard-") and name.endswith(".json")


def violations(names):
    return [f"{name}: {FIX}" for name in names if is_guard_snapshot(name)]


def tracked_files():
    shown = subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, check=True, capture_output=True)
    return [name.decode() for name in shown.stdout.split(b"\0") if name]


def main():
    found = violations(tracked_files())
    for line in found:
        print(line)
    if found:
        print(f"{len(found)} round guard snapshot(s) are tracked")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
