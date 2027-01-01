# Universal saves

## Deleting a saved world

In the primary window during local play, highlight an existing world in **Load Saved Game**. Press **Square / Xbox X** (**F** by default). The confirmation opens on **Cancel**. **Delete save only** removes that world's quests and checkpoint and keeps the heroes available through Import.

Only heroes with no other saved world appear as choices. Toggle each hero you also want to remove from Import to **DELETE HERO**, then choose **Delete save and marked heroes**. Back cancels the entire operation. Other worlds and independent copies stay intact. Deleting a save during play leaves the current party in memory. Saving that party again can create a new record.

In local **Import**, highlight a character and press **Square / Xbox X** (**F** by default). The prompt starts on **Cancel**. Select **Delete Character** and confirm. Characters used by any save in either campaign are protected.

## Playing and switching

Use the primary launcher window for permanent saves. In local play, **Load Saved Game** shows both campaigns, five rows per page. Use Up and Down to select a world and Left and Right to switch pages. The game uses the selected world's campaign, party and checkpoint. If CON content is missing, build it in the launcher. A completed game remains available for character import.

In multiplayer, the host chooses **Select Mode > Load Campaign** and then **Champions of Norrath** or **Return to Arms**. The same browser lists that campaign's worlds, five per page. Completed games remain available for character import. Guests select their own heroes. If the host library changes before starting, reselect the world from the updated list.

**Continue** selects the newest compatible unfinished world in the active library. **Load Saved Game** lets you choose any playable world. A savepoint creates a slot for a new playthrough and updates that exact world on subsequent saves. To branch a local campaign, change **Pause → Options → Next save** to **New slot** before using the savepoint. Online, the host triggers saving for everyone. Each player checks their own result and can ask the host to retry. Wait for success before exiting. If saving fails, stay in the game and retry. A pending write or a changed library can block a selection. Additional windows use temporary saves.

**Import** uses the selected hero and shares future saved character progress across worlds. Re-Scan refreshes the list. Each campaign keeps its own quests and checkpoints. Saving at a checkpoint establishes the new world. To start with an independent hero, create a new character. Copies made in earlier versions remain separate and playable, even if they share a name.

## Native CON checkpoints

RTA and CON keep their worlds, script variables, return positions and campaign quest records separate. The local browser presents the selected world to the native card reader without limiting the library to the card's five slots. The online lobby has its own loading flow.

The asset cache is independent of the Universal library. Changing or rebuilding a disc does not relocate saves. A development travel route cannot mount the permanent library. Secondary launcher instances remain temporary.

Each write verifies and pins the previous numbered generation in `previous-good` before atomically changing `current`. After publication, `last-good` records the latest committed generation so a damaged pointer alone need not lose progress. The launcher can regenerate the character list from an intact library. These are local backups on the same drive. Keep an external copy of the whole Universal folder against disk failure. If the current pointer or generation is damaged, the first launcher checks the backup, restores the pointer and reports the rollback. This restores the **whole library**, including RTA and shared heroes. Progress since that backup can be lost. If no verified backup exists, startup stops without formatting a new card. A content or layout mismatch needs the matching build.

## Linked CON preview (historical)

