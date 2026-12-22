# Reborn Content Editor

Open `RebornEditor.exe` in the checkout. This Windows x64 desktop tool runs independently of the launcher. It needs .NET 10 Desktop Runtime, the checkout's Content and engine folders, and the existing portable Python or Python 3 on PATH. Keep `ContentEditor/compiler.py` in place. The editor does not require an ISO or running game.

## Preview an item

The preview stays beside the **Items** form and updates automatically when you select an item, change its base or undo an edit. It reads the launcher's disc.path or you can use **ISO…** for this session only. Previewing requires your local US 2.00 or EU 1.01 disc and the matching launcher build. Keep the published helper in `ContentEditor/out`. Regular editing works without a disc.

For armor, weapons and shields, switch between **Equipped** and **Item only**. **Character** offers all 12 character models across seven races. Character and variant selections never change the manifest. Other items use standalone models, sometimes shared across a family.

The game and editor select armor by the wearer's race and body model, independent of class. **Equivalent armor** matches Erudite cloth 1/2/3/4 to leather/chain/plate/Champion for other races by slot and tier. For example, `cloth4armor1` and `champbody1` show the same chest model on a given character. Each base keeps its own stats and equip requirements. The game chooses its own variant.

To find the 40 Cloth 4 and Champion bases, choose **Armor** and type `cloth4` or `champ` in the base selector. Each family has four tiers of chest armor, boots, gloves, helmets and leggings.

Weapons and shields use the character's attachment points and idle pose. Missing stances use the sandbox motion transfer. Where a bow or polearm grip is absent, the preview uses the character's hand position with the corresponding Barbarian grip orientation. Placement may differ during gameplay.

Drag to rotate, scroll to zoom, right-drag to pan and double-click to reset. The camera stays in place when comparing variants and characters.

## Make a test pack

1. Choose **New** and enter a lowercase ID such as `trial_gear`. The new pack depends on Reborn. To work with an existing pack instead, choose **Open** or **Pack** and select an example or installed expansion.
2. Choose **Items → Add item**. Select a family and short ID. Use **elemental weapon** for the original damage and element fields, or **weapon** for the advanced effects and requirements. The compiler supplies the base lists. Keep IDs stable once a save uses them.
3. Set the price to 0 for free stock or leave it blank for native pricing. A weight of 100 means 1%. Advanced items may use zero for both weights when testing through a fixed shop offer. Each advanced item can have up to four effects and requirements combined. Consumables support a level requirement only.
4. For a guaranteed test offer, choose **Add to shop**, set chance to 100 and quantity to 1. Use **Shops** to edit offers in the four engine locations. Capacity includes other installed packs. Offers roll on fresh stock. Duplicate offers from another pack are rejected.
5. Use **Sets** to add a bonus and assign enough distinct pieces. The Set rarity requires membership. Detaching a Set-rarity piece changes its rarity to Rare.
6. Choose **Validate pack**. The compiler checks the draft in place of the installed pack with the same ID, or alongside installed content for a new ID. Validation includes a binary pack round trip.
7. **Save as** writes a JSON copy, **Save** updates the open file, and **Save as expansion** targets `Content/Expansions/<id>/manifest.json`. A confirmed replacement creates a dated .bak file beside the original. Undo history resets on opening or saving. Keep draft copies outside Content. Editing the built-in Reborn manifest changes the source for future builds.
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
