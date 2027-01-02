"""Convert the running game's page stream to atomic generations of individual save files."""
import hashlib, struct
import os, sys, time, json, contextlib, re, shutil, tempfile
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import mcformat as mc
import rta_content

# Container format only. Guest slot bytes and disc-specific filenames stay intact.
FORMAT = b'1'
BACKUP = 'before-v1'


def generation_format(directory):
    try:
        with (directory / 'format').open('rb') as stream:
            if stream.read(2) != FORMAT:
                raise ValueError('Unsupported save format. Update Champions Reborn before loading or saving.')
    except FileNotFoundError:
        return 0  # original unversioned index.json
    return 1


# Native attribute indices for masks 16, 64, 512, 131072 and 262144.
# Both discs use the first matching table entry. A foreign passive uses
# the reserved index 40 + mask index when importAbility finds no entry.
MASKS=(16,64,512,131072,262144)
PASSIVES=((4,3,42,2,5),(5,4,6,43,44),(4,3,5,43,2),(40,4,42,43,3),
          (2,5,6,43,44),(2,1,3,43,0),(2,1,3,43,0))


# The last four bytes of a hero already carry the Reborn class marker.
# A specialized hero stores both identities in that same word (SP, slot, job).
CLASS_OFFSET = 19500
SPECIALIZATION_TAG = 0x53500000


def specialization(hero):
    value, = struct.unpack_from('<I', hero, CLASS_OFFSET)
    return (value >> 8) & 255 if value & 0xffff0000 == SPECIALIZATION_TAG else 0


def refund_plan(gameplay,digest,directory=None):
    if not gameplay:return {}
    if hashlib.sha256(gameplay.encode('ascii')).hexdigest()!=digest:
        raise ValueError('Cannot verify skill assignments for this save.')
    trees=rta_content.trees
    previous=[]
    retired=None
    if directory and (directory/'content.json').exists():
        old=json.loads((directory/'content.json').read_bytes())['gameplay']
        if old!=digest:
            previous=rta_content.OLD_DONORS.get(old,[])
            if rta_content.RELEASE_HASH is not None:
                retired=rta_content.SAVE_RETIREMENTS.get(old)
            else:
                history=rta_content.release_history(Path(__file__).resolve().parents[2]/'Content')
                source=history.get(old)
                cached=directory.parent.parent/'ContentCache'/('official-'+old+'.bin')
                if source is None and cached.is_file() and cached.stat().st_size<=rta_content.PACK_LIMIT:
                    data=cached.read_bytes()
                    if hashlib.sha256(data).hexdigest()==old:
                        source=data.decode('ascii')
                if source is not None:
                    previous=rta_content.donor_sources(source)
                    retired=rta_content.retirement(source,gameplay)
    branches={}
    profiles={}
    specs={}
    custom=set()
    active_spells=set()
    for row in gameplay.partition('~')[2].split(';'):
        if not row or row.startswith('o,'):continue
        fields=row.split(',')
        if fields[0]=='c':
            profiles[int(fields[1])]=rta_content.parse_class(row.encode('ascii'))
        elif fields[0]=='z':
            slot,job,level=map(int,fields[1:4])
            specs[slot]=(job,level)
        elif fields[0]=='t':
            branches.setdefault(int(fields[1]),set()).add(int(fields[2]))
        else:
            custom.add(int(fields[3]))
            if int(fields[2]) not in (3,5,6,7,8,10):active_spells.add(int(fields[3]))
    result={}
    for job,name in [*enumerate(trees.CLASS_IDS),*((i,c['base']) for i,c in profiles.items() if i>=8)]:
        base=trees.CLASS_IDS.index(name)
        native=trees.TREES[name]
        def identity(src):
            if 102<=src<230:return (src,1)
            return tuple((native[src] if src<102 else trees.DONORS[src])[:2])
        pool={identity(i) for i in range(len(native))}|{identity(i) for i in custom}
        # Include native donations from current and previous specialization
        # trees. Each hero can retain only their base and chosen tree.
        choices=[slot for slot,(owner,_) in specs.items() if owner==job]
        for slot in choices:
            pool.update(identity(i) for i in branches.get(256+slot,()))
        pool.update(identity(i) for j,i in previous if (j==job or j-256 in choices) and not 102<=i<230)
        active={identity(i) for i in branches.get(job,range(len(native)))}
        if not branches and job==4:active.update(identity(i) for i in custom)
        starters={node[0] for node,level in zip(native,trees.LEVELS[name]) if level==1 and node[1]}
        if job in profiles:starters.add(profiles[job]['starter'])
        for slot in [0,*choices]:
            removed=pool-active
            if slot:
                removed.difference_update(identity(i) for i in branches[256+slot])
            elif not removed and job<8 and job not in profiles:continue
            spells={key for key,kind in removed if kind}
            attrs={239+PASSIVES[base][MASKS.index(key)] for key,kind in removed if not kind}
            # Removed specialization ranks already restore the derived allowance.
            # Never also credit them to the class point counter.
            if slot:
                old_nodes={identity(i) for j,i in previous if j==256+slot}
                result.setdefault('spec_ranks',{})[slot]=(
                    {key for key,kind in old_nodes if kind},
                    {239+PASSIVES[base][MASKS.index(key)] for key,kind in old_nodes if not kind})
            result[256+slot if slot else job]=(spells,attrs,starters)
    if specs:result['specializations']=specs
    if retired:result['retired']=retired
    if profiles:
        result['profiles']=profiles
        result['book']={j:p['starter'] for j,p in profiles.items()
                        if p['starter'] in active_spells or p['starter'] in rta_content.NATIVE_SKILLS}
    return result


