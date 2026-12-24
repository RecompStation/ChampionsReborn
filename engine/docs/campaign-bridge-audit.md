# Campaign bridge feasibility audit

**Decision — proceed to a limited Kelethin prototype once regional discovery is complete.** The US disc has enough readable data to justify this experiment. Terrain textures and character selection both need adapters. No campaign has been run. The European CON image is still required to close the [B1–B10 milestone](campaign-bridge.md).

| RTA host | US CON | EU CON |
| --- | --- | --- |
| USA 2.00 | Static comparison complete | Awaiting disc |
| Europe 1.01 | Static comparison complete | Awaiting disc |

## B1 • Identity

The US CON image boots SLUS_205.65, revision 1.02, NTSC, 8,319,303,680 bytes.

- Image SHA-256 `76c661a42d912cecfdf513ff809cd77621a4aaa5f8c63f336ef50ddfc5e6dd0b`
- ELF SHA-256 `9a60f13c5c316d619a288821cc9496cc61864106b7872b52ee141caed3756ff0`

The image and ELF digests for SLUS_209.73 and SLES_530.39 match [both RTA profiles](../profiles.json). Keep the optional disc in a separate campaign catalogue so it cannot become the active RTA boot profile.

## B2 • Disc layout

US CON has two filesystem bases at sectors 0 and 2,050,720. Layer one has 641 files including 25 GOBs. Layer two has 530 including 34 GOBs. All 427 repeated paths had identical SHA-256 digests, leaving 744 logical files. The shared actintro.gob accounts for the duplicated world. A first-layer-only scan misses 33 worlds. Preserve the campaign, disc fingerprint, layer, archive and member path in the resolver. Fail on conflicting duplicates until an explicit mapping exists.

## B3 • Archives

The survey found 567 LMP containers including nested bundles and 12,802 members, compared with 941 containers on US RTA and 942 on EU RTA. US CON has 58 GOBs and 58 each of WORLD, OB and SCR. Namespace resources because intro.world occurs in both games. Resolve companion files by container. The internal world names for hateex1.gob, hatein1.gob and islcave1.gob are hate.world, hatein.world and tic.world respectively.

## B4 • Geometry and textures

| Measurement | US CON | Each RTA host |
| --- | ---: | ---: |
| Placements decoded | 234,016 | 168,503 |
| Triangles summed across placements including repeats | 76,306,360 | 46,510,595 |
| VIF entries producing geometry | 1,808 | 2,323 |

Kelethin yielded 544 placements and 170,153 triangles. The native probe failed at the texture alphabet check in [assets.hpp](../runtime/include/champions/assets.hpp#L134). The sampled bank at offset 3,072 gave 527,477,833 where the decoder expects 256–270. An RTA hub sample gave 270. Investigate bank boundaries and compression before modifying the decoder. Keep validation intact.

22 US CON worlds have direct references. Another 36 account for 210,063 placements and 14,045 variant banks. Their directories can span multiple sectors. Integer division of the texture key by four matches the bank group, but the remainder's role in selecting variants needs validation. Test one grouped world alongside Kelethin. The same survey classified 112 RTA worlds as direct and left eight unmapped on each host.

## B5 • World objects

The US disc yielded 43,664 object records and 270 distinct first-field labels. 149 labels were absent from the host comparison using case-sensitive matching. Each host yielded 18,687 records and 294 labels. These labels only suggest candidate mappings. Test walkable surfaces, bridges, blocked edges, triggers, spawn points and return transitions in Kelethin. Check procedural area persistence and deterministic seeds separately.

## B6 • Models and equipment

3,715 of 3,716 ANM entries passed a basic bone count, frame count and offset check. Investigate the remaining entry before batch conversion. The native loader accepted all six samples below with one texture each.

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

**Two matches are misleading.** Both RTA editions immediately return zero for setupPlayerSel and startPlayerSel. The US CON implementations do more. Route kelsel and kelsel2 through Reborn character selection and test the expected script continuation. printVal returns zero on all three discs. newWorld and newWorldAlways share an address within each executable. Check transition semantics, script arguments, quest state, boss phases and controlVehicle in bronzeht, gnomehub and gothic1 before assuming equivalent behaviour.

## B8 • Dialogue and regional resources

118 DBIN entries fit a 1,096-byte stride and 566 CUT headers passed basic bounds checks. The US disc includes 3,714 VAG, 2,424 TEX, 65 ETEX, ten UNI and one M2V member. Kelethin contains NTSC and PAL dialogue filenames. Those filenames cannot establish European language coverage. Compare language tables, audio references, timing, subtitles and cutscene triggers against the actual European image. This was a metadata survey with no playback.

## B9 • Launcher, saves and multiplayer

The Windows DiscProfiles and Linux launcher select one RTA installation. Keep disc.path unchanged and store the optional donor separately. The room validator in [rta_room.cpp](../runtime/src/rta_room.cpp) expects a 0x4bc78-byte campaign, a host catalogue level of at most eight characters and one to four validated players. Preserve legacy RTA validation. Add a versioned campaign envelope, campaign-specific level catalogue and independent quest state. Validate portable characters against installed packs before transfer.

Use the existing lobby. Agree on campaign, bridge version, normalised gameplay mappings, script adapters, pack hashes and seeds before loading. Verify each client's local installation separately and exclude presentation-only language differences from simulation matching. Reject unsupported combinations with a setup message. Never transfer assets through the relay.

## B10 • Exit criteria and reproduction

Run from the repository root with local disc paths. The first command emits JSON. The second compiles the native probe in a temporary directory. Without disc arguments the test only checks malformed inputs.

```powershell
$python = "engine/tools/portable/python/python.exe"
& $python -B engine/scripts/con_audit.py (Get-ChildItem isos/*.iso).FullName
& $python -B engine/tests/con_bridge.py (Get-ChildItem isos/*Norrath*.iso).FullName
```

For EU CON, repeat B1–B8, compare both hosts, review conflicting paths, unmapped worlds, format exceptions and handler differences, then update the matrix and decision. For the prototype, require textured terrain and successful character handoff before expanding to the [first playable milestone](campaign-bridge.md#first-playable-milestone).
