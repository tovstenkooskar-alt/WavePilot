"""Screen-only Night 1 reader for the demonstrated 1920 x 1080 layout."""
import json
import time
from pathlib import Path
from types import SimpleNamespace

MODEL=json.loads(Path(__file__).with_name('hud.json').read_text(encoding='ascii'))
DIGITS={k:tuple(int(n,16) for n in values) for k,values in MODEL['digits'].items()}
PRICES=[int(n,16) for n in MODEL['prices']]
LEVELS=[int(n,16) for n in MODEL['levels']]
NAME=int(MODEL['name'],16)
CARDS=int(MODEL['bar'],16)
COST=(0,1800,3000,5000,0)
# Preselect the second card early, but never place it below its full price.
# Keep an upgrade reserve for the last two placements, as demonstrated.
FUNDS=(500,1000,4800,2450)
PLACE_AT=(500,1200,5000,2700)
TOWERS=((1332,430),(1169,357),(1073,367),(970,369))
SLOTS=((1231,965),(1093,965))
SPEED=(66,855)
UPGRADE=(1516,772)


def green(b,g,r):
    return g>110 and g-r>60 and g-b>50


def pixel(img,x,y):
    n=(y*320+x)*4
    return img[n:n+3]


def mask(img,width,xs,ys,condition):
    value=0
    for y in ys:
        for x in xs:
            i=(width*y+x)*4
            value=(value<<1)|condition(img[i],img[i+1],img[i+2])
    return value<<((-len(xs)*len(ys))%8)


def money(cash):
    # Each character has the same pitch, including the dollar sign and comma.
    rows=[sum(1<<x for x in range(154) if green(*cash[(y*300+x+73)*4:(y*300+x+73)*4+3]))
          for y in range(19,37)]
    def glyph(x):
        value=0
        for row in rows:
            value=(value<<18)|((row>>x)&0x3ffff)
        return value<<4
    def distance(k,c):
        return min((a^c).bit_count() for a in DIGITS[k])
    candidates=[]
    for pattern in ('$#,###','$###','$##','$#','$##,###'):
        xx=[round(76.5+(i-(len(pattern)-1)/2)*19.5)-9 for i in range(len(pattern))]
        score=distance('$',glyph(xx[0]))
        if score<=67:
            candidates.append((score,pattern,xx))
    if not candidates:
        return None
    _,pattern,xx=min(candidates)
    tokens=''
    for k,x in zip(pattern[1:],xx[1:]):
        v=glyph(x)
        if k==',':
            if distance(',',v)>42:
                return None
            continue
        ranking=sorted((distance(str(i),v),str(i)) for i in range(10))
        if ranking[0][0]>68 or ranking[1][0]-ranking[0][0]<6:
            return None
        tokens+=ranking[0][1]
    return int(tokens) if tokens and (len(tokens)==1 or tokens[0]!='0') else None


def _glyph_box(points):
    xs,ys=zip(*points)
    return min(xs),max(xs),min(ys),max(ys)


