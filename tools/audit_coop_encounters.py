"""Check the staged encounter binding names and x86 guards without launching the game."""
import argparse
import ast
from pathlib import Path
import re
import struct
import zlib
import pefile

ROOT=Path(__file__).resolve().parent.parent
FILES={
    'Dragon':['ftl_blotworxdragon_01a_normalplaythrough'],
    'Prescott':['ftl_prescottsarena_01a_main','ftl_prescottsarena_02a_main'],
    'Ride':['mst_maddoctornewride_01a_main','mst_maddoctornewride_01a_main_player']
}

def entries(pak,suffix):
    data=pak.read_bytes()
    if data[:4]!=b'PAK ':
        raise ValueError(pak)
    offset=32+struct.unpack_from('<I',data,16)[0]
    count=struct.unpack_from('<I',data,32)[0]
    for i in range(count):
        size,n,pad,_,_,name=struct.unpack_from('<6I',data,36+i*24)
        name=data[36+count*24+name:36+count*24+name+256].split(b'\0',1)[0]
        raw=data[offset:offset+n]
        offset+=pad
        if name.lower().endswith(suffix):
            body=zlib.decompress(raw) if n!=size else raw
            if len(body)!=size:
                raise ValueError(name)
            yield name.decode(),body

def scripts(pak):
    for name,body in entries(pak,b'.lua'):
        if not body.startswith(b'\x1bLua'):
            raise ValueError(name)
        yield name,body

def main(game,exe):
    fields=re.findall(r'\{Fight::(\w+),"([^"]+)"\}',(ROOT/'src/net/encounter.hpp').read_text())
    if not fields:
        raise ValueError('Missing encounter definitions')
    for group,paks in FILES.items():
        tables=[entry for p in paks for entry in scripts(game/'packfiles'/(p+'.pak'))]
        for fight,key in fields:
            if fight!=group:
                continue
            name=key.encode()+b'\0'
            hits=[n for n,b in tables if struct.pack('>I',len(name))+name in b]
            if not hits:
                raise ValueError(key)
            print(group,key,','.join(hits))
    pe=pefile.PE(str(exe),fast_load=True)
    memory=pe.get_memory_mapped_image()
    source=(ROOT/'src/fixes/coop_encounter.hpp').read_text()
    checks=re.findall(r'g\.match\((0x[0-9a-f]+),("[^"]+")\)',source)
    if len(checks)<8:
        raise ValueError('Missing native checks')
    for address,literal in checks:
        index=int(address,16)-pe.OPTIONAL_HEADER.ImageBase
        expected=ast.literal_eval('b'+literal)
        if memory[index:index+len(expected)]!=expected:
            raise ValueError(address)
    operands=re.findall(r'g\.get<uintptr_t>\((0x[0-9a-f]+)\)!=g\.at\((0x[0-9a-f]+)\)',source)
    if len(operands)!=3:
        raise ValueError('Missing address checks')
    for address,target in operands:
        index=int(address,16)-pe.OPTIONAL_HEADER.ImageBase
        if struct.unpack_from('<I',memory,index)[0]!=int(target,16):
            raise ValueError(address)
    print(len(operands),'relocatable addresses verified')
    print(len(checks),'guard byte sequences and',len(fields),'script constants matched. Runtime presence still needs a trace.')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game',type=Path)
    parser.add_argument('exe',type=Path)
    args=parser.parse_args()
    main(args.game,args.exe)
