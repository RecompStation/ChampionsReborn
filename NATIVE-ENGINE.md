# RecompEngine roadmap and implementation notes

Player-facing Rendering Mode names are **Original** (formerly Hybrid,
the default compatibility path) and **Reborn Renderer** (formerly Native,
experimental). Historical test results and internal identifiers retain the
earlier terms. The mode bit and saved profiles are unchanged.

## S1–S10 stability checks

Windows local checks use isolated profiles. The managed campaign path is USA
2.00 only. EU 1.01 remains an experimental separate build. No online
interchange of editions or save conversion is implied.

* S1–S2. RoomTests --campaign-codec exercises 310,397 compressed bytes
  and six malformed cases. --large-campaign checks all four relay peers
  receive the same 310,392-byte random record. This tests transport only.
  The game removes previous party records before transmission and installs
  the selected party on load. A guest saved a private hub slot and later hosted
  it. Both clients matched at tick 600 (811c9dc5, zero combat actors).
  A second test loaded Blood1 from slot 3 (346e5931, 810 actors). Both
  checked scheduler seed and checksum as well as world counters.
* S3. Dropping P2 then importing via P1 in the hub changed the local roster
  from two to one and back to two on each edition. rta_party.hpp uses the
  original area reload. Temporary events may reset. Replaying old drops
  or timers into the reloaded area would risk duplicating rewards.
* S4–S5. At scale 1, seven paired enhanced-shadow on/off samples of moving
  local P2 per edition and API showed no broad moving rectangle. This
  does not cover every wall or remote session. frame_audit.py found no
  failures across 600 consecutive offscreen frames each for USA Blood1
  and EU hub on Windows Vulkan and D3D12. Physical display pacing remains
  a device check.
* S6–S7. On the USA loopback room, use RoomTests --game --launcher-defaults
  --party-pair with RTA_DISC_TRAVEL=1 and RTA_DISC_LOOT=5. Isolate
  lobby Cross retries from the scripted inputs after the area change.
  Both peers saw 46 hits, four awards, one item, one pickup and eight
  gold at Blood1 tick 3000 (ea5f623a). The co-op arena had 1,737 actors
  at tick 600 (8b371671). No later campaign saves were available.
  Three and four clients matched input digests fb913bc5 and d05ce585
  respectively. The four-process Vulkan run peaked at 2.35 GB combined
  private bytes. A separate D3D12 run was stopped at the 21 GiB safety
  threshold before the queue fix below. These figures measure headless
  processes on one machine.
* S8. Run engine/tests/native_scene.py --checkpoint-audio with both ISO
  paths. Windows Vulkan matched the uninterrupted stereo PCM suffix
  and final cycle count for USA frame 5000 to 8405 (2,726,752 stereo
  frames, 41,354,584,223 cycles) and EU 6000 to 9405 (3,268,800 stereo
  frames, 55,473,019,605 cycles). The historical early drift did not
  reproduce here. This does not promise arbitrary checkpoint accuracy.
* S9–S10. Updated the setup guides and checked Windows launcher startup,
  both archives, the Linux bridge cross-build and all ten updater tests.
  Linux, Steam Deck, public rooms and mixed-device play need runtime QA.

### S7 follow-up on Windows memory use

Four simultaneous D3D12 processes without display surfaces queued up to
183 pending submissions per client in the reproduction. Private bytes
passed 7 GiB combined within nine seconds. In gpu.cpp, submit_draw now
waits for the oldest of eight draw submissions before reusing its slot on
D3D12 without a surface. Window presentation and Vulkan are unchanged.

To reproduce, run four headless USA hub clients from the same disposable
checkpoint with separate save directories, PS2_SCALE=1, RTA_VISUAL=16,
PS2_GPU_BACKEND=d3d12 and PS2_GPU_HW_MEMLOG=100. Check max_inflight and
combined process private bytes. After the change, all four completed
2,800 frames with at most eight pending submissions each, peaking at
2.34 GiB combined. RoomTests --game --launcher-defaults on D3D12 also
passed with four matching input digests (a3e18585), peak 2.41 GiB combined.

On the RX 7900 XT, single windowed USA Reborn hub runs at 1280×720 and
1× scale lasted 946 s on D3D12 and 945 s on Vulkan. From minute five to
exit, private bytes rose about 5 MiB each and dedicated GPU memory held
at 458 and 589 MiB respectively. RTA_PACING_TRACE with redirected output
slowed these runs. Use tracing off for performance checks. Separate
3840×2160, 4× checks covered startup and Blood1 on both APIs.

## Native UI quality (U1â€“U8)

UI quality, UI scale and HD UI textures supersede the earlier UI controls.
Original, Enhanced and HD select original, enhanced and scalable text,
respectively. UI quality overrides old independent text choices. Both launchers encode the same
30-bit settings word. Old settings remain readable. Applying a preset
normalizes legacy smooth/sharp selections. Hybrid masks the Native bits.

- U1. The game submits sprite rectangles and atlas coordinates. The host
  display draws the Native foreground after the world blit. Internal PPM
  captures exercise filtering and layout but exclude that final scaling.
  The original inventory turntable, item tooltip, scripted movies and
  fallback screens stay together on their existing path.
- U2â€“U4. Scalable uses a local signed-distance approximation based on the
  interpolated atlas coverage and screen derivatives. Cubic reconstruction
  uses premultiplied samples to avoid transparent colour bleed. There is
  no Unicode guess or installed font requirement. The glyph key is the
  decoded page plus the original UV rectangle. Disc language, icon remaps,
  placement, clipping, depth and advance remain authored. The technique
  improves magnification but cannot replace missing source contours.
- U5â€“U7. Scale after progressive reconstruction and clipping. HUD groups
  and the map use their original anchors. A non-gameplay foreground fits
  as one group inside the viewport, excluding full-screen quads. Keep
  original input coordinates and inventory ownership. RTA_HUD_PERCENT
  overrides the selector for diagnostics.
- UI packs. Set RTA_UI_TRACE=1 and read [ui-page] lines for decoded keys,
  dimensions and first use. RTA_UI_DIR overrides the launcher Textures/UI
  directory. ui.txt lists one 16-digit hex key per line. Supply a matching
  <key>.png in ordinary progressive RGBA order at the original aspect and
  equal or larger dimensions, preserving the complete atlas layout. Remaps
  and localized fonts can have different keys. Limits are 2048 per axis,
  1024 entries and 32 MiB decoded resident pages. Restart to reload. A page
  miss or a frame that would exceed the atlas budget retains original art.
- U8. renderer.cpp checks progressive and replacement atlas selection,
  adjacent edges and menu scale. gpu_scene.cpp checks a generated diagonal
  glyph, icon filtering, world isolation and double-size output. Windows
  ps2run checks used USA 2.00 dungeon Vulkan and Europe 1.01 hub D3D12.
  At 3x, changing Enhanced to Scalable with HD selected changed 25405 and
  13735 pixels respectively. Both scripted menus emitted the same four
  setting changes. Original Native Vulkan baselines, Hybrid controls and
  two inventory fields matched byte for byte per edition. Window checks
  used 1920x1080 and 2560x1080 respectively. No Linux gameplay or physical
  display measurement is implied.

## Native UI and surface detail (G1â€“G8)

- G1/G2. The production WebGPU device can retain the foreground range for
  the host display pass. The world stays at internal resolution. Bind groups
  are released at handoff, including transitions to original rendering.
  Bitmap labels preserve authored advances. Sharp narrows the interpolation
  region for magnified icons. Smooth uses bilinear filtering. Enhanced text
  adjusts coverage separately. Internal PPM capture intentionally draws the
  whole picture at internal resolution, so it cannot verify the final display pass.
- G3. Gameplay map geometry has its own transform. Connected sprite tiles
  share a scale and viewport anchor. Above 16:9, Match display UI compensates
  HUD width relative to viewport height. Keep inventory, preview and menu
  authority in the original layout. RTA_HUD_PERCENT overrides the user scale.
- G4/G5. A material word stores roughness, specular intensity, metallic
  fraction and normal strength. Optional packed XY gradients sit after
  albedo and before mip levels. Terrain caches hold at most 16 MiB of
  generated detail per scene. Actor slopes follow the four-megapixel
  source cache. Each slope pair occupies two bytes. The optional PNG
  cache is capped at 16 MiB. See README.txt for local pack format.
- G6/G7. Tangents come from world and UV derivatives. Relief fades under
  minification. Low quality uses one slope lookup instead of four. The
  material response uses the existing directional and point lights.
  Original opaque assets use dielectric defaults and existing gloss hints.
  Metallic values require explicit material input. Masks, UI and effects
  stay outside automatic generation. No disc offsets or conversion changes.
- G8. Run gpu_scene for display-target readback, reversion to internal
  rendering, isolated normal and finish changes, and foreground exclusion.
  Run renderer for anchored HUD groups and native_pipeline for continuity.
  rta_profiles.py checks Linux launch settings and game-to-launcher updates.
  Windows --check inspects both launcher modes after game preparation.
  Use separate disposable saves for US and EU. Recheck the dungeon with
  HUD scale 125% as the checkpoint notice appears. The fixed --health
  sampling rectangle in frame_audit.py assumes 100% scale.

## Rendering stability checks (R1â€“R8)

1. Set `RTA_FRAME_AUDIT=1` to trace input and completed frame coverage. Use
   consecutive P6 captures from `--frames-dir` and capture stderr. Run
   `python engine/tests/frame_audit.py captures --log replay.log --health`.
   Use --health only with the full first-player red bar in widescreen gameplay.
   Omit it for fades, menus or other layouts. --reference takes matched
   captures of the same dimensions and ticks. This is a coarse image alarm.
2. Native can receive only part of an authored draw list on one refresh.
   When HUD and authored effects disappear together in uninterrupted gameplay,
   keep the last complete picture for at most one refresh. Simulation continues.
   Carry split widgets and map data only into immediate recovery. If a bank
   switch delivers two HUD and effect lists, keep the fresh one when both
   have map coverage or neither has a map. Never replay sampled particles.
3. The shared material coverage and shader tests preserve authored reference
   alpha and distinct hard and fractional coverage. Avoid global opacity overrides.
4. Batch adjacent compatible instances only. Preserve A-B-A order and
   existing reverse-depth and blend policies.
5. Check texture and geometry input and cached joint requirements before
   GPU submission. Keep ordinary projected ranges for unsupported instances.
6. Reset identity on restore or scene discontinuity. A missing transform
   can hide an actor without destroying it.
7. Keep authored overlays and trails separate from simulated particles.
   Reject non-finite samples and stably order source-over billboards.
8. Run the renderer, native_pipeline, gpu_scene, scene_submission, scene_graph,
   scene_lighting and frame_audit.py --self-test checks. Verify both setup
   archives with UpdateTests.py. Linux CI includes the CPU renderer and scanner.

### Windows game regression

Use disposable profiles and the disc-specific ps2run executable. Restore a
moving dungeon save-crystal route with the map open (US 2.00) or hub with
map closed (EU 1.01). Use --widescreen, PS2_SCALE=1, RTA_VISUAL=203992.
Relative to restore, drive lx alternately at 255 and 0 starting at ticks
30, 80, 130, 210, 290 and 380 for 36, 40, 65, 70, 80 and 85 ticks.
Compare 479 contiguous images for 480 ticks with PS2_GPU_BACKEND=vulkan
and dx12. Keep checkpoints private and local to the matching build.

Both Windows APIs passed on RX 7900 XT. US lost the HUD ten times before
the fix. Afterwards ten single holds and four duplicate-list removals gave
zero flagged frames. At tick 1927 the map went from 2582 to 1291 cells.
EU needed neither intervention. End cycles matched across APIs at
11218896186 US and 25244531654 EU. A 3840x2160 Vulkan window run per
edition reproduced those counts. Hybrid controls sampled 60 images per
edition with the HUD present. These runs do not validate panel scanout,
all campaign transitions, the same dungeon on EU or Linux/Deck execution.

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

### Reusable renderer, Phases 13â€“20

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
| 20 | Direct frames supply their own progressive output to window presentation, screenshots and asynchronous capture. Atlas uploads compare disjoint 16 KiB pages, with at most 32 writes per frame. | The adapter supplies the visible 640 Ã— 447 or 512 Ã— 509 area. The host still supplies timing, the device and the window. Blank startup fields can precede the first scene. |

The native renderer can draw the tested scenes without a game model packet, original overlay or framebuffer. The game still runs its simulation and UI producers. Its submission allocator maintains the return values expected by translated code. Removing those callers would require replacing parts of the game itself. The diagnostic overlay and Hybrid still use compatibility routines. Unrecognized object layouts and untested scripted scenes may still be missing.

### Native engine work in progress, Phases 29â€“36

Native (Experimental) still uses the translated game for simulation. The following changes share portable code between Windows and Linux. Hybrid remains the default.

* Scene snapshots carry entity kinds, parent relationships, stable identities and poses. The game still decides what spawns, how it moves, which actions play and which gear is equipped.
* The model resolver checks skin signatures against texture aliases in the selected disc archive. Player and preview skin use opaque coverage, including when casting shadows. Hair and equipment retain their separate materials. The fallback for unclassified materials estimates coverage from the alpha distribution.
* The interface reconstructs rows from packed field pairs before filtering, including odd-height PAL panels. It clips tiles on common edges. Complete inventory panels use the original ordered presentation pass, including authored hover shadows. The independent portrait path remains available for incomplete submissions. See the two-player checks below. Original bitmap art and font resolution still limit detail at high output resolutions.
* The native clock carries fractional ticks across updates and resets after a stall. The presentation path can skip superseded pictures. Producing new poses still requires simulation updates.
* Shared audio code handles VAG blocks and stereo accumulation. Original voice scheduling and sound commands remain. The independent movie player below can run outside simulation. The game still controls scripted playback.
* Controller snapshots have an explicit eight-byte wire representation. The compatibility bridge still supplies game input. Save publication flushes staged data before selecting a generation and retains the existing slot validation, private saves and completion checks. Card conversion and game save interactions remain in place.
* The native rig blends masked tracks and handles root locks. The scene spatial index provides ground height for feet. These affect presentation only. Gameplay collision, mission scripts and combat timing stay with the simulation.

The standalone native_pipeline test covers both field layouts, portrait projection, highlight reduction, masked animation, stacked surfaces, controller packets, audio and PAL/NTSC timing. The native scene effects route opens the inventory from a hub snapshot and compares two successive fields with their corresponding Hybrid captures. It also compares imported and disc assets, GPU visibility and atlas reuse. These checks cannot establish campaign-wide parity or verify Steam Deck behaviour.

#### Stage A â€¢ Shared terrain queries

This first slice spans Phases 29, 34 and 36. USA 2.00 supplies the initial behaviour reference. Both supported imports feed the same data contract. The phase checklist below remains in force.

* The disc adapter in `engine/runtime/include/ps2/rta_terrain.hpp` follows each import's WORLD location, checks the index ranges and decodes the packed signed elevations once per shared grid. The lower four bits do not contribute to elevation. Original disc data remain untouched.
* `engine/runtime/include/engine/heightfield.hpp` owns the spatial index and queries over oriented patches, signed elevations, a sampling density and a caller-specified height ceiling. It uses ordinary float conversion by default and has no dependency on either game or console headers.
* `engine/runtime/include/champions/heightfield.hpp` selects the precision policy for seams, four world units per sample, the radius limit and a twelve-unit step allowance. The rendering adapter still uses bounded point queries for missing foot contacts. The radius query is checked offline against live traces. Original game logic remains in charge of movement.
* The regional executable hooks still locate different support routines and the two ISO builds still have separate archives, translated code and simulation timing. The shared field is in memory. It does not replace the ISO or require a new on-disk asset format.

Run `python engine/tests/native_terrain.py <rta_terrain executable> <USA ISO> <European ISO>` after building both imports. The test compares signatures over decoded fields by level name, excluding disc offsets and struct padding. The unit-grid fixture in native_pipeline uses different spacing and default arithmetic to exercise the reusable code independently. The native_scene tests guard the header boundary.

Windows D3D12 validation matched all 111 level signatures. With disposable progress, Native reached the hub on USA 2.00 (9 sampled presentations) and Europe 1.01 (10). Replaying the recorded radius queries against their respective imported fields produced zero differences across 15,650 US and 14,239 European calls. No Linux or Steam Deck run, full campaign comparison or multiplayer check was performed for this slice.

#### Stage A â€¢ Shared terrain materials and textures

The scene identity is the imported level name key. The adapter assigns dense texture slots in authored WORLD placement order before visibility or streaming decisions. A slot is stable within the matching level on the two verified imports. It is neither a persistent save ID nor guaranteed to survive reordering the source level. The compatibility adapter keeps the bank location, byte count, texture entry and original placement used by the Hybrid cache. Physical source addresses are still used to identify repeated references during import, locate packed content and look up optional replacement files.

The CPU reference backend and Native GPU submission use the same `engine::render::MaterialBindings` in `engine/runtime/include/engine/material.hpp`. It exposes material properties and borrowed texture views. Reacquire views after changing the backing tables. Eviction clears a view without renumbering its slot. The native frame uses level identity for interpolation continuity and texture slots for the per-frame upload cache. Pixel layout, sampling rules, and GPU shading are unchanged.

A missing packed terrain image falls back to decoding the original disc bank. If a visible binding is unavailable or malformed the terrain planner withholds that batch of terrain until it can render the visible set. This does not automatically switch rendering modes. Hybrid remains the default and retains original draws and compatibility keys. Character skins, worn variants, effects, UI art, and the scripted movie still have their own paths.

Validation on Windows D3D12 used USA 2.00 as reference. The two-disc native_terrain test compared mesh assignments, material properties and decoded RGBA signatures across 111 levels and 157,820 material slots per edition. All matched. Separate Native launches through ps2run matched their pre-change captures byte for byte (nine USA and ten European images). With the content pack disabled, hub replays also matched Native on both editions. Hybrid rendered a nonblank hub on each. These are selected gameplay frames and full asset checks, not a visual walkthrough of every level. No Linux runtime or distribution package was tested in this slice.

#### Stage A â€” Static scenery meshes and texture bindings

