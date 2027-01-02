# Champions Reborn 0.6.4

## Improvements

- **Preview saved heroes before importing.** In local play, choose **Import Character** from the pause menu to see each hero’s portrait and stats. You can also use the mouse to select a hero from the list here or during character creation.
- **Find launcher controls on Home.** Play, Update, Screenshots and Auto-update are now grouped on **Home**, alongside a new **Discord** button. Use **Discs** to set up or rebuild your campaigns.

## Bug Fixes

- **Character Creation:** Canceling import during character creation no longer brings you back to difficulty selection.
- **Keep explored areas on the map.** Returning to an area during the same session now preserves the paths you uncovered. A different layout starts with a fresh map.
- **Return through the right tunnel.** In offline Champions of Norrath games, heading straight back from a goblin tunnel now brings you out near the entrance you used in Lesser Faydark. Thanks to Phil for reporting the issue and giving me a lead on a fix!
- **See your hero’s equipment and colors correctly.** The inventory preview now uses smoother lighting and better matches your armor, hair and beard colors.

## Important Notices

- **Updating from 0.6.3.** Select **Update** on Home and keep your Return to Arms ISO available. If you play Champions of Norrath, keep both ISOs available while the launcher refreshes the campaign files. You can continue using your existing saves.
- **Playing online.** Update everyone in the room to 0.6.4 before playing together.

# Champions Reborn 0.6.3

## New Features

- **Character Creation overhaul.** Race selection has been overhauled and class selection shows correct starter weapon.
- **Reworked launcher.** The launcher has been modernized and includes patch notes. A dot marks unread notes, and a saved copy stays available offline.

## Improvements

- **Save in the background.** Checkpoint saves now write to disk while you play. Wait for **Game saved** before quitting.

## Bug Fixes

- **Character animations.** Heroes who could freeze during character creation now keep moving and play their introduction when selected.
- **Inventory transitions.** Opening and closing the inventory now fades through black without flashing the game world behind your character.

## Multiplayer

- **Wait for your own save confirmation.** The host starts the save for the party. Each player now sees **Checkpoint saved** only after their own save finishes. If anyone sees a failure message, try again at the checkpoint.

## Important Notices

- **Upgrading from 0.6.2.** Select **Check for updates** and keep your Return to Arms ISO available for the rebuild. If you play Champions of Norrath, keep both ISOs available. You can continue using your existing saves.
- **Future updates are required.** Starting with 0.6.3, the launcher checks for stable releases at startup. When it finds one, **Update** replaces **Play** until installation succeeds. Use the first launcher window to update. You can still play if the update service is unreachable.

# Champions Reborn 0.6.2

- **Preview armor on the right character.** The inventory grid and selected item now use the armor model for the current character’s body type. If that fit is unavailable, the original icon stays visible.
- **See every angle.** Selected 3D items now turn a full 360° every five seconds. Thin blades keep their 3D preview when they turn edge-on, preventing a flash of the original icon.

Use **Check for updates** and keep your ISOs available for the rebuild. Enable **3D inventory items** under **Options → Visual → Loot and inventory**. This update leaves saves and multiplayer rules unchanged.

Linux support is experimental. Linux and Steam Deck gameplay remain unverified.

# Champions Reborn 0.6.1

- **Vote to skip cutscenes.** Each connected player presses Start once per skippable scene. The host skips only when everyone agrees. Interactive dialogue is unchanged. Large skips now send more compact updates to prevent input sync failures.
- **Change your own settings online.** Open **Pause → Options** to adjust camera sensitivity, blocking, Hold to attack, vibration, background muting, chat timestamps and loot and inventory preferences. The room keeps playing.
- **Recover from a multiplayer freeze.** The game can now recover a missed drawing notification when opening the level-up points menu.
- **See missing chests and scenery.** Fixed rendering issues that could leave props and parts of walls invisible while they still blocked movement or offered an interaction.

Use **Check for updates** and keep your ISOs available for the rebuild. Update everyone in the room to 0.6.1 before playing together, especially when skipping cutscenes.

Multiplayer options were tested in two- and eight-player local rooms across US and European editions of both campaigns. Linux support is experimental. Linux and Steam Deck gameplay remain unverified.

# Champions Reborn 0.6.0

- **Save and resume faster.** Activate a savepoint once. The first save creates a slot and later saves update only that playthrough. In local play, choose **Pause → Options → Next save → New slot** for a separate checkpoint. Online, the host saves for the party. Each player should wait for their own **Game saved** message.
- **Continue** previews and resumes your latest playable world. Open **Character Statistics** from the pause menu to see playtime, campaign checkpoints and recorded difficulty clears. New statistics start tracking with this update.
- **Manage equipment.** Tap pickup to collect gear or hold to equip it. Compare both hands, return to your last inventory tab and see a warning near the weight limit. Under **Options → Visual → Loot and inventory**, you can turn off the gold flash for new gear or enable rotating 3D item previews. Previews use base models and keep icons for items without a model.
- **Adjust controls.** Controller prompts now follow the device in use. Gameplay options include Hold to attack, Toggle block and camera sensitivity. You can also adjust vibration and mute the game when switching windows.
- **Play together.** Copy the room code, spot the host by the crown and scroll through chat history with optional timestamps. Changing the minimap now affects only your view.
- **Set up your game.** The launcher adds graphics presets, automatic saving for display and visual settings, and a shortcut to F12 screenshots.

