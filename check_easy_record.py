"""Ordinary F6/End/F7 with app key bindings, an isolated profile, and simulated I/O."""
import json
from queue import Queue
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from threading import Event
from importlib.machinery import SourceFileLoader
from importlib.util import spec_from_loader,module_from_spec
import sys

import pilot as p
import winpilot as w
import map_calibration as mc
import placement as terrain
from check_calibration import fixture
from check_regressions import substitute

ROOT=Path(__file__).resolve().parent
spec=spec_from_loader('wavepilot_test_app',SourceFileLoader('wavepilot_test_app',str(ROOT/'WavePilot.pyw')))
mod=module_from_spec(spec)
sys.modules[spec.name]=mod
spec.loader.exec_module(mod)
App=mod.App
CARD=(200,158)
HOME=(110,72)
SIZE=(320,180)
SHIFT=(8,4)
NEW=(118,76)
BASE=[(-4,0),(-3,0),(-2,1),(-1,1),(0,1),(1,1),(2,1),(3,0),(4,0),(0,2)]
def render(phase,look=(0,0),noise=0,seed=317,confirmed=True,preview=True,base=True,speed=None,invalid=False):
    ground=tuple(a+b for a,b in zip(HOME,look))
    frame=bytearray(fixture(look,noise,seed,ghost=ground if phase==2 and preview else None))
    def pix(x,y,color):
        i=4*(y*p.W+x)
        frame[i:i+4]=bytes((*color,0))
    for y in range(151,168):
        for x in range(192,208):
            color=(33,43,187) if phase in (1,2) else (219,222,238)
            if y>=164: color=(45,50,59)
            pix(x,y,color)
    if speed is not None:
        for y in range(133,150):
            for x in range(4,20):
                pix(x,y,(26,23,22))
        for y in range(139,143):
            for x in range(9,13):
                pix(x,y,(0,221,255) if speed else (238,238,238))
    if phase>=3 and (confirmed or invalid):
        ax,ay=ground
        for y in range(-8,0):
            for x in (-2,-1,0,1,2):
                color=(11,12,230) if invalid else (174,45,165) if y<-4 else (43,69,178)
                pix(ax+x,ay+y,color)
        if base:
            for x,y in BASE:
                pix(ax+x,ay+y,(239,241,247))
    if phase==4:
        return bytes((12,25,48,0))*p.W*p.H
    return bytes(frame)

class Time:
    def __init__(self,event=None):
        self.t=0.
        self.event=event
    def wait(self,s):
        self.t+=s
        if self.event and self.event():
            return True
        return False
    def is_set(self):
        return False

class IO:
    size=SIZE
    kind='roblox'
    def __init__(self,mode,clk,confirmed=True,shift=SHIFT,seed=317,focus=None,preview=True,base=True,rapid=False,invalid=False,cash=False,fake_speed=False,jump=False):
        self.mode,self.clock,self.confirmed,self.shift,self.seed,self.focus,self.preview=mode,clk,confirmed,shift,seed,focus,preview
        self.actions=[]; self.aims=[]; self.pos=CARD; self.at=0.
        self.frames={}
        self.base,self.rapid,self.invalid=base,rapid,invalid
        self.cash,self.fake_speed,self.jump=cash,fake_speed,jump
        self.times=(.83,1.05,2.10,2.31) if rapid else (1.05,2.10)
    def grab(self):
        t=self.clock.t
        speed=None
        if self.mode=='record':
            phase=4 if t>=3.2 else 3 if t>=(2.51 if self.rapid else 2.2) else 2 if t>=1.55 else 1 if t>=1.16 else 0
            noise=0 if self.seed is None else int(t*13)%31
            look=(16,-6) if self.jump and t>=2.44 else (0,0)
            if self.rapid:
                speed=t>=2.43 and not self.fake_speed
        else:
            phase=4 if len(self.actions)==2 and t-self.at>=1.04 else 3 if len(self.actions)==2 else (
                  (2 if self.pos==NEW else 1) if self.actions else 0)
            noise=0; look=self.shift
        key=(phase,look,noise,speed)
        if key not in self.frames:
            self.frames[key]=render(phase,look,noise,self.seed or 317,self.confirmed,self.preview,self.base,speed,self.invalid)
        return self.frames[key]
    def local(self):
        t=self.clock.t
        if self.mode!='record':
            return self.pos
        if self.rapid and (t<.97 or t>=2.29):
            return 11,141
        return CARD if t<1.6 else HOME
    def balance(self):
        if not self.cash:
            return None
        return 600 if self.clock.t<2.32 else 200

    def check(self):
        if self.focus is not None and self.focus():
            self.focus=None
            raise w.FocusLost('synthetic focus loss')
    def aim(self,pos):
        self.pos=pos
        self.aims.append(pos)
    def click(self,step,halt):
        assert self.mode=='replay'
        self.actions.append(step.pos)
        self.at=self.clock.t

