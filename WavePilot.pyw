"""WavePilot | Python 3.11+ / Windows. Run this file or use the included runtime."""
import os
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
import practice as demo

DATA = Path(os.environ.get('LOCALAPPDATA', str(Path.home()))) / 'WavePilot' / 'Runs'
BG='#eff3f8'
INK='#12213b'
MUTED='#51647c'
WHITE='#ffffff'
BLUE='#2856dc'
MINT='#5cf2bf'
SOFT='#eaf0ff'
RED='#b53d4c'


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
        top.title('WavePilot    /    Учебное поле     ·     F7 — автопроход      R — сброс      F9 — стоп')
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
        for x,y,a,b,color in demo.boxes(self.i,self.ready):
            c.create_rectangle(x*self.w/320,y*self.h/180,a*self.w/320,b*self.h/180,
                               outline='',fill=color)
        if self.i==4:
            self.txt(79,'4 из 4  ·  Готово',33,INK)
            self.txt(102,'F9 — закончить запись     /     R — сначала',15,INK)
            return
        self.txt(25,'Учебный проход    /    %d из 4' % self.i,23)
        self.txt(44,'Нажми F7 для автопрохода или F6 для записи своих кликов',15,'#afc4e3')
        for i,(x,y) in enumerate(demo.CENTERS):
            c.create_text(x*self.w/320,136*self.h/180,text=str(i+1),
                          fill=MINT if self.ready and i==demo.ORDER[self.i] else WHITE,font=font(15,True))
        self.txt(154,'Следующая цель выделена зелёным' if self.ready else 'Ждём сигнал…',16,MINT)

    def hit(self,e):
        if not self.ready or self.i==4:
            return
        x,y=demo.CENTERS[demo.ORDER[self.i]]
        if abs(e.x*320/self.w-x)>31 or abs(e.y*180/self.h-y)>27:
            return
        self.i+=1
        self.ready=False
        self.draw()
        if self.i<4:
            self.job=self.win.after(random.randint(1100,2300),self.light)


