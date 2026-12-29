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
import rta_pack_art as art
import rta_content as content
from rta_motion import MODELS, WEAPONS, transfer

from rta_equipment import (Library as Equipment, PREFIXES, RACES, APPEARANCES, FAMILIES,
                           appearance, catalogue, read_catalogue, directory, attach, visible)


class Library(Equipment):
    def scene(self,base,prefix='',variant=0,worn=True,overrides=None):
        action=None
        if base.startswith('character:'):
            prefix=base.partition(':')[2]
            if prefix not in PREFIXES:
                raise ValueError('Unknown character')
            parts=[self.disc.pair('select.lmp/'+prefix+suffix) for suffix in ('_bodyv1','_hair1a')]
            out=io.BytesIO()
            out.write(b'CAR1')
            assets.blob(out,self.idle(prefix,'nw'))
            assets.put(out,len(parts))
            for _,texture in parts:
                assets.blob(out,texture)
                assets.put(out,1,0)
            for index,(model,_) in enumerate(parts,1):
                for strip in assets.model(model):
                    assets.write_strip(out,strip,index)
            assets.put(out,0)
            return dict(edition=self.edition,key=appearance(prefix),variant=0,variants=[0],prefix=prefix,
                        appearances={},equivalent=False,armor=False,enhancement=False,generic=False),out.getvalue()
        if base.startswith('pet:'):
            if 101<=int(base[4:])<=136:
                if str(ROOT/"ContentEditor") not in sys.path:sys.path.insert(0,str(ROOT/"ContentEditor"))
                from compiler import CREATURE_PREVIEWS
                archive=model=animations=CREATURE_PREVIEWS[int(base[4:])-101]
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
            pet_mesh,image,w,h=custom(overrides,'object',tex)
            assets.blob(out,image)
            assets.put(out,1,0)
            for strip in replacement(pet_mesh,w,h) if pet_mesh else assets.model(mesh):
                if not pet_mesh and image is not tex:
                    tw,th=struct.unpack_from('<HH',tex)
                    strip['uv']=[(u*w/tw,v*h/th) for u,v in strip['uv']]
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
        replacement_mesh,image,w,h=custom(overrides,prefix,parts[0][1])
        for j,(_,tex,_) in enumerate(parts):
            assets.blob(out,image if not j else tex)
            assets.put(out,1,0)
        for i,(model,_,mask) in enumerate(parts,1):
            strips=visible(model,mask) if mask else assets.model(model)
            if i==1 and replacement_mesh:
                strips=replacement(replacement_mesh,w,h)
            for strip in strips:
                if i==1 and not replacement_mesh and image is not parts[0][1]:
                    tw,th=struct.unpack_from('<HH',parts[0][1])
                    strip['uv']=[(u*w/tw,v*h/th) for u,v in strip['uv']]
                if i==1 and grip:
                    attach(strip,grip)
                assets.write_strip(out,strip,i)
        assets.put(out,0)
        info=dict(edition=self.edition,key=key,variant=variant,variants=variants,prefix=prefix,
                  appearances={p:appearance(p) for p in options if p!='object'},
                  equivalent=equivalent,armor=armor,enhancement=enhancement,
                  generic=not self.meshes[base] or variant==65535)
        return info,out.getvalue()


def custom(overrides,prefix,tex):
    def get(slot):
        if not overrides:return None
        req=overrides.get(slot+str(PREFIXES.index(prefix))) if prefix in PREFIXES else None
        req=req or overrides.get(slot)
        if req:
            a=req['asset']
            return art.cook(a,art.source(Path(req['folder']),a))
    mesh=get('model') or get('companion')
    image=get('texture')
    return art.material(mesh,image,tex)


replacement=art.replacement


def thumbnails(path):
    """Reuse one local disc reader while a gallery is visible. Return BGRA previews only."""
    import subprocess
    renderer=ROOT/'ContentEditor/out/RebornPreview.exe'
    if not renderer.is_file():
        renderer=ROOT/'RebornPreview.exe'
    lib=Library(path)
    try:
        for request in sys.stdin.buffer:
            try:
                item,source=json.loads(request)
                overrides=json.loads(Path(source).read_bytes()) if source else None
                info,data=lib.scene(item,'',0,False,overrides)
                yaw=-.87 if 'shield' in item or item=='deathbow' else .35
                pitch=1.3 if info['enhancement'] else .12
                packet=struct.pack('<I',len(data))+data+struct.pack('<fff',yaw,pitch,1)
                frame=subprocess.run([renderer],input=packet,capture_output=True,timeout=8,
                                     creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0)).stdout
                if len(frame)!=640*640*4:
                    raise ValueError('No thumbnail')
                # Keep both the pipe and the editor cache bounded, even for large packs.
                pixels=bytearray(160*160*4)
                for y in range(160):
                    for c in range(4):
                        start=y*4*2560
                        pixels[y*640+c:(y+1)*640:4]=frame[start+c:start+2560:16]
            except (ValueError,KeyError,IndexError,OSError,struct.error,subprocess.TimeoutExpired):
                pixels=b''
            sys.stdout.buffer.write(struct.pack('<I',len(pixels))+pixels)
            sys.stdout.buffer.flush()
    finally:
        lib.disc.file.close()


if __name__=='__main__':
    try:
        if len(sys.argv)==3 and sys.argv[1]=='--thumbnails':
            thumbnails(Path(sys.argv[2]))
            raise SystemExit(0)
        _,path,item,race,style,mode,*extra=sys.argv
        overrides=json.loads(Path(extra[0]).read_bytes()) if extra and extra[0] else None
        lib=Library(Path(path))
        try:
            metadata,data=lib.scene(item,race,int(style),mode=='worn',overrides)
        finally:
            lib.disc.file.close()
        sys.stdout.buffer.write(json.dumps(metadata).encode('ascii')+b'\n'+data)
    except Exception as exc:
        raise SystemExit(str(exc) or 'Cannot read this model.') from None
