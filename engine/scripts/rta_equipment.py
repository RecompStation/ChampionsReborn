"""Verified RTA equipment, bind-space sockets and body visibility shared by gameplay and editor."""
import hashlib
import json
import re
import struct
import rta_assets as assets
import rta_content as content
from rta_motion import MODELS, transfer

ENGINE=assets.ENGINE
PREFIXES = 'bm bf wem wef hem hef em ef dem def vm im'.split()
RACES = ('Barbarian', 'Wood Elf', 'High Elf', 'Erudite', 'Dark Elf', 'Vah Shir', 'Iksar')
APPEARANCES = dict(zip(PREFIXES, MODELS))
FAMILIES = (('cloth1','leth'),('cloth2','chain'),('cloth3','plate'),('cloth4','champ'))


def item_art(payload,bindings):
    # Collection::identify compares two effect records for original weapons
    # and four for advanced gear. A shared base alone never identifies a skin.
    result={}
    if not bindings:return result
    for key,identity in content.saved_items(payload).items():
        if key not in bindings or identity[0] not in ("weapon","advanced"):continue
        kind,base,*values=identity
        if kind=="weapon":
            damage,element,lo,hi=values
            effects=struct.pack("<8H",35,damage,0,0x5242,element,lo,hi,0)
        else:
            words=[0]*16
            words[2:4]=values[0],0x5243
            for i in range(4):words[i*4:i*4+2]=values[1+i*2:3+i*2]
            if values[9]:
                slot=next(i for i in (4,8,12) if words[i]==65535)
                words[slot:slot+3]=values[9:12]
            effects=struct.pack("<16H",*words)
        result[base,effects]=bindings[key]
    return result


