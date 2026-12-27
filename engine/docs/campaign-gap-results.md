# P5 in-game accessibility checks

## Current repair evidence

The older counts below describe the original failures. The new archive scan resolves 6,998 US and 6,654 EU groups. The remaining Ocefloor record at approximately (-796, 8201, -123) contains only chance, radius, count and `1,npc`. Neither edition names an actor. Keep the unresolved record and never spawn a substitute.

* Across all four pairings, 71 layouts now include 2,566 combat placements and 91 NPCs each. The 18 previously unresolved Khathuun groups contribute 43 Cthulu placements. Use `con_entry.py RTA_ISO DONOR --travel encounter khathuun` to require damage and a death on the same Cthulu mesh. This is a disposable encounter, separate from campaign acceptance.
* Lava2 now stages the source wizard archive using an unused host resource slot. The object retains its name for the wizard script. The source supplies wizcut.dbin but no g_wizard.dbin. Keep interactive speech unresolved. Inspect the elevated wizard in the cinematic before changing its authored height.
* Seven previously unsupported containers found locally connected placements in Des1, Frozesea and Gothic2. Each regional route audit found 98 pairs, 309 floor paths, eight terminal walls and 18 closed branches. These are geometry results, not new native exit passes.
* On both discs the Act 5 transfer enters Hatecut and loadAirplane leads to Airhub. The conditional push back to Hate4 checks hp_minionDead. Only a TestLocation marker owns setvc9ec. The waiting Minion has no such property. The script test verifies both branches but a live marker death remains unproven. The route graph has no links to hateex1, hatein1, intro or islcave1. Do not add synthetic connections.

P5 remains open. Use the [baseline map](campaign-accessibility.md) for the full inventory and the [passed fixture list](campaign-gap-checks.csv) for the exact placements verified in this sweep. Join on host, disc, source, target and exit number. A missing row means no complete passing fixture in this set. Several checks overlap.

## P6 shared repairs and P5 retests

### Guest memory and decorative torches

In an isolated US/US replay of uncovered push index 16, the first invalid read occurred at frame 3949 before the first scheduled interaction. Replacing the host visibility tree with an empty leaf did not change the fault and was reverted. Keeping the full Torch group alone reproduced it. Separate runs with no population, a single nearby torch, only Campfire, only Firepot, and all actors except the three fire types passed. This isolates a guest creation problem without establishing a specific bad instruction.

For generated populations the CON packer now separates decorative Torch positions from guest objects at the shared LMP boundary. It retains the coordinates after the string pool in a counted CTF1 trailer for the existing native lighting and flame renderer. The host still receives the remaining records and fields. This replaces three room-specific omissions in Cloudt, Gothic 1 and Battle 3. It does not register missing enemies. Both installed CON caches for the US host were rebuilt and passed the 60-room manifest, script and reachability checks. Rebuild older cached pairs with the updated runtime and builder together.

Run con_gap_test.py as below with matching host and donor. Use `uncovered push --start N --count 1` for each isolated check and a fresh output directory. Route captures now stop on the first observed unmapped access. Keep the [original placement observations](campaign-placement-checks.csv) for comparison.

| Host and disc | Replay | Result after repair |
| --- | --- | --- |
| US/US | 16 and adjacent control 17 | Both passed, with 13 native torches in Faydark 2 and 18 in Faydark 1. |
| EU/EU | 3 and 8 | Both passed with the same fixture counts. Batches of eight starting at 0 and 8 also passed in full. |
| US/US | Eight starting at 16 | Verified the first four transfers and returns, including the previous fall. Stopped at Beach Hub index 20 with elevation 181. |

### Shared packet handling and the Kelethin shop

The US/US recording reproduced 1,092 invalid accesses after returning to cleared Kelethin. The first was at frame 100547. In the return archive the placement at 0x8ACAC still carried 0x802 even though it now referenced the same ordinary packet as the first placement. The named-resource path read a pointer at packet offset 160. The bytes at archive offset 0x365A0 and guest address 0x0129ECA0 were both 06 00 FF FF. These were collision samples, not a resource pointer. Opening the shop on a fresh visit alone did not expose this.

