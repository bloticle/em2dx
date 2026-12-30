"""File transaction shared by Setup and signed, opt-in in-game updates."""
import contextlib
import hashlib
import json
import re
import sys
import zlib
from pathlib import Path
import bsdiff4
import neverwas as world

GAME = 'aeb0f4173156378f4e05811b97c2aea0b3783404a53ee770f43d66d25a80931d'
HUD = 'packfiles/UIhud.pak'
STOCK = '1c6fce6db99d9fcab892a7c841d9cbabf2a8ba6db306c088298d9bf56678d246'
PATCHED = {'5eccecdab17ae56bc8e684f54c5665f78103012f9ed368bab378160f00f32778',
           '577d8617918040a1b1f6c6bc7a9b937a18e07e26cdd8995f58d98b2e6fa70639'}
CONTROLS = 'a0de7e0b8db0fef4f53a78524076eab1609d1011b780c2d6ed7b2c2ceb431584'
FILES = ('em2dx.dll', 'em2dx_render64.exe', 'shaders/em2dx_pbr_toon.hlsl',
         'launch_live_d3d12.bat', 'em2dx_coop.xml', 'em2dx_update.exe')
DEFAULTS = ('em2dx_visuals.ini','em2dx_online.ini','em2dx_pins.ini')
RECEIPT = 'em2dx_install.json'
INPUT = 'dinput8.dll'
FACTORY = 'd3d9.dll'
MARK = 'em2dx_d3d9.sha256'
require = world.require


def digest(data):
    return hashlib.sha256(data).hexdigest() if data is not None else None


def read(p):
    return p.read_bytes() if p.exists() else None


# Native locale names. Only expose content present in this Steam library.
LOCALES = ("English_PAL","French_PAL","Italian","German","Spanish_PAL","Polish",
           "Czech","Greek","Hungarian","Russian","Dutch","Spanish_NTSC",
           "Portuguese","BrazilianPortuguese","English_NTSC","French_NTSC")


def languages(game, config, previous, removing):
    if not config:
        return config, {}
    # Only reverse our own changes when Steam has not replaced the lists.
    # Preserve settings, comments, encoding and line endings byte for byte.
    receipt = {}
    for kind in ('Text','Audio'):
        key = 'Supported'+kind+'Languages'
        pattern = rb'(?im)^([ \t]*'+key.encode()+rb'[ \t]*=[ \t]*")([a-z0-9_:]+)(")'
        match = re.search(pattern,config)
        if not match:
            continue
        original = match[2].decode()
        prior = previous.get(key,{})
        if original == prior.get('after') and re.fullmatch(r'[A-Za-z0-9_:]+',prior.get('before','')):
            original = prior['before']
        result = original.split(':')
        if not removing:
            for name in LOCALES:
                if name.lower() in (entry.lower() for entry in result):
                    continue
                if kind=='Text':
                    path=game/'Localize'/(name.upper()+'_WIN32.dct')
                    if not path.is_file():
                        continue
                    with path.open('rb') as f:
                        if f.read(4)!=b'DICT':
                            continue
                else:
                    folder=game/'Audio/Win32/Localize'/name
                    if not all(p.is_file() and p.stat().st_size>32 for p in
                               (folder/'VO_ALL.bnk',folder/'global_localized.bnk',game/'Audio'/(name+'.caf'))):
                        continue
                result.append(name)
        updated=':'.join(result)
        if updated!=original:
            receipt[key]=dict(before=original,after=updated)
        config=config[:match.start(2)]+updated.encode()+config[match.end(2):]
    return config,receipt


def version(v):
    parts = tuple(map(int, v.split('.')))
    require(len(parts)==3 and all(0<=x<=255 for x in parts), 'Invalid release version.')
    return parts


def script_source(path,meta):
    with path.open('rb') as f:
        f.seek(meta['offset'])
        raw=f.read(meta['n'])
    require(len(raw)==meta['n'],'Incomplete game archive: '+path.name)
    return raw if len(raw)==meta['size'] else zlib.decompress(raw)