def launch(app,source,mode,*,end_at=3.45):
    clock=source.clock
    target=SimpleNamespace(kind=source.kind,size=source.size,check=source.check,local=source.local,
                           aim=source.aim,click=source.click)
    start_key=w.F6 if mode=='record' else w.F7
    flags={'startup':True,'end_sent':False}
    def down(k):
        t=clock.t
        if flags['startup']: return k==start_key
        if k==w.END: return t>=end_at
        if k==1 and mode=='record': return any(a<=t<a+.08 for a in source.times)
        return False
    def inside_timer():
        if mode=='record' and down(w.END) and not flags['end_sent']:
            flags['end_sent']=True
            App.keys(app,True)
        return False
    class Capture:
        def __init__(self,target):
            self.grab=source.grab
        def close(self): pass
    def start(kind):
        assert kind==('rec' if mode=='record' else 'run')
        flags['startup']=False
        app.busy=True
        app.action=kind
        if mode=='record':
            clock.event=inside_timer
        App.process(app,kind,target,'Test',app.profile,.72,app.smart,False,55,True)
        app.busy=False
    app.start=start
    app.halt=clock if mode=='replay' else SimpleNamespace(is_set=lambda:False,wait=clock.wait)
    app.last={k:False for k in (w.F6,w.F7,w.END)}
    with substitute(w,down=down,mini_key=lambda:False,Capture=Capture,
                    clock=lambda:clock.t,balance=lambda grab:source.balance(),
                    camera_step=lambda *a: (_ for _ in ()).throw(AssertionError('unexpected turn')),
                    turn_camera=lambda *a: (_ for _ in ()).throw(AssertionError('unexpected turn')),
                    mouse_event=lambda *a: (_ for _ in ()).throw(AssertionError('system input'))):
        App.keys(app,False)
    result=[]
    while not app.events.empty():
        result.append(app.events.get_nowait())
    return result,flags

def app(profile=None,smart=True):
    ui=object.__new__(App)
    ui.busy=False; ui.mini_key=False; ui.night=False; ui.profile=profile; ui.smart=smart
    ui.events=Queue(); ui.finish=Event()
    return ui

