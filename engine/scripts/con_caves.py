"""Stable Goblin Cave floor plans for the native campaign loader."""
import math
import random

from con_forest import Room


def tile(x,y,col,row,turn=0,w=1,h=1):
    # Align the bounding box after rotating the entire room, including
    # companion sectors of double-width halls and the leader chamber.
    r=Room(x,y,x+w,y+h,turn,0,0)
    a,b=r.rotate(x,y)
    c,d=r.rotate(x+w,y+h)
    return Room(x,y,x+w,y+h,turn,col-min(a,c),row-min(b,d))


# The standard path specifies Outside -> Down, Up -> Down, Up -> Goal.
# Match the authored EdgeMarker variants at each seam. Cap the spare
# east branch on the entrance with its matching 1a terminator.
FLOORS=(
    (tile(0,7,0,0),tile(2,3,1,0,1),tile(-2,-1,0,-1),
     tile(-10,-3,0,-2),tile(-6,1,0,-3),tile(0,-7,0,-4),tile(6,-7,1,-4)),
    (tile(4,5,0,0),tile(-2,-1,1,0,1),tile(-10,-3,2,0,1),
     tile(-6,1,3,0,1),tile(0,-7,4,0,1),tile(2,-1,4,1),tile(6,-3,4,2,3)),
    (tile(2,7,0,0),tile(2,-7,-1,0),tile(-10,-5,-1,1),
     tile(-2,-1,-1,2),tile(-4,-1,-1,3),tile(-10,-10,-2,4,1,1,2),
     tile(8,-7,-2,5,0,2,1)),
)
SLOTS=('inmine1','inmine2','nitdung2')
# Fixed host file extents, placement counts and retired strip bounds.
LAYOUTS=((1618868,10624,(1591628,2077,0x166280,0x6c480,0x1547a0)),
         (1100852,4864,(1082872,1218,0xf6880,0x3b380,0xec5c0)),
         (1058484,4864,(1038460,2001,0xe0380,0x4a280,0xcefe0)))


def placements(objects,index,generate):
    extras=random.Random(1731+index)
    rng=random.Random(731+index)
    previous=SLOTS[index-1] if index else 'fay1'
    following=SLOTS[index+1] if index<2 else None
    arrivals=[p for k,p,_,_ in objects if k=='Player1']
    for kind,pos,angle,props in objects:
        if kind=='Player1':
            # The first room contains the ascent, the other arrival is
            # paired with the descent at the far end.
            first=0<=pos[0]<720 and 0<=pos[1]<720
            props={'from':previous if first else following}
            if first:props['default']='1'
        elif kind=='PushTrigger':
            up=props['icon']=='laddup'
            props=dict(props,radius='86')
            props.pop('orientation',None)
            if props['action']=='newWorld4471':
                props['level']=previous if up else following
        elif kind in ('MSpawn','MSpawnMix','MSpawnBarrels','MSpawnTreasure') and 'type' in props:
            # Preserve the random sequence for later rooms. Reborn wakes
            # entire packs on arrival, even during the transition fade.
            pack=list(generate(props,pos,angle,rng if kind=='MSpawn' else extras))
            if any(math.dist(a,p)<350 for a in arrivals for _,p,_,_ in pack):
                continue
            yield from pack
            continue
        elif kind=='GoblinLeader1':
            from con_entry_assets import goblin_leader
            kind,props=goblin_leader(props,pos)
        elif kind not in ('Savepoint','Portal','Torch','Firepot','clearColor') and 'Light' not in kind:
            continue
        yield kind,pos,angle,props
