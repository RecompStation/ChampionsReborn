"""Read one editor item from the selected local disc, without starting a game."""
from pathlib import Path
import hashlib
import io
import json
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / 'engine'
sys.path.insert(0, str(ENGINE/'scripts'))
import rta_assets as assets
import rta_content as content
from rta_motion import MODELS, WEAPONS, transfer

PREFIXES = 'bm bf wem wef hem hef em ef dem def vm im'.split()
RACES = ('Barbarian', 'Wood Elf', 'High Elf', 'Erudite', 'Dark Elf', 'Vah Shir', 'Iksar')
APPEARANCES = dict(zip(PREFIXES, MODELS))
FAMILIES = (('cloth1','leth'),('cloth2','chain'),('cloth3','plate'),('cloth4','champ'))


def appearance(prefix):
    i = PREFIXES.index(prefix)
    return RACES[i//2 if i < 10 else i-5] + ((' · Male', ' · Female')[i%2] if i < 10 else '')


def catalogue(iso):
    profiles = json.loads((ENGINE/'profiles.json').read_bytes())
    profile = next((p for p in profiles if p['size'] == iso.stat().st_size), None)
    if not profile:
        raise ValueError('Select a supported US 2.00 or EU 1.01 ISO.')
    return read_catalogue(profile)


def read_catalogue(profile, properties=None):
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
    return profile['label'], result, stances


def directory(disc, cache):
    # The editor needs offsets only. Reading texture signatures for every record
    # would require thousands of seeks per change of appearance.
    prefix = 'bg/data/'+cache
    header = disc.read(*disc.files[prefix+'.hdr'])
    base, limit = disc.files[prefix+'.dat']
    count, = struct.unpack_from('<I',header)
    result = {}
    if count > (len(header)-4)//12:
        raise ValueError('Invalid equipment index')
    for i in range(count):
        off, key, num = struct.unpack_from('<III', header, 4+i*12)
        family = header[key:header.index(0,key,key+256)].decode('ascii').lower()
        if num%2 or off+8*num > len(header):
            raise ValueError('Invalid equipment group')
        variants = result.setdefault(family,{})
        for j in range(0,num,2):
            variant,n,t,other,m,v = struct.unpack_from('<HHIHHI',header,off+8*j)
            if variant!=other or not n or not m or t+n!=v or (v+m)*2048>limit:
                raise ValueError('Invalid equipment extent')
            variants[variant] = ((base+v*2048,m*2048),(base+t*2048,n*2048))
    return result


class Library:
    def __init__(self,iso):
        self.edition,self.meshes,self.stances = catalogue(iso)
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
        if grip[0]:
            return grip
        if slot not in (5,6):
            raise ValueError('Missing attachment point for '+prefix)
        # Missing bow or polearm socket. Retain the wearer's own hand
        # joint and translation, borrowing only the Barbarian rotation.
        hand=socket(body,1 if slot==5 else 0)
        donor='bf' if prefix.endswith('f') else 'bm'
        ref=socket(self.disc.pair('select.lmp/'+donor+'_bodyv1')[0],slot)
        return (hand[0],*ref[1:10],*hand[10:])

    def scene(self,base,prefix='',variant=0,worn=True):
        action=None
        if base.startswith(('pet:','gallery:')):
            if base.startswith('gallery:'):
                if str(ROOT/"ContentEditor") not in sys.path:sys.path.insert(0,str(ROOT/"ContentEditor"))
                from compiler import CREATURE_PREVIEWS
                archive=model=animations=base[8:]
                if archive not in CREATURE_PREVIEWS:raise ValueError('Unknown creature preview')
                idle=next(n for n in self.disc.entries(archive+'.lmp') if n.startswith('idle') and n.endswith('.anm'))
            else:
                archive,model,animations,idle={
                    'pet:11':('skelnorm','skeleton','skelcom','1_idlea.anm'),
                    'pet:90':('gooddog','gooddog','gooddog','idle1.anm')
                }[base]
            mesh,tex=self.disc.pair(archive+'.lmp/'+model)
            clip=self.disc.read(*self.disc.entries(animations+'.lmp')[idle])
            out=io.BytesIO()
            out.write(b'CAR1')
            assets.blob(out,clip)
            assets.put(out,1)
            assets.blob(out,tex)
            assets.put(out,1,0)
            for strip in assets.model(mesh):
                assets.write_strip(out,strip,1)
            assets.put(out,0)
            return dict(edition=self.edition,key=model,variant=0,variants=[0],prefix='object',
                        appearances={},equivalent=False,armor=False,enhancement=False,generic=False),out.getvalue()
        if base.startswith('skill:'):
            action={'attack':'atakseq1','block':'block','evade':'evade','slam':'slam','cast':'cast','default':'cast'}[base[6:]]
            base='cloth1armor1'
            worn=True
        options=self.choices(base)
        if not options:
            raise ValueError('No matching model on this disc for '+base+'.')
        if prefix not in options:
            prefix=next(iter(options))
        key,variants=options[prefix]
        variant=variant if variant in variants else variants[0]
        armor=content.family(content.BASES.index(base))=='armor'
        equivalent=armor and not self.meshes[base].startswith(key.split('_',1)[1])
        cache=self.equipment if armor else self.objects
        enhancement=content.family(content.BASES.index(base))=='enhancement'
        if enhancement:
            mesh,texture=self.disc.pair('equipmnt.lmp/'+key)
        else:
            mesh,texture=(self.disc.read(*extent) for extent in cache[key][variant])
        parts=[(mesh,texture,0)]
        clip=b''
        grip=None
        if armor or (prefix!='object' and worn):
            stance=self.stances[base]
            handheld=content.family(content.BASES.index(base)) in ('throwing weapon','throwable potion')
            pose='nw' if armor else 'ohw' if handheld else ('l' if stance==6 else WEAPONS.get(stance,'ohw'))
            clip=self.idle(prefix,pose)
            if action:
                import rta_motion
                def motion(code):
                    entries=self.disc.entries(APPEARANCES[code]+'.lmp')
                    extent=entries.get('ohw_'+action+'.anm')
                    return self.disc.read(*extent) if extent else None
                source=motion(prefix)
                if source and rta_motion.decode(source)[1]:
                    clip=source
                else:
                    donor=('de' if action=='cast' else 'b')+('f' if prefix.endswith('f') else 'm')
                    clip=transfer(PREFIXES.index(donor),motion(donor),PREFIXES.index(prefix),self.idle(prefix,'ohw'))
            if worn:
                body=self.disc.pair('select.lmp/'+prefix+'_bodyv1')
                if not armor:
                    grip=self.grip(body[0],prefix,mesh[19])
                if ('helmet' not in key or base.startswith('circlet') or
                        prefix=='im' or key=='ef_cloth1helmet') and key not in ('ef_cloth3body','def_chainbody'):
                    hair=self.disc.pair('select.lmp/'+prefix+'_hair1a')
                    parts.append((*hair,0))
                hidden=0
                for model,_,_ in parts[0 if armor else 1:]:
                    hidden |= struct.unpack_from('<I',model)[0]
                parts.append((*body,hidden))
        out=io.BytesIO()
        out.write(b'CAR1')
        assets.blob(out,clip)
        assets.put(out,len(parts))
        for _,tex,_ in parts:
            assets.blob(out,tex)
            assets.put(out,1,0)
        for i,(model,_,mask) in enumerate(parts,1):
            strips=visible(model,mask) if mask else assets.model(model)
            for strip in strips:
                if i==1 and grip:
                    attach(strip,grip)
                assets.write_strip(out,strip,i)
        assets.put(out,0)
        info=dict(edition=self.edition,key=key,variant=variant,variants=variants,prefix=prefix,
                  appearances={p:appearance(p) for p in options if p!='object'},
                  equivalent=equivalent,armor=armor,enhancement=enhancement,
                  generic=not self.meshes[base] or variant==65535)
        return info,out.getvalue()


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


if __name__=='__main__':
    try:
        _,path,item,race,style,mode=sys.argv
        lib=Library(Path(path))
        try:
            metadata,data=lib.scene(item,race,int(style),mode=='worn')
        finally:
            lib.disc.file.close()
        sys.stdout.buffer.write(json.dumps(metadata).encode('ascii')+b'\n'+data)
    except Exception as exc:
        raise SystemExit(str(exc) or 'Cannot read this model.') from None
