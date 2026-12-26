"""Headless peer for RoomTests --con. Drive the production viewer in a temporary campaign directory."""
from pathlib import Path
import os
import sys
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_online as party

if len(sys.argv)==3:
    import shutil
    source,target=map(Path,sys.argv[1:])
    shutil.copytree(source/"Cache",target/"Cache")
    shutil.copyfile(source/"con.json",target/"con.json")
    print(party.scene.con_items.installed(party.scene.assets.ENGINE.parent/"Content","rta"))
    sys.exit()

root,host,content,seat,roster=sys.argv[1:]
os.environ.update(SDL_VIDEODRIVER="dummy",SDL_AUDIODRIVER="dummy",
                  RTA_CON_LANGUAGE=("en","fr","de","es")[int(seat)])
serve=party.con_story.Story.serve


def exercise(self,viewer,path,online):
    def controls(fields):
        tick=online.number
        if tick==0 and bytes.fromhex(roster)[7]%2==0:
            assert (path/"resume.txt").exists()
        if tick==10 and os.getenv("CON_TEST_DROP")=="1":
            (Path(root)/"dropped").touch()
            raise SystemExit(1)
        if tick==24:fields[1]="32768"
        elif int(seat):fields[1]="1" if tick<15 else "64"
        elif tick in (2,5):fields[1]="2048" if tick==2 else "8192"
        else:fields[1]="4"
        return online(fields)
    serve(self,viewer,path,controls)
    assert online.number==25


party.con_story.Story.serve=exercise
with tempfile.TemporaryDirectory() as tmp:
    party.play(Path(root),Path(host),content,int(seat),bytes.fromhex(roster),Path(tmp))
