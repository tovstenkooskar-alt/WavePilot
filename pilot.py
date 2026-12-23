"""WavePilot. Offline, per-action visual models and a monotonic playback clock."""
import base64
import json
import math
import time

W, H = 320, 180
LIMIT = 1500
MAX_TIME = 3600
TIMEOUT = 18.0
SCENE_SIZE = 18 * 10 * 3
PATCH_SIZE = 16 * 10 * 3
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


def changed_pixels(before, after):
    return tuple(i for i in range(0,len(before),3)
                 if sum((before[i+j]-after[i+j])**2 for j in range(3)) >= 3*28**2)


def learn_effect(step, size, before, released, frames):
    """Keep the repeatable part of a change, ignoring hover, button-down and brief flashes."""
    step['hold']=round(min(.18,max(.065,released-step['t'])),4)
    sample=[(t,f) for t,f in frames if .08<=t-released<=1.05]
    if len(sample)<2:
        return
    fields=['pos']
    if step['watch']!=step['pos']:
        fields.append('watch')
    for zone in fields:
        key=point(step[zone],size)
        original=detail(before,key)
        for n,(t,frame) in enumerate(sample):
            if t-released<.16:
                continue
            previous=next((f for ts,f in reversed(sample[:n]) if t-ts>=.06),None)
            if previous is None:
                continue
            now=detail(frame,key)
            earlier=detail(previous,key)
            pixels=changed_pixels(original,now)
            if len(pixels)<10:
                continue
            stable=[i for i in pixels if sum((now[i+k]-earlier[i+k])**2 for k in range(3))<=3*15**2]
            if len(stable)<10 or len(stable)<.70*len(pixels):
                continue
            reference=bytearray(original)
            for i in stable:
                reference[i:i+3]=now[i:i+3]
            step['effect']=dict(zone=zone,before=pack(original),after=pack(reference),
                                delay=round(t-released,4))
            return


class Effect:
    """Classify a demonstrated visual transition using only its changed pixels."""
    def __init__(self,data,step,size):
        zone=data['zone']
        if zone not in ('watch','pos') or not .07<=data['delay']<=1.1:
            raise ValueError('Неверная область проверки результата.')
        self.zone=zone
        self.key=point(step[zone],size)
        self.delay=data['delay']
        self.before=unpack(data['before'],PATCH_SIZE)
        self.after=unpack(data['after'],PATCH_SIZE)
        self.pixels=changed_pixels(self.before,self.after)
        if len(self.pixels)<10:
            raise ValueError('Нет устойчивого образца результата.')

    def state(self,frame):
        img=detail(frame,self.key)
        votes=[0,0]
        for i in self.pixels:
            old=sum((img[i+k]-self.before[i+k])**2 for k in range(3))
            new=sum((img[i+k]-self.after[i+k])**2 for k in range(3))
            if old<.55*new and old<=3*32**2:
                votes[0]+=1
            elif new<.55*old and new<=3*32**2:
                votes[1]+=1
        if votes[1]>=.74*len(self.pixels):
            return 'after'
        if votes[0]>=.88*len(self.pixels):
            return 'before'
        return 'unknown'


def teach(t, button, pos, size, frames, watch=None):
    """frames is a deque of (timestamp, pre-click frame). Save only small feature grids."""
    if not frames or t - frames[-1][0] > .25:
        raise ValueError('Нет свежего кадра. Проверь видимость игрового окна.')
    key = point(watch or pos, size)
    now = frames[-1][1]
    px = patch(now, key)
    bg = scene(now)
    # Earlier frames with a clear, stable difference provide counterexamples.
    # Ignore tiny hover variations, short transients and frames from the previous step.
    negatives = []
    older = [(s, f) for s, f in frames if .38 < t-s < 2.8]
    for j in range(len(older)-1, 0, -3):
        other = patch(older[j][1], key)
        if (dist2(px, other) > 31**2 and
                dist2(other, patch(older[j-1][1], key)) < 14**2 and
                all(dist2(other, p) > 24**2 for p in negatives)):
            negatives.append(other)
            if len(negatives) == 2:
                break
    return dict(t=round(t, 4), button=button, pos=list(pos), watch=list(watch or pos),
                bg=pack(bg), samples=[pack(v) for v in [px]+negatives])


def inside(pos, size):
    return (isinstance(pos,(tuple,list)) and len(pos) == 2 and
            all(type(n) is int and 0 <= n < s for n, s in zip(pos, size)))


class Step:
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

    def eligible(self,frame,threshold):
        local,context=self.compare(frame)
        if local<threshold or context<.53:
            return False
        if self.button_view and dist2(detail(frame,self.anchor),self.button_view)>27**2:
            return False
        return not self.effect or self.effect.state(frame)=='before'

    @property
    def conditional(self):
        return self.effect is not None and len(self.net.centers)>1

    def compare(self, frame):
        local = self.net.score(patch(frame, self.key))
        context = math.exp(-dist2(self.bg,scene(frame))/(2*53**2))
        return local, context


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
        self.verified=sum(s.effect is not None for s in self.steps)
        if any(b.t < a.t for a,b in zip(self.steps,self.steps[1:])):
            raise ValueError('Неверная последовательность времени.')
        self.name = str(doc['name'])[:64]
        self.victory = None
        if doc.get('end'):
            self.victory = unpack(doc['end'], SCENE_SIZE)
        self.end_time = float(doc.get('end_time',self.steps[-1].t))
        if not self.steps[-1].t <= self.end_time <= MAX_TIME+2:
            raise ValueError('Неверное время окончания.')

    def matches_end(self, frame):
        return self.victory is not None and dist2(self.victory,scene(frame)) < 30**2


class Policy:
    """Bounded choice among independent, visibly enabled actions. Never invent coordinates."""
    def __init__(self, profile,threshold):
        self.p=profile
        self.threshold=threshold
        self.pending=list(range(len(profile.steps)))

    def choices(self):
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
        if len(available)==1:
            return available[0]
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
        local, context = self.step.compare(frame)
        if local >= self.threshold and context >= .53:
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
    if path.stat().st_size > 12000000:
        raise ValueError('Слишком большой файл записи.')
    return Profile(json.loads(path.read_text(encoding='utf-8')))


def save(folder, doc):
    Profile(doc)
    folder.mkdir(parents=True,exist_ok=True)
    dst = folder / ('run-%d.json' % time.time_ns())
    tmp = dst.with_suffix('.tmp')
    tmp.write_text(json.dumps(doc,ensure_ascii=False,separators=(',',':')),encoding='utf-8')
    tmp.replace(dst)
    return dst
