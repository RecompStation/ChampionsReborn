# Champions Reborn performance audit and optimisation roadmap

For current solo CPU priorities and the measurements behind them, see the [31 December CPU audit and roadmap](cpu-audit-roadmap.md).

Phase 1 • 30 December 2026 • v0.4.8 • Windows development checkout based on df3d550

For the later solo combat measurements and the decision on native replacements, see [Priority 5 and 6 findings](combat-performance.md).

The [threaded rendering follow-up](render-performance.md) covers Priority 6A–6G, including the separate presentation and image checks.

The [Priority 7 renderer report](priority-7.md) covers terrain caching, material ordering, temporary storage, uploads and work distribution. It includes before-and-after readings for both campaigns at 120 Hz.

**Investigate slow input producers and relay waits first for online play. For local work, isolate Kelethin asset preparation, then optimise animated mesh projection.** These address three different costs. A single local pause can propagate through the room. The live incident still needs a trace from all participants to identify its trigger.

This is a baseline. No runtime, gameplay, graphics settings, network protocol or release version changed. Existing working changes include multiplayer and native party work. Measurements identify the installed binary below and should be repeated after rebuilding from a different checkout.

## Priorities and decision criteria

Effort and regression risk are relative engineering estimates. The measured costs bound the opportunity in these scenes. They are not predicted savings.

| Order | Work | Expected benefit | Effort / risk | Decision test |
|---|---|---|---|---|
| 1 | Trace each input from local update through launcher, relay and peer consumption. Reproduce host, guest and network delays separately. | Highest diagnostic value for room-wide stalls. Two peers waited 93 ms together. Instrumentation alone saves no time. | Small–medium / low if buffered and optional | Identify the first delayed seat or transport stage on the same generation and input. Require unchanged tick hashes and measure tracing overhead. |
| 2 | Split CON page read, decode, merge, background work, placements, collision and music setup. Then trial preloading immutable pages or reserving merged arrays where justified. | High for area changes. Kelethin preparation alone took 256–282 ms. Shared intro preparation took 100–152 ms. | Medium / medium | Lower entry p95 on repeat visits and first visits separately. Check peak memory, cancellation, area identity, quest state, collision, audio and saves. Keep publication on the owning thread. |
| 3 | Count projected slots, repeated mesh and pose bindings, strip assembly and output vertices. Benchmark a same-pose projection fast path and scratch reuse separately. | Best steady CPU lead in both hubs. Weighted evaluation accounts for 10.7–14.2% of game-thread samples. | Medium / medium | Reduce preparation and update p95 beyond run variance. Validate binding generation, bone palette, morphs, normals, clipping, depth and matching captures. No reuse across animation ticks. |
| 4 | Profile terrain planning, triangle emission and actual GPU submission in threaded play. Attribute first-use resource creation separately. | Medium CPU potential in Kelethin. First offscreen draw is very expensive, but its player impact is unknown. | Medium / medium | Improve advancing-frame p99 at matched API, camera and quality. Check alpha order, shadows, HUD and geometry. Reject work shifted into a longer queue. |
| 5 | Reproduce dense combat, overlapping spells and bosses. Separate AI, collision, animation, particles, interpreted code and GPU effects. | Potentially high for the reported incident, unranked by idle evidence. | Medium to measure / high for simulation edits | Promote the largest correlated cost above priorities 2–4 if it drives live stalls. Require equivalent inputs, enemy population, RNG, damage and visuals. |
| 6 | Evaluate transport changes, independent presentation, targeted native replacements, vectorisation or compiler changes only after attribution. | Conditional. No evidence here supports a rewrite or changing languages. | Large / high | One reversible experiment at a time, paired replay and compatibility checks. Keep deterministic simulation authoritative. |

## What was measured

Ryzen 7 9800X3D, Radeon RX 7900 XT, Windows x64 Release, Direct3D 12, US RTA 2.00 host. CON used the prepared US campaign cache a1c6319d4666460896893262c512da17. Local ps2run.exe SHA-256 was BB0D54F161D15B1E1D051EE1F1C4265E7CB5D9BFE95CA5DAE7A7790B7001070E. The US routes used the same native visual mask 65552 and fresh temporary cards. The input sequence comes from [native_scene.py](../tests/native_scene.py). The Kelethin test path disables state snapshots, so both start from disc.

