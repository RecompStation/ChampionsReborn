# Champions Reborn for Linux (experimental)

Return to Arms is the main supported campaign. The optional Champions of
Norrath campaign is experimental. Linux and Steam Deck gameplay remain
unverified for 0.6.3.

Use the first launcher window for permanent Champions of Norrath checkpoints.
With a compatible campaign mounted, the menu reads **Champions of Norrath**.
Additional local windows use temporary progress and show **No Saves**.
If the first window still shows that warning, close all instances and start
the latest setup from a fresh folder so an older staged update cannot take over.

Target system: Ubuntu 24.04 on x86-64 with a Vulkan-capable driver. Use a
fresh writable folder on a Linux filesystem. The build downloads pinned
graphics libraries and recompiles from your own USA v2.00 or Europe v1.01 disc locally.
Use ./Champions.sh --choose to switch discs. Both editions share Saves/Reborn/Universal.
On the **Discs** tab, choose your required Return To Arms ISO and select **Build**. In the optional Champions of Norrath section, choose a USA or European ISO, select a language and click **Build**. The progress bar tracks verification, areas and audio. Keep both ISOs available.

For level music, build Return to Arms with the updated runner, then select Build for Champions of Norrath once. The launcher prepares the music from your own disc and reuses compatible campaign files.

After the first CON build, keep using the original launcher and keep both ISOs available. Updated launchers share `.rta-build/con-assets` in the installation folder. They can reuse compatible files from the original `engine/build/con-assets` folder and earlier updates. Windows prepares them in the first launcher window. On Linux, **Prepare on Play** means you can press **Play** without selecting **Build**.

Each RTA and CON edition pair has its own cache. **Build** reuses compatible files after a language change or a damaged file. **Rebuild** verifies the ISO and regenerates the entire campaign. **Unlink ISO** keeps the ISO, cached assets and saves. RTA works without CON.

For Linux command-line builds use `./Champions.sh "/path/to/rta.iso" --build-con "/path/to/con.iso"` after building RTA. Use `./Champions.sh --forget-con` to unlink CON.

Choose **Play** and then **Modes > player count > Campaign > Champions of Norrath** in the first launcher window. Save at an in-game savepoint. To resume, choose **Load Saved Game** and select the saved world. CON and RTA have separate campaign slots and share character progress. Secondary instances use temporary storage. Machine state snapshots remain disabled for CON. End-to-end campaign testing is ongoing.

In the primary local window, highlight a save in **Save Game** or **Load Saved Game** and press **Square / Xbox X** (**F** by default). Choose **Delete save only** to keep heroes for Import. Toggle a hero to **DELETE HERO** before confirming to remove them too. Heroes used by other saves are protected.

In local **Import**, highlight a character and press **Square / Xbox X** (**F** by default). The prompt starts on **Cancel**. Select **Delete Character** and confirm. Characters used by any save in either campaign are protected.

For upgrades, see CHANGELOG.md. Use Import to start a new game with a saved hero.
Older profiles are backed up on migration. Transfer the whole Universal folder
with the game closed and back up any existing destination first.
Both editions include the enhanced menus, camera patches and Online Multiplayer
rooms. Run ./Champions.sh --rebuild after replacing an older setup. European
support is experimental. Use matching gameplay updates for multiplayer.

On the **Discs** tab, choose English, French, German or Spanish for CON subtitles and item names. The preview reads text from your disc. Missing entries fall back to English. Voice playback stays in English. Different players can use different languages in one room.

### Online CON (experimental)

Everyone needs an updated launcher and game runner, matching gameplay updates, and a prepared CON campaign. Each player can use either US or European RTA with either US or European CON. If the launcher already shows CON as **Ready**, keep the existing assets. Each player needs only their own discs.

1. Host a multiplayer room in the primary game window. Choose **Select Mode → New Campaign → Champions of Norrath** and select the difficulty.
2. Everyone imports or creates a character. Guests with a compatible campaign join automatically. If the lobby shows No Saves, progress in that window is temporary. The host selects **Start Game**. Play continues in the existing game window.
3. When the host saves, each guest with saves enabled can confirm a separate local checkpoint for solo play. Leave a free CON slot for the first guest save. Wait for everyone to finish saving before continuing. To resume, the host creates a fresh room and chooses **Load Campaign** and the saved CON world. Live reconnect remains unverified.

