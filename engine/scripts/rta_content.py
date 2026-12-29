"""Compile bounded declarative gameplay packs for Reborn."""
import hashlib
import json
from pathlib import Path
import re
import tempfile
import sys
import struct

if __name__=="__main__":
    sys.path.insert(0,str(Path(__file__).resolve().parent))
import rta_skill_trees as trees
import rta_pack_art

# The packagers stamp player copies. A missing pack must never enable JSON fallback.
RELEASE_HASH = None
REPAIR_PACK = None
RELEASE_ASSETS = None
SAVE_UPGRADES = ()
OLD_DONORS = {}
SAVE_RETIREMENTS = {}
HEADER = struct.Struct("<4sHH")
ROW = struct.Struct("<Bhh")
WEAPON = struct.Struct("<BBBHHBBBB")
PRICE = struct.Struct("<I")
MAX_PRICE = 9_999_999
NATIVE_PRICE = 0xffffffff
SHOPS = ("hub","hub2","islgnome","stobonus")
OFFER = struct.Struct("<BBBB")
STACK_OFFER = struct.Struct("<BBBBB")
MAX_EXTRAS = 4
PACK_LIMIT = 24000
# Preserve existing tier IDs in saves. Only the presentation suffix carries RGB.
TIERS = {'common':7, 'uncommon':1, 'rare':2, 'epic':3, 'legendary':4, 'unique':5, 'set':6}
RARITY_COLORS = dict(common='#FFFFFF', uncommon='#44D050', rare='#2652B8', epic='#C866E8',
                     legendary='#FF841C', unique='#888800', set='#40E0D0')
ELEMENTS = {'fire':21, 'cold':22, 'poison':23, 'shock':24}
# Shared catalogue keys, in disc order.
BASES = """
shortbow longbow compbow darkwoodbow huntersbow recurvebow trueshotbow greatbow battlebow warbow
arrows dagger dirk kris blade shortsword lightsword gladiussword longsword rapier scimitar shamshir
falchion sword heavysword claymore broadsword flamberge bastardsword greatsword warsword
twohandedsword cleaver hatchet handaxe lightaxe axe longaxe twinaxe largeaxe heavyaxe broadaxe
battleaxe waraxe greataxe minotauraxe shorthalberd halberd greathalberd warhalberd shortbardiche
bardiche greatbardiche warbardiche shortvoulge voulge giantvoulge smallpoleaxe poleaxe warpoleaxe
warscythe shortspear smallspear lightspear spear longspear heavyspear greatspear warspear shortclub
club spikedclub greatclub warclub shortmace mace dblmace twohandedmace greatmace maul warmace
greatmaul northmanmace shortmorningstar lightmorningstar morningstar heavymorningstar
largemorningstar greatmorningstar warmorningstar shortpick pick militarypick warpick greatpick
battlepick shorthammer hammer twohandedhammer gianthammer battlehammer warhammer lightrod rod warrod
heavyrod grandrod scepter grandscepter warscepter battlescepter shortstaff quarterstaff staff
darkwoodstaff longstaff greatstaff battlestaff wardstaff warstaff diremace diresword firepotion
explodingpotion nukepotion infernopotion gaspotion shield1 shield2 shield3 donkeyshield1
donkeyshield2 donkeyshield3 cshield1 cshield2 cshield3 dshield1 dshield2 dshield3 eshield1 eshield2
eshield3 fshield1 fshield2 fshield3 gshield1 gshield2 gshield3 hshield1 hshield2 hshield3 ishield1
ishield2 ishield3 jshield1 jshield2 jshield3 kshield1 kshield2 kshield3 lshield1 lshield2 lshield3
mshield1 mshield2 mshield3 oshield1 oshield2 oshield3 pshield1 pshield2 pshield3 rshield1 rshield2
rshield3 cloth1armor1 cloth1boots1 cloth1gloves1 cloth1helmet1 cloth1leggings1 cloth1armor2
cloth1boots2 cloth1gloves2 cloth1helmet2 cloth1leggings2 cloth1armor3 cloth1boots3 cloth1gloves3
cloth1helmet3 cloth1leggings3 cloth1armor4 cloth1boots4 cloth1gloves4 cloth1helmet4 cloth1leggings4
cloth2armor1 cloth2boots1 cloth2gloves1 cloth2helmet1 cloth2leggings1 cloth2armor2 cloth2boots2
cloth2gloves2 cloth2helmet2 cloth2leggings2 cloth2armor3 cloth2boots3 cloth2gloves3 cloth2helmet3
cloth2leggings3 cloth2armor4 cloth2boots4 cloth2gloves4 cloth2helmet4 cloth2leggings4 cloth3armor1
cloth3boots1 cloth3gloves1 cloth3helmet1 cloth3leggings1 cloth3armor2 cloth3boots2 cloth3gloves2
cloth3helmet2 cloth3leggings2 cloth3armor3 cloth3boots3 cloth3gloves3 cloth3helmet3 cloth3leggings3
cloth3armor4 cloth3boots4 cloth3gloves4 cloth3helmet4 cloth3leggings4 leatherarmor1 leatherboots1
leathergloves1 leatherhelmet1 leatherleggings1 circlet11 leatherarmor2 leatherboots2 leathergloves2
leatherhelmet2 leatherleggings2 circlet12 leatherarmor3 leatherboots3 leathergloves3 leatherhelmet3
leatherleggings3 circlet13 leatherarmor4 leatherboots4 leathergloves4 leatherhelmet4
leatherleggings4 circlet14 chainmail1 chainboots1 chaingloves1 chainhelmet1 chainleggings1 circlet21
chainmail2 chainboots2 chaingloves2 chainhelmet2 chainleggings2 circlet22 chainmail3 chainboots3
chaingloves3 chainhelmet3 chainleggings3 circlet23 chainmail4 chainboots4 chaingloves4 chainhelmet4
chainleggings4 circlet24 platemail1 plateboots1 plategloves1 platehelmet1 plateleggings1 circlet31
platemail2 plateboots2 plategloves2 platehelmet2 plateleggings2 circlet32 platemail3 plateboots3
plategloves3 platehelmet3 plateleggings3 circlet33 platemail4 plateboots4 plategloves4 platehelmet4
plateleggings4 circlet34 leshealingpotion smallhealpotion minorhealpotion healingpotion
largehealpotion greathealpotion exhealingpotion gianthealpotion fullhealpotion lesrejuvpotion
smallrejuvpotion minorrejuvpotion rejuvpotion largerejuvpotion greatrejuvpotion exrejuvpotion
giantrejuvpotion fullrejuvpotion ring amulet earring choker recallpotion
""".split()
# Keep the disc's sparse row numbers in packs and saves. The intervening
# quest and special entries are not selectable item bases.
BASES.extend("""squashedfireeye piercedfireeye fireeye enflamedfireeye massivefireeye shortbonechip
fracturedbonechip bonechip smoothbonechip chilledbonechip tinyvenomsac puncturedvenomsac venomsac
engorgedvenomsac potentvenomsac exhaustedpoisongland drypoisongland poisongland unfilledpoisongland
fullpoisongland ruinedmummytongue decomposedmummytongue mummytongue stitchedmummytongue
preservedmummytongue crushedstormshard chippedstormshard stormshard finelycutstormshard
exquisitestormshard flawedsoulgem crackedsoulgem soulgem polishedsoulgem flawlesssoulgem
brokenvampirefang fracturedvampirefang vampirefang sharpvampirefang edgedvampirefang crypticbullrune
obscurebullrune bullrune lucidbullrune completebullrune tatteredstarglyph bustedstarglyph starglyph
intactstarglyph divinestarglyph ruinedghoulflesh tornghoulflesh ghoulflesh freshghoulflesh
sheerghoulflesh shatteredbloodstone opaquebloodstone bloodstone crimsonbloodstone engravedbloodstone
meagerregenstone punyregenstone regenstone chargedregenstone enchantedregenstone meagermanastone
damagedmanastone manastone chargedmanastone infusedmanastone crackedcarapace worncarapace carapace
thickcarapace enforcedcarapace tinymistyglobe paltrymistyglobe mistyglobe calmedmistyglobe
coursewhetstone roughwhetstone whetstone smoothwhetstone perfectedwhetstone""".split())
BASES.extend("""throwingaxe lightthrowingaxe normalthrowingaxe warthrowingaxe greatthrowingaxe
sumthrowingaxe sumlightthrowingaxe sumnormalthrowingaxe sumwarthrowingaxe sumgreatthrowingaxe
shuriken throwingstar heavythrowingstar holystar flyingdeath
throwingknife lightthrowingknife normalthrowingknife warthrowingknife greatthrowingknife""".split())
BASES.extend("""shield4 donkeyshield4 cshield4 dshield4 eshield4 fshield4 gshield4 hshield4
ishield4 jshield4 kshield4 lshield4 mshield4 oshield4 pshield4 rshield4""".split())
for start, prefix, chest in [(450,'cloth4','armor'), (529,'champ','body')]:
    BASES.extend([None]*(start-len(BASES)))
    BASES.extend(f'{prefix}{slot}{tier}' for tier in range(1,5)
                 for slot in (chest,'boots','gloves','helmet','leggings'))
BASES[470:529] = """crackeddiamond tarnisheddiamond flaweddiamond diamond finediamond flawlessdiamond perfectdiamond
runedsoulgem engravedsoulgem enchntedsoulgem watchfulsoulgem protectingsoulgem guardiansoulgem
swirlingsoulgem jaggedvampirefang razorvampirefang hauntedvampirefang bloodyvampirefang
freshvampirefang lordsvampirefang sacredvampirefang burningfireeye iceybonechip widowvenomsac
bloatedpoisongland embalmbedmummytongue chargedstormshard fortifiedbullrune weightedbullrune
radiatingstarglyph sagesstarglyph warmghoulflesh twitchingghoulflesh imbuedbloodstone
pulsatingbloodstone ruggedcarapace doublelayeredcarapace ironskincarapace unbreakablecarapace
crackedbearfigurine flawedbearfigurine bearfigurine finebearfigurine perfectbearfigurine
crackedravfigurine flawedravfigurine ravfigurine fineravfigurine perfectravfigurine
crackedcatfigurine flawedcatfigurine catfigurine finecatfigurine perfectcatfigurine
crackedbullfigurine flawedbullfigurine bullfigurine finebullfigurine perfectbullfigurine""".split()
BASES.extend("""warfan shamanstaff godsword godmace direscythe trident deathbow
skullhammer cyclonehammer sither paler horbardiche warriorpick goreaxe""".split())
BASES.extend([None]*(606-len(BASES)))
BASES.append('explodingpotionlt')
REPAIR = "Missing or damaged Reborn.pak. Restore it with Repair content packs in Gameplay settings."

GAMES = {'rta': '1DC268', 'rta-eu-101': '1DD008'}


def require(ok, why):
    if not ok:
        raise ValueError(why)


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), 'Duplicate JSON key')
    return obj


def number(n, low, high):
    return type(n) is int and low <= n <= high


def valid(name):
    return isinstance(name, str) and re.fullmatch('[a-z][a-z0-9_]{0,30}', name)


def linked(path):
    return path.is_symlink() or getattr(path,'is_junction',lambda:False)()


def inputs(root, game, *, bundled=False):
    require(game in GAMES, 'Unsupported disc for Reborn gameplay')
    paths = [root/'Base', root/'Reborn']
    for section in (['Official'] if bundled else ['Official','Expansions']):
        folder=root/section
        if folder.exists():
            require(folder.is_dir() and not linked(folder), 'Invalid pack directory')
            for pack in sorted(p for p in folder.iterdir() if p.is_dir()):
                require(not linked(pack), f'Invalid manifest path in {pack.name}')
                # Editor examples are inactive until copied into an expansion slot.
                if section == 'Expansions' and pack.name == '_samples':
                    continue
                # A cancelled Save As can leave an empty destination directory.
                if not any(pack.iterdir()):
                    continue
                paths.append(pack)
    require(all(p.name == p.name.lower() for p in paths[2:]), 'Use lowercase expansion folders')
    require(len(paths) <= 32, 'Too many content packs')
    for folder in paths:
        path = folder/'manifest.json'
        require(not linked(folder) and not path.is_symlink(),
                f'Invalid manifest path in {folder.name}')
        require(path.is_file(), f'Missing manifest.json in {folder}. Restore the manifest or move the incomplete pack outside Content.')
        require(path.stat().st_size <= 131072, 'Oversized manifest')
        yield folder.name, path.read_bytes()


STATS = dict(zip("fireResist coldResist poisonResist diseaseResist magicResist health mana strength intelligence dexterity stamina healthRegen manaRegen armor".split(), range(14)))
STATS.update(attackSpeed=20, critical=29, stunResistance=30, damage=35)
REQUIRE = dict(zip("level strength intelligence dexterity stamina class".split(), range(14,20)))


def area_key(name):
    require(valid(name), 'Invalid loot area')
    result = 2166136261
    for byte in name.encode('ascii'):
        result = ((result ^ byte)*16777619) & 0xffffffff
    require(result, 'Reserved area key')
    return result


def family(i):
    if i==10:
        return 'ammunition'
    if 122<=i<=126 or i==606:
        return 'throwable potion'
    if 414<=i<=433:
        return 'throwing weapon'
    if (0<=i<=121 and i!=10) or 549<=i<=562:
        return 'weapon'
    if 127<=i<=174 or 434<=i<=449:
        return 'shield'
    if 175<=i<=306 or 450<=i<=469 or 529<=i<=548:
        return 'armor'
    if 325<=i<=328:
        return 'jewelry'
    if 307<=i<=324 or i==329:
        return 'consumable'
    if 330<=i<=413 or 470<=i<=528:
        return 'enhancement'


WEAPON_IDS = {key:i for i,key in enumerate(BASES) if family(i)=='weapon'}


def inventory_bag(i):
    return 0 if i<=126 or 414<=i<=433 or 549<=i<=562 or i==606 else 2 if 307<=i<=413 or 470<=i<=528 else 1


