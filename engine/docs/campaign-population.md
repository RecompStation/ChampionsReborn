# P3 · Populated CON travel in Reborn

## In-game checks

Use the installed donor indexes and local RTA discs. Run these commands from the repository root. Add `-HostRegion Europe` for PAL or set `-DonorRegion` independently.

```powershell
./Tests/Test-Kelethin.ps1 -Route populated,acts
./Tests/Test-Kelethin.ps1 -Travel populated,garden,hate1
./Tests/Test-Kelethin.ps1 -Automated -Route populated,acts
./Tests/Test-Kelethin.ps1 -Automated -Route populated,acts -Party
./Tests/Test-Kelethin.ps1 -Automated -Route populated,acts -ImportFrom $library
./Tests/Test-Kelethin.ps1 -Automated -Travel encounter,anthill1
./Tests/Test-Kelethin.ps1 -Automated -Travel populated,walk,island2
```

For the import test set `$library` to the directory containing the Universal library's `current` pointer. The test copies only that generation into the isolated travel directory. Reborn mounts the temporary library read-only with no library session. The ordinary campaign and original library are untouched.

Select CON, create a character and use the travel prompt at the lift. With `-Travel`, choose a destination with PgUp/PgDn before interacting. Return at the same point. The manual linked route uses physical exit positions where available. A scripted transfer without a physical trigger uses a test prompt near the arrival. Each route stays in the same game window. Without the `populated` prefix the P2 terrain probes remain available.

## Evidence and limits

- Both US and EU hosts completed the 18-area chain across five acts and returned to Kelethin with a new hero, an imported hero and a local pair. Automated transfers use temporary prompts and prefer supported positions clear of nearby packs. Manual arrivals use the original entrance selection. The native placement trace only checks a subset of actor types.
- Individual combat replays recorded enemy health decreases in faydark1, anthill1, island2, garden and hate1 on both hosts. The encounter test places the hero on supported ground near a real group, sends attack inputs and checks the same actor over multiple frames. It does not grant damage or simulate outcomes. These checks do not establish AI or balance parity.
- Individual populated crossings passed on each host in orccave1, anthill1, island2, garden and hate1. Use one area per walking replay. In a multi-area walk enemies can interrupt the return input. A failed return fails the replay.
- Both hosts passed Kelethin shop, repeat merchant purchase, basket destruction, two-player inventory ownership, keyboard/pad prompt switching, gameplay toggles, movement, and import through CON back to RTA on a copied library. The purchase uses the existing test wallet. The automated acceptance replay checks ground details and loot beams in the menu. The same input and movement checks passed with classic text requested at 4:3 on US and 21:9 on EU. These replays compare the prompt changes and do not judge typography or aspect quality. Visual comparisons, remapped devices, language, audio and renderer combinations still need hands-on checks.
- All 35 shared Reborn skill tests passed with `--rooms`, including cross-region cast timing and summons with both host assignments. These use Reborn room tests. Remote CON progression, reconnects and owner saves remain unverified.
- Both host data sets passed all 84 race/class equipment builds and the level 80 reward boundary. The hero tests cover 122 skill placements, reordered custom trees, traits, gear variations, modifiers and companion assets. The trading and item tests matched 1,160 regional records. These are data and system checks. They do not prove every skill effect, item socket, cosmetic or pack update in a live CON encounter.

## Placement audit

```powershell
$hosts = @(Get-ChildItem isos/*Arms*iso | Select-Object -ExpandProperty FullName)
engine/tools/portable/python/python.exe -B engine/tests/con_population_test.py engine/build/con-test-us engine/build/con-test-eu @hosts
engine/tools/portable/python/python.exe -B engine/tests/con_hero_test.py @hosts
engine/tools/portable/python/python.exe -B engine/tests/con_items_test.py engine/build/con-test-us engine/build/con-test-eu
```

The same builder stages travel and checks translation, facing, property round trips and repeated path points. Each of four host/donor combinations covers 71 default layouts. Counts describe staged records, including presentation layouts. They are not totals of enemies encountered during an ordinary playthrough.

| Record | US donor | EU donor |
| --- | ---: | ---: |
| Combat | 2,523 | 2,523 |
| Speakers and NPCs | 90 | 90 |
| Loot and containers | 457 | 457 |
| Breakables | 1,064 | 1,064 |
| Doors, traps and generators | 158 | 158 |
| Lighting and fire effects | 1,456 | 1,456 |
| Wildlife | 1,052 | 1,053 |
| Wildlife paths | 58 | 52 |

Preserve identities. Flag unresolved encounters and never fill them with unrelated enemies. The following exceptions remain visible in the staging output.

- Khathuun has 18 placed Cthulu groups across four layouts out of 71 raw groups. The model exists. A direct factory trial produced zero rendered combat actors. Keep all of these groups unbound pending a real actor implementation.
- Ocefloor has one anonymous NPC generator without an identity or dialogue binding. Lava2's g_wizard asset exists on the donor and lacks a matching standalone host archive.
- The floor pass adjusted 244 positions per default regional layout set. Seven container positions lack a safe nearby match. Inspect one dt_potb in des1, four baskcold in frozesea and two Chest records in gothic2. Preserve these authored positions until the correct floor is established.
- Travel defers 168 wait-marked records per donor and strips story callbacks and quest rewards. P4 owns activation, dialogue and persistence of these events. Savepoints and story gates stay outside disposable population. P5 checks area access and progression dependencies in game. P8 covers full normal-menu playthroughs.
