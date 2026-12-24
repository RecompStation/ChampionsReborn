# Champions of Norrath campaign bridge

## Resume here — paused during B1–B10

The US CON feasibility audit is complete against both US and EU RTA hosts. All 58 worlds yielded geometry. Six native model and equipment probes passed. Kelethin terrain textures failed to decode, and both RTA hosts return zero immediately for two CON character-selection calls. No playable campaign was tested. B11 has not started.

1. Check the project's `isos` folder for the player's **European Champions of Norrath** ISO. Only US CON and both RTA editions were present at the pause.
2. With all four images available, run the [audit and native probe commands](campaign-bridge-audit.md#b10--exit-criteria-and-reproduction). Compare EU CON against US CON and both RTA hosts. Record regional differences and update the audit matrix and B10 decision.
3. If the results support proceeding, start B11 with separate optional disc registration. Keep the active RTA ISO unchanged. Track terrain decoding and character handoff as gates for the Kelethin prototype.

## Product decision

Keep Champions Reborn and the player's verified Return to Arms (RTA) installation as the gameplay host. Offer Champions of Norrath (CON) as an optional campaign sourced from a second, locally supplied disc. Do not distribute disc data, change the active RTA ISO when importing CON or require CON to play RTA.

After choosing Campaign, show **Champions of Norrath** and **Champions Return to Arms** before difficulty and character options. Use the same flow in local play and for the host in the existing online lobby. Offer a clear setup message if the optional campaign is unavailable. Preserve existing RTA saves, Arena modes and offline play.

Keep RTA's character creation, independent races and classes, level cap, skill trees, passives, custom assets, equipment, comparisons, rarity colours, loot beams, renderer options and pack rules. Give each campaign its own world state, quest flags, transitions, encounter tables, dialogue and rewards. Translate local content IDs through versioned campaign mappings. Keep characters portable with explicit validation for missing content.

## Delivery plan

| Stages | Work and exit criterion |
| --- | --- |
| B1–B10 | Read-only feasibility audit. Record evidence, differences and risks for each disc. See the [audit](campaign-bridge-audit.md). |
| B11–B20 | Game Library, separate CON identity and cache, layer-aware resolver, import checks, campaign registry and offline/online selection. A missing or unsupported CON ISO leaves RTA usable. |
| B21–B30 | Convert world geometry, materials, lighting, models and animation. Preview a complete starting scene from each donor with both RTA hosts. |
| B31–B40 | Collision, movement, camera, minimap, doors, breakables, waypoints, procedural areas and transitions. Walk and revisit the first area without losing state. |
| B41–B50 | Creature definitions, AI, factions, equipment, hit events, boss phases and loot. Defeat a CON enemy with a custom RTA ability. |
| B51–B60 | Script interpreter compatibility, named native calls, quest state, NPCs, shops, dialogue, voice, local disc media and cutscenes. Exercise progression through every act. |
| B61–B70 | Map original items and unique rewards, merchants, drops and balancing. Test buying, equipping, selling and pack conflicts. |
| B71–B80 | Campaign-scoped saves, migration, imports, cross-campaign character transfer, difficulty and progression rules. Round-trip old RTA saves and new CON campaigns. |
| B81–B90 | Existing lobby and relay, campaign/version negotiation, deterministic IDs and seeds, guest validation and reconnect/load. Reject missing or incompatible content before gameplay. |
| B91–B100 | Editor integration, all-act regression runs, localisation, balancing, compatibility matrix, packaging and release. |

## B1–B10 checklist

1. **B1** Identify actual discs, revisions, sizes, boot ELF and fingerprints.
2. **B2** Enumerate both DVD layers, validate extents and compare duplicate paths.
3. **B3** Map archives, world bundles and collisions with host resource names.
4. **B4** Probe mesh, terrain and texture-bank compatibility with existing readers.
5. **B5** Check object records, starting area, collision and procedural generation unknowns.
6. **B6** Compare character models, animation headers, equipment stores and gameplay boundaries.
7. **B7** Inspect scripts, imports, ELF bindings, quest and encounter dependencies.
8. **B8** Inventory dialogue, localisation, cutscenes and media. Identify regional differences.
9. **B9** Audit launcher, save and online assumptions. Design region-independent identities.
10. **B10** Publish measured compatibility, unresolved blockers and a go/no-go decision for a limited prototype.

## First playable milestone

Before scaling conversion to every zone, use a narrow slice of B11–B80. Load Kelethin, walk on its collision, interact with an NPC, transition to a combat encounter, defeat a CON enemy with a custom RTA skill, collect loot, then save and reload. Verify the sequence with no changes to the RTA campaign. Stop and reassess if scripts, navigation or enemy behaviour cannot be mapped reliably. No fallback to launching a second game.

Test all four local pairings (US/US, US/EU, EU/US, EU/EU in host/donor order), then mixed clients across Windows, Linux and Steam Deck. Match simulation data and bridge version separately from local language and presentation. Keep saves and transfers scoped to a campaign, and never send assets to another player. Consider a continuous CON → RTA story only after progression, balance and transfer rules have been tested.
