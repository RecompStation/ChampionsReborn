# Native Party for up to eight players

## Try Native Party

Rebuild Return to Arms once after updating the launcher. Disable modified
packs. On a Windows development checkout, open **Native Party** and
leave **Use a local lobby on this PC** checked. Start the first window
before joining from the others. Host in the multiplayer menu. Select
**Max Players** and use left or right to change the limit from 2 to 8.
Guests join by code and adopt the limit automatically. Once everyone
present has chosen a character, start the campaign with any number of
open seats. The host can also start alone.

Packaged Windows and Linux launchers use the configured room service.
The server must support version 5109. Lobby updates carry eight rows.
When the room starts, each client switches to the actual participant count.
Older fixed-size rooms use versions 5105 through 5108. No public service is changed by a local build.

The online HUD anchors your hero at the left and fits teammates in one row.
You see health, mana and experience for your own hero. Teammates show their
name, level and health.

Use your chat binding to type in the lower-left window. Enter sends the
message and Escape cancels the draft. Names and the typing arrow use the
same colours as the HUD. The window closes after ten seconds without new
messages unless you are typing. Starting a draft brings recent messages
back into view.

On a compatible relay, a lost guest's hero in an expanded room keeps the
same seat and receives neutral controls. The hero remains in the world and
may take damage. The remaining players can save again after a fresh character
check. A replacement can join only before the campaign starts. Host loss
or a voluntary party exit can still end the room.

### Host authority

In RTA and CON, compatible staged relay rooms with 2–8 players negotiate
host authority automatically. Check the game log for `host authority negotiated`.
Set `RTA_HOST_AUTHORITY=0` before launch to test the previous input-only
path. The original five-player prototype stays on its existing protocol.

Each client runs the native game and predicts movement. The host approves
ordered commands for equipment, inventory, merchants, dialogue and travel.
When a character is temporarily unavailable, the host can hold that player's
commands for up to 30 simulation steps. Other players can keep acting.
The host checks the owner and inventory again before applying the original
command. A changed item, expired action or departed owner cancels the action.
Retry if the game says the action is no longer available. All clients need
the updated runtime for this feature.

The host starts the step with a common seed, speaker, party and world state,
and any checkpoint revival. It then runs the step first. Guests consume the
host's combat values, death decisions, rewards, enemy actions, targets,
placement, drop rolls and item descriptors at the corresponding native calls.
The same record commits changed bags, equipment, gold, mission and shared
story flags before presentation. Item definitions, enemy references and
travel destinations resolve against local data. Private saves, camera,
animation and sound stay local.

These guarantees depend on matching native hooks and the AUTH3 room
service. The host orders cinematic starts, clock advances, skips and
completion. Guests run the native callbacks against their local scripts.
An early guest trigger waits for authorization. A delayed guest can consume
the ordered cues for up to 36 steps per unresolved cue. P1's speaker,
completion mask and catalogue destination are checked again after guest
presentation so a local callback cannot replace the confirmed transition.
An incompatible callback sequence can still stop the affected simulation.
The relay can replay recent missing messages for the original seat. It
cannot run the campaign or take over if the host quits.

Clients request a fresh host update after recoverable combat, pickup,
dialogue or travel differences. They skip duplicate callbacks and avoid
replaying rewards. A late dialogue action may be declined by the host if
its speaker has already left. Unverifiable owners and malformed records
still stop the affected simulation.

Clients pause saving during a checksum disagreement. The first dispute
triggers a world refresh and a full rotation through all party bags, one
per step (up to 24). Three consecutive matching checks clear that peer's
warning. An ongoing mismatch at 36 ticks
lets the host isolate the affected guest. In an expanded room the lost
seat stays parked. A guest loss interrupts staged writes. The launcher
compares every hero on all surviving clients every 300 inputs. The first
response after the loss may be cached, so only a later matching result
can clear the save hold. A new loss restarts the check. Pending repairs
and unresolved mismatches continue to block saving. Players must reopen
the browser and confirm a new write after an interrupted save.
Guests request fresh state when checks disagree, including specific
inventory bags. The host rotates through requested bags so repeated
requests for one player cannot delay everyone else indefinitely.
Periodic bag updates also run in the background.
Each enemy lifetime has a host generation. Guests can rebind a missing
registration or reuse a previously recorded local factory call when the
actor and its resources still match. A full drop refresh reconciles duplicate
stacks individually and uses native placement and removal without awarding
another pickup. Flying drops wait for landing. Missing recipes, unsupported
props and already processed deaths cannot be reconstructed generically.
Unresolved differences block saving. A brief socket drop can resume
the original seat while both the game and launcher remain running.

