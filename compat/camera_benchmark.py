"""Optional synthetic camera stress test. Requires Pillow; sends no input."""
from PIL import Image,ImageDraw
from itertools import product
from types import SimpleNamespace
import pilot as p

def frame(variant=0,shift=(0,0),light=0,flare=None,target=(151,101),hud=None):
    im=Image.new('RGB',(320,180),'#526342'); d=ImageDraw.Draw(im); dx,dy=shift
    def box(b,fill,ellipse=False):
        x,y,a,z=b
        (d.ellipse if ellipse else d.rectangle)((x+dx,y+dy,a+dx,z+dy),fill)
    roads=[[(46,180),(72,137),(146,116),(166,63),(230,32),(249,0)],
           [(165,180),(139,142),(199,97),(194,62),(244,42),(277,0)]]
    d.line([(x+dx,y+dy) for x,y in roads[variant]],fill='#a05e44',width=19)
    for x,y in [(15,116),(58,48),(70,66),(50,66),(240,101),(275,108),(245,130),(204,70)]:
        if variant: x=(x*7+80)%270+14
        box((x,y,x+13,y+15),'#2d4d3b',True)
    box((67,72,110,108),'#bfbd87'); box((67,67,110,75),'#574535'); box((204,98,232,114),'#7a9067')
    if target:
        x,y=target; box((x-6,y-5,x+6,y+5),'#d0ad63')
    if light: im=im.point(lambda i:max(0,min(i+light,255)))
    d=ImageDraw.Draw(im)
    if flare: d.ellipse((flare[0]-10,flare[1]-10,flare[0]+10,flare[1]+10),fill='#f8bc74')
    if hud:
        d.rectangle((0,0,320,22),fill=hud); d.rectangle((0,155,320,180),fill=hud)
    return im.convert('RGBA').tobytes('raw','BGRA')

def run(camera_match):
    refs=[SimpleNamespace(start_view=p.start_view(frame(i))) for i in range(2)]
    for shifts in [[(0,0)],[(1,0)],[(2,0),(3,0),(4,0),(0,4),(0,-4),(-4,-4),(6,4),(-6,4)]]:
        rows=[(v,camera_match(frame(v,s,l,f),refs))
              for v,s,l,f in product((0,1),shifts,(-16,-8,0,8,16),(None,(150,100),(206,40),(50,60)))]
        print(len(rows),sum(x is not None for _,x in rows),sum(x==v for v,x in rows))

if __name__=='__main__':
    print('before veto: entries/matched/same-source')
    veto=p.camera_off_center
    p.camera_off_center=lambda *args:False
    try:
        run(p.camera_match)
    finally:
        p.camera_off_center=veto
    print('with veto: entries/matched/same-source')
    run(p.camera_match)
