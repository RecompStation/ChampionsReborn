# Priority 7. Solo renderer and frame pacing

**Result.** All three Blood1 gameplay pairs had shorter p99 gaps and higher 1% lows at approximately 120 FPS. Kelethin improved in one gameplay pair, but the baseline ran at only 55.08 updates/s. The component tests confirmed less preparation work, fewer allocations and smaller transfers. The live measurements do not establish a uniform CPU or FPS gain.

## 7A. Before and after

The reference is the [previous interpolation build](render-performance.md), frozen before the seven renderer headers in this pass changed. Keeping the same generated US 2.00 game, compiler flags, executable dependencies and host isolated these edits from ongoing room development. Benchmark results apply to this comparison. Local setup archives are built from the full checkout.

Windows, Ryzen 7 9800X3D, Radeon RX 7900 XT, 120 Hz desktop, 960 × 720 DX12 client, live audio and a single game instance. The Champions benchmark used a temporary copy of the Blood1 checkpoint and a Kelethin replay from startup. It measured ticks 3100–3701 and 9000–10526 respectively. All timings use the same basic trace. Interpolation was observed during every window. FPS counts successful presentations over the measured interval. Physical scanout and input latency are outside this measurement.

Each cell gives the median of the individual runs before → after. A lower p99 means shorter gaps among the slowest presentations. Gaps over 33.33 ms are totals. The fixed measurement window can produce counts slightly above 120 per second. Runs were serial. Build order alternated across pairs within each mode. The first attempted Kelethin window closed at zero ticks. It was rerun. Every completed pair is included. During the experiment the desktop remained available for other work, including unrelated builds. Some component tests ran during replay warm-up, outside the measured intervals.


| Route | Mode | Pairs | FPS | Advancing/s | Updates/s | 1% low | p99 ms | Gaps >33 ms |
|---|---|---|---|---|---|---|---|---|
| Blood1 | Gameplay | 3 | 120.55 → 119.99 | 120.55 → 119.99 | 59.96 → 59.95 | 57.28 → 61.76 | 15.95 → 15.11 | 1 → 0 |
| Blood1 | Efficiency | 9 | 119.90 → 119.69 | 119.90 → 119.69 | 59.93 → 59.95 | 63.42 → 59.87 | 14.44 → 14.25 | 29 → 3 |
| Blood1 | Diagnostics | 2 | 110.00 → 118.90 | 110.00 → 118.90 | 58.01 → 59.92 | 51.89 → 53.23 | 30.39 → 15.71 | 27 → 1 |
| Kelethin | Gameplay | 1 | 94.38 → 119.91 | 94.38 → 119.91 | 55.08 → 59.94 | 11.12 → 70.77 | 69.73 → 13.05 | 82 → 0 |
| Kelethin | Efficiency | 2 | 96.72 → 115.69 | 96.72 → 115.69 | 54.77 → 59.95 | 31.08 → 52.66 | 53.60 → 17.72 | 158 → 1 |
| Kelethin | Diagnostics | 2 | 99.74 → 107.76 | 99.74 → 107.76 | 59.75 → 59.94 | 38.32 → 42.50 | 27.22 → 21.04 | 50 → 5 |

### Efficiency

The 2 Hz process counters sum CPU time across threads and use total logical CPU capacity. The GPU column is the median utilisation of the process's busiest 3D engine. Memory is the working set and dedicated GPU memory.

| Route | Process CPU ms/frame | CPU % | GPU % | RAM MiB | VRAM MiB |
|---|---|---|---|---|---|
| Blood1 | 7.88 → 8.95 | 5.84 → 6.69 | 9.04 → 9.16 | 627.57 → 629.00 | 453.53 → 453.53 |
| Kelethin | 8.63 → 8.49 | 5.24 → 6.14 | 10.57 → 12.84 | 837.92 → 837.82 | 453.53 → 453.53 |

