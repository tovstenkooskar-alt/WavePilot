"""WavePilot | Python 3.11+ / Windows. Run this file or use the included runtime."""
import os
import json
import sys
import time
import queue
import threading
import random
from pathlib import Path

BASE = Path(__file__).resolve().parent
if str(BASE) not in sys.path:
    sys.path.insert(0,str(BASE))

import tkinter as tk
from tkinter import ttk, messagebox
import winpilot as w
import pilot as p
import placement
import endless
import practice as demo
import night
import multi

DATA = Path(os.environ.get('LOCALAPPDATA', str(Path.home()))) / 'WavePilot' / 'Runs'
LOG = DATA.parent / 'WavePilot.log'
BG='#eff3f8'
INK='#12213b'
MUTED='#51647c'
WHITE='#ffffff'
BLUE='#2856dc'
MINT='#5cf2bf'
SOFT='#eaf0ff'
RED='#b53d4c'


def last_choice():
    """Resolve the saved identity only against profiles read from the Runs folder."""
    try:
        path=DATA.parent/'auto-view.json'
        if path.stat().st_size<=65536:
            return json.loads(path.read_text(encoding='utf-8'))
    except (OSError,ValueError,RecursionError):
        pass
    return None


def remember_choice(key):
    path=DATA.parent/'auto-view.json'
    if key is None:
        path.unlink(missing_ok=True)
    else:
        tmp=path.with_suffix('.tmp')
        tmp.write_text(json.dumps(key,ensure_ascii=False),encoding='utf-8')
        tmp.replace(path)


def font(size,bold=False):
    return ('Segoe UI',-size,'bold' if bold else 'normal')


def label(parent,text,size=14,color=INK,bold=False,**kw):
    return tk.Label(parent,text=text,font=font(size,bold),bg=parent['bg'],fg=color,
                    anchor='w',justify='left',bd=0,highlightthickness=0,**kw)


def button(parent,text,cmd,bg=BLUE,fg=WHITE):
    b=tk.Button(parent,text=text,command=cmd,font=font(14,True),bg=bg,fg=fg,
                activebackground='#3d66ee',activeforeground=WHITE,relief='flat',
                cursor='hand2',bd=0,highlightthickness=0,padx=16,pady=10)
    b.bind('<Enter>',lambda e:b.config(bg='#3965ec',fg=WHITE))
    b.bind('<Leave>',lambda e:b.config(bg=bg,fg=fg))
    return b


def panel(parent,bg=WHITE,**kwargs):
    return tk.Frame(parent,bg=bg,bd=0,highlightthickness=0,**kwargs)


class Exercise:
    def __init__(self,app):
        self.app=app
        top=self.win=tk.Toplevel(app.root,bg=demo.BG)
        top.title('WavePilot    /    Учебное поле     ·     F7 — автопроход      R — сброс      End — стоп')
        top.resizable(False,False)
        sw,sh=top.winfo_screenwidth(),top.winfo_screenheight()
        self.w=min(800,sw-64,int((sh-130)*16/9))
        self.h=round(self.w*9/16)
        self.c=tk.Canvas(top,width=self.w,height=self.h,highlightthickness=0,bd=0,bg=demo.BG)
        self.c.pack()
        self.c.bind('<Button-1>',self.hit)
        top.bind('<KeyPress>',self.key)
        top.protocol('WM_DELETE_WINDOW',self.close)
        top.update_idletasks()
        self.hwnd=w.ancestor(top.winfo_id(),2)
        self.job=None
        self.reset()
        top.focus_set()

    def key(self,e):
        if e.keycode==82 and not self.app.busy:
            self.reset()

    def reset(self):
        if self.job:
            self.win.after_cancel(self.job)
        self.i=0
        self.order=list(demo.ORDER)
        if self.app.smart.get() and not self.app.profile:
            random.shuffle(self.order)
        elif self.app.profile and self.app.profile.target=='practice':
            prof=self.app.profile
            xs=[round(s.pos[0]*320/prof.size[0]) for s in prof.steps]
            order=[min(range(4),key=lambda j:abs(x-demo.CENTERS[j][0])) for x in xs]
            if sorted(order)==[0,1,2,3]:
                self.order=order
        self.ready=False
        self.draw()
        self.job=self.win.after(1200,self.light)

    def close(self):
        if self.app.busy:
            self.app.halt.set()
        if self.job:
            self.win.after_cancel(self.job)
        self.app.exercise=None
        self.win.destroy()

    def light(self):
        self.job=None
        self.ready=True
        self.draw()

    def txt(self,y,s,px,fg=WHITE):
        self.c.create_text(self.w/2,y*self.h/180,text=s,fill=fg,font=font(px,True))

    def draw(self):
        c=self.c
        c.delete('all')
        for x,y,a,b,color in demo.boxes(self.i,self.ready,self.order):
            c.create_rectangle(x*self.w/320,y*self.h/180,a*self.w/320,b*self.h/180,
                               outline='',fill=color)
        if self.i==4:
            self.txt(32,'4 из 4  ·  Готово',30,INK)
            self.txt(154,'End — закончить запись     /     R — сначала',15,INK)
            return
        self.txt(25,'Учебный проход    /    %d из 4' % self.i,23)
        self.txt(44,'Нажми F7 для автопрохода или F6 для записи своих кликов',15,'#afc4e3')
        for i,(x,y) in enumerate(demo.CENTERS):
            c.create_text(x*self.w/320,136*self.h/180,text=str(i+1),
                          fill=MINT if self.ready and i==self.order[self.i] else WHITE,font=font(15,True))
        self.txt(154,'Следующая цель выделена зелёным' if self.ready else 'Ждём сигнал…',16,MINT)

    def hit(self,e):
        if not self.ready or self.i==4:
            return
        x,y=demo.CENTERS[self.order[self.i]]
        if abs(e.x*320/self.w-x)>31 or abs(e.y*180/self.h-y)>27:
            return
        self.i+=1
        self.ready=False
        self.draw()
        if self.i<4:
            self.job=self.win.after(random.randint(1100,2300),self.light)


