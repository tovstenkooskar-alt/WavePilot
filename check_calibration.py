
"""Scoped multi-view runtime tests. All capture, keyboard and clicks are simulated."""
import json
from pathlib import Path
import math
import random
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import pilot as p
import placement as terrain
import map_calibration as mc

def fixture(shift=(0,0),noise=0,seed=317,ghost=None):
    rng=random.Random(seed)
    colors=[(rng.randrange(36,150),rng.randrange(41,160),rng.randrange(39,155),0)
            for _ in range(64*36)]
    dx,dy=shift
    frame=bytearray(4*p.W*p.H)
    for y in range(p.H):
        for x in range(p.W):
            u,v=x-dx,y-dy
            col,row=max(0,min(63,u//5)),max(0,min(35,v//5))
            base=colors[64*row+col]
            color=tuple(min(255,k+3*(u%5)+4*(v%5)) for k in base[:3])+(0,)
            if noise and 191<=x<213 and 86+noise<=y<100+noise:
                color=(11,192,15,0)
            if ghost and abs(x-ghost[0])<3 and -8<=y-ghost[1]<0:
                color=(13,225,12,0)
            i=4*(y*p.W+x)
            frame[i:i+4]=bytes(color)
    return bytes(frame)

def make_view(shift,anchor):
    samples=[fixture(shift,k) for k in (0,1,7)]
    atlas=terrain.ground_atlas([SimpleNamespace(map_view=p.map_view(f)) for f in samples],anchor)
    floor=mc.ground_window(samples,anchor)
    assert atlas and floor, (shift,anchor,atlas is not None,floor is not None)
    return dict(anchor=anchor,fit=atlas[0],held=atlas[1],floor=floor)

def example(size):
    src=(110,72)
    card=(200,158)
    loc=lambda pt:tuple(pt[i]*size[i]//(320,180)[i] for i in (0,1))
    field=fixture()
    card_press=p.teach(.4,'left',loc(card),size,[(.39,field)])
    before=fixture(ghost=src)
    placement=p.teach(1.4,'left',loc(src),size,[(1.39,before)])
    p.learn_effect(placement,size,before,1.48,[(1.59,field),(1.72,field)])
    out=[card_press,placement]
    terrain.learn_map(out,size,before)
    return dict(version=2,name='calibration-test',target='roblox',size=size,steps=out,
                end=p.pack(p.scene(field)),end_time=1.9)

def run():
    views=(make_view((0,0),(110,72)),make_view((46,0),(156,72)))
    decoded=[mc.checked_view(v) for v in views]
    for dx,dy,target in ((7,4,(117,76)),(51,-4,(161,68))):
        hit=mc.locate(decoded,fixture((dx,dy),3))
        assert hit and math.dist(hit[0],target)<=1.5,(dx,dy,hit and hit[0])
    assert not mc.locate(decoded,fixture((0,0),3,seed=661))
    assert not mc.locate(decoded,fixture((0,38),3))
    conflicting=(decoded[0],((115,72),decoded[0][1],decoded[0][2]))
    assert mc.locate(conflicting,fixture()) is None
    with TemporaryDirectory(prefix='wavepilot-calibration-test-') as tmp:
        runs=Path(tmp)/'Runs'
        runs.mkdir()
        original=example((2560,1440))
        file=runs/'run-test.json'
        file.write_text(json.dumps(original),encoding='utf-8')
        original_bytes=file.read_bytes()
        digest=mc.route_id(original_bytes)
        assert p.read(file).calibration is None
        side=mc.sidecar(file,digest)
        side.parent.mkdir()
        record=dict(version=1,route=digest,viewport=[2560,1440],step=1,map='test map',
                    views=views,verified=2,rejected=1)
        side.write_text(json.dumps(record),encoding='utf-8')
        profile=p.read(file)
        assert profile.calibration is not None and profile.calibration is not False
        world=terrain.Map(profile)
        assert not world.prepare(1,fixture())
        hud=object.__new__(p.HUD)
        hud.kind='card'
        selected=True
        hud.state=lambda frame:'after' if selected else 'unknown'
        card=SimpleNamespace(effect=hud)
        actual_follow=world.follow
        world.follow=lambda idx:card if idx==0 else actual_follow(idx)
        for shift,dest in (((7,4),(117,76)),((51,-4),(161,68))):
            field=fixture(shift)
            step=world.prepare(1,field)
            assert step and math.dist(step.anchor,dest)<=1.5,(shift,world.reason,step and step.anchor)
            assert not step.eligible(field,.72) and not world.nearby(1,step)
            assert step.eligible(fixture(shift,ghost=dest),.72),step.effect.wait_reason
            selected=False
            assert not step.eligible(fixture(shift,ghost=dest),.72)
            selected=True
            assert not step.eligible(fixture((shift[0]-13,shift[1]),ghost=dest),.72)
        assert not world.prepare(1,fixture(seed=662))
        assert not world.prepare(1,fixture((0,38)))
        bad=dict(record,viewport=[1920,1080])
        side.write_text(json.dumps(bad),encoding='utf-8')
        assert p.read(file).calibration is False
        bad=dict(record,step=0)
        side.write_text(json.dumps(bad),encoding='utf-8')
        assert p.read(file).calibration is False
        assert file.read_bytes()==original_bytes
    print('Calibration: independently held-out A/B, legacy/absent, wrong map/pose/route, fresh card and silhouette, unchanged source profile OK')

if __name__=='__main__':
    run()

