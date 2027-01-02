# Reborn Content Editor

Open `RebornEditor.exe` in the checkout. This Windows x64 desktop tool runs independently of the launcher. It needs .NET 10 Desktop Runtime, the checkout's Content and engine folders, and the existing portable Python or Python 3 on PATH. Keep `ContentEditor/compiler.py` in place. The editor does not require an ISO or running game.

## Achievements

**Achievements** opens the shared CON and RTA catalogue in a workspace tab. **Save catalogue** writes `engine/achievements.json` independently of the open pack. **Check catalogue** (F5) runs the game validator.

- Ctrl+F searches names, categories, IDs, descriptions and reward titles. Combine category, status, campaign, scope, race, class and statistic filters. Campaign and statistic must match the same condition. **Either game** finds conditions without a campaign restriction. Each tab remembers its filters.
- Select a record and click **Delete** or press Delete in the list. Confirm the change, then save to apply it to both campaigns. **Undo delete** restores the last removal before saving. Existing unlock histories stay on disk, so avoid reusing deleted IDs.

- **New** (Ctrl+N) creates a record. **Duplicate** (Ctrl+D) copies the selected record and assigns a fresh ID. Set the ID before the first save using lowercase letters, digits and underscores, starting with a letter. Saved IDs are locked so editing a requirement preserves existing unlocks. Clear **Enabled** to retire a record.
- Select **Hide until unlocked** to keep the name and details secret. Give the achievement a short name, category and description using printable ASCII. Pick a badge, set points and optionally select a reward from the **Title** dropdown.
- Open **Titles** to create or rename a title, choose **Above name** or **Below name**, and preview the result. **Awarded by** lists linked achievements. Remove their rewards and save before deleting an assigned title. Both tabs save together with Ctrl+S.
- **Across characters** pools eligible progress. **One character** checks each eligible hero separately. Race and class filters apply together to every condition. For example, choose **Dark Elf**, **Shadow Knight** and **One character** to require one Dark Elf Shadow Knight to fulfil all the selected AND conditions.
- Add up to eight conditions. Use **All conditions (AND)** or **Any condition (OR)**. Each condition can use either game or a specific campaign. Choose **Campaign completed** to enable the difficulty selector.
- For **Classes at level 80**, use **Across characters** and **Any class**. Set **At least** to a number from 1 to 7. Each original class counts once. **Either game** combines both campaigns.
- Ctrl+S checks and saves the catalogue. Restart the game to pick up the changes.

## Find your way around

The Windows editor opens in dark mode. Switch between **Light theme** and **Dark theme** at the bottom left. The menu button expands the navigation labels. Drag a divider to resize the list or preview. Hide either panel for more working space. The editor remembers your theme, window size, panels, last open pack, page, record and scroll position.

- **File** opens, creates and copies packs. **Save** checks your edits before writing them. **File → Save for testing** installs a local expansion.
- Press **Ctrl+F** to search the list and **Ctrl+B** to hide or restore it. Use **Filter** to show favorites or recent entries. Select a star to favorite a record. Use **Grid** for thumbnails.
- Use **Ctrl+Z** to undo and **Ctrl+Y** or **Ctrl+Shift+Z** to redo. The editor keeps up to 100 changes for the open pack. Right-click a standard number field’s label to restore the value it showed when the form opened.
- **Check pack** or **F5** opens **Problems**. Choose an issue to visit the relevant record or section. Resolve errors before saving. Warnings are suggestions.
- **Test packs** shows which packs are required and how enabling or disabling one affects saves. Restart the game after changes. **Pack settings** controls the current pack’s version, requirements and distribution.

After an edit, the editor writes a separate recovery copy within a few seconds. It includes imported assets. On restart you can open a leftover draft, discard it, or leave it for later under **File → Recover a draft**. A changed or missing original opens as a new copy. Saving or explicitly discarding removes the active recovery copy. Workspace settings and drafts live in `%LOCALAPPDATA%\ChampionsReborn\Editor`.

## Find, create and compare

- **Ctrl+K** searches content and commands. **Alt+B** opens the visual browser. Filter by source to separate your open pack, installed content and original game entries. Original models require a local RTA ISO for previews. Other packs are read-only here. Use **Copy into pack** for a supported asset or open the source project through **File** to edit it.
- Middle-click a record or press **Ctrl+T** to open another tab. **Ctrl+Tab** and **Ctrl+Shift+Tab** cycle through tabs. **Alt+Left** and **Alt+Right** move through a tab’s history. **Ctrl+W** closes an extra tab. All tabs share one pack, save action and undo history. Closing a tab keeps edits. **File → Revert to saved** discards unsaved edits across the pack after confirmation.
- **Filter → Save this search** keeps a list filter for later. **File → Recent projects** searches project paths. **Tools → Compact mode** fits more on screen. Select a section heading to collapse or expand it.
- **+ Create** starts an item, equipment set, skill, class, specialization, shop offer or asset. Right-click an entry or open **Tools** for relevant actions. Use **Ctrl+D** to duplicate and **F2** to rename supported records. **Delete** works with focus in the record list. **Find references** helps locate uses before removal.
- In **Browse**, Ctrl-click or Shift-click items from your open pack and choose **Edit together**. The editor checks the batch before applying it. Undo reverses the batch in one step. Select two items or two skills for **Compare**. **Use left** copies an eligible value to the right-hand entry.
- **Tools → Properties & changes** compares the selected entry with its last saved values. Pin fields with the star, filter to changes, or copy an eligible property and use **Tools → Paste** on a compatible entry. **Reset** restores a single eligible property.

### Skills and trees

Under **Skills**, use **Basics** for the name and unlock level, **Power & ranks** for costs and progression, **Effects** for combat behavior, **Art & sound** for presentation and **Advanced** for internal settings. Available sections depend on the skill. Cooldown values in seconds are stored in game ticks at 60 per second.

In **Skill trees**, select a class or one of its specializations. Drag the background to pan, use Ctrl and the mouse wheel to zoom, or choose **Fit** to reset the zoom. Right-click a skill for editing actions.

Choose **Assets → CON playtest** to inspect registered area metadata and launch a disposable scene. Register a CON disc and select an RTA disc in the launcher first. Choose an area, difficulty, subtitle language, level, world seed and starting gold. The counts cover the full source archive, including alternate layouts. Use the same seed and edition for repeatable comparisons. The viewer reads installed packs. Unsaved editor changes are excluded. Closing it discards the run. This tool cannot edit or redistribute disc assets.

