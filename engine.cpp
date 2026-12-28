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
#include <thread>
#include <mutex>
#include <numeric>
#include "camera_school.inc"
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
    void update(Counter c){
        // No selling in an automated match. Ignore stale counters and never
        // discard confirmed purchases just because the camera moved.
        if(c.limit<=0||c.count<0||c.count>c.limit||c.count<made)return;
        if(limit>0&&limit!=c.limit)return;
        limit=c.limit;made=c.count;
    }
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
    CameraSchool* school=nullptr;
    vector<CameraSchool::Sample> steps;
    string cameraView,finalViewKey;
    int guided=0;
    int learnedPitch=0;
    bool cameraFrozen=false;
    void teach(bool win){
        if(!school||(!cameraFrozen&&steps.empty()))return;
        double duration=history.start>0?now()-history.start:0;
        double reward=0;
        if(cameraFrozen){
            reward=win?1.:.16+.08*std::min(3,deployedCount())+.06*std::min(3,upgrades)
                +.27*std::min(1.,duration/(job.opt.infinite?240.:120.));
        }
        if(!win&&cameraFrozen&&job.opt.infinite&&history.wave)
            reward=.6*reward+.4*history.progress(std::min(1.,duration/600.),true);
        if(!win&&!job.opt.infinite){
            // Surviving on one tower is not a successful campaign opening.
            reward=std::min(reward,deployedCount()>=3?.48:deployedCount()==2?.30:.12);
        }
        // The outcome of an opening cannot be inferred from an intended click.
        int action=cameraFrozen&&duration>=12?history.executed:-1;
        double strategyReward=win?1.:std::clamp(duration/(job.opt.infinite?600.:240.),0.,1.)*(job.opt.infinite?1.:.35);
        if(!win&&job.opt.infinite)strategyReward=history.progress(strategyReward,true);
        if(action>=0&&!history.openingKey.empty())
            report(string("Старт · подтверждённое действие для обучения · ")+(action?"улучшение":"постановка"));
        if(!school->train(steps,reward,finalViewKey,history.openingKey,action,strategyReward))report("Не удалось сохранить обучение камеры");
        else report("Камера · опыт карты "+CameraSchool::key(job.opt)+" · движений "+std::to_string(steps.size())+
            " · оценка "+std::to_string(cvRound(100*reward))+" · всего примеров "+std::to_string(school->samples.size()));
        steps.clear();
    }
    ViewBook book;
    Recovery recovery;
    Geometry geometry;
    bool fromMemory=false;
    int lostUnits=0;
    vector<Unit> offscreen;
    bool preferUpgrade=false;
    int deployedCount()const{
        int total=0;
        for(auto& [key,slot]:slots)total+=slot.made;
        return std::max(total,int(owned.size()));
    }
    void relink(Unit& current,const Panel& p){
        if(current.slot||current.verifiedPanel||p.name.empty()||p.level<1||cv::countNonZero(p.name)<13)return;
        auto found=offscreen.end();
        for(auto it=offscreen.begin();it!=offscreen.end();++it){
            if(it->title.empty()||it->level!=p.level||!it->identifies(p))continue;
            if(found!=offscreen.end())return;
            found=it;
        }
        if(found==offscreen.end())return;
        auto base=current.base;int offset=current.offset;
        current=*found;current.base=base;current.offset=offset;current.next=0;current.miss=0;
        offscreen.erase(found);lostUnits=std::max(0,lostUnits-1);
        report("Юнит снова найден · уровень "+std::to_string(current.level));
    }
    void missCard(Slot& s){
        s.miss=std::min(16,s.miss+1);
        if(s.miss<2)return;
        preferUpgrade=true;
        s.next=std::max(s.next,now()+std::min(90.,(s.made?18.:4.)*(1+(s.miss-2)/2)));
        if(s.miss==2)report("Две неудачи · меняю карточку или проверяю улучшение");
    }
    double lastReframe=-100;
    void detachView(){
        lostUnits=0;
        for(const auto& item:slots)lostUnits+=item.second.made;
        for(auto u:units)if(u.slot){u.base={};offscreen.push_back(u);}
        if(lostUnits)report("Камера изменилась · сохраняю юнитов "+std::to_string(lostUnits));
        clearSites();owned.clear();units.clear();lastScan=0;geometry={};fromMemory=false;
        panelIndex=awaitPanel=-1;chain=false;lockedRoad.release();lastLock=0;
    }
    void failedBuild(Card card,P site,double timeout){
        auto& slot=slots[card.x];
        slot.next=now()+std::min(8.,2.+slot.miss);
        missCard(slot);
        recovery.failed();buildNext=false;
        if(slot.made&&slot.miss>=2){
            slot.next=std::max(slot.next,now()+60.);
            if(slot.miss==2)report("Нет подтверждения повторной покупки · пауза карточки 60 с");
        }
        if(site.x)reject(site,std::max(timeout,slot.miss>=2?90.:40.));
    }
    ButtonGuard mapClick;
    P menuTarget{};
    bool shared=false,chain=false;
    int imageIndex=0,unreadable=0;
    double lastImage=-100;
    void failure(const string& why,const Mat& f,bool transition=false){
        report(why);
        if(!job.opt.diagnostics||memory.file.empty()||now()-lastImage<(transition?1:6))return;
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
    int storyPitch=0,storyMoves=0;
    double closeAfter=0,awaitPanelUntil=0;
    int awaitPanel=-1,awaitOffset=0;
    std::optional<Card> pending;
    std::optional<PurchaseProof> receipt;
    double receiptDeadline=0;
    int badViews=0,visit=0,unseen=0;
    bool buildNext=false,closing=false;
    // Confirmed prices by card and level are local to this match. They only
    // postpone visits. Spending still requires a current panel and balance.
    struct Quote {int cost;double until;};
    std::map<std::pair<int,int>,Quote> quotes;
    int knownPrice(const Unit& u)const{
        if(u.price>0&&u.priceUntil>now())return u.price;
        auto found=quotes.find({u.slot,std::max(1,u.level)});
        return found==quotes.end()||found->second.until<=now()?0:found->second.cost;
    }
    bool openingBuild(int pick)const{
        return pick>=0&&deployedCount()<3&&recovery.misses<2&&!pending&&!receipt;
    }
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
        resultAt=stalledAt=0;recoveryChecks=0;offscreen.clear();preferUpgrade=false;quotes.clear();closing=false;zeroAt=lostHudAt=0;steps.clear();cameraView.clear();finalViewKey.clear();guided=0;learnedPitch=0;cameraFrozen=false;
        postedMenu={};menuUntil=0;playing=resultSeen=voted=switched=chain=false;
        geometry={};fromMemory=false;lostUnits=0;lastReframe=-100;recovery.success(now());mapClick.reset();unreadable=0;awaitPanel=-1;
        replayMiss=0;replayTries=voteTries=speedTries=turns=accepted=upgrades=empty=zoom=0;panelIndex=-1;closeAfter=0;
        lastBuy=lastUpgrade=lastScan=lastVote=lastReplay=started=0;begin=now();
        pending.reset();cancelTries=0;
        plan={};history={};buildNext=false;visit=unseen=0;lockedRoad.release();lastLock=0;recent.reset();receipt.reset();badViews=0;triedOverview=false;storyPitch=storyMoves=0;missingExit=0;lastProbe=speedDue=0;clearSites();units.clear();owned.clear();slots.clear();
    }
    Mat read(int wait=0){
        if(wait)io.wait(wait);
        return io.grab(job.window);
    }
    int replayMiss=0;
    // A hovered YES can lose its text. Require the same end banner and
    // retain the green outline and red companion at their original positions.
    static bool replayFrame(const Mat& clean,const Mat& hover,const EndScreen& end){
        if(clean.empty()||clean.size()!=hover.size()||!end.yes.x)return false;
        auto check=outcome(hover);
        if(check.state!=end.state)return false;
        if(check.yes.x)return dist(check.yes,end.yes)<=3;
        for(bool red:{false,true}){
            int cx=red?320-end.yes.x:end.yes.x;
            int half=cvRound((160-end.yes.x)/1.30);
            if(half<10||half>40)return false;
            Rect box=viewport(clean,(cx-half-2)/320.,(end.yes.y-10)/180.,(2*half+4)/320.,20./180);
            int total=0,same=0;
            auto edge=[&](B c){
                int channel=red?2:1;
                return c[channel]>65&&c[channel]>1.45*std::max(c[0],c[3-channel]);
            };
            for(int y=box.y;y<box.br().y;y++)for(int x=box.x;x<box.br().x;x++){
                if(std::abs(x*320./clean.cols-cx)<half*.65&&std::abs(y*180./clean.rows-end.yes.y)<4)continue;
                if(!edge(clean.at<B>(y,x)))continue;
                ++total;same+=edge(hover.at<B>(y,x));
            }
            if(total<box.width||same*2<total)return false;
        }
        return true;
    }
    void observeEnd(const EndScreen& end){
        bool win=end.state==Outcome::win;
        if(!resultSeen){
            if(!memory.awaiting){
                if(tutor&&job.opt.learn)tutor->finish(history,job.opt.infinite,win,now());
                bool held=job.opt.infinite&&history.start>0&&now()-history.start>=180&&deployedCount()>=3&&upgrades>0;
                teach(win);
                book.finish(plan.signature(),owned,win||held);
                if(school&&cameraFrozen)school->known.finish(plan.signature(),owned,win||held);
                if(held&&!win)report("Endless · сохраняю проверенные позиции длинного матча");
                if(win){
                    memory.wins++;
                    if(!owned.empty()){memory.pose=plan.signature();memory.spots=owned;memory.steps=turns;}
                }else{
                    memory.losses++;
                    if(memory.pose==plan.signature()){memory.pose.clear();memory.spots.clear();memory.steps=0;}
                }
                if(playing)report("Итог матча · постановок "+std::to_string(deployedCount())+
                    (history.wave?" · волна "+std::to_string(history.wave):"")+
                    " · улучшений "+std::to_string(upgrades)+" · "+(win?"победа":"поражение"));
                memory.awaiting=true;memory.save();
            }
            resultSeen=true;resultAt=now();
            report(string(win?"Победа":"Поражение")+" · всего "+std::to_string(memory.wins)+" / "+std::to_string(memory.losses));
        }
        if(!(win?job.opt.win:job.opt.loss))finished=true;
    }
    double retryDelay()const{return std::min(1.5,.48+.17*replayTries);}
    bool replayReady(double t)const{return !replayTries||t-lastReplay>=retryDelay();}
    void retry(const EndScreen& end){
        if(finished)return;
        if(replayTries||!end.yes.x||!(end.state==Outcome::win?job.opt.win:job.opt.loss)){
            observeEnd(end);
            if(finished)return;
        }
        auto deferReplay=[&](const Mat& f){
            observeEnd(end);
            ++replayMiss;
            next=now()+std::min(.65,.14*replayMiss);
            if(replayMiss==1||replayMiss%4==0)failure("Повтор · не подтверждены обе кнопки",f);
        };
        if(!end.yes.x){deferReplay(read());return;}
        if(!replayReady(now())){next=lastReplay+retryDelay();return;}
        auto clean=read(shared?35:65);
        auto confirm=outcome(clean);
        if(confirm.state!=end.state||!confirm.yes.x||dist(confirm.yes,end.yes)>3){
            io.aim({160,90});deferReplay(clean);return;
        }
        // Aim inside the left quarter, away from the caption in the centre.
        P point=confirm.yes;
        if(shared)point.x-=std::max(2,(160-point.x)/4);
        io.aim(point);auto hover=read(shared?45:75);
        if(!replayFrame(clean,hover,confirm)){
            io.aim({160,90});deferReplay(hover);return;
        }
        io.press(point);lastReplay=now();replayTries++;replayMiss=0;
        // Commit statistics after the time-critical click, once per result.
        observeEnd(end);
        io.aim({160,90});
        if(shared){
            report("YES · обычный клик "+std::to_string(replayTries)+" · проверю в фоне");
            next=lastReplay+retryDelay();return;
        }
        io.wait(90);
        auto after=outcome(read(235));
        string status=after.state==end.state&&after.yes.x>0?
            " · кнопка осталась, перепроверю":" · жду загрузку или выбор";
        report("YES · попытка "+std::to_string(replayTries)+status);
        next=now()+.45;
    }
    P postedMenu{};
    bool menuUnsupported=false;
    double menuUntil=0;
    bool tryMenu(P hint){
        if(!hint.x||menuUnsupported||finished||(voted&&!resultSeen)||now()<menuUntil)return false;
        auto f=io.snapshot(job.window);
        if(f.empty()||outcome(f).state!=Outcome::unknown)return false;
        int offset=job.opt.infinite?vote(f):0;
        P verified=job.opt.infinite?(offset?P(160+offset,90):P{}):menu(f,job.opt.world,job.opt.level);
        if(verified!=hint)return false;
        if(postedMenu==hint){
            menuUnsupported=true;postedMenu={};
            report("Меню не изменилось · переключаю окно на обычные клики");
            next=0;return false;
        }
        if(resultSeen){report("Повтор подтверждён · появилось меню");reset();}
        P button=job.opt.infinite?P(160+(memory.nice?offset:-offset),90):hint;
        if(!io.backgroundMenu(job.window,button))return false;
        if(postedMenu.x)report("Подтверждён переход меню после фонового клика");
        postedMenu=hint;next=menuUntil=now()+(job.opt.infinite?1.1:.65);
        report(job.opt.infinite?"Голос в фоне · проверю экран":"Выбор карты в фоне · проверю экран");
        return true;
    }
    void ballot(int dx){
        if(resultSeen){report("Повтор подтверждён · появилось меню");reset();}
        if(voted&&now()-lastVote>8&&voteTries<3){voted=false;report("Голосование не закрыто · проверяю повторно");}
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
        learnedPitch+=y;
        if(school&&!cameraFrozen&&!cameraView.empty()){
            CameraSchool::Sample action{cameraView,x,y,wheel};
            cameraView.clear();
            if(CameraSchool::valid(action)){
                if(steps.size()==12)steps.erase(steps.begin());
                steps.push_back(action);
            }
        }
    }
    const ViewBook::View* knownView(const string& signature)const{
        if(school)if(auto v=school->known.match(signature))return v;
        return book.match(signature);
    }
    bool fixedScene(const Mat& f,const Plan& live)const{
        return geometry.usable(f,live,now())||(!owned.empty()&&geometry.sameLane(f,live));
    }
    bool ready(const Plan& p){
        return p.usable(job.opt.infinite)&&!p.sites({},{},job.opt.infinite).empty();
    }
    bool newPose(const Mat& frame,Plan a){
        if(urgent())return false;
        if(!job.opt.turn||!owned.empty()){
            if(!ready(a)){report("Нужен обзор дороги и выхода");return false;}
        }else{
            if(!started)started=now();
            if(school&&!cameraFrozen&&!a.road.empty()){
                cameraView=CameraSchool::encode(frame,a);
                bool repeated=std::any_of(steps.begin(),steps.end(),[&](const auto& s){
                    return CameraSchool::distance(cameraView,s.view)<.4;
                });
                if(guided<4&&!repeated&&!a.roof&&!a.exits()&&(job.opt.unlimited||now()-started<=45)){
                    auto cmd=school->predict(cameraView);
                    if(cmd&&(job.opt.infinite||cmd->reward>=.72)&&zoom+cmd->wheel>=-6&&zoom+cmd->wheel<=2&&
                       learnedPitch+cmd->dy>=-54&&learnedPitch+cmd->dy<=(job.opt.infinite?110:22)){
                        ++guided;storyPitch+=cmd->dy;
                        if(job.opt.infinite)triedOverview=true;
                        report("Камера · движение по опыту карты "+CameraSchool::key(job.opt)+" · шаг "+std::to_string(guided));
                        move(cmd->dx,cmd->dy,cmd->wheel);return false;
                    }
                }
            }
            if(!job.opt.infinite){
                // Campaign maps often spawn facing the exit. Never discard a playable
                // view to search for a junction that a single lane may not have.
                if(!ready(a)){
                    if(!job.opt.unlimited&&now()-started>45){report("Поиск остановлен через 45 с");finished=true;return false;}
                    int step=storyMoves++;
                    bool lost=cv::countNonZero(a.road)<290&&a.gates.empty();
                    if(step%6==5)failure("Проверяю обзор дороги и выхода",frame);
                    if(a.roof&&zoom<2){
                        report("Перекрыт обзор · приближаю камеру");
                        move(0,0,1);return false;
                    }
                    if(lost&&storyPitch>-54&&((step==0||step%10==7)||storyPitch>0)){
                        int dy=std::max(-27,-54-storyPitch);
                        storyPitch+=dy;
                        report("Дорога вне кадра · поднимаю взгляд");
                        move(0,dy);return false;
                    }
                    // Sweep horizontally at a fixed tilt; alternate bounded pitch
                    // bands only after checking adjacent directions.
                    if(step%8==7){
                        int target=storyPitch<0?0:storyPitch==0?22:-22;
                        int dy=std::clamp(target-storyPitch,-27,27);
                        storyPitch+=dy;move(0,dy);return false;
                    }
                    // Alternate a coarse sweep with a finer pass. A wall must
                    // not trigger a new tilt on every few visits.
                    int dx=lost?(step%6<3?130:85):76;
                    for(auto& gate:a.gates)if(gate.exit){
                        dx=gate.center.x<160?-24:24;break;
                    }
                    if((step%8==4||step==1)&&zoom>-2&&!a.exits()&&!a.roof){move(0,0,-1);return false;}
                    report("Ищу выход по горизонтали · обзор "+std::to_string(step+1));
                    move(dx,0);
                    if(crowded&&lost&&!urgent()){
                        auto after=read(70);
                        if(board(after)&&healthPercent(after)>0&&outcome(after).state==Outcome::unknown&&
                           !vote(after)&&!panel(after).open&&placed(after).limit<0){
                            auto view=analyze(after,model,false);
                            if(!view.roof&&!view.exits()&&view.gates.empty()&&cv::countNonZero(view.road)<200&&!urgent()){
                                if(school&&!cameraFrozen)cameraView=CameraSchool::encode(after,view);
                                move(76,0);
                            }
                        }
                    }
                    return false;
                }
            }else{
            if(a.roof){
                report("Обзор перекрыт · приближаю");
                move(0,0,2);if(analyze(read(),model,job.opt.infinite).roof)move(0,-40);return false;
            }
            if(job.opt.infinite&&!triedOverview&&!a.ring&&!ready(a)){
                triedOverview=true;
                report("Endless · проверяю вид сверху и схему дорог");
                bool hadView=ready(a);
                move(0,48,-4);
                auto tilted=read(100);
                if(!board(tilted)||vote(tilted)||outcome(tilted).state!=Outcome::unknown)return false;
                Plan candidate=analyze(tilted,model,true);
                if(candidate.roof||(hadView&&(!ready(candidate)||candidate.score<a.score))){
                    move(0,-48,4);
                    return false;
                }
                a=candidate;
                if(school&&!cameraFrozen)cameraView=CameraSchool::encode(tilted,a);
            }
            // Probe a second pitch only before buying. Restore the better verified view.
            if(job.opt.infinite&&!a.ring&&!turns&&zoom==-4&&accepted==0&&!ready(a)&&!crowded){
                move(0,55);
                auto top=read(100);
                if(!board(top)||vote(top)||outcome(top).state!=Outcome::unknown)return false;
                Plan high=analyze(top,model,true);
                if(high.roof||(ready(a)&&(!ready(high)||high.score<a.score))){
                    move(0,-55);accepted=-2;return false;
                }
                a=high;accepted=-2;
                if(school&&!cameraFrozen)cameraView=CameraSchool::encode(top,a);
            }
            if(!turns&&!accepted&&zoom==0&&(!ready(a)||(a.score<225&&!knownView(a.signature())))){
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
                if(zoom<-5&&empty%4==3){move(0,0,2);++empty;return false;}
                if(empty%9==7){move(0,0,zoom>-4?-2:1);empty++;return false;}
                // A near-complete loop may only be missing the lamps behind the HUD.
                if(job.opt.infinite&&a.entries()>=2&&a.forks.size()>=3&&empty%4==0&&zoom>-6){
                    move(0,0,-1);empty++;return false;
                }
                // Restore pitch after a wall collision instead of scanning the floor for a full turn.
                if(empty%5==3&&cv::countNonZero(a.road)<1500&&a.forks.size()<2){
                    move(0,empty%10==3?-36:36,zoom>-6?-1:0);++empty;return false;
                }
                int dx=!a.exits()?112:78;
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
                return p.score+(knownView(p.signature())?32:0)+std::min(guard,6)*17+std::min(12,int(options.size()))*4
                    -(guard<2?110:0)-(options.size()<5?90:0);
            };
            if(!crowded&&!a.ring&&!knownView(a.signature())&&(edge||a.score<320||a.forks.empty()||a.entries()==0)){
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
        if(school&&!cameraFrozen){
            finalViewKey=CameraSchool::encode(check,verify);cameraView.clear();
        }
        geometry.lock(check,verify,now());fromMemory=false;plan=verify;accepted=1;empty=0;
        if(knownView(plan.signature()))report("Знакомый ракурс · перепроверяю точки успешных матчей");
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
        for(int attempt=0;attempt<(shared?1:2);attempt++){
            // Read the X without hover tint or cursor occlusion.
            io.aim({231,93});
            auto base=read(110);
            if(panelGone(base)){report("Панель уже закрыта");return;}
            auto stable=panel(base);
            if(!stable.open||!(stable.dismiss.x?crossAt(base,stable.dismiss):cross(panelArea(base,stable)))||!board(base))continue;
            auto xButton=panelPoint(base,stable,{308,53});io.aim(xButton);
            auto hover=read(85);
            auto check=panel(hover);
            // The X itself can change colour on hover. The remaining panel must match.
            if(!check.open||different(stable,check)||!board(hover))continue;
            if(panelPoint(hover,check,{308,53})!=xButton)return;
            io.press(xButton);
            report(attempt?"Повторный клик по крестику":"Нажал крестик · проверяю закрытие");
            if(shared){
                closing=true;next=now()+.17;closeAfter=now()+.55;return;
            }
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
            auto origin=trackBase(f,unit.base);
            P q=origin+P(delta.x,-offset);
            if(q.y<34){unit.next=now()+3;unit.miss++;return;}
            io.aim(q);auto aim=read(64);
            if(!board(aim)||panel(aim).open||vote(aim)||placed(aim).limit>0)return;
            io.press(q);
            if(shared){
                awaitPanel=idx;awaitOffset=offset;awaitPanelUntil=now()+20;
                next=now()+.32;report("Открываю панель · передаю мышь следующему окну");return;
            }
            f=read(215);before=panel(f);
            if(!before.open&&!shared){f=read(210);before=panel(f);}
            if(!before.open){
                awaitPanel=idx;awaitOffset=offset;awaitPanelUntil=now()+(shared?12.:1.);
                report("Жду запоздалую панель юнита");next=now()+.15;return;
            }
            unit.offset=offset;

        }
        if(!unit.identifies(before)){
            unit.next=now()+3;unit.miss++;report("Выбран соседний юнит · уточняю точку");close();return;
        }
        relink(unit,before);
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
        int repeatedPrice=0;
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
            if(offer.price==before.price&&offer.price>0)repeatedPrice=offer.price;
            if(offer.price>0)before.price=offer.price;
        }
        auto defer=[&](int value,int price){
            if(value<0){
                unit.price=0;unit.priceUntil=0;unit.next=now()+.65;
                report("Баланс не распознан · проверю повторно");
            }else{
                bool consistent=price>0&&price==repeatedPrice;
                if(unit.slot&&unit.level>0&&consistent)quotes[{unit.slot,unit.level}]={price,now()+25};
                unit.price=price;unit.priceUntil=now()+(consistent?25:4);unit.next=now()+.6;
                report("Коплю на улучшение · баланс $"+std::to_string(value)+" · цена $"+std::to_string(price));
            }
            close();
        };
        if(cash<0||(before.price>0&&cash<before.price)){defer(cash,before.price);return;}
        io.aim(panelPoint(f,before,{253,127}));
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
            io.aim(panelPoint(f,before,{253,127}));hovered=read(80);active=panel(hovered);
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
        repeatedPrice=before.price==active.price?cost:0;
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
        auto upgradeButton=panelPoint(hovered,active,{253,127});
        if(upgradeButton!=panelPoint(f,before,{253,127}))return;
        io.press(upgradeButton);
        report("Нажал улучшение · баланс $"+std::to_string(cash)+(cost>0?" · цена $"+std::to_string(cost):" · цена нечёткая"));
        io.wait(85);io.aim({231,93});
        bool bought=false;Panel updated,previous;
        UpgradeProof proof{cash,cost};
        for(int ms:{135,145,185,210,265,300,340}){
            if(shared&&ms>210&&!proof.debits)break;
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
            if(history.preference>=0&&history.executed<0)history.executed=1;
            unit.clearBlind();
            if(cost>0&&unit.slot)quotes[{unit.slot,std::max(1,unit.level)}]={cost,now()+90};
            if(updated.maximum&&previous.maximum&&unit.identifies(updated)&&unit.identifies(previous))unit.maximum=true;
            unit.level=updated.level>unit.level?updated.level:unit.level+1;unit.miss=0;unit.price=updated.price==cost?0:updated.price;unit.priceUntil=now()+55;upgrades++;lastUpgrade=now();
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
            if(u.maximum||u.waiting(cash,now())||u.next>now()||knownPrice(u)>cash)continue;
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
            io.press({card.x,card.portraitY});cancelTries++;lastCancel=now();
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
        if(history.preference>=0&&history.executed<0)history.executed=0;
        units.push_back({q,card.x});owned.push_back(q);
        if(school&&!cameraFrozen&&!finalViewKey.empty()&&plan.exits()&&!plan.road.empty()){
            cameraFrozen=true;
            report("Камера · выход, дорога и постановка подтверждены · жду итог матча");
        }
        unseen=0;recent.reset();
        if(tutor&&job.opt.learn&&!plan.road.empty()&&history.points.size()<128)
            history.points.push_back({Tutor::feature(plan,q),now(),history.hp});
        lastBuy=now();empty=0;preferUpgrade=false;refreshSites(now());
        report("Постановка подтверждена · "+std::to_string(deployedCount())+" · $"+std::to_string(card.cost));
    }
    void finishSelection(){
        // Recheck the live cursor after reactivation instead of holding the
        // desktop for the full three-position cancellation probe.
        if(shared&&pending){next=now()+.12;return;}
        settle();
    }
    void buy(Card card,vector<P> sites){
        if(urgent())return;
        P key(card.x,card.portraitY);
        auto& slot=slots[card.x];
        Mat base;
        // A fresh deck needs no extra trip to the portrait before the two
        // clean reads. The post-selection limit check still precedes every site.
        bool first=crowded&&!slot.miss&&!unseen&&
            ((owned.empty()&&slot.made==0&&!recent)||(slot.limit>0&&!slot.full()));
        if(!first){
            io.aim(key);base=read(160);
            auto limit=placed(base);
            if(limit.limit<0&&slot.made>0&&(!shared||slot.miss>=2)){base=read(170);limit=placed(base);}
            if(limit.limit>0&&limit==placed(read(85)))slot.update(limit);
        }
        if(slot.full()){
            report("Лимит "+std::to_string(slot.made)+"/"+std::to_string(slot.limit)+" · меняю карточку");
            return;
        }
        // A hover may enlarge the card and obscure its price. Read the limit
        // on hover, then verify the slot on two clean frames before pressing.
        auto deferSelection=[&](const string& reason,const Mat& f){
            slot.next=now()+.65;
            failure("Выбор $"+std::to_string(card.cost)+" отложен · "+reason,f);
        };
        auto validSelection=[&](const Mat& f){
            if(f.empty()||vote(f)||panel(f).open||outcome(f).state!=Outcome::unknown){
                deferSelection("игровое поле перекрыто",f);return false;
            }
            if(!hasCard(f,card)){
                deferSelection("слот или цена не подтверждены без наведения",f);return false;
            }
            int value=balance(f);
            if(value<card.cost||!board(f)){
                deferSelection(value<0?"баланс не прочитан":value<card.cost?"недостаточно средств":"поле не подтверждено",f);
                return false;
            }
            return true;
        };
        io.aim({160,33});base=read(first?65:150);
        if(!validSelection(base))return;
        auto check=analyze(base,model,job.opt.infinite);
        bool fixedBefore=fixedScene(base,check);
        Mat currentRoad=check.road,currentBlocked=check.blocked;
        auto surface=scaled(base);
        if(!plan.matches(check,job.opt.infinite)&&fixedBefore)check=geometry.layout;
        if(!plan.matches(check,job.opt.infinite)){
            deferSelection("изменились ориентиры выхода",base);return;
        }
        int selectionCash=balance(base);double selectionTime=now();
        if(sites.size()<6||slot.miss>=2||recovery.widen(now())){
            for(P extra:check.sites(owned,failed,job.opt.infinite,true))
                if(!near(extra,sites,7))sites.push_back(extra);
        }
        if(tutor)tutor->order(base,sites,job.opt.learn?&check:nullptr,job.opt.infinite);
        if(const auto* view=knownView(check.signature())){
            std::stable_partition(sites.begin(),sites.end(),[&](P p){return near(p,view->sites,6);});
        }else if(memory.pose==plan.signature()){
            std::stable_partition(sites.begin(),sites.end(),[&](P p){return near(p,memory.spots,6);});
        }
        // Avoid toggling off an active preview after a missed Placed reading.
        bool resume=unseen>0&&followsCursor();
        if(resume){
            report("Силуэт уже активен · проверяю принадлежность карточке");
            io.aim({160,33});auto activeFrame=read(120);
            if(!recent||now()-recentAt>6||recent->x!=card.x||recent->cost!=card.cost||!hasCard(activeFrame,card)||
               !board(activeFrame)||panel(activeFrame).open||vote(activeFrame)||outcome(activeFrame).state!=Outcome::unknown){
                report("Активная постановка без привязки · ожидаю снятия выбора");return;
            }
            selectionCash=balance(activeFrame);selectionTime=now();
            pending=card;cancelTries=0;
        }else{
            auto fresh=read(crowded?55:90);
            if(!validSelection(fresh)||urgent())return;
            auto currentView=analyze(fresh,model,job.opt.infinite);
            if(!check.matches(currentView,job.opt.infinite)&&!fixedScene(fresh,currentView)){
                deferSelection("ракурс изменился перед кликом",fresh);return;
            }
            // Native::press aims and validates the focused client immediately
            // before sending a single mouse down/up pair.
            selectionCash=balance(fresh);selectionTime=now();
            io.aim(key);
            io.wait(shared?90:80);
            io.press(key);pending=recent=card;recentAt=now();cancelTries=0;
            report("Клик по карточке $"+std::to_string(card.cost)+" · портрет "+std::to_string(key.x)+","+std::to_string(key.y));
        }
        auto chosen=read(shared?130:175);
        auto count=placed(chosen);
        if(count.limit>0&&count==placed(read(60))){
            slot.update(count);
            if(slot.full()){settle();return;}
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
            auto rank=[&](P p){
                int tier=check.defenseTier(p,owned);
                return 2*tier+int(!owned.empty()&&near(p,owned,22));
            };
            return rank(l)>rank(r);
        });
        int probes=0;
        for(int i=0;i<int(sites.size())&&probes<recovery.budget(shared,seen);i++){
            P q=sites[i];
            if(check.blocked.at<uchar>(q)||near(q,failed,7)||near(q,owned,8)||star(base,q))continue;
            if(fixedBefore&&!currentRoad.empty()&&!currentBlocked.empty()){
                if(currentRoad.at<uchar>(q))continue;
                if(currentBlocked.at<uchar>(q)){
                    B c=surface.at<B>(q);
                    if(low(c)<32||peak(c)>=42||peak(c)-low(c)>8)continue;
                }
            }
            if(shared&&probes&&now()-selectionTime>1.1&&!(reds==1&&probes==1))break;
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
            if(slot.full()){settle();return;}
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
                bool still=!fixed&&positive(hint)&&positive(second)&&now()-selectionTime<5&&
                    check.exits()&&!finalView.roof&&previewStill(base,a,b,q);
                if(!fixed&&!still&&!anchoredPreview(check,finalView,base,a,b,q)){
                    ++badViews;
                    failure("Не совпала геометрия поля · меняю карточку и позицию",b);
                    failedBuild(card,q,18);finishSelection();return;
                }
                report(still?"Зелёный силуэт · фон подтверждён на двух кадрах":fixed?"Зелёная позиция · дорога и фон совпали":"Выход подтверждён по меткам и дороге");
            }
            bool marked=star(base,trackBase(base,q));
            receipt=PurchaseProof{card,q,cash,marked};receiptDeadline=now()+2.6;
            io.press(q);
            report(string("Клик по полю · ")+(positive(hint)&&positive(second)?"цвет":"Placed и модель")+
                " · $"+std::to_string(card.cost)+" · "+std::to_string(q.x)+","+std::to_string(q.y));
            for(int ms:{125,140,225,320}){
                if(crowded&&ms>125&&receipt->debits==0&&receipt->stars==0)break;
                if(shared&&ms>140&&((!receipt->debits&&!receipt->stars)||ms>225))break;
                auto f=read(ms);int after=balance(f);
                if(outcome(f).state!=Outcome::unknown)return;
                if(!board(f)){if(shared&&ms==125)continue;return;}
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
        if(!seen&&probes>0&&unknown==probes){
            // Missing selection gives no evidence that the camera or sites failed.
            failure("Нет силуэта после выбора · сохраняю ракурс",read());
            finishSelection();
            ++unseen;slot.next=now()+std::min(5.,.65*unseen);missCard(slot);
            return;
        }
        recovery.failed();
        if(recovery.misses==2||recovery.misses%4==0)
            failure("Повтор поиска · меняю порядок позиций",read());
        finishSelection();
        if(!probes||(!reds&&!unknown&&!unstable)||(!seen&&unknown>=3)||unstable>=3)++badViews;
        unseen=seen?0:unseen+1;
        if(centerHits>=3)report("Силуэт остаётся в центре при движении мыши · проверьте Shift Lock");
        slot.next=now()+(seen?std::min(3.,.5+slot.miss*.45):.65);missCard(slot);
        report("Карточка $"+std::to_string(card.cost)+" · "+
            (seen?"проверяю другие места":"выбор не подтверждён")+
            " · Placed "+std::to_string(counters)+" · красных "+std::to_string(reds)+
            " · без силуэта "+std::to_string(unknown)+" · нестабильных "+std::to_string(unstable));
        
    }
    bool adjustSpeed(const Mat& frame){
        if(switched||!deployedCount()||pending||receipt||placed(frame).limit>0||urgent())return false;
        P speedPoint(11,frame.rows>frame.cols*.63?cvRound(180.-50.*frame.cols*9/(16.*frame.rows)):142);
        int rate=speed(frame);
        if(rate==2){
            switched=true;
            report("Подтверждена скорость 1,5×");
            return false;
        }
        if(now()<speedDue)return false;
        if(speedTries>=4){
            if(speedDue>0){
                failure("Скорость 1,5× не подтверждена после четырёх попыток",frame);
                speedDue=-1;
            }
            return false;
        }
        if(rate!=1)return false;
        auto safe=[&](const Mat& f){
            return !f.empty()&&!urgent()&&board(f)&&!panel(f).open&&!vote(f)&&
                placed(f).limit<=0&&outcome(f).state==Outcome::unknown&&healthPercent(f)!=0;
        };
        if(!safe(frame))return false;
        // A retry requires several fresh, unambiguous 1x readings away from the button.
        io.aim({160,33});
        for(int delay:{shared?55:110,shared?75:180}){
            auto f=read(delay);
            if(!safe(f)||speed(f)!=1)return false;
        }
        io.aim(speedPoint);
        auto check=read(shared?65:110);
        if(!safe(check))return false;
        if(speed(check)!=1){
            // Hover changes the white glyphs. Recheck away from the button before pressing.
            io.aim({160,33});auto clear=read(160);
            if(!safe(clear)||speed(clear)!=1){
                report("Скорость изменилась при наведении · клик отменён");speedDue=now()+2;return false;
            }
            io.aim(speedPoint);auto finalFrame=read(95);
            if(!safe(finalFrame)||speed(finalFrame)==2){
                speedDue=now()+2;failure("Смена скорости отложена · проверьте кнопку",finalFrame);return false;
            }
        }
        if(urgent())return false;
        io.press(speedPoint);
        ++speedTries;
        speedDue=now()+(speedTries==1?5:15);
        if(!shared)io.wait(95);
        io.aim({160,33});
        report("Клик по скорости · проверяю переход с 1× на 1,5×");
        // Give the cursor back immediately. A later visit still checks 1.5x
        // during the retry cooldown, before considering another click.
        if(shared){next=now()+.35;return true;}
        for(int ms:{270,340}){
            auto f=read(ms);
            if(!board(f))break;
            if(speed(f)==2){switched=true;break;}
        }
        if(!switched&&speedTries==4)speedDue=-1;
        if(!switched&&speedTries>=2)failure("Смена скорости не подтверждена",read());
        report(switched?"Подтверждена скорость 1,5×":speedTries<4?
            "Скорость не подтверждена · повтор после проверки 1×":"Скорость не подтверждена после четырёх попыток");
        return true;
    }
    bool crowded=false;
    std::function<bool()> urgent=[](){return false;};
    double resultAt=0,stalledAt=0;
    int recoveryChecks=0;
    void stalledReplay(const Mat& frame){
        double t=now();
        if(!resultAt)resultAt=t;
        if(t-resultAt<20){
            report("Повтор · слежу за меню в фоне");next=t+(shared?1.5:.2);return;
        }
        if(!stalledAt||t-stalledAt>=20){
            stalledAt=t;recoveryChecks++;
            // Drop old menu waits only. A matching live dialog is still mandatory.
            postedMenu={};menuUntil=0;mapClick.reset();voted=false;
            replayMiss=0;menuUnsupported=true;
            failure("Повтор задержался · повторно проверяю меню и поле",frame,true);
        }
        if(t-resultAt>=45)
            report("Матч не найден · если видно лобби, откройте выбор карты");
        next=t+(shared?2.:.45);
    }
    double lostHudAt=0,zeroAt=0;
    int waitCash=0;
    void tick(){
        waitCash=0;
        next=now()+job.opt.delay*.001;
        auto frame=read();
        auto end=outcome(frame);
        if(end.state!=Outcome::unknown){retry(end);return;}
        if(urgent())return;
        if(!resultSeen&&healthPercent(frame)==0&&(playing||balance(frame)>=0)){
            if(!zeroAt)zeroAt=now();
            if(now()-zeroAt>=2&&now()-lastImage>=6)failure("0 HP · проверяю переход к повтору",frame);
            report("0 HP · остановил камеру, слежу за кнопкой повтора");
            next=now()+(shared?.8:.12);return;
        }
        zeroAt=0;
        if(postedMenu.x){
            if(now()<menuUntil){next=menuUntil;return;}
            int off=job.opt.infinite?vote(frame):0;
            P visible=job.opt.infinite?(off?P(160+off,90):P{}):menu(frame,job.opt.world,job.opt.level);
            if(visible==postedMenu){
                menuUnsupported=true;
                report("Нет подтверждения фонового выбора · обычный клик");
            }else if(!visible.x&&board(frame)&&(!job.opt.infinite||!voting(frame))&&(healthPercent(frame)>0||balance(frame)>=0)){
                if(job.opt.infinite){voted=true;lastVote=menuUntil-1.1;}
                report("После фонового выбора видно поле");
            }else if(!visible.x&&now()-menuUntil<3){next=now()+.2;return;}
            postedMenu={};
        }
        if(job.opt.infinite){
            int offset=vote(frame);
            if(offset){ballot(offset);return;}
            if(voting(frame)&&!analyze(frame).roof&&
               !(resultSeen&&resultAt&&now()-resultAt>15&&healthPercent(frame)>0&&balance(frame)>=0&&!cards(frame).empty())){
                report("Жду появления обеих карточек голосования");next=now()+.16;return;
            }
        }else if(job.opt.world){
            P item=menu(frame,job.opt.world,job.opt.level);
            if(item.x){
                if(resultSeen){report("Повтор подтверждён · появилось меню");reset();}
                if(menuTarget!=item){menuTarget=item;mapClick.reset();}
                if(!mapClick.allow(now())){
                    if(mapClick.attempts>=4)failure("Меню не изменилось · проверьте выбор уровня",frame);
                    next=now()+.35;return;
                }
                // Validate twice before hover. Hover may tint or enlarge the button.
                io.aim({160,130});
                auto clean=read(95).clone();
                auto locate=[&](const Mat& f){return menu(f,job.opt.world,job.opt.level);};
                if(locate(clean)!=item){
                    report("Меню изменилось до наведения · проверяю заново");next=now()+.3;return;
                }
                io.aim(item);
                auto hovered=read(100);
                if(hovered.empty()||hovered.size()!=clean.size()){
                    report("Изменился размер меню");return;
                }
                auto confirm=locate(hovered);
                if(confirm!=item){
                    // Hover can reveal a level list, resize the button, and change
                    // the target returned by menu(). Validate fixed chooser landmarks.
                    int h=std::min(clean.rows,cvRound(clean.cols*9./16));
                    int cy=cvRound(item.y*clean.rows/180.);
                    bool world=item.x==149||item.x==167;
                    int row=world?cy:clean.rows/2+cvRound((260-360)*h/720.)+
                        (clean.rows>h+3?16:0);
                    auto retained=[&](int left,int right,int top,int bottom){
                        int total=0,kept=0;
                        for(int y=std::max(0,row+top*h/720);y<std::min(clean.rows,row+bottom*h/720);++y)
                            for(int x=left*clean.cols/1280;x<right*clean.cols/1280;++x){
                                auto c=clean.at<B>(y,x);
                                if(low(c)<135&&c[1]<155)continue;
                                ++total;
                                auto v=hovered.at<B>(y,x);
                                kept+=low(v)>100||v[1]>130;
                            }
                        return total>=18&&kept*100>=total*65;
                    };
                    bool header=retained(485,795,-111,-47);
                    bool neighbour=item.x==149?retained(650,706,-37,38):retained(558,617,-37,38);
                    if(!header||!neighbour||(!world&&confirm.x&&dist(item,confirm)>2)){
                        failure(!header?"Не подтверждён заголовок меню после наведения":
                                !neighbour?"Не подтверждена соседняя кнопка":"Сменился уровень после наведения",hovered);
                        io.aim({160,130});next=now()+.3;return;
                    }
                }
                io.press(item);mapClick.sent(now());
                string step=item.x!=232?"Выбираю мир ":item.y<110?"Выбираю ночь ":"Голосую за карту ";
                report(step+std::to_string(job.opt.world)+"."+std::to_string(job.opt.level)+
                       " · клик "+std::to_string(mapClick.attempts));
                io.aim({160,130});
                if(crowded){next=now()+.45;return;}
                auto after=read(180);
                if(locate(after)==item)report("Кнопка осталась прежней · жду отклика игры");
                next=now()+.5;return;
            }
        }
        // The lobby also displays the deck. Never start a camera sweep there.
        bool missingHud=healthPercent(frame)<0&&balance(frame)<0&&!panel(frame).open;
        bool onBoard=board(frame);
        if(playing&&!resultSeen&&(!onBoard||missingHud)){
            // A dim results screen can pass board() on the dark health-bar row.
            // Keep the first transition frame rather than overwriting it with lobby frames.
            if(!lostHudAt){
                lostHudAt=now();
                failure("Исчез интерфейс матча · проверяю экран результата",frame,true);
            }
        }else lostHudAt=0;
        if(!onBoard||vote(frame)||(!playing&&cards(frame).empty())||missingHud){
            if(!playing)begin=now();
            if(resultSeen){stalledReplay(frame);return;}
            report("Жду игровое поле");next=now()+.2;return;
        }
        if(resultSeen){
            if(now()-lastReplay<1.6)return;
            auto nextFrame=read(170);
            if(!board(nextFrame)||cards(nextFrame).empty()||outcome(nextFrame).state!=Outcome::unknown||
               (healthPercent(nextFrame)<1&&balance(nextFrame)<0))return;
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
            int previous=history.wave;
            history.readWave(waveNumber(frame));
            if(previous!=history.wave)report("Волна подтверждена · "+std::to_string(history.wave));
        }
        auto p=panel(frame);
        if(closing){
            if(p.open){if(now()>=closeAfter)close();return;}
            closing=false;panelIndex=-1;closeAfter=0;chain=false;
            report("Панель закрыта");
        }
        if(awaitPanel>=0&&awaitPanel<int(units.size())){
            int idx=awaitPanel;auto& unit=units[idx];
            if(p.open&&now()<=awaitPanelUntil&&unit.identifies(p)){
                awaitPanel=-1;unit.offset=awaitOffset;
                upgrade(idx,frame);return;
            }
            if(!p.open&&now()<awaitPanelUntil-(shared?19.2:0.)){next=now()+.16;return;}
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
            bool same=plan.matches(current,job.opt.infinite)||fixedScene(frame,current);
            auto stableBase=[&](const Mat& f){
                if(proof.marked||geometry.reference.empty()||!star(f,trackBase(f,proof.site)))return false;
                auto m=scaled(f);
                return previewStill(geometry.reference,m,m,proof.site);
            };
            same=same||stableBase(frame);
            if(same&&proof.observe(balance(frame),star(frame,trackBase(frame,proof.site)),placed(frame).limit>0)){
                auto saved=proof;record(saved.card,saved.site);return;
            }
            // Other clients may have consumed the entire wait interval.
            // One fresh candidate after the deadline still deserves a second reading.
            if(same&&shared&&(proof.debits==1||proof.stars==1)){
                auto verify=read(115);
                if(!board(verify)||vote(verify)||panel(verify).open||outcome(verify).state!=Outcome::unknown)return;
                auto pose=analyze(verify,model,job.opt.infinite);
                if((plan.matches(pose,job.opt.infinite)||fixedScene(verify,pose)||stableBase(verify))&&
                   proof.observe(balance(verify),star(verify,trackBase(verify,proof.site)),placed(verify).limit>0)){
                    auto saved=proof;record(saved.card,saved.site);return;
                }
            }
            if(now()<receiptDeadline){next=now()+.17;return;}
            failedBuild(proof.card,same?proof.site:P{},14);
            failure("Нет списания или новой звезды после клика",frame);
            receipt.reset();report("Покупка не подтверждена · перепроверяю выбор");
        }
        if(pending){settle();return;}
        // The speed control is independent of the map and view lock.
        if(job.opt.infinite&&adjustSpeed(frame))return;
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
        }else if(!plan.matches(live,job.opt.infinite)&&fixedScene(frame,live)){
            plan=geometry.layout;
            lastLock=now();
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
                bool still=!geometry.reference.empty()&&previewStill(geometry.reference,scaled(frame),scaled(frame),{-100,-100});
                if(still)lastLock=now();
                if(still||(stationary&&now()-lastLock<12)){
                    // Fixed ground coordinates remain usable for upgrades only.
                    int value=balance(frame);
                    int idx=value>=0?upgradeTarget(value):-1;
                    if(idx>=0&&units[idx].slot&&now()-lastProbe>=2&&placed(frame).limit<0&&
                       (knownPrice(units[idx])>0||now()-lastProbe>6)){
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
        if(!job.opt.infinite&&!crowded&&(!shared||(deployedCount()>=2&&upgrades>0))&&adjustSpeed(frame))return;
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
        if(deployed&&lostUnits>0&&target<0){
            discover(frame);target=upgradeTarget(cash);
        }
        int quote=target>=0?knownPrice(units[target]):0;
        Budget budget{cash,cheapestAvailable,quote,pick>=0,buildNext,
            history.hp>0&&history.hp<=65,recovery.widen(now())||stall>=18,
            deployedCount(),now()-lastProbe,now()-lastUpgrade};
        bool due=target>=0&&budget.improve();
        if(target>=0&&!buildNext&&units.size()>=2&&now()-lastProbe>=2&&
           (quote>0||cash>=cheapestAvailable)&&now()-lastUpgrade>5)due=true;
        if(pick>=0&&target>=0&&!buildNext&&now()-lastProbe>=2&&
           cheapestAvailable>0&&cash>=3LL*cheapestAvailable)due=true;
        if(deployedCount()==1&&pick>=0&&history.hp>50&&!recovery.misses)due=false;
        // Only compare genuine choices. A failed attempt falls back to the
        // normal scheduler. Credit the first action confirmed by the game.
        if(tutor&&job.opt.learn&&(job.opt.infinite||job.opt.world)&&
           history.preference<0&&deployedCount()==2&&upgrades==0&&target>=0&&pick>=0&&
           !buildNext&&recovery.misses==0&&history.hp>50&&cash>=deck[pick].cost){
            string key=job.opt.infinite?"endless":std::to_string(job.opt.world)+"."+std::to_string(job.opt.level);
            for(auto c:deck)key+="-"+std::to_string(c.cost);
            auto learned=school&&cameraFrozen?school->predict(finalViewKey,key):std::optional<CameraSchool::Sample>{};
            int choice=learned?learned->opening:(job.opt.infinite?tutor->opening(key):0);
            if(learned)report("Старт · решение модели по ракурсу и ценам карточек");
            if(choice>=0){
                history.openingKey=key;history.preference=choice;due=choice==1;
                report(due?"Старт · пробую улучшение после двух юнитов":"Старт · пробую третьего юнита до улучшения");
            }
        }
        if(openingBuild(pick)&&!(history.preference==1&&history.executed<0&&deployedCount()==2&&
             quote>0&&cash>=quote+deck[pick].cost))due=false;
        if(target>=0&&pick<0&&cheapestAvailable>cash&&deployedCount()<3&&
           quote==0&&stall<15)due=false;
        if(preferUpgrade&&target>=0&&now()-lastProbe>=1.5)due=true;
        if(due){preferUpgrade=false;lastProbe=now();buildNext=affordable;upgrade(target,frame);return;}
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
        if(shared&&cheapest>cash&&!pending&&!receipt){
            waitCash=cheapest;
            for(auto& u:units)if(!u.maximum){
                int known=knownPrice(u);
                if(!known){if(deployedCount()>=3||stall>=15)waitCash=0;break;}
                waitCash=std::min(waitCash,known);
            }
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
    io.selectClients(jobs);
    vector<Session> sessions;
    std::set<uintptr_t> seen;
    for(auto job:jobs){
        if(!seen.insert(job.window.id).second)throw Lost("Окно выбрано дважды");
        sessions.emplace_back(io,job,log,model.get(),data);
    }
    if(sessions.empty())return;
    bool learning=std::any_of(jobs.begin(),jobs.end(),[](auto j){return j.opt.learn;});
    Tutor tutor(learning?data:std::filesystem::path{},log);
    for(auto& session:sessions){session.tutor=&tutor;session.shared=sessions.size()>1;session.crowded=sessions.size()>=5;}
    // Only the scheduler reads or trains these shared per-map networks.
    std::map<string,CameraSchool> schools;
    for(auto& c:sessions){
        auto o=c.job.opt;
        if(!o.learn||!o.turn||(!o.world&&!o.infinite)||data.empty())continue;
        auto key=CameraSchool::key(o);
        auto [it,added]=schools.try_emplace(key);
        if(added){
            it->second.load(data/("camera-v1-"+key+".txt"));
            it->second.importViews(o,data);
            log(0,"Знакомых ракурсов по прошлым окнам · "+std::to_string(it->second.known.views.size()));
            log(0,"Общая память камеры · "+key+" · примеров "+std::to_string(it->second.samples.size()));
        }
        c.school=&it->second;
    }
    vector<double> visited(sessions.size(),0),completed(sessions.size(),0),retryWindow(sessions.size(),0);
    vector<int> interruptions(sessions.size(),0);
    double reportAt=now()+15,maxGap=0;
    struct Signal {size_t id=0;double time=0;int urgency=0;EndScreen end{};int cash=-1;double first=0;P choice{};};
    vector<Signal> signals(sessions.size()),mail(sessions.size());
    std::mutex guard;
    std::atomic<bool> failed=false;
    // GDI only. Both workers stop before the mailbox or sessions are destroyed.

    size_t lanes=sessions.size()>1?std::min<size_t>(4,(sessions.size()+2)/3):0;
    struct Watch{double last=0,gap=0;int count=0,miss=0;};
    vector<Watch> watches(sessions.size());
    vector<bool> blind(sessions.size(),false);
    double watchReport=now()+10;
    std::vector<std::jthread> observers;
    for(size_t lane=0;lane<lanes;lane++)observers.emplace_back([&,lane](std::stop_token cancel){
        try{
            while(!cancel.stop_requested()&&!stop){
                double start=now();bool critical=false;
                for(size_t i=lane;i<jobs.size();i+=lanes){
                    if(cancel.stop_requested()||stop)return;
                    auto f=io.snapshot(jobs[i].window);
                    {
                        std::lock_guard lock(guard);auto& w=watches[i];
                        if(f.empty()){++w.miss;continue;}
                        double captured=now();
                        if(w.last)w.gap=std::max(w.gap,captured-w.last);
                        w.last=captured;w.miss=0;++w.count;
                    }
                    auto opt=jobs[i].opt;
                    Signal hint{i,now(),0,outcome(f)};
                    if(hint.end.state!=Outcome::unknown){hint.urgency=4;critical=true;}
                    else{
                        if(opt.infinite){int dx=vote(f);if(dx>0)hint.choice={160+dx,90};}
                        else if(opt.world)hint.choice=menu(f,opt.world,opt.level);
                        if(hint.choice.x)hint.urgency=3;
                    }
                    if(!hint.urgency&&board(f)){
                        auto hp=healthPercent(f);
                        hint.cash=balance(f);
                        if(hp==0){critical=true;hint.urgency=5;}
                        else if(hp>0||hint.cash>=0||panel(f).open)
                            hint.urgency=hp>0&&hp<=50?2:1;
                    }
                    std::lock_guard lock(guard);
                    auto& old=mail[i];
                    if(old.end.yes.x&&hint.time-old.time<1.2&&!hint.end.yes.x&&hint.urgency!=3)continue;
                    if(hint.end.yes.x)hint.first=old.end.yes.x&&hint.time-old.time<1.2?old.first:hint.time;
                    old=hint;
                }
                while(!cancel.stop_requested()&&!stop&&now()-start<(critical?.095:.20))
                    std::this_thread::sleep_for(std::chrono::milliseconds(12));
            }
        }catch(...){failed=true;}
    });
    vector<Signal> inbox(sessions.size());
    auto immediate=[&](size_t i,const Signal& s,double t){
        auto& c=sessions[i];
        return retryWindow[i]<=t&&s.end.yes.x&&s.time>completed[i]&&t-s.time<1.5&&!c.finished&&
            c.replayReady(t)&&
            (!c.replayMiss||c.next<=t);
    };
    for(size_t i=0;i<sessions.size()&&lanes;i++)sessions[i].urgent=[&,i]{
        std::lock_guard lock(guard);
        double t=now();
        for(size_t j=0;j<mail.size();j++)if(i!=j&&immediate(j,mail[j],t))return true;
        return false;
    };
    size_t scans=0,skips=0;
    while(!stop){
        if(failed.exchange(false))log(0,"Фоновый обзор остановлен · продолжаю проверку по очереди");
        if(!observers.empty()){
            vector<Watch> stats;
            bool reportWatch=now()>=watchReport;
            {
                std::lock_guard lock(guard);inbox=mail;stats=watches;
                if(reportWatch)for(auto& w:watches){w.gap=0;w.count=0;}
            }
            if(reportWatch)watchReport=now()+10;
            for(size_t i=0;i<stats.size();i++){
                auto& w=stats[i];auto& client=sessions[i];
                if(client.finished)continue;
                bool missing=w.miss>=3&&now()-w.last>.55;
                if(missing!=blind[i]){
                    blind[i]=missing;
                    client.report(missing?"Нет кадра · проверьте перекрытие, размер и сворачивание":"Окно снова видно");
                }
                if(reportWatch)log(0,"Обзор №"+std::to_string(client.job.opt.slot)+" · кадров "+std::to_string(w.count)+
                    " · макс. пауза "+std::to_string(cvRound(1000*std::max(w.gap,w.last?now()-w.last:0.)))+" мс");
            }
            bool replayPending=std::any_of(inbox.begin(),inbox.end(),[&](const Signal& h){
                return immediate(h.id,h,now());
            });
            for(auto hint:inbox){
                auto i=hint.id;
                auto& target=sessions[i];
                if(target.finished||hint.time<=completed[i]||hint.time<=signals[i].time)continue;
                ++scans;signals[i]=hint;
                if(target.resultSeen&&hint.urgency==3&&now()-hint.time<.9)target.next=0;
                if(!replayPending&&hint.urgency==3&&now()-hint.time<.9&&hint.time>=target.menuUntil)
                    target.tryMenu(hint.choice);
                if((hint.urgency==3||hint.urgency==4)&&!target.replayMiss&&!target.replayTries&&!target.resultSeen&&now()>=target.menuUntil)target.next=0;
            }
        }
        bool active=false;
        size_t pick=sessions.size();double best=-1e30;
        double t=now();
        for(size_t i=0;i<sessions.size();i++){
            auto& candidate=sessions[i];
            if(candidate.finished)continue;
            if(io.closed(candidate.job.window)){
                candidate.finished=true;candidate.report("Окно закрыто · исключено из очереди");continue;
            }
            active=true;
            if((blind[i]&&sessions.size()>1)||retryWindow[i]>t)continue;
            bool rush=immediate(i,signals[i],t);
            if(candidate.next>t&&!rush)continue;
            int urgency=t-signals[i].time<2.5?signals[i].urgency:0;
            bool recent=signals[i].time>completed[i]&&t-signals[i].time<1.5;
            bool waiting=(urgency==5&&candidate.zeroAt>0)||urgency==0||((urgency==1||urgency==2)&&candidate.waitCash>0&&
                signals[i].cash>=0&&signals[i].cash<candidate.waitCash);
            if(recent&&waiting&&!candidate.pending&&!candidate.receipt&&candidate.awaitPanel<0&&
               candidate.panelIndex<0&&t-completed[i]<(candidate.playing&&!candidate.resultSeen&&!urgency?1.5:4.)){
                ++skips;candidate.next=t+.15;continue;
            }
            double bonus=urgency==4?(candidate.resultSeen?.35:3.5):urgency==3?.85:urgency==2?.55:0.;
            if(candidate.playing&&!candidate.resultSeen&&candidate.deployedCount()<3&&urgency>=1&&urgency<=2)
                bonus+=candidate.owned.empty()?1.35:.65;
            if(candidate.awaitPanel>=0||candidate.receipt||candidate.pending)bonus+=.6;
            // Bounded bonus, unbounded waiting time. Serve every fresh client once.
            double score=visited[i]?t-completed[i]+bonus:1e12+bonus;
            if(recent&&candidate.resultSeen&&urgency==3)score=1.5e12+t-completed[i];
            if(rush)score=2e12+(candidate.replayTries?0:10000)+t-std::max(signals[i].first,completed[i]);
            if(score>best){best=score;pick=i;}
        }
        if(!active)return;
        if(pick==sessions.size()){io.wait(25);continue;}
        {
            auto& current=sessions[pick];
            auto alert=signals[pick];
            signals[pick]={};
            try{
            io.activate(current.job.window,current.job.opt.titles);
            auto& prev=visited[&current-sessions.data()];
            if(prev)maxGap=std::max(maxGap,now()-prev);
            prev=now();
            if(sessions.size()>1&&prev>=reportAt&&maxGap>0){
                log(0,"Макс. интервал между проверками окна · "+std::to_string(cvRound(maxGap*1000))+" мс");
                log(0,"Свежих фоновых проверок · "+std::to_string(scans)+" · отложено визитов без действия · "+std::to_string(skips));
                scans=skips=0;maxGap=0;reportAt=prev+15;
            }

            int attempts=current.replayTries;
            current.tick();
            if(alert.first&&current.replayTries>attempts)
                log(current.job.opt.slot,"От обнаружения YES до клика · "+std::to_string(cvRound((current.lastReplay-alert.first)*1000))+" мс");
            if(interruptions[pick]){current.report("Окно снова доступно · проверка возобновлена");interruptions[pick]=0;}
            }catch(const WindowUnavailable& e){
                if(sessions.size()==1)throw;
                retryWindow[pick]=now()+std::min(5.,.65*++interruptions[pick]);
                if(interruptions[pick]==1||interruptions[pick]%6==0)
                    current.report(string(e.what())+" · пропускаю только это окно");
            }
            // Age from completion, while reporting full start-to-start gaps separately.
            completed[pick]=now();
        }
    }
}
int testSessions(const std::filesystem::path& data){
    {
        CameraSchool net;string view(168,'A');
        Options a;a.world=1;a.level=1;auto b=a;b.slot=5;
        if(CameraSchool::key(a)!=CameraSchool::key(b))return 272;
        b.infinite=true;if(CameraSchool::key(a)==CameraSchool::key(b))return 273;
        QTemporaryDir tmp;if(!tmp.isValid())return 274;
        auto path=std::filesystem::path(tmp.path().toStdWString())/"camera.txt";
        net.load(path);
        vector<CameraSchool::Sample> demo={{view,86,0,-1}};
        if(!net.train(demo,1,view,"1.1-300",1,1)||net.predict(view)||net.predict(view,"1.1-300"))return 275;
        if(!net.train(demo,1,view,"1.1-300",1,1))return 276;
        CameraSchool fresh;fresh.load(path);
        auto move=fresh.predict(view);
        if(!move||move->dx!=86||move->wheel!=-1||fresh.predict(string(168,'H')))return 277;
        auto opening=fresh.predict(view,"1.1-300");
        if(!opening||opening->opening!=1||fresh.predict(view,"1.1-500"))return 279;
        for(int i=0;i<3;i++)fresh.train(demo,0);
        if(fresh.predict(view))return 278;
    }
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
        struct Broken:Fake{
            bool external=false;
            void activate(const Window& w,bool titles)override{
                Fake::activate(w,titles);
                if(external)throw Lost("manual input");
                if(w.id==1)throw WindowUnavailable("resized");
            }
        } partial;
        run(partial,{one,two},partial.stop,[](int,const string&){},{});
        if(partial.visited!=vector<uintptr_t>{1,2,2,2})return 301;
        Broken manual;manual.external=true;
        try{run(manual,{one,two},manual.stop,[](int,const string&){},{});return 302;}
        catch(const Lost&){}
        Session s(io,one,[](int,const string&){},nullptr,{});
        s.owned={{75,80},{95,80}};
        if(!s.openingBuild(0)||s.openingBuild(-1))return 303;
        s.owned.push_back({105,80});if(s.openingBuild(1))return 304;
        s.units.push_back({{75,80},114});s.quotes[{114,1}]={500,now()+30};
        if(s.upgradeTarget(499)!=-1||s.upgradeTarget(500)!=0)return 305;
        s.reset();if(!s.quotes.empty())return 306;
    }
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
    {
        Session a(io,one,[](int,const string&){},nullptr,{}),b(io,two,[](int,const string&){},nullptr,{});
        Card c{114,300};
        a.record(c,{60,70});a.record(c,{90,72});
        a.slots[114].update({2,2});a.slots[114].update({0,2});
        a.units[0].level=4;a.units[0].maximum=true;
        a.units[0].title=Mat(5,6,CV_8U,cv::Scalar(255));
        a.detachView();a.detachView();
        if(a.deployedCount()!=2||a.offscreen.size()!=2||!a.units.empty()||!a.slots[114].full()||b.deployedCount())return 331;
        Unit seen({110,82});Panel p;p.name=a.offscreen.front().title;p.level=4;
        a.relink(seen,p);
        if(!seen.maximum||seen.slot!=114||seen.base!=P(110,82)||a.offscreen.size()!=1)return 332;
        a.failedBuild({137,1200},{135,80},14);a.failedBuild({137,1200},{142,91},14);
        if(!a.preferUpgrade||choose({{137,1200},{114,300},{160,400}},3000,a.slots,now())!=2)return 333;
        a.record({160,400},{120,80});
        a.refreshSites(now()+35);
        if(!near({142,91},a.failed,5)||a.deployedCount()!=3)return 334;
        a.refreshSites(now()+95);if(!a.failed.empty())return 340;
        a.reset();if(a.deployedCount()||!a.offscreen.empty()||a.preferUpgrade)return 335;
        MatchTrace w;w.readWave(40);w.readWave(40);w.readWave(99);w.readWave(99);
        if(w.wave!=40||w.progress(.2,true)<=.2)return 336;
        for(auto [name,value]:std::vector<std::pair<string,int>>{{"5-1",40},{"2-9",33},{"4-4",15}}){
            auto path=data/("waves463-"+name+".raw");
            if(std::filesystem::exists(path)&&waveNumber(raw(path))!=value)return 337;
        }
    }
    // Exercise the real session scheduler without injection or screen capture.
    struct VoteQueue:IO{
        std::atomic<bool> stop=false;
        Mat menu;
        size_t count=0;uintptr_t active=0;
        int ms=0;
        std::set<uintptr_t> votes;
        mutable std::atomic<int> scans=0;
        Mat snapshot(const Window&)const override{++scans;return menu.clone();}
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
    for(int n:{6,10,12}){
        VoteQueue q;q.menu=raw(data/"exit.raw");q.count=n;
        vector<Job> jobs;
        for(int i=1;i<=n;i++){Job j=two;j.window.id=i;j.opt.slot=i;jobs.push_back(j);}
        double t=now();
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.votes.size()!=size_t(n)||!q.scans)return 75;
        fprintf(stderr,"%d votes: simulated mouse and wait %d ms; computation %.1f ms\n",n,q.ms,1000*(now()-t));
    }
    {
        struct Six:VoteQueue{
            Mat lost;
            std::atomic<bool> started=false;
            mutable std::atomic<int> rounds=0;
            Mat snapshot(const Window& w)const override{
                if(w.id==6&&started){++rounds;return lost;}
                return {};
            }
            void activate(const Window& w,bool)override{
                active=w.id;
                if(!started.exchange(true)){
                    double deadline=now()+3;
                    while(rounds<2&&now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                if(++count>8)throw Lost("Urgent retry starved");
            }
            Mat grab(const Window& w,bool)override{return w.id==6?lost:menu;}
            void press(P p)override{
                if(active!=6||p.x>=160||p.y<130)throw Lost("Wrong replay window");
                stop=true;
            }
        } q;
        q.menu=raw(data/"exit.raw");q.lost=raw(data/"loss270-1280.raw");
        vector<Job> jobs;
        for(int i=1;i<=6;i++){Job j=two;j.window.id=i;j.opt.slot=i;j.opt.loss=true;jobs.push_back(j);}
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.count!=2||q.active!=6)return 267;
    }
    if(std::filesystem::exists(data/"win401.raw")&&std::filesystem::exists(data/"side4512-2-7.raw")){
        // Unknown locale: no English heading or prompt. Preserve the captured
        // reward panel and border positions. Half of the clients finish with a loss.
        Mat won=raw(data/"win401.raw").clone();
        won(Rect(505,75,270,53)).setTo(cv::Scalar::all(0));
        for(int x=524;x<756;x+=16)won(Rect(x,88,9,23)).setTo(cv::Scalar(40,185,255,255));
        won(Rect(485,490,310,40)).setTo(cv::Scalar::all(0));
        for(int x=496;x<784;x+=13)won(Rect(x,500,7,18)).setTo(cv::Scalar::all(255));
        auto translated=outcome(won);
        if(translated.state!=Outcome::win||translated.yes!=P(136,150))return 314;
        Mat bad=won.clone();
        bad(Rect(445,220,390,220)).setTo(cv::Scalar::all(0));
        if(outcome(bad).yes.x)return 315;
        bad=won.clone();bad(Rect(655,562,175,69)).setTo(cv::Scalar::all(0));
        if(outcome(bad).yes.x)return 316;
        struct Simultaneous:VoteQueue{
            Mat won,lost;
            Mat snapshot(const Window& w)const override{++scans;return (w.id%2)?won:lost;}
            Mat grab(const Window& w,bool)override{
                if(active!=w.id)throw Lost("Replay switched clients");
                return snapshot(w);
            }
            void press(P p)override{
                if(dist(p,{130,152})>2||!votes.insert(active).second)throw Lost("Unsafe replay");
                ms+=137;
                if(votes.size()==count)stop=true;
            }
        } q;
        auto compact=raw(data/"side4512-2-7.raw").clone();
        cv::resize(compact,q.lost,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        compact(Rect(300,115,360,40)).setTo(cv::Scalar::all(0));
        for(int x=355;x<605;x+=15)compact(Rect(x,120,8,24)).setTo(cv::Scalar(40,185,255,255));
        compact(Rect(345,378,270,38)).setTo(cv::Scalar::all(0));
        for(int x=360;x<600;x+=10)compact(Rect(x,386,5,14)).setTo(cv::Scalar::all(255));
        cv::resize(compact,q.won,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        auto result=outcome(q.won);
        if(result.state!=Outcome::win||dist(result.yes,{136,152})>2)return 317;
        q.count=6;
        vector<Job> jobs;
        for(int i=1;i<=6;++i){
            Job j=i==6?two:one;j.window.id=i;j.opt.slot=i;jobs.push_back(j);
        }
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.votes.size()!=6||q.ms>2500)return 318;
    }
    if(std::filesystem::exists(data/"six4515-5-0.raw")){
        Mat f;cv::resize(raw(data/"six4515-5-0.raw"),f,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        if(!star(f,trackBase(f,{72,83})))return 268;
    }
    {
        struct ParallelChoice:VoteQueue{
            int messages=0;
            bool backgroundMenu(const Window&,P p)override{
                ++messages;return p.x<160&&p.y==90;
            }
        } bg;
        bg.menu=raw(data/"exit.raw");
        Session s(bg,two,[](int,const string&){},nullptr,{});
        s.shared=s.crowded=true;
        P hint(160+vote(bg.menu),90);
        if(!s.tryMenu(hint)||s.tryMenu(hint)||bg.messages!=1)return 269;
        s.menuUntil=0;
        if(s.tryMenu(hint)||!s.menuUnsupported||bg.messages!=1)return 270;
        bg.active=two.window.id;s.tick();
        if(bg.votes.size()!=1||bg.messages!=1)return 271;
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
    {
        Replay stuck;stuck.frame=Mat(180,320,CV_8UC4,cv::Scalar::all(0));
        Session s(stuck,two,[](int,const string&){},nullptr,{});
        s.shared=s.playing=s.voted=s.resultSeen=true;s.resultAt=now()-60;
        s.tick();
        if(s.recoveryChecks!=1||!stuck.clicks.empty()||s.voted)return 338;
        stuck.frame=raw(data/"exit.raw");s.tick();
        if(stuck.clicks.size()!=1||s.resultSeen||s.recoveryChecks)return 339;
    }
    if(std::filesystem::exists(data/"night460-2-4.raw")){
        Mat f;cv::resize(raw(data/"night460-2-4.raw"),f,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        auto p=panel(f);if(!p.open||!p.maximum||p.offer)return 307;
    }
    if(std::filesystem::exists(data/"zero4518.raw")){
        Replay dead;
        cv::resize(raw(data/"zero4518.raw"),dead.frame,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        if(healthPercent(dead.frame)!=0)return 292;
        Session s(dead,one,[](int,const string&){},nullptr,{});
        s.playing=true;s.crowded=s.shared=true;s.tick();
        if(!s.zeroAt||s.resultSeen||!dead.clicks.empty())return 293;
        dead.frame=raw(data/"loss270-1280.raw");s.tick();
        if(!s.resultSeen||dead.clicks.size()!=1)return 294;
    }
    if(std::filesystem::exists(data/"six4514-7-0.raw")){
        auto compact=[&](string name){
            Mat out;cv::resize(raw(data/("six4514-"+name+".raw")),out,{800,600},0,0,cv::INTER_NEAREST_EXACT);
            return out;
        };
        auto offer=panel(compact("7-0"));
        if(!offer.open||!offer.offer||dist(offer.buy,{252,131})>2)return 263;
        if(offer.price!=1800)return 264;
        for(auto name:{"1-0","4-0"}){
            auto shot=compact(name);
            if(!board(shot)||healthPercent(shot)<96)return 265;
            if(!star(shot,name==string("1-0")?P(87,68):P(81,80)))return 266;
        }
    }
    for(auto name:{"lobby4513-1069.raw","lobby4513-1555.raw"}){
        if(!std::filesystem::exists(data/name))continue;
        Mat shot(756,1004,CV_8UC4);
        std::ifstream input(data/name,std::ios::binary);
        if(!input.read((char*)shot.data,shot.total()*4))return 261;
        for(int size:{1004,800}){
            Replay screen;
            cv::resize(shot,screen.frame,{size,size==800?600:756});
            Job campaign=one;campaign.opt.world=campaign.opt.level=1;
            Session client(screen,campaign,[](int,const string&){},nullptr,{});
            client.tick();
            if(client.playing||!screen.clicks.empty()||client.resultSeen)return 262;
        }
    }
    if(std::filesystem::exists(data/"side4512-2-5.raw")){
        Replay bg;
        auto compactFrame=[&](string id){
            Mat out;cv::resize(raw(data/("side4512-"+id+".raw")),out,{800,600},0,0,cv::INTER_NEAREST_EXACT);
            return out;
        };
        if(std::abs(healthPercent(compactFrame("1-8"))-40)>3||
           std::abs(healthPercent(compactFrame("2-5"))-20)>3)return 253;
        bg.frame=compactFrame("2-7");
        Job campaign=one;campaign.opt.loss=true;
        Session retryTest(bg,campaign,[](int,const string&){},nullptr,{});
        retryTest.shared=retryTest.crowded=true;
        retryTest.tick();retryTest.tick();
        if(bg.clicks.size()!=1||!retryTest.resultSeen||dist(bg.clicks.front(),{130,152})>2)return 249;
        retryTest.lastReplay=now()-.8;retryTest.tick();
        if(bg.clicks.size()!=2||retryTest.memory.losses!=1)return 250;
        campaign.opt.loss=false;
        Session disabled(bg,campaign,[](int,const string&){},nullptr,{});
        disabled.tick();
        if(!disabled.finished||bg.clicks.size()!=2)return 254;
        campaign.opt.loss=true;
        Replay stats;
        Session upgradeTest(stats,campaign,[](int,const string&){},nullptr,{});
        upgradeTest.shared=true;upgradeTest.units.push_back({{230,80},114});
        stats.frame=compactFrame("1-8");
        auto info=panel(stats.frame);
        Mat paid(599,800,CV_8UC4);
        std::ifstream input(data/"fight456-2.raw",std::ios::binary);
        if(input.read((char*)paid.data,paid.total()*4)){
            stats.action=[&](P pos){
                if(pos==info.buy){
                    Rect amount(306,133,188,30);paid(amount).copyTo(stats.frame(amount));
                }else if(pos==info.dismiss)stats.frame=paid.clone();
            };
            upgradeTest.upgrade(0,stats.frame);
            if(stats.clicks.empty()||stats.clicks.front()!=info.buy)return 251;
            if(upgradeTest.upgrades!=1||stats.clicks.size()!=2||stats.clicks.back()!=info.dismiss)return 252;
        }
        for(auto id:{"2-7","3-8"}){
            auto f=raw(data/(string("side4512-")+id+".raw"));
            auto end=outcome(f);
            if(end.state!=Outcome::loss||dist(end.yes,{136,152})>2)return 246;
            f(Rect(349,438,117,36)).setTo(cv::Scalar::all(0));
            if(outcome(f).yes.x)return 247;
        }
        for(auto id:{"1-8","2-5"}){
            auto f=raw(data/(string("side4512-")+id+".raw"));
            auto info=panel(f);
            if(!info.open||!info.offer||info.price!=500||dist(info.buy,{17,131})>2||
                dist(info.dismiss,{73,60})>2||!crossAt(f,info.dismiss))return 248;
        }
    }
    for(auto file:{"pick5.raw","menu452-1.raw","menu452-807.raw","menu452-1617.raw"}){
        if(!std::filesystem::exists(data/file))continue;
        Replay chooser;
        Session selection(chooser,one,[](int,const string&){},nullptr,{});
        auto original=raw(data/file);
        if(string(file)!="pick5.raw"){
            std::ifstream input(data/file,std::ios::binary);
            original=Mat(599,800,CV_8UC4);
            if(!input.read((char*)original.data,original.total()*4))return 211;
        }
        chooser.frame=original.clone();
        chooser.onAim=[&](P pos){
            chooser.frame=original.clone();
            if(pos.x==149){
                chooser.frame(original.cols==800?Rect(350,230,45,46):Rect(561,222,70,76)).setTo(cv::Scalar(10,240,10,255));
                // Level preview and chat animation outside the target.
                chooser.frame(viewport(original,.66,.36,.13,.24)).setTo(cv::Scalar::all(80));
                chooser.frame(Rect(5,70,120,40)).setTo(cv::Scalar::all(180));
            }
        };
        selection.tick();
        if(chooser.clicks.size()!=1||chooser.clicks.front().x!=149)return 208;
        selection.tick();
        if(chooser.clicks.size()!=1)return 209;
        selection.mapClick.reset();
        chooser.onAim=[&](P pos){if(pos.x==149)chooser.frame=Mat::zeros(original.size(),original.type());};
        selection.tick();
        if(chooser.clicks.size()!=1)return 210;
    }
    if(std::filesystem::exists(data/"preview4510-0.raw")){
        auto capture=[&](int index){
            Mat m(540,960,CV_8UC4);
            std::ifstream input(data/("preview4510-"+std::to_string(index)+".raw"),std::ios::binary);
            if(!input.read((char*)m.data,m.total()*4))return Mat{};
            return m;
        };
        auto clean=capture(0),first=capture(1),last=capture(4);
        if(!previewStill(clean,first,first,{92,91}))return 238;
        if(!previewStill(clean,last,last,{87,85}))return 239;
    }
    for(auto file:{"fight456-2.raw","fight456-807.raw","fight456-1611.raw"}){
        if(!std::filesystem::exists(data/file))continue;
        Replay ui;
        Mat field(599,800,CV_8UC4);
        std::ifstream input(data/file,std::ios::binary);
        if(!input.read((char*)field.data,field.total()*4))return 232;
        Job normal=one;normal.opt.level=1;
        Session story(ui,normal,[](int,const string&){},nullptr,{});
        story.shared=true;story.plan=analyze(field);story.accepted=1;
        auto options=story.plan.sites({},{},false);
        if(options.empty()||cards(field).size()!=1)return 233;
        Card card=cards(field).front();
        Mat shifted=field.clone();
        field(Rect(0,0,770,599)).copyTo(shifted(Rect(30,0,770,599)));
        Mat dome=field.clone();
        dome(Rect(0,100,310,230)).setTo(cv::Scalar(10,110,10,255));
        if(!previewStill(field,dome,dome,{80,85})||previewStill(field,dome,shifted,{80,85})||
           previewStill(field,shifted,shifted,{80,85}))return 237;
        bool obscured=true;
        ui.onAim=[&](P q){
            ui.frame=field.clone();
            if(q.y==card.portraitY||obscured)ui.frame(Rect(255,529,63,27)).setTo(cv::Scalar::all(0));
        };
        story.buy(card,options);
        if(!ui.clicks.empty()||story.recovery.misses||story.slots[card.x].miss)return 234;
        obscured=false;
        ui.action=[&](P){ui.frame=Mat(field.size(),field.type(),cv::Scalar::all(100));ui.onAim={};};
        story.buy(card,options);
        if(ui.clicks.size()!=1||ui.clicks.front()!=P(card.x,card.portraitY))return 235;
        // An independent hit box from the captured portrait. The price below
        // y=536 must not be used. Simulate a preview only after a real hit.
        Replay sim;
        Session trial(sim,normal,[](int,const string&){},nullptr,{});
        trial.plan=story.plan;trial.shared=true;trial.crowded=string(file)!="fight456-2.raw";
        bool selected=false;
        sim.onAim=[&](P pos){
            sim.frame=field.clone();
            if(selected&&pos.y<140&&pos.y>42){
                auto r=Rect(cvRound(pos.x*2.5)-6,cvRound(pos.y*599./180)-21,13,24);
                sim.frame(r).setTo(cv::Scalar(2,240,2,255));
            }
        };
        sim.action=[&](P pos){
            if(pos.y>=140){
                int y=cvRound(pos.y*599./180);
                selected=pos.x>=107&&pos.x<=121&&y>=498&&y<536;
            }else sim.frame=Mat(field.size(),field.type(),cv::Scalar::all(100));
        };
        trial.buy(card,options);
        if(!selected||sim.clicks.size()!=2||sim.clicks.back().y>=140||!trial.receipt)return 236;
        // Reuse a captured field with a simulated placement acknowledgement.
        // Leave the cash unchanged to exercise the star-only confirmation path.
        trial.playing=true;trial.accepted=1;trial.crowded=true;
        trial.geometry.lock(field,trial.plan,now());
        trial.lockedRoad=trial.plan.road.clone();trial.lastLock=now();
        sim.action=[&](P pos){selected=pos.y>=140;sim.frame=field.clone();};
        for(int count=1;count<=3;count++){
            if(!trial.receipt)return 311;
            sim.frame=field.clone();selected=false;
            auto q=trial.receipt->site;int x=cvRound(q.x*2.5),y=cvRound(q.y*599./180);
            sim.frame(Rect(x-17,y,34,2)).setTo(cv::Scalar::all(255));
            sim.frame(Rect(x-4,y+4,8,2)).setTo(cv::Scalar::all(255));
            trial.tick();
            if(trial.owned.size()!=size_t(count)||trial.receipt)return 312;
            if(count<3){
                sim.frame=field.clone();trial.tick();
                if(!trial.receipt||sim.clicks.size()!=size_t(2*(count+1)))return 313;
            }
        }
    }
    if(std::filesystem::exists(data/"six4515-6-0.raw")&&std::filesystem::exists(data/"ring418.raw")){
        auto nearFrame=raw(data/"six4515-6-0.raw"),wide=raw(data/"ring418.raw");
        auto nearPlan=analyze(nearFrame,nullptr,true),widePlan=analyze(wide,nullptr,true);
        string source=CameraSchool::encode(nearFrame,nearPlan),destination=CameraSchool::encode(wide,widePlan);
        if(source.empty()||destination.empty()||!widePlan.exits()||CameraSchool::distance(source,destination)<3.5)return 287;
        QTemporaryDir tmp;if(!tmp.isValid())return 288;
        auto root=std::filesystem::path(tmp.path().toStdWString());
        ViewBook prior;prior.path=root/"window2-endless.views";
        prior.finish(widePlan.signature(),{{140,72}},true);
        CameraSchool common;common.importViews(two.opt,root);
        CameraSchool isolated;isolated.importViews(one.opt,root);
        if(!common.known.match(widePlan.signature())||isolated.known.match(widePlan.signature()))return 289;
        auto file=root/"camera-v1-endless.txt";common.load(file);
        for(int i=0;i<2;i++){
            Session longGame(replay,two,[](int,const string&){},nullptr,{});
            longGame.school=&common;longGame.cameraFrozen=true;
            longGame.steps.push_back({source,0,48,-4});longGame.finalViewKey=destination;
            longGame.owned={{140,72},{142,77},{175,60}};longGame.upgrades=3;
            longGame.history.start=now()-420;longGame.history.openingKey="endless-1200";
            longGame.history.executed=0;
            // Directly supply synthetic elapsed time independent of process uptime.
            if(longGame.history.start<=0){
                vector<CameraSchool::Sample> demo=longGame.steps;
                if(!common.train(demo,.85,destination,"endless-1200",0,.7))return 290;
            }else longGame.teach(false);
        }
        CameraSchool again;again.load(file);
        auto action=again.predict(source),build=again.predict(destination,"endless-1200");
        if(!action||action->dy!=48||action->wheel!=-4||!build||build->opening!=0||
           again.predict(destination,"endless-1000")||again.predict(destination))return 291;
    }
    if(std::filesystem::exists(data/"cam457-798.raw")){
        struct Camera:Replay{
            int moves=0,pitch=0;
            void view(int,int dy,int)override{moves++;pitch+=dy;}
        } cam;
        auto load=[&](int w,int h){
            cam.frame=Mat(h,w,CV_8UC4);
            std::ifstream input(data/("cam457-"+std::to_string(w)+".raw"),std::ios::binary);
            return bool(input.read((char*)cam.frame.data,cam.frame.total()*4));
        };
        Job normal=one;normal.opt.turn=true;normal.opt.level=1;
        Session story(cam,normal,[](int,const string&){},nullptr,{});
        if(!load(793,600))return 226;
        auto floorView=analyze(cam.frame);
        {
            CameraSchool sharedNet;auto start=cam.frame.clone();
            for(int i=0;i<2;i++){
                normal.opt.slot=i+1;
                Session teacher(cam,normal,[](int,const string&){},nullptr,{});
                teacher.school=&sharedNet;cam.frame=start;
                if(teacher.newPose(start,floorView)||teacher.steps.size()!=1||teacher.guided)return 280;
                if(!load(798,592)||!teacher.newPose(cam.frame,analyze(cam.frame)))return 281;
                teacher.record({114,300},{72,83});
                if(!teacher.cameraFrozen)return 282;
                teacher.observeEnd({Outcome::win,{}});
                teacher.observeEnd({Outcome::win,{}});
                if(sharedNet.samples.size()!=size_t(i+1))return 283;
            }
            normal.opt.slot=5;cam.frame=start;
            Session pupil(cam,normal,[](int,const string&){},nullptr,{});
            pupil.school=&sharedNet;
            if(pupil.newPose(start,floorView)||pupil.guided!=1||pupil.steps.size()!=1)return 284;
            if(pupil.newPose(start,floorView)||pupil.guided!=1)return 285;
            pupil.reset();
            if(pupil.guided||!pupil.steps.empty()||sharedNet.samples.size()!=2)return 286;
            cam.moves=cam.pitch=0;
        }
        story.tick();
        if(!story.playing||cam.pitch>=0||!cam.clicks.empty()||balance(cam.frame)!=1050)return 227;
        for(int i=0;i<24;i++){
            if(story.newPose(cam.frame,floorView)||cam.pitch < -54||cam.pitch>22)return 228;
        }
        int prior=cam.moves;
        if(!load(798,592))return 229;
        auto view=analyze(cam.frame);
        Geometry fixed;fixed.lock(cam.frame,view,now()-80);
        auto hidden=view;hidden.gates.clear();
        if(!fixed.sameLane(cam.frame,hidden))return 308;
        hidden.road.release();hidden.road=Mat::zeros(180,320,CV_8U);
        if(!fixed.sameLane(cam.frame,hidden))return 310;
        if(fixed.sameLane(Mat(cam.frame.size(),CV_8UC4,cv::Scalar::all(100)),hidden))return 309;
        if(view.exits()!=1||view.gates.front().center.x>115||!story.newPose(cam.frame,view)||cam.moves!=prior)return 230;
        for(auto q:view.sites({},{},false))if(view.road.at<uchar>(q)||view.blocked.at<uchar>(q))return 231;
    }
    for(auto file:{"night455-2.raw","night455-807.raw","night455-1611.raw"}){
        if(!std::filesystem::exists(data/file))continue;
        Replay ui;
        ui.frame=Mat(599,800,CV_8UC4);
        std::ifstream input(data/file,std::ios::binary);
        if(!input.read((char*)ui.frame.data,ui.frame.total()*4))return 212;
        Job normal=one;normal.opt.level=1;
        Session story(ui,normal,[](int,const string&){},nullptr,{});
        story.resultSeen=true;story.mapClick.attempts=4;
        story.tick();
        if(story.resultSeen||ui.clicks.size()!=1||ui.clicks[0].x!=232||std::abs(ui.clicks[0].y-72)>1)return 213;
        for(int n=2;n<=6;n++)if(menu(ui.frame,1,n).x)return 214;
        // A selected night alone must not trigger the dim, disabled Vote button.
        for(int y:{234,248})ui.frame(Rect(528,y,102,1)).setTo(cv::Scalar(0,100,0,255));
        if(menu(ui.frame,1,1).x)return 215;
        for(int y:{385,411})ui.frame(Rect(546,y,68,2)).setTo(cv::Scalar(0,240,0,255));
        ui.frame(Rect(560,396,38,7)).setTo(cv::Scalar(0,240,0,255));
        story.tick();
        if(ui.clicks.size()!=2||ui.clicks[1].x!=232||std::abs(ui.clicks[1].y-120)>1)return 216;
    }
    if(std::filesystem::exists(data/"pick10.8.raw")){
        auto choice=menu(raw(data/"pick10.8.raw"),1,6);
        if(choice.x!=232||choice.y<115)return 217;
    }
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
    {
        Mat wide=raw(data/"panel40.raw"),small;
        cv::resize(wide,small,{800,450},0,0,cv::INTER_AREA);
        for(int top:{75,91,113}){
            Mat window(600,800,CV_8UC4,cv::Scalar::all(0));
            small.copyTo(window(Rect(0,top,800,450)));
            auto info=panel(window);
            if(!info.open||!cross(panelArea(window,info)))return 240;
            if(std::abs(panelPoint(window,info,{253,127}).y-cvRound((top+317.5)*.3))>1)return 241;
            if(!info.offer&&!priceLayout(window,info))return 242;
            if(top==75){
                Replay tiled;
                Session tower(tiled,one,[](int,const string&){},nullptr,{});
                tower.shared=true;tower.units.push_back({{105,80},114});
                Mat field(599,800,CV_8UC4);
                std::ifstream input(data/"fight456-2.raw",std::ios::binary);
                if(input.read((char*)field.data,field.total()*4)){
                    tiled.frame=window.clone();
                    // A small-client cash HUD stays fixed when the panel changes.
                    auto hud=Rect(285,85,220,84);
                    field(hud).copyTo(tiled.frame(hud));
                    field.rowRange(470,599).copyTo(tiled.frame.rowRange(470,599));
                    if(!board(tiled.frame)||balance(tiled.frame)!=500||info.price!=1800)return 245;
                    tiled.action=[&](P pos){
                        if(pos==panelPoint(window,info,{308,53}))tiled.frame=field.clone();
                    };
                    tower.upgrade(0,tiled.frame);
                    if(tiled.clicks.empty()||tiled.clicks[0]!=panelPoint(window,info,{308,53}))return 244;
                }
            }
        }
    }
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
    // Exercise the per-window scheduler with 4:3 HUD captures, including
    // delayed rendering and clicks that have to yield to another client's YES.
    for(int i=0;i<6;i++){
        int height=i%2?599:600;
        Mat slow(height,800,CV_8UC4,cv::Scalar::all(0));
        std::ifstream input(data/"fight456-2.raw",std::ios::binary);
        if(!input.read((char*)slow.data,800*599*4))break;
        Mat quick=slow.clone();
        Mat tile;
        cv::resize((i<3?fast:whiteFast)(Rect(0,1024,192,192)),tile,{60,60},0,0,cv::INTER_AREA);
        // The captured 4:3 control is centred 123 px above the bottom.
        // Match that observed position, not the bottom margin of the 16:9 capture.
        tile.copyTo(quick(Rect(0,height-160,60,60)));
        if(speed(slow)!=1)return 319;
        if(speed(quick)!=2)return i<3?320:321;
        Replay ui;ui.frame=slow.clone();
        Job endless=two;endless.opt.slot=i+1;
        Session s(ui,endless,[](int,const string&){},nullptr,{});
        s.playing=s.crowded=s.shared=true;
        if(s.adjustSpeed(slow)||!ui.clicks.empty())return 322;
        s.owned={{83,78}};
        s.urgent=[](){return true;};
        if(s.adjustSpeed(slow)||!ui.clicks.empty())return 323;
        s.urgent=[](){return false;};
        s.tick();
        if(ui.clicks!=vector<P>{P(11,142)}||s.switched||s.speedTries!=1)return 324;
        if(s.adjustSpeed(slow)||ui.clicks.size()!=1)return 325;
        ui.frame=quick;
        if(s.adjustSpeed(quick)||!s.switched||ui.clicks.size()!=1)return 326;
        s.speedDue=now()-1;
        if(s.adjustSpeed(slow)||ui.clicks.size()!=1)return 327;
        s.reset();s.owned={{85,95}};
        if(s.adjustSpeed(quick)||!s.switched||ui.clicks.size()!=1)return 328;
        s.reset();s.owned={{85,95}};ui.frame=slow;
        ui.onAim=[&](P pos){if(pos==P(11,142))ui.frame=quick;};
        if(s.adjustSpeed(slow)||ui.clicks.size()!=1)return 329;
    }
    combat.speedDue=now()-1;
    Session delayed(purchase,two,[](int,const string&){},nullptr,{});
    delayed.owned.push_back(purchase.spot);delayed.speedTries=1;
    if(delayed.adjustSpeed(whiteFast)||!delayed.switched||purchase.toggles!=1)return 101;
    if(!combat.adjustSpeed(scene)||purchase.toggles!=2)return 97;
    if(combat.adjustSpeed(scene)||purchase.toggles!=2)return 98;
    combat.speedDue=now()-1;
    if(combat.adjustSpeed(fast)||purchase.toggles!=2||!combat.switched)return 152;
    // A successful purchase keeps unrelated rejected sites. Test expiry
    // of two new entries separately from penalties accumulated in combat.
    combat.clearSites();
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
    {
        Replay hover;
        Session retry(hover,two,[](int,const string&){},nullptr,{});
        retry.shared=retry.crowded=true;
        auto clean=raw(data/"loss270-1280.raw");
        hover.frame=clean.clone();
        hover.onAim=[&](P p){
            if(p.y>135)hover.frame(Rect(504,585,78,30)).setTo(cv::Scalar::all(0));
        };
        retry.tick();
        if(hover.clicks.size()!=1||hover.clicks.front()!=P(130,150))return 267;
        retry.reset();hover.clicks.clear();hover.frame=clean.clone();
        hover.onAim=[&](P p){
            if(p.y>135)hover.frame(Rect(450,565,380,70)).setTo(cv::Scalar::all(0));
        };
        retry.tick();
        if(!hover.clicks.empty()||retry.next<=now())return 268;
    }
    Replay ignored;ignored.frame=raw(data/"loss270-1280.raw");
    Session again(ignored,two,[](int,const string&){},nullptr,{});
    again.tick();again.lastReplay=now()-7;again.tick();
    if(ignored.clicks.size()!=2||again.memory.losses!=1)return 84;
    if(choose({{137,1200},{160,10000}},2200,{},now())!=0)return 85;
    return 0;
}
}
