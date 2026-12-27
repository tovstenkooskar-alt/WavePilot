"""Entry-point and recording regressions. No desktop, global hotkeys or real input."""
import runpy
import threading
from contextlib import contextmanager
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import pilot as p
import practice
import winpilot as w


@contextmanager
def substitute(obj, **overrides):
    original={key:getattr(obj,key) for key in overrides}
    try:
        for key,value in overrides.items():
            setattr(obj,key,value)
        yield
    finally:
        for key,value in original.items():
            setattr(obj,key,value)


class Clock:
    def __init__(self):
        self.t=0.
    def wait(self,s):
        self.t+=s
    def is_set(self):
        return False


def record(hold):
    timer=Clock()
    target=SimpleNamespace(check=lambda:None, local=lambda:(100,100),
                           size=(800,450),kind='practice')
    before,after=practice.frame(0,False),practice.frame(1,False)
    def keys(key):
        return ((key==0x78 and .06<=timer.t<.12) or  # F9 must be ignored
                (key==1 and .18<=timer.t<.18+hold) or
                (key==w.END and .22<=timer.t<.24))
    with substitute(w,clock=lambda:timer.t,down=keys):
        doc=w.record(target,lambda:before if timer.t<.18+hold else after,
                     timer,lambda *args:None,'End')
    return doc,after


def shortcuts(gui):
    states=set()
    events=[]
    app=SimpleNamespace(last={k:False for k in (w.F6,w.F7,w.END)},mini_key=False,
                        busy=False,action=None,profile=True,night=False,window_panel=None,
                        halt=threading.Event(),finish=threading.Event(),
                        status=lambda msg:None,start=events.append,
                        toggle_mini=lambda:events.append('mini'))
    app.stop=lambda:gui.stop(app)
    def keys(*held):
        states.clear()
        states.update(held)
        gui.keys(app,app.busy)
    with substitute(w,down=states.__contains__):
        combo=(0x11,0x12,0x57)
        keys(0x11,0x57)
        keys(*combo)
        keys(*combo)
        keys(0x11,0x12)
        keys(*combo)
        assert events==['mini','mini']
        keys(w.END,w.F7)
        keys(w.F7)
        assert len(events)==2
        keys()
        keys(w.F7)
        app.busy=True
        for action in (None,'angles','night','run','multi','rec'):
            app.action=action
            app.halt.clear()
            app.finish.clear()
            keys(0x78)
            assert not app.halt.is_set() and not app.finish.is_set() and not w.stop_key()
            keys(w.END,w.F6)
            assert w.stop_key()
            assert app.finish.is_set()==(action=='rec')
            assert app.halt.is_set()==(action!='rec')
            keys()
        assert events==['mini','mini','run']
    print('Ctrl+Alt+W toggles once per press, End saves or stops, F9 ignored')


def run():
    assert w.expense([(0.8,800),(0.9,800),(1.3,300),(1.4,300)],1.,1.1)==500
    for state in ((None,None),(300,810),(300,None),(800,800),(900,900)):
        assert w.expense([(.8,800),(.9,800),(1.3,state[0]),(1.4,state[1])],1.,1.1) is None
    purchase=SimpleNamespace(pos=(10,20),preview=True,spend=500)
    target=SimpleNamespace(check=lambda:None,local=lambda:purchase.pos)
    for amount,allowed in [(499,False),(500,True),(None,True)]:
        with substitute(w,balance=lambda f:amount,down=lambda k:False):
            assert w.funds_ready(purchase,None,Clock(),target,lambda *a:None,1)==allowed
    doc,after=record(.12)
    assert len(doc['steps'])==1 and abs(doc['steps'][0]['hold']-.12)<.005
    assert doc['end_time']>=.30 and p.Profile(doc).matches_end(after)
    try:
        record(.85)
    except RuntimeError as err:
        assert 'удержание' in str(err)
    else:
        raise AssertionError('End saved an unsupported hold')

    del doc['end']
    try:
        p.Profile(doc)
    except ValueError as err:
        assert 'финального' in str(err)
    else:
        raise AssertionError('Missing finish image accepted')

    gui=runpy.run_path(str(Path(__file__).with_name('WavePilot.pyw')))['App']
    shortcuts(gui)
    queue=[]
    started=[]
    app=SimpleNamespace(busy=False,profile=None,night=False,
                        halt=threading.Event(),status=lambda msg:None,
                        practice=lambda:started.append('open'),
                        root=SimpleNamespace(after=lambda ms,f:queue.append(f)),
                        start=lambda mode:started.append(mode))
    app.tick=lambda *args:gui.tick(app,*args)
    with substitute(w,down=lambda k:False):
        gui.countdown(app,'run')
    assert app.busy and started==['open'] and len(queue)==1
    with substitute(w,down=lambda k:False):
        queue.pop()()
    assert not app.busy and started==['open','practice']

    app=SimpleNamespace(busy=False,profile=None,night=True,exercise=None,overlay=None)
    messages=[]
    app.status=lambda msg,error:messages.append((msg,error))
    with substitute(w,Target=lambda hwnd:SimpleNamespace(kind='roblox')):
        gui.start(app,'practice')
    assert not app.busy and messages[0][1] and 'фокус' in messages[0][0]
    class Chooser(dict):
        def current(self,index=None):
            if index is not None:
                self.index = index
            return self.index

    app=SimpleNamespace(chooser=Chooser(),choose=lambda:None)
    with TemporaryDirectory(prefix='wavepilot-angles-') as tmp:
        folder=Path(tmp)/'Runs'
        doc,_=record(.12)
        doc.update(target='roblox',name='Уровень A')
        saved=p.save(folder,doc)
        other=p.save(folder,doc)
        p.save(folder,dict(doc,name='Уровень B'))
        older=dict(doc)
        del older['start_view']
        old=p.save(folder,older)
        globals_=gui.refresh.__globals__
        original=globals_['DATA']
        try:
            globals_['DATA']=folder
            gui.refresh(app,saved)
            selected,=app.angle_rows
            assert app.paths[app.chooser.current()]==saved
            assert saved in app.paths and len(app.angle_rows[selected])==2
            assert 'Уровень A' in app.chooser['values'][selected]
            assert all(profile.start_view is not None for profile in app.angle_rows[selected])
            globals_['remember_choice'](app.choice_keys[app.chooser.current()])
            gui.refresh(app)
            assert app.paths[app.chooser.current()]==saved
            globals_['remember_choice'](app.choice_keys[selected])
            gui.refresh(app)
            assert app.chooser.current()==selected
            gui.refresh(app,old)
            assert app.paths[app.chooser.current()]==old
            other.unlink()
            p.save(folder,doc)
            gui.refresh(app)
            assert app.chooser.current()==0  # changed membership cannot silently arm a route
            globals_['remember_choice'](None)
            assert globals_['last_choice']() is None
        finally:
            globals_['DATA']=original
    print('Recording, exercise start, focus loss, single replay, explicit group and restore OK')


if __name__=='__main__':
    run()
