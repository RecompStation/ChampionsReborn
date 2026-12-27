"""Stable donor location names for native campaign slots and disposable cards."""
from con_caves import SLOTS as CAVES

SLOTS = {"faydark2":"fay2", "orccave1":"innovat1", "orccave2":"innovat2",
         "orccave3":"boar1", "fay2cut":"fire4", "faydark3":"fay3",
         "ruinint1":"fire1", "ruinint2":"fire2", "actintro":"fire5",
         "ruinint3":"fire3", "gnomehub":"drundar", "anthill1":"storm1",
         "anthill2":"storm2", "lava1":"wat1", "lava2":"valor",
         "battle1":"swamp1", "battle3":"swamp2", "gothic1":"storm3",
         "gothic2":"storm5", "nas":"dis2",
         "beachhub":"tormentb", "beachcut":"torment2", "island2":"islgoth",
         "islcaves_rondo":"islsm1", "islcaves_kerriel":"islc1",
         "islcaves_decave1":"islc2", "islcaves_decave2":"islsm3a",
         "kerriel":"islgnome", "oceanc1":"watg2a", "oceanc2":"watg2b",
         "ocefloor":"watg2c", "desert":"tormedal", "des1":"wate2a", "des2":"wate2b",
         "grass":"wate2c", "cloudt":"tormenta", "frozesea":"torment3",
         "bronzeht":"storm1a", "elfcut":"nit2", "elfhub":"strife", "elfhubn":"blood1",
         "arena1":"drunare", "garden":"storm1b",
         "khathuun_katnn":"pvptor", "khathuun_katne":"torbonus",
         "khathuun_katone":"nit1", "khathuun_kattwo":"nitdung4",
         "hatecut":"bossevil", "hate1":"drunarm", "hate2":"nitbonus",
         "hate3":"bossgood", "hate4":"storm1c", "airhub":"islsm2a",
         "goblin1a_0":"honor", "goblin1a_2":"honor2", "goblin1a_4":"innpit",
         "goblin2_0":"watbonus", "goblin2_1":"stomedal",
         "goblin2_2":"valmedal", "goblin2_3":"stobonus"}
DESTINATIONS = {"kelethin":"hub","faydark1":"fay1",**SLOTS}
LOCATIONS = {**DESTINATIONS, **{f"goblin1_f{i}":s for i,s in enumerate(CAVES)}}
BY_SLOT = {slot:location for location,slot in LOCATIONS.items()}
if len(BY_SLOT)!=len(LOCATIONS):
    raise ValueError("Duplicate native CON slot")


# English CON gtext keys, shared by both editions. The native compiler and
# save browser consume the same labels without depending on a mounted ISO.
AREA_NAMES = {
    "kelethin": "Kelethin",
    "faydark1": "Lesser Faydark",
    "faydark2": "Greater Faydark",
    "orccave1": "Orc Cave 1",
    "orccave2": "Orc Cave 2",
    "orccave3": "Orc Cave 3",
    "faydark3": "Faydark Ruins",
    "ruinint1": "Forest Ruins Interior 1",
    "ruinint2": "Forest Ruins Interior 2",
    "gnomehub": "Blackdelve Reach",
    "anthill1": "Ant Caves Level 1",
    "anthill2": "Ant Caves Level 2",
    "lava1": "Blackdelve Lava Fields 1",
    "lava2": "Blackdelve Lava Fields 2",
    "battle1": "Caverns of the Fallen 1",
    "battle3": "Caverns of the Fallen 2",
    "gothic1": "Vanarhost Castle Level 1",
    "gothic2": "Vanarhost Castle Level 2",
    "nas": "Vanarhost Castle Dungeons",
    "beachhub": "Water's Edge",
    "island2": "Western Island",
    "islcaves": "Tropical Cave",
    "kerriel": "Hidden Shore",
    "oceanc1": "Sea Cave 1",
    "oceanc2": "Sea Cave 2",
    "ocefloor": "The Depths",
    "desert": "Ashen Plain",
    "des1": "Sealed Temple",
    "des2": "Mormaz's Temple",
    "grass": "The Grass Sea",
    "cloudt": "Tower Of Clouds",
    "frozesea": "The Frozen Sea",
    "bronzeht": "Bronzeholt",
    "elfhub": "City of Khathuun",
    "elfhubn": "Khathuun North",
    "arena1": "The Arena",
    "garden": "The Hanging Gardens",
    "khathuun": "Dungeons of Khathuun",
    "hate1": "Plane of Hate",
    "hate2": "Halls of Despair",
    "hate3": "Innoruuk's Lair",
    "hate4": "Cauldron of Hate",
    "airhub": "Plane of Air",
    "goblin": "Hidden Tunnels",
    "ruinint": "Ruins Interior",
}

# Instance suffixes select layouts. Cutscene rooms without their own
# vocabulary entry use the surrounding area, except the shared act intro.
AREA_KEYS = {"goblin1":"goblin", "goblin1a":"goblin", "goblin2":"goblin",
             "ruinint3":"ruinint", "fay2cut":"faydark2", "beachcut":"beachhub",
             "elfcut":"elfhub", "hatecut":"hate1"}


def area_title(location):
    world=location.partition("_")[0]
    if world=="actintro":
        return "Act Transition"
    return AREA_NAMES.get(AREA_KEYS.get(world,world))
