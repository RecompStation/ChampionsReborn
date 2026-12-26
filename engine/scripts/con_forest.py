"""Place donor room templates in a native Faydark WORLD."""
import math
import struct
from dataclasses import dataclass


@dataclass(frozen=True)
class Room:
    left: int
    bottom: int
    right: int
    top: int
    turns: int
    dx: int
    dy: int
    unit: int = 720
    bank_turn: int | None = None

    def rotate(self,x,y):
        return ((x,y),(-y,x),(-x,-y),(y,-x))[self.turns]

    def point(self,x,y):
        u,v = self.rotate(x,y)
        return u+self.unit*self.dx,v+self.unit*self.dy


# US stores a template sheet. Choose the chain corresponding to the fixed
# European layout so a saved location has the same meaning in either edition.
# Source sector bounds are half-open. Quarter turns precede translation.
LESSER = (
    Room(1,1,5,5,0,0,0),       # lift
    Room(6,2,10,5,0,-5,-4),   # Greater Faydark gate
    Room(-10,-10,-8,-7,3,11,-3),
    Room(-3,-1,0,2,1,7,4),
    Room(-7,4,-4,5,0,12,0),
    Room(-7,8,-4,10,2,1,15),  # leader
)


# Greater Faydark uses the same sector ownership but finer translations
# on the 120-unit collision tiles. Each transform maps a complete room.
GREATER = (
    Room(-7,8,-4,11,0,0,0),
    Room(-3,3,0,6,0,5,-5,120),
    Room(-3,-9,0,-6,1,-78,48,120),
    Room(-3,-5,0,-2,2,-42,1,120),
    Room(1,-11,4,-8,0,-2,79,120),
    Room(1,-4,4,-2,0,-2,54,120,1),
    Room(5,8,8,10,2,52,102,120),
    Room(-11,-7,-8,-5,3,-11,-35,120,1),
    Room(5,2,8,4,1,0,-17,120),
    Room(-10,8,-8,10,1,35,96,120),
    Room(5,-7,8,-5,0,-43,43,120),
)


def room_at(x,y,rooms):
    return next((r for r in rooms if r.left*720<=x<r.right*720
                 and r.bottom*720<=y<r.top*720),None)


def assemble_objects(rows,rooms=LESSER):
    for kind,(x,y,z),angle,props in rows:
        if "Light" in kind or kind=="clearColor":
            yield kind,(x,y,z),angle,props
            continue
        room = room_at(x,y,rooms)
        if not room:
            continue
        if kind=="Line" and isinstance(props.get("p"),list):
            def transform(value):
                a,b,c=map(float,value.split(","))
                u,v=room.point(a,b)
                return f"{u:.6f},{v:.6f},{c:.6f}"
            props=dict(props,p=[transform(v) for v in props["p"]])
        if kind=="Trigger":
            # Trigger heights extend down in WORLD coordinates. Keep the
            # authored corner convention when a room turns through 180.
            w,h = room.rotate(int(props["w"]),-int(props["h"]))
            if room.turns==2:
                x+=int(props["w"])
                y-=int(props["h"])
                w,h=-w,-h
            props = dict(props,w=str(w),h=str(-h))
            angle-=room.turns*math.pi/2
        yield kind,(*room.point(x,y),z),(angle+room.turns*math.pi/2)%math.tau,props


def terrain(source,world,records,rooms=LESSER,area=None):
    # The bank identifies the owning sector, including overhanging geometry.
    banks = source.banks(area or ("faydark2" if rooms is GREATER else "faydark1"))
    selected = {}
    placements = []
    for start,end,(bank,offset),(matrix,t),bounds in records(world):
        if not offset:
            continue
        room = room_at((bank%100-50)*720,(bank//100-50)*720,rooms)
        if not room:
            continue
        variant = 4*bank+(room.turns if room.bank_turn is None else room.bank_turn)
        if variant not in banks and 4*bank in banks and not any(4*bank+i in banks for i in (1,2,3)):
            variant = 4*bank
        selected[bank] = banks[variant]
        xx,xy,yx,yy = matrix
        a,c = room.rotate(xx,yx)
        b,d = room.rotate(xy,yy)
        # The mesh decoder applies translation before its local rotation.
        det = a*d-b*c
        tx = t[0]+room.unit*(d*room.dx-b*room.dy)/det
        ty = t[1]+room.unit*(a*room.dy-c*room.dx)/det
        placements.append((start,end,(bank,offset),((a,b,c,d),(tx,ty,t[2])),bounds))
    return placements,selected


def collision(world,rooms=LESSER,grid_bounds=None,*,auto_bounds=False,offset=(0,0,0)):
    """Reindex relocated patches into 160-unit cells, sharing original heights."""
    count,table = struct.unpack_from("<II",world,28)
    ox,oy,width,height = grid_bounds or ((-41,4,59,47) if rooms is GREATER else (4,-9,34,42))
    bounds=[]
    patches = bytearray()
    for i in range(count):
        data = bytearray(world[table+36*i:table+36*i+36])
        x,y = struct.unpack_from("<ii",data,20)
        room = room_at(x,y,rooms)
        if not room:
            continue
        l,b,r,t = struct.unpack_from("<4h",data)
        u,v = room.point(l,b)
        s,q = room.point(r,t)
        l,b,r,t = min(u,s),min(v,q),max(u,s),max(v,q)
        dx,dy,dz=offset
        l,b,r,t=l+dx,b+dy,r+dx,t+dy
        struct.pack_into("<4h",data,0,l,b,r,t)
        a,c=room.point(x,y)
        z,=struct.unpack_from("<i",data,28)
        struct.pack_into("<iii",data,20,a+dx,c+dy,z+dz)
        struct.pack_into("<hh",data,32,*room.rotate(*struct.unpack_from("<hh",data,32)))
        bounds.append((l,b,r,t))
        patches.extend(data)
    if auto_bounds:
        if not bounds:raise ValueError("No placed collision patches")
        ox=min((l-1)//160 for l,_,_,_ in bounds)
        oy=min((b-1)//160 for _,b,_,_ in bounds)
        width=max((r+1)//160 for _,_,r,_ in bounds)-ox+1
        height=max((t+1)//160 for _,_,_,t in bounds)-oy+1
        if width*height>65536:raise ValueError("Layout exceeds collision cell budget")
    cells=[[] for _ in range(width*height)]
    for index,(l,b,r,t) in enumerate(bounds):
        for row in range(max(0,(b-1)//160-oy),min(height,(t+1)//160-oy+1)):
            for col in range(max(0,(l-1)//160-ox),min(width,(r+1)//160-ox+1)):
                cells[row*width+col].append(index)
    result = bytearray(world)
    lists = len(result)
    grid = bytearray()
    for cell in cells:
        grid.extend(struct.pack("<I",len(result)-lists))
        result.extend(struct.pack("<"+"H"*(len(cell)+1),*cell,65535))
    struct.pack_into("<ii5I",result,8,ox,oy,width,height,len(result),len(patches)//36,len(result)+len(grid))
    struct.pack_into("<I",result,120,lists)
    result.extend(grid)
    result.extend(patches)
    return result
