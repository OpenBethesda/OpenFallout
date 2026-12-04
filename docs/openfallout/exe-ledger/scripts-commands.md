# Exe ledger: script commands

One row per script command of New Vegas (codes 0x1000 and up, the table that `scripts/openfallout/dump_command_table.py`
reads from the executables). Generated from the command tables of FalloutNV.exe and Fallout3.exe and the engine's
handlers; the rules behind each verdict are in [scripts.md](scripts.md).

- **exec**: the function a compiled script runs. **eval**: the function a condition (CTDA) runs; empty when the
  command can not be a condition.
- **status**: `confirmed` (the engine does what the exe does), `differs (fixed in <commit>)`, `unread`,
  `stand-in (removed in <commit>)`, `missing feature` (named in the note), `exact` (a fixed answer that is what the exe
  gives). A row that is still `unread` has not been compared yet.
- **uses**: calls in the scripts plus conditions in the records of FO3 and NV (docs/openfallout/coverage/tracker/command-usage.csv).

| code | name | engine | NV exec | NV eval | FO3 exec | FO3 eval | uses | status | note |
|---|---|---|---|---|---|---|---|---|---|
| 0x1001 | GetDistance | `objectcommands.cpp:64` | `0x5B4B20` | `0x59BFA0` | `0x51E2F0` | `0x50EB80` | 1486 | differs (fixed in a572ae4dbb) | 0 when either reference is missing |
| 0x1002 | AddItem | `actors.cpp:608` | `0x5B4BE0` |  | `0x530C50` |  | 2951 | differs (open) | G2: exe: count is a 16-bit word, leveled-list and form-list items expand, new weapons (type<10) get a 0.999 float on the new entry, non-player NPCs auto-equip after; engine adds `int` count only |
| 0x1003 | SetEssential | `combatcommands.cpp:227` | `0x5CD870` |  | `0x528EA0` |  | 133 | differs (fixed in 44f4059049) | flag 0 when left out and set when above 0 (0x5cd884; 0x5cd8cc) |
| 0x1004 | Rotate | `worldcommands.cpp:384` | `0x5C03D0` |  | `0x522720` |  | 5 | confirmed | G8: needs loaded 3D in exe; uppercase axis only |
| 0x1005 | GetLocked | `referencestate.cpp:118` | `0x5C48E0` | `0x59D010` | `0x523ED0` | `0x50F380` | 207 | differs (open) | G6: exe returns 2.0 as well as 1.0/0.0; terminal answer depends on hack/lockout state |
| 0x1006 | GetPos | `placementcommands.cpp:101` | `0x5C0590` | `0x59C0C0` | `0x5228B0` | `0x50EC60` | 135 | confirmed | G5: exec is a thin wrapper of eval; result untouched on bad axis |
| 0x1007 | SetPos | `placementcommands.cpp:137` | `0x5C05F0` |  | `0x532410` |  | 194 | differs (open) | G5: uppercase X/Y/Z only, refusal rule, out-of-range handling at +-4096000 in 0x575830 |
| 0x1008 | GetAngle | `placementcommands.cpp:108` | `0x5C0900` | `0x59C170` | `0x522A90` | `0x50ECF0` | 17 | differs (fixed in 46e28a50d7) | no wrap; float constant (0x59c1b9) |
| 0x1009 | SetAngle | `placementcommands.cpp:143` | `0x5C09C0` |  | `0x532550` |  | 88 | open (partly fixed in 46e28a50d7) | actor heading wrapped (0x4b1480) fixed; refusal rule 0x572c80 is falloutscripts.cpp (reported) |
| 0x100A | GetStartingPos | `worldcommands.cpp:327` | `0x5C08A0` | `0x59C230` | `0x522A30` | `0x50ED80` | 0 | confirmed | G8: non-actors: extra data 0xF (lazy); actors: Actor+0x160 UNREAD source |
| 0x100B | GetStartingAngle | `worldcommands.cpp:336` | `0x5C0960` | `0x59C2D0` | `0x522AF0` | `0x50EE00` | 0 | confirmed | G8: as GetStartingPos; degrees = radians * 57.2957763671875 |
| 0x100C | GetSecondsPassed | `objectcommands.cpp` | `0x5C0DD0` | `0x59C430` | `0x522EB0` | `0x50EF00` | 1929 | confirmed | G1: frame seconds (0x84D030); script-effect branch OPEN |
| 0x100D | Activate | `objectcommands.cpp:37` | `0x5B59F0` |  | `0x51E840` |  | 2190 | differs (fixed in a572ae4dbb) | a nested Activate deeper than 5 and a disabled activator do nothing (0x5B5A75; 0x5B5AD0) |
| 0x100E | GetActorValue | `actorvalues.cpp:296` | `0x5BD8A0` | `0x59C4F0` | `0x521760` | `0x50EF90` | 4204 | differs (open) | G3: no process => floor(base) int; disabled actor reads base record; core sum not proven equal |
| 0x100F | SetActorValue | `actorvalues.cpp:315` | `0x5BDCD0` |  | `0x521AB0` |  | 1801 | differs (fixed in ba454b84ea) | whole number (0x5bdcd0); Karma/XP refused (0x5bdd41); AI values clamped to their choices (0x880750) |
| 0x1010 | ModActorValue | `actorvalues.cpp:328` | `0x5BDE40` |  | `0x521C00` |  | 126 | open (partly fixed in ba454b84ea) | whole number; Karma/XP refused; AI values left (0x880ca1) fixed; Fatigue below fMinFatigue (0x881139) not modelled |
| 0x1011 | SetAtStart | `worldcommands.cpp:346` | `0x5C0BF0` |  | `0x522C30` |  | 0 | confirmed | G8: non-actors: start := current pose; actors UNREAD |
| 0x1012 | GetCurrentTime | `objectcommands.cpp:152` | `0x5C0DB0` | `0x59C8E0` | `0x522E90` | `0x50F250` | 431 | confirmed | G1: GameHour global value, 12.0 if the global is missing |
| 0x1013 | PlayGroup | `animationcommands.cpp:83` | `0x5C0DF0` |  | `0x532690` |  | 1951 | differs (open) | G12: the flag is an ease-in of flag/10 s (0x5C10AA, 0x101FFA0); an actor gets action 0xE (0x8A73E0) and its anim system picks the group; a non-actor stops same-named sequences then activates (0x47AAB0); OPEN: 0x897910, 0xA34F20 |
| 0x1014 | LoopGroup | `switches.cpp:33` | `0x5C11F0` |  | `0x522ED0` |  | 0 | missing feature | G7: exe sets an animation loop count; engine ignores |
| 0x1015 | SkipAnim | `switches.cpp:34` | `0x5C1710` |  | `0x522F80` |  | 0 | missing feature | G7: exe forces the animation to its end; engine ignores |
| 0x1016 | StartCombat | `combatcommands.cpp:151` | `0x5C1750` |  | `0x522FC0` |  | 1329 | differs (open) | G4: exe has "in conversation" refusal and ends player dialogue; engine rejects actor==target and unconscious, which the exe does not at this layer (C+H) |
| 0x1017 | StopCombat | `combatcommands.cpp:155` | `0x5C1A50` |  | `0x5231D0` |  | 461 | differs (open) | G12: sets [target+0x125] = 1 and drops extra 0x35 only; combat ends through the AI, not at once (0x5C1A50); FightAI is #290's |
| 0x1018 | GetScale | `placementcommands.cpp:125` | `0x5C1B60` | `0x59C930` | `0x523270` | `0x50F2A0` | 7 | confirmed | G5: raw `[ref+0x3C]` |
| 0x1019 | IsMoving | `actorstatus.cpp:388` | `0x5D7940` | `0x5A40D0` | `0x52D860` | `0x513100` | 1 | confirmed | G9: flags&0xF -> 1,2,3,4 |
| 0x101A | IsTurning | `actorstatus.cpp:392` | `0x5D7990` | `0x5A4160` | `0x52D8B0` | `0x513170` | 0 | confirmed | G9: flags&0x30 -> 1,2 |
| 0x101B | GetLineOfSight | `worldcommands.cpp:265` | `0x5C1CE0` | `0x59C990` | `0x523370` | `0x515850` | 72 | open | NPC viewers: the exe answers the last detection pass (record byte +0x1E via 0x8F6930) and the engine live geometry; G8 says that pass skips the cone but 0x8A0D10 ANDs the cone (0x8A1053) into one of its outputs and 0x8E40D0 calls 0x88C570 too: unsettled |
| 0x101C | AddSpell | `magic.cpp:740` | `0x5C1D40` |  | `0x53BCB0` |  | 71 | open (partly fixed in 64b4eb80b5) | answers 1 when added (0x5C1DF5) fixed; the HUD line for the player (sAddItemtoSpellList) is host side |
| 0x101D | RemoveSpell | `magic.cpp:745` | `0x5C1F00` |  | `0x532E20` |  | 197 | differs (fixed in 64b4eb80b5) | answers 1 when removed (0x5C1F8E) |
| 0x101E | Cast | `magic.cpp:756` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G7: does nothing, returns true |
| 0x101F | GetButtonPressed | `messagecommands.cpp` | `0x5B4A80` |  | `0x51E280` |  | 328 | confirmed | G5: returns false when there is no owner (engine returns -1, no stop) |
| 0x1020 | GetInSameCell | `objectcommands.cpp:75` | `0x5C76D0` | `0x59EE80` | `0x5254E0` | `0x510040` | 319 | confirmed | G1: both parent cells non-null and equal |
| 0x1021 | Enable | `objectcommands.cpp:44` | `0x5C43D0` |  | `0x523BD0` |  | 4989 | differs (open) | G1: exe refuses (error message only) when the ref has an enable-state parent |
| 0x1022 | Disable | `objectcommands.cpp:49` | `0x5C45E0` |  | `0x523D40` |  | 5218 | differs (open) | G1: same refusal; also skips an already-disabled or flag-0x4000 ref |
| 0x1023 | GetDisabled | `objectcommands.cpp:61` | `0x5C48C0` | `0x59CF50` | `0x523EB0` | `0x50F2F0` | 1341 | confirmed | G1: (disabled flag and not pending-enable) or pending-disable; engine applies at once |
| 0x1024 | MenuMode | `messagecommands.cpp:69` | `0x5C4240` | `0x59C380` | `0x523A90` | `0x50EE80` | 19 | differs (open) | G10a: exe: arg 0 = interface manager `[0x11D8A80]` exists, `byte [mgr]`, `[mgr+0xC] != 1` (0x702360/0x7023A0); arg != 0 = visible-menu byte table 0x11F308F[id] (ids 0x3E9..0x43C), id 1 special (0x702680). Engine answers only 0, 1001, 1009 and chargen menus |
| 0x1025 | PlaceAtMe | `objectcommands.cpp:94` | `0x5C4A70` |  | `0x53CA20` |  | 1270 | differs (open) | G12: result is the last reference placed (engine: first); objects after the first go on a 100-unit 8-point ring; count <= 0 places nothing, no cap; leveled lists 0x2C/0x2D at the placer's level; direction 0 front, 1 back, 2 and 3 sides, only with 3D (0x5C4A70/0x5C4B30) |
| 0x1026 | PlaySound | `presentation.cpp:71` | `0x5C21E0` |  | `0x523590` |  | 689 | confirmed | G6: non-positional play, reference ignored; second optional int changes the flag word (0x5C2257-0x5C2273), meaning UNREAD |
| 0x1027 | GetDisease | `actorstatus.cpp:622` | `0x5C67E0` | `0x59D250` | `0x5246F0` | `0x50F530` | 0 | confirmed | G9: eval only clears result (0) |
| 0x1028 | GetVampire | `switches.cpp:141` | `0x5C6800` | `0x59D2A0` | `0x524710` | `0x50F570` | 0 | confirmed | G7: always 0 (0x47C850 returns 0) |
| 0x1029 | GetClothingValue | none | `0x5C6820` | `0x59D320` | `0x524730` | `0x50F5E0` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x102A | SameFaction | `standing.cpp:384` | `0x5C6840` | `0x59D400` | `0x524750` | `0x514490` | 0 | differs (fixed in ad29231ebd) | G10a: eval 0x59D400: self must be IsActor (0x59D41D); any shared faction in the two BASE lists (0x59D4A4-0x59D4EB via 0x47D680); player skips flagged factions; runtime faction changes ignored. Engine uses effective runtime lists, no IsActor test, no flag skip |
| 0x102B | SameRace | `standing.cpp:406` | `0x5C68A0` | `0x59D540` | `0x5247B0` | `0x50F630` | 0 | differs (fixed in ad29231ebd) | G10a: eval 0x59D540: both refs' bases must be NPC_ (0x59D56A, 0x59D596), race = `[base+0x110]` (0x4AC110) compared by pointer (0x59D5C4); creatures give 0. Engine: same for race (needs race != 0), but see SameSex for creatures |
| 0x102C | SameSex | `standing.cpp:409` | `0x5C6900` | `0x59D610` | `0x524810` | `0x50F6B0` | 0 | differs (fixed in ad29231ebd) | G10a: eval 0x59D610: both bases NPC_ (0x59D63A, 0x59D666), flag bit 1 of `[base+0x34]` (0x5F0CC0, 0x461580) compared (0x59D696). Creatures/non-NPC give 0; engine compares mFemale (false==false) so two creatures give 1 |
| 0x102D | GetDetected | `combatcommands.cpp:177` | `0x5C69F0` | `0x59D6E0` | `0x5248D0` | `0x50F740` | 171 | differs (open) | G12: the AI's cached detection level of B in A's process (vfunc 0x504) > 0; -100 when A or B is 8192 or more from the player (0x8A0D10); no roll by the command |
| 0x102E | GetDead | `actors.cpp:654` | `0x5C6A50` | `0x59D840` | `0x524930` | `0x50F840` | 3438 | confirmed | G2: life state 1 (dying) or 2 (dead) via 0x8844F0(true); only for actors |
| 0x102F | GetItemCount | `actors.cpp:620` | `0x5C6A70` | `0x59D8E0` | `0x524950` | `0x514560` | 3534 | differs (open) | G2: exe: form-list argument sums members, result is abs(), negative base counts count as positive, works on CONT refs too; engine has no form-list sum |
| 0x1030 | GetGold | none | `0x5C6DF0` | `0x59DBE0` | `0x524C30` | `0x50F8B0` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1031 | GetSleeping | `objectcommands.cpp:143` | `0x5C6E10` | `0x59DC90` | `0x524C50` | `0x50F930` | 12 | confirmed | G1: states 6..10 map to 1,2,2,3,4; settled sleep (9) = 3 |
| 0x1032 | GetTalkedToPC | `dialogue.cpp:652` | `0x5C6F30` | `0x59E0F0` | `0x524D70` | `0x50FB60` | 533 | unread | G10a: eval 0x59E0F0: actor-only: result 1 if vfunc 0x98 (0x549580: `[form+8] & 0x40`) true. Read side matches the engine's per-reference flag; writer (vfunc 0xD0 = 0x4848B0 sets/clears bit 0x40) callers not identified |
| 0x1033 | Say | `mwscript/falloutscripts.cpp:417` | `0x5C8A50` |  | `0x534210` |  | 1045 | differs (open) | G10a: exec 0x5C8A50, five script args. Engine uses only args 1 and 2 and tests arg 2 with != 0 (exe: > 0, 0x5C8B02). Exe also: overrides iSpeakSoundLipDistance to 0x7FFFFFFF around the command (0x5C8B3E-0x5C8B48, restore 0x5C90AC; skipped on the arg-4 path 0x5C8D35), non-actor speakers speak through vfunc 0x13C when they have a 3D object (0x5C8FBE-0x5C9078), dead or process-less actors only mark the topic. Internals (0x61B320 response pick, vfunc 0x2A4 speak) not decoded |
| 0x1034 | SayTo | `mwscript/falloutscripts.cpp:479` | `0x5C9100` |  | `0x534660` |  | 1573 | differs (open) | G10a: exec 0x5C9100, four script args: target, topic, force-subtitles (> 0, 0x5C9192), skip-facing flag. Engine tests arg 3 with != 0 and ignores arg 4. For a high-process speaker (0x931850 == 0) the exe turns the actors toward each other first: target faces speaker (vfuncs 0x648/0x628 and 0x57BD60, only when arg 4 == 0, 0x5C927B) and speaker faces target (0x5C92C9-0x5C9303), then either marks the line as said silently (player in menu 0x94DF60, speaker not high-process, or 0x87F3D0 && 0x4F8960 == 6: 0x5C9305-0x5C93D6) or speaks it through vfunc 0x2A4 (0x5C9410). Always restores the lip-distanc |
| 0x1036 | StartQuest | `quests.cpp:435` | `0x5C71C0` |  | `0x525000` |  | 506 | confirmed | G1: sets running bit |
| 0x1037 | StopQuest | `quests.cpp:439` | `0x5C7220` |  | `0x525050` |  | 605 | confirmed | G1: clears running bit |
| 0x1038 | GetQuestRunning | `quests.cpp:433` | `0x5C6FB0` | `0x59E320` | `0x524DF0` | `0x50FBE0` | 847 | confirmed | G1: running bit (start state OPEN) |
| 0x1039 | SetStage | `quests.cpp:429` | `0x5C7140` |  | `0x524F80` |  | 4916 | differs (fixed in a572ae4dbb) | per 0x60D510: every passing entry adds its text; a quest that is over and not repeating stops early |
| 0x103A | GetStage | `quests.cpp:424` | `0x5C7070` | `0x59E420` | `0x524EB0` | `0x50FC80` | 6741 | confirmed | G1: stage byte, 0 for no quest |
| 0x103B | GetStageDone | `quests.cpp:426` | `0x5C70D0` | `0x59E490` | `0x524F10` | `0x50FCE0` | 2465 | confirmed | G1: done flag of the stage node |
| 0x103C | GetFactionRankDifference | `standing.cpp:345` | `0x5C72E0` | `0x59E510` | `0x5250F0` | `0x50FD40` | 6 | differs (fixed in ad29231ebd) | G10a: eval 0x59E510: actor-only self, both ranks from BASE lists via 0x47D680 with the player skip (0x59E5C2, 0x59E5E4); result = rankA - rankB only if neither is -1 (0x59E5EC-0x59E5FE). Engine reads effective runtime lists |
| 0x103D | GetAlarmed | `crime.cpp:999` | `0x5C7350` | `0x59E650` | `0x525160` | `0x50FE20` | 1 | differs (open) | G10a: eval 0x59E650: actor-only; 1 when the actor's current package type name == "Alarm" (type 21) (0x59E68E-0x59E6AF via 0x88B7F0 and table 0x119BCB0). Engine: stand-in (alarm responder still fighting the player) |
| 0x103E | IsRaining | `queries.cpp:38` | `0x5C73B0` | `0x59E8E0` | `0x5251C0` | `0x514980` | 26 | confirmed | G7: both weather branches, constants and directions match |
| 0x103F | GetAttacked | `combatcommands.cpp:188` | `0x5C7490` | `0x59EC30` | `0x5252A0` | `0x50FEA0` | 0 | confirmed | G12: process byte +0x1DA, set on hits (0x898EA4/0x898EC7), cleared by StopCombat and reset (0x59EC30) |
| 0x1040 | GetIsCreature | `actortraits.cpp:57` | `0x5C74B0` | `0x59ECC0` | `0x5252C0` | `0x50FF10` | 153 | confirmed | G2: base form type == 0x2B; (template follow is OPEN) |
| 0x1041 | GetLockLevel | `referencestate.cpp:121` | `0x5C4900` | `0x59D100` | `0x523EF0` | `0x50F430` | 11 | differs (open) | G6: exe adds a leveled-lock term and caps at 99; terminals use a different formula and -1 when unlocked |
| 0x1042 | GetShouldAttack | `combatcommands.cpp:191` | `0x5C74D0` | `0x59ED30` | `0x5252E0` | `0x50FF60` | 11 | differs (open) | G12: 100 or 0 by aggression x faction relation (0 never, 1 enemy, 2 enemy+neutral, 3 all), follower and player rules; already fighting (0x992640) gives 0 (0x8B06D0) |
| 0x1043 | GetInCell | `objectcommands.cpp:71` | `0x5C7530` | `0x59EF60` | `0x525340` | `0x5100C0` | 2853 | differs (open) | G1: exe compares the cell FULL name prefix (case-insensitive), engine uses editor id |
| 0x1044 | GetIsClass | `actortraits.cpp:48` | `0x5C7730` | `0x59F180` | `0x525540` | `0x510230` | 4 | confirmed | G2: base must be NPC_ (0x2A), param type 7, compares `[base+0x130]` |
| 0x1045 | GetIsRace | `actortraits.cpp:43` | `0x5C7890` | `0x59F240` | `0x525600` | `0x5102B0` | 50 | confirmed | G2: base must be NPC_, param type 0xC, compares race `[base+0x110]` |
| 0x1046 | GetIsSex | `actortraits.cpp:15` | `0x5C7950` | `0x59F3C0` | `0x5256C0` | `0x510390` | 1038 | differs (fixed in a572ae4dbb) | 0 for a creature; compares the sex number |
| 0x1047 | GetInFaction | `actors.cpp:683` | `0x5C79D0` | `0x59F630` | `0x525740` | `0x510520` | 7340 | confirmed | G2: effective membership = base list minus removal markers plus positive extra entries; exe has a one-entry cache (stale after AddToFaction), engine none |
| 0x1048 | GetIsID | `objectcommands.cpp:119` | `0x5C7BB0` | `0x59F7B0` | `0x525920` | `0x510610` | 51900 | confirmed | G1: resolved base form == param |
| 0x1049 | GetFactionRank | `actors.cpp:687` | `0x5C7E00` | `0x59FC50` | `0x525B60` | `0x510880` | 133 | differs (fixed in a572ae4dbb) | 1 in the faction and -1 out of it (0x8B8290; 0x8B8CA0) |
| 0x104A | GetGlobalValue | `objectcommands.cpp:147` | `0x5C83F0` | `0x59FD30` | `0x526020` | `0x510910` | 3277 | differs (fixed in a572ae4dbb) | -1 for a missing global (0x101A6B0) |
| 0x104B | IsSnowing | `worldcommands.cpp:430` | `0x5C73D0` | `0x59EA10` | `0x5251E0` | `0x5149E0` | 0 | confirmed | G8: snow with fade-in/out thresholds |
| 0x104C | GetDisposition | `standing.cpp:281` | `0x5C8450` | `0x59FDB0` | `0x526080` | `0x510960` | 36 | differs (open) | G10: eval 0x59FDB0 keeps a one-pair stale cache (0x11caae8/ec/f0) cleared only by 0x5a38e0 via 0x86f670 (callers 0x850d7f, 0x8705fe); engine standing.cpp:102 recomputes every call. Fix: reproduce the one-entry cache and its clear points. Calls vfunc 0x344 = 0x87fd90. |
| 0x104D | GetRandomPercent | `objectcommands.cpp:162` | `0x5C84B0` | `0x5A0040` | `0x5260E0` | `0x510A50` | 1143 | confirmed | G1: Mersenne twister value mod 100, 0..99 |
| 0x104E | StreamMusic | `mwscript/falloutscripts.cpp:436` | `0x5C2460` |  | `0x523760` |  | 0 | confirmed | G5: parses the string, does nothing |
| 0x1050 | GetLevel | `actorvalues.cpp:416` | `0x5C84D0` | `0x5A00C0` | `0x526100` | `0x510AB0` | 238 | differs (fixed in ba454b84ea) | no floor at 1 (0x47DFD7); unsigned word |
| 0x1051 | GetArmorRating | `equipment.cpp:615` | `0x5C84F0` | `0x5A0150` | `0x526120` | `0x510B20` | 1 | differs (open) | G6: exe returns actor value 0x12 (damage resistance) read from actor +0xA4 vfunc 0xC; engine sums worn armor ratings |
| 0x1052 | RemoveItem | `actors.cpp:614` | `0x5B4E90` |  | `0x53A480` |  | 2570 | differs (open) | G2: count clamped to held (engine same); exe also expands LVLI/FLST arguments, unequips equipped items first, shows a player message unless the silent argument is set |
| 0x1053 | ModDisposition | `standing.cpp:285` | `0x5C8510` |  | `0x526140` |  | 41 | differs (open) | G10: exe 0x5C8510 -> vfunc 0x460 = 0x87fb40 applies only when target == player; engine standing.cpp:122 applies to any target. Fix: ignore non-player targets. |
| 0x1054 | GetDeadCount | `actors.cpp:656` | `0x5C85C0` | `0x5A01F0` | `0x5261F0` | `0x510B90` | 1262 | differs (fixed in a572ae4dbb) | a count per base form that only goes up and is saved |
| 0x1055 | ShowMap | `mapmarkers.cpp:166` | `0x5C8620` |  | `0x526250` |  | 389 | differs (fixed in 4819ddb38d) | answers 1 (0x5C8728) |
| 0x1056 | StartConversation | `mwscript/falloutscripts.cpp:387` | `0x5C8740` |  | `0x526360` |  | 147 | differs (open) | G10a: exec 0x5C8740: disabled-flag gate (form flag 0x800, 0x5C87F0-0x5C880D); speaker must be an actor; speaker == player -> target.Activate(player) (0x5C8942-0x5C895C -> 0x573170); other speakers -> speaker vfunc 0x280 (0x8B2170) with locations and head-track flags (0x5C89A6-0x5C89B8), sets `[player+0x224]` = package when its type is 0x1C (0x5C89CB-0x5C89E8); anything else -> speaker.Activate(target) (0x5C89EF-0x5C89FC). Engine: refuses speaker == player, opens the player menu when target is the player, ignores location and head-track arguments |
| 0x1057 | Drop | `spawncommands.cpp:228` | `0x5B58D0` |  | `0x51E710` |  | 4 | confirmed | G7: RemoveItem to the world, always returns true |
| 0x1058 | AddTopic | `dialogue.cpp:648` | `0x5C9610` |  | `0x526640` |  | 18 | confirmed | G9: duplicate ignored; side call 0x61A5A0 OPEN |
| 0x1059 | ShowMessage | `messagecommands.cpp:51` | `0x5B4630` |  | `0x53DD40` |  | 2625 | confirmed | G5: false on null message / no owner / format failure; box vs HUD by flag 0x590d00 |
| 0x105A | SetAlert | `combatcommands.cpp:181` | `0x5C9670` |  | `0x5266A0` |  | 58 | differs (fixed in 44f4059049) | flag above 0 |
| 0x105B | GetIsAlerted | `combatcommands.cpp:186` | `0x5C9700` | `0x5A0260` | `0x526720` | `0x510BF0` | 14 | confirmed | G4: process flag via vfunc 0x31C, 0 without process |
| 0x105C | Look | `presentation.cpp:120` | `0x5C9790` |  | `0x5267B0` |  | 367 | differs (open) | G6: actor with process only; second optional int selects a different path (0x5C9829); engine records any reference and ignores arg 2 |
| 0x105D | StopLook | `presentation.cpp:125` | `0x5C98E0` |  | `0x5268C0` |  | 341 | confirmed | G6: actor only; clears the look-at extra data and head tracking (0x5C990F-0x5C9970) |
| 0x105E | EvaluatePackage | `packagecommands.cpp:28` | `0x5C95A0` |  | `0x5265F0` |  | 4132 | confirmed | G3: only sets flag +0x145; real evaluation next actor update; guards disabled/deleted |
| 0x105F | SendAssaultAlarm | `crime.cpp:1018` | `0x5DA2A0` |  | `0x52F120` |  | 106 | differs (open) | G10: exec 0x5DA2A0 has a faction path (alarm raised via faction) the engine lacks. |
| 0x1060 | EnablePlayerControls | `playercontrols.cpp:26` | `0x5CAD20` |  | `0x527870` |  | 283 | confirmed | G9: all seven default 1, mask cleared |
| 0x1061 | DisablePlayerControls | `playercontrols.cpp:30` | `0x5CAE30` |  | `0x527950` |  | 321 | confirmed | G9: flags/defaults/mask ops match |
| 0x1062 | GetPlayerControlsDisabled | `worldcommands.cpp:468` | `0x5CAF40` | `0x5A02F0` | `0x527A30` | `0x510C60` | 5 | confirmed | G8: mask bits and test match; eval takes a raw mask |
| 0x1063 | GetHeadingAngle | `placementcommands.cpp:116` | `0x5CB050` | `0x5A0410` | `0x527B10` | `0x510D00` | 13 | confirmed | G5: bearing minus heading, wrapped to [-pi, pi], times 57.29578 |
| 0x1064 | PickIdle | `switches.cpp:32` | `0x5CB0C0` |  | `0x534B20` |  | 2 | missing feature | G7: exe runs the idle-tree pick and plays the idle; engine ignores |
| 0x1065 | IsWeaponOut | `equipment.cpp:609` | `0x5CB660` | `0x5A0550` | `0x527C80` | `0x510E50` | 28 | confirmed | G6: process byte +0x135 (0x915D40); no process -> 0 |
| 0x1066 | IsTorchOut | `actorstatus.cpp:620` | `0x5CB6F0` | `0x5A2A50` | `0x527D00` | `0x512350` | 0 | confirmed | G9: 0 |
| 0x1067 | IsShieldOut | `actorstatus.cpp:621` | `0x5CB6F0` | `0x5A2A50` | `0x527D00` | `0x512350` | 0 | confirmed | G9: 0 |
| 0x1068 | CreateDetectionEvent | none | `0x5DAC80` |  | `0x52F850` |  | 4 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x1069 | IsActionRef | `objectcommands.cpp:111` | `0x5B5950` |  | `0x51E7A0` |  | 1183 | differs (open) | G1: exe reads the action ref stored on thisObj, engine uses a global |
| 0x106A | IsFacingUp | `actorstatus.cpp:415` | `0x5CB720` | `0x5A0710` | `0x527D20` | `0x514DD0` | 0 | differs (open) | G9: exe gives 1 when the spine node is not found; engine 0 |
| 0x106B | GetKnockedState | `mwscript/falloutdamage.cpp:220` | `0x5CB780` | `0x5A08C0` | `0x527D60` | `0x510EC0` | 5 | confirmed | G10a: eval 0x5A08C0: actor-only; process (`[actor+0x68]`, 0x8D8520) cast to MiddleHighProcess (RTTI cast 0x5A0914); state = signed byte `[process+0x13C]` (vfunc 0x40C = 0x8D8540); result 1 for state 3 or 4, else 0 (jump table 0x5A0998, index bytes 0x5A09A4). Engine knockedAnswer = 3 or 4 |
| 0x106C | GetWeaponAnimType | `equipment.cpp:612` | `0x5CB7B0` | `0x5A09B0` | `0x527D80` | `0x510F70` | 84 | open (partly fixed in 4819ddb38d) | table 0x118A838 fixed; an actor with no weapon answers 1 in the exe (0x5A0A72) and 0 here: the engine has no process test |
| 0x106D | IsWeaponSkillType | `mwscript/falloutdamage.cpp:155` | `0x5CB7E0` | `0x5A0AB0` | `0x527DA0` | `0x511000` | 52 | confirmed | G10a: eval 0x5A0AB0: base is WEAP (type 0x28) -> 1 if `[weapon+0x15C]` (0x8D85E0) == arg; base not WEAP -> 1 only for arg 45 (0x5A0AE7). eval returns FALSE (script error) for non-weapon base and arg != 45 (0x5A0AFC); engine answers 0. exec returns true without result when thisObj null (0x5CB83C) FO3: DIFFERENT (0x511000: no unarmed/45 branch; base must be WEAP; skill from 0x73B220) |
| 0x106E | GetCurrentAIPackage | `packagecommands.cpp:39` | `0x5CB850` | `0x5A0B60` | `0x527E10` | `0x511060` | 57 | differs (fixed in ba454b84ea) | 0 without a package (0x5a0b66) |
| 0x106F | IsWaiting | `actorstatus.cpp:406` | `0x5CB880` | `0x5A0E80` | `0x527E30` | `0x5112A0` | 0 | confirmed | G9: package flag 0x10000 or list entry 13 |
| 0x1070 | IsIdlePlaying | `actorstatus.cpp:435` | `0x5CB8B0` | `0x5A0F10` | `0x527E50` | `0x511310` | 22 | unread | G10a: eval 0x5A0F10: result 1 when the process's idle object (process vfunc 0x1B8 = 0x602150, field `[process+0x1C0]`, via actor vfunc 0x1E4 = 0x8B70D0) exists and 0x4985F0 says not finished. Engine sets the flag only for a script-played idle group; whether that equals the exe idle object (also package idles) not settled |
| 0x1071 | CompleteQuest | `quests.cpp:445` | `0x5C7280` |  | `0x5250A0` |  | 128 | confirmed | G1: sets completed bit once, clears the active quest |
| 0x1072 | Lock | `referencestate.cpp:126` | `0x5CBF80` |  | `0x527E70` |  | 427 | differs (open) | G6: level 0 = keep old level, level != 0 written as a byte (negative wraps); closes an open door first; terminal path is different |
| 0x1073 | UnLock | `referencestate.cpp:131` | `0x5CC120` |  | `0x527FB0` |  | 793 | confirmed | G6: clears lock bit, keeps level (0x5CC181-0x5CC186); terminal path = state -1/-2 (0x501B40); hidden arg UNREAD |
| 0x1074 | GetMinorCrimeCount | `crime.cpp:954` | `0x5D94C0` | `0x5A4AA0` | `0x52E990` | `0x513740` | 14 | confirmed | G10a: eval 0x5A4AA0: actor-only; player: `[player+0x13C]` (0x5A4B40); others: sum over the integrated faction list of `[faction+0x48]` (0x8B7E20 -> 0x6733E0). Engine has the same two-case shape |
| 0x1075 | GetMajorCrimeCount | `crime.cpp:960` | `0x5D94E0` | `0x5A4B60` | `0x52E9B0` | `0x5137C0` | 41 | confirmed | G10a: eval 0x5A4B60: player: `[player+0x140] & 0x3FFFFFFF` (0x5A4C00); others: sum of `[faction+0x44]` (0x8B7F00 -> 0x8041A0) |
| 0x1076 | GetActorAggroRadiusViolated | `switches.cpp:36` | `0x5DA280` | `0x5A4F30` | `0x52F100` | `0x513AE0` | 0 | missing feature | G7: exe returns 1 when the process state byte is 0x0E; engine always 0 |
| 0x1077 | GetCrimeKnown | `crime.cpp:974` | `0x5CC240` |  | `0x528090` |  | 0 | differs (open) | G10: exec 0x5CC240; same 0x972600 list search as GetCrime; engine crime.cpp differs in who-knows rule. Re-read before fixing. |
| 0x1078 | SetEnemy | `combatcommands.cpp:247` | `0x5C81F0` |  | `0x525E50` |  | 687 | confirmed | G4: per-faction relation 1 (enemy) or 0 (neutral if flag nonzero), both directions (0x5C8264..0x5C829E) |
| 0x1079 | SetAlly | `combatcommands.cpp:256` | `0x5C8120` |  | `0x525D90` |  | 191 | confirmed | G4: relation 2 (ally) or 3 (friend if flag nonzero), both directions |
| 0x107A | GetCrime | `crime.cpp:968` | `0x5CC2F0` | `0x5A0F90` | `0x528140` | `0x511370` | 0 | differs (open) | G10: eval 0x5A0F90 searches list at singleton 0x11e0e80+0x44+4*type via 0x972600; type outside 0..5 returns false. Engine crime.cpp:278 hasCrime semantics differ. Fix: copy the list search and range check. |
| 0x107B | IsGreetingPlayer | none | `0x5DB3B0` | `0x5A5330` | `0x52FA40` | `0x513DF0` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x107C | StartMisterSandMan | `actorstatus.cpp:577` | `0x5CFDF0` |  | `0x52A4B0` |  | 2 | differs (open) | G9: exe runs a package start on the feeder (vfunc 0x374) with the target's furniture; engine only sets a flag |
| 0x107D | IsGuard | `crime.cpp:981` | `0x5CC370` | `0x5A10B0` | `0x5281C0` | `0x511420` | 0 | confirmed | G10a: eval 0x5A10B0: base must be NPC_ (0x5A10D7); class = `[base+0x130]` (0x502430) non-null and class flag bit 2 of `[class+0x54]` (0x5F6E60). exec 0x5CC370 returns false when thisObj is null (engine: 0.0) |
| 0x107E | StartCannibal | `actorstatus.cpp:576` | `0x5CFEF0` |  | `0x52A560` |  | 5 | differs (open) | G9: exe runs a package start on the feeder (vfunc 0x378); engine only sets a flag |
| 0x107F | HasBeenEaten | `objectstate.cpp:385` | `0x5CFDD0` | `0x5A29D0` | `0x52A490` | `0x5124A0` | 11 | missing feature | G6: engine constant 0; exe reads extra data 0x5F byte of a dead actor |
| 0x1080 | GetFatiguePercentage | `actorstatus.cpp:556` | `0x5BE6A0` | `0x59C760` | `0x522180` | `0x50F130` | 0 | confirmed | G9: current/permanent of AV 0x16, 1.0 if permanent 0 (AV semantics OPEN) |
| 0x1081 | GetPCIsClass | `actortraits.cpp:33` | `0x5C7A30` | `0x59F730` | `0x5257A0` | `0x5105D0` | 0 | confirmed | G2: GetIsClass with thisObj = player (0x59F730) |
| 0x1082 | GetPCIsRace | `actortraits.cpp:28` | `0x5C7A90` | `0x59F750` | `0x525800` | `0x5105E0` | 16 | confirmed | G2: GetIsRace with thisObj = player (0x59F750) |
| 0x1083 | GetPCIsSex | `actortraits.cpp:21` | `0x5C7AF0` | `0x59F770` | `0x525860` | `0x5105F0` | 881 | differs (fixed in a572ae4dbb) | compares the sex number |
| 0x1084 | GetPCInFaction | `standing.cpp:390` | `0x5C7B50` | `0x59F790` | `0x5258C0` | `0x510600` | 0 | differs (open) | G10: eval 0x59F790 has own stale one-pair cache (0x11cab00/04/08) cleared only by 0x5a38e0 (0x86f670; callers 0x850d7f, 0x8705fe). Fix: add same cache; member = rank byte +4 >= 0. |
| 0x1085 | SameFactionAsPC | `standing.cpp:387` | `0x5C6960` | `0x59D3A0` | `0x524870` | `0x515BB0` | 0 | differs (fixed in ad29231ebd) | G10a: exec 0x5C6960 = SameFaction eval 0x59D400 with other = player (0x11DEA3C); same differences as SameFaction |
| 0x1086 | SameRaceAsPC | `standing.cpp:412` | `0x5C6990` | `0x59D3C0` | `0x524890` | `0x514450` | 0 | differs (fixed in ad29231ebd) | G10a: exec 0x5C6990 = SameRace eval 0x59D540 with player; same differences as SameRace |
| 0x1087 | SameSexAsPC | `standing.cpp:415` | `0x5C69C0` | `0x59D3E0` | `0x5248B0` | `0x514470` | 0 | differs (fixed in ad29231ebd) | G10a: exec 0x5C69C0 = SameSex eval 0x59D610 with player |
| 0x1088 | GetIsReference | `objectcommands.cpp:115` | `0x5C7DA0` | `0x59FBB0` | `0x525B00` | `0x510810` | 832 | confirmed | G1: thisObj and param non-null and equal |
| 0x1089 | SetFactionRank | `actors.cpp:677` | `0x5C7E60` |  | `0x525BC0` |  | 189 | differs (fixed in 5f55ee5b3d) | rank is a signed byte; below -1 the record decides membership (0x436F20; 0x436F80; 0x8B8E90) |
| 0x108A | ModFactionRank | `standing.cpp:359` | `0x5C7F10` |  | `0x525C60` |  | 0 | differs (fixed in ad29231ebd) | starts from what GetFactionRank answers, 1 for a member (0x8B86FD -> 0x8B834E; Fallout3.exe 0x70B752), plus the change as a signed byte, at least 0, stored as a byte (0x8B870B-0x8B871E) |
| 0x108B | KillActor | `actors.cpp:660` | `0x5BE2A0` |  | `0x522030` |  | 1284 | differs (open) | G12: gate 0x8BD700 = base flag bit 31 OR ghost (process flag 0x10000000 / extra 0x1F) OR child; an essential actor is handled in 0x89D900 (bEssentialTakeNoDamage: healed to 0.3 x base, never dies) |
| 0x108C | ResurrectActor | `actorvalues.cpp:407` | `0x5BE5E0` |  | `0x531AA0` |  | 545 | open (partly fixed in ba454b84ea) | argument == 1 restores health and skips the rest (confirmed); with any other argument 0x89F780 clears the +0xD0/+0xE0 lists, rebuilds the process and runs a placement switch (0x9334B0); 0x906DC0, 0x43FCD0 unread |
| 0x108D | IsTalking | `dialogue.cpp:656` | `0x5CC3A0` | `0x5A1150` | `0x5281E0` | `0x511490` | 35 | differs (open) | G9: exe = actor speaking flag / process voice state, engine = dialogue UI speaker |
| 0x108E | GetWalkSpeed | `actorstatus.cpp:423` | `0x5CC3D0` | `0x59C860` | `0x528200` | `0x50F1F0` | 0 | missing feature | G10a: eval 0x59C860: actor-only; value = actor movement-speed function (vfunc 0x458 = 0x885A50 -> 0x647D10, cached at `[process+0x2C]+0x38`), NOT an animation velocity. Engine returns the gait walk velocity. exec returns FALSE for null thisObj (0x5CC3D9) |
| 0x108F | GetCurrentAIProcedure | `actorstatus.cpp:452` | `0x5CC400` | `0x5A1210` | `0x528220` | `0x511510` | 47 | differs (open) | G9: package type 37 stage 1 depends on process vfunc 0x274; engine fixed 45 |
| 0x1090 | GetTrespassWarningLevel | `crime.cpp:1054` | `0x5CC430` | `0x5A1770` | `0x528240` | `0x5118F0` | 73 | differs (open) | G10a: eval 0x5A1770: result -1 default; current package (0x9344A0) type 23 (Trespass) -> `[pkg+0x84]`; type 14 -> form id of process vfunc 0x274 object; else -1. exec returns true WITHOUT touching result when thisObj null (0x5CC44F). Engine: its own trespass map |
| 0x1091 | IsTrespassing | `crime.cpp:1057` | `0x5CC460` | `0x5A1900` | `0x528260` | `0x5119F0` | 0 | differs (open) | G10a: eval 0x5A1900: actor-only; result 1 if actor vfunc 0x448 (cached byte `[actor+0x1C0]`, refreshed by vfunc 0x44C = 0x8D2A40 -> cell ownership test 0x546DA0) is true. Engine: player only, "any trespass pending" |
| 0x1092 | IsInMyOwnedCell | `crime.cpp:1062` | `0x5CC490` | `0x5A19A0` | `0x528280` | `0x511A60` | 0 | differs (open) | G10: eval 0x5A19A0 -> helper 0x546CA0: owner NPC = actor base; owner faction = rank (0x47d680) >= cell min rank (0x546ac0) at 0x546d8f jl. Engine Law::mayTake (crime.cpp:728) tests membership only. Fix: add min-rank compare. |
| 0x1093 | GetWindSpeed | `worldcommands.cpp:426` | `0x5C73F0` | `0x5A1880` | `0x525200` | `0x511990` | 0 | confirmed | G8: sky wind field (sky+0xCC) |
| 0x1094 | GetCurrentWeatherPercent | `worldcommands.cpp:424` | `0x5C7410` | `0x59EB60` | `0x525220` | `0x514A40` | 0 | differs (open) | G8: exe returns sky+0xF4 even with no weather; engine 0 |
| 0x1095 | GetIsCurrentWeather | `worldcommands.cpp:421` | `0x5C7430` | `0x59EBB0` | `0x525240` | `0x514A90` | 2 | confirmed | G8: edge: a non-weather argument equals 'no weather' |
| 0x1096 | IsContinuingPackagePCNear | `switches.cpp:37` | `0x5CC4C0` | `0x5A1A40` | `0x5282A0` | `0x511AD0` | 0 | missing feature | G7: exe returns process vfunc 0x4E0 result; engine always 0 |
| 0x1097 | AddScriptPackage | `packagecommands.cpp:17` | `0x5CC4F0` |  | `0x5282C0` |  | 1483 | differs (open) | G12: needs an actor with a process; the old package is kept with flag 0x800 and the new one is made current at once (0x5CC4F0) |
| 0x1098 | RemoveScriptPackage | `packagecommands.cpp:23` | `0x5CC7C0` |  | `0x528490` |  | 310 | unread | G12: removes the current package after stopping combat; which package is removed needs 0x5AC750 |
| 0x1099 | CanHaveFlames | none | `0x5CC910` | `0x5A1AD0` | `0x528570` | `0x514F30` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x109A | HasFlames | none | `0x5CC940` | `0x5A1B80` | `0x528590` | `0x511B40` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x109B | AddFlames | none | `0x5CC970` |  | `0x5285B0` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x109C | RemoveFlames | none | `0x5CCA50` |  | `0x528690` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x109D | GetOpenState | `animationcommands.cpp:126` | `0x5CCAF0` | `0x5A1C30` | `0x528710` | `0x511BD0` | 287 | confirmed | G3: 1 open / 3 closed, 2 opening / 4 closing from anim state (0x47b250) |
| 0x109E | MoveToMarker | `placementcommands.cpp:92` | `0x5CCF50` |  | `0x528A60` |  | 2662 | differs (open) | G5: exe sets X angle 0 and Z angle only when destination cell is loaded; refusal rule; player skip; engine always sets Z (falloutscripts.cpp only) |
| 0x109F | GetSitting | `objectcommands.cpp:139` | `0x5C6E30` | `0x59DD90` | `0x524C70` | `0x50F9D0` | 167 | confirmed | G1: states 1..5 map to 1,2,2,3,4; settled sit (4) = 3 |
| 0x10A0 | GetFurnitureMarkerID | `actorstatus.cpp:549` | `0x5C6E50` | `0x59DE90` | `0x524C90` | `0x50FA70` | 8 | differs (open) | G10a: eval 0x59DE90: actor-only; process vfunc 0x4C4 = 0x921080: furniture ref `[process+0x140]`, marker index byte `[process+0x144]` (0x7F = none) -> entry of the furniture 3D's marker data (0xC54400, 0x5094D0) -> byte `[entry+0xE]` (0x5094B0). Engine returns its own "kind" |
| 0x10A1 | GetIsCurrentPackage | `packagecommands.cpp:34` | `0x5CD440` | `0x5A1C90` | `0x528BE0` | `0x511C30` | 1482 | confirmed | G3: extra-package substitution for types 18..36 not in engine (OPEN) |
| 0x10A2 | IsCurrentFurnitureRef | `objectcommands.cpp:126` | `0x5C6E70` | `0x59DF40` | `0x524CB0` | `0x50FAF0` | 9 | confirmed | G1: current furniture ref == param |
| 0x10A3 | IsCurrentFurnitureObj | `objectcommands.cpp:130` | `0x5C6ED0` | `0x59DFE0` | `0x524D10` | `0x514740` | 1 | differs (fixed in a572ae4dbb) | a form list argument is searched (IsInList 0x1174) |
| 0x10A4 | SetSize | `worldcommands.cpp:367` | `0x5BDDB0` |  | `0x521B80` |  | 0 | missing feature | G8: engine logs and does nothing |
| 0x10A5 | RemoveMe | `spawncommands.cpp:208` | `0x5B53D0` |  | `0x51E3B0` |  | 134 | differs (fixed in 64b4eb80b5) | ends the run after the move (returns false 0x5B54EC) |
| 0x10A6 | DropMe | `spawncommands.cpp:216` | `0x5B5860` |  | `0x51E6C0` |  | 58 | differs (fixed in 64b4eb80b5) | ends the run after the drop (returns false 0x5B58BA) |
| 0x10A7 | GetFactionReaction | `standing.cpp:324` | `0x5C7FD0` |  | `0x534140` |  | 0 | confirmed | G10a: exec 0x5C7FD0: result 0; both factions non-null -> 0x5FD3B0 -> 0x48BF50: modifier (`[entry+4]`) of faction2 in faction1's reaction list (`faction1+0x24`), 0 when absent |
| 0x10A8 | SetFactionReaction | `standing.cpp:329` | `0x5C80A0` |  | `0x525D00` |  | 4 | confirmed | G10a: exec 0x5C80A0 -> 0x5FD3D0 -> 0x48BFC0: set entry value; value 0 on an entry whose `[+8]` is 0 deletes it; absent entry with value 0 creates nothing (see notes: combat-reaction field +8) |
| 0x10A9 | ModFactionReaction | `standing.cpp:336` | `0x5C82C0` |  | `0x525F10` |  | 0 | confirmed | G10a: exec 0x5C82C0 -> 0x5FD400 -> 0x48C0B0: delta 0 does nothing; entry += delta; new entry if absent; entry deleted when the sum is 0 (even if `[+8]` is set) |
| 0x10AA | GetDayOfWeek | `objectcommands.cpp:154` | `0x5CD570` | `0x5A1D80` | `0x528D00` | `0x511CE0` | 83 | differs (fixed in a572ae4dbb) | days passed truncated to a whole number then mod 7 (0x867EF0) |
| 0x10AB | IgnoreCrime | `objectstate.cpp:338` | `0x5DB3F0` |  | `0x52FA80` |  | 244 | confirmed | G6: Actor only, arg > 0, Character byte +0x144 (0x87D630) |
| 0x10AC | GetTalkedToPCParam | `dialogue.cpp:654` | `0x5C6F50` | `0x59E0F0` | `0x524D90` | `0x50FB60` | 0 | differs (open) | G9: eval ignores param1 when a subject exists; exec passes param with subject 0 |
| 0x10AD | RemoveAllItems | `actors.cpp:625` | `0x5B5690` |  | `0x51E520` |  | 98 | differs (open) | G12: the player's quest items (form flag 0x400) never move (unequipped if worn); non-playable biped items stay; arg 2 keeps the owner, arg 3 hides the message (0x4CE380) |
| 0x10AE | WakeUpPC | `queries.cpp:43` | `0x5CD5B0` |  | `0x528D40` |  | 3 | confirmed | G7: only while the sleeping flag is set |
| 0x10AF | IsPCSleeping | `queries.cpp:40` | `0x5CD590` | `0x5A1DE0` | `0x528D20` | `0x511D40` | 4 | confirmed | G7: byte player+0x658; writers OPEN |
| 0x10B0 | IsPCAMurderer | `crime.cpp:984` | `0x5CD630` | `0x5A1E70` | `0x528DC0` | `0x511DA0` | 0 | confirmed | G10a: exec 0x5CD630 -> eval 0x5A1E70 ignores thisObj: result = 1 if `byte [player+0x6D8]` != 0 (0x953F60). Writer 0x953F80 (only caller 0x89E2B0), cleared 0x938BAA |
| 0x10B1 | SetCombatStyle | `objectstate.cpp:378` | `0x5CD650` |  | `0x528DE0` |  | 206 | confirmed | G6: extra-data combat style stored, null clears (0x8A8010); teammates get a package refresh (0x5CD6CF-0x5CD736) |
| 0x10B2 | PlaySound3D | `presentation.cpp:76` | `0x5C22F0` |  | `0x523640` |  | 277 | differs (open) | G6: exe plays only if the reference exists and has 3D loaded (0x5C2362-0x5C237E); engine plays 2D when the reference is null |
| 0x10B3 | SelectPlayerSpell | `magic.cpp:778` | `0x5CD750` |  | `0x534ED0` |  | 0 | unread | G7: exe selects a SpellItem or a book; engine stores a form id |
| 0x10B4 | GetDetectionLevel | `crime.cpp:1002` | `0x5CD990` | `0x5A1EE0` | `0x528FA0` | `0x511E00` | 0 | unread | G10: not individually verified; exec 0x5CD990 eval 0x5A1EE0; engine components/falloutscript/crime.cpp:1002 |
| 0x10B5 | IsActorDetected | `crime.cpp:1008` | `0x5CDA20` |  | `0x529020` |  | 0 | unread | G10: not individually verified; exec 0x5CDA20; engine components/falloutscript/crime.cpp:1008 |
| 0x10B6 | GetEquipped | `equipment.cpp:606` | `0x5C6D90` | `0x59DA90` | `0x524BD0` | `0x514680` | 678 | differs (open) | G6: exe accepts a form list (type 0x55) and answers 1 if any member is worn (0x59DAF0-0x59DB93); engine takes a single item |
| 0x10B7 | Wait | none | `0x5CDAD0` |  | `0x5290C0` |  | 1 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x10B8 | StopWaiting | none | `0x5CDC10` |  | `0x5291D0` |  | 2 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x10B9 | IsSwimming | `actorstatus.cpp:401` | `0x5CD9F0` | `0x5A1FA0` | `0x529000` | `0x511E90` | 0 | confirmed | G9: byte +0x14D |
| 0x10BA | ScriptEffectElapsedSeconds | `objectcommands.cpp` | `0x5C43A0` |  | `0x523BB0` |  | 26 | confirmed | G1: 0 without effect context (engine feed OPEN) |
| 0x10BB | SetCellPublicFlag | `objectstate.cpp:332` | `0x5C7660` |  | `0x525470` |  | 13 | confirmed | G6: cell byte +0x24 bit 0x20, arg > 0 (0x544340) |
| 0x10BC | GetPCSleepHours | `queries.cpp:52` | `0x5CDE00` |  | `0x529360` |  | 2 | confirmed | G7: int at player+0x654; engine returns 0 outside a rest (OPEN) |
| 0x10BD | SetPCSleepHours | `queries.cpp:47` | `0x5CDE40` |  | `0x529380` |  | 5 | differs (open) | G7: exe stores hours AND sets the sleeping flag unconditionally; engine acts only during a rest |
| 0x10BE | GetAmountSoldStolen | `crime.cpp:1011` | `0x5CDEA0` | `0x5A2050` | `0x5293E0` | `0x511F00` | 0 | unread | G10: not individually verified; exec 0x5CDEA0 eval 0x5A2050; engine components/falloutscript/crime.cpp:1011 |
| 0x10BF | ModAmountSoldStolen | `crime.cpp:1012` | `0x5CDEC0` |  | `0x529400` |  | 0 | unread | G10: not individually verified; exec 0x5CDEC0; engine components/falloutscript/crime.cpp:1012 |
| 0x10C0 | GetIgnoreCrime | `objectstate.cpp:343` | `0x5DB3D0` | `0x5A59A0` | `0x52FA60` | `0x514320` | 5 | confirmed | G6: Character byte +0x144 (0x87D650) |
| 0x10C1 | GetPCExpelled | none | `0x5CDF50` | `0x5A20D0` | `0x529450` | `0x511F50` | 0 | unread | registered by flagCommands (crime.cpp); not compared yet |
| 0x10C2 | SetPCExpelled | none | `0x5CDFB0` |  | `0x5294B0` |  | 0 | unread | registered by flagCommands (crime.cpp); not compared yet |
| 0x10C3 | GetPCFactionMurder | none | `0x5CE060` | `0x5A2150` | `0x529540` | `0x511FC0` | 0 | unread | registered by flagCommands (crime.cpp); not compared yet |
| 0x10C4 | SetPCFactionMurder | none | `0x5CE0C0` |  | `0x5295A0` |  | 0 | unread | registered by flagCommands (crime.cpp); not compared yet |
| 0x10C5 | GetPCEnemyofFaction | `objectstate.cpp:373` | `0x5CE130` | `0x5A21F0` | `0x529620` | `0x512030` | 7 | confirmed | G6: faction flag +0x34 bit 0x10 (0x5A2270) |
| 0x10C6 | SetPCEnemyofFaction | `objectstate.cpp:368` | `0x5CE190` |  | `0x529680` |  | 24 | differs (fixed in 4819ddb38d) | flag != 0 (0x5CE1DB) |
| 0x10C7 | GetPCFactionAttack | none | `0x5CE200` | `0x5A2290` | `0x529700` | `0x5120A0` | 0 | unread | registered by flagCommands (crime.cpp); not compared yet |
| 0x10C8 | SetPCFactionAttack | none | `0x5CE260` |  | `0x529760` |  | 0 | unread | registered by flagCommands (crime.cpp); not compared yet |
| 0x10CB | GetDestroyed | `referencestate.cpp:136` | `0x5CE2D0` | `0x5A2330` | `0x5297E0` | `0x512110` | 98 | confirmed | G6: form flag 0x800000 (0x477BA0) |
| 0x10CC | SetDestroyed | `referencestate.cpp:139` | `0x5CE2F0` |  | `0x529800` |  | 547 | confirmed | G6: form flag 0x800000 set/clear on the reference (0x484650), arg != 0 |
| 0x10CD | GetActionRef | `objectcommands.cpp` | `0x5CE360` |  | `0x529870` |  | 520 | differs (open) | G1: exe reads action ref stored on thisObj, engine global |
| 0x10CE | GetSelf | `objectcommands.cpp:105` | `0x5CE3E0` |  | `0x5298E0` |  | 680 | confirmed | G1: ref id (exe has extra type gates, OPEN) |
| 0x10CF | GetContainer | `mwscript/falloutscripts.cpp:259` | `0x5CE5C0` |  | `0x529A70` |  | 11 | confirmed | G5: containing object of the script, only when thisObj is set |
| 0x10D0 | GetForceRun | `actorstatus.cpp:495` | `0x5CE730` |  | `0x529BC0` |  | 0 | confirmed | G9: byte +0x124 |
| 0x10D1 | SetForceRun | `actorstatus.cpp:490` | `0x5CE7B0` |  | `0x529C30` |  | 0 | differs (fixed in 4819ddb38d) | answers 1 for an actor (0x5CE7E0) |
| 0x10D2 | GetForceSneak | `actorstatus.cpp:504` | `0x5CE870` |  | `0x529CE0` |  | 12 | confirmed | G9: byte +0x125 |
| 0x10D3 | SetForceSneak | `actorstatus.cpp:499` | `0x5CE910` |  | `0x529D50` |  | 16 | differs (fixed in 4819ddb38d) | answers 1 for an actor (0x5CE940) |
| 0x10D4 | AdvancePCSkill | `actorstatus.cpp:625` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G9: exec is `mov al,1; ret` (0x5D4A40) |
| 0x10D5 | AdvancePCLevel | `actorstatus.cpp:592` | `0x5CE9F0` |  | `0x529E00` |  | 0 | differs (fixed in 44f4059049) | level + 1; experience stays (0x5ce9f0) |
| 0x10D6 | HasMagicEffect | `magic.cpp:782` | `0x5CEA30` | `0x5A2390` | `0x529E30` | `0x512160` | 74 | unread | G7: same question as IsSpellTarget |
| 0x10D7 | GetDefaultOpen | `worldcommands.cpp:352` | `0x5CEB90` | `0x5A27E0` | `0x529F90` | `0x512320` | 0 | confirmed | G8: extra flag 8; false when thisObj is null |
| 0x10D8 | SetDefaultOpen | `worldcommands.cpp:359` | `0x5CEBF0` |  | `0x529FE0` |  | 0 | confirmed | G8: bit 8 set/cleared, then door opened/closed |
| 0x10D9 | ShowClassMenu | `worldcommands.cpp:660` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G8: stub |
| 0x10DA | ShowRaceMenu | `chargen.cpp:697` | `0x5CEDF0` |  | `0x52A1B0` |  | 5 | unread | G10: not individually verified; exec 0x5CEDF0; engine components/falloutscript/chargen.cpp:697 |
| 0x10DB | GetAnimAction | `actorstatus.cpp:429` | `0x5D79E0` | `0x5A41C0` | `0x52D900` | `0x5131C0` | 49 | confirmed | G9: -1 default, process vfunc 0x3E4 |
| 0x10DC | ShowNameMenu | `chargen.cpp:696` | `0x5CEE70` |  | `0x53E320` |  | 0 | unread | G10: not individually verified; exec 0x5CEE70; engine components/falloutscript/chargen.cpp:696 |
| 0x10DD | SetOpenState | `animationcommands.cpp:129` | `0x5CED30` |  | `0x52A0F0` |  | 534 | differs (open) | G3: exe always queues the Open/Close anim; engine skips when already in that state |
| 0x10DF | IsSpellTarget | `magic.cpp:789` | `0x5CEA90` | `0x5A2440` | `0x529E90` | `0x5121E0` | 76 | unread | G7: exe counts any active effect from the item except the dummy effect; whether condition-failed effects stay in the list not read |
| 0x10E0 | GetVATSMode | `mwscript/falloutscripts.cpp:376` | `0x5CEB50` | `0x5A2590` | `0x529F50` | `0x5122D0` | 3 | differs (open) | G5: returns the integer at `[0x11F2250+8]` (a mode number), not 0/1 |
| 0x10E1 | GetPersuasionNumber | `standing.cpp:317` | `0x5CFD70` | `0x5A2A50` | `0x52A430` | `0x512350` | 0 | unread | G10: not individually verified; exec 0x5CFD70 eval 0x5A2A50; engine components/falloutscript/standing.cpp:317 |
| 0x10E2 | GetSandman | `actorstatus.cpp:583` | `0x5CFD90` | `0x5A2810` | `0x52A450` | `0x512360` | 0 | differs (open) | G9: exe: player's current package type == 0x25 now; engine flag never clears |
| 0x10E3 | GetCannibal | `actorstatus.cpp:578` | `0x5CFDB0` | `0x5A2890` | `0x52A470` | `0x5123C0` | 0 | differs (open) | G9: exe: player's current package type == 0x26 now; engine flag never clears |
| 0x10E4 | GetIsClassDefault | `actorstatus.cpp:623` | `0x5D4A40` | `0x5A2A50` | `0x52A5E0` | `0x512350` | 0 | confirmed | G9: exec 0x5D4A40, eval clears result (0) |
| 0x10E5 | GetClassDefaultMatch | none | `0x5D4A40` | `0x5A2A50` | `0x52A5E0` | `0x512350` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x10E6 | GetInCellParam | `worldcommands.cpp:280` | `0x5C7590` | `0x59EF60` | `0x5253A0` | `0x5100C0` | 65 | differs (open) | G8: engine lacks the exe's one-entry result cache (stale answers) and the ref-type filter |
| 0x10E7 | SetInChargen | `chargen.cpp:766` | `0x5C7790` |  | `0x5255A0` |  | 22 | unread | G10: not individually verified; exec 0x5C7790; engine components/falloutscript/chargen.cpp:766 |
| 0x10E8 | GetCombatTarget | `combatcommands.cpp:169` | `0x5CE480` |  | `0x529960` |  | 99 | confirmed | G4: actor only; target ref or 0; no eval (script-only) |
| 0x10E9 | GetPackageTarget | `actorstatus.cpp:459` | `0x5CE520` |  | `0x5299F0` |  | 0 | unread | G9: exe: formid of the object at process+0xC; meaning not proven |
| 0x10EA | ShowSpellMaking | none | `0x5D4A40` |  | `0x52A5E0` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x10EB | GetVatsTargetHeight | `mwscript/falloutvatscommands.cpp:145` | `0x5CEB70` | `0x5A25F0` | `0x529F70` | `0x514FC0` | 0 | unread | G10: not individually verified; exec 0x5CEB70 eval 0x5A25F0; engine apps/openfallout/mwscript/falloutvatscommands.cpp:145 |
| 0x10EC | SetGhost | `objectstate.cpp:346` | `0x5CFFB0` |  | `0x52A610` |  | 397 | confirmed | G6: Actor only, flag = arg > 0 (0x5D0013-0x5D0017), stored on the reference extra data and process flag 0x10000000 (0x8ACF10) |
| 0x10ED | GetIsGhost | `objectstate.cpp:351` | `0x5CFF90` | `0x5A2A60` | `0x52A5F0` | `0x512500` | 4 | confirmed | G6: process flag 0x10000000, else extra data (0x8ACE90) |
| 0x10EE | EquipItem | `equipment.cpp:575` | `0x5D0060` |  | `0x53CF40` |  | 293 | differs (open) | G6: args 2 (flag) and 3 (message flag) ignored by engine; exe shows a HUD message + sound for the player and passes the flag to the equip call |
| 0x10EF | UnequipItem | `equipment.cpp:579` | `0x5D0300` |  | `0x53D170` |  | 69 | differs (open) | G6: same extra args ignored as EquipItem (0x5D03A3, 0x5D042E) |
| 0x10F0 | SetClass | `switches.cpp:35` | `0x5D06A0` |  | `0x52A6B0` |  | 0 | missing feature | G7: exe sets the NPC base's class; engine ignores |
| 0x10F1 | SetUnconscious | `combatcommands.cpp:202` | `0x5D0760` |  | `0x534FE0` |  | 455 | confirmed | G4: nonzero: StopCombat(vfunc 0x434), life state 3; zero: only 3 -> 0 |
| 0x10F2 | GetUnconscious | `combatcommands.cpp:214` | `0x5D0900` | `0x59FEE0` | `0x52A760` | `0x514C10` | 207 | confirmed | G4: actor life state == 3; not actor -> 0 |
| 0x10F3 | SetRestrained | `combatcommands.cpp:217` | `0x5D0920` |  | `0x52A780` |  | 304 | confirmed | G4: nonzero: life state 5; zero: only 5 -> 0; no combat stop |
| 0x10F4 | GetRestrained | `combatcommands.cpp:222` | `0x5D09C0` | `0x59FF90` | `0x52A810` | `0x514CA0` | 14 | confirmed | G4: life state == 5 |
| 0x10F5 | ForceFlee | none | `0x5D09E0` |  | `0x52A830` |  | 8 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x10F6 | GetIsUsedItem | none | `0x5C7CA0` | `0x59F9B0` | `0x525A00` | `0x514B70` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x10F7 | GetIsUsedItemType | none | `0x5C7D00` | `0x59FA90` | `0x525A60` | `0x510710` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x10FE | GetIsPlayableRace | `actorstatus.cpp:604` | `0x5C79B0` | `0x59F540` | `0x525720` | `0x510490` | 0 | confirmed | G9: NPC_ base, race flag bit 0 (cache quirk noted) |
| 0x10FF | GetOffersServicesNow | `packagecommands.cpp:44` | `0x5D0C70` | `0x5A2AF0` | `0x52AA20` | `0x512570` | 162 | confirmed | G3: current package flag bit 0 (0x8840d0) |
| 0x1100 | GetGameSetting | `queries.cpp:86` | `0x5BE900` |  | `0x53EFA0` |  | 222 | confirmed | G7: int/float return value, string and unknown types give 0; b/u-prefixed numeric names give 0 in exe (OPEN) |
| 0x1101 | StopCombatAlarmOnActor | `combatcommands.cpp:159` | `0x5C1B00` |  | `0x523220` |  | 128 | confirmed | G4: core: everyone with the actor in their target list stops, and the actor stops; extra player-only branch OPEN |
| 0x1102 | GetUsedItemLevel | none | `0x5C7D60` | `0x59FB00` | `0x525AC0` | `0x510770` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1103 | GetUsedItemActivate | none | `0x5C7D80` | `0x59FB50` | `0x525AE0` | `0x5107C0` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1104 | SetWeather | `worldcommands.cpp:433` | `0x5B7590` |  | `0x531040` |  | 14 | confirmed | G8: sky+0x18 (climate weather) or sky+0x1c (override) then force change |
| 0x1105 | ForceTakeCover | `mwscript/falloutvatscommands.cpp:283` | `0x5D0BA0` |  | `0x52A970` |  | 0 | unread | G10: not individually verified; exec 0x5D0BA0; engine apps/openfallout/mwscript/falloutvatscommands.cpp:283 |
| 0x1106 | ModBarterGold | none | `0x5D0C90` |  | `0x52AA40` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1107 | SetBarterGold | none | `0x5D0D30` |  | `0x52AAE0` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1108 | GetBarterGold | none | `0x5D0E10` | `0x5A2BA0` | `0x52ABA0` | `0x512600` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1109 | IsTimePassing | `worldcommands.cpp:438` | `0x5D1190` | `0x5A2C70` | `0x52AE70` | `0x512690` | 5 | confirmed | G8: player+0x654 > 0 (hours left in a Wait/Sleep) |
| 0x110A | IsPleasant | `worldcommands.cpp` | `0x5C7370` | `0x59E700` | `0x525180` | `0x514880` | 0 | confirmed | G8: pleasant share (class bit 0x01) |
| 0x110B | IsCloudy | `worldcommands.cpp:427` | `0x5C7390` | `0x59E7F0` | `0x5251A0` | `0x514900` | 0 | confirmed | G8: cloudy share (class bit 0x02) |
| 0x110C | TrapUpdate | `worldcommands.cpp:662` | `0x5D4A40` |  | `0x52A5E0` |  | 2 | confirmed | G8: stub |
| 0x110D | SetQuestObject | `objectstate.cpp:354` | `0x5CD910` |  | `0x528F20` |  | 57 | confirmed | G6: base form flag 0x400 via form vfunc 0xCC (0x484860), arg > 0 |
| 0x110E | ForceActorValue | `actorvalues.cpp:341` | `0x5BE190` |  | `0x521F20` |  | 31 | differs (fixed in ba454b84ea) | whole number; Karma/XP refused; AI values left (0x880e51) |
| 0x110F | ModPCSkill | `actorstatus.cpp:624` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G9: exec 0x5D4A40 (empty) |
| 0x1110 | ModPCAttribute | `actorstatus.cpp:596` | `0x5D11B0` |  | `0x52AE90` |  | 0 | unread | G9: range 5..11 confirmed; the value it adds to (modified vs base) not read |
| 0x1111 | EnableFastTravel | `mapmarkers.cpp:178` | `0x5D13E0` |  | `0x52B030` |  | 94 | confirmed | G9: three args and defaults match exactly |
| 0x1112 | GetArmorRatingUpperBody | `equipment.cpp:618` | `0x5D15B0` | `0x5A2CE0` | `0x52B090` | `0x5126F0` | 0 | differs (open) | G6: exe returns 0 / 1 / 2 (no upper-body armor / armor class flags), not a rating |
| 0x1113 | GetParentRef | `spawncommands.cpp:303` | `0x5CE630` |  | `0x529AE0` |  | 4 | confirmed | G7: enable-parent extra (0x37) of the ref |
| 0x1114 | PlayBink | `worldcommands.cpp:482` | `0x5D15D0` |  | `0x52B0B0` |  | 64 | confirmed | G8: file + skip flag match; extra flags ignored by engine |
| 0x1115 | GetBaseActorValue | `actorvalues.cpp:300` | `0x5BE6E0` | `0x59C5D0` | `0x5221C0` | `0x50F020` | 24 | differs (fixed in ba454b84ea) | floor of the base (0x59c619) |
| 0x1116 | IsOwner | `objectstate.cpp:324` | `0x5B5760` | `0x5A2E20` | `0x51E5D0` | `0x515110` | 58 | confirmed | G6: pointer equality of the extra-data owner and the argument (0x5A2E54-0x5A2E5C), default player base |
| 0x1117 | SetOwnership | `objectstate.cpp:318` | `0x5B57E0` |  | `0x51E640` |  | 187 | confirmed | G6: owner extra data; player base form when no argument (0x5B5824-0x5B582F) |
| 0x1118 | IsCellOwner | `crime.cpp:1072` | `0x5D1760` | `0x5A2ED0` | `0x52B250` | `0x5151D0` | 0 | unread | G10: uses same owner helper family; not separately re-read |
| 0x1119 | SetCellOwnership | `objectstate.cpp:327` | `0x5D17F0` |  | `0x52B2E0` |  | 19 | confirmed | G6: cell owner set via 0x546BF0, default player base |
| 0x111A | IsHorseStolen | `actorstatus.cpp:618` | `0x5D1870` | `0x5A2A50` | `0x52B360` | `0x512350` | 0 | confirmed | G9: 0 |
| 0x111B | SetCellFullName | `spawncommands.cpp:340` | `0x5D1890` |  | `0x539C90` |  | 7 | missing feature | G7: exe writes the cell's name; engine stores an override that nothing reads for cells |
| 0x111C | SetActorFullName | `spawncommands.cpp:330` | `0x5D1920` |  | `0x539D20` |  | 36 | differs (open) | G7: exe renames non-actors only when their base is a TalkingActivator; engine renames any ref's base |
| 0x111D | IsLeftUp | `actorstatus.cpp:419` | `0x5CB750` | `0x5A0800` | `0x527D40` | `0x514E80` | 0 | differs (open) | G9: exe gives 1 when the spine node is not found; engine 0 |
| 0x111E | IsSneaking | `mwscript/falloutscripts.cpp:266` | `0x5D1A30` | `0x5A2F60` | `0x52B380` | `0x515270` | 87 | differs (open) | G5: exe = movement flag 0x400 set and 0x800 clear; engine uses key / forced flag |
| 0x111F | IsRunning | `actorstatus.cpp:396` | `0x5D1A50` | `0x5A3010` | `0x52B3A0` | `0x515350` | 0 | confirmed | G9: movement flags & 0x200 |
| 0x1120 | GetFriendHit | `combatcommands.cpp:293` | `0x5D1A70` | `0x5A30C0` | `0x52B3C0` | `0x515410` | 46 | confirmed | G4: count of live entries in the ExtraFriendHits list (life fFriendHitTimer 10); adder rules OPEN |
| 0x1121 | IsInCombat | `combatcommands.cpp:166` | `0x5D1A90` | `0x5A3180` | `0x52B3E0` | `0x5154E0` | 644 | confirmed | G4: actor flag +0x104 (has a combat target); player uses own byte +0xDF0 |
| 0x1122 | SetPackDuration | `worldcommands.cpp:606` | `0x5D1AB0` |  | `0x52B400` |  | 12 | confirmed | G8: process+0x378 = hundredths; time-up rule matches |
| 0x1123 | PlayMagicShaderVisuals | `switches.cpp:24` | `0x5D1B80` |  | `0x535100` |  | 447 | missing feature | G7: exe builds a shader effect on the ref (default player, duration default -1.0); engine ignores |
| 0x1124 | PlayMagicEffectVisuals | `switches.cpp:26` | `0x5D1DC0` |  | `0x5352D0` |  | 0 | missing feature | G7: exe applies a visual effect to the ref; engine ignores |
| 0x1125 | StopMagicShaderVisuals | `switches.cpp:25` | `0x5D2130` |  | `0x52B4B0` |  | 257 | missing feature | G7: exe removes shader effect (0x974A50); engine ignores |
| 0x1126 | StopMagicEffectVisuals | `switches.cpp:27` | `0x5D21E0` |  | `0x5355C0` |  | 0 | missing feature | G7: exe removes it; engine ignores |
| 0x1127 | ResetInterior | `spawncommands.cpp:288` | `0x5D24A0` |  | `0x52B620` |  | 4 | confirmed | G7: cell time-of-leaving set to -1 |
| 0x1128 | IsAnimPlaying | `animationcommands.cpp:92` | `0x5C14A0` |  | `0x532B80` |  | 539 | confirmed | G3: 8-slot / table lookup, result 0/1; semantics of "playing" = anim state word != 0 |
| 0x1129 | SetActorAlpha | `switches.cpp:23` | `0x5D23D0` |  | `0x52B560` |  | 186 | missing feature | G7: exe clamps alpha to 0..1 and sets it on the actor's process; engine ignores |
| 0x112A | EnableLinkedPathPoints | `worldcommands.cpp:653` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G8: stub |
| 0x112B | DisableLinkedPathPoints | `worldcommands.cpp:654` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G8: stub |
| 0x112C | IsInInterior | `queries.cpp:32` | `0x5D2500` | `0x5A3270` | `0x52B680` | `0x5155D0` | 99 | confirmed | G7: cell flag bit 0 of the ref's cell |
| 0x112D | ForceWeather | `presentation.cpp:99` | `0x5B7660` |  | `0x531100` |  | 13 | confirmed | G6: hold flag != 0 -> sky +0x1C override, else sky +0x18 (0x63D0E0) |
| 0x112E | ToggleActorsAI | `actorstatus.cpp:471` | `0x5BBE10` |  | `0x520B70` |  | 0 | confirmed | G9: +0xBC flipped |
| 0x112F | IsActorsAIOff | `actorstatus.cpp:476` | `0x5BBEC0` |  | `0x520BF0` |  | 0 | confirmed | G9: +0xBC == 0 |
| 0x1130 | IsWaterObject | `worldcommands.cpp:320` | `0x5D8640` | `0x5A45C0` | `0x52E460` | `0x5133F0` | 0 | differs (open) | G8: exe ignores the called-on reference and reads a global 'current object' |
| 0x1132 | IsActorUsingATorch | `actorstatus.cpp:619` | `0x5D1170` | `0x5A2C30` | `0x52AE50` | `0x512670` | 0 | confirmed | G9: 0 |
| 0x1133 | SetLevel | `playerprogress.cpp:393` | `0x5D0E30` |  | `0x52ABC0` |  | 6 | open (partly fixed in 44f4059049) | player: XP of the level below and nothing at the current level (0x8d5300) fixed; on anyone else the base form's level changes: missing feature |
| 0x1134 | ResetFallDamageTimer | `mwscript/falloutdamage.cpp:225` | `0x5D10A0` |  | `0x52ADB0` |  | 0 | unread | G10: not individually verified; exec 0x5D10A0; engine apps/openfallout/mwscript/falloutdamage.cpp:225 |
| 0x1135 | IsXBox | `switches.cpp:139` | `0x5D1110` | `0x5A37B0` | `0x52ADF0` | `0x512AA0` | 7 | differs (open) | G7: exe: 1 when an XInput pad is connected at slot 0; engine always 0 |
| 0x1136 | GetInWorldspace | `objectcommands.cpp:82` | `0x5C7600` | `0x59F0C0` | `0x525410` | `0x5101B0` | 695 | confirmed | G1: worldspace of the ref's cell == param |
| 0x1137 | ModPCMiscStat | `playerprogress.cpp:403` | `0x5D2520` |  | `0x52B6A0` |  | 52 | differs (fixed in 44f4059049) | no floor; nothing past 43 or for 0 (0x4d5e10); Fallout 3 has 26 (0x48C3AD), fixed in c954aaa2a4 |
| 0x1138 | GetPCMiscStat | `playerprogress.cpp` | `0x5D2590` | `0x5A3310` | `0x52B700` | `0x5127A0` | 17 | confirmed | G4: returns stat table value, no bounds check (engine 0 for unknown) |
| 0x1139 | IsActorEvil | `standing.cpp:425` | `0x5D25F0` | `0x5A3390` | `0x52B760` | `0x5127F0` | 0 | unread | G10: not individually verified; exec 0x5D25F0 eval 0x5A3390; engine components/falloutscript/standing.cpp:425 |
| 0x113A | IsActorAVictim | `crime.cpp:1081` | `0x5D2610` | `0x5A3460` | `0x52B780` | `0x512890` | 0 | unread | G10: not individually verified; exec 0x5D2610 eval 0x5A3460; engine components/falloutscript/crime.cpp:1081 |
| 0x113B | GetTotalPersuasionNumber | `standing.cpp:318` | `0x5CFD70` | `0x5A2A50` | `0x52A430` | `0x512350` | 0 | unread | G10: not individually verified; exec 0x5CFD70 eval 0x5A2A50; engine components/falloutscript/standing.cpp:318 |
| 0x113C | SetScale | `placementcommands.cpp:132` | `0x5C1B80` |  | `0x532D80` |  | 26 | differs (fixed in 46e28a50d7) | two decimals then 0.01..10 (0x5674f4) |
| 0x113D | ModScale | `worldcommands.cpp:372` | `0x5C1C40` |  | `0x5232C0` |  | 0 | differs (open) | G8: exe adds to the effective scale (base height included) for NPCs/creatures |
| 0x113E | GetIdleDoneOnce | `actorstatus.cpp:440` | `0x5D2630` | `0x5A3570` | `0x52B7A0` | `0x512950` | 0 | confirmed | G9: process vfunc 0x60 = byte [process+0xE0] (High) |
| 0x113F | KillAllActors | `mwscript/falloutdamage.cpp:244` | `0x5BE4F0` |  | `0x531A10` |  | 0 | unread | G10: not individually verified; exec 0x5BE4F0; engine apps/openfallout/mwscript/falloutdamage.cpp:244 |
| 0x1140 | GetNoRumors | none | `0x5D2650` | `0x5A35F0` | `0x52B7C0` | `0x5129A0` | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1141 | SetNoRumors | none | `0x5D26B0` |  | `0x52B810` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1142 | Dispel | `magic.cpp:758` | `0x5C20E0` |  | `0x5234A0` |  | 99 | differs (open) | G7: exe aborts the script when the dispelled item has a script effect running this script; engine never aborts; exe leaves result untouched |
| 0x1143 | WhichServiceMenu | `worldcommands.cpp:508` | `0x5D27A0` | `0x5A3650` | `0x52B8C0` | `0x5129E0` | 1 | confirmed | G8: always -1 |
| 0x1144 | TriggerHitShader | none | `0x5D2800` |  | `0x52B910` |  | 7 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x1146 | Reset3DState | `worldcommands.cpp:393` | `0x5D3AE0` |  | `0x52BB00` |  | 12 | missing feature | G8: engine has no implementation (no-op default) |
| 0x1147 | IsRidingHorse | `actorstatus.cpp:615` | `0x5D28B0` | `0x5A3670` | `0x52B9A0` | `0x512A00` | 0 | confirmed | G9: 0 |
| 0x1148 | DispelAllSpells | `magic.cpp:763` | `0x5C2190` |  | `0x523550` |  | 11 | confirmed | G7: types 0,2,3,7,8 ended; enchantment branch OPEN |
| 0x114A | AddAchievement | `presentation.cpp:135` | `0x5D3B20` |  | `0x52BB30` |  | 319 | missing feature | G6: engine only logs; exe calls 0xAF22D0/0xAF2420 unless byte 0x11D8CE4 is set |
| 0x114B | DuplicateAllItems | `actors.cpp:644` | `0x5B5500` |  | `0x51E4A0` |  | 0 | differs (open) | G12: copies all items including equipped and quest ones; scriptable forms are cloned; extra type 0xD dropped (0x4CD9C0) |
| 0x114C | IsInDangerousWater | `worldcommands.cpp:291` | `0x5D2970` | `0x5A36B0` | `0x52BA40` | `0x512A20` | 0 | differs (open) | G8: engine tests depth under water; exe tests actor+0x14C and a water lookup with remap/default |
| 0x114D | EssentialDeathReload | `mwscript/falloutvatscommands.cpp:292` | `0x5B4550` |  | `0x51E190` |  | 0 | unread | G10: not individually verified; exec 0x5B4550; engine apps/openfallout/mwscript/falloutvatscommands.cpp:292 |
| 0x114E | SetShowQuestItems | `quests.cpp:481` | `0x5C6AD0` |  | `0x5249B0` |  | 0 | confirmed | G1: player byte +0x240 = (int arg > 0) |
| 0x114F | DuplicateNPCStats | none | `0x5C6C80` |  | `0x524B00` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1150 | ResetHealth | `actorvalues.cpp:399` | `0x5C6B60` |  | `0x524A10` |  | 94 | differs (fixed in ba454b84ea) | also restores 0x19-0x1F by 999 (0x5c6b60) |
| 0x1151 | SetIgnoreFriendlyHits | `combatcommands.cpp:301` | `0x5D3D50` |  | `0x52BB90` |  | 132 | differs (fixed in 44f4059049) | -1 when left out changes nothing (0x5d3d8e) |
| 0x1152 | GetIgnoreFriendlyHits | `combatcommands.cpp:305` | `0x5D3DC0` | `0x5A3760` | `0x52BC00` | `0x512A80` | 1 | confirmed | G4: form flag 0x100000 |
| 0x1153 | IsPlayersLastRiddenHorse | `actorstatus.cpp:617` | `0x5D2910` | `0x5A2A50` | `0x52B9F0` | `0x512350` | 0 | confirmed | G9: 0 |
| 0x1154 | SetActorRefraction | `switches.cpp:28` | `0x5D3F10` |  | `0x52BD20` |  | 0 | missing feature | G7: exe sets refraction on the actor's process; engine ignores |
| 0x1155 | SetItemValue | `spawncommands.cpp:319` | `0x5D3E30` |  | `0x52BC60` |  | 8 | confirmed | G7: sets the value on the base form |
| 0x1156 | SetRigidBodyMass | `worldcommands.cpp:378` | `0x5D3B90` |  | `0x539DF0` |  | 0 | missing feature | G8: engine has no implementation (no-op default) |
| 0x1157 | ShowViewerStrings | `worldcommands.cpp:546` | `0x5BADE0` |  | `0x53B5E0` |  | 0 | missing feature | G8: debug command; engine logs once and does nothing |
| 0x1158 | ReleaseWeatherOverride | `presentation.cpp:104` | `0x5B76D0` |  | `0x531170` |  | 11 | confirmed | G6: clears sky +0x1C only (0x81BC50) |
| 0x1159 | SetAllReachable | `actorstatus.cpp:514` | `0x5BC150` |  | `0x51F410` |  | 2 | confirmed | G9: parses its arg, does nothing |
| 0x115A | SetAllVisible | `worldcommands.cpp:398` | `0x5BC1A0` |  | `0x520DF0` |  | 5 | confirmed | G8: global byte 0x11DF678 = arg != 0 |
| 0x115B | SetNoAvoidance | `actorstatus.cpp:509` | `0x5BC200` |  | `0x520E40` |  | 3 | confirmed | G9: global byte 0x12682F8 |
| 0x115C | SendTrespassAlarm | `crime.cpp:1027` | `0x5D47E0` |  | `0x52C2D0` |  | 6 | unread | G10: not individually verified; exec 0x5D47E0; engine components/falloutscript/crime.cpp:1027 |
| 0x115D | SetSceneIsComplex | none | `0x5D49C0` |  | `0x52C470` |  | 2 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x115E | Autosave | `mwscript/falloutscripts.cpp:405` | `0x5C5560` |  | `0x524230` |  | 82 | differs (open) | G5: gated by bAllowScriptedAutosave; only sets a request flag |
| 0x115F | StartMasterFileSeekData | `worldcommands.cpp:656` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G8: stub |
| 0x1160 | DumpMasterFileSeekData | `worldcommands.cpp:655` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G8: stub |
| 0x1161 | IsActor | `actorstatus.cpp:546` | `0x5D4AA0` | `0x5A39D0` | `0x52C520` | `0x512C40` | 8 | confirmed | G9: vfunc 0x100 |
| 0x1162 | IsEssential | `combatcommands.cpp:241` | `0x5D4A50` | `0x5A3980` | `0x52C4D0` | `0x512C00` | 8 | differs (fixed in 44f4059049) | companion rule or base flag or reference bit; Fallout 3 base flag only (0x6F4A10): the companion rule is NV-only in the host and FO3 has no reference bit command |
| 0x1163 | PreloadMagicEffect | `switches.cpp:29` | `0x5D22D0` |  | `0x5356C0` |  | 1 | missing feature | G7: exe preloads effect art; no game-state effect |
| 0x1164 | ShowDialogSubtitles | `worldcommands.cpp:503` | `0x5B5D40` |  | `0x51E9D0` |  | 0 | missing feature | G8: state kept, never read by the engine |
| 0x1166 | IsPlayerMovingIntoNewSpace | `queries.cpp:83` | `0x5D4AF0` | `0x5A3A00` | `0x52C570` | `0x512C70` | 31 | confirmed | G7: result = byte player+0x20C; writers not re-read |
| 0x1169 | GetTimeDead | `mwscript/falloutdamage.cpp:192` | `0x5D4B40` | `0x5A3A30` | `0x52C5C0` | `0x512C90` | 0 | unread | G10: not individually verified; exec 0x5D4B40 eval 0x5A3A30; engine apps/openfallout/mwscript/falloutdamage.cpp:192 |
| 0x116A | GetPlayerHasLastRiddenHorse | `actorstatus.cpp:616` | `0x5D1870` | `0x5A2A50` | `0x52B360` | `0x512350` | 0 | confirmed | G9: 0 |
| 0x116B | GetLinkedRef | `objectcommands.cpp:89` | `0x5CE6B0` |  | `0x529B50` |  | 893 | confirmed | G1: ExtraLinkedRef id, no keyword in NV |
| 0x116C | DamageObject | `destruction.cpp:392` | `0x5D4B90` |  | `0x536AA0` |  | 201 | confirmed | G10: engine mirrors exe (exec 0x5D4B90) |
| 0x116D | IsChild | `actortraits.cpp:53` | `0x5C7C70` | `0x59F940` | `0x5259E0` | `0x5106B0` | 249 | differs (open) | G12: race flag 4, OR 'child' in a race body-model path (3 per sex), OR with 3D an unscaled box height < 110.0 (0x8853A0, 0x567400, 0x8D4121); the engine reads only the race flag |
| 0x116F | GetLastPlayerAction | `worldcommands.cpp` | `0x5D4C40` | `0x5A3AF0` | `0x52C630` | `0x512D10` | 1 | missing feature | G8: no producer of player actions (see IsPlayerActionActive) |
| 0x1170 | IsPlayerActionActive | `worldcommands.cpp:476` | `0x5D4C60` | `0x5A3B20` | `0x52C650` | `0x512D40` | 3 | missing feature | G8: list exists but the game never raises actions |
| 0x1171 | SetTalkingActivatorActor | `mwscript/falloutscripts.cpp:487` | `0x5D4CC0` |  | `0x52C6B0` |  | 42 | differs (open) | G5: stored on the base form (type 0x16 only); engine per reference, no type check |
| 0x1172 | IsTalkingActivatorActor | `mwscript/falloutscripts.cpp:502` | `0x5D4D30` | `0x5A3B90` | `0x52C710` | `0x512DA0` | 0 | differs (open) | G5: compares the base form's speaker (+0x90), type 0x16 only |
| 0x1173 | ShowBarterMenu | `mwscript/falloutscripts.cpp:327` | `0x5CEEB0` |  | `0x52A230` |  | 358 | differs (open) | G5: exe resolves talking-activator thisObj to its speaker; engine does not (falloutscripts.cpp only) |
| 0x1174 | IsInList | `formlists.cpp:61` | `0x5C7C10` | `0x59F890` | `0x525980` | `0x514AF0` | 183 | confirmed | G7: same function for exec and eval; exe prefers extra 0x2E over base form (OPEN) |
| 0x1176 | AddPerk | `playerprogress.cpp:366` | `0x5D4D90` |  | `0x536B30` |  | 248 | open (partly fixed in 496d0a527d) | player only (0x8D05E0 stub) and capped at the ranks (0x5D4E3E) fixed; the companion list (flag) is a missing feature |
| 0x1177 | RewardXP | `playerprogress.cpp:356` | `0x5D5140` |  | `0x52C940` |  | 1469 | confirmed | G4: XP actor value 0x18 += amount, capped at XP of iMaxCharacterLevel; no-op at max level (0x8D5100). Negative XP floor OPEN |
| 0x1178 | ShowHackingMiniGame | `worldcommands.cpp:533` | `0x5CFCD0` |  | `0x52A3B0` |  | 0 | differs (open) | G8: exe opens the Hacking menu (mode 2); engine opens the terminal screen |
| 0x1179 | ShowSurgeryMenu | `worldcommands.cpp:661` | `0x5D4A40` |  | `0x52A5E0` |  | 0 | confirmed | G8: stub |
| 0x117A | ShowRepairMenu | `mwscript/falloutscripts.cpp:324` | `0x5D5200` |  | `0x52CA00` |  | 77 | confirmed | G5: actor only, 0x704690(thisObj); engine also refuses the player (OPEN) |
| 0x117C | AddNote | `playerprogress.cpp:380` | `0x5D5230` |  | `0x52CA30` |  | 581 | differs (open) | G4: exe also shows HUD text sComputersAddedNote + sound UIItemGenericUp, even on a note already held; engine only inserts (C notice + H) |
| 0x117D | RemoveNote | `playerprogress.cpp:384` | `0x5D52A0` |  | `0x536C10` |  | 172 | confirmed | G4: removes note from player list, no message |
| 0x117E | GetHasNote | `playerprogress.cpp:409` | `0x5D5330` | `0x5A3BF0` | `0x52CAA0` | `0x512DE0` | 689 | confirmed | G4: player note list contains note: 1 else 0 (0x966C10) |
| 0x117F | AddToFaction | `actors.cpp:665` | `0x5D5390` |  | `0x52CB00` |  | 746 | differs (fixed in a572ae4dbb) | the rank is a signed byte |
| 0x1180 | RemoveFromFaction | `actors.cpp:671` | `0x5D5420` |  | `0x52CB90` |  | 970 | confirmed | G2: writes a rank -1 marker in the extra data (0x436E10) |
| 0x1181 | DamageActorValue | `actorvalues.cpp` | `0x5BDF20` |  | `0x521CE0` |  | 250 | open (partly fixed in 690bdd7b66) | flag-0x200 values (rads, needs) rise with damage, mode 1 of 0x937810 (0x92CF88), fixed; open: the child health shortcut (vfunc 0x1A0, 0x5BDFAF), 0x898650 teammate/ally rules, the AV flag 0x20 floor (0x66EEA0), and the Fatigue floor fMinFatigue -30 (0x8811F6-0x881243; knockdown, reported to #290) |
| 0x1182 | RestoreActorValue | `actorvalues.cpp:377` | `0x5BE080` |  | `0x521E30` |  | 524 | differs (fixed in 690bdd7b66) | a value that grows with damage loses a positive amount down to none, a negative amount does nothing (0x88B740) |
| 0x1183 | TriggerHUDShudder | `worldcommands.cpp:587` | `0x5BB770` |  | `0x5207E0` |  | 0 | missing feature | G8: state kept, not drawn |
| 0x1184 | SetDisposition | `standing.cpp:291` | `0x5D54A0` |  | `0x52CC00` |  | 2 | unread | G10: not re-read |
| 0x1185 | ShowComputersInterface | `worldcommands.cpp:528` | `0x5CFD20` |  | `0x52A3F0` |  | 0 | differs (open) | G8: null/non-terminal ref still opens the computer menu in the exe |
| 0x1186 | SetGlobalTimeMultiplier | `worldcommands.cpp:440` | `0x5D5560` |  | `0x52CCB0` |  | 7 | differs (open) | G8: second argument and no-clamp ignored by engine |
| 0x1187 | GetHitLocation | `combatcommands.cpp:274` | `0x5D5630` | `0x5A3C30` | `0x52CD30` | `0x512E10` | 96 | confirmed | G4: -1 default; limb = hit data +0x10 from process vfunc 0x770 |
| 0x1188 | IsPC1stPerson | `worldcommands.cpp:475` | `0x5D56D0` | `0x5A3D00` | `0x52CDD0` | `0x512EC0` | 5 | confirmed | G8: 1 when player byte +0x64A is 0 |
| 0x1189 | PurgeCellBuffers | `spawncommands.cpp:295` | `0x5B6CD0` |  | `0x51ED30` |  | 32 | confirmed | G7: exe frees cell buffers (no game rule); engine no-op is equivalent |
| 0x118A | PushActorAway | `mwscript/falloutdamage.cpp:228` | `0x5D6B60` |  | `0x52D040` |  | 73 | unread | G10: not individually verified; exec 0x5D6B60; engine apps/openfallout/mwscript/falloutdamage.cpp:228 |
| 0x118B | SetActorsAI | `actorstatus.cpp:466` | `0x5D6A60` |  | `0x52CF70` |  | 33 | confirmed | G9: byte +0xBC = (arg != 0) |
| 0x118C | ClearOwnership | `crime.cpp:1088` | `0x5D6D10` |  | `0x52D140` |  | 34 | unread | G10: not individually verified; exec 0x5D6D10; engine components/falloutscript/crime.cpp:1088 |
| 0x118D | GetCauseofDeath | `dismember.cpp:469` | `0x5BE740` | `0x5A3D30` | `0x522220` | `0x512EE0` | 2 | unread | G10: not individually verified; exec 0x5BE740 eval 0x5A3D30; engine components/falloutscript/dismember.cpp:469 |
| 0x118E | IsLimbGone | `dismember.cpp:464` | `0x5BE760` | `0x5A3DB0` | `0x522240` | `0x512F50` | 67 | differs (open) | G10: eval 0x5A3DB0 limb index range check differs; engine dismember.cpp:460-490 accepts a wider range. Mask word at ExtraDismemberedLimbs +0xC. |
| 0x118F | IsWeaponInList | `mwscript/falloutdamage.cpp:166` | `0x5CB690` | `0x5A05E0` | `0x527CA0` | `0x514D30` | 23 | differs (fixed in cc8ce5e99f) | the actor's weapon, else the fists (0x5A0608; 0x5A0654; 0x11CA278); Fallout 3 has no fists fallback (0x514D6D-0x514D7A), fixed in c954aaa2a4 |
| 0x1190 | PlayIdle | `animationcommands.cpp:107` | `0x5CB2D0` |  | `0x534C40` |  | 423 | differs (open) | G12: an actor with a process only; skipped while another idle plays; nothing when it is the same idle (0x5CB2D0) |
| 0x1191 | ApplyImageSpaceModifier | `presentation.cpp:108` | `0x5B76F0` |  | `0x51EF90` |  | 520 | differs (open) | G6: optional float strength (default 1.0, stored at instance +0xC) is ignored by engine; new instance each call |
| 0x1192 | RemoveImageSpaceModifier | `presentation.cpp:113` | `0x5B7760` |  | `0x51F000` |  | 115 | confirmed | G6: removes active instances of that modifier; second arg unused (0x529C90) |
| 0x1193 | HasFriendDisposition | `standing.cpp:300` | `0x5BE850` | `0x5A3E90` | `0x5222C0` | `0x513000` | 8 | unread | G10: uses same disposition path (0x87fd90); not separately re-read |
| 0x1195 | FriendDispositionBoost | `standing.cpp:306` | `0x5BE870` |  | `0x5222E0` |  | 0 | unread | G10: same ModDisposition path (0x87fb40) likely; not re-read |
| 0x1196 | SetCellImageSpace | `switches.cpp:17` | `0x5B77C0` |  | `0x51F060` |  | 16 | missing feature | G7: exe writes the cell's image-space extra; engine ignores |
| 0x1197 | ShowChargenMenu | `chargen.cpp:745` | `0x5D7150` |  | `0x52D160` |  | 0 | unread | G10: not individually verified; exec 0x5D7150; engine components/falloutscript/chargen.cpp:745 |
| 0x1198 | GetVATSValue | `mwscript/falloutvatscommands.cpp:115` | `0x594DC0` | `0x594E40` | `0x50E9A0` | `0x50E650` | 7 | confirmed | G10: engine mirrors exe (exec 0x594DC0, eval 0x594E40) |
| 0x1199 | IsKiller | `combatcommands.cpp:287` | `0x5D74E0` | `0x5A3F00` | `0x52D4E0` | `0x513050` | 111 | confirmed | G4: eval: this is actor, dead(0) state set, param == [this+0xC0]; null-param corner OPEN |
| 0x119A | IsKillerObject | `mwscript/falloutdamage.cpp:201` | `0x5D7540` | `0x5A3FA0` | `0x52D540` | `0x515680` | 0 | unread | G10: not individually verified; exec 0x5D7540 eval 0x5A3FA0; engine apps/openfallout/mwscript/falloutdamage.cpp:201 |
| 0x119B | GetFactionCombatReaction | `combatcommands.cpp:265` | `0x5D75A0` | `0x5A4090` | `0x52D5A0` | `0x5130D0` | 2 | confirmed | G4: first faction's relation entry for the second, 0 if none; values 0-3 |
| 0x119C | UseWeapon | `packagecommands.cpp:51` | `0x5D7A30` |  | `0x52D950` |  | 62 | unread | G12: arguments confirmed (type 0x2C package via vfunc 0x2F4, weapon 0 allowed); the package run 0x8BBF40 unread |
| 0x119D | EvaluateSpellConditions | `magic.cpp:768` | `0x5D7B50` |  | `0x52DA50` |  | 0 | unread | G7: exe re-evaluates conditions of flagged effects (0x8255A0); selection test not identified |
| 0x119E | ToggleMotionBlur | none | `0x5B9FA0` |  | `0x51FF10` |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x119F | Exists | `spawncommands.cpp:201` | `0x5D7B80` | `0x5A4210` | `0x52DA70` | `0x513200` | 143 | confirmed | G7: 1 when thisObj non-null and not equal to the argument |
| 0x11A0 | GetGroupMemberCount | `actorstatus.cpp:528` | `0x5D7BE0` | `0x5A4240` | `0x52DAD0` | `0x515720` | 146 | unread | G9: exe reads stored count [group+0x10]; engine recomputes the group |
| 0x11A1 | GetGroupTargetCount | `actorstatus.cpp:531` | `0x5D7C00` | `0x5A42B0` | `0x52DAF0` | `0x515770` | 6 | unread | G9: exe reads [group+0x20]; engine recomputes |
| 0x11A2 | SetObjectiveCompleted | `quests.cpp:458` | `0x5D7C20` |  | `0x52DB10` |  | 3218 | differs (fixed in a572ae4dbb) | ignores an objective the quest lacks and a quest that is over |
| 0x11A3 | SetObjectiveDisplayed | `quests.cpp:454` | `0x5D7D30` |  | `0x52DC00` |  | 4303 | differs (fixed in a572ae4dbb) | ignores an objective the quest lacks and a quest that is over |
| 0x11A4 | GetObjectiveCompleted | `quests.cpp:469` | `0x5D7E30` | `0x5A5D30` | `0x52DCE0` |  | 2580 | differs (open) | G1: completed = state > 1 (consequence of the state model) |
| 0x11A5 | GetObjectiveDisplayed | `quests.cpp:466` | `0x5D7EF0` | `0x5A5DE0` | `0x52DD90` |  | 2136 | differs (open) | G1: displayed = state & 1 (same cause) |
| 0x11A6 | SetImageSpace | `worldcommands.cpp:454` | `0x5B7820` |  | `0x51F0C0` |  | 0 | missing feature | G8: only a form id stored |
| 0x11A7 | PipboyRadio | `mwscript/falloutscripts.cpp:438` | `0x5D7FB0` |  | `0x52DE40` |  | 7 | confirmed | G5: "1"/enable/on, "0"/disable/off, tune; strings read |
| 0x11A8 | RemovePerk | `playerprogress.cpp:371` | `0x5D4F00` |  | `0x52C770` |  | 378 | open (partly fixed in 496d0a527d) | player only fixed; the companion list is a missing feature |
| 0x11A9 | DisableAllActors | `actorstatus.cpp:481` | `0x5C47E0` |  | `0x533840` |  | 0 | unread | G9: exe loops process list 3; whether the player is in it not read |
| 0x11AA | GetIsFormType | `worldcommands.cpp:306` | `0x5C4940` |  | `0x523F30` |  | 0 | differs (open) | G8: exe compares the signature case-sensitively |
| 0x11AB | GetIsVoiceType | `actortraits.cpp:38` | `0x5C4A10` | `0x59F450` | `0x524040` | `0x5103F0` | 18664 | open (partly fixed in 92a89051c1) | no guard for a 0 argument fixed; the exe's one-entry voice cache (0x11CAB18) is not copied |
| 0x11AC | GetPlantedExplosive | `mwscript/falloutmines.cpp:400` | `0x5C9720` | `0x5A4340` | `0x526740` | `0x513230` | 0 | unread | G10: not individually verified; exec 0x5C9720 eval 0x5A4340; engine apps/openfallout/mwscript/falloutmines.cpp:400 |
| 0x11AD | CompleteAllObjectives | `quests.cpp:462` | `0x5C9740` |  | `0x526760` |  | 170 | differs (fixed in a572ae4dbb) | the record's objectives only |
| 0x11AE | IsActorTalkingThroughActivator | `queries.cpp:64` | `0x5D8300` | `0x5A43B0` | `0x52E150` | `0x513280` | 136 | unread | G7: exe walks a global activator list; the field compared (base+0x90) not identified |
| 0x11AF | GetHealthPercentage | `actorvalues.cpp:390` | `0x5BE6C0` | `0x59C7E0` | `0x5221A0` | `0x50F190` | 333 | differs (fixed in ba454b84ea) | current health over floor(base); 1 when that is 0 (0x893590) |
| 0x11B0 | SetAudioMultithreading | `worldcommands.cpp:667` | `0x5D8320` |  | `0x52E170` |  | 0 | confirmed | G8: platform plumbing (audio threading) |
| 0x11B1 | GetIsObjectType | `worldcommands.cpp:297` | `0x5D85A0` | `0x5A4410` | `0x52E3C0` | `0x5132C0` | 1 | confirmed | G8: base form type == param |
| 0x11B2 | ShowChargenMenuParams | `chargen.cpp:746` | `0x5D7150` |  | `0x52D160` |  | 0 | unread | G10: not individually verified; exec 0x5D7150; engine components/falloutscript/chargen.cpp:746 |
| 0x11B3 | GetDialogueEmotion | `dialogue.cpp:659` | `0x5D8600` | `0x5A4480` | `0x52E420` | `0x513310` | 0 | differs (open) | G9: exe reads actor field +0x1A4 (and -1 branch); engine reads last dialogue line |
| 0x11B4 | GetDialogueEmotionValue | `dialogue.cpp:663` | `0x5D8620` | `0x5A4540` | `0x52E440` | `0x513390` | 0 | differs (open) | G9: exe reads actor field +0x1A8; engine reads last dialogue line |
| 0x11B5 | ExitGame | `worldcommands.cpp:462` | `0x5D8B60` |  | `0x52E540` |  | 17 | confirmed | G8: PlayCredits global 1 or 2, then main menu |
| 0x11B6 | GetIsCreatureType | `actortraits.cpp:61` | `0x5C78F0` | `0x59F300` | `0x525660` | `0x510330` | 73 | confirmed | G2: base type 0x2B, `movsx byte [base+0x12C]` compared with the integer argument |
| 0x11B7 | SetMerchantContainer | `mwscript/falloutscripts.cpp:367` | `0x5D83D0` |  | `0x52E1F0` |  | 15 | confirmed | G5: 0x56a9b0(thisObj, container) with no checks in the exec; body not read |
| 0x11B8 | RemoveMerchantContainer | `mwscript/falloutscripts.cpp:371` | `0x5D83B0` |  | `0x52E1E0` |  | 0 | confirmed | G5: 0x56a9b0(thisObj, 0) |
| 0x11B9 | ShowWarning | `messagecommands.cpp:65` | `0x5D8BF0` |  | `0x53D430` |  | 112 | confirmed | G5: formats only; false if format fails (0x5b4960) |
| 0x11BA | EnterTrigger | `mwscript/falloutscripts.cpp:278` | `0x5D8CF0` |  | `0x52E560` |  | 160 | confirmed | G5: depth limit 5 on re-entry not modelled; 0x565870 body not read |
| 0x11BB | MarkForDelete | `objectcommands.cpp:56` | `0x5D8E20` |  | `0x539E80` |  | 711 | differs (open) | G1: exe sets deleted flag 0x20 + queue, not the disabled flag |
| 0x11BC | AddItemHealthPercent | `equipment.cpp:585` | `0x5D8E80` |  | `0x537EF0` |  | 286 | differs (open) | G6: exe expands leveled items (type 0x34) and form lists (0x55); shows a HUD line for the player unless 4th arg == 1; engine does neither |
| 0x11BD | PlaceAtMeHealthPercent | `spawncommands.cpp:188` | `0x5D90A0` |  | `0x539ED0` |  | 0 | missing feature | G7: exe passes the health fraction (default 1.0) to the placer; engine drops it |
| 0x11BE | GetInZone | `queries.cpp:60` | `0x5B4B80` | `0x59C010` | `0x51E350` | `0x50EBE0` | 54 | confirmed | G7: cell zone, else the cell's worldspace zone |
| 0x11BF | DisableNavMesh | `worldcommands.cpp:412` | `0x5BD240` |  | `0x521370` |  | 16 | missing feature | G8: hex id state recorded, nothing reads it |
| 0x11C0 | EnableNavMesh | `worldcommands.cpp:407` | `0x5BD300` |  | `0x521460` |  | 16 | missing feature | G8: same as DisableNavMesh (ENABLE list 0x6C1130) |
| 0x11C1 | HasPerk | `playerprogress.cpp:377` | `0x5D4FA0` | `0x5A4630` | `0x52C7E0` | `0x513450` | 479 | open (partly fixed in 496d0a527d) | player only and rank != 0 (0x5A4630) fixed; the companion list is a missing feature |
| 0x11C2 | GetFactionRelation | `standing.cpp:320` | `0x5D9270` | `0x5A46D0` | `0x52E770` | `0x5134C0` | 25 | differs (open) | G10: exe eval 0x5A46D0 uses faction list entries {form, reaction +4, relation +8}; engine combatcommands.cpp relationOfActors adds a same-faction Ally rule and early Enemy return not in exe. Fix: remove the extras, read relation +8 only. |
| 0x11C3 | IsLastIdlePlayed | `actorstatus.cpp:445` | `0x5D92E0` | `0x5A4780` | `0x52E7E0` | `0x513570` | 0 | confirmed | G9: process+0x10C == arg form |
| 0x11C4 | SetNPCRadio | `mwscript/falloutscripts.cpp:467` | `0x5D8100` |  | `0x52DF90` |  | 12 | differs (open) | G5: exe: value 1 = on, 0 = off, others nothing; returns false without actor/station |
| 0x11C5 | SetPlayerTeammate | `objectstate.cpp:360` | `0x5D9370` |  | `0x52E860` |  | 343 | differs (fixed in 4819ddb38d) | flag != 0 (0x5D93D3) |
| 0x11C6 | GetPlayerTeammate | `objectstate.cpp:365` | `0x5D93F0` | `0x5A4820` | `0x52E8D0` | `0x5135E0` | 40 | confirmed | G6: actor byte +0x18D (0x566950) |
| 0x11C7 | GetPlayerTeammateCount | `actorstatus.cpp:534` | `0x5D9410` | `0x5A48A0` | `0x52E8F0` | `0x513650` | 2 | unread | G9: exe reads [player+0xD68]; writer not read |
| 0x11C8 | OpenTeammateContainer | `mwscript/falloutscripts.cpp:332` | `0x5D9430` |  | `0x52E910` |  | 45 | differs (open) | G5: opens only if actor teammate flag (+0x18D) or the int argument is non-zero |
| 0x11C9 | ClearFactionPlayerEnemyFlag | `crime.cpp:1035` | `0x5D9500` |  | `0x52E9D0` |  | 6 | unread | G10: not individually verified; exec 0x5D9500; engine components/falloutscript/crime.cpp:1035 |
| 0x11CA | ClearActorsFactionsPlayerEnemyFlag | `crime.cpp:1040` | `0x5D9550` |  | `0x52EA20` |  | 2 | unread | G10: not individually verified; exec 0x5D9550; engine components/falloutscript/crime.cpp:1040 |
| 0x11CB | GetActorCrimePlayerEnemy | `crime.cpp:1051` | `0x5D9590` | `0x5A4930` | `0x52EA50` | `0x5157C0` | 0 | unread | G10: not individually verified; exec 0x5D9590 eval 0x5A4930; engine components/falloutscript/crime.cpp:1051 |
| 0x11CC | GetActorFactionPlayerEnemy | `crime.cpp:1050` | `0x5D95B0` | `0x5A49F0` | `0x52EA70` | `0x5136B0` | 6 | unread | G10: not individually verified; exec 0x5D95B0 eval 0x5A49F0; engine components/falloutscript/crime.cpp:1050 |
| 0x11CD | SetPlayerTagSkill | `chargen.cpp:760` | `0x5D95D0` |  | `0x52EA90` |  | 74 | differs (open) | G10: exec 0x5D95D0 slot rules (tag slots +0x44..+0x50) differ from engine chargen.cpp:498 setTagSlot (slotLimit 16). Fix: copy the exe's slot choice. |
| 0x11CE | IsPlayerTagSkill | `chargen.cpp:763` | `0x5D9670` | `0x5A5E90` | `0x52EB10` |  | 23 | unread | G10: not individually verified; exec 0x5D9670 eval 0x5A5E90; engine components/falloutscript/chargen.cpp:763 |
| 0x11CF | GetPlayerGrabbedRef | `mwscript/falloutvatscommands.cpp:279` | `0x5D9730` |  | `0x52EBC0` |  | 0 | unread | G10: not individually verified; exec 0x5D9730; engine apps/openfallout/mwscript/falloutvatscommands.cpp:279 |
| 0x11D0 | IsPlayerGrabbedRef | `mwscript/falloutvatscommands.cpp:278` | `0x5D97B0` | `0x5A4C20` | `0x52EC30` | `0x513840` | 4 | unread | G10: not individually verified; exec 0x5D97B0 eval 0x5A4C20; engine apps/openfallout/mwscript/falloutvatscommands.cpp:278 |
| 0x11D1 | PlaceLeveledActorAtMe | `spawncommands.cpp:176` | `0x5D9810` |  | `0x52EC90` |  | 354 | open | G7 says a leveled-list base places nothing (vfunc 0xF8 at 0x5D98A7); that does not fit the vanilla uses: needs a re-read |
| 0x11D3 | ShowLockpickMenu | `worldcommands.cpp:538` | `0x5D7430` |  | `0x52D440` |  | 0 | missing feature | G8: exe opens the lock-pick menu on lock level (arg-1) with no reference; engine does nothing |
| 0x11D4 | GetBroadcastState | `mwscript/falloutscripts.cpp:428` | `0x5D81B0` |  | `0x52E030` |  | 6 | confirmed | G5: by base form; 0 when radio is disabled (0x11dd436) |
| 0x11D5 | SetBroadcastState | `mwscript/falloutscripts.cpp:424` | `0x5D8220` |  | `0x52E080` |  | 72 | unread | G5: station found by BASE form of thisObj; engine keys by reference |
| 0x11D6 | StartRadioConversation | `mwscript/falloutscripts.cpp:460` | `0x5D82A0` |  | `0x52E0F0` |  | 26 | unread | G5: calls 0x835be0(station, topic); body not read |
| 0x11D7 | GetDestructionStage | `destruction.cpp:398` | `0x5D9AA0` | `0x5A4C60` | `0x52EE90` | `0x513870` | 103 | confirmed | G10: engine mirrors exe (exec 0x5D9AA0, eval 0x5A4C60) |
| 0x11D8 | ClearDestruction | `destruction.cpp:401` | `0x5DA260` |  | `0x52F0F0` |  | 3 | confirmed | G10: engine mirrors exe (exec 0x5DA260) |
| 0x11D9 | CastImmediateOnSelf | `magic.cpp:750` | `0x5C1FE0` |  | `0x5233D0` |  | 274 | confirmed | G7: ability skip, null spell skip match; cell-loaded gate (OPEN) |
| 0x11DA | GetIsAlignment | `standing.cpp:419` | `0x5DA120` | `0x5A4DD0` | `0x52EFD0` | `0x5139C0` | 9 | unread | G10: not individually verified; exec 0x5DA120 eval 0x5A4DD0; engine components/falloutscript/standing.cpp:419 |
| 0x11DB | ResetQuest | `quests.cpp:476` | `0x5DA180` |  | `0x52F030` |  | 9 | confirmed | G1: clears stage/objectives/flags (script variables OPEN) |
| 0x11DC | SetQuestDelay | `quests.cpp:449` | `0x5DA1E0` |  | `0x52F080` |  | 237 | confirmed | G1: quest+0x40 float |
| 0x11DD | ForceActiveQuest | `quests.cpp:472` | `0x5D9AC0` |  | `0x52EEB0` |  | 82 | confirmed | G1: player+0x6B8 = quest |
| 0x11DE | GetThreatRatio | `mwscript/falloutvatscommands.cpp:219` | `0x5DA0C0` | `0x5A4CD0` | `0x52EF70` | `0x5138D0` | 0 | differs (fixed in aaa9a0d522) | the actor's threat over the target's with no guard (0x5A4D3F); open (area 5): Fallout 3's threat term is armour (vfunc 0x430) / 100 (0x70102E), New Vegas DT / 30 (0x8ACC36); the engine uses NV's for both |
| 0x11DF | MatchFaceGeometry | `switches.cpp:19` | `0x5D9B20` |  | `0x53FF90` |  | 5 | missing feature | G7: exe copies face geometry; engine ignores |
| 0x11E0 | GetIsUsedItemEquipType | none | `0x5DA060` | `0x5A4EA0` | `0x52EF10` | `0x513A60` | 1 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x11E1 | GetPlayerName | `chargen.cpp:695` | `0x5DA540` |  | `0x53E240` |  | 5 | unread | G10: not individually verified; exec 0x5DA540; engine components/falloutscript/chargen.cpp:695 |
| 0x11E2 | FireWeapon | `mwscript/falloutdamage.cpp:237` | `0x5DA570` |  | `0x52F2B0` |  | 175 | unread | G10: not individually verified; exec 0x5DA570; engine apps/openfallout/mwscript/falloutdamage.cpp:237 |
| 0x11E3 | ShowTutorialMenu | `worldcommands.cpp:509` | `0x5DA630` |  | `0x52F360` |  | 4 | differs (open) | G8: exe opens the TutorialMenu (tutorial_menu.xml); engine shows a plain message |
| 0x11E4 | AgeRace | `switches.cpp:20` | `0x5DA690` |  | `0x52F3B0` |  | 6 | missing feature | G7: exe steps the actor's race along its age chain; engine ignores |
| 0x11E5 | MatchRace | `switches.cpp:18` | `0x5DA810` |  | `0x52F490` |  | 7 | missing feature | G7: exe changes the actor's race to the other actor's; engine ignores |
| 0x11E6 | SetPCYoung | `switches.cpp:57` | `0x5DA980` |  | `0x52F5A0` |  | 7 | missing feature | G7: exe sets a player-body flag (0x969820); engine stores a switch |
| 0x11E7 | SexChange | `chargen.cpp:752` | `0x5C65A0` |  | `0x53CAE0` |  | 14 | differs (open) | G10: exec 0x5C65A0 toggles; engine sets/forces. Fix: toggle. |
| 0x11E8 | ShowSPECIALBookMenu | `chargen.cpp:718` | `0x5CEFE0` |  | `0x52A2F0` |  | 0 | unread | G10: not individually verified; exec 0x5CEFE0; engine components/falloutscript/chargen.cpp:718 |
| 0x11E9 | GetConcussed | `mwscript/falloutdamage.cpp:180` | `0x5DAA40` | `0x5A5020` | `0x52F660` | `0x513B90` | 0 | unread | G10: not individually verified; exec 0x5DAA40 eval 0x5A5020; engine apps/openfallout/mwscript/falloutdamage.cpp:180 |
| 0x11EA | SetZoneRespawns | `spawncommands.cpp:279` | `0x5DAB90` |  | `0x52F7A0` |  | 4 | confirmed | G7: flag bit 0 at zone+0x1E set when value == 0 |
| 0x11EB | SetVATSTarget | `mwscript/falloutvatscommands.cpp:131` | `0x5DAAE0` |  | `0x52F700` |  | 16 | unread | G10: not individually verified; exec 0x5DAAE0; engine apps/openfallout/mwscript/falloutvatscommands.cpp:131 |
| 0x11EC | GetMapMarkerVisible | `mapmarkers.cpp:173` | `0x5DAAC0` | `0x5A51E0` | `0x52F6E0` | `0x513CE0` | 109 | confirmed | G9: 0/1/2 from flag bits 0x1 and 0x2 |
| 0x11ED | ResetInventory | `spawncommands.cpp:268` | `0x5DAC60` |  | `0x52F830` |  | 21 | unread | G7: exe calls actor vfunc 0x208 (rebuild from base, re-equip); only the outline read |
| 0x11EE | ShowSPECIALBookMenuParams | `chargen.cpp:719` | `0x5CEFE0` |  | `0x52A2F0` |  | 1 | unread | G10: not individually verified; exec 0x5CEFE0; engine components/falloutscript/chargen.cpp:719 |
| 0x11EF | GetPermanentActorValue | `actorvalues.cpp` | `0x5BD900` | `0x59C680` | `0x5217C0` | `0x50F0A0` | 226 | confirmed | G3: base + actor+0xD0 modifier, no damage; engine's skill clamp 0..100 not seen in exe (OPEN) |
| 0x11F0 | GetKillingBlowLimb | `combatcommands.cpp:279` | `0x5BE830` | `0x5A3E10` | `0x5222A0` | `0x512F90` | 4 | confirmed | G4: -1 default; actor only |
| 0x11F1 | ShowBarberMenu | `chargen.cpp:709` | `0x5CEE30` |  | `0x52A1F0` |  | 16 | unread | G10: not individually verified; exec 0x5CEE30; engine components/falloutscript/chargen.cpp:709 |
| 0x11F2 | ShowPlasticSurgeonMenu | `chargen.cpp:710` | `0x5CEE50` |  | `0x52A210` |  | 4 | unread | G10: not individually verified; exec 0x5CEE50; engine components/falloutscript/chargen.cpp:710 |
| 0x11F3 | TriggerLODApocalypse | `worldcommands.cpp:450` | `0x5DAD70` |  | `0x52F920` |  | 2 | missing feature | G8: only a flag is stored; exe sets player+0xDF2 and reloads LOD |
| 0x11F4 | GetWeaponHealthPerc | `equipment.cpp:591` | `0x5DADF0` | `0x5A5270` | `0x52F970` | `0x513D60` | 6 | confirmed | G6: 100 for fists/no weapon; no process -> 0, engine 100 |
| 0x11F5 | SetWeaponHealthPerc | `equipment.cpp:594` | `0x5DAE10` |  | `0x5380A0` |  | 2 | confirmed | G6: target = max * pct/100, raise capped one point short of max (0x5DAF3B-0x5DAF55) |
| 0x11F6 | ModWeaponHealthPerc | `equipment.cpp:600` | `0x5DAF90` |  | `0x5381D0` |  | 8 | confirmed | G6: percent added to current percent, floor 0 (0x5DB03E-0x5DB062) |
| 0x11F7 | GetRadiationLevel | none | `0x5DAAA0` | `0x5A50F0` | `0x52F6C0` | `0x513C30` | 3 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x11F8 | ShowAllMapMarkers | `worldcommands.cpp:520` | `0x5B6D40` |  | `0x538EB0` |  | 3 | confirmed | G8: show/hide + travel flag + keep-hidden flag; per-flag meaning partly UNREAD |
| 0x11F9 | ShowChargenMenuModValues | `chargen.cpp:747` | `0x5D71F0` |  | `0x52D200` |  | 0 | differs (open) | G10: exec 0x5D71F0 sets the add flag differently from engine chargen.cpp. Fix: pass add=true as the exe does. |
| 0x11FA | ResetAI | `packagecommands.cpp:71` | `0x5C9530` |  | `0x5265A0` |  | 760 | unread | G12: flag path (+0x145/+0x146 = 1) read; the reset body 0x88D640 / 0x881680 unread |
| 0x11FB | SetRumble | `presentation.cpp:131` | `0x5DB110` |  | `0x52F990` |  | 34 | confirmed | G6: motors 0xFFFF when int(s) > 1 else s * 65535, ms = ftol(seconds * 1000) |
| 0x11FC | SetNoActivationSound | `switches.cpp:21` | `0x5DB1B0` |  | `0x538320` |  | 7 | missing feature | G7: exe sets the no-activation-sound flag on the ref's base forms; engine ignores |
| 0x11FD | ClearNoActivationSound | `switches.cpp:22` | `0x5DB270` |  | `0x52FA30` |  | 3 | missing feature | G7: exe clears the flag; engine ignores |
| 0x11FE | GetLastHitCritical | `combatcommands.cpp:282` | `0x5D5680` | `0x5A3C90` | `0x52CD80` | `0x512E60` | 0 | confirmed | G4: hit data flags +0x58 bit 4 |
| 0x11FF | PlayMusic | `presentation.cpp:91` | `0x5C24B0` |  | `0x5237E0` |  | 46 | confirmed | G6: track from the music form, loop iff float +0x24 > 0, volume -abs(+0x24) (0x830050, 0x830080) |
| 0x1200 | SetLocationSpecificLoadScreensOnly | `switches.cpp:59` | `0x5C2580` |  | `0x5238C0` |  | 11 | missing feature | G7: exe sets a global flag (value != 0); engine stores a switch nothing reads |
| 0x1201 | ResetPipboyManager | `switches.cpp:15` | `0x5DB490` |  | `0x52FB00` |  | 9 | missing feature | G7: exe resets the Pip-Boy manager state when it exists; engine ignores |
| 0x1202 | SetPCToddler | `switches.cpp:58` | `0x5DA9E0` |  | `0x52F600` |  | 2 | missing feature | G7: same family as SetPCYoung (0x9697C0) |
| 0x1203 | IsCombatTarget | `combatcommands.cpp:172` | `0x5DB4E0` | `0x5A53E0` | `0x52FB20` | `0x513E70` | 32 | differs (open) | G4: exe: param is in the actor's remembered target list (+0x12C), gated by combat flag; engine: equals the single current target (C) |
| 0x1204 | RewardKarma | `playerprogress.cpp:360` | `0x5D51A0` |  | `0x52C9A0` |  | 371 | confirmed | G4: AV 0x17 clamped to iKarmaMin -1000 / iKarmaMax 1000; message shown even for 0 (minor) |
| 0x1205 | TriggerScreenBlood | `worldcommands.cpp:571` | `0x5D8730` |  | `0x52E480` |  | 1 | missing feature | G8: state kept, not drawn |
| 0x1206 | GetVATSRightAreaFree | `mwscript/falloutvatscommands.cpp:177` | `0x5DB540` | `0x5A5460` | `0x52FB80` | `0x513EE0` | 0 | confirmed | G10: engine mirrors exe (exec 0x5DB540, eval 0x5A5460) |
| 0x1207 | GetVATSLeftAreaFree | `mwscript/falloutvatscommands.cpp:176` | `0x5DB5A0` | `0x5A54F0` | `0x52FBE0` | `0x513F50` | 0 | confirmed | G10: engine mirrors exe (exec 0x5DB5A0, eval 0x5A54F0) |
| 0x1208 | GetVATSBackAreaFree | `mwscript/falloutvatscommands.cpp:175` | `0x5DB600` | `0x5A5580` | `0x52FC40` | `0x513FC0` | 0 | confirmed | G10: engine mirrors exe (exec 0x5DB600, eval 0x5A5580) |
| 0x1209 | GetVATSFrontAreaFree | `mwscript/falloutvatscommands.cpp:174` | `0x5DB660` | `0x5A5610` | `0x52FCA0` | `0x514030` | 0 | confirmed | G10: engine mirrors exe (exec 0x5DB660, eval 0x5A5610) |
| 0x120A | GetIsLockBroken | none | `0x5C4920` | `0x59D1D0` | `0x523F10` | `0x50F4D0` | 5 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x120B | IsPS3 | `switches.cpp:140` | `0x5D1130` | `0x5A3820` | `0x52AE10` | `0x512B00` | 21 | confirmed | G7: constant 0 |
| 0x120C | IsWin32 | `worldcommands.cpp:460` | `0x5D1150` | `0x5A3870` | `0x52AE30` | `0x512B40` | 6 | confirmed | G8: 1 unless the pad is active |
| 0x120D | GetVATSRightTargetVisible | none | `0x5DB6F0` | `0x5A5690` | `0x52FD10` | `0x5140A0` | 0 | unread | registered in a loop (falloutvatscommands.cpp); not compared yet |
| 0x120E | GetVATSLeftTargetVisible | none | `0x5DB750` | `0x5A5720` | `0x52FD70` | `0x514110` | 0 | unread | registered in a loop (falloutvatscommands.cpp); not compared yet |
| 0x120F | GetVATSBackTargetVisible | none | `0x5DB7B0` | `0x5A57B0` | `0x52FDD0` | `0x514180` | 0 | unread | registered in a loop (falloutvatscommands.cpp); not compared yet |
| 0x1210 | GetVATSFrontTargetVisible | none | `0x5DB810` | `0x5A5840` | `0x52FE30` | `0x5141F0` | 0 | unread | registered in a loop (falloutvatscommands.cpp); not compared yet |
| 0x1211 | AttachAshPile | `mwscript/falloutdamage.cpp:253` | `0x5DB870` |  | `0x53D570` |  | 9 | unread | G10: not individually verified; exec 0x5DB870; engine apps/openfallout/mwscript/falloutdamage.cpp:253 |
| 0x1212 | SetCriticalStage | `dismember.cpp:474` | `0x5DC010` |  | `0x52FE90` |  | 18 | confirmed | G10: engine mirrors exe (exec 0x5DC010) |
| 0x1213 | IsInCriticalStage | `dismember.cpp:484` | `0x5DC090` | `0x5A2910` | `0x52FF00` | `0x512420` | 24 | confirmed | G10: engine mirrors exe (exec 0x5DC090, eval 0x5A2910) |
| 0x1214 | RemoveFromAllFactions | `standing.cpp:368` | `0x5C8340` |  | `0x525FA0` |  | 19 | unread | G10: not individually verified; exec 0x5C8340; engine components/falloutscript/standing.cpp:368 |
| 0x1215 | GetXPForNextLevel | `playerprogress.cpp:388` | `0x5C83D0` | `0x5A58C0` | `0x526000` | `0x514260` | 4 | differs (fixed in 44f4059049) | xp(level+1) - XP; 0 at iMaxCharacterLevel (0x5a58c0) |
| 0x1216 | ShowLockpickMenuDebug | `worldcommands.cpp:542` | `0x5D7480` |  | `0x52D490` |  | 0 | missing feature | G8: as ShowLockpickMenu with the debug flag |
| 0x1217 | ForceSave | `mwscript/falloutscripts.cpp:409` | `0x5C5590` |  | `0x524250` |  | 7 | differs (open) | G5: gated by bAllowScriptedForceSave; request flag +0x10 |
| 0x1218 | SetSPECIALPoints | `chargen.cpp:724` | `0x5D7290` |  | `0x52D2A0` |  | 3 | unread | G10: not individually verified; exec 0x5D7290; engine components/falloutscript/chargen.cpp:724 |
| 0x1219 | AddSPECIALPoints | `chargen.cpp:725` | `0x5D72F0` |  | `0x52D300` |  | 31 | unread | G10: not individually verified; exec 0x5D72F0; engine components/falloutscript/chargen.cpp:725 |
| 0x121A | SetTagSkills | `chargen.cpp:726` | `0x5D7350` |  | `0x52D360` |  | 12 | unread | G10: not individually verified; exec 0x5D7350; engine components/falloutscript/chargen.cpp:726 |
| 0x121B | AddTagSkills | `chargen.cpp:727` | `0x5D73D0` |  | `0x52D3E0` |  | 4 | unread | G10: not individually verified; exec 0x5D73D0; engine components/falloutscript/chargen.cpp:727 |
| 0x121C | Sin | `worldmath.cpp:84` | `0x5DC0F0` |  | `0x52FF60` |  | 3 | confirmed | G10: engine mirrors exe (exec 0x5DC0F0) |
| 0x121D | Cos | `worldmath.cpp:85` | `0x5DC1B0` |  | `0x530030` |  | 0 | confirmed | G10: engine mirrors exe (exec 0x5DC1B0) |
| 0x121E | Tan | `worldmath.cpp:86` | `0x5DC290` |  | `0x530100` |  | 13 | confirmed | G10: engine mirrors exe (exec 0x5DC290) |
| 0x121F | Sqrt | `worldmath.cpp:87` | `0x5DC350` |  | `0x5301A0` |  | 2 | confirmed | G10: engine mirrors exe (exec 0x5DC350) |
| 0x1220 | Log | `worldmath.cpp:88` | `0x5DC3B0` |  | `0x530200` |  | 0 | confirmed | G10: engine mirrors exe (exec 0x5DC3B0) |
| 0x1221 | Abs | `presentation.cpp:139` | `0x5DC480` |  | `0x5302A0` |  | 73 | confirmed | G6: fabs of the float argument (0x5DC4C3) |
| 0x1222 | GetQuestCompleted | `quests.cpp:443` | `0x5C7010` | `0x59E390` | `0x524E50` | `0x50FC30` | 972 | confirmed | G1: completed bit |
| 0x1223 | ForceTerminalBack | `worldcommands.cpp:489` | `0x5DC4E0` |  | `0x5302F0` |  | 169 | confirmed | G8: menu 0x421 child 0x389 -> back one screen (core path) |
| 0x1224 | PipBoyRadioOff | `mwscript/falloutscripts.cpp:430` | `0x5DC580` |  | `0x530350` |  | 29 | confirmed | G5: 0x8324e0(0) |
| 0x1225 | AutoDisplayObjectives | `switches.cpp:60` | `0x5CFC50` |  | `0x52A350` |  | 7 | missing feature | G7: exe sets a flag (0 < value) when the player exists; engine stores a switch nothing reads |
| 0x1226 | IsGoreDisabled | `worldcommands.cpp:467` | `0x5DC5A0` | `0x5A5A50` | `0x530360` | `0x5143B0` | 14 | confirmed | G8: bool setting bDisableAllGore == 1 |
| 0x1227 | FadeSFX | none | `0x5C2500` |  | `0x523830` |  | 4 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x1228 | SetMinimalUse | `worldcommands.cpp:618` | `0x5DC5E0` |  | `0x5303A0` |  | 3 | missing feature | G8: door check right, effect (pathing x100) not read by engine |
| 0x1229 | SetPCCanUsePowerArmor | none | `0x5DC6A0` |  | `0x530440` |  | 4 | missing feature | no handler; the exe rules are written down in scripts-missing-commands.md (G14) |
| 0x122A | ShowQuestStages | `switches.cpp:30` | `0x5DC730` |  | `0x53D9C0` |  | 0 | missing feature | G7: console dump only |
| 0x122B | GetSpellUsageNum | `magic.cpp:773` | `0x5CEAF0` | `0x5A24F0` | `0x529EF0` | `0x512260` | 0 | unread | G7: exe sums a float at +0x1C over matching active effects; meaning of that float not identified |
| 0x122C | ForceRadioStationUpdate | `mwscript/falloutscripts.cpp:475` | `0x5D8280` |  | `0x52E0E0` |  | 6 | unread | G5: 0x832ad0(1) timer/update; engine zeroes a timer |
| 0x122D | GetActorsInHigh | `actorstatus.cpp:485` | `0x5DC5C0` | `0x5A5AB0` | `0x530380` | `0x514400` | 0 | unread | G9: exe reads [0x11E0E80+0x103B0]; what writes it not read |
| 0x122E | HasLoaded3D | `queries.cpp:35` | `0x5BD880` | `0x59C4C0` | `0x521740` | `0x50EF60` | 52 | confirmed | G7: 3D root pointer non-null |
| 0x122F | DisableAllMines | `mwscript/falloutmines.cpp:387` | `0x5DE110` |  | `0x5384D0` |  | 3 | unread | G10: not individually verified; exec 0x5DE110; engine apps/openfallout/mwscript/falloutmines.cpp:387 |
| 0x1230 | SetLastExtDoorActivated | `worldcommands.cpp:402` | `0x5DE2D0` |  | `0x530560` |  | 5 | missing feature | G8: stored but the player's field and world-map call are not modelled |
| 0x1231 | KillQuestUpdates | `quests.cpp:485` | `0x5DE350` |  | `0x5305E0` |  | 1 | confirmed | G1: clears the HUD quest update queue |
| 0x1232 | IsImageSpaceActive | `presentation.cpp:117` | `0x5DE4A0` |  | `0x538530` |  | 54 | confirmed | G6: 1 if an active instance has that modifier (0x5DE57A-0x5DE584) |
| 0x1233 | AddFormToFormList | `formlists.cpp:57` | `0x5DE600` |  | `0x5306C0` |  | 682 | differs (fixed in 64b4eb80b5) | no duplicates; a new form goes first (0x590035; 0x5AE46A) |
| 0x1234 | AddNPCToLeveledList | `levelledlists.cpp:146` | `0x5DE670` |  | `0x530740` |  | 0 | unread | G10: not individually verified; exec 0x5DE670; engine components/falloutscript/levelledlists.cpp:146 |
| 0x1235 | AddCreatureToLeveledList | `levelledlists.cpp:148` | `0x5DE670` |  | `0x530740` |  | 0 | unread | G10: not individually verified; exec 0x5DE670; engine components/falloutscript/levelledlists.cpp:148 |
| 0x1236 | AddItemToLeveledList | `levelledlists.cpp:119` | `0x5DE700` |  | `0x5307D0` |  | 22 | differs (open) | G10: exec 0x5DE700 clamps the health argument; engine levelledlists.cpp does not. Fix: clamp as exe. |
| 0x1237 | RemapWaterType | `worldcommands.cpp:444` | `0x5DE840` |  | `0x530900` |  | 1 | missing feature | G8: remap recorded, exe applies it in 0x547770 (water lookups); engine never reads it |
| 0x1238 | SetReputation | `reputation.cpp:301` | `0x5DDF10` |  | not in FO3 |  | 255 | confirmed | G6: writes the float, no clamp (0x615580), side must be 0 or 1 (0x5DDF64-0x5DDF6E) |
| 0x1239 | AddReputation | `reputation.cpp:275` | `0x5DDD10` |  | not in FO3 |  | 504 | differs (fixed in c6943363b9) | G6: step 1-5 settings, clamp at the cap even when it is 0 (0x615D52-0x615D87); a side outside 0..1 returns false (0x5DDD66-0x5DDD84) |
| 0x123A | RemoveReputation | none | `0x5DDE10` |  | not in FO3 |  | 11 | differs (open) | G14: step 1-5 settings subtracted, floor 0; a side outside 0..1 returns false (fixed in c6943363b9); open: the side-1 loss icon is sRepPositiveLossIcon (sad face, 0x11CBC34), the host shows the happy one (falloutscripts.cpp:1887, #290's file); the level box waits while a menu is open ([player+0xE0C]) |
| 0x123B | AddReputationExact | none | `0x5DDD90` |  | not in FO3 |  | 10 | differs (fixed in c6943363b9) | G14: points added, clamped at the cap even when it is 0 (0x6157A1-0x6157CA); a side outside 0..1 returns false (0x5DDDE4-0x5DDE05); message on every call (host) |
| 0x123C | RemoveReputationExact | none | `0x5DDE90` |  | not in FO3 |  | 0 | unread | registered by a factory (reputation.cpp); not compared yet |
| 0x123D | GetReputation | `reputation.cpp:305` | `0x5DDBB0` | `0x5A5BD0` | not in FO3 |  | 234 | confirmed | G6: float at +0x44 (side 1) / +0x48 (other); exec rejects side outside 0..1, eval does not |
| 0x123E | GetReputationPct | `reputation.cpp:298` | `0x5DDC20` | `0x5A5C40` | not in FO3 |  | 2 | confirmed | G6: value / cap as float (0x616A20); eval has no side range check |
| 0x123F | GetReputationThreshold | `reputation.cpp:307` | `0x5DDC90` | `0x5A5CB0` | not in FO3 |  | 1775 | confirmed | G6: class table 0x616A90 matches engine classOf; levels from 0x616950 match levelOf |
| 0x1240 | TriggerScreenSplatter | `worldcommands.cpp:566` | `0x5D87A0` |  | not in FO3 |  | 8 | missing feature | G8: state kept, nothing draws it |
| 0x1241 | ClearScreenSplatter | `worldcommands.cpp:583` | `0x5D8920` |  | not in FO3 |  | 1 | missing feature | G8: state kept, not drawn |
| 0x1242 | SetScreenSplatterTexture | `worldcommands.cpp:579` | `0x5D88A0` |  | not in FO3 |  | 0 | missing feature | G8: state kept, not drawn |
| 0x1243 | SetScreenSplatterFade | `worldcommands.cpp:575` | `0x5D8830` |  | not in FO3 |  | 2 | missing feature | G8: state kept, not drawn |
| 0x1244 | ShowLoveTesterMenu | `chargen.cpp:720` | `0x5CF5E0` |  | not in FO3 |  | 0 | unread | G10: not individually verified; exec 0x5CF5E0; engine components/falloutscript/chargen.cpp:720 |
| 0x1245 | ShowLoveTesterMenuParams | `chargen.cpp:721` | `0x5CF5E0` |  | not in FO3 |  | 1 | unread | G10: not individually verified; exec 0x5CF5E0; engine components/falloutscript/chargen.cpp:721 |
| 0x1246 | SetCameraFOV | none | `0x5C5840` |  | not in FO3 |  | 0 | missing feature | no handler in the engine; the exe exec is named in the exec column |
| 0x1247 | ShowTraitSelectMenu | `chargen.cpp:749` | `0x5CF640` |  | not in FO3 |  | 0 | unread | G10: not individually verified; exec 0x5CF640; engine components/falloutscript/chargen.cpp:749 |
| 0x1248 | SetSecuritronExpression | `worldcommands.cpp:596` | `0x5CF680` |  | not in FO3 |  | 36 | differs (open) | G8: engine falls back to thisObj and applies empty strings; exe needs arg ref with 3D and both strings non-empty |
| 0x1249 | RemoveAllTypedItems | `spawncommands.cpp:243` | `0x5B55A0` |  | not in FO3 |  | 295 | unread | G7: type filter and exception list confirmed; player-destination special branch and equipped/extra-data rules not read |
| 0x124A | IsHardcore | `hardcore.cpp:250` | `0x5DE900` | `0x5A5F90` | not in FO3 |  | 13 | confirmed | G10: engine mirrors exe (exec 0x5DE900, eval 0x5A5F90) |
| 0x124B | SetHardcore | `hardcore.cpp:237` | `0x5DE920` |  | not in FO3 |  | 2 | confirmed | G10: engine mirrors exe (exec 0x5DE920) |
| 0x124C | ToggleDemigodMode | `worldcommands.cpp:628` | `0x5B7000` |  | not in FO3 |  | 0 | confirmed | G8: toggle of two flags; effect equivalence UNREAD |
| 0x124D | DetonatePlacedExplosives | `mwscript/falloutmines.cpp:393` | `0x5DDF90` |  | not in FO3 |  | 1 | differs (open) | G10: exec 0x5DDF90 accepts null thisObj; engine falloutmines.cpp requires one. |
| 0x124E | GetOwnerLastTarget | `actorstatus.cpp:538` | `0x5DEAA0` |  | not in FO3 |  | 5 | unread | G9: exe uses containingObj, not thisObj; process+0x254 object meaning unread |
| 0x124F | MoveToMarkerWithFade | `placementcommands.cpp:97` | `0x5CD0E0` |  | not in FO3 |  | 262 | differs (open) | G5: same as MoveToMarker plus low-process actor route 0x8fe9e0 |
| 0x1250 | ShowRecipeMenu | `mwscript/falloutscripts.cpp:317` | `0x5DEB10` |  | not in FO3 |  | 15 | differs (open) | G5: needs thisObj, and a resolved actor or talking-activator speaker; engine ignores thisObj |
| 0x1251 | ShowSlotMachineMenu | `worldcommands.cpp:552` | `0x5CF040` |  | not in FO3 |  | 0 | missing feature | G8: exe reads 4 args the table does not declare; engine does nothing |
| 0x1252 | ShowSlotMachineMenuParams | `mwscript/falloutscripts.cpp:346` | `0x5CF040` |  | not in FO3 |  | 5 | confirmed | G5: 0x7c0a40, always true |
| 0x1253 | ShowBlackJackMenu | `worldcommands.cpp:556` | `0x5CF0F0` |  | not in FO3 |  | 0 | missing feature | G8: as ShowSlotMachineMenu |
| 0x1254 | ShowBlackJackMenuParams | `mwscript/falloutscripts.cpp:352` | `0x5CF0F0` |  | not in FO3 |  | 6 | confirmed | G5: 0x733630, 4th argument unused, always true |
| 0x1255 | ShowRouletteMenu | `worldcommands.cpp:560` | `0x5CF1A0` |  | not in FO3 |  | 0 | missing feature | G8: as ShowSlotMachineMenu |
| 0x1256 | ShowRouletteMenuParams | `mwscript/falloutscripts.cpp:340` | `0x5CF1A0` |  | not in FO3 |  | 6 | confirmed | G5: 0x7bbe20, always true |
| 0x1257 | IsCodeRedeemed | `worldcommands.cpp:643` | `0x5DD870` |  | not in FO3 |  | 0 | differs (fixed in 17547fe885) | only the four codes (0xA261A0) |
| 0x1258 | RedeemCode | `worldcommands.cpp:640` | `0x5DD960` |  | not in FO3 |  | 0 | open (partly fixed in 17547fe885) | only the four codes (0xA261A0) fixed; the exe keeps them in the INI setting uiRedeemedContent and the engine in the save |
| 0x1259 | GetForceHitReaction | `mwscript/falloutdamage.cpp:218` | `0x5DDA70` | `0x5A5B30` | not in FO3 |  | 0 | unread | G10: not individually verified; exec 0x5DDA70 eval 0x5A5B30; engine apps/openfallout/mwscript/falloutdamage.cpp:218 |
| 0x125A | ShowCaravanMenu | `mwscript/falloutscripts.cpp:360` | `0x5CF250` |  | not in FO3 |  | 29 | differs (open) | G5: talking-activator resolution missing; always returns true |
| 0x125B | AddCardToPlayer | `worldcommands.cpp:634` | `0x5CF3D0` |  | not in FO3 |  | 4 | differs (open) | G8: exe adds the card to the player's caravan collection list once (idempotent); engine adds an inventory item every call |
| 0x125C | GetCasinoWinningsLevel | `mwscript/falloutscripts.cpp:532` | `0x5DEC30` |  | not in FO3 |  | 24 | confirmed | G5: 0.25 steps of max winnings; false when casino argument is null |
| 0x125D | SetCasinoWinningsLevel | `mwscript/falloutscripts.cpp:535` | `0x5DED40` |  | not in FO3 |  | 0 | confirmed | G5: levels 0..4 only; false when casino argument is null |
| 0x125E | UnlockChallenge | `challenges.cpp:440` | `0x5DEE30` |  | not in FO3 |  | 44 | confirmed | G10: engine mirrors exe (exec 0x5DEE30) |
| 0x125F | ChallengeLocked | `challenges.cpp:448` | `0x5DEE90` | `0x5A6070` | not in FO3 |  | 0 | confirmed | G10: engine mirrors exe (exec 0x5DEE90, eval 0x5A6070) |
| 0x1260 | IsPlayerInRegion | `mwscript/falloutscripts.cpp:522` | `0x5CF490` |  | not in FO3 |  | 75 | confirmed | G5: scans the player's region list for the form id |
| 0x1261 | SetCasinoCheatLevel | `worldcommands.cpp:663` | `0x5D4A40` |  | not in FO3 |  | 0 | confirmed | G8: stub |
| 0x1263 | PlaceAtReticle | `mwscript/falloutvatscommands.cpp:255` | `0x5DF040` |  | not in FO3 |  | 3 | unread | G10: not individually verified; exec 0x5DF040; engine apps/openfallout/mwscript/falloutvatscommands.cpp:255 |
| 0x1265 | ObjectUnderReticle | `mwscript/falloutvatscommands.cpp:233` | `0x5DF5D0` |  | not in FO3 |  | 0 | unread | G10: not individually verified; exec 0x5DF5D0; engine apps/openfallout/mwscript/falloutvatscommands.cpp:233 |
| 0x1266 | GetChallengeCompleted | `challenges.cpp:452` | `0x5DEEF0` | `0x5A60F0` | not in FO3 |  | 23 | confirmed | G10: engine mirrors exe (exec 0x5DEEF0, eval 0x5A60F0) |
| 0x1267 | RevokeCode | `worldcommands.cpp:646` | `0x5DDA00` |  | not in FO3 |  | 0 | differs (fixed in 17547fe885) | only the four codes; no result (0x5DDA00) |
| 0x1268 | ShowTraitMenu | `chargen.cpp:748` | `0x5CF660` |  | not in FO3 |  | 5 | unread | G10: not individually verified; exec 0x5CF660; engine components/falloutscript/chargen.cpp:748 |
| 0x1269 | SwapTextureOnRef | `animationcommands.cpp:119` | `0x5CF860` |  | not in FO3 |  | 383 | differs (open) | G12: exec returns false when either string is empty; applied once to the loaded 3D only (0x5CF860) |
| 0x126A | DisableHardcoreTracking | `hardcore.cpp:252` | `0x5DE9D0` |  | not in FO3 |  | 0 | confirmed | G10: engine mirrors exe (exec 0x5DE9D0) |
| 0x126B | IsAlwaysHardcore | `hardcore.cpp:251` | `0x5DEA80` | `0x5A5FF0` | not in FO3 |  | 4 | confirmed | G10: engine mirrors exe (exec 0x5DEA80, eval 0x5A5FF0) |
| 0x126C | RemoveRecurringFromChallenge | `challenges.cpp:444` | `0x5DEF90` |  | not in FO3 |  | 5 | confirmed | G10: engine mirrors exe (exec 0x5DEF90) |
| 0x126D | ResetXP | `playerprogress.cpp:398` | `0x5DE9F0` |  | not in FO3 |  | 2 | differs (fixed in 44f4059049) | only the experience; any object (0x5de9f0) |
| 0x126E | GetDLCCount | `worldcommands.cpp:466` | `0x5DF930` |  | not in FO3 |  | 0 | unread | G8: engine counts add-on ESMs by name; exe counts a list's entries (filler UNREAD) |
| 0x126F | IsDLCInstalled | `mwscript/falloutscripts.cpp:507` | `0x5DFA20` |  | not in FO3 |  | 8 | unread | G5: plugin list compare 0x404dc0; the compared string not decoded |
| 0x1270 | EnableLoadingMenu | `worldcommands.cpp:498` | `0x5DFBA0` |  | not in FO3 |  | 2 | missing feature | G8: exe opens/closes the real loading menu; engine stores a flag |
| 0x1271 | IsLoadingMenuEnabled | `worldcommands.cpp:502` | `0x5DFC10` |  | not in FO3 |  | 0 | differs (open) | G8: exe answers 'the LoadingMenu instance exists'; engine answers its own script flag |
| 0x1272 | IsActorRefEssential | `combatcommands.cpp:242` | `0x5DFC70` |  | not in FO3 |  | 2 | differs (fixed in 44f4059049) | the reference bit alone (0x8c1b30) |
| 0x1273 | SetActorRefEssential | `combatcommands.cpp:233` | `0x5DFD30` |  | not in FO3 |  | 22 | differs (fixed in 44f4059049) | flag above 0 (0x5dfda1) on the reference bit (0x8c1ac0) |
| 0x1274 | IsNoHumanGoreExe | `worldcommands.cpp:669` | `0x5DFDE0` |  | not in FO3 |  | 0 | confirmed | G8: always 0 |
| 0x1275 | IncrementScriptedChallenge | `challenges.cpp:436` | `0x5DFE30` |  | not in FO3 |  | 134 | confirmed | G10: engine mirrors exe (exec 0x5DFE30) |
| 0x1276 | PersistentRefCount | `worldcommands.cpp:417` | `0x5DFE90` |  | not in FO3 |  | 0 | confirmed | G8: count of persistent references; scope of the walk UNREAD |
| 0x1277 | AlwaysShowActorSubtitles | `worldcommands.cpp:493` | `0x5DFF70` |  | not in FO3 |  | 16 | confirmed | G8: flag 0x40000000 at actor+0x140 = (arg > 0) |
| 0x1278 | SetRadioToDialogueOnlyMode | `mwscript/falloutscripts.cpp:449` | `0x5E0020` |  | not in FO3 |  | 0 | differs (open) | G5: only the value 1 turns it on; engine treats every non-zero as on |
| 0x1279 | ShowSleepWaitMenu | `queries.cpp:55` | `0x5E0090` |  | not in FO3 |  | 2 | confirmed | G7: second arg 1 takes the wait-key path |
| 0x127A | GetContainerInventoryCount | `spawncommands.cpp:308` | `0x5E0100` |  | not in FO3 |  | 3 | differs (open) | G7: exe counts inventory rows (stacks), engine sums item quantities |
| 0x127B | SystemSave | `mwscript/falloutscripts.cpp:413` | `0x5E0160` |  | not in FO3 |  | 5 | differs (open) | G5: gated by bAllowScriptedAutosave (not a separate setting); flag +0x11 |
| 0x127C | PrintTrackedCells | `worldcommands.cpp:657` | `0x5D4A40` |  | not in FO3 |  | 1 | confirmed | G8: stub |
| 0x127D | ClearTrackedCells | `worldcommands.cpp:659` | `0x5D4A40` |  | not in FO3 |  | 0 | confirmed | G8: stub |
| 0x127E | EnableCellTracking | `worldcommands.cpp:658` | `0x5D4A40` |  | not in FO3 |  | 0 | confirmed | G8: stub |
| 0x127F | GetInCharGen | `chargen.cpp:770` | `0x5C7800` |  | not in FO3 |  | 3 | unread | G10: not individually verified; exec 0x5C7800; engine components/falloutscript/chargen.cpp:770 |

Totals: confirmed 248, differs 166, missing feature 88, open 14, unread 99.
