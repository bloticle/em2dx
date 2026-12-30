"""Enable the two surviving Neverwas rumors from the local Steam installation."""
import argparse
import hashlib
import os
from pathlib import Path
import struct
import tempfile
import zlib

def require(ok, message):
    if not ok:
        raise ValueError(message)

def u(b, i):
    return struct.unpack_from('<I', b, i)[0]

def word(n):
    return struct.pack('<I', n)

def event_id(key):
    h = 2166136261
    for v in ('play_' + key).encode('ascii'):
        h = ((h * 16777619) & 0xffffffff) ^ v
    return word(h)

def parts(b):
    i = 0
    result = {}
    while i < len(b):
        tag = b[i:i+4]
        end = i + 8 + u(b,i+4)
        require(end <= len(b) and tag not in result, "Invalid bank")
        result[tag] = (i, memoryview(b)[i+8:end])
        i = end
    require(u(result[b'BKHD'][1],0) == 72, "Unexpected Wwise version")
    return result

def objects(h):
    i = 4
    table = {}
    for _ in range(u(h,0)):
        end = i + 5 + u(h,i+1)
        key = bytes(h[i+5:i+9])
        require(end <= len(h) and end >= i+9 and key not in table, "Invalid HIRC object")
        table[key] = bytes(h[i:end])
        i = end
    require(i == len(h), "HIRC size mismatch")
    return table

lines = ['gen_maledog_004','gen_femaledog_004']

radio_keys = tuple(f'aut_pete_{n:03d}' for n in range(1,19))

def bank(local, all_voice, caf, keys=None):
    src, dest = parts(all_voice), parts(local)
    s, d = src[b'BKHD'][1], dest[b'BKHD'][1]
    require(s[8:12] == d[8:12], "Language mismatch")
    lib = objects(src[b'HIRC'][1])
    idx, chunk = dest[b'HIRC']
    current = objects(chunk)
    additions = []
    if keys == radio_keys:
        # Pete is absent in both car banks. Retain his original routing
        # and mixer parameters, pruning unrelated Mean Street children.
        parent_id = bytes.fromhex('8a898133')
        parent = lib[parent_id]
        require(parent_id not in current and parent[0]==7 and len(parent)==64+4*u(parent,60)
                and parent[11:15]==bytes.fromhex('240c775b'), "Unrecognized Pete mixer")
        child_ids = {lib[lib[event_id(k)][13:17]][11:15] for k in keys}
        children = [parent[i:i+4] for i in range(64,len(parent),4) if parent[i:i+4] in child_ids]
        require(len(children)==len(keys)==len(child_ids), "Incomplete Pete mixer")
        payload = parent[5:60]+word(len(children))+b''.join(children)
        additions.append(parent[:1]+word(len(payload))+payload)
        current[parent_id] = additions[0]

    with caf.open('rb') as f:
        count = u(f.read(32),4)
        require(0 < count < 100000, "Invalid CAF count")
        streams = {key:(off,size) for key,off,size in struct.iter_unpack('<III',f.read(count*12))}
        for key in (lines if keys is None else keys):
            event = lib[event_id(key)]
            action = lib[event[13:17]]
            sound = lib[action[11:15]]
            require(event[0]==4 and u(event,9)==1 and action[0]==3 and action[9:11]==b'\x03\x04'
                    and action[-4:]==s[4:8] and sound[0]==2 and sound[13]==1
                    and sound[32:36] in current, "Unsupported voice graph "+key)
            off,size = streams[u(sound,17)]
            f.seek(off)
            require(f.read(4)==b'RIFF' and size>1024 and off+size<=caf.stat().st_size, "Missing voice stream")
            # Use the South bank's ID, as in the neighboring shipped Play events.
            for obj in (sound,action[:-4]+bytes(d[4:8]),event):
                require(obj[5:9] not in current, "Voice ID already in South bank")
                additions.append(obj)
    out = word(u(chunk,0)+len(additions))+bytes(chunk[4:])+b''.join(additions)
    result = local[:idx+4]+word(len(out))+out+local[idx+8+len(chunk):]
    parsed = objects(parts(result)[b'HIRC'][1])
    require(all(parsed[o[5:9]]==o for o in additions), "Voice verification failed")
    return result

# Only additive multi-line idles. Keep the hint, episode checks, angry
# reactions and story conversations byte-for-byte intact.
tables = {
    'meanstreetsouth_main_ai.pak': (84,96,[0x4ab5419b,0x161dfe43,0x4d82fcb6,0x0867ab75]),
    'mst_south_01a_visit4_ai.pak': (80,124,[0x37543906,0xca2ed27d])
}

def packed(text):
    length = (len(text)+6)&~3
    return bytes([length,len(text)+1])+text+b'\0'*(length-2-len(text))