Open a dropdown or type while it has focus to search. You can skip letters and punctuation, so `flmnv` finds `flame_nova`. Click a result or press Enter to choose it. Escape cancels the search. Filtering a checklist keeps the selections you already made.

## Add art and effects to a pack

1. Open a pack or create one. Choose **Assets**. **Import asset** reads a PNG, WAV or GLB. **Particle effect** creates an editable effect without a source file. **Copy from pack** copies one entry and its source into this pack, so the other pack can be removed afterwards.
2. Give it a short local ID. **Duplicate** creates an independent variant with the same source. Try changing the tint with a six-digit hex colour such as `#65D9FF`. **Reimport source** keeps the asset ID and updates its uses. The usage list jumps to each consumer and can switch all uses to a different asset of the same kind.
3. Choose an imported icon under **Skills > Presentation > Skill icon** or a portrait under **Classes > Class icon**. Choose a built-in icon to remove the imported binding. For other compatible assets, use **Pack assets** in Items, Skills or Classes. **Default** restores the normal visual. A per-appearance armor choice overrides the common one. Check the actual character and equipment fit in the Items preview with your disc selected. A loose model in Assets has no character rig.
4. For a first effect, create an emitter, open a skill in the same pack and select the effect under **Cast** within that same pack. **Test skill effects** shows the timing against a sample target. Its travel, contact and summon times are illustrative. Opt into source WAV playback to audition sounds. The game uses actual skill events, adds custom effects alongside the existing effects and applies the sound gain in game.
5. Validate, save and restart the development game. The editor stages sources until save and writes them under `Assets/` next to the manifest, with filenames derived from the bytes. Share the folder as a unit. Reimport changed files through the editor. Removing a library entry leaves its old source on disk. Only referenced entries go into the runtime bundle.

Use the native renderer for replacement equipment, companions and particles. Common equipment bindings also apply to dropped gear. Appearance-specific armor bindings apply to the wearer. A dropped item has no wearer, so give it a common binding if you want a replacement on the ground. The small inventory grid still uses the base item's artwork.

The dropdowns include compatible assets from the current pack and installed packs in Content/Base, Content/Reborn, Content/Official and Content/Expansions. Selecting **(copy from pack)** stages an independent copy in the current pack. Save to write it. For packs elsewhere, use **Assets > Copy from pack**.

A PNG can serve as a skill icon, class portrait or model texture. The editor labels conversions such as **(as portrait)** and keeps the original entry intact. Each role gets its own settings and shares the same image file inside a pack. Images larger than 1024 pixels on either side are excluded from texture choices.

In Skills, the casting motion, sounds, particle presets, visual stages and companion controls list compatible custom assets alongside built-in choices. Choosing a built-in value clears the corresponding pack binding. The underlying creature still controls gameplay. Custom models and arrival or departure effects apply to the whole summon group. Use **Pack assets** to review shared bindings.

Shops list items from installed packs. Adding or switching to an external item adds its pack to Dependencies. Removing an offer leaves the dependency in place because other content may use it. Official packs must work without local expansions.

Skill icons are also shown on the spell wheel. The wheel has a 16-color palette including transparency and a smaller image than the skill tree. Use a bold central shape and check both views. Class portraits occupy the medallion beside the class name.

### Import constraints

| Asset | Supported input and behavior |
| --- | --- |
| Icon or portrait | Non-interlaced 8-bit RGB or RGBA PNG up to 2048 pixels per dimension. Center the subject in a square. The game samples the center into the framed, indexed skill-tree or class-selection medallion. |
| Texture | Same PNG format up to 1024 pixels per dimension. Map it to the equipment or companion UV layout. One diffuse sheet per binding. |
| Weapon or shield | Binary glTF 2.0 with one triangulated mesh and one embedded buffer. Apply transforms and use the grip as the origin. Scale, translate and rotate in degrees. Bind PNG textures separately. |
| Armor or companion | Up to 16,384 triangles. Number joints `bone_0` through `bone_63` to match the destination rig. Float weights use the strongest influence and optional inverse bind matrices. Unskinned vertices follow joint zero. Fit each body shape explicitly. No automatic retargeting or cloth simulation. |
| Animation | First GLB clip, up to 60 seconds and 8,192 linear translation or quaternion keys. Author additive offsets in local bone space. The event time delays the cast particle and sound only. The asset view shows key timing. |
| Particle | Up to eight radial emitters, each with a colour, 1 to 64 particles, size, speed, lifetime and rise. Modular waves support impact and end. Bolts and chains also support travel. Summons support arrival and timed departure. |
| Sound | 16-bit PCM WAV, mono or stereo, 8 to 96 kHz, up to 15 seconds. Gain ranges from 0 to 2. |

Each source is limited to 16 MiB. Each pack has up to 256 assets within the existing 128 KiB manifest budget. The decoded library and the compiled bindings each have a 64 MiB limit across active packs. Repeated bindings count against the latter. Source assets and bindings are cosmetic and do not affect the gameplay fingerprint. Release packaging embeds only bundled content. Development also reads local expansion assets. Both launchers write the compiled visual cache next to the applicable Progress folder.

## Create a playable class

Use **File → Save for testing** to try your class. Restart the game and create a new character. Active starting skills fill the first available spell-book slot. Existing characters with a learned starter get a one-time repair on load if space is available. Save normally to keep it.