Both imports now build the same immutable indexed mesh representation from converted content or the original archive. Native rigid scenery uses decoded geometry, triangle indices and texel-space UVs for mesh identity. Texture identity includes dimensions and decoded RGBA pixels. Enable `RTA_ENGINE_STATS=1` to log distinct visible `[scenery]` pairs. Regional addresses and archive offsets stay in the adapter.

Champions still resolves source assets, material variants, placement transforms and visibility. Unmatched variants retain the archive material. The shared binding path covers rigid placements and stationary props without an active action, skeleton or physics. Animated objects, pickups, characters, equipment, sky, water and effects retain their existing paths. Hybrid remains the default and fallback.

Windows D3D12 game runs matched each editionâ€™s pre-change captures byte for byte (USA 2.00, 9 frames including hub frame 8400 and Europe 1.01, 10 frames including hub frame 9400). All 70 distinct US mesh/texture pairs appeared in Europe. Europe showed 24 additional pairs late in the hub run. Visible sets differed, so this does not establish full regional parity. With `RTA_CONTENT=0`, intro frames 1000 and 2000 and each restored hub frame matched the corresponding reference. All 47 intro pairs and the 23 US and 24 European hub pairs appeared in the respective converted runs. Hybrid hub replays produced visible output. These checks cover sampled placement and archive fallback. Inventory isolation, all material variants and Linux runtime remain unverified in this pass.

#### Stage A â€” Rigid equipment and attachment points

The shared Socket stores a joint index and local transform and composes them with a sampled bone and parent pose. The Champions adapter chooses the item, slot, visibility mask and grip, decodes the joint and resolves the editionâ€™s model and texture pair. Only exact paired rigid children with a valid parent socket in Native use decoded mesh and texture identities, cached material lookup and mesh UVs. Motion tracking includes the socket transform and joint to distinguish identical items on different hands. Unmatched archive variants, skinned outfits, unsocketed parts and Hybrid retain the previous binding paths. RTA_ENGINE_STATS=1 reports visible [socket] pairs.

Windows D3D12, pre-change vs rebuilt ps2run on the same disc and route, with disposable progress and cards

- Iksar Shaman creation through hub matched 9 US and 10 EU sampled frames. Opening inventory and unequipping the club matched five frames per edition.
- Wood Elf Ranger creation through hub matched 28 US and 32 EU frames. Both runs reported the same 12 mesh/texture/joint combinations. Inventory, unequipping the short sword with the bow active and returning to play matched seven frames per edition. Bow visible in both hubs and portraits, eight bow pairs on joint 29.
- Direct archive and Hybrid each matched their own pre-change hub replays on both editions. Direct archive matched converted replay. Restored Ranger frames differed from uninterrupted runs, so compare like-for-like captures.
- The renderer fixture checks a mirrored local grip and invalid sockets. Dual-wield gameplay, save-import previews and Linux runtime remain unverified.

#### Stage A â€” Retargeted animation and missing bow sockets

The Iksar Ranger's stance header at 0x9e7e0 was below the scene adapterâ€™s 1 MiB minimum. The ordinary address check remains intact. For a playerâ€™s private bank, the Champions adapter checks the slot, bank marker, model/class, exact generated entry, relocated offsets and backing data. It passes immutable, relative clip bytes to the existing Rig sampler. Event slots remain simulation-owned. Invalid private headers are rejected. Authored clip selection and decoding are unchanged.

For roster bows without a slot override, only an entirely empty socket 5 can use the hand joint, translation and imported rotation used by Champions. The reusable Socket receives a validated local transform. Existing sockets remain authoritative. The renderer does not patch the simulationâ€™s animation bank.

Windows D3D12 on USA 2.00 and Europe 1.01, using disposable profiles

- Fresh Native runs and inventory replays showed the Iksar Ranger and bow in the hub and portrait. The model used a 64-bone rig and joint 42. The Wood Elf retained joint 29. Native portrait pose and framing still differ from Hybrid.
- The 14 Wood Elf Native and 28 Hybrid replay samples (both rigs) matched their respective pre-change frames byte for byte.
- Run `engine/tests/native_scene.py --native-ranger <ISO>` with a built game for the Iksar route. It verifies submission and inventory activity. Pixel visibility was checked separately. The rta_live fixture covers malformed headers, wrong owners, page bounds and preserving nonempty sockets. rta_skill_motions.py checked 539 skill and 330 weapon clips per import. These are data checks, with no claim of live coverage for every skill or rig.
- No Linux runtime, multiplayer, or imported save preview validation in this pass.

#### Inventory presentation parity

Native keeps the original record links while an active local pane is built. The direct path hands presentation to the original renderer for a confirmed transition or a complete linked turntable. Detached records prevent handoff. The snapshot carries this decision. The original pass draws the preview, pedestal, cursor and highlights together. Native skips the replacement pose, highlight reduction and separate composition for that frame. World entities stay alive. The previous display field is invalidated on handoff. This is an explicit compatibility dependency. The earlier independent preview results below describe the substitute path.

Windows D3D12, USA 2.00 and Europe 1.01, disposable hub checkpoints at 8300 and 9300 respectively. Relative to 8400 and 9400, press Select at +20, hold RX at 255 for 90 frames at +200, tap Right at +320, move LX and LY to zero for 11 and 8 frames at +335, press Cross at +510 and +620, then Circle at +750. Each button lasts five frames. The Tarnished Club is removed and restored. With optional effects off, all 14 captures at +100 through +750 in steps of 50 matched each edition's Hybrid output exactly. The first implementation still differed at +50. The transition correction below supersedes that result. Five surrounding world captures matched prior Native per edition. The idle control also matched Hybrid before and after the turn input was omitted. The earlier preview moved on its own clock. The hover trace contained 101 same-size draws, so a separately scaled duplicate was not established.

The transition starts before either panel is ready. On both discs the accepted pane and the transition flag at pane + 0x4994 precede the active pointer. Select requests background drawing only. The game retains menu authority. During handoff the original feedback pass would otherwise darken a stale display field. Seed its first zero-weight resolve with the freshly rendered field, then use the original blend sequence. On close the flag outlives the pane. Keep the original world draw enabled during the world RGB ramp (descriptor minus 60, 56 and 52 bytes) and drain both display fields. Scope the transition to its world and restore epoch.

Paired Windows D3D12 runs from the same per-edition checkpoints matched all 1,005 field numbers, parities, pane states and display buffer selections. With Select at +20, the mean RGB channel value over the opening backdrop differed from Hybrid by at most 0.20 US and 0.02 EU on a 0â€“255 scale at +24 through +42. The background is from the next available field, so edge pixels need not match. Both reached black at +43. Each subsequent sampled capture through +818 US or +807 EU matched Hybrid exactly, including every closing field from +750. Native resumed its own prior world rendering at +819 US or +808 EU. Hybrid and omitted settings each matched all 155 reference captures per edition. The world is darker in Native both before and after the menu. These measurements cover the captured output, not physical panel presentation.

The Ranger test compares successive opening and closing fields and four panel frames with Hybrid including a right-stick turn. The inventory portion of the effects test checks each of two successive fields against its own reference. These are scripted game captures, not physical input or monitor tests.

#### Stage A â€” Native inventory and character previews (earlier independent path)

The reusable preview inputs in `engine/preview.hpp` carry a joint palette, camera matrix, light and separate playback clock. The Champions adapter selects an ISO-derived neutral idle for a single inventory portrait. The clock advances at 30 clip samples per second independently of the active gameplay action. A missing or incompatible idle falls back to the existing actor sampler. Preview meshes and their rigid children use the same view-space light and skip world lighting and motion tracking. Character creation retains the original selection actors, scripted transitions and camera, with its own presentation palette and light. Multi-character inventory keeps the previous path.

The character-space framing and neutral stance were tuned against Hybrid captures. Native deliberately uses a fixed portrait view and directional fill, with a preview-only adjustment around the hand for an edge-on borrowed Iksar bow. The authored Wood Elf socket stays unchanged. Hybrid's pedestal, exact shading and animation phase are not reproduced.

Windows D3D12 on USA 2.00 and Europe 1.01 with disposable Iksar and Wood Elf Ranger profiles

- Compared four fresh Native runs covering creation through hub and inspected Hybrid selection references. All four hub captures matched their pre-change Native images. Wood Elf selection reported the same unsupported action samples before and after (22 US, 17 EU). No new unsupported samples or asset misses were observed.
- Replayed inventory entry, short sword and bow unequip routes, and return to gameplay. All 24 sampled Native world frames and 28 Hybrid control frames matched the respective pre-change references byte for byte. Inspected both rigs with bows and after removal. The original Ranger regression checked advancing portrait time before the parity handoff.
- Standalone renderer, native pipeline, live adapter and Python scene tests passed. Imported-save portraits, other rigs, split inventories, online play and Linux runtime remain unverified. The release list includes the header. No setup packages were published.

#### Stage A â€” Selection transitions and equipped imports

The selection carousel and animated scenery exhausted the frameâ€™s joint storage. During the Wood Elf transition the previous capture reached 1,022 of 1,024 joints and skipped two animation samples per affected frame. The model frame now reserves space for five overlapping 64-joint preview rigs alongside the unchanged world budget. Producers and renderer validate against the same storage bounds. The normal authored action sampler now completes the transition. No frozen pose, previous outfit or substitute clip is needed.

Windows D3D12 on USA 2.00 and Europe 1.01

- Before the change 22 US frames and 17 EU frames reported unsupported actions. Both runs now reach 1,096 joints with zero unsupported actions. The live regression `engine/tests/native_scene.py --native-selection <ISO>` cycles both ways across all 12 preview rows and checks the 60, 62, 63 and 64 joint rigs, overlap and missing batches.
- Disposable copies of matching Progress generations went through Import Character in the game. The US run switched from an equipped Barbarian Shaman to an Iksar Warrior (four to six outfit parts). The EU profile had a single saved character. The EU run returned from the equipped Iksar Shaman to creation, switched to Wood Elf and reimported the Iksar. Original progress files remained unchanged. First-slot Native captures matched their corresponding pre-change images, including 21 US and 32 EU samples across the import routes.
- The standalone live adapter fixture also fills both budgets and rejects out-of-range palette reads. Linux, multiple distinct EU save slots, multiplayer inventory and all outfit combinations remain unverified.

### Local inventory ownership (Phases 29â€“36)

Champions uses one shared inventory turntable. The adapter reads the accepted pane owner (USA 2.00 `0x4f4074`, Europe 1.01 `0x4f5974`) separately from the pause owner and physical controller. It checks party size and the live roster for diagnostics. The following camera and clock details apply to the independent fallback path. The portrait camera is rebuilt in character space for that pose. On close the full world roster returns. Ambiguous multi-player requests retain the previous world-pose fallback. The reusable preview code receives no disc addresses or seat rules.

On Windows D3D12, P1 Iksar and P2 Vah Shir opened and closed inventories, switched owners and changed P2 equipment on both imports. Hybrid and Native both granted simultaneous Select to P1, with a second request during P1 inventory leaving the owner unchanged. Native retains its own framing, lighting and idle. Single-player opening, idle and return captures matched the prior Native build on each disc.

Run `engine/tests/native_scene.py --native-inventory <ISO>` after building. The headless host accepts `--press 140:p2:select:5` for scripted pads 1â€“4. The test creates temporary characters and checks owner/model sequence, single portrait submission and both actors returning. Visual equipment and simultaneous-input comparisons were separate game runs. Fixtures cover invalid owners, four slots and separate clocks for matching models.

#### Reassignment and party changes

On Windows D3D12, use two Iksars with different kits (Ranger and Shaman). In pause â†’ Options â†’ Controls â†’ Assign controllers, assign the second pad first. Open and close each inventory, drop P2 from their pause menu, check the remaining Ranger, then import another Iksar from P1's pause menu. Open the reoccupied P2 inventory and switch back to P1. Expect one panel, the Ranger's bow kit only on P1 and the imported loadout on P2. Native portrait traces should follow slots 0, 1, 0, 1, 0. Test with isolated Progress copies and a disposable card.

The combined route passed on USA 2.00 and Europe 1.01 in both Native and Hybrid with scripted SDL virtual controllers, using a disposable two-player checkpoint and copied Progress. USA imported an Iksar Warrior, EU an Iksar Shaman. The cancellation check below passed on EU in both modes. Physical controllers, Linux and larger parties remain untested.

The EU pause flow confirms a pending seat change before entering Load Game. The adapter now prepares the party reload on return from the load initializer (0x18D850), clearing the pending request on No at 0x18D7F0. The previous 0x18E19C hook followed the save initializer. Check cancellation by declining P2 drop-out, choosing Load Game from the same pause menu and accepting the load warning. The ordinary browser must open with two members and no party reload. USA retains its existing flow.

#### Shared scene submission (Phases 29â€“30)

`engine/scene.hpp` owns a small transform hierarchy. A handle is local to a scene and its generation survives slot recycling and clear. Hiding a draw leaves the entity alive. Despawning a parent removes its subtree. Reparenting preserves the local transform and rejects cycles. Freeze combines column-major local matrices with the world-to-clip camera in submission order. A read-only snapshot retains sealed meshes, material indices, clip transforms and a light value. Producers must leave sealed meshes immutable. The consumer must keep the corresponding material and texture table alive and unchanged through rendering.

The standalone test needs only the `engine/` headers under runtime/include and C++20. It builds original geometry, exercises nested rigid poses and renders the same snapshot after clearing the scene and releasing producer references. The software reference target tests opaque and cutout triangles. It is separate from the game GPU backend.

```sh
c++ -std=c++20 -Iengine/runtime/include engine/tests/scene_submission.cpp -o scene_submission
./scene_submission robot.ppm
```

In Native, the Champions adapter maps observed IDs to scene handles for cached, placed rigid scenery. It submits separately captured placement and camera matrices. CPU projection and resident GPU transforms use the frozen scene. The adapter retains visibility, asset resolution, strip assembly, live lighting and texture bindings. First use and unsupported submissions retain the previous path. Hybrid stays the default. With RTA_ENGINE_STATS=1 the shared-scene counters sample placed draws every 100 frames.

Windows D3D12 scripted boot through appearance to hub compared with each import's pre-change Native captures at 200-frame intervals. USA 2.00 matched 35/42 exactly and Europe 1.01 matched 45/47 exactly. Each remaining capture differed by one level in a single channel of one pixel. USA frame 5700 used 23 fallback draws, then 23 shared draws at 5800. Both final hub samples used 23 shared draws. These checks do not establish identity across map reloads.

#### Background animation reads (Phase 31)

Temporary probes on the Windows simulation thread measured the first imported animation catalog open, validation and filtering at 16.425 ms for USA 2.00 and 16.936 ms for Europe 1.01. Both catalogs contained 3,526 clips in roughly 15 MB of index rows. The 12 successful clip lookups on each route read 544,616 bytes. Their combined lookup, read, validation and restore times were 42.768 ms and 4.330 ms respectively. The largest individual sample took 29.217 ms on USA. These are single observations including CPU work, with uncontrolled filesystem caching. The loading art observer did not issue additional reads in those samples. The probes have been removed.

The shared `engine/read_ahead.hpp` queue has one FIFO worker. The owner enqueues and takes results without waiting for I/O. Cancelling drops queued and completed results, and a generation check discards the in-flight result. Cancellation cannot interrupt an OS read. Shutdown joins the worker. The reader must enforce the requested byte limit before allocating. The simulation owns publication.

In Native mode `ps2/rta_motion_reads.hpp` keeps import lookup and file handles private to the worker. The mounted catalog persists across scenes. There are 16 request slots, at most one obsolete read in flight, 512 KiB per clip and a separate 16-entry ready cache. Scene evaluation takes up to four results per snapshot. A scene change, skipped tick or successful checkpoint restore invalidates pending and cached scene data. The decoder checks the current relocated clip bytes again before using a result. Missing, oversized, failed, busy and cold reads use the existing in-memory decoder. Generated tracks retain their previous path. Hybrid retains synchronous compatibility behavior.

The standalone C++20 test `engine/tests/read_ahead.cpp` advanced 600 simulated ticks while an injected read was blocked. It exercised duplicate requests, saturation, failure, exceptions, oversized results, ordering and same-key reuse across cancellation. Windows headless D3D12 runs confirmed background imports on both Native routes. USA matched 42/42 Native and 9/9 Hybrid images. Europe matched 47/47 Native and 14/14 Hybrid images. Final simulation cycle counts, serialized timing fields and pending events matched. Eight checkpoint replays spanning old and new builds and two additional hub replays with RTA_CONTENT=0 matched the target pictures and cycles.

Remaining synchronous work includes original guest disc transfers, optional loading-art reads outside an observed sector range, boot UI assets and render-side asset misses. Guest transfers require separate timing and completion analysis. Animation decoding and curve restoration still use CPU time on the scene producer. No interactive frame-time or Linux runtime measurement was made.

#### Environmental return and shared Phase 32 sign-off

The opt-in `engine/environmental_return.hpp` processor consumes the stereo send bus produced by `VoiceMixer` and `SpatialScene`. At 48 kHz, submit external voices, render queued clips, then call `process(mix, sends)` once per batch before final PCM clipping. Choose one processor per bus. Never also feed that bus into an authored effect. Continue passing zero sends for natural decay. The mixer owner applies level and feedback changes between batches and resets the processor on scene changes or discontinuities. A new processor starts bypassed.

Four fixed delay lines (1153, 1429, 1699 and 1999 samples) diffuse reflections through a normalized Hadamard feedback matrix. Q15 feedback is capped below 0.9. Parameter ramps take at most 512 samples. The callback has four taps and four delay writes per active stereo frame, independent of the voice count and tail duration. No allocation, I/O, locking or buffer clearing occurs in processing. Reset invalidates history by age, with four cursor resets. A disabled bus leaves the wide dry sum untouched. An incompatible span length rejects the batch before changing state.

Windows asset-free test `engine/tests/environmental_return.cpp` measured 32,020 bytes per processor. A hard-left spatial impulse with no dry signal produced its first echo at frame 1153, then cross-channel reflections. Absolute sample sums over five one-second windows were 953189, 5231, 0, 0, 0 with feedback 28672. Two looping voices ran for 256000 frames. Output matched exactly across 64 versus 17+47 frame processing, including changes in gain and decay, fade to bypass and re-enable. Further assertions covered default bypass, a 512-frame constant-input fade, extreme accumulator saturation, rejected spans and teardown without stale echoes. Device deadlines remain unmeasured.

