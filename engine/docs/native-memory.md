# RTA eight-player memory investigation

The original hero and network arrays both end after P4. Increasing the
count in place would overwrite unrelated state, including the tables the
constructor uses. The five-seat lobby should keep its current fallback.

## Reproduce the address experiment

From the checkout with both editions built, run
`./engine/tools/portable/python/python.exe -B engine/tests/rta_native_memory.py`.
Add `--sites` for the list of candidate instruction addresses. The test reads
each local `explore_ram.bin` and uses private byte arrays. It leaves game
files, memory, saves and the live lobby untouched.

| Item | USA 2.00 | Europe 1.01 |
| --- | --- | --- |
| Hero count | 0x4d8ae0 | 0x4da3e0 |
| Hero array, stride 0x4c30 | 0x4d8af0 | 0x4da3f0 |
| First invalid row, P5 | 0x4ebbb0 | 0x4ed4b0 |
| P5 actor pointer at offset 0x43d8 | 0x4eff88 | 0x4f1888 |
| Skill table containing that pointer | 0x4ef538 | 0x4f0e38 |
| P6 would overwrite the inventory owner | 0x4f4074 | 0x4f5974 |
| P7 would overwrite game type | 0x4f6bf8 | 0x4f84f8 |
| P8 would overwrite creation templates | 0x4fbbf8 | 0x4fd4f8 |
| Network count | 0x4027c4 | 0x4040c4 |
| Network array, stride 0x44e0 | 0x5bf838 | 0x5c2238 |
| First invalid network row, P5 | 0x5d0bb8 | 0x5d35b8 |
| Dispatch table inside that row | 0x5d1498 | 0x5d3e98 |

The regional layout headers, `nativeProbe::Layout` in
`engine/runtime/src/rta_room.cpp` and the roster definitions in
`engine/runtime/include/ps2/rta_scene.hpp` give the reference addresses.

## Result

The two arrays alone need 297,088 bytes for eight seats. Both regional
images passed the isolated experiment for all eight owners.

1. Copy the constructor address setup at 0x1a2154 (US) or 0x1a2aac (EU).
   Change only the high and low halves of the hero base at offsets 4 and
   12. The separate globals at the old P5 base plus 4 and 8 must stay put.
2. Replay the actor-link store at 0x1a2210 or 0x1a2b68 with synthetic actor
   pointers. Verify all links independently after all eight writes.
3. Redirect the matching network base pair in the local-player flag lookup
   at 0x131b9c or 0x131bac. Verify eight distinct flag reads at offset
   0x44d4. Check array guards and reject cross-row access.

This verifies the arithmetic of selected instruction sequences. It skips
the rest of the constructor, actor allocation and gameplay. The virtual
bases are test keys outside the 32 MiB guest RAM. Never pass them to
the live CPU. A global remap of the old fifth row would also redirect
unrelated reads, including the two globals.

In each image the aligned range [0x100000, 0x400000) contains 637
`addiu` instructions from zero with immediate 0x4c30 and 26 with 0x44e0.
These are search candidates. The scan can include data, misses other
address forms and cannot establish complete coverage. Review individual
call sites, including field-relative addresses and loops that advance
an existing pointer.

## Other limits to address before live expansion

- The serialized party starts at 0x320 with four rows of 0x4c3e.
  Shared world records start at 0x13418, exactly where P5 would land.
  Preserve that boundary and store any extra heroes separately.
- The rollback reservation in `rta_skill_rules.hpp` ends at 0x70000.
  Extending the 6,144-byte blocks from 0x6a000 through eight owners
  would reach 0x76000 and overlap wave data at 0x72000.
- In `rta_motion.hpp` the four custom animation banks span 0x80000
  through 0xfffff. P5 would start in executable space at 0x100000.
  Lower addresses already host tree art, skill pages and pet state.
- `champions/entities.hpp` returns 4 as the invalid inventory seat.
  Both that header and `champions/frame.hpp` expose four status entries.
  The live bridge still needs distinct ownership, input and rollback
  records for every extra seat.

Before enabling a larger native count, verify every reader and writer
against an owned allocation, including rollback and renderer access.
Run initialization and subsequent updates under instrumentation with
the original four seats present. Stop on an unexpected alias or write.
