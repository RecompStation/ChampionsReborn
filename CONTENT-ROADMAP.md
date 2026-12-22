# Gameplay and content roadmap

Framework and future milestones after v0.2.2. Keep the existing game playable with no content packs installed.

## Boundaries

- RecompEngine owns portable C++ registries, events, modifiers, effects, validation and serialization. The Champions adapter connects them to combat, inventory, animation, saves and UI. Map stable namespaced IDs to verified US 2.00 and EU 1.01 hooks and locally extracted assets. Never persist regional addresses or transient table indices.
- Default to Original gameplay with existing fixes. Opt into Reborn gameplay separately from renderer selection. Import a copy into separate progression and preserve the original save.
- Author JSON under Content/Base, Content/Reborn and Content/Expansions/<pack>. Declare versions, dependencies and localization keys. Use one deterministic Python compiler for Windows, Linux and Steam Deck. Recompile only affected caches when definitions change, without rebuilding the ISO.
- Use simulation ticks, explicit rounding, stable ordering and synchronized random streams. Compare a fingerprint of effective gameplay data alongside GameplayVersion before joining. Exclude purely cosmetic settings, platform, paths, display FPS, language and renderer. Explain mismatches and avoid automatic distribution of arbitrary packs.
- Store versioned extension data with each save generation alongside fixed-size records. Preserve character and item identities across transfers, trades and imports. Back up migrations and refuse to overwrite saves with missing dependencies.

## Implementation sequence

Each row lists stages in order.

| Stages | Work |
| --- | --- |
| F1–F12 Framework | Audit hooks and limits, gameplay profiles, manifests and dependencies, stable registries, schema validation, deterministic compilation and caching, regional resolution, events, stats and modifiers, extended saves and migration, multiplayer fingerprints and transfers, launcher controls and regression tests. |
| CC1–CC12 Character compatibility | Implement before custom classes. See below. |
| CI1–CI4 Content integrity | Complete before I1. Automate pack creation and integrity checks in the release and launch workflows. |
| CI5 Character sanity checks | Add checks alongside I1–I10, K1–K12 and C1–C12 as definitions become available. Integrate with CC4 and CC10. |
| I1–I10 Items | Catalogue original IDs, define items, persist instances, apply equipment stats, add affixes, generate rarities, integrate loot and merchants, show icons and tooltips, synchronize trades and drops and pickups, test a collection. |
| K1–K12 Skills | Audit targeting, register skills, implement costs and cooldowns, damage and healing, timed statuses, passive triggers, projectiles and area effects, animation and particles, rank scaling, trees and hotbar, multiplayer synchronization, test abilities such as Flame Nova. |
| C1–C12 Classes | Audit dependencies across seven classes and twelve appearances, extend registry, map compatibility classes, adapt creation UI, configure progression, equipment rules, skill trees, stances and animations, icons and descriptions, saves and imports, lobby and gameplay synchronization, deliver a playable class such as Spellblade. |
| A1–A10 Assets | Icons, textures, weapons, armour, particles, sounds, animations, portraits, validation and cross-platform compilation. Consider editing tools after formats stabilize. |

## Framework v1

| Stage | Implemented boundary |
| --- | --- |
| F1 | Five campaign slots, four party members, 0x4bc78-byte world, 0x4c30-byte character. Keep record sizes and existing class tables intact. |
| F2 | Original is the default. Reborn uses a sibling Reborn/Progress under the same edition and player root. Both work independently of graphics settings. |
| F3 | Read Base, Reborn and installed Expansions directories. Require exact dependency versions and reject cycles. |
| F4 | Register unique pack.local IDs. Never use filesystem order as an ID. |
| F5 | Strict schema 1 manifests. Bounds are 32 packs, 128 KiB each and 64 modifiers total. |
| F6 | Compile one deterministic, content-addressed registry. Invalidate on compiler or manifest changes. Cosmetic labels stay outside the gameplay digest. |
| F7 | Bind pickup to the US goldPickup hook and the EU simulation adapter. The US and EU sites are 0x1DC268 and 0x1DD008 respectively. |
| F8 | Synchronous pickup event on the simulation thread, separate from drawing and frame rate. |
| F9 | The first supported stat is gold. Apply each modifier in ID order, adding first and then scaling by basis points. Use signed 64-bit math, truncate toward zero and clamp valid positive pickups to 1–99,999,999. |
| F10 | Numbered generations carry a content.json dependency record. The migration helper copies an Original generation to a new directory. There is no automatic conversion. |
| F11 | A Reborn room requires the same gameplay version and SHA-256 fingerprint. Campaign and character transfers carry the extension schema byte and 32 digest bytes within the record integrity check. |
| F12 | Select gameplay in its own Gameplay tab on both launchers. Verify package contents, save isolation, mixed-edition negotiation, imports and gameplay. |

