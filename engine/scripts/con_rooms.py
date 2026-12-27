"""Shared CON source room ownership and entry selection for native staging."""
from dataclasses import dataclass
import math

from con_forest import LESSER, GREATER, Room, assemble_objects
from con_story import destination
from rta_campaigns import require


def sector(position):
    return math.floor(position[0]/720),math.floor(position[1]/720)


def components(banks):
    """Group contiguous terrain sectors, ignoring the four bank rotations.

    These are source islands, not a claim that two touching templates
    connect in gameplay. Keep every tile tag for the layout generator.
    """
    pending={(key//4%100-50,key//400-50) for key in banks}
    for seed in sorted(pending):
        if seed not in pending:continue
        pending.remove(seed)
        cells={seed}
        stack=[seed]
        while stack:
            x,y=stack.pop()
            for cell in ((x-1,y),(x+1,y),(x,y-1),(x,y+1)):
                if cell in pending:
                    pending.remove(cell)
                    cells.add(cell)
                    stack.append(cell)
        yield seed,frozenset(cells)


@dataclass(frozen=True)
class Entry:
    position:tuple
    angle:float
    origin:str
    name:str
    default:bool
    room:tuple|None


def entries(rows,owners=None):
    for kind,pos,angle,props in rows:
        if kind!="Player1":continue
        require(all(map(math.isfinite,(*pos,angle))),"Invalid player marker")
        room=None if owners is None else owners[sector(pos)]
        yield Entry(tuple(pos),angle,props.get("from","").lower(),
                    props.get("name","").lower(),props.get("default")=="1",room)


def candidates(markers,origin="",*,name="",room=None,dynamic=False):
    """Keep repeated templates separate until the caller supplies a layout."""
    pool=[m for m in markers if room is None or m.room==room]
    if name:
        named=[m for m in pool if m.name==name.lower()]
        return named
    if origin:
        exact=[m for m in pool if m.origin==origin.lower()]
        if exact:return exact
        if dynamic:return [m for m in pool if m.origin=="!!!closestdynamiclevel"]
        return []
    return [m for m in pool if m.default] or [m for m in pool if not m.origin and not m.name]


def select(markers,origin="",*,name="",room=None,near=None):
    """Require explicit context when several authored starts could match."""
    pool=candidates(markers,origin,name=name,room=room,dynamic=near is not None)
    if near is not None and pool:
        distances=[math.dist(near,m.position) for m in pool]
        closest=min(distances)
        pool=[m for m,d in zip(pool,distances) if d==closest]
    require(len(pool)==1,f"Expected one player marker for {name or origin or 'default'}, got {len(pool)}")
    return pool[0]


def layout(source,location):
    """Return only verified transforms. Fixed regional sheets stay untouched."""
    if location in ("faydark1","faydark2") and source.index["profile"]=="con-us":
        return LESSER if location=="faydark1" else GREATER
    if location in ("goblin1_f0","goblin1_f1","goblin1_f2"):
        from con_caves import FLOORS
        return FLOORS[int(location[-1])]
    return None


class Rooms:
    def __init__(self,source,location,rows):
        self.source=source
        self.location=location.lower()
        self.world=destination(self.location,"",source.index["worlds"]).world
        self.rows=list(rows)
        self.tiled=any(k.startswith("zzTileType") for k,*_ in self.rows)
        self.transforms=layout(source,self.location)
        self.cells=dict(components(source.banks(self.world))) if self.tiled else {}
        self.owners={cell:key for key,cells in self.cells.items() for cell in cells}
        self.starts=list(entries(self.rows,self.owners if self.tiled else None))
        self.tags={key:[] for key in self.cells}
        self.edges={key:[] for key in self.cells}
        self.adjacent={}
        if not self.tiled:return
        for kind,pos,angle,props in self.rows:
            if not kind.startswith(("zzTileType","EdgeMarker")):continue
            cell=sector(pos)
            key=self.owners.get(cell)
            if key is None:
                # Some edge tags sit in an untextured neighbouring sector.
                # Preserve this inferred association for review.
                x,y=cell
                adjacent={self.owners[c] for c in ((x-1,y),(x+1,y),(x,y-1),(x,y+1))
                          if c in self.owners}
                require(len(adjacent)==1,f"Ambiguous boundary marker in {location} at {cell}")
                key=adjacent.pop()
                self.adjacent[cell]=key
            if kind.startswith("zzTileType"):self.tags[key].append(kind)
            if kind.startswith("EdgeMarker"):self.edges[key].append((kind,tuple(pos),angle))

    def resolve(self,*,seed=0,entry=None):
        """Keep existing native floor plans and preassembled regional sheets."""
        from con_layout import Layout, assemble
        if self.transforms or not self.tiled:
            return Layout(self.transforms or (),(),(),(),(),())
        return assemble(self,self.source,entry=entry,seed=seed)

    def room_plan(self,key,turns=0,dx=0,dy=0):
        """One shared transform for terrain, collision, actors and entry angles."""
        require(key in self.cells and turns in range(4),"Invalid room or rotation")
        cells=self.cells[key].union(c for c,k in self.adjacent.items() if k==key)
        return tuple(Room(x,y,x+1,y+1,turns,dx,dy) for x,y in sorted(cells))

    def entry(self,origin="",*,name="",room=None,near=None,plan=None):
        """Select in placed space, never spawn among unassembled templates."""
        if room is not None:
            require(plan is None,"Specify a room or a placement plan")
            plan=self.room_plan(room)
        markers=entries(self.placed(plan)) if self.tiled or plan else self.starts
        return select(markers,origin,name=name,near=near)

    def placed(self,plan=None):
        plan=self.transforms if plan is None else plan
        require(plan or not self.tiled,"Missing assembly plan for "+self.location)
        return list(assemble_objects(self.rows,plan)) if plan else list(self.rows)