def retire_items(hero,tags):
    # Keep the base, stack, affixes, socket contents and equipped indices.
    # Only clear the marker and the advanced ID stored in unused words.
    if not tags:return
    for group in range(3):
        bag=0x130+group*4616
        count,=struct.unpack_from('<I',hero,bag+4608)
        if count>64:raise ValueError('Invalid inventory count during official save upgrade.')
        for item in range(bag,bag+count*72,72):
            base,=struct.unpack_from('<I',hero,item)
            tag,=struct.unpack_from('<H',hero,item+42)
            if tag==0x5242 and (base,bytes(hero[item+36:item+52])) in tags:
                hero[item+42:item+44]=bytes(2)
            elif tag==0x5243 and (base,bytes(hero[item+40:item+44])) in tags:
                hero[item+40:item+44]=bytes(4)


def refund_slot(data,plan):
    """Build an in-memory card copy. Only a normal save publishes a new generation."""
    moves,tags,old_starters=plan.get('retired',({},(),{}))
    stride,count=struct.unpack_from('<HH',data,0x68) if len(data)==0x4bc78 else (0,0)
    if stride!=0x4c30 or not 1<=count<=4 or struct.unpack_from('<I',data,0x31c)[0]!=count:
        if moves or tags:raise ValueError('Unknown campaign layout. Cannot safely upgrade retired content.')
        return data
    out=bytearray(data)
    for seat in range(count):
        start=0x32e+seat*0x4c3e
        hero=memoryview(out)[start:start+stride]
        job=struct.unpack_from('<I',hero,80)[0]
        if not hero[0] or not hero[88]:continue
        tag=struct.unpack_from('<I',hero,CLASS_OFFSET)[0]
        slot=specialization(hero)
        if tag&0xffff0000==SPECIALIZATION_TAG and not slot:
            raise ValueError('Invalid specialization slot.')
        if tag>>8==0x434c53 or (slot and tag&255>=8):
            profile=plan.get('profiles',{}).get(tag&255)
            if not profile or tag&255<8 or rta_content.trees.CLASS_IDS.index(profile['base'])!=job:
                raise ValueError('Missing custom class. Restore the matching content pack.')
            job=tag&255
        elif slot and tag&255!=job:
            raise ValueError('Specialization belongs to another class.')
        retire_items(hero,tags)
        if slot:
            owner,level=plan.get('specializations',{}).get(slot,(None,None))
            if owner!=job or hero[88]<level or 256+slot not in plan:
                raise ValueError('Unavailable specialization. Restore the matching content pack.')
        tree=256+slot if slot else job
        if tree not in plan and not moves:continue
        spells,attrs,starters=plan.get(tree,(set(),set(),set()))
        spec_spells,spec_attrs=plan.get('spec_ranks',{}).get(slot,((),()))
        refund=0
        seen=set()
        kept=[]
        for at in range(0x4b08,0x4bc8,4):
            spell,rank=struct.unpack_from('<HH',hero,at)
            if spell==65535:break
            if not 1<=spell<230 or spell in seen or not 1<=rank<=20:
                raise ValueError('Invalid learned ranks. Cannot refund skill points safely.')
            seen.add(spell)
            target=moves.get(spell,spell)
            if not target or target in spells:
                free=spell==old_starters.get(job) if spell>=102 and moves else target in starters
                if spell not in spec_spells:refund+=rank-int(free)
            else:kept.append((target,rank))
        else:raise ValueError('Unterminated learned skill list.')
        if moves or len(kept)!=len(seen):
            for i,entry in enumerate(kept):
                struct.pack_into('<HH',hero,0x4b08+i*4,*entry)
            hero[0x4b08+4*len(kept):at]=b'\xff'*(4*(len(seen)-len(kept)))
        for at in range(0x4460,0x4460+8*104,104):
            spell=struct.unpack_from('<H',hero,at)[0]
            target=moves.get(spell,spell)
            if target!=spell and target and target not in spells:
                struct.pack_into('<H',hero,at,target)
            elif target in spells or (spell in moves and not target):
                hero[at-32:at+72]=bytes(32)+b'\xff\xff'+bytes(70)
        # Earlier custom classes learned their starting spell without a book
        # entry. Fill one free slot on the in-memory copy and respect later edits.
        starter=plan.get('book',{}).get(job)
        if starter and not hero[19499] and any(id==starter for id,_ in kept):
            book=[struct.unpack_from('<h',hero,0x4460+104*k)[0] for k in range(8)]
            if starter not in book and -1 in book:
                at=0x4460+104*book.index(-1)
                hero[at-32:at+72]=struct.pack('<32sII',b'newstyle',starter,1)+bytes(64)
            hero[19499]=1
        # Repair the old ID-only starter even if that build set the migration flag.
        if starter and any(id==starter for id,_ in kept):
            for at in range(0x4460,0x4460+8*104,104):
                if hero[at-32:at+8]==struct.pack('<32sII',b'',starter,1):
                    hero[at-32:at-23]=b'newstyle\0'
        for at in attrs:
            if 1<=hero[at]<=20:
                if at not in spec_attrs:refund+=hero[at]
                hero[at]=0
        if refund:
            points=struct.unpack_from('<i',hero,232)[0]
            if not 0<=points<=0x7fffffff-refund:raise ValueError('Invalid skill point balance.')
            struct.pack_into('<i',hero,232,points+refund)
    return bytes(out)