The controlled order was CON, RTA, RTA, CON. Each run covered 600 consecutive unpaced update intervals after settling, then 64 offscreen submissions. CON ticks 3500–4100 stayed at the village spawn. RTA ticks 8400–9000 stayed in the hub. Tick and guest cycle sequences matched across repeats for each game. This checks timing consistency only. Sampling and verbose logging add overhead. Headless execution bypasses normal threaded presentation, audio pacing and online input waits.

| Scene / repeat | Mean ms | Median ms | p95 ms | p99 ms | Max ms | Updates/s | 1% low updates/s |
|---|---:|---:|---:|---:|---:|---:|---:|
| Kelethin A | 6.03 | 5.85 | 7.47 | 8.01 | 10.91 | 165.8 | 114.5 |
| Kelethin B | 5.39 | 5.34 | 6.05 | 6.62 | 9.57 | 185.7 | 138.1 |
| RTA hub A | 2.88 | 2.79 | 3.30 | 3.73 | 6.90 | 347.8 | 230.9 |
| RTA hub B | 2.98 | 2.86 | 3.53 | 4.04 | 6.83 | 335.2 | 213.0 |

**These rates are CPU throughput, not display FPS.** The 1% low is 1000 divided by the mean of the six slowest intervals in ms. No measured idle interval exceeded the 16.68 ms US budget. The differences between repeats, especially CON, make small percentage predictions unreliable.

### Loading and rendering

| Measurement, runs A / B | CON | RTA |
|---|---:|---:|
| Intro update at 835, ms | 152.17 / 101.38 | 154.31 / 105.09 |
| Area entry update at 3167, ms | 283.70 / 258.28 | 31.00 / 31.11 |
| Preparation within that update, ms | 281.69 / 256.31 | 29.32 / 29.44 |
| Idle median preparation, ms | 1.80 / 1.69 | 0.72 / 0.73 |
| Idle median terrain stage, ms | 1.21 / 1.10 | 0.43 / 0.43 |
| Idle median object and interface stage, ms | 1.17 / 1.06 | 0.49 / 0.50 |
| First offscreen draw call, ms | 3948 / 1465 | 1346 / 1419 |
| Next 63 draw calls, median CPU ms | 1.23 / 0.95 | 0.54 / 0.55 |
| World GPU pass, median ms, 7 samples per run | 0.081 / 0.107 | 0.067 / 0.065 |

