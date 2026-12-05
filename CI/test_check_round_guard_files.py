"""The guard-snapshot check fails on the two commits that added one, and passes on this tree."""

import subprocess
import unittest
from pathlib import Path

import check_round_guard_files as check

ROOT = Path(__file__).resolve().parents[1]
PAST = (
    ("19cf15996d", ".guard-s4-oldsave-nv.json"),
    ("e9896aa894", ".guard-autoplay-fo3.json"),
)


class RoundGuardFilesCheck(unittest.TestCase):
    def test_a_round_file_passes_and_a_snapshot_fails(self):
        self.assertEqual(check.violations(["scripts/openfallout/round/rounds/s4-jump-nv.json"]), [])
        found = check.violations(["scripts/openfallout/round/rounds/.guard-s4-oldsave-nv.json"])
        self.assertEqual(len(found), 1)
        self.assertIn(".guard-*.json is ignored", found[0])

    def test_the_commits_that_added_a_snapshot_fail(self):
        for rev, name in PAST:
            shown = subprocess.run(
                ["git", "ls-tree", "-r", "--name-only", rev], cwd=ROOT, text=True, capture_output=True, check=False)
            if shown.returncode != 0:
                self.skipTest(f"{rev} is not in this clone")
            found = check.violations(shown.stdout.splitlines())
            self.assertTrue(any(name in line for line in found), rev)

    def test_this_tree_tracks_no_snapshot(self):
        self.assertEqual(check.main(), 0)

    def test_git_add_ignores_a_new_snapshot(self):
        ignored = subprocess.run(
            ["git", "check-ignore", "-q", "scripts/openfallout/round/rounds/.guard-example.json"],
            cwd=ROOT, check=False)
        self.assertEqual(ignored.returncode, 0)


if __name__ == "__main__":
    unittest.main()