Run `python engine/tests/room_stress.py --cases authority --players 2 8`
for private mixed-region fault tests. They interrupt guest and host sockets,
perturb position and random state, create and remove a test drop, and send
15 bad checksums. They overwrite the guest's speaker and destination after
commit and verify both are restored. Each guest also tests an extra strike callback and a missed
pickup, then checks for a confirmed recovery. The expanded RTA case also checks enemy registration recovery
and checkpoint revival. Use
`--cases regression --players 2 --lockstep` for a fallback comparison.
Use `--cases isolate --players 2 8` to inject persistent guest check failures
and verify that the healthy players continue.

### Saving

Native Party starts read-only each time. A read-only host can choose an
existing world in the lobby. Card writes stay in a temporary session.
Back up Universal Saves before enabling persistent saves.
Only the first window on a PC can opt in to **Allow saving my hero this
session**. Confirm the save and slot in game. The library stores the local
hero with the campaign state. The game rejects unconfirmed writes and
cards that do not match the local lobby hero.

In host-authoritative rooms, card changes stay temporary until the local
save screen confirms success. If a repair interrupts an overwrite, the
previous save stays in place. Reopen the save screen after recovery to retry.

For comparison, **5 players (original native prototype)** runs the previous
US-only read-only mode (version 5001). **Local 5P lobby** still runs the
[projection fallback](five-seat-prototype.md).

## How it works

Four hero records remain in the original game array. P5 through P8 each
have their own record, actor, controller history, command queue and outfit
data. The scheduler maps one additional hero at a time into the fourth
record during that actor's turn and restores P4 when execution switches
threads. Each machine simulates the same order. Local camera prediction
and menus temporarily use the local hero's record. Increasing the original
array in place would overwrite unrelated game state.

## Original five-player investigation

1. [Creation](native-init.md). Traced both editions from creation through
   lobby character transfer, bag repair, eligibility checks and actor binding.
2. [Limits](native-memory.md). Mapped four-row boundaries, including where
   P5 would overwrite resource globals, pad configuration and saved world
   data. The instruction search is a candidate list, not exhaustive coverage.
3. Relocation. Tested eight contiguous records in private memory for both
   editions. The US interpreter replay redirects only observed address
   calculations. Its synthetic addresses belong to the test process.
4. Construction. Replayed the host's four records plus the fifth lobby card
   (Vah Shir, class 5). The original US bag routines, allocator and ordinary
   constructor returned. P5 received actor 0x6cc358 with owner 4 in two test
   runs. The constructor uses P4's position as a fixture and bypasses the
   level spawn eligibility loop. This does not choose a safe spawn point.
5. [Simulation](native-loops.md). The original party stat pass visited all
   five. Each actor resolved the corresponding health field and copied it
   to its own actor. Both editions' isolated enemy credit loops found five
   and eight owners. See the separate live test below.
6. Lobby. The local five-client test supplies the host memory and all five
   cards after a successful session. The replay reads this capture offline.
   The fallback uses four native seats per client and a projected
   fifth character. P4 and P5 reached distinct positions and all five clients
   verified shared frames through tick 1200 on that path.

## Reproduce on Windows

Use a local US RTA build with the branch's five-seat runner and a linked
US disc. Run from the repository root in a fresh PowerShell session.

```powershell
dotnet build Tests/RoomTests/RoomTests.csproj -c Release
$env:ROOM_LOOPBACK_ONLY='1'
$env:RTA_DISC_TRAVEL='0'
$env:RTA_DISC_SHOTS='0'
$env:RTA_LAYOUT_TRACE='1'
dotnet Tests/RoomTests/bin/Release/net10.0/RoomTests.dll --game --launcher-defaults --party-five --native-capture --keep-artifacts
```

Pass the printed test folder as the final argument below. Use only trusted,
locally generated captures. Keep the memory images and party cards private.

