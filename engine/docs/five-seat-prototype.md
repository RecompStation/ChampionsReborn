# Five-seat experiment

Choose [Native 5P](native-party.md) for the experimental US native actor
session. Ordinary lobbies continue to use the prototype below.

## Five-player RTA campaign lobby

All five players need a current launcher, rebuilt game, matching official
content and a room service from this branch. Start **Play** and host or join
through the usual multiplayer menu. Choose an RTA campaign, have each player
create or import a character and start when all five are ready. CON, arena
modes and rooms with older clients retain the four-player limit.

For a private test on one Windows PC, use the root development launcher
with RTA USA v2.00. Open the launcher five times. Click **Local 5P lobby** in
the first window, then in each of the others. Host in the first game, enter
its code in the other four, and keep the first game open. This uses a
loopback-only service on port 20975 and read-only game sessions. It does
not change rooms.url.txt. With multiple launchers open, **Play** also offers
the local lobby. Choose the same service in every window. Check the count
next to the room code before inviting players. A lobby showing 1/4 cannot
accept a fifth player.

The local lobby enables the Reborn Renderer for each game session, including
new instances that normally use Original. It supplies the fifth model and
walkable spawn positions. On a configured service, select Reborn Renderer
on all five clients before launch. Original rendering supports four seats.

P5 uses the ordinary controls and a native inventory. P1–4 retain their
original records. On P5's machine the fourth native record holds P5's own
hero. Each client draws the missing member from the corresponding owner's
position, animation and outfit selectors. The five HUD panels are 75% of
their usual width. Each owner supplies their own level, HP and mana.

The projected marker samples the disc's halo texture at 45 points using
the field camera and the game tick. In US combat, the omitted hero can
draw enemy attention. The bridge limits position corrections and matches
forwarded strikes by spawn when a creature's slot differs. Run
`engine/tests/rta_five_combat.py` to exercise these cases in synthetic RAM.

For the Windows US combat regression, set `ROOM_LOOPBACK_ONLY=1` and
`RTA_DISC_TRAVEL=1` and run
`dotnet run --project Tests/RoomTests -c Release -- --game --launcher-defaults --party-five --five-duel`.
The test places P5 near an encounter in Lost Battleground after travel.
Only P5 attacks. Each client must see the hits and native party rewards
without a character mismatch. This exercises the launcher fallback.
Add `--native-actor --native-distinct --keep-artifacts` to exercise the
native implementation with a race absent from the host's first four heroes.

P5 can correct a replicated P1–P3 gold amount only when the four other
clients agree on the balance, the pickup histories match and the roll
difference accounts for the entire discrepancy. The character checks
still block saving on disagreement. Run `engine/tests/rta_five_wallet.py`
to check the guard conditions. If a mismatch appears, retain all five
room logs and rejoin before saving.

This remains experimental. The native scheduler and save format still
have four records. The two party layouts can differ for interactions such
as shared loot, collision, enemy decisions and quest triggers. Don't rely
on the host world file to store all five heroes. Use disposable saves.

Run `dotnet run --project Tests/RoomTests -c Release -- --game --launcher-defaults --party-five`
after building Rooms and the US runner. Set RTA_DISC_SHOTS=1 to keep captures.

## Separate offline movement and combat test on Windows

Open the project-root development launcher with Return to Arms USA v2.00
selected and built. Choose **Offline P5 test** beside **Play**. A first launch
can take several minutes while a scripted offline character creation run builds
the four-player hub snapshot. Later launches reuse it. The launcher uses temporary
save, quick state and memory card paths. Close the game to end the session.

Control player one normally. Look for P5's turquoise ring and separate health
bar. Stay near P1, who controls the camera. Test keys take priority here.

| Key | Action |
| --- | --- |
| B | Take the party from the hub to Lost Battleground once per test |
| I / J / K / L | Move P5 up / left / down / right relative to the camera |
| U | Swing at a nearby enemy in front of P5 |
| P | Open or close P5's inventory while combat continues |
| I / K, then U | Select an item and equip or remove it |
| O | Regroup with P1, or revive P5 at zero health |

P5 starts with independent copies of the axe, club and leather gear. Only
one weapon can be equipped at a time. Changing equipment leaves P1–4 alone.
The starter bag lasts for this session. P5 uses P1's appearance and has no
loot pickup, quest interactions, saved progression or network seat. Movement
samples terrain height but lacks wall and actor collision. This test is
available only in the development checkout.