def stack_size(i):
    # Native batch size for a fresh item, not a cap on merged inventory.
    if i==10:
        return 20
    return 40 if 414<=i<=433 else 1


# Multi-bonus rows pad element and class mask to fixed offsets, then append
# triples in threshold/stat order. Four attributes at each of 16 thresholds.
EXTENDED_WIDTHS = (21,22,24,25,*range(28,215,3))
CLASS_GEAR = ('armor','weapon','shield')


def advanced(rule, sets):
    fields = {'id','base','rarity','type','lootBP','shopBP'}
    uid = rule['id']
    extra = ()
    if 'element' in rule:
        fields.update(('element','min','max'))
        require(rule.get('type')=='weapon' and isinstance(rule['element'],str)
                and rule['element'] in ELEMENTS, f'Invalid weapon element for {uid}')
        extra = (ELEMENTS[rule['element']],rule.get('min'),rule.get('max'))
    if 'classMask' in rule:
        require(rule.get('type') in CLASS_GEAR, f'Only equippable gear supports classMask for {uid}')
        require(number(rule['classMask'],1,65535) and (rule['classMask']<128 or rule['classMask']&128 and (rule['classMask']!=128 or rule.get('classSlots'))), f'Invalid classMask for {uid}')
        extra += (rule['classMask'],)
    require(set(rule)-{'effects','requirements','price','lootAreas','set','classMask','classSlots'}==fields and
            isinstance(rule['base'],str) and rule['base'] in BASES and isinstance(rule['rarity'],str), f'Invalid item {uid}')
    base = BASES.index(rule['base'])
    require(family(base)==rule['type'], f'Wrong item family for {uid}')
    slots = []
    for key, mapping in [('effects',STATS),('requirements',REQUIRE)]:
        obj = rule.get(key,{})
        require(type(obj) is dict and set(obj)<=mapping.keys(), f'Invalid {key} for {uid}')
        for k,v in obj.items():
            if k=='class':
                require(number(v,0,6), 'Expected native class ID 0 through 6')
                v += 1  # The disc reserves zero for unrestricted gear.
            slots.append((mapping[k],v))
    if (family(base) in ('consumable','enhancement','weapon') or 'classMask' in rule) and not slots:
        slots.append((14,1))
    require(1<=len(slots)<=4, f'Expected one to four modifiers or requirements for {uid}')
    areas = rule.get('lootAreas',[])
    require(type(areas) is list and len(areas)<=3, f'Invalid lootAreas for {uid}')
    keys = sorted(map(area_key,areas))
    price = rule.get('price',0)
    require(number(price,0,MAX_PRICE), f'Invalid price for {uid}')
    bonus = (0,0,0,0)
    if 'set' in rule:
        require(isinstance(rule['set'],str) and rule['set'] in sets, f'Unknown set for {uid}')
        bonus = sets[rule['set']]
        if len(bonus)>4:
            extra = (*(extra[:3] if 'element' in rule else (0,0,0)),rule.get('classMask',0),*bonus[4:])
            bonus = bonus[:4]
    tag = int.from_bytes(hashlib.sha256(uid.encode()).digest()[:2],'little')
    return (base, TIERS.get(rule['rarity']), rule['lootBP'], rule['shopBP'],
            price+1 if 'price' in rule else 0, tag, *bonus, *keys, *([0]*(3-len(keys))),
            *(x for pair in sorted(slots)+[(65535,0)]*(4-len(slots)) for x in pair),
            *extra)


def check_extended(uid, values, groups):
    base,tier,loot,shop,price,tag,group,pieces,stat,amount,*tail = values
    bonuses = [(pieces,stat,amount)]
    if len(values)>25:
        require(group,'Missing set')
        bonuses.extend(tuple(values[i:i+3]) for i in range(25,len(values),3))
        del tail[15:]
    padded=len(values)>25
    mask=tail.pop() if len(values) in (22,25) or padded else None
    if mask is not None and (not padded or mask):
        require(family(base) in CLASS_GEAR and number(mask,1,65535) and (mask<128 or mask&128) and 19 not in tail[3:11:2],
                f'Expected a valid gear classMask without a separate class requirement for {uid}')
    damage=tail[11:]
    del tail[11:]
    if damage and (not padded or any(damage)):
        element,low,high=damage
        require(family(base)=='weapon' and element in ELEMENTS.values() and
                number(low,1,50) and number(high,low,50), f'Invalid weapon damage range for {uid}')
        require(tail[-2]==65535, f'Elemental damage needs one of the four modifier slots for {uid}')
    require(family(base) and number(tier,1,7) and number(price,0,MAX_PRICE+1)
            and tag and tag==int.from_bytes(hashlib.sha256(uid.encode()).digest()[:2],'little')
            and (tier!=6 or group), f'Invalid item identity or rarity for {uid}')
    if group:
        require(number(group,1,0xffffffff) and all(number(n,2,17) and number(k,7,10)
                and number(v,1,50) for n,k,v in bonuses), f'Invalid set bonus for {uid}')
        keys = [(n,k) for n,k,v in bonuses]
        require(keys==sorted(set(keys)), 'Duplicate or unordered set bonuses')
        record = groups.setdefault(group,[bonuses,0])
        require(record[0]==bonuses, 'Conflicting set bonuses')
        record[1]+=1
    else:
        require(not (pieces or stat or amount), 'Missing set')
    areas = [k for k in tail[:3] if k]
    require(tail[:3]==sorted(set(areas))+[0]*(3-len(areas)) and (not areas or loot),
            f'Invalid area filter for {uid}')
    previous = -1
    for k,v in zip(tail[3::2],tail[4::2]):
        if k==65535:
            require(previous>=0 and not v, 'Invalid empty modifier')
        else:
            require(k>previous and (k in STATS.values() or k in REQUIRE.values())
                    and (number(v,1,7) if k==19 else number(v,1,255 if 14<=k<=18 else 50)),
                    f'Invalid item modifier for {uid}')
        previous=k
    if family(base)=='consumable':
        require(not group and tail[3]==14 and tail[5]==65535, 'Potions support level only')
    if family(base)=='enhancement':
        require(not group and tail[3:6]==[14,1,65535], 'Enhancement effects are defined by the base')


def weapon_rows(items, names=None, set_names=None, colors=None):
    seen, totals, result, groups = set(), {}, [], {}
    require(len(items)<=96, 'Too many items')
    for uid, values in sorted(items.items()):
        base,tier,loot,shop = values[:4]
        require(re.fullmatch(r'[a-z][a-z0-9_]{0,30}\.[a-z][a-z0-9_]{0,23}',uid)
                and number(base,0,len(BASES)-1) and family(base) and number(loot,0,10000) and number(shop,0,10000), f'Invalid item {uid}')
        if len(values) in EXTENDED_WIDTHS:
            check_extended(uid,values,groups)
            signature = ('tag',values[5])
        else:
            base, tier, loot, shop, damage, element, low, high, *prices = values
            require(not prices or (len(prices)==1 and number(prices[0],0,MAX_PRICE)),
                    f'Invalid price for {uid}, expected integer gold from 0 to {MAX_PRICE}')
            require(re.fullmatch(r'[a-z][a-z0-9_]{0,30}\.[a-z][a-z0-9_]{0,23}', uid)
                    and family(base)=='weapon' and (number(tier,1,5) or number(tier,7,7))
                    and number(loot,0,10000) and number(shop,0,10000) and (loot or shop)
                    and number(damage,1,50) and number(element,21,24)
                    and number(low,1,50) and number(high,low,50), f'Invalid weapon {uid}')
            signature = base, damage, element, low, high
        require(signature not in seen, f'Duplicate weapon effects for {uid}')
        seen.add(signature)
        a,b = totals.get(base,(0,0))
        require(max(a+loot,b+shop)<=10000, f'Roll weights exceed 100% for {uid}')
        totals[base] = a+loot,b+shop
        # Keep the ID (and its save tag and sort order) independent of the displayed text.
        key=uid
        for is_set,titles in enumerate((names,set_names)):
            if not titles or uid not in titles:
                continue
            title=titles[uid]
            require(isinstance(title,str) and title==title.strip() and re.fullmatch(r'[ -~]{1,40}',title),
                    f'Expected 1-40 printable ASCII characters for the display name of {uid}')
            if is_set:
                require(len(values) in EXTENDED_WIDTHS and values[6], 'Unexpected set name')
                if key==uid:
                    key+='.'
            key+='.'+title.encode('ascii').hex()
        if colors and uid in colors:
            key+=colors[uid]
        result.append(','.join([key,*map(str,values)]))
    require(all(count>=bonuses[-1][0] for bonuses,count in groups.values()), 'Set has too few distinct pieces')
    return ('|'+';'.join(result)).encode('ascii') if result else b''


def merchant_rows(offers, items):
    # Weapon indices address the canonical sorted registry only within this pack.
    bases = [items[k][0] for k in sorted(items)]
    totals = [0]*(3*len(SHOPS))
    previous = (-1,-1)
    rows = []
    for shop,index,chance,quantity,*extra in offers:
        require(number(shop,0,len(SHOPS)-1) and number(index,0,len(bases)-1)
                and number(chance,1,100) and number(quantity,1,MAX_EXTRAS)
                and (shop,index)>previous, 'Invalid or duplicate merchant offer')
        base = bases[index]
        units = extra[0] if extra else 1
        require(len(extra)<=1 and number(units,1,stack_size(base)), f'Invalid stack size for {BASES[base]}')
        bag = shop*3 + inventory_bag(base)
        totals[bag] += quantity
        require(totals[bag]<=MAX_EXTRAS, f'Too many extra items for {SHOPS[shop]}')
        previous = shop,index
        rows.append(f'{shop},{index},{chance},{quantity}' + (f',{units}' if units>1 else ''))
    return ('|'+';'.join(rows)).encode('ascii') if rows else b''


SKILL_TYPES = ('fireRing','heal','fireWeapons','riposte','diseaseBolt','passiveStrength','passiveIntelligence','passiveDexterity','passiveStamina','native','trait')
SKILL_LIMITS = dict(slot=(102,trees.SKILL_END-1),level=(1,60),maxRank=(1,20),mana=(0,999),
                    cooldown=(0,3600),power=(1,2000),perRank=(0,300),radius=(1,30))


SKILL_ICONS = {
    1: 'icwizardbeam.tex',
    4: 'icdiseasebolt.tex',
    5: 'icdiseaseshield.tex',
    6: 'icdiseasetrail.tex',
    7: 'icfirestorm.tex',
    8: 'icfireflares.tex',
    10: 'icblessed.tex',
    11: 'icraiseskeleton.tex',
    12: 'iclightningweapons.tex',
    13: 'icheatweapons.tex',
    14: 'iccoldweapons.tex',
    15: 'icundeadshield.tex',
    16: 'icholybolt.tex',
    17: 'ichammerofwrath.tex',
    18: 'icconeoffire.tex',
    20: 'icblindinglight.tex',
    21: 'icrepulseundead.tex',
    22: 'icdismissundead.tex',
    23: 'icshockoffrost.tex',
    26: 'icpoisonweapons.tex',
    31: 'icroot.tex',
    33: 'iccriticalhit.tex',
    34: 'icbash.tex',
    35: 'iccharge.tex',
    36: 'icengulfingdarkness.tex',
    37: 'icshock.tex',
    38: 'icgroundpound.tex',
    39: 'icconvertenemy.tex',
    40: 'icconvertundead.tex',
    41: 'iccycloneattack.tex',
    42: 'icharmtouch.tex',
    43: 'icheatarrow.tex',
    44: 'iccoldarrow.tex',
    45: 'icpoisonarrow.tex',
    46: 'icmultishot.tex',
    47: 'icexplodingarrow.tex',
    50: 'icminorhealing.tex',
    51: 'icancestralcall.tex',
    54: 'icholyshield.tex',
    55: 'ichealing.tex',
    56: 'icconeoffrost.tex',
    57: 'icshockoffire.tex',
    58: 'icfroststorm.tex',
    59: 'iclifetap.tex',
    65: 'icgiantgrowth.tex',
    66: 'icplanarwind.tex',
    67: 'icshadowstep.tex',
    68: 'icressurect.tex',
    69: 'icretribution.tex',
    70: 'icunspokenword.tex',
    72: 'icsummonaxe.tex',
    75: 'icsummonarrow.tex',
    76: 'icroar.tex',
    77: 'icbattlechant.tex',
    78: 'icbloodlust.tex',
    80: 'icpussstorm.tex',
    87: 'ictagarsinsect.tex',
    88: 'icdrowsy.tex',
    89: 'icpoisonbolt.tex',
    90: 'icsummonbadger.tex',
    91: 'icraisearmy.tex',
    94: 'icspiritshield.tex',
    95: 'icringoffire.tex',
    96: 'icelementalarmor.tex',
    97: 'icdiseaseblade.tex',
    98: 'icfireaxe.tex',
    99: 'iccoldaxe.tex',
}
SKILL_CHOICES = {
    'shape': ('ring','cone','bolt','chain','cloud'),
    'element': ('fire','cold','poison','shock','physical'),
    'particle': ('flame','frost','lightning','venom','healing','blueSpark','amberSpark','paleSpark'),
    'impact': ('fire','frost','lightning','disease','charge','firestorm','flares','coldWeapon'),
    'status': ('none','freeze','slow','burn','poison'),
    'stacking': ('refresh','extend','stack'),
    'trigger': ('always','wounded','finisher','first'),
    'animation': ('default','cast','slam','attack','block','evade'),
    'sound': ('default','silent','frost','shock','heal','bash','cyclone','firestorm','shadowStep','summonSkeleton'),
}
SKILL_NUMBERS = {
    'range': (1,40,12), 'speed': (1,60,20), 'duration': (1,600,90),
    'stacks': (1,5,1), 'strength': (1,100,10), 'targets': (1,12,3),
    'drain': (0,100,0), 'bonus': (0,500,0), 'chance': (0,100,100),
}
# Keep these ordinals in sync with the runtime. Older rows have no extension.
FIXED_SKILLS={2,9,19,48,60,61,63,64,71,73,74,79,82,83,92,93}
NATIVE_SKILLS=sorted({n[0] for nodes in trees.TREES.values() for n in nodes if n[1]}-FIXED_SKILLS)
EFFECT_EVENTS=('learned','afterCast','onCast','onDamage','onHurt','waveHit','partyAura')
EFFECT_RULES={
    'damagePercent':(300,[0,1,6]),'criticalChance':(100,[0,1,6]),'dodgeChance':(95,[0,1,6]),
    'damageReduction':(90,[0,1,6]),'lifeSteal':(100,[0,1,6]),
    'heal':(2000,[2,3,4,5]),'healParty':(2000,[2,3,4,5]),
    'freeze':(1,[3,5]),'slow':(95,[3,5]),'burn':(500,[3,5]),'poison':(500,[3,5]),
    'bonusDamage':(2000,[3,5]),'vulnerability':(200,[0,1,6]),
    'strength':(200,[0]),'intelligence':(200,[0]),'dexterity':(200,[0]),'stamina':(200,[0]),
}
EFFECT_FIELDS=('kind','event','amount','growth','chance','below','duration','radius')
# Companion entries use native friendly constructors, never hostile model IDs.
PET_FIELDS=('creature','count','limit','seconds','health','damage','guard','scaling','level','formation','behavior','arrival','departure','size')
PET_LIMITS=((11,136),(1,6),(1,6),(0,600),(10,500),(10,500),(0,90),(0,2),(1,60),(0,2),(0,2),(0,4),(0,4),(50,175))
def companion_data(skill):
    pets=skill.get('companions')
    require(type(pets)==list and 1<=len(pets)<=2 and skill.get('native') in (11,90)
            and not skill.get('columns'), 'Summons require a companion action and dedicated scaling')
    result=[len(pets)]
    used=set()
    for pet in pets:
        require(type(pet)==dict and set(pet)==set(PET_FIELDS),'Invalid companion settings')
        for field,(lo,hi) in zip(PET_FIELDS,PET_LIMITS):
            require(number(pet[field],lo,hi),f'Companion {field} must be {lo} to {hi}')
            result.append(pet[field])
        require((pet['creature'] in (11,90) or 101<=pet['creature']<=136) and pet['creature'] not in used and pet['count']<=pet['limit'],
                'Choose distinct supported companions and keep quantity within the active limit')
        used.add(pet['creature'])
    require((90 if pets[0]['creature']==90 else 11)==skill['native'] and sum(p['limit'] for p in pets)<=6,
            'Use the first companion as the source action and at most six active companions')
    return b'^'+','.join(map(str,result)).encode()


