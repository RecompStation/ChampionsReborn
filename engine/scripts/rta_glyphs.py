"""Generate reversible button-only edits to the player's interlaced PS2 fonts."""
import struct

BUTTONS = {123:'B', 124:'Y', 125:'X', 126:'A', 131:'LB', 132:'LT',
           133:'RB', 134:'RT', 135:'RS', 136:'LS'}
COLORS = {'B':(255,78,69), 'Y':(255,212,46), 'X':(65,167,255), 'A':(98,226,72)}
# Stroke paths on a 6 x 10 grid.
PATHS = {
    'A':['093069','1555'],
    'B':['09004061634404','4465674909'],
    'X':['0069','6009'], 'Y':['003560','3539'],
    'L':['000969'], 'T':['0060','3039'],
    'R':['09004061634505','3569'],
    'S':['601003145566584909'],
}


def distance(x,y,a,b,c,d):
    u,v=c-a,d-b
    t=max(0,min(1,((x-a)*u+(y-b)*v)/(u*u+v*v)))
    return (x-a-u*t)**2+(y-b-v*t)**2


def icon(label,w,h,pal):
    single=len(label)==1
    color=COLORS.get(label,(247,248,250))
    lines=[]
    for i,letter in enumerate(label):
        for path in PATHS[letter]:
            points=[(int(a)+i*10,int(b)) for a,b in zip(path[::2],path[1::2])]
            lines.extend(zip(points,points[1:]))
    for y in range(h):
        for x in range(w):
            # PAL uses narrow, tall texels. Shape the cap in display coordinates.
            px=(x+.5-w/2)/(w/2)
            py=(y+.5-h/2)/(w/2*(1.45 if pal else 1))
            if single:
                edge=(1-(px*px+py*py)**.5)*w/2
                tx,ty=px*8+3,py*8+4.5
            else:
                edge=(.26-(max(0,abs(px)-.74)**2+max(0,abs(py)-.44)**2)**.5)*w/2
                tx,ty=px*10.7+8,py*10.7+4.5
            if edge<=0:
                yield (0,0,0,0)
                continue
            face=18 if edge<.7 else 100 if edge<1.5 else 32
            ink=min(distance(tx,ty,*a,*b) for a,b in lines)**.5
            coverage=max(0,min(4,round((1.55-ink)*4)))
            yield (*((face*(4-coverage)+c*coverage)//4 for c in color),min(4,round(edge*4))*32)


def offset(x,y,height,stride=256,start=4304):
    y=y//2+(y%2)*(height//2)
    block=(y&~15)*stride+(x&~15)*2
    swap=(((y+2)>>2)&1)*4
    pos=(((y&~3)>>1)+(y&1))&7
    return start+block+pos*stride*2+((x+swap)&7)*4+((y>>1)&1)+((x>>2)&2)


def patch(font,pal):
    width,height=struct.unpack_from('<HH',font,2892)
    assert width==256 and len(font)<65536
    pixels={}
    entries=struct.iter_unpack('<8h',font[532:2884])
    for code,left,right,top,bottom,*_ in entries:
        if code in BUTTONS:
            colors=icon(BUTTONS[code],right-left,bottom-top,pal)
            for y in range(top,bottom):
                for x in range(left,right):
                    pixels[offset(x,y,height)]=next(colors)
    # Reserve only CLUT indices never referenced outside these ten rectangles.
    used={font[i] for i in range(4304,len(font)) if i not in pixels}
    free=iter(sorted(set(range(256))-used))
    edited=bytearray(font)
    palette={}
    for index,color in pixels.items():
        if color not in palette:
            slot=palette[color]=next(free)
            at=3168+4*(slot^24 if slot&24 in (8,16) else slot)
            edited[at:at+4]=bytes(color)
        edited[index]=palette[color]
    return height,[(i,a,b) for i,(a,b) in enumerate(zip(font,edited)) if a!=b]


def diagram(texture,pal):
    # The controller illustration has nine labels baked into its first GS transfer.
    height=512 if pal else 448
    stride=496 if pal else 576
    assert struct.unpack_from('<HH',texture)==(512 if pal else 640,height)
    assert struct.unpack_from('<I',texture,1296)[0]==stride//2
    centers={'LT':(57,51),'LB':(44,102),'RS':(210,69),'RT':(287,51),'RB':(320,93),
             'Y':(319,132),'B':(319,178),'A':(319,224),'X':(272,262)}
    def rgb(slot):
        i=224+4*(slot^24 if slot&24 in (8,16) else slot)
        return texture[i:i+3]
    nearest={}
    edits=[]
    for label,(cx,cy) in centers.items():
        if pal:
            cx,cy=round(cx*.8),round(cy*512/448)
        w=(18 if pal else 22) if len(label)==1 else (21 if pal else 26)
        h=26 if pal else 22
        for n,color in enumerate(icon(label,w,h,pal)):
            if not color[3]:
                continue
            x,y=cx-w//2+n%w,cy-h//2+n//w
            index=offset(x,y,height,stride,1360)
            if color not in nearest:
                target=(206,192,130) if label=='Y' and color[0]>160 else color
                nearest[color]=min(range(256),key=lambda i:sum((a-b)**2 for a,b in zip(target,rgb(i))))
            if texture[index]!=nearest[color]:
                edits.append((index,texture[index],nearest[color]))
    return edits


def prompt_font(font, pal):
    height, edits = patch(font, pal)
    xbox = bytearray(font)
    for index, _, value in edits:
        xbox[index] = value
    boxes = {code: (l,r,t,b) for code,l,r,t,b,*_ in struct.iter_unpack('<8h',font[532:2884])}
    pixels, sizes = [], []
    for code in BUTTONS:
        l,r,t,b = boxes[code]
        sizes.append((r-l,b-t))
        pixels.extend(offset(x,y,height) for y in range(t,b) for x in range(l,r))
    # The high-resolution renderer samples the center of Cross. Reserve two
    # pairs of identical inks so remapping a key can also invalidate its atlas.
    x,y = {178:(135,53),130:(82,39),172:(66,52),132:(238,38)}[height]
    marker = pixels.index(offset(x,2*y,height))
    slots = sorted(set(range(256)) - set(xbox[4304:]) - {font[pixels[marker]]})[:8]
    assert len(slots)==8 and len(set(pixels))==len(pixels)
    face, ink = (34,39,38,128), (255,245,209,128)
    colors = [(0,0,0,0),(9,10,8,128),(109,91,53,128),(182,163,112,128),face,ink,face,ink]
    for slot,color in zip(slots,colors):
        at = 3168+4*(slot^24 if slot&24 in (8,16) else slot)
        xbox[at:at+4] = bytes(color)
    palette = [(i,font[i],xbox[i]) for i in range(3168,4192) if font[i]!=xbox[i]]
    return height, sizes, slots, marker, [(i,font[i],xbox[i]) for i in pixels] + palette


def key_letters(font):
    """Fit the disc's capitals and digits to a common 10 by 12 legend."""
    height = struct.unpack_from('<H',font,2894)[0]
    boxes = {c:(l,r,t,b) for c,l,r,t,b,*_ in struct.iter_unpack('<8h',font[532:2884])}
    for char in 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789':
        l,r,t,b = boxes[ord(char)]
        pixels = {}
        for y in range(t,b):
            for x in range(l,r):
                slot = font[offset(x,y,height)]
                at = 3168+4*(slot^24 if slot&24 in (8,16) else slot)
                pixels[x,y] = font[at]*font[at+3]
        xs,ys = zip(*(p for p,v in pixels.items() if v>12000))
        x0,y0 = min(xs),min(ys)
        w,h = max(xs)-x0+1,max(ys)-y0+1
        width = min(10, max(4,round(12*w/h)))
        mask = [4]*120
        for y in range(12):
            for x in range(width):
                value = sum(pixels[x0+(8*x+i)*w//(8*width),y0+(8*y+j)*h//96]
                            for i in (1,3,5,7) for j in (1,3,5,7))//16
                mask[y*10+(10-width)//2+x] = 5 if value>=15000 else 3 if value>=7000 else 4
        yield mask


def generate(disc,out,models,pal):
    fonts=next(models(disc,['pfont' if pal else 'font'],'.fnt'))
    with out.open('w') as f:
        print('#pragma once\nnamespace ps2::glyphs {\nstruct Edit { unsigned offset; unsigned char ps, xbox; };',file=f)
        print('inline constexpr unsigned char letters[][120] = {',file=f)
        for mask in key_letters(fonts['gamefontmed']):
            print('{'+','.join(map(str,mask))+'},',file=f)
        print('};',file=f)
        for name in ('med','small'):
            height,sizes,slots,marker,edits=prompt_font(fonts['gamefont'+name],pal)
            print('inline constexpr unsigned',name+'Marker =',marker,';',file=f)
            print('inline constexpr unsigned char '+name+'Colors[] = {'+','.join(map(str,slots))+'};',file=f)
            print('inline constexpr unsigned '+name+'Sizes[][2] = {'+','.join('{%d,%d}'%s for s in sizes)+'};',file=f)
            print('inline constexpr unsigned',name+'Height =',height,';',file=f)
            print('inline constexpr Edit',name+'[] = {',file=f)
            for i,a,b in edits:
                print('{%d,%d,%d},'%(i,a,b),file=f)
            print('};',file=f)
        texture=next(models(disc,['pconfig' if pal else 'config'],'.tex'))['dualshock2']
        print('inline constexpr Edit diagram[] = {',file=f)
        for i,a,b in diagram(texture,pal):
            print('{%d,%d,%d},'%(i,a,b),file=f)
        print('};\n}',file=f)