Keep the ISO in place after building. No Wine or Windows installation is needed.

The release sets up a private Linux compiler, Python, Tk, SDL and build tools
on first launch. Allow about 420 MB of tool downloads and several GB of free
space for the tools and game build. Use a normal user account. Bash, curl,
sha256sum, flock, standard Linux utilities, glibc 2.35 or newer and working
graphics drivers must be available. No sudo or changes to system packages
are required on a desktop with these prerequisites.

Tools live under `$XDG_DATA_HOME/ChampionsReborn/Tools` (default
`~/.local/share/ChampionsReborn/Tools`). The launcher verifies micromamba
and uses the conda-forge URLs and SHA-256 hashes in Linux/tools.lock.
Updates reuse the same tools while that list stays unchanged. Run
`./Champions.sh --check-tools` to install and test them without an ISO.
For an existing complete development environment use
`RTA_SYSTEM_TOOLS=1 ./Champions.sh` to skip the download.

### Launcher

Open `./Champions.sh` from the desktop. **Discs** handles setup, builds
and updates. After setup, **Home** opens with Play, Screenshots and quick
settings for display mode, window resolution and frame rate. These settings
are shared with **Options > Display**.

Resize or maximize the window to see more of the selected Options category.
The scroll bar disappears when all settings fit. Apply and Reset stay
visible below the list. **What's new** shows recent release notes or just
releases newer than your installed version. The launcher keeps a local
copy for offline reading.

Themes lets you preview six landscapes, show or hide characters and
randomise the scene at startup. The artwork ships with the launcher.
Your choice is stored in `theme.json` under the launcher data directory,
separately from game settings and saves.

### Steam Deck and Steam Controller

Opening Champions.sh directly requests SDL's Steam Controller and Steam Deck
drivers unless you have set your own SDL overrides. On a Deck using Steam's
default Desktop Mode controls, hold the Menu button (three lines) until
Steam shows Gamepad mode. Hold it again to return to desktop controls.
If Steam already manages the device, you can launch through Steam instead.

For Steam Input, add Champions.sh as a non-Steam game and use a Gamepad
layout. Bind movement to the left joystick and keep the D-pad separate.
With default controls Y sends Triangle (Import), A sends Cross (confirm).
Desktop layouts can also send arrow keys, mouse clicks and Enter.

When a controller is detected, the Linux launcher keeps keyboard and mouse
gameplay actions off that controller by default. Keyboard-only play, separate
local keyboard seats, typing and shortcuts are still available. To share
player one again, enable "Mix keyboard and mouse with gamepad" in Controls
and apply. If no gamepad is detected, Steam may be sending only desktop keys.

For troubleshooting, enable "Log controller input" in Controls and apply.
Reproduce the issue just after starting the game, then close it and disable
logging. The first 4,000 controller log lines are kept in controller.log in
the ChampionsReborn data folder, replaced on the next logged run. Check for
"port 1 input source: controller only", left stick movement without
buttons, and Triangle alone on Y. "keyboard/mouse only" means the game
has no controller in that seat. Switch layouts and check the log again. The log records game actions, not typed text.

From the extracted Champions-Reborn folder:

    ./Champions.sh

For multiplayer tests, build once and run `./Champions.sh` in up to eight
terminals. Select **Play** in each window. Host in the first window and
join by room code in the others before starting. Focus a window to control
it. Additional windows use `Instances/2` through `Instances/8` inside the
data directory for their own settings and logs. They can import shared
heroes but their session saves are temporary. Only the first window on
each device saves permanently.
Close games before rebuilding.

Build progress shows approximate overall completion, elapsed time and
a compiler task count with an estimate for the current stage. Native Linux
packages can include matching translator tools and RecompEngine. Packages
made on Windows build them locally on Linux. Compatible tools and engine
builds can be reused between editions. Game data stays separate.

Choose the ISO on first launch. You can also supply it explicitly:

    ./Champions.sh "/path/to/your disc.iso"

Run the same launcher for future sessions. Options include --choose,
--build-only, --rebuild and --offline. Use --rebuild after an
update. Use Options > Display in game.
Opening Champions.sh without arguments shows the graphical launcher.
The first setup uses Zenity or a terminal such as Konsole while the
private Python and Tk download. Choose an ISO on Discs and press Build game.
The launcher shows build progress and returns when you quit the game.
Use --play to launch directly. Existing command-line options still run directly.
If setup fails, check setup.log or launcher.log in the data folder.

