"""Read the Xbox retail input file from a local disc and merge Oswald controls into a separate PC XML."""
from pathlib import Path
import argparse
import struct
import xml.etree.ElementTree as ET

def disc_file(iso, name):
    with iso.open('rb') as f:
        def read(offset, size):
            f.seek(offset)
            data = f.read(size)
            if len(data) != size:
                raise ValueError("truncated Xbox image")
            return data
        for base in (0x2080000, 0, 0xfd90000):
            if read(base + 65536,20)==b'MICROSOFT*XBOX*MEDIA':
                break
        else:
            raise ValueError("no XDVDFS volume")
        sector, length = struct.unpack('<II',read(base+65556,8))
        for part in name.lower().split('/'):
            if length>8*1024*1024:
                raise ValueError("directory too large")
            data=read(base+sector*2048,length)
            pending,seen=[0],set()
            while pending:
                offset=pending.pop()
                if offset in seen:
                    raise ValueError("cyclic directory")
                seen.add(offset)
                left,right,sector,length,attr,n=struct.unpack_from('<HHIIBB',data,offset)
                if data[offset+14:offset+14+n].lower()==part.encode('ascii'):
                    break
                pending.extend(4*i for i in (left,right) if i)
            else:
                raise FileNotFoundError(name)
        if attr&16 or length>16*1024*1024:
            raise ValueError("unexpected file")
        return read(base+sector*2048,length)

def merge(pc, console, *, additions_only=False):
    source=ET.fromstring(console.rstrip(b'\0'))
    target=ET.fromstring(pc)
    devices={m.get('device') for m in target.iter('mapping')}
    if additions_only:
        pc=b'<input>\n  <context name="MainGame">\n  </context>\n  <context name="Menu">\n  </context>\n</input>\n'
        target=ET.fromstring(pc)
    keys={'LT':'L2','RT':'R2','LB':'L1','RB':'R1',**{'Pad'+i:'LPad'+i for i in ('Left','Right','Up','Down')}}
    newline=b'\r\n' if b'\r\n' in pc else b'\n'
    for ctx in ('MainGame','Menu'):
        path=f'context[@name="{ctx}"]'
        native=target.find(path)
        if native is None:
            raise ValueError('missing '+ctx)
        additions=[]
        for action in source.find(path).findall('action'):
            bindings=action.findall('xbox360/mapping')
            if not bindings or any(m.get('player')!='PlayerTwo' for m in bindings):
                continue
            for m in bindings:
                key=m.get('device').removeprefix('ID_Xbox360_')
                device='ID_Gamepad_'+keys.get(key,key)
                if device not in devices:
                    raise ValueError('unknown '+device)
                m.set('device',device)
            for element in action.findall('xbox360'):
                element.tag='win32'
            if native.find("action[@name='%s']"%action.get('name')) is None:
                additions.append(b'    '+ET.tostring(action,encoding='utf-8').strip().replace(b'\n',newline)+newline)
        start=pc.index(b'<context name="'+ctx.encode()+b'"')
        end=pc.rindex(b'\n',start,pc.index(b'</context>',start))+1
        pc=pc[:end]+b''.join(additions)+pc[end:]
        print(ctx,len(additions),'additional actions')
    ET.fromstring(pc)
    return pc

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('iso',type=Path)
    p.add_argument('pc',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--sidecar', action='store_true', help='emit only the Xbox controls for EM2DX runtime merging')
    args=p.parse_args()
    if args.output.resolve() in (args.pc.resolve(),args.iso.resolve()):
        p.error('use a separate output file')
    args.output.write_bytes(merge(args.pc.read_bytes(),disc_file(args.iso,'InputMapping_Final.xml'),additions_only=args.sidecar))
