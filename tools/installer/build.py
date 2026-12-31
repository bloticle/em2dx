"""Build locally only. Requires the release binaries and verified co-op conversion."""
import argparse
import hashlib
from urllib.request import urlopen
from pathlib import Path
import os
import json
import struct
from shutil import copyfile
from subprocess import run
import sys
from zipfile import ZipFile, ZIP_DEFLATED

here = Path(__file__).resolve().parent
root = here.parents[1]
os.chdir(root)
stage = root/'build-x86/setup'
stage.mkdir(exist_ok=True)
deps = stage/'deps'
sys.path[:0] = [str(deps),str(here.parent)]
from PIL import Image
import worker as w

framework = Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319'
runtime_hashes = {
    'x86':'E7267C1BDF9237C0B4A28CF027C382B97AA909934F84F1C92D3FB9F04173B33E',
    'x64':'8995548DFFFCDE7C49987029C764355612BA6850EE09A7B6F0FDDC85BDC5C280',
    'net48':'0BBA3094588C4BFEC301939985222A20B340BF03431563DEC8B2B4478B06FFFA',
}

directx_hashes = {
    'DXSETUP.exe':'8F47D7121EF6532AD9AD9901E44E237F5C30448B752028C58A9D19521414E40D',
    'DSETUP.dll':'2A61679EEEDABF7D0D0AC14E5447486575622D6B7CFA56F136C1576FF96DA21F',
    'dsetup32.dll':'FB0E534F9B0926E518F1C2980640DFD29F14217CDFA37CF3A0C13349127ED9A8',
    'dxupdate.cab':'E18A5404B612E88FA8B403C9B33F064C0A89528DB7EF9A79AA116908D0E6AFED',
    'Aug2008_d3dx9_39_x86.cab':'87D672F2EA01EF2123FE5C92DA82A988CD964CA55AD660CC073D78D8151A7D84',
    'APR2007_xinput_x86.cab':'2ACEA6C8B9F6F7F89EC51365A1E49FBD0D8C42C53418BD0783DBF3F74A744E6D',
}

def runtimes(game):
    redist = Path(os.getenv('EM2DX_REDIST',r'C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Redist\MSVC\14.50.35710'))
    files = {arch:redist/f'vc_redist.{arch}.exe' for arch in ('x86','x64')}
    bootstrap = files['net48'] = stage/'ndp48-web.exe'
    if not bootstrap.is_file():
        with urlopen('https://go.microsoft.com/fwlink/?LinkId=2085155',timeout=60) as web:
            binary = web.read(4*1024*1024)
        if hashlib.sha256(binary).hexdigest().upper()!=runtime_hashes['net48']:
            raise ValueError('Unexpected .NET bootstrapper')
        bootstrap.write_bytes(binary)
    dx = Path(os.getenv('EM2DX_DXREDIST',game.parent/'Steamworks Shared/_CommonRedist/DirectX/Jun2010'))
    files.update({name:dx/name for name in directx_hashes})
    for key,digest in {**runtime_hashes,**directx_hashes}.items():
        path=files[key]
        if hashlib.sha256(path.read_bytes()).hexdigest().upper()!=digest:
            raise ValueError(f'Unexpected Microsoft package {path}')
    return files

def file_info(title,release):
    """Describe a program in its Windows file properties."""
    path=stage/(title.replace(' ','')+'.Info.cs')
    path.write_text('using System.Reflection;\n'
        f'[assembly: AssemblyTitle("{title}")]\n'
        '[assembly: AssemblyProduct("EM2DX")]\n'
        '[assembly: AssemblyCompany("Bloticle")]\n'
        '[assembly: AssemblyDescription("Epic Mickey 2 mod. https://github.com/bloticle/em2dx")]\n'
        f'[assembly: AssemblyVersion("{release}.0")]\n'
        f'[assembly: AssemblyFileVersion("{release}.0")]\n'
        f'[assembly: AssemblyInformationalVersion("{release}")]\n')
    return path

def authenticode(*files):
    """Sign with the publisher's certificate, if one is configured."""
    cert=os.getenv('EM2DX_SIGN_CERT')
    if not cert:
        return
    run([os.getenv('EM2DX_SIGNTOOL','signtool'),'sign','/sha1',cert,'/fd','SHA256',
         '/tr',os.getenv('EM2DX_TIMESTAMP','http://timestamp.digicert.com'),'/td','SHA256',
         '/d','EM2DX','/du','https://github.com/bloticle/em2dx',*files],check=True)

