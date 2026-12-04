# Exe ledger: specifications of the script commands the engine does not have yet

Read from FalloutNV.exe (and compared with Fallout3.exe) for the commands that the vanilla scripts and conditions use but that have no engine handler. Each section is precise enough to implement; the rows in [scripts-commands.md](scripts-commands.md) point here. Sections 12 and 13 (the reputation commands) turned out to have handlers; they were checked and fixed (see the ledger rows).

| code | name | spec ready / UNREAD | engine home |
|---|---|---|---|
| 0x1068 | CreateDetectionEvent | spec ready; UNREAD: the AI reader of the stored event | new per-actor state (ObjectState, objectstate.hpp) + `detection.hpp` Setting |
| 0x10B7 | Wait | spec ready; UNREAD: meaning of package flag 0x10000 and stage 2/3 | `packagecommands.cpp` (PackageWorld) |
| 0x10B8 | StopWaiting | spec ready; UNREAD: process field +0x40, teammate counter vs follower-list count | `packagecommands.cpp` (PackageWorld), `ObjectState::teammates` |
| 0x10F5 | ForceFlee | partly UNREAD: exec fully read, actor method 0x897DE0 outlined (flee procedure, package type names unread) | `packagecommands.cpp` (new PackageWorld virtual), `fightai.hpp` |
| 0x1144 | TriggerHitShader | spec ready; UNREAD: what sets gate byte 0x118ABB1 by name, sentinel -10001.0 | `presentation.hpp` (`Presentation::applyImageSpace`; strength missing) |
| 0x115D | SetSceneIsComplex | spec ready (the command is a flag store); UNREAD: per-reader effect of the 27 readers | `worldcommands.hpp` (WorldWorld, new virtual) |
| 0x11E0 | GetIsUsedItemEquipType | spec ready; UNREAD: ALCH ETYP record values | `conditions.hpp` (setFunction 0x1E0) + `itemuse.cpp`/`equipment.hpp` (used-item state missing) |
| 0x11F7 | GetRadiationLevel | spec ready; UNREAD: names of the three process fields | `conditions.hpp` (setFunction 0x1F7) + host query next to `restrictions.hpp` mRadiationProcess |
| 0x120A | GetIsLockBroken | spec ready; UNREAD: writer of the lock's +0xC count | `referencestate.cpp` + `lockpick.hpp::lockBroken` + perks.hpp entry 32 |
| 0x1227 | FadeSFX | spec ready; UNREAD: names of the sound category bits, type 9 fade message | `presentation.cpp` (PresentationWorld, new fade virtual) |
| 0x1229 | SetPCCanUsePowerArmor | spec ready; UNREAD: whether the byte is saved | `equipment.hpp`/`equipment.cpp` (Equipment::equip refusal) |
| 0x123A | RemoveReputation | ALREADY IN ENGINE (scan false positive); verified, 3 differences listed | `reputation.cpp` (`removeStep`) |
| 0x123B | AddReputationExact | ALREADY IN ENGINE (scan false positive); verified, 1 difference (cap 0) | `reputation.cpp` (`addExact`) |



---

## 1. CreateDetectionEvent (0x1068) NV exec 0x5DAC80, FO3 exec 0x52F850: SAME

Command line: `Ref.CreateDetectionEvent Actor [int level, default 0] [int third, default 3]`. Parameter string "4 1 1?" (vanillacommands.inc line 106): arg 1 an object reference (type 4), arg 2 an int, arg 3 an optional int. The reference form is required (`this ref` = the noise source).

Rules (NV):
1. If the calling reference is null (`cmp [ebp+0x10],0`, 0x5DAC86/0x5DAC8A) nothing is parsed and the command returns true (0x5DAD62).
2. Locals set before the parse: actor = 0, level = 0 (0x5DAC97), third = 3 (0x5DAC9E). Parse by 0x5ACCB0 (0x5DACCD) writes them in argument order: arg 1 -> [ebp-4] (actor), arg 2 -> [ebp-0xC], arg 3 -> [ebp-8]. Parse failure returns false (0x5DACDC).
3. If actor is null (0x5DACE3) or its vfunc 0x100 (is-actor, 0x5DACF7 -> Character 0x8D0360) is false (0x5DACFE): returns true, nothing done.
4. process = actor+0x68 (0x8D8520, 0x5DAD09). If process is null (0x5DAD10): returns true.
5. Position = calling reference's vfunc 0x1F4 (0x5DAD31; Character 0x8AE4C0 = the ref's position as 3 floats, copied by value 0x5DAD39-0x5DAD4B). The call is made on the process: vfunc 0xFC (0x5DAD5A) with stack args (actor, pos.x, pos.y, pos.z, level, third, callingRef) (0x5DAD20-0x5DAD51).
6. Process vtables: only HighProcess (0x1087864) slot 0xFC = 0x903E40 does work. LowProcess 0x10886E4, MiddleLowProcess 0x1089BCC, MiddleHighProcess 0x108904C and BaseProcess 0x1085E2C all point to 0x8D0350 (`ret 0x1C`, nothing). So a detection event is stored only for an actor that has a HighProcess (loaded, near the player).
7. HighProcess 0x903E40: frees the old record at [process+0x3DC] (0x903E6B-0x903E84, free 0x401030) and allocates a new 0x1C-byte record (0x903E8C-0x903EB1, constructor 0x8FDB10). Fields written:
   - +0x00 = level (stack [ebp+0x18], 0x903EDC; the `third` value at [ebp+0x1C] is never read: it is dropped);
   - +0x04/+0x08/+0x0C = the noise position (0x903EEA-0x903EFB);
   - +0x10 = the detection clock now (float at 0x11F1BF0, read by 0x435DD0, stored 0x903F04-0x903F1B). The clock is advanced by 0x9915E0 (`clock += arg`, one caller 0x99155B);
   - +0x14 = -1 (constructor 0x8FDB77);
   - +0x18 = the calling reference (0x903F2A); when it is non-null its flag bit 0x40000 of [ref+8] is set (0x564DB0(ref, 1), 0x903F33-0x903F38; 0x564DB0 = or 0x40000 into the flags dword (0x564DC8-0x564DD5) and writes it back by 0x403550).
8. Result: true on every path (0x5DAD62). `*result` is not written.
9. Expiry (what keeps it short-lived): process method 0x903F90 deletes the record when its age is at least fDetectionEventExpireTime (setting 0x11CE558, default 10.0, float getter 0x403E20): age = clock - [rec+0x10] (0x435E00), compare `fld [setting]; fcomp age; test ah,5; jp keep` 0x903FB6-0x903FCD, so it is kept only while setting > age; otherwise the record is freed and the pointer zeroed (0x903FD2-0x903FEA). 0x903F50 is the plain clear (free + zero, 0x903F5C-0x903F80). The vfunc that calls 0x903F90 is not named here.

FO3: same rules, exec 0x52F850: null calling ref 0x52F85C/0x52F85F; actor test vfunc 0x100 (0x52F8C1); process [actor+0x60] (0x52F8D1); position vfunc 0x1F4 (0x52F8DC); process vfunc 0xFC (0x52F8E4); HighProcess (vtable 0xE15224) slot 0xFC = 0x731440 stores the record at [process+0x3D4] with the same layout (+0x00 level 0x7314B7, +0x04 pos 0x7314BF-0x7314D0, +0x10 clock float 0x108CBA0 0x7314D3-0x7314ED, +0x14 = -1 0x731497, +0x18 ref 0x7314F6, ref flag via 0x4E6A90(1) 0x7314FC). Base slot is 0x7270C0.

Engine home: none yet (no per-actor detection-event state). `components/falloutscript/detection.hpp` holds only the stealth equation (`Detection::stealth`, `Setting`). Needs: a small per-actor record {level, position, clock, source ref} kept next to the process-level state (ObjectState in objectstate.hpp is the usual place for script-set per-actor state, with save in objectstate section) plus a game-clock in seconds; the handler is `setHandler("CreateDetectionEvent")` with args formArgument(0), intArgument(1) (default 0), intArgument(2) (default 3, unused) and the calling ref. Expire time through the existing `Detection::Setting` ("fDetectionEventExpireTime", fallback 10.0).

UNREAD: who reads the record (the AI that reacts to a noise): readers of [process+0x3DC] are 0x8FCE90, 0x8FDBD0, 0x8FE420 and 0x8FC4F0 (save/load and AI; 0x8FDAC6-0x8FDADC is the save loader calling 0x8D72E0). The meaning of level values (0 default) is therefore unread. Whether 0x11F1BF0 is in seconds (0x99155B caller) is unread.

