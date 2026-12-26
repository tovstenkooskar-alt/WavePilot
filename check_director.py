"""Offline director checks. No system input. Pass a compatible recording to simulate a match."""
import sys
from pathlib import Path
import director as d
import pilot as p
import winpilot as w

def patch(f,key,data):
    x,y=key
    for n in range(576):
        i=4*((y-9+n//32)*320+max(0,min(288,x-16))+n%32)
        f[i:i+3]=data[n*3:n*3+3]
    return f

def fake(f,x,y,bgr):
    k=4*(320*y+x)
    f[k:k+3]=bytes(bgr)

def panel(f,a):
    white=(255,255,255)
    green=(0,240,0)
    for x,c in [(242,green),(267,(230,180,0)),(291,(0,0,240))]:
        for y in (119,135):
            for i in range(21):
                fake(f,x+i,y,c)
    for x in range(248,308):
        fake(f,x,114,white)
    for x in range(305,312):
        fake(f,x,52,white)
        fake(f,x-55,127,green)
    for n in range(57*16):
        if a.side[0]>>n&1:
            fake(f,246+n%57,54+n//57,white)

class Game:
    cursor=(0,0)
    stage=0
    now=0
    card=None
    opened=False
    level=1
    money=90000
    rejected=False
    def __init__(self,q):
        self.size=q.size
        self.s=q.steps
        self.plan=d.compile_plan(q)
        self.count=0
        self.buys=[g.index for g in self.plan if g.kind=='buy']
        self.up=[g.index for g in self.plan if g.kind=='upgrade']
        self.selected=[]
        for i in self.up:
            self.s[i].side_reader=lambda *args,**kwargs:({(1,1),(2,2)},self.level)
    def aim(self,pos):self.cursor=pos
    def local(self):return self.cursor
    def is_set(self):return False
    def check(self):pass
    def wait(self,t):
        self.now+=t
        assert self.now<420,(self.stage,self.card,self.selected,self.level,self.cursor)
    def click(self,a,h):
        if self.stage<3:
            assert a.pos==self.s[self.stage].pos
            self.stage+=1
        elif a.anchor==(308,53):
            self.opened=False
        elif self.opened:
            assert p.side_zone(a.anchor)
            if self.rejected:self.level+=1
            self.rejected=True
        elif a.anchor[1]>=150:
            self.card=next(i for i in self.buys if self.s[i-1].pos==a.pos and i not in self.selected)
        elif self.card:
            assert a.anchor!=self.s[self.card].anchor
            self.selected.append(self.card)
            self.card=None
            self.money-=100
        else:
            self.opened=True
    def grab(self):
        f=bytearray(320*180*4)
        if self.stage<3:
            a=self.s[self.stage]
            for j in range(10):
                for i in range(18):
                    n=(j*18+i)*3
                    fake(f,(2*i+1)*320//36,j*18+9,a.bg[n:n+3])
            return patch(f,a.anchor,a.effect.before)
        # Textured non-road floor. A blank capture is deliberately rejected.
        for y in range(52,128,8):
            for x in range(20,301,8):fake(f,x,y,(35,40,65))
        key=p.point(self.cursor,self.size)
        for i in self.buys:
            a=self.s[i-1]
            patch(f,a.anchor,a.effect.before)
        for i in self.buys:
            a=self.s[i-1]
            if a.pos==self.cursor:patch(f,a.anchor,a.effect.before)
        if self.card:
            a=self.s[self.card-1]
            patch(f,a.anchor,a.effect.after)
            if key[1]<130 and key!=self.s[self.card].anchor:
                patch(f,key,self.s[self.card].effect.before)
        if self.opened:panel(f,self.s[self.up[min(len(self.up)-1,self.level-1)]])
        return f

class DifficultGame(Game):
    # No debit is visible for the unit that later needs upgrades. A delayed
    # server response arrives after the upgrade verification window.
    kind='roblox'
    interrupted=False
    hidden=False
    upgrade_count=0
    due=None
    def click(self,a,h):
        if self.opened and p.side_zone(a.anchor):
            self.upgrade_count+=1
            if self.upgrade_count==1:
                self.due=self.now+1.85
                self.rejected=True
                return
        old=self.card
        super().click(a,h)
        if old is not None and self.card is None:
            if old==next(g.parent for g in self.plan if g.kind=='upgrade'):
                self.money+=100
            if len(self.selected)==1:
                self.interrupted=True
    def grab(self):
        if self.interrupted:
            self.interrupted=False
            raise w.FocusLost()
        if self.due and self.now>=self.due:
            self.level+=1
            self.due=None
        f=super().grab()
        if self.stage==0 and self.cursor!=self.s[0].pos:
            self.hidden=True
            patch(f,self.s[0].anchor,bytes(1728))
        return f

def stress(path):
    from check_regressions import substitute
    q=p.read(Path(path))
    t=DifficultGame(q)
    if not t.up:return
    log=[]
    pauses=[]
    with substitute(w,clock=lambda:t.now,balance=lambda grab:t.money,stop_key=lambda:False,
                    wait_focus=lambda *args:pauses.append(1)):
        engine=d.Match(q,t.plan,t,t.grab,t,lambda k,v:log.append(v),.72,80,False,True,None)
        if engine.prices.get(t.buys[0]):assert engine.choose(0) is None
        engine.run()
        assert t.selected==t.buys
        assert all(d.distance(engine.units[j],t.s[j].anchor)<=30 for j in t.buys)
        assert t.hidden and pauses==[1]
        assert sorted(t.selected)==t.buys and len(engine.units)==len(t.buys),log
        assert t.upgrade_count==len(t.up) and t.level==len(t.up)+1,log
        assert any('по панели юнита' in v for v in log),log
        assert any('после задержки' in v for v in log),log
        t.is_set=lambda:True
        try:engine.frame()
        except w.Stopped:pass
        else:raise AssertionError('End ignored')
        t.is_set=lambda:False
        class Reader:
            def __init__(self,*args):pass
            def grab(self):return ('win',(10,10))
            def close(self):pass
        def finish(*args,**kwargs):kwargs['monitor']()
        with substitute(w,Capture=Reader,play=finish,replay_dialog=lambda image,size,**kw:image):
            assert w.play_loop(t,t.grab,t,lambda *a:None,q,.72,True,False,80,False,False).startswith('Победа')
        print('Stress OK: hover, focus loss, missing debit, late upgrade, End, no-repeat result')

def rejections(path):
    from check_regressions import substitute
    class Refused(Game):
        refused=0
        def click(self,a,h):
            if self.card is not None and a.anchor[1]<130 and self.refused<4:
                self.refused+=1
                return
            super().click(a,h)
    q=p.read(Path(path))
    t=Refused(q)
    with substitute(w,clock=lambda:t.now,balance=lambda grab:t.money,stop_key=lambda:False):
        engine=d.Match(q,t.plan,t,t.grab,t,lambda *a:None,.72,80,False,True,None)
        engine.run()
        assert t.refused==4 and t.selected==t.buys
        if t.up:
            t.opened=False
            engine.panel=None
            before=t.level
            with substitute(p,side_title=lambda panel:({(1,1),(2,2)},t.level)):
                assert engine.extra_upgrade(t.buys[0])
                assert t.level==before+1
        print('Retry OK: four denied placements, all units placed once')

def simulate(path):
    q=p.read(Path(path))
    t=Game(q)
    assert t.plan
    old=w.clock,w.balance,w.stop_key
    w.clock=lambda:t.now
    w.balance=lambda grab:t.money
    w.stop_key=lambda:False
    try:
        engine=d.Match(q,t.plan,t,t.grab,t,lambda *a:None,.72,80,False,True,None)
        if engine.prices.get(t.buys[0]):assert engine.choose(0) is None
        engine.run()
        assert t.selected==t.buys
        assert all(d.distance(engine.units[j],t.s[j].anchor)<=30 for j in t.buys)
        assert sorted(t.selected)==t.buys and len(engine.units)==len(t.buys)
        assert t.level==len(t.up)+1
        print('SIM OK',len(t.selected),'placements',t.level-1,'upgrades, rejected upgrade retried')
    finally:
        w.clock,w.balance,w.stop_key=old

if __name__=='__main__':
    blank=bytes(320*180*4)
    for rgb,expected in [((0,160,0),True),((0,0,200),False),((50,85,55),False)]:
        f=bytearray(blank)
        for x in range(95,105):
            for y in range(63,73):fake(f,x,y,rgb)
        assert d.silhouette(f,blank,(100,72))==expected
        assert not d.silhouette(f,f,(100,72))
    choices=d.sites((295,90),blank,[(295,90)])
    assert choices and all(13<=d.distance(q,(295,90))<=30 for q in choices)
    for variant in range(4):
        for origin in [(295,90),(190,105),(184,78),(126,88)]:
            candidates=d.sites(origin,blank,[],variant)
            assert candidates[0]==origin
            assert all(d.distance(q,origin)<=30 for q in candidates)
    road=bytearray(blank)
    for x in range(44,150):
        for y in range(54,67):fake(road,x,y,(100,100,100))
    assert d.sites((100,84),road,[])[0][1]<84
    assert not d.lanes(bytes([90,90,90,0])*(320*180))
    for path in sys.argv[1:]:
        simulate(path)
        stress(path)
        rejections(path)
    print('Director checks OK')


