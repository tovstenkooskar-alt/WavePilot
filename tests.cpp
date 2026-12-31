#include "observation.hpp"
#include "pilot.hpp"
#include "field.hpp"
#include "stability.hpp"
#include "geometry.hpp"
#include <fstream>
#include <QImage>
namespace wp {
int selfTest(const std::filesystem::path& data){
    {
        Plan bend;bend.road=Mat::zeros(180,320,CV_8U);
        bend.road(Rect(40,98,162,10)).setTo(255);
        if(bend.bendCoverage({100,82})!=0)return 1401;
        bend.road(Rect(116,40,10,65)).setTo(255);
        if(!bend.bendCoverage({100,82}))return 1402;
        fprintf(stderr,"RC14: bend and straight lane OK\n");
    }
    if(auto dir=qEnvironmentVariable("WP_RC14_PANELS");!dir.isEmpty()){
        int panels=0,matched=0,unreadable=0;
        for(auto [name,price]:std::initializer_list<std::pair<const char*,int>>{
            {"1-2",3000},{"1-4",3000},{"1-6",3000},{"2-0",3000},{"2-3",3000},
            {"3-1",3000},{"3-11",3000},{"3-4",3000},{"3-5",3000},{"3-6",20000},
            {"3-8",20000},{"3-9",20000},{"4-0",3000},{"4-11",3000},{"4-2",20000},
            {"4-9",3000},{"5-0",3000},{"5-2",3000},{"5-4",3000},{"6-0",1750},
            {"6-10",1700},{"6-2",13500},{"6-5",1750},{"6-7",1750},{"6-8",1750}}){
            auto img=QImage(dir+"/window-"+name+".png").convertToFormat(QImage::Format_ARGB32);
            if(img.isNull())return 1403;
            Mat f(img.height(),img.width(),CV_8UC4,img.bits());
            ++panels;
            for(auto size:{cv::Size(800,450),cv::Size(800,599),cv::Size(800,600),cv::Size(960,540),
                cv::Size(1024,768),cv::Size(1280,720),cv::Size(1366,768),cv::Size(1600,900),
                cv::Size(1920,1080),cv::Size(2560,1440),cv::Size(3440,1440)}){
                Mat image;cv::resize(f,image,size);
                auto p=panel(image);
                if(p.open&&p.offer&&!p.maximum&&p.price==price)matched++;
                else if(p.price>0||size==f.size()||size==cv::Size(800,600))return 1404;
                else ++unreadable;
            }
            auto p=panel(f);
            Mat obscured=f.clone();
            obscured(Rect(3*p.buy.x-27,3*p.buy.y+3,54,13)).setTo(cv::Scalar::all(0));
            if(panel(obscured).price>0)return 1405;
        }
        int decks=0;
        for(int i=1;i<=6;++i){
            auto img=QImage(dir+QString("/window-%1-0.png").arg(i)).convertToFormat(QImage::Format_ARGB32);
            if(img.isNull())return 1406;
            Mat f;cv::resize(Mat(img.height(),img.width(),CV_8UC4,img.bits()),f,{800,600});
            auto deck=cards(f);
            bool found=false;
            for(auto c:deck)if(c.cost==(i==6?15000:13000)&&c.portraitY>=145&&c.portraitY<163)found=true;
            if(!found)return 1407;
            ++decks;
        }
        fprintf(stderr,"RC14: %d panels x 11 sizes: %d correct, %d unreadable, 0 wrong; %d decks OK\n",panels,matched,unreadable,decks);
    }
    if(int e=field::School::check())return 470+e;
    if(!data.empty()&&std::filesystem::exists(data/"panel40.raw")){
        auto m=raw(data/"panel40.raw");auto s=readStats(m,panel(m));
        if(s.current!=Stats{65,15,1}||s.next!=Stats{97.5,18,1})return 478;
    }
    Stats s{100,20,1};
    if(!buildInstead(2000,4000,2,s,{s,{260,20,1}})||buildInstead(2000,4000,1,s,{s,{260,20,1}})||
       buildInstead(2000,4000,2,s,{s,{200,20,.5}})||!buildInstead(1200,4000,-1,{},{}))return 476;
    if(gridFor(3,2560,1400,16,39).columns!=3||gridFor(4,2560,1400,16,39).columns!=3||
       gridFor(4,3840,2100,16,39).columns!=4||gridFor(7,2560,1400,16,39).columns||
       gridFor(6,2560,1400,16,39).height!=600)return 221;
    Window home=contentArea({1,38052,8,0,800,630},0,31);
    Window game=contentArea({1,38052,8,31,800,600},0,31);
    if(home.y!=31||home.h!=599||game.h!=600||!sameArea(home,game)||
       sameArea(home,{1,38053,8,31,800,600})||sameArea(home,{1,38052,8,35,800,599})||
       contentArea({2,1,824,639,800,631},639,31).y!=670)return 222;
    int sessions=testSessions(data);
    if(sessions)return 10+sessions;
    Mat blank(180,320,CV_8UC4,cv::Scalar(88,95,115,255));
    Mat field=blank.clone();
    auto paint=[&](Rect r,cv::Scalar c){field(r).setTo(c);};
    cv::Scalar road(37,76,34,255),wall(110,145,163,255),red(43,38,245,255),blue(223,149,20,255);
    paint({52,87,218,10},road);
    for(int x:{69,245}){
        paint({x-5,53,11,45},road);paint({x-5,94,11,25},road);
        paint({x-16,40,33,18},wall);paint({x-9,40,19,18},{13,11,10,255});
        for(int k:{-14,12})paint({x+k,47,4,4},red);
        paint({x-16,116,33,18},wall);paint({x-9,116,19,18},{13,11,10,255});
        for(int k:{-14,12})paint({x+k,123,4,4},blue);
    }
    auto p=analyze(field);auto sites=p.sites({},{},true);
    if(p.exits()!=2||p.entries()!=2||p.paths.size()<4||sites.empty())return 21;
    auto q=sites[0];auto spread=p.sites({q},{},true);
    if(spread.empty()||std::abs(q.x-spread.front().x)<80)return 22;
    for(P pos:sites)if(p.road.at<uchar>(pos)||p.blocked.at<uchar>(pos))return 23;
    auto partial=p;
    std::erase_if(partial.gates,[&](const Gate& g){return g.exit&&dist(q,g.center)<77;});
    if(!p.sameExitLane(partial)||p.openingSite(q,partial)||!p.openingSite(spread.front(),partial))return 495;
    auto jitter=p;
    for(auto& gate:jitter.gates)if(gate.exit&&dist(q,gate.center)<77)gate.center.x+=8;
    if(!compatibleTarget(p,p,q)||!compatibleTarget(p,jitter,q)||compatibleTarget(p,partial,q))return 497;
    auto contrary=p;
    for(auto& gate:contrary.gates)if(gate.exit&&dist(q,gate.center)<77)gate.exit=false;
    if(compatibleTarget(p,contrary,q))return 498;
    auto match=p;match.road=Mat::zeros(p.road.size(),p.road.type());
    if(compatibleTarget(p,match,q))return 499;
    if(analyze(blank).usable(false)||vote(blank)||outcome(blank).yes.x||panel(blank).offer||menu(blank,1,1).x)return 24;
    auto ghost=field.clone();
    ghost(Rect(q.x-2,q.y-7,5,8)).setTo(cv::Scalar(6,250,6,255));
    if(!preview(field,ghost,q)||preview(ghost,ghost,q))return 25;
    ghost(Rect(q.x-2,q.y-7,5,8)).setTo(red);
    if(preview(field,ghost,q))return 26;
    if(data.empty())return 0;
    for(auto file:{"fight456-2.raw","fight456-807.raw","fight456-1611.raw"}){
        if(!std::filesystem::exists(data/file))continue;
        std::ifstream in(data/file,std::ios::binary);
        Mat battle(599,800,CV_8UC4);
        if(!in.read((char*)battle.data,battle.total()*4))return 222;
        if(balance(battle)!=500)return 223;
        auto hand=cards(battle);
        if(hand.size()!=1||hand[0].cost!=300||std::abs(hand[0].x-114)>1)return 224;
        if(!board(battle)||speed(battle)!=1)return 225;
    }
    auto frame=[&](string name){
        auto f=raw(data/(name+".raw"));if(f.empty())throw Lost("Не найден кадр "+name);
        return f;
    };
    if(std::filesystem::exists(data/"ring418.raw")){
        auto ref=frame("ring418");
        auto ring=analyze(ref,nullptr,true);
        if(!ring.ring||ring.exits()!=1||ring.entries()!=4||!ring.usable(true)||
           analyze(ref).ring||dist(ring.junction,{158,51})>6)return 118;
        auto partial=ref.clone();
        for(int y=800;y<1130;y++)for(int x=600;x<1910;x++){
            auto& c=partial.at<B>(y,x);
            if(c[0]>142&&c[1]>=66&&c[0]>c[1]*1.14&&c[2]<65)c=B(58,58,58,255);
        }
        auto limited=analyze(partial,nullptr,true);
        fprintf(stderr,"partial ring %d entries %d\n",int(limited.ring),limited.entries());
        if(!limited.ring||limited.entries()!=2)return 145;
        auto altered=ring;
        altered.gates.erase(altered.gates.begin());
        P cursor(141,47);
        auto overlay=ref.clone();
        overlay(Rect(1096,318,64,62)).setTo(cv::Scalar(2,240,2,255));
        if(!anchoredPreview(ring,altered,ref,overlay,overlay,cursor))return 126;
        Geometry geometry;geometry.lock(ref,ring,2);
        if(!geometry.usable(overlay,altered,5)||!geometry.usable(overlay,altered,34)||geometry.usable(overlay,altered,48))return 190;
        auto initial=ring.sites({},{},true);
        if(initial.empty())return 119;
        P first=initial.front();
        auto next=ring.sites({first},{},true);
        if(next.empty()||ring.flank(first)*ring.flank(next.front())!=-1)return 120;
        Mat shifted=Mat::zeros(ref.size(),ref.type());
        ref(Rect(0,0,ref.cols-64,ref.rows)).copyTo(shifted(Rect(64,0,ref.cols-64,ref.rows)));
        auto moved=analyze(shifted,nullptr,true);
        if(geometry.usable(shifted,moved,5))return 191;
        if(!moved.ring||dist(moved.junction,ring.junction+P(8,0))>3)return 121;
        auto changed=moved.sites({},{},true);
        if(changed.empty()||moved.flank(changed.front())==0)return 122;
        auto hidden=ref.clone();
        hidden(Rect(1136,55,225,76)).setTo(cv::Scalar(10,10,10,255));
        if(analyze(hidden,nullptr,true).ring)return 123;
        if(anchoredPreview(ring,altered,ref,hidden,hidden,cursor)||
           anchoredPreview(ring,moved,ref,shifted,shifted,cursor))return 127;
        altered.gates.push_back({ring.gates.front().center,ring.junction,false,80});
        if(anchoredPreview(ring,altered,ref,overlay,overlay,cursor))return 128;
        if(geometry.usable(overlay,altered,5))return 192;
        fprintf(stderr,"Endless: %d,%d and %d,%d, shifted junction %d,%d\n",
            first.x,first.y,next.front().x,next.front().y,moved.junction.x,moved.junction.y);
    }
    if(std::filesystem::exists(data/"edge416.raw")){
        auto edge=analyze(frame("edge416"));
        auto first=edge.sites({},{},true);
        if(edge.exits()!=1||first.empty()||edge.defenseTier(first.front(),{})!=2)return 112;
        if(!edge.blocked.at<uchar>(65,39)||!edge.blocked.at<uchar>(56,24))return 113;
        auto clear=analyze(frame("517fecde"));
        auto options=clear.sites({},{},true);
        if(options.empty()||clear.score<=edge.score)return 114;
        auto second=clear.sites({options.front()},{},true);
        if(second.empty()||clear.defenseTier(second.front(),{options.front()})!=1)return 115;
        fprintf(stderr,"edge score %d, open view %d: %d,%d then %d,%d\n",edge.score,clear.score,options.front().x,options.front().y,second.front().x,second.front().y);
    }
    if(std::filesystem::exists(data/"c96a.raw")&&std::filesystem::exists(data/"exit417.raw")){
        auto bad=analyze(frame("c96a"),nullptr,true),good=analyze(frame("exit417"));
        if(bad.exits()||bad.entries()<1||bad.usable(false)||bad.usable(true)||
           !bad.sites({},{},false,true).empty())return 116;
        if(good.exits()!=1||good.gates.front().center.x>65||!good.usable(true)||
           good.sites({},{},true).empty()||good.matches(bad,false))return 117;
        fprintf(stderr,"entrances only: %d exits; exit view: %d exit, %zu sites\n",
            bad.exits(),good.exits(),good.sites({},{},true).size());
    }
    for(auto name:{"entrances273","4b576d42","0f0d","roof"}){
        if(analyze(frame(name)).usable(true))return 31;
    }
    for(auto name:{"517fecde","winter","friend","outside","gate268"}){
        auto a=analyze(frame(name));
        if(!a.usable(true)||a.sites({},{},true).empty()||a.exits()!=1)return 32;
    }
    if(voting(frame("roof"))||voting(frame("fullring"))||voting(frame("winter"))||voting(frame("entrances273")))return 57;
    for(auto name:{"6559","exit"}){
        auto v=frame(name);
        for(auto sz:{P(288,157),P(250,177),P(299,133)}){
            Mat canvas(180,320,CV_8UC4,cv::Scalar(88,95,115,255));
            scaled(v,sz.x,sz.y).copyTo(canvas(Rect((320-sz.x)/2,(180-sz.y)/2,sz.x,sz.y)));
            int dx=vote(canvas);
            if(!dx||std::abs(dx-vote(v)*sz.x/320)>7)return 60;
            canvas(Rect(160,0,160,180)).setTo(cv::Scalar::all(94));
            if(vote(canvas))return 61;
        }
    }
    if(!vote(frame("6559"))||!vote(frame("exit"))||vote(frame("winter")))return 33;
    for(auto name:{"placed720","placed1080","placed1440","fullfriend"}){
        auto f=frame(name);auto item=cards(f);
        if(balance(f)!=1179||placed(f)!=Counter{2,2}||item.size()!=3||item[0].cost!=2000||item[1].cost!=1200||item[2].cost!=1000)return 34;
    }
    auto full=frame("fullring");
    if(std::filesystem::exists(data/"c96a.raw")&&healthPercent(frame("c96a"))!=60)return 140;
    if(std::filesystem::exists(data/"edge416.raw")&&healthPercent(frame("edge416"))!=40)return 141;
    for(auto id:{"panel40","panel43","panel4-3"}){
        if(!std::filesystem::exists(data/(string(id)+".raw")))continue;
        auto sample=frame(id);
        auto p=panel(sample);
        fprintf(stderr,"%s level=%d ",id,p.level);
        if(p.level!=1||p.maximum)return 142;
        sample(Rect(1952,968,144,96)).setTo(cv::Scalar::all(0));
        if(panel(sample).maximum)return 143;
        int glyph[3][7]={{17,27,21,21,17,17,17},{14,17,17,31,17,17,17},{17,17,10,4,10,17,17}};
        for(int k=0;k<3;k++)for(int y=0;y<7;y++)for(int x=0;x<5;x++)
            if(glyph[k][y]&(16>>x))sample(Rect(1973+36*k+x*6,995+y*6,6,6)).setTo(cv::Scalar(0,255,0,255));
        if(!panel(sample).maximum)return 144;
    }
    if(std::filesystem::exists(data/"cases450/diag10.raw")){
        for(int i=0;i<12;i++){
            auto sample=frame("cases450/diag"+std::to_string(i));
            auto view=analyze(sample,nullptr,true);
            for(auto& gate:view.gates)if(gate.exit&&dist(gate.center,{66,68})<10)return 193;
        }
        fprintf(stderr,"12 diagnostic frames checked for false unit marker\n");
    }
    if(healthPercent(full)<96||healthPercent(blank)!=-1)return 139;
    auto deck=cards(full);
    if(balance(full)!=2000||deck.size()!=5||deck[0].cost!=13000||deck[4].cost!=12000||speed(full)!=1)return 35;
    for(auto name:{"loss264","loss270-1280"}){
        auto end=outcome(frame(name));if(end.state!=Outcome::loss||end.yes!=P(136,150))return 36;
    }
    {
        Mat small,window(600,800,CV_8UC4,cv::Scalar::all(0));
        cv::resize(frame("loss270-1280"),small,{800,450},0,0,cv::INTER_AREA);
        small.copyTo(window(Rect(0,75,800,450)));
        auto end=outcome(window);
        if(end.state!=Outcome::loss||end.yes.x!=136||std::abs(end.yes.y-135)>1)return 243;
    }
    {
        auto localized=frame("loss270-1280").clone();
        localized(Rect(505,119,270,43)).setTo(cv::Scalar::all(0));
        for(int x=524;x<756;x+=16)localized(Rect(x,130,9,23)).setTo(cv::Scalar(0,0,255,255));
        if(outcome(localized).yes!=P(136,150))return 211;
        localized(Rect(445,250,390,220)).setTo(cv::Scalar::all(0));
        if(outcome(localized).yes.x)return 212;
    }
    auto shifted=frame("loss270-1280").clone();
    shifted(Rect(484,482,314,58)).setTo(cv::Scalar::all(0));
    if(outcome(shifted).yes!=P(136,150))return 58;
    shifted(Rect(505,585,75,30)).setTo(cv::Scalar::all(0));
    if(outcome(shifted).yes.x)return 59;
    for(auto name:{"menu452-1","menu452-807","menu452-1617"}){
        if(!std::filesystem::exists(data/(string(name)+".raw")))continue;
        std::ifstream input(data/(string(name)+".raw"),std::ios::binary);
        Mat tiled(599,800,CV_8UC4);
        if(!input.read((char*)tiled.data,tiled.total()*4))return 206;
        auto choice=menu(tiled,1,1);
        if(choice.x!=149||std::abs(choice.y-76)>1)return 207;
    }
    if(!menu(frame("pick5"),1,4).x||!menu(frame("pick10.8"),1,4).x)return 37;
    return 0;
}
}
