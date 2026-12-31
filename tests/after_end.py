"""Run after python build.py. Only uses disposable fixtures, not Roblox."""
from pathlib import Path
import os, sys, subprocess, tempfile
root = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root))
from build import obj, out, lib, flags
with tempfile.TemporaryDirectory(dir=root.parent) as tmp:
    exe = Path(tmp)/"CheckWatch.exe"
    objects = [obj/p.with_suffix(".o").name for p in root.glob("*.cpp") if p.name != "main.cpp"]
    subprocess.run(["g++", *flags, root/"tests/after_end.cpp", *objects, "-L"+str(lib/"lib"),
        "-lQt6Widgets","-lQt6Gui","-lQt6Core","-lopencv_imgproc","-lopencv_core",
        "-ld3d11","-ldxgi","-lgdi32","-luser32","-lws2_32","-lwinhttp","-lrstrtmgr",
        "-lcrypt32","-ldwmapi","-lole32","-loleaut32","-lwbemuuid","-o",exe],check=True)
    env = os.environ.copy()
    env["PATH"] = str(out)+os.pathsep+env["PATH"]
    subprocess.run([exe],cwd=tmp,env=env,check=True,timeout=60)
