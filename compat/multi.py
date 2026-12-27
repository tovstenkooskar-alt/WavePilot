"""Foreground-only cooperative scheduling for independent visual matches."""
import math
from collections import namedtuple
from types import SimpleNamespace
import winpilot as w
import autonomous as auto
import endless
import mapmenu

C=w.C
EnumProc=getattr(C,'WINFUNCTYPE',C.CFUNCTYPE)(w.B,w.P,w.T.LPARAM)
enum_windows=w.fn(w.U,'EnumWindows',w.B,EnumProc,w.T.LPARAM)
visible=w.fn(w.U,'IsWindowVisible',w.B,w.P)
minimized=w.fn(w.U,'IsIconic',w.B,w.P)
activate=w.fn(w.U,'SetForegroundWindow',w.B,w.P)
hit_test=w.fn(w.U,'SendMessageTimeoutW',w.T.LPARAM,w.P,w.T.UINT,w.T.WPARAM,
              w.T.LPARAM,w.T.UINT,w.T.UINT,C.POINTER(C.c_size_t))
CLIENTS=('robloxplayerbeta.exe','robloxplayer.exe')
Window=namedtuple('Window','hwnd pid rect')
Job=namedtuple('Job','window route number')
ROUTES={'%d.%d'%(g,n):(g,n) for g in (1,2) for n in range(1,7)}
ROUTES.update({'Endless':endless.MODE,'Открытый уровень':None})

def pid(hwnd):
    value=w.D()
    w.getpid(hwnd,C.byref(value))
    return value.value

def identify(hwnd):
    if not visible(hwnd) or minimized(hwnd) or w.ancestor(hwnd,2)!=hwnd:return
    rect=w.geometry(hwnd)
    if rect[2]<480 or rect[3]<270 or w.executable(hwnd) not in CLIENTS:return
    return Window(hwnd,pid(hwnd),rect)

def windows():
    result=[]
    @EnumProc
    def collect(hwnd,_):
        try:
            item=identify(hwnd)
            if item and item.pid:result.append(item)
        except (RuntimeError,OSError):pass
        return True
    if not enum_windows(collect,0):raise RuntimeError('Не удалось получить список окон.')
    return sorted(result,key=lambda r:(r.rect[0],r.rect[1],r.pid,r.hwnd))

def validate(item):
    if identify(item.hwnd)!=item:
        raise RuntimeError('Окно Roblox закрыто, свёрнуто или перемещено. Обнови список окон.')

def idle(halt):
    w.check_stop(halt)
    if any(w.down(key) for key in (1,2,4,0x10,0x11,0x12,0x5b,0x5c)):
        raise RuntimeError('Ввод прерван. Отпусти кнопки мыши и клавиши управления.')

def caption(item,point):
    if w.window_at(w.T.POINT(*point))!=item.hwnd:return False
    result=C.c_size_t()
    x,y=point
    # Ask the destination window itself. Never guess based on the frame size.
    packed=((y&65535)<<16)|(x&65535)
    return bool(hit_test(item.hwnd,0x84,0,packed,2,70,C.byref(result)) and result.value==2)

def focus(item,owner,halt,title_click):
    idle(halt)
    validate(item)
    hwnd=item.hwnd
    if w.foreground()!=owner:raise w.FocusLost('Активное окно сменилось вручную. Остановлено.')
    if owner==hwnd:return
    activate(hwnd)
    for _ in range(10):
        halt.wait(.025)
        idle(halt)
        current=w.foreground()
        if current==hwnd:break
        if current and current!=owner:raise w.FocusLost('Другая программа получила фокус.')
    if w.foreground()==owner and title_click:
        x,y,width,_=item.rect
        for frac in (.5,.25,.65,.14):
            point=(x+round(width*frac),y-13)
            if not caption(item,point):continue
            idle(halt)
            if w.foreground()!=owner:break
            w.absolute_move(*point)
            halt.wait(.07)
            validate(item)
            idle(halt)
            if (w.cursor()!=point or w.foreground()!=owner or not caption(item,point)
                    or w.cursor()!=point or w.foreground()!=owner):break
            idle(halt)
            w.mouse_event(2)
            try:halt.wait(.055)
            finally:w.mouse_event(4)
            halt.wait(.1)
            break
    idle(halt)
    validate(item)
    if w.foreground()!=hwnd:
        raise w.FocusLost('Windows не переключила фокус. Оставь заголовки окон видимыми и разреши их нажатие.')

