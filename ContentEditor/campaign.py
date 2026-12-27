"""Read registered CON metadata and play a disposable encounter in the editor."""
from collections import Counter
from contextlib import closing
import json
import os
from pathlib import Path
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"engine/scripts"))
import con_scene as scene
from rta_campaigns import require


def inspect(root):
    with closing(scene.Donor(root)) as donor:
        areas=[]
        for area in scene.AREAS:
            archive=donor.index["worlds"][area][0][0]
            rows=scene.objects(donor.read(*donor.entries(archive)["objects.ob"]))
            counts=Counter(k for k,*_ in rows)
            areas.append(dict(id=area,objects=sum(counts.values()),npcs=counts["NPC"],
                              spawns=counts["MSpawn"],triggers=counts["PushTrigger"]))
        return dict(profile=donor.index["profile"],areas=areas)


class Trial:
    def __init__(self,root,area,tier,level,seed,gold):
        require(0<=area<len(scene.AREAS) and 1<=tier<=3 and 1<=level<=60 and
                0<=seed<2**32 and 0<=gold<=99999,"Invalid CON playtest parameters")
        self.region=scene.campaigns.Resolver(root).index["profile"]
        self.difficulty,self.level,self.seed=tier,level,seed
        self.resume=f"{area} arrival\n"
        self.progress=scene.con_story.Progress(rng=seed,gold=gold)

    def bind(self,market):
        market.level_bonus=min(12,(self.level-1)//3)

    def finish(self,result):
        # Never write to Exploration, Online or Universal.
        return result


if __name__=="__main__":
    root=Path(sys.argv[1])
    if len(sys.argv)==2:
        print(json.dumps(inspect(root)))
    else:
        language=sys.argv[2]
        require(language in scene.con_story.LANGUAGES,"Unknown subtitle language")
        os.environ["RTA_CON_LANGUAGE"]=language
        trial=Trial(root,*map(int,sys.argv[3:]))
        host=Path((ROOT/"disc.path").read_text(encoding="utf-8-sig").strip())
        require(host.is_file(),"Select a Return to Arms ISO in the launcher first.")
        with tempfile.TemporaryDirectory() as tmp:
            scene.explore(root,host,Path(tmp),session=trial)
