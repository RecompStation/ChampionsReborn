Champions - Return to Arms | Windows x64 | Experimental build
=============================================================

Use ChampionsReborn.exe for setup, Play, local co-op and Online Multiplayer.
Return to Arms is the main supported campaign. The optional Champions of
Norrath campaign is experimental. See CHANGELOG.md for testing limits.
USA v2.00 and Europe v1.01 both use the original online gameplay loop over the
room relay. Use the same updated build on every device.

Testing multiplayer on one PC
After building once, open ChampionsReborn.exe up to four times and click Play
in each launcher. Use windowed mode and a low internal resolution to start.
Create an online room in one window and join its room code in the others.
Wait for everyone to join before starting. Switch windows to control each
player. Instance numbers identify local folders, independent of room seats.
Use the first window as host and save there. Each additional window loads
the shared progress at startup. In-game saves made in extra windows
are temporary even when the game reports success. Restart them to see newer
saves. Snapshots, settings and bindings stay in Instances/2 through Instances/4.
Older per-instance progress stays on disk and is not automatically merged.
Close games before rebuilding from the first launcher.

Getting started
1. Extract the entire Champions-Setup.zip to a short, writable folder.
   Keep that folder in place after building.
2. Run ChampionsReborn.exe. It requires the .NET 10 Desktop Runtime for Windows x64.
   https://dotnet.microsoft.com/en-us/download/dotnet/10.0
3. Choose ISO and select your own unmodified image. Accepted SHA-256 hashes
   USA v2.00 (SLUS-209.73)
   9303D09AD9DFC9943E74ED67EAEFDE54AEC9E9366F63F39B0F7EF7C0E509EA86
   Europe v1.01 (SLES-530.39)
   1DC12152039BA72B32CF43C2D8CDABE726F727F022061B8F389045FFA41689C8
   Both editions use the enhanced menus. Europe is experimental. Custom
   labels are in English. Mixed US 2.00 and EU 1.01 rooms require an
   updated room service and a rebuilt game on each device.
   Click Rebuild if you previously built the original European menus.
   Choose ISO again to switch. Both editions share saved campaigns.
   Continue a campaign with Load Saved Game.
   To use an existing hero in a new campaign, choose Import
   during character creation or in the lobby. Hero progress is shared.

4. Click Build game. Allow several minutes. Internet access is needed for
   build tools and libraries. The game is compiled locally. Your disc stays
   on your computer. Keep it in place or use Choose ISO again if moved.
   If the build fails, check launcher-build.log. Do not move the build
   folder or run two builds at once. For a new location, extract afresh.
5. Click Play to start normally. For saved progress choose Load Saved Game
   from the title screen.

Deleting saves
In the primary local window, highlight a save in Load Saved
Game and press Square / Xbox X (F by default). Delete save only keeps heroes for
Import. Toggle a hero to DELETE HERO before confirming to remove them too.
Heroes used by other saves are protected.

In local Import, highlight a character and press Square / Xbox X (F by
default). The prompt starts on Cancel. Select Delete Character and confirm.
Characters used by any save in either campaign are protected.

Visual settings
Champions of Norrath and Return to Arms use the Reborn Renderer for solo and online play.
Dynamic Animations
improves foot placement on uneven terrain and adds natural tail movement to supported characters.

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

Keep your ISO available. The compact asset cache uses about 444 MiB per
edition and streams large textures from the ISO. With less than 2 GiB free,
a new compact import is skipped. For a larger cache of roughly 6 GiB per
edition, enable Cache large textures on rebuild in the launcher, then
rebuild with at least 10 GiB free. To return to compact
storage, clear that option and rebuild.

Use Visuals in the launcher. In game, use Options >
Visual. Highlight a setting to see what it changes.

* Image and color adjusts anti-aliasing, saturation, contrast and distance haze.
* Lighting and shadows controls lighting, shadows, contact shadows,
  soft glow and reflections.
* Characters controls foot and tail movement and model smoothing.
* Textures and surfaces controls texture packs, terrain filtering,
  surface detail, material highlights and enhanced water.