The shared importer now copies the packet flags with the reference and length. The asset check compares every placement in the opening, return, forest and 60 campaign archives, including the reverse case where the first packet is a named resource. This change is confined to transplanted worlds. Guest memory diagnostics remain enabled.

Keep the authored village and initial forest actor order. Removing their guest torches changed the first recorded scatter at frame 3250 and invalidated the controller route before the village clear. Generated populations still use native lighting. With guest torches temporarily restored in those populations the EU index 8 control still hit 0xDE002504. With native torches the US index 16 and EU indices 3 and 8 all passed again.

Both matching regional builds passed the isolated shop replay with purchase, insufficient funds, sale, cancel and equipped-item confirmation. The US/US controller replay returned to the cleared village, reached Nenmar, crossed both forest checkpoints and reached the leader encounter with no unmapped reads. Use `--arrival shop` and `--arrival faydark` respectively. This is evidence through the encounter trigger only.

### Spare branch closures

The collision blockers and visible masonry now use the same edge, width, height, rotation and room translation. The builder adds the geometry once to the first terrain page. It reuses a sheet material and adds no guest actors, duplicate quest rooms or new exits. Check all six affected sheets with `--travel anthill2 lava2 gothic1 island2 kerriel garden`. All six trips passed on each matching regional build. Native decoding confirmed that all six selected materials on both discs avoid the cutout pass. The trips verify loading and return. Viewing individual walls in motion and checking material fit remain visual review tasks.

### Population exceptions

The 71-layout population audit on all four pairings counted 2,523 combat bindings, 90 NPCs and 244 footing adjustments per pairing. Keep the 18 Khathuun Cthulu groups, anonymous Ocefloor NPC, missing Lava2 g_wizard host archive and Hatecut TestLocation callback in the exception list. Seven prop or loot placements also need individual footing review (one dt_potb, four baskcold and two Chest). No identity replacement or stat changes were made.

### RTA regression control

The original same-display comparison submitted 7039 versus 7040 terrain triangles on US and 3061 versus 3060 on EU, even when compiled with the earlier terrain header and when the content cache was disabled. Tracing the camera at terrain planning showed that the overlay presented an older submission. In gs.cpp direct rendering seals after building, while the legacy path presents before sealing the previous submission. The comparison now samples the legacy display two ticks later, keeping scene capture and movement on the original simulation ticks.

Both native-frame controls passed with exact equality for terrain, actors, sky and world vertices. The US counts were (7039, 400, 35, 70167) at tick 8400 and the EU counts were (3061, 364, 37, 54366) at 9400. Only the direct path packs GPU lighting. A second comparison with that feature off on both sides keeps the original HUD coverage limit, verifies lighting changed the direct image and checks the same geometry again. HUD differences were 242723 bytes on US and 92436 bytes on EU. No renderer timing was changed.

### Entry and return controls

Both matching builds passed the Elf Hub to khathuun_kattwo transfer and scratch return from the south (`uncovered push --start 30 --count 1 --walk --side south --distance 84 --frames 24`). EU still missed from the stationary start. The three Cthulu remain unbound.

Both builds also passed Beach Hub placement 3 from the south (index 21, distance 104, 31 frames). On the same approach to placement 2 (index 20, distance 184, 68 frames US or 58 EU), both heroes stayed at elevation zero and stopped near world Y 892, about 140 units short of the selected marker. Inspect the authored tunnel, top surface and interaction selection before changing terrain. These are different placements with the same destination.

Increasing the populated press interval from 300 to 450 frames did not consistently resolve missed returns. Centering the synthetic return trigger did not resolve them either. Neither experiment changes the default timings or trigger. Keep timing-dependent results open. The original story scripts still stopped after entering Gnome Hub or Beach Hub on both matching builds. The hero did not move during the scheduled return stick input, including with Cross presses during the wait. Check input ownership, pending scenes, dialogue and control release before attributing either stop to trigger distance.

