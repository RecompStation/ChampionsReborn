# RTA native party loops

Run `./engine/tools/portable/python/python.exe -B engine/tests/rta_native_loops.py`
after generating both editions. The probe reads local RAM images. It checks
instruction sites and replays the credit scan in a scratch mapping. No game
process, network or player files are involved.

## What the original code can do

The native enemy credit scan found all five and all eight synthetic owners
in both editions when its **contiguous party base** was redirected. It also
passed the original one- and four-player cases and rejected missing owners.
The replay uses the native count address, branch delay slots, P1 special case
and the real loop. It substitutes a pointer in a test dictionary. It does
not allocate game memory, run enemy AI or establish live XP or damage parity.

| Operation | US PC | EU PC | Dependency |
|---|---|---|---|
| Enemy credit | 111EA8–111F28 | 111EC0–111F40 | Read source reference at enemy + 0x2E4, follow +12, compare actor links. The loop starts at party + 0x9008 for P2 and advances by 0x4C30. |
| Target priority | 10E0C0–10E0FC | 10E0D8–10E114 | Compare candidate pointers with source and current target (enemy + 0x234) through the same +12 indirection. |
| Team comparison | 10DE50 / 10DE88 | 10DE68 / 10DEA0 | For players, actor + 968 supplies the index. The team byte at record + 0x4C24 is addressed through a folded constant for each side. |
| Hero health | 1A525C | 1A5B8C | Resolve actor + 968 to record + 0xAC. |
| Combat XP | 1D3150 | 1D3E84 | Index the record by the first argument and read + 0x5C. |
| Enemy damage | 116750 | 116760 | Subtract the damage from enemy + 0x228 and add it to + 0xC8. |
| Player position scan | 13AFC4 | 13AFD4 | Uses the live count, actor link + 0x43D8 and full record stride. |

Appending only extra records at a separate address would require a split
lookup even inside existing pointer walks. Keep P1–P8 contiguous in any
relocation experiment. Validate the reciprocal actor index and record link
after cloning, travel, death and re-entry. Verify that P5 alone can attract
an enemy, take damage, kill it, receive credit and use a skill with P4 idle.
Repeat with P4 and P5 exchanged. Compare all clients' state after each action.
On a fully native path, bypass the fallback's extra projected hero and
forwarded hit handling to prevent duplicate actors and double damage.

## Why the scheduler still needs work

The following PCs are US. Add 0x10 for the EU scheduler. The update loop
at 13AD6C–13AD88 follows the network count and advances two cursors by 88
and 0x44E0 bytes. The surrounding routines make four-seat assumptions.

* At 139F54–139F88, two arrays of four words begin at frame offsets 0 and
  0x10. At 13AC40 packet scratch starts at 0x20. Extending the copy loop
  would overlap P5's first value with P1's second and P5's second with
  scratch. The matching clear and restore loops at 13B13C and 13B1AC must
  move together with their backing storage.
* At 13AC9C each camera halfword is stored at 0x5D0BC0 + 2 × seat (EU
  0x5D35C0). This area is already inside a hypothetical fifth network row.
  Preserve it independently when moving the rows.
* Pad polling stops at four at US 174CB8 / EU 174F9C. The mirrored pads
  start at 0x4028D0 / 0x4041D0. After four 88-byte records the next byte
  is the session configuration at 0x402A30 / 0x404330. Relocate the mirrors,
  input records, and decoder history before processing another seat. Physical
  controller polling can remain local. Each remote seat needs independent
  decoded input at playback.
* Native admission checks four at 1347F0. In `rta_room.cpp`, BD3F byte 8
  combines a four-bit presence mask and sender. Five occupied seats need
  0x1F before shifting. Keep the logical mask outside this byte and adapt
  the local producer and consumer together. The current relay's five sender
  identities are distinct, but `discExchange` explicitly selects four for
  native playback.

Before raising the native count, audit `nativeProbe::Session`, the saved
rows, held pads, input, command tails, views, and all `Preserve` ranges.
Use isolated, read-only sessions and guards around moved data. Detect any
cross-seat write before enabling another player. The observations above
cover specific sites, not every instruction in the game.