After the introductory scene, move P1 toward the enemies and put P5 in
front of the group. Face the enemy before swinging. Nearby enemies can
choose P5 as their target. P5 has 100 HP and uses a prototype melee damage
formula with armor reduction. Spells and projectiles are outside this test.

For an automated check, run the root launcher with `--check-fifth`. It verifies
the button, equipment change, movement, swing and travel to the battle area.
Inspect the captures and run.log under engine/build/fifth-check. The cached
machine state in engine/build/fifth-boot is local game data. Do not distribute it.

After creating the hub snapshot, run
`./engine/tools/portable/python/python.exe -B engine/tests/rta_fifth_combat.py`
from the root to test enemy targeting and hits in both directions. It moves
a disposable copy of the party near a spawn in Lost Battleground.

## Separate network test on Windows

From the repository root, with .NET 10 and the bundled LLVM toolchain available,
run `./Tests/FiveSeats.ps1`. Build outputs stay in `engine/build/five-seats`.
No ISO, account, game launch or save library is needed for the arena.

Five instances of OnlineRoom in one test process use separate WebSocket connections
to a local service. Each publishes its own card and name, accepts the roster, and
exchanges encrypted eight-byte controller samples. The test verifies all 40 bytes
on every tick after the normal three-frame delay. At tick 60 it performs the real
area-change handshake, checks session and slot ownership, and continues through
tick 120. Area 42 is a test identifier. No map loads. The test also checks
rejection of incompatible clients, a sixth seat and shutdown after P5 leaves.

For keyboard control, run `./Tests/FiveSeats.ps1 -Play` in an interactive terminal.
Use WASD to move 5, E to swap weapons, Space to hit X within four cells and Q to
quit. Players 1–4 follow scripts. Each client independently advances its own
five-player arena via FiveArena.cpp. It reuses weapon ID checks, radius conversion
and effect scaling. Positions, weapon switches and damage are test mechanics.
There is no campaign AI, animation, inventory, loot, save or checkpoint handling.

The test service requires a ROOM_TESTS build, ROOM_TEST_FIVE=1, loopback, no trusted
gateway, the test5 lobby header and versioned character staging. The service keeps
test rooms separate. The normal build refuses the header even with the flag set.
The test client uses a 36-byte snapshot and 75 bytes of hero names. Party schema 2
puts slots at bytes 60–64 to avoid the native offer at 34–39. The console
test does not cover native BD3F controller packets or direct UDP.

## Native feasibility

After building both RTA editions, run
`./engine/tools/portable/python/python.exe -B engine/tests/rta_fifth_layout.py`.
The probe reads the two explore_ram.bin files and replays the address setup and
actor link instructions in scratch memory without running the rest of the constructor.

| Native location | US | European |
|---|---|---|
| First live hero, stride 0x4c30 | 0x4d8af0 | 0x4da3f0 |
| Hypothetical fifth hero | 0x4ebbb0 | 0x4ed4b0 |
| Fifth actor link at +0x43d8 | 0x4eff88 | 0x4f1888 |
| Skill table containing that link | 0x4ef538 | 0x4f0e38 |
| Fifth network row, stride 0x44e0 | 0x5d0bb8 | 0x5d35b8 |
| Existing table inside that row | 0x5d1498 | 0x5d3e98 |

The constructor uses globals at offsets 4 and 8 inside the hypothetical fifth
hero. Redirecting the record and binder base to an abstract fifth location
preserves the other four links in the probe. That location is not a guest
allocation. See rta_room.cpp (discAddr and nativeProbe) and rta_scene.hpp.

Other independent constraints apply to RTA and the shared CON systems.

- The native mask still represents four records. The relay carries five
  distinct sender IDs, a separate campaign transfer ID and authenticated
  snapshots. P5 maps to native index 3 only on its owner.
- The native serialized party ends at 0x320 + 4 × 0x4c3e = 0x13418. That is the
  start of shared campaign records. Keep native counts capped and design a
  versioned extension before any additional hero can persist. Universal Save
  readers, checkpoint ownership and CON resume must agree on hero identity.
- GameSnapshot has four status entries. inventorySlot uses 4 as an invalid owner.
  Skill rollback reserves 6144 bytes per player from 0x6a000 to 0x70000. A fifth
  player also needs separate input, friendly targeting and equipment ownership.

Five separate native records on every machine would require relocating
all of these structures and updating the disc code that accesses them.
