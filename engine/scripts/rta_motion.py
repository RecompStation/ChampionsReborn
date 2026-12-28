"""Build Sandbox motions from the player's verified disc, never from shipped clips."""
from functools import lru_cache
import struct

MODELS = 'ragnar2 sonya2 elf_mwo2 elf_fwo2 hem_high elf_fhi2 eru_male eru_fem elf_mdk elf_fdk2 vashir iksar'.split()


def models(iso,names,suffix):
    with iso.open('rb') as f:
        directory = f.read(0x200000)
        for model in names:
            i = directory.index(model.upper().encode()+b'.LMP;1')
            sector, size = struct.unpack_from('<IxxxxI', directory, i-31)
            f.seek(sector*2048)
            data = f.read(size)
            entries = {}
            for j in range(struct.unpack_from('<I', data)[0]):
                a,b,c = struct.unpack_from('<III', data, 4+j*12)
                name = data[a:data.index(0,a)].decode('ascii').lower()
                if name.endswith(suffix):
                    entries[name[:-len(suffix)]] = data[b:b+c]
            yield entries


def archives(iso):
    return models(iso,MODELS,'.anm')


def grip_templates(bodies):
    # Slots 3..6 are the drawn arrow, bundle, bow and long weapon.
    for key in ('bm','bf'):
        body = bodies[key]
        base = body[34]*16
        rows = [struct.unpack_from('<13I',body,base+i*52) for i in range(7)]
        if rows[4][0]!=12 or rows[5][0]!=rows[1][0] or rows[6][0]!=rows[0][0]:
            raise ValueError('Unexpected equipment attachments on '+key)
        yield rows[3:]


@lru_cache(maxsize=128)
def decode(data):
    n,frames,start = struct.unpack_from('<3I',data)
    # The reader consumes the high bits first within little-endian halfwords.
    bits = ''.join(f'{v:016b}' for v, in struct.iter_unpack('<H',data[start:]))
    pos = 0

    def read(width):
        nonlocal pos
        pos += width
        if pos > len(bits):
            raise ValueError('Short motion stream')
        return int(bits[pos-width:pos],2)

    def vector(count):
        width = read(4)+1
        sign = 1 << (width-1)
        return tuple((read(width)^sign)-sign for _ in range(count))

    pose = [(vector(3),vector(4)) for _ in range(n)]
    keys = []
    frame = 0
    while True:
        frame += read(8)
        if frame >= frames:
            return pose, keys
        translation, joint = read(1),read(6)
        if joint >= n:
            raise ValueError('Invalid joint')
        keys.append((frame,translation,joint,vector(3 if translation else 4)))


def skeleton(model, data):
    # Depth-first order. Vah Shir stores one arm before the neck.
    # Iksar has an extra joint at the end of each foot.
    legs = [0,1,2,3,4,5,7,8,9,10] if model == 11 else list(range(10))
    spine = 12 if model == 11 else 10
    neck = 28 if model == 10 else spine+4
    arms = [(28,44),(28,43),(26,45),(23,39),(26,43),(26,41),
            (26,43),(25,40),(26,43),(25,40),(14,39),(29,43)]
    joints = legs+list(range(spine,spine+4))+[neck,neck+1]
    for shoulder in arms[model]:
        joints.extend(range(shoulder,shoulder+4))
    if [data[112+j] for j in joints] != [0,1,2,3,4,5,2,3,4,5,2,3,4,5,6,7,6,7,8,9,6,7,8,9]:
        raise ValueError('Unexpected skeleton '+MODELS[model])
    return joints


def transfer(src, source, dst, target):
    pose,keys = decode(source)
    rest = list(decode(target)[0])
    mapping = dict(zip(skeleton(src,source),skeleton(dst,target)))
    # Keep local bone lengths, face, fingers and tail from the destination.
    # Shift root height by the difference in inverse bind translations.
    height = struct.unpack_from('<h',source,180)[0]-struct.unpack_from('<h',target,180)[0]
    for j,k in mapping.items():
        xyz,rot = pose[j]
        rest[k] = (rest[k][0] if j else (*xyz[:2],xyz[2]+height),rot)
    parts = []

    def put(value,width):
        if not 0 <= value < 1 << width:
            raise ValueError('Motion field overflow')
        parts.append(format(value,f'0{width}b'))

    def vector(values):
        width = 1+max((v if v>=0 else ~v).bit_length() for v in values)
        put(width-1,4)
        for value in values:
            put(value & ((1<<width)-1),width)

    for xyz,rot in rest:
        vector(xyz)
        vector(rot)
    last = 0
    for frame,translation,joint,values in keys:
        if joint not in mapping or (translation and joint):
            continue
        put(frame-last,8)
        put(translation,1)
        put(mapping[joint],6)
        vector(values)
        last = frame
    put(255,8)
    bits = ''.join(parts)
    # Fresh event slots for the game's skill handler. No relocated pointers
    # or unrelated sound tracks from the reference pose.
    start = struct.unpack_from('<I',target,8)[0]
    out = bytearray(target[:start])
    out[4:8] = source[4:8]
    out[20:60] = bytes(40)
    bits += '0'*(-len(bits)%16+32)
    for i in range(0,len(bits),16):
        out.extend(struct.pack('<H',int(bits[i:i+16],2)))
    return bytes(out)


