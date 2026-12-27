"""Check the actual travel population on every placed CON layout."""
from collections import Counter
from contextlib import closing
from pathlib import Path
import math
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
import con_entry_assets as stage
import con_population
import con_routes
import con_scene


def inspect(host,donor):
    net=con_routes.Network(donor)
    totals=Counter()
    cthulu=0
    for location,rows in net.rows.items():
        world=net.plans[location].collision(donor.world(location.split("_")[0]))
        if location=="lava2":
            from con_events import wizard_resources
            with tempfile.TemporaryDirectory() as tmp:
                issues=[]
                rows=wizard_resources(host,donor,Path(tmp),rows,issues)
                assert [i["reason"] for i in issues]==["missing-dialog:g_wizard"]
                assert (Path(tmp)/"wizard.lmp").stat().st_size==host.archives["bg/data/g_gneric.lmp"][1]
        original,counts=con_population.populate(host,rows,(0,0,0),world=world)
        cthulu+=sum(k=="cthulu" for k,*_ in original)
        if location=="lava2":
            assert any(k=="NPC" and f.get("name")=="g_wizard" and f.get("lumpname")=="g_gneric"
                       for k,_,_,f in original)
        delta=(435,-829,153)
        moved,again=con_population.populate(host,rows,delta,world=world)
        assert counts==again
        decoded=list(con_scene.objects(stage.encode_objects(moved),paths=True))
        for (kind,p,angle,fields),(other,q,yaw,attrs) in zip(original,decoded,strict=True):
            if kind=="Line":
                assert len(fields["p"])==len(attrs["p"])==int(fields["pcount"])
                for a,b in zip(fields["p"],attrs["p"]):
                    assert math.dist(tuple(x+y for x,y in zip(map(float,a.split(",")),delta)),
                                     tuple(map(float,b.split(","))))<.001
                fields=dict(fields,p=attrs["p"])
            assert kind==other and fields==attrs and fields.keys()<=con_population.FIELDS,location
            assert math.dist(q,tuple(a+b for a,b in zip(p,delta)))<.01,location
            assert abs(math.remainder(angle-yaw,math.tau))<.0001
        for key in counts:
            if ":" in key:print(location,key,counts[key])
        totals.update(counts)
    assert len(net.rows)==71
    assert not totals["unbound:cthulu"] and totals["unbound:npc"]==1
    assert cthulu==43 and not totals["missing:g_wizard"] and not totals["path-dependent"]
    assert totals["recovered-container"]==7
    assert {k:v for k,v in totals.items() if k.startswith("check-floor:")}=={"check-floor:NPC":1}
    for key in ("combat","loot","critters","npc","effects","breakables","interactive","paths"):
        assert totals[key]>0,key
    print(donor.index["profile"],len(net.rows),"layouts",dict(totals))


if __name__=="__main__":
    us,eu,*hosts=map(Path,sys.argv[1:])
    assert len(hosts)==2
    for iso in hosts:
        host=con_scene.assets.Disc(iso)
        with host.file:
            for root in (us,eu):
                with closing(con_scene.Donor(root)) as donor:inspect(host,donor)
