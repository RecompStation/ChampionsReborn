# Champions of Norrath campaign bridge

## Active roadmap

### Visual and gameplay parity

- Restore missing or incorrect NPCs, enemies, equipment attachments, cosmetics and animations.
- Match lighting, fog, environmental effects, cinematics and dialogue timing.
- Correct HUD, minimap, quest markers, item comparisons, sockets and loot effects.
- Resolve specific campaign differences in encounters, quest triggers, travel and rewards. Preserve original balance and actor identities.

Start with the [Ocefloor NPC, Lava2 wizard and Hatecut trigger notes](campaign-gap-results.md). These are open questions until reproduced.

Handle Linux, Steam Deck, multiplayer stability, save recovery and other testing as issues arise. Keep full campaign runs and test matrices off the active roadmap. Return to Arms remains the main supported campaign and Champions of Norrath remains experimental.

<details>
<summary>Historical plans, test evidence and reproduction steps</summary>

The checklists and release instructions below describe earlier milestones. They are retained for troubleshooting.

### 0.4.0 local review

Return to Arms is the main supported campaign. Champions of Norrath is experimental. Continue with targeted tests of shared systems and exceptions across regional pairings. The US/US normal-menu route is paused in the Forest Ruins of Faydark after the gate and restart checks. Retain the post-gate save. A full run to credits, two physical PCs, Steam Deck checks, optional polish and Hardcore are deferred. Linux gameplay remains unverified.

