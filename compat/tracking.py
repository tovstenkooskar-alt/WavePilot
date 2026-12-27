"""Sparse screen landmarks for a single recording. No camera or input control."""
from math import hypot, atan2, cos, sin, tau, degrees
from struct import Struct

import pilot as p


_record=Struct('<HBBBB18s')
_directions=tuple((cos(i*tau/16),sin(i*tau/16)) for i in range(16))
_rings=tuple(tuple(round(x*r)+p.W*round(y*r) for x,y in _directions) for r in (4,7,11))


def points(frame,check=None,*,phase=0):
    """Keep distinct corners distributed over the field, skipping HUD and avatar."""
    gray=frame[1::4]
    best={}
    w=p.W
    for y in range(32,132):
        if check and y%12==0:
            check()
        for x in range(36,285):
            if abs(x-160)<20 and y>=78:
                continue
            i=y*w+x
            v=gray[i]
            h=abs(gray[i+3]-v)+abs(gray[i-3]-v)
            if h<22:
                continue
            strength=min(h,abs(gray[i+3*w]-v)+abs(gray[i-3*w]-v),
                         abs(gray[i+2*w+2]-v)+abs(gray[i-2*w-2]-v),
                         abs(gray[i+2*w-2]-v)+abs(gray[i-2*w+2]-v))
            if strength<22:
                continue
            cell=(x+phase)//8,y//8
            if cell not in best or strength>best[cell][0]:
                best[cell]=(strength,x,y)
    chosen=[]
    for _,x,y in sorted(best.values(),reverse=True):
        if any((x-a)**2+(y-b)**2<36 for a,b,*_ in chosen[-16:]):
            continue
        i=y*w+x
        b,g,r=frame[4*i:4*i+3]
        if g-max(b,r)>40 or min(b,g,r)>235:
            continue
        # The local intensity moment orders the descriptor, independent
        # of where an edge is pointing. Never rotate the desktop image.
        rings=[[gray[i+j] for j in ring] for ring in _rings]
        weights=[a+b for a,b in zip(*rings[:2])]
        u=sum(s*dx for s,(dx,_) in zip(weights,_directions))
        v=sum(s*dy for s,(_,dy) in zip(weights,_directions))
        if hypot(u,v)<65:
            continue
        start=round(atan2(v,u)*16/tau)%16
        code=0
        for ring in rings:
            values=ring[start:]+ring[:start]
            mean=sum(values)//16
            for k,value in enumerate(values):
                code=(code<<3) | ((value>mean)<<2) | ((value>values[k-4]+5)<<1) | (value>gray[i]+5)
        chosen.append((x,y,b,g,r,code))
        if len(chosen)>=p.TRACK_COUNT:
            break
    return chosen


def encode(frame):
    nodes=points(frame)
    if len(nodes)<10:
        return None
    return b''.join(_record.pack(x,y,b,g,r,c.to_bytes(18,'little'))
                    for x,y,b,g,r,c in nodes).ljust(p.TRACK_SIZE,b'\0')


def decode(data):
    return [(x,y,b,g,r,int.from_bytes(code,'little'))
            for x,y,b,g,r,code in _record.iter_unpack(data) if 36<=x<=284 and 32<=y<132]


def pairs(saved,live):
    """Reciprocal descriptor matches with a uniqueness check in both directions."""
    rows=[[] for node in saved]
    cols=[[] for node in live]
    for i,(_,_,b,g,r,bits) in enumerate(saved):
        for j,(_,_,blue,green,red,other) in enumerate(live):
            color=abs(b-blue)+abs(g-green)+abs(r-red)
            if color>105:
                continue
            error=(bits^other).bit_count()+color//6
            rows[i].append((error,j))
            cols[j].append((error,i))
    def nearest(row):
        row.sort()
        if row and row[0][0]<=40 and (len(row)==1 or row[0][0]+3<=row[1][0]):
            return row[0][1]
    reverse=[nearest(column) for column in cols]
    matches=[]
    for i,row in enumerate(rows):
        j=nearest(row)
        if j is not None and reverse[j]==i:
            x,y=saved[i][:2]
            a,b=live[j][:2]
            matches.append((complex(x,y),complex(a,b)))
    return matches