* Loot and inventory controls item tooltips, beams, gear highlights and weight warnings.
* Menus and HUD adjusts interface quality, size and HD interface textures.

Contact shadows (Ambient Occlusion in the launcher)
adds contact shading at three distances. Soft bloom spreads light around bright
highlights. Effects quality Low halves the sampling directions for both.
These filters run before the foreground UI.
Graphics API changes take effect on the next launch.
Choose Automatic (default), Vulkan or Direct3D 12 on Windows. Linux and
Steam Deck offer Automatic and Vulkan.
The in-game Visual menu shows the active API in parentheses if different.
A pending change says Restart. Reset all Visual settings restores Automatic.
If the preferred device cannot start, the game tries the available fallback
and keeps your choice for next time.

The launcher uses the following names for these settings. Existing profiles start with these enhancements off.

* UI quality controls foreground graphics. Original uses the internal
  resolution. Enhanced draws at display resolution with sharper sampling.
  HD also reconstructs magnified icons, panels and bars with cubic filtering.
  Text follows UI quality. Enhanced strengthens the original bitmap lettering.
  HD uses scalable text and reconstructs outlines at display size using each disc's own atlas,
  keeping the original spacing, accents, colour and button mappings. It cannot
  recover every detail lost in the original artwork. Try HD first.
* UI scale (75% to 150%) adjusts grouped HUD elements and menu layouts.
  The layout limits enlargement to keep content on screen. Inventory including
  tooltips, movies and original fallback screens retain the original pass.
* HD UI textures enables optional replacement atlases. No pack is bundled.
  Place ui.txt and PNG files in Textures/UI under the launcher Textures
  folder. Restart after installing or changing files. Missing pages use
  original art. This setting works independently of world texture packs.
  HD UI textures also selects display output for foreground
  graphics, even when UI quality is Original.
* Normal mapping derives small surface slopes from eligible opaque textures
  at load time, caching them in memory until eviction. PBR materials
  enables roughness, metallic and specular shading on supported surfaces. Dynamic lighting is recommended.
  Effects quality Low reduces normal sampling cost. Use the original switches
  to turn either enhancement off independently.

Reborn High adds depth-aware smoothing before the HUD when Anti-aliasing
is on. Low retains presentation smoothing. Anisotropic filtering is
independent and filters eligible terrain on both quality settings.

Select Dynamic lighting and enable Distance haze
for local volumetric light and softer additive particle intersections.
Low Effects quality limits scattering to two lights, High to eight.

Optional material packs use the Textures folder with HD texture packs enabled.
Run with RTA_MATERIAL_TRACE=1 and read the [material] lines for decoded texture
keys and sizes. Create materials.tsv with one whitespace-separated row per key.
The columns are the 16-digit hex key, roughness, specular strength, metallic
fraction and normal strength. An optional sixth column sets emission
(default 0). Each property is an integer from 0 to 255. Emission makes
the surface self-lit without creating a new light source.
Example row (replace the key with one from your log)

0123456789abcdef 180 75 0 120

An optional same-size 8-bit RGB or RGBA PNG named 0123456789abcdef.png
supplies tangent X and Y in red and green, with 128 neutral. Maximum 512x512.
Without a matching PNG the engine uses generated detail where supported.
Set strength to 0 to disable detail on a material. Restart after editing.
Packs are local and make no changes to the ISO or saves.

The game still handles effects, menus and gameplay timing.


For optional HD packs, open the Textures folder from the launcher and put
textures_index.tsv and the corresponding PNGs there. Enable HD texture
packs and restart the game. No replacement artwork is bundled.