```powershell
./engine/tools/portable/python/python.exe -B engine/tests/rta_native_lab.py "engine/games/rta/room-tests/lobby-<id>"
```

The test reads the first 32 MiB of host.ram and the last card in party.bin.
guest.ram is retained for comparison. Only the lab process sees the changed
count. The interpreter runs with isolated interrupt and device handling and
a bounded instruction budget. The original heap ran out during the request
for select2.lmp after vashir.lmp. The successful replay uses a separate
32 MiB buffer for archive allocations, treats shrinking as a no-op and
reads the two archives from the local disc index. It checks the original
four hero records and permits specific resource-cache changes in the
following record-sized range. Other globals and embedded pointers still
need auditing. No game data is written back.

## Live scheduler test

Replace `--native-capture` with `--native-actor` in the command above.
Set `RTA_DISC_TRAVEL=1` and add `--native-distinct --five-duel` to test
equipment changes, spending a test skill point and a P5-only encounter after travel. The fixture
places P5 near the encounter and leaves the other players at spawn.
For the expanded test, also pass `--native-count=8` (or 5, 6 or 7).
Add `--mixed` to alternate US and EU clients. Build Rooms/Rooms.csproj
in Release configuration first. Each run uses a separate test library.

Each runner decodes the additional controller using a separate predictor.
On area entry it allocates a separate actor and calls the ordinary
constructor. The inventory is unpacked once and carried across travel.
The US 0x1A5030 hook maps the additional hero's record, pad, button
history and camera into the fourth slot during its scheduled turn.
The runner restores the resident hero on thread switches and at the
0x1AC764 return. All clients simulate the same order from P1 through the final seat.
Between frames each extra client maps its hero into the fourth menu slot for local
inventory and camera controls. The renderer samples the additional
actor's pose and receives outfit details from its owner. During loading, the
fourth slot measures each distinct race using it before allocating the ten
equipment buffers. Each buffer needs the largest size requested for that
piece. An oversized armor load can otherwise overwrite the next heap header
and stall a later allocation, such as Firiona's dialogue.

The original five-player fixture checks 1199 updates through tick 1200 and positions across
two separate input windows. P4 moves on frames 360–389. The test takes a
stationary sample at 440 after residual movement has settled, then moves
P5 on frames 450–479. It checks motion during each input and compares
the settled coordinates with the owner's report. The combat replay checks
that enemies target and hit P5, that P5 lands a killing blow, that each
kill awards XP to five heroes and that all clients agree on the world
checksum and combat counters at tick 2100 after travel.

## Expanded test options

Use `--native-actor --native-distinct --native-count=8` with the live test.
Set `RTA_DISC_TRAVEL=0` unless testing travel. Add `--mixed` to alternate
RTA editions. For `--native-con --mixed`, the harness also alternates CON
editions. It needs prepared assets for each combination under
`engine/build/native8-con/con-assets/<rta edition>/<con edition>/current`.

Expanded native clients compare each confirmed world checksum with every
other participant before the four-controller mapping can hide extra seats.
With eight players, each client reports 2,100 comparisons per 300 inputs.
Character mismatch diagnostics identify P7 and P8 separately. Replays also
walk the game heap after each confirmed frame and compare world samples
across clients in order, including after area changes reset the input tick.

* Add `--mixed-classes` to a new non-duel party to exercise different
  equipment sizes across the P4/P5 boundary in either campaign.
* `--native-save-replay` gives each process a separate initialized Universal
  library. Each client must publish a new generation with only its own hero.
  Run separately from travel, shop and loot tests.
* To test loading, set `RTA_TEST_WORLD_LIBRARY` to a disposable host
  library generated by the save replay, then use `--world-picker` instead
  of `--native-save-replay`. The harness copies the active generation,
  starts a new party and checks that loading left the copy unchanged.
* With `RTA_DISC_TRAVEL=1`, use `--native-gate-replay` separately in RTA.
  The last seat uses a scroll in Lost Battleground and returns from the
  hub. Each client checks the return coordinates for P5 and above.
* Use `--native-dialogue-replay` in a new RTA party with travel off.
  After the movement checks, P1 approaches Firiona Vie and skips her
  dialogue. Each client must receive both acknowledgements from every
  player and continue synchronizing through input 2400.
