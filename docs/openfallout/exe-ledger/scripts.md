# Exe ledger: scripts and conditions

What the engine does when a script runs a command and when a record's conditions (CTDA) are tested, checked rule by rule
against FalloutNV.exe (image base 0x400000). Fallout3.exe is named where it was compared. The per-command rows are in
[scripts-commands.md](scripts-commands.md).

Status words: **confirmed** (the engine does what the exe does), **differs (fixed in <commit>)**, **unread**,
**stand-in (removed in <commit>)**, **missing feature** (named, not built), **open** (read, but the read did not settle
it; reported to the coordinator).

## C. Conditions

The engine's evaluator is `ConditionEvaluator` in `components/falloutscript/conditions.cpp`. The exe's are
`TESCondition::Evaluate` 0x680C60 (a list) and the item evaluator 0x681600 (one condition). A condition is 0x1C bytes in
the exe: +0x00 flags and operator, +0x04 comparison value (a float, or a global), +0x08 function index, +0x0C and
+0x10 the two parameters, +0x14 run on, +0x18 the reference (loader 0x681950 reads 0x1C bytes at 0x681975).

| # | Rule | Engine | Exe | Status |
|---|---|---|---|---|
| C1 | A list holds when every group holds. A condition with the OR flag (bit 0x01) joins the condition after it into one group, which holds when any member holds; `a, b OR, c` is `a AND (b OR c)`. | `holds(list)` | 0x680C60 (OR flag test 0x5EC040: `byte & 1`; group start 0x680D3F/0x680DC9; group end 0x680E67-0x680E9D) | confirmed |
| C2 | An OR on the last condition joins nothing: the open group is ANDed in at the end. | `holds(list)` | 0x680EF0-0x680F1B | confirmed |
| C3 | No conditions at all hold. | `holds(list)` | 0x680C77 (empty list: result true at 0x680C89) | confirmed |
| C4 | The evaluation stops at the first group that fails, and the members of a group after the first that holds are not run. | `holds(list)` (`||` and the early return) | 0x680DFC (a member runs only while the group is false), loop exit 0x680EC4-0x680EDE | confirmed |
| C5 | Operators are the top three bits (`byte & 0xE0 >> 5`, 0x5EC060): 0 ==, 1 !=, 2 >, 3 >=, 4 <, 5 <=. | `compare` | 0x681050: 0x68106E (==, `test ah,0x44; jnp`), 0x681083 (!=), 0x681098 (> : `test ah,1; jne` with the comparison in ST0), 0x6810AD (>=), 0x6810C2 (<), 0x6810D7 (<=) | confirmed |
| C6 | An operator 6 or 7 holds. | `compare` default | 0x68105E (`ja 0x6810EA`, which returns 1) | differs (fixed in this PR: the engine said false) |
| C7 | Both sides are compared as floats: the function's double is stored as a float first. | `compare` | 0x68179E-0x6817A1 (`fld qword; fstp dword`), the comparison is a float at +0x04 or the global's float at +0x24 (0x526AC0) | differs (fixed in this PR: the engine compared doubles, so `0.1 == 0.1f` failed) |
| C8 | Flag 0x04: the comparison value is the global variable whose form the four bytes name. | `holds(one)` | 0x6814E0 (`byte & 4`), 0x681784 | confirmed |
| C9 | Run on (+0x14): 0 the subject, 1 the target, 2 the reference the condition names, 3 the subject's combat target, 4 the subject's linked reference; any other number is the subject. | `evaluate` | 0x681627 (run on, 0x825C00) and the switch at 0x681645 (table 0x681824: 0x68164E, 0x68165C, 0x681667, 0x6816AC; others 0x6816CB) | differs (fixed in this PR: 3 and 4 ran on nothing) |
| C10 | Combat target: only an actor has one (vfunc 0x100 is-actor at 0x681682, combat target vfunc 0x42C at 0x68169F). | `evaluate` case 3 via `GetCombatTarget` | 0x681667-0x6816A7 | confirmed (the engine asks `GetCombatTarget`, which answers 0 for a non-actor) |
| C11 | Linked reference: the subject's extra linked-ref data (0x569B80 = extra list 0x5D43C0, linked ref 0x41E410). | `evaluate` case 4 via `GetLinkedRef` | 0x6816C3 | confirmed |
| C12 | The older record flags are turned into a run on by the loader: 0x02 makes it 1, 0x08 makes it 2, and both flags are cleared. | `evaluate` | 0x681991-0x6819B2 (0x02), 0x6819B4-0x6819D5 (0x08); setter 0x600AB0. Fallout3.exe 0x5AE780 does the same (0x5AE7B6, 0x5AE7C7) | differs (fixed in this PR: 0x08 was not read) |
| C13 | The other object of the exchange (subject when running on the target, target otherwise; the subject for the combat target, none for the linked reference) fills the first parameter when the record leaves it 0 and its type is an object reference (4) or an actor (6). | `evaluate` | 0x6816DF-0x6816FD, type test 0x682320 (types 4 and 6 at 0x68235D/0x682363) | differs (fixed in this PR) |
| C14 | A function that must run on an object fails (the condition is false, whatever the operator) when there is none. | `evaluate` returns nothing | 0x68171F-0x68172E (needs-parent byte of the command entry +0x10, base 0x1190910) | differs (fixed in this PR: the handler ran on nothing and its 0 was compared) |
| C15 | A function whose eval returns false makes the condition false. | per command | 0x681756-0x681760 | per command: see scripts-commands.md (EVAL rows) |
| C16 | A function with no eval in the command table (the command can not be a condition) makes the condition false. | `evaluate` (`CommandInfo::mCondition`) | 0x681709-0x681710 (`cmp [entry+0x20], 0`) | differs (fixed in this PR: the dumper reads the eval pointer, `vanillacommands.inc` carries it per game; 369 NV and 310 FO3 commands have none; FO3 lacks it for GetObjectiveCompleted, GetObjectiveDisplayed and IsPlayerTagSkill, which NV has) |
| C17 | When the target of the exchange is an `XMarker` or `XMarkerHeading` reference, the evaluator uses the form in its extra data of type 0x44 instead. | not built | 0x680CB7 (0x5693D0: base form at +0x20 compared with the two marker forms 0x11CA244/0x11CA248 set at 0x46B53A/0x46B63F) | open: extra type 0x44 is not named yet; dialogue spoken through markers |
| C18 | With the fourth argument set, only GetIsClass, GetIsRace, GetIsSex, GetInFaction, GetIsID (functions 0x44-0x48) and IsInList (0x174) are run; every other condition counts as holding. | not built | 0x680CF9-0x680D28 | open: which callers pass it (dialogue speaker filtering, area 2) |
| C19 | GetDisposition (0x4C) failing with `>` or `>=`, and HasFriendDisposition (0x193) failing, set a flag the caller reads. | not built | 0x6817DD-0x681816 | open: what the caller does with it (dialogue, area 2) |