1. Open a pack or start a new one. Use **Classes → Add class** to select a template and compatibility class. The seven presets are melee, ranged, spellcaster, hybrid, summoner, support and a minimal tree with one root. **Duplicate** copies a class and its local tree edits. Shared skill definitions remain shared.
2. Set the display name, description, icon, availability and races. The race checkboxes cover all twelve appearances. The class ID and slot identify saved characters. Keep them and the compatibility class stable after publishing. The editor allocates slots 8 through 255 across active packs. Those 248 IDs share the compiled content budget with skills, trees and items. Keep published slots stable.
3. Set starting attributes and points, extra health and mana, growth per level and extra skill points per level. Innate bonuses apply automatically to weapon damage, critical chance, healing received and regeneration. Health and mana growth start at level 2. Starting grants apply at creation.
4. Set equipment permissions independently. Existing gear follows the chosen original class unless you explicitly select classes in the gear checklist. Under **Equipment and starting inventory**, choose weapons, shields, chest armor, leggings, helmets, gloves and boots for any class. For an original class, enable its override first. Each slot lists compatible custom items by name and pack ID alongside the original bases. Choosing an external item adds its pack as a dependency. Validation checks the slot, explicit class restrictions and level requirements. Make sure the new character also meets any attribute requirements. The manifest stores the qualified item ID for custom gear and the original numeric ID for native gear. Leave individual choices at their defaults to inherit them. Unequipped clears the equipped slot. Bows include arrows. Select a one-handed weapon to use a shield. Starting gear only changes new characters. Set potion counts to zero to retain the usual stacks.
5. Choose **Edit tree**. Use **Add skill** for a new skill or **Skill library** to share an existing one. Both original and custom trees can borrow an installed skill. The editor adds the pack dependency. Return to **Classes** to grant one additional level 1 spell. Removing a borrowed node leaves its source unchanged.
6. **Check pack** before saving. Character creation, combat and skill ranks use the compiled pack. Class name, icon and description changes keep the gameplay fingerprint. Gameplay changes in expansion packs use separate progress. Reinstall matching packs to play earlier saves.

Original classes have overrides disabled by default. Select an original and choose **Enable original class override** to change its settings. **Disable override** removes those settings. Tree edits remain separate. To hide a class from new characters while retaining it for existing saves, clear **Available in character creation**.

## Create specialization trees

1. Select an original or custom class under **Classes** and choose **Add specialization**. You can also start from **Skill trees**. Enter a unique local ID and choose the class. Linking a custom class from another installed pack adds its dependency automatically. A specialization does not require a class override.
2. Under **Specialization settings**, give the tree a display name of up to 22 letters, numbers and spaces. Add a short description so players can compare choices. **Unlock level · all classes** applies to every specialization. The default is 30, with a range of 1 to 60. Installed packs that specify an unlock level must agree.
   Under **Specialization points per level**, choose **+ Add level range**. Each rate applies from the selected level until the next change. For example, set 2 at level 30 and 3 at level 40 for 23 points by level 40. Allowed rates are 0–20. The default is 1 starting at unlock. All trees use the same curve. Changing the effective curve changes the gameplay fingerprint and selects a separate modified save library. Restore the previous settings to use its saves.
3. Choose **New skill** or pick a skill from **Skill library** and click **Add existing**. Specializations start empty. Connect nodes and edit prerequisites as you would on a class tree. A base class and its selected specialization can have up to 47 spells combined, with no repeated skill between them. **All classes** assigns skills only to base trees.
4. Add another specialization for the same class to offer a choice. **Duplicate tree** copies the layout and prerequisites while sharing skill definitions. Different specializations may share skills. For independent skill effects, duplicate the skill itself and edit its assignments under **Skills**.
5. Choose **Check pack**, then **File → Save for testing**. Restart the game with the updated pack. At the unlock level each hero can choose one specialization permanently, keeping their original class tree. The class and specialization trees have independent point balances. Classes without specializations retain their regular tree.

The manifest stores the shared level in `specializationLevel` and tree definitions in `specializations`. Each entry has an `id`, `slot`, `class`, `displayName` and optional `description`. Use the qualified specialization ID in skill assignments and as the `skillTrees` key for placements. The editor allocates slots 1–255 across installed packs. Keep each published ID, slot and class stable for Universal Saves. **Delete tree** removes its placements and assignments but keeps the skills in the library. Removing a published tree or reusing its slot may affect existing heroes.

## Move a pack into a release

Place optional local samples in `Content/Expansions/_samples/<id>/manifest.json`. Use **Test packs → Enable** to test a copy, then restart the game. Enable dependencies first. Some examples share skill slots. Disable conflicting samples before switching. **Disable** parks the installed folder in `Content/DisabledSamples/<id>` and **Enable** restores it with all edits. Repair leaves the library in place. The game uses `Content/Reborn`. Tests keep a historical manifest under `Tests/Fixtures/Reborn`.

1. Use **File → Save for testing** to install a draft in `Content/Expansions/<id>`. Test it locally.
2. Use **Open** to select `Content/Expansions/<id>/manifest.json`, then select **Pack settings**.
   Save edits and choose **Include in release**. The same button appears in
   the sidebar on Items, Shops and Sets.
   The editor validates the release without local test dependencies, then moves the folder
   to `Content/Official/<id>`. It keeps the pack ID and refuses to overwrite an existing folder.
3. Check the status beside the pack name. **Official** means the pack is included in the next build.
   The development launcher reads official sources at each game start. Save edits and relaunch
   the game to test them. The launcher window can stay open. No release build is needed.
   Other testing packs can still make your local session modified. Follow [the release guide](../RELEASING.md)
   to build and publish both setups.

Use **Pack settings > Move to testing** to remove an official source from future builds. Move dependent
packs back first. Removed items revert to their original bases with their saved modifiers and socket contents. Pack-only effects and names disappear. Base and Reborn are fixed
sources. Save upgrades apply to compatible official progress only. Testing saves stay separate.

## Preview an item

The preview stays beside the **Items** form and updates automatically when you select an item, change its base or undo an edit. It reads the launcher's disc.path or you can use **ISO…** for this session only. Previewing requires your local US 2.00 or EU 1.01 disc and the matching launcher build. Keep the published helper in `ContentEditor/out`. Regular editing works without a disc.

For armor, weapons and shields, switch between **Equipped** and **Item only**. **Character** offers all 12 character models across seven races. Character and variant selections never change the manifest. Other items use standalone models, sometimes shared across a family.

The game and editor select armor by the wearer's race and body model, independent of class. **Equivalent armor** matches Erudite cloth 1/2/3/4 to leather/chain/plate/Champion for other races by slot and tier. For example, `cloth4armor1` and `champbody1` show the same chest model on a given character. Each base keeps its own stats and equip requirements. The game chooses its own variant.

The editor lists 135 weapons and 64 shields. The fourth-tier shields are at the end of the shield list. The disc assigns `rshield4` the same model as `gshield2`.

## Item rarity colors

New items start at **Common**. In **Items**, choose the rarity and click **Rarity colors** beside the name preview. You can also open **Pack settings → Edit rarity colors** before creating any items.

