"""Headless end-to-end checks; no desktop capture, key polling or real input."""
import json
import math
import time
import random
import itertools
from types import SimpleNamespace
from pathlib import Path
import pilot as p
import winpilot as w
import practice as sim
import night
import check_regressions

class Clock:
    t = 0.
    def wait(self,s):
        self.t += max(s, .00001)
    def is_set(self):
        return False


class Arena:
    kind, size = 'practice',(800,450)
    def __init__(self,delays):
        self.t = Clock()
        self.actions = []
        self.delays = delays
        self.start = 0.
        self.ready_at = delays[0]
        self.frames = {(i,s):sim.frame(i,s) for i in range(5) for s in (False,True)}
        self.focus = True
        self.force_stop = False

    def check(self):
        if not self.focus:
            raise RuntimeError('focus')

    def aim(self,pos):
        self.pos=pos

    def local(self):
        return self.pos

    def click(self,step,halt):
        i = len(self.actions)
        assert self.t.t>=self.ready_at
        assert step.pos==self.pos==profile.steps[i].pos
        self.actions.append(self.t.t)
        if len(self.actions)<4:
            self.ready_at = self.t.t + self.delays[len(self.actions)]

    def grab(self):
        return self.frames[len(self.actions),self.t.t>=self.ready_at]

    def run(self):
        w.clock = lambda:self.t.t
        w.down = lambda k:self.force_stop
        return w.play(self,self.grab,self.t,lambda *x:None,profile)


def must_fail(error,fun):
    try:
        fun()
    except error:
        return
    raise AssertionError('Expected '+str(error))


def test_smart(prof):
    assert prof.verified==4
    for order in itertools.permutations(range(4)):
        a=Arena([.12,.34,.29,.45])
        a.frames={(i,s):sim.frame(i,s,order) for i in range(5) for s in (False,True)}
        def click(step,halt):
            i=len(a.actions)
            assert a.t.t>=a.ready_at
            assert step.pos==prof.steps[sim.ORDER.index(order[i])].pos
            a.actions.append(step.pos)
            if i<3:
                a.ready_at=a.t.t+a.delays[i+1]
        a.click=click
        w.clock=lambda:a.t.t
        w.down=lambda k:False
        w.play(a,a.grab,a.t,lambda *x:None,prof,.72,True)
        assert len(a.actions)==4
    print('24 randomized target orders OK')


def test_delivery(prof):
    for retry,limit in [(False,1),(True,2)]:
        a=Arena([0]*4)
        w.clock=lambda:a.t.t
        w.down=lambda k:False
        attempts=[]
        a.click=lambda step,halt:attempts.append(a.t.t)
        must_fail(TimeoutError,lambda:w.play(a,a.grab,a.t,lambda *x:None,prof,.72,True,retry))
        assert len(attempts)==limit
    a=Arena([0]*4)
    w.clock=lambda:a.t.t
    tries=[]
    def once(step,halt):
        tries.append(step.pos)
        if len(tries)>1:
            a.actions.append(a.t.t)
    a.click=once
    w.play(a,a.grab,a.t,lambda *x:None,prof,.72,True,True)
    assert len(tries)==5 and tries[0]==tries[1]
    a=Arena([0]*4)
    w.clock=lambda:a.t.t
    epoch=[]
    a.click=lambda s,h:epoch.append(a.t.t)
    def delayed():
        if epoch and a.t.t-epoch[-1]>.8 and len(a.actions)<len(epoch):
            a.actions.append(a.t.t)
        return a.grab()
    w.play(a,delayed,a.t,lambda *x:None,prof,.72,True,True)
    assert len(epoch)==4
    for smart in (False,True):
        a=Arena([0]*4)
        w.clock=lambda:a.t.t
        w.down=lambda k:k==w.F7 and 3<a.t.t<3.2
        attempts=[]
        def lose_before_retry(step,halt):
            attempts.append(step.pos)
            if len(attempts)==2:
                raise w.FocusLost()
        a.click=lose_before_retry
        must_fail(RuntimeError,lambda:w.play(a,a.grab,a.t,lambda *x:None,prof,.72,smart,True))
        assert len(attempts)==2
    print('Dropped, repeated, delayed and unconfirmed clicks OK')


def test_cursor(prof):
    pos=prof.steps[0].pos
    for delay in (60,120,200,500):
        a=Arena([0]*4)
        w.clock=lambda:a.t.t
        w.down=lambda k:False
        a.local=lambda:pos if a.t.t>=.09 else (5,6)
        w.aim_at(a,pos,a.t,delay)
        assert .09+delay/1000<=a.t.t<.112+delay/1000
    a.local=lambda:(5,6)
    must_fail(TimeoutError,lambda:w.aim_at(a,pos,a.t))
    a.t.t=0
    a.local=lambda:pos if a.t.t<.06 else (2,1)
    must_fail(RuntimeError,lambda:w.aim_at(a,pos,a.t))
    a.t.t=0
    a.local=lambda:pos
    w.down=lambda k:a.t.t>=.04
    must_fail(w.Stopped,lambda:w.aim_at(a,pos,a.t))
    w.down=lambda k:False
    sent=[]
    orig=w.send
    try:
        def fake_send(count,ptr,size):
            sent.append((ptr._obj.mouse.flags,a.t.t))
            return 1
        w.send=fake_send
        w.Target.click(a,prof.steps[0],a.t)
        assert [e[0] for e in sent]==[2,4] and sent[1][1]-sent[0][1]>=.064
        seq=iter([pos,(2,1)])
        a.local=lambda:next(seq)
        must_fail(RuntimeError,lambda:w.Target.click(a,prof.steps[0],a.t))
        assert len(sent)==2
    finally:
        w.send=orig
    print('Cursor arrival, adjustable dwell, manual drift, End and button dispatch OK')


def test_stop_boundary(prof):
    """Cancel during the last position check, motion, or a button hold."""
    send=w.send
    step=prof.steps[0]
    sent=[]
    def dispatch(count,ptr,size):
        sent.append(ptr._obj.mouse.flags)
        return 1
    try:
        w.send=dispatch
        for key in (w.END,None):
            a=Arena([0]*4)
            w.clock=lambda:a.t.t
            checks=[]
            def local():
                checks.append(True)
                return step.pos
            a.local=local
            a.t.is_set=lambda:key is None and len(checks)>=2
            w.down=lambda k:k==key and len(checks)>=2
            must_fail(w.Stopped,lambda:w.Target.click(a,step,a.t))
            assert not sent
        a=Arena([0]*4)
        w.clock=lambda:a.t.t
        w.down=lambda k:False
        a.approach=lambda pos,halt:setattr(a,'force_stop',True)
        a.t.is_set=lambda:a.force_stop
        must_fail(w.Stopped,lambda:w.aim_at(a,step.pos,a.t))
        assert not hasattr(a,'pos')
        for button,expected in [('left',[2,4]),('right',[8,16])]:
            a=Arena([0]*4)
            a.pos=step.pos
            w.clock=lambda:a.t.t
            w.down=lambda k:k==w.END and a.t.t>=.025
            held=SimpleNamespace(pos=a.pos,button=button,hold=.20)
            sent.clear()
            must_fail(w.Stopped,lambda:w.Target.click(a,held,a.t))
            assert sent==expected and .025<=a.t.t<.05
    finally:
        w.send=send
        w.down=lambda k:False
    print('End, cancellation at dispatch, motion and button release OK')


def test_menu():
    """A button rises on hover. The second click must select the row, not close the menu."""
    size=(958,598)
    points=[(230,210),(645,207),(730,380)]
    keys=[p.point(pt,size) for pt in points]
    def image(stage,hover=False):
        frame=bytearray(p.W*p.H*4)
        for i,(x,y) in enumerate(keys):
            if i>0 and stage==0:
                break
            color=bytes((15,180,25,0)) if stage>i else bytes((200,200,200,0))
            if stage==i==0 and hover:
                y-=3
            # Thin lines represent the outline and text of a menu button.
            for j in (-6,0,6):
                a=((y+j)*p.W+x-11)*4
                frame[a:a+22*4]=color*22
        return bytes(frame)
    frames={(i,h):image(i,h) for i in range(4) for h in (True,False)}
    clk=Clock()
    w.clock=lambda:clk.t
    times=(1.,2.,3.)
    w.down=lambda k:(k==w.END and clk.t>6.4 or k==1 and any(t<=clk.t<t+.08 for t in times))
    def stage():
        return sum(t+.11<clk.t for t in times)
    def hovering():
        return any(t-.24<=clk.t<t+.42 for t in times)
    arena=SimpleNamespace(kind='roblox',size=size,check=lambda:None,
                          local=lambda:points[min(2,stage())] if hovering() else (20,20))
    doc=w.record(arena,lambda:frames[stage(),hovering()],clk,lambda *a:None,'Menu')
    menu=p.Profile(doc)
    assert menu.verified==3 and menu.steps[0].can_hover(frames[0,False])
    assert not menu.steps[0].eligible(frames[0,False],.72)
    assert menu.steps[1].effect.state(frames[0,False])!='after'
    assert not menu.steps[2].eligible(frames[3,False],.72)
    def replay(smart,fail,prof=menu):
        clk.t=0.
        w.down=lambda k:False
        calls=[]
        def click(step,halt):
            assert step.pos==points[len(calls)]
            calls.append(step.pos)
        arena.click=click
        arena.pos=None
        arena.aim=lambda pos:setattr(arena,'pos',pos)
        arena.local=lambda:arena.pos
        def grab():
            n=len(calls)
            if fail=='closed' and n>=2:
                return frames[0,False]
            if fail=='no hover':
                return frames[0,False]
            return frames[n,n<3 and arena.pos==points[n]]
        def run():
            w.play(arena,grab,clk,lambda *a:None,prof,.84,smart,True,500)
        if fail:
            must_fail((TimeoutError,RuntimeError),run)
        else:
            run()
        assert calls==points[:{'closed':2,'no hover':0,'unverified':1,None:3}[fail]], calls
    for smart in (False,True):
        for fail in (None,'closed','no hover'):
            replay(smart,fail)
    # Legacy sparse captures can be missing a result. The arrow was already
    # present before selection, so it cannot prove the action succeeded.
    del doc['steps'][1]['effect']
    for smart in (False,True):
        replay(smart,'unverified',p.Profile(doc))
    print('Three-button recording, hover, End, delayed save, selection vs closed menu OK')


def test_pause():
    for smart in (False,True):
        for after_click in (False,True):
            a=Arena([0]*4)
            w.clock=lambda:a.t.t
            events=[]
            begin=None
            def check():
                nonlocal begin
                if begin is None and (len(a.actions)==1 if after_click else hasattr(a,'pos')):
                    begin=a.t.t
                if begin is not None and a.t.t<begin+25:
                    raise w.FocusLost()
                if a.t.t>80:
                    raise AssertionError('resume was missed')
            a.check=check
            def down(k):
                if begin is None or k!=w.F7:
                    return False
                elapsed=a.t.t-begin
                return 24<elapsed<25.3 or 26<elapsed<26.2
            w.down=down
            def report(key,msg):
                if key in ('paused','resumed'):
                    events.append((key,a.t.t))
            w.play(a,a.grab,a.t,report,profile,.72,smart,True)
            assert [k for k,t in events]==['paused','resumed']
            assert len(a.actions)==4 and a.actions[int(after_click)]>=begin+26
            assert events[1][1]>=begin+26
    a=Arena([0]*4)
    w.clock=lambda:a.t.t
    w.down=lambda k:k==w.END and a.t.t>.1
    must_fail(w.Stopped,lambda:w.wait_focus(a,a.t,lambda *a:None))
    print('Focus loss before/after press, held F7, fresh F7, End during pause OK')


