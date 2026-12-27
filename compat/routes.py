"""Visible route graph on the normalized game frame. Does not read client state."""
from collections import Counter
from math import hypot

def cell(q):return q[0]//5,q[1]//5
def pixel(q):return 5*q[0]+2,5*q[1]+2
def dist(a,b):return hypot(a[0]-b[0],a[1]-b[1])

def components(points,diagonal=True):
    points=set(points)
    steps=((-1,0),(1,0),(0,1),(0,-1))
    if diagonal:steps+=((-1,-1),(-1,1),(1,-1),(1,1))
    while points:
        group=[points.pop()]
        for x,y in group:
            for i,j in steps:
                q=x+i,y+j
                if q in points:
                    points.remove(q)
                    group.append(q)
        yield group

def markers(frame):
    # A saturated lamp is only evidence if it flanks a dark opening.
    # Exclude HUD, large roofs, long road borders and isolated sparks.
    marks=(set(),set())
    dark=set()
    green=set()
    for y in range(7,139):
        for x in range(5,315):
            if (y<32 and 91<x<229) or (y<19 and x>275) or (y>121 and x<31):continue
            k=4*(320*y+x)
            b,g,r=frame[k:k+3]
            if b>142 and g>66 and b>g*1.14 and r<65:marks[0].add((x,y))
            elif r>169 and r>2*max(b,g):marks[1].add((x,y))
            if b<46 and g<42 and r<42:dark.add((x,y))
            if x%3==2 and y%3==2 and y>35 and 18<x<302 and 29<g<113 and g>=b-2 and g>r+7 and b>7:
                green.add((x,y))
    portals=[[],[]]
    for side,points in enumerate(marks):
        for group in components(points,False):
            if not 3<=len(group)<=132:continue
            xs,ys=zip(*group)
            width,height=max(xs)-min(xs)+1,max(ys)-min(ys)+1
            if min(width,height)<2 or max(width,height)>16 or len(group)<width*height*.42:continue
            a,b=round(sum(xs)/len(xs)),round(sum(ys)/len(ys))
            center=hypot(a-160,(b-90)*1.3)<31
            # Require the bright core of a lamp, not a red unit or the
            # outline of a path. A light on a neutral door panel can be
            # viewed from behind, with the opening completely occluded.
            strong=sum((frame[k+2]>=228 and max(frame[k],frame[k+1])<86) if side else
                       (frame[k]>=180 and frame[k+2]<65)
                       for x,y in group for k in [4*(320*y+x)])
            if strong<max(2,len(group)*.32):continue
            surround=[]
            for i,j in ((-1,0),(1,0),(0,1),(0,-1),(-1,1),(1,1),(-1,-1),(1,-1)):
                x,y=a+i*(width//2+2),b+j*(height//2+2)
                if not (0<=x<320 and 0<=y<180):continue
                k=4*(320*y+x)
                bgr=frame[k:k+3]
                if min(bgr)>45 and 80<=max(bgr)<224 and max(bgr)-min(bgr)<75:surround.append(bgr)
            panel=len(surround)>=4 and len(group)>=3 and max(width,height)<=11
            best=None
            for i,j in ((-1,0),(1,0),(0,-1),(0,1),(-.7,.7),(.7,.7),(-.7,-.7),(.7,-.7)):
                for r in (8,13,18):
                    x,y=round(a+r*i),round(b+r*j)
                    if (x,y) not in dark:continue
                    density=sum((x+u,y+v) in dark for u in range(-4,5,2) for v in range(-4,5,2))
                    if density<20:continue
                    value=density-r*.38
                    if not best or value>best[0]:best=value,(x,y)
            if center and (not panel or not any(frame[4*(320*y+x)+(2 if side else 0)]>=(244 if side else 204) for x,y in group)):continue
            if panel:portals[side].append(((a,b),(a,b)))
            elif best and len(group)>=4:portals[side].append((best[1],(a,b)))
    return portals,green

class Road(set):
    """Retain the road mask for clearance checks alongside a coarse graph."""
    def __init__(self,points,portals):
        super().__init__(points)
        cells={cell(q) for q in points}
        self.entrances=[]
        self.exits=[]
        self.paths=[]
        self.final=[]
        self.hubs=Counter()
        self.connected=set()
        if not cells:return
        # Associate both lamps of one door with a single road contact.
        for marks,out in zip(portals,(self.entrances,self.exits)):
            candidates=[]
            for gate,lamp in marks:
                q=min(cells,key=lambda q:(dist(pixel(q),gate),q))
                gap=dist(gate,pixel(q))
                if gap>26 or dist(lamp,pixel(q))>34:continue
                if out is self.entrances and any(dist(gate,other)<12 for other,_ in portals[1]):continue
                if out is self.exits and any(dist(gate,other)<19 for other,_ in portals[0]):continue
                candidates.append((gap,q))
            for gap,q in sorted(candidates):
                if all(dist(q,z)>4 for z in out):out.append(q)
        if not self.entrances or not self.exits:return
        paths=[]
        for end in self.exits:
            queue=[end]
            parent={end:None}
            for x,y in queue:
                for i,j in ((1,0),(-1,0),(0,1),(0,-1),(1,1),(-1,1),(1,-1),(-1,-1)):
                    q=x+i,y+j
                    if q in cells and q not in parent:
                        queue.append(q)
                        parent[q]=x,y
            for src in self.entrances:
                if src not in parent or dist(src,end)<7:continue
                q=src
                path=[]
                while q is not None:
                    path.append(q)
                    q=parent[q]
                if len(path)>=10:paths.append((len(path),src,end,path))
        # Account for each observed gate, without inventing every possible
        # entrance/exit pairing in a connected intersection.
        used_in=set()
        used_out=set()
        for _,src,end,path in sorted(paths):
            if src in used_in and end in used_out:continue
            used_in.add(src)
            used_out.add(end)
            self.connected.update(path)
            self.hubs.update(path[2:-2])
            self.paths.append(path)
        for end in sorted(used_out):
            arm=set()
            for path in self.paths:
                if path[-1]==end:arm.update(path[-10:])
            zone={q for q in points if any(dist(cell(q),r)<=1.5 for r in arm)}
            if len(zone)>=10:self.final.append(zone)

    def bonus(self,near):
        if not self.paths:return 0
        covered={cell(q) for q in near}
        n=len(covered & self.connected)
        if not n:return -28
        shared=sum(self.hubs[q]>1 for q in covered)
        return min(30,n*3)+min(36,shared*9)+16*any(z.intersection(near) for z in self.final)

    def describe(self):
        return 'Входы %s · выходы %s · связанных маршрутов %d'%(
            [pixel(q) for q in self.entrances],[pixel(q) for q in self.exits],len(self.paths))

def analyze(frame,base):
    portals,green=markers(frame)
    if not any(portals):return Road(base,portals)
    original=Road(base,portals)
    # A low-contrast lane may blend into dark flooring. Grow only elongated
    # connected stretches and keep them only when anchored by gate evidence.
    cells={cell(q) for q in green}
    keep=set()
    for arm in components(cells):
        if len(arm)<16:continue
        xs,ys=zip(*arm)
        if max(max(xs)-min(xs),max(ys)-min(ys))<8:continue
        inside=sum(all((x+i,y+j) in cells for i,j in ((2,0),(-2,0),(0,2),(0,-2))) for x,y in arm)
        if inside<.36*len(arm):keep.update(arm)
    if not keep:return original
    candidate=Road({q for q in green if cell(q) in keep},portals)
    if candidate.paths and len(candidate.paths)>=len(original.paths):return candidate
    if not original.paths and candidate.exits and len(candidate)>max(35,len(base)*1.35):return candidate
    return original