Windows regression used the existing unmodified game executables and the disposable menu route described under voice allocation. USA 2.00 covered 3002816 stereo frames and EU 1.01 covered 4566560. Each edition had 12 Native starts, zero rejects, and zero shared starts in forced voice fallback or Hybrid. Native matched forced fallback byte for byte. Hybrid differed from Native and matched its own repeat recordings. All six modes reproduced their own WAVs with chip logging enabled. No new effect ran in the game. The adapter retains a single SPU2 return because the authored effects share a bus and no isolated replacement was verified.

**Shared Phase 32 capability accepted.** The reusable layer covers bounded prepared audio and music, voice mixing, spatial sends and returns, dialogue scheduling and media timing. Native conversion and movie playback are demonstrated through the disc adapters. The existing music, spatial, voice, dialogue and clock fixtures passed again on Windows. No additional shared capability is required by this checkpoint. Remaining Champions work includes positional and localized voice mapping, original effect matching, scripted movie handoff and gradual driver, SPU2 and IPU retirement. Separate platform checks include Linux/Steam Deck execution and actual display and speaker timing. Phase 33 begins with direct native controller input.

#### Shared movie clock (Phase 32)

`engine/media_clock.hpp` uses the presentation timebase in nanoseconds. The presentation owner supplies monotonic host time, sample positions, and ordered video intervals [PTS, end). A picture is eligible once, inside its interval. Hold the previous picture across a gap, skip expired intervals, and reject frames and audio reports from prior seek generations. Pause freezes the media timeline. Absolute rational timestamps avoid accumulated rounding drift. The clock follows progress of the supplied audio cursor with a correction limited to 25% of each poll interval and 4 ms per poll. It free-runs after 100 ms without progress and slews back on recovery. It never writes simulation timing.

The standalone SDL disc player uses the original bounded stereo VAG stream. At the start of each callback it publishes the previous buffer's end through an atomic cursor. This approximates consumption at the SDL boundary. It cannot measure the speaker. The host converts MPEG picture indices using the declared rate, retains the decoder's borrowed picture until presentation or expiry, and polls events between pulls. With no audio device it runs on host time. It holds the final image through the longer audio tail with a bounded drain wait. The player still requires both disc assets. The shared seek and pause controls are exercised by the fixture. No interactive seek, decoder repositioning or new game controls were added.

The asset-free Windows C++20 test `engine/tests/media_clock.cpp` fed generated PCM through StereoWindows and used variable 17â€“50 ms frame durations, irregular polls and a 173 ms video stall. It presented 300 eligible frames, expired four and measured a maximum 7 ms difference from the synthetic audio cursor in that sequence. It also checked pause, forward and backward seeks, stale generations, missing audio, regressing host time and convergence from both sides after discontinuities. Hardware latency remains unmeasured.


Windows USA 2.00 and EU 1.01 each decoded all 350 changing pictures at 640Ã—448, 30000/1001 Hz and 654472 stereo frames. In the final SDL dummy run each submitted 348 pictures, skipped two expired pictures and reached the full audio cursor in a 14.22 s process run. With the audio driver deliberately unavailable each submitted 348, expired two and reported a zero cursor. Skip counts depend on host timing.

Separate scripted game entry checks used disposable profiles with Native and Hybrid. USA full intro (serials 510â€“1044) and Start skip (510â€“801) had 16 and seven distinct sampled nonblank movie pictures respectively, matching Hybrid. EU displayed static logos with no IPU output at this trigger despite having the disc asset. All 294 sampled images and six WAVs matched their respective pre-change hashes. Native and Hybrid PCM matched for each route. These runs exercise original game scheduling and fallback. The independent clock runs in the standalone player only. Replacing scripted playback requires verified cue, skip and audio handoff parity. Physical display, speaker sync and Linux/Steam Deck playback remain unverified.

#### Dialogue scheduling (Phase 32, standalone)

`engine/dialogue.hpp` supplies a fixed-capacity, single-speaker lane. Each lane borrows a dedicated StereoWindows cache and shares VoiceMixer slots. A single owner schedules commands and pumps the worker between mix batches. The adapter selects immutable source IDs, mono channel, priority, routing, start and length at the output sample rate. The engine orders cues by absolute start time, rejects overlaps and late requests and reserves a terminal event for each accepted cue. Interrupt at a batch boundary before scheduling a replacement. Render adds to existing buses. Only missing intervals are delegated to the adapter, which must have a nonblocking fallback ready or leave the interval silent. Time advances through fallback.

Pause freezes the sample clock. Checkpoints are in-memory snapshots for the same lane and scene. They include pending events and paused state, with no PCM, worker references or mixer IDs. Restore invalidates outstanding reads and old tokens, retags saved events and reacquires a voice on demand. Dispatchers must compare the event token epoch to generation() before acting on an already-polled event. Scene cancellation discards all events and cues, releases the lane voice and invalidates old checkpoints. Unrelated mixer voices survive.

The asset-free Windows C++20 fixture engine/tests/dialogue.cpp passed 25 consecutive runs. It checked absolute starts submitted out of order, clean joins, exact-once terminal events, interruption, pause, restore, stale tokens, a blocked worker, full mixer, teardown and a 12-frame clip where only frames 5 through 7 needed fallback. The existing music, voice and spatial fixture also passed. The Linux workflow includes the new test but was not executed here.

No verified Champions spoken-line ID, localized source range or sample timing is mapped. Dialogue choices in the room protocol and the music bank name do not establish that mapping. No game hook or save format was changed. Live dialogue audio, subtitles, script completion, Native/Hybrid parity, both editions and Linux playback remain unverified for this feature. The subsequent media clock milestone is described above.

#### Spatial voice routing (Phase 32)

The reusable `engine/spatial_audio.hpp` layer binds existing VoiceMixer IDs to a listener and explicitly placed emitters. The adapter supplies world units, listener position and right axis, source position, near and far distances, gain, direct enable, environmental send and the authored bypass route. At or inside the near distance, gain is constant. Between near and far it decreases linearly to silence. Stereo balance is the normalized projection onto the listener's right axis. Coincident sources are centered. Send level scales the attenuated, panned signal independently of direct enable. Unity preserves previous mixer sends. This is stereo routing, with no automatic room simulation, occlusion or HRTF.

Apply updates between batches. A disabled listener or invalid geometry restores the supplied authored route. Unbound music and UI keep their own mix. Changing scenes releases only the scene's bound voice generations. Late scene updates and stale handles cannot steer or stop replacement voices.

The Windows asset-free music fixture checked generated impulses and a repeating clip, movement across the listener, listener rotation and translation, near and far limits, very distant and invalid coordinates, wet-only output, bypass, disabled spatialization, stale scene updates and voice reuse. The real Champions effect currently mapped into the pool is a menu sample with channel gains. No verified world emitter, listener transform or authored attenuation parameters are associated with it. The adapter leaves it unbound. No in-game spatial setting or positional effect is enabled by this milestone.

Regression only. On the Windows headless menu route below, Native, RTA_NATIVE_VOICES=0 fallback and default Hybrid matched the pre-change WAV and final cycle count for their respective mode. Each US comparison covered 3,002,816 stereo frames and each EU comparison 4,566,560. This does not verify a live positional cue, device output or Linux. The next shared audio requirement is sample-timed dialogue playback with interruption, completion and scene cancellation.

#### Shared voice allocation and mixing (Phase 32)

`engine/voice_mixer.hpp` is single-owner and fixed-capacity. Apply voice commands between batches. The mixer accepts borrowed mono clips via CueSource and external PCM batches from existing providers. Clip storage must outlive playback. The first free slot wins. When full, a strictly higher priority can replace the oldest voice of the lowest priority. Otherwise allocation fails without disturbing playback. Generation numbers survive teardown, and stale commands are rejected. Gain and linear pan use signed Q15 coefficients. Direct and effects sends have independent channel masks. Mix into zeroed 32-bit stereo buses and saturate once at the output. The engine render and submission paths use fixed storage with no locks, reads from disk or worker waits.

The Native adapter uses eight external slots for one recurring menu and creation effect only. It verifies the observed sound RAM start 0xC3540 and the 6,384-byte fingerprint 0x4964cb1e at key-on. The original driver retains cue selection, timing, pitch, ADPCM, envelope, release, reverb and final mixing. Fixed-gain batches route through exactly one mixer. Sweeps, noise, other samples, unbound voices after restore and rejected submissions retain original routing. A key-on replaces the prior binding and a stopped voice releases its slot. RTA_NATIVE_VOICES=0 forces the original voice path. Default Hybrid bypasses the bridge.

The standalone Windows music fixture checked three simultaneous voices, strict priority and oldest reuse, generation checks, pause and resume, automatic stop, gain, pan, routing, positive and negative clipping, stale submissions, undersized buffers and teardown. These test dialogue-style routing with synthetic samples. They do not migrate live dialogue.

Windows headless D3D12 ps2run.exe runs used three threads, disposable cards and profiles, Start at 300 and Cross every 100 ticks from 600 to 2000 (+1000 for Europe Cross inputs). RTA_MUSIC_LOG=1 and PS2_DUMP_AUDIO recorded routing and the pre-device WAV. Overlap counts unique output sample positions with nonzero routed contributions from both the selected effect and the stereo music lanes before final mixing.

| Disc | Stop tick | Stereo frames | Starts / rejects | Shared batches | Music overlap |
| --- | ---: | ---: | ---: | ---: | ---: |
| USA 2.00 | 3800 | 3,002,816 | 12 / 0 | 12,966 | 275,459 |
| Europe 1.01 | 4800 | 4,566,560 | 12 / 0 | 14,620 | 284,605 |

All six WAVs and final guest cycles matched their respective pre-change controls. Forced fallback and default Hybrid had zero shared effect starts. The sample comparisons verify the tested routes without audible, hardware latency or Linux runtime testing. General effect scheduling, dialogue, spatial and environmental audio, remaining SPU2 services and movie synchronization are still open.

#### Bounded background audio (Phase 32)

This supersedes whole-track residency for the two verified cues below. The Champions adapter still looks up disc entries and supplies the VAG layout, offsets, fingerprints, and source selection. A private ISO file on the existing ReadAhead worker scans each enabled cue once, validating it and recording predictor history at four-sector boundaries. The scan uses one window as scratch and never retains a whole recording. It costs an initial pass through both sources and then rereads requested windows. Index capacity is fixed at 353 windows per source. Unsupported layouts, missing files, failed reads, and cold windows use the original decoder. There is no new disc access in the simulation or device callback for these prepared sources. The original driver's transfers and synchronous fallback block decode remain.

The reusable `engine/audio_windows.hpp` stores stereo PCM with decoder-supplied metadata. An owner requests windows, publishes complete FIFO results between batches and reads them through CueSource. The existing two-block Stream clock remains authoritative for sampling. No borrowed view survives publication. Cancelling a seek or restoring a checkpoint clears ready entries and invalidates queued and in-flight results by generation. An OS read already in progress may finish. The adapter reacquires playback only at a verified live anchor. It keeps the start of each cue warm and requests current and next windows. A miss leaves the destination untouched for fallback.

**Memory accounting.** Each Windows game window contains 7,168 stereo frames, encoded reference blocks, predictor history and a valid-frame count. It occupies 36,888 bytes. Six published slots occupy 221,328 bytes. The conservative payload bound of 516,432 bytes includes six charged queue slots, the published cache, worker scratch and a result in publication. The two fixed adapter index structures total 76,864 bytes. These are payload and index sizes. They exclude thread stacks, stream buffers, allocator overhead, queue bookkeeping and the legacy runtime. The prior two-cue version retained about 20 MiB of PCM and encoded references.

The asset-free Windows C++ test used three slots of 32 stereo frames. Both 256 and 65,536 generated frames peaked at 432 ready bytes with a 1,152-byte payload bound. The decoder asserted off-owner execution. A gated first read remained blocked through 600 empty polls. The test checked saturation, same-key seek with an obsolete read outstanding, FIFO transition samples, invalid and throwing sources, cancellation, restore and eviction. The Linux workflow builds this test with pthread support.

Windows D3D12 checks used the scripted ps2run.exe route below with disposable profiles and PS2_DUMP_AUDIO. RTA_MUSIC_LOG=1 reports the high water mark of ready slots and the computed payload bound at dump close. Both full routes reached 221,328 ready bytes. The two streams switched once per lane on each disc. USA consumed 68,799 menu and 34,858 hub blocks per lane. Europe consumed 92,734 and 42,808. The legacy path still handled unrecognized blocks and cold starts.

| Edition | Full Native frames | Full Hybrid frames | Pre-transition restore frames | Hub restore frames |
| --- | ---: | ---: | ---: | ---: |
| USA | 6,690,528 | 6,690,528 | 2,726,752 | 52,064 |
| Europe | 8,987,360 | 8,987,360 | 3,268,800 | 62,400 |

Full Native playback matched the original decoder control and Hybrid matched its own pre-change control. Restored Native and forced hub fallback matched preparation-disabled playback from the same early checkpoint. Late hub restores matched the original PCM suffix. Each comparison includes exact stereo PCM and final guest cycle count. This checks application output before device mixing. Listening, hardware latency and Linux execution were not tested. The earlier checkpoint versus uninterrupted difference is outside this comparison.

#### Earlier two-source proof (Phase 32)

The hub cue uses the same PreparedStereo and CueSource implementation as the menu cue. The Champions adapter loads 884 sectors at relative sector 2162 of BG/DATA/HUB.VAT or HUB.PAT (fingerprint 0x3fd6019b on both discs). This brings the two encoded references and their PCM to about 20 MiB total. Both are read before simulation. The shared queue can commit an externally timed transition at a validated sample offset. A failed commit leaves the old cursor and pending cue intact. Champions selects the source per lane using the live block and predictor history. A miss stops that lane's prepared source and decodes the live block once. A restore invalidates both cursors. No crossfade, guessed track duration or second audio bus was added.

Windows D3D12 scripted ps2run.exe hub routes used three threads, disposable profiles and cards, and native_scene.capture's hub inputs with three additional five-tick left presses spaced 20 ticks apart from 1550 USA or 1950 Europe. RTA_VISUAL=65552 selected Native. Hybrid used the unset default. RTA_MUSIC_LOG=1 with PS2_DUMP_AUDIO reports prepared block counts at exit. The change counter counts switches between distinct verified sources, including those separated by fallback blocks.

| Disc | Stop tick | Stereo frames | Menu / hub blocks per lane | Changes per lane | Native final cycles |
| --- | ---: | ---: | ---: | ---: | ---: |
| USA 2.00 | 8405 | 6,690,528 | 68,799 / 34,858 | 1 | 41,354,584,286 |
| Europe 1.01 | 9405 | 8,987,360 | 92,734 / 42,808 | 1 | 55,473,013,714 |

Both continuous Native mixes and cycle counts matched the pre-change original decoder control (RTA_PREPARED_MUSIC=0). Default Hybrid matched its own pre-change mix and cycles with neither prepared source active. Restoring the pre-change hub checkpoints at ticks 8340 / 9340 reproduced the last 52,064 / 62,400 stereo frames exactly without menu playback.

Earlier checkpoints at 5000 / 6000 replayed the switch. Both the prepared replay and the hub-disabled replay (RTA_HUB_MUSIC=0) matched the same checkpoint with all preparation disabled, including all 2,726,752 / 3,268,800 stereo frames and final cycles. Those earlier restores differed from uninterrupted play even with preparation off (USA +106 cycles, Europe âˆ’114 cycles and differing audio samples on both). The cause remains unresolved. Do not infer general checkpoint determinism.

The standalone test checks an externally committed change across two generated stereo sources, a bad offset, cancellation and pending-state restore. Audio comparisons are pre-device PCM, with no listening or Linux hardware check. Original driver transfers, cue selection, envelopes and routing remain. Next shared capability to pursue is bounded background decoding with sample-timed publication and cancellation so whole cues need not stay resident.

#### Earlier independent preparation of one music cue (Phase 32)

Native startup now reads one stereo cue directly from the mounted disc before simulation. The Champions adapter in `ps2/rta_music.hpp` recognizes 1,412 sectors starting at relative sector 39,463 of BG/DATA/MOUTH.VAT (USA) or 112,987 of BG/DATA/MOUTH.PAT (Europe). Both tested regions have identical bytes. A size check and FNV-1a fingerprint limit support to the observed layout. This is a compatibility check, not an authenticity check. Only this cue is prepared. Its local memory cost is about 12.4 MiB including the encoded reference and decoded PCM. Startup does an extra synchronous read and decode. No extra installed cache or ISO changes.

The shared `engine/music.hpp` prepares at most 16 MiB of stereo PCM and publishes both lanes together. It owns the sample cursor, seek, queued replacement, repeat, cancellation and stop behavior. The producer must keep the prepared storage alive and unchanged until players release it. In the game the driver still chooses the music and controls cue changes and loops. The adapter acquires the cursor on a matching second block of a stereo page, checking the original predictor history. Each subsequent block must match the source payload and predictor state. The driver rewrites loop flags, so those remain authoritative in the adapter. A match supplies the player's prepared PCM in place of decoding the live block. The same voice, envelopes, gain and effects are used once. A mismatch immediately uses the existing decoder. A checkpoint restore cancels the cursor and reacquires from saved game state. The original compressed transfers still run for synchronization and fallback.

The generated C++ test covers failure of the second lane, size limits, pending cue replacement and cancellation, exact boundary samples with no gap or overlap, seek, stop and restoring a pending transition. Windows checks used disposable headless ps2run.exe profiles, D3D12, and the input route documented below. With PS2_DUMP_AUDIO and RTA_MUSIC_LOG=1, [prepared] reports per-lane totals. RTA_PREPARED_MUSIC=0 disables preparation for comparison. Hybrid remains the default.

| Edition | Menu stop | Prepared blocks per lane | Resume through restart | Prepared blocks per lane after restore | Hub stop |
| --- | ---: | ---: | ---: | ---: | ---: |
| USA 2.00 | 3800 | 40,238 | 3600â€“8300 | 67,084 | 8405 |
| Europe 1.01 | 4800 | 41,958 | 4600â€“8600 | 68,444 | 9405 |

