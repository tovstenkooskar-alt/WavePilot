"""Offline speed and level checks, without screen access or input."""
from types import SimpleNamespace
import battlehud as hud
import pilot as p
import winpilot as w
from check_regressions import substitute

def text(value,left,top):
    out=set()
    for ch in value:
        if ch==' ':
            left+=6
            continue
        shape=p.LEVEL_FONT[ch]
        out.update((left+x,top+y) for y,row in enumerate(shape) for x,t in enumerate(row) if t=='1')
        left+=len(shape[0])+2
    return out

def run():
    name=text('LVLVL',10,0)
    first=p.upgrade_title(name|text('(LVL 1)',10,10))
    second=p.upgrade_title(name|text('(LVL 2)',10,10))
    assert p.same_upgrade_title(first,second,1)
    assert not p.upgrade_title(text('(LVL 1)',10,10))
    assert not p.same_upgrade_title(first,first,1)
    assert not p.same_upgrade_title(first,p.upgrade_title(text('VLLV',10,0)|text('(LVL 2)',10,10)),1)
    f=bytes(320*180*4)
    for before,clicks in [('normal',1),('fast',0),(None,0)]:
        cap=SimpleNamespace(region=True)
        actions=[]
        game=SimpleNamespace(units={1:(60,75)},pending=None,speed_due=0,speed_done=False,
              frame=lambda *a:f,board=lambda frame:True,report=lambda *a:None,
              aim=lambda a:None,press=lambda a:actions.append(a),target=SimpleNamespace(size=(1920,1080)),
              grab=SimpleNamespace(__self__=cap))
        with substitute(hud,read_speed=lambda c:('fast' if actions else before,(68,857))):
            hud.change(game)
            hud.change(game)
            assert len(actions)==clicks
    import director as d
    for case in ('success','max','changed','insufficient','nochange'):
        clicks=[]
        game=SimpleNamespace(pending=None,receipt=None,panel=2,blocked_up={},level={},
             frame=lambda delay:None,move=lambda *args:object(),aim=lambda a:None,
             press=lambda a:clicks.append(a),report=lambda *args:None,grab=lambda:None)
        seen=[]
        def sample(*args):
            seen.append(1)
            if case=='max':return None
            return ((42,75),13 if case=='changed' and len(seen)>2 else 11,1800)
        with substitute(hud,offer=sample),substitute(w,balance=lambda grab:100 if case=='insufficient' else 9000),substitute(
                p,side_panel=lambda *a,**kw:(42,75,1) if case=='nochange' else (43,76,2)):
            assert d.Match.panel_upgrade(game,2,None,None,(253,127))==(case=='success')
            assert len(clicks)==int(case in ('success','nochange'))
    print('OK: stable price fallback, max, changed offer, insufficient funds, no duplicate clicks')
    print('OK: split name and LVL, correct increment, no duplicate speed actions')

if __name__=='__main__':run()
