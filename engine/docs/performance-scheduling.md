# Windows CPU scheduling and solo frame pacing

**Keep Windows scheduling defaults.** The strongest signal in Blood1 was total CPU load. Across the same candidate executable with no overrides, median system CPU use of 44%, 89% and 100% coincided with 120, 106 and 52 FPS. The game used 4.1%, 5.1% and 3.4% of total CPU capacity respectively. The last run fell to 46.43 simulation updates/s, with audible timing at risk. Audio stretching engaged for 9.83 seconds and the device reported no queue underruns.

## Interpreting the comparison

* Compare the nearby default runs before4 and after3 under lighter load. Blood1 held 120.10 → 120.02 FPS, 1% lows were 83.51 → 85.50 and p99 gaps were 10.70 → 11.16 ms. Under heavier load before3 and after averaged 105.77 → 105.70 FPS. At saturation there was only one run. Every run appears below.
* Kelethin held 120.00 → 119.91 FPS with 59.94 updates/s. The 1% low fell from 78.55 to 70.76, with p99 up 0.92 ms. Median game 3D engine use also changed from 12.6% to 18.7%. One pair cannot distinguish a regression from desktop or driver variability.
* The time from posting a scene to starting it rose sharply in Blood1. Its 95th percentile reached 85.20 ms under saturation, while the median scene build was 4.49 ms. Queue time includes previous work, presentation, wake-up delay and time waiting to run. This trace cannot apportion them. In the saturated run the external sampler itself sometimes took over a second between readings.
* The diagnostic run with QoS showed frequent changes of logical processor, including 917 changes across 1,138 consecutive window samples in one reporting period. Samples miss intervening switches. This establishes movement, not a cause of stutter. Emulation waits tracked by the engine had a median of 0.055 ms/frame in this run.
* The corrected QoS request succeeded on the process and all three threads. In two busy QoS runs queue p95 was about 8 ms versus 12–13 ms in busy default runs. The p99 presentation gaps still reached 29–32 ms. Ideal processors and higher window priority were tested only under lighter loads. No override earned a default change.
* For the next comparison, repeat with the game in the foreground and a quiet desktop. Collect a short Windows scheduler trace during a reproduced hitch to separate runnable time from waits on other work. Keep saturated runs in a separate group. No other applications were paused or reconfigured.

## Method

Windows, Ryzen 7 9800X3D, Radeon RX 7900 XT, 120 Hz desktop, live audio, 960 × 720 DX12, one game at a time. The [Priority 7](priority-7.md) runner and the candidate use the same frozen US 2.00 build inputs apart from scheduling diagnostics and the optional QoS correction in system.cpp. Local packages use the full checkout. No gameplay, visual or multiplayer changes in this pass.

The Champions benchmark measured Blood1 ticks 3100–3701 and Kelethin ticks 9000–10526. All 19 measured runs matched their expected guest cycle hashes. FPS counts successful presentations. Advancing/s counts game time advancing in those presentations. Neither measures physical scanout. All runs used pacing timestamps and interpolation. Mode D adds diagnostic logging. Other rows use mode E with external process counters, system busy time from GetSystemTimes and a foreground-window ownership check at approximately 2 Hz. The game lacked foreground focus at the sampled times in the measured efficiency windows. CPU busy is the median across the entire machine including the game. CPU ms/present sums game process time across threads. Background load varied naturally. No fixed stress workload was added.

The initial runs used a temporary instrumented copy of the skill. The final five used [the repeatable wrapper](../tests/performance_scheduling.py) around the installed skill. The wrapper adds the load samples and foreground share to stats.json without editing the skill. Use a fresh output directory per run from engine.

```powershell
./tools/portable/python/python.exe -B tests/performance_scheduling.py --runner build/sched8/candidate/ps2run.exe --game both --policy default --out build/sched8/recheck
```

Use qos for PS2_QOS=1 or window for PS2_PRIO=0,0,1 in the child only. The exploratory ideal runs requested PS2_IDEAL=0,4,8 on this machine without pinning. With PS2_CORES=1 the runtime reports sampled processor changes and results of requested QoS calls. The Windows thread power information class is 3 and the process class is 4. Previously both were passed as 4.

