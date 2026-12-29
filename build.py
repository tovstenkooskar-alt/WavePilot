from pathlib import Path
import subprocess as sp, shutil, os, re, sys, concurrent.futures
root=Path(__file__).resolve().parent
os.chdir(root)
obj,out,sdk=[root.parent/f for f in ('wpobj506','wpbuild506','wpdeps')]
lib=sdk/'ucrt64'
for folder in [obj,out,out/'platforms']:folder.mkdir(exist_ok=True,parents=True)
qt=lib/'include/qt6'
flags=['-std=c++20','-O2','-Wa,-mbig-obj','-DNOMINMAX','-DUNICODE','-D_UNICODE','-D_WIN32_WINNT=0x0a00','-DQT_NO_KEYWORDS','-Wall','-Wextra']
for path in [lib/'include/opencv5',qt,qt/'QtWidgets',qt/'QtCore',qt/'QtGui',sdk/'ort/build/native/include']:flags.extend(['-isystem',str(path)])
def run(args):sp.run(list(map(str,args)),check=True)
def compile(src):
    dst=obj/src.with_suffix('.o')
    if not dst.exists() or any(f.stat().st_mtime>dst.stat().st_mtime for f in [src,*root.glob('*.hpp'),*root.glob('*.inc'),Path(__file__)]):
        print('Compiling',src,flush=True)
        run(['g++',*flags,'-c',src,'-o',dst])
    return dst
def package():
    for name in ['qwindows','qoffscreen']:
        shutil.copy2(lib/f'share/qt6/plugins/platforms/{name}.dll',out/'platforms')
    sources=[lib/'bin',Path(shutil.which('g++')).parent,sdk/'ort/runtimes/win-x64/native']
    dlls={f.name.lower():f for folder in reversed(sources) for f in folder.glob('*.dll')}
    seen=set()
    missing=set()
    def pull(file):
        if file.name.lower() in seen:return
        seen.add(file.name.lower())
        data=sp.check_output(['objdump','-p',str(file)],errors='ignore',text=True)
        for n in re.findall(r'DLL Name: ([^\s]+)',data):
            if n.lower() in dlls:
                source=dlls[n.lower()]
                if n.lower() not in seen:
                    shutil.copy2(source,out)
                    pull(source)
            elif not (Path(os.environ['WINDIR'])/'System32'/n).exists() and not n.lower().startswith(('api-ms-','ext-ms-')):
                missing.add(n)
    for f in list((out/'platforms').glob('*.dll'))+list(out.glob('*.exe')):pull(f)
    for dll in sources[2].glob('*.dll'):
        shutil.copy2(dll,out)
        pull(dll)
    print('files',len(seen),'missing',sorted(missing))
    if missing:sys.exit(2)
if __name__=='__main__':
    if 'deps' not in sys.argv:
        with concurrent.futures.ThreadPoolExecutor(3) as pool:
            objects=list(pool.map(compile,Path('.').glob('*.cpp')))
        if 'compile' in sys.argv:sys.exit(0)
        run(['windres','app.rc','-O','coff','-o',obj/'app.o'])
        run(['g++',*objects,obj/'app.o','-L'+str(lib/'lib'),'-lQt6Widgets','-lQt6Gui','-lQt6Core','-lopencv_imgproc','-lopencv_core','-ld3d11','-ldxgi','-lgdi32','-luser32','-lws2_32','-lwinhttp','-lrstrtmgr','-lcrypt32','-ldwmapi','-lole32','-loleaut32','-lwbemuuid','-mwindows','-s','-o',out/'WavePilot.exe'])
    package()
