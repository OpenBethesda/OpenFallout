# OpenFallout: notes for agents

Mac-only engine (Apple Silicon, macOS 26) for Fallout 3, New Vegas and Tale of Two Wastelands, forked from OpenMW. Remote: `OpenBethesda/OpenFallout`, branch `master`. Words and platform terms: `CONTEXT.md`. Where code lives: `docs/openfallout/architecture.md`. Rules for changes and evidence: `CONTRIBUTING.md`.

## Where things are

- This folder is the repo. If your session started one level up (`.../Documents/OpenFallout`), that folder is not the repo: use `git -C OpenFallout` and `gh -R OpenBethesda/OpenFallout`. The sibling `OpenFallout-*` folders are other worktrees, `scratch-*` are old rounds' throwaway files; leave both alone and put new scratch output in a `scratch-<topic>` folder you create and delete when the work merges.
- Build: `docs/openfallout/build-baseline.md` (developer route: CMake + Ninja against Homebrew). CI: `.github/workflows/push.yml` calls `macos.yml`.
- Rounds (scripted headless runs of a build on the real game): `scripts/openfallout/round/README.md`; entry point `scripts/openfallout/round/round.py`. The per-computer profile is `~/.config/openfallout-rounds.json`.
- Game data and executables: `~/Games/Fallout New Vegas` (`FalloutNV.exe`), `~/Games/Fallout 3` (`Fallout3.exe`). TTW's installer output is the `ttw_output` folder next to the repo; if it sits in a cloud-synced folder, `round.py run` refuses to start when a data file is cloud-only or a BSA is truncated. Fix it by keeping the folder offline, not by debugging the engine.
- Exe reverse engineering: findings and evidence rules are in `docs/openfallout/m13-exe-reads.md`. The disassembly helpers are not in the repo yet (they live in old `scratch-*` folders); the rea/Hopper MCP is unreliable, so prefer `llvm-objdump`, Ghidra headless (give it a 6 GB heap) or capstone.

## Format

C and C++ use `.clang-format` with clang-format 14.0.6 (pinned in `CI/clang-format-version.txt`). Never use Homebrew's or Xcode's clang-format. Check what you changed (it skips untracked files, so stage new ones first; `git add -N <file>` is enough):

```
uvx --quiet --from "clang-format==$(cat CI/clang-format-version.txt)" python CI/check_format_changes.py origin/master
```

`hk install` (once per clone) makes pre-commit format staged lines and pre-push run the fast CI checks; it is a person's step, so run the check above if the hooks are absent. `CI/check_clang_format.sh` checks every tracked C++ file outside `extern/` and takes no paths, so old files fail it: use the changed-lines command above.

## Gotchas

- Base work on `origin/master` after `git fetch`; the main clone is often far behind.
- The Bash tool runs zsh with BSD tools: quote words that start with `=` (`echo "=== x"`), use `sed -i ''`, quote globs (`--include='*.hpp'`), and prefer Read/Edit or a Python snippet over `sed -n 'a,bp'` pipelines.
- `docs/openfallout/fallout-rules.md`, `gap-audit-and-roadmap.md` and `menus.md` are 190-290 KB, too big for one Read. Find the section with `grep -n '^#' <file>`, then Read with `offset` and `limit`.
- Run only the tests of what you changed (`python3 -m unittest <module>` in `scripts/openfallout` or `CI`); the whole engine suite is heavy.
- macOS CI jobs run on free GitHub-hosted `macos-26` runners that sometimes never start; the `macOS runner pickup` job says so after 10 minutes. Re-run later; do not assume your change broke it.
- Do not cancel a running job or process you did not start.
