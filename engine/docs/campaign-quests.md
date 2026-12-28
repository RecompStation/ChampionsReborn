# P4 campaign scripts

## What runs in Reborn

The disposable quest route loads the source room's SCR, binds the original exit predicate and action or portal predicate, and stages available active speakers with their DBIN, text and speech. The route redirects the selected world operand to the borrowed destination slot. It suppresses the source's automatic start and preStart scenes until the actors for those scenes are available. The destination uses a developer return link. No ordinary saves or campaign menu paths change.

On both regional hosts the game cleared its script variables on the borrowed world transfer. The scout flag went from 1 after dialogue to 0 four frames into travel on the US host. The enhanced translation preserves the variable table only for the world change caller while a disposable quest trip is active. New games, loads, ordinary travel tests and regular RTA retain their original reset paths. Keep the object list at the midpoint of the sorted scratch directory. The European player fell below the map when the additional conversation shifted that entry.

| Replay | Result |
| --- | --- |
| Ruins without scout | Both matching regions stayed at the stairs through repeated attempts. |
| Ruins with scout | All four US/EU host and donor combinations played both Oetheilas lines, crossed, returned without a speaker, crossed again and reached the hub. |
| Existing unconditioned ruins route | Both matching regions completed the round trip. |

Run these from the repository root with freshly patched enhanced builds. Use `-HostRegion Europe` for the European executable and `-DonorRegion USA` or `-DonorRegion Europe` to select a different donor.

```powershell
./Tests/Test-Kelethin.ps1 -Automated -Route locked,ruinint1,ruinint2
./Tests/Test-Kelethin.ps1 -Automated -Route quest,ruinint1,ruinint2
./Tests/Test-Kelethin.ps1 -Automated -Route ruinint1,ruinint2
engine/tools/portable/python/python.exe -B engine/tests/con_quests_test.py engine/build/con-test-us engine/build/con-test-eu
```

Omit `-Automated` for manual routes. Select a gated pair with `-Route quest,source,target` and optionally append the one-based placement number, e.g. `-Route quest,gothic1,gothic2,2`. The replay moves interaction prompts near the hero and uses controller input. It never grants the flag. Manual routes retain source positions. Each starts without prior story progress, so prerequisites from other rooms can leave a gate locked.

## Coverage and remaining work

On each disc the script suite checks all 36 placed predicates, the destination of each allowed push action, and the staged bindings against the host room allocation. With isolated Boolean flag inputs, 34 predicates changed state. The portals from grass to des1 and oceanc1 to desert stayed open. All 502 available dialogue rows resolved their local conditions and choice callbacks. The lava2 NPC g_wizard references a missing g_wizard.dbin on both discs. Report it and omit that interaction pending its authored sequence. Do not substitute another speaker.

Callback tests round-trip disposable progress between visits. They exercise the scout, leader flag, cell key, Olak's gold, noble's ruby, navigator's shell, heart and Hate gates. The gold and ruby tests supply prerequisite events and repeat the conversations to check for duplicate rewards. These tests do not prove the preceding boss fights, native inventory mapping or save compatibility.

The regional host tables have no absent imported names in the scanned world scripts. Three handlers return immediately on both hosts. Static call sites per region are two printVal in battle3, one setupPlayerSel in each of kelsel and kelsel2, and one startPlayerSel in kelsel2. Handler presence alone cannot verify behavior.

## Native story and transfer replays

Use the existing Reborn executable and the same disposable library as the gate tests. No extra game window or editor is needed.

```powershell
./Tests/Test-Kelethin.ps1 -Route story,anthill2,gnomehub
./Tests/Test-Kelethin.ps1 -Automated -Route story,anthill2,gnomehub,eggsack
./Tests/Test-Kelethin.ps1 -Automated -Route story,des2,cloudt,mormazintro
./Tests/Test-Kelethin.ps1 -Automated -Route transfer,2
./Tests/Test-Kelethin.ps1 -Automated -HostRegion Europe -Route transfer,goodend
```

