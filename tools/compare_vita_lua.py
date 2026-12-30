"""Compare the two installed sets of compiled HKS scripts without extracting assets."""
from argparse import ArgumentParser
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path

from audit_vita_sync import Archive, entries, functions


def scan(packages):
    indexes = {}
    by_name = defaultdict(set)
    for pak,raw in packages:
        for name,body in entries(raw,(".lua",)):
            digest = sha256(body).hexdigest()
            by_name[name.lower()].add(digest)
            if digest in indexes:
                indexes[digest]["paks"].append(pak)
                continue
            loads,defs,methods = set(),set(),{}
            for i,(func,code,k) in enumerate(functions(body)):
                methods[func] = (code,k)
                for word in code:
                    op=word>>25
                    idx=(word>>8)&0x1ffff
                    if op in (91,27) and idx<len(k) and isinstance(k[idx],str):
                        (defs if op==27 else loads).add(k[idx])
            indexes[digest]=dict(name=name,header=body[:12].hex(),methods=methods,
                                 loads=loads,defs=defs,paks=[pak])
    return indexes,by_name


def compare(arc,game):
    pc,pnames=scan((p.name,p.read_bytes()) for p in sorted((game/"packfiles").glob("*.pak")))
    vita,vnames=scan((name,arc.read(i)) for i,name in enumerate(arc.paths,1))
    pe=(game/"DEM2_unpacked.exe").read_bytes()
    def symbols(scripts,key):
        return set().union(*(x[key] for x in scripts.values()))
    pdefs,vdefs=symbols(pc,"defs"),symbols(vita,"defs")
    ploads,vloads=symbols(pc,"loads"),symbols(vita,"loads")
    external=vloads-vdefs-ploads
    missing={x for x in external if x.encode()+b"\0" not in pe}
    changed=[]
    identical=[]
    for h,v in vita.items():
        name=v["name"].lower()
        if h in pnames.get(name,()):
            identical.append(name)
            continue
        choices=pnames.get(name,set())
        if len(choices)!=1:
            changed.append(dict(name=name, candidates=sorted(choices)))
            continue
        ph=next(iter(choices))
        p=pc[ph]
        a,b=p["methods"],v["methods"]
        shared=a.keys()&b.keys()
        changed.append(dict(name=name,pc_hash=ph,vita_hash=h,
                            same_header=p["header"]==v["header"],
                            matched_functions=sum(a[n]==b[n] for n in shared),
                            edited=sorted(n for n in shared if a[n]!=b[n]),
                            pc_only=sorted(a.keys()-b.keys()),vita_only=sorted(b.keys()-a.keys()),
                            pc_globals_removed=sorted(p["defs"]-v["defs"]),
                            added_loads=sorted(v["loads"]-p["loads"]),
                            missing_candidates=sorted(v["loads"]&missing)))
    return dict(steam_bodies=len(pc),vita_bodies=len(vita),
                steam_headers=Counter(s["header"] for s in pc.values()),
                vita_headers=Counter(s["header"] for s in vita.values()),
                pc_unique_names=sorted(pnames.keys()-vnames.keys()),
                vita_unique_names=sorted(vnames.keys()-pnames.keys()),
                new_external_candidates=sorted(external),missing_candidates=sorted(missing),
                removed_definitions_still_read_on_pc=sorted((pdefs-vdefs)&ploads),
                identical=sorted(identical),differences=changed)


if __name__=="__main__":
    parser=ArgumentParser(description=__doc__)
    parser.add_argument("vita",type=Path)
    parser.add_argument("game",type=Path)
    parser.add_argument("report",type=Path)
    args=parser.parse_args()
    with (args.vita/"packfiles.psarc").open("rb") as f:
        result=compare(Archive(f),args.game)
    args.report.write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    print(len(result["identical"]),"identical",len(result["differences"]),"different")