def compile_cs(out, *sources, gui=False, resources=None, main=None):
    args = [framework/'csc.exe','/nologo','/optimize+','/platform:x64','/out:'+str(out)]
    if gui:
        args += ['/t:winexe','/win32icon:'+str(stage/'icon.ico')]
    if main:
        args += ['/main:'+main]
    for name in ('WPF/PresentationCore','WPF/PresentationFramework','WPF/WindowsBase',
                 'System.Xaml','System.Windows.Forms','System.IO.Compression','System.IO.Compression.FileSystem','System.Web.Extensions'):
        args.append('/r:'+str(framework/(name+'.dll')))
    for key,p in (resources or {}).items():
        args.append('/resource:'+str(p)+','+key)
    run([*args,*sources],check=True)


def online_patches(game,payload):
    from prepare_vita_overlay import fingerprint
    folder=stage/'vita-overlay'
    expected=(root/'src/fixes/vita_scripts.inc').read_text()
    assert expected==(folder/'vita_scripts.inc').read_text()
    scripts=json.loads((stage/'vita-sync.json').read_text())['scripts']
    patches={}
    for row in json.loads((folder/'manifest.json').read_text()):
        name=row['name']
        pak=next(r['pak'] for r in scripts if r['script'].lower()==name)
        file=game/'packfiles'/pak
        backup=w.world.backup_path(file)
        archive=backup if backup.exists() else file
        with archive.open('rb') as f:
            header=f.read(36)
            offset=32+struct.unpack_from('<I',header,16)[0]
            count=struct.unpack_from('<I',header,32)[0]
            table=f.read(offset-36)
            for i in range(count):
                size,n,pad,_,_,ptr=struct.unpack_from('<4I4sI',table,i*24)
                if table[count*24+ptr:][:512].split(b'\0')[0].lower()==name.encode():
                    break
                offset+=pad
            else:
                raise ValueError(name)
        meta=dict(pak=pak,offset=offset,n=n,size=size)
        source=w.script_source(archive,meta)
        target=(folder/name).read_bytes()
        assert fingerprint(source)==row['pc'] and fingerprint(target)==row['overlay']
        assert f'{{"{name}",0x{row["pc"]:016x}ull,0x{row["overlay"]:016x}ull}},' in expected
        delta=w.bsdiff4.diff(source,target)
        assert w.bsdiff4.patch(source,delta)==target
        (payload/(name+'.patch')).write_bytes(delta)
        patches[name]=dict(meta,source=w.digest(source),target=w.digest(target))
    bridge=(folder/'bridge.lua').read_bytes()
    assert f'{{"bridge.lua",0,0x{fingerprint(bridge):016x}ull}},' in expected
    (payload/'bridge.lua').write_bytes(bridge)
    patches['bridge.lua']=dict(target=w.digest(bridge))
    assert len(patches)==25
    (payload/'online.json').write_text(json.dumps(patches))

