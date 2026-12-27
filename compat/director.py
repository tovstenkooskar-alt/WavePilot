"""WavePilot 2.0. Compile demonstrations into a shopping list and solve it on the live board."""
from collections import namedtuple, Counter
from math import hypot
import placed
import unitmemory
import cardhud
import battlehud
import mapmenu
import routes
import pilot as p
import placement as m
import winpilot as w

Goal=namedtuple('Goal','kind index parent')


def compile_plan(profile):
    s=profile.steps
    if len(s)<2 or (getattr(profile,'calibration',None) and not getattr(profile,'auto_calibration',False)):
        return []
    # Only carry forward verified purchases. Camera drags, idle clicks
    # and failed selections must never become blind replay actions.
    buys=set(m.placements(profile))
    for j in range(1,len(s)):
        card,spot=s[j-1:j+1]
        x,y=spot.anchor
        if (card.portrait and card.button==spot.button=='left' and spot.spend
                and 70<=card.anchor[0]<=250 and card.anchor[1]>=144
                and not spot.side and 18<=x<302 and 38<=y<140):
            buys.add(j)
    if not buys:return []
    if not mapmenu.route(profile) and not any(s[i].map_view or s[i].spend or s[i-1].portrait for i in buys):
        return []
    goals=[]
    sites={}
    parent=None
    i=min(buys)-1
    while i<len(s):
        a=s[i]
        x,y=a.anchor
        if i+1 in buys:
            parent=None
            sites[i+1]=s[i+1].anchor
            goals.append(Goal('buy',i+1,None))
            i+=2
            continue
        if a.button!='left':
            parent=None
        elif 5<=x<=19 and 136<=y<=148:
            goals.append(Goal('speed',i,None))
        elif a.side and p.side_zone(a.anchor) and parent is not None:
            goals.append(Goal('upgrade',i,parent))
        elif sites and i+1<len(s) and s[i+1].side and y<137:
            parent=min(sites,key=lambda k:hypot(x-sites[k][0],y-sites[k][1]-9))
            if hypot(x-sites[parent][0],y-sites[parent][1])>34:
                parent=None
        elif parent is not None and 302<=x<=315 and 45<=y<=61:
            parent=None
        else:
            parent=None
        i+=1
    return goals if sites and goals[0].kind=='buy' else []


