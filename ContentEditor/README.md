# Reborn Content Editor

Open `RebornEditor.exe` in the checkout. This Windows x64 desktop tool runs independently of the launcher. It needs .NET 10 Desktop Runtime, the checkout's Content and engine folders, and the existing portable Python or Python 3 on PATH. Keep `ContentEditor/compiler.py` in place. The editor does not require an ISO or running game.

## Move a pack into a release

1. Use **Save as expansion** to install a draft in `Content/Expansions/<id>`. Test it locally.
2. From the default Reborn screen, click **Open vanguard (testing)** or select your expansion
   from **Open testing pack** if several are installed. This opens the installed pack on the
   **Pack** tab. Save edits and choose **Promote to official**. The same button appears in
   the sidebar on Items, Shops and Sets. Example files under `examples` are separate drafts.
   The editor validates the release without local test dependencies, then moves the folder
   to `Content/Official/<id>`. It keeps the pack ID and refuses to overwrite an existing folder.
3. Check the sidebar status. **Official** means the pack is included in the next build.
   The development launcher reads official sources at each game start. Save edits and relaunch
   the game to test them. The launcher window can stay open. No release build is needed.
   Other testing packs can still make your local session modified. Follow [the release guide](../RELEASING.md)
   to build and publish both setups.

Use **Pack > Move to testing** to remove an official source from future builds. Move dependent
packs back first. Removing items can make older saves incompatible. Base and Reborn are fixed
sources. Save upgrades apply to compatible official progress only. Testing saves stay separate.

## Preview an item

The preview stays beside the **Items** form and updates automatically when you select an item, change its base or undo an edit. It reads the launcher's disc.path or you can use **ISO…** for this session only. Previewing requires your local US 2.00 or EU 1.01 disc and the matching launcher build. Keep the published helper in `ContentEditor/out`. Regular editing works without a disc.

For armor, weapons and shields, switch between **Equipped** and **Item only**. **Character** offers all 12 character models across seven races. Character and variant selections never change the manifest. Other items use standalone models, sometimes shared across a family.

The game and editor select armor by the wearer's race and body model, independent of class. **Equivalent armor** matches Erudite cloth 1/2/3/4 to leather/chain/plate/Champion for other races by slot and tier. For example, `cloth4armor1` and `champbody1` show the same chest model on a given character. Each base keeps its own stats and equip requirements. The game chooses its own variant.

The editor lists 135 weapons and 64 shields. The fourth-tier shields are at the end of the shield list. The disc assigns `rshield4` the same model as `gshield2`.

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
New armor starts at Leather 1 on the chest and uses standard bases. Opening or duplicating
existing armor keeps its saved base. Choose Champion 1–4 for the matching Erudite Cloth 4 styles.
The editor shows the corresponding Erudite cloth and other races' styles together.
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

1. Choose **New** and enter a lowercase ID such as `trial_gear`. The new pack depends on Reborn. To work with an existing pack instead, choose **Open** or **Pack** and select an example or installed expansion.
2. Choose **Items → Add item**. Select a family and short ID. The compiler supplies the base lists. Keep IDs stable once a save uses them.
3. Set the price to 0 for free stock or leave it blank for native pricing. A weight of 100 means 1%. Advanced items may use zero for both weights when testing through a fixed shop offer. Each advanced item can have up to four effects and requirements combined. Consumables support a level requirement only.
4. For a guaranteed test offer, choose **Add to shop**, set chance to 100 and quantity to 1. Use **Shops** to edit offers in the four engine locations. Capacity includes other installed packs. Offers roll on fresh stock. Duplicate offers from another pack are rejected.
5. Use **Sets** to add a bonus and assign enough distinct pieces. The Set rarity requires membership. Detaching a Set-rarity piece changes its rarity to Rare.
6. Choose **Validate pack**. The compiler checks the draft in place of the installed pack with the same ID, or alongside installed content for a new ID. Validation includes a binary pack round trip.
7. **Save** or **Ctrl+S** validates and updates the open manifest without a prompt or backup. If another app changed the file, reopen it or save a separate copy. **Save as** writes a JSON copy and **Save as expansion** targets `Content/Expansions/<id>/manifest.json`. Replacing a different file requires confirmation. Undo history resets on opening or saving. Keep draft copies outside Content. Editing the built-in Reborn manifest changes the source for future builds.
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

The offscreen check expects the original Reborn and Vanguard examples. It saves previews and temporary test files in the new directory. The shared compiler stays in `engine/scripts/rta_content.py`. The editor is excluded from both game packages.
