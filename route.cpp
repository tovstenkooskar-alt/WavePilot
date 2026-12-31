#include "pilot.hpp"
#include <queue>
#include <sstream>
namespace wp {
namespace {
constexpr int W=320,H=180;
bool field(P p){return p.x>=4&&p.x<316&&p.y>=4&&p.y<144&&!(p.y<39&&p.x>=96&&p.x<224)&&!(p.x<24&&p.y>129);}
Rect patch(P q,int radius){return Rect(q.x-radius,q.y-radius,2*radius+1,2*radius+1)&Rect(0,0,W,H);}
struct Blob{P pos;int w,h,n;};
vector<Blob> components(const Mat& m,int threshold,int limit,Mat* accepted=nullptr){
    Mat ids,stats,centers;
    int n=cv::connectedComponentsWithStats(m,ids,stats,centers,8,CV_32S);
    vector<Blob> result;
    for(int i=1;i<n;i++){
        auto v=stats.ptr<int>(i);
        if(v[4]<threshold||v[4]>limit)continue;
        int w=v[2],h=v[3];
        if(accepted){
            if(std::max(w,h)<22||v[4]>std::max(w,h)*52)continue;
            Rect r(v[0],v[1],w,h);
            (*accepted)(r).setTo(255,ids(r)==i);
        }
        result.push_back({{cvRound(centers.at<double>(i,0)),cvRound(centers.at<double>(i,1))},w,h,v[4]});
    }
    return result;
}
int count(const Mat& m,P q,int r){return cv::countNonZero(m(patch(q,r)));}
P contact(P q,const Mat& road,int range){
    P best;double cost=range;
    auto r=patch(q,range);
    for(int y=r.y;y<r.br().y;y+=2)for(int x=r.x;x<r.br().x;x+=2){
        P p(x,y);double d=dist(q,p);
        if(d<cost&&road.at<uchar>(p)&&count(road,p,3)>=28){best=p;cost=d;}
    }
    return best;
}
vector<Gate> findGates(const Mat& lamps,const Mat& dark,const Mat& door,const Mat& road,
                       const Mat& blue,const Mat& f,bool exit,bool redLane=false){
    auto blobs=components(lamps,3,118);
    vector<Gate> out;
    for(auto b:blobs){
        P p=b.pos;
        if(!field(p)||b.w>13||b.h>14||b.h<2||b.w<2||b.n<.32*b.w*b.h||p.y<9)continue;
        int bright=0;
        for(int y=p.y-2;y<=p.y+2;y++)for(int x=p.x-2;x<=p.x+2;x++)
            if(lamps.at<uchar>(y,x))bright=std::max(bright,int(f.at<B>(y,x)[exit?2:0]));
        if(bright<(exit?216:157))continue;
        // A coloured sign alone is insufficient. Locate the dark opening and check the door leaf.
        int rim=count(door,p,5);
        // Close lamps can cover the entire 11x11 patch. Sample the surrounding leaf.
        int radius=std::max(b.w,b.h)/2+4;
        bool large=exit&&std::max(b.w,b.h)>=8;
        if(large)rim=std::max(rim,count(door,p,radius)*121/((2*radius+1)*(2*radius+1)-b.n));
        if(rim<12)continue;
        int strong=0;
        for(int y=std::max(0,p.y-b.h/2-1);y<=std::min(H-1,p.y+b.h/2+1);y++)
            for(int x=std::max(0,p.x-b.w/2-1);x<=std::min(W-1,p.x+b.w/2+1);x++){
                B c=f.at<B>(y,x);
                if(lamps.at<uchar>(y,x))strong+=exit?(c[2]>=226&&std::max(c[0],c[1])<86):c[0]>170;
            }
        
        P hole;double best=0;
        for(int dy=-14;dy<=14;dy+=2)for(int dx=-16;dx<=16;dx+=2){
            P m=p+P(dx,dy);if(!field(m)||dist(p,m)<6||dist(p,m)>17)continue;
            double s=count(dark,m,4)-.65*dist(p,m);
            if(s>best){best=s;hole=m;}
        }
        if(best<16)continue;
        bool pair=false;
        for(auto c:blobs){
            if(dist(p,c.pos)<10||dist(p,c.pos)>39||c.h<2||c.w<2||count(door,c.pos,5)<12)continue;
            P mid=(p+c.pos)*.5;
            if(dist(mid,hole)<=8&&count(dark,mid,4)>=39){hole=mid;pair=true;break;}
        }
        if(exit&&!pair){
            // A lamp is isolated on a door. Reject repeated stripes and cropped fragments.
            if(p.x<9||p.x>W-9)continue;
            // Small star fragments next to a dark unit have no deep doorway.
            if(b.n<=6&&best<52)continue;
            int adjacent=count(lamps,p,13)-b.n;
            // A red Exit sign can sit immediately above the lamp on indoor maps.
            bool signAbove=redLane&&rim>=24&&b.n>=10&&best>=50&&
                           count(lamps,p,7)==b.n&&count(lamps,p+P(10,-12),5)>=8;
            if(adjacent>std::max(10,b.n/2)&&rim<52&&!signAbove)continue;
        }
        if(!pair&&strong<std::max(2.,b.n*.3))continue;
        if(exit&&(count(blue,hole,16)>=5||count(blue,p,10)>=5))continue;
        if(!pair&&(rim<20||b.w>2*b.h||b.h>3*b.w))continue;
        P lane=contact(hole,road,pair?46:large?40:33);
        if(!pair&&exit&&dist(lane,hole)<5&&rim<43)continue;
        if(!lane.x||dist(p,lane)>(pair?53:40)||(!pair&&count(road,lane,13)<75))continue;
        // Red decorations can form one weak "lamp" above the blue
        // entrance. Look at the actual road contact as well as the shadow.
        if(exit&&!pair&&best<43&&count(blue,lane,17)>=8)continue;
        if(!pair&&best<43&&rim<32)continue;
        float reliability=float(best+std::min(40,rim)+(pair?50:0)-dist(hole,lane)*.4);
        Gate g{hole,lane,exit,reliability};
        auto it=std::find_if(out.begin(),out.end(),[&](Gate a){return dist(a.center,hole)<29||dist(a.contact,lane)<10;});
        if(it==out.end())out.push_back(g);else if(it->quality<reliability)*it=g;
    }
    std::sort(out.begin(),out.end(),[](auto& a,auto& b){return a.quality>b.quality;});
    if(out.size()>6)out.resize(6);
    return out;
}
static const P dirs[]={{1,0},{0,1},{-1,0},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
void trace(Plan& plan){
    vector<P> targets;
    for(auto& gate:plan.gates)if(gate.exit)targets.push_back(gate.contact);
    if(targets.empty())for(auto& gate:plan.gates)targets.push_back(gate.contact);
    vector<Mat> depths;
    for(auto start:targets){
        // Keep the entire walkable component even if some entry doors are off-screen.
        Mat depth(H,W,CV_32S,cv::Scalar(-1));
        std::queue<P> queue;queue.push(start);depth.at<int>(start)=0;
        vector<P> branch;P far=start;
        while(!queue.empty()){
            P p=queue.front();queue.pop();far=p;
            int k=depth.at<int>(p);
            if(k%2==0&&p.x%2==0)branch.push_back(p);
            for(P d:dirs){
                P q=p+d;
                if(q.x<0||q.y<0||q.x>=W||q.y>=H||depth.at<int>(q)>=0||!plan.road.at<uchar>(q))continue;
                depth.at<int>(q)=k+1;queue.push(q);
            }
        }
        // Distance along the connected road, not across a wall or neighbouring lane.
        if(plan.exits()){
            Mat approach;
            cv::inRange(depth,cv::Scalar(0),cv::Scalar(25),approach);
            if(depth.at<int>(far)<14)approach.setTo(0);
            plan.approaches.push_back(approach);
        }
        if(depth.at<int>(far)<14)continue;
        depths.push_back(depth);
        plan.paths.push_back(std::move(branch));
        for(auto& gate:plan.gates){
            if(gate.exit||depth.at<int>(gate.contact)<=14)continue;
            vector<P> path;
            for(P p=gate.contact;p!=start;){
                path.push_back(p);
                for(P d:dirs){
                    P q=p+d;
                    if(q.x>=0&&q.y>=0&&q.x<W&&q.y<H&&depth.at<int>(q)==depth.at<int>(p)-1){p=q;break;}
                }
            }
            plan.paths.push_back(std::move(path));
        }
    }
    for(int y=31;y<136;y+=4)for(int x=18;x<303;x+=4){
        P p(x,y);
        if(!plan.road.at<uchar>(p)||count(plan.road,p,4)<54||near(p,plan.forks,20))continue;
        bool ring[36]={};
        for(int i=0;i<36;i++){
            double a=i*CV_PI/18;
            P q=p+P(cvRound(17*cos(a)),cvRound(17*sin(a)));
            ring[i]=plan.road.at<uchar>(q)>0;
        }
        int arcs=0,hits=0;
        for(int i=0;i<36;i++){arcs+=!ring[(i+35)%36]&&ring[i]&&ring[(i+1)%36];hits+=ring[i];}
        if(arcs>=3&&hits>=7&&hits<=25)plan.forks.push_back(p);
    }
    // Require three arms on a second circle. Decorations and detached
    // green islands must not become emergency targets.
    for(P fork:plan.forks){
        if(fork.y<45||fork.y>123||fork.x<32||fork.x>287)continue;
        bool arm[48]={};int total=0,arcs=0;
        for(int i=0;i<48;i++){
            double t=i*CV_PI/24;
            P q=fork+P(cvRound(22*cos(t)),cvRound(22*sin(t)));
            arm[i]=count(plan.road,q,2)>=10;
            total+=arm[i];
        }
        for(int i=0;i<48;i++)arcs+=!arm[(i+47)%48]&&arm[i]&&arm[(i+1)%48];
        if(arcs<3||total<8||total>38)continue;
        bool connected=false;
        for(const auto& depth:depths){
            int d=depth.at<int>(fork);
            if(d>=9&&d<=(plan.exits()?56:126)){connected=true;break;}
        }
        if(!connected)continue;
        if(std::any_of(plan.gates.begin(),plan.gates.end(),[&](const Gate& g){return dist(g.center,fork)<26;}))continue;
        plan.defenseForks.push_back(fork);
    }
}
}
// Reference landmarks relative to the centre of the six-sided Endless loop.
// Fit a rotation, translation and uniform scale from pairs of observed entrances.
static void fitRing(Plan& a,const Mat& f,const vector<Gate>& entries){
    if(entries.size()<2||a.roof)return;
    const P doors[]={{-60,-35},{60,-35},{66,31},{-65,34}};
    const P corners[]={{-1,-34},{31,-18},{34,18},{1,37},{-33,21},{-32,-17}};
    int best=0;
    Gate portal{};
    for(auto& left:entries)for(auto& right:entries){
        P v=right.center-left.center;
        if(v.dot(v)<1600)continue;
        for(auto first:doors)for(auto second:doors){
            P u=second-first;
            if(u==P())continue;
            double c=double(u.dot(v))/u.dot(u),s=double(u.cross(v))/u.dot(u);
            double scale=std::hypot(c,s);
            if(scale<.64||scale>1.55)continue;
            auto at=[&](P p){
                p-=first;
                return left.center+P(cvRound(c*p.x-s*p.y),cvRound(s*p.x+c*p.y));
            };
            int matches=0;
            for(P ref:doors)for(auto& g:entries)
                if(dist(at(ref),g.center)<9*scale){matches++;break;}
            // With two entrances only, demand a complete loop, separate lamps and a connected stem.
            if(matches<2||(matches==2&&v.dot(v)<4900))continue;
            P center=at({}),fork=at(corners[0]),exit=at({-2,-73});
            if(exit.x<6||exit.x>=314||exit.y<4||exit.y>=146||!field(fork)||
               !field(center)||count(a.road,center,7)>80)continue;
            // Do not infer the exit from the symmetric road layout alone.
            auto lamp=[&](P predicted){
                int n=0;
                Rect r=patch(predicted,cvRound(7*scale));
                for(int y=r.y;y<r.br().y;y++)for(int x=r.x;x<r.br().x;x++){
                    auto pixel=f.at<B>(y,x);
                    n+=pixel[2]>214&&std::max(pixel[0],pixel[1])<96;
                }
                return n>=2;
            };
            if(!lamp(at({-11,-73}))||!lamp(at({7,-73})))continue;
            int shadow=0;
            for(int y=-4;y<=4;y++)for(int x=-4;x<=4;x++){
                P t=exit+P(x,y);
                shadow+=peak(f.at<B>(t))<60;
            }
            if(shadow<17)continue;
            int hits=0,edges=0;
            for(int i=0;i<6;i++){
                int n=0;
                for(int k=0;k<6;k++){
                    P p=at((corners[i]*(6-k)+corners[(i+1)%6]*k)*(1./6));
                    if(field(p)&&count(a.road,p,3)>=12)n++;
                }
                hits+=n;edges+=n>=4;
            }
            if(edges<5||hits<28||(matches==2&&(edges!=6||hits<34)))continue;
            P lane=contact(fork,a.road,9);
            if(!lane.x)continue;
            int linked=0;
            for(int k=1;k<=5;k++){
                P p=fork+(exit-fork)*(k*.09);
                if(field(p)&&count(a.road,p,3)>=10)linked++;
            }
            if(linked<(matches==2?3:2))continue;
            int merit=matches*20+hits+linked;
            if(merit<=best)continue;
            best=merit;portal={exit,lane,true,150};
            a.ring=true;a.hub=center;a.junction=lane;a.ringScale=scale;
        }
    }
    if(a.ring){
        if(std::any_of(entries.begin(),entries.end(),[&](auto& e){return dist(e.center,portal.center)<24;})){
            a.ring=false;return;
        }
        std::erase_if(a.gates,[&](auto& g){return g.exit&&dist(g.center,portal.center)<30;});
        a.gates.insert(a.gates.begin(),portal);
    }
}
int Plan::flank(P q)const{
    if(!ring||dist(q,junction)>30*ringScale||dist(q,hub)<17*ringScale)return 0;
    P axis=hub-junction;
    double side=axis.cross(q-junction)/std::max(1.,dist(hub,junction));
    return side>5*ringScale?1:side< -5*ringScale?-1:0;
}
Plan analyze(const Mat& frame,Inference* model,bool endless){
    auto f=scaled(frame);
    Plan a;
    Mat road=Mat::zeros(H,W,CV_8U),red=road.clone(),blue=road.clone(),dark=road.clone(),door=road.clone(),cloud=road.clone();
    a.blocked=road.clone();a.road=road.clone();
    Mat carpet=road.clone(),rust=road.clone(),blueVeto=road.clone(),net;
    if(model)net=model->predict(f);
    int sky=0,center=0;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        P p(x,y);B c=f.at<B>(p);
        int b=c[0],g=c[1],r=c[2],l=low(c),v=peak(c);
        if(y<50&&x>=80&&x<240&&v<23)center++;
        if(y<57&&x>=10&&x<310&&v<23)sky++;
        B pred=net.empty()?B(0,0,0,0):net.at<B>(p);
        // The HUD exclusion cuts through the door lamps below the health bar.
        // Preserve actual blue pixels as negative evidence only, never as targets.
        if(y>=30&&b>142&&g>=66&&b>g*1.14&&r<65)blueVeto.at<uchar>(p)=255;
        if(!field(p)){a.blocked.at<uchar>(p)=255;continue;}
        bool green=g>=29&&g<=115&&g>=b-2&&g>r+7&&b>7;
        bool brick=r>=108&&r<=202&&g>=42&&g<=133&&r>=1.43*g&&r<2.8*g&&std::abs(g-b)<18;
        if(!endless&&r>=52&&r<=143&&r>2.6*std::max(g,b)&&b<38&&g<35)carpet.at<uchar>(p)=255;
        if(brick)rust.at<uchar>(p)=255;
        if(green||pred[0])road.at<uchar>(p)=255;
        if(v-l<14&&l>=62&&v<174)cloud.at<uchar>(p)=255;
        if((r>=172&&r>std::max(b,g)*2)||(pred[2]&&r>=155&&r>1.8*std::max(g,b)))red.at<uchar>(p)=255;
        if((b>142&&g>=66&&b>g*1.14&&r<65)||pred[1])blue.at<uchar>(p)=255;
        if(v<59&&r<51&&g<51)dark.at<uchar>(p)=255;
        if(l>=62&&v<=224&&v-l<73&&g>=.65*r)door.at<uchar>(p)=255;
        if((g>120&&g>1.8*std::max(r,b))||pred[3]||v<42||v-l>std::max(62,int(v*.64))||r>239||y<40||y>137||x<15||x>306)
            a.blocked.at<uchar>(p)=255;
    }
    a.roof=sky>10100&&center>4000;
    auto clean=[&](Mat input){
        cv::morphologyEx(input,input,cv::MORPH_CLOSE,cv::getStructuringElement(cv::MORPH_ELLIPSE,{5,5}));
        cv::morphologyEx(input,input,cv::MORPH_OPEN,cv::getStructuringElement(cv::MORPH_RECT,{3,3}));
        components(input,105,11000,&a.road);
    };
    if(!endless){
        cv::morphologyEx(carpet,carpet,cv::MORPH_OPEN,cv::getStructuringElement(cv::MORPH_RECT,{3,3}));
        components(carpet,320,10000,&a.road);
    }
    bool redLane=cv::countNonZero(a.road)>0;
    if(redLane&&findGates(red,dark,door,a.road,blue,f,true,true).empty()){
        // Do not replace another map's lane with an unrelated red decoration.
        a.road.setTo(0);redLane=false;
    }
    if(redLane){
        // Indoor tiles next to the carpet are dark grey. Keep the road margin
        // and reject black openings, bright props and saturated colours.
        for(int y=44;y<136;y++)for(int x=18;x<303;x++){
            P q(x,y);auto c=f.at<B>(q);
            if(low(c)>=32&&peak(c)<42&&peak(c)-low(c)<=8&&count(a.road,q,18)>=38)
                a.blocked.at<uchar>(q)=0;
        }
    }else clean(road);
    if(!redLane&&cv::countNonZero(a.road)<480)clean(rust);
    if(cv::countNonZero(a.road)<270)clean(cloud);
    cv::bitwise_or(blueVeto,blue,blueVeto);
    a.gates=findGates(red,dark,door,a.road,blueVeto,f,true,redLane);
    auto entrances=findGates(blue,dark,door,a.road,blue,f,false);
    // Resolve conflicts before path tracing. A single opening cannot serve both roles.
    std::erase_if(a.gates,[&](const Gate& e){
        return std::any_of(entrances.begin(),entrances.end(),[&](const Gate& in){
            return dist(in.center,e.center)<14||
                   (dist(in.center,e.center)<24&&dist(in.contact,e.contact)<10);
        });
    });
    a.gates.insert(a.gates.end(),entrances.begin(),entrances.end());
    if(endless)fitRing(a,f,entrances);
    trace(a);
    cv::dilate(a.blocked,a.blocked,cv::getStructuringElement(cv::MORPH_ELLIPSE,{5,5}));
    Mat margin;
    cv::dilate(a.road,margin,cv::getStructuringElement(cv::MORPH_ELLIPSE,{9,9}));
    cv::bitwise_or(margin,a.blocked,a.blocked);
    int coverage=0;
    for(auto& g:a.gates)if(g.exit){
        int area=0;
        for(int y=42;y<=135;y+=4)for(int x=18;x<304;x+=4){
            double d=dist(g.center,{x,y});
            if(d>24&&d<68&&!a.blocked.at<uchar>(y,x)&&count(a.road,{x,y},13)>=46)area++;
        }
        coverage+=std::min(area,58)+int(g.quality*.21)-int(std::abs(g.center.x-160)*.15)
                    -std::max(0,g.center.y-89)-std::max(0,27-g.center.y);
        bool linked=false;
        for(auto fork:a.forks){
            if(dist(fork,g.contact)>62)continue;
            for(const auto& path:a.paths){
                if(near(g.contact,path,5)&&near(fork,path,6)){linked=true;break;}
            }
            if(linked)break;
        }
        if(linked)coverage+=65;
        coverage-=std::max(0,65-std::min(g.center.x,W-g.center.x))*2+std::max(0,44-g.center.y)*2;
    }
    a.score=a.roof?-1000:coverage+(a.ring?220:0)+std::min(56,cv::countNonZero(a.road)/67)+a.exits()*95+
        std::min(a.entries(),4)*9+std::min(4,int(a.forks.size()))*7+std::min(4,int(a.paths.size()))*9;
    return a;
}
int Plan::exits()const{return std::count_if(gates.begin(),gates.end(),[](auto g){return g.exit;});}
bool Plan::conflictsWith(const Plan& other)const{
    for(const auto& out:gates)if(out.exit)
        for(const auto& in:other.gates)if(!in.exit&&
            (dist(out.center,in.center)<16||(dist(out.center,in.center)<25&&dist(out.contact,in.contact)<11)))return true;
    return false;
}
// A junction is useful for scouting but cannot authorize a placement.
bool Plan::usable(bool)const{
    return !roof&&exits()>0&&!road.empty()&&!paths.empty()&&cv::countNonZero(road)>=290;
}
bool Plan::sameExitLane(const Plan& other)const{
    if(!matches(other,false)||road.size()!=other.road.size())return false;
    Mat shared;cv::bitwise_and(road,other.road,shared);
    return cv::countNonZero(shared)*100>=60*std::max(cv::countNonZero(road),cv::countNonZero(other.road));
}
// On a multi-exit map agreement about the far exit cannot validate
// a point near a different gate that disappeared between observations.
static bool guards(P q,const Gate& g,const vector<Gate>& gates){
    if(!g.exit||dist(q,g.center)>76||dist(q,g.contact)>62||
       (g.contact-g.center).dot(q-g.center)<0)return false;
    return std::none_of(gates.begin(),gates.end(),[&](const Gate& other){
        return dist(q,other.center)<(other.exit?26:32)||
               (!other.exit&&dist(q,other.contact)+5<dist(q,g.contact));
    });
}
bool Plan::openingSite(P q,const Plan& other)const{
    for(const auto& g:gates)if(guards(q,g,gates))
        for(const auto& h:other.gates)
            if(h.exit&&dist(g.center,h.center)<7&&dist(g.contact,h.contact)<12&&guards(q,h,other.gates))return true;
    return false;
}
bool Plan::matches(const Plan& other,bool infinite)const{
    if(!usable(infinite)||!other.usable(infinite))return false;
    if(conflictsWith(other)||other.conflictsWith(*this))return false;
    for(auto& a:gates)if(a.exit){
        for(auto& b:other.gates)if(a.exit==b.exit&&dist(a.center,b.center)<7&&dist(a.contact,b.contact)<12)return true;
    }
    return false;
}
string Plan::signature()const{
    if(road.empty())return {};
    std::ostringstream s;
    for(auto g:gates)if(g.exit)s<<g.center.x/12<<'_'<<g.center.y/12<<'_';
    for(int y=42;y<139;y+=24)for(int x=16;x<310;x+=32)s<<(count(road,{x,y},10)>56);
    return s.str();
}
// On the inner side of a bend, two arms of the road are visible
// from the site and the chord between them crosses walkable ground.
int Plan::bendCoverage(P q)const{
    if(road.empty()||road.size()!=cv::Size(W,H))return 0;
    static const std::array<P,16> rays=[]{
        std::array<P,16> r{};
        for(int i=0;i<16;++i)r[i]={cvRound(21*cos(CV_PI*i/8)),cvRound(21*sin(CV_PI*i/8))};
        return r;
    }();
    auto hit=[&](P p){
        if(p.x<2||p.x>=W-2||p.y<2||p.y>=H-2)return false;
        int n=0;
        for(int y=-2;y<=2;y+=2)for(int x=-2;x<=2;x+=2)n+=road.at<uchar>(p+P{x,y})!=0;
        return n>=6;
    };
    unsigned bits=0;
    for(int i=0;i<16;++i)if(hit(q+rays[i]))bits|=1u<<i;
    int best=0;
    for(int i=0;i<16;i++)if(bits&(1u<<i))for(int step:{4,5,6}){
        int j=(i+step)%16;
        if(!(bits&(1u<<j)))continue;
        if(hit(q+(rays[i]+rays[j])*.5))continue;
        int spread=int(bool(bits&(1u<<((i+15)%16))))+int(bool(bits&(1u<<((j+1)%16))));
        best=std::max(best,1+spread);
    }
    return best;
}
int Plan::defenseTier(P q,const vector<P>& units)const{
    int best=0;
    size_t i=0;
    for(const auto& g:gates)if(g.exit){
        if(i>=approaches.size())break;
        const auto& lane=approaches[i++];
        auto covers=[&](P p){
            return dist(p,g.contact)<=34&&count(lane,p,17)>=22;
        };
        if(!covers(q))continue;
        int n=std::count_if(units.begin(),units.end(),covers);
        best=std::max(best,n==0?2:n==1?1:0);
    }
    if(ring&&best>0&&exits()==1){
        int side=flank(q);
        if(side&&std::none_of(units.begin(),units.end(),[&](P u){return flank(u)==side;}))best+=2;
    }
    return best;
}
vector<P> Plan::sites(const vector<P>& units,const vector<P>& failed,bool infinite,bool expand)const{
    if(!usable(infinite))return {};
    Mat support=Mat::zeros(H,W,CV_8U);
    for(auto& path:paths)for(P p:path)support.at<uchar>(p)=255;
    cv::dilate(support,support,cv::getStructuringElement(cv::MORPH_RECT,{5,5}));
    vector<std::pair<double,P>> options;
    for(int y=44;y<136;y+=3)for(int x=18;x<303;x+=3){
        P q(x,y);
        if(ring&&dist(q,hub)<17*ringScale)continue;
        if(blocked.at<uchar>(q)||near(q,units,8)||near(q,failed,7)||count(blocked,q,3)>9)continue;
        if(count(support,q,18)<27||count(road,q,18)<38)continue;
        double merit=-1e4;
        bool forbidden=false;
        for(auto& g:gates){
            double d=dist(q,g.center);
            if(d<(g.exit?26:32)){forbidden=true;break;}
            if(!g.exit)continue;
            // Widening after misses must never move the opening defence to
            // the opposite end of the lane, even if the learned rank is high.
            if(units.empty()){
                if(!guards(q,g,gates))continue;
            }else if(d>(expand?112:76)||dist(q,g.contact)>(expand?98:62))continue;
            P axis=g.contact-g.center;
            if(axis.dot(q-g.center)<0)continue;
            if(g.exit&&infinite&&!ring&&axis.dot(axis)>36&&
                axis.dot(q-g.contact)<0&&!defenseTier(q,units)&&!near(q,defenseForks,22))continue;
            int nearby=0;
            for(auto u:units)nearby+=dist(u,g.contact)<54;
            double score=42-std::abs(d-38)*.9-nearby*46;
            if(g.exit)score-=std::max(0.,dist(q,g.contact)-22)*1.5;
            merit=std::max(merit,score);
        }
        if(forbidden||merit<=-1e4)continue;
        for(auto f:forks)if(dist(q,f)<28){merit+=38-dist(q,f)*.6;break;}
        if(!units.empty()){
            double closest=1e6;
            for(auto p:units)closest=std::min(closest,dist(q,p));
            // Keep a gap for selection, but prefer a compact line on the same lane.
            merit+=std::max(0.,54.-3.*std::abs(closest-14.));
        }
        merit+=std::min(550,count(road,q,21))*.13+std::min(155,count(road,q,12))*.18;
        int tier=defenseTier(q,units);
        if(tier){
            int covered=0;
            for(const auto& lane:approaches)covered=std::max(covered,count(lane,q,17));
            merit+=tier*500+std::min(190,covered)*.44;
        }
        if(!ring&&near(q,defenseForks,22))merit+=infinite?115:42;
        if(infinite){
            merit+=bendCoverage(q)*24;
            if(!units.empty()&&near(q,units,24)&&!near(q,units,11))merit+=24;
        }
        options.emplace_back(merit,q);
    }
    std::sort(options.begin(),options.end(),[](auto a,auto b){return a.first>b.first;});
    vector<P> out;
    for(auto [_,q]:options)if(!near(q,out,8))out.push_back(q);
    return out;
}
}