def archive(path, original):
    table, stride, known = tables[path.name]
    female = table==80
    prefix = 'MSS_Corrine_Idle' if female else 'MSS_Rufus_Idle'
    names = {f'{prefix}{i+1}.bsq'.lower():crc for i,crc in enumerate(known)}
    start = 32+u(original,16)
    count = u(original,32)
    require(original[:8]==b'PAK \x02\0\0\0' and 36+count*24<=start<len(original), "Invalid PAK")
    out = bytearray(original[:start])
    for i in range(count):
        rec = 36+24*i
        size,stored,pad,_,_,key = struct.unpack_from('<6I',original,rec)
        key += 36 + count*24
        name = original[key:original.index(b'\0',key,32+u(original,16))].decode('ascii').lower()
        require(stored<=pad and start+pad<=len(original), "Invalid archive bounds")
        block = original[start:start+pad]
        start += pad
        if name in names:
            bsq = block[:size]
            require(size==stored and zlib.crc32(bsq)==names.pop(name), "Unrecognized idle "+name)
            n = u(bsq,table)
            first = table+4
            end = first+n*stride
            require(n==2 or (n==3 and name=='mss_rufus_idle2.bsq'), "Unexpected dialogue count")
            # Rufus's second idle ends with the longer neutral animation.
            if n==3:
                end += 20
            require(bsq[end:end+4]==b'\0\0\xcd\xcd', "Unexpected end of dialogue "+name)
            line = bsq[first:first+stride]
            token = b'mss_femaledog_' if female else b'mss_maledog_'
            off = line.index(token)
            voice = line[off:off+len(token)+3]
            require(line.count(voice)==(2 if female else 3), "Unexpected voice layout")
            line = line.replace(voice,lines[int(female)].encode(),2)
            if not female:
                line = line[:-20]+packed(b'pedestrianMale_Conversation_Neutral')
            bsq = bsq[:table]+word(n+1)+bsq[first:end]+line+bsq[end:]
            pad = (len(bsq)+31)&~31
            struct.pack_into('<III',out,rec,len(bsq),len(bsq),pad)
            block = bsq.ljust(pad,b'\0')
        out.extend(block)
    require(not names and start==len(original), "Incomplete archive")
    return bytes(out)


# Localized rematch invitations and Becca's friend-trade greeting are
# embedded in VO_ALL. Preserve the original events, actions and speakers.
invites = ('msn_gus_063','msn_gus_047','msn_gus_034','msn_becca_006',
           'msn_becca_017','msn_becca_020','msn_becca_018','msn_becca_021')

def north_bank(local, master, caf=None):
    src, dst = parts(master), parts(local)
    require(src[b'BKHD'][1][8:12] == dst[b'BKHD'][1][8:12], 'Wrong language')
    source = objects(src[b'HIRC'][1])
    target = objects(dst[b'HIRC'][1])
    media = bytearray(dst[b'DATA'][1])
    index = bytearray(dst[b'DIDX'][1])
    bank_id = bytes(dst[b'BKHD'][1][4:8])
    # Short takes are embedded. Longer takes may stream from the locale's
    # CAF and carry a shorter sound header. Never borrow another locale.
    routes = []
    occupied = set(target)
    streams = None
    for name in invites:
        e = source.get(event_id(name))
        if not e or len(e)<17 or e[0]!=4 or u(e,9)!=1:
            continue
        a = source.get(e[13:17])
        if not a or len(a)<19 or a[0]!=3 or a[9:11]!=b'\x03\x04' or a[-4:]!=src[b'BKHD'][1][4:8]:
            continue
        sound = source.get(a[11:15])
        if not sound or len(sound)<36 or sound[0]!=2:
            continue
        ids = {obj[5:9] for obj in (e,a,sound)}
        if len(ids)!=3 or ids & occupied:
            continue
        data = None
        if sound[13]==0 and sound[40:44] in target:
            offset, size = u(sound,25), u(sound,29)
            data = master[offset:offset+size]
            if data[:4]!=b'RIFF' or len(data)!=size:
                continue
        elif sound[13]==1 and sound[32:36] in target and caf and caf.is_file():
            with caf.open('rb') as f:
                if streams is None:
                    count = u(f.read(32),4)
                    require(0<count<100000, "Invalid CAF count")
                    streams = {k:(off,n) for k,off,n in struct.iter_unpack('<III',f.read(count*12))}
                off,size = streams.get(u(sound,17),(0,0))
                if size<=1024 or off+size>caf.stat().st_size:
                    continue
                f.seek(off)
                if f.read(4)!=b'RIFF':
                    continue
        else:
            continue
        occupied.update(ids)
        routes.append((sound,a,e,data))
    if not routes:
        return local
    # Only embedded additions grow DIDX. Wwise stores absolute offsets too.
    delta = 12*sum(data is not None for _,_,_,data in routes)
    for key,s in list(target.items()):
        if s[0]==2 and s[13]==0:
            require(s[21:25]==bank_id and local[u(s,25):u(s,25)+4]==b'RIFF','Unexpected embedded sound')
            target[key]=s[:25]+word(u(s,25)+delta)+s[29:]
    for sound,a,e,data in routes:
        if data is not None:
            media.extend(bytes(-len(media)%16))
            index.extend(sound[17:21]+word(len(media))+word(len(data)))
            off=dst[b'DATA'][0]+8+delta+len(media)
            media.extend(data)
            sound=sound[:21]+bank_id+word(off)+sound[29:]
        for obj in (sound,a[:-4]+bank_id,e):
            target[obj[5:9]]=obj
    changes={b'DIDX':index,b'DATA':media,b'HIRC':word(len(target))+b''.join(target.values())}
    out=b''.join(k+word(len(changes.get(k,v)))+bytes(changes.get(k,v)) for k,(_,v) in dst.items())
    require(objects(parts(out)[b'HIRC'][1])==target, 'Invalid North bank')
    return out

def read_pak(raw):
    n=u(raw,32)
    pos=32+u(raw,16)
    base=36+24*n
    require(raw[:8]==b'PAK \x02\0\0\0' and base<=pos<=len(raw),'Unknown sector package')
    def text(k):return raw[base+k:raw.index(b'\0',base+k,32+u(raw,16))]
    rows=[]
    for i in range(n):
        size,stored,pad,folder,tag,key=struct.unpack_from('<6I',raw,36+24*i)
        require(stored<=pad and pos+pad<=len(raw),'Bad sector entry')
        rows.append((text(folder),text(key),tag,size,raw[pos:pos+stored]))
        pos+=pad
    require(pos==len(raw),'Sector padding mismatch')
    return rows

