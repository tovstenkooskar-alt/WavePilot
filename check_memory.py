"""Offline checks for recorded unit identity and adaptive placement."""
import sys
from pathlib import Path
from check_autonomous import Arena
from check_regressions import substitute
import director as d
import pilot as p
import winpilot as w
import unitmemory as u
import cardhud
import battlehud

class MatchEnd(Exception):pass

class Scene(Arena):
    def grab(self):
        frame=super().grab()
        for x in self.cards:draw(frame,x,x)
        return frame

def draw(frame,x,num):
    for y in range(156,167):
        for dx in range(-6,7):
            k=4*(y*320+x+dx)
            frame[k:k+3]=bytes(((dx*71+num)%255,(y*53+num*4)%255,(dx*39+num*5)%255))

def test(changed):
    scene=Scene()
    scene.checked=61
    scene.cards[103]=1150
    recorded=scene.grab()
    draw(recorded,103,134)
    draw(recorded,134,103)
    card=p.teach(.2,'left',(103,161),(320,180),[(.15,recorded)])
    u.remember(card,recorded,103)
    q=d.strongholds(d.lanes(recorded),[])[3][1]
    spot=p.teach(.7,'left',q,(320,180),[(.64,recorded)])
    spot['spend']=3200
    spot['map_view']=p.pack(bytes([240])*p.MAP_COLS*p.MAP_ROWS*3 if changed else p.map_view(recorded))
    source=p.Profile(dict(name='Test',target='roblox',version=2,size=[320,180],steps=[card,spot]))
    profile=u.rescale(source,scene.size)
    assert source.steps[0].pos==(103,161) and profile.steps[0].pos!=source.steps[0].pos
    assert u.identify(profile.steps[0],scene.grab(),scene.cards)==134
    bad=scene.grab()
    draw(bad,134,103)
    assert u.identify(profile.steps[0],bad,scene.cards) is None
    draw(bad,103,134)
    draw(bad,134,134)
    assert u.identify(profile.steps[0],bad,scene.cards) is None
    plan=d.compile_plan(profile)
    assert len(plan)==1 and plan[0].index==1
    log=[]
    def monitor():
        if engine.units:raise MatchEnd()
    engine=d.Match(profile,plan,scene,scene.grab,scene,lambda k,msg:log.append(msg),
                   .72,80,not changed,True,monitor)
    with substitute(w,Capture=Scene,clock=lambda:scene.t,balance=lambda grab:scene.cash,
                    stop_key=lambda:False),substitute(cardhud,read=lambda c,q:c.cards.get(q[0])),substitute(
                    battlehud,change=lambda game:None):
        try:engine.run()
        except MatchEnd:pass
    assert scene.clicked[0]==(134,161) and len(scene.clicked)==2
    assert scene.cash==350 and engine.prices[1]==1150 and source.steps[1].spend==3200
    if not changed:assert scene.clicked[1]==q
    else:assert any('Сцена изменилась' in msg for msg in log)
    assert d.in_range(scene.clicked[1],engine.layout)

if __name__=='__main__':
    test(False)
    test(True)
    print('OK: moved portrait, ambiguous and missing cards, equal prices, new price, position, scene, resize')
    for path in sys.argv[1:]:
        profile=p.read(Path(path))
        buys=[goal.index for goal in d.compile_plan(profile) if goal.kind=='buy']
        assert list(d.m.placements(profile))==buys
        print(len(buys),'placements')
