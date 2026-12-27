"""Choose Game / Choose Night navigation. Only act on recognized UI frames."""
from types import SimpleNamespace
import winpilot as w
import pilot as p

class Returned(Exception):pass

def route(profile):
    if not profile or len(profile.steps)<3:return None
    a,b,c=profile.steps[:3]
    if not getattr(a.effect,'map_selector',False):
        # Old recordings may lack a highlight on one of the two buttons.
        # The live navigator still validates the menu twice before aiming.
        if not all(s.button=='left' for s in (a,b,c)) or not 56<=b.anchor[1]<=101:return None
    x,y=a.anchor
    if not (54<=y<=76 and 139<=x<=177 and 209<=b.anchor[0]<=254 and
            220<=c.anchor[0]<=244 and 115<=c.anchor[1]<=131):return None
    night=1+round((b.anchor[1]-60.5)/7.2)
    if 1<=night<=6:return (1 if x<158 else 2,night)

def inspect(frame,choice):
    if not choice or len(frame)!=1280*720*4:return None
    game,night=choice
    if game not in (1,2) or not 1<=night<=6:return None
    def mark(x,y):
        i=4*(1280*y+x)
        b,g,r=frame[i:i+3]
        return 2 if g>=125 and g>max(r,b)*1.55 else int(min(b,g,r)>145)
    # Reject actual gameplay, the replay dialog and the voting summary.
    if sum(mark(x,y)==1 for x in range(510,768,4) for y in range(166,197,3))<44:return None
    def edges(x0,x1,lo,hi):
        result=[]
        for y in range(lo,hi):
            colors=[mark(x,y) for x in range(x0,x1,5)]
            if max(colors.count(1),colors.count(2))>=.76*len(colors):
                color=2 if colors.count(2)>colors.count(1) else 1
                if result and y==result[-1][1]+1:result[-1][1]=y
                else:result.append([y,y,color])
        return result
    tiles=[]
    for cx in (596,669):
        bars=edges(cx-26,cx+26,205,315)
        if len(bars)!=2 or not 55<=bars[1][1]-bars[0][0]<=79:return None
        if bars[0][2]!=bars[1][2]:return None
        middle=(bars[0][0]+bars[1][1])//2
        if sum(bool(mark(x,y)) for x in range(cx-14,cx+15,2) for y in range(middle-14,middle+15,2))<16:return None
        tiles.append((bars[0][2],cx,middle))
    status,x,y=tiles[game-1]
    if status==1:return ('game',x,y)
    bars=edges(858,998,214,419)
    rows=[]
    for a,b in zip(bars,bars[1:]):
        if 18<=b[1]-a[0]<=27 and a[2]==b[2]:
            rows.append((a[2],(a[0]+b[1])//2))
    if len(rows)<night or abs(rows[0][1]-242)>12:return None
    if any(not 25<=b[1]-a[1]<=33 for a,b in zip(rows,rows[1:])):return None
    color,y=rows[night-1]
    if color==1:return ('night',926,y)
    vote=edges(879,974,453,539)
    if len(vote)!=2 or any(v[2]!=2 for v in vote):return None
    top,bottom=vote[0][0],vote[1][1]
    if not 34<=bottom-top<=55:return None
    if sum(mark(x,y)==2 for x in range(886,970,3) for y in range(top+10,bottom-7,2))<18:return None
    return ('vote',926,(top+bottom)//2)

def navigate(game,reader,choice):
    """Re-evaluate from visible selection after every click, including retries."""
    previous=None
    sent=0
    last=0
    missing=0
    began=w.clock()
    while True:
        if getattr(game,'cooperative',False) and w.clock()-began>1.3:return False
        game.frame(.1)
        state=inspect(reader.grab(),choice)
        if not state:
            missing+=1
            if missing>=3:return sent>0
            continue
        missing=0
        if w.clock()-began>16:
            game.report('status','Меню не изменилось. Обновляю выбор по текущему экрану.')
            return True
        if state!=previous:
            previous=state
            continue
        if sent and w.clock()-last<1.6:continue
        kind,x,y=state
        width,height=game.target.size
        act=SimpleNamespace(pos=(round(x*width/1280),round(y*height/720)),button='left',hold=.075)
        game.aim(act)
        game.frame(.1)
        check=inspect(reader.grab(),choice)
        if not check or check[0]!=kind or abs(check[2]-y)>5:
            previous=None
            continue
        game.press(act)
        game.report('log','Выбор %d.%d · %s'%(choice[0],choice[1],kind))
        sent+=1
        last=w.clock()
        previous=None
        game.frame(.4)
        if kind=='vote':return True
        if getattr(game,'cooperative',False):return False

def menu_hint(f):
    if not isinstance(f,(bytes,bytearray)) or len(f)!=320*180*4:return False
    return (sum(min(f[k:k+3])>140 for x in range(126,193) for y in range(40,51)
                for k in [4*(320*y+x)])>=22 and
            sum(max(f[k:k+3])<42 for x in range(73,245,6) for y in range(56,130,6)
                for k in [4*(320*y+x)])>265)
