#include "dispatch.hpp"
#include "learning.hpp"
#include "field.hpp"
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
#include "walking.inc"
#include <QImage>
#include "menu_seed.inc"
#include "private_seed.inc"
#include "search_seed.inc"
namespace wp::home {
enum Page {none,connection279,connection2,leave769,feed,card,play,loading,pause,confirmLeave,unverified,closeError,vipTop,vipScroll,vipView,vipJoin,vipMissing,magnify,searchBar,searchImage,searchWait};
struct Target {
    Page page=none;
    P point{};
    bool xVisible=false;
    P arrow{};
    bool same(const Target& b)const{return page==b.page&&dist(point,b.point)<=2;}
};
struct Match {double score=0; P pos{};};
Match find(const Mat& gray,const Glyph& g,Rect area){
    area&=Rect(0,0,gray.cols,gray.rows);
    if(area.width<g.w||area.height<g.h)return {};
    Mat stamp(g.h,g.w,CV_8U);
    for(int i=0;i<g.h*g.w;i++){
        char c=g.pixels[i];stamp.data[i]=(c>='a'?c-'a'+10:c-'0')*17;
    }
    Mat scores;cv::matchTemplate(gray(area),stamp,scores,cv::TM_CCOEFF_NORMED);
    Match m;cv::minMaxLoc(scores,nullptr,&m.score,nullptr,&m.pos);
    m.pos+=area.tl();
    return m;
}
Target scan(const Mat& f,bool menu=false,bool hint=false){
    if(f.empty()||f.cols<640||f.rows<360)return {};
    int w=(f.cols+1)/2,h=(f.rows+1)/2;
    auto grayPanel=[](B p){return low(p)>43&&peak(p)<78&&peak(p)-low(p)<15;};
    bool dialog=grayPanel(f.at<B>(f.rows/2+40,f.cols/2))&&grayPanel(f.at<B>(f.rows/2-50,f.cols/2-160));
    int light=0,dark=0;
    for(int y=8;y<90;y+=14)for(int x=8;x<150;x+=17){
        auto c=f.at<B>(y,x);light+=low(c)>205;dark+=peak(c)<64;
    }
    if(!menu&&!dialog&&light<21&&dark<44)return {};
    Mat mono,m;
    cv::extractChannel(f,mono,1);cv::resize(mono,m,{w,h},0,0,cv::INTER_AREA);
    auto point=[&](P p){return P(cvRound(p.x*320./w),cvRound(p.y*180./h));};
    auto at=[&](const Glyph& g,int x,int y,int pad=4){
        return find(m,g,{x-pad,y-pad,g.w+pad*2,g.h+pad*2}).score;
    };
    bool xVisible=at(cross,12,12,5)>.68||at(tinyCross,15,15,5)>.65;
    if(dialog){
        int x=w/2-200,y=h/2-150;
        if(at(failed,x+159,y+94)>.58){
            double a=at(code279,x+209,y+154,2),b=at(code2,x+204,y+154,2);
            if(std::max(a,b)>.49){
                if(at(retry,x+234,y+188)>.45&&at(cancel,x+140,y+188)>.45)
                    return {a>b?connection279:connection2,point({x+154,y+193}),xVisible};
                if(xVisible)return {closeError,point({20,20}),true};
            }
        }
        if(at(unsuccessful,x+119,y+137)>.53&&at(code769,x+209,y+148)>.49&&at(leave,x+188,y+188)>.45)
            return {leave769,point({x+200,y+193})};
    }
    if(menu){
        auto q=find(m,question,{w/2-131,h/2-55,262,54});
        if(q.score>.54&&at(confirm,w/2-68,q.pos.y+64,8)>.46&&at(keep,w/2+31,q.pos.y+64,8)>.48)
            return {confirmLeave,point({w/2-55,q.pos.y+69})};
        auto l=find(m,menuLeave,{0,h*2/3,w/2,h/3});
        if(l.score>.53&&find(m,resume,{w/2,l.pos.y-5,w/2,26}).score>.51)
            return {pause,point(l.pos+P(28,7))};
    }
    if(light>=21){
        auto logo=find(m,home,{0,0,std::min(w,155),42});
        if(logo.score>.65){
            if(hint)return {feed};
            Rect area(35,34,w-35,h-39);
            auto en=find(m,cardEN,area),ru=find(m,cardRU,area);
            auto hit=en.score>ru.score?en:ru;
            if(hit.score>.59&&hit.pos.y>64){
                // First line alone also matches the unrelated Five Nights TD card.
                const auto& g=en.score>ru.score?cardEN:cardRU;
                Glyph second{g.w,g.h-9,g.pixels+9*g.w};
                if(at(second,hit.pos.x,hit.pos.y+9,1)>.48)
                    return {card,point(hit.pos+P(28,6))};
            }
            return {feed};
        }
        // A Play button on a different game or in the recommendations must never be used.
        Rect top(35,20,w-35,std::min(h-35,260));
        auto en=find(m,titleEN,top),ru=find(m,titleRU,top);
        auto title=en.score>ru.score?en:ru;
        if(title.score>.57){
            auto maker=find(m,creator,{title.pos.x-10,title.pos.y+16,69,42});
            if(maker.score<.48)return {unverified};
            P p=maker.pos+P(60,26);
            if(p.x+48>=w||p.y+10>=h)return {unverified};
            int blue=0,white=0;
            for(int y=-8;y<=8;y++)for(int x=-47;x<=47;x++){
                B c=f.at<B>((p.y+y)*2,(p.x+x)*2);
                blue+=c[0]>165&&c[0]>c[2]+70&&c[0]>c[1]+50;
                white+=std::abs(x)<7&&std::abs(y)<7&&low(c)>192;
            }
            if(blue>1130&&white>=22)return {play,point(p)};
            return {unverified};
        }
    }
    if(xVisible&&dark>=44&&!dialog){
        int black=0;
        for(int y=0;y<18;y++)for(int x=0;x<24;x++)black+=m.at<uchar>(y*h/18,x*w/24)<55;
        if(black>345)return {loading,point({20,20}),true};
    }
    return {};
}
// This overlay counts only after an already-authorised close. Do not
// click Continue/Skip or use this detector to start an account recovery.
bool homeTour(const Mat& f){
    if(f.empty()||f.cols<640||f.rows<360||f.type()!=CV_8UC4)return false;
    auto m=lobby::normalize(f);
    Mat blue;
    cv::inRange(m,cv::Scalar(218,65,34,0),cv::Scalar(255,131,98,255),blue);
    vector<vector<P>> shapes;
    cv::findContours(blue,shapes,cv::RETR_EXTERNAL,cv::CHAIN_APPROX_SIMPLE);
    for(const auto& shape:shapes){
        Rect r;
        for(auto point:shape)r|=Rect(point.x,point.y,1,1);
        if(r.width<36||r.width>103||r.height<10||r.height>29||r.x<126||r.y<107||
           r.br().x+r.width+9>=400||r.br().y>=272||cv::countNonZero(blue(r))<r.area()*.66)continue;
        int offset=r.width+std::max(3,r.width/18);
        int grey=0,label=0,ink=0,panel=0,text=0,shade=0;
        for(int y=r.y;y<r.br().y;y++)for(int x=r.x;x<r.br().x;x++){
            B c=m.at<B>(y,x+offset);
            grey+=low(c)>28&&peak(c)<59&&peak(c)-low(c)<16;
            label+=low(c)>150;
            ink+=low(m.at<B>(y,x))>150;
        }
        // Dark body with bright text, on top of the dimmed light Home feed.
        for(int y=r.y-3*r.height;y<r.y;y++)
        for(int x=r.x;x<r.br().x+offset;x++){
            B c=m.at<B>(y,x);
            panel+=peak(c)<36;
            text+=low(c)>143;
        }
        for(int y=85;y<155;y+=2)for(int x=38;x<123;x+=2){
            B c=m.at<B>(y,x);shade+=low(c)>=108&&peak(c)<=150&&peak(c)-low(c)<12;
        }
        if(grey>r.area()*.65&&label>=4&&ink>=4&&panel>4*r.area()&&text>30&&shade>280)return true;
    }
    return false;
}
namespace vip {
// Use native client pixels for Roblox text. Coordinates are translated into
// the input plane only after both the label and its action have been found.
bool lightPage(const Mat& f){
    if(f.empty()||f.cols<640||f.rows<360)return false;
    int light=0;
    for(int y=15;y<f.rows;y+=41)for(int x=20;x<f.cols;x+=41)
        light+=low(f.at<B>(y,x))>=218;
    return light>f.cols*f.rows/4200;
}
Target locate(const Mat& f,bool trusted){
    if(!lightPage(f))return {};
    Mat gray;cv::extractChannel(f,gray,1);
    int w=f.cols,h=f.rows;
    auto point=[&](P pos){return P(cvRound(pos.x*320./w),cvRound(pos.y*180./h));};
    auto title=find(gray,serversTitle,{w/2-115,0,230,92});
    if(title.score>.85){
        auto heading=find(gray,privateHeading,{0,title.pos.y+22,w,std::min(180,h/3)});
        if(heading.score<.86)return {vipMissing};
        int top=heading.pos.y+privateHeading.h;
        // Never cross into the friends/public list, including while it loads.
        int bottom=std::min(h,top+415);
        int start=std::max(0,heading.pos.x-24);
        Rect labels(start,top,std::min(w-start,460),bottom-top);
        for(auto g:{friendsSection,othersSection}){
            auto next=find(gray,g,labels);
            if(next.score>.79)bottom=std::min(bottom,next.pos.y);
        }
        auto name=find(gray,serverName,{start,top,std::min(420,w-start),bottom-top});
        if(name.score<.966||name.pos.y+35>=bottom)return {vipMissing};
        // Check each section of the name as well as the overall shape.
        for(int left=0;left<140;left+=20){
            Mat piece(serverName.h,20,CV_8U);
            for(int y=0;y<serverName.h;y++)for(int x=0;x<20;x++){
                char c=serverName.pixels[y*serverName.w+left+x];
                piece.at<uchar>(y,x)=17*(c>='a'?c-'a'+10:c-'0');
            }
            Mat diff;cv::absdiff(gray(Rect(name.pos+P(left,0),piece.size())),piece,diff);
            if(cv::mean(diff)[0]>9)return {vipMissing};
        }
        int right=name.pos.x+serverName.w+35;
        auto button=find(gray,joinButton,{right,name.pos.y-3,w-right,42});
        if(button.score<.86)return {vipMissing};
        P mid=button.pos+P(13,8);
        if(mid.x<32||mid.x+32>=w||mid.y+16>=bottom||mid.y<name.pos.y+10||mid.y>name.pos.y+24)
            return {vipMissing};
        // Exclude the grey pencil/Create/disabled buttons. Hover can darken Join.
        int blue=0;
        for(int dy:{-10,0,10})for(int dx:{-23,-18,18,23}){
            B c=f.at<B>(mid+P(dx,dy));
            blue+=c[0]>210&&c[0]>c[2]+26&&c[0]>c[1]+18&&c[1]>127;
        }
        if(blue<10)return {vipMissing};
        return {vipJoin,point(mid)};
    }
    // A verified, pinned experience header survives scrolling. Some clients
    // truncate or localize it. In that case require a recent verified Legacy
    // page in the same window and its fixed blue bar.
    auto game=find(gray,pinnedTitle,{0,0,w,92});
    bool pinned=game.score>.83;
    if(!pinned&&trusted){
        int blue=0;
        for(int y=5;y<82;y+=4)for(int x=40;x<w-40;x+=5){
            auto c=f.at<B>(y,x);
            blue+=c[0]>210&&c[0]>c[1]+90&&c[2]<110;
        }
        pinned=blue>=300;
    }
    if(!pinned)return {};
    int left=pinned&&game.score>.83?std::max(0,game.pos.x-525):0;
    auto row=find(gray,serversRow,{left,78,std::min(w-left,500),h-83});
    if(row.score<.83)return {vipScroll};
    int x=row.pos.x+190;
    auto view=find(gray,viewButton,{x,row.pos.y-4,w-x,26});
    if(view.score<.84||std::abs(view.pos.y-row.pos.y)>3)return {vipScroll};
    return {vipView,point(view.pos+P(23,9)),false,point(view.pos+P(51,9))};
}
Target scanPage(const Mat& f,bool menu,bool trusted){
    auto page=locate(f,trusted);
    if(page.page!=none)return page;
    auto hit=scan(f,menu);
    if(hit.page==play)return {vipTop};
    return hit;
}
}
// Roblox disconnect banner and Error Code prefix, deliberately excluding digits.
int fault(const Mat& f){
    if(f.empty()||f.cols<480||f.rows<270)return 0;
    int x=f.cols/2,y=f.rows/2;
    auto grey=[](B p){return low(p)>39&&peak(p)<85&&peak(p)-low(p)<15;};
    if(!grey(f.at<B>(y,x))||!grey(f.at<B>(y,x+75)))return 0;
    static constexpr Glyph heading={148,20,"33333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333457643333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333676533333347888887654333359fd84333333333333333333333333333333333333333333333333333333333333333333333333333333333333333345884333333333333333333333333cfc73333336cfffffedb8443359ed84333333333333333333333333333333333333333333333333333333333333333333333333333333333333333349ff4433333333333333333333333cfc73333336cfe999bdfe9533457653333333333333333333333333333333333333333333333333333333333333333333333333333333333333333359ff4433333333333333333333333cfc73333336cfd54458cfe84347cb633369abb954333358abba543346abba85333359c757abb853335aa747bba853333458bbb9633333459bbb9539bdffcca63347abba743333369bba5dfc73333336cfd533347efb6359fe8346defffed64347defffec5459defffed64335cfbcdeffe95336decbefffda33347cefffec833358defffec4befffeec744cdefffe953338defffdefc73333336cfd533335cfd7359fe835afd856895447efd977a7459efc779dfe6435cffda78efd8336dffd97adfd6338ced657bfe4449efd86797347bff55445afd9658fe8445efda76aefc73333336cfd533335afe8359fe835bfd84443336bfe64333338cfe44347ffa635cfd7433aee9336dfc6334bfd735bfd64447df748cfe443333336bff43347ff85444cea65afe84333cfc73333336cfd533335afe7359fe8346deec964437dfb53333339eeb33335dfc735cfc63339eea336dfb5333afe837cfeccccdef949eeb333333336bff43359ffdccccefb75dfc73333cfc73333336cfd533345cfd7359fe83336acdefa547efa53333339eea33335cfc735cfc63339eea336dfb5333afe837cfeccccccc749eea333333336bff43359ffccccccc965dfc63333cfc73333336cfd533348efa6359fe83333457aef957dfc64333339dec43346efb635cfc63339eea336dfb5333afe836bfd6333333339dec443333336bff44358ff7433333335cfd74334cfc73333336cfd54569dfd74359fe834775446dfa65affa6546746bfe7556aff8535cfc63339eea336dfb5333afe834aeeb544455336bff864567335aff74446dfc8544554359ffa6458dfc73333336cfebbbdefd743359fe846cdbaabfe8446cfecbbcd647cfdcbcefa5435cfc63339eea336dfb5333afe8336aefcbbbcb4347cfecbbcd4448efdb9647efdbabcb6345dfedbbeefc73333336cffffedc96443359fe8447bdeeec744345acefed954469defec954335cfc63339eea336dfb5333afe833458befedb833346adefec944358dfec8447adefec953336adeed8bec73333334566666554333334566434455665544333345566544334456655433334565433356653345654333566433344556655433334456655433344566543344566654433345566545554333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333"};
    static constexpr Glyph prefix={103,16,"3333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333334443333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333344854456666665333333333333333333333333333333333333333445665543333333333333333333554333333333333333333334695458b8888883333333333333333333333333333333333333345899998743333333333333333337a6333333333333333333345964358a4444443333333333333333333333333333333333333469965456643333333333333333337a6333333333333333333346a44358a3333333367568645756875447887543356757854333599633333433346787643333578878a6333478876434576333357933358a333333338a976546a97655598778973358a86643333698433333333589778975336997779a63449876796447a8333358833358b999984338a844436a944458a44457b5458a6443333379733333333499744479844a964448a6348854447954454333358733358b5555543389733336a73336a833345b7458a43333333798333333335a8533359955b743337a635bbaaaaaa53333333358833358a3333333389633336a73336a833345b7458a33333333599533334435a8533359955b743337a635b743333333333333357933358a4444443389633336a733358a44457b5458a3333333347985444554499744479844a864448a6348a64444444454333346a44358b7777763389633336a73334598778973358a33333333347997778853589777975337997779a63449976675446a8333345a54346888888833675333357633334478875433567333333333345788765333468876433346788657533346887744457633333479543333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333344954333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333354433333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333333"};
    // Native 400px dialog. Diagnostic captures from an 800x600 client
    // are stretched to 960x540. Normalize the central region only.
    for(int width:{400,480}){
        if(f.cols<width)continue;
        int height=width==400?268:240;
        Mat m,gray;
        cv::extractChannel(f(Rect(x-width/2,y-height/2,width,height)),gray,1);
        cv::resize(gray,m,{480,240});
        auto title=find(m,heading,{139,0,202,99});
        if(title.score<.74)continue;
        auto code=find(m,prefix,{105,88,215,112});
        if(code.score<.71||code.pos.y-title.pos.y<55)continue;
        int line=0;
        for(int i=38;i<442;i+=4){
            int v=m.at<uchar>(title.pos.y+31,i);
            line+=v>85&&v<205;
        }
        if(line<70){
            int best=0;
            for(int j=27;j<=36;++j){
                int n=0;
                for(int i=38;i<442;i+=4)n+=m.at<uchar>(title.pos.y+j,i)>82;
                best=std::max(n,best);
            }
            if(best<80)continue;
        }
        return 1;
    }
    if(reconnect277(f).x)return 1;
    auto hit=scan(f);
    if(hit.page==connection2||hit.page==connection279||hit.page==closeError||hit.page==leave769)
        return 10+int(hit.page);
    return 0;
}
namespace search {
P plane(const Mat& f,P p){
    return {cvRound(p.x*320./f.cols),cvRound(p.y*180./f.rows)};
}
// Only the Roblox app's light header. A magnifier in a game or in the
// suggestions list is not a text input.
Target header(const Mat& f){
    if(f.empty()||f.cols<640||f.rows<360)return {};
    int w=f.cols,light=0;
    for(int y:{5,27,48})for(int x=20;x<w;x+=40)
        light+=low(f.at<B>(y,x))>211;
    if(light<w/24)return {};
    Mat gray;cv::extractChannel(f.rowRange(0,66),gray,1);
    // The initial search sheet has Cancel instead of a back arrow.
    static constexpr Glyph cancelLabel={58,23,"ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffd8657bfffffffffffffffffffffffffffffffffffffffe4cfffffffffa3377526ffffffffffffffffffffffffffffffffffffffe2bffffffffc27ffffc3dfffffffffffffffffffffffffffffffffffffe2bffffffff54ffffffffffb745afff7ad746cffffc7469ffff9547cffe2bfffffffe2afffffffff9269729ff4647952dffb259835ff538962cfe2bfffffffc2cfffffffffecfff84ff43dfff39ff46fffdcfa2cfff55fe2bfffffffb2dffffffffffecbb82ff48ffff67fd2cffffff64cccc82fe2bfffffffd2bfffffffffc323332ff48ffff67fb2effffff42222222de2bffffffff37fffffffff46effa2ff48ffff67fc2dffffff67fffffffe2bffffffffa2cffffe8ee2bfff92ff48ffff67fe39ffffef83effffffe2bfffffffff628bca43df45bc832ff48ffff67ff929db54fe35bda48fe2bffffffffff942227effc4227a2ff48ffff67fff93225dffd52226efe2bffffffffffffedfffffffefffffffffffffffffffeffffffffdfffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"};
    auto cancelHit=find(gray,cancelLabel,{w/2,0,w-w/2,66});
    if(cancelHit.score>.84){
        auto icon=find(gray,barLens,{0,0,w/2,66});
        int gap=cancelHit.pos.x-icon.pos.x;
        if(icon.score>.81&&gap>240&&std::abs(icon.pos.y+2-cancelHit.pos.y)<=4){
            int fill=0;
            for(int i=1;i<=10;i++){
                int v=gray.at<uchar>(icon.pos.y,icon.pos.x+i*gap/11);
                fill+=v>=211&&v<=249;
            }
            if(fill>=9)return {searchBar,plane(f,icon.pos+P(88,13))};
        }
    }
    auto back=find(gray,backArrow,{0,0,180,66});
    if(back.score>.80){
        auto lens=find(gray,barLens,{back.pos.x+30,0,w/2-back.pos.x,66});
        if(lens.score>.81&&std::abs(lens.pos.y+3-back.pos.y)<=5&&lens.pos.x+180<w){
            // A wide, light grey field, including the space above any query.
            int bar=0;
            for(int dx=30;dx<=170;dx+=10){
                int v=gray.at<uchar>(lens.pos.y,lens.pos.x+dx);
                bar+=v>=211&&v<=249;
            }
            if(bar>=11)return {searchBar,plane(f,lens.pos+P(88,13))};
        }
    }
    auto logo=find(gray,robloxLogo,{0,0,305,66});
    if(logo.score<.86)return {};
    auto lens=find(gray,glass,{w/2,0,w/2,66});
    if(lens.score>.84&&std::abs(lens.pos.y+1-logo.pos.y)<=4)
        return {magnify,plane(f,lens.pos+P(12,13))};
    return {};
}
Target locate(const Mat& f){
    auto bar=header(f);
    if(bar.page!=searchBar)return bar;
    Mat gray;cv::extractChannel(f,gray,1);
    // Suggestions and other sections do not authorize a click.
    auto tab=find(gray,tabs,{0,48,380,70});
    auto section=find(gray,gamesCaption,{0,80,330,105});
    if(tab.score<.80&&section.score<.83)return bar;
    int start=section.score>=.83?section.pos.y+gamesCaption.h:tab.pos.y+tabs.h;
    auto hit=find(gray,legacyResult,{0,start+85,f.cols,f.rows-start-85});
    if(hit.score<.89)return bar;
    // Verify the distinctive suffix separately, including [ENDLESS].
    constexpr int offset=99;
    auto label=gray(Rect(hit.pos+P(offset,0),cv::Size(legacyResult.w-offset,legacyResult.h)));
    int error=0;
    for(int y=0;y<label.rows;++y)for(int x=0;x<label.cols;++x){
        char c=legacyResult.pixels[y*legacyResult.w+x+offset];
        error+=std::abs(label.at<uchar>(y,x)-17*(c>='a'?c-'a'+10:c-'0'));
    }
    if(error>label.rows*label.cols*16)return bar;
    // Move up from the matched title into its thumbnail. The thumbnail can
    // be a grey skeleton or fully rendered. Never use a card index or Play.
    P image=hit.pos+P(120,-70);
    int blue=0;
    for(int dy=-10;dy<=10;dy+=5)for(int dx=-46;dx<=46;dx+=4){
        auto c=f.at<B>(image+P(dx,dy));
        blue+=c[0]>203&&c[0]>c[1]+85&&c[2]<106;
    }
    if(blue>65)return {searchWait};
    return {searchImage,plane(f,image)};
}
}
Target scanForJob(const Mat& f,bool menu,bool priv,bool trusted){
    auto result=search::locate(f);
    if(result.page!=none)return result;
    return priv?vip::scanPage(f,menu,trusted):scan(f,menu);
}
}
 
