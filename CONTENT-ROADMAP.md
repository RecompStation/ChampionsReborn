# Gameplay and content roadmap

Design proposal for work after v0.2.2. Keep the existing game playable with no content packs installed.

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
| I1–I10 Items | Catalogue original IDs, define items, persist instances, apply equipment stats, add affixes, generate rarities, integrate loot and merchants, show icons and tooltips, synchronize trades and drops and pickups, test a collection. |
| K1–K12 Skills | Audit targeting, register skills, implement costs and cooldowns, damage and healing, timed statuses, passive triggers, projectiles and area effects, animation and particles, rank scaling, trees and hotbar, multiplayer synchronization, test abilities such as Flame Nova. |
| C1–C12 Classes | Audit dependencies across seven classes and twelve appearances, extend registry, map compatibility classes, adapt creation UI, configure progression, equipment rules, skill trees, stances and animations, icons and descriptions, saves and imports, lobby and gameplay synchronization, deliver a playable class such as Spellblade. |
| A1–A10 Assets | Icons, textures, weapons, armour, particles, sounds, animations, portraits, validation and cross-platform compilation. Consider editing tools after formats stabilize. |

## First playable test

Build Emberfang using an existing sword model, a stat modifier, a passive and a tooltip. Verify equip, save, reload, import and transfer on both editions with each hosting. Compare simulation outcomes across Windows and Linux, reject mismatched packs safely and confirm switching back to Original leaves original characters intact.