def camera_motion(before,after,check):
    """Horizontal image displacement, zero for stable landmarks, None if uncertain."""
    matches=pairs(points(before,check),points(after,check))
    votes=[(a,round((b-a).real)) for a,b in matches
           if abs((b-a).imag)<=6 and abs((b-a).real)<=100]
    clusters=[]
    for dx in set(d for _,d in votes):
        group=[a for a,d in votes if abs(d-dx)<=2]
        if (len(group)>=8 and len(group)*2>len(votes) and
                max(a.real for a in group)-min(a.real for a in group)>=85 and
                max(a.imag for a in group)-min(a.imag for a in group)>=22):
            clusters.append((len(group),dx))
    if not clusters:
        return None
    _,dx=max(clusters)
    shifts=sorted(d for _,d in votes if abs(d-dx)<=2)
    return shifts[len(shifts)//2]


def horizontal_drift(samples,frame,check):
    """Estimate direction only. Never use these coarse votes for a click."""
    live=points(frame,check)
    votes=set()
    for data in samples:
        check()
        if data:
            for a,b in pairs(decode(data),live):
                d=b-a
                if abs(d.imag)<=18 and abs(d.real)<=104:
                    votes.add((a.real,a.imag,b.real,b.imag,d.real,d.imag))
    clusters=[]
    for *_,dx,dy in votes:
        check()
        group=[v for v in votes if 0<=v[4]-dx<=16 and abs(v[5]-dy)<=4]
        saved={(a,b) for a,b,*_ in group}
        seen={(a,b) for _,_,a,b,*_ in group}
        count=min(len(saved),len(seen))
        if count<4 or any(max(x for x,y in pts)-min(x for x,y in pts)<55
                          for pts in (saved,seen)):
            continue
        shifts=sorted(v[4] for v in group)
        clusters.append((count,shifts[len(shifts)//2]))
    if not clusters:
        return None
    count,shift=max(clusters)
    # A small adjustment needs more support and no competing direction.
    if abs(shift)<14 and (abs(shift)<9 or count<8 or
                          any(n>=count-2 and (shift*other<=0 or abs(other-shift)>6)
                              for n,other in clusters)):
        return None
    if any(n>=count-1 and abs(other-shift)>18 for n,other in clusters):
        return None
    return shift


def landmark_drift(samples,frame,check):
    """Fallback steering only. Match two sampling grids against distinct recorded views."""
    refs=list(dict.fromkeys(data for data in samples if data))
    if len(refs)<2:
        return None
    # A small pan can move a corner across a cell boundary and displace
    # another corner. A half-cell offset recovers those missing matches.
    grids=[points(frame,check,phase=phase) for phase in (0,4)]
    votes={}
    for data in refs:
        saved=decode(data)
        found=set()
        for live in grids:
            check()
            for a,b in pairs(saved,live):
                d=b-a
                if (abs(d.imag)<=22 and abs(d.real)<=104 and
                        not (abs(b.real-p.W//2)<20 and b.imag<39)):
                    found.add((a,b))
        for pair in found:
            votes[pair]=votes.get(pair,0)+1
    return steering_consensus(votes,check)


def steering_consensus(votes,check):
    """Estimate a pan from distributed corners despite perspective and partial cover."""
    # Resolve conflicting correspondences inside each model, so a tie
    # cannot suppress the correct match before checking the geometry.
    matches=sorted(votes,key=lambda v:(-votes[v],v[0].real,v[0].imag,v[1].real,v[1].imag))[:96]
    stable={pair for pair in matches if votes[pair]>=2}
    if len(stable)<3 or len(matches)<6:
        return None
    center=complex(p.W/2,75)
    best=None
    opposing={True:0,False:0}
    for k,(a,b) in enumerate(matches):
        check()
        for c,d in matches[:k]:
            if abs(a.real-c.real)<55 or abs(b.real-d.real)<45:
                continue
            z=(b-d)/(a-c)
            if not .74<=abs(z)<=1.25 or abs(z.imag)>.19:
                continue
            delta=b-z*a
            pan=z*center+delta-center
            if abs(pan.imag)>24:
                continue
            group=[]
            saved=set()
            seen=set()
            for x,y in matches:
                if x not in saved and y not in seen and abs(z*x+delta-y)<=7:
                    group.append((x,y))
                    saved.add(x)
                    seen.add(y)
            repeated=len(stable.intersection(group))
            if len(group)<6 or repeated<3:
                continue
            residual=sum(abs(z*x+delta-y) for x,y in group)
            rank=len(group),repeated,-residual
            if best is None or rank>best[0]:
                best=rank,pan.real,group
            opposing[pan.real>0]=max(opposing[pan.real>0],len(group))
    if best is None:
        return None
    _,pan,group=best
    count=len(group)
    shifts=sorted((b-a).real for a,b in group)
    dx=shifts[count//2]
    # Reject perspective-only changes, competing directions and small
    # residuals. Include recurring landmarks outside the fit in the veto.
    if (abs(dx)<10 or abs(pan)<9 or dx*pan<=0 or
            opposing[dx<0]>=count-1):
        return None
    saved={x for x,y in group}
    seen={y for x,y in group}
    evidence=group.copy()
    for x,y in matches:
        if (x,y) in stable and x not in saved and y not in seen:
            evidence.append((x,y))
            saved.add(x)
            seen.add(y)
    agree=sum((b-a).real*dx>0 for a,b in evidence)
    if 5*agree<4*len(evidence):
        return None
    return dx,agree,len(evidence)


def project(data,frame,anchor,check=None):
    """Fit a single point mapping from agreeing landmark pairs. No pose sweep."""
    matches=pairs(decode(data),points(frame,check))
    if len(matches)<6:
        return None
    target=complex(*anchor)
    center=complex(p.W/2,p.H/2)
    models=[]
    for i,(a,b) in enumerate(matches):
        if check:
            check()
        for c,d in matches[:i]:
            if abs(a-c)<36:
                continue
            scale=(b-d)/(a-c)
            if not .78<=abs(scale)<=1.23:
                continue
            delta=b-scale*a
            group=[(x,y) for x,y in matches if abs(scale*x+delta-y)<=3]
            n=len(group)
            if n<max(6,len(matches)*.30):
                continue
            mx=sum(x for x,_ in group)/n
            my=sum(y for _,y in group)/n
            den=sum(abs(x-mx)**2 for x,_ in group)
            if den<800*n:
                continue
            scale=sum((x-mx).conjugate()*(y-my) for x,y in group)/den
            delta=my-scale*mx
            shift=scale*center+delta-center
            if not .79<=abs(scale)<=1.21 or abs(shift)>46:
                continue
            xs=[x.real for x,_ in group]
            ys=[x.imag for x,_ in group]
            if (max(xs)-min(xs)<64 or max(ys)-min(ys)<28 or
                    not min(xs)-20<=target.real<=max(xs)+20 or
                    not min(ys)-20<=target.imag<=max(ys)+20):
                continue
            error=sum(abs(scale*x+delta-y)**2 for x,y in group)/n
            if error<=3:
                models.append((n,error,scale,shift,scale*target+delta))
                if n>=max(12,.85*len(matches)) and error<1.0:
                    return abs(scale),degrees(atan2(scale.imag,scale.real)),round(shift.real),round(shift.imag)
    if not models:
        return None
    count,_,scale,shift,dest=min(models,key=lambda m:(-m[0],m[1]))
    if any(n>=count-1 and abs(pt-dest)>3 for n,_,_,_,pt in models):
        return None
    return abs(scale),degrees(atan2(scale.imag,scale.real)),round(shift.real),round(shift.imag)


def shared_shift(samples,frame,check=None):
    """Propose a translation from corners recurring in distinct recorded waves."""
    refs=list(dict.fromkeys(data for data in samples if data))
    if len(refs)<3:
        return None
    grids=[points(frame,check,phase=k) for k in (0,4)]
    votes={}
    for data in refs:
        if check:
            check()
        saved=decode(data)
        for a,b in sorted({pair for live in grids for pair in pairs(saved,live)},key=lambda pair:(abs(pair[1]-pair[0]),pair[0].real,pair[0].imag,pair[1].real,pair[1].imag)):
            if (abs(b.real-a.real)<=44 and abs(b.imag-a.imag)<=25
                    and not (abs(b.real-160)<20 and b.imag<39)):
                votes[a,b]=votes.get((a,b),0)+1
    # Never count the same corner twice, even if its descriptor varied.
    used=set()
    matches=[]
    for a,b in sorted(votes,key=votes.get,reverse=True):
        if votes[a,b]<2 or b in used or any(x==a for x,y in matches):
            continue
        matches.append((a,b))
        used.add(b)
    clusters=[]
    for a,b in matches:
        group=[(x,y) for x,y in matches if abs((y-x)-(b-a))<6]
        if len(group)<7:
            continue
        xs=[x.real for x,y in group]
        ys=[x.imag for x,y in group]
        if max(xs)-min(xs)<100 or max(ys)-min(ys)<28:
            continue
        mid=len(group)//2
        dx=sorted((y-x).real for x,y in group)[mid]
        dy=sorted((y-x).imag for x,y in group)[mid]
        clusters.append((len(group),int(dx),int(dy)))
    if not clusters:
        return None
    count,dx,dy=max(clusters)
    if any(n>=count-1 and hypot(x-dx,y-dy)>7 for n,x,y in clusters):
        return None
    return dx,dy,count


