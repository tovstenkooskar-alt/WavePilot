"""Offline tests for one guarded reveal after a later placement fit was rejected."""
import base64,zlib
from types import SimpleNamespace
import pilot as p
import placement as terrain
import winpilot as w
from check_calibration import example,fixture
from check_regressions import substitute

SIZE=(320,180)
CARD=(203,159)
POINT=(110,72)
def base_scene():
    img=bytearray(fixture())
    for i in range(0,len(img),4):
        if terrain.green(img,i):
            img[i+1]=max(img[i],img[i+2])+25
    return bytes(img)

IDLE=base_scene()
good=bytearray(IDLE)
for y in range(POINT[1]-8,POINT[1]):
    for x in range(POINT[0]-2,POINT[0]+3):
        at=4*(y*p.W+x)
        good[at:at+4]=bytes((13,225,12,0))
GOOD=bytes(good)
WRONG=fixture(seed=662)

def saturated(near_rows=range(84,140),far=True):
    # A silhouette plus range on both sides, not a dark wall.
    data=bytearray(IDLE)
    for y in near_rows:
        for x in range(191,215):
            n=(y*p.W+x)*4
            data[n:n+4]=bytes((10,222,10,0))
    if far:
        for y in range(42,132):
            for x in range(46,68):
                n=(y*p.W+x)*4
                data[n:n+4]=bytes((10,222,10,0))
    return bytes(data)

BLOCK=saturated()
# Without the far arc, the normal broad-preview boolean is false, but
# only the outside portion moved: this is not proved attenuation.
PARTIAL=saturated(far=False)

class Time:
    def __init__(self): self.t=0.
    def wait(self,s): self.t+=s
    def is_set(self): return False