def skill_extension(skill):
    native=skill.get('native',0)
    require(type(native)==int and (native in NATIVE_SKILLS if skill['template']=='native' else 'native' not in skill),'Choose a supported original action')
    stats=skill.get('columns',[])
    require(type(stats)==list and len(stats)<=5 and (native or 'columns' not in skill),'Invalid native scaling')
    effects=skill.get('effects',[])
    require(type(effects)==list and len(effects)<=8,'Use at most eight additional effects')
    require(effects or skill.get('rules') or skill['template']!='trait','A custom trait needs at least one effect')
    pets=companion_data(skill) if 'companions' in skill else b''
    if not native and not effects:return b''
    fields=[native,len(stats)]
    used=set()
    for col in stats:
        require(type(col)==dict and set(col)=={'index','base','growth100'} and number(col['index'],0,4)
                and col['index'] not in used and number(col['base'],1,2000) and number(col['growth100'],0,30000),'Invalid or duplicate original stat column')
        used.add(col['index'])
        fields.extend((col['index'],col['base'],col['growth100']))
    fields.append(len(effects))
    for effect in effects:
        require(type(effect)==dict and set(effect)==set(EFFECT_FIELDS),'Invalid effect fields')
        kind,event,amount,growth,chance,below,duration,radius=[effect[k] for k in EFFECT_FIELDS]
        require(type(kind)==str and kind in EFFECT_RULES and event in EFFECT_EVENTS,'Unknown effect or trigger')
        cap,allowed=EFFECT_RULES[kind]
        trigger=EFFECT_EVENTS.index(event)
        require(trigger in allowed and (trigger!=5 or skill['template']=='fireRing') and
                (trigger not in (1,2) or skill['template'] in ('native','fireRing','heal','fireWeapons','diseaseBolt')),'Unsupported effect trigger for '+kind)
        require(number(amount,1,cap) and number(growth,0,cap) and amount+(skill['maxRank']-1)*growth<=cap,
                f'{kind} exceeds {cap} at maximum rank')
        require(number(chance,1,100) and number(below,1,100) and number(duration,1,3600) and number(radius,1,60),'Invalid chance, health threshold, duration or aura radius')
        require(kind not in ('strength','intelligence','dexterity','stamina') or chance==below==100,'Attribute effects must be unconditional')
        fields.extend((list(EFFECT_RULES).index(kind),trigger,amount,growth,chance,below,duration,radius))
    return b'!'+','.join(map(str,fields)).encode()+pets

ABILITY_MASKS=(16,64,512,131072,262144)
ORIGINAL_IDS={*NATIVE_SKILLS,*FIXED_SKILLS,*range(1000,1005)}

def override_row(key,columns,bonus=None):
    # Use the same validated five-column format, without a custom slot.
    require(type(columns)==list and (int(key)<1000 or not columns),'Ability masks have no scaling columns')
    require(type(bonus)==dict and set(bonus)=={'effects'} and type(bonus['effects'])==list and bonus['effects'] or bonus is None,'Invalid original bonus')
    spec=dict(template='native',native=1,columns=columns,maxRank=20)
    if bonus:
        spec.update(bonus)
        require(all(type(e)==dict and e.get('event') in ('learned','onDamage','onHurt','partyAura') for e in spec['effects']),
                'Choose a passive event for an original bonus')
    return b'o,'+key.encode()+b'!'+skill_extension(spec).split(b',',1)[1]


def decode_extension(skill,raw):
    try:
        raw,sep,group=raw.partition(b'^')
        if sep:
            parts=iter(map(int,group.split(b',')))
            size=next(parts)
            require(1<=size<=2,REPAIR)
            skill['companions']=[]
            for _ in range(size):
                pet={}
                for key in PET_FIELDS:pet[key]=next(parts)
                skill['companions'].append(pet)
            require(next(parts,None) is None,REPAIR)
        nums=iter(map(int,raw.split(b',')))
        native,count=next(nums),next(nums)
        if native:skill['native']=native
        require(0<=count<=5,REPAIR)
        if count:skill['columns']=[dict(index=next(nums),base=next(nums),growth100=next(nums)) for _ in range(count)]
        count=next(nums)
        require(0<=count<=8,REPAIR)
        for _ in range(count):
            v=[next(nums) for _ in EFFECT_FIELDS]
            v[0]=list(EFFECT_RULES)[v[0]]
            v[1]=EFFECT_EVENTS[v[1]]
            skill.setdefault('effects',[]).append(dict(zip(EFFECT_FIELDS,v)))
        require(next(nums,None) is None,REPAIR)
    except (IndexError,StopIteration,ValueError):
        raise ValueError(REPAIR) from None

def skill_options(skill):
    nums=[]
    for key,choices in SKILL_CHOICES.items():
        value=skill.get(key,choices[0])
        require(value in choices, 'Unknown skill '+key)
        nums.append(choices.index(value))
    for key,(lo,hi,default) in SKILL_NUMBERS.items():
        value=skill.get(key,default)
        require(number(value,lo,hi),f'Invalid skill {key} ({lo} to {hi})')
        nums.append(value)
    defaults=[0]*len(SKILL_CHOICES)+[v[2] for v in SKILL_NUMBERS.values()]
    if nums==defaults:
        return []
    if skill['template']!='fireRing':
        require(all(n==d or k=='animation' for k,n,d in zip((*SKILL_CHOICES,*SKILL_NUMBERS),nums,defaults)),
                'Use the fireRing template for modular combat effects')
    return nums


# Indices are part of the gameplay protocol (see rta_skills.hpp).
RANK_BOUNDS = dict(mana=(0,999),cooldown=(0,3600),power=(1,7700),radius=(1,30),
                    **{k:v[:2] for k,v in SKILL_NUMBERS.items()})
for suffix in ('','2'):
    for key,bounds in zip(('level','count','limit','seconds','health','damage','guard','enchant','size'),
                          ((1,60),(1,6),(1,6),(0,600),(10,500),(10,500),(0,90),(0,100),(50,175))):
        RANK_BOUNDS[key+suffix]=bounds
RANK_BOUNDS.update({f'stat{i}':(0,7700) for i in range(4)})
RANK_BOUNDS.update({f'effect{i+1}':(0,2000) for i in range(8)})
RANK_KEYS=list(RANK_BOUNDS)
PET_NAMES=['Amphian','Ant','Ant Queen','Archer','Beetle','Bubonian','Cthulu','Cyclops','Cyclops II',
           'Dozekar','Drachnid','Droid','Froglock','Ghoul','Goblin','G Spawn','Hag','Innoruuk','Kobold',
           'Lesser Demon','Minotaur','Ogre','Orc','Raloszek','Rat','Rondo','Samurai','Sant','Scorpion',
           'Sick Cyclops','Snow Beast','Spider','Undead Knight','Ulthork','War Boar','Wraith']

def rank_fields(s):
    t=s['template']
    keys={}
    if t not in ('trait','riposte') and not t.startswith('passive'):
        keys.update(mana=RANK_BOUNDS['mana'],cooldown=RANK_BOUNDS['cooldown'])
    if t not in ('native','trait'):
        keys['power']=(1,200) if t.startswith('passive') else RANK_BOUNDS['power']
    if t=='fireRing':
        shape,status=s.get('shape','ring'),s.get('status','none')
        enabled=['radius','chance','bonus','drain']
        if shape!='cloud':enabled.append('speed')
        if shape in ('bolt','chain') or (s.get('travel') or {}).get('origin','caster')!='caster':enabled.append('range')
        if shape=='chain':enabled.append('targets')
        if shape=='cloud' or status!='none':enabled.append('duration')
        if status not in ('none','freeze'):enabled.append('strength')
        if status!='none' and s.get('stacking','refresh')!='refresh':enabled.append('stacks')
        for k in enabled:keys[k]=RANK_BOUNDS[k]
    for i,p in enumerate(s.get('companions',[])):
        for name in RANK_KEYS[13:22]:
            if name=='enchant' and p['creature']==90:continue
            k=name+('2' if i else '')
            keys[k]=RANK_BOUNDS[k]
    if t=='native' and not s.get('companions'):
        for col in s.get('columns',[]):
            if col['index']<4:keys['stat'+str(col['index'])]=(0,7700)
    for i,e in enumerate(s.get('effects',[])):
        keys['effect'+str(i+1)]=(1,EFFECT_RULES[e['kind']][0])
    return keys

def rank_value(rule,rank,caster):
    mode=rule['mode']
    if mode=='table':return rule['values'][rank-1]
    if mode=='caster':return max(1,min(rule['cap'],caster+rule['offset']))
    if mode=='fixed':return rule['base']
    return min(rule['cap'],rule['base']+(rank-1)*rule['growth'])

def rank_data(s):
    curves=s.get('progression',{})
    require(type(s.get('rules',[]))==list and type(s.get('travel',{}))==dict,'Invalid combat or targeting data')
    fields=rank_fields(s)
    require(isinstance(curves,dict) and curves.keys()<=fields.keys(),'Remove progression for unavailable properties')
    tokens=set(fields)|{'rank','maxRank','name','caster'}
    tokens.update('rule'+str(i+1) for i in range(len(s.get('rules',[]))))
    if s.get('companions'):tokens.add('creature')
    if len(s.get('companions',[]))==2:tokens.add('creature2')
    if s['template']=='fireRing':tokens.update(('element','shape'))
    for key in ('description','rankDescription'):
        desc=s.get(key,'')
        require(isinstance(desc,str) and len(desc)<=144,'Use up to 144 characters per description')
        plain=re.sub(r'\{([A-Za-z0-9]+)\}',lambda m:'' if m[1] in tokens else m[0],desc)
        require(re.fullmatch(r"[A-Za-z0-9 .,!?'/:+()%-]*",plain) is not None and not re.search(r"%[A-Za-z]",desc),
                'Unknown variable or invalid punctuation in '+key)
        # Bound expanded text before it reaches the guest UTF-16 buffers.
        widths={k:len(str(hi)) for k,(_,hi) in fields.items()}
        widths.update({'rule'+str(i+1):4 for i in range(len(s.get('rules',[])))})
        widths.update(name=len(s['displayName']),rank=2,maxRank=2,caster=2,shape=5,element=8)
        for i,p in enumerate(s.get('companions',[])):
            creature=p['creature']
            widths['creature'+('2' if i else '')]=len('Skeleton Warrior' if creature==11 else 'Badger' if creature==90 else PET_NAMES[creature-101])
        expanded=re.sub(r'\{([A-Za-z0-9]+)\}',lambda m:'x'*widths[m[1]],desc)
        require(len(expanded)<=(159 if key=='description' else 500),'Shorten the expanded '+key)
    encoded=[]
    for k in RANK_KEYS:
        if k not in curves:continue
        rule=curves[k]
        require(type(rule)==dict,'Invalid progression rule')
        mode=rule.get('mode')
        lo,hi=fields[k]
        if mode=='table':
            v=rule.get('values')
            require(set(rule)=={'mode','values'} and type(v)==list and len(v)==s['maxRank'] and
                    all(number(x,lo,hi) for x in v),f'{k} needs one value per rank ({lo} to {hi})')
        elif mode=='caster':
            require(k in ('level','level2') and set(rule)=={'mode','offset','cap'} and
                    number(rule['offset'],-59,59) and number(rule['cap'],1,60),'Invalid caster level rule')
            v=[rule['offset']+59,rule['cap']]
        elif mode=='fixed':
            require(set(rule)=={'mode','base'} and number(rule['base'],lo,hi),f'{k} must be {lo} to {hi}')
            v=[rule['base']]
        else:
            require(mode=='linear' and set(rule)=={'mode','base','growth','cap'} and number(rule['base'],lo,hi)
                    and number(rule['growth'],-hi,hi) and number(rule['cap'],rule['base'],hi) and
                    rank_value(rule,s['maxRank'],1)>=lo,f'Invalid {k} growth or cap ({lo} to {hi})')
            v=[rule['base'],rule['growth']+10000,rule['cap']]
        encoded.extend([RANK_KEYS.index(k),('fixed','linear','table','caster').index(mode),*v])
    for rank in range(1,s['maxRank']+1):
        total=0
        for i,p in enumerate(s.get('companions',[])):
            def pet(k):
                key=k+('2' if i else '')
                return rank_value(curves[key],rank,1) if key in curves else p[k]
            total+=pet('limit')
            require(pet('count')<=pet('limit') and total<=6,f'Check companion counts and limits at rank {rank}')
    return b'@'+','.join(map(str,encoded)).encode() if encoded else b''