def test_input():
    send,metric,cursor=w.send,w.screenmetric,w.cursor
    calls=[]
    try:
        w.screenmetric=lambda i:{76:-1920,77:-50,78:4480,79:1490}[i]
        def dispatch(count,ptr,size):
            m=ptr._obj.mouse
            calls.append((m.flags,m.dx*4480//65536-1920,m.dy*1490//65536-50))
            return 1
        w.send=dispatch
        for xy in [(-1920,-50),(-1,240),(0,0),(2559,1439)]:
            w.absolute_move(*xy)
            assert calls[-1]==(0xe001,*xy)
        must_fail(RuntimeError,lambda:w.absolute_move(2560,0))
        w.down=lambda k:False
        a=Arena([0]*4)
        def lose_focus():
            a.focus=False
            return profile.steps[0].pos
        a.local=lose_focus
        must_fail(RuntimeError,lambda:w.Target.click(a,profile.steps[0],a.t))
        assert len(calls)==4
        # Exercise the production approach, dwell and click on a simulated desktop.
        calls.clear()
        w.cursor=lambda:calls[-1][1:] if calls else (1,1)
        target=w.Target.__new__(w.Target)
        target.x,target.y=-1000,30
        target.size=Arena.size
        target.check=lambda:None
        target.clear=lambda pos:None
        step=profile.steps[0]
        w.clock=lambda:a.t.t
        w.aim_at(target,step.pos,a.t,120)
        assert a.t.t>=.145 and target.local()==step.pos
        target.click(step,a.t)
        assert [x[0] for x in calls]==[0xe001,0xe001,2,4] and calls[0]!=calls[1]
    finally:
        w.send,w.screenmetric,w.cursor=send,metric,cursor
    print('Absolute motion on multi-monitor desktop, focus check before sending OK')


def test_menu_hover():
    """Replay with a missing idle sample or a click recorded mid-animation."""
    size=(p.W,p.H)
    pos=(130,70)
    def draw(selected=False,border=False,shadow=False):
        frame=bytearray(p.W*p.H*4)
        def pixel(x,y,color):
            n=((pos[1]+y)*p.W+pos[0]+x)*4
            frame[n:n+3]=bytes(color)
        for y in range(-5,5):
            for x in (0,2):
                pixel(x,y,(0,240,0) if selected else (240,240,240))
        if border:
            for y in range(-8,8):
                pixel(-8,y,(240,240,240))
        if shadow:
            for y in range(5):
                pixel(10,y,(55,55,55))
        return bytes(frame)
    for mid_animation in (False,True):
        idle=draw(shadow=mid_animation)
        hover=draw(border=not mid_animation)
        reference=idle if mid_animation else hover
        selected=draw(True,border=not mid_animation)
        step=p.teach(1.5,'left',pos,size,[(1.48,reference)])
        step['target_view']=p.pack(p.detail(reference,pos))
        p.learn_effect(step,size,reference,1.58,[(1.69,selected),(1.78,selected)])
        prof=p.Profile(dict(name='Hover',version=2,size=size,target='roblox',steps=[step],
                            end=p.pack(p.scene(selected)),end_time=1.8))
        action=prof.steps[0]
        assert not action.approach and action.compare(idle)[0]>.98
        if not mid_animation:
            assert not action.eligible(idle,.84)
            assert action.inspect(idle,.84)[2]=='другой вид кнопки'
        else:
            assert len(action.effect.pixels)==25 and len(action.effect.highlight)==20
        assert p.Policy(prof,.84).choose(idle)==0
        assert action.eligible(hover,.84)
        assert not action.eligible(selected,.72)
        assert action.effect.state(hover)=='before'
        assert action.effect.state(selected)=='after'
        assert action.effect.state(bytes(len(idle)))=='unknown'
        for smart in (False,True):
            for invalid in (False,True):
                clk=Clock()
                calls=[]
                notices=[]
                w.clock=lambda:clk.t
                w.down=lambda k:False
                arena=SimpleNamespace(kind='roblox',size=size,check=lambda:None,pos=None)
                arena.aim=lambda pt:setattr(arena,'pos',pt)
                arena.local=lambda:arena.pos
                arena.click=lambda step,halt:calls.append(arena.pos)
                def grab():
                    if calls:
                        return selected
                    if arena.pos is None:
                        return idle
                    return selected if invalid else hover
                def run():
                    w.play(arena,grab,clk,lambda event,msg:notices.append(event),prof,.84,smart)
                if invalid:
                    must_fail(TimeoutError,run)
                    assert not calls
                else:
                    run()
                    assert calls==[pos]
                assert 'waiting' in notices
    print('Menu hover without idle sample, border animation, countdown, already selected OK')


def test_menu_resume():
    size=(p.W,p.H)
    points=[(120,60),(240,80),(230,120)]
    def page(n):
        buf=bytearray(p.W*p.H*4)
        for i,(x,y) in enumerate(points):
            if i>n:
                break
            color=bytes((45,170,24,0) if i<n else (235,235,235,0))
            for r in range(y-10,y+10):
                j=(r*p.W+x-16)*4
                buf[j:j+128]=color*32
        return bytes(buf)
    screens=[page(i) for i in range(4)]
    steps=[]
    for i,pt in enumerate(points):
        t=i+.5
        d=p.teach(t,'left',pt,size,[(t-.01,screens[i])])
        p.learn_effect(d,size,screens[i],t+.08,[(t+.19,screens[i+1]),(t+.28,screens[i+1])])
        steps.append(d)
    prof=p.Profile(dict(name='Menu',version=2,size=size,target='roblox',steps=steps,
                        end=p.pack(p.scene(screens[3])),end_time=3.0))
    assert w.menu_reset(prof,screens[0],.72)
    assert not w.menu_reset(prof,screens[1],.72)
    for smart in (False,True):
        for reset in (False,True):
            clk=Clock()
            calls=[]
            game=SimpleNamespace(kind='roblox',size=size,stage=0)
            game.aim=lambda pt:setattr(game,'pos',pt)
            game.local=lambda:game.pos
            def check():
                if .95<clk.t<1.6:
                    if reset:
                        game.stage=0
                    raise w.FocusLost()
                if clk.t>8:
                    raise AssertionError('Menu did not recover')
            def click(step,halt):
                if calls:
                    assert clk.t>=2
                assert step.pos==points[game.stage]
                calls.append(step.pos)
                game.stage+=1
            game.check,game.click=check,click
            w.clock=lambda:clk.t
            w.down=lambda k:k==w.F7 and 2<clk.t<2.1
            w.play(game,lambda:screens[game.stage],clk,lambda *a:None,prof,.72,smart)
            assert calls==([points[0]] if reset else [])+points
    print('F7 after focus change, initial menu reset vs still open OK')


def test_camera():
    size=(2560,1440)
    card=(206,159)
    unit=(84,72)
    def frame(dx=0,dy=0,state='empty'):
        f=bytearray(4*p.W*p.H)
        def rect(x,y,width,height,bgr):
            row=bytes((*bgr,0))*width
            for r in range(y,y+height):
                n=4*(r*p.W+x)
                f[n:n+len(row)]=row
        # Irregular dark ground features move while the bottom bar stays put.
        for y in range(34,106):
            for x in range(48,120):
                v=30+((x//7)*43+(y//5)*31+(x//7)*(y//5)*17)%83
                rect(x+dx,y+dy,1,1,(v-9,v-6,v))
        color=(220,150,90) if state=='empty' else (90,45,20)
        rect(card[0]-17,card[1]-10,34,20,color)
        if state in ('green','red','done'):
            color={'green':(10,185,10),'red':(10,15,190),'done':(13,15,17)}[state]
            rect(unit[0]-3+dx,unit[1]-9+dy,6,9,color)
        return bytes(f)
    def teach(t,key,before,after):
        pos=tuple(v*8 for v in key)
        d=p.teach(t,'left',pos,size,[(t-.02,before)])
        d['target_view']=p.pack(p.detail(before,key))
        p.learn_effect(d,size,before,t+.08,[(t+.19,after),(t+.29,after)])
        return d
    actions=[teach(.3,card,frame(),frame(state='floor')),
             teach(1.,unit,frame(state='green'),frame(state='done'))]
    prof=p.Profile(dict(name='Map',target='roblox',size=size,version=2,steps=actions,
                        end_time=1.3,end=p.pack(p.scene(frame(state='done')))))
    world=w.placement.Map(prof)
    assert list(world.masks)==[1]
    # A new white floor marker can support a moving unit, never on its
    # own. Before/after samples are scoped to one confirmed position.
    preview=world.prepare(1,frame(state='floor')).effect
    placed=bytearray(frame(state='done'))
    def mark(buf):
        for x,y in [(-5,0),(-3,0),(0,0),(5,0),(-1,1),(1,1),(2,1),(3,1)]:
            j=4*((unit[1]+y)*p.W+unit[0]+x)
            buf[j:j+3]=bytes((245,245,245))
        return buf
    mark(placed)
    assert not preview.placed_base(placed)
    preview.pressed=p.response(frame(state='green'),unit)
    assert preview.placed_base(placed)
    def partial(buf):
        for x,y in [(-2,1),(1,-1),(1,1),(2,1),(3,1),(4,0),(4,1),(5,1)]:
            j=4*((unit[1]+y)*p.W+unit[0]+x)
            buf[j:j+3]=bytes((245,245,245))
        return buf
    fragment=partial(bytearray(frame(state='done')))
    assert not w.placement.has_base(w.placement.base_pixels(p.response(fragment,unit)))
    assert preview.placed_base(fragment)
    assert not preview.placed_base(partial(bytearray(frame(state='floor'))))
    assert not preview.placed_base(partial(bytearray(frame(state='green'))))
    assert not preview.placed_base(mark(bytearray(frame(state='floor'))))
    assert not preview.placed_base(mark(bytearray(frame(state='green'))))
    assert not preview.placed_base(frame(state='done'))
    preview.pressed=p.response(placed,unit)
    assert not preview.placed_base(placed)
    live=w.placement.LiveUnit(unit,p.response(placed,unit))
    assert live.score(placed)==1 and live.score(frame(state='done'))==0
    # A turned unit may show its base only after the placement animation.
    sample=bytearray(32*18*3)
    flipped=mark(bytearray(p.W*p.H*4))
    for y in range(8):
        for x in range(-7,8):
            color=bytes((240,230,220) if abs(x)<=2 else
                        (160,35,100) if x<0 else (60,30,200))
            i=96*y+3*(16+x)
            sample[i:i+3]=color
            j=4*((unit[1]+y-9)*p.W+unit[0]-x)
            flipped[j:j+3]=color
    turned=w.placement.LiveUnit(unit,sample,SimpleNamespace(after=sample))
    anchor=unit[0],unit[1]-7
    assert turned.turned(flipped,anchor)
    assert not turned.turned(flipped,(unit[0]+10,anchor[1]))
    assert not turned.turned(mark(bytearray(p.W*p.H*4)),anchor)
    assert not turned.turned(bytes(p.W*p.H*4),anchor)
    blocked=bytearray(frame(state='floor'))
    for y in range(32,138):
        i=4*(y*p.W+125)
        blocked[i:i+4*108]=bytes((0,0,124,0))*108
    assert w.placement.blocked_preview(blocked)
    band=bytearray(bytes((65,66,70,0))*p.W*p.H)
    for y in range(24,49):
        start=4*(y*p.W+80)
        band[start:start+960]=bytes((0,0,124,0))*240
    assert not w.placement.blocked_preview(band)
    for y in range(50,138):
        start=4*(y*p.W+205)
        band[start:start+460]=bytes(460)
    assert w.placement.blocked_preview(band) and w.placement.wall_side(band)==-1
    tracker=w.placement.tracking
    matches=[(complex(x,65),complex(x-13,68)) for x in range(40,200,20)]
    with check_regressions.substitute(tracker,points=lambda f,c:[],decode=lambda data:[],
                                      pairs=lambda a,b:matches):
        def drift():
            return tracker.horizontal_drift([b'x'],band,lambda:None)
        assert drift()==-13
        last=matches.pop()
        assert drift() is None
        matches.append(last)
        matches.extend((complex(x,80),complex(x+13,83)) for x in range(40,200,20))
        assert drift() is None
    assert not w.placement.blocked_preview(frame(state='red'))
    for mode in ('clear','second','wall','stop','manual','focus','unconfirmed','fixed','transient'):
        clk=Clock()
        w.clock=lambda:clk.t
        w.down=lambda k:k==w.END and mode=='stop' and clk.t>=.09
        game=SimpleNamespace(check=lambda:None,size=size,pos=prof.steps[0].pos)
        game.local=lambda:game.pos
        aims=[]
        def move(pt):
            aims.append(pt)
            game.pos=pt
        game.aim=move
        def active():
            if mode=='focus' and aims:
                raise w.FocusLost()
        game.check=active
        def grab():
            if mode=='transient' or mode=='clear' and aims or mode=='second' and len(aims)==2:
                return frame(state='floor')
            return blocked
        test=w.placement.Map(prof,fixed_view=mode=='fixed')
        if mode!='unconfirmed':
            test.parking[1]=0
        def run():
            return w.uncover(test,1,blocked,game,grab,clk,lambda *a:None,
                             (0,0) if mode=='manual' else prof.steps[0].pos)
        if mode in ('manual','focus','stop'):
            must_fail({'manual':RuntimeError,'focus':w.FocusLost,'stop':w.Stopped}[mode],run)
            assert len(aims)==int(mode!='manual')
            continue
        image,expected=run()
        assert game.pos==expected
        assert len(aims)=={'clear':1,'second':2,'wall':2}.get(mode,0)
        if mode=='wall':
            assert w.align(test,1,image,lambda *a:None,grab,clk) is None
            w.uncover(test,1,image,game,grab,clk,lambda *a:None,expected)
            assert len(aims)==2
        elif mode in ('clear','second','transient'):
            assert w.align(test,1,image,lambda *a:None,grab,clk)
    print('Blocked preview, clear field, bounded hover, fixed mode, manual override, focus and End OK')
    for dx,dy in [(0,0),(-8,6),(7,-5),(0,9),(16,12),(-15,-11)]:
        bg=frame(dx,dy,'floor')
        step=world.prepare(1,bg)
        assert step and step.pos==((unit[0]+dx)*8,(unit[1]+dy)*8), (dx,dy)
        assert not step.eligible(bg,.72)
        assert not step.eligible(frame(dx,dy,'red'),.72)
        assert step.eligible(frame(dx,dy,'green'),.84)
        assert step.effect.state(bg)=='unknown'
        assert step.effect.state(frame(dx,dy,'done'))=='after'
    assert world.prepare(1,bytes([75])*p.W*p.H*4) is None
    assert world.prepare(1,frame(34,22,'floor')) is None
    # A placed unit can retain green trim where the preview was green.
    # Only the recorded residual colours and positions count as a result.
    def trim(x):
        buf=bytearray(frame(state='done'))
        for y in range(unit[1]-9,unit[1]-5):
            i=4*(y*p.W+unit[0]+x)
            buf[i:i+12]=bytes((10,185,10,0))*3
        return bytes(buf)
    styled=teach(1.,unit,frame(state='green'),trim(-3))
    sample=p.Profile(dict(name='Details',target='roblox',size=size,version=2,
                          steps=[actions[0],styled]))
    moved=w.placement.Map(sample).prepare(1,frame(state='floor'))
    assert moved.effect.state(trim(-3))=='after'
    assert not moved.eligible(trim(-3),.72)
    assert moved.effect.state(trim(0))=='unknown'
    assert moved.effect.state(frame(state='green'))=='before'
    # Bright floors must offer stable colour samples even when none of the
    # dark-map samples survive. A narrow, tall preview is not a horizontal label.
    def light(width,height):
        buf=bytearray(bytes((193,213,223,0))*p.W*p.H)
        for y in range(unit[1]-height,unit[1]):
            i=4*(y*p.W+unit[0]-width//2)
            buf[i:i+4*width]=bytes((10,185,10,0))*width
        return bytes(buf)
    floor=light(0,0)
    narrow=light(2,8)
    slim=teach(1.,unit,narrow,floor)
    bright=p.Profile(dict(name='Light',target='roblox',size=size,version=2,
                          steps=[actions[0],slim]))
    light_map=w.placement.Map(bright)
    assert len(light_map.masks[1])==16 and len(light_map.samples[1])>=80
    assert light_map.prepare(1,floor) is None  # uniform ground is ambiguous
    bar=p.Step(teach(1.,unit,light(8,2),floor),size)
    assert not w.placement.placement_mask(bright.steps[0],bar)
    for smart in (False,True):
        for state in ('green','red','nearby','floor','no result','resume','stop','late'):
            clk=Clock()
            w.clock=lambda:clk.t
            paused=[]
            def report(key,msg):
                if key=='paused':
                    assert not paused and len(calls)==1
                    paused.append(clk.t)
            w.down=lambda k:bool(paused) and clk.t-paused[0]>.12 and k==(w.F7 if state=='resume' else w.END)
            calls=[]
            click_times=[]
            pos=(card[0]*8,card[1]*8)
            corrected=((unit[0]-8)*8,(unit[1]+6)*8)
            game=SimpleNamespace(kind='roblox',size=size,check=lambda:None,pos=None)
            aims=[]
            def aim(pt):
                aims.append(pt)
                game.pos=pt
            game.aim=aim
            game.local=lambda:game.pos
            def click(step,halt):
                calls.append(step.pos)
                click_times.append(clk.t)
            game.click=click
            images={k:frame(-8,6,k) for k in ('empty','floor','green','red','done')}
            def nearby_image(kind):
                buf=bytearray(images['floor'])
                x,y=p.point(game.pos,size)
                for dy in range(-9,0):
                    i=4*((y+dy)*p.W+x-3)
                    buf[i:i+24]=bytes((10,185,10,0) if kind=='green' else (13,15,17,0))*6
                return bytes(buf)
            def grab():
                if not calls:
                    return images['empty']
                if len(calls)==2:
                    if state=='nearby':
                        return nearby_image('done')
                    return images['green' if state=='no result' else 'done']
                if state=='late':
                    if clk.t<21:
                        return bytes([255])*p.W*p.H*4 if clk.t>click_times[0]+.30 else images['floor']
                    return images['green' if game.pos==corrected else 'floor']
                if state in ('red','nearby') and corrected in aims:
                    if state=='nearby' and game.pos!=corrected:
                        return nearby_image('green')
                    if game.pos!=corrected:
                        return nearby_image('green').replace(bytes((10,185,10,0)),bytes((10,15,190,0)))
                    return images['red']
                if game.pos!=corrected:
                    return images['floor']
                if state in ('resume','stop'):
                    return images['green' if aims.count(corrected)==2 else 'floor']
                return images['green' if state=='no result' else state]
            def run():
                w.play(game,grab,clk,report,prof,.72,smart,True,recover=state in ('resume','stop','late'))
            if state=='nearby':
                run()
                assert calls==[pos,(corrected[0]+16,corrected[1])],(calls,aims)
                assert prof.steps[1].pos==(unit[0]*8,unit[1]*8)
                continue
            if state in ('green','resume','late'):
                run()
            elif state=='stop':
                must_fail(w.Stopped,run)
            else:
                must_fail(TimeoutError,run)
            assert calls==([pos,corrected] if state in ('green','no result','resume','late') else [pos])
            if state=='red':
                assert 2<len(aims)<=18,aims
            assert bool(paused)==(state in ('resume','stop'))
            assert prof.steps[1].pos==(unit[0]*8,unit[1]*8)
            if smart and state=='green':
                assert .7<=click_times[1]-click_times[0]<.8,click_times
    print('Camera offsets, fixed HUD, moving preview, wrong map, red, missing units, F7 and End OK')


def test_hud():
    """Unrelated scenery must not control an unchanged speed button or unit card."""
    size=p.W,p.H
    def button(bg,mode):
        buf=bytearray(bytes((bg,bg,bg,0))*p.W*p.H)
        def rect(x,y,width,height,color):
            for row in range(y,y+height):
                j=(row*p.W+x)*4
                buf[j:j+4*width]=bytes((*color,0))*width
        rect(0,125,52,32,(bg*3,45,20))
        if mode!='missing':
            rect(4,134,16,16,(26,23,22))
            if mode=='gold':
                rect(11,141,3,3,(0,221,255))
            else:
                rect(9,140 if mode=='idle' else 141,3,3,(255,255,255))
        return bytes(buf)
    def learn(pos,a,b):
        d=p.teach(.3,'left',pos,size,[(.29,a)])
        p.learn_effect(d,size,a,.38,[(.49,b),(.60,b)])
        return p.Step(d,size)
    s=learn((11,142),button(12,'white'),button(12,'gold'))
    idle,white,gold,missing=[button(72,k) for k in ('idle','white','gold','missing')]
    # Keep the global context stable, change only the world behind the button.
    def local(frame):
        out=bytearray(button(12,'missing'))
        out[125*4*p.W:157*4*p.W]=frame[125*4*p.W:157*4*p.W]
        return bytes(out)
    idle,white,gold,missing=map(local,(idle,white,gold,missing))
    assert not s.eligible(white,.72)
    s.effect=p.fixed_control(s,False)
    assert s.can_hover(idle) and not s.eligible(idle,.72)
    assert s.eligible(white,.84) and not s.eligible(gold,.72)
    assert s.effect.state(gold)=='after' and s.effect.state(missing)=='unknown'
    assert not s.can_hover(missing)
    clk=Clock()
    w.clock=lambda:clk.t
    w.down=lambda k:False
    arena=SimpleNamespace(check=lambda:None)
    assert w.speed_active(s,gold,arena,lambda:gold,clk,lambda *a:None,3)
    assert not w.speed_active(s,gold,arena,lambda:white,clk,lambda *a:None,3)
    # A recording may contain only white hover/idle images. An uncertain
    # result must never send a second toggle or block the next placement.
    old=learn((11,142),button(12,'white'),button(12,'gold'))
    old.effect.after=p.response(idle,old.anchor)
    card=learn((155,160),button(12,'white'),button(12,'gold'))
    world=SimpleNamespace(profile=SimpleNamespace(target='roblox',steps=[None,old,card,None]),
                          masks={0,3},speed_sent=set())
    from check_regressions import substitute
    with substitute(p,fixed_control=lambda step,slot:slot and step is card):
        control=w.optional_speed(world,1)
        assert control and not w.optional_speed(world,0)
    clicks=[]
    arena.aim=lambda pos:None
    arena.local=lambda:old.pos
    arena.click=lambda step,halt:clicks.append(step.pos)
    def run(frame):
        w.handle_speed(world,1,control,arena,lambda:frame,clk,lambda *a:None,50)
    run(gold)
    run(missing)
    run(idle)
    assert not clicks
    run(white)
    run(white)
    assert clicks==[old.pos]

    print('Speed button on changed scenery, idle, active and absent controls OK')


def test_result_cycle():
    timer=Clock()
    clicks=[]
    attempts=[]
    game=SimpleNamespace(kind='roblox',size=(2560,1440),check=lambda:None,pos=(22,34))
    game.local=lambda:game.pos
    game.aim=lambda pos:setattr(game,'pos',pos)
    game.click=lambda step,halt:clicks.append(step.pos)
    first=SimpleNamespace(eligible=lambda frame,threshold:frame=='menu')
    profile=SimpleNamespace(steps=[first])
    dialogs={'win':('win',(1088,1200)),'loss':('loss',(1088,1196))}
    class Reader:
        def __init__(self,*args):
            pass
        def close(self):
            pass
        def grab(self):
            assert timer.t<100
            return dialogs[attempts[-1]] if len(clicks)<len(attempts) else None
    def play(*args,**kwargs):
        assert args[4] is profile
        attempts.append(next(results))
        if len(attempts)==1:
            raise w.Stalled('step timed out')
        if len(attempts)==2:
            kwargs['monitor']()
            raise AssertionError('dialog ignored')
        if len(attempts)==3:
            return 'recording finished'
        # An early result must interrupt the wait for the recorded end.
        return w.verify_end(game,lambda:None,timer,lambda *a:None,profile,
                            timer.t+25,timer.t+30,kwargs['monitor'])
    def run(loss,win):
        return w.play_loop(game,lambda:'menu',timer,lambda *a:None,profile,.72,True,False,120,True,loss,win)
    with check_regressions.substitute(w,clock=lambda:timer.t,down=lambda k:False,
            Capture=Reader,play=play,replay_dialog=lambda frame,size,**kw:frame), \
            check_regressions.substitute(w.placement,placements=lambda prof:{4:True}):
        results=iter(('loss','loss','win'))
        assert run(True,False)=='recording finished' and len(attempts)==3
        assert clicks==[(1088,1196)]*2
        attempts.clear()
        clicks.clear()
        results=iter(('win','win','win','loss'))
        assert run(False,True).startswith('Поражение') and len(attempts)==4
        assert clicks==[(1088,1200)]*3 and timer.t<20
        attempts.clear()
        clicks.clear()
        results=iter(('win',))
        assert run(True,False).startswith('Победа') and not clicks
        for mode in ('stop','changed','manual','outcome'):
            calls=[]
            def read():
                calls.append(1)
                if mode=='manual':
                    game.pos=(1,1)
                if len(calls)<3:
                    return 'win',(300,400)
                return ('loss',(300,400)) if mode=='outcome' else None
            def waiting():
                w.await_retry(game,lambda:'menu',timer,lambda *a:None,profile,.72,read,{'win','loss'})
            with check_regressions.substitute(w,down=lambda key:key==w.END and
                    len(calls)>=(2 if mode=='stop' else 3)):
                must_fail(RuntimeError if mode=='manual' else w.Stopped,waiting)
            assert not clicks
        # A stale prompt cannot initiate a second click or start a new round.
        must_fail(RuntimeError,lambda:w.await_retry(game,lambda:'menu',timer,lambda *a:None,
                  profile,.72,lambda:dialogs['win'],{'win'}))
        assert clicks==[(1088,1200)]
    print('Victory and defeat cycles, early result, one YES, stale prompt and cancellation OK')


def test_landmark_steering():
    tracker=w.placement.tracking
    check=lambda:None
    # Perspective makes the left and right sides shift by different amounts.
    for sign in (-1,1):
        votes={}
        for k in range(8):
            x=55+k*29
            a=complex(x,50+k%3*13)
            b=a+complex(sign*(18+k*4),10-3*k)
            votes[a,b]=3 if k%2==0 else 1
        dx,agree,total=tracker.steering_consensus(votes,check)
        assert dx*sign>20 and agree==total==8
        assert tracker.steering_consensus(dict.fromkeys(votes,1),check) is None
        for k in range(2):
            a=complex(82+k*32,97)
            votes[a,a-sign*25]=2
        assert tracker.steering_consensus(votes,check)[1:]==(8,10)
        votes[201+107j,201+107j-sign*27]=2
        assert tracker.steering_consensus(votes,check) is None
    repeated={(complex(60+i,70),complex(94,71)):4 for i in range(100)}
    assert tracker.steering_consensus(repeated,check) is None
    # One area or a zoom around the same center cannot specify a pan.
    for width in (2,25):
        nodes=[complex(160+(i-4)*width,60+i%2*20) for i in range(9)]
        votes={(a,a+22 if width==2 else .8*a+32+14j):3 for a in nodes}
        assert tracker.steering_consensus(votes,check) is None
    print('Perspective steering, both directions, conflicting landmarks and zoom OK')


def test_tinted_view():
    m=w.placement
    pose=(1.,0,2,-11)
    points=[]
    frame=bytearray(4*p.W*p.H)
    for x in range(50,270,10):
        for y in range(45,115,10):
            i=4*(y*p.W+x)
            points.append((i,x//2,y,44))
            j=i+4*(2-11*p.W)
            frame[j:j+3]=bytes((x//2,y+12,44))
    steps=[SimpleNamespace(tracks=bytes([n])) for n in range(1,5)]
    def fit(group):
        return m.tinted_view(frame,group,points,(104,72),pose,None)
    with check_regressions.substitute(m.tracking,project=lambda data,*args:
                                      pose if data!=bytes([4]) else (1.,0,10,-11)):
        assert fit(steps[:3]).offset((104,72))==(2,-11)
        assert not fit(steps[:2]*2) and not fit(steps)
        frame[2::4]=bytes(len(frame)//4)
        assert not fit(steps[:3])


def test_spawn_probe():
    m=w.placement
    def field(side=-1):
        frame=bytearray(bytes((100,100,100,0))*p.W*p.H)
        for y in range(75,145):
            for x in range(250,320) if side<0 else range(0,70):
                i=4*(y*p.W+x)
                frame[i:i+4]=bytes((34,34,34,0))
        for y in range(66,140):
            for x in range(197,235) if side<0 else range(90,128):
                i=4*(y*p.W+x)
                frame[i:i+4]=bytes((19,180,30,0))
        return bytes(frame)
    left,right=field(-1),field(1)
    assert m.near_wall_preview(left)==-1 and m.near_wall_preview(right)==1
    assert not m.near_wall_preview(bytes(4*p.W*p.H))
    assert not m.near_wall_preview(bytes((0,220,0,0))*p.W*p.H)
    def run(frame=left,*,fresh=None,selected=True,scene=.76,card_scene=.84,disabled=False,
            fixed=False,prior=False,stop=False,focus=False,stationary=False,direct=False):
        timer=Clock()
        events=[]
        pos=(650,340)
        hud=object.__new__(p.HUD)
        hud.kind='card'
        hud.state=lambda img:'after' if selected else 'before'
        card=SimpleNamespace(context=lambda frame:card_scene,effect=hud)
        source=SimpleNamespace(context=lambda frame:scene,scene_min=.53)
        world=SimpleNamespace(turns_left=0 if disabled else w.CAMERA_LIMIT,fixed_view=fixed,
                              placed={1:None} if prior else {},parking={1:0},masks={1:()},
                              profile=SimpleNamespace(steps=[card,source]),follow=lambda i:card)
        def check():
            if focus:
                raise w.FocusLost()
        game=SimpleNamespace(kind='roblox',local=lambda:pos,check=check)
        def turn(t,h,k,a):
            assert k==pos
            events.append(('arrow',-1 if a<0 else 1))
        def drag(t,h,k,a,verify):
            assert verify()
            events.append(('drag',-1 if a<0 else 1))
            return True
        with check_regressions.substitute(w,camera_step=lambda *a:None,turn_camera=turn,
                     drag_camera=drag,clock=lambda:timer.t,down=lambda k:stop and k==w.END), \
             check_regressions.substitute(m.tracking,camera_motion=lambda *a:0 if stationary else 4):
            def attempt():
                return w.recover_spawn(world,1,frame,game,lambda:fresh or frame,timer,
                                       lambda *a:None,pos)
            if stop or focus:
                must_fail(w.Stopped if stop else w.FocusLost,attempt)
                assert not events
                return []
            result=attempt()
            if events:
                assert result and world.turns_left==0 and world.local_probe_used
                assert not attempt()
            else:
                assert not result
        return events
    assert run()==[('arrow',-1)]
    assert run(frame=right)==[('arrow',1)]
    assert run(stationary=True)==[('arrow',-1),('drag',-1)]
    assert not run(fresh=right) and not run(selected=False) and not run(scene=.56)
    assert not run(card_scene=.71) and not run(disabled=True) and not run(fixed=True)
    assert not run(prior=True) and not run(stop=True) and not run(focus=True)
    print('Spawn probe: bounded direction, ordinary drag only after no motion; false/changed evidence, disabled, End and lost focus refuse')


def test_repeat_drag():
    for sign in (-1,1):
        assert w.retry_drift(47*sign,35*sign,35*sign)==35*sign
        assert w.retry_drift(47*sign,51*sign,53*sign)==47*sign
        assert w.retry_drift(47*sign,35*sign,47*sign)==35*sign
        assert w.retry_drift(47*sign,-35*sign,35*sign) is None
        assert w.retry_drift(47*sign,35*sign,-35*sign) is None
        assert w.retry_drift(47*sign,27*sign,27*sign) is None
        assert w.retry_drift(26*sign,24*sign,25*sign) is None
    timer=Clock()
    pos=(960,650)
    game=SimpleNamespace(kind='roblox',size=(1280,720),pos=pos,local=lambda:game.pos,
                         check=lambda:None,aim=lambda pt:setattr(game,'pos',pt))
    card=SimpleNamespace(pos=pos,effect=SimpleNamespace(
        state=lambda f:'before' if game.pos==pos or lost else 'after'))
    source=SimpleNamespace(context=lambda f:.8,scene_min=.6,tracks=b'')
    frame=bytes((45,45,45,0))*p.W*p.H
    events=[]
    def mouse(flag,x=0,y=0):
        events.append((flag,x))
    def attempt():
        return w.camera_step(world,1,frame,game,lambda:frame,timer,lambda *a:None,pos)
    with check_regressions.substitute(w,mouse_event=mouse,down=lambda k:False,clock=lambda:timer.t), \
         check_regressions.substitute(w.placement.tracking,horizontal_drift=lambda *a:shift,
                                      camera_motion=lambda *a:3):
        for lost in (False,True):
            world=SimpleNamespace(turns_left=w.CAMERA_LIMIT-2,fixed_view=False,placed={},
                parking={1:0},masks={1:()},turn_candidate=True,follow=lambda i:card,
                profile=SimpleNamespace(steps=[None,source]),shared=lambda i:((1,),()),
                mouse_turn=True,camera_motion=3,last_drift=-26,wall_direction=0,
                camera_retried=True)
            events.clear()
            for shift in (-24,-21,-18,-15,-12,-9):
                attempt()
            if lost:
                assert not events
            else:
                assert events.count((8,0))==events.count((16,0))==w.CAMERA_LIMIT-2
                assert events[1]==(1,-5) and events[-2]==(1,-2)
            assert not world.turns_left and game.pos==pos


def test_camera_sweep():
    timer=Clock()
    pos=(208,376)
    game=SimpleNamespace(kind='roblox',size=(1280,720),pos=pos,check=lambda:None,
                         local=lambda:game.pos,aim=lambda pt:setattr(game,'pos',pt))
    card=SimpleNamespace(effect=SimpleNamespace(state=lambda f:'after' if f!='lost' else 'unknown'))
    source=SimpleNamespace(context=lambda f:.8,scene_min=.53,tracks=b'x')
    events=[]
    pairs=[(complex(x,50),complex(x+2,50)) for x in range(40,260,20)]
    def grab():
        moves=events.count(1)
        return 'start' if not moves or mode=='still' else 'lost' if mode=='lost' else 'goal'
    def mouse(flag,x=0,y=0):
        assert flag in (1,8,16) and y==0
        events.append(flag)
    tracker=w.placement.tracking
    with check_regressions.substitute(w,mouse_event=mouse,clock=lambda:timer.t,
            down=lambda k:k==w.END and mode=='end' and len(events)>1), \
         check_regressions.substitute(w.placement,common_ground=lambda s:[],
            field_agreement=lambda f,g:.5,blocked_preview=lambda f:False), \
         check_regressions.substitute(tracker,decode=lambda x:[],points=lambda *a:[],
            pairs=lambda *a:pairs,camera_motion=lambda *a:-4):
        for mode in ('found','still','lost','end'):
            events.clear()
            world=SimpleNamespace(turns_left=3,scan_used=False,pan_rate=.2,placed={},masks={1:()},
                parking={1:1},fixed_view=False,turn_candidate=True,follow=lambda i:card,
                profile=SimpleNamespace(steps=[None,source]),shared=lambda i:((1,),[1]),
                prepare=lambda i,f,c:f=='goal')
            def scan():
                w.scan_camera(world,1,'start',game,grab,timer,lambda *a:None,pos,1)
            if mode=='end':
                must_fail(w.Stopped,scan)
            else:
                scan()
            assert world.scan_used and not world.turns_left
            assert events[0]==8 and events[-1]==16 and events.count(1)==dict(found=2,still=2,lost=2,end=1)[mode]
            scan()
            assert events.count(8)==events.count(16)==1
    print('Bounded camera sweep, early match, stationary view, selection loss and End OK')


def test_camera_drag():
    for mode in ('end','focus','ok','held','lost','error'):
        timer=Clock()
        events=[]
        pos=(540,610)
        def check():
            if events and mode=='focus':
                raise w.FocusLost()
        game=SimpleNamespace(size=(1280,720),pos=pos,check=check,
                             local=lambda:game.pos,aim=lambda pt:setattr(game,'pos',pt))
        def down(key):
            return bool(events and mode=='end' and key==w.END or mode=='held' and key==2)
        def mouse(flag,x=0,y=0):
            events.append(flag)
            if flag==1:
                assert x<0 and not y
                if mode=='error':
                    raise RuntimeError()
        with check_regressions.substitute(w,mouse_event=mouse,down=down,clock=lambda:timer.t):
            def run():
                return w.drag_camera(game,timer,pos,-38,lambda:mode!='lost')
            error={'focus':w.FocusLost,'end':w.Stopped,'held':RuntimeError,'error':RuntimeError}.get(mode)
            if error:
                must_fail(error,run)
            else:
                assert run()==(mode=='ok') and game.pos==pos
            if mode in ('lost','held'):
                assert not events
            else:
                assert events[0]==8 and events[-1]==16 and events.count(16)==1
                assert events[1:-1]==[1]*({'ok':5,'error':1}.get(mode,0))


def test_camera_keys():
    tracker=w.placement.tracking
    for shift in (-12,0,9):
        pairs=[(complex(x,y),complex(x+shift,y)) for x in range(50,251,40)
               for y in (45,78,110)]
        with check_regressions.substitute(tracker,points=lambda f,c:[],pairs=lambda a,b:pairs):
            assert tracker.camera_motion(None,None,None)==shift
            del pairs[5:]
            assert tracker.camera_motion(None,None,None) is None
    cover=bytearray(bytes((65,66,70,0))*p.W*p.H)
    for y in range(40,130):
        i=4*(y*p.W+185)
        cover[i:i+4*42]=bytes((0,0,135,0))*42
    assert w.placement.blocked_preview(cover) and w.placement.tall_preview_side(cover)==-1
    for side in (-1,1):
        field=bytearray(bytes((65,66,70,0))*p.W*p.H)
        x=52 if side<0 else 267
        left=204 if side<0 else 0
        for y in range(40,100):
            i=4*(y*p.W+left)
            field[i:i+464]=bytes(464)
        assert not w.placement.wall_depth(field,side,(x,94))
        for y in range(66,94):
            i=4*(y*p.W+x-3)
            field[i:i+24]=bytes((0,210,0,0))*6
        assert w.placement.wall_depth(field,side,(x,94))==116
        assert not w.placement.wall_depth(field,-side,(x,94))
        assert not w.placement.wall_depth(field,side,(x,45))
    events=[]
    def fake_send(count,ptr,size):
        event=w.C.cast(ptr,w.C.POINTER(w.KeyInput)).contents
        assert count==1 and size==w.C.sizeof(w.Input) and event.type==1
        data=event.payload.keyboard
        events.append((data.vk,data.flags))
        return 1
    for mode in ('left','right','end','focus','cursor','held'):
        events.clear()
        timer=Clock()
        def check():
            if events and mode=='focus':
                raise w.FocusLost()
        game=SimpleNamespace(check=check,local=lambda:(1,2) if events and mode=='cursor' else (0,0))
        def down(key):
            return (key==w.END and events and mode=='end') or (key==w.RIGHT and mode=='held')
        with check_regressions.substitute(w,send=fake_send,down=down,clock=lambda:timer.t):
            def run():
                w.turn_camera(game,timer,(0,0),45 if mode=='right' else -45)
            error={'focus':w.FocusLost,'end':w.Stopped,'cursor':RuntimeError,'held':RuntimeError}.get(mode)
            if error:
                must_fail(error,run)
            else:
                run()
            key=w.RIGHT if mode=='right' else w.LEFT
            assert events==([] if mode=='held' else [(key,1),(key,3)])
    print('Camera arrow release, manual input, focus and End OK')


def panel_letters(text):
    shapes={'P':('110','101','110','100','100'),
            'A':('010','101','111','101','101'),
            'E':('111','100','110','100','111'),
            'R':('110','101','110','101','101'),
            'S':('011','100','010','001','110'),
            'X':('101','101','010','101','101')}
    x=0
    for ch in text:
        if ch==' ':
            x+=2
            continue
        shape=shapes.get(ch,p.LEVEL_FONT.get(ch))
        for y,row in enumerate(shape):
            for i,v in enumerate(row):
                if v=='1':
                    yield x+i,y
        x+=len(shape[0])+1


def test_upgrade_panel():
    # Different field sizes, button widths, unit positions and backgrounds.
    for size,x,y,width in [((1280,720),90,205,44),((1920,1080),1110,611,56),
                           ((2560,1440),1836,420,68),((2560,1440),442,750,80)]:
        cap=SimpleNamespace(target=SimpleNamespace(size=size))
        height=round(.28*width)
        center=x+width//2,y+height//2
        green,cyan,red=(0,210,0),(240,190,0),(0,0,230)
        def region(left,top,w,h):
            buf=bytearray(bytes((57,40,33,0))*w*h)
            def rect(a,b,dx,dy,color):
                for v in range(b,b+dy):
                    start=4*((v+y-top)*w+a+x-left)
                    buf[start:start+4*dx]=bytes((*color,0))*dx
            for n,color in enumerate((green,cyan,red)):
                if n==2 and missing:
                    continue
                a=round(n*width*1.08)
                for b in (0,height):
                    rect(a,b+(offset if n else 0),width,1,color)
                if n==0:
                    rect(a,0,width,upper,green)
                    rect(a,height-lower+1,width,lower,green)
                for u in (a,a+width-1):
                    rect(u,0,1,height,color)
            rect(6,4,12,4,green)
            rect(12,-round(.80*width),stats,4,red)
            if border:
                # The balance obscures part of the panel border on hover.
                rect(18,-round(1.31*width),width,2,(220,220,220))
            if title:
                for line,n in ((unit+' (LVL',0),(str(level)+')',7)):
                    for u,v in panel_letters(line):
                        rect(12+u,-round(1.23*width)+v+n,1,1,(200,200,200))
            return bytes(buf)
        cap.region=region
        upper=lower=1
        offset=0
        missing=False
        border=False
        title=True
        unit,level,stats='PALS',1,22
        panel=w.Upgrade(cap,(center[0]+5,center[1]-3))
        result=panel.read()
        assert result and result[0]==center
        panel.accept(result)
        border=True
        assert panel.same(panel.read())
        title=False
        assert panel.read() is None
        title=True
        field=bytes(4*p.W*p.H)
        assert not panel.scene_ok(field,.63,.53)
        panel.opened_scene=p.scene(field)
        assert panel.scene_ok(field,.63,.53)
        assert not panel.scene_ok(field,.63,.70)
        assert not panel.scene_ok(field,.55,.53)
        assert not panel.scene_ok(bytes([255])*len(field),.63,.53)
        for upper,lower in ((2,1),(1,2),(2,2)):
            assert panel.same(panel.read()) and not panel.changed(panel.read())
        upper=lower=1
        for offset in (0,1,-1,2):
            assert panel.same(panel.read()) and not panel.changed(panel.read())
        offset=4
        assert not panel.read()
        offset=1
        missing=True
        assert not panel.read()
        missing=False
        stats=1
        assert panel.same(panel.read()) and not panel.changed(panel.read())
        level=2
        assert panel.changed(panel.read())
        unit='PARS'
        assert not panel.changed(panel.read())
    print('Upgrade panels: four positions, missing controls and unchanged prices OK')


def test_floor_votes():
    m=w.placement
    # Regularly spaced grey texture over three independent placement areas.
    steps=[SimpleNamespace(anchor=(x,80)) for x in (80,155,230)]
    def samples(step):
        x,y=step.anchor
        return [(4*((y+j)*p.W+x+i),60,60,60)
                for j in range(-8,8) for i in range(-6,6)]
    terrain,common=m.terrain,m.common_ground
    try:
        m.terrain=samples
        m.common_ground=lambda steps:[]
        frame=bytearray(p.W*p.H*4)
        a,b=m.View(1,0,-36,8),m.View(1,0,-20,8)
        near=[(14,a,(-36,8)),(15,b,(-20,8))]
        def paint(step,view):
            for i,*_ in samples(step):
                j=i+4*(view.dx+p.W*view.dy)
                frame[j:j+3]=bytes((60,60,60))
        for step in steps:
            paint(step,a)
        assert m.resolve_floor(frame,steps,near,None) is a
        paint(steps[0],b)
        assert m.resolve_floor(frame,steps,near,None) is None
        for step in steps:
            paint(step,b)
        assert m.resolve_floor(frame,steps,near,None) is None
        assert m.resolve_floor(frame,steps[:2],near,None) is None
        try:
            m.resolve_floor(frame,steps,near,lambda:(_ for _ in ()).throw(w.Stopped()))
            raise AssertionError('stop ignored during floor check')
        except w.Stopped:
            pass
    finally:
        m.terrain,m.common_ground=terrain,common


def test_zoom():
    """Keep the HUD fixed while terrain zooms and a character moves independently."""
    size=(2560,1440)
    card=(206,159)
    unit=(84,72)
    def frame(z=1.,dx=0,dy=0,state='empty',avatar=153,seed=0,angle=0,at=unit):
        image=bytearray(4*p.W*p.H)
        c,s=math.cos(math.radians(angle)),math.sin(math.radians(angle))
        def place(x,y,color):
            i=(y*p.W+x)*4
            image[i:i+3]=color
        for y in range(22,144):
            for x in range(12,303):
                u=round(160+(c*(x-160-dx)+s*(y-90-dy))/z)
                v=round(90+(c*(y-90-dy)-s*(x-160-dx))/z)
                a,b=u//9,v//7
                shade=31+(a*43+b*27+a*b*19+seed*(a+b*b))%90
                place(x,y,bytes((shade-8,shade-2,shade)))
                if state in ('green','red','done') and -3<=u-at[0]<3 and -9<=v-at[1]<0:
                    place(x,y,{'green':b'\x08\xc3\x08','red':b'\x07\x0f\xc3','done':b'\x0b\x0c\x0d'}[state])
        for y in range(85,132):
            for x in range(avatar,avatar+13):
                place(x,y,b'\x1c\x12\x1f')
        for y in range(card[1]-10,card[1]+10):
            for x in range(card[0]-17,card[0]+17):
                place(x,y,b'\xe1\x91\x59' if state=='empty' else b'\x6b\x2b\x17')
        return bytes(image)
    steps=[]
    for i,(pt,start,end) in enumerate(((card,'empty','floor'),(unit,'green','done'))):
        before,after=frame(state=start),frame(state=end)
        t=.4+i
        click=p.teach(t,'left',tuple(n*8 for n in pt),size,[(t-.01,before)])
        p.learn_effect(click,size,before,t+.08,[(t+.19,after),(t+.3,after)])
        steps.append(click)
        w.placement.learn_map(steps,size,before)
    assert 'map_view' not in steps[0] and 'map_view' in steps[1]
    doc=dict(name='Zoom',version=2,size=size,target='roblox',steps=steps)
    prof=p.Profile(json.loads(json.dumps(doc)))
    world=w.placement.Map(prof)
    assert list(world.masks)==[1] and prof.steps[1].map_view==p.map_view(before)
    test_single_recording(frame,doc)
    for z,dx,dy in ((.8,4,8),(.9,-9,4),(1.,3,-5),(1.1,8,-4),(1.13,7,-4),(1.2,-4,8)):
        def current(state):
            return frame(z,dx,dy,state,162)
        floor=current('floor')
        adjusted=world.prepare(1,floor)
        expected=(160+round((unit[0]-160)*z)+dx,90+round((unit[1]-90)*z)+dy)
        assert adjusted and math.dist(adjusted.anchor,expected)<=1.5,(z,expected,adjusted and adjusted.anchor,world.reason)
        assert abs(adjusted.effect.zoom-z)<.03
        assert not adjusted.eligible(floor,.72) and not adjusted.eligible(current('red'),.72)
        hover=current('green')
        assert adjusted.eligible(hover,.84)
        changed=bytearray(hover)
        for n,b,g,r in adjusted.effect.background:
            changed[n:n+3]=bytes((b+35,g+35,r+35))
        assert not adjusted.eligible(changed,.72)
        assert adjusted.effect.state(current('done'))=='after'
        world.remember(1,adjusted)
        assert world.follow(0).pos==prof.steps[0].pos and prof.steps[1].anchor==unit
    assert world.prepare(1,frame(state='floor',seed=13)) is None
    assert world.prepare(1,bytes([60]*p.W*p.H*4)) is None
    clk=Clock()
    w.clock=lambda:clk.t
    w.down=lambda k:False
    shifted=frame(1.1,6,-5,'floor')
    assert w.align(world,1,floor,lambda *a:None,lambda:shifted,clk) is None
    w.down=lambda k:k==w.END and clk.t>.06
    must_fail(w.Stopped,lambda:w.align(world,1,floor,lambda *a:None,lambda:floor,clk))
    w.down=lambda k:False
    second=(211,76)
    extra=dict(steps[0],t=2.4)
    before=frame(state='green',at=second)
    after=frame(state='done',at=second)
    second_step=p.teach(3.4,'left',tuple(n*8 for n in second),size,[(3.39,before)])
    p.learn_effect(second_step,size,before,3.48,[(3.59,after),(3.7,after)])
    actions=steps+[extra,second_step]
    w.placement.learn_map(actions,size,before)
    joint=w.placement.Map(p.Profile(dict(doc,steps=actions)))
    assert joint.shared(1)[0]==(1,3)
    fixed=w.placement.Map(joint.profile,fixed_view=True)
    for i,pt in ((1,unit),(3,second)):
        frozen=fixed.prepare(i,frame(state='floor'))
        assert frozen and frozen.pos==joint.profile.steps[i].pos and frozen.anchor==pt
        assert not fixed.prepare(i,frame(.95,-6,5,'floor',angle=8))
        assert frozen.eligible(frame(state='green',at=pt),.84)
        assert not frozen.eligible(frame(state='red',at=pt),.72)
    for angle in (-8,-4,4,8):
        joint.confirmed.clear()
        for i,pt in [(1,unit),(3,second)]:
            floor=frame(.95,-6,5,'floor',angle=angle)
            moved=joint.prepare(i,floor)
            c,s=.95*math.cos(math.radians(angle)),.95*math.sin(math.radians(angle))
            expected=(154+c*(pt[0]-160)-s*(pt[1]-90),95+s*(pt[0]-160)+c*(pt[1]-90))
            assert moved and math.dist(moved.anchor,expected)<2,(angle,i,expected,joint.reason)
            assert moved.effect.view.angle==angle
            assert not moved.eligible(floor,.72)
            assert moved.eligible(frame(.95,-6,5,'green',angle=angle,at=pt),.84)
            assert moved.effect.state(frame(.95,-6,5,'done',angle=angle,at=pt))=='after'
            joint.remember(i,moved)
    # A wave crosses the centre of a stationary map. The old global mean
    # fails its threshold, yet separated edge patches still agree.
    ref=joint.confirmed[(1,3)]
    busy=bytearray(floor)
    for row in range(40,132):
        i=4*(row*p.W+125)
        busy[i:i+4*80]=bytes((33,185,208,0))*80
    assert w.placement.cost(busy,ref.background,0,0)>10
    assert ref.stationary(busy)
    stationary=joint.prepare(1,busy)
    assert stationary and stationary.effect.tracked and not stationary.eligible(busy,.72)
    for dx,dy,z,turn in [(-2,5,.95,8),(-6,2,.95,8),(-6,5,.85,8),(-6,5,.95,4)]:
        assert not ref.stationary(frame(z,dx,dy,'floor',angle=turn))
    changed=frame(.95,6,-3,'floor',angle=8)
    moved=joint.prepare(1,changed)
    assert moved and not moved.effect.tracked and math.dist(moved.anchor,stationary.anchor)>8
    assert not ref.stationary(bytes([55])*len(floor))
    print('Moving enemies, stable terrain, camera movement and reacquisition OK')
    assert not joint.prepare(1,frame(state='floor',seed=13))
    assert not joint.prepare(1,bytes([45])*len(floor))
    print('Joint camera alignment, four rotations, two positions and unrelated terrain OK')
    steps[1]['map_view']=p.pack(b'bad')
    must_fail(ValueError,lambda:p.Profile(doc))
    print('Map recording, 80-120% zoom, character motion, wrong map, two-frame check and End OK')


def test_single_recording(frame,doc):
    """One recording per field. No camera movement and no numbered action rules."""
    from copy import deepcopy
    import tracking
    bad=deepcopy(doc)
    bad['steps'][-1]['tracks']=p.pack(b'bad')
    must_fail(ValueError,lambda:p.Profile(bad))
    for seed,unit in [(0,(84,72)),(17,(202,83))]:
        level=deepcopy(doc)
        size=level['size']
        steps=level['steps'][:1]
        def action(t,key,a,b):
            step=p.teach(t,'left',tuple(x*8 for x in key),size,[(t-.01,a)])
            step['target_view']=p.pack(p.detail(a,key))
            p.learn_effect(step,size,a,t+.08,[(t+.20,b),(t+.32,b)])
            steps.append(step)
            w.placement.learn_map(steps,size,a)
        def paint(bg,pt,color,rx=3,ry=9):
            image=bytearray(bg)
            for y in range(pt[1]-ry,pt[1]):
                i=4*(y*p.W+pt[0]-rx)
                image[i:i+8*rx]=color*(2*rx)
            return bytes(image)
        action(1.4,unit,frame(state='green',seed=seed,at=unit),
               frame(state='done',seed=seed,at=unit))
        assert steps[-1].get('tracks')
        # A local control above the selected unit, followed by another
        # click on the same control and then a fixed HUD action.
        select=unit[0],unit[1]-4
        popup=select[0]-8,select[1]-11
        empty=frame(state='floor',seed=seed)
        ready=paint(empty,select,bytes((200,30,160,0)),10,14)
        active=paint(ready,select,bytes((25,180,210,0)),5,6)
        selected=paint(active,popup,bytes((210,147,50,0)),11,10)
        upgraded=paint(active,popup,bytes((90,17,200,0)),11,10)
        action(2.4,select,ready,selected)
        action(3.4,popup,selected,upgraded)
        action(4.4,popup,upgraded,selected)
        steps.append(dict(steps[0],t=5.4))
        level.update(steps=steps,name='Field '+str(seed))
        prof=p.Profile(json.loads(json.dumps(level)))
        world=w.placement.Map(prof)
        assert list(world.masks)==[1] and world.follow(3) is prof.steps[3]
        assert not world.prepare(1,frame(state='floor',seed=seed+47))
        assert not world.prepare(1,bytes(4*p.W*p.H))
        for angle in ((-11,13,24,-45,180) if not seed else (0,)):
            floor=frame(1.,3,-4,'floor',seed=seed,angle=angle)
            c,s=math.cos(math.radians(angle)),math.sin(math.radians(angle))
            u,v=unit[0]-160,unit[1]-90
            expected=163+c*u-s*v,86+s*u+c*v
            moved=world.prepare(1,floor)
            assert moved and math.dist(moved.anchor,expected)<1.5,(angle,expected,world.reason)
            assert not moved.eligible(floor,.72)
            assert not moved.eligible(paint(floor,moved.anchor,b'\x08\x08\xc3\0'),.72)
            hover=paint(floor,moved.anchor,b'\x08\xc3\x08\0')
            assert moved.eligible(hover,.84)
            assert moved.effect.state(paint(floor,moved.anchor,b'\x0b\x0c\x0d\0'))=='after'
            world.remember(1,moved)
            dx,dy=moved.effect.shift
            for i,pt in [(2,select),(3,popup),(4,popup)]:
                rebound=world.follow(i)
                assert rebound.anchor==(pt[0]+dx,pt[1]+dy)
                assert rebound.effect.key==rebound.anchor and prof.steps[i].anchor==pt
            assert world.follow(5).anchor==prof.steps[5].anchor

        if not seed:
            # The RGB scene can differ substantially while independent road
            # contours and the placement preview agree in current coordinates.
            source=prof.steps[1]
            old_bg=source.bg
            source.bg=bytes([240])*p.SCENE_SIZE
            direct=w.placement.Map(prof)
            try:
                direct_floor=frame(1.,3,-4,'floor',angle=24)
                assert source.context(direct_floor)<source.scene_min
                direct_moved=direct.prepare(1,direct_floor)
                direct_expected=(101,39)
                assert direct_moved and direct_moved.effect.current_reference and math.dist(direct_moved.anchor,direct_expected)<1.6
                assert not direct_moved.eligible(direct_floor,.72)
                assert not direct_moved.eligible(paint(direct_floor,direct_moved.anchor,b'\x08\x08\xc3\0'),.72)
                direct_hover=paint(direct_floor,direct_moved.anchor,b'\x08\xc3\x08\0')
                assert direct_moved.eligible(direct_hover,.84)
                # Same locally valid tile and silhouette, but global landmarks
                # change after aim. The final pre-press visual check must fail.
                swapped=bytearray(frame(1.,3,-4,'floor',angle=-30,seed=91))
                x,y=direct_moved.anchor
                for yy in range(y-29,y+30):
                    a,b=4*(yy*p.W+x-37),4*(yy*p.W+x+38)
                    swapped[a:b]=direct_hover[a:b]
                assert not direct_moved.eligible(bytes(swapped),.84)
                assert not direct.prepare(1,frame(state='floor',seed=47))
                ambiguous=check_regressions.substitute(w.placement.tracking,project=lambda *a:None)
                with ambiguous:
                    assert not direct.prepare(1,direct_floor)
                frozen=w.placement.Map(prof,fixed_view=True)
                assert not frozen.prepare(1,direct_floor)
                print('Current-view placement: rotation, red/empty, remote landmark drift, unrelated and ambiguous scenes OK')
            finally:
                source.bg=old_bg
        # Reordering the route must not affect associations.
        longer=p.Profile(dict(level,steps=[dict(steps[0],t=.1)]+steps))
        other=w.placement.Map(longer)
        other.remember(2,other.prepare(2,floor))
        assert other.follow(4).anchor==world.follow(3).anchor
        # A distant second hotspot cannot qualify by descriptor votes alone.
        source=prof.steps[1]
        blank=bytes((240,10,190,0))*p.W*p.H
        assert not world.supported(source,blank,w.placement.View(1,0))
        assert tracking.project(source.tracks,blank,unit) is None
        # Replay the card, placement, selection and two popup presses. The
        # virtual field moves even though the recorded controls do not.
        original_positions=[s.pos for s in prof.steps]
        scene=paint(floor,moved.anchor,b'\x0b\x0c\x0d\0')
        head=(select[0]+dx,select[1]+dy)
        button=(popup[0]+dx,popup[1]+dy)
        live=paint(floor,head,bytes((200,30,160,0)),10,14)
        lit=paint(live,head,bytes((25,180,210,0)),5,6)
        menu=paint(lit,button,bytes((210,147,50,0)),11,10)
        bought=paint(lit,button,bytes((90,17,200,0)),11,10)
        initial=frame(1.,3,-4,'empty',seed=seed,angle=angle)
        victory=sim.frame(4,False)
        route=p.Profile(dict(level,steps=steps[:-1],end_time=4.8,end=p.pack(p.scene(victory))))
        assert not world.follow(2).eligible(floor,.72)
        assert not world.follow(3).eligible(bought,.72)
        expected=[steps[0]['pos'],moved.pos,world.follow(2).pos,world.follow(3).pos,world.follow(4).pos]
        expected=list(map(tuple,expected))
        for smart in (True,False):
            clk=Clock()
            w.clock=lambda:clk.t
            w.down=lambda k:False
            events=[]
            game=SimpleNamespace(kind='roblox',size=route.size,pos=None,check=lambda:None)
            game.aim=lambda pos:setattr(game,'pos',pos)
            game.local=lambda:game.pos
            def click(step,halt):
                assert step.pos==game.pos==expected[len(events)]
                events.append((step.pos,clk.t))
            game.click=click
            def grab():
                if not events:
                    return initial
                if len(events)==1:
                    return hover if game.pos==moved.pos else floor
                if len(events)==2:
                    return scene if clk.t-events[-1][1]<.35 else live
                if len(events)==5 and clk.t-events[-1][1]>=.35:
                    return victory
                return bought if len(events)==4 else menu
            def unexpected_turn(*args):
                raise AssertionError('Camera moved despite valid direct placement')
            with check_regressions.substitute(w,turn_camera=unexpected_turn,drag_camera=unexpected_turn):
                result=w.play(game,grab,clk,lambda *a:None,route,.72,smart,auto_turn=True)
            assert [xy for xy,t in events]==expected and 'Финальный экран' in result
            assert [s.pos for s in route.steps]==original_positions[:-1]
    print('Single recording: two fields, direct landmark mapping, selection, popup, repeat and fixed HUD OK')


def test_late_menu():
    from copy import copy
    step=copy(profile.steps[0])
    step.object_kind='menu'
    step.effect=None
    following=copy(profile.steps[1])
    following.t=step.t+71
    for stop in (True,False):
        arena=Arena([0]*4)
        arena.pos=step.pos
        w.clock=lambda:arena.t.t
        w.down=lambda key:stop and key==w.END and arena.t.t>10
        def image():
            return arena.frames[int(arena.t.t>=71),True]
        def run():
            return w.act(arena,image,arena.t,lambda *a:None,step,1,.72,True,True,following)
        if stop:
            must_fail(w.Stopped,run)
            assert arena.t.t<10.2
        else:
            run()
            assert 71<=arena.t.t<72
        assert len(arena.actions)==1
    print('Delayed menu transition, End during passive wait and no repeat OK')


def test_policy():
    ctl=night.Controller()
    good=SimpleNamespace(money=600,level=None,panel=False,victory=False,fit=1,bar=1,
                         fast=False,units=[0]*4)
    for i in range(3):
        assert ctl.decide(i*.1,good) is None
    assert ctl.phase=='funds'
    assert ctl.decide(.3,good)[0]=='aim'
    good.money=499
    for n in range(20):
        assert ctl.decide(.4+n*.1,good) is None
    assert not ctl.actions
    ctl.phase='level'
    ctl.tower=1
    ctl.expected=1
    good.level,good.panel,good.money=1,True,1799
    for n in range(6):
        ctl.decide(3+n*.1,good)
    assert not ctl.actions
    good.money=1800
    for n in range(5):
        ctl.decide(4+n*.1,good)
    assert ctl.phase=='verify' and len(ctl.actions)==1
    must_fail(TimeoutError,lambda:ctl.decide(14,good))
    assert len(ctl.actions)==1 and ctl.confirmed==0
    print('Night 1 budget and missing-response guard OK')


def test_night_route():
    """Drive every decision with synthetic observations, not game screenshots."""
    for fast_at_start in (False, True):
        ctl = night.Controller()
        obs = SimpleNamespace(money=600, level=None, panel=False, victory=False,
                              fit=1, bar=1, fast=fast_at_start, units=[0]*4)
        expected = []
        for i, pos in enumerate(night.TOWERS):
            expected.extend((night.SLOTS[int(bool(i))], pos))
            if i == 0:
                if not fast_at_start:
                    expected.append(night.SPEED)
                continue
            expected.append((pos[0], pos[1]-38))
            expected.extend([night.UPGRADE]*3)

        clicks = []
        stopped = False
        for tick in range(500):
            phase, tower = ctl.phase, ctl.tower
            if phase == 'funds':
                obs.money = night.FUNDS[tower]
            elif phase == 'preview':
                obs.money = night.PLACE_AT[tower]
                obs.units[tower] = 50
            elif phase == 'placed':
                obs.money = ctl.last_money - (1200 if tower else 500)
                obs.units[tower] = 0
            elif phase == 'speed_check':
                obs.fast = True
            elif phase == 'select':
                obs.panel, obs.level = False, None
            elif phase == 'opened':
                obs.panel, obs.level = True, 1
            elif phase == 'level':
                obs.money = night.COST[ctl.expected]
            elif phase == 'verify':
                obs.level = ctl.expected+1
            elif phase == 'finish':
                assert ctl.confirmed == 13
                obs.victory = True
            action = ctl.decide(tick*.12, obs)
            if action and action[0] == 'click':
                clicks.append(action[1])
            elif action and action[0] == 'done':
                stopped = True
                break
        assert stopped and ctl.confirmed == 13 and clicks == expected
    print('Night 1 full simulated route OK: 4 placements, 9 upgrades, stop on victory')


def test_camera_selection():
    """Pass the same four-step practice level from two distinct virtual views."""
    def alternate(frame):
        # Reflect the field and change its backdrop. Coordinates must also move.
        out = bytearray(len(frame))
        for y in range(p.H):
            for x in range(p.W):
                dst = 4*(y*p.W+x)
                src = 4*(y*p.W+p.W-1-x)
                out[dst:dst+3] = bytes(255-v for v in frame[src:src+3])
        return bytes(out)

    views, variants = [], []
    for mirrored in (False, True):
        frames = {(i,on):alternate(sim.frame(i,on)) if mirrored else sim.frame(i,on)
                  for i in range(5) for on in (False,True)}
        steps = []
        for i,k in enumerate(sim.ORDER):
            x,y = sim.CENTERS[k]
            if mirrored:
                x = p.W-1-x
            pos = x*Arena.size[0]//p.W,y*Arena.size[1]//p.H
            t = .7*(i+1)
            blocked,ready = frames[i,False],frames[i,True]
            steps.append(p.teach(t,'left',pos,Arena.size,
                                 [(t-.6,blocked),(t-.5,blocked),(t-.02,ready)]))
            after = frames[i+1,False]
            p.learn_effect(steps[-1],Arena.size,ready,t+.075,[(t+.19,after),(t+.29,after)])
        doc = dict(name='Уровень',version=2,target='practice',size=Arena.size,steps=steps,
                   end_time=3.1,end=p.pack(p.scene(frames[4,False])),
                   start_view=p.pack(p.start_view(frames[0,False])))
        views.append(frames)
        variants.append(p.Profile(doc))

    for variant,frames in zip(variants,views):
        a = Arena([.50]*4)
        a.frames = frames
        w.clock = lambda:a.t.t
        w.down = lambda k:False
        def click(step,halt):
            i = len(a.actions)
            assert a.t.t>=a.ready_at
            assert step.pos==a.pos==variant.steps[i].pos
            a.actions.append(step.pos)
            a.ready_at = a.t.t+.50
        a.click = click
        result = w.play_angles(a,a.grab,a.t,lambda *x:None,variants,smart=True)
        assert len(a.actions)==4 and 'Финальный экран' in result

    # An obvious best match can still be translated relative to fixed click positions.
    start = views[0][0,False]
    stride = p.W*4
    shifted = b''.join(start[i:i+4]*4+start[i:i+stride-16]
                       for i in range(0,len(start),stride))
    distance = p.dist2(p.start_view(shifted),variants[0].start_view)**.5
    assert 0<distance<24 and p.camera_match(shifted,variants) is None
    lit = bytes(min(255,v+12) if i%4!=3 else v for i,v in enumerate(start))
    assert p.camera_match(lit,variants)==0

    # An unrecorded view and two identical views both decline before mouse motion.
    unfamiliar = bytes([128])*(p.W*p.H*4)
    assert p.camera_match(unfamiliar,[SimpleNamespace(start_view=p.start_view(unfamiliar))]) is None
    for frame,profiles in ((unfamiliar,variants),(views[0][0,False],[variants[0]]*2)):
        a = Arena([0]*4)
        w.clock = lambda:a.t.t
        w.down = lambda k:False
        a.aim = lambda *x: (_ for _ in ()).throw(AssertionError('Unexpected mouse movement'))
        a.click = a.aim
        must_fail(RuntimeError,lambda:w.play_angles(a,lambda:frame,a.t,lambda *x:None,profiles))
        w.down = lambda k:k==w.END
        must_fail(w.Stopped,lambda:w.play_angles(a,lambda:frame,a.t,lambda *x:None,profiles))
    # Losing focus after two frames must discard both. End must still work
    # during the pause. F7 must require three new matches before any motion.
    for resume in (False,True):
        a = Arena([0]*4)
        w.clock = lambda:a.t.t
        w.down = lambda k:k==(w.F7 if resume else w.END) and a.t.t>=.36
        def active():
            if .19<=a.t.t<.30:
                raise w.FocusLost()
        a.check=active
        a.aim=lambda *args: (_ for _ in ()).throw(AssertionError('Stale camera match'))
        events=[]
        def capture():
            return start if a.t.t<.45 else unfamiliar
        must_fail(RuntimeError if resume else w.Stopped,
                  lambda:w.play_angles(a,capture,a.t,lambda e,m:events.append(e),variants))
        assert events.count('paused')==1 and events.count('resumed')==int(resume)
        assert not a.actions
    # After the first action, change the scenery but leave the second target
    # looking eligible. Ordinary playback accepts that frame; auto-angle must not.
    frames = views[0]
    bg = bytes.fromhex(sim.BG[1:])[::-1]+b'\x00'
    changed = frames[1,True].replace(bg,bytes([bg[0]+60,bg[1]+60,bg[2]+60,0]))
    second = variants[0].steps[1]
    assert second.eligible(changed,.72)
    from copy import copy
    second=copy(second)
    second.scene_min=p.ANGLE_SCENE_MIN
    assert not second.eligible(changed,.72)
    for smart in (False,True):
        a = Arena([.50]*4)
        w.clock = lambda:a.t.t
        w.down = lambda k:False
        aim_log = []
        first = variants[0].steps[0].pos
        def aim(pos):
            aim_log.append(pos)
            a.pos = pos
        def first_only(step,halt):
            assert not a.actions and step.pos==first
            a.actions.append(step.pos)
            a.ready_at = a.t.t+.50
        def rotated_grab():
            if a.actions and a.t.t>=a.ready_at-.25:
                return changed
            return a.grab()
        a.aim,a.click = aim,first_only
        must_fail(TimeoutError,lambda:w.play_angles(a,rotated_grab,a.t,lambda *x:None,
                                                   variants,smart=smart))
        assert a.actions==[first] and aim_log==[first], (smart,a.actions,aim_log)

    # Recheck after the mouse has arrived, just before sending a click.
    a = Arena([0]*4)
    w.clock = lambda:a.t.t
    w.down = lambda k:False
    a.aim(second.pos)
    must_fail(RuntimeError,lambda:w.act(a,lambda:changed,a.t,lambda *x:None,
                                       second,2,.72,False,True))
    assert not a.actions
    print('Camera selection OK: both views completed; unknown views, End and mid-route drift sent no extra input')


def test_recorded_views(folder):
    """Record two routes from scratch, reload them, and try a third view."""
    def render(view,i,ready):
        image=sim.frame(i,ready,orders[view])
        bg=bytes.fromhex(sim.BG[1:])[::-1]+bytes([0])
        return image.replace(bg,bytes((36,45,38,0)) if view==0 else bytes((152,112,74,0)))

    orders=(sim.ORDER,sim.ORDER[::-1])
    recorded=[]
    scenes=[]
    routes=[]
    for view,order in enumerate(orders):
        frames={(i,r):render(view,i,r) for i in range(5) for r in (False,True)}
        scenes.append(frames)
        route=[(sim.CENTERS[n][0]*800//p.W,250) for n in order]
        routes.append(route)
        clk=Clock()
        w.clock=lambda:clk.t
        times=(1.,2.,3.,4.)
        w.down=lambda k:(k==1 and any(t<=clk.t<t+.08 for t in times)
                         or k==w.END and clk.t>=4.6)
        def stage():
            return sum(clk.t>=t+.11 for t in times)
        def grab():
            i=stage()
            return frames[i,i<4 and clk.t>=times[i]-.30]
        target=SimpleNamespace(kind='roblox',size=Arena.size,check=lambda:None,
                               local=lambda:route[min(3,stage())])
        doc=w.record(target,grab,clk,lambda *a:None,'Test level')
        saved=p.save(folder,doc)
        try:
            profile=p.read(saved)
        finally:
            saved.unlink()
        assert profile.start_view==p.start_view(frames[0,False])
        assert profile.verified==4
        recorded.append(profile)
    for smart in (False,True):
        for view in (0,1,2,3):
            a=Arena([.5]*4)
            a.kind='roblox'
            w.clock=lambda:a.t.t
            w.down=lambda k:False
            aims=[]
            def aim(pos):
                assert view<2 and a.t.t>=.2
                a.pos=pos
                aims.append(pos)
            def click(step,halt):
                assert view<2 and step.pos==a.pos==routes[view][len(a.actions)]
                assert step.scene_min==p.ANGLE_SCENE_MIN
                a.actions.append(step.pos)
                a.ready_at=a.t.t+.5
            a.aim,a.click=aim,click
            if view<2:
                a.frames=scenes[view]
                w.play_angles(a,a.grab,a.t,lambda *x:None,recorded,smart=smart)
                assert aims==a.actions==routes[view]
                assert all(s.scene_min==p.SCENE_MIN for s in recorded[view].steps)
            else:
                # Unknown or continually alternating starts may never touch the pointer.
                def unknown():
                    if view==2:
                        return bytes((70,180,148,0))*p.W*p.H
                    return scenes[round(a.t.t*10)%2][0,False]
                must_fail(RuntimeError,lambda:w.play_angles(a,unknown,a.t,lambda *x:None,
                                                            recorded,smart=smart))
                assert not a.actions and not aims and a.t.t>=5.
    print('F6/End recording, save, reload, two known routes, unknown and unstable starts OK')


def check_recording(folder):
    a = Arena([1.0,1.3,1.0,1.4])
    w.clock = lambda:a.t.t
    seq = [1.1,2.9,4.2,6.]
    def down(k):
        if k==w.END:
            return a.t.t>6.5
        if k==w.F8:
            return .95<a.t.t<.98
        return k==1 and any(x<=a.t.t<x+.05 for x in seq)
    def grab():
        i=sum(t+.06<a.t.t for t in seq)
        return a.frames[i,i<4 and a.t.t>=seq[i]-.18]
    a.local = lambda:profile.steps[min(3,sum(t+.08<a.t.t for t in seq))].pos
    w.down=down
    doc=w.record(a,grab,a.t,lambda *x:None,'Проверка')
    dst=p.save(folder,doc)
    result=p.read(dst)
    assert len(result.steps)==4
    assert result.start_view==p.start_view(a.frames[0,False])
    assert result.matches_end(sim.frame(4,False))
    assert not result.matches_end(sim.frame(3,False))
    assert all(s.compare(sim.frame(i,True))[0]>.95 for i,s in enumerate(result.steps))
    assert all(s.compare(sim.frame(i,False))[0]<.3 for i,s in enumerate(result.steps))
    # A clock collision must never replace a saved profile or a pending write.
    original=dst.read_bytes()
    stamp=int(dst.stem.split('-')[1])
    pending=folder/('run-%d.tmp' % (stamp+1))
    pending.open('x').close()
    real_time=p.time
    try:
        p.time=SimpleNamespace(time_ns=lambda:stamp)
        other=p.save(folder,dict(doc,name='Второй пример'))
        assert other!=dst and dst.read_bytes()==original and pending.read_bytes()==b''
        assert p.read(other).name=='Второй пример'
        other.unlink()
    finally:
        p.time=real_time
        pending.unlink()
    doc['steps'][0]['pos']=[-20,5]
    must_fail(ValueError,lambda:p.save(folder,doc))
    assert dst.read_bytes()==original
    dst.unlink()
    return result


profile=sim.example(Arena.size)
def test_map_numeral():
    before=bytearray(32*18*3)
    after=bytearray(len(before))
    dots=[(6,y) for y in range(15)]+[(x,14) for x in range(7,23)]
    dots+=[(15,y) for y in range(4,10)]+[(14,4),(14,9),(16,9)]
    for x,y in dots:
        i=3*(y*32+x)
        before[i:i+3]=bytes((255,255,255))
        after[i:i+3]=bytes((0,220,0))
    e=p.Effect(dict(zone='pos',delay=.2,dense=True,before=p.pack(before),after=p.pack(after)),
               dict(pos=(150,68)),(320,180))
    assert not e.map_mark(before,'white')
    e.map_selector=True
    assert e.map_mark(before,'white') and e.map_mark(after,'green')
    assert not e.map_mark(after,'white')
    for y in range(4,10):
        i=3*(y*32+15)
        before[i:i+3]=bytes(3)
    assert not e.map_mark(before,'white')


def test_dim_first_placement():
    m=w.placement
    rng=random.Random(36)
    pixels=[rng.choice([25,100]) for _ in range(p.MAP_COLS*p.MAP_ROWS)]
    def step(values):
        return SimpleNamespace(map_view=bytes(c for v in values for c in (v,v,v)),
                               anchor=(110,72),tracks=True,bg=b'')
    dim=step([v//2 for v in pixels])
    bright=step(pixels)
    shifted=step(pixels[3:]+pixels[:3])
    assert m.same_layout(dim,bright) and not m.same_layout(dim,shifted)
    world=m.Map.__new__(m.Map)
    world.masks={0,1,2,3}
    world.samples={0:[],1:[0]*100,2:[0]*100,3:[0]*100}
    world.groups={j:((1,2,3),[1]) for j in (1,2,3)}
    world.recovered={}
    world.profile=SimpleNamespace(steps=[dim,shifted,shifted,shifted])
    world.recover_landmarks(0)
    assert not world.recovered
    world.profile.steps=[dim,bright,bright,bright]
    world.recover_landmarks(0)
    assert len(world.samples[0])>=80 and world.recovered[0].anchor==dim.anchor
    assert not hasattr(dim,'alternate_bg')


def test_scan_between_samples():
    timer=Clock()
    source=SimpleNamespace(context=lambda img:1.,scene_min=.6,tracks=b'test')
    card=SimpleNamespace(effect=SimpleNamespace(state=lambda img:'after'))
    world=SimpleNamespace(profile=SimpleNamespace(steps=[card,source]),masks={1},
        scan_used=False,turns_left=2,fixed_view=False,placed={},turn_candidate=True,
        parking={1:1},follow=lambda i:card,shared=lambda i:([1],True),
        pan_rate=.2,reason='test')
    game=SimpleNamespace(kind='roblox',aim=lambda p:None,local=lambda:(1,1))
    offset=0
    tested=[]
    def mouse(button,dx,dy):
        nonlocal offset
        assert button==1
        offset+=dx
    def grab():
        return offset
    def prepare(i,img,check):
        tested.append(img)
        return img==80
    world.prepare=prepare
    def drag(target,halt,pos,amount,ready,sweep):
        assert ready()
        sweep(lambda:None)
        return True
    sub=check_regressions.substitute
    m=w.placement
    with sub(w,clock=lambda:timer.t,guard=lambda *a:None,drag_camera=drag,mouse_event=mouse), \
         sub(m,common_ground=lambda s:[],blocked_preview=lambda f:False,
             field_agreement=lambda img,g:.3+img/500), \
         sub(m.tracking,camera_motion=lambda *a:-5):
        w.scan_camera(world,1,0,game,grab,timer,lambda *a:None,(1,1),1)
    assert offset==80 and tested==[0,40,80]
    assert not world.turns_left and world.scan_used
    # A bad first direction must not end the search.
    offset=0
    tested.clear()
    world.scan_used=False
    world.turns_left=2
    world.prepare=lambda i,img,check:tested.append(img) or img==-40
    with sub(w,clock=lambda:timer.t,guard=lambda *a:None,drag_camera=drag,mouse_event=mouse), \
         sub(m,common_ground=lambda s:[],blocked_preview=lambda f:False,
             field_agreement=lambda img,g:.67-img/1000), \
         sub(m.tracking,camera_motion=lambda a,b,c:a-b):
        w.scan_camera(world,1,0,game,grab,timer,lambda *a:None,(1,1),1)
    assert tested==[0,40,0,-40] and offset==-40
    print('Local search finds a match after reversing on a poor first view')


def test_ground_atlas():
    import random
    m=w.placement
    at=(110,72)
    def map_frame(seed,shift=(0,0),cover=False,repeat=False):
        rng=random.Random(seed)
        pattern=[(rng.randrange(36,150),rng.randrange(41,160),rng.randrange(39,155),0)
                 for _ in range(64*36)]
        dx,dy=shift
        frame=bytearray(4*p.W*p.H)
        for y in range(p.H):
            for x in range(p.W):
                q=max(0,min(63,(x-dx)//5)); r=max(0,min(35,(y-dy)//5))
                n=36*(q%4)+r if repeat else 64*r+q
                col=(11,192,15,0) if cover and 183<=x<222 and 77<=y<102 else tuple(min(255,v+3*((x-dx)%5)+4*((y-dy)%5)) for v in pattern[n][:3])+(0,)
                i=4*(y*p.W+x)
                frame[i:i+4]=bytes(col)
        return bytes(frame)
    source=map_frame(317)
    md=p.map_view(source)
    sets=[SimpleNamespace(map_view=md) for _ in range(4)]
    atlas=m.ground_atlas(sets,at)
    assert atlas is not None
    for shift in ((0,0),(17,7),(-13,-6)):
        current=map_frame(317,shift,cover=True)
        recovered=m.atlas_shift(current,atlas,at)
        assert recovered and math.dist(shift,recovered)<=1.5,(shift,recovered)
    assert not m.atlas_shift(map_frame(661,(17,7)),atlas,at)
    repeated=map_frame(317,repeat=True)
    rd=p.map_view(repeated)
    alias=m.ground_atlas([SimpleNamespace(map_view=rd)]*4,at)
    assert alias is None or m.atlas_shift(repeated,alias,at) is None
    assert m.ground_atlas(sets[:2],at) is None
    print('Ground atlas: known translated map under local occlusion, unrelated and repetitive lookalikes fail closed')



def test_side_panel():
    frame=bytearray(4*p.W*p.H)
    def line(x,y,width,color):
        k=4*(y*p.W+x)
        frame[k:k+width*4]=bytes((*color,255))*width
    green=(0,220,0)
    red=(0,0,220)
    white=(255,255,255)
    for x,c in [(242,green),(267,(230,170,0)),(291,red)]:
        for y in (119,135):
            line(x,y,22,c)
    line(248,115,60,white)
    def text(unit,level,split=True):
        for y in range(54,70):
            line(246,y,57,(0,0,0))
        values=((unit+' (LVL',55),(str(level)+')',62)) if split else ((unit+' (LVL '+str(level)+')',59),)
        for txt,y in values:
            for a,b in panel_letters(txt):
                line(248+a,y+b,1,white)
    text('PALS',1)
    line(250,75,30,red)
    line(248,127,10,green)
    key=(253,127)
    before=p.side_panel(frame,key)
    first_frame=bytes(frame)
    assert before and p.side_title(before)[1]==1 and not p.side_panel(frame,(300,127))
    line(248,127,3,(0,0,0))
    line(267,75,6,(0,0,0))
    same=p.side_panel(frame,key)
    assert p.side_match(before,same) and not p.side_changed(before,same)
    unchanged_frame=bytes(frame)
    text('PARS',2)
    assert not p.side_changed(before,p.side_panel(frame,key))
    wrong_frame=bytes(frame)
    text('PALS',2,False)
    after=p.side_panel(frame,key)
    assert p.side_changed(before,after) and not p.side_match(before,after)
    success_frame=bytes(frame)
    line(242,119,22,(0,0,0))
    line(242,135,22,(0,0,0))
    assert not p.side_panel(frame,key)
    assert p.side_changed(before,p.side_panel(frame,key,after=True))
    line(291,119,22,(0,0,0))
    assert not p.side_panel(frame,key,after=True)
    bad_sale=bytearray(first_frame)
    for yy in (119,135):
        i=4*(yy*p.W+242)
        bad_sale[i:i+88]=bytes((0,0,220,255))*22
    def dispatch(timeline,success,stop_at=None,initial=first_frame):
        clk=Clock()
        sent=[]
        step=SimpleNamespace(side=before,anchor=key,pos=key,object_kind='menu',
                             upgrade=None,button='left',effect=None,preview=False,side_reader=None)
        step.arm_side=lambda f:p.side_title(p.side_panel(f,key))
        step.inspect=lambda f,v:(1.,1.,'')
        step.eligible=lambda f,v:True
        t=SimpleNamespace(local=lambda:key,check=lambda:None,click=lambda *a:sent.append(clk.t))
        def grab():
            if not sent:
                return initial
            return timeline(clk.t-sent[0])
        with check_regressions.substitute(w,clock=lambda:clk.t,
                down=lambda k: k==w.END and stop_at is not None and clk.t>=stop_at):
            if success:
                w.act(t,grab,clk,lambda *a:None,step,19,.72,True,True)
            else:
                must_fail(w.Stopped if stop_at else RuntimeError if initial!=first_frame else w.Stalled,
                          lambda:w.act(t,grab,clk,lambda *a:None,step,19,.72,True,True))
        assert len(sent)==(1 if initial==first_frame else 0)
    dispatch(lambda t:unchanged_frame if t<3.12 else success_frame,True)
    dispatch(lambda t:unchanged_frame,False)
    dispatch(lambda t:wrong_frame,False)
    dispatch(lambda t:bytes(len(frame)),False)
    dispatch(lambda t:unchanged_frame,False,.16)
    dispatch(lambda t:success_frame,False,initial=bytes(bad_sale))
    for actual,should_confirm in ((first_frame,True),(wrong_frame,False),(bytes(len(frame)),False)):
        timer=Clock()
        sent=[]
        first=SimpleNamespace(side=None,pos=(160,66),watch=(160,66),anchor=(160,66),
                              object_kind=None,upgrade=None,preview=False,button='left',effect=None)
        first.inspect=lambda *a:(1.,1.,'')
        first.eligible=lambda *a:True
        following=SimpleNamespace(side=before,anchor=key,object_kind='menu',upgrade=None,
                                  eligible=lambda *a:True)
        following.arm_side=lambda f,opening=False:p.side_title(sample) if (sample:=p.side_panel(f,key)) and p.side_match(before,sample) else None
        target=SimpleNamespace(local=lambda:first.pos,check=lambda:None,click=lambda *a:sent.append(True))
        def grab():
            return actual if sent else bytes(len(frame))
        with check_regressions.substitute(w,clock=lambda:timer.t,down=lambda k:False):
            if should_confirm:
                w.act(target,grab,timer,lambda *a:None,first,19,.72,True,True,following)
            else:
                must_fail(w.Stalled,lambda:w.act(target,grab,timer,lambda *a:None,first,19,.72,True,True,following))
        assert sent==[True]
    print('Step 19 handoff: same unit panel opens before upgrade; wrong/hidden panels fail despite generic match')
    print('Right-side upgrades: split title, stats/hover ignored, same unit +1, wrong unit and unsafe controls OK')


def test_green_body():
    m=w.placement
    mask=[3*(32*y+x) for y in range(9) for x in (14,16,17)]
    floor=bytes(32*18*3)
    img=bytearray(floor)
    for j in mask:
        img[j:j+3]=bytes((20,190,14))
    probe=SimpleNamespace(mask=mask,floor=floor)
    assert m.Preview.strong_preview(probe,img)
    assert not m.Preview.strong_preview(probe,img[:6*96]+floor[6*96:])
    assert not m.Preview.strong_preview(probe,bytes((10,190,10))*576)
    probe.floor=img
    assert not m.Preview.strong_preview(probe,img)


def test_missing_placement():
    steps=[SimpleNamespace(anchor=pt,button='left',pos=pt,watch=pt,effect=None)
           for pt in [(100,155),(88,82),(122,155),(114,75),(145,155),
                      (160,75),(114,68),(105,58),(160,69),(151,58)]]
    world=w.placement.Map.__new__(w.placement.Map)
    world.profile=SimpleNamespace(steps=steps)
    world.fixed_view=False
    world.masks={1,3,5}
    world.placed={1:steps[1].anchor}
    world.parking={3:0}
    world.reason='фон у точки изменился'
    with check_regressions.substitute(p,fixed_control=lambda s,card:card or None):
        report=lambda *args:None
        assert not w.missed_point(world,3,p.TIMEOUT-4,False,report)
        assert not w.missed_point(world,3,p.TIMEOUT-7,True,report)
        assert w.missed_point(world,3,p.TIMEOUT-7,False,report)=={3,6,7}
        assert not world.parking and set(world.placed)=={1}



def test_reconcile():
    from check_regressions import substitute
    m=w.placement
    effect=object.__new__(m.Preview)
    effect.mask=tuple(range(0,60,3))
    effect.pre_cash=1500
    effect.occupied=lambda frame:False
    effect.pressed=None
    effect.floor=bytes(1728)
    effect.after=bytes(1728)
    step=SimpleNamespace(preview=True,effect=effect,anchor=(110,72),pos=(110,72),
                         spend=700,scene_min=.53,context=lambda f:.8)
    target=SimpleNamespace(check=lambda:None,local=lambda:step.pos)
    remembered=[]
    world=SimpleNamespace(unlimited=True,profile=SimpleNamespace(steps=[step,step,step]),
                          masks={0,2},remember=lambda i,s:remembered.append(i))
    def run():
        return w.reconcile_placement(world,0,step,target,lambda:bytes(4*p.W*p.H),
                                     Clock(),lambda *args:None)
    with substitute(w,down=lambda k:False,balance=lambda grab:None), \
         substitute(p,fixed_control=lambda s,c:True):
        assert run() and not remembered
        with substitute(m,placement_label=lambda f:True):
            assert not run()
        world.unlimited=False
        assert not run()
        with substitute(w,balance=lambda grab:800):
            assert run() and remembered==[0]
    print('Placement reconciliation: exact debit, unresolved purchase, active preview and timeout mode OK')


def test_rejected_placement():
    from check_regressions import substitute
    clock=Clock()
    hud=object.__new__(p.HUD)
    hud.kind='card'
    hud.state=lambda frame:'after'
    effect=SimpleNamespace(state=lambda frame:'before',pre_cash=1500)
    step=SimpleNamespace(preview=True,pos=(100,100),effect=effect,context=lambda f:1.,scene_min=.5)
    moved=SimpleNamespace(pos=(116,100))
    world=SimpleNamespace(unlimited=True,parking={6:1},follow=lambda i:SimpleNamespace(effect=hud),
                          nearby=lambda i,s:moved)
    target=SimpleNamespace(check=lambda:None,local=lambda:target.pos,aim=lambda pos:setattr(target,'pos',pos))
    def probe():
        target.pos=step.pos
        return w.retry_placement(world,6,step,target,lambda:b'',clock,lambda *a:None,50)
    with substitute(w,down=lambda k:False,clock=lambda:clock.t,native_base=lambda *a:set(),
                    balance=lambda grab:1500):
        assert probe() is moved
        with substitute(w,balance=lambda grab:800):
            assert not probe()
        with substitute(w,native_base=lambda *a:{(1,2)}):
            assert not probe()
        world.unlimited=False
        assert not probe()
    print('Rejected placement: same selected preview can move, new base or debit prevents retry')


def test_native_base():
    class Reader:
        target=SimpleNamespace(size=(2560,1440))
        def grab(self): pass
        def region(self,x,y,width,height):
            assert (x,y,width,height)==(839,477,160,48)
            raw=bytearray(4*width*height)
            for u in range(-48,49):
                for v in range(4):
                    if mode=='empty' or mode=='half' and u>0:
                        continue
                    row=24+v+(max(0,12-abs(u)//2) if mode!='line' else 0)
                    i=4*(row*width+u+80)
                    raw[i:i+3]=bytes([240])*3
            return raw
    for mode in ('empty','line','half','star'):
        assert bool(w.native_base(Reader().grab,(919,501)))==(mode=='star')
    print('Native marker: thin two-sided base, blank, half and stripe OK')


def test_renew_search():
    import placement as m
    world=object.__new__(m.Map)
    world.masks={4,6}
    world.unlimited=False
    world.placed={}
    world.parking={4:2}
    world.probes={4:{1}}
    world.parking_spots={}
    world.revealed_cards={}
    world.search_round={}
    world.retry_turns=True
    report=lambda *args:None
    assert not w.renewed_search(world,4,-1,report)
    world.unlimited=True
    assert not w.renewed_search(world,3,-1,report)
    assert not w.renewed_search(world,4,p.TIMEOUT,report)
    for n in range(30):
        world.scan_used=True
        assert w.renewed_search(world,4,0,report)
        assert world.search_round[4]==n+1 and not world.scan_used
        assert world.turns_left==w.CAMERA_LIMIT and world.probes[4]=={1}
    world.placed[4]=(87,71)
    assert w.renewed_search(world,6,0,report)
    assert world.placed[4]==(87,71) and world.turns_left==0
    print('Unlimited placement: 30 renewals, optional timeout and prior placement preserved')


def test_live_ground():
    from check_later_reveal import IDLE,WRONG
    from types import SimpleNamespace
    import placement as m
    import pilot as p
    world=object.__new__(m.Map)
    group=(3,5,7)
    world.shared=lambda index:(group,[1])
    world.profile=SimpleNamespace(steps=[None]*3+[SimpleNamespace(anchor=(110,72))])
    world.placed={1:(86,72)}
    world.offsets={1:(3,2)}
    card=object.__new__(p.HUD)
    card.kind='card'
    card.state=lambda frame:'after'
    world.follow=lambda j:SimpleNamespace(effect=card)
    ref=m.CameraReference(IDLE,(89,74),m.View(1,0,3,2),[])
    world.confirmed={}
    assert world.live_ground(3,IDLE) is None
    ref.origin=(89,74)
    ref.field=IDLE
    world.confirmed[group]=ref
    match,selected=world.live_ground(3,IDLE)
    assert selected is card and match[0]==(3,2) and m.cost(IDLE,match[2],3,2)==0
    assert world.live_ground(3,WRONG) is None
    local=bytearray(IDLE)
    for y in range(60,89):
        for x in range(114,134):
            i=4*(y*p.W+x)
            local[i:i+3]=bytes(3)
    assert ref.stationary(local) and world.live_ground(3,local) is None
    card.state=lambda frame:'unknown'
    assert world.live_ground(3,IDLE) is None
    print('Live ground: same pose, changed site, wrong map and missing card OK')

if __name__=='__main__':
    test_reconcile()
    test_rejected_placement()
    test_native_base()
    test_renew_search()
    test_live_ground()
    test_map_numeral()
    test_dim_first_placement()
    test_scan_between_samples()
    test_ground_atlas()
    test_side_panel()
    test_green_body()
    test_missing_placement()
    base=Path(__file__).resolve().parent
    out=base/'scratch'
    one=check_recording(out)
    test_smart(profile)
    test_smart(one)
    test_delivery(profile)
    test_cursor(profile)
    test_stop_boundary(profile)
    test_late_menu()
    test_policy()
    test_night_route()
    test_camera_selection()
    test_recorded_views(out)
    check_regressions.run()
    test_menu()
    test_pause()
    test_menu_hover()
    test_menu_resume()
    test_input()
    test_camera()
    test_hud()
    test_result_cycle()
    test_landmark_steering()
    test_spawn_probe()
    test_tinted_view()
    test_repeat_drag()
    test_camera_drag()
    test_camera_sweep()
    test_camera_keys()
    test_upgrade_panel()
    test_floor_votes()
    test_zoom()
    rand=random.Random(437)
    for profile in (profile,one):
        for n in range(10):
            a=Arena([rand.uniform(.1,2.7) for _ in range(4)])
            result=a.run()
            assert len(a.actions)==4
        print('10 automated runs; last click times:',[round(t,2) for t in a.actions])
    a=Arena([50]*4)
    must_fail(TimeoutError,a.run)
    assert not a.actions
    a=Arena([0]*4)
    a.force_stop=True
    must_fail(w.Stopped,a.run)
    a.force_stop=False
    a.focus=False
    must_fail(RuntimeError,a.run)
    a.focus=True
    a.size=(900,600)
    must_fail(RuntimeError,a.run)
    assert not a.actions
    a=Arena([.5]*4)
    # Keep the transition at the last button, remove the victory banner.
    final=bytearray(a.frames[4,True])
    final[:p.W*70*4]=a.frames[2,True][:p.W*70*4]
    a.frames[4,True]=bytes(final)
    must_fail(RuntimeError,a.run)
    assert len(a.actions)==4
    g=p.Gate(profile)
    positive=sim.frame(0,True)
    blocked=sim.frame(0,False)
    assert not g.check(2,positive)[0]
    assert not g.check(2.04,blocked)[0]
    assert not g.check(2.08,positive)[0]
    assert g.check(2.1,positive)[0]
    times=[]
    for _ in range(1500):
        t0=time.perf_counter_ns()
        profile.steps[0].compare(positive)
        times.append((time.perf_counter_ns()-t0)/1e6)
    print('comparison p50 p95 ms',sorted(times)[750],sorted(times)[1425])
    print('OK: 20x4 actions, 0 early, focus, stop, timeout, size, end mismatch, streak, recording, JSON')