Use **Check for updates** and let the launcher rebuild if prompted. Keep your ISOs available and update everyone before joining a room. Back up your Universal save folder before upgrading. Separate checkpoints still share hero progress.

Linux support remains experimental. Setup checks do not verify gameplay on Linux or Steam Deck.

# Champions Reborn 0.5.0

- Host online parties of up to eight in Return to Arms and Champions of Norrath through **Play**. Set **Max Players** in the lobby. Guests automatically use the room size, and the host can start alone.
- Larger parties get a compact HUD and distinct player colours. The host coordinates combat, loot and quest events, with improved recovery when a guest disconnects.
- Both campaigns now use the Reborn Renderer. Choose Fullscreen, Borderless Fullscreen, Borderless Windowed or Windowed under **Display**, or try the new Uncapped frame rate option. This release also improves asset loading, combat and rendering performance.
- The redesigned Reborn Editor adds tabs, saved searches, side-by-side comparisons and batch editing. Content packs can add class specializations with their own points and unlock level. Each hero's choice is permanent and their original class tree stays available.

Before playing together, everyone should use **Check for updates** and let the launcher rebuild if prompted. Keep your ISOs available and use matching gameplay packs. Back up heroes before trying specialization packs.

Linux support remains experimental. Automated setup checks do not verify gameplay on Linux or Steam Deck.

# Champions Reborn 0.4.8

- Fixed multiplayer disconnects during equipment changes, merchant purchases and gem upgrades in both campaigns. Players can now use the same item even when unused data differs between machines.
- Repeated exit requests and late dialogue confirmations are ignored locally. The game also waits longer for the launcher to finish area transitions. New notices and room logs help distinguish a timeout, a lost connection and a synchronization failure.
- Fixed invisible weapons, including the High Elf Wizard's starting weapon, when a character model lacks the expected weapon attachment.
- Windows and Linux launchers now clean up older updates and failed attempts on startup, keeping the current and previous working versions. The original installation stays in place.

Use **Check for updates** on every player's launcher before playing together. Keep your ISOs available and let the launcher rebuild when prompted. Close extra launcher instances so cleanup can run. The Universal Save format is unchanged.

Champions of Norrath remains experimental. Local multiplayer tests on Windows covered both campaigns in US and European editions, plus mixed-region travel, combat and loot in Return to Arms. Separate PCs, native Linux gameplay and Steam Deck gameplay remain unverified for this patch.

# Champions Reborn 0.4.7

- Gate Scrolls in Champions of Norrath now use the original three rotating layers, texture and fade timing from Return to Arms. The surrounding level stays visible during the cast.
- Fixed large gaps between sentences in HD text, including the Gate Scroll hint in Return to Arms. Save screen columns keep their original spacing.

Use **Check for updates** in the launcher. The Universal Save format is unchanged. Everyone in a multiplayer room should use the same version.

Champions of Norrath remains experimental. Gate Scrolls were tested on Windows with the US and European editions. HD spacing was checked with both editions’ fonts. The exact hint popup still needs visual confirmation in-game. Native Linux and Steam Deck gameplay remain unverified for this version.

# Champions Reborn 0.4.6

- In both campaigns, **Overwrite** now updates only the selected save slot. **New Save** still creates a separate entry. Any duplicates from earlier versions remain available.
- In Champions of Norrath, the surrounding level stays visible while casting a Gate Scroll and fades with the rest of the scene when opening the inventory.
- Fixed a hairstyle that could float behind a female High Elf when changing hair colour during character creation.

Use **Check for updates** in the launcher. The Universal Save format is unchanged. Heroes still share progression across saves, while each save keeps its own campaign progress and checkpoint. Everyone in a multiplayer room should use the same version.

Return to Arms remains the main supported campaign. Champions of Norrath is experimental. Gate Scroll and inventory transitions were tested on Windows with the US and European editions. Native Linux and Steam Deck gameplay remain unverified for this version.

# Champions Reborn 0.4.5

- Added **Delete Character** to the local **Import** screen. Highlight a character and press **Square / Xbox X** or **F** on the keyboard. The confirmation starts on **Cancel**. Characters used by a save or checkpoint in either campaign are protected.
- Champions of Norrath now reuses compatible campaign files after launcher updates on Windows and Linux. If files are missing or damaged, use **Build** to reuse what is still valid. **Rebuild** regenerates the entire campaign.

The Universal Save format is unchanged. Everyone in a multiplayer room should use the same version.

Return to Arms remains the main supported campaign. Champions of Norrath is experimental. The Import changes were tested on Windows with the US and European editions. Native Linux and Steam Deck gameplay remain unverified for this version.

# Champions Reborn 0.4.4