On each disc the Native and default Hybrid menu runs matched their respective pre-change WAVs and final cycles. Disabling preparation matched the Native baseline with zero prepared blocks. Restoring a pre-change checkpoint reproduced the precise remaining 200 ticks of audio. Longer runs from those checkpoints matched preparation-disabled playback through a driver restart of the same cue. Both lanes acquired mid-track and reacquired at the first page, with 60 legacy refills per lane over each longer run. The prepared reader follows the driver's restart. It does not impose a loop length.

A separate native_scene hub route exercised a switch away from the supported cue. In the checkpoints at 8340 and 9340, the first pair of live ring pages matched HUB.VAT at byte 5,513,216 and HUB.PAT at byte 5,761,024 respectively, excluding rewritten VAG flag bytes. These assets remain unprepared. Both complete routes matched the preparation-disabled WAV and final cycle count. These checks cover the pre-device mix, not listening, physical sync, Linux execution or arbitrary cues. A second independently prepared song and removal of the legacy transfers are still outstanding.

#### Native music playback (Phase 32, first stereo route)

The engine/music.hpp player takes a caller-owned two-block window and a fractional source clock per lane. It consumes ready PCM and refills from a bounded reader. CueSource supplies resident clips with repeat and queued end-of-cue transitions. The Windows standalone engine/tests/music.cpp test used generated samples and non-aligned refill boundaries to check fractional playback, repeat, transition, drain, pause, invalid rate rejection and restore. The Linux workflow includes this test.

In the Windows menu and creation route, the original driver selects the stream and updates alternating stereo pages. The adapter in iop/spu2.cpp recognizes core 1 lanes 22/23, start 0x3808, pitch 0x7fe, verified page ranges, channel gains and steady sustain. Only Native takes the shared playback branch. It borrows the serialized PCM window and clock, with no second mixer input or separate restore state. Refills decode a single resident VAG block and advance the original address and IRQ bookkeeping. The 32-frame batch crosses at most one block per lane. This adds no file reads, locks, worker waits or SDL callback work. Hybrid, other voices and unsupported layouts use the existing renderer. Driver page wraps do not establish full-song loop coverage.

Windows D3D12 ps2run.exe runs used disposable profiles and cards, three threads, Start at 300 and Cross every 100 ticks from 600 through 2000 (Cross delayed 1000 ticks on Europe). Compare RTA_VISUAL=65552 and the unset Hybrid default separately to their respective pre-change builds. PS2_DUMP_AUDIO writes the pre-device stereo mix. RTA_MUSIC_LOG=1 adds per-lane totals at dump close.

| Import | Stop tick | Stereo frames | Native nonzero lane samples L / R | Native page wraps L / R | Restored stereo frames |
| --- | ---: | ---: | ---: | ---: | ---: |
| USA 2.00 | 3800 | 3,002,816 | 2,252,790 / 2,253,022 | 832 / 833 | 160,160 |
| Europe 1.01 | 4800 | 4,566,560 | 2,349,182 / 2,349,500 | 1268 / 1269 | 192,000 |

All four WAV files matched their baselines byte for byte and final guest cycle counts matched per configuration. Both Hybrid runs recorded zero shared frames. Native resumed pre-change checkpoints 200 ticks before the end and reproduced the exact PCM suffix. These were scripted headless game runs. No speaker, device latency or Linux runtime checks. Track names, full-song transitions and the standalone queue's use with live disc cues remain unverified. The game still supplies track scheduling, disc reads, compressed ring updates, envelopes, routing and effects. The cue preparation milestone above covers the first source mapping and transition.

#### Windows windowed pacing (Phase 31)

The shared scheduling milestone passes on the tested Windows route. This is a check of application cadence and deterministic simulation. Physical scanout, compositor drops, input latency, sustained play, interactive restores and Linux/Deck pacing remain unmeasured.

Both Windows ps2run.exe builds ran with --window, --load-state, --no-record, isolated save, card and quick-state paths, three threads, D3D12 and a 1280Ã—720 client on a Ryzen 7 9800X3D and RX 7900 XT. SDL reported 7680Ã—2160 at 120 Hz. WebGPU selected Mailbox with default frame latency in every run. FIFO and Immediate were offered but untested. No capture or synchronous playback. Hybrid used RTA_VISUAL=16 and Native 65552. RTA_RENDER_HZ was 0 or 120 as indicated.

For each mode and edition, replay the hub from tick 8340 (USA) or 9340 (Europe) for 520 ticks. Alternate left stick X between 0 and 255 for eight 50-tick segments starting at offset 100. Use RTA_PACING_TRACE=1 for steady-clock nanoseconds at update entry and on return from wgpuSurfacePresent (last field 1 means success). PS2_PRESENT_LOG=1 supplies window waits. PS2_TRACK recorded the actor's XYZ changes. Logging adds overhead. Pool intervals within the inclusive time bounds of updates +100 through +500 from two runs, without bridging runs. Hz is interval count over summed time. Tails use nearest rank. Hitches count gaps over 33â…“ ms.

| Edition / mode | Update Hz | Update p50 / p99 ms | Present returns/s | Return intervals | Return p50 / p95 / p99 / max ms | Hitches |
| --- | ---: | ---: | ---: | ---: | --- | ---: |
| USA Hybrid | 51.70 | 17.60 / 37.67 | 51.75 | 799 | 18.61 / 31.14 / 37.48 / 57.36 | 27 |
| USA Native | 59.97 | 16.68 / 19.04 | 59.96 | 798 | 16.73 / 20.24 / 22.13 / 25.06 | 0 |
| USA Native 120 | 59.98 | 16.67 / 17.27 | 119.36 | 1589 | 8.22 / 13.40 / 15.47 / 23.51 | 0 |
| Europe Hybrid | 49.27 | 20.20 / 27.66 | 49.38 | 800 | 20.00 / 30.05 / 38.17 / 44.50 | 16 |
| Europe Native | 50.06 | 19.98 / 20.80 | 50.06 | 798 | 19.98 / 22.38 / 24.42 / 30.68 | 0 |
| Europe Native 120 | 50.07 | 19.97 / 20.49 | 119.42 | 1906 | 8.32 / 12.44 / 15.05 / 20.57 | 0 |

Each edition matched all 520 tick/cycle pairs and the full position change sequence across its six runs. Final cycles were 43,593,236,702 for USA and 58,156,712,914 for Europe. All present calls reported success. Each 120 Hz pair still had ten gaps over 16â…” ms. Mailbox can discard intermediate pictures.

Hybrid fell behind in wall time. In USA Hybrid the median interior one-second log sample showed 997â€“998 ms of window rendering and 12.28â€“13.64 ms per tick waiting for the window across repeats. Native reported zero median window wait. This points to Hybrid rendering pressure. The runs did not isolate a specific driver or shader cost or reproduce a shared deadline defect. Hybrid remains the default and fallback.

#### Independent presentation deadlines (Phase 31)

The optional Native window path uses `engine/presentation.hpp`. A monotonic clock maintains display deadlines across simulation updates. Snapshot arrival and idle polling both consume the same deadlines. A late poll skips missed display slots. If the producer stops updating, the clock settles on the current picture. Set `RTA_RENDER_HZ` above 60 up to 240 to opt in. Default latency, synchronous playback, frame captures and Hybrid keep their existing behavior.

The presentation history matches unique geometry ranges in two consecutive, sealed render frames. Projected positions already contain camera transforms and supported evaluated poses, so interpolation uses homogeneous clip coordinates and avoids a second skinning pass. The previous snapshot contributes positions only. UI, lighting, materials and ordering come from the current snapshot. A restore increments an epoch on the producer and carries it with the queued scene. Changes to the epoch, area, tick continuity or viewport invalidate the pair. Missing, ambiguous or discontinuous geometry uses the current sample. This method adds up to a tick of visual delay and does not interpolate skeletal rotations or change collision, input or simulation state.

The standalone scheduler test ran 50 and 60000/1001 Hz simulation alongside 90, 120, 144 and 240 Hz display grids over complete fractional periods. Deadline counts and simulation cycle totals matched. The isolated Windows D3D12 GPU fixture checked actual pixel positions of the moving camera, posed actor and attached gear at synthetic fractions 0.666, 0.500, 0.416 and 0.250. It checked foreground isolation, both endpoint images and rejection of scene and checkpoint discontinuities.

Scripted Windows runs through the normal headless game entry point matched the previous captures and final cycle totals. USA 2.00 matched 42 Native and 9 Hybrid images. Europe 1.01 matched 47 Native and 14 Hybrid images. Serialized timing fields and pending events matched. Four pre-change checkpoints replayed to their original target images and cycle counts. Capture mode deliberately bypasses intermediate presentation. At that stage interactive pacing, in-window restore, physical display latency and Linux hardware were unverified. See the windowed pacing check above. The animation read milestone above covers one producer-side resource path.

#### Native simulation deadlines (Phase 31)

The reusable scheduler in `engine/timing.hpp` selects a fixed-step deadline against other timed work. It consumes the deadline before calling the update, including during nested polling. The caller supplies the clock frequency, rational tick rate and insertion order. The standalone test runs 50, 60000/1001 and 72 Hz simulation against 30, 60, 120, 144 and 240 Hz synthetic display schedules. It checks exact totals, ties, restore, late polling and rate changes.

In Native mode with the game snapshot adapter registered, the runtime includes this deadline in idle and CPU budget selection. The simulation step updates the frame and delivers guest notifications in the original order. It anchors the next step at the completed cycle to preserve instruction overshoot. The version 12 state adapter writes the pending deadline at its original position in the event list and extracts it on Native load. Hybrid retains guest VBlank dispatch. Set RTA_TIMING_STATS=1 to log Native deadlines at tick one and every hundred ticks.

Windows scripted checks used isolated profiles and each import's pre-change captures. USA 2.00 matched 42/42 Native frames through tick 8405 and 9/9 Hybrid through tick 1805. Europe 1.01 matched 47/47 Native through tick 9405 and 14/14 Hybrid through tick 2805. Final cycle counts and serialized clock and event fields were identical in each pair. Whole state files differed. Pre-change and new checkpoints resumed to the same target image and final cycle in all eight runs, using the default setting for Hybrid replays. No interactive pacing, multiplayer or Linux runtime measurements were made.

#### Hub material parity â€” translucent panel seams

Windows D3D12 ps2run.exe replayed each edition's own disposable Hybrid hub checkpoint (native_scene.py creation route, 8300 US or 9300 EU). Keep the camera untouched, set RTA_VISUAL to 0 or 65536 and compare PS2_SCALE 1 and 3 separately. USA uses 8330:ly:255:110 and 8330:lx:84:110 through frame 8510. Europe uses 9330:ly:178:135, 9330:lx:0:135, 9465:ly:255:134 and 9465:lx:185:134 through 9720.

Firiona was visible in both renderers. Temporary traces at 8500 and 9700 showed the same 1023Ã—304 body sheet (176718 zero, 134180 intermediate and 94 full alpha texels), opaque surface with depth writes and no cutout, 40/40 parts and 806/806 batches across the scene. No character rule changed. The translucent black prompt fill extended one logical row into its lower border after field reconstruction. Both used 64/128 alpha. The Champions widget adapter now clips that last row only when contiguous matching borders cover the full fill width at both seams. Other materials retain their previous path.

At 3Ã—, 1419 US and 1105 EU pixels changed in the talk prompt at those frames. All differences were on the seam. The portal message in the European approach also benefited. At 1Ã— each seam changed only one row. All 12 sampled 3Ã— Hybrid frames matched before and after, and omitted settings matched explicit defaults. WAVs and final cycle counts matched each mode's own control. native_pipeline covers both field phases and incomplete borders. The production GPU standalone test supplies the cutout control. This does not verify every actor or effects-enabled scene.

#### Shared production GPU submission (Phase 30)

The standalone target and the Native game path compile the same WebGPU pipelines, WGSL programs, upload mirrors, instance planner, lighting buffer layout, reverse depth test, blending, post-processing and output pass. The library is header-only under `engine/runtime/include/engine/`. The host supplies a WebGPU device, queue and destination storage buffer. Keep one residency cache paired with each device and release renderer resources before the host device.

`submission.hpp` converts a frozen scene and a material table into an owned `Prepared` packet. Texture views need to live only through compilation. The packet copies the pixels and projected vertices and retains references for GPU skinning. Plan immediately before drawing. The resulting `Batch` borrows the packet through submission. In Champions, the existing scene adapter prepares that same low-level batch from the game frame, including interpolated vertices and pre-sorted transparent edges. It provides the pose coordinate conversion, lighting probes, alpha interpretation, texture addressing, optional status overlay shader and compatibility compositing choice. The standalone scene uses the general snapshot compiler. The game does not yet use that compiler for the entire world.

| Pass | Reverse depth | Composition |
| --- | --- | --- |
| Backdrop | Always, no write | Source alpha |
| Opaque and cutout | Greater or equal, write | Replace, masked samples below 0.49 discarded by default |
| Translucent | Greater or equal, no write | Source alpha in producer order |
| Glow | Greater or equal, no write | Source alpha plus destination |
| Foreground | Always, no write | Source alpha after world filtering |

The caller orders transparent geometry. Opaque instances can batch by mesh. The light map and environment samples come from the producer. The shader evaluates visibility and reflections from those samples. The shared vertex color multiplier uses 128 for unity. The atlas format retains flags for the existing field layout, coverage edge and font filters.

Build with C++20 and the wgpu-native v29 SDK. On Windows the tested toolchain is LLVM-MinGW and Ninja with the project tool environment active. The target can also be copied out with only the engine headers and the SDK. Set `ENGINE_INCLUDE` to the parent of the copied engine headers and `WGPU_ROOT` to the SDK directory if needed.

```sh
cmake -S engine/tests/standalone -B engine/build/standalone -G Ninja
cmake --build engine/build/standalone
ctest --test-dir engine/build/standalone -V
```

Windows D3D12 verification used an isolated Release build with synthetic geometry, a supplied depth map and no disc, game headers or console runtime. Pixel probes checked occlusion, alpha holes, ordered blends, additive depth rejection and the foreground. The fixture moved a camera and point light, changed two evaluated poses, detached equipment, replaced a texture and reproduced the original image after producer cleanup and residency reset. It also checked missing texture rejection and final mesh release.

| Scripted Windows check | USA 2.00 | Europe 1.01 |
| --- | ---: | ---: |
| Exact Native matches against own prior build | 42/42 | 47/47 |
| Exact Hybrid matches against own prior build | 41/41 | 46/46 |
| Hub pixels changed by bloom | 27,447 | 25,069 |
| Hub pixels changed by dynamic lighting | 279,072 | 253,928 |
| Hub pixels changed by shadows | 160,267 | 149,668 |
| Hub pixels changed by reflections | 2,135 | 1,882 |

The headless game entry point ran from boot through creation into the hub with disposable profiles. The four effect comparisons replayed the hub at frame 8400 or 9400 with one flag changed. Resetting flags reproduced the original image. The hub reported zero point sources, so moving point light coverage comes from the fixture. With the setting omitted the hub replay matched explicit Hybrid on both imports. These checks exclude Linux execution, forced GPU failure, window presentation and title-wide alpha parity.

Next engine-only step within Phase 30 is a shared producer of light-space depth and environment samples from snapshot geometry. Move an occluder in the standalone scene and require the shadow and reflected region to move without supplying a prefilled light map.

#### Animated scene submission (Phases 29â€“30)

The shared scene accepts immutable evaluated poses with up to 64 object-to-clip matrices, matching the resident vertex format. These matrices already include the view and parent transform. The weighted vertex stage and GPU instance consume the same palette. A snapshot owns its pose and records the parent handle even if the live hierarchy is later destroyed. An owner can reconcile its managed children by slot and asset ID. Replacing the asset invalidates the old child. Duplicate slots are rejected. A hidden actor retains its last pose and children when the producer keeps its ID live and omits roster reconciliation.

Champions continues to sample animations, resolve grip sockets, determine visibility, identify actors and choose disc variants. Native uses the shared path for eligible cached skinned pieces and exact rigid grip pairs. Clothing skinned to the body shares the actor palette. A grip with no confirmed pairing, unsupported weights or a cold mesh continues through existing draw preparation. The shared-actors counters sample successful skinned and grip draws and ordinary draws for prepared poses every 100 frames. They do not count every unsupported object.

* The standalone test animates two generated characters, checks blended vertex displacement, hides one owner, replaces the other's gear, recycles slots, clears the scene and replays an old snapshot. The adapter fixture in `rta_live.cpp` checks a synthetic roster with a cold cache, mismatched equipment, hidden owner and replacement identity.
* Windows D3D12 Native scripted startup, selection, appearance and hub matched the preceding scenery build byte-for-byte at 42 USA 2.00 and 47 Europe 1.01 capture points. Both last hub samples recorded 595 skinned draws, 8 grip draws and zero prepared-pose fallbacks. Earlier samples included ordinary draws. This comparison is against each edition's own baseline. Separate Windows Hybrid smoke runs reached the hub on both imports without reporting shared actor or scenery draws.
#### Lifecycle across area changes (Phases 29â€“30)

The enhanced profiles notify the adapter at the successful pool allocation return and the free-list insertion entry. In Native, either boundary invalidates the source identity and its paired effect before the next observation. This also covers a release and allocation in one simulation interval. No allocator return value, guest memory or gameplay decision is changed. The shared scene exposes synchronous spawn, hidden, shown and despawn events containing only local generation-checked handles and their parents. Hiding an owner suppresses its managed children without removing them. Previously frozen frames keep their original contents.

Run `python engine/tests/native_scene.py --native-lifecycle <USA.iso> <Europe.iso>` against built imports. It creates disposable profiles, enters the hub, opens and closes inventory, then exits via the pause menu to repopulate the intro. `RTA_LIFECYCLE=1` enables the diagnostic event stream. Pool indices, adapter IDs and render generations are separate values.

* Windows USA 2.00 and Europe 1.01 both released intro objects, recycled their slots for hub actors and retained actor ID 218 and render generation 123 in slot 3 across inventory. On return to the intro each recorded 13 same-slot, same-model actor replacements. Slots 62â€“64 had sampled render handles on both visits. In slot 62 the ID changed from 97 to 348 and the generation from 2 to 155. These numbers are examples from the scripted runs, never constants in the checks.
* Native pre-change comparisons through the hub and inventory matched exactly at all 45 USA and 50 Europe captures. The return leg is an event check. Same-interval reuse was tested with synthetic inputs. A combat death and respawn was not demonstrated.