class Overlay:
    WIDTH,HEIGHT=368,106

    def __init__(self,root):
        win=self.win=tk.Toplevel(root,bg=INK)
        win.withdraw()
        win.overrideredirect(True)
        win.geometry('%dx%d+14+14' % (self.WIDTH,self.HEIGHT))
        win.attributes('-topmost',True,'-alpha',.94)
        panel(win,MINT,width=4).pack(side='left',fill='y')
        body=panel(win,INK,padx=14,pady=9)
        body.pack(fill='both',expand=True)
        line=panel(body,INK)
        line.pack(fill='x')
        label(line,'WavePilot',16,WHITE,True).pack(side='left')
        self.state=label(line,'',12,MINT,True)
        self.state.pack(side='right')
        label(body,'F6 запись    F7 пуск    End стоп    Ctrl+Alt+W окно',13,
              '#b5c5de').pack(side='bottom',anchor='w')
        self.text=label(body,'',14,WHITE,wraplength=330)
        self.text.pack(fill='both',expand=True)

    def show(self,owner,playing):
        self.win.deiconify()
        self.win.update_idletasks()
        self.hwnd=w.ancestor(self.win.winfo_id(),2)
        self.place(owner,playing)

    def place(self,owner,playing=True):
        w.pin_overlay(self.hwnd,owner,self.WIDTH,self.HEIGHT,playing)


class WindowPanel:
    """All Tk state stays on the main thread. Workers receive immutable jobs."""
    def __init__(self,app,preview=None):
        self.app=app
        self.preview=preview
        self.rows={}
        self.widgets=[]
        self.title_click=tk.BooleanVar(value=True)
        win=self.win=tk.Toplevel(app.root)
        if preview is not None:win.withdraw()
        win.title('WavePilot   /   Окна Roblox')
        win.configure(bg=BG)
        win.minsize(820,445)
        win.geometry('866x510')
        win.protocol('WM_DELETE_WINDOW',self.close)
        top=panel(win,INK,padx=22,pady=17)
        top.pack(fill='x')
        self.refresh_btn=button(top,'Обновить окна',self.refresh,'#253b5b')
        self.refresh_btn.pack(side='right')
        label(top,'Окна Roblox',21,WHITE,True).pack(anchor='w')
        label(top,'У каждого окна свой режим. Мышь и камера работают по очереди.',14,MINT).pack(anchor='w',pady=(4,0))
        bottom=panel(win,WHITE,padx=20,pady=12)
        bottom.pack(side='bottom',fill='x')
        self.start_btn=button(bottom,'Запустить выбранные',self.start)
        self.start_btn.pack(side='right')
        button(bottom,'End   Стоп',app.stop,'#ffeced',RED).pack(side='right',padx=10)
        self.note=label(bottom,'',13,MUTED,wraplength=428)
        self.note.pack(side='left',fill='both',expand=True)
        options=panel(win,BG,padx=20,pady=10)
        options.pack(side='bottom',fill='x')
        self.options=[]
        line=panel(options,BG)
        line.pack(side="bottom",fill="x",pady=(3,0))
        for var,name in ((app.auto_turn,'Обзор карты'),(app.unlimited,'Без тайм-аута'),
                         (app.repeat_win,'Повтор после победы'),(app.repeat_loss,'После поражения'),
                         (self.title_click,'Разрешить клик по видимому заголовку Roblox, если Windows блокирует переключение')):
            check=tk.Checkbutton(line if var==self.title_click else options,text=name,
                       variable=var,font=font(13),fg=INK,bg=BG,activebackground=BG,bd=0)
            check.pack(side='left',padx=(0,12))
            self.options.append(check)
        label(win,'Лучше выбрать 1280 × 720 или больше. Оставь заголовки видимыми. Во время работы не двигай окна и мышь.',
              13,MUTED).pack(anchor='w',padx=22,pady=11)
        box=panel(win,WHITE)
        box.pack(expand=True,fill='both',padx=20)
        scroll=ttk.Scrollbar(box,orient='vertical')
        scroll.pack(side='right',fill='y')
        view=tk.Canvas(box,bg=WHITE,highlightthickness=0,yscrollcommand=scroll.set)
        view.pack(fill='both',expand=True)
        scroll.config(command=view.yview)
        self.list=panel(view,WHITE)
        item=view.create_window(0,0,anchor='nw',window=self.list)
        view.bind('<Configure>',lambda ev:view.itemconfig(item,width=ev.width))
        self.list.bind('<Configure>',lambda ev:view.config(scrollregion=view.bbox('all')))
        self.refresh()

    def close(self):
        if self.app.action=='multi':
            self.app.stop()
            return
        self.win.withdraw()

    def lock(self,running):
        for widget in self.options+self.widgets+[self.start_btn,self.refresh_btn]:
            widget.config(state='disabled' if running else 'readonly' if isinstance(widget,ttk.Combobox) else 'normal')

    def refresh(self):
        if self.app.busy:return
        old={(item.hwnd,item.pid):(use.get(),menu.get()) for item,use,menu,status in self.rows.values()}
        for child in self.list.winfo_children():child.destroy()
        self.rows.clear()
        self.widgets.clear()
        try:items=multi.windows() if self.preview is None else self.preview
        except RuntimeError as err:
            self.note.config(text=str(err),fg=RED)
            return
        self.note.config(text='Отметь окна и выбери режим для каждого. End остановит все матчи.',fg=MUTED)
        if not items:
            label(self.list,'Нет видимых окон Roblox. Разверни игру и нажми «Обновить окна».',15,INK).pack(pady=32)
        for n,item in enumerate(items,1):
            row=panel(self.list,WHITE if n%2 else '#f7f9fd',padx=12,pady=11)
            row.pack(fill='x')
            enabled,route=old.get((item.hwnd,item.pid),(False,'1.4' if n==1 else 'Endless'))
            use=tk.BooleanVar(value=enabled)
            check=tk.Checkbutton(row,text='№%d'%n,variable=use,font=font(15,True),fg=INK,
                                 bg=row['bg'],activebackground=row['bg'],bd=0)
            check.pack(side='left')
            x,y,width,height=item.rect
            label(row,'PID %d\n%d × %d   (%d, %d)'%(item.pid,width,height,x,y),13,INK,width=24).pack(side='left',padx=9)
            menu=ttk.Combobox(row,values=tuple(multi.ROUTES),state='readonly',font=font(14),width=17)
            menu.set(route)
            menu.pack(side='left')
            status=label(row,'Увеличь окно до 900 × 500' if width<900 or height<500 else 'Ожидает запуска',13,MUTED,wraplength=318)
            status.pack(side='left',padx=(16,0),fill='x',expand=True)
            self.rows[item.hwnd]=item,use,menu,status
            self.widgets.extend((check,menu))

    def start(self):
        app=self.app
        if self.preview is not None or app.busy or app.closing:return
        jobs=[multi.Job(item,multi.ROUTES[menu.get()],n)
              for n,(item,use,menu,_) in enumerate(self.rows.values(),1) if use.get()]
        if not jobs:
            self.note.config(text='Отметь хотя бы одно окно Roblox.',fg=RED)
            return
        try:
            owner=w.foreground()
            if owner!=w.ancestor(self.win.winfo_id(),2):
                raise RuntimeError('Перейди в «Окна Roblox» и запусти ещё раз.')
            for job in jobs:multi.validate(job.window)
            options=(int(app.delay.get()),app.auto_turn.get(),app.unlimited.get(),app.repeat_loss.get(),app.repeat_win.get())
            app.root.attributes('-topmost',False)
            app.halt.clear()
            app.action='multi'
            app.busy=True
            self.lock(True)
            for _,use,_,status in self.rows.values():status.config(text='В очереди' if use.get() else 'Не выбрано',fg=MUTED)
            self.note.config(text='Окон в работе · %d. End остановит все матчи.'%len(jobs),fg=BLUE)
            app.flag.config(text='●   ОКОН   %d'%len(jobs))
            app.status('Автопроход в выбранных окнах. Для остановки нажми End.')
            app.worker=threading.Thread(target=app.multi_process,
                       args=(jobs,owner,options,self.title_click.get()),daemon=False)
            app.worker.start()
        except Exception as exc:
            app.busy=False
            app.action=None
            self.lock(False)
            app.pin()
            app.flag.config(text='●   ГОТОВ')
            self.note.config(text=str(exc),fg=RED)

    def update(self,hwnd,msg):
        if hwnd in self.rows:self.rows[hwnd][3].config(text=msg,fg=RED if msg.startswith('Стоп') else BLUE)


