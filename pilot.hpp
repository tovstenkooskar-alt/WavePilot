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
struct Panel {bool open=false, offer=false;int price=-1; Mat stamp; bool maximum=false; int level=-1; Mat name; int top=0,height=0; P buy{},dismiss{};};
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
    P junction{},hub{};
    double ringScale=1;
    int flank(P q)const;
    vector<Mat> approaches;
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
vector<Window> enumerate();
struct Options {int world=0,level=0,slot=1,delay=100; bool diagnostics=false,learn=false,infinite=false,turn=true,unlimited=true,win=true,loss=true,titles=true;};
struct Job{Window window;Options opt;};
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
void tileWindows(vector<Job>& jobs);
struct Lost:std::runtime_error{using runtime_error::runtime_error;};
struct WindowUnavailable:Lost{using Lost::Lost;};
struct IO{
    virtual void selectClients(const vector<Job>&){}
    virtual ~IO()=default;
    // Independent, read-only capture. Never use as authority for a click.
    virtual bool backgroundMenu(const Window&,P){return false;}
    virtual Mat snapshot(const Window&)const{return {};}
    virtual bool closed(const Window&){return false;}
    virtual void activate(const Window&,bool)=0;
    virtual Mat grab(const Window&,bool background=false)=0;
    virtual void aim(P)=0;
    virtual void press(P)=0;
    virtual void view(int dx,int dy,int wheel)=0;
    virtual void wait(int ms)=0;
    virtual string backend()=0;
};
std::unique_ptr<IO> desktop(uintptr_t owner,std::atomic<bool>& stop);
using Logger=std::function<void(int,const string&)>;
void run(IO&,const vector<Job>&,std::atomic<bool>&,Logger,const std::filesystem::path&,std::shared_ptr<Inference> model={});
int testSessions(const std::filesystem::path& data);
Mat raw(const std::filesystem::path&);
string inspect(const Mat&);
int selfTest(const std::filesystem::path& fixtures={});
}
