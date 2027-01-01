"""Assemble a separate per-user 5.0.0-rc.20.2 installer and check the extracted files."""
from pathlib import Path
import os, shutil, subprocess as sp, sys, zipfile, hashlib, tempfile
root=Path(__file__).resolve().parent
os.chdir(root)
app=root.parent/'wpbuild50202'
sdk=root.parent/'wpdeps'
release=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else root.parent/'dist'/'WavePilot-5.0.0-rc.20.2'
release.mkdir(exist_ok=True,parents=True)
# Re-link current sources even if a previous executable exists.
sp.run([sys.executable,'build.py'],check=True)
if not (app/'compat/WavePilot.exe').exists():
    sp.run([sys.executable,'compat/build.py'],check=True)
    with zipfile.ZipFile('compat/dist/WavePilot-3.0.0/WavePilot-Portable.zip') as z:z.extractall(app/'compat')
licenses=app/'licenses'
shutil.copytree(sdk/'ucrt64/share/licenses',licenses,dirs_exist_ok=True)
shutil.copy2(next((sdk/'ucrt64/share/icu').glob('*/LICENSE')),licenses/'ICU.txt')
shutil.copy2(sdk/'ort/LICENSE',licenses/'ONNX-Runtime.txt')
shutil.copy2(sdk/'ort/ThirdPartyNotices.txt',licenses/'ONNX-Notices.txt')
shutil.copy2(licenses/'qt6-base/Apache-2.0.txt',licenses/'OpenCV-Apache-2.0.txt')
shutil.copy2('dependencies.json',licenses)
shutil.copy2('NOTICE.txt',licenses)
shutil.copy2('README.txt',app)
shutil.copy2('README.txt',release/'WavePilot.txt')
def digest(f):
    with open(f,'rb') as h:return hashlib.file_digest(h,'sha256').hexdigest()
def check(exe,*args):
    print('Verify',exe.name,*args,flush=True)
    env=os.environ.copy()
    env['PATH']=env['WINDIR']+r'\System32;'+env['WINDIR']
    for k in ['PYTHONHOME','PYTHONPATH','QT_PLUGIN_PATH','QT_QPA_PLATFORM']:env.pop(k,None)
    if '--test' in args:
        result=sp.run([str(exe),*args],cwd=exe.parent,timeout=300,env=env,stderr=sp.PIPE)
        for msg in result.stderr.decode('utf-8',errors='replace').splitlines():
            if msg.startswith(('RC202:', 'RC20:', 'RC19:', 'RC18:', 'RC16:', 'RC15:', 'RC14:', 'RC13.3:', 'RC13.2:', 'RC13:', 'RC12:', 'RC11:', 'RC10:', 'RC9:', 'RC8:', 'RC7:', 'RC lessons:', 'isolated recovery:')):
                print(msg,flush=True)
        result.check_returncode()
    else:
        sp.run([str(exe),*args],cwd=exe.parent,check=True,timeout=45,env=env)
archive=release/'WavePilot-5.0.0-rc.20.2-Portable.zip'
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
    for f in sorted(app.rglob('*')):
        if f.is_file() and '__pycache__' not in f.parts:z.write(f,f.relative_to(app).as_posix())
setup=release/'WavePilot-5.0.0-rc.20.2-Setup.exe'
compiler=Path(os.environ['WINDIR'])/'Microsoft.NET/Framework64/v4.0.30319/csc.exe'
sp.run([str(compiler),'/nologo','/target:winexe','/optimize+','/platform:anycpu','/codepage:65001',
        '/win32icon:compat/wave.ico','/r:System.Drawing.dll','/r:System.Windows.Forms.dll','/r:Microsoft.CSharp.dll',
        '/r:System.IO.Compression.dll','/r:System.IO.Compression.FileSystem.dll',
        '/resource:'+str(archive)+',Payload','/out:'+str(setup),'Setup.cs'],check=True)
source=release/'WavePilot-5.0.0-rc.20.2-Source.zip'
with zipfile.ZipFile(source,'w',zipfile.ZIP_DEFLATED) as z:
    for f in sorted(root.rglob('*')):
        rel=f.relative_to(root)
        if f.is_file() and not set(rel.parts).intersection({'dist','scratch','__pycache__','.git'}) and f.suffix not in {'.raw','.log','.pyc','.exe','.dll'}:
            z.write(f,rel.as_posix())
check(setup,'--verify')
with tempfile.TemporaryDirectory(dir=root.parent) as tmp:
    folder=Path(tmp)
    with zipfile.ZipFile(archive) as z:z.extractall(folder)
    check(folder/'WavePilot.exe','--verify')
    check(folder/'compat/WavePilot.exe','--verify')
    if (root.parent/'panel40.raw').is_file():check(folder/'WavePilot.exe','--test',str(root.parent))
with zipfile.ZipFile(source) as z:
    assert z.testzip()==None and 'compat/Start.cs' in z.namelist() and 'main.cpp' in z.namelist()
(release/'SHA256SUMS.txt').write_text(''.join(f'{digest(f)}  {f.name}\n' for f in [setup,archive,source,release/'WavePilot.txt']))
print('Ready:',[(f.name,f.stat().st_size) for f in release.iterdir()])
