
"""Offline, read-only calibration probe. No desktop, no Roblox, no input."""
import argparse
import json
import math
from pathlib import Path
import random
from types import SimpleNamespace
import pilot as p
import placement as terrain

def decode_image(path):
    try:
        from PIL import Image
    except ImportError as err:
        raise SystemExit('Install Pillow in the offline test environment to read image files.') from err
    with Image.open(path) as image:
        if not (1.72 <= image.width/image.height <= 1.84):
            raise ValueError(f'{path.name}: use an uncropped 16:9 client image')
        return image.convert('RGBA').resize((p.W,p.H),Image.Resampling.BOX).tobytes('raw','BGRA')

def compile_view(map_name,home,frames):
    if len(frames)<3 or len(set(frames))<2:
        raise ValueError('Use at least three distinct consecutive reference frames per pose')
    atlas=terrain.ground_atlas([SimpleNamespace(map_view=p.map_view(f)) for f in frames],home)
    return (map_name,home,atlas) if atlas else None

def predict(views,frame):
    candidates=[]
    for name,home,atlas in views:
        if shift:=terrain.atlas_shift(frame,atlas,home):
            candidates.append((name,(home[0]+shift[0],home[1]+shift[1])))
    if not candidates or any(name!=candidates[0][0] or math.dist(pt,candidates[0][1])>2.5
                             for name,pt in candidates[1:]):
        return None
    return candidates[0]

def probe(views,cases):
    stats=dict(positives=0,correct=0,negatives=0,rejected=0,max_error=0.)
    for label,frame,name,expected in cases:
        got=predict(views,frame)
        if expected is None:
            stats['negatives']+=1
            stats['rejected']+=int(got is None)
            print(label,'rejected' if got is None else 'FALSE_ACCEPT')
        else:
            stats['positives']+=1
            delta=math.dist(got[1],expected) if got and got[0]==name else None
            if delta is not None:
                stats['max_error']=max(stats['max_error'],delta)
                stats['correct']+=int(delta<=2.5)
            print(label,'no safe pose' if delta is None else f'error={delta:.2f} normalized px')
    print(json.dumps(stats))
    return stats['positives']==stats['correct'] and stats['negatives']==stats['rejected']

def selftest():
    def frame(seed,shift=(0,0),flare=0):
        rng=random.Random(seed)
        pattern=[(rng.randrange(36,150),rng.randrange(41,160),rng.randrange(39,155),0)
                 for _ in range(64*36)]
        dx,dy=shift
        data=bytearray(4*p.W*p.H)
        for y in range(p.H):
            for x in range(p.W):
                q=max(0,min(63,(x-dx)//5)); r=max(0,min(35,(y-dy)//5))
                base=pattern[64*r+q]
                col=(11,192,15,0) if flare and 183<=x<222 and 77+flare<=y<96+flare else tuple(
                    min(255,v+3*((x-dx)%5)+4*((y-dy)%5)) for v in base[:3])+(0,)
                i=4*(y*p.W+x)
                data[i:i+4]=bytes(col)
        return bytes(data)
    views=[compile_view('synthetic-map',(110,72),[frame(317,flare=i) for i in (0,1,7)])]
    assert all(views)
    cases=[(f'synthetic shift {dx},{dy}',frame(317,(dx,dy),3),'synthetic-map',(110+dx,72+dy))
           for dx,dy in ((17,7),(-13,-6))]
    cases.append(('synthetic lookalike',frame(661,(17,7),3),None,None))
    return probe(views,cases)

def from_manifest(path):
    data=json.loads(path.read_text(encoding='utf-8'))
    def resolved(name):
        return (path.parent/name).resolve(strict=True)
    training={resolved(name) for v in data['references'] for name in v['images']}
    if any(resolved(c['image']) in training for c in data['holdouts']):
        raise ValueError('A held-out image must not be used as a matching reference')
    views=[]
    for view in data['references']:
        item=compile_view(view['map'],tuple(view['anchor']),
                          [decode_image(resolved(n)) for n in view['images']])
        if item:
            views.append(item)
        else:
            print(view['map'],'reference rejected: inadequate recurring ground coverage')
    cases=[(str(i),decode_image(resolved(c['image'])),c.get('map'),
            tuple(c['anchor']) if c.get('anchor') else None) for i,c in enumerate(data['holdouts'],1)]
    if not views or not any(c[3] for c in cases) or not any(not c[3] for c in cases):
        raise ValueError('Need usable references and both matching and negative holdouts')
    return probe(views,cases)

if __name__=='__main__':
    args=argparse.ArgumentParser(description=__doc__)
    args.add_argument('manifest',type=Path,nargs='?')
    args.add_argument('--selftest',action='store_true')
    a=args.parse_args()
    if not a.selftest and a.manifest is None:
        args.error('provide an offline manifest, or --selftest')
    raise SystemExit(0 if (selftest() if a.selftest else from_manifest(a.manifest)) else 1)

