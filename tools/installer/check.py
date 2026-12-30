"""Exercise the compiled installer on original files in a disposable Steam library."""
import json
import shutil
import subprocess
import tempfile
from pathlib import Path
import sys

import build as b
from build import w

src = Path(sys.argv[1])
release = Path(sys.argv[2]).resolve() if len(sys.argv)>2 else b.root/'build-x86/installer-release/EM2DX-Setup.exe'
probe = b.stage/'Test.exe'
b.compile_cs(probe,b.here/'Test.cs',b.here/'Update.cs',b.here/'UpdateWindow.cs',b.stage/'Build.cs',main='Test')
subprocess.run([probe,release,'panel'],cwd=b.stage,check=True)
with tempfile.TemporaryDirectory(dir=b.stage) as tmp:
    steam = Path(tmp)
    library = steam/'第二 Drive'
    apps = library/'steamapps'
    game = apps/'common/EM2DX test copy'
    game.mkdir(parents=True)
    (steam/'steamapps').mkdir()
    (steam/'steamapps/libraryfolders.vdf').write_text('"path" '+json.dumps(str(library),ensure_ascii=False),encoding='utf8')
    (apps/'appmanifest_245300.acf').write_text('"installdir" "EM2DX test copy"')
    (game/'DEM2.exe').write_bytes(b'invalid')
    subprocess.run([probe,release,'find',steam,game],check=True)

    def apply(mode,reject=None):
        p=subprocess.run([probe,release,mode,game],capture_output=True,timeout=140)
        if reject:
            assert p.returncode and reject in p.stderr,(reject,p.stderr)
        else:
            assert p.returncode==0,p.stderr
        print(mode,reject or 'OK',flush=True)

    apply('install',b'Unsupported DEM2')
    def copy(p,original=None):
        dst=game/p.relative_to(src)
        dst.parent.mkdir(parents=True,exist_ok=True)
        shutil.copyfile(original or p,dst)

    modules=json.loads((b.stage/'dist/InstallCore/payload/online.json').read_text())
    for pak in {m['pak'] for m in modules.values() if 'pak' in m}:
        p=src/'packfiles'/pak
        backup=w.world.backup_path(p)
        copy(p,backup if backup.exists() else p)
    for p,_ in w.world.plan(src):
        backup=w.world.backup_path(p)
        copy(p,backup if backup.is_file() else p)
        if p.suffix=='.bnk':
            copy(p.with_name('VO_ALL.bnk'))
            copy(src/'Audio'/(p.parent.name+'.caf'))
    for name in ('DEM2.exe','InputMappings.xml','packfiles/meanstreetnorth_main.pak'):
        copy(src/name)
    hud=src/w.HUD
    copy(hud,hud if w.digest(hud.read_bytes())==w.STOCK else Path(str(hud)+'.em2dx_bak'))
    def hashes():
        return {p:w.digest(p.read_bytes()) for p in game.rglob('*') if p.is_file() and p.name not in w.DEFAULTS}
    stock=hashes()
    apply('install')
    expected={'em2dx.dll':b.root/'build-x86/src/core/Release/em2dx.dll',
              'em2dx_render64.exe':b.root/'build-x64/src/render64/Release/em2dx_render64.exe',
              'shaders/em2dx_pbr_toon.hlsl':b.root/'shaders/em2dx_pbr_toon.hlsl',
              'em2dx_visuals.ini':b.root/'em2dx_visuals.ini',
              'em2dx_online.ini':b.root/'em2dx_online.ini'}
    expected.update({'em2dx/online/'+p.name:p for p in (b.stage/'vita-overlay').glob('*.lua')})
    assert len(expected)==30
    for name,path in expected.items():
        assert (game/name).read_bytes()==path.read_bytes(),name
    print('Verified renderer, core, settings and all 25 online files',flush=True)
    assert w.digest((game/w.HUD).read_bytes()) in w.PATCHED
    assert w.digest((game/w.INPUT).read_bytes())==w.digest((b.root/'build-x86/src/loader/Release/dinput8.dll').read_bytes())
    assert (game/w.FACTORY).exists()
    assert (game/'em2dx_update.exe').exists()
    before=hashes()
    apply('update',b'no longer needed')
    assert before==hashes()
    receipt=game/w.RECEIPT
    old=json.loads(receipt.read_bytes())
    old['version']='0.0.1'
    for leaf in modules:
        name='em2dx/online/'+leaf
        (game/name).unlink()
        del old['files'][name]
    (game/'em2dx.dll').write_bytes(b'previous build')
    old['files']['em2dx.dll']=w.digest(b'previous build')
    receipt.write_text(json.dumps(old))
    apply('handoff')
    assert before==hashes()
    p=game/'packfiles/UIPinShop.pak'
    data=p.read_bytes()
    p.write_bytes(b'changed')
    modified=hashes()
    apply('uninstall',b'external changes')
    assert hashes()==modified
    p.write_bytes(data)
    apply('uninstall')
    assert hashes()==stock
    print('All game files restored',len(stock),flush=True)
    for n in (w.INPUT,w.FACTORY,*w.DEFAULTS):
        (game/n).write_bytes(b'other mod or settings')
    custom=hashes()
    apply('install')
    apply('uninstall')
    assert hashes()==custom
    assert all((game/n).read_bytes()==b'other mod or settings' for n in w.DEFAULTS)
    print('Loader, graphics mod and settings preserved')
