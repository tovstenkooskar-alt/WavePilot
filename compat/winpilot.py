"""Windows desktop I/O for WavePilot. No process memory access or injected code."""
import ctypes as C
from ctypes import wintypes as T
from collections import deque
from copy import copy
import os
import time
import math
import sys

import pilot as p
import placement

WINDOWS = os.name == 'nt'
U, G, K = ([C.WinDLL(n, use_last_error=True) for n in ('user32','gdi32','kernel32')]
           if WINDOWS else (None, None, None))
I, D, P, B = C.c_int, T.DWORD, C.c_void_p, T.BOOL
clock = time.perf_counter


def fn(lib, name, result, *args):
    if lib is None:
        # The playback/recording simulations use fake targets and never call
        # native I/O. Any accidental call must fail rather than simulate success.
        def windows_only(*unused):
            raise OSError(f'{name} доступна только в Windows.')
        return windows_only
    func = getattr(lib,name)
    func.argtypes, func.restype = args,result
    return func


class Mouse(C.Structure):
    _fields_ = [('dx',T.LONG),('dy',T.LONG),('data',D),('flags',D),('stamp',D),('extra',C.c_size_t)]


class Input(C.Structure):
    _fields_ = [('type',D),('mouse',Mouse)]


class Header(C.Structure):
    _fields_ = [('size',D),('width',I),('height',I),('planes',T.WORD),('bits',T.WORD),
                ('compression',D),('length',D),('x',I),('y',I),('used',D),('important',D)]


foreground = fn(U,'GetForegroundWindow',P)
ancestor = fn(U,'GetAncestor',P,P,I)
clientrect = fn(U,'GetClientRect',B,P,C.POINTER(T.RECT))
to_screen = fn(U,'ClientToScreen',B,P,C.POINTER(T.POINT))
getpos = fn(U,'GetCursorPos',B,C.POINTER(T.POINT))
getpid = fn(U,'GetWindowThreadProcessId',D,P,C.POINTER(D))
openproc = fn(K,'OpenProcess',P,D,B,D)
procpath = fn(K,'QueryFullProcessImageNameW',B,P,D,T.LPWSTR,C.POINTER(D))
close = fn(K,'CloseHandle',B,P)
key = fn(U,'GetAsyncKeyState',C.c_short,I)
send = fn(U,'SendInput',I,I,C.POINTER(Input),I)
window_at = fn(U,'WindowFromPoint',P,T.POINT)
getdc = fn(U,'GetDC',P,P)
releasedc = fn(U,'ReleaseDC',I,P,P)
newdc = fn(G,'CreateCompatibleDC',P,P)
newdib = fn(G,'CreateDIBSection',P,P,C.POINTER(Header),D,C.POINTER(P),P,D)
select = fn(G,'SelectObject',P,P,P)
deletemem = fn(G,'DeleteDC',B,P)
deleteobj = fn(G,'DeleteObject',B,P)
stretch = fn(G,'StretchBlt',B,P,I,I,I,I,P,I,I,I,I,D)
setmode = fn(G,'SetStretchBltMode',I,P,I)
flush = fn(G,'GdiFlush',B)
screenmetric = fn(U,'GetSystemMetrics',I,I)
F6,F7,F8 = 0x75,0x76,0x77
END = 0x23


class MonitorInfo(C.Structure):
    _fields_=[('size',D),('monitor',T.RECT),('work',T.RECT),('flags',D)]


def pin_overlay(hwnd,owner,width,height,playing=False):
    """Make the layered status window non-activating and transparent to input."""
    monitor=fn(U,'MonitorFromWindow',P,P,D)(owner,2)
    info=MonitorInfo(C.sizeof(MonitorInfo))
    if not fn(U,'GetMonitorInfoW',B,P,P)(monitor,C.byref(info)):
        raise C.WinError(C.get_last_error())
    r=info.work
    x,y=r.right-width-14,r.top+14
    if owner:
        # Prefer a spare margin beside a windowed game.
        l,t,w,h=geometry(owner)
        if x<l+w and y+height>t:
            if l-r.left>=width+28:
                x=r.left+14
            elif r.bottom-t-h>=height+28:
                y=r.bottom-height-14
    style=fn(U,'GetWindowLongW',I,P,I)
    change=fn(U,'SetWindowLongW',I,P,I,I)
    # WS_EX_LAYERED | TRANSPARENT | NOACTIVATE | TOOLWINDOW
    flags=0x80000|0x20|0x08000000|0x80
    change(hwnd,-20,style(hwnd,-20)|flags)
    if style(hwnd,-20)&flags!=flags:
        raise RuntimeError('Не удалось включить сквозные клики.')
    place=fn(U,'SetWindowPos',B,P,P,I,I,I,I,I)
    if not place(hwnd,-1,x,y,width,height,0x10|0x20):
        raise C.WinError(C.get_last_error())
    # Avoid learning our own status text from the desktop DC.
    exclude=fn(U,'SetWindowDisplayAffinity',B,P,D)
    if sys.getwindowsversion().build<19041 or not exclude(hwnd,0x11):
        if playing and owner and x<l+w and x+width>l and y<t+h and y+height>t:
            raise RuntimeError('Панель попадает в захват. Освободи место рядом с игрой.')


def stop_key():
    return down(END)


def mini_key():
    return down(0x11) and down(0x12) and down(0x57)  # Ctrl + Alt + W


def set_dpi():
    try:
        if fn(U,'SetProcessDpiAwarenessContext',B,P)(P(-4)):
            return
    except AttributeError:
        pass
    U.SetProcessDPIAware()


def down(k):
    return bool(key(k) & 0x8000)


def executable(hwnd):
    pid = D()
    getpid(hwnd,C.byref(pid))
    handle = openproc(0x1000,False,pid)
    if not handle:
        return ''
    try:
        name, n = C.create_unicode_buffer(2048),D(2048)
        if procpath(handle,0,name,C.byref(n)):
            return os.path.basename(name.value).lower()
        return ''
    finally:
        close(handle)


def geometry(hwnd):
    r, a = T.RECT(),T.POINT()
    if not clientrect(hwnd,C.byref(r)) or not to_screen(hwnd,C.byref(a)):
        raise RuntimeError('Окно закрыто.')
    return a.x,a.y,r.right,r.bottom


def cursor():
    a = T.POINT()
    if not getpos(C.byref(a)):
        raise RuntimeError('Не удалось определить положение курсора.')
    return a.x,a.y


class Stopped(Exception):
    pass


class FocusLost(RuntimeError):
    pass


def check_stop(halt):
    if halt.is_set() or stop_key():
        raise Stopped()


def keep_awake(on):
    # Per-worker idle prevention only. No power plan or registry changes.
    request=fn(K,'SetThreadExecutionState',D,D)
    return bool(request(0x80000003 if on else 0x80000000))


def mouse_event(flag,x=0,y=0):
    event=Input(0,Mouse(x,y,0,flag,0,0))
    if send(1,C.byref(event),C.sizeof(Input))!=1:
        raise RuntimeError('Windows отклонила ввод. Выполнение остановлено.')


