"""Tree geometry and prerequisite references verified against both supported layouts."""
# ID, spell flag, x, y, parent, internal label. n indices identify original records.
SKILL_END=230
MAX_NODES=47
MAX_Y=1480
AUTO_Y=(25,122,219,306,404,501,598,686,776,*range(864,MAX_Y+1,88))
TREES={
    'warrior':[
        [60, 1, 17, 24, '', 'Blunt'],
        [61, 1, 237, 24, '', 'Slashing'],
        [131072, 0, 17, 121, 'n0', 'Slam'],
        [16, 0, 127, 121, 'either', 'BindWound'],
        [2, 1, 237, 121, 'n1', 'dodge'],
        [64, 0, 17, 209, 'n2', 'Endurance'],
        [49, 1, 127, 209, 'n3', 'bash'],
        [53, 1, 237, 209, 'n4', 'criticalhit'],
        [38, 1, 68, 306, 'n5', 'groundpound'],
        [262144, 0, 178, 306, 'n7', 'DualWield'],
        [35, 1, 17, 394, 'n5', 'charge'],
        [62, 1, 127, 394, 'n6', 'strongstance'],
        [64, 1, 17, 482, 'n10', 'stunningstrike'],
        [41, 1, 237, 482, 'n7', 'cyclone'],
        [63, 1, 17, 570, 'n12', 'naturalresistance'],
        [51, 1, 127, 570, 'n11', 'ancestralcall'],
        [9, 1, 237, 570, 'n13', 'riposte'],
    ],
    'cleric':[
        [60, 1, 127, 25, '', 'Blunt'],
        [16, 1, 17, 121, 'n0', 'holystrike'],
        [64, 0, 237, 121, 'n0', 'Endurance'],
        [34, 1, 17, 218, 'n1', 'shieldbash'],
        [55, 1, 127, 218, 'n1', 'healing'],
        [54, 1, 237, 218, 'n2', 'holyshield'],
        [10, 1, 127, 306, 'n4', 'blessed'],
        [15, 1, 237, 306, 'n5', 'undeadshield'],
        [17, 1, 17, 394, 'n3', 'hammerofwrath'],
        [20, 1, 127, 394, 'n6', 'blindinglight'],
        [21, 1, 237, 394, 'n7', 'repulseundead'],
        [31, 1, 17, 491, 'n9', 'clericroot'],
        [39, 1, 127, 491, 'n9', 'convertenemy'],
        [22, 1, 237, 491, 'n10', 'dismissundead'],
        [70, 1, 17, 579, 'n11', 'unspokenword'],
        [69, 1, 127, 579, 'n12', 'retribution'],
        [68, 1, 237, 579, 'n13', 'resurrect'],
    ],
    'shadowKnight':[
        [60, 1, 17, 25, '', 'Blunt'],
        [61, 1, 237, 25, '', 'Slashing'],
        [4, 1, 17, 122, 'n0', 'diseasebolt'],
        [16, 0, 127, 122, 'either', 'BindWound'],
        [59, 1, 237, 122, 'n1', 'lifetap'],
        [6, 1, 17, 219, 'n2', 'diseasetrail'],
        [64, 0, 127, 219, 'n3', 'Endurance'],
        [36, 1, 237, 219, 'n4', 'darkness'],
        [67, 1, 126, 306, 'n6', 'shadowstep'],
        [5, 1, 17, 404, 'n5', 'diseaseshield'],
        [9, 1, 127, 404, 'n8', 'riposte'],
        [11, 1, 237, 404, 'n7', 'summonskeleton'],
        [49, 1, 17, 501, 'n9', 'bash'],
        [40, 1, 127, 501, 'n10', 'convertundead'],
        [97, 1, 72, 598, 'n12', 'diseaseblade'],
        [91, 1, 237, 598, 'n11', 'raisearmy'],
        [42, 1, 72, 686, 'n14', 'harmtouch'],
    ],
    'ranger':[
        [60, 1, 17, 24, '', 'Blunt'],
        [48, 1, 126, 24, '', 'archery'],
        [61, 1, 235, 24, '', 'Slashing'],
        [33, 1, 17, 121, 'n0', 'rangercriticalhit'],
        [46, 1, 126, 121, 'n1', 'multifire'],
        [64, 0, 235, 121, 'n1', 'Endurance'],
        [75, 1, 126, 218, 'n4', 'summonarrows'],
        [44, 1, 76, 315, 'n6', 'coldarrow'],
        [43, 1, 175, 315, 'n6', 'firearrow'],
        [19, 1, 17, 412, 'n3', 'regeneration'],
        [32, 1, 235, 412, 'n5', 'rangerroot'],
        [45, 1, 76, 509, 'n7', 'poisonarrow'],
        [47, 1, 175, 509, 'n8', 'explodearrow'],
        [50, 1, 17, 606, 'n9', 'minorhealing'],
        [74, 1, 126, 606, 'n11', 'lightquiver'],
        [262144, 0, 235, 606, 'n10', 'DualWield'],
        [93, 1, 126, 694, 'n14', 'penetratingarrows'],
    ],
    'wizard':[
        [60, 1, 127, 25, '', 'Blunt'],
        [23, 1, 17, 121, 'either', 'shockoffrost'],
        [512, 0, 127, 121, 'either', 'Meditation'],
        [37, 1, 235, 121, 'either', 'shock'],
        [58, 1, 17, 209, 'n1', 'froststorm'],
        [64, 0, 127, 209, 'n2', 'Endurance'],
        [1, 1, 235, 209, 'n3', 'wizardbeam'],
        [16, 0, 77, 306, 'n5', 'BindWound'],
        [92, 1, 176, 306, 'n5', 'battlemage'],
        [96, 1, 17, 406, 'n4', 'frostarmor'],
        [57, 1, 127, 406, 'n4', 'shockoffire'],
        [12, 1, 235, 406, 'n6', 'lightningweapons'],
        [8, 1, 77, 503, 'n10', 'fireflares'],
        [7, 1, 176, 503, 'n10', 'firestorm'],
        [14, 1, 17, 591, 'n9', 'coldweapons'],
        [52, 1, 235, 591, 'n11', 'root'],
        [13, 1, 77, 679, 'n12', 'fireweapons'],
        [18, 1, 176, 679, 'n13', 'coneoffire'],
        [56, 1, 17, 776, 'n14', 'coneoffrost'],
        [95, 1, 126, 776, 'n16', 'waveofflame'],
    ],
    'berserker':[
        [60, 1, 17, 25, '', 'Blunt'],
        [61, 1, 126, 25, '', 'Slashing'],
        [79, 1, 236, 25, '', 'throwing'],
        [76, 1, 126, 122, 'n1', 'roar'],
        [72, 1, 236, 122, 'n2', 'summonaxe'],
        [64, 0, 17, 219, 'n0', 'Endurance'],
        [78, 1, 126, 219, 'n3', 'bloodlust'],
        [98, 1, 236, 219, 'n4', 'fireaxe'],
        [81, 1, 17, 316, 'n5', 'berserkercriticalhit'],
        [83, 1, 126, 316, 'n5', 'berserkerdodge'],
        [82, 1, 17, 413, 'n8', 'berserkerriposte'],
        [71, 1, 126, 413, 'n9', 'berserkerrage'],
        [73, 1, 236, 413, 'n7', 'axebandolier'],
        [16, 0, 17, 510, 'n10', 'BindWound'],
        [262144, 0, 126, 510, 'n11', 'DualWield'],
        [99, 1, 236, 510, 'n12', 'coldaxe'],
        [84, 1, 126, 607, 'n14', 'berserkercyclone'],
        [77, 1, 236, 607, 'n14', 'battlecry'],
    ],
    'shaman':[
        [60, 1, 17, 25, '', 'Blunt'],
        [61, 1, 237, 25, '', 'Slashing'],
        [89, 1, 17, 122, 'n0', 'poisonbolt'],
        [512, 0, 127, 122, 'n0', 'Meditation'],
        [88, 1, 237, 122, 'n1', 'drowsy'],
        [87, 1, 17, 210, 'n2', 'tagarsinsects'],
        [64, 0, 127, 210, 'n3', 'Endurance'],
        [86, 1, 237, 210, 'n4', 'shamanhealing'],
        [26, 1, 17, 307, 'n5', 'poisonweapons'],
        [90, 1, 127, 307, 'n5', 'summonbadger'],
        [94, 1, 237, 307, 'n7', 'spiritshield'],
        [80, 1, 17, 395, 'n8', 'pusstorm'],
        [16, 0, 127, 395, 'n9', 'BindWound'],
        [65, 1, 237, 395, 'n10', 'giantgrowth'],
        [66, 1, 17, 483, 'n11', 'planarwind'],
        [85, 1, 237, 483, 'n13', 'shamanroot'],
    ],
}