def appearance(prefix):
    i = PREFIXES.index(prefix)
    return RACES[i//2 if i < 10 else i-5] + ((' · Male', ' · Female')[i%2] if i < 10 else '')


def catalogue(iso, tables=None):
    profiles = json.loads((ENGINE/'profiles.json').read_bytes())
    profile = next((p for p in profiles if p['size'] == iso.stat().st_size), None)
    if not profile:
        raise ValueError('Select a supported US 2.00 or EU 1.01 ISO.')
    return read_catalogue(profile, tables=tables)


def read_catalogue(profile, properties=None, tables=None):
    # Read the verified catalogue matching the selected edition, never execute disc code.
    game = profile['game']
    boot = ENGINE/'games'/game/'disc'/profile['boot']
    if not boot.is_file():
        raise ValueError('Build this edition once in the launcher before previewing items.')
    image = boot.read_bytes()
    if hashlib.sha256(image).hexdigest() != profile['elfSha256'].lower():
        raise ValueError('The local item catalogue does not match this edition. Rebuild the ISO runner.')
    table = {'rta': 0x3f7650, 'rta-eu-101': 0x3f8f50}[game]
    header, = struct.unpack_from('<I', image, 28)
    count, = struct.unpack_from('<H', image, 44)
    segments = [struct.unpack_from('<5I', image, header+i*32) for i in range(count)]

    def at(address):
        return next(off+address-start for kind, off, start, _, size in segments
                    if kind == 1 and start <= address < start+size)

    def name(address):
        if not address:
            return ''
        start = at(address)
        return image[start:image.index(0,start,start+64)].decode('ascii').lower()

    if properties is not None:
        # The bonus table is keyed by name, in a different order from the item rows.
        bonuses = {}
        start = at({'rta':0x4f42a8,'rta-eu-101':0x4f5ba8}[game])
        for n in range(123):
            item, weapon, armor = struct.unpack_from('<III',image,start+12*n)
            bonuses[name(item)] = dict(weapon=name(weapon),armor=name(armor))
    if tables is not None:
        tables["game"]=game
        pal = game == "rta-eu-101"
        xp = at(0x41b558 + (6400 if pal else 0))
        tables["xp"] = struct.unpack_from("<80I", image, xp)
        if tables["xp"][:3] != (0,1100,3200) or any(a>=b for a,b in zip(tables["xp"],tables["xp"][1:])):
            raise ValueError("Invalid experience table")
        tables["stats"] = [struct.unpack_from("<I4x9H",image,at(table+64*i)+4) for i in range(len(content.BASES))]
    result, stances = {}, {}
    for i, key in enumerate(content.BASES):
        if key is None:
            continue
        item, mesh = struct.unpack_from('<I44xI', image, at(table+64*i))
        if key != name(item):
            raise ValueError('Unexpected item catalogue row for '+key)
        result[key] = name(mesh)
        if properties is not None and content.family(i)=='enhancement':
            level,weight,value = struct.unpack_from('<If8xI',image,at(table+64*i)+4)
            details = dict(model=result[key],level=level,weight=weight,value=value)
            if i<509:
                details.update(bonuses[key])
            else:
                details['carried'] = ('Strength','Intelligence','Dexterity','Stamina')[(i-509)//5]
            properties[key] = details
        if not mesh and content.family(i) in ('ammunition','throwable potion'):
            # These use the catalogue's pickup model rather than a numbered mesh.
            models={'rta':0x3e9ce0,'rta-eu-101':0x3eb5e0}[game]
            index,=struct.unpack_from('<H',image,at(table+64*i)+52)
            model,=struct.unpack_from('<I',image,at(models+16*index))
            result[key]=name(model).removesuffix('.vif')
        stances[key] = image[at(table+64*i)+30]
    if tables is not None:
        # Named items have independent damage/armor values but reuse ordinary
        # meshes. Never replace their saved definition with the display base.
        by_mesh={mesh:content.BASES.index(key) for key,mesh in result.items() if mesh}
        named={}
        for index in range(-836,-1):
            row=at(table+64*index)
            mesh=name(struct.unpack_from("<I",image,row+48)[0])
            if mesh in by_mesh:
                named[index]=(by_mesh[mesh],struct.unpack_from("<I4x9H",image,row+4))
        tables["named"]=named
    return profile['label'], result, stances


def directory(disc, cache):
    return assets.equipment_directory(disc,"bg/data/"+cache)


def skill_text(disc):
    import re
    data=disc.read(*disc.files['bg/data/gtext.lmp'])
    # Keys are padded ASCII. Each English value starts on a UTF-16 boundary.
    values={}
    for m in re.finditer(rb'(?<=\0)([a-zA-Z0-9_]+)\0{1,2}(?=[^\0]\0)',data):
        a=m.end()
        if not a%2:
            values[m[1].decode().lower()]=data[a:a+2000].decode('utf-16le','ignore').split('\0')[0]
    return values


def spell_columns(game):
    # The regional build records spell parameters after the native tables are initialized.
    table={"rta":0x41b170,"rta-eu-101":0x41ca70}[game]
    result={}
    path=ENGINE/"games"/game/"explore_ram.bin"
    if not path.is_file():return result
    with path.open("rb") as source:
        for i in sorted(set(content.NATIVE_SKILLS)|content.FIXED_SKILLS):
            source.seek(table+4*i)
            at=struct.unpack("<I",source.read(4))[0]
            if not 0x600000<=at<0x800000:continue
            source.seek(at+14)
            data=source.read(42)
            result[str(i)]=[dict(index=k,base=struct.unpack_from("<h",data,10+2*k)[0],
                growth100=round(struct.unpack_from("<f",data,22+4*k)[0]*100))
                for k in range(5) if struct.unpack_from("<h",data,2*k)[0]]
    return result


class Library:
    def __init__(self,iso):
        self.tables={}
        self.edition,self.meshes,self.stances = catalogue(iso,self.tables)
        self.disc = assets.Disc(iso)
        self.equipment = directory(self.disc,'eqcache')
        self.objects = directory(self.disc,'wcache')

    def choices(self,base):
        if base not in self.meshes:
            raise ValueError('Choose a known base item.')
        mesh = self.meshes[base]
        family = content.family(content.BASES.index(base))
        if family=='enhancement':
            return {'object':(mesh,[65535])}
        if family=='armor':
            stem, number = re.fullmatch(r'(.+?)(\d+)',mesh).groups()
            options = {}
            # Keep exact matches first. The other family is a comparison
            # at the same slot and tier, not an assertion of equip legality.
            pair=next(pair for pair in FAMILIES if stem.startswith(pair))
            source=next(name for name in pair if stem.startswith(name))
            for prefix in sorted(PREFIXES,key=lambda p: pair[int(p not in ('em','ef'))]!=source):
                target=pair[int(prefix not in ('em','ef'))]
                key = prefix+'_'+target+stem[len(source):]
                choices = sorted(v for v in self.equipment.get(key,{}) if v//10==int(number))
                if choices:
                    options[prefix] = (key,choices)
            return options
        if not mesh:
            if family=='jewelry':
                mesh=base
            elif base=='recallpotion':
                mesh='recallscroll'
            elif family=='consumable':
                mesh='potionmana' if 'rejuv' in base else 'potion'
        key, suffix = re.fullmatch(r'(.+?)(\d*)',mesh).groups()
        available = sorted(self.objects.get(key,{}))
        if available==[65535] or not suffix:
            choices=available
        elif family=='shield':
            choices=[v for v in available if v==int(suffix)]
        else:
            choices=[v for v in available if str(v).startswith(suffix)]
        prefixes=PREFIXES if family in ('weapon','shield','throwing weapon','throwable potion') else ['object']
        return {prefix:(key,choices) for prefix in prefixes} if choices else {}

    def idle(self,prefix,stance):
        def read(code,name):
            entries=self.disc.entries(APPEARANCES[code]+'.lmp')
            key=name+'_idlea.anm'
            return self.disc.read(*entries[key]) if key in entries else None
        native=read(prefix,stance)
        if native:
            return native
        # Same missing stance transfer as the sandbox weapon loader.
        donor='bf' if prefix.endswith('f') else 'bm'
        return transfer(PREFIXES.index(donor),read(donor,stance),
                        PREFIXES.index(prefix),read(prefix,'ohw'))

    def grip(self,body,prefix,slot):
        def socket(model,index):
            return struct.unpack_from('<I12f',model,model[34]*16+index*52)
        grip=socket(body,slot)
        if any(body[body[34]*16+slot*52:body[34]*16+(slot+1)*52]):
            return grip
        if slot not in (3,4,5,6):
            raise ValueError('Missing attachment point for '+prefix)
        # Match sandbox_motion::missingGrip in both live draw paths.
        hand=socket(body,1 if slot==5 else 0)
        donor='bf' if prefix.endswith('f') else 'bm'
        ref=socket(self.disc.pair('select.lmp/'+donor+'_bodyv1')[0],slot)
        if slot==4:return ref
        return (hand[0],*ref[1:10],*hand[10:])

def attach(strip,grip):
    # Apply the socket in bind space before the renderer skins the hand.
    joint,*m=grip
    def transform(v,point):
        x,y,z=v
        return [x*m[j]+y*m[3+j]+z*m[6+j]+point*m[9+j] for j in range(3)]
    strip['positions']=[transform(v,1) for v in strip['positions']]
    strip['normals']=[transform(v,0) for v in strip['normals']]
    strip['skin']=[[(joint,1.0)]]*len(strip['positions'])


def visible(model,mask):
    # Same section bits as the native character viewer in rta_scene.hpp.
    count=model[18]
    if not 1<=count<=32:
        raise ValueError('Unsupported body section count')
    offsets=struct.unpack_from(f'<{count+1}I',model,40)
    for i,(start,end) in enumerate(zip(offsets,offsets[1:])):
        if start!=end and not mask & (1<<i):
            yield from assets.packets(model,start,end)
