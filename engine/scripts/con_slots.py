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