def extracted(rows,name,crc):
    _,_,_,size,b=next(r for r in rows if r[1].lower()==name)
    data=b if len(b)==size else zlib.decompress(b)
    require(len(data)==size and zlib.crc32(data)==crc,'Unexpected stock asset '+str(name))
    return data

def write_pak(raw,rows):
    names=bytearray()
    offsets={}
    def offset(s):
        if s not in offsets:
            offsets[s]=len(names)
            names.extend(s+b'\0')
        return offsets[s]
    toc=bytearray(word(len(rows)))
    data=bytearray()
    for folder,name,tag,size,b in rows:
        pad=(len(b)+31)&~31
        toc.extend(struct.pack('<6I',size,len(b),pad,offset(folder),tag,offset(name)))
        data.extend(b.ljust(pad,b'\0'))
    toc.extend(names)
    toc.extend(bytes(-len(toc)%32))
    return raw[:16]+word(len(toc))+raw[20:32]+toc+data

class Sector:
    # Retain stock definitions and property metadata. Only relocate string
    # references on the copied records. IDs of existing actors never change.
    def __init__(self,b):
        self.raw=b
        self.pool=bytearray(b[4:4+u(b,4)])
        self.strings={}
        i=4
        while i<len(self.pool):
            require(self.pool[i]>0,'Bad name')
            self.strings[i]=bytes(self.pool[i+2:i+1+self.pool[i+1]])
            i+=self.pool[i]
        self.start=i+4
        j=self.start+8
        for _ in range(u(b,j-4)): j+=b[j] or 256
        self.table=j
        self.n=u(b,j)
        live=u(b,j+4)
        self.end=len(b)-4*live
        self.instances=list(struct.unpack_from('<%dI'%live,b,self.end))
        self.extra=[]
        self.rows={}
        j+=8
        for _ in range(self.n):
            start=j
            uid=u(b,j+4)
            n=u(b,j+20)
            j+=24
            for _ in range(n):
                m=u(b,j+16)
                j+=20
                for _ in range(m):
                    typ=self.strings[u(b,j+4)]
                    j+=16+u(b,j+12)*self.stride(typ)
            self.rows[uid]=b[start:j]
        require(j==self.end,'Bad actor records')
    def stride(self,typ):
        return {b'Point3':12,b'Point2':8,b'Matrix3':36,b'Color (RGB)':12,b'Color (RGBA)':16}.get(typ,4)
    def ref(self,s):
        off=len(self.pool)
        self.pool.extend(packed(s))
        return word(off)
    def copy(self,src,uid,new,name,overrides,parent=0):
        b=src.rows[uid]
        out=bytearray(self.ref(name)+word(new)+word(parent)+b[12:24])
        j=24
        for ix in range(u(b,20)):
            kind=src.strings[u(b,j)]
            version=src.strings[u(b,j+4)]
            comp=bytearray(self.ref(kind)+self.ref(version)+word(new+1+ix)+word(parent+1+ix if parent else 0)+b[j+16:j+20])
            m=u(b,j+16)
            j+=20
            for _ in range(m):
                prop,fmt,k,num=struct.unpack_from('<4I',b,j)
                label,typ=src.strings[prop],src.strings[fmt]
                j+=16
                val=b[j:j+num*self.stride(typ)]
                j+=len(val)
                if typ==b'String':
                    val=b''.join(self.ref(overrides.get(label,src.strings[u(val,i*4)])) for i in range(num))
                else:val=overrides.get(label,val)
                comp.extend(self.ref(label)+self.ref(typ)+word(k)+word(num)+val)
            out.extend(comp)
        require(new not in self.rows and len(b)==j,'Unexpected actor')
        self.extra.append(out)
        if uid in src.instances:self.instances.append(new)
    def finish(self):
        b=self.raw
        return (b[:4]+word(len(self.pool))+self.pool[4:]+b[self.start:self.table]+
                word(self.n+len(self.extra))+word(len(self.instances))+b[self.table+8:self.end]+
                b''.join(self.extra)+b''.join(map(word,self.instances)))


def tv_template(dynamic,north):
    # An unplaced template, spawned only when the TV is available. Take
    # the static body's defaults from the same level as Walt's statue.
    dst=Sector(dynamic)
    src=Sector(north)
    b=src.rows[406137]
    require(len(b)==184 and src.strings[u(b,64)]==b'PhysicsRigidBodyStaticComponent','Static body changed')
    uid=0x1e71000
    empty=word(0)
    def component(offset,i,count):
        return dst.ref(src.strings[u(b,offset)])+dst.ref(src.strings[u(b,offset+4)])+word(uid+i)+empty+word(count)
    def prop(name,kind,val):
        return dst.ref(name)+dst.ref(kind)+empty+word(1)+val
    row=dst.ref(b'dxstatuecollision')+word(uid)+bytes(12)+word(3)
    row+=component(24,1,1)+prop(b'Scale',b'Float',struct.pack('<f',.1))
    row+=component(64,2,5)
    for j in range(84,164,20):
        row+=prop(src.strings[u(b,j)],src.strings[u(b,j+4)],b[j+16:j+20])
    row+=prop(b'RB Hull File Path',b'String',dst.ref(b'gameobjects/global/television.hkx'))
    row+=component(164,3,1)+prop(b'EntityGroups',b'String',dst.ref(b'DX_StatueCollision'))
    dst.extra.append(row)
    return dst.finish()

