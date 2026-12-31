# Solo combat performance

Windows, US 2.00, v0.4.8. Both runners used the same frozen host, generated game code and initial runtime, with only the changes described here applied to the candidate. No multiplayer sessions were measured.

## 5A. Combat replays

The two timing windows cover Blood1 attacks and forward movement in Return to Arms (ticks 3100–4900) and the east village fight in Champions of Norrath (9000–10500). Timing uses advancing updates with CPU pass tracing enabled. Offscreen captures start after each window. The separate profiler runs include capture overhead and should be used for attribution only.

Five alternating pairs per game follow an initial validation pair. Each row gives the median of the five per-run statistics, in milliseconds. Lower is better.

| Game | Mean update | p95 | p99 | Median objects pass |
| --- | ---: | ---: | ---: | ---: |
| Blood1 | 4.036 → 3.868 | 4.849 → 4.658 | 5.379 → 5.207 | 0.660 → 0.504 |
| Kelethin | 4.384 → 4.211 | 5.914 → 5.721 | 7.033 → 7.093 | 0.683 → 0.487 |

Mean update time improved in all ten pairs, by 4.2% and 3.9% on the respective medians. Blood1 p99 improved five times and Kelethin p99 only twice. The slowest Kelethin samples clustered on the verbose actor logging ticks every ten updates. As a diagnostic, excluding those ticks changes median p99 from 5.49 to 5.32 ms across builds. The table retains all ticks. No measured update exceeded 33.3 ms. A trace with verbose diagnostics disabled is needed to resolve the small tail difference.

All five pairs per game matched the sampled images, gameplay memory, cycle sequences and model and effect traces. Kelethin also matched the actor history including health and positions. The status-hit hook produced no events in these standard saves. The full campaign and boss checks provide separate damage and progression evidence.

These are headless update times. The launcher, display pacing, sustained GPU load, Linux and live networking are outside the measurement. The GPU timestamps cover selected passes from a short 640 × 447 capture. The world pass includes geometry and other work, so it cannot isolate particle fill cost.

The median GPU world sample rose from 0.067 to 0.087 ms in Blood1 and 0.073 to 0.093 ms in Kelethin. The direction varied across pairs and unrelated HUD and composition samples moved too. No GPU speedup is established.

The separate 32,300-tick Norrath campaign test checked patrol movement, player survival, combat progression, village clearance and travel to Lesser Faydark. The nine village counts were 32, 29, 25, 17, 14, 6, 3, 3 and 0 on both runners. All 13 images matched and both reached 158,920,793,925 guest cycles. The longer Blood1 route matched throughout combat. An earlier menu capture differed at tick 1000 with the wall clock enabled and matched when replayed with a fixed clock.

## 5B. Spell effects and particles

The original emitter defines multiple particles from the same table. Decode each distinct definition once per pool read, retaining individual age, position, velocity, ring and draw order. Construct the quad in the destination vector. Keep the same lifetime, light, visibility and capacity tests. Nothing persists across pool reads.

* Blood1 reached 407 emitted quads with five definitions per tick in the profiled window. Median extraction took 37.1 µs. The Norrath peak at tick 8647 emitted 1,310 quads from seven definitions in 60.6 µs.
* The live samples above used additive blending. The synthetic mixed additive and alpha test measured 8.29 → 4.70 µs at 180 quads, 88.69 → 49.48 µs at 1,920 and 382.96 → 217.08 µs at 8,192. Those measurements include clearing the previous batch. Sorting was measured separately and left intact.
* No individual spell was identified from the particle pages. The mixed stress case models overlapping effects. A specific combination of simultaneous player spells still needs a matching recording for an end-to-end claim.

## 5C and 5D. Enemy updates, targeting and collision

The optional [spatial probe](../tests/performance_spatial.py) relinks a test executable and samples cross-unit calls. Values below are inclusive mean µs per tick, counting idle ticks. The controller encompasses movement and combat. Local calls can bypass the wrapper and guest unwinds can shorten samples. The columns overlap and should never be summed.

| Route | Controller calls | Peak per tick | Controller mean / p95 | Targeting | WORLD grid | Support |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Blood1 3010–5000 | 3,295 | 4 | 6.79 / 24.96 | 0.11 | 18.26 | 4.06 |
| Kelethin 3500–25500 | 89,491 | 11 | 43.22 / 147.69 | 2.39 | 25.77 | 11.34 |

No isolated pathfinding bottleneck was established. Leave original AI, targeting, collision resolution and movement cadence intact. The optional status hook now validates spawn identity once before walking five timers. The custom status fixture took 37.43 → 18.05 ms for 2.56 million checks. A recycled-slot regression verifies stale effects clear before damage can occur.

