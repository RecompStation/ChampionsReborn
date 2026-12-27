"""Run against two indexed Campaigns roots. No player state or ISO changes."""
from contextlib import closing
from pathlib import Path
from unittest.mock import patch
import os
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"ContentEditor"))
import campaign
from campaign import scene


def check(root):
    info=campaign.inspect(root)
    assert [a["id"] for a in info["areas"]]==list(scene.AREAS)
    assert all(a["objects"] and a["spawns"] for a in info["areas"])
    for area in range(3):
        trial=campaign.Trial(root,area,area+1,60,0xffffffff,123)
        assert trial.resume==f"{area} arrival\n" and trial.progress.gold==123
        assert trial.finish(b"temporary")==b"temporary"
    for args in [(3,1,1,0,0),(1,4,1,0,0),(1,1,61,0,0),(1,1,1,-1,0),(1,1,1,0,100000)]:
        try:campaign.Trial(root,*args)
        except ValueError:continue
        raise AssertionError("Invalid trial accepted")
    with closing(scene.Donor(root)) as donor:
        archive=donor.index["worlds"]["kelethin"][0][0]
        rows=list(scene.objects(donor.read(*donor.entries(archive)["objects.ob"])))
        names=set()
        greetings=set()
        states=[]
        for lang in scene.con_story.LANGUAGES:
            with patch.dict(os.environ,RTA_CON_LANGUAGE=lang):
                game=scene.con_story.Story(donor,rows,scene.con_story.Progress())
            names.add(game.market.catalog["con.dagger"].title)
            assert game.market.tr("gold")==dict(en="gold",fr="or",de="Gold",es="oro")[lang]
            assert game.market.tr("gold") in game.market.menu("buy")[1]
            game.handle("cancel")
            for npc in game.npcs:
                game.room.dialog=npc
                for i in range(game.room.read(npc+".dbin")[0]):
                    line,clip,options=game.words.line(i)
                    assert line and options
            game.handle("cancel")
            greetings.add(game.handle("we_shopk")[1])
            for _ in range(4):game.handle("0")
            game.handle("cancel")
            game.handle("we_guard")
            game.handle("0")
            assert game.active() and game.handle("journal")[1]
            assert game.market.bag[scene.con_items.TONIC]==1
            states.append(vars(game.state))
        assert len(greetings)==4 and len(names)==4 and not any("_" in n for n in names)
        assert all(s==states[0] for s in states)
    print(info["profile"],"three editor starts and four language checks passed")


if __name__=="__main__":
    assert len(sys.argv)==3
    for root in sys.argv[1:]:check(Path(root))
