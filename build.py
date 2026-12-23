import sys, subprocess, zipfile, shutil, struct, os
from pathlib import Path

work=Path(__file__).resolve().parent
os.chdir(work)
src=Path(sys.base_prefix)
out=work/'dist'
out.mkdir(parents=True,exist_ok=True)
app=work/'package'
rt=app/'runtime'
rt.mkdir(exist_ok=True,parents=True)
lic=app/'licenses'
lic.mkdir(exist_ok=True)


def icon(size=64):
    line=[(7,33),(19,33),(26,16),(36,48),(45,27),(57,27)]
    def dist(x,y,a,b,c,d):
        u,v=c-a,d-b
        t=max(0,min(1,((x-a)*u+(y-b)*v)/(u*u+v*v)))
        return (a+t*u-x)**2+(b+t*v-y)**2
    buf=bytearray()
    for cy in reversed(range(size)):
        for cx in range(size):
            x,y=cx+.5,cy+.5
            bg=(59,33,18,255)
            if max(0,abs(x-32)-18)**2+max(0,abs(y-32)-18)**2>14**2:
                bg=(0,0,0,0)
            if min(dist(x,y,*a,*b) for a,b in zip(line,line[1:]))<9:
                bg=(191,242,92,255)
            buf.extend(bg)
    buf.extend(bytes(size**2//8))
    data=struct.pack('<IiiHHIIiiII',40,size,size*2,1,32,0,len(buf),0,0,0,0)+buf
    return struct.pack('<HHHBBBBHHII',0,1,1,size,size,0,0,1,32,len(data),22)+data


(app/'wave.ico').write_bytes(icon())
for name in ['WavePilot.pyw','pilot.py','winpilot.py','practice.py','night.py','hud.json','check.py','README.txt']:
    shutil.copyfile(name,app/name)
for name in ['LICENSE-tcl.txt','LICENSE-tk.txt','ThirdParty.txt']:
    shutil.copyfile(name,lic/name)
shutil.copyfile(src/'LICENSE.txt',lic/'Python.txt')
for name in ['python.exe','pythonw.exe','python315.dll','python3.dll','vcruntime140.dll','vcruntime140_1.dll']:
    shutil.copyfile(src/name,rt/name)
for name in ['_tkinter.pyd','_queue.pyd','_ctypes.pyd','libffi-8.dll','tcl90.dll','tcl9tk90.dll',
             'zlib1.dll','libtommath.dll','unicodedata.pyd','select.pyd']:
    shutil.copyfile(src/'DLLs'/name,rt/name)
lib=src/'Lib'
with zipfile.ZipFile(rt/'python315.zip','w',zipfile.ZIP_DEFLATED) as z:
    for f in lib.glob('*.py'):
        z.write(f,f.name)
    for pkg in ['tkinter','encodings','collections','pathlib','ctypes','re','json','string',
                'importlib','urllib','sysconfig','compression','logging']:
        for f in (lib/pkg).rglob('*.py'):
            if 'test' not in f.parts:
                z.write(f,f.relative_to(lib).as_posix())
(rt/'python315._pth').write_text('python315.zip\n.\n..\n',encoding='ascii')
csc=Path(os.environ['SystemRoot'])/'Microsoft.NET'/'Framework64'/'v4.0.30319'/'csc.exe'
def build(name,output,*opts):
    subprocess.run([str(csc),'/nologo','/target:winexe','/optimize+','/platform:anycpu','/codepage:65001',
                    '/win32icon:package/wave.ico','/r:System.Windows.Forms.dll',
                    '/out:'+str(output),*opts,name+'.cs'],check=True)

build('Start',app/'WavePilot.exe')
archive=out/'WavePilot-Portable.zip'
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=7) as z:
    for f in sorted(app.rglob('*')):
        if f.is_file() and '__pycache__' not in f.parts and 'scratch' not in f.parts:
            z.write(f,f.relative_to(app).as_posix())
build('Setup',out/'WavePilot-Setup.exe','/r:Microsoft.CSharp.dll','/r:System.IO.Compression.dll',
      '/r:System.IO.Compression.FileSystem.dll','/resource:'+str(archive)+',Payload')
with zipfile.ZipFile(out/'WavePilot-Source.zip','w',zipfile.ZIP_DEFLATED) as z:
    for name in ['WavePilot.pyw','pilot.py','winpilot.py','practice.py','night.py','hud.json','check.py','README.txt','ThirdParty.txt',
                 'Start.cs','Setup.cs','build.py','LICENSE-tk.txt','LICENSE-tcl.txt']:
        z.write(name,name)
    z.write(app/'wave.ico','wave.ico')
shutil.copyfile('README.txt',out/'WavePilot.txt')
print('Created',[(f.name,f.stat().st_size) for f in out.iterdir()])
