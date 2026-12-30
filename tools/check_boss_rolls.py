"""Check HKS call sites in the installed Windows game. Read-only, no game process required."""
import argparse
import ast
from pathlib import Path
import re
import struct
import subprocess
import pefile
from audit_coop_encounters import FILES, scripts, ROOT

# Call PC, position in RollPositions, inclusive integer bounds. An empty
# tuple means the original fractional draw. Check the supplied bounds
# independently of the native matcher.
SITES = {
    "FTL_BlotworxDragon_OswaldActivity": [(31, 0, ()), (43, 1, (1, 6))],
    "Mech_SuctionItemImpulse2": [(18, 2, ()), (27, 3, (-1, 1))],
    "MechTurret_ArrivedAtPatrolNode": [(18, 8, (1, 7))],
    "NewRide_SpawnThinner": [(13, 4, (1, 2))],
    "NewRide_OnAnimEvent": [(11, 5, (1, 2))],
    "AI_MadDoctorSpider_AttackController": [(47, 6, (10,)), (56, 7, (11,))],
}

def functions(data):
    """Read the Steam big-endian HKS chunk and its debug function names."""
    def u(pos):
        return struct.unpack_from(">I", data, pos)[0]

    def read(pos):
        n = u(pos+13)
        pos = (pos+20) & ~3
        words = struct.unpack_from(f">{n}I", data, pos)
        pos += 4*n
        count = u(pos)
        pos += 4
        constants = []
        for _ in range(count):
            kind = data[pos]
            pos += 1
            if kind == 0:
                value = None
            elif kind == 1:
                value = bool(data[pos])
                pos += 1
            elif kind == 3:
                value = struct.unpack_from(">f", data, pos)[0]
                pos += 4
            elif kind == 4:
                value = data[pos+4:pos+3+u(pos)].decode("latin1")
                pos += 4+u(pos)
            else:
                raise ValueError((kind,pos))
            constants.append(value)
        pos += 12
        pos += 4+u(pos)
        name = data[pos+4:pos+3+u(pos)].decode("latin1")
        pos += 4+u(pos)
        pos += 4+4*u(pos)
        for skip in (8,0):
            items = u(pos)
            pos += 4
            for _ in range(items):
                pos += 4+u(pos)+skip
        result.append((name,words,constants))
        children = u(pos)
        pos += 4
        for _ in range(children):
            pos = read(pos)
        return pos

    result = []
    assert data.startswith(b"\x1bLuaQ\r") and data[230:237]==b"TSTRUCT"
    end = read(238)
    assert end in (len(data),len(data)-8)
    return result

def check_engine(path):
    exe = pefile.PE(str(path),fast_load=True)
    image = exe.get_memory_mapped_image()
    base = exe.OPTIONAL_HEADER.ImageBase
    code = (ROOT/"src/fixes/local_coop.cpp").read_text(encoding="utf8")
    guards = code.split("bool installBossRolls() {")[1].split("return false;")[0]
    checks = re.findall(r'g\.match\((0x\w+),("[^"]+")\)',guards)
    refs = re.findall(r'g\.get<uintptr_t>\((0x\w+)\)!=g.at\((0x\w+)\)',guards)
    assert len(checks)==13 and len(refs)==6
    for addr,expected in checks:
        assert image.startswith(ast.literal_eval("b"+expected),int(addr,16)-base),addr
    for addr,target in refs:
        assert struct.unpack_from("<I",image,int(addr,16)-base)[0]==int(target,16),addr
    print("Verified",len(checks),"Steam instructions/strings and",len(refs),"addresses",flush=True)

def test(game,runner):
    check_engine(game/"DEM2_unpacked.exe")
    buf = bytearray()
    found = []
    for fight,paks in enumerate(FILES.values(),1):
        for pak in paks:
            for _,chunk in scripts(game/"packfiles"/(pak+".pak")):
                for name,words,k in functions(chunk):
                    expected = bytearray([9]*57)
                    for i,site,limits in SITES.get(name,[]):
                        assert words[i]>>25 in (2,69)
                        if site==8:
                            assert words[i]==0x04080201
                            assert words[i-6]>>25==91 and k[words[i-6]>>8 & 0x1ffff]=="MT_GetTurretRandom"
                        else:
                            assert ((words[i]>>17)&255)==len(limits)+1
                            first = i-len(limits)-5
                            assert words[first]>>25==91 and k[words[first]>>8 & 0x1ffff]=="math"
                            assert words[first+2]>>25==73 and k[words[first+2]>>8 & 255]=="random"
                        for arg,limit in enumerate(limits):
                            load = words[i-len(limits)+arg]
                            assert load>>25==25 and k[load>>8 & 0x1ffff]==limit
                        expected[i] = site
                        found.append(site)
                        print(name,i,limits,flush=True)
                    if not words:
                        continue
                    buf.append(fight)
                    buf += struct.pack("<57I",*(words[:57]+(0,)*max(0,57-len(words))))
                    buf += expected
                    for s in (k[:64]+[None]*max(0,64-len(k))):
                        if isinstance(s,float):
                            buf += struct.pack("<Bf",255,s)
                            continue
                        text = s.encode("latin1") if isinstance(s,str) and len(s)<128 else b""
                        buf.append(len(text))
                        buf += text
    assert sorted(found)==list(range(9)),found
    subprocess.run([runner],input=buf,check=True)

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game",type=Path)
    parser.add_argument("runner",type=Path)
    args=parser.parse_args()
    test(args.game,args.runner)
