"""Native HUD checks for the speed label and the green upgrade price."""
import pilot as p
from types import SimpleNamespace

def speed(raw,width,height):
    if len(raw)!=4*width*height:return None
    whites=set()
    gold=set()
    dark=0
    for y in range(height):
        for x in range(width):
            at=4*(width*y+x)
            b,g,r=raw[at:at+3]
            if min(b,g,r)>165 and max(b,g,r)-min(b,g,r)<45:whites.add((x,y))
            if r>155 and g>113 and b<88 and r>=g:gold.add((x,y))
            if max(b,g,r)<65:dark+=1
    if dark<width*height*.43:return None
    if len(gold)>width*height*.025 and len({x for x,y in gold})>width*.36:return 'fast'
    if gold or not whites:return None
    groups=p._segments(x for x,y in whites)
    if len(groups)!=2:return None
    one,cross=[p.ink_box({(x,y) for x,y in whites if x in group}) for group in groups]
    if not .11*width<len(groups[0])<.31*width or not .13*width<len(groups[1])<.33*width:return None
    if abs((groups[0][0]+groups[1][-1])/2-width*.5)>width*.16:return None
    a=('001100','011100','001100','001100','001100','001100','111111')
    b=('1100011','1111111','0011100','1111111','1100011')
    def error(points,shape):
        w=max(x for x,y in points)+1
        h=max(y for x,y in points)+1
        diffs=sum(((int((x+.5)*w/len(row)),int((y+.5)*h/len(shape))) in points)!=(ch=='1')
                  for y,row in enumerate(shape) for x,ch in enumerate(row))
        return diffs/(len(shape)*len(shape[0]))
    if error(one,a)<=.16 and p._glyph_dist(cross,b)<=.25:return 'normal'
    return None

def read_speed(cap):
    width,height=cap.target.size
    w,h=min(320,round(width*.046)),min(180,round(height*.053))
    x,y=round(width*.0356),round(height*.790)
    raw=cap.region(x-w//2,y-h//2,w,h)
    return speed(raw,w,h),(x,y+round(height*.023))

def change(game):
    """Press once from a verified 1x state. Never cycle a fast button."""
    import winpilot as w
    cap=getattr(game.grab,'__self__',None)
    if game.speed_done or game.pending or not hasattr(cap,'region') or w.clock()<game.speed_due:return
    if not (game.units or game.unverified):return
    f=game.frame()
    if not game.board(f) or p.side_panel(f,(253,127),after=True):return
    game.speed_due=w.clock()+6
    state,pos=read_speed(cap)
    if state=='fast':
        game.speed_done=True
        game.report('log','Скорость уже повышена.')
        return
    if state!='normal':return
    game.frame(.11)
    if read_speed(cap)[0]!='normal':return
    button=SimpleNamespace(pos=pos,button='left',hold=.07)
    game.aim(button)
    f=game.frame(.09)
    if not game.board(f) or p.side_panel(f,(253,127),after=True):return
    if read_speed(cap)[0]!='normal':return
    game.speed_done=True
    game.press(button)
    # Move the cursor off the label before testing its new color.
    park=(round(game.target.size[0]*.105),round(game.target.size[1]*.77))
    game.aim(SimpleNamespace(pos=park))
    streak=0
    for _ in range(7):
        game.frame(.13)
        streak=streak+1 if read_speed(cap)[0]=='fast' else 0
        if streak>=2:
            game.report('log','Ускорение подтверждено · индикатор сменился на золотой.')
            return
    game.report('log','Нажал 1×. Ускорение не подтверждено, повторное нажатие отменено.')

def price(data,width,height):
    """Only decode a single green dollar amount, never the red sale price."""
    if len(data)!=width*height*4:return None
    pts=set()
    for y in range(height):
        for x in range(width):
            k=4*(y*width+x)
            b,g,r=data[k:k+3]
            if g>114 and g>max(b,r)*2:pts.add((x,y))
    groups=p._segments(x for x,y in pts)
    if not 2<=len(groups)<=7:return None
    glyphs=[p.ink_box({(x,y) for x,y in pts if x in group}) for group in groups]
    sizes=[max(y for x,y in glyph)+1 for glyph in glyphs]
    h=max(sizes[1:])
    if h<5 or h>height*.7 or min(sizes[1:])<h*.75 or sizes[0]<h*1.1:return None
    digits=''
    for glyph in glyphs[1:]:
        if p._glyph_dist(glyph,('0110','1001','1001','1001','0110'))<=.15:
            ch='0'
        else:ch=p._read_glyph(glyph,'123456789')
        if not ch:return None
        digits+=ch
    return int(digits) or None

def button_crop(cap):
    if not hasattr(cap,'region') or not hasattr(cap,'target'):return None
    w,h=cap.target.size
    left,top=round(w*244/320),round(h*121/180)
    width,height=round(w*18/320),round(h*12/180)
    if width>320 or height>180:return None
    return cap.region(left,top,width,height),width,height

def upgrade_price(cap):
    crop=button_crop(cap)
    if crop:return price(*crop)

def price_ink(data,width,height):
    """Match the taller dollar sign and a separate row of green figures."""
    pts={(k%width,k//width) for k in range(width*height)
         if data[4*k+1]>114 and data[4*k+1]>2*max(data[4*k],data[4*k+2])}
    groups=p._segments(x for x,y in pts)
    if not 3<=len(groups)<=8:return
    heights=[]
    for group in groups:
        ys=[y for x,y in pts if x in group]
        heights.append(max(ys)-min(ys)+1)
    h=max(heights[1:])
    if not (5<=h<height*.65 and 1.1*h<=heights[0]<=2*h and min(heights[1:])>=.73*h):return
    if groups[1][0]-groups[0][-1]<h*.4:return
    return p.ink_box(pts)


def offer(cap,frame,key):
    panel=p.side_panel(frame,key)
    if not panel or panel[1].bit_count()<12:return
    crop=button_crop(cap)
    if not crop:return
    ink=price_ink(*crop)
    if ink:return panel[:2],ink,price(*crop)


def allow_upgrade(game):
    import winpilot as w
    cap=getattr(game.grab,'__self__',None)
    if not hasattr(cap,'region'):return True
    amount=w.balance(game.grab)
    first=upgrade_price(cap)
    if first is None:
        game.report('log','Цена улучшения не распознана. Проверяю уровень и зелёную кнопку.')
        return True
    game.frame(.08)
    second=upgrade_price(cap)
    if second!=first:
        game.report('log','Цена улучшения изменилась во время проверки.')
        return False
    game.report('log','Цена улучшения $%d · баланс %s'%(first,amount))
    if amount is not None and amount<first:
        game.report('status','На улучшение нужно $%d. Сейчас $%d.'%(first,amount))
        return False
    return True