A story pair keeps the authored start and preStart scripts, original coordinates, scene markers, wait flags, triggers, death callbacks, shops and available dialogue. The selected exit points at the paired destination. The destination still uses the test return link. An automated third argument naming a cinematic starts the hero on supported ground inside its original trigger. The check compares the running CUT event count and last timestamp, checks arrival and rejects unmapped memory reads and falls below the world. Entry alone does not establish completion or boss damage. Both regional packing tests exercise all 36 placements and check 18 distinct trigger callbacks against the original CUT bytes.

Transfers 2 through 5 start at the original outgoing script callback. The automated replay presses the prompt, waits for the native actintro script and checks arrival in ruinint3, beachhub, elfcut or hatecut. Both matching regional pairs passed all four transfers. The opening and endings use automated fixtures named act1intro, badend and goodend. The opening and loss change only the act selector in a disposable copy of the Act II handoff. The victory probe runs the final actor's deathscript through a test prompt. Both donor executables select -2 for victory in native code, leaving the Hate 3 death export empty. The bridge attaches the selector and act change to that export only when the exact final actor and the empty callback match. Both regional pairs started each presentation. The audio check compares one second of each channel in the Reborn mixer capture with the supplied disc's stereo voice data. These results do not verify the boss controller, credits, ending save or a continuous run.

### Replays and evidence

```powershell
./Tests/Test-Kelethin.ps1 -Automated -Route roundtrip,des2,desert
./Tests/Test-Kelethin.ps1 -Automated -Route roundtrip,gothic1,gothic2,2
./Tests/Test-Kelethin.ps1 -Automated -Route sequence,2
./Tests/Test-Kelethin.ps1 -Automated -Route sequence,3
./Tests/Test-Kelethin.ps1 -Automated -Route sequence,4
./Tests/Test-Kelethin.ps1 -Automated -Route sequence,5
./Tests/Test-Kelethin.ps1 -Automated -Route reward,heart
./Tests/Test-Kelethin.ps1 -Automated -Route reward,key
./Tests/Test-Kelethin.ps1 -Automated -Route reward,gold
./Tests/Test-Kelethin.ps1 -Automated -Route reward,ruby
./Tests/Test-Kelethin.ps1 -Automated -Route boss,anthill2
./Tests/Test-Kelethin.ps1 -Automated -Route defeat,anthill2 -ImportFrom $library
./Tests/Test-Kelethin.ps1 -Automated -Route defeat,orcleader1 -ImportFrom $library
```

- Both matching regional builds entered all 18 triggered scenes, completed the two return trips above, and played the outgoing scenes, act narration and arrival together for Acts III, IV and V. Sequence 2 verifies the Spider Queen scene, the exact spidboss archive, the deathscript binding and activation of spiderboss.vif on both builds. The replay stops at the fight. Omit -Automated to play through the conditional ladder. Transfer 2 checks the subsequent handoff separately.
- On both discs the script tests checked 75 inventory operands and changed all 34 conditional placements via donor callbacks. They supplied object events, timer ticks and modeled enemies. Two portals remain constant. This is script coverage. The native runs below cover a subset.
- Both hosts gave the heart during Mormaz's actual scene. Separate callback fixtures awarded the cell key, 2,500 gold and ruby. The ruby replay uses the original possession predicate and hand-in callback. The checks compare all three native bags and gold before and after. A missing item used to resolve to shortbow. Disposable quest trips now borrow 11 reserved quest definitions and reuse the three matching host keys. This preserves campaign-local inventory classification. Original item icon art remains unverified.
- Set `$library` to an isolated Universal folder with a current generation. The import replay reads a copy and checks that its generation pointer stays unchanged. Imports that select the alternate RTA hub now enter Kelethin with CON selected. Level 24 reached the Ant Queen on both hosts. The damage replay also passed with a new hero on both. The stronger defeat replay uses the first imported melee hero and depends on the equipment and input timing. A level 23 hero on US killed the exact antqueen.vif actor, played deflate and crossed the gated exit into the gnome hub. European damage is confirmed but the same inputs did not complete the kill.
- The isolated Orc Leader replay uses the actual `ruinint1` trigger and requires two actors, a cleaver attachment, a lethal hit and a new settled `battleplans` pickup. A copied level 23 melee hero passed with both CON discs on both RTA hosts. The replay stops before collection. Check inventory, the next conversation, the other leaders, boss presentation and return visits in continuous play.
- The disposable story loader reports Torch placements it skips in battle3, gothic1 and cloudt. Their activation produced invalid guest reads. Preserve missing identities and do not replace them.

