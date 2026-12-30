"""Check the installed PC menus using the same structural delta as the game hook."""
import struct
import subprocess
import sys
import zlib
import hashlib
from pathlib import Path


def movie(path):
    data = path.read_bytes()
    base = 32 + struct.unpack_from("<I", data, 16)[0]
    count = struct.unpack_from("<I", data, 32)[0]
    for i in range(count):
        size, compressed, reserved, _, tag, _ = struct.unpack_from("<4I4sI", data, 36+24*i)
        if tag == b"\0XFG":
            result = zlib.decompress(data[base:base+compressed])
            assert len(result) == size
            return result
        base += reserved
    raise ValueError(path)


def remark_sites(packfiles, runner):
    from audit_coop_encounters import scripts
    from check_boss_rolls import functions
    from collections import Counter
    targets = {"Global_Gus_FoundCloth":1, "Gus_FoundObject":2,
               "Util_Mickey_BeckonExit":4, "Util_Oswald_BeckonExit":8}
    controls = {"Global_Gus_UnlockedSpirit", "Generic_Mickey_EarthquakeReact",
                "EM2_Gus_HiddenMickeyFound", "EM2_Gus_HiddenOswaldFound", "MSN_Gus_TVPrompt",
                "EM2_Gus_PaintedPhoneBox", "DBC_Gus_TutorialCloth", "OST_Gus_FoundFiddle"}
    totals=Counter()
    payload=bytearray()
    for pak in sorted(packfiles.glob("*.pak")):
        for _,body in scripts(pak):
            if not any(s.encode() in body for s in (*targets,*controls)):
                continue
            for name,words,constants in functions(body):
                if not any(s in targets or s in controls for s in constants):
                    continue
                code=words[:46]
                payload+=struct.pack("<B%dI"%len(code),len(code),*code)
                for i in range(64):
                    value=constants[i] if i<len(constants) else None
                    text=value.encode() if isinstance(value,str) else b""
                    if len(text)>95:
                        text=b""
                    payload+=bytes([len(text)])+text
                for j,word in enumerate(code):
                    expected=[0,0]
                    if j and word>>25==2 and code[j-1]>>25==25:
                        key=constants[(code[j-1]>>8)&0x1ffff]
                        if key in targets:
                            calls=[t for t in ("FireSequence","ForceSequence") if t in constants]
                            assert len(calls)==1 and word&0x1ffff00==0x60100,(name,key,calls)
                            expected[calls[0]=="ForceSequence"]=targets[key]
                            totals[key]+=1
                    payload+=bytes(expected)
    assert totals==dict(zip(targets,[15,8,2,2])),totals
    subprocess.run([runner,"--remark-sites"],input=payload,check=True)


def reaction_sites(packfiles, runner):
    from audit_coop_encounters import entries
    groups = [
        "Mickeyidle bunniesMickey bunniesOswald MickeyhitNPC hitbyPlayer",
        "attacking shocking", "whilegliding tossing", "invisible indelible", "onrespawn onrevive"
    ]
    expected = {"react_"+key: 1<<i for i,group in enumerate(groups) for key in group.split()}
    lines = {Path(n).stem:b for n,b in entries(packfiles/"_Dynamic.pak",b".bsq") if n.startswith("react_")}
    assert len(lines)==24 and expected.keys()<=lines.keys()
    assert all(b"Oswald" in lines[k] for k in expected)
    names = list(lines)+["Generic_Mickey_EarthquakeReact","react_Mickeyidle2",
                         "react_attacking_story","react_readyforglide","react_revive","react_fairy"]
    result = subprocess.run([runner,"--reaction-sites"],text=True,input="\n".join(names),
                            capture_output=True,check=True)
    assert result.stdout.splitlines()==[f"{n} {expected.get(n,0)}" for n in names]
    print("Oswald reactions: 13 optional lines across 5 groups, 11 untouched BSQs and 6 controls")


