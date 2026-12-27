"""Run with prepared US and EU CON roots. No card or installed pack writes."""
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import sys

ENGINE=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ENGINE/"scripts"))
import con_scene as scene
import con_items as items
import con_story as story
import rta_content as packs


def rejected(fn,*args):
    try:
        fn(*args)
    except ValueError:
        return
    raise AssertionError("Accepted invalid transaction or pack")


def check(donor):
    archive=donor.index["worlds"]["kelethin"][0][0]
    rows=list(scene.objects(donor.read(*donor.entries(archive)["objects.ob"])))
    state=story.Progress(potions=1)
    game=story.Story(donor,rows,state)
    market=game.market
    catalog=market.catalog
    assert Counter(i.kind for i in catalog.values())==dict(base=414,unique=732,quest=14)
    assert all(i.title for i in catalog.values())
    assert catalog["con.axe"].title=="Axe"
    assert catalog["con.dagger"].host==11 and catalog["conquest.heart"].host is None
    for name in ("maceoftheykesha","thunderingmace","ebonwoodcudgel"):
        variants=[i for k,i in catalog.items() if k.startswith("conunique."+name[:13]+"_")]
        assert len(variants)==2 and variants[0].effects!=variants[1].effects
    assert state.potions==0 and market.bag=={items.TONIC:1}
    game.handle("drink")
    for command in ("we_shopk","0","0","0","1"):game.handle(command)
    assert state.gold==15 and market.bag=={"con.dagger":1}
    assert "maximum" in game.handle("1")[1]
    assert "Not enough" in game.handle("2")[1]
    for command in ("5","2","0","1","1","0"):game.handle(command)
    assert market.bonuses()==(6,0,0) and state.gold==15
    for command in ("1","2","0","1","1","0","0","3"):game.handle(command)
    assert not market.bag and not market.gear and state.gold==22 and not market.page
    rejected(market.sell,"con.dagger")
    rejected(market.buy,"conquest.heart")
    game.handle("we_guard")
    game.handle("0")
    assert "Acrylic Ring" in game.handle("defeat")[1]
    game.handle("0")
    assert "Short Mace" in game.handle("pickup 1")[1]
    assert "Gatorsmash Maul" in game.handle("pickup 2")[1]
    assert market.bonuses()==(10,4,10)
    market.equip(items.REWARDS["soldier"])
    assert market.bonuses()==(18,4,10)
    market.sell(items.DROPS[0])
    market.equip(items.REWARDS["guard"])
    market.sell(items.REWARDS["guard"])
    restored=story.Progress.read(json.dumps(vars(state)))
    resumed=story.Story(donor,rows,restored)
    resumed.handle("stage 2")
    assert restored==state and resumed.market.bonuses()==(18,4,0)
    restored.market["bag"]["conquest.heart"]=1
    rejected(items.Market,restored,catalog)
    print(donor.index["profile"],"trading, equipment, rewards and reload passed")
    return catalog


def conflicts():
    root=ENGINE.parent/"Content"
    for profile in ("rta","rta-eu-101"):
        items.installed(root,profile)
        for pack in ("custom","con","conunique","conquest"):
            rule=dict(id=pack+".dagger",base="dagger",type="weapon",rarity="rare",
                      lootBP=500,shopBP=50,damage=5,element="fire",min=2,max=5)
            data=dict(schema=1,id=pack,version=1,requires={"reborn":1},definitions=[rule],labels={})
            blob=packs.compile_packs(list(packs.inputs(root,profile))+[(pack,json.dumps(data).encode())])
            if pack=="custom":items.check_packs(blob)
            else:rejected(items.check_packs,blob)


if __name__=="__main__":
    assert len(sys.argv)==3
    conflicts()
    with closing(scene.Donor(Path(sys.argv[1]))) as us, closing(scene.Donor(Path(sys.argv[2]))) as eu:
        a,b=check(us),check(eu)
        assert a==b,[k for k in a if a[k]!=b.get(k)][:10]
        print(len(a),"matching regional records and both host pack checks passed")