def change(game, mode, payload):
    removing = mode == 'uninstall'
    require(mode in ('install','uninstall','update'), 'Unknown operation.')
    release = (payload/'version').read_text().strip()
    previous = read(game/RECEIPT)
    old = json.loads(previous) if previous is not None else {}
    owned = old.get('files', {})
    require((game/'em2dx.dll').exists() != (mode=='install'), 'Installation changed. Reopen Setup.')
    if mode == 'update':
        require(previous and version(old['version']) < version(release), 'Update no longer needed.')
    if mode == 'install':
        require(previous is None, 'Incomplete installation. Restore em2dx.dll before removing it.')

    def safe(p):
        for parent in (p,*p.parents):
            if parent == game:
                break
            require(not parent.is_symlink() and not parent.is_junction(), 'Linked mod path: '+str(parent))
    for path, _ in world.plan(game):
        backup = world.backup_path(path)
        for p in (path,backup,Path(str(backup)+'.sha256')):
            safe(p)
    writes = {}
    def put(name, data):
        safe(game/name)
        before = read(game/name)
        if before != data:
            writes[name] = (before, data)

    hud = read(game/HUD)
    orig = read(game/(HUD+'.em2dx_bak'))
    if digest(hud) in PATCHED:
        require(digest(orig)==STOCK, 'Original HUD backup missing or changed.')
        if removing:
            put(HUD,orig)
    elif not removing:
        require(digest(hud)==STOCK, 'Unrecognized HUD. Verify the Steam files first.')
        require(orig is None or digest(orig)==STOCK, 'HUD backup changed.')
        orig = hud
        put(HUD+'.em2dx_bak',orig)
    if not removing:
        patched = bsdiff4.patch(orig,(payload/'hud.patch').read_bytes())
        require(digest(patched) in PATCHED, 'HUD verification failed.')
        put(HUD,patched)
    elif orig is not None and digest(orig)==STOCK and digest(hud) in PATCHED|{STOCK}:
        put(HUD+'.em2dx_bak',None)

    current = {}
    for leaf,meta in json.loads((payload/'online.json').read_text()).items():
        require(Path(leaf).name==leaf and leaf.endswith('.lua'),'Invalid online module')
        name='em2dx/online/'+leaf
        safe(game/name)
        before=read(game/name)
        if removing and name not in owned:
            continue
        if before is not None:
            require(digest(before)==owned.get(name,meta['target']),'Modified file: '+name)
        if removing:
            put(name,None)
            continue
        if leaf=='bridge.lua':
            data=(payload/leaf).read_bytes()
        else:
            archive=game/'packfiles'/meta['pak']
            backup=world.backup_path(archive)
            source=script_source(backup if backup.exists() else archive,meta)
            require(digest(source)==meta['source'],'Verify Steam archive: '+archive.name)
            data=bsdiff4.patch(source,(payload/(leaf+'.patch')).read_bytes())
        require(digest(data)==meta['target'],'Online module verification failed: '+leaf)
        put(name,data)
        current[name]=meta['target']
    for name in FILES:
        before = read(game/name)
        if before is not None and digest(before)!=owned.get(name):
            if previous:
                raise ValueError('Modified file: '+name)
            if name=='em2dx_coop.xml':
                require(digest(before)==CONTROLS,'Modified co-op controls.')
            elif name.endswith(('.dll','.exe')):
                require(removing and b'em2dx' in before.lower().replace(b'\0',b''),'Unrecognized '+name)
            elif not removing:
                require(before==(payload/name).read_bytes(),'Existing file: '+name)
        data = None if removing else (payload/name).read_bytes()
        put(name,data)
        current[name] = digest(data)
    for name in DEFAULTS:
        if not removing and not (game/name).exists():
            put(name,(payload/name).read_bytes())

    loader = read(game/INPUT)
    saved = INPUT+'.em2dx_bak'
    backup = read(game/saved)
    ours = loader and (digest(loader)==owned.get(INPUT) or
                       (not previous and b'em2dx_bootstrap' in loader))
    if removing:
        if ours or loader is None:
            if previous:
                require(digest(backup)==old.get('originalLoader'),'Input loader backup changed.')
            put(INPUT,backup)
            put(saved,None)
    else:
        if loader and not ours:
            require(not previous and backup is None,'Input loader changed.')
            backup = loader
            put(saved,backup)
        if previous:
            require(digest(backup)==old.get('originalLoader'),'Input loader backup changed.')
        data = (payload/INPUT).read_bytes()
        current[INPUT] = digest(data)
        put(INPUT,data)
    factory = read(game/FACTORY)
    mark = read(game/MARK)
    if not factory or (mark and mark.strip().lower()==digest(factory).encode() and
                       (not previous or digest(factory)==owned.get(FACTORY))):
        if not removing:
            data = (payload/FACTORY).read_bytes()
            current[FACTORY] = digest(data)
            put(FACTORY,data)
            put(MARK,(digest(data).upper()+'\r\n').encode())
        elif mark:
            put(FACTORY,None)
            put(MARK,None)
    config = 'ConfigFiles.ini'
    if (game/config).is_file():
        safe(game/config)
        updated,locale_changes=languages(game,read(game/config),old.get('languages',{}),removing)
        put(config,updated)
    else:
        locale_changes={}
    put(RECEIPT,None if removing else json.dumps(dict(version=release,files=current,languages=locale_changes,
                                                    originalLoader=digest(backup))).encode())
    done = []
    try:
        for name,(before,data) in writes.items():
            p = game/name
            p.parent.mkdir(parents=True,exist_ok=True)
            require(read(p)==before, 'File changed during setup: '+name)
            if data is None:
                p.unlink()
            else:
                world.write(p,data)
            done.append((p,before))
            require(read(p)==data, 'Verification failed: '+name)
        # This operation preflights every archive and rolls back its own writes.
        world.run(game, 'restore' if removing else 'install')
    except BaseException:
        for p,before in reversed(done):
            if before is None:
                p.unlink(missing_ok=True)
            else:
                world.write(p,before)
        raise
    if removing:
        for p,_ in world.plan(game):
            backup = world.backup_path(p)
            with contextlib.suppress(OSError):
                if backup.exists() and backup.read_bytes()==p.read_bytes():
                    Path(str(backup)+'.sha256').unlink(missing_ok=True)
                    backup.unlink()


if __name__=='__main__':
    try:
        sys.stderr.reconfigure(encoding='utf-8')
        with contextlib.redirect_stdout(None):
            change(Path(sys.argv[1]).resolve(strict=True),sys.argv[2],Path(sys.executable).parent/'payload')
    except Exception as exc:
        print(str(exc) or 'Installation failed.', file=sys.stderr)
        sys.exit(1)

