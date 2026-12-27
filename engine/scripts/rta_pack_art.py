"""Portable visual assets. Sources stay in packs, the runtime gets only typed records."""
import base64, hashlib, io, json, math, re, struct, wave, zlib
from pathlib import Path

LIMIT = 64 << 20
KINDS = 'icon texture portrait weapon shield armor creature particle sound animation'.split()
SLOTS = dict(icon='icon', portrait='portrait', texture='texture', model='weapon shield armor',
             companion='creature', cast='particle', impact='particle', sound='sound', animation='animation')
for phase in ('travel','end','arrival','departure'):
    SLOTS[phase]='particle'
for phase in ('impactSound','endSound','arrivalSound','departureSound'):
    SLOTS[phase]='sound'
for i in range(12):
    SLOTS['model'+str(i)] = SLOTS['model']
    SLOTS['texture'+str(i)] = 'texture'

def check(ok, why):
    if not ok:
        raise ValueError(why)

def num(x, low=-10000, high=10000):
    check(type(x) in (int,float) and low <= x <= high, f'Expected number {low} to {high}')
    return x

def color(s):
    check(re.fullmatch('#[0-9a-fA-F]{6}',s), 'Use #RRGGBB for colours')
    return bytes.fromhex(s[1:])

def png(raw):
    w=h=t=0
    check(raw[:8]==b'\x89PNG\r\n\x1a\n','Expected a PNG')
    pos=8
    data=bytearray()
    while pos+12<=len(raw):
        n,tag=struct.unpack_from('>I4s',raw,pos)
        block=raw[pos+8:pos+8+n]
        check(zlib.crc32(tag+block)==struct.unpack_from('>I',raw,pos+8+n)[0],'Bad PNG checksum')
        pos+=12+n
        if tag==b'IHDR':
            w,h,b,t,c,f,i=struct.unpack('>IIBBBBB',block)
            check(0<w<=2048 and 0<h<=2048 and b==8 and t in (2,6) and not(c or f or i),'Use non-interlaced 8-bit RGB/RGBA PNG up to 2048 square')
        elif tag==b'IDAT': data.extend(block)
        elif tag==b'IEND': break
    check(w and h,'Missing PNG dimensions')
    stride=4 if t==6 else 3
    row=w*stride
    dec=zlib.decompressobj()
    pixels=bytearray(dec.decompress(data,(row+1)*h+1))
    check(dec.eof and len(pixels)==(row+1)*h,'Invalid PNG size')
    out=bytearray(b'\xff'*(w*h*4))
    for y in range(h):
        start=y*(row+1)+1
        mode=pixels[start-1]
        check(mode<=4,'Invalid PNG filter')
        if mode:
            for j in range(start,start+row):
                a=pixels[j-stride] if j>=start+stride else 0
                b=pixels[j-row-1] if y else 0
                d=pixels[j-stride-row-1] if y and j>=start+stride else 0
                if mode==4:
                    x,y1,z=abs(b-d),abs(a-d),abs(a+b-d-d)
                    v=a if x<=y1 and x<=z else b if y1<=z else d
                else: v=(0,a,b,(a+b)//2)[mode]
                pixels[j]=(pixels[j]+v)&255
        for k in range(stride):
            out[y*w*4+k:(y+1)*w*4:4]=pixels[start+k:start+row:stride]
    return struct.pack('<II',w,h)+out

def packed_normal(n,matrix=None):
    # Inverse transpose of the bind transform's linear part. Ignore translation.
    if matrix is not None:
        a,b,c=(matrix[i:i+3] for i in (0,4,8))
        def cross(x,y):
            return tuple(x[(k+1)%3]*y[(k+2)%3]-x[(k+2)%3]*y[(k+1)%3] for k in range(3))
        cols=cross(b,c),cross(c,a),cross(a,b)
        det=sum(x*y for x,y in zip(a,cols[0]))
        check(math.isfinite(det) and det!=0,'Singular normal transform')
        n=tuple(sum(n[i]*cols[i][k] for i in range(3))/det for k in range(3))
    length=math.hypot(*n)
    check(math.isfinite(length) and length>0,'Invalid vertex normal')
    return tuple(round(127*x/length) for x in n)

def glb(raw,anim):
    magic,v,n,m,tag=struct.unpack_from('<4sIII4s',raw)
    check(magic==b'glTF' and tag==b'JSON' and v==2 and n==len(raw),'Use binary glTF 2.0')
    obj=json.loads(raw[20:20+m])
    check(obj.get('asset',{}).get('version')=='2.0' and not obj.get('extensionsRequired'),'Export uncompressed glTF 2.0 without required extensions')
    size,tag=struct.unpack_from('<I4s',raw,20+m)
    data=memoryview(raw)[28+m:]
    check(tag==b'BIN\0' and size==len(data) and len(obj['buffers'])==1 and 'uri' not in obj['buffers'][0],'Embed one buffer')
    def read(i,t,allowed=(5126,)):
        check(type(i)==int and i>=0,'Invalid accessor index')
        a=obj['accessors'][i]
        check(type(a.get('bufferView'))==int and a['bufferView']>=0,'Invalid buffer view')
        view=obj['bufferViews'][a['bufferView']]
        typ=a['componentType']
        check(typ in allowed and a['type']==t and view.get('buffer',0)==0 and 'sparse' not in a,'Unsupported GLB accessor '+t)
        fmt=struct.Struct('<'+{5126:'f',5125:'I',5123:'H',5121:'B'}[typ]*{'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}[t])
        step=view.get('byteStride',fmt.size)
        start=a.get('byteOffset',0)
        base=view.get('byteOffset',0)
        check(0<a['count']<=65535 and step>=fmt.size and min(start,base)>=0 and start+step*(a['count']-1)+fmt.size<=view['byteLength']<=size-base,'Invalid GLB bounds')
        return [fmt.unpack_from(data,base+start+j*step) for j in range(a['count'])]
    result=bytearray()
    if anim:
        clip=obj['animations'][0]
        check(0<len(clip['channels'])<=256,'Too many animation tracks')
        seen=set()
        for ch in clip['channels']:
            target=ch['target']
            match=re.fullmatch(r'(?:bone|joint)_?(\d+)',obj['nodes'][target['node']].get('name',''),re.I)
            check(match and int(match[1])<64,'Name animated nodes bone_0 through bone_63')
            sampler=clip['samplers'][ch['sampler']]
            check(sampler.get('interpolation','LINEAR')=='LINEAR','Use linear keyframes')
            times=read(sampler['input'],'SCALAR')
            rot=['translation','rotation'].index(target['path'])
            track=(int(match[1]),rot)
            check(track not in seen,'Duplicate bone animation channel')
            seen.add(track)
            values=read(sampler['output'],'VEC4' if rot else 'VEC3')
            check(len(times)==len(values) and len(result)+len(times)*28<=28*8192,'Invalid animation length')
            prev=-1
            for (time,),val in zip(times,values):
                check(prev<time<=60 and time>=0,'Use ordered times up to 60s')
                if rot:check(sum(v*v for v in val)>1e-8,'Invalid rotation quaternion')
                prev=time
                result+=struct.pack('<IIf4f',int(match[1]),rot,time,*map(num,val),*(() if rot else (0,)))
        return result
    check(len(obj['meshes'])==1,'Join geometry into one mesh and apply transforms before export')
    primitives=obj['meshes'][0]['primitives']
    check(len(primitives)<=64,'Use at most 64 mesh primitives')
    for p in primitives:
        check(p.get('mode',4)==4,'Triangulate the mesh')
        check(not p.get('targets'),'Apply morph targets before export')
        attrs=p['attributes']
        check(('JOINTS_0' in attrs)==('WEIGHTS_0' in attrs) and 'JOINTS_1' not in attrs and 'WEIGHTS_1' not in attrs,'Use one joint and weight set')
        pos=read(attrs['POSITION'],'VEC3')
        normals=read(attrs['NORMAL'],'VEC3') if 'NORMAL' in attrs else None
        check(normals is None or len(normals)==len(pos),'Normal and position counts differ')
        packed=[(0,0,0)]*len(pos)
        uv=read(attrs['TEXCOORD_0'],'VEC2') if 'TEXCOORD_0' in attrs else [(0,0)]*len(pos)
        check(len(uv)==len(pos),'UV and position counts differ')
        joints=[0]*len(pos)
        if 'JOINTS_0' in attrs:
            check(len(obj['skins'])==1,'Use one numbered skeleton')
            skin=obj['skins'][0]
            nodes=skin['joints']
            inverse=read(skin['inverseBindMatrices'],'MAT4') if 'inverseBindMatrices' in skin else None
            check(0<len(nodes)<=64 and (inverse is None or len(inverse)==len(nodes)),'Invalid skeleton or inverse bind count')
            weights=read(attrs['WEIGHTS_0'],'VEC4')
            identifiers=read(attrs['JOINTS_0'],'VEC4',(5121,5123))
            check(len(identifiers)==len(weights)==len(pos),'Inconsistent skin data')
            for j,ids in enumerate(identifiers):
                check(all(math.isfinite(w) and w>=0 for w in weights[j]) and max(weights[j])>0,'Invalid skin weights')
                ix=ids[max(range(4),key=weights[j].__getitem__)]
                check(ix<len(nodes),'Missing skin joint')
                node=nodes[ix]
                if inverse:
                    matrix=inverse[ix]
                    pos[j]=tuple(sum(matrix[4*k+l]*v for k,v in enumerate(pos[j]+(1,))) for l in range(3))
                    if normals:
                        packed[j]=packed_normal(normals[j],matrix)
                match=re.fullmatch(r'(?:bone|joint)_?(\d+)',obj['nodes'][node].get('name',''),re.I)
                check(match and int(match[1])<64,'Use numbered bone_N joints')
                joints[j]=int(match[1])
        if normals and ('JOINTS_0' not in attrs or not inverse):
            packed=list(map(packed_normal,normals))
        indices=read(p['indices'],'SCALAR',(5121,5123,5125)) if 'indices' in p else list(enumerate(pos))
        check(len(indices)%3==0 and len(result)+len(indices)*24<=24*49152,'Limit meshes to 16384 triangles')
        for ix in indices:
            j=ix[0]
            check(j<len(pos),'Triangle index outside vertex list')
            # Preserve the 24-byte stride. Legacy records have three zero bytes
            # above the joint index, an impossible encoded unit vector.
            result+=struct.pack('<5fB3b',*map(num,pos[j]+uv[j]),joints[j],*packed[j])
    check(result,'Empty geometry')
    return result

def cook(a,raw):
    kind=a['kind']
    check(kind in KINDS,'Unknown asset type')
    keys={'kind','file'}
    if kind=='particle':keys={'kind','emitters'}
    elif kind=='sound':keys.add('gain')
    elif kind=='animation':keys.add('event')
    else:
        keys.add('tint')
        if kind in ('weapon','armor','shield','creature'):keys.update(('scale','x','y','z','pitch','yaw','roll'))
    check(not set(a)-keys,'Unsupported asset property')
    code=KINDS.index(kind)
    tint=color(a.get('tint','#FFFFFF'))
    values=[num(a.get('scale',1),0.001,1000)]
    values.extend(num(a.get(k,0)) for k in ('x','y','z','pitch','yaw','roll'))
    values.extend([num(a.get('gain',1),0,2),num(a.get('event',0),0,60)])
    if code<=2:
        body=png(raw)
        if code==1:check(max(struct.unpack_from("<II",body))<=1024,"Model textures must be 1024 pixels or smaller")
    elif code<=6 or code==9:
        body=glb(raw,code==9)
        if code==9:check(body and values[-1]<=max(row[2] for row in struct.iter_unpack('<IIf4f',body)),'Event is outside animation duration')
    elif kind=='sound':
        with wave.open(io.BytesIO(raw)) as w:
            rate=w.getframerate()
            ch=w.getnchannels()
            check(w.getsampwidth()==2 and ch in (1,2) and 8000<=rate<=96000 and 0<w.getnframes()<=15*rate,'Use 16-bit PCM mono or stereo WAV up to 15 seconds')
            samples=w.readframes(w.getnframes())
            check(len(samples)==w.getnframes()*2*ch,'Truncated WAV')
            body=struct.pack('<II',rate,ch)+samples
    else:
        emitters=a['emitters']
        check(isinstance(emitters,list) and 1<=len(emitters)<=8,'Use 1 to 8 emitters')
        body=bytearray()
        for e in emitters:
            check(set(e)=={'color','count','size','life','speed','rise'},'Unexpected emitter fields')
            check(type(e["count"])==int,"Particle count must be an integer")
            body+=struct.pack('<3sxI4f',color(e['color']),int(num(e['count'],1,64)),
                num(e['size'],0.01,100),num(e['speed'],0,100),num(e['life'],0.05,10),num(e['rise'],-100,100))
    return struct.pack('<B3s9f',code,tint,*values)+body

def source(folder,a):
    if a['kind']=='particle':
        check('file' not in a,'Particles cannot reference files')
        return b''
    name=a['file']
    ext={'icon':'png','texture':'png','portrait':'png','sound':'wav'}.get(a['kind'],'glb')
    check(re.fullmatch(r'[a-f0-9]{64}\.'+ext,name),'Invalid asset filename')
    path=folder/'Assets'/name
    for p in (path.parent,path):
        check(not p.is_symlink() and not getattr(p.stat(),'st_file_attributes',0)&1024,'Asset links are unsupported')
    check(path.stat().st_size<=16<<20,'Source exceeds 16 MiB')
    raw=path.read_bytes()
    check(hashlib.sha256(raw).hexdigest()==name[:64],'Source changed. Reimport this file.')
    return raw

def bundle(root,sources,override=None):
    out=bytearray(b'RBA1')
    total=0
    records=0
    for name,data in sources:
        doc=json.loads(data)
        assets=doc.get('assets',{})
        bindings=doc.get('bindings',{})
        check(isinstance(assets,dict) and isinstance(bindings,dict),'Expected asset and binding objects')
        if not (assets or bindings):continue
        check(isinstance(assets,dict) and isinstance(bindings,dict) and len(assets)<=256,'Invalid asset library')
        folder=override or next(p for p in (root/name,root/'Official'/name,root/'Expansions'/name) if (p/'manifest.json').is_file())
        cache={}
        for key,a in assets.items():
            try:
                check(key.startswith(doc['id']+'.') and re.fullmatch('[a-z0-9_.]{1,95}',key),'Invalid asset ID')
                buf=cook(a,source(folder,a))
                total+=len(buf)
                check(total<=LIMIT,'Decoded assets exceed 64 MiB')
                cache[key]=buf
            except Exception as exc:
                raise ValueError(f'{key} - {exc}') from exc
        families={r['id']:r.get('type','weapon') for r in doc.get('definitions',[]) if 'id' in r}
        targets={r['id']:section for section in ('skills','classes','definitions') for r in doc.get(section,[]) if 'id' in r}
        targets.update(dict.fromkeys(doc.get("classOverrides",{}),"classes"))
        for target,links in sorted(bindings.items()):
            check(target in targets and isinstance(links,dict),f'Missing or invalid target {target}')
            for slot,key in sorted(links.items()):
                check(slot in SLOTS and key in cache and assets[key]['kind'] in SLOTS[slot].split(),f'{target} needs a compatible {slot} asset')
                allowed={'skills':tuple(k for k in SLOTS if k in ('icon','animation','companion','texture') or SLOTS[k] in ('particle','sound')),
                         'classes':('portrait',),'definitions':tuple(k for k in SLOTS if k.startswith(('texture','model')))}
                check(slot in allowed[targets[target]],f'Invalid slot {slot} on {target}')
                if targets[target]=='definitions':
                    family=families[target]
                    check(family in ('armor','weapon','shield'),f'{target} needs an equipment base')
                    check(slot in ('model','texture') or family=='armor','Race variants require armor')
                    if slot.startswith('model'):check(assets[key]['kind']==family,f'Expected a {family} model')
                label=(target+'/'+slot).encode('ascii')
                buf=cache[key]
                check(len(out)+len(buf)+len(label)+8<=LIMIT and len(label)<128,'Asset bindings exceed cache limit')
                records+=1
                check(records<=4096,'Too many asset bindings')
                out+=struct.pack('<II',len(label),len(buf))+label+buf
    return bytes(out)

def bindings(path):
    """Load the launcher's typed cache. Ignore non-model assets in this view."""
    if not path.is_file():return {}
    with path.open("rb") as stream:
        data=stream.read(LIMIT+1)
    check(len(data)<=LIMIT and data.startswith(b"RBA1"),"Invalid campaign art cache")
    pos=4
    result={}
    while pos<len(data):
        check(pos+8<=len(data),"Truncated asset header")
        n,size=struct.unpack_from("<II",data,pos)
        pos+=8
        check(0<n<128 and size>=40 and pos+n+size<=len(data),"Invalid asset length")
        name=data[pos:pos+n].decode("ascii")
        pos+=n
        target,sep,slot=name.partition("/")
        check(sep and slot in SLOTS,"Unknown asset binding")
        buf=data[pos:pos+size]
        pos+=size
        if not slot.startswith(("texture","model","companion")):continue
        check(buf[0]<len(KINDS) and KINDS[buf[0]] in SLOTS[slot].split(),"Invalid bound model type")
        if buf[0]==1:
            check(size>=48,"Truncated texture")
            w,h=struct.unpack_from("<II",buf,40)
            check(0<w<=1024 and 0<h<=1024 and size==48+4*w*h,"Invalid texture dimensions")
        else:
            check(0<size-40<=49152*24 and (size-40)%72==0,"Invalid triangle data")
        result.setdefault(target,{})[slot]=buf
    return result


def material(mesh,image,tex):
    w,h=struct.unpack_from('<HH',tex)
    if mesh or image:
        w,h=struct.unpack_from('<II',image,40) if image else (1,1)
        data=bytearray(image[48:] if image else bytes([255]*4))
        for k in range(3):
            factor=(image[1+k] if image else 255)*(mesh[1+k] if mesh else 255)
            data[k::4]=data[k::4].translate(bytes(i*factor//65025 for i in range(256)))
        tex=b'RGBA'+struct.pack('<II',w,h)+data
    return mesh,tex,w,h


def strips(mesh,image,original,w,h,source):
    if mesh:
        yield from replacement(mesh,w,h)
        return
    for strip in source:
        if image is not original:
            tw,th=struct.unpack_from("<HH",original)
            check(tw and th,"Missing texture dimensions")
            strip["uv"]=[(u*w/tw,v*h/th) for u,v in strip["uv"]]
        yield strip


def replacement(mesh,w,h):
    scale,*transform=struct.unpack_from('<7f',mesh,4)
    for start in range(40,len(mesh),81*24):
        positions,uv,skin,normals=[],[],[],[]
        for x,y,z,u,v,joint,nx,ny,nz in struct.iter_unpack('<5fB3b',mesh[start:start+81*24]):
            p=[x*scale,y*scale,z*scale]
            n=[nx,ny,nz]
            for k,angle in enumerate(transform[3:]):
                i,j=(k+1)%3,(k+2)%3
                c,s=math.cos(math.radians(angle)),math.sin(math.radians(angle))
                p[i],p[j]=p[i]*c-p[j]*s,p[i]*s+p[j]*c
                n[i],n[j]=n[i]*c-n[j]*s,n[i]*s+n[j]*c
            length=math.hypot(*n)
            normals.append(tuple(q/length for q in n) if length else (0,0,1))
            positions.append([p[k]+transform[k] for k in range(3)])
            uv.append((u*w,v*h))
            skin.append([(joint,1)])
        n=len(positions)
        yield dict(indices=range(n),positions=positions,normals=normals,uv=uv,
                   skin=skin,triangles=[(i,i+1,i+2) for i in range(0,n,3)])


def preview(request):
    a=request['asset']
    return {'compiled':base64.b64encode(cook(a,source(Path(request['folder']),a))).decode()}


def library(request):
    data=json.dumps(request['doc']).encode()
    return {'size':len(bundle(Path('.'),[('editor',data)],Path(request['folder'])))}