Display and controls
Open Options from the title or pause menu to choose Audio, Display,
Controls, Gameplay, Online or Visual. Use Left and Right to adjust values. Back returns
to the categories. The original controller setup is under Controls.
Reset to Default affects only the open category. Controls resets all
four in-game layouts and leaves launcher bindings alone. Display resets
brightness immediately. Select Apply Display to save the window defaults
(960 x 720, 4:3, windowed, 1x internal resolution).
In Display, select Apply Display to update the window and launcher.
Internal resolution changes live. A brief pause while the renderer rebuilds
its shaders is normal. If marked next launch, restart the game. Brightness
uses the original game slider and is saved with the game's options.
Display offers 4:3 (default), 16:9, 16:10, 21:9 and 32:9 presets.
Window resolution stays fixed when changing aspect ratio. The picture
fits inside that rectangle with black bars where needed. Changes save automatically.
Borderless fullscreen fits the selected picture shape inside the desktop.
Window sizes are physical pixels independent of Windows display scaling.
Ultrawide uses the chosen resolution's exact ratio, including 3440x1440,
3840x1600 and 5120x2160. For a 2160-pixel-high desktop, select 3840x2160
for 16:9 or 5120x2160 for ultrawide.
Wider views expand the gameplay camera. Enhanced and HD UI quality keep the HUD
groups in proportion beyond 16:9. Movies and original menus may stretch.
Restart the game if the camera retains its previous size.
Projection and inventory adjustments are based on No.47 and Switz0018's
work at https://github.com/PCSX2/pcsx2_patches/blob/main/patches/SLUS-20973_4028A55F.pnach
The 1x to 4x setting changes internal resolution. Try 1x first.
The launcher sets this scale at startup. F11 toggles fullscreen.
On Windows, RX 7900 cards prefer Vulkan at 3x and 4x with Direct3D 12
as a fallback on Automatic. The developer override PS2_GPU_BACKEND forces
one API with no fallback. Unset it to use the menu preference.
With UI quality at Original and no UI pack enabled, the Reborn Renderer
foreground follows internal resolution.
Try 2x or higher for sharper edges. Detail is limited by the original artwork.
Apply changes in Controls and Online before switching tabs. Controls maps keyboard
and mouse actions and eight physical controller buttons. Swap two entries
to keep each action assigned once. All controllers use the same layout.
Click a binding and press a key, or use a mouse button or wheel over
the highlighted button. Click elsewhere to cancel. Right-click a binding
to add another input or middle-click to clear it. Select Apply controls
to save. Esc is Start by default.
Controller menu navigation uses default buttons.

Local play
Choose Modes, select the number of players, then choose Campaign or
The Arena - Co-op. The Arena - Competitive requires two or more players.

In Campaign and both Arena modes, choose a race and appearance, then use
Left/Right to preview each class, its strengths, weaknesses and starting
stats. Confirm to allocate points. Back resets the points and returns to
class selection. Race determines your passive, shown on the stats screen.
Existing characters keep their race and class and receive the passive
automatically when loaded or imported. This applies locally and online.
Setup adapts missing weapon stances and skill animations from your disc
to each model. Some grips and foot placements may differ between races.

Connect one Windows gamepad per player before clicking Play.
The third controller activates the virtual multitap automatically.
Keyboard and mouse share Player 1 with the first gamepad. Reconnect
disconnected pads in player order to fill empty slots.

Character names
Type letters, numbers, spaces, hyphens and apostrophes directly on the
name screen. Backspace erases and Enter confirms. The on-screen keyboard
still works. Online, use matching builds on all PCs.

Online Multiplayer (experimental, 1-4 players)
Each PC needs the same build, its own disc and the updated launcher.
The official setup includes rooms.url.txt beside ChampionsReborn.exe. Leave
it in place for room codes. To use a different trusted service, replace
the file with your operator's copy and restart the launcher.

1. Online Multiplayer > Host New Game.
2. Share the four-digit code privately. Rooms have four slots on the updated service.
3. Guests choose Join Existing Game. Type four digits or paste with Ctrl+V.
   Use Backspace to correct a digit and Enter to join. On a controller,
   select pairs with Up/Down, change them with Left/Right and select Join.
4. Choose characters in the lobby. Start Game locks the roster.
5. Use the first controller or keyboard on each PC. Return to the title
   or close the game to end the room. Leaving ends the session for all.

Prompts follow the last local input. Xbox controllers and Steam Deck controls use Xbox icons. PlayStation, Switch Pro and unknown controllers use PlayStation icons. Keyboard and mouse prompts show your bindings. Steam Input or another adapter may report a controller as an Xbox device. Switching icons never changes your bindings.

The cursor hides when you use a controller. Losing the active controller during solo gameplay pauses the game. Online sessions keep running.

