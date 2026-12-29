"""Fit an aligned doorway template and a floor/decor colour likelihood table.
Run from the source directory. Use only the right 2 fps stream from Dec 29
and middle 10 fps stream from Dec 28, 400x300 BGRA. No test frames.
"""
from pathlib import Path
from collections import Counter
import math
def frame(k):
    if k<100:
        with open('../right15.raw','rb') as f:
            f.seek(k*480000)
            data=f.read(480000)
    else:
        data=Path(f'../walkdata466/{k}.raw').read_bytes()
    assert len(data)==480000
    return data
def pixel(f,x,y):
    i=(y*400+x)*4
    return f[i:i+3]
def code(b,g,r):
    if b>102 and g>72 and b>r+49 and g>r+30:return 0
    if r>105 and r>g+55 and r>b+46:return 1
    if min(b,g,r)>111:return 2
    if max(b,g,r)<58:return 3
    return 4
# centre, foot and outer width of the demonstrated door
labels=[(38,94,124,42),(39,148,111,36),(40,194,132,50),
 (204,76,108,49),(210,144,111,45),(212,186,126,51),
 (214,194,135,62),(216,207,146,80),(218,214,155,96)]
counts=[[1]*5 for _ in range(9*11)]
for k,x,y,w in labels:
    f=frame(k)
    for i,c in enumerate(counts):
        for dx in (-2,0,2):
            for dy in (-2,0,2):
                c[code(*pixel(f,x+(i%9-4)*w//9+dx,y-(i//9)*w//8+dy))]+=1
# Positive and negative areas marked on the demonstrated path.
floor,obstacle=Counter(),Counter()
for k,x,y,xx,yy,label in [(38,110,142,163,219,1),(39,115,142,166,217,1),
 (40,120,164,168,216,1),(40,223,168,267,223,1),(210,95,142,155,222,1),
 (212,100,148,163,208,1),(214,221,160,262,200,1),(216,70,176,154,215,1),
 (39,226,137,284,174,0),(38,245,120,285,151,0),(210,227,135,291,174,0),
 (214,255,90,305,146,0),(216,253,110,320,165,0),(40,236,108,265,151,0),
 (204,324,52,353,110,0)]:
    f=frame(k)
    for v in range(y,yy):
        for u in range(x,xx):
            b,g,r=pixel(f,u,v)
            (floor if label else obstacle)[(b//16)*256+(g//16)*16+r//16]+=1
def likelihood(i):
    a=floor[i]/floor.total()
    b=obstacle[i]/obstacle.total()
    return round(100*a/(a+b+.0003))
def row(v):return ','.join(map(str,v))
Path('approach490.inc').write_text(
    'static constexpr int weights[99][5]={'+','.join('{'+row(round(100*n/sum(c)) for n in c)+'}' for c in counts)+'};\n'
    +'static constexpr unsigned char ground[4096]={'+row(likelihood(i) for i in range(4096))+'};\n')
