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
    print('OK: split name and LVL, correct increment, no duplicate speed actions')

if __name__=='__main__':run()
