"""Exercise installed runners using disposable characters. Pass CON US/EU roots then RTA ISOs."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parent))
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_scene as scene
import con_saves
import rta_library as lib
import rta_saves as saves
from rta_library_test import sample, items, DIGEST


def run(root,host,folder,model):
    image=scene.campaigns.audit.disc.Image(host)
    with image.file:
        files=scene.campaigns.audit.Survey(image).files
        game="rta" if "slus_209.73" in files else "rta-eu-101"
    assert ("slus_209.73" in files) != ("sles_530.39" in files)
    exe=scene.assets.ENGINE/"build"/("native-"+game)/("ps2run.exe" if os.name=="nt" else "ps2run")
    region=scene.campaigns.Resolver(root).index["profile"]
    library=folder/"Universal"
    code=lib.REGIONS[game]
    source=next(p for c,p,original in lib.sources(library) if c==code and not original)
    card=bytearray(sample(2))
    struct.pack_into("<H",card,0x6a,2)
    struct.pack_into("<I",card,0x31c,2)
    leader=lib.FIRST
    second=leader+lib.STRIDE
    card[second:second+lib.HERO]=card[leader:leader+lib.HERO]
    card[second:second+4]=b"Gael"
    card[second+84]=1
    struct.pack_into("<I",card,leader+80,2)
    struct.pack_into("<I",card,leader+92,3000)
    struct.pack_into("<4I",card,leader+120,38,40,27,30)
    struct.pack_into("<4I",card,leader+144,38,40,27,30)
    struct.pack_into("<5H",card,leader+0x4b08,60,1,61,1,65535)
    import rta_content
    for group,slot,item in [(0,0,"shortsword"),(1,4,"leatherarmor1")]:
        struct.pack_into("<I",card,leader+0x130+group*0x1208,rta_content.BASES.index(item))
        struct.pack_into("<I",card,leader+0x1330+group*0x1208,1)
        struct.pack_into("<I",card,leader+0x43f0+slot*4,group*1000)
    # A marked weapon and texture exist only in the disposable library.
    base=rta_content.BASES.index("shortsword")
    payload=f"1||fixture.blade,{base},1,10,0,9,21,1,3"
    struct.pack_into("<16H",card,leader+0x130+36,35,9,0,0x5242,21,1,3,0,65535,0,0,0,65535,0,0,0)
    label=b"fixture.blade/texture"
    texture=struct.pack("<B3s9fII4B",1,b"\xff"*3,1,*([0]*8),1,1,30,90,200,255)
    (folder/"Reborn.assets").write_bytes(b"RBA1"+struct.pack("<II",len(label),len(texture))+label+texture)
    card[lib.FIRST+0x54:lib.FIRST+0x58]=model.to_bytes(4,"little")
    saves.publish(source,items(code,[bytes(card)]))
    version=lib.prepare(library)
    book=lib.read(library,version)
    run_id=book["visible"][0]
    first,other=book["runs"][run_id]["party"]
    key=first+"-1"
    untouched=book["heroes"][other]["record"]
    import con_hero
    handle=scene.con_story.Story.handle
    def with_party(story,command):
        result=handle(story,command)
        party=story.party
        if party.revision:return result
        if not party.revision and not party.followers:
            party.menu("party")
            party.handle("0")
            party.handle("cancel")
            handle(story,"we_guard")
            handle(story,"0")
            assert story.active()
            handle(story,"defeat")
            assert not story.active() and "guard" in party.market.claimed
            party.sync()
            party.menu("skills")
            party.handle("2")
            party.handle("0")
            party.handle("cancel")
            party.menu("attributes")
            party.handle("0")
            party.handle("cancel")
        elif not party.revision:
            assert not party.market.grant("guard")
        party.sync()
        assert len(party.followers)==1 and party.lead.selected==2
        return result
    popen=subprocess.Popen
    def smoke(cmd,**kwargs):
        assert cmd==[exe.resolve(),"--con-play"],cmd
        packs=scene.con_items.packs
        blob=packs.compile_packs(packs.inputs(scene.assets.ENGINE.parent/"Content",game,bundled=True))
        kwargs["env"]=dict(os.environ,RTA_CONTENT_V1=blob.decode("ascii"))
        return popen([exe,"--con-smoke"],**kwargs)
    with patch.object(scene.con_story.Story,"handle",with_party), patch.object(scene.assets,"compile_viewer",side_effect=AssertionError), patch.object(subprocess,"Popen",smoke):
        for step in range(2):
            session=con_saves.Session(library,version,key,region)
            assert session.model==model
            if step:assert session.resume and session.resume==previous
            else:session.seed=0
            work=folder/str(step)
            work.mkdir()
            with patch.dict(os.environ,RTA_CONTENT_V1=payload):
                version=scene.explore(root,host,work,session=session,runner=exe)
            assert b"RGBA"+texture[40:] in (work/"avatar.bin").read_bytes()
            saved=lib.read(library,version)
            assert saved["heroes"][other]["record"]==untouched
            assert saved["heroes"][first]["con_attributes"]==2
            restored=lib.resume(saved,run_id)[leader:leader+lib.HERO]
            assert restored[88]==3 and con_hero.word(restored,92)==3550
            assert con_hero.word(restored,120)==39 and con_hero.word(restored,144)==39
            assert con_hero.word(restored,232)==0 and con_hero.word(restored,0x4b10)==65540
            result=(work/"result.txt").read_text()
            if step:assert result.splitlines()[1]!=previous.splitlines()[1]
            previous=result
    print(game,region,model,"passed",flush=True)
    return game,region

if __name__=="__main__":
    os.environ.update(RTA_CONTENT_HASH=DIGEST,RTA_CONTENT_V1='1|',RTA_READONLY='0',SDL_VIDEODRIVER="dummy",SDL_AUDIODRIVER="dummy")
    assert len(sys.argv)==5
    pairs=set()
    for i,root in enumerate(map(Path,sys.argv[1:3])):
        for j,host in enumerate(map(Path,sys.argv[3:])):
            with tempfile.TemporaryDirectory() as tmp:
                os.environ["RTA_ASPECT"]=["4:3","16:9","16:10","21:9"][2*i+j]
                pairs.add(run(root,host,Path(tmp),[11,7,2,0][2*i+j]))
    assert len(pairs)==4