Blood1 CPU time per presentation fell in five of nine pairs. The median of paired changes was −0.12 ms, but the median across the candidate runs was 1.07 ms higher than the baseline median. The 1% low also fell. A reliable whole-game CPU reduction was not established. The first Blood1 baseline contributed 25 of the 29 long gaps. Kelethin's first baseline ran at just 49.61 updates/s and contributed all 158 baseline gaps. In the reverse pair p99 fell from 17.75 to 16.37 ms while FPS moved from 117.56 to 117.13. Background activity was uncontrolled. Avoid extrapolating these short tests to a whole campaign or interpreting the worst run as typical.

### Diagnostics

Two pairs per route. The CPU terrain pass includes projection and submission. Geometry MB counts bytes sent per presentation, excluding uniform and atlas changes. Timers overlap.

| Route | Preparation ms | Terrain ms | Objects ms | Scene p95 ms | Host transfer ms | Geometry MB |
|---|---|---|---|---|---|---|
| Blood1 | 0.73 → 0.76 | 0.95 → 1.19 | 0.92 → 1.03 | 7.78 → 9.22 | 0.52 → 0.57 | 2.55 → 2.45 |
| Kelethin | 1.32 → 1.31 | 1.80 → 1.76 | 1.07 → 1.04 | 10.48 → 11.88 | 0.75 → 0.78 | 3.95 → 3.89 |

The fraction of requested geometry actually sent fell in every diagnostic pair. Transfer time varied and did not consistently improve.

## 7B–7F. Changes and focused checks

- **7B. Terrain visibility.** Reuse the texture priority list for an identical direct view, centre, projection depth and mesh count. Recheck residency even on a cache hit. Reset on area replacement. Preview queries bypass the cache. Norrath's resident donor maps continue to skip this work.
- **7C. Material grouping.** Rank static meshes once per placement set, preserving authored order within each material. A visibility bitset now emits ranks in order without two sorts per camera move. The spatial tree still tests current bounds against the current camera. The terrain test covers changed cameras, same-size area replacements, streamed additions, eviction, invalid materials and ordering.
- **7D. Temporary storage.** Retain up to 512 reusable texture binding nodes per render thread, reuse lighting and panel scratch space and give temporary HUD page lookups a 4 KiB local arena with heap fallback. The 256-binding, 20-page test went from 305 ordinary heap allocations per warmed frame to zero. Vertex and texel bytes matched for small and oversized workloads.
- **7E. GPU writes.** Trim matching edges of dirty page runs while preserving write order and the 32-write cap. Avoid resending identical 112-byte draw settings. Invalidate after overlays copy into that buffer. A three-edit test on 8 and 320 pages fell from 49,152 bytes to 12 for atlas words or 96 for vertices. Full uploads still occur where needed.
- **7F. Scheduling.** Copy and interpolate disjoint 2,048-vertex blocks on the same worker, dividing large actors across jobs and retaining serial execution for overlapping or unordered ranges. A one-chunk job runs inline when there is no foreground task. Foreground overlap still permits a worker. Stress tests cover concurrent calls, delayed workers, exceptions, unmapped vertices and interface tails.

The following focused measurements use six alternating rounds of standalone programs. They isolate individual costs and cannot be added or translated directly into FPS.

| Workload | Unit | Baseline | Candidate |
|---|---|---|---|
| Moving camera texture priority | µs | 375.20 | 210.75 |
| Moving camera terrain plan | µs | 215.95 | 118.10 |
| HUD, bindings and lighting | µs | 17.30 | 9.39 |
| 54,000 distinct triangles and two samples | µs | 944.85 | 745.05 |
| One large range and two samples | µs | 851.75 | 451.70 |

## 7G. Verification and reproduction

The benchmark checked the fixed update/cycle trace on each measured run. All 96 separate image comparisons matched, 24 per setting for Blood1 DX12, Vulkan, enhanced Vulkan and Kelethin DX12. These captures cover game frames. The separate GPU test checks interpolated positions at 90, 120, 144, 165 and 240 Hz and tests packed and direct uploads plus overlay restoration. No multiplayer runs were used.

