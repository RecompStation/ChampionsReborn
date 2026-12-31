# Solo frame pacing and Windows thread scheduling

**Decision.** Keep the existing limiter for normal play. The timer experiment cut cycles spent waiting in isolation but produced more late wakes. The live sessions did not establish a consistent benefit. No priority, processor affinity, power plan or multiplayer changes were made.

## What the tests showed

1. **Foreground.** Activation attempts on Blood1 did not maintain focus through the fight. After the user requested continued desktop use, testing switched to runners built with automatic window activation and raising disabled. No further focus requests were made. The loaded baseline baseL had mixed focus (about 21% of samples). No sustained foreground comparison was obtained. These are live windowed replays on an active desktop, not a foreground launcher result.
2. **Scheduler.** Windows denied kernel context switch recording. The fallback sampled Windows system thread states, retaining only named game threads. State 1 means ready to run. Samples are counted between successful presentations. They are not percentages of elapsed time, counts of hitches or precise context switch timestamps.
3. **Limiter.** The experimental Windows timer aimed to wake 0.65 ms early. It and its benchmark option have since been removed. The results below describe the historical test builds.
4. **Controlled work.** Six below-normal priority worker processes ran during each main loaded fight. Their lifetime was capped at 55 seconds and all measured samples confirmed the requested worker count. The desktop's other work varied. Identical worker counts did not guarantee identical total load. Earlier activation pilots used normal-priority workers and are listed separately.

### Thread state results

| Run | Total CPU busy | Rendering thread ready | Ready samples inside gaps over 33 ms | Ready samples in shorter gaps |
|---|---:|---:|---:|---:|
| Blood1 original, loaded | 100% | 120/406 | 15/18 | 105/388 |
| Blood1 timer, loaded | 100% | 136/195 | 88/90 | 48/105 |
| Blood1 final default | 56% | 12/597 | 0/3 | 12/594 |
| Kelethin final default | 57% | 4/1,642 | No such gaps | 4/1,642 |

The loaded Blood1 traces show a strong association between long gaps and the rendering thread waiting for CPU time. The emulation thread was ready in 5/18 and 12/90 samples within those gaps. The sampler was itself delayed. Median sampling intervals rose from about 16 ms in the final traces to 20 and 67 ms under load. Short waits could be missed entirely. The two saturated traces do not isolate the timer's effect. The 100% CPU reading cannot show the size of the backlog.

### Limiter in isolation

The test used the actual two wait functions in a separate harness, alternating order for 800 waits per version, with matching deadlines 4–14.2 ms away. The timer cut mean thread cycles per wait from 6.18 million to 1.43 million. Wakes over 1 ms late increased from 6 to 14, and p99 lateness increased from 0.59 to 2.49 ms. A second test at a 1.25 ms margin during much heavier contention recorded 226 versus 233 late wakes and p99 of 10.35 versus 10.98 ms. Neither experiment returned before its deadline. These are wait costs only. The experiments ran during Kelethin warm-up, outside measured windows.

## How to read the measurements

The champions-benchmark efficiency replay used Windows DX12, 960 × 720, 120 Hz, live audio, temporary saves and the US 2.00 inputs on a Ryzen 7 9800X3D and Radeon RX 7900 XT. Blood1 measured ticks 3100–3701 and Kelethin 9000–10526. FPS counts successful presentations, advancing/s counts motion progression and updates/s measures the game clock. Physical scanout was not measured. CPU busy is median system utilisation. Process CPU time adds all game threads. Queue p95 covers posting to starting a scene, including prior work and scheduling delays.

All 27 timed sessions matched the benchmark cycle hashes. Separate captures of the original and final default builds matched all 96 images and their cycle traces across Blood1 DX12, Vulkan, enhanced Vulkan and Kelethin. These checks cover only the tested routes and settings. Each row identifies its local folder under engine/build/pace9. The runs used frozen inputs isolated from concurrent room development. Both test builds suppressed startup activation. The local setup archives retain normal startup behaviour.

* base and btrace use the original limiter. after and atrace use the experimental limiter. The L suffix denotes extra workers. Con denotes Kelethin. The trace rows include diagnostic overhead.
* final uses normal pacing in the final opt-in build. timerR and timerR2 use the same final executable with the option enabled. The last four untraced Blood1 sessions alternated normal, timer, timer, normal. CPU use ranged from 51% to 97% across these four and the two normal runs averaged 116.41 FPS. No FPS gain can be inferred from that comparison.
* The initial no-worker comparisons held 120.08 → 119.97 FPS in Blood1 and 115.67 → 107.04 in Kelethin with the experimental timer. With workers, the corresponding pairs were 117.58 → 100.23 and 109.32 → 103.95. Load was higher on the timer side of each pair. The final default Kelethin session reached 119.88 FPS at 33% CPU use. Compare load and focus before interpreting any difference.

## Repeating the tests

Run from engine using the installed champions-benchmark skill and a fresh output directory. Supply a compatible runner built from the current source. For a clean foreground test reserve the desktop first, use --foreground and verify foreground equals 1 in the measured efficiency data. The switch makes a single request. It cannot guarantee focus. Omit --sampler for timing comparisons. Check load_complete before comparing loaded runs. The regular launcher can request focus independently of the helper.

```powershell
./tools/portable/llvm-mingw/bin/clang++.exe -std=c++20 -O2 -static tests/scheduler_trace.cpp -lntdll -o build/trace.exe
./tools/portable/python/python.exe -B tests/performance_scheduling.py --runner path/to/current/ps2run.exe --game both --workers 6 --sampler build/trace.exe --out build/recheck-scheduling
```