class App:
    def __init__(self,root):
        self.root=root
        root.title('WavePilot   /   Визуальный автопроход')
        root.configure(bg=BG)
        if (BASE/'wave.ico').exists():
            root.iconbitmap(str(BASE/'wave.ico'))
        root.minsize(816,565)
        root.geometry('880x628')
        self.exercise=None
        self.events=queue.Queue()
        self.halt=threading.Event()
        self.finish=threading.Event()
        self.action=None
        self.busy=False
        self.closing=False
        self.last={k:w.down(k) for k in (w.F6,w.F7,w.F9)}
        self.paths=[]
        self.profile=None
        self.worker=None
        head=panel(root,INK,padx=24,pady=16)
        head.pack(fill='x')
        logo=tk.Canvas(head,width=40,height=34,bg=INK,highlightthickness=0)
        logo.pack(side='left',padx=(0,8))
        logo.create_line(3,19,10,19,16,6,23,29,30,14,38,14,fill=MINT,width=4,
                         capstyle='round',joinstyle='round')
        label(head,'WavePilot',23,WHITE,True).pack(side='left')
        label(head,'   /   Визуальный автопроход',14,'#b5c5de').pack(side='left')
        self.flag=label(head,'●   ГОТОВ',12,MINT,True)
        self.flag.pack(side='right')
        bottom=panel(root,WHITE,padx=24,pady=12)
        bottom.pack(side='bottom',fill='x')
        self.msg=label(bottom,'Начни с учебного поля. В нём уже есть пример на четыре действия.',14,INK,
                       wraplength=620)
        self.msg.pack(side='left',fill='both',expand=True)
        button(bottom,'F9   Стоп',self.stop,'#ffeced',RED).pack(side='right')
        body=panel(root,BG,padx=22,pady=17)
        body.pack(fill='both',expand=True)
        bar=panel(body,WHITE,padx=20,pady=14)
        bar.pack(fill='x',pady=(0,14))
        button(bar,'Учебное поле   →',self.practice,SOFT,BLUE).pack(side='right')
        label(bar,'1   Запиши прохождение      2   Вернись на старт      3   Запусти',15,INK,True).pack(anchor='w')
        label(bar,'Горячие клавиши работают, пока открыта программа и активно окно игры.',13,MUTED).pack(anchor='w',pady=(4,0))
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
        label(left,'Название уровня',13,MUTED).pack(anchor='w',pady=(10,4))
        field=panel(left,BG,padx=9,pady=7)
        field.pack(fill='x')
        self.name=tk.Entry(field,relief='flat',bd=0,bg=BG,fg=INK,font=font(15),insertbackground=BLUE)
        self.name.insert(0,'Уровень '+time.strftime('%d.%m %H.%M'))
        self.name.pack(fill='x')
        label(left,'В начале уровня нажми F6. Пройди его обычными кликами. На экране результата нажми F9.',
              14,INK,wraplength=275).pack(anchor='w',pady=(12,6))
        label(left,'F8 запоминает область под курсором как условие следующего клика.',13,MUTED,
              wraplength=275).pack(anchor='w')
        button(left,'F6    Записать',lambda:self.countdown('rec'),INK).pack(side='bottom',fill='x',pady=(10,0))
        label(right,'Мои прохождения',19,INK,True).pack(anchor='w')
        self.chooser=ttk.Combobox(right,state='readonly',font=font(14),width=24)
        self.chooser.pack(fill='x',ipady=4,pady=(10,7))
        self.chooser.bind('<<ComboboxSelected>>',lambda e:self.choose())
        self.info=label(right,'',13,MUTED)
        self.info.pack(anchor='w')
        button(right,'F7    Автопроход',lambda:self.countdown('run')).pack(side='bottom',fill='x',pady=(10,0))
        foot=panel(right,WHITE)
        foot.pack(side='bottom',fill='x',pady=(6,0))
        self.strict=tk.BooleanVar(value=False)
        tk.Checkbutton(foot,text='Строгая проверка',variable=self.strict,font=font(13),fg=INK,
                       selectcolor=WHITE,activebackground=WHITE,bg=WHITE,bd=0).pack(side='left')
        self.link=label(foot,'Папка записей ↗',13,BLUE,True,cursor='hand2')
        self.link.pack(side='right')
        self.link.bind('<Button-1>',lambda e:self.folder())
        self.map=tk.Canvas(right,bg='#f3f6fc',bd=0,highlightthickness=0,height=80)
        self.map.pack(fill='both',expand=True,pady=(8,0))
        self.map.bind('<Configure>',lambda e:self.redraw())
        self.refresh()
        root.protocol('WM_DELETE_WINDOW',self.close)
        root.after(25,self.poll)

    def folder(self):
        DATA.mkdir(parents=True,exist_ok=True)
        os.startfile(str(DATA))

    def practice(self):
        if self.busy:
            return
        if self.exercise:
            self.exercise.win.lift()
            self.exercise.win.focus_set()
        else:
            self.exercise=Exercise(self)
        if not self.profile or self.profile.target!='practice':
            self.chooser.current(0)
            self.choose()

    def refresh(self,saved=None):
        self.paths=[None]
        labels=['Учебный проход   ·   встроенный']
        for path in sorted(DATA.glob('run-*.json'),reverse=True):
            try:
                obj=p.read(path)
                labels.append(('%s   ·   %s' % (obj.name,'Roblox' if obj.target=='roblox' else 'Тест')))
                self.paths.append(path)
            except Exception:
                continue
        self.chooser['values']=labels
        self.chooser.current(self.paths.index(saved) if saved in self.paths else 0)
        self.choose()

    def choose(self):
        idx=self.chooser.current()
        try:
            self.profile=p.read(self.paths[idx]) if idx>0 else None
        except Exception as err:
            self.status(str(err),True)
            self.chooser.current(0)
            self.profile=None
        self.redraw()

    def redraw(self):
        c=self.map
        c.delete('all')
        profile=self.profile
        steps=profile.steps if profile else None
        if steps:
            width,height=profile.size
            n=len(steps)
            pts=[(s.pos[0]/width,s.pos[1]/height) for s in steps]
            text='%d действий   ·   %d:%02d   ·   %d × %d' % (n,profile.end_time//60,profile.end_time%60,width,height)
        else:
            pts=[(demo.CENTERS[i][0]/320,.55) for i in demo.ORDER]
            text='4 действия   ·   кнопки с меняющейся задержкой'
        self.info.config(text=text)
        width,height=max(20,c.winfo_width()-36),max(20,c.winfo_height()-35)
        coords=[(18+x*width,17+y*height) for x,y in pts]
        if len(coords)>1:
            c.create_line(*[v for pt in coords for v in pt],fill='#b4c6f4',width=2,dash=(4,3))
        for i,(x,y) in enumerate(coords):
            marker=len(coords)<=12 or i in (0,len(coords)-1)
            r=10 if marker else 3
            c.create_oval(x-r,y-r,x+r,y+r,fill=BLUE if i else '#10775e',outline=WHITE,width=1)
            if marker:
                c.create_text(x,y,text=str(i+1) if i<99 else '✓',fill=WHITE,font=font(11,True))

    def status(self,text,error=False):
        self.msg.config(text=text,fg=RED if error else INK)

    def stop(self):
        self.halt.set()
        if self.busy:
            self.status('Остановка…')
        else:
            self.status('Нет активного прохода.')

    def countdown(self,action):
        if self.busy:
            return
        if action=='run' and not self.profile:
            self.practice()
            return
        self.busy=True
        self.halt.clear()
        self.tick(action,5)

    def tick(self,action,n):
        if self.halt.is_set():
            self.busy=False
            self.status('Отменено.')
            return
        if n:
            self.status('Переключись в окно игры. Старт через %d с. F9 отменяет запуск.' % n)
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
            profile=self.profile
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
            self.status('Запуск…   F9 — остановить.')
            name=self.name.get().strip()[:52] or time.strftime('Уровень %d.%m %H.%M')
            args=(action,target,name,profile,.84 if self.strict.get() else .72)
            self.worker=threading.Thread(target=self.process,args=args,daemon=False)
            self.worker.start()
        except Exception as err:
            self.busy=False
            self.status(str(err),True)

    def process(self,action,target,name,profile,threshold):
        def send(key,value):
            self.events.put((key,value))
        cap=None
        try:
            cap=w.Capture(target)
            if action=='rec':
                doc=w.record(target,cap.grab,self.halt,send,name,self.finish)
                path=p.save(DATA,doc)
                send('saved',path)
            else:
                send('result',w.play(target,cap.grab,self.halt,send,profile,threshold))
        except w.Stopped:
            send('result','Остановлено пользователем.')
        except Exception as err:
            send('error',str(err))
        finally:
            if cap:
                cap.close()
            send('end',None)

    def poll(self):
        while not self.events.empty():
            event,value=self.events.get_nowait()
            if event=='end':
                self.busy=False
                self.action=None
                self.flag.config(text='●   ГОТОВ')
            elif event=='saved':
                self.refresh(value)
                self.status('Готово. Вернись в начало того же уровня и нажми F7 в окне игры.')
            else:
                self.status(value,event=='error')
        if self.closing and not self.busy:
            self.root.destroy()
            return
        for k in self.last:
            state=w.down(k)
            if state and not self.last[k] and not self.closing:
                if k==w.F9 and self.busy:
                    if self.action=='rec':
                        self.finish.set()
                    else:
                        self.stop()
                elif not self.busy and k!=w.F9 and not w.down(w.F9):
                    self.start('rec' if k==w.F6 else 'run')
            self.last[k]=state
        self.root.after(22,self.poll)

    def close(self):
        self.closing=True
        self.halt.set()


def main():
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
    main()