Use the installed champions-benchmark skill from the engine directory with bundled Python and fresh output folders. Select the same US executable pair for each mode. Run calibrate.py with gameplay, efficiency or diagnostics and --runner, alternating build order. Use benchmark.py pixels --before and --after with the same binaries. Keep the desktop idle if possible. The render-performance notes list the standalone C++20 flags. Run terrain_cache, terrain_plan, frame_buffers, upload_mirror, renderer, gpu_scene, presentation_history and render_ranges with assertions enabled. Pass bench to terrain_cache or presentation_history for component timing and bench skew for an uneven range. Pass bench to frame_buffers when comparing against a baseline without the allocation target.

### Individual results

Each entry shows before → after regardless of launch order. Raw logs and per-trial JSON are under engine/build/priority7 locally. The timing builds have SHA-256 digests 7ef804cb5dedce250d13f356e3ad2b8f713686b5027aad2515e8c17209664f68 and 9b1349d212c774769fe658ae7281518514d879c94bba6bf43eb2b4e350445d48.

| Route | Mode | Pair | FPS | 1% low | p99 ms | CPU ms/frame |
|---|---|---|---|---|---|---|
| Blood1 | Gameplay | 1 | 119.29 → 119.99 | 45.66 → 88.31 | 15.09 → 11.01 | — |
| Blood1 | Gameplay | 2 | 120.55 → 119.91 | 58.43 → 61.75 | 15.95 → 15.11 | — |
| Blood1 | Gameplay | 3 | 120.91 → 120.17 | 57.28 → 61.76 | 16.01 → 15.25 | — |
| Blood1 | Efficiency | 1 | 93.30 → 115.41 | 15.72 → 42.58 | 52.62 → 17.46 | 7.40 → 10.56 |
| Blood1 | Efficiency | 2 | 119.90 → 120.39 | 86.99 → 58.14 | 10.78 → 15.69 | 5.75 → 10.26 |
| Blood1 | Efficiency | 3 | 120.27 → 119.88 | 64.78 → 92.04 | 14.37 → 10.62 | 8.44 → 5.55 |
| Blood1 | Efficiency | 4 | 119.99 → 119.69 | 89.91 → 74.24 | 10.70 → 10.75 | 5.49 → 5.37 |
| Blood1 | Efficiency | 5 | 119.99 → 119.65 | 63.42 → 59.87 | 11.49 → 14.52 | 6.18 → 10.99 |
| Blood1 | Efficiency | 6 | 119.74 → 119.65 | 54.88 → 52.14 | 15.81 → 17.05 | 9.48 → 8.95 |
| Blood1 | Efficiency | 7 | 120.36 → 118.52 | 66.01 → 48.38 | 14.44 → 13.14 | 8.67 → 6.86 |
| Blood1 | Efficiency | 8 | 109.27 → 120.01 | 32.28 → 87.29 | 24.96 → 10.94 | 10.32 → 6.39 |
| Blood1 | Efficiency | 9 | 118.59 → 120.50 | 48.86 → 66.48 | 16.52 → 14.25 | 7.88 → 9.04 |
| Blood1 | Diagnostics | 1 | 100.04 → 118.77 | 13.43 → 54.80 | 50.16 → 15.96 | — |
| Blood1 | Diagnostics | 2 | 119.96 → 119.02 | 90.36 → 51.67 | 10.63 → 15.47 | — |
| Kelethin | Gameplay | 1 | 94.38 → 119.91 | 11.12 → 70.77 | 69.73 → 13.05 | — |
| Kelethin | Efficiency | 1 | 75.88 → 114.24 | 8.94 → 47.37 | 89.45 → 19.08 | 8.43 → 8.42 |
| Kelethin | Efficiency | 2 | 117.56 → 117.13 | 53.22 → 57.95 | 17.75 → 16.37 | 8.83 → 8.57 |
| Kelethin | Diagnostics | 1 | 118.14 → 99.02 | 53.71 → 35.18 | 15.55 → 23.52 | — |
| Kelethin | Diagnostics | 2 | 81.34 → 116.50 | 22.94 → 49.82 | 38.89 → 18.55 | — |
