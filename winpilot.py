"""Windows desktop I/O for WavePilot. No process memory access or injected code."""
import ctypes as C
from ctypes import wintypes as T
from collections import deque
import os
import time
import math

import pilot as p

U, G, K = [C.WinDLL(n, use_last_error=True) for n in ('user32','gdi32','kernel32')]
I, D, P, B = C.c_int, T.DWORD, C.c_void_p, T.BOOL
clock = time.perf_counter


def fn(lib, name, result, *args):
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
setpos = fn(U,'SetCursorPos',B,I,I)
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
F6,F7,F8,F9 = 0x75,0x76,0x77,0x78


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


class Target:
    def __init__(self, practice):
        self.hwnd = foreground()
        if practice and self.hwnd == practice:
            self.kind = 'practice'
        elif self.hwnd and executable(self.hwnd) in ('robloxplayerbeta.exe','robloxplayer.exe'):
            self.kind = 'roblox'
        else:
            raise RuntimeError('Перейди в окно Roblox или на учебное поле и нажми горячую клавишу.')
        self.rect = geometry(self.hwnd)
        self.x,self.y,w,h = self.rect
        self.size = (w,h)
        l,t,sw,sh = [screenmetric(i) for i in (76,77,78,79)]
        if min(w,h)<150 or self.x<l or self.y<t or self.x+w>l+sw or self.y+h>t+sh:
            raise RuntimeError('Игровое поле должно быть полностью видно на экране.')

    def check(self):
        if foreground()!=self.hwnd or geometry(self.hwnd)!=self.rect:
            raise RuntimeError('Окно потеряло фокус, сдвинулось или изменило размер. Остановлено.')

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
        if not setpos(self.x+pos[0],self.y+pos[1]):
            raise RuntimeError('Windows не переместила курсор.')

    def click(self, step, halt):
        if self.local()!=step.pos or down(1) or down(2):
            raise RuntimeError('Курсор сместился или нажата кнопка мыши. Клик отменён.')
        a,b = (2,4) if step.button=='left' else (8,16)
        def emit(flag):
            event = Input(0,Mouse(0,0,0,flag,0,0))
            if send(1,C.byref(event),C.sizeof(Input))!=1:
                raise RuntimeError('Windows отклонила ввод. Выполнение остановлено.')
        self.check()
        if halt.is_set() or down(F9):
            raise Stopped()
        if self.local()!=step.pos:
            raise RuntimeError('Курсор ушёл с цели перед нажатием. Клик отменён.')
        emit(a)
        try:
            halt.wait(step.hold)
        finally:
            emit(b)