class App:
    def __init__(self,root):
        self.root=root
        root.title(f'WavePilot {p.VERSION}   /   Визуальный автопроход')
        root.configure(bg=BG)
        if (BASE/'wave.ico').exists():
            root.iconbitmap(str(BASE/'wave.ico'))
        root.minsize(852,648)
        root.geometry('912x668')
        self.window_panel=None
        self.exercise=None
        self.events=queue.Queue()
        self.halt=threading.Event()
        self.finish=threading.Event()
        self.action=None
        self.busy=False
        self.closing=False
        self.last={k:w.down(k) for k in (w.F6,w.F7,w.END)}
        self.mini_key=w.mini_key()
        self.overlay=None
        self.pinned=tk.BooleanVar(value=False)
        self.last_log=None
        self.paths=[]
        self.angle_rows={}
        self.angles=()
        self.profile=None
        self.autonomous=False
        self.route=None
        self.night=False
        self.smart=tk.BooleanVar(value=True)
        self.retry=tk.BooleanVar(value=False)
        self.unlimited=tk.BooleanVar(value=True)
        self.auto_turn=tk.BooleanVar(value=True)
        self.repeat_loss=tk.BooleanVar(value=True)
        self.repeat_win=tk.BooleanVar(value=True)
        self.delay=tk.StringVar(value='120')
        self.worker=None
        head=panel(root,INK,padx=24,pady=16)
        head.pack(fill='x')
        logo=tk.Canvas(head,width=40,height=34,bg=INK,highlightthickness=0)
        logo.pack(side='left',padx=(0,8))
        logo.create_line(3,19,10,19,16,6,23,29,30,14,38,14,fill=MINT,width=4,
                         capstyle='round',joinstyle='round')
        label(head,f'WavePilot {p.VERSION}',23,WHITE,True).pack(side='left')
        tk.Checkbutton(head,text='Поверх окон',variable=self.pinned,font=font(14),
                       command=self.pin,fg=WHITE,bg=INK,activeforeground=MINT,
                       activebackground=INK,selectcolor=INK,bd=0).pack(side='left',padx=(26,14))
        button(head,'Мини-панель   Ctrl+Alt+W',self.toggle_mini,'#253b5b').pack(side='left')
        self.flag=label(head,'●   ГОТОВ',12,MINT,True)
        self.flag.pack(side='right')
        bottom=panel(root,WHITE,padx=24,pady=12)
        bottom.pack(side='bottom',fill='x')
        self.msg=label(bottom,'Начни с учебного поля. В нём уже есть пример на четыре действия.',14,INK,
                       wraplength=565)
        self.msg.pack(side='left',fill='both',expand=True)
        button(bottom,'End   Стоп',self.stop,'#ffeced',RED).pack(side='right')
        button(bottom,'Журнал',self.open_log,SOFT,BLUE).pack(side='right',padx=8)
        body=panel(root,BG,padx=22,pady=17)
        body.pack(fill='both',expand=True)
        bar=panel(body,WHITE,padx=20,pady=14)
        bar.pack(fill='x',pady=(0,14))
        button(bar,'Учебное поле   →',self.practice,SOFT,BLUE).pack(side='right')
        button(bar,'Окна Roblox',self.show_windows).pack(side='right',padx=(0,8))
        label(bar,'Выбери профиль или запиши свой пример',16,INK,True).pack(anchor='w')
        label(bar,'F7 — пуск или продолжение, End — стоп.',13,MUTED).pack(anchor='w',pady=(4,0))
        area=panel(body,BG)
        area.pack(fill='both',expand=True)
        area.columnconfigure(0,weight=4,uniform='wide')
        area.columnconfigure(1,weight=5,uniform='wide')
        area.rowconfigure(0,weight=1)
        left=panel(area,WHITE,padx=18,pady=16)
        left.grid(row=0,column=0,sticky='nsew',padx=(0,7))
        right=panel(area,WHITE,padx=18,pady=16)
        right.grid(row=0,column=1,sticky='nsew',padx=(7,0))
        label(left,'Новая запись',19,INK,True).pack(anchor='w')
        label(left,'Название записи',13,MUTED).pack(anchor='w',pady=(10,4))
        field=panel(left,BG,padx=9,pady=7)
        field.pack(fill='x')
        self.name=tk.Entry(field,relief='flat',bd=0,bg=BG,fg=INK,font=font(15),insertbackground=BLUE)
        self.name.insert(0,'Уровень '+time.strftime('%d.%m %H.%M'))
        self.name.pack(fill='x')
        label(left,'F6 — запись. Между кликами жди полсекунды. End — сохранить. Для повтора с того же экрана нажми F7.',
              14,INK,wraplength=275).pack(anchor='w',pady=(12,6))
        label(left,'F8 запоминает область под курсором как условие следующего клика.',13,MUTED,
              wraplength=275).pack(anchor='w')
        label(left,'Пауза после наведения, мс',14,INK,True).pack(anchor='w',pady=(15,5))
        ttk.Combobox(left,state='readonly',values=('60','90','120','160','200','250','350','500'),
                     textvariable=self.delay,font=font(15),width=10).pack(fill='x',ipady=3)
        label(left,'Если клик опережает игру, выбери 160 или 200.',12,MUTED,wraplength=302).pack(anchor='w',pady=(5,0))
        button(left,'F6    Записать',lambda:self.countdown('rec'),INK).pack(side='bottom',fill='x',pady=(10,0))
        label(right,'Профиль прохождения',19,INK,True).pack(anchor='w')
        self.chooser=ttk.Combobox(right,state='readonly',font=font(14),width=24)
        self.chooser.pack(fill='x',ipady=4,pady=(10,7))
        self.chooser.bind('<<ComboboxSelected>>',lambda e:self.choose())
        self.info=label(right,'',13,MUTED)
        self.info.pack(anchor='w')
        button(right,'F7    Автопроход',lambda:self.countdown('run')).pack(side='bottom',fill='x',pady=(10,0))
        foot=panel(right,WHITE)
        foot.pack(side='bottom',fill='x',pady=(6,0))
        self.strict=tk.BooleanVar(value=False)
        self.smart_box=tk.Checkbutton(foot,text='Автоплан',variable=self.smart,font=font(13),fg=INK,
                       selectcolor=WHITE,activebackground=WHITE,bg=WHITE,bd=0,command=self.redraw)
        self.smart_box.pack(side='left')
        self.strict_box=tk.Checkbutton(foot,text='Строго',variable=self.strict,font=font(13),fg=INK,
                       selectcolor=WHITE,activebackground=WHITE,bg=WHITE,bd=0)
        self.strict_box.pack(side='left')
        self.link=label(foot,'Папка записей ↗',13,BLUE,True,cursor='hand2')
        self.link.pack(side='right')
        self.link.bind('<Button-1>',lambda e:self.folder())
        self.turn_box=tk.Checkbutton(right,text='Обзор сверху и поворот камеры',variable=self.auto_turn,
                       font=font(13),fg=INK,activebackground=WHITE,bg=WHITE,bd=0)
        self.turn_box.pack(side='bottom',anchor='w')
        self.unlimited_box=tk.Checkbutton(right,text='Расстановка без тайм-аута',variable=self.unlimited,
                       font=font(13),fg=INK,activebackground=WHITE,bg=WHITE,bd=0)
        self.unlimited_box.pack(side='bottom',anchor='w')
        self.loss_box=tk.Checkbutton(right,text='Повторять после поражения',variable=self.repeat_loss,
                       font=font(13),fg=INK,activebackground=WHITE,bg=WHITE,bd=0)
        self.loss_box.pack(side='bottom',anchor='w')
        self.win_box=tk.Checkbutton(right,text='Повторять после победы',variable=self.repeat_win,
                       font=font(13),fg=INK,activebackground=WHITE,bg=WHITE,bd=0)
        self.win_box.pack(side='bottom',anchor='w')
        tk.Checkbutton(right,text='Разрешить один повтор без реакции',variable=self.retry,
                       font=font(13),fg=INK,activebackground=WHITE,bg=WHITE,bd=0).pack(side='bottom',anchor='w')
        self.map=tk.Canvas(right,bg='#f3f6fc',bd=0,highlightthickness=0,height=80)
        self.map.pack(fill='both',expand=True,pady=(8,0))
        self.map.bind('<Configure>',lambda e:self.redraw())
        self.refresh()
        if self.angles:
            self.name.delete(0,'end')
            self.name.insert(0,self.profile.name)
        root.protocol('WM_DELETE_WINDOW',self.close)
        root.bind('<Map>',self.on_map,add='+')
        root.after(12,self.poll)

    def show_windows(self):
        if self.busy:return
        if not self.window_panel:self.window_panel=WindowPanel(self)
        else:
            self.window_panel.win.deiconify()
            self.window_panel.refresh()
        self.window_panel.win.lift()

    def multi_process(self,jobs,owner,options,title_click):
        def send(key,value):self.events.put((key,value))
        awake=False
        try:
            awake=w.keep_awake(True)
            if not awake:send('log','Windows не приняла запрос на блокировку сна.')
            send('result',multi.run(jobs,owner,self.halt,send,options,title_click))
        except w.Stopped:send('result','Все окна остановлены пользователем.')
        except Exception as err:send('error',str(err))
        finally:
            if awake:w.keep_awake(False)
            send('end',None)

    def pin(self):
        self.root.attributes('-topmost',self.pinned.get())

    def on_map(self,event):
        if event.widget is self.root and self.overlay:
            self.overlay.win.destroy()
            self.overlay=None
            self.pin()

    def toggle_mini(self):
        if self.overlay:
            self.root.deiconify()
            self.root.lift()
            return
        owner=w.foreground()
        overlay=Overlay(self.root)
        try:
            overlay.show(owner,self.busy)
        except Exception as err:
            overlay.win.destroy()
            self.status(str(err),True)
            return
        self.overlay=overlay
        self.sync_overlay()
        self.root.iconify()

    def sync_overlay(self):
        if self.overlay:
            self.overlay.state.config(text=self.flag['text'])
            self.overlay.text.config(text=self.msg['text'],
                                     fg='#ffadba' if self.msg['fg']==RED else WHITE)

    def log(self,text):
        if text==self.last_log:
            return
        try:
            LOG.parent.mkdir(parents=True,exist_ok=True)
            mode='w' if LOG.exists() and LOG.stat().st_size>512000 else 'a'
            with LOG.open(mode,encoding='utf-8') as stream:
                stream.write(time.strftime('%d.%m %H:%M:%S  ')+text+'\n')
            self.last_log=text
        except OSError:
            pass

    def open_log(self):
        try:
            os.startfile(str(LOG))
        except OSError:
            self.status('Не удалось открыть журнал WavePilot.log.',True)

    def folder(self):
        DATA.mkdir(parents=True,exist_ok=True)
        os.startfile(str(DATA))

    def practice(self):
        if self.busy:
            return
        if not self.profile or self.profile.target!='practice':
            self.chooser.current(0)
            self.choose()
        if self.exercise:
            self.exercise.reset()
            self.exercise.win.lift()
            self.exercise.win.focus_set()
        else:
            self.exercise=Exercise(self)

    def refresh(self,saved=None):
        self.paths=[None,None,None]
        labels=['Учебный проход   ·   встроенный','FNAF TD   ·   Ночь 1   ·   Легко   ·   1920 × 1080','Автономно — без записи   ·   открытый уровень']
        seen={}
        self.angle_rows={}
        self.choice_keys={2:{'mode':'autonomous'}}
        self.route_rows={}
        for game in (1,2):
            for night in range(1,7):
                row=len(self.paths)
                self.route_rows[row]=(game,night)
                self.choice_keys[row]=dict(mode='menu',game=game,night=night)
                self.paths.append(None)
                labels.append('Автопроход %d.%d   ·   без записи'%(game,night))
        row=len(self.paths)
        self.route_rows[row]=endless.MODE
        self.choice_keys[row]=dict(mode=endless.MODE)
        self.paths.append(None)
        labels.append('Бесконечный режим   ·   Naughty ↔ Nice')
        self.last_choice=last_choice()
        groups={}
        for path in sorted(DATA.glob('run-*.json'),reverse=True):
            try:
                obj=p.read(path)
                title='%s   ·   шагов %d   ·   %s' % (obj.name,len(obj.steps),
                                                      'Roblox' if obj.target=='roblox' else 'Тест')
                if obj.target=='roblox' and obj.version==2 and obj.start_view is not None:
                    cohort=groups.setdefault((obj.name,obj.size),[])
                    cohort.append((path,obj))
                    title+='   ·   вид %d' % len(cohort)
                seen[title]=seen.get(title,0)+1
                labels.append(title if seen[title]==1 else '%s (%d)' % (title,seen[title]))
                if obj.target=='roblox':
                    self.choice_keys[len(self.paths)]=dict(file=path.name,name=obj.name,size=list(obj.size),
                                                          actions=len(obj.steps))
                self.paths.append(path)
            except Exception:
                continue
        for (name,size),cohort in groups.items():
            if len(cohort)<2:
                continue
            row=len(self.paths)
            self.angle_rows[row]=tuple(obj for _,obj in cohort)
            key=[name,list(size),[path.name for path,_ in cohort]]
            self.choice_keys[row]=key
            self.paths.append(None)
            labels.append('Автовыбор ракурса   ·   %s (%d), %d×%d' % (name,len(cohort),*size))
        self.chooser['values']=labels
        # A fresh F6/End always selects the exact recording. Similar names
        # must never silently change single playback into camera selection.
        if saved is not None:
            selected=self.paths.index(saved) if saved in self.paths else 0
        else:
            selected=next((row for row,key in self.choice_keys.items() if key==self.last_choice),0)
        self.chooser.current(selected)
        self.choose()

    def choose(self):
        idx=self.chooser.current()
        self.night=idx==1
        self.route=self.route_rows.get(idx)
        self.autonomous=idx==2 or bool(self.route)
        self.angles=self.angle_rows.get(idx,())
        try:
            self.profile=self.angles[0] if self.angles else p.read(self.paths[idx]) if idx>2 and not self.route else None
        except Exception as err:
            self.status(str(err),True)
            self.chooser.current(0)
            self.profile=None
        legacy=self.profile and self.profile.version==1
        self.smart.set(not legacy)
        self.turn_box.config(state='normal' if self.autonomous or self.profile and not self.angles and
                             not self.night and self.profile.target=='roblox'
                             and (self.profile.calibration is None or self.profile.auto_calibration) else 'disabled')
        import director
        plan=director.compile_plan(self.profile) if self.profile and not self.angles and self.profile.target=='roblox' and not legacy else []
        can_repeat=self.route or self.profile and not self.angles and not self.night and (plan or w.placement.placements(self.profile))
        for box in (self.win_box,self.loss_box,self.unlimited_box):
            box.config(state='normal' if can_repeat else 'disabled')
        if self.autonomous:self.unlimited_box.config(state='normal')
        self.smart_box.config(state='disabled' if self.autonomous or self.night or legacy else 'normal')
        self.strict_box.config(state='disabled' if self.autonomous or self.night else 'normal')
        if self.route==endless.MODE:
            self.status('F7 на голосовании · следующий выбор '+endless.next_vote()+' · End — стоп.')
        elif self.route:
            self.status('Автопроход %d.%d · F7 в меню Choose Game или на поле. End — стоп.'%self.route)
        elif self.autonomous:
            self.status('Открой уровень, дождись карточек и нажми F7. End — стоп.')
        elif self.angles:
            self.status('Запусти уровень и нажми F7 в начале, до первого действия.')
        elif self.night:
            self.status('После загрузки карты выставь тот же ракурс. При 600 на балансе нажми F7 в игре.')
        elif legacy:
            self.status('Старая запись. Для проверки результата каждого клика запиши новый пример.')
        elif self.profile:
            count=len(placement.placements(self.profile))
            summary='F7 — повтор с начала. Образцы результата есть для %d из %d действий.' % (self.profile.verified,len(self.profile.steps))
            if count:
                summary+=' Автоподстройка масштаба и позиции для установок: %d.' % count
            if (count or plan) and not self.angles:
                count=sum(g.kind=="buy" for g in plan) or count
                if plan:
                    summary='F7 · Автоплан 2.6 · установок %d, улучшений %d. End — стоп.' % (count,sum(g.kind=='upgrade' for g in plan))
                else:
                    summary='Совместимый режим. '+summary
            self.status(summary)
        else:
            self.status('Открой учебное поле и нажми F7.')
        key=self.choice_keys.get(self.chooser.current())
        if key!=self.last_choice:
            try:
                remember_choice(key)
                self.last_choice=key
            except OSError:
                self.log('Не удалось запомнить выбранную запись для следующего запуска.')
        self.redraw()

    def redraw(self):
        c=self.map
        c.delete('all')
        profile=self.profile
        steps=profile.steps if profile else None
        if self.route==endless.MODE:
            self.info.config(text='Бесконечный режим   ·   без записи')
            c.create_text(15,10,anchor='nw',width=max(265,c.winfo_width()-26),
                          font=font(14,True),fill=INK,text='F7 при появлении Naughty or Nice. Выбор чередуется по матчам. После голосования — поиск выхода, защита дороги и прокачка. End — стоп.')
            return
        if self.route:
            self.info.config(text='Игра %d   ·   ночь %d   ·   без записи'%self.route)
            c.create_text(15,10,anchor='nw',width=max(265,c.winfo_width()-26),
                          font=font(14,True),fill=INK,text='F7 в меню Choose Game. Сложность остаётся выбранной в игре. Повторы после победы и поражения настраиваются отдельно.')
            return
        if self.autonomous:
            self.info.config(text='Без записи   ·   выбор юнитов по балансу')
            c.create_text(15,10,anchor='nw',width=max(265,c.winfo_width()-26),
                          font=font(14,True),fill=INK,text='F7 в матче, когда видны цены. Программа выберет доступную карточку, расставит юнитов и проверит улучшения. End — стоп.')
            return
        if self.angles:
            self.info.config(text='Знакомых ракурсов %d   ·   %d × %d' % (len(self.angles),*profile.size))
            c.create_text(15,12,anchor='nw',width=max(265,c.winfo_width()-26),
                          font=font(14,True),fill=INK,
                          text='Сверю стартовый вид и выберу одну запись. Координаты останутся как в записи. Если вид незнаком или подходят несколько записей, мышь останется на месте.')
            return
        if self.night:
            self.info.config(text='4 размещения   ·   9 улучшений   ·   15 волн')
            c.create_text(15,12,anchor='nw',width=max(265,c.winfo_width()-26),
                          font=font(14,True),fill=INK,text='Старт с 600 на балансе. Карточки 5 и 4.\n\nПроверяю цену и уровень после покупки.\nКамера и раскладка как в примере.')
            return
        if steps:
            width,height=profile.size
            n=len(steps)
            pts=[(s.pos[0]/width,s.pos[1]/height) for s in steps]
            text='%d действий   ·   %d:%02d   ·   %d × %d' % (n,profile.end_time//60,profile.end_time%60,width,height)
        else:
            pts=[(demo.CENTERS[i][0]/320,.55) for i in demo.ORDER]
            text='4 действия   ·   '+('случайный порядок кнопок' if self.smart.get() else 'порядок из записи')
        self.info.config(text=text)
        width,height=max(20,c.winfo_width()-36),max(20,c.winfo_height()-35)
        coords=[(18+x*width,17+y*height) for x,y in pts]
        if len(coords)>1 and not (self.smart.get() and not profile):
            c.create_line(*[v for pt in coords for v in pt],fill='#b4c6f4',width=2,dash=(4,3))
        for i,(x,y) in enumerate(coords):
            marker=len(coords)<=12 or i in (0,len(coords)-1)
            r=10 if marker else 3
            c.create_oval(x-r,y-r,x+r,y+r,fill=BLUE if i else '#10775e',outline=WHITE,width=1)
            if marker:
                c.create_text(x,y,text=str(i+1) if i<99 else '✓',fill=WHITE,font=font(11,True))

    def status(self,text,error=False):
        self.msg.config(text=text,fg=RED if error else INK)
        self.log(text)
        self.sync_overlay()

    def stop(self):
        if self.busy and self.action=='rec':
            self.finish.set()
            return
        self.halt.set()
        if self.busy:
            self.status('Остановка…')
        else:
            self.status('Нет активного прохода.')

    def countdown(self,action):
        if self.busy:
            return
        if action=='run' and not self.profile and not self.night and not getattr(self,'autonomous',False):
            self.practice()
            self.busy=True
            self.halt.clear()
            self.tick('practice',1)
            return
        self.busy=True
        self.halt.clear()
        self.tick(action,5)

    def tick(self,action,n):
        if self.halt.is_set() or w.stop_key():
            self.busy=False
            self.status('Отменено.')
            return
        if n:
            self.status('Учебный автопроход начнётся через секунду. End отменяет запуск.'
                        if action=='practice' else
                        'Переключись в окно игры. Старт через %d с. End отменяет запуск.' % n)
            self.root.after(1000,lambda:self.tick(action,n-1))
        else:
            self.busy=False
            self.start(action)

    def start(self,action):
        if self.busy:
            return
        exercise=self.exercise
        try:
            target=w.Target(exercise.hwnd if exercise else None)
            if self.overlay:
                self.overlay.place(target.hwnd)
            profile=self.profile
            if action=='practice':
                if target.kind!='practice':
                    raise ValueError('Учебное поле потеряло фокус. Автопроход отменён.')
                action,profile='run',None
            elif action=='run' and self.autonomous:
                if target.kind!='roblox':raise ValueError('Открой уровень Roblox и нажми F7.')
                action='autonomous'
                profile=self.route
            elif action=='run' and self.night:
                action='night'
            elif action=='run' and self.angles:
                action,profile='angles',self.angles
            if action=='run' and not profile:
                if target.kind!='practice':
                    raise ValueError('Выбери запись Roblox в списке. Учебный пример работает только на учебном поле.')
                profile=demo.example(target.size)
            if target.kind=='practice' and exercise.i==4:
                exercise.reset()
            self.busy=True
            self.halt.clear()
            self.action=action
            self.finish.clear()
            self.flag.config(text='●   ЗАПИСЬ' if action=='rec' else '●   АВТОПРОХОД')
            self.status('Запуск записи…   End — сохранить.' if action=='rec' else 'Запуск…   End — остановить.')
            name=self.name.get().strip()[:52] or time.strftime('Уровень %d.%m %H.%M')
            args=(action,target,name,profile,.84 if self.strict.get() else .72,
                  self.smart.get(),self.retry.get(),int(self.delay.get()),self.auto_turn.get(),
                  self.repeat_loss.get(),self.repeat_win.get(),self.unlimited.get())
            self.worker=threading.Thread(target=self.process,args=args,daemon=False)
            self.worker.start()
        except Exception as err:
            self.busy=False
            self.status(str(err),True)

    def process(self,action,target,name,profile,threshold,smart,retry,delay_ms,auto_turn=False,repeat_loss=False,repeat_win=False,unlimited=False):
        def send(key,value):
            self.events.put((key,value))
        cap=None
        awake=False
        try:
            if action not in ('rec','practice'):
                awake=w.keep_awake(True)
                if not awake:send('log','Windows не приняла запрос на блокировку сна.')
            cap=w.Capture(target)
            if action=='rec':
                doc=w.record(target,cap.grab,self.halt,send,name,self.finish)
                path=p.save(DATA,doc)
                send('saved',path)
            elif action=='angles':
                send('result',w.play_angles(target,cap.grab,self.halt,send,profile,threshold,smart,retry,delay_ms))
            elif action=='autonomous':
                import autonomous
                send('result',autonomous.play(target,cap,self.halt,send,delay_ms,auto_turn,unlimited,profile,repeat_loss,repeat_win))
            elif action=='night':
                send('result',night.run(target,cap,self.halt,send,delay_ms,retry))
            else:
                send('result',w.play_loop(target,cap.grab,self.halt,send,profile,threshold,smart,retry,
                                          delay_ms,auto_turn,repeat_loss,repeat_win,unlimited))
        except w.Stopped:
            send('result','Остановлено пользователем.')
        except Exception as err:
            send('error',str(err))
        finally:
            if awake:w.keep_awake(False)
            if cap:
                cap.close()
            send('end',None)

    def poll(self):
        # A resume key pressed while a worker finishes must not start a new run.
        was_busy=self.busy
        while not self.events.empty():
            event,value=self.events.get_nowait()
            if event=='window':
                self.window_panel.update(*value)
            elif event=='end':
                if self.action=='multi':
                    self.window_panel.lock(False)
                    self.window_panel.note.config(text=self.msg['text'],fg=self.msg['fg'])
                    self.pin()
                self.busy=False
                self.action=None
                self.flag.config(text='●   ГОТОВ')
                self.sync_overlay()
            elif event=='log':
                self.log(value)
            elif event=='waiting':
                self.msg.config(text=value,fg=INK)
                self.sync_overlay()
            elif event in ('paused','resumed'):
                self.flag.config(text='●   ПАУЗА' if event=='paused' else '●   АВТОПРОХОД')
                self.status(value)
            elif event=='saved':
                self.refresh(value)
                if self.profile:
                    count=len(placement.placements(self.profile))
                    auto=(' Первый ракурс запомнен.' if self.profile.calibration and self.profile.auto_calibration else '')
                    if not auto and count:
                        auto=' Первая точка не запомнена; запись всё равно доступна.'
                    self.status('Сохранено. Образцы результата: %d из %d.%s F7 — старт.' %
                                (self.profile.verified,len(self.profile.steps),auto))
                else:
                    self.status('Не удалось открыть сохранённую запись. Проверь папку записей.',True)
            else:
                self.status(value,event=='error')
        if self.closing and not self.busy:
            self.root.destroy()
            return
        if not self.closing:
            self.keys(was_busy)
        self.root.after(12,self.poll)

    def keys(self,was_busy):
        # Consume all edges together. End wins even when F6/F7 are pressed
        # in the same interval. A held key must not restart a finished run.
        now={key:w.down(key) for key in self.last}
        pressed={key for key,held in now.items() if held and not self.last[key]}
        self.last=now
        combo=w.mini_key()
        toggle=combo and not self.mini_key
        self.mini_key=combo
        if now[w.END]:
            if self.busy and w.END in pressed:
                self.stop()
            return
        if toggle and self.action!='multi':
            self.toggle_mini()
            return
        if was_busy or self.busy or len(pressed)!=1:
            return
        if self.window_panel and w.foreground()==w.ancestor(self.window_panel.win.winfo_id(),2):
            if w.F7 in pressed:self.window_panel.start()
            return
        if w.F7 in pressed and not self.profile and not self.night and not getattr(self,'autonomous',False) and (
                w.foreground()==w.ancestor(self.root.winfo_id(),2)):
            self.countdown('run')
        else:
            self.start('rec' if w.F6 in pressed else 'run')

    def close(self):
        self.closing=True
        self.halt.set()


def bundled_tk_environment():
    """Don't depend on Tcl/Tk or TCL_LIBRARY from the user's development PC."""
    runtime=BASE/'runtime'
    if Path(sys.executable).resolve().parent!=runtime.resolve():
        return
    for var,dirname,name,version in [('TCL_LIBRARY','tcl','init.tcl',tk.TclVersion),
                                      ('TK_LIBRARY','tk','tk.tcl',tk.TkVersion)]:
        os.environ.pop(var,None)
        for script in sorted((runtime/'tcl').glob(dirname+str(version)+'*/'+name)):
            os.environ[var]=str(script.parent)
            break


def verify_runtime():
    """Smoke test the shipped interpreter, native bindings, Tk and bundled model; no input."""
    root=tk.Tk()
    try:
        root.withdraw()
        from types import SimpleNamespace
        flags={name:tk.BooleanVar(root,value=True) for name in ('auto_turn','unlimited','repeat_loss','repeat_win')}
        preview=SimpleNamespace(root=root,busy=False,stop=lambda:None,**flags)
        items=[multi.Window(n,n+100,(n*960,40,960,540)) for n in (1,2)]
        dialog=WindowPanel(preview,items)
        dialog.rows[1][1].set(True)
        dialog.refresh()
        dialog.lock(True)
        dialog.update(1,'Проверка')
        dialog.lock(False)
        if (not dialog.rows[1][1].get() or dialog.rows[2][1].get() or
                [row[2].get() for row in dialog.rows.values()]!=['1.4','Endless']):
            raise RuntimeError('Не удалось проверить выбор окон.')
        dialog.win.destroy()
        root.update_idletasks()
        if (BASE/'wave.ico').exists():
            root.iconbitmap(str(BASE/'wave.ico'))
        # A development PC may also have Tcl and Tk installed. A portable
        # build must find its own scripts or an embedded Tcl/Tk zipfs.
        runtime=BASE/'runtime'
        if runtime.is_dir():
            for variable in ('tcl_library','tk_library'):
                library=str(root.getvar(variable))
                if not (library.startswith('//zipfs:') or
                        Path(library).resolve().is_relative_to(runtime.resolve())):
                    raise RuntimeError('Внешняя библиотека %s: %s' % (variable,library))
        if demo.example((800,450)).verified!=4:
            raise RuntimeError('Не удалось загрузить учебное поле.')
    finally:
        root.destroy()


def main():
    if not w.WINDOWS:
        raise SystemExit('WavePilot работает только в Windows. Для симуляции запустите: python3 -B check.py')
    w.set_dpi()
    mutex=w.fn(w.K,'CreateMutexW',w.P,w.P,w.B,w.T.LPCWSTR)
    w.C.set_last_error(0)
    handle=mutex(None,False,'Local\\WavePilot.OneProcess.1')
    if not handle or w.C.get_last_error()==183:
        messagebox.showinfo('WavePilot','Окно WavePilot уже открыто. Переключись в него через Alt + Tab.')
        return
    try:
        root=tk.Tk()
        app=App(root)
        root.mainloop()
    finally:
        w.close(handle)


if __name__=='__main__':
    bundled_tk_environment()
    if sys.argv[1:]==['--verify']:
        verify_runtime()
    else:
        main()