def load(root, generation=None, *, prefix=False):
    if root.name == 'Universal':
        import rta_library
        return rta_library.card(root, generation, prefix)
    index = root / 'current'
    items = []
    if generation is not None or index.exists():
        version = generation if generation is not None else index.read_text().strip()
        if not version.isdigit():
            raise ValueError('Bad generation')
        directory = root / version
        # A manual reset can leave only the pointer behind. Never silently
        # replace a damaged generation or ignore surviving backups.
        try:
            directory.lstat()
        except FileNotFoundError:
            if generation is not None or any(p.name.isdigit() for p in root.iterdir()):
                raise
            return mc.make_card(time.localtime(), items=[], prefix=prefix)
        generation_format(directory)
        rta_content.validate(directory, os.environ.get("RTA_CONTENT_HASH",""))
        plan=refund_plan(os.environ.get("RTA_CONTENT_V1"),os.environ.get("RTA_CONTENT_HASH"),directory)
        for i, (kind, name, size) in enumerate(json.loads((directory / 'index.json').read_text())):
            if kind == 'folder':
                items.append((kind, name))
            elif kind == 'file':
                data = (directory / f'{i:03}.sav').read_bytes()
                if len(data) != size:
                    raise ValueError('Incomplete save')
                if re.search(r'_slot[0-4]$',name):data=refund_slot(data,plan)
                items.append((kind, name, data))
            else:
                raise ValueError('Invalid save')
    return mc.make_card(time.localtime(), items=items, prefix=prefix)

def recover_copy(root, generation, destination):
    """Validate a retained generation and publish in a new, private directory."""
    if not re.fullmatch(r'[0-9]{19}', generation):
        raise ValueError('Expected a numbered save generation')
    if destination.resolve().is_relative_to(root.resolve()):
        raise ValueError('Recovery must be outside the original progress directory')
    if root.name == 'Universal':
        import rta_library
        return rta_library.recover(root, generation, destination)
    raw = load(root, generation)
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if mc.check_card('RTA', raw, items) or not items:
            raise ValueError('Empty or invalid save generation')
    check_slots(None, items)
    destination.mkdir(mode=0o700, exist_ok=False)
    return publish(destination, items)