def screenshot_trigger():
    # Green threshold mask only (no screenshot or profile), from the
    # authorized Wave 4 snapshot after the reported second-placement failure.
    encoded='eNrV2DGLFDEYBuBkIoyFMHYWFnNgIVhZ2mUVhAMR/8L9A9sF4ZLiCgvB1u5+glcKCjOFhYVw7ZWDWNncgiIjzCZmbr291byTe3cdWC7VzuzDZPPlmy/JCnHRtPd+Ji5vJriGcIF5ezmTvavRN1l1snKlegefcP3tdOUqD6yDLvdu5aoYdH+3MriWcNsMH+GGw/dvkDjXh8+R4evI8LVk+JgwB2RmTPhqwTTlORjCd+zPW5cM3+nSuWT4isWz8t1Dlwzf64XLdguXDN/xnz4/pZxfuod1ot8++wpiHIp0OZd8Z9lnOXdqySxdz8n7j206mxefbh89rQmn7rxLObMMi/r5/ORzwl28QzeTxeX83ZCvdignxF6yCNkx36I13jZLOsE5J7j0Y0qa2K84F9KqpZymSh/vDLUS8Y6ctn1h7JhOkdOr6DSgnSWr1aiu5F3Npcu4zpCO3AmxTo7s1Mgu91xccn5xox2XLr9I970FQUDp4sDgGpAujimJBu2oTHwP7rxAH8iF3KhAurTAHVrCqXiO1JCr41szwuXI5aQrsGvQxqchnCYdOAUV6PVYx9WbO0ucvlhXDjkQUsG5uSByt0QHKBPPOXQ6/i3QFbHT6EAGdlLQibgPTa4KrDO823h1Uxa66G7ePKCcclPOgSlCaRVq0xHjFJgjVJ1ZJ2InodOjuzp2HZokzsU5xLoQqg/MTlnBxRw6uEWysZui8QLXIgdWlI504Hnaca78Sj6v29QVeLzbci3nXsyo8gz+8yph2XUN5/we5WScu6zT/+PwsrAVZ8Zfjrbi/JVz14R4KSTYtdeRe0M6y7jBw+WYTq3h7HZdWHPD8uK9rJyK6t/KoXZHTCbCWilFlvXBHnJ3/eRZZ9/Ppf6SmY8J923y5Iet5vLWo+zeAdnvjWFX+lqHcTjpu3h/tc4/1Fff/QbuGmF/'
    mask=zlib.decompress(base64.b64decode(encoded))
    assert len(mask)==7200
    clear=(75,72,81,0)
    buf=b''.join(bytes((8,201,19,0)) if mask[i//8] & (128>>(i%8)) else bytes(clear)
                 for i in range(p.W*p.H))
    assert terrain.preview_extent(buf,CARD)==(25,30)
    assert terrain.large_preview(buf,CARD) and not terrain.preview_cleared(buf,CARD,25)
    print('Exact Wave 4 screenshot mask: large-preview geometry 25/28 + 30/30 rows; no live placement inference')

def run():
    screenshot_trigger()
    assert terrain.large_preview(BLOCK,CARD)
    assert not terrain.large_preview(PARTIAL,CARD) and not terrain.preview_cleared(PARTIAL,CARD,28)
    assert not terrain.near_wall_preview(BLOCK)
    for case in ('clear','no attenuation','partial','wrong after','ambiguous',
                 'wrong before','no earlier placement','fixed','stop','focus','user button','transient','direct already worked'):
        clock=Time()
        checked=SimpleNamespace(check=lambda:None)
        events=[]; aims=[]; clicks=[]
        target=SimpleNamespace(kind='roblox',size=SIZE,pos=CARD,
                               local=lambda:target.pos,click=lambda *a:clicks.append(a))
        target.check=lambda:checked.check()
        target.aim=lambda pos:(aims.append(pos),setattr(target,'pos',pos))
        prof=p.Profile(example(SIZE))
        source=prof.steps[1]
        world=terrain.Map(prof)
        mask=world.masks[1]
        points=[(4*(y*p.W+x),*IDLE[4*(y*p.W+x):4*(y*p.W+x)+3])
                for y in range(78,100) for x in range(96,124)]
        world.profile=SimpleNamespace(size=SIZE,steps=[prof.steps[0],source,prof.steps[0],source])
        world.fixed_view=case=='fixed'
        world.parking[3]=0
        world.placed={1:POINT} if case!='no earlier placement' else {}
        world.masks[3]=mask
        world.samples[3]=points
        state=lambda img: 'unknown' if ((case=='wrong before' and not aims)
                     or (case=='wrong after' and aims)) else 'after'
        hud=object.__new__(p.HUD)
        hud.kind='card'
        hud.state=state
        card=SimpleNamespace(pos=CARD,effect=hud,context=lambda f:1.)
        world.follow=lambda j:card
        # The test isolates parking, then uses the real Map/Preview guards
        # around an injected fit oracle. The full suite covers the fitter.
        def fit(i,img,*args):
            if case=='ambiguous' or img in (BLOCK,PARTIAL,WRONG):
                return None
            return (0,0),1.,points,None
        world.fit=fit
        world.fit_current=fit
        old_context=p.Step.context
        def grab():
            if not aims:
                return IDLE if case=='transient' else BLOCK
            return {'no attenuation':BLOCK,'partial':PARTIAL,'ambiguous':WRONG}.get(case,IDLE)
        stop=lambda:case=='stop' and clock.t>=.045
        def verify_focus():
            if case=='focus' and clock.t>=.045:
                raise w.FocusLost()
        checked.check=verify_focus
        with substitute(w,down=lambda k:k==1 and case=='user button',stop_key=stop,clock=lambda:clock.t,
                        mouse_event=lambda *a:(_ for _ in ()).throw(AssertionError('no OS input')),
                        turn_camera=lambda *a:(_ for _ in ()).throw(AssertionError('no camera input'))),\
             substitute(p.Step,context=lambda self,frame:1.):
            try:
                initial=IDLE if case=='direct already worked' else BLOCK
                # Both ordinary replay loops call this helper only if the
                # original direct align failed.
                if case=='direct already worked':
                    assert w.align(world,3,initial,lambda *a:None,lambda:IDLE,clock)
                    result,pos=initial,CARD
                else:
                    if case!='fixed':
                        assert w.align(world,3,initial,lambda *a:None,grab,clock) is None
                    result,pos=w.reveal_later_placement(world,3,initial,target,grab,clock,lambda *a:events.append(a),CARD)
            except (w.Stopped,w.FocusLost):
                assert case in ('stop','focus') and not aims and not clicks
                continue
            if case in ('wrong before','no earlier placement','fixed','user button','transient','direct already worked'):
                assert not aims and not clicks,case
                continue
            assert len(aims)==1 and aims[0][1]==24 and not clicks,(case,aims,clicks)
            assert w.reveal_later_placement(world,3,BLOCK,target,grab,clock,lambda *a:None,pos)[1]==pos
            assert len(aims)==1
            candidate=w.align(world,3,result,lambda *a:None,grab,clock)
            if case=='clear':
                assert candidate and candidate.anchor==POINT
                assert not candidate.eligible(IDLE,.72)
                assert candidate.eligible(GOOD,.72),candidate.effect.wait_reason
                hud.state=lambda f:'unknown'
                assert not candidate.eligible(GOOD,.72) and not w.align(world,3,IDLE,lambda *a:None,grab,clock)
                hud.state=lambda f:'after'
                assert not candidate.eligible(BLOCK,.72)
            else:
                assert candidate is None,(case,events)
            assert not clicks
    print('Later reveal: one hover, no input on direct fit or missing card, measured clearance, reject partial/ambiguous/focus/stop; fresh fit and exact green still required')

if __name__=='__main__':
    run()
