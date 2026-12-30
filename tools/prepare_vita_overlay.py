"""Build a local HKS overlay from the user's PC and Vita packs. Never rewrite either install."""
from argparse import ArgumentParser
import json
from pathlib import Path
from hashlib import sha256
from struct import pack, unpack_from

from audit_vita_sync import Archive, entries, functions

def u(b,i):
    return unpack_from(">I",b,i)[0]

def word(i):
    return pack(">I",i)

def string(s):
    return word(len(s)+1)+s.encode("ascii")+b"\0"

def fingerprint(b):
    h=14695981039346656037
    for x in b:
        h=((h^x)*1099511628211)&0xffffffffffffffff
    return h

class Proto:
    """All HKS opcodes are word aligned in the file, even in nested prototypes."""
    def __init__(self,data,start):
        self.header=data[start:start+13]
        n=u(data,start+13)
        i=(start+20)&~3
        self.code=list(unpack_from(f">{n}I",data,i))
        i+=4*n
        self.constants=[]
        count=u(data,i)
        i+=4
        for _ in range(count):
            j=i
            tag=data[i]
            if tag not in (0,1,3,4): raise ValueError(tag)
            i+=1+(4+u(data,i+1) if tag==4 else (0,1,0,4)[tag])
            self.constants.append(data[j:i])
        debug=i
        i+=12
        i+=4+u(data,i)
        i+=4+u(data,i)
        self.debug=data[debug:i]
        self.lines=data[i+4:i+4+4*u(data,i)]
        i+=4+len(self.lines)
        j=i
        for skip in (8,0):
            count=u(data,i)
            i+=4
            for _ in range(count):
                i+=4+u(data,i)+skip
        self.locals=data[j:i]
        self.children=[]
        count=u(data,i)
        i+=4
        for _ in range(count):
            child=Proto(data,i)
            self.children.append(child)
            i=child.end
        self.end=i

    def emit(self,out):
        out.extend(self.header+word(len(self.code)))
        out.extend(b"_"*((-len(out))%4))
        out.extend(pack(f">{len(self.code)}I",*self.code))
        out.extend(word(len(self.constants))+b"".join(self.constants))
        out.extend(self.debug+word(len(self.lines)//4)+self.lines+self.locals+word(len(self.children)))
        for c in self.children: c.emit(out)

    def key(self,name):
        raw=b"\4"+string(name)
        if raw not in self.constants: self.constants.append(raw)
        return self.constants.index(raw)

def checkpoint_exports(pc,vita,first):
    # Both shipped ride modules save the older NRH name. OnCheckpointLoaded
    # looks up that string in _G. Keep existing saves usable by exporting
    # the actual, capture-free PC callback a second time at module setup.
    saved="NRH_Zone01a_CheckpointLoad"
    target="NewRide_Zone01a_CheckpointLoad"
    if saved.encode()+b"\0" not in pc: return []
    for body in (pc,vita):
        funcs=functions(body)
        _,words,keys=funcs[0]
        if saved in keys: return []
        if not any(n=="NewRide_Zone01a_SaveCheckpoint" and "SaveCheckpoint" in k and saved in k
                   for n,w,k in funcs):
            raise ValueError("unrecognized ride checkpoint writer")
        exports=[i for i,w in enumerate(words) if w>>25==27 and keys[(w>>8)&0x1ffff]==target]
        if len(exports)!=1 or not exports[0] or words[exports[0]-1]>>25!=66:
            raise ValueError("missing or captured ride checkpoint callback")
        i=exports[0]
        if (words[i-1]&255)!=(words[i]&255):
            raise ValueError("ride checkpoint register mismatch")
        if body is pc: closure=(words[i-1]&~255)|first
    return [(closure,saved)]


def merge(pc,vita,selected):
    """Retain all PC initializers. Append only networking closures, sharing the original lexical slots."""
    dst,src=Proto(pc,238),Proto(vita,238)
    if pc[:238]!=vita[:238] or dst.code[-1]!=0x12020000: raise ValueError("unknown HKS build")
    _,_,names=functions(vita)[0]
    local_names={n for n,_,_ in functions(pc)}
    first=u(dst.header,9)
    if first>240: raise ValueError("register overflow")
    code=[]
    found=set()
    for i,w in enumerate(src.code):
        if w>>25!=66: continue
        j=i+1
        while src.code[j]>>25==76: j+=1
        if src.code[j]>>25!=27: continue
        name=names[(src.code[j]>>8)&0x1ffff]
        if name not in selected: continue
        closure=src.children[(w>>8)&0x1ffff]
        captures=src.code[i+1:j]
        if captures and dst.locals!=src.locals:
            # Local debug ranges move when instructions are inserted. Verify
            # names and register order, not PC offsets.
            def slots(t):
                i=4
                result=[]
                for _ in range(u(t,0)):
                    n=u(t,i)
                    result.append(t[i+4:i+4+n])
                    i+=12+n
                return result
            if slots(dst.locals)!=slots(src.locals): raise ValueError((name,"captured locals differ"))
        if name in found: raise ValueError(("duplicate definition",name))
        found.add(name)
        key=dst.key("EM2DXOnline_"+name if name in local_names else name)
        code.append((66<<25)|(len(dst.children)<<8)|first)
        code.extend(captures)
        dst.children.append(closure)
        code.append((27<<25)|(key<<8)|first)
    if found!=selected: raise ValueError(("missing globals",selected-found))
    for closure,name in checkpoint_exports(pc,vita,first):
        code.extend([closure,(27<<25)|(dst.key(name)<<8)|first])
    dst.header=dst.header[:9]+word(first+1)
    if dst.lines:
        if len(dst.lines)!=4*len(dst.code): raise ValueError("line table")
        # Havok reserves this entire block before reading line numbers and
        # locals. Growing the instruction table also grows the debug heap.
        dst.debug=word(u(dst.debug,0)+4*len(code))+dst.debug[4:]
        dst.lines+=dst.lines[-4:]*len(code)
    dst.code[-1:-1]=code
    out=bytearray(pc[:238])
    dst.emit(out)
    out.extend(pc[dst.end:])
    # A second parser verifies both halves independently.
    old,added=functions(pc),functions(vita)
    check=functions(out)
    if check[1:len(old)]!=old[1:] or any(c not in added for c in check[len(old):]):
        raise ValueError("HKS round trip changed a function")
    return bytes(out)

def prepare(vita,game,audit,diff,out):
    modules=[]
    changes={d["name"]:d for d in diff["differences"]}
    planned={}
    events={}
    for r in audit["scripts"]:
        name=r["script"].lower()
        if name not in changes:continue
        for v in r["references"]:
            if v["name"] not in ("SyncScriptCall","SyncScriptHandleCall","IsNetworkClient",
                                  "IsNetworkConnected","NetworkSyncRotateToPosition","GetNetworkPlayer"): continue
            if v["call"] is None: raise ValueError(v)
            planned.setdefault(name,(r["pak"],set()))[1].add(r["function"])
            if v["name"].startswith("SyncScript"):
                literal=v["literals"][0]
                if len(v["literals"])==1:
                    events.setdefault(name,set()).add(literal)
    for name,(pak,selected) in sorted(planned.items()):
        row=changes[name]
        selected.update(row["vita_only"])
        raw=next(b for n,b in entries(vita.read(vita.paths.index(pak)+1)) if n.lower()==name)
        pc=next(b for n,b in entries((game/"packfiles"/pak).read_bytes()) if n.lower()==name)
        if sha256(raw).hexdigest()!=row["vita_hash"] or sha256(pc).hexdigest()!=row["pc_hash"]:
            raise ValueError(("rerun audits for this build",name))
        body=merge(pc,raw,selected)
        modules.append((name,pc,body,sorted(selected)))
    out.mkdir(parents=True,exist_ok=True)
    manifest=[]
    for name,pc,body,selected in modules:
        (out/name).write_bytes(body)
        manifest.append(dict(name=name,pc=fingerprint(pc),overlay=fingerprint(body),
                             functions=selected,commands=sorted(events.get(name,()))))
    (out/"manifest.json").write_text(json.dumps(manifest,indent=2))
    commands=sorted(set().union(*events.values()))
    if len(commands)!=80:
        raise ValueError("Recheck authored action numbers for this build")
    definitions=[]
    for i,s in enumerate(commands,1):
        definitions.append(f'bind({i},{json.dumps(s)},function(v) {s} end)')
        if "(" in s:
            callback=s.split("(",1)[0]
            if not callback.isidentifier():
                raise ValueError(("unexpected callback",s))
            definitions.append(f'ready[{i}]=function() return {callback} ~= nil end')
    template=Path(__file__).with_name("vita_bridge.lua").read_text(encoding="utf-8")
    source=template.replace("-- ACTIONS","\n".join(definitions)).encode("ascii")
    (out/"bridge.lua").write_bytes(source)
    # Only compatibility fingerprints belong in the code repository.
    metadata=['// Local compatibility checks. Generated by prepare_vita_overlay.py.',
              f'{{"bridge.lua",0,0x{fingerprint(source):016x}ull}},']
    for m in manifest:
        metadata.append(f'{{"{m["name"]}",0x{m["pc"]:016x}ull,0x{m["overlay"]:016x}ull}},')
    (out/"vita_scripts.inc").write_text("\n".join(metadata)+"\n")
    print(len(modules),"modules",sum(len(m["functions"]) for m in manifest),"functions")

if __name__=="__main__":
    p=ArgumentParser(description=__doc__)
    for n in ("vita","game","reports","out"):p.add_argument(n,type=Path)
    args=p.parse_args()
    with (args.vita/"packfiles.psarc").open("rb") as f:
        prepare(Archive(f),args.game,json.loads((args.reports/"vita-sync.json").read_text()),
                json.loads((args.reports/"vita-lua.json").read_text()),args.out)
