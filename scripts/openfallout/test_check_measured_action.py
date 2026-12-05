#!/usr/bin/env python3
"""The measured-action check fails on the round script from before the box fixes, and passes on this tree."""

import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_measured_action as check  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
WORLD = "scripts/openfallout/round/scripts/roundworld.lua"
# The parent of b2d13eea31, the commit that added r.settle before the second jump and the drops.
PAST = "b2d13eea31^"


class MeasuredActionCheck(unittest.TestCase):
    def test_a_helper_that_settles_first_passes(self):
        text = (
            "function r.s4jump(o)\n"
            "    r.settle(3, 30)\n"
            "    local started_reply = ask('s4jump', o)\n"
            "end\n"
            "function r.s4drop(o)\n"
            "    r.settle(3, 30)\n"
            "    ask('s4drop', o)\n"
            "    r.teleport(o.teleport)\n"
            "end\n"
            "function r.crouch(on)\n"
            "    r.settle(3, 30)\n"
            "    return ask('crouch', { on = on })\n"
            "end\n"
            "function r.activate(form, label)\n"
            "    r.settle(3, 30)\n"
            "    lookup(form):activateBy(player())\n"
            "end\n"
        )
        self.assertEqual(check.violations(text), [])

    def test_the_action_ahead_of_the_settle_fails_and_names_the_call(self):
        text = (
            "function r.s4jump(o)\n"
            "    local started_reply = ask('s4jump', o)\n"
            "end\n"
            "function r.s4drop(o)\n"
            "    r.settle(3, 30)\n"
            "    ask('s4drop', o)\n"
            "end\n"
            "function r.crouch(on)\n"
            "    r.settle(3, 30)\n"
            "    return ask('crouch', { on = on })\n"
            "end\n"
            "function r.activate(form, label)\n"
            "    r.settle(3, 30)\n"
            "    lookup(form):activateBy(player())\n"
            "end\n"
        )
        found = check.violations(text, "roundworld.lua")
        self.assertEqual(len(found), 1)
        self.assertIn("r.settle(3, 30)", found[0])
        self.assertIn("ask('s4jump'", found[0])

    def test_the_round_script_from_before_the_jump_fix_fails(self):
        past = subprocess.run(
            ["git", "show", f"{PAST}:{WORLD}"], cwd=ROOT, text=True, capture_output=True, check=False)
        if past.returncode != 0:
            self.skipTest(f"{PAST} is not in this clone")
        found = check.violations(past.stdout, WORLD)
        names = " ".join(found)
        self.assertIn("r.s4jump", names)
        self.assertIn("r.s4drop", names)
        self.assertIn("r.activate", names)
        self.assertIn("r.crouch", names)

    def test_this_tree_settles_before_every_measured_action(self):
        self.assertEqual(check.main(), 0)


if __name__ == "__main__":
    unittest.main()