class Capture:
    def __init__(self, target):
        self.target = target
        self.src = getdc(None)
        self.dc = newdc(self.src)
        info = Header(C.sizeof(Header),p.W,-p.H,1,32,0,0,0,0,0,0)
        self.bits = P()
        self.dib = newdib(self.src,C.byref(info),0,C.byref(self.bits),None,0)
        self.old = select(self.dc,self.dib) if self.dib and self.dc else None
        if not (self.old and self.bits and self.src):
            self.close()
            raise RuntimeError('Не удалось создать буфер кадра.')
        setmode(self.dc,3)

    def grab(self):
        self.target.check()
        if not stretch(self.dc,0,0,p.W,p.H,self.src,*self.target.rect,0x00CC0020):
            raise RuntimeError('Не удалось получить кадр из окна.')
        flush()
        data = C.string_at(self.bits,p.W*p.H*4)
        if max(data[::164]) < 8 and max(data[1::164]) < 8 and max(data[2::164]) < 8:
            raise RuntimeError('Получен чёрный кадр. Попробуй оконный режим.')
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
        return b''.join(C.string_at(self.bits.value+row*4*p.W,width*4)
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


def record(target, grab, halt, report, name,finish=None):
    frames = deque(maxlen=78)
    steps = []
    start = clock()
    next_frame = 0.
    watch = None
    states = {k:down(k) for k in (1,2,F8)}
    pressed_at = {}
    prior=None
    released=None
    def finish_step():
        if prior is not None and released is not None:
            p.learn_effect(steps[-1],target.size,prior,released,frames)
    report('status','Запись началась. F8 — индикатор, F9 — сохранить.')
    while True:
        t = clock()-start
        if halt.is_set():
            raise Stopped()
        target.check()
        if down(F9) or (finish is not None and finish.is_set()):
            if not steps:
                raise RuntimeError('Нет действий для сохранения.')
            finish_step()
            end = p.pack(p.scene(grab()))
            return dict(version=2,name=name,target=target.kind,size=list(target.size),
                        end_time=round(t,4),end=end,steps=steps)
        if t>=p.MAX_TIME:
            raise RuntimeError('Достигнут предел записи. Запиши уровень по частям.')
        for k in states:
            state = down(k)
            if state and not states[k]:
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
                    prior=frames[-1][1]
                    released=None
                    steps.append(p.teach(t,'left' if k==1 else 'right',pos,target.size,frames,watch))
                    steps[-1]['target_view']=p.pack(p.detail(prior,p.point(pos,target.size)))
                    pressed_at[k] = (pos,t)
                    watch = None
                    report('status','Записано действий: %d. F9 — сохранить.' % len(steps))
                    frames.clear()
                    next_frame = 0.
            if k in pressed_at and not state:
                released=t
                origin, when = pressed_at.pop(k)
                endpos = target.local()
                if t-when>.65 or math.dist(origin,endpos)>25:
                    raise RuntimeError('Долгое удержание или перетаскивание. Нужны одиночные клики.')
            states[k] = state
        if t>=next_frame:
            frame = grab()
            frames.append((clock()-start,frame))
            next_frame = t+.035
        halt.wait(.004)


def guard(target,halt,pos=None):
    if halt.is_set() or down(F9):
        raise Stopped()
    target.check()
    if pos is not None and target.local()!=pos:
        raise RuntimeError('Курсор перемещён вручную. Выполнение остановлено.')


def aim_at(target,pos,halt,delay_ms=120):
    """Wait for actual arrival, then hold the point continuously for the selected delay."""
    delay=max(50,min(500,int(delay_ms)))/1000.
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


def act(target,grab,halt,report,step,idx,threshold,retry,strict_result):
    """Keep button delivery, visual confirmation, and retry as distinct events."""
    for attempt in range(2):
        guard(target,halt,step.pos)
        frame=grab()
        if not step.eligible(frame,threshold):
            raise RuntimeError('Шаг %d. Цель изменилась перед нажатием. Клик отменён.' % idx)
        report('status','Шаг %d. %s' % (idx,'Повторяю один раз…' if attempt else 'Нажимаю…'))
        target.click(step,halt)
        if not step.effect and not strict_result:
            return False
        start=clock()
        stable=None
        unchanged=True
        limit=max(1.45,step.effect.delay*2+.6) if step.effect else 1.8
        report('status','Шаг %d. Нажатие отправлено, жду изменения экрана.' % idx)
        while clock()-start<limit:
            halt.wait(.035)
            guard(target,halt,step.pos)
            img=grab()
            t=clock()
            if step.effect:
                result=step.effect.state(img)
            else:
                before=p.detail(frame,step.anchor)
                now=p.detail(img,step.anchor)
                result='after' if p.dist2(now,before)>32**2 else 'unknown'
            if result=='after':
                unchanged=False
                if stable is None:
                    stable=t
                if t-stable>=.075:
                    report('status','Шаг %d. Изменение на экране подтверждено.' % idx)
                    return True
            else:
                stable=None
                if t-start>.15 and (result!='before' or not step.eligible(img,threshold)):
                    unchanged=False
        if not (retry and not attempt and unchanged and step.effect and step.button=='left'):
            break
    raise TimeoutError('Шаг %d. Нет ожидаемого изменения после клика. Попыток: %d.' %
                       (idx,attempt+1))


def adaptive(target,grab,halt,report,profile,threshold,retry,delay_ms):
    policy=p.Policy(profile,threshold)
    last=clock()
    pos=None
    while policy.pending:
        first=policy.pending[0]
        lead=profile.steps[first]
        pause=lead.t-(profile.steps[first-1].t if first else 0)
        # A purely static target carries no signal to skip a recorded wait.
        delay=0 if lead.conditional else min(p.MAX_TIME,pause)
        deadline=last+pause+p.TIMEOUT
        candidate=None
        seen=None
        last_report=-1.
        while True:
            guard(target,halt,pos)
            t=clock()
            if t>deadline:
                raise TimeoutError('Шаг %d. Нет однозначной доступной цели. Нажатие не отправлено.' % (first+1))
            if t-last_report>.65:
                report('status','По экрану  ·  осталось %d  ·  ищу доступную цель' % len(policy.pending))
                last_report=t
            if t<last+delay:
                halt.wait(.025)
                continue
            frame=grab()
            choice=policy.choose(frame)
            if choice is None:
                candidate=seen=None
                halt.wait(.04)
                continue
            step=profile.steps[choice]
            if candidate!=choice:
                candidate=choice
                seen=t
                aim_at(target,step.pos,halt,delay_ms)
                pos=step.pos
                continue
            if t-seen<.05:
                halt.wait(.02)
                continue
            act(target,grab,halt,report,step,choice+1,threshold,retry,True)
            policy.pending.remove(choice)
            last=clock()
            break
    report('status','Проверяю итоговый экран…')
    streak=0
    until=clock()+max(0.,profile.end_time-profile.steps[-1].t)+p.TIMEOUT
    while clock()<until:
        guard(target,halt)
        streak=streak+1 if profile.matches_end(grab()) else 0
        if streak>=3:
            return 'Подтверждено действий: %d. Финальный экран похож на образец.' % len(profile.steps)
        halt.wait(.045)
    raise TimeoutError('Действия подтверждены. Итоговый экран не совпал с примером.')


def play(target, grab, halt, report, profile, threshold=.72, smart=False, retry=False,delay_ms=120):
    if (profile.target,profile.size)!=(target.kind,target.size):
        raise RuntimeError('Нужно то же приложение и размер поля %d × %d.' % profile.size)
    if smart:
        if profile.version<2:
            raise ValueError('Для режима «По экрану» запиши новый пример или отключи этот режим.')
        return adaptive(target,grab,halt,report,profile,threshold,retry,delay_ms)
    gate = p.Gate(profile,threshold)
    start = clock()
    aimed = False
    last_update = -1.
    count = len(profile.steps)
    while not gate.done:
        if halt.is_set() or down(F9):
            raise Stopped()
        target.check()
        t = clock()-start
        if t < gate.due-.20:
            halt.wait(min(.016,gate.due-.20-t))
            continue
        if not aimed:
            aim_at(target,gate.step.pos,halt,delay_ms)
            aimed = True
            continue
        if target.local()!=gate.step.pos:
            raise RuntimeError('Курсор перемещён вручную. Выполнение остановлено.')
        frame = grab()
        ready,local,context = gate.check(clock()-start,frame)
        if t-last_update>.22:
            report('status','Шаг %d из %d  ·  точка %d%%  ·  сцена %d%%' %
                   (gate.index+1,count,round(100*local),round(100*context)))
            last_update=t
        if ready:
            fired = clock()-start
            act(target,grab,halt,report,gate.step,gate.index+1,threshold,retry,False)
            gate.advance(fired)
            aimed = False
        halt.wait(.012)
    report('status','Действия выполнены. Сверяю финальный экран…')
    expected = profile.end_time + gate.lag
    streak = 0
    while True:
        if halt.is_set() or down(F9):
            raise Stopped()
        target.check()
        t=clock()-start
        if t>expected+p.TIMEOUT:
            raise RuntimeError('Все клики выполнены. Финальный экран не совпал с примером.')
        if t>=max(gate.last+.18,expected-.4):
            streak = streak+1 if profile.matches_end(grab()) else 0
            if streak>=3:
                return 'Выполнено действий: %d. Финальный экран похож на образец.' % count
        halt.wait(.04)
