"""Deterministic CON template assembly for disposable campaign travel."""
from dataclasses import dataclass, replace
from collections import defaultdict
from con_forest import Room
from rta_campaigns import require


@dataclass(frozen=True)
class Port:
    kind:str
    side:int
    x:int
    y:int


@dataclass(frozen=True)
class Layout:
    transforms:tuple
    groups:tuple
    joins:tuple
    openings:tuple
    missing:tuple
    bank_fallbacks:tuple

    def collision(self,world):
        if not self.transforms:return world
        from con_forest import collision
        # Include overhanging collision bounds, not just the sector footprint.
        return collision(world,self.transforms,auto_bounds=True)


def closures(layout,rows,offset=(0,0,0)):
    """The same opening, facing and floor for collision and visible masonry."""
    for port in layout.openings:
        x,y=360*port.x,360*port.y
        dx,dy=((1,0),(0,1),(-1,0),(0,-1))[port.side]
        width=int(port.kind[len("EdgeMarker")])*360
        candidates=[p for k,p,_,_ in rows if k==port.kind]
        require(candidates,"No placed marker at "+str(port))
        _,_,z=min(candidates,key=lambda p:(p[0]-x)**2+(p[1]-y)**2)
        yield x-24*dx+offset[0],y-24*dy+offset[1],z+offset[2],dx,dy,width


def barriers(layout,rows,offset=(0,0,0)):
    """Never duplicate a quest-bearing terminator to close a spare branch."""
    for x,y,z,dx,dy,width in closures(layout,rows,offset):
        for u in range(30-width,width,60):
            yield ("Blocker",(x-u*dy,y+u*dx,z),
                   0,{"radius":"35"})