Choose a rarity, adjust the red, green and blue sliders or enter a six-digit hex color. The preview uses the selected item's name. Choosing another color row edits that rarity without reassigning the item. **Reset to default** restores one color and **Reset all** restores all seven. **Apply** updates the current pack. Save the manifest and restart the game to see the changes in shop and inventory titles. Rebuild older game binaries once before using Common or custom colors.

The default colors are Common white, Uncommon green, Rare original blue, Epic purple, Legendary orange, Unique original yellow and Set turquoise. The engine uses 0–128 per channel, so adjacent RGB values can look identical in game. Only overrides are saved in the optional `rarityColors` map, for example `{"epic":"#BE81FF"}`. Colors affect the pack's own items and preserve save and multiplayer compatibility. Changing an item's rarity itself still changes gameplay data.

## Item names

Use **Rename** to set the in-game display name for any item. The optional `displayName` accepts
up to 40 printable ASCII characters, including spaces and punctuation. Clear it to restore the name
derived from the ID. **Change ID** edits the technical identifier and updates references within the current manifest.
Keep IDs stable once a save uses them. Save the same manifest and relaunch to see a new name on existing items.
Display names are local and do not change the gameplay fingerprint or save folder. Changes to IDs, class
flags, stats and shop rules still count as gameplay changes.

## Weapon stats

Choose **weapon** and open **Weapon damage, stats and requirements**. New weapons default to **None**.
Choose a stat such as strength or damage under **Available effects**, click **+ Add effect**, then set its value.
Fire, cold, poison and shock each use one of four slots for their minimum and maximum damage.
Selecting **None** removes the elemental range and keeps the physical bonus and stats.
Older elemental weapons retain their original format until you add a modifier, remove the element or duplicate the weapon.
Rebuild the runner before playing with combined elemental damage and stats.

Weapons and shields use the character's attachment points and idle pose. Missing stances use the sandbox motion transfer. Where a bow or polearm grip is absent, the preview uses the character's hand position with the corresponding Barbarian grip orientation. Placement may differ during gameplay.

Drag to rotate, scroll to zoom, right-drag to pan and double-click to reset. The camera stays in place when comparing variants and characters.

## Armor tiers and classes

Choose **Armor slot** and **Visual tier** for one of 16 styles per main slot. Circlets have 12.
Each tier has four variants. Appearance varies by race.
New armor starts at Tier 1 Variant 1 on the chest and uses standard bases. Opening or duplicating
existing armor keeps its saved base.
Changing the tier selects the matching original base, including its native stats and loot source.
It preserves the cloth or standard base family where available. Rarity remains independent.

**Can equip** defaults to **All** on new armor, weapons and shields. Choose individual classes to limit it. Selecting
**All** or clearing the last individual check restores all seven. Level and attribute requirements still apply.
Older entries show **Original class rules** until you choose a flag. That choice replaces any old single-class requirement.
The optional manifest field `classMask` uses bits 0–6 for Warrior, Cleric, Shadow Knight, Ranger, Wizard,
Berserker and Shaman respectively. For example, 17 allows Warrior and Wizard, and 127 allows all.
Omit it to keep native restrictions. The mask uses no modifier slot.

## Equipment sets

In **Sets**, select **Rename** to give the set a display name (up to 40 printable ASCII
characters). Clear it to use the name derived from its ID. **Change ID** edits the identifier
and linked items. Display names alone preserve the save folder.

Use **+ Add bonus** for another unlock. Each row requires 2 to 17 distinct pieces and grants
1 to 50 points of Strength, Intelligence, Dexterity or Stamina. A threshold can grant several
different attributes. For example, equipping a third piece can add 8 Strength while retaining
6 Stamina from the two-piece bonus. Duplicate copies count once. Assign enough members for
the highest threshold. Changing bonuses changes gameplay and can select a separate save folder.

Existing sets keep their first bonus. The optional manifest fields are `displayName` and
`additionalBonuses`, an array of objects with `pieces`, `stat` and `amount`.

Hover over a set item in your inventory or a shop to see how many distinct pieces your character
has equipped, the set name and each bonus threshold. Equipped pieces and active
bonuses appear green. Missing pieces and inactive bonuses appear grey. Lists with more than five
bonus and member rows combined cycle through pages while you hover. Membership comes from the assigned set, so choosing
the same rarity or a similar name does not link unrelated items.

## Enhancements

Choose **Add item → enhancement** for 123 socket components and 20 carried figurines.
Select a base, then use **Grade within this family** to compare related bases.
The grade changes the saved base ID. The game supplies the weapon and armor bonuses or the figurine's carried stat.
These items cannot take equipment modifiers or join sets. Rarity, pricing, loot areas, weights and shop offers remain editable.
They share shop capacity with jewelry and consumables.

Build either supported disc once for the property panel. The 143 bases use 22 shared item-only models.
Rebuild the game runner before loading an expansion that uses enhancements.

## Projectiles and stacks

Use **throwing weapon** for axes, stars and knives, **throwable potion** for offensive bottles, and **ammunition** for arrows. Throwing weapons and bottles support equipped and item-only previews. Arrows use the original standalone quiver model.

All three families share the weapon bag. In **Shops**, **Stacks** controls how many stock slots are offered. **Units per stack** defaults to 20 for arrows and 40 for throwing weapons. Clear this field to restore the default. Two stacks of 10 arrows use two of the four extra weapon slots. Throwable potions are sold individually. The game can merge matching inventory stacks while keeping different custom items separate.

In a manifest, use `quantity` for stock slots and optional `stackSize` for units per slot. Existing offers retain their quantities. Rebuild the runner before using projectile packs.

## Make a test pack

