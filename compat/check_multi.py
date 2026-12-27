"""Run with the bundled interpreter. All game windows and input are simulated."""
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace
import winpilot as w
import multi as m
import autonomous as a
import endless as e
import cardhud
from check_regressions import substitute
from check_autonomous import Arena

class Timer:
    def __init__(self):
        self.now=0
        self.stop=False
    def wait(self,t):self.now+=t
    def is_set(self):return self.stop

class Client(Arena):
    def __init__(self,n,desktop):
        super().__init__()
        self.desktop=desktop
        self.hwnd=n
        self.pid=SimpleNamespace(value=n+10)
        self.rect=(0,0,*self.size)
        self.results=None
        self.closed=0
        self.checked=70
        self.active=False
        self.formation=0
    def check(self):assert self.desktop[0]==self.hwnd
    def click(self,step,halt):
        self.check()
        if hasattr(step,'anchor'):return super().click(step,halt)
        assert self.results and self.results[1]==step.pos
        self.clicked.append('YES')
    def close(self):self.closed+=1

class Capture:
    def __new__(cls,target,*args):return target

def main():
    timer=Timer()
    fg=[1]
    clients={n:Client(n,fg) for n in (1,2)}
    jobs=[m.Job(m.Window(n,n+10,clients[n].rect),route,n) for n,route in ((1,(1,4)),(2,e.MODE))]
    events=[]
    order=[]
    def switch(item,owner,halt,title_click):
        assert fg[0]==owner
        w.check_stop(halt)
        fg[0]=item.hwnd
        order.append(item.hwnd)
    def report(*args):events.append(args)
    opts=(80,False,True,True,True)
    with tempfile.TemporaryDirectory() as folder,substitute(e,STATE=Path(folder)/'vote.txt'),substitute(
        w,clock=lambda:timer.now,stop_key=lambda:False,Target=lambda _:clients[fg[0]],
        Capture=Capture,read_result=lambda cap,size:cap.results,
        aim_at=lambda t,q,*args:t.aim(q),balance=lambda grab:grab.__self__.cash),substitute(
        cardhud,read=lambda c,q:c.cards.get(q[0])),substitute(a,discover=lambda c,guard:dict(c.cards)):
        sessions=[m.Session(j,timer,report,*opts) for j in jobs]
        for s in sessions:
            fg[0]=s.job.number
            s.bind()
        one,two=sessions
        assert one.game.route==(1,4) and two.game.route==e.MODE
        assert one.game.units is not two.game.units and one.game.receipt is two.game.receipt is None
        e.advance('Naughty',two.vote_file)
        assert e.next_vote(two.vote_file)=='Nice' and e.next_vote(one.vote_file)=='Naughty'
        for s in sessions:
            # Exercise real price selection, candidate planner, guarded
            # clicks, spending and reconciliation on two independent boards.
            s.game.surveyed=True
            s.game.layout=a.d.lanes(s.cap.grab())
            s.game.speed_done=True
        for s in sessions:
            fg[0]=s.job.number
            s.bind()
            s.tick()
            assert s.game.units and len(s.cap.clicked)==2,(s.cap.clicked,events[-6:])
            if s==one:assert not two.game.units and not two.cap.clicked
        old=one.game
        one.cap.results=('loss',None)
        fg[0]=1
        one.bind()
        one.tick()
        assert one.outcome=='loss' and two.outcome is None
        one.tick()
        assert 'YES' not in one.cap.clicked
        one.cap.results=('loss',(600,550))
        with substitute(w,read_result=lambda *args:next(reads)):
            reads=iter([one.cap.results,one.cap.results,('win',(600,550))])
            one.tick()
        assert 'YES' not in one.cap.clicked
        one.tick()
        one.tick()
        assert one.cap.clicked.count('YES')==1
        one.cap.results=None
        one.tick()
        one.tick()
        assert one.game is not old and not one.game.units and two.game.units and one.game.route==(1,4)
        assert one.totals['loss']==1 and two.totals['loss']==0
        fg[0]=2
        two.cap.results=('win',(550,555))
        two.repeat.clear()
        two.bind()
        two.tick()
        assert two.done and 'YES' not in two.cap.clicked
        assert one.cap.formation==1 and two.cap.formation==0
        print('OK: independent 1.4 / Endless purchases, votes, loss, stable YES, new round, win')
        if len(sys.argv)>1:
            from check_mapmenu import fake
            screens=[fake(1,4,stage) for stage in range(3)]
            thumbs=[b''.join(f[i:i+4] for y in range(0,720,4) for x in range(0,1280,4)
                             for i in [4*(1280*y+x)]) for f in screens]
            vote=Path(sys.argv[1]).read_bytes()
            two.cap.results=None
            two.done=False
            one.reset()
            two.reset()
            sent=[]
            for stage in range(3):
                timer.wait(2)
                for session in (one,two):
                    fg[0]=session.job.number
                    session.bind()
                    g=session.game
                    g.grab=lambda:thumbs[stage] if fg[0]==1 else vote
                    g.reader=SimpleNamespace(grab=lambda:screens[stage])
                    g.press=lambda act:sent.append((fg[0],act.pos))
                    session.tick()
            assert [n for n,_ in sent]==[1,2,1,1],(sent,events[-5:])
            assert sent[1][1][0]>960 and two.game.voted=='Nice'
            assert [pos for n,pos in sent if n==1]==[(894,388),(1389,492),(1389,741)],sent
            print('OK: interleaved map 1.4 selection and exactly one Endless vote')
        for s in sessions:s.close()
        with substitute(m,validate=lambda item:None,focus=switch):
            def tick(s):
                s.target.check()
                if len(order)==6:timer.stop=True
                assert len(order)<=6
            with substitute(m.Session,tick=tick):
                try:m.run(jobs,2,timer,report,opts)
                except w.Stopped:pass
                else:raise AssertionError('End not delivered')
                assert order==[1,2]*3 and all(t.closed==4 for t in clients.values())
                try:m.run(jobs[:1]*2,2,timer,report,opts)
                except ValueError:pass
                else:raise AssertionError('duplicate window')
        print('OK: round robin, End, duplicate HWND rejection and buffer cleanup')
        timer.stop=False
        fg[0]=1
        item=jobs[1].window
        def fail(*a):raise AssertionError('unexpected input')
        with substitute(w,down=lambda k:False,foreground=lambda:fg[0],absolute_move=fail,mouse_event=fail),substitute(
                m,identify=lambda h:item,activate=lambda h:False,caption=lambda *a:False):
            for owner in (1,99):
                try:m.focus(item,owner,timer,True)
                except w.FocusLost:pass
                else:raise AssertionError('focus not enforced')
            for bad in (None,item._replace(pid=500),item._replace(rect=(1,1,640,480))):
                with substitute(m,identify=lambda h:bad):
                    try:m.focus(item,1,timer,True)
                    except RuntimeError as err:assert 'Обнови' in str(err)
                    else:raise AssertionError('reused HWND or moved client')
            with substitute(m,activate=lambda h:fg.__setitem__(0,h)):
                m.focus(item,1,timer,False)
            assert fg[0]==2
        # Caption fallback only for HTCAPTION under the stationary cursor.
        fg[0]=1
        moves=[]
        clicks=[]
        def mouse(flag):
            clicks.append(flag)
            if flag==4:fg[0]=2
        with substitute(w,down=lambda k:False,foreground=lambda:fg[0],absolute_move=lambda *p:moves.append(p),
                cursor=lambda:moves[-1],mouse_event=mouse),substitute(m,identify=lambda h:item,
                activate=lambda hwnd:False,caption=lambda *a:True):
            m.focus(item,1,timer,True)
            assert clicks==[2,4] and moves[0][1]<item.rect[1]
            fg[0]=1
            with substitute(m,caption=lambda *a:next(checks)):
                checks=iter([True,False])
                try:m.focus(item,1,timer,True)
                except w.FocusLost:pass
                else:raise AssertionError('stale caption')
                assert clicks==[2,4]
        print('OK: denied focus, hidden caption, PID mismatch, changed geometry and foreign focus aborted')
def hud(file,source,amount):
    data=Path(file).read_bytes()
    sx,sy=source
    assert len(data)==4*sx*sy
    class Scaled:
        def grab(self):raise AssertionError('unexpected full-screen capture')
        def region(self,x,y,width,height):
            assert width<=320 and height<=180
            mx,my=sx/self.size[0],sy/self.size[1]
            return b''.join(data[k:k+4] for yy in range(y,y+height)
                for j in [int((yy+.5)*my)*sx] for xx in range(x,x+width)
                for k in [4*(j+int((xx+.5)*mx))])
    cap=Scaled()
    cap.target=cap
    for size in (source,(1280,720),(1120,630),(960,540)):
        cap.size=size
        assert w.balance(cap.grab)==amount,(size,amount)
        prices=a.discover(cap)
        if source[0]==2560:assert prices.get(137)==1200 and set(prices.values())<={13000,1200,10000,12000}
        else:assert set(prices.values())<={1000,1200,2000}
    print('OK: scaled HUD and balance',amount)

if __name__=='__main__':
    main()
    if len(sys.argv)>4:
        hud(sys.argv[2],(2060,1159),1179)
        hud(sys.argv[3],(2560,1440),2000)
        hud(sys.argv[4],(1280,720),1179)
