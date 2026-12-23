"""Reproducible, offline four-step exercise. Rendering shared with headless tests."""
import pilot as p

BG, TILE, READY, DONE = '#101d34','#32445e','#47edb1','#1c856d'
END = '#124d57'
CENTERS = [(49,100),(123,100),(197,100),(271,100)]
ORDER = (1,3,0,2)


def boxes(index, active, order=ORDER):
    final = index==len(ORDER)
    yield (0,0,320,180,END if final else BG)
    for i,(x,y) in enumerate(CENTERS):
        state = DONE if i in order[:index] else READY if active and i==order[index] else TILE
        yield (x-31,y-27,x+31,y+27,state)
    if final:
        yield (4,4,316,64,READY)
        yield (4,132,316,176,READY)


def frame(index, active, order=ORDER):
    buf = bytearray(p.W*p.H*4)
    for x0,y0,x1,y1,color in boxes(index,active,order):
        line = (bytes.fromhex(color[1:])[::-1]+bytes([0]))*(x1-x0)
        for y in range(y0,y1):
            start = (y*p.W+x0)*4
            buf[start:start+len(line)] = line
    return bytes(buf)


def example(size):
    steps = []
    for i,n in enumerate(ORDER):
        x,y = CENTERS[n]
        t = .7*(i+1)
        pos = x*size[0]//p.W,y*size[1]//p.H
        block = frame(i,False)
        steps.append(p.teach(t,'left',pos,size,
                             [(t-.6,block),(t-.5,block),(t-.02,frame(i,True))]))
        after=frame(i+1,False)
        p.learn_effect(steps[-1],size,frame(i,True),t+.075,[(t+.19,after),(t+.29,after)])
    return p.Profile(dict(name='Учебный проход',version=2,target='practice',size=size,steps=steps,
                          end_time=3.1,end=p.pack(p.scene(frame(4,False)))))