1. Choose **New** and enter a lowercase ID such as `trial_gear`. The new pack depends on Reborn. To work with an existing pack instead, choose **Open** or **Pack settings** and select an example or installed expansion.
2. Choose **Items → Add item**. Select a family and short ID. The compiler supplies the base lists. Keep IDs stable once a save uses them.
3. Set the price to 0 for free stock or leave it blank for native pricing. Enter weights as percentages, such as 1.25 for 1.25%. Weights do not guarantee drops. Advanced items may use zero for both weights when testing through a fixed shop offer. Each advanced item can have up to four effects and requirements combined. Consumables support a level requirement only.
4. For a guaranteed test offer, choose **Add to shop**, set chance to 100 and quantity to 1. Use **Shops** to edit offers in the four engine locations. Capacity includes other installed packs. Offers roll on fresh stock. Duplicate offers from another pack are rejected.
5. Use **Sets** to add a bonus and assign enough distinct pieces. The Set rarity requires membership. Detaching a Set-rarity piece changes its rarity to Rare.
6. Choose **Check pack**. The compiler checks the draft in place of the installed pack with the same ID, or alongside installed content for a new ID. Validation includes a binary pack round trip.
7. **Save** or **Ctrl+S** validates and updates the open manifest without a prompt or backup. If another app changed the file, reopen it or save a separate copy. **Save as** writes a JSON copy and **File → Save for testing** targets `Content/Expansions/<id>/manifest.json`. Replacing a different file requires confirmation. Opening a different pack resets undo history. Keep draft copies outside Content. Editing the built-in Reborn manifest changes the source for future builds.
8. Restart the development game with disposable progress. Modified gameplay uses separate offline saves. Move the whole test expansion folder outside Content/Expansions to disable it. Restore the exact manifest to return to that gameplay fingerprint. Packaged releases use compiled content.

The editor preserves existing pickup modifiers and their labels without exposing them as items. Skills and new shop locations need engine support before the editor can offer them.

## Build and check

Run from the repository root in PowerShell with the portable LLVM-MinGW toolchain installed under `engine/tools/portable`. To test the preview with a configured disc, repeat the offscreen check with `--check-preview` in place of `--check-ui`.