def stations(path,raw):
    rows=read_pak(raw)
    def replace(name,data):
        i=next(i for i,r in enumerate(rows) if r[1].lower()==name)
        folder,filename,tag,size,b=rows[i]
        rows[i]=(folder,filename,tag,len(data),data if len(b)==size else zlib.compress(data,9))
    def stock(name):
        file=path.with_name(name+'.pak')
        original=backup_path(file)
        return read_pak((original if original.exists() else file).read_bytes())
    if path.stem.lower()=='mst_interior_pintrader_ai':
        # Keep the offline lines and original LoadPinKiosk command. Test
        # separately for a waiting offer before using the 024/025 branch.
        name=b'msn_becca_tradeonline.bsq'
        b=extracted(rows,name,0x8c5d3831)
        def condition(value,target):
            return b[80:88]+packed(target)+b[100:140]+bytes([value])+b[141:148]
        def greeting(label,key):
            voice=b[424:548].replace(b'msn_becca_024',key)
            return b[400:404]+packed(label)+b[416:420]+word(1)+voice+b[648:676]+b[388:400]
        # Conditions must precede the native offline fallback.
        wait=b[400:404]+packed(b'Waiting')+b[416:]
        replace(name,b[:76]+word(17)+condition(2,b'Waiting')+condition(3,b'Accepted')+
                condition(4,b'Declined')+b[80:400]+greeting(b'GoOnline',b'msn_becca_006')+
                greeting(b'Accepted',b'msn_becca_017')+greeting(b'Declined',b'msn_becca_020')+wait)
    else:
        north=stock('meanstreetnorth_main')
        if path.stem.lower()=='_dynamic':
            name=b'_dynamic.bin'
            replace(name,tv_template(extracted(rows,name,0x9ce301fd),
                                     extracted(north,b'meanstreetnorth_main.bin',0xf4f24200)))
        else:
            name=b'mst_interior_pennyarcade_ai.bin'
            arcade=Sector(extracted(rows,name,0xbb80b7e))
            marker=Sector(extracted(stock('mst_interior_pintrader_ai'),b'mst_interior_pintrader_ai.bin',0xdd3002b8))
            # The same prototype already lives in the shop. Reference a
            # separate copy so unloading one interior cannot remove it.
            base=0x1e71020
            arcade.copy(marker,519569,base,b'DXCabinetUsable',{})
            tv=extracted(north,b'msn_gus_tvprompt.bsq',0xe7b6134a)
            flynn=extracted(rows,b'msn_flynn_waitingmaster.bsq',0x3cd681a4)
            # MSN_EnterInteriorPennyArcade owns these groups. It sets radius
            # to 2 or 0 alongside each Unhide/Hide using Flynn's unlock flags.
            triggers=(b'MSN_Arcade_DragonTrigger',b'MSN_Arcade_ArenaTrigger',b'MSN_Arcade_NewRideTrigger')
            for i,(x,z) in enumerate(((-573.304,4.804),(-569.421,4.850),(-571.214,4.791))):
                node=b'MSN_Gus_Arcade%d'%i
                folder=b'apprentice/meanstreet north/gus'
                pos=struct.pack('<3f',x,-3.36,z+.54)
                arcade.copy(marker,1351556,base+16*(i+1),b'mst_interior_pennyarcade_ai.'+node,
                    {b'Translation':pos,b'Local Translation':pos,b'Role':b'Gus',
                     b'EntityGroups':triggers[i],b'Sequences':b'Apprentice/MeanStreet North/Gus/'+node+b'.bsq',
                     b'UsableRadius':struct.pack('<f',0.),b'UsableEffectOffset':struct.pack('<3f',0,1.65,0)},base)
                line=invites[i].encode()
                bsq=tv[:4]+packed(node)+tv[24:52]+struct.pack('<H',30040+i)+tv[54:60]+word(6)
                # Reuse both CollectiblePin conditions from Flynn. Leave
                # his machine state and rewards to WaitingMaster.
                start,end=((280,340),(420,480),(556,632))[i]
                pins=flynn[start:end]
                require(pins.count(b'\x05\x00\xcd\xcd')==2, 'Flynn pin check changed')
                bsq+=flynn[236:244]+packed(b'Play')+flynn[264:276]+word(2)+pins
                bsq+=tv[136:144]+packed(b'the_other_side_of_the_screen_%d_longdesc'%(i+2))+tv[156:160]+tv[368:372]+packed(b'')+tv[380:384]
                bsq+=tv[184:188]+packed(b'Play')+tv[192:256].replace(b'gen_gus_306',line)+packed(line)+word(2)
                bsq+=tv[272:344]
                bsq+=packed(b'DXReplay%d()'%i)+tv[368:384]
                bsq+=tv[384:]
                rows.insert(i,(folder,node+b'.bsq',0x42535100,len(bsq),bsq))
            # The room-entry callback doesn't repeat when Flynn takes the
            # pins. Follow each activation with the same property command.
            # Keep all jumps label-based and leave the reward branches alone.
            require(u(flynn,76)==56,'Unexpected Flynn action list')
            flynn=flynn[:76]+word(59)+flynn[80:]
            script=flynn[2032:2040]
            for trigger,call in zip(triggers,(b'MSN_Arcade_ActivateDragon()',b'Arcade_ActivateArena()',b'MSN_Arcade_ActivateMDNR()')):
                action=script+packed(call)
                require(flynn.count(action)==1,'Unexpected Flynn activation')
                enable=packed(b'SetPropertyFloat("'+trigger+b'","UsableRadius",2)')
                flynn=flynn.replace(action,action+script+enable)
            replace(b'msn_flynn_waitingmaster.bsq',flynn)
            # The retail PC choice HUD has two buttons. Give scores a
            # separate Usable on the unoccupied red cabinet beside Flynn.
            node=b'MSN_ArcadeScores'
            pos=struct.pack('<3f',-566.48,-3.36,5.38)
            arcade.copy(marker,1351556,base+64,b'mst_interior_pennyarcade_ai.'+node,
                {b'Translation':pos,b'Local Translation':pos,b'Role':b'Gus',
                 b'EntityGroups':node,b'Sequences':b'Apprentice/MeanStreet North/Gus/'+node+b'.bsq',
                 b'UsableRadius':struct.pack('<f',1.45),b'UsableEffectOffset':struct.pack('<3f',0,1.55,0)},base)
            bsq=tv[:4]+packed(node)+tv[24:52]+struct.pack('<H',30043)+tv[54:60]+word(1)
            bsq+=tv[332:336]+packed(b'')+packed(b'DXHighScores()')+tv[384:]
            rows.insert(3,(folder,node+b'.bsq',0x42535100,len(bsq),bsq))
            replace(name,arcade.finish())
    return write_pak(raw,rows)