LEVELS={
    'warrior':[1, 1, 3, 3, 5, 5, 5, 8, 15, 10, 15, 10, 19, 10, 24, 20, 15],
    'cleric':[1, 1, 5, 5, 8, 8, 8, 10, 10, 10, 15, 20, 15, 25, 25, 25, 25],
    'shadowKnight':[1, 1, 3, 5, 5, 8, 8, 10, 12, 10, 15, 15, 15, 20, 22, 30, 25],
    'ranger':[1, 1, 1, 10, 3, 8, 4, 5, 10, 15, 12, 15, 20, 20, 21, 20, 25],
    'wizard':[1, 1, 3, 5, 8, 8, 10, 10, 13, 9, 15, 12, 18, 20, 15, 23, 20, 28, 25, 29],
    'berserker':[1, 1, 1, 3, 5, 8, 8, 10, 10, 12, 15, 15, 20, 17, 17, 25, 20, 25],
    'shaman':[1, 1, 1, 5, 3, 8, 9, 10, 14, 15, 16, 19, 20, 21, 24, 26],
}

# Class keys, rather than catalogue iteration order, determine the game
# tables, native donor addresses and saved class assignments.
CLASS_IDS=('warrior','cleric','shadowKnight','ranger','wizard','berserker','shaman')

# Imported native spell references preserve the donor's level and behaviour.
# Spell IDs and native ability masks occupy separate namespaces.
DONORS={230+20*j+i:node for j,job in enumerate(CLASS_IDS)
        for i,node in enumerate(TREES[job])}


