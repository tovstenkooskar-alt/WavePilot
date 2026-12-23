"""Headless end-to-end checks; no desktop capture, key polling or real input."""
import json
import time
import random
import itertools
from types import SimpleNamespace
from pathlib import Path
import pilot as p
import winpilot as w
import practice as sim
import night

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
    raise AssertionError('Expected '+error.__name__)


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
    print('Cursor arrival, adjustable dwell, manual drift, F9 and button dispatch OK')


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


def check_recording(folder):
    a = Arena([1.0,1.3,1.0,1.4])
    w.clock = lambda:a.t.t
    seq = [1.1,2.9,4.2,6.]
    def down(k):
        if k==w.F9:
            return a.t.t>6.5
        if k==w.F8:
            return .95<a.t.t<.98
        return k==1 and any(x<=a.t.t<x+.05 for x in seq)
    def grab():
        i=sum(t+.06<a.t.t for t in seq)
        return a.frames[i,i<4 and a.t.t>=seq[i]-.18]
    a.local = lambda:profile.steps[sum(t+.08<a.t.t for t in seq)].pos
    w.down=down
    doc=w.record(a,grab,a.t,lambda *x:None,'Проверка')
    dst=p.save(folder,doc)
    result=p.read(dst)
    assert len(result.steps)==4
    assert result.matches_end(sim.frame(4,False))
    assert not result.matches_end(sim.frame(3,False))
    assert all(s.compare(sim.frame(i,True))[0]>.95 for i,s in enumerate(result.steps))
    assert all(s.compare(sim.frame(i,False))[0]<.3 for i,s in enumerate(result.steps))
    doc['steps'][0]['pos']=[-20,5]
    must_fail(ValueError,lambda:p.Profile(doc))
    dst.unlink()
    return result


profile=sim.example(Arena.size)
if __name__=='__main__':
    base=Path(__file__).resolve().parent
    out=base/'scratch'
    one=check_recording(out)
    test_smart(profile)
    test_delivery(profile)
    test_cursor(profile)
    test_policy()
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