def decode_ranks(skill,raw):
    nums=iter(map(int,raw.split(b',')))
    curves={}
    try:
        while (index:=next(nums,None)) is not None:
            require(0<=index<len(RANK_KEYS),REPAIR)
            mode=next(nums)
            if mode==0:r=dict(mode='fixed',base=next(nums))
            elif mode==1:r=dict(mode='linear',base=next(nums),growth=next(nums)-10000,cap=next(nums))
            elif mode==2:r=dict(mode='table',values=[next(nums) for _ in range(skill['maxRank'])])
            elif mode==3:r=dict(mode='caster',offset=next(nums)-59,cap=next(nums))
            else:raise ValueError(REPAIR)
            curves[RANK_KEYS[index]]=r
    except StopIteration:raise ValueError(REPAIR) from None
    skill['progression']=curves

# Advanced skill rows use stable ordinals shared with rta_skill_rules.hpp.
RULE_FIELDS = dict(
    event="onHit onCritical onKill onHurt onDodge onBlock onCast onContact periodic onPetDeath learned onPetHit".split(),
    action="explosion heal mana freeze slow burn poison knockback pull dash damagePercent criticalChance criticalDamage dodgeChance blockChance damageReduction lifeSteal manaSteal maxHealth maxMana cooldownReduction strength intelligence dexterity stamina weaken expose healParty healthRegen manaRegen armor fireResist coldResist poisonResist diseaseResist magicResist attackSpeed manaDiscount experienceBonus goldBonus movementSpeed".split(),
    origin=['struckEnemy','caster','nearestEnemy','weakestEnemy','forward'],
    weapon="any unarmed oneHanded twoHanded dualWield shield bow throwing slashing blunt piercing sword axe staff".split(),
    match=['all','any','weaponAndAny','weaponOrAll'], health=(0,100,0), mana=(0,100,0), enemyHealth=(0,100,0),
    status=['any','frozen','slowed','burning','poisoned','weakened','exposed'],
    distance=(0,60,0), chance=(1,100,100), every=(1,100,1), interval=(0,3600,0),
    amount=(1,2000,20), growth=(0,300,0), radius=(0,40,8), limit=(1,32,8),
    primary=['include','exclude'], duration=(1,3600,180), stacking=['refresh','extend','stack','ignore'],
    stacks=(1,10,1), visual=['none','embers','frost','arcane','nature'],
    repeats=(1,30,1), delay=(1,600,30), sustain=['fixed','stationary','followCaster','holdButton'],
    upkeep=(0,999,0), requires=['none','previousSuccess','activeBuff'], speed=(1,60,20))
BASE_RULE_FIELDS=RULE_FIELDS.copy()
CREATURE_STATS={'damagePercent','damageReduction','criticalChance','criticalDamage','dodgeChance','blockChance','lifeSteal','healthRegen','movementSpeed'}
RULE_FIELDS.update(recipient=['self','allies','party','nearestAlly','companions','enemies'],
                   footprint=['circle','cone','line'],width=(1,30,3),arc=(1,360,90),change=['increase','decrease'],
                   delivery=['instant','projectile'],trail=['none','embers','frost','arcane','nature','gold'],
                   afterFx=['none','embers','frost','arcane','nature','gold'],afterTicks=(1,600,90),
                   reach=(1,60,40))
TRAVEL_FIELDS = dict(aim=['default','straight','seek','weakest'], lifetime=(1,600,600),
    pierce=(0,11,0), bounce=(0,11,0), count=(1,8,1), spread=(0,180,45),
    origin=['caster','nearestEnemy','weakestEnemy','forward'],impactSound=list(SKILL_CHOICES['sound']))
def rule_defaults(schema):
    return {k:v[0] if isinstance(v,list) else v[2] for k,v in schema.items()}

BASE_TRAVEL_FIELDS=TRAVEL_FIELDS.copy()
STAGE_FX=['none','embers','frost','arcane','nature','gold']
TRAVEL_FIELDS.update(castFx=STAGE_FX,flightFx=['automatic','hidden']+STAGE_FX[1:],
                     hitFx=STAGE_FX,lingerFx=STAGE_FX,lingerTicks=(1,600,90),
                     facing=['unchanged','nearestEnemy','weakestEnemy'],aimRange=(1,60,20),arc=(1,360,90))
def advanced_data(skill):
    rules=skill.get('rules',[])
    travel=skill.get('travel')
    require(type(rules)==list and len(rules)<=8,'Use up to eight combat rules')
    modular=skill['template']=='fireRing'
    require(travel is None or modular or skill['template'] in ('native','fireWeapons','heal','diseaseBolt'),'Targeting requires an active skill')
    if not rules and travel is None:return b''
    # Keep existing packs byte-identical when all new fields are at defaults.
    def custom(obj,base,schema):
        require(type(obj)==dict and obj.keys()<=schema.keys(),'Invalid combat fields')
        defaults=rule_defaults(schema)
        return any(k not in base and (type(v)!=type(defaults[k]) or v!=defaults[k]) for k,v in obj.items())
    extended=any(custom(r,BASE_RULE_FIELDS,RULE_FIELDS) for r in rules)
    if travel is not None:
        extended=custom(travel,BASE_TRAVEL_FIELDS,TRAVEL_FIELDS) or extended or not modular
    data=[2 if extended else 1,len(rules)]
    def emit(spec,schema,base):
        require(type(spec)==dict and spec.keys()<=schema.keys(),'Invalid combat fields')
        obj=rule_defaults(schema)|spec
        if not extended:schema=base
        for k,b in schema.items():
            x=obj[k]
            if isinstance(b,list):
                require(x in b,'Invalid '+k)
                data.append(b.index(x))
            else:
                require(type(x)==int and b[0]<=x<=b[1],f'{k} must be {b[0]} to {b[1]}')
                data.append(x)
        return obj
    for i,spec in enumerate(rules):
        a=emit(spec,RULE_FIELDS,BASE_RULE_FIELDS)
        event,action=a['event'],a['action']
        buff=10<=RULE_FIELDS['action'].index(action)<=24 or RULE_FIELDS['action'].index(action)>=28
        target=a['recipient']
        directed=target!='self' or (not buff and action not in ('heal','mana','healParty','dash'))
        require(a['delivery']=='instant' or (directed and a['origin']!='caster'),'A projectile needs a destination away from the caster')
        require(a['trail']=='none' or a['delivery']=='projectile','Choose projectile delivery to use a trail')
        require(a['afterFx']=='none' or directed,'Choose a directed effect for lingering visuals')
        require(a['change']=='increase' or (buff and action in ('damagePercent','damageReduction','movementSpeed') and event!='learned'),'Reductions require a timed damage, defence or movement modifier')
        require(target=='self' or ((buff or action in ('heal','mana')) and event!='learned'),'Choose a timed modifier, heal or mana for other recipients')
        require(target not in ('companions','enemies') or action in CREATURE_STATS or action=='heal','Choose a combat stat for creature targets')
        require(a['footprint']=='circle' or directed,'Invalid effect area')
        if directed or action=='dash':
            require(a['origin']!='struckEnemy' or event in ('onHit','onCritical','onKill','onContact','onPetHit','onPetDeath'),'Select a caster or enemy center for this event')
            require(action!='dash' or a['origin']!='caster','Dash needs a destination')
        require(a['match'] not in ('weaponAndAny','weaponOrAll') or a['weapon']!='any','Choose the required equipment for this group')
        require(event!='learned' or buff,'Learned rules need a passive modifier')
        require(a['sustain']!='holdButton' or event in ('onCast','onHit','onContact'),'Held channels require a cast, hit or contact')
        require(event!='periodic' or a['interval']>0,'Periodic rules need a positive interval')
        require(event!='onContact' or skill['template']=='fireRing','Contact requires a modular combat skill')
        require(event!='onCast' or skill['template'] in ('fireRing','native','heal','fireWeapons','diseaseBolt'),'Cast requires an active skill')
        require(a['requires']!='previousSuccess' or (i and rules[i-1].get('event','onHit')==event and event!='learned'),'Chain rules must follow the same trigger')
        require(event!='learned' or (a['every']==1 and a['chance']==100 and not a['interval'] and a['requires']=='none'),'Passive rules cannot roll or chain')
        cap={'slow':95,'weaken':95,'expose':300,'dash':30,'pull':30,'knockback':30,'damagePercent':300,'criticalDamage':500,'cooldownReduction':95}.get(action,100 if buff and action not in ('maxHealth','maxMana') else 2000)
        require(a['amount']+(skill['maxRank']-1)*a['growth']<=cap,f'{action} exceeds {cap} at final rank')
    if travel is not None:
        t=emit(travel,TRAVEL_FIELDS,BASE_TRAVEL_FIELDS)
        if not modular:
            allowed={'castFx','lingerFx','lingerTicks','facing','aimRange'}
            if skill.get('companions'):allowed.add('origin')
            require(all(t[k]==v for k,v in rule_defaults(TRAVEL_FIELDS).items() if k not in allowed),'Use modular delivery for projectile and contact options')
        require(skill.get('shape')=='cone' or t['arc']==90,'Arc requires a cone')
        require(t['count']==1 or (t['aim']=='straight' and not t['bounce']),'Multiple bolts require straight travel without bounce')
        require(skill.get('shape')=='bolt' or not any(t[k]!=rule_defaults(TRAVEL_FIELDS)[k] for k in ('aim','pierce','bounce','count','spread','lifetime')),'Projectile settings require Bolt')
    return (':'+','.join(map(str,data))).encode()

def decode_advanced(skill,raw):
    a=iter(map(int,raw.split(b',')))
    def take(schema):
        result={}
        for k,b in schema.items():
            n=next(a)
            result[k]=b[n] if isinstance(b,list) else n
        return result
    try:
        version=next(a)
        require(version in (1,2),REPAIR)
        n=next(a)
        require(0<=n<=8,REPAIR)
        skill['rules']=[take(RULE_FIELDS if version==2 else BASE_RULE_FIELDS) for _ in range(n)]
        rest=list(a)
        if rest:
            a=iter(rest)
            skill['travel']=take(TRAVEL_FIELDS if version==2 else BASE_TRAVEL_FIELDS)
            require(next(a,None) is None,REPAIR)
    except (StopIteration,IndexError,ValueError):
        require(False,REPAIR)

def rule_summary(skill):
    if skill.get('template')!='trait' or skill.get('effects') or not skill.get('rules'):return ''
    lines=[]
    for i,rule in enumerate(skill['rules']):
        action=rule.get('action','explosion')
        label=re.sub('([A-Z])',r' \1',action).lower()
        n=RULE_FIELDS['action'].index(action)
        unit='%' if n==4 or 10<=n<=17 or n in (20,25,26) or n>=31 else ' ft' if 7<=n<=9 else ''
        text=f'{label.capitalize()} {{rule{i+1}}}{unit}'
        if action=='freeze':text='Freeze'
        if rule.get('change')=='decrease':text='Reduce '+text.lower()
        recipient=rule.get('recipient','self')
        if recipient!='self':text+=' for '+('nearest ally' if recipient=='nearestAlly' else recipient)
        if len(', '.join(lines+[text]))>132:break
        lines.append(text)
    return ', '.join(lines)+('.' if len(lines)==len(skill['rules']) else '...')

def skill_row(skill, pack):
    require(type(skill) is dict and set(skill)-set(SKILL_CHOICES)-set(SKILL_NUMBERS)-{'rules','travel','icon','description','effects','native','columns','companions','progression','rankDescription'}==set(SKILL_LIMITS)|{'id','tree','template','displayName'},
            'Invalid skill fields')
    uid=skill['id']
    require(isinstance(uid,str) and uid.startswith(pack+'.') and valid(uid[len(pack)+1:])
            and skill['template'] in SKILL_TYPES,'Invalid skill identity or template')
    # Class references are resolved across packs by trees.layout.
    title=skill['displayName']
    require(isinstance(title,str) and re.fullmatch('[A-Za-z0-9][A-Za-z0-9 ]{0,26}',title)
            and title==title.strip(),'Use a skill name of up to 27 letters, digits or spaces')
    for field,(lo,hi) in SKILL_LIMITS.items():
        require(number(skill[field],lo,hi),f'{uid} needs {field} between {lo} and {hi}')
    if skill['template'].startswith('passive'):
        require(skill['power']+(skill['maxRank']-1)*skill['perRank']<=200,'Passive bonus cannot exceed 200 at maximum rank')
    icon=skill.get('icon',0)
    desc=skill.get('description','')
    require(type(icon) is int and (not icon or icon in SKILL_ICONS),'Unknown skill icon')
    extension=skill_extension(skill)
    advanced=advanced_data(skill)
    if not skill.get('rankDescription') and (summary:=rule_summary(skill)):
        skill=dict(skill,rankDescription=summary)
    ranks=rank_data(skill)
    label=title.encode().hex()
    if icon or desc or skill.get('rankDescription'):
        label+=f'.{icon}.'+desc.encode().hex()
        if skill.get('rankDescription'):label+='.'+skill['rankDescription'].encode().hex()
    return ','.join([uid,label,str(SKILL_TYPES.index(skill['template'])),
                     *(str(skill[k]) for k in SKILL_LIMITS),*map(str,skill_options(skill))]).encode()+extension+ranks+advanced


