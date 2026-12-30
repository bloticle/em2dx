"""Read-only PSARC / HKS audit of a locally installed Vita copy against PC."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import struct
import zlib

import pefile
from check_boss_rolls import functions


class Archive:
    def __init__(self, file):
        self.file = file
        magic, _, codec, size, stride, count, self.block, _ = struct.unpack(">4sI4s5I", file.read(32))
        if (magic, codec, stride, self.block) != (b"PSAR", b"zlib", 30, 65536):
            raise ValueError("Expected PCSA00110 PSARC")
        self.records = [file.read(stride) for _ in range(count)]
        self.lengths = file.read(size - file.tell())
        self.paths = self.read(0).decode().splitlines()
        if len(self.paths) != count - 1:
            raise ValueError("Bad PSARC manifest")

    def read(self, i):
        rec = self.records[i]
        first = int.from_bytes(rec[16:20], "big")
        size = int.from_bytes(rec[20:25], "big")
        self.file.seek(int.from_bytes(rec[25:30], "big"))
        out = bytearray()
        for j in range((size + self.block - 1) // self.block):
            n = struct.unpack_from(">H", self.lengths, 2*(first+j))[0] or self.block
            data = self.file.read(n)
            if n != min(size-len(out), self.block):
                data = zlib.decompress(data)
            out.extend(data)
        if len(out) != size:
            raise ValueError(i)
        return bytes(out)


def entries(data, suffixes=(".lua", ".gfx", ".bin", ".bsq")):
    if data[:4] != b"PAK ":
        return
    offset = 32 + struct.unpack_from("<I", data, 16)[0]
    count = struct.unpack_from("<I", data, 32)[0]
    for i in range(count):
        size, n, pad, _, tag, ptr = struct.unpack_from("<4I4sI", data, 36+i*24)
        at = 36 + count*24 + ptr
        name = data[at:at+512].split(b"\0")[0].decode("latin1")
        if name.lower().endswith(suffixes):
            raw = data[offset:offset+n]
            body = zlib.decompress(raw) if n != size else raw
            if len(body) != size:
                raise ValueError(name)
            yield name, body
        offset += pad


def script_table(data):
    return {name:(words,constants) for name,words,constants in functions(data)}


def references(code,k,names):
    refs = []
    for pos,w in enumerate(code):
        idx=(w>>8)&0x1ffff
        if w>>25==91 and idx<len(k) and k[idx] in names:
            # GETGLOBAL alone isn't a call. Record the next CALL on
            # the same register in this short straight-line window.
            reg=w&255
            preview=[]
            call=None
            for j in range(pos+1,min(len(code),pos+25)):
                u=code[j]
                if u>>25 in (91,25) and (u&255)==reg:
                    break
                if u>>25 in (2,69) and (u&255)==reg:
                    call=j
                    break
                if u>>25==25 and (u>>8)&0x1ffff<len(k):
                    preview.append(k[(u>>8)&0x1ffff])
            refs.append(dict(load=pos,name=k[idx],call=call,literals=preview[:3]))
    return refs


def steam_calls(folder):
    """Scan PC packages independently. Include duplicate locations but count a script body once."""
    seen = {}
    hits = []
    errors = []
    count = 0
    files = sorted(folder.glob("*.pak"))
    names = {"LevelManager_WaitingForStreamingSync","GetNetworkPlayer","IsNetworkClient",
             "IsNetworkServer","IsNetworkConnected","SyncScriptCall","SyncScriptHandleCall",
             "NetworkSyncRotateToPosition"}
    for path in files:
        for name,data in entries(path.read_bytes(),(".lua",)):
            count += 1
            key = hashlib.sha256(data).digest()
            if key in seen:
                seen[key].append(path.name)
                continue
            seen[key] = [path.name]
            try:
                for func,code,k in functions(data):
                    for ref in references(code,k,names):
                        hits.append(dict(packages=seen[key],script=name,function=func,**ref))
            except (ValueError,AssertionError,struct.error,IndexError) as exc:
                errors.append([path.name,name,repr(exc)])
    counts = Counter(r["name"] for r in hits if r["call"] is not None)
    return dict(packages=len(files),lua=count,distinct=len(seen),errors=errors,
                calls=counts,sites=hits)


def pc_bindings(exe):
    """Inspect only the known PC registration sites in the local analysis image."""
    if not exe.is_file():
        return None
    pe = pefile.PE(str(exe), fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    def at(va, n):
        return pe.get_data(va-base,n)
    def destination(va):
        code = at(va,5)
        if code[0]!=0xe8:
            raise ValueError(f"Unexpected call instruction at {va:x}")
        return va+5+struct.unpack_from("<i",code,1)[0]
    found = {}
    for va, name, call in ((0xf2b3be,"LevelManager_WaitingForStreamingSync",0xec6627),
                           (0x95b1b4,"GetNetworkPlayer",0x955c38)):
        handler, string = struct.unpack("<IxI",at(va-5,9))
        if at(string,len(name)+1) != name.encode()+b"\0" or not handler <= call < handler+80:
            raise ValueError("Unexpected Steam registration")
        target = destination(call)
        found[name] = dict(handler=hex(handler), target=hex(target),
                           constant_true=at(target,3)==bytes.fromhex("b001c3"),
                           fixed_slot_zero=at(handler+27,2)==bytes.fromhex("6a00"))
    pe.close()
    return found


def audit(archive, pc, steam_scan):
    hits, errors, movies, castle, binary = [], [], {}, {}, {}
    unique = set()
    copies = Counter()
    keywords = re.compile(r"SyncScript|Network|Adhoc|Multiplayer|IsHost|IsClient|IsOnline|StreamingSync|^Sync[A-Z]|[A-Za-z]+Sync$|LocalPlayer|RemotePlayer", re.I)
    for i, pak in enumerate(archive.paths,1):
        counterparts = None
        for name, data in entries(archive.read(i)):
            if name.lower().endswith(".gfx"):
                if name.lower() in ("lobby.gfx","startgame.gfx","mainmenu.gfx","hud.gfx","pausemenu.gfx"):
                    movies[name] = sorted(set(x.decode() for x in re.findall(rb"[ -~]{4,90}",data)
                        if re.search(rb"lobby|adhoc|host|multiplayer|player[12]|join|save|client|online|oswald|mickey|network|sync|disconnect",x,re.I)))
                continue
            if name.lower().endswith((".bin",".bsq")):
                for key in re.findall(rb"[A-Za-z_]*(?:SyncScript|NetworkSync|SyncEvent|NetSync|AdHoc|Multiplayer|Synchro)[a-zA-Z_]*",data,re.I):
                    binary.setdefault(key.decode(),pak+"/"+name)
                continue
            copies["lua"] += 1
            digest = hashlib.sha256(data).digest()
            if digest in unique:
                continue
            unique.add(digest)
            try:
                table = script_table(data)
            except (ValueError, AssertionError, struct.error, IndexError) as err:
                errors.append([pak,name,repr(err)])
                continue
            if name == "EM2_DarkBeautyCastle.lua":
                original = next(b for n,b in entries((pc/pak).read_bytes()) if n == name)
                steam = script_table(original)
                castle = dict(vita=len(table), pc=len(steam), unchanged=[n for n in table if table[n]==steam.get(n)],
                              changed=[n for n in table if n in steam and table[n]!=steam[n]],
                              added=sorted(table.keys()-steam.keys()),removed=sorted(steam.keys()-table.keys()))
                castle["flow"] = {
                    n: {label: [v for v in src.get(n, ([], []))[1] if isinstance(v, str)]
                        for label,src in (("steam",steam), ("vita",table))}
                    for n in sorted(table) if n.startswith(("DBC_Turn","DBC_Underhall","DBC_Electrical_"))
                }
            for func,(code,k) in table.items():
                if func == "(main chunk)":
                    continue
                names = [x for x in k if isinstance(x,str) and keywords.search(x)]
                if not names:
                    continue
                if counterparts is None:
                    counterparts = {n.lower():script_table(b) for n,b in entries((pc/pak).read_bytes())
                                    if n.lower().endswith(".lua")} if (pc/pak).is_file() else {}
                counterpart=counterparts.get(name.lower())
                # Shared prefabs can be packaged in a different sector on PC.
                if counterpart is None:
                    matches={r["packages"][0] for r in steam_scan["sites"]
                             if r["script"].lower()==name.lower() and r["function"]==func}
                    if len(matches)==1:
                        other=pc/next(iter(matches))
                        counterpart=next((script_table(b) for n,b in entries(other.read_bytes(),(".lua",))
                                          if n.lower()==name.lower()),None)
                        counterparts[name.lower()]=counterpart
                status = ("no matching file" if counterpart is None else
                          "new function" if func not in counterpart else
                          "identical" if counterpart[func]==(code,k) else "changed")
                refs = references(code,k,names)
                hits.append(dict(pak=pak,script=name,function=func,steam=status,constants=names,references=refs))
    counts=Counter(r["name"] for h in hits for r in h["references"] if r["call"] is not None)
    return dict(files=len(archive.paths),lua=copies["lua"],distinct=len(unique),errors=errors,castle=castle,
                call_candidates=counts,scripts=hits,movies=movies,binary=binary,
                steam_bindings=pc_bindings(pc.parent/"DEM2_unpacked.exe"))


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("vita",type=Path)
    parser.add_argument("game",type=Path)
    parser.add_argument("report",type=Path)
    args=parser.parse_args()
    steam=steam_calls(args.game/"packfiles")
    with (args.vita/"packfiles.psarc").open("rb") as arc:
        report=audit(Archive(arc),args.game/"packfiles",steam)
    report["steam_scan"]=steam
    args.report.write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    print({k:report[k] for k in ("files","lua","distinct")},len(report["errors"]),"unparsed")