```powershell
dotnet publish ContentEditor/ContentEditor.csproj -c Release -o ContentEditor/out
Copy-Item ContentEditor/out/RebornEditor.exe ./RebornEditor.exe
$run = New-Item -ItemType Directory (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
$process = Start-Process .\RebornEditor.exe -ArgumentList "--check-ui `"$($run.FullName)`"" -WindowStyle Hidden -Wait -PassThru
$process.ExitCode
```

The offscreen check uses isolated packs from `Tests/Fixtures/packs`. It saves previews and temporary test files in the new directory. The shared compiler stays in `engine/scripts/rta_content.py`. The editor is excluded from both game packages.

## Skills

Choose **Skills → Add skill** to create an ability in your current pack. Use **File → Save for testing** to try it in a separate local gameplay profile.

New skills default to **All classes** on the Skills tab. Open **Class trees** to choose any combination of classes, regardless of race. Close the menu to apply the selection. Clearing the last individual checkbox restores **All classes**. The save slot is the numeric identity used by ranks and shortcuts. Allocate consecutive slots 102 through 229 across enabled packs (128 shared IDs). Each class can have up to 47 nodes including its originals. A skill for all classes occupies one ID and one node on each tree. The total pack payload limit still applies. Flame Nova occupies 102 and the example uses 103 through 107. Keep published IDs and slots stable. Removing or reusing a slot can invalidate characters.

### Sharing, copying and placing skills

To share an ability, open its defining pack, tick the classes in **Class trees**, then choose **Edit tree** and a class. Each class can have its own position, prerequisite and replacement. The skill ID, save slot, text, effects, unlock level and progression stay shared. An individual character earns its own ranks. For example, a custom spell can replace Dodge for a Warrior and remain a separate starting skill for a Wizard. Changing its mana cost updates both.

From **Skill trees**, select a node, find an entry marked **Share** in the skill library and choose **Add existing**, **Replace selected**, or **Insert between** when available. Sharing is available for skills in the open pack. **Remove from** removes just that placement and restores the replaced original or reconnects explicit dependents in the same pack. Validate links from other packs after removing nodes. **Reset node** keeps the class assignment.

**Duplicate** creates an independent skill with a fresh ID and save slot. It keeps the class selection, text, effects and rank rules. Placements start fresh. **Add skill → Starting template** offers built-in starting points and copies of installed skills. A new skill created from a tree starts on that class. One created from Skills defaults to all classes. The game only supports one custom riposte trigger, so share that skill instead of copying it.

Manifests accept a single class key, `"all"`, or a list such as `["warrior", "wizard"]` in `tree`. The registered keys are `warrior`, `cleric`, `shadowKnight`, `ranger`, `wizard`, `berserker` and `shaman`. List order has no gameplay effect. Unknown keys and duplicates fail validation. Keep the existing slot and class access when upgrading a published pack. Adding access preserves existing skill identities. Removing access can make an upgrade incompatible.

### Reviewing a skill pack

**Check pack** checks all active packs. Invalid assignments, overlapping nodes, broken links and invalid rank rules block saving. The Problems page lists non-blocking issues including level requirements beyond 60, prerequisites that delay unlocks, repeated triggers, opposing defensive effects and known equipment needs. For bows and shields with explicit class flags the review reports classes excluded by every matching custom item. Original items and the character's actual inventory still need an in-game check.

Automatic descriptions use the chosen delivery, status, summons and passive events. Leave fields blank to keep the default. Original actions can use their native descriptions and formulas. The editor shows the donor and available inputs when only the game can calculate the result.

### Choosing a skill type

Under **Skills → Add skill**, choose **Skill type**, then **Action** when offered. The editor groups actions into Area spell, Projectile, Beam, Melee, Movement, Buff, Aura, Healing, Control, Summon, Raise army, Utility and Passive. The available controls follow your choice. For example, Bolt offers targeting and impact options, while Summon offers companions. Older packs open with the matching type inferred from their existing data.

Changing actions can clear specialized settings such as scaling columns or companion groups. Use **Undo** to recover them. After a change, check any warnings in **Additional effects** and choose compatible triggers before saving.

### Creating a summon

1. Select **Skills → Add skill → Skill type → Summon**. Give the skill a name, choose a class or leave **All classes**, and set mana and cooldown. Existing original summon actions retain their original rules until you select **Configure companion group…**. This replaces any original scaling columns.
2. Choose from 38 entries under **Creature**. Skeleton Warrior and Badger have native friendly actions. The other 36 use friendly melee AI with their own models and animations. This includes bosses and ranged enemies, which fight in melee without their original spells, projectiles or scripted encounters. Set the number created per cast and the maximum active for that entry. Use **+ Add companion** to include a second species. Selecting the other entry’s species swaps the two models. Each cast fills available places up to the quantity you set. Each player can have up to six companions across all custom groups.
3. Set lifetime from 1 to 600 seconds, or enter 0 for no timer. Companions can still die or be removed by the game. Choose original rank growth, matching the caster’s level, or a fixed level from 1 to 60. Adjust health and damage from 10 to 500%, incoming damage reduction from 0 to 90%, and visual size from 50 to 175%. Size is relative to the companion model. Oversized bosses start smaller and the rat starts larger for visibility. Size leaves collision unchanged.
4. Choose original placement, near the caster, or around the caster. **Stay near caster** recalls the companion beyond 12 feet. **Guard spawn area** recalls it beyond 8 feet from its starting point. Spawn and timed expiry can each add Embers, Frost, Arcane or Nature effects.
5. Use **Preview creature** for the animated model and **Preview cast** for the caster. Equipment, size and effects should be checked in game. Multi-creature casts spread companions across the spawn point. Floating numbers show the damage dealt by a companion, capped at the target’s remaining health. For reanimating nearby corpses, use the separate **Raise army** type.
6. Set the icon and a description for the group under **Presentation**. Validate and save as an expansion. All players need matching gameplay content and an updated runtime.

For example, add two Skeleton Warriors for 45 seconds and one Badger for 60. Choose a free skill slot across the installed packs.

### Combining skill effects

Use **Skill trees → Warrior** to insert a passive between Slashing and Dodge or add a branch below Charge. Use **File → Save for testing** to install a test copy.

- For a separate ability, choose a **Skill type** and an original **Action** marked with its numeric ID, set mana and cooldown, then adjust individual scaling columns if needed. A growth value of 125 adds 1.25 per rank. Column meanings vary by action. The editor reads the values from the local game build. Reset restores one column. Changing the source clears the old columns.
- For a passive, choose **Passive → Custom passive**. Use **+ Add effect** to combine up to eight effects per skill. Unleashed Rage increases damage and critical chance at low health and makes the owner take more damage. Use **Below HP %** for the owner's threshold. A value of 100 always qualifies while alive.
- **Learned** applies even with no shortcut assigned. **Party aura** applies in range, including to the owner. **After cast** lasts for the specified number of player updates. **On cast** can heal immediately. **On damage** checks outgoing hits from the owner across attacks and **On hurt** checks incoming hits. **Wave hit** is specific to the modular spell. The editor offers applicable triggers for each effect. Critical and dodge chance roll separately from trigger chance.
- The 76 original action choices reuse game behavior such as movement, beams, several arrows, knockback, summoning, conversion, growth and resurrection. Weapon, target and ally requirements still apply. The editor does not define new AI or physics. Preview motions and diagrams are illustrative. Check actual hits, companions, sounds and particles in game.

### Combat rules

In **Skills**, use **Combat rules** for up to eight ordered rules per skill. These can coexist with the eight original additional effects. No changes are needed to existing manifests. The following steps create a blast around the enemy you hit.

1. Choose **Passive → Custom passive**. Remove the starter damage bonus if you only want the explosion. Add **+ Hit explosion**.
2. Keep **On Hit**, **Explosion** and **Struck Enemy**. Set the amount, growth per rank, chance, radius in feet and target cap. An amount of 20 and growth of 5 deals 25 at rank two.
3. Use **Include** to also damage the original victim or **Exclude** to damage only nearby enemies. The included victim counts toward the cap. Area hits exclude players and companions and cannot recursively trigger another blast. A burst uses flat damage. It does not inherit the triggering weapon's element or critical multiplier.
4. Set **Every N events** to 3 for every third qualifying hit. Set the cooldown to 0 to count all qualifying hits. Conditions and the cooldown are checked before counting. At a multiple of N the rule rolls its chance. The timing fields count simulation updates.
5. Put `{rule1}` in **Rank text** for the first rule's amount. Tokens follow rule order. Check the preview, assign the skill in **Skill trees**, validate and save. The character must learn the passive.

**On hit** follows the owner's credited hits across weapons and spells. **On contact** applies only to that modular spell. **On cast** follows that skill's successful cast. Use **On pet hit** for companion damage. **On kill** checks lethal direct damage. **On critical** recognizes the native weapon critical roll and Reborn criticals. **On dodge** and **On block** use Reborn's avoidance rolls. A shield requirement is optional. **Periodic** needs a positive interval.

**+ Mastery** starts with a learned sword damage modifier. Select another equipment family, switch to dual wield, or choose any equipment. Equipment conditions check what the character is holding, including when casting. Match all or any enabled conditions, require equipment plus any other condition, or allow equipment in place of all other conditions. Zero disables a threshold. Weakest means lowest current HP in the search radius.

**Previous success** requires the immediately preceding rule on the same trigger. For example, add a mana gain after the explosion. **Active buff** checks for a temporary positive modifier on the caster. Temporary modifiers refresh, extend, stack or ignore reapplication. Extension and stacking use the selected cap. Each player has room for 48 concurrent temporary records, including per-target debuffs and pulsing areas. Rules with no free record cannot start another timed effect.

**Total pulses** includes the first hit. Values above one reveal the interval, mana upkeep and channel behavior. Fixed pulses stay at the initial location. Stationary channels end when the caster moves. Follow caster keeps the effect centered on the owner after the first pulse. Hold button continues while at least one face or shoulder button held at the first pulse stays down. Insufficient mana stops further pulses. Dash, pull and knockback move in small horizontal steps. Test near walls and ledges when choosing distances.

### Targeting, recipients and visual stages

Open **Skills** and select the skill. Under **Targeting and impact**, choose **Customize targeting and visuals**. **Face on cast** turns toward the nearest enemy or the enemy with the lowest current HP within the aim range. If there is no candidate, the caster keeps the current heading. A modular spell can start at the caster, an enemy or a point ahead. Configured summons also have a **Summon center**. The group keeps its formation around the chosen position. Check forward placement near walls and ledges.

**Visual stages** controls the cast burst, travel effect, impact burst and lingering effect. The lingering time uses 60 updates per second. Automatic travel uses the selected particle preset. Hidden suppresses travel while leaving the other stages available. A cone shares the same arc for hits and particles. Straight bolts can fan into up to eight separate trails with individual hit budgets. Bouncing requires a single lane. The hit sound override is independent of the cast sound.

**Original actions** retain the original routine, including any hard-coded effects and equipment requirements. Turning a caster does not move a self-only action onto another character. To keep an original action and add a separately targeted effect, use **+ Cast projectile** or an **On cast** rule. To take full control of the main action, select **Replacement delivery**, then **Replace action**. This keeps the skill ID, slot and combat rules, and clears the original action, companion settings, original columns and rank overrides. Review the new spell's power, cost, requirements and descriptions before saving.

**Combat rules** support these starting points.

- **+ Party buff** increases damage by 10% for five seconds. **Apply to** can include the caster (Party), exclude the caster (Allies), select only the closest eligible ally or target the caster alone. Change the modifier, amount, per-rank growth, conditions, duration and stacking as needed.
- **+ Enemy debuff** reduces damage dealt by enemies near the struck target. Damage dealt, damage reduction and movement speed can increase or decrease. Decreasing damage reduction makes a target take more damage. **Companions** affects the caster's active summons. Creatures support damage, damage reduction, critical chance and damage, dodge, block, life steal, movement speed and health regeneration. Player-only stats only offer player recipients. Health can be restored to creatures and players. Mana targets players.
- **+ Cast projectile** launches a frost trail at the nearest enemy and triggers an explosion on arrival. Use **Center** to pick the destination, **Delivery** to choose instant or projectile, and **Area shape** to select a circle, cone or line. The projectile samples its destination at launch. Enemies can move out of the area. For a projectile, **Previous success** tests launch. Recipients are selected on impact. A line uses its full width and a cone uses its full angle. Both extend along the caster's heading at impact.
- Rule travel, impact (**Burst effect**) and lingering visuals are independent of the main action. Effects use built-in presets. Cosmetic duration does not extend damage or a buff. Projectiles, timers and per-target modifiers share the 48 live records per caster. Up to 12 recent burst or lingering visuals are retained per seat.

Older definitions keep the original combat encoding when the new options are at defaults. Rebuild existing game installations if the launcher requests an updated runner.

### Changing an original ability

Overrides start **off**. In **Skill trees**, select an original node, choose **Override original for all classes…**, confirm, then edit a scaling column or add a bonus. Every class using that original ID receives the change, including existing characters who have learned it. The original saved rank is preserved. **Restore original values** removes both types of edit for that ID in this pack. Save, validate and restart.

For abilities checked by fixed IDs, such as weapon masteries, keep the original node to preserve its special rules. Use a bonus to augment it or build an independent custom passive with its own ranks and conditions. A general damage bonus applies across weapon types. It does not inherit a weapon filter from the mastery. Some originals only accept additional bonuses.

### Creating a passive

In **Skills**, choose **Add skill** and select the **Passive** type and an action for Strength, Intelligence, Dexterity or Stamina. Set the first-rank bonus, bonus per extra rank and rank cap. Each passive grants up to 200 points at maximum rank. Learned bonuses stack and apply during attribute calculation. They consume no mana or shortcut. Choose an icon and optional details text. These are attribute bonuses. The separate Riposte template remains a counterattack.

### Editing skill trees

1. Open **Skill trees** and choose a class, or use **Edit tree** from a skill. **+ New skill** here targets the selected class. Click its node and choose **Edit skill** to change its effects and ranks.
2. Drag a node or select it and click a free space. Placement snaps to nearby rows and columns. Green indicates a valid drop and red indicates a blocked position. Hold Shift for precise placement or press Escape to cancel a drag. Drag **OUT** on the required skill to **IN** on the skill it unlocks, or click the two ports in that order. Click empty space or press Escape to cancel a pending connection. An incoming link adds to the current requirements. Select the destination and open **Requires** to check several skills, uncheck a link or choose **No prerequisite**. Close the menu to apply the choices together. The tree blocks duplicate requirements along a guaranteed path. For example, Dual Wield requires Critical Hit, which already requires Dodge and Slashing. Uncheck Critical Hit first if you want to replace it with one of those skills. An optional path only counts when every alternative requires the same skill.
3. Click an original and pick a skill in **Skill library**. **+ Add existing** adds a spell from another class as a separate node. **Replace selected** uses the chosen spell or a custom skill from the current pack in place of the selected original. The library also offers original passive attributes that the selected class lacks. Borrowed attributes use a substitute icon when the class lacks the original artwork. Original abilities retain their game rules and may need specific equipment.
4. Select a custom skill and choose **Replace original** to take over a node and its connections. Reset edits to the original first. Choose **Add as a separate node** to restore the original. When replacing a weapon mastery, you may need to relink its children explicitly.
5. **Remove added skill** removes a borrowed spell. **Reset node** and **Reset class edits** remove this pack’s overrides. Validate the pack and restart the game. A change affects every player using the pack. Test replacements with a separate character. Moving a node keeps earned ranks. Replacing a node leaves the old ranks on their original ID and grants no ranks in the new skill.

Select a skill in **Skill trees** and choose **Remove from tree** beside **Reset node**. The confirmation lists affected skills. A child with just that requirement inherits the removed skill’s prerequisites. A child with several requirements keeps its other links. Removing a replacement brings back the original. Use **Undo** to reverse the entire edit, including the links. **Removed originals → Restore to tree** brings back an original at its default position and leaves subsequent link edits intact. Validate before saving, especially if you reused that position or removed its original prerequisite.

Removing a custom skill from its last class keeps its definition and slot as **Unassigned**. Reassign it in **Skills → Class trees** or add it from the skill library. A shared skill remains on other classes. Open the owning pack to change a placement controlled by another pack. Keep at least one node in each tree. When a compatible Reborn campaign loads, the game returns one skill point per purchased rank of an ability removed from that character’s class. Free starting ranks do not give points. Removed ranks and their shortcuts are cleared in the in-memory copy. Save normally to keep the change. Reordering nodes and changing prerequisites leave learned ranks alone. For official updates, keep stable skill IDs. Deleting a definition refunds purchased ranks. Surviving skills can shift into the gap and keep their ranks and shortcuts. Avoid reusing an old slot for an unrelated skill in the same update, changing retained rank caps or item identities, or removing custom classes. These changes can block upgrades. Keep Official/history.json under version control so future builds can recognize earlier releases. The first save after an upgrade records the original generation in a before-upgrade file under Progress. Modified packs still use separate saves.

To insert a standalone skill, drag its center onto a connection. A blue preview identifies the two endpoints. Release to split the link and move the lower skills down. Other branches and prerequisite groups remain in place. Hold Shift to move without inserting. Already connected nodes keep their links when moved.

With two or more incoming links, choose **Any selected skill** to allow alternatives or **All selected skills** to require at least one learned rank in every selection. Choose **Grouped** to combine the two rules. Every **Required** skill must be learned, plus at least one skill from each numbered group. For Honor Guard AND (Slashing OR Blunt Weapons), select all three on Bind Wound, choose Grouped, set Honor Guard to Required and set both weapon skills to Any of group 1. Additional connections in Grouped mode start as Required. The original Warrior Bind Wound accepts either Blunt Weapons or Slashing. To require only Honor Guard, connect its OUT to Bind Wound’s IN and uncheck both weapon skills in Requires. To require all three, keep all three checked and choose All. Levels and available skill points still apply. Keep prerequisites at least 78 tree units above their dependents. Save and restart the game to load the changes.

To insert a skill between Slashing and Dodge, create a Warrior skill, then select **Dodge** in **Skill trees**. Pick the new skill in **Skill library** and click **Insert between Slashing and Dodge**. The new skill takes Dodge’s position. Dodge and affected lower nodes move down just enough to preserve spacing. For a node with several prerequisites, **Insert after prerequisites** transfers the group and its unlock rule to the inserted skill. Pick a separate custom skill without dependents or a borrowed library skill. Undo reverses the insertion. The editor stops if there is no space or another pack controls a required edit.

Scrolling follows the lowest node on an edited tree. Keep parents above children and leave room between icons. Avoid crossing links where possible. Select a node to see the unlock level and rank cap. The editor reads original English names and descriptions from a supported local ISO in the isos folder. Without a disc, some labels fall back to internal names and descriptions may be missing. The editor validates conflicts across installed packs. If you change the class or delete a skill after editing its layout, clear any unused edits in its previous class.

### Modular spells

Choose **Area spell** for Ring, Cone or Cloud, or **Projectile** for Bolt or Chain. This retains the original `fireRing` template key for existing manifests. The example pack demonstrates the five delivery choices.

| Example | Delivery | Behaviour |
| --- | --- | --- |
| Frost Nova | Ring | An expanding area with cold damage and a timed freeze |
| Chain Lightning | Chain | Seek a nearby target, then jump to others within the initial search area |
| Poison Cloud | Cloud | Repeated damage to enemies caught in the initial area |
| Ember Bolt | Bolt | Travel toward a nearby enemy, with one hit per cast |
| Siphoning Arc | Cone | A forward 90-degree sector with conditional healing on hit |

- Choose physical, fire, cold, poison or shock separately from the particle preset and sounds. Automatic travel uses native emitters for standard single projectiles and rings. Cones and fans use shaped trails.
- Radius controls the area or jump distance. Range controls the initial projectile search. Speed controls travel and expansion. The original ring speed uses the disc timing. Chain hits are capped by the target count.
- Secondary effects combine a status, bonus damage and healing under one condition and chance roll. Wounded checks the caster's health and Finisher checks the enemy's health against half maximum. First is limited to the first contact.
- Freeze suspends normal updates until damage needs processing. Slow skips a percentage of updates. Burn and poison each deal timed damage every 30 updates. Repeated applications can refresh, extend duration or stack strength up to the chosen limit. Healing on hit uses a percentage of the low damage roll including bonus damage, capped by the target's remaining health and the caster's maximum health.
- The targeting diagram is schematic. The 3D pane plays the selected one-handed motion with a character and armor from your ISO. Stance, available clips and cast timing can change the in-game result. The particle effects and sound play in the game.

### Native templates and presentation

Healing aura, Fire weapons, Riposte and Disease bolt retain their native behaviour. Changing away from a modular action clears its specialized combat options. Use Undo to restore them. Riposte is passive and limited to one custom trigger. Active abilities use mana and cooldowns measured in player updates. Power increases by the chosen amount after each rank.

Use **Presentation → Skill icon** to choose from imported icons and 67 distinct built-in icons. The editor reads built-in thumbnails from a local supported ISO in `isos` and stores only the selection for those icons. Details and rank text each accept up to 144 characters with named variables. Leave them empty to use automatic text. Display names accept up to 27 English letters, digits and spaces.

Validate and restart the game to test. Display names, icons and descriptions preserve the gameplay fingerprint. Mechanics changes require matching packs on all players. Rebuild older game installations once when prompted.


## Rank progression and descriptions

On **Skills**, select a skill and choose **Edit progression and descriptions**. The maximum rank comes from **Identity and progression**. There are up to 20 ranks. A star marks each overridden property. Changes in this window take effect together when you choose **Apply changes**. Save the pack and restart the game after applying.

- **Original** uses the main form, including existing per-rank growth, caster matching and fixed companion levels.
- **Fixed** uses one value at every rank.
- **Linear with cap** starts at rank 1 and adds a signed integer at every subsequent rank. A maximum stops growth. For example, a base of 3, change of 2 and maximum of 8 produces 3, 5, 7, 8, 8.
- **Per-rank values** accepts one whole number for each rank. Adjust this list if you change the rank cap.
- **Caster level + offset** applies to companion levels. An offset of zero matches the caster. Negative offsets have a minimum result of 1. The maximum cannot exceed level 60.

Use the slider to compare the selected and next rank. The caster level in the preview is a test input only. Scroll the table horizontally to see every property. Power and damage multipliers are inputs to combat. Enemy resistance and other combat modifiers can change the final damage. For an original action, enable a column in the main form to control its rank values. Original action formulas still run in the game when there is no override.

**Details** describes the ability. **Rank text** describes the values at a given rank. Use the variable menu to insert values at the cursor. A blank field uses the automatic or original text. The game renders both current and next rank buffers and decides which to display according to the selected node and details view. Keep lines short so they fit the in-game panel. Empty summon text now describes the actual group. A second group uses numbered fields such as `{count2}`, `{creature2}` and `{level2}`. A lifetime of 0 means no time limit.

For example, try `{count} x {creature} Lv {level}. HP {health}%, damage {damage}%.` for Honor Guard. To increase the number of companions, raise the active limit as well. Each quantity must stay within its group limit, and the combined active limits cannot exceed six at any rank. Native melee summons use the skeleton constructor. Its enchantment roll affects the native equipment logic, even when the displayed model has no weapon. The Badger uses its own constructor.

Changing only the text leaves the gameplay fingerprint unchanged. Changing progression requires matching gameplay data for all players. Existing manifests keep their original settings without conversion. Changes of skill type or companion can invalidate variables. Remove unavailable overrides or update the text when the editor flags a conflict.