#### Transient scene entities (Phases 29â€“30)

The shared scene reconciles a registry of opaque lifetime IDs against separate sorted live and visible lists. Retiring one ID leaves adjacent owners intact. Snapshots keep mesh references even after replacement. They still require the consumer to retain the corresponding material table. Rigid roots can supply a final clip transform for externally evaluated motion. The fixture exercises reuse of a middle slot, visibility changes, stable neighbors and replay after producer references are gone.

The Champions adapter reads the two linked free lists with bounded, aligned slot checks and cycle rejection. The first free slot is not an upper bound on occupied slots. On an invalid list the adapter retains the previous bounded scan where possible. Verified arrow, barrel and fragment layouts use scene handles and cached mesh/material bindings. Fragments use the existing evaluated physics transform. Cold or unresolved bindings remain on existing draw preparation. The game still decides when to spawn, move, hit, break and release objects.

* Both Windows imports rendered 26 distinct Ranger projectile generations per hub run. All 42 USA and 47 Europe Native captures matched their respective baselines. The existing `--native-lifecycle` route also checks repeated projectile use and retirement.
* `python engine/tests/native_scene.py --native-breakables <USA.iso> <Progress>` uses a disposable copy with the recorded Blood1 campaign in the second slot. In the USA replay the intact barrel in slot 49 retired at frame 3133. A fragment occupied the slot at 3314. Its generation changed from 11 to 34 while slots 48 and 50 retained generations 10 and 12. All five replay images matched. The separate 21-capture indoor load comparison matched except for two save menu timestamps. The EU checkpoint was in the hub, so this does not establish EU breakage coverage.
* Next, extend shared lifetime and resource ownership to pickup and drop transitions. Verify a collected or expired drop never inherits the prior occupant's material or geometry while nearby instances remain active. Other projectile families, scripted destruction and unconfirmed asset variants remain outside this validation.

#### Phase checklist and completion criteria

Only the US 2.00 and Europe 1.01 profiles have been exercised here. Do not use these results as an independence percentage. A successful frame only measures that route. Original game logic remains the reference for outcomes and navigation.

| Phase | Implemented and retained | Open work before sign-off |
| --- | --- | --- |
| 29 â€¢ Native data and entities | Scene handles track placed scenery, observed animated actors, managed grip children and verified transient objects independently of draw order. GameSnapshot, ModelFrame and EntitySet carry view, player status, actor poses, children, owner and lifetime. The adapter reads simulation pools. Portable headers have a regression check for direct guest access. | Pool notifications separate observed lifetimes on both imports. Sparse pool coverage includes barrel breakage and projectile recycling. Verify combat actor respawn. Replace heuristic NPC and enemy roles with verified types. Extend coverage to pickups, other projectile and destructible families, lights, effects and cameras. |
| 30 â€¢ Scene and rendering | Cached rigid placements, supported skinned pieces and exact grip pairs use shared immutable scene snapshots. Scene and interface data share a serial-numbered mailbox. Direct scene construction, portable visibility checks, material resolution, attachments, particle expansion, terrain streaming and projection use native code. The direct path suppresses duplicate draws and reports missing batches and packet reads. | Camera sources, action inputs, UI commands and some material bindings come from the game adapter. Prove coverage for scripted scenes, transitions, split ownership and other areas before retiring command generation or fallback paths. |
| 31 â€¢ Loop and timing | Shared fractional 50 and 60000/1001 simulation cycle budgets and presentation deadlines, bounded catch-up, background terrain and Native animation reads, independent presentations and optional clip-space camera and animation interpolation. | Native simulation deadlines now run outside the guest event queue. Guest interrupts and snapshot publication remain at the update safe point. Opt-in Native window presentation now uses independent deadlines. Move other blocking reads off the update path. Vertex interpolation adds up to one tick of visual delay and is not skeletal interpolation. |
| 32 â€¢ Audio and video | Native VAG decoding, bounded worker decoding and shared playback for two stereo cues with driver-timed transitions, bounded shared voice allocation and mixing for one effect, spatial routing, environmental return and dialogue scheduling (fixtures only), live fixed and swept voice mixing and wet/dry stereo routing, SDL output, independent MPEG-2 playback and shared media clock. | The sound driver still schedules music, environmental sounds, dialogue, effects, positional gains and voices. Verify track sync and frame presentation before replacing IPU playback. SPU2 still supplies envelopes, routing controls and effects. |
| 33 â€¢ Input, files and saves | One latched sample per pad transaction, host controller hotplug, Steam Input through virtual pads, keyboard, mouse, native files, asynchronous terrain, durable generation publication, validation and recovery copies. | The game still uses SIO2, CDVD and memory card protocols. Verify real device reconnects and game save round trips on Linux before removing adapters. |
| 34 â€¢ Animation and collision | Native sampling and masked blending, root locks, foot placement, attachments, tail motion, ground, radius and finite segment queries. The disc height grid supplies bounded fallback foot placement when no render triangle is available. Unverified rigs retain authored motion. | The game selects animation states and applies root movement. Verify native state transitions and movement, projectile and environment queries against the game before connecting results to gameplay. Cloth, hair and optional death physics require verified rigs. |
| 35 â€¢ UI | Atomic clipped glyph runs, shared widget and panel layers, portrait isolation, field reconstruction, hover grouping, glyph filtering, HUD safe area and contrast controls. | Original layout data and bitmap fonts remain. Replace screen construction with scalable text and native inventory grids, tooltips, creation, HUD, lobby and save screens. Verify ultrawide anchoring and accessibility with the original controls. |
| 36 â€¢ Runtime audit | See checks below. Retain shared services while Hybrid and game logic use them. | Complete live service tracing, retire callbacks proven unused, measure GPU execution times and memory over longer campaigns, and run the Linux package and cross-device checks. |

#### Windows validation for the scene and service changes

* With isolated progress, Native D3D12 boot-to-hub captures matched the pre-change run byte for byte across nine US and ten European images and both PCM dumps. This comparison covered the scene, clock, input, text and mixer changes before the final foot fallback. The controller test exercised virtual devices and the SIO2 bridge, not physical reconnects.
* WORLD contains an indexed collection of oriented height patches. The US 0x182F28 and European 0x1836F0 queries select the highest matching surface, irrespective of the character's Z. A local comparison used the translated routine with relocated WORLD data, host floor and no preemption. Seven diagonal samples per patch including corners matched on 128,382 patches across 111 levels per edition (898,674 comparisons each). Inclusive patch edges and truncating transform products matter. This is a fixture, not a walkability or projectile test.
* For an isolated hub run, set RTA_HEIGHT_TRACE=1 and capture stderr. Set RTA_HUB_HEIGHT_LOG to that log for the matching rta_terrain test. It rejects empty samples and mismatches. Neither standard boot route called the point query. The radius query (US 0x1834A8, EU 0x183C70) did run. Its trace records X, Y, Z, squared radius in grid units and returned elevation. The same test checks these records against HeightField::support using a ceiling of Z + 12. Both are comparison paths only. RTA_ENGINE_STATS reports player root, mesh support and highest surface separately. Never substitute a highest surface for a walkable floor under an overhang.

The radius replay matched 15,650 US and 14,239 European hub calls. A separate fixture invoked the translated range and support routines on relocated WORLD data with host floor/ceil and no preemption. Three probes per patch at radius six matched 385,146 results per edition, including 22,001 lower-surface returns more than 24 units below the upper sample and above -2000. The airarena and synthetic stacked-floor cases are retained in rta_terrain and native_pipeline. These probes do not exercise continuous player movement, projectile sweeps or multiplayer corrections.

#### Runtime audit and developer controls

* The game adapter in `runtime/include/ps2/rta_scene.hpp` reads game memory. Dispatch, EE memory, kernel events, VBlank and IOP synchronization in `runtime/src/system.cpp` still drive execution. VU, VIF, DMAC and GS paths remain for shared state, diagnostic capture and Hybrid. Skipping a draw does not establish that the producer can be deleted.
* IOP CPU, kernel, SIF, file services, CDVD, memory card filesystem, SIO2 and SPU2 remain reachable. IPU and IOP state are serialized. Preserve that state until migration and rollback tests pass. No original saves or media are included in the packages.
* In Native mode, `RTA_RENDER_HZ=120` opts into extra interactive presentations. The default keeps current-frame latency. Captures and synchronous replays remain on simulation frames. `RTA_HUD_PERCENT=85` scales the in-world widget group around screen centre (75â€“100). `RTA_TEXT_CONTRAST=1` increases label coverage. These are process environment settings.
* For recovery, set `RTA_SAVES` to the source Progress folder and run `python engine/scripts/rta_saves.py recover-copy GENERATION NEW_DIRECTORY`. Use a retained 19-digit generation, an absent destination outside Progress and the matching edition. No pointer in the source is changed. This checks filesystem and slot structure, not mission validity.
* Run `python engine/tests/native_scene.py` for portable header and fixture checks. Use `--native-effects` with a supported built ISO for live checks. Run `python engine/tests/native_video.py ISO` for decoder and dummy device checks. The Linux smoke workflow also compiles the decoder and runs native_pipeline without a game disc.
* With `RTA_ENGINE_STATS=1` and `PS2_PRESENT_LOG=1`, short 960Ã—540 Windows D3D12 hub runs reached about 120 presents per second on both profiles. At 200 simulation frames they reported 192 extra US and 271 extra European presentations, with zero incomplete frames. Process peak working sets were 587 and 581 MiB, CPU time 6.73 and 6.70 seconds including startup. Presentation submission is a host measurement. GPU execution and display refresh were not measured. Dummy audio reported one startup underrun per run.
* Windows also passed Vulkan import and Hybrid checks, US Blood1 (34 parts, 493 batches), 111 terrain levels per disc and loopback room tests for readiness, late joining and controller streams. Linux execution, physical audio sync, hardware hotplug, multi-user inventory and a full connected campaign remain unverified.

#### Disc movie playback

The US startup at 0x32410C checks 0x506084. With skip clear, 0x324138 schedules 0x321788, which prepares PORKO_L.VAG and PORKO.LMP and calls 0x3202C0 at 0x3217FC. Boot with an initialized disposable progress folder and no controller presses to exercise this route. The usual automation skips it. The European startup uses SBLOGO.LMP and SNOWLOGO.TEX despite the movie files on disc.

Native now passes the US movie display surface through the original renderer from the start latch (0x506088) until completion (0x50602C) or skip (0x506084). The queued interface snapshot carries this choice. Empty frames elsewhere do not activate it. The original script, audio and IPU still run. This resolves the black picture without substituting a guessed 350-picture playback schedule.

Run `python engine/tests/native_video.py --scripted ISO` with a built game. Windows D3D12 captured 16 distinct nonblank US pictures during normal playback and seven when Start interrupted the logo. Sampled movie frames and entire PCM dumps matched Hybrid. The original handoff ended at serial 1044 normally and 801 with Start at 800. These are observations, not runtime deadlines. European startup issued zero IPU output and kept its static logo path. Native European images matched the earlier Native build, not Hybrid pixel for pixel.


The Windows and Linux SDL builds include a generic C MPEG-2 decoder from [Android Open Source Project](engine/runtime/vendor/aosp-mpeg2/SOURCE.md). The local ISO supplies both tracks. No codec installation or download is required during playback.

Run the built game executable with `--play-disc-movie "path/to/disc.iso"` for independent playback. Press a key or controller button to skip. Use `--check-disc-movie "path/to/disc.iso"` for a headless decode check or `python engine/tests/native_video.py "path/to/disc.iso"` to also test SDL presentation with dummy drivers.

The decoder returns planar YUV frames in display order, with timing derived from the sequence header. It currently accepts the progressive, macroblock-aligned geometry used by the game. The disc adapter reads BG/DATA/PORKO.SMG and the separate stereo VAG stream by name. The player assumes 48 kHz for that headerless track and holds the last frame through the remaining audio. Confirm timing by ear before replacing any scripted sequence. The standalone command leaves the normal boot path and user saves alone.

### Native engine work, Phases 21â€“28

Use Native (Experimental) after a restart. Keep the selected ISO available. The engine shares the translated game's simulation, save format and menu decisions. Hybrid remains the default.

| Phase | Implemented | Boundary |
|---|---|---|
| 21 â€¢ Content | The build writes an edition-specific, versioned native.pack with deduplicated geometry, materials, texture data, animation tracks and rigs. Matching builds reuse it. The loader checks records and can read from the ISO on a miss. | Compact imports leave large textures on disc. Gameplay and scripts still use the ISO. |
| 22 â€¢ World | Generation-aware scene identities, palette reuse, spatial queries for visible scenery and nearby textures, and level resets. | The game supplies entity lifetimes, equipment and action state. |
| 23 â€¢ Graphics work | Native frames bypass redundant primitive assembly and take models from scene data. The hub route requires no recurring VU1 strip draws. | Translated rendering callers, guest-visible writes, interface commands and compatibility paths still exist. |
| 24 â€¢ GPU | Resident geometry, instancing, incremental buffer and texture uploads, and fragment shading for lights, shadows, reflections and mist. | A GPU pass rejects fully offscreen skinned instances before skinning. Spatial visibility queries and lighting map preparation still run on the CPU. |
| 25 â€¢ Motion | Imported poses, two-link foot placement on supported ground, and secondary motion on verified Iksar and Vah Shir tails with Native animation enabled. | Unconfirmed rigs, hair, rigid equipment, cloth and deaths retain authored motion. Changes affect presentation only. |
| 26 â€¢ Interface | Native composition and scaling of interface layers, including sharper glyph edges. | The game supplies menu content, navigation, interactions and save decisions. |
| 27 â€¢ Platform | Bounded asynchronous terrain reads, local asset files and existing host input, audio output, window and storage services. | Original sound and movie processing and kernel services still run. |
| 28 â€¢ Presentation | Scene submission before the guest display interrupt and a presentation clock that can discard superseded frames. | Simulation still drives scene production. No extra frame of input delay for interpolation. |

For local texture overrides place raw RGBA bytes in `engine/games/<game>/overrides/<decimal TEX byte offset>.rgba` using the source dimensions and game alpha range 0â€“128. Restart after changing files. Offsets can differ by edition. Set `RTA_CONTENT=0` for a disc comparison or `RTA_GPU_CULL=0` to compare the skinned pass without GPU rejection.

Run `engine/tests/native_clips.py <native_pipeline executable> --all <ISO files>` to compare decoded animation samples. The native scene effects check also compares imported and streamed frames if the library is installed and there is no override directory.

#### Regression checks for the reusable renderer

Compile `engine/tests/renderer.cpp` with C++20 and `engine/runtime/include` on the include path. It runs without a disc, game code or graphics driver. It covers weighted positions, an equipment socket, particle expansion, UI ordering and clipping, instance ranges and atlas changes, including shrink and regrowth.

Run `engine/tests/native_scene.py --native-effects <ISO>` after rebuilding the selected profile. Check for GPU skinning, direct presentation, no fallback or model packet reads, and matching sparse and dense replay output. Use `--native-frame` for the moving-camera comparison with Hybrid and the diagnostic overlay. Set `PS2_GPU_BACKEND=vulkan` or, on Windows, `PS2_GPU_BACKEND=d3d12` to choose a specific driver.

In one 100-frame Windows Vulkan hub replay, atlas bytes uploaded fell from 754,787,344 to 12,503,488 on USA and from 634,011,180 to 40,536,120 on Europe. The comparison uses the same saved state per edition. It measures queue writes only. The mirror holds up to one additional atlas in host memory. The sampled dense frame reused all resident mesh bytes in both runs. This does not measure frame rate or establish parity for every location.

### Original integration milestones and open coverage checks

All four phases have working components. Each still has open completion checks. The order reflects dependencies. Phase 9 is the requirement for independently drawing the live 3D world. Phases 10â€“12 enhance it. Individual graphics features can be developed earlier, and optional enhancements do not block renderer independence.

#### Phase 9 â€” Live integration

1. Load level geometry, textures and models through the runtime with bounded memory use. Reuse the Phase 8 decoders. Own resource lifetimes across loads, restarts and travel.
2. Bind the gameplay camera and stable object identities to the scene. Update players, equipment, poses, enemies, pickups, breakables and scripted changes as they appear, move and disappear.
3. Draw world-space geometry on the GPU with native visibility, projection, depth and material handling. Start with static terrain, then actors and props. Hand off each pass once so the two paths cannot draw the same object twice.
4. Composite effects, transparency, HUD and menus correctly. Retain the hybrid path for unsupported cases and report which passes still require it.

**Completion check**

Enter the hub, travel to a combat area, change equipment, fight, collect loot, save, reload and return. Demonstrate that supported terrain and dynamic objects still render when their original geometry submissions are suppressed. Check the camera, occlusion, HUD, transitions and multiplayer against the hybrid path. A standalone render or matching screenshot alone cannot establish independence.

##### Hybrid integration checkpoint

With **Visual â†’ Hybrid geometry** enabled, the runtime replaces positions, depth and primary texture coordinates on matching strips. Set `RTA_LIVE=0` for the prior geometry path. The four scene effects also activate native rendering for supported triangles.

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

#### Phase 10 â€” Dynamic lighting and materials

Native mode reads primary and character lighting and the placement of Torch, Firepot and Campfire objects from the current ISO. Gear uses the character lighting records. Fixture colours, height offsets and radii are engine defaults. Nearby fixtures take at most half the local light budget. Active particle pools supply transient lights based on age, position, colour and brightness. The renderer ranks these lights within the remaining budget and tests local light visibility on terrain and actors. This heuristic can miss spells or light particles that should remain unlit. After 12 consecutive observations of a warm emitter nearby, a fixture fades between 24 and 48 observed frames without its flame. Off-camera frames and saturated emitter lists do not advance this timer. Fixtures with no identifiable particle source keep the authored light. Bright neutral bursts can illuminate surfaces, while dim, neutral smoke is rejected. Diffuse response uses surface colour and specular highlights retain the light colour.

**Target**

Use world-space lights and normals, map game events such as torches and spells to light sources, and give materials appropriate diffuse, specular and emissive responses. Supply sensible defaults for original textures. PBR maps and replacement artwork are optional.

**Completion check**

Moving a light or actor changes nearby surfaces correctly. Rotating the camera does not rotate a fixed world light. Spell lights expire, and switching the feature off restores the baseline.