def board_movie(raw):
    # PC PinShop AS2 movie. Preserve the authored grid, textures, focus,
    # rollover and input mapping. Reuse its trace-only method for kiosk
    # state. A normal collection gets undefined and keeps its own UI.
    rows=read_pak(raw)
    stock=extracted(rows,b'pinshop.gfx',0x0f0f0bf7)
    b=bytearray(stock)
    def push(*args):
        data=b''
        for x in args:
            if isinstance(x,str):data+=b'\0'+x.encode()+b'\0'
            elif isinstance(x,int):data+=bytes([8,x])
            else:data+=x
        return b'\x96'+struct.pack('<H',len(data))+data
    def num(i):return b'\x07'+word(i)
    def reg(i):return bytes([4,i])
    def skip(block):return b'\x9d\x02\x00'+struct.pack('<H',len(block))+block
    def fill(lo,hi,body):
        left=hi-lo-len(body)
        require(left>=6,'PinShop action overflow '+str((hex(lo),left)))
        b[lo:hi]=body+push(' '*(left-6))+pop
    this=reg(1)
    call=b'\x52'
    get=b'\x4e'
    put=b'\x4f'
    pop=b'\x17'
    ret=push(b'\x03')+b'\x3e'
    def query(arg):return push(arg,num(1),83)+b'\x1c'+push('PinPressed')+call
    def refresh(arg):return push(arg,num(1),this,115)+call+pop
    def when(body):return push(this,'dx')+get+b'\x12'+skip(body+ret)
    # _tracePageData takes the original page object or a numeric command.
    b[0x1a78b]=0x29
    b[0x1a78d]=2
    code=query(reg(2))+b'\x87\x01\x00\x03'+pop
    code+=push(reg(3),b'\x03')+b'\x49\x12'+skip(ret)+push(this,'dx',b'\x05\x01')+put
    code+=push(this,78)+get+push(79,reg(3))+put
    # A score sheet has no items. Suppress the grid before the original
    # page loop and let the authored filter and legend handle navigation.
    score=push(this,'dxScores',b'\x05\x01')+put
    for item in (*range(35,43),23,*range(25,32),10,12):
        score+=push(this,item)+get+push(24,b'\x05\x00')+put
        score+=push(this,item)+get+push('_alpha',num(0))+put
    for key,val in (('multiline',b'\x05\x01'),('wordWrap',b'\x05\x00'),(20,num(270)),('_height',num(214)),(79,reg(4))):
        score+=push(this,126)+get+push(key,val)+put
    code+=query(num(13))+b'\x87\x01\x00\x04'+push(b'\x03')+b'\x49'+skip(score)
    for field,cmd in ((107,11),(128,12)):
        code+=push(this,field)+get+push(79)+query(num(cmd))+put
    # In the kiosk the filter is the friend selector, independent of region.
    init=b''
    for control in (95,97):
        init+=push(num(0),this,control)+get+push(121)+call+pop
    for control in (13,14,95,97):
        init+=push(this,control)+get+push(24,b'\x05\x01')+put
    # Duplicate the game's own input legend and let ButtonSpacer lay out
    # both prompts. The original controller type chooses the displayed key.
    init+=push(this,63)+get+push('dxSelect',num(1201))+b'\x24'
    init+=push(this,'dxSelect')+get+b'\x87\x01\x00\x04'+pop
    init+=push(num(16777215),num(1),reg(4),64)+call+pop
    init+=push('UI_Select',num(1),reg(4),66)+call+pop
    init+=push(1)+b'\x1c'+push(67)+get+push('KEY_A')+get+push(num(1),reg(4),69)+call+pop
    init+=push(reg(4),num(1),this,70)+get+push(76)+call+pop
    init+=push(num(0),this,70)+get+push(77)+call+pop
    # Hosted trades have their own six-position ItemMatrix. The original
    # buttons still own focus, movement, activation, hit testing and pin art.
    # Draw the two sides using the movie's embedded type and colour.
    def obj(key):
        return push(this,key)+get
    def prop(clip,key,value):
        return clip+push(key)+value+put
    def invoke(clip,method,*args):
        return b''.join(reversed(args))+push(num(len(args)))+clip+push(method)+call
    def hosted(body):
        return obj('dxBoard')+b'\x12'+skip(body)
    yes,no=b'\x05\x01',b'\x05\x00'
    init+=push(this,'dxBoard')+query(num(30))+put
    matrix=obj(32)
    def array(*args):
        return b''.join(reversed(args))+push(num(len(args)))+b'\x42'
    rows3=array(array(obj(42),obj(41),obj(40)),array(obj(39),obj(38),obj(37)))
    layout=invoke(matrix,43,rows3)+pop
    layout+=invoke(matrix,152,push(num(0)))+pop
    # New native EditText instances using the shop's own embedded font,
    # centre alignment and authored drop-shadow filter. A dynamic GFx text
    # field cannot resolve the font in this retail build.
    extra_fields=bytearray()
    def text_field(name,depth,x,y,w,h,source,sz):
        template=0x610e if source==126 else 0x6143
        tag=bytearray(stock[template+6:template+6+u(stock,template+2)])
        require(tag[:2]==b'\x26\x01' and tag[11:13]==b't_', 'Unexpected shop text')
        tag[2:4]=struct.pack('<H',140+depth-1300)
        tag[11:tag.index(0,11)]=name.encode()
        extra_fields.extend(stock[template:template+2]+word(len(tag))+tag)
        field=obj(name)
        scale=round(sz*100/(22 if source==126 else 18))
        c=b''
        for k,v in [('_width',num(round(w*100/scale))),('_height',num(round(h*100/scale))),
                    ('_xscale',num(scale)),('_yscale',num(scale)),(19,num(x)),(20,num(y)),
                    ('selectable',no),('multiline',yes),('wordWrap',no)]:
            c+=prop(field,k,push(v))
        return c
    # Focus the first action after a page switch, never during a rollover.
    redraw=query(num(28))+push('home')+b'\x49\x12'+skip(
        invoke(matrix,'__set__activeItem',obj(42))+pop)
    for i in range(6):
        tile=obj(42-i)
        x,y=419+i%3*102,293+i//3*114
        for k,v in [(19,x),(20,y),('_xscale',78),('_yscale',78)]:
            layout+=prop(tile,k,push(num(v)))
        caption='dxTile'+str(i)
        layout+=text_field(caption,1300+i,x-51,y+37,102,33,128,16)
        redraw+=prop(obj(caption),79,query(num(20+i)))
        # A transparent hit target retains retail focus. Show the focused
        # caption at full contrast when this is a list of friends or actions.
        mode=query(num(26))+push('pins')+b'\x49'
        redraw+=prop(tile,'_alpha',push(num(100)))+mode+skip(prop(tile,'_alpha',push(num(0))))
        active=invoke(matrix,140)+push(113)+get+push(num(i))+b'\x49'
        redraw+=prop(obj(caption),'textColor',push(num(0xffde6b)))+active+skip(prop(obj(caption),'textColor',push(num(0xffffff))))
        redraw+=prop(obj(caption),'_alpha',push(num(100)))+active+skip(prop(obj(caption),'_alpha',push(num(84))))
        redraw+=prop(obj(caption),20,push(num(y+37)))+mode+skip(prop(obj(caption),20,push(num(y-12))))
    for i,y in enumerate((244,266,360,382)):
        name='dxSide'+str(i)
        layout+=text_field(name,1310+i,688,y,227,106,126 if i%2==0 else 128,19 if i%2==0 else 15)
        redraw+=prop(obj(name),79,query(num(16+i)))
    # Reuse the six live texture symbols from b1..b6. Off-stage until
    # configured, including in the regular collection and high scores.
    for row,base in enumerate((32,50)):
        for i,symbol in enumerate((108,102,94,100,96,98)):
            idx=row*6+i
            name='dxPin'+str(idx)
            # PlaceObject2, translation -500px on X. The movie supplies
            # the actual texture during the normal async thumbnail load.
            bits='00'+'01111'+format((-10000)&32767,'015b')+'0'*15
            matrix_bytes=int(bits+'000',2).to_bytes(5,'big')
            tag=b'\x26'+struct.pack('<HH',160+idx,symbol)+matrix_bytes+name.encode()+b'\0'
            extra_fields.extend(struct.pack('<H',(26<<6)|len(tag))+tag)
            pic=obj(name)
            label='dxQty'+str(idx)
            y=298+row*116
            layout+=text_field(label,1340+idx,0,y+22,44,24,128,15)
            layout+=prop(pic,20,push(num(y)))
            redraw+=prop(pic,19,query(num(base+i)))
            for k in ('_xscale','_yscale'):
                redraw+=prop(pic,k,query(num(base+12+i)))
            redraw+=prop(obj(label),19,query(num(base+i))+push(num(22))+b'\x0b')
            redraw+=prop(obj(label),79,query(num(base+6+i)))
    for i in (10,12):
        redraw+=prop(obj(i),24,push(no))
    redraw+=prop(obj(126),79,query(num(27)))
    init+=hosted(layout)
    # A movie-owned callback goes away with the shop. It polls the local
    # snapshot only, leaving Steam and disk I/O on the normal update path.
    poll=push(num(7),num(1),this,'_parent')+get+push(115)+call+pop
    # onEnterFrame has its own registers. Read the current button from
    # the parent, and pass only a numeric cursor index to the native menu.
    cursor=invoke(push(this,'_parent')+get+push(32)+get,140)+push(113)+get
    poll=push(this,'_parent')+get+push('dxBoard')+get+b'\x12'+skip(
        cursor+push(num(70))+b'\x0a'+push(num(1),83)+b'\x1c'+push('PinPressed')+call+pop)+poll
    init+=push(num(1202),'dxTick',num(2),this,'createEmptyMovieClip')+call+push('onEnterFrame')
    init+=b'\x8e\x08\x00\x00\x00\x00\x02\x29\x00'+struct.pack('<H',len(poll))+poll+put
    code+=push(this,'dxInit')+get+skip(init+push(this,'dxInit',b'\x05\x01')+put)
    for control in (95,97):
        code+=push(this,control)+get+push(24,b'\x05\x01')+put
    code+=hosted(redraw)
    code+=ret
    # A scores page has no ItemMatrix selection.
    select=push(this,'dxScores')+get+b'\x12'+skip(refresh(num(0))+ret)
    fill(0x1aa32,0x1aa98,select+push(num(0),this,32)+get+push(140)+call+push(113)+get+push(num(1),this,115)+call+pop)
    # Press uses the zero-based id assigned by the original _setPageTo.
    # Page keys switch between personal and Steam times on the score
    # sheet. The normal path retains the complete original page action.
    for lo,hi,cmd in ((0x1abef,0x1ac81,15),(0x1ac94,0x1ad26,14)):
        prefix=push(this,'dxScores')+get+b'\x12'+skip(refresh(num(cmd))+ret)
        # Stop after the stock page change, before its sound and trace.
        normal=bytes(b[lo:lo+84])
        branch=normal.index(b'\x9d\x02\x00')
        normal=normal[:branch]+skip(normal[branch+5:])
        fill(lo,hi,prefix+normal)
    for start,end,cmd,keep,cut,resume in (
        (0x1ad39,0x1ae0f,8,0x1ad4d,0x1ad9e,0x1adc1),
        (0x1ae22,0x1af1f,9,0x1ae36,0x1aeae,0x1aed1)):
        # Skip only debug Trace statements, adjusting the conditional jump.
        original=bytearray(b[keep:cut])
        off=original.index(b'\x9d\x02\x00\xa7\x00')
        original[off+3]=0xa7-(resume-cut)
        fill(start,end,when(refresh(num(cmd)))+original+b[resume:end])
    # On hosted pages the selected name belongs to the board, not the
    # underlying pin behind the friend/action hit target.
    fill(0x1a98f,0x1aa1f,hosted(ret)+b[0x1a9a9:0x1a9c2]+when(b'')+
         push(this,128)+get+push(79,reg(2),136)+get+push(138)+get+put)
    # Grow only the trace method and adjust the enclosing class guard,
    # DoInitAction tag and GFX file length. All other jumps are local.
    extra=len(code)-(0x1a8d5-0x1a799)
    require(b[0x195b6:0x195b8]==b'\xff\x0e' and b[0x19d6e]==0x9d,'Unexpected PinShop tag')
    for offset,old in ((0x1a797,316),(0x19d71,0x15b7)):
        require(struct.unpack_from('<H',b,offset)[0]==old,'Unexpected PinShop branch')
        struct.pack_into('<H',b,offset,old+extra)
    b[0x1a799:0x1a8d5]=code
    # LoadPinPageForFilter queues native thumbnail loads even if the
    # AS2 grid loop is skipped. Test for ranks before that side effect.
    early=query(num(13))+push(b'\x03')+b'\x49'+skip(refresh(num(10))+ret)
    require(b[0x1a5d0:0x1a5d2]==b'\xaa\x01','Unexpected page handler')
    b[0x1a5d0:0x1a5d2]=struct.pack('<H',426+len(early))
    b[0x1a5d2:0x1a5d2]=early
    b[0x19d71:0x19d73]=struct.pack('<H',0x15b7+extra+len(early))
    b[0x195b8:0x195bc]=word(7536+extra+len(early))
    require(u(b,0x5e49)==1106 and b[0x624b:0x624d]==b'\x40\x00','Unexpected shop sprite')
    b[0x5e49:0x5e4d]=word(1106+len(extra_fields))
    b[0x624b:0x624b]=extra_fields
    b[4:8]=word(len(b))
    for i,(folder,name,tag,n,old) in enumerate(rows):
        if name.lower()==b'pinshop.gfx':
            rows[i]=(folder,name,tag,len(b),bytes(b) if n==len(old) else zlib.compress(b,9))
    return write_pak(raw,rows)

