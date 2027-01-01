#pragma once
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>
#include <string>
#include <map>
#include <set>
#include <filesystem>
#include <chrono>
#include <atomic>
#include <functional>
#include <memory>

namespace wp {
using cv::Mat; using cv::Rect; using P=cv::Point; using B=cv::Vec4b;
using std::vector; using std::string;
using Time=std::chrono::steady_clock;
inline double now(){return std::chrono::duration<double>(Time::now().time_since_epoch()).count();}
inline double dist(P a,P b){return std::hypot(a.x-b.x,a.y-b.y);}
inline bool near(P p,const vector<P>& pts,double radius){
    return std::any_of(pts.begin(),pts.end(),[&](P x){return dist(p,x)<radius;});
}
inline int peak(B c){return std::max({c[0],c[1],c[2]});}
inline int low(B c){return std::min({c[0],c[1],c[2]});}
inline Mat scaled(const Mat& m,int w=320,int h=180){
    if(m.cols==w&&m.rows==h)return m;
    Mat out; cv::resize(m,out,{w,h},0,0,cv::INTER_NEAREST_EXACT); return out;
}
inline Rect viewport(const Mat& m,double x,double y,double w,double h){
    return Rect(cvRound(x*m.cols),cvRound(y*m.rows),cvRound(w*m.cols),cvRound(h*m.rows))&Rect(0,0,m.cols,m.rows);
}
struct Card { int x=0, cost=-1, portraitY=161; };
struct Counter {int count=-1,limit=-1; bool full() const{return limit>0&&count>=limit;} bool operator==(const Counter&)const=default;};
struct Panel {bool open=false, offer=false;int price=-1; Mat stamp; bool maximum=false; int level=-1; Mat name; int top=0,height=0; P buy{},dismiss{}; bool upgradeRim=false;};
struct Stats {
    double damage=0,range=0,cooldown=0;
    bool valid()const{return damage>0&&damage<1e7&&range>0&&range<300&&cooldown>=.05&&cooldown<=60;}
    double power()const{return valid()?damage/cooldown*(1+std::min(60.,range)/100):0;}
    bool operator==(const Stats&)const=default;
};
struct UpgradeStats {
    Stats current,next;
    bool valid()const{return current.valid()&&next.valid()&&next.damage>=current.damage&&
        next.damage<=current.damage*10&&next.range>=current.range*.7&&next.range<=current.range*3&&
        next.cooldown>=current.cooldown*.15&&next.cooldown<=current.cooldown*2;}
    bool operator==(const UpgradeStats&)const=default;
};
bool upgradeSurface(const Mat&,const Panel&);
bool compactOffer(const Mat&,const Panel&);
UpgradeStats readStats(const Mat&,const Panel&);
inline bool buildInstead(int cost,int upgrade,int remaining,const Stats& card,const UpgradeStats& change){
    if(cost<=0||remaining==0)return false;
    if(upgrade<=0)return true;
    int count=std::min(remaining<0?100:remaining,upgrade/cost);
    if(!change.valid()||!card.valid())return count>=1;
    double gain=change.next.power()-change.current.power();
    return count>0?count*card.power()>=gain:card.power()/cost>=gain/upgrade;
}
enum class Outcome {unknown,win,loss};
struct EndScreen {Outcome state=Outcome::unknown; P yes{};};
int healthPercent(const Mat&);
int balance(const Mat&);
vector<Card> cards(const Mat&);
Counter placed(const Mat&);
Panel panel(const Mat&);
inline P panelPoint(const Mat& f,const Panel& p,P q){
    if(p.buy.x)return q.x==253?p.buy:p.dismiss;
    if(p.height)q.y=cvRound((p.top*180.+q.y*p.height)/f.rows);
    return q;
}
inline Mat panelArea(const Mat& f,const Panel& p){
    return p.height?f.rowRange(p.top,p.top+p.height):f;
}
int speed(const Mat&);
int waveNumber(const Mat&);
int vote(const Mat&);
bool voting(const Mat&); // half distance between item centers
P menu(const Mat&,int world,int level);
EndScreen outcome(const Mat&);
bool preview(const Mat& before,const Mat& after,P q);
bool star(const Mat& m,P q);
struct Gate {P center, contact; bool exit; float quality;};
struct Plan {
    Mat road,blocked;
    bool ring=false;
    vector<P> defenseForks;
    bool sameExitLane(const Plan&)const;
    bool openingSite(P,const Plan&)const;
    bool conflictsWith(const Plan&)const;
    P junction{},hub{};
    double ringScale=1;
    int flank(P q)const;
    vector<Mat> approaches;
    int bendCoverage(P q)const;
    int defenseTier(P q,const vector<P>& units)const;
    vector<Gate> gates;
    vector<vector<P>> paths;
    vector<P> forks;
    bool roof=false;
    int score=-1000;
    int exits()const;
    int entries()const{return int(gates.size())-exits();}
    bool usable(bool infinite)const;
    vector<P> sites(const vector<P>& units,const vector<P>& failed,bool infinite,bool expand=false)const;
    bool matches(const Plan& other,bool infinite)const;
    string signature()const;
};
struct Inference {virtual ~Inference()=default;virtual Mat predict(const Mat& f)=0;};
std::shared_ptr<Inference> loadModel(const std::filesystem::path&);
Plan analyze(const Mat&,Inference* model=nullptr,bool endless=false);
struct Window {
    uintptr_t id=0; unsigned long pid=0; int x=0,y=0,w=0,h=0;
    bool operator==(const Window&)const=default;
};
// Home embeds the caption in the client. Keep one content rectangle
// across the Home -> game transition, with Win32's normal top inset.
inline Window contentArea(Window w,int top,int inset){
    if(w.y==top&&inset>0&&inset<=w.h-270){w.y+=inset;w.h-=inset;}
    return w;
}
inline bool sameArea(Window a,Window b){
    return a.id&&a.id==b.id&&a.pid==b.pid&&a.x==b.x&&a.w==b.w&&
        std::abs(a.y-b.y)<=1&&std::abs(a.h-b.h)<=1;
}
vector<Window> enumerate();
struct Options {int world=0,level=0,slot=1,delay=100; bool diagnostics=false,learn=false,infinite=false,turn=true,unlimited=true,win=true,loss=true,titles=true,transit=false,rejoin=false,field=false,privateServer=false,forceAll=false;};
inline void configureEntry(Options& o,bool homeEnabled,bool privateEnabled){
    o.rejoin=o.transit&&homeEnabled&&(privateEnabled||o.world>0||o.infinite);
    o.privateServer=o.rejoin&&privateEnabled;
}
struct Job{
    Window window;Options opt;
    // nullopt while recovering, empty window on terminal failure.
    std::function<std::optional<Window>(Window)> recover{};
    std::function<bool(Window)> closeFault{};
    std::function<bool(Window)> confirmClose{};
    std::function<void()> abortClose{};
    std::function<string(Window)> connectionTrace{};
    // Only armed by Recovery after WM_CLOSE on a verified process.
    std::function<void(Window)> finishClose{};
};
struct Stopped{};
struct Grid{int columns=0,width=0,height=0;};
inline Grid gridFor(int count,int width,int height,int borderX,int borderY){
    if(count<1)return {};
    int cols=std::min({count,4,width/(800+borderX)});
    if(!cols)return {};
    int rows=(count+cols-1)/cols;
    int avail=height/rows-borderY;
    if(count>=3&&avail>=600)return {cols,800,600};
    int scale=std::min({80,(width/cols-borderX)/16,avail/9});
    if(scale<50)return {};
    return {cols,scale*16,scale*9};
}
using Logger=std::function<void(int,const string&)>;
bool prepareGridWindow(Window w,int slot,const Logger& log,const std::atomic<bool>* stop);
bool gridSelfTest();
void tileWindows(vector<Job>& jobs,const Logger& log,const std::atomic<bool>* stop=nullptr);
struct Lost:std::runtime_error{using runtime_error::runtime_error;};
struct FocusLost:Lost{using Lost::Lost;};
struct WindowUnavailable:Lost{using Lost::Lost;};
struct Teacher {
    virtual ~Teacher()=default;
    virtual int sample(const Mat&,int,int,int,int,double)=0;
    virtual int count()const=0;
    virtual bool waiting()const=0;
    virtual void pause(double)=0;
    virtual bool checkpoint()=0;
    virtual bool save()=0;
};
struct F8Button {
    bool held=false;
    bool pressed(bool down){bool rising=down&&!held;held=down;return rising;}
};
vector<int> lessonSizes(const std::filesystem::path&);
bool editLesson(const std::filesystem::path&,int);
std::unique_ptr<Teacher> teacher(const std::filesystem::path&);
struct IO{
    virtual void selectClients(const vector<Job>&){}
    virtual ~IO()=default;
    virtual void checkFocus(){}
    virtual bool awaitFocus(){return false;}
    // Independent, read-only capture. Never use as authority for a click.
    virtual bool backgroundMenu(const Window&,P){return false;}
    virtual Mat snapshot(const Window&)const{return {};}
    virtual bool closed(const Window&){return false;}
    virtual void activate(const Window&,bool)=0;
    virtual Mat grab(const Window&,bool background=false)=0;
    virtual void aim(P)=0;
    virtual void press(P)=0;
    virtual void searchLegacy(){throw Lost("Ввод в поиск недоступен");}
    virtual void escapeMenu(){throw Lost("Клавиши меню недоступны");}
    virtual void walk(int,int){throw Lost("Ходьба недоступна");}
    virtual void view(int dx,int dy,int wheel)=0;
    virtual void wait(int ms)=0;
    virtual string backend()=0;
};
std::unique_ptr<IO> desktop(uintptr_t owner,std::atomic<bool>& stop);
void run(IO&,const vector<Job>&,std::atomic<bool>&,Logger,const std::filesystem::path&,std::shared_ptr<Inference> model={});
int testSessions(const std::filesystem::path& data);
Mat raw(const std::filesystem::path&);
int selfTest(const std::filesystem::path& fixtures={});
}
