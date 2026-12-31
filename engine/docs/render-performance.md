# Priority 6. Solo rendering and frame pacing

Windows, v0.4.8. The comparison uses a frozen working copy of the host, runtime and generated translations. Independent room development in the checkout was excluded from the comparison. Both builds use the same compiler settings, including disabled floating-point contraction. No network, combat timing, enemy logic, content or quality setting was changed.

## 6A. Measurement

The US routes use the Blood1 attack sequence and Kelethin village combat from the [combat audit](combat-performance.md). The regular Blood1 window resumes at tick 2700, warms up to tick 3100 and ends at 3701. The village replay starts from power-on and measures ticks 9000–10526. A level with a few NPCs, projectile recycling, transitions and equipment screens provide additional coverage.

The instrumented window uses the normal emulation, vector and rendering threads with a dummy audio device. Presentation intervals use successful surface returns with an advancing scene sample. This measures submission to the compositor. It cannot establish physical scanout, input latency or real speaker behaviour. The 1% and 0.1% lows use the mean of the slowest intervals, so the latter may depend on just one interval in short runs. The 120 Hz desktop used a 960 × 720 client. Native pass dimensions and the desktop resolution differ.

### Paced Blood1 at 640 × 447, Direct3D 12

The table shows medians of five per-run measurements for each build, alternating run order within pairs. Compilation and other game tests were stopped during this comparison. The desktop remained available for other work. Timings varied enough to make the paired deltas important.

| Metric | Baseline | Complete build | Pairs improved |
| --- | ---: | ---: | ---: |
| Median scene construction | 4.277 ms | 2.993 ms | 4/5 |
| p95 scene construction | 11.717 ms | 8.868 ms | 5/5 |
| Median queue delay | 0.379 ms | 0.123 ms | 3/5 |
| Advancing surface returns per second | 57.51 | 59.00 | 4/5 |
| p95 advancing interval | 38.87 ms | 37.62 ms | 4/5 |
| p99 advancing interval | 42.39 ms | 40.58 ms | 4/5 |
| 1% low | 23.01 | 23.97 | 3/5 |
| 0.1% low | 22.58 | 23.23 | 3/5 |
| Median window-thread busy time | 57.5% | 42.5% | 4/5 |

The paired scene construction changes ranged from 5.9% slower to 30.9% faster, with a median improvement of 24.7%. The median paired gain in advancing returns was 1.40 per second. Median host transfer time moved from 1.003 to 0.659 ms, improving in three pairs. Median emulation-thread waits were small at 0.115 and 0.130 ms. The GPU world pass measured 0.068 and 0.072 ms respectively. These results support a CPU-side gain. The slowest 1% still miss a 16.7 ms budget. Leave the clock and latency limits alone pending longer traces with lower logging overhead.

CPU pass, queue and GPU timer spans overlap. Never add them to estimate frame time. The geometry and atlas counters describe buffer traffic and capacity, not total VRAM or all heap allocations. During exploratory runs the ordinary D3D12 renderer reported 24 MiB combined geometry and atlas capacity in both campaigns. Enhanced Vulkan reached 72 MiB with its alternate atlas. At the 600th Blood1 geometry sample D3D12 had reused 972 MB of 3,088 MB requested. Enhanced Vulkan reused or avoided sending 4,761 MB of 6,190 MB requested at sample 1200. The APIs used different effects and scales in these runs, so these figures cannot rank the backends.

### Paced Blood1 at 1280 × 894, enhanced Vulkan

Across five alternating pairs, median scene construction fell from 8.896 to 6.137 ms and p95 fell from 24.108 to 17.534 ms. Both measures improved in four pairs. Median host transfer time fell from 2.265 to 1.980 ms in aggregate, with three pairs improving. The GPU world pass stayed close to 0.25 ms. These comparisons include all changes together and cannot isolate the effect of overlapping uploads.

Median advancing returns per second rose from 50.88 to 54.15. The individual changes were −2.55, +18.56, −3.55, +7.25 and +5.59 per second. Baseline runs ranged from 35.60 to 53.79. Median p99 interval fell from 41.74 to 32.46 ms, improving in three pairs. All ten runs matched the cycle trace. With this variability, the timing results indicate a likely scene construction improvement and an uncertain gain in presentation speed.

### Kelethin at 640 × 447, Direct3D 12

In one uncapped pair the window thread was busy 100% of the time in both runs. Median scene construction fell from 3.538 to 3.186 ms, p95 from 15.298 to 8.590 ms and median queue delay from 7.522 to 6.097 ms. Advancing surface returns rose from 44.09 to 51.81 per second. This single pair measures throughput under load. A repeatable gain during normally paced Norrath gameplay remains unverified.

