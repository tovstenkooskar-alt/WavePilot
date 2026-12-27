"""Profile-free simulation including prolonged denial, false HUD and End."""
import autonomous as a
from check_strategy import board
from check_regressions import substitute
import winpilot as w
import pilot as p
import cardhud
import placement as m

class Arena:
    kind='roblox'
    size=(1920,1080)
    def __init__(self):
        self.target=self
        self.t=0
        self.cash=1500
        self.cursor=(20,20)
        self.active=False
        self.checked=0
        self.clicked=[]
        self.halt=False
        self.cards={103:550,134:1150,159:2500,190:650}
    def check(self):pass
    def is_set(self):return self.halt
    def wait(self,t):
        self.t+=t
        assert self.t<100
    def aim(self,pos):
        self.cursor=pos
        if self.active:self.checked+=1
    def local(self):return self.cursor
    def click(self,step,halt):
        x,y=step.anchor
        self.clicked.append((x,y))
        if y>=150:
            assert x==134
            self.active=True
        else:
            assert self.checked>60 and self.active
            self.cash-=1150
            self.active=False
    def grab(self):
        f=bytearray(board())
        for x in self.cards:
            for u in range(x-5,x+6):
                k=4*(174*320+u)
                f[k:k+3]=bytes([0,245,0])
        x,y=p.point(self.cursor,self.size)
        if self.active and y<130:
            for v in range(y-6,y+1):
                for u in range(x-2,x+3):
                    k=4*(320*v+u)
                    f[k:k+3]=bytes([0,210,0]) if self.checked>60 else bytes([0,0,200])
        return f

def run():
    assert a.consensus({110:350,138:800},{110:355,139:800})=={138:800}
    assert a.pick({110:350},300,[],set()) is None
    t=Arena()
    log=[]
    game=a.Game(t,t,t,lambda k,msg:log.append(msg),80,False,True,None)
    with substitute(w,clock=lambda:t.t,balance=lambda grab:t.cash,stop_key=lambda:False),substitute(
            a,discover=lambda c,guard:dict(t.cards)),substitute(cardhud,read=lambda c,q:t.cards.get(q[0])):
        assert not game.steps
        for n in range(16):
            game.cycle()
            if game.units:break
        assert game.units and t.checked>60 and len(t.clicked)==2,(log,t.clicked)
        assert game.history==[134] and t.cash==350
        t.halt=True
        try:game.cycle()
        except w.Stopped:pass
        else:raise AssertionError('End ignored')
        print('Profile-free OK: four cards, budget, 60 denials, one confirmed purchase, End')
    t=Arena()
    game=a.Game(t,t,t,lambda *a:None,80,True,True,None)
    game.cards=dict(t.cards)
    game.next_scan=500
    calls=[]
    def scout(f):
        game.surveyed=True
        return True
    game.scout=scout
    with substitute(w,clock=lambda:t.t,balance=lambda grab:None,stop_key=lambda:False,
                    Capture=Arena,adjust_view=lambda *a,**kw:calls.append(kw)):
        game.cycle()
        assert game.surveyed
        game.next_scan=500
        for _ in range(5):game.cycle()
        assert len(calls)==1 and not game.surveyed and not t.clicked
        game.surveyed=True
        game.units[1]=(100,76)
        for _ in range(6):game.cycle()
        assert len(calls)==1 and not t.clicked
        print('OK: survey before balance, camera recovery only before deployment')
    t=Arena()
    game=a.Game(t,t,t,lambda *a:None,80,False,True,None)
    game.cards=dict(t.cards)
    game.next_scan=500
    game.surveyed=game.speed_done=True
    game.layout=a.d.lanes(t.grab())
    game.plan(134,t.grab())
    i=game.current
    game.units[0]=(90,70)
    game.stalled_since[134]=0
    game.pending=(i,t.grab())
    game.ring=True
    game.exit_gate,game.exit_direction=(70,60),(1,0)
    upgrades=[]
    game.extras=lambda cash,all_full:upgrades.append((cash,all_full))
    with substitute(w,clock=lambda:t.t,balance=lambda grab:t.cash,stop_key=lambda:False):
        t.t=16
        assert not game.redirect(i,134,t.grab()) and game.wide
        t.t=61
        game.receipt=(1,)
        assert not game.redirect(i,134,t.grab()) and game.pending
        game.receipt=None
        game.card_control=lambda card:type('Control',(),{'state':lambda self,f:'unknown'})()
        game.cycle()
        assert not game.pending and game.current is None
        game.cycle()
        assert upgrades==[(1500,True)] and not t.clicked
        print('OK: timed expansion, unresolved debit guard and upgrade diversion')
if __name__=='__main__':run()