- Fixed **Auto-update** on Linux and Steam Deck. With Auto-update enabled and the saved Return to Arms ISO available, the first launcher window now checks for updates when it opens. You no longer need to press Play.
- After installing a newer stable release, the launcher reopens automatically. If the check fails, you can keep playing the current build or retry with **Check for updates**.

## Updating from 0.4.3 or earlier

On Linux and Steam Deck, use **Check for updates** once to install 0.4.4, then reopen the original **Champions.sh**. Leave **Auto-update** enabled for future releases.

The Universal Save format is unchanged. Everyone in a multiplayer room should use the same version.

Return to Arms remains the main supported campaign. Champions of Norrath is experimental. Native Linux and Steam Deck gameplay remain unverified for this version.

# Champions Reborn 0.4.3

- Fixed a Linux launcher error that could show `'__tk__messagebox'` when an update finished or another dialog opened. The background animation now pauses while the dialog has focus.
- Reduced the Windows and Linux setup downloads by removing developer tests and unrelated tools.

## Updating from 0.4.1 or 0.4.2

Close the game and back up your saves and settings before updating. On Linux and Steam Deck, the old launcher can still show the popup during this update. If the status says **Installed v0.4.3**, dismiss the dialogs and reopen the original **Champions.sh**. Check that the launcher shows **0.4.3**.

The Universal Save format is unchanged. All players in a multiplayer room should use the same version.

Return to Arms remains the main supported campaign. Champions of Norrath is experimental. Native Linux and Steam Deck gameplay remain unverified for this version.

# Champions Reborn 0.4.2

- Restored save deletion in **Save Game** and **Load Saved Game**. In the primary window during local play, highlight a save and press **Square** on PlayStation, **X** on Xbox or **F** on keyboard by default.
- Choose **Delete save only** to keep the heroes available through Import. To remove a hero too, toggle their name to **DELETE HERO** before confirming. Heroes still used by another save are protected. The confirmation opens on **Cancel**.
- Updated in-game player selection, controller warnings, startup, save and load messages, and legacy network prompts for both US and European editions. The changes cover English, French, German and Spanish.

## Updating from 0.4.1

Close the game and back up your saves and settings. Install the update and rebuild Return to Arms to apply the in-game changes. Use the same version for everyone in a multiplayer room. The Universal Save format is unchanged.

Return to Arms remains the main supported campaign. Champions of Norrath is experimental. Linux and Steam Deck gameplay remain unverified for this version.

# Champions Reborn 0.4.1

- Restored stereo background music in 58 Champions of Norrath areas using tracks from your own disc.
- Compatible guests now join Norrath campaigns automatically. The lobby still checks each player's build and shows **No Saves** for temporary sessions. Guests still choose whether to save a local checkpoint.
- Fixed a multiplayer disconnect that could occur when one player confirmed a save while another started dialogue. Only the player who started the dialogue can advance it.
- Fixed the level number shifting sideways during the HUD glow animation.

## Updating from 0.4.0

Back up your saves and settings. Update everyone in the room to 0.4.1 and rebuild Return to Arms. For Norrath music, select **Build** in the Champions of Norrath section once. Compatible campaign files are reused. This patch keeps the existing save format.

Return to Arms remains the main supported campaign. Champions of Norrath is experimental. Scripted boss music, a full campaign run, two-PC multiplayer and Linux and Steam Deck gameplay remain unverified.

# Champions Reborn 0.4.0

- Return to Arms remains the required game. Add a US or European Champions of Norrath disc on the Play tab for the experimental five-act campaign. Previously prepared compatible assets can be reused.
- Universal Saves lists both campaigns under Load Saved Game. Use Import during character creation or in the lobby to bring an existing hero into a new campaign. Saving updates that hero across worlds. Quests and checkpoints stay with each world. Earlier duplicates remain separate and playable.
- Online rooms support mixed US and European discs. Hosts can load saved campaigns. Guests can keep a local CON checkpoint when saving is enabled.
- HD UI adds keyboard and controller glyphs, revised text spacing and in-game help panels.

## Upgrading from 0.3.1

Close the game and back up your entire save folder, including settings. Extract the setup into a fresh writable directory under the same user account. Select the same RTA disc and build. Use the first launcher window for migration. Check your worlds and characters before retiring the old installation. Keep the backup for rollback.

## Testing limits

Return to Arms remains the main supported campaign. In experimental CON, a US/US normal-menu run reached the Forest Ruins of Faydark and verified the gates after restart. Targeted checks in later acts do not establish a continuous run through the credits.

Windows tests on one PC covered all 16 ordered host/guest disc combinations at Kelethin and a mixed four-player room. A mixed Act II pair picked up a guest-dropped test gem, saved together and restored the guest checkpoint solo. A staged approach to the Lava 2 exit synchronized both players after travel. The staged Anthill approach remains unresolved. Rebuild the RTA runner for the Act III Water’s Edge checkpoint fix.

Ordinary later-act routes and enemy loot, live reconnect, separate PCs, Linux gameplay and Steam Deck gameplay remain unverified. Machine snapshots are disabled in CON. Additional local instances use temporary progress.
