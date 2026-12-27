#include "learning.hpp"
#include "digits.hpp"
#include "strategy.hpp"
#include "geometry.hpp"
#include "observation.hpp"
#include "actions.hpp"
#include <QTemporaryDir>
#include "pilot.hpp"
#include "stability.hpp"
#include <fstream>
#include <sstream>
#include <future>
#include <numeric>
namespace wp {
namespace {
struct Unit{
    P base;
    int slot=0,level=0,miss=0,price=0;
    double next=0,priceUntil=0;
    bool maximum=false,verifiedPanel=false;
    int offset=0,lastVisit=0,noOffer=0;
    // A failed blind purchase is not a quote. Retry on income or timeout.
    int failedCash=-1,blindMiss=0;
    double retryAt=0;
    bool waiting(int cash,double t)const{
        return failedCash>=0&&t<retryAt&&cash<failedCash+std::max(250,failedCash/2);
    }
    void deferBlind(int cash,double t){
        failedCash=cash;blindMiss=std::min(4,blindMiss+1);
        retryAt=t+std::min(45,4<<blindMiss);
    }
    void clearBlind(){failedCash=-1;blindMiss=0;retryAt=0;}
    Mat title{};
    Unit(P position,int card=0):base(position),slot(card){}
    bool identifies(const Panel& panel)const{
        if(title.empty()||panel.name.empty()||!cv::countNonZero(panel.name))return true;
        Mat scaledName,diff;
        cv::resize(panel.name,scaledName,title.size(),0,0,cv::INTER_NEAREST);
        cv::bitwise_xor(title,scaledName,diff);
        return cv::countNonZero(diff)<.45*std::max(1,cv::countNonZero(title));
    }
};
struct Slot{
    int made=0,limit=-1,miss=0;
    double next=0;
    bool full()const{return limit>0&&made>=limit;}
    void update(Counter c){if(c.limit>0){limit=c.limit;made=c.count;}}
};
int choose(const vector<Card>& deck,int cash,const std::map<int,Slot>& slots,double time){
    double best=-1;int index=-1;
    for(int i=0;i<int(deck.size());i++){
        auto item=deck[i];
        if(item.cost<=0||item.cost>cash)continue;
        auto it=slots.find(item.x);Slot s=it==slots.end()?Slot{}:it->second;
        if(s.full()||s.next>time)continue;
        double merit=double(item.cost)/(1+s.made+s.miss*2);
        if(merit>best){best=merit;index=i;}
    }
    return index;
}
struct Record{
    bool nice=false,awaiting=false;
    int wins=0,losses=0,steps=0;
    string pose;
    vector<P> spots;
    std::filesystem::path file;
    void read(){
        if(file.empty())return;
        std::ifstream in(file);
        if(!(in>>nice>>wins>>losses>>steps>>pose))return;
        P p;
        while(spots.size()<64&&in>>p.x>>p.y){if(p.x==-1&&p.y==1)awaiting=true;else if(p.x>0&&p.x<320&&p.y>0&&p.y<180)spots.push_back(p);}
    }
    void save(){
        if(file.empty())return;
        std::filesystem::create_directories(file.parent_path());
        std::ofstream out(file,std::ios::trunc);
        out<<nice<<" "<<wins<<" "<<losses<<" "<<steps<<" "<<(pose.empty()?"-":pose)<<"\n";
        if(awaiting)out<<"-1 1\n";
        for(auto p:spots)out<<p.x<<" "<<p.y<<"\n";
    }
};
struct Session{
    IO& io;Job job;Logger logger;Inference* model;
    Record memory;
    ViewBook book;
    Recovery recovery;
    Geometry geometry;
    bool fromMemory=false;
    int lostUnits=0;
    double lastReframe=-100;
    void detachView(){
        lostUnits=0;
        for(const auto& item:slots)lostUnits+=item.second.made;
        owned.clear();units.clear();lastScan=0;geometry={};fromMemory=false;
        panelIndex=awaitPanel=-1;chain=false;lockedRoad.release();lastLock=0;
    }
    void failedBuild(Card card,P site,double timeout){
        auto& slot=slots[card.x];
        slot.miss=std::min(16,slot.miss+1);
        slot.next=now()+std::min(8.,1.+slot.miss);
        recovery.failed();buildNext=false;
        if(site.x)reject(site,timeout);
    }
    ButtonGuard mapClick;
    bool shared=false,chain=false;
    int imageIndex=0,unreadable=0;
    double lastImage=-100;
    void failure(const string& why,const Mat& f){
        report(why);
        if(!job.opt.diagnostics||memory.file.empty()||now()-lastImage<6)return;
        lastImage=now();
        if(saveFailure(memory.file.parent_path()/"diagnostics",job.opt.slot,imageIndex,why,f))
            imageIndex=(imageIndex+1)%12;
        else logger(job.opt.slot,"Не удалось сохранить кадр ошибки");
    }
    Tutor* tutor=nullptr;
    bool finished=false,resultSeen=false,playing=false,voted=false,switched=false;
    int replayTries=0,voteTries=0,speedTries=0,turns=0,accepted=0,upgrades=0,empty=0,zoom=0;
    int panelIndex=-1,missingExit=0;
    bool triedOverview=false;
    double closeAfter=0,awaitPanelUntil=0;
    int awaitPanel=-1,awaitOffset=0;
    std::optional<Card> pending;
    std::optional<PurchaseProof> receipt;
    double receiptDeadline=0;
    int badViews=0,visit=0,unseen=0;
    bool buildNext=false;
    MatchTrace history;
    Mat lockedRoad;
    double lastLock=0;
    std::optional<Card> recent;
    double recentAt=0;
    int cancelTries=0;
    double next=0,lastBuy=0,lastUpgrade=0,lastScan=0,lastVote=0,lastReplay=0,begin=0,started=0,announced=0;
    Plan plan;
    vector<P> failed,owned;
    vector<std::pair<P,double>> rejected;
    double lastProbe=0,lastCancel=0,speedDue=0;
    void refreshSites(double t){
        std::erase_if(rejected,[t](const auto& item){return item.second<=t;});
        failed.clear();
        for(auto& item:rejected)failed.push_back(item.first);
    }
    void reject(P q,double seconds){
        rejected.emplace_back(q,now()+seconds);
        failed.push_back(q);
    }
    void clearSites(){rejected.clear();failed.clear();}
    vector<Unit> units;
    std::map<int,Slot> slots;
    string status;
    Session(IO& io,Job job,Logger log,Inference* model,const std::filesystem::path& data)
        :io(io),job(job),logger(log),model(model){
        auto o=job.opt;
        if(!data.empty())memory.file=data/("window"+std::to_string(o.slot)+"-"+(o.infinite?"endless":std::to_string(o.world)+"."+std::to_string(o.level))+".txt");
        memory.read();begin=now();
        recovery.success(begin);
        if(!memory.file.empty()){
            book.path=memory.file;book.path.replace_extension(".views");
            book.load();
        }
    }
    void report(string msg){
        if(status!=msg||now()-announced>8){
            status=msg;announced=now();
            logger(job.opt.slot,msg);
        }
    }
    void reset(){
        playing=resultSeen=voted=switched=chain=false;
        geometry={};fromMemory=false;lostUnits=0;lastReframe=-100;recovery.success(now());mapClick.reset();unreadable=0;awaitPanel=-1;
        replayTries=voteTries=speedTries=turns=accepted=upgrades=empty=zoom=0;panelIndex=-1;closeAfter=0;
        lastBuy=lastUpgrade=lastScan=lastVote=lastReplay=started=0;begin=now();
        pending.reset();cancelTries=0;
        plan={};history={};buildNext=false;visit=unseen=0;lockedRoad.release();lastLock=0;recent.reset();receipt.reset();badViews=0;triedOverview=false;missingExit=0;lastProbe=speedDue=0;clearSites();units.clear();owned.clear();slots.clear();
    }
    Mat read(int wait=0){
        if(wait)io.wait(wait);
        return io.grab(job.window);
    }
    void retry(const EndScreen& end){
        bool win=end.state==Outcome::win;
        if(!resultSeen){
            if(!memory.awaiting){
                if(tutor&&job.opt.learn)tutor->finish(history,job.opt.infinite,win,now());
                bool held=job.opt.infinite&&history.start>0&&now()-history.start>=180&&owned.size()>=3&&upgrades>0;
                book.finish(plan.signature(),owned,win||held);
                if(held&&!win)report("Endless · сохраняю проверенные позиции длинного матча");
                if(win){
                    memory.wins++;
                    if(!owned.empty()){memory.pose=plan.signature();memory.spots=owned;memory.steps=turns;}
                }else{
                    memory.losses++;
                    if(memory.pose==plan.signature()){memory.pose.clear();memory.spots.clear();memory.steps=0;}
                }
                memory.awaiting=true;memory.save();
            }
            resultSeen=true;
            report(string(win?"Победа":"Поражение")+" · всего "+std::to_string(memory.wins)+" / "+std::to_string(memory.losses));
        }
        if(!(win?job.opt.win:job.opt.loss)){finished=true;return;}
        if(end.yes.x==0){report("Жду обе кнопки повтора");return;}
        if(replayTries&&now()-lastReplay<std::min(5.,.65+replayTries*.45))return;
        io.aim(end.yes);
        auto confirm=outcome(read(90));
        if(confirm.state!=end.state||dist(confirm.yes,end.yes)>3){
            io.aim({160,90});
            report("Перепроверяю YES после наведения");next=now()+.25;return;
        }
        io.press(confirm.yes);lastReplay=now();replayTries++;
        io.wait(90);io.aim({160,90});
        auto after=outcome(read(235));
        string status=after.state==end.state&&after.yes.x>0?
            " · кнопка осталась, перепроверю":" · жду загрузку или выбор";
        report("YES · попытка "+std::to_string(replayTries)+status);
        next=now()+.45;
    }
    void ballot(int dx){
        if(resultSeen)reset();
        if(voted){report("Голос отправлен · жду закрытия выбора");next=now()+.22;return;}
        auto stable=vote(read(90));
        if(!stable||std::abs(stable-dx)>6)return;
        dx=stable;
        P p(160+(memory.nice?dx:-dx),90);
        io.aim(p);int again=vote(read(90));
        if(!again||std::abs(again-dx)>6)return;
        io.press(p);lastVote=now();voteTries++;voted=true;
        playing=false;accepted=0;
        io.wait(95);io.aim({160,90});
        report(memory.nice?"Голос за Nice":"Голос за Naughty");next=now()+.45;
    }
    void move(int x,int y,int wheel=0){
        geometry={};fromMemory=false;io.view(x,y,wheel);turns+=x;zoom+=wheel;
    }
    bool ready(const Plan& p){
        return p.usable(job.opt.infinite)&&!p.sites({},{},job.opt.infinite).empty();
    }
    bool newPose(const Mat& frame,Plan a){
        if(!job.opt.turn||!owned.empty()){
            if(!ready(a)){report("Нужен обзор дороги и выхода");return false;}
        }else{
            if(!started)started=now();
            if(a.roof){
                report("Обзор перекрыт · приближаю");
                move(0,0,2);if(analyze(read(),model,job.opt.infinite).roof)move(0,-40);return false;
            }
            if(job.opt.infinite&&!triedOverview&&!a.ring){
                triedOverview=true;
                report("Endless · проверяю вид сверху и схему дорог");
                bool hadView=ready(a);
                move(0,66,-2);
                auto tilted=read(100);
                if(!board(tilted)||vote(tilted)||outcome(tilted).state!=Outcome::unknown)return false;
                Plan candidate=analyze(tilted,model,true);
                if(candidate.roof||(hadView&&(!ready(candidate)||candidate.score<a.score))){
                    move(0,-66,2);
                    return false;
                }
                a=candidate;
            }
            // Probe a second pitch only before buying. Restore the better verified view.
            if(job.opt.infinite&&!a.ring&&!turns&&zoom==-2&&accepted==0){
                move(0,55);
                auto top=read(100);
                if(!board(top)||vote(top)||outcome(top).state!=Outcome::unknown)return false;
                Plan high=analyze(top,model,true);
                if(high.roof||(ready(a)&&(!ready(high)||high.score<a.score))){
                    move(0,-55);accepted=-2;return false;
                }
                a=high;accepted=-2;
            }
            if(!turns&&!accepted&&zoom==0&&(!ready(a)||a.score<225)){
                move(0,0,-3);accepted=-1;
                return false;
            }
            if(!job.opt.unlimited&&now()-started>45){report("Поиск остановлен через 45 с");finished=true;return false;}
            auto cramped=[&](const Plan& candidate){
                if(!candidate.exits())return false;
                auto options=candidate.sites({},{},job.opt.infinite);
                int nearby=0;
                for(auto q:options)if(candidate.defenseTier(q,{})>0&&++nearby>=2)return false;
                return true;
            };
            if(!ready(a)){
                if(empty>0&&empty%6==0)failure("Выход ещё не подтверждён",read());
                if(accepted==-1){move(0,56);accepted=-2;return false;}
                if(zoom<-5&&empty%4==3){move(0,0,2);return false;}
                if(empty%9==7){move(0,0,zoom>-4?-2:1);empty++;return false;}
                // A near-complete loop may only be missing the lamps behind the HUD.
                if(job.opt.infinite&&a.entries()>=2&&a.forks.size()>=3&&empty%4==0&&zoom>-6){
                    move(0,0,-1);empty++;return false;
                }
                // Restore pitch after a wall collision instead of scanning the floor for a full turn.
                if(empty%5==3&&cv::countNonZero(a.road)<1500&&a.forks.size()<2){
                    move(0,48,zoom>-6?-1:0);++empty;return false;
                }
                int dx=a.entries()&&!a.exits()?104:78;
                if(!turns&&std::abs(memory.steps)>=36&&std::abs(memory.steps)<=152)dx=memory.steps;
                report("Ищу выход и развилку · обзор "+std::to_string(++empty));
                move(dx,0);return false;
            }
            // Look past the first portal. Compare adjacent views, then remeasure after the return.
            auto clipped=[](const Plan& p){
                for(auto& gate:p.gates)if(gate.exit&&(gate.center.x<65||gate.center.x>255||gate.center.y<44))return true;
                return false;
            };
            bool edge=clipped(a)||cramped(a)||a.sites({},{},job.opt.infinite).size()<5;
            auto viewScore=[&](const Plan& p){
                auto options=p.sites({},{},job.opt.infinite);
                int guard=0;
                for(auto q:options)guard+=p.defenseTier(q,{})>0;
                return p.score+(book.match(p.signature())?32:0)+std::min(guard,6)*17+std::min(12,int(options.size()))*4
                    -(guard<2?110:0)-(options.size()<5?90:0);
            };
            if(!a.ring&&(edge||a.score<320||a.forks.empty()||a.entries()==0)){
                int best=0,current=0;Plan chosen=a;
                for(int pos:{1,-1,2,-2}){
                    if(shared&&current!=0)break;
                    if(now()-started>6&&best==0&&current!=0&&!cramped(a))break;
                    if(std::abs(pos)>1&&(!edge||(!clipped(chosen)&&!cramped(chosen))))break;
                    auto before=read();
                    if(!board(before)||vote(before)||outcome(before).state!=Outcome::unknown)return false;
                    move((pos-current)*36,0);current=pos;
                    auto b=analyze(read(),model,job.opt.infinite);
                    if(ready(b)&&(!a.exits()||b.exits())&&viewScore(b)>viewScore(chosen)+6){chosen=b;best=pos;}
                    if((chosen.ring||pos==-1)&&!clipped(chosen)&&viewScore(chosen)>400&&chosen.forks.size())break;
                }
                if(best!=current){
                    move((best-current)*36,0);
                    // Mouse acceleration makes opposite turns asymmetric. Recompute the actual view.
                    auto restored=read(115);
                    if(!board(restored)||vote(restored)||outcome(restored).state!=Outcome::unknown)return false;
                    chosen=analyze(restored,model,job.opt.infinite);
                    if(!ready(chosen))return false;
                }
                a=chosen;
                if(cramped(a)&&clipped(a)&&now()-started<5){
                    report("Выход у края · ищу место для двух юнитов");
                    move(100,0);return false;
                }
            }
        }
        auto check=read(74);
        if(!board(check)||vote(check)||outcome(check).state!=Outcome::unknown)return false;
        Plan verify=analyze(check,model,job.opt.infinite);
        if(!a.matches(verify,job.opt.infinite)||!ready(verify)){
            if(++badViews>=3&&job.opt.turn&&owned.empty()){
                failure("Неустойчивый ракурс · сдвигаю камеру",check);
                move(44,0);badViews=0;
            }
            return false;
        }
        if(job.opt.infinite&&a.ring&&!verify.ring){
            auto confirm=read(105);
            if(!board(confirm)||vote(confirm)||outcome(confirm).state!=Outcome::unknown)return false;
            auto recheck=analyze(confirm,model,true);
            if(recheck.ring&&ready(recheck)&&a.matches(recheck,true)){verify=recheck;check=confirm;}
        }
        lockedRoad=verify.road.clone();lastLock=now();
        geometry.lock(check,verify,now());fromMemory=false;plan=verify;accepted=1;empty=0;
        if(book.match(plan.signature()))report("Знакомый ракурс · перепроверяю точки успешных матчей");
        if(!lastBuy)lastBuy=now();
        report(string(plan.ring?"Endless · схема кольца подтверждена · выходов ":"Обзор подтверждён · выходов ")+std::to_string(plan.exits())+" · входов "+std::to_string(plan.entries())+
               " · развилок "+std::to_string(plan.forks.size())+" · "+io.backend());
        (void)frame;
        return true;
    }
    bool panelGone(const Mat& f){
        if(panel(f).open||panel(read(95)).open)return false;
        panelIndex=-1;closeAfter=0;
        return true;
    }
    void close(){
        if(now()<closeAfter)return;
        for(int attempt=0;attempt<2;attempt++){
            // Read the X without hover tint or cursor occlusion.
            io.aim({231,93});
            auto base=read(110);
            if(panelGone(base)){report("Панель уже закрыта");return;}
            auto stable=panel(base);
            if(!stable.open||!cross(base)||!board(base))continue;
            io.aim({308,53});
            auto hover=read(85);
            auto check=panel(hover);
            // The X itself can change colour on hover. The remaining panel must match.
            if(!check.open||different(stable,check)||!board(hover))continue;
            io.press({308,53});
            report(attempt?"Повторный клик по крестику":"Нажал крестик · проверяю закрытие");
            io.wait(125);
            io.aim({231,93});
            for(int ms:{90,165,230}){
                if(panelGone(read(ms))){report("Панель закрыта");return;}
            }
        }
        // Keep ownership so that cash earned during a failed close can be used next tick.
        closeAfter=now()+1.4;
        report("Закрытие не подтверждено · перепроверю панель");
    }
    void upgrade(int idx,Mat f){
        if(idx<0||idx>=int(units.size())){close();return;}
        auto& unit=units[idx];auto before=panel(f);
        const int openingCash=before.open?-1:balance(f);
        const double openingTime=now();
        if(!board(f)||vote(f)||outcome(f).state!=Outcome::unknown)return;
        if(!before.open){
            if(placed(f).limit>0)return;
            unit.lastVisit=++visit;
            static const P probes[]={{0,6},{0,3},{-2,7},{2,7},{0,1},{0,11},{-2,3},{2,3}};
            auto delta=probes[unit.miss%8];
            if(!unit.miss&&unit.offset)delta=P(0,unit.offset);
            int offset=delta.y;
            auto origin=unit.miss?trackBase(f,unit.base):unit.base;
            P q=origin+P(delta.x,-offset);
            if(q.y<34){unit.next=now()+3;unit.miss++;return;}
            io.aim(q);auto aim=read(64);
            if(!board(aim)||panel(aim).open||vote(aim)||placed(aim).limit>0)return;
            io.press(q);f=read(215);before=panel(f);
            if(!before.open){f=read(210);before=panel(f);}
            if(!before.open){
                awaitPanel=idx;awaitOffset=offset;awaitPanelUntil=now()+(shared?12.:1.);
                report("Жду запоздалую панель юнита");next=now()+.15;return;
            }
            unit.offset=offset;
        }
        if(!unit.identifies(before)){
            unit.next=now()+3;unit.miss++;report("Выбран соседний юнит · уточняю точку");close();return;
        }
        if(unit.title.empty()&&!before.name.empty()&&cv::countNonZero(before.name)>12)
            unit.title=before.name.clone();
        unit.verifiedPanel=true;
        if(before.level>0)unit.level=before.level;
        if(!unit.slot&&!near(unit.base,owned,8))owned.push_back(unit.base);
        panelIndex=idx;
        bool layout=!before.offer&&priceLayout(f,before);
        if(!before.offer){
            bool maxSeen=before.maximum;
            f=read(150);before=panel(f);
            if(!before.open||!unit.identifies(before)){unit.next=now()+2;close();return;}
            if(maxSeen&&before.maximum&&!before.offer){
                unit.maximum=true;unit.price=0;
                report("MAX подтверждён дважды · перехожу к следующему юниту");close();return;
            }
        }
        if(!before.offer){
            io.aim({231,93});
            auto clean=read(245);auto retry=panel(clean);
            if(!board(clean)||vote(clean)||!retry.open)return;
            if(changedUnit(before,retry)||!unit.identifies(retry)){
                unit.next=now()+1;report("Сменилась цель улучшения");close();return;
            }
            if(!retry.offer&&layout&&priceLayout(f,before)&&priceLayout(clean,retry)&&
               before.level==retry.level&&unit.identifies(retry)){
                retry.offer=true; // unknown amount, bounded by the usual confirmation checks
                report("Цена нечёткая · кнопка и юнит подтверждены трижды");
            }
            if(!retry.offer){
                unit.next=now()+std::min(18,3*(++unit.noOffer));unit.miss++;
                failure("Не читается кнопка улучшения · проверю следующего юнита",clean);close();return;
            }
            f=clean;before=retry;
        }
        unit.noOffer=0;
        int cash=balance(f);
        // Re-read the actual balance and quote before caching an unaffordable upgrade.
        if(cash<0||before.price<0||cash<before.price){
            auto second=read(160);auto offer=panel(second);
            if(!offer.offer&&before.price<0&&layout&&priceLayout(second,offer)&&unit.identifies(offer))
                offer.offer=true;
            if(!offer.offer||different(before,offer)){
                report("Изменилась панель · перепроверяю цену");
                unit.next=now()+.5;close();return;
            }
            int reread=balance(second);
            if(reread>=0)cash=reread;
            if(cash<0&&openingCash>=offer.price&&offer.price>0&&now()-openingTime<1.6)
                cash=openingCash;
            if(offer.price>0)before.price=offer.price;
        }
        auto defer=[&](int value,int price){
            if(value<0){
                unit.price=0;unit.priceUntil=0;unit.next=now()+.65;
                report("Баланс не распознан · проверю повторно");
            }else{
                unit.price=price;unit.priceUntil=now()+20;unit.next=now()+.6;
                report("Коплю на улучшение · баланс $"+std::to_string(value)+" · цена $"+std::to_string(price));
            }
            close();
        };
        if(cash<0||(before.price>0&&cash<before.price)){defer(cash,before.price);return;}
        io.aim({253,127});
        auto hovered=read(95);auto active=panel(hovered);
        if(!active.open||changedUnit(before,active)||!board(hovered)||vote(hovered)||active.maximum){
            unit.next=now()+1;report("Панель изменилась при наведении");close();return;
        }
        // When the hovered digits are tinted, recheck the full dollar offer off hover.
        if(!active.offer||different(before,active)){
            io.aim({231,93});
            auto clean=read(110);auto original=panel(clean);
            if(!original.offer&&layout&&before.price<0&&priceLayout(clean,original)&&unit.identifies(original))original.offer=true;
            if(!original.offer||different(before,original)){report("Цена не подтверждена");close();return;}
            io.aim({253,127});hovered=read(80);active=panel(hovered);
            if(!active.open||active.maximum||changedUnit(original,active)||!board(hovered)||vote(hovered)){close();return;}
            // Confirm the price twice with the pointer away from the button.
            if(original.price>0&&original.price==before.price)active.price=original.price;
            if(balance(clean)>=0)cash=balance(clean);
            // Cursor tint can cover the digits. Use two off-hover confirmations on
            // the same named, level-checked panel; the hover itself must still be safe.
            if(!active.offer&&original.price<0&&original.offer&&
               original.level==active.level&&unit.identifies(active)&&!active.maximum&&
               !original.name.empty()&&cv::countNonZero(original.name)>12)active.offer=true;
            before=original;
        }
        int cost=std::max(before.price,active.price);
        if(cost<=0&&(!active.offer||!before.offer)){
            unit.next=now()+1;report("Перепроверю кнопку улучшения");close();return;
        }
        // The last clean quote and balance belong to this selection only.
        int visible=balance(hovered);
        if(visible>=0)cash=visible;
        else if(cost<=0||before.price!=cost)cash=-1;
        if(!unit.identifies(active)){unit.next=now()+2;failure("Название юнита при наведении изменилось",hovered);close();return;}
        if(cash<0||(cost>0&&cash<cost)){defer(cash,cost);return;}
        if(outcome(hovered).state!=Outcome::unknown||placed(hovered).limit>0)return;
        if(cost>0)unit.clearBlind();
        else if(unit.waiting(cash,now())){close();return;}
        io.press({253,127});
        report("Нажал улучшение · баланс $"+std::to_string(cash)+(cost>0?" · цена $"+std::to_string(cost):" · цена нечёткая"));
        io.wait(85);io.aim({231,93});
        bool bought=false;Panel updated,previous;
        UpgradeProof proof{cash,cost};
        for(int ms:{135,145,185,210,265,300,340}){
            auto after=read(ms);
            if(!board(after)||vote(after)||outcome(after).state!=Outcome::unknown)return;
            updated=panel(after);
            int value=balance(after);

            // A hover colour or price change alone cannot prove an upgrade.
            bool stable=updated.open&&previous.open&&unit.identifies(updated)&&unit.identifies(previous)&&
                        !different(previous,updated)&&
                        ((active.level>0&&updated.level>active.level&&updated.level==previous.level)||
                         (updated.maximum&&previous.maximum&&!active.maximum)||
                         (changedUnit(active,updated)&&changedUnit(active,previous)&&
                          updated.price>0&&active.price>0&&updated.price!=active.price));
            if(proof.observe(value,stable)){bought=true;break;}
            previous=updated;
        }
        if(bought){
            unit.clearBlind();
            unit.level=updated.level>unit.level?updated.level:unit.level+1;unit.miss=0;unit.price=updated.price;unit.priceUntil=now()+6;upgrades++;lastUpgrade=now();
            unit.next=now()+.4;
            report("Подтверждено улучшений · "+std::to_string(upgrades));
            if(!updated.open){panelIndex=-1;return;}
            if(updated.offer&&now()-lastBuy>6&&unit.level%3!=0&&!shared){
                chain=true;next=unit.next;return;
            }
        }else{
            if(cost<=0){
                unit.deferBlind(cash,now());unit.next=now()+1.5;
                report("Цена не прочитана · жду роста баланса или повторной проверки этого юнита");
            }else{
                unit.price=cost;unit.priceUntil=now()+8;
                unit.next=now()+std::min(15,2+unit.miss*3);unit.miss++;
            }
            failure("Улучшение не подтверждено · смена юнита",read());
        }
        close();
    }
    int upgradeTarget(int cash){
        double best=1e9;int target=-1;
        for(int i=0;i<int(units.size());i++){
            auto& u=units[i];
            if(u.maximum||u.waiting(cash,now())||u.next>now()||(u.price>cash&&now()<u.priceUntil))continue;
            if(!u.slot&&!u.verifiedPanel&&u.miss>=2)continue;
            if(u.miss>=8&&u.next>now()-12)continue;
            double score=u.lastVisit+(!u.slot&&!u.verifiedPanel?9.:0.)+
                std::min(4,u.miss)*.3+(u.price>0&&u.price<=cash?-.5:0.);
            if(score<best){best=score;target=i;}
        }
        return target;
    }
    void discover(const Mat& f){
        if(lostUnits<=0||now()-lastScan<12||units.size()>=48)return;
        int remaining=lostUnits;
        for(const auto& u:units)if(!u.slot&&(u.verifiedPanel||u.miss<2))--remaining;
        if(remaining<=0)return;
        lastScan=now();auto small=scaled(f);
        for(int y=44;y<139;y++)for(int x=19;x<302;x++){
            P q(x,y);
            if(near(q,owned,9)||low(small.at<B>(q))<173)continue;
            bool pair=false;
            for(int j=-1;j<=1&&!pair;j++)for(int i=5;i<13;i++)if(low(small.at<B>(y+j,x+i))>173){pair=true;break;}
            if(!pair)continue;
            P base=q+P(5,0);
            if(near(base,owned,8)||!star(f,base))continue;
            if(std::any_of(units.begin(),units.end(),[&](const Unit& u){return dist(base,u.base)<9;}))continue;
            units.push_back({base});
            if(--remaining<=0||units.size()>=48)return;
        }
    }
    bool followsCursor(){
        // Probe without clicking. A preview must move A→B→A, static red scenery cannot qualify.
        auto safe=[](const Mat& f){return board(f)&&!panel(f).open&&!vote(f)&&outcome(f).state==Outcome::unknown;};
        auto ghost=[](const Mat& from,const Mat& to,P q){
            auto h=inspectSite(from,to,q);
            return positive(h)||h==Hint::blocked;
        };
        P a(100,77),b(214,92);
        io.aim(a);auto first=read(125);if(!safe(first))return false;
        io.aim(b);auto other=read(135);if(!safe(other))return false;
        if(!ghost(other,first,a)||!ghost(first,other,b))return false;
        io.aim(a);auto last=read(135);
        return safe(last)&&ghost(other,last,a)&&ghost(last,other,b);
    }
    void settle(){
        if(!pending)return;
        auto card=*pending;
        io.aim({160,33});auto clear=read(140);
        if(!board(clear)||panel(clear).open||vote(clear))return;
        bool counter=placed(clear).limit>0;
        if(!counter&&!followsCursor()){pending.reset();cancelTries=0;return;}
        if(cancelTries&&now()-lastCancel<1.6)return;
        if(cancelTries>=2||!hasCard(clear,card)){
            failure("Выбор карточки не снялся · жду отмены",clear);next=now()+.5;return;
        }
        auto second=read(80);
        if((!counter||placed(second).limit>0)&&hasCard(second,card)&&!panel(second).open&&
           board(second)&&!vote(second)&&outcome(second).state==Outcome::unknown){
            io.press({card.x,161});cancelTries++;lastCancel=now();
            report("Отмена активного выбора $"+std::to_string(card.cost)+
                (counter?" · счётчик Placed":" · силуэт следовал за мышью"));
            next=now()+.25;
        }
    }
    void record(Card card,P q){
        recovery.success(now());
        pending.reset();cancelTries=0;receipt.reset();badViews=0;
        auto& s=slots[card.x];
        s.made++;s.miss=0;s.next=0;
        units.push_back({q,card.x});owned.push_back(q);
        unseen=0;recent.reset();
        if(tutor&&job.opt.learn&&!plan.road.empty()&&history.points.size()<128)
            history.points.push_back({Tutor::feature(plan,q),now(),history.hp});
        lastBuy=now();empty=0;clearSites();
        report("Постановка подтверждена · "+std::to_string(owned.size())+" · $"+std::to_string(card.cost));
    }
    void buy(Card card,vector<P> sites){
        P key(card.x,161);
        io.aim(key);auto base=read(160);
        auto& slot=slots[card.x];
        auto limit=placed(base);
        if(limit.limit<0&&slot.made>0){base=read(170);limit=placed(base);}
        if(limit.limit>0&&limit==placed(read(85)))slot.update(limit);
        if(slot.full()){
            report("Лимит "+std::to_string(slot.made)+"/"+std::to_string(slot.limit)+" · меняю карточку");
            return;
        }
        auto check=analyze(base,model,job.opt.infinite);
        bool fixedBefore=geometry.usable(base,check,now());
        if(!plan.matches(check,job.opt.infinite)&&fixedBefore)check=geometry.layout;
        if(!plan.matches(check,job.opt.infinite)||!hasCard(base,card)||balance(base)<card.cost||!board(base)||panel(base).open||vote(base)||outcome(base).state!=Outcome::unknown){
            failedBuild(card,{},0);report("Перед выбором изменилась карта, цена или баланс");return;
        }
        int selectionCash=balance(base);double selectionTime=now();
        if(sites.size()<6||slot.miss>=2||recovery.widen(now())){
            for(P extra:check.sites(owned,failed,job.opt.infinite,true))
                if(!near(extra,sites,7))sites.push_back(extra);
        }
        if(tutor)tutor->order(base,sites,job.opt.learn?&check:nullptr,job.opt.infinite);
        if(const auto* view=book.match(check.signature())){
            std::stable_partition(sites.begin(),sites.end(),[&](P p){return near(p,view->sites,6);});
        }else if(memory.pose==plan.signature()){
            std::stable_partition(sites.begin(),sites.end(),[&](P p){return near(p,memory.spots,6);});
        }
        // Avoid toggling off an active preview after a missed Placed reading.
        bool resume=unseen>0&&followsCursor();
        if(resume){
            report("Силуэт уже активен · проверяю принадлежность карточке");
            io.aim(key);auto activeFrame=read(120);
            if(!recent||now()-recentAt>6||recent->x!=card.x||recent->cost!=card.cost||!hasCard(activeFrame,card)||
               !board(activeFrame)||panel(activeFrame).open||vote(activeFrame)||outcome(activeFrame).state!=Outcome::unknown){
                report("Активная постановка без привязки · ожидаю снятия выбора");return;
            }
            selectionCash=balance(activeFrame);selectionTime=now();
            pending=card;cancelTries=0;
        }else{
            io.aim(key);auto fresh=read(90);
            if(!hasCard(fresh,card)||!board(fresh)||panel(fresh).open||vote(fresh)||
               outcome(fresh).state!=Outcome::unknown||balance(fresh)<card.cost){
                failedBuild(card,{},0);failure("Карточка изменилась перед нажатием",fresh);return;
            }
            selectionCash=balance(fresh);selectionTime=now();
            io.press(key);pending=recent=card;recentAt=now();cancelTries=0;
            report("Клик по карточке $"+std::to_string(card.cost)+" · проверяю выбор");
        }
        auto chosen=read(175);
        auto count=placed(chosen);
        if(count.limit>0&&count==placed(read(60))){
            slot.update(count);
            if(count.full()){settle();return;}
        }
        bool seen=false;
        int reds=0,unknown=0,unstable=0,counters=0,centerHits=0;
        // Interleave positions inside each defense tier; never let a learned bad spot starve alternatives.
        if(slot.miss>0&&sites.size()>1){
            auto offset=size_t(slot.miss)%sites.size();
            std::rotate(sites.begin(),sites.begin()+offset,sites.end());
        }
        // Preserve the exit priority after model ranking, memory and retry rotation.
        std::stable_sort(sites.begin(),sites.end(),[&](P l,P r){
            return check.defenseTier(l,owned)>check.defenseTier(r,owned);
        });
        int probes=0;
        for(int i=0;i<int(sites.size())&&probes<recovery.budget(shared,seen);i++){
            P q=sites[i];
            if(check.blocked.at<uchar>(q)||near(q,failed,7))continue;
            ++probes;io.aim(q);auto a=read(120);
            auto safe=[&]{return board(a)&&!panel(a).open&&!vote(a)&&outcome(a).state==Outcome::unknown;};
            if(!safe())return;
            auto hint=inspectSite(base,a,q);
            auto active=placed(a);
            for(int delay:{150,210}){
                if(hint!=Hint::none||active.full()||(delay==210&&i!=0))break;
                a=read(delay);
                if(!safe())return;
                hint=inspectSite(base,a,q);active=placed(a);
            }
            counters+=active.limit>0;
            seen=seen||active.limit>0||positive(hint)||hint==Hint::blocked;
            if(active.full()&&active==placed(read(70))){
                slot.update(active);settle();return;
            }
            if(hint==Hint::blocked){
                ++reds;
                if(tutor&&job.opt.learn&&redGhost(base,a,q)&&balance(a)>=card.cost){
                    auto confirm=read(70);
                    if(board(confirm)&&!panel(confirm).open&&!placed(confirm).full()&&balance(confirm)>=card.cost&&redGhost(base,confirm,q))
                        tutor->sample(base,q,false,job.opt);
                }
                reject(q,12);continue;
            }
            if(hint==Hint::none){
                ++unknown;
                if(dist(q,{160,90})>22&&positive(inspectSite(base,a,{160,90})))++centerHits;
                if(seen)reject(q,9);
                continue;
            }
            auto b=read(95);
            if(!board(b)||panel(b).open||vote(b)||outcome(b).state!=Outcome::unknown)return;
            int cash=balance(b);
            if(cash<0){
                for(int delay:{90,150}){
                    b=read(delay);
                    if(!board(b)||panel(b).open||vote(b)||outcome(b).state!=Outcome::unknown)return;
                    cash=balance(b);if(cash>=0)break;
                }
            }
            if(cash<0&&positive(hint)&&positive(inspectSite(base,b,q))&&
               now()-selectionTime<2.2&&selectionCash>=card.cost)cash=selectionCash;
            if(cash<card.cost){report(cash<0?"Баланс закрыт · переношу проверку":"Недостаточно денег после выбора");
                if(cash<0){reject(q,3);continue;}settle();return;}
            auto second=inspectSite(base,b,q);
            auto confirmedCount=placed(b);
            if(active.limit>0&&active==confirmedCount)slot.update(active);
            if(positive(hint)&&second==Hint::none&&!confirmedCount.full()){
                b=read(135);
                if(!board(b)||panel(b).open||vote(b)||outcome(b).state!=Outcome::unknown)return;
                int value=balance(b);
                if(value>=0&&value<card.cost){settle();return;}
                if(value>=0)cash=value;
                second=inspectSite(base,b,q);confirmedCount=placed(b);
            }
            if(!verified(hint,second,active,confirmedCount)){
                ++unstable;
                reject(q,second==Hint::blocked?12:8);continue;
            }
            auto finalView=analyze(b,model,job.opt.infinite);
            if(!check.matches(finalView,job.opt.infinite)){
                bool fixed=positive(hint)&&positive(second)&&now()-selectionTime<5&&
                    fixedBefore&&geometry.usable(a,finalView,now(),q)&&geometry.usable(b,finalView,now(),q);
                if(!fixed&&!anchoredPreview(check,finalView,base,a,b,q)){
                    ++badViews;
                    failure("Не совпала геометрия поля · меняю карточку и позицию",b);
                    failedBuild(card,q,18);settle();return;
                }
                report(fixed?"Зелёная позиция · дорога и фон совпали":"Выход подтверждён по меткам и дороге");
            }
            bool marked=star(base,q);
            receipt=PurchaseProof{card,q,cash,marked};receiptDeadline=now()+2.6;
            io.press(q);
            report(string("Клик по полю · ")+(positive(hint)&&positive(second)?"цвет":"Placed и модель")+
                " · $"+std::to_string(card.cost)+" · "+std::to_string(q.x)+","+std::to_string(q.y));
            for(int ms:{125,140,225,320}){
                if(shared&&ms>140)break;
                auto f=read(ms);int after=balance(f);
                if(!board(f)||outcome(f).state!=Outcome::unknown)return;
                if(receipt->observe(after,star(f,q),preview(base,f,q))){
                    if(tutor&&job.opt.learn&&receipt->debits>=2&&!marked&&
                       (star(f,q)||std::abs(cash-after-card.cost)<=card.cost/10))
                        tutor->sample(base,q,true,job.opt);
                    record(card,q);return;
                }
            }
            report("Ожидаю подтверждения постановки · повтор покупки заблокирован");
            next=now()+.15;return;
        }
        recovery.failed();
        if(recovery.misses==2||recovery.misses%4==0)
            failure("Повтор поиска · меняю порядок позиций",read());
        settle();
        if(!probes||(!reds&&!unknown&&!unstable)||(!seen&&unknown>=3)||unstable>=3)++badViews;
        unseen=seen?0:unseen+1;
        if(centerHits>=3)report("Силуэт остаётся в центре при движении мыши · проверьте Shift Lock");
        slot.next=now()+(seen?std::min(3.,.5+slot.miss*.45):.65);slot.miss++;
        report("Карточка $"+std::to_string(card.cost)+" · "+
            (seen?"проверяю другие места":"выбор не подтверждён")+
            " · Placed "+std::to_string(counters)+" · красных "+std::to_string(reds)+
            " · без силуэта "+std::to_string(unknown)+" · нестабильных "+std::to_string(unstable));
        
    }
    bool adjustSpeed(const Mat& frame){
        if(switched||owned.empty()||placed(frame).limit>0)return false;
        int rate=speed(frame);
        if(rate==2){
            switched=true;
            report("Подтверждена скорость 1,5×");
            return false;
        }
        if(rate!=1||speedTries>=4||now()<speedDue)return false;
        // A retry requires several fresh, unambiguous 1x readings away from the button.
        io.aim({160,33});
        for(int delay:{110,180}){
            auto f=read(delay);
            if(!board(f)||panel(f).open||vote(f)||placed(f).limit>0||speed(f)!=1)return false;
        }
        io.aim({11,142});
        auto check=read(110);
        if(!board(check)||panel(check).open||vote(check)||placed(check).limit>0||outcome(check).state!=Outcome::unknown)return false;
        if(speed(check)!=1){
            // Hover changes the white glyphs. Recheck away from the button before pressing.
            io.aim({160,33});auto clear=read(160);
            if(!board(clear)||panel(clear).open||placed(clear).limit>0||vote(clear)||speed(clear)!=1){
                report("Скорость изменилась при наведении · клик отменён");speedDue=now()+2;return false;
            }
            io.aim({11,142});auto finalFrame=read(95);
            if(!board(finalFrame)||panel(finalFrame).open||vote(finalFrame)||placed(finalFrame).limit>0||
               outcome(finalFrame).state!=Outcome::unknown||speed(finalFrame)==2){
                speedDue=now()+2;failure("Смена скорости отложена · проверьте кнопку",finalFrame);return false;
            }
        }
        ++speedTries;
        io.press({11,142});io.wait(95);io.aim({160,33});
        report("Клик по скорости · проверяю переход с 1× на 1,5×");
        speedDue=now()+(speedTries==1?5:15);
        for(int ms:{270,340}){
            auto f=read(ms);
            if(!board(f))break;
            if(speed(f)==2){switched=true;break;}
        }
        if(!switched&&speedTries>=2)failure("Смена скорости не подтверждена",read());
        report(switched?"Подтверждена скорость 1,5×":speedTries<4?
            "Скорость не подтверждена · повтор после проверки 1×":"Скорость не подтверждена после четырёх попыток");
        return true;
    }
    void tick(){
        next=now()+job.opt.delay*.001;
        auto frame=read();
        auto end=outcome(frame);
        if(end.state!=Outcome::unknown){retry(end);return;}
        if(job.opt.infinite){
            int offset=vote(frame);
            if(offset){ballot(offset);return;}
            if(voting(frame)&&!analyze(frame).roof){
                report("Жду появления обеих карточек голосования");next=now()+.16;return;
            }
        }else if(job.opt.world){
            P item=menu(frame,job.opt.world,job.opt.level);
            if(item.x){
                if(resultSeen)reset();
                if(!mapClick.allow(now())){
                    if(mapClick.attempts>=4)failure("Меню не изменилось · проверьте выбор уровня",frame);
                    next=now()+.35;return;
                }
                io.aim(item);P confirm=menu(read(90),job.opt.world,job.opt.level);
                if(item==confirm){io.press(item);mapClick.sent(now());report("Выбираю уровень "+std::to_string(job.opt.world)+"."+std::to_string(job.opt.level));}
                next=now()+.5;return;
            }
        }
        if(!board(frame)||vote(frame)||(!playing&&cards(frame).empty())){
            if(!playing)begin=now();
            report(resultSeen?"Повтор · жду загрузку или выбор":"Жду игровое поле");next=now()+.2;return;
        }
        if(resultSeen){
            if(now()-lastReplay<1.6)return;
            auto nextFrame=read(170);
            if(!board(nextFrame)||cards(nextFrame).empty()||outcome(nextFrame).state!=Outcome::unknown)return;
            reset();report("Повтор · игровая панель появилась");return;
        }
        if(!playing){
            if(job.opt.infinite){
                if(voted&&now()-lastVote<.85)return;
                if(!voted&&now()-begin<4.2){report("Проверяю голосование перед обзором");return;}
                auto again=read(140);
                if(voting(again)||!board(again)||cards(again).empty()||outcome(again).state!=Outcome::unknown)return;
                if(voted)memory.nice=!memory.nice;
            }
            if(memory.awaiting||voted){memory.awaiting=false;memory.save();}
            mapClick.reset();playing=true;started=now();report("Матч подтверждён · начинаю обзор");
        }
        if(now()-history.last>=.32){
            history.observe(healthPercent(frame),now());history.last=now();
        }
        auto p=panel(frame);
        if(awaitPanel>=0&&awaitPanel<int(units.size())){
            int idx=awaitPanel;auto& unit=units[idx];
            if(p.open&&now()<=awaitPanelUntil&&unit.identifies(p)){
                awaitPanel=-1;unit.offset=awaitOffset;
                upgrade(idx,frame);return;
            }
            if(!p.open&&now()<awaitPanelUntil&&!shared){next=now()+.16;return;}
            awaitPanel=-1;
            unit.next=now()+(unit.slot?std::min(12.,1.+unit.miss*1.5):std::min(60.,6.+unit.miss*15.));
            unit.miss++;failure("Панель не подтверждена · проверю другую точку",frame);
        }
        if(p.open){
            if(panelIndex>=0&&panelIndex<int(units.size())&&units[panelIndex].next>now()){
                if(!chain&&closeAfter==0)close();
                next=now()+.15;return;
            }
            chain=false;upgrade(panelIndex,frame);return;
        }
        panelIndex=-1;closeAfter=0;chain=false;
        if(receipt){
            auto& proof=*receipt;
            auto current=analyze(frame,model,job.opt.infinite);
            bool same=plan.matches(current,job.opt.infinite)||geometry.usable(frame,current,now());
            if(same&&proof.observe(balance(frame),star(frame,proof.site),placed(frame).limit>0)){
                auto saved=proof;record(saved.card,saved.site);return;
            }
            // Other clients may have consumed the entire wait interval.
            // One fresh candidate after the deadline still deserves a second reading.
            if(same&&shared&&now()>=receiptDeadline&&(proof.debits==1||proof.stars==1)){
                auto verify=read(115);
                if(!board(verify)||vote(verify)||panel(verify).open||outcome(verify).state!=Outcome::unknown)return;
                if(plan.matches(analyze(verify,model,job.opt.infinite),job.opt.infinite)&&
                   proof.observe(balance(verify),star(verify,proof.site),placed(verify).limit>0)){
                    auto saved=proof;record(saved.card,saved.site);return;
                }
            }
            if(now()<receiptDeadline){next=now()+.17;return;}
            failedBuild(proof.card,same?proof.site:P{},14);
            failure("Нет списания или новой звезды после клика",frame);
            receipt.reset();report("Покупка не подтверждена · перепроверяю выбор");
        }
        if(pending){settle();return;}
        bool capped=!units.empty()&&std::all_of(units.begin(),units.end(),[](const Unit& u){return u.maximum;});
        if(capped&&recovery.misses>=6&&job.opt.turn&&now()-lastReframe>35&&
           now()-lastBuy>25&&placed(frame).limit<0){
            failure("Все известные юниты MAX · меняю обзор после шести неудачных серий",frame);
            detachView();lastReframe=now();move(42,0);accepted=-2;clearSites();recovery.success(now());return;
        }
        if(recovery.changeView()&&owned.empty()&&job.opt.turn&&placed(frame).limit<0){
            failure("Три неудачные серии · меняю ракурс",frame);
            move(54,0);accepted=-2;badViews=0;clearSites();recovery.success(now());return;
        }
        auto live=analyze(frame,model,job.opt.infinite);
        if(accepted!=1){
            if(!newPose(frame,live))return;
            frame=read();
        }else if(!plan.matches(live,job.opt.infinite)&&geometry.usable(frame,live,now())){
            plan=geometry.layout;
            if(!fromMemory)report("Выход перекрыт · дорога и неподвижные ориентиры подтверждены");
            fromMemory=true;
        }else if(!plan.matches(live,job.opt.infinite)){
            // Keep a fixed reference across transient effects. Never click from this reference alone.
            if(!lockedRoad.empty()&&now()-lastLock<3.5&&!live.roof){
                Mat overlap;
                cv::bitwise_and(lockedRoad,live.road,overlap);
                if(cv::countNonZero(overlap)>.69*std::max(cv::countNonZero(lockedRoad),cv::countNonZero(live.road))){
                    report("Ракурс сохранён · жду видимый выход");next=now()+.22;return;
                }
            }
            if(!owned.empty()){
                Mat common;
                cv::bitwise_and(lockedRoad.empty()?plan.road:lockedRoad,live.road,common);
                bool stationary=cv::countNonZero(common)>.76*std::max(cv::countNonZero(plan.road),cv::countNonZero(live.road));
                if(stationary&&now()-lastLock<12){
                    // Fixed ground coordinates remain usable for upgrades only.
                    int value=balance(frame);
                    int idx=value>=0?upgradeTarget(value):-1;
                    if(idx>=0&&units[idx].slot&&now()-lastProbe>=2&&placed(frame).limit<0){
                        lastProbe=now();upgrade(idx,frame);return;
                    }
                    report("Дорога на месте · жду подтверждения выхода");next=now()+.3;return;
                }
                if(++missingExit<(stationary?9:3)){
                    report("Перепроверяю выход · сохраняю позиции");next=now()+.22;return;
                }
                // Screen points are invalid after a camera shift. Rediscover only visible stars.
                detachView();
            }
            clearSites();accepted=-2;return;
        }else{
            if(!lockedRoad.empty()&&!plan.road.empty()){
                Mat common;cv::bitwise_and(lockedRoad.empty()?plan.road:lockedRoad,live.road,common);
                if(cv::countNonZero(common)>.70*std::max(cv::countNonZero(plan.road),cv::countNonZero(live.road))){
                    lastLock=now();
                }
            }
            fromMemory=false;
            if(!geometry.reference.empty()&&geometry.layout.matches(live,job.opt.infinite)&&
               geometry.aligned(frame,live))geometry.confirmed=now();
            plan=live;
        }
        missingExit=0;
        if(adjustSpeed(frame))return;
        int cash=balance(frame);
        if(cash<0&&unseen>0&&recent&&now()-recentAt<6){
            io.aim({160,33});frame=read(120);
            if(!board(frame)||panel(frame).open||vote(frame)||outcome(frame).state!=Outcome::unknown)return;
            cash=balance(frame);
        }
        auto deck=cards(frame);
        if(cash<0||deck.empty()){
            if(++unreadable%6==0){
                failure(cash<0?"Не удаётся прочитать баланс":"Карточки не распознаны",frame);
                io.aim({160,33});
            }else report(cash<0?"Уточняю баланс":"Уточняю цены карточек");
            next=now()+.23;return;
        }
        unreadable=0;
        // A hover may display Placed. Move out before checking for an unresolved selection.
        if(placed(frame).limit>0){
            io.aim({160,33});frame=read(125);
            if(placed(frame).limit>0){report("Активна ручная постановка · жду отмены");return;}
        }
        if(!job.opt.unlimited&&now()-lastBuy>180&&now()-lastUpgrade>180){report("Пауза 3 минуты без покупок · остановлено");finished=true;return;}
        int pick=choose(deck,cash,slots,now());
        // After repeated failures, try an affordable alternative rather than the
        // most expensive card on every pass.
        if(recovery.misses>=2&&pick>=0){
            for(int i=0;i<int(deck.size());++i){
                auto c=deck[i];const auto& candidate=slots[c.x];
                if(c.cost<=0||c.cost>cash||candidate.full()||candidate.next>now())continue;
                if(candidate.miss<slots[deck[pick].x].miss)pick=i;
            }
        }

        refreshSites(now());
        double stall=now()-lastBuy;
        bool expand=recovery.widen(now())||stall>=10||failed.size()>=6;
        bool deployed=std::any_of(slots.begin(),slots.end(),[](const auto& entry){return entry.second.made>0;});
        bool affordable=std::any_of(deck.begin(),deck.end(),[&](Card c){
            return c.cost>0&&c.cost<=cash&&!slots[c.x].full();
        });
        // Only scan for unknown towers when there is no affordable build or a long stall.
        int cheapestAvailable=0;
        for(auto c:deck)if(c.cost>0&&!slots[c.x].full()&&(!cheapestAvailable||c.cost<cheapestAvailable))
            cheapestAvailable=c.cost;

        int target=upgradeTarget(cash);
        if(deployed&&lostUnits>0&&target<0&&(!affordable||stall>=30)){
            discover(frame);target=upgradeTarget(cash);
        }
        int quote=target>=0&&units[target].priceUntil>now()?units[target].price:0;
        Budget budget{cash,cheapestAvailable,quote,pick>=0,buildNext,
            history.hp>0&&history.hp<=65,recovery.widen(now())||stall>=18,
            int(units.size()),now()-lastProbe,now()-lastUpgrade};
        bool due=target>=0&&budget.improve();
        if(pick>=0&&target>=0&&!buildNext&&now()-lastProbe>=2&&
           cheapestAvailable>0&&cash>=3LL*cheapestAvailable)due=true;
        if(due){lastProbe=now();buildNext=affordable;upgrade(target,frame);return;}
        if(pick>=0){
            auto sites=plan.sites(owned,failed,job.opt.infinite,expand);
            if(sites.empty())sites=plan.sites(owned,failed,job.opt.infinite,true);
            if(!sites.empty()){
                buildNext=false;
                buy(deck[pick],std::move(sites));
                if(!pending&&owned.empty()&&(failed.size()>=12||badViews>=2)&&job.opt.turn){
                    auto f=read();
                    if(board(f)&&!panel(f).open&&placed(f).limit<0){recovery.success(now());move(48,-16);badViews=0;accepted=-2;clearSites();}
                }
                return;
            }
            if(target>=0&&now()-lastProbe>=4){lastProbe=now();upgrade(target,frame);return;}
            recovery.failed();
            if(++empty>4){
                if(owned.empty()&&job.opt.turn){move(48,0);accepted=-2;}
                refreshSites(now());
                empty=0;
            }
        }
        int cheapest=cheapestAvailable;
        if(!cheapest&&deployed&&target<0){
            int maximum=0,known=0;
            for(const auto& u:units)if(u.slot||u.verifiedPanel){known++;maximum+=u.maximum;}
            report("Лимиты карточек · MAX "+std::to_string(maximum)+"/"+std::to_string(known)+
                   (maximum==known&&known?" · жду изменения поля":" · перепроверю доступные улучшения"));
            next=now()+.55;return;
        }
        string why=!cheapest?"проверяю лимиты и улучшения":
            cash<cheapest?"карточка $"+std::to_string(cheapest)+" · не хватает $"+std::to_string(cheapest-cash):
            pick<0?"повтор выбора карточки $"+std::to_string(cheapest):"ищу свободное место";
        report("На счету $"+std::to_string(cash)+" · "+why);
        next=now()+.35;
    }
};
}
void run(IO& io,const vector<Job>& jobs,std::atomic<bool>& stop,Logger log,const std::filesystem::path& data,std::shared_ptr<Inference> model){
    vector<Session> sessions;
    std::set<uintptr_t> seen;
    for(auto job:jobs){
        if(!seen.insert(job.window.id).second)throw Lost("Окно выбрано дважды");
        sessions.emplace_back(io,job,log,model.get(),data);
    }
    if(sessions.empty())return;
    bool learning=std::any_of(jobs.begin(),jobs.end(),[](auto j){return j.opt.learn;});
    Tutor tutor(learning?data:std::filesystem::path{},log);
    for(auto& session:sessions){session.tutor=&tutor;session.shared=sessions.size()>1;}
    vector<double> visited(sessions.size(),0);
    double reportAt=now()+15,maxGap=0;
    size_t index=0;
    while(!stop){
        bool active=false,worked=false;
        for(size_t n=0;n<sessions.size();n++){
            auto& current=sessions[index];
            index=(index+1)%sessions.size();
            if(current.finished)continue;
            if(io.closed(current.job.window)){
                current.finished=true;
                current.report("Окно закрыто · исключено из очереди");continue;
            }
            active=true;if(current.next>now())continue;
            // Background frames can wake another session. They never authorize input.
            auto& other=sessions[index];
            std::future<bool> wake;
            if(&current!=&other&&!other.finished&&other.next>now()){
                Mat bg=io.grab(other.job.window,true);
                if(!bg.empty())wake=std::async(std::launch::async,[bg]{
                    return vote(bg)>0||outcome(bg).state!=Outcome::unknown;
                });
            }
            io.activate(current.job.window,current.job.opt.titles);
            auto& prev=visited[&current-sessions.data()];
            if(prev)maxGap=std::max(maxGap,now()-prev);
            prev=now();
            if(sessions.size()>1&&prev>=reportAt&&maxGap>0){
                log(0,"Макс. интервал между проверками окна · "+std::to_string(cvRound(maxGap*1000))+" мс");
                maxGap=0;reportAt=prev+15;
            }
            current.tick();
            if(wake.valid()&&wake.get())other.next=0;
            worked=true;break;
        }
        if(!active)return;
        if(!worked)io.wait(25);
    }
}
int testSessions(const std::filesystem::path& data){
    vector<Card> deck={{100,500},{140,1500},{180,2300}};
    std::map<int,Slot> slots;
    if(choose(deck,1500,slots,0)!=1)return 1;
    slots[140].update({2,2});
    if(choose(deck,1500,slots,0)!=0)return 2;
    slots[100].update({7,7});slots[180].update({12,12});
    if(choose(deck,150000,slots,0)!=-1)return 3;
    struct Fake:IO{
        vector<uintptr_t> visited;std::atomic<bool> stop=false;uintptr_t active=0;
        void activate(const Window& w,bool)override{active=w.id;visited.push_back(active);if(visited.size()>=4)stop=true;}
        Mat grab(const Window& w,bool bg)override{
            if(bg)return {};
            if(active!=w.id)throw Lost("Mixed windows");
            return Mat(180,320,CV_8UC4,cv::Scalar::all(100));
        }
        void aim(P)override{throw Lost("Unexpected input");}
        void press(P)override{throw Lost("Unexpected input");}
        void view(int,int,int)override{throw Lost("Unexpected motion");}
        void wait(int)override{}
        string backend()override{return "mock";}
    } io;
    Job one{{1,101},{}},two{{2,102},{}};
    one.opt.world=1;one.opt.level=4;two.opt.infinite=true;two.opt.slot=2;
    Session a(io,one,[](int,const string&){},nullptr,{}),b(io,two,[](int,const string&){},nullptr,{});
    a.slots=slots;a.units.push_back({{100,100}});b.memory.nice=true;
    if(!b.slots.empty()||b.upgradeTarget(10000)>=0||a.upgradeTarget(10000)!=0)return 4;
    a.units[0].deferBlind(3000,now());
    b.units.push_back({{100,100}});
    if(a.upgradeTarget(3200)!=-1||b.upgradeTarget(3200)!=0||
       a.upgradeTarget(4500)!=0||a.units[0].waiting(3000,now()+9))return 202;
    b.units.clear();a.units[0].clearBlind();
    a.units[0].maximum=true;
    a.units.push_back({{110,92},137});a.units.push_back({{126,91},183});
    if(a.upgradeTarget(700000)!=1)return 132;
    a.units[1].lastVisit=1;
    if(a.upgradeTarget(700000)!=2)return 133;
    a.units[2].maximum=true;a.units[1].maximum=true;
    if(a.upgradeTarget(700000)!=-1)return 134;
    a.reset();if(!a.slots.empty()||!a.units.empty()||!b.memory.nice)return 5;
    run(io,{one,two},io.stop,[](int,const string&){},{});
    if(io.visited!=vector<uintptr_t>{1,2,1,2})return 6;
    {
        Recovery r;r.success(10);r.failed();if(r.widen(11))return 160;
        r.failed();if(!r.widen(11)||r.changeView())return 161;
        r.failed();if(!r.changeView()||r.budget(true,true)>=r.budget(false,true))return 162;
        r.success(20);if(r.changeView()||r.widen(45))return 163;
        Budget budget{34243,1200,1800,true,false,false,false,2,7,10};
        if(!budget.improve())return 164;
        budget.alternate=true;if(budget.improve())return 165;
        budget.buildAvailable=false;if(!budget.improve())return 166;
        budget.cash=1100;if(budget.improve())return 167;
        ViewBook book;string key="4_6_"+string(50,'0');
        book.finish(key,{{34,56}},true);
        key.back()='1';if(!book.match(key))return 168;
        key[0]='9';if(book.match(key))return 169;
        ButtonGuard b;b.sent(5);if(b.allow(5.1)||!b.allow(6))return 170;
    }
    MatchTrace window;
    window.points.push_back({1,1,100});
    for(int t:{14,15,51,52})window.observe(t<20?80:60,t);
    if(window.points[0].earlyHp!=80||window.points[0].lateHp!=60)return 197;
    if(data.empty())return 0;
    // Exercise the real session scheduler without injection or screen capture.
    struct VoteQueue:IO{
        std::atomic<bool> stop=false;
        Mat menu;
        size_t count=0;uintptr_t active=0;
        int ms=0;
        std::set<uintptr_t> votes;
        void activate(const Window& w,bool)override{active=w.id;ms+=72;}
        Mat grab(const Window& w,bool bg)override{
            if(bg)return {};
            if(active!=w.id)throw Lost("Cross-window frame");
            return menu;
        }
        void aim(P)override{ms+=28;}
        void press(P p)override{
            if(!votes.insert(active).second||p.x>=160||p.y!=90)throw Lost("Duplicate vote");
            ms+=22+85+30;
            if(votes.size()==count)stop=true;
        }
        void view(int,int,int)override{throw Lost("Motion during voting");}
        void wait(int n)override{ms+=n;if(ms>30000)throw Lost("Vote timeout");}
        string backend()override{return "simulated";}
    };
    for(int n:{10,12}){
        VoteQueue q;q.menu=raw(data/"exit.raw");q.count=n;
        vector<Job> jobs;
        for(int i=1;i<=n;i++){Job j=two;j.window.id=i;j.opt.slot=i;jobs.push_back(j);}
        double t=now();
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.votes.size()!=size_t(n))return 75;
        fprintf(stderr,"%d votes: simulated mouse and wait %d ms; computation %.1f ms\n",n,q.ms,1000*(now()-t));
    }
    struct Replay:IO{
        Mat frame;
        vector<P> clicks;
        std::function<void(P)> action,onAim;
        void activate(const Window&,bool)override{}
        Mat grab(const Window&,bool)override{return frame;}
        void aim(P p)override{if(onAim)onAim(p);}
        void press(P p)override{clicks.push_back(p);if(action)action(p);}
        void view(int,int,int)override{throw Lost("Неожиданный поворот");}
        void wait(int)override{}
        string backend()override{return "replay";}
    } replay;
    Session match(replay,two,[](int,const string&){},nullptr,{});
    replay.frame=raw(data/"exit.raw");match.tick();
    if(replay.clicks.size()!=1||replay.clicks.back().x>=160)return 7;
    match.lastVote=now()-5;match.tick();
    if(replay.clicks.size()!=1)return 40;
    replay.frame=raw(data/"fullring.raw");match.job.opt.turn=false;
    match.tick();
    if(!match.memory.nice||!match.playing)return 8;
    replay.frame=raw(data/"loss270-1280.raw");match.tick();match.tick();
    if(replay.clicks.size()!=2||replay.clicks.back()!=P(136,150)||match.memory.losses!=1)return 9;
    match.resultSeen=false;match.tick();
    if(match.memory.losses!=1||replay.clicks.size()!=2)return 41;
    replay.frame=Mat(180,320,CV_8UC4,cv::Scalar::all(0));match.tick();
    if(!match.resultSeen||match.playing==false||replay.clicks.size()!=2)return 42;
    replay.frame=raw(data/"exit.raw");match.tick();
    if(replay.clicks.size()!=3||replay.clicks.back().x<=160||match.resultSeen)return 30;
    match.lastVote=now()-2;replay.frame=raw(data/"fullring.raw");match.tick();
    if(!match.playing||match.memory.awaiting||match.memory.nice)return 46;
    replay.frame=raw(data/"placed720.raw");
    match.buy({206,1000},{{105,85}});
    if(!match.slots[206].full()||replay.clicks.size()!=3)return 31;
    replay.frame=raw(data/"panel40.raw");
    match.playing=true;match.units.push_back({{165,86},206});match.panelIndex=0;
    replay.action=[&](P pos){
        if(pos==P(253,127)){
            // Use a real lower balance on the following frame.
            auto paid=raw(data/"placed1440.raw");
            Rect amount=viewport(paid,.436,.167,.128,.066);
            paid(amount).copyTo(replay.frame(amount));
        }else if(pos==P(308,53))replay.frame=raw(data/"fullring.raw");
        else throw Lost("Лишний клик по панели");
    };
    if(panel(replay.frame).price!=1800)return 32;
    match.tick();
    if(replay.clicks.size()<4||replay.clicks[3]!=P(253,127))return 35;
    if(match.upgrades!=1)return 33;
    replay.frame=raw(data/"panel40.raw");match.panelIndex=0;match.units[0].next=0;replay.action={};
    match.tick();
    if(match.upgrades!=1||match.units[0].miss!=1)return 34;
    replay.frame=raw(data/"placed720.raw");
    match.pending=Card{206,1000};
    match.settle();match.settle();match.settle();
    if(match.cancelTries!=1)return 36;
    match.lastCancel=now()-2;match.settle();
    if(match.cancelTries!=2)return 90;
    replay.frame=raw(data/"fullring.raw");match.settle();
    if(match.pending)return 37;
    if(std::filesystem::exists(data/"win401.raw")){
        match.reset();replay.clicks.clear();
        replay.frame=raw(data/"win401.raw");match.tick();match.tick();
        if(replay.clicks!=vector<P>{P(136,150)}||match.memory.wins!=1)return 43;
        replay.frame=raw(data/"6559.raw");match.tick();
        if(replay.clicks.size()!=2||match.resultSeen)return 44;
        match.lastVote=now()-2;replay.frame=raw(data/"fullring.raw");match.tick();
        if(!match.playing||match.memory.awaiting)return 45;
    }
    {
        Replay ui;
        vector<string> messages;
        Session test(ui,two,[&](int,const string& msg){messages.push_back(msg);},nullptr,{});
        test.playing=true;test.panelIndex=0;
        test.units.push_back({{165,86},206});
        auto original=raw(data/"panel40.raw"),poor=original.clone();
        auto lowCash=raw(data/"placed1440.raw");
        Rect amount=viewport(poor,.436,.167,.128,.066);
        lowCash(amount).copyTo(poor(amount));
        ui.frame=poor.clone();
        int closes=0;
        ui.onAim=[&](P pos){
            if(pos==P(308,53))ui.frame(Rect(304*8,49*8,9*8,9*8)).setTo(cv::Scalar::all(0));
            if(pos==P(231,93)&&closes<2)ui.frame=poor.clone();
        };
        ui.action=[&](P pos){
            if(pos!=P(308,53))throw Lost("Неожиданный клик при нехватке денег");
            if(++closes==2)ui.frame=raw(data/"fullring.raw");
        };
        test.tick();
        if(closes!=2||test.panelIndex!=-1||messages.empty()||messages[0].find("$1179")==string::npos||messages[0].find("$1800")==string::npos)return 70;
        ui.onAim={};ui.action={};ui.clicks.clear();messages.clear();
        test.panelIndex=0;test.units[0].next=0;
        ui.frame=poor.clone();ui.frame(amount).setTo(cv::Scalar::all(0));
        test.tick();
        if(test.panelIndex!=0||ui.clicks.size()!=2||messages[0].find("Баланс не распознан")==string::npos)return 71;
        ui.frame=original.clone();ui.clicks.clear();test.units[0].next=0;
        ui.onAim=[&](P pos){
            if(pos==P(253,127))ui.frame(amount).setTo(cv::Scalar::all(0));
        };
        ui.action=[&](P pos){
            if(pos==P(253,127))ui.frame=poor.clone();
            else if(pos==P(308,53))ui.frame=raw(data/"fullring.raw");
            else throw Lost("Неверная кнопка");
        };
        test.tick();
        if(test.upgrades!=1||ui.clicks.empty()||ui.clicks[0]!=P(253,127))return 72;
        test.units[0].price=1800;test.units[0].next=0;test.units[0].priceUntil=now()+6;
        if(test.upgradeTarget(1179)!=-1||test.upgradeTarget(2000)!=0)return 73;
        test.units[0].priceUntil=now()-1;
        if(test.upgradeTarget(1179)!=0)return 74;
        // Render a five-digit balance over a clean captured panel.
        ui.frame=original.clone();ui.clicks.clear();ui.onAim={};
        auto money=ui.frame(amount);money.setTo(cv::Scalar::all(0));
        auto renderCash=[&](string label){
        money.setTo(cv::Scalar::all(0));
        for(int i=0;i<int(label.size());i++){
            int left=money.cols/2-7+(2*i-int(label.size())+1)*21/2;
            if(label[i]==','){
                money(Rect(left+4,45,6,9)).setTo(cv::Scalar(40,200,0,255));continue;
            }
            for(auto& glyph:digits)if(glyph.c==label[i]){
                for(int bit=0;bit<252;bit++)
                    if((glyph.bits[bit/64]>>(bit%64))&1)
                        money.at<B>(34+bit/14,left+bit%14)=B(40,200,0,255);
                break;
            }
        }
        };
        renderCash("$3,317,015");if(balance(ui.frame)!=3317015)return 203;
        renderCash("$123,456,789");if(balance(ui.frame)!=123456789)return 204;
        renderCash("$3,31,7015");if(balance(ui.frame)!=-1)return 205;
        renderCash("$34,243");if(balance(ui.frame)!=34243)return 153;
        Mat obscured=ui.frame.clone();
        // One price glyph partly hidden. The framed amount should still be distinguishable from MAX.
        auto button=obscured(Rect(1952,968,144,96));
        button(Rect(66,43,20,13)).setTo(cv::Scalar::all(0));
        if(panel(obscured).offer||!priceLayout(obscured,panel(obscured)))return 177;
        Mat noPrice=obscured.clone();noPrice(Rect(1952,968,144,96)).setTo(cv::Scalar::all(0));
        if(priceLayout(noPrice,panel(noPrice)))return 178;
        test.panelIndex=0;test.units[0].next=0;
        test.tick();
        if(test.upgrades!=2||ui.clicks.empty()||ui.clicks.front()!=P(253,127))return 154;
        ui.clicks.clear();ui.frame=obscured.clone();test.panelIndex=0;
        ui.onAim=[&](P pos){
            if(pos==P(253,127))ui.frame(Rect(1952,968,144,96)).setTo(cv::Scalar::all(0));
            if(pos==P(231,93)&&ui.clicks.empty())ui.frame=obscured.clone();
        };test.units[0].next=0;
        test.tick();
        if(test.upgrades!=3||ui.clicks.empty()||ui.clicks.front()!=P(253,127))return 179;
        ui.onAim={};ui.clicks.clear();ui.frame=raw(data/"fullring.raw");test.panelIndex=-1;
        auto purchaseAction=ui.action;ui.action={};test.upgrade(0,ui.frame);
        if(test.awaitPanel!=0||ui.clicks.size()!=1)return 180;
        ui.frame=original.clone();ui.action=purchaseAction;test.tick();
        if(test.awaitPanel!=-1||test.upgrades!=4||ui.clicks.size()<2||ui.clicks[1]!=P(253,127))return 181;
    }
    {
        // The price border bleeds into the crop.
        Mat sample;
        sample=raw(data/"panel40.raw").clone();
        sample(Rect(1952,968,144,5)).setTo(cv::Scalar(0,255,0,255));
        if(panel(sample).price!=1800)return 151;
    }
    // Replay a complete purchase. Use a frame with a verified portal and a high-resolution hotbar.
    auto scene=scaled(raw(data/"517fecde.raw"),2560,1440).clone();
    auto hud=raw(data/"fullring.raw");
    for(auto r:{Rect(770,70,1020,232),Rect(770,1160,1020,260)})
        hud(r).copyTo(scene(r));
    struct Purchase:IO{
        Mat viewFrame,receipt;
        P hover,spot;
        bool selected=false,bought=false,valid=true;
        void activate(const Window&,bool)override{}
        Mat grab(const Window&,bool)override{
            Mat f=viewFrame.clone();
            if(hover==P(11,142))f(Rect(0,1040,190,166)).setTo(cv::Scalar::all(0));
            if(selected&&hover.y<140&&hover.y>42){
                if(lag>0){--lag;return f;}
                if(valid)f(viewport(f,.436,.167,.128,.066)).setTo(cv::Scalar::all(0));
                auto r=Rect((hover.x-2)*8,(hover.y-7)*8,40,64);
                f(r).setTo(valid?cv::Scalar(2,240,2,255):cv::Scalar(2,5,240,255));
            }
            if(bought){
                Rect roi=viewport(f,.436,.167,.128,.066);
                receipt(roi).copyTo(f(roi));
            }
            return f;
        }
        void aim(P p)override{hover=p;}
        void press(P p)override{
            if(p==P(11,142)){++toggles;return;}
            if(p==P(137,161)){if(++presses>ignore)selected=!selected;return;}
            if(!selected||!valid||hover!=p)throw Lost("Неожиданный клик на поле");
            spot=p;selected=false;bought=true;
        }
        void view(int,int,int)override{throw Lost("Неожиданный поворот");}
        void wait(int)override{}
        string backend()override{return "replay";}
        int presses=0,ignore=1,toggles=0,lag=2;
    } purchase;
    purchase.viewFrame=scene;purchase.receipt=raw(data/"placed1440.raw");
    two.opt.turn=false;
    Session combat(purchase,two,[](int,const string& msg){fprintf(stderr,"%s\n",msg.c_str());},nullptr,{});
    combat.playing=true;combat.tick();
    if(purchase.presses!=1||purchase.bought||combat.pending)return 91;
    combat.slots[137].next=0;
    combat.tick();
    if(purchase.presses!=2||!purchase.bought||combat.owned.size()!=1||combat.plan.blocked.at<uchar>(purchase.spot))return 38;
    // Delayed speed HUD keeps showing 1x. Revisit after a minute of failed builds.
    Rect speedArea(0,1040,190,166);
    hud(speedArea).copyTo(purchase.viewFrame(speedArea));
    purchase.bought=false;
    combat.tick();
    if(purchase.toggles!=1)return 86;
    combat.lastBuy=now()-65;combat.lastProbe=now();combat.slots[137].miss=5;
    combat.reject(purchase.spot,12);
    combat.tick();
    if(!purchase.bought||combat.owned.size()!=2||purchase.toggles!=1)return 87;
    purchase.bought=false;
    if(combat.adjustSpeed(scene)||purchase.toggles!=1)return 96;
    auto fast=scene.clone();
    purchase.receipt(speedArea).copyTo(fast(speedArea));
    if(speed(fast)!=2)return 99;
    auto whiteFast=fast.clone();
    for(int y=1040;y<1206;y++)for(int x=0;x<190;x++){
        auto& c=whiteFast.at<B>(y,x);
        if(c[2]>155&&c[1]>113&&c[0]<88&&c[2]>=c[1])c=B(255,255,255,255);
    }
    if(speed(whiteFast)!=2)return 100;
    combat.speedDue=now()-1;
    Session delayed(purchase,two,[](int,const string&){},nullptr,{});
    delayed.owned.push_back(purchase.spot);delayed.speedTries=1;
    if(delayed.adjustSpeed(whiteFast)||!delayed.switched||purchase.toggles!=1)return 101;
    if(!combat.adjustSpeed(scene)||purchase.toggles!=2)return 97;
    if(combat.adjustSpeed(scene)||purchase.toggles!=2)return 98;
    combat.speedDue=now()-1;
    if(combat.adjustSpeed(fast)||purchase.toggles!=2||!combat.switched)return 152;
    combat.reject({88,88},2);combat.reject({99,99},12);
    combat.refreshSites(now()+3);
    if(combat.failed.size()!=1||combat.failed.front()!=P(99,99))return 88;
    combat.reset();
    if(!combat.failed.empty()||!combat.rejected.empty()||combat.speedTries)return 89;
    purchase.bought=purchase.valid=false;
    combat.reset();combat.playing=true;combat.tick();
    if(purchase.bought||purchase.selected||!combat.owned.empty()||combat.failed.empty())return 39;
    purchase.selected=false;purchase.presses=0;purchase.ignore=10;
    combat.reset();combat.playing=true;combat.tick();
    if(purchase.presses!=1||!combat.failed.empty()||!combat.owned.empty())return 81;
    // A late preview from our own last selection must not get toggled off.
    purchase.selected=purchase.valid=true;purchase.bought=false;
    combat.slots[137].next=0;
    combat.tick();
    if(!purchase.bought||purchase.presses!=1||combat.owned.size()!=1)return 146;
    {
        // Delayed debit in window A, a new ballot in B. No repeated purchase or shared state.
        Session late(purchase,one,[](int,const string&){},nullptr,{});
        late.shared=late.playing=true;late.plan=analyze(scene);late.accepted=1;
        late.pending=Card{137,1200};late.receipt=PurchaseProof{*late.pending,{111,101},2000,false};
        late.receiptDeadline=now()-1;
        Replay other;other.frame=raw(data/"6559.raw");
        Session ballot(other,two,[](int,const string&){},nullptr,{});
        ballot.shared=true;ballot.resultSeen=true;ballot.tick();
        if(other.clicks.size()!=1||!late.receipt||!ballot.voted)return 171;
        int clicks=purchase.presses;late.tick();
        if(late.owned.size()!=1||late.receipt||purchase.presses!=clicks||!ballot.owned.empty())return 172;
        QTemporaryDir tmp;
        if(!tmp.isValid())return 173;
        auto dir=std::filesystem::path(tmp.path().toStdWString());
        if(!saveFailure(dir,1,12,"test",scene)||!std::filesystem::exists(dir/"window-1-0.png"))return 174;
        ViewBook book;book.path=dir/"views";book.finish(late.plan.signature(),late.owned,true);
        ViewBook copy;copy.path=book.path;copy.load();
        if(!copy.match(late.plan.signature()))return 175;
        copy.finish(late.plan.signature(),late.owned,false);
        if(copy.match(late.plan.signature()))return 176;
    }
    {
        Session retry(purchase,two,[](int,const string&){},nullptr,{});
        retry.failedBuild({114,13000},{66,68},18);
        if(choose({{114,13000},{160,10000}},34243,retry.slots,now())!=1)return 194;
        retry.failedBuild({160,10000},{76,68},18);
        if(!retry.recovery.widen(now())||retry.failed.size()!=2)return 195;
        retry.units.push_back({{81,56},137});retry.units.back().maximum=true;
        retry.discover(scene);
        if(retry.units.size()!=1||retry.upgradeTarget(34243)!=-1)return 196;
        retry.slots[137].update({3,3});retry.detachView();
        if(retry.lostUnits!=3||!retry.units.empty()||!retry.slots[137].full())return 198;
    }
    // A one-frame OCR dip must not confirm a debit. A delayed receipt prevents a duplicate.
    PurchaseProof proof{{137,1200},{111,101},2000,false};
    if(proof.observe(800,false,false)||proof.observe(2000,false,false)||
       proof.observe(800,false,false)||!proof.observe(800,false,false))return 124;
    combat.reset();combat.playing=true;combat.plan=analyze(scene);combat.accepted=1;
    combat.pending=Card{137,1200};combat.receipt=PurchaseProof{*combat.pending,{111,101},2000,false};
    combat.receiptDeadline=now()+5;
    purchase.bought=false;combat.tick();
    purchase.bought=true;combat.tick();combat.tick();
    if(combat.owned.size()!=1||combat.pending||combat.receipt||purchase.presses!=1)return 125;
    Mat blank(1440,2560,CV_8UC4,cv::Scalar::all(0)),thin=blank.clone();
    thin(Rect(801,660,7,20)).setTo(cv::Scalar(0,240,0,255));
    if(!preview(blank,thin,{100,85})||preview(thin,thin,{100,85}))return 82;
    thin(Rect(789,660,8,16)).setTo(cv::Scalar(0,0,255,255));
    if(preview(blank,thin,{100,85}))return 83;
    Mat floor(1440,2560,CV_8UC4,cv::Scalar(68,76,94,255));
    Mat translucent=floor.clone();
    Rect body(786,630,28,52);
    translucent(body).setTo(cv::Scalar(75,150,106,255));
    auto tint=inspectSite(floor,translucent,{100,85});
    if(tint!=Hint::tinted||!verified(tint,tint,{},{}))return 92;
    translucent(Rect(790,634,9,8)).setTo(cv::Scalar(2,2,245,255));
    if(!positive(inspectSite(floor,translucent,{100,85})))return 155;
    translucent(body).setTo(cv::Scalar(146,145,150,255));
    auto neutral=inspectSite(floor,translucent,{100,85});
    if(neutral!=Hint::model||verified(neutral,neutral,{},{})||
       !verified(neutral,neutral,{0,2},{0,2})||verified(neutral,neutral,{2,2},{2,2}))return 93;
    translucent(body).setTo(cv::Scalar(75,90,160,255));
    if(inspectSite(floor,translucent,{100,85})!=Hint::blocked||
       verified(tint,Hint::blocked,{1,2},{1,2}))return 94;
    if(inspectSite(floor,floor,{100,85})!=Hint::none)return 95;
    Replay ignored;ignored.frame=raw(data/"loss270-1280.raw");
    Session again(ignored,two,[](int,const string&){},nullptr,{});
    again.tick();again.lastReplay=now()-7;again.tick();
    if(ignored.clicks.size()!=2||again.memory.losses!=1)return 84;
    if(choose({{137,1200},{160,10000}},2200,{},now())!=0)return 85;
    return 0;
}
}