def tile(step,frame,color):
    e=step.effect
    if not getattr(e,'map_selector',False) or step.context(frame)<.86:
        return False
    img=p.response(frame,step.anchor)
    if img==e.before and color=='white' or img==e.after and color=='green':
        return True
    if e.map_mark(img,color):
        return True
    # Compare glyph independently of the animated border and the pointer.
    def glyph(data,c):
        ink={(i%32,i//32) for i in range(576) if p.menu_color(data,3*i)==c}
        borders={x for x in range(32) if sum((x,y) in ink for y in range(18))>=10}
        bars={y for y in range(18) if sum((x,y) in ink for x in range(32))>=11}
        body={(x,y) for x,y in ink if 10<=x<=21 and x not in borders and y not in bars}
        return body,len(borders)>=2 and bool(bars)
    ref,_=glyph(e.before,'white')
    live,box=glyph(img,color)
    return box and len(ref)>=7 and any(len(live^{(x+i,y+j) for x,y in ref})<=1
            for i in (-1,0,1) for j in (-1,0,1))


def distance(a,b):
    return hypot(a[0]-b[0],1.4*(a[1]-b[1]))


def lanes(field):
    # Look for elongated bands bounded by different ground on both sides.
    # Diagonals and two widths cover foreshortening toward the horizon.
    grey=set()
    samples={}
    for y in range(32,137,3):
        for x in range(8,313,3):
            k=4*(320*y+x)
            b,g,r=field[k:k+3]
            samples[x,y]=(b,g,r)
            if 29<=g<=152 and max(b,g,r)-min(b,g,r)<=17 and b>=r-4:
                grey.add((x,y))
    def strip(x,y,u,v):
        if sum((x+t*u,y+t*v) in grey for t in (-3,-2,-1,1,2,3))<5:return False
        return (any((x-t*v,y+t*u) in grey for t in (-1,1)) and
                any(all((x-t*v,y+t*u) not in grey for t in (-r,r)) for r in (3,5)))
    bands={(x,y) for x,y in grey if 24<=x<=296 and 50<=y<=119 and
           any(strip(x,y,u,v) for u,v in ((3,0),(0,3),(3,3),(3,-3)))}
    # A continuous colored strip between two similar, contrasting
    # shoulders also counts. Exclude isolated objects and flat walls.
    def difference(a,b):
        return sum(abs(a[k]-b[k]) for k in (0,1,2))
    def contrast(x,y,u,v,c):
        for r in (3,5,7):
            left=samples.get((x-v*r,y+u*r))
            right=samples.get((x+v*r,y-u*r))
            if not left or not right or difference(left,right)>58:continue
            if min(difference(left,c),difference(right,c))<55:continue
            if sum(difference(c,samples.get((x+t*u,y+t*v),left))<42
                   for t in (-4,-3,-2,-1,1,2,3,4))>=6:
                return True
        return False
    colored=set()
    ground,count=Counter(samples.values()).most_common(1)[0]
    for (x,y),c in samples.items():
        if count>len(samples)*.4 and c==ground:continue
        if 24<=x<=296 and 50<=y<=119 and 65<sum(c)<640:
            if any(contrast(x,y,u,v,c) for u,v in ((3,0),(0,3),(3,3),(3,-3))):
                colored.add((x,y))
    # Keep narrow connected stretches and reject small isolated scenery.
    # A long colored lane takes priority over unrelated neutral edges.
    def stretches(points):
        left=points.copy()
        result=set()
        while left:
            group=[left.pop()]
            for x,y in group:
                for dx in (-6,-3,0,3,6):
                    for dy in (-6,-3,0,3,6):
                        q=x+dx,y+dy
                        if q in left:
                            left.remove(q)
                            group.append(q)
            if len(group)>=13:
                xs,ys=zip(*group)
                if max(xs)-min(xs)>=18 or max(ys)-min(ys)>=15:result.update(group)
        return result
    color_path=stretches(colored)
    bands=color_path if len(color_path)>=45 else stretches(bands|colored)
    # The shoulders of a tight zigzag can be mistaken for the road.
    # Trace the same saturated surface through bends and shadows. Require
    # multiple independent strip samples and reject broad, solid regions.
    def chroma(c):
        delta=max(c)-min(c)
        if delta<37 or delta<.42*max(c):return None
        return tuple(round((v-min(c))*8/delta) for v in c)
    seeds=Counter(chroma(samples[q]) for q in bands)
    seeds.pop(None,None)
    # At high zoom-out a bend may be too short to pass the long
    # straight-strip test. Look for repeated narrow cross sections.
    thin=set()
    for (x,y),c in samples.items():
        key=chroma(c)
        if not key or not (24<=x<=296 and 50<=y<=134):continue
        for u,v in ((3,0),(0,3),(3,3),(3,-3)):
            a,b=samples.get((x+u*2,y+v*2)),samples.get((x-u*2,y-v*2))
            if a and b and difference(a,b)<114 and min(difference(a,c),difference(b,c))>105:
                thin.add((x,y))
                break
    narrow=Counter(chroma(samples[q]) for q in thin)
    if narrow and narrow.most_common(1)[0][1]>=max(14,max(seeds.values(),default=0)):
        seeds=narrow
    if seeds:
        tone=seeds.most_common(1)[0][0]
        def matches(c):
            key=chroma(c)
            return key and sum(abs(u-v) for u,v in zip(key,tone))<=2
        support={q for q in bands|thin if matches(samples[q])}
        if len(support)>=12:
            level=sorted(max(samples[q]) for q in support)[len(support)//2]
            mask={q for q,c in samples.items() if 24<=q[0]<=296 and 50<=q[1]<=134
                  and .56*level<=max(c)<=1.58*level and matches(c)}
            traced=set()
            while mask:
                group=[mask.pop()]
                for x,y in group:
                    for dx in (-6,-3,0,3,6):
                        for dy in (-6,-3,0,3,6):
                            q=x+dx,y+dy
                            if q in mask:
                                mask.remove(q)
                                group.append(q)
                if len(group)<20 or len(support.intersection(group))<4:continue
                group=set(group)
                interior=sum(all((x+i,y+j) in group for i,j in ((9,0),(-9,0),(0,9),(0,-9))) for x,y in group)
                if interior<.22*len(group):traced.update(group)
            if len(traced)>=max(50,min(85,len(bands)*.8)) and len(traced&support)>=.6*len(support):
                return {q for q in traced if sum((q[0]+a,q[1]+b) in traced
                        for a in (-3,0,3) for b in (-3,0,3))>=3}
    return {(x,y) for x,y in bands if sum((x+a,y+b) in bands for a in (-3,0,3)
            for b in (-3,0,3))>=4}


def networks(road):
    """Return visible components and their long arms, without assuming direction."""
    cells={(x//7,y//7) for x,y in road}
    def walk(seeds):
        order=sorted(seeds)
        parent=dict.fromkeys(order)
        depth=dict.fromkeys(order,0)
        for x,y in order:
            for i in (-1,0,1):
                for j in (-1,0,1):
                    q=x+i,y+j
                    if q in cells and q not in parent:
                        depth[q]=depth[x,y]+1
                        parent[q]=x,y
                        order.append(q)
        return order[-1],depth,parent
    left=cells.copy()
    result=[]
    while left:
        u,group,_=walk([min(left)])
        left.difference_update(group)
        v,depth,parent=walk([u])
        if len(group)<8 or depth[v]<5:continue
        points={q for q in road if (q[0]//7,q[1]//7) in group}
        if len(points)<20:continue
        tips=[u,v]
        trunk=set()
        tail=v
        # Grow a centerline to the farthest uncovered arm. Short spurs
        # usually come from the width of a road or a nearby prop.
        while True:
            while tail is not None and tail not in trunk:
                trunk.add(tail)
                tail=parent[tail]
            tail,depth,parent=walk(trunk)
            if depth[tail]<5:break
            tips.append(tail)
        ends=tuple((7*x+3,7*y+3) for x,y in tips)
        result.append((points,ends))
    return sorted(result,key=lambda g:-len(g[0]))


def route_ends(road):
    return tuple(q for _,tips in networks(road) for q in tips)


def defense_zones(road):
    zones=[]
    groups=networks(road)
    for points,tips in groups:
        # A joined fork can look like one folded strip when the common
        # stem is short or hidden. Protect both distant ends independently.
        xs,ys=zip(*points)
        span=max(xs)-min(xs)+1.4*(max(ys)-min(ys))
        folded=(len(groups)==1 and len(tips)==2 and span>=125
                and distance(*tips)<.75*span and distance(*tips)>40)
        if len(tips)==2 and not folded:
            zones.append(points)
            continue
        # Split a joined network by graph distance, not screen direction.
        owner={(x//7,y//7):i for i,(x,y) in enumerate(tips)}
        cells={(x//7,y//7) for x,y in points}
        depth=dict.fromkeys(owner,0)
        queue=list(owner)
        for x,y in queue:
            for i in (-1,0,1):
                for j in (-1,0,1):
                    q=x+i,y+j
                    if q in cells and q not in owner:
                        owner[q]=owner[x,y]
                        depth[q]=depth[x,y]+1
                        queue.append(q)
        for i in range(len(tips)):
            arm={q for q in points if owner[q[0]//7,q[1]//7]==i}
            if folded and arm:
                # The shared stretch near the fork does not establish that
                # the outer bends leading to each exit have defenders.
                radius=max(depth[x//7,y//7] for x,y in arm)*.6
                outer={q for q in arm if depth[q[0]//7,q[1]//7]<=radius}
                if len(outer)>=15:arm=outer
            if len(arm)>=12:zones.append(arm)
    return zones


def signs(frame):
    # Look for separated blue/red entrance and exit markings, not HUD buttons.
    marks=[{},{}]
    for y in range(36,123,2):
        for x in range(14,306,2):
            k=(y*320+x)*4
            b,g,r=frame[k:k+3]
            if b>145 and b>r*1.6 and b>g*1.15:color=0
            elif r>150 and r>max(b,g)*1.7:color=1
            else:continue
            key=x//16,y//12
            marks[color][key]=marks[color].get(key,0)+1
    return [[(16*x+8,12*y+6) for (x,y),n in side.items() if n>=5] for side in marks]


def changed(a,b):
    # Ignore the HUD, cursor, and small patches of animated units.
    return sum(abs(sum(a[i:i+3])-sum(b[i:i+3]))>42 for y in range(44,131,5)
               for x in range(20,300,5) for i in [4*(320*y+x)])>=94


def ceiling(frame):
    # A roof occludes a wide continuous band below the wave HUD.
    # Ignore the dark corners of outdoor/night maps.
    def covered(y):
        return sum(max(frame[i:i+3])<24 for x in range(24,296,4)
                   for i in [4*(320*y+x)])>=46
    if sum(covered(y) for y in (32,36,40,44,48,52))<4:return False
    # Distinguish an occluded scene from missing image data. Even a
    # solid black ceiling leaves the health bar and wave text visible.
    return sum(max(frame[i:i+3])>0 for y in range(10,48,3)
               for x in range(100,220,4) for i in [4*(320*y+x)])>=30


def road_map(frame):
    if ceiling(frame):return routes.Road((),((),()))
    return routes.analyze(frame,lanes(frame))

def survey(frame):
    road=road_map(frame)
    # Large dark/flat areas cost points even if a grey wall has strong edges.
    clear=0
    textured=0
    for y in range(52,121,8):
        for x in range(20,301,8):
            k=4*(320*y+x)
            v=sum(frame[k:k+3])
            if 54<v<660:clear+=1
            if abs(v-sum(frame[k+24:k+27]))>17:textured+=1
    span=len({(x//30,y//18) for x,y in road})
    score=span*5+min(200,len(road))*.12+clear*.10+textured*.12
    # A visible, continuous route between two different door colours is
    # more useful than isolated scenery or several entrance lamps.
    if road.paths:
        score+=65+min(3,len(road.paths))*22+min(30,len(road.connected)*.6)
    elif road.entrances and not road.exits:score-=36
    groups=networks(road)
    if groups:
        blue,red=signs(frame)
        for points,ends in groups[:3]:
            span_px=max(distance(a,b) for a in ends for b in ends)
            quality=min(28,span_px/6)
            quality+=sum(7 for x,y in ends if 32<x<288 and 55<y<115)
            # Reward distinct endpoint matches. A single sign must not
            # supply evidence for both routes or both ends of a road.
            pairs=sorted((distance(mark,q),mark,q,c) for c,marks in enumerate((blue,red))
                         for mark in marks for q in ends if distance(mark,q)<49)
            seen=set()
            colors=[]
            for _,mark,q,c in pairs:
                if q in seen or mark in seen:continue
                seen.update((mark,q))
                colors.append(c)
            quality+=28*min(colors.count(0),colors.count(1))
            score+=quality*min(1,len(points)/52)
    blocked=(ceiling(frame) or clear<110 or (textured<12 and span<3))
    return score,blocked,road


def zone_load(road,occupied):
    zones=defense_zones(road)
    # Separate terminal arms take precedence over a simple geometric split.
    # Keep unmatched components if they have no associated terminal arm.
    if len(getattr(road,'final',()))>1:
        zones=road.final+[z for z in zones if all(not (z & arm) for arm in road.final)]
    def covers(q,zone):
        return sum(distance(q,r)<=23 for r in zone)>=5
    loads=[sum(covers(q,z) for q in occupied) for z in zones]
    def hits(q):
        return [n for n,z in zip(loads,zones) if covers(q,z)]
    return loads,hits


def prioritize(points,road,occupied):
    if not occupied or not road:return points
    loads,hits=zone_load(road,occupied)
    if len(set(loads))<2:return points
    low=min(loads)
    # Keep alternatives for obstructed lanes, but try the underdefended
    # side before a recorded spot or a local retry on a crowded side.
    return sorted(points,key=lambda q:low not in hits(q))


def strongholds(road,occupied):
    # Reward a long segment, a bend, or two parallel stretches in range.
    # Reuse of covered ground has diminishing returns.
    if len(road)<10:return []
    coverage,loads_at=zone_load(road,occupied)
    fresh={r for r in road if all(distance(r,u)>25 for u in occupied)}
    result=[]
    cells={(x//18,y//14) for x,y in road}
    for x in range(26,299,7):
        for y in range(50,121,5):
            if 143<x<178 and y>=82:continue
            q=x,y
            if any(distance(q,u)<15 for u in occupied):continue
            if not any((x//18+i,y//14+j) in cells for i in (-1,0,1) for j in (-1,0,1)):continue
            close=[r for r in road if distance(q,r)<=26]
            if len(close)<7 or min(distance(q,r) for r in close)<5:continue
            arcs={(round((a-x)/10),round((b-y)/8)) for a,b in close}
            if len(arcs)<3:continue
            score=len(arcs)*2+sum(1 if r in fresh else .4 for r in close)
            if len(coverage)>1:
                hits=loads_at(q)
                if not hits:continue
                # Prioritize the least protected lane even when another
                # lane is wider. Reward a site covering several approaches.
                score=min(100,score)+160*(min(hits)==min(coverage))+32*sum(1/(1+n) for n in sorted(hits)[1:])
            if getattr(road,'paths',None):
                score+=road.bonus(close)
            result.append((score,q))
    return sorted(result,reverse=True)


def in_range(q,road):
    near=[r for r in road if distance(q,r)<=23]
    return (len(near)>=7 and min(distance(q,r) for r in near)>=5
            and len({(x//8,y//8) for x,y in near})>=3)


def sites(origin,field,occupied,variant=0):
    # Bound every alternative to this unit's assigned sector. Score
    # intersections and coverage before moving the physical cursor.
    x,y=origin
    occupied=list(occupied)
    road=[r for r in lanes(field) if distance(r,origin)<=62]
    fresh={r for r in road if all(distance(r,u)>24 for u in occupied)}
    choices=[]
    for dx in range(-30,31,5):
        for dy in range(-20,21,4):
            q=(x+dx,y+dy)
            a,b=q
            delta=distance(q,origin)
            if delta>30 or not (19<=a<=300 and 44<=b<=124):
                continue
            if (143<a<178 and b>=82) or any(distance(q,u)<13 for u in occupied):
                continue
            near=[r for r in road if distance(q,r)<=26]
            coverage=sum(1 if r in fresh else .45 for r in near)
            if any(distance(q,r)<5 for r in near):
                coverage*=.35
            # Defeat changes only the preferred flank among close options.
            flank=(0,dx,-dx,dy)[variant%4]
            score=delta-min(22,coverage*1.6)+.18*flank
            choices.append((score,delta,q))
    # Probe different parts of the sector before filling small gaps.
    first=[]
    fine=[]
    for _,_,q in sorted(choices):
        (first if all(distance(q,u)>=9 for u in first) else fine).append(q)
    return first+fine


def silhouette(frame,base,key):
    # Require NEW, saturated green both above and at the pointer. Range
    # tint, narrow enemy health bars and stationary green scenery don't count.
    patch=p.response(frame,key)
    old=p.response(base,key)
    rows=set()
    feet=body=red=0
    compact=set()
    for y in range(12):
        for x in range(10,23):
            j=3*(y*32+x)
            b,g,r=patch[j:j+3]
            if r>100 and max(b,g)<.28*r and old[j+2]<.7*r and 13<=x<=19:
                red+=1
            if g>=70 and max(b,r)<.39*g and g-old[j+1]>30:
                rows.add(y)
                if 14<=x<=18 and 4<=y<=10:compact.add((x,y))
                body+=y<7
                feet+=7<=y<=10 and 12<=x<=20
    if red<3 and len(compact)>=10 and feet>=4 and len({y for x,y in compact})>=4 and any(y<7 for x,y in compact):
        return True
    return red<18 and len(rows)>=5 and body>=6 and (feet>=2 or (body>=20 and max(rows)>=5 and red<5))


def ready_card(control,f):
    score,state=control.inspect(f)
    return state=='before' or (score>=.73 and state!='after')


class Match:
    def __init__(self,profile,plan,target,grab,halt,report,threshold,delay,turn,unlimited,monitor):
        self.profile,self.steps,self.queue=profile,profile.steps,list(plan)
        self.target,self.grab,self.halt,self.report=target,grab,halt,report
        self.threshold,self.delay,self.turn=threshold,delay,turn
        self.unlimited,self.monitor=unlimited,monitor
        self.pos=None
        self.units={}
        self.unverified={}
        self.receipt=None
        self.upgrade_sent={}
        self.attempt={}
        self.rejected={}
        self.full_until={}
        self.counters={}
        self.probe_due={}
        self.limit_hit=False
        self.skipped_full=False
        self.shift=None
        self.bound={}
        self.badge_scan=0
        self.badge_slots=[]
        self.exact=False
        self.ring=None
        self.candidates=None
        self.buy_indices=[g.index for g in self.queue if g.kind=='buy']
        self.prices={}
        self.hud_prices=set()
        self.next_price={}
        self.surveyed=False
        self.rezoom=0
        self.speed_done=False
        self.speed_due=0
        self.zoomed=False
        self.blocked_up={}
        self.extra_cursor=0
        self.failures={}
        self.extra_count=0
        self.next_extra=0
        self.preferred=[g.parent for g in self.queue if g.kind=='upgrade']
        self.layout=None
        self.last_buy=None
        self.last_buy_at=0
        for i in self.buy_indices:
            x=self.steps[i-1].anchor[0]
            values=sorted(self.steps[j].spend for j in self.buy_indices
                          if abs(self.steps[j-1].anchor[0]-x)<=8 and self.steps[j].spend)
            if values:
                self.prices[i]=values[len(values)//2]
        self.variant=getattr(getattr(grab,'__self__',None),'formation',0)
        self.pending=None
        self.panel=None
        self.level={}
        self.rounds=0

    def frame(self,wait=.0):
        if wait:
            self.halt.wait(wait)
        w.guard(self.target,self.halt,self.pos)
        if self.monitor:
            self.monitor()
        return self.grab()

    def aim(self,a):
        w.guard(self.target,self.halt,self.pos)
        w.aim_at(self.target,a.pos,self.halt,min(self.delay,100))
        self.pos=a.pos

    def press(self,a):
        w.guard(self.target,self.halt,self.pos)
        self.target.click(a,self.halt)

    def start(self):
        reader=getattr(getattr(self.grab,'__self__',None),'menu_reader',None)
        choice=mapmenu.route(self.profile) if reader else None
        if not choice and not getattr(self.steps[0].effect,'map_selector',False):
            self.report('status','Запись с поля · жду карточки на открытом уровне.')
            while not (self.board(self.frame(.18)) and self.board(self.frame(.15))):
                self.halt.wait(.3)
            return
        if choice:
            self.report('status','Проверяю игру %d и ночь %d'%choice)
            while True:
                frame=self.frame(.15)
                if self.board(frame) and self.board(self.frame(.15)):return
                if mapmenu.menu_hint(frame):
                    if mapmenu.navigate(self,reader,choice):self.halt.wait(1.3)
                    else:self.halt.wait(.35)
                else:self.halt.wait(.25)
        for i,a in enumerate(self.steps[:3]):
            self.report('status','Автоплан · меню %d/3'%(i+1))
            sent=False
            began=w.clock()
            next_log=began+5
            while True:
                f=self.frame(.09)
                if self.board(f) and self.board(self.frame(.1)):
                    return
                def done(img):
                    return (tile(a,img,'green') if i==0 else
                            a.effect and a.context(img)>=.75 and a.effect.state(img)=='after')
                if done(f) and done(self.frame(.09)):
                    break
                def available(img,step=a):
                    if getattr(step.effect,'map_selector',False):
                        return tile(step,img,'white')
                    return step.eligible(img,self.threshold) or (
                        step.effect and step.context(img)>=.88 and step.effect.state(img)=='before'
                        and p.dist2(p.response(img,step.anchor),step.effect.before)<=19**2)
                if sent:
                    if i==2 or available(f,self.steps[i+1]):
                        break
                    if w.clock()-sent<2.5:
                        continue
                    sent=False
                if w.clock()>=next_log:
                    self.report('log','Меню %d · жду подтверждения %.0f с · сцена %.0f%% · цель %.0f%%'%(
                        i+1,w.clock()-began,a.context(f)*100,a.compare(f)[0]*100))
                    next_log=w.clock()+10
                # A static background can authorize a hover only. The tile
                # must still match on two post-hover frames before pressing.
                probe=i==0 and a.context(f)>=.90 and self.pos!=a.pos
                if probe or available(f) or a.can_hover(f) or a.can_probe(f,self.threshold):
                    self.aim(a)
                    if available(self.frame(.08)) and available(self.frame(.06)):
                        self.press(a)
                        sent=w.clock()
                        self.frame(.28)

    def board(self,f):
        if any(c and (c.inspect(f)[0]>.64 or c.state(f)=='after') for c in self.controls):return True
        if any(unitmemory.identify(a.source_card,f,[a.anchor[0]]) for a in self.bound.values()):return True
        centers=unitmemory.badge_centers(f)
        cards=[self.steps[i-1] for i in self.buy_indices[:5]]
        if centers and any(unitmemory.identify(card,f,centers) for card in cards):return True
        capture=getattr(self.grab,'__self__',None)
        if hasattr(capture,'region') and hasattr(capture,'target'):
            if w.clock()>=self.badge_scan:
                import autonomous
                self.badge_scan=w.clock()+1
                self.badge_slots=list(autonomous.discover(capture,lambda:w.guard(self.target,self.halt,self.pos)))
            return bool(self.badge_slots and any(unitmemory.identify(card,f,self.badge_slots) for card in cards))
        return False

    def move(self,a,key):
        return m.shifted(a,(key[0]-a.anchor[0],key[1]-a.anchor[1]),self.target.size)

    def bind(self,i,f):
        # Match the artwork twice before moving a recorded purchase to a
        # different slot. An equal price alone never identifies a unit.
        import autonomous
        card=self.steps[i-1]
        capture=getattr(self.grab,'__self__',None)
        centers=unitmemory.badge_centers(f)
        x=unitmemory.identify(card,f,centers)
        if not x and hasattr(capture,'region'):
            centers=list(autonomous.discover(capture,lambda:w.guard(self.target,self.halt,self.pos)))
            x=unitmemory.identify(card,f,centers)
        if x:
            other=self.frame(.09)
            if unitmemory.identify(card,other,centers or [x])!=x:return False
            new=autonomous.action((x,161),self.target.size)
            price=cardhud.read(capture,new.anchor)
            if price and self.board(self.frame(.09)) and cardhud.read(capture,new.anchor)==price:
                new.spend=price
                new.source_card=card
                self.bound[i]=new
                self.prices[i]=price
                self.hud_prices.add(i)
                self.next_price[i]=w.clock()+8
                self.report('log','Карточка %d → %d · цена HUD $%d · цель %s'%(
                    card.slot_x,x,price,self.steps[i].anchor))
                return True
        # A recorded control with a stable visual transition remains usable
        # if the HUD text cannot be decoded. Never substitute a different card.
        c=p.fixed_control(card,True)
        if c and (not card.portrait or x) and (not x or abs(x-card.anchor[0])<=10) and ready_card(c,f) and ready_card(c,self.frame(.08)):
            return True
        self.report('status','Ищу карточку из записи · шаг %d. Проверь набор юнитов.'%(i+1))
        self.halt.wait(.4)
        return False

    def price_check(self,i):
        capture=getattr(self.grab,'__self__',None)
        if not hasattr(capture,'region') or w.clock()<self.next_price.get(i,0):return
        anchor=self.bound.get(i,self.steps[i-1]).anchor
        w.guard(self.target,self.halt,self.pos)
        first=cardhud.read(capture,anchor)
        self.next_price[i]=w.clock()+2
        if first and self.board(self.frame(.09)) and cardhud.read(capture,anchor)==first:
            for j in self.buy_indices:
                if j==i or (j not in self.bound and i not in self.bound and abs(self.steps[j-1].anchor[0]-anchor[0])<=8):
                    self.prices[j]=first
                    if j in self.bound:self.bound[j].spend=first
                    self.hud_prices.add(j)
                    self.next_price[j]=w.clock()+8
            self.report('log','Цена HUD · карточка %d · $%d'%(i,first))
        elif i not in self.hud_prices:
            self.report('log','Цена HUD не читается · карточка %d · оценка записи %s'%(i,self.prices.get(i,'?')))

    def familiar(self,i,frame):
        step=self.steps[i]
        view=getattr(step,'map_view',None)
        if view:return p.dist2(view,p.map_view(frame))<34**2
        return hasattr(step,'context') and step.context(frame)>.88

    def scout(self,frame):
        # Yield only between complete camera motions. The generator retains
        # the best measured angle and return path for this window alone.
        if getattr(self,'scan_steps',None) is None:
            self.scan_steps=self._survey_steps(frame)
        try:
            next(self.scan_steps)
            return False
        except StopIteration as result:
            self.scan_steps=None
            return result.value
        except BaseException:
            self.scan_steps=None
            raise

    def _survey_steps(self,frame):
        cooperative=getattr(self,'cooperative',False)
        score,blocked,road=survey(frame)
        self.shift=None
        if self.buy_indices and not blocked and road:
            first=self.buy_indices[0]
            if (self.familiar(first,frame) and in_range(self.steps[first].anchor,road)
                    and self.familiar(first,self.frame(.09))):
                self.layout=road
                self.surveyed=True
                self.report('log','Ракурс совпал. Проверяю точки из записи без поворота камеры.')
                return True
            self.report('log','Сцена изменилась. Пересчитываю позиции по видимой дороге.')
        if self.turn:
            self.report('status','Обзор карты · сравниваю дорогу и препятствия')
            native=isinstance(getattr(self.grab,'__self__',None),w.Capture)
            if native and not self.zoomed:
                self.pos=self.pos or self.target.local()
                w.guard(self.target,self.halt,self.pos)
                middle=(self.target.size[0]//2,round(self.target.size[1]*.43))
                w.aim_at(self.target,middle,self.halt,90)
                self.pos=middle
                self.zoomed=True
                if ceiling(frame):
                    w.adjust_view(self.target,self.halt,self.pos,wheel=2)
                    frame=self.frame(.16)
                    if not self.board(frame):return False
                for _ in range(2):
                    w.adjust_view(self.target,self.halt,self.pos,wheel=-2)
                    after=self.frame(.17)
                    if not self.board(after):return False
                    if ceiling(after):
                        w.adjust_view(self.target,self.halt,self.pos,wheel=2)
                        frame=self.frame(.16)
                        if not self.board(frame):return False
                        break
                    moved=changed(frame,after)
                    frame=after
                    self.report('log','Отдаление · '+('кадр изменился' if moved else 'изменение не подтверждено'))
                    if not moved:break
                for _ in range(2):
                    before=survey(frame)
                    w.adjust_view(self.target,self.halt,self.pos,dy=56)
                    after=self.frame(.15)
                    if not self.board(after):return False
                    if not changed(frame,after):break
                    later=survey(after)
                    if later[1] or (len(before[2])>=18 and later[0]<before[0]*.63):
                        w.adjust_view(self.target,self.halt,self.pos,dy=-56)
                        frame=self.frame(.14)
                        break
                    frame=after
                score,blocked,road=survey(frame)
                self.report('log','Наклон сверху · точек дороги %d'%len(road))
                if cooperative:yield
            # Keep a complete overhead view when both ends remain in
            # view and useful ground is available. No blind fast path.
            if native and not blocked and road.paths and len(road.connected)>=18 and not self.buy_indices:
                second,bad,other=survey(self.frame(.09))
                if (not bad and len(other.paths)>=len(road.paths)
                        and len(other.connected & road.connected)>=.78*len(road.connected)
                        and strongholds(other,[])):
                    self.layout=other
                    self.surveyed=True
                    self.report('log','Путь подтверждён на двух кадрах. '+other.describe())
                    return True
            best=(score-200*blocked,0)
            use_drag=False
            def rotate(direction):
                if use_drag:w.adjust_view(self.target,self.halt,self.pos,dx=direction*80)
                else:w.turn_camera(self.target,self.halt,self.pos,direction*75)
            side=m.wall_side(frame) or 1
            current=0
            # Sweep both sides before buying. Never rotate with deployed units.
            for dest in (1,2,3,2,1,0,-1,-2,-3):
                old=frame
                rotate(side*(dest-current))
                current=dest
                frame=self.frame(.05)
                if not self.board(frame):return False
                if native and dest==1 and not use_drag and not changed(old,frame):
                    self.report('log','Стрелки не изменили вид. Проверяю поворот правой кнопкой.')
                    use_drag=True
                    rotate(side)
                    frame=self.frame(.14)
                    if not self.board(frame):return False
                    if not changed(old,frame):
                        self.report('log','Кадр пока не изменился. Проверю соседние ракурсы.')
                value,wall,line=survey(frame)
                self.report('log','Ракурс %d · изменение %s · границы пути %s · оценка %.0f'%(side*dest,changed(old,frame),route_ends(line),value))
                merit=value-200*wall-abs(dest)*1.5
                if merit>best[0]+2:best=merit,dest
                if cooperative and dest in (3,0,-3):yield
            # Probe farther when the entire initial arc was obstructed.
            if current and (best[0]<0 or (len(road)<10 and best[0]<64)):
                for _ in range(10):
                    rotate(-side)
                    current-=1
                    frame=self.frame(.05)
                    if not self.board(frame):return False
                    value,wall,line=survey(frame)
                    merit=value-200*wall-abs(current)
                    if merit>best[0]:best=merit,current
                    if not wall and len(line)>=40:break
                    if cooperative and current%3==0:yield
            while current!=best[1]:
                step=1 if current<best[1] else -1
                rotate(side*step)
                current+=step
                frame=self.frame(.04)
                if not self.board(frame):return False
                if cooperative and abs(current-best[1])>=2 and current%3==0:yield
            score,blocked,road=survey(frame)
            self.report('log','Обзор · выбран угол %d · точек дороги %d · оценка %.0f'%(side*current,len(road),score))
        if blocked:
            self.report('status','Поле закрыто или нет деталей. Жду обзор дороги. End — стоп.')
            if self.turn:
                rotate(-side)
            self.halt.wait(.65)
            return False
        self.layout=road
        if road.entrances or road.exits:self.report('log',road.describe())
        zones=defense_zones(road)
        if len(zones)>1:
            self.report('log','Участков для защиты · %d. Сначала прикрываю свободные пути.'%len(zones))
        self.surveyed=True
        return True

    def sector(self,i,base):
        if getattr(self,'ring',None):
            import endless
            return endless.sites(self)
        if self.shift is None:
            tracks=[self.steps[j].tracks for j in self.buy_indices]
            fit=m.tracking.shared_shift(tracks,base,lambda:w.guard(self.target,self.halt,self.pos))
            self.shift=fit[:2] if fit else (0,0)
            self.exact=bool(fit)
            self.report('log','Смещение схемы %s · %s'%(self.shift,
                ('ориентиров %d'%fit[2]) if fit else 'использую схему записи'))
        a,b=self.steps[i].anchor
        dx,dy=self.shift
        origin=(a+dx,b+dy)
        recorded=origin if self.exact else (a,b)
        occupied=[*self.units.values(),*self.unverified.values()]
        ranked=strongholds(self.layout or set(),occupied)
        live=isinstance(getattr(self.grab,'__self__',None),w.Capture)
        if live and not ranked:
            self.report('status','У дороги нет подтверждённой позиции. Проверяю обзор заново.')
            return []
        if ranked:
            high=ranked[0][0]
            options=[(value-.025*distance(pos,origin),pos) for value,pos in ranked if value>=high*.87]
            origin=max(options)[1]
            self.report('log','Позиция у дороги · %s · оценка охвата %.1f'%(origin,high))
        points=sites(origin,base,occupied,self.variant)
        if ranked:
            # Stay off the road and prioritize actual measured coverage.
            nearby=[q for _,q in ranked if distance(q,origin)<=29]
            # If a prop blocks the preferred bend, move to another
            # high-coverage bend before testing finer local offsets.
            alternatives=[]
            for score,q in ranked:
                if score<high*.58:break
                if distance(q,origin)>28 and all(distance(q,u)>14 for u in alternatives):
                    alternatives.append(q)
                    if len(alternatives)==5:break
            points=list(dict.fromkeys([origin]+nearby[:5]+alternatives+points))
            points=[q for q in points if in_range(q,self.layout)]
        if (ranked and (self.exact or self.familiar(i,base))
                and 24<=recorded[0]<=296 and 44<=recorded[1]<=126
                and all(distance(recorded,q)>10 for q in occupied)
                and in_range(recorded,self.layout)):
            points=[recorded]+[q for q in points if q!=recorded]
            self.report('log','Проверяю исходную позицию %s перед автоподбором.'%(recorded,))
        if not points and live:return []
        if not points:
            points=[q for _,q in ranked] or sites((max(30,min(290,a)),max(48,min(118,b))),base,occupied,self.variant)
            if not points:return []
        points=prioritize(points,self.layout,occupied)
        self.report('log','Сектор %d · центр %s · приоритет %s · цена %s'%(
            i+1,origin,points[0],self.prices.get(i,'неизвестна')))
        return points

    def card_control(self,card):
        return p.fixed_control(card,True)

    def preview(self,f,base,q):
        if silhouette(f,base,q):return True
        capture=getattr(self.grab,'__self__',None)
        if not hasattr(capture,'region') or not hasattr(capture,'target'):return False
        # A zoomed-out figure may occupy only two thumbnail pixels. Check
        # the original capture near the cursor and require a vertical shape.
        width,height=self.target.size
        x,y=self.pos
        unit=max(2,min(12,height//180))
        left,top=x-3*unit,y-6*unit
        if left<0 or top<0 or x+3*unit>width or y+unit>height:return False
        raw=capture.region(left,top,6*unit,7*unit)
        green=set()
        red=0
        for row in range(7*unit):
            for col in range(6*unit):
                k=4*(row*6*unit+col)
                b,g,r=raw[k:k+3]
                if r>105 and max(g,b)<.35*r:red+=1
                if g>80 and max(r,b)<.36*g:green.add((col,row))
        if red>=unit*unit or len(green)<unit*unit:return False
        if len({v for u,v in green})<unit*2:return False
        old=p.response(base,q)
        if sum(m.green(old,3*(y*32+x)) for y in range(3,11) for x in range(13,20))>3:return False
        return sum(abs(u-3*unit)<=unit and v>=4*unit for u,v in green)>=unit

    def manual_preview(self,f):
        # Placed is also a hover counter. A real selection must produce
        # a moving red or green ghost, away from the card and the HUD.
        if not m.placement_label(f):return False
        if self.pending:return True
        from types import SimpleNamespace
        for x,y in ((93,76),(225,76)):
            self.aim(SimpleNamespace(pos=(round(x*self.target.size[0]/320),round(y*self.target.size[1]/180))))
            other=self.frame(.17)
            if not m.placement_label(other):return False
            if self.preview(other,f,(x,y)):return True
            a,b=p.response(f,(x,y)),p.response(other,(x,y))
            if sum(b[k+2]>90 and b[k+2]>max(b[k],b[k+1])*1.6 and b[k+2]>a[k+2]+36
                   for row in range(1,11) for col in range(12,21)
                   for k in [3*(row*32+col)])>=4:return True
            f=other
        return False

    def blocked_site(self,q):
        now=w.clock()
        self.rejected={a:t for a,t in self.rejected.items() if t>now}
        # Multiple separate red previews near the bottom can indicate a
        # camera obstruction. Temporarily prefer higher candidates.
        if q[1]>=108 and sum(y>=108 and t>now+2 for (x,y),t in self.rejected.items())>=3:
            return True
        return any(distance(q,a)<8 for a in self.rejected)

    def reject_preview(self,q,base,f):
        # Compare against the pre-selection image so red roads and scenery
        # are not mistaken for rejected previews.
        a,b=p.response(base,q),p.response(f,q)
        red=sum(b[j+2]>85 and b[j+2]>max(b[j],b[j+1])*1.6 and b[j+2]>a[j+2]+36
                for y in range(1,11) for x in range(12,21) for j in [3*(32*y+x)])
        self.rejected[q]=w.clock()+(12 if red>=3 else 2)

    def capped(self,x):
        return any(abs(x-u)<=5 and until>w.clock() for u,until in self.full_until.items())

    def at_limit(self,card,hovered=False):
        x=card.anchor[0]
        if self.capped(x):return True
        cap=getattr(self.grab,'__self__',None)
        if not hasattr(cap,'region'):return False
        if not hovered:
            if self.probe_due.get(x,0)>w.clock():return False
            self.aim(card)
            self.frame(.18)
        self.probe_due[x]=w.clock()+6
        first=placed.read(cap)
        if not first:
            self.frame(.12)
            first=placed.read(cap)
        if not first:return False
        self.frame(.11)
        if placed.read(cap)!=first:return False
        count,limit=first
        self.report('log','Карточка %d · Placed %d/%d'%(x,count,limit))
        self.counters[x]=first
        if count<limit:return False
        self.full_until[x]=float('inf')
        self.report('status','Лимит %d/%d · проверяю другие карточки.'%(count,limit))
        return True

    def skip_full(self,i):
        self.skipped_full=True
        self.queue=[g for g in self.queue if g.index!=i and g.parent!=i]
        self.rounds=0

    def continue_deck(self):
        # The demonstration has no more usable purchases. Keep the actual
        # positions and upgrade receipts, then inspect the remaining deck.
        import autonomous
        cap=self.grab.__self__
        game=autonomous.Game(self.target,cap,self.halt,self.report,self.delay,
                             self.turn,self.unlimited,self.monitor)
        game.steps=list(self.steps)
        for key in ('units','unverified','layout','surveyed','level','full_until','counters',
                    'preferred','pos','speed_done','prices','rejected','blocked_up'):
            setattr(game,key,getattr(self,key))
        game.route=mapmenu.route(self.profile)
        game.reader=getattr(cap,'menu_reader',None)
        game.history=[self.bound.get(i,self.steps[i-1]).anchor[0] for i in self.units]
        self.report('log','План достиг лимита. Проверяю оставшиеся карточки и улучшения.')
        try:game.run()
        except autonomous.NewRound:raise mapmenu.Returned()

    def buy(self,i):
        self.limit_hit=False
        card,a=self.steps[i-1:i+1]
        if i in self.bound:
            import autonomous
            card=self.bound[i]
            self.capture=self.grab.__self__
            control=autonomous.Control(self,card)
        else:
            control=self.card_control(card)
        if not control:return False
        if self.pending is None:
            base=self.frame()
            if p.side_panel(base,(253,128),after=True) or self.manual_preview(base):
                return False
            self.counters.pop(card.anchor[0],None)
            self.aim(card)
            base=self.frame(.22)
            if self.at_limit(card,hovered=True):
                self.limit_hit=True
                return False
            base=self.frame()
            if not ready_card(control,base) or not ready_card(control,self.frame(.06)):
                return False
            if ceiling(base) and not self.units and not self.unverified:
                self.surveyed=False
                self.zoomed=False
                self.report('status','Обзор перекрыт сверху. Проверяю камеру перед покупкой.')
                return False
            if self.ring and not self.units and not self.unverified:
                import endless
                if not endless.verify(self,base):
                    self.report('log','Выход сместился или дорога не видна. Повторяю обзор до покупки.')
                    self.ring=None
                    self.surveyed=False
                    self.layout=None
                    return False
                self.report('log','Перед покупкой подтверждены выход и дорога · %s'%(self.exit_gate,))
            self.candidates=self.sector(i,base)
            if not self.candidates:
                if not self.ring:self.layout=road_map(base)
                if not self.units and not self.unverified:
                    self.surveyed=False
                self.report('status','Сектор занят. Повторно проверяю поле.')
                return False
            if not ready_card(control,self.frame(.04)):
                return False
            self.press(card)
            self.pending=i,base
            self.frame(.18)
            # Some cards display Placed only after selection. Never use
            # the previous slot's hover reading for this placement.
            if card.anchor[0] not in self.counters and self.at_limit(card,hovered=True):
                self.pending=None
                self.limit_hit=True
                return False
        _,base=self.pending
        if self.receipt is not None:
            return self.settle(i,base)
        candidates=self.candidates
        n=self.attempt.get(i,0)
        if (not self.ring and n and n%12==0 and self.turn and not self.units and not self.unverified
                and self.rezoom<2 and isinstance(getattr(self.grab,'__self__',None),w.Capture)):
            self.rezoom+=1
            self.rejected.clear()
            w.adjust_view(self.target,self.halt,self.pos,wheel=2)
            fresh=self.frame(.2)
            self.report('log','Не вижу силуэт · приближаю камеру и проверяю дорогу заново.')
            self.layout=road_map(fresh)
            self.shift=None
            self.candidates=self.sector(i,fresh)
            if not self.candidates:
                # The old coordinates no longer belong to this camera.
                self.report('log','После приближения дорога потеряна. Возвращаю масштаб.')
                w.adjust_view(self.target,self.halt,self.pos,wheel=-2)
                fresh=self.frame(.24)
                self.layout=road_map(fresh)
                self.candidates=self.sector(i,fresh)
                self.rezoom=2
            self.pending=i,fresh
            self.attempt[i]=0
            return False
        if not candidates:
            fresh=self.frame(.35)
            self.layout=road_map(fresh)
            self.candidates=self.sector(i,fresh)
            self.pending=i,fresh
            if self.turn and not self.candidates and not self.units and not self.unverified and isinstance(getattr(self.grab,'__self__',None),w.Capture):
                self.rejected.clear()
                self.shift=None
                w.turn_camera(self.target,self.halt,self.pos,55)
            if not self.candidates and not self.unlimited:
                raise w.Stalled('Дорога не распознана после изменения масштаба.')
            return False
        if not self.ring and n and n%24==0:
            # Diversify after repeated blocked previews, using only road-adjacent sites.
            occupied=[*self.units.values(),*self.unverified.values()]
            more=[q for _,q in strongholds(self.layout or set(),occupied) if q not in candidates]
            if not more:
                ox,oy=candidates[0]
                more=[(x,y) for x in range(max(20,ox-42),min(301,ox+43),6)
                      for y in range(max(45,oy-31),min(125,oy+32),5)
                      if (x,y) not in candidates and not (143<x<178 and y>=82)
                      and all(distance((x,y),u)>=13 for u in occupied)
                      and (not self.layout or in_range((x,y),self.layout))]
                more.sort(key=lambda q:distance(q,(ox,oy)))
            if more:
                candidates[:]=prioritize(more+candidates,self.layout,occupied)
                offset=n%len(candidates)
                if offset:candidates[:]=candidates[-offset:]+candidates[:-offset]
                self.report('log','Повтор установки %d · новых точек %d'%(i+1,len(more)))
        moved=False
        batch=getattr(self,'probe_batch',12)
        for k in range(n,n+batch):
            slot=k%len(candidates)
            if self.layout:
                choice=next((j for offset in range(len(candidates))
                             for j in [(slot+offset)%len(candidates)]
                             if (self.ring or in_range(candidates[j],self.layout)) and not self.blocked_site(candidates[j])),None)
                if choice is None:
                    self.attempt[i]=n+batch
                    break
                candidates[slot],candidates[choice]=candidates[choice],candidates[slot]
            q=candidates[slot]
            moved=True
            spot=self.move(a,q)
            self.aim(spot)
            f=self.frame(.10)
            self.attempt[i]=k+1
            if (k+1)%24==0:
                self.report('log','Установка %d · проверено точек %d · последняя %s'%(i+1,k+1,q))
            def active(img):
                return m.placement_label(img) or control.state(img)=='after'
            if k>n and not active(f) and not self.preview(f,base,q) and not active(self.frame(.08)):
                if not active(self.frame(.12)):
                    self.pending=None
                return False
            if not self.preview(f,base,q):
                if self.layout:self.reject_preview(q,base,f)
                continue
            cash=w.balance(self.grab)
            marker=w.native_base(self.grab,spot.pos)
            f=self.frame(.07)
            if not active(f) or not self.preview(f,base,q):
                continue
            # Keep this across focus loss. Never send another purchase until
            # the previous click has been reconciled with the board.
            self.receipt=(q,spot.pos,cash,marker)
            self.proof=None
            self.checks=0
            self.press(spot)
            self.report('log','Покупка %d · точка %s, баланс %s'%(i+1,q,cash))
            return self.settle(i,base)
        if not moved and self.layout:
            # Do not spin over the same rejected neighborhood. Survey the
            # current field, keeping the pending card and receipt intact.
            fresh=self.frame(.35)
            new=None if self.ring else road_map(fresh)
            if new:
                self.layout=new
                self.candidates=self.sector(i,fresh)
            self.report('status','Участок недоступен. Проверяю другие места вдоль дороги.')
        return False

    def settle(self,i,base):
        q,pos,cash,marker=self.receipt
        clear=confirmed=active=0
        for tick in range(18):
            f=self.frame(.12)
            label=m.placement_label(f)
            preview=label or (self.pos==pos and self.preview(f,base,q))
            active=active+1 if preview else 0
            clear=clear+1 if not preview and self.board(f) else 0
            now=w.balance(self.grab)
            paid=cash is not None and now is not None and now<cash
            star=not marker and bool(w.native_base(self.grab,pos))
            confirmed=confirmed+1 if paid or star else 0
            if confirmed>=2:
                self.proof='списание' if paid else 'метка'
            if self.proof and (clear>=2 or (tick>=5 and not label and self.board(f) and confirmed>=3)):
                self.units[i]=q
                x=self.bound.get(i,self.steps[i-1]).anchor[0]
                counter=self.counters.pop(x,None)
                if counter and counter[0]+1==counter[1]:
                    self.full_until[x]=float('inf')
                    self.report('log','Карточка %d · Placed %d/%d после подтверждённой установки'%(x,counter[1],counter[1]))
                self.pending=self.receipt=None
                self.report('log','Установка %d подтверждена · %s'%(i+1,self.proof))
                return True
        if clear>=3:
            if not self.proof:
                # Check the site before repeating a missing debit. A visible
                # unit panel vetoes the retry even if income hid the purchase.
                for dy in (6,2,10):
                    point=self.move(self.steps[i],(q[0],q[1]-dy))
                    self.aim(point)
                    f=self.frame(.09)
                    if not self.board(f) or m.placement_label(f):return False
                    if p.side_panel(f,(253,128),after=True):break
                    self.press(point)
                    if p.side_panel(self.frame(.24),(253,128),after=True):break
                else:
                    if now is not None and cash is not None and now>=cash and w.balance(self.grab)==now and self.board(self.frame(.1)):
                        self.pending=self.receipt=None
                        self.report('log','Установка %d · нет списания и панели, повторю в другом месте.'%(i+1))
                        return False
                if p.side_panel(self.frame(),(253,128),after=True):self.close()
            self.unverified[i]=q
            self.pending=self.receipt=None
            self.report('log','%d · покупка неясна. Место сохранено для проверки по панели.'%(i+1))
            return True
        if active>=3 and not self.proof and not confirmed:
            self.receipt=None
            self.report('log','Установка %d отклонена · ищу другую точку.'%(i+1))
        else:
            self.checks+=1
            if self.checks%4==1:
                self.report('log','Установка %d · жду возврата поля, клик не повторяю.'%(i+1))
            if not self.unlimited and self.checks>=3:
                raise w.Stalled('Результат установки неясен. Повторный клик отменён.')
        return False

    def close(self):
        def visible(f):
            if not p.side_panel(f,(253,128),after=True):
                return False
            return sum(min(f[k:k+3])>155 for y in range(49,58) for x in range(304,313)
                       for k in [4*(320*y+x)])>=5
        if not visible(self.frame()):
            return False
        a=self.move(self.steps[0],(308,53))
        self.aim(a)
        if visible(self.frame(.08)):
            self.press(a)
            if not p.side_panel(self.frame(.24),(253,128),after=True):
                self.panel=None
                return True
        return False

    def upgrade(self,g):
        a=self.steps[g.index]
        key=self.units.get(g.parent) or self.unverified.get(g.parent)
        if not key:
            return False
        f=self.frame()
        if not p.side_panel(f,a.anchor,after=True):
            self.panel=None
            x,y=key
            for dy in (9,5,13):
                select=self.move(a,(x,y-dy))
                self.aim(select)
                f=self.frame(.08)
                if not self.board(f) or self.manual_preview(f):
                    return False
                if self.pos!=select.pos:self.aim(select)
                if p.side_panel(f,a.anchor,after=True):
                    break
                self.press(select)
                f=self.frame(.30)
                if p.side_panel(f,a.anchor,after=True):
                    self.panel=g.parent
                    break
        if self.panel!=g.parent:
            self.close()
            return False
        def read(img,after=False):
            panel=p.side_panel(img,a.anchor,after=after)
            if not panel:return None
            native=a.side_reader(img,a.anchor,after=after) if a.side_reader else None
            if p.old_side_title_matches(a.side,panel):
                return native or p.side_title(panel)
            # A different unit may occupy this card in a new loadout. Trust
            # only our confirmed placement, selected by this match, with a
            # readable native name and level rechecked before the green click.
            if native and self.panel==g.parent and g.parent in self.units:
                return native
            return None
        title=read(f) or read(self.frame(.16))
        if not title:
            self.report('log','Название или уровень не совпали с записью.')
            self.close()
            return False
        if g.parent in self.unverified:
            if not p.same_upgrade_title(title,read(self.frame(.14))):
                return False
            self.units[g.parent]=self.unverified.pop(g.parent)
            self.report('log','Установка %d подтверждена по панели юнита.'%(g.parent+1))
        sent=self.upgrade_sent.get(g.index)
        if sent and p.same_upgrade_title(sent,title,1):
            if not p.same_upgrade_title(title,read(self.frame(.14))):
                return False
            self.level[g.parent]=title
            del self.upgrade_sent[g.index]
            self.report('log','Прокачка подтверждена после задержки · уровень %d'%title[1])
            return True
        prev=self.level.get(g.parent)
        if prev and not p.same_upgrade_title(prev,title):
            self.close()
            return False
        if not battlehud.allow_upgrade(self):
            self.close()
            return False
        a=self.move(a,(253,127))
        self.aim(a)
        if not p.same_upgrade_title(title,read(self.frame(.12))):
            return False
        self.upgrade_sent[g.index]=title
        self.level[g.parent]=title
        self.press(a)
        self.report('log','Нажал зелёное улучшение · установка %d · уровень %d'%(g.parent+1,title[1]))
        for _ in range(12):
            new=read(self.frame(.13),True)
            if p.same_upgrade_title(title,new,1) and p.same_upgrade_title(new,read(self.frame(.1),True)):
                self.upgrade_sent.pop(g.index,None)
                self.level[g.parent]=new
                self.report('log','Прокачка · установка %d, уровень %d'%(g.parent+1,new[1]))
                return True
        # The server may reject a purchase when the price exceeds the balance.
        # Retry only on the same level. Never blindly click through a title change.
        self.level[g.parent]=title
        return False

    def extras(self,cash,all_full=False):
        """Spend surplus only after required placements, on units observed in this run."""
        if self.pending or cash is None or any(g.kind=='buy' for g in self.queue):
            return False
        costs=sorted(self.prices.values())
        threshold=costs[len(costs)//2] if costs else 1
        if cash<(1 if all_full else threshold) or w.clock()<self.next_extra:return False
        ids=list(dict.fromkeys(self.preferred+list(self.units)+list(self.unverified)))
        ids=[i for i in ids if i in self.units or i in self.unverified]
        if not ids:return False
        self.next_extra=w.clock()+2
        for offset in range(len(ids)):
            parent=ids[(self.extra_cursor+offset)%len(ids)]
            if self.blocked_up.get(parent,0)>w.clock():continue
            self.extra_cursor=(self.extra_cursor+offset+1)%len(ids)
            self.blocked_up[parent]=w.clock()+12
            self.report('log','Проверяю улучшение · установка %d · баланс %d'%(parent+1,cash))
            if self.extra_upgrade(parent):
                self.extra_count+=1
                self.blocked_up[parent]=w.clock()+3
                self.report('log','Подтверждена дополнительная прокачка · установка %d'%(parent+1))
            else:
                self.report('log','Установка %d недоступна для улучшения. Проверю следующую.'%(parent+1))
            self.close()
            return True
        return False

    def panel_upgrade(self,parent,template,capture,key):
        # Only for extra upgrades at already tracked positions. Never
        # complete a recorded level goal without the normal level reader.
        if self.pending or self.receipt or self.panel!=parent:return False
        def snapshot(delay):
            return battlehud.offer(capture,self.frame(delay),key)
        before=snapshot(.12)
        if not before or before!=snapshot(.12):
            self.blocked_up[parent]=w.clock()+45
            self.report('log','Нет стабильной зелёной цены. Повторная проверка через 45 с.')
            return False
        action=self.move(template,key)
        self.aim(action)
        hover=snapshot(.17)
        if not hover or before[:2]!=hover[:2]:return False
        cash=w.balance(self.grab)
        if cash is None or cash<=0 or (before[2] and before[2]>cash):return False
        if snapshot(.1)!=hover:return False
        self.press(action)
        self.report('log','Нажал улучшение по зелёной цене · установка %d'%(parent+1))
        for _ in range(10):
            panel=p.side_panel(self.frame(.15),key,after=True)
            if not panel:continue
            if (panel[0]!=before[0][0] and panel[1]!=before[0][1]
                    and panel==p.side_panel(self.frame(.14),key,after=True)):
                self.level.pop(parent,None)
                return True
        self.blocked_up[parent]=w.clock()+25
        self.report('log','Изменение панели не подтверждено. Перехожу к следующему юниту.')
        return False

    def extra_upgrade(self,parent):
        capture=getattr(self.grab,'__self__',None)
        key=(253,127)
        x,y=self.units.get(parent) or self.unverified[parent]
        template=self.steps[parent]
        def read(f,after=False):
            panel=p.side_panel(f,key,after=after)
            if not panel:return None
            if hasattr(capture,'region'):
                title=w.read_side_title(capture,f,key,after=after)
                if title:return title
            return p.side_title(panel)
        if p.side_panel(self.frame(),key,after=True):
            if not self.close():return False
        probes=[(0,5),(0,9),(0,2),(-3,6),(3,6)]
        expanded=getattr(self,'expanded_targets',None)
        if expanded is not None and parent in expanded:
            probes.extend([(0,13),(-6,5),(6,5),(-4,10),(4,10)])
        for dx,dy in probes:
            if not (16<=x+dx<304 and 31<=y-dy<135):continue
            target=self.move(template,(x+dx,y-dy))
            self.aim(target)
            f=self.frame(.08)
            if not self.board(f) or self.manual_preview(f):return False
            if self.pos!=target.pos:self.aim(target)
            if p.side_panel(f,key,after=True):return False
            self.press(target)
            f=self.frame(.28)
            if p.side_panel(f,key,after=True):
                self.panel=parent
                break
        else:
            if expanded is not None:expanded.add(parent)
            return False
        if expanded is not None:expanded.discard(parent)
        title=read(f) or read(self.frame(.16))
        if not title:
            return self.panel_upgrade(parent,template,capture,key)
        prior=self.level.get(parent)
        if prior and not p.same_upgrade_name(title[0],prior[0]):return False
        if not battlehud.allow_upgrade(self):return False
        action=self.move(template,key)
        self.aim(action)
        if not p.same_upgrade_title(title,read(self.frame(.15))):return False
        amount=w.balance(self.grab)
        for _ in range(2):
            if amount is not None:break
            if not p.same_upgrade_title(title,read(self.frame(.15))):return False
            amount=w.balance(self.grab)
        if amount is None or amount<=0:return False
        # Only the green upgrade button; the adjacent target/sell buttons
        # are outside the allowed zone. Server refusal never advances a goal.
        if not p.same_upgrade_title(title,read(self.frame(.1))):return False
        self.press(action)
        self.report('log','Нажал зелёное улучшение · установка %d · уровень %d'%(parent+1,title[1]))
        for _ in range(13):
            new=read(self.frame(.14),True)
            if p.same_upgrade_title(title,new,1) and p.same_upgrade_title(new,read(self.frame(.12),True)):
                self.level[parent]=new
                self.units[parent]=(x,y)
                self.unverified.pop(parent,None)
                g=next((g for g in self.queue if g.kind=='upgrade' and g.parent==parent),None)
                if g:
                    self.queue.remove(g)
                    self.upgrade_sent.pop(g.index,None)
                return True
        return False

    def choose(self,cash):
        if self.pending:
            return next(g for g in self.queue if g.index==self.pending[0])
        for g in self.queue:
            if g.kind=='buy':
                cost=self.prices.get(g.index)
                if cash is not None and cost and cash<cost:
                    return None
                if self.last_buy is not None and (not cost or cash is None):
                    # Only use the demonstrated saving interval when money
                    # cannot be compared. Never accelerate expensive waves
                    # simply because their HUD was unreadable.
                    gap=self.steps[g.index].t-self.steps[self.last_buy].t
                    if w.clock()-self.last_buy_at<min(35,max(0,gap*.75)):
                        return None
            if g.kind=='upgrade' and g.parent not in self.units and g.parent not in self.unverified:
                continue
            return g
        return None

    def run(self):
        self.controls=[p.fixed_control(self.steps[g.index-1],True) for g in self.queue if g.kind=='buy']
        self.report('log','Автоплан 2.6 · установок %d, улучшений %d. Порядок покупок и секторы из записи.'%
                    (len(self.controls),sum(g.kind=='upgrade' for g in self.queue)))
        started=False
        live=self.monitor is not None and isinstance(getattr(self.grab,'__self__',None),w.Capture)
        while self.queue or live:
            try:
                if not started:
                    self.start()
                    started=True
                f=self.frame(.12)
                if live and self.surveyed and mapmenu.menu_hint(f):
                    reader=getattr(self.grab.__self__,'menu_reader',None)
                    if reader and mapmenu.inspect(reader.grab(),mapmenu.route(self.profile)):
                        raise mapmenu.Returned()
                if not self.board(f) and not self.pending and not p.side_panel(f,(253,128),after=True):
                    if tile(self.steps[0],f,'white') and not self.units and not self.unverified:
                        started=False
                    self.report('status','Жду игровое поле и карточки')
                    self.halt.wait(.4)
                    continue
                if not self.surveyed:
                    if not self.scout(f):continue
                    if len(self.layout)<10:
                        self.report('log','Контур дороги не распознан. Нужен повторный обзор.')
                    f=self.frame(.06)
                    if not self.board(f):continue
                if live:
                    battlehud.change(self)
                if not self.queue:
                    if self.skipped_full:return self.continue_deck()
                    if not self.extras(w.balance(self.grab)):
                        self.halt.wait(.45)
                    continue
                next_goal=next((g for g in self.queue if g.kind!='upgrade' or g.parent in self.units or g.parent in self.unverified),None)
                if live and not self.pending and next_goal and next_goal.kind=='buy':
                    if p.side_panel(f,(253,128),after=True):
                        self.close()
                        continue
                    idx=next_goal.index
                    if idx in self.bound and unitmemory.identify(self.steps[idx-1],f,[self.bound[idx].anchor[0]]) is None:
                        del self.bound[idx]
                    if idx not in self.bound and not self.bind(idx,f):continue
                if not self.pending and next_goal and next_goal.kind=='buy':
                    self.price_check(next_goal.index)
                cash=w.balance(self.grab)
                g=self.choose(cash)
                if live and not g and next_goal and next_goal.kind=='buy' and not self.pending:
                    idx=next_goal.index
                    if self.at_limit(self.bound.get(idx,self.steps[idx-1])):
                        self.skip_full(idx)
                        continue
                if live and g and g.kind=='upgrade' and self.failures.get(g.parent,0)>=2 and not any(j.kind=='buy' for j in self.queue):
                    if self.extras(cash):continue
                    if not any(j.kind=='buy' for j in self.queue) and self.blocked_up.get(g.parent,0)>w.clock():
                        self.halt.wait(.35)
                        continue
                if not g:
                    if all(j.kind=='upgrade' and j.parent not in self.units and j.parent not in self.unverified for j in self.queue):
                        self.report('log','Нет подтверждённых целей оставшихся улучшений.')
                        break
                    waiting=next(j for j in self.queue if j.kind=='buy')
                    self.report('status','Коплю на шаг %d · баланс %s из %s'%(waiting.index+1,cash if cash is not None else '?',self.prices.get(waiting.index,'?')))
                    self.halt.wait(.32)
                    continue
                if g.kind!='upgrade' and p.side_panel(f,(253,128),after=True):
                    self.close()
                    continue
                self.report('status','Автоплан · %s · действие %d · осталось %d'%(
                    {'buy':'установка','upgrade':'улучшение','speed':'скорость'}[g.kind],g.index+1,len(self.queue)))
                if g.kind=='speed':
                    a=self.steps[g.index]
                    c=p.fixed_control(a,False)
                    if not live and c and c.state(f)=='before':
                        self.aim(a)
                        if c.state(self.frame(.12))=='before':
                            self.press(a)
                    ok=True
                elif g.kind=='buy':
                    ok=self.buy(g.index)
                    if self.limit_hit:
                        self.skip_full(g.index)
                        continue
                else:
                    ok=self.upgrade(g)
                    self.failures[g.parent]=0 if ok else self.failures.get(g.parent,0)+1
                    if not ok and self.failures[g.parent]==2:
                        self.blocked_up[g.parent]=w.clock()+10
                        self.report('log','Не подтверждена прокачка установки %d. Ищу доступные цели.'%(g.parent+1))
                if ok:
                    if g.kind=='buy':
                        self.last_buy=g.index
                        self.last_buy_at=w.clock()
                    self.queue.remove(g)
                    self.rounds=0
                elif not self.pending:
                    # Never skip an early defender to try a later expensive card.
                    if g.kind=='upgrade':
                        group=[j for j in self.queue if j.parent==g.parent]
                        self.queue=[j for j in self.queue if j not in group]+group
                    self.rounds+=1
                    if not self.unlimited and self.rounds>=3*len(self.queue):
                        raise w.Stalled('Автоплан · цели не подтвердились за три обхода.')
                    self.halt.wait(.55)
                elif not self.unlimited and not self.receipt and self.attempt.get(g.index,0)>=36:
                    raise w.Stalled('Автоплан · свободное место не найдено за 36 проверок.')
            except w.FocusLost:
                w.wait_focus(self.target,self.halt,self.report)
                self.pos=None
        self.report('log','Подтверждено установок %d. Ожидаю результат игры.'%len(self.units))
        if self.monitor:
            raise w.Stalled('План исчерпан. Проверяю экран результата.')
        return 'Действия закончены. Победа не проверена.'