def check_slots(root, items):
    # A valid filesystem can still contain an allocated slot whose character
    # pages were never written. Do not publish that as a new save. Allow an
    # unchanged pre-existing broken slot so other slots can still be saved.
    for kind, name, *payload in items:
        if kind != 'file' or not re.search(r'_slot[0-4]$', name):
            continue
        data = payload[0]
        if len(data) == 0x4bc78 and data[0x68:0x6c] != b'\xff' * 4 and data[0x31c:0x320] != b'\xff' * 4:
            continue
        if root is None:
            raise ValueError('Incomplete character slot')
        pointer = root / 'current'
        version = pointer.read_text().strip() if pointer.is_file() else ''
        folder = root / version
        if version.isdigit() and (folder / 'index.json').is_file():
            manifest = json.loads((folder / 'index.json').read_text())
            if any(path == name and (folder / f'{i:03}.sav').read_bytes() == data
                   for i, (_, path, _) in enumerate(manifest)):
                continue
        raise ValueError('Incomplete character slot, keeping previous progress')


def merge_completion(items, completion):
    # Update the active regional card without replacing existing options.
    if len(completion) != 1 + 0x2f8 or not completion[0] or completion[0] & ~0x38:
        raise ValueError('Invalid campaign completion')
    mask = completion[0]
    folder = '/BESLES-53039' if os.environ.get("RTA_LIBRARY_GAME")=="rta-eu-101" else '/BASLUS-20973'
    config = folder + folder
    for i, item in enumerate(items):
        if item[1] == config:
            if item[0] != 'file' or len(item[2]) != 0x2f8:
                raise ValueError('Invalid campaign settings')
            data = item[2]
            items[i] = ('file', config, bytes([data[0] | mask]) + data[1:])
            return
    if ('folder', folder) not in items:
        items.append(('folder', folder))
    # A first-time guest may have no card files. Seed local settings, with
    # only the earned completion flags in the progress word.
    items.append(('file', config, mask.to_bytes(4, 'little') + completion[5:]))


def durable_file(path, payload):
    with path.open("xb") as stream:
        stream.write(payload)
        stream.flush()
        os.fsync(stream.fileno())


def sync_folder(path):
    if os.name == "posix":
        # Some removable filesystems cannot sync directory handles.
        with contextlib.suppress(OSError):
            fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY)
            try:
                os.fsync(fd)
            finally:
                os.close(fd)


def migrate_original(root, destination, digest):
    """Explicit one-way copy. Never modify, merge or overwrite progression."""
    if os.environ.get('RTA_CONTENT_HASH'):
        raise ValueError("Expected an Original save source")
    extension = rta_content.extension(digest)
    version = (root/'current').read_text().strip()
    if not re.fullmatch('[0-9]{19}', version) or destination.resolve().is_relative_to(root.resolve()):
        raise ValueError('Invalid migration paths or generation')
    raw = load(root, version)
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if mc.check_card('RTA', raw, items) or not items:
            raise ValueError('Empty or invalid save generation')
    check_slots(None, items)
    destination.mkdir(mode=0o700, parents=True, exist_ok=False)
    return publish(destination, items, migration=extension)


def library_integrity(folder):
    # roster.txt is a derived menu view that prepare() can regenerate.
    names=["library.json","library.sha256","index.json","content.json","format"]
    names.extend(sorted(p.name for p in folder.glob("*.sav")))
    return json.dumps({name:hashlib.sha256((folder/name).read_bytes()).hexdigest()
                       for name in names},sort_keys=True).encode()


