# RTA player initialization

The branch's five-player fallback exchanges five heroes in `Lobby::launch`,
then installs four on each machine. The fifth machine swaps records 4 and 5
before the installation loop. A successful lobby import establishes that
all five cards arrived. It does not establish that five live actors exist.

## Calls and data dependencies

Addresses are hexadecimal guest PCs from the two generated
`explore_ram.bin` files. The lobby rows describe what the host-side
replacement calls, while the remaining rows describe disc code.

| Step | US | EU 1.01 | Input or effect |
|---|---|---|---|
| Lobby creation | 1E3BA0 | 1E4964 | Opens normal character creation |
| Finish creation | 2247EC, 216C80 | 225998, 2178B0 | Materializes and packs the character |
| Lobby installation | 216EA8 | 217AD8 | Takes seat in r4, clears old actor link and rebuilds inventory references |
| Equipment lookup | 216E10 | 217A40 | Resolves an item index against the supplied hero, including index zero |
| Lobby inventory pass | 1BE1D8 | 1BEEF8 | Walks three bags, computing both item and count addresses from seat |
| Level spawn loop | 321288–3214B4 | 3224F8–322724 | Iterates the player count, checks health and slot eligibility |
| Network eligibility | 13DD40 | 13DD88 | Online branch checks a separate table with stride 44E0 |
| Actor allocation | 14FDB8 | 14FDA8 | Takes 0x590 bytes in r4 and returns a pointer in r2 |
| Normal constructor call site | 321414 | 322684 | Calls the player constructor with r8 zero |
| Other live call sites | 1BD154, 1BD1B8, 30604C | 1BDE74, 1BDED8, 3071BC | Also pass r8 zero |
| Alternate call site | 19B014 | 19B8D8 | Passes r8 one, skips the ordinary actor binder |
| Constructor | 1A1D28 | 1A2680 | r4 actor, r5 position pointer, r6 heading, r7 seat, r8 alternate mode |
| Post-bind lookup | 1B2470 | 1B31B8 | Takes seat and recomputes the hero address to find its actor |
| Party refresh | 1B6458 | 1B7180 | Walks the full player count and recomputes stats |

For seat `s` (zero based), position comes from `4F70D0 + 12*s` in US
or `4F89D0 + 12*s` in EU. Heading comes from `4F8410 + 2*s` or
`4F9D10 + 2*s`. The online eligibility byte is at `5C3D0D + 44E0*s`
or `5C670D + 44E0*s`. These need separate handling when enlarging the
party. In particular, a successful actor allocation cannot bypass a
rejected eligibility check.

## Constructor boundaries

Offsets below are relative to the constructor, common to US and EU.

| Offset | Operation |
|---|---|
| +70 | Reads the race from hero+54 before the base actor constructor |
| +2B8, +378 | Resolves appearance fields at hero+20 and hero+22 |
| +438 | Loads the party base for the third lookup and actor binder |
| +4D8 | Writes the seat into actor+3C8 even when the binder is skipped |
| +4F4 | Writes the actor pointer into hero+43D8 for ordinary players |
| +610 | Calls the post-bind lookup with the seat |
| +730 | Calls the party refresh |
| +73C, +780 | Resolves two 64-byte clear ranges beginning at hero+4A88 and the final flag at hero+4BC8 |

The native hero array begins at 4D8AF0 (US) or 4DA3F0 (EU), stride 4C30.
The resource globals immediately after its fourth row must remain in
place. A replacement that only redirects the binder misses earlier model
reads, inventory fixups, post-bind lookups and later clears.

## Reproducible scratch probe

From the repository root with both editions built, run
`./engine/tools/portable/python/python.exe -B engine/tests/rta_native_init.py`.
The probe reads the two generated images and uses a sparse Python mapping
for its stack, actors and eight contiguous synthetic heroes. It redirects
specific upper-address loads only inside this mapping. Its addresses are
test identifiers, never candidate guest RAM allocations.

Both editions passed eight independent record checks. The probe executes
the two lobby helpers on ordinary synthetic bags, including 48 item visits
and 160 equipment slots per edition. It stubs catalog decoding and avoids
the special item-removal path. It also checks the live constructor call
sites, replays selected address calculations and actor stores, and follows
the post-bind lookup through its first actor read. It verifies the final
clear destinations without executing the clears.

The probe does not execute the whole constructor, allocate an actor in
the live world, run scene or AI updates, or write any save. Those need
independent evidence from the game runner. Keep the four-row count in the
ordinary game until every direct indexing path is safe.