Area entry occurs during scripted startup. Its cost may be hidden by a loading screen. At 3167 the host reports the same hub key for both routes. CON actually mounts Kelethin with 8,667 meshes, 545 textures and 1,877 patches. RTA reports 699 meshes and 24,811 triangles. [Terrain::update](../runtime/include/ps2/rta_terrain.hpp#L480) selects [synchronous campaign page loading](../runtime/include/ps2/rta_terrain.hpp#L389) or the normal placement path. [Preparation](../runtime/src/gs/gs.cpp#L119) includes more than file I/O. The first draw occurred only after the CPU window. Its timer surrounds device.draw and can include setup, pipeline creation or driver waits. Check startup and first combat effects in a real window before prioritising prewarming. The 640×447 GPU sample covers only selected passes. It cannot establish full GPU time, utilisation or a high-resolution bottleneck. Do not add overlapping CPU and GPU timers.

The Windows game-thread sampler collected 1,841 / 1,644 samples in CON and 877 / 912 in RTA. [Weighted vertex evaluation](../runtime/include/engine/mesh.hpp#L56) led each profile at 12.0 / 14.2% and 12.5 / 10.7% respectively. [Actor triangle output](../runtime/include/champions/frame.hpp#L959) accounted for 6.5 / 8.1% and 7.2 / 6.5%. Terrain planning took 7.1 / 6.8% and 3.6 / 4.7%. These are exclusive sample shares, not machine CPU percentages. At tick 4000 CON reported 16 poses, 392 joints and 1,203 batches. RTA at 8900 reported 6, 95 and 552. Inspect both projected packet and fallback paths in [rta_models.hpp](../runtime/include/ps2/rta_models.hpp#L590). The current path already retains batches.

A separate no-capture run sampled Windows GetProcessMemoryInfo every 100 ms and read GetProcessTimes at exit. CON peaked at 798 MiB working set and used 27.59 CPU seconds in 24.90 seconds (1.11 cores on average). RTA peaked at 580 MiB and used 42.78 CPU seconds in 41.97 seconds (1.02 cores). These cover different-length boot and idle routes, including profiler overhead. They do not measure VRAM or interactive thread saturation. Kelethin entry in this extra run took 295 ms and its idle mean reached 7.85 ms, further reason to alternate repeated trials.

## Why one player can slow others

[discExchange](../runtime/src/rta_room.cpp#L4945) makes a synchronous launcher request on the ordinary disc path. [OnlineRoom.cs](../../Launcher/OnlineRoom.cs#L1505) sends the current input and consumes all active seats at tick minus three. A late producer can exhaust that buffer and stall peers. Monitor.Wait can wake on a signal before 80 ms. The timeout is a retry condition, not a fixed per-frame tax. Recovery guests can batch through the relay even with a direct UDP connection. [Area barriers](../../Launcher/OnlineRoom.cs#L1426) have separate semantics.

In one local three-player RTA hub test, P3 logged a 109 ms local gap and zero exchange at input 469. P1 and P2 each logged a 16 ms local gap and 93 ms exchange at input 472. All three records showed zero effect quads. This fits delayed input propagation. Local gaps include game work, waits, pacing and OS scheduling. Effects count measures queued quads and cannot rule out other rendering costs.

[Offline log analysis](../tests/performance_rooms.py) counts unique seat/input gaps of at least 80 ms followed by at least one other seat's exchange of at least 80 ms at each offset. The first resumed difficulty-one hub segment ends at the next area request. Skip input numbers below 220. Require records from all seats. Only folders with qualifying records contribute to the numbers below.

| Seats | Local gaps | Exchanges | +1 | +2 | +3 | +4 | +5 |
|---|---:|---:|---:|---:|---:|---:|---:|
| 2 | 43 | 50 | 2 | 2 | 14 | 0 | 2 |
| 3 | 278 | 333 | 10 | 7 | 59 | 20 | 15 |
| 4 | 0 | 0 | — | — | — | — | — |

The logger reports at most once per second per client. One three-seat fixture accounts for 46 of 59 matches. Test code can add host delay and clients may share a machine. These are selected historical observations, not independent trials, stall rates or proof of the reported online cause. Four-seat data is inconclusive. No live service was contacted.

Next, record monotonic durations into bounded per-client buffers keyed by generation, area, logical seat, sent and required tick. Capture local compute, pacing, pipe round trip, actual UDP or relay route, missing-seat mask, arrival, retry, queue age and area barrier separately. Export after the run without identifiers, chat, inputs or addresses. Join by simulation tick across machines. Compare normal play with an isolated 100 ms pause on host, then one guest, then controlled relay jitter on a local test service. A late send with normal transit implicates the producer. On-time sends with late arrivals implicate delivery. Ready inputs with delayed completion implicate scheduling or IPC. Keep protocol and delay unchanged during attribution.

## Remaining subsystem audit

| System | Evidence and next measurement |
|---|---|
| Recompiled CPU and interpreter | Both campaigns use the RTA host. [Dispatch](../runtime/src/dispatch.cpp#L453) routes installed CON orc and Cthulu modules through the interpreter. Other misses can reach translated code. Count EE instruction deltas by address during those encounters. [Room slices](../runtime/src/interp.cpp#L711) need separate timing outside the usual interpreter totals. Check PS2_IOP_LOAD, PS2_VU_TIME and PS2_VU0_STATS in separate runs. No idle evidence supports wholesale PS2 removal. |
| Enemy AI, navigation, collision | Original US/EU enemy credit loops start at 0x111EA8 / 0x111EC0 and damage routines at 0x116750 / 0x116760. The offline native loop test passed for both regions. This establishes a reference, not AI timing. Sample original call sites, path queries, candidate pairs and contact counts per tick. Separate [visual actor scanning](../runtime/include/ps2/rta_scene.hpp#L1364) from simulation. Room actor counters accumulate calls. |
| Particles and spells | [Scene extraction](../runtime/include/ps2/rta_scene.hpp#L1837) visits up to 17 sets. [Ordering](../runtime/include/champions/frame.hpp#L396) skips sorting for all-additive effects. Count live slots, repeated definition lookups, mixed-alpha sort time, covered pixels and GPU transparency/glow time. Try per-call definition reuse only if material. Preserve stable ties and all effects. |
| Allocation, copies, textures | Count allocation bytes and high-water marks by stage, page copies, decoded texture bytes, uploads, eviction and wait time. Four normal roster copies of 70,528 bytes amount to about 16 MiB/s at US rate before callbacks. Low priority absent measured stalls. RTA hub reported 1,676 content hits and 88 misses at entry. Time misses before changing cache policy. |
| Audio, pacing and threads | [Window callback](../host/window.cpp#L2829) separates post-present from pacing and menu hold. PS2_FRAME_LOG reports aggregate process CPU, VU1 interpreted calls and queued audio. Its sound wait includes deliberate pacing. Correlate PS2_HITCH_LOG, mixer time, stretch, underruns, per-thread CPU and GPU queue depth. Use RTA_PACING_TRACE to separate update, scene queue, build, surface returns and advancing motion. |

## Reproduction and completion plan

From the Windows repository root with the existing US build, prepared campaign directory and local discs, use a fresh output path. The runner creates disposable save, card and key paths and discards captured frames. Logs stay local and may contain local paths. No new runtime dependencies.

```powershell
$python = './engine/tools/portable/python/python.exe'
$iso = (Get-Item 'isos/*Arms*USA*iso').FullName
$assets = 'engine/build/con-assets/rta/con-us/a1c6319d4666460896893262c512da17'
& $python -B engine/tests/performance_hubs.py $iso $assets engine/build/audit-repeat --runs 2
foreach ($n in 2,3,4) {
    & $python -B engine/tests/performance_rooms.py engine/games/rta/room-tests --players $n
}
```

[Hub runner](../tests/performance_hubs.py) writes JSON lines, logs and optional sampler profiles. The update object's fps field uses the shared interval helper and means updates per second here. Use --captures 0 to skip offscreen draws. Missing timestamp data means unknown GPU cost. The local controlled traces are under engine/build/audit048/repeats. The original results file predates the added loading and submission fields, which can be derived by calling summarize on those same logs.

### Benchmark matrix before accepting changes

Use both campaigns, both supported host regions, Windows D3D12 and Vulkan, Linux Vulkan, and a slower machine. Fix build, adapter, resolution, visual mask, rate, campaign, party, save copy and input script per pair. Compare Original where supported and Reborn separately. Record actual simulation rate including online overrides. Report average displayed surface returns and advancing frames separately, 1% lows, p50/p95/p99/max ms, missed 16.68 or 20 ms budgets, CPU cores, peak RSS, VRAM and GPU utilisation. Physical display timing remains unmeasured.

| Scenario | Repeatable workload and acceptance evidence |
|---|---|
| Idle | Repeat both hub routes in threaded windows with [performance_replay.py](../tests/performance_replay.py) for matching RTA checkpoints and a scripted boot for CON. Measure 60 seconds after warmup. |
| Dense enemies | Use a fixed Faydark pull and RTA Blood1 pull. Record spawn list, camera path, health and input hash. Compare idle, approach and sustained melee windows. |
| Spells | Replay identical casts at the same tick offsets alone and overlapping with the same pull. Keep caster, cooldowns, targets and RNG constant. |
| Bosses | Replay a CON module encounter and a matched RTA boss phase from disposable saves. Include spawn, summons, damage and death. Time interpreter and AI separately. |
| Transitions | Repeat village to forest and hub to Blood1, then return. Split cold process, warm revisit, first visible scene and time to controllable input. Record OS cache conditions. |
| Multiplayer | At 2, 3 and 4 seats repeat idle, pull, spell burst and area travel with per-seat traces and delay controls above. Test guest exit, crash, stable slots, lone host continuation and host loss returning guests to title. |

Use at least five alternating baseline/candidate pairs per change. Compare matched per-run deltas and repeat if variance masks gains. Reject divergent tick/cycle traces, changed gameplay speed, altered compatibility, failed presents or unexplained visual differences. Verify saves, input devices, original asset workflows and campaign progression. The next milestone is a real threaded combat and room trace. This audit does not establish interactive FPS, Linux performance, live network causality or an optimisation speedup.

## Implementation follow-up for priorities 2–4

The original audit above describes the pre-change build. This follow-up covers local runtime changes on 30 December 2026, still v0.4.8. Multiplayer timing, protocol and simulation remain outside this change. The checkout was shared with ongoing development, so the comparisons used isolated builds and disposable saves. Use the paired references here for comparisons instead of subtracting the earlier pilot timings.

### Controlled results

Five alternating pairs per US campaign on the same Windows PC. Each process started from disc, with the same visual mask, input script, 600 steady update intervals and 64 offscreen draws as above. Both builds used the current generated game code available in the local build cache when the work started. The stable outputs were 12,000 measured intervals and 640 baseline/candidate image comparisons. Every pair passed both the guest-cycle and pixel checks.

Values below are medians of five runs in milliseconds. The last columns give the median percentage reduction **within each matched pair**. They deliberately do not divide the two column medians. Background load varied, especially in the CON reference runs. All five pairs improved for mean update time, preparation and the terrain stage in each game.

| Measurement | CON before | CON after | CON paired reduction | RTA before | RTA after | RTA paired reduction |
|---|---:|---:|---:|---:|---:|---:|
| Intro update | 107.52 | 80.15 | 38.9% | 109.18 | 67.33 | 39.2% |
| Area entry update | 304.47 | 103.73 | 64.0% | 34.70 | 34.23 | 1.1% |
| Mean steady CPU update | 7.58 | 4.37 | 19.4% | 3.27 | 2.51 | 23.4% |
| Steady CPU update p95 | 12.72 | 5.40 | 16.6% | 4.03 | 2.93 | 27.2% |
| Median preparation | 2.09 | 1.12 | 37.1% | 0.79 | 0.45 | 43.5% |
| Median terrain stage | 1.25 | 0.64 | 37.5% | 0.50 | 0.29 | 42.6% |
| Median warmed offscreen draw | 1.63 | 0.89 | 23.5% | 0.75 | 0.56 | 27.9% |

Kelethin entry took 258–332 ms before and 93–115 ms after. RTA entry ranged from 32–38 ms before to 33–53 ms after. Only three RTA entry pairs improved, so treat RTA area entry as unchanged. Warming excludes the first draw. The changes reduce work per update while retaining the simulation rate. These CPU numbers cannot predict a display FPS increase.

### Changes and safeguards

**2. Loading.** The [asset reader](../runtime/include/champions/assets.hpp) decodes bounded strips with one read, uses an eight-bit prefix table with bit-by-bit fallback for tails and long codes, and reuses VQ dictionaries within a single bank, capped at 2 MiB. Static terrain skips the redundant animation input copy. Animated assets retain their original sampling path. [Pack lookup](../runtime/include/champions/content.hpp) uses contiguous stable-sorted records and keeps the first duplicate. The file format, validation, override handling and extraction process stay unchanged. No extra background loader or publication barrier is needed.

Standalone US and EU pack opening fell from about 94 to 22 ms across five warmed pairs. Full and motion-only queries matched the old index over 626,449 US and 626,454 EU records. The decoder produced matching digests for all 102 distinct prepared terrain and background pages across the two regions. Check [con_vq.cpp](../tests/con_vq.cpp) for truncated inputs, baked geometry and bank isolation, and [pack_index.cpp](../tests/pack_index.cpp) for duplicate keys, prefetch and full-index comparison.

**3. Animated geometry.** [WeightedVertex](../runtime/include/engine/mesh.hpp) uses SSE2 across components where available and retains a scalar path. Influence order, division, perspective and orthographic normal handling are preserved. [Model submission](../runtime/include/ps2/rta_models.hpp) reuses local strip scratch with reset on decoder paths. No pose persists across frames. RTA_ENGINE_STATS=1 reports slot, binding and assembly counts every 100 frames. The sampled hubs showed no repeated bindings at representative ticks, so no per-pose cache was added. [Projection tests](../tests/weighted_projection.cpp) compared 65,536 random vertices and invalid inputs with a scalar reference, including builds without AVX and without the SSE2 branch. Synthetic timings were about 17.5 ns/vertex before versus 13.5 after scratch reuse.

**4. Terrain and submission.** [Terrain planning](../runtime/include/ps2/rta_terrain.hpp) emits fully projected triangles directly from cached corners. Colliding indices and near-plane crossings take the exact camera-space path. [The native scene builder](../runtime/src/gs/gs.cpp) allows reuse for an identical camera, lighting, depth, viewport and world revision, with a residency check. CPU shading and level resets invalidate it. Moving-view microbenchmark results varied. The strongest reuse applies when the view stays fixed. [The GPU path](../runtime/include/engine/gpu.hpp) overlaps geometry queue writes with parallel atlas comparison using the existing worker pool. Only the submitting thread touches WebGPU. The two leading cpu-gpu timing fields now split geometry planning from a combined transfer interval, so compare their sum. [Terrain](../tests/terrain_plan.cpp) and [upload](../tests/upload_mirror.cpp) regressions cover cache collisions, projection invalidation, fragmented changes, queue order, buffer growth and shrinkage. The GPU scene test passed reflection, shadow, resource lifetime and interpolation checks.

### Gameplay verification

* On Windows, 71 additional frame pairs for each campaign and region matched byte for byte, 284 comparisons in total. US used Direct3D 12 and EU used Vulkan. The entire tick/cycle streams matched. These runs included character movement and RTA inventory transitions.
* The US [CON journey](../tests/con_entry.py) replay passed on both executables. All 32,300 guest tick/cycle pairs, 580 recorded positions and 13 sampled images matched. A card diagnostic split one log line at tick 800 and was separated before comparison. The same enemy counts fell from 32 to zero, both patrol checks passed and the hero reached the Lesser Faydark roadblock. The test used temporary Universal libraries and verified the campaign card, support, dialogue and travel checks. It did not test online play.
* The five-pair test is reproducible by adding the following options to the hub command above, substituting matching US executables and using a fresh output folder.

```text
--runs 5 --reference PATH_TO_BASELINE_EXE --candidate PATH_TO_UPDATED_EXE
```

The [runner](../tests/performance_hubs.py) records each result before comparing its cycles and image digest. Local reports are in engine/build/perf234/pairs/results.jsonl. External game content and large diagnostic captures are excluded from the repository changes.

### Threaded presentation and first-use cost

The separate RTA window test used a disposable frame-8350 hub state, two camera movement inputs, 120 warm-up updates and 360 measured intervals. Both diagnostic builds kept the SDL window hidden to avoid taking focus, used dummy audio, and timed initial device setup separately. These diagnostics are local test-build changes only. The window was 1280×720 at scale 1 with mask 1275280856. The scene reported 640×447. No render-rate override or speed unlock was active. The test used [performance_replay.py](../tests/performance_replay.py) to count advancing motion at successful surface returns. A hidden surface cannot measure physical display latency.

| Windows API | Pairs | Advancing FPS before / after | p99 interval ms before / after | Scene build p95 ms before / after |
|---|---:|---:|---:|---:|
| Direct3D 12 | 5 | 59.52 / 59.52 | 24.15 / 23.94 | 9.80 / 9.72 |
| Vulkan | 10 | 59.36 / 59.31 | 24.83 / 24.80 | 9.92 / 9.66 |

All 30 runs had matching simulation traces within each series and zero failed presents. The changes reduced CPU work, with little change to typical presentation at the existing cap. Vulkan varied considerably. The first candidate had 42 intervals above 33.33 ms and one dummy audio underrun. Another candidate had three, and one reference had six. A second five-pair series had three such intervals on the candidate and one on the reference, with no repeat of the 42-interval spike. At tick 8480 on the affected run the interval from scene ready to surface return was about 91 ms, with only 1.88 ms inside the scene draw. This places most of that pause outside scene preparation and draw encoding. The exact cause is unresolved. Keep Vulkan frame pacing under observation on a visible display.

The one-time device initialiser creates the shader module and render and compute pipelines. In the first five pairs it took a median 1.74 / 1.85 seconds on Direct3D 12 and 29 / 29 ms on Vulkan. Initial attachment resizing took under 0.1 ms at the median. This is separate from warmed submissions and from the host's other shaders. No shader compilation or queue barrier was removed. Linux, Steam Deck and live multiplayer performance remain unmeasured.

### Memory check

One additional process per build and campaign used the same hub inputs with --captures 0. Peak Windows working set fell from 780.7 to 727.6 MiB in CON and from 568.9 to 543.1 MiB in RTA. The CPU times over the full boot and hub routes fell from 25.17 to 21.67 seconds and from 49.63 to 40.94 seconds respectively. GetProcessMemoryInfo was sampled at 100 ms, with GetProcessTimes read at exit. Both cycle hashes matched the five-pair series. Treat these single runs as a memory regression check, not a prediction for a different machine.
