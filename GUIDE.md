# Champions Reborn player and developer guide

Unofficial, experimental x64 port based on [PS2 Native Recomp](https://github.com/exoteric33/ps2-native-recomp) at commit b33a00b495a58476b037090f9ff30070fd18a61c.

## Play

In list menus, multiplayer lobbies and the save/load browser, move the mouse to highlight a row, left-click to choose it and right-click to go back. Scroll to move between rows or hold Shift and scroll to adjust a value. In inventory and shops, move the mouse inside the item panel to steer the in-game pointer. Switching to a controller restores normal controller navigation. Typing a character name leaves your controller preference alone.

Prompts follow the last local input. Xbox controllers and Steam Deck controls use Xbox icons. PlayStation, Switch Pro and unknown controllers use PlayStation icons. Keyboard and mouse prompts show your bindings. Steam Input or another adapter may report a controller as an Xbox device. Switching icons never changes your bindings.

The cursor hides when you use a controller. Losing the active controller during solo gameplay pauses the game. Online sessions keep running.

The packaged launcher checks for updates at startup. If it finds a newer stable release, **Update** replaces **Play** until you install it. If the update service is unreachable, you can still play. Press F12 in game to save a PNG. Select Screenshots (F12) to open this instance's folder.

Display and Visuals save changes automatically. Hover over a graphics setting for help. Choose Performance for fewer effects, Balanced for enhanced lighting and medium shadows, or Quality for dynamic lighting and high shadows. Presets leave display settings, color adjustments, texture packs and interface preferences unchanged. Restart the game after changing Graphics API, HD texture packs or frame rate. Controls and Online still use Apply to validate your changes.

In Options > Gameplay > Camera and blocking, set Camera Combat Swivel, adjust camera rotation sensitivity (25% to 200%) or enable Toggle block. Press Block once to start blocking and again to stop. Hold to block is the default. The game remembers your last manual camera zoom.

In Options > Visual > Loot and inventory, choose whether to show Ground Item Tooltips, Loot Beams, new gear highlights and the carry weight warning. Tooltips and beams start off. Highlights and the weight warning start on.

Inventory remembers your last tab during play. New equipment has a gold tint until you highlight it. At 90% carry weight, your HUD shows your current weight and limit in gold. The warning turns red when full.

In the lobby, the crown marks the host. Choose Copy Room Code to share the code. Open chat to review up to 100 messages from this room. Scroll with the mouse wheel, Page Up / Page Down or the D-pad. Home jumps to the oldest message and End returns to live chat. Up and Down recall your own messages. Enable Chat timestamps in Options > Online to show local time.

Options > Controls lets you adjust vibration strength from 0% to 100%. Enable Mute when unfocused in Options > Audio to silence the game when switching windows. The first game window saves these preferences for both campaigns.

Download the [setup package](https://github.com/RecompStation/ChampionsReborn/releases/latest) for your platform. Extract it into a writable folder. Use the same launcher for setup, solo play, local co-op and Online Multiplayer.

| Platform | Package | Start here |
| --- | --- | --- |
| Windows x64 | Champions-Setup.zip | Run `ChampionsReborn.exe` with the .NET 10 Desktop Runtime installed. |
| Linux x86-64 | Champions-Setup-Linux.tar.gz | Run `./Champions.sh` in the extracted Champions-Reborn folder. |

Choose your own unmodified ISO, build the game and select Play. Keep the ISO available. The first build downloads tools and libraries. See the [Windows player guide](README.txt) and [Linux instructions](Linux/README.md) for controls, saves and prerequisites.

### Upgrading from 0.2.2

Download the setup for your platform manually. Both current packages exceed the old launcher's 64 MiB download limit. Back up your saves, extract the new package into a fresh writable folder and launch it from there. Choose the same ISO and rebuild. Both editions use Reborn gameplay automatically. Keep your previous installation until you have checked your saves.

For 0.3.1 upgrades, see [the upgrade notes](CHANGELOG.md).

### Experimental Champions of Norrath campaign

Return to Arms is the main supported campaign. The optional campaign has targeted tests across all five acts. A continuous playthrough through the credits remains unverified.

On the **Discs** tab, choose your required Return To Arms ISO and select **Build**. In the optional Champions of Norrath section, choose a USA or European ISO, select a language and click **Build**. The progress bar tracks verification, areas and audio. Keep both ISOs available.

For level music, build Return to Arms with the updated runner, then select Build for Champions of Norrath once. The launcher prepares the music from your own disc and reuses compatible campaign files.

After the first CON build, keep using the original launcher and keep both ISOs available. Updated launchers share `.rta-build/con-assets` in the installation folder. They can reuse compatible files from the original `engine/build/con-assets` folder and earlier updates. Windows prepares them in the first launcher window. On Linux, **Prepare on Play** means you can press **Play** without selecting **Build**.

Each RTA and CON edition pair has its own cache. **Build** reuses compatible files after a language change or a damaged file. **Rebuild** verifies the ISO and regenerates the entire campaign. **Unlink ISO** keeps the ISO, cached assets and saves. RTA works without CON.

Choose **Play** and then **Modes > player count > Campaign > Champions of Norrath** in the first launcher window. Save at an in-game savepoint. To resume, choose **Load Saved Game** and select the saved world. CON and RTA have separate campaign slots and share character progress. Secondary instances use temporary storage. Machine state snapshots remain disabled for CON. End-to-end campaign testing is ongoing.

### Online CON (experimental)

Everyone needs an updated launcher and game runner, matching gameplay updates, and a prepared CON campaign. Each player can use either US or European RTA with either US or European CON. If the launcher already shows CON as **Ready**, keep the existing assets. Each player needs only their own discs.

1. Host a multiplayer room in the primary game window. Choose **Select Mode → New Campaign → Champions of Norrath** and select the difficulty.
2. Everyone imports or creates a character. Guests with a compatible campaign join automatically. If the lobby shows No Saves, progress in that window is temporary. The host selects **Start Game**. Play continues in the existing game window.
3. When the host activates a savepoint, each player with saves enabled automatically saves a local copy with their own character. Check your own save message. If saving fails, ask the host to try again. To resume, the host creates a fresh room and chooses **Load Campaign** and the saved CON world. Live reconnect remains unverified.

### Universal saves

Activate a savepoint once and wait for **Game saved**. A new playthrough creates a slot on its first save. Later saves update just that playthrough. To keep a separate checkpoint, open **Pause → Options** and change **Next save** to **New slot** before saving in local play. Both slots share character progress.

**Continue** loads the most recently saved playable world from the current library. Use **Load Saved Game** to choose another world. To play online again, host a room and choose **Load Campaign**.

The first launcher window backs up and imports supported original and Reborn profiles from both regions automatically. Keep your old folders. Use **Load Saved Game** to resume a world. For a new campaign, choose **Import** during character creation or in the lobby to use an existing hero. The same hero shares saved character progress across campaigns and regions. Each world keeps its own quests and checkpoints. Save successfully and close the game before switching. See [Universal saves](engine/docs/universal-saves.md) for transfers, recovery and compatibility.

To delete a world in local play, highlight it in **Load Saved Game** and press **Square / Xbox X** (**F** by default). Choose **Delete save only** to keep the party available through Import. To remove a hero too, toggle their name to **DELETE HERO** before confirming. Heroes used by other saves are protected.

In local **Import**, highlight a character and press **Square / Xbox X** (**F** by default). The prompt starts on **Cancel**. Select **Delete Character** and confirm. Characters used by any save in either campaign are protected.

All online players need the updated launcher. Keep the included `project.json` and `rooms.url.txt` together.

## Disc profiles in this checkout

The launchers identify the disc by size and SHA-256. The build also checks SYSTEM.CNF and the boot executable before translation.

| Disc | Boot file | Support |
| --- | --- | --- |
| USA v2.00 NTSC | SLUS_209.73 | Existing enhancements and online rooms |
| Europe v1.01 PAL | SLES_530.39 | Experimental enhancements and online rooms with original language selection |

Use **Choose ISO** on Windows or `./Champions.sh --choose` on Linux to switch. Each disc has a separate build and shares campaign progress. Display and input preferences are shared. Both editions use the shared menu, camera, save prompt and multiplayer modifications. Rebuild existing installations after replacing setup files. Start a fresh session after updating. Custom labels are English. Updated online rooms can use the same US 2.00 simulation with either disc.

To add another verified revision, add a unique ID and game directory to [the catalog](engine/profiles.json) with the disc and boot hashes, size in bytes, languages and SYSTEM.CNF fields. Start with `patchSet` set to `original`. Never reuse US addresses without verifying the new executable. Test with `python engine/tests/rta_profiles.py` and build locally from the matching disc. Keep disc images and generated game files out of Git.

## Windows development launcher

Run `./Build-Launcher.ps1` once in PowerShell with the .NET 10 SDK to create the checkout's
`ChampionsReborn.exe`. Repeat after launcher source changes. On each game start it computes the
official gameplay fingerprint from Base, Reborn and `Content/Official`. Save edits and start a
new game session to pick them up. Gameplay changes in `Content/Expansions` still use separate
offline progress. Multiplayer peers need matching gameplay fingerprints.

## Build and publish both setup packages

Run ` .\Release.ps1 ` in PowerShell with the .NET 10 SDK and Python 3. See the [release checklist](RELEASING.md) for versioning, testing, GitHub publishing and rollback.

## Linux setup (experimental)

Maintainers need Python 3 and the .NET 10 SDK to run `python3 Linux/package_linux.py`.
Players get a self-contained online bridge and automatic local tool setup on first launch.
Extract into a fresh folder on x86-64 Linux and run `./Champions.sh`.
See [Linux instructions](Linux/README.md) for prerequisites and online play.

## Local play

Choose **Modes**, select one to four players, then choose **Campaign** or **The Arena - Co-op**. **The Arena - Competitive** appears for parties of two or more.

In Campaign and both Arena modes, choose a race and appearance, then
hover over a badge or move in four directions to preview the class and its
starting stats. The grid shows eight classes per page. Move past the last
badge to see more classes. Click or confirm to allocate points. Back resets the points and returns to
class selection. Race determines your passive, shown on the stats screen.
Existing characters keep their race and class and receive the passive
automatically when loaded or imported. This applies locally and online.
Setup adapts missing weapon stances and skill animations from your disc
to each model. Some grips and foot placements may differ between races.


### Choose a specialization

A class only shows a specialization tab when an installed pack defines one for it. The shared unlock level defaults to **30**. In the Skills menu, press **R3** (click the right stick), use the equivalent keyboard binding (**C** by default), or click **Specialize**. Browse with the directional buttons or arrows. **Review** opens a read-only tree where you can scroll and inspect skills. Use **Switch Tree** to cycle through previews and back to Class, or **Back** to compare descriptions. To commit, press Accept in the preview or click the specialization tab, then select **Choose** in the confirmation dialog. **Cancel** returns to the preview.

**The choice is permanent for that hero.** Your original class tree stays available. Each tab shows its own unspent points. You earn one specialization point per level by default, including the unlock level. Choosing later still credits those levels. Existing ranks count toward the specialization allowance. Use the same shortcut or the tabs to switch trees. You cannot learn skills exclusive to other specializations. Save normally to keep your choice. Importing that hero in the other campaign carries the choice along with their progression.

To author trees, see [Create specialization trees](ContentEditor/README.md#create-specialization-trees). Local samples in `Content/Expansions/_samples` can be enabled from the **Test packs** page. Restart the game to test with separate modified-content saves. Keep published specialization IDs, slots and class assignments stable. All players in a room need matching gameplay content.

## Import a PCSX2 campaign

Build the matching US or European disc and close PCSX2. In the first launcher
window, open **Options → Import → Choose card** and select your `.ps2` memory
card. Check the campaign, party and destination, then choose **Import selected**.
Open **Load Campaign** to resume an active campaign. For **Completed Game** saves,
start a new campaign and select **Import** on the race selection screen to use the
existing characters. Repeat the launcher import for any other slots you want.

The importer copies one whole party into the shared library and leaves your card
and previous save generations untouched. Modified content uses separate offline
progress. Use a trusted 8, 16, 32 or 64 MB card image. Folder cards, save states,
`.psu` exports and cross-region conversions are unsupported.

## Reborn gameplay

Both supported editions use Reborn with any graphics preset. Both editions use Reborn/Universal. Legacy progress stays untouched. Build each ISO once with this version. Later manifest edits only require restarting the game.

Reborn starts with the original skills and class trees. Use the [Skills editor](ContentEditor/README.md#skills) to create abilities, [edit the seven trees](ContentEditor/README.md#editing-skill-trees) or [configure a summon](ContentEditor/README.md#creating-a-summon).

Equipment tooltips compare armor, weapon damage and listed bonuses with the item in the same equipped slot. Green numbers show gains and red numbers show losses. For two damage differences, the first compares minimum damage and the second compares maximum damage.

Enable **Loot Beams** in **Visual → Loot and inventory** to mark dropped items with a column of light and rising sparks in the item name’s rarity colour. This optional effect works independently of tooltips and is off by default.

Enable **Ground Item Tooltips** under **Options → Visual → Loot and inventory** in game or on the launcher’s **Gameplay** tab to show a compact framed card above the item you can pick up. It uses the inventory icons for weight, armor and damage. The card follows the drop as the camera moves and compares equipment with what you’re wearing. The pickup prompt stays at the bottom of the screen. This is off by default.

Player installations load `Content/Reborn.pak` when Reborn gameplay starts. To restore the installed version offline, choose **Options → Gameplay → Repair content packs**. The launcher keeps changed files in a dated folder under `Content Backups` next to the launcher and leaves saves alone. In a Git checkout, repair restores the committed Base, Reborn and Official manifests and moves local expansions and uncommitted extra official pack folders into that backup. Move a test folder back to `Content/Expansions` to enable it again. A valid modified pack runs offline and stores its own saves under `Reborn/Modified/<fingerprint>/Universal`. Restore the standard pack to return to regular Reborn saves and multiplayer.

Compatible official updates keep your existing Reborn progress. When an official update removes an item, the game keeps its base item, quantity, sockets and stored bonuses. Pack-only properties such as set bonuses disappear. Removed skills return purchased points and clear their shortcuts. The game applies these changes in memory and keeps the previous save generation for recovery when you next save. Local testing saves remain separate. Pack authors can use [the content editor](ContentEditor/README.md) to promote an expansion for the next release.

The [Reborn manifest](Content/Reborn/manifest.json) starts empty. The default pack adds no items or shop offers. Reborn uses separate progress. Keep matching packs available when reopening saves. Multiplayer requires the same gameplay fingerprint on every client.

## Online Multiplayer (experimental)

Use the same updated build on every device and rebuild each selected disc. Keep both project.json and rooms.url.txt beside the launcher. To switch servers, replace the address in rooms.url.txt with a compatible operator's wss://hostname/rooms address and restart. Older launchers without project identification require a fresh setup for strict servers. Fork maintainers should follow the [independent project setup](Rooms/README.md#configure-an-independent-fork). Fresh clones have no default relay or update source. Choose **Play** on Windows or Linux. In **New Game → Online Multiplayer**, the host creates a room and shares the four-digit code privately. Set your lobby name and chat bindings in **Online** in the launcher or **Options > Online** in game. Names are unverified. Guests join with that code. In either edition’s lobby, create a character or use **Import Character** to select a saved one. Only import with trusted players. Each player saves their own character.

In **Lobby Options**, the host can set **Max Players** from 2 to 8 for either campaign. Guests automatically use the room limit. The host can start without filling the room. Arena supports up to four players.

All players use the Reborn Renderer so all eight heroes can appear. Modified packs remain offline.

US 2.00 and EU 1.01 players can join the same relay room when the service and both clients support the US 2.00 simulation. Each player uses their own disc, language and save folder. Offline play retains the original edition timing. Older edition-aware servers keep US and EU sessions separate. If you see **Different game edition**, check that everyone has rebuilt and that the service is current. Start a fresh session after updating. The separate Direct LAN option supports two players.

**Gameplay version mismatch** means the room uses different gameplay rules. Install matching gameplay updates, rebuild each local disc and start a fresh room. Graphics settings can differ.

Guests can leave and be replaced before **Start Game**. On a compatible server, the remaining players can keep playing if a guest loses connection during the campaign. In parties larger than four, the disconnected hero stays in the world with no input. Saving pauses while the game checks that the remaining players agree. If a save was interrupted, have the host activate the savepoint again after the check. If a mismatch persists or the host disconnects, start a fresh room from your last good save.

For a new online campaign, have the host import the character whose
progress you want to follow. Select the same difficulty as before.
The game starts at a hub and uses the host character's mission unlocks
at the Planar Gateway. Choosing a side and completing a mission are
separate milestones. Import does not resume a mid-level checkpoint.

Online rooms use the updated room service. All players need
the same build. Join Existing Game works for every mode. In the lobby,
use Lobby Options to create a character or open the original Import
Character screen. Lobby Info shows the room code, mode, campaign difficulty
when applicable, and each player's status. Selecting a new character
clears readiness until you finish.
The host can use Select Mode to switch between New Campaign, Load Campaign,
Arena Co-op and Arena Competitive. You can select Competitive before a guest
joins. Start Game requires at least two players in Competitive and a character
for everyone in any mode. In other modes, an updated room service lets the
host start alone and stay online.
If a solo start gets no reply after two seconds, choose Start Solo (Offline)
to close the room and continue alone. Waiting keeps the room open.
Starting locks the roster, so wait for any guests before starting.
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
Use the same updated build on every device. Load Campaign on both editions
supports the full campaign record, including saves over 64 KiB compressed.
Wait for the transfer and verification to finish before leaving the lobby.
If the connection fails, rejoin and select the host's save again.

### Save compatibility

Copy the entire `Reborn/Universal` directory with the game closed. The last ten generations are retained alongside migration backups. Unsupported versions or incompatible packs block loading. Keep an external backup before downgrading. [Recovery instructions](engine/docs/universal-saves.md#recovery).

## Developer checks

The launcher negotiates capabilities with all peers. Look for `disc loop negotiated` in `room.log`. To diagnose a USA v2.00 regression using the previous protocol, set `RTA_ORIGINAL_LOOP=0` on all devices before opening the same launcher. Clear the variable to restore defaults. Keep legacy party settings consistent across peers. Operators can [self-host the room service](Rooms/README.md).

From the repository root, build and test the service with the .NET 10 SDK.

```powershell
dotnet build Rooms -c Release
dotnet run --project Tests/RoomTests -c Release -- --rules
dotnet run --project Tests/RoomTests -c Release -- --editions
dotnet run --project Tests/RoomTests -c Release
```

For mixed two-player gameplay tests, add either `--eu-host` or `--eu-guest` to the launcher defaults test below. Run both directions in the hub, then repeat with `RTA_DISC_TRAVEL=1` and `RTA_DISC_LOOT=5` for Blood1. The updated service negotiates `champions.us200.v1.g1` and accepts `CR60` rooms only under that protocol. Setting `RTA_US_SIMULATION=0` before launching selects legacy edition-specific rooms for troubleshooting.

Run `python engine/tests/rta_import.py` to check private character removal, empty
equipment markers, spawn points and inventory validation for one to four saved players.
This test requires a C++20 compiler and no game or save files.

Pass `--large-campaign` to RoomTests to send a full incompressible world
through four relay seats. For the saved-game test, set `RTA_DISC_IMPORT`
to a disposable fixture ID and `RTA_TEST_CAMPAIGN_SLOT` to the zero-based
slot shown first by the save browser. Run RoomTests with
`--game --launcher-defaults --party-pair --host-import --load-campaign`.
To create a fresh fixture, run the pair without the import and load flags with
`RTA_DISC_BROWSER=1` and `RTA_DISC_WRITE=1`, then clear both variables. Use the printed
guest fixture ID. Create the fixture with both peers on the intended host edition
(no edition flags for US, both `--eu-host --eu-guest` for EU). Keep the same gameplay
pack throughout. Test each host with both guest editions and check that both peers
report the same restored area, difficulty, party size and tick 600 world hash.

For a single-character fixture, add `--verify-import` to compare the complete
character record received by each peer with the selected save. Include a save
from a combat area such as Blood1 to exercise enemy simulation at startup.
The test selects the first browser row. Use a one-slot copy to target a specific
save. The slot variable selects the comparison file only.
For a standalone host import omit `--load-campaign`. For a standalone guest
import omit both `--load-campaign` and `--host-import` and use a fixture from
the guest edition. Standalone imports start in the hub.

For the Vanguard regression, run `python engine/tests/rta_items.py <fixture-id>`
with a disposable US hub guest named `b`. The script runs both mixed-edition
pairings. It prepares a separate test pack with a 137-gold Dawnstrike, isolates
Rose Tonic from starter potions and checks both peers after use and resale.
The equipment check calls the disc's damage calculation and stat rebuild.
For the positive loot check, use a single-character Blood1 fixture with the
Base and the Reborn and Vanguard test fixtures. Add `--verify-gameplay` to the
Load Campaign test. It replays 1,000 eligible warmace rolls in the loaded
area using the same seeds as the hub test.

The network tests start a loopback server, exercise two through four seats,
verify per-frame input order, simulate UDP loss and check relay-only rooms.
Run `dotnet run --project Tests/RoomTests -c Release -- --launcher-modes` to check launcher defaults. For a two-player test with the same defaults, use `dotnet run --project Tests/RoomTests -c Release -- --game --party-pair --launcher-defaults` after building the Windows game with a local `engine/games/rta/disc.iso`. For an EU pair, append `--eu-host --eu-guest` and set `RTA_TEST_EU_DISC` to the European ISO path, or keep one matching European ISO under `isos/`. The four-process `--game` regression test remains available. These tests use isolated saves under `engine/games/rta/room-tests`.

Set `RTA_DISC_EQUIP=1` for the two-player launcher-defaults test to replay four equipment requests. The fourth deliberately changes an unused byte on the guest. Both peers must dispatch all four requests and verify the world through tick 2100. For Kelethin, add `--native-con --con-smoke` and set `RTA_TEST_CON_US` to the prepared US CON asset directory. Add `RTA_DISC_UPGRADE=1` to replay a purchase, a socket upgrade and a sale. The tests also check that repeated local dialogue and departure inputs are discarded while invalid peer requests are rejected. Run `RTA_DISC_EXIT=1` separately in the RTA hub to test a guest leaving. Clear the test variables afterward.

Use matching builds on all machines. When investigating a failed equip or unequip, compare the `[room] equipment rejected` lines in both players’ room logs. They identify the validation stage, reason, sender, local seat, area, tick, bag and slot. An `item-check` failure includes the received and expected item tokens. A standalone invalid local request is cancelled before transmission. A mismatch on a received command still stops the session to prevent different inventories from being saved.

Check both room logs at the same tick if a room ends. The `[room] ignored local action` entry records a cancelled request. A `[room] rejected action` entry identifies the sender, stage and position in the command batch. Bridge status 2 indicates a timeout, 3 a travel mismatch and 4 a lost link. The `connection ended` line includes the local seat, area, input number and reason.

For the test-only Reborn weapon collection, run `python engine/tests/rta_items.py <fixture>` with the ID of a disposable US hub guest save from the browser test. This prepares separate guest copies for both host directions, verifies names and drop records, samples native loot and merchant rolls and checks that Emberfang changes hands after the guest drops it.

Game tests remove their own temporary files on exit, including on failure. For a host import check, set `RTA_DISC_IMPORT` to the 32-character ID of a retained guest save fixture with a single character in slot 1 and append `--host-import` to the two-player command. It checks both peers against the saved alignment and mission flags at difficulty index 1. Guest import fixtures and screenshots requested with `RTA_DISC_SHOTS=1` remain available. Pass `--keep-artifacts` to retain the full run folder for debugging.

Windows and Linux builds keep the current compiler cache per ISO edition. Under the build lock, the builder removes superseded caches and abandoned temporary builds it can identify as its own. Unrecognized folders and installed versions in `.updates` are left alone.
Running Packaging/package.py also creates Champions-Rooms.zip when Rooms is present.

## Attribution

See [engine/LICENSE](engine/LICENSE) for the upstream MIT notice and [the player guide](README.txt) for widescreen credits. Game data is supplied locally by the player.

## Native engine development

For an offline Return to Arms renderer comparison, close the launcher first.
From the project root, run `cmd /c "set CHAMPIONS_DEV_ORIGINAL=1&& ChampionsReborn.exe"`
on Windows or `CHAMPIONS_DEV_ORIGINAL=1 ./Champions.sh` on Linux.
This process skips the multiplayer bridge and the Champions of Norrath mount.
CON terrain requires Reborn. Close the comparison launcher and launch normally
to return to Reborn. The override does not reset graphics preferences.

Champions of Norrath and Return to Arms use the Reborn Renderer for solo and online play.
**Dynamic Animations**
improves foot placement on uneven terrain and adds natural tail movement to supported characters.

Keep your ISO available. The compact asset cache uses about 444 MiB per
edition and streams large textures from the ISO. With less than 2 GiB free,
a new compact import is skipped. For a larger cache of roughly 6 GiB per
edition, enable Cache large textures on rebuild in the launcher, then
rebuild with at least 10 GiB free. To return to compact
storage, clear that option and rebuild.

Use **Visual** in the launcher or **Options > Visual** in the title and pause menus. In-game changes apply immediately and are saved to the launcher, except that Graphics API and HD texture pack changes take effect on the next start. Anti-aliasing defaults to on. Other effects are opt-in.

- **Effects quality** changes the cost of enabled effects. Low skips local GPU
  shadows and reduces reflection steps and fullscreen filter work.
- **Image and color** includes anti-aliasing, distance haze, color saturation
  and contrast. The last two show the actual increase from +10% to +50%.
  They correspond to Color Boost Level and Contrast Level in the launcher.
- **Lighting and shadows** groups lighting, shadows, contact shadows
  (ambient occlusion), soft glow (bloom) and reflections. Enhanced lighting selects the
  previous World lighting effect. Dynamic selects the local light option.
  Existing combined lighting settings persist until you change Lighting.
- **Shadows** offers Original, Low, Medium and High.
  Original disables the extra GPU shadows. Low uses one compact map.
  Medium blends two maps to extend coverage and High uses three for
  the longest reach. Existing enabled shadow settings start at Medium
  unless a level has been saved. Casters outside the submitted scene can be missing.
- **Characters** includes Foot and tail movement and Model smoothing.
  The launcher calls them Dynamic Animations and Geometry smoothing.
- **Textures and surfaces** includes HD texture packs, terrain filtering,
  surface detail, material highlights and enhanced water.
- **Loot and inventory** controls item tooltips, beams, gear highlights and weight warnings.
- **Menus and HUD** controls interface quality, size and HD interface textures.

Highlight a setting for a short explanation of what it changes.

**Geometry smoothing** is available in the launcher's
Visual settings and under Options → Visual → Characters → Model smoothing in game. It defaults
to Off. Low, Medium and High allow up to 4, 9 and 16 triangles per source
triangle on supported animated bodies. Try Low first on slower GPUs.
The effect is most visible during close-up dialogue. Distant characters use
less detail, and separate weapons, equipment, scenery and HUD geometry stay
unchanged. No texture packs or ISO changes are required.

**Reset all Visual settings** on the main Visual page restores the default graphics settings.

**Graphics API** defaults to Automatic.
Windows also offers Vulkan and Direct3D 12. Linux and Steam Deck offer Vulkan.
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
