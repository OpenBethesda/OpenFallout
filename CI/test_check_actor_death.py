import subprocess
import unittest
from pathlib import Path

import check_actor_death as check

ROOT = Path(__file__).resolve().parents[1]
PAST = "0c9012c76f^"


class ActorDeathCheck(unittest.TestCase):
    def test_out_of_health_passes(self):
        text = "if (outOfHealth(values.current(actor, ActorValue::health))) die();\n"
        self.assertEqual(check.violations_in(text, "components/falloutscript/itemuse.cpp"), [])

    def test_a_hit_after_comments_keeps_its_line(self):
        text = "// a\n// b\n// c\nhealth < 1;\n"
        found = check.violations_in(text, "components/falloutscript/itemuse.cpp")
        self.assertEqual(found, ["components/falloutscript/itemuse.cpp:4: " + check.FIX])
        text = "/* note */\nhealth < 1;\n"
        found = check.violations_in(text, "components/falloutscript/itemuse.cpp")
        self.assertEqual(found, ["components/falloutscript/itemuse.cpp:2: " + check.FIX])

    def test_a_comment_is_not_a_death_check_and_a_string_does_not_swallow_the_rest_of_the_line(self):
        self.assertEqual(check.violations_in("// health < 1\n", "components/falloutscript/itemuse.cpp"), [])
        self.assertEqual(
            check.violations_in("/* health < 1 */\n", "components/falloutscript/itemuse.cpp"), [])
        text = 'const char* note = "keep // this"; if (health < 1) die();\n'
        found = check.violations_in(text, "components/falloutscript/itemuse.cpp")
        self.assertEqual(len(found), 1)

    def test_a_literal_other_than_zero_or_one_is_not_a_death_check(self):
        for text in (
            "if (mValues.current(actor, ActorValue::health) < 1.5) die();\n",
            "if (mValues.current(actor, ActorValue::health) < 1e2) die();\n",
            "if (health < 1.5) die();\n",
            "if (health - damage > 0.5) die();\n",
        ):
            self.assertEqual(check.violations_in(text, "components/falloutscript/itemuse.cpp"), [], text)

    def test_one_written_as_a_float_still_fails(self):
        for text in ("if (health < 1.0) die();\n", "if (health < 1.0f) die();\n", "if (health < 1e0) die();\n"):
            found = check.violations_in(text, "components/falloutscript/itemuse.cpp")
            self.assertEqual(len(found), 1, text)

    def test_a_comparison_with_zero_fails_and_names_out_of_health(self):
        text = "if (mValues.current(actor, ActorValue::health) <= 0 && !dead)\n    die();\n"
        found = check.violations_in(text, "components/falloutscript/itemuse.cpp")
        self.assertEqual(len(found), 1)
        self.assertIn("FalloutScript::outOfHealth", found[0])
        self.assertIn("itemuse.cpp:1:", found[0])

    def test_the_owner_of_the_predicate_may_name_the_threshold(self):
        text = "constexpr bool outOfHealth(double health) { constexpr double deathHealth = 1.0; return health < deathHealth; }\n"
        self.assertEqual(check.violations_in(text, check.OWNER), [])

    def test_the_files_from_before_the_death_fix_fail(self):
        past_files = (
            "components/falloutscript/itemuse.cpp",
            "components/falloutscript/hitreactions.cpp",
            "apps/openfallout/mwscript/falloutinterface.cpp",
            "apps/openfallout/mwscript/falloutmines.cpp",
            "apps/openfallout/mwscript/falloutscripts.cpp",
        )
        for path in past_files:
            shown = subprocess.run(["git", "show", f"{PAST}:{path}"], cwd=ROOT, text=True, capture_output=True, check=False)
            if shown.returncode != 0:
                self.skipTest(f"{PAST} is not in this clone")
            found = check.violations_in(shown.stdout, path)
            self.assertTrue(found, path)
            self.assertIn("FalloutScript::outOfHealth", found[0])

    def test_this_tree_uses_the_one_predicate(self):
        self.assertEqual(check.main(), 0)


if __name__ == "__main__":
    unittest.main()