The installed version appears beside Champions Reborn in the header. Select What's new for release notes. Press F12 in game to save a PNG. Select Screenshots (F12) on Home to open this instance's folder.

Display and Visuals save changes automatically. Hover over a graphics setting for help. Choose Performance for fewer effects, Balanced for enhanced lighting and medium shadows, or Quality for dynamic lighting and high shadows. Presets leave display settings, color adjustments, texture packs and interface preferences unchanged. Restart the game after changing Graphics API, HD texture packs or frame rate. Controls and Online still use Apply to validate your changes.

Turn on Hold to attack in Options > Gameplay to repeat basic attacks while holding the attack button. It starts off. Release and press again after a menu or pickup.

In Options > Gameplay > Camera and blocking, set Camera Combat Swivel, adjust camera rotation sensitivity (25% to 200%) or enable Toggle block. Press Block once to start blocking and again to stop. Hold to block is the default. The game remembers your last manual camera zoom.

In Options > Visual > Loot and inventory, choose whether to show Ground Item Tooltips, Loot Beams, new gear highlights and the carry weight warning. Tooltips and beams start off. Highlights and the weight warning start on.

Tap pickup to collect equipment, or hold the pickup button for about 0.35 seconds to equip it. Normal equipment restrictions still apply. Hold L3 (Xbox LS, keyboard X by default) while comparing an item to check the second equipped weapon, ring or earring. Release to compare with the first again.

Turn on 3D inventory items under Options > Visual > Loot and inventory to preview gear in the grid. The selected model slowly turns. Items without a matching model keep their icons. Previews use the base item's artwork and may differ from equipped or custom variants.

Inventory remembers your last tab during play. New equipment flashes gold until you inspect it. Turn off Highlight new gear under Options > Visual > Loot and inventory to disable the flash. At 90% carry weight, your HUD shows your current weight and limit in gold. The warning turns red when full.

In the lobby, the crown marks the host. Choose Copy Room Code to share the code. Open chat to review up to 100 messages from this room. Scroll with the mouse wheel, Page Up / Page Down or the D-pad. Home jumps to the oldest message and End returns to live chat. Up and Down recall your own messages. Enable Chat timestamps in Options > Online to show local time.

Options > Controls lets you adjust vibration strength from 0% to 100%. Enable Mute when unfocused in Options > Audio to silence the game when switching windows. The first game window saves these preferences for both campaigns.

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

Use trusted peers. Choose Import Character to use a local
character or start a new one. Import shares the selected character with
the room. Each player saves their character separately at a checkpoint.
Extra windows on one PC still use temporary saves. After updating, start
a fresh online session.
Europe v1.01 requires the updated room service with CR50 support.
US and European players must use separate rooms.

For a new online campaign, have the host import the character whose
progress you want to follow. Select the same difficulty as before.
The game starts at a hub and uses the host character's mission unlocks
at the Planar Gateway. Choosing a side and completing a mission are
separate milestones. Import does not resume a mid-level checkpoint.

Online rooms use the updated room service. All players need
the same build. Join Existing Game works for every mode. In the lobby,
use Lobby Options to create a character or open the original Import
Character screen. Lobby Info shows the room code, mode, saved difficulty
when applicable, and each player's status. Selecting a new character
clears readiness until you finish.
The host can use Select Mode to switch between New Campaign, Load Campaign,
Arena Co-op and Arena Competitive. Competitive requires at least two players.
Start Game is available when everyone in the room has a character.
On an updated room service the host can start alone and stay online.
If a solo start gets no reply after two seconds, choose Start Solo (Offline)
to close the room and continue alone. Waiting keeps the room open.
Starting locks the roster, so wait for any guests before starting.
Confirm the selected mode together and follow the game's setup screens.