def _glyph_mask(points,cols=14,rows=18):
    x0,x1,y0,y1=_glyph_box(points)
    return sum(1<<(y*cols+x) for y in range(rows) for x in range(cols)
               if (x0+(2*x+1)*(x1-x0+1)//(2*cols),
                   y0+(2*y+1)*(y1-y0+1)//(2*rows)) in points)


def _legacy_glyph(value):
    value>>=4
    return {(x,y) for y in range(18) for x in range(18) if value>>((17-y)*18+x)&1}


_RESPONSIVE_DIGITS={name:tuple(_glyph_mask(_legacy_glyph(d)) for d in glyphs)
                    for name,glyphs in DIGITS.items()}


def money_responsive(cash,width,height):
    """Read one central green dollar amount despite viewport UI scaling."""
    if not (32<=width<=320 and 24<=height<=180 and len(cash)==4*width*height):
        return None
    cols={}
    for y in range(height):
        for x in range(width):
            at=4*(y*width+x)
            if green(*cash[at:at+3]):
                cols.setdefault(x,set()).add(y)
    return _amount(cols,width,height)


def hud_amount(cash,width,height):
    """Retry using the hue of the outlined HUD ink, excluding green scenery."""
    if len(cash)!=width*height*4 or not 32<=width<=320 or not 24<=height<=180:return
    cols={}
    for y in range(round(height*.28),round(height*.84)):
        for x in range(width):
            i=(y*width+x)*4
            b,g,r=cash[i:i+3]
            if g>110 and r*6<g and abs(4*b-g)<max(30,g*.25):
                cols.setdefault(x,set()).add(y)
    # Anchor the span on the dollar sign and its opposite edge. Keep
    # every column between them, including the comma and faint digits.
    values=set()
    for left in sorted(cols):
        if left>=width*.46:break
        if left-1 in cols:continue
        right=width-1-left
        pad=max(2,round(height*.055))
        line={x:ys for x,ys in cols.items() if left<=x<=right+pad}
        if not line or abs(max(line)-right)>pad:continue
        amount=_amount(line,width,height)
        if amount is not None:values.add(amount)
    if len(values)==1:return values.pop()


def _amount(cols,width,height):
    if not cols:
        return None
    xs=sorted(cols)
    if (xs[0]<2 or xs[-1]>=width-2 or not .42*width<(xs[0]+xs[-1])/2<.58*width):
        return None
    groups=[]
    for x in xs:
        if not groups or groups[-1][-1]+1<x:
            groups.append([])
        groups[-1].append(x)
    if not 2<=len(groups)<=8:
        return None
    marks=[{(x,y) for x in group for y in cols[x]} for group in groups]
    boundaries=[_glyph_box(m) for m in marks]
    main=boundaries[0]
    h=main[3]-main[2]+1
    if not (.25*height<=h<=.56*height and .34*height<=(main[2]+main[3])/2<=.68*height):
        return None
    options=[]
    for i,(m,(l,r,t,b)) in enumerate(zip(marks,boundaries)):
        w,hh=r-l+1,b-t+1
        if w<max(2,.25*h) or w>1.36*h:
            return None
        shape=_glyph_mask(m)
        if i==0:
            chars='$'
        elif hh<=.60*h and t>=main[2]+.45*h and abs(b-main[3])<=.29*h:
            chars=','
        elif abs(t-main[2])<=.20*h and abs(b-main[3])<=.20*h:
            chars='0123456789'
        else:
            return None
        ranked=sorted((min((shape^ref).bit_count() for ref in _RESPONSIVE_DIGITS[c]),c)
                      for c in chars)
        best,ch=ranked[0]
        if best>{'$':48,',':58}.get(ch,42) or (len(ranked)>1 and ranked[1][0]-best<16):
            return None
        options.append(ch)
    tokens=''.join(options[1:])
    if ',' in tokens:
        parts=tokens.split(',')
        if len(parts)!=2 or not 1<=len(parts[0])<=3 or len(parts[1])!=3:
            return None
        tokens=''.join(parts)
    if not 1<=len(tokens)<=6 or (len(tokens)>1 and tokens[0]=='0'):
        return None
    return int(tokens)


def aligned_amount(raw,width,height):
    """Fixed character pitch separates touching digits on smaller windows."""
    if len(raw)!=4*width*height:return
    # Use the dollar ink hue to avoid picking up the health bar and scenery.
    ink={}
    for y in range(round(height*.16),height):
        for x in range(width):
            i=(width*y+x)*4
            b,g,r=raw[i:i+3]
            if g>=109 and r<g*.23 and abs(b-g*.25)<max(30,g*.26):
                ink.setdefault(x,set()).add(y)
    answers=set()
    for x in sorted(ink):
        if x>=width*.48:break
        if x-1 in ink or x<2:continue
        far=width-1-x
        pad=max(2,round(height*.04))
        cols=[u for u in ink if x<=u<=far+pad]
        right=max(cols)
        if abs(right-far)>pad:continue
        span=right+1-x
        for n in (2,3,4,6,7,8):
            pitch=span/n
            if not max(7,height*.205)<=pitch<=height*.43:continue
            runs=[]
            for u in sorted(cols):
                if u-1 not in ink:runs.append(set())
                runs[-1].update((u,y) for y in ink[u])
            if len(runs)>n:continue
            groups=runs
            if len(runs)<n:
                groups=[set() for _ in range(n)]
                for u in cols:
                    j=int((u-x+.5)/pitch)
                    groups[j].update((u,y) for y in ink[u])
            if not all(groups):continue
            l,r,t,b=_glyph_box(groups[0])
            h=b+1-t
            if not (.73*pitch<=h<=1.17*pitch and .64*pitch<=r+1-l
                    and .32*height<=(t+b)/2<=.75*height):continue
            digits=''
            for j,group in enumerate(groups):
                left,end,top,bottom=_glyph_box(group)
                comma=n>=6 and j==n-4
                if comma:
                    if (top<t+.46*h or bottom<b-1 or bottom>b+.36*h
                            or not .22*h<=end-left+1<=.78*h or not .27*h<=bottom-top+1<=.69*h):break
                    continue
                elif abs(top-t)>max(1,h*.21) or abs(bottom-b)>max(1,h*.21):break
                mask=_glyph_mask(group)
                chars='$' if j==0 else '0123456789'
                ranks=sorted((min((mask^ref).bit_count() for ref in _RESPONSIVE_DIGITS[c]),c) for c in chars)
                error,ch=ranks[0]
                if error>(52 if h<=10 else 47):break
                if len(ranks)>1 and ranks[1][0]-error<14:break
                if ch.isdigit():digits+=ch
            else:
                if digits and (digits[0]!='0' or len(digits)==1):answers.add(int(digits))
    if len(answers)==1:return answers.pop()



def panel_level(panel,price):
    title=mask(panel,240,range(2,231,2),range(17,41,2),lambda b,g,r:min(b,g,r)>140)
    if (title^NAME).bit_count()>118:
        return None
    number=mask(panel,240,range(172,191),range(59,86),lambda b,g,r:min(b,g,r)>130)
    cost=mask(price,150,range(48,90),range(40,60),green)
    ns=sorted(((number^n).bit_count(),i+1) for i,n in enumerate(LEVELS))
    ps=sorted(((cost^n).bit_count(),i+1) for i,n in enumerate(PRICES))
    if (ns[0][0]>67 or ns[1][0]-ns[0][0]<23 or ps[0][0]>185 or
            ps[1][0]-ps[0][0]<12 or ns[0][1]!=ps[0][1]):
        return None
    return ns[0][1]


def scene(thumb):
    def rgb(x,y):
        return pixel(thumb,x,y)
    def road(b,g,r):
        return r>82 and r>g+48 and g<96
    fit=sum(road(*rgb(x,y)) for x,y in MODEL['road'])/len(MODEL['road'])
    cards=mask(thumb,320,range(102,220,2),range(151,175,2),lambda b,g,r:b+g+r>252)
    bar=(cards^CARDS).bit_count()
    speed=sum(1 for y in range(137,150) for x in range(3,20)
              if rgb(x,y)[2]>150 and rgb(x,y)[0]<100)
    units=[sum(green(*rgb(x,y)) for y in range(39,70) for x in range(cx-6,cx+6))
           for cx in (222,194,179,161)]
    win=sum(1 for y in range(22,33) for x in range(102,213)
            if rgb(x,y)[2]>190 and 95<rgb(x,y)[1]<222 and rgb(x,y)[0]<95)
    return fit,bar,speed,units,win


def observe(thumb,cash,panel,price):
    fit,bar,speed,units,win=scene(thumb)
    panel_open=sum(green(*price[n:n+3]) for n in range(0,len(price),16))>410
    return SimpleNamespace(fit=fit,bar=bar,fast=speed>=5,units=units,
                           victory=win>165 and bar>160 and fit<.3,
                           money=money(cash),level=panel_level(panel,price) if panel_open else None,
                           panel=panel_open)


class Controller:
    """Finite state policy. A mouse event alone never confirms an in-match purchase."""
    def __init__(self,retry=False):
        self.phase='start'
        self.tower=0
        self.expected=0
        self.since=0.
        self.good=0
        self.focus=None
        self.ready_at=0.
        self.bad_since=None
        self.last_money=0
        self.actions=[]
        self.message='Ищу карту и проверяю ракурс'
        self.confirmed=0
        self.wins=0
        self.allow_retry=retry
        self.retried=False
        self.unchanged=True

    def go(self,phase,t):
        self.phase=phase
        self.since=t
        self.good=0
        self.focus=None
        self.ready_at=t+.10

    def point(self,t,pos):
        if self.focus!=pos:
            self.focus=pos
            self.ready_at=t
            self.good=0
            return ('aim',pos)
        return None

    def press(self,t,o,pos,phase):
        move=self.point(t,pos)
        if move:
            return move
        if t>=self.ready_at:
            self.good+=1
        if self.good<2:
            return None
        self.last_money=o.money
        self.unchanged=True
        self.actions.append((self.phase,self.tower,self.expected,o.money,t))
        self.go(phase,t)
        return ('click',pos)

    def decide(self,t,o):
        elapsed=t-self.since
        self.wins=self.wins+1 if o.victory else 0
        if self.wins>=3 and self.phase!='start':
            return ('done',None)
        if t>600:
            raise TimeoutError('Время ожидания матча истекло.')
        if self.phase=='finish':
            self.message='Все улучшения подтверждены. Жду экран победы.'
            return None
        if self.phase=='start':
            self.message='Нужны тот же ракурс, 600 на старте и те же карточки.'
            if o.fit>=.92 and o.bar<=28 and o.money==600 and not o.panel:
                self.good+=1
                if self.good>=3:
                    self.go('funds',t)
            else:
                self.good=0
            if t>20:
                raise TimeoutError('Старт не совпал. Проверь камеру, размер поля и состав карточек.')
            return None
        if o.fit<.67 or o.bar>120 or o.money is None or o.victory:
            self.good=0
            self.unchanged=False
            if self.bad_since is None:
                self.bad_since=t
            if t-self.bad_since>4:
                raise RuntimeError('Не вижу карту, карточки или баланс. Следующий клик отменён.')
            return None
        self.bad_since=None
        if self.phase in ('funds','level') and elapsed>145:
            raise TimeoutError('Долго нет нужного баланса или панели улучшения.')
        if self.phase not in ('funds','level') and elapsed>(32 if self.phase=='preview' else 8):
            raise TimeoutError('Нет подтверждения. '+self.message+' Повтор отменён.')
        pos=TOWERS[self.tower]
        price=1200 if self.tower else 500
        if self.phase=='funds':
            budget=FUNDS[self.tower]
            self.message='Башня %d  ·  баланс %d / %d' % (self.tower+1,o.money,budget)
            if o.money>=budget and (not o.panel or o.level==4):
                return self.press(t,o,SLOTS[int(bool(self.tower))],'preview')
        elif self.phase=='preview':
            self.message='Жду зелёный силуэт и сумму %d. Баланс %d.' % (PLACE_AT[self.tower],o.money)
            move=self.point(t,pos)
            if move:
                return move
            if o.money>=PLACE_AT[self.tower] and o.units[self.tower]>=(48 if not self.tower else 18):
                return self.press(t,o,pos,'placed')
        elif self.phase=='placed':
            self.message='Проверяю размещение по изменению баланса и исчезновению силуэта.'
            if o.money<=self.last_money-price*.45 and o.units[self.tower]<18:
                self.good+=1
                if self.good>=2:
                    self.confirmed+=1
                    if self.tower==0:
                        self.tower=1
                        self.go('funds' if o.fast else 'speed',t)
                    else:
                        self.go('select',t)
                return None
        elif self.phase=='speed':
            self.message='Проверяю скорость игры.'
            if o.fast:
                self.go('funds',t)
                return None
            return self.press(t,o,SPEED,'speed_check')
        elif self.phase=='speed_check':
            self.message='Жду индикатор ускорения игры.'
            if o.fast:
                self.go('funds',t)
        elif self.phase=='select':
            self.message='Выбираю поставленную башню.'
            if o.level==1:
                self.go('opened',t)
            elif not o.panel:
                return self.press(t,o,(pos[0],pos[1]-38),'opened')
        elif self.phase=='opened':
            self.message='Жду панель лисы первого уровня.'
            if o.level==1:
                self.expected=1
                self.go('level',t)
        elif self.phase=='level':
            cost=COST[self.expected]
            self.message='Лиса %d  ·  уровень %d  ·  баланс %d / %d' % (
                self.tower,self.expected,o.money,cost)
            if o.level==self.expected:
                move=self.point(t,UPGRADE)
                if move:
                    return move
                if o.money>=cost:
                    return self.press(t,o,UPGRADE,'verify')
            elif not o.panel:
                raise RuntimeError('Панель улучшения закрылась. Клик отменён.')
        elif self.phase=='verify':
            self.message='Жду новый уровень и цену в панели.'
            if o.level==self.expected+1:
                self.unchanged=False
                self.good+=1
                if self.good>=2:
                    self.confirmed+=1
                    self.expected+=1
                    self.retried=False
                    if self.expected<4:
                        self.go('level',t)
                    elif self.tower==3:
                        self.go('finish',t)
                    else:
                        self.tower+=1
                        self.expected=0
                        self.go('funds',t)
                return None
            if o.level!=self.expected or o.money<self.last_money:
                self.unchanged=False
            if (self.allow_retry and self.unchanged and not self.retried and
                    elapsed>2.6 and o.level==self.expected and o.money>=COST[self.expected]):
                self.retried=True
                self.go('level',t)
        self.good=0
        return None


def run(target,capture,halt,report,delay_ms=120,retry=False):
    from winpilot import guard,aim_at,FocusLost,wait_focus
    if target.kind!='roblox' or target.size!=(1920,1080):
        raise ValueError('Ночь 1 рассчитана на игровую область Roblox 1920 × 1080.')
    control=Controller(retry)
    start=time.perf_counter()
    last=-1
    pos=None
    while True:
        try:
            guard(target,halt,pos)
            observation=observe(capture.grab(),capture.region(810,195,300,55),
                                capture.region(1536,325,240,93),capture.region(1440,720,150,104))
            t=time.perf_counter()-start
            previous=control.phase,control.since
            action=control.decide(t,observation)
            if action:
                kind,point=action
                if kind=='done':
                    return 'Распознан экран победы. Подтверждено действий: %d.' % control.confirmed
                if kind=='aim':
                    aim_at(target,point,halt,delay_ms)
                    pos=point
                elif kind=='click':
                    if point!=pos:
                        raise RuntimeError('Точка клика изменилась.')
                    try:
                        guard(target,halt,pos)
                        target.click(SimpleNamespace(pos=pos,button='left',hold=.085),halt)
                    except FocusLost:
                        # press() advanced the phase but mouse-down was never sent.
                        control.actions.pop()
                        control.phase,control.since=previous
                        raise
        except FocusLost:
            start+=wait_focus(target,halt,report)
            control.focus=pos=None
            control.good=control.wins=0
            control.unchanged=False
            continue
        if t-last>.25:
            report('status',control.message)
            last=t
        halt.wait(.04)