To reproduce, add `--near-exit return --return-approach west` to the Gothic 1 to Gnome Hub story round trip at 5200/6000. For Rondo to Beach Hub use `--near-exit return --return-placement 3 --return-approach south` at 4800/5700 US or 5200/6000 EU. Repeat with `--advance-return` to exercise Cross. The test stages a supported start about 104 units away, then sends a stick movement (originally 31 frames, now 31 US or 26 EU by default) 75 frames before the return press. Only a verified return with retained quest state counts as a pass.

### First visits and return timing

The first-visit tests above sent movement during two opening scenes. Gnome Hub's ghubopen runs for 80.76 seconds and Beach Hub's beachintro runs for 100.86 seconds. Both sequences relocate the hero thousands of units away from the staged exit even when skipped with Start. Waiting for the last cue alone failed on both matching builds. Beach Hub also starts Davel's dialogue. Cross advances it but can move the hero in combat when no dialogue is active.

The disposable two-room probe now supports a setup interaction at the post-scene position. It copies the selected prompt with its original action and conditions. The check requires five visits in order, four transfers retaining quest state, a hero at each arrival, and distinct final positions near the setup prompt and the original group of exits. It sets no quest flags. The second visit uses the original geometry. Nearby prompts sharing an action cannot be distinguished by position alone.

Run `engine/tests/con_entry.py HOST_ISO DONOR` with the following arguments on matching US and EU builds. Frames exclude the EU boot allowance. Omit the final `--wait-for-cut CLIP` pair to use Start instead.

* `--route roundtrip gothic1 gnomehub --roundtrip-at 5200 6000 --near-exit return --return-approach west --revisit-from 3550 -3050 -51 --wait-for-cut ghubopen`. On EU add `--return-walk 18`. At 26 and 31 frames the EU hero passed the marker and missed the return. At 18 frames the last position was (3297, 1881, -52) and the return worked. Both builds passed with and without Start.
* `--route roundtrip islcaves_rondo beachhub --roundtrip-at 4800 5700 --near-exit return --return-placement 3 --return-approach south --revisit-from -45 7036 0 --advance-return --wait-for-cut beachintro`. On EU use `--roundtrip-at 5200 6000`. Both builds passed with and without Start. The dialogue reached dave03_009.

The ordinary Des2 to Desert control still passed on both builds. These probes isolate interaction and state retention. Keep the full walks from the cinematic landings, the high Beach Hub surfaces, locked variants, mixed builds and ordinary campaign revisits open.

### Populated return timing

US/US uncovered push 19 and EU/EU uncovered push 22 both passed with one return press 200 frames after the outward interaction. The first destination hero samples appeared by frame 4300 US and 5250 EU with solo rosters. Pressing Square at 4350 US or 5350 EU returned to the hub. An experiment with extra presses re-entered the source before the final sample. Keep one press and the original arrival and end checks.

Use `con_gap_test.py US US uncovered push --start 19 --count 1 --early-return --output NEW_FOLDER` or replace the pairing with EU EU and the index with 22. This resolves the scratch timing reproduction only. Test the real reverse interactions for Goblin2_2 to Faydark 2 and Island2 to Islcaves_decave2 separately.

### Landing height and shared exit actions

On both matching builds, Beach Hub and Elf Hub passed the following native story returns. These checks use the original callbacks with disposable world slots. The return walk begins at the matching authored Player1 coordinates, rounded to world units. The test requires a unique explicit reverse marker, rejects a nearer sibling with the same action and gate, checks landing height and measures progress toward the prompt. It does not identify the exact object selected by the guest when prompts overlap.

* Beach Hub. Repeat the Rondo Start replay above with `--return-arrival --return-walk 47` on US or `--return-arrival --return-walk 40` on EU. The last hero samples were 45 and 17 units from placement 3 respectively, both at elevation 0. The first visit still uses the temporary setup prompt. The route from Davel remains untested.
* Elf Hub. Run `--route roundtrip khathuun_kattwo elfhub --near-exit return --return-approach south --return-arrival --return-walk 24 --local-outbound`. A wide start put the hero 176 units away on a different floor. Narrow staging beside the Khathuun ladder allowed both crossings. Both builds landed and walked at elevation 45 in Elf Hub, returning from about 74 units away. The independent EU populated walk from the marker crossed but failed its 20-unit progress check. Keep that observation separate. The three missing Cthulu are still unresolved.