The launcher commands below have been retired. Use [the in-game campaign menu](campaign-bridge.md#n2-in-game-milestones) for current tests. For current save behavior, see [Native CON checkpoints](#native-con-checkpoints).

Save a character in RTA, then choose **Game Library → CON Characters** in the first launcher window. Select the character and difficulty. Exit normally to save. Gold, XP, levels, skill points, purchased ranks and allocated attributes apply to the same character in RTA. Spend pending CON attribute points in Character and party. The library remembers these points and your CON skill selection separately from RTA shortcuts. Invited teammates follow and attack in offline play. Only the leader's character record changes. To return to an existing RTA run, use **Characters → Continue Campaign**. For a separate RTA run use **New Campaign** and Import. Return to **CON Characters** to resume your previous CON run.

The library keeps optional `con_runs` records alongside the RTA runs. They never occupy a card slot. CON equipment and consumables stay in the character’s `con_inventory`. They are usable in the linked preview only. Supported RTA gear supplies appearance and base stats where no campaign equipment overrides it. Each journey remembers invited teammates by character ID and skips unavailable members. Quests, claimed rewards and patrol progress belong to the selected difficulty. Each CON edition keeps its own coordinates. The first visit to another edition starts at a safe entrance in the same area.

See the [linked save verification record](campaign-bridge.md#linked-save-milestone) for the tested limits. Standalone **Preview Kelethin** remains independent of this library.

## 0.4.0 upgrade rehearsal

On Windows, both extracted 0.3.1 packages opened disposable legacy profiles with their own content loaders. Each 0.4.0 loader then migrated four profile sources into 11 heroes and 10 worlds. A second preparation retained the same generation. All 36 original profile files per trial, including settings.json and keys.ini, matched their original hashes. Blank profiles remained empty. The Linux archive was exercised with Python on Windows. Linux startup, filesystem permissions and gameplay remain open.

## Migration and transfer

The first launch copies the current valid generation of each supported older profile once, including original and Reborn Progress under both the main and Profiles/eu-1.01 directories. Close old builds first. Originals remain in place. Backups under `Universal/Backups` are verified before publication. Identical names, multiple copies of one old character and colliding slots remain independent. Use Left and Right in Load Saved Game to reach additional worlds.

Copy the entire **Universal** directory with all launchers and games closed. Back up an existing destination separately before replacing it. Avoid merging individual files. No cloud provider is needed.

* Windows uses `Saved Games/Champions - Return to Arms/Reborn/Universal`. Use Open save folder to locate redirected profiles.
* Linux and Steam Deck use `$XDG_DATA_HOME/ChampionsReborn/Saves/Reborn/Universal`, normally `~/.local/share/ChampionsReborn/Saves/Reborn/Universal`.
* Modified offline packs use `Reborn/Modified/<gameplay fingerprint>/Universal`. Transfer matching packs separately. Restore missing packs before loading. Older official content follows the existing approved migrations. Unknown schemas and incompatible content block loading. Older builds cannot read the library.

## Recovery

Keep an external backup. Ten recent generations are normally retained, plus pinned upgrade history. With all games closed, set `RTA_SAVES` to the absolute Universal directory. From the project root run `python3 -B engine/scripts/rta_saves.py recover-copy GENERATION DESTINATION/Universal`. On Windows use `engine\tools\portable\python\python.exe`. Substitute a known good 19-digit generation folder name and a fresh destination outside the library. The command verifies that generation and writes a separate library with its original gameplay fingerprint. Keep the damaged directory separately and place the verified copy at the original path. Restoring a generation restores the whole party and world history as of that write.

## Format and compatibility

Each new character starts a lineage using its own character ID. The library retains existing lineage links for future modes. Copies created before lineage tracking have their own lineage. These IDs are stored outside native save records and have no effect on death or campaign access in normal play.

Schema 1 uses independent 128-bit character and run IDs. Each generation includes a checked library, content fingerprint, card manifest and derived card files. A writer lock, session baseline, per-slot revisions and staged validation protect publication through the current pointer. No absolute paths are needed. Slot records contain a short local handle in unused bytes following the native name terminator. Names alone never merge migrated saves.

The `rta-1` mapping uses the common little-endian layout of USA 2.00 and Europe 1.01. The card directory changes between BASLUS-20973 and BESLES-53039. The 91 checkpoint catalogue keys match. Keep world state, difficulty, coordinates and per-seat return markers with the run. Character records retain the shared native skill IDs, attributes, signed equipment IDs and Reborn pack tags. Positive reserved rows 563 through 605 are treated as campaign-specific. Negative named items remain portable. Bag index changes remap equipment. A full bag can require freeing space before resuming. This classification still needs an all-act item audit. Other layouts require their own mapping before reuse.

## S1–S20 verification record

| Scope | Evidence and remaining checks |
| --- | --- |
| S1–S5 | Original and Reborn profiles inspected in isolation. The two RTA builds share the mapping above. A simulated incompatible layout fails closed. |
| S6–S10 | Migration of 20 colliding slots, repeated migration, untouched originals, missing content, interruption, corrupted files, unsupported versions, stale session and slot writes, and recovery covered by automated tests. |
| S11–S15 | Launcher and in-game actions feed native Load and Import. A real level 3 Warrior from Field of Strife started a separate Plane of Tranquility run and saved with the same ID. Both regional runners duplicated a single character with its lineage intact. |
| S16 | Windows native checkpoint writes passed USA → Europe → USA and Europe → USA → Europe with isolated copies. Gear and skill edits across regions are exercised in synthetic card tests. |
| S17 | Manual directory copies and the four transfer steps passed locally on Windows. The Windows → Ubuntu → Windows workflow requires a CI run. Physical Linux and Steam Deck validation remains open. |
| S18–S20 | Simulated Act 3 → RTA → Act 3 → RTA across reloads verifies levels 18, 27 and 35, spent gold, item removal, equipment, skills and isolated quests. Real CON and online verification remain B71–B80 and B81–B90. |

Run `python3 -B engine/tests/rta_library_test.py` for isolated acceptance tests. Related suites are rta_pcsx2_test.py, rta_save_reset.py, rta_profiles.py and rta_content.py. The transfer workflow contains only synthetic saves.