def publish(root, items, *, migration=None, library=None):
    if (root.name == 'Universal') != (library is not None):
        raise ValueError('Use the universal library writer for universal saves.')
    root.mkdir(parents=True, exist_ok=True)
    if migration and (root/'current').exists():
        raise ValueError("Migration requires fresh progression")
    previous = None
    marker = None
    if (root / 'current').exists():
        current = (root / 'current').read_text().strip()
        if not re.fullmatch(r'[0-9]{19}', current):
            raise ValueError('Bad generation')
        rta_content.validate(root/current, os.environ.get("RTA_CONTENT_HASH",""))
        # Retain the last original generation even after normal rotation.
        source=root/current/'content.json'
        if source.is_file() and os.environ.get('RTA_CONTENT_HASH'):
            old=json.loads(source.read_bytes())['gameplay']
            if old!=os.environ['RTA_CONTENT_HASH']:
                marker=root/('before-upgrade-'+old)
        if generation_format(root / current) == 0:
            # Validate the original before converting on the first successful write.
            # A reset with no surviving generations is still a fresh card.
            load(root, prefix=True)
            if (root / current).is_dir():
                previous = current
    version = str(time.time_ns())
    # A failed write must never leave a partial numbered generation.
    with tempfile.TemporaryDirectory(prefix=".saving-", dir=root) as temp:
        stage = Path(temp)
        folder = stage / version
        folder.mkdir()
        manifest = []
        for i, (kind, name, *data) in enumerate(items):
            if data:
                durable_file(folder / f'{i:03}.sav', data[0])
            manifest.append([kind, name, len(data[0]) if data else 0])
        durable_file(folder / 'index.json', json.dumps(manifest, indent=2).encode())
        if library is not None:
            durable_file(folder / 'library.json', library)
            durable_file(folder / 'library.sha256', hashlib.sha256(library).hexdigest().encode())
        digest = os.environ.get("RTA_CONTENT_HASH")
        if digest or migration:
            payload = migration or rta_content.extension(digest)
            durable_file(folder / 'content.json', json.dumps(payload).encode())
        durable_file(folder / 'format', FORMAT)
        if library is not None:
            import rta_library
            book = rta_library.read(stage, version)
            durable_file(folder / 'roster.txt', rta_library.roster(book))
            durable_file(folder/'integrity.json',library_integrity(folder))
            durable_file(stage/'last-good',version.encode())
            if (root/'current').exists():
                # The current generation is immutable. Verify and pin it
                # before publishing its successor, even on a campaign switch.
                rta_library.read(root,current)
                if not rta_library.intact_generation(root/current):
                    raise ValueError("Current library changed on disk. Restart to recover before saving.")
                durable_file(stage/'previous-good',current.encode())
                (stage/'previous-good').replace(root/'previous-good')
                sync_folder(root)
        durable_file(stage / 'pointer', version.encode())
        if previous:
            durable_file(stage / BACKUP, previous.encode())
            (stage / BACKUP).replace(root / BACKUP)
        if marker is not None:
            durable_file(stage / marker.name,current.encode())
            (stage / marker.name).replace(marker)
        sync_folder(folder)
        folder.rename(root / version)
        sync_folder(root)
        (stage / 'pointer').replace(root / 'current')
        sync_folder(root)
        if library is not None:
            # A redundant pointer lets the launcher recover a damaged
            # current file without losing an otherwise intact newest save.
            # Never point it at a generation before the commit succeeds.
            with contextlib.suppress(OSError):
                (stage/'last-good').replace(root/'last-good')
                sync_folder(root)
    return version


def store(root, raw, completion=None, *, con=False, guest=None, mount=None, defeats=None, native_owner=None, played=None):
    items = []
    with contextlib.redirect_stdout(sys.stderr):
        if len(raw) != 8650752 or not raw.startswith(mc.MAGIC) or mc.check_card('RTA', raw, items):
            raise ValueError('Invalid save data')
        if completion is not None:
            merge_completion(items, completion)
        mc.make_card(time.localtime(), items=items)  # verify it can be loaded again
    check_slots(root, items)
    if native_owner is not None:
        if root.name!="Universal" or guest is not None or root.is_symlink() or (os.name=="nt" and root.is_junction()):
            raise ValueError("Invalid native owner library.")
        import rta_library
        return rta_library.save(root,items,con=con,defeats=defeats,native_owner=native_owner,mount=mount,played=played)
    if guest is not None:
        if not con or root.name!="Universal" or completion is not None:
            raise ValueError("Guest saves require an isolated CON library.")
        import rta_library
        return rta_library.store_guest_card(root,items,*guest,defeats=defeats,played=played)
    if root.name == 'Universal':
        import rta_library
        return rta_library.save(root, items, con=con, mount=mount, defeats=defeats, played=played)
    version = publish(root, items)
    rotate(root, version)