def verify_scaled_balance():
    import base64,zlib,night
    # Thresholded central badge from one authorized screenshot. No original
    # screenshot, HUD outside this region, or profile is included.
    serial='eNrt07sNwjAQBuBDLrIFHoW1qHCkDMAIrOIoBWOEEU6ioDn5x46sKPEDKCh9jSV/+qU7P4hatfpeTIr9AvSaydgfpSuLXnYWgVPgXMSnnZo2gjUzMK6TK4uZtyJrbwPr2V52mSjPRE5RqEtFfxCuCL1qgpiRikgQp2+cdR2E3VHxeScGvYRscqL+FgArfi5r5JDJKPHMk5sD7kVZZuHaK6mLerQ/9I96A21NrQY='
    data=zlib.decompress(base64.b64decode(serial))
    tint=bytes((17,199,26,0)); dark=bytes((20,23,24,0))
    def mask(x,y):
        return 0<=x<208 and 0<=y<56 and data[26*y+x//8] & (128>>(x%8))
    def crop(width,height,dx=0,dy=0,noise=False,missing=False):
        return b''.join(tint if (mask(x*208//width-dx,y*56//height-dy) and
                        not (missing and 125<=x*208//width<144)) or
                        (noise and 9<=x<=16 and 9<=y<=17) else dark
                        for y in range(height) for x in range(width))
    for window in ((1600,900),(1920,1080),(2048,1152),(2560,1440),(2880,1620)):
        vw,vh=window
        width,height=round(vw*208/2048),round(vh*56/1152)
        top=round(vh*194/1152)
        frame=crop(width,height)
        assert night.money_responsive(frame,width,height)==1500,(window,width,height)
        assert night.money_responsive(crop(width,height,noise=True),width,height) is None
        assert night.money_responsive(crop(width,height,missing=True),width,height) is None
        assert night.money_responsive(crop(width,height,dy=-18),width,height) is None
        class Capture:
            target=SimpleNamespace(size=window)
            def grab(self): raise AssertionError('no full screenshot or live input')
            def region(self,x,y,w,h):
                assert (x,y,w,h)==((vw-width)//2,top,width,height)
                return frame
        assert w.balance(Capture().grab)==1500
        # Simulate the HUD over green scenery with the native font hue.
        def scenery(image):
            return image.replace(tint,bytes((53,213,13,0))).replace(dark,bytes((12,170,41,0)))
        frame=scenery(frame)
        assert night.money_responsive(frame,width,height) is None
        assert w.balance(Capture().grab)==1500
        frame=scenery(crop(width,height,missing=True))
        assert night.hud_amount(frame,width,height) is None
    assert night.money_responsive(bytes((13,188,23,0))*208*56,208,56) is None
    legacy=b''.join(tint if mask(x+874-920,y+210-194) else dark
                    for y in range(55) for x in range(300))
    assert night.money(legacy) is None
    # Second independent real balance crop from the user's Paperpals panel.
    second='eNrt0zsOwyAMBmBLHhg5go/SmwUfzTfpFZA6NENk14S8SMpeVfGSKJ9ifmEAuOs3ChmIybK/WY4mmDcRIFmFejI2YgqpCpkmx1bgwS6iA3ZkOApWsS/yKglgglW2BPieRWfRdBTvRhJKt2BKNjapF8GzGBfJV0kmvk6oEo8SnquA52gSlH+mkIkBFeI5WxEB/0hyEt0l7DI5mo9G6ny8+zafOS0XEVK4il2FF/EnR9/4sh1NafcM6X2N/rw+DvLDxA=='
    data=zlib.decompress(base64.b64decode(second))
    for width,height in ((208,56),(163,44),(260,70),(293,79)):
        assert night.money_responsive(crop(width,height),width,height)==13991
    print('Exact $1,500 and $13,991 badges, scaled CPU crops, wrong location/noise/missing digit rejected')


def run():
    verify_scaled_balance()
    mod=__import__('wavepilot_test_app')
    with TemporaryDirectory(prefix='wavepilot-easy-record-') as tmp:
        runs=Path(tmp)/'Runs'
        with substitute(mod,DATA=runs):
            io=IO('record',Time())
            controller=app()
            result,flags=launch(controller,io,'record')
            files=[v for k,v in result if k=='saved']
            assert len(files)==1 and flags['end_sent'] and controller.finish.is_set(),result
            file=files[0]; doc=json.loads(file.read_bytes())
            assert set(terrain.placements(p.Profile(doc)))=={1}
            assert 'learned_view' in doc,[(k,v) for k,v in result if k=='error']
            ref=doc['learned_view']
            assert set(ref)=={'version','route','viewport','step','view'}
            assert set(ref['view'])=={'anchor','fit','held','floor'}
            assert len(json.dumps(ref))<14_000
            assert list(runs.parent.iterdir())==[runs] and list(runs.iterdir())==[file]
            profile=p.read(file); original=file.read_bytes()
            assert profile.auto_calibration and profile.calibration
            assert mc.locate(profile.calibration[1],render(0,SHIFT))[0]==NEW
            assert not mc.locate(profile.calibration[1],render(0,SHIFT,seed=417))
            assert not mc.locate(profile.calibration[1],render(0,(55,25)))
            assert mc.locate(profile.calibration[1]*2,render(0,SHIFT))[0]==NEW
            anchor,atlas,floor=profile.calibration[1][0]
            assert not mc.locate(((anchor,atlas,floor),((anchor[0]+5,anchor[1]),atlas,floor)),render(0,SHIFT))
            for smart in (False,True):
                learned=p.read(file)
                io=IO('replay',Time())
                result,flags=launch(app(learned,smart),io,'replay',end_at=40)
                assert [v for k,v in result if k=='result'] and io.actions==[CARD,NEW],result[-12:]
                assert io.aims==[CARD,NEW],io.aims
                for fail in ('unknown','end','focus','red'):
                    clock=Time()
                    io=IO('replay',clock,seed=332 if fail=='unknown' else 317,preview=fail!='red',
                          focus=(lambda:len(io.actions)==1) if fail=='focus' else None)
                    result,_=launch(app(p.read(file),smart),io,'replay',end_at=1.75 if fail=='end' else 39)
                    assert NEW not in io.actions,(fail,result[-5:],io.actions)
                    if fail=='red':
                        assert sum(k=='error' for k,v in result)==1 and 'Клика не было' in str(result[-2][1])
            bad=dict(doc,name='another route with same viewport')
            assert p.Profile(bad).calibration is False
            assert p.Profile(dict(doc,size=[321,180])).calibration is False
            plain={k:v for k,v in doc.items() if k!='learned_view'}
            assert p.Profile(plain).calibration is None
            for options,has_view in ((dict(confirmed=False,base=False),False),
                                     (dict(base=False,invalid=True,cash=True),False),
                                     (dict(base=False),False), # persistent substitute, no purchase
                                     (dict(base=False,cash=True),True),
                                     (dict(seed=None,base=False,cash=True),True),
                                     (dict(rapid=True,seed=None,base=False,cash=True),True),
                                     (dict(rapid=True,seed=None,base=False,cash=True,fake_speed=True),False),
                                     (dict(rapid=True,seed=None,base=False,cash=True,jump=True),False)):
                result,_=launch(app(),IO('record',Time(),**options),'record')
                other=[v for k,v in result if k=='saved'][0]
                mapped=p.read(other)
                assert bool(mapped.calibration)==has_view,(options,result[-8:])
                assert any(k=='log' and ('Первый ракурс запомнен:' if has_view else 'Первый ракурс не сохранён:') in v
                           for k,v in result),(options,result[-8:])
                if has_view:
                    assert mapped.calibration[0]+1==(3 if options.get('rapid') else 2)
                    assert not terrain.has_base(terrain.base_pixels(mapped.steps[mapped.calibration[0]].effect.after))
                    if not options.get('rapid'):
                        io=IO('replay',Time(),base=False)
                        played,_=launch(app(mapped),io,'replay',end_at=39)
                        assert io.actions==[CARD,NEW] and any(k=='result' for k,v in played),played[-8:]
            assert file.read_bytes()==original
    print('Easy record: app F6/End/F7, isolated auto map after verified placement, legacy/duplicate/conflicting/corrupt, unfamiliar scene, no green, focus/End stop, compact metadata, markerless purchase, substituted body, clean static frames, quick verified HUD action and unchanged recording OK')

if __name__=='__main__':
    run()
