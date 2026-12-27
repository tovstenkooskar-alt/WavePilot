"""Remember HUD artwork separately from scene, placement and price."""
import pilot as p
from copy import copy

def badge_centers(f):
    # The green price outlines sit immediately below the portraits.
    scores={}
    for y in range(165,179):
        start=None
        for x in range(58,264):
            k=4*(320*y+x)
            b,g,r=f[k:k+3]
            if g>=93 and g>max(r,b)+48:
                if start is None:start=x
                continue
            if start is not None:
                if 8<=x-start<=22:
                    mid=(start+x-1)//2
                    scores[mid]=scores.get(mid,0)+x-start
                start=None
    centers=[]
    for x in sorted(scores,key=scores.get,reverse=True):
        if all(abs(x-u)>12 for u in centers):centers.append(x)
    return sorted(centers)

def portrait(f,x):
    return p.grid(f,x,161,13,11,13,11)

def remember(step,f,x):
    centers=[u for u in badge_centers(f) if abs(x-u)<=10]
    if len(centers)==1:
        step['portrait']=p.pack(portrait(f,centers[0]))
        step['slot_x']=centers[0]

def template(card):
    if card.portrait:return card.portrait,161,11
    # Older recordings store the original 32x18 patch around the click.
    e=card.effect
    if not e or e.zone!='pos' or e.sample is not p.response:return None
    y=card.anchor[1]
    lo=max(156,min(162,y-9))
    hi=min(167,min(y+9,180))
    if hi-lo<6:return None
    top=lo-min(162,y-9)
    return b''.join(e.before[j*96+30:j*96+69] for j in range(top,top+hi-lo)),lo+(hi-lo)//2,hi-lo

def identify(card,f,centers):
    sample=template(card)
    if not sample:return None
    ref,y,h=sample
    if len(set(ref))<12:return None
    pad=2 if card.portrait else 7
    scores=sorted((min(p.dist2(ref,p.grid(f,x+dx,y,13,h,13,h)) for dx in range(-pad,pad+1)),x)
                  for x in centers)
    if not scores or scores[0][0]>46**2:return None
    if len(scores)>1 and scores[1][0]<scores[0][0]*1.3+120:return None
    return scores[0][1]

def rescale(profile,size):
    result=copy(profile)
    result.size=size
    result.steps=[]
    for source in profile.steps:
        a=copy(source)
        def scale(q):
            return tuple(min(n-1,int((v+.5)*n/m)) for v,n,m in zip(q,size,profile.size))
        a.pos,a.watch=scale(a.pos),scale(a.watch)
        result.steps.append(a)
    return result
