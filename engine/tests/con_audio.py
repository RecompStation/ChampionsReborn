"""Audit local cinematic timelines, stereo narration and standalone sound banks."""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import struct
import sys

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"scripts"))
from con_scene import Donor
from con_story import Dialogue, Progress, Room, dialogue_rows, speech, require


def inspect(donor):
    stats=Counter()
    narration=[]
    errors=[]
    eu=donor.index["profile"]=="con-eu"
    review=[]
    for world,variants in donor.index["worlds"].items():
        for i in range(len(variants)):
            room=Room(donor,world,Progress(),i)
            for name in room.entries:
                if not name.endswith(".cut") or name.startswith("autosave"):continue
                stats["timelines"]+=1
                starts=sum(c[1:3]==(-99,0) for c in room.timeline(name[:-4]))
                if not starts:continue
                stats["with_dialogue_cues"]+=1
                table=name[:-4]+".dbin"
                rows=len(list(dialogue_rows(room.read(table)))) if table in room.entries else None
                if starts!=rows:
                    review.append([room.archive,name,starts,rows])
    for i in range(len(donor.index["worlds"]["actintro"])):
        room=Room(donor,"actintro",Progress(),i)
        words=Dialogue(room)
        index=room.read(("pal" if eu else "ntsc")+"_dialog.bin")
        for pos in range(0,len(index)-80,80):
            name=index[pos:pos+64].split(bytes(1))[0].decode().lower()
            if not name.startswith("cs_narr_"):continue
            key=name[8:-6]
            start,rate,flags=struct.unpack_from("<III",index,pos+64)
            end,=struct.unpack_from("<I",index,pos+144)
            require(flags==1 and rate==48000 and start<end<=words.bank[1] and
                    (end-start)%2048==0,"Invalid stereo range")
            rows=list(dialogue_rows(room.read(key+".dbin")))
            cues=room.timeline(key)
            require(len(rows)==1 and rows[0].clip==key and
                    sum(c[1:3]==(-99,0) for c in cues)==1,"Narration cue mismatch")
            data=donor.read(words.bank[0]+start,end-start)
            # Each sector carries 1 KiB per channel, with independent ADPCM histories.
            channels=[speech(b"".join(data[j:j+1024] for j in range(k,len(data),2048)))
                      for k in (0,1024)]
            require(len(channels[0])==len(channels[1]) and all(any(c) for c in channels),
                    "Unequal or silent narration channels")
            narration.append([room.archive,key,len(channels[0])/rate,max(c[0] for c in cues)])
            stats["narration"]+=1
    require(stats["narration"]==7*len(donor.index["worlds"]["actintro"]),"Missing narration")
    for archive in donor.index["archives"]:
        for name,extent in donor.entries(archive).items():
            if not name.endswith(".vag"):continue
            data=donor.read(*extent)
            try:
                size,rate=struct.unpack_from(">II",data,12)
                require(data[:4]==b"VAGp" and size%16==0 and size<=len(data)-48 and rate,
                        "Bad sound header")
                pcm=speech(data[48:48+size])
                require(len(pcm)>0,"Empty sound")
                stats["vag"]+=1
                if not any(pcm):stats["silent"]+=1
            except (ValueError,struct.error) as exc:
                errors.append([archive,name,str(exc)])
    return dict(profile=donor.index["profile"],counts=stats,narration=narration,review=review,errors=errors)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("--report",type=Path,required=True)
    args=parser.parse_args()
    with closing(Donor(args.root)) as donor:
        result=inspect(donor)
    args.report.write_text(json.dumps(result,indent=2)+"\n")
    print(result["profile"],result["counts"],result["errors"][:5])
    sys.exit(bool(result["errors"]))