Saves and preferences live in ~/.local/share/ChampionsReborn
(or under XDG_DATA_HOME). Keep the Linux and Windows build trees separate.

Prompts follow the last local input. Xbox controllers and Steam Deck controls use Xbox icons. PlayStation, Switch Pro and unknown controllers use PlayStation icons. Keyboard and mouse prompts show your bindings. Steam Input or another adapter may report a controller as an Xbox device. Switching icons never changes your bindings.

The cursor hides when you use a controller. Losing the active controller during solo gameplay pauses the game. Online sessions keep running.

The installed version appears beside the Champions Reborn logo. Check for updates to see whether a newer release is available. Press F12 in game to save a PNG. Select Screenshots (F12) on Home to open this instance's folder.

Display and Visuals save changes automatically. Hover over a graphics setting for help. Choose Performance for fewer effects, Balanced for enhanced lighting and medium shadows, or Quality for dynamic lighting and high shadows. Presets leave display settings, color adjustments, texture packs and interface preferences unchanged. Restart the game after changing Graphics API, HD texture packs or frame rate. Controls and Online still use Apply to validate your changes.

In Options > Gameplay > Camera and blocking, set Camera Combat Swivel, adjust camera rotation sensitivity (25% to 200%) or enable Toggle block. Press Block once to start blocking and again to stop. Hold to block is the default. The game remembers your last manual camera zoom.

In Options > Visual > Loot and inventory, choose whether to show Ground Item Tooltips, Loot Beams, new gear highlights and the carry weight warning. Tooltips and beams start off. Highlights and the weight warning start on.

Inventory remembers your last tab during play. New equipment has a gold tint until you highlight it. At 90% carry weight, your HUD shows your current weight and limit in gold. The warning turns red when full.

In the lobby, the crown marks the host. Choose Copy Room Code to share the code. Open chat to review up to 100 messages from this room. Scroll with the mouse wheel, Page Up / Page Down or the D-pad. Home jumps to the oldest message and End returns to live chat. Up and Down recall your own messages. Enable Chat timestamps in Options > Online to show local time.

Options > Controls lets you adjust vibration strength from 0% to 100%. Enable Mute when unfocused in Options > Audio to silence the game when switching windows. The first game window saves these preferences for both campaigns.

Champions of Norrath and Return to Arms use the Reborn Renderer for solo and online play.
Adjust lighting, colour and anti-aliasing under Visuals.
Color Boost Level
and Contrast Level each offer Off and levels 1–5 in 10% steps up to 50%. Options > Visual in
the game updates the same settings. F2 also changes edge smoothing.

Find **Geometry smoothing** under Visual in the launcher
and Options > Visual > Characters > Model smoothing in game. Off is the default. Low, Medium and
High progressively raise the detail limit on nearby animated bodies.
The renderer reduces detail at a distance. Start with Low on handhelds.

Under Options > Visual, highlight a setting to see what it changes.
Image and color includes saturation, contrast, anti-aliasing and distance haze.
Lighting and shadows includes contact shadows (ambient occlusion), soft glow
(bloom) and reflections. Look in Textures and surfaces for texture packs,
terrain filtering, surface detail, material highlights and enhanced water.
Menus and HUD controls interface quality, size and HD interface textures.
These settings are also on the Visual tab in the launcher. Reborn Renderer
offers Original (no additional GPU shadows), Low (one map), Medium (two
blended maps) and High (three blended maps). Existing enabled shadows
start at Medium.
Low Effects quality skips local GPU shadows and reduces reflection steps
and the number of lights.
Reflections are approximate. They also apply to supported
water surfaces. Low-cost mode reduces the work of the native fullscreen filters.
**Reset all Visual settings** on the Scene effects page resets every Visual option.

The default compact cache uses about 444 MiB per edition. Keep the ISO available.
With less than 2 GiB free the build skips compact conversion and streams from
the ISO. For an optional cache of roughly 6 GiB per edition, enable **Cache
large textures on rebuild** in **Visuals** and use
**Rebuild** with at least 10 GiB free. Clear the box and rebuild to
return to compact storage. **Dynamic Animations** improves foot placement on
uneven terrain and adds natural tail movement to supported characters in both campaigns.