def absolute_move(x,y):
    left,top,width,height=[screenmetric(i) for i in (76,77,78,79)]
    if not (left<=x<left+width and top<=y<top+height):
        raise RuntimeError('Точка за пределами рабочего стола.')
    # MOVE, MOVE_NOCOALESCE, VIRTUALDESK, ABSOLUTE. Aim at the pixel centre.
    mouse_event(0x0001|0x2000|0x4000|0x8000,
                ((x-left)*65536+32768)//width,((y-top)*65536+32768)//height)


class Target:
    def __init__(self, practice):
        self.hwnd = foreground()
        if practice and self.hwnd == practice:
            self.kind = 'practice'
        elif self.hwnd and executable(self.hwnd) in ('robloxplayerbeta.exe','robloxplayer.exe'):
            self.kind = 'roblox'
        else:
            raise RuntimeError('Перейди в окно Roblox или на учебное поле и нажми горячую клавишу.')
        self.pid=D()
        getpid(self.hwnd,C.byref(self.pid))
        self.rect = geometry(self.hwnd)
        self.x,self.y,w,h = self.rect
        self.size = (w,h)
        l,t,sw,sh = [screenmetric(i) for i in (76,77,78,79)]
        if min(w,h)<150 or self.x<l or self.y<t or self.x+w>l+sw or self.y+h>t+sh:
            raise RuntimeError('Игровое поле должно быть полностью видно на экране.')

    def check(self):
        pid=D()
        if not getpid(self.hwnd,C.byref(pid)) or pid.value!=self.pid.value:
            raise RuntimeError('Исходное окно закрыто.')
        if foreground()!=self.hwnd:
            raise FocusLost('Игра потеряла фокус. Запись прервана.')
        if geometry(self.hwnd)!=self.rect:
            raise RuntimeError('Окно сдвинулось или изменило размер. Остановлено.')

    def local(self):
        x,y = cursor()
        pos = x-self.x,y-self.y
        if not p.inside(pos,self.size):
            raise RuntimeError('Курсор был за пределами игрового поля.')
        self.clear(pos)
        return pos

    def clear(self, pos):
        pt = T.POINT(self.x+pos[0],self.y+pos[1])
        hwnd = window_at(pt)
        if not hwnd or ancestor(hwnd,2)!=self.hwnd:
            raise RuntimeError('Точку действия перекрывает другое окно.')

    def aim(self, pos):
        self.check()
        self.clear(pos)
        if down(1) or down(2):
            raise RuntimeError('Отпусти кнопки мыши перед наведением.')
        absolute_move(self.x+pos[0],self.y+pos[1])

    def approach(self,pos,halt):
        x,y=cursor()
        dx,dy=x-self.x-pos[0],y-self.y-pos[1]
        distance=math.hypot(dx,dy)
        if distance>10:
            near=pos[0]+round(4*dx/distance),pos[1]+round(4*dy/distance)
            if p.inside(near,self.size):
                check_stop(halt)
                self.aim(near)
                halt.wait(.025)

    def click(self, step, halt):
        self.check()
        if self.local()!=step.pos or down(1) or down(2):
            raise RuntimeError('Курсор сместился или нажата кнопка мыши. Клик отменён.')
        a,b = (2,4) if step.button=='left' else (8,16)
        self.check()
        check_stop(halt)
        if self.local()!=step.pos or down(1) or down(2):
            raise RuntimeError('Курсор ушёл с цели перед нажатием. Клик отменён.')
        self.check()
        check_stop(halt)
        mouse_event(a)
        try:
            # The GUI polls more slowly than a short press. Always pair down
            # with up, including when a stop arrives during the hold.
            until=clock()+step.hold
            while True:
                check_stop(halt)
                remaining=until-clock()
                if remaining<=0:
                    break
                halt.wait(min(.008,remaining))
        finally:
            mouse_event(b)


class BlankScreen(RuntimeError):
    pass


class Capture:
    def __init__(self, target,width=p.W,height=p.H):
        self.width,self.height=width,height
        self.target = target
        self.src = getdc(None)
        self.dc = newdc(self.src)
        info = Header(C.sizeof(Header),width,-height,1,32,0,0,0,0,0,0)
        self.bits = P()
        self.dib = newdib(self.src,C.byref(info),0,C.byref(self.bits),None,0)
        self.old = select(self.dc,self.dib) if self.dib and self.dc else None
        if not (self.old and self.bits and self.src):
            self.close()
            raise RuntimeError('Не удалось создать буфер кадра.')
        setmode(self.dc,3)

    result_monitor=None

    def grab(self):
        if self.result_monitor:
            self.result_monitor()
        self.target.check()
        if not stretch(self.dc,0,0,self.width,self.height,self.src,*self.target.rect,0x00CC0020):
            raise RuntimeError('Не удалось получить кадр из окна.')
        flush()
        data = C.string_at(self.bits,self.width*self.height*4)
        if max(data[::164]) < 8 and max(data[1::164]) < 8 and max(data[2::164]) < 8:
            raise BlankScreen('Получен чёрный кадр. Попробуй оконный режим.')
        return data

    def region(self,x,y,width,height):
        self.target.check()
        if not (0<width<=p.W and 0<height<=p.H and x>=0 and y>=0 and
                x+width<=self.target.size[0] and y+height<=self.target.size[1]):
            raise ValueError('Участок интерфейса выходит за границы окна.')
        if not stretch(self.dc,0,0,width,height,self.src,self.target.x+x,self.target.y+y,
                       width,height,0x00CC0020):
            raise RuntimeError('Не удалось прочитать панель игры.')
        flush()
        return b''.join(C.string_at(self.bits.value+row*4*self.width,width*4)
                        for row in range(height))

    def close(self):
        if self.old:
            select(self.dc,self.old)
        if self.dib:
            deleteobj(self.dib)
        if self.dc:
            deletemem(self.dc)
        if self.src:
            releasedc(None,self.src)


def read_side_title(capture,frame,key,*,after=False):
    """Read the fixed panel title at native resolution, excluding the stats."""
    if not p.side_panel(frame,key,after=after):
        return None
    width,height=capture.target.size
    x0,x1=round(246*width/p.W),round(303*width/p.W)
    y0,y1=round(54*height/p.H),round(69*height/p.H)
    if x1<=x0 or y1<=y0 or y1-y0>180:
        return None
    points=set()
    for left in range(x0,x1,256):
        n=min(256,x1-left)
        tile=capture.region(left,y0,n,y1-y0)
        points.update((left-x0+x,y) for y in range(y1-y0) for x in range(n)
                      if min(tile[4*(y*n+x):4*(y*n+x)+3],default=0)>153)
    # A few pixels of the white frame may intrude into the title crop.
    # Remove tall continuous border columns before splitting text rows.
    height=y1-y0
    cols={}
    for x,y in points:cols[x]=cols.get(x,0)+1
    return p.upgrade_title({(x,y) for x,y in points if cols[x]<.78*height})

def read_upgrade(capture,expected):
    """Read the three adjacent button borders at native client resolution."""
    if not hasattr(capture,'region') or not hasattr(capture,'target'):
        return None
    width,height=capture.target.size
    if width<320 or height<180:
        return None
    left=max(0,min(width-320,expected[0]-90))
    top=max(0,min(height-180,expected[1]-136))
    data=capture.region(left,top,320,180)
    def rgb(x,y):
        i=(y*320+x)*4
        return data[i:i+3]
    def green(b,g,r):
        return g>=95 and g>max(b,r)*2
    def cyan(b,g,r):
        return b>90 and g>65 and r<g*.5
    def red(b,g,r):
        return r>90 and r>2*max(b,g)
    edges=[]
    ex,ey=expected[0]-left,expected[1]-top
    for y in range(max(0,ey-46),min(180,ey+47)):
        start=None
        for x in range(max(0,ex-84),min(320,ex+85)):
            if green(*rgb(x,y)):
                if start is None:
                    start=x
            elif start is not None:
                if 40<=x-start<=92 and abs((x+start)//2-ex)<=34:
                    edges.append((start,y,x-start))
                start=None
    # Hover can thicken a horizontal border to two or three solid
    # scanlines. Treat adjacent rows with the same ends as a single edge.
    bands=[]
    for x,y,w in edges:
        if bands:
            a,top_row,last,width=bands[-1]
            if y==last+1 and abs(a-x)<=1 and abs(a+width-x-w)<=1:
                bands[-1]=(a,top_row,y,width)
                continue
        bands.append((x,y,y,w))
    matches={}
    for x,y,last,w in bands:
        if last-y>2:
            continue
        for u,first,v,length in bands:
            if v-first>2:
                continue
            h=v-y
            if (abs(x-u)>1 or abs(w-length)>2 or not .23*w<=h<=.36*w
                    or abs((y+v)//2-ey)>32 or x+3.2*w>=320 or y<1.22*w):
                continue
            # Hover expands the green border independently. Require both
            # neighbouring borders on one common row close to its top.
            if not any(all(sum(test(*rgb(x+round(offset*w)+i,row))
                               for i in range(4,w-4,2))>=.31*w
                           for offset,test in ((1.08,cyan),(2.16,red)))
                       for row in range(y-2,y+3)):
                continue
            if any(sum(green(*rgb(a,b)) for b in range(y+1,v))<.6*h for a in (x,x+w-1)):
                continue
            # Normalize each text mask to its own bounding box to ignore
            # subpixel motion of the panel. Never read the surrounding map.
            def glyph(x0,x1,y0,y1,test,strip_border=False):
                points=[(a,b) for b in range(y+round(y0*w),y+round(y1*w))
                        for a in range(x+round(x0*w),x+round(x1*w)) if test(*rgb(a,b))]
                if strip_border:
                    rows={}
                    for _,b in points:
                        rows[b]=rows.get(b,0)+1
                    # The HUD balance can interrupt the white frame, so
                    # even a sparse one- or two-row band may be a border.
                    # Require one contiguous text line of plausible height.
                    lines=[]
                    for row,count in sorted(rows.items()):
                        if count<3 or count>=.85*(x1-x0)*w:
                            continue
                        if not lines or row>lines[-1][-1]+1:
                            lines.append([])
                        lines[-1].append(row)
                    lines=[line for line in lines if 3<=len(line)<=max(6,.21*w)]
                    if len(lines)!=1:
                        return frozenset()
                    points=[(a,b) for a,b in points if b in lines[0]]
                if len(points)<20:
                    return frozenset()
                ox=min(a for a,b in points)
                oy=min(b for a,b in points)
                return frozenset((a-ox,b-oy) for a,b in points)
            price=glyph(.07,.93,.055,(h-3)/w,green)
            # Keep two text lines, exclude white frame and close icon.
            title_ink={(a,b) for b in range(y-round(1.25*w),y-round(.88*w))
                       for a in range(x+round(.10*w),x+round(2.55*w))
                       if min(rgb(a,b))>145}
            counts={row:sum(v==row for u,v in title_ink) for row in {v for u,v in title_ink}}
            title=p.upgrade_title({(u,v) for u,v in title_ink
                                   if 2<=counts[v]<.78*2.37*w})
            if price and title:
                matches[left+x+w//2,top+(y+v)//2]=title
    if len(matches)==1:
        return next(iter(matches.items()))


class Upgrade:
    # One selection and its recorded sequence of purchases, replay-local.
    def __init__(self,capture,expected):
        self.capture=capture
        self.pos=expected
        self.sample=None
        self.opened_scene=None

    def read(self):
        return read_upgrade(self.capture,self.pos)

    def close(self,a,b):
        return bool(a and b and math.dist(a[0],b[0])<=2
                    and p.same_upgrade_title(a[1],b[1]))

    def same(self,current):
        return self.sample and self.close((self.pos,self.sample),current)

    def changed(self,current):
        return bool(current and math.dist(current[0],self.pos)<=2
                    and p.same_upgrade_title(self.sample,current[1],1))

    def scene_ok(self,frame,context,minimum):
        if context>=max(.65,minimum):
            return True
        # The panel was confirmed twice immediately after selection.
        # Never update this reference on later purchases or failed reads.
        return (self.opened_scene is not None and context>=max(.60,minimum)
                and p.dist2(self.opened_scene,p.scene(frame))<=24**2)

    def accept(self,current):
        self.pos,self.sample=current



def balance(grab):
    """Use the bundled dollar glyphs only when the HUD can be read."""
    capture=getattr(grab,'__self__',None)
    if not hasattr(capture,'region') or not hasattr(capture,'target'):
        return None
    width,height=capture.target.size
    if width<900 or height<500:
        return None
    import night
    # The generic recorder is not fixed to Night 1's 1920×1080 HUD.
    # Read a proportionate, bounded central badge and reject mixed glyphs.
    badge_w=min(320,round(width*208/2048))
    badge_h=min(180,round(height*56/1152))
    top=round(height*194/1152)
    raw=capture.region((width-badge_w)//2,top,badge_w,badge_h)
    amount=night.money_responsive(raw,badge_w,badge_h)
    if amount is None:
        amount=night.hud_amount(raw,badge_w,badge_h)
    if amount is None:
        bw,bh=min(320,round(width*.128)),min(180,round(height*.077))
        retry=capture.region((width-bw)//2,round(height*.155),bw,bh)
        amount=night.aligned_amount(retry,bw,bh)
    if amount is not None or (width,height)!=(1920,1080):
        return amount
    return night.money(capture.region(width//2-150,195,300,55))


def expense(samples,when,released):
    before=[v for ts,v in samples if when-.38<=ts<when]
    after=[v for ts,v in samples if released+.12<=ts<=released+.85]
    if len(before)<2 or len(after)<2 or before[-1] is None or before[-1]!=before[-2]:
        return None
    for a,b in zip(after,after[1:]):
        if a is not None and a==b and 0<=a<before[-1]:
            return before[-1]-a


def funds_ready(step,grab,halt,target,report,idx,card=None):
    if card is not None and step.preview and getattr(target,'kind',None)=='roblox':
        import cardhud
        capture=getattr(grab,'__self__',None)
        guard(target,halt,step.pos)
        price=cardhud.read(capture,card.anchor)
        if price:
            halt.wait(.09)
            guard(target,halt,step.pos)
            if price==cardhud.read(capture,card.anchor):
                amount=balance(grab)
                if amount is not None:
                    if amount>=price:return True
                    report('status','Шаг %d · баланс %d · цена HUD %d'%(idx,amount,price))
                    halt.wait(.25)
                    return False
    if not step.spend or not (step.preview or step.object_kind=='menu'):
        return True
    guard(target,halt,step.pos)
    amount=balance(grab)
    if amount is None or amount>=step.spend:
        return True
    halt.wait(.08)
    guard(target,halt,step.pos)
    if balance(grab)!=amount:
        return False
    report('status','Шаг %d. Баланс %d. Жду %d по записи.' % (idx,amount,step.spend))
    halt.wait(.25)
    return False


def record(target, grab, halt, report, name,finish=None):
    frames = deque(maxlen=78)
    cursors = deque(maxlen=frames.maxlen)
    outcomes = []
    steps = []
    start = clock()
    next_frame = 0.
    watch = None
    states = {k:down(k) for k in (1,2,F8)}
    pressed_at = {}
    prior=None
    released=None
    finishing=False
    start_view=None
    amounts=deque(maxlen=32)
    next_cash=0.
    purchase=None
    clean_card=prior_clean=None
    field_frames=deque(maxlen=36)
    proof=None
    first_proof=None
    saw_placement=False
    def finish_step():
        nonlocal first_proof,saw_placement
        if prior is not None and released is not None:
            p.learn_effect(steps[-1],target.size,prior,released,outcomes)
            if target.kind=='roblox':
                placement.learn_map(steps,target.size,prior)
                if 'map_view' in steps[-1] and not saw_placement:
                    saw_placement=True
                    if proof is not None and proof['index']==len(steps)-1:
                        first_proof=proof
                if purchase:
                    steps[-1]['spend']=purchase
    report('status','Запись началась. F8 — индикатор, End — сохранить.')
    while True:
        t = clock()-start
        if halt.is_set():
            raise Stopped()
        target.check()
        # A short End request must survive until the pending click
        # is released, validated and included in the recording.
        finishing=finishing or stop_key() or (finish is not None and finish.is_set())
        if t>=p.MAX_TIME:
            raise RuntimeError('Достигнут предел записи. Запиши уровень по частям.')
        for k in states:
            state = down(k)
            if not finishing and state and not states[k]:
                pos = target.local()
                if k==F8:
                    watch = pos
                    report('status','Индикатор выбран для следующего клика.')
                else:
                    if len(steps)>=p.LIMIT:
                        raise RuntimeError('Достигнут предел в 1500 действий. Запиши уровень по частям.')
                    if not frames:
                        raise RuntimeError('Первый клик сделан слишком рано. Подожди секунду после F6.')
                    if pressed_at:
                        raise RuntimeError('Записывай по одной кнопке за раз.')
                    finish_step()
                    prior_clean=clean_card
                    clean_card=None
                    prior=frames[-1][1]
                    if target.kind=='roblox':
                        ax,ay=p.point(pos,target.size)
                        # Before the next click only a plausible speed-control
                        # action can keep this first field observation open.
                        # Its actual fixed HUD transition is verified at End.
                        if proof is not None and not proof['closed']:
                            if k==1 and watch is None and 5<=ax<=19 and 136<=ay<=148:
                                proof['bridges'].append((len(steps),t))
                            else:
                                proof['closed']=True
                                if first_proof is not proof:
                                    proof=None
                        if not saw_placement and proof is None and k==1:
                            if 70<=ax<=250 and ay>=144:
                                from map_calibration import recording_frames
                                clean_card=recording_frames(field_frames)
                            elif prior_clean and watch is None and 54<=ax<266 and 38<=ay<140:
                                pic=p.response(prior,(ax,ay))
                                cells=[i for i in range(0,11*96,3) if 9<=i//3%32<=22 and placement.green(pic,i)]
                                if len(cells)>=12 and len({i//96 for i in cells})>=6:
                                    proof=dict(index=len(steps),clean=prior_clean,before=prior,
                                               release=None,frames=[],cash=list(amounts),bridges=[],closed=False)
                    purchase=None
                    released=None
                    outcomes.clear()
                    # Practice tiles change on a timer, never on hover. A
                    # disabled tile must stay a negative example in any order.
                    hover=cursors if target.kind=='roblox' else None
                    steps.append(p.teach(t,'left' if k==1 else 'right',pos,target.size,frames,watch,hover))
                    steps[-1]['target_view']=p.pack(p.detail(prior,p.point(pos,target.size)))
                    if target.kind=='roblox' and k==1 and watch is None:
                        if 70<=ax<=250 and 144<=ay<=176:
                            import unitmemory
                            unitmemory.remember(steps[-1],prior,ax)
                        side=p.side_panel(prior,p.point(pos,target.size))
                        if side:
                            steps[-1]['side_panel']=side
                            report('log','Шаг %d. Записал прокачку через правую панель.' % len(steps))
                        panel=None if side else read_upgrade(getattr(grab,'__self__',None),pos)
                        if panel:
                            (cx,cy),_=panel
                            if abs(cx-pos[0])<=16 and abs(cy-pos[1])<=5:
                                steps[-1]['upgrade_button']=True
                    pressed_at[k] = (pos,t)
                    watch = None
                    report('status','Записано действий: %d. End — сохранить.' % len(steps))
                    frames.clear()
                    cursors.clear()
                    next_frame = 0.
            if k in pressed_at and state and t-pressed_at[k][1]>.65:
                raise RuntimeError('Долгое удержание. Нужны одиночные клики.')
            if k in pressed_at and not state:
                released=t
                if proof is not None and proof['index']==len(steps)-1:
                    proof['release']=t
                origin, when = pressed_at.pop(k)
                endpos = target.local()
                if t-when>.65 or math.dist(origin,endpos)>25:
                    raise RuntimeError('Долгое удержание или перетаскивание. Нужны одиночные клики.')
            states[k] = state
        if finishing and not pressed_at:
            if not steps:
                raise RuntimeError('Нет действий для сохранения.')
            finish_step()
            end = p.pack(p.scene(grab()))
            doc=dict(version=2,name=name,target=target.kind,size=list(target.size),
                     end_time=round(t,4),end=end,start_view=start_view,steps=steps)
            if target.kind=='roblox':
                from map_calibration import learn_recording
                evidence=None
                checked_doc=doc
                candidate=first_proof if first_proof is not None else proof
                if candidate is not None and candidate['release'] is not None:
                    index=candidate['index']
                    end_of_evidence=float('inf')
                    for j,when in candidate['bridges']:
                        try:
                            speed=p.fixed_control(p.Step(steps[j],target.size),False)
                        except (ValueError,TypeError,KeyError):
                            speed=None
                        if speed is None or speed.kind!='speed':
                            end_of_evidence=when
                            break
                    observations=tuple((ts,img) for ts,img in candidate['frames'] if ts<end_of_evidence)
                    if observations and 'map_view' not in steps[index]:
                        # A quickly following confirmed speed click may have
                        # closed the ordinary result window too early.
                        checked_steps=steps.copy()
                        checked_steps[index]=steps[index].copy()
                        p.learn_effect(checked_steps[index],target.size,candidate['before'],
                                       candidate['release'],observations)
                        placement.learn_map(checked_steps[:index+1],target.size,candidate['before'])
                        checked_doc=dict(doc,steps=checked_steps)
                    paid=expense([(ts,n) for ts,n in candidate['cash'] if ts<end_of_evidence],
                                 steps[index]['t'],candidate['release'])
                    evidence=(index,candidate['clean'],candidate['before'],observations,paid)
                def still_recording():
                    # Only recorded memory is read after End.
                    if halt.is_set():
                        raise Stopped()
                try:
                    learned=learn_recording(checked_doc,evidence,still_recording,report)
                except (ValueError,TypeError,KeyError):
                    learned=None
                    report('log','Первый ракурс не сохранён: ориентиры не прошли проверку. Обычная запись сохранена.')
                still_recording()
                if learned is not None:
                    doc=checked_doc
                    doc['learned_view']=learned
            return doc
        if t>=next_frame:
            frame = grab()
            if target.kind=='roblox' and t>=next_cash:
                cash=balance(grab)
                amounts.append((t,cash))
                if proof is not None and not proof['closed'] and len(proof['cash'])<56:
                    proof['cash'].append((t,cash))
                next_cash=t+.09
                if released is not None and t-released<=1.05 and purchase is None:
                    purchase=expense(amounts,steps[-1]['t'],released)
            if start_view is None:
                start_view = p.pack(p.start_view(frame))
            sample=(clock()-start,frame)
            frames.append(sample)
            if target.kind=='roblox':
                if not saw_placement:
                    field_frames.append(sample)
                if proof is not None and not proof['closed'] and proof['release'] is not None:
                    begun=proof['release']
                    sampled=proof['frames']
                    if (.17<=sample[0]-begun<=2.10 and len(sampled)<19
                            and (not sampled or sample[0]-sampled[-1][0]>=.10)):
                        sampled.append(sample)
            try:
                cursors.append(target.local())
            except RuntimeError:
                cursors.append(None)
            if released is not None and t-released<=1.05:
                outcomes.append(sample)
            next_frame = t+.035
        halt.wait(.004)


def guard(target,halt,pos=None):
    check_stop(halt)
    target.check()
    if pos is not None and target.local()!=pos:
        raise RuntimeError('Курсор перемещён вручную. Выполнение остановлено.')


def wait_focus(target,halt,report,message=None):
    """Wait for a new F7 edge in the original window. Never activate it ourselves."""
    report('paused',message or 'Пауза. Вернись в игру и нажми F7. End — стоп.')
    began=clock()
    armed=False
    while True:
        halt.wait(.02)
        try:
            guard(target,halt)
        except FocusLost:
            armed=False
            continue
        if not down(F7):
            armed=True
        elif armed and not down(1) and not down(2):
            target.check()
            report('resumed','Продолжаю. Заново проверяю экран.')
            return clock()-began


def aim_at(target,pos,halt,delay_ms=120):
    """Wait for actual arrival, then hold the point continuously for the selected delay."""
    delay=max(50,min(500,int(delay_ms)))/1000.
    guard(target,halt)
    if hasattr(target,'approach'):
        target.approach(pos,halt)
        guard(target,halt)
    target.aim(pos)
    start=clock()
    arrived=None
    while True:
        guard(target,halt)
        actual=target.local()
        now=clock()
        if actual==pos:
            if arrived is None:
                arrived=now
            if now-arrived>=delay:
                return
        elif arrived is not None:
            raise RuntimeError('Курсор ушёл с цели во время паузы. Клик отменён.')
        elif now-start>.65:
            raise TimeoutError('Курсор не достиг нужной точки. Клик отменён.')
        halt.wait(.008)


def native_base(grab,pos):
    """Sample the thin floor marker before it is lost in 320x180 capture."""
    capture=getattr(grab,'__self__',None)
    if not hasattr(capture,'region') or not hasattr(capture,'target'):
        return None
    width,height=capture.target.size
    unit=min(14,height/180)
    if unit<3:
        return None
    rx,ry=round(10*unit),round(3*unit)
    x,y=pos
    if x<rx or y<ry or x+rx>width or y+ry>height:
        return None
    raw=capture.region(x-rx,y-ry,2*rx,2*ry)
    white=set()
    for i in range(0,len(raw),4):
        b,g,r=raw[i:i+3]
        if min(b,g,r)>=190 and max(b,g,r)-min(b,g,r)<34:
            white.add((i//4%(2*rx)-rx,i//4//(2*rx)-ry))
    # A thin, wide outline with two arms and a lower central point.
    if not 2*unit**2<=len(white)<=25*unit**2:
        return set()
    for sign in (-1,1):
        arm={x for x,y in white if 3*unit<=sign*x<=9*unit and abs(y)<=2*unit}
        if len(arm)<2*unit:
            return set()
    if (sum(abs(x)<=2*unit and y>=unit*.5 for x,y in white)<unit
            or len({y for x,y in white})<unit):
        return set()
    return white


def purchase_marker(step,grab,frame,old_cash,label_seen):
    if placement.placement_label(frame) or step.context(frame)<step.scene_min:
        return None
    patch=p.response(frame,step.anchor)
    mask=step.effect.mask
    if len(mask)<10 or sum(placement.green(patch,j) for j in mask)>.15*len(mask):
        return None
    marker=native_base(grab,step.pos)
    if not marker:
        return None
    cash=balance(grab) if old_cash is not None else None
    if cash is not None and step.spend:
        if old_cash-cash!=step.spend:
            return None
    elif not label_seen:
        # A missing Placed label is common with older recordings. Require
        # the new native outline AND a second, coarse base at the cursor.
        pressed=step.effect.pressed
        pixels=placement.base_pixels(patch)
        if (not pressed or len(placement.base_pixels(pressed))>=4
                or not (placement.has_base(pixels) or placement.partial_base(pixels))
                or sum(placement.green(pressed,j) for j in mask)<max(10,.45*len(mask))):
            return None
    return marker


def act(target,grab,halt,report,step,idx,threshold,retry,strict_result,next_step=None):
    """Only retry an unchanged, verified target. A focus interruption disarms retry."""
    def next_visible(img):
        if next_step and next_step.eligible(img,threshold):
            return next_step.anchor
        if opening and hasattr(target,'size'):
            found=placement.Map.find_object(next_step,img,threshold,target.size,
                                            lambda:check_stop(halt))
            if found:
                return found.anchor

    opening_side=bool(next_step and getattr(next_step,'side',None)
                      and not getattr(step,'side',None) and not step.preview
                      and step.button=='left' and step.pos==step.watch
                      and 22<=step.anchor[0]<p.W-22 and 22<=step.anchor[1]<114)
    opening=(opening_side or (step.object_kind=='unit' and next_step is not None
                              and next_step.object_kind=='menu'))
    opening_panel=next_step.upgrade if opening else None
    side=getattr(step,'side',None)
    side_candidate=(getattr(step,'side_hint',False) and not step.preview and
                    (getattr(step,'linked',False) or getattr(step,'upgrade_button',False)))
    buying=step.upgrade if step.upgrade and step.upgrade.sample else None
    unarmed_upgrade=getattr(step,'upgrade_button',False) and not (side or buying or side_candidate)
    side_before=None
    selection_map=None
    if side or buying or unarmed_upgrade:
        retry=False
    if step.object_kind or opening_side:
        retry=False

    label_seen=False
    base_before=old_cash=None
    def press(attempt):
        nonlocal base_before,old_cash
        nonlocal label_seen,side_before,side,retry,selection_map
        guard(target,halt,step.pos)
        frame=grab()
        if not side and side_candidate and p.side_panel(frame,step.anchor,after=True):
            side=True
            retry=False
        if unarmed_upgrade or (getattr(step,'upgrade_button',False) and not (side or buying)):
            raise RuntimeError('Upgrade not armed: unit title and level could not be verified.')
        if side:
            side_before=step.arm_side(frame)
            if side_before is None:
                raise RuntimeError('Selected unit or level could not be verified before upgrade.')
        reason=step.inspect(frame,threshold)[2]
        if reason:
            raise RuntimeError('Шаг %d. Клик отменён, %s.' % (idx,reason))
        # If the expected right-hand unit panel is already visible, pressing
        # the previous field point could deselect it. Do not send that press.
        if (opening_side and p.side_panel(frame,next_step.anchor,after=True)
                or opening and not opening_side and ((opening_panel and opening_panel.read()) or next_visible(frame))):
            raise RuntimeError('Шаг %d. Меню изменилось перед нажатием. Выбор отменён.' % idx)
        # For old recordings without a result, only a newly visible next
        # target can confirm an intermediate step. A disappearing menu cannot.
        if not side and not buying and not opening_side and not step.effect and strict_result and (not next_step or next_visible(frame)):
            raise RuntimeError('Шаг %d. Нет образца результата, переход нельзя проверить. Клик отменён.' % idx)
        report('status','Шаг %d. %s' % (idx,'Повторяю один раз…' if attempt else 'Нажимаю…'))
        if opening_side:
            selection_map=p.side_field(frame)
        if step.preview:
            label_seen=placement.placement_label(frame)
            step.effect.pressed=p.response(frame,step.anchor)
            if isinstance(step.effect,placement.Preview):
                base_before=native_base(grab,step.pos)
                old_cash=balance(grab)
                step.effect.pre_cash=old_cash
                step.effect.had_marker=bool(base_before)
        guard(target,halt,step.pos)
        target.click(step,halt)

    paused=0.
    for attempt in range(2):
        try:
            press(attempt)
        except FocusLost:
            if attempt:
                # Restarting this step on F7 would reset its retry limit.
                raise RuntimeError('Шаг %d. Фокус потерян перед повтором. Проход остановлен.' % idx)
            raise
        start=clock()
        if not side and not step.effect and not strict_result and not buying and not opening:
            return paused,start
        stable=None
        popup=None
        first_panel=None
        first_unit=None
        marker=None
        next_probe=0.
        unchanged=True
        pos=step.pos
        limit=max(1.45,step.effect.delay*2+.6) if step.effect else 1.8
        if step.object_kind or step.preview:
            limit=max(limit,3.0)
        if side or buying or opening_side:
            limit=max(limit,5.0)
        if not side and not buying and step.object_kind=='menu' and not step.effect and strict_result and next_step:
            # A last upgrade may have no visible change until the victory
            # screen. Observe without sending anything, up to its recorded time.
            limit=max(limit,min(180.,next_step.t-step.t+p.TIMEOUT))
            report('status','Шаг %d. Жду следующего состояния до %d с. End — стоп.' %
                   (idx,math.ceil(limit)))
        report('status','Шаг %d. Нажатие отправлено, жду результата.' % idx)
        while clock()-start<limit:
            halt.wait(.035)
            try:
                guard(target,halt,pos)
                img=grab()
            except FocusLost:
                duration=wait_focus(target,halt,report)
                paused+=duration
                start+=duration
                unchanged=False
                pos=stable=marker=None
                continue
            t=clock()
            if t-start>=3.0 and step.object_kind=='menu' and not step.effect:
                # The pointer remains guarded during long passive waits.
                halt.wait(.065)
            panel=None
            if opening and not opening_side:
                panel=opening_panel.read() if opening_panel else None
                visible=panel[0] if panel else next_visible(img)
                if visible!=popup or (panel and not opening_panel.close(first_panel,panel)) or (first_panel and not panel):
                    stable=None
                    popup=visible
                    first_panel=panel
            if opening_side:
                updated=next_step.arm_side(img,opening=True) if p.same_side_field(selection_map,img) else None
                result='after' if updated else 'unknown'
                if result=='after' and not p.same_upgrade_title(popup,updated):
                    popup=updated
                    stable=None
            elif side:
                updated=(step.side_reader(img,step.anchor,after=True) if step.side_reader
                         else p.side_title(p.side_panel(img,step.anchor,after=True)))
                chain=getattr(step,'side_chain',None)
                matched=(p.same_upgrade_title(side_before,updated,1) and
                         (chain is None or p.same_side_field(chain[1],img)))
                result='after' if matched else 'unknown'
                if result=='after' and not p.same_upgrade_title(popup,updated):
                    popup=updated
                    stable=None
            elif buying:
                panel=buying.read() if buying.scene_ok(img,step.context(img),step.scene_min) else None
                result='after' if buying.changed(panel) else 'unknown'
                if result=='after' and not buying.close(popup,panel):
                    popup=panel
                    stable=None
            elif (opening and popup or
                    step.object_kind=='menu' and next_step and next_step.object_kind=='menu'
                    and next_step.anchor==step.anchor and step.menu_state(img) is False
                    and next_step.menu_state(img) is True and next_visible(img)):
                result='after'
            elif opening and getattr(next_step,'side',None):
                result='unknown'
            elif step.effect:
                result=step.effect.state(img)
                if (step.preview and result=='unknown' and step.context(img)>=step.scene_min
                        and step.effect.placed_base(img)):
                    result='after'
            else:
                result='after' if next_visible(img) else 'unknown'
            native_confirmed=False
            if (step.preview and base_before==set() and result!='after'
                    and t-start>=.12 and t>=next_probe):
                next_probe=t+.09
                try:
                    current=purchase_marker(step,grab,img,old_cash,label_seen)
                except FocusLost:
                    current=None
                if current and marker and len(current & marker)>=.65*max(len(marker),len(current)):
                    native_confirmed=True
                    result='after'
                else:
                    stable=None
                    marker=current
                if current:
                    next_probe=t
            if label_seen and placement.placement_label(img):
                result='unknown'
            if result=='after':
                unchanged=False
                if stable is None:
                    stable=t
                    if step.preview:
                        first_unit=p.response(img,step.anchor)
                if t-stable>=.075:
                    if step.preview:
                        if native_confirmed:
                            report('log','Шаг %d. Подтверждена новая звезда в исходном разрешении.' % idx)
                        patch=p.response(img,step.anchor)
                        step.effect.unit=placement.LiveUnit(step.anchor,patch,step.effect,first_unit)
                        if step.effect.unit.marked:
                            report('log','Шаг %d. Видна метка под юнитом.' % idx)
                        elif step.effect.unit.partial:
                            report('log','Шаг %d. Подтверждены силуэт и часть метки под юнитом.' % idx)
                        elif step.effect.unit.score(img)>=.82:
                            report('log','Шаг %d. Запомнил силуэт без метки.' % idx)
                    if opening_side:
                        if getattr(next_step,'side_chain',None) is not None:
                            next_step.side_chain[:]=popup,p.side_field(img)
                        report('log','Step %d. Selected unit and current level confirmed.' % idx)
                    elif side:
                        if getattr(step,'side_chain',None) is not None:
                            step.side_chain[0]=popup
                        report('log','Шаг %d. Прокачка справа подтверждена по уровню, цене и характеристикам.' % idx)
                    elif buying:
                        buying.accept(panel)
                        report('log','Шаг %d. Цена и характеристики изменились.' % idx)
                    elif opening and panel:
                        opening_panel.accept(panel)
                        opening_panel.opened_scene=p.scene(img)
                        report('log','Шаг %d. Нашёл кнопку улучшения на панели.' % idx)
                    elif opening and popup and popup!=next_step.anchor:
                        report('log','Шаг %d. Меню открыто со смещением.' % idx)
                    report('status','Шаг %d. Результат подтверждён.' % idx)
                    return paused,start
            else:
                stable=None
                if t-start>.15 and (result!='before' or not step.eligible(img,threshold)):
                    unchanged=False
        if not (retry and not attempt and unchanged and step.effect and not step.preview and step.button=='left'):
            break
    error=PlacementUnconfirmed if step.preview else Stalled
    raise error('Шаг %d. Нет ожидаемого результата. Попыток: %d. Проверь выбор в игре.' %
                       (idx,attempt+1))


def scores(step,frame,threshold):
    local,context,reason=step.inspect(frame,threshold)
    return 'точка %d%%  ·  сцена %d%%  ·  %s' % (
        round(100*local),round(100*context),reason or 'совпадение')


def verify_end(target,grab,halt,report,profile,earliest,deadline,monitor=None):
    report('status','Сверяю финальный экран…')
    streak=0
    while clock()<deadline:
        try:
            guard(target,halt)
            # A faster win can disappear before the recorded end time.
            if monitor:
                monitor()
            if clock()>=earliest:
                streak=streak+1 if profile.matches_end(grab()) else 0
                if streak>=3:
                    return 'Выполнено действий: %d. Финальный экран похож на образец.' % len(profile.steps)
        except FocusLost:
            paused=wait_focus(target,halt,report)
            earliest+=paused
            deadline+=paused
            streak=0
        halt.wait(.04)
    raise FinalMismatch('Все клики выполнены. Финальный экран не совпал с примером.')


def map_selected(profile,frame,threshold):
    first=profile.steps[0]
    if not getattr(getattr(first, 'effect', None),'map_selector',False) or len(profile.steps)<2:
        return False
    second=profile.steps[1]
    return (first.context(frame)>=first.scene_min and first.effect.map_mark(p.response(frame,first.anchor),'green')
            and second.context(frame)>=.90 and second.effect.state(frame)=='before'
            and (second.eligible(frame,threshold) or second.can_probe(frame,threshold)))


def keep_menu_open(profile,frame):
    first=profile.steps[0]
    if not getattr(getattr(first, 'effect', None),'map_selector',False):
        return False
    local,context=first.compare(frame)
    return local>=.90 and context>=.90


def menu_reset(profile,frame,threshold):
    """After F7, recover only a closed initial selection menu, never a later purchase."""
    if profile.target!='roblox' or len(profile.steps)<3:
        return False
    first,second=profile.steps[:2]
    return (first.effect is not None and second.effect is not None and
            first.button==second.button=='left' and first.anchor[1]<100 and
            second.anchor[0]>first.anchor[0]+30 and
            first.compare(frame)[1]>.97 and
            (first.can_hover(frame) or first.eligible(frame,threshold)) and
            first.effect.state(frame)!='after' and second.compare(frame)[0]<.25 and
            max(p.patch(frame,second.key))<40 and max(second.net.centers[0])>125)


def uncover(world,index,frame,target,grab,halt,report,expected):
    """Only hover after a confirmed card, never click or change the camera."""
    if world.fixed_view or index not in world.masks or index not in world.parking:
        return frame,expected
    source=getattr(world,'recovered',{}).get(index,world.profile.steps[index])
    anchor=source.anchor
    def covered(img):
        if placement.blocked_preview(img):
            return True
        if not world.clear_overlay or world.parking[index] or world.placed or not world.turns_left:
            return False
        card=world.follow(index-1)
        return (expected==card.pos and source.context(img)>=source.scene_min and
                card.effect.state(img) in ('before','after') and
                placement.large_preview(img,p.point(card.pos,target.size)))
    if not covered(frame):
        return frame,expected
    if index not in world.parking_spots:
        wall=placement.wall_side(frame) or placement.tall_preview_side(frame)
        if world.clear_overlay and not wall:
            wall=-1 if expected[0]>=target.size[0]//2 else 1
        if wall:
            # Both hovers stay on the open side, clear of the HUD and avatar.
            spots=((52,94),(98,56)) if wall<0 else ((268,94),(222,56))
        else:
            side=52 if anchor[0]>=p.W//2 else p.W-52
            spots=((side,64),(p.W-side,96))
        world.parking_spots[index]=spots
    spots=world.parking_spots[index]
    for n in range(world.parking[index],len(spots)):
        guard(target,halt,expected)
        if down(1) or down(2):
            raise RuntimeError('Кнопка мыши нажата. Отвод курсора отменён.')
        halt.wait(.055)
        guard(target,halt,expected)
        frame=grab()
        if not covered(frame):
            return frame,expected
        x,y=spots[n]
        if math.dist((x,y),anchor)<35:
            y=116 if anchor[1]<85 else 48
        dest=(round(target.size[0]*x/p.W),round(target.size[1]*y/p.H))
        report('status','Шаг %d. Силуэт закрыл карту. Отвожу курсор без клика.' % (index+1))
        world.parking[index]=n+1
        world.clear_overlay=False
        guard(target,halt,expected)
        aim_at(target,dest,halt,160)
        expected=dest
        guard(target,halt,expected)
        frame=grab()
        if not placement.blocked_preview(frame):
            return frame,expected
    return frame,expected


def reveal_later_placement(world,index,frame,target,grab,halt,report,pos):
    """One optional hover to uncover a later placement after a failed direct fit."""
    if (world.fixed_view or target.kind!='roblox' or not world.placed or pos is None
            or index not in world.parking or world.parking[index]
            or index not in world.masks or index<=min(world.masks)
            or not any(j<index for j in world.placed)):
        return frame,pos
    card=world.follow(index-1)
    if pos!=card.pos or not isinstance(card.effect,p.HUD) or card.effect.kind!='card':
        return frame,pos
    source=world.recovered.get(index,world.profile.steps[index])
    key=p.point(card.pos,target.size)
    def selected(img):
        return (card.effect.state(img)=='after'
                and min(source.context(img),card.context(img))>=max(.64,source.scene_min))
    def obstruction(img):
        if not selected(img):
            return 0
        rows,outside=placement.preview_extent(img,key)
        return rows if rows>=12 and outside>=16 else 0
    before=obstruction(frame)
    if not before:
        return frame,pos
    guard(target,halt,pos)
    if down(1) or down(2):
        return frame,pos
    halt.wait(.065)
    guard(target,halt,pos)
    latest=grab()
    stable=obstruction(latest)
    if not stable or down(1) or down(2):
        return latest,pos
    baseline=min(before,stable)
    # This is not a potential placement point. Do not pan or send a click.
    # No further cursor searching; it may still be covered after the move.
    neutral=(round(target.size[0]*(p.W-16)/p.W),round(target.size[1]*24/p.H))
    world.parking[index]=2
    world.revealed_cards[index]=(card.effect,key,baseline)
    report('status','Шаг %d. Силуэт закрыл обзор. Отвожу курсор без клика.' % (index+1))
    guard(target,halt,pos)
    aim_at(target,neutral,halt,160)
    guard(target,halt,neutral)
    fresh=grab()
    if card.effect.state(fresh)!='after':
        report('log','Шаг %d. После отвода карточка не подтверждена; клика не было.' % (index+1))
    elif not placement.preview_cleared(fresh,key,baseline):
        report('log','Шаг %d. Обзор не освободился; клика не было.' % (index+1))
    else:
        report('log','Шаг %d. Обзор освободился, заново проверяю карту и точку.' % (index+1))
    return fresh,neutral


def try_nearby(world,index,step,frame,target,grab,halt,report,delay_ms):
    if (world.fixed_view or index not in world.parking or
            (not world.unlimited and len(world.probes.get(index,()))>=16)):
        return None
    card=world.follow(index-1)
    def red(img):
        return (step.context(img)>=step.scene_min and card.effect.state(img)=='after'
                and step.effect.occupied(img))
    if not red(frame):
        return None
    guard(target,halt,step.pos)
    halt.wait(.065)
    guard(target,halt,step.pos)
    if not red(grab()):
        return None
    moved=world.nearby(index,step)
    if not moved and world.unlimited:
        world.probes.pop(index,None)
    if moved:
        report('log','Шаг %d. Красный силуэт. Проверяю рядом без клика, X %d, Y %d.' %
               (index+1,*moved.pos))
        guard(target,halt,step.pos)
        if down(1) or down(2):
            raise RuntimeError('Кнопка мыши нажата. Поиск места отменён.')
        aim_at(target,moved.pos,halt,max(150,delay_ms))
        guard(target,halt,moved.pos)
        return moved


LEFT,RIGHT=0x25,0x27
CAMERA_LIMIT=7


class Keyboard(C.Structure):
    _fields_=[('vk',T.WORD),('scan',T.WORD),('flags',D),('time',D),('extra',T.WPARAM)]


class KeyInput(C.Structure):
    class Payload(C.Union):
        _fields_=[('keyboard',Keyboard),('mouse',Mouse)]
    _fields_=[('type',D),('payload',Payload)]


def arrow(keycode,release):
    if keycode not in (LEFT,RIGHT):
        raise ValueError('Ожидалась стрелка камеры.')
    event=KeyInput()
    event.type=1
    event.payload.keyboard=Keyboard(keycode,0,1|(2 if release else 0),0,0)
    if send(1,C.cast(C.byref(event),C.POINTER(Input)),C.sizeof(event))!=1:
        raise RuntimeError('Windows отклонила ввод стрелки камеры.')


def adjust_view(target,halt,pos,dx=0,dy=0,wheel=0):
    """Ordinary wheel and right-button camera controls with guaranteed release."""
    guard(target,halt,pos)
    if any(down(k) for k in (1,2,LEFT,RIGHT,0x10,0x11,0x12,0x5b,0x5c)):
        raise RuntimeError('Отпусти кнопки мыши и модификаторы для обзора.')
    if wheel:
        for _ in range(min(5,abs(wheel))):
            guard(target,halt,pos)
            event=Input(0,Mouse(0,0,(-120 if wheel<0 else 120)&0xffffffff,0x0800,0,0))
            if send(1,C.byref(event),C.sizeof(Input))!=1:
                raise RuntimeError('Windows отклонила прокрутку.')
            halt.wait(.04)
        return
    mouse_event(0x0008)
    try:
        halt.wait(.04)
        for j in range(8):
            guard(target,halt)
            x,y=target.local()
            if abs(x-pos[0])>abs(dx)*2+35 or abs(y-pos[1])>abs(dy)*2+35 or down(1):
                raise RuntimeError('Курсор перемещён вручную. Обзор остановлен.')
            mouse_event(1,round(dx/8),round(dy/8))
            halt.wait(.012)
    finally:
        try:mouse_event(0x0010)
        except RuntimeError:mouse_event(0x0010)
    halt.wait(.07)
    guard(target,halt)
    aim_at(target,pos,halt,55)


def turn_camera(target,halt,pos,drift):
    guard(target,halt,pos)
    if any(down(k) for k in (1,2,LEFT,RIGHT,0x10,0x11,0x12,0x5b,0x5c)):
        raise RuntimeError('Отпусти кнопки мыши, стрелки и модификаторы. Доворот отменён.')
    direction=LEFT if drift<0 else RIGHT
    duration=min(.105,max(.035,abs(drift)*.0015))
    guard(target,halt,pos)
    arrow(direction,False)
    try:
        until=clock()+duration
        while clock()<until:
            guard(target,halt,pos)
            halt.wait(.005)
    finally:
        # A key-up must be sent even after End, focus loss or a manual move.
        try:
            arrow(direction,True)
        except RuntimeError:
            arrow(direction,True)
    guard(target,halt,pos)
    halt.wait(.18)
    guard(target,halt,pos)


def drag_camera(target,halt,pos,amount,selected,sweep=None):
    """Guard both short and scanning horizontal drags over the playfield."""
    def free():
        if any(down(k) for k in (1,2,LEFT,RIGHT,0x10,0x11,0x12,0x5b,0x5c)):
            raise RuntimeError('Отпусти кнопки мыши и клавиатуры для поворота камеры.')
    guard(target,halt,pos)
    free()
    width,height=target.size
    start=(width//2,round(height*.40))
    if sweep and .12*width<pos[0]<.88*width and .28*height<pos[1]<.70*height:
        start=pos
    aim_at(target,start,halt,90)
    guard(target,halt,start)
    if not selected():
        guard(target,halt,start)
        aim_at(target,pos,halt,90)
        return False
    guard(target,halt,start)
    free()
    dx=int(math.copysign(min(6,max(2,round(abs(amount)/8))),amount))
    def check_drag():
        guard(target,halt)
        x,y=target.local()
        # The game may lock the cursor at the start during a camera drag.
        if abs(x-start[0])>width*.09 or abs(y-start[1])>height*.025 or down(1):
            raise RuntimeError('Курсор ушёл из зоны поворота. Доворот остановлен.')
    mouse_event(0x0008)
    try:
        halt.wait(.035)
        if sweep:
            sweep(check_drag)
        else:
            for _ in range(5):
                check_drag()
                mouse_event(0x0001,dx,0)
                halt.wait(.014)
        check_drag()
    finally:
        try:
            mouse_event(0x0010)
        except RuntimeError:
            mouse_event(0x0010)
    halt.wait(.08)
    check_drag()
    aim_at(target,pos,halt,150)
    guard(target,halt,pos)
    return True



def scan_camera(world,index,frame,target,grab,halt,report,pos,direction):
    """One local, measured adjustment sequence. Never rank unlocalized views."""
    if (world.scan_used or not world.turns_left or world.fixed_view or world.placed
            or not world.turn_candidate or index!=min(world.masks)
            or index not in world.parking or target.kind!='roblox' or not hasattr(target,'aim')):
        return
    card=world.follow(index-1)
    source=getattr(world,'recovered',{}).get(index,world.profile.steps[index])
    group,common=world.shared(index)
    steps=[world.profile.steps[j] for j in group]
    if not common or not any(s.tracks for s in steps) or source.context(frame)<source.scene_min:
        return
    guides=placement.common_ground(steps)
    def selected(img):
        return (card.effect.state(img)=='after' and source.context(img)>=source.scene_min
                and not placement.blocked_preview(img))
    if not selected(frame):
        return
    def ready():
        return selected(grab())
    def sweep(check):
        previous=grab()
        if not selected(previous):
            return
        if world.prepare(index,previous,check):
            return
        previous_quality=placement.field_agreement(previous,guides)
        # A first step can cross a plateau or go the wrong way. Search
        # at most three steps on each side, including the return journey.
        cycle=getattr(world,'search_round',{}).get(index,0)
        stride=(20,10,15,12)[cycle%4]
        origin=previous_quality
        best_quality,best_offset=origin,0
        offset=0
        reverse=False
        for turn in range(9):
            check()
            sign=-direction if reverse else direction
            offset+=-1 if reverse else 1
            for _ in range(2):
                check()
                mouse_event(1,stride*sign,0)
                halt.wait(.012)
            halt.wait(.085)
            check()
            fresh=grab()
            if not selected(fresh):
                report('log','Локальный поиск: карточка или сцена изменилась. Стоп.')
                return
            motion=placement.tracking.camera_motion(previous,fresh,check)
            if fresh==previous or motion is None or motion*sign>=0:
                report('log','Локальный поиск: движение камеры не подтверждено. Стоп.')
                return
            mapped=world.prepare(index,fresh,check)
            if mapped:
                report('log','Найдена карта. После отпускания мыши проверю точку заново.')
                return
            quality=placement.field_agreement(fresh,guides)
            if quality is None or origin is None:
                return
            if quality>best_quality:
                best_quality,best_offset=quality,offset
            report('log','Поиск ракурса %+.0f, совпадение фона %.0f%%.' %
                   (offset*direction,100*quality))
            if reverse:
                if offset<=-3 or (offset<0 and quality<origin-.15):
                    break
            elif offset>=3 or quality<previous_quality+.025:
                reverse=True
                report('log','Проверяю ракурсы с другой стороны.')
            previous,previous_quality=fresh,quality
        # Recover the strongest candidate for a fresh check with the
        # pointer parked elsewhere. Never use its score to permit a click.
        if getattr(world,'unlimited',False) and best_quality>quality+.02:
            report('log','Возвращаюсь к лучшему обзору для повторной сверки.')
            while offset!=best_offset:
                sign=1 if best_offset>offset else -1
                for _ in range(2):
                    check()
                    mouse_event(1,stride*direction*sign,0)
                    halt.wait(.012)
                halt.wait(.085)
                check()
                previous,fresh=fresh,grab()
                if not selected(fresh) or fresh==previous:
                    return
                motion=placement.tracking.camera_motion(previous,fresh,check)
                if motion is None or motion*direction*sign>=0:
                    return
                offset+=sign
                if world.prepare(index,fresh,check):
                    return
        report('log','Локальный поиск завершён без надёжной привязки.')
    guard(target,halt,pos)
    world.scan_used=True
    world.turns_left=0
    began=clock()
    report('status','Проверяю несколько соседних ракурсов. End — стоп.')
    if not drag_camera(target,halt,pos,0,ready,sweep):
        report('log','Локальный поиск отменён. Карточка не подтверждена.')
    return clock()-began+2.

def retry_drift(old,first,second):
    if old*first<=0 or old*second<=0:
        return None
    small,_,large=sorted(map(abs,(old,first,second)))
    if small<25 or large>1.5*small:
        return None
    return math.copysign(small,old)


def camera_step(world,index,frame,target,grab,halt,report,pos):
    if (not world.turns_left or world.fixed_view or world.placed or pos is None
            or target.kind!='roblox' or index not in world.parking
            or index!=min(world.masks) or not (world.turn_candidate or world.parking[index])):
        return
    card=world.follow(index-1)
    source=getattr(world,'recovered',{}).get(index,world.profile.steps[index])
    group,common=world.shared(index)
    steps=[world.profile.steps[j] for j in group]
    samples=[s.tracks for s in steps]
    guides=placement.common_ground(steps) if common else []
    def check():
        guard(target,halt,pos)
    def measured_turn(before,amount):
        try:
            score=placement.field_agreement(before,guides)
            # Fine adjustments near the goal. The color score can never
            # replace the two-frame pose and placement checks in align().
            if score is not None and score>=.8:
                amount=math.copysign(min(16,abs(amount)),amount)
            if world.mouse_turn:
                def selected():
                    img=grab()
                    return source.context(img)>=source.scene_min and card.effect.state(img)=='after'
                if not drag_camera(target,halt,pos,amount,selected):
                    world.turns_left=0
                    report('log','Выбор карточки не подтверждён перед поворотом мышью.')
                    return
            else:
                turn_camera(target,halt,pos,amount)
            check()
            after=grab()
            motion=placement.tracking.camera_motion(before,after,check)
            if score is not None:
                fresh=placement.field_agreement(after,guides)
                report('log','Совпадение фона карты до поворота %d%%, после %d%%.' %
                       (round(100*score),round(100*fresh)))
            world.camera_motion=motion
            world.scan_wait=0
            if world.mouse_turn and motion and motion*amount<0:
                world.pan_rate=abs(motion)/(5*min(6,max(2,round(abs(amount)/8))))
            if motion is None:
                report('log','Поворот отправлен. Недостаточно ориентиров для проверки движения.')
            elif motion==0:
                report('log','После поворота мышью карта неподвижна.' if world.mouse_turn else
                       'Стрелка отправлена, видимого сдвига карты нет.')
            elif motion*amount>0:
                world.turns_left=0
                report('log','Карта сдвинулась в противоположную сторону. Доворот остановлен.')
            else:
                report('log','После поворота карта сдвинулась по X на %+.0f пикс. окна.' %
                       (motion*target.size[0]/p.W))
        except Exception:
            world.turns_left=0
            raise
    support=[]
    def drift(img):
        if source.context(img)<source.scene_min:
            return None,False
        state=card.effect.state(img)
        # Returning to the card after dragging highlights it again. Allow
        # measurement only. drag_camera rechecks selection off the card.
        hovered=(world.mouse_turn and pos==card.pos and state=='before'
                 and world.camera_motion and world.last_drift is not None
                 and world.camera_motion*world.last_drift<0)
        if state!='after' and not hovered:
            return None,False
        wall=placement.wall_side(img)
        edge=wall or placement.tall_preview_side(img)
        if world.turn_candidate or (world.parking[index] and edge):
            shift=placement.tracking.horizontal_drift(samples,img,check)
            # A large perspective change can make a single translation
            # ambiguous. Verify the pan against several recorded views.
            small_retry=(world.camera_motion==0 and world.last_drift is not None
                         and abs(world.last_drift)<25 and not world.mouse_turn)
            if (world.turn_candidate and (shift is None or small_retry)
                    and not placement.blocked_preview(img)):
                estimate=placement.tracking.landmark_drift(samples,img,check)
                if estimate:
                    dx,agree,total=estimate
                    if shift is not None and (shift*dx<=0 or abs(shift-dx)>5):
                        return None,False
                    support.append((agree,total))
                    if shift is None:
                        shift=dx
            # Corners still visible outside an obstruction can steer the
            # camera. They cannot authorize a placement through that object.
            if shift is not None and (not placement.blocked_preview(img) or shift*edge>0):
                return shift,False
        if world.parking[index] and not world.wall_probe and world.last_drift is None:
            side=placement.wall_side(img)
            if side:
                return 38*side,True
        return None,False
    check()
    # After the first short nudge, the wall can still cover most landmarks.
    # Only continue on two stable frames with the selected preview in view.
    old=world.last_drift
    previous=old if old is not None else world.wall_direction
    if (world.turn_candidate and world.parking[index] and previous
            and (old is None or abs(old)<20)):
        side=-1 if previous<0 else 1
        def depth(img):
            if (placement.wall_side(img)!=side or placement.blocked_preview(img)
                    or source.context(img)<source.scene_min or card.effect.state(img)!='after'):
                return 0
            width=placement.wall_depth(img,side,p.point(pos,target.size))
            if width:
                shift=placement.tracking.horizontal_drift(samples,img,check)
                if shift is not None and shift*side<=0:
                    return 0
            return width
        width=depth(frame)
        if width:
            halt.wait(.06)
            check()
            before=grab()
            fresh=depth(before)
            if not fresh or abs(width-fresh)>3:
                return
            if world.wall_depth and fresh>world.wall_depth-4:
                report('log','Край стены не отдалился. Проверяю другие ракурсы.')
                if hasattr(target,'aim'):
                    return scan_camera(world,index,before,target,grab,halt,report,pos,-side)
                world.turns_left=0
                return
            world.wall_depth=fresh
            world.turns_left-=1
            report('log','Край стены закрывает %d%% кадра. Проверю обзор после доворота.' %
                   round(100*fresh/p.W))
            report('status','Шаг %d. Доворачиваю от стены %s. End — стоп.' %
                   (index+1,'влево' if side<0 else 'вправо'))
            measured_turn(before,side*40)
            return
    first,probe=drift(frame)
    if (common and world.turns_left==1 and world.mouse_turn and world.camera_motion!=0 and
            getattr(world,'pan_rate',None) and first and not probe):
        return scan_camera(world,index,frame,target,grab,halt,report,pos,-1 if first<0 else 1)
    if first is None:
        if not world.parking[index] and pos==card.pos and world.turn_candidate:
            world.clear_overlay=True
        if world.turn_candidate and card.effect.state(frame)=='after' and not placement.blocked_preview(frame):
            world.scan_wait+=1
            if world.scan_wait>=2:
                return scan_camera(world,index,frame,target,grab,halt,report,pos,1 if (previous and previous<0) or (not previous and getattr(world,'search_round',{}).get(index,0)%2) else -1)
        return
    halt.wait(.06)
    check()
    before=grab()
    second,again=drift(before)
    if second is None or again!=probe or first*second<=0:
        return
    if support:
        agree,total=min(support,key=lambda pair:pair[0]/pair[1])
        report('log','Направление подтвердили %d из %d ориентиров (%d%%).' %
               (agree,total,round(100*agree/total)))
    # A stationary camera can yield different magnitudes as enemies move.
    # Require the old direction and two fresh large estimates to agree.
    if (old is not None and world.camera_motion==0 and not world.camera_retried
            and not world.mouse_turn and not probe and (abs(old)>=25 or len(support)==2)
            and (world.parking[index] or hasattr(target,'aim'))):
        report('log','После стрелки сдвиг был %+.0f, новые оценки %+.0f и %+.0f.' %
               (old,first,second))
        amount=retry_drift(old,first,second)
        # For a smaller pan require two independent geometric checks and
        # three nearly identical offsets before trying a short RMB drag.
        if (len(support)==2 and 12<=abs(old)<25 and hasattr(target,'aim')
                and max(old,first,second)-min(old,first,second)<=3):
            amount=min((old,first,second),key=abs)
        if amount is None or world.wall_direction*amount<0:
            report('log','Направление или величина сдвига не подтверждены. Жду новые кадры.')
            return
        world.camera_retried=True
        world.last_drift=second
        world.turns_left-=1
        if not placement.blocked_preview(before) and hasattr(target,'aim'):
            world.mouse_turn=True
            report('status','Стрелка не сдвинула карту. Поворачиваю мышью с ПКМ. End — стоп.')
            measured_turn(before,amount)
        else:
            report('log','Обзор закрыт. Повтор с удержанием стрелки 105 мс.')
            measured_turn(before,math.copysign(70,amount))
        if world.camera_motion==0:
            world.turns_left=0
            report('log','Повтор не сдвинул карту. Доворот остановлен.')
        elif world.camera_motion and world.camera_motion*amount<0:
            return 1.5
        return
    if abs(first-second)>5:
        return
    # A small verified movement counts even below the usual noise margin.
    motion=world.camera_motion
    progress=(world.mouse_turn and motion is not None and old is not None
              and motion*old<0 and old*second>0 and abs(second)<abs(old))
    if (world.wall_direction*second<0 or
            old is not None and not progress and (old*second<=0 or abs(second)>abs(old)-3)):
        # A missing motion estimate is not proof of a stalled camera.
        # After a measured drag, keep the bounded search available.
        if (world.turn_candidate and hasattr(target,'aim') and
                (motion or (motion is None and world.mouse_turn and world.pan_rate))):
            if motion is None:
                report('log','Сдвиг не измерен после доворота. Перехожу к поиску ракурса.')
            # Keep the last confirmed direction when movement is unknown.
            # Reverse only when a measured turn failed to improve the view.
            direction=old if motion is None and old else -second
            return scan_camera(world,index,before,target,grab,halt,report,pos,-1 if direction<0 else 1)
        world.turns_left=0
        report('log','Доворот прекращён. Ориентиры не приблизились к записи.')
        return
    world.turns_left-=1
    if probe:
        world.wall_probe=True
        world.wall_direction=second
        report('log','Край карты закрыт. Пробую один короткий поворот от стены.')
    else:
        world.last_drift=second
        report('log','Сдвиг по ориентирам поля %+.0f. Осталось поворотов после этого: %d.' % (second,world.turns_left))
    side='влево' if second<0 else 'вправо'
    report('status','Шаг %d. Доворачиваю камеру %s. End — стоп.' % (index+1,side))
    amount=second
    if progress:
        # Increase the next drag only when the last one covered less
        # than a quarter of the remaining error. Keep the 6-count cap.
        if abs(motion)*4<abs(second):
            amount=math.copysign(min(48,abs(second)*1.6),second)
        report('log','Повтор ПКМ. Остаток по X %+.0f, предыдущий сдвиг %+.0f.' % (second,motion))
    measured_turn(before,amount)
    # Allow another fresh alignment only for a verified improvement.
    if progress and world.camera_motion and world.camera_motion*second<0:
        return 1.5


def recover_spawn(world,index,frame,target,grab,halt,report,pos):
    """Direct alignment has already failed; recover only before a first press."""
    before=world.turns_left
    if not before or world.fixed_view:
        return 0
    elapsed=camera_step(world,index,frame,target,grab,halt,report,pos)
    if elapsed or world.turns_left!=before:
        return elapsed or 0
    if (before!=CAMERA_LIMIT or getattr(world,'local_probe_used',False) or world.placed
            or pos is None or target.kind!='roblox' or index not in world.parking
            or index!=min(world.masks)):
        return 0
    source=getattr(world,'recovered',{}).get(index,world.profile.steps[index])
    card=world.follow(index-1)
    if not isinstance(card.effect,p.HUD) or card.effect.kind!='card':
        return 0
    def verified(img):
        # The card was confirmed at the preceding step. The current two
        # frames must still show that selected card and the same map context.
        if (card.effect.state(img)!='after' or
                source.context(img)<max(.57,source.scene_min) or card.context(img)<.72):
            return 0
        return placement.near_wall_preview(img)
    direction=verified(frame)
    if not direction:
        return 0
    guard(target,halt,pos)
    halt.wait(.08)
    guard(target,halt,pos)
    latest=grab()
    if verified(latest)!=direction:
        return 0
    world.local_probe_used=True
    # This branch is a single local recovery, not a scan of unknown terrain.
    # Neither a nudge nor a visually green preview permits placement.
    world.turns_left=0
    report('status','Шаг %d. Обзор закрыт. Пробую короткий поворот камеры. End — стоп.' % (index+1))
    turn_camera(target,halt,pos,40*direction)
    def check():
        guard(target,halt,pos)
    check()
    after=grab()
    motion=placement.tracking.camera_motion(latest,after,check)
    stationary=motion==0 or (motion is None and p.dist2(p.scene(latest),p.scene(after))<=3**2)
    if stationary:
        halt.wait(.07)
        check()
        still=grab()
        if verified(after)==direction and verified(still)==direction:
            # Standard RMB camera control only, after stationary frames.
            # The helper rechecks selection again at the drag origin.
            report('log','Стрелка не изменила ракурс. Пробую одно короткое движение камеры мышью.')
            if drag_camera(target,halt,pos,32*direction,lambda:verified(grab())==direction):
                check()
                motion=placement.tracking.camera_motion(still,grab(),check)
    if motion:
        report('log','Камера изменилась. Заново проверяю ориентиры и силуэт.')
    else:
        report('log','Поворот не подтверждён. Дальше проверяю обзор без дополнительных поворотов.')
    return 1.2


def align(world,index,frame,report,grab,halt):
    def check():
        check_stop(halt)
    world.turn_candidate=False
    if index in world.parking and placement.blocked_preview(frame):
        world.reason='силуэт всё ещё закрывает поле'
        report('status','Шаг %d. Поле закрыто. Жду без клика.' % (index+1))
        return None
    step=world.prepare(index,frame,check)
    check_stop(halt)
    if step:
        # A player may still be moving when the card becomes available.
        halt.wait(.04)
        check_stop(halt)
        fresh_frame=grab()
        fresh=None if index in world.parking and placement.blocked_preview(fresh_frame) else world.prepare(index,fresh_frame,check)
        check_stop(halt)
        if fresh and (math.dist(step.anchor,fresh.anchor)>2.5 or
                      abs(step.effect.zoom-fresh.effect.zoom)>.051 or
                      (step.effect.view and fresh.effect.view and
                       abs((step.effect.view.angle-fresh.effect.view.angle+180)%360-180)>4)):
            world.reason='камера движется'
            fresh=None
        step=fresh
        world.turn_candidate=False
    if step:
        x,y=step.pos
        ox,oy=world.profile.steps[index].pos
        angle=' Угол ~%+d°.' % step.effect.view.angle if step.effect.view else ''
        tracked=' Ориентиры на месте.' if step.effect.tracked else ''
        if hasattr(step.effect.view,'evidence'):
            tracked=' Совпало ориентиров %d, участков %d.' % step.effect.view.evidence
        if step.effect.tracked and getattr(step.effect,'calibration_card',None) is not None:
            tracked=' Площадка подтверждена по кадру текущего матча.'
        report('status','Шаг %d. Масштаб ~%d%%.%s Поправка X %+d, Y %+d пикс.%s' %
               (index+1,round(step.effect.zoom*100),angle,x-ox,y-oy,tracked))
    else:
        report('status','Шаг %d. Жду карту, %s.' % (index+1,world.reason))
    return step


def show_wait(report,index,remaining,previous):
    seconds=math.ceil(remaining)
    if seconds!=previous and (seconds<=10 or seconds%5==0 or previous is None):
        report('waiting','Шаг %d. Пауза из записи, осталось %d с.' % (index+1,seconds))
    return seconds


def optional_speed(world,index):
    # Some recordings captured only the hover transition (white to white).
    # Restrict this recovery to a speed action between two unit placements.
    steps=world.profile.steps
    if (world.profile.target!='roblox' or index-1 not in world.masks
            or index+2 not in world.masks or not p.fixed_control(steps[index+1],True)):
        return None
    step=steps[index]
    x,y=step.anchor
    e=step.effect
    if (not (5<=x<=19 and 136<=y<=148) or step.button!='left'
            or step.watch!=step.pos or not isinstance(e,p.Effect)
            or e.zone!='pos' or e.sample is not p.response):
        return None
    control=p.HUD(e,(6,136,18,148),'speed')
    if control.speed_mark(control.before)=='before' and control.speed_mark(control.after)!='unknown':
        return control


def handle_speed(world,index,control,target,grab,halt,report,delay_ms):
    step=world.profile.steps[index]
    def observe():
        guard(target,halt,step.pos)
        frame=grab()
        if step.context(frame)<step.scene_min:
            return 'unknown'
        img=control.crop(p.response(frame,control.key))
        mark=control.speed_mark(img)
        if mark=='before' and p.dist2(img,control.before)>20**2:
            return 'unknown'
        return mark

    def log(message):
        report('log','Шаг %d. Скорость. %s' % (index+1,message))
    if index in world.speed_sent:
        log('Клик уже отправлен. Продолжаю без повтора.')
        return
    aim_at(target,step.pos,halt,delay_ms)
    state=None
    for _ in range(3):
        halt.wait(.05)
        fresh=observe()
        if fresh=='unknown' or state is not None and state!=fresh:
            log('Кнопка не подтверждена. Продолжаю без клика.')
            return
        state=fresh
    if state=='after':
        log('Ускорение уже включено.')
        return
    guard(target,halt,step.pos)
    world.speed_sent.add(index)
    target.click(step,halt)
    consecutive=0
    for _ in range(10):
        halt.wait(.08)
        consecutive=consecutive+1 if observe()=='after' else 0
        if consecutive>=2:
            log('Ускорение подтверждено.')
            return
    log('Ускорение не подтверждено. Продолжаю без повторного нажатия.')


def speed_active(step,frame,target,grab,halt,report,index):
    """Avoid toggling back to 1x when the recorded speed is already active."""
    if not isinstance(step.effect,p.HUD) or step.effect.kind!='speed':
        return False
    for i in range(3):
        if i:
            halt.wait(.05)
            guard(target,halt)
            frame=grab()
        if step.context(frame)<step.scene_min or step.effect.state(frame)!='after':
            return False
    report('status','Шаг %d. Ускорение уже включено. Клик не нужен.' % (index+1))
    return True


class FinalMismatch(RuntimeError):
    pass


class Stalled(TimeoutError):
    """Visual wait exhausted, without an input or safety failure."""


class AlignmentUnconfirmed(Stalled):
    pass


class PlacementUnconfirmed(Stalled):
    """The placement click was sent but its result is unknown."""


def skip_placement(world,index,report,reason):
    skipped=world.skip_plan(index)
    if skipped:
        world.parking.pop(index)
        report('log','Шаг %d. %s. Пропускаю шаги %s. Следующая карточка — шаг %d.' %
               (index+1,reason,', '.join(str(i+1) for i in sorted(skipped)),index+2))
    return skipped


def learned_first(world,index):
    return getattr(world,'auto_calibration',False) and index==min(world.masks,default=-1)


def first_view_error(index):
    return AlignmentUnconfirmed('Шаг %d. Не удалось подтвердить место первой установки. Покажи дорогу как при записи и нажми F7. Клика не было.' % (index+1))


def missed_point(world,index,remaining,aimed,report):
    if index not in world.parking or learned_first(world,index):
        return set()
    if remaining<0 or (not aimed and remaining<p.TIMEOUT-6 and world.reason=='фон у точки изменился'):
        return skip_placement(world,index,report,'Точка не подтверждена до клика')
    return set()


def replay_dialog(frame,size,width=1280,*,partial=False):
    """Only complete dialogs authorize YES. Partial mode can return (outcome, None)."""
    WIN=0x638dfcc6007e3f0c038c60ee0063638c638c60fe0063639ce1fc70fe00637f3fe09410c600420833e00060c600000033
    LOSS=0x61c3f3efc01f8f8c01c70670c018d9cc61c3f670c018d9cee3e1f7e0c018df9fe3e1e3c0c008cf33e1c00000c0000033
    AGAIN=0xf0003c0000332f3ef66079f78333263edfe065f30f6366309e6067831bf9e21cf26044e313f8060001c000039f
    height=len(frame)//(4*width)
    def gold(i):
        return frame[i+2]>=200 and 130<frame[i+1]<230 and frame[i]<100
    def red(i):
        return frame[i+2]>155 and max(frame[i],frame[i+1])<75
    def lobby_border(i):
        # Before voting, BACK TO LOBBY is dimmed like YES. Keep the
        # brighter threshold for the outcome banner itself.
        return frame[i+2]>=90 and frame[i+2]>max(frame[i],frame[i+1])*2
    def white(i):
        return min(frame[i:i+3])>175
    def green(i):
        return frame[i+1]>75 and frame[i+1]>max(frame[i],frame[i+2])*1.65

    def label(test,box,expected):
        left,top,right,bottom=box
        if left<0 or top<0 or right>=width or bottom>=height:
            return False
        pts=[(x,y) for y in range(top,bottom) for x in range(left,right)
             if test(4*(y*width+x))]
        if len(pts)<40:
            return False
        xs,ys=zip(*pts)
        x0,y0=min(xs),min(ys)
        w,h=max(xs)-x0+1,max(ys)-y0+1
        if w<.62*(right-left) or h<.35*(bottom-top):
            return False
        cells=[0]*384
        for x,y in pts:
            cells[min(5,(y-y0)*6//h)*64+(x-x0)*64//w]+=1
        bits=sum(1<<j for j,n in enumerate(cells) if n>=.35*w*h/384)
        return (bits^expected).bit_count()<80

    def banner():
        # Locate a compact line of colored text independently of the buttons.
        # Row sampling is cheap on ordinary frames. Match all 384 glyph cells
        # at full resolution only for plausible centered lines.
        matches=set()
        for test,key,template in ((gold,'win',WIN),(red,'loss',LOSS)):
            rows=[]
            for y in range(height//40,height*2//5,2):
                xs=[x for x in range(width//4,3*width//4,4) if test(4*(y*width+x))]
                if len(xs)>=max(5,width//185):
                    rows.append((y,xs))
            while rows:
                group=[rows.pop()]
                while rows and group[-1][0]-rows[-1][0]<=4:
                    group.append(rows.pop())
                if len(group)<4:continue
                t,b=group[-1][0]-2,group[0][0]+3
                if b-t>height*.16:continue
                for frac in (.24,.17,.12,.085):
                    lo,hi=int(width*(.5-frac)),int(width*(.5+frac))
                    xs=[x for _,line in group for x in line if lo<x<hi]
                    if not xs:continue
                    l,r=min(xs)-5,max(xs)+6
                    aspect=(r-l)*size[0]*height/((b-t)*size[1]*width)
                    if abs(l+r-width)>width*.075 or not 4<aspect<14:continue
                    if label(test,(l,t,r,b),template):
                        matches.add(key)
                        break
        return next(iter(matches)) if len(matches)==1 else None

    found=None
    checked=False
    # Detect a continuous red border first. The replay target is the green
    # rectangle to its left. Never derive a click from screen size alone.
    for y in range(height//2,height-10):
        start=None
        for x in range(width//2-30,9*width//10):
            if lobby_border(4*(y*width+x)):
                if start is None:
                    start=x
                continue
            if start is None:
                continue
            left=start
            start=None
            w=x-left
            if w<max(38,width*.044) or w>width*.32:
                continue
            unit=w/295
            # The monitoring capture stretches the client to 1280x720.
            # Restore the vertical scale for windowed and wide clients.
            vertical=unit*height*size[0]/(width*size[1])
            def box(a,b,c,d):
                return (left+round((a-708)*unit),y+round((b-1028)*vertical),
                        left+round((c-708)*unit),y+round((d-1028)*vertical))
            u,v,r,b=box(325,1028,620,1113)
            if u<0 or b>=height or y<200*vertical:
                continue
            if not any(sum(lobby_border(4*(row*width+t)) for t in range(left,x))>=.8*w
                       for row in range(max(y+3,b-4),min(height,b+3))):
                continue
            # The victory banner is higher relative to the buttons.
            win=label(gold,box(410,28,923,114),WIN)
            loss=label(red,box(410,111,923,197),LOSS)
            if not label(white,box(417,856,907,930),AGAIN):continue
            if win and loss:continue
            if not (win or loss):
                if not checked:
                    found,checked=banner(),True
                if not found:continue
                win=found=='win'

            # Hover can brighten or slightly enlarge the YES button.
            cx,cy=(u+r)//2,(v+b)//2
            def border(a):
                return sum(green(4*(a*width+t)) for t in range(u,r))>.8*w
            pad=max(3,round(10*vertical))
            if (v>=pad and cy+pad<=height and any(border(a) for a in range(v-pad,v+pad))
                    and any(border(a) for a in range(b-pad,min(height,b+pad)))
                    and sum(green(4*(a*width+t)) for a in range(cy-pad,cy+pad)
                            for t in range(cx-w//6,cx+w//6))>w*.15):
                return ('win' if win else 'loss'),(round(cx*size[0]/width),round(cy*size[1]/height))


    if partial:
        if not checked:found=banner()
        if found:
            # Endless rewards can move Play Again independently of the
            # title. Locate the paired buttons by their own frames and YES.
            import night
            yes_mask=0x7e3f0187e3f01880030180003018783f01806030640603066f83f181
            for top in range(height//2,height-10):
                first=None
                for x in range(width//10,width*3//5):
                    if green(4*(top*width+x)):
                        if first is None:first=x
                        continue
                    if first is None:continue
                    l=first
                    first=None
                    span=x-l
                    if not width*.045<span<width*.28:continue
                    cx=(l+x)//2
                    if not .25*width<cx<.51*width:continue
                    h=round(span*.29*height*size[0]/(width*size[1]))
                    if h<11 or top+h>=height:continue
                    def edge(test,y,left):
                        return sum(test(4*(y*width+t)) for t in range(left,left+span))>.68*span
                    right=l+round(span*1.30)
                    if right+span>width:continue
                    if not any(edge(lobby_border,y,right) for y in range(top-h//6,top+h//6+1)):continue
                    bottom=next((y for y in range(top+round(.76*h),min(height,top+round(1.24*h)))
                                 if edge(green,y,l)),None)
                    if not bottom or not any(edge(lobby_border,y,right) for y in range(bottom-h//5,min(height,bottom+h//5+1))):continue
                    cy=(top+bottom)//2
                    ink={(a,b) for b in range(cy-h//3,cy+h//3+1)
                         for a in range(cx-span//4,cx+span//4) if green(4*(b*width+a))}
                    if len(ink)<20:continue
                    x0,x1,y0,y1=night._glyph_box(ink)
                    if not .19*span<x1-x0<.41*span or abs(x0+x1-2*cx)>.09*span:continue
                    if (night._glyph_mask(ink,28,8)^yes_mask).bit_count()>55:continue
                    return found,(round(cx*size[0]/width),round(cy*size[1]/height))
            return found,None


def read_result(reader,size):
    try:
        return replay_dialog(reader.grab(),size,partial=True)
    except BlankScreen:
        return None


def await_retry(target,grab,halt,report,profile,threshold,read,enabled,expected=None):
    from types import SimpleNamespace
    if not expected:report('status','Жду результат матча. End — стоп.')
    clicked=False
    announced=None
    previous=None
    streak=0
    pos=None
    while True:
        try:
            if expected and pos is not None and not clicked:
                guard(target,halt)
                if target.local()!=pos:
                    wait_focus(target,halt,report,'Курсор сместился при ожидании YES. F7 — продолжить проверку. End — стоп.')
                    previous=pos=None
                    continue
            guard(target,halt,None if clicked and expected else pos)
            if clicked:
                try:
                    frame=grab()
                except BlankScreen:
                    if clock()>deadline:
                        raise
                    streak=0
                    halt.wait(.18)
                    continue
                import director,mapmenu
                first=profile.steps[0] if profile else None
                menu=(not profile or mapmenu.menu_hint(frame) or first.eligible(frame,threshold) or director.tile(first,frame,'white') or map_selected(profile,frame,threshold) or first.can_hover(frame)
                      or first.can_probe(frame,threshold) or menu_reset(profile,frame,threshold))
                streak=streak+1 if menu and not read() else 0
                if streak>=3:
                    report('log','Экран повтора закрыт. Проверяю меню нового матча.')
                    return None
                if clock()>deadline:
                    raise RuntimeError('Повтор нажат один раз. Начало раунда не подтверждено.')
                halt.wait(.18)
                continue
            if pos is None:
                pos=target.local()
            dialog=read()
            if expected and dialog and dialog[0]!=expected:
                dialog=None
            if expected and target.local()!=pos:
                guard(target,halt)
                wait_focus(target,halt,report,'Курсор сместился. F7 — продолжить проверку результата. End — стоп.')
                previous=pos=None
                continue
            guard(target,halt,pos)
            if (dialog and previous and previous[0]==dialog[0]
                    and (previous[1] is None or dialog[1] is None or math.dist(previous[1],dialog[1])<=3)):
                outcome,button=dialog
                name='Победа' if outcome=='win' else 'Поражение'
                if announced!=outcome:
                    announced=outcome
                    report('log','Итог матча · '+name)
                    capture=getattr(grab,'__self__',None)
                    if outcome=='loss' and isinstance(capture,Capture):
                        capture.formation=(getattr(capture,'formation',0)+1)%4
                if outcome not in enabled:
                    return name+'. Повтор для этого результата выключен.'
                if not button or not previous[1]:
                    report('status',name+'. Жду подтверждения кнопки YES. End — стоп.')
                    previous=dialog
                    halt.wait(.25)
                    continue
                report('status',name+'. Проверяю кнопку YES. End — стоп.')
                aim_at(target,button,halt,150)
                pos=button
                fresh=read()
                guard(target,halt,pos)
                if fresh and fresh[1] and fresh[0]==outcome and math.dist(button,fresh[1])<=3:
                    target.click(SimpleNamespace(pos=button,button='left',hold=.075),halt)
                    clicked=True
                    deadline=clock()+90
                    report('status','Нажал YES. Жду начальный экран записи. End — стоп.')
                previous=None
            else:
                previous=dialog
            halt.wait(.35 if dialog else .55)
        except FocusLost:
            # No action is pending here. Reacquire only the original window
            # and require fresh dialog frames before any further input.
            began=clock()
            report('paused','Жду возвращения в игру для проверки результата. End — стоп.')
            while True:
                halt.wait(.2)
                try:
                    guard(target,halt)
                    break
                except FocusLost:
                    continue
            report('resumed','Окно игры подтверждено. Проверяю результат заново.')
            duration=clock()-began
            if clicked:
                deadline+=duration
            previous=pos=None
            streak=0


def playback_plan(profile,grab):
    import director,mapmenu
    # Without a native HUD reader, preserve direct landmark replay for
    # field-only recordings. It can verify clicks without reading prices.
    if not hasattr(getattr(grab,'__self__',None),'region') and not mapmenu.route(profile):
        return []
    return director.compile_plan(profile)


def play_loop(target,grab,halt,report,profile,threshold,smart,retry,delay_ms,auto_turn,repeat,repeat_win=False,unlimited=False):
    import mapmenu
    enabled={key for key,active in (('loss',repeat),('win',repeat_win)) if active}
    watch_plan=False
    if smart and target.kind=='roblox' and getattr(profile,'version',1)>=2:
        import director
        watch_plan=bool(playback_plan(profile,grab))
    if (not enabled and not unlimited and not watch_plan) or target.kind!='roblox' or not (watch_plan or placement.placements(profile)):
        return play(target,grab,halt,report,profile,threshold,smart,retry,delay_ms,
                    recover=True,auto_turn=auto_turn)
    reader=Capture(target,1280,720)
    capture=getattr(grab,'__self__',None)
    def read():
        return read_result(reader,target.size)
    def monitor():
        nonlocal due
        if clock()>=due:
            due=clock()+.55
            if read():
                raise Stalled('Обнаружено окно Play Again. Проверяю результат матча.')
    try:
        while True:
            guard(target,halt)
            due=clock()
            if isinstance(capture,Capture):
                capture.menu_reader=reader
                capture.result_monitor=monitor
            try:
                result=play(target,grab,halt,report,profile,threshold,smart,retry,delay_ms,
                            recover='loop' if enabled else True,auto_turn=auto_turn,monitor=monitor,unlimited=unlimited)
                if not repeat_win:
                    return result
                report('log',result)
            except mapmenu.Returned:
                report('log','Меню карты снова открыто. Сбрасываю состояние старого матча.')
                continue
            except (Stalled,FinalMismatch) as err:
                report('log',str(err))
            finally:
                if isinstance(capture,Capture):
                    capture.result_monitor=None
                    capture.menu_reader=None
            if not enabled and not watch_plan:
                return 'Повтор выключен. Проход завершён.'
            finished=await_retry(target,grab,halt,report,profile,threshold,read,enabled)
            if finished:
                return finished
    finally:
        reader.close()


def wait_target(target,halt,report,world,index):
    # F7 must revalidate the saved landmarks on two new frames. Discard
    # low-detail references that can only compare average background colour.
    world.confirmed={key:ref for key,ref in world.confirmed.items() if len(ref.edges)>=100}
    tip='Проверь ракурс и отведи мышь' if index in world.masks else 'Проверь панель игры'
    return wait_focus(target,halt,report,'Шаг %d. %s. F7 — проверить снова, End — стоп.' %
                      (index+1,tip))


def refresh_field(world,index,report):
    """Reacquire before aiming only. Never replay a purchase or dismiss focus loss."""
    world.confirmed.clear()
    report('status','Шаг %d. Повторно сверяю поле автоматически. End — стоп.' % (index+1))


def reacquire(world,index,target,grab,halt,report,frame,threshold,pos):
    def check():
        guard(target,halt,pos)
    step=world.reacquire(index,frame,threshold,check)
    if not step:
        return None
    halt.wait(.055)
    check()
    second=world.reacquire(index,grab(),threshold,check)
    if not second or second.anchor!=step.anchor:
        return None
    kind='юнит' if step.object_kind=='unit' else 'меню юнита'
    report('status','Шаг %d. Найдено совпадение на двух кадрах, %s.' % (index+1,kind))
    return second


def reconcile_placement(world,index,step,target,grab,halt,report):
    """Read-only recovery after a click. Never infer a purchase from elapsed time."""
    if not step.preview or not isinstance(step.effect,placement.Preview):
        return False
    effect=step.effect
    before=getattr(effect,'pre_cash',None)
    next_card=(world.unlimited and index+2 in world.masks
               and p.fixed_control(world.profile.steps[index+1],True))
    closed=paid=0
    last=None
    for attempt in range(10):
        halt.wait(.12)
        guard(target,halt,step.pos)
        frame=grab()
        patch=p.response(frame,step.anchor)
        label=placement.placement_label(frame)
        green=sum(placement.green(patch,j) for j in effect.mask)
        cash=balance(grab)
        marker=native_base(grab,step.pos)
        guard(target,halt,step.pos)
        if attempt in (0,9):
            report('log','Шаг %d. Повторная сверка. Баланс %s → %s, цена %s, Placed %s, зелёных точек %d, звезда %s.' %
                   (index+1,before,cash,step.spend,label,green,bool(marker)))
        clear=(not label and len(effect.mask)>=10 and green<=.15*len(effect.mask)
               and not effect.occupied(frame) and not placement.blocked_preview(frame)
               and step.context(frame)>=step.scene_min)
        debit=(clear and step.spend and before is not None and cash is not None
               and before-cash==step.spend)
        paid=paid+1 if debit else 0
        if paid>=3:
            effect.unit=placement.LiveUnit(step.anchor,patch,effect,last)
            world.remember(index,step)
            report('log','Шаг %d. Покупка подтверждена по списанию и закрытию предпросмотра.' % (index+1))
            return True
        last=patch
        if clear and next_card and world.profile.steps[index+1].context(frame)>=step.scene_min:
            closed+=1
        else:
            closed=0
    if closed>=4:
        report('log','Шаг %d. Предпросмотр закрыт, покупка не подтверждена. Без повторного клика перехожу к следующей карточке.' % (index+1))
        return True
    return False


def retry_placement(world,index,step,target,grab,halt,report,delay_ms):
    """Retry only after a rejected placement, never an ambiguous purchase."""
    if (not world.unlimited or index not in world.parking or not step.preview
            or getattr(step.effect,'had_marker',False)):
        return None
    card=world.follow(index-1).effect
    if not isinstance(card,p.HUD) or card.kind!='card':
        return None
    for _ in range(2):
        halt.wait(.09)
        guard(target,halt,step.pos)
        frame=grab()
        if (card.state(frame)!='after' or step.context(frame)<step.scene_min
                or native_base(grab,step.pos)!=set()):
            return None
        visible=step.effect.state(frame)=='before'
        if not visible and not (placement.placement_label(frame) and step.effect.occupied(frame)):
            return None
        before=getattr(step.effect,'pre_cash',None)
        after=balance(grab) if before is not None else None
        if after is not None and after<before:
            return None
        if not placement.placement_label(frame) and (after is None or after!=before):
            return None
    guard(target,halt,step.pos)
    if down(1) or down(2):
        return None
    moved=world.nearby(index,step)
    if not moved:
        world.probes.pop(index,None)
        moved=world.nearby(index,step)
        if not moved:
            return step
    report('log','Шаг %d. Предпросмотр остался после клика. Ищу свободное место рядом.' % (index+1))
    aim_at(target,moved.pos,halt,max(150,delay_ms))
    guard(target,halt,moved.pos)
    return moved


def renewed_search(world,index,remaining,report):
    if not world.unlimited or index not in world.masks or remaining>p.TIMEOUT-7:
        return False
    cycle=world.search_round.get(index,0)+1
    world.search_round[index]=cycle
    if len(world.probes.get(index,()))>=44:
        world.probes.pop(index,None)
    world.parking_spots.pop(index,None)
    world.revealed_cards.pop(index,None)
    if index in world.parking:
        world.parking[index]=0
    world.reset_camera()
    if world.retry_turns and not world.placed and index==min(world.masks):
        world.turns_left=CAMERA_LIMIT
    report('log','Шаг %d. Новый поиск места №%d без повторной покупки. End — стоп.' %
           (index+1,cycle+1))
    return True


def park_for_search(world,index,pos,target,grab,halt,report):
    # Move the ghost out of the way before comparing the same camera pose.
    # Never toggle a card or send a placement press here.
    if index not in world.parking or index<1:
        return pos
    card=world.follow(index-1)
    if not isinstance(card.effect,p.HUD) or card.effect.kind!='card':
        return pos
    for _ in range(2):
        guard(target,halt,pos)
        frame=grab()
        if (down(1) or down(2) or card.effect.state(frame)!='after'
                or card.context(frame)<card.scene_min):
            return pos
        halt.wait(.04)
    guard(target,halt,pos)
    x,y=((304,24),(24,94),(268,110),(52,110))[(world.search_round[index]-1)%4]
    dest=round(target.size[0]*x/p.W),round(target.size[1]*y/p.H)
    aim_at(target,dest,halt,150)
    report('status','Шаг %d. Убираю силуэт и заново проверяю карту.' % (index+1))
    return dest


def adaptive(target,grab,halt,report,profile,threshold,retry,delay_ms,world,recover):
    policy=p.Policy(profile,threshold)
    last=clock()
    pos=None
    check_menu=False
    while policy.pending:
        first=policy.pending[0]
        lead=profile.steps[first]=world.follow(first)
        pause=lead.t-(profile.steps[first-1].t if first else 0)
        delay=0 if lead.conditional and not profile.map_actions else pause
        # Prepare the pointer during the last part of a recorded wait. The
        # press and already-active checks are still gated by the full delay.
        speed=optional_speed(world,first)
        prepare=.20 if first in world.masks or isinstance(lead.effect,p.HUD) else 0.
        deadline=last+pause+p.TIMEOUT
        refreshes=0
        candidate=None
        waiting=None
        reason=''
        last_report=-1.
        while True:
            try:
                guard(target,halt,pos)
                if world.monitor:
                    world.monitor()
                if check_menu:
                    check_menu=False
                    if menu_reset(profile,grab(),threshold):
                        report('status','Меню вернулось к началу. Проверяю первый пункт.')
                        policy=p.Policy(profile,threshold)
                        last=clock()-profile.steps[0].t
                        break
                t=clock()
                if renewed_search(world,first,deadline-t,report):
                    profile.steps[first]=lead=world.follow(first)
                    candidate=None
                    waiting=None
                    deadline=clock()+p.TIMEOUT
                    pos=park_for_search(world,first,pos,target,grab,halt,report)
                    continue
                if recover and not world.unlimited and (skip:=missed_point(world,first,deadline-t,candidate is not None,report)):
                    policy.pending[:]=[j for j in policy.pending if j not in skip]
                    last+=pause
                    pos=None
                    break
                if t>deadline:
                    if learned_first(world,first):
                        raise first_view_error(first)
                    if recover=='loop' and first==0 and keep_menu_open(profile,grab()):
                        report('log','Шаг 1. Меню открыто. Заново проверяю карту без клика.')
                        candidate=None
                        deadline=clock()+p.TIMEOUT
                        continue
                    if recover=='loop' and first in world.masks:
                        raise AlignmentUnconfirmed('Шаг %d. Не подтверждены точка и силуэт. Клик установки не отправлен.' % (first+1))
                    if recover=='loop':
                        raise Stalled('Шаг %d. Цель не найдена до клика.' % (first+1))
                    if recover and (first in world.masks or isinstance(lead.effect,p.HUD) or lead.object_kind):
                        if lead.object_kind and refreshes<2:
                            refreshes+=1
                            report('status','Шаг %d. Повторно проверяю юнита и меню. End — стоп.' % (first+1))
                            deadline=clock()+p.TIMEOUT
                            candidate=None
                            profile.steps[first]=lead
                            continue
                        if first in world.masks and candidate is None and refreshes<2:
                            refreshes+=1
                            refresh_field(world,first,report)
                            deadline=clock()+p.TIMEOUT
                            continue
                        report('log','Шаг %d. До клика, %s.' %
                               (first+1,reason or world.reason or 'цель не найдена'))
                        wait_target(target,halt,report,world,first)
                        deadline=clock()+p.TIMEOUT
                        candidate=pos=None
                        reason=''
                        last_report=-1.
                        continue
                    if first in world.masks:
                        reason='нет зелёного силуэта' if candidate is not None else world.reason or 'ракурс не совпал'
                        raise TimeoutError('Шаг %d. Установка отменена, %s.' % (first+1,reason))
                    why=reason or 'нет однозначной доступной цели'
                    raise TimeoutError('Шаг %d. Нажатие отменено, %s.' %
                                       ((first if candidate is None else candidate)+1,why))
                if speed and t>=last+delay:
                    handle_speed(world,first,speed,target,grab,halt,report,delay_ms)
                    policy.pending.remove(first)
                    last=clock()
                    pos=None
                    break
                if t<last+delay-prepare or speed:
                    waiting=show_wait(report,first,last+delay-t,waiting)
                    halt.wait(.025)
                    continue
                frame=grab()
                if first==0 and t>=last+delay and map_selected(profile,frame,threshold):
                    halt.wait(.08)
                    guard(target,halt,pos)
                    if map_selected(profile,grab(),threshold):
                        report('log','Шаг 1. Карта уже выбрана, подтверждён следующий пункт.')
                        policy.pending.remove(first)
                        last=clock()
                        break
                    continue
                if t>=last+delay and speed_active(lead,frame,target,grab,halt,report,first):
                    policy.pending.remove(first)
                    last=clock()
                    break
                if candidate is None:
                    if first in world.masks:
                        if pos is not None:
                            frame,pos=uncover(world,first,frame,target,grab,halt,report,pos)
                        matched=align(world,first,frame,report,grab,halt)
                        if matched is None:
                            frame,pos=reveal_later_placement(world,first,frame,target,grab,halt,report,pos)
                            deadline+=recover_spawn(world,first,frame,target,grab,halt,report,pos)
                            halt.wait(.18)
                            continue
                        profile.steps[first]=matched
                        choice=first
                    elif first+1 in world.masks and lead.context(frame)>=lead.scene_min:
                        # The card may only highlight once hovered.
                        choice=first
                    else:
                        choice=policy.choose(frame)
                        if choice is None and lead.object_kind:
                            found=reacquire(world,first,target,grab,halt,report,frame,threshold,pos)
                            if found:
                                profile.steps[first]=found
                                choice=first
                    if choice is not None:
                        candidate=choice
                        step=profile.steps[choice]
                        report('log','Шаг %d до наведения, %s' % (choice+1,scores(step,frame,threshold)))
                        aim_at(target,step.pos,halt,delay_ms)
                        pos=step.pos
                        seen=None
                        last_report=-1.
                        continue
                else:
                    # Once aimed, only the recorded hovered state can authorize a click.
                    if step.eligible(frame,threshold) and policy.choose(frame)==candidate:
                        if seen is None:
                            seen=t
                        if t>=last+delay and t-seen>=.035:
                            if not funds_ready(step,grab,halt,target,report,choice+1,profile.steps[choice-1] if choice in world.masks else None):
                                seen=None
                                continue
                            if step.object_kind=='unit':
                                world.remember_unit(choice,step)
                            following=world.follow(choice+1) if choice+1<len(profile.steps) else None
                            paused,released=act(target,grab,halt,report,step,choice+1,threshold,retry,
                                                len(policy.pending)>1,following)
                            if step.preview:
                                world.remember(choice,step)
                            elif choice+1 in world.masks and isinstance(step.effect,p.HUD) and step.effect.kind=='card':
                                world.parking[choice+1]=0
                            policy.pending.remove(choice)
                            # Count the confirmation wait once, inside the gap
                            # between actions. Focus pauses are excluded in act.
                            last=released if profile.map_actions else clock()
                            if paused:
                                pos=None
                            break
                    else:
                        seen=None
                        if step.preview:
                            moved=try_nearby(world,choice,step,frame,target,grab,halt,report,delay_ms)
                            if moved:
                                step=profile.steps[choice]=moved
                                pos=step.pos
                                continue
                        if step.object_kind and t-last_report>.65:
                            found=reacquire(world,first,target,grab,halt,report,frame,threshold,pos)
                            if found and found.pos!=step.pos:
                                step=profile.steps[first]=found
                                aim_at(target,step.pos,halt,delay_ms)
                                pos=step.pos
                                last_report=clock()
                                continue
                if t-last_report>.65:
                    n=first if candidate is None else candidate
                    reason=profile.steps[n].inspect(frame,threshold)[2]
                    report('status','Шаг %d  ·  %s' % (n+1,scores(profile.steps[n],frame,threshold)))
                    last_report=t
                halt.wait(.04)
            except PlacementUnconfirmed:
                if reconcile_placement(world,choice,step,target,grab,halt,report):
                    policy.pending.remove(choice)
                    last=clock()
                    pos=None
                    break
                moved=retry_placement(world,choice,step,target,grab,halt,report,delay_ms)
                if not moved:
                    raise
                step=profile.steps[choice]=moved
                pos=step.pos
                seen=None
                deadline=clock()+p.TIMEOUT
            except FocusLost:
                paused=wait_focus(target,halt,report)
                last+=paused
                deadline+=paused
                candidate=pos=None
                check_menu=first==1 and len(policy.pending)==len(profile.steps)-1
                waiting=None
                reason=''
                last_report=-1.
    now=clock()
    return verify_end(target,grab,halt,report,profile,now,
                      now+max(0.,profile.end_time-profile.steps[-1].t)+p.TIMEOUT,world.monitor)


def play_angles(target, grab, halt, report, profiles, threshold=.72, smart=False,
                retry=False, delay_ms=120):
    """Pick a known start view before aiming or sending any mouse input."""
    compatible = [prof for prof in profiles
                  if (prof.target,prof.size)==(target.kind,target.size)
                  and prof.version==2 and prof.start_view is not None]
    if len(compatible)<2 or len({prof.name for prof in compatible})!=1:
        raise ValueError('Нужны минимум две записи одного уровня и этого размера окна.')
    start = clock()
    candidate = None
    streak = 0
    report('status','Сверяю ракурс с началом записей. Пока ничего не нажимаю.')
    while clock()-start<5.0:
        try:
            guard(target,halt)
            match = p.camera_match(grab(), compatible)
            guard(target,halt)
        except FocusLost:
            # Never complete the three-frame streak with a pre-pause view.
            wait_focus(target,halt,report)
            start,candidate,streak=clock(),None,0
            continue
        if match is None:
            candidate,streak = None,0
        elif match == candidate:
            streak += 1
        else:
            candidate,streak = match,1
        if streak>=3:
            chosen = compatible[candidate]
            report('status','Ракурс совпал. Запись %d из %d. Запускаю проход.' %
                   (candidate+1,len(compatible)))
            return play(target,grab,halt,report,chosen,threshold,smart,retry,delay_ms,
                        fixed_view=True)
        halt.wait(.10)
    check_stop(halt)
    raise RuntimeError('Ракурс неизвестен или совпали несколько записей. Клики не отправлены.')


def play(target, grab, halt, report, profile, threshold=.72, smart=False, retry=False,delay_ms=120,
         recover=False, *, fixed_view=False,auto_turn=False,monitor=None,unlimited=False):
    if (profile.target==target.kind=='roblox' and smart and not fixed_view
            and profile.version>=2 and profile.size!=target.size):
        import director,unitmemory
        if playback_plan(profile,grab):
            profile=unitmemory.rescale(profile,target.size)
            report('log','Автоплан · пересчёт записи под окно %d × %d'%target.size)
    if (profile.target,profile.size)!=(target.kind,target.size):
        raise RuntimeError('Нужно то же приложение и размер поля %d × %d.' % profile.size)
    capture=getattr(grab,'__self__',None)
    if target.kind=='roblox' and hasattr(capture,'region'):
        profile=copy(profile)
        profile.steps=[copy(s) for s in profile.steps]
        chain=None
        for s in profile.steps:
            if s.side or s.side_hint:
                s.side_reader=lambda frame,key,after=False:read_side_title(capture,frame,key,after=after)
            if s.side:
                if chain is None:
                    chain=[None,None]
                s.side_chain=chain
            else:
                chain=None
    # Keep the stricter threshold on private step copies through every
    # hover, pre-press check and retry. Never mutate the selected profile.
    if fixed_view:
        profile=copy(profile)
        profile.steps=[copy(s) for s in profile.steps]
        for s in profile.steps:
            s.scene_min=p.ANGLE_SCENE_MIN
    if smart and not fixed_view and target.kind=='roblox' and profile.version>=2:
        import director
        plan=playback_plan(profile,grab)
        if plan:
            return director.Match(profile,plan,target,grab,halt,report,threshold,delay_ms,
                                  auto_turn,unlimited,monitor).run()
        report('log','Нет полного плана покупок. Использую совместимое воспроизведение.')
    world=placement.Map(profile,fixed_view=fixed_view)
    world.monitor=monitor
    world.speed_sent=set()
    world.unlimited=unlimited and not fixed_view and target.kind=='roblox'
    if world.unlimited:
        report('log','Расстановка без тайм-аута включена. End — стоп.')
    if auto_turn and not fixed_view and target.kind=='roblox' and world.calibration is None:
        world.retry_turns=True
        world.turns_left=CAMERA_LIMIT
        for j in getattr(world,'recovered',{}):
            report('log','Шаг %d. Восстановил ориентиры по %d кадрам записи, точек фона %d.' %
                   (j+1,len(world.shared(j)[0]),len(world.samples[j])))
    capture=getattr(grab,'__self__',None)
    if not fixed_view and hasattr(capture,'region'):
        world.upgrade_factory=lambda point:Upgrade(capture,point)
    profile=copy(profile)
    profile.steps=profile.steps.copy()
    profile.map_actions=bool(world.masks)
    if smart:
        if profile.version<2:
            raise ValueError('Для режима «По экрану» запиши новый пример или отключи этот режим.')
        return adaptive(target,grab,halt,report,profile,threshold,retry,delay_ms,world,recover)
    gate = p.Gate(profile,threshold)
    start = clock()
    aimed = False
    last_update = -1.
    count = len(profile.steps)
    refreshes={}
    parking_pos=None
    check_menu=False
    waiting=None
    omitted=set()
    while not gate.done:
        try:
            guard(target,halt,gate.step.pos if aimed else None)
            if monitor:
                monitor()
            if check_menu:
                check_menu=False
                if menu_reset(profile,grab(),threshold):
                    report('status','Меню вернулось к началу. Проверяю первый пункт.')
                    gate=p.Gate(profile,threshold)
                    start=clock()-gate.due
            t = clock()-start
            if renewed_search(world,gate.index,gate.due-t+p.TIMEOUT,report):
                expected=gate.step.pos if aimed else parking_pos
                profile.steps[gate.index]=world.follow(gate.index)
                gate.streak=0
                gate.first_match=None
                aimed=False
                waiting=None
                start=clock()-gate.due
                parking_pos=park_for_search(world,gate.index,expected,target,grab,halt,report)
                continue
            if recover and not world.unlimited and gate.index not in omitted:
                omitted.update(missed_point(world,gate.index,gate.due-t+p.TIMEOUT,aimed,report))
            if gate.index in omitted:
                gate.advance(gate.due)
                aimed=False
                parking_pos=waiting=None
                continue
            if t>gate.due+p.TIMEOUT and learned_first(world,gate.index):
                raise first_view_error(gate.index)
            if recover=='loop' and t>gate.due+p.TIMEOUT:
                if gate.index==0 and keep_menu_open(profile,grab()):
                    report('log','Шаг 1. Меню открыто. Заново проверяю карту без клика.')
                    start=clock()-gate.due
                    aimed=False
                    gate.streak=0
                    gate.first_match=None
                    continue
                if gate.index in world.masks:
                    raise AlignmentUnconfirmed('Шаг %d. Не подтверждены точка и силуэт. Клик установки не отправлен.' % (gate.index+1))
                raise Stalled('Шаг %d. Цель не найдена до клика.' % (gate.index+1))
            if (recover and t>gate.due+p.TIMEOUT and
                    (gate.index in world.masks or isinstance(gate.step.effect,p.HUD) or gate.step.object_kind)):
                if gate.step.object_kind and refreshes.get(gate.index,0)<2:
                    refreshes[gate.index]=refreshes.get(gate.index,0)+1
                    report('status','Шаг %d. Повторно проверяю юнита и меню. End — стоп.' % (gate.index+1))
                    start=clock()-gate.due
                    gate.streak=0
                    gate.first_match=None
                    aimed=False
                    continue
                if gate.index in world.masks and not aimed and refreshes.get(gate.index,0)<2:
                    refreshes[gate.index]=refreshes.get(gate.index,0)+1
                    refresh_field(world,gate.index,report)
                    start=clock()-gate.due
                    gate.streak=0
                    gate.first_match=None
                    continue
                wait_target(target,halt,report,world,gate.index)
                parking_pos=None
                start=clock()-gate.due
                gate.streak=0
                gate.first_match=None
                aimed=False
                last_update=-1.
                continue
            if t < gate.due-.20:
                waiting=show_wait(report,gate.index,gate.due-t,waiting)
                halt.wait(min(.016,gate.due-.20-t))
                continue
            speed=optional_speed(world,gate.index)
            if speed:
                if t<gate.due:
                    halt.wait(.02)
                    continue
                handle_speed(world,gate.index,speed,target,grab,halt,report,delay_ms)
                gate.advance(clock()-start)
                aimed=False
                parking_pos=waiting=None
                continue
            if not aimed:
                frame=grab()
                if fixed_view and gate.step.context(frame)<gate.step.scene_min:
                    if t>gate.due+p.TIMEOUT:
                        raise TimeoutError('Шаг %d. Ракурс не совпал. Наведение отменено.' % (gate.index+1))
                    halt.wait(.04)
                    continue
                if gate.index in world.masks:
                    if t>gate.due+p.TIMEOUT:
                        raise TimeoutError('Шаг %d. Не удалось совместить карту. Установка отменена.' % (gate.index+1))
                    if parking_pos is not None:
                        frame,parking_pos=uncover(world,gate.index,frame,target,grab,halt,report,parking_pos)
                    matched=align(world,gate.index,frame,report,grab,halt)
                    if matched is None:
                        frame,parking_pos=reveal_later_placement(world,gate.index,frame,target,grab,halt,report,parking_pos)
                        start+=recover_spawn(world,gate.index,frame,target,grab,halt,report,parking_pos)
                        halt.wait(.18)
                        continue
                    profile.steps[gate.index]=matched
                else:
                    profile.steps[gate.index]=world.follow(gate.index)
                    if gate.step.object_kind and not gate.step.eligible(frame,threshold):
                        found=reacquire(world,gate.index,target,grab,halt,report,frame,threshold,None)
                        if found:
                            profile.steps[gate.index]=found
                report('log','Шаг %d до наведения, %s' % (gate.index+1,scores(gate.step,frame,threshold)))
                aim_at(target,gate.step.pos,halt,delay_ms)
                aimed = True
                last_update=-1.
                continue
            frame = grab()
            if gate.index==0 and t>=gate.due and map_selected(profile,frame,threshold):
                halt.wait(.08)
                guard(target,halt,gate.step.pos)
                if map_selected(profile,grab(),threshold):
                    report('log','Шаг 1. Карта уже выбрана, подтверждён следующий пункт.')
                    gate.advance(clock()-start)
                    aimed=False
                    waiting=None
                continue
            if t>=gate.due and speed_active(gate.step,frame,target,grab,halt,report,gate.index):
                gate.advance(clock()-start)
                aimed=False
                waiting=None
                continue
            ready,local,context = gate.check(t,frame)
            if gate.step.preview and gate.reason:
                moved=try_nearby(world,gate.index,gate.step,frame,target,grab,halt,report,delay_ms)
                if moved:
                    profile.steps[gate.index]=moved
                    gate.streak=0
                    gate.first_match=None
                    continue
            if t-last_update>.22:
                report('status','Шаг %d из %d  ·  точка %d%%  ·  сцена %d%%  ·  %s' %
                       (gate.index+1,count,round(100*local),round(100*context),gate.reason or 'совпадение'))
                last_update=t
            if ready:
                if not funds_ready(gate.step,grab,halt,target,report,gate.index+1,profile.steps[gate.index-1] if gate.index in world.masks else None):
                    gate.streak=0
                    gate.first_match=None
                    continue
                fired = clock()-start
                if gate.step.object_kind=='unit':
                    world.remember_unit(gate.index,gate.step)
                following=world.follow(gate.index+1) if gate.index+1<count else None
                paused,_=act(target,grab,halt,report,gate.step,gate.index+1,threshold,retry,
                             profile.version>=2 and following is not None,following)
                start+=paused
                if gate.step.preview:
                    world.remember(gate.index,gate.step)
                parking_pos=None
                if gate.index+1 in world.masks and isinstance(gate.step.effect,p.HUD) and gate.step.effect.kind=='card':
                    world.parking[gate.index+1]=0
                    parking_pos=gate.step.pos
                gate.advance(fired)
                aimed = False
                waiting=None
        except PlacementUnconfirmed:
            if reconcile_placement(world,gate.index,gate.step,target,grab,halt,report):
                gate.advance(clock()-start)
                parking_pos=waiting=None
                aimed=False
                continue
            moved=retry_placement(world,gate.index,gate.step,target,grab,halt,report,delay_ms)
            if not moved:
                raise
            profile.steps[gate.index]=moved
            start=clock()-gate.due
            gate.streak=0
            gate.first_match=None
        except FocusLost:
            start+=wait_focus(target,halt,report)
            parking_pos=None
            check_menu=gate.index==1
            waiting=None
            gate.streak=0
            gate.first_match=None
            aimed=False
        halt.wait(.012)
    expected = profile.end_time + gate.lag
    return verify_end(target,grab,halt,report,profile,start+max(gate.last+.18,expected-.4),
                      start+expected+p.TIMEOUT,monitor)