def plan(game):
    yield game/'packfiles'/'UIPinShop.pak', board_movie
    for p in sorted((game/'Audio/Win32/Localize').glob('*/VO_MEANSTREET_NORTH.bnk')):
        yield p, lambda b,p=p:north_bank(b,p.with_name('VO_ALL.bnk').read_bytes(),game/'Audio'/(p.parent.name+'.caf'))
    for name in ('_dynamic','mst_interior_pennyarcade_ai','mst_interior_pintrader_ai'):
        p=game/'packfiles'/(name+'.pak')
        yield p,lambda b,p=p:stations(p,b)
    for p in sorted((game/'Audio/Win32/Localize').glob('*/VO_MEANSTREET_SOUTH.bnk')):
        yield p, lambda b,p=p:bank(b,p.with_name('VO_ALL.bnk').read_bytes(),game/'Audio'/(p.parent.name+'.caf'))
    for p in sorted((game/'Audio/Win32/Localize').glob('*/VO_TCY_AUTOTOPIA_VISIT[12].bnk')):
        yield p, lambda b,p=p:bank(b,p.with_name('VO_ALL.bnk').read_bytes(),game/'Audio'/(p.parent.name+'.caf'),radio_keys)
    for name in tables:
        p=game/'packfiles'/name
        yield p, lambda b,p=p:archive(p,b)