## 6B–6D. Geometry and poses

| Change | Focused measurement | Fidelity check |
| --- | --- | --- |
| Submit three terrain corners with SSE2, with a scalar fallback | 318.2 → 122.0 µs for 18,500 synthetic triangles | All vertex bytes, invalid attributes, clipping boundaries, signed zero and capacity |
| Record the highest required joint count at mesh sealing and check each influence while projecting | 20.06 → 18.17 ns per checked vertex on a mixed synthetic rig | Scalar and SIMD references, invalid joints, zero weights and resealing |
| Cache restart flags on immutable model pieces and reuse them across poses | 7.107 → 5.677 ns per native corner, 6.120 → 4.983 ns for the legacy path | Every generated corner, replacement meshes, changed pose, missing material and invalid indices |

The actor cache holds only strip connectivity. A mismatched or missing identity triggers recomputation. Current bone matrices, normals and clip positions still come from the current pose. Triangle winding, lighting, texture coordinates, depth, transparency order and the original game clock remain unchanged. Focused timings are independent and cannot be totalled or interpreted as FPS gains.

## 6E. GPU uploads

Compact Vulkan vertex writes now use the foreground transfer callback also used for ordinary geometry. When the texture mirror has enough pages for parallel comparison, the CPU workers can scan them while the rendering thread submits vertex updates. The pack jobs finish before that callback. The renderer retains all WebGPU queue ownership and the same write order. The direct fallback still sends the full vertex buffer when packing saves too little.

An alternative to resize and copy for the texture atlas was discarded after its integrated benchmark regressed. No texture precision, mip, shader, resolution, particle or lighting reductions were used. The GPU test changes two distant atlas words, verifies the host mirror and reads back the GPU vertex buffer across packed, unchanged, partially changed, resized and direct draws.

## 6F. Work distribution

The range pool previously waited for every notified worker, including those that woke after the caller finished all work. The new join tracks workers that enter the job. Both admission and retirement use the pool mutex. The caller consumes outstanding chunks and waits for every active worker, including when foreground work throws. Delayed wakes cannot enter retired jobs. The queue depth, frame limiter, refresh rate and simulation remain unchanged.

The standalone stress test covers 12,000 submissions with concurrent callers, exception paths and short-lived buffers. Across five alternating 5,000-iteration tests, p99 fell from 51.7 to 3.0 µs for 20 tiny tasks and from 72.8 to 10.7 µs for 640. The median for 640 tasks moved slightly higher, from 3.0 to 3.2 µs. These jobs isolate scheduling overhead. Compare the real scene and surface timings before drawing conclusions about play.

## 6G. Repeatable checks

* Both US Orc Leader replays defeated the boss and spawned the battle plans. The 10,600 ticks, 52,154,241,612 guest cycles, interpreter totals, actor trace and 19 image and memory captures matched.
* Return to Arms inventory, projectile and reload tests matched 12 US images and 13 European images, with 40 projectile instances in each edition. The European Norrath route matched 71 images and the full cycle trace.
* Blood1 matched all 24 captures per setting on D3D12 and Vulkan at 640 × 447 and on enhanced Vulkan at 1280 × 894. Comparisons are within each backend and setting. The Vulkan test changes effects and resolution together, so it does not isolate scaling.
* The US Kelethin fight matched the update/cycle trace and 24 D3D12 captures. Each comparison used the same scripted inputs and game clock for both builds.

Use PowerShell in `engine`. Supply two matching US 2.00 executables, the US disc, a disposable Blood1 state saved at tick 2700 and its original Progress folder, or the prepared Kelethin assets. Use new output folders. The script copies the selected Progress generation into temporary storage, fixes the clock and directs keys, quick saves and card writes to the temporary folder.

```powershell
$python = "./tools/portable/python/python.exe"
& $python -B tests/performance_render.py $iso $before $after build/blood-window --blood $state --progress $progress --short --waits --pairs 5
& $python -B tests/performance_render.py $iso $before $after build/blood-enhanced --blood $state --progress $progress --short --waits --backend vulkan --enhanced --pairs 5
& $python -B tests/performance_render.py $iso $before $after build/blood-pixels --blood $state --progress $progress --short --capture --backend vulkan --enhanced --pairs 1
& $python -B tests/performance_render.py $iso $before $after build/village-window --con $assets --waits --unlimited --pairs 1
& $python -B tests/performance_render.py $iso $before $after build/village-pixels --con $assets --capture --pairs 1
```

