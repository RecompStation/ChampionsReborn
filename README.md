# Champions Reborn for Windows and Linux

Unofficial, experimental x64 port based on [PS2 Native Recomp](https://github.com/exoteric33/ps2-native-recomp) at commit b33a00b495a58476b037090f9ff30070fd18a61c.

## Play

Choose PlayStation (default) or Xbox under Controls > Button icons in the launcher and select Apply controls. You can also save your controller preference in Options > Controls > Button Icons in game. Press a bound keyboard key or mouse button to show keycaps for each action's first binding (a spacebar for Space, an up arrow for Shift and a highlighted mouse button for clicks). Use the controller again to restore your chosen icons. Prompts follow local input and leave bindings unchanged.

Download the [setup package](https://github.com/RecompStation/ChampionsReborn/releases/latest) for your platform. Extract it into a writable folder. Use the same launcher for setup, solo play, local co-op and Online Multiplayer.

| Platform | Package | Start here |
| --- | --- | --- |
| Windows x64 | Champions-Setup.zip | Run `Champions.exe` with the .NET 10 Desktop Runtime installed. |
| Linux x86-64 | Champions-Setup-Linux.tar.gz | Run `./Champions.sh` in the extracted Champions-Reborn folder. |

Choose your own unmodified ISO, build the game and select Play. Keep the ISO available. The first build downloads tools and libraries. See the [Windows player guide](README.txt) and [Linux instructions](Linux/README.md) for controls, saves and prerequisites.

## Disc profiles in this checkout

The launchers identify the disc by size and SHA-256. The build also checks SYSTEM.CNF and the boot executable before translation.

| Disc | Boot file | Support |
| --- | --- | --- |
| USA v2.00 NTSC | SLUS_209.73 | Existing enhancements and online rooms |
| Europe v1.01 PAL | SLES_530.39 | Experimental enhancements and online rooms with original language selection |

Use **Choose ISO** on Windows or `./Champions.sh --choose` on Linux to switch. Each disc has a separate build, progress folder and snapshots. Existing USA saves stay in place. Display and input preferences are shared. Both editions use the shared menu, camera, save prompt and multiplayer modifications. Rebuild existing installations after replacing setup files. Start a fresh session instead of resuming an older snapshot. Custom labels are English. Use matching editions for multiplayer testing. Mixed-edition synchronization is unverified and saves are separate.

To add another verified revision, add a unique ID and game directory to [the catalog](engine/profiles.json) with the disc and boot hashes, size in bytes, languages and SYSTEM.CNF fields. Start with `patchSet` set to `original`. Never reuse US addresses without verifying the new executable. Test with `python engine/tests/rta_profiles.py` and build locally from the matching disc. Keep disc images and generated game files out of Git.

## Build and publish both setup packages

Run ` .\Release.ps1 ` in PowerShell with the .NET 10 SDK and Python 3. See the [release checklist](RELEASING.md) for versioning, testing, GitHub publishing and rollback.

## Linux setup (experimental)

Maintainers need Python 3 and the .NET 10 SDK to run `python3 Linux/package_linux.py`.
Players get a self-contained online bridge and automatic local tool setup on first launch.
Extract into a fresh folder on x86-64 Linux and run `./Champions.sh`.
See [Linux instructions](Linux/README.md) for prerequisites and online play.

## Local play

Choose **Modes**, select one to four players, then choose **Campaign** or **The Arena - Co-op**. **The Arena - Competitive** appears for parties of two or more.

In Campaign and both Arena modes, choose a race and appearance, then use
Left/Right to preview each class, its strengths, weaknesses and starting
stats. Confirm to allocate points. Back resets the points and returns to
class selection. Race determines your passive, shown on the stats screen.
Existing characters keep their race and class and receive the passive
automatically when loaded or imported. This applies locally and online.
Setup adapts missing weapon stances and skill animations from your disc
to each model. Some grips and foot placements may differ between races.


## Online Multiplayer (experimental)

Use the same build and disc edition on every device. Keep the included `rooms.url.txt` beside the launcher. In **New Game → Online Multiplayer**, the host creates a room and shares the four-digit code privately. Set your lobby name and chat bindings in **Online** in the launcher or **Options > Online** in game. Names are unverified. Guests join with that code. In the USA v2.00 lobby, create a character or use **Import Character** to select a saved one. Only import with trusted players. Each player saves their own character.

USA v2.00 uses the original online gameplay loop over the relay by default. European builds keep their existing room settings. Start a fresh session after updating. The separate Direct LAN option supports two players.

For a new USA v2.00 online campaign, have the host import the character whose
progress you want to follow. Select the same difficulty as before.
The game starts at a hub and uses the host character's mission unlocks
at the Planar Gateway. Choosing a side and completing a mission are
separate milestones. Import does not resume a mid-level checkpoint.

USA v2.00 online rooms use the updated room service. All players need
the same build. Join Existing Game works for every mode. In the lobby,
use Lobby Options to create a character or open the original Import
Character screen. Lobby Info shows the room code, mode, campaign difficulty
when applicable, and each player's status. Selecting a new character
clears readiness until you finish.
The host can use Select Mode to switch between New Campaign, Load Campaign,
Arena Co-op and Arena Competitive. Competitive requires at least two players.
Start Game becomes available when two to four players have characters.
For New Campaign, the host can use Select Difficulty to choose an unlocked
difficulty up to Champion. Adventurous is the default. Load Campaign uses
the difficulty stored in the save. Start Game takes the party directly into
either campaign. Arena keeps its own setup screens.

When an online campaign ends, the host and each guest earn the original
difficulty unlock on their own device. Save your character separately.
This unlock does not authorize any save slot writes. Secondary instances
using the same local save folder remain read-only.

Load Campaign is experimental. Host a room, then choose Select Mode > Load Campaign.
Pick a slot in the original Load Game screen. A single character is selected
automatically. For a party save, pick one of its characters. To follow the
same mission progress, use the original leader.
Guests receive the campaign automatically by default. Enable Confirm
campaign downloads in Online settings to be asked first. Only join trusted
hosts. Campaigns include game scripts that cannot be fully validated.
The game restores
the saved world and difficulty with the current party. Loading does
not install the host's save on guests' devices. Save separately as usual.
Use a spare slot while testing. Only supported campaign levels appear.
Large saves (over 64 KiB compressed) can fail to transfer.

## Developer checks

The launcher negotiates capabilities with all peers. Look for `disc loop negotiated` in `room.log` on USA v2.00. To diagnose a regression using the previous protocol, set `RTA_ORIGINAL_LOOP=0` on all devices before opening the same launcher. Clear the variable to restore defaults. Keep legacy party settings consistent across peers. Operators can [self-host the room service](Rooms/README.md).

From the repository root, build and test the service with the .NET 10 SDK.

```powershell
dotnet build Rooms -c Release
dotnet run --project RoomTests -c Release
```

The network tests start a loopback server, exercise two through four seats,
verify per-frame input order, simulate UDP loss and check relay-only rooms.
Run `dotnet run --project RoomTests -c Release -- --launcher-modes` to check launcher defaults. For a two-player test with the same defaults, use `dotnet run --project RoomTests -c Release -- --game --party-pair --launcher-defaults` after building the Windows game with a local `engine/games/rta/disc.iso`. The four-process `--game` regression test remains available. These tests use isolated saves under `engine/games/rta/room-tests`.

Game tests remove their own temporary files on exit, including on failure. For a host import check, set `RTA_DISC_IMPORT` to the 32-character ID of a retained guest save fixture with a single character in slot 1 and append `--host-import` to the two-player command. It checks both peers against the saved alignment and mission flags at difficulty index 1. Guest import fixtures and screenshots requested with `RTA_DISC_SHOTS=1` remain available. Pass `--keep-artifacts` to retain the full run folder for debugging.

Windows and Linux builds keep the current compiler cache per ISO edition. Under the build lock, the builder removes superseded caches and abandoned temporary builds it can identify as its own. Unrecognized folders and installed versions in `.updates` are left alone.
Running package.py also creates Champions-Rooms.zip when Rooms is present.

## Attribution

See [engine/LICENSE](engine/LICENSE) for the upstream MIT notice and [the player guide](README.txt) for widescreen credits. Game data is supplied locally by the player.

## Native engine development

Hybrid is the default. To try the new renderer, select Native (Experimental)
under Visual > Rendering Mode, apply the change and restart. Native animation
adds foot placement and tail motion on supported rigs.

Keep your ISO available. The compact asset cache uses about 444 MiB per
edition and streams large textures from the ISO. With less than 2 GiB free,
a new compact import is skipped. For a larger cache of roughly 6 GiB per
edition, enable Cache large textures on rebuild in the launcher, apply the
visual settings and rebuild with at least 10 GiB free. To return to compact
storage, clear that option, apply and rebuild.

See the [native engine roadmap](NATIVE-ENGINE.md#roadmap) for completed phases, remaining work and verification criteria. Phase 8 provides independent asset previews. Phase 9 adds an opt-in [native gameplay renderer](NATIVE-ENGINE.md#independent-gameplay-frames) for the supported disc profiles. The launcher still defaults to hybrid rendering.

Use **Visual** in the launcher or **Options > Visual** in the title and pause menus. Select **Apply visual** in the launcher. In-game changes apply immediately and are saved to the launcher, except that Rendering Mode and HD texture packs take effect on the next start. Edge smoothing defaults to on. Other effects are opt-in. Existing users keep their previous mesh setting.

In Native gameplay, **World lighting** adds mild directional shading based on surface
slope. **Colour boost** slightly increases brightness and saturation. Both act on
the world before the foreground HUD. **Edge smoothing** runs when the game
draws the window, so raw game frame dumps omit it. At high internal resolutions,
Native samples more of each output pixel when reducing the picture. The difference
can be subtle because downscaling already smooths edges. Hybrid keeps its original
downscaling filter. All three settings can be changed during play.

Open Options > Visual > More visual settings in game or Visual in the launcher.
Ambient occlusion darkens creases, Bloom adds glow around bright surfaces
and Distance haze softens distant scenery. All three are off by default.
Select **Scene effects** on that page for **Dynamic lighting**, **Cast shadows**,
**Reflections** and **Ground mist**. In the launcher these are on the Visual
tab. All four are experimental and off by default. Each uses the native
triangle renderer when needed and can increase CPU and memory use.
**Low-cost scene effects** reduces shadow resolution, reflection steps and
the number of lights when those effects are enabled. It is off by default.
Reflections are approximate. Native mode also applies them to supported
water surfaces. Low-cost mode reduces the work of the native fullscreen filters.
In **Native** mode, open **Scene effects > Native rendering** or use the
two Native checkboxes on the launcher's Visual tab. Both default to off.

- **Anisotropic filtering** builds mipmaps for opaque terrain and takes up to
  four samples along the longer texture footprint. Look for less shimmer on
  distant ground as you move. The difference shrinks at higher internal
  resolutions. Cutouts, characters, UI, oversized textures and textures over
  the atlas budget retain the existing filtering.
- **GPU shadows** generates a directional shadow map from the submitted world
  geometry, including posed actors, with filtered edges. It takes precedence
  over Cast shadows and works independently of Dynamic lighting. The map is
  1024 × 1024 or 512 × 512 with Low-cost scene effects. Casters outside the
  submitted scene can be missing. Reflections still use the CPU scene map.

**Reset all Visual settings** on the Scene effects page resets every Visual option.

**Rendering Mode** defaults to **Hybrid**. Choose **Native (Experimental)**
in Visual and select **Apply visual** to use the independent renderer on the next
launch. No other switches are required. In **Options > Visual**, confirm the
mode or press left or right to change it. Restart the game when prompted.
The **Hybrid geometry** setting retains your previous Native renderer preference
for Hybrid mode and has no effect on Native mode.

Hybrid geometry streams level geometry from your ISO and uses disc textures
for matching terrain and worn equipment. Dynamic lighting reads each level's
light direction and colour. Shadows and reflections can include nearby scenery
outside your view. In Hybrid mode unsupported draws use the original path. Native
animation decodes supported motion clips and skins character meshes.
Both are experimental and off by default. You can switch either one
during play. Like Native meshes, they use additional CPU time and memory.
The game still handles effects, menus and gameplay timing.

Under Visual, select an example or type an asset key and choose Preview
asset. Try world/hub or ant.lmp/ant@ant.lmp/attack1. This loads directly
from the selected ISO. Left drag to orbit, right drag to pan, scroll to
zoom, Space to pause animation, R to reset and Escape to close. The
preview builds on demand and large levels can take a while to load.

See [hybrid rendering, scene capture and asset inspection](NATIVE-ENGINE.md) for the optional developer tools, supported disc profiles and rendering comparison tests.
