# Native engine roadmap and implementation notes

## Roadmap

Updated against the `native-engine` working tree, including the native coverage and material tests. This is the working plan for the engine. Multiplayer has separate phase numbers in [Online research](ONLINE-RESEARCH.md).

**Phase 9 has an opt-in native frame path.** The standard launcher still uses hybrid rendering. See [Independent gameplay frames](#independent-gameplay-frames) for the current boundary, checks and limits. The earlier experiments below are separate comparison modes.

| Phase | Implemented scope | Where it runs |
|---|---|---|
| 1 | Capture frames, inspect disc archives and compare draw streams | Developer tools |
| 2 | Decode and validate skinned character strips for shading | Hybrid gameplay |
| 3 | Decode world geometry and normals, add fixed directional lighting and screen-space contact shadows | Hybrid gameplay |
| 4 | Add screen-space ambient occlusion, bloom and distance haze | Hybrid gameplay |
| 5 | Build a native scene graph with camera, bounds, picking and export | Live scene collection and tools |
| 6 | Set up supported triangles and materials natively and provide a CPU reference renderer | Shared gameplay backend and standalone rendering |
| 7 | Decode animation curves, evaluate skeletons and skin meshes | Supported live branches and standalone rigs. Gameplay still schedules and blends actions |
| 8 | Import models, equipment, animation and static level scenery from the ISO and render with an independent camera | Standalone preview. Dynamic scene population, scripts and gameplay effects are outside this milestone |

### Reusable renderer, Phases 13–20

Use **Visual > Rendering Mode > Native (Experimental)** and restart the game. Hybrid remains the default. The supported inputs are USA v2.00 and Europe v1.01. Each installation builds its own asset index from the selected ISO. The renderer never needs an asset from the other edition.

| Phase | Engine responsibility | Integration boundary |
|---|---|---|
| 13 | `champions/frame.hpp` owns the renderable frame, material bindings, transparent edge ordering and UI composition. | The adapters supply a camera, material images, transformed corners and logical widgets. The WebGPU backend consumes the sealed frame. |
| 14 | `Resources` provides common bounded texture storage and eviction. The disc index resolves models, gear and terrain. Imported geometry retains bind positions, packed influences and triangle indices. | Keep per-thread caches separate. Archive lookup, variant matching, palette decoding and world streaming are specific to the game. |
| 15 | The scene hierarchy handles world nodes. `SceneQueue` pairs immutable geometry with a pose and a frame range for each visible instance. | The game still decides which characters exist and which equipment they wear. References held by the frame survive a level cache reset. |
| 16 | The WebGPU vertex shader skins the opaque model pass. A resident mesh buffer shares geometry across frames. Repeated meshes share instanced draws within contiguous opaque ranges. | CPU projection still supplies bounds, probes, lighting, casters and transparent edges. Sky, terrain and ordered translucent geometry retain their own paths. |
| 17 | `Surface` supplies one masked-material decision for actor colour and shadow casting. `Effects` collects moving lights, static fixtures, casters and reflective water using the shared lighting frame. | The game adapter supplies environment and surface data. Phase 24 moves fragment lighting to the GPU. The CPU prepares shadow and reflection samples. |
| 18 | The animation library composes attachments. `Particle` evaluates motion, colour, radius, glow and light emission. | The adapter supplies the selected action, local grip, particle parameters and clock. Game hit timing is unchanged. |
| 19 | `Interface` carries pixel-space widgets and effect layers. The renderer clips, orders and composites them, including preview backdrops and modal text. | The translated game supplies text and layout operands. The adapter converts the fixed-point coordinates and texture offsets. |
| 20 | Direct frames supply their own progressive output to window presentation, screenshots and asynchronous capture. Atlas uploads compare disjoint 16 KiB pages, with at most 32 writes per frame. | The adapter supplies the visible 640 × 447 or 512 × 509 area. The host still supplies timing, the device and the window. Blank startup fields can precede the first scene. |

The native renderer can draw the tested scenes without a game model packet, original overlay or framebuffer. The game still runs its simulation and UI producers. Its submission allocator maintains the return values expected by translated code. Removing those callers would require replacing parts of the game itself. The diagnostic overlay and Hybrid still use compatibility routines. Unrecognized object layouts and untested scripted scenes may still be missing.

### Native engine work in progress, Phases 29–36

Native (Experimental) still uses the translated game for simulation. The following changes share portable code between Windows and Linux. Hybrid remains the default.

* Scene snapshots carry entity kinds, parent relationships, stable identities and poses. The game still decides what spawns, how it moves, which actions play and which gear is equipped.
* The model resolver checks skin signatures against texture aliases in the selected disc archive. Player and preview skin use opaque coverage, including when casting shadows. Hair and equipment retain their separate materials. The fallback for unclassified materials estimates coverage from the alpha distribution.
* The interface reconstructs rows from packed field pairs before filtering, including odd-height PAL panels. It clips tiles on common edges, reduces dense hover shadows, and isolates inventory from the active world. The single-player turntable has its own projection. Multiple local players still need owner selection and framing checks. Original bitmap art and font resolution still limit detail at high output resolutions.
* The native clock carries fractional ticks across updates and resets after a stall. The presentation path can skip superseded pictures. Producing new poses still requires simulation updates.
* Shared audio code handles VAG blocks and stereo accumulation. Original voice scheduling and sound commands remain. The independent movie player below can run outside simulation. The game still controls scripted playback.
* Controller snapshots have an explicit eight-byte wire representation. The compatibility bridge still supplies game input. Save publication flushes staged data before selecting a generation and retains the existing slot validation, private saves and completion checks. Card conversion and game save interactions remain in place.
* The native rig blends masked tracks and handles root locks. The scene spatial index provides ground height for feet. These affect presentation only. Gameplay collision, mission scripts and combat timing stay with the simulation.

The standalone native_pipeline test covers both field layouts, portrait projection, highlight reduction, masked animation, stacked surfaces, controller packets, audio and PAL/NTSC timing. The native scene effects route opens the inventory from a hub snapshot and compares two consecutive left-panel captures. It also compares imported and disc assets, GPU visibility and atlas reuse. These checks cannot establish campaign-wide parity or verify Steam Deck behaviour.

#### Phase checklist and completion criteria

Only the US 2.00 and Europe 1.01 profiles have been exercised here. Do not use these results as an independence percentage. A successful frame only measures that route. Original game logic remains the reference for outcomes and navigation.

| Phase | Implemented and retained | Open work before sign-off |
| --- | --- | --- |
| 29 • Native data and entities | GameSnapshot, ModelFrame and EntitySet carry view, player status, actor poses, children, owner and lifetime. The adapter reads simulation pools. Portable headers have a regression check for direct guest access. | IDs currently describe consecutive observations. Off-screen and inventory-hidden actors now retain identity while still observed in the pool. Verify destruction and same-slot respawns across area transitions. Replace heuristic NPC and enemy roles with verified types. Unify pickup, projectile, destructible, scenery, light, effect and camera lifetimes with the roster. |
| 30 • Scene and rendering | Scene and interface data share a serial-numbered mailbox. Direct scene construction, portable visibility checks, material resolution, attachments, particle expansion, terrain streaming and projection use native code. The direct path suppresses duplicate draws and reports missing batches and packet reads. | Camera sources, action inputs, UI commands and some material bindings come from the game adapter. Prove coverage for scripted scenes, transitions, split ownership and other areas before retiring command generation or fallback paths. |
| 31 • Loop and timing | Shared fractional 50 and 60000/1001 simulation cycle budgets and presentation deadlines, bounded catch-up, background terrain reads, independent presentations and optional clip-space camera and animation interpolation. | Simulation ticks still come from guest events. Separate simulation scheduling from VBlank and move other blocking reads off the update path. Vertex interpolation adds up to one tick of visual delay and is not skeletal interpolation. |
| 32 • Audio and video | Native VAG decoding, bounded stereo streaming, live fixed and swept voice mixing and wet/dry stereo routing, SDL output and independent MPEG-2 decode and playback. | The sound driver still schedules music, environmental sounds, dialogue, effects, positional gains and voices. Verify track sync and frame presentation before replacing IPU playback. SPU2 still supplies envelopes, routing controls and effects. |
| 33 • Input, files and saves | One latched sample per pad transaction, host controller hotplug, Steam Input through virtual pads, keyboard, mouse, native files, asynchronous terrain, durable generation publication, validation and recovery copies. | The game still uses SIO2, CDVD and memory card protocols. Verify real device reconnects and game save round trips on Linux before removing adapters. |
| 34 • Animation and collision | Native sampling and masked blending, root locks, foot placement, attachments, tail motion, ground, radius and finite segment queries. The disc height grid supplies bounded fallback foot placement when no render triangle is available. Unverified rigs retain authored motion. | The game selects animation states and applies root movement. Verify native state transitions and movement, projectile and environment queries against the game before connecting results to gameplay. Cloth, hair and optional death physics require verified rigs. |
| 35 • UI | Atomic clipped glyph runs, shared widget and panel layers, portrait isolation, field reconstruction, hover grouping, glyph filtering, HUD safe area and contrast controls. | Original layout data and bitmap fonts remain. Replace screen construction with scalable text and native inventory grids, tooltips, creation, HUD, lobby and save screens. Verify ultrawide anchoring and accessibility with the original controls. |
| 36 • Runtime audit | See checks below. Retain shared services while Hybrid and game logic use them. | Complete live service tracing, retire callbacks proven unused, measure GPU execution times and memory over longer campaigns, and run the Linux package and cross-device checks. |

#### Windows validation for the scene and service changes

* With isolated progress, Native D3D12 boot-to-hub captures matched the pre-change run byte for byte across nine US and ten European images and both PCM dumps. This comparison covered the scene, clock, input, text and mixer changes before the final foot fallback. The controller test exercised virtual devices and the SIO2 bridge, not physical reconnects.
* WORLD contains an indexed collection of oriented height patches. The US 0x182F28 and European 0x1836F0 queries select the highest matching surface, irrespective of the character's Z. A local comparison used the translated routine with relocated WORLD data, host floor and no preemption. Seven diagonal samples per patch including corners matched on 128,382 patches across 111 levels per edition (898,674 comparisons each). Inclusive patch edges and truncating transform products matter. This is a fixture, not a walkability or projectile test.
* For an isolated hub run, set RTA_HEIGHT_TRACE=1 and capture stderr. Set RTA_HUB_HEIGHT_LOG to that log for the matching rta_terrain test. It rejects empty samples and mismatches. Neither standard boot route called the point query. The radius query (US 0x1834A8, EU 0x183C70) did run. Its trace records X, Y, Z, squared radius in grid units and returned elevation. The same test checks these records against HeightField::support using a ceiling of Z + 12. Both are comparison paths only. RTA_ENGINE_STATS reports player root, mesh support and highest surface separately. Never substitute a highest surface for a walkable floor under an overhang.

The radius replay matched 15,650 US and 14,239 European hub calls. A separate fixture invoked the translated range and support routines on relocated WORLD data with host floor/ceil and no preemption. Three probes per patch at radius six matched 385,146 results per edition, including 22,001 lower-surface returns more than 24 units below the upper sample and above -2000. The airarena and synthetic stacked-floor cases are retained in rta_terrain and native_pipeline. These probes do not exercise continuous player movement, projectile sweeps or multiplayer corrections.

#### Runtime audit and developer controls

* The game adapter in `runtime/include/ps2/rta_scene.hpp` reads game memory. Dispatch, EE memory, kernel events, VBlank and IOP synchronization in `runtime/src/system.cpp` still drive execution. VU, VIF, DMAC and GS paths remain for shared state, diagnostic capture and Hybrid. Skipping a draw does not establish that the producer can be deleted.
* IOP CPU, kernel, SIF, file services, CDVD, memory card filesystem, SIO2 and SPU2 remain reachable. IPU and IOP state are serialized. Preserve that state until migration and rollback tests pass. No original saves or media are included in the packages.
* In Native mode, `RTA_RENDER_HZ=120` opts into extra interactive presentations. The default keeps current-frame latency. Captures and synchronous replays remain on simulation frames. `RTA_HUD_PERCENT=85` scales the in-world widget group around screen centre (75–100). `RTA_TEXT_CONTRAST=1` increases label coverage. These are process environment settings.
* For recovery, set `RTA_SAVES` to the source Progress folder and run `python engine/scripts/rta_saves.py recover-copy GENERATION NEW_DIRECTORY`. Use a retained 19-digit generation, an absent destination outside Progress and the matching edition. No pointer in the source is changed. This checks filesystem and slot structure, not mission validity.
* Run `python engine/tests/native_scene.py` for portable header and fixture checks. Use `--native-effects` with a supported built ISO for live checks. Run `python engine/tests/native_video.py ISO` for decoder and dummy device checks. The Linux smoke workflow also compiles the decoder and runs native_pipeline without a game disc.
* With `RTA_ENGINE_STATS=1` and `PS2_PRESENT_LOG=1`, short 960×540 Windows D3D12 hub runs reached about 120 presents per second on both profiles. At 200 simulation frames they reported 192 extra US and 271 extra European presentations, with zero incomplete frames. Process peak working sets were 587 and 581 MiB, CPU time 6.73 and 6.70 seconds including startup. Presentation submission is a host measurement. GPU execution and display refresh were not measured. Dummy audio reported one startup underrun per run.
* Windows also passed Vulkan import and Hybrid checks, US Blood1 (34 parts, 493 batches), 111 terrain levels per disc and loopback room tests for readiness, late joining and controller streams. Linux execution, physical audio sync, hardware hotplug, multi-user inventory and a full connected campaign remain unverified.

#### Disc movie playback

The US startup at 0x32410C checks 0x506084. With skip clear, 0x324138 schedules 0x321788, which prepares PORKO_L.VAG and PORKO.LMP and calls 0x3202C0 at 0x3217FC. Boot with an initialized disposable progress folder and no controller presses to exercise this route. The usual automation skips it. The European startup uses SBLOGO.LMP and SNOWLOGO.TEX despite the movie files on disc.

Native now passes the US movie display surface through the original renderer from the start latch (0x506088) until completion (0x50602C) or skip (0x506084). The queued interface snapshot carries this choice. Empty frames elsewhere do not activate it. The original script, audio and IPU still run. This resolves the black picture without substituting a guessed 350-picture playback schedule.

Run `python engine/tests/native_video.py --scripted ISO` with a built game. Windows D3D12 captured 16 distinct nonblank US pictures during normal playback and seven when Start interrupted the logo. Sampled movie frames and entire PCM dumps matched Hybrid. The original handoff ended at serial 1044 normally and 801 with Start at 800. These are observations, not runtime deadlines. European startup issued zero IPU output and kept its static logo path. Native European images matched the earlier Native build, not Hybrid pixel for pixel.


The Windows and Linux SDL builds include a generic C MPEG-2 decoder from [Android Open Source Project](engine/runtime/vendor/aosp-mpeg2/SOURCE.md). The local ISO supplies both tracks. No codec installation or download is required during playback.

Run the built game executable with `--play-disc-movie "path/to/disc.iso"` for independent playback. Press a key or controller button to skip. Use `--check-disc-movie "path/to/disc.iso"` for a headless decode check or `python engine/tests/native_video.py "path/to/disc.iso"` to also test SDL presentation with dummy drivers.

The decoder returns planar YUV frames in display order, with timing derived from the sequence header. It currently accepts the progressive, macroblock-aligned geometry used by the game. The disc adapter reads BG/DATA/PORKO.SMG and the separate stereo VAG stream by name. The player assumes 48 kHz for that headerless track and holds the last frame through the remaining audio. Confirm timing by ear before replacing any scripted sequence. The standalone command leaves the normal boot path and user saves alone.

### Native engine work, Phases 21–28

Use Native (Experimental) after a restart. Keep the selected ISO available. The engine shares the translated game's simulation, save format and menu decisions. Hybrid remains the default.

| Phase | Implemented | Boundary |
|---|---|---|
| 21 • Content | The build writes an edition-specific, versioned native.pack with deduplicated geometry, materials, texture data, animation tracks and rigs. Matching builds reuse it. The loader checks records and can read from the ISO on a miss. | Compact imports leave large textures on disc. Gameplay and scripts still use the ISO. |
| 22 • World | Generation-aware scene identities, palette reuse, spatial queries for visible scenery and nearby textures, and level resets. | The game supplies entity lifetimes, equipment and action state. |
| 23 • Graphics work | Native frames bypass redundant primitive assembly and take models from scene data. The hub route requires no recurring VU1 strip draws. | Translated rendering callers, guest-visible writes, interface commands and compatibility paths still exist. |
| 24 • GPU | Resident geometry, instancing, incremental buffer and texture uploads, and fragment shading for lights, shadows, reflections and mist. | A GPU pass rejects fully offscreen skinned instances before skinning. Spatial visibility queries and lighting map preparation still run on the CPU. |
| 25 • Motion | Imported poses, two-link foot placement on supported ground, and secondary motion on verified Iksar and Vah Shir tails with Native animation enabled. | Unconfirmed rigs, hair, rigid equipment, cloth and deaths retain authored motion. Changes affect presentation only. |
| 26 • Interface | Native composition and scaling of interface layers, including sharper glyph edges. | The game supplies menu content, navigation, interactions and save decisions. |
| 27 • Platform | Bounded asynchronous terrain reads, local asset files and existing host input, audio output, window and storage services. | Original sound and movie processing and kernel services still run. |
| 28 • Presentation | Scene submission before the guest display interrupt and a presentation clock that can discard superseded frames. | Simulation still drives scene production. No extra frame of input delay for interpolation. |

For local texture overrides place raw RGBA bytes in `engine/games/<game>/overrides/<decimal TEX byte offset>.rgba` using the source dimensions and game alpha range 0–128. Restart after changing files. Offsets can differ by edition. Set `RTA_CONTENT=0` for a disc comparison or `RTA_GPU_CULL=0` to compare the skinned pass without GPU rejection.

Run `engine/tests/native_clips.py <native_pipeline executable> --all <ISO files>` to compare decoded animation samples. The native scene effects check also compares imported and streamed frames if the library is installed and there is no override directory.

#### Regression checks for the reusable renderer

Compile `engine/tests/renderer.cpp` with C++20 and `engine/runtime/include` on the include path. It runs without a disc, game code or graphics driver. It covers weighted positions, an equipment socket, particle expansion, UI ordering and clipping, instance ranges and atlas changes, including shrink and regrowth.

Run `engine/tests/native_scene.py --native-effects <ISO>` after rebuilding the selected profile. Check for GPU skinning, direct presentation, no fallback or model packet reads, and matching sparse and dense replay output. Use `--native-frame` for the moving-camera comparison with Hybrid and the diagnostic overlay. Set `PS2_GPU_BACKEND=vulkan` or, on Windows, `PS2_GPU_BACKEND=d3d12` to choose a specific driver.

In one 100-frame Windows Vulkan hub replay, atlas bytes uploaded fell from 754,787,344 to 12,503,488 on USA and from 634,011,180 to 40,536,120 on Europe. The comparison uses the same saved state per edition. It measures queue writes only. The mirror holds up to one additional atlas in host memory. The sampled dense frame reused all resident mesh bytes in both runs. This does not measure frame rate or establish parity for every location.

### Original integration milestones and open coverage checks

All four phases have working components. Each still has open completion checks. The order reflects dependencies. Phase 9 is the requirement for independently drawing the live 3D world. Phases 10–12 enhance it. Individual graphics features can be developed earlier, and optional enhancements do not block renderer independence.

#### Phase 9 — Live integration

1. Load level geometry, textures and models through the runtime with bounded memory use. Reuse the Phase 8 decoders. Own resource lifetimes across loads, restarts and travel.
2. Bind the gameplay camera and stable object identities to the scene. Update players, equipment, poses, enemies, pickups, breakables and scripted changes as they appear, move and disappear.
3. Draw world-space geometry on the GPU with native visibility, projection, depth and material handling. Start with static terrain, then actors and props. Hand off each pass once so the two paths cannot draw the same object twice.
4. Composite effects, transparency, HUD and menus correctly. Retain the hybrid path for unsupported cases and report which passes still require it.

**Completion check**

Enter the hub, travel to a combat area, change equipment, fight, collect loot, save, reload and return. Demonstrate that supported terrain and dynamic objects still render when their original geometry submissions are suppressed. Check the camera, occlusion, HUD, transitions and multiplayer against the hybrid path. A standalone render or matching screenshot alone cannot establish independence.

##### Hybrid integration checkpoint

With **Visual → Hybrid geometry** enabled, the runtime replaces positions, depth and primary texture coordinates on matching strips. Set `RTA_LIVE=0` for the prior geometry path. The four scene effects also activate native rendering for supported triangles.

- The build creates an edition-local `games/<profile>/native.idx` with the verified ISO digest, strip locations, terrain placements, lighting and equipment signatures. It uses the Phase 8 readers and rebuilds the index on version, digest or length mismatch. The setup archives exclude generated indexes and game data.
- The vector thread decodes immutable positions, normals, scatter, weights, seams and UVs from disc. It matches the first edge, checks the whole input shape and resolves repeated terrain by extent and translation. The GLB mesh extras include the placement identifier. The index caps each table at a million records. The strip cache holds at most 8,192 entries. Each lookup examines up to 16 candidates. The terrain texture cache retains one bank of up to 8 MiB and clears at 1,024 entries or four million decoded pixels, with up to one additional texture before clearing.
- The original camera or joint palette transforms the strip into homogeneous coordinates. Strips away from rounding boundaries can generate XYZ without consulting the original coordinates. Other strips require exact agreement. Missing or unsupported inputs stay on the hybrid path. Both paths submit once. The queue uses unused upper colour bytes to transport clip X, Y and W. The GPU performs the perspective divide for matching triangles. It preserves the alternating half-line field offset. The CPU retains bounds, edge setup and depth. Near rounding boundaries it also supplies exact screen coordinates.
- `RTA_ENGINE_STATS=1` logs cumulative strip counts under `[live]`. The direct counter is a subset of the first three categories. It counts strips that skipped XYZ comparison, including repeated passes. GPU projection counts are per triangle. These are different measures and neither is a percentage of the scene.

The graphics thread resolves the active area by its name and two world header fields. It streams up to 24 placements per frame, with limits of 64K meshes, three million vertices and 12 million resident texture pixels. The terrain preview and static light map can use these meshes without incoming terrain triangles. The live GPU samples matched indexed terrain and equipment textures from an 8 MiB region in the existing scratch buffer. HD overrides retain priority. Set `RTA_ISO_TEXTURES=0` to bypass direct sampling or `RTA_ISO_EQUIPMENT=0` to bypass just the equipment bindings. Shared equipment strips with ambiguous owners stay unbound. See `[terrain]` and `[equipment]` in the stats log.

On the experimental world path, a reflective equipment strip can use the ISO colour seam and material when the three positions, UVs and owner agree. The game still supplies the skinned geometry and reflection layer. Ambiguous pieces keep their existing draw. The equipment switches above do not disable the independent terrain materials.

##### Independent gameplay frames

Rebuild against the selected ISO, choose **Visual > Rendering Mode > Native (Experimental)** and select **Apply visual**. Restart the game after switching modes in **Options > Visual**. Choose **Hybrid** to return to the default. Native mode automatically activates the renderer without changing saved Hybrid geometry preferences. The separate `native` comparison uses the original display for overlays. The direct path requires the primary GPU backend, scene bridge and a supported disc profile. Leave experimental hardware emulation off. The save format is unchanged.

- Gameplay supplies the camera, action choices and clocks, equipment state, text and menu layout. The direct path no longer scans completed game draw packets or reads the original animated joint cache. Original CPU routines still execute for simulation, allocator and return-value compatibility. The diagnostic overlay retains a packet reader.
- Native mode reads up to 16 action layers per skeleton, samples relocated ANM keys, blends masked local translations and shortest-path quaternions, applies root-motion suppression and composes the hierarchy. A 32-entry cache checks the source bytes before each reuse. Gameplay retains action transitions and hit timing. Logs report sampled and unsupported skeletons under `[actions]`. A missing pose can leave a rigid model, so check this separately from frame completion.
- The native renderer projects the common character root from gameplay position, heading, height, scale and forward offset. It takes equipment grips from the owner and selects full-detail model sections using the outfit mask. Each wearable has its own ISO mesh and texture identity. Matching by mesh alone would conflate identical geometry with different textures. Live texture fingerprints still disambiguate these variants. For shared VIF addresses the renderer compares the selected skin sample with the ISO texture entries. A repeated first edge may appear hundreds of times. Resolution examines up to 4,096 index entries per bucket, skipping duplicate offsets and checking the full 64-byte prefix. The Blood1 Dark Elf body includes a section beyond the old 32-probe cutoff. A failed lookup is logged as `[asset-miss]` and a failed batch as `[model-miss]`.
- The native scheduler reads the four player slots, equipment banks, large actor pool and small prop pool. It validates live links, applies camera bounds and samples actions from simulation state. This covers the observed NPCs, enemies, barrels, debris, chests, portals, save points, ring objects and pickups. Dropped items use their physics basis, scale and pivot. The dome archive supplies sky meshes with a shared camera-relative transform. WORLD supplies linked placements.
- Text and panels take layout values at ten game-side producer sites before submission. The original submission routine is bypassed in direct mode. Its allocator bookkeeping and return address remain for compatibility. Character creation resolves the race, appearance and eight outfit slots from the five-entry preview cache. Imported outfits use the cache entry keyed by zero, the save's race descriptor and its equipment visibility rules. During a save check the scheduler waits for the selected outfit to become resident. The model and accessory draw hooks have been removed from both ISO profiles. Scripted objects use recognized simulation layouts, including the ring's independently transformed companion. Script subclasses sharing the animated mesh/texture layout can also be recognized by their checked LOD table and stream header. Unknown layouts may be absent in Native mode. With diagnostics off, camera, enemy and pickup observers are bypassed. Input still comes from the live simulation. Set `RTA_ENGINE_STATS=1` to check `[import-preview]`, `[roster]`, `[props]`, `[resident]`, `[actions]` and `[models]`. Compare bound parts with total parts even if no frame is flagged incomplete.
- The first direct frame prepares the full terrain list and needed textures up to the memory caps. Visible terrain has priority over offscreen casters. Model and UI caches retire cold entries individually. Each holds up to 256 entries and four million pixels, with a separate two-megapixel limit for disc UI art. The GPU upload path compares all atlas pages in 16 KiB blocks and merges adjacent writes. A buffer change invalidates reuse. This can increase level-entry latency. Hybrid mode retains incremental loading. Rebuild each selected edition to regenerate its RTAIDX11 index.
- Water uses WORLD flags and the simulation grid, particles use twelve simulation rings and sixteen local sets across a bounded page pool, weapon trails use 64 circular position histories and the automap uses exploration cells with separate PAL and NTSC projections. Direct rendering skips packet decoding for these producers. Text, panels, map markers and billboards use their layout operands before the guest reuses the registers. The helper in rta_prompt.py checks each profiled instruction in its basic block. Within each logical layer the renderer reverses the producer order for both labels and panels together. This keeps a modal window above the earlier screen even when they use the same depth. Set `RTA_LAYOUT_TRACE=1` to inspect layer, order, dimensions and label counts every 100 frames. The mounted disc file table supplies HUD, icons, map icons, frontend, language and hate icon archives. The renderer matches image and palette data from the layout to its own TEX images, ignoring relocated transfer destinations and trailing padding. The runtime still needs the layout and texture identity. Modified glyphs, segmented inventory textures and uncatalogued art can use resident data. Removing the original layout functions or asset loader would break visual coverage.
- The renderer looks up the active world in the selected disc index, reads the camera from the profile's WORLD descriptor, schedules terrain and sky, resolves model pieces against the ISO and skins them from joint inputs. Equipment uses attachment transforms. Menu previews can draw with no active world.
- The simulation thread snapshots textures and native quads, including loading art before the source buffer is reused. The graphics thread draws terrain, models, water, particles, weapon ribbons, map tiles, HUD and menus with its own WebGPU buffers and depth target. Direct frames bypass the original display texture and field blending. Blank transitions clear the target. Unmapped producers may be missing, so a clean counter alone cannot establish visual parity.
- The existing runtime still handles vertical blank timing, window sizing, presentation and screenshots. The original program may issue residual transfers and clears. The default path stays available for unsupported content. No original overlay is silently added to repair a missing direct pass.

From the project root, run `python engine/tests/native_scene.py --native-route "<iso>"` for boot through character creation to the hub and `python engine/tests/native_scene.py --native-frame "<iso>"` for camera movement and hybrid comparison. The tests use temporary cards. With `RTA_ENGINE_STATS=1`, inspect `[native-input]` for detached records and `modelPackets=0` on direct frames, `[models]` for resolved parts and batches, `[native-coverage]` for incomplete frames and `[native-frame]` for `overlay=0`.

Windows checks covered USA 2.00 and Europe 1.01 through the hub. Additional USA blood1 captures covered combat, inventory, a longbow swap, checkpoint saving and reloading from an isolated copy. These checks do not certify every effect, loot interaction, scripted transition, multiplayer, Linux driver or disc revision. The test for legacy triangles inspects the captured draw stream at the target frame. The moving-camera comparison checks that the diagnostic overlay reads model packets and the direct path reads none. The native HUD, minimap and effects use layout hooks in both supported translations. Inventory uses resident TEX resources that may be split across multiple linked storage blocks. Those blocks describe asset storage and must remain readable.

##### Native actor experiment

Enable **Visual > Hybrid geometry** and set `RTA_TERRAIN_PASS=actors` before launching. Rebuild once for the edition-specific model and texture index. Unset the variable to return to the default renderer. The actor pass includes the independent terrain pass.

- Before the original vector program runs, the renderer matches an incoming model strip to the selected disc. It reconstructs topology, seams, positions, normals, weights and UVs, skins them with the current joint palette and posts a separate draw to the graphics thread. The single-threaded runner performs the same operation directly.
- Native materials come from paired archive entries or equipment cache records. Unique equipped variants have priority. The renderer derives base lighting from the level records and keeps the sky dome from writing depth. It feeds the posed mesh into the scene graph and optional lighting passes. The actor texture cache holds at most 256 entries or four million pixels and clears at area reset.
- A per-strip ticket suppresses the corresponding original geometry only for accepted batches. The second character pass is matched by ordered XYZ. Rejected batches stay on the hybrid path. The native pass can run with `RTA_LIVE=0` and `RTA_ISO_TEXTURES=0`, which disable the older strip and material overrides.
- The scene tracks up to 128 ground or placed pickups by lifetime, position and descriptor index. These are scene nodes for inspection. A node alone does not identify a particular mesh. Shared skins, material variants, alpha, reflections, portal effects and changes of equipment can differ visually.
- The launcher's normal path remains available. This experiment still consumes original model selection, visibility, palette uploads, the gameplay camera and shared render targets. It does not retire the original vector programs. Sprites, overlays, maps, menus, transparency and effects still involve the original renderer.

Run `python engine/tests/native_scene.py --actor-pass "<iso>"` after building. The moving hub check compares terrain-only replacement, native actors, removal without replacement and a strict isolation frame, then verifies the original control returns. `actors-only` suppresses **all** remaining triangle primitives while the native world owns a frame, including map and effect triangles. It leaves sprites and lines enabled. `actors-omit` suppresses matched actors without drawing replacements. Both are diagnostic controls. With `RTA_ENGINE_STATS=1`, the `[actors]` counters report model and equipment batches, rejected batches, suppressed primary and secondary triangles and remaining triangles. They count strips and primitives, not unique characters or overall progress.

Windows validation covered moving hub replays on Vulkan and D3D12 with both supported ISOs, including threaded execution. The strict USA Lost Battleground replay at frame 4000 exported 556 mesh groups (414 model and 142 equipment batches) with the older geometry and texture overrides off. It kept visible enemies and the player but lost the minimap and some shadowing. A separate isolated inventory test dropped 20 arrows, observed a pickup node, recovered the arrows and equipped a longbow. Inventory itself used the hybrid path. These samples do not establish full coverage, multiplayer correctness or Linux runtime behaviour.

##### Independently scheduled terrain

Set `RTA_TERRAIN_PASS=world` in the game process environment, enable **Visual > Hybrid geometry** and rebuild the updated sources. Leave the variable unset for standard play. The switch is local to that process and does not modify save data. The game still owns the gameplay camera and shared display targets.

The renderer uses the main depth clear to identify the viewport. It culls the resident ISO meshes, clips against the near plane, sorts by material, and builds an indexed draw list without reading original terrain draws or material registers. It withholds tagged static geometry before the scene builder and submits its own triangles at the next non-terrain pass using the same writable depth target after the sky. Dynamic draws, effects and UI continue compositing on that target. Camera and lens data come from the last completed frame. Thin seams, delayed camera response, cutout differences and missing baked shading are possible.

The pass has a separate 24 MiB GPU texture arena. Opaque materials use their own filtered, clamped ISO textures. They bypass original palette decoding and HD overrides. Shading, alpha and secondary passes are still under development. A missing level, invalid camera, incomplete streaming, missing visible textures or a draw list above 131,072 triangles or the texture budget leaves the normal path in place. If no actor starts the opaque pass, a draw reading the world target or the end of the frame drains pending terrain. Unusual scripted views and transitions need live checks.

Run `python engine/tests/native_scene.py --world-pass "<iso>"` after building. This disables the old live strip substitution and ISO texture override, moves the camera, compares against suppression alone (`world-omit`) and checks that the baseline returns. The developer control deliberately leaves holes. With `RTA_ENGINE_STATS=1`, `[world-pass]` logs source triangles suppressed, native triangles submitted before raster culling, visible material groups and texture words. The two triangle counts can differ because the new pass has its own culling and clipping.

Windows checks generated terrain lists for 111 levels per edition. Moving hub replays on Vulkan and D3D12 submitted 6,711 triangles across 71 material groups on USA and 3,129 across 29 on Europe. The USA blood1 combat replay also exercised the shared depth target. These are sample views. The original vector programs still run to produce packets that the renderer discards for the claimed layer. Other geometry, camera and lens extraction, sky, transparency, UI and final display still use parts of the original pipeline.

##### Earlier experimental terrain colour pass

Set `RTA_TERRAIN_PASS=1` in the environment of the game process and enable **Visual > Hybrid geometry**. Leave the variable unset for normal play. This developer experiment has no saved setting. Rebuild after updating the source. The same switch works with the Windows and Linux runners.

For matching terrain packets, the renderer resolves the placement and strip offset, stages indexed triangles from the streamed level and projects them using the last completed gameplay camera. The GPU receives new triangle positions, depth and texture coordinates once for the group. Subsequent original draws in the same packet are suppressed. Missing resources, an incomplete level, unsupported states and near-plane crossings leave the group on the normal path. The strip offset uses the packet space normally reserved for a reflection tint. This experiment uses neutral vertex colour. Expect lighting differences, thin seams and possible motion lag.

The original stream still triggers each group and supplies render state and material information. The first source triangle must pass the existing eligibility checks. This proves replacement of geometry within a scheduled pass. It does not establish independent visibility, scheduling, actor rendering or composition.

After building each profile run `python engine/tests/native_scene.py --terrain-pass "<iso>"`. It uses the real runner, an isolated card and a temporary hub state. It compares moving frames with normal rendering, replacement, suppression alone (`omit`, test only) and normal rendering again. The test requires the same source draw stream and suppression counts, visible holes in the control and a smaller image error when the native batch is drawn. With `RTA_ENGINE_STATS=1`, `[terrain-pass]` reports groups taken, source draws withheld and replacement triangles sent to setup before raster culling.

These dependencies apply to the older strip replacement experiments. See [Independent gameplay frames](#independent-gameplay-frames) for the direct renderer.

##### Renderer regression checks

Run after rebuilding the selected disc profiles. Use a C++20 compiler with `engine/runtime/include` on the include path to build `engine/tests/rta_terrain.cpp` and `engine/tests/native_pipeline.cpp`. The following examples take paths to the resulting executables.

```sh
python engine/tests/native_terrain.py "<terrain test>" "<USA ISO>" "<Europe ISO>"
python engine/tests/native_clips.py "<pipeline test>" "<USA ISO>" "<Europe ISO>"
python engine/tests/native_scene.py --native-effects "<USA ISO>" "<Europe ISO>"
python engine/tests/native_scene.py --native-indoor "<USA ISO>" "<USA Progress folder>"
```

The terrain test checks indexed levels, supported base model sections and shared palette bindings. On both tested editions it visited 111 levels, 5,528 sections and 571 bindings per disc. This is an asset test. It does not execute all scripts. The effects test compares isolated and consecutive presentations at the same frame and checks that disabling effects restores the baseline. `[native-upload]` reports atlas bytes requested and reused. These counters do not measure FPS. `[native-art]` reports the disc image count, hits and resident cache entries. The indoor recording expects Blood1 in slot two and uses a temporary copy of Progress. It exercises the loading screen, script props, equipment and particles. Never distribute the game data or test saves.

#### Phase 10 — Dynamic lighting and materials

Native mode reads primary and character lighting and the placement of Torch, Firepot and Campfire objects from the current ISO. Gear uses the character lighting records. Fixture colours, height offsets and radii are engine defaults. Nearby fixtures take at most half the local light budget. Active particle pools supply transient lights based on age, position, colour and brightness. The renderer ranks these lights within the remaining budget and tests local light visibility on terrain and actors. This heuristic can miss spells or light particles that should remain unlit. After 12 consecutive observations of a warm emitter nearby, a fixture fades between 24 and 48 observed frames without its flame. Off-camera frames and saturated emitter lists do not advance this timer. Fixtures with no identifiable particle source keep the authored light. Bright neutral bursts can illuminate surfaces, while dim, neutral smoke is rejected. Diffuse response uses surface colour and specular highlights retain the light colour.

**Target**

Use world-space lights and normals, map game events such as torches and spells to light sources, and give materials appropriate diffuse, specular and emissive responses. Supply sensible defaults for original textures. PBR maps and replacement artwork are optional.

**Completion check**

Moving a light or actor changes nearby surfaces correctly. Rotating the camera does not rotate a fixed world light. Spell lights expire, and switching the feature off restores the baseline.

#### Phase 11 — Dynamic shadows and reflections

Native mode uses a 384 by 384 light-space depth map with a second surface for local-light and reflection queries under overhangs. Low-cost mode stores one surface at 192 by 192. Skinned casters use the same ISO texture as the colour pass. Mixed transparent and solid alpha selects a cutout, while uniformly zero alpha remains opaque. This is a heuristic. Opaque texels write depth. The renderer blends fractional edges with water in reverse-depth order when space permits. The full shadow filter weights fractional texel coverage. Reflection rays test the depth interval travelled at each step and choose the first crossing of the two stored surfaces. More than two overlapping surfaces, translucency and off-map reflections still need visual verification. Water uses the simulation height field and a view-dependent Fresnel weight. Reflection rays that leave the map use the level lighting to tint the horizon and sky.

**Target**

Implement and test two separate features. Render light-dependent shadows from static objects and animated actors. Add reflections to suitable materials such as water, with a fallback for information outside the camera view. Existing contact shadows and ambient occlusion remain separate settings.

**Completion check**

A moving actor casts a shadow onto other geometry, light movement changes it, and a reflective surface responds to camera movement. Check offscreen cases, transitions, quality settings and frame cost.

#### Phase 12 — Environmental effects and polish

Native mode draws the sky, world, ripples and particles before compositing the HUD. Depth-based ambient occlusion, bloom and distance haze run on native targets. Ground mist uses player height and camera depth. Distance haze uses a tint from the active world lighting when available. Low-cost scene effects reduces filter taps, uses a 192 by 192 shadow map, six to twelve reflection steps and at most four local lights. It does not enable any effect on its own.

**Target**

Prioritize parity for remaining sky, water, particle, fog and transparent passes. Tune memory use, frame pacing and quality presets. Consider volumetric lighting, weather-responsive surfaces and improved anti-aliasing individually. Cloth simulation and foot placement are optional animation projects.

**Completion check**

Document remaining compatibility passes, compare representative indoor and outdoor areas, and record frame time and memory on the target devices. Only claim complete rendering independence once the intended visual passes work without original graphics submissions.

### Verification for Phases 9 to 12

For the experimental mode run `python engine/tests/native_scene.py --native-effects "<iso>"` after building. It exercises the boot route, each of seven effects, the combined and low-cost settings and exact baseline restoration. The separate `--native-frame` test keeps fullscreen filtering off on both paths to isolate camera, actor and HUD differences.

Run `python engine/tests/native_scene.py --native-import "<iso>" "<Progress directory>"` with an equipped, single-character save in the first import slot for that edition. The test copies the current numbered snapshot to temporary storage and opens the character preview through the menus. It checks skeleton and accessory counts, complete model batches, packet reads and frame composition. A missing character or unexpected menu flow fails the test.

On Windows, the two supported disc builds passed the Vulkan route through creation and the hub, the seven effect toggles and restoration, plus the D3D12 moving-camera comparison. The latter matched terrain, actor, sky and world vertex counts in each edition. The tests also validate 111 terrain levels per disc offline. Offline validation does not exercise their scripts or travel.

A separate USA `blood1` replay found 36 active actors in the large pool, ten visible actors, 41 visible props and eight equipped player attachments. An isolated copy of the replay moved an existing leather pickup into view. It added one part and 14 batches, bringing the frame to 67 resolved parts and 777 batches. This checks rendering only. The import checks cover selected outfits. Campaign-wide object coverage, every equipment combination and multiplayer remain unverified. Linux hardware and frame pacing remain unmeasured.

An earlier Windows Vulkan sample of 240 headless hub frames per configuration, including startup and state restoration, measured the following elapsed milliseconds per emulated frame and peak process working set in MiB. The sample used three threads and RTAIDX11 builds. These are single runs without a frame pacing or GPU memory measurement.

| ISO | Native baseline | Seven effects | Low cost |
|---|---|---|---|
| USA v2.00 | 9.07 ms / 314 MiB | 13.08 ms / 323 MiB | 11.74 ms / 316 MiB |
| Europe v1.01 | 9.08 ms / 312 MiB | 12.75 ms / 321 MiB | 10.72 ms / 312 MiB |

#### Earlier hybrid checks

After building each profile, run both commands with a local supported ISO. The first checks native projection, strip coverage, preview and output parity. The second checks each scene effect, the combined result and a return to baseline. The standalone C++20 tests in `engine/tests/rta_live.cpp` and `engine/tests/scene_lighting.cpp` cover discarded coordinates, malformed strips, moving shadow casters, light changes, light expiry and reflection misses.

```sh
python engine/tests/native_scene.py --pipeline "<iso>"
python engine/tests/native_scene.py --scene-effects "<iso>"
```

Windows hub replays matched with the live geometry path on and off across four stationary and four moving frames per ISO and backend on USA v2.00 and Europe v1.01 using Vulkan and Direct3D 12. Combined effects retained the same original draw stream and player and camera positions. The moving test applies left and right stick inputs and an attack button press in the hub.

Before live ISO texture streaming was added, a short Windows Vulkan run on an RX 7900 XT measured 240 headless hub frames per configuration, including startup and state restoration. The values below are elapsed milliseconds per emulated frame and sampled peak process working set in MiB. Each cell is a single run. Timing and memory vary between runs, so these are rough comparisons only. They do not measure interactive frame pacing.

| ISO | Previous features (2015) | All four effects (32735) | All four with low cost (65503) |
|---|---|---|---|
| Europe v1.01 | 23.96 ms / 713 MiB | 27.80 ms / 608 MiB | 26.80 ms / 710 MiB |
| USA v2.00 | 26.38 ms / 558 MiB | 35.16 ms / 524 MiB | 32.17 ms / 520 MiB |

Compile `engine/tests/rta_terrain.cpp` with C++20 and the runtime include path. Run `python engine/tests/native_terrain.py "<test executable>" "<iso>"` after building the game. All 111 levels per edition passed the placement, triangle count, light data and texture residency checks. These checks sample textures and do not establish visual parity.

A USA blood1 save also exercised the terrain projection fallback during combat. With effects off, repeated runs differed by up to three channel levels at two pixels per affected frame in two of eight sampled frames. One difference also occurred between baseline runs. The source of the other remains unconfirmed. Draw streams matched. Loot, campaign travel, equipment swaps, saving, multiplayer, Linux and Steam Deck still need end-to-end verification.

### Compatibility and scope

- For every live milestone, test Windows and Linux, including Steam Deck where available, with USA v2.00 and Europe v1.01. Verify both launchers, ISO imports, visual settings, saves and online play. Record untested combinations explicitly. Windows Vulkan testing does not cover Linux execution.
- Keep profile checks and local ISO extraction. Other pressings need profile validation. Do not distribute game assets.
- Rendering independence and a fully independent game engine have different finish lines. The original executable still owns simulation, scripts, action timing and other gameplay systems. Replacing those systems, the remaining guest runtime and platform services would require a separate migration plan after auditing their dependencies. Phases 9–12 do not promise that migration.

## Phase 1 — Capture and asset inspection

Phase 1 records a single frame for offline inspection. No game assets are needed in the repository. Scene capture defaults to off and requires no network service.

## Build and test

Use the normal Windows or Linux build with your own unmodified ISO. The catalog command walks ISO9660 extents and does not assume a specific disc region, path to the image or sector layout. A successful catalog does not establish executable compatibility. The native build verifies the disc hash, boot ELF, region, projection sites and hook layout. USA v2.00 and Europe v1.01 have verified profiles. Other pressings require a profile and testing against that disc. Keep the hash checks intact.

From the repository root, use Python 3 (or engine/tools/portable/python/python.exe on Windows). The live test requires the corresponding built runner under engine/build. Each run uses temporary, isolated save and capture directories.

```sh
python engine/tests/native_scene.py
python engine/tests/native_scene.py "/path/to/game.iso"
python engine/scripts/rta_scene.py catalog "/path/to/game.iso" > assets.json
```

The live test runs the game twice with the same inputs and compares PPM output byte for byte with capture enabled and disabled while native meshes are enabled in both runs. The US sequence reaches the first hub at frame 8400. The PAL sequence captures character creation at frame 4100. These are offline reference cases. Tests do not require an existing save. The catalog and captures are local developer data and should stay out of releases and source control.

## Capture a different scene

Create an empty writable directory. Set both environment variables for one runner process. Use a new directory for each capture because the frame number determines both filenames. Let the game advance beyond the requested frame. The number is the emulated vblank count, independent of display refresh.

```powershell
$env:RTA_SCENE_DIR = (New-Item -ItemType Directory .\capture).FullName
$env:RTA_SCENE_FRAME = '4100'
```

```sh
mkdir capture
export RTA_SCENE_DIR="$PWD/capture"
export RTA_SCENE_FRAME=4100
```

Start the game from that shell and close the shell when finished. Inspect both files together.

```sh
python engine/scripts/rta_scene.py inspect capture/scene-4100.json --iso "/path/to/game.iso" > report.json
python engine/scripts/rta_scene.py wireframe capture/scene-4100.json > frame.svg
python engine/scripts/rta_scene.py compare capture/scene-4100.json repeat/scene-4100.json
```

Use `--page N` on wireframe to isolate a texture page from the material report. The SVG shows submitted triangles in framebuffer coordinates before depth rejection, including offscreen passes. It uses the most frequent scissor bounds. Compare reports changes in metadata, materials, primitive counts and the complete draw stream hash. This differs from a pixel comparison because addresses and ordering may vary while the screen stays identical.

## Game-side observations

The profile table drives injection in rta_prompt.py. The renderer never reads live game memory from the drawing thread.

| Hook | US | EU | Evidence and field |
| --- | --- | --- | --- |
| sceneProjection | 18619C | 18695C | Frustum construction reads f12 through f15. The first two values are field of view in degrees and aspect. Keep the remaining parameters raw. |
| sceneView | 1863FC | 186BBC | Frustum transform reads twelve floats through a0. World coordinates multiply the first nine as a row vector, then add the final three. |
| sceneSubmit | 16B7F0 | 16B8D8 | Original render queue receives the packet in a0 and texture in a2. |
| sceneEquipmentEnd | 178DEC | 17912C | Return site distinguishes equipment submissions. s0 retains the model. The verified player caller saves its record in s5 at sp+56. |
| sceneEnemy | 110D30 | 110D48 | Enemy update receives the actor in a0. Slot byte at +560 and XYZ at +16. Only observed updates are represented. |

Players come from the four profile-relative records at stride 0x4c30. Require the actor at +0x43d8 to agree with its seat at +968. Model index comes from +0x54. Captures retain the last camera and projection with their source frame because the game may reuse them. During the US hub test the player transformed to approximately (0, 34.69, 388.96) in camera space.

## Assets and materials

- ISO9660 directories contain loose LMP archives and GOB containers. GOB uses 40-byte entries with a 32-byte name and a byte offset and length. LMP starts with a count and 12-byte name, offset and length triples.
- VIF contains model packet data. For character bodies byte 0x22 gives the socket table offset in 16-byte units. The first 40 bytes provide a candidate signature. TEX begins with two little-endian 16-bit dimensions. Sample 256 bytes at +512 to disambiguate textures without transferring their content. FNV-1a signatures are lookup hints. Shared or modified assets can yield multiple or zero matches.
- EQCACHE, EQCACHE2 and WCACHE group equipment by name in HDR. Each variant has paired texture and model entries in DAT, addressed in 2048-byte sectors. The US hub test identified the club, leather body, boots and leggings. A cosmetic matched multiple entries.
- ANM begins with joint count, frame count and packed stream offset. rta_motion.py decodes signed translation and rotation keys, reading the most significant bits first within little-endian halfwords. rta_skill_motions.py exercises the existing motion pipeline.
- The scene stores up to 2048 game queue submissions. Asset links are currently specific to observed equipment calls. A GS material is the recorded primitive, texture, sampling, wrap, blending, depth/test, target and texture alpha state. Texture pages are transient. Phase 2 adds candidate triangle ranges for recognized models.

## Draw stream

The GS hook observes kick after primitive assembly and before the optional draw filter and CPU/GPU rasterizers. Both queued and synchronous paths use the same frame boundary. The little-endian RGS1 file contains eleven 64-bit state words per primitive and one to three 40-byte vertices, then DONE. The Python reader defines the exact layouts. Vertices include fixed-point screen XY, depth, RGBA, STQ, UV and fog. The 262144 primitive limit marks overflow FULL, which the reader rejects. This records projected geometry. See Phase 2 below for the optional extension.

## Phase 2 hybrid rendering

Use **Visual** in the launcher or **Options > Visual** in the title and pause menus. Select **Apply visual** in the launcher. In-game changes apply immediately and are saved to the launcher, except that HD texture packs load on the next start. Edge smoothing defaults to on. Other effects are opt-in. Existing users keep their previous mesh setting.

With Native animation disabled, the game evaluates animations, builds the joint palette, and still runs its original VU programs. For VU1 MSCAL 0x44 the native code reads signed positions at 1/16 scale and applies up to four weighted joint transforms in homogeneous coordinates. It expands repeated joints, strip destinations and texture seams. It checks the complete projected strip against the original at submission. Any unsupported layout, invalid weight, missing slot, invalid projection or discrepancy over 1.25 sixteenths of a pixel leaves that packet alone. Native skinning validates the draw for shading. The renderer preserves the game's exact fixed-point XY in every pass so that repeated draws interpolate identical depth. Only the private packet header receives a mesh key. Depth, UV, clipping, source lighting, fog and order stay with the original packet. Running both calculations has a CPU cost.

The WebGPU compute renderer marks these triangles separately and applies a small luminance and saturation adjustment before fog. Sprites, text and other unmarked draws bypass that adjustment. Both paths share depth and blending in submission order. The HUD shares the framebuffer. Phase 3 extends this technique to terrain. The phase does not replace the animation evaluator, add physics or introduce a separate scene graph.

### Inspect geometry

Use the Phase 1 capture instructions with `RTA_NATIVE_MESH=1`. Inspect with the same ISO. The high 32 bits of draw state word zero hold a position hash, or zero for the original path. In the inspection JSON, `strips` maps decimal hashes to zero-based, end-exclusive primitive ranges. Equipment candidates include the submitting player when available. Archive models list possible source files. Reused geometry, hash collisions and repeated instances can give multiple candidates. Never infer a unique object from the hash alone.

```sh
python engine/scripts/rta_scene.py inspect capture/scene-8400.json --iso "/path/to/game.iso" > scene.json
python engine/scripts/rta_scene.py wireframe capture/scene-8400.json --mesh KEY > strip.svg
```

Replace KEY with a decimal key from the report. The Python `strips(data)` iterator reads the first VIF stream in an equipment or archive model. It yields positions, normals, joint weights, UVs, strip indices and triangle lists. Triangle corners index UVs directly and use indices to address positions, normals and skin. Unrecognized formats may have no match. The runtime does not require an offline catalog.

### Optional HD textures

The existing GPU texture loader accepts an absolute directory via `PS2_TEX_OVERRIDE_DIR`. It expects textures_index.tsv and corresponding PNGs. Use `PS2_TEX_DUMP` with an empty local directory for a development session, then unset it. Keep the index and replace the desired PNGs at 2x, 4x or 8x the original dimensions. Point the override directory at the resulting pack. Use your own files and keep disc-derived assets private. No replacement art ships with the engine.

### Checks

Compile `engine/tests/rta_mesh.cpp` as C++20 with `engine/runtime/include` on the include path for a synthetic double-buffer, vertex preservation and fallback test. The live USA hub sample had 340 validated strip keys and 12,977 marked draws. All keys had candidate models, including 122 equipment keys. The European creation sample had 122 equipment keys. These counts describe specific frames on Windows. They do not imply coverage of every scene or ISO.

## Phase 3 world rendering

The native geometry path reads MSCAL 0x42 weighted strips and 0x46 static strips from VU1. The decoder expands signed positions, normals, weight runs, joint matrices, duplicate strip slots and texture seams. It checks projected positions against the original draw for weighted strips. Static strips use the view basis for normals and retain the game's projected positions. Lighting uses a fixed view-relative direction. UV payload padding carries the interpolants through the existing queue. The GS still receives the original UV, colour and XYZ values.

For eligible opaque geometry without validated normals, the renderer estimates a face normal from projected depth gradients. The renderer rejects sprites, depth-masked effects and unrecognized material passes. A 320 by 224 depth map built on the CPU travels to the GPU after frame submission. Six samples towards the light estimate short contact shadows. The shader fades the effect when last frame's depth differs from this frame. Offscreen objects cannot cast these shadows. Motion can briefly weaken or shift the result. This approach retains the existing depth-tested rasterizer and original visibility decisions.

The launcher sets RTA_VISUAL using the following bit values. Legacy RTA_NATIVE_MESH is still recognized for standalone tests. The game reports changes through [rta-visual] on stderr.

| Bit value | Setting | Effect |
|---|---|---|
| 1 | Native meshes | Validate and shade skinned character strips |
| 2 | World lighting | Directional diffuse shading on world geometry |
| 4 | Contact shadows | Screen-space contact darkening |
| 8 | Colour boost | Luminance and saturation adjustment on eligible surfaces |
| 16 | Edge smoothing | Final window AA, shared with F2 |
| 32 | HD texture packs | Load the local Textures index at startup |
| 64 | Ambient occlusion | Paired depth samples darken small concavities |
| 128 | Bloom | Nearby bright world pixels contribute a soft glow |
| 256 | Distance haze | Blend distant surfaces towards a cool tint |
| 512 | Hybrid geometry | Stream supported scene triangles to the compute backend |
| 1024 | Native animation | Decode motion curves and skin validated character strips |
| 2048 | Dynamic lighting | Directional and local lighting on eligible geometry |
| 4096 | Cast shadows | Project visible geometry into a directional shadow map |
| 8192 | Reflections | Approximate reflections on tagged models |
| 16384 | Ground mist | Fade distant low surfaces |
| 32768 | Low-cost scene effects | Reduce shadow, reflection and lighting work |

## Phase 4 world post-processing

The compute renderer reserves 8 MiB before the contact shadow depth map in the decoded texture buffer. Each native 16-bit framebuffer address maps to a depth and colour record. Colour writes from unmarked geometry clear the tag. The game's 2x resolve copies the nearest tagged depth only when all four source pixels still match. Page bounds keep source and destination separate. The display kernel verifies the stored colour again before sampling. The result goes to display scratch only. The second display circuit overlays it afterwards.

The effects operate at native pixel spacing using the first subpixel for classification at higher scales. This can leave small gaps at silhouettes. Occlusion and glow use eight pairs of screen-space samples. Bright sprites, offscreen lights and unrecognized render targets are excluded. Haze uses projected depth, so camera distance affects its strength. The experimental PS2_GPU_HW path bypasses these effects. No disc offsets or asset replacements are required.

Run `python engine/tests/native_scene.py --effects <ISO> [<ISO> ...]` after building the matching profiles. Each run creates temporary progress, enters the hub and replays a local snapshot with the effects disabled, individually enabled and combined. The test requires a visible image change and an identical captured draw stream.

For the live profile tests, set RTA_VISUAL=479 to enable the Phase 4 real-time features. Build engine/tests/rta_world.cpp as a standalone C++20 test with engine/runtime/include on the include path. The US hub replay accepted 659 of 726 candidate world batches in the captured VU sample. Counts depend on the frame. The 3x geometry check compares every submitted vertex, draw order and material state with visual effects off, excluding the local mesh identifier. It is separate from the capture-on versus capture-off check.

## Phase 5 independent scene representation

The C++20 scene graph in `engine/runtime/include/champions/scene.hpp` owns its geometry and has no dependency on a disc, emulated memory or a GPU. With **Native meshes** on, the runtime builds a scene alongside the existing renderer. Use `RTA_NATIVE_SCENE=1` to enable collection without mesh shading, or `0` to disable continuous collection. An explicit one-frame capture still requests a scene. Building the graph consumes additional CPU time and memory. There is no new visual filter.

### Using the scene

Acquire a read-only snapshot with `auto view = champions::scenes.acquire();`. Check for null. Copy it with `champions::Scene edit = *view;` to move, hide, reparent or instance geometry independently. The changes affect that copy only. Parent indices precede the child. Each surface references indexed geometry, a local pivot, bounds and a material. Material texture IDs and node indices are frame-local. The strip key on a validated character group is a fingerprint of the source positions, not an actor ID. Player and observed enemy nodes expose separate slot and position information. A mesh is never attached to a player by proximity.

Use `edit.visit(camera, callback)` for conservative frustum culling and `edit.pick(origin, direction)` for nearest triangle selection. World coordinates use game units and Z up. Camera space has X right, Y down and positive Z forward. Projected X and Y span −1 to 1 across the viewport. The GLB writer rotates the world to glTF Y up and transforms the camera along with it. Test the graph without the game by compiling `engine/tests/scene_graph.cpp` as C++20 with `engine/runtime/include` on the include path.

### Export and verification

From the checkout root after building the corresponding ISO, run the following with a new local output path.

```sh
python engine/tests/native_scene.py --export-scene "/path/to/game.iso" hub.glb
```

The command uses temporary game progress, enters the hub, checks every exported triangle against the original draw stream, then writes the file. Ordinary scene captures also produce a .glb alongside the .draw and .json when a valid 3D frame is available. Open it in a glTF 2.0 viewer. It includes vertex colours, UVs, mesh instances, camera and actor markers. It omits texture images, animation tracks, transparent effects, UI and unsubmitted areas. Keep exports local as they contain geometry from your disc.

### Runtime boundary

The adapter in `ps2/rta_bridge.hpp` takes an ordered copy of camera and actor data at vblank. The vector thread supplies focal lengths and reciprocal depth coefficients from the static terrain palette. The graphics thread pairs these with the matching frame, rejects non-world passes and reconstructs approximate positions using the centres of quantized XY and depth intervals. Depth is recovered as scale divided by the difference between encoded depth and bias. Strip keys transfer across passes only on exact ordered XYZ matches. Unsupported geometry remains visible through the normal game renderer. Missing current view, missing terrain calibration or exceeding 131,072 triangles or 32,768 groups prevents publishing a partial scene. A three-slot pool drops collection if readers retain every slot.

This phase separates the scene data model from the source that populates it. The adapter still depends on the original visibility decisions and submitted triangles.

## Phase 6 - native geometry and materials

Enable **Hybrid geometry** in the launcher's Visual page or in Options > Visual > More visual settings. It works independently of Native meshes and Native animation. All three add CPU and memory overhead. Use the regular compute backend. The experimental PS2_GPU_HW path bypasses native triangle setup.

For supported opaque and alpha-tested main passes, the bridge streams indexed corners from the scene builder before the frame is published. The native triangle encoder owns winding, coverage, scissor bounds, depth gradients, colour, fog and texel coordinates. Material combine mode and texture alpha travel with the surface in the high byte of word 27. The shared compute shader uses those flags. Submission order, texture lookup, framebuffer, alpha and depth tests remain shared with the compatibility renderer. Sprites, UI, blending, secondary passes, unsupported targets and missing scene buffers use the existing path. The live path still receives projected geometry and visibility from the game.

For an independent geometry check, set RTA_NATIVE_PREVIEW=1 during a one-frame scene capture. The additional scene-N.native.ppm is a 640 x 480 vertex-colour view drawn by champions/render.hpp from the completed world-space scene and camera. This CPU renderer supports near clipping, perspective-correct texture coordinates, RGBA image sampling, cutouts and depth testing. Captures have no image payloads, so previews omit textures, HUD and effects.

## Phase 7 - native animation and skinning

**Native animation** enables the C++ pose and velocity decoder on supported animation branches. The two executable profiles provide separate injection addresses. Unsupported initial poses, including special root motion, retain the original path. Animation dispatch, combat events, action blending and the live projected joint palette remain game-owned. The native skinning code consumes that palette for validated character strips and recovers higher precision scene depths only on matching positions. The screen depth stays quantized so the second pass agrees with the first.

For independent use, champions/animation.hpp reads packed ANM data, constructs the joint hierarchy, samples translation and quaternion curves, applies bind offsets and deforms positions with up to four weights. This standalone rig evaluator does not replace the live action mixer. No animation files are shipped.

### Regression checks

Compile engine/tests/native_pipeline.cpp as C++20 with engine/runtime/include on the include path. Run without arguments for synthetic coverage, or pass a stream of little-endian uint32 byte counts followed by ANM bytes to test whole clips. Use `python engine/tests/native_clips.py <compiled-test> <ISO> [<ISO> ...]` to exercise the player archives. Run `python engine/tests/native_scene.py --pipeline <ISO>` for each built profile. This compares the same hub snapshot with each path alone and together, checks native counters and verifies the independent preview. Set RTA_ENGINE_STATS=1 to log live triangle, pose, key and skinned vertex counts.

## Phase 8 - independent disc asset loading and rendering

Open **Visual > Preview asset** in the launcher. The editable list includes examples. The preview compiles a small C++20 viewer with your existing tools, reads the selected ISO and opens a separate SDL window. Close it to return to the launcher. The game executable, captured draws, saved games, network and guest CPU are never used. Previewing does not change gameplay or the Visual toggles. The importer and viewer work in a temporary directory, which is removed on normal exit.

Drag with the left button to orbit, right drag to pan and use the wheel to zoom. Arrow keys rotate. Space pauses or resumes the clip. R resets the view and Escape closes it. The viewer uses a CPU renderer. A large map can take several seconds to open and orbit more slowly than a small model.

### Asset keys

- `world/hub` loads static scenery from the world table, including surfaces outside the starting camera.
- `barrel.lmp/barrel` loads a complete prop. An archive suffix must be unique. Use the full path from the catalog for ambiguous names.
- `ant.lmp/ant@ant.lmp/attack1` loads the model and plays an animation.
- `wcache/bow/1` selects a weapon variant. Equipment keys are cache/family/variant.
- Join compatible parts with `+` before the optional clip suffix, for example `eqcache/bm_lethbody/11+eqcache/bm_lethboots/11@ragnar2.lmp/b_idlea`. Parts must share a skeleton and coordinate space. The preview does not apply gameplay inventory rules or attach separate weapons to sockets.

Run these from the project root with the prepared toolchain. On Windows use engine/tools/portable/python/python.exe in place of python. On Linux use python3 in the launcher build environment with CXX set. Only the interactive viewer needs SDL2.

```sh
python engine/scripts/rta_assets.py "/path/to/disc.iso" --list
python engine/scripts/rta_assets.py "/path/to/disc.iso" world/blood1
python engine/scripts/rta_assets.py "/path/to/disc.iso" ant.lmp/ant --texture ant_black --clip ant.lmp/attack1 --frame 13 --yaw 45 --pitch 22 --output ant.ppm
python engine/tests/native_assets.py
python engine/tests/native_assets.py "/path/to/disc.iso"
python engine/tests/native_assets.py --all-worlds "/path/to/disc.iso"
```

### Data flow and limits

The Python importer walks disc extents and reads GOB, LMP and equipment cache pairs without fixed sector addresses. It scans all VIF substreams for 0x42, 0x44, 0x46 and 0x48 strips. World records provide packet ranges, texture banks, quarter-unit translations and either signed axis permutations or fixed-point rotations. Non-mesh entries and surfaces with no colour binding are excluded. The little-endian CAR1 stream passes bounded texture payloads, indexed geometry, skin weights and an optional ANM to champions/assets.hpp. This local, transient format is internal to the importer.

The C++ library decodes tiled TEX uploads, palettes and sparse Huffman-coded world texture tiles. It samples the independent rig and builds a regular native scene. The viewer uses the native depth buffer, camera and textured rasterizer. The main game continues to use the hybrid pipeline. Preview lighting is directional, animation runs at 30 frames per second and textures use nearest sampling. Eight effect meshes on the tested US disc have palette-only placeholders and appear untextured. The preview does not execute scripts or simulate NPCs, sky, weather, particles, transparency passes or gameplay. No original art is included in setup packages.
