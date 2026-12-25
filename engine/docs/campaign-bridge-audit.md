# Campaign bridge feasibility audit

**B10 complete. Proceed to a limited Kelethin prototype after [universal saves](campaign-bridge.md#universal-saves).** The two donors share a viable starting area. Terrain decoding and character handoff remain open. The matrix covers static comparisons against the hosts and native asset probes per donor. No campaign, save transfer or multiplayer session was run.

| RTA host | US CON | EU CON |
| --- | --- | --- |
| USA 2.00 | 74/74 imports found | 75/75 imports found |
| Europe 1.01 | 74/74 imports found | 75/75 imports found |

## B1 • Identity

The US CON image boots SLUS_205.65, revision 1.02, NTSC, 8,319,303,680 bytes.

- Image SHA-256 `76c661a42d912cecfdf513ff809cd77621a4aaa5f8c63f336ef50ddfc5e6dd0b`
- ELF SHA-256 `9a60f13c5c316d619a288821cc9496cc61864106b7872b52ee141caed3756ff0`

The EU CON image boots SLES_523.25, revision 1.02, PAL, 8,522,956,800 bytes.

- Image SHA-256 `727df7d1c987e9985c2017add1e2c0799c87eeb428eb63f35c65c6d155b1563b`
- ELF SHA-256 `db4c737d1c5841343b3de85598d8e2c49a9a7110e9ccb28715694639f4c19fcc`

The image and ELF digests for SLUS_209.73 and SLES_530.39 match [both RTA profiles](../profiles.json). Keep the optional disc in a separate campaign catalogue so it cannot become the active RTA boot profile.

## B2 • Disc layout

US CON has two filesystem bases at sectors 0 and 2,050,720. Layer one has 641 files including 25 GOBs. Layer two has 530 including 34 GOBs. All 427 repeated paths had identical SHA-256 digests, leaving 744 logical files. The shared actintro.gob accounts for the duplicated world. A first-layer-only scan misses 33 worlds. Preserve the campaign, disc fingerprint, layer, archive and member path in the resolver. Fail on conflicting duplicates until an explicit mapping exists.

EU CON has bases at sectors 0 and 2,077,216. The first layer has 639 files and 25 GOBs under `bg/data/`. The second has 492 files and 34 GOBs under `data/`. All 1,131 paths are distinct. Comparing the two roots by relative filename found 389 pairs. 387 matched byte for byte, including actintro.gob. The French and German text archives differ (B8). Preserve both roots and use full archive paths. Neither image had a conflicting duplicate at the same full path.

## B3 • Archives

The survey found 567 LMP containers including nested bundles and 12,802 members, compared with 941 containers on US RTA and 942 on EU RTA. US CON has 58 GOBs and 58 each of WORLD, OB and SCR. Namespace resources because intro.world occurs in both games. Resolve companion files by container. The internal world names for hateex1.gob, hatein1.gob and islcave1.gob are hate.world, hatein.world and tic.world respectively.

EU CON has 944 containers and 23,884 members. Its 59 WORLD/OB/SCR triples represent the same 58 distinct GOB stems as US CON plus a second actintro. EU faydark1.gob and faydark2.gob contain gaydark1 and gaydark2 LMP and WORLD names. Resolve the TEX beside the outer GOB using its stem. The original fixed `bg/data/` lookup missed 33 EU mappings. The counts below include both EU actintro paths and repeated resources across roots.

## B4 • Geometry and textures

| Measurement | US CON | EU CON | Each RTA host |
| --- | ---: | ---: | ---: |
| Placements decoded | 234,016 | 218,971 | 168,503 |
| Triangles including repeats | 76,306,360 | 72,544,770 | 46,510,595 |
| VIF entries producing geometry | 1,808 | 3,425 | 2,323 |
| Direct / grouped / unmapped worlds | 22 / 36 / 0 | 25 / 34 / 0 | 112 / 0 / 8 |

Kelethin yielded 544 placements and 170,153 triangles. The native probe failed at the texture alphabet check in [assets.hpp](../runtime/include/champions/assets.hpp#L134). The sampled bank at offset 3,072 gave 527,477,833 where the decoder expects 256–270. An RTA hub sample gave 270. Investigate bank boundaries and compression before modifying the decoder. Keep validation intact.

22 US CON worlds have direct references. Another 36 account for 210,063 placements and 14,045 variant banks. Their directories can span multiple sectors. Integer division of the texture key by four matches the bank group, but the remainder's role in selecting variants needs validation. Test one grouped world alongside Kelethin. The same survey classified 112 RTA worlds as direct and left eight unmapped on each host.

EU grouped worlds account for 187,876 placements and 13,111 variant banks. Neither donor reported a variant count mismatch. Both yielded the same Kelethin counts and the same native texture rejection. Bank lookup alone cannot prove successful texture decoding.

Matching by outer GOB stem and hashing the WORLD members yielded 56 identical pairs. Faydark 1 has 10,271 US placements versus 2,728 EU. Faydark 2 has 11,916 versus 3,615. The difference goes beyond filenames. Validate collision and spawn mappings before carrying positions between editions.

## B5 • World objects

The US disc yielded 43,664 object records and 270 distinct first-field labels. 149 labels were absent from the host comparison using case-sensitive matching. Each host yielded 18,687 records and 294 labels. These labels only suggest candidate mappings. Test walkable surfaces, bridges, blocked edges, triggers, spawn points and return transitions in Kelethin. Check procedural area persistence and deterministic seeds separately.

EU yielded 41,949 records and 269 labels, 148 absent from each host. Only US has EdgeMarker3e. OB member hashes differ for anthill1, faydark1, faydark2 and intro. Use stable object mappings before restoring quest flags or encounters by index. Kelethin WORLD, OB and SCR match across editions.

## B6 • Models and equipment

3,715 of 3,716 US and 7,382 of 7,384 EU ANM entries passed basic header checks. Every exception was a 116-byte examanim.lmp/skintest.anm reporting zero bones, present under both EU roots. Keep it out of automatic conversion pending review. The native loader accepted all six samples below with one texture each on each disc. The equipment counts also agree across donors.

| Asset and clip | Triangles | Frames |
| --- | ---: | ---: |
| Goblin attack1 | 4,382 | 59 |
| Wood elf king idle | 12,061 | 79 |
| Save point rise | 1,284 | 29 |
| eqcache bf_chainbody/11 | 3,576 | 0 |
| eqcache2 bf_chainbody/11 | 1,613 | 0 |
| wcache amulet/1 | 694 | 0 |

The three equipment stores in table order yielded 3,686, 3,686 and 3,869 pairs versus 5,842, 5,824 and 5,279 on each host. Retain host character and equipment logic. Validate skeleton attachment, animation events, hit timing, AI and item identifiers independently.

## B7 • Scripts and native functions

All 58 scripts parsed using a 96-byte prefix, payload-relative table offsets and 24-byte entries. Kelethin has 32 exports and 17 imports including addQuest, newWorld, startDialog and getRand. The ELF scan follows contiguous name and executable pointer pairs around addQuest. It found 121 bindings on US CON and 191 on each host. All 74 distinct CON imports resolve by name on both hosts. 23 are unused by RTA scripts.

All 59 EU script entries parsed. Both CON executables expose the same 121 binding names. SCR hashes differ in battle1, faydark1 and faydark2. EU battle1 adds dialogRunning. All 75 EU imports resolve by name on both hosts, with 24 unused by RTA scripts. Check the dialogue wait in battle1 before allowing mixed-region simulation.

**Two matches are misleading.** Both RTA editions immediately return zero for setupPlayerSel and startPlayerSel. Neither CON edition has this immediate return. Route kelsel and kelsel2 through Reborn character selection and test the expected script continuation. printVal returns zero on all four discs. newWorld and newWorldAlways share an address within each executable. Check transition semantics, script arguments, quest state, boss phases and controlVehicle in bronzeht, gnomehub and gothic1 before assuming equivalent behaviour.

## B8 • Dialogue and regional resources

| Resource check | US CON | EU CON |
| --- | ---: | ---: |
| DBIN entries fitting a 1,096-byte stride | 118 | 125 |
| CUT headers within basic bounds | 566 | 573 |
| VAG / TEX / ETEX members | 3,714 / 2,424 / 65 | 7,289 / 4,602 / 73 |
| UNI / M2V members | 10 / 1 | 13 / 2 |
| Loose VAT / PAT files | 60 / 0 | 0 / 61 |

With repeated GOBs collapsed, the same 118 area/dialogue keys exist in both regions. One DBIN differs in gnomehub. Of 566 US area/cutscene keys, 556 occur in EU and one shared CUT differs in intro. Check alternative references and triggers before inferring missing scenes. EU gtext_fr.lmp and gtext_ge.lmp differ between roots. Select by source path and language, and validate timing, voice and subtitles during B51–B60. This was a metadata survey with no playback.

## B9 • Launcher, saves and multiplayer

The Windows DiscProfiles and Linux launcher select one RTA installation. Keep disc.path unchanged and store the optional donor separately. The room validator in [rta_room.cpp](../runtime/src/rta_room.cpp) expects a 0x4bc78-byte campaign, a host catalogue level of at most eight characters and one to four validated players. Preserve legacy RTA validation. Add a versioned campaign envelope, campaign-specific level catalogue and independent quest state. Validate portable characters against installed packs before transfer.

Use the existing lobby. Agree on campaign, bridge version, normalised gameplay mappings, script adapters, pack hashes and seeds before loading. Verify each client's local installation separately and exclude presentation-only language differences from simulation matching. Reject unsupported combinations with a setup message. Never transfer assets through the relay.

For S4 and B71–B90, retain a layout version with each checkpoint. Test safe spawn mappings for both Faydark areas. Until equivalent gameplay is validated, block incompatible resumes and mixed-region sessions with an explanation while preserving the original save. Test altered scripts and object records separately from translated text.

## B10 • Exit criteria and reproduction

Run from the repository root with local disc paths. The first command emits JSON. The second compiles the native probe in a temporary directory. Without disc arguments the test only checks malformed inputs.

```powershell
$python = "engine/tools/portable/python/python.exe"
& $python -B engine/scripts/con_audit.py (Get-ChildItem isos/*.iso).FullName
& $python -B engine/tests/con_bridge.py (Get-ChildItem isos/*Norrath*.iso).FullName
```

For the supplementary regional comparisons, use Survey.digest on each pair of EU files with the same suffix below bg/data/ and data/. Compare WORLD, OB and SCR by outer GOB stem and extension, and DBIN and CUT by outer GOB stem and member name. Check repeated keys for equal hashes before counting them once. Keep all paths for the raw totals.

**Decision scope.** Both donors cleared the static geometry, script directory, import-name and sample model checks. Both native terrain probes reported the expected line 134 rejection. A successful probe command explicitly allows that known failure. See [universal saves](universal-saves.md) for S1–S20. After verification, require textured Kelethin terrain, a grouped-bank sample and successful character handoff on both hosts before expanding to the [first playable milestone](campaign-bridge.md#first-playable-milestone). Full campaign compatibility remains unproven.
