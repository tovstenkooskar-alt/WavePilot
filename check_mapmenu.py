"""Offline menu transitions across repeated rounds."""
from types import SimpleNamespace
import mapmenu as m
import winpilot as w
from check_regressions import substitute

def simulate(frames,route):
    class Session:
        target=SimpleNamespace(size=(2560,1440))
        time=0
        index=0
        clicks=[]
        def report(self,*args):pass
        def grab(self):return frames[self.index]
        def frame(self,t):self.time+=t
        def aim(self,a):pass
        def press(self,a):
            self.clicks.append(a.pos)
            if len(self.clicks)>1:self.index=min(self.index+1,len(frames)-1)
    g=Session()
    with substitute(w,clock=lambda:g.time):
        assert m.navigate(g,g,route)
    assert len(g.clicks)==4 and g.clicks[0]==g.clicks[1] and g.clicks[-1][1]>900,g.clicks

def fake(game,night,selection):
    raw=bytearray(1280*720*4)
    def line(left,right,y,green=False):
        for x in range(left,right):
            i=(y*1280+x)*4
            raw[i:i+3]=bytes((0,235,0) if green else (248,248,248))
    for y in range(172,187):line(532,704,y)
    for n,x in enumerate((596,669),1):
        for y in (226,227,292,293):line(x-34,x+34,y,selection>=1 and game==n)
        for y in range(251,268):line(x-5,x+5,y,selection>=1 and game==n)
    if selection:
        for i in range(6):
            for y in (230,252):line(842,1012,y+i*29,selection>=2 and night==i+1)
    if selection==2:
        for y in (474,514):line(873,980,y,True)
        for y in range(488,501):line(898,955,y,True)
    return raw

def run():
    assert not m.inspect(bytes(1280*720*4),(1,1))
    for game in (1,2):
        for night in range(1,7):
            route=(game,night)
            stages=[fake(game,night,i) for i in range(3)]
            assert [m.inspect(f,route)[0] for f in stages]==['game','night','vote']
            simulate(stages,route)
    print('All 12 routes, repeated rounds, ignored first press and unknown screen OK')

if __name__=='__main__':run()