The disposable loader now supports ungated push pairs when there is no gated match. Its redirect follows the selected function through entrance and variable setup until the return or next function. Seven Elf Hub and Elf Hub North callbacks transfer on instruction 17, outside the previous 16-instruction scan. On each disc the story tests checked 83 direct bindings out of 96 distinct source/action/target combinations. The other 13 use dynamic goblin links without a direct literal. These are binding checks, not 83 gameplay passes.

The stationary placement probe now checks upper surfaces across the 32-unit spawn scatter and prefers a supported pad within 80 units. At Beach Hub, placements 1 and 2 had upper surfaces at 179 and 181 over the proposed starts near zero. Neither has a safe wide pad in this search. Keep both under review. Placement 3 moved to (-589, 941, 0) and passed both stationary tests. The populated walks from the authored marker passed too. Use `uncovered push --start 21 --count 1` alone or add `--walk --from-arrival --side south --frames 47` (40 on EU). The marker is at (-579, 1032, 0). These results do not justify flattening the cave roof or moving the game triggers.

## P5 repair queue

The [story replay log](campaign-story-checks.csv) and [detour log](campaign-detours.csv) record independent checks. The story runs use the actual donor callbacks in isolated native slots. The detour search only tests static terrain. A failure in either test needs an in-game reproduction before changing player-facing behavior.

| Repair area | Reproduction and observation | Retest criterion |
| --- | --- | --- |
| P6 collision and guest memory, highest priority | In the populated uncovered push group, EU/EU indices 3 and 8 (Faydark 2 to 1 exits 2 and 7) and US/US index 16 (exit 15) recorded unmapped reads and hero elevation -1000000. First read PCs were 0x00183AA4 on EU and 0x00189CBC on US. | Reproduce using the recorded batch starts on disposable cards with a stop on the first unmapped access. Compare world indices and transplanted collision against nearby passing exits and the ordinary loaded map. Require supported movement, transfer and no invalid access. The trace does not establish which fault caused the other. |
| P6 landing and dispatch | Matching builds, uncovered push index 20, Beach Hub exit 2 toward Rondo. Both stayed at elevation 181. Index 21 crossed on both. EU/EU index 30, Elf Hub to khathuun_kattwo, missed the transfer even in isolation. | Check selected floor, interaction candidate and input readiness at the press. Compare the US Elf Hub transfer. Preserve the missing Cthulu identities as unresolved. |
| P6 replay timing and return | US/US uncovered push 19 from goblin2_2 to faydark2 and EU/EU 22 from island2 to islcaves_decave2 reached their destinations but missed the scratch return even in isolation. | Compare return scheduling against live roster readiness. Verify the real reverse trigger separately before reporting a player softlock. |
| Story interaction in Gnome Hub | On either matching build run the Gnome Hub and Gothic 1 pair in both directions. Gnome Hub never exited in these trials, including when the hero was within 21–29 units of the trigger on an initial visit. Gothic 1 reached Gnome Hub, then stopped there. | Trace the live value of g_openedCell, selection between the push trigger and nearby Gnome Navigator, and dispatch of setEntra39cc. Verify both directions and retained quest state without granting flags. |
| Beach Hub arrival height | Start in islcaves_rondo, select the first beachhub return with local footing, and use 4800/5700 on US or 5200/6000 on EU. The fixture chose (-632, 664, 1). The game sampled (-632, 664, 179) above the exit near elevation 0. | Compare the selected support surface with the game’s landing adjustment. Check all three placements with the original trigger, then walk from the usual entrance. |
| Timing of interactions | The Des2 to Desert control passed at 4350/5050 on both matching hosts. Changing only the input frames to 4800/5700 lost the return on both. | Check that the destination and player are ready before sending the return input. Do not infer a locked gate from a missed timed press. |
| Return approaches | Filter the detour log by source, target, placement and seed. The remaining cases include Goblin Cave stairs, Khathuun connections, Bronzeht and Frozesea, the Desert and Orc Caves. | Recheck the unsupported endpoints at their actual interaction ranges and walk the remaining routes with actors, blockers and lifts enabled. |

