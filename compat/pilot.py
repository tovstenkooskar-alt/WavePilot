"""WavePilot. Offline, per-action visual models and a monotonic playback clock."""
import base64
import json
import math
import time

VERSION = '3.0.0'
W, H = 320, 180
LIMIT = 1500
MAX_FILE_SIZE = 18_000_000
MAX_TIME = 3600
TIMEOUT = 18.0
SCENE_MIN = .53
ANGLE_SCENE_MIN = .80
START_SIZE = 24 * 14 * 3
SCENE_SIZE = 18 * 10 * 3
PATCH_SIZE = 16 * 10 * 3
MAP_COLS, MAP_ROWS = 48, 20
TRACK_COUNT=192
TRACK_SIZE=24*TRACK_COUNT
LABELS = {'left': 'Левая', 'right': 'Правая'}


def grid(buf, x, y, cols, rows, width, height):
    """A fixed-size lattice in a BGRA frame. Ignore the alpha channel."""
    x0 = max(0, min(W - width, x - width // 2))
    y0 = max(0, min(H - height, y - height // 2))
    xs = [4 * (x0 + (2*i+1)*width//(2*cols)) for i in range(cols)]
    out = bytearray()
    for j in range(rows):
        row = 4 * W * (y0 + (2*j+1)*height//(2*rows))
        for dx in xs:
            i = row + dx
            out.extend(buf[i:i+3])
    return bytes(out)


def scene(frame):
    return grid(frame, W//2, H//2, 18, 10, W, H)


def start_view(frame):
    # Mostly the scene, not top/bottom HUD; samples stay in screen space.
    return grid(frame, W//2, H//2, 24, 14, W-40, H-52)


def camera_off_center(frame, view, ref):
    """Reject a likely shifted view; never use the offset to move a click."""
    residuals = [x-y for x,y in zip(view,ref)]
    bias = [sorted(residuals[c::3])[len(ref)//6] for c in range(3)]

    def loss(sample):
        return sum(min(45**2,(x-y-bias[i%3])**2)
                   for i,(x,y) in enumerate(zip(sample,ref)))/len(ref)

    center = loss(view)
    if center < 4:
        return False
    # Discount local effects; require a coherent improvement over the unshifted scene.
    # Keep both a relative and absolute improvement requirement. A local
    # flash can leave some residual even at the correct shifted position.
    limit = min(center*.65,(math.sqrt(center)-1.5)**2)
    offsets = [(d,0) for d in (-1,1,-2,2,-3,3,-4,4,-6,6)]
    offsets += [(0,d) for d,_ in offsets]
    offsets += [(x,y) for x in (-6,-4,4,6) for y in (-6,-4,4,6)
                if (abs(x),abs(y))!=(6,6)]
    def errors(sample):
        return [sum((sample[i+c]-ref[i+c]-bias[c])**2 for c in range(3))
                for i in range(0,len(sample),3)]
    original=errors(view)
    for dx,dy in offsets:
        shifted=grid(frame,W//2+dx,H//2+dy,24,14,W-40,H-52)
        score=loss(shifted)
        if score<=limit:
            return True
        # A flare can dominate both losses and conceal a tiny translation.
        # Require fixes at distant edges with no new mismatches elsewhere.
        if abs(dx)+abs(dy)==1 and score<center:
            fixed=[]
            for i,(before,after) in enumerate(zip(original,errors(shifted))):
                if before<3*8**2 and after>3*20**2:
                    break
                if before>3*20**2 and after<3*8**2:
                    fixed.append((i%24,i//24))
            else:
                if len(fixed)>=2:
                    xs,ys=zip(*fixed)
                    if max(xs)-min(xs)>=10 or max(ys)-min(ys)>=6:
                        return True
    return False


def camera_match(frame, profiles):
    """Return one recognizably close recording, or nothing if unknown/ambiguous."""
    view = start_view(frame)
    # A blank loading screen is not a recognizable camera angle.
    if max(max(view[c::3])-min(view[c::3]) for c in range(3))<24:
        return None
    scored = sorted((math.sqrt(dist2(view, p.start_view)), i)
                    for i,p in enumerate(profiles) if p.start_view is not None)
    if not scored or scored[0][0] > 24:
        return None
    if len(scored)>1 and scored[1][0]-scored[0][0] < 8:
        return None
    index = scored[0][1]
    if camera_off_center(frame,view,profiles[index].start_view):
        return None
    return index


def map_view(frame):
    """Five-pixel grid across the play area, excluding the top and bottom bars."""
    return grid(frame,W//2,80,MAP_COLS,MAP_ROWS,240,100)


def patch(frame, pos):
    return grid(frame, *pos, 16, 10, 52, 26)


def dist2(a, b):
    return sum((x-y)*(x-y) for x, y in zip(a, b)) / len(a)


class RBF:
    """Gaussian hidden units at the recorded prototypes. Fit a ridge output layer."""
    def __init__(self, examples):
        self.centers = [examples[0]]
        for p in examples[1:]:
            if all(dist2(p,q) >= 16 for q in self.centers):
                self.centers.append(p)
        # A near-duplicate negative image is not evidence that a click is premature.
        n = len(self.centers)
        A = [self.hidden(x) + [1.0 if i == 0 else -0.65]
             for i, x in enumerate(self.centers)]
        for i in range(n):
            A[i][i] += 0.015
        for i in range(n):
            r = A[i]
            A[i] = [v / r[i] for v in r]
            for j in range(n):
                if j != i:
                    u = A[j][i]
                    A[j] = [a-u*b for a,b in zip(A[j], A[i])]
        self.weights = [r[-1] for r in A]

    def hidden(self, x):
        return [math.exp(-dist2(x,c)/(2*38**2)) for c in self.centers]

    def score(self, x):
        return max(0.0, min(1.0, sum(a*b for a,b in zip(self.weights, self.hidden(x)))))


def pack(b):
    return base64.b64encode(b).decode('ascii')


def unpack(s, size):
    b = base64.b64decode(s, validate=True)
    if len(b) != size:
        raise ValueError('Не совпадает размер визуального образца.')
    return b


def point(pos, size):
    return (pos[0] * W // size[0], pos[1] * H // size[1])


def detail(frame, key):
    return grid(frame, *key, 16, 10, 28, 16)


def response(frame, key):
    # Keep every pixel around the button, including one-pixel outlines and text.
    return grid(frame, *key, 32, 18, 32, 18)


def changed_pixels(before, after):
    return tuple(i for i in range(0,len(before),3)
                 if sum((before[i+j]-after[i+j])**2 for j in range(3)) >= 3*28**2)


def learn_effect(step, size, before, released, frames):
    """Keep the repeatable part of a change, ignoring hover, button-down and brief flashes."""
    step['hold']=round(min(.18,max(.065,released-step['t'])),4)
    sample=[(t,f) for t,f in frames if .08<=t-released<=1.05]
    if len(sample)<2:
        return
    if 'side_panel' in step:
        key=point(step['pos'],size)
        previous=None
        for t,frame in sample:
            panel=side_panel(frame,key,after=True)
            if (panel and panel==previous and t-released>=.16
                    and side_changed(step['side_panel'],panel)):
                step['side_after']=panel
                break
            previous=panel
    fields=['pos']
    if step['watch']!=step['pos']:
        fields.append('watch')
    for zone in fields:
        key=point(step[zone],size)
        original=response(before,key)
        for n,(t,frame) in enumerate(sample):
            if t-released<.16:
                continue
            previous=next((f for ts,f in reversed(sample[:n]) if t-ts>=.06),None)
            if previous is None:
                continue
            now=response(frame,key)
            earlier=response(previous,key)
            pixels=changed_pixels(original,now)
            if len(pixels)<10:
                continue
            stable=[i for i in pixels if sum((now[i+k]-earlier[i+k])**2 for k in range(3))<=3*15**2]
            if len(stable)<10 or len(stable)<.70*len(pixels):
                continue
            reference=bytearray(original)
            for i in stable:
                reference[i:i+3]=now[i:i+3]
            step['effect']=dict(zone=zone,dense=True,before=pack(original),after=pack(reference),
                                delay=round(t-released,4))
            return


def menu_color(img,i):
    """Only high-contrast white text and green selection marks count."""
    b,g,r=img[i:i+3]
    if min(b,g,r)>150 and max(b,g,r)-min(b,g,r)<48:
        return 'white'
    if g>110 and g-b>80 and g-r>80:
        return 'green'
    return None


class Effect:
    """Classify a demonstrated visual transition using only its changed pixels."""
    def __init__(self,data,step,size):
        zone=data['zone']
        if zone not in ('watch','pos') or not .07<=data['delay']<=1.1:
            raise ValueError('Неверная область проверки результата.')
        self.zone=zone
        self.key=point(step[zone],size)
        self.delay=data['delay']
        self.sample=response if data.get('dense') else detail
        length=32*18*3 if self.sample is response else PATCH_SIZE
        self.before=unpack(data['before'],length)
        self.after=unpack(data['after'],length)
        self.pixels=changed_pixels(self.before,self.after)
        if len(self.pixels)<10:
            raise ValueError('Нет устойчивого образца результата.')
        # A one-pixel hover animation also changes black/white border pixels.
        # Isolate the actual color transition from those unrelated changes.
        self.highlight=[]
        if self.sample is response and zone=='pos':
            for i in self.pixels:
                old,new=menu_color(self.before,i),menu_color(self.after,i)
                if old and new and old!=new:
                    self.highlight.append((i,old))
            if len(self.highlight)<max(12,.55*len(self.pixels)):
                self.highlight.clear()

    map_selector=False

    def map_mark(self,img,color):
        # The hovered border can grow by one pixel. Compare the numeral
        # separately so a similar adjacent tile cannot authorize a press.
        if not self.map_selector:
            return False
        core=range(3*32*2,3*32*12,3)
        center=[i for i in core if 11<=i//3%32<=20]
        expected={i for i in center if menu_color(self.before,i)=='white'}
        visible={i for i in center if menu_color(img,i)==color}
        if len(expected)<7 or len(expected^visible)>2:
            return False
        marks=[menu_color(img,i) for i,old in self.highlight if old=='white']
        return (len(marks)>=24 and marks.count(color)>=.88*len(marks)
                and not any(c and c!=color for c in marks))

    def state(self,frame):
        img=self.sample(frame,self.key)
        if self.map_selector and self.map_mark(img,'green'):
            return 'after'
        votes=[0,0]
        for i in self.pixels:
            old=sum((img[i+k]-self.before[i+k])**2 for k in range(3))
            new=sum((img[i+k]-self.after[i+k])**2 for k in range(3))
            if old<.55*new and old<=3*32**2:
                votes[0]+=1
            elif new<.55*old and new<=3*32**2:
                votes[1]+=1
        if votes[1]>=.74*len(self.pixels) and (
                self.sample is detail or dist2(img,self.after)<=28**2):
            return 'after'
        if votes[0]>=.88*len(self.pixels):
            return 'before'
        if self.highlight:
            # This fallback only validates the initial selection. Keep the
            # full result check for advancing to the next action.
            correct=opposite=0
            for i,expected in self.highlight:
                actual=menu_color(img,i)
                if actual==expected:
                    correct+=1
                elif actual:
                    opposite+=1
            if correct>=.90*len(self.highlight) and opposite<=.05*len(self.highlight):
                return 'before'
        return 'unknown'


class HUD:
    """Measure only the fixed control, excluding scenery and neighbouring cards."""
    zone='pos'

    def __init__(self,effect,box,kind):
        self.key=effect.key
        self.delay=effect.delay
        self.kind=kind
        x0=max(0,min(self.key[0]-16,W-32))
        y0=max(0,min(self.key[1]-9,H-18))
        l,t,r,b=box
        self.coords=[3*i for i in range(32*18)
                     if l<=x0+i%32<r and t<=y0+i//32<b]
        self.before=self.crop(effect.before)
        self.after=self.crop(effect.after)
        self.pixels=changed_pixels(self.before,self.after)

    def crop(self,img):
        return b''.join(img[i:i+3] for i in self.coords)

    @staticmethod
    def ink(img):
        white=gold=dark=0
        for i in range(0,len(img),3):
            b,g,r=img[i:i+3]
            white+=min(b,g,r)>175 and max(b,g,r)-min(b,g,r)<40
            gold+=r>155 and g>120 and b<75 and r>=g
            dark+=max(b,g,r)<55
        return white,gold,dark

    def speed_mark(self,img):
        white,gold,dark=self.ink(img)
        if dark<45:
            return 'unknown'
        if white>=6 and not gold:
            return 'before'
        if gold>=3 and white<=2:
            return 'after'
        return 'unknown'

    def can_hover(self,frame):
        # Idle and hovered text are offset. Only permit motion at this point.
        return self.kind=='speed' and self.speed_mark(self.crop(response(frame,self.key)))!='unknown'

    def inspect(self,frame):
        img=self.crop(response(frame,self.key))
        before=dist2(img,self.before)
        after=dist2(img,self.after)
        score=math.exp(-before/(2*32**2))
        state='unknown'
        if min(before,after)<=25**2:
            old=new=0
            for i in self.pixels:
                a=sum((img[i+k]-self.before[i+k])**2 for k in range(3))
                b=sum((img[i+k]-self.after[i+k])**2 for k in range(3))
                old+=a<.55*b and a<=3*32**2
                new+=b<.55*a and b<=3*32**2
            if old>=.88*len(self.pixels) and before<after:
                state='before'
            elif new>=.74*len(self.pixels) and after<before:
                state='after'
        if self.kind=='speed' and self.speed_mark(img)!=state:
            state='unknown'
        return score,state

    def state(self,frame):
        return self.inspect(frame)[1]


def fixed_control(step,card):
    """Only specialize recorded left clicks with a known, dense visual transition."""
    e=step.effect
    if (step.button!='left' or step.watch!=step.pos or not e or
            e.zone!='pos' or e.sample is not response):
        return None
    x,y=step.anchor
    if card:
        # Interior of the selected slot. Exclude the level, money and next slot.
        control=HUD(e,(x-8,152,x+9,174),'card')
        if len(control.coords)>=120 and len(control.pixels)>=12 and max(control.before)>150:
            return control
    elif 5<=x<=19 and 136<=y<=148:
        control=HUD(e,(6,136,18,148),'speed')
        if (len(control.pixels)>=10 and control.speed_mark(control.before)=='before'
                and control.speed_mark(control.after)=='after'):
            return control
    return None


def teach(t, button, pos, size, frames, watch=None, cursors=None):
    """frames is a deque of (timestamp, pre-click frame). Save only small feature grids."""
    if not frames or t - frames[-1][0] > .25:
        raise ValueError('Нет свежего кадра. Проверь видимость игрового окна.')
    key = point(watch or pos, size)
    now = frames[-1][1]
    px = patch(now, key)
    bg = scene(now)
    # A stable frame just before the pointer entered the button is a cue to
    # move there, never permission to press. F8 indicators are independent.
    approach=None
    if cursors and key==point(pos,size):
        outside=[]
        for (_,frame),xy in zip(reversed(frames),reversed(cursors)):
            if xy is None:
                break
            x,y=point(xy,size)
            if abs(x-key[0])<=16 and abs(y-key[1])<=9:
                if outside:
                    break
                continue
            outside.append(frame)
            if len(outside)==2:
                idle=patch(outside[0],key)
                if (dist2(idle,patch(outside[1],key))<12**2 and
                        (dist2(px,idle)>8**2 or
                         dist2(detail(now,key),detail(outside[0],key))>8**2)):
                    approach=idle
                break
    # Earlier frames with a clear, stable difference provide counterexamples.
    # Ignore tiny hover variations, short transients and frames from the previous step.
    negatives = []
    older = [(s, f) for s, f in frames if .38 < t-s < 2.8]
    for j in range(len(older)-1, 0, -3):
        other = patch(older[j][1], key)
        if (dist2(px, other) > 31**2 and
                (approach is None or dist2(other,approach)>18**2) and
                dist2(other, patch(older[j-1][1], key)) < 14**2 and
                all(dist2(other, p) > 24**2 for p in negatives)):
            negatives.append(other)
            if len(negatives) == 2:
                break
    step=dict(t=round(t, 4), button=button, pos=list(pos), watch=list(watch or pos),
              bg=pack(bg), samples=[pack(v) for v in [px]+negatives])
    if approach:
        step['approach']=pack(approach)
    return step


def inside(pos, size):
    return (isinstance(pos,(tuple,list)) and len(pos) == 2 and
            all(type(n) is int and 0 <= n < s for n, s in zip(pos, size)))


# The large right-hand panel is fixed in the HUD, independently of camera pose.
# Keep compact binary glyph samples from the same 320x180 frame as the action.
SIDE_BOXES=((246,54,303,70),(246,72,309,101),(245,122,262,133))

# Small conservative title reader, not general OCR. Only a visible LVL suffix
# can confirm a purchase; unrelated prices and statistics never enter it.
LEVEL_FONT={
    'L':('100','100','100','100','111'),
    'V':('101','101','101','101','010'),
    '(':('01','10','10','10','01'),
    ')':('10','01','01','01','10'),
    '1':('010','110','010','010','111'),
    '2':('110','001','010','100','111'),
    '3':('110','001','010','001','110'),
    '4':('101','101','111','001','001'),
    '5':('111','100','110','001','110'),
    '6':('011','100','110','101','010'),
    '7':('111','001','010','010','010'),
    '8':('010','101','010','101','010'),
    '9':('010','101','011','001','110'),
}
_EXTRA_LEVEL_FONT={
    '4':(('0010','0110','1010','1111','0010'),('1001','1001','1111','0001','0001')),
    '1':(('1','1','1','1','1'),('010','110','010','010','010'),('110','010','010','010','111')),
    '2':(('0110','1001','0010','0100','1111'),('111','001','111','100','111')),
    'V':(('10001','10001','01010','01010','00100'),('10001','10001','01010','01010','00100')),
}

def ink_box(points):
    if not points:
        return frozenset()
    x=min(u for u,v in points)
    y=min(v for u,v in points)
    return frozenset((u-x,v-y) for u,v in points)

def _segments(values,gap=0):
    chunks=[]
    for value in sorted(set(values)):
        if not chunks or value-chunks[-1][-1]>gap+1:
            chunks.append([])
        chunks[-1].append(value)
    return chunks

def _glyph_dist(points,shape):
    w=max(x for x,y in points)+1
    h=max(y for x,y in points)+1
    expected={(x,y) for y,row in enumerate(shape) for x,v in enumerate(row) if v=='1'}
    gw=len(shape[0])
    actual={(x,y) for y in range(5) for x in range(gw)
            if (min(w-1,(2*x+1)*w//(2*gw)),min(h-1,(2*y+1)*h//10)) in points}
    return len(actual^expected)/max(1,len(actual|expected))

def _read_glyph(points,chars):
    if not points or max(y for x,y in points)<3:
        return None
    h=max(y for x,y in points)+1
    w=max(x for x,y in points)+1
    scores=sorted((min(_glyph_dist(points,g) for g in (LEVEL_FONT[c],)+_EXTRA_LEVEL_FONT.get(c,())),c)
                  for c in chars if (c!='1' or w/h<.79))
    if not scores or scores[0][0]>.24 or (len(scores)>1 and scores[1][0]-scores[0][0]<.06):
        return None
    return scores[0][1]

def upgrade_title(points):
    """Return (name ink, level) only for one unambiguous (LVL n) suffix."""
    rows=_segments(y for x,y in points)
    lines=[]
    for band in rows:
        if len(band)<4:
            continue
        coords={(x,y) for x,y in points if band[0]<=y<=band[-1]}
        groups=[]
        for cols in _segments((x for x,y in coords),2 if len(band)>=12 else 0):
            glyph={(x,y) for x,y in coords if cols[0]<=x<=cols[-1]}
            groups.append((glyph,ink_box(glyph)))
        if groups:
            lines.append(groups)
    interpretations=[]
    for i,line in enumerate(lines):
        # A long name can put the entire "(LVL n)" on a separate line.
        for j in range(0 if i==1 and len(lines)==2 else 1,len(line)-3):
            chars='(LVL'
            if not all(_read_glyph(line[j+k][1],c)==c for k,c in enumerate(chars)):
                continue
            suffix=line[j+4:] or (lines[i+1] if i+1<len(lines) else [])
            if len(suffix)!=2 or _read_glyph(suffix[1][1],')')!=')':
                continue
            level=_read_glyph(suffix[0][1],'123456789')
            identity=line[:j] if j else lines[i-1]
            name=ink_box(set().union(*(raw for raw,norm in identity)))
            if level and len(name)>=17:
                interpretations.append((name,int(level)))
    return interpretations[0] if len(interpretations)==1 else None

def same_upgrade_name(a,b):
    if not a or not b:
        return False
    if abs(max(x for x,y in a)-max(x for x,y in b))>1:
        return False
    if abs(max(y for x,y in a)-max(y for x,y in b))>1:
        return False
    def letters(ink):
        return [ink_box({(x,y) for x,y in ink if cols[0]<=x<=cols[-1]})
                for cols in _segments(x for x,y in ink)]
    left,right=letters(a),letters(b)
    if len(left)!=len(right):
        return False
    return all(len(x & y)>=.91*max(len(x),len(y)) for x,y in zip(left,right))


def side_title(panel):
    if not panel:
        return None
    width=SIDE_BOXES[0][2]-SIDE_BOXES[0][0]
    value=panel[0]
    return upgrade_title({(i%width,i//width) for i in range(value.bit_length()) if value>>i&1})

def same_upgrade_title(a,b,increment=0):
    return bool(a and b and b[1]==a[1]+increment and same_upgrade_name(a[0],b[0]))



def side_field(frame):
    # Fixed world thumbnail excluding panel, card row and changing money HUD.
    return grid(frame,130,82,16,10,200,92)

def same_side_field(reference,frame):
    return not reference or dist2(reference,side_field(frame))<=30**2

def side_zone(key):
    x,y=key
    return 241<=x<=264 and 118<=y<=137


def side_panel(frame,key,*,after=False):
    x,y=key
    if not side_zone(key):
        return None
    def color(x,y):
        b,g,r=frame[4*(W*y+x):4*(W*y+x)+3]
        if g>120 and max(b,r)<80:
            return 1
        if b>125 and g>75 and r<75:
            return 2
        if r>135 and max(b,g)<75:
            return 3
        return 4 if min(b,g,r)>155 else 0
    # Require the full row of controls. Never infer a price from a green unit.
    for left,c in ((242,1),(267,2),(291,3)):
        if after and c==1:
            continue
        for top in (119,135):
            if max(sum(color(u,v)==c for u in range(left+2,left+20))
                   for v in range(top-1,top+2))<14:
                return None
    if max(sum(color(u,v)==4 for u in range(248,308)) for v in range(113,117))<50:
        return None
    masks=[]
    for (x0,y0,x1,y1),colors,minimum in zip(SIDE_BOXES,((4,),(2,3),(1,)),(20,0,0 if after else 4)):
        bits=sum(1<<n for n,c in enumerate(color(u,v)
                 for v in range(y0,y1) for u in range(x0,x1)) if c in colors)
        if bits.bit_count()<minimum:
            return None
        masks.append(bits or 1)
    return tuple(masks)


def old_side_title_matches(saved,current):
    """Match the legacy unit-name area, not the level suffix or statistics."""
    if not saved or not current:
        return False
    width=SIDE_BOXES[0][2]-SIDE_BOXES[0][0]
    def name_rows(panel):
        rows=_segments(y for y in range(16) if panel[0]>>(width*y)&((1<<32)-1))
        if not rows:
            return set()
        return {(x,y-rows[0][0]) for y in rows[0] for x in range(32)
                if panel[0]>>(width*y+x)&1}
    a,b=name_rows(saved),name_rows(current)
    if min(len(a),len(b))<14 or min(len(a),len(b))<.60*max(len(a),len(b)):
        return False
    for dx in (-1,0,1):
        for dy in (-1,0,1):
            aligned={(x+dx,y+dy) for x,y in a}
            if len(aligned&b)<.65*min(len(a),len(b)):
                continue
            def neighbours(x,y,ink):
                return any((x+i,y+j) in ink for i,j in ((0,0),(-1,0),(1,0),(0,1),(0,-1)))
            if (sum(neighbours(x,y,aligned) for x,y in b)>=.86*len(b)
                    and sum(neighbours(x,y,b) for x,y in aligned)>=.80*len(aligned)):
                return True
    return False


def recorded_side_upgrade(step):
    if (step.button!='left' or step.pos!=step.watch or not side_zone(step.anchor)
            or not step.button_view):
        return False
    img=step.button_view
    rows=[sum(img[i+1]>105 and max(img[i],img[i+2])<87
              for i in range(y*48,(y+1)*48,3)) for y in range(10)]
    return max(rows)>=9 and sum(n>=3 for n in rows)>=3

def side_match(saved,current):
    return same_upgrade_title(side_title(saved),side_title(current))

def side_sample(data):
    if (not isinstance(data,(list,tuple)) or len(data)!=3
            or any(type(v)!=int or v<=0 or v.bit_length()>(x1-x0)*(y1-y0)
                   for v,(x0,y0,x1,y1) in zip(data,SIDE_BOXES))):
        raise ValueError('Неверный образец боковой панели.')
    return tuple(data)


def side_changed(saved,current):
    return same_upgrade_title(side_title(saved),side_title(current),1)

class Step:
    preview=False
    linked=False
    object_kind=None
    live_unit=None
    upgrade=None
    alternatives=()
    scene_min=SCENE_MIN
    side_reader=None
    side_chain=None
    side_hint=False

    def __init__(self, d, size):
        self.t, self.button = float(d['t']), d['button']
        self.pos, self.watch = tuple(d['pos']), tuple(d['watch'])
        if not (0 <= self.t <= MAX_TIME and self.button in LABELS and
                inside(self.pos,size) and inside(self.watch,size) and
                1 <= len(d['samples']) <= 3):
            raise ValueError('Запись содержит неверное действие.')
        self.key = point(self.watch, size)
        self.bg = unpack(d['bg'], SCENE_SIZE)
        self.net = RBF([unpack(s, PATCH_SIZE) for s in d['samples']])
        self.hold=float(d.get('hold',.075))
        if not .05<=self.hold<=.20:
            raise ValueError('Неверная длительность нажатия.')
        self.effect=Effect(d['effect'],d,size) if d.get('effect') else None
        self.anchor=point(self.pos,size)
        self.button_view=unpack(d['target_view'],PATCH_SIZE) if d.get('target_view') else None
        self.approach=unpack(d['approach'],PATCH_SIZE) if d.get('approach') else None
        self.map_view=unpack(d['map_view'],MAP_COLS*MAP_ROWS*3) if 'map_view' in d else None
        self.tracks=unpack(d['tracks'],TRACK_SIZE) if 'tracks' in d else None
        self.upgrade_button=d.get('upgrade_button') is True
        self.side_hint=recorded_side_upgrade(self)
        self.side=None
        if 'side_panel' in d:
            if self.button!='left' or self.pos!=self.watch:
                raise ValueError('Неверное действие на боковой панели.')
            self.side=side_sample(d['side_panel'])
            self.side_after=side_sample(d['side_after']) if 'side_after' in d else None
            self.object_kind='menu'
        self.portrait=unpack(d['portrait'],13*11*3) if 'portrait' in d else None
        self.slot_x=d.get('slot_x',self.anchor[0])
        if type(self.slot_x)!=int or abs(self.slot_x-self.anchor[0])>10:
            raise ValueError('Неверная позиция карточки.')
        self.spend=d.get('spend')
        if self.spend is not None and (type(self.spend)!=int or not 1<=self.spend<=99999):
            raise ValueError('Неверная сумма в записи.')

    def object_score(self,frame,at=None):
        """Check structure at the confirmed object's centre, ignoring distant scenery."""
        if not self.object_kind:
            return 0.
        at=at or self.anchor
        if self.object_kind=='unit' and self.live_unit and at==self.live_anchor:
            score=self.live_unit.score(frame)
            if score>=.82:
                return score
        if self.effect and self.effect.zone=='pos' and self.effect.sample is response:
            ref=self.effect.before
            image=response(frame,at)
            box=(10,22,3,15) if self.object_kind=='unit' else (11,27,3,12)
            stride=32
        elif self.button_view:
            ref=self.button_view
            image=detail(frame,at)
            box=(4,12,1,9) if self.object_kind=='unit' else (5,15,1,8)
            stride=16
        else:
            return 0.
        left,right,top,bottom=box
        hits=dark=light=edges=matched=0
        for y in range(top,bottom):
            for x in range(left,right):
                i=3*(y*stride+x)
                b,g,r=ref[i:i+3]
                same=abs(image[i]-b)+abs(image[i+1]-g)+abs(image[i+2]-r)<=66
                hits+=same
                dark+=same and max(b,g,r)<95
                light+=same and max(b,g,r)>145
                if x>left and sum(abs(ref[i+c]-ref[i-3+c]) for c in range(3))>100:
                    edges+=1
                    matched+=same and sum(abs(image[i-3+c]-ref[i-3+c]) for c in range(3))<=75
        if min(dark,light)<5 or edges<6 or matched<.60*edges:
            return 0.
        return hits/((right-left)*(bottom-top))

    def object_visible(self,frame,threshold):
        return (self.object_kind and self.context(frame)>=max(self.scene_min,.66)
                and self.object_score(frame)>=max(.82,threshold)
                and (not self.effect or self.effect.state(frame)=='before'
                     or self.effect.state(frame)!='after' and
                     (self.object_kind=='unit' or self.menu_state(frame) is True)))

    def menu_state(self,frame):
        """Only pixels distinguishing two recorded levels inside the popup count."""
        if not self.alternatives or not self.button_view:
            return None
        image=detail(frame,self.anchor)
        verified=False
        uncertain=False
        for other in self.alternatives:
            different=[i for i in changed_pixels(self.button_view,other)
                       if 5<=i//3%16<15 and 1<=i//48<8]
            if len(different)<5:
                continue
            good=bad=0
            for i in different:
                old=sum((image[i+k]-self.button_view[i+k])**2 for k in range(3))
                new=sum((image[i+k]-other[i+k])**2 for k in range(3))
                good+=old<new*.45 and old<3*25**2
                bad+=new<old*.45 and new<3*25**2
            if bad>=.75*len(different):
                return False
            if good<.80*len(different):
                uncertain=True
            verified=True
        return True if verified and not uncertain else None

    def inspect(self,frame,threshold):
        if self.side or (self.side_hint and not self.preview and side_panel(frame,self.anchor,after=True)):
            context=self.context(frame)
            if context<self.scene_min:
                return 0.,context,'Different scene'
            if not self.arm_side(frame):
                return 0.,context,'Upgrade control, selected unit, or level not verified'
            return 1.,context,''
        if self.upgrade and self.upgrade.sample:
            context=self.context(frame)
            if not self.upgrade.scene_ok(frame,context,self.scene_min):
                return 0.,context,'другая сцена'
            current=self.upgrade.read()
            if not current:
                return 0.,context,'панель улучшения не распознана'
            if self.pos!=self.upgrade.pos or math.dist(current[0],self.pos)>2:
                return 0.,context,'кнопка улучшения сместилась'
            if self.upgrade.same(current):
                return 1.,context,''
            return 0.,context,'Unit or level changed before upgrade'
        if isinstance(self.effect,HUD):
            score,state=self.effect.inspect(frame)
            context=self.context(frame)
            label='кнопка скорости 1×' if self.effect.kind=='speed' else 'карточка юнита'
            if context<self.scene_min:
                return score,context,'другая сцена'
            return score,context,'' if state=='before' and score>=threshold else 'не совпала '+label
        local,context=self.compare(frame)
        if self.object_kind=='menu' and self.menu_state(frame) is False:
            return local,context,'другой уровень улучшения'
        if self.object_visible(frame,threshold):
            return self.object_score(frame),context,''
        if (self.object_kind=='unit' and self.live_unit and self.anchor==self.live_anchor
                and context>=max(.64,self.scene_min) and threshold<=.82
                and (not self.effect or self.effect.state(frame)!='after')
                and (self.live_unit.turned(frame,self.anchor)
                     or self.live_unit.partial_match(frame,self.anchor))):
            return .82,context,''
        if self.linked and local<threshold and context>=.80:
            local=max(local,self.control_score(frame))
        reason=''
        if context<self.scene_min:
            reason='другая сцена'
        elif self.preview:
            if self.effect.state(frame)!='before':
                reason=getattr(self.effect,'wait_reason','жду зелёный силуэт в точке установки')
        elif local<threshold:
            reason='не совпадает область цели'
        elif self.button_view and dist2(detail(frame,self.anchor),self.button_view)>27**2:
            if not (isinstance(self.effect,Effect) and self.effect.map_selector
                    and context>=.94 and local>=.95
                    and self.effect.map_mark(response(frame,self.anchor),'white')
                    and self.effect.state(frame)=='before'):
                reason='другой вид кнопки'
        elif self.effect and self.effect.state(frame)!='before':
            reason='нет исходного состояния'
        return local,context,reason

    def control_score(self,frame):
        """Check the changing interior of a confirmed unit's control.

        A rotated floor can dominate the larger patch. Use only a dense,
        distinctive transition at this exact point. The normal scene,
        button detail, before-state and result guards still apply.
        """
        e=self.effect
        if (not isinstance(e,Effect) or e.zone!='pos' or e.sample is not response
                or e.key!=self.anchor or len(e.pixels)<48):
            return 0.
        img=response(frame,e.key)
        good=[]
        for i in e.pixels:
            before=sum((img[i+k]-e.before[i+k])**2 for k in range(3))
            after=sum((img[i+k]-e.after[i+k])**2 for k in range(3))
            if before<=3*16**2 and before<.35*after:
                good.append(i)
        if len(good)<.94*len(e.pixels):
            return 0.
        if len({i//96 for i in good})<4 or len({i//3%32 for i in good})<5:
            return 0.
        return len(good)/len(e.pixels)

    def arm_side(self,frame,*,opening=False):
        sample=side_panel(frame,self.anchor)
        if not sample:
            return None
        current=self.side_reader(frame,self.anchor) if self.side_reader else side_title(sample)
        if not current:
            return None
        if self.side_chain is not None:
            # Attach to the known preceding field selection, never an old
            # sample of sparse downscaled letters or the changing stats.
            if opening:
                return current if (self.side_chain[0] is None and
                                   old_side_title_matches(self.side,sample)) else None
            return current if (same_upgrade_title(self.side_chain[0],current) and
                               same_side_field(self.side_chain[1],frame)) else None
        if self.side:
            expected=side_title(self.side)
            if expected and not same_upgrade_title(expected,current):
                return None
            if not expected and not old_side_title_matches(self.side,sample):
                return None
        return current

    def eligible(self,frame,threshold):
        return not self.inspect(frame,threshold)[2]

    def can_hover(self,frame):
        if isinstance(self.effect,HUD):
            return self.context(frame)>=self.scene_min and self.effect.can_hover(frame)
        return (self.approach is not None and
                dist2(self.approach,patch(frame,self.key))<=18**2 and
                self.compare(frame)[1]>=self.scene_min)

    def can_probe(self,frame,threshold):
        """A missing idle sample must not require hover before moving the mouse."""
        if (self.preview or isinstance(self.effect,HUD) or self.watch!=self.pos or not self.button_view or
                not self.effect or self.effect.zone!='pos'):
            return False
        local,context=self.compare(frame)
        return (context>=max(.80,self.scene_min) and local>=max(.85,threshold) and
                self.effect.state(frame)!='after')

    @property
    def conditional(self):
        return self.effect is not None and len(self.net.centers)>1

    def compare(self, frame):
        local = self.net.score(patch(frame, self.key))
        return local, self.context(frame)

    def context(self,frame):
        live=scene(frame)
        error=dist2(self.bg,live)
        if hasattr(self,'alternate_bg'):
            error=min(error,dist2(self.alternate_bg,live))
        return math.exp(-error/(2*53**2))


class Profile:
    def __init__(self, doc):
        self.version=doc['version']
        if self.version not in (1,2) or doc['target'] not in ('practice','roblox'):
            raise ValueError('Неизвестный формат записи.')
        self.size = tuple(doc['size'])
        if len(self.size)!=2 or not all(type(v) is int and 100 <= v <= 16384 for v in self.size):
            raise ValueError('Неверные размеры игрового поля.')
        if not 1 <= len(doc['steps']) <= LIMIT:
            raise ValueError('Неверная длина записи.')
        self.target = doc['target']
        self.steps = [Step(s,self.size) for s in doc['steps']]
        if self.target=='roblox' and len(self.steps)>=3:
            first,second=self.steps[:2]
            if (first.button==second.button=='left' and first.pos==first.watch
                    and first.anchor[1]<100 and second.anchor[0]>first.anchor[0]+30
                    and first.effect and first.effect.highlight and second.effect
                    and second.effect.highlight and any(s.map_view for s in self.steps)):
                first.effect.map_selector=True
        self.verified=sum(s.effect is not None for s in self.steps)
        if any(b.t < a.t for a,b in zip(self.steps,self.steps[1:])):
            raise ValueError('Неверная последовательность времени.')
        self.name = str(doc['name'])[:64]
        self.start_view = unpack(doc['start_view'], START_SIZE) if 'start_view' in doc else None
        if self.start_view is not None and not doc.get('end'):
            raise ValueError('Нет образца финального экрана. Дождись результата перед сохранением.')
        self.victory = None
        if doc.get('end'):
            self.victory = unpack(doc['end'], SCENE_SIZE)
        self.end_time = float(doc.get('end_time',self.steps[-1].t))
        if not self.steps[-1].t <= self.end_time <= MAX_TIME+2:
            raise ValueError('Неверное время окончания.')
        import map_calibration
        self.calibration=map_calibration.embedded(doc,self)
        self.auto_calibration=self.calibration is not None

    def matches_end(self, frame):
        return self.victory is not None and dist2(self.victory,scene(frame)) < 30**2


class Policy:
    """Bounded choice among independent, visibly enabled actions. Never invent coordinates."""
    def __init__(self, profile,threshold):
        self.p=profile
        self.threshold=threshold
        self.pending=list(range(len(profile.steps)))

    def choices(self):
        if getattr(self.p,'map_actions',False):
            yield self.pending[0]
            return
        seen=[]
        for index in self.pending[:4]:
            step=self.p.steps[index]
            if seen and not step.conditional:
                break
            if any(abs(x-step.anchor[0])<27 and abs(y-step.anchor[1])<17 for x,y in seen):
                break
            yield index
            if not step.conditional:
                break
            seen.append(step.anchor)

    def choose(self,frame):
        available=[]
        for i in self.choices():
            action=self.p.steps[i]
            if action.eligible(frame,self.threshold):
                available.append(i)
        if self.pending and self.p.steps[self.pending[0]].can_hover(frame):
            return self.pending[0] if not available or available==[self.pending[0]] else None
        if len(available)==1:
            return available[0]
        if not available and self.pending and self.p.target=='roblox':
            first=self.pending[0]
            if self.p.steps[first].can_probe(frame,self.threshold):
                return first
        return None


class Gate:
    """Minimum recorded gaps, without unbounded drift, and a fresh visual check per step."""
    def __init__(self, profile, threshold=.72):
        self.p = profile
        self.threshold = threshold
        self.index = 0
        self.streak = 0
        self.last = -100.
        self.lag = 0.
        self.first_match = None

    @property
    def done(self):
        return self.index == len(self.p.steps)

    @property
    def step(self):
        return self.p.steps[self.index]

    @property
    def due(self):
        return max(self.step.t + self.lag, self.last + .085)

    def check(self, t, frame):
        if t > self.due + TIMEOUT:
            raise TimeoutError('Шаг %d. Нужная картинка не появилась за %d с. Клик отменён.' %
                               (self.index+1,TIMEOUT))
        local, context, self.reason = self.step.inspect(frame,self.threshold)
        if not self.reason:
            if self.first_match is None:
                self.first_match = t
            self.streak += 1
        else:
            self.streak = 0
            self.first_match = None
        ready = (t >= self.due and self.streak >= 2 and t-self.first_match >= .012)
        return ready, local, context

    def advance(self, t):
        late = t-self.due
        if late > .12:
            self.lag += late
        self.index += 1
        self.streak = 0
        self.first_match = None
        self.last = t


def read(path):
    if path.stat().st_size > MAX_FILE_SIZE:
        raise ValueError('Слишком большой файл записи.')
    raw=path.read_bytes()
    result=Profile(json.loads(raw.decode('utf-8')))
    import map_calibration
    manual=map_calibration.load(path,map_calibration.route_id(raw),result)
    if manual is not None:
        result.calibration=manual
        result.auto_calibration=False
    return result


def save(folder, doc):
    Profile(doc)
    data=json.dumps(doc,ensure_ascii=False,separators=(',',':')).encode('utf-8')
    if len(data)>MAX_FILE_SIZE:
        raise ValueError('Слишком большой файл записи.')
    folder.mkdir(parents=True,exist_ok=True)
    stamp=time.time_ns()
    while True:
        dst=folder/('run-%d.json' % stamp)
        tmp=dst.with_suffix('.tmp')
        stamp+=1
        if dst.exists():
            continue
        try:
            stream=tmp.open('xb')
        except FileExistsError:
            continue
        try:
            with stream:
                stream.write(data)
            # Windows rename fails if another writer has claimed this name.
            tmp.rename(dst)
            return dst
        except FileExistsError:
            tmp.unlink(missing_ok=True)
        except OSError:
            tmp.unlink(missing_ok=True)
            raise