# 7 marks unassigned skills. Eight extension pages fit after the pet bank.
CLASS_END=256
def class_map(packs):
    result={};seen=set()
    for pack in packs:
        for c in pack.get('classes',[]):
            if not isinstance(c,dict) or c.get('base') not in CLASS_IDS:raise ValueError('Unknown compatibility class')
            slot=c.get('slot');key=c.get('id')
            if type(slot)!=int or not 8<=slot<CLASS_END or slot in seen or not isinstance(key,str) or key in result:
                raise ValueError('Duplicate class ID or invalid class slot (8-255)')
            seen.add(slot)
            result[key]=(slot,c['base'])
    return result


def specialization_map(packs):
    packs=list(packs)
    classes=class_map(packs)
    result={}
    used=set()
    for pack in packs:
        entries=pack.get('specializations',[])
        if type(entries)!=list:raise ValueError('Expected a specialization list')
        for spec in entries:
            if type(spec)!=dict or set(spec)-{'slot','class','displayName','description','id'}:
                raise ValueError('Invalid specialization definition')
            key,slot,owner=spec.get('id'),spec.get('slot'),spec.get('class')
            if not isinstance(key,str) or not key.startswith(pack['id']+'.') or key in classes or key in result:
                raise ValueError('Invalid or duplicate specialization ID')
            if type(slot)!=int or not 1<=slot<=255 or slot in used:
                raise ValueError('Use a unique specialization slot from 1 to 255')
            if not isinstance(owner,str) or owner not in CLASS_IDS and owner not in classes:
                raise ValueError(f'{key} needs an installed class')
            if owner in classes and not owner.startswith(pack['id']+'.') and owner.split('.')[0] not in pack['requires']:
                raise ValueError(f'{key} requires the pack owning {owner}')
            used.add(slot)
            result[key]=(CLASS_END+slot,owner)
    return result


def assignments(value,classes=None,specs=None):
    if value=='none':return ()
    ids=CLASS_IDS+tuple(classes or ())
    if value=='all':
        return ids
    ids+=tuple(specs or ())
    keys=value if isinstance(value,list) else [value]
    if not keys or any(not isinstance(k,str) or k not in ids for k in keys):
        raise ValueError('Choose at least one registered class ID or All classes')
    if len(set(keys))!=len(keys):
        raise ValueError('Duplicate skill class ID')
    return tuple(k for k in ids if k in keys)