CLASS_LIMITS=dict(enabled=(0,1),races=(1,4095),strength=(1,99),intelligence=(1,99),
    dexterity=(1,99),stamina=(1,99),points=(0,40),gold=(0,99999),skillPoints=(0,20),
    health=(0,500),mana=(0,500),healthGrowth=(0,50),manaGrowth=(0,50),
    extraSkills=(0,4),damage=(0,100),critical=(0,50),healing=(0,100),regen=(0,100),
    equipment=(0,6),icon=(0,101),starter=(0,229),potions=(0,99),manaPotions=(0,99),weapon=(0,607))
BASE_STATS=((35,20,25,35),(26,36,27,26),(28,30,27,30),(28,25,35,27),(23,39,25,28),(32,22,31,30),(26,37,24,28))


# 0 inherits the original loadout. Shortbow has disc ID zero, encoded as
# 607 here. 608 explicitly clears an armor slot.
START_SLOTS=('shield','chest','boots','gloves','helmet','leggings')
ONE_HAND=set(range(11,25))|{26,*range(32,38),*range(69,76),80,*range(83,98),*range(102,111),549,552,559,561}

def starting_gear():
    choices={'weapon':{i or 607:key for i,key in enumerate(BASES) if family(i) in ('weapon','throwing weapon')}}
    choices['shield']={i:key for i,key in enumerate(BASES) if family(i)=='shield'}
    for name in START_SLOTS[1:]:choices[name]={}
    for start,width in ((175,5),(235,6),(450,5),(529,5)):
        for i in range(start,start+(4 if start>=450 else 12)*width):
            k=(i-start)%width
            choices[START_SLOTS[k+1] if k<5 else 'helmet'][i]=BASES[i]
    return choices

START_GEAR=starting_gear()

# The first 64 extension values are reserved for equipment permissions.
# Higher values select a sorted item variant for each of the seven base slots.
KIT_FIELDS=('weapon',*START_SLOTS)
KIT_STRIDE=96

def resolve_kit(profile,pack,items,indices,definitions,access=()):
    require(type(profile) is dict,'Invalid class profile')
    row=dict(profile)
    extra=list(access)
    for i,field in enumerate(KIT_FIELDS):
        uid=row.get(field)
        if not isinstance(uid,str):continue
        require(uid in items,f'Unknown starting {field}: {uid}')
        owner=uid.split('.')[0]
        require(owner==pack['id'] or owner in pack['requires'],f'Missing starting item dependency for {uid}')
        base=items[uid][0] or 607
        require(base in START_GEAR[field],f'{uid} cannot be equipped as starting {field}')
        item=definitions[uid]
        mask=item.get('classMask',0)
        if mask:
            slot=row.get('slot')
            require(number(slot,0,trees.CLASS_END-1) and row.get('base') in trees.CLASS_IDS,'Invalid class for starting gear')
            job=slot if mask&128 else row.get('equipment',trees.CLASS_IDS.index(row['base']))
            require(number(job,0,255) and (bool(mask&(1<<job)) if job<16 else job in item.get('classSlots',[])),
                    f'{uid} excludes this class from starting equipment')
        requirements=item.get('requirements',{})
        if 'class' in requirements:
            require(row.get('base') in trees.CLASS_IDS and
                    requirements['class']==row.get('equipment',trees.CLASS_IDS.index(row['base'])),
                    f'{uid} requires a different equipment class')
        require(requirements.get('level',1)<=1,f'{uid} must be wearable at level 1')
        row[field]=base
        extra.append(64+i*KIT_STRIDE+indices[uid])
    return class_row(row,extra)

def class_row(c,access=()):
    require(isinstance(c,dict) and not set(c)-set(CLASS_LIMITS)-set(START_SLOTS)-{'id','slot','base','displayName','description'},'Unknown class setting')
    key=c.get('id','')
    slot=c.get('slot')
    require(number(slot,0,trees.CLASS_END-1) and slot!=7 and c.get('base') in trees.CLASS_IDS,'Invalid class slot or base')
    base=trees.CLASS_IDS.index(c['base'])
    require((slot<7 and slot==base and key==c['base']) or (slot>=8 and isinstance(key,str) and
            len(key.split('.'))==2 and all(valid(v) for v in key.split('.'))),'Invalid class identity')
    name=c.get('displayName','')
    desc=c.get('description','')
    require(isinstance(name,str) and re.fullmatch('[A-Za-z0-9][A-Za-z0-9 ]{0,21}',name) and name.strip()==name,
            'Choose a class name of up to 22 letters, digits or spaces')
    require(isinstance(desc,str) and re.fullmatch(r"[A-Za-z0-9 .,!?()'/-]{0,150}",desc),'Invalid class description')
    defaults=dict(zip(('strength','intelligence','dexterity','stamina'),BASE_STATS[base]))
    defaults.update(enabled=1,races=4095,points=20,gold=500,equipment=base)
    values=[]
    for field,(lo,hi) in CLASS_LIMITS.items():
        value=c.get(field,defaults.get(field,0))
        require(number(value,lo,hi),f'{key}: {field} must be {lo} to {hi}')
        values.append(value)
    for field,options in START_GEAR.items():
        v=c.get(field,0)
        require(number(v,0,608) and (v==0 or v in options or field!='weapon' and v==608),f'Invalid starting {field}')
    if c.get('shield',0) not in (0,608):
        require(c.get('weapon',0) in ONE_HAND or not c.get('weapon') and base not in (3,4),
                'Choose a one-handed weapon for a starting shield')
    if access or any(c.get(k) for k in START_SLOTS):
        values.extend(c.get(k,0) for k in START_SLOTS)
        values.extend(access)
    require(not c.get('icon') or c['icon'] in SKILL_ICONS,'Unknown class icon')
    return ','.join(['c',str(slot),str(base),key,name.encode().hex(),desc.encode().hex(),*map(str,values)]).encode()