**Graphics API** defaults to Automatic.
Linux and Steam Deck also offer Vulkan. Direct3D 12 is Windows-only.
Choose it in the launcher or change the preference in the in-game Visual menu.
Restart the game to switch. The menu shows the running API when it differs
from the preference. A startup fallback leaves the saved choice intact.
Unset the strict PS2_GPU_BACKEND override to use the selector.

Under Display > Display mode, choose Fullscreen to request the selected
resolution from your monitor. If unavailable, the game switches to Borderless
Fullscreen, which uses the desktop resolution. Borderless Windowed removes
the frame at the selected window size. Windowed keeps a resizable frame
and fits inside the usable desktop. F11 switches between the last windowed
and fullscreen modes you used in this session.

Open Display > Frame rate in the launcher
or in game. Choose Original timing (default), a fixed target of 90, 120,
144, 165 or 240 FPS, or Uncapped to remove the renderer's frame limit.
Restart the game to use the new frame rate.
Higher targets interpolate supported camera and character motion. Gameplay
keeps its original timing. Actual frame rates depend on hardware and scene.

Enable **PBR materials** in the launcher or **Material highlights** under
Visual > Textures and surfaces in game for richer highlights on supported surfaces. This reuses the old
Surface materials preference. Normal mapping and Reflections remain separate.
Try Medium shadows first. Choose High for more detail near the camera
and longer shadow coverage. Dynamic lighting with High Effects quality
can add a 512 x 512 local shadow where a stable light qualifies.
Both disc editions work without an extra material pack.
Enhanced water keeps the original lava map colour and ripple motion without
applying clear-water refraction or shoreline foam to that map.

For smoother silhouettes in Reborn, enable **Anti-aliasing** with **Effects
quality** set to High. Low keeps presentation smoothing only. **Anisotropic
filtering** reduces shimmer on eligible terrain at either quality level.
Turn it off separately to reduce texture sampling cost.

For softer fire particles and local volumetric light, select **Dynamic**
under Lighting and turn on **Distance haze**. High
integrates up to eight nearby lights per pixel, Low up to two. The effect
is intentionally subtle and depends on the scene. Turn Distance haze off
to keep dynamic surface lighting alone. Existing profiles with both options
enabled get the new effect automatically.

**Reflections** adds screen-space reflections on supported
glossy surfaces, keeping the environment estimate when rays leave the view.
**Enhanced water** uses the game's ripple grid for highlights, refraction,
depth-dependent colour and soft edges. Enable both to reflect nearby objects
in water. **Effects quality** on High adds foam on disturbed shallow edges.
Low skips foam and reduces reflection sampling. Both switches are on the launcher's
Visual page. In game, find Reflections under Lighting and shadows and
Enhanced water under Textures and surfaces.
Water requires a supported ripple surface. Painted water and movies are unchanged.

Dynamic lighting reads each level's light direction and colour.
Shadows and reflections can include nearby scenery outside your view.

Under Visual, select an example or type an asset key and choose Preview
asset. Try world/hub or ant.lmp/ant@ant.lmp/attack1. This loads directly
from the selected ISO. Left drag to orbit, right drag to pan, scroll to
zoom, Space to pause animation, R to reset and Escape to close. The
preview builds on demand and large levels can take a while to load.

For optional HD textures, enable HD texture packs and put textures_index.tsv
and the referenced PNG files in the Textures folder shown on that page.
Restart the game to load the pack. No replacement artwork is bundled.

In Online, set your profile name and both chat bindings, then apply changes.
In game, use Options > Online. Select Profile and type a name using the
keyboard. Enter saves and Escape cancels. Names have 1-10 characters
(A-Z, digits, spaces, hyphens or underscores) and appear in the next lobby.
Names are self-selected. Only start with people you expect.
Changes made in game are available in the launcher after you quit.
During online gameplay, press F6 or hold Select (Back/View) and promptly
press Y to start chat by default. Use the keyboard to type. Enter sends it,
Backspace edits and Esc cancels. While typing, keyboard shortcuts and
gameplay keys are suspended. The original chat accepts up to 121 printable
ASCII characters. The port filters out the percent sign.

For local play, choose Modes, then the number of players. Campaign and
The Arena - Co-op support solo play. The Arena - Competitive requires
at least two players.