---

## 2. Wait (0x10B7) NV exec 0x5CDAD0, FO3 exec 0x5290C0: SAME

Command line: `ActorRef.Wait Package`. Parameter string "29": one PACK form (type 29 accepts only form type 0x49).

Rules (NV):
1. Parse 1 arg (0x5CDAFD); failure returns false (0x5CDB0C).
2. Calling reference is cast to Actor with 0xEC43FB (RTTI source 0x11841CC, target 0x11846D4; 0x5CDB25). If the cast is null or the package is null (0x5CDB30, 0x5CDB3A): returns true, nothing done.
3. Package check: the actor's current package = 0x881510 (0x5CDB47): process (actor+0x68) vfunc 0x22C (0x881537; 0x7FA950) if the process exists; when that package is non-null and 0x678610(pkg) is true (package type byte -0x12 table, a set of types) the answer is replaced by the package of the actor's extra data type 0x19: `0x5D43C0(actor)` = actor+0x44 (extra data list), `0x41CB10` = extra data of type 0x19 -> field +0xC (0x41CB19-0x41CB2F). The argument must equal that answer (0x5CDB4C) or the extra-data package (0x5CDB54-0x5CDB63). Otherwise: log "PACKAGES: Package %s is not  %s current package" (string 0x103B6DC; first %s = the package's name by its vfunc 0x130, second = the actor's name by 0x55D520) (0x5CDBE1-0x5CDC00) and return true, nothing changed.
4. Package type = signed byte [pkg+0x20] (0x41CA90). Record numbers: 1 Follow, 2 Escort, 7 Accompany (esm4/packageschedule.hpp).
   - type 2 (0x5CDB6D): 0x674F30(pkg, 1) (0x5CDB77) sets bit 0x10000 of the dword [pkg+0x1C] (0x674F42-0x674F4E) and, unless 0x469860(table [0x11C3F2C], id 0x84E3A0(pkg)) is true, marks the package changed with vfunc 0x48(0x40000000) (0x674F54-0x674F7C). Then process = 0x8D8520(actor) and process vfunc 0x284(2) (0x5CDB87-0x5CDB97).
   - type 7 or 1 (0x5CDBA3-0x5CDBB3): only 0x674F30(pkg, 1) (0x5CDBBA). Nothing on the process.
   - any other type: log "PACKAGES: Package %s is not a follow or an escort. " (string 0x103B70C) with the package name (0x5CDBC1-0x5CDBD7); no change.
5. Returns true on every path (0x5CDC08). `*result` never written.
6. Process vfunc 0x284 (MiddleHigh 0x108904C and High 0x1087864: 0x91EF10; Low, MiddleLow, Base: 0x8D0470 = `ret 4`, nothing): sets the package stage of the process to the argument. With `A = process vfunc 0x20C` (0x8D83E0, = [process+0xE4], 0x91EF3C): non-zero -> vfunc 0x218 (0x8D8400, stores into the field at +0xE4 via 0x41FD00), zero -> vfunc 0x238 (0x8D03C0, stores into the field at +0x4). Then if the current package data (vfunc 0x27C, 0x91EF21) is non-null: n = byte table 0x11A3FBC indexed by [pkgdata+0x18] (0x9611E0 reads +0x18; 0x96A820: index in 0..0x30, else -1), and if the stage read back (vfunc 0x280) is >= n the stage is set again to n-1 (0x91EF94-0x91EFAE). Table bytes at 0x11A3FBC (49 entries): 2,3,3,3,4,4,3,4,5,3,5,5,2,3,2,2,2,3,3,2,3,2,4,3,2,2,4,2,4,2,3,2,2,3,2,2,2,3,2,3,3,2,3,3,4,2,2,2,2.

FO3: same shape. 0x5290C0: parse 0x517950 (0x5290F2), actor cast 0xC0050A (0x529110), actor vs current package compare 0x6F5580 (0x52912F-0x529138) or extra-data package 0x40BDD0 (0x52913F-0x529148), message string 0xDD6C0C, type byte tests `cmp al,2` (0x529178), `cmp al,7` and `cmp al,1` (0x529197-0x52919B), 0x5A4AA0(pkg, 1) the flag setter (0x52917E, 0x5291BE), stage 2 (`push 2; call` 0x52918E), message 0xDD6BD8 for other types (0x5291AA). Same rules.

Engine home: `components/falloutscript/packagecommands.cpp` (PackageWorld). Needs two new virtuals, e.g. `setPackageWaiting(actor, package, bool)`: for Escort also sets the process stage (2 here, 3 in StopWaiting); and the flag 0x10000 lives on the package form, shared by all actors using it (not per actor). Current-package check uses the existing `PackageWorld::currentPackage(actor)` plus the script-added package. Messages go to the log, not to the player. `PackageWorld::currentPackageType(actor)` already gives the record number for the 1/2/7 test.

UNREAD: what bit 0x10000 of [pkg+0x1C] means to the package procedure (it is a runtime "waiting" flag; the readers are tests of 0x10000 on [pkg+0x1C], not found; it is not a PKDT record bit name known here); what stage 2/3 means in the Escort procedure (readers: vfunc 0x280 = 0x91EC20 and the escort procedure update); what 0x678610 tests (package-type set via jump table 0x678654/0x67865C).

---

## 3. StopWaiting (0x10B8) NV exec 0x5CDC10, FO3 exec 0x5291D0: SAME

Command line: `ActorRef.StopWaiting Package` (parameter "29").

Rules (NV): identical to Wait up to the package check (parse 0x5CDC3E, actor cast 0x5CDC66, null tests 0x5CDC71/0x5CDC7B, current/extra-data package test 0x5CDC88-0x5CDCA1, wrong package: the "is not %s current package" log 0x5CDDC5-0x5CDDE4, return true). Then on the package type byte:
1. type 2 (0x5CDCB2): 0x674F30(pkg, 0) (0x5CDCBC, clears bit 0x10000 of [pkg+0x1C], 0x674F83-0x674F8C, and marks changed with vfunc 0x4C(0x40000000), 0x674FAD-0x674FBD), then process vfunc 0x284(3) (0x5CDCCC-0x5CDCDC). (Wait used 2.)
2. type 7 or 1 (0x5CDCEB-0x5CDCFB): the companion limit applies.
   a. process = 0x8D8520(actor); `X = process vfunc 0x128` (0x5CDD1D; High/Middle/Low = 0x8D6F30 = [process+0x40]; BaseProcess 0xACBB70 = 0); X is cast to Actor (0xEC43FB, 0x5CDD2B).
   b. If X is the player (0x5CDD39 `cmp ecx,[0x11DEA3C]`) AND the calling actor is NOT in the player's follower list (0x962720(player, actor) is false, 0x5CDD4B-0x5CDD55) AND the player's follower count (0x962620, 0x5CDD5D) is greater than the setting iNumberActorsAllowedToFollowPlayer (setting 0x11CDAD0, default 6, int getter 0x43D4D0; `cmp esi,[eax]; jle` 0x5CDD6E-0x5CDD70): the HUD message sNoMoreFollowers (setting 0x11D3D54, default "You have too many followers.", string getter 0x403DF0) is shown with 0x7052F0(msg, 0, 0, 0, 2.0 (float 0x10162C0), 0) (0x5CDD72-0x5CDD94) and the flag is NOT cleared (the package stays waiting).
   c. In every other case (X not the player, actor already a follower, or count <= limit) 0x674F30(pkg, 0) clears the flag (0x5CDD99-0x5CDD9E). No stage change for these types.
3. other types: log "PACKAGES: Package %s is not a follow or an escort. " (0x5CDDA5-0x5CDDC0).
4. Returns true everywhere (0x5CDDEC). `*result` never written.
5. Follower list helpers: the player's extra data type 0x1D (0x422700) -> list head +0xC, nodes `[node]` = actor, `[node+4]` = next (0x726070). 0x962720(actor): true when the actor is a node (0x962779). 0x962620(): counts nodes whose actor has a process (0x962696), a current package (0x9344A0 -> process vfunc 0x27C), whose package type byte == 1 (0x9626B5-0x9626BA) and whose package target (actor vfunc 0x2C8, 0x9626C7) is the player (0x9626CF); other nodes are removed with 0x905330 and the walk restarts (0x9626ED-0x962705).

