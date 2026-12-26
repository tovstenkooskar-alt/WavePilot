"""Offline placement-limit and upgrade routing checks."""
import sys
import night,placed,autonomous as a,winpilot as w,pilot as p
import director as d
from check_autonomous import Arena
from check_regressions import substitute

def run():
    for c,values in night.DIGITS.items():
        if c.isdigit():assert placed.number(night._legacy_glyph(values[0]),18)==int(c)
    assert not placed.decode(bytes(320*52*4),320,52)
    t=Arena()
    t.region=lambda *args:None
    g=a.Game(t,t,t,lambda *args:None,80,False,True,None)
    g.cards=dict(t.cards)
    g.layout=d.lanes(t.grab())
    g.surveyed=True
    g.next_scan=500
    g.speed_done=True
    g.plan(134,t.grab())
    with substitute(w,clock=lambda:t.t,balance=lambda grab:t.cash,stop_key=lambda:False),substitute(
            placed,read=lambda cap:(2,2)):
        g.cycle()
        assert g.capped(134) and not g.capped(103) and not t.clicked
        g.next_scan=500
        g.cycle()
        assert g.current and g.steps[g.current-1].anchor[0]!=134
        g.current=None
        g.units[1]=(100,76)
        g.units[3]=(75,65)
        g.close=lambda:True
        visited=[]
        g.extra_upgrade=lambda i:visited.append(i) or i==3
        t.cash=100
        for x in t.cards:
            g.at_limit(a.action((x,161),t.size))
        assert all(g.capped(x) for x in t.cards)
        g.cycle()
        t.t+=3
        g.cycle()
        assert visited==[1,3] and g.extra_count==1 and not t.clicked
        t.t+=31
        assert g.capped(134)
        g.full_until.clear()
        seq=iter([(1,3),(3,3)])
        with substitute(placed,read=lambda cap:next(seq)):
            assert not g.at_limit(a.action((134,161),t.size))
        g.queue=[d.Goal('buy',1,None),d.Goal('upgrade',2,1),d.Goal('buy',3,None)]
        g.skip_full(1)
        assert [j.index for j in g.queue]==[3]
    with substitute(d.m,placement_label=lambda f:True), substitute(w,clock=lambda:t.t,stop_key=lambda:False):
        g.preview=lambda *args:False
        assert not g.manual_preview(t.grab())
        g.preview=lambda *args:True
        assert g.manual_preview(t.grab())
    # Counter may only appear after selecting the card.
    import cardhud
    t=Arena()
    t.region=lambda *args:None
    g=a.Game(t,t,t,lambda *args:None,80,False,True,None)
    g.cards=dict(t.cards)
    g.layout=d.lanes(t.grab())
    g.surveyed=True
    g.next_scan=500
    g.speed_done=True
    g.plan(134,t.grab())
    with substitute(w,clock=lambda:t.t,balance=lambda grab:t.cash,stop_key=lambda:False),substitute(
            placed,read=lambda cap:(5,5) if t.clicked else None),substitute(
            cardhud,read=lambda cap,q:t.cards.get(q[0])):
        g.cycle()
        g.rejected={(x,112):t.t+12 for x in (100,130,160)}
        assert g.blocked_site((220,114)) and not g.blocked_site((220,80))
        t.t+=13
        assert not g.blocked_site((220,114))
        assert g.capped(134) and not g.pending and g.current is None and len(t.clicked)==1
    print('OK: digits, mismatched counts, per-slot limits, other cards and round-robin upgrades')
if __name__=='__main__':run()