def write(path, data):
    fd,name=tempfile.mkstemp(dir=path.parent)
    try:
        with os.fdopen(fd,'wb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(name,path)
    finally:
        Path(name).unlink(missing_ok=True)

def backup_path(p):
    return p.with_name(p.name+'.em2dx-neverwas-original')

def hash_pair(stock, patched):
    return (hashlib.sha256(stock).hexdigest()+' '+hashlib.sha256(patched).hexdigest()+'\n').encode('ascii')

def same_compressed_patch(before, updated):
    # Python distributions ship different zlib versions. Only allow a
    # different encoding of the same payload, with canonical header,
    # names, ordering, offsets and padding. Caller verifies both digests.
    old=read_pak(before)
    new=read_pak(updated)
    if len(old)!=len(new):
        return False
    for a,b in zip(old,new):
        if a==b:
            continue
        if a[:4]!=b[:4] or len(a[4])==a[3] or len(b[4])==b[3]:
            return False
        decoder=zlib.decompressobj()
        raw=decoder.decompress(a[4],b[3]+1)
        if (not decoder.eof or decoder.unused_data or len(raw)!=b[3] or
                raw!=zlib.decompress(b[4])):
            return False
    return write_pak(updated,old)==before

def run(game, mode):
    require(mode in ('check','install','restore'), "Unknown dialogue operation")
    restore=mode=='restore'
    jobs=list(plan(game))
    changes=[]
    for p,build in jobs:
        backup=backup_path(p)
        record=backup.with_name(backup.name+'.sha256')
        saved=backup.exists()
        # A failed install may have reached just the first language. Never
        # require unrelated banks or scripts to uninstall that one change.
        if restore and not saved:
            require(not record.exists(), "Missing Neverwas backup for "+str(p))
            continue
        before=p.read_bytes()
        stock=backup.read_bytes() if saved else before
        if restore and before==stock:
            continue
        if restore and record.exists():
            # Recover even if VO_ALL or a CAF was removed after installation.
            # Check both ends before touching any file. No paths are read
            # from the receipt, only two digests beside each original.
            require(record.read_bytes()==hash_pair(stock,before),
                    "Refusing to overwrite external changes to "+str(p)+" or its backup")
            updated=before
        else:
            # Older previews stored just the originals. Regenerate their
            # expected installed bytes locally before trusting a rollback.
            if p.suffix=='.bnk' and not restore:
                # Optional dialogue must never block an otherwise valid install.
                # Keep existing receipts intact for uninstallation. Do not
                # bypass the external-change guard on previously patched banks.
                if saved and before!=stock and record.exists():
                    require(record.read_bytes()==hash_pair(stock,before),
                            "Refusing to overwrite external changes to "+str(p))
                try:
                    updated=build(stock)
                except (FileNotFoundError,ValueError,KeyError,IndexError,struct.error) as exc:
                    print('Skipped optional voice bank',p.parent.name,p.name,exc)
                    continue
                if updated==stock:
                    continue
            else:
                updated=build(stock)
            # Only migrate the exact previous fixed-radius build and its original.
            previous=(p.name=='mst_interior_pennyarcade_ai.pak' and saved and
                      hash_pair(stock,before)==
                      b'10391b7e951bbd19fedaffa106db75dd75a4a0b62a3b8a6b1f25efc4c9aff19a '
                      b'a344fd01dc58e56aa2be2021c23c1855780aaf1bee0b12cfa8877c8c45cc0041\n')
            # Original six-pin kiosk, released before the trade board.
            previous=previous or (p.name=='UIPinShop.pak' and saved and
                      hash_pair(stock,before)==
                      b'351489420ed0449458a17ca786078e6ae78c239afea2e525c769fc6a57d3b0ad '
                      b'f2f80b2cad4589b30de87c8fa0e84974aacfaa94abf9b9b0bd2e616d35bd3b0a\n')
            if (not previous and before not in (stock,updated) and saved and
                    p.suffix=='.pak' and record.exists() and
                    record.read_bytes()==hash_pair(stock,before)):
                previous=same_compressed_patch(before,updated)
            require(before in (stock,updated) or previous, "Refusing to overwrite external changes to "+str(p))
        print(p.parent.name,p.name,hashlib.sha256(updated).hexdigest()[:12])
        after=stock if restore else updated
        pair=hash_pair(stock,updated)
        if before!=after or (not restore and not record.exists()):
            changes.append((p,backup,record,before,after,stock,pair))
    if mode=='check':
        return
    done=[]
    try:
        for p,backup,record,before,after,stock,pair in changes:
            require(p.read_bytes()==before, "File changed during installation")
            if not restore:
                if not backup.exists():
                    require(before==stock, "Original backup disappeared")
                    write(backup,stock)
                require(backup.read_bytes()==stock, "Original backup changed")
                # Commit the recovery data before changing the game file.
                write(record,pair)
                require(record.read_bytes()==pair, "Receipt verification failed")
            if before==after:
                continue
            write(p,after)
            done.append((p,before,after))
            require(p.read_bytes()==after, "Verification failed")
    except BaseException:
        for p,b,after in reversed(done):
            if p.read_bytes()==after:
                write(p,b)
        raise
    print(mode,len(done),"files changed")

if __name__=='__main__':
    cli=argparse.ArgumentParser()
    cli.add_argument('game',type=Path)
    cli.add_argument('mode',choices=['check','install','restore'],default='check',nargs='?')
    args=cli.parse_args()
    if args.mode!='check' and os.name=='nt':
        import subprocess
        guard=Path(__file__).resolve().with_name('Assert-GameClosed.ps1')
        require(guard.is_file(), "Missing game installation safety check")
        subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass',
                        '-File',str(guard),'-GameDir',str(args.game.resolve())],check=True)
    run(args.game.resolve(),args.mode)