### Final battle

Run `./Tests/Test-Kelethin.ps1 -Automated -Route finale` on either host. This test starts the air hub at pickUpWeapon, stages Firiona nearby with the original DBIN under a private alias and advances her two lines. Her choice callback travels to Hate 3. Since the first visit was skipped, the replay uses weapon possession for the first-meeting check so the introductory scene cannot overwrite final2. The normal boss activation still depends on ap_gotWeapon. Both builds played Firiona's lines, entered final2, played Innoruuk's voice and registered innoruuk.vif as a combat actor. The death adapter in this room points to the staged actintro slot. The independent `transfer,goodend` probe exercised the callback and stereo narration on both builds. Neither test awards campaign completion.

`./Tests/Test-Kelethin.ps1 -Automated -Route victory -ImportFrom $library` continues through the fight using normal controller inputs. A copied level 23 melee hero passed on both US and Europe. The checks require the same actor and serial to go from positive to nonpositive health, the three rooms in order, the good ending narration after leaving the boss room, and both stereo channels in the mixer. The one-second samples correlated at 1.0 for each channel. This covers the weapon callback through the start of the win presentation. It does not verify the credits, configuration unlocks or a completion save. A different build or hero may need different controller timing.

### Host script differences

The import audit found two printVal calls in battle3, two setupPlayerSel calls across kelsel and kelsel2 and one startPlayerSel call in kelsel2 pointing to host stubs. Reborn owns character selection. The tests do not count these as executed donor functions. No additional missing imports were found in the staged script audit.

### Full campaign checkpoint replay

