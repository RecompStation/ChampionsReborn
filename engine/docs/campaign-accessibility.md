# P5 campaign accessibility map

Use the [exit checklist](campaign-exits.csv) to pick an exact placement. Filter by CON disc, act, source, target and exit number. Host identifies the US or EU Return to Arms executable. Each exit has one row per host. The exit number counts placements for a specific source and target. The normal launcher remains the gameplay check. No save or travel settings are changed by this audit.

## Coverage per CON disc

| Act | Areas | Generated | Placed exits | With predicate | Matching host loader probes | No direct reverse |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | 20 | 13 | 63 | 7 | 26 | 1 |
| 2 | 11 | 9 | 24 | 12 | 20 | 5 |
| 3 | 18 | 15 | 32 | 11 | 23 | 9 |
| 4 | 9 | 5 | 22 | 2 | 9 | 5 |
| 5 | 6 | 2 | 39 | 4 | 10 | 36 |
| handoff | 1 | 0 | 4 | 0 | 0 | 4 |
| review | 4 | 0 | 0 | 0 | 0 | 0 |
| selection | 2 | 0 | 2 | 0 | 0 | 2 |

## One-way candidates

Of the 186 exits per disc, 124 have a direct reverse reference, 39 have an indirect path, 10 involve presentation and 13 have no path back within the act. Verify the following onward routes before treating a missing return as a defect.

| Act | From | To | Placements |
| --- | --- | --- | ---: |
| 2 | ruinint3 | gnomehub | 1 |
| 3 | beachhub | beachcut | 1 |
| 3 | bronzeht | ocefloor | 1 |
| 3 | cloudt | frozesea | 1 |
| 3 | des2 | cloudt | 1 |
| 3 | islcaves_rondo | kerriel | 1 |
| 3 | oceanc1 | desert | 1 |
| 4 | elfcut | elfhub | 1 |
| 4 | elfcut | garden | 1 |
| 4 | elfhub | garden | 2 |
| 5 | hatecut | airhub | 1 |
| 5 | hatecut | hate4 | 1 |

## How to read the evidence

