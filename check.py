"""Headless end-to-end checks; no desktop capture, key polling or real input."""
import json
import time
import random
from pathlib import Path
import pilot as p
import winpilot as w
import practice as sim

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
    a.frames[4,True]=a.frames[2,True]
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