With a built pack, run `engine/tools/portable/python/python.exe -B engine/tests/con_entry.py RTA_ISO DONOR_INDEX --arrival campaign-checkpoint --prepared ASSET_DIRECTORY` from the project root. Substitute `pending-checkpoint` for the mid-fight case. The runner reads the existing pack and creates a fresh Universal library under the test directory. See [permanent save results](campaign-parity.md#permanent-save-checks).

Run `./Tests/Test-Kelethin.ps1 -Automated -Arrival campaign-checkpoint -HostRegion USA -DonorRegion USA` or use Europe for both regions. Use a fresh disposable library. This replay enters through Campaign, walks to the first Kelethin savepoint and waits for nearby guard combat to settle. It saves through the game, imports the hero into RTA, saves again and cold-loads the recovered CON run. It compares the position at card write with the arrival position. Comparing the two sessions at shutdown can include unrelated combat or movement after the menu closes.

The `con-route-1` adapter requires a matching campaign manifest and either the primary launcher's Universal library or an isolated checkpoint trial. It stores donor locations and projects native names only for the game card. The synthetic library tests cover translation in both directions for 65 locations, including presentation slots. This does not imply that each location has a playable savepoint. The permanent-mode replay uses a separate asset folder, saves CON, imports the hero into RTA and reloads a recovered copy. Live act transitions and the ending still require normal-play verification.

Run the same command with `-Arrival pending-checkpoint` to request a save during combat. The US route waits 25 extra frames so both requests occur during the same goblin's death. Check 32 quest targets and 31 living enemies before activation. The original reward callback must precede the browser, with 31 quest targets, 31 living enemies and 67 XP at the paused sample. Use two cold loads to check the saved kill never respawns or pays twice. Compare owned inventory with the checkpoint and compare ground drops between repeated loads separately.

### Pending kill attribution

Before the fix, the following runs exposed a lost award. The pending checkpoint test enables `RTA_CON_REWARD_TRACE` to record the original spawn coordinates and XP argument at the native Creature award call. It checks for duplicate credits, compares the sum with the hero XP change and matches credits to spawn coordinates across replays.

| Build | Uninterrupted | Restored | Finding |
| --- | --- | --- | --- |
| US/US | 507 XP, three defeated | 287 XP, two defeated | Both shared spawns credited 67 and 220. The extra 220 came from a third enemy. |
| EU/EU | 287 XP, two defeated | 220 XP, same two defeated | The pending spawn `c46eea9a4491c2be42f1a26d` gave 67 XP only on the uninterrupted path. The other spawn gave 220 on both paths. |

CON now defers savepoint activation while lethal damage callbacks are pending. The world continues to simulate. The overlay explains the wait and Back cancels the request. The regular browser opens only after settlement. A wait longer than 300 simulation ticks cancels with a notice. A change of world, active hero or savepoint invalidates the request. XP amounts still come from the game.

Both matching pairs passed two cold restores with the same owned inventory, gold, XP and drop sequence across retries. Neither replay paid the saved kill again or advanced the library generation. The EU wait took 45 ticks. Run `con_entry.py RTA_ISO DONOR --arrival cancel-checkpoint` to press Back during the wait and verify the campaign slots stay empty. US waited 30 ticks. Each initial reload retained the 67 XP with 31 living enemies and 31 remaining targets. Both later reached 287 XP. The US uninterrupted fight included another 220 XP for a third enemy. An uncollected ground item present in the paused sample was absent on initial reload on each edition. Keep loose loot persistence separate from owned inventory.

### Five-act checkpoint tests

All ten native trials passed on matching US and European builds. Each restored the same logged coordinates and hero revision 2. The 40 serialized cards passed file system and slot checks. Cross-region card checks do not demonstrate a mixed-region gameplay run.

Run from the project root with locally indexed discs and built regional runners.

```powershell
./Tests/Test-Kelethin.ps1 -Automated -Arrival act-checkpoints -HostRegion USA
./Tests/Test-Kelethin.ps1 -Automated -Arrival act-checkpoints -HostRegion Europe
```

Each act gets a fresh disposable Universal library. The three native processes per case use the regular savepoint, RTA import and save, then the pause menu load after recovery. The test deliberately damages a **copy** of the newest generation and restores the previous intact generation into another directory. It compares both runs and the shared character, checks the updated hero bytes in the CON slot, and reads the serialized US and European memory cards for both campaigns. The loaded player must return within one world unit of the previous session's final position.

| Act | Native savepoint | Library mapping |
| --- | --- | --- |
| I | Kelethin | Existing `kelethin-1` village layout |
| II | `gnomehub` | `con-hub-1` |
| III | `beachhub` | `con-hub-1` |
| IV | `elfhub` | `con-hub-1` |
| V | `airhub` | `con-hub-1` |

The four fixed hubs each have one donor Savepoint. The library stores the donor room and `savepoint` entry. Only the native card uses the borrowed `hub` name. The card adapter rejects a different staged room on load or write. The fixtures stage donor terrain, nearby collision, lighting and the savepoint, excluding the rest of the encounter and quest population. The village also checks living goblins against the restored quest count. The separate library tests exercise level changes in both directions, independent world markers and rejection of invalid entries.

### Remaining acceptance

Keep ordinary writes disabled. P5 checks gated transitions individually. P8 must verify continuous runs through actual transitions, including populated rooms, quest state and procedural layouts. Never persist a borrowed fay1 or inmine1 slot as a real campaign location.

During P8 verify prerequisites from ordinary play, quest log updates, vendors, all boss outcomes, the loss path and credits without test selectors. The 34 callback checks do not constitute 34 natural playthroughs.