Use `--unlimited` only for throughput diagnostics. Separate capture runs from presentation tests. The harness compares all update ticks and cycles, API, dimensions and capture hashes. Logs and per-run JSON include pass times, upload volume, queue delay, scene construction, advancing frames and failed presents. For a direct backend comparison hold all other flags fixed.

Standalone C++20 checks live in `tests/terrain_submission.cpp`, `weighted_projection.cpp`, `actor_assembly.cpp`, `render_ranges.cpp`, `renderer.cpp`, `native_pipeline.cpp`, `scene_submission.cpp` and `upload_mirror.cpp`. Use `-O3 -mavx2 -ffp-contract=off -Iruntime/include` and keep assertions enabled. Set `RTA_TERRAIN_PASS=native-only` for native actor assembly. The separate `gpu_scene.cpp` test also needs the bundled wgpu-native include directory, import library and runtime DLL.

## Follow-up. Frame pacing at 120 Hz

The earlier timings above used native presentation. For this comparison the benchmark explicitly requested 120 Hz, checked fractional samples, used live audio and sampled Windows process counters twice per second. The solo windows used DX12, a 960 × 720 client and the same US combat routes. The baseline was the frozen Priority 6 ship6 build. The candidate used the same frozen sources and compiler options with only `engine/presentation.hpp` changed. This excludes concurrent room changes. Both builds used the original game clock.

The renderer now keeps compact indices into the previous snapshot's ranges and resolves both sides of the match before accepting it. Duplicate keys on either side still disable interpolation for that key. Adjacent accepted ranges share jobs. On SSE2 the renderer checks the two projected positions with a packed divide, then interpolates all four clip coordinates together. The scalar path remains available. The display clock, queue limits, shaders, geometry detail, lighting and game logic are unchanged. This work is specific to interpolated rendering.

Each cell shows the median of the per-run results, before → after. The first pair ran baseline first and subsequent pairs alternated order. Frame gaps use successful surface returns. In these runs advancing frames and successful presentations agreed. The counter can slightly exceed 120 over a short window. The measurement does not include physical scanout.

| Metric | Blood1, five pairs | Kelethin, two pairs |
| --- | ---: | ---: |
| Presented frames/s | 119.77 → 120.00 | 115.44 → 119.93 |
| Game updates/s | 59.91 → 59.95 | 59.50 → 59.94 |
| 1% low FPS | 58.57 → 91.42 | 35.88 → 73.91 |
| p95 frame gap (ms) | 11.94 → 10.02 | 14.45 → 11.35 |
| p99 frame gap (ms) | 15.47 → 10.68 | 18.76 → 12.63 |
| Median scene construction (ms) | 3.39 → 2.57 | 4.12 → 3.37 |
| Process CPU ms per presentation | 10.49 → 6.10 | 9.10 → 6.22 |
| Total gaps over 33.33 ms across runs | 21 → 0 | 4 → 0 |

The p99 gap and 1% low improved in all seven pairs. Process CPU time per presentation improved in six. CPU time sums work across threads, so it can exceed elapsed time. The desktop remained in use. The first Blood1 baseline ran at 81.03 FPS and accounted for 20 of its 21 long gaps. Even excluding that pair, the remaining four Blood1 p99 gaps improved from 15.59 to 14.62, 15.47 to 15.18, 12.42 to 10.58 and 13.02 to 10.37 ms. These are short observations on one Windows system. The remaining p99 gaps exceed the 8.33 ms display interval.

### Verification

All 14 timed runs matched the historical game-cycle traces. All 96 separate images matched their respective baselines, with 24 each for Blood1 DX12, native Vulkan, enhanced Vulkan and Kelethin DX12. The fixed captures bypass interpolation, so the vertex and GPU checks below cover the intermediate frames.

From `engine`, run the installed champions-benchmark skill's `calibrate.py efficiency --game both --runner <path>` with bundled Python for each frozen executable. Alternate builds and use fresh output directories. Compare the per-trial `stats.json` files within each game. The historical `pixels` command checks fixed game frames separately from live interpolation.

Compile `tests/presentation_history.cpp` with the standalone options above. Without arguments it compares vertex bytes to scalar interpolation for ordered and reversed ranges, shuffled sources, duplicate IDs, changed attributes, invalid projections and endpoint cases. Run with `bench` for 54,000 synthetic triangles per pair and two display samples. Across three rounds the median cost fell from 4.32 to 0.90 ms. This isolated result cannot be converted directly into gameplay FPS. The GPU integration test also checks interpolated positions at 90, 120, 144, 165 and 240 Hz.