def motions(rigs, model):
    # Role-specific banks can overlap because each character has one job.
    # Every variant within a bank has its own writable event header.
    warrior = 1 if model in (3,5,7,9) else 0
    caster = 9 if model in (1,3,5,7,9) else 8
    shared = [(warrior,k) for k in ('bash','ohw_shldbash','b_attackb','cyclone1','cyclone2')]
    shared += [(caster,k) for k in rigs[caster] if k.endswith('_cast')]
    war = [(warrior,k) for k in rigs[warrior] if k.endswith(('_slam','_warcry','_quake','_whirlwind'))]
    rage = [(10,k) for k in rigs[10] if k.endswith(('_battlecry','_bloodlust','_roar','_taunt'))]
    common = 16
    for role,group in ((7,shared),(0,war),(5,rage)):
        offset = common
        for donor,key in group:
            if key in rigs[model] and not key.endswith(('_slam','_cast')):
                continue
            if key in rigs[model] and decode(rigs[model][key])[1]:
                donor = model
            source = rigs[donor][key]
            if donor == model:
                # An existing clip hidden by a jog/idle table entry. Preserve
                # the entire native motion, including finger and tail tracks.
                data = source[:20]+bytes(40)+source[60:]
            else:
                idle = key.split('_')[0]+'_idlea'
                ref = rigs[model].get(idle,rigs[model]['ohw_idlea'])
                data = transfer(donor,source,model,ref)
            if offset+len(data) > 0x1dc00:
                raise ValueError('Sandbox motion bank overflow')
            yield role,key,offset,data
            offset += (len(data)+15)&~15
        if role == 7:
            common = offset



# Missing weapon sets are encoded as an unrelated stance in the disc tables.
# Take the entire stance, including the original finite combo sequence.
WEAPONS = {1:'dhs', 2:'dha', 3:'l', 4:'b', 7:'dw'}


def weapons(rigs,model):
    donor = int(model in (3,5,7,9))
    for stance,prefix in WEAPONS.items():
        if prefix+'_idlea' in rigs[model]:
            continue
        for key,source in sorted(rigs[donor].items()):
            if not key.startswith(prefix+'_') or key.endswith(('_slam','_warcry','_quake','_whirlwind','_death')):
                continue
            data = transfer(donor,source,model,rigs[model]['ohw_idlea'])
            if len(data)+16 > 0x4000:
                raise ValueError('Oversized stance motion '+key)
            yield stance,key,data


def generate(iso,target):
    rigs = list(archives(iso))
    lines = ['// Generated locally from the verified game disc.', 'inline constexpr Clip clips[] = {']
    for model in range(len(rigs)):
        for job,key,offset,data in motions(rigs,model):
            lines.append(f'    {{{model},{job},{offset},{len(data)},"{key}.anm",')
            for i in range(0,len(data),64):
                lines.append('    "'+''.join(f'\\x{x:02x}' for x in data[i:i+64])+'"')
            lines.append('    },')
    lines.append('};\ninline constexpr Clip equipment[] = {')
    for model in range(len(rigs)):
        for index,(stance,key,data) in enumerate(weapons(rigs,model)):
            offset = 0x1e000+112*index
            if offset+112 > 0x20000:
                raise ValueError('Too many weapon headers')
            lines.append(f'    {{{model},{stance},{offset},{len(data)},"{key}.anm",')
            for i in range(0,len(data),64):
                lines.append('    "'+''.join(f'\\x{x:02x}' for x in data[i:i+64])+'"')
            lines.append('    "\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0\\0"},')
    # Presentation-only source. Keep these out of the guest stance tables.
    lines.append('};\ninline constexpr Clip previewIdle[] = {')
    for model, rig in enumerate(rigs):
        data = rig.get('nw_idlea')
        if not data:
            continue
        lines.append(f'    {{{model},0,0,{len(data)},"nw_idlea.anm",')
        for i in range(0,len(data),64):
            lines.append('    "'+''.join(f'\\x{x:02x}' for x in data[i:i+64])+'"')
        lines.append('    },')
    lines.append('};\ninline constexpr unsigned gripTemplates[2][4][13] = {')
    for templates in grip_templates(next(models(iso,['select'],'_bodyv1.vif'))):
        lines.append('    {')
        for template in templates:
            lines.append('        {'+','.join(hex(x) for x in template)+'},')
        lines.append('    },')
    lines.append('};\n')
    text = '\n'.join(lines)
    if not target.exists() or target.read_text() != text:
        target.write_text(text)
