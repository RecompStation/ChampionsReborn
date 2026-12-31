# CPU audit and prioritised solo optimisation roadmap

31 December 2026 · Champions Reborn 0.4.8 · Windows x64 · Return to Arms and Champions of Norrath

**Start with texture staging for both games and water ordering in Return to Arms.** Both have a profile signal, a specific redundant operation and a promising isolated comparison. Neither has a measured whole-game improvement yet. Leave the original frame limiter, thread priorities, simulation, audio timing and multiplayer alone.

This report follows [combat](combat-performance.md), [rendering](render-performance.md), [Priority 7](priority-7.md) and [frame pacing](frame-pacing-investigation.md). It supersedes the untested percentage targets for Priority 8. The earlier changes remain in the baseline. No game optimisation was shipped as part of this audit.

## Where CPU time went

At 120 Hz the rendering thread used **49.6–50.0% of measured game CPU in Blood1** and **54.4–58.9% in Kelethin**. Emulation used 24.5–26.2% and 20.0–24.7% respectively. These ranges use the five 120 Hz efficiency runs with valid thread names, excluding diagnostics. They describe the game process, not the entire PC. More rendering work runs on helper threads.

| Solo route | Runs at 120 Hz | FPS range | Machine busy range | Game CPU ms/presentation | Long gaps per run |
|---|---:|---:|---:|---:|---:|
| Blood1 | 4 | 88.23–121.01 | 67.7–100% | 6.59–9.27 | 0–35 |
| Kelethin | 2 | 106.17–119.87 | 62.2–97.8% | 6.78–10.24 | 0 |

The short window can count slightly more than 120 presentations/s. In the closest Blood1 pairing by load (b4, about 86% busy), CPU cost per simulated update was about **12.8 ms at original timing and 18.7 ms at 120 Hz**. In Kelethin's first pair with 62–65% busy, those figures were 13.4 and 13.6 ms. Estimates use CPU ms/presentation × FPS ÷ updates/s. CPU time is summed across threads and can exceed wall time. These are examples, not an estimated universal cost of interpolation.

All 18 sessions passed the cycle checks. The desktop remained in use, with several runs near CPU saturation. The slow Kelethin rendering profile (52.99 FPS, 40.98 updates/s, 12 audio underruns over the replay) is included below. Its repeat with pass timers and no function sampler reached 112.49 FPS and 59.94 updates/s at 90% machine load. Neither profiling overhead nor changes in external load can be isolated from that comparison. No sustained foreground result is claimed.

## Decisions in order

| Rank | Work | Scope | Confidence | Cost / risk |
|---|---|---|---|---|
| 1 | Avoid clearing texture words just before overwriting them | Both | High for the duplicate writes | Small to medium / low |
| 2 | Sort water by compact depth and index | Blood1 and similarly wet scenes | High locally, unknown campaign coverage | Small / low to medium |
| 3 | Avoid repeated serial texture hashes on exact repeat payloads | Both | High for traffic, uncertain hit rate | Medium / medium |
| 4 | Test avoiding full geometry comparisons during sustained dense uploads | Kelethin first, DX12 only | High for transfer density, uncertain net savings | Medium / medium |
| 5 | Reduce duplicate processing of rigid attachments | Both, strongest in Blood1 | High for repeated matrices, uncertain time | Medium to large / medium to high |
| 6 | Reduce repeated range matching at high refresh | Both at 120 Hz | Measured, substantial prior optimisation | Medium to large / high |
| Hold | General recompilation, IOP, DMA, audio, thread policy and further terrain rewrites | Both | No new broad win established | Reopen on specific evidence |

### 1. Texture staging

