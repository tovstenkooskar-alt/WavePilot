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

    def compare(self, frame):
        local = self.net.score(patch(frame, self.key))
        context = math.exp(-dist2(self.bg,scene(frame))/(2*53**2))
        return local, context


class Profile:
    def __init__(self, doc):
        if doc['version'] != 1 or doc['target'] not in ('practice','roblox'):
            raise ValueError('Неизвестный формат записи.')
        self.size = tuple(doc['size'])
        if len(self.size)!=2 or not all(type(v) is int and 100 <= v <= 16384 for v in self.size):
            raise ValueError('Неверные размеры игрового поля.')
        if not 1 <= len(doc['steps']) <= LIMIT:
            raise ValueError('Неверная длина записи.')
        self.target = doc['target']
        self.steps = [Step(s,self.size) for s in doc['steps']]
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
    if path.stat().st_size > 6000000:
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
