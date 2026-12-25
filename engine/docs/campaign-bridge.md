# Champions of Norrath campaign bridge

## Resume here — universal save verification

See the [four-disc audit](campaign-bridge-audit.md) and [S1–S20 verification record](universal-saves.md). Both native RTA regional round trips passed on Windows. The second campaign is simulated. Device checks and end-to-end lobby coverage remain open.

The next bridge work is B11, separate optional disc registration. Keep the active RTA ISO unchanged. Track Kelethin terrain decoding and character handoff as prototype gates. Require validated spawn mappings for different Faydark layouts before enabling real CON transfers.

## Product decision

Keep Champions Reborn and the player's verified Return to Arms (RTA) installation as the gameplay host. Offer Champions of Norrath (CON) as an optional campaign sourced from a second, locally supplied disc. Do not distribute disc data, change the active RTA ISO when importing CON or require CON to play RTA.

After choosing Campaign, show **Champions of Norrath** and **Champions Return to Arms** before difficulty and character options. Use the same flow in local play and for the host in the existing online lobby. Offer a clear setup message if the optional campaign is unavailable. Preserve existing RTA saves, Arena modes and offline play.

Keep RTA's character creation, independent races and classes, level cap, skill trees, passives, custom assets, equipment, comparisons, rarity colours, loot beams, renderer options and pack rules. Give each campaign its own world state, quest flags, transitions, encounter tables, dialogue and rewards. Translate local content IDs through versioned campaign mappings. Keep characters portable with explicit validation for missing content.

## Delivery plan

| Stages | Work and exit criterion |
| --- | --- |
| B1–B10 | Complete. The [audit](campaign-bridge-audit.md) supports a limited prototype after S20. |
| S1–S20 | Universal saves and shared character library. Verify RTA region switching, migration, recovery and independent campaign progress before B11. |
| B11–B20 | Game Library, separate CON identity and cache, layer-aware resolver, import checks, campaign registry and offline/online selection. A missing or unsupported CON ISO leaves RTA usable. |
| B21–B30 | Convert world geometry, materials, lighting, models and animation. Preview a complete starting scene from each donor with both RTA hosts. |
| B31–B40 | Collision, movement, camera, minimap, doors, breakables, waypoints, procedural areas and transitions. Walk and revisit the first area without losing state. |
| B41–B50 | Creature definitions, AI, factions, equipment, hit events, boss phases and loot. Defeat a CON enemy with a custom RTA ability. |
| B51–B60 | Script interpreter compatibility, named native calls, quest state, NPCs, shops, dialogue, voice, local disc media and cutscenes. Exercise progression through every act. |
| B61–B70 | Map original items and unique rewards, merchants, drops and balancing. Test buying, equipping, selling and pack conflicts. |
| B71–B80 | Integrate real CON world state, quest items, difficulty and progression rules with universal saves. Verify both directions of unfinished campaign switching across all four regional pairings, including migrated RTA saves. |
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

## Universal saves

**Design goal:** One persistent character can move between unfinished campaigns at any time after saving. Each campaign run remembers its own world. Continuing a run loads the latest saved character by stable ID, even if the character last played elsewhere. Switching requires neither completion nor repeated imports.

| Shared character library | Separate for each campaign run |
| --- | --- |
| Name, appearance, race, class, level, XP, attributes, skills, passives, equipment, inventory, gold, consumables, enchantments and custom items | Campaign and run IDs, party references, location, difficulty, story and quest flags, quest items, unlocked areas, waypoints, bosses, NPCs and claimed rewards |

### S1–S5 · Understand existing saves and define the format

1. **S1** Inventory US and EU RTA profiles, legacy saves, Reborn versions and custom content metadata. Collect representative test copies.
2. **S2** Compare equivalent saves across regions. Identify edition-specific fields, limits and checks that need conversion.
3. **S3** Define versioned character and campaign records with stable character IDs. Link runs to characters independently of names, ISO region and platform.
4. **S4** Map regional item, skill, world and quest identifiers to stable IDs. Keep local language and disc paths outside portable data.
5. **S5** Specify migration and compatibility rules. Support older saves in newer releases through tested migrations. Refuse unsupported newer formats without overwriting them.

### S6–S10 · Migrate and protect progress

6. **S6** Build the shared library and RTA readers and writers. Keep saves available when the active ISO region changes.
7. **S7** Back up original profiles automatically before migration. Validate the converted copy before switching and provide a restore path.
8. **S8** Migrate supported US and EU saves together. Preserve distinct same-name characters and conflicting slots. Repeating migration must not duplicate records.
9. **S9** Validate required packs and content mappings. Preserve unavailable items and explain missing dependencies before loading a run that needs them.
10. **S10** Commit character and active world changes together. Test interrupted writes, stale saves and recovery without rolling back another campaign's character gains or duplicating rewards.

### S11–S15 · Character selection and switching

11. **S11** Show the same character library after campaign selection in local play and through the existing lobby. Show eligible runs for the selected character and campaign.
12. **S12** Offer **Continue Campaign** to resume a chosen run with the latest character. Restore only that run's world and quest items.
13. **S13** Offer **New Campaign** to start a separate run with the selected character while preserving existing runs.
14. **S14** Offer **Create Character** for a fresh start and **Duplicate Character** for an independent branch with a new ID. Keep existing runs linked to the original.
15. **S15** Save before switching. If the save fails, keep the current session available for retry. Prevent older snapshots from silently replacing newer character data.

### S16–S20 · Verify portability before B11

16. **S16** Save, resume, change equipment and save again on US → EU → US RTA and the reverse. Check character and world data after each switch.
17. **S17** Transfer the same library between Windows, Linux and Steam Deck. Verify manual transfer independently of any cloud service.
18. **S18** Test older Reborn migrations, missing packs, duplicate names, damaged files, backups and recovery. Verify the original profiles remain intact.
19. **S19** Simulate two unfinished campaigns. Switch repeatedly in both directions, including after restarting. Check spent gold, consumed items, skill gains, quest isolation and independent duplicates.
20. **S20** Record the tested version, region and platform combinations and unresolved limits. Require successful RTA round trips, recovery and simulated switching before B11. Reserve real CON and multiplayer verification for B71–B80 and B81–B90 respectively.

### Acceptance example

Save CON in Act 3 at level 18. Start RTA with that character, reach level 27, change equipment and save. Continue CON in Act 3 at level 27 with the new equipment. CON quest items return, RTA quest items stay in RTA, and spent gold stays spent. Advance in CON and return to RTA at its previous location with the latest character. Neither campaign needs to be finished. Repeat with a real CON save once available.

## First playable milestone

Before scaling conversion to every zone, use a narrow slice of B11–B80. Load Kelethin, walk on its collision, interact with an NPC, transition to a combat encounter, defeat a CON enemy with a custom RTA skill, collect loot, then save and reload. Verify the sequence with no changes to the RTA campaign. Stop and reassess if scripts, navigation or enemy behaviour cannot be mapped reliably. No fallback to launching a second game.

Test all four local pairings (US/US, US/EU, EU/US, EU/EU in host/donor order), then mixed clients across Windows, Linux and Steam Deck. Match simulation data and bridge version separately from local language and presentation. Keep world state scoped to each run, validate shared characters on join and reconnect, and never send assets to another player. Consider a continuous CON → RTA story only after progression, balance and transfer rules have been tested.