namespace wp {
struct LessonRecorder final:Teacher {
    lobby::Demonstrations::Lesson steps;
    lobby::Walker route;
    Mat last;
    string before;
    int mask=0,zone=0,x=0,y=0,wheel=0,good=0;
    double begin=0,sawStart=-1;
    std::filesystem::path file;
    explicit LessonRecorder(const std::filesystem::path& data):file(data/"teacher-endless-v1.txt"){}
    void flush(const string& view,double t){
        int ms=std::clamp(int(1000*(t-begin)+.5),32,240);
        if(!before.empty()&&(mask||std::abs(x)+std::abs(y)>=4||wheel)){
            lobby::Demonstrations::Step s{zone,mask,ms,std::clamp(x,-170,170),std::clamp(y,-85,85),
                std::clamp(wheel,-2,2),before,view};
            if(lobby::Demonstrations::valid(s))steps.push_back(s);
        }
        mask=x=y=wheel=0;begin=t;before.clear();
    }
    std::filesystem::path draft()const{return file.parent_path()/"teacher-draft-v1.txt";}
    void pause(double t)override{
        flush(last.empty()?before:lobby::describe(last),t);
        good=0;last.release();
    }
    bool checkpoint()override{
        if(steps.size()<3)return true;
        lobby::Demonstrations temp;temp.clips.push_back(steps);return temp.write(draft());
    }
    bool save()override{
        lobby::Demonstrations bank;
        if(!bank.append(file,steps))return false;
        QFile::remove(QString::fromStdWString(draft().wstring()));return true;
    }
    int sample(const Mat& f,int keys,int dx,int dy,int scroll,double t)override{
        using namespace lobby;
        if(f.empty())return -1;
        if(steps.size()>=Demonstrations::limit)return -2;
        Mat m=normalize(f);
        if(!hud(m)){
            before.clear();mask=x=y=wheel=0;last.release();route.loading=true;
            if(sawStart>=0&&t-sawStart<=90&&vote(f)>0){
                if(++good>=2){
                    if(steps.size()<3)return -3;
                    return save()?1:-4;
                }
            }else good=0;
            return 0;
        }
        good=0;
        if(popup(f).x){before.clear();mask=x=y=wheel=0;last.release();return 0;}
        if(!last.empty())route.observe(last,m);
        last=m;
        string view=describe(m);
        if(route.zone!=zone){
            flush(view,t);zone=route.zone;
        }
        if(startButton(m).x){
            flush(view,t);
            if(!outdoors(m)&&zone==room)sawStart=t;
            return 0;
        }
        if(sawStart>=0&&t-sawStart>2)sawStart=-1;
        if(zone==unknown)return 0;
        if(keys!=mask||t-begin>=.18||std::abs(x)+std::abs(y)>=120||wheel)flush(view,t);
        if(before.empty()){before=view;begin=t;}
        mask=keys;x+=std::clamp(dx,-2000,2000);y+=std::clamp(dy,-2000,2000);wheel+=scroll;
        return 0;
    }
    int count()const override{return int(steps.size());}
    bool waiting()const override{return sawStart>=0;}
};
vector<int> lessonSizes(const std::filesystem::path& dir){
    lobby::Demonstrations bank;
    vector<int> counts;
    if(!bank.load(dir/"teacher-endless-v1.txt"))throw Lost("Ошибка чтения маршрутов");
    for(auto& c:bank.clips)counts.push_back(int(c.size()));
    return counts;
}
bool editLesson(const std::filesystem::path& dir,int index){
    lobby::Demonstrations bank;
    auto file=dir/"teacher-endless-v1.txt",draft=dir/"teacher-draft-v1.txt";
    if(index==-2)return QFile::remove(QString::fromStdWString(draft.wstring()));
    if(index==-1){
        lobby::Demonstrations temp;
        if(!temp.load(draft)||temp.clips.size()!=1||!bank.append(file,temp.clips.front()))return false;
        QFile::remove(QString::fromStdWString(draft.wstring()));return true;
    }
    if(index<0||!bank.load(file)||index>=int(bank.clips.size()))return false;
    bank.clips.erase(bank.clips.begin()+index);
    return bank.write(file);
}
std::unique_ptr<Teacher> teacher(const std::filesystem::path& data){return std::make_unique<LessonRecorder>(data);}
namespace {
#include "chat.inc"
struct Unit{
    P base;
    int slot=0,level=0,miss=0,price=0;
    double next=0,priceUntil=0;
    bool maximum=false,verifiedPanel=false;
    int offset=0,lastVisit=0,noOffer=0;
    int failedVisits=0,trialCash=-1;
    bool retired()const{return maximum||failedVisits>=10;}
    // A failed blind purchase is not a quote. Retry on income or timeout.
    int failedCash=-1,blindMiss=0;
    double retryAt=0;
    bool waiting(int cash,double t)const{
        return (trialCash>=0&&t<retryAt&&cash<=trialCash)||(failedCash>=0&&t<retryAt&&cash<failedCash+std::max(250,failedCash/2));
    }
    void deferBlind(int cash,double t){
        failedCash=cash;blindMiss=std::min(4,blindMiss+1);
        retryAt=t+std::min(45,4<<blindMiss);
    }
    int deferUnreadable(double t){
        noOffer=std::min(noOffer+1,5);
        int delay=std::min(60,4<<(noOffer-1));
        next=t+delay;return delay;
    }
    void clearBlind(){trialCash=failedCash=-1;blindMiss=0;retryAt=0;}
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
    vector<StrongOpenings::Spot> firstSpots;
    bool milestoneSaved=false;
    bool strongMatch()const{
        return job.opt.infinite&&history.wave>=40&&deployedCount()>=3&&upgrades>=2&&
               history.start>0&&now()-history.start>=300;
    }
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
        if(!win&&cameraFrozen&&strongMatch()){
            reward=std::max(.9,reward);
            report("Камера · сильный матч Endless · волна "+std::to_string(history.wave));
        }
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
    // One bounded rotation per window. Count visits, never captured frames.
    int sweepLeft=0,lastCardX=0;
    bool sweepUpgrade=false;
    std::map<int,int> sweepAttempts;
    // Independent per-window rotation. No price cache or placement strategy
    // participates in picking a tower. Yield a build turn between visits.
    size_t upgradeCursor=0;
    bool yieldToBuild=false;
    int roundTarget(double t)const{
        for(size_t n=0;n<units.size();++n){
            size_t i=(upgradeCursor+n)%units.size();
            const auto& u=units[i];
            if(u.maximum||u.next>t||(!u.slot&&!u.verifiedPanel&&u.miss>=2))continue;
            return int(i);
        }
        return -1;
    }
    void failedVisit(int idx){
        auto& u=units[idx];
        if(job.opt.forceAll){
            u.failedVisits=std::min(10,u.failedVisits+1);
            u.next=now()+std::min(10,2+u.failedVisits);
            return;
        }
        if(u.retired())return;
        ++u.failedVisits;
        u.next=std::max(u.next,now()+std::min(15.,1.5*u.failedVisits));
        if(u.failedVisits>=2&&!sweepLeft){
            sweepLeft=10;sweepUpgrade=false;sweepAttempts.clear();
            report("Обход · чередую расстановку и прокачку до 10 действий");
        }
        if(u.retired())report("Обход · юнит "+std::to_string(idx+1)+" · 10 неудач, пропускаю до конца матча");
    }
    void sweepStep(bool upgrading,int key){
        if(!sweepLeft)return;
        --sweepLeft;sweepUpgrade=!upgrading;
        if(!upgrading){lastCardX=key;++sweepAttempts[key];}
        report("Обход · "+std::to_string(10-sweepLeft)+"/10 · "+
               (upgrading?"проверяю юнита "+std::to_string(key+1):"выбираю карточку x="+std::to_string(key)));
    }
    int sweepCard(const vector<Card>& deck,int cash,double t)const{
        int winner=-1;
        auto rank=[&](int i){
            auto it=slots.find(deck[i].x);
            int made=it==slots.end()?0:it->second.made;
            // Even an unsuccessful placement counts toward this round.
            auto tried=sweepAttempts.find(deck[i].x);
            int attempts=tried==sweepAttempts.end()?0:tried->second;
            return std::tuple(attempts,made>0,deck[i].x<=lastCardX,deck[i].x);
        };
        for(int i=0;i<int(deck.size());++i){
            auto c=deck[i];auto it=slots.find(c.x);
            if(c.cost<=0||c.cost>cash||c.x<=0)continue;
            if(it!=slots.end()&&(it->second.full()||it->second.next>t))continue;
            if(winner<0||rank(i)<rank(winner))winner=i;
        }
        return winner;
    }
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
        upgradeCursor=0;yieldToBuild=false;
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
        if(site.x){
            double hold=std::max(timeout,slot.miss>=2?90.:40.);
            if(job.opt.infinite){
                // Even after the slot cooldown expires, repeated green
                // previews without receipts must not monopolise the same site.
                if(near(site,unpaidSites,6))hold=std::max(hold,300.);
                else unpaidSites.push_back(site);
            }
            reject(site,hold);
        }
    }
    ButtonGuard mapClick;
    P menuTarget{};
    bool shared=false,chain=false;
    int imageIndex=0,unreadable=0;
    double lastImage=-100,lastVetoImage=-100;
    int vetoPair=0,openingVetoes=0;
    void failure(const string& why,const Mat& f,bool transition=false){
        report(why);
        if(!job.opt.diagnostics||memory.file.empty()||now()-lastImage<(transition?1:6))return;
        lastImage=now();
        if(saveFailure(memory.file.parent_path()/"diagnostics",job.opt.slot,imageIndex,why,f))
            imageIndex=(imageIndex+1)%12;
        else logger(job.opt.slot,"Не удалось сохранить кадр ошибки");
    }
    Tutor* tutor=nullptr;
    field::School* fieldModel=nullptr;
    std::optional<field::Observation> attempt;
    std::map<int,Stats> baseStats;
    std::map<std::pair<int,int>,UpgradeStats> upgradesByCard;
    int recommended=0;
    double allowUpgrade=0;
    // Only the Roblox loading card after a deliberate START can time out.
    // Unknown screens, cutscenes and black frames are never grounds for closing.
    double cardSince=0,cardLast=0,startClickAt=0;
    static bool loadingCard(const Mat& m){
        if(m.cols!=400||m.rows!=300)return false;
        int dark=0,white=0,blue=0,grey=0;
        for(int y=65;y<230;y+=2)for(int x=70;x<330;x+=2){
            auto p=m.at<B>(y,x);
            dark+=peak(p)<55;
            if(x>153&&x<247&&y>133&&y<176)white+=low(p)>165;
            if(x>145&&x<255&&y>168&&y<211)blue+=p[0]>145&&p[0]>p[2]+65;
            if(x>174&&x<226&&y<104)grey+=low(p)>68&&peak(p)-low(p)<14;
        }
        return dark>8000&&white>=12&&blue>=3&&grey>180;
    }
    bool stalledCard(const Mat& m,double t){
        if(!route.starts||!loadingCard(m)){cardSince=cardLast=0;return false;}
        if(!cardSince||t-cardLast>14)cardSince=t;
        cardLast=t;return t-cardSince>=75;
    }
    double lostLobby=0,nextLobbyDiagnostic=0;
    bool awaitRestoredBattle=false;
    // A portal-coloured scene can satisfy lobby::hud on two adjacent
    // captures. Keep match state until a later visit confirms the return.
    double lobbyCandidate=0;
    bool confirmLobbyReturn(double t){
        if(!lobbyCandidate||t<lobbyCandidate||t-lobbyCandidate>20){
            lobbyCandidate=t;return false;
        }
        return t-lobbyCandidate>=.85;
    }
    static bool hasBattleHud(const Mat& f){
        return outcome(f).state!=Outcome::unknown||vote(f)||panel(f).open||
            healthPercent(f)>=0||(board(f)&&(balance(f)>=0||waveNumber(f)>0));
    }
    struct OpeningLog {
        int locked=0,cards=0,red=0,missing=0,rejected=0,pressed=0;
        string summary()const{
            return string("Без постановки · ")+(!locked?"выход и дорога не подтверждены":
                !cards?"обзор найден, карточка не нажата":
                !pressed?"карточка нажата, место не подтверждено":"клик по полю без подтверждения")+
                " · обзоров "+std::to_string(locked)+" · карточек "+std::to_string(cards)+
                " · красных "+std::to_string(red)+" · без силуэта "+std::to_string(missing)+
                " · отклонений геометрии "+std::to_string(rejected)+" · кликов по полю "+std::to_string(pressed);
        }
    } openingLog;
    bool finished=false,resultSeen=false,playing=false,voted=false,switched=false;
    int replayTries=0,voteTries=0,speedTries=0,turns=0,accepted=0,upgrades=0,empty=0,zoom=0;
    int panelIndex=-1,missingExit=0;
    bool triedOverview=false;
    int storyPitch=0,storyMoves=0;
    double closeAfter=0,awaitPanelUntil=0;
    int awaitPanel=-1,awaitOffset=0;
    std::optional<Card> pending;
    struct UpgradeTicket {int index;Panel panel;int cash,cost;double time;};
    std::optional<UpgradeTicket> upgradeTicket;
    std::optional<PurchaseProof> receipt;
    double receiptDeadline=0;
    bool comparedEdge=false;
    int badViews=0,visit=0,unseen=0;
    bool buildNext=false,closing=false;
    int closeFailures=0;
    bool recheckFunds=false;
    int fundsRetry=0;
    int scoutSteps=0;
    int exitScans=0;
    double scanReport=0;
    double scoutDue=0;
    bool continueOpeningScan(const Plan& view,double elapsed)const{
        // Once both scouting steps are spent, a blue entrance alone must
        // not force a full rotation through the other windows. The caller
        // has re-read the HUD, and a purchase still requires a new view.
        const bool search=!view.exits()&&!view.roof&&(!view.entries()||scoutSteps>=2)&&
            playing&&!resultSeen&&units.empty()&&owned.empty()&&!deployedCount()&&
            !pending&&!receipt&&!upgradeTicket&&history.wave<3&&job.opt.turn;
        return dispatch::nextScan(crowded,job.opt.infinite,search,urgent(),elapsed);
    }
    bool scout(const Mat& frame,const Plan& a){
        if(!playing||!job.opt.turn||!started||accepted==1||!owned.empty()||!units.empty()||
           deployedCount()||receipt||pending||upgradeTicket||closing||awaitPanel>=0||a.roof||
           a.exits()||!a.entries()||a.road.empty()||cv::countNonZero(a.road)<400||
           scoutSteps>=2||now()<scoutDue||now()-started>(crowded?24:12)||history.wave>=3||
           (history.hp>=0&&history.hp<=65)||urgent())return false;
        if(!board(frame)||healthPercent(frame)<=0||vote(frame)||placed(frame).limit>0||panel(frame).open)return false;
        auto check=read(48);
        if(check.empty()||!board(check)||healthPercent(check)<=0||panel(check).open||
           vote(check)||placed(check).limit>0||outcome(check).state!=Outcome::unknown||urgent())return false;
        auto b=analyze(check,model,job.opt.infinite);
        if(b.exits()){
            // A lamp became visible on the second observation. Do not pan
            // away from it while searching or use a stale pre-walk frame.
            next=now()+.06;report("Поиск выхода · появилась метка, сверяю дорогу");return true;
        }
        if(!b.entries()||b.roof||b.road.empty()||a.conflictsWith(b))return false;
        // Follow the visible lane away from its blue entry. Only move before
        // the first tower, since walking invalidates every screen coordinate.
        Mat common;cv::bitwise_and(a.road,b.road,common);
        if(cv::countNonZero(common)<.72*std::max(cv::countNonZero(a.road),cv::countNonZero(b.road)))return false;
        P goal{};double best=-1;
        for(int y=44;y<=131;y+=3)for(int x=42;x<279;x+=3){
            if(!common.at<uchar>(y,x))continue;
            P q(x,y);double away=200;
            for(auto& gate:b.gates)away=std::min(away,double(dist(gate.center,q)));
            if(away<48)continue;
            double score=away-.55*dist(q,{160,90});
            if(near(q,b.defenseForks,20))score+=32;
            if(score>best){best=score;goal=q;}
        }
        if(!goal.x||urgent())return false;
        int key=goal.x<139?2:goal.x>181?8:0;
        if(goal.y<81)key|=1;
        if(goal.y>103)key|=4;
        if(!key)key=goal.x<160?2:8;
        io.walk(key,scoutSteps?128:166);++scoutSteps;scoutDue=now()+1.4;
        geometry={};plan={};fromMemory=false;lockedRoad.release();cameraView.clear();steps.clear();
        clearSites();lastLock=0;next=now()+.16;
        report("Поиск выхода · короткий шаг от входа "+std::to_string(scoutSteps)+" · перепроверяю дорогу");
        return true;
    }
    // Confirmed prices by card and level are local to this match. They only
    // postpone visits. Spending still requires a current panel and balance.
    struct Quote {int cost;double until;};
    std::map<std::pair<int,int>,Quote> quotes;
    // If another verified purchase consumed funds, count the next income
    // from the post-purchase balance, not from an obsolete high watermark.
    void afterPurchase(int balanceAfter){
        if(balanceAfter<0)return;
        for(auto& u:units)if(u.trialCash>balanceAfter)u.trialCash=balanceAfter;
    }
    int knownPrice(const Unit& u)const{
        if(u.price>0&&u.priceUntil>now())return u.price;
        auto found=quotes.find({u.slot,std::max(1,u.level)});
        return found==quotes.end()||found->second.until<=now()?0:found->second.cost;
    }
    int betterBuild(const vector<Card>& deck,int cash,int price,const Unit& u){
        auto it=upgradesByCard.find({u.slot,std::max(1,u.level)});
        auto change=it==upgradesByCard.end()?UpgradeStats{}:it->second;
        double best=-1;int pick=-1;
        for(int i=0;i<int(deck.size());i++){
            auto c=deck[i];
            if(c.cost<=0||c.cost>cash)continue;
            const auto& s=slots[c.x];
            if(s.full()||s.next>now()||s.miss>=2)continue;
            auto stats=baseStats[c.x];
            int remaining=s.limit<0?-1:s.limit-s.made;
            if(!buildInstead(c.cost,price,remaining,stats,change))continue;
            double score=(stats.valid()?stats.power()/c.cost:0)+1./(1+s.made+s.miss*2);
            if(score>best){best=score;pick=i;}
        }
        return pick;
    }
    int pickCard(const vector<Card>& deck,int cash,double t){
        int winner=-1;double best=-1;
        bool haveStats=false;
        double knownBest=0;
        for(auto c:deck){
            auto& slot=slots[c.x];
            if(c.cost>0&&c.cost<=cash&&!slot.full()&&slot.next<=t&&!slot.miss&&baseStats[c.x].valid()){
                haveStats=true;knownBest=std::max(knownBest,baseStats[c.x].power()/c.cost);
            }
        }
        for(int i=0;i<int(deck.size());++i){
            auto c=deck[i];auto& slot=slots[c.x];
            if(c.cost<=0||c.cost>cash||slot.full()||slot.next>t)continue;
            if(recommended==c.x&&!slot.miss)return i;
            auto stats=baseStats[c.x];
            // Compare observed damage, interval and coverage per dollar.
            // If unknown, prefer another viable placement over spending
            // the entire opening budget on the dearest portrait.
            double merit;
            if(haveStats&&stats.valid())merit=stats.power()/c.cost;
            else if(haveStats)merit=knownBest*(slot.made?.4:.8);
            else{
                int spare=cash-c.cost;bool pair=false;
                for(auto other:deck){
                    const auto& alt=slots[other.x];
                    if(other.cost<=0||other.cost>spare||alt.full()||alt.next>t||alt.miss)continue;
                    if(c.x==other.x&&slot.limit>0&&slot.made+2>slot.limit)continue;
                    pair=true;break;
                }
                merit=(slot.made?1.:2.)*(pair&&deployedCount()<2?1.6:1.)/
                    (1.+double(c.cost)/std::max(cash,1));
            }
            merit/=1.+slot.miss*3.+slot.made*.12;
            if(merit>best){best=merit;winner=i;}
        }
        return winner;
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
    vector<P> failed,owned,unpaidSites;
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
    void clearSites(){rejected.clear();failed.clear();unpaidSites.clear();}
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
    struct RouteScore {int runs=0,passed=0;};
    RouteScore routeScores[lobby::Demonstrations::capacity][9]{};
    // Keep the last movement across camera alignment and the teleport.
    // A changed camera or a stalled detector is not itself a failed transition.
    struct LegEvidence{
        int clip=-1,zone=0;
        double until=0;
        int decision=0;
    } lastWalk;
    int squareDecisions=0;
    // Record a teacher once per verified leg, even after the intermediate
    // checkpoint has consumed lastWalk. Discard old, unrelated attempts.
    struct Contribution {int zone=0;double when=0;};
    std::array<Contribution,lobby::Demonstrations::capacity> contributors{};
    void taught(LegEvidence e){
        lastWalk=e;
        if(e.clip>=0&&e.clip<int(contributors.size()))contributors[e.clip]={e.zone,now()};
    }
    void finishLeg(int zone,bool success){
        const double t=now();
        for(int i=0;i<int(contributors.size());++i){
            auto e=contributors[i];contributors[i]={};
            if(!route.school||!e.zone||e.zone!=zone||t-e.when>55||i>=int(route.school->demos.clips.size()))continue;
            auto& demos=route.school->demos;
            demos.crossed(i,zone,success);
            auto count=demos.crossings[i][zone];
            report("Учитель · участок "+std::to_string(zone)+" · маршрут "+std::to_string(i+1)+
                (success?" · переход по локации подтверждён":" · участок не пройден")+
                " · переходов "+std::to_string(count.passed)+"/"+std::to_string(count.attempts));
        }
    }
    void gradeRoute(bool ok,int zone=-1,bool checkpoint=false){
        auto evidence=lastWalk;lastWalk={};
        if(evidence.clip<0||evidence.clip>=lobby::Demonstrations::capacity||evidence.zone!=(zone<0?route.zone:zone)||
           evidence.zone<0||evidence.zone>=9)return;
        // Credit a contributing teacher step at the next verified landmark
        // or crossing, independent of how many other clients were visited.
        if(evidence.zone==lobby::snow&&evidence.decision>0){
            if(squareDecisions-evidence.decision>24)return;
        }else if(now()>evidence.until)return;
        if(route.school)route.school->demos.grade(evidence.clip,evidence.zone,ok);
        auto& a=routeScores[evidence.clip][evidence.zone];++a.runs;a.passed+=ok;
        report("Учитель · участок "+std::to_string(evidence.zone)+" · маршрут "+std::to_string(evidence.clip+1)+
            (checkpoint?" · ориентир подтверждён":ok?" · переход подтверждён":" · неверный вход или участок не пройден")+
            " · успешных участков "+std::to_string(a.passed)+"/"+std::to_string(a.runs));
    }
    void report(string msg){
        if(status!=msg||now()-announced>8){
            status=msg;announced=now();
            logger(job.opt.slot,msg);
        }
    }
    void reset(){
        lobbyCandidate=0;openingLog={};
        upgradeCursor=0;yieldToBuild=false;
        sweepLeft=lastCardX=0;sweepUpgrade=false;sweepAttempts.clear();
        firstSpots.clear();milestoneSaved=false;openingVetoes=0;
        fundsRetry=scoutSteps=exitScans=0;scoutDue=scanReport=0;resultAt=stalledAt=0;recoveryChecks=0;offscreen.clear();preferUpgrade=false;quotes.clear();baseStats.clear();upgradesByCard.clear();recommended=0;allowUpgrade=0;attempt.reset();closing=false;closeFailures=0;recheckFunds=false;zeroAt=lostHudAt=0;steps.clear();cameraView.clear();finalViewKey.clear();guided=0;learnedPitch=0;cameraFrozen=false;
        postedMenu={};menuUntil=0;playing=resultSeen=voted=switched=chain=false;
        geometry={};fromMemory=false;lostUnits=0;lastReframe=-100;recovery.success(now());mapClick.reset();unreadable=0;awaitPanel=-1;
        replayMiss=0;replayTries=voteTries=speedTries=turns=accepted=upgrades=empty=zoom=0;panelIndex=-1;closeAfter=0;
        lastBuy=lastUpgrade=lastScan=lastVote=lastReplay=started=0;begin=now();
        pending.reset();cancelTries=0;
        plan={};history={};buildNext=false;visit=unseen=0;lockedRoad.release();lastLock=0;recent.reset();receipt.reset();upgradeTicket.reset();badViews=0;comparedEdge=false;triedOverview=false;storyPitch=storyMoves=0;missingExit=0;lastProbe=speedDue=0;clearSites();units.clear();owned.clear();slots.clear();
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
                if(plan.exits())book.finish(plan.signature(),owned,win||held);
                if(plan.exits()&&school&&cameraFrozen)school->known.finish(plan.signature(),owned,win||held);
                if(held&&!win)report("Endless · сохраняю проверенные позиции длинного матча");
                if(win){
                    memory.wins++;
                    if(plan.exits()&&!owned.empty()){memory.pose=plan.signature();memory.spots=owned;memory.steps=turns;}
                }else{
                    memory.losses++;
                    if(plan.exits()&&memory.pose==plan.signature()){memory.pose.clear();memory.spots.clear();memory.steps=0;}
                }
                if(playing&&!deployedCount())report(openingLog.summary());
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
        if(shared)point.x-=std::max(2,cvRound((160-point.x)/4.));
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
        if(route.active||route.joining||ret.active||ret.escUntil>now()||!hint.x||menuUnsupported||finished||(voted&&!resultSeen)||now()<menuUntil)return false;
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
        if(voted&&voteTries>=3&&now()-lastVote>8){
            auto check=read(100);
            if(check.empty()||urgent())return;
            if(lobby::popup(check).x||lobby::hud(lobby::normalize(check))||!vote(check)){
                voted=false;voteTries=0;postedMenu={};next=now()+.15;
                report("Проверяю смену экрана после голосования");return;
            }
            lastVote=now();voted=false;voteTries=0;next=now()+4;
            failure("Выбор остался после трёх попыток · повторная проверка",check);return;
        }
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
        geometry={};fromMemory=false;io.view(x,y,wheel);openingVetoes=0;turns+=x;zoom+=wheel;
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
    Plan viewOf(const Mat& frame){return analyze(frame,model,job.opt.infinite);}
    bool fixedScene(const Mat& f,const Plan& live)const{
        if(geometry.layout.conflictsWith(live)||(!live.exits()&&owned.empty()))return false;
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
                if(guided<(crowded?2:4)&&!repeated&&!a.roof&&!a.exits()&&(job.opt.unlimited||now()-started<=45)){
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
                move(0,crowded?60:48,-4);
                auto tilted=read(100);
                if(!board(tilted)||vote(tilted)||outcome(tilted).state!=Outcome::unknown)return false;
                Plan candidate=viewOf(tilted);
                if(candidate.roof||(hadView&&(!ready(candidate)||candidate.score<a.score))){
                    move(0,crowded?-60:-48,4);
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
                Plan high=viewOf(top);
                if(high.roof||(ready(a)&&(!ready(high)||high.score<a.score))){
                    move(0,-55);accepted=-2;return false;
                }
                a=high;accepted=-2;
                if(school&&!cameraFrozen)cameraView=CameraSchool::encode(top,a);
            }
            if(!turns&&!accepted&&zoom==0&&(!ready(a)||(!shared&&a.score<225&&!knownView(a.signature())))){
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
                // Change the sweep after a missed pass to avoid cycling between the same headings.
                int dx=!a.exits()?((empty/6)%2?73:112):78;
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
                int guard=0,bend=0;
                for(auto q:options)if(p.defenseTier(q,{})>0){
                    ++guard;bend=std::max(bend,p.bendCoverage(q));
                }
                return p.score+bend*9+(knownView(p.signature())?32:0)+std::min(guard,6)*17+std::min(12,int(options.size()))*4
                    -(guard<2?110:0)-(options.size()<5?90:0);
            };
            // A single short comparison on a cramped shared opening. Never
            // rotate away from an established formation or interrupt a vote.
            if(shared&&!crowded&&!comparedEdge&&!a.ring&&edge&&!knownView(a.signature())&&
               !deployedCount()&&!pending&&!receipt&&!urgent()){
                comparedEdge=true;
                int dx=32;
                for(auto& gate:a.gates)if(gate.exit){dx=gate.center.x<160?-32:32;break;}
                auto clean=read();
                if(!board(clean)||vote(clean)||panel(clean).open||placed(clean).limit>0||
                   outcome(clean).state!=Outcome::unknown||urgent())return false;
                move(dx,0);
                auto nextView=read(70);
                if(!board(nextView)||vote(nextView)||panel(nextView).open||placed(nextView).limit>0||
                   outcome(nextView).state!=Outcome::unknown||urgent())return false;
                auto candidate=viewOf(nextView);
                if(ready(candidate)&&viewScore(candidate)>viewScore(a)+6){
                    a=candidate;
                    report("Endless · выбрал соседний ракурс у выхода");
                }else{
                    move(-dx,0);
                    auto restored=read(95);
                    if(!board(restored)||vote(restored)||panel(restored).open||placed(restored).limit>0||
                       outcome(restored).state!=Outcome::unknown)return false;
                    a=viewOf(restored);
                    if(!ready(a))return false;
                }
            }
            if(!shared&&!a.ring&&!knownView(a.signature())&&(edge||a.score<320||a.forks.empty()||a.entries()==0)){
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
                    chosen=viewOf(restored);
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
        if(panel(check).open||placed(check).limit>0)return false;
        Plan verify=viewOf(check);
        if(a.conflictsWith(verify)){
            if(school&&!cameraFrozen&&!steps.empty()&&!school->rejectMove(steps))
                report("Не удалось сохранить ошибку камеры");
            report("Вместо выхода виден вход · отменяю позицию");
            accepted=-2;
            if(job.opt.turn&&owned.empty()&&!urgent())move(54,0);
            return false;
        }
        if(!a.sameExitLane(verify)||!ready(verify)){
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
            if(recheck.ring&&ready(recheck)&&a.sameExitLane(recheck)){verify=recheck;check=confirm;}
        }
        lockedRoad=verify.road.clone();lastLock=now();
        if(school&&!cameraFrozen){
            finalViewKey=CameraSchool::encode(check,verify);cameraView.clear();
        }
        geometry.lock(check,verify,now());fromMemory=false;plan=verify;accepted=1;empty=0;
        if(!deployedCount())++openingLog.locked;
        if(owned.empty()&&started>0)report("Выход и дорога совпали на двух кадрах · "+
            std::to_string(cvRound((now()-started)*1000))+" мс · без выхода "+
            std::to_string(exitScans)+" проверок · шагов "+std::to_string(scoutSteps));
        if(plan.exits()&&knownView(plan.signature()))report("Знакомый ракурс · перепроверяю точки успешных матчей");
        if(!lastBuy)lastBuy=now();
        report(string(plan.ring?"Endless · схема кольца подтверждена · выходов ":"Обзор подтверждён · выходов ")+std::to_string(plan.exits())+" · входов "+std::to_string(plan.entries())+
               " · развилок "+std::to_string(plan.forks.size())+" · "+io.backend());
        (void)frame;
        return true;
    }
    bool panelGone(const Mat& f){
        if(panel(f).open||panel(read(95)).open)return false;
        panelIndex=-1;closeAfter=0;closeFailures=fundsRetry=0;closing=chain=recheckFunds=false;
        return true;
    }
    void close(){
        closing=true;chain=false;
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
            // The price, name and stats may animate while income arrives. Closing only
            // requires the same panel geometry, never a selectable payment button.
            if(!check.open||!board(hover)||vote(hover)||outcome(hover).state!=Outcome::unknown||
               stable.buy!=check.buy||dist(panelPoint(hover,check,{308,53}),xButton)>1)continue;
            if(urgent())return;
            io.press(xButton);
            report(attempt?"Повторный клик по крестику":"Нажал крестик · проверяю закрытие");
            if(shared){
                ++closeFailures;next=now()+.17;closeAfter=now()+.45;return;
            }
            io.wait(125);
            io.aim({231,93});
            for(int ms:{90,165,230}){
                if(panelGone(read(ms))){report("Панель закрыта");return;}
            }
        }
        ++closeFailures;
        closeAfter=now()+(closeFailures<3?.35:1.2);
        report("Закрытие не подтверждено · повторная проверка крестика");
    }
    bool roundStep(const Mat& frame,bool buildTurn){
        if(!job.opt.forceAll||!playing||resultSeen||pending||receipt||upgradeTicket||
           awaitPanel>=0||closing||panelIndex>=0||urgent()||now()-lastProbe<1.6)return false;
        if(buildTurn&&yieldToBuild){yieldToBuild=false;return false;}
        if(!board(frame)||panel(frame).open||vote(frame)||placed(frame).limit>=0||
           outcome(frame).state!=Outcome::unknown)return false;
        if(lostUnits>0)discover(frame);
        int idx=roundTarget(now());
        if(idx<0)return false;
        if(buildTurn&&deployedCount()==1&&now()-lastBuy<5)return false;
        upgradeCursor=(idx+1)%units.size();
        yieldToBuild=true;lastProbe=now();buildNext=true;waitCash=0;
        report("Качать всех · проверяю юнита "+std::to_string(idx+1)+"/"+std::to_string(units.size()));
        upgrade(idx,frame);
        return true;
    }
    // An already open panel need not have an entry in the placement log.
    // Keep its receipt separate. Never invent a position or attribute it to a neighbour.
    Unit unassigned{P{}};
    string targetName(int idx)const{
        return idx<0?"открытая панель":"юнит "+std::to_string(idx+1);
    }
    void pressRoundUpgrade(int idx,const Panel& opened){
        auto& unit=idx<0?unassigned:units[idx];
        const string id="Качать всех · "+targetName(idx)+" · ";
        auto skip=[&](const string& reason,const Mat& shot){
            unit.next=now()+3;
            if(++unit.noOffer==2)failure(id+reason,shot);else report(id+reason);
            close();
        };
        auto same=[&](const Mat& shot,const Panel& p){
            return p.open&&p.buy==opened.buy&&p.dismiss==opened.dismiss&&
                p.top==opened.top&&p.height==opened.height&&!p.name.empty()&&
                cv::countNonZero(p.name)>=12&&unit.identifies(p)&&!changedUnit(opened,p)&&
                board(shot)&&!vote(shot)&&placed(shot).limit<0&&outcome(shot).state==Outcome::unknown;
        };
        io.aim({160,33});
        auto f1=read(85);auto a=panel(f1);
        auto f2=read(100);auto b=panel(f2);
        if(!same(f1,a)||!same(f2,b)||changedUnit(a,b)){
            skip("панель или цель изменилась",f2);return;
        }
        if(a.maximum&&b.maximum){
            unit.maximum=true;unit.noOffer=0;unit.price=0;
            report(id+"MAX подтверждён дважды");close();return;
        }
        if(opened.maximum||a.maximum||b.maximum||
           !upgradeSurface(f1,a)||!upgradeSurface(f2,b)){
            skip("зелёная кнопка не подтверждена",f2);return;
        }
        auto point=panelPoint(f2,b,{253,127});
        if(urgent())return;
        io.aim(point);auto hover=read(85);auto c=panel(hover);
        if(!same(hover,c)||c.maximum||changedUnit(b,c)||panelPoint(hover,c,{253,127})!=point){
            skip("кнопка или цель сменилась при наведении",hover);return;
        }
        // Only evidence for the receipt. Neither OCR value can veto a press.
        int quote=a.price>0&&a.price==b.price?a.price:-1;
        int cash=balance(f2);
        if(urgent())return;
        io.press(point);
        unit.noOffer=0;unit.clearBlind();
        report("Нажал улучшение · "+targetName(idx)+" · Качать всех · "+
            (quote>0?"цена $"+std::to_string(quote):"цена не читается")+" · "+
            (cash>=0?"баланс $"+std::to_string(cash):"баланс не читается"));
        if(crowded){upgradeTicket=UpgradeTicket{idx,b,cash,quote,now()};next=now()+.28;return;}
        io.wait(85);io.aim({231,93});
        verifyUpgrade(idx,b,cash,quote);
    }
    void upgrade(int idx,Mat f){
        if(idx<0||idx>=int(units.size())){close();return;}
        auto& unit=units[idx];auto before=panel(f);
        const int openingCash=before.open?-1:balance(f);
        const double openingTime=now();
        if(!board(f)||vote(f)||outcome(f).state!=Outcome::unknown)return;
        if(unit.maximum||(!job.opt.forceAll&&unit.retired())){if(before.open)close();return;}
        auto deferSelection=[&]{unit.next=std::max(unit.next,now()+1.5);close();};
        auto skipReading=[&](const string& reason){
            int delay=unit.deferUnreadable(now());buildNext=true;
            auto msg=reason+" · юнит "+std::to_string(idx+1)+" · пауза "+std::to_string(delay)+" с";
            if(unit.noOffer==2)failure(msg,f);else report(msg);
            close();
        };
        if(!before.open){
            if(placed(f).limit>0)return;
            unit.lastVisit=++visit;
            static const P probes[]={{0,6},{0,3},{-2,7},{2,7},{0,1},{0,11},{-2,3},{2,3}};
            auto delta=probes[unit.miss%8];
            if(!unit.miss&&unit.offset)delta=P(0,unit.offset);
            int offset=delta.y;
            auto origin=trackBase(f,unit.base);
            P q=origin+P(delta.x,-offset);
            if(q.y<34){unit.next=now()+3;unit.miss++;failedVisit(idx);return;}
            io.aim(q);auto aim=read(64);
            if(!board(aim)||panel(aim).open||vote(aim)||placed(aim).limit>0)return;
            io.press(q);
            sweepStep(true,idx);
            if(shared){
                awaitPanel=idx;awaitOffset=offset;awaitPanelUntil=now()+20;
                if(crowded&&unit.verifiedPanel&&!urgent()&&now()-openingTime<.24){
                    auto quick=read(115);auto shown=panel(quick);
                    if(shown.open&&shown.offer&&!shown.maximum&&shown.price>0&&unit.identifies(shown)&&
                       board(quick)&&!vote(quick)&&placed(quick).limit<0&&
                       outcome(quick).state==Outcome::unknown&&!urgent()){
                        awaitPanel=-1;f=quick;before=shown;
                    }
                }
                if(awaitPanel>=0){
                    next=now()+.32;report("Открываю панель · передаю мышь следующему окну");return;
                }
            }else{f=read(215);before=panel(f);}
            if(!before.open&&!shared){f=read(210);before=panel(f);}
            if(!before.open){
                awaitPanel=idx;awaitOffset=offset;awaitPanelUntil=now()+(shared?12.:1.);
                report("Жду запоздалую панель юнита");next=now()+.15;return;
            }
            unit.offset=offset;

        }
        if(!unit.identifies(before)){
            unit.next=now()+3;unit.miss++;report("Выбран соседний юнит · уточняю точку");deferSelection();return;
        }
        relink(unit,before);
        if(unit.maximum||(!job.opt.forceAll&&unit.retired())){close();return;}
        if(unit.title.empty()&&!before.name.empty()&&cv::countNonZero(before.name)>12)
            unit.title=before.name.clone();
        unit.verifiedPanel=true;
        if(before.level>0)unit.level=before.level;
        if(!unit.slot&&!near(unit.base,owned,8))owned.push_back(unit.base);
        panelIndex=idx;
        if(job.opt.forceAll){pressRoundUpgrade(idx,before);return;}
        if(!before.offer||before.maximum){
            // A pointer over A can make MAX look like a price. Reacquire two
            // frames off the button, and never turn a MAX frame into an offer.
            io.aim({160,33});
            auto clean=read(120);auto first=panel(clean);
            auto checked=read(130);auto second=panel(checked);
            auto valid=[&](const Mat& frame,const Panel& p){
                return p.open&&p.buy==before.buy&&unit.identifies(p)&&board(frame)&&
                    !vote(frame)&&outcome(frame).state==Outcome::unknown&&placed(frame).limit<0;
            };
            if(!valid(clean,first)||!valid(checked,second)||changedUnit(first,second)||
               changedUnit(before,first)){
                unit.next=now()+1;report("Сменилась цель улучшения");deferSelection();return;
            }
            if(first.maximum&&second.maximum&&!first.offer&&!second.offer){
                unit.maximum=true;unit.price=0;unit.priceUntil=0;buildNext=true;
                report("MAX подтверждён дважды · перехожу к следующему юниту");close();return;
            }
            if(before.maximum||first.maximum||second.maximum){
                skipReading("MAX неустойчив · пропускаю покупку");return;
            }
            if(!second.offer&&priceLayout(f,before)&&priceLayout(clean,first)&&priceLayout(checked,second)&&
               first.level==second.level&&before.level==first.level){
                second.offer=true;
                report("Цена нечёткая · кнопка и юнит подтверждены трижды");
            }
            if(!second.offer||different(first,second)){
                skipReading("Не читается кнопка улучшения");return;
            }
            f=checked;before=second;
        }
        // Only a confirmed offer may be tried without a quote. A fresh numeric
        // reading, including an unaffordable one, always takes precedence.
        bool trial=false;
        if(before.buy.x&&before.price<=0){
            io.aim({160,33});
            auto f1=read(80),f2=read(95);
            auto first=panel(f1),second=panel(f2);
            auto safe=[&](const Mat& shot,const Panel& p){
                return p.open&&p.offer&&!p.maximum&&p.buy==before.buy&&p.dismiss==before.dismiss&&
                    unit.identifies(p)&&!changedUnit(before,p)&&board(shot)&&!vote(shot)&&
                    placed(shot).limit<0&&outcome(shot).state==Outcome::unknown;
            };
            if(!safe(f1,first)||!safe(f2,second)||different(first,second)){
                skipReading("Панель неустойчива · пробная покупка отменена");return;
            }
            if(first.price<=0&&second.price<=0){
                if(!compactOffer(f1,first)||!compactOffer(f2,second)){
                    skipReading("Не подтверждена форма кнопки улучшения");return;
                }
                trial=true;
            }else if(second.price<=0){
                skipReading("Цена исчезла при проверке · покупка отложена");return;
            }
            before=second;f=f2;
        }
        bool layout=before.price<0&&!before.buy.x&&priceLayout(f,before);
        int cash=balance(f);
        int repeatedPrice=0;
        // Re-read the actual balance and quote before caching an unaffordable upgrade.
        if(!trial&&(cash<0||before.price<=0||cash<before.price)){
            if(before.buy.x&&before.price<=0)io.aim({160,33});
            auto second=read(160);auto offer=panel(second);
            if(!offer.offer&&before.price<0&&layout&&priceLayout(second,offer)&&unit.identifies(offer))
                offer.offer=true;
            if(!offer.offer||offer.maximum||different(before,offer)){
                report("Изменилась панель · перепроверяю цену");
                unit.next=now()+.5;deferSelection();return;
            }
            int reread=balance(second);
            if(reread>=0)cash=reread;
            if(cash<0&&openingCash>=offer.price&&offer.price>0&&now()-openingTime<1.6)
                cash=openingCash;
            if(offer.price==before.price&&offer.price>0)repeatedPrice=offer.price;
            if(offer.price>0)before.price=offer.price;
        }
        if(before.price>0||!before.buy.x)unit.noOffer=0;
        auto defer=[&](int value,int price){
            recheckFunds=true;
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
        if(cash<0||(before.price>0&&cash<before.price)){
            if(cash>=0&&betterBuild(cards(f),cash,before.price,unit)>=0)buildNext=true;
            defer(cash,before.price);return;
        }
        if(trial&&(cash<=0||unit.waiting(cash,now())||knownPrice(unit)>cash)){
            unit.next=now()+2;close();return;
        }
        io.aim(panelPoint(f,before,{253,127}));
        auto hovered=read(95);auto active=panel(hovered);
        if(!active.open||changedUnit(before,active)||!board(hovered)||vote(hovered)||active.maximum){
            unit.next=now()+1;skipReading("Панель изменилась при наведении");return;
        }
        // When the hovered digits are tinted, recheck the full dollar offer off hover.
        if(!active.offer||different(before,active)){
            io.aim({231,93});
            auto clean=read(110);auto original=panel(clean);
            if(!original.offer&&layout&&before.price<0&&priceLayout(clean,original)&&unit.identifies(original))original.offer=true;
            if(!original.offer||original.maximum||different(before,original)){skipReading("Цена не подтверждена");return;}
            io.aim(panelPoint(f,before,{253,127}));hovered=read(80);active=panel(hovered);
            if(!active.open||active.maximum||changedUnit(original,active)||!board(hovered)||vote(hovered)){deferSelection();return;}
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
        // Both clean frames already passed compactOffer. Hover can cover the price.
        // Never accept a moved panel, a new price, MAX or a different unit.
        if(trial&&(cost>0||active.buy!=before.buy||active.dismiss!=before.dismiss||
                   active.level!=before.level||!active.offer||!unit.identifies(active))){
            skipReading("Кнопка изменилась при наведении");return;
        }
        if(before.buy.x&&!trial&&repeatedPrice<=0){
            unit.next=now()+1;buildNext=true;
            skipReading("Боковая панель · перепроверю цену без наведения");return;
        }
        if(cost<=0&&(!active.offer||!before.offer)){
            unit.next=now()+1;skipReading("Перепроверю кнопку улучшения");return;
        }
        // The last clean quote and balance belong to this selection only.
        int visible=balance(hovered);
        if(visible>=0)cash=visible;
        else if(cost<=0||before.price!=cost)cash=-1;
        if(!unit.identifies(active)){unit.next=now()+2;failure("Название юнита при наведении изменилось",hovered);deferSelection();return;}
        if(cash<0||(cost>0&&cash<cost)){defer(cash,cost);return;}
        if(outcome(hovered).state!=Outcome::unknown||placed(hovered).limit>0)return;
        if(job.opt.field&&unit.slot&&before.offer&&active.offer){
            int level=std::max(1,unit.level);
            auto key=std::make_pair(unit.slot,level);
            auto stats=readStats(f,before);
            if(stats.valid()&&stats==readStats(hovered,active)){
                upgradesByCard[key]=stats;
                if(level==1&&unit.level==1)baseStats[unit.slot]=stats.current;
            }
            if(repeatedPrice>0)quotes[key]={cost,now()+25};
            if(cost>0&&!trial&&!sweepLeft&&now()>=allowUpgrade&&recovery.misses<2&&!plan.road.empty()){
                auto visibleDeck=cards(hovered);
                int candidate=betterBuild(visibleDeck,cash,cost,unit);
                if(candidate>=0&&job.opt.infinite&&deployedCount()>=3&&cost>0&&
                   cash>=cost+visibleDeck[candidate].cost)candidate=-1;
                if(candidate>=0&&!plan.sites(owned,failed,job.opt.infinite,true).empty()){
                    recommended=visibleDeck[candidate].x;
                    unit.next=now()+2;buildNext=true;
                    report("Расстановка · сначала карточка $"+std::to_string(visibleDeck[candidate].cost)+
                           " · улучшение "+(cost>0?"$"+std::to_string(cost):"без подтверждённой цены"));
                    close();return;
                }
            }
        }
        if(cost>0)unit.clearBlind();
        else if(unit.waiting(cash,now())){close();return;}
        auto upgradeButton=panelPoint(hovered,active,{253,127});
        if(upgradeButton!=panelPoint(f,before,{253,127})||active.maximum||before.maximum||unit.retired()){
            deferSelection();return;
        }
        if(urgent())return;
        if(trial&&(cash<=0||unit.waiting(cash,now())||knownPrice(unit)>cash)){unit.next=now()+2;close();return;}
        io.press(upgradeButton);
        if(trial){
            unit.trialCash=cash;unit.retryAt=now()+30;
            report("Пробная прокачка · юнит "+std::to_string(idx+1)+" · кнопку подтвердил дважды");
        }
        if(crowded)upgradeTicket=UpgradeTicket{idx,active,cash,cost,now()};
        report("Нажал улучшение · баланс $"+std::to_string(cash)+(cost>0?" · цена $"+std::to_string(cost):" · цена нечёткая"));
        if(crowded){next=now()+.28;return;}
        io.wait(85);io.aim({231,93});
        verifyUpgrade(idx,active,cash,cost);
    }
    void verifyUpgrade(int idx,const Panel& active,int cash,int cost,Mat first={}){
        auto& unit=idx<0?unassigned:units[idx];
        bool bought=false;Panel updated,previous;
        int remaining=-1;
        const bool trial=active.buy.x&&cost<=0;
        UpgradeProof proof{cash,cost};
        for(int ms:{135,145,185,210,265,300,340}){
            if(crowded&&ms>185)break;
            if(shared&&ms>210&&!proof.debits)break;
            Mat after;
            if(first.empty())after=read(crowded?100:ms);
            else {after=first;first.release();}
            if(!board(after)||vote(after)||outcome(after).state!=Outcome::unknown)return;
            updated=panel(after);
            int value=balance(after);remaining=value;

            // A hover colour or price change alone cannot prove an upgrade.
            bool stable=updated.open&&previous.open&&unit.identifies(updated)&&unit.identifies(previous)&&
                        !different(previous,updated)&&
                        ((active.level>0&&updated.level>active.level&&updated.level==previous.level)||
                         (updated.maximum&&previous.maximum&&!active.maximum)||
                         (changedUnit(active,updated)&&changedUnit(active,previous)&&
                          updated.price>0&&active.price>0&&updated.price!=active.price));
            if(trial||job.opt.forceAll){
                // The same layout and title must remain present. A small cash
                // fluctuation alone cannot confirm a blind purchase.
                bool same=updated.open&&previous.open&&updated.buy==active.buy&&previous.buy==active.buy&&
                    updated.dismiss==active.dismiss&&previous.dismiss==active.dismiss&&
                    !updated.name.empty()&&!previous.name.empty()&&cv::countNonZero(updated.name)>12&&
                    cv::countNonZero(previous.name)>12&&unit.identifies(updated)&&unit.identifies(previous)&&
                    !different(previous,updated);
                bool evolved=same&&changedUnit(active,updated)&&changedUnit(active,previous);
                bool debit=proof.observe(value,false);
                bool statsChanged=false;
                if(job.opt.forceAll&&evolved&&active.stamp.size()==updated.stamp.size()){
                    // Compare the lower stats only. Name, price and hover tint are outside it.
                    auto stats=[](const Panel& p){
                        auto s=p.stamp;
                        return s(viewport(s,.02,.34,.96,.6));
                    };
                    Mat delta;cv::absdiff(stats(active),stats(updated),delta);
                    statsChanged=cv::countNonZero(delta.reshape(1)>80)>60;
                }
                if(same&&(stable||(evolved&&debit)||statsChanged)){bought=true;break;}
            }else if(proof.observe(value,stable)){bought=true;break;}
            previous=updated;
        }
        if(bought){
            if(history.preference>=0&&history.executed<0)history.executed=1;
            afterPurchase(remaining);
            if(trial&&!job.opt.forceAll)report("Пробная прокачка подтверждена · юнит "+std::to_string(idx+1));
            unit.failedVisits=0;unit.noOffer=0;unit.clearBlind();
            if(cost>0&&unit.slot)quotes[{unit.slot,std::max(1,unit.level)}]={cost,now()+90};
            if(updated.maximum&&previous.maximum&&unit.identifies(updated)&&unit.identifies(previous))unit.maximum=true;
            unit.level=updated.level>unit.level?updated.level:unit.level+1;unit.miss=0;unit.price=updated.price==cost?0:updated.price;unit.priceUntil=now()+55;upgrades++;lastUpgrade=now();
            unit.next=now()+.4;
            report("Подтверждено улучшений · "+std::to_string(upgrades)+" · "+targetName(idx));
            if(job.opt.forceAll){
                unit.next=now()+1.6;
                if(updated.open)close();else panelIndex=-1;
                return;
            }
            if(!updated.open){panelIndex=-1;return;}
            if(!unit.retired()&&!sweepLeft&&updated.offer&&now()-lastBuy>6&&unit.level%3!=0&&!shared&&upgradeTarget(std::max(0,cash-cost))<0){
                chain=true;next=unit.next;return;
            }
        }else if(job.opt.forceAll){
            if(idx<0){report("Улучшение не подтверждено · открытая панель");close();return;}
            failedVisit(idx);
            int delay=std::min(10,2+unit.failedVisits);
            auto text="Улучшение не подтверждено · юнит "+std::to_string(idx+1)+
                " · следующий юнит, повтор не раньше "+std::to_string(delay)+" с";
            if(unit.failedVisits==2)failure(text,read());else report(text);
        }else{
            if(cost<=0){
                if(trial){
                    unit.trialCash=cash;unit.retryAt=now()+30;
                    report("Пробная прокачка без подтверждения · сменю юнита до нового дохода или повторной проверки");
                }else unit.deferBlind(cash,now());
                unit.next=now()+1.5;
                report("Цена не прочитана · жду роста баланса или повторной проверки этого юнита");
            }else{
                unit.price=cost;unit.priceUntil=now()+8;
                unit.next=now()+std::min(15,2+unit.miss*3);unit.miss++;
            }
            failedVisit(idx);
            failure("Улучшение не подтверждено · смена юнита",read());
        }
        close();
    }
    int upgradeTarget(int cash){
        // The rotating scheduler owns upgrades in this mode.
        if(job.opt.forceAll)return -1;
        double best=1e9;int target=-1;
        for(int i=0;i<int(units.size());i++){
            auto& u=units[i];
            if(u.retired()||u.waiting(cash,now())||u.next>now()||knownPrice(u)>cash)continue;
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
        if(urgent())return;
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
    void record(Card card,P q,const Mat& after={}){
        if(attempt&&fieldModel&&job.opt.learn&&receipt&&receipt->site==q&&!receipt->marked&&
           attempt->site==q&&attempt->slot==card.x&&!after.empty()&&
           (receipt->stars>=2||(receipt->debits>=2&&std::abs(receipt->cash-balance(after)-card.cost)<=card.cost/10)))
        {
            if(job.opt.infinite&&school&&deployedCount()<3)
                firstSpots.push_back(StrongOpenings::encode(q,attempt->x));
            fieldModel->sample(*attempt,true,after);
        }
        attempt.reset();
        recovery.success(now());
        pending.reset();cancelTries=0;receipt.reset();badViews=openingVetoes=0;
        auto& s=slots[card.x];
        s.made++;s.miss=0;s.next=0;
        if(history.preference>=0&&history.executed<0)history.executed=0;
        if(!after.empty())afterPurchase(balance(after));
        units.push_back({q,card.x});owned.push_back(q);
        if(school&&!cameraFrozen&&!finalViewKey.empty()&&plan.exits()&&!plan.road.empty()){
            cameraFrozen=true;
            report("Камера · выход, дорога и постановка подтверждены · жду итог матча");
        }
        unseen=0;recent.reset();
        if(!fieldModel&&tutor&&job.opt.learn&&!plan.road.empty()&&history.points.size()<128)
            history.points.push_back({Tutor::feature(plan,q),now(),history.hp});
        lastBuy=now();empty=0;preferUpgrade=false;refreshSites(now());
        if(deployedCount()==1&&started>0)report("Первый юнит · "+std::to_string(int((now()-started)*1000))+" мс от начала обзора");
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
            io.aim(key);base=read(crowded?105:160);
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
        io.aim({160,33});base=read(first?65:crowded?100:150);
        if(!validSelection(base))return;
        auto check=viewOf(base);
        if(owned.empty()&&!plan.sameExitLane(check)){
            accepted=-2;deferSelection("перед первой покупкой выход или дорога изменились",base);return;
        }
        bool fixedBefore=fixedScene(base,check);
        Mat currentRoad=check.road,currentBlocked=check.blocked;
        auto surface=scaled(base);
        if(!owned.empty()&&!plan.matches(check,job.opt.infinite)&&fixedBefore)check=geometry.layout;
        if(!plan.matches(check,job.opt.infinite)){
            deferSelection("изменились ориентиры выхода",base);return;
        }
        int selectionCash=balance(base);double selectionTime=now();
        if(sites.size()<6||slot.miss>=2||recovery.widen(now())){
            for(P extra:check.sites(owned,failed,job.opt.infinite,true))
                if(!near(extra,sites,7))sites.push_back(extra);
        }
        std::optional<field::Map> scene;
        if(fieldModel&&check.road.size()==cv::Size(320,180)&&check.blocked.size()==check.road.size()){
            scene.emplace(base,check,owned);
            fieldModel->order(*scene,check,sites,owned,slot.miss,baseStats[card.x].range,job.opt);
        }else if(tutor)tutor->order(base,sites,job.opt.learn?&check:nullptr,job.opt.infinite);
        auto snapshot=[&](P q){
            return field::Observation{scene->frame,scene->input(q),q,card.x,card.cost,
                job.opt.infinite?-1:100*job.opt.world+job.opt.level};
        };
        if(const auto* view=knownView(check.signature())){
            std::stable_partition(sites.begin(),sites.end(),[&](P p){return near(p,view->sites,6);});
        }else if(plan.exits()&&memory.pose==plan.signature()){
            std::stable_partition(sites.begin(),sites.end(),[&](P p){return near(p,memory.spots,6);});
        }
        auto openingReady=[&](const Mat& f,const Plan& current){
            if(!owned.empty())return true;
            if(check.sameExitLane(current)){
                std::erase_if(sites,[&](P q){
                    return !plan.openingSite(q,check)||!check.openingSite(q,current)||
                           current.blocked.at<uchar>(q);
                });
                if(!sites.empty())return true;
            }
            accepted=-2;deferSelection("выход или место скрылось перед выбором",f);
            return false;
        };
        // Avoid toggling off an active preview after a missed Placed reading.
        bool resume=unseen>0&&followsCursor();
        if(resume){
            report("Силуэт уже активен · проверяю принадлежность карточке");
            io.aim({160,33});auto activeFrame=read(120);
            if(!recent||now()-recentAt>6||recent->x!=card.x||recent->cost!=card.cost||!hasCard(activeFrame,card)||
               !board(activeFrame)||panel(activeFrame).open||vote(activeFrame)||outcome(activeFrame).state!=Outcome::unknown){
                report("Активная постановка без привязки · ожидаю снятия выбора");return;
            }
            if(owned.empty()&&!openingReady(activeFrame,viewOf(activeFrame)))return;
            selectionCash=balance(activeFrame);selectionTime=now();
            pending=card;cancelTries=0;
        }else{
            auto fresh=read(crowded?55:90);
            if(!validSelection(fresh)||urgent())return;
            auto currentView=viewOf(fresh);
            if(!openingReady(fresh,currentView))return;
            if(!check.matches(currentView,job.opt.infinite)&&!fixedScene(fresh,currentView)){
                deferSelection("ракурс изменился перед кликом",fresh);return;
            }
            // Native::press aims and validates the focused client immediately
            // before sending a single mouse down/up pair.
            selectionCash=balance(fresh);selectionTime=now();
            io.aim(key);
            io.wait(crowded?65:shared?90:80);
            io.press(key);sweepStep(false,card.x);pending=recent=card;recentAt=now();cancelTries=0;
            if(!deployedCount())++openingLog.cards;
            report("Клик по карточке $"+std::to_string(card.cost)+" · портрет "+std::to_string(key.x)+","+std::to_string(key.y));
        }
        auto chosen=read(crowded?110:shared?130:175);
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
        if(scene&&school&&job.opt.infinite&&job.opt.learn&&owned.size()<3&&slot.miss==0&&
           check.sameExitLane(plan)){
            if(int wave=school->openings.prefer(*scene,sites))
                report("Endless · подсказка по дороге и выходу из боя до волны "+std::to_string(wave));
        }
        // Preserve the exit priority after model ranking, memory and retry rotation.
        std::stable_sort(sites.begin(),sites.end(),[&](P l,P r){
            auto rank=[&](P p){
                int tier=check.defenseTier(p,owned);
                // Within the same coverage tier, break ties in favour of
                // a compact opening. Never displace a higher-priority lane.
                bool compact=job.opt.infinite&&check.exits()==1&&owned.size()<3&&
                             !check.ring&&slot.miss==0;
                return 2*tier+int((!scene||compact)&&!owned.empty()&&near(p,owned,22));
            };
            return rank(l)>rank(r);
        });
        const double probeStart=now();
        int probes=0;
        for(int i=0;i<int(sites.size())&&probes<(shared&&reds&&!deployedCount()?4:recovery.budget(shared,seen));i++){
            if(urgent())return;
            P q=sites[i];
            if(check.blocked.at<uchar>(q)||near(q,failed,7)||near(q,owned,8)||star(base,q))continue;
            if(fixedBefore&&!currentRoad.empty()&&!currentBlocked.empty()){
                if(currentRoad.at<uchar>(q))continue;
                if(currentBlocked.at<uchar>(q)){
                    B c=surface.at<B>(q);
                    if(low(c)<32||peak(c)>=42||peak(c)-low(c)>8)continue;
                }
            }
            if(shared&&probes&&(now()-probeStart>(crowded?.36:.85)||now()-selectionTime>1.45))break;
            ++probes;io.aim(q);auto a=read(crowded?95:120);
            auto safe=[&]{return board(a)&&!panel(a).open&&!vote(a)&&outcome(a).state==Outcome::unknown;};
            if(!safe())return;
            auto hint=inspectSite(base,a,q);
            auto active=placed(a);
            for(int delay:{150,210}){
                if(urgent())return;
                if(hint!=Hint::none||active.full()||(delay==210&&(i!=0||crowded)))break;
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
                ++reds;if(!deployedCount())++openingLog.red;
                if((tutor||scene)&&job.opt.learn&&redGhost(base,a,q)&&balance(a)>=card.cost){
                    auto confirm=read(70);
                    if(board(confirm)&&!panel(confirm).open&&!placed(confirm).full()&&balance(confirm)>=card.cost&&redGhost(base,confirm,q)){
                        if(scene)fieldModel->sample(snapshot(q),false,confirm);
                        else tutor->sample(base,q,false,job.opt);
                    }
                }
                reject(q,12);continue;
            }
            if(hint==Hint::none){
                ++unknown;if(!deployedCount())++openingLog.missing;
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
            auto finalView=viewOf(b);
            bool conflict=check.conflictsWith(finalView)||finalView.conflictsWith(check);
            bool lost=owned.empty()&&!check.openingSite(q,finalView);
            bool covered=false;
            if(lost&&!conflict&&!finalView.roof&&positive(hint)&&positive(second)&&
               now()-selectionTime<4&&previewStill(base,a,b,q)){
                auto earlier=viewOf(a);
                auto validGate=[&](const Plan& p){
                    if(p.roof||p.conflictsWith(check)||check.conflictsWith(p))return false;
                    return check.openingSite(q,p)||compatibleTarget(check,p,q)||
                        anchoredPreview(check,p,base,a,b,q);
                };
                covered=validGate(earlier)&&validGate(finalView);
            }
            if(conflict||finalView.roof||(lost&&!covered)){
                string why=conflict?"вход противоречит выходу":finalView.roof?"камера направлена вверх":
                    finalView.exits()?"смещение или подмена нужного выхода":"выход скрыт, фон или метки не подтверждены";
                report("Позиция отклонена · "+why+" · "+std::to_string(q.x)+","+std::to_string(q.y));
                if(job.opt.diagnostics&&!memory.file.empty()&&now()-lastVetoImage>=5){
                    lastVetoImage=now();
                    auto dir=memory.file.parent_path()/"diagnostics"/"preview";
                    int pair=2*(vetoPair++%6);
                    if(!saveFailure(dir,job.opt.slot,pair,"До выбора · "+why,base)||
                       !saveFailure(dir,job.opt.slot,pair+1,"Силуэт · "+why,b))
                        report("Не удалось сохранить пару кадров постановки");
                }
                reject(q,40);recovery.failed();
                if(owned.empty()){
                    ++badViews;++openingVetoes;
                    if(!deployedCount())++openingLog.rejected;
                    if(openingVetoes<2&&!conflict&&!finalView.roof&&!urgent()&&
                       now()-selectionTime<(crowded?.62:1.))continue;
                    if(openingVetoes>=2&&job.opt.turn)report("Две отмены постановки · проверю другой сектор");
                }
                finishSelection();return;
            }
            if(covered)report("Силуэт · прежний выход подтверждён на двух кадрах по дороге и фону");
            if(!covered&&!check.matches(finalView,job.opt.infinite)){
                bool fixed=positive(hint)&&positive(second)&&now()-selectionTime<5&&
                    fixedBefore&&geometry.usable(a,finalView,now(),q)&&geometry.usable(b,finalView,now(),q);
                bool still=!owned.empty()&&!fixed&&positive(hint)&&positive(second)&&now()-selectionTime<5&&
                    check.exits()&&!finalView.roof&&previewStill(base,a,b,q);
                if(!fixed&&!still&&!anchoredPreview(check,finalView,base,a,b,q)){
                    ++badViews;
                    failure("Не совпала геометрия поля · меняю карточку и позицию",b);
                    failedBuild(card,q,18);finishSelection();return;
                }
                report(still?"Зелёный силуэт · фон подтверждён на двух кадрах":fixed?"Зелёная позиция · дорога и фон совпали":"Выход подтверждён по меткам и дороге");
            }
            if(urgent())return;
            bool marked=star(base,trackBase(base,q));
            attempt.reset();
            if(scene&&job.opt.learn)attempt=snapshot(q);
            receipt=PurchaseProof{card,q,cash,marked};receiptDeadline=now()+2.6;
            io.press(q);
            if(!deployedCount())++openingLog.pressed;
            report(string("Клик по полю · ")+(positive(hint)&&positive(second)?"цвет":"Placed и модель")+
                " · $"+std::to_string(card.cost)+" · "+std::to_string(q.x)+","+std::to_string(q.y));
            for(int ms:{125,140,225,320}){
                if(shared&&urgent())break;
                if(crowded&&ms>140)break;
                if(shared&&ms>140&&((!receipt->debits&&!receipt->stars)||ms>225))break;
                auto f=read(ms);int after=balance(f);
                if(outcome(f).state!=Outcome::unknown)return;
                if(!board(f)){if(shared&&ms==125)continue;return;}
                if(receipt->observe(after,star(f,q),preview(base,f,q))){
                    if(!scene&&tutor&&job.opt.learn&&receipt->debits>=2&&!marked&&
                       (star(f,q)||std::abs(cash-after-card.cost)<=card.cost/10))
                        tutor->sample(base,q,true,job.opt);
                    record(card,q,f);return;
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
        speedDue=now()+2; // The down/up may complete just before a focus interruption.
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
    std::function<bool()> waitingDisconnect=[](){return false;};
    double faultConfirmed=0;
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
    lobby::Walker route;
    bool followSoon=false;
    Mat navBefore;
    double navCapture=-100,explainAt=0;
    int motionIndex=0;
    struct ApproachMemory{int zone=0,key=0,ms=0;string view;double until=0;} approachMemory;
    static int scaleKey(int zone,const Mat& f){
        return 10000+zone*1000+std::min(49,f.cols/160)*20+std::min(19,f.rows/90);
    }
    void movedInLobby(int mask,int ms,const string& desc,const Mat& frame,bool follow){
        followSoon=shared&&follow&&(mask&16)==0&&ms<=225;
        if(mask==1&&route.school&&ms>=32&&ms<=230)
            approachMemory={route.zone,scaleKey(route.zone,frame),ms,desc,now()+8};
        else approachMemory={};
        if(job.opt.diagnostics&&!memory.file.empty()&&now()-navCapture>=12){
            navBefore=frame.clone();navCapture=now();
        }
    }
    void learnApproach(int zone){
        auto h=approachMemory;approachMemory={};
        if(route.school&&h.zone==zone&&h.until>=now()&&h.ms){
            route.school->remember(h.key,h.view,1,h.ms);
            if(!route.school->save()){
                report("Маршрут · подход доступен в памяти, не удалось сохранить файл");
                return;
            }
            report("Маршрут · сохранён подход · участок "+std::to_string(zone)+" · группа размера "+std::to_string(h.key));
        }
    }
    double recentPanel=0; int panelRepeats=0,panelZone=0;
    double popupDue=0,backAway=0,listRetry=0;
    int listAttempts=0;
    int popupTries=0;
    struct Rejoin {
        home::Page last=home::none;
        int attempts=0,scrolls=0,launches=0,detailSteps=0;
        double verifiedUntil=0,queryAfter=0;
        int queries=0;
        int viewClicks=0,viewMoves=0;
        double viewDue=0;
        void clearView(){viewClicks=viewMoves=0;viewDue=0;}
        double due=0,loadingSince=0,escUntil=0,escDue=0,launchDue=0;
        bool active=false;
        void entered(){
            clearView();
            active=false;escUntil=loadingSince=due=0;last=home::none;
            scrolls=attempts=detailSteps=queries=0;verifiedUntil=queryAfter=0;
        }
    } ret;
    void newConnection(){
        // Never attach a purchase, vote or walking reward to another server.
        reset();contributors={};chatClicks=0;chatDue=0;lastWalk={};approachMemory={};navBefore.release();memory.awaiting=false;memory.save();
        startClickAt=cardSince=cardLast=lostLobby=nextLobbyDiagnostic=0;
        backAway=recentPanel=popupDue=0;panelRepeats=panelZone=popupTries=0;
        route.clear();route.joining=true;
        ret.active=true;ret.escUntil=0;
    }
    bool recoverPage(const Mat& f,const home::Target& target){
        using namespace home;
        double t=now();
        auto page=target.page;
        const bool priv=job.opt.privateServer;
        if(priv&&page==play){report("Обычный Play отключён");return true;}
        if(page==magnify||page==searchBar||page==searchImage||page==searchWait||page==feed||page==card||page==loading||page==vipJoin||page==vipMissing){
            if((page==vipJoin||page==vipMissing)&&ret.viewClicks)
                report("Servers · список открылся после View");
            ret.clearView();
            ret.verifiedUntil=0;ret.detailSteps=0;
        }
        if(ret.escUntil&&ret.escUntil<=t)ret.escUntil=0;
        if(page!=loading)ret.loadingSince=0;
        if(page==none)return false;
        if(ret.last!=page){ret.attempts=0;ret.last=page;ret.due=0;}
        if(page==searchWait||(priv&&page==feed)){
            report(page==searchWait?"Поиск · жду безопасную область обложки":"Home · жду лупу поиска Roblox");
            next=t+1;return true;
        }
        if(page==searchBar&&t<ret.queryAfter){
            report("Поиск · жду Five Nights TD Legacy [ENDLESS]");
            next=std::min(ret.queryAfter,t+.65);return true;
        }
        if(page==unverified){
            report("Home · жду Hyper TD и активную кнопку Play");next=t+1;return true;
        }
        if(page==loading){
            if(!ret.loadingSince)ret.loadingSince=t;
            if(t-ret.loadingSince<90){
                report("Загрузка Roblox · жду переход, крестик пока не трогаю");next=t+1;return true;
            }
        }
        if(t<ret.due){next=std::min(ret.due,t+1.);return true;}
        if((page==vipView||page==vipScroll)&&t<ret.viewDue){
            next=std::min(t+.5,ret.viewDue);return true;
        }
        if(page==vipMissing){
            failure("Servers · жду нужный приватный сервер и доступный Join · проверьте доступ аккаунта",f);
            next=t+3;return true;
        }
        if((page==play||page==vipJoin)&&t<ret.launchDue){
            report(string(priv?"Join":"Play")+" · пауза перед повторной попыткой "+std::to_string(int(ret.launchDue-t)+1)+" с");
            next=t+1;return true;
        }
        if(urgent())return true;
        auto fresh=read(85);
        auto check=scanForJob(fresh,ret.escUntil>now(),priv,ret.verifiedUntil>now());
        if(!target.same(check)||urgent())return true;
        if(page==searchBar){
            if(!ret.active)newConnection();
            io.press(check.point);
            auto focused=read(95);
            if(!check.same(search::header(focused))||urgent())return true;
            io.searchLegacy();
            ++ret.queries;
            ret.queryAfter=now()+(ret.queries<3?7.:30.);
            report("Поиск Roblox · ввожу fntd legacy и нажимаю Enter");
            next=now()+.65;return true;
        }
        if(page==searchImage){
            io.aim(check.point);
            auto hover=search::locate(read(100));
            // The card grows slightly on hover. Reject a reordered grid.
            if(!check.same(hover)||urgent())return true;
        }
        if(page==vipView){
            if(!priv||target.point!=check.point||target.arrow!=check.arrow)return true;
            if(!ret.active)newConnection();
            // The first appearance of Servers can be at the clipped bottom of
            // the scrolling pane. Move it away from the edge and reacquire it.
            int y=cvRound(check.point.y*f.rows/180.);
            if(f.rows-y<70&&ret.viewMoves<2){
                io.view(0,0,-2);
                ++ret.viewMoves;
                report("Servers · поднимаю строку View от нижнего края");
                ret.viewDue=next=now()+.8;return true;
            }
            if(ret.viewClicks>=3){
                failure("Servers · после трёх кликов View список не открылся · повтор через 15 с",fresh,true);
                ret.clearView();ret.viewDue=now()+15;next=now()+1;return true;
            }
            bool arrow=ret.viewClicks==1;
            P button=arrow?check.arrow:check.point;
            if(button.x<=0||button.x>=319||button.y<=0||button.y>=179)return true;
            io.aim(button);
            auto hover=vip::locate(read(140),ret.verifiedUntil>now());
            if(urgent())return true;
            if(hover.page!=vipView||hover.point!=check.point||hover.arrow!=check.arrow){
                report("Servers · строка изменилась после наведения, проверяю ещё раз");
                next=now()+.35;return true;
            }
            io.press(button);
            ++ret.viewClicks;
            ret.detailSteps=0;
            ret.viewDue=now()+2.5;
            report(string("Servers · ")+(arrow?"стрелка View":"View")+" · попытка "+
                   std::to_string(ret.viewClicks)+" · жду список серверов");
            // Keep the focus briefly for Roblox to process mouse-up. A click
            // alone does not count as success, only an observed server list.
            auto after=vip::locate(read(135),ret.verifiedUntil>now());
            if(after.page==vipJoin||after.page==vipMissing){
                report("Servers · переход подтверждён");
                ret.clearView();
            }
            next=now()+.35;return true;
        }
        if(page==vipTop||page==vipScroll){
            if(!priv)return true;
            if(!ret.active)newConnection();
            if(page==vipTop)ret.verifiedUntil=now()+45;
            if(ret.detailSteps>=22){
                failure("Не вижу Servers → View · повтор поиска через 20 с",f);
                ret.detailSteps=0;ret.due=now()+20;next=now()+2;return true;
            }
            // Small steps with a reverse pass if a large wheel increment skipped the row.
            int wheel=ret.detailSteps++<14||page==vipTop?-2:2;
            io.view(0,0,wheel);
            report("Приватный сервер · прокручиваю карточку Legacy до Servers");
            ret.due=next=now()+.68;return true;
        }
        if(page==feed){
            // Scroll only in a verified Home feed. No guesses based on card position.
            if(ret.scrolls>=12){
                failure("Home · карточка Legacy не найдена, пауза 30 с",f);
                ret.scrolls=0;ret.due=t+30;next=t+2;return true;
            }
            if(!ret.active)newConnection();
            int wheel=ret.scrolls++%12<6?-2:2;
            io.view(0,0,wheel);
            report("Home · ищу Five Nights TD Legacy в списке");
            ret.due=next=now()+.72;return true;
        }
        P p=target.point;
        string why;
        double wait=1.6;
        switch(page){
          case connection279:case connection2:{
            bool useX=ret.attempts%2&&target.xVisible&&check.xVisible;
            if(useX)p={cvRound(40.*320/f.cols),cvRound(40.*180/f.rows)};
            why=string(page==connection279?"Ошибка 279":"Ошибка 2")+(useX?" · крестик после Cancel":" · Cancel");
            break;
          }
          case closeError:why="Connection Failed · нет Cancel, нажимаю крестик";break;
          case leave769:why="Ошибка 769 · Leave";break;
          case loading:why="Загрузка дольше 90 с · крестик Roblox";break;
          case magnify:
            why="Home · открываю поиск через лупу";wait=2;break;
          case searchImage:
            why="Поиск · открываю обложку Five Nights TD Legacy [ENDLESS]";wait=3;break;
          case card:why="Home · открываю карточку Five Nights TD Legacy";break;
          case play:why="Home · Five Nights TD Legacy от Hyper TD · Play";wait=8;break;
          case vipJoin:
            if(!priv||target.point!=check.point)return true;
            why="Приватный сервер · нужный приватный сервер → Join";wait=12;break;
          case pause:case confirmLeave:
            if(ret.escUntil<=now())return false;
            why=page==pause?"Меню Roblox · Leave":"Подтверждаю выход из зависшего лобби";wait=1;break;
          default:return false;
        }
        if(!p.x||!p.y||urgent())return true;
        if(page!=pause&&page!=confirmLeave&&!ret.active)newConnection();
        if(page==connection279||page==connection2||page==leave769||page==closeError||page==loading){
            if(!ret.attempts)failure(why,f,true);
            wait=std::min(60.,3.*(1<<std::min(5,ret.attempts)));
        }
        if(page==play||page==vipJoin){
            // The six accounts have independent retry budgets, never block the input lane.
            ret.launchDue=t+std::min(120.,(page==vipJoin?12.:8.)*(1<<std::min(ret.launches,4)));
            ++ret.launches;ret.scrolls=0;
        }
        ++ret.attempts;
        ret.due=t+(ret.attempts%4==0?std::max(wait,25.):wait);
        if(page==loading)ret.loadingSince=t;
        if(page==pause||page==confirmLeave)ret.escUntil=t+25;
        io.press(p);
        if(page==magnify){ret.queries=0;ret.queryAfter=0;}
        if(page==searchImage){ret.queries=0;ret.queryAfter=now()+6;}
        report(why+" · проверяю переход");
        next=now()+.55;
        return true;
    }
    // A close request may open Roblox's app tutorial instead of terminating it.
    // Infer scale and offset from the solid Home button. Click only its outlined peer.
    static P closeDialog(const Mat& frame){
        if(frame.cols<400||frame.rows<300)return {};
        int top=frame.rows/2;
        Mat mask,labels,stats,centers;
        cv::inRange(frame.rowRange(top,frame.rows),cv::Scalar(225,225,225,0),cv::Scalar::all(255),mask);
        int n=cv::connectedComponentsWithStats(mask,labels,stats,centers);
        for(int i=1;i<n;i++){
            auto r=stats.ptr<int>(i);
            int w=r[2],h=r[3],cy=top+r[1]+h/2;
            if(w<95||w>frame.cols*.47||w<6*h||w>9*h||r[4]<w*h*.77||
                std::abs(r[0]-frame.cols/2-w*.025)>w*.055)continue;
            double scale=w/240.;
            int cx=frame.cols/2;
            if(cx-265*scale<0||cy-222*scale<0||cy+21*scale>=frame.rows)continue;
            auto at=[&](int x,int y){return frame.at<B>(cy+cvRound(y*scale),cx+cvRound(x*scale));};
            auto body=[](B p){return p[0]>=38&&p[0]<=65&&p[1]>=31&&p[1]<=56&&p[2]>=28&&p[2]<=53&&p[0]>p[2];};
            int dark=0,rim=0,letters=0,icon=0;
            for(int y:{-204,-184,-161,-132,-110,-65,-37,0})
                for(int x:{-255,-203,-64,51,190,255})dark+=body(at(x,y));
            for(int x=-228;x<-23;x+=4)for(int sign:{-1,1}){
                bool lit=false;
                for(int k=13;k<=19;k++)lit|=low(at(x,k*sign))>105;
                rim+=lit;
            }
            for(int x=-180;x<-72;x++)for(int y=-7;y<=7;y++)letters+=low(at(x,y))>120;
            for(int x=-80;x<90;x+=2)for(int y=-80;y<-52;y++)icon+=low(at(x,y))>108;
            if(dark>=32&&rim>=65&&letters>30&&icon>28)
                return {cvRound((cx-126*scale)*320./frame.cols),cvRound(cy*180./frame.rows)};
        }
        return {};
    }
    bool homeClose=false;
    int confirmTries=0;
    double confirmDue=0;
    double faultSince=0,closeSent=0;
    int faultType=0;
    bool managedLobby() const{
        return (job.opt.infinite||job.opt.world)&&job.opt.transit&&job.recover&&job.closeFault;
    }
    bool tryLegRestart(const Mat& small,const Mat& m){
        auto& n=route;
        if(!managedLobby()||!n.expired(now())||n.starts||n.loading||closeSent||
           now()<n.retryClose||urgent()||!lobby::hud(small)||!lobby::hud(m))return false;
        bool wrong=job.opt.infinite&&n.stillWrong(small,m,now());
        if(!wrong&&(lobby::startButton(small).x||lobby::startButton(m).x))return false;
        if(waitingDisconnect()){
            report("RAM · пропускаю вперёд окно с отключением");n.retryClose=now()+1;return false;
        }
        auto last=read(90);
        if(last.empty()||urgent()||lobby::popup(last).x||home::fault(last)||
           healthPercent(last)>=0||balance(last)>=0||panel(last).open||
           outcome(last).state!=Outcome::unknown||vote(last))return false;
        auto fresh=lobby::normalize(last);
        if(!lobby::hud(fresh)||(wrong?!n.stillWrong(m,fresh,now()):bool(lobby::startButton(fresh).x))||
           lobby::floorZone(fresh)!=lobby::floorZone(m)||urgent()||waitingDisconnect())return false;
        // The last pre-close frame may be the first unobstructed view.
        // Re-evaluate the pair without acting on a single newly visible sign.
        if(!wrong&&job.opt.infinite&&n.zone==lobby::snow){
            auto a=lobby::winterSign(m),b=lobby::winterSign(fresh);
            if(a.x<0||b.x<0||std::abs(a.x-b.x)>10||std::abs(a.width-b.width)>7||
               !lobby::outdoors(m)||!lobby::outdoors(fresh))b={};
            auto at=n.local(fresh,lobby::describe(fresh));
            if(at.side)b={};
            auto finalView=lobby::WinterView::see(m,fresh,at,b,n.winter.locked());
            if(!finalView.stable||at.start.x)return false;
            n.stairs.observe(finalView,now());
            if(!n.expired(now()))return false;
        }
        if(job.closeFault(job.window)){
            finishLeg(n.zone,false);
            closeSent=now();next=closeSent+.45;
            failure("RAM · 180 с в лобби · перезапуск застрявшего окна PID "+std::to_string(job.window.pid),last,true);
            return true;
        }
        n.retryClose=now()+7;
        report("RAM · 180 с в лобби · закрытие отложено, проверяю менеджер, очередь и лимит");
        return false;
    }
    // The snow controller is the sole source of motion from arrival until
    // the indoor transition. Never fall through to the generic plaza policy.
    bool driveWinter(const Mat& frame,const string& desc,const lobby::Landmark& at,
                     lobby::WinterView view){
        auto& n=route;auto& state=n.winter;
        if(urgent())return true;
        if(n.loading||n.exitStep||n.starts){next=now()+.22;return true;}
        auto t=now();
        bool wrong=at.cue==lobby::wrongPad||at.cue==lobby::avoid||n.rejectedView(desc);
        if(wrong&&view.gate&&!view.text&&!state.locked()){view.gate=false;view.x=-1;}
        auto pupil=n.pupil;
        pupil.seed=std::max(0,job.opt.slot-1);
        lobby::WinterRoute::Step hint;
        if(!state.locked()&&view.clear&&view.stable&&!view.returning&&!view.blue&&
           !view.crate&&view.x<0&&!wrong&&!view.stairSideKey&&n.school&&
           t>=n.escapeUntil&&!state.attempt){
            auto& memory=n.school->tracks;
            auto safe=[&](int mask){
                return lobby::Tracks::legal(mask)&&!memory.blocked(lobby::snow,mask,desc)&&
                    (!(mask&1)||view.tree<0||std::abs(view.tree-200)>50);
            };
            // Share only the next step from an actual transition. Compare the
            // scenery again before every subsequent action, also for a peer.
            auto match=pupil;
            auto step=n.views.current==desc&&n.canReplay(at)?n.school->demos.squareHint(match,n.views):nullptr;
            if(step&&!step->mask&&(step->dx||step->dy||step->wheel)&&!match.tentative){
                hint={0,0,"камера учителя по текущему виду"};
                hint.dx=step->dx;hint.dy=step->dy;hint.wheel=step->wheel;
                pupil=match;hint.clip=pupil.clip;hint.sequence=true;
            }else if(step&&safe(step->mask)&&!step->dx&&!step->dy&&!step->wheel){
                hint={step->mask,std::min(match.tentative?125:190,step->ms),"серия кадров учителя"};
                pupil=match;hint.clip=pupil.clip;hint.sequence=true;
            }else if(auto e=memory.suggestion(lobby::snow,desc,n.priorView);e&&safe(e->mask)){
                hint={e->mask,std::min(190,e->ms),"проверенный шаг на площади"};
            }else if(n.canReplay(at)){
                if(auto s=n.school->demos.predict(pupil,lobby::snow,desc,true)){
                    if(s->dx||s->dy||s->wheel){
                        hint={0,0,"камера по маршруту"};
                        hint.dx=s->dx;hint.dy=s->dy;hint.wheel=s->wheel;
                    }else if(safe(s->mask)){
                        hint={s->mask,std::min(pupil.tentative?120:190,s->ms),"шаг по маршруту"};
                    }
                    if(hint.reason)hint.clip=pupil.clip;
                }
            }
        }
        if((hint.dx||hint.dy||hint.wheel)&&lobby::delta(desc,state.cameraView)<3)
            hint={};
        if(urgent())return true;
        int previousRank=state.bestRank;
        ++squareDecisions;
        auto move=state.steer(view,desc,t,n.blockedMoves,wrong,hint);
        if(view.clear&&t<n.escapeUntil&&n.exitCount&&!view.atSteps()&&!view.giftSide&&
           (move.mask&4)&&!view.blue&&!view.crate){
            move={state.turn,140,"после EXIT осматриваю площадь без шага назад"};
        }
        if(state.bestRank>previousRank){
            n.checkpoint=t;n.legMoves=0;
            report(state.bestRank==3?"Контрольная точка · лестница Endless":"Контрольная точка · вход Endless удерживается");
            if(lastWalk.zone==lobby::snow)gradeRoute(true,lobby::snow,true);
        }
        if(state.phase==lobby::WinterRoute::recover||view.returning||view.crate||
           (!state.locked()&&(wrong||view.blue))){
            n.segment.clear();n.outstanding={};n.priorView.clear();n.trail.clear();
            n.views={};
            if(state.phase==lobby::WinterRoute::recover)n.blockedMoves=0;
            if(lastWalk.zone==lobby::snow)lastWalk={};
            if(n.pupil.clip>=0)n.pupil.rotate();
        }
        if(!move.mask&&!move.dx&&!move.dy&&!move.wheel){
            report(string("Площадь · ")+move.reason);next=t+.16;return true;
        }
        if(urgent())return true;
        if(move.clip>=0)n.pupil=pupil;
        else {n.pupil.align=true;n.pupil.previous.clear();}
        n.before.clear();n.detourPhase=n.rescue=0;
        string message=string("Площадь · ")+move.reason;
        if(move.clip>=0)message+=" · учитель "+std::to_string(move.clip+1)+" · шаг "+std::to_string(pupil.index+1);
        if(state.locked())message+=" · x="+std::to_string(state.x)+" · ширина "+std::to_string(state.width)+
            " · пропусков "+std::to_string(state.missing);
        if(move.mask){
            state.cameraView.clear();state.remember(move,desc);
            if(move.mask==1&&state.phase==lobby::WinterRoute::climb&&n.school){
                int k=n.school->match(scaleKey(lobby::snow,frame),desc);
                if(k>=0&&n.school->passages[k].mask==1)
                    move.ms=std::clamp(n.school->passages[k].ms,move.ms-30,std::min(320,move.ms+30));
            }
            io.walk(move.mask,move.ms);
            n.issued({move.mask,move.ms},desc);
            if(state.phase==lobby::WinterRoute::recover||state.phase==lobby::WinterRoute::reacquire||view.returning||view.blue||view.crate)
                n.outstanding={};
            movedInLobby(move.mask,move.ms,desc,frame,state.locked()&&!state.missing&&!state.attempt&&!view.blue);
            message+=" · ввод "+std::to_string(move.mask)+" · "+std::to_string(move.ms)+" мс";
        }else{
            io.view(move.dx,move.dy,move.wheel);state.cameraView=desc;
            n.outstanding={};approachMemory={};
        }
        if(move.clip>=0)taught({move.clip,lobby::snow,0,squareDecisions});
        state.lastMask=move.mask;
        ++n.walks;
        report(message);
        next=now()+((move.mask&16)?.62:state.locked()?.105:.14);
        return true;
    }

    bool travel(const Mat& f){
        if(job.recover&&job.closeFault){
            double t=now();
            if(closeSent){
                if(t-closeSent<24&&confirmTries<2&&t>=confirmDue&&job.confirmClose){
                    auto button=closeDialog(f);
                    if(button.x&&!urgent()&&job.confirmClose(job.window)){
                        auto check=read(100);
                        if(!urgent()&&closeDialog(check)==button){
                            io.press(button);++confirmTries;confirmDue=now()+3;
                            report("RAM · нажал Close Roblox · жду завершения процесса");
                            next=now()+.5;return true;
                        }
                    }
                }
                if(!homeClose&&t-closeSent>4&&!urgent()){
                    bool tour=home::homeTour(f);
                    if(tour||home::scan(f).page==home::feed){
                        auto again=read(120);
                        bool match=!again.empty()&&(tour?home::homeTour(again):home::scan(again).page==home::feed);
                        if(match&&!urgent()&&(!tour||(job.confirmClose&&job.confirmClose(job.window)))&&
                           job.closeFault(job.window)){
                            homeClose=true;closeSent=now();next=closeSent+.5;
                            report(tour?"RAM · подтверждена подсказка на главной, закрываю тот же клиент":
                                        "RAM · после выхода открылась главная, закрываю тот же клиент");
                            return true;
                        }
                    }
                }
                if(t-closeSent>27){
                    if(job.abortClose)job.abortClose();
                    failure("RAM · окно не закрылось, повторный запуск отменён",f);
                    finished=true;
                }
                next=t+.45;return true;
            }
            // An unrequested exit dialog belongs to the player. Never translate
            // it into a network failure or walk behind it.
            if(!playing&&!lobby::hud(lobby::normalize(f))&&closeDialog(f).x){
                report("RAM · открыт диалог выхода без команды WavePilot · жду закрытия");
                next=t+1;return true;
            }
            int kind=home::fault(f);
            if(!kind&&job.opt.transit&&reconnect277(f).x)kind=77;
            if(!kind){faultType=0;faultSince=faultConfirmed=0;}
            else{
                if(faultType!=kind){faultType=kind;faultSince=t;faultConfirmed=0;}
                next=t+.45;
                if(t-faultSince<1.6){
                    report("RAM · проверяю окно ошибки Roblox");return true;
                }
                if(urgent())return true;
                auto last=read(95);
                if(last.empty()||(kind==77?!reconnect277(last).x:home::fault(last)!=kind)){
                    faultSince=faultConfirmed=0;faultType=0;return true;
                }
                if(urgent())return true;
                if(!faultConfirmed){
                    string event=reconnect277(last).x?"277":"код не прочитан";
                    if(startClickAt&&now()-startClickAt<120)event+=" через "+std::to_string(int(now()-startClickAt))+" с после START";
                    if(job.connectionTrace)event+=job.connectionTrace(job.window);
                    report("RAM · отключение подтверждено, приоритет перед таймером лобби · "+event);
                }
                faultConfirmed=now();
                if(job.closeFault(job.window)){
                    closeSent=now();faultConfirmed=0;
                    string detail=reconnect277(last).x?"277":"код не прочитан";
                    if(startClickAt&&now()-startClickAt<120)detail+=" через "+std::to_string(int(now()-startClickAt))+" с после START";
                    if(job.connectionTrace)detail+=job.connectionTrace(job.window);
                    failure("RAM · подтверждена ошибка Roblox, закрываю только PID "+std::to_string(job.window.pid)+" · "+detail,last,true);
                }else{
                    report("RAM · отключение ожидает очередь восстановления");
                    next=t+1;
                }
                return true;
            }
        }
        auto& nav=route;
        const auto& opt=job.opt;
        if(!opt.transit||f.empty())return false;
        if(auto point=reconnect277(f);point.x){
            if(now()<nav.retry){next=std::min(nav.retry,now()+1.);return true;}
            auto verify=read(105);
            if(reconnect277(verify)!=point||urgent())return true;
            io.aim(point);
            auto hover=read(65);
            // Hover can darken the white button. Move off and recheck in that case.
            if(reconnect277(hover)!=point){
                io.aim({160,73});
                if(reconnect277(read(85))!=point)return true;
            }
            if(urgent())return true;
            if(!nav.joining){
                nav.clear();
                failure("Roblox · подтверждена ошибка 277",f,true);
            }
            if(opt.rejoin&&(opt.privateServer||nav.attempts>=3)){
                P leave(320-point.x,point.y);
                if(reconnect277(read(45))!=point||urgent())return true;
                newConnection();
                nav.retry=now()+10;
                io.press(leave);
                report(opt.privateServer?"277 · Leave и повторный вход на приватный сервер через Home":"277 повторилась после трёх Reconnect · Leave и вход через Home");
                next=now()+.7;return true;
            }
            nav.joining=true;
            nav.retry=now()+std::min(60.,5.*(1<<std::min(4,nav.attempts++)));
            io.press(point);
            report("Ошибка 277 · Reconnect · попытка "+std::to_string(nav.attempts));
            next=now()+.65;
            return true;
        }
        if(opt.rejoin){
            auto hit=home::scanForJob(f,ret.escUntil>now(),opt.privateServer,ret.verifiedUntil>now());
            if(recoverPage(f,hit))return true;
        }
        auto small=lobby::normalize(f);
        auto modal=[&](const Mat& img){
            return !img.empty()&&lobby::popup(img).x&&!panel(img).open&&healthPercent(img)<0&&
                   outcome(img).state==Outcome::unknown&&!home::fault(img);
        };
        const bool lobbyHud=lobby::hud(small);
        if(playing&&!resultSeen&&!nav.active&&!nav.joining){
            if(!lobbyHud&&!modal(f))lobbyCandidate=0;
            else{
                // No steering, chat or popup input on ambiguous frames. A
                // result/ballot and a live board belong to the battle path.
                if(hasBattleHud(f)){lobbyCandidate=0;return false;}
                if(!confirmLobbyReturn(now())){
                    report("Лобби · перепроверяю возврат, сохраняю состояние боя");
                    next=now()+.9;return true;
                }
            }
        }else lobbyCandidate=0;
        if(!lobbyHud&&!modal(f)){
            if(!nav.active&&!nav.joining){lostLobby=0;return false;}
            // Black teleport and queue screens are not a match or a new walking target.
            bool menuReady=opt.infinite?vote(f)!=0:opt.world&&menu(f,opt.world,opt.level).x;
            bool field=healthPercent(f)>0&&!cards(f).empty()&&
                (balance(f)>=0||(board(f)&&waveNumber(f)>0&&!panel(f).open));
            if(menuReady||field){
                if(nav.active)report("Маршрут завершён · шагов "+std::to_string(nav.walks)+
                    " · "+std::to_string(int(now()-nav.entered))+" с · вижу меню или игровое поле");
                else report("После переподключения найдено игровое поле или меню");
                if(nav.zone==lobby::room&&nav.starts){finishLeg(lobby::room,true);gradeRoute(true);learnApproach(lobby::room);}
                cardSince=cardLast=0; // keep START for the first two minutes of disconnect diagnostics
                nav.arrive(true);ret=Rejoin{};
                return false;
            }
            if(outcome(f).state!=Outcome::unknown)return false;
            double t=now();
            if(opt.infinite&&nav.active)nav.loading=true;
            if(managedLobby()&&stalledCard(small,t)&&t>=nav.retryClose&&!urgent()&&!waitingDisconnect()){
                auto last=read(120);
                if(!last.empty()&&!urgent()&&loadingCard(lobby::normalize(last))&&
                   !lobby::hud(lobby::normalize(last))&&!home::fault(last)&&!closeDialog(last).x&&
                   !panel(last).open&&healthPercent(last)<0&&balance(last)<0&&
                   !vote(last)&&outcome(last).state==Outcome::unknown&&!urgent()&&!waitingDisconnect()){
                    nav.retryClose=t+8;
                    if(job.closeFault(job.window)){
                        closeSent=now();next=closeSent+.45;
                        failure("RAM · загрузка после START зависла на 75 с · перезапуск PID "+std::to_string(job.window.pid),last,true);
                        return true;
                    }
                    report("RAM · загрузка зависла, ожидаю очередь восстановления");
                }
            }
            if(!lostLobby){lostLobby=t;nextLobbyDiagnostic=t+10;}
            if(t>=nextLobbyDiagnostic){
                failure("Переход · "+std::to_string(int(t-lostLobby))+" с без интерфейса лобби или матча · шагов "+
                    std::to_string(nav.walks)+" · проверяю заново",f,true);
                nextLobbyDiagnostic=t+30;
                nav.before.clear();
                nav.waitUntil=0;
            }else report("Жду загрузку Roblox или телепорт");
            next=t+.5;
            return true;
        }
        lostLobby=cardLast=cardSince=0;
        if(!opt.infinite&&!opt.world&&opt.privateServer){
            ret.entered();nav.clear();
            report("Лобби · чтобы продолжить, остановите и выберите карту или Endless");
            next=now()+2;return true;
        }
        // A visible player list dims the gift and hides Christmas Lobby.
        if(!nav.starts&&hideChat(f,true))return true;
        // Never toggle Tab blindly or click outside a verified lobby.
        P list=lobby::scoreboard(f);
        if(!list.x)listAttempts=0;
        if(list.x&&listAttempts<2&&now()>=listRetry&&!lobby::popup(f).x&&!lobby::startButton(small).x){
            auto confirm=read(70);
            if(urgent()||confirm.empty()||lobby::scoreboard(confirm)!=list||
               !lobby::hud(lobby::normalize(confirm))||lobby::popup(confirm).x||reconnect277(confirm).x)return true;
            io.press(list);listAttempts++;listRetry=now()+3;
            report("Лобби · закрываю таблицу игроков, проверю ориентиры");
            next=now()+.45;return true;
        }
        // Modal detection comes before landmarks, START and any steering.
        if(auto close=lobby::popup(f);close.x){
            if(now()<popupDue){next=popupDue;return true;}
            auto verify=read(70);
            if(urgent()||verify.empty()||(!lobby::hud(lobby::normalize(verify))&&!modal(verify))||dist(lobby::popup(verify),close)>1)return true;
            if(++popupTries>3){
                failure("Лобби · панель не закрылась, пауза",verify);
                popupTries=0;next=popupDue=now()+8;return true;
            }
            nav.before.clear();
            io.press(close);
            voted=false;voteTries=0;postedMenu={};nav.loading=false;
            if(opt.infinite&&nav.zone==lobby::plaza){
                nav.invalidate();nav.pupil.rotate();nav.escapeUntil=now()+3;
            }
            report("Лобби · закрываю панель крестиком, проверяю результат");
            panelRepeats=now()<recentPanel&&panelZone==nav.zone?panelRepeats+1:1;panelZone=nav.zone;
            if(opt.infinite&&(nav.zone==lobby::snow||nav.zone==lobby::plaza)&&!nav.lastApproach.empty()){
                gradeRoute(false);
                nav.avoidShop(nav.lastApproach,panelRepeats%2?64:128,now());
                report("Лобби · запомнил подход к нежелательной панели");
            }
            recentPanel=now()+35;
            popupDue=now()+1.4;backAway=now()+12;next=now()+.45;return true;
        }
        if(!opt.infinite&&!opt.world){
            report("Выберите карту для входа из лобби");next=now()+2;return true;
        }
        auto second=read(crowded?42:60);
        if(urgent()||second.empty())return true;
        auto m=lobby::normalize(second);
        if(playing&&!resultSeen&&(!lobby::hud(m)||hasBattleHud(second))){
            lobbyCandidate=0;next=now()+.15;return true;
        }
        if(!lobby::hud(m)||reconnect277(second).x)return true;
        if(lobby::popup(second).x)return true;
        popupTries=0;
        auto desc=lobby::describe(m);
        const auto firstStart=lobby::startButton(small),secondStart=lobby::startButton(m);
        if(firstStart!=secondStart){next=now()+.15;return true;}
        if(opt.infinite&&nav.active&&!nav.starts&&!secondStart.x&&
           lobby::Walker::obstructed(small)&&lobby::Walker::obstructed(m)&&now()>=nav.zoomDue&&!urgent()){
            nav.pupil.align=true;nav.pupil.previous.clear();nav.outstanding={};nav.rescue=0;
            if(nav.zone==lobby::snow){nav.winter.resetSearch();lastWalk={};}
            nav.zoomDue=now()+2.5;
            if(++nav.zoomTries<=2){
                io.view(0,0,-3);report("Endless · закрыт обзор, отдаляю камеру");
            }else{
                nav.zoomTries=0;io.walk(4|8,245);report("Endless · отхожу от стены для восстановления обзора");
            }
            next=now()+.35;return true;
        }
        if(opt.infinite&&nav.feedback(desc)&&nav.stillCount>=2)
            report("Навигация · нет заметного изменения кадра после движения");
        if(opt.infinite&&nav.exitStep){
            if(now()>nav.exitExpiry||nav.loading||
               (lobby::mainFloor(m)&&lobby::mainFloor(small))||
               (lobby::floorZone(m)==lobby::room&&lobby::floorZone(small)==lobby::room))nav.exitStep=0;
            else if(!secondStart.x&&!urgent()){
                auto escape=nav.clearPad(small,m);
                if(!escape.mask)escape=nav.leavePad();
                io.walk(escape.mask,escape.ms);nav.issued(escape,desc);report(string("Лобби · ")+escape.reason);
                next=now()+.24;return true;
            }
        }
        if(backAway>now()&&!secondStart.x&&!urgent()){
            if(opt.infinite&&panelRepeats>=2&&now()<recentPanel){
                backAway=0;nav.before.clear();
                int side=panelRepeats%2==0?8:2;
                nav.shopSide=side;nav.shopZone=nav.zone;nav.shopUntil=now()+10;
                nav.bypassTurn=0;nav.escapeUntil=now()+8;nav.pupil.align=true;
                io.walk(4|side,310);nav.issued({4|side,310},desc);
                report("Лобби · повторная панель, обхожу по диагонали");
                next=now()+.35;return true;
            }
            backAway=0;io.walk(4,185);if(opt.infinite)nav.issued({4,185},desc);report("Лобби · панель закрыта, отхожу назад");
            next=now()+.25;return true;
        }
        backAway=0;
        if(opt.infinite){
            int old=nav.zone;
            nav.observe(small,m);
            if(old!=nav.zone&&old!=lobby::unknown){
                bool forward=(old==lobby::plaza&&nav.zone==lobby::snow)||(old==lobby::snow&&nav.zone==lobby::room);
                if(forward)learnApproach(old);else approachMemory={};
                finishLeg(old,forward);gradeRoute(forward,old);nav.pupil={};
                nav.leaveZone(old,now());
                if(nav.advanceOnce(old,now(),managedLobby())){
                    report(job.recover?"Endless · новый участок, отсчёт 180 с начат заново":"Endless · новый участок, таймер 150 с запущен заново");
                }
            }
            if(nav.zone!=old)report(string("Навигация · подтверждена локация · ")+
                (nav.zone==lobby::room?"зал Endless":nav.zone==lobby::snow?"зимняя площадь":"основное лобби"));
        }
        if(opt.infinite&&!nav.loading&&!secondStart.x&&lobby::delta(desc,lobby::describe(small))<18)
            nav.views.observe(nav.zone,desc);
        auto at=opt.infinite?nav.local(m,desc):lobby::inspectLobby(m,desc,false);
        bool door=false;
        if(opt.infinite&&nav.zone==lobby::plaza&&!nav.loading&&!at.start.x){
            auto initial=nav.local(small,lobby::describe(small));
            if(initial.scene==at.scene&&std::abs(initial.x-at.x)<=18)
                door=nav.lockDoor(at,desc,now());
        }
        lobby::Sign sign;
        if(opt.infinite&&nav.zone==lobby::snow&&!nav.starts&&!at.start.x&&!nav.loading&&
           !nav.exitStep&&lobby::outdoors(m)&&lobby::outdoors(small)){
            sign=lobby::winterSign(m);
            if(sign.x>=0){
                auto previous=lobby::winterSign(small);
                if(previous.x<0||std::abs(previous.x-sign.x)>10||
                   std::abs(previous.width-sign.width)>7)sign={};
                else nav.entranceProgress(sign.width,now());
            }
        }
        lobby::WinterView winterView;
        if(opt.infinite&&nav.zone==lobby::snow&&!nav.loading&&!at.start.x&&!nav.exitStep){
            winterView=lobby::WinterView::see(small,m,at,sign,nav.winter.locked());
            // A side obstruction may hide the stair edge but not the sign.
            // Keep the side-step veto while turning toward a distant sign.
            nav.stairs.observe(winterView,now());
            if(nav.approachingSteps(now())&&now()>=nav.stairs.reportDue&&
               ((managedLobby()&&nav.lobbySince&&now()-nav.lobbySince>=180)||
                (opt.rejoin&&nav.entered&&now()-nav.entered>150))){
                nav.stairs.reportDue=now()+12;
                report(winterView.atSteps()?"Endless · у лестницы, продолжаю подъём без перезапуска":
                       "Endless · сближение с входом, откладываю сброс маршрута");
            }
        }
        if(managedLobby()){
            if(!nav.lobbySince){nav.lobbySince=now();report("RAM · на переход из лобби отведено 180 с");}
            if(tryLegRestart(small,m))return true;
        }
        if(opt.rejoin){
            auto t=now();
            if(ret.escUntil>t){
                report("Проверяю меню выхода · жду Leave");next=t+.6;return true;
            }
            ret.entered();
            if(!nav.active&&!nav.entered)nav.entered=t;
            // Do not quit a live game, a queue or a teleport. Require sustained
            // lobby HUD, an expired route budget and no START in either frame.
            if(nav.entered&&t-nav.entered>150&&t>=ret.escDue&&!(opt.infinite&&nav.approachingSteps(t))&&
               !nav.starts&&!at.start.x&&
               healthPercent(second)<0&&balance(second)<0&&outcome(second).state==Outcome::unknown&&
               !panel(second).open&&!urgent()){
                if(opt.infinite){
                    finishLeg(nav.zone,false);gradeRoute(false);nav.pupil.rotate();nav.pupil.progress=0;
                    nav.newLeg();nav.winter.resetSearch();nav.entered=t;nav.walks=nav.search=0;nav.before.clear();
                    failure("Endless · 150 с без перехода, меняю маршрут без выхода из Roblox",second,true);
                    next=t+.3;return true;
                }
                ret.escDue=t+180;ret.escUntil=t+25;
                failure("Лобби без перехода 150 с · Esc, проверю меню выхода",second,true);
                io.escapeMenu();next=now()+.7;return true;
            }
        }
        if(!nav.active){
            if(at.scene==lobby::unknown&&at.x<0&&!nav.joining){
                report("Лобби · жду знакомый ориентир");next=now()+.6;return true;
            }
            reset();memory.awaiting=false;memory.save();
            nav.active=true;nav.entered=now();nav.joining=false;nav.attempts=0;
            report(opt.infinite?"Лобби · ищу Christmas Lobby":"Лобби · ищу арку Play Here");
        }
        if(now()<nav.waitUntil){next=std::min(nav.waitUntil,now()+1.);return true;}
        if(opt.infinite&&!at.start.x&&!urgent()){
            if(auto cmd=nav.shopEscape(now());cmd.mask){
                io.walk(cmd.mask,cmd.ms);nav.issued(cmd,desc);
                report(string("Endless · ")+cmd.reason);next=now()+.22;return true;
            }
            if(nav.zone==lobby::snow&&(sign.x>=0||winterView.atSteps()||nav.winter.locked())){
                nav.bypassTurn=0;
                nav.lastApproach=desc;
            }else if(auto cmd=nav.shopGuard(small,m,desc,now());cmd.mask){
                if(nav.zone==lobby::snow)lastWalk={};
                else gradeRoute(false);
                io.walk(cmd.mask,cmd.ms);nav.issued(cmd,desc);
                report(string("Endless · ")+cmd.reason);next=now()+.22;return true;
            }
        }
        if(at.start.x||at.scene!=lobby::inside)nav.insideSince=-1;
        if(at.start.x){nav.detourPhase=nav.escapePhase=nav.boxed=0;}
        if(at.start.x){
            if(now()<nav.startDue){next=nav.startDue;return true;}
            if(urgent())return true;
            auto decision=lobby::queueDecision(small,m,at,nav.zone,opt.infinite);
            if(decision==lobby::QueueDecision::wait){
                report("Лобби · перепроверяю площадку перед START");next=now()+.45;return true;
            }
            if(decision==lobby::QueueDecision::wrongMode){
                report("Площадка другого режима · проверьте окно");next=now()+2;return true;
            }
            if(decision==lobby::QueueDecision::leave){
                // If the wrong pad immediately catches us, finish the sidestep
                // instead of resetting exitStep on each new START button.
                if(nav.repeatedQueue(now())&&nav.exitStep==3&&now()<nav.exitExpiry){
                    auto escape=nav.leavePad();
                    io.walk(escape.mask,escape.ms);nav.issued(escape,desc);
                    report(escape.reason);next=now()+.25;return true;
                }
                nav.startDue=now()+3;nav.starts=0;nav.before.clear();
                io.press({178,at.start.y});
                finishLeg(nav.zone,false);gradeRoute(false);nav.rejected(desc);
                report("Endless · нажал EXIT, проверю выход и сменю направление");
                backAway=0;next=now()+.5;return true;
            }
            if(nav.starts>=3){
                failure("Лобби · START не подтверждён, перепроверю через 12 с",second);
                nav.startDue=now()+12;nav.starts=0;next=nav.startDue;return true;
            }
            nav.startDue=now()+3;
            io.press(at.start);++nav.starts;startClickAt=now();
            if(approachMemory.zone==lobby::room&&approachMemory.until>=now())approachMemory.until=now()+42;
            if(lastWalk.zone==lobby::room&&lastWalk.until>=now())lastWalk.until=now()+42;
            report("Лобби · нажал START · проверяю переход");
            next=now()+.35;return true;
        }
        if(nav.starts&&now()-nav.startDue<12){
            report("Лобби · жду запуска карты");next=now()+.6;return true;
        }
        if(nav.starts){nav.starts=0;nav.walks=0;nav.search=0;}
        if(urgent())return true;
        if(opt.infinite&&nav.zone==lobby::snow)
            return driveWinter(second,desc,at,winterView);
        {
            lobby::Walker::Action move{};
            if(nav.escapeWall(small,m,move)){
                if(opt.infinite&&nav.pupil.clip>=0)nav.pupil.rotate();
                io.walk(move.mask,move.ms);
                if(opt.infinite)nav.issued(move,desc);
                report(string("Лобби · ")+move.reason);next=now()+.25;return true;
            }
        }
        if(opt.infinite&&at.scene==lobby::inside&&nav.zone!=lobby::room)
            at={nav.zone,-1};
        if(opt.infinite&&!urgent()&&nav.zone!=lobby::unknown&&
           !nav.loading&&at.cue!=lobby::wrongPad&&at.cue!=lobby::avoid&&at.scene!=lobby::inside){
            int side=0;
            int marker=at.foot?4:side?3:at.cue==lobby::entrance?2:at.cue==lobby::approach?1:0;
            if(marker&&nav.landmark!=marker){
                nav.landmark=marker;nav.pupil.align=true;
                report(string("Endless · ориентир · ")+(marker==4?"площадка":marker==3?"ступени":marker==2?"вход":"дорожка у ёлки"));
            }
            if(auto cmd=nav.unstick(side);cmd.mask){
                io.walk(cmd.mask,cmd.ms);nav.issued(cmd,desc);report(string("Endless · ")+cmd.reason);
                next=now()+((cmd.mask&16)?.62:.16);return true;
            }
        }
        if(at.scene==lobby::inside){
            if(nav.waitingInside(now())){
                report("Лобби · проверяю появление START");next=now()+.4;return true;
            }
            if(urgent())return true;
            nav.before.clear();nav.trail.clear();nav.walks++;
            int key=opt.infinite?(++nav.insideScans%3?64:6):((nav.doorSteps++%2)?128:64);
            io.walk(key,185);
            if(opt.infinite)nav.issued({key,185},desc);
            report("Лобби · START не появился за 3 с, меняю ракурс");
            next=now()+.25;return true;
        }
        if((!opt.infinite&&(at.scene==lobby::room||at.scene==lobby::snow))||
           (opt.infinite&&(at.scene==lobby::hall||at.scene==lobby::lift))){
            report("Лобби · другой зал, проверьте выбранный режим");next=now()+1;return true;
        }
        if(nav.walks>=80||nav.search>=18){
            if(opt.infinite&&nav.zone==lobby::room&&nav.guiding(at)&&at.foot){
                nav.walks=nav.search=0;nav.before.clear();
                report("Зал Endless · вижу площадку, проверяю подход");
            }else{
                failure("Лобби · потеряны ориентиры, повторю осмотр через 2 с",second);
                nav.waitUntil=now()+2;nav.search=nav.walks=0;nav.before.clear();next=now()+1.;
                return true;
            }
        }
        const auto firstDesc=lobby::describe(small);
        const auto change=lobby::delta(desc,firstDesc);
        if(urgent()||change>28)return true;
        bool exactTeacher=false;
        if(door&&nav.canReplay(at)&&change<14){
            auto candidate=nav.pupil;
            auto hit=nav.school->demos.predict(candidate,nav.zone,desc);
            exactTeacher=hit&&lobby::delta(desc,hit->before)<8;
        }
        if(opt.infinite&&door&&!exactTeacher&&!nav.rescue&&!nav.exitStep&&now()>=nav.escapeUntil&&change<14){
            int d=at.x-200;
            auto steer=nav.doorStep(at);
            int mask=steer.mask,duration=steer.ms;
            if(mask==1&&std::abs(d)<=14&&at.width>0&&at.width<60&&nav.lastKeys==1&&
               !nav.doorFlat&&!nav.stillCount&&!nav.blockedMoves)duration=255;
            bool usedTeacher=false;
            if(mask==1&&nav.canReplay(at)){
                if(auto hit=nav.school->demos.approachStep(nav.pupil,nav.zone,desc,true)){
                    duration=std::clamp(hit->ms,90,220);usedTeacher=true;
                }
            }
            if(mask==1&&nav.school&&!usedTeacher){
                int k=nav.school->match(scaleKey(nav.zone,second),desc);
                if(k>=0)duration=nav.school->passages[k].ms;
            }
            io.walk(mask,duration);nav.issued({mask,duration},desc);++nav.walks;
            if(usedTeacher)taught({nav.pupil.clip,nav.zone,now()+12});
            movedInLobby(mask,duration,desc,second,true);
            report((usedTeacher?"Учитель · маршрут "+std::to_string(nav.pupil.clip+1)+" · ":string{})+"Christmas Lobby · удерживаю дверь x="+std::to_string(at.x)+" · "+steer.reason);
            next=now()+.12;return true;
        }
        if(opt.infinite&&change<10&&at.cue!=lobby::avoid&&at.cue!=lobby::wrongPad&&!at.side){
            int rank=nav.zone==lobby::plaza&&door?1:
                nav.zone==lobby::room&&at.foot?4:0;
            if(nav.checkpointSeen(rank)){
                nav.noGain=0;nav.legMoves=0;nav.checkpoint=now();
                report(string("Контрольная точка · ")+(rank==1?"дверь Christmas":rank==2?"дорожка у ёлки":rank==3?"лестница Endless":"арка Endless"));
            }
        }
        if(opt.infinite&&nav.canReplay(at)&&change<14){
            auto& pupil=nav.pupil;
            auto candidate=pupil;
            candidate.seed=std::max(0,job.opt.slot-1);
            auto step=nav.school->demos.predict(candidate,nav.zone,desc,change<8&&
                nav.zone==lobby::floorZone(m)&&nav.zone==lobby::floorZone(small));
            if(!step&&candidate.clip<0&&change<8&&at.scene==lobby::holiday&&
               std::abs(at.x-200)<=48&&lobby::floorZone(m)==nav.zone&&lobby::floorZone(small)==nav.zone)
                step=nav.school->demos.approachStep(candidate,nav.zone,desc,false);
            bool resumed=false;
            if(!step&&change<8&&candidate.clip<0&&now()>=nav.relocateDue&&
               (at.x<0||std::abs(at.x-200)<=48)&&
               lobby::floorZone(m)==nav.zone&&lobby::floorZone(small)==nav.zone){
                step=nav.school->demos.relocate(candidate,nav.zone,desc);
                resumed=step!=nullptr;
            }
            if(step&&candidate.tentative&&at.x>=0&&std::abs(at.x-200)>65)step=nullptr;
            if(!step&&candidate.drift==1&&!candidate.align&&candidate.clip>=0&&pupil.drift==0){
                pupil=candidate;report("Учитель · сверяю отклонение повторным кадром");
                next=now()+.14;return true;
            }
            if(!step&&candidate.tentative)candidate=pupil;
            if(urgent())return true;
            pupil=candidate;
            if(step){
                if(resumed){
                    nav.relocateDue=now()+10;
                    report("Учитель · вернулся на маршрут по двум записям · пробный шаг");
                }
                nav.before.clear();nav.lastKeys=0;nav.search=0;++nav.walks;
                bool camera=step->wheel||std::abs(step->dx)+std::abs(step->dy)>=4;
                bool walked=!camera&&step->mask;
                if(camera){
                    io.view(step->dx,step->dy,step->wheel);
                    if(step->mask&&!urgent()){
                        auto check=read(35);
                        if(!check.empty()&&!urgent()&&!lobby::popup(check).x&&!reconnect277(check).x){
                            auto fresh=lobby::normalize(check);
                            walked=lobby::hud(fresh)&&!lobby::startButton(fresh).x&&
                                lobby::floorZone(fresh)==nav.zone&&
                                lobby::delta(lobby::describe(fresh),step->after)<18;
                        }
                    }
                }
                if(walked){
                    int length=pupil.tentative?std::min(step->ms,120):step->ms;
                    io.walk(step->mask,length);
                    movedInLobby(step->mask,length,desc,second,!camera&&!pupil.tentative);
                    taught({pupil.clip,nav.zone,now()+12});
                    if(!camera)nav.issued({step->mask,length},desc);
                    if(!pupil.stuck&&!pupil.tentative){nav.checkpoint=now();nav.legMoves=0;}
                }
                report("Учитель · маршрут "+std::to_string(pupil.clip+1)+" · шаг "+std::to_string(pupil.index+1)+
                    (camera?string(walked?" · камера и шаг":" · камера"):(pupil.tentative?" · пробный шаг ":" · движение ")+std::to_string(pupil.tentative?std::min(step->ms,120):step->ms)+" мс"));
                next=now()+((step->mask&16)?.58:.11);return true;
            }
        }
        if(opt.infinite&&nav.school&&now()>=explainAt){
            string reason=change>=14?"кадр меняется":nav.guiding(at)?"вижу арку":
                nav.loading?"загрузка":nav.zone==lobby::unknown?"участок не определён":
                !nav.canUseRoute(at)?"обход или неподходящий вход":
                nav.school->demos.clips.empty()?"нет записей":
                "нет подходящего шага · расстояние "+std::to_string(cvRound(nav.pupil.nearest));
            report("Учитель · причина перехода к навигации · "+reason);
            explainAt=now()+10;
        }
        if(opt.infinite&&at.x>=0){
            auto initial=nav.local(small,firstDesc);
            if(bool(initial.foot)!=bool(at.foot)||initial.cue!=at.cue||initial.scene!=at.scene||initial.side!=at.side||initial.x<0||std::abs(initial.x-at.x)>24||
               initial.start.x||lobby::popup(f).x)return true;
        }
        if(opt.infinite&&at.cue==lobby::avoid&&lobby::mainFloor(small)){
            next=now()+.12;return true;
        }
        nav.hallLesson=false;
        auto action=nav.planStep(at,desc,m,opt.infinite);
        if(opt.infinite&&action.mask==1&&nav.school&&at.x>=0&&std::abs(at.x-200)<38&&
           (nav.zone==lobby::snow||nav.zone==lobby::room)&&at.cue!=lobby::avoid&&at.cue!=lobby::wrongPad){
            int k=nav.school->match(scaleKey(nav.zone,second),desc);
            if(k>=0){
                auto& known=nav.school->passages[k];
                if(known.mask==1&&known.confidence>0){
                    action.ms=std::clamp(known.ms,std::max(32,action.ms-30),std::min(320,action.ms+30));
                    report("Маршрут · повторяю подтверждённый подход этого участка");
                }
            }
        }
        if(!action.mask){
            report(action.reason);next=now()+.23;return true;
        }
        if(at.foot&&nav.walks%3==0)report("Маршрут · арка x="+std::to_string(at.x)+" · ширина "+std::to_string(at.width)+
            " · без сближения "+std::to_string(nav.guide.flat));
        if(nav.walks%8==0)report("Навигация · этап "+std::to_string(at.scene)+
            " · цель "+std::to_string(at.x)+" · ширина "+std::to_string(at.width)+
            " · без продвижения "+std::to_string(nav.noGain)+" · обходов "+std::to_string(nav.branch));
        string name=at.scene==lobby::snow?(at.x<0?"ищу лестницу":"дверь над лестницей"):
            at.scene==lobby::holiday?"Christmas Lobby":at.scene==lobby::room?"полосатая арка в зале":
            at.scene==lobby::lift||at.scene==lobby::hall?"лифт":at.scene==lobby::plaza?"Play Here":"поиск ориентира";
        io.walk(action.mask,action.ms);
        if(opt.infinite){
            if(nav.hallLesson){
                taught({nav.pupil.clip,lobby::room,now()+42});
                report("Зал · серия учителя "+std::to_string(nav.pupil.clip+1)+" · шаг "+std::to_string(nav.pupil.index+1));
            }
            nav.issued(action,desc);nav.moved(action,desc);
            movedInLobby(action.mask,action.ms,desc,second,at.x>=0&&at.cue!=lobby::avoid&&
                         at.cue!=lobby::wrongPad&&!(action.mask&4)&&nav.stillCount<2);
        }
        if(action.reason){
            report(string("Лобби · ")+action.reason+" · "+std::to_string(action.ms)+" мс");
            // Do not mistake the view in mid-air for a new landmark.
            next=now()+((action.mask&16)?.64:.14);return true;
        }
        report("Лобби · "+name+" · "+(action.mask==1?"вперёд":action.mask==64?"налево":action.mask==128?"направо":"обход")+
            " "+std::to_string(action.ms)+" мс");
        next=now()+.09;
        return true;
    }
    double lastBoardCheck=-100;
    int waitCash=0;
    double chatDue=0;
    int chatClicks=0;
    bool hideChat(const Mat& frame,bool lobbyView){
        if(now()<chatDue||frame.cols<480||frame.rows<300||urgent())return false;
        chatDue=now()+1.5;
        auto bubble=openBubble(frame);
        if(!bubble.x){chatClicks=0;return false;}
        if(lobbyView&&(lobby::startButton(lobby::normalize(frame)).x||lobby::popup(frame).x))return false;
        if(chatClicks>=2){chatDue=now()+9;return false;}
        auto fresh=read(42);
        if(fresh.empty()||fresh.size()!=frame.size()||openBubble(fresh)!=bubble||urgent()||
           home::fault(fresh)||closeDialog(fresh).x||vote(fresh)||panel(fresh).open||
           outcome(fresh).state!=Outcome::unknown||lobby::popup(fresh).x)return false;
        if(lobbyView){
            auto m=lobby::normalize(fresh);
            if(!lobby::hud(m)||lobby::startButton(m).x)return false;
        }else if(!board(fresh)||healthPercent(fresh)<=0||placed(fresh).limit>0)return false;
        if(urgent())return false;
        io.press({cvRound(320.*bubble.x/frame.cols),cvRound(180.*bubble.y/frame.rows)});
        ++chatClicks;chatDue=now()+2;next=now()+.12;
        report("Закрываю открытый чат Roblox");return true;
    }
    void tick(){
        waitCash=0;
        next=now()+job.opt.delay*.001;
        auto frame=read();
        followSoon=false;
        if(!navBefore.empty()&&!frame.empty()){
            if(now()-navCapture<8&&route.active&&!memory.file.empty()&&(route.stillCount>=1||lobby::delta(lobby::describe(lobby::normalize(frame)),lobby::describe(lobby::normalize(navBefore)))<5)){
                auto dir=memory.file.parent_path()/"diagnostics"/"movement";
                for(auto& shot:{navBefore,frame}){
                    saveFailure(dir,job.opt.slot,motionIndex,motionIndex%2?"после шага":"до шага",shot);motionIndex=(motionIndex+1)%12;
                }
            }
            navBefore.release();
        }
        if(travel(frame))return;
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
            if((voted||mapClick.attempts||playing)&&now()-lastBoardCheck>8){
                lastBoardCheck=now();
                failure("Проверка поля "+std::to_string(frame.cols)+"x"+std::to_string(frame.rows)+
                    " · HP "+std::to_string(healthPercent(frame))+" · баланс "+std::to_string(balance(frame))+
                    " · волна "+std::to_string(waveNumber(frame))+" · карт "+std::to_string(cards(frame).size())+
                    " · меню "+std::to_string(vote(frame))+" · поле "+std::to_string(onBoard),frame,true);
            }else report("Жду игровое поле");
            next=now()+.2;return;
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
                bool early=!voted&&now()-begin<4.2;
                auto inProgress=[](const Mat& f){return healthPercent(f)>0&&balance(f)>=0&&waveNumber(f)>0;};
                if(early&&!inProgress(frame)){report("Проверяю голосование перед обзором");return;}
                auto again=read(140);
                if(voting(again)||!board(again)||cards(again).empty()||outcome(again).state!=Outcome::unknown)return;
                if(early&&!inProgress(again))return;
                if(voted)memory.nice=!memory.nice;
            }
            if(memory.awaiting||voted){memory.awaiting=false;memory.save();}
            mapClick.reset();playing=true;started=now();report("Матч подтверждён · начинаю обзор");
            if(awaitRestoredBattle){awaitRestoredBattle=false;report("RAM · после восстановления подтверждено игровое поле");}
        }
        if(now()-history.last>=.32){
            history.observe(healthPercent(frame),now());history.last=now();
            int previous=history.wave;
            history.readWave(waveNumber(frame));
            if(previous!=history.wave)report("Волна подтверждена · "+std::to_string(history.wave));
            if(!milestoneSaved&&school&&job.opt.learn&&cameraFrozen&&strongMatch()){
                if(!firstSpots.empty()&&school->openings.remember(firstSpots,history.wave))
                    report("Endless · сохранил проверенные позиции сильного старта");
                // Record a milestone even if an unfinished run is stopped. Do not
                // manufacture a victory or train the same movement twice.
                if(!steps.empty()&&school->train(steps,.9))steps.clear();
                milestoneSaved=true;
            }
        }
        auto p=panel(frame);
        if(!p.open&&!pending&&!receipt&&!upgradeTicket&&awaitPanel<0&&!closing&&
           hideChat(frame,false))return;
        if(upgradeTicket){
            // The input lane has been released. Only collect evidence for the original press.
            auto ticket=*upgradeTicket;upgradeTicket.reset();
            if(((ticket.index>=0&&ticket.index<int(units.size()))||
                (ticket.index==-1&&job.opt.forceAll))&&now()-ticket.time<20){
                verifyUpgrade(ticket.index,ticket.panel,ticket.cash,ticket.cost,frame);
                return;
            }
        }
        if(closing&&recheckFunds&&p.open&&p.price>0&&p.offer&&!p.maximum&&fundsRetry<2&&
           (!buildNext||closeFailures>=2)&&
           panelIndex>=0&&panelIndex<int(units.size())&&units[panelIndex].next<=now()&&
           units[panelIndex].identifies(p)&&balance(frame)>=p.price){
            auto fresh=read(70);
            auto confirmed=panel(fresh);
            auto& target=units[panelIndex];
            if(!urgent()&&target.verifiedPanel&&confirmed.open&&confirmed.offer&&!confirmed.maximum&&
               confirmed.price==p.price&&confirmed.buy==p.buy&&confirmed.level==p.level&&
               !changedUnit(p,confirmed)&&target.identifies(confirmed)&&balance(fresh)>=p.price&&
               board(fresh)&&!vote(fresh)&&placed(fresh).limit<0&&outcome(fresh).state==Outcome::unknown){
                ++fundsRetry;
                closing=recheckFunds=false;closeAfter=0;closeFailures=0;buildNext=false;
                allowUpgrade=now()+2;
                report("Баланс вырос · повторно подтвердил цену и юнита, проверяю улучшение");
                upgrade(panelIndex,fresh);return;
            }
            if(urgent())return;
        }
        if(closing){
            if(p.open){
                if(now()<closeAfter){next=closeAfter;return;}
                if(closeFailures>=3){
                    // Toggle the original tower only if it is still visible outside
                    // the panel and no placement, vote or other dialogue is active.
                    closeFailures=0;
                    if(panelIndex>=0&&panelIndex<int(units.size())&&placed(frame).limit<0&&
                       !urgent()&&outcome(frame).state==Outcome::unknown){
                        auto& u=units[panelIndex];
                        P q=trackBase(frame,u.base);
                        if(q.x>86&&q.x<231&&q.y>45&&q.y<143&&u.verifiedPanel&&star(frame,q)){
                            q.y-=std::clamp(u.offset,2,7);
                            io.aim(q);auto still=read(80);
                            if(board(still)&&panel(still).open&&placed(still).limit<0&&!vote(still)&&
                               outcome(still).state==Outcome::unknown&&star(still,trackBase(still,u.base))&&
                               dist(trackBase(still,u.base),trackBase(frame,u.base))<2){
                                io.press(q);report("Крестик не сработал · повторный выбор своего юнита");
                                next=closeAfter=now()+.45;return;
                            }
                        }
                    }
                    failure("Панель остаётся открытой · проверяю положение крестика",frame);
                }
                close();return;
            }
            closing=recheckFunds=false;closeFailures=fundsRetry=0;panelIndex=-1;closeAfter=0;chain=false;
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
            unit.miss++;failedVisit(idx);failure("Панель не подтверждена · проверю другую точку",frame);
            if(p.open){close();return;}
        }
        if(p.open){
            if(job.opt.forceAll&&panelIndex<0&&!receipt&&!pending&&now()-lastProbe>=1.6&&
               !resultSeen&&placed(frame).limit<0&&!urgent()){
                unassigned=Unit{P{}};
                unassigned.title=p.name.clone();
                lastProbe=now();
                pressRoundUpgrade(-1,p);
                return;
            }
            if(panelIndex>=0&&panelIndex<int(units.size())&&units[panelIndex].next>now()){
                if(!chain&&closeAfter==0)close();
                next=now()+.15;return;
            }
            chain=false;upgrade(panelIndex,frame);return;
        }
        panelIndex=-1;closeAfter=0;chain=false;
        if(receipt){
            auto& proof=*receipt;
            auto current=viewOf(frame);
            bool same=plan.matches(current,job.opt.infinite)||fixedScene(frame,current);
            auto stableBase=[&](const Mat& f){
                if(proof.marked||geometry.reference.empty()||!star(f,trackBase(f,proof.site)))return false;
                auto m=scaled(f);
                return previewStill(geometry.reference,m,m,proof.site);
            };
            same=same||stableBase(frame);
            if(same&&proof.observe(balance(frame),star(frame,trackBase(frame,proof.site)),placed(frame).limit>0)){
                auto saved=proof;record(saved.card,saved.site,frame);return;
            }
            // Other clients may have consumed the entire wait interval.
            // One fresh candidate after the deadline still deserves a second reading.
            if(!same&&!proof.marked&&!geometry.reference.empty()&&balance(frame)>=0&&
               proof.debit(balance(frame),2)&&
               previewStill(geometry.reference,scaled(frame),scaled(frame),proof.site)){
                // A changing gate/preview must not erase a purchase on stationary ground.
                auto verify=read(90);
                if(board(verify)&&!vote(verify)&&!panel(verify).open&&outcome(verify).state==Outcome::unknown&&
                   placed(frame).limit<0&&placed(verify).limit<0&&balance(verify)>=0&&
                   proof.debit(balance(verify),2)&&
                   previewStill(geometry.reference,scaled(frame),scaled(verify),proof.site)){
                    auto saved=proof;record(saved.card,saved.site,frame);return;
                }
            }
            if(same&&shared&&(proof.debits==1||proof.stars==1)){
                auto verify=read(115);
                if(!board(verify)||vote(verify)||panel(verify).open||outcome(verify).state!=Outcome::unknown)return;
                auto pose=viewOf(verify);
                if((plan.matches(pose,job.opt.infinite)||fixedScene(verify,pose)||stableBase(verify))&&
                   proof.observe(balance(verify),star(verify,trackBase(verify,proof.site)),placed(verify).limit>0)){
                    auto saved=proof;record(saved.card,saved.site,frame);return;
                }
            }
            if(now()<receiptDeadline){next=now()+.17;return;}
            failedBuild(proof.card,same?proof.site:P{},14);
            failure("Нет списания или новой звезды после клика",frame);
            attempt.reset();receipt.reset();report("Покупка не подтверждена · перепроверяю выбор");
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
        // With shared input, selection cancellation completes on a later visit.
        if((openingVetoes>=2||recovery.changeView())&&owned.empty()&&job.opt.turn&&placed(frame).limit<0){
            failure(openingVetoes>=2?"Две отмены постановки · меняю ракурс":"Три неудачные серии · меняю ракурс",frame);
            move(54,0);accepted=-2;badViews=0;clearSites();recovery.success(now());return;
        }
        auto live=viewOf(frame);
        if(owned.empty()&&!live.exits()&&accepted!=1&&!live.roof){
            ++exitScans;
            if(now()>=scanReport){
                report("Поиск выхода · входов "+std::to_string(live.entries())+
                       " · покупка отложена до подтверждения выхода");
                scanReport=now()+8;
            }
        }
        if(!live.exits()&&(turns||triedOverview||storyMoves||now()-started>=2.0)&&scout(frame,live))return;
        if(accepted!=1){
            double scanStart=now();
            int yaw=turns,pitch=learnedPitch,wheel=zoom;
            if(!newPose(frame,live)){
                if(finished||!shared||deployedCount()||urgent()||(turns==yaw&&learnedPitch==pitch&&zoom==wheel))return;
                // Inspect the result of this turn before releasing focus for a whole client cycle.
                auto after=read(55);
                if(!board(after)||healthPercent(after)<=0||vote(after)||panel(after).open||
                   placed(after).limit>0||outcome(after).state!=Outcome::unknown||urgent())return;
                auto arrived=viewOf(after);
                if(!arrived.exits()&&scout(after,arrived))return;
                if(!ready(arrived)){
                    // Use the rest of a short visit for one more search step.
                    // Never purchase from the pre-turn frame.
                    if(continueOpeningScan(arrived,now()-scanStart)){
                        if(arrived.entries())report("Поиск выхода · продолжаю обзор после двух шагов");
                        newPose(after,arrived);
                    }
                    return;
                }
                if(!newPose(after,arrived))return;
            }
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
                    if(roundStep(frame,false))return;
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
        if(roundStep(frame,true))return;
        int cash=balance(frame);
        if(cash<0&&(unreadable%3==0||(unseen>0&&recent&&now()-recentAt<6))&&!urgent()){
            io.aim({160,33});frame=read(120);
            if(!board(frame)||panel(frame).open||vote(frame)||outcome(frame).state!=Outcome::unknown)return;
            cash=balance(frame);
        }
        auto deck=cards(frame);
        bool noPrices=!deck.empty()&&std::none_of(deck.begin(),deck.end(),[](Card c){return c.cost>0;});
        if(cash<0||deck.empty()||noPrices){
            if(cash>=0&&deployedCount()>0&&now()-lastProbe>=3){
                int idx=upgradeTarget(cash);
                if(idx>=0){lastProbe=now();upgrade(idx,frame);return;}
            }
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
        int pick=job.opt.field?pickCard(deck,cash,now()):choose(deck,cash,slots,now());
        recommended=0;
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

        // Try each affordable unused card after establishing the opening.
        // Never block a viable purchase to save for an unaffordable card.
        int unused=-1;
        if(job.opt.field&&job.opt.infinite&&deployedCount()>=2&&recovery.misses<2){
            for(int i=0;i<int(deck.size());i++){
                auto c=deck[i];const auto& s=slots[c.x];
                if(c.cost<=0||c.cost>cash||s.full()||s.made||s.miss||s.next>now())continue;
                if(unused<0||c.cost<deck[unused].cost)unused=i;
            }
            if(unused>=0)pick=unused;
        }
        int target=upgradeTarget(cash);
        if(deployed&&lostUnits>0&&target<0&&!job.opt.forceAll){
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
        if(!job.opt.field&&tutor&&job.opt.learn&&(job.opt.infinite||job.opt.world)&&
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
        if(job.opt.field){
            // Spending depends on a live quote, free slots and confirmed actions only.
            due=target>=0&&pick<0;
            bool opening=job.opt.infinite&&deployedCount()<3&&recovery.misses<2&&
                         cheapestAvailable>0&&plan.exits()>0;
            if(target>=0&&pick>=0&&deployedCount()==1&&recovery.misses>=2&&
               now()-lastProbe>8&&stall>12){
                due=true;allowUpgrade=now()+5;
            }
            if(due&&quote==0&&cheapestAvailable>cash&&
               ((deployedCount()<2&&stall<4)||(opening&&stall<12)))due=false;
            if(target>=0&&pick>=0&&!buildNext&&deployedCount()>=2){
                int alternative=betterBuild(deck,cash,quote,units[target]);
                bool blocked=recovery.misses>=2||slots[deck[pick].x].miss>=2;
                bool both=quote>0&&cash>=quote+deck[pick].cost&&deployedCount()>=3;
                bool inspect=quote==0&&now()-lastProbe>=(crowded?8:12)&&
                    (deployedCount()>=3||(!opening&&stall>=10));
                due=blocked||both||inspect||(quote>0&&alternative<0);
                if(inspect)report("Бой · проверяю стоимость улучшения установленного юнита");
                if(both)allowUpgrade=now()+5;
                if(!due&&alternative>=0&&slots[deck[pick].x].made>0)pick=alternative;
                if(blocked)allowUpgrade=now()+10;
            }
        }
        if(unused>=0)due=false;
        if(sweepLeft){
            pick=sweepCard(deck,cash,now());
            due=target>=0&&(pick<0||sweepUpgrade);
            if(due)allowUpgrade=now()+10;
        }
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
            if(target>=0&&now()-lastProbe>=4){allowUpgrade=now()+10;lastProbe=now();upgrade(target,frame);return;}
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
        if(shared&&cheapest>cash&&!pending&&!receipt&&!(job.opt.forceAll&&!units.empty())){
            waitCash=cheapest;
            for(auto& u:units)if(!u.retired()){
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
    std::unique_ptr<Tutor> tutor;
    if(std::any_of(jobs.begin(),jobs.end(),[](auto& j){return !j.opt.field;}))
        tutor=std::make_unique<Tutor>(learning?data:std::filesystem::path{},log);
    std::unique_ptr<field::School> fieldModel;
    if(std::any_of(jobs.begin(),jobs.end(),[](auto& j){return j.opt.field;}))
        fieldModel=std::make_unique<field::School>(learning?data:std::filesystem::path{},log);
    for(auto& session:sessions){
        if(session.job.opt.field)session.fieldModel=fieldModel.get();
        session.tutor=session.job.opt.field?nullptr:tutor.get();session.shared=sessions.size()>1;session.crowded=sessions.size()>=5;}
    // Only the scheduler reads or trains these shared per-map networks.
    std::map<string,CameraSchool> schools;
    for(auto& c:sessions){
        auto o=c.job.opt;
        if(!o.learn||!o.turn||(!o.world&&!o.infinite)||data.empty())continue;
        auto key=CameraSchool::key(o);
        auto [it,added]=schools.try_emplace(key);
        if(added){
            it->second.load(data/("camera-v1-"+key+".txt"));
            if(o.infinite&&fieldModel){
                it->second.openings.load(data);
                log(o.slot,"Endless · образцов сильного старта "+std::to_string(it->second.openings.items.size()));
            }
            it->second.importViews(o,data);
            log(0,"Знакомых ракурсов по прошлым окнам · "+std::to_string(it->second.known.views.size()));
            log(0,"Общая память камеры · "+key+" · примеров "+std::to_string(it->second.samples.size()));
        }
        c.school=&it->second;
    }
    lobby::School walking;
    if(learning&&!data.empty()){
        walking.load(data/"lobby-steps-v2.txt");
        try{
            if(!walking.demos.load(data/"teacher-endless-v1.txt"))log(0,"Учитель · файл повреждён, использую обычный маршрут");
            else log(0,"Учитель · загружено маршрутов Endless · "+std::to_string(walking.demos.clips.size()));
        }catch(const std::exception&){log(0,"Учитель · файл недоступен");}
    }
    for(auto& c:sessions)if(c.job.opt.learn&&c.job.opt.transit)c.route.school=&walking;
    vector<double> visited(sessions.size(),0),completed(sessions.size(),0),retryWindow(sessions.size(),0);
    vector<int> interruptions(sessions.size(),0);
    double reportAt=now()+15,maxGap=0;
    struct Signal {size_t id=0;double time=0;int urgency=0;EndScreen end{};int cash=-1;double first=0;P choice{};};
    vector<Signal> signals(sessions.size()),mail(sessions.size());
    std::mutex guard;
    std::atomic<bool> failed=false;
    // GDI only. All workers stop before the mailbox or sessions are destroyed.

    size_t lanes=sessions.size()>1?std::min<size_t>(4,(sessions.size()+1)/2):0;
    vector<dispatch::Latency> latency(sessions.size());
    struct Watch{double last=0,gap=0;int count=0,miss=0;};
    vector<Watch> watches(sessions.size());
    vector<bool> blind(sessions.size(),false);
    const double watchStart=now();
    auto live=jobs;
    double lastPause=0;
    const bool managed=std::any_of(jobs.begin(),jobs.end(),[](auto& j){return bool(j.recover);});
    double watchReport=watchStart+10;
    std::vector<std::jthread> observers;
    for(size_t lane=0;lane<lanes;lane++)observers.emplace_back([&,lane](std::stop_token cancel){
        // Each client is isolated. A bad capture must not kill its lane.
        while(!cancel.stop_requested()&&!stop){
            double start=now();bool critical=false;
            for(size_t i=lane;i<jobs.size();i+=lanes){
                if(cancel.stop_requested()||stop)return;
                try{
                    Window watched;
                    {std::lock_guard lock(guard);watched=live[i].window;}
                    if(!watched.id)continue;
                    Mat f;
                    try{f=io.snapshot(watched);}
                    catch(const WindowUnavailable&){continue;}
                    {
                        std::lock_guard lock(guard);
                        if(live[i].window!=watched)continue;
                        auto& w=watches[i];
                        if(f.empty()){++w.miss;continue;}
                        double captured=now();
                        if(w.last)w.gap=std::max(w.gap,captured-w.last);
                        w.last=captured;w.miss=0;++w.count;
                    }
                    auto opt=jobs[i].opt;
                    Signal hint{i,now(),0,outcome(f)};
                    if(hint.end.state!=Outcome::unknown){hint.urgency=4;critical=true;}
                    else if((jobs[i].closeFault&&home::fault(f))||(opt.transit&&reconnect277(f).x))hint.urgency=6;
                    else if(opt.rejoin&&(home::search::header(f).page!=home::none||home::scan(f,false,true).page!=home::none||
                             (opt.privateServer&&home::vip::lightPage(f)&&home::vip::locate(f,false).page!=home::none)))hint.urgency=8;
                    else if(opt.transit&&lobby::hud(lobby::normalize(f)))hint.urgency=7;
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
                    if(live[i].window!=watched)continue;
                    auto& old=mail[i];
                    if(old.end.yes.x&&hint.time-old.time<1.2&&!hint.end.yes.x&&hint.urgency!=3)continue;
                    if(hint.end.yes.x)hint.first=old.end.yes.x&&hint.time-old.time<1.2?old.first:hint.time;
                    old=hint;
                }catch(const Stopped&){return;}
                catch(const std::exception&){failed=true;continue;}
                catch(...){failed=true;continue;}
            }
            while(!cancel.stop_requested()&&!stop&&now()-start<(critical?.095:.20))
                std::this_thread::sleep_for(std::chrono::milliseconds(12));
        }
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
    // A confirmed disconnect can take the next free RAM slot. Do not
    // interrupt a profile that already owns it or delay ordinary play.
    if(managed)for(size_t i=0;i<sessions.size();++i)sessions[i].waitingDisconnect=[&,i]{
        double t=now();
        for(size_t j=0;j<sessions.size();++j){
            auto& peer=sessions[j];
            if(i==j||peer.finished||peer.closeSent||!live[j].window.id||!peer.job.recover||
               !peer.job.closeFault||retryWindow[j]>t)continue;
            if(dispatch::reserveForDisconnect(peer.faultSince,peer.faultConfirmed,t))return true;
        }
        return false;
    };
    size_t scans=0,skips=0;
    double heartbeat=now()+60,observerNotice=0;
    int transient=0;
    auto retryPass=[&]{
        {std::lock_guard lock(guard);std::fill(mail.begin(),mail.end(),Signal{});}
        std::fill(signals.begin(),signals.end(),Signal{});
        log(0,"Сбой проверки окон · повтор на свежих кадрах "+std::to_string(++transient)+"/3");
        io.wait(200*transient);
    };
    while(!stop){
        try{
        if(now()>=heartbeat){
            heartbeat=now()+60;
            log(0,"Контроль · автопроход активен · окон в очереди "+std::to_string(
                std::count_if(sessions.begin(),sessions.end(),[](auto& c){return !c.finished;})));
        }
        if(managed){
            bool remaining=false,ready=false;
            for(size_t i=0;i<sessions.size();++i){
                auto& c=sessions[i];
                if(c.finished)continue;
                if(c.closeSent&&c.job.finishClose&&!stop)c.job.finishClose(c.job.window);
                if(!io.closed(c.job.window)){remaining=ready=true;continue;}
                if(!c.job.recover){c.finished=true;continue;}
                if(live[i].window.id){
                    {std::lock_guard lock(guard);live[i].window={};mail[i]={};watches[i]={};}
                    signals[i]={};latency[i]={};io.selectClients(live);
                }
                if(now()<retryWindow[i]){remaining=true;continue;}
                retryWindow[i]=now()+.45;
                auto result=c.job.recover(c.job.window);
                if(!result){remaining=true;continue;}
                if(!result->id){
                    c.finished=true;
                    {std::lock_guard lock(guard);live[i].window={};mail[i]={};}
                    io.selectClients(live);continue;
                }
                c.job.window=*result;
                c.confirmDue=0;c.confirmTries=0;c.homeClose=false;c.closeSent=c.faultSince=c.faultConfirmed=0;c.faultType=0;c.ret={};c.newConnection();c.next=now()+1;
                {
                    std::lock_guard lock(guard);
                    live[i].window=*result;mail[i]={};watches[i]={};
                }
                signals[i]={};visited[i]=completed[i]=retryWindow[i]=0;blind[i]=false;
                io.selectClients(live);
                c.awaitRestoredBattle=true;
                c.report("RAM · окно восстановлено, PID "+std::to_string(result->pid));
                remaining=ready=true;
            }
            if(!remaining)return;
            if(!ready){io.wait(90);continue;}
        }
        io.checkFocus();
        if(now()>=observerNotice&&failed.exchange(false)){
            observerNotice=now()+10;
            log(0,"Сбой фоновой проверки · продолжаю обзор со следующего кадра");
        }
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
                if(client.finished||!live[i].window.id)continue;
                if(reportWatch&&latency[i].count){
                    auto& stat=latency[i];
                    log(client.job.opt.slot,"Очередь · визитов "+std::to_string(stat.count)+
                        " · интервал "+std::to_string(cvRound(stat.gap*1000))+
                        " · фокус "+std::to_string(cvRound(stat.focus*1000))+
                        " · действие "+std::to_string(cvRound(stat.held*1000))+" мс (макс.)");
                    stat={};
                }
                bool missing=w.miss>=3&&now()-(w.last?w.last:watchStart)>.55;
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
                if(target.finished||!live[i].window.id||hint.time<=completed[i]||hint.time<=signals[i].time)continue;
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
                if(candidate.job.recover){active=true;continue;}
                candidate.finished=true;candidate.report("Окно закрыто · исключено из очереди");continue;
            }
            active=true;
            // A missing background capture is not proof that the foreground
            // capture is unavailable. Recheck through activate/guard/visible.
            if(retryWindow[i]>t)continue;
            if(blind[i]&&sessions.size()>1&&visited[i]&&t-completed[i]<2.)continue;
            bool rush=immediate(i,signals[i],t);
            if(candidate.next>t&&!rush)continue;
            int urgency=t-signals[i].time<2.5?signals[i].urgency:0;
            bool recent=signals[i].time>completed[i]&&t-signals[i].time<1.5;
            bool waiting=(urgency==5&&candidate.zeroAt>0)||urgency==0||((urgency==1||urgency==2)&&candidate.waitCash>0&&
                signals[i].cash>=0&&signals[i].cash<candidate.waitCash);
            if(recent&&waiting&&!candidate.ret.active&&!candidate.ret.escUntil&&!candidate.pending&&!candidate.receipt&&!candidate.upgradeTicket&&candidate.awaitPanel<0&&
               candidate.panelIndex<0&&t-completed[i]<(candidate.route.active||candidate.route.joining?1.:candidate.playing&&!candidate.resultSeen&&!urgency?1.5:4.)){
                ++skips;candidate.next=t+.15;continue;
            }
            dispatch::Demand request{urgency,candidate.deployedCount(),
                candidate.awaitPanel>=0||candidate.receipt||candidate.upgradeTicket||candidate.pending,candidate.resultSeen};
            auto& lane=candidate.route;
            bool approaching=recent&&urgency==7&&lane.active&&!lane.loading&&
                ((lane.zone==lobby::room&&lane.guide.lock.x>=0&&lane.guide.flat<5)||
                 (lane.zone==lobby::snow&&lane.winter.locked()&&lane.winter.flat<3&&
                  (!lane.winter.missing||(lane.winter.missing==1&&lane.approachingSteps(t)))));
            double score=request.score(visited[i]?t-completed[i]:t-watchStart+2.,approaching,
                lane.loading||lane.blockedMoves>=2||lane.retryClose>t);
            if(recent&&candidate.resultSeen&&urgency==3)score+=1.;
            if(recent&&(urgency==1||urgency==2)&&candidate.crowded){
                if(!waiting&&visited[i])score+=dispatch::boardBonus(t-completed[i],request.units,request.pending);
                if(!request.units&&candidate.plan.exits()&&candidate.accepted>0)score+=.6;
                if(candidate.awaitPanel>=0||candidate.upgradeTicket)score+=.85;
            }
            if(candidate.crowded&&visited[i])
                score+=dispatch::overdue(t-completed[i],urgency,lane.exitStep>0&&!lane.loading);
            if(urgency==6&&candidate.faultConfirmed&&t-candidate.faultConfirmed<6.)score+=1.25;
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
            double start=now(),last=visited[pick];
            io.activate(current.job.window,current.job.opt.titles);
            auto& prev=visited[pick];
            if(prev)maxGap=std::max(maxGap,now()-prev);
            prev=now();
            if(sessions.size()>1&&prev>=reportAt&&maxGap>0){
                log(0,"Макс. интервал между проверками окна · "+std::to_string(cvRound(maxGap*1000))+" мс");
                log(0,"Свежих фоновых проверок · "+std::to_string(scans)+" · отложено визитов без действия · "+std::to_string(skips));
                scans=skips=0;maxGap=0;reportAt=prev+15;
            }

            int attempts=current.replayTries;
            current.tick();
            // One fresh, interruptible follow-up only. Do not retain the cursor
            // while another client needs a vote, retry, reconnect or a first visit.
            bool focusedLeg=current.job.opt.infinite&&((current.route.zone==lobby::snow&&
                current.route.winter.locked()&&!current.route.winter.missing)||
                (current.route.zone==lobby::room&&current.route.guide.lock.x>=0));
            if(current.followSoon&&current.route.active&&!current.finished&&now()-start<(focusedLeg?.68:.55)&&
               current.next-now()<=.15&&!current.closeSent&&!current.route.starts){
                auto canContinue=[&]{
                    double t=now();
                    std::lock_guard lock(guard);
                    for(size_t j=0;j<sessions.size();++j){
                        if(j==pick||sessions[j].finished||!live[j].window.id)continue;
                        auto& h=mail[j];
                        // Do not keep the pointer for an optional lobby step
                        // when another board is waiting for its first tower or receipt.
                        auto& other=sessions[j];
                        bool battle=h.time>completed[j]&&(h.urgency==1||h.urgency==2);
                        if(battle&&other.next<=t+.15&&(other.waitCash<=0||h.cash>=other.waitCash)&&
                           (!other.deployedCount()||other.receipt||other.upgradeTicket||other.awaitPanel>=0))return false;
                        if(!visited[j]||t-completed[j]>(focusedLeg?2.45:1.9)||sessions[j].closeSent||
                           (h.time>completed[j]&&h.urgency>=3&&h.urgency!=7))return false;
                    }
                    return !stop;
                };
                if(canContinue()){
                    io.wait(std::clamp(cvRound((current.next-now())*1000),0,150));
                    if(canContinue()&&!current.urgent()&&!io.closed(current.job.window)){
                        io.checkFocus();
                        if(!stop&&now()-start<.83)current.tick();
                    }
                }
            }
            latency[pick].record(now(),prev,start,last);
            if(alert.first&&current.replayTries>attempts)
                log(current.job.opt.slot,"От обнаружения YES до клика · "+std::to_string(cvRound((current.lastReplay-alert.first)*1000))+" мс");
            if(interruptions[pick]){current.report("Окно снова доступно · проверка возобновлена");interruptions[pick]=0;}
            }catch(const cv::Exception& e){
                current.route.invalidate();
                {std::lock_guard lock(guard);mail[pick]={};}
                retryWindow[pick]=now()+std::min(5.,.35*++interruptions[pick]);
                if(interruptions[pick]==1||interruptions[pick]%6==0)
                    current.report("Сбой кадра OpenCV "+std::to_string(e.code)+" · повторю проверку окна");
            }catch(const WindowUnavailable& e){
                if(sessions.size()==1&&!managed)throw;
                current.route.invalidate();
                retryWindow[pick]=now()+std::min(5.,.65*++interruptions[pick]);
                if(interruptions[pick]==1||interruptions[pick]%6==0)
                    current.report(string(e.what())+" · пропускаю только это окно");
            }
            // Age from completion, while reporting full start-to-start gaps separately.
            completed[pick]=now();transient=0;
        }
        }catch(const FocusLost& e){
            // The input call has unwound (including button release). Never replay it.
            // Keep the sessions and purchase proofs alive, discard old screen decisions.
            if(managed){
                // Lost focus is not a lost route. Invalidate only decisions
                // derived from frames predating the focus transition.
                if(!lastPause||now()-lastPause>8){
                    lastPause=now();log(0,"RAM · ожидаю фокус выбранного Roblox");
                }
                {std::lock_guard lock(guard);std::fill(mail.begin(),mail.end(),Signal{});}
                std::fill(signals.begin(),signals.end(),Signal{});
                io.wait(140);continue;
            }
            log(0,string("Пауза ввода · ")+e.what()+" · вернитесь в выбранное окно Roblox");
            if(!io.awaitFocus()){
                log(0,"Нет доступных окон Roblox");return;
            }
            if(stop)return;
            double resumed=now();
            {
                std::lock_guard lock(guard);
                std::fill(mail.begin(),mail.end(),Signal{});
            }
            std::fill(signals.begin(),signals.end(),Signal{});
            std::fill(completed.begin(),completed.end(),resumed);
            std::fill(retryWindow.begin(),retryWindow.end(),0.);
            std::fill(visited.begin(),visited.end(),0.);
            for(auto& c:sessions){
                c.route.invalidate();c.next=0;
                if(c.receipt)c.receiptDeadline=std::max(c.receiptDeadline,resumed+.6);
            }
            log(0,"Фокус восстановлен · заново проверяю все окна");
        }catch(const cv::Exception&){
            if(stop||transient>=3)throw;
            retryPass();
        }catch(const std::system_error&){
            if(stop||transient>=3)throw;
            retryPass();
        }
    }
}

#include "session_tests.inc"
} // namespace wp