def quake_sites(packfiles, runner):
    # The fixed block offsets below are only valid for the shipped HKS chunk.
    # Never write a modified chunk back to the game or the local capture.
    path = packfiles / "meanstreetnorth_scripting.pak"
    data = path.read_bytes()
    base = 32 + struct.unpack_from("<I", data, 16)[0]
    count = struct.unpack_from("<I", data, 32)[0]
    pool = 36 + 24*count
    for i in range(count):
        size, compressed, reserved, _, tag, offset = struct.unpack_from("<4I4sI", data, 36+24*i)
        if data.startswith(b"Prefab_EarthQuake_Event.lua\0",pool+offset):
            chunk = data[base:base+compressed]
            if size != compressed:
                chunk = zlib.decompress(chunk)
            break
        base += reserved
    else:
        raise ValueError("Missing random quake prefab")
    assert hashlib.sha256(chunk).hexdigest() == "09ecac7375e1b217ff0502c57180a0ec342dcf88168c982e08028ea164a537f2"
    assert struct.unpack_from(">I", chunk, 0xb98)[0] == 179
    words = struct.unpack_from(">179I", chunk, 0xb9c)
    payload = bytearray(struct.pack("<179I", *words))
    pos = 0xe68
    assert struct.unpack_from(">I",chunk,pos)[0] == 78
    pos += 4
    literals = {}
    for i in range(78):
        tag = chunk[pos]
        pos += 1
        text = b""
        if tag == 4:
            n = struct.unpack_from(">I",chunk,pos)[0]
            pos += 4
            text = chunk[pos:pos+n-1]
            pos += n
            literals[i] = text
        else:
            pos += {0:0, 1:1, 3:4}[tag]
        payload += bytes([len(text)]) + text
    # R2 holds the native function, R3 and later hold arguments. Check
    # the GETGLOBAL and CALL operands independently of the C++ fixture.
    for load, call, name in [(28,34,b"Rumble"),(35,42,b"Rumble"),(43,49,b"AudioPostEventOn"),
                             (58,114,b"ShakeCamera"),(116,124,b"ShakeCamera"),(169,177,b"FireSequence")]:
        assert words[load]>>25 == 91 and words[load]&255 == 2
        assert literals[words[load]>>8 & 0x1ffff] == name
        assert words[call]>>25 == 2 and words[call]&0xffff == 0x102
    subprocess.run([runner, "--quake-sites"], input=payload, check=True)


def actions(data, begin, end):
    while begin < end:
        at = begin
        op = data[begin]
        begin += 1
        n = 0
        if op >= 128:
            n = int.from_bytes(data[begin:begin+2], "little")
            begin += 2
        assert begin+n <= end
        yield at, op, data[begin:begin+n], begin+n
        begin += n


def check(path, runner):
    raw = movie(path)
    after = subprocess.run([runner], input=raw, stdout=subprocess.PIPE, check=True).stdout
    start = raw.index(b"__Packages.em2.options.Options\0")+len(b"__Packages.em2.options.Options\0")+8
    end = start + 0x2e62
    assert len(raw) == len(after) and after[:start] == raw[:start] and after[end:] == raw[end:]
    body = after[start:end]
    assert b"em2dx / Screen\0" not in body
    for symbol in (b"em2dx",b"GenericButton",b"SettingToggle",b"attachMovie",b"heading",b"widgets",b"back",b"returnTo",b"rows"):
        assert symbol+b"\0" in body, symbol
    # Shortening the trace pool must leave the class guard aimed at the
    # same tail. The embedded DefineFunction2 headers use relative offsets.
    assert body[0]==0x88 and int.from_bytes(body[3:5],"little")==199
    before_method = body.index(b"\x8e\x08\x00\x00\x00\x00\x03\x19")
    guards = [n+int.from_bytes(arg,"little",signed=True)
              for _,op,arg,n in actions(body,0,before_method) if op==0x9d]
    assert guards[-1] == len(body) - 2
    invalid = bytearray(raw)
    invalid[start+100] ^= 1
    assert subprocess.run([runner], input=invalid, stdout=subprocess.PIPE).returncode == 1
    count = 0
    for _, op, payload, begin in actions(after, start, end):
        if op != 0x8e:
            continue
        count += 1
        finish = begin + int.from_bytes(payload[-2:], "little")
        assert finish < end
        body = list(actions(after, begin, finish))
        targets = {a[0] for a in body} | {finish}
        for _, code, arg, following in body:
            assert code != 0
            if code in (0x99, 0x9d):
                assert len(arg) == 2 and following + int.from_bytes(arg, "little", signed=True) in targets
    assert count == 28
    from options_session import exercise
    exercise(after[start:end], actions, runner)
    print(path.name, count, "methods, branch targets, bounds, incompatible movie rejection OK")


def check_guest_resume(movie,offset):
    # Exercise the emitted TopMenu branch, including both fallback jumps.
    from options_session import pushed
    pool=movie[offset+5:].split(b'\0',136)
    pool=[s.decode('latin1') for s in pool[:136]]
    start=movie.index(b'dxResume',offset)-10
    for requested,saved in ((False,True),(True,False),(True,True)):
        level={'dxResume':requested}
        calls=[]
        pc=start
        stack=[]
        for _ in range(32):
            _,op,arg,pc=next(actions(movie,pc,len(movie)))
            if op==0x96:stack.extend(pushed(arg,pool,{1:'title'}))
            elif op==0x1c:
                assert stack.pop()=='_level0'
                stack.append(level)
            elif op==0x4e:
                key=stack.pop()
                stack.append(stack.pop()[key])
            elif op==0x4f:
                value,key,obj=stack.pop(),stack.pop(),stack.pop()
                if obj=='title':
                    assert key=='_visible' and value and not (requested and saved)
                    break
                obj[key]=value
            elif op==0x12:stack.append(not stack.pop())
            elif op==0x9d:
                if stack.pop():pc+=int.from_bytes(arg,'little',signed=True)
            elif op==0x52:
                name,obj,count=stack.pop(),stack.pop(),stack.pop()
                assert count==0 and not level['dxResume']
                if name=='IsSavedGamePresent':
                    assert obj is level
                    stack.append(saved)
                else:
                    assert obj=='title' and name=='_goMainAction'
                    calls.append(name)
                    stack.append(None)
            elif op==0x17:stack.pop()
            elif op==0x3e:
                assert requested and saved
                break
            else:raise AssertionError(hex(op))
        else:raise AssertionError('TopMenu did not exit')
        assert len(calls)==int(requested and saved) and not level['dxResume']
    print('TopMenu automatic Continue, no-save fallback and normal entry OK')