class Session:
    def __init__(self,job,halt,send,delay,turn,unlimited,repeat_loss,repeat_win):
        self.job,self.halt,self.send=job,halt,send
        self.options=(delay,turn,unlimited)
        self.repeat={k for k,on in (('win',repeat_win),('loss',repeat_loss)) if on and job.route}
        self.totals={'win':0,'loss':0}
        self.target=self.cap=self.reader=self.game=None
        self.done=False
        self.last=None
        self.outcome=None
        self.vote_file=endless.STATE.with_name('next-vote-window-%d.txt'%job.number)
        self.title='№%d · %s'%(job.number,next(k for k,v in ROUTES.items() if v==job.route))

    def report(self,kind,msg):
        if kind!='log':
            if self.last==msg:return
            self.last=msg
            self.send('window',(self.job.window.hwnd,msg))
        self.send('log',self.title+' · '+msg)

    def bind(self):
        item=self.job.window
        if not self.target:
            target=w.Target(None)
            if Window(target.hwnd,target.pid.value,target.rect)!=item:
                raise w.FocusLost('Окно изменилось при запуске.')
            self.target=target
            self.cap=w.Capture(target)
            self.reader=w.Capture(target,1280,720)
            self.reset()
        self.target.check()
        pos=self.game.pos or tuple(v//2 for v in self.target.size)
        w.aim_at(self.target,pos,self.halt,90)
        self.game.pos=pos
        self.due=0
        self.game.resuming=True

    def reset(self):
        self.outcome=self.clicked_at=None
        self.absent=self.due=0
        g=self.game=auto.Game(self.target,self.cap,self.halt,self.report,*self.options,self.monitor)
        g.route,g.reader=self.job.route,self.reader
        g.vote_file=self.vote_file
        g.cooperative=True
        g.probe_batch=3
        self.report('status','Проверяю новый матч')

    def read(self):
        w.guard(self.target,self.halt,self.game.pos)
        return w.read_result(self.reader,self.target.size)

    def monitor(self):
        if w.clock()<self.due:return
        self.due=w.clock()+.55
        first=self.read()
        if not first:return
        self.halt.wait(.16)
        second=self.read()
        if second and first[0]==second[0]:raise auto.Finished(first[0])

    def finish(self,outcome):
        self.outcome=outcome
        self.totals[outcome]+=1
        if outcome=='loss':self.cap.formation=(getattr(self.cap,'formation',0)+1)%4
        self.done=outcome not in self.repeat
        self.report('status','%s · побед %d · поражений %d · %s'%(
            'Победа' if outcome=='win' else 'Поражение',self.totals['win'],self.totals['loss'],
            'повтор отключён' if self.done else 'жду YES'))

    def retry(self):
        # A long loading screen must not block other matches.
        first=self.read()
        if not first:
            frame=self.cap.grab()
            new=(endless.menu(frame) if self.job.route==endless.MODE else
                 mapmenu.menu_hint(frame) and mapmenu.inspect(self.reader.grab(),self.job.route))
            board=self.game.board(frame)
            if self.clicked_at is not None and not board and not self.game.cards and not new:
                # The controller may have been started on a result screen.
                # No previous deck is available to recognize the next HUD.
                board=bool(auto.discover(self.cap,lambda:w.guard(self.target,self.halt,self.game.pos)))
            self.absent=self.absent+1 if new or (self.clicked_at is not None and board) else 0
            if self.absent>=2:
                self.reset()
                return
        else:self.absent=0
        if self.clicked_at is not None:
            if w.clock()-self.clicked_at>90:
                self.done=True
                self.report('status','Начало нового матча не подтверждено за 90 с. Окно остановлено.')
            return
        if not first or first[0]!=self.outcome or not first[1]:return
        button=first[1]
        for step in (0,1):
            if step:
                w.aim_at(self.target,button,self.halt,150)
                self.game.pos=button
            else:self.halt.wait(.15)
            check=self.read()
            if not check or check[0]!=self.outcome or not check[1] or math.dist(button,check[1])>3:return
        self.target.click(SimpleNamespace(pos=button,button='left',hold=.075),self.halt)
        self.clicked_at=w.clock()
        self.report('status','Нажал YES · проверяю начало матча')

    def tick(self):
        try:
            if self.outcome:
                self.retry()
                self.halt.wait(.15)
                return
            g=self.game
            planned=g.current is None
            g.cycle()
            # Complete a planned purchase promptly, but never start a second
            # one here. An unsettled click remains bound to its own game.
            if planned and g.current is not None and g.pending is None and not g.receipt and g.surveyed:
                g.cycle()
        except auto.Finished as result:self.finish(str(result))
        except auto.NewRound:self.reset()
        except w.BlankScreen:
            self.absent=0
            self.report('status','Жду загрузку игры')
            self.halt.wait(.25)

    def close(self):
        for cap in (self.reader,self.cap):
            if cap:cap.close()

def run(jobs,owner,halt,send,options,title_click=False):
    if not jobs or len({job.window.hwnd for job in jobs})!=len(jobs):
        raise ValueError('Выбери разные окна Roblox.')
    for job in jobs:
        validate(job.window)
        _,_,width,height=job.window.rect
        if width<900 or height<500:
            raise ValueError('Окно №%d слишком маленькое для чтения баланса. Увеличь игровое поле до 900 × 500 или больше и обнови список.'%job.number)
    sessions=[Session(job,halt,send,*options) for job in jobs]
    try:
        while any(not s.done for s in sessions):
            for s in sessions:
                if s.done:continue
                try:
                    focus(s.job.window,owner,halt,title_click)
                    owner=s.job.window.hwnd
                    s.bind()
                    s.tick()
                    w.guard(s.target,halt,s.game.pos)
                except w.Stopped:raise
                except Exception as exc:
                    s.report('status','Стоп · '+str(exc))
                    raise RuntimeError(s.title+' · '+str(exc)) from exc
        return 'Все выбранные матчи завершены.'
    finally:
        for s in sessions:s.close()