[Benchmark wrapper](../tests/performance_scheduling.py) · [Thread sampler](../tests/scheduler_trace.cpp) · [Previous investigation](performance-scheduling.md)


### Background comparisons

| Run | Game | Busy % | Focus % | Workers | FPS | Advancing/s | Updates/s | 1% low | p99 ms | Gaps >33 ms | CPU ms/present | Queue p95 ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| base | RTA | 40.10 | 0 | 0 | 120.08 | 120.08 | 59.94 | 82.03 | 10.68 | 0 | 5.01 | 0.68 |
| after | RTA | 56.06 | 0 | 0 | 119.97 | 119.97 | 59.94 | 88.66 | 10.79 | 0 | 5.63 | 0.80 |
| afterL | RTA | 100.00 | 0 | 6 | 100.23 | 100.23 | 53.59 | 7.52 | 29.77 | 9 | 7.17 | 16.46 |
| baseL | RTA | 94.89 | 21.05 | 6 | 117.58 | 117.58 | 59.94 | 41.56 | 16.65 | 2 | 6.84 | 4.75 |
| btrace | RTA | 100.00 | 0 | 6 | 104.21 | 104.21 | 58.75 | 17.90 | 48.12 | 22 | 6.80 | 33.07 |
| atrace | RTA | 100.00 | 0 | 6 | 49.04 | 49.04 | 41.57 | 8.79 | 107.53 | 128 | 10.01 | 105.81 |
| baseCon | Norrath | 72.35 | 0 | 0 | 115.67 | 115.67 | 59.94 | 44.18 | 20.05 | 1 | 8.36 | 3.22 |
| afterCon | Norrath | 82.12 | 0 | 0 | 107.04 | 107.04 | 59.94 | 38.83 | 24.01 | 1 | 9.66 | 4.99 |
| afterConL | Norrath | 100.00 | 0 | 6 | 103.95 | 103.95 | 59.21 | 24.24 | 28.51 | 13 | 7.48 | 16.58 |
| baseConL | Norrath | 95.27 | 0 | 6 | 109.32 | 109.32 | 59.95 | 39.49 | 21.37 | 1 | 8.81 | 4.40 |
| finalR | RTA | 78.96 | 0 | 0 | 119.19 | 119.19 | 59.94 | 53.77 | 15.66 | 0 | 9.09 | 3.29 |
| timerR | RTA | 68.37 | 0 | 0 | 118.47 | 118.47 | 59.93 | 48.61 | 17.70 | 0 | 7.08 | 3.32 |
| timerR2 | RTA | 51.41 | 0 | 0 | 119.97 | 119.97 | 59.94 | 80.80 | 11.24 | 0 | 5.24 | 0.70 |
| finalR2 | RTA | 97.35 | 0 | 0 | 113.63 | 113.63 | 59.64 | 34.73 | 18.24 | 3 | 10.56 | 16.61 |
| finaltrace | RTA | 56.34 | 0 | 0 | 118.56 | 118.56 | 59.83 | 48.31 | 16.89 | 1 | 7.98 | 2.51 |
| finalCon | Norrath | 33.33 | 0 | 0 | 119.88 | 119.88 | 59.94 | 73.04 | 12.41 | 0 | 5.49 | 0.85 |
| finaltraceCon | Norrath | 56.91 | 0 | 0 | 119.96 | 119.96 | 59.94 | 73.02 | 12.82 | 0 | 5.79 | 1.12 |

### Focus attempts and early load checks

| Run | Game | Busy % | Focus % | Workers | FPS | Advancing/s | Updates/s | 1% low | p99 ms | Gaps >33 ms | CPU ms/present | Queue p95 ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| b1 | RTA | 29.45 | 0 | 0 | 119.99 | 119.99 | 59.95 | 95.72 | 10.25 | 0 | 5.08 | 0.53 |
| bL | RTA | 100.00 | 0 | 8 | 77.23 | 77.23 | 55.59 | 15.66 | 52.26 | 61 | 8.96 | 43.72 |
| b2 | RTA | 93.37 | 0 | 0 | 119.91 | 119.91 | 59.96 | 66.37 | 12.67 | 0 | 7.25 | 1.76 |
| b3 | RTA | 51.70 | 0 | 0 | 120.00 | 120.00 | 59.95 | 69.99 | 13.05 | 0 | 7.05 | 1.52 |
| b4 | RTA | 28.50 | 0 | 0 | 119.98 | 119.98 | 59.94 | 91.11 | 10.49 | 0 | 5.61 | 0.39 |
| b4L | RTA | 65.53 | 0 | 6 | 120.03 | 120.03 | 59.96 | 83.87 | 10.74 | 0 | 6.69 | 0.74 |
| b5 | RTA | 36.74 | 0 | 0 | 120.07 | 120.07 | 59.94 | 93.81 | 10.46 | 0 | 5.93 | 0.42 |
| b6 | RTA | 40.06 | 0 | 0 | 120.03 | 120.03 | 59.96 | 94.68 | 10.34 | 0 | 5.28 | 0.13 |
| b7 | RTA | 31.06 | 0 | 0 | 119.98 | 119.98 | 59.94 | 91.01 | 10.82 | 0 | 5.96 | 0.43 |
| b8 | RTA | 44.41 | 0 | 0 | 120.07 | 120.07 | 59.94 | 79.16 | 11.97 | 0 | 6.81 | 1.52 |