def check_shell(path,runner,offset):
    raw=movie(path)
    result=subprocess.check_output([runner],input=raw)
    assert len(raw)==len(result)
    credit=b'Remastered by Bloticle\0'
    if path.stem=='UIMainMenu':
        check_guest_resume(result,offset)
        def read_tag(pos, kind):
            head=int.from_bytes(result[pos:pos+2],'little')
            assert head>>6==kind and (head&63)<63
            end=pos+2+(head&63)
            return result[pos+2:end],end
        pos=0x2582
        def bits(p,start,n):
            src=int.from_bytes(result[p:p+12],'big')
            return (src>>(96-start-n))&((1<<n)-1)
        assert bits(0x2544,70,14)==133*20
        assert bits(0x2551,27,16)==(133+296)*20
        for old in (0x2588,0x25c1,0x25fc):
            field,pos=read_tag(pos,37)
            if old==0x2588:
                footer=field[2:30]
                assert field[:14]==raw[old:old+14] and field[14:16]==(16*20).to_bytes(2,'little')
                assert field[20]==2 and not field[30]
            else:
                assert field[:30]==raw[old:old+30]
        field,pos=read_tag(pos,37)
        assert field[2:30]==footer
        assert field[30:].startswith(credit) and result.count(credit)==1
        key,pos=read_tag(pos,37)
        assert key[30:]==b'Space\0' and key[16:20]==b'\xff'*4
        shape,pos=read_tag(pos,2)
        assert shape==raw[0x2637:0x2663]
        space,pos=read_tag(pos,39)
        assert space[:12]==raw[0x2669:0x2675] and space[17:19]==key[:2] and space[-4:]==raw[0x2675:0x2679]
        assert int.from_bytes(space[19:23],'big') == (12<<25)|((-99*20 & 4095)<<13)|(9*20<<1)
        shape,pos=read_tag(pos,2)
        button,pos=read_tag(pos,39)
        assert shape==raw[0x267f:0x26a1] and button==raw[0x26a7:0x26b7]
        assert result[pos:pos+2]==b'\xff\x09'
        assert pos+6+int.from_bytes(result[pos+2:pos+6],'little')==0x2a10
        action,pos=read_tag(pos+10,12)
        assert action==raw[0x26c7:0x26d5]
        bg,pos=read_tag(pos,26)
        assert bg==raw[0x26d7:0x26dd]
        def translation(matrix):
            v=int.from_bytes(matrix,'big')
            assert v>>33==16
            return (v>>17&65535,v>>1&65535)
        for name,y in ((b't_copyright',519),(b't_presstostart',405),(b't_seperator',441)):
            placement,pos=read_tag(pos,26)
            assert placement[10:]==name+b'\0'
            assert translation(placement[5:10])==(525*20,y*20)
        placement,pos=read_tag(pos,26)
        assert placement[:5]==b'\x06\x07\x00'+field[:2]
        assert translation(placement[5:])==(525*20,541*20)
        for p,x,y in ((0x2734,589,437),(0x274c,655,436)):
            placement,pos=read_tag(pos,26)
            assert translation(placement[5:10])==(x*20,y*20)
            assert placement[10:]==raw[p+16:p+24]
        assert pos==0x2764
    else:
        assert credit not in result
    for pos,op,h,begin in actions(result,offset,len(result)):
        if op==0:break
        if op!=0x8e:continue
        end=begin+int.from_bytes(h[-2:],"little")
        code=list(actions(result,begin,end))
        targets={a for a,_,_,_ in code}|{end}
        for a,c,d,f in code:
            if c in (0x99,0x9d):
                assert len(d)==2 and f+int.from_bytes(d,'little',signed=True) in targets,(path,hex(a),d)
        assert code and code[-1][3]==end
    print(path.name, 'branch targets OK')

if __name__ == "__main__":
    for name,offset in [("UIMainMenu",0xc80a),("UIPauseMenu",0x12928)]:
        check_shell(Path(sys.argv[1])/(name+".pak"),sys.argv[2],offset)
    quake_sites(Path(sys.argv[1]),sys.argv[2])
    reaction_sites(Path(sys.argv[1]),sys.argv[2])
    remark_sites(Path(sys.argv[1]),sys.argv[2])
    for menu in ("UIOptions.pak", "UIPauseOptions.pak"):
        check(Path(sys.argv[1]) / menu, sys.argv[2])