### Testing a pack

Rebuild each game once for framework support. Choose Reborn under Options > Gameplay and apply. Reborn includes the first six weapon variants. The new profile requires an updated room service. In a development checkout, for testing with disposable progress, create `Content/Expansions/trial/manifest.json` with this content before the first save.

```json
{
  "schema": 1,
  "id": "trial",
  "version": 1,
  "requires": {"reborn": 1},
  "definitions": [
    {"id": "trial.bonus", "event": "pickup", "stat": "gold", "add": 3, "basisPoints": 500}
  ],
  "labels": {"trial.bonus": {"en": "Gold bonus"}}
}
```

A pickup of 100 becomes 108. Restart after editing the pack. Development expansions run offline with separate progress per gameplay fingerprint. Keep the previous definitions available to reopen earlier progress. No file distribution occurs through the lobby.

Use `engine/tests/rta_content.py` for compilation and migration, `engine/tests/content.cpp` for modifier arithmetic and `dotnet run --project RoomTests -c Release -- --content` after building Rooms in Release for transfer checks. CRPK v2 appends a bounded weapon section. Older modifier-only CRPK v1 packs remain readable. This collection fits inside the disc equipment record, so the character and campaign wire sizes stay unchanged.

## Lightweight content integrity

CI1–CI4 are implemented. CI5 follows the item, skill and class milestones. Keep the release process automatic across Windows, Linux and Steam Deck. Use the same gameplay rules for US 2.00 and EU 1.01 regardless of renderer.

| Stage | Work |
| --- | --- |
| CI1 | Keep JSON for development. Have both release packagers distribute a deterministic binary `Content/Reborn.pak` in place of editable gameplay definitions. |
| CI2 | Generate the reference fingerprint from the compiled gameplay data during packaging and embed it in the game build independently of the installed pack. |
| CI3 | Check the installed pack at startup. Offer repair for missing or unreadable data. Warn about valid modified content and allow offline play. |
| CI4 | Block modified gameplay content in the standard client before hosting or joining regular multiplayer. Retain F11's peer fingerprint and gameplay version checks. |
| CI5 | Validate multiplayer character imports against the active definitions. With items, check equipment IDs and modifier ranges. With skills, check rank limits. With classes and progression, check equipment restrictions, levels and obtainable attribute budgets. |

The portable pack format uses a CRPK header, little-endian version and row count, sorted length-prefixed IDs, signed additive and basis-point values and a SHA-256 trailer for accidental damage. The reference is the existing fingerprint of canonical gameplay data. It is embedded separately in both release loaders and the Windows launcher and Linux bridge. This preserves the F11 save and room identity.

Test clean, modified, missing and corrupt packs. Add valid and out-of-range import tests during CI5. Keep limits in gameplay definitions so new content inherits the checks. These checks deter casual edits. They cannot prove that a client is unmodified or that a legal item was earned. No signing service or manually maintained server allowlist is planned.

## Character compatibility

Campaigns and lobbies select gameplay rules independently of renderer and ISO. Derive eligibility from actual data. Never silently strip items, replace a class or synchronize divergent copies.

| Stage | Work |
| --- | --- |
| CC1 | Persistent character identities across profiles and imports |
| CC2 | Track required packs for classes, skills, gear and progression |
| CC3 | Register Original and Reborn rulesets, including Classic and Reborn Arena |
| CC4 | Validate representability and progression limits at load and import |
| CC5 | Upgrade Original characters into separate Reborn copies |
| CC6 | Offer a preview and explicit compatible copy for removable incompatibilities. Reject unsupported classes |
| CC7 | Upgrade campaigns by copy with quests, areas and party intact |
| CC8 | Select gameplay rules in the lobby before readying |
| CC9 | Show compatibility, upgrade, conversion or blocked status with reasons |
| CC10 | Validate and synchronize every character before start |
| CC11 | Use temporary Classic or Reborn Arena representations. Preserve actual builds and discard match-only changes |
| CC12 | Test mixed editions, platforms, imports, Arena exit and save recovery |