# 0 is unrestricted, 1 is the original either-mastery rule, and
# single prerequisites use source + 2. Extended records append source IDs.
ANY_PARENT,ALL_PARENTS,GROUPED_PARENTS=372,373,374
GROUP_STRIDE=512  # Low bits hold the source ID, group zero means individually required.


def layout(packs):
    skills={}
    edits={}
    packs=list(packs)
    classes=class_map(packs)
    specs=specialization_map(packs)
    for pack in packs:
        for skill in pack.get('skills',[]):
            jobs=assignments(skill['tree'],classes,specs)
            if any(j in specs and not j.startswith(pack['id']+'.') for j in jobs):
                raise ValueError('Place shared skills from the pack that owns the specialization')
            skills[skill['slot']]=jobs
        changes=pack.get('skillTrees',{})
        if type(changes)!=dict:raise ValueError('Expected skillTrees object')
        for job,values in changes.items():
            if job not in TREES and job not in classes and job not in specs or type(values)!=dict:raise ValueError('Unknown tree '+job)
            if job in specs and not job.startswith(pack['id']+'.'):
                raise ValueError('Edit a specialization in its owning pack')
            dest=edits.setdefault(job,{})
            for key,edit in values.items():
                if key in dest or type(edit)!=dict or set(edit)-{'x','y','parent','replace','match','groups','removed'}:
                    raise ValueError(f'{job} conflicting or invalid edit for {key}')
                dest[key]=edit
    # A tree placement can borrow a skill without editing the source pack.
    # For native trees require an explicit dependency on the skill owner.
    owners={'s'+str(s['slot']):p['id'] for p in packs for s in p.get('skills',[])}
    for p in packs:
        for name,changes in p.get('skillTrees',{}).items():
            if name in specs:
                for key in changes:
                    if key in owners and owners[key]!=p['id'] and owners[key] not in p.get('requires',{}):
                        raise ValueError(f'{name} requires the pack owning {key}')
            if name not in TREES:continue
            for key in changes:
                if key in owners and owners[key] in p.get('requires',{}):
                    slot=int(key[1:])
                    if name not in skills[slot]:skills[slot]+=(name,)
    for name in (*classes,*specs):
        for key in edits.get(name,{}):
            if key.startswith('s') and key[1:].isdigit() and int(key[1:]) in skills:
                slot=int(key[1:])
                if name not in skills[slot]:skills[slot]+= (name,)
    if not specs and not classes and not edits and all(jobs==('wizard',) for jobs in skills.values()) and len(skills)<=2:
        return []  # Preserve published Nova identity and original auto placement.
    # A parked slot stays in the skill table to preserve later IDs.
    rows=[(7,slot,0,0,0) for slot,jobs in sorted(skills.items()) if not jobs]
    for index,job in [*enumerate(CLASS_IDS),*sorted((i,key) for key,(i,_) in {**classes,**specs}.items())]:
        original=() if job in specs else TREES[classes[job][1] if job in classes else job]
        changes=dict(edits.get(job,{}))
        added=['s'+str(slot) for slot in sorted(skills) if job in skills[slot]]
        added.extend('a'+str(i) for i in DONORS if 'a'+str(i) in changes)
        if not added and not changes and job not in classes and job not in specs:continue
        nodes={'n'+str(i):[x,y,p] for i,(_,_,x,y,p,_) in enumerate(original)}
        for key,edit in list(changes.items()):
            if 'removed' not in edit:continue
            if key not in nodes or edit.get('removed') is not True or len(edit)!=1:
                raise ValueError(f'{job} invalid removed node {key}')
            del nodes[key],changes[key]
        if not nodes and not added:raise ValueError(f'{job} needs at least one skill')
        redirects={}
        for key in added:
            target=changes.get(key,{}).get('replace','')
            if not isinstance(target,str) or target and (target not in nodes or target in changes or not target.startswith('n')):
                raise ValueError(f'{job} invalid or already edited replacement for {key}')
            if target:redirects[target]=key
            nodes[key]=nodes.pop(target) if target else [None,None,'']
        native_ids=[tuple((original[int(k[1:])] if k.startswith('n') else DONORS[int(k[1:])])[:2])
                    for k in nodes if k.startswith('a') or k.startswith('n')]
        if len(set(native_ids))!=len(native_ids):raise ValueError(f'{job} already has this ability')
        for key,edit in changes.items():
            if key not in nodes or 'replace' in edit and key not in added or ('x' in edit)!=('y' in edit):
                raise ValueError(f'{job} unknown or invalid node {key}')
            if 'x' in edit:
                x,y=edit['x'],edit['y']
                if type(x)!=int or type(y)!=int or not 17<=x<=237 or not 24<=y<=MAX_Y:
                    raise ValueError(f'{job} invalid placement for {key}')
                nodes[key][:2]=[x,y]
            if 'match' in edit and (not isinstance(edit.get('parent'),list) or edit['match'] not in ('any','all','grouped')):
                raise ValueError(f'{job} invalid prerequisite rule for {key}')
            if 'groups' in edit or edit.get('match')=='grouped':
                groups=edit.get('groups')
                if (edit.get('match')!='grouped' or type(groups)!=dict or
                    any(k not in edit['parent'] or type(g)!=int or not 1<=g<MAX_NODES for k,g in groups.items())):
                    raise ValueError(f'{job} invalid prerequisite groups for {key}')
            if 'parent' in edit:
                p=edit['parent']
                if isinstance(p,list):
                    if not 1<=len(p)<MAX_NODES or any(not isinstance(k,str) or not k for k in p):
                        raise ValueError(f'{job} invalid prerequisites for {key}')
                elif not isinstance(p,str) or p=='either':
                    raise ValueError(f'{job} invalid prerequisite for {key}')
                nodes[key][2]=p
        for key,(x,y,parent) in nodes.items():
            def free(a,b):
                return all(k==key or u is None or abs(a-u)>=60 or abs(b-v)>=78 for k,(u,v,_) in nodes.items())
            if x is None:
                pos=next(((a,b) for b in AUTO_Y for a in (17,235,126,237) if free(a,b)),None)
                if not pos:raise ValueError(f'{job} needs a free position for {key}')
                x,y=nodes[key][:2]=pos
            if not free(x,y):raise ValueError(f'{job} overlap at {key}')
        inherited={}
        links={}
        for key,(x,y,parent) in sorted(nodes.items(),key=lambda item:item[1][1]):
            if parent=='either':
                roots=['n'+str(i) for i,n in enumerate(original) if n[0] in (60,61) and ("n"+str(i) in nodes or "n"+str(i) in redirects)]
                if not roots:parent=''
                elif len(roots)==1:parent=redirects.get(roots[0],roots[0])
                elif any(root in redirects for root in roots):parent=roots
                elif any(nodes[root][1]+78>y for root in roots):
                    raise ValueError(f'{job} weapon mastery must be above {key}')
            if isinstance(parent,list):
                refs=[redirects.get(p,p) for p in parent]
                if len(set(refs))!=len(refs):raise ValueError(f'{job} duplicate prerequisite for {key}')
            else:
                parent=redirects.get(parent,parent)
                refs=[] if parent in ('','either') else [parent]

            for p in refs:
                if p not in nodes:raise ValueError(f'{job} unknown prerequisite {p} for {key}')
                if nodes[p][1]+78>y:raise ValueError(f'{job} prerequisite {p} must be above {key}')
            if isinstance(parent,list):
                mode=ALL_PARENTS if changes.get(key,{}).get('match')=='all' else ANY_PARENT
                edit=changes.get(key,{})
                if edit.get('match')=='grouped':
                    pairs=sorted((int(k[1:]),edit['groups'].get(p,0)) for p,k in zip(parent,refs))
                    link=(GROUPED_PARENTS,*(g*GROUP_STRIDE+k for k,g in pairs))
                else:
                    link=(mode,*sorted(int(k[1:]) for k in refs))
            else:
                link=(int(parent[1:])+2 if refs else int(parent=='either'),)
            # Only ancestors common to every alternative are guaranteed.
            clauses={}
            for pos,ref in enumerate(refs):
                for other in refs:
                    if other in inherited[ref]:
                        raise ValueError(f'{job} {key} already requires {other} through {ref}')
                group=1 if link[0]==ANY_PARENT else link[pos+1]//GROUP_STRIDE if link[0]==GROUPED_PARENTS else 0
                clauses.setdefault(group or -pos-1,[]).append(inherited[ref]|{ref})
            inherited[key]=set().union(*(set.intersection(*paths) for paths in clauses.values()))
            links[key]=link
        # Preserve the original row order and gameplay fingerprint.
        for key,(x,y,_) in nodes.items():
            rows.append((index,int(key[1:]),x,y,*links[key]))
    return rows