The native support sampler now corrects binary32 overshoot by decrementing the magnitude one representable step toward zero. Its ordered arithmetic stays intact. On 32,768 WORLD floor samples, the Return to Arms hub took 43.49 → 32.95 ms and the Norrath entry map 16.27 → 12.55 ms. Five million conversion comparisons matched. The checked-in boundary tests cover signed zero, subnormal transitions and overflow.

## 5E. Animated actors

Before the change, actor triangle emission accounted for 3.5% of Blood1 and 5.4% of Norrath game-thread samples. Adjacent strip triangles shared converted clip coordinates, UVs and colours. The native path now prepares each corner once and emits the original triangles in the original order. Per-triangle lighting still uses the existing path. Actor assembly, skeletal transforms, animation timing and damage rules are unchanged.

The [strip test](../tests/actor_strip.cpp) compared 1,024 generated strips with the existing triangle path, including sky, restart parity, edge ordering and vertex exhaustion. All 107,172 output vertices matched byte for byte. The median of 51 alternating trials fell from 653 to 249 µs. The full update measurements include other costs.

## 5F. Interpreter and bosses

The optional interpreter trace groups charged instructions by entry address and frame. A charge measures guest work, not host time. The label timer measures validation and rebuilding only.

| Solo fight | Active frames | Charges | Peak charges per frame | Dominant entry | Label work |
| --- | ---: | ---: | ---: | --- | ---: |
| Khathuun | 1,460 | 544,472 | 1,384 | 0x000E4040 | 4.48 ms total, 5 scans |
| Orc Leader, defeat route | 6,672 | 1,352,873 | 377 | 0x000E0800 | 18.81 ms total, 3 scans |

The Khathuun replay matched 27,799,667,547 cycles, actor histories and five frames. A travel diagnostic now reports single-page areas so the verifier can recognise their arrival. An older Orc save triggered the same reset at tick 7790 on both runners, matching 15 captures. The equipped solo save defeated the leader at tick 8550 and spawned the battle plans.

## Priority 6 decision

Defer replacing additional guest subsystems. Neither label validation nor the measured enemy functions explain a large sustained stall. The remaining CPU samples favour native triangle emission, actor assembly and pose projection. Next, measure them in a threaded solo run with the same camera, output resolution and effects. If a pass correlates with slow displayed frames, test one change at a time against the same captures and guest traces.

## Repeat the comparison

Use PowerShell in `engine`. Supply matching US runners and the local US 2.00 disc. Set `$blood` to an original unversioned Progress directory with Blood1 in slot two, and `$village` to the prepared US campaign asset directory. Omit the corresponding option to test only one game. Use a fresh output directory each time. The benchmark copies the selected save generation into disposable storage.

```powershell
./tools/portable/python/python.exe -B tests/performance_combat.py $iso $baseline $candidate build/combat-pairs --rta $blood --con $village --resume --pairs 5
```

The resume option seeds a temporary Blood1 checkpoint at tick 2700 and compares every run to the power-on reference. Kelethin uses the recorded clock and inputs from power-on because game state snapshots are unavailable on that route. Each run captures 24 frames and two memory regions after the timed interval. Keep the run logs and JSON summaries. Use a separate run with `--profile --pairs 1` for sampling and counters. Tracing changes the elapsed time.

The US Kelethin directory buffer at 0x4F95C0 contains the card creation time. The [save loader](../scripts/rta_saves.py) formats a fresh card with local host time independently of the replay clock. The benchmark keeps raw memory hashes, verifies that this eight-byte entry encodes a time during the run and compares all remaining bytes. It rejects unexpected timestamp formats, missing ticks, changed cycles, different model or effect traces, altered enemy histories and changed images.

* `RTA_PARTICLE_STATS=1` records pool slots, sampled particles, decoded definitions, emitted quads, blend counts, approximate rectangle area and timings. Area includes overlap and offscreen portions.
* `PS2_INTERP_STATS=1` with `PS2_INTERP_PROFILE=1` enables aggregate and per-entry counts. Run `tests/interp_profile.py candidate.log baseline.log` with portable Python to verify counts, actor history and matching capture sets from separate directories. Use a boss recording with actual interpreter entries.
* The standalone native tests require C++20. Build `tests/actor_strip.cpp` and `tests/particle_pipeline.cpp` separately with portable clang++, `-O3 -mavx2 -ffp-contract=off -static -Iruntime/include -ffunction-sections -fdata-sections "-Wl,--gc-sections"`. Run each with `--bench`. Keep assertions enabled. Boundary and slot-reuse checks are in `tests/native_pipeline.cpp` and `tests/rta_skills.cpp`.