In Campaign and both Arena modes, choose a race and appearance, then use
Left/Right to preview each class, its strengths, weaknesses and starting
stats. Confirm to allocate points. Back resets the points and returns to
class selection. Race determines your passive, shown on the stats screen.
Existing characters keep their race and class and receive the passive
automatically when loaded or imported. This applies locally and online.
Setup adapts missing weapon stances and skill animations from your disc
to each model. Some grips and foot placements may differ between races.


For Online Multiplayer start ./Champions.sh without --offline. The release includes
a self-contained .NET bridge. Source checkouts can build it with the .NET 10 SDK. Running ps2run directly skips it.
Keep the operator's project.json and rooms.url.txt beside Champions.sh. To change servers, edit the single wss://hostname/rooms address and restart. A fresh clone has neither file. Use Git for checkout updates. Packaged updates require a configured GitHub repository with a matching project identity.
The Linux packager includes the file when present in the project root. Match game builds and use separate test saves.
Use the same ./Champions.sh launcher for setup and every play mode.
Choose **Play**, then **Online Multiplayer**. Create a room or join by
room code. Use matching game builds. US 2.00 and EU 1.01 can share a
room on the updated service. In **Lobby Options** the host can change
**Max Players** from 2 to 8 for either campaign. Guests adopt the
limit automatically. Create a character or import a saved one.
Import shares that character with the room. Each player saves
separately at a checkpoint.

For a new RTA campaign, have the host import the character whose
progress you want to follow. Select the same difficulty as before.
The game starts at a hub and uses the host character's mission unlocks
at the Planar Gateway. Choosing a side and completing a mission are
separate milestones. Import does not resume a mid-level checkpoint.

Join Existing Game works for every mode. In the lobby,
use Lobby Options to create a character or open the original Import
Character screen. Lobby Info shows the room code, mode, campaign difficulty
when applicable, and each player's status. Selecting a new character
clears readiness until you finish.
The host can use Select Mode to switch between New Campaign, Load Campaign,
Arena Co-op and Arena Competitive. Competitive requires at least two players.
Campaigns can start once everyone present has a character. The host can
start alone. Open seats close when the campaign starts. Arena supports
up to four players.
For New Campaign, the host can use Select Difficulty to choose an unlocked
difficulty up to Champion. Adventurous is the default. Load Campaign uses
the difficulty stored in the save. Start Game takes the party directly into
either campaign. Arena keeps its own setup screens.

When an online campaign ends, the host and each guest earn the original
difficulty unlock on their own device. Save your character separately.
This unlock does not authorize any save slot writes. Secondary instances
using the same local save folder remain read-only.

If a guest loses connection, the remaining players can continue on a
compatible service. Saving pauses until their character data matches.
If a save was interrupted, reopen the save screen after that check.
If the host loses connection permanently, start a new room from your
last good save.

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
Use the same updated build on every device. Load Campaign on USA v2.00
supports the full campaign record, including saves over 64 KiB compressed.
Wait for the transfer and verification to finish before leaving the lobby.
If the connection fails, rejoin and select the host's save again.

## Updates

Run ./Champions.sh --update to install a newer stable version. Enable
Auto-update on the Discs tab or run ./Champions.sh --auto-update on.
The packaged launcher checks for a newer stable release at startup.
When one is available, Update replaces Play until installation succeeds.
With Auto-update enabled and a saved Return to Arms ISO, the first window
installs the release and reopens automatically. Use --auto-update off to
disable automatic installation. You can play if the service is unreachable.
Offline mode skips automatic checks.
Keep launching the original script and keep your ISO available. On startup
the first launcher keeps the current and previous working update in .updates
and removes older builds and failed attempts. Close other instances to let
cleanup run. The original installation stays in place.
The first build with 0.1.6 creates a local
cache per ISO edition in .rta-build. Updates and --rebuild reuse unchanged
files. A new compiler or missing cache can require a full build.
Builds automatically remove superseded and failed temporary cache folders.
Use ./Champions.sh --clean-rebuild to start fresh. To reclaim cache space,
close games and launchers and remove only .rta-build/linux. Keep
.rta-build/con-assets to avoid rebuilding CON. Installed games and saves
stay in place. The next RTA build takes longer.

Import a PCSX2 campaign
-----------------------
Build the matching edition, then close PCSX2. In the first launcher window,
open Options > Import > Choose card. Select a trusted .ps2 memory card, review
the party and destination, and choose Import selected. Use Load Campaign for
active campaigns. For completed games, start a new campaign and choose Import
at race selection. Imports add a library entry and leave the card untouched.
