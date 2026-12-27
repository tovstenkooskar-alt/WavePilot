"""Fetch only required UCRT components into a local development SDK."""
from pathlib import Path
import tarfile, zipfile, subprocess, hashlib, sys, os, re, json, concurrent.futures
base=Path(__file__).parent.resolve()
(base.parent/'wpdeps').mkdir(exist_ok=True)
os.chdir(base.parent/'wpdeps')
prefix="mingw-w64-ucrt-x86_64-"
url="https://repo.msys2.org/mingw/ucrt64/"
def fetch(link,dest):
    if not Path(dest).exists():
        tmp=dest+'.tmp'
        subprocess.run(['curl.exe','--max-time','120','--retry','2','-fLsS',link,'-o',tmp],check=True)
        Path(tmp).replace(dest)
db=json.loads((base/'dependencies.json').read_text())
def package(name):
    info=db[name]
    file=info['FILENAME'][0]
    fetch(url+file,file)
    if hashlib.file_digest(open(file,'rb'),'sha256').hexdigest()!=info['SHA256SUM'][0]:raise ValueError(file)
    with tarfile.open(file,'r|*') as tf:
        for rec in tf:
            if not rec.isfile():continue
            n=rec.name.lower()
            if ('/share/licenses/' in n or n.endswith('/license') or n.endswith('.dll') or
                (name in ('opencv','qt6-base') and ('/include/' in n or n.endswith('.dll.a')))):
                tf.extract(rec,filter='data')
    print(name, 'OK',flush=True)
def ort():
    fetch('https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/1.20.1/microsoft.ml.onnxruntime.1.20.1.nupkg','ort.zip')
    if hashlib.file_digest(open('ort.zip','rb'),'sha256').hexdigest()!='9c32108e9a1c78b090a95c2a219f244dd5f067d4caf68fb0f967103f3f20839c':raise ValueError('Microsoft.ML.OnnxRuntime')
    with zipfile.ZipFile('ort.zip') as z:
        for n in z.namelist():
            if n=='LICENSE' or 'include/' in n or ('win-x64/native' in n and n.endswith('.dll')) or n.lower().endswith(('license.txt','thirdpartynotices.txt')):
                z.extract(n,'ort')
if __name__=='__main__':
    ort()
    with concurrent.futures.ThreadPoolExecutor(5) as pool:
        for x in pool.map(package,sys.argv[1:] or db.keys()):pass