* `--native-loot-replay` checks private and shared pickups using generated
  drops. `--native-shop-replay` exercises purchases and sales in RTA.
* With `RTA_DISC_TRAVEL=1` and `--five-duel`, add `--native-revive-replay`
  for six to eight players. This forces a death and moves a rescuer to a
  checkpoint. The test requires a live replacement actor on every client.
  Use `--revive-p5` for five to eight players to have the rescuer arrive
  before P5's countdown expires. Every client must report the same
  checkpoint and revival tick and continue through the combat checks.

Expanded seats share a resurrection countdown driven by confirmed world
steps. On each eight-tick pulse the simulation checks living heroes against
recent checkpoint positions before local prediction or camera updates.
The local save prompt does not decide whether a hero is revived.

## Reusable multiplayer stress suite

Run from the checkout root with the local relay and RoomTests projects
restored. The suite builds both .NET projects in Release. It never contacts
the public room service. The network cases use scripted protocol clients,
so they also work without game files.

```powershell
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases offline network --all-regions
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases regression disconnect
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases solo parity survivor-save
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases survivor-save --players 8 --crash-seat 4
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases disconnect --players 5 --crash-seat 4
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases revive --campaign rta --players 8
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases roster interaction wipe save --players 8
./engine/tools/portable/python/python.exe -B engine/tests/room_stress.py --cases endurance --minutes 30 --players 8
```

Run without arguments for all cases, both campaigns and party sizes 1–8.
The solo case runs once per region regardless of the multiplayer sizes selected.
Use `--campaign rta` or `--campaign con` to narrow a run. The game tests
require current US and EU runners. CON also needs the same four current edition pairs in
`engine/build/native8-con/con-assets` for every party size. Live rooms alternate US and EU clients. CON mixes
both disc editions independently across each group of four.
Add `--shots` to keep periodic frames under the reported test directory.
Expanded parties record each client's view in a separate `frames*` folder.

| Case | Sizes | What it checks |
| --- | --- | --- |
| solo | 1 | Host starts with an empty lobby on each regional edition |
| all-menus | 2–8 | Every controller opens all six pages, goes back, exits and toggles pause simultaneously |
| menus | 5–8 | Only P5–8 navigate and pause while the first four stay idle |
| defer | 2–8 | Delays character commands and checks that the original batches resume, including rotating shoppers in expanded rooms |
| parity | 2–8 | Simultaneous menus during a run with delayed commands, reconnects, dialogue and travel correction, and a full inventory refresh |
| recovery | 5–8 | Combines the host recovery probes with rotating merchants, concurrent equipment changes, a party wipe and revival |
| survivor-save | 2–8 | Disrupts a guest connection and checks disposable save generations and owners after recovery |
| isolate | 2–8 | Forces persistent checksum drift on a single guest and verifies continued play on the other machines |
| offline | Shared hooks | Combat, party survival masks, equipment, currency, checkpoint ownership, save isolation and launcher configuration |
| network | 2–8 | Lobby exit and rejoin, delayed inputs, a temporary stall, live guest and host loss, restart and missing input timeout. Also drops inbound UDP on a separate direct pair to exercise relay fallback. |
| regression | 2–4 | Seat assignment, shared world state and continued simulation in the original party layout |
| authority | 2–8 | Host and guest reconnection, missed or extra callbacks, drop recovery and checksum convergence |
| disconnect | 2–8 | Stops a guest process, checks native retirement in smaller parties and compares survivors' worlds and heap checks in expanded parties |
| roster | 8 | Starts with different character models sharing the fourth seat, checks asset selection and fails on animation clock recovery |
| interaction | 5–8 | Rotates the shopper while the other players change and restore gear on the same inputs |
| revive | 5–8 | RTA Lost Battleground combat, P5 death and early checkpoint rescue in a mixed-region party |
| wipe | 5–8 | Applies lethal falls to everyone, then requires the whole party to stay alive for 300 consecutive inputs |
| save | 5–8 | Writes each player's own library and opens a copy of the host generation in a new read-only party |
| endurance | Largest selected size above four | Repeats staggered movement with idle periods for 1–60 minutes, checking world samples, heap links and input progress |