def build(game,out,release,freeze):
    w.version(release)
    runtime_files=runtimes(game)
    out.mkdir(parents=True,exist_ok=True)
    if freeze:
        run([sys.executable,'-m','PyInstaller','--noconfirm','--noupx','--onedir','--console',
             '--name','InstallCore','--paths',here.parent,'--paths',deps,'--distpath',stage/'dist',
             '--specpath',stage,'--workpath',stage/'work',here/'worker.py'],check=True)
    core = stage/'dist/InstallCore'
    payload = core/'payload'
    payload.mkdir(exist_ok=True)
    assert (core/'InstallCore.exe').is_file()
    assert (core/'InstallCore.exe').stat().st_mtime >= max(p.stat().st_mtime for p in (here/'worker.py',here.parent/'neverwas.py'))
    authenticode(core/'InstallCore.exe')
    (payload/'version').write_text(release)
    logo = root/'src/ui/em2dx.png'
    with Image.open(logo) as img:
        # Use the DX portion of the existing logo for Explorer's square icon.
        dx=img.crop((1400,605,2580,1210))
        icon=Image.new('RGBA',(1180,1180))
        icon.paste(dx,(0,288))
        icon.save(stage/'icon.ico')
    signer=stage/'Sign.exe'
    pub=here/'release.pub'
    compile_cs(signer,here/'Sign.cs')
    run([signer,pub],check=True)
    generated=stage/'Build.cs'
    generated.write_text('internal static class Build { public const string Key="'+pub.read_text().strip()+
                         '"; public const string Version="'+release+'"; }\n')
    art={p.stem:p for p in (here/'art').glob('*.png')}
    compile_cs(payload/'em2dx_update.exe',here/'Update.cs',here/'UpdateWindow.cs',generated,
               file_info('EM2DX Updater',release),gui=True,resources={'logo':logo,**art})
    authenticode(payload/'em2dx_update.exe')

    raw=game/w.HUD
    if w.digest(raw.read_bytes())!=w.STOCK:
        raw=Path(str(raw)+'.em2dx_bak')
    stock=raw.read_bytes()
    hud=Path('build-x86/coop/UIhud.pak').read_bytes()
    assert w.digest(stock)==w.STOCK and w.digest(hud) in w.PATCHED
    patch=w.bsdiff4.diff(stock,hud)
    assert w.bsdiff4.patch(stock,patch)==hud
    (payload/'hud.patch').write_bytes(patch)
    online_patches(game,payload)
    source={'em2dx.dll':'build-x86/src/core/Release/em2dx.dll',
            'em2dx_render64.exe':'build-x64/src/render64/Release/em2dx_render64.exe',
            'em2dx_coop.xml':'build-x86/em2dx_coop.xml',
            'em2dx_pins.ini':'docs/em2dx_pins.ini.example',
            'dinput8.dll':'build-x86/src/loader/Release/dinput8.dll',
            'd3d9.dll':'build-x86/src/loader/Release/d3d9.dll'}
    # Sign the build outputs so check.py still compares identical files.
    authenticode(*(root/p for p in source.values() if p.endswith(('.dll','.exe'))))
    for name in (*w.FILES,*w.DEFAULTS,w.INPUT,w.FACTORY):
        if name=='em2dx_update.exe':
            continue
        p=payload/name
        p.parent.mkdir(exist_ok=True)
        copyfile(source.get(name,name),p)
    assert w.digest((payload/'em2dx_coop.xml').read_bytes())==w.CONTROLS
    for name in ('em2dx.dll','dinput8.dll'):
        assert b'EM2DX_QA_TWIN' not in (payload/name).read_bytes().replace(b'\0',b'')
    with ZipFile(stage/'payload.zip','w',compression=ZIP_DEFLATED) as z:
        for p in sorted(core.rglob('*')):
            if p.is_file():
                z.write(p,p.relative_to(core))
        z.write(next(deps.glob('bsdiff4*.dist-info/licenses/LICENSE')),'licenses/bsdiff4.txt')
        z.write(Path(sys.base_prefix)/'LICENSE.txt','licenses/python.txt')
        z.write('third_party/gns/LICENSE','licenses/gns.txt')
    setup=out/'EM2DX-Setup.exe'
    hashes=stage/'RuntimeHashes.cs'
    hashes.write_text('internal static class RuntimeHashes {\n'
        '    internal static readonly System.Collections.Generic.Dictionary<string,string> Files = '
        'new System.Collections.Generic.Dictionary<string,string> {\n'+''.join(
        f'        {{"{key}","{digest}"}},\n' for key,digest in {**runtime_hashes,**directx_hashes}.items())+'    };\n}\n')
    compile_cs(setup,here/'Setup.cs',here/'UpdateWindow.cs',here/'Runtimes.cs',hashes,generated,
               file_info('EM2DX Setup',release),gui=True,
               resources={'payload':stage/'payload.zip','ui':here/'Setup.xaml','logo':logo,**art,**runtime_files})
    # This changes the file, so it must come before the updater signature below.
    authenticode(setup)
    if setup.stat().st_size>64*1024*1024:
        raise ValueError('Installer exceeds updater download limit')
    run([signer,pub,setup,release],check=True)
    print(setup,setup.stat().st_size,w.digest(setup.read_bytes()))


if __name__=='__main__':
    cli=argparse.ArgumentParser()
    cli.add_argument('game',type=Path)
    cli.add_argument('release')
    cli.add_argument('--out',type=Path,default=root/'build-x86/installer-release')
    cli.add_argument('--reuse-worker',action='store_true')
    args=cli.parse_args()
    build(args.game,args.out,args.release,not args.reuse_worker)