Load Campaign is experimental. Choose it when hosting or from Select Mode.
Pick a slot in the original Load Game screen. A single character is selected
automatically. For a party save, pick one of its characters. To follow the
same mission progress, use the original leader and original difficulty.
Guests receive the campaign automatically by default. Enable Confirm
campaign downloads in Online settings to be asked first. Only join trusted
hosts. Campaigns include game scripts that cannot be fully validated.
The game restores
the saved world and difficulty with the current party. Loading does
not install the host's save on guests' devices. Save separately as usual.
Use a spare slot while testing. Only supported campaign levels appear.
Use the same updated build on every device. Load Campaign on either edition
supports the full campaign record, including saves over 64 KiB compressed.
Wait for the transfer and verification to finish before leaving the lobby.
If the connection fails, rejoin and select the host's save again.

Direct LAN remains available for two PCs without a room service. Choose
Host LAN Game or Join LAN Game. Guests paste a private IP with Ctrl+V.
Only use this unencrypted mode on a trusted LAN or private VPN. Do not
forward TCP 20973 on a router.

Assigning controllers
During local play, pause and open Options > Controls > Assign controllers.
For each active player in order, press A (Cross) on their gamepad or
Enter for keyboard and mouse. Release between prompts. Each device can
be claimed once. B (Circle) or Backspace cancels without changing seats.
The new order applies after the last choice and lasts until the game
closes. If nobody claims the keyboard, it still shares Player 1.
Run assignment again after importing a character to choose a new order.

Changing a local party during play (experimental)
Save at a checkpoint before changing the party. Connect the joining pad.
Player 1 can pause and choose Import character below Options. Choose a
character from a local Return to Arms save. The new player uses the next
seat. The import option disappears at four players.
Players 2-4 can pause on their own controller and choose Drop out, then
confirm or go Back. Remaining controllers move with their characters.
Each change reloads the area from an in-memory snapshot. Temporary events
can reset. Neither action updates the original save. Save the party in a
separate slot before leaving to keep an updated copy of a guest character.
Unplugging a controller alone does not remove its character.

Optional Champions of Norrath disc

On the Discs tab, choose your required Return To Arms ISO and select Build. In the optional Champions of Norrath section, choose a USA or European ISO, select a language and click Build. The progress bar tracks verification, areas and audio. Keep both ISOs available.

For level music, build Return to Arms with the updated runner, then select Build for Champions of Norrath once. The launcher prepares the music from your own disc and reuses compatible campaign files.

After building CON, keep both ISOs available and use the original launcher.
Updates share .rta-build/con-assets by RTA and CON edition. The first
launcher window reuses compatible files from the original installation
and earlier updates. Choose ISO to return to a previously built edition.
Build reuses compatible files after a language change or a damaged file.
Rebuild verifies the ISO and regenerates the campaign. Unlink ISO keeps
the ISO, cached assets and saves. RTA works without CON.

Choose Play and then Modes > player count > Campaign > Champions of Norrath in the first launcher window. Save at an in-game savepoint. To resume, choose Load Saved Game and select the saved world. CON and RTA have separate campaign slots and share character progress. Secondary instances use temporary storage. Machine state snapshots remain disabled for CON. End-to-end campaign testing is ongoing.

Online CON (experimental)

Everyone needs an updated launcher and game runner, matching gameplay updates, and a prepared CON campaign. Each player can use either US or European RTA with either US or European CON. If the launcher already shows CON as Ready, keep the existing assets. Each player needs only their own discs.

1. Host a multiplayer room in the primary game window. Choose Select Mode > New Campaign > Champions of Norrath and select the difficulty.
2. Everyone imports or creates a character. Guests with a compatible campaign join automatically. If the lobby shows No Saves, progress in that window is temporary. The host selects Start Game. Play continues in the existing game window.
3. When the host activates a savepoint, each player with saves enabled automatically saves a local copy with their own character. Check your own save message. If saving fails, ask the host to try again. To resume, the host creates a fresh room and chooses Load Campaign and the saved CON world. Live reconnect remains unverified.

Universal saves

The first launcher window backs up and imports supported original and Reborn profiles from both regions automatically. Keep your old folders. Use Load Saved Game to resume a world. For a new campaign, choose Import during character creation or in the lobby to use an existing hero. The same hero shares saved character progress across campaigns and regions. Each world keeps its own quests and checkpoints. Save successfully and close the game before switching. See CHANGELOG.md for upgrade instructions.

