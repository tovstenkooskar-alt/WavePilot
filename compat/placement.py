"""Match recorded placement previews against the visible map, without moving HUD controls."""
from copy import copy
from math import hypot, sin, cos, radians

import pilot as p
import tracking


def placement_label(frame):
    # Fixed "Placed:" pixels at 320x180. Ignore the changing count.
    rows=('####..#..................#...',
          '#..#..#..###..###.###.####.#.',
          '####..#..#####...####.#..#.#.',
          '#....###.####.###.###.####...')
    if len(frame)!=4*p.W*p.H:
        return False
    return sum((min(frame[k:k+3])>170)==(ch=='#')
               for y,row in enumerate(rows,137) for x,ch in enumerate(row,136)
               for k in [4*(y*p.W+x)])>=99


def green(data,i):
    b,g,r=data[i:i+3]
    return g>80 and g-r>50 and g-b>50


def tall_preview_side(frame):
    # A full-height red preview can hide the edge even without a black wall.
    # Return the open side for cursor parking only.
    counts=[0,0]
    for x in range(32,288,4):
        hits=0
        for y in range(38,135,4):
            i=4*(y*p.W+x)
            b,g,r=frame[i:i+3]
            hits+=r>50 and r>3*max(b,g)
        if hits>=14:
            counts[int(x>=160)]+=1
    left,right=counts
    return -1 if right>=8 and left<=2 else 1 if left>=8 and right<=2 else 0


def preview_extent(frame,card):
    """Count the tall body and broad range-arc rows near the recorded card."""
    x,y=card
    if not (32<=x<p.W-32 and y>=144):
        return 0,0
    rows=sum(sum(green(frame,4*(v*p.W+u)) for u in range(x-20,x+21,2))>=4
             for v in range(84,140,2))
    outside=(sum(any(green(frame,4*(v*p.W+u)) for u in range(20,p.W-20,3)
                     if abs(u-x)>30) for v in range(42,132,3)) if rows>=12 else 0)
    return rows,outside


def large_preview(frame,card):
    rows,outside=preview_extent(frame,card)
    return rows>=12 and outside>=16


def preview_cleared(frame,card,prior_rows):
    rows,outside=preview_extent(frame,card)
    return not (rows>=12 and outside>=16) and rows<=.65*prior_rows


def blocked_preview(frame):
    """A close-up red placement ghost and wall can hide most of the playfield."""
    red=dark=total=0
    columns=set()
    rows=set()
    for y in range(40,132,3):
        for x in range(32,288,3):
            i=4*(y*p.W+x)
            b,g,r=frame[i:i+3]
            total+=1
            if r>=45 and r>3*max(g,b) and g<42 and b<42:
                red+=1
                columns.add(x)
                rows.add(y)
            elif max(b,g,r)<16:
                dark+=1
    tall=len(columns)>=14 and len(rows)>=15 and red>=.14*total
    wide=len(columns)>=50 and len(rows)>=7 and red>=.11*total and dark>=.18*total
    if (tall or wide) and red+dark>=.36*total:
        return True
    # The near object can clip above the usual field sampling area. Require
    # a continuous wide red band and a dark side, not scattered red enemies.
    if red>=.06*total and tall_preview_side(frame):
        return True
    if dark<.18*total or not wall_side(frame):
        return False
    rows=0
    for y in range(28,58,3):
        run=0
        for x in range(32,288,3):
            i=4*(y*p.W+x)
            b,g,r=frame[i:i+3]
            run=run+1 if r>=45 and r>3*max(g,b) and max(g,b)<42 else 0
            if run>=38:
                rows+=1
                break
    return rows>=4


def wall_side(frame):
    # A large flat dark obstruction at one edge. This only authorizes
    # a short camera probe after a confirmed card, never a placement.
    def dark(left):
        return sum(max(frame[i:i+3])<18 for y in range(60,130,3)
                   for x in range(left,left+60,3) for i in [4*(y*p.W+x)])
    difference=dark(245)-dark(15)
    return -1 if difference>200 else 1 if difference<-200 else 0