def validate(rows,slots,bases=None,specs=None):
    bases=bases or {}
    specs=specs or {}  # virtual tree ID -> owning class slot
    for tree,job in specs.items():
        if not CLASS_END<tree<2*CLASS_END or job not in bases and not 0<=job<7:
            raise ValueError('Invalid specialization owner')
        native=TREES[bases[job] if job in bases else CLASS_IDS[job]]
        def ability(i):
            if i in DONORS:return tuple(DONORS[i][:2])
            if i in slots:return (i,1)
            if 0<=i<len(native):return tuple(native[i][:2])
            raise ValueError('Unknown skill')
        main={ability(i) for j,i,*_ in rows if j==job} or {tuple(n[:2]) for n in native}
        extra=[i for j,i,*_ in rows if j==tree]
        if any(i not in DONORS and i not in slots for i in extra):
            raise ValueError('Use a library skill in a specialization')
        spec={ability(i) for i in extra}
        if main & spec or len(spec)!=len(extra):
            raise ValueError('A specialization cannot repeat a skill from its base tree or itself')
        if sum(bool(kind) for _,kind in main|spec)>MAX_NODES:
            raise ValueError('Class and specialization together can hold up to 47 learned spells')
    bases={**bases,**{tree:bases[job] if job in bases else CLASS_IDS[job] for tree,job in specs.items()}}
    parked={i for j,i,*rest in rows if j==7 and rest==[0,0,0] and i in slots}
    if sum(j==7 for j,*_ in rows)!=len(parked):raise ValueError('Invalid unassigned skill')
    rows=[row for row in rows if row[0]!=7]
    used=set()
    for job,name in [*enumerate(CLASS_IDS),*bases.items()]:
        group={i:(x,y,p,refs) for j,i,x,y,p,*refs in rows if j==job}
        if job>=8 and not group:raise ValueError('Missing custom class tree')
        if len(group)>MAX_NODES:raise ValueError('A class tree can hold at most 47 nodes including originals. Replace an existing node or select another class.')
        for i,(x,y,p,refs) in group.items():
            if any(j<i and abs(x-u)<60 and abs(y-v)<78 for j,(u,v,_,_) in group.items()):
                raise ValueError(f'{name} overlapping skill nodes at {i}')
            if p==1 and not any(0<=k<len(TREES[name]) and
                    TREES[name][k][0] in (60,61) and v+78<=y for k,(_,v,_,_) in group.items()):
                raise ValueError('Missing weapon mastery prerequisite')
            if i in slots:used.add(i)
            elif i not in DONORS and not 0<=i<len(TREES[name]):raise ValueError('Invalid tree node')
            if p==GROUPED_PARENTS:
                if any(not 0<=v<GROUP_STRIDE*MAX_NODES for v in refs):raise ValueError('Invalid prerequisite group')
                refs=[v%GROUP_STRIDE for v in refs]
            if p in (ANY_PARENT,ALL_PARENTS,GROUPED_PARENTS):
                if not refs or refs!=sorted(set(refs)):raise ValueError('Invalid prerequisite list')
            elif refs or not 0<=p<ANY_PARENT:raise ValueError('Invalid prerequisite encoding')
            elif p>=2:refs=[p-2]
            if not (17<=x<=237 and 24<=y<=MAX_Y and all(k in group and group[k][1]+78<=y for k in refs)):
                raise ValueError('Invalid tree position or link')
    if (rows or parked) and used!=slots-parked:raise ValueError('Missing class assignment')
    if len({(j,i) for j,i,*_ in rows if 0<=j<len(CLASS_IDS) or j in bases})!=len(rows):raise ValueError('Invalid or duplicate tree record')
