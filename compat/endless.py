"""Endless vote and top-down alignment. Use the observed game viewport only."""
from pathlib import Path
from types import SimpleNamespace
import os
import math
import winpilot as w
import pilot as p
import routes
from director import ceiling

MODE='endless'
STATE=Path(os.environ.get('LOCALAPPDATA',str(Path.home())))/'WavePilot'/'next-vote.txt'

def next_vote(path=None):
    try:return 'Nice' if (path or STATE).read_text().strip()=='Nice' else 'Naughty'
    except OSError:return 'Naughty'

def advance(choice,path=None):
    path=path or STATE
    path.parent.mkdir(parents=True,exist_ok=True)
    tmp=path.with_suffix('.tmp')
    tmp.write_text('Nice' if choice=='Naughty' else 'Naughty')
    tmp.replace(path)

def panels(f):
    # The vote is centered, but its scale varies independently of the HUD.
    # Measure tall black margins on both sides of each illustration.
    def color(x,y):
        k=4*(320*y+x)
        return f[k:k+3]
    for span in range(34,76,2):
        centers=(160-span,160+span)
        h=round(span*.78)
        def dark(cx,side):
            return sum(max(color(cx+side*round(span*.72),y))<30
                       for y in range(90-h+4,90+h-3,3))
        if min(dark(x,d) for x in centers for d in (-1,1))<h*.47:continue
        y=90-round(span*.65)
        if sum(min(color(x,t))>150 for t in range(max(1,90-h-23),90-h)
               for x in range(160-span-8,161+span+8,2))<22:continue
        matches=[]
        for j,cx in enumerate(centers):
            ink=[x for t in range(y-6,y+7) for x in range(cx-span//2,cx+span//2)
                 for b,g,r in [color(x,t)] if (g>135 and g>max(r,b)*1.45 if j else r>83 and r>max(b,g)*1.6)]
            if len(ink)<span*.95 or abs(sum(ink)/len(ink)-cx)>span*.25:break
            matches.append(cx)
        if len(matches)==2:return centers

def menu(f):
    centers=panels(f)
    if centers:
        for cx in centers:
            if sum(min(f[i:i+3])>155 for y in range(100,148) for x in range(cx-25,cx+26)
                   for i in [4*(320*y+x)])<36:return
        return centers

def waiting(f):
    # Also hold during the vote animation, before both captions are visible.
    if panels(f):return True
    if not any(min(f[i:i+3])>160 for y in range(6,61,2) for x in range(96,225,2)
               for i in [4*(320*y+x)]):return False
    for span in (41,52,65):
        if all(sum(max(f[i:i+3])<26 for y in range(70,111,3)
                   for i in [4*(320*y+160+side*round(span*edge))])>=12
               for edge in (.34,1.66) for side in (-1,1)):return True
    return False

def vote(game,first):
    centers=menu(first)
    if not centers:return False
    if game.voted:return True
    if not menu(game.frame(.14)):return True
    choice=next_vote(getattr(game,'vote_file',None))
    x=centers[int(choice=='Nice')]
    button=SimpleNamespace(pos=(round(game.target.size[0]*x/320),game.target.size[1]//2),
                           button='left',hold=.075)
    game.aim(button)
    confirmed=menu(game.frame(.13))
    if not confirmed or max(abs(a-b) for a,b in zip(centers,confirmed))>7:return True
    game.press(button)
    game.voted=choice
    game.report('status','Бесконечный режим · голос за '+choice+' · жду начала матча.')
    return True

def field(x,y):
    # Exclude controls, health bar, rewards and the avatar.
    return (12<y<139 and not (y>=114 and (x<42 or x>272))
            and not (y<28 and 86<x<234) and not (y<15 and x>275)
            and math.hypot(x-160,(y-90)*1.3)>=40)


def approach(gate,direction,road):
    x,y=gate
    dx,dy=direction
    hits=[sum((round(x+t*dx-i*dy),round(y+t*dy+i*dx)) in road
              for i in range(-5,6))>=5 for t in range(12,43,3)]
    return field(x,y) and any(hits[:4]) and any(hits[6:]) and sum(hits)>=6


def view_score(found):
    if not found:return -1
    (x,y),(dx,dy),road=found
    # Reject a path that runs directly out of view. Count the visible
    # area along the approach, not the number of pixels in a close-up.
    if y<28 and 60<x<260 and not (dy>.88 and (x<96 or x>224) and junction(*found)):return -1
    if not (20<x+48*dx<300 and 30<y+48*dy<135):return -1
    from collections import Counter
    cells=Counter((u//10,v//10) for u,v in road
                  if 20<u<300 and 32<v<132 and (u-x)**2+(v-y)**2<105**2
                  and (u-x)*dx+(v-y)*dy>0)
    area=sum(n>=8 for n in cells.values())
    if area<10:return -1
    margin=min(x,320-x,y-28,132-y)
    return min(area,70)+min(22,margin)*.65


def entrance_view(f):
    # Saturated blue door lights and lettering clustered across the view.
    # This is only a steering cue. It can never authorize a purchase.
    bands=set()
    for y in range(6,104,2):
        for x in range(12,308,2):
            k=4*(320*y+x)
            b,g,r=f[k:k+3]
            if b>148 and b>g*1.18 and r<65 and g>68:
                bands.add((x//12,y//8))
    return len(bands)>=6 and len({x//5 for x,y in bands})>=2


def verify(game,frame):
    found,score=ranked_view(frame)
    if (score<(100 if getattr(game,"paired_gate",False) else 0) or math.dist(game.exit_gate,found[0])>6
            or sum(a*b for a,b in zip(game.exit_direction,found[1]))<.85):
        return False
    game.exit_gate,game.exit_direction,game.layout=found
    game.inner=inner_sites(*found,frame)
    game.paths=gate_paths(found,frame)
    return True


def gate_paths(found,frame):
    gate,(dx,dy),road=found
    portals,_=routes.markers(frame)
    if not portals[0]:return
    start=round(gate[0]+dx*18),round(gate[1]+dy*18)
    trace={q for q in road if q[0]%3==2 and q[1]%3==2}
    graph=routes.Road(trace,(portals[0],[(start,gate)]))
    if graph.paths:return graph

def locate_exit(f):
    result=detect_exit(f)
    return result[0] if result else None


def ranked_view(f):
    result=detect_exit(f)
    if not result:return None,-1
    found,paired=result
    score=view_score(found)
    if score>=0:
        fork=junction(*found)
        choices=exit_sites(*found,[])
        if not choices:return found,-1
        useful=[q for q in choices if fork and math.dist(q,fork)<=26]
        spaces=[]
        for q in useful:
            if all(math.dist(q,z)>=9 for z in spaces):spaces.append(q)
        score=score*.45+min(len(choices),80)*.1+min(len(spaces),6)*8
        if fork and found[1][1]>.86 and found[0][1]<55 and spaces:
            score=min(98,score+15)
    # A wider road alone must never displace a confirmed pair of lamps.
    return found,score+100 if paired and score>=0 else score


def detect_exit(f):
    """Require a compact red marker, dark portal and an approach road."""
    if ceiling(f):return
    red=set()
    blue=set()
    dark=set()
    road=set()
    for y in range(5,158):
        for x in range(4,316):
            k=4*(320*y+x)
            b,g,r=f[k:k+3]
            if r>=75 and r>max(b,g)*2:red.add((x,y))
            if b>110 and b>r*1.65 and b>g*1.12:blue.add((x,y))
            if max(b,g,r)<44:dark.add((x,y))
            if 35<g<113 and g>=b-2 and g>r+7 and b>20 and r>15:road.add((x,y))
    # Two red door lights give a direct gate axis even under the
    # translucent placement overlay. Ignore large roofs and isolated effects.
    lights={(x,y) for x,y in red if field(x,y) and f[4*(320*y+x)+2]>174}
    lamps=[]
    while lights:
        group=[lights.pop()]
        for x,y in group:
            for q in ((x+1,y),(x-1,y),(x,y+1),(x,y-1)):
                if q in lights:
                    lights.remove(q)
                    group.append(q)
        if not 6<=len(group)<=115:continue
        xs,ys=zip(*group)
        if max(xs)-min(xs)>13 or max(ys)-min(ys)>13:continue
        lamps.append((sum(xs)/len(xs),sum(ys)/len(ys)))
    paired=[]
    for j,(x,y) in enumerate(lamps):
        for a,b in lamps[:j]:
            gap=math.hypot(a-x,b-y)
            if not 12<=gap<=44:continue
            u,v=round((x+a)/2),round((y+b)/2)
            if not field(u,v):continue
            if any(abs(h-u)<20 and abs(k-v)<20 for h,k in blue):continue
            for sign in (-1,1):
                dx,dy=sign*(y-b)/gap,sign*(a-x)/gap
                for shift in (0,5,9):
                    cx,cy=round(u+dx*shift),round(v+dy*shift)
                    density=sum((cx+i,cy+k) in dark for i in range(-5,6,2) for k in range(-5,6,2))
                    if density<15:continue
                    trace=set()
                    for t in range(10,44):
                        for i in range(-7,8):
                            xx,yy=round(cx+t*dx-i*dy),round(cy+t*dy+i*dx)
                            if not (4<=xx<316 and 10<=yy<145):continue
                            idx=4*(320*yy+xx)
                            bb,gg,rr=f[idx:idx+3]
                            if gg>=max(rr,bb) and 34<gg<113 and bb>18:trace.add((xx,yy))
                    if len(trace)<135 or not approach((cx,cy),(dx,dy),trace):continue
                    paired.append((density+len(trace), (cx,cy),(dx,dy),trace))
            # In perspective the road can leave the dark opening at an
            # angle to the line between the lamps. Trace that approach even
            # when it bends again immediately after the threshold.
            if gap<15:continue
            depth=sum((u+i,v+j) in dark for i in range(-5,6) for j in range(-5,6))
            if depth<75:continue
            for sign in (-1,1):
                normal=math.atan2(sign*(a-x),sign*(y-b))
                for offset in (-48,-36,-24,-12,0,12,24,36,48):
                    angle=normal+math.radians(offset)
                    dx,dy=math.cos(angle),math.sin(angle)
                    hits=[sum((round(u+t*dx-i*dy),round(v+t*dy+i*dx)) in road
                              for i in range(-5,6)) for t in range(9,43,3)]
                    if sum(h>=3 for h in hits)<6 or max(hits[:6])<3 or max(hits[6:])<4:continue
                    if sum((round(u-t*dx),round(v-t*dy)) in dark for t in range(6))<4:continue
                    quality=depth+sum(min(h,8) for h in hits)*2-abs(offset)*.35
                    paired.append((quality,(u,v),(dx,dy),set()))
    for _,gate,direction,trace in sorted(paired,key=lambda item:-item[0]):
        candidate=gate,direction,road|trace
        if view_score(candidate)>=0:return candidate,True
    # A high view can crop the sign and one door. Validate a continuous
    # approach below a dark opening and a fork instead of guessing its side.
    upper=[]
    for x,y in red:
        if not (6<=y<=26 and (x<95 or x>225)):continue
        if f[4*(320*y+x)+2]<175:continue
        if sum((x+i,y+j) in red for i in (-1,0,1) for j in (-1,0,1))<7:continue
        if any(math.hypot(x-a,y-b)<6 for a,b in upper):continue
        upper.append((x,y))
    top=None
    for x,y in upper:
        for delta in (-21,-17,-13,-9,9,13,17,21):
            u=x+delta
            if not (10<=u<310 and (u<96 or u>224)):continue
            for v in range(max(14,y),min(31,y+10),3):
                depth=sum((u+i,v+j) in dark for i in range(-5,6) for j in range(-5,6))
                if depth<80 or any(abs(a-u)<16 and abs(b-v)<16 for a,b in blue):continue
                for angle in (-.39,-.2,0,.2,.39):
                    direction=math.sin(angle),math.cos(angle)
                    dx,dy=direction
                    widths=[sum((round(u+t*dx-i*dy),round(v+t*dy+i*dx)) in road
                                for i in range(-5,6)) for t in range(10,43,4)]
                    if sum(n>=5 for n in widths)<6:continue
                    value=sum(widths)+depth*.3
                    if top and value<=top[0]:continue
                    candidate=(u,v),direction,road
                    if junction(*candidate):top=value,candidate
    if top:return top[1],False
    markers=[]
    for x,y in red:
        if not field(x,y):continue
        count=sum((x+i,y+j) in red for i in range(-2,3) for j in range(-2,3))
        if count>=13 and sum(f[4*(320*(y+j)+x+i)+2]>174 and (x+i,y+j) in red
                             for i in range(-2,3) for j in range(-2,3))>=3:
            markers.append((count,x,y))
    best=None
    checked=[]
    for count,x,y in sorted(markers,reverse=True):
        if any(math.dist((x,y),other)<8 for other in checked):continue
        checked.append((x,y))
        if sum((x+i,y+j) in red for i in range(-13,14) for j in range(-13,14))>96:continue
        # Search around the sign, not at a fixed compass direction.
        for u in range(max(9,x-26),min(313,x+27),3):
            for v in range(max(14,y-26),min(140,y+27),3):
                # The player, their accessories and red effects at spawn
                # can mimic a gate. Reject the entire central character area.
                if not field(u,v):continue
                if (u,v) not in dark or not 8<=math.hypot(u-x,v-y)<=27:continue
                density=sum((u+i,v+j) in dark for i in range(-5,6,2) for j in range(-5,6,2))
                if density<23:continue
                # Away from the screen edge a lone red item is insufficient.
                # Require a second light or lettering by the portal.
                if 22<=u<=298 and 22<=v<=133 and not any(
                        8<=math.hypot(a-x,b-y)<=42 and math.hypot(a-u,b-v)<=28
                        for a,b in lamps):continue
                if any(abs(a-u)<21 and abs(b-v)<21 for a,b in blue):continue
                for j in range(16):
                    dx,dy=math.cos(j*math.pi/8),math.sin(j*math.pi/8)
                    if abs((x-u)*dx+(y-v)*dy)>.85*math.hypot(u-x,v-y):continue
                    hits=[sum((round(u+t*dx-i*dy),round(v+t*dy+i*dx)) in road
                              for i in (-3,0,3)) for t in (15,20,25,30,35,40,45)]
                    if sum(hits)<12 or sum(val>=2 for val in hits)<4:continue
                    if not approach((u,v),(dx,dy),road):continue
                    score=sum(hits)*4+density+count
                    if (best is None or score>best[0]) and view_score(((u,v),(dx,dy),road))>=0:
                        best=score,(u,v),(dx,dy)
    if not best:return
    _,gate,direction=best
    return (gate,direction,road),False

def junction(gate,direction,road):
    # Three distinct road arcs on a circle indicate a fork rather than a bend.
    u,v=gate
    dx,dy=direction
    circle=[(round(18*math.cos(i*math.pi/16)),round(18*math.sin(i*math.pi/16))) for i in range(32)]
    best=None
    for t in range(22,67,3):
        for side in range(-12,13,3):
            x,y=round(u+t*dx-side*dy),round(v+t*dy+side*dx)
            if (x,y) not in road:continue
            bits=[(x+i,y+j) in road for i,j in circle]
            arcs=sum(not bits[i-1] and bits[i] and bits[(i+1)%32] for i in range(32))
            if arcs<3:continue
            score=min(arcs,4)*10+min(sum(bits),14)-abs(side)*.6-t*.15
            if best is None or score>best[0]:best=score,(x,y)
    return best and best[1]


def clear_ground(q,road):
    x,y=q
    return not any((x+i,y+j) in road for i in range(-5,6) for j in range(-5,6) if i*i+j*j<=25)


def exit_sites(gate,direction,road,occupied):
    # Cover the junction on both shoulders before filling the final stretch.
    dx,dy=direction
    u,v=gate
    points=[]
    fork=junction(gate,direction,road)
    for t in range(28,63,2):
        for lateral in range(-29,30,2):
            x,y=q=round(u+dx*t-dy*lateral),round(v+dy*t+dx*lateral)
            if math.dist(q,gate)>64:continue
            if not (22<=x<=297 and 32<=y<=119) or math.dist(q,(160,90))<6:continue
            if any(math.dist(q,z)<8 for z in occupied):continue
            if not clear_ground(q,road):continue
            close=sum((x+i,y+j) in road for i in range(-18,19,3) for j in range(-15,16,3)
                      if i*i+j*j<=324)
            if close<8:continue
            bonus=max(0,40-math.dist(q,fork)) if fork else 0
            points.append((close+bonus-abs(t-43)*.45,q))
    return list(dict.fromkeys(q for _,q in sorted(points,reverse=True)))


def inner_sites(gate,direction,road,frame,radius=109):
    """Follow the approach through the first junction onto the inner lanes."""
    from collections import Counter
    counts=Counter((x//4,y//4) for x,y in road)
    cells={q for q,n in counts.items() if n>=5}
    u,v=gate
    dx,dy=direction
    front=[q for q in cells if any(math.hypot(q[0]*4+2-u-t*dx,q[1]*4+2-v-t*dy)<8
                                    for t in (15,23,31,39))]
    seen=set(front)
    for x,y in front:
        for i in (-1,0,1):
            for j in (-1,0,1):
                q=x+i,y+j
                if q in cells and q not in seen:
                    seen.add(q)
                    front.append(q)
    if len(seen)<24:return []
    candidates=[]
    for x in range(24,298,3):
        for y in range(34,120,3):
            q=x,y
            dist=math.dist(q,gate)
            if not 49<dist<radius or math.dist(q,(160,90))<8:continue
            if (x-u)*dx+(y-v)*dy<30:continue
            if not clear_ground(q,road):continue
            # Keep clear of the tree, presents, dark building tops and HUD.
            samples=[frame[k:k+3] for i in (-4,0,4) for j in (-4,0,4) for k in [4*(320*(y+j)+x+i)]]
            if sum(28<g<132 and 27<b<146 and r>g and r<188 for b,g,r in samples)<6:continue
            near=[(i,j) for i in range(-6,7) for j in range(-6,7)
                  if i*i+j*j<=36 and (x//4+i,y//4+j) in seen]
            if len(near)<9:continue
            # Favor positions wrapping around a turn over the outer edge.
            arcs=len({round(math.atan2(j,i)*4/math.pi) for i,j in near})
            # Prefer the far side of the junction: the line from this
            # patch back to the gate should cross the final stretch.
            across=sum((round(x+(u-x)*frac),round(y+(v-y)*frac)) in road
                       for frac in (.15,.2,.25,.3,.35,.4))
            score=min(3,across)*5+2*arcs+min(len(near),28)-abs(dist-68)*.22-math.dist(q,(160,90))*.19
            candidates.append((score,q))
    return [q for _,q in sorted(candidates,reverse=True)]


def scout(game,f):
    free=game.turn and not game.units and not game.unverified
    def assess(f):
        if waiting(f) or not game.board(f):return False
        found,initial=ranked_view(f)
        elapsed=w.clock()-game.search_start
        if not found or initial<0:return False
        merit=initial
        fast=(initial>=175 or (70<=initial<100 and found[0][1]<55)) and found[1][1]>.86 and junction(*found)
        if free and not fast and elapsed<4:
            # Sample both sides before committing. Return in equal steps
            # and measure again: camera collisions can change the pose.
            best,current=0,0
            score=initial
            for dest in ((1,0,-1) if getattr(game,'cooperative',False) else (1,2,1,0,-1,-2)):
                if dest==2 and best==0 and score<0:continue
                if dest==current:continue
                f=change(dx=40*(dest-current))
                current=dest
                if dest==0:continue
                sample,score=ranked_view(f)
                if score>merit+1 or (merit<0 and score>=0):
                    best,merit,found=dest,score,sample
                if merit>=175 and found[1][1]>.86 and junction(*found):break
            while current!=best:
                step=1 if best>current else -1
                f=change(dx=40*step)
                current+=step
            game.report('log','Сравнение ракурсов · %.1f → %.1f · доворот %d'%(initial,merit,best))
            if merit<0:return False
            actual,score=ranked_view(f)
            if (score<max(0,merit*.65) or math.dist(actual[0],found[0])>10):
                return False
            found=actual
        elif initial<0:return False
        again=game.frame(.09)
        if waiting(again) or not game.board(again):return False
        other,confidence=ranked_view(again)
        if confidence<(100 if merit>=100 else 0) or math.dist(found[0],other[0])>7:return False
        if sum(a*b for a,b in zip(found[1],other[1]))<.8:return False
        close=exit_sites(*other,[])
        if not close or not any(math.dist(q,close[0])>=9 for q in close):return False
        fork=junction(*other)
        game.report('log','Развилка · %s · свободных точек рядом %d'%(fork,sum(math.dist(q,fork)<=26 for q in close) if fork else 0))
        game.paired_gate=confidence>=100
        game.exit_gate,game.exit_direction,game.layout=other
        game.inner=inner_sites(*other,again)
        # Direction and permission to deploy always come from the strict
        # two-frame portal check. A graph may only reorder valid positions.
        game.paths=gate_paths(other,again)
        if game.paths:game.report('log',game.paths.describe())
        elapsed=w.clock()-getattr(game,'search_start',w.clock())
        game.report('log','Поиск выхода · %.1f с · точек у ворот %d · у развилки %d'%(elapsed,len(close),len(game.inner)))
        game.ring=True
        game.surveyed=True
        game.report('log','Выход подтверждён · %s · защищаю дорогу перед воротами.'%(game.exit_gate,))
        return True
    if waiting(f):return False
    if not hasattr(game,'search_start'):game.search_start=w.clock()
    if not free:
        if assess(f):return True
        game.report('status','Жду обзор выхода с красной меткой и дороги.')
        game.halt.wait(.45)
        return False
    game.report('status','Ищу выход с красной меткой и дорогу к нему.')
    game.aim(SimpleNamespace(pos=(game.target.size[0]//2,game.target.size[1]//2)))
    def change(**motion):
        current=game.frame(0)
        if waiting(current) or not game.board(current):raise InterruptedError()
        w.adjust_view(game.target,game.halt,game.pos,**motion)
        frame=game.frame(.07 if motion.get("dx",0)>90 else .11)
        if waiting(frame) or not game.board(frame):raise InterruptedError()
        return frame
    try:
        # Preserve a good overhead start instead of tilting past the gate.
        if not game.zoomed:
            start,quality=ranked_view(f)
            if quality>=0 and start[1][1]>.86 and junction(*start) and assess(f):
                game.zoomed=True
                return True
        elif assess(f):return True
        if ceiling(f):
            game.report('log','Потолок перекрывает поле. Приближаю камеру.')
            f=change(wheel=2)
            game.swept=True
            if ceiling(f):f=change(dy=-48)
            if assess(f):return True
        if not game.zoomed:
            for _ in range(2):
                f=change(dy=56)
                game.zoomed=True
                if ceiling(f):
                    f=change(dy=-56)
                    game.swept=True
                    if assess(f):return True
                    break
                if assess(f):return True
            if getattr(game,'cooperative',False):return False
        if not getattr(game,'swept',False):
            game.swept=True
            for _ in range(2):
                old=f
                f=change(wheel=-2)
                if ceiling(f):
                    f=change(wheel=2)
                    if assess(f):return True
                    break
                if assess(f):return True
                if p.dist2(p.map_view(old),p.map_view(f))<8**2:break
        sweep=getattr(game,'sweep_count',0)
        cooperative=getattr(game,'cooperative',False)
        start=getattr(game,'sweep_step',0)
        for step in range(start,7):
            # Cover entrance-only sectors quickly on the initial sweep.
            # A second pass uses smaller steps in case the exit was skipped.
            stride=94 if sweep%2==0 else 56
            if sweep%2==0 and entrance_view(f):stride=136
            f=change(dx=stride)
            if ceiling(f):
                f=change(wheel=1)
                if ceiling(f):f=change(dy=-32)
            if assess(f):return True
            game.sweep_step=step+1
            if cooperative and step-start>=1 and step<6:return False
        game.sweep_step=0
        # Change pitch as well as distance rather than orbiting at
        # the same height when the top of the portal remains cropped.
        game.sweep_count=sweep+1
        motion=({'dy':40},{'wheel':-2},{'dy':-40},{'wheel':2})[sweep%4]
        game.report('log','Выход не подтверждён · меняю высоту или масштаб · обзор %d'%(sweep+2))
        f=change(**motion)
        if ceiling(f):
            f=change(**{k:-v for k,v in motion.items()})
        if assess(f):return True
    except InterruptedError:return False
    return False

def sites(game):
    occupied=[*game.units.values(),*game.unverified.values()]
    close=exit_sites(game.exit_gate,game.exit_direction,game.layout,occupied)
    inside=[q for q in getattr(game,'inner',()) if all(math.dist(q,u)>=8 for u in occupied)]
    graph=getattr(game,'paths',None)
    if graph and inside:
        # Cover the junction first, then expand along the least defended
        # approach. Keep the existing spacing, floor and route restrictions.
        uncovered={q for q in graph.connected if not any(math.dist(routes.pixel(q),u)<20 for u in occupied)}
        def priority(q):
            cells=[r for r in uncovered if math.dist(routes.pixel(r),q)<22]
            return sum(1+min(2,graph.hubs[r]) for r in cells)
        inside.sort(key=priority,reverse=True)
    # Spread the first probes so an obstructed patch cannot monopolize a turn.
    def spread(choices):
        head=[]
        for q in choices:
            if all(math.dist(q,u)>=9 for u in head):head.append(q)
            if len(head)==12:break
        return head
    if getattr(game,'wide',False) and inside:
        return list(dict.fromkeys(spread(inside)+spread(close)+inside+close))
    if len(occupied)<3 and close:
        u,v=game.exit_gate
        dx,dy=game.exit_direction
        def lateral(q):return (q[0]-u)*dy-(q[1]-v)*dx
        if len(occupied)==1:
            close.sort(key=lambda q:lateral(q)*lateral(occupied[0])>=0)
        if len(occupied)==2:
            fork=junction(game.exit_gate,game.exit_direction,game.layout)
            if fork:
                close.sort(key=lambda q: not (math.dist(q,fork)<=30 and
                    (q[0]-fork[0])*dx+(q[1]-fork[1])*dy>=6))
        return list(dict.fromkeys(spread(close)+close))
    a,b=spread(close),spread(inside)
    if len(occupied)>=3 and inside:
        a,b=b,a
        close,inside=inside,close
    return list(dict.fromkeys(a[:4]+b[:4]+a[4:]+b[4:]+close+inside))