## I1 through I10 - first playable collection

| Stage | Implemented scope |
|---|---|
| I1 | Compare all 607 catalogue keys from local US 2.00 and EU 1.01 builds. Author by base key. The first family covers 44 bows, blades and axes. |
| I2 | Compile up to 32 namespaced weapon definitions, sorted by ID. The part after the dot supplies the title, with underscores separating words. |
| I3 | Persist identity in the existing 72-byte item. The lookup key combines the stable base, a marker in the third unused damage argument and the two authored effects. Pack identity guards the save. |
| I4 | Use native damage increase so the equipment system handles equipping, swapping and removal. |
| I5 | Add a passive fire, cold, shock or poison damage range. Replace random damage affixes on a fresh roll. Keep requirements and other effects. Skip candidates without room for both effects. |
| I6 | Uncommon, rare and epic definitions have their own integer weights. Sample the current simulation seed without consuming another random number. |
| I7 | Apply lootBP and shopBP independently to eligible rolls of that base. 100 basis points equals 1%. No changes to quest grants or existing gear. |
| I8 | Color the native tooltip title by rarity. Uncommon is green, rare is blue and epic is purple. Keep the original model, icon and stat lines. |
| I9 | Carry effects in the existing inventory, sale, transfer, drop and pickup records. Validate marked weapons in imported heroes, transferred campaigns and decoded drops. |
| I10 | Exercise the collection with portable registry tests and the Windows two-client import fixture. Check both host directions. Linux and Steam Deck gameplay still need a runtime check. |

The previous empty Reborn generation can be opened with this first collection. The next successful save records the collection fingerprint in a new generation. Original saves remain separate. Future changes to an effect tuple need an explicit migration.

## Adding weapons to merchant stock

Edit the top-level `merchants` object in [Content/Reborn/manifest.json](Content/Reborn/manifest.json). For example, to keep Emberfang and add a 25% chance of two Briars, use this list for Firiona in the hub.

```json
"hub": [
  { "item": "reborn.emberfang", "chance": 100, "quantity": 1 },
  { "item": "reborn.briar", "chance": 25, "quantity": 2 }
]
```

- Use an existing Reborn weapon ID from this pack or a declared dependency. Each ID can appear once per area. The supported area keys are `hub`, `hub2`, `islgnome` and `stobonus`. An empty list adds nothing.
- Each entry gets one percentage check (integer 1 through 100) per fresh stock generation. A success adds the specified number of individual weapons. The total configured quantity per area across packs cannot exceed four. Full lists keep their original items and skip excess copies.
- The game rolls ordinary stock first, then adds extras before sorting by price. Opening the same stock again does not add more copies. A weapon's independent `shopBP` roll can produce additional copies. Set it to zero to offer that weapon only through configured entries in shops. Loot uses `lootBP` separately.
- Rebuild both setup packages with `./Release.ps1` after editing the source manifest. Both clients need the same gameplay fingerprint for multiplayer. Rebuild an older ISO runner once if prompted. Original gameplay ignores these additions. The shipped merchant update accepts the prior official collection saves. Custom configurations need separate progress.

### Testing weapon prices

To make Emberfang free, add `"price": 0,` directly below `"rarity": "rare",` in the `reborn.emberfang` weapon definition. Keep the merchant entry unchanged. The override applies to all copies of that weapon, including random rolls, in every shop. Use whole gold values from 0 through 9,999,999. Removing the field restores native pricing.

The override sets the final purchase price. Resale pays one tenth of that amount, rounded down. A free weapon sells for zero. The game still sorts by its original valuation. Price changes alter the gameplay fingerprint, so test with separate progress and matching content. Restart the development game after edits. Packaged installations use the compiled pack.

## First playable test

Emberfang uses the shortsword model, a native damage increase of 8 and 2 to 5 fire damage. The two-client collection test imports all six weapons from a temporary card, validates the name buffer and item codec, then checks that Emberfang transfers from guest to host through a drop and pickup. Follow up with a manual equip and damage comparison, a full merchant purchase and resale cycle, and a Linux or Steam Deck gameplay session.