Saves
Open Saves > Open save folder, or paste this path into Explorer
%USERPROFILE%\Saved Games\Champions - Return to Arms
Use Square (default left mouse button) at a savepoint. The first save
creates a slot. Later saves update the current playthrough automatically.
For a separate slot, choose Next save in the local pause menu under Options
and switch it to New slot before activating the savepoint.
Online, the host activates the savepoint for the party. Check your own
save message and ask the host to retry if saving failed.
Wait for saving to finish before quitting. The game sees a formatted card in memory.
Both editions use Reborn/Universal. The first launcher window copies older
profiles automatically and keeps backups in Reborn/Universal/Backups.
Transfer the whole Universal folder with the game closed. Keep a separate
backup of any existing destination. The latest ten writes are retained.
The compatibility interface still has the original card capacity.
Highlight Continue to preview your most recent playable world, then select it to resume. Load Saved Game lets you pick another world and shows time played on the selected save and total time for each hero across campaigns. Tracking begins with this update. Save at a checkpoint to keep the time you have played.

Select Character Statistics in the pause menu, or highlight a world in Load Saved Game and press L1 / LB (Left Shift by default). The pause menu includes your current session without saving. Use left and right to switch heroes. The overview shows each campaign's latest checkpoint, playtime and recorded difficulty clears. New statistics accumulate from saved sessions. Boss counts use recognizable boss models, and distance uses game units.

Online, changing the minimap only affects your own screen. Local co-op still shares one map.
Use the same Windows account for each session.

Sharing
Share only the original Champions-Setup.zip. Do not distribute a built
folder, ISO, extracted files, generated code, private logs or saves.
The launcher is unsigned. The package includes launcher source and the
modified MIT-licensed PS2 Native Recomp source. See engine/LICENSE.
Upstream https://github.com/exoteric33/ps2-native-recomp
Base commit b33a00b495a58476b037090f9ff30070fd18a61c
The runtime implements PS2 hardware services and dynamic translation.
This is not a complete rewrite. Game compatibility beyond the opening
area and use on other computers remain unverified. Four virtual pads
were tested through character setup. Physical four-player play is unverified.

Developers
Publish Launcher/Champions.csproj in Release with dotnet publish and
place ChampionsReborn.exe next to Build-RTA.ps1. For a manual game build,
run .\Build-RTA.ps1 -Iso 'D:\Games\YourDisc.iso' from PowerShell.
Use ChampionsReborn.exe for play so the folder-save bridge is enabled.

Updates
The launcher checks for updates on startup. When a newer stable release
is available, select Update to install it before playing. You can still
play if the service is unreachable. On Discs, select Check for updates
to retry or enable Auto-update for automatic installation on startup.
Keep launching the original ChampionsReborn.exe.
The first build with 0.1.6 creates a local cache for each ISO edition.
Rebuild and automatic updates reuse unchanged files in .rta-build. Keep
the ISO available. A new compiler or missing cache can require a full build.
Builds automatically remove superseded and failed temporary cache folders.
Use Clean rebuild to verify the disc again and regenerate game files.
The progress display estimates overall completion by stage. Compilation
shows completed Ninja tasks and an estimate for that stage only. Timings
are in launcher-build.log. Compatible translator tools and RecompEngine
are reused across editions. Game code and assets come from your own ISO.
If the packaged components do not match, the launcher builds from source.
To free compiler cache space, close all games and launchers and remove
only .rta-build/win32. Keep .rta-build/con-assets to avoid rebuilding CON.
This leaves installed games and saves intact. The next RTA build takes longer.
The first launcher keeps the current and previous working update in .updates
and removes older builds and failed attempts on startup. Close other instances
to let cleanup run. The original installation stays in place.
If you need to return to the original
installation, close the game and launcher, rename .auto-update if present,
and rename .updates/current to current.disabled.

Import a PCSX2 campaign
-----------------------
Build the matching edition, then close PCSX2. In the first launcher window,
open Options > Import > Choose card. Select a trusted .ps2 memory card, review
the party and destination, and choose Import selected. Use Load Campaign for
active campaigns. For completed games, start a new campaign and choose Import
at race selection. Imports add a library entry and leave the card untouched.
