# Native engine foundations

Phase 2 adds an optional native path for animated models. Phase 1 records a single frame for offline inspection. No game assets are needed in the repository. Scene capture defaults to off and requires no network service.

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
| 512 | Native renderer | Stream supported scene triangles to the compute backend |
| 1024 | Native animation | Decode motion curves and skin validated character strips |

## Phase 4 world post-processing

The compute renderer reserves 8 MiB before the contact shadow depth map in the decoded texture buffer. Each native 16-bit framebuffer address maps to a depth and colour record. Colour writes from unmarked geometry clear the tag. The game's 2x resolve copies the nearest tagged depth only when all four source pixels still match. Page bounds keep source and destination separate. The display kernel verifies the stored colour again before sampling. The result goes to display scratch only. The second display circuit overlays it afterwards.

The effects operate at native pixel spacing using the first subpixel for classification at higher scales. This can leave small gaps at silhouettes. Occlusion and glow use eight pairs of screen-space samples. Bright sprites, offscreen lights and unrecognized render targets are excluded. Haze uses projected depth, so camera distance affects its strength. The experimental PS2_GPU_HW path bypasses these effects. No disc offsets or asset replacements are required.

Run `python engine/tests/native_scene.py --effects <ISO> [<ISO> ...]` after building the matching profiles. Each run creates temporary progress, enters the hub and replays a local snapshot with the effects disabled, individually enabled and combined. The test requires a visible image change and an identical captured draw stream.

For the live profile tests, set RTA_VISUAL=479 to enable all real-time features. Build engine/tests/rta_world.cpp as a standalone C++20 test with engine/runtime/include on the include path. The US hub replay accepted 659 of 726 candidate world batches in the captured VU sample. Counts depend on the frame. The 3x geometry check compares every submitted vertex, draw order and material state with visual effects off, excluding the local mesh identifier. It is separate from the capture-on versus capture-off check.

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

Enable **Native renderer** in the launcher's Visual page or in Options > Visual > More visual settings. It works independently of Native meshes and Native animation. All three add CPU and memory overhead. Use the regular compute backend. The experimental PS2_GPU_HW path bypasses native triangle setup.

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
