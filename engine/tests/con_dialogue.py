"""Cross-check local CON DBIN references, language banks and speech transfers."""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from con_scene import Donor
from con_story import Dialogue, LANGUAGES, Progress, Room, dialogue_rows, speech


def inspect(donor,decode):
    stats=Counter()
    labels=set()
    gaps=[]
    errors=[]
    banks={}
    for language,suffix in LANGUAGES.items():
        archive="bg/data/gtext"+suffix+".lmp"
        banks[language]=donor.read(*donor.entries(archive)["gtext.uni"])
    for world,variants in donor.index["worlds"].items():
        for i in range(len(variants)):
            room=Room(donor,world,Progress(),i)
            files=[k for k in room.entries if k.endswith(".dbin")]
            if not files:continue
            words=Dialogue(room)
            for clip,track,start,end,rate in words.ranges:
                stats["track_"+str(track)]+=1
                if decode:
                    try:
                        data=donor.read(words.bank[0]+start,end-start)
                        if not speech(data):raise ValueError("Empty voice")
                        stats["decoded"]+=1
                    except ValueError as exc:
                        errors.append([room.archive,clip,track,str(exc)])
            for file in files:
                stats["tables"]+=1
                for n,row in enumerate(dialogue_rows(room.read(file))):
                    stats["rows"]+=1
                    if not row.choices:stats["no_choices"]+=1
                    labels.add(row.subtitle)
                    callbacks=[row.condition]
                    for label,condition,action,_ in row.choices:
                        labels.add(label)
                        callbacks.extend([condition,action])
                    for name in callbacks:
                        if name and name not in room.script.exports:
                            errors.append([room.archive,file,n,"Missing callback",name])
                    if row.clip not in words.tracks[0]:
                        gaps.append([room.archive,file,n,row.clip])
                    else:
                        stats["voiced_rows"]+=1
    missing={}
    for lang,bank in banks.items():
        missing[lang]=sorted(k for k in labels if not Dialogue.lookup(bank,k))
    if missing["en"]:errors.append(["Missing base labels",missing["en"]])
    stats["labels"]=len(labels)
    return dict(profile=donor.index["profile"],counts=stats,errors=errors,
                without_mono_clip=gaps,translation_fallbacks=missing)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("--decode",action="store_true")
    parser.add_argument("--report",type=Path,required=True)
    args=parser.parse_args()
    with closing(Donor(args.root)) as donor:
        result=inspect(donor,args.decode)
    args.report.write_text(json.dumps(result,indent=2)+"\n")
    print(result["profile"],result["counts"],result["errors"][:5])
    sys.exit(bool(result["errors"]))