- Each region has 98 directed world pairs. The [P2 report](campaign-routes.md) covers 88 with a selected loader probe on each matching host. Ten involve presentation. Alternate exits have independent rows even when they share a destination. A loader probe uses a nearby trigger and scratch return. It cannot establish an ordinary walk, quest unlock or trip back.
- Coordinates are XYZ in placed world space. A single value applies to all four seeds. Otherwise the values run from seed 0 to 3, separated by vertical bars. Only the default layout receives P2 loader evidence. Seed checks resolve placements and arrivals without simulating the player. An absent coordinate indicates a scripted exit or presentation.
- State lists successful Boolean probes of the original exit predicate. ! means clear, + means AND and / means OR. These are modeled inputs. Actions can have additional prerequisites even when there is no exit predicate. See [P4 replay conditions](campaign-quests.md).
- Direct and indirect describe the placed graph within an act, ignoring locks. One-way means no return found in that graph. Check intended onward travel in game. Presentation covers the four act handoffs through actintro and the two selection links. The latter need separate review alongside Reborn character creation.
- Walk, interaction, activation and return are independent checks for each host. Pending means there is no placement-specific proof here. Replays, modeled predicates and normal play are distinguished. The [normal runs](campaign-bridge.md#p8-normal-menu-playthrough-evidence-and-resume-point) reached Lesser Faydark on all four combinations. The US/US cave approach stopped before the gate opened.

## Next in-game checks

1. Start with gated and one-way routes. Check the locked and unlocked states, the approach from the arrival marker and the onward path after transfer. Retest the provisional hate4 to hate2 arrival and the generated floor returns.
2. Exercise alternate exits, dynamic obstructions and seed-dependent approaches. Keep missing actors and the shop memory reads in the [shared defect list](campaign-bridge.md#p8-normal-menu-playthrough-evidence-and-resume-point). Preserve balance and exact identities.
3. Classify the four review sheets. Each has a player marker but no incoming or outgoing authored route in this graph. Check script and presentation use before adding any connections.

## Area inventory

Counts include repeated placements. Slot is the native binding. A dash means there is no independent slot or no outgoing link.

| Act | Area | Slot | Layout | In | Out | Destinations |
| --- | --- | --- | --- | ---: | ---: | --- |
| 1 | fay2cut | fire4 | fixed | 1 | 1 | orccave3 |
| 1 | faydark1 | fay1 | fixed | 22 | 10 | faydark2, goblin1_f0, goblin1a_0, goblin1a_2, goblin1a_4, kelethin |
| 1 | faydark2 | fay2 | fixed | 11 | 23 | faydark1, faydark3, goblin2_0, goblin2_2, orccave1 |
| 1 | faydark3 | fay3 | generated | 4 | 4 | faydark2, ruinint1 |
| 1 | goblin1_f0 | inmine1 | fixed | 2 | 2 | faydark1, goblin1_f1 |
| 1 | goblin1_f1 | inmine2 | fixed | 2 | 2 | goblin1_f0, goblin1_f2 |
| 1 | goblin1_f2 | nitdung2 | fixed | 1 | 1 | goblin1_f1 |
| 1 | goblin1a_0 | honor | generated | 1 | 1 | faydark1 |
| 1 | goblin1a_2 | honor2 | generated | 1 | 1 | faydark1 |
| 1 | goblin1a_4 | innpit | generated | 1 | 1 | faydark1 |
| 1 | goblin2_0 | watbonus | generated | 2 | 2 | faydark2, goblin2_1 |
| 1 | goblin2_1 | stomedal | generated | 1 | 1 | goblin2_0 |
| 1 | goblin2_2 | valmedal | generated | 2 | 2 | faydark2, goblin2_3 |
| 1 | goblin2_3 | stobonus | generated | 1 | 1 | goblin2_2 |
| 1 | kelethin | hub | fixed | 2 | 1 | faydark1 |
| 1 | orccave1 | innovat1 | generated | 2 | 2 | faydark2, orccave2 |
| 1 | orccave2 | innovat2 | generated | 2 | 2 | orccave1, orccave3 |
| 1 | orccave3 | boar1 | generated | 2 | 2 | fay2cut, orccave2 |
| 1 | ruinint1 | fire1 | generated | 2 | 2 | faydark3, ruinint2 |
| 1 | ruinint2 | fire2 | generated | 1 | 2 | actintro, ruinint1 |
| 2 | anthill1 | storm1 | generated | 1 | 1 | anthill2 |
| 2 | anthill2 | storm2 | generated | 1 | 1 | gnomehub |
| 2 | battle1 | swamp1 | generated | 2 | 2 | battle3, lava2 |
| 2 | battle3 | swamp2 | generated | 2 | 2 | battle1, gothic1 |
| 2 | gnomehub | drundar | fixed | 4 | 4 | actintro, anthill1, gothic1, lava2 |
| 2 | gothic1 | storm3 | generated | 4 | 4 | battle3, gnomehub, gothic2 |
| 2 | gothic2 | storm5 | generated | 3 | 4 | gothic1, nas |
| 2 | lava1 | wat1 | generated | 1 | 1 | lava2 |
| 2 | lava2 | valor | generated | 3 | 3 | battle1, gnomehub, lava1 |
| 2 | nas | dis2 | generated | 2 | 1 | gothic2 |
| 2 | ruinint3 | fire3 | fixed | 1 | 1 | gnomehub |
| 3 | beachcut | torment2 | fixed | 1 | 1 | actintro |
| 3 | beachhub | tormentb | fixed | 2 | 4 | beachcut, islcaves_rondo |
| 3 | bronzeht | storm1a | generated | 1 | 3 | frozesea, ocefloor |
| 3 | cloudt | tormenta | fixed | 1 | 1 | frozesea |
| 3 | des1 | wate2a | generated | 2 | 1 | desert |
| 3 | des2 | wate2b | generated | 1 | 2 | cloudt, desert |
| 3 | desert | tormedal | generated | 3 | 3 | des1, des2, grass |
| 3 | frozesea | torment3 | generated | 3 | 1 | bronzeht |
| 3 | grass | wate2c | generated | 1 | 1 | des1 |
| 3 | island2 | islgoth | generated | 3 | 3 | islcaves_decave1, islcaves_decave2, islcaves_kerriel |
| 3 | islcaves_decave1 | islc2 | generated | 1 | 1 | island2 |
| 3 | islcaves_decave2 | islsm3a | generated | 1 | 1 | island2 |
| 3 | islcaves_kerriel | islc1 | generated | 2 | 2 | island2, kerriel |
| 3 | islcaves_rondo | islsm1 | generated | 3 | 2 | beachhub, kerriel |
| 3 | kerriel | islgnome | generated | 3 | 2 | islcaves_kerriel, oceanc1 |
| 3 | oceanc1 | watg2a | generated | 1 | 2 | desert, kerriel |
| 3 | oceanc2 | watg2b | generated | 1 | 1 | ocefloor |
| 3 | ocefloor | watg2c | generated | 2 | 1 | oceanc2 |
| 4 | arena1 | drunare | fixed | 1 | 2 | elfhub |
| 4 | elfcut | nit2 | fixed | 1 | 2 | elfhub, garden |
| 4 | elfhub | strife | fixed | 8 | 8 | arena1, garden, khathuun_katne, khathuun_katnn, khathuun_katone, khathuun_kattwo |
| 4 | elfhubn | blood1 | fixed | 2 | 2 | khathuun_katne, khathuun_katnn |
| 4 | garden | storm1b | generated | 3 | 1 | actintro |
| 4 | khathuun_katne | torbonus | generated | 2 | 2 | elfhub, elfhubn |
| 4 | khathuun_katnn | pvptor | generated | 2 | 2 | elfhub, elfhubn |
| 4 | khathuun_katone | nit1 | generated | 2 | 2 | elfhub |
| 4 | khathuun_kattwo | nitdung4 | generated | 1 | 1 | elfhub |
| 5 | airhub | islsm2a | fixed | 5 | 2 | hate1, hate3 |
| 5 | hate1 | drunarm | generated | 1 | 1 | hate4 |
| 5 | hate2 | nitbonus | generated | 10 | 1 | airhub |
| 5 | hate3 | bossgood | fixed | 21 | 2 | airhub |
| 5 | hate4 | storm1c | fixed | 2 | 31 | airhub, hate2, hate3 |
| 5 | hatecut | bossevil | fixed | 1 | 2 | airhub, hate4 |
| handoff | actintro | fire5 | fixed | 4 | 4 | beachhub, elfcut, hatecut, ruinint3 |
| review | hateex1 | - | fixed | 0 | 0 | - |
| review | hatein1 | - | fixed | 0 | 0 | - |
| review | intro | - | fixed | 0 | 0 | - |
| review | islcave1 | - | fixed | 0 | 0 | - |
| selection | kelsel | - | fixed | 0 | 2 | kelethin, kelsel2 |
| selection | kelsel2 | - | fixed | 1 | 0 | - |

## Reproduce

Generate the input with the [P2 regional batches](campaign-bridge.md#p2-connected-travel-and-movement-evidence) and the two indexed CON directories. Run from the repository root.

~~~text
python engine/tests/con_routes_test.py US_ROOT EU_ROOT --logs P2_LOGS... --report engine/build/routes.json
python engine/tests/con_accessibility.py US_ROOT EU_ROOT engine/build/routes.json --output engine/docs
~~~
