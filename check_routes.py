"""Run without a game. Optional argument points at local BGRA screen fixtures."""
from pathlib import Path
import sys
import director as d
import winpilot as w
import autonomous as a
from check_regressions import substitute
from types import SimpleNamespace

def roads():
    for top in (102,84):
        f=bytearray(bytes([29,39,51,0])*(320*180))
        for j,(t,b) in enumerate([(52,65),(top,top+9)]):
            for y in range(t,b):
                for x in range(45,268-j*80):
                    k=(y*320+x)*4
                    f[k:k+3]=bytes([50,70,169])
        r=d.lanes(f)
        for field in (r,{(320-x,y) for x,y in r}):
            zones=d.defense_zones(field)
            assert len(zones)==2 and len(d.route_ends(field))==4
            units=[]
            for _ in range(2 if top==102 else 1):
                units.append(d.strongholds(field,units)[0][1])
            assert all(any(sum(d.distance(q,x)<=23 for x in z)>=5 for q in units) for z in zones)
    cross={(x,y) for x in range(35,282,3) for y in range(50,121,3)
           if abs(abs(x-158)*.27-abs(y-85))<4}
    assert len(d.route_ends(cross))==4 and len(d.defense_zones(cross))==4
    units=[]
    for _ in range(4):units.append(d.strongholds(cross,units)[0][1])
    assert all(any(sum(d.distance(q,x)<=23 for x in z)>=5 for q in units) for z in d.defense_zones(cross))

def folded_route(frame):
    road=d.lanes(frame)
    zones=d.defense_zones(road)
    assert len(zones)==2
    # Deliberately replay the same crowded sector. Verify actual candidate
    # order, including the override for a familiar recorded location.
    recorded=next(q for _,q in d.strongholds(road,[]) if d.in_range(q,road))
    game=SimpleNamespace(layout=road,prices={},units={},unverified={},shift=(0,0),exact=True,
                         steps=[SimpleNamespace(anchor=recorded)],variant=0,
                         grab=lambda:frame,report=lambda *args:None)
    for i in range(4):
        positions=d.Match.sector(game,0,frame)
        assert positions and d.in_range(positions[0],road)
        game.units[i]=positions[0]
        if i%2:assert d.zone_load(road,list(game.units.values()))[0]==[i//2+1]*2
    print('Folded road, recorded sector:',list(game.units.values()))

def outcomes():
    target=SimpleNamespace(kind='roblox',size=(1920,1080))
    reader=SimpleNamespace(close=lambda:None)
    for result in ('win','loss'):
        frames=iter([('loss' if result=='win' else 'win',None),(result,None),(result,None),(result,None)])
        def run(game):
            game.monitor()
            game.monitor()
            raise AssertionError('no outcome')
        with substitute(w,Capture=lambda *a:reader,read_result=lambda *a:next(frames),
                guard=lambda *a:None,clock=lambda:next(ticks)),substitute(a.Game,run=run):
            ticks=iter(range(100))
            text=a.play(target,SimpleNamespace(grab=lambda:None),SimpleNamespace(wait=lambda t:None),
                        lambda *args:None,80,True,True)
            assert ('Победа' if result=='win' else 'Поражение') in text

def screenshots(folder):
    for n,kind in [('win-dialog30','win'),('padded17','loss')]:
        f=(folder/(n+'.bgra')).read_bytes()
        assert w.replay_dialog(f,(2560,1440))[0]==kind
        # Before the first vote both button frames can be dim.
        dim=bytearray(f)
        for y in range(565,630):
            for x in range(655,820):
                i=4*(1280*y+x)
                if dim[i+2]>155:dim[i+2]=130
        result=w.replay_dialog(dim,(2560,1440),partial=True)
        assert result[0]==kind and result[1] and abs(result[1][0]-1088)<6
        half=len(f)//2
        hidden=f[:half]+bytes(half)
        assert not w.replay_dialog(hidden,(2560,1440))
        assert w.replay_dialog(hidden,(2560,1440),partial=True)==(kind,None)
        for offset in (-73,40):
            moved=bytearray(f)
            moved[480*5120:]=bytes(240*5120)
            moved[(570+offset)*5120:(630+offset)*5120]=f[570*5120:630*5120]
            key,button=w.replay_dialog(moved,(2560,1440),partial=True)
            assert key==kind and button and abs(button[0]-1088)<6
            for y in range(570+offset,630+offset):
                k=4*(1280*y+470)
                moved[k:k+600]=bytes(600)
            assert w.replay_dialog(moved,(2560,1440),partial=True)==(kind,None)
        for scale in (.68,.8,.9,1,1.13):
            frame=bytearray(len(f))
            for y in range(720):
                row=round((y-360)/scale+360)
                if not 0<=row<720:continue
                for x in range(390,890):
                    i=4*(row*1280+round((x-640)/scale+640))
                    j=4*(y*1280+x)
                    frame[j:j+4]=f[i:i+4]
            outcome,button=w.replay_dialog(frame,(1920,1080),partial=True)
            assert outcome==kind and button
    for i in range(11,31):
        f=(folder/f'shot12{i}.bgra').read_bytes()
        assert not w.replay_dialog(f,(2560,1440),320,partial=True)

if __name__=='__main__':
    roads()
    outcomes()
    if len(sys.argv)>1:screenshots(Path(sys.argv[1]))
    for path in sys.argv[2:]:folded_route(Path(path).read_bytes())
    match=SimpleNamespace(rejected={})
    blank=bytes(320*180*4)
    bad=bytearray(blank)
    for y in range(74,81):
        k=4*(320*y+200)
        bad[k:k+3]=bytes([2,10,170])
    with substitute(w,clock=lambda:1):
        d.Match.reject_preview(match,(200,80),blank,bad)
    with substitute(w,clock=lambda:6):
        assert d.Match.blocked_site(match,(204,81)) and not d.Match.blocked_site(match,(155,85))
    with substitute(w,clock=lambda:16):
        assert not d.Match.blocked_site(match,(200,80))
    print('OK: unequal, mirrored, shared and branching roads, autonomous win/loss')