#### Phase 11 â€” Dynamic shadows and reflections

Native mode uses a 384 by 384 light-space depth map with a second surface for local-light and reflection queries under overhangs. Low-cost mode stores one surface at 192 by 192. Skinned casters use the same ISO texture as the colour pass. Mixed transparent and solid alpha selects a cutout, while uniformly zero alpha remains opaque. This is a heuristic. Opaque texels write depth. The renderer blends fractional edges with water in reverse-depth order when space permits. The full shadow filter weights fractional texel coverage. Reflection rays test the depth interval travelled at each step and choose the first crossing of the two stored surfaces. More than two overlapping surfaces, translucency and off-map reflections still need visual verification. Water uses the simulation height field and a view-dependent Fresnel weight. Reflection rays that leave the map use the level lighting to tint the horizon and sky.

**Target**

Implement and test two separate features. Render light-dependent shadows from static objects and animated actors. Add reflections to suitable materials such as water, with a fallback for information outside the camera view. Existing contact shadows and ambient occlusion remain separate settings.

**Completion check**

A moving actor casts a shadow onto other geometry, light movement changes it, and a reflective surface responds to camera movement. Check offscreen cases, transitions, quality settings and frame cost.

#### Phase 12 â€” Environmental effects and polish

Native mode draws the sky, world, ripples and particles before compositing the HUD. Depth-based ambient occlusion, bloom and distance haze run on native targets. Distance haze uses a tint from the active world lighting when available. Low-cost scene effects reduces filter taps, uses a 192 by 192 shadow map, six to twelve reflection steps and at most four local lights. It does not enable any effect on its own.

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
- Rendering independence and a fully independent game engine have different finish lines. The original executable still owns simulation, scripts, action timing and other gameplay systems. Replacing those systems, the remaining guest runtime and platform services would require a separate migration plan after auditing their dependencies. Phases 9â€“12 do not promise that migration.

## Phase 1 â€” Capture and asset inspection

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
| 64 | Ambient Occlusion | Paired depth samples darken small concavities |
| 128 | Bloom | Nearby bright world pixels contribute a soft glow |
| 256 | Distance haze | Blend distant surfaces towards a cool tint |
| 512 | Hybrid geometry | Stream supported scene triangles to the compute backend |
| 1024 | Native animation | Decode motion curves and skin validated character strips |
| 2048 | Dynamic lighting | Directional and local lighting on eligible geometry |
| 4096 | Cast shadows | Project visible geometry into a directional shadow map |
| 8192 | Reflections | Environment estimate plus Reborn screen-space hits on supported glossy surfaces |
| 1073741824 | Enhanced water | Reborn ripple shading, depth-aware absorption, refraction and soft shoreline |
| 16384 | Reserved | Cleared on load and settings changes |
| 32768 | Low-cost scene effects | Reduce shadow, reflection and lighting work |

### Blood1 pool seams and menu colours

WORLD advances along X by 80-byte rows and Y by 16-bit columns. Reading
those axes in reverse disconnected adjacent patches. In a US 2.00 Blood1
checkpoint at tick 2040, 245 of 310 paired edge heights disagreed before
the change and zero disagreed afterwards. Four neighbouring gradient
samples differed in the supplied guard data. No smoothing or changes to
simulation state. Enhanced water still adds transmission and reflections.
Basic sprite shading now honours vertex opacity on tagged RGB-only ripples.
The standalone GPU and rta_live tests cover opacity and two-axis joins.

The generated font hooks capture the starting colour at US 18019C or EU
1806D4, as well as subsequent inline changes. Previously a new run could
inherit grey from the previous label. Main menu navigation through Credits
restores green on earlier rows. No menu item names or colours are hardcoded.

Windows captures used scripted input, US Vulkan and EU D3D12 menus and
both APIs for Blood1 on each edition. EU Blood1 used a US slot payload in
a disposable EU profile. US tick 2000 D3D12 and EU tick 4000 Vulkan
submitted 11700 and 9000 water quads respectively with either setting.
The dry EU hub at tick 4040 was byte-identical across water settings.
Physical pointer hover and Linux runtime were not exercised.

### O11–O20 performance follow-up

O11–O13. With RTA_PACING_TRACE=1, performance_replay.py now pairs
scene-post, start and ready with surface and update times. Build duration
includes any intervening display work. Blood1 held ticks 1827, 1840,
1851, 1921, 1944 and 1961 because the detached interface lost multiple
layers together. Keep this protection and the adjacent-tick rule.
The renderer now checks the existing display deadline between model
preparation and lighting. It can sample the last sealed pair while the
next scene is being prepared, without reading the in-progress vertices.
Inventory, effect handoffs, changed zones, epochs and backlog inhibit it.

O14–O17. The existing worker pool shares large lighting conversions,
copies the lower depth layer alongside the main layer and schedules
terrain in 16-row bands. The coverage budget and triangle order within
each pixel are unchanged. Keep Vulkan early acquisition. The queue guard
avoids more GPU work when an additional presentation is waiting. No new
fence, readback or additional queue depth. In the US max Vulkan trials
median p95 time from posting to scene start was 4.87 ms. The build
including presentation work took 12.32 ms at p95. Separate instrumented
runs measured lights at 4.31 and 4.27 ms p95, too close to claim a large
lighting speedup.

O16 cache follow-up. The upload ring evicted entries behind its write
head even when the new span was unused. Only evict overlapping entries
from the previous lap, retaining current-serial protection. In the 95-tick
US Vulkan Original capture this reduced GS submissions from 5663 to 93.
All 36 captures matched the pre-cache-fix build byte for byte. The local
Vulkan two-client party test (launcher defaults with max Reborn effects,
1x internal scale) exceeded the 4 GiB aggregate private memory guard on
v0.2.1. The corrected run peaked at 1,497,821,184 sampled private bytes
combined and completed with 506 distinct pad frames per client, digest
02681f85. This is a local relay check, not a live online session.

O18. In a cold US checkpoint replay, the producer stalled for 251 ms
after delivering about 50 ms of audio. Reborn starts with a 75 ms first
fill when launching with a checkpoint and stretching enabled. The normal
restart threshold remains 50 ms. All 12 paired runs went from one
underrun to zero and reported no drops. This is callback telemetry,
without a speaker listening test.

O19–O20. Windows RX 7900 XT, same O1–O10 routes and settings. The paired
baseline is v0.2.1. FPS includes interpolated advancing presentations.
Vulkan US values are medians of three pairs. Other rows are single pairs.

| Route | FPS before / after | 1% low before / after | p95 ms before / after |
| --- | ---: | ---: | ---: |
| Vulkan US max | 105.22 / 115.03 | 46.47 / 51.72 | 16.39 / 15.14 |
| Vulkan US off | 116.15 / 117.24 | 50.63 / 52.47 | 13.40 / 11.86 |
| Vulkan EU max | 119.78 / 120.05 | 62.18 / 67.00 | 12.11 / 10.81 |
| Vulkan EU off | 120.01 / 119.97 | 86.43 / 88.05 | 10.21 / 10.31 |
| D3D12 US max | 104.94 / 115.77 | 47.74 / 49.51 | 15.97 / 14.25 |
| D3D12 US off | 116.76 / 116.95 | 53.61 / 52.94 | 13.42 / 10.48 |
| D3D12 EU max | 120.00 / 120.05 | 61.04 / 71.00 | 12.50 / 11.02 |
| D3D12 EU off | 120.01 / 120.02 | 78.30 / 86.77 | 10.45 / 10.80 |

All pairs matched tick/cycle sequences with zero failed or unclassified
presents. Before the shadow change all 36 captures matched byte for byte
across both editions, APIs and Original, Reborn off and max. After the shader change, all 24
Original and Reborn-off controls still matched. All 12 max images changed.
Windows and Linux packages checked. Linux and Deck runtime unmeasured.
Final paired logs are under engine/build/o20/r2perf*. The next investigation is the
incomplete HUD and automap submissions on held Blood1 ticks. Do not
interpolate across broken pairs to meet the outstanding 1% low goals.

### Optimization handoff after O20

Resume with the held Blood1 ticks above. Trace the HUD and automap layers
from submission through detachment before changing the frame scheduler.
Keep the complete-frame safeguards. Recheck 1% lows on the same paired
routes with the FPS counter off. The optional Display counter counts
successful presentations including interpolation over half-second windows,
not simulation ticks or monitor scanout.

### Directional shadow extent

Champions provides the focus. The shared GPU shader moved from a fixed
seven-texel edge blend to independent horizontal and vertical margins
covering one eighth of the map. This spreads the High fade over roughly
48 light-space units instead of 1.31. Inner shadows, local lights and
the Original path retain their previous behavior. The GPU test moves the
map across a fixed caster and receiver. In Blood1 at ticks 1803, 1830
and 1865 the shadow-disabled controls were identical on both APIs.
Relative to shadows off, red-channel darkening at tick 1803 on Vulkan
at x=1086 and y=520,526,532 fell from 24,39,45 to 2,5,21 respectively.
These samples check the projection margin near the crystal. They do
not duplicate the exact wall camera path in Shadow_Plane_Area.mp4.

### CS1–CS10 directional shadows

- CS1–2. The O20 single-map fade could still follow the player. Captured
  US 2.00 Blood1 from 1800 and EU 1.01 hub from 9300 before changing it.
  Champions supplies its camera, focus, sun, caster data and quality.
  The shared engine selects nested light-space squares around the focus,
  moving the center toward the view axis at subject depth by at most 96 units.
- CS3–4. Each projection snaps independently to a world-anchored texel grid.
  A single reverse-Z depth atlas uses a viewport per cascade. Spans are
  384, 768 and 1536 world units. Low has one 512 tile (1 MiB), Medium
  has 1024 and 512 tiles (6 MiB), High has 2048, 1024 and 512 (24 MiB).
  The separate optional local map costs another 1 MiB.
- CS5–6. Static and animated casters reuse existing geometry, visibility
  and cutouts. The cascade number travels in the upper instance byte.
  Receivers adjust depth bias by texel footprint and surface slope.
  Blend across the outer eighth, reserving three texels for filtering.
  Only the last map fades to full light. Missing scene casters and
  the finite outer edge remain possible limitations.
- CS7–8. Both launchers and Options → Visual → Lighting and effects
  use the existing Shadows row. Enabled legacy preferences map to Medium.
  RTA_SHADOW_QUALITY selects 1–3 separately from enablement. Effects Low
  still skips the local map. Skip unlit static ranges and stop sampling
  once coverage is complete. High still pays for three caster projections.
- CS9. The generated GPU fixture measured integrated shadow strength
  723948 before, across and beyond each internal boundary. It also
  checked subtexel motion, HUD protection and the last edge. At the
  three Blood1 samples above, Medium and High both produced 24,39,45
  on Vulkan and D3D12. This restores coverage near the old edge.
  The exact video wall route and online multiplayer remain unverified.
- CS10. Windows RX 7900 XT, 4K window output, 4x scale, 120 Hz target,
  210 ticks including 40 warmup. Short moving runs below show advancing
  FPS including interpolated frames. All 12 runs matched baseline
  tick/cycle sequences with zero failed or unclassified presents.

| Scene and API | Previous | Low | Medium | High | High 1% low |
|---|---:|---:|---:|---:|---:|
| US Blood1 Vulkan | 114.85 | 114.21 | 109.40 | 104.02 | 48.28 |
| US Blood1 D3D12 | 112.75 | 112.30 | 103.34 | 108.33 | 49.71 |
| EU hub Vulkan | 119.99 | 120.09 | 120.16 | 120.07 | 72.23 |
| EU hub D3D12 | 120.03 | 120.15 | 119.52 | 120.06 | 78.96 |

The final 60 offscreen captures at offsets 3, 30 and 65 matched the
candidate build, including 24 byte-identical pre-change Original and
shadows-off controls. In-game cycling from Medium through High, Original,
Low and back passed on US Vulkan and EU D3D12. Packages checked locally.
Linux and Steam Deck runtime remain untested. Resume the O20 HUD and
automap investigation separately.

### HUD and automap follow-up after CS10

The six O20 holds originate before interface assembly. At Blood1 tick
1827 the adapter received 32 widgets and no map. Tick 1828 supplied
16 widgets and 1291 map tiles. At 1944 the map arrived early and 1945
had no map. The existing split and restart checks still govern the merge.
Do not infer a complete HUD from a tile count or reuse an old map.

The adapter reserves bounded grid storage, tests all four visibility
bytes before projection and builds visible tiles in place. Interface
assembly remembers the last texture binding within a submission and
computes the four distinct corners for each six-vertex quad. The early
widget range moves into the completing submission. No cross-frame
texture cache, interpolation change or new per-level rules.

Windows measurements use the CS10 routes with High shadows, pass profiling
and frame audits enabled, 210 ticks with 40 warmup. Blood1 on US 2.00
had four paired trials across Vulkan and D3D12. Median objects pass time
(including actors and UI) ranged from 1.165–1.216 ms before and
0.979–1.042 ms after. Advancing FPS including interpolation rose from
103.38–105.18 to 108.55–110.86. EU 1.01 hub stayed near 120 on both APIs.
Short-run 1% lows were mixed, including EU Vulkan 79.73 to 73.92.
All six pairs matched update ticks, cycles and audit records by tick,
with zero failed or unclassified presents. All 56 offscreen captures
matched byte for byte across Reborn High, extras off and Original,
including all six US holds and recoveries on both APIs. Local logs in
engine/build/hud21. Linux package verified, Linux and Deck runtime untested.

Next measure the producer's display-field boundaries against completed
UI runs and the presentation deadline. Keep the complete-frame guard
and never interpolate across a missing tick.

### Frame pacing and split HUD submissions

The US Blood1 producer still splits six layouts over two fields on the
recorded route. Previously each split built a disposable world and reset
the display clock. After model and light tracking, check the detached
layers before expanding water, terrain and actors. For a confirmed split,
retain the prefix for the next tick only, keyed by scene, epoch and tick.
Finish sampling the previously sealed pair on its existing clock. A tick
gap still breaks interpolation and the late completeness guard remains.
A hidden map or the end of a single effect is legal.

Windows 4K, 4x scale, 120 Hz requested, High shadows, 420 ticks per run
including 40 warmup. US 2.00 Blood1 median scene-start to scene-ready
on the six split ticks went from 11.39 to 6.78 ms on Vulkan and 8.59 to
6.68 ms on D3D12. Advancing FPS went from 116.87 to 117.00 and 112.28
to 116.62. EU 1.01 hub held near 120 on both APIs. Short-run 1% lows
varied, including EU D3D12 80.96 to 77.16. No tick or cycle changes.
All 3641 scene samples referenced sealed ticks with HUD coverage. No
partial ticks sampled or failed or unclassified presents. Capture audit
at 1x checked 840 consecutive frames across four runs for health bar,
brightness and black frames. All 92 paired 4x captures matched exactly,
including split boundaries, pause transitions, extras off and Original.
See engine/build/pace22. These checks do not cover every scene, online
play, physical display output or Linux and Steam Deck runtime.

### Save and lobby fixes after O10

The folder card loads once at startup. The bridge sends the page count and
a complete prefix, restoring only erased trailing pages as FF. The original
full-card helper command remains available. Saving uses one immutable
snapshot after the usual 50 quiet ticks. Publication and validation run on
a worker. Explicit flushes drain the worker and any newer edits. Keep the
game's prompts and scene load timing. Windows invokes the bundled helper
directly with CREATE_NO_WINDOW.

Windows disposable tests under engine/build/save-lobby used the timed
dirty-card hook. The median longest update near the flush went from
339 to 18 ms on US and 335 to 21 ms on EU (three pairs each). Median
standalone helper load times including process startup went from 91 to
55 ms US and 78 to 48 ms EU (nine trials per case). A locked current pointer
kept the prior generation and the retry committed. Checked a US Blood1
crystal overwrite and reload and an EU hub load. In a four-row local US
lobby fixture the background covered layer 6 portraits. Layer 7 showed all
four in Original and Reborn. Live online verification remains open.

### O1–O10 follow-up after character smoothing

O1–O3. Windows RX 7900 XT, 3840x2160 client, 4x internal scale, widescreen,
120 Hz presentation target. Replayed 210 ticks from US Blood1 1800 and EU
hub 9300 with disposable profiles, walking out and back then rotating.
RTA_VISUAL=1550794239, RTA_TONE=109 and RTA_GEOMETRY=3 for max, 65536 and
geometry 0 for off. Compare to local pre-pass binaries. Exclude 40 updates.
FPS counts advancing presentations including interpolation. The 1% low
and p95 measure present intervals, without measuring physical scanout.
Medians of paired runs. D3D12 is a single control per configuration.

| Route | Pairs | FPS before / after | 1% low before / after | p95 ms before / after |
| --- | ---: | ---: | ---: | ---: |
| Vulkan Immediate US max | 3 | 87.99 / 103.59 | 38.22 / 47.79 | 20.61 / 16.04 |
| Vulkan US off | 2 | 116.21 / 116.19 | 50.56 / 51.14 | 13.54 / 13.45 |
| Vulkan EU max | 3 | 119.23 / 119.81 | 52.61 / 67.45 | 13.12 / 12.53 |
| Vulkan EU off | 2 | 120.11 / 120.10 | 80.90 / 88.59 | 10.59 / 10.25 |
| D3D12 Mailbox US max | 1 | 100.80 / 108.39 | 40.55 / 49.07 | 19.12 / 15.80 |
| D3D12 US off | 1 | 116.49 / 116.87 | 51.61 / 52.03 | 11.32 / 10.86 |
| D3D12 EU max | 1 | 119.04 / 119.73 | 56.55 / 72.40 | 12.80 / 12.02 |
| D3D12 EU off | 1 | 119.74 / 120.07 | 86.75 / 87.17 | 10.43 / 10.65 |

All 14 pairs had identical tick/cycle sequences. No failed or unclassified
presents or measured intervals over 33.33 ms. Blood1 still misses the
50 max and 60 off stretch goals for 1% lows. Investigate scene handoffs
where successive samples skip a tick before changing interpolation rules.
One RTA_VK_EARLY=0 US max control gave 103.51 FPS and 43.96 low. Retain
early acquisition. Profiled CPU submission was about 0.09 ms median.

