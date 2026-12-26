"""Offline strategy tests. No system input, real game or user profile required."""
import director as d
import cardhud
import winpilot as w
from types import SimpleNamespace
from check_regressions import substitute

def board():
    raw=bytearray(bytes([29,39,51,0])*(320*180))
    for y in range(60,112):
        for x in range(42,270):
            if y<73 or x<56 or (y>98 and x<190):
                k=4*(320*y+x)
                raw[k:k+3]=bytes([76,76,76])
    return bytes(raw)

class Scene:
    angle=0
    size=(1920,1080)
    def __init__(self):
        self.open=board()
        self.closed=bytes(320*180*4)
        self.target=self
    def grab(self):
        return self.open if self.angle==2 else self.closed
    def turn(self,target,halt,pos,value):
        self.angle+=1 if value>0 else -1
    def region(self,x,y,width,height):
        return bytes(4*width*height)
    def check(self):pass
    def wait(self,t):pass
    def is_set(self):return False

def run():
    for label in ('123','456','789','2450','3750','9800','12500','875','60','9'):
        pts=set()
        for i,ch in enumerate('$'+label):
            pts.update((x+i*20,y) for x,y in cardhud.night._legacy_glyph(cardhud.night.DIGITS[ch][0]))
        assert cardhud.decode(pts,150)==int(label)
    scene=Scene()
    assert cardhud.read(scene,(138,160)) is None
    assert d.survey(scene.closed)[1]
    _,blocked,road=d.survey(scene.open)
    assert not blocked and len(road)>40
    assert len(d.route_ends(road))==2
    colored=scene.open.replace(bytes([76,76,76,0]),bytes([32,100,170,0]))
    assert len(d.lanes(colored))>40
    a=d.strongholds(road,[])[0][1]
    b=d.strongholds(road,[a])[0][1]
    assert d.distance(a,b)>=15
    assert all(5<=min(d.distance(r,q) for r in road)<=26 for q in (a,b))
    profile=SimpleNamespace(steps=[SimpleNamespace(anchor=(120,160)),SimpleNamespace(spend=173)])
    plan=[d.Goal('buy',1,None)]
    e=d.Match(profile,plan,scene,scene.grab,scene,lambda *a:None,.72,80,False,True,None)
    e.board=lambda f:True
    with substitute(w,turn_camera=scene.turn,stop_key=lambda:False):
        assert not e.scout(scene.closed) and scene.angle==0
        e.turn=True
        assert e.scout(scene.closed) and scene.angle==2
        e.next_price.clear()
        seq=iter([801,802,2450,2450])
        with substitute(cardhud,read=lambda *a:next(seq)):
            e.price_check(1)
            assert e.prices[1]==173
            e.next_price.clear()
            e.price_check(1)
            assert e.prices[1]==2450 and e.choose(2449) is None and e.choose(2450)==plan[0]
    # Alternative upgrade after unavailable preferred unit, no reserve theft.
    e.preferred=[1]
    e.units={1:(60,75),2:(77,75)}
    visited=[]
    e.close=lambda:True
    def boost(i):
        visited.append(i)
        return i==2
    e.extra_upgrade=boost
    assert not e.extras(50000)
    e.queue=[]
    assert not e.extras(100)
    assert e.extras(50000)
    e.next_extra=0
    assert e.extras(50000)
    assert visited==[1,2] and e.extra_count==1
    # A motionless arrow key must trigger an actual mouse fallback.
    scene.angle=0
    scene.local=lambda:(960,464)
    actions=[]
    def adjust(target,halt,pos,dx=0,dy=0,wheel=0):
        actions.append((dx,dy,wheel))
        if dx:scene.angle+=1 if dx>0 else -1
    with substitute(w,Capture=Scene,turn_camera=lambda *a:None,adjust_view=adjust,
                    stop_key=lambda:False,aim_at=lambda *a:None):
        assert e.scout(scene.closed) and scene.angle==2
        assert any(z<0 for x,y,z in actions) and any(y for x,y,z in actions) and any(x for x,y,z in actions)
    print('OK: blocked view, camera opt-out, return to best angle, road coverage, stable and conflicting prices')

if __name__=='__main__':run()