def masonry(closure):
    """Staggered, bevelled blocks facing back into the playable room."""
    x,y,z,dx,dy,width=closure
    for row in range(4):
        bottom=-48+row*78
        for column in range(-width-90*(row%2),width,180):
            left,right=max(column,-width),min(column+180,width)
            top=bottom+78
            depth=30+(column//90+row*3)%7
            # Front, four sloped edges and a top surface. Intersect the
            # ground on the first course so uneven floors leave no seam.
            vertices=[]
            for inset,d in ((0,-20),(6,depth)):
                for u,h in ((left+inset,bottom+inset),(left+inset,top-inset),
                            (right-inset,top-inset),(right-inset,bottom+inset)):
                    vertices.append((x-d*dx-u*dy,y-d*dy+u*dx,z+h))
            vertices.extend((x+40*dx-u*dy,y+40*dy+u*dx,z+top) for u in (left,right))
            yield vertices, ((4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7),(1,8,9,2))


def ports(area,key):
    # EdgeMarker rotations are often identical on all four sides. Project
    # the marker onto the nearest exposed sector face instead.
    cells=area.cells[key]
    faces=[]
    for x,y in sorted(cells):
        for side,(dx,dy) in enumerate(((1,0),(0,1),(-1,0),(0,-1))):
            if (x+dx,y+dy) not in cells:
                faces.append((side,2*x+1+dx,2*y+1+dy))
    for name,(x,y,_),_ in area.edges[key]:
        side,u,v=min(faces,key=lambda f:(360*f[1]-x)**2+(360*f[2]-y)**2)
        # Even-width doors straddle two sectors. Project their centre
        # onto the sector corner shared by both exposed faces.
        if name.startswith(("EdgeMarker2","EdgeMarker4")):
            if side%2==0:v+=1 if y>360*v else -1
            else:u+=1 if x>360*u else -1
        if name.startswith("EdgeMarker4"):
            # Four-wide openings can be tagged a whole sector off-centre.
            span=[cell[0 if side%2 else 1] for cell in cells]
            if max(span)-min(span)==3:
                if side%2:u=2*min(span)+4
                else:v=2*min(span)+4
        yield Port(name,side,u,v)


def assemble(area,source,*,entry=None,seed=0):
    """Join unique source groups. Never duplicate a quest actor or script trigger."""
    require(area.tiled,"Expected a template sheet")
    banks=source.banks(area.world)
    tags={k:{s[10:] for s in values} for k,values in area.tags.items()}
    starts={s.room for s in area.starts}
    defaults={s.room for s in area.starts if s.default}
    keys=[k for k in tags if tags[k] and 'Ignore' not in tags[k] and area.edges[k]]
    require(keys,"No connectable rooms in "+area.world)
    keys=keys[seed%len(keys):]+keys[:seed%len(keys)]
    chains=sorted({s for k in keys for s in tags[k] if s.startswith("Chain")},
                  key=lambda s:int(s[5:]))
    origins=set(chains[:1] or ["Origin","Outside","Up"])
    suffix=area.location.partition("_")[2]
    if "Outside" in {tag for k in keys for tag in tags[k]}:
        origins={"Up" if suffix.isdigit() and int(suffix)%2 else "Outside"}
    roots=[k for k in keys if tags[k]&origins]
    if entry is not None:
        roots=[entry]
    require(roots and all(k in keys for k in roots),"No entry room in "+area.world)
    ends={"Exit","Goal","Down"}
    by_kind=defaultdict(list)
    variants={}
    for k in keys:
        edges=tuple(ports(area,k))
        footprint=area.room_plan(k)
        for turn in range(4):
            rot=Room(0,0,1,1,turn,0,0)
            points=[rot.rotate(2*r.left+1,2*r.bottom+1) for r in footprint]
            rotated=tuple(Port(e.kind,(e.side+turn)%4,*rot.rotate(e.x,e.y)) for e in edges)
            missing=0
            for x,y in area.cells[k]:
                base=4*((y+50)*100+x+50)
                if base+turn not in banks and any(base+i in banks for i in (1,2,3)):missing+=1
            variants[k,turn]=(points,rotated,missing)
            for j,e in enumerate(rotated):
                by_kind[e.kind,(e.side+2)%4].append((k,turn,j))

    def place(state,k,turn,slot=-1,index=-1):
        poses,taken,used,front,links,cost=state
        points,edges,penalty=variants[k,turn]
        x=y=0
        if slot>=0:
            a,b=front[slot],edges[index]
            x,y=a.x-b.x,a.y-b.y
            if x%2 or y%2:return
        cells={(u+x,v+y) for u,v in points}
        if not cells.isdisjoint(taken):return
        if any(abs(i)>83 for cell in cells for i in cell):return
        rest=front[:slot]+front[slot+1:] if slot>=0 else front
        if slot>=0:links=links+(front[slot],)
        rest+=tuple(Port(e.kind,e.side,e.x+x,e.y+y) for j,e in enumerate(edges) if j!=index)
        occupied=taken|cells
        return (poses+((k,turn,x//2,y//2),),occupied,used|{k},rest,links,cost+penalty)

    def extend(states,accept):
        for state in states:
            for slot in reversed(range(len(state[3]))):
                edge=state[3][slot]
                for k,t,i in by_kind[edge.kind,edge.side]:
                    if k not in state[2] and accept(k):
                        result=place(state,k,t,slot,i)
                        if result:yield result

    def rank(s):
        blocked=sum((e.x+(1,0,-1,0)[e.side],e.y+(0,1,0,-1)[e.side]) in s[1] for e in s[3])
        return (not bool(s[2]&starts),not bool(s[2]&defaults),blocked,s[5],
                -len(s[2]&starts),len(s[3]),len(s[0]))

    def best(it):
        # Keep alternative room shapes in play when a later turn blocks a chain.
        ordered=sorted(it,key=rank)
        distinct={}
        for state in ordered:
            signature=tuple(sorted(port.kind for port in state[3]))
            distinct.setdefault(signature,state)
            if len(distinct)>=24:break
        chosen=sorted(distinct.values(),key=rank)[:16]
        seen={s[0] for s in chosen}
        return chosen+[s for s in ordered if s[0] not in seen][:16]

    empty=((),set(),set(),(),(),0)
    states=best(s for k in roots for t in range(4) if (s:=place(empty,k,t)))
    require(states,"No entry within collision bounds in "+area.world)
    missing=[]
    targets=chains[1:] if chains else []
    # Reserve a bridge into an exit whose markers are otherwise unreachable.
    exit_ports={e[0] for k in keys if tags[k]&ends for e in area.edges[k]}
    if len(targets)>1:
        suppliers=[role for role in targets if any(role in tags[k] and
                   any(e[0] in exit_ports for e in area.edges[k]) for k in keys)]
        if len(suppliers)==1:
            targets.remove(suppliers[0])
            targets.append(suppliers[0])
    if suffix in ("rondo","kerriel") and suffix.title() in {tag for k in keys for tag in tags[k]}:
        # The tagged connector joins an origin to its specific destination.
        targets=(["Norm","Norm"] if suffix=="rondo" else [])+[suffix.title()]
        ends={"Terminator"}
        keys_with_exit={area.owners.get((int(pos[0]//720),int(pos[1]//720)))
                        for kind,pos,_,v in area.rows if
                        (suffix=="rondo" and kind=="PortalHurt") or
                        (suffix=="kerriel" and kind=="Player1" and v.get("from")=="kerriel")}
        for k in keys:
            if k not in keys_with_exit:tags[k].discard("Terminator")
    elif suffix in ("katne","katnn","katone"):
        targets=["Norm","Norm","EPlus"]
        ends={"Terminator"}
        for k in keys:
            if k not in starts:tags[k].discard("Terminator")
    elif not chains:
        middle=next((s for s in ("Main","Norm","EPlus") if any(s in tags[k] for k in keys)),None)
        if middle:targets=[middle]*3
    # Chain numbers are preferences. In particular, a higher numbered
    # connector can be the only way out of the origin room.
    while targets:
        role=targets.pop(0)
        options=best(extend(states,lambda k:role in tags[k]))
        if not options:
            for other in targets:
                options=best(extend(states,lambda k:other in tags[k]))
                if options:
                    targets.remove(other)
                    targets.append(role)
                    break
        if options:
            states=options
            continue
        if role.startswith("Chain"):missing.append(role)
    for role in missing.copy()+["exit"]:
        def wanted(k):
            return bool(tags[k]&ends) if role=="exit" else role in tags[k]
        options=best(extend(states,wanted))
        if not options:
            bridges=states
            for _ in range(3):
                bridges=best(extend(bridges,lambda k:len(area.edges[k])>1 and not tags[k]&ends))
                if not bridges:break
                options=best(extend(bridges,wanted))
                if options:break
        if options:
            states=options
            if role in missing:missing.remove(role)
        elif role=="exit":missing.append(role)

    # A side branch can carry the only way back from another zone. Reserve
    # its connector before sealing spare openings with ordinary terminators.
    for key in sorted(starts):
        if not any(s.room==key and s.origin and not s.origin.startswith("!!!") for s in area.starts):
            continue
        if any(key in state[2] for state in states):continue
        if "Norm" in tags[key]:
            options=best(extend(states,lambda k:k==key))
            if options:states=options

    def finish(state):
        while True:
            following=next(extend([state],lambda k:len(area.edges[k])==1 and
                                  bool(tags[k]&{"Terminator","Exit","Goal","Down"})),None)
            if following is None:return state
            state=following
    def final_rank(state):
        return (not bool(state[2]&starts),len(state[3]),state[5],rank(state))
    state=min(map(finish,states),key=final_rank)
    # Some sockets require an intermediate hallway before a cap will fit.
    while state[3]:
        bridges=[state]
        for _ in range(3):
            bridges=best(extend(bridges,lambda k:len(area.edges[k])>1 and
                                not tags[k]&ends and not tags[k]&origins))
            better=min(map(finish,bridges),key=final_rank,default=state)
            if len(better[3])<len(state[3]):
                state=better
                break
        else:break
    poses,_,used,front,links,_=state
    transforms=[]
    fallbacks=[]
    for key,turn,dx,dy in poses:
        for room in area.room_plan(key,turn,dx,dy):
            base=4*((room.bottom+50)*100+room.left+50)
            available=[i for i in range(4) if base+i in banks]
            if available and turn not in available:
                if available!=[0]:fallbacks.append((base//4,turn,available[0]))
                room=replace(room,bank_turn=available[0])
            transforms.append(room)
    if not used&starts:missing.append("player")
    return Layout(tuple(transforms),poses,links,front,tuple(missing),tuple(fallbacks))