The network case uses the production 23-second silence check for the mixed
eight-player room. Other cases use a short test deadline unless
`--full-timeout` is supplied. `--all-regions` adds US-only and EU-only
network cases. Native controller traffic uses reliable delivery, so the
test delays individual senders and checks the resulting data on every
client. The separate missing-input check waits 30 seconds in the mixed
eight-player case and with `--full-timeout`, and 700 ms otherwise.
It does not simulate a physical WAN. Lobby rejoining and creating a fresh room are
separate checks from reconnecting to a running game.

The simulation watchdog samples held inputs outside loading and private
save operations. If the same thread, instruction, return address and stack
are unchanged across at least 180 samples for 15 seconds, the affected
runner closes its bridge and stops. A gap over one second resets the
observation window. The watchdog never skips guest instructions. Look for
`native wait` and `action=disconnect` in the affected window's room log.
The relay handles clients that stop sending entirely. Temporary stalls,
normal loading and earlier committed packets have separate handling.

Each suite run creates a unique `engine/build/stress-*` directory. Check
`results.json` for commands, exit codes, elapsed time and profiles. The
process returns a failure if any case fails. Game logs and disposable
libraries stay in each listed test directory for diagnosis. Keep these
files private. `stress-metrics.csv` samples CPU seconds, private memory,
working set, handles and cumulative transport bytes every five seconds.
The transport counter includes sends and receives across clients, excluding
protocol framing. `stress-summary.json` shows peak memory and per-process
changes after a two-minute warmup when at least another minute is available.
Growth compares the median of the first and last 30 seconds after warmup.
CPU is expressed in logical cores. The soak paces the host at up to 20
inputs per second. Startup and slower clients can extend the wall time.
These headless measurements do not predict rendered FPS.

To independently recheck an endurance report, pass `--audit` followed by
the retained lobby directory, together with the original `--minutes` and
`--players` values. This checks elapsed sampling time, every expected heap
and world sample, comparison counts and early disconnects. It does not
replace the live harness's movement, equipment and camera assertions.

## Local verification

The local network matrix covered 42 combinations across both campaigns,
US, EU and mixed rooms at every size from 2 through 8. Mixed-region live
clients passed the two-, three- and four-player checks and three-player
guest loss in both campaigns. Eight-player merchant and equipment tests
rotated every shopper in both hubs.

Two 30-minute mixed-region movement runs matched through input 37,200
on all eight clients, with 124 world and heap samples per client. The
original test also started motion on the last stationary sample. This
failed the separate movement assertion in both campaigns. After separating
the two input windows, one-minute replays passed the movement checks in
both campaigns. The long runs preceded the defeat fixes below.

On a full wipe, PAL startup timers used 200 ticks while US clients used
240. The negotiated online clock now converts untouched PAL timers once
at startup. The checkpoint reload path also restores downed heroes beyond
the fourth slot after the game confirms there are no survivors. Normal
travel keeps the existing HP values. Both mixed-region eight-player
wipe replays passed. Every client saw all eight heroes alive for 300
consecutive inputs after reloading. Both four-player regressions also
passed again after the timing change.

Windows loopback sessions with eight clients and mixed US and EU editions
passed RTA combat, private and shared loot, shop transactions, travel and
checkpoint revival. Six US clients and eight mixed-region clients completed
round trips between Lost Battleground and the hub using a gate scroll
from the last player. All clients agreed on P5 and later return positions.
Separate eight-client RTA and CON save replays each
produced eight independent hero records and distinct checkpoint positions.
New parties reloaded the RTA world with five players and the CON world
with six and eight mixed-region players through the read-only lobby.
The eight-player CON save run used different classes across P4 and P5.
The reload tests compared the host generation files with their originals after play.
The CON test covered all four combinations of RTA and CON editions in
Kelethin. CON remains experimental. Cutscene and party wipe handling were
checked offline. Eight mixed-region RTA clients passed the Firiona Vie
dialogue replay, including staggered completion. Other NPC conversations,
later CON travel and Linux gameplay
still need verification.

The replay uses scripted input and test encounters. It cannot establish
public service compatibility, network performance between PCs, or normal
play through every campaign transition.