See the [Act III reproduction and regional checks](campaign-parity.md#040-candidate-checks) and the [migration record](universal-saves.md#040-upgrade-rehearsal). Keep the two local setups unpublished pending review. Do not record a release in the content history.

### P8 cross-region CON multiplayer (implemented, local matrix passed)

1. Native CON uses a shared online simulation. US and European RTA and CON discs can be chosen independently. The launcher checks the local room revisions. Compatible guests acknowledge the selected campaign automatically.
2. All 16 ordered two-player combinations and a room containing all four builds passed on the Windows local relay. Mixed RTA without CON passed separately.
3. Mixed clients verified skill casts, summons, chat, a joint checkpoint, guest solo reload and online host resume after reversing CON editions. All save checks used disposable libraries.
4. Regional archive, dialogue timing, item, script, quest and floor path checks passed separately. See [test details](campaign-parity.md#native-sessions).
5. The [Act II trials](campaign-parity.md#native-sessions) covered a guest gem drop, host pickup, joint overwrite and cold guest reload. Act III checkpoint loading passed after the archive fix. Follow up with ordinary combat loot, the forest gate, procedural transfers and reconnect during a write. Keep separate PCs, Linux gameplay and Steam Deck gameplay open.

### Universal save browser before P8 � steps 1�6 complete

1. Back up each existing library and validate its worlds without modifying the originals.
2. Keep character imports independent from campaign visibility. Never present an import placeholder as a completed world.
3. List saved worlds from both campaigns with paging, party and location. Keep unavailable CON entries visible.
4. Select the matching campaign, resources and save layout before restoring the selected world. Protect other campaigns on overwrite.
5. Retire the indirect Characters menu. Keep imports available from character creation.
6. Exercise reboot, overwrite, cross-region and existing-world recovery on disposable libraries. Resume P8 only after these checks.

**Verification.** Backed up and validated the original library with 13 heroes and 11 worlds (10 RTA and Salogeo's CON Kelethin save). The old card view hid saved worlds behind an import placeholder. On disposable copies the native local browser paged through all 11, restored Salogeo, created a twelfth world, and reopened CON from US to EU and RTA from EU to US after restart. Tested overwrite, cancel, missing CON content, normal imports and the former copy option (retired before 0.4.0), and first saves on blank cards. Both builds passed pending-kill recovery. See [controls and recovery](universal-saves.md).

**Next - P8 targeted checks.** Start with [shared systems and campaign exceptions](#p8-targeted-checks-and-release-acceptance). The five repair passes and save browser checks are complete. The US/US normal route is paused at the Forest Ruins. Preserve the post-gate save below for regression tests. Keep the separate-PC check deferred, use disposable libraries, preserve original balance and exact actor identities, and do not publish.

| Order | Work | Evidence required |
| --- | --- | --- |
| 1 | Actors and behaviour | Resolve Khathuun Cthulu, Lava2 g_wizard and Ocefloor NPC bindings. Check donor-specific enemy parameters, visible models, activation, combat and death. Report any missing source identity explicitly. |
| 2 | Scripts and progression | Trace Hatecut TestLocation, dialogue, prerequisites, boss callbacks, rewards, revisits and all four act handoffs. Verify the four unlinked sheets before adding any connection. |
| 3 | Rendering and animation | Sweep visibility, equipment attachments, clip selection, effects and cinematic presentation. Verify changes against native frames. |
| 4 | World generation and navigation | Check generated layouts, floor support, alternate exits, landings and return paths with populated collision. |
| 5 | Saves and multiplayer | Check pending deaths and rewards, confirmation races, online campaign loading, disconnects, recovery, ownership and rejoining. Verify independent campaign saves. |
| 6 · Deferred | P8 final acceptance | Reserve one full campaign run for final testing. Retain hardware, installation and independent RTA checks. Do not publish. |

### Evidence from the five repair passes

1. Both host builds now run the original Cthulu methods and use donor Badger parameters in CON. All four host/source combinations showed damage, death and supported movement in the Khathuun reproduction. Both native frame captures show the textured creatures. The EU radius constant is 24 bytes before its jump table, compared with eight on US. The staged image is checked for both host and source. Keep the unnamed Ocefloor NPC flagged. Lava2 uses the source wizard model and clips, with no invented dialogue.
2. Both script suites checked 132 transfer operands, 36 gate placements, 23 return placements and 18 automatic cinematic callbacks per edition. The tests now distinguish the Act 5 handoff from the conditional Hatecut return. The marker's live activation remains unverified. See [source exceptions](campaign-gap-results.md#current-repair-evidence).
3. The equipment suite built 84 race/class combinations per host. Both Kelethin prompt and HD/classic comparisons passed. This does not certify every clip or the elevated Lava2 wizard in the actual cinematic.
4. All four population sweeps covered 71 layouts, including the seven recovered containers. The two route audits agree on 309 floor paths. Retain the separate live approach and return exceptions in the [gap report](campaign-gap-results.md).
5. A pending kill now delays the save browser with a visible, cancellable message. The host can now load a CON checkpoint in the native lobby. Both local pairs restored Kelethin with two players. Universal library tests include interrupted publication, retry and rejoining with changed quest state. See [checkpoint details](campaign-parity.md#follow-up-before-p8-acceptance) for reward attribution and remaining network evidence.

All four RTA/CON pairings cleared the village and reached the wood elves with permanent saving enabled in isolated profiles. The US/US imported hero cleared the Goblin Caves, met the commander in Greater Faydark, opened the forest gates and entered the Forest Ruins both before and after a cold reload. Keep the [P5 accessibility exceptions](campaign-gap-results.md) and [P7 checks](campaign-parity.md) open until retested.

P1 and P2 established asset and loader coverage on both discs. P3 populated travel and [P4 quest and event replays](campaign-quests.md) provide a working baseline with open exceptions. Ten disposable checkpoint trials passed across the five acts. Preserve the B1-B100, S1-S20 and N1-N3 work, including Reborn character creation, Universal imports, controls, HUD, combat and the Kelethin route. Keep the original balance and exact encounter identities. The primary development launcher enables permanent CON saves with verified generation backups. See the [four-disc audit](campaign-bridge-audit.md) and [universal saves](universal-saves.md).

| Pass | Work and completion criteria |
| --- | --- |
| P1 · Assets | Inventory both regional discs by logical asset and source archive. Import all five acts through shared RecompEngine readers. Track geometry, texture variants, collision, models, rigs, animation, text, speech, sound, cinematics and script data independently. Record missing references, failures and explicit fallbacks. Decode tests alone cannot certify in-game visuals. |
| P2 · World | Map the level graph, assemble procedural rooms from shared rules, and resolve entry points, collision, transitions and portals. Add developer-only travel inside Reborn using its active character, camera and loader. Use disposable state, preserve the window and keep debug travel out of normal progression. Check every destination and return route on both hosts. |
| P3 · Reborn systems | Exercise existing character creation and imports throughout CON, including unrestricted race/class combinations, expanded skills, level cap, gear, loot, inventory, shops, input, parties and settings. Map donor-specific actors and effects through shared systems. |
| P4 · Campaign | Bind quests, scripted encounters, dialogue, cutscenes, bosses, rewards and transitions from opening to ending. Test dependencies and revisit state. Track unsupported script calls by frequency and affected worlds. |
| P5 · Campaign accessibility | Verify loading, movement, usable exits, return paths and progression dependencies for every playable area across Acts 1-5. Record presentation-only areas separately. Use independent in-game checks with disposable state. |
| P6 · System-wide fixes | Group failures by cause, repair shared RecompEngine and Reborn systems first, and retest affected content across acts and regions. Track genuine content exceptions separately. |
| P7 · Gameplay parity | Check CON behavior alongside Reborn features, including imported heroes, equipment, custom classes, skills, controls, HUD, settings, parties and co-op. Preserve authored balance. Verify cross-campaign saves and recovery in disposable libraries. |
| P8 · Final acceptance | Run targeted checks across all four US/EU pairings. Reserve one normal-menu campaign through credits for final release testing. Verify localisation, devices, platforms, clean installs, save migration and recovery, local parties and remote co-op. Recheck RTA independently. Prepare release evidence without publishing. |

Fix blockers to the current pass immediately, especially crashes, data loss or missing dependencies. Record isolated polish issues with a reproduction and defer them. Run the normal launcher as the gameplay authority. Automated readers and disposable replays supplement it. Ship code and metadata only. Players supply their own discs.

### Existing coverage and open checks

**P6 repair pass complete for the documented reproductions.** See [results and limits](campaign-gap-results.md#p6-shared-repairs-and-p5-retests). P5 stays open for ordinary campaign access checks. [P7 parity](campaign-parity.md) is in progress. Keep outstanding content exceptions visible. Reopen P6 for any new shared failure. P8 retains one full run for release acceptance.

The connected five-act loader route is verified in developer mode. Keep the 54 developer round trips per region as a loading regression check. Track actual quest activation separately from the [regional connection checks](campaign-routes.md).

1. **P2 · Connect the world.** Use the 98 known directed connections as the starting checklist. Record the source, exit, destination, expected arrival and result on each host. Classify one-way transfers, presentation sequences and quest dependencies.
2. **P2 · Restore travel interactions.** Exercise doors, ladders, stairs, elevators and portals in Reborn. Check that each approach selects the correct entrance and that intended return routes work.
3. **P2 · Verify movement.** Walk the generated room connections, check elevation and clearance, and resolve the 17 unmatched openings per default regional layout. Record any blocked route before moving on.
4. **P3 · Populate all five acts.** Place enemies, NPCs, loot containers, breakables and other interactive objects through shared Reborn systems. Verify their positions and behavior in game.
5. **P3 · Verify Reborn features.** Run the [Reborn options checklist](#reborn-options-checklist-for-con) with new and imported heroes across the campaign.
6. **P4 · Activate campaign scripts.** Bind quest conditions, dialogue, quest items and rewards. Retest gated exits with the required state and verify changes survive revisits. [Script coverage and regional replays](campaign-quests.md) cover all 36 placements, including 34 conditional placements exercised with donor callbacks. Both regional hosts passed the scout revisit, heart, key, gold, ruby and ruby hand-in checks. Keep modeled prerequisites separate from native gameplay evidence.
7. **P4 · Restore story events.** Exercise scripted encounters, bosses, cinematics, audio and act transitions through the ending. [Native event replays](campaign-quests.md#native-story-and-transfer-replays) cover 18 triggered scenes, four handoffs, the Act III–V outgoing sequences, the US Ant Queen defeat and gated exit, the opening and both endings. Both builds passed the weapon callback through Innoruuk's defeat and victory narration with a copied level 23 hero. Test starts and outstanding encounter exceptions are detailed in the linked report. The continuous route is P8.
8. **P4–P5 · Verify persistence.** [Ten disposable native trials passed](campaign-quests.md#five-act-checkpoint-tests), one checkpoint per act on both matching regional builds. Each recovered the saved position, separate unfinished CON and RTA worlds and the updated shared hero after a simulated interrupted write. Retain these tests alongside normal-menu acceptance.

### P5 accessibility baseline

**Mapping complete. [In-game gap checks](campaign-gap-results.md) are underway.** The [accessibility map](campaign-accessibility.md) and [exit checklist](campaign-exits.csv) reconcile 98 directed world pairs with 186 placed exits per CON disc across four layout seeds. The checklist has 744 host/disc/exit combinations. Of 71 area instances, 64 belong to the five act graphs, one handles act transfers, two handle selection and four have no travel references. Keep these four under review.

All 13 potential one-way placements transferred in disposable fixtures on all four pairings. The [directional replays](campaign-walk-checks.csv) cover selected approaches in every act. The ruins scout replay and two story round trips passed across all four pairings. The [P5 repair queue](campaign-gap-results.md#p5-repair-queue) records the Gnome Hub interaction stop, Beach Hub height mismatch and timing-sensitive returns across 48 story trials. Native terrain checks now find a direct or [alternate floor path](campaign-detours.csv) for 269 of 321 arrival and layout combinations on each disc. A [closer terrain check](campaign-approaches.csv) found footing near a trigger in 48 of the other 52 cases per disc. The Orc Cave descent passed from the east on both matching builds. The [placement checks](campaign-placement-checks.csv) now record attempts at all 137 outstanding matching-build gameplay placements. The [first P6 repair](campaign-gap-results.md#p6-shared-repairs-and-p5-retests) moved decorative torches to native rendering. All three previously failing Faydark placements passed in isolation. The [cinematic revisit checks](campaign-gap-results.md#first-visits-and-return-timing) passed in Gnome Hub and Beach Hub on matching US and EU builds, both after Start and after waiting for the opening scene. They use a temporary setup prompt on the first visit and the original exit area on the second. The walks from the cinematic landings remain open. The [landing and exit checks](campaign-gap-results.md#landing-height-and-shared-exit-actions) passed the Beach Hub and Elf Hub return walks from authored arrival coordinates on both matching builds. Keep the two covered Beach Hub placements separate from the accessible entrance. The shared test loader now handles the seven longer Elf Hub callbacks. The [shared packet fix](campaign-gap-results.md#shared-packet-handling-and-the-kelethin-shop) removed the shop fault on the recorded US/US route. Both matching isolated shop tests passed. Keep P5 open for normal-route retests of the [reported stops](campaign-gap-results.md#p5-repair-queue). Check onward travel with the real callbacks, locked and unlocked states and revisits. The graph alone cannot establish a softlock. Reuse the 88 matching-host loader results per disc only for their selected placements. Keep observations from new runs separate from the generated baseline.

### Work in priority order

1. **P5 - Map accessibility.** Reconcile the 98 directed world pairs with the placed areas, alternate exits and procedural layout variants. Reuse the existing loader results. For each host and CON edition record the area, entry, exit, required state, evidence and outcome. Separate loading, walking, interaction, quest activation and return checks. Mark one-way links and presentation sequences explicitly.
2. **P5 - Test the gaps.** Start with routes where only a loader or callback passed. Approach doors, lifts, ladders, stairs and portals on foot, check collision and arrival position, then verify the intended return or onward path. Check gates before and after their prerequisites, including revisits, act handoffs and the ending. Use disposable in-game starts to reach later acts independently. Record missing actors, blocked routes and untested conditions. Close P5 when every area and required link has a recorded result or a reproducible blocker assigned for repair. Keep blocked routes open until retested.
3. **P6 - Repair shared systems.** Group visibility failures by actor registration, mesh, material, attachment, animation and culling. Compare affected and working actors across areas before changing individual assets. Apply the same approach to terrain, collision, movement, AI, combat, scripting, equipment, UI and audio. Prioritize crashes, invalid memory reads, save risks and progression blockers. Retest all affected routes and representative unaffected RTA content. Keep missing identities in the unresolved report without substitutes.
4. **P7 - Verify parity.** Run the [Reborn options checklist](#reborn-options-checklist-for-con) with new and imported heroes. Check inventory, vendors, loot, skills, dialogue, bosses, cinematics, input, settings and multiplayer. Test checkpoint recovery around transitions and pending death callbacks. Verify that an updated hero can resume each separate campaign with the correct world state. Resolve remaining exceptions that block progression or corrupt data.
5. **P8 - Verify shared systems and exceptions.** Use the sequence below. Keep the normal campaign route as a final integration check.

### P8 targeted checks and release acceptance

1. **Review implementation gaps.** Reconcile [P5 failures and missing evidence](campaign-gap-results.md), [actor coverage](campaign-population.md), [story exceptions](campaign-quests.md) and [P7 parity](campaign-parity.md). Group open items by shared cause. Distinguish missing implementation, reproduced failures and untested content. Repair crashes, save risks and progression blockers first. Keep a reproduction and a passing comparison for each shared fix.
2. **Expand automated coverage across Acts I-V.** Reuse the [exit checklist](campaign-exits.csv) and existing in-game replays across all four host/disc pairings. Prioritize unverified branches, entry points, return travel and act handoffs. Check loading, player control, interaction and resulting quest state separately. Retest affected paths and an unaffected RTA case after each shared fix. Record the build, pairing, fixture, expected result and actual result. Keep staged checks separate from ordinary campaign evidence.
3. **Check unique encounters and presentation.** Target bosses, conditional scripts, one-way transitions, cinematics, alternate endings and the loss path with focused replays. Verify the expected actor, trigger, reward and next objective. Compare representative scenes for visibility, animation, lighting, fog, dialogue timing, HUD, minimap and quest icons. Fix shared rendering or gameplay behavior first. Track genuine content exceptions individually.
4. **Verify persistence across boundaries.** Save and cold-load on both sides of act transitions. Check party, checkpoint, quest flags, unlocked exits and one-time rewards. In local play, save CON in Act III, import the linked hero into RTA, progress and save, then resume CON. Advance and save in CON and resume RTA. Check the same hero ID, latest level, XP, skills, gold and portable equipment in each direction. Keep each world's position, objectives and campaign-only items separate. Use ordinary Import only. Verify that existing duplicates remain independently playable.
5. **Deferred beyond experimental 0.4.0.** Complete one continuous normal-menu campaign on a documented pairing from character selection through credits. Use ordinary combat, death recovery and save/resume, with no developer travel, injected quest state or combat assistance. Record the build, pairing, hero, saves and last verified action. Keep platform, installation, localisation, migration, multiplayer and independent RTA checks open until verified. The separate-PC check remains deferred. Prepare evidence without publishing.

### P8 normal-menu playthrough evidence and resume point

**US/US imported hero.** The Windows runner accepted a copy of a level 24 Dark Elf Shadow Knight through the normal Import screen. Kelethin saved and cold-loaded at (−1271.78, 629.36, 60) with the same hero ID, level, race and class. Repeat with `engine/tools/portable/python/python.exe -B engine/tests/con_road_checkpoint.py RTA_US_ISO PREPARED_US_CON_DIRECTORY --import-from ISOLATED_UNIVERSAL_DIRECTORY`. Use an initialized test library containing one matching hero. The replay copies the character and settings into a fresh library and leaves the source untouched. A separate ordinary controller replay cleared all 32 goblins and displayed the elevator confirmation. Character attack timing changes the route across the bridges.

**Cleared village restart.** Add `--clear` to the imported hero command to run the longer controller recording. It depends on the tested equipment and attack timing. The hero saved at (−1280.21, 674.60, 61) after clearing the village and returned to exactly that position in a new process. The restored quest counter was zero at frame 5900. Thareil played `thar01_006`, the elevator loaded Lesser Faydark and the wood elves played `iurd01_001`. The title screen and game used a disposable library throughout.

**US/US death recovery.** After a cold load at the Lesser Faydark torch the level 2 Iksar reached the second checkpoint, triggered the forest encounter, died and respawned near (4706, 3054). The encounter cinematic replayed on subsequent approaches. The checkpoint recovery is verified, the leader defeat and ladder remain open.

**Permanent save milestone passed on Windows.** Run `engine/tools/portable/python/python.exe -B engine/tests/con_road_checkpoint.py RTA_US_ISO PREPARED_US_CON_DIRECTORY` with the native US runner. The level 2 Iksar returned from the wood elves to cleared Kelethin, spoke to Nenmar and descended again. A normal save at the Lesser Faydark torch survived process exit. The next process loaded the same `faydark1` campaign at exactly (3154.41, 2034.75, −135.00), without changing the save generation. This uses a fresh test library. See [P7 save checks](campaign-parity.md#permanent-save-checks) for the four regional combinations at the village.

The fresh level 2 hero remains at the entrance fight. Continue the separate imported run below with original balance.

**US/US Act I, Greater Faydark.** On Windows, the isolated level 24 Dark Elf Shadow Knight (Salogeo) resumed cleared Kelethin, met the wood elves, cleared the entrance fight, descended through the mines and defeated Skarlen. The portal back to Kelethin and the lift to Lesser Faydark led to the open road. The game saved four additional worlds and restored Greater Faydark at (-3818.68, 6199.70, -120.00) after restart. The entrance save is preserved locally in `engine/build/salo12/Universal`.

**US/US river briefing and return.** Salogeo recovered at the entrance after dying, passed the ambush and fire beetles, fought through the forest and saved in a new slot at the second torch (-2571.56, 2809.85, -137.00). The standard Windows runner reproduced this from the entrance using the local controller recording `engine/build/salo19/walk.pad`. Some orcs were active again after death. This is a route check, not an assertion that every enemy stayed dead.

- From the second torch the normal approach triggered the gate scene and six voice cues from `koai01_003` through `iurd01_004`. Control returned and the player walked back to the torch. A seventh slot saved the briefing. A new process restored the position and the gate could be approached again without repeating the introduction. No developer travel, injected state, assisted combat or balance changes.
- Recheck with `engine/tools/portable/python/python.exe -B engine/tests/con_road_checkpoint.py RTA_US_ISO PREPARED_US_CON_DIRECTORY --river-from engine/build/salo19/Universal`. The input is the isolated six-slot library before the briefing. The two recordings use Load Saved Game in separate processes.
- Presentation issues remain open. The elves have missing torso and leg surfaces at the gate and the last subtitle line can extend below the captured picture. See local captures `engine/build/salo18/frame_76286.ppm.png` and `frame_77736.ppm.png`. Check character equipment and subtitle layout across scenes before considering local fixes.
- The post-briefing save remains available in `engine/build/salo18/Universal` at (-2501.00, 2760.20, -132.00).

**US/US Orc Caves entrance.** Salogeo followed the road through the patrols and used the Enter Orc Cave prompt in Greater Faydark. The first cave (`orccave1`, `innovat1`) loaded with no developer travel. The route runs past enemies and does not certify a full forest clear. At the first cave torch, New Save created an eighth world for the same hero. Load Saved Game in a new process restored (-52.42, -528.33, 5.00). Local captures in `engine/build` show the entrance (`salo36/frame_06089.ppm.png`) and restart (`salo37/frame_02750.ppm.png`).

- Repeat with `engine/tools/portable/python/python.exe -B engine/tests/con_road_checkpoint.py RTA_US_ISO PREPARED_US_CON_DIRECTORY --orc-from engine/build/salo18/Universal`. Use the exact isolated seven-slot starting library. Patrol positions and movement can differ with a different save.
- Follow-up for shared collision testing. One approach during combat left Salogeo wedged among rocks near (1540, 3140) despite changing directions. Local inputs `engine/build/salo31/combined.pad` and capture `engine/build/salo31/frame_16864.ppm.png` document the attempt. The road remains passable via the open bend. No collision or balance changes were made.
**US/US Orc Caves and forest gate.** Two normal-input branches start from separate copies of the same eight-world first-floor save (local `engine/build/salo36/Universal`, generation `1798375537595390400`). Both play Elgoain's two speech cues, then take the stairs. No developer travel, injected state, balance adjustments or encounter substitutions. These runs check progression, not a full enemy clear.
- **Second-floor save.** Run `tests/con_road_checkpoint.py` with the US RTA ISO, US CON assets and `--depths-from build/salo36/Universal` from `engine`. New Save at the second torch in Orc Caves 2 adds world nine. A fresh process loaded Salogeo at (-4128.62, -547.30, 5.00) in `innovat2`. The disposable library in `build/salo45/Universal` is a pre-gate fallback.
- **Gate branch.** Use `--gate-from build/salo36/Universal` instead. The inputs diverge at frame 19430, taking the stairs directly. The first approach returns to the floor entrance during combat. On the retry, Square at frame 50010 opens the gates. The scene goes from `boar1` to `fire4` and back to `boar1`. Local capture `engine/build/salo49/frame_53415.ppm.png` shows the instruction to return to Greater Faydark. Dismissing it restores movement. A separate first-approach interaction also worked (`engine/build/salo50/frame_37190.ppm.png`).
- **US/US gate persistence.** Salogeo returned through Orc Caves 2 and 1 to Greater Faydark. New Save at the river torch added a ninth CON world at (-2535.54, 2771.60, -132.00) and preserved the previous eight world records. Both continuing immediately and restarting via Load Saved Game allowed Square at the forest gate to enter the Forest Ruins of Faydark (`faydark3`, `fay3`). Both reached (5960.52, -3341.71, -120.00). The exit's `returncfdb` condition checks `oc_openedGates`. This tests passage through the gated exit, not just the objective text. Local captures under `engine/build`: `salo51/frame_97628.ppm.png` before restarting, `salo53/frame_05388.ppm.png` and `salo53/frame_07124.ppm.png` after restarting.
- **Replay.** From `engine`, append `--return-to-forest` to the above `--gate-from build/salo36/Universal` check. The original shorter gate check remains available. The extended run uses `forest-return-rta.pad.inc` after the gate sequence and `forest-gate-reload-rta.pad` in a fresh process.
- **Paused US/US route for regression or final testing.** Copy the intact post-gate generation of `engine/build/salo51/Universal` (local generation `1798378275111337200`) into a fresh disposable library. Replay `engine/tests/forest-gate-reload-rta.pad` and continue from frame 7125 inside the Forest Ruins. The ninth save is in Greater Faydark. A Forest Ruins save and the rest of the continuous campaign through credits remain unverified.

- Replay with `engine/tools/portable/python/python.exe -B engine/tests/con_road_checkpoint.py RTA_US_ISO PREPARED_US_CON_DIRECTORY --greater-from engine/build/p8field14/Universal` using the verified cleared-village fixture. The earlier `--clear` recording drifted before the savepoint on a repeat import. Keep the verified fixture for this route.
- The completed quest told the player to advance but the host skipped all six named collision barriers in the scripted deletion. CON now lets the existing command remove targeted Blockers through their native destructor. A separate US approach before quest completion remained blocked. EU/EU passed the road transition from a copied US post-quest Kelethin save only. This does not establish a full EU run.

Run `./Tests/Test-Kelethin.ps1 -Automated -HostRegion USA -DonorRegion Europe -Arrival campaign`, varying each region independently. These are regular `ps2run` controller replays from power-on using a fresh disposable card. They supply no imported hero, developer travel list, checkpoint or quest state.

| RTA build | CON archives passed | Village clear observed | Last verified action |
| --- | --- | --- | --- |
| rta (USA) | USA and Europe | Frame 25,500 | Reached the Lesser Faydark wood-elf scene by frame 32,300 |
| rta-eu-101 (Europe) | Europe and USA | Frame 20,900 | Reached the Lesser Faydark wood-elf scene by frame 27,000 |

The level 1 Iksar named "a" entered from the Campaign menu, defeated all 32 goblins, reached level 2 and returned to Thareil for `thar01_006`. All four replays took the lift, approached the southern roadblock in `faydark1` and played `iurd01_001`.

* The normal loader now mounts 60 additional fixed slots alongside Kelethin, Lesser Faydark and the three original goblin cave floors. The staged transfer graph reaches every fixed slot from the forest. This checks identifiers, portals, floor links and SCR operands. Conditions, collisions and active gameplay can still prevent progress. The Act V death callback uses the same victory handoff as the isolated replay.
* The CON disc supplies the Orc Leader run and state methods. Reborn supplies the creature pool, damage, animation, rendering, slam and drops. All four placements are staged. The [isolated defeat check](campaign-quests.md#native-story-and-transfer-replays) passed on all four pairings with a disposable copy of a level 23 hero. Verify collecting the plans and advancing the quest on the continuous route. Check boss meter and music separately.
* Campaign speech now reads one clip at a time. Both regional banks passed stereo output checks for five introductions and both endings against their mounted CUTs on both host layouts. Each matching pack passed 492 caption lookups. These checks do not show that every scene triggers during play.
* US/US field diagnostic on the Windows native runner — `./Tests/Test-Kelethin.ps1 -Automated -HostRegion USA -DonorRegion USA -Arrival faydark`. This extends the normal `campaign` recording with controller input only. The same Iksar returned by lift to cleared Kelethin, bought two healing tonics from Nenmar, descended again, activated two forest checkpoints and recovered from deaths near each one. Check the captures at frames 129521 and 133400 and the cave approach at 135090. The P6 retest passed the former invalid read at frame 100547 and reached the leader encounter. The diagnostic still fails on any unmapped access. No permanent save was created.
* Keep the authored `GoblinLeader1` variant in the forest and cave placements. Unnamed minibosses use the disc's 15 `MBGoblin` entries with a reproducible placement seed. Both regional staged forest and cave callback checks passed. The normal US/US replay showed Vekkis Plaguebringer at frame 140636 with both badgers attacking. The level 2 hero had 49 maximum HP. The leader had 513–580 and the badgers 357–426 across retries. CON selects a specific Lesser Faydark parameter set in its Badger constructor. RTA uses its own monster balance data. No stats were overridden. Verify the gate through combat separately.
* Defeat the forest leader, enter and clear the goblin caves, return with the armor, then follow the Greater Faydark route. Check every later act handoff. Preserve exact identities and keep unresolved entries visible in `campaign-unresolved.json`. Current exceptions include the missing host archive for Lava2's g_wizard, Ocefloor's anonymous NPC group, 18 Khathuun Cthulu groups and Hatecut's TestLocation death callback. Generated rooms use native torch fixtures. The authored opening packs retain guest torches for consistent spawn order. No substitutes, granted items or forced quest callbacks.
* The [full campaign checkpoint replay](campaign-quests.md#full-campaign-checkpoint-replay) passed on both matching builds with separate disposable libraries. Both saved 29 living goblins, restored 29 and recovered the same active quest count and hero revision 2. First positions after reload matched the save exactly (US −1271.91, 629.77, 60 and Europe −1272.11, 634.74, 60). This replay stops at the first savepoint. The [pending death replay](campaign-quests.md#pending-kill-attribution) now waits for the original kill credit on both builds.
* Verify death recovery, save/resume across transitions, the ending and regional repeats through the normal launcher. Keep disposable checkpoint results separate. For the opening replay with a built asset directory use `con_entry.py RTA_ISO DONOR_INDEX --arrival campaign --prepared ASSET_DIRECTORY`. The test writes only to its own Universal folder.

### P1 evidence and P2 starting map

The shared terrain writer can page a WORLD sheet within the native reader's memory budget. All 58 logical sheets on each disc passed with the default texture variant, including the legacy texture format in `elfcut`, `hateex1` and `hatein1`. These sheets include staging areas and unassembled room templates. The separate bank sweep exercised all indexed sector textures. Counts below include repeated archive entries, especially on the EU disc.

| Reader check | US | EU |
| --- | ---: | ---: |
| Native terrain pages | 259 | 248 |
| Textured placements | 234,016 | 218,172 |
| Collision patches with cell and sample bounds checked | 174,283 | 163,065 |
| Terrain banks / texture entries | 14,779 / 650,820 | 14,006 / 610,677 |
| Textured models / untextured fallback | 1,803 / 5 | 3,415 / 10 |
| Standalone textures / blank placeholders | 614 / 2 | 1,173 / 4 |
| Rig clips / zero-bone test clips excluded | 3,715 / 1 | 7,382 / 2 |
| Scripts / cut timelines | 58 / 566 | 59 / 573 |
| Dialogue tables / indexed voice ranges | 118 / 479 | 125 / 481 |
| Sound headers | 3,714 | 7,289 |

The EU index has two copies of `actintro`. Both discs passed the 901-export story exercise and speech probes including Faydark and Hate. Voice lookup now follows the room's containing archive. Cave arrival replays passed with both Reborn hosts and both donor regions. These replays redirect the lift for the test.

The travel inventory preserves raw destination expressions, portal positions and incoming player markers separately. Both discs have the same 93 directed script pairs and seven portal pairs, totaling 98 distinct pairs. Ignoring quest conditions, 52 sheets have a chain from Kelethin. Classify `intro`, `kelsel`, `kelsel2`, `hateex1`, `hatein1` and `islcave1` before treating any as missing gameplay. Never infer an exit from an arrival marker.

#### P1 material and equipment review

The previous inventory overcounted missing images by treating small textures with zero padding as blank. The report now uses the same header and payload check as the importer. Only `firegate`, `lockfire`, `dusttest`, `hategate` and `hateinto` use material zero. Both EU archive trees contain them. No other archive supplied a nonempty same-name texture. Preserve these meshes for the effects pass and check them in context.

Each cache tree contains 3,686 armour bindings in each of two detail sets and 3,869 weapon-cache bindings. Look up equipment by archive, family and variant. Respect the declared texture transfer length inside each sector allocation. Nine armour images previously read into padding. For two malformed meshes the importer reads the matching mesh and image together from the other cache in the same tree. These are `eqcache/wem_lethhelmet/24` and `eqcache2/bf_chaingloves/21`. Check their fit and detail in gameplay. Reborn characters keep using their host equipment. Both host hero tests passed with 12 equipped models and seven classes. Cache coverage does not verify every item mapping or attachment in a live scene.

All indexed SCR files are accounted for. The isolated export tests observed 64 of 74 distinct US service names and 65 of 75 EU names. The ten outside that exercise are `countLiveObjects`, `endMusic`, `loadCheckPoint`, `networkMode`, `reapEnemies`, `saveDone`, `saveGame`, `setHitPoints`, `stopFollowingPath` and `stopFollowingPlayer`. Exercise their conditional paths in P4. The test interpreter can queue requests without a live host handling them. This is neither full script recompilation nor gameplay acceptance.

#### P1 placement and dialogue review

Both regional sweeps resolved the mesh, image and named or same-name animation for objects with an explicit `lumpname`. The native reader sampled each distinct animated combination at the first, middle and final frame. The US scan covered 3,752 placements, 3,134 clip references, 87 animated combinations and 58 static ones. The EU scan covered 3,688 placements, 2,962 clip references, 92 animated combinations and 64 static ones. The wounded Wood Elf's hurt and talking clips lack the final joint used by the mesh. The importer attaches those weights to the parent only when a complete same-archive skeleton confirms the entire shorter hierarchy and bind offsets. Verify the result visually in `orccave1`. Generated groups are covered separately below.

The native entry text importer now reads structured DBIN subtitle and choice fields. Cross-region replays in both directions verified five guard greetings and Leithkorias in the game window. The US replay walks into range before speaking. All 455 distinct labels resolve in English. The US German table falls back to English for two keys. The reader checked 502 US and 509 EU rows, including zero-choice cinematic rows, and all named condition and action callbacks resolved.

All 482 US and 1,443 EU indexed mono speech records decoded, including repeated entries. The dialogue reader selects French or German EU tracks with English fallback. Of the dialogue rows, 25 US and 30 EU have no matching mono key. The reports list these separately, including stereo narration.

#### P1 native dialogue audio

The launcher stages 48 recorded rows from Kelethin and Lesser Faydark in a temporary local speech bank. Ten soldier rows across those two areas retain subtitles only. The native host follows the active DBIN row, matching the original quoted subtitle and voice fields. It sends mono speech through Reborn's stereo mixer and stops on dismissal. CON offsets stay out of RTA stream tables.

Windows native replays verified Thareil's warning and reply on all four host/donor combinations and Leithkorias on both cross-region combinations. The EU donor supplied French for the EU Thareil run and German for the US Leithkorias run. English was also tested. Run `./Tests/Test-Kelethin.ps1 -Automated -HostRegion USA -DonorRegion Europe -Arrival thareil` or use `-Arrival greetings`. Both check the clip sequence and compare the first second against both 48 kHz output channels before the audio device. The warning test also checks that dismissing it cuts the recording short. The five guard greetings trigger no speech. These checks cover interactive lines. Physical listening, cinematic timing and playback in other areas remain open.

#### P1 generated actors

The shared importer now expands typed MSpawn, MSpawnMix, MSpawnBarrels and MSpawnTreasure groups. It preserves inline chest and breakable properties. Separate random streams keep extra props from changing the original enemy rolls. For the omitted chance in orccave2 assume 100 percent, and sort the reversed 9 and 5 bounds on the US faydark1 template. Treat goblin as goblinrecruit as in the existing cave route. The duplicated cyclopsgreygrey name resolves to cyclopsgrey and mummydso to mummydesertsoldier. Verify those inferred variants and balance during gameplay.

| Static check | US | EU |
| --- | ---: | ---: |
| Typed groups with mapped candidates | 6,927 | 6,583 |
| Empty generator markers without a type | 58 | 58 |
| Unresolved typed groups | 72 | 72 |

Both hosts yielded the same evidence for 85 output names. Of these, 42 appear in host placements, three have direct factory comparisons, 14 have family comparisons and variant strings, and 26 have prop or critter resources. This does not confirm live behaviour for all 85. The report retains each unresolved position. The 71 cthulu groups in khathuun have model assets but no confirmed combat registration. The single npc in ocefloor has no identity or dialogue table. Keep the exact identities. P3 stages the other placements and flags these missing groups. Resolve them before claiming encounter parity.

Both cross-region native replays passed the Lesser Faydark road and lower cave stairs using disposable saves. Checked the staged object tables for breakable crates in the forest and barrels, powder kegs and chests on each cave floor. Destruction, rewards and long-term persistence still need gameplay checks.

#### P1 cinematic and effect coverage

Run `engine/tests/con_audio.py <donor-root> --report <local-json>` for each region. All seven Act Intro and ending stereo streams decoded per archive (one US, two EU). Both channels carried samples. The audit matched each name with a DBIN row and CUT start. Those sequences still need native playback once their destinations are bound. All 3,714 US and 7,289 EU standalone VAG entries decoded. Of those, 11 and 22 respectively were silent. Excluding autosave copies, 89 of 130 US timelines and 96 of 137 EU timelines contain dialogue starts. Each disc has 23 timelines with missing same-name tables or unequal start and row counts, including backups. Retain the review list for P4.

The shared mixer follows the guest CUT cursor and suppresses fast-forwarded lines. Both cross-region `-Arrival forest` replays verified the first spoken cue against both output channels and matched dart, punch and whoosh sample fingerprints at SPU2 key-on. EU reached the second line before Start. The US and EU replays skipped the remaining lines without starting them. The effect check establishes sample identity at trigger time. Mix balance, EU captions, full cinematic timing and scene-specific fixes remain for later passes.

#### P2 world access

The script reader and travel inventory now share destination parsing. The 901-export exercise passes on both discs. US Faydark uses generated entrances while EU uses numbered instances (0, 2, 4 in Lesser Faydark and 0, 2 in the next forest). Preserve the numeric suffix scheme across relative stairs and keep it distinct from `goblin1_f0`. Disposable US script probes default to numeric base zero. Persistent instance allocation and valid upper floor limits still need native loader evidence.

The shared resolver in `con_rooms.py` indexes connected terrain sectors, tile roles, edge markers and Player1 markers. Kelethin, Lesser Faydark and all three staged Goblin Cave floors use shared entry selection. The two cross-region native cave replays passed the lower stair round trip. The US and EU scripts include 19 literal named transfers each. All 19 have matching destination markers. Keep full origin suffixes and use a supplied location to distinguish repeated templates. Do not silently select a competing marker.

| Source resolution check | US | EU |
| --- | ---: | ---: |
| World sheets | 58 | 58 |
| Sheets with tile markers | 36 | 34 |
| Connected sector groups on those sheets | 1,605 | 1,543 |
| Player markers checked | 218 | 200 |

Run `engine/tests/con_story_test.py` with the US and EU donor directories. It checks all source player markers against collision patch bounds, verifies template positions and facing after a quarter turn and translation, and checks patch ownership. The three sheets without Player1 markers are `actintro`, `kelsel` and `kelsel2`. Keep their scripted presentation flows separate. Boundary tags in grass, khathuun, lava2 and orccave2 occupy untextured sectors. Their unique neighbouring group is an inferred association. Connected sectors are source groups, not verified playable layouts. The hate4 to hate2 reference lacks an explicit matching arrival and needs route evidence.

The shared planner in `con_layout.py` now builds a deterministic baseline for 34 template sheets per disc across the five acts. It pairs matching edge kinds on opposing sector faces, follows chain roles or entrance/hall/exit roles, and places each source group at most once to avoid duplicating actors and triggers. Terrain, collision and objects share the same transforms. Keep the established Faydark and staged Goblin Cave plans. The generic goblin1 sheet check is separate from the three staged floors.

Run `engine/tests/con_coverage.py <donor> --assembled --report <output.json>` for each region. Use `--variant 0` through `3` to vary template preference. Omit `--assembled` for the original whole-sheet audit.

| Default assembled sweep including fixed maps | US | EU |
| --- | ---: | ---: |
| Sheets accepted by native terrain reader | 58/58 | 58/58 |
| CAQ pages | 90 | 90 |
| Terrain placements | 75,641 | 75,570 |
| Generated joins | 277 | 277 |
| Player markers on placed template sheets | 71 | 60 |

All four variants passed the structural checks for matching joins, sector overlap, required chain and exit roles, collision directories and arrival bounds. Both cross-region cave stair replays passed. The original regional reports listed 17 unmatched openings across anthill2, garden, gothic1, island2, kerriel and lava2, plus four texture rotation fallbacks across gothic1 and gothic2. Projected sockets do not prove walkable seams, matching floor elevations or quest traversal. Keep these plans disposable pending in-game checks.

#### Disposable in-game travel

Run `./Tests/Test-Kelethin.ps1 -Travel faydark2,gnomehub,beachhub,garden,hate4` from PowerShell for a five-act sample. Use `-Travel all` for all 54 non-hub sheets with a player marker. Add `-HostRegion Europe` or `-DonorRegion Europe` as needed. Allow several GB of temporary space for the full set. Choose Champions of Norrath in the local campaign picker and create a solo hero. Use Page Up or Page Down in Kelethin to select a destination. Use the normal interaction button at the starting point to visit, then interact at the landing point to return. Returning advances the selection. The same game window, native camera, hero and HUD remain active throughout.

This developer mode uses a fresh scratch card, read-only library settings and the host forest slot. It rejects checkpoint and import sessions. It stages terrain, lighting, collision and a return trigger, excluding encounters and quest scripts. A common local origin avoids stale slot arrivals on repeat visits. Where a scripted start lacks ground support, the inspector searches near authored markers for stable footing. `actintro`, `kelsel` and `kelsel2` require separate presentation flows. Normal campaign entry and saves remain separate.

Add `-Automated` for a native input replay. Check the ordered visits, physical support, hero coordinates and every return to Kelethin. The test retains a log in `engine/build` and discards the temporary overlays and card.

Native replay results for the default layouts are 54/54 US host with US donor and 54/54 EU host with EU donor. Both opposite-region pairings passed the five-act sample and the normal Goblin Cave lower stair regression. These tests exercise the shared developer round trips. They do not establish story connectivity, player-controlled traversal of each seam, physical Page Up/Page Down input or campaign progression.

#### P2 connected travel and movement evidence

The [regional connection checklist](campaign-routes.md) records the 98 directed world pairs. Both matching host and donor builds passed the following disposable tests in the native Reborn executable.

| Check | US | EU |
| --- | ---: | ---: |
| Source → destination → scratch hub with a live hero | 88/88 | 88/88 |
| Presentation-dependent pairs classified separately | 10 | 10 |
| Native PortalHurt transfers | 7/7 | 7/7 |
| Native automatic zone transfers | 4/4 | 4/4 |
| Authored interaction locations with original activation radius | 5/5 | 5/5 |
| Continuous five-act route, areas visited before returning to the hub | 18 | 18 |
| Nonterminal joins with a bidirectional path in Reborn's height field | 309/309 | 309/309 |
| Closed terminal walls on hate1 | 8 | 8 |
| Unmatched branches sealed with native Blocker actors | 18 | 18 |

The placed graph includes 71 area instances, with numbered goblin floors and separate island and Khathuun approaches. Its 317 joins include repeated instances of template sheets. The 277-join baseline above counts each sheet once. A connector for the ocean return in Kerriel added one spare opening to the previous 17. The [shared branch closures](campaign-gap-results.md#spare-branch-closures) pair the existing blockers with visible stonework in the campaign and disposable travel. All six affected sheets passed native round trips on both matching builds. The planner now aligns even-width openings across sector boundaries and centers four-wide entrances on their actual span. All four layout variants passed the structural checks on both discs.

The movement audit checks 24 units of lateral clearance, then walks both directions in one-unit steps with the native WORLD reader and `HeightField::floorAt`. It selects another corridor if native support rejects a sampled path. Controller replays separately crossed a generated join in orccave1, anthill1, island2, garden and hate1 on both hosts. The existing lower Goblin Cave stair round trip and both 901-export script suites passed. These checks cover static terrain and selected live crossings. Repeat the checks around dynamic obstructions after P3 population.

The loader chooses named and origin-specific markers before defaults. For generated stairs it uses the reverse entrance to disambiguate the nearest dynamic marker. It searches around the chosen marker for stable footing across hero spawn scatter, including overhead surfaces. The hate4 → hate2 transfer uses the sole placed marker labelled hate1. Both hosts loaded it successfully. Compare that fallback and the four differently labelled default arrivals with story state during P4.

**How to run** from the repository root with indexed donor data

- `./Tests/Test-Kelethin.ps1 -Route acts` keeps the hero and window across the five acts. Select CON, create a solo character and interact at the Kelethin pad. Manual travel uses placed exits where available. Script-only legs have a temporary interaction near the arrival. The route skips the markerless act presentation. The final interaction returns to the scratch hub.
- `-Route chain,faydark2,orccave1,orccave2,orccave3` follows an explicit sequence with an even number of playable stops. Without `chain`, each adjacent pair is a separate test with a hub return. Use `-Route faydark2,orccave1,faydark2` to check both directions.
- Add `-Automated` for deterministic inputs and `-HostRegion Europe` for the second build. Automated loader probes move the activation beside the hero. Run `-Route approaches` for the authored Kelethin lift in both directions, the forest gate, Lava return and Hate exit. Run `-Route portals` and `-Route zones` for native automatic activation at the probe pad. These fixtures isolate travel and omit quest predicates. They never enable debug travel in an ordinary save.
- Use `./Tests/Test-Kelethin.ps1 -Automated -Travel walk,orccave1` for a stick-input crossing. Substitute the other sheet names above.
- For reproducible pair evidence run `-Automated -Route all,0,20`, then the slices `20,40`, `40,60`, `60,78` and `-Route scripted` on each host. Save each command's console output to a separate log. The ten script-only loader probes have playable endpoints. The other ten pairs involve actintro, kelsel or kelsel2 and require presentation playback in P4.
- Build `engine/tests/con_crossings.cpp` with C++20 and `-Iengine/runtime/include`. Run `engine/tests/con_routes_test.py engine/build/con-test-us engine/build/con-test-eu --reader engine/build/con-crossings.exe --report engine/build/routes.json --logs <console logs>` with the portable Python. The JSON includes individual callbacks, coordinates, gates, arrival markers and candidate paths. Only complete source, destination and hub triples count. Use `--checklist engine/docs/campaign-routes.md` to refresh the summary.

#### P3 · Reborn systems and population

[Populated travel, commands, results and remaining checks](campaign-population.md) cover both native hosts and the four host/donor placement combinations. The five-act developer route now supports a fresh character, an isolated Universal import and local two-player inventory. Population remains opt-in to preserve the P2 terrain baseline.

**Remaining P3 verification** includes the listed missing identities, seven container floor checks, live effect comparisons and hands-on options checks. Keep these explicit when reporting coverage. In P4 restore the original predicates, presentation and scripted handoffs. P5 checks individual routes. P8 requires full normal-menu runs. No full story playthrough or ordinary save writes were enabled by these tests.

Reproduce from the repository root with local Campaigns directories. Run the terrain command again with both US paths changed to EU. The inventory writes regional JSON reports beside the reader.

```powershell
$python = "engine/tools/portable/python/python.exe"
& $python -B engine/tests/con_coverage.py engine/build/con-test-us --report engine/build/terrain-us.json
engine/tools/portable/llvm-mingw/bin/clang++.exe -std=c++20 -O2 -static -Iengine/runtime/include engine/tests/con_readers.cpp -o engine/build/con-readers.exe
& $python -B engine/tests/con_inventory.py engine/build/con-readers.exe engine/build/con-test-us engine/build/con-test-eu --all-banks
& $python -B engine/tests/con_inventory.py engine/build/con-readers.exe engine/build/con-test-us engine/build/con-test-eu --equipment
& $python -B engine/tests/con_inventory.py engine/build/con-readers.exe engine/build/con-test-us engine/build/con-test-eu --placements
& $python -B engine/tests/con_dialogue.py engine/build/con-test-us --decode --report engine/build/con-dialogue-us.json
& $python -B engine/tests/con_dialogue.py engine/build/con-test-eu --decode --report engine/build/con-dialogue-eu.json
$hosts = Get-ChildItem isos -Filter "*Return*.iso"
& $python -B engine/tests/con_spawns.py --hosts $hosts[0].FullName $hosts[1].FullName --donors engine/build/con-test-us engine/build/con-test-eu --report engine/build/con-spawns.json
& $python -B engine/tests/con_story_test.py engine/build/con-test-us engine/build/con-test-eu
```

### Existing milestone references

N1 and N2 document native entry and Kelethin. N3–N7 cover Acts 1-5 during P5 route checks and the single P8 release run. N8 covers universal saves, N9 co-op and N10 final acceptance under P8. The earlier preview, editor and test routes remain diagnostic evidence only.

### N2 in-game milestones

All remaining campaign work runs in Reborn through RecompEngine. One Play launch must cover title, campaign selection, character creation or import, gameplay and return to title. No second window, process handoff or scripted menu navigation in player builds. Reuse the regional game systems for controls, rendering, combat, UI, party and save handling. Translate donor content where formats differ. Editors and legacy preview commands are for inspection only. Progress counts when the normal game runs it. Automated inputs belong in tests.

1. **N2a — entry and isolation.** From the regional title screen choose Campaign, then CON or RTA. Exercise Back, missing content, new heroes and imports. Keep experimental sessions isolated from real saves. Route existing saves by campaign identity before enabling writes.
2. **N2b — world.** Load the local donor's Kelethin geometry and textures through the gameplay renderer. Verify the normal camera, avatar, HUD and menus in the same process.
3. **N2c — simulation.** Match spawn, collision, triggers, actors and scripts to the donor. Prove walking, combat, NPC interaction and travel without residual RTA hub events.
4. **N2d — persistence.** Prove a checkpoint, quit and resume, then a round trip through unfinished RTA with the same hero and independent quests. Test recovery before enabling ordinary writes.
5. **N2e — acceptance.** Play from the title on both regional hosts with both donor editions. Exercise Reborn settings, input switching and a party smoke test. Keep RTA as the regression control. A rendered map alone cannot pass this gate.

For N3 through N7, repeat normal entry, travel, quest, save, settings and co-op checks per act. N8 through N10 retain the full cross-campaign, network and release matrices. Record the build, host, donor, starting save and last verified action for each playtest.

### Native Kelethin playtest (N2a–N2c, partial)

For online play, choose **Internet Game** and select **New Campaign** or **Load Campaign** for Champions of Norrath. Each player can independently use US or EU RTA and CON. See [co-op testing](campaign-parity.md#native-sessions) for disposable save checks.

**Play from the launcher.** Choose the CON ISO and select Build on the Play tab after building RTA. Choose Play, Modes, the player count, Campaign and Champions of Norrath. Both campaigns run in one game window. Standalone builds use `engine/build/con-assets`. Staged updates share `.rta-build/con-assets` under the original installation. The graphics protocol is fixed at startup, so a mounted donor enables native rendering for the run, including RTA. The regional picker switches the level overlay. There is no trial timer in the player path.

**Update migration.** On the first use of an edition pair, the primary launcher checks the original installation and earlier update directories for the same project. It links verified files into a new generation, falling back to copying if necessary. Later updates use that generation directly. Changes to asset revisions trigger incremental preparation. The original installation and older update folders stay intact for rollback.

**CON cache maintenance.** Each RTA and CON edition pair has a separate manifest. After building a CON disc once, selecting the other supported RTA edition in the primary Windows launcher prepares its missing files automatically. The Linux launcher does this on Play. A completed pair is reused as-is. The first build of a different CON disc still requires that disc. No other RTA ISO is needed to reuse its published assets.

For the verified English packs, 160 of 168 files are shared between RTA editions for each CON disc. Only the entry, forest, three cave files, text bank and two actor binaries need regeneration. Both editions retain their own text bank offsets and the same appended quest labels. Other languages and unverified revisions reuse compatible terrain and speech, then compare the remaining packed files before sharing. Sharing uses hard links with a copy fallback. Treat published files as immutable. Always write changes to a new generation. The automatic path leaves damaged or stale existing builds for explicit repair.

**Cache checks.** The launcher checks both disc stamps, the selected language, the asset revisions and the file inventory. The Play tab explains a cache miss. Build reuses compatible files. Rebuild on a ready installation forces fresh extraction. On Linux the equivalent is `--build-con <iso> --clean-rebuild`. A failed extraction leaves the current generation available. These files are independent of Universal saves.

When changing the contents or format of generated assets, increment the affected entries in `REVISIONS` in `engine/scripts/con_cache.py` in the same change. Terrain covers CAQ geometry, textures and page layout. Speech covers the dialogue and narration bank. Campaign covers packed rooms, actor bindings, scripts, text and other companions. Terrain regeneration also rewrites the campaign records that refer to its pages. Bump all affected groups for shared inputs. Ordinary UI, engine and gameplay edits that leave generated output unchanged need no bump. Check with `engine/tests/con_cache_test.py` and compare changed asset groups with a clean build before release.


**Save boundary updated in P7.** The primary development launcher mounts separate RTA and CON card views of the Universal library. Other instances and developer travel stay temporary. The opt-in N2d trial below has a separate library. Keep machine snapshots and RTA completion unlocks disabled during CON. Verify CON ending persistence independently.

**Developer checks.** On Windows with built regional runners and locally indexed CON discs, run `./Tests/Test-Kelethin.ps1` from the project root. Choose one player, Campaign, Champions of Norrath and create a fresh character. Talk to the nearby guard or Leithkorias, dismiss the dialogue, walk the wooden platforms, open inventory and return. Use `-HostRegion Europe` for PAL. Donor region follows the host unless overridden with `-DonorRegion USA` or `-DonorRegion Europe`. The default local indexes are in `engine/build/con-test-us` and `engine/build/con-test-eu`. Use `-DonorRoot` to specify another indexed directory.

Add `-Automated` for controller replay with frame captures and a log. Each run uses a new directory under `engine/build` for local test assets, saves and captures. Keep those files local. The automated harness adds a frame limit and uses a disposable card.

For manual persistence testing run `./Tests/Test-Kelethin.ps1 -Checkpoints`. Choose CON from Campaign and play from normal village entry to a savepoint. Save, wait for completion and quit. Run the command again, enter CON and use Pause > Load to resume. Both editions reuse `engine/build/kelethin-playtest/Universal`. Keep this disposable library separate from launcher saves. The switch cannot be combined with automated fixtures or an external import.

Use these additional routes with the same regional switches. Each starts from the title with a new isolated card.

| Tests/Test-Kelethin.ps1 switches | Coverage |
| --- | --- |
| `-Arrival guard` | Arrive at the Faydark lift and trigger Thareil's warning. |
| `-Arrival shop` | Talk to Nenmar, buy a Fire Potion, attempt a second purchase with insufficient funds sell the first potion, then cancel and confirm selling an equipped club. |
| `-Automated -Arrival gear` | Fund a temporary hero once, then buy a weapon and check the charge and all three bags. Uses the test target below. |
| `-Automated -Arrival clear` | Clear the full wave with assisted traversal and healing, then check Thareil, both lift directions, inventory and a second descent. Requires the separate test build below. |
| `-Automated -Arrival quest` | Finish a reduced encounter, speak to Thareil, ride down to Lesser Faydark, return to Kelethin and descend again on a disposable card. |
| `-Automated -Arrival portal` | Approach the first jump gate, attempt interaction and check that its hint remains visible and the player stays in Kelethin. |
| `-Automated -Arrival edge` | Walk into the railing between the baskets, hold movement and walk back onto the platform. |
| `-Automated -Arrival fall` | Force the intro spawn outside the basket railing. Verify one recovery, support and movement at the default village entrance. |
| `-Arrival baskets` | Start beside the fruit baskets. The automated replay attacks and checks container state, mesh retirement and debris. |
| `-Automated -Arrival journey` | Replay the full village fight from the normal entrance to the elevator unlock with a fresh solo hero in the standard game. |
| `-Automated -Arrival thareil` | Dismiss the automatic lift warning, approach Thareil and talk again while the wave is active. |
| `-Automated -Arrival greetings` | Check five distinct Wood Elf Guard greetings, walk over to Leithkorias and open his dialogue. |
| `-Automated -Arrival walk` | Walk from the normal entrance via Thareil, the shop ramp and the north bridge to the east platforms with regular controller inputs. |
| `-Automated -Arrival respawn` | Extend the walk through a fatal combat encounter. Compare all 32 spawn identities and the live script counter after revival. |
| `-Arrival patrol` | Start near a goblin group and the wood elves. Automated playback checks the initial roster, a short skirmish and the quest counter. |
| `-Automated -Party` | Replay the standard Reborn two-player test in Kelethin. Open inventories in player order 1, 2, 1. |
| `-Automated -Arrival acceptance` | Start at the title, create one hero, switch prompts in Pause, toggle two Gameplay settings, close the menus and walk. |
| `-Automated -Arrival checkpoint` | Save at the first village checkpoint, import into unfinished RTA, recover from a damaged generation and load CON from a fresh process. |
| `-Automated -RtaControl` | Back out of the picker, reopen Campaign and enter RTA on the same trial installation. |

Add `-Automated` to a single-player arrival for captures and checks. Guard and shop tests look for the speaker colour. The shop test also checks the shaded grid and changes to the weight, gold and owned quantity readouts. Inspect the captures to confirm wording and stock. Patrol follows actor health from positive to zero or below. This does not identify the killer.

**N2b/N2c village integration.** The isolated trial replaces the first hub level and sky archives in memory. It loads CON terrain, sky, village script, eight NPC placements with dialogue bindings, two savepoint placements, props, lights and selected triggers. An English text overlay supplies missing names and dialogue while preserving Reborn labels. The original discs and installed text banks stay unchanged.

The trial converts 35 donor spawn markers to ordinary RTA actors, preserving init and death callbacks. Seed 1 currently produces 32 goblins and 12 wood elves. Reborn runs the AI, combat, equipment, drops, dialogue, merchant and inventory systems. Group spacing, variant selection and the fixed seed are provisional. The test arrivals shorten the walk. The quest and clear replays exercise the lift in both directions.

**Windows verification.** All four US/EU host and donor combinations passed new-character entry, NPC interaction, movement, ground contact and inventory open/close. Both hosts loaded 4,818 terrain meshes, 544 textures and 1,877 collision patches. Both same-region pairs passed the guard, merchant, combat and RTA control replays. Thareil warned about the lift and Nenmar opened the shop. All four combinations passed local two-player roster and inventory ownership checks with ten attachments. These runs used scripted controller inputs and disposable cards.

**Same-window regression.** Run `./Tests/Test-Kelethin.ps1 -HostRegion USA -DonorRegion Europe -Automated -ImportFrom "<path to Universal>"` with a populated library. The test copies the current generation. Both US host with EU donor and EU host with US donor passed import, Kelethin inventory, quit to title and RTA re-import of the same hero in one process. The US host with EU donor also passed the local party and inventory replay. These are automated runs with controller inputs.

**Checkpoint probe.** Both hosts wrote to a temporary card at the savepoint with a test spawn nearby. The copied Universal generation stayed unchanged. The browser warns about temporary saves because the slot can still display Plane of Tranquility. Pause loading is blocked until the game can distinguish campaigns. This probe does not establish persistent resume.

**N2c formations and breakables.** Line formations now follow the spawn angle and a single actor stays at the marker. Both regional patrol replays passed. All four host and donor combinations loaded 37 intact baskets, then recorded a fruit basket changing to state 4, losing its intact mesh and producing matching debris. This covers a local encounter, not an exhaustive sweep of props. A development spawn at (289, 1065) was beyond the supported surface. Both same-region edge replays stopped near Y=1100 and returned safely at Z=120. A forced fall in this spot reached the missing-floor value of -100000. The native player step now returns a living Kelethin player to the original village arrival when that happens. All four Windows US/EU combinations recovered once, regained support and moved again. This is an emergency fallback, not a checkpoint. The engine stats check now samples all 95 player starts, NPCs, savepoints, combatants and baskets with the imported heightfield. All passed on both hosts. This tests initial ground support, not route connectivity.

**N2c merchant.** Both same-region runs opened Nenmar's native shop. One Fire Potion cost 325 gold (500 to 175), raised weight from 22.8 to 23.8 and raised owned quantity from zero to one. A second attempt left all three unchanged. The automated comparison detects changes in the rendered fields. Verify exact numbers in the captures. The Sell replay returned 16 gold, bringing the balance to 191 and weight to 22.8 on both hosts. All four Windows US/EU combinations cancelled an equipped Tarnished Club sale without changing the totals, then accepted it. Gold rose from 191 to 226 and weight fell from 22.8 to 19.8. On all four Windows pairings the gear replay raised the fresh hero's 500 gold to 5,000 once before opening the shop. The normal purchase added one weapon and left the other two bags unchanged. US hosts paid 2,320 for a Battle Worn Morning Star and EU hosts paid 2,784 for a Weighted Dirk. Retaining trade results across saves remains open.

**N2c Vanquish Goblins.** On Windows the full village with US host and EU donor, and the reverse, initialized the native script counter at 32. The quest replay shortens the encounter to one recruit and four allied soldiers at the lift. It uses the original trigger, script, dialogue and combat systems. All four US/EU combinations passed the 1 to 0 counter change and both dialogue checks. The same-region captures also confirmed the completion notice and Thareil's all-clear response. This does not verify a full village clear or quest rewards. The old prototype's ring was a separate grant and should not be assumed to be a donor reward.

**N2c patrol checks.** All four Windows US/EU pairings matched the original spawn coordinates of 32 goblins, 12 allied soldiers and eight NPCs in distinct native actor slots. The short patrol replay checked a full initial roster, combat damage, a quest count of 32, 30 and 30, and one village load. Longer unattended runs can kill the level-one player and restart the level. A separate script check on each disc initializes all 32 callbacks and verifies that only the final defeat removes Vanquish Goblins, posts the completion message and unlocks the lift. The callback grants no gold or equipment. It ignores duplicate death notifications after completion. This script check does not prove an uninterrupted full clear in the game.

**N2c walking and combat recovery.** Windows development build based on `72e3bf5`, fresh solo hero on a temporary card. All four US/EU pairings walked from the original entrance, triggered Thareil's warning, passed Nenmar's shop and crossed the long bridge to the eastern platforms. The ordinary runner uses regional stick timings. It checks ground support, no fall recovery or reload during the walk, and movement of both goblins and allied soldiers by their spawn identities. The counter reached 29. This includes allied kills. It covers local AI movement, not every patrol path.

Continuing east with the same attack cadence killed the level-one hero on both hosts. All four respawn replays reloaded the encounter once, revived on supported ground near the savepoint and retained the original 32 spawn identities despite slot reordering. The sampled quest counts matched the number alive each time. After revival US hosts recorded 30, 29, 29 and EU hosts 32, 31, 31. Progress before death can be lost. This is in-session behavior only. Decide how to handle incomplete waves at checkpoints in N2d.

**N2c lift travel.** The donor lift actions use Reborn's world loader in the current game window. The hub holds Kelethin and the larger `fay1` slot holds the original Lesser Faydark collision tables. The N2c renderer covered only the lift entrance. N3 expands the forest as described below. The village quest predicate controls access. On return the native level state keeps defeated enemies down and restores dropped loot. The arrival trigger sets `ke_goblinQuestDone` through the donor script instead of repeating the initial warning. Thareil remains available for conversation. No persistent campaign data is written.

**Lift verification on Windows.** All four US/EU host and donor pairs passed `-Automated -Arrival quest` with the reduced encounter. The replay checks the counter, both conversations, movement on the landing, return near the village lift, absence of a repeated warning and a second descent. For example, run `./Tests/Test-Kelethin.ps1 -Automated -Arrival quest -HostRegion USA -DonorRegion Europe`. Both same-region pairs also passed `-Automated -Arrival guard` with the full wave still active and `-Automated -RtaControl`. Co-op travel and Linux playback remain unverified.

**N2c full village on foot.** Windows development build based on `72e3bf5`. All four regional host and donor pairings passed `journey` and `greetings`. Run `./Tests/Test-Kelethin.ps1 -Automated -Arrival journey -HostRegion USA -DonorRegion Europe` for one pairing. Each host has a controller recording in `engine/tests/kelethin-*.pad`. These contain timing and button/stick samples only. A temporary controller driver read actor positions to plan the routes. The actual checks use the standard executable from power-on, disposable saves and the normal character picker. No position or health writes, reduced wave, extra money or restart. The hero uses starter potions and rests between fights. Allied soldiers contribute kills.

The live quest counter and surviving goblin spawn identities agreed at seven samples. US counts were 32, 29, 17, 15, 6, 6, 0 and EU counts were 32, 29, 17, 15, 14, 6, 0. Both routes showed movement by living goblins on the raised eastern platform and western approach. They ended on supported ground at the elevator unlock message without fall recovery. This samples movement during combat, not every AI path. The separate lift checks below cover travel. A full memory replay comparison between test and standard executables diverged at frame 660 on US. These tests check gameplay state independently and make no whole-memory determinism claim.

All four pairings also passed `thareil` from the temporary lift arrival. The automatic warning closed and speaking to Thareil again while the wave was active opened his mid-battle reply. The greetings test uses twelve interactions at the normal arrival. It distinguishes the five rendered lines by their text pixels and checks the next speaker at the king's position. The script test separately exercises dialogue predicates. Both use the English overlay.

**N2c assisted full clear.** Windows development build based on `72e3bf5`, fresh solo hero and disposable card per run. All four US/EU host and donor combinations passed. From the normal campaign picker the replay starts at Thareil with all original wave placements. The separate headless test target moves the hero beside living enemies, faces them, restores health and returns the hero to Thareil. Controller input attacks. The engine handles damage, AI, deaths, quest updates, dialogue and travel. No enemy or quest records are patched. Each run loaded the village once before departure. US hosts recorded 32, 32, 21, 3, 0, 0, 0 and EU hosts recorded 32, 32, 21, 8, 0, 0, 0. Both reached level 2. Gold stayed at 517 on US and 522 on EU between the post-combat sample, Thareil's reply and return from Faydark. Item IDs and quantities in all three bags stayed unchanged. No extra item or gold grant was observed at hand-in. All runs returned to the cleared village without a repeated warning and rode down again. This does not establish unassisted walkability, combat balance or persistence across quit.

The `kelethin_clear` target is excluded from normal builds. After rebuilding both regional games with `rta_build.py`, run the following in PowerShell from the repository root to build and run the separate local test executables.

```powershell
. ./engine/tools/portable/env.ps1 -Quiet
foreach ($game in 'rta','rta-eu-101') {
    $tree = (Get-Content ".rta-build/win32/$game.json" -Raw | ConvertFrom-Json).dir
    $build = ".rta-build/win32/$tree/build/native-$game"
    cmake --build $build --target kelethin_clear
    if ($LASTEXITCODE) { throw "Test build failed for $game" }
    Copy-Item "$build/kelethin_clear.exe" "engine/build/native-$game/kelethin_clear.exe"
}
foreach ($region in 'USA','Europe') {
    foreach ($donor in 'USA','Europe') {
        ./Tests/Test-Kelethin.ps1 -Automated -Arrival clear -HostRegion $region -DonorRegion $donor
    }
}
```

**N2c NPC checks.** Both regional title-to-village replays opened a conversation, returned to movement, opened inventory and resumed with ground support. Captures showed a Wood Elf Guard on US and Leithkorias on EU. The shop replay now interacts while Nenmar is in range. The guard and lift routes cover Thareil. All four regional gear replays now exit the shop, talk to Nenmar again, reopen Buy and complete the purchase. Both donor script checks cover Leithkorias, all five randomized soldier greetings, Thareil before, during and after the quest, and Nenmar's introduction, shop options and return greeting. These predicate checks supplement the rendered tests. They do not demonstrate every line in-game.

**N2c first portal.** Both same-region runs approached the jump gate. Its find-another-portal hint persisted through interaction and the player stayed in Kelethin. Jump gate travel still requires a second working portal.

**N2d persistence — isolated checkpoint verified.** The native memory card projects separate slot lists for Kelethin and RTA. Both use the internal area key `hub`, so the Universal run identity, campaign and layout select the world. Switching campaigns flushes the previous card and invalidates cached directory data. A failed switch disables card access. Kelethin uses the shared hero record with its own world, quest items and position. Only the village layout `kelethin-1` is accepted. Unsupported areas cannot replace the last good generation.

All four host/donor combinations completed the title replay. The fixture places a new hero by the first checkpoint and uses the native save menu. A second process imports that hero through the New Campaign projection and saves at the RTA hub without completing RTA. The test verifies one hero, two runs and an unchanged village world. It truncates a copy of the newest library, rejects it, restores the previous intact generation to a fresh folder, then boots at normal village entry and loads through Pause. The resumed hero must be near the savepoint. A separate save-library test changes hero level in both directions and checks distinct quest bytes and positions.

Incomplete waves use native encounter reconstruction. All 32 spawn identities survived the replay and the quest counter matched living enemies. A US run went from 30 alive at the post-save sample to 31 on resume. Do not promise exact mid-combat state. The replay uses controlled process exits and simulated corruption. Physical power loss remains untested. Test a cleared village, forest return and multiple occupied slots before lifting isolation.

**N2e in-game acceptance.** Run the three automated routes below from the project root. Every case starts at the native title with an empty disposable card, the indexed local donor and no imported heroes. The Windows runners are identified by their first 12 SHA-256 digits.

```powershell
foreach ($hostRegion in 'USA','Europe') {
    foreach ($donorRegion in 'USA','Europe') {
        $trial = @{ HostRegion=$hostRegion; DonorRegion=$donorRegion; Automated=$true }
        ./Tests/Test-Kelethin.ps1 @trial -Arrival acceptance
        ./Tests/Test-Kelethin.ps1 @trial -Party
        ./Tests/Test-Kelethin.ps1 @trial -RtaControl
    }
}
```

All 12 replays passed. The cells identify local evidence folders under `engine/build/kelethin-<id>`. Each contains the game log and frame captures. Keep these local.

| RTA host | Runner SHA-256 prefix | CON donor | Solo | Local party | RTA control |
| --- | --- | --- | --- | --- | --- |
| USA | `26AFA523163F` | USA | `cyin_m3s` | `58fvagsx` | `28rue1va` |
| USA | `26AFA523163F` | Europe | `r4qznt_0` | `707atuc5` | `sp_bzz9u` |
| Europe | `ED7202A412BD` | USA | `rhmciqwb` | `eyxlvauo` | `tnaunz4m` |
| Europe | `ED7202A412BD` | Europe | `ff1udn2l` | `klai42ay` | `52uxev_z` |

The solo route chooses CON, checks the village arrival and uses Pause > Options > Gameplay. It compares the rendered footer before, during and after a mapped keyboard action. Both Loot Beams and Ground Item Tooltips must switch on and off, then the hero must move after unpausing without a village reload. The party route verifies that inventory ownership passes from the first character to the second and back before both players return to the village. The RTA control backs out of Campaign, reopens it and enters RTA with one player and no Kelethin meshes.

The headless `--key-press` option replays mapped actions through the same local device selection code as the SDL window. It bypasses physical bindings. Both regional icon tests and all 96 virtual controller checks per host passed. Reborn keeps Guide separate from the generic engine menu. A transient chat interruption retains a draft, while a disconnect invalidates it even on a rapid reconnect.

**Hands-on check passed.** The player confirmed physical controller and keyboard/mouse operation in the launcher build. Specific device models and regional pairing were not reported.

**Follow-up coverage.** Voice indices remain silent and other languages need testing. Verify missing content, additional import cases, launcher preference persistence and co-op progression. Keep native saves isolated pending the N2d follow-ups. No preview progress is migrated by this test.

### N3 checkpoint - Act 1, retained for P5

Use the launcher and select CON from Campaign for hands-on play. Keep the game window open through travel. The automated runner is a repeatable regression check with disposable saves.

The first native forest pass replaces the lift-only crop. It assembles six US rooms into the European route using only the selected disc, including terrain, collision, encounters and regional savepoint positions. The normal launch still uses the full village encounter. The automated routes below shorten that fight to one enemy and use the native quest, Thareil and lift afterwards. No individual run establishes full Act 1 completion.

| RTA runner | CON | Quest and lift return | Southern road | Lower cave stairs |
| --- | --- | --- | --- | --- |
| USA `BFAD3281B0E0` | USA | `uysay169` | `o0its4e9` | `s5rxkov3` |
| USA `BFAD3281B0E0` | Europe | `6_nkwdkx` | `kvx07yy5` | `cvvgbwne` |
| Europe `1279F8E41D6E` | USA | `xqw5fwyg` | `pypirpye` | `l8cg9sdu` |
| Europe `1279F8E41D6E` | Europe | `g_us0mk3` | `mtpkyzt2` | `uelfb2_7` |

Repeat with `./Tests/Test-Kelethin.ps1 -Automated -HostRegion USA -DonorRegion Europe -Arrival forest` and `-Arrival quest`. The quest run checks a second descent. The forest run walks south from the lift to the wood elves, skips the scene with Start and moves to the blocked gate. The first subtitle appears on both US-host runs. The EU host plays the scene without visible captions on both discs. In extended EU replay `n3watchEU`, the scene ended without Start and movement reached the barrier at frame 15550. Verify EU captions, full US playback and speech before sign-off. Keep the exit closed until the armor quest is playable.

The forest and three cave floors use tiers 2 through 5. Mixed-region import runs `hvpojcgb` and `afn__1wb` used isolated copies of the N2 checkpoint. Both restored the four RTA tiers (31, 5, 6, 34) and allowed RTA import.

**Goblin Cave.** The forest ladder uses the original leader death predicate. The three native floors use fixed, connected room selections from the chosen disc. Random layouts, mixed prop spawns and treasure parity remain open. The bottom chamber retains the armor quest callback. In the script test the delayed callback sets `we_gotArmor`. The static height test checks that arrivals, stairs, savepoints, portal and boss positions share a reachable floor. It does not test character clearance or combat.

Use `-Automated -Arrival caves` to redirect only the disposable village lift to the bottom floor. The replay climbs to the middle floor and descends again. The launcher never uses this shortcut. Additional isolated probes checked the middle-to-upper ladder (`n3lad1`), upper-to-middle descent (`n3down1`) and upper-to-forest return at the leader site (`n3lad0`). After a return spawn was killed during the fade, cave packs within 350 units of arrival points were excluded. Repeat the upper route in normal play.

For P4 and P5, verify the leader and badgers, the goblin caves, armor retrieval and the return to the guards. Connect Greater Faydark, the orc caves, remaining Faydark areas and the ruins including boss completion and the act transition. Greater Faydark room transforms are preliminary. Repeat with a full village battle, forest save and reload, settings, imported heroes and co-op on both regional builds.

### N1 offline Kelethin (historical)

The old offline preview commands remain diagnostic tools. The following results describe that earlier implementation. The Play tab now manages disc selection and building. References to Game Library below describe historical interfaces. Use the in-game Campaign menu for N2 verification.

Run `engine/tests/con_native_test.py` with the two installed CON roots and both RTA ISO paths. The test uses disposable saves and the actual regional executables with SDL dummy drivers. Windows passed all four host/donor pairings with two sessions each. The smoke path moves the hero, opens inventory, places the hero next to the guard to check dialogue, pauses, saves and checks movement after reload. The four pairings exercised 4:3, 16:9, 16:10 and 21:9 respectively in test order. Both RTA discs also loaded all twelve race rigs with their starter meshes. Verify physical input, camera framing, readable prompts, speech, frame pacing and fullscreen on hardware separately. Linux runtime testing remains open.

### Historical linked gameplay prototype

The old launcher commands below are retired. Use the native Kelethin playtest above for N2.

Choose **Game Library → CON Characters** with a rebuilt RTA host. Open **Character and party** from pause or press Left Shift/L1. Inspect attributes, buy ranks, assign a learned action, manage campaign gear and invite up to three distinct saved RTA teammates. Use Square/left click to attack and Triangle/right click to cast. Save and exit before switching campaigns.

The regional runner exports its active skill registry to the session. The helper reads saved ranks, class requirements, appearance and equipment, resolves race-specific body masks and sockets and sends equipped actors and combat values back to the runner. Followers assist in combat. Only the leader earns rewards. A clean exit publishes the leader and journey together. Gold, XP, level, allocated attributes and purchased ranks travel with the hero. Pending CON attribute points and active selection stay in the library. Campaign gear stays separate.

Provisional balance awards 550 XP for the guard and 300 and 400 for the two patrol rewards, multiplied by difficulty, once per claim per journey. The host supplies level thresholds. A new highest level grants one skill point and three attribute points.

**Verification.** Run con_hero_test.py against both RTA discs and con_native_test.py with both prepared CON roots followed by both RTA discs. The first checks 122 placements, modified trees, twelve equipped models and seven classes per host. The second uses disposable two-member saves with installed runners and dummy SDL devices. It accepts the guard quest, supplies the defeat event and menu choices, exercises combat, checks the resumed RTA character and unchanged teammate, and reloads the journey.

**Windows results.** Both installed runners passed with both CON layouts, including repeat entry without another guard reward. The disposable Shadow Knight reached level 3 from level 2, spent a rank on Disease Bolt and raised Strength. The travel harness checked all eight action types at impact and save switching across all four pairings. Both editor catalogues matched. Eleven existing saved builds per host also assembled in memory without publishing changes.

**N2 follow-up.** The linked runner now spawns animated companions for Summon Skeleton, Summon Badger, Raise Army and configured creature groups. Pets use the follower movement and attack logic. Rank rules supply group counts, limits, duration and damage. The default native summon duration is provisionally 30 seconds. Active summons do not persist across saves. The helper uses Reborn motion transfers when a race lacks the desired clip and respects custom action choices. It reads damage, elemental ranges, armor, mana and critical affixes from equipped records. Campaign overrides remove the corresponding host bonuses. Class profiles supply extra skill points, weapon damage and critical chance. Weapon buffs, regeneration and roots have separate effects.

**N2 companion combat.** Living nearby allies can draw the patrol's attacks when closer than the leader and in line of sight. Equipment defense reduces teammate damage. Summon health and guard use creature settings. Defeated summons disappear. A fallen teammate can be resurrected at half health within range or recovers at half health on travel. The two group healing skills also heal nearby living teammates. Changing a loadout preserves the current teammates' health by identity. This health belongs to the session and does not change another player's record.

Convert Enemy temporarily pacifies the goblin and makes it follow the player for five seconds. Undead-only actions reject the living goblins. Raise Army requires a nearby defeated patrol member and consumes that opportunity once per corpse before loot pickup. The loot remains available. The encounter has a single enemy, so multi-target conversion, multiple corpses and fighting other enemies while allied remain unverified. The equipped model resolver uses the saved variation when present and falls back to the first available mesh.

**N2 pack artwork.** The offline runner reads the active launcher's prepared artwork. The equipment loader matches saved modifier records before applying a model or texture and prefers race-specific bindings. Companion artwork is selected by skill so two abilities using the same creature can have different appearances. Both regional builds passed the four-pairing headless test with a marked weapon texture. Separate checks covered advanced gear, mismatched identities, campaign overrides, truncated bundles and editor previews. These checks exercise the offline campaign path. They do not verify the title screen through normal gameplay.

**Remaining parity checks.** The offline runner uses campaign menus and a scaled combat simulation. Compare effects and animations against each host in game. Open work includes full spell behaviour across enemy types, companion AI and balance, complete modifier and socket rules, in-game appearance of pack art and cosmetic variants. Verify weapon grips, masks, UI readability, physical controls, follower travel and natural rewards on hardware. Linux and remote co-op need separate runs. Standalone and online previews retain the earlier test character.

### Reborn options checklist for CON

Use the same saved Reborn preferences for both campaigns. Check each new Reborn option here when it ships. Verify both on and off, persistence after a campaign switch, and any renderer or device conditions. Keep differences documented until verified on both regional hosts.

| Area | What to verify in CON | Current coverage |
| --- | --- | --- |
| Characters | Any race with any class, cosmetic choices, racial passives, level cap, edited trees, custom classes, summons and pack updates | P3 checked all 84 equipment builds, the level 80 boundary and new and imported travel. Verify live effect and cosmetic parity. |
| Items | Visible equipment, affixes, sockets, comparisons, rarity colours, ground tooltips and optional loot beams | P3 checked purchases, inventory ownership, breakables and both menu toggles. P7 verified a native co-op gem purchase, socket and sale on both editions. Check visual effects, other socket types and comparisons in play. |
| Menus and controls | Keyboard and controller remaps, mouse hover and clicks, text entry, input switching, PlayStation and Xbox glyphs, HD and classic text | P7 checked both font modes, both glyph sets and keyboard/pad switching in Pause on both matching builds. Exercise mouse, text entry, remaps and font modes on hardware. |
| Display and sound | Window mode, aspect, scale, frame cap and FPS counter, rendering mode, HD packs, image quality and effects, language and audio preferences | Test each supported renderer and platform in N10. |
| Party and online | Local player options, shared lobby settings, chat bindings, download preferences, join and reconnect, owner-specific saves | P3 checked local play. [P7](campaign-parity.md) verified two native clients on loopback, including mixed RTA hosts. Both US and European pairs passed chat delivery, inventory during a host save, delayed and declined checkpoints, and guest solo reload in disposable libraries. Reconnect remains open. Separate PCs deferred. |

## Product decision

Keep Champions Reborn and the player's verified Return to Arms (RTA) installation as the gameplay host. Offer Champions of Norrath (CON) as an optional campaign sourced from a second, locally supplied disc. Do not distribute disc data, change the active RTA ISO when importing CON or require CON to play RTA.

After choosing Campaign, show **Champions of Norrath** and **Champions Return to Arms** before difficulty and character options. Use the same flow in local play and for the host in the existing online lobby. Offer a clear setup message if the optional campaign is unavailable. Preserve existing RTA saves, Arena modes and offline play.

Keep RTA's character creation, independent races and classes, level cap, skill trees, passives, custom assets, equipment, comparisons, rarity colours, loot beams, renderer options and pack rules. Give each campaign its own world state, quest flags, transitions, encounter tables, dialogue and rewards. Translate local content IDs through versioned campaign mappings. Keep characters portable with explicit validation for missing content.

## Delivery plan

| Stages | Work and exit criterion |
| --- | --- |
| B1–B10 | Complete. The [audit](campaign-bridge-audit.md) supports a limited prototype after S20. |
| S1–S20 | Universal saves and shared character library. Verify RTA region switching, migration, recovery and independent campaign progress before B11. |
| B11–B20 | Implemented. [Game Library and campaign selection](#game-library-and-campaign-selection) keep CON optional. |
| B21–B30 | Complete for the [Kelethin preview](#kelethin-preview). Both CON donors rendered with both RTA hosts. |
| B31–B40 | Complete for [Kelethin exploration](#kelethin-exploration). Walk and revisit the first area without losing exploration state. |
| B41–B50 | Complete for the [Lesser Faydark patrol](#lesser-faydark-patrol). Defeat a CON enemy with a custom RTA ability. |
| B51–B60 | [Scripted progression](#scripted-progression) verified through all five acts. Interactive NPCs, shop, voice and camera playback cover Kelethin. |
| B61–B70 | Map original items and unique rewards, merchants, drops and balancing. Test buying, equipping, selling and pack conflicts. |
| B71–B80 | Integrate real CON world state, quest items, difficulty and progression rules with universal saves. Verify both directions of unfinished campaign switching across all four regional pairings, including migrated RTA saves. |
| B81–B90 | Existing lobby and relay, campaign/version negotiation, deterministic IDs and seeds, guest validation and reconnect/load. Reject missing or incompatible content before gameplay. |
| B91–B100 | Editor integration, all-act regression runs, localisation, balancing, compatibility matrix, packaging and release. |

## B1–B10 checklist

1. **B1** Identify actual discs, revisions, sizes, boot ELF and fingerprints.
2. **B2** Enumerate both DVD layers, validate extents and compare duplicate paths.
3. **B3** Map archives, world bundles and collisions with host resource names.
4. **B4** Probe mesh, terrain and texture-bank compatibility with existing readers.
5. **B5** Check object records, starting area, collision and procedural generation unknowns.
6. **B6** Compare character models, animation headers, equipment stores and gameplay boundaries.
7. **B7** Inspect scripts, imports, ELF bindings, quest and encounter dependencies.
8. **B8** Inventory dialogue, localisation, cutscenes and media. Identify regional differences.
9. **B9** Audit launcher, save and online assumptions. Design region-independent identities.
10. **B10** Publish measured compatibility, unresolved blockers and a go/no-go decision for a limited prototype.

## Game Library and campaign selection

| Stage | Implementation |
| --- | --- |
| B11 | The Play tab in the Windows and Linux launchers builds one optional CON disc at a time. |
| B12 | Separate US and EU profiles check length, full image hash, layer bases, boot ID and executable hash. |
| B13 | A local registration under Campaigns points to a versioned metadata cache keyed by disc fingerprint. Changing donors preserves the RTA selection and build. |
| B14 | Both DVD layers are indexed with absolute extents. Identical repeated files retain their layer addresses. Conflicting copies block registration. |
| B15 | Resolver reads use the complete outer archive path, nested archive, member and occurrence. EU data and bg/data remain distinct. |
| B16 | Import verifies 58 distinct world keys and associated texture bank paths. Faydark resolves through the outer GOB stem. |
| B17 | The registry distinguishes available RTA gameplay, missing CON data and indexed CON data. Failed verification leaves the previous registration in place. |
| B18 | Solo and local party Campaign menus offer both titles before difficulty. RTA remains the default. |
| B19 | The lobby host gets the same choice for New Campaign and Load Campaign. B81 added online CON preview selection. Both local and lobby menus expose the full shared character library in the primary window. |
| B20 | Tests exercised both donor registrations against both host identities, read every world member and checked missing, moved and damaged registrations. Both Windows runners passed isolated solo, party and lobby menu probes. |

Run `engine/tests/rta_campaigns_test.py` with both CON ISO paths to repeat the disc checks. Run `engine/tests/rta_armor.py` with each built RTA ISO to repeat the compiled menu probes. Native Windows checks also reached the CON notices, RTA difficulty and character duplication on isolated saves.

The Windows loopback test passed with a US host and EU guest. Both entered RTA gameplay with matching controller digests. The guest retained local control after the host disconnected. Repeat with `dotnet run --project Tests/RoomTests/RoomTests.csproj -c Release -- --game --party-pair --launcher-defaults --eu-guest --campaign-picker` after building Rooms and both runners. Remote sessions, Linux and Steam Deck remain unverified. No client receives another player's disc data.

## Kelethin preview

**Historical test record.** The preview, exploration, patrol, scripted progression, trade, linked save and online preview sections document earlier prototypes. Their launcher buttons have been removed. Use Modes in Reborn for current testing.

Open **Game Library → Preview Kelethin** after building RTA and registering CON. Standalone exploration has its own progress file and leaves character cards alone. Both ISOs must stay accessible. Temporary conversion files are discarded when the session closes.

| Stage | Verified result |
| --- | --- |
| B21 | Resolve the indexed WORLD, TEX, objects and model archives from the registered donor. |
| B22 | Apply WORLD placement transforms and import 170,153 textured terrain triangles. |
| B23 | Decode the CON palette, vector dictionary, sparse tile stream and shared tile references separately from RTA textures. |
| B24 | Bind 544 Kelethin textures across 21 direct banks. Test all four explicit variants of Battle1 group 4142 on both donors. |
| B25 | Apply scene and character ambient and directional lights, clear colour and the five-part sky dome. |
| B26 | Place 102 authored NPCs, props, containers and save points across 17 model and clip groups. |
| B27 | Evaluate idle, cloth, lamp and save point animation against local rigs. |
| B28 | Place a fixed RTA Barbarian with five equipment meshes and a host idle clip at the default CON spawn. |
| B29 | Launch the native interactive viewer from Game Library. Tab switches between spawn and overview. |
| B30 | Render two frames on each US/EU donor and host pairing and check for animation. Recheck both RTA asset loaders. |

Repeat with `engine/tests/con_scene_test.py` followed by two separate registered Campaigns directories and the two RTA ISO paths. Run `engine/tests/con_bridge.py` with both CON ISO paths for the direct terrain and individual model probes. Compile `engine/tests/con_vq.cpp` as C++20 with `engine/runtime/include` for the disc-free dictionary and malformed-stream fixtures.

The preview uses the native asset renderer outside the gameplay runner. Lighting and alpha treatment are approximations. Live character selection, gameplay effects and encounters remain separate work. Windows rendering and headless SDL controls were tested. Linux and Steam Deck still need device checks.

## Kelethin exploration

Use **Game Library → Preview Kelethin**. The game opens the last exploration location or the default Player1 marker on a first visit. It uses the RTA test character. The selected CON edition determines the exploration file under `Campaigns/Exploration`. Switching RTA regions keeps this record. Switching CON regions selects an independent record to avoid restoring coordinates into a different layout.

| Stage | Implemented scope |
| --- | --- |
| B31 | Query imported terrain triangles for support, including narrow plank seams, steps and sloped bridges. |
| B32 | Test the foot circle, vertical surfaces, authored blockers and solid objects with bounded movement substeps. |
| B33 | Move with camera-relative WASD and switch between host idle and jogging clips. |
| B34 | Follow the character, orbit, pan, zoom and toggle an area overview. |
| B35 | Show a rotating local minimap with the player, travel markers, checkpoints and interactable objects. |
| B36 | Open the Greater Faydark door and release its associated blockers. Story locks await script integration. |
| B37 | Break Kelethin baskets and open imported chests where present. Items and loot are deferred. |
| B38 | Activate a local checkpoint and recall to it. Record nearby trigger visits without executing scripts. |
| B39 | Persist a seed for the selected US Faydark room templates and available terrain variants. EU uses its fixed landing areas. |
| B40 | Travel both ways via the lift and the preview jump gate. Restore room selection, location, checkpoints and object changes after a normal exit. |

The lift connects Kelethin to the Lesser Faydark landing. The jump gate is a preview shortcut to the Greater Faydark door. Each forest visit is bounded to the local arrival sector. This tests seeded room selection and revisits. Full procedural dungeon assembly, original quest gates and the complete connecting routes remain unverified. Collision is derived from rendered surfaces and object records and may differ from the original game's collision.

Run `engine/tests/con_scene_test.py` with the four paths described above. It compiles `con_travel.cpp` and walks a route using the movement solver for all four host and donor pairs. The checks cover a basket, lift, gate, door, waypoint, return and a fresh restore. Additional local checks verified 24 US room/variant combinations for initial support and movement and two headless SDL launches for seed and state persistence. To start over deliberately, run `engine/scripts/con_scene.py <Campaigns directory> <RTA ISO> --fresh`. A normal exit replaces only the current donor's exploration record.

## Lesser Faydark patrol

In **Game Library → Preview Kelethin**, follow the blue lift marker and press **Space** to descend. Wait for the recruit to close in. Right-click for Flame Nova or left-click for a melee strike. A gold diamond marks a drop. Move close and press **Space** to collect it. The first pickup brings in the soldier. Move away during its wind-up to dodge. The bars at top left show health, mana and remaining cooldown progress. Esc pauses the encounter.

| Step | Verified scope |
| --- | --- |
| B41 | Read the closest mixed goblin patrol from the selected Faydark room and use its bearing to find a walkable approach to the lift. The original spawn can be outside the preview crop. |
| B42 | Use the donor goblin mesh and idle, run, attack, hit and death clips for recruit and soldier definitions. |
| B43 | Use the walk solver for pursuit, check attack paths and return enemies to their post if pulled away. |
| B44 | Filter contacts by faction and keep friendly targets out of hostile hits. |
| B45 | Apply starter armor, enemy weapon damage and soldier armor to melee exchanges. |
| B46 | Resolve one contact per swing or cast at a fixed simulation tick. Test range, wind-up, facing for enemy strikes, and checkpoint respawn. |
| B47 | Validate the existing Flame Nova pack through the RTA content compiler. Use rank-one mana, cooldown, power and the shared RTA radius conversion with a host casting clip. |
| B48 | Switch the soldier to a faster, harder-hitting second phase at half health. Heavy swings resist interruption. |
| B49 | Collect patrol drops once each. Apply their bonuses to the preview character and retain pending drops and cleared stages across normal exits. B61–B70 replaced the placeholder gear. |
| B50 | Defeat the recruit with Flame Nova, fight both soldier phases, collect both rewards, revisit Kelethin and restore the record. |

The test hero borrows the wizard skill without changing installed classes. The patrol uses preview balance, a two-phase encounter and stat-only equipment. Full donor AI scripts, named bosses, original reward tables and character inventory integration remain outside this encounter. Leaving or reloading resets a living opponent. The exploration record accepts older saves and stores the new patrol data separately from universal characters.

On Windows, `con_scene_test.py` passed six routes across all four host/donor combinations, including all four US lift templates. The native skill suite passed with `--native` on both RTA layouts. The two optional room tests were skipped. See B81–B90 for the subsequent multiplayer checks.

## Scripted progression

Open **Preview Kelethin**. Green map markers indicate nearby NPCs. Approach one until **Talk** appears. Use Up or Down to choose, Space to confirm and Esc to close. **Down** shows the quest journal outside dialogue. **Left** plays the opening camera sequence and Space skips it. Speak to Thareil to accept Vanquish Goblins. One preview recruit represents the raid and uses the donor initialization and death callbacks. Use either mouse button to defeat it and speak to Thareil again. Nenmar sells healing potions for ten preview gold each. **F** consumes one if injured and restores up to 45 health.

| Step | Implementation and verification |
| --- | --- |
| B51 | Decode SCR directories, byte-addressed instructions, packed strings, local and global cells. Bound jumps, stack size, nested calls and instruction count. |
| B52 | Resolve imports by name. Run all 901 distinct exports per edition with isolated default state and a supplied parameter destination. Inspect vehicle state, character selection requests and the EU battle1 dialogue wait. |
| B53 | Carry flags, quest objectives, item counts, gold, potions and random state through the exploration record. Older records start with an empty journal. |
| B54 | Attach the donor NPC callbacks to grouped Kelethin actors. Check reachability of Thareil and Nenmar using the walk solver. |
| B55 | Follow DBIN conditions, responses and callbacks. Render English subtitles and choices using the existing HD atlas. |
| B56 | Handle activateStore, insufficient funds, purchases, potion use and the repeat-visit dialogue branch. Stock and prices are provisional. |
| B57 | Resolve English speech through the matching NTSC or PAL index and local VAT or PAT. Decode eight Kelethin lines per edition. Soldier lines without matching clips use subtitles. |
| B58 | Read CUT timelines locally and play opening camera position, yaw and pitch tracks. Check the act introductions and both ending timelines. |
| B59 | Execute queued continuations and deferred calls. Resolve the missing elfcut hatedoor callback, its cut and follow-up from elfhub in both editions. This mapping is inferred. |
| B60 | Carry state and script-selected destinations from the lift through Acts I–V to hate3's final2. Test both ending branches separately. |

Run `engine/tests/con_story_test.py <US Campaigns directory> <EU Campaigns directory>` and the four-disc scene test above. The story test directly invokes level triggers, supplies the horn and acknowledges simulated ending saves. It checks 58 US and 59 EU script entries. The six scene routes check movement and combat with both RTA hosts.

**Limits.** The walkable area still covers Kelethin and the two forest sectors. The tests exercise a scripted route and default branches. Later levels, actor choreography, full movie playback, translated dialogue and all quest permutations remain unverified in live play. Some native services emit requests for the host, including player selection, music and real saves. Vehicle commands update script state without driving a playable vehicle. The preview never writes a campaign card. SDL checks used a dummy audio device.

## Items and trading

In **Preview Kelethin**, talk to Nenmar to buy or sell. Press **Up** while exploring to switch gear. An asterisk marks equipped items. Select an equipped item again before selling it. Drops fill empty slots and leave occupied slots alone. Finish Thareil's fight for the Acrylic Ring. Collect the recruit's Short Mace and the soldier's Patchwork Armor and Gatorsmash Maul in Lesser Faydark.

| Step | Windows preview coverage |
| --- | --- |
| B61 | Locate the item tables through the local US or EU ELF load segment and verify the native keys. |
| B62 | Match 414 bases to Reborn numbers. Isolate 14 quest keys from overlapping RTA numbers. |
| B63 | Map 732 unique records. Distinguish three same-name pairs by their effect strings. |
| B64 | Resolve English display names by whole key and compare all 1,160 records across discs. |
| B65 | Offer five starter items through Nenmar's store callback. Check funds and stack limits. |
| B66 | Apply weapon damage, armor and maximum mana changes across the three scenes. |
| B67 | Pay half price rounded down on sale. Reject equipped or missing items. |
| B68 | Track each patrol and quest grant once, including after selling and reloading. Migrate old potion counts and cleared stages. |
| B69 | Tune prices for 30 starting gold. Cap weapon bonuses at 18 and scale armor for the patrol. Reserve con, conunique and conquest item namespaces in the preview. |
| B70 | Run regional catalogue, transaction, pack collision, story and travel checks. |

Run `engine/tests/con_items_test.py <US Campaigns directory> <EU Campaigns directory>` alongside the story and scene tests. The item test compiles temporary packs in memory. A distinct custom item on the same weapon base must still work.

**Scope.** Nine items are obtainable here. Stock, reward assignments and balance are preview choices. The catalogue preserves effect strings for future use. Full donor merchant and drop tables, other unique effects, level restrictions, wearable models and transfer into shared characters remain outside this preview. Normal exit updates the regional exploration record only.

## Linked save milestone

**Game Library → CON Characters** links the three playable scenes to an existing character. **Preview Kelethin** remains a separate sandbox. Closing a linked session normally commits the world and character together. The standalone exploration file is never imported automatically.

| Step | Windows preview coverage |
| --- | --- |
| B71 | Store a versioned con-1 record per character and difficulty in the checked universal generation. Leave native card slots assigned to RTA. |
| B72 | Save the active area, seed, player, checkpoint and object states from the native walk solver. |
| B73 | Keep donor story flags, active quests, quest items and random state in the run. |
| B74 | Store patrol stage, outstanding loot, health, mana, cooldown and claimed rewards independently of the bag. |
| B75 | Offer Adventurous and tiers already reached by that character in RTA, through Champion. Each tier has independent progress. |
| B76 | Read current level and supported equipped base stats. Share gold and keep CON inventory on the hero. Reduce damage taken by wearing armor. Higher difficulties increase incoming damage. |
| B77 | Use the content-specific library, writer lock, generation check, lineage and existing recovery path. Reject incomplete viewer output and stale sessions. |
| B78 | Preserve exact spatial records per edition. On first entry into another edition, use the same area’s local arrival and relocate pending drops to the lift entrance. |
| B79 | Exercise migrated RTA → CON → RTA → CON → RTA, including starting another RTA run through Import. Check quest isolation, equipment index remapping, skill changes and spending. |
| B80 | Verify both host and donor editions, tier isolation, pending drops and cross-region return. |

Run `engine/tests/con_saves_test.py <US Campaigns directory> <EU Campaigns directory> <US RTA ISO> <EU RTA ISO>` with the project Python. It uses temporary migrated card fixtures, local scene geometry, donor scripts and native movement and combat. The harness supplies a horn and edits a temporary RTA slot to represent progress. Separate Windows checks using dummy SDL drivers migrated copies of 10 campaigns with 11 characters and checked an unchanged RTA slot after linked play in all four pairings.

**B-series limits before N2.** Only the preview areas are playable. The test hero model and Flame Nova remain fixed. Level adds one melee damage per three levels after level one, capped at 12. Each higher difficulty adds four points to enemy hits before heavy attacks and armor. These are preview rules. New XP, full skill execution, native CON equipment conversion, act completion and the Act 3 acceptance example remain open. RTA enchantments and custom modifiers remain stored but do not apply in the viewer. Native PS2 CON memory card import remains unavailable. Online previews have separate checkpoints.

## Online preview

| Stage | Implementation |
| --- | --- |
| B81 | The existing lobby advertises CON New or Resume in the spare card byte. Zero keeps the RTA path. Codes 193 and 194 select US, 195 and 196 select EU. |
| B82 | Each guest explicitly accepts the selected edition and action. Missing registration or a different edition blocks acceptance. |
| B83 | The launcher checks the gameplay fingerprint. Each helper rechecks its installed packs and the local disc index, then agrees on the bridge version and ordered roster. |
| B84 | The host generates a run ID and 32-bit seed. Every peer builds the same three areas locally and compares hashes before simulation. No ISO, scene or script files cross the relay. |
| B85 | Existing character validation runs at selection. The party checks class, race, level, readiness and tier. Seat order identifies players for this session. Mean level scales the shared attack bonus. |
| B86 | Ordered relay frames carry inputs and a simulation digest. Sequence errors, diverging state and lost connections stop the session. |
| B87 | Each seat moves and attacks independently. The leader drives shared actions, quest choices and travel. The patrol targets the leader. |
| B88 | The host writes a checkpoint every 90 input rounds and on clean exit under `Campaigns/Online/<profile>-<tier>.json`. New preserves one previous run. Offline saves and hero inventories stay separate. |
| B89 | Load transfers the validated host checkpoint through the existing campaign channel. Reconnect uses a new room, fresh consent and validation. Guests regroup near the host. No mid-session joining. |
| B90 | Windows loopback tests pair US and EU RTA with each CON edition. They check missing and wrong guest acknowledgements, two-player creation, forced guest disconnect and four-player resume. |

Run `dotnet run --project Tests/RoomTests/RoomTests.csproj -c Release -- --con <Campaigns> <US-RTA.iso> <EU-RTA.iso> 193` with a US registration or use 195 with EU. Tests copy the registration into temporary storage and use headless native viewers. The CON test drives the room protocol directly. It does not automate the game menus. See the [player instructions](../../GUIDE.md#online-con-experimental) for manual testing.

The test rig, shared resources and leader-directed story remain preview limitations. Cross-edition CON forests, live reconnect, persistent individual online progression, remote networks, Linux and Steam Deck gameplay remain unverified or unsupported.

## Preview release checklist

| Stage | Evidence and remaining scope |
| --- | --- |
| B91 | Editor **Assets → CON playtest** inspects source object, NPC, spawn and trigger counts for all three areas. |
| B92 | Isolated starts accept area, seed, difficulty, level, starting gold and language. No permanent world or card edits. |
| B93 | Regional script tests cover the five-act route, quest callbacks and ending branches. The harness supplies some quest conditions and acknowledges save requests. |
| B94 | The Play tab selects English, French, German or Spanish local text with English fallback. Speech stays English. |
| B95 | Check NPC pages, quest state, inventory and item names across all four languages per disc. Review longer strings visually, including accented glyphs. |
| B96 | Patrol HP scales by 50% of base per extra player. One through four players face recruits with 32/48/64/80 HP and soldiers with 94/141/188/235 HP. Solo damage and rewards stay unchanged. Measure time to kill and deaths before final tuning. |
| B97 | Check all four RTA/CON disc combinations for travel, combat, trading and save switching. |
| B98 | Exercise mixed RTA peers, matching CON, guest loss and four-seat resume. Remote and cross-platform checks remain open. |
| B99 | Both setup archives must carry the same bridge scripts and viewer sources. Check the payload, updates, pack fingerprint and build cache. |
| B100 | Rehearse locally with `./Release.ps1 -PrepareOnly`. Public release is deferred. |

### Compatibility matrix

| RTA | CON | Windows local preview | Multiplayer on Windows loopback |
| --- | --- | --- | --- |
| US | US | Travel and linked saves tested | US host with EU RTA guest |
| EU | US | Travel and linked saves tested | EU RTA guest with US host |
| US | EU | Travel and linked saves tested | US host with EU RTA guest |
| EU | EU | Travel and linked saves tested | EU RTA guest with US host |

The retired preview blocks mixed CON layouts. Use the native P8 checks above for current multiplayer. Run `con_preview_test.py`, `con_story_test.py` and `con_items_test.py` under `engine/tests` with the US and EU Campaigns directories in that order. For `con_scene_test.py` and `con_saves_test.py`, append the two RTA ISO paths. Use the [online test](#online-preview) for both CON discs. Test copies of registrations and saves only.

### Before a full release

1. Integrate the preview with the normal game camera, HUD, controls, character models, skills, equipment, XP and saves. Finish the remaining areas, encounters, bosses, NPCs, cinematics and endings. Earn quest prerequisites through gameplay.
2. Exercise clean, migrated and interrupted saves in every act. Verify the Act 3 switching example, recovery, reward uniqueness and each difficulty. Verify online character ownership and progression separately from shared preview resources.
3. Manually test the editor, language picker, controller navigation, keyboard and mouse, long translated choices, audio and frame pacing. Compare supported classes and party sizes at low and high levels.
4. Test the actual lobby on separate machines with both host editions, latency, disconnects and incompatible versions. Test Linux and Steam Deck, including clean installs, offline starts, upgrades, no-CON installs, disc changes and rollback. Review distribution contents and the public room configuration before any release.

## Universal saves

**Design goal:** One persistent character can move between unfinished campaigns at any time after saving. Each campaign run remembers its own world. Continuing a run loads the latest saved character by stable ID, even if the character last played elsewhere. Switching requires neither completion nor repeated imports.

| Shared character library | Separate for each campaign run |
| --- | --- |
| Name, appearance, race, class, level, XP, attributes, skills, passives, equipment, inventory, gold, consumables, enchantments and custom items | Campaign and run IDs, party references, location, difficulty, story and quest flags, quest items, unlocked areas, waypoints, bosses, NPCs and claimed rewards |

### S1–S5 · Understand existing saves and define the format

1. **S1** Inventory US and EU RTA profiles, legacy saves, Reborn versions and custom content metadata. Collect representative test copies.
2. **S2** Compare equivalent saves across regions. Identify edition-specific fields, limits and checks that need conversion.
3. **S3** Define versioned character and campaign records with stable character IDs. Link runs to characters independently of names, ISO region and platform.
4. **S4** Map regional item, skill, world and quest identifiers to stable IDs. Keep local language and disc paths outside portable data.
5. **S5** Specify migration and compatibility rules. Support older saves in newer releases through tested migrations. Refuse unsupported newer formats without overwriting them.

### S6–S10 · Migrate and protect progress

6. **S6** Build the shared library and RTA readers and writers. Keep saves available when the active ISO region changes.
7. **S7** Back up original profiles automatically before migration. Validate the converted copy before switching and provide a restore path.
8. **S8** Migrate supported US and EU saves together. Preserve distinct same-name characters and conflicting slots. Repeating migration must not duplicate records.
9. **S9** Validate required packs and content mappings. Preserve unavailable items and explain missing dependencies before loading a run that needs them.
10. **S10** Commit character and active world changes together. Test interrupted writes, stale saves and recovery without rolling back another campaign's character gains or duplicating rewards.

### S11–S15 · Character selection and switching

11. **S11** Show the same character library after campaign selection in local play and through the existing lobby. Show eligible runs for the selected character and campaign.
12. **S12** Offer **Continue Campaign** to resume a chosen run with the latest character. Restore only that run's world and quest items.
13. **S13** Offer **New Campaign** to start a separate run with the selected character while preserving existing runs.
14. **S14** Use **Import** for existing heroes and **Create Character** for new ones. Preserve existing independent copies and lineage metadata for future modes. Normal play offers no duplication shortcut.
15. **S15** Save before switching. If the save fails, keep the current session available for retry. Prevent older snapshots from silently replacing newer character data.

### S16–S20 · Verify portability before B11

16. **S16** Save, resume, change equipment and save again on US → EU → US RTA and the reverse. Check character and world data after each switch.
17. **S17** Transfer the same library between Windows, Linux and Steam Deck. Verify manual transfer independently of any cloud service.
18. **S18** Test older Reborn migrations, missing packs, duplicate names, damaged files, backups and recovery. Verify the original profiles remain intact.
19. **S19** Simulate two unfinished campaigns. Switch repeatedly in both directions, including after restarting. Check spent gold, consumed items, skill gains, quest isolation and independent duplicates.
20. **S20** Record the tested version, region and platform combinations and unresolved limits. Require successful RTA round trips, recovery and simulated switching before B11. Reserve real CON and multiplayer verification for B71–B80 and B81–B90 respectively.

### Acceptance example

Save CON in Act 3 at level 18. Start RTA with that character, reach level 27, change equipment and save. Continue CON in Act 3 at level 27 with the new equipment. CON quest items return, RTA quest items stay in RTA, and spent gold stays spent. Advance in CON and return to RTA at its previous location with the latest character. Neither campaign needs to be finished. Repeat with a real CON save once available.

## First playable milestone

Before scaling conversion to every zone, use a narrow slice of B11–B80. Load Kelethin, walk on its collision, interact with an NPC, transition to a combat encounter, defeat a CON enemy with a custom RTA skill, collect loot, then save and reload. Verify the sequence with no changes to the RTA campaign. Stop and reassess if scripts, navigation or enemy behaviour cannot be mapped reliably. No fallback to launching a second game.

Test all four local pairings (US/US, US/EU, EU/US, EU/EU in host/donor order), then mixed clients across Windows, Linux and Steam Deck. Match simulation data and bridge version separately from local language and presentation. Keep world state scoped to each run, validate shared characters on join and reconnect, and never send assets to another player. Consider a continuous CON → RTA story only after progression, balance and transfer rules have been tested.

</details>