At Beach Hub the second return placement also landed high, at elevation 181 instead of 0. Placement 3 landed at elevation 0 on both builds but did not return even when sampled within 17 units on US and 22 units on EU before the scheduled press. Investigate trigger dispatch independently of landing height. The modeled initial predicates allow both the Gnome Hub and Rondo exits. Their live values at the moment of interaction remain unverified.

### Reading the story log

The 48 trials include four complete control trips, 14 without a crossing, 22 with an outward crossing only and eight with no destination sample before the second press. They deliberately repeat problem routes under different conditions. These totals do not estimate the campaign completion rate.

Each row selects a host, disc and ordered pair. Run con_entry.py with the corresponding RTA ISO, prepared CON directory and `--route roundtrip SOURCE TARGET --roundtrip-at OUT BACK`. For non-default footing add `--near-exit both`, `--near-exit return` or `--near-exit west` as indicated. The first two choose local support at both triggers or just the return. West requests a start 48 units west of each trigger. Use `--return-placement N` with return footing for alternate placements. The runner rejects alternate actions and predicates. The default timing and spawn policy remain unchanged.

Frames exclude the EU host’s 1000-frame boot offset. Distances are in world units from the last sampled hero position before the button press to the selected trigger. Arrival is the first recorded position in the destination. A blank return distance means there was no destination sample before the scheduled return press. Late outward transfers cannot establish a failed return. A pass requires the ordered source, destination and source visits with retained flags and live arrival checks.

### Detour search

Of the 68 arrival and layout combinations per disc without a straight path, 16 had an alternate floor path. These cover Oceanc2 to Ocefloor and both directions between Gothic 2 and Nas. Together with the direct traces this gives 269 of 321 per disc. Of the remaining 52, 24 lacked a supported endpoint lane and 28 had no path in the bounded search. Roadmap coverage still requires interaction and story checks.

The search uses the native floor query on a 24-unit grid with eight directions and a maximum of 4096 expanded positions per endpoint pair. It keeps different elevations separate and checks every segment in both directions with the same width and step limits as the initial traces. Segment counts identify a witness path, not a shortest route.

### Approaching the remaining endpoints

The [approach log](campaign-approaches.csv) covers each of the 52 unresolved combinations per disc exactly once. The native search uses a 12-unit grid and up to 8192 expansions. It checks for floor within 48 vertical units and either within 48 horizontal units of a push trigger or inside an inscribed circle of the authored zone. It found nearby support for 48 combinations per disc. These results do not test actors, movement, gate state or activation.

All four remaining cases per disc start on arrival from Orc Cave 3 in Orc Cave 2, across seeds 0 through 3. The populated descent back to Orc Cave 3 passed from the east on both matching builds. From the north the approach ended outside the allowed vertical range. Use the ladder command below with either side. This tests local access in the fixture layout and leaves the full walk from each seeded arrival open.

### Matching-build placement sweep

The [placement ledger](campaign-placement-checks.csv) supplements the original loader and gap lists. All 137 outstanding non-presentation placements have a visit on a matching build. Of these, 102 passed in complete batches (56 of 68 US, 46 of 69 EU). Another 20 showed arrival and scratch return in incomplete or failed batches. Eight showed arrival only, four had no transfer and three had a fall. Keep all 35 partial results open for verification.

The two in-place automatic zones from Faydark 2 to Faydark 3 and Arena 1 to Elf Hub reached their targets but missed the scratch return on both builds. Recheck the return timing independently of zone activation. EU push index 28 toward khathuun_katone crossed in the eight-placement batch starting at 24 but missed in the six-placement batch with the same start. Compare actor state and timing before treating this as a blocked exit.

