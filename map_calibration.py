
"""Opt-in map calibration. Files contain compact checked landscape samples, not screenshots."""
import hashlib
import json
from pathlib import Path
from math import hypot

VERSION=1
MAX_BYTES=500_000

def route_id(raw):
    return hashlib.sha256(raw).hexdigest()

def sidecar(path,digest):
    return path.parent.parent/'Calibrations'/(digest+'.json')

def point(data,bounds=(35,285,26,142)):
    x0,x1,y0,y1=bounds
    if (not isinstance(data,(list,tuple)) or len(data)!=2 or not all(type(v) is int for v in data)
            or not x0<=data[0]<x1 or not y0<=data[1]<y1):
        raise ValueError('invalid calibration placement point')
    return tuple(data)

def checked_points(rows,low,high):
    if not isinstance(rows,(list,tuple)) or not low<=len(rows)<=high:
        raise ValueError('invalid calibration sample count')
    result=[]
    for row in rows:
        if (not isinstance(row,(list,tuple)) or len(row)!=4 or not all(type(v) is int for v in row)
                or row[0]%4 or not 0<=row[0]<320*180*4
                or not all(0<=v<=255 for v in row[1:])):
            raise ValueError('invalid calibration sample')
        x,y=row[0]//4%320,row[0]//4//320
        if not (28<=x<292 and 23<=y<157):
            raise ValueError('calibration sample outside field')
        result.append(tuple(row))
    if len({r[0] for r in result})!=len(result):
        raise ValueError('duplicate calibration samples')
    return tuple(result)