def rotate(root, version):
    older = sorted(p for p in root.iterdir() if re.fullmatch(r'[0-9]{19}',p.name) and p.name != version and (p/'index.json').is_file())
    pinned = (root / BACKUP).read_text().strip() if (root / BACKUP).is_file() else None
    protected={p.read_text().strip() for p in root.glob('before-upgrade-*') if p.is_file()}
    if (root/'previous-good').is_file():
        protected.add((root/'previous-good').read_text().strip())
    for p in older[:-9]:
        if p.name == pinned or p.name in protected:
            continue
        if not p.is_symlink() and (os.name != 'nt' or not p.is_junction()):
            shutil.rmtree(p, ignore_errors=True)

if __name__ == '__main__':
    root = Path(os.environ['RTA_SAVES'])
    # Only read operations may see the real library when the
    # expanded party runs with a temporary card and no write permission.
    if (sys.argv[1] in ('world-list','world-overview','active-overview','lobby-world','load-prefix','import-browser','import-roster') and os.environ.get('RTA_NATIVE_PARTY')
            and os.environ.get('RTA_READONLY')=='1' and os.environ.get('RTA_LOBBY_LIBRARY')):
        root=Path(os.environ['RTA_LOBBY_LIBRARY'])
        if os.environ.get('RTA_CON_ASSETS'):
            os.environ.update(RTA_CON_LIBRARY=str(root),RTA_CON_CHECKPOINTS='1',RTA_CON_ROUTE_CHECKPOINTS='1')
    played=None
    end=len(sys.argv)-int(sys.argv[-1]=='--defeats')
    if '--played' in sys.argv:
        start=sys.argv.index('--played')
        played=tuple(map(int,sys.argv[start+1:end]))
        del sys.argv[start:end]
    extended=sys.argv[-1]=='--defeats'
    defeats=None
    if extended:
        sys.argv.pop()
        if sys.argv[1].startswith('store'):
            length,=struct.unpack('<I',sys.stdin.buffer.read(4))
            if length>262144:raise ValueError('Invalid defeat record size')
            defeats=sys.stdin.buffer.read(length)
            if len(defeats)!=length:raise ValueError('Truncated defeat records')
    if sys.argv[1]=='active-overview':
        import rta_library
        sys.stdout.buffer.write(rta_library.overview(root,None,active=sys.argv[2:],played=played))
    elif sys.argv[1]=='world-overview':
        import rta_library
        sys.stdout.buffer.write(rta_library.overview(root,int(sys.argv[2])))
    elif sys.argv[1]=='finish-statistics':
        import rta_library
        rta_library.finish_statistics(root,sys.argv[2],bool(int(sys.argv[3])),played)
        sys.stdout.buffer.write(bytes(4))
    elif sys.argv[1]=='world-list':
        import rta_library
        sys.stdout.buffer.write(rta_library.world_rows(root))
    elif sys.argv[1]=='lobby-world':
        import rta_library
        version,index,con=sys.argv[2:]
        data=rta_library.mount_world(root,version,int(index),bool(int(con)),False,lobby=True,with_defeats=extended)
        sys.stdout.buffer.write((1).to_bytes(4,'little')+data)
    elif sys.argv[1]=='store-native-owner':
        player,epoch,con,*binding=sys.argv[2:]
        mount=None
        if binding:
            version,index,campaign,saving,key,*branch=binding
            if campaign!=con or saving!="1":raise ValueError("Invalid room binding.")
            mount=(version,int(index),True,key,*branch)
        if con not in ("0","1"):
            raise ValueError("Invalid native campaign.")
        identity=sys.stdin.buffer.read(40)
        data=sys.stdin.buffer.read(8650752)
        store(root,data,sys.stdin.buffer.read() or None,con=con=="1",
              native_owner=(int(player),int(epoch),identity),defeats=defeats,mount=mount,played=played)
    elif sys.argv[1]=='store-world':
        version,index,con,saving,*key=sys.argv[2:]
        data=sys.stdin.buffer.read(8650752)
        store(root,data,sys.stdin.buffer.read() or None,con=bool(int(con)),
              mount=(version,int(index),bool(int(saving)),*key),defeats=defeats,played=played)
    elif sys.argv[1] in ('world-prefix','active-prefix','delete-world','delete-character'):
        import rta_library
        if sys.argv[1]=='delete-character':
            version,hero,card_con=sys.argv[2:]
            data=rta_library.delete_character(root,version,hero,bool(int(card_con)))
        elif sys.argv[1]=='delete-world':
            version,index,con,mask,card_con=sys.argv[2:]
            data=rta_library.delete_world(root,version,int(index),bool(int(con)),int(mask),bool(int(card_con)))
        else:
            active=None
            if sys.argv[1]=='active-prefix':
                con,active=sys.argv[2:]
                version,index,saving=None,-1,1
                binding=True
            else:
                binding=sys.argv[-1]=='--binding'
                if binding:sys.argv.pop()
                version,index,con,saving=sys.argv[2:]
            data=rta_library.mount_world(root,version,int(index),bool(int(con)),bool(int(saving)),
                                         with_defeats=extended,with_binding=binding,active=active)
            if binding:
                sys.stdout.buffer.write(data[:56])
                data=data[56:]
            if extended:
                end=4+int.from_bytes(data[:4],"little")
                sys.stdout.buffer.write(data[:end])
                data=data[end:]
        sys.stdout.buffer.write((len(data)//mc.RAW_PAGE).to_bytes(2,"little"))
        sys.stdout.buffer.write(data)
    elif sys.argv[1] in ('import-roster','import-browser'):
        import rta_library
        if sys.argv[1]=='import-browser':
            version,records=rta_library.import_records(root,browser=True)
            sys.stdout.buffer.write(version)
        else:
            records=rta_library.import_records(root)
        sys.stdout.buffer.write(len(records).to_bytes(4, "little"))
        for record in records:
            sys.stdout.buffer.write(record)
    elif sys.argv[1] in ('load-kelethin','store-kelethin'):
        import rta_library
        if (os.environ.get("RTA_CON_CHECKPOINTS")!="1" or not os.environ.get("RTA_LIBRARY_SESSION")
                or (not rta_library.permanent_con(root) and root!=Path(os.environ["RTA_CON_ASSETS"])/"Universal")
                or root.is_symlink()
                or (os.name=="nt" and root.is_junction())):
            raise ValueError("Invalid CON checkpoint library.")
        if sys.argv[1]=="store-kelethin":
            guest=None
            if len(sys.argv)>2:
                if len(sys.argv)!=3 or sys.argv[2] not in ("1","2","3"):
                    raise ValueError("Invalid guest seat.")
                guest=(int(sys.argv[2]),sys.stdin.buffer.read(32))
            store(root,sys.stdin.buffer.read(),con=True,guest=guest,defeats=defeats,played=played)
        else:
            version = rta_library.pointer(root)
            book = rta_library.read(root,version)
            # The title may have just formatted this card. Rebuilding its
            # identical directory changes allocation while MCMAN is mounted.
            # A zero prefix requests reuse of the already mounted image.
            if not any(book["visible"]) and not any(book.get("kelethin_slots",())) and not book.get("import"):
                sys.stdout.buffer.write(bytes(2))
                sys.exit(0)
            data = rta_library.card(root,version,True,con=True)
            sys.stdout.buffer.write((len(data)//mc.RAW_PAGE).to_bytes(2,"little"))
            sys.stdout.buffer.write(data)
    elif sys.argv[1] == 'load':
        sys.stdout.buffer.write(load(root))
    elif sys.argv[1] in ('load-prefix', 'choose-prefix'):
        generation = None
        if sys.argv[1] == 'choose-prefix':
            import rta_library
            action, row, version = sys.argv[2:]
            generation = rta_library.manage(root, action, row, version, native=True)["version"]
        data = load(root, generation, prefix=True)
        sys.stdout.buffer.write((len(data) // mc.RAW_PAGE).to_bytes(2, 'little'))
        sys.stdout.buffer.write(data)
    elif sys.argv[1] == 'migrate-copy' and len(sys.argv) == 4:
        print(migrate_original(root, Path(sys.argv[2]), sys.argv[3]))
    elif sys.argv[1] == 'recover-copy' and len(sys.argv) == 4:
        print(recover_copy(root, sys.argv[2], Path(sys.argv[3])))
    elif sys.argv[1] == 'store-completion':
        store(root, sys.stdin.buffer.read(8650752), sys.stdin.buffer.read(),defeats=defeats)
    elif sys.argv[1] == 'store':
        store(root, sys.stdin.buffer.read(),defeats=defeats)
    else:
        raise ValueError('Invalid save operation')