Use the host and disc columns with `uncovered METHOD --start RUN_START --count RUN_COUNT` and append `--in-place` for rows marked 1. Group indices are zero-based within each method. A partial batch reports observations from the native visit sequence, never a passing verifier. An arrival requires a live roster and a position within 85 units and 24 vertical units of the destination. A scratch return requires the final sample back near the test hub. The main columns show the last recorded attempt per placement, preferring single in-place tests for zones. Earlier observations in previous_attempts use start/count/in-place followed by the result and batch status. The three fall cases use the original failed batches. Do not run those unattended without a guest fault stop.

Populated push checks retain trigger positions. Script checks use proxy interactions. Automatic zones use test bounds unless marked in place. All seven portals and both Bronzeht to Frozesea zones plus the reverse zone passed with original positions and bounds on both matching builds. For these use `all portal --count 7 --in-place` or `all zone --start N --count 1 --in-place` for N from 4 through 6. Zone origins mark a corner, so the fixture samples supported ground inside the rectangle. These checks bypass story prerequisites and use a synthetic return. Mixed builds, presentation sequences, live gate revisits and full walks are outside this sweep.

## Follow-up across all five acts

The [directional walk results](campaign-walk-checks.csv) record a separate set of 24 attempts on the matching US and EU builds. Four starts had no suitable footing, 14 completed the walk, transfer and scratch return, one reached the destination but missed the scratch return check, one moved too little and four moved closer without crossing. These runs keep the populated push trigger at its authored position with quest prerequisites bypassed. Direction refers to the starting side of the trigger in map coordinates. Progress measures the reduction in three-dimensional distance before pressing the button.

| Act | Follow-up result | Remaining check |
| --- | --- | --- |
| 1 | Both builds walked north-side starts into Goblin1_f0 from Faydark 1. Both walked from Goblin2_2 to Faydark 2. US completed the scratch return. EU missed the hub sample. | Verify the EU return independently of the timed test exit. Keep the leader prerequisite open. |
| 2 | Gnome Hub to Anthill 1 passed from east and west on both builds. The north start passed only on US. Anthill 1 to 2 passed from the east on US. | Repeat the second ladder on EU and inspect displacement near the rim. |
| 3 | Rondo to Beach Hub passed from the west on both builds. Kerriel to Oceanc1 passed from the north on US. EU made insufficient progress. Neither desert approach could stage on the selected floor. | Inspect the Rondo story state and Kerriel's real blessing condition. |
| 4 | Khathuun katone to Elf Hub exit 2 passed from the west on both builds, including the EU scratch return. | Verify progression with the original encounter identities. |
| 5 | Both builds passed the provisional Hate 4 to Hate 2 exit 1 from the east. The west replay made insufficient progress. | Confirm the intended destination marker and air door prerequisites. |

The mixed host/disc builds passed the locked ruins, scout unlock and revisit, Des2 to Desert round trip and Gothic 1 to Gothic 2 round trip through placement 2. Together with matching builds these checks now cover all four pairings. The story round trips retain quest variables and start beside the interactions. They do not demonstrate a walk between the normal arrival and the exit.

Both matching builds stopped at Gnome Hub on the story round trips in either direction with Gothic 1. Starting at Gothic 1 reached Gnome Hub before stopping. Starting at Gnome Hub never crossed. Both initial Rondo story replays stayed in the caves. Later timings reached Beach Hub as detailed in the repair queue. Compare the live prerequisite and player distance at the first missed interaction before modifying any scripts. For reproduction use the existing con_entry.py runner with `--route roundtrip gnomehub gothic1`, `--route roundtrip gothic1 gnomehub` or `--route roundtrip islcaves_rondo beachhub`.

### Return floors

The [native return traces](campaign-return-floors.csv) cover 120 of the 124 direct placements per disc. The Fay2cut and Orc Cave 3 pair in both directions and the two Hate 3 to Air Hub placements lack a physical endpoint on one side. Keep them for script checks. Exit numbers belong to the indicated disc. In particular, the order of Faydark exits differs between discs.