O4. Reborn clock pacing ages the longest recent stall using elapsed time
while producer speed and stall duration still exclude deliberate waits.
On the 800-tick Vulkan EU max pair, 80 warmup, advancing FPS went from
119.18 to 119.94 and 1% low from 56.66 to 68.60. All 800 tick/cycle pairs
matched. Logged time under stretch fell from 4.61 to 0.49 s. Both runs
underran once at restore (9303, about 150 ms), then no further underruns
or dropped samples. No listening test. Original retains active-time aging.

O5–O9. Reuse the range workers for large moved atlas comparisons and
mirror copies, disjoint interpolation and 32-row terrain lighting bands.
Preserve exact atlas checks, serial coverage budget and per-pixel order,
including lower surfaces. Skip sorted patch work and repeated page lookups.
Reuse scratch for jobs, bands and the first 32 pose offsets. In separate
diagnostic runs the US lights p95 went from 8.98 to 4.51 ms, EU 5.57 to
2.92. US median atlas host time went from 0.96 to 0.71 ms and sampling
plus residency planning from 0.79 to 0.52 ms. Diagnostic baselines used
the earlier high preset (1550532056). The timing differences include
multiple changes. GPU world/post medians at max were 0.818/0.447 ms US and
0.422/0.294 ms EU. No shader quality changes or new synchronization.

O10. 36 byte-exact comparisons across both APIs, editions and Original,
max and off, plus 16 matching dialogue frames at max from 8700/9800.
Standalone scheduler, scene_lighting, native_pipeline, scene_submission,
gpu_scene and stretch_test passed. Local logs under engine/build/opt-follow.
Windows and Linux packages verified. Linux and Deck runtime unmeasured.

### Lossless Vulkan geometry uploads

The Reborn Vulkan path packs vertex streams of at least 1 MiB on the
existing range workers. Blocks of 8192 vertices use separate 16-bit
indices for position and attributes. Zero keeps the same 16 bytes from
the previous draw. A dictionary hit requires an exact byte comparison.
The GPU restores the original words before visibility, shadow and colour
passes in the same command encoder. There is no readback or new CPU wait.
The previous CPU mirror is invalidated when geometry storage grows.

Small batches use the existing page mirror. Packed updates at or above
90% of the raw size use a direct write. The additional GPU buffer grows
on demand up to 27 MiB. CPU packing uses up to 27 MiB of active scratch
plus vector capacity. Set RTA_VK_GEOMETRY=0 before launch to disable.
Original remains the default. D3D12 keeps the existing upload path.

On Windows RX 7900 XT, separate RTA_PASS_PROFILE=1 high runs after eight
warmup draws gave the following medians. Host time includes packing.
The byte columns compare the full vertex array with the bytes actually
sent by the new path. Older builds could already skip unchanged pages.

| Route | Host ms before / after | Full / sent MiB | GPU unpack ms |
| --- | ---: | ---: | ---: |
| US 2.00 Blood1 | 2.822 / 1.268 | 5.99 / 2.13 | 0.0109 |
| EU 1.01 hub | 1.203 / 0.424 | 2.50 / 0.66 | 0.0022 |

Moving Windows replays used the same checkpoint, axis sequence, 3840x2160
client, 4x scale and 120 Hz target on both builds. Vulkan Immediate.
Medians of 210-tick trials excluding the first 40 updates. FPS counts
advancing scene samples accepted at presentation, including interpolation.
The p95 column measures present intervals. Physical scanout was not measured.

| Vulkan route | Pairs | FPS before / after | p95 ms before / after |
| --- | ---: | ---: | ---: |
| US Blood1 high | 5 | 64.65 / 79.39 | 22.89 / 21.02 |
| US effects off | 2 | 115.37 / 115.55 | 13.64 / 13.68 |
| EU hub high | 3 | 114.26 / 115.99 | 16.02 / 16.29 |
| EU effects off | 2 | 119.49 / 119.52 | 10.92 / 11.07 |

US high present 1% low rose from 30.92 to 38.26 FPS. Median hitches
above 33.33 ms fell from one to zero. The EU hub's small throughput
gain came with slightly longer p95 intervals. D3D12 high controls (one
pair each) were 91.14 / 91.49 US and 116.30 / 117.68 EU.

Longer Vulkan high pairs (1950 US and 1650 EU ticks, 80 warmup)
gave 101.50 / 109.44 US and 116.44 / 116.60 EU with zero measured
hitches. Logged stretched audio seconds were 0.96 / 0.45 US and
2.98 / 3.42 EU. One pair cannot establish causality. No listening test.
EU off short 1% low fell from 70.47 to 66.23 FPS.

All 36 interactive runs matched simulation ticks within each comparison
with no failed presents or unclassified returns. Separate deterministic
32-tick runs matched 30/30 byte-exact images across both APIs, editions,
high and off, plus Original US Vulkan and EU D3D12. The standalone
gpu_scene fixture checks full vertex readback across partial blocks,
unchanged draws, shrinking, growth and direct/packed transitions.
Evidence is local under engine/build/Geometry-evidence. Linux and Steam
Deck runtime performance remain unverified.

### Vulkan uploads and presentation after the CPU follow-up

A high-quality US Blood1 trace showed far more time spent uploading geometry
and the texture atlas than in queue submission. Repeated mapped staging,
non-temporal stores, worker copies and varying swap-chain latency did not
produce reliable improvements and were dropped. The presentation mode, frame
latency, shader inputs, scene order and simulation settings are unchanged.

* The Reborn Vulkan adapter passes optional texture offsets to the shared
  renderer. AtlasReuse sorts sections by destination and checks the complete
  previous byte range, including appended mip and material data. A key match
  alone is insufficient. At least 512 KiB must move in an atlas of 1 MiB or
  larger. More than 2048 entries or 128 copy commands uses ordinary page
  uploads. Unchanged scene serials skip the operation.
* GPU copies execute before drawing, in the same command encoder. Host writes
  fill disjoint gaps. Two buffers keep the previous source intact and avoid a
  CPU fence. The extra buffer grows on demand up to the 64 MiB atlas limit.
  RTA_VK_ATLAS_REUSE=0 disables this path at launch.
* Windows Vulkan Immediate acquires the next surface texture before submitting
  a valid direct scene, after draining the previous presentation. A failed
  acquisition still advances the field and follows existing recovery logic.
  Other presentation modes, Linux and Original retain their acquisition order.
  Set RTA_VK_EARLY=0 at launch for the original order.
* With RTA_PASS_PROFILE=1 and timestamp support, [cpu-gpu] reports host ms
  for geometry, atlas, setup, encoding and submission followed by GPU copy
  count. In a paired final diagnostic, median atlas time fell from 4.24 to
  1.87 ms after eight warmup samples. Geometry still took about 2.85 ms.
  Across three early and three late acquisition runs, steady per-second
  acquire averages were 0.36â€“0.43 versus 0.94â€“1.47 ms.

Same short replay settings as P12 below. Windows RX 7900 XT, 3840x2160 client,
4x internal scale and target 120. Paired medians against the preceding build,
advancing scene samples per second. The last column measures present intervals.

| Vulkan route | Pairs | Before | After | p95 ms before / after |
| --- | ---: | ---: | ---: | ---: |
| US 2.00 Blood1 high | 5 | 48.66 | 60.21 | 29.71 / 23.08 |
| US effects off | 2 | 107.30 | 114.06 | 16.71 / 14.06 |
| EU 1.01 hub high | 3 | 101.97 | 114.64 | 22.12 / 16.47 |
| EU effects off | 2 | 119.78 | 119.78 | 15.30 / 11.53 |

US high 1% low improved from 29.75 to 37.53 FPS and simulation from 49.84
to 58.72 updates/s. US off 1% low fell from 46.06 to 43.13 despite higher
throughput. These samples are short and do not establish sustained minima.
Audio stretching still occurs. No listening test or physical scanout measurement.

One longer Vulkan high pair per disc (P12 warmup and movement) gave US
83.22 to 97.38 and EU 107.92 to 116.93 advancing samples/s. US logged
6.91 to 1.71 seconds of stretched audio. One short D3D12 control pair per
scene and preset gave US high 85.73 to 86.12 and EU high 115.11 to 113.65.
One EU candidate interval exceeded 33.33 ms. Two additional EU high pairs
with an 80-tick warmup had no such intervals in the measured windows.

All 40 timed runs matched their respective tick and cycle traces, with no
failed presents. The P12 image matrix matched all 30 frames byte for byte,
including the two Original controls. Separate US Vulkan tests injected
Timeout or Outdated every 31 acquisitions. Each recovered from six missed
pictures with unchanged tick and cycle traces. The asset-free GPU scene
also checks device bytes across swaps, changed content with the same key
and repeated draws. Metrics are in engine/build/Vulkan-evidence. Linux and
Steam Deck runtime, other drivers and physical display latency are unverified.

### CPU follow-up to P12

The direct Reborn path assembles strips in their destination vector and keeps
the depth sample and finite checks while skipping unused fixed-point XY.
Lighting projects each corner once and prepares triangle coverage on the
existing bounded worker pool above 2048 corners (inclusive). Scratch space
covers up to 1024 strips per chunk. Texture lookup can evict earlier images,
so lookup, budget consumption and both layers of depth writes stay in order.
The scalar and parallel cases use the same projection and raster math.

Using the short P12 procedure below with the previous local build as baseline,
three diagnostic pairs in Blood1 gave median CPU preparation 1.70 to 1.36 ms
and lighting 3.15 to 2.69 ms (median of run medians after two initial samples).
A separate 38-run Windows comparison with profiling off used five alternating
pairs for US high Vulkan and two for every other combination. Medians below
are advancing scene samples/s. Small differences can be run variation.

| Route | High before / after | Off before / after | High p95 ms before / after |
| --- | ---: | ---: | ---: |
| US 2.00 Blood1 Vulkan | 46.09 / 47.62 | 103.80 / 107.58 | 30.39 / 29.62 |
| US 2.00 Blood1 D3D12 | 79.90 / 84.80 | 116.39 / 116.31 | 20.82 / 19.57 |
| EU 1.01 hub Vulkan | 98.66 / 100.20 | 119.82 / 119.58 | 21.71 / 22.57 |
| EU 1.01 hub D3D12 | 114.81 / 115.51 | 119.95 / 119.90 | 15.93 / 15.06 |

All matched tick and cycle traces, zero failed presents. US high Vulkan still
falls short of 60 with 48.77 simulation updates/s and audio stretching.
The EU Vulkan high p95 increased despite the average gain. No physical display
or listening test. These short runs do not replace sustained testing.

30 deterministic frame comparisons repeated the P12 capture matrix with exact
byte matches, including Original controls. The rta_live test compares both
map layers and remaining budget against ordered scalar casting with invalid
clips, masked sheets, strip restarts and scratch reuse. Linux/Deck runtime
and physical controller testing remain outstanding. Local metrics and hashes
are in engine/build/CPU-lighting-evidence.

### P1-P12 high refresh and performance

Reborn Renderer has an optional Display > Frame rate target on the launchers
and in game, applied on the next launch. Original timing remains the default.
The game clock, checkpoint data, save format, ISO lookup, rendering quality
and Original fallback stay intact. The renderer interpolates only supported
motion. A higher target costs CPU and GPU time and does not accelerate game logic.

* Measurement. Follow the O1 replay procedure with --interactive before the
  argument separator, a real --window, PS2_SCALE=4, 3840x2160 client,
  RTA_RENDER_HZ=120 and RTA_VISUAL=1550532056 (high built-in effects and HD UI,
  no replacement packs) or 65536 (Reborn with enhancements off). For short
  pairs start at 1800 US or 3800 EU, run 210 ticks with 40 warmup, then
  compare identical update and cycle traces per profile. Alternate ly 0 and
  255 beginning at start+10 every 120 ticks for 110 ticks, ending at the
  frame limit. For sustained runs use 1950 US or 1650 EU ticks, 80 warmup
  and omit any input starting in the final 110 ticks. Keep save paths isolated.
  RTA_PACING_TRACE=1 and PS2_PRESENT_LOG=1 match advancing scene timestamps to
  successful presents. These are host submissions, without physical scanout
  or a unique-pixel guarantee. Capture runs disable high refresh.
* Diagnosis. RTA_PASS_PROFILE=1 enables CPU phase logs and, where available,
  asynchronous GPU timestamps every eighth draw. Keep it off for benchmarks.
  In the US water-heavy sample the median lighting section took 7.88 ms
  against 0.82 ms GPU world and 0.46 ms GPU post. The optimized lighting
  section measured 4.11 ms in a diagnostic run. Water work now overlaps
  terrain preparation, so individual section reductions are not frame savings.
* Implementation. Reuse at most three workers, with inline fallback, to
  process independent water quads and large buffer pages. Keep the original
  corner order and avoid shading two unused vertices per water quad. Keep
  upload order, texture residency and all quality settings. Reuse the atlas
  for repeated draws of one published scene, skip a redundant zero-weight
  mip sample, use a flat interpolation index and copy immutable vertex data
  once per pair. Preserve invalidation, unsupported pose fallback and draw
  order. No reduction of shadow, reflection, alpha or UI quality.

Windows RX 7900 XT at 120 Hz. Five alternating pairs per short case against
the instrumented pre-optimization build, medians in advancing samples/s.

| Scene and backend | High before / after | Off before / after |
| --- | ---: | ---: |
| US 2.00 Blood1 Vulkan | 39.83 / 48.70 | 101.50 / 111.03 |
| EU 1.01 hub D3D12 | 115.27 / 116.27 | 119.92 / 119.97 |

All 40 short runs matched their respective update traces with no failed
presents. The US high Vulkan p95 went from 34.05 to 29.61 ms, median count
over 33.33 ms from 12 to 1. Simulation averaged only 49.88 updates/s in the
median optimized run here. This stretch still misses 60. Additional short
single-pair smoke checks used 1440p 3x US D3D12 and 1080p 2x EU Vulkan.

One sustained run per combination, 31-33 measured seconds per run.
Each cell pairs high / off. Low 1% uses the mean of the slowest 1% of intervals.

| Route | Advancing/s | Low 1% | p95 ms | Updates/s |
| --- | ---: | ---: | ---: | ---: |
| US Vulkan | 83.23 / 118.82 | 34.48 / 56.95 | 23.85 / 14.34 | 58.20 / 59.66 |
| US D3D12 | 110.18 / 119.79 | 47.66 / 70.51 | 17.04 / 11.69 | 59.93 / 59.97 |
| EU Vulkan | 108.25 / 119.99 | 41.30 / 58.51 | 20.06 / 14.64 | 50.00 / 49.74 |
| EU D3D12 | 116.54 / 120.00 | 52.82 / 80.69 | 14.50 / 10.64 | 50.01 / 50.01 |

No failed presents or measured intervals over 33.33 ms in those longer runs.
Each process logged a dry audio queue once, including startup. US high Vulkan
stretched 5.85 s of audio. No listening test. The sustained averages clear
60/90 on these routes, with no sustained minimum guarantee. The routes differ
by scene as well as edition. Do not infer a regional speed difference.

Against unmodified executables, 30 deterministic frame exports at +5, +17 and
+30 matched byte for byte with identical tick and cycle traces on both APIs
and editions (high 4x and off 1x, plus Original US Vulkan and EU D3D12 at 1x).
Two scripted local multiplayer routes (US Vulkan and EU D3D12) matched all
20 US and 22 EU captures, six inventory transitions per edition and final
cycle counts after 14202 and 16202 frames respectively. These used isolated
profiles, scripted controls and 1x captures, without hardware input testing.
Windows launcher --check passed both discs. Linux/Deck coverage is syntax and
package verification only. Physical refresh, other GPUs, external packs,
full campaign coverage and dedicated VRAM usage remain unverified.

### O1-O12 performance pass

The reference was the local Windows build immediately before this pass. Original
remains the default and fallback. No changes to visual settings, shader math,
game rules, disc conversion, saves, timing or audio.

* O1. Use `engine/tests/performance_replay.py` with two matching ps2run builds
  and a disposable checkpoint. The runner alternates launch order, isolates
  writes, rejects different tick/cycle traces or failed presents, and records
  JSON per run. From engine, set RTA_VISUAL=1275280856, RTA_ASPECT=16:9,
  PS2_SCALE=1, RTA_WIDTH=1280, RTA_HEIGHT=720, RTA_RENDER_HZ=0 and
  PS2_GPU_BACKEND=vulkan or dx12. An example invocation is
  `python tests/performance_replay.py OLD NEW --logs NEW_FOLDER --pairs 5 --warmup 40 -- --disc ISO --game-dir games/rta --load-state STATE --frames 1950 --widescreen --axis 1810:ly:0:122 --window`.
  Use an isolated Blood1 frame 1800 checkpoint. For EU use games/rta-eu-101,
  hub 3800, axis 3810 and stop at 3950. Keep the same API within each pair.
* O2-O4 and O10. In engine/streams.hpp retain one flat list of instance
  records, preserving submission order and ordinary draw gaps. Pack only
  declared pose matrices after validating weighted joint indices, even on
  geometry cache hits. In engine/gpu.hpp reuse device attachment views until
  replacement, release them on resize or teardown, and write the same 96
  uniform bytes in one queue operation. No pose reuse between animation ticks.
* O5-O8 audit. Keep anisotropic taps, shadow resolution, transparency order,
  synchronization, recompiled blocks and original transfers intact. The
  Blood1 pilot reported 2733 imported content hits and zero misses. That
  measures coverage only. No isolated evidence justified changing first-frame
  residency, the bounded 256-record/8 MiB prefetch, or the translation policy.
  The aggregate flush measurement includes multiple stages and cannot isolate
  GPU execution or prove a shader bottleneck.
* O9. In ps2/rta_terrain.hpp reuse 128 directly indexed projected corners for
  one plan only. Tags disambiguate aliases. Rebuild camera-space corners for
  near clipping or unrepresentable projections. Preserve light modulation,
  rounding, ordering and triangle IDs. A transform-only trial regressed on
  both maps and was discarded.
* O11. In ps2/rta_ui.hpp remember up to four payloads of 256 to 65536 bytes
  each. Reuse the hash only on equal dimensions, length and every byte,
  including palette data. Always consult current resource ownership. Larger
  uploads use the old path. No evidence justified changing input or mixing.
* O12. Five alternating pairs of CPU tests with the same optimized compiler
  settings gave these median times for the entire loop in milliseconds.

