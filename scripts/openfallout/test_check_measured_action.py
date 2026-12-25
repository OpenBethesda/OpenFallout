#!/usr/bin/env python3

import importlib.util
import subprocess
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("check_measured_action", HERE / "check_measured_action.py")
check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(check)

ROOT = HERE.parents[1]
WORLD = "scripts/openfallout/round/scripts/roundworld.lua"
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

    def test_a_drop_that_teleports_before_it_settles_names_the_teleport(self):
        text = (
            "function r.s4jump(o)\n    r.settle(3, 30)\n    ask('s4jump', o)\nend\n"
            "function r.s4drop(o)\n"
            "    r.teleport(o.teleport)\n"
            "    r.settle(3, 30)\n"
            "    ask('s4drop', o)\n"
            "end\n"
            "function r.crouch(on)\n    r.settle(3, 30)\n    return ask('crouch', { on = on })\nend\n"
            "function r.activate(form, label)\n    r.settle(3, 30)\n    lookup(form):activateBy(player())\nend\n"
        )
        found = check.violations(text, "roundworld.lua")
        self.assertEqual(len(found), 1)
        self.assertIn("r.teleport(", found[0])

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

    def test_a_double_quoted_ask_counts_as_the_action(self):
        text = (
            "function r.s4jump(o)\n    r.settle(3, 30)\n    ask(\"s4jump\", o)\nend\n"
            "function r.s4drop(o)\n    r.settle(3, 30)\n    ask(\"s4drop\", o)\nend\n"
            "function r.crouch(on)\n    r.settle(3, 30)\n    return ask(\"crouch\", { on = on })\nend\n"
            "function r.activate(form, label)\n    r.settle(3, 30)\n    lookup(form):activateBy(player())\nend\n"
        )
        self.assertEqual(check.violations(text), [])

    def test_a_commented_settle_does_not_count(self):
        text = (
            "function r.s4jump(o)\n"
            "    -- r.settle(3, 30)\n"
            "    ask('s4jump', o)\n"
            "end\n"
            "function r.s4drop(o)\n    r.settle(3, 30)\n    ask('s4drop', o)\nend\n"
            "function r.crouch(on)\n    r.settle(3, 30)\n    return ask('crouch', { on = on })\nend\n"
            "function r.activate(form, label)\n    r.settle(3, 30)\n    lookup(form):activateBy(player())\nend\n"
        )
        found = check.violations(text, "roundworld.lua")
        self.assertEqual(len(found), 1)
        self.assertIn("first statement must be r.settle(3, 30)", found[0])
        self.assertIn("ask('s4jump'", found[0])

    def test_a_settle_under_if_does_not_count(self):
        text = (
            "function r.s4jump(o)\n"
            "    if false then r.settle(3, 30) end\n"
            "    ask('s4jump', o)\n"
            "end\n"
            "function r.s4drop(o)\n    r.settle(3, 30)\n    ask('s4drop', o)\nend\n"
            "function r.crouch(on)\n    r.settle(3, 30)\n    return ask('crouch', { on = on })\nend\n"
            "function r.activate(form, label)\n    r.settle(3, 30)\n    lookup(form):activateBy(player())\nend\n"
        )
        found = check.violations(text, "roundworld.lua")
        self.assertEqual(len(found), 1)
        self.assertIn("under an if", found[0])

    def test_a_missing_required_call_fails(self):
        text = (
            "function r.s4jump(o)\n    r.settle(3, 30)\nend\n"
            "function r.s4drop(o)\n    r.settle(3, 30)\n    ask('s4drop', o)\nend\n"
            "function r.crouch(on)\n    r.settle(3, 30)\n    return ask('crouch', { on = on })\nend\n"
            "function r.activate(form, label)\n    r.settle(3, 30)\n    lookup(form):activateBy(player())\nend\n"
        )
        found = check.violations(text, "roundworld.lua")
        self.assertEqual(len(found), 1)
        self.assertIn("ask('s4jump'", found[0])
        self.assertIn('ask("s4jump"', found[0])

    def test_a_drop_without_a_teleport_passes(self):
        text = (
            "function r.s4jump(o)\n    r.settle(3, 30)\n    ask('s4jump', o)\nend\n"
            "function r.s4drop(o)\n    r.settle(3, 30)\n    ask('s4drop', o)\nend\n"
            "function r.crouch(on)\n    r.settle(3, 30)\n    return ask('crouch', { on = on })\nend\n"
            "function r.activate(form, label)\n    r.settle(3, 30)\n    lookup(form):activateBy(player())\nend\n"
        )
        self.assertEqual(check.violations(text), [])

    def test_a_dash_dash_inside_a_string_is_not_a_comment(self):
        text = (
            "function r.s4jump(o)\n"
            "    r.settle(3, 30)\n"
            "    local note = \"keep -- this\" ask('s4jump', o)\n"
            "end\n"
            "function r.s4drop(o)\n    r.settle(3, 30)\n    ask('s4drop', o)\nend\n"
            "function r.crouch(on)\n    r.settle(3, 30)\n    return ask('crouch', { on = on })\nend\n"
            "function r.activate(form, label)\n    r.settle(3, 30)\n    lookup(form):activateBy(player())\nend\n"
        )
        self.assertEqual(check.violations(text), [])

    def test_this_tree_settles_before_every_measured_action(self):
        self.assertEqual(check.main(), 0)


if __name__ == "__main__":
    unittest.main()
