"""Single-match controller. No saved demonstration or map is required."""
from types import SimpleNamespace
import cardhud
import battlehud
import mapmenu
import endless
import director as d
import pilot as p
import placement as m
import winpilot as w

def discover(capture,guard=lambda:None):
    """Find the centers of the bottom price borders before reading the digits."""
    width,height=capture.target.size
    h=min(180,round(height*.123))
    start=round(width*.1)
    end=width-start
    tiles=[]
    for x in range(start,end,320):
        guard()
        tw=min(320,end-x)
        tiles.append((tw,capture.region(x,height-h,tw,h)))
    centers=[]
    for y in range(h-2,0,-2):
        line=b''.join(data[y*tw*4:(y+1)*tw*4] for tw,data in tiles)
        green=[i for i in range(len(line)//4) if line[4*i+1]>105 and
               line[4*i+1]>max(line[4*i],line[4*i+2])+60]
        groups=[]
        for x in green:
            if not groups or x-groups[-1][-1]>max(2,width*.004):groups.append([])
            groups[-1].append(x)
        for group in groups:
            span=group[-1]+1-group[0]
            if not .026*width<=span<=.069*width or len(group)<.73*span:continue
            u=round((start+(group[0]+group[-1])/2)*320/width)
            if not any(abs(v-u)<6 for v in centers):centers.append(u)
    cards={}
    for x in sorted(centers):
        guard()
        price=cardhud.read(capture,(x,161))
        if price and all(abs(x-u)>10 for u in cards):cards[x]=price
    return cards

def consensus(first,second):
    return {a:price for a,price in first.items()
            if any(abs(a-b)<=2 and price==v for b,v in second.items())}

def action(q,size):
    pos=tuple(round((v+.5)*n/t) for v,n,t in zip(q,size,(320,180)))
    return SimpleNamespace(pos=pos,watch=pos,anchor=q,key=q,effect=None,button='left',
                           hold=.068,tracks=None,spend=None)

def pick(cards,cash,history,skip):
    if cash is None:return None
    available=[x for x,c in cards.items() if c<=cash and x not in skip]
    if not available:return None
    # Prefer strong affordable openings, then diversify across available slots.
    return max(available,key=lambda x:(cards[x]/(1+history.count(x)),cards[x],-x))

class Control:
    def __init__(self,game,card):
        self.game,self.card=game,card
    def inspect(self,f):
        g=self.game
        price=cardhud.read(g.capture,self.card.anchor)
        valid=price==self.card.spend and g.board(f)
        if valid and hasattr(self.card,'source_card'):
            import unitmemory
            x=self.card.anchor[0]
            valid=unitmemory.identify(self.card.source_card,f,[x])==x
        return (1,'before') if valid else (0,'unknown')
    def state(self,f):
        g=self.game
        if g.pending and g.pos:
            q=p.point(g.pos,g.target.size)
            if 35<q[1]<131 and g.preview(f,g.pending[1],q):return 'after'
            # The selected slot and a red invalid preview also indicate
            # that preview mode is still active, but cannot authorize a press.
            if 35<q[1]<131:
                patch=p.response(f,q)
                if sum(patch[j+2]>110 and max(patch[j],patch[j+1])<.32*patch[j+2]
                       for y in range(3,10) for x in range(13,20) for j in [3*(y*32+x)])>=6:
                    return 'after'
                if p.dist2(p.response(g.pending[1],self.card.anchor),p.response(f,self.card.anchor))>25**2:
                    return 'after' 
        return 'unknown'

class Game(d.Match):
    def __init__(self,target,cap,halt,report,delay,turn,unlimited,monitor):
        super().__init__(SimpleNamespace(steps=[]),[],target,cap.grab,halt,report,.72,delay,turn,unlimited,monitor)
        self.capture=cap
        self.cooperative=False
        self.resuming=False
        self.menu_after=0
        self.route=None
        self.voted=None
        self.board_since=None
        self.ring=None
        self.cards={}
        self.history=[]
        self.skip={}
        self.current=None
        self.next_scan=0
        self.next_boost=0
        self.wide=False
        self.stalled_since={}
        self.expanded_targets=set()
        self.boost_until=0
        self.balance_misses=0
        self.saving_since=None
        self.rejects=0

    def idle(self,seconds):
        # Only idle polling can be shortened. Never shorten input dwell,
        # camera settling, confirmation frames or payment reconciliation.
        self.halt.wait(min(seconds,.09) if self.cooperative else seconds)

    def card_control(self,card):return Control(self,card)

    def board(self,f):
        if not self.cards:return False
        # The price row persists during aiming and changes with the camera only
        # when the actual HUD disappears. Never use scenery alone as a card.
        for x in self.cards:
            count=0
            for y in range(163,180):
                for u in range(max(0,x-10),min(320,x+11)):
                    i=4*(320*y+u)
                    if m.green(f,i):
                        count+=1
                        if count>=5:return True
        return False

    def scan(self):
        def guard():w.guard(self.target,self.halt,self.pos)
        first=discover(self.capture,guard)
        self.frame(.12)
        second=discover(self.capture,guard)
        found=consensus(first,second)
        self.next_scan=w.clock()+8
        if found!=self.cards:
            self.report('log','Карточки HUD · '+', '.join('%d → $%d'%v for v in found.items()))
        self.cards=found

    def plan(self,x,f):
        occupied=[*self.units.values(),*self.unverified.values()]
        ranked=([(1,q) for q in endless.sites(self)] if self.ring
                else d.strongholds(self.layout or set(),occupied))
        if ranked:
            origin=ranked[0][1]
        else:
            if not self.ring:self.layout=d.road_map(f)
            elif occupied and not self.wide:
                self.wide=True
                self.inner=endless.inner_sites(self.exit_gate,self.exit_direction,self.layout,f,150)
            if not occupied:self.surveyed=False
            self.report('status','Не вижу подходящего места у дороги. Проверяю поле заново.')
            self.idle(.45)
            if occupied and w.clock()>=self.next_boost:
                self.next_boost=w.clock()+5
                self.extras(w.balance(self.grab),all_full=True)
            return
        card=action((x,161),self.target.size)
        card.spend=self.cards[x]
        self.steps.extend((card,action(origin,self.target.size)))
        self.current=len(self.steps)-1
        self.prices[self.current]=card.spend
        self.buy_indices.append(self.current)
        self.report('status','Без записи · карточка $%d · ищу место'%card.spend)

    def redirect(self,i,slot,f):
        if self.receipt is not None:return False
        now=w.clock()
        elapsed=now-self.stalled_since.setdefault(slot,now)
        if self.ring and not self.wide and (elapsed>=15 or self.attempt.get(i,0)>=24):
            self.wide=True
            base=self.pending[1] if self.pending else f
            self.inner=endless.inner_sites(self.exit_gate,self.exit_direction,self.layout,base,150)
            self.candidates=endless.sites(self)
            self.attempt[i]=0
            self.report('log','Расширяю поиск вдоль соседних веток · точек %d'%len(self.candidates))
        if elapsed<60:return False
        if self.pending:
            card=self.steps[i-1]
            control=self.card_control(card)
            if not self.board(f) or p.side_panel(f,(253,128),after=True):return False
            if m.placement_label(f) or control.state(f)=='after':
                self.aim(card)
                if not control.inspect(self.frame(.12))[0]:return False
                self.press(card)
            self.aim(action((160,84),self.target.size))
            for delay in (.2,.12):
                fresh=self.frame(delay)
                if not self.board(fresh) or m.placement_label(fresh) or control.state(fresh)=='after':
                    return False
            self.pending=None
        self.stalled_since.pop(slot,None)
        self.skip[slot]=now+12
        self.current=None
        self.saving_since=None
        self.rejects=0
        self.boost_until=now+12
        self.report('log','Минута без установки. Проверяю прокачку других юнитов.')
        if not self.units and not self.unverified and self.turn:
            self.surveyed=False
            self.ring=None
            self.zoomed=False
            self.wide=False
        return True

    def cycle(self):
        f=self.frame(.12)
        if self.route==endless.MODE:
            if endless.waiting(f):
                self.board_since=None
                if endless.menu(f):
                    if self.surveyed:raise NewRound()
                    endless.vote(self,f)
                self.idle(.3)
                return
        elif self.route and mapmenu.menu_hint(f) and mapmenu.inspect(self.reader.grab(),self.route):
            if self.surveyed:raise NewRound()
            self.report('status','Без записи · выбор %d.%d'%self.route)
            if self.cooperative:
                if w.clock()>=self.menu_after:
                    mapmenu.navigate(self,self.reader,self.route)
                    self.menu_after=w.clock()+1.1
                else:self.halt.wait(.16)
            elif mapmenu.navigate(self,self.reader,self.route):self.halt.wait(1.3)
            else:self.idle(.35)
            return
        if self.resuming:
            self.resuming=False
            if self.pending and self.receipt is None:
                # The game can cancel a selection on blur. Require a live
                # selection again. Do not lose an outstanding payment check.
                card=self.steps[self.pending[0]-1]
                control=self.card_control(card)
                def selected(img):
                    return self.board(img) and (m.placement_label(img) or control.state(img)=='after')
                if not selected(f) and not selected(self.frame(.12)):
                    self.pending=None
                    self.current=None
                    self.next_scan=0
                    self.report('log','После смены окна выбор карточки пропал. Проверяю HUD заново.')
                    return
        if self.current is not None:
            if not self.surveyed and not self.pending:
                self.current=None
                return
            i=self.current
            slot=self.steps[i-1].anchor[0]
            if self.redirect(i,slot,f):return
            if self.pending is None:
                cash=w.balance(self.grab)
                if cash is None or cash<self.prices[i]:
                    self.current=None
                    return
            if self.buy(i):
                self.stalled_since.clear()
                self.wide=False
                self.history.append(slot)
                self.saving_since=None
                self.current=None
                self.rejects=0
                self.next_boost=w.clock()+2
            elif self.limit_hit:
                self.stalled_since.pop(slot,None)
                self.current=None
                self.saving_since=None
                self.rejects=0
                self.next_scan=0
            elif not self.pending:
                self.rejects+=1
                if self.rejects>=3:
                    self.skip[slot]=w.clock()+12
                    self.current=None
                    self.rejects=0
                    self.next_scan=0
                self.idle(.3)
            elif not self.unlimited and self.attempt.get(i,0)>=36 and not self.receipt:
                raise RuntimeError('Не найдено место. Включите расстановку без тайм-аута.')
            return
        if not self.cards or w.clock()>=self.next_scan:self.scan()
        if not self.cards or not self.board(f):
            self.report('status','Жду нижние карточки с ценами. Открой уровень. End — стоп.')
            self.idle(.65)
            return
        if p.side_panel(f,(253,128),after=True):
            if not self.steps:
                self.report('status','Закрой панель юнита для старта. End — стоп.')
                self.idle(.45)
                return
            self.close()
            return
        if not self.steps and self.manual_preview(f):
            self.report('status','Вижу активный силуэт. Ожидаю завершения ручной установки.')
            self.idle(.6)
            return
        if not self.surveyed:
            if self.route==endless.MODE:
                if self.board_since is None:self.board_since=w.clock()
                if w.clock()-self.board_since < (.8 if self.voted else 2.5):
                    self.report('status','Жду завершения голосования перед обзором.')
                    self.idle(.2)
                    return
                f=self.frame(.12)
                if endless.waiting(f) or not self.board(f):return
                if self.voted:
                    try:endless.advance(self.voted,getattr(self,'vote_file',None))
                    except OSError:self.report('log','Не удалось сохранить следующий голос.')
                    self.voted=None
                if not endless.scout(self,f):return
            elif not self.scout(f):return
            self.next_scan=0
            return
        cash=w.balance(self.grab)
        if cash is None:
            self.balance_misses+=1
            self.report('status','Карточки найдены (%d). Перепроверяю сумму под полосой здоровья. End — стоп.'%len(self.cards))
            if (self.balance_misses>=5 and self.turn and not self.units and not self.unverified
                    and not self.pending and not self.receipt and isinstance(self.capture,w.Capture)):
                self.balance_misses=0
                self.aim(action((160,84),self.target.size))
                fresh=self.frame(.12)
                if self.board(fresh) and not endless.waiting(fresh) and not p.side_panel(fresh,(253,128),after=True):
                    self.report('log','Сумма не читается. Меняю фон под балансом и заново проверяю дорогу.')
                    self.surveyed=False
                    self.ring=None
                    self.layout=None
                    self.rejected.clear()
                    w.adjust_view(self.target,self.halt,self.pos,dx=64)
            self.idle(.35)
            return
        self.balance_misses=0
        if self.units or self.unverified or self.route!=endless.MODE:battlehud.change(self)
        now=w.clock()
        if now<self.boost_until and (self.units or self.unverified):
            if not self.extras(cash,all_full=True):self.idle(.4)
            return
        full={x for x in self.cards if self.capped(x)}
        available={x:c for x,c in self.cards.items() if x not in full}
        if not available:
            self.report('status','Все карточки достигли лимита · проверяю прокачку.')
            if not self.extras(cash,all_full=True):self.idle(.55)
            return
        slot=pick(available,cash,self.history,{x for x,t in self.skip.items() if t>now})
        if slot is None and (full or self.units or self.unverified):
            # Even a card more expensive than the current balance can be
            # full. Hover without purchasing before deciding to save up.
            for x in available:
                if self.probe_due.get(x,0)<=now and hasattr(self.capture,'region'):
                    if self.at_limit(action((x,161),self.target.size)):return
                    break
        count=len(self.units)+len(self.unverified)
        if count>=3 and now>=self.next_boost and (count>=6 or cash>=max(self.cards.values())):
            self.next_boost=now+5
            if self.extras(cash):return
        # Give a more expensive unused slot a chance instead of buying
        # the cheapest unit every time the displayed balance ticks up.
        if count>=2 and slot is not None and slot in self.history:
            new=[price for x,price in available.items() if x not in self.history
                 and price>cash and self.skip.get(x,0)<=now]
            if new:
                if self.saving_since is None:self.saving_since=now
                if now-self.saving_since<min(30,8+count*4):
                    self.report('status','Без записи · коплю на новую карточку $%d · баланс $%d'%(min(new),cash))
                    self.idle(.45)
                    return
        if slot is None:
            self.report('status','Без записи · баланс $%d · жду доступную карточку'%cash)
            self.idle(.52)
            return
        self.plan(slot,f)

    def run(self):
        while True:
            try:self.cycle()
            except w.FocusLost:
                w.wait_focus(self.target,self.halt,self.report)
                self.pos=None
                self.next_scan=0

class Finished(Exception):pass
class NewRound(Exception):pass

def play(target,cap,halt,report,delay,turn,unlimited,route=None,repeat_loss=False,repeat_win=False):
    if target.kind!='roblox':raise ValueError('Открой уровень в Roblox.')
    reader=w.Capture(target,1280,720)
    due=0
    totals={"win":0,"loss":0}
    def monitor():
        nonlocal due
        if w.clock()<due:return
        due=w.clock()+.55
        result=w.read_result(reader,target.size)
        if result:
            halt.wait(.18)
            w.guard(target,halt)
            again=w.read_result(reader,target.size)
            if again and again[0]==result[0]:
                name='Победа' if result[0]=='win' else 'Поражение'
                report('status','Итог матча · '+name)
                raise Finished(result[0])
    enabled={k for k,on in (('loss',repeat_loss),('win',repeat_win)) if on and route}
    try:
        while True:
            game=Game(target,cap,halt,report,delay,turn,unlimited,monitor)
            game.route,game.reader=route,reader
            due=0
            try:
                report('log','Автономно · '+('бесконечный режим' if route==endless.MODE else '%d.%d'%route if route else 'открытый уровень'))
                game.run()
            except NewRound:
                report('log','Возврат в меню. Заново проверяю карту.')
            except Finished as result:
                outcome=str(result)
                name='Победа' if outcome=='win' else 'Поражение'
                totals[outcome]+=1
                summary='%s · побед %d · поражений %d'%(name,totals['win'],totals['loss'])
                report('log',summary)
                if outcome not in enabled:return summary
                report('status',summary+' · жду YES. End — стоп.')
                finished=w.await_retry(target,cap.grab,halt,report,None,.72,
                      lambda:w.read_result(reader,target.size),enabled,expected=outcome)
                if finished:return finished
    finally:
        reader.close()