On each disc 253 of 321 arrival and layout combinations had at least one straight two-way floor path to a reverse exit. The 532 candidate pairs per disc include 380 clear traces, 116 needing route inspection and 36 with an endpoint needing review. The reader checks every unit of the centerline and support 12 units to either side. Alternate reverse exits can be in distant parts of a room. A clear trace establishes terrain support only. A miss can indicate a bend, a different floor or an interactive lift.

Both discs had no standalone references to hateex1, hatein1, intro or islcave1 in the indexed world script.scr and objects.ob files. The intro sheet contains ravens and effects, the two Hate sheets have scenery or a door and islcave1 includes encounter actors. Retain them for review of indirect references and engine-driven presentation. No new links were inferred from the presence of a player marker.

## Initial fixture evidence

| RTA host / CON disc | Unique placement fixtures passed | Of these, one-way candidates | Of these, placements with a predicate |
| --- | ---: | ---: | ---: |
| US / US | 70 | 13 | 36 |
| EU / EU | 69 | 13 | 35 |
| US / EU | 13 | 13 | 6 |
| EU / US | 13 | 13 | 6 |

These 165 passes required an ordered native replay, a live hero near the staged destination, a return to the disposable hub and a completed run without unmapped access. Each fixture loads the destination around a selected landing position. The hub is a test exit. It says nothing about the availability of an authored return. For fast automatic zones, the source visit can be shorter than one roster sampling interval. Verify the visit order and destination and hub samples in that case.

* The 13 one-way candidates per pairing comprise two push interactions at authored coordinates, four nearby portal tests, two enlarged automatic zones and five script destinations reached through substitute test prompts. The populated fixtures bypass quest predicates. Original scripts, trigger bounds, ordinary approaches and the intended onward path still need independent verification.
* Both matching pairs passed 19 of the 20 Goblin Caves links in independent starts, including all six entrances. Both also passed the provisional Hate 4 to Hate 2 arrival for exit 1 and the automatic fixtures for exits 9 and 10.
* Both matching pairs kept the ruins locked before the scout event and passed the native quest replay through the first crossing and revisit with oeth01_005 and oeth01_006. A separate populated stick replay moved the hero toward the first ruins door, activated it and reached the second room. The locked Faydark 1 cave replay stayed outside with the prerequisite unset. Its vertical separation leaves the reason for the stop uncertain.
* The [earlier quest tests](campaign-quests.md) remain the evidence for modeled gate states, act handoffs, ending and checkpoint recovery. Chaining the actual outgoing encounters, including the Spider Queen fight, into those handoffs remains open.

## Initial local floor checks

The table below records the original failures. The directional checks above supersede those observations where a later approach succeeded.

On each disc 451 of 451 entry samples and 350 of 383 exit samples had a short two-way lane. The sweep checks fixed geometry once and generated layouts on seeds 0 through 3. It searches for a 72-unit cardinal approach within 32 units of the marker, with 12 units of clearance on either side. The native floor reader checks both directions. A lane does not prove connectivity across a room. A failed search may miss diagonal approaches, vertical triggers or moving platforms.