def near_wall_preview(frame):
    """A large foreground preview beside a dark edge can hide the map."""
    def dark(x0,x1):
        strips=[]
        for y in range(75,135,12):
            values=[max(frame[4*(v*p.W+x):4*(v*p.W+x)+3])<44
                    for v in range(y,y+12,3) for x in range(x0,x1,3)]
            strips.append(sum(values)/len(values))
        return strips
    left,right=dark(0,70),dark(250,320)
    for side,near,opposite in ((-1,right,left),(1,left,right)):
        if sum(a>=.58 and a-b>=.25 for a,b in zip(near,opposite))<3:
            continue
        if blocked_preview(frame):
            return side
        x0,x1=(170,250) if side<0 else (70,150)
        cells=set()
        count=0
        for y in range(60,145,3):
            for x in range(x0,x1,3):
                i=4*(y*p.W+x)
                b,g,r=frame[i:i+3]
                if g>90 and g-r>55 and g-b>50:
                    cells.add((x//12,y//12))
                    count+=1
        if count>=62 and len(cells)>=8:
            return side
    return 0


def wall_depth(frame,side,cursor):
    """Measure a continuous dark edge opposite a visible placement preview."""
    x,y=cursor
    if not side or (x-160)*side<=0 or not (16<=x<304 and 35<=y<137):
        return 0
    rows=sum(sum(green(frame,4*(v*p.W+u)) for u in range(x-14,x+15))>=3
             for v in range(y-32,y+1))
    if rows<10:
        return 0
    depths=[]
    for v in range(45,96,5):
        for d in range(34,150):
            u=p.W-1-d if side<0 else d
            i=4*(v*p.W+u)
            if max(frame[i:i+3])>18:
                depths.append(d)
                break
    if len(depths)<9 or max(depths)-min(depths)>20:
        return 0
    depth=sorted(depths)[len(depths)//2]
    return depth if depth>=60 else 0


def preview_pixels(step):
    e=step.effect
    if not e or e.sample is not p.response or e.zone!='pos' or step.pos!=step.watch:
        return ()
    return tuple(i for i in e.pixels if 9<=i//3%32<=22 and i//96<11 and
                 green(e.before,i) and not green(e.after,i))


def placement_mask(previous,step):
    """Recognize a bottom-row card followed by a green preview above the cursor."""
    x,y=step.anchor
    if (not getattr(step,'side',None) and previous.button==step.button=='left' and previous.anchor[1]>=144
            and 70<=previous.anchor[0]<=250 and 18<=x<302 and 38<=y<140
            and (54<=x<266 or p.fixed_control(previous,True))):
        mask=preview_pixels(step)
        # A distant unit may be just two or three pixels wide. Require a
        # continuous vertical shape over the cursor for such small previews.
        center=[i for i in mask if 13<=i//3%32<=19]
        narrow=len(center)>=12 and len({i//96 for i in center})>=8
        if (len(mask)>=18 or narrow) and sum(i//96>=5 for i in mask)>=4:
            return mask
    return ()


def placements(profile):
    if profile.target!='roblox':
        return {}
    return {i:mask for i,step in enumerate(profile.steps[1:],1)
            if (mask:=placement_mask(profile.steps[i-1],step))}


def learn_map(steps,size,frame):
    if len(steps)>=2 and steps[-1].get('effect'):
        if placement_mask(p.Step(steps[-2],size),p.Step(steps[-1],size)):
            steps[-1]['map_view']=p.pack(p.map_view(frame))
            tracks=tracking.encode(frame)
            if tracks:
                steps[-1]['tracks']=p.pack(tracks)


def terrain(step):
    """Background from both stored grids. Mask the figure, range circle and bright units."""
    ox,oy=step.anchor
    points=[]
    light=[]
    for data,cols,rows,width,height in ((step.effect.before,32,18,32,18),
                                        (step.net.centers[0],16,10,52,26)):
        for n in range(cols*rows):
            x=(2*(n%cols)+1)*width//(2*cols)-width//2
            y=(2*(n//cols)+1)*height//(2*rows)-height//2
            if abs(x)<=6 and y<=0:
                continue
            b,g,r=data[n*3:n*3+3]
            # A bright floor can cover almost the entire patch. Only take
            # neutral pixels that persist after placing the unit, away from
            # the preview. Require the same palette in the wider map grid.
            if (cols==32 and min(b,g,r)>=145 and max(b,g,r)<=245
                    and max(b,g,r)-min(b,g,r)<=48
                    and sum(abs(v-step.effect.after[3*n+k]) for k,v in enumerate((b,g,r)))<=18):
                light.append((4*((oy+y)*p.W+ox+x),b,g,r))
            if max(b,g,r)>145 or g>r+10 or (r>85 and r>g+35):
                continue
            points.append((4*((oy+y)*p.W+ox+x),b,g,r))
    if len(points)<80 and len(light)>=80:
        _,b,g,r=light[len(light)//2]
        scene=step.map_view or step.bg
        if sum(abs(scene[n]-b)+abs(scene[n+1]-g)+abs(scene[n+2]-r)<=30
               for n in range(0,len(scene),3))>=.10*(len(scene)//3):
            points.extend(light)
    return points


def cost(frame,points,dx,dy):
    delta=4*(dy*p.W+dx)
    total=0
    for i,b,g,r in points:
        j=i+delta
        total+=min(75,abs(frame[j]-b)+abs(frame[j+1]-g)+abs(frame[j+2]-r))
    return total/max(1,len(points))


def landmarks(step):
    """Use the original scene lattice for older recordings. Skip the avatar and HUD."""
    if step.map_view:
        data,cols,rows,width,height,ox,oy=step.map_view,p.MAP_COLS,p.MAP_ROWS,240,100,40,30
    else:
        data,cols,rows,width,height,ox,oy=step.bg,18,10,p.W,p.H,0,0
    features=[]
    for i in range(cols*rows):
        x=ox+(i%cols*2+1)*width//(2*cols)
        y=oy+(i//cols*2+1)*height//(2*rows)
        b,g,r=data[3*i:3*i+3]
        if (abs(x-160)<18 and y>=78 or g-max(b,r)>20 or
                max(b,g,r)<10 or max(b,g,r)>195):
            continue
        features.append((4*(y*p.W+x),b,g,r))
    return features


def spread(points,count):
    # These margins keep every sampled point inside the frame for the
    # entire search, including 120% zoom and the two-pixel refinement.
    valid=[pt for pt in points if 48<=pt[0]//4%p.W<=271 and 36<=pt[0]//4//p.W<=135]
    return [valid[i*len(valid)//count] for i in range(count)] if len(valid)>count else valid


def scaled(points,z,origin=(p.W//2,p.H//2)):
    ox,oy=origin
    out=[]
    for i,b,g,r in points:
        x=ox+round((i//4%p.W-ox)*z)
        y=oy+round((i//4//p.W-oy)*z)
        out.append((4*(y*p.W+x),b,g,r))
    return out


def registration(frame,points,anchor):
    """Compare zoom and pan together. Rank alternatives by where the click would land."""
    ax,ay=anchor
    candidates=[]
    for percent in range(80,121,5):
        zoom=percent/100
        view=scaled(points,zoom)
        sx,sy=round((ax-p.W//2)*(zoom-1)),round((ay-p.H//2)*(zoom-1))
        coarse=sorted((cost(frame,view,x,y),x,y)
                      for x in range(-24,25,4) for y in range(-20,21,4))
        # With sparse data prefer the recorded zoom over a marginal improvement.
        penalty=abs(zoom-1)*10
        peaks=[]
        for error,x,y in coarse:
            candidates.append((error+penalty,zoom,x+sx,y+sy))
            if len(peaks)<2 and all(hypot(x-a,y-b)>6 for a,b in peaks):
                peaks.append((x,y))
        for a,b in peaks:
            for x in range(a-2,a+3):
                for y in range(b-2,b+3):
                    error=cost(frame,view,x,y)
                    candidates.append((error+penalty,zoom,x+sx,y+sy))
    error,zoom,dx,dy=min(candidates)
    alternative=min(e for e,z,x,y in candidates if hypot(x-dx,y-dy)>=8)
    baseline=min(e for e,z,x,y in candidates if z==1)
    return error,zoom,dx,dy,alternative-error,baseline-error


class View:
    """Approximate a small change in viewing angle on the plane of the ground."""
    def __init__(self,zoom,angle,dx=0,dy=0):
        self.zoom,self.angle=zoom,angle
        self.dx,self.dy=dx,dy
        self.c,self.s=zoom*cos(radians(angle)),zoom*sin(radians(angle))

    def offset(self,point):
        x,y=point[0]-p.W//2,point[1]-p.H//2
        return (round((self.c-1)*x-self.s*y)+self.dx,
                round(self.s*x+(self.c-1)*y)+self.dy)

    def rotate(self,points,origin=(p.W//2,p.H//2)):
        ox,oy=origin
        result=[]
        for i,b,g,r in points:
            x,y=i//4%p.W-ox,i//4//p.W-oy
            u=ox+round(self.c*x-self.s*y)
            v=oy+round(self.s*x+self.c*y)
            # Keep complete rows inside the capture, even at the search limits.
            if 28<=u<p.W-28 and 23<=v<p.H-23:
                result.append((4*(v*p.W+u),b,g,r))
        return result


def common_ground(steps):
    """Keep landmarks present in multiple waves. Ignore transient characters and effects."""
    points=[]
    for i,b,g,r in landmarks(steps[0]):
        x,y=i//4%p.W,i//4//p.W
        n=3*((y-30)//5*p.MAP_COLS+(x-40)//5)
        votes=sum(abs(b-s.map_view[n])+abs(g-s.map_view[n+1])+abs(r-s.map_view[n+2])<=24
                  for s in steps)
        if votes*4>=3*len(steps):
            points.append((i,b,g,r))
    return spread(points,72)


def field_agreement(frame,guides):
    """Fraction of recurring background samples close to their recorded color."""
    if len(guides)<40:
        return None
    return sum(abs(frame[i]-b)+abs(frame[i+1]-g)+abs(frame[i+2]-r)<=36
               for i,b,g,r in guides)/len(guides)


def estimate_view(frame,points,anchor,check):
    """Use a sparse search, then rank the leading poses on independent, denser samples."""
    sample=spread(points,130)
    trials=[]
    for angle in (0,-4,4,-8,8):
        for percent in range(80,121,5):
            if check:
                check()
            view=View(percent/100,angle)
            projected=view.rotate(sample)
            if len(projected)<.9*len(sample):
                continue
            coarse=sorted((cost(frame,projected,x,y),x,y)
                          for x in range(-24,25,4) for y in range(-20,21,4))
            peaks=[]
            for _,x,y in coarse:
                if all(hypot(x-a,y-b)>6 for a,b in peaks):
                    peaks.append((x,y))
                    if len(peaks)==2:
                        break
            penalty=abs(view.zoom-1)*10+abs(angle)*.1
            for a,b in peaks:
                e,x,y=min((cost(frame,projected,u,v),u,v)
                          for u in range(a-2,a+3) for v in range(b-2,b+3))
                trials.append((e+penalty,angle,percent,x,y,penalty))
    ranked=[]
    for _,angle,percent,x,y,penalty in sorted(trials)[:16]:
        if check:
            check()
        view=View(percent/100,angle)
        projected=view.rotate(points)
        if len(projected)<.9*len(points):
            continue
        error,view.dx,view.dy=min((cost(frame,projected,u,v),u,v)
                                  for u in range(x-1,x+2) for v in range(y-1,y+2))
        ranked.append((error+penalty,view))
    if not ranked:
        return None
    best=min(e for e,_ in ranked)
    if best>24:
        return None
    # Nearly tied estimates can straddle the correct point. Pick an actual
    # supported pose that agrees with all of them, never average across locations.
    close=[(e,v,v.offset(anchor)) for e,v in ranked if e<best+1.2]
    for error,view,(dx,dy) in sorted(close,key=lambda item:item[0]):
        if (error<=24 and abs(view.dx)<=24 and abs(view.dy)<=20 and
                all(hypot(u-dx,v-dy)<8 for _,_,(u,v) in close)):
            return view
    return None


def surroundings(frame,key):
    """Keep live references outside the preview so motion after aiming cancels a press."""
    points=[]
    for y in range(40,132,8):
        for x in range(48,272,8):
            if (abs(x-key[0])<24 and abs(y-key[1])<20) or (abs(x-160)<20 and y>=78):
                continue
            i=(y*p.W+x)*4
            b,g,r=frame[i:i+3]
            if 12<max(b,g,r)<155 and not green(frame,i):
                points.append((i,b,g,r))
    return points


class CameraReference:
    """Track a confirmed view across waves using separated high-contrast patches."""
    offsets=(0,-8,8,-8*p.W,8*p.W)

    def __init__(self,frame,key,view,background):
        self.view=view
        self.background=background
        self.edges=[]
        # Ignore the HUD, avatar, and the previous placement itself. A few
        # bright moving enemies can dominate the mean colour of an entire map.
        for y in range(40,132,4):
            for x in range(30,290,4):
                if (abs(x-key[0])<24 and abs(y-key[1])<20) or (abs(x-160)<20 and y>=78):
                    continue
                i=4*(y*p.W+x)
                b,g,r=frame[i:i+3]
                if any(abs(frame[i+d]-b)+abs(frame[i+d+1]-g)+abs(frame[i+d+2]-r)>=60
                       for d in self.offsets[1:]):
                    patch=tuple((i+d,*frame[i+d:i+d+3]) for d in self.offsets)
                    self.edges.append(((x//32,y//24),patch))

    def stationary(self,frame):
        if len(self.edges)<100:
            return len(self.background)>=60 and cost(frame,self.background,0,0)<10
        # Match at exactly the old coordinates. Flat areas and a single
        # stationary object cannot authorize reusing the previous transform.
        matches=0
        cells={}
        for cell,patch in self.edges:
            if all(abs(frame[i]-b)+abs(frame[i+1]-g)+abs(frame[i+2]-r)<=24
                   for i,b,g,r in patch):
                matches+=1
                cells[cell]=cells.get(cell,0)+1
        if matches<max(60,.32*len(self.edges)):
            return False
        supported=[cell for cell,n in cells.items() if n>=3]
        if len(supported)<8:
            return False
        xs,ys=zip(*supported)
        return max(xs)-min(xs)>=4 and max(ys)-min(ys)>=2


def resolve_floor(frame,steps,near,check):
    # Recheck on pixels withheld from the coarse camera search. Each screen
    # location gets one vote even when several recorded patches overlap.
    if len(steps)<3 or blocked_preview(frame):
        return None
    samples=[terrain(step) for step in steps]
    used={pt[0] for pts in samples for pt in spread(pts,112)}
    patches=[]
    used.update(pt[0] for pt in common_ground(steps))
    for step,pts in sorted(zip(steps,samples),key=lambda row:len(row[1])):
        patch=list({pt[0]:pt for pt in pts if pt[0] not in used}.values())
        if len(patch)>=32:
            patches.append((step.anchor,patch))
            used.update(pt[0] for pt in patch)
    if len(patches)<3 or max(hypot(x-u,y-v) for (x,y),_ in patches
                             for (u,v),_ in patches)<40:
        return None
    scores=[]
    for err,view,offset in near:
        if check:
            check()
        errors=[]
        for anchor,pts in patches:
            dx,dy=view.offset(anchor)
            projected=view.rotate(pts,anchor)
            if len(projected)<.9*len(pts) or any(
                    not (0<=i//4%p.W+dx<p.W and 0<=i//4//p.W+dy<p.H)
                    for i,*_ in projected):
                return None
            errors.append(cost(frame,projected,dx,dy))
        scores.append((err,view,offset,errors))
    best=min(scores,key=lambda row:row[0])
    errors=best[3]
    if sum(e<=16 for e in errors)<max(3,len(errors)*.66):
        return None
    for _,_,offset,other in scores:
        if hypot(offset[0]-best[2][0],offset[1]-best[2][1])<=3:
            continue
        gains=[b-a for a,b in zip(errors,other)]
        if sum(g>1 for g in gains)<3 or min(gains)<-3 or sum(gains)<len(gains):
            return None
    return best[1]


def tinted_view(frame,steps,points,anchor,mapped,check):
    """Check a small tracked pose when the range overlay tints the floor."""
    view=View(*mapped)
    if abs(view.dx)>24 or abs(view.dy)>20 or abs(view.angle)>8.5:
        return None
    samples=view.rotate(points)
    if len(samples)<max(100,.9*len(points)):
        return None
    delta=4*(view.dy*p.W+view.dx)
    shifts=sorted(frame[i+delta+1]-g for i,b,g,r in samples)
    bias=shifts[len(shifts)//2]
    if not 6<=bias<=20 or shifts[len(shifts)//4]<4:
        return None
    corrected=[(i,b,min(255,g+bias),r) for i,b,g,r in samples]
    error=cost(frame,corrected,view.dx,view.dy)
    if error>20 or error+4>cost(frame,samples,view.dx,view.dy):
        return None
    # Require independent recorded frames to agree at the target and
    # across the field. No colour correction is applied to click checks.
    seen=set()
    for step in steps:
        if check:
            check()
        if not step.tracks or step.tracks in seen:
            continue
        pose=tracking.project(step.tracks,frame,anchor,check)
        if pose is None:
            continue
        other=View(*pose)
        for point in (anchor,(70,75),(250,75)):
            x,y=view.offset(point)
            u,v=other.offset(point)
            if hypot(x-u,y-v)>3:
                return None
        seen.add(step.tracks)
    return view if len(seen)>=3 else None


def wider_fit(frame,steps,points,anchor,check):
    """Use independent corner correspondences to validate a larger translation."""
    live=tracking.points(frame,check)
    pairs=set()
    for step in steps:
        if check:
            check()
        if step.tracks:
            pairs.update(tracking.pairs(tracking.decode(step.tracks),live))
    if len(pairs)<6:
        return None
    # Keep every projected sample in bounds, including the final refinement.
    sample=spread(points,82)
    candidates=[]
    for angle in (0,-3,3,-6,6,-9,9,-12,12):
        for percent in range(80,121,5):
            if check:
                check()
            v=View(percent/100,angle)
            valid=[pt for pt in v.rotate(sample) if 49<=pt[0]//4%p.W<271]
            if len(valid)<60:
                continue
            coarse=sorted((cost(frame,valid,x,y),x,y)
                          for x in range(-44,45,4) for y in range(-20,21,4))
            peaks=[]
            for _,x,y in coarse:
                if all(hypot(x-u,y-vv)>7 for u,vv in peaks):
                    peaks.append((x,y))
                if len(peaks)==2:
                    break
            for x,y in peaks:
                e,u,r=min((cost(frame,valid,a,b),a,b)
                          for a in range(x-2,x+3) for b in range(y-2,y+3))
                candidates.append((e,percent,angle,u,r))
    ranked=[]
    for _,percent,angle,x,y in sorted(candidates)[:32]:
        if check:
            check()
        v=View(percent/100,angle,x,y)
        projected=[pt for pt in v.rotate(points) if 25<=pt[0]//4%p.W+x<295]
        if len(projected)<.85*len(points):
            continue
        err=cost(frame,projected,x,y)
        if err>20:
            continue
        matched=set()
        for a,b in pairs:
            dx,dy=v.offset((a.real,a.imag))
            if abs(a+complex(dx,dy)-b)<=6:
                matched.add(b)
        if len(matched)<5 or max(b.real for b in matched)-min(b.real for b in matched)<60:
            continue
        ranked.append((err,v,v.offset(anchor)))
    if ranked:
        best=min(e for e,_,_ in ranked)
        near=[row for row in ranked if row[0]<=best+1.5]
        # A supported point must agree with every close alternative.
        # Never interpolate a click between incompatible hypotheses.
        def radius(row):
            x,y=row[2]
            return max(hypot(x-u,y-v) for _,_,(u,v) in near)
        chosen=min(near,key=lambda row:(radius(row),row[0]))
        if radius(chosen)<7:
            return chosen[1]
        return resolve_floor(frame,steps,near,check)
    return None



def ground_atlas(steps,anchor):
    """Recurring low terrain neighborhoods; skip HUD, avatar and transient tints."""
    cols,rows=p.MAP_COLS,p.MAP_ROWS
    frames=[s.map_view for s in steps if s.map_view]
    if len(frames)<3:
        return None
    ax,ay=anchor
    build=[]; held=[]
    for row in range(1,rows-1):
        for col in range(1,cols-1):
            x,y=42+5*col,32+5*row
            if (not 54<=x<=266 or not max(57,ay-22)<=y<=min(119,ay+47)
                    or abs(x-ax)>108 or hypot(x-ax,y-ay)<15 or abs(x-160)<21 and y>=78):
                continue
            n=3*(row*cols+col)
            neighbors=[n-3,n+3,n-3*cols,n+3*cols]
            sample=[]
            for off in [n]+neighbors:
                colors=[f[off:off+3] for f in frames]
                ref=tuple(sorted(c[k] for c in colors)[len(colors)//2] for k in range(3))
                same=sum(sum(abs(a-b) for a,b in zip(color,ref))<=24 for color in colors)
                if same*3<2*len(frames) or not 21<=max(ref)<=184 or ref[1]-max(ref[0],ref[2])>30:
                    sample=[]
                    break
                sample.append(ref)
            if not sample or max(sum(abs(a-b) for a,b in zip(sample[0],z)) for z in sample[1:])<48:
                continue
            cell=x//20,y//15
            point=(4*(y*p.W+x),*sample[0])
            group=held if (cell[0]+2*cell[1])%3==0 else build
            group.append(point)
    def distributed(points):
        xs=[q[0]//4%p.W for q in points]; ys=[q[0]//4//p.W for q in points]
        if len(points)<20 or len({(x//20,y//15) for x,y in zip(xs,ys)})<6:
            return False
        return min(xs)<=ax-16 and max(xs)>=ax+16 and min(ys)<=ay-8 and max(ys)>=ay+10
    if not distributed(build) or not distributed(held):
        return None
    return tuple(build),tuple(held)


def atlas_shift(frame,atlas,anchor,check=None,diagnostics=None):
    """Only interpolate a modest translation; reject ties before testing holdouts."""
    fit,held=atlas
    fit=fit[::max(1,len(fit)//120)]
    def error(dx,dy,points):
        return cost(frame,points,dx,dy)
    coarse=[]
    for dx in range(-38,39,2):
        if check:
            check()
        for dy in range(-20,21,2):
            coarse.append((error(dx,dy,fit),dx,dy))
    checked={}
    for _,x,y in sorted(coarse)[:14]:
        for dx in range(x-1,x+2):
            for dy in range(y-1,y+2):
                if (dx,dy) not in checked:
                    checked[dx,dy]=error(dx,dy,fit)
    best,x,y=min((e,a,b) for (a,b),e in checked.items())
    alternate=min((e for e,a,b in coarse if hypot(a-x,b-y)>=5),default=100.)
    if diagnostics is not None:
        diagnostics.update(score=round(best),margin=round(alternate-best))
    if best>20 or alternate-best<4 or abs(x)>36 or abs(y)>18:
        if diagnostics is not None:
            diagnostics['reason']='ориентиры не совпали' if best>20 else 'неоднозначный сдвиг карты'
        return None
    ax,ay=anchor
    if not 35<=ax+x<285 or not 26<=ay+y<142:
        return None
    # Holdout neighborhoods, not used to fit or rank the translation.
    held_cells={}
    for point in held:
        a,b=point[0]//4%p.W,point[0]//4//p.W
        diff=error(x,y,[point])
        cell=(a//20,b//15)
        held_cells.setdefault(cell,[]).append(diff)
    independent={cell:values for cell,values in held_cells.items() if len(values)>=2}
    stable=[cell for cell,values in independent.items()
            if sum(d<=29 for d in values)*3>=2*len(values)]
    if (len(stable)<max(6,.65*len(independent))
            or len({(a*20+10<ax,b*15+7<ay) for a,b in stable})<3
            or error(x,y,held)>25):
        if diagnostics is not None:
            diagnostics['reason']='независимые участки пола не подтвердили сдвиг'
        return None
    return x,y


def same_layout(first,other):
    """Match signed edges at identical map cells across lighting changes."""
    def edges(data):
        levels=[sum(data[k:k+3]) for k in range(0,len(data),3)]
        cols=p.MAP_COLS
        return {(i,j):levels[i]-levels[i+j] for i in range(len(levels)-cols)
                if i%cols<cols-1 for j in (1,cols) if abs(levels[i]-levels[i+j])>=80}
    a,b=edges(first.map_view),edges(other.map_view)
    shared=[i for (i,j),v in a.items() if v*b.get((i,j),0)>0]
    cells={(i%p.MAP_COLS//8,i//p.MAP_COLS//5) for i in shared}
    return len(shared)>=max(65,.65*len(a)) and len(cells)>=8


class Map:
    def __init__(self,profile,*,fixed_view=False):
        self.fixed_view=fixed_view
        self.calibration=getattr(profile,'calibration',None) if not fixed_view else None
        self.auto_calibration=bool(self.calibration is not None and getattr(profile,'auto_calibration',False))
        self.profile=profile
        self.masks=placements(profile)
        self.samples={i:terrain(profile.steps[i]) for i in self.masks}
        self.views={i:spread(landmarks(profile.steps[i]),112) for i in self.masks}
        self.placed={}
        self.units={}
        self.offsets={}
        self.zooms={}
        self.corrections={}
        self.parking={}
        self.parking_spots={}
        self.clear_overlay=False
        self.revealed_cards={}
        self.probes={}
        self.unlimited=False
        self.retry_turns=False
        self.search_round={}
        self.reset_camera()
        self.monitor=None
        self.turn_candidate=False
        self.upgrades={}
        self.upgrade_factory=None
        self.groups={}
        self.confirmed={}
        self.reason=''
        self.recovered={}
        self.atlases={}
        if self.masks and not fixed_view:
            first=min(self.masks)
            if len(self.samples[first])<80:
                self.recover_landmarks(first)

    def reset_camera(self):
        self.turns_left=0
        self.last_drift=None
        self.wall_probe=False
        self.scan_used=False
        self.scan_wait=0
        self.pan_rate=None
        self.wall_depth=0
        self.camera_motion=None
        self.camera_retried=False
        self.mouse_turn=False
        self.wall_direction=0
        self.turn_candidate=False
        self.clear_overlay=False

    def recover_landmarks(self,index):
        # A dim first wave can leave too few neutral pixels near the cursor.
        # Use later frames only if multiple recordings agree on the same pose.
        source=self.profile.steps[index]
        if not source.map_view or not source.tracks:
            return
        for other in sorted(self.masks)[:7]:
            if other==index or len(self.samples[other])<80:
                continue
            group,common=self.shared(other)
            if not common or len(group)<3:
                continue
            refs=[self.profile.steps[j] for j in group]
            if sum(same_layout(source,s) for s in refs)<max(3,.66*len(refs)):
                continue
            home=self.profile.steps[other]
            ax,ay=source.anchor
            local=[]
            for i,b,g,r in landmarks(home):
                x,y=i//4%p.W,i//4//p.W
                if abs(x-ax)>54 or abs(y-ay)>38 or hypot(x-ax,y-ay)<15:
                    continue
                n=3*((y-30)//5*p.MAP_COLS+(x-40)//5)
                votes=sum(abs(b-s.map_view[n])+abs(g-s.map_view[n+1])+abs(r-s.map_view[n+2])<=24
                          for s in refs)
                if votes*3>=2*len(refs):
                    local.append((i,b,g,r))
            if len(local)<80:
                continue
            replacement=copy(source)
            replacement.map_view=home.map_view
            replacement.tracks=home.tracks
            replacement.alternate_bg=home.bg
            self.recovered[index]=replacement
            self.samples[index]=local
            self.groups[index]=(group,common)
            return


    def field_action(self,index):
        if index in self.masks or index+1 in self.masks:
            return False
        s=self.profile.steps[index]
        x,y=s.anchor
        return (s.button=='left' and s.pos==s.watch and 28<=x<p.W-28
                and 22<=y<144 and p.fixed_control(s,False) is None)

    def skip_plan(self,index):
        """Resume only at a recorded switch to a different unit slot."""
        if (self.fixed_view or not self.placed or index not in self.parking
                or index not in self.masks or index+2 not in self.masks):
            return set()
        steps=self.profile.steps
        card=steps[index+1]
        control=p.fixed_control(card,True)
        if not control or abs(card.anchor[0]-steps[index-1].anchor[0])<12:
            return set()
        # Resolve dependencies against the recording, including missing units.
        plan=copy(self)
        plan.placed={j:steps[j].anchor for j in self.masks}
        return {index}|{j for j in range(index+1,len(steps))
                        if (link:=plan.attachment(j)) and link[0]==index}

    def attachment(self,index):
        """Associate a selection and its adjacent popup with a confirmed unit.

        A popup stays at its screen-space offset from the selected unit.
        No association crosses a card, a HUD action or a placement.
        """
        if getattr(self.profile.steps[index],'side',None):
            while index>0 and getattr(self.profile.steps[index],'side',None):
                index-=1
        if not self.placed or not self.field_action(index):
            return None
        def nearest(i):
            x,y=self.profile.steps[i].anchor
            ranked=sorted((hypot(x-ax,y-ay),j) for j,(ax,ay) in self.placed.items()
                          if j<i and abs(x-ax)<=7 and y<=ay+2)
            if not ranked or ranked[0][0]>9:
                return None
            if len(ranked)>1 and ranked[1][0]-ranked[0][0]<3:
                return False
            return ranked[0][1]
        direct=nearest(index)
        if direct is not None:
            return None if direct is False else (direct,index)
        x,y=self.profile.steps[index].anchor
        for i in range(index-1,-1,-1):
            if not self.field_action(i):
                break
            sx,sy=self.profile.steps[i].anchor
            if hypot(sx-x,sy-y)<=3:
                continue  # repeated action on the same local control
            unit=nearest(i)
            if (unit is not None and unit is not False and 4<=sy-y<=22
                    and abs(sx-x)<=18 and hypot(sx-x,sy-y)<=24):
                return unit,i
            break
        return None

    def follow(self,index):
        """Move selections and their local controls, never the fixed HUD."""
        step=self.profile.steps[index]
        if getattr(step,'side',None):
            return step
        if self.masks and index not in self.masks:
            control=p.fixed_control(step,index+1 in self.masks)
            if control:
                result=copy(step)
                result.effect=control
                return result
        if self.fixed_view:
            return step
        linked=self.attachment(index)
        if linked is None:
            return step
        j,selection=linked
        x,y=self.profile.steps[selection].anchor
        ax,ay=self.placed[j]
        dx,dy=self.offsets[j]
        z=self.zooms[j]-1
        delta=dx+round(z*(x-ax)),dy+round(z*(y-ay))
        cx,cy=self.corrections.get(selection,(0,0))
        delta=delta[0]+cx,delta[1]+cy
        moved=shifted(step,delta,self.profile.size)
        moved.linked=True
        if selection!=index:
            moved.object_kind='menu'
            # Learn the upgrade action from this recording, including a
            # neighbouring purchase when the tiny price text was missed.
            if (self.upgrade_factory and step.button=='left' and step.pos==step.watch and
                    (step.upgrade_button or 3<=x-step.anchor[0]<=16)):
                key=selection,None if step.upgrade_button else step.anchor
                if key not in self.upgrades:
                    for k in range(index,min(index+4,len(self.profile.steps))):
                        other=self.profile.steps[k]
                        if (other.anchor!=step.anchor or other.button!='left'
                                or self.attachment(k)!=linked):
                            break
                        if other.upgrade_button or (other.button_view and any(
                                green(other.button_view,3*(16*r+c))
                                for r in range(4,6) for c in range(6,10))):
                            self.upgrades[key]=self.upgrade_factory(moved.pos)
                            break
                moved.upgrade=self.upgrades.get(key)
                if moved.upgrade and moved.upgrade.sample:
                    moved.pos=moved.watch=moved.upgrade.pos
                    moved.anchor=moved.key=p.point(moved.pos,self.profile.size)
            moved.alternatives=tuple(self.profile.steps[k].button_view for k in (index-1,index+1)
                                     if 0<=k<len(self.profile.steps) and k!=selection and
                                     self.attachment(k)==linked and self.profile.steps[k].button_view
                                     and self.profile.steps[k].anchor==step.anchor)
        elif index+1<len(self.profile.steps) and self.attachment(index+1)==linked:
            moved.object_kind='unit'
            if j in self.units and index==j+1:
                moved.live_unit=self.units[j]
                moved.live_anchor=moved.anchor
        if not (16<=moved.anchor[0]<p.W-16 and 16<=moved.anchor[1]<144):
            raise RuntimeError('Цель рядом с юнитом вышла за пределы карты. Клик отменён.')
        return moved

    def reacquire(self,index,frame,threshold,check):
        """Only search near an identified unit or its associated popup."""
        step=self.follow(index)
        if step.upgrade and step.upgrade.sample:
            return None
        return self.find_object(step,frame,threshold,self.profile.size,check)

    @staticmethod
    def find_object(step,frame,threshold,size,check):
        if getattr(step,'side',None) or not step.object_kind or step.context(frame)<max(.66,step.scene_min):
            return None
        x,y=step.anchor
        ranked=[]
        for dy in range(-4,5):
            check()
            for dx in range(-4,5):
                at=x+dx,y+dy
                if 16<=at[0]<p.W-16 and 16<=at[1]<144:
                    ranked.append((step.object_score(frame,at),dx,dy))
        if not ranked:
            return None
        score,u,v=max(ranked)
        if score<max(.82,threshold) or any(
                s>=score-.08 and hypot(dx-u,dy-v)>=2 for s,dx,dy in ranked):
            return None
        found=shifted(step,(u,v),size)
        if found.object_visible(frame,threshold):
            return found

    def remember_unit(self,index,found):
        if found.object_kind=='unit':
            base=self.follow(index)
            self.corrections[index]=(found.anchor[0]-base.anchor[0],found.anchor[1]-base.anchor[1])

    def remember(self,index,step):
        self.placed[index]=self.profile.steps[index].anchor
        if not self.fixed_view and getattr(step.effect,'unit',None):
            self.units[index]=step.effect.unit
        self.offsets[index]=step.effect.shift
        self.zooms[index]=step.effect.zoom
        if step.effect.reference is not None:
            group,_=self.groups[index]
            # Keep the original reference while it remains valid. Do not
            # accumulate drift by learning new landmarks from moving units.
            ref=step.effect.reference
            if not hasattr(ref,'field') and isinstance(ref,CameraReference):
                ref.field=bytes(step.effect.field)
                ref.origin=step.anchor
            self.confirmed[group]=ref

    def shared(self,index):
        """Only pool samples if nearby steps actually show the same camera pose."""
        if index in self.groups:
            return self.groups[index]
        home=self.profile.steps[index]
        nearby=sorted(self.masks,key=lambda j:abs(j-index))[:7]
        group=[]
        if home.map_view:
            for j in nearby:
                data=self.profile.steps[j].map_view
                if data and len(self.samples[j])>=80:
                    same=sum(sum(abs(a-b) for a,b in zip(home.map_view[n:n+3],data[n:n+3]))<=24
                             for n in range(0,len(data),3))
                    if same>=.55*p.MAP_COLS*p.MAP_ROWS:
                        group.append(j)
        group=tuple(sorted(group))
        points=[]
        if index in group and len(group)>=2:
            guides=common_ground([self.profile.steps[j] for j in group])
            if len(guides)>=40:
                points=guides+sum([spread(self.samples[j],112) for j in group],[])
        self.groups[index]=(group,points)
        return group,points

    def locate(self,index,frame):
        """Bounded coarse-to-fine registration across nearby recorded placements."""
        home=self.profile.steps[index]
        order=sorted(self.samples,key=lambda i:abs(i-index))
        group=[]
        for i in order:
            step=self.profile.steps[i]
            pts=self.samples[i]
            if len(pts)>=80 and p.dist2(home.bg,step.bg)<35**2:
                group.append(pts[::max(1,len(pts)//32)][:32])
                if len(group)==7:
                    break
        if not group or len(self.samples[index])<80:
            return None
        # The local area counts twice. Other views disambiguate a plain floor.
        points=sum(group,[])+group[0]
        def score(x,y):
            return cost(frame,points,x,y),x,y
        coarse=sorted(score(x,y) for x in range(-24,25,2) for y in range(-20,21,2))
        _,x,y=coarse[0]
        error,x,y=min(score(x+i,y+j) for i in (-1,0,1) for j in (-1,0,1))
        other=next(c for c,u,v in coarse if hypot(x-u,y-v)>=8)
        supports=sum(cost(frame,pts,x,y)<25 for pts in group)
        if (error>25 or other-error<2 or supports*2<len(group) or
                abs(x)>=24 or abs(y)>=20):
            return None
        # Refine locally for perspective, keeping neighboring towers together.
        points=self.samples[index]
        _,x,y=min((cost(frame,points,x+i,y+j)+.45*hypot(i,j),x+i,y+j)
                  for i in range(-3,4) for j in range(-4,5))
        if cost(frame,points,x,y)>27:
            return None
        return x,y

    def fit(self,index,frame,check=None):
        source=self.recovered.get(index,self.profile.steps[index])
        local=self.samples[index]
        if len(local)<80:
            self.reason='мало ориентиров у точки'
            return None
        group,common=self.shared(index)
        view=None
        mapped=None
        previous=self.confirmed.get(group)
        if previous and previous.stationary(frame):
            view=previous.view
        if view is None and source.tracks and source.map_view:
            mapped=tracking.project(source.tracks,frame,source.anchor,check)
            if mapped:
                # The older, denser fit handles small changes. For larger
                # displacements, verify the independently matched field first.
                z,angle,sx,sy=mapped
                if abs(angle)>(8.5 if common else 1.5) or abs(sx)>24 or abs(sy)>20:
                    view=View(z,angle,sx,sy)
                    if not self.supported(source,frame,view):
                        self.turn_candidate=bool(common)
                        self.reason='не совпали ориентиры поля'
                        return None
                    dx,dy=view.offset(source.anchor)
                    return self.refine(source,local,frame,z,dx,dy,view)
        if common:
            if view is None:
                view=estimate_view(frame,common,source.anchor,check)
            if view is None and source.tracks and len(group)>=3:
                steps=[self.profile.steps[j] for j in group]
                if mapped:
                    view=tinted_view(frame,steps,common,source.anchor,mapped,check)
                if view is None:
                    view=wider_fit(frame,steps,common,source.anchor,check)
            if view is None:
                self.turn_candidate=True
                self.reason='неоднозначный ракурс карты'
                return None
            dx,dy=view.offset(source.anchor)
            z=view.zoom
        else:
            # Some old recordings lack a map grid for a narrow preview.
            # Only borrow a confirmed transform from the same scene when
            # the live edges are stationary and the local ground also fits.
            if not source.map_view:
                for indices,previous in reversed(self.confirmed.items()):
                    if (len(previous.edges)>=100 and
                            sum(p.dist2(source.bg,self.profile.steps[j].bg)<28**2 for j in indices)>=2
                            and previous.stationary(frame)):
                        dx,dy=previous.view.offset(source.anchor)
                        return self.refine(source,local,frame,previous.view.zoom,dx,dy,previous.view)
            return self.fit_single(index,frame)
        return self.refine(source,local,frame,z,dx,dy,view)

    @staticmethod
    def supported(source,frame,view):
        # A consensus of corners alone cannot authorize an action. Cross-check
        # the colour grid away from the destination and the player's avatar.
        pixels=[]
        for i in range(p.MAP_ROWS*p.MAP_COLS):
            x,y=42+5*(i%p.MAP_COLS),32+5*(i//p.MAP_COLS)
            if (abs(x-160)<20 and y>=78) or hypot(x-source.anchor[0],y-source.anchor[1])<20:
                continue
            dx,dy=view.offset((x,y))
            u,v=x+dx,y+dy
            if 30<=u<290 and 28<=v<137 and not (abs(u-160)<20 and v>=78):
                pixels.append((4*(v*p.W+u),*source.map_view[3*i:3*i+3]))
        return len(pixels)>=200 and cost(frame,pixels,0,0)<=22

    def fit_single(self,index,frame):
        source=self.profile.steps[index]
        local=self.samples[index]
        guides=self.views[index]
        # Keep the original, finely sampled translation for unchanged zoom.
        plain=self.locate(index,frame)
        others=[self.samples[i] for i in sorted(self.samples,key=lambda i:abs(i-index))
                if i!=index and len(self.samples[i])>=80
                and p.dist2(source.bg,self.profile.steps[i].bg)<35**2][:6]
        if len(guides)<20 and not others:
            return (plain,1.,local,None) if plain else None
        points=spread(local,48)+guides
        for pts in others:
            points+=spread(pts,64//len(others))
        error,z,dx,dy,margin,gain=registration(frame,points,source.anchor)
        if plain and not source.map_view and gain<1.5:
            return plain,1.,local,None
        if error>25 or margin<1.2:
            self.reason='ориентиры не совпали' if error>25 else 'несколько похожих точек'
            return None
        return self.refine(source,local,frame,z,dx,dy,None)

    def refine(self,source,local,frame,z,dx,dy,view):
        ax,ay=source.anchor
        if not (35<=ax+dx<285 and 26<=ay+dy<142):
            self.reason='точка выходит за границы карты'
            return None
        zoomed=view.rotate(local,source.anchor) if view else scaled(local,z,source.anchor)
        if len(zoomed)<80:
            self.reason='слишком мало видимых ориентиров'
            return None
        # Allow a small local correction for perspective. Never search for
        # a free spot during alignment. Only a verified red preview allows that.
        _,dx,dy=min((cost(frame,zoomed,dx+x,dy+y)+.6*hypot(x,y),dx+x,dy+y)
                    for x in range(-2,3) for y in range(-2,3))
        if cost(frame,zoomed,dx,dy)>25:
            self.reason='фон у точки изменился'
            return None
        return (dx,dy),z,zoomed,view

    def nearby(self,index,step):
        # Keep the camera transform separate from this unit's local offset.
        # All probes start from the original point, never from the last probe.
        e=step.effect
        if (getattr(e,'calibration_card',None) is not None or getattr(e,'reveal_card',None) is not None) and (
                not self.unlimited or self.calibration is not None):
            return None
        source=self.recovered.get(index,self.profile.steps[index])
        sx,sy=e.ground_shift
        x,y=source.anchor[0]+sx,source.anchor[1]+sy
        occupied=[(ax+self.offsets[j][0],ay+self.offsets[j][1])
                  for j,(ax,ay) in self.placed.items()]
        def clearance(pt):
            return min((hypot(pt[0]-u,pt[1]-v) for u,v in occupied),default=100)
        tried=self.probes.setdefault(index,set())
        if self.fixed_view or (not self.unlimited and len(tried)>=16):
            return None
        for radius in ((2,4,6,8,10,12) if self.unlimited else (2,4,6)):
            if radius<6 and len(tried)>=radius*3:
                continue
            diag=round(radius*.7)
            ring=[(radius,0),(-radius,0),(0,radius),(0,-radius),
                  (diag,diag),(-diag,diag),(diag,-diag),(-diag,-diag)]
            choices=[]
            for dx,dy in ring:
                u,v=x+dx,y+dy
                if ((dx,dy) in tried or not (32<=u<288 and 26<=v<140)
                        or clearance((u,v))<max(5,min(9,clearance((x,y)))-1)):
                    continue
                choices.append((dx,dy))
            if choices:
                dx,dy=max(choices,key=lambda d:clearance((x+d[0],y+d[1])))
                tried.add((dx,dy))
                shift=sx+dx,sy+dy
                moved=shifted(source,shift,self.profile.size)
                moved.preview=True
                moved.effect=Preview(source.effect,self.masks[index],moved.anchor,
                                     e.points,shift,e.field,e.zoom,e.view)
                moved.effect.ground_shift=e.ground_shift
                moved.effect.reference=e.reference
                moved.effect.tracked=e.tracked
                moved.effect.current_reference=e.current_reference
                moved.effect.calibration_card=e.calibration_card
                moved.effect.reveal_card=e.reveal_card
                if hasattr(step,'alternate_bg'):
                    moved.alternate_bg=step.alternate_bg
                return moved

    @staticmethod
    def contour_support(source,frame,view):
        """Independent distributed contrast edges from the saved terrain grid."""
        cols,rows=p.MAP_COLS,p.MAP_ROWS
        if not source.map_view or len(source.map_view)!=3*cols*rows:
            return False
        ax,ay=source.anchor
        cells=set()
        around=set()
        count=total=0
        def value(x,y):
            dx,dy=view.offset((x,y))
            x,y=x+dx,y+dy
            if 30<=x<290 and 28<=y<137 and not (abs(x-160)<20 and y>=78):
                return sum(frame[4*(y*p.W+x):4*(y*p.W+x)+3])
            return None
        for row in range(rows-1):
            for col in range(cols-1):
                n=row*cols+col
                x,y=42+5*col,32+5*row
                if hypot(x-ax,y-ay)<19:
                    continue
                a=sum(source.map_view[3*n:3*n+3])
                for stride,dx,dy in ((1,5,0),(cols,0,5)):
                    b=sum(source.map_view[3*(n+stride):3*(n+stride)+3])
                    delta=a-b
                    if abs(delta)<90:
                        continue
                    u,v=value(x,y),value(x+dx,y+dy)
                    if u is None or v is None:
                        continue
                    total+=1
                    if (u-v)*delta>0 and abs(u-v)>=.43*abs(delta):
                        count+=1
                        cells.add((col//5,row//4))
                        if abs(x-ax)<=67 and abs(y-ay)<=45:
                            around.add((x<ax,y<ay))
        return count>=max(26,.68*total) and len(cells)>=9 and len(around)>=3

    def fit_current(self,index,frame,check):
        """Map current landmarks, then use an independent repeated ground atlas."""
        source=self.recovered.get(index,self.profile.steps[index])
        local=self.samples[index]
        if len(local)<80 or not getattr(source,'tracks',None) or not source.map_view or blocked_preview(frame):
            return None
        mapped=tracking.project(source.tracks,frame,source.anchor,check)
        if mapped is not None:
            z,angle,sx,sy=mapped
            view=View(z,angle,sx,sy)
            if self.supported(source,frame,view) and self.contour_support(source,frame,view):
                dx,dy=view.offset(source.anchor)
                result=self.refine(source,local,frame,z,dx,dy,view)
                if result:
                    return result
        group,common=self.shared(index)
        if not common or len(group)<3:
            return None
        if index not in self.atlases:
            self.atlases[index]=ground_atlas([self.profile.steps[j] for j in group],source.anchor)
        atlas=self.atlases[index]
        if atlas is None:
            return None
        diagnostics={}
        shift=atlas_shift(frame,atlas,source.anchor,check,diagnostics)
        if shift is None:
            if 'reason' in diagnostics:
                self.reason='%s (ошибка %d, отрыв %d)' % (diagnostics['reason'],diagnostics['score'],diagnostics['margin'])
            return None
        view=View(1.,0,*shift)
        refined=self.refine(source,local,frame,1.,*shift,view)
        if refined and hypot(refined[0][0]-shift[0],refined[0][1]-shift[1])<=2:
            return refined

    def prepare_calibrated(self,index,frame,check):
        from map_calibration import locate
        source=self.profile.steps[index]
        self.turn_candidate=False
        if self.calibration is False:
            self.reason='калибровка повреждена или от другой записи'
            return None
        card=self.follow(index-1)
        if (not isinstance(card.effect,p.HUD) or card.effect.kind!='card'
                or card.effect.state(frame)!='after'):
            self.reason='выбранная карточка не подтверждена'
            return None
        if blocked_preview(frame):
            self.reason='область установки закрыта'
            return None
        result=locate(self.calibration[1],frame,check)
        if result is None:
            self.reason='новый или неоднозначный калиброванный ракурс'
            return None
        dest,floor,(dx,dy)=result
        sx,sy=dest[0]-source.anchor[0],dest[1]-source.anchor[1]
        # Samples belong to the independently marked view, not the old
        # camera. Rebase so Preview's normal fresh-frame checks read them.
        delta=4*((dy-sy)*p.W+dx-sx)
        points=tuple((i+delta,b,g,r) for i,b,g,r in floor)
        candidate=shifted(source,(sx,sy),self.profile.size)
        if hypot(candidate.anchor[0]-dest[0],candidate.anchor[1]-dest[1])>1:
            return None
        candidate.preview=True
        candidate.alternate_bg=p.scene(frame)
        candidate.effect=Preview(source.effect,self.masks[index],candidate.anchor,points,(sx,sy),frame)
        ref=CameraReference(frame,candidate.anchor,None,candidate.effect.background)
        if len(ref.edges)<100 or not ref.stationary(frame):
            self.reason='недостаточно дальних ориентиров для повторной проверки'
            return None
        candidate.effect.current_reference=ref
        candidate.effect.calibration_card=card.effect
        return candidate

    def field_fit(self,index,frame,check):
        """Use independent regions of the same floor when one spot is obscured."""
        group,common=self.shared(index)
        if not common or len(group)<3 or blocked_preview(frame):
            return None
        if self.placed:
            return None
        steps=self.profile.steps
        proposal=tracking.shared_shift([steps[j].tracks for j in group],frame,check)
        if not proposal:
            return None
        dx,dy,corners=proposal
        # Refine the median displacement against the whole floor. Give
        # every site the same weight, excluding the moving preview.
        patches=[]
        for j in group:
            pts=spread([(i,b,g,r) for i,b,g,r in self.samples[j]
                        if 39<=i//4%p.W<p.W-39 and 24<=i//4//p.W<p.H-24],96)
            if len(pts)>=60:
                patches.append((steps[j].anchor,pts))
        if len(patches)<3:
            return None
        best=None
        for x in range(dx-4,dx+5):
            if check:
                check()
            for y in range(dy-3,dy+4):
                if abs(x)>38 or abs(y)>23:
                    continue
                scores=[cost(frame,pts,x,y) for _,pts in patches]
                score=sum(min(32,v) for v in scores)/len(scores)+.35*hypot(x-dx,y-dy)
                if best is None or score<best[0]:
                    best=score,x,y,scores
        if not best or best[0]>27:
            return None
        _,x,y,scores=best
        # Moving enemies and range overlays can occupy part of each site.
        # Require a matching majority and keep the full patch for the press.
        good=[]
        delta=4*(y*p.W+x)
        for patch,score in zip(patches,scores):
            pts=patch[1]
            hits=sum(abs(frame[i+delta]-b)+abs(frame[i+delta+1]-g)+
                     abs(frame[i+delta+2]-r)<=24 for i,b,g,r in pts)
            if score<=27 and hits*5>=3*len(pts):
                good.append(patch)
        if len(good)<max(3,len(patches)*.6):
            return None
        ax,ay=steps[index].anchor
        if (max(u for (u,v),_ in good)-min(u for (u,v),_ in good)<45
                or min(hypot(u-ax,v-ay) for (u,v),_ in good)>36):
            return None
        view=View(1.,0,x,y)
        view.regions=[pt for _,pts in good for pt in pts]
        view.evidence=(corners,len(good))
        return (x,y),1.,view.regions,view

    def live_ground(self,index,frame):
        # Only a successfully purchased unit can supply this reference.
        group,common=self.shared(index)
        ref=self.confirmed.get(group)
        field=getattr(ref,'field',None)
        if (not common or index not in group or field is None or ref.view is None
                or len(ref.edges)<100 or blocked_preview(frame) or not ref.stationary(frame)):
            return None
        card=self.follow(index-1).effect
        if not isinstance(card,p.HUD) or card.kind!='card' or card.state(frame)!='after':
            return None
        view=ref.view
        home=self.profile.steps[index].anchor
        dx,dy=view.offset(home)
        x,y=home[0]+dx,home[1]+dy
        if not (50<=x<270 and 38<=y<122 and 10<=hypot(x-ref.origin[0],y-ref.origin[1])<=40):
            return None
        for j,(u,v) in self.placed.items():
            sx,sy=self.offsets[j]
            if hypot(x-u-sx,y-v-sy)<9:
                return None
        # Compare an annulus outside the new body. Require evidence on
        # every side and retain all samples for the last pre-click check.
        points=[]
        for a,b in ((1,1),(1,-1),(-1,1),(-1,-1)):
            sector=[]
            for u in range(1,21):
                for v in range(1,15):
                    if u<9 and v<11:
                        continue
                    xx,yy=x+a*u,y+b*v
                    if abs(xx-ref.origin[0])<=16 and abs(yy-ref.origin[1])<=10:
                        continue
                    if (99<=xx<=221 and yy<=37) or (abs(xx-160)<20 and yy>=78):
                        continue
                    i=4*(yy*p.W+xx)
                    color=field[i:i+3]
                    if 20<=max(color)<=165 and not green(field,i):
                        sector.append((i,*color))
            if len(sector)<20 or cost(frame,sector,0,0)>24:
                return None
            points.extend(sector)
        if cost(frame,points,0,0)>15:
            return None
        delta=4*(dy*p.W+dx)
        return ((dx,dy),view.zoom,[(i-delta,*rgb) for i,*rgb in points],view),card

    def prepare(self,index,frame,check=None):
        self.turn_candidate=False
        if self.calibration is not None and index==min(self.masks,default=-1):
            return self.prepare_calibrated(index,frame,check)
        source=self.recovered.get(index,self.profile.steps[index])
        self.reason='ракурс не совпал'
        reveal=getattr(self,"revealed_cards",{}).get(index)
        if reveal:
            card,key,prior_rows=reveal
            if card.state(frame)!='after':
                self.reason='выбранная карточка не подтвердилась после отвода курсора'
                return None
            if not preview_cleared(frame,key,prior_rows):
                self.reason='силуэт всё ещё закрывает карту'
                return None
        ordinary=source.context(frame)>=source.scene_min
        current=False
        live_card=None
        if self.fixed_view:
            if not ordinary:
                return None
            # The chosen recording owns the coordinates. Check the floor and
            # the moving preview there, without fitting another camera pose.
            local=self.samples[index]
            if len(local)<80 or cost(frame,local,0,0)>25:
                self.reason='фон у записанной точки не совпал'
                return None
            match=(0,0),1.,local,None
        else:
            match=self.fit(index,frame,check) if ordinary else None
            if match is None:
                match=self.fit_current(index,frame,check)
                current=match is not None
            if (match is None and ordinary and index>0 and index==min(self.masks)
                    and index in self.parking and not self.placed):
                card=self.follow(index-1).effect
                if isinstance(card,p.HUD) and card.kind=='card' and card.state(frame)=='after':
                    match=self.field_fit(index,frame,check)
                    if match:
                        live_card=card
                        current=True
            if match is None and self.confirmed and index>0:
                fallback=self.live_ground(index,frame)
                if fallback:
                    match,live_card=fallback
                    current=True
        if match is None:
            if index in self.recovered:
                # A plausible pose with a failed floor check is not a reason
                # to freeze the camera. Steering still requires live evidence.
                self.turn_candidate=True
            return None
        shift,zoom,points,view=match
        step=shifted(source,shift,self.profile.size)
        x,y=step.anchor
        if not (32<=x<288 and 22<=y<144):
            self.reason='точка выходит за границы карты'
            return None
        step.preview=True
        step.effect=Preview(source.effect,self.masks[index],step.anchor,
                            points,shift,frame,zoom,view)
        step.effect.reveal_card=reveal
        step.effect.calibration_card=live_card
        if current:
            # After the independent map fit, subsequent checks use this
            # observed view. Local floors and green preview still must match.
            reference=CameraReference(frame,step.anchor,view,step.effect.background)
            if len(reference.edges)<100 or not reference.stationary(frame):
                return None
            step.alternate_bg=p.scene(frame)
            step.effect.current_reference=reference
            self.turn_candidate=False
        if view is not None and self.groups.get(index,((),()))[0]:
            previous=self.confirmed.get(self.groups[index][0])
            if previous and previous.view is view:
                step.effect.reference=previous
                step.effect.tracked=True
            else:
                step.effect.reference=CameraReference(frame,step.anchor,view,step.effect.background)
        elif view is not None:
            step.effect.tracked=True
        return step


def shifted(step,shift,size):
    """Translate a copy, preserving subpixel position and the original recording."""
    dx,dy=shift
    result=copy(step)
    result.pos=(step.pos[0]+round(dx*size[0]/p.W),step.pos[1]+round(dy*size[1]/p.H))
    if not p.inside(result.pos,size):
        raise RuntimeError('Точка за пределами карты. Проверь ракурс.')
    result.anchor=p.point(result.pos,size)
    if step.watch==step.pos:
        result.watch=result.pos
        result.key=result.anchor
    if step.effect:
        result.effect=copy(step.effect)
        result.effect.key=result.anchor if step.effect.zone=='pos' else result.key
    return result


def base_pixels(img):
    # Narrow white floor markings immediately under the placement cursor.
    return {(x-16,y-9) for y in range(7,13) for x in range(7,26)
            for pixel in [img[96*y+3*x:96*y+3*x+3]]
            if min(pixel)>=190 and max(pixel)-min(pixel)<34}


def has_base(pixels):
    return (7<=len(pixels)<=32 and sum(y>=0 for x,y in pixels)>=4 and
            min(x for x,y in pixels)<=-3 and max(x for x,y in pixels)>=3 and
            len({y for x,y in pixels})>=2 and sum(abs(x)<=2 for x,y in pixels)>=2)


def partial_base(pixels):
    # A thin star arm can disappear between capture samples. Require the
    # centre, both sides, a broad span and separate rows around the feet.
    if not 8<=len(pixels)<=24:
        return False
    left=min(x for x,y in pixels)
    right=max(x for x,y in pixels)
    return (left<=-2 and right>=2 and right-left>=7 and
            len({y for x,y in pixels})>=3 and
            sum(y>=0 for x,y in pixels)>=5 and
            sum(abs(x)<=2 for x,y in pixels)>=3)


class LiveUnit:
    # Private to one replay. Only usable where the unit was actually placed.
    def __init__(self,key,img,preview=None,previous=None):
        self.key=key
        self.img=img
        self.body=[]
        self.recorded=getattr(preview,'after',None)
        self.marked=has_base(base_pixels(img))
        self.partial=bool(not self.marked and previous and preview and
                          partial_base(base_pixels(img)) and partial_base(base_pixels(previous)) and
                          len(base_pixels(preview.floor))<4 and preview.pressed and
                          len(base_pixels(preview.pressed))<4)
        if not self.marked and preview and previous:
            # Only trust new, stable pixels inside the confirmed silhouette.
            for i in preview.mask:
                if (not green(img,i) and
                        sum(abs(img[i+k]-previous[i+k]) for k in range(3))<=45 and
                        sum(abs(img[i+k]-preview.floor[i+k]) for k in range(3))>=70):
                    self.body.append(i)

    def partial_match(self,frame,anchor):
        if not self.partial or abs(anchor[0]-self.key[0])>5 or not -12<=anchor[1]-self.key[1]<=-2:
            return False
        pixels=base_pixels(p.response(frame,self.key))
        return (partial_base(pixels) and len(pixels & base_pixels(self.img))>=5
                and self.score(frame)>=.90)

    def turned(self,frame,anchor):
        # A newly placed unit may face the other lane by the time it is
        # selected. Only verify the original click directly above its base.
        ref=self.recorded
        dx,dy=anchor[0]-self.key[0],anchor[1]-self.key[1]
        if not ref or len(ref)!=1728 or abs(dx)>5 or not -12<=dy<=-2:
            return False
        img=p.response(frame,self.key)
        if not has_base(base_pixels(img)):
            return False
        # Match each pixel once, allowing a one-cell animation displacement.
        # Ignore common background colours when counting distinctive details.
        backdrop=[ref[i:i+3] for i in range(0,768,3) if abs(i//3%32-16)>10]
        for direction in (-1,1):
            used=set()
            bright=0
            details=[]
            for y in range(8):
                for x in range(-7,8):
                    i=y*96+(x+16)*3
                    b,g,r=ref[i:i+3]
                    choices=[]
                    for v in range(max(y-1,0),y+2):
                        for u in range(x*direction-1,x*direction+2):
                            j=v*96+(u+16)*3
                            if j not in used:
                                choices.append((abs(img[j]-b)+abs(img[j+1]-g)+abs(img[j+2]-r),j))
                    if not choices:
                        continue
                    cost,j=min(choices)
                    if cost>65:
                        continue
                    used.add(j)
                    bright+=min(b,g,r)>160
                    if max(b,g,r)-min(b,g,r)>=60 and not any(
                            abs(b-a)+abs(g-c)+abs(r-d)<55 for a,c,d in backdrop):
                        details.append((x,y))
            if (len(used)>=80 and bright>=12 and len(details)>=6 and
                    len({y for x,y in details})>=3 and
                    min(x for x,y in details)<-1 and max(x for x,y in details)>1):
                return True
        return False

    def score(self,frame):
        img=p.response(frame,self.key)
        if not self.marked:
            if (len(self.body)<12 or len({i//96 for i in self.body})<5 or
                    len({i//3%32 for i in self.body})<3):
                return 0.
            hits=sum(sum(abs(img[i+k]-self.img[i+k]) for k in range(3))<=65
                     for i in self.body)
            return hits/len(self.body)
        if not has_base(base_pixels(img)):
            return 0.
        same=0
        for y in range(8):
            for x in range(10,22):
                i=96*y+3*x
                if sum(abs(img[i+k]-self.img[i+k]) for k in range(3))<=65:
                    same+=1
        return same/96


class Preview:
    """Validate the moving silhouette and the resulting unit at the corrected position."""
    def __init__(self,effect,mask,key,points,shift,frame,zoom=1.,view=None):
        self.delay=effect.delay
        self.after=effect.after
        self.zoom=zoom
        self.view=view
        self.reference=None
        self.tracked=False
        self.recorded_preview=getattr(effect,'before',None)
        self.source={}
        for i in mask:
            n=self.project(i)
            if 0<=n<12*96:
                self.source[n]=i
        self.mask=tuple(self.source)
        # Some placed units still have green details. This sample is only
        # used for result verification and cannot authorize a mouse press.
        self.details={self.project(i):i for i in range(0,11*96,3)
                      if 8<=i//3%32<24 and green(self.after,i)}
        self.key=key
        self.points=points
        self.shift=self.ground_shift=shift
        self.field=frame
        self.pressed=None
        self.unit=None
        self.floor=p.response(frame,key)
        self.background=surroundings(frame,key)
        self.aim_reference=None
        self.current_reference=None
        self.calibration_card=None
        self.reveal_card=None

    def selected_for_press(self,frame):
        if self.calibration_card is not None and self.calibration_card.state(frame)!='after':
            return False
        if self.reveal_card is not None:
            effect,key,prior_rows=self.reveal_card
            return effect.state(frame)=='after' and preview_cleared(frame,key,prior_rows)
        return True

    def project(self,i):
        x=16+round((i//3%32-16)*self.zoom)
        y=9+round((i//96-9)*self.zoom)
        return 3*(y*32+x)

    def occupied(self,frame):
        # Require a newly red body and feet at the actual cursor. Ignore
        # range circles, red enemies already on the field and blocked views.
        if (len(self.background)<40 or blocked_preview(frame)
                or cost(frame,self.background,0,0)>25):
            return False
        img=p.response(frame,self.key)
        def red(data,i):
            b,g,r=data[i:i+3]
            return r>=100 and r>=3*max(b,g) and max(b,g)<55
        hits=[i for i in self.mask if red(img,i) and not red(self.floor,i)]
        return (len(hits)>=max(10,.46*len(self.mask))
                and len({i//96 for i in hits})>=5
                and sum(i//96>=5 and 11<=i//3%32<=20 for i in hits)>=4
                and sum(green(img,i) for i in self.mask)<4)

    def placed_base(self,frame):
        # Post-click only. A transient flash or the disappearance of a green
        # preview alone cannot prove a purchase. Require a new base, the
        # recorded unit colours, and stationary scenery around the unit.
        img=p.response(frame,self.key)
        pixels=base_pixels(img)
        partial=not has_base(pixels)
        if (partial and not partial_base(pixels)) or blocked_preview(frame):
            return False
        if not self.pressed or len(self.mask)<18 or len(self.background)<40:
            return False
        if any(len(base_pixels(old))>=4 for old in (self.floor,self.pressed)):
            return False
        if cost(frame,self.background,0,0)>25 or cost(frame,self.points,*self.ground_shift)>42:
            return False
        if sum(green(img,i) and not green(self.floor,i) for i in range(0,11*96,3)
               if 8<=i//3%32<24)>4:
            return False
        # Match moving parts within two columns and one row. Never use a
        # live pixel twice or accept a restored patch of empty ground.
        used=set()
        changed=0
        for i in self.mask:
            ref=self.source[i]
            options=[]
            for dy in (-96,0,96):
                for dx in (-6,-3,0,3,6):
                    j=i+dy+dx
                    if j<0 or j in used:
                        continue
                    error=sum(abs(img[j+k]-self.after[ref+k]) for k in range(3))
                    if error<70:
                        options.append((error,j))
            if options:
                _,j=min(options)
                used.add(j)
                changed+=sum(abs(img[j+k]-self.floor[j+k]) for k in range(3))>=70
        if partial:
            return len(used)>=.82*len(self.mask) and changed>=.45*len(self.mask)
        return len(used)>=.70*len(self.mask) and changed>=.30*len(self.mask)

    def expected_details(self,img,pixels,limit):
        if len(pixels)>len(self.details)+limit:
            return False
        # A recorded detail accounts for at most one live pixel. Allow one
        # sample of movement for small changes in scale or idle animation.
        unused=self.details.copy()
        remaining=len(pixels)
        for i in sorted(pixels):
            for j in (i,i-3,i+3,i-96,i+96):
                if j in unused and sum((img[i+k]-self.after[unused[j]+k])**2 for k in range(3))<=3*26**2:
                    del unused[j]
                    remaining-=1
                    break
        return remaining<=limit

    def strong_preview(self,img):
        # A translucent range circle may already tint the ground under the
        # cursor. Only count newly saturated body pixels, spread down to feet.
        def bright(data,j):
            b,g,r=data[j:j+3]
            return g>=135 and max(b,r)<=45 and g>=4*max(b,r)
        hits=[j for j in self.mask if bright(img,j) and not bright(self.floor,j)]
        return (len(hits)>=max(14,.60*len(self.mask))
                and len({j//96 for j in hits})>=6
                and sum(j//96>=6 and 11<=j//3%32<=20 for j in hits)>=4
                and sum(bright(img,j) for j in range(0,11*96,3))<110)

    def state(self,frame):
        self.wait_reason='жду зелёный силуэт в точке установки'
        if len(self.mask)<10 or blocked_preview(frame):
            self.wait_reason='обзор точки закрыт'
            return 'unknown'
        reference=self.current_reference
        if reference and not reference.stationary(frame):
            self.wait_reason='landmarks moved after alignment'
            return 'unknown'
        ground=cost(frame,self.points,*self.ground_shift)
        img=p.response(frame,self.key)
        if ground>32:
            self.wait_reason='изменился фон у точки (%.1f)' % ground
            return 'unknown'
        # Allow small variations from the unit's idle animation. Require feet
        # directly above the cursor, not a green icon elsewhere in the scene.
        green_set={i for i in range(0,11*96,3) if 8<=i//3%32<24 and green(img,i)
                   and not green(self.floor,i)}
        # The old range arc may itself be green across the destination.
        # Require it to clear on both sides and a newly visible recorded
        # body with feet, on a confirmed map with the card still selected.
        if (reference and self.calibration_card and self.recorded_preview
                and getattr(self.view,'evidence',None)):
            sides=[range(1,8),range(24,31)]
            def tint(data,cols):
                return sum(green(data,96*y+3*x) for y in range(10) for x in cols)
            if (sum(tint(self.floor,cols) for cols in sides)>=45
                    and all(tint(img,cols)<=10 for cols in sides)):
                body=[i for i in self.mask if green(img,i) and
                      sum(abs(img[i+k]-self.recorded_preview[self.source[i]+k]) for k in range(3))<=32]
                changes=sum(abs(img[i+1]-self.floor[i+1])>=30 for i in body)
                if (len(body)>=max(14,.75*len(self.mask)) and changes>=.45*len(self.mask)
                        and len({i//96 for i in body})>=6
                        and sum(i//96>=6 and 11<=i//3%32<=20 for i in body)>=4
                        and sum(green(img,i) for i in range(0,11*96,3))<110
                        and cost(frame,self.background,0,0)<=25 and self.selected_for_press(frame)):
                    return 'before'
        # A tracked placement was registered against an earlier confirmed
        # unit. Check distant stationary landmarks if the range overlay or
        # moving enemies spoil the local background comparison.
        if self.tracked and self.reference and self.strong_preview(img):
            if self.aim_reference is None:
                self.aim_reference=CameraReference(self.field,self.key,self.view,self.background)
            if self.aim_reference.stationary(frame) or self.reference.stationary(frame):
                if not self.selected_for_press(frame):
                    self.wait_reason='выбранная карточка или обзор не подтвердились'
                    return 'unknown'
                return 'before'
            self.wait_reason='силуэт виден, проверяю неподвижность карты'
        if len(green_set)>=max(14,len(self.mask)*.48):
            feet=sum(i//96>=5 and 11<=i//3%32<=20 for i in green_set)
            overlap=sum(any(i+d in green_set for d in (-96,-3,0,3,96)) for i in self.mask)
            direct=sum(i in green_set for i in self.mask)
            if (feet>=4 and overlap>=.55*len(self.mask) and direct>=.25*len(self.mask)
                    and len(green_set)<120*max(1.,self.zoom**2)):
                if len(self.background)>=40 and cost(frame,self.background,0,0)>25:
                    self.wait_reason='силуэт виден, изменился фон вокруг точки'
                    return 'unknown'
                if not self.selected_for_press(frame):
                    self.wait_reason='выбранная карточка или обзор не подтвердились'
                    return 'unknown'
                return 'before'
        limit=max(4,len(self.mask)*.18)
        details=len(green_set)>limit
        if details and not self.expected_details(img,green_set,limit):
            return 'unknown'
        matched=changed=0
        for i in self.mask:
            if sum((img[i+k]-self.after[self.source[i]+k])**2 for k in range(3))<=3*32**2:
                matched+=1
            if sum((img[i+k]-self.floor[i+k])**2 for k in range(3))>=3*17**2:
                changed+=1
        match_ratio,change_ratio=(.75,.30) if details else (.60,.18)
        if matched>=match_ratio*len(self.mask) and changed>=max(5,change_ratio*len(self.mask)):
            return 'after'
        return 'unknown'