def parse_class(row):
    _,slot,base,key,name,desc,*values=row.decode('ascii').split(',')
    extra=values[len(CLASS_LIMITS):]
    access=list(map(int,extra[len(START_SLOTS):]))
    require(access==sorted(set(access)) and all(0<=v<64+len(KIT_FIELDS)*KIT_STRIDE for v in access),REPAIR)
    kit=[(v-64)//KIT_STRIDE for v in access if v>=64]
    require(len(kit)==len(set(kit)),REPAIR)
    require((len(values)==len(CLASS_LIMITS) or len(extra)>=len(START_SLOTS)) and base.isdigit() and int(base)<7,REPAIR)
    c=dict(slot=int(slot),base=trees.CLASS_IDS[int(base)],id=key,displayName=bytes.fromhex(name).decode('ascii'),
           description=bytes.fromhex(desc).decode('ascii'),**dict(zip(CLASS_LIMITS,map(int,values))))
    c.update(zip(START_SLOTS,map(int,extra)))
    require(all(c.get(KIT_FIELDS[i],0) not in (0,608) for i in kit),REPAIR)
    require(class_row(c,access)==row,REPAIR)
    return c


def specialization_row(slot,job,level,name,desc,key):
    require(number(slot,1,255) and number(job,0,255) and job!=7 and number(level,1,60)
            and isinstance(key,str) and len(key.split('.'))==2 and all(valid(k) for k in key.split('.')),
            'Invalid specialization ID, owner, slot or level')
    require(isinstance(name,str) and re.fullmatch('[A-Za-z0-9][A-Za-z0-9 ]{0,21}',name) and name.strip()==name,
            'Choose a specialization name of up to 22 letters, digits or spaces')
    require(isinstance(desc,str) and re.fullmatch(r"[A-Za-z0-9 .,!?()'/-]{0,150}",desc),'Invalid specialization description')
    return f'z,{slot},{job},{level},{name.encode().hex()},{desc.encode().hex()},{key}'.encode()


def compile_packs(sources):
    skills={}
    skill_ids=set()
    packs, rules, items, set_keys = {}, {}, {}, set()
    names, set_names, colors = {}, {}, {}
    for name, data in sources:
        pack = json.loads(data.decode('utf-8-sig'), object_pairs_hook=unique)
        require(type(pack) is dict and set(pack)-{'merchants','sets','skills','skillTrees','skillOverrides','skillBonuses','classes','classOverrides','specializations','specializationLevel','specializationPoints','assets','bindings','rarityColors'} == {'id','schema','version','requires','definitions','labels'}
                and number(pack['schema'], 1, 1), f'Invalid manifest schema in {name}')
        key = pack['id']
        require(valid(key) and key == name.lower() and key not in packs
                and number(pack['version'], 1, 65535), f'Invalid pack ID or version in {name}')
        require(type(pack['requires']) is dict and type(pack['definitions']) is list
                and type(pack['labels']) is dict, f'Invalid fields in {key}')
        palette=pack.get('rarityColors',{})
        require(type(palette) is dict and all(k in TIERS and isinstance(v,str) and
                re.fullmatch(r'#[0-9a-fA-F]{6}',v) for k,v in palette.items()),
                f'Expected known rarities and #RRGGBB colors in {key}')
        packs[key] = pack
        require(type(pack.get('skills',[])) is list,'Expected a skills list')
        for skill in pack.get('skills',[]):
            row=skill_row(skill,key)
            require(skill['slot'] not in skills and skill['id'] not in skill_ids,'Duplicate skill slot or ID')
            skills[skill['slot']]=row
            skill_ids.add(skill['id'])
        sets = {}
        require(type(pack.get('sets',{})) is dict, 'Invalid sets')
        for name,info in pack.get('sets',{}).items():
            require(name.startswith(key+'.') and valid(name[len(key)+1:]) and type(info) is dict
                    and set(info)-{'displayName','additionalBonuses'}=={'pieces','stat','amount'}, 'Invalid set')
            group = int.from_bytes(hashlib.sha256(name.encode()).digest()[:4],'little')
            require(group and group not in set_keys, 'Set identity collision')
            set_keys.add(group)
            extra = info.get('additionalBonuses',[])
            require(type(extra) is list and len(extra)<64, 'Invalid additional bonuses')
            bonuses = []
            for b in [info,*extra]:
                require(type(b) is dict and (b is info or set(b)=={'pieces','stat','amount'})
                        and isinstance(b['stat'],str) and number(STATS.get(b['stat']),7,10)
                        and number(b['pieces'],2,17) and number(b['amount'],1,50), f'Invalid set bonus for {name}')
                bonuses.append((b['pieces'],STATS[b['stat']],b['amount']))
            sets[name] = (group,*(x for b in sorted(bonuses) for x in b))
        for rule in pack['definitions']:
            if type(rule) is dict and 'type' in rule and isinstance(rule.get('id'),str):
                rarity=rule.get('rarity')
                if isinstance(rarity,str) and rarity in palette:
                    colors[rule['id']]=palette[rarity].upper()
            if type(rule) is dict and 'type' in rule and 'displayName' in rule:
                rule=rule.copy()
                require(isinstance(rule.get('id'),str),'Invalid item ID')
                names[rule['id']]=rule.pop('displayName')
            if type(rule) is dict and 'type' in rule and 'damage' not in rule:
                uid = rule.get('id')
                require(isinstance(uid,str) and uid.startswith(key+'.') and uid not in items and uid not in rules,
                        'Invalid or duplicate item')
                items[uid] = advanced(rule,sets)
                if 'set' in rule:
                    sid=rule['set']
                    default=' '.join(part.capitalize() for part in sid.split('.')[1].split('_')).strip()
                    set_names[uid]=pack['sets'][sid].get('displayName',default)
                continue
            if type(rule) is dict and rule.get('type')=='weapon':
                require(set(rule)-{'price'}=={'id','type','base','rarity','lootBP','shopBP','damage','element','min','max'},
                        'Invalid weapon schema')
                uid = rule['id']
                require(isinstance(uid,str) and uid.startswith(key+'.') and uid not in items and uid not in rules
                        and isinstance(rule['base'],str) and rule['base'] in WEAPON_IDS and isinstance(rule['rarity'],str) and isinstance(rule['element'],str),
                        'Invalid or duplicate weapon')
                items[uid] = (WEAPON_IDS[rule['base']], TIERS.get(rule['rarity']), rule['lootBP'],rule['shopBP'],
                              rule['damage'], ELEMENTS.get(rule['element']), rule['min'],rule['max'])
                if 'price' in rule:
                    items[uid] += (rule['price'],)
                continue
            require(type(rule) is dict and set(rule) == {'id','event','stat','add','basisPoints'}, 'Invalid modifier schema')
            uid = rule['id']
            require(isinstance(uid,str) and uid.startswith(key+'.') and valid(uid[len(key)+1:])
                    and uid not in rules and uid not in items and len(rules)<64, f'Invalid or duplicate modifier {uid}')
            require(rule['event']=='pickup' and rule['stat']=='gold'
                    and number(rule['add'], -10000, 10000) and number(rule['basisPoints'], -10000, 10000),
                    f'Unsupported event or modifier in {uid}')
            rules[uid] = rule
        for group,*_ in sets.values():
            require(any(len(v) in EXTENDED_WIDTHS and v[6]==group for v in items.values()), 'Unused item set')
        for uid, labels in pack['labels'].items():
            require(uid.startswith(key+'.') and uid in rules and type(labels) is dict and 'en' in labels
                    and all(valid(lang) and isinstance(label,str) and 0<len(label)<=128 for lang,label in labels.items()),
                    f'Invalid localization for {uid}')
    done = set()
    def verify(key, stack):
        require(key not in stack, 'Cyclic pack dependency')
        if key in done:
            return
        for dep, version in packs[key]['requires'].items():
            require(dep in packs and number(version,1,65535) and packs[dep]['version']==version,
                    f'{key} requires {dep} version {version}')
            verify(dep, stack | {key})
        done.add(key)
    for key in packs:
        verify(key, set())
    # Retain the original modifier section and append sorted weapon definitions when present.
    payload = '1|' + ';'.join(f"{uid},{r['add']},{r['basisPoints']}" for uid,r in sorted(rules.items()))
    offers = []
    indices = {uid:i for i,uid in enumerate(sorted(items))}
    for key,pack in packs.items():
        shops = pack.get('merchants',{})
        require(type(shops) is dict and set(shops)<=set(SHOPS), f'Unknown merchant area in {key}')
        for area,entries in shops.items():
            require(type(entries) is list, f'Expected an offer list for {area}')
            for entry in entries:
                require(type(entry) is dict and set(entry)-{'stackSize'}=={'item','chance','quantity'}
                        and isinstance(entry['item'],str) and entry['item'] in indices,
                        f'Invalid item offer in {key} for {area}')
                uid = entry['item']
                require(uid.startswith(key+'.') or uid.split('.')[0] in pack['requires'],
                        f'Missing pack dependency for {uid}')
                require(number(entry['chance'],1,100) and number(entry['quantity'],1,MAX_EXTRAS),
                        f'Invalid merchant chance or quantity for {uid}')
                units=entry.get('stackSize',stack_size(items[uid][0]))
                offers.append((SHOPS.index(area),indices[uid],entry['chance'],entry['quantity'],units))
    blob = payload.encode('ascii') + weapon_rows(items,names,set_names,colors) + merchant_rows(sorted(offers),items)

    access={}
    for pack in packs.values():
        for item in pack['definitions']:
            if 'classSlots' not in item:continue
            ids=item['classSlots']
            require(type(ids)==list and ids and all(number(i,16,255) for i in ids) and
                    ids==sorted(set(ids)) and item.get('classMask',0)&128,'Invalid additional equipment classes')
            for i in ids:access.setdefault(i,[]).append(indices[item['id']])
    definitions={d['id']:d for p in packs.values() for d in p['definitions'] if 'type' in d}
    profiles={}
    for key,pack in packs.items():
        require(type(pack.get('classes',[])) is list and type(pack.get('classOverrides',{})) is dict,'Invalid class collection')
        for c in pack.get('classes',[]):
            row=resolve_kit(c,pack,items,indices,definitions,sorted(access.get(c.get("slot"),[])) if isinstance(c,dict) and type(c.get("slot"))==int else ())
            require(c['slot']>=8 and c['id'].startswith(key+'.') and c['slot'] not in profiles,'Class slot or pack conflict')
            profiles[c['slot']]=row
        for job,changes in pack.get('classOverrides',{}).items():
            require(job in trees.CLASS_IDS and type(changes) is dict,'Invalid original class override')
            i=trees.CLASS_IDS.index(job)
            require(i not in profiles and not set(changes)&{'slot','base','id'},'Conflicting class override')
            profiles[i]=resolve_kit(dict(changes,id=job,slot=i,base=job),pack,items,indices,definitions)
    bases={i:parse_class(row)['base'] for i,row in profiles.items() if i>=8}
    require(set(access)<=set(bases),"Item references a missing custom class")
    known=255+sum(1<<i for i in bases)
    for rule in (item for pack in packs.values() for item in pack["definitions"]):
        require(not rule.get('classMask',0)&~known,'Item references a missing custom class')
    for race in range(12):
        require(any(i not in profiles or (parse_class(profiles[i])['enabled'] and parse_class(profiles[i])['races']&(1<<race))
                    for i in [*range(7),*bases]), 'Each appearance needs at least one playable class')
    levels=[p['specializationLevel'] for p in packs.values() if 'specializationLevel' in p]
    require(all(number(v,1,60) and v==levels[0] for v in levels),
            'All packs must agree on one specialization level (1-60)')
    level=levels[0] if levels else 30
    curves=[]
    for p in packs.values():
        if 'specializationPoints' not in p:continue
        curve=p['specializationPoints']
        require(isinstance(curve,dict) and all(k in {str(i) for i in range(level,61)}
                and number(v,0,20) for k,v in curve.items()), 'Use levels from unlock through 60 and 0-20 points per level')
        rate=1
        awards=[]
        for n in range(level,61):
            rate=curve.get(str(n),rate)
            awards.append(rate)
        curves.append(awards)
    require(all(a==curves[0] for a in curves),'Specialization point curves must match across packs')
    awards=curves[0] if curves else []
    suffix=b''.join(b','+str(v).encode() for v in awards) if any(v!=1 for v in awards) else b''
    specs=trees.specialization_map(packs.values())
    classes=trees.class_map(packs.values())
    owners={}
    spec_rows={}
    for p in packs.values():
        for spec in p.get('specializations',[]):
            index,owner=specs[spec['id']]
            job=trees.CLASS_IDS.index(owner) if owner in trees.CLASS_IDS else classes[owner][0]
            owners[index]=job
            spec_rows[index]=specialization_row(spec['slot'],job,level,spec.get('displayName'),spec.get('description',''),spec['id'])+suffix
    plan=trees.layout(packs.values())
    for i,row in profiles.items():
        starter=parse_class(row)['starter']
        if not starter:continue
        job=parse_class(row)['base']
        native=trees.TREES[job]
        ids=[source for j,source,*_ in plan if j==i] or range(len(native))
        def spell(source):
            if 102<=source<230:return source
            node=trees.DONORS[source] if source>=230 else native[source]
            origin,index=divmod(source-230,20) if source>=230 else (trees.CLASS_IDS.index(job),source)
            return node[0] if node[1] and trees.LEVELS[trees.CLASS_IDS[origin]][index]==1 else 0
        require(starter in map(spell,ids) and (starter<102 or int(skills[starter].split(b',')[4])==1),
                f'Class {i} needs its starting spell on the tree at level 1')
    overrides={}
    for pack in packs.values():
        values=pack.get('skillOverrides',{})
        bonus=pack.get('skillBonuses',{})
        require(type(values)==dict and type(bonus)==dict,'Expected original override maps')
        for key in values.keys()|bonus.keys():
            require(key in {str(i) for i in ORIGINAL_IDS} and key not in overrides and (key not in values or values[key])
                    and (key not in bonus or bonus[key]),'Unknown, duplicate or empty global override for '+key)
            overrides[key]=override_row(key,values.get(key,[]),bonus.get(key))
    if skills or plan or overrides or profiles:
        require(sum(row.split(b',')[2]==b'3' for row in skills.values())<=1,'Only one custom riposte trigger is available')
        require(sorted(skills)==list(range(102,102+len(skills))), 'Allocate skill slots consecutively from 102')
        trees.validate(plan,set(skills),bases,owners)
        rows=[skills[k] for k in sorted(skills)]
        rows.extend(profiles[k] for k in sorted(profiles))
        rows.extend(spec_rows[k] for k in sorted(spec_rows))
        rows.extend(('t,'+','.join(map(str,row))).encode() for row in plan)
        rows.extend(overrides[k] for k in sorted(overrides,key=int))
        blob+=b'~'+b';'.join(rows)
    require(len(blob)<=PACK_LIMIT, 'Content exceeds launch limit')
    return blob


def encode_pack(blob):
    require(blob.startswith(b'1|'), 'Unknown gameplay format')
    if b'~' in blob:
        base,skills=blob.split(b'~',1)
        inner=encode_pack(base)
        data=HEADER.pack(b'CRPK',7,len(inner))+inner+skills
        require(len(data)+32<=PACK_LIMIT, 'Skills exceed pack limit')
        return data+hashlib.sha256(data).digest()
    modifiers, _, weapons = blob[2:].partition(b'|')
    weapons, _, offers = weapons.partition(b'|')
    rows = modifiers.split(b';') if modifiers else []
    # Keep existing unpriced content byte-identical, including its save fingerprint.
    priced = any(row.count(b',')==9 for row in weapons.split(b';'))
    # Older elemental-only packs have a one-byte base ID. Use the existing
    # wide format for high IDs without changing earlier pack fingerprints.
    wide = any(row.count(b',') in EXTENDED_WIDTHS or int(row.split(b',',2)[1])>255
               for row in weapons.split(b';') if row)
    version = 5 if wide else 4 if priced else 3 if offers else 2 if weapons else 1
    if any(row.count(b',')==4 for row in offers.split(b';')):
        version = 6
    data = bytearray(HEADER.pack(b'CRPK', version, len(rows)))
    for row in rows:
        name, add, points = row.split(b',')
        data += ROW.pack(len(name), int(add), int(points)) + name
    if weapons:
        entries = weapons.split(b';')
        data.append(len(entries))
        for entry in entries:
            name,*values = entry.split(b',')
            if version>=5:
                data += struct.pack('<BB'+'I'*len(values),len(name),len(values),*map(int,values))+name
                continue
            data += WEAPON.pack(len(name),*map(int,values[:8])) + name
            if priced:
                data += PRICE.pack(int(values[8]) if len(values)==9 else NATIVE_PRICE)
    if offers:
        for row in offers.split(b';'):
            values=list(map(int,row.split(b',')))
            if version==6:
                data += STACK_OFFER.pack(*(values if len(values)==5 else values+[1]))
            else:
                data += OFFER.pack(*values)
    # The trailer detects accidental damage. Approval uses the separate build hash.
    return bytes(data) + hashlib.sha256(data).digest()


def decode_pack(raw):
    require(HEADER.size + 32 <= len(raw) <= PACK_LIMIT, REPAIR)
    data = raw[:-32]
    require(hashlib.sha256(data).digest() == raw[-32:], REPAIR)
    magic, version, count = HEADER.unpack_from(data)
    if magic==b'CRPK' and version==7:
        inner=data[HEADER.size:HEADER.size+count]
        require(len(inner)==count and count>=HEADER.size and HEADER.unpack_from(inner)[1]<7,REPAIR)
        payload=data[HEADER.size+count:]
        seen=set()
        plan=[]
        profiles={}
        owners={}
        spec_ids=set()
        unlock=None
        last_override=0
        for slot,row in enumerate(payload.split(b';'),102):
            if row.startswith(b'o,'):
                key,_,raw=row[2:].partition(b'!')
                index=int(key)
                require(index>last_override and index in ORIGINAL_IDS,REPAIR)
                last_override=index
                spec={}
                decode_extension(spec,b'1,'+raw)
                bonus={'effects':spec['effects']} if 'effects' in spec else None
                require((spec.get('columns') or bonus) and override_row(str(index),spec.get('columns',[]),bonus)==row,REPAIR)
                continue
            require(not last_override,REPAIR)
            if row.startswith(b'c,'):
                c=parse_class(row)
                require(not plan and c['slot'] not in profiles,REPAIR)
                profiles[c['slot']]=c
                continue
            if row.startswith(b'z,'):
                _,index,job,level,name,desc,key,*rates=row.decode('ascii').split(',')
                require(not rates or len(rates)==61-int(level) and all(v in {str(i) for i in range(21)} for v in rates),REPAIR)
                if unlock is not None:require(rates==point_rates,REPAIR)
                point_rates=rates
                index,job,level=map(int,(index,job,level))
                require(not plan and key not in spec_ids and trees.CLASS_END+index not in owners and
                        unlock in (None,level) and specialization_row(index,job,level,bytes.fromhex(name).decode('ascii'),
                        bytes.fromhex(desc).decode('ascii'),key)==b','.join(row.split(b',')[:7]),REPAIR)
                owners[trees.CLASS_END+index]=job
                spec_ids.add(key)
                unlock=level
                continue
            if row.startswith(b't,'):
                fields=row.split(b',')[1:]
                require(5<=len(fields)<5+trees.MAX_NODES and all(x.isdigit() for x in fields),REPAIR)
                plan.append(tuple(map(int,fields)))
                continue
            require(not plan,REPAIR)
            row_core,advanced,raw=row.partition(b':')
            body,has_ranks,rank_bytes=row_core.partition(b'@')
            base,sep,extension=body.partition(b'!')
            fields=base.decode('ascii').split(',')
            require(len(fields) in (11,11+len(SKILL_CHOICES)+len(SKILL_NUMBERS)) and fields[2] in tuple(map(str,range(len(SKILL_TYPES)))) and fields[3]==str(slot),REPAIR)
            uid=fields[0]
            require(valid(uid.split('.')[0]) and uid not in seen,REPAIR)
            seen.add(uid)
            label=fields[1].split('.')
            require(len(label) in (1,3,4),REPAIR)
            skill=dict(id=uid,displayName=bytes.fromhex(label[0]).decode('ascii'),tree='wizard',
                       template=SKILL_TYPES[int(fields[2])],**dict(zip(SKILL_LIMITS,map(int,fields[3:]))))
            if len(label)>=3:
                skill.update(icon=int(label[1]),description=bytes.fromhex(label[2]).decode('ascii'))
            if len(fields)>11:
                for key,value in zip((*SKILL_CHOICES,*SKILL_NUMBERS),map(int,fields[11:])):
                    if key in SKILL_CHOICES:
                        require(0<=value<len(SKILL_CHOICES[key]),REPAIR)
                        value=SKILL_CHOICES[key][value]
                    skill[key]=value
            if len(label)==4:skill['rankDescription']=bytes.fromhex(label[3]).decode('ascii')
            if advanced:decode_advanced(skill,raw)
            if sep:decode_extension(skill,extension)
            if has_ranks:decode_ranks(skill,rank_bytes)
            require(skill_row(skill,uid.split('.')[0])==row,REPAIR)
        trees.validate(plan,set(range(102,102+len(seen))),{i:c['base'] for i,c in profiles.items() if i>=8},owners)
        return decode_pack(inner)+b'~'+payload
    require(magic == b'CRPK' and version in (1,2,3,4,5,6) and count <= 64, REPAIR)
    offset, previous, rows = HEADER.size, b'', []
    for _ in range(count):
        require(offset + ROW.size <= len(data), REPAIR)
        length, add, points = ROW.unpack_from(data, offset)
        offset += ROW.size
        name = data[offset:offset+length]
        offset += length
        require(len(name) == length and previous < name and
                re.fullmatch(rb'[a-z][a-z0-9_]{0,30}\.[a-z][a-z0-9_]{0,30}', name)
                and abs(add) <= 10000 and abs(points) <= 10000, REPAIR)
        rows.append(b'%s,%d,%d' % (name, add, points))
        previous = name
    items, names, set_names, colors = {}, {}, {}, {}
    if version>=2:
        require(offset<len(data) and 1<=data[offset]<=96, REPAIR)
        previous = ''
        length = data[offset]
        offset += 1
        for _ in range(length):
            require(offset+WEAPON.size<=len(data), REPAIR)
            if version>=5:
                size,n = data[offset:offset+2]
                offset += 2
                require(n in (8,9,*EXTENDED_WIDTHS) and offset+n*4+size<=len(data), REPAIR)
                values = struct.unpack_from('<'+'I'*n,data,offset)
                offset += n*4
            else:
                size,*values = WEAPON.unpack_from(data,offset)
                offset += WEAPON.size
            name = data[offset:offset+size].decode('ascii',errors='replace')
            name,item_hex,set_hex,color=split_title(name)
            if color:
                colors[name]=color
            if item_hex:
                names[name]=bytes.fromhex(item_hex).decode('ascii',errors='replace')
            if set_hex:
                set_names[name]=bytes.fromhex(set_hex).decode('ascii',errors='replace')
            require(name>previous and all(row.split(b',')[0]!=name.encode('ascii') for row in rows), REPAIR)
            previous = name
            offset += size
            if version==4:
                require(offset+PRICE.size<=len(data), REPAIR)
                price, = PRICE.unpack_from(data,offset)
                offset += PRICE.size
                if price!=NATIVE_PRICE:
                    values.append(price)
            items[name] = values
    merchants = b''
    if version==4:
        require(any(len(values)==9 for values in items.values()), REPAIR)
    if version in (3,6) or (version>=4 and offset<len(data)):
        fmt=STACK_OFFER if version==6 else OFFER
        require(offset<len(data) and (len(data)-offset)%fmt.size==0, REPAIR)
        merchants = merchant_rows(fmt.iter_unpack(data[offset:]),items)
    else:
        require(offset == len(data), REPAIR)
    return b'1|' + b';'.join(rows) + weapon_rows(items,names,set_names,colors) + merchants


def split_title(key):
    key,mark,rgb=key.partition('#')
    require(not mark or re.fullmatch('[0-9A-F]{6}',rgb),REPAIR)
    parts=key.split('.')
    require(2<=len(parts)<=4 and parts[-1],REPAIR)
    for title in parts[2:]:
        require(re.fullmatch(r'(?:[0-9a-f]{2}){0,40}',title),REPAIR)
    item_title,set_title=(parts[2:]+['',''])[:2]
    return '.'.join(parts[:2]),item_title,set_title,mark+rgb


def split_names(blob):
    """Keep presentation in the pack, but send only gameplay to save and room checks."""
    core,delimiter,skills=blob.partition(b'~')
    labels=[]
    if skills:
        rows=[]
        for row in skills.split(b';'):
            if row.startswith(b'c,'):
                fields=row.split(b',')
                icon=6+list(CLASS_LIMITS).index('icon')
                labels.append(b'.'.join([fields[4],fields[icon],fields[5]]).decode('ascii'))
                fields[4:6]=[b'436c617373',b'']
                fields[icon]=b'0'
                rows.append(b','.join(fields))
                continue
            if row.startswith(b'z,'):
                fields=row.split(b',')
                labels.append(b'.'.join(fields[4:6]).decode('ascii'))
                fields[4:6]=[b'',b'']
                rows.append(b','.join(fields))
                continue
            if row.startswith((b't,',b'o,')):
                rows.append(row)
                continue
            uid,title,rest=row.split(b',',2)
            labels.append(title.decode('ascii'))
            rows.append(uid+b',,'+rest)
        skills=b';'.join(rows)
    suffix='~'+','.join(labels) if labels else ''
    parts = core.split(b'|')
    if len(parts)<3:
        return core+delimiter+skills,suffix
    rows = parts[2].split(b';')
    names = []
    for i,row in enumerate(rows):
        key,sep,values = row.partition(b',')
        uid,title,set_title,color=split_title(key.decode('ascii'))
        rows[i] = uid.encode('ascii')+sep+values
        names.append((title or '-')+(':'+set_title if set_title else '')+color)
    parts[2] = b';'.join(rows)
    return b'|'.join(parts)+delimiter+skills, (','.join(names) if any(n!='-' for n in names) else '')+suffix


def gameplay_hash(blob):
    return hashlib.sha256(split_names(blob)[0]).hexdigest()


def saved_items(gameplay):
    """Match the base and modifier words used by Collection::identify on disk."""
    items={}
    core,_,skills=gameplay.partition('~')
    by_slot={}
    assigned=set()
    for row in skills.split(';') if skills else []:
        fields=row.split(',')
        if fields[0]=='c':
            if int(fields[1])>=8:items['class:'+fields[3]]=(fields[1],fields[2])
            continue
        if fields[0]=='z':
            items['specialization:'+fields[6]]=tuple(fields[1:4])
            continue
        if fields[0]=='o':continue
        if fields[0]=='t':
            job,slot=fields[1:3]
            if slot in by_slot:
                assigned.add(slot)
                if job=='7':continue
                items['learn:'+job+':'+by_slot[slot]]=slot
            continue
        by_slot[fields[3]]=fields[0]
        items['skill:'+fields[0]]=(fields[3],fields[5])
    for slot,uid in by_slot.items():
        if slot not in assigned:items['learn:4:'+uid]=slot
    parts=core.split('|')
    if len(parts)>2:
        row=parts[2]
        for entry in row.split(';'):
            uid,*fields=entry.split(',')
            values=list(map(int,fields))
            if len(values) in (8,9):
                identity=('weapon',values[0],*values[4:8])
            else:
                # Advanced equipment also saves the item tag and optional elemental damage.
                element=values[21:24] if len(values)>=24 else [0,0,0]
                identity=('advanced',values[0],values[5],*values[13:21],*element)
            items[uid]=identity
    return items


def release_history(root):
    path=root/'Official/history.json'
    if not path.exists():
        return {}
    history=json.loads(path.read_bytes(),object_pairs_hook=unique)
    require(type(history) is dict, 'Invalid official gameplay history')
    for digest,gameplay in history.items():
        require(isinstance(gameplay,str) and gameplay.startswith('1|') and
                hashlib.sha256(gameplay.encode()).hexdigest()==digest, 'Invalid official gameplay history')
    return history


def compatible_items(old,new):
    # Match by stable ID. Removing a middle skill compacts the contiguous
    # slot list. A new, unrelated skill cannot inherit a previous slot.
    old_slots={v[0] for k,v in old.items() if k.startswith('skill:')}
    retired=any(k.startswith('skill:') and k not in new for k in old)
    for k,v in old.items():
        if k.startswith('learn:'):continue
        if k.startswith('specialization:'):
            if k not in new or new[k][:2]!=v[:2] or int(new[k][2])>int(v[2]):return False
            continue
        if k.startswith('skill:') and retired:
            if k in new and new[k][1]!=v[1]:return False
        elif k not in new and v[0] in ('weapon','advanced'):
            continue
        elif new.get(k)!=v:return False
    return not any(k.startswith('skill:') and k not in old and v[0] in old_slots
                   for k,v in new.items())


def retirement(previous, current):
    """Only carry forward data needed to retire identities from verified sources."""
    old,new=saved_items(previous),saved_items(current)
    require(compatible_items(old,new),'Incompatible official save layout.')
    slots={}
    tags=set()
    for key,value in old.items():
        if key.startswith('skill:'):
            target=int(new[key][0]) if key in new else 0
            if target!=int(value[0]):slots[int(value[0])]=target
        elif key not in new and value[0]=='weapon':
            _,base,damage,element,low,high=value
            tags.add((base,struct.pack('<8H',35,damage,0,0x5242,element,low,high,0)))
        elif key not in new and value[0]=='advanced':
            tags.add((value[1],struct.pack('<HH',value[2],0x5243)))
    if not slots and not tags:return None
    starters={}
    for row in previous.partition('~')[2].split(';'):
        if row.startswith('c,'):
            fields=row.split(',')
            starters[int(fields[1])]=int(fields[6+list(CLASS_LIMITS).index('starter')])
    return slots,tuple(sorted(tags)),starters


def donor_sources(gameplay):
    return [(int(fields[1]),int(fields[2])) for row in gameplay.partition('~')[2].split(';')
            if row.startswith('t,') and (int((fields:=row.split(','))[2])>=230 or int(fields[1])>=256)]


def compatible_releases(root,blob):
    current=split_names(blob)[0].decode('ascii')
    items=saved_items(current)
    return tuple(sorted(key for key,old in release_history(root).items()
                        if old!=current and compatible_items(saved_items(old),items)))


def record_release(root,expected):
    # Called after both packages pass. Only bundled sources enter the release lineage.
    blob=compile_packs(inputs(root,'rta',bundled=True))
    require(gameplay_hash(blob)==expected,'Gameplay changed during packaging. Rebuild both setups.')
    history=release_history(root)
    if expected in history:
        return
    history[expected]=split_names(blob)[0].decode('ascii')
    folder=root/'Official'
    folder.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        staged=Path(tmp)/'history.json'
        staged.write_bytes((json.dumps(history,indent=2,sort_keys=True)+'\n').encode())
        staged.replace(folder/'history.json')


def distribution(root):
    # Never promote a local test expansion into a release.
    blob = compile_packs(inputs(root, 'rta', bundled=True))
    pack = encode_pack(blob)
    require(decode_pack(pack) == blob, 'Content round trip failed')
    digest = gameplay_hash(blob)
    source = Path(__file__).read_bytes()
    marker = b'RELEASE_HASH = ' + b'None'
    require(source.count(marker) == 1, 'Build releases from development sources')
    loader = source.replace(marker, b'RELEASE_HASH = ' + repr(digest).encode())
    upgrades=b'SAVE_UPGRADES = '+b'()'
    require(loader.count(upgrades)==1, 'Missing upgrade marker')
    compatible=compatible_releases(root,blob)
    loader=loader.replace(upgrades,b'SAVE_UPGRADES = '+repr(compatible).encode())
    current=split_names(blob)[0].decode('ascii')
    history=release_history(root)
    retirements={key:plan for key in compatible
                 if (plan:=retirement(history[key],current))}
    marker=b'SAVE_RETIREMENTS = '+b'{}'
    require(loader.count(marker)==1, 'Missing retirement marker')
    loader=loader.replace(marker,b'SAVE_RETIREMENTS = '+repr(retirements).encode())
    donors={key:rows for key,data in history.items() if (rows:=donor_sources(data))}
    loader=loader.replace(b'OLD_DONORS = '+b'{}',b'OLD_DONORS = '+repr(donors).encode())
    # Keep the recovery copy in the versioned loader, outside editable Content.
    recovery = b'REPAIR_PACK = ' + b'None'
    require(loader.count(recovery) == 1, 'Missing repair marker')
    import zlib, base64
    art=rta_pack_art.bundle(root,inputs(root,'rta',bundled=True))
    if len(art)>4:
        loader=loader.replace(b'RELEASE_ASSETS = '+b'None',b'RELEASE_ASSETS = '+repr(base64.b64encode(zlib.compress(art))).encode())
    return digest, pack, loader.replace(recovery, b'REPAIR_PACK = ' + repr(pack).encode())


def committed_manifests(root):
    import subprocess
    require((root.parent/'.git').exists(), 'Repair needs the original checkout or matching setup files.')
    def git(*args):
        result = subprocess.run(['git', *args], cwd=root.parent, capture_output=True,
                                creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        require(result.returncode == 0, 'Could not read the committed gameplay manifests.')
        return result.stdout
    names=['Base','Reborn']
    for path in git('ls-tree','-r','--name-only','-z','HEAD','--','Content/Official').split(b'\0'):
        if path.endswith(b'/manifest.json'):
            parts=path.decode().split('/')
            require(len(parts)==4 and valid(parts[2]),'Invalid committed official pack path')
            names.append(parts[2])
    rows=[]
    for name in names:
        folder=name if name in ('Base','Reborn') else 'Official/'+name
        rows.append((name,git('show',f'HEAD:Content/{folder}/manifest.json')))
    return rows


def repair(root, build_hash=None):
    """Restore this build's inputs without loading or rewriting any saves."""
    import shutil
    import time
    backups = root.parent/'Content Backups'
    def safe(path):
        require(not linked(path),
                f'Cannot repair through a link: {path}')
    safe(root)
    safe(backups)
    changes = {}
    extras = []
    if RELEASE_HASH is not None:
        blob = decode_pack(REPAIR_PACK)
        changes[root/'Reborn.pak'] = REPAIR_PACK
    else:
        rows = committed_manifests(root)
        blob = compile_packs(rows)
        official=root/'Official'
        safe(official)
        for name, data in rows:
            folder=root/name if name in ('Base','Reborn') else official/name
            safe(folder)
            changes[folder/'manifest.json'] = data
        for parent in (root/'Expansions',official):
            safe(parent)
            if parent.exists():
                for path in parent.iterdir():
                    if path == root/'Expansions'/'_samples':
                        continue
                    if path.is_dir() and path/'manifest.json' not in changes:
                        safe(path)
                        extras.append(path)
    digest = gameplay_hash(blob)
    require((not RELEASE_HASH or digest == RELEASE_HASH) and (not build_hash or digest == build_hash),
            'The repair copy does not match this launcher. Restore the matching setup files.')
    for path, data in list(changes.items()):
        safe(path)
        if path.exists():
            require(path.is_file(), f'Expected a file at {path}')
            if path.stat().st_size <= max(PACK_LIMIT, 131072):
                current = path.read_bytes()
                if current == data or (not RELEASE_HASH and current.replace(b'\r\n', b'\n') == data.replace(b'\r\n', b'\n')):
                    del changes[path]
    if not changes and not extras:
        return 'Content packs are already up to date.'
    root.mkdir(exist_ok=True)
    saved = {}
    installed = []
    moved = []
    backup = None
    if extras or any(p.exists() for p in changes):
        backups.mkdir(exist_ok=True)
        backup = Path(tempfile.mkdtemp(prefix=time.strftime('%Y%m%d-%H%M%S-'), dir=backups))
        for path in changes:
            if path.exists():
                dest = backup/path.relative_to(root)
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(path, dest)
                saved[path] = dest
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        staged = Path(tmp)/'replacement'
        try:
            for path, data in changes.items():
                path.parent.mkdir(parents=True,exist_ok=True)
                staged.write_bytes(data)
                staged.replace(path)
                installed.append(path)
            for path in extras:
                dest = backup/path.relative_to(root)
                dest.parent.mkdir(parents=True, exist_ok=True)
                path.rename(dest)
                moved.append((path, dest))
            current = (decode_pack((root/'Reborn.pak').read_bytes()) if RELEASE_HASH
                       else compile_packs(inputs(root, 'rta')))
            require(current == blob, 'Repaired content failed verification.')
        except (OSError, ValueError):
            for path, dest in reversed(moved):
                dest.rename(path)
            for path in reversed(installed):
                if path in saved:
                    shutil.copy2(saved[path], staged)
                    staged.replace(path)
                else:
                    path.unlink()
            raise
    return 'Content packs repaired.' + (f'\nBackup saved in {backup}' if backup else '')


def launch(root, game, progress, binary, build_hash=None, *, with_names=False):
    if RELEASE_HASH and build_hash:
        require(RELEASE_HASH == build_hash, 'Reborn loader and launcher versions differ. Restore the matching setup files.')
    reference = RELEASE_HASH or build_hash or distribution(root)[0]
    digest, payload, names = prepare(root, game, progress, binary, reference=reference,with_names=True)
    if RELEASE_HASH is None and digest==reference:
        # Remember local official launches between releases. Never record test expansions.
        cache=progress.parent/'ContentCache'
        target=cache/('official-'+digest+'.bin')
        if not target.exists():
            with tempfile.TemporaryDirectory(dir=cache) as tmp:
                staged=Path(tmp)/'official'
                staged.write_bytes(payload.encode('ascii'))
                staged.replace(target)
    import zlib, base64
    if RELEASE_HASH is None:
        art=rta_pack_art.bundle(root,inputs(root,game))
    else:
        art=zlib.decompress(base64.b64decode(RELEASE_ASSETS)) if RELEASE_ASSETS else b'RBA1'
    shared=progress.parent if digest==reference else progress.parent/'Modified'/digest
    target=shared/'Reborn.assets'
    if len(art)>4 or target.exists():
        shared.mkdir(parents=True,exist_ok=True)
        with tempfile.TemporaryDirectory(dir=shared) as temp:
            staged=Path(temp)/'bundle'
            staged.write_bytes(art)
            staged.replace(target)
    result = digest, payload, 'official' if digest == reference else 'modified'
    return (*result,names) if with_names else result


def prepare(root, game, progress, binary=None, *, reference=None, with_names=False):
    require(game in GAMES, 'Unsupported disc for Reborn gameplay')
    has_skills=has_trees=expanded=passives=recipes=companions=True
    if binary:
        import mmap
        with binary.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as image:
            class_support=image.find(b"RTA_CLASSES_V2")>=0
            unassigned=image.find(b"RTA_UNASSIGNED_V1")>=0
            grouped_links=image.find(b"RTA_GROUPS_V1")>=0
            multi_links=image.find(b"RTA_LINKS_V1")>=0
            staged_rules=image.find(b"RTA_RULES_V2")>=0
            has_rules=image.find(b"RTA_RULES_V1")>=0
            has_ranks=image.find(b"RTA_RANKS_V1")>=0
            companions=image.find(b"RTA_COMPANIONS_V2")>=0
            recipes=image.find(b"RTA_RECIPES_V1")>=0
            passives=image.find(b"RTA_PASSIVES_V1")>=0
            expanded=image.find(b"RTA_SKILL_CAP128_V2")>=0
            has_specializations=image.find(b"RTA_SPEC_POINTS_V1")>=0
            has_trees=image.find(b"RTA_TREES_V1")>=0
            has_skills=image.find(b"RTA_SKILLS_V2")>=0
            require(image.find(b"RTA_CONTENT_V1") >= 0 and image.find(b"RTA_SHOPS_V3") >= 0, 'Rebuild this ISO once for Reborn gameplay.')
    def supported(blob):
        if binary and not has_specializations:
            require(not any(row.startswith(b'z,') for row in blob.partition(b'~')[2].split(b';')),
                    'Rebuild this ISO to use specialization trees.')
        if binary and not class_support:
            require(not any(row.startswith(b'c,') for row in blob.partition(b'~')[2].split(b';')),
                    "Rebuild this ISO to use custom classes.")
        if binary and not unassigned:
            require(not any(row.startswith(b't,7,') for row in blob.partition(b'~')[2].split(b';')),
                    "Rebuild this ISO to keep unassigned skills.")
        if binary and not grouped_links:
            require(not any(row.startswith(b't,') and row.split(b',')[5]==b'374' for row in blob.partition(b'~')[2].split(b';')),
                    "Rebuild this ISO for grouped skill prerequisites.")
        if binary and not multi_links:
            require(not any(row.startswith(b't,') and row.count(b',')>5 for row in blob.partition(b'~')[2].split(b';')),
                    "Rebuild this ISO for multiple skill prerequisites.")
        if binary and not staged_rules:require(b":2," not in blob.partition(b"~")[2],"Rebuild this ISO for targeted modifiers and visual stages.")
        if binary and not has_rules:require(b":" not in blob,"Rebuild this ISO for combat rules.")
        if binary and not has_ranks:require(b"@" not in blob and not re.search(rb",[^,]*[.][0-9]+[.][a-f0-9]*[.]",blob),"Rebuild this ISO for skill rank progression.")
        require(companions or b"^" not in blob.partition(b"~")[2],"Rebuild this ISO for companion skills.")
        require(recipes or b"!" not in blob.partition(b"~")[2],"Rebuild this ISO for composite skills.")
        if not recipes:
            for row in blob.partition(b"~")[2].split(b";"):
                fields=row.split(b",")
                if len(fields)>=20 and fields[0]!=b't':
                    require(all(int(fields[i])<=limit for i,limit in ((13,4),(14,3),(18,3),(19,4))),
                            "Rebuild this ISO for new skill visuals and sounds.")
        if not passives:
            for row in blob.partition(b"~")[2].split(b";"):
                fields=row.split(b",")
                if len(fields)<3:continue
                value=int(fields[2])
                needs=(value in trees.DONORS and not trees.DONORS[value][1]) if fields[0]==b't' else value>=5
                require(not needs,"Rebuild this ISO once for passive skills.")
        require(expanded or b"~" not in blob or (blob.partition(b"~")[2].count(b";")<8 and b";t," not in blob and b"~t," not in blob),"Rebuild this ISO once for expanded skill trees.")
        require(has_trees or (b"~t," not in blob and b";t," not in blob),"Rebuild this ISO once for editable skill trees.")
        require(has_skills or b'~' not in blob,'Rebuild this ISO once to enable custom skills.')
        return blob
    if RELEASE_HASH is not None:
        try:
            with (root/'Reborn.pak').open('rb') as stream:
                blob = decode_pack(stream.read(PACK_LIMIT+1))
        except OSError as exc:
            raise ValueError(REPAIR) from exc
        return checked(progress, supported(blob), RELEASE_HASH, with_names)
    sources = list(inputs(root,game))
    # Include compiler code in the input key, but only compiled gameplay in
    # session/save identity. Different languages and line endings interoperate.
    key = hashlib.sha256(Path(__file__).read_bytes())
    for name, data in sources:
        key.update(name.encode() + b'\0' + hashlib.sha256(data).digest())
    cache = progress.parent/'ContentCache'
    cache.mkdir(parents=True, exist_ok=True)
    index = cache/'current'
    if index.is_file() and index.stat().st_size == 129:
        source, _, digest = index.read_bytes().decode('ascii',errors='replace').partition(':')
        if source == key.hexdigest() and re.fullmatch('[a-f0-9]{64}', digest):
            target = cache/(digest+'.bin')
            if target.is_file() and target.stat().st_size <= PACK_LIMIT:
                cached = target.read_bytes()
                if hashlib.sha256(cached).hexdigest() == digest:
                    return checked(progress, supported(cached), reference, with_names,root)
    blob = supported(compile_packs(sources))
    digest = hashlib.sha256(blob).hexdigest()
    target = cache/(digest+'.bin')
    if not target.is_file() or target.stat().st_size!=len(blob) or target.read_bytes()!=blob:
        with tempfile.TemporaryDirectory(dir=cache) as tmp:
            temp = Path(tmp)/'pack'
            temp.write_bytes(blob)
            temp.replace(target)
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        marker = Path(tmp)/'current'
        marker.write_bytes((key.hexdigest()+':'+digest).encode())
        marker.replace(index)
    return checked(progress, blob, reference, with_names,root)


def validate_gameplay(blob):
    # Only skill rows can carry numeric action/effect (!) and companion (^) data.
    core, sep, skills = blob.partition(b'~')
    require(len(blob)<=PACK_LIMIT and
            re.fullmatch(rb'1\|[a-z0-9_,.;-]*(?:\|[a-z0-9_,.;]+(?:\|[0-9,;]+)?)?', core) and
            (not sep or all(re.fullmatch(rb'c,[a-zA-Z0-9_,.]+',row) if row.startswith(b'c,') else re.fullmatch(rb'[a-z0-9_,.]+(?:![0-9,]+(?:\^[0-9,]+)?)?(?:@[0-9,]+)?(?::[0-9,]+)?', row)
                            for row in skills.split(b';'))), 'Invalid gameplay cache')


def checked(progress, blob, reference, with_names,root=None):
    # Cache integrity covers the complete artifact. Save identity covers only gameplay.
    blob,names=split_names(blob)
    digest=hashlib.sha256(blob).hexdigest()
    if reference and digest != reference:
        progress = progress.parent/'Modified'/digest/progress.name
    if (progress/'current').exists():
        version = (progress/'current').read_text().strip()
        require(re.fullmatch('[0-9]{19}', version), 'Invalid Reborn save pointer')
        validate(progress/version, digest,content_root=root)
    validate_gameplay(blob)
    result=digest, blob.decode('ascii')
    return (*result,names) if with_names else result


def validate(directory, digest, *, content_root=None):
    path = directory/'content.json'
    if not digest and not path.exists():
        return
    require(digest and path.is_file() and path.stat().st_size<=256, 'Missing Reborn gameplay data')
    payload = json.loads(path.read_bytes(), object_pairs_hook=unique)
    require(type(payload) is dict and number(payload.get('schema'),1,1)
            and isinstance(payload.get('gameplay'),str) and payload==extension(payload['gameplay']),
            'Invalid Reborn gameplay data.')
    previous=payload['gameplay']
    if previous==digest:
        return
    mismatch='Different Reborn gameplay data. Restore the matching content packs before playing.'
    require(directory.parent.parent.parent.name.casefold()!='modified',mismatch)
    # Preserve upgrades for the two releases predating the history file.
    weapons = 'd675daba0a4bebcf35cbc047a9aea417cdcf755ca475fa97a1b80ea4ccd011a7'
    merchants = '64013d484d1dfa2dbfc4650427ed7e7e6e771ae5e6c12190773e71b2861b4d8e'
    if digest in (weapons, merchants) and previous==hashlib.sha256(b'1|').hexdigest():
        return
    if digest==merchants and previous==weapons:
        return
    if RELEASE_HASH is not None:
        require(digest==RELEASE_HASH and previous in SAVE_UPGRADES,mismatch)
        return
    root=content_root or Path(__file__).resolve().parents[2]/'Content'
    official=compile_packs(inputs(root,'rta',bundled=True))
    require(gameplay_hash(official)==digest,mismatch)
    if previous in compatible_releases(root,official):
        return
    cached=directory.parent.parent/'ContentCache'/('official-'+previous+'.bin')
    require(cached.is_file() and cached.stat().st_size<=PACK_LIMIT,mismatch)
    old=cached.read_bytes()
    require(hashlib.sha256(old).hexdigest()==previous and
            compatible_items(saved_items(old.decode("ascii")),saved_items(split_names(official)[0].decode("ascii"))),mismatch)


def extension(digest):
    require(re.fullmatch('[0-9a-f]{64}', digest), 'Invalid gameplay fingerprint')
    return {'schema':1, 'gameplay':digest}


if __name__ == '__main__':
    try:
        if len(sys.argv) in (3,4) and sys.argv[1]=='--repair':
            print(repair(Path(sys.argv[2]), sys.argv[3] if len(sys.argv)==4 else None))
        elif len(sys.argv)==4 and sys.argv[1]=='--record-release':
            record_release(Path(sys.argv[2]),sys.argv[3])
        elif len(sys.argv)==3 and sys.argv[1]=='--fingerprint':
            print(distribution(Path(sys.argv[2]))[0])
        else:
            result=launch(Path(sys.argv[1]),sys.argv[2],Path(sys.argv[3]),Path(sys.argv[4]),
                          sys.argv[5] if len(sys.argv)>5 else None,with_names=True)
            print(*result if result[3] else result[:3])
    except (ValueError, OSError) as exc:
        sys.exit(str(exc))