[Frame::bind](../runtime/include/champions/frame.hpp#L732) grows a vector of 32-bit texture words, writes a header, then copies the entire pixel payload. Growing the vector after clearing it initialises the new words first. The rendering stacks contain the path through resize and memset into bind in both games. Priority 7 reused lookup nodes. This proposal targets pixel writes that still occur on a new binding.

* Test retaining a bounded backing buffer and a **logical used length** per frame. Expose only the written prefix to the atlas, hashing, validation and upload code. Preserve offsets, capacity rejection, texture order, palette changes and reset behaviour. Do not keep an unbounded previous area's allocation or read stale words.
* Compare total CPU per update, cleared/copied bytes, peak memory, bind time and actual atlas traffic. Test growth, shrink, same-size texture replacement, changing HUD and area transitions. Reject a shortcut that just moves the cost into a per-pixel loop.
* Focused copy tests used 50 timed alternating pairs after warm-up per size. Each pair checked complete word equality including headers. With 256 × 32², 128 × 128² and 32 × 256² images, median time in µs was **18.5 → 16.0, 213.0 → 133.1 and 248.1 → 163.3**. In a separate comparison, per-pixel appends lost in every case (23.1 → 115.4, 298.8 → 889.5, 229.1 → 862.2). These are synthetic vector operations with stable sizes, excluding the rest of the renderer.

### 2. Return to Arms water

[Water projection](../runtime/include/ps2/rta_ui.hpp#L208) ran nine patches per update in Blood1 and none in Kelethin. Each patch can emit up to 900 cells. [FrameMailbox::publish](../runtime/include/champions/frame.hpp#L376) stable-sorts the full 120-byte records before taking the mailbox lock. This is separate from the previously improved terrain material ordering. Sorting and projection appeared in at least 154 and 94 of the 5,373 emulation-thread samples in Blood1 respectively.

* Trial a stable sort on 8-byte depth/index pairs followed by one gather into reusable storage. Keep equal depths in authored order. Verify identity, depth, all four corners, image ownership, additive flags and image parity. Include no water, partial clipping, equal depths and the capacity limit. Measure peak scratch memory and reject regressions in dry scenes.
* In a standalone comparison with the actual LayerQuad type, 50 timed pairs per case preserved order, depth and image identity. For 8,100 synthetic cells the median µs changed from **569 → 195** for ordered input, **683 → 371** for patch-like depth and **913 → 537** for random depth. The alternative also won at 900 and 32,400 cells in all three distributions. 8,100 is a ceiling for the observed patch count, not a count of visible cells. The test excludes GPU work and the rest of publication.

### 3. UI payload reuse

[Source::payloadKey](../runtime/include/ps2/rta_ui.hpp#L156) already checks four recent payloads from 256 to 65,536 bytes. The exact counts below show that many calls still hash the full byte sequence. Record reuse distance and size buckets before enlarging anything. Prototype a bounded cache indexed by dimensions and length with full byte comparison including palette. Keep the existing key on a miss. Handles, dimensions and addresses alone cannot establish a hit because resident textures can change in place. Test high churn and evictions, then compare hashing plus comparison and copy costs together. Stop if larger payloads seldom repeat.

### 4. Dense DX12 geometry

[Geometry submission](../runtime/include/engine/gpu.hpp#L1469) and [buffer comparisons](../runtime/include/engine/streams.hpp#L188) still pay to examine the prior data when most of it changes. Kelethin sent roughly 96–97% of requested geometry bytes in the first two profiles. Blood1 sent 46% at 120 Hz and 61% at original timing. Preserve the sparse path. On a sustained dense sequence trial whole writes, periodically probe for a return to sparse motion and invalidate or rebuild the prior mirror before reusing it. Test dense → sparse → identical, resize, area reset, device loss and overlays. Record actual bytes, CPU, transfer latency and video memory. Do not assume the entire transfer timer is recoverable.

### 5. Rigid transforms

[Model palettes](../runtime/include/ps2/rta_models.hpp#L302) replicate one transform across 64 slots on rigid objects to accommodate arbitrary joint indices. [Residency planning](../runtime/include/engine/streams.hpp#L546) converts rows and [GPU submission](../runtime/include/engine/gpu.hpp#L1574) uploads the dynamic pose data. Existing caches for skeletal poses and strip connectivity do not eliminate the rigid expansion. Measure the expansion, validation and upload separately. First try reuse within the same immutable frame. Consider remapping to a single transform only after proving joint and shader equivalence. Check weapons, hair, sockets, equipment changes, casting, curved geometry and fallback rendering.

### 6. High-refresh matching

[History::pair](../runtime/include/engine/presentation.hpp#L77) already uses a compact table and packed validation. It still matched 160 Blood1 and 466 Kelethin render-thread samples directly. Count the fraction of unchanged ordered range keys and identical vertex runs. Test a guarded fast path for proven identical topology. Require unique keys on both sides, current position and texture validation, discontinuity checks, and fallback for clipping, reorder, camera cuts and duplicates. Compare CPU per simulated update at 120 Hz and verify original timing remains unaffected. Do not reduce interpolation quality.

## What the CPU actually did

The rendering thread runs on the CPU. Its time includes preparing geometry and textures, recording GPU commands, calling driver code and managing the window. It is different from GPU utilisation. Separate worker threads also participate. Time in a sleeping thread does not consume a full processor.

### Sampling results

Two separate runs per game sampled one thread at a time. Counts below are wall-clock observations, including waits. The existing symbol report prints a limited set of functions, so families summed across printed entries are lower bounds. The rendering run redirected the profiler to the window/render thread. Its stock text header still says emulation. Profile counts are not whole-process CPU percentages.

| Observation | Blood1 | Kelethin | Interpretation |
|---|---:|---:|---|
| Emulation wall samples | 5,373 | 13,749 | Original timing, diagnostic B |
| Pacing including library waits | 69.7% | 86.2% | Do not treat these as CPU savings |
| Direct translated EE unit samples | 462 | 567 | Work spread across units |
| Direct dispatch samples | 9 | 21 | About 0.17% and 0.15% of all wall samples |
| Direct UI payload key samples | 66 | 173 | Shared work with measurable hash traffic |
| Direct IOP execution samples | 55 | 101 | Separate from main processor code |
| Render wall samples | 5,375 | 13,810 | 120 Hz diagnostic D |
| Render samples attributed to bind including libraries | 207 | 429 | Includes copying and library calls |
| Render samples in position matching | 160 | 466 | History::pair |
| Render samples with unresolved caller in inclusive table | 10.1% | 49.1% | Particularly weak attribution in the slow Kelethin run |

**Recompiled code and emulation.** The hottest printed EE units were unit_0021 (62 samples) in Blood1 and unit_001B (104) in Kelethin. A unit covers a 16 KiB address range, not one game function. Kelethin also had 89 direct samples in a compiled VU0 routine. Both measurements registered zero increase in the EE interpreter's instruction counter and the VU1 interpreted-call counter. Neither fact implies emulation is free. Before rewriting code generation, map a repeatable hot unit to PCs on more routes and verify guest register state, exceptions, branch delays and exact cycles. Leave [dispatch](../runtime/src/dispatch.cpp) and [IOP block validation](../runtime/src/iop/cpu.cpp) intact for now.

### Diagnostic counters per simulation update

| Work | Blood1 | Kelethin |
|---|---:|---:|
| Texture key lookups | 52.27 | 29.45 |
| Payload bytes presented | 341,808 | 333,402 |
| Bytes passed as lengths to equality checks | 110,586 | 94,913 |
| Full hashes | 24.27 | 16.27 |
| Bytes processed by full hashes | 250,640 | 256,054 |
| Of those, bytes outside the four-entry cache size range | 83,152 | 83,152 |
| Water patches entering projection | 9 | 0 |
| Rigid / total palette builds | 16.00 / 18.13 | 10.09 / 23.20 |
| Matrix slots populated, approximately | 1,120 | 1,069 |
| Channel 9 deliveries through the instrumented DMA path | 0 | 0 |

Counters are differences between the two update boundaries in the profiling build. The render side may be one submission ahead or behind. Equality routines can stop early, so their input lengths are not memory bus traffic. No hardware cache-miss or bandwidth counters were available in this audit. The [scratchpad DMA staging path](../runtime/src/dmac.cpp#L90) looked promising in source, but received no measured channel 9 work in either route. Do not prioritise it here. Other DMA paths were not counted.

### Emulated peripherals, audio and communication

* On the two 120 Hz diagnostic runs **without** the function sampler, the [IOP load timer](../runtime/src/system.cpp#L404) averaged 0.595 ms/update in each game, including about 0.248/0.263 ms executing IOP instructions and 0.138/0.150 ms on the emulated [SPU2](../runtime/src/iop/spu2.cpp#L840). These are nested elapsed times across six and fifteen complete 100-update blocks respectively. The profiled runs showed smaller absolute figures. About 25 sound batches per update were processed in each game. Voice reports were around 5.2 in Blood1 and 7.5–7.9 in Kelethin. The separate host sound-thread measurements below do not include the emulated chip.
* The same controls spent about 0.020/0.011 ms per update in SIF pumping. Recorded disc times were below 0.001 ms per update in these steady combat windows. This says little about level loads or streaming transitions. Keep sound timing, IRQ and reverb behaviour unchanged. If other fights expose audio cost, measure address-setup reuse first and compare exact PCM, underruns and dropped samples.
* The render ring reported zero producer stalls in the measured queue reports. The timing for posting a scene to the start of processing still grew under high CPU load. It includes outstanding work, wake-up delay and descheduling. [Previous thread-state samples](frame-pacing-investigation.md) support CPU contention as a contributor. The current data do not justify changing thread priorities, adding polling or replacing the mailbox. Measure lock hold time and bytes moved before attempting an ownership swap.
* Three unnamed threads accounted for most of the unlabelled CPU in the first Kelethin 120 Hz recording. This is consistent with the [three-worker pool](../runtime/include/engine/ranges.hpp), but thread names did not prove their identity. Label them in a future profiling build before assigning the cost to interpolation, geometry or the driver.

## How to validate a change

1. Make one isolated change per candidate. Compare CPU ms per **simulated update** and thread shares at the same cap. CPU ms per presentation can fall simply because there are more presentations. Track memory, copied bytes, 1% lows, p99, advancing frames, update cadence, audio and long gaps alongside it.
2. Run at least five alternating baseline/candidate pairs on both fixtures at original timing and 120 Hz. Compare like system load and focus. Report saturated windows separately and retain failed or slow trials. Include a dry map, a water-heavy fight, camera movement, equipment swaps, area changes and UI churn for relevant proposals.
3. Require matching game-cycle hashes, exact frame comparisons for DX12, Vulkan, enhanced rendering and Kelethin, plus focused ordering and bounds tests. Check audio with PCM and timing tests if touched. Preserve gameplay and visual settings. Reject a change that regresses frame tails or shifts cost to another thread, memory or GPU without a clear net benefit.

## Measurement record

Windows, Ryzen 7 9800X3D, Radeon RX 7900 XT, 120 Hz display, DX12 960 × 720 client, 640 × 447 native pass, live audio, temporary saves. One instance at a time. US 2.00 runner with the current host/runtime snapshot and freshly translated and patched EE units, reusing the established VU fixture. No multiplayer sessions. The audit build disabled raising or activating the game window to avoid disturbing the desktop. It added counters and a render-thread selection for the existing sampler in isolated build files only. Runner SHA-256 `efb79a02d658a31aff60c594d8bc23b2d5fb91b066b6e71d9f9bd830498684da`.

The Champions benchmark measured Blood1 ticks 3100–3701 and Kelethin 9000–10526. All completed sessions matched their historical guest-cycle hashes. These are live automated replays. No pixels or PCM were changed intentionally or compared anew in this audit. No user saves, launcher defaults or runtime sources were edited. The standalone timing tests ran during replay warm-up outside the measurement windows.

* A uses original timing and E requests 120 Hz. Both collect process and thread times externally at approximately 2 Hz. B and D add pass, queue, wait and IOP diagnostics. The first B/D pair per game sampled the EE/render thread respectively. The b2 and k2 D controls used pass timers and residency logging without function sampling. Diagnostic logging itself consumed samples and can cause stalls. No synthetic background load was added.
* Each row maps to a directory under engine/build/cpu-audit, for example b2-rta-0-E means b2/rta-0-E. Local intermediates, profile text, replay outputs and the audit scripts are disposable. The first Blood1 pair measured process CPU correctly but did not decode thread names. Subsequent sessions accepted the positive Windows success code and the thread table uses only intervals with all four named roles present.
* FPS counts successful presentations and Adv counts advancing presentations per second. Updates are simulated ticks/s. Gaps are presentation intervals over 33.33 ms. Queue is p95 post-to-start and Build is median start-to-ready in ms. CPU is summed process CPU ms per presentation. Busy is median machine CPU use in percent. Dry counts audio underruns over the **whole replay**, including startup. A dash means unavailable. Timing traces do not measure scanout, input latency or network performance.


| Run | Busy | FPS | Adv | Updates | 1% low | p99 ms | Gaps | Queue | Build | CPU | Dry |
|---|---|---|---|---|---|---|---|---|---|---|---|
| blood-rta-0-A | 60.76 | 59.94 | 59.94 | 59.94 | 45.87 | 18.51 | 0 | 0.14 | 2.28 | 10.34 | 0 |
| blood-rta-0-E | 67.68 | 120.01 | 120.01 | 59.96 | 82.62 | 11.54 | 0 | 1.36 | 3.18 | 6.59 | 0 |
| blood-rta-0-B | - | 58.60 | 58.60 | 59.49 | 21.82 | 31.04 | 4 | 6.82 | 4.92 | - | 1 |
| blood-rta-0-D | - | 119.87 | 119.87 | 59.93 | 57.99 | 15.27 | 0 | 2.30 | 3.58 | - | 0 |
| kel-con-0-E | 62.16 | 119.87 | 119.87 | 59.94 | 66.46 | 14.32 | 0 | 1.26 | 3.66 | 6.78 | 3 |
| kel-con-0-A | 64.93 | 59.94 | 59.94 | 59.94 | 26.32 | 34.29 | 19 | 3.83 | 3.22 | 13.43 | 3 |
| kel-con-0-D | - | 52.99 | 52.99 | 40.98 | 1.78 | 108.24 | 59 | 45.73 | 4.35 | - | 12 |
| kel-con-0-B | - | 59.69 | 59.69 | 59.89 | 33.65 | 21.74 | 3 | 0.18 | 3.73 | - | 2 |
| b2-rta-0-E | 99.67 | 109.73 | 109.73 | 59.41 | 27.37 | 27.49 | 6 | 18.72 | 5.33 | 7.98 | 0 |
| b2-rta-0-A | 57.18 | 59.94 | 59.94 | 59.94 | 41.90 | 18.45 | 1 | 0.18 | 2.35 | 9.77 | 0 |
| b2-rta-0-D | 99.84 | 106.58 | 106.58 | 59.15 | 27.58 | 29.61 | 8 | 22.55 | 6.96 | 8.48 | 0 |
| b3-rta-0-A | 100.00 | 56.92 | 56.92 | 59.80 | 17.30 | 55.43 | 30 | 17.10 | 3.99 | 10.28 | 1 |
| b3-rta-0-E | 100.00 | 88.23 | 88.23 | 53.46 | 17.64 | 45.23 | 35 | 33.46 | 5.78 | 8.15 | 3 |
| k2-con-0-D | 90.06 | 112.49 | 112.49 | 59.94 | 48.09 | 19.30 | 0 | 3.74 | 5.91 | 9.88 | 3 |
| k2-con-0-A | 83.06 | 59.78 | 59.78 | 59.94 | 33.79 | 25.79 | 4 | 0.59 | 4.62 | 13.42 | 1 |
| k2-con-0-E | 97.76 | 106.17 | 106.17 | 59.94 | 44.25 | 20.17 | 0 | 3.86 | 7.42 | 10.24 | 5 |
| b4-rta-0-E | 86.84 | 121.01 | 121.01 | 59.96 | 55.47 | 15.67 | 0 | 2.98 | 4.64 | 9.27 | 0 |
| b4-rta-0-A | 86.27 | 59.96 | 59.96 | 59.96 | 37.80 | 25.73 | 0 | 0.47 | 3.36 | 12.76 | 0 |

### Thread CPU breakdown

Shares of game process CPU time, in percent. Each named role uses its kernel plus user time across the sampling interval. Other is the sum of unnamed threads. The sum includes any other named roles and can differ slightly from 100% because the process and thread counters are read separately and have limited resolution. Values shown as zero can be below that resolution. The sound thread excludes emulated SPU work.

| Run | Samples | Seconds | Render | Emulation | VU1 | Sound | Other | Sum |
|---|---|---|---|---|---|---|---|---|
| kel-con-0-E | 45 | 25.05 | 54.41 | 24.71 | 0.31 | 0.31 | 20.18 | 99.92 |
| kel-con-0-A | 45 | 24.73 | 63.97 | 24.02 | 0.08 | 0.47 | 11.62 | 100.16 |
| b2-rta-0-E | 16 | 9.09 | 49.61 | 24.81 | 0.00 | 0.00 | 25.58 | 100.00 |
| b2-rta-0-A | 17 | 9.28 | 42.24 | 38.79 | 0.29 | 0.00 | 17.53 | 98.85 |
| b2-rta-0-D | 16 | 9.44 | 55.49 | 22.53 | 0.00 | 0.73 | 20.88 | 99.63 |
| b3-rta-0-A | 16 | 9.78 | 46.72 | 34.43 | 0.00 | 1.37 | 17.76 | 100.27 |
| b3-rta-0-E | 15 | 10.53 | 49.79 | 24.48 | 0.21 | 0.84 | 24.06 | 99.37 |
| k2-con-0-D | 42 | 24.43 | 60.51 | 21.82 | 0.17 | 0.12 | 17.50 | 100.12 |
| k2-con-0-A | 44 | 25.18 | 53.13 | 29.08 | 0.23 | 0.15 | 17.09 | 99.69 |
| k2-con-0-E | 42 | 24.80 | 58.92 | 19.99 | 0.29 | 0.35 | 20.57 | 100.12 |
| b4-rta-0-E | 17 | 9.53 | 50.00 | 26.17 | 0.00 | 0.15 | 23.54 | 99.85 |
| b4-rta-0-A | 17 | 9.44 | 45.45 | 38.53 | 0.00 | 1.08 | 14.72 | 99.78 |

### Pass-level evidence

Median elapsed milliseconds, with overlapping operations. Do not add the columns. Vertex and atlas refer to CPU-side geometry and atlas stages. Sent is total geometry bytes submitted divided by bytes requested, in percent. Pose B is median logged dynamic pose buffer bytes including records. Wait is median tracked emulation wait per frame. Native timing and interpolation profiles have different workloads.

| Run | Prep | Terrain | Objects | Seal | Handoff | Vertex | Atlas | Setup | Encode | Submit | Sent | Pose B | Wait |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| blood-rta-0-B | 1.08 | 1.49 | 1.56 | 0.09 | 0.07 | 0.35 | 0.81 | 0.11 | 0.34 | 0.10 | 60.93 | - | 0.01 |
| blood-rta-0-D | 0.64 | 1.07 | 0.89 | 0.48 | 0.05 | 0.16 | 0.37 | 0.06 | 0.21 | 0.08 | 45.70 | - | 0.00 |
| kel-con-0-D | 1.12 | 1.52 | 0.87 | 0.58 | 0.06 | 0.15 | 0.55 | 0.06 | 0.23 | 0.07 | 97.17 | - | 0.91 |
| kel-con-0-B | 1.05 | 1.48 | 0.89 | 0.08 | 0.06 | 0.18 | 0.59 | 0.07 | 0.24 | 0.07 | 96.51 | - | 0.00 |
| b2-rta-0-D | 1.02 | 1.26 | 1.20 | 0.65 | 0.10 | 0.19 | 0.53 | 0.08 | 0.29 | 0.10 | 47.10 | 90608 | 0.29 |
| k2-con-0-D | 1.51 | 1.97 | 1.15 | 0.73 | 0.07 | 0.19 | 0.56 | 0.09 | 0.33 | 0.10 | 96.40 | 53832.00 | 0.03 |