| Scope | Observation | Follow-up |
| --- | --- | --- |
| Gnome Hub to Anthill 1 | Both matching builds missed the interaction. The west approach is 52 units below the marker. | Check another approach and the vertical interaction range before changing collision. |
| Anthill 1 to 2 | EU passed from nearby footing. US missed. Both west stick approaches moved closer but missed the transfer. | Trace the stratified floor and final distance to the ladder. |
| Orc Cave 2 to 3, Desert to Des1, Khathuun katne and katnn exits to the elf hubs | Local lane review on both discs. Nearby push fixtures passed. | Verify continuous movement with populated collision. Keep the missing Cthulu encounters open. |
| Khathuun katone to Elf Hub, exit 2 | US passed. EU reached the destination but missed the scratch return. | Inspect the arrival and the real onward route. |
| Bronzeht to Frozesea exit 2 and reverse exit 1 | Local lane review on both discs. Enlarged automatic fixtures passed. | Test actual zone bounds and elevation. |
| Goblin2_2 to Faydark 2 | Both reached Faydark 2 but missed the scratch return check. | Compare landing, nearby actors and the actual reverse interaction. |
| Kerriel to Oceanc1 | EU reached Oceanc1 in a batch but missed the scratch return. The isolated replay missed the crossing. | Repeat with the real prerequisite and inspect actor displacement. |
| Faydark 2 to 3, exit 1 | Both nearby fixtures passed. Both short west walks stopped before transferring. | Test a longer approach and check for obstructions. |
| Garden and Hate 4 | The US isolated locked Elf Hub replay fell below the floor. The EU Hatecut locked replay could not stage a west approach. | Retest with the populated story state. Do not classify either as a confirmed campaign softlock. |

Keep the remaining alternate exits, four unlinked sheets, missing actors and unsupported callbacks on the [campaign checklist](campaign-bridge.md). Test real return and onward paths before closing a route. Keep normal writes off and full normal-menu runs in P8.

## Reproduction

Run from the repository root with the local native build, prepared donor roots and player-supplied ISOs. Use a fresh output directory per run. In campaign-gap-checks.csv the last column encodes the arguments after the gap prefix, with three hyphens marking an option. For example, gap-US-US-returns-push---count-6 selects US US returns push --count 6. Indices start at zero within the filtered group.

```powershell
$python = 'engine/tools/portable/python/python.exe'
engine/tools/portable/llvm-mingw/bin/clang++.exe -static -std=c++20 -O2 -Iengine/runtime/include engine/tests/con_crossings.cpp -o engine/build/p5-crossings.exe
& $python -B engine/tests/con_access_lanes.py engine/build/p5-crossings.exe engine/build/con-test-us engine/build/con-test-eu --out engine/build/p5-lanes.csv --returns engine/build/p5-reverse.csv
& $python -B engine/tests/con_detours.py engine/build/p5-crossings.exe engine/build/con-test-us engine/build/con-test-eu --lanes engine/build/p5-lanes.csv --traces engine/build/p5-reverse.csv --out engine/build/p5-detours.csv
& $python -B engine/tests/con_approaches.py engine/build/p5-crossings.exe engine/build/con-test-us engine/build/con-test-eu --lanes engine/build/p5-lanes.csv --pending engine/build/p5-detours.csv --out engine/build/p5-approaches.csv
& $python -B engine/tests/con_gap_test.py EU EU all push --start 51 --count 1 --walk --side east --frames 30 --distance 78 --output engine/build/check-orc-east
& $python -B engine/tests/con_gap_test.py EU EU uncovered push --start 30 --count 1 --output engine/build/check-elf
& $python -B engine/tests/con_gap_test.py EU EU floor push --lanes engine/build/p5-lanes.csv --start 2 --count 1 --walk --side east --frames 34 --output engine/build/check-gnome-east
& $python -B engine/tests/con_gap_test.py US US all push --start 115 --count 1 --walk --side east --frames 38 --output engine/build/check-hate-east
& $python -B engine/tests/con_gap_test.py US US returns push --count 6 --output engine/build/check-caves
& $python -B engine/tests/con_gap_test.py EU US oneway zone --output engine/build/check-zone
& $python -B engine/tests/con_gap_test.py US US gates push --start 5 --count 1 --walk --output engine/build/check-door
& $python -B engine/tests/con_gap_test.py EU EU floor push --lanes engine/build/p5-lanes.csv --start 2 --count 1 --output engine/build/check-anthill
& $python -B engine/tests/con_gap_test.py US US locked push --start 0 --count 1 --output engine/build/check-lock
```

For the scout replay use the existing con_entry.py runner with the host ISO, matching CON root and either `--route locked ruinint1 ruinint2` or `--route quest ruinint1 ruinint2`. The separate walk option requires at least 20 units of measured progress toward the marker before activation. Unsupported west starts fail during setup.