Separate default-policy captures matched all 96 images byte for byte and their cycle traces. Each case covered 24 frames across Blood1 DX12, Vulkan, enhanced Vulkan and Kelethin. Coverage is limited to the tested routes and settings.

## All timed runs

Folder names under engine/build/sched8 identify runs. Before uses SHA-256 `9b1349d212c774769fe658ae7281518514d879c94bba6bf43eb2b4e350445d48`. After uses `febc3dd6fd70ff5eea7e53446290e319220c3325d5b415c1b46fc90a3340410f`.


| Game | Build | Policy | CPU busy % | FPS | Advancing/s | Updates/s | 1% low | p99 ms | Gaps >33 ms | Queue p95 ms | Build p50 ms | CPU ms/present |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| RTA | before | default | 87.30 | 114.97 | 114.97 | 59.82 | 27.33 | 26.17 | 6 | 12.08 | 4.07 | 8.59 |
| RTA | beforeD | default (D) | — | 119.98 | 119.98 | 59.94 | 66.57 | 13.66 | 0 | 1.53 | 4.21 | — |
| RTA | before2 | default | 35.61 | 120.00 | 120.00 | 59.95 | 93.06 | 10.33 | 0 | 0.30 | 2.52 | 5.50 |
| RTA | afterQD | QoS (D) | — | 111.33 | 111.33 | 59.90 | 34.91 | 25.55 | 1 | 9.34 | 4.04 | — |
| RTA | afterQ | QoS | 88.89 | 109.60 | 109.60 | 59.94 | 32.71 | 28.94 | 0 | 8.28 | 3.57 | 6.85 |
| RTA | afterQ2 | QoS | 91.41 | 106.95 | 106.95 | 60.02 | 30.52 | 31.81 | 3 | 8.06 | 3.61 | 6.94 |
| RTA | before3 | default | 88.91 | 105.77 | 105.77 | 59.97 | 28.88 | 31.34 | 6 | 12.24 | 3.67 | 7.09 |
| RTA | after | default | 89.45 | 105.70 | 105.70 | 59.99 | 28.24 | 32.38 | 8 | 13.00 | 3.61 | 7.68 |
| RTA | afterQ3 | QoS | 46.97 | 119.96 | 119.96 | 59.93 | 90.02 | 10.41 | 0 | 0.62 | 2.71 | 5.84 |
| RTA | afterIdeal | ideal | 39.39 | 119.99 | 119.99 | 59.95 | 92.76 | 10.52 | 0 | 0.52 | 2.66 | 5.56 |
| RTA | after2 | default | 100.00 | 51.92 | 51.92 | 46.43 | 8.44 | 102.22 | 128 | 85.20 | 4.49 | 10.49 |
| RTA | afterIdeal2 | ideal | 57.20 | 120.00 | 120.00 | 59.95 | 79.16 | 11.02 | 0 | 0.96 | 2.89 | 5.79 |
| Norrath | beforeCon | default | 36.73 | 120.00 | 120.00 | 59.94 | 78.55 | 11.83 | 0 | 1.10 | 3.20 | 5.79 |
| Norrath | afterQCon | QoS | 44.81 | 120.00 | 120.00 | 59.94 | 72.37 | 12.54 | 0 | 1.22 | 3.32 | 5.93 |
| RTA | before4 | default | 36.36 | 120.10 | 120.10 | 59.95 | 83.51 | 10.70 | 0 | 0.82 | 2.73 | 5.82 |
| RTA | afterPrio | window | 34.28 | 120.03 | 120.03 | 59.96 | 81.95 | 11.61 | 0 | 0.84 | 2.73 | 5.53 |
| RTA | afterPrio2 | window | 34.47 | 120.11 | 120.11 | 59.95 | 86.42 | 10.91 | 0 | 0.75 | 2.54 | 5.87 |
| RTA | after3 | default | 43.94 | 120.02 | 120.02 | 59.96 | 85.50 | 11.16 | 0 | 0.95 | 2.61 | 5.48 |
| Norrath | afterCon | default | 34.66 | 119.91 | 119.91 | 59.94 | 70.76 | 12.75 | 0 | 1.06 | 3.27 | 5.62 |