FO3: same: 0x5291D0, type 2 -> flag clear 0x52928C and stage 3 (`push 3` 0x52929E); types 7/1 -> companion path 0x5292D7-0x529342: player compare 0x5292F6, follower test 0x772C00, count 0x780DF0 vs the setting at 0xF5E838 (0x529304-0x52931D), float 0xDBCBD0 for the display time (0x52931F), message function 0x61B850 (0x529336); else clear flag 0x529349.

Engine home: same as Wait (`packagecommands.cpp`, PackageWorld). For the limit, `ObjectState::teammates()` / `ActorStatusWorld::teammateCount()` exist, but the exe counts followers by a package rule (Follow package targeting the player), not by the +0xD68 counter: a difference to settle. The message needs a HUD-message path (`messagecommands.cpp` / hud).

UNREAD: meaning of [process+0x40] (vfunc 0x128, 0x8D6F30; identical machine code to the reference's parent-cell getter, so it was folded; who writes it: search stores to process+0x40 in the Low/MiddleLow process constructors); whether the player's +0xD68 teammate counter equals 0x962620.

---

## 4. ForceFlee (0x10F5, short name Flee) NV exec 0x5D09E0, FO3 exec 0x52A830: SAME shape (partly UNREAD inside the actor method)

Command line: `ActorRef.ForceFlee [Cell] [Ref]`. Parameter string "9? 4?" (flags 0x100): arg 1 = a cell (type 9 accepts only form type 0x39, case 9 of 0x5ACCB0), arg 2 = a placed reference (type 4: form type 0x3A..0x40 or 0x69). Both optional, both default 0. Asm order: arg 1 -> [ebp-8], arg 2 -> [ebp-4] (pushes 0x5D09F4-0x5D0A18; vararg order = last-pushed first).

Rules (NV):
1. Parse failure returns false (0x5D0A27).
2. Calling reference == the player ([0x11DEA3C], 0x5D0A31): returns true, nothing done (0x5D0A39).
3. Calling reference null: returns true (0x5D0A45). Cast to Actor 0xEC43FB (0x5D0A61): null -> true. Process [actor+0x68] null (0x5D0A7E) -> true.
4. `X = actor vfunc 0x428` (0x5D0A8E; Character 0x8A02D0): the actor's current package, only when the actor has a process (0x493BB0 true, 0x8A02E5) and that package's type byte [pkg+0x20] == 0x12 (0x8A0318); else 0.
5. X non-null (the actor is already running a package of type 0x12): `0x8D0600(X, [X+0xC0])` is called but 0x8D0600 is `ret 8`, a no-op (0x5D0AA3-0x5D0AB1). Then: current package data = process vfunc 0x27C (0x5D0AD7) cast with RTTI 0x11846A0 -> 0x118C6F4 (0xEC43FB, 0x5D0AE0) -> Z. If Z non-null: Y = [Z+0x2C] (0x55B980); if arg 2 (ref) is non-zero: `0x67F3C0(Y, ref)` = byte [Y+0]=0 and [Y+8]=ref (0x5D0B09); else if arg 1 (cell) non-zero: `0x67F410(Y, cell)` = byte [Y+0]=1 and [Y+8]=cell (0x5D0B27); in both cases `0x5D0B80(Z, 0)` = byte [Z+0x80]=0 (0x5D0B13/0x5D0B31). If both args are 0 nothing changes. The ref wins over the cell.
6. X null (no type-0x12 package): the actor's vfunc 0x410 (Character 0x897DE0, `ret 0x20`) is called with (0, 0, 0, 1, cell, ref, -1.0f, -1.0f) (floats at 0x1012054 = -1.0; pushes 0x5D0B38-0x5D0B64).
7. Returns true on every path after a good parse (0x5D0B6C). `*result` is not written.

Actor method 0x897DE0 (the flee start), the rules that were read:
 a. Refuses (returns with nothing) when 0x437BF0(this) (0x4F8960(this) == 5) or 0x437BD0(this) (0x4F8960(this) == 3) or vfunc 0x22C(0) is true or byte [this+0x118] is non-zero (0x897E0B-0x897E4B).
 b. If vfunc 0x214 (life state) is non-zero the byte arg 2 is forced to 0 (0x897E5A-0x897E66).
 c. Takes the current package (0x9344A0); if its type byte is 0x16 it reuses it (0x897E8A), else allocates a new 0xAC byte package (0x897E9B, constructor 0x9F0E00(arg1, 0, 0)).
 d. Gives it a location holder (0xC bytes, constructor 0x67F030, 0x897F96-0x897FB3): with ref: `[L]=0, [L+8]=ref`, `[pkg+0x80]=0`, set as the package location 0x671D30 and the flee-from reference 0x994EF0 (0x898014-0x898042); else with cell: `[L]=1, [L+8]=cell`, `[pkg+0x80]=0` (0x898047-0x89806F); else (neither) a location is derived by 0x9F1140(pkg, this, arg1) (0x898074-0x89810F; the actor's parent cell [this+0x40] interior bit 0x425FD0 = byte [cell+0x24] & 1 is read first; process vfunc 0xE4 is compared with 0.0 and process vfunc 0xE8(float 0x1017868) is called when it is 0).
 e. The two float args (-1.0 here) are skipped when < 0 (0x897F60-0x897F6B and 0x897FE0-0x897FE5), so ForceFlee leaves the package's default flee time and radius.
 f. Finishes: [pkg+0xA8] = arg 3 byte (0x8982A0), package type 0x13 (0x984F60 stores [pkg+0x18] = 0x13), [pkg+0x94] = 0 (0x810530), [pkg+0x90] += [pkg+0x90] * (double 0x101A6B0) (0x6CA4E0 reads +0x90; 0x898250 adds), [pkg+0x81] = arg 4 byte (1 here; 0x898280); because arg 4 is 1: clears bit 0x4000000 (0x67A720) and 0x2000000 (0x898200) of [pkg+0x1C]; then calls actor vfunc 0x2F4(pkg, arg 2 byte, 1) to give the package to the actor (0x8981C8-0x8981E0). If arg 2 is 0 it first calls process vfunc 0x710(actor) (0x89814C-0x898161).

FO3 0x52A830: same: parse 0x517950 (0x52A86C); player compare `cmp esi,[0x107A104]` (0x52A87E); null (0x52A88A); cast (0x52A89F); process [esi+0x60] (0x52A8B1); X = vfunc 0x41C (0x52A8BC; NV 0x428); X != null path 0x52A8D0-0x52A91F (0x634F80 no-op stub, vfunc 0x278 cast, 0x5ACD90 setter); null path 0x52A93C; the "no limit" float is -3.4028235e38 (const 0xDB7260) in FO3 where NV passes -1.0 (the NV skip test is `< 0`): both mean "unset". Same rule shape.

Engine home: `components/falloutscript/packagecommands.cpp`, class PackageWorld: needs a new virtual, e.g. `forceFlee(FormId actor, FormId cell, FormId reference)`, implemented by the host that owns the AI (the Flee package state: a "flee from" ref or cell, otherwise the actor's current location). The command handler itself is: reference must be a non-player actor in a loaded cell with a process, ref beats cell, call the virtual. Existing: `PackageWorld::addScriptPackage`/`evaluatePackage` are close, `fightai.hpp` has the fight AI.

UNREAD: names of internal package types 0x12, 0x13, 0x16 (0x8A0318, 0x984F60 arg, 0x897E8A) and the table byte `0x11A3FBC`: the exe type numbers beyond 0x10 do not equal the record numbers (UseWeapon is 0x2C in the exe, record 16; Dialogue 0x1C vs record 15), so the exe's byte [pkg+0x20] must be mapped to record types by reading the record loader (the PKDT reader of TESPackage): this also decides whether the engine's `currentPackageNumber(type)` (packagecommands.cpp line 7, table of 32 entries by "type") is fed the right numbers. What 0x4F8960 returns (values 3 and 5), what the flee package does each frame (the 0x13 procedure, update function of the package procedure), the meaning of [this+0x118], the constant 0x101A6B0, process vfuncs 0xE4/0xE8/0x710, and vfunc 0x2F4 (add package) are not read.

---

## 5. TriggerHitShader (0x1144, short name ths) NV exec 0x5D2800, FO3 exec 0x52B910: SAME

Command line: `TriggerHitShader [float strength]`. Parameter "2?": one optional float, default 1.0 (`fld1; fstp [ebp-4]` 0x5D2804-0x5D2806). Needs no reference (flag byte 0 in the table).

Rules (NV):
1. Parse (0x5D2829); failure returns false (0x5D2838).
2. Image space modifier form = 0x5D2860: if the byte flag at 0x118ABB1 is 0 (0x5D2863-0x5D286A) the answer is null. Otherwise the form with FormID 0x00000162 (via 0x4839C0(0x162), 0x5D287D-0x5D288C) cast with RTTI 0x1183028 -> 0x11862B8 (0xEC43FB, 0x5D2897) and cached in 0x11C9700 (looked up once). In both FalloutNV.esm and Fallout3.esm the record with FormID 0x162 is the IMAD named "GetHit" (checked in the plugins: size 1521 in both).
3. `0x5299A0(modifier, strength, 0)` is called (0x5D2845-0x5D284B). It does nothing when the modifier is null (0x5299CC). Otherwise it builds an image-space modifier instance (0x30 bytes, 0x529700(modifier, -10001.0 (const 0x102D270, a "use the record's own length" sentinel; not decoded further), strength, 0), 0x5299F0-0x529A0C) and appends it to the list at TES+0x6C (TES = [0x11DEA10]; 0x43B5D0 gives +0x6C; 0x52A9B0 walks the list's `next` at +4, skips it when 0x822510 says the modifier is already in the list (0x52A9DD-0x52A9E7), else adds a node, 0x52AA19-0x52AA5E). Then, if the modifier's own pointer 0x441110 is non-null, a further object is made with mask 0x200000 (0x529A74-0x529A9B) and released (0x529ABD).
4. Result true on every path after a good parse (0x5D2853). `*result` not written.
5. Strength: the float is passed straight through as the instance strength (0x529700 pushes it to the base constructor 0x529540); 1.0 when the script gives none. It is not clamped here.

FO3 0x52B910: same: default `fld1` 0x52B915; parse 0x517950 (0x52B93D); gate byte 0xF4EF39 (0x52B94B); form 0x162 (0x52B96D, cached 0x1070C00); instance function 0x4C2700(form, strength, 0) (0x52B992); result true (0x52B99A).

Engine home: `components/falloutscript/presentation.hpp`: `Presentation::applyImageSpace(FormId modifier, double seconds)` and `PresentationWorld::imageSpaceDuration(modifier)` already exist (used by ApplyImageSpaceModifier). Needs: a handler `TriggerHitShader` that applies the modifier with FormID 0x162 (the "GetHit" IMAD, resolved by FormID not editor id) with the strength; the strength has no field in `applyImageSpace` (it only takes seconds), so a strength argument must be added or the instance must carry it. The gate byte at 0x118ABB1 is written by 0x7F8160(flag) (callers 0x7F8136 passes 0, 0x7F82FB).

The gate byte: 0x7F8160(0) is called at 0x7F8134 at the end of one teardown path (it follows the TES image-space list clears 0x7F80DE-0x7F8126), and 0x7F8160(1) at 0x7F82F9-0x7F82FB at the end of the matching set-up sequence (after 0x7FB0B0 and the clear of byte 0x11DB378): so it is non-zero while a game world is loaded. UNREAD: the name of those two functions; what -10001.0 means in 0x529540 (duration or fade); the second object made at 0x529A74 (mask 0x200000, 0x441110 result).

---

## 6. SetSceneIsComplex (0x115D) NV exec 0x5D49C0, FO3 exec 0x52C470: SAME

Command line: `SetSceneIsComplex int`. Parameter "1": one int, no reference needed.

Rules (NV):
1. Local arg starts at 0 (`[ebp-4]`), parse 0x5ACCB0 (0x5D49E4); failure returns false (0x5D49F3).
2. Arg != 0 (`cmp [ebp-4],0; je` 0x5D49F7-0x5D49FB; any non-zero value counts): calls 0x5D4A30(1) = `[0x11DEA2A] = 1` (0x5D4A30-0x5D4A36) and sets `[0x12682F8] = 1` (0x5D4A07). Arg == 0: the same with 0 (0x5D4A10-0x5D4A1A).
3. Returns true (0x5D4A21). `*result` not written.
4. The reader of byte 0x11DEA2A is the small function 0x525420 (`mov al,[0x11DEA2A]; ret`, "IsSceneComplex"). It is called from 27 sites (callers: 0x524E1F, 0x6631C4, 0x8102B2, 0x81433C, 0x81A0B0, 0x81BA15, 0x837D7F, 0x83883F, 0x86EFE7, 0x86F2C1, 0x8712AB, 0x871301, 0x88719F, 0x88EA60, 0x891BF0, 0x89E850, 0x8AAB7B, 0x8C3A79, 0x8CB119, 0x93112F, 0x96DA20, 0x96DA65, 0x977317, 0x9AF039, 0x9BE822, 0x9C212B, 0x9CFC9A). The sites read so far:
   - main loop 0x86F260: passes the flag as a parameter with the frame time to 0xC66760 (0x86F2C1-0x86F2D8);
   - 0x663050 (an AI/path loop): when the flag is set two floats are each multiplied by the double at 0x10290B0 (0x6631C4-0x6631DF);
   - 0x9AE6E0: when the flag is set a distance test against the setting at 0x11CE26C is skipped (0x9AF039-0x9AF043);
   - Actor vfunc 0x8AA9A0: when the flag is set a block that allocates a 0x1C-byte record (0x81BF80) is skipped (0x8AAB7B-0x8AAB85).
   The effect is therefore a global "complex scene" mode that trades AI/physics work for time; the exact per-site effect is unread.
5. The byte 0x12682F8 has only writers (0x5BC244/0x5BC24D by another script command, 0x5D4A07/0x5D4A1A here, 0x86F677 clears it) and no reader in the whole exe (grep of nvall.s: all five hits are stores). Both bytes are cleared together with 0x11DF678 by the function at 0x86F670 (a world reset: 0x86F677-0x86F685).

FO3 0x52C470: same shape: parse 0x517950 (0x52C498); value compared with 0 (`cmp [esp],ecx` 0x52C4A8); non-zero writes 1 to both `[0x107A0F2]` and `[0x10F3324]` (0x52C4AF/0x52C4B4), zero writes 0 (0x52C4BB onward). Return true. Same rule.

Engine home: none for the flag. `components/falloutscript/worldcommands.hpp` (WorldWorld: the host interface for world commands such as setActorSize/setRigidBodyMass) is the closest: add a virtual `setSceneComplex(bool)` with a default no-op, and a handler `SetSceneIsComplex` that calls it with `intArgument(call, 0) != 0`. Because nothing else in the engine reads such a mode yet, the handler can keep the bool (for a possible later reader) and return 0.

UNREAD: what each of the 27 readers does with the flag (the function names), and what 0xC66760 does with it. The 2 vanilla scripts that use it only call it, so the visible rule is the flag itself.

---

## 7. GetIsUsedItemEquipType (0x11E0) NV exec 0x5DA060 / eval 0x5A4EA0, FO3 exec 0x52EF10 / eval 0x513A60: SAME

Condition and script function: `GetIsUsedItemEquipType EquipType`. Parameter "52": one enum (the "Equip Type", 14 names read from the exe: the table of string pointers at 0x11869BC in NV (0xF49C88 in FO3): 0 BigGuns, 1 EnergyWeapons, 2 SmallGuns, 3 MeleeWeapons, 4 UnarmedWeapons, 5 ThrowWeapons, 6 Mine, 7 BodyWear, 8 HeadWear, 9 HandWear, 10 Chems, 11 Stimpack, 12 Food, 13 Alcohol). Needs no reference (flag 0). Table says a condition can name it in both games.

Rules (NV eval 0x5A4EA0: stack args are (calling ref [ebp+8], param 1 [ebp+0xC], param 2 [ebp+0x10], result* [ebp+0x14])):
1. `*result = 0.0` first (0x5A4EA6-0x5A4EAB).
2. The "used item" is the global form pointer at [0x11CB6A4] (getter 0x6008F0, 0x5A4EB3). If it is non-null (0x5A4EB8) its equip type = 0x479430(item) (0x5A4EC2); equal to the parameter (0x5A4ECA) gives `*result = 1.0` (0x5A4ECF-0x5A4ED4). With no used item the answer stays 0.
3. Equip-type reader 0x479430: -1 for a null item. Otherwise the form type byte (0x401170; byte [form+4]) minus 0x18 selects by a jump table (0x4794D8 targets, byte index 0x4794F0): ARMO (0x18) -> the int at [form+0x158]; CLOT (0x1A) -> [form+0x150]; INGR (0x1D) -> [form+0x90]; WEAP (0x28) -> [form+0xC8]; ALCH (0x2F) -> [form+0xA0] (each is a `0x726070` read of `[sub-object+4]` with sub-object at 0x154/0x14C/0x8C/0xC4/0x9C). Any other form type gives -1 (0x479436, 0x4794CF). The record field is the ETYP subrecord of those records.
4. Debug only: when the byte [tlsblock+0x268] is non-zero (TLS index 0x126FD98, 0x5A4ED6-0x5A4EEE) the function writes the log line "GetIsUsedItemEquipType '%s' >> %s" with the enum name (0x11869BC[param]) and the strings "True"/"False" (0x102FD2C when the result is 0.0, 0x102FD24 otherwise, 0x5A4EFE/0x5A4F07), through 0x703C00. No game effect.
5. Returns true always (0x5A4F2A).
6. Script exec 0x5DA060: parameter local starts at -1 (0x5DA064), parse (0x5DA08B), failure returns false (0x5DA09A); otherwise it calls the eval with (calling ref, param, 0, result*) (0x5DA0A1-0x5DA0AC) and returns that eval's true. So from a script, `*result` is 1.0 when the used item's equip type matches.
7. The used item global is set by 0x600900(item) around effect application and cleared (`push 0`) after it. It is set and cleared in 10 functions (set/clear call sites): 0x4FC9E0 (0x4FCA38/0x4FCB0E), 0x5113F0 (0x511457/0x51153C), 0x516DC0 (0x5170D4/0x517121), 0x5180B0 (0x5183F4/0x51842D, 0x518695/0x5186CE), 0x892E90 (0x8930A7/0x893164), 0x8A20D0 (0x8A261B/0x8A2665: the item is `process vfunc 0x1D4`, the weapon in hand, then actor vfunc 0x44 is called, then cleared), 0x8E3140 (0x8E3408/0x8E3458: item = [x+0x34], then vfunc 0x44 and vfunc 0x338), 0x8F9320 (0x8FA4A8/0x8FA529), 0x8FF0B0 (0x8FF0BD/0x8FF185). So "used item" is the item whose effects (use, shot) are being applied right now.

FO3: same: eval 0x513A60: result 0 (0x513A60-0x513A67); item getter 0x5539A0 (0x513A6A); equip type 0x44CF60 (0x513A7D); compare 0x513A85; `fld1` result 0x513A89. 0x44CF60 reads the same fields: WEAP [form+0xC8] (0x44CF85), ARMO [form+0x158] (0x44CF8C), CLOT [form+0x150] (0x44CF93), ALCH [form+0xA0] (0x44CF9A), INGR [form+0x90] (0x44CFA1), type byte -0x18 table (0x44CF6B-0x44CF7E), others -1 (0x44CF64). Names table 0xF49C88 has the same 14 names in the same order. The debug flag byte is at TLS+0x250 (0x513A9C). Same rules.

Engine home: `components/falloutscript/conditions.hpp` (`ConditionEvaluator::setFunction(0x1E0 = 0x11E0 - 0x1000, ...)`; the code of the command less 0x1000 is the condition number) for the condition use, plus the script handler through the interpreter (`setHandler("GetIsUsedItemEquipType")`) since the table marks it usable in both. The state it reads (the item being used) has no engine holder: the other "used item" functions (GetIsUsedItem 0x10F6, GetIsUsedItemType 0x10F7, GetUsedItemLevel 0x1102, GetUsedItemActivate 0x1103) are not in the engine either (grep). The natural place is `components/falloutscript/itemuse.cpp` (consumable effects applied: `Consumable`, `ConsumableEffect.mConditions` are evaluated there) or `equipment.hpp` (`ItemInfo`): set a "used item" form in the evaluation context when effect conditions run. The records: `ESM4::Weapon::mEquipType` (loadweap.hpp 246) and `Armor::mEquipmentType` (loadarmo.hpp 179) hold ETYP; ALCH/INGR/CLOT/ARMA parse ETYP but keep no field (loadalch.cpp 130, loadingr.cpp 110): a field must be added.

UNREAD: what the ETYP values in ALCH are for aid items (the exe uses the same 0..13 enum for Chems/Stimpack/Food/Alcohol; the record values were not surveyed here); the function names of the 10 used-item setter sites.

---

## 8. GetRadiationLevel (0x11F7) NV exec 0x5DAAA0 / eval 0x5A50F0, FO3 exec 0x52F6C0 / eval 0x513C30: SAME

Condition and script function: `Ref.GetRadiationLevel`, no parameters, needs a reference. Both games allow it in a condition.

Rules (NV eval 0x5A50F0, stack args (ref [ebp+8], param1, param2, result* [ebp+0x14])):
1. `*result = 0.0` (0x5A50F6-0x5A50FB).
2. Reference null (0x5A50FD) or not an actor (vfunc 0x100 false, 0x5A5115-0x5A511C): returns true with 0 (jump 0x5A51D8, no log).
3. `*result = 0.0` again (0x5A512D); process = [actor+0x68] (0x8D8520, 0x5A5132); no process: stays 0.
4. With a process: result = X + Y + Z, summed in the order Z + Y + X (0x5A5192-0x5A5198) from three process virtuals:
   - X = process vfunc 0x764 (0x5A5164); Y = vfunc 0x75C (0x5A5174); Z = vfunc 0x76C (0x5A5187).
   - LowProcess 0x10886E4, MiddleLowProcess 0x1089BCC, BaseProcess 0x1085E2C: all three slots = 0x87D880 (`fldz; ret`), so the answer is 0.
   - MiddleHighProcess 0x108904C: X = [process+0x23C] (0x8D8A00), Y = [process+0x238] (0x8D89C0), Z = [process+0x234] (0x9145C0).
   - HighProcess 0x1087864: X and Y as above; Z = 0x8D97A0 = the larger of [process+0x234] and [process+0x440] (`fld [0x440]; fld [0x234]; fcompp; test ah,5; jp` 0x8D97AC-0x8D97C2: jumps when [0x234] > [0x440] and gives [0x234], else [0x440]).
   The fields are floats, summed in double precision (qword stores 0x5A517A, 0x5A518D, 0x5A519B); the sum is stored as the double result.
5. Debug only: when the TLS byte at +0x268 (index 0x126FD98) is non-zero the function logs "GetRadiationLevel '%s' >> %f" (string 0x10361E8) with the reference's name (0x55D520) and the result (0x5A51B7-0x5A51D0).
6. Returns true (0x5A51D8). Script exec 0x5DAAA0 simply calls the eval with (calling ref, 0, 0, result*) (0x5DAAA3-0x5DAAAF).

What writes the fields (so what the number means): `0x8D89E0` (vfunc 0x760) stores [+0x23C]; `0x8D8A20` (vfunc 0x768) stores [+0x234]; `0x8D8990` (vfunc 0x758) does `[+0x238] -= arg`; `0x977C90` stores [+0x440]. The radiation manager update 0x9777A0 calls vfunc 0x768(value from 0x904430 = [process+0x440]) (0x977A69-0x977A83). The value modifier on actor value 0x36 ends in 0x82C810, which calls vfunc 0x758(magnitude of the effect via 0x495460) (0x82CA1B-0x82CA32) when its actor value is 0x36 (`cmp [ecx+0x48], 0x36` at 0x82C9DA, then a bool-setting gate 0x403E60 after 0x825C00(4) at 0x82C9E8-0x82C9EF). 0x888B50 (actor damage handling) calls vfunc 0x760(0.0) for the player (0x88A7F6-0x88A812). The M13 notes in docs/openfallout/m13-exe-reads.md section 22 say 0x9777A0 and 0x78DE60 compute the maximum current exposure after distance falloff and resistance.

FO3: same: eval 0x513C30: result 0 (0x513C30-0x513C3B); actor test vfunc 0x100 (0x513C4B-0x513C53); process [ref+0x60] null check (0x513C59); result = vfunc 0x760 + vfunc 0x750 + vfunc 0x758 (0x513C69, 0x513C79, 0x513C89; the slot numbers are shifted from NV's 0x764/0x75C/0x76C but the implementations read the same fields: 0x73B4B0 = [process+0x238], 0x73B4D0 = [process+0x23C], 0x73BB90 = max([+0x234], [+0x430]) for High; BaseProcess 0x727200 returns 0). Debug flag at TLS+0x250 (0x513CAD). Same rule.

Engine home: `components/falloutscript/conditions.hpp` (`ConditionEvaluator::setFunction(0x1F7, ...)`) and the script handler (`setHandler("GetRadiationLevel")`), reading a host query for the actor's radiation. The engine already has the boolean form of the process answer in `restrictions.hpp` (`mRadiationProcess`, "virtual 0x764", and `mInRadiation` = manager bytes) so the host that fills those has the exposure number: a new `ActorStatusWorld`/`WorldWorld` query `radiationLevel(FormId actor)` returning X + Y + Z (0 for a non-actor or an actor with no HighProcess/MiddleHighProcess, i.e. not in a loaded cell).

UNREAD: the exact meaning of each of X, Y, Z (which radiation source feeds +0x234, +0x238, +0x23C: the exposure rate from radiation sources after falloff and resistance, the AV 0x36 effect magnitudes, and a third term); the HighProcess field +0x440 meaning; the name of AV 0x36 (the actor value table). Settle with the callers of vfunc 0x754 (0x82C45C in 0x82C000), 0x758 (0x82C810), 0x760 (0x888B50), 0x768 (0x9777A0) and the actor value name table.

---

## 9. GetIsLockBroken (0x120A) NV exec 0x5C4920 / eval 0x59D1D0, FO3 exec 0x523F10 / eval 0x50F4D0: SAME

Condition and script function: `Ref.GetIsLockBroken`, no parameters, needs a reference. Allowed in conditions in both games.

Rules (NV eval 0x59D1D0, stack args (ref [ebp+8], p1, p2, result* [ebp+0x14])):
1. `*result = 0.0` (0x59D1D6-0x59D1DB).
2. Reference null (0x59D1DD): result stays 0.
3. lock = 0x569160(ref) (0x59D1E6): `0x569140(ref)` = the reference's own lock data: extra-data list at ref+0x44 (0x5D43C0), extra data of type 0x2A (ExtraLock), field +0xC (0x4182B0: 0x4182B9 `push 0x2a`, 0x4182CF `mov eax,[eax+0xC]`). If the reference has none (0x569178), it takes the reference's teleport data (extra data type 0x2B, via 0x568E50 -> 0x418460, 0x418469 `push 0x2b`), whose first dword (0x559450 returns [this]) is the linked door reference (0x569193-0x56919A), and asks 0x569140 of that one (0x5691A1). So a door without a lock of its own answers with the lock of the door on the other side. Null lock (0x59D1F2): result stays 0.
4. With a lock: `*result = 0x430AE0(lock)` as an int 0 or 1 (0x59D1F7-0x59D208). 0x430AE0 (`this` = lock data): the player's perk entry point 0x20 (32, Ignore Broken Lock) is applied to a starting value of 0.0 for the player ([0x11DEA3C]) with 0x5E58F0(0x20, player, &value) (0x430AEB-0x430AFB; the engine already names this entry point `ignoreBrokenLock = 32`, perks.hpp line 52). If value == 0.0 the threshold is 1, otherwise 2 (`fld [value]; fcomp 0.0; test ah,0x44; jnp` taken when equal -> threshold 1: 0x430B03-0x430B1C; else 2 at 0x430B13). The answer is 1 when the int at [lock+0xC] is greater than or equal to the threshold (`cmp [lock+0xC], threshold; sbb eax,eax; add eax,1`: unsigned compare, 0x430B26-0x430B2E), else 0.
5. Debug only: TLS byte +0x268: logs "GetIsLockBroken >> %0.f" with the result (string 0x1034F0C, 0x59D20A-0x59D239).
6. Returns true (0x59D23C). Script exec 0x5C4920 calls the eval with (calling ref, 0, 0, result*) (0x5C4923-0x5C492F).
7. What [lock+0xC] is: the "times forced and failed" count. Lock::SetLocked (0x430A90) clears it: `SetLocked(false)` clears bit 1 of the byte [lock+8] and sets `[lock+0xC] = 0` (0x430AB1-0x430AC4); `SetLocked(true)` sets the bit and leaves the count (0x430A9F-0x430AAF). The 6 users of 0x430AE0 are 0x517054 (in 0x516DC0, the activation), 0x518358 and 0x5185F0 (both in 0x5180B0), 0x59D03B and 0x59D1F7 (this eval and its sibling), 0x7769B0.

FO3: same: exec 0x523F10 -> eval 0x50F4D0 (0x523F1E); result 0 (0x50F4D0); null check 0x50F4D6; lock getter 0x4E75F0 with the same two-step (own lock at +0x40 of the extra list, else the linked reference's, 0x4E75F1-0x4E7625; FO3 extra list is at +0x40); `0x41CD50` (0x50F4EC): entry point 0x20 applied to 0.0 for the player [0x107A104] via 0x543420 (0x41CD66-0x41CD68); `fldz; fcomp [value]; test ah,0x44; mov eax,2; jp` (taken when not equal -> 2, else 1, 0x41CD6D-0x41CD82); `cmp [lock+0xC], eax; sbb eax,eax; add eax,1` (0x41CD87-0x41CD8D). Debug flag TLS+0x250 (0x50F50E), string 0xDD2180. Same rule.

Engine home: the pieces exist: `lockpick.hpp` `bool lockBroken(int breaks, double ignoreBrokenLock)` (components/falloutscript/lockpick.cpp:8, the same rule: `breaks >= (ignoreBrokenLock == 0.0 ? 1 : 2)`), `perks.hpp` entry point 32 (`ignoreBrokenLock`), and the lock state in `ReferenceState` (referencestate.hpp: `isLocked`, `lockLevel`, `LockEdit`). Missing: (a) the handler `GetIsLockBroken` / condition function 0x20A (0x120A - 0x1000) in `referencestate.cpp` (`addReferenceStateCommands`) with the "own lock else the teleport partner's lock" lookup, (b) a per-reference force-failed count in `ReferenceState` (cleared by `unlock()` as 0x430AC4 does; `lock()` leaves it), and (c) the perk call (the player's entry point 32 applied to 0.0).

UNREAD: who increments [lock+0xC] (the engine note says the writer was not found; the force-fail path of the lockpick menu is the candidate: look for stores of the lock data +0xC outside 0x430AC4, e.g. in the functions that call 0x430A90 (callers 0x414D90, 0x51736F, 0x56928F, 0x5CC09A, 0x5CC186)); whether the count is incremented per failed force or per pick break; the 0x7769B0 user.

---

## 10. FadeSFX (0x1227, short name FSFX) NV exec 0x5C2500, FO3 exec 0x523830: SAME

Command line: `FadeSFX seconds`. Parameter "2": one float. Needs no reference.

Rules (NV):
1. The float local starts at 1.0 (`fld1; fstp [ebp-4]`, 0x5C2506-0x5C2508); parse 0x5C252B. On a parse failure the command still returns TRUE (`je 0x5C2575` -> `mov al,1`, 0x5C2538/0x5C2575) and does nothing.
2. The seconds value is truncated to a whole number first (`fistp` under control word | 0xC00 = round toward zero, 0x5C2542-0x5C2557), then multiplied by 1000 (`imul eax,eax,0x3E8`, 0x5C255D): so 2.9 gives 2000 ms and anything below 1 gives 0 ms.
3. The audio manager singleton (0x453A70 returns [0x11F6D98] in the call chain; 0xAD9060 returns the audio queue object 0x11F6EF0) is given the command by 0xAD8480(flags = 0x18002003 (0x5C2564), ms, 0x1770 = 6000 (0x5C253A)) -> 0xADCA20 -> 0xADB1A0, which builds a queued message record: `[+0] = 0x18` (the command id), `[+4] = 6000`, `[+8] = 0x18002003`, `[+0xC] = ms` (0xADB29C-0xADB2B9; the order was worked out from the pushes at 0xADCA80-0xADCA89 and the stores at 0xADB29F-0xADB2B9). The queue only takes it when the byte [[0x11F6D98]+5] is non-zero (0xADB1DA-0xADB1E6, otherwise the function skips to 0xADB360).
4. Returns true (0x5C2575). `*result` not written.
5. The audio thread's handler for the queued message 0x18 is the switch case at 0xAE2DF2 (the dispatcher 0xADF080 switches on `[msg] - 1`, table 0xAE5574, entry 23). It does:
   a. `[mgr+0x170] |= flags` (0xAE2E28-0xAE2E3A): the manager keeps a mask of faded sound categories. (The twin case 0x19, 0xAE3073, clears the same bits: `[mgr+0x170] &= ~flags`, 0xAE3091-0xAE30A5. FadeSFX queues only 0x18; the order that queues 0x19 was not found.)
   b. Walks the manager's sound list ([mgr+0x54]: element array at +8, count at +4; 0xAE2E67-0xAE2ECE, element info fetched by 0xA0C850). For each sound whose info flags dword `[I+8]` shares a bit with `flags` (0xAE2F13-0xAE2F1F), and that does NOT have bit 0x800 (0xAE2F37) or bit 0x100000 (0xAE2F54):
      - if ms != 0 and the value 6000 is above 0x1388 = 5000 (0xAE2F5F-0xAE2F76: this is always the case for FadeSFX): queues a type 9 message through 0xADB1A0(9, [I+4], t, t + ms) (0xAE300B-0xAE3013), t = the time held in [ebp-0x14] (the current audio time), i.e. a timed fade of that sound that ends ms later;
      - if ms == 0: stops it at once: 0xAE8B90(I, 1) then I's vfunc 0x3C(float [I+0x24]) (0xAE3031-0xAE305F).
   c. The mask in [mgr+0x170] is tested by the sound start path (0xADFBB5 `and edx,[ecx+0x170]` followed by a test of 0x800 at 0xADFBCF; the other reader is 0xAE05B3): a sound of a faded category that starts while the mask is set is treated as faded (details unread).

FO3 0x523830: same constants: float local 1.0 (0x523837), parse 0x517950 (0x523861), failure still returns true (`je 0x5238AF` -> `mov al,1`, 0x52386B/0x5238AF), truncation + `imul edx,edx,0x3E8` (0x52388A-0x52389E), `push 0x1770` (0x523877), `push 0x18002003` (0x5238A5), message function 0xBCF590 (0x5238AA). Same rule.

Engine home: none for sound categories. The closest are `components/falloutscript/presentation.cpp` (`PresentationWorld`: PlaySound, PlaySound3D, IsSoundPlaying, PlayMusic) and `music.hpp`/`sounddata.hpp`. A handler `FadeSFX` needs a new `PresentationWorld::fadeSounds(int milliseconds)` that fades every playing sound effect except those in the excluded classes (flags 0x800 and 0x100000 of the sound info) and applies the faded-category mask to new sounds. The ms computation (truncate the float to an int, times 1000) must be kept.

UNREAD: the names of the sound info flag bits (mask 0x18002003 = bits 0, 1, 13, 27, 28; 0x800; 0x100000: the sound categories, probably SFX, voice, foot, music exclusions), what the type-9 message does (the fade itself), the meaning of 6000 / 5000 (0x1770 vs 0x1388), the readers 0xADFBB5 and 0xAE05B3, the sender of 0x19, and where [[0x11F6D98]+5] is set (the "audio running" byte). For the engine's purposes the visible rule is: fade out all sound effects over trunc(seconds) seconds, stopping them at once when that is 0.

---

## 11. SetPCCanUsePowerArmor (0x1229) NV exec 0x5DC6A0, FO3 exec 0x530440: SAME (the stored byte sits at another offset)

Command line: `SetPCCanUsePowerArmor int`. Parameter "1": one int; no reference needed (it always acts on the player).

Rules (NV):
1. Local arg = 0 (0x5DC6A6), parse 0x5ACCB0 (0x5DC6CD); failure returns false (0x5DC6DC).
2. flag = (arg != 0) (`cmp [ebp-8],0; setne al`, 0x5DC6E2-0x5DC6E9): any non-zero value counts as true.
3. `0x5DC710(player, flag)` (0x5DC6F7, player = [0x11DEA3C]) stores the byte `[player+0x7C7] = flag` (0x5DC71A-0x5DC71D).
4. Returns true (0x5DC6FC). `*result` not written.
5. The byte's only reader is the getter 0x88D2D0 (`return [this+0x7C7]`), called from one place: Actor::EquipItem 0x88C830 at 0x88C8DA. There, when the actor being equipped is the player (`cmp edx,[0x11DEA3C]`, 0x88C8CC), the byte is 0 (0x88C8DA-0x88C8E4), the item pointer is non-null (0x88C8E6), the item's form type is 0x18 (ARMO, `cmp eax,0x18`, 0x88C8EF-0x88C8F7) and the armor's biped sub-object at item+0x70 has bit 0x20 of its byte +8 set (0x480D10: `movzx ecx,[this+8]; and ecx,0x20`, called with `add ecx,0x70`, 0x88C8FC-0x88C905; this is the "power armor" flag of the armor's general flags), then the equip is refused: the HUD message of the game setting sCantEquipPowerArmor (setting 0x11D3540, default "Power armor training is required to equip this item.", string getter 0x403DF0) is shown for 2.0 seconds (float 0x10162C0; call 0x7052F0 with the icon string 0x10208A0 "Interface\Icons\Message Icons\glow_message_vaultboy_sad.dds", 0x88C911-0x88C931) and EquipItem returns without equipping (jump 0x88D27A). Any other case continues to the normal equip.
6. Initial value: 0. The byte is zeroed by 0x938180 (a large initialiser of the player object, 0x938FC8) and in two places of 0x95C9C0 (0x95CB63, 0x95CBB0; Ghidra shows 0x95C9C0 is a player load/reset routine with other state clears; the trigger was not read). It is not set to 1 by any code in the exe except this command, so a new game cannot equip power armor until a script allows it (vanilla: the power armor training quest/perk scripts).

FO3 0x530440: parse 0x517950 (0x530470); `cmp [esp],0; setne dl` (0x530482-0x530487); stores `[0x107A104 + 0x70B] = dl` (0x53048A); returns true (0x530490). The reader is in Actor::EquipItem 0x713470: player compare `cmp esi,eax` against [0x107A104] (0x7134EA), `cmp byte [eax+0x70B],0` (0x7134EE), item type byte [item+4] == 0x18 (0x7134F7), flag test 0x451D60 on item+0x70 (0x7134FD-0x713500), then the message with setting at [0xF64E54] (0x713510-0x713523; display float 0xDBCBD0) and jump to the exit (0x71352B). Same rule.

Engine home: `components/falloutscript/equipment.hpp` / `equipment.cpp`: `Equipment::equip(actor, item, condition, mods)` returns an `Outcome` and already models the executable's EquipItem refusals (`Broken` = sCantEquipBrokenItem); add an outcome (e.g. `NeedsPowerArmorTraining`) for the player, an armor flag in `ItemInfo` (new field `mPowerArmor`, the BMDT general flag 0x20 of ARMO; `ESM4::Armor` has the field to read in components/esm4/loadarmo.hpp) and a player flag in `Equipment` (cleared by `clear()` for a new game; it must go into the saved game with the other equipment state if the exe saves it: UNREAD). The command handler goes into `addEquipmentCommands` (`setHandler("SetPCCanUsePowerArmor", ...)` with `intArgument(call, 0) != 0`). The message text is the game setting sCantEquipPowerArmor.

UNREAD: whether the byte is saved in the save game (the player's save routine does not obviously write +0x7C7; the readers of the saved player block would show it: the 0x95C9C0 neighbours), and what triggers the clears in 0x95C9C0.

---

## 12. RemoveReputation (0x123A) NV exec 0x5DDE10 (works on 0x615FA0), not in FO3

IMPORTANT: this command HAS an engine handler. The "no handler" flag is a false positive of the scan: `components/falloutscript/reputation.cpp` lines 282-297 register it through a small lambda factory (`exact("RemoveReputation", true, true)` -> `Reputation::removeStep`), and `apps/openfallout/mwscript/falloutscripts.cpp:291` installs the set (`addReputationCommands`) and `reputationChanged` (line 1873) shows the messages and the level box. The table below checks the engine against the exe.

Command line: `RemoveReputation Reputation side amount`. Parameters "62 1 1": a REPU form (type 62 = 0x3E: the form type byte must be 0x68; case 0x3E of 0x5ACCB0), side int, amount int (a step 1 to 5, not points). Needs no reference.

Rules (NV exec 0x5DDE10):
1. Locals zeroed: rep = 0 ([ebp-4]), side = 0 ([ebp-0xC]), amount = 0 ([ebp-8]) (0x5DDE16-0x5DDE24); parse 0x5ACCB0 (0x5DDE53), arg order rep, side, amount; failure returns false (0x5DDE62).
2. Side outside 0..1 (`cmp [ebp-0xC],0; jl` / `cmp ...,1; jg`, 0x5DDE66-0x5DDE70): returns FALSE (0x5DDE84-0x5DDE86), nothing changes.
3. Otherwise calls 0x615FA0(rep, side, amount) (0x5DDE7D) and returns true (0x5DDE88). `*result` not written.
4. 0x615FA0 (`this` = REPU form object; +0x18 name, +0x40 cap (float), +0x44 positive side points, +0x48 negative side points, +0x4C "last change helped the player" flag):
   a. amount must be 1..5 (`cmp [ebp+0xC],0; jle exit; cmp ...,6; jl ok`, 0x615FCB-0x615FD5), else nothing happens at all (no message).
   b. before = level of the side by 0x616950(side) (0x616012-0x61601D). Level = 0x616950: share = points / cap (0x616A20 for side 1 = [+0x44]/[+0x40], 0x616A40 otherwise = [+0x48]/[+0x40]); level 0 when share < fReputationThresholdOne (0x11CBA7C, 0.15), 1 when < fReputationThresholdTwo (0x11CBC70, 0.5), 2 when < fReputationThresholdThree (0x11CBD68), else 3 (0x616980-0x616A04; a NaN share gives 0, +inf gives 3).
   c. Side 1 (positive, 0x616023): `[+0x44] -= setting[amount]`, where setting[1..5] = fReputationBumpVeryMinor (0x11CBC88), Minor 2.0 (0x11CBCC8), Average 4.0 (0x11CBA70), Major 7.0 (0x11CBC54), VeryMajor 12.0 (0x11CBB70) read by 0x403E20 (0x61602D-0x616045); then the value is floored at 0.0 (`fcomp 0.0; test ah,5; jp`: keeps it only when it is above 0, 0x616056-0x61607F). Side 0 (0x616126 on): the same on [+0x48].
   d. Message: sprintf("%s\n%s") (format 0x104BB5C, buffer 0xFA) of the setting sRepPositiveLoss (0x11CBB98, default "Reputation Loss") for side 1 or sRepNegativeLoss (0x11CBA94, default "Reputation Gain") for side 0 and the name [rep+0x18] (0x408DA0) (0x61608E-0x6160BE; side 0 at 0x616187-0x6161B2), shown by the HUD message call 0x7052F0(text, 0, icon, 0, 2.0 (0x10162C0), 0) with icon sRepPositiveLossIcon (0x11CBC34, default sad face 0x10208A0) for side 1 and, for side 0, the setting at 0x11CBAD0 (sRepNegativeGainIcon, the same sad default; 0x6161FE) (0x6160F7-0x61611E and 0x6161F0-0x616212). The message is shown on EVERY call that gets past step a, even when nothing changed.
   e. after = 0x616950(side) again; when after != before (signed byte compare, 0x6160D4-0x6160E4): side 1 sets `[+0x4C] = 0` and the changed flag; side 0 sets `[+0x4C] = 1` (0x6161E5) and the flag.
   f. When the changed flag is set (0x616220): if 0x953C50(player, 0) (it returns the byte [player+0xDF0] and, when its argument is non-null, copies [player+0xDF1] there) is zero (0x61622A-0x616232) AND 0x7050D0() is zero (0x616236-0x61623E; 0x7050D0 is true when the interface manager 0x4B7210 exists, 0x9373F0 says so, and 0x705100() answers true: a UI-state test, unread), the level box is made at once by 0x6155F0(rep) (0x616248). Otherwise the reputation is stored for later with 0x6159E0(player, rep), which does `[player+0xE0C] = rep` (0x6159E0-0x6159ED, called at 0x616264).
   g. Finally MarkChanged on the form: vfunc 0x48(2) (0x616269-0x61627C).

FO3: not in FO3.

Engine check (reputation.cpp): `removeStep(side, step)` rejects a step outside 1..5 without a message (OK, 4a), subtracts the setting `fReputationBump*` (defaults 1, 2, 4, 7, 12, OK), floors at 0 (OK, 4c), shows the message and level box when the level changed (OK). Differences to fix: (1) the exe returns FALSE for a side outside 0..1 (step 2), the engine handler returns 0.0 and no error (no way to say false from `setHandler`); (2) for side 1 the exe uses the icon setting sRepPositiveLossIcon (default: the SAD face) while `falloutscripts.cpp:1887` passes kind 1 (the happy face) for every side-1 change including losses; side 0 losses are sad in both; (3) the "pending until no menu is open" rule of step f (the level box is held in [player+0xE0C] while the player's byte [+0xDF0] or the UI-state test 0x7050D0 says so) has no engine counterpart.

UNREAD: the object shown by 0x6155F0 (title 0x616890, text 0x616710, button text 0x6167D0, callback 0x615720, setting 0x11D38B8, 0x11CBCB0) and its difference between `[rep+0x4C] == 1` (0x61565A) and 0; the field [player+0xDF0] (0x953C50 getter) meaning; when the pending [player+0xE0C] is shown.

---

## 13. AddReputationExact (0x123B) NV exec 0x5DDD90 (works on 0x615730), not in FO3

Also already in the engine (`exact("AddReputationExact", false, false)` -> `Reputation::addExact`, reputation.cpp 295); see the note on the scan in section 12.

Command line: `AddReputationExact Reputation side amount`. Parameters "62 1 2": REPU form, side int, amount float (points, not a step). No reference.

Rules (NV exec 0x5DDD90):
1. Locals: rep = 0, side = 0, amount = 0.0 (`fldz; fstp [ebp-8]`) (0x5DDD96-0x5DDDA2); parse (0x5DDDD1); failure returns false (0x5DDDE0). Order rep ([ebp-4]), side ([ebp-0xC]), amount ([ebp-8]).
2. Side outside 0..1 (0x5DDDE4-0x5DDDEE): returns FALSE (0x5DDE05).
3. Calls 0x615730(rep, side, amount float) (0x5DDDFE), returns true (0x5DDE09). `*result` not written.
4. 0x615730:
   a. before = 0x616950(side) (0x61575E-0x61576A; level rules as in section 12 b).
   b. Side 1 (`cmp [ebp+8],1`, 0x615770): `[+0x44] += amount` (0x61577A-0x61578C); then clamped from above to the cap: `value = (cap > value) ? value : cap`, i.e. min(value, [+0x40]) (`fld [0x44]; fld [0x40]; fcompp; test ah,5; jp`: keeps the value only while cap > value, 0x61578F-0x6157D6). NO floor at 0 (a negative amount can take the value below 0 and the cap clamp always applies, including a cap of 0). Side 0: the same on [+0x48] (0x615871-0x6158C1).
   c. Message: sRepPositiveGain (0x11CBAC0, "Reputation Gain") / sRepNegativeGain (0x11CBA58, "Reputation Loss") + "\n" + name, icon sRepPositiveGainIcon (0x11CBD5C, very happy face) / sRepNegativeGainIcon (0x11CBAD0, sad face), 2.0 s (0x6157D9-0x615869; 0x6158D0-0x615960); shown on every call, even if the value did not change.
   d. after = 0x616950(side); if after != before: side 1 sets `[+0x4C] = 1` and the flag (0x615831-0x61583E), side 0 sets the flag and `[+0x4C] = 0` (0x615928-0x615932).
   e. Flag set: the same pending/at-once rule as section 12 f (0x615963-0x6159AD). Then MarkChanged vfunc 0x48(2) (0x6159B2-0x6159C5).

Engine check: `Reputation::addExact` = `change(rep, side, points, false)`: `held = cap > 0 ? min(held + points, cap) : held + points`. DIFFERENT only for a reputation whose cap is 0 or less: the exe always clamps to the cap (0x6157A1-0x6157CA), so a cap-0 reputation stays at 0 (share NaN, level 0) while the engine keeps the points (level 3). It matters only if a REPU record has a zero cap; the engine comment (reputation.cpp 113-115, "a reputation without a cap has none to hold") is a stand-in not found in the exe. The engine also rejects a non-finite amount (the exe does not test). Same side/amount type rules as the exe (float amount for the Exact commands, int step for the others). The message, the level compare and the level box are as in section 12 (differences 1 and 3 apply here too; the icon for gains is correct).