| Isolated operation | Before | After |
| --- | ---: | ---: |
| 300 plans, 711 synthetic two-bone rigs with draw gaps | 136.958 | 20.997 |
| 2000 repeated 32 KiB UI lookups, four alternating payloads | 52.889 | 2.993 |
| 300 Blood1 terrain plans, 1190 triangles, US import | 11.310 | 10.143 |
| 300 hub terrain plans, 2396 triangles, US import | 20.234 | 15.713 |

The CPU tests isolate reuse-heavy work. A UI cache miss can cost an extra
comparison and copy. In the actual enhanced first frame the pose upload fell
from 273520 to 249392 bytes in Blood1 and 38656 to 25152 in the hub on both
APIs. These figures describe the pose buffer alone.

Windows ps2run on RX 7900 XT, Immediate presentation, five pairs per route,
150 ticks per run with 40 warmup ticks. Each number in ms is the median of
the five run statistics. Hitches count intervals above 33.33 ms across all
five runs. These are surface-return intervals, including pacing and host
work. They do not measure panel scanout or individual GPU passes.

| Route and build | Mean | p50 | p95 | p99 | Hitches |
| --- | ---: | ---: | ---: | ---: | ---: |
| US 2.00 Blood1 Vulkan before | 24.938 | 21.573 | 34.216 | 35.220 | 61 |
| US 2.00 Blood1 Vulkan after | 24.294 | 21.104 | 33.913 | 34.881 | 44 |
| EU 1.01 hub D3D12 before | 19.893 | 19.869 | 25.322 | 26.582 | 0 |
| EU 1.01 hub D3D12 after | 19.908 | 19.867 | 25.242 | 26.369 | 0 |

Tick/cycle traces matched within each route. Zero failed presents and logged
audio underruns. Blood1 still has hitches. The hub mean was essentially flat.
Treat the small Blood1 gain as scene-specific. A discarded intermediate build
also tested within normal run variation. Compare each route with itself only.

36 distinct paired captures were byte-identical at +5, +17 and +30 ticks.
Enhanced Reborn covered both editions on Vulkan 1x and D3D12 2x, plus US
Vulkan and EU D3D12 at 4x. Also checked US menu on both APIs and basic Reborn
and Original gameplay on US Vulkan and EU D3D12 at 1x. Scale refers to game
buffers. These were separate capture runs, with matching frame audits and
seals where available. No physical display, high-refresh interpolation,
multiplayer soak or exhaustive campaign coverage. Linux/Deck packaging only.
Local evidence in engine/build/O12-evidence includes isolated benchmark
sources, raw CPU timings, replay summaries and pixel hashes. No checkpoints
or user progress are needed in either distribution archive.

### E environmental review

1. Checked both disc editions for environmental settings and archived textures.
2. FIRE3 and FIRE4 select w_lava2.lmp. Both specify waterColor=128,128,128,128.
   BOSSGOOD, ENDBAD and HUB2 also contain this waterenv.lmp. FIRE1 and
   FIRE2 select green water despite their names.
3. The Champions adapter recognizes the decoded 64-square RGB-only lava2.tex
   by ContentKey 640b5178b1819090. Only the ripple layer can opt in. Other
   bindings, replacements with different keys and original rendering stay
   on their previous paths. No new asset files are required.
4. Enhanced water honours the engine unlitRipple mode. Keep sampled colour,
   WORLD opacity, animated UVs and depth testing. Bypass background
   transmission, foam and water lighting. No added light, timer or particles.
5. Blood1 and FIRE1 use decoded key 011556fb9460485a. Keep W refraction,
   M lighting, V atmosphere and T spatial filtering. No verified wetness
   mask was identified for other surfaces.
6. WATG2C contains weather=1 and INNOVAT1 contains wind=1. Those settings
   alone do not establish visual rules. No new weather, accumulation,
   foliage simulation or physics. Temporal prerequisites remain below.
7. Production GPU fixture on Windows D3D12 and Vulkan, both disc imports.
   Decode the embedded TEX, submit a controlled ripple via Frame::appendInterface
   with UV (32,32), colour 0x80808080 and depth 0.5 over green vs blue floors.
   At (160,72) in the 256x144 scene the lava RGB changed from (123,99,20)
   vs (123,38,87) before to (177,45,14) on both floors. Water retained
   (40,104,38) vs (40,42,105). This verifies material handling on synthetic
   geometry, not a live lava scene or an original-console pixel match.
8. The asset-free gpu_scene regression varies depth, ripple, reflections
   and PBR. Linux/Steam Deck gameplay and live lava levels remain unverified.

### T1-T8 spatial image quality and temporal readiness

1. Matched Windows ps2run --disc checkpoints, US 1800 Blood1 and EU 3800
   hub. Hold ly at 0 starting tick +10 for 122 ticks. Sample +70 through
   +128 every two ticks at scale 1. Visual flags 1275280856 (requested,
   before renderer normalization). No user progress writes.
2. The existing presentation filter remains. Reborn High adds a shared
   scene pass when Anti-aliasing is enabled. Raw dumps include this step
   but exclude the final window filter.
3. At two or more strong depth breaks, blend up to 28% towards neighbours
   across the breaks with a contrast gate. Do not edit alpha or depth.
   This affects composited scene colour including particles at silhouettes.
   HUD comes later. No new persistent textures beyond the existing post pair.
4. Eligible opaque terrain uses principal footprint axes for anisotropy.
   Smooth the offset near isotropy and bias trilinear LOD by up to 0.38.
   Cutout alpha, mip generation and material metadata are unchanged.
5. Low skips the new spatial pass. Anisotropy remains independent with
   up to four trilinear taps. Disable it separately to save texture reads.
6. Defer temporal accumulation. MotionHistory pairs selected vertex ranges
   for presentation, without per-pixel previous object transforms, reprojection,
   visibility rejection or validated colour history invalidation. Require
   camera cuts, restore, resize and scene reset tests and moving ghost checks.
7. Motion measurements across 29 frame pairs. RMS of the change in green
   minus its four-neighbour mean, in 8-bit values. This also measures real
   movement and detail, not pure aliasing. Before / new filtering only / both:
   US actor region 18.582 / 18.566 / 16.025, distant floor 2.636 / 2.417 /
   2.415. EU hub foliage 7.460 / 7.365 / 7.312, terrain 5.528 / 4.439 /
   4.439, cliff 7.305 / 7.132 / 5.040. Results rounded identically for
   both enabled on Windows Vulkan and D3D12. Both routes had matching
   frame logs and cycles. Original and both-off controls matched baseline
   pixels at +70 and +80. The standalone fixture covers HUD, glow, Low,
   repeat and reset. No full-display or interactive performance claim.
8. Local Windows and Linux setup packages. Linux/Deck runtime untested.

### V1-V10 local volumetric light and particle intersections

1. Capture Blood1 fire, save point, moving water and the EU hub control.
2. Use Champions' existing projection, additive layer and ranked light list.
   No new emitter recognition, particle replacement or ISO data is required.
3. The shared atmosphere shader integrates quadratic density along a view ray
   through a sphere per light. No noise, history or new texture allocation.
4. Truncate the segment at the opaque reverse depth and camera. Skip sky.
   This only models camera visibility. Hidden light sources behind thin
   walls can still contribute where their volume extends through the wall.
5. Dynamic lighting plus Distance haze opts Reborn into the effect. The
   existing High/Low settings cap integration at eight/two light sources.
6. Fade glow sprites near opaque intersections in view space. Without a
   water/reflection pass, reopen the pass with read-only depth for the fade.
7. Preserve the existing cutout test, blend order and authored sprite timing.
8. Composite panels and HUD after the scene. In the asset-free GPU scene
   verify empty, concealed and visible volumes, Low cutoff, repeated frames,
   foreground isolation, additive contact and reset.
9. Scripted Windows ps2run --disc through both backends on both imports.
   Blood1 used US slot data copied into an isolated EU profile. At US 1810
   and EU 3910, 4580 and 3889 pixels changed against pre-V baselines.
   Health, map and prompt sample regions matched. All 250 frame audits and
   seals per route matched, including US holds at 1848, 1861 and 1870.
   M10 reference images with haze off matched at US 1810 and EU hub 3810.
10. Local packages include the shared shader. No interactive frame-time,
    physical Steam Deck, Linux runtime or full-campaign validation.

### M1-M10 materials and lighting

- M1. Windows game traces yielded 77 material keys on US 2.00 Blood1 and
  84 on EU 1.01 hub. Blood1 has warm particle lights without explicit fire
  fixtures. Region-specific offsets are not used as material identifiers.
- M2-M4. RecompEngine Finish and GPU submission carry roughness, specular
  strength, metallic fraction, normal strength and optional emission. Existing
  five-column materials.tsv rows default to zero emission. The PBR materials
  preference retains the Surface materials bit. The opaque shader approximates
  linear input with squared albedo, partitions diffuse and specular energy
  using GGX, Smith and Schlick, and keeps authored lighting. Metal requires
  explicit material data. Emission does not spawn lights.
- M5-M7. Limited Sobel gradients support generated detail. Reflections use
  roughness and metallic response. Enhanced water supports dielectric Fresnel
  and dynamic highlights. Local lights fade smoothly at their range limit.
  Original rendering and unsupported materials keep their existing paths.
- M8-M9. Enhanced shadows filter directional depth using blocker distance
  and bias for closer contact. High uses 2048 square depth (16 MiB), Low
  512 (1 MiB). High with dynamic lighting can render one additional downward
  512 square perspective map (1 MiB), limited to submitted casters. Champions
  prioritizes fixtures and tracks stable warm emitters over eight ticks
  within 0.125 units. Low skips this pass and caps lights at four versus
  sixteen on High. This is partial local coverage, not a point-light cube map.
- M10. Scripted Windows game runs used disposable profiles on both APIs
  and both editions. US Blood1 and EU Blood1 selected a local light. The EU
  Blood1 test used a copied US campaign payload. EU hub skipped local shadows.
  Original and default Reborn matched their respective prior captures exactly
  on US Blood1 and EU hub. Enhanced output differed in 269658 and 190014
  pixels respectively with unchanged simulation cycle counts. Also exercised
  in-game settings and optional emission rows. The standalone GPU scene checks
  local shadow changes, Low exclusion, teardown and HUD isolation. Frame
  dumps do not measure interactive performance or Linux/Steam Deck behavior.

### W1-W10 water and reflections

The game adapter resolves the WORLD material at descriptor minus 0xd54
(USA 2.00 0x44f074, EU 1.01 0x450974). The texture pointer at +152
identifies a 64x64 RGB-only image in the tested Blood1 pool. The vertex
blend byte supplies coverage for those maps in both basic and Enhanced water. Other maps
retain sampled alpha. The adapter forwards the existing 32-row simulation
via projected depth and per-corner UV gradients, without a second clock.

The shared GPU pass retains opaque colour and reverse depth. With Reflections
it captures mapped normals and specular weight in RGBA8, then projects
camera-space rays using the frame basis. High/Low take at most 20/9 steps
and three bisections. Depth rejection, edge fading and the existing
environment estimate handle misses. The receiver mask follows the existing
gloss hint or explicit metallic finishes. Opaque scenery can appear in a
reflection without becoming reflective itself. Water samples immutable
colour and read-only depth during the ordered translucent pass, before glow,
post and foreground. No feedback from the UI, other translucent layers or
previous frames. The scratch colour target is shared with post. Water alone
skips normal capture and the trace pass. Unknown lighting frames use the
existing path.

Regression checks live in engine/tests/gpu_scene.cpp and rta_live.cpp.
On Windows, replaying a 240-tick forward walk in Blood1 changed 82,749
US Vulkan and 46,160 EU D3D12 pixels at the final capture with water alone
compared with the same settings without water. The EU pool test used a
US slot payload in a disposable EU profile. The regular EU hub has no
ripple quads. These are image differences, not performance measurements.
Linux runtime and later campaign liquids remain unverified.

## Phase 4 world post-processing

The compute renderer reserves 8 MiB before the contact shadow depth map in the decoded texture buffer. Each native 16-bit framebuffer address maps to a depth and colour record. Colour writes from unmarked geometry clear the tag. The game's 2x resolve copies the nearest tagged depth only when all four source pixels still match. Page bounds keep source and destination separate. The display kernel verifies the stored colour again before sampling. The result goes to display scratch only. The second display circuit overlays it afterwards.

The effects operate at native pixel spacing using the first subpixel for classification at higher scales. This can leave small gaps at silhouettes. Occlusion and glow use eight pairs of screen-space samples. Bright sprites, offscreen lights and unrecognized render targets are excluded. Haze uses projected depth, so camera distance affects its strength. The experimental PS2_GPU_HW path bypasses these effects. No disc offsets or asset replacements are required.

Run `python engine/tests/native_scene.py --effects <ISO> [<ISO> ...]` after building the matching profiles. Each run creates temporary progress, enters the hub and replays a local snapshot with the effects disabled, individually enabled and combined. The test requires a visible image change and an identical captured draw stream.

For the live profile tests, set RTA_VISUAL=479 to enable the Phase 4 real-time features. Build engine/tests/rta_world.cpp as a standalone C++20 test with engine/runtime/include on the include path. The US hub replay accepted 659 of 726 candidate world batches in the captured VU sample. Counts depend on the frame. The 3x geometry check compares every submitted vertex, draw order and material state with visual effects off, excluding the local mesh identifier. It is separate from the capture-on versus capture-off check.

## Phase 5 independent scene representation

The C++20 scene graph in `engine/runtime/include/champions/scene.hpp` owns its geometry and has no dependency on a disc, emulated memory or a GPU. With **Native meshes** on, the runtime builds a scene alongside the existing renderer. Use `RTA_NATIVE_SCENE=1` to enable collection without mesh shading, or `0` to disable continuous collection. An explicit one-frame capture still requests a scene. Building the graph consumes additional CPU time and memory. There is no new visual filter.

### Using the scene

Acquire a read-only snapshot with `auto view = champions::scenes.acquire();`. Check for null. Copy it with `champions::Scene edit = *view;` to move, hide, reparent or instance geometry independently. The changes affect that copy only. Parent indices precede the child. Each surface references indexed geometry, a local pivot, bounds and a material. Material texture IDs and node indices are frame-local. The strip key on a validated character group is a fingerprint of the source positions, not an actor ID. Player and observed enemy nodes expose separate slot and position information. A mesh is never attached to a player by proximity.

Use `edit.visit(camera, callback)` for conservative frustum culling and `edit.pick(origin, direction)` for nearest triangle selection. World coordinates use game units and Z up. Camera space has X right, Y down and positive Z forward. Projected X and Y span âˆ’1 to 1 across the viewport. The GLB writer rotates the world to glTF Y up and transforms the camera along with it. Test the graph without the game by compiling `engine/tests/scene_graph.cpp` as C++20 with `engine/runtime/include` on the include path.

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

### GS1â€“GS8 â€” optional PN geometry smoothing

- GS1. Use the hub conversation with Firiona as the close camera and the player
  entering the hub as the distant control. Compare the same animation tick.
  Windows checkpoints used here were US 8700 and EU 9800, with samples at
  offsets 10, 30, 50 and 75. Use disposable profiles.
- GS2â€“3. Streams::Residency groups eligible strips by evaluated palette.
  A shared edge needs two occurrences with identical position, joints,
  weights and packed normals. UVs stay local to each triangle. Open edges,
  non-manifold edges, missing normals and authored splits stay straight.
  A bounded cache of 16 ordered page sequences resets with the resident mesh
  store. The shader evaluates a damped cubic PN surface with interpolated
  authored normals. Strongly divergent normals suppress bending.
- GS4â€“6. Subdivision follows skinning and uses sampled presentation positions
  when available. Original rig, animation, gameplay and collision data remain
  authoritative. The adapter opts in unmasked character body strips only.
  Separate attachments, cutouts, rigid props and previews with dedicated
  lighting retain their original geometry. Shadows and material passes share
  the vertex evaluation. There is no hardware tessellation requirement.
  The projected height of the submitted pose controls curvature and rate.
  Curvature fades in from 9% to 28% of screen height. The shared limit is
  240,000 additional vertex invocations per geometry pass, with rate reduction
  or fallback for later poses. This budget does not include repeated shadow passes.
- GS7. RTA_GEOMETRY and [rta-geometry] use 0/1/2/3 for Off/Low/Medium/High.
  Kept separate from the legacy visual bit mask. Original ignores the setting.
- GS8. Windows ps2run tested US 2.00 and EU 1.01 on Vulkan and D3D12.
  Before the shading follow-up, US Vulkan dialogue added 44,334 / 118,224 / 221,670 submitted vertices
  on Low / Medium / High at tick 8750. No added vertices at the distant
  8350 control. US Original and Reborn Off matched prior captures exactly.
  Standalone GPU tests cover a split UV diagonal, hard normals, rate selection
  and sampled poses. Scripted 1280x894 US dialogue, 28 warmed submissions:
  median CPU scene preparation plus submission in ms (Off / High) was
  1.766 / 1.704 Vulkan and 1.487 / 1.582 D3D12. Only three GPU timestamp
  samples per run were available. These timings do not establish interactive
  FPS. Linux and Steam Deck runtime performance remains unverified.


#### Character shading follow-up

World Lighting used the depth slope even on smoothly shaded animated
surfaces. A uniform-colour diagnostic showed the same facets. The opaque
pass now marks those pixels in intermediate alpha after cutout testing.
The atmosphere pass uses this weight for depth relief and restores full
opacity before HUD composition. Both direct and reflection paths have a
GPU regression in engine/tests/gpu_scene.cpp.

Solid three- and four-word body strips now share the finish and curvature
policy. Masked images keep their coverage rules. Front-facing edges get
less displacement to protect close-fitting trim. In the US conversation
at 8750, High now submits 218,352 extra vertices within the same budget.
The adapter also checks for conflicting strip normals on loaded NPC and
actor meshes. It requires matching source material, position, skin binding
and UV, and checks each incident face before replacing a suspect normal.

Windows US 2.00 and EU 1.01 Vulkan and D3D12 runs used the four dialogue
samples above, Geometry High and Off, and High with World Lighting off.
Repeating High with disposable save folders active matched all 16 captures.
Original US Vulkan matched its prior frame at 8750 with the same text mode.
No Linux or Steam Deck runtime measurements for this follow-up.