def checked_view(view):
    anchor=point(view['anchor'])
    fit=checked_points(view['fit'],20,1800)
    held=checked_points(view['held'],20,1800)
    floor=checked_points(view['floor'],20,300)
    fit_cells={(r[0]//4%320//20,r[0]//4//320//15) for r in fit}
    held_cells={(r[0]//4%320//20,r[0]//4//320//15) for r in held}
    if fit_cells & held_cells or min(len(fit_cells),len(held_cells))<6:
        raise ValueError('calibration lacks independent ground evidence')
    if any(hypot(r[0]//4%320-anchor[0],r[0]//4//320-anchor[1])>32 for r in floor):
        raise ValueError('calibration floor sample too far from anchor')
    return anchor,(fit,held),floor

def load(path,digest,profile):
    # Profiles from other folders (temporary tests or arbitrary JSON imports)
    # do not opt in simply by sharing identical content.
    if path.parent.name.casefold()!='runs' or profile.target!='roblox':
        return None
    target=sidecar(path,digest)
    if not target.is_file():
        return None
    try:
        if target.stat().st_size>MAX_BYTES:
            raise ValueError('oversize calibration')
        doc=json.loads(target.read_text(encoding='utf-8'))
        from placement import placements
        first=min(placements(profile),default=-1)
        if (doc['version']!=VERSION or doc['route']!=digest or doc['viewport']!=list(profile.size)
                or type(doc['step']) is not int or first<0 or doc['step']!=first
                or not isinstance(doc['map'],str) or not 0<len(doc['map'])<=96
                or not isinstance(doc['views'],list) or not 2<=len(doc['views'])<=5
                or doc['verified']!=len(doc['views']) or doc['rejected']<1):
            raise ValueError('calibration belongs to a different route, step or viewport')
        return first,tuple(checked_view(v) for v in doc['views'])
    except (OSError,ValueError,TypeError,KeyError,AttributeError,RecursionError):
        return False

def ground_window(frames,anchor):
    """Stationary ground near the user-marked spot; exclude the arriving preview area."""
    ax,ay=anchor
    points=[]
    for y in range(max(27,ay-21),min(143,ay+21),4):
        for x in range(max(32,ax-21),min(288,ax+22),4):
            if (abs(x-ax)<9 and y<=ay+1) or hypot(x-ax,y-ay)<8:
                continue
            n=4*(y*320+x)
            colors=[f[n:n+3] for f in frames]
            center=tuple(sorted(c[k] for c in colors)[len(colors)//2] for k in range(3))
            if not 19<=max(center)<=195 or center[1]-max(center[0],center[2])>30:
                continue
            matches=sum(sum(abs(a-b) for a,b in zip(c,center))<=24 for c in colors)
            if matches*3>=2*len(frames):
                points.append((n,*center))
    cells={(r[0]//4%320<ax,r[0]//4//320<ay) for r in points}
    return tuple(points) if len(points)>=24 and len(cells)==4 else None

def locate(views,frame,check=None):
    """Return only a unanimous bounded location; no camera projection extrapolation."""
    from placement import atlas_shift,cost
    matches=[]
    for anchor,atlas,floor in views:
        if check:
            check()
        if shift:=atlas_shift(frame,atlas,anchor,check):
            ax,ay=anchor
            sx,sy=shift
            if (abs(sx)<=23 and abs(sy)<=14
                    and 35<=ax+sx<285 and 26<=ay+sy<142 and cost(frame,floor,sx,sy)<=21):
                matches.append(((ax+sx,ay+sy),floor,shift))
    if not matches or any(hypot(a[0][0]-matches[0][0][0],a[0][1]-matches[0][0][1])>2.5 for a in matches[1:]):
        return None
    return matches[0]



def embedded_route_id(doc):
    payload={k:v for k,v in doc.items() if k!='learned_view'}
    return route_id(json.dumps(payload,ensure_ascii=False,separators=(',',':'),sort_keys=True).encode('utf-8'))

def embedded(doc,profile):
    data=doc.get('learned_view')
    if data is None or profile.target!='roblox' or profile.version!=2:
        return None
    try:
        from placement import placements
        first=min(placements(profile),default=-1)
        if (type(data['version']) is not int or data['version']!=VERSION
                or data['route']!=embedded_route_id(doc)
                or data['viewport']!=list(profile.size) or type(data['step']) is not int
                or data['step']!=first or first<1):
            return False
        view=checked_view(data['view'])
        if hypot(view[0][0]-profile.steps[first].anchor[0],view[0][1]-profile.steps[first].anchor[1])>1:
            return False
        return first,(view,)
    except (OSError,ValueError,TypeError,KeyError,AttributeError,RecursionError):
        return False


def recording_frames(frames):
    """Select bounded real capture times, not necessarily different pixel values."""
    result=[]
    prev=float('inf')
    for ts,frame in reversed(frames):
        if prev-ts>=.10-1e-6:
            result.append((ts,frame))
            prev=ts
        if len(result)==6:
            break
    return tuple(reversed(result))

def confirmed_placement(before,after,source,mask,clean=(),purchase=False):
    """Return proof only when a base or a novel stable unit body actually appears."""
    from placement import base_pixels,green,has_base
    import pilot as p
    if len(mask)<12 or len(after)<2:
        return None
    diff=lambda a,b:sum(abs(u-v) for u,v in zip(a,b))
    ghost=p.response(before,source.anchor)
    images=[p.response(f,source.anchor) for f in after]
    hint=source.effect.after
    ended={i for i in mask if green(ghost,i) and all(not green(im,i) for im in images)}
    if len(ended)<.65*len(mask):
        return None
    bases=[base_pixels(im) for im in images]
    if (not has_base(base_pixels(ghost)) and all(has_base(b) for b in bases)
            and len(set.intersection(*bases)-base_pixels(ghost))>=7
            and sum(all(diff(im[i:i+3],hint[i:i+3])<=65 for im in images) for i in ended)>=.65*len(mask)):
        return 'base',None
    if not purchase or len(images)<3 or len(clean)<2:
        return None
    clean=[p.response(f,source.anchor) for f in clean]
    first=images[0]
    # Background outside the silhouette must stay still. Reject camera shift,
    # flash and a green preview reverting to the same visible floor.
    outside=tuple(i for i in range(0,len(first),3) if i//3%32<8 or i//3%32>=24)
    if any(sum(diff(im[i:i+3],old[i:i+3])<=29 for i in outside)<.72*len(outside)
           for old in clean for im in images):
        return None
    body=[]
    for i in ended:
        sample=first[i:i+3]
        b,g,r=sample
        if r>=95 and r>2.6*max(b,g): # red invalid placement silhouette
            continue
        if (all(diff(sample,im[i:i+3])<=29 for im in images[1:])
                and all(diff(im[i:i+3],old[i:i+3])>=63 for old in clean for im in images)):
            body.append(i)
    rr={i//96 for i in body}; cc={i//3%32 for i in body}
    if (len(body)<max(14,.40*len(mask)) or len(rr)<5 or len(cc)<3
            or sum(5<=i//96 and 11<=i//3%32<=21 for i in body)<5):
        return None
    if sum(max(first[i:i+3])<10 for i in body)>.2*len(body):
        return None
    clustered=sum(any(j in body for j in (i-96,i-3,i+3,i+96)) for i in body)
    ranked=sorted((sum(first[i:i+3]),i) for i in body)
    if clustered<.78*len(body) or ranked[-4][0]-ranked[3][0]<30:
        return None
    # Carry the stable, actually observed body into the existing dense
    # result verifier. It never authorizes an input on its own.
    updated=bytearray(hint)
    for i in body:
        updated[i:i+3]=first[i:i+3]
    return 'body',bytes(updated)

def learn_recording(doc,evidence,check=None,report=None):
    """Observe one genuinely recorded view. Never guess coordinates in another camera pose."""
    def rejected(reason):
        if report:
            report('log','Первый ракурс не сохранён: '+reason+'. Обычная запись сохранена.')
        return None
    if not evidence or doc['target']!='roblox':
        return rejected('не было подтверждённой первой установки')
    import pilot as p
    import placement as terrain
    from types import SimpleNamespace
    index,sampled,before,after,paid=evidence
    if len(sampled)<4 or len(after)<2:
        return rejected('недостаточно кадров до выбора карточки или после установки')
    profile=p.Profile(doc)
    masks=terrain.placements(profile)
    if index!=min(masks,default=-1):
        return rejected('не удалось связать кадры с первой установкой')
    source=profile.steps[index]
    home=source.anchor
    card=p.fixed_control(profile.steps[index-1],True)
    sampled=[f for _,f in sampled]
    training=sampled[:-1]
    if any(terrain.blocked_preview(f) or terrain.near_wall_preview(f) for f in sampled):
        return rejected('силуэт или стена закрывали карту до установки')
    if any(terrain.large_preview(f,profile.steps[index-1].anchor) for f in sampled):
        return rejected('не удалось увидеть карту до появления силуэта')
    if check:
        check()
    atlas=terrain.ground_atlas([SimpleNamespace(map_view=p.map_view(f)) for f in training],home)
    floor=ground_window(training,home)
    if not atlas or not floor:
        return rejected('мало независимых ориентиров вокруг точки')
    data=dict(anchor=home,fit=atlas[0],held=atlas[1],floor=floor)
    ref=checked_view(data)
    def mapped(img):
        got=locate((ref,),img,check)
        return bool(got and hypot(got[0][0]-home[0],got[0][1]-home[1])<=1)
    if not all(mapped(f) for f in (sampled[-1],before)):
        return rejected('чистый кадр и кадр перед кликом не подтвердили одну точку')
    # A bridge over a harmless HUD click still cannot bridge a pose change.
    # Check only windows that can prove the unit, with separate times.
    proof=None
    for j in range(len(after)-1):
        if check:
            check()
        window=after[j:j+3]
        if window[-1][0]-window[0][0]<.10-1e-6 or any(b[0]-a[0]>.24 for a,b in zip(window,window[1:])):
            continue
        frames=tuple(f for _,f in window)
        bought=(paid is not None and paid>0 and card is not None and card.state(before)=='after'
                and all(card.state(f)=='before' for f in frames))
        evidence=confirmed_placement(before,frames,source,masks[index],sampled[-2:],purchase=bought)
        if (evidence and (evidence[0]=='base' or window[-1][0]-window[0][0]>=.20-1e-6)
                and all(mapped(f) for f in frames)):
            proof=evidence
            break
    if not proof:
        if paid is None:
            return rejected('не видна метка юнита и нет отдельного подтверждения покупки')
        return rejected('после клика не подтвердились новый юнит и та же точка на карте')
    mode,patch=proof
    if patch is not None:
        recorded=doc['steps'][index]['effect']
        recorded['after']=p.pack(patch)
    if report:
        report('log','Первый ракурс запомнен: подтверждена '+('метка под юнитом' if mode=='base' else 'устойчивая фигура юнита')+'.')
    return dict(version=VERSION,route=embedded_route_id(doc),
                viewport=list(profile.size),step=index,view=data)
