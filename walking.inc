#pragma once
#include "pilot.hpp"
#include "lobby_popup.hpp"
#include <fstream>
#include <sstream>
#include <QSaveFile>
#include "disconnect.inc"
namespace wp {
namespace lobby {
enum Scene {unknown,spawn,plaza,holiday,room,snow,hall,lift,inside};
enum Cue {none,avoid,approach,entrance,wrongPad};
struct Landmark {int scene=unknown,x=-1;P start{};double error=0;int width=0,side=0;Cue cue=none;int foot=0;};
inline Mat normalize(const Mat& f){
    Mat m;cv::resize(f,m,{400,300},0,0,cv::INTER_LINEAR);return m;
}
inline bool hud(const Mat& m){
    // Separate lobby HUD from the deck, match speed, desktop and loading screens.
    int yellow=0,green=0,blue=0,gold=0,tag=0;
    for(int y=40;y<210;y++)for(int x=3;x<39;x++){
        auto c=m.at<B>(y,x);
        yellow+=c[2]>175&&c[1]>148&&c[0]<125;
        green+=c[1]>144&&c[2]<123&&c[0]<148;
        blue+=c[0]>108&&c[0]>c[2]+10;
    }
    for(int y=107;y<210;y++)for(int x=361;x<398;x++){
        auto c=m.at<B>(y,x);
        gold+=c[2]>170&&c[1]>127&&c[0]<128;
    }
    for(int y=1;y<33;y++)for(int x=278;x<397;x++){
        auto c=m.at<B>(y,x);tag+=c[1]>116&&c[1]>c[0]+38&&c[1]>c[2]+15;
    }
    if(yellow>30&&green>6&&blue>25&&gold>18&&tag>22)return true;
    // The left arrows may be behind chat, and the gift animates. Require
    // separate evidence of lobby currency, deck and the other sidebar.
    if(tag<=22||(!(yellow>30&&blue>25)&&gold<=18))return false;
    int coin=0,plate=0,deck=0,ink=0;
    for(int y=274;y<298;y++)for(int x=332;x<398;x++){
        auto c=m.at<B>(y,x);
        coin+=x>=378&&c[2]>175&&c[1]>120&&c[0]<105;
        plate+=x<378&&peak(c)<50;
        ink+=x<378&&low(c)>140;
    }
    for(int y=248;y<273;y++)for(int x=133;x<267;x++)deck+=peak(m.at<B>(y,x))<55;
    return coin>=12&&plate>240&&ink>=3&&deck>950;
}
// Desktop scoreboard. Only return the X when both People and Wins
// headings and the two thin diagonals on a dark header agree.
inline P scoreboard(const Mat& f){
    if(f.cols<640||f.rows<380)return {};
    int left=f.cols-236;
    for(int y=69;y<=77;y++)for(int x=left-3;x<=left+3;x++){
        auto lit=[&](int a,int b){auto v=f.at<B>(b,a);return low(v)>118&&peak(v)-low(v)<54;};
        if(!lit(x,y))continue;
        int n=0,clear=0;
        for(int i:{-4,-3,-2,2,3,4}){
            n+=lit(x+i,y+i)+lit(x+i,y-i);
            clear+=peak(f.at<B>(y,x+i))<105;
        }
        if(n<9||clear<5)continue;
        auto heading=[&](int a,int b){
            int text=0,dark=0;
            for(int j=y+11;j<y+22;j++)for(int i=x+a;i<x+b;i++){
                text+=lit(i,j);dark+=peak(f.at<B>(j,i))<112;
            }
            return text>=26&&text<=135&&dark>(b-a)*7;
        };
        if(heading(3,47)&&heading(166,201))return {cvRound(x*320./f.cols),cvRound(y*180./f.rows)};
    }
    return {};
}
inline P startButton(const Mat& m){
    for(int y=199;y<270;y++){
        int g=0,r=0;
        for(int x=153;x<247;x++){
            B c=m.at<B>(y,x);
            if(x<200)g+=c[1]>117&&c[1]>c[2]+22&&c[1]>c[0]+50;
            else r+=c[2]>115&&c[2]>c[1]+50&&c[2]>c[0]+28;

        }
        if(g<16||r<16)continue;
        for(int j=y+12;j<=std::min(281,y+29);j++){
            int lowerG=0,lowerR=0,letters=0,black=0;
            for(int x=154;x<246;x++){
                B c=m.at<B>(j,x);
                if(x<200)lowerG+=c[1]>115&&c[1]>c[2]+18&&c[1]>c[0]+48;
                else lowerR+=c[2]>106&&c[2]>c[1]+46&&c[2]>c[0]+25;
            }
            if(lowerG<17||lowerR<17)continue;
            for(int sy=y+3;sy<j-2;sy++)for(int sx=164;sx<193;sx++){
                B c=m.at<B>(sy,sx);letters+=c[1]>120&&c[1]>c[0]+40;black+=peak(c)<68;
            }
            if(black>95&&letters>4)return {142,cvRound((j+y)*.30)};
        }
    }
    return {};
}
// Per-cell colour and floor texture occupancy. No player names, chat or raw frames.
inline string describe(const Mat& m){
    string out;
    for(int row=0;row<5;row++)for(int col=0;col<8;col++){
        int v[7]={};
        for(int y=32+row*40;y<72+row*40;y+=2)for(int x=40+col*40;x<80+col*40;x+=2){
            B p=m.at<B>(y,x);int b=p[0],g=p[1],r=p[2];
            if(peak(p)<42)v[0]++;
            else if(low(p)>145)v[1]++;
            else if(r>153&&g>95&&b<88&&r>g)v[2]++;
            else if(r>108&&r>g*1.6&&r>b*1.2)v[3]++;
            else if(b>118&&g>81&&b>r*1.45)v[4]++;
            else if(r>64&&r>b+17)v[5]++;
            else v[6]++;
        }
        for(int n:v)out+=char('A'+std::min(20,(n+10)/20));
    }
    return out;
}
inline double delta(const string& a,const string& b){
    if(a.size()!=280||b.size()!=a.size())return 100.;
    int sum=0;
    for(size_t i=0;i<a.size();i++)sum+=std::abs(a[i]-b[i]);
    return sum/16.;
}
struct Example{int scene;string desc;};
inline const vector<Example> seeds={
#include "walk_seed.inc"
};
inline Landmark locate(const Mat& m,const string& desc){
    Landmark out;out.error=100;
    for(auto& row:seeds){
        double d=delta(row.desc,desc);
        if(d<out.error){out.error=d;out.scene=row.scene;}
    }
    if(out.error>43)out.scene=unknown;
    out.start=startButton(m);
    return out;
}

inline int yellowArch(const Mat& m,int& width){
    Mat gold(150,400,CV_8U,cv::Scalar::all(0));
    for(int y=23;y<149;y++)for(int x=23;x<377;x++){
        B c=m.at<B>(y,x);
        gold.at<uchar>(y,x)=c[2]>150&&c[1]>94&&c[2]-c[1]<92&&c[0]<83&&c[1]>c[0]+63?255:0;
    }
    cv::morphologyEx(gold,gold,cv::MORPH_CLOSE,cv::getStructuringElement(cv::MORPH_RECT,{7,5}));
    Mat labels,stats,centres;int n=cv::connectedComponentsWithStats(gold,labels,stats,centres);
    int best=0,goal=-1;
    for(int i=1;i<n;i++){
        auto v=stats.ptr<int>(i);
        if(v[4]<350||v[2]<43||v[3]<19||v[1]>103||v[4]<=best)continue;
        int blue=0;
        for(int y=v[1];y<std::min(145,v[1]+v[3]);y++)for(int x=v[0];x<v[0]+v[2];x++){
            auto c=m.at<B>(y,x);
            blue+=c[0]>156&&c[1]>97&&c[2]<107&&c[0]>c[1]+15;
        }
        if(blue<5&&v[2]<135)continue;
        width=v[2];goal=v[0]+width/2;best=v[4];
    }
    return goal;
}
inline bool outdoors(const Mat& m){
    int snowPixels=0;
    for(int y=135;y<238;y+=2)for(int x=38;x<362;x+=2){
        B c=m.at<B>(y,x);
        snowPixels+=c[2]>167&&c[1]>145&&c[0]>116&&c[2]>c[0]+12&&c[2]-c[1]<44;
    }
    return snowPixels>1060;
}
// Near the side of the Christmas steps the white floor disappears.
// Look for the wooden tread with a dark vertical drop underneath it and
// a striped post above. A low angle can hide the opposite post entirely.
#include "winter_sign.inc"
inline int stairSide(const Mat& m){
    auto wood=[](B p){return p[2]>=55&&p[2]<146&&p[1]>=32&&p[2]>p[1]+9&&
        p[1]>p[0]+5&&p[2]-p[0]<72;};
    auto face=[](B p){return peak(p)<58&&p[2]>=p[0]+4;};
    int best=0,side=0;
    for(int dir:{-1,1}){
        auto at=[&](int x,int y){return m.at<B>(y,dir<0?x:399-x);};
        int red=0,white=0,blue=0,edge=0;
        for(int y=16;y<112;y+=2)for(int x=70;x<200;x+=2){
            B c=at(x,y);
            red+=c[2]>140&&c[2]>c[0]+82&&c[2]>c[1]+76;
            white+=low(c)>127&&peak(c)-low(c)<73;
        }
        if(red<100||white<70)continue;
        int previous=-1,run=0;
        for(int x=46;x<158;x+=2){
            int row=-1;
            for(int y=115;y<=199;y+=2){
                if(!wood(at(x,y-8))||!wood(at(x,y-18))||
                   !face(at(x,y+7))||!face(at(x,y+22))||!face(at(x,y+34)))continue;
                row=y;break;
            }
            run=row<0?0:previous>0&&std::abs(row-previous)<=6?run+1:1;
            previous=row;edge=std::max(edge,run);
            for(int y=104;y<218;y+=3){
                B c=at(x,y);
                blue+=c[0]>125&&c[1]>89&&c[0]>c[2]+53;
            }
        }
        if(blue<22&&edge>=22&&edge>best){best=edge;side=dir;}
    }
    return side;
}
inline int staircase(const Mat& m,int* width=nullptr){
    // A red/white doorway with a dark opening and wooden stairs below it.
    // Even a well centered arch is forbidden if it has a blue queue pad.
    // Bound the red samples of each post by a prefix sum over the full
    // columns. For d>=9 all 15 sampled rows are distinct, so a failed
    // bound cannot discard any arch accepted by the exact test below.
    Mat sums(185,m.cols,CV_8U);
    sums.row(0).setTo(0);
    for(int y=0;y<184;++y){
        const auto* src=m.ptr<B>(y);
        auto* out=sums.ptr<unsigned char>(y+1);
        auto* prev=sums.ptr<unsigned char>(y);
        for(int x=0;x<m.cols;++x){
            auto c=src[x];
            out[x]=prev[x]+(c[2]>118&&c[2]>c[1]+62&&c[2]>c[0]+59);
        }
    }
    int best=-1,score=0;
    for(int d=9;d<=58;d+=2)for(int x=32+d;x<370-d;x+=3)
    for(int y=std::max(40,2*d);y<184&&y+d<245;y+=3){
        if(peak(m.at<B>(y-d,x))>100)continue;
        const auto *hi=sums.ptr<unsigned char>(y),*lo=sums.ptr<unsigned char>(y-2*d);
        auto redCount=[&](int cx){
            int k=std::max(1,d/10);
            return hi[cx]-lo[cx]+hi[cx+k]-lo[cx+k]+hi[cx-k]-lo[cx-k];
        };
        if(redCount(x-d)<7||redCount(x+d)<7)continue;
        int red[2]={},white[2]={},dark=0,wood=0,blue=0;
        for(int i=0;i<15;i++){
            int row=y-2*d+i*2*d/15;
            for(int j=-1;j<=1;j++){
                for(int s=0;s<2;s++){
                    auto c=m.at<B>(row,x+(s?d:-d)+j*std::max(1,d/10));
                    red[s]+=c[2]>118&&c[2]>c[1]+62&&c[2]>c[0]+59;
                    white[s]+=low(c)>120;
                }
                dark+=peak(m.at<B>(row,x+j*d/3))<115;
                B c=m.at<B>(y+i*d/15,x+j*d/2);
                wood+=c[2]>48&&c[2]<161&&c[2]+6>=c[0]&&c[1]<124;
                blue+=c[0]>106&&c[0]>c[2]+38&&c[1]>81;
            }
        }
        // Reject non-doors before sampling the entire floor below every
        // possible arch. The wide scan can only increase the blue count.
        if(blue>4||wood<23||dark<27||std::min(red[0],red[1])<7||std::min(white[0],white[1])<4)continue;
        for(int j=y;j<std::min(235,y+3*d);j+=2)for(int dx=-d;dx<=d;dx+=2){
            B c=m.at<B>(j,x+dx);
            blue+=c[0]>116&&c[0]>c[2]+46&&c[1]>106;
        }
        if(blue>4)continue;
        // Reject narrow false matches on fence posts and the rims of queue pads.
        int tread=0,queue=0;
        for(int j=y;j<std::min(242,y+2*d);j+=2)for(int dx=-d;dx<=d;dx+=2){
            auto c=m.at<B>(j,x+dx);
            tread+=c[2]>=44&&c[2]<160&&c[2]+6>=c[0]&&c[1]<123;
            queue+=c[0]>144&&c[1]>126&&c[0]>c[2]+25;
        }
        if(tread<d*d*2/5||queue>d*d/18)continue;
        // Wide steps extend past both jambs. A thin fence does not.
        int support=0,rich=0;
        for(int j=y+3;j<std::min(237,y+2*d);j+=2)for(int dx=-d*3/2;dx<=d*3/2;dx+=2){
            auto c=m.at<B>(j,x+dx);
            rich+=c[2]>=44&&c[2]<150&&c[2]>c[0]+12&&c[2]>c[1]+6&&c[1]<123;
            support+=c[2]>=44&&c[2]<150&&c[2]+6>=c[0]&&c[2]+3>=c[1]&&c[1]<123&&c[2]<c[1]+55;
        }
        if(support<d*d/2)continue;
        // Grey steps at a distance require a striped lintel joining the posts.
        // Two unrelated candy canes can otherwise frame a gap between huts.
        if(d<=18||rich<d*d/2){
            int crest=0;
            for(int col=x-d/2;col<=x+d/2;++col){
                bool stripe=false;
                for(int row=std::max(0,y-3*d-5);row<y-d;row++){
                    auto c=m.at<B>(row,col);
                    if((c[2]>130&&c[2]>c[1]+58&&c[2]>c[0]+55)||low(c)>160){stripe=true;break;}
                }
                crest+=stripe;
            }
            if(crest*4<3*d)continue;
        }
        int quality=wood+dark+std::min(red[0],red[1])+std::min(white[0],white[1]);
        if(quality>score){best=x;score=quality;if(width)*width=d*2;}
    }
    return best;
}
inline int holidaySign(const Mat& m,int lowX){
    // The Christmas Lobby entrance has a striped cane on the left,
    // a dark doorway and blue text or a blue door leaf. Blue alone is ambiguous.
    int best=0,target=-1;
    for(int x=std::max(54,lowX);x<332;x+=4)for(int d:{18,26,38,53,76,96}){
        if(x-d<14)continue;
        int red=0,white=0,blue=0,dark=0,first=160,last=0;
        for(int y=12;y<145;y+=2)for(int dx=-8;dx<=8;dx+=2){
            B c=m.at<B>(y,x-d+dx);
            if(c[2]>145&&c[2]>c[1]+82&&c[2]>c[0]+65){red++;first=std::min(first,y);last=y;}
            white+=low(c)>158;
            dark+=peak(m.at<B>(y,x+dx))<46;
            B a=m.at<B>(y,x+dx);
            blue+=a[0]>153&&a[1]>79&&a[2]<89&&a[0]>a[1]+24;
            if(x+d+dx<398){
                a=m.at<B>(y,x+d+dx);
                blue+=a[0]>153&&a[1]>79&&a[2]<89&&a[0]>a[1]+24;
            }
        }
        if(last-first<18||red<10||white<9||dark<105||blue<12)continue;
        int label=0,leaf=0,opening=0;
        for(int y=16;y<123;y++)for(int j=-10;j<=10;j++){
            auto c=m.at<B>(y,x+j);
            auto ink=[](B p){return p[0]>167&&p[1]>88&&p[2]<72&&p[0]>p[1]+35;};
            label+=y<91&&ink(c);
            opening+=y>53&&peak(c)<39;
            if(x+d+j<390)leaf+=ink(m.at<B>(y,x+d+j));
        }
        if(opening<352||(label<34&&leaf<210))continue;
        int q=std::min(red,80)+std::min(white,75)+dark/3+std::min(blue,95);
        if(q>best){best=q;target=x;}
    }
    return target;
}
inline int striped(const Mat& m){
    // Pair red and white vertical stripes around a dark opening with a cyan pad.
    int best=0,target=-1;
    for(int x=57;x<=343;x+=5)for(int w=16;w<=88;w+=6){
        if(x-w<16||x+w>=384)continue;
        int left=0,right=0,light=0,dark=0,cyan=0;
        for(int y=30;y<158;y+=2)for(int d=-4;d<=4;d+=2){
            auto a=m.at<B>(y,x-w+d),b=m.at<B>(y,x+w+d);
            auto red=[](B p){return p[2]>129&&p[2]>p[0]+80&&p[2]>p[1]+76;};
            left+=red(a);right+=red(b);
            light+=(low(a)>125)+(low(b)>125);
            dark+=peak(m.at<B>(y,x+d))<43;
            B c=m.at<B>(y+60,x+d*3);cyan+=c[0]>115&&c[1]>87&&c[2]+53<c[0];
        }
        if(left<17||right<17||light<18||dark<34)continue;
        int score=2*std::min(left,right)+light/4+dark/3+std::min(75,cyan)-std::abs(200-x)/3;
        if(score>best){best=score;target=x;}
    }
    return target;
}
// Close Christmas entrance: luminous blue door panel, lettering above,
 // dark opening on its left and a red cane beyond it.
inline int closeDoor(const Mat& m){
    auto blue=[](B p){return p[0]>190&&p[1]>94&&p[2]<55&&p[0]>p[1]+28;};
    for(int y=70;y<=215;y+=4)for(int x=70;x<362;x+=3){
        if(!blue(m.at<B>(y,x)))continue;
        int disk=0;
        for(int j=-7;j<=7;j++)for(int i=-4;i<=4;i++)disk+=blue(m.at<B>(y+j,x+i));
        if(disk<111)continue;
        int sign=0,red=0,dark=0;
        for(int j=std::max(9,y-126);j<y-25;j+=2)
            for(int i=std::max(20,x-84);i<x+18;i+=2)sign+=blue(m.at<B>(j,i));
        for(int j=y-17;j<y+31;j+=2)for(int i=std::max(16,x-145);i<x-14;i+=2){
            auto c=m.at<B>(j,i);
            red+=c[2]>150&&c[2]>c[1]+85&&c[2]>c[0]+75;
            dark+=i>x-46&&peak(c)<55;
        }
        if(sign>45&&red>12&&dark>104)return x-(y>150?48:20);
    }
    return -1;
}
struct WinterExample {int scene;Cue cue;int x;string view;};
inline bool recordedRoute(const string& view,Landmark& a){
    static const WinterExample examples[]={
#include "winter15.inc"
    };
    const WinterExample* best=nullptr;
    double score=18;
    for(const auto& e:examples){
        double d=delta(e.view,view);
        if(d<score){score=d;best=&e;}
    }
    if(!best)return false;
    a.scene=best->scene;a.cue=best->cue;a.x=best->x;a.error=score;
    return true;
}
// Detect the yellow/orange To Lobby portal, never the Play Here arch:
// a solid dark centre is required, not the chequered lobby floor.
inline bool returnGate(const Mat& m){
    for(int x=100;x<=300;x+=10)for(int w:{36,55,80,110}){
        if(x-w<16||x+w>=384)continue;
        int dark=0,gold=0,blue=0;
        for(int y=15;y<152;y+=3)for(int j=-12;j<=12;j+=3){
            auto c=m.at<B>(y,x+j);
            dark+=y>65&&peak(c)<42;
            blue+=y<86&&c[0]>130&&c[1]>75&&c[2]<55;
            for(int d:{-w,w}){
                c=m.at<B>(y,x+d+j);
                gold+=c[2]>153&&c[1]>72&&c[1]<231&&c[0]<61&&c[2]>c[1]+16;
            }
        }
        if(dark>154&&gold>184&&blue>8)return true;
    }
    return false;
}
// Use the path on the side of the tree facing the open snow. Avoid
// neutral shop pads and do not walk blindly towards the tree itself.
inline int winterPath(const Mat& m){
    int green=0,sum=0;
    for(int y=24;y<146;y+=2)for(int x=44;x<356;x+=2){
        B c=m.at<B>(y,x);
        if(c[1]>88&&c[1]>c[0]+34&&c[1]>c[2]+38){green++;sum+=x;}
    }
    if(green<310)return -1;
    int tree=sum/green,goal=-1,score=0;
    for(int x=65;x<=335;x+=10){
        if(std::abs(x-tree)<56)continue;
        int planks=0,snowCount=0,cyan=0;
        for(int y=108;y<208;y+=2)for(int j=-24;j<=24;j+=2){
            auto c=m.at<B>(y,x+j);
            planks+=c[2]>95&&c[2]<200&&c[2]>c[1]+17&&c[1]>c[0]+12;
            snowCount+=c[2]>201&&c[1]>180&&c[0]>148;
            cyan+=c[0]>157&&c[0]>c[2]+40&&c[1]>125;
        }
        if(snowCount>490&&cyan<10&&planks>42&&planks>score){goal=x;score=planks;}
    }
    return goal;
}
// A black doorway and a yellow arch can coexist in the main lobby.
// Require repeated navy/white tile changes in several rows outside the HUD.
inline bool mainFloor(const Mat& m){
    int rows=0;
    for(int y=108;y<235;y+=5){
        int last=0,changes=0;
        for(int x=36;x<365;x+=3){
            B c=m.at<B>(y,x);
            int tone=low(c)>173&&c[0]+10>c[2]?1:
                c[0]>c[2]+13&&c[0]<142&&c[2]<71?-1:0;
            if(!tone)continue;
            changes+=last&&last!=tone;last=tone;
        }
        if(changes>=4&&++rows>=7)return true;
    }
    return false;
}
inline Landmark inspectLobby(const Mat& m,const string& desc,bool endless){
    auto out=locate(m,desc);
    const bool main=endless&&!out.start.x&&mainFloor(m);
    if(main){
        out.scene=plaza;out.x=-1;
        Landmark ref;
        if(recordedRoute(desc,ref)&&ref.scene==holiday&&ref.cue==entrance)return ref;
    }
    if(endless&&!main&&!out.start.x){
        if(recordedRoute(desc,out))return out;
        if(returnGate(m)){
            out.scene=outdoors(m)?snow:room;out.cue=avoid;out.x=-1;return out;
        }
    }
    if(endless&&!main&&!out.start.x){
        int side=stairSide(m);
        if(side){
            out.scene=snow;out.side=side;out.x=200+side*96;
            return out;
        }
    }
    if(endless&&!main&&outdoors(m)){
        out.scene=snow;
        if(!out.start.x){
            out.x=staircase(m,&out.width);
            if(out.x<0){
                out.x=winterPath(m);
                if(out.x>=0)out.cue=approach;
            }
        }
        return out;
    }
    if(endless&&!out.start.x){
        int door=closeDoor(m);
        if(door>=0){out.scene=holiday;out.x=door;out.width=-1;return out;}
    }
    if(out.start.x||out.scene==inside)return out;
    int arch=yellowArch(m,out.width);
    if(endless&&out.scene!=room){
        int sign=holidaySign(m,arch<0?54:arch+out.width/2);
        // From the tables, Christmas Lobby is directly to the right of Play Here.
        // Look for its blue lettering above the dark door with cane and tree.
        int rewards=0;
        for(int y=40;y<173;y+=2)for(int x=133;x<267;x+=2){
            auto c=m.at<B>(y,x);
            rewards+=c[0]>151&&c[2]>85&&c[1]<86&&c[0]>c[2]+38;
        }
        if(arch>=0&&out.width>=36&&rewards<50){
            for(int x=arch+out.width/2+6;x<356;x+=3){
                int blue=0,red=0,green=0,dark=0;
                for(int y=34;y<155;y+=2)for(int j=-12;j<=12;j+=2){
                    auto c=m.at<B>(y,x+j);
                    blue+=y<103&&c[0]>155&&c[1]>82&&c[2]<85&&c[0]>c[1]+24;
                    dark+=y>62&&peak(c)<55;
                    auto edge=m.at<B>(y,x+j-13);
                    red+=edge[2]>142&&edge[2]>edge[1]+72&&edge[2]>edge[0]+60;
                    green+=edge[1]>75&&edge[1]>edge[0]+22&&edge[1]>edge[2]+28;
                }
                if(blue>=13&&dark>=52&&red>=3&&green>=3){sign=x+5;break;}
            }
        }
        if(sign>=0){out.scene=holiday;out.x=sign;return out;}
        out.scene=plaza;
        out.x=-1;
        return out;
    }
    if(out.scene==room||out.scene==snow){
        out.x=striped(m);
        if(out.x<0&&out.error<24)out.x=out.scene==snow?213:200;
        return out;
    }
    if(out.scene==lift){out.x=196;return out;}
    if(out.scene==hall){
        // Cross the arch before turning left. From the threshold both sides
        // of the yellow arch can still be visible on screen.
        out.x=out.width>205?200:87;return out;
    }
    if(out.scene==holiday&&!endless&&arch<0){out.x=40;return out;}
    if(out.scene==holiday||out.scene==plaza||out.scene==spawn||out.scene==unknown){
        if(arch>=0){
            out.scene=plaza;
            out.x=arch;
        }
    }
    return out;
}
// Two independent observations are required to change location.
// A red present on a timber staircase is the Summon booth, not the
// striped door. Require the central vertical ribbon and the matching
// red panels at several heights, plus a cyan pad or the outlined label.
inline int summonSide(const Mat& m){
    if(m.empty()||!outdoors(m))return 0;
    int cyan=0,outline=0;
    for(int y=110;y<268;y+=2)for(int x=32;x<368;x+=2){
        B c=m.at<B>(y,x);
        cyan+=c[0]>167&&c[1]>148&&c[2]+65<c[0];
        outline+=c[0]>175&&c[2]>85&&c[1]+40<c[0]&&c[1]+24<c[2];
    }
    if(cyan<48&&outline<35)return 0;
    for(int x=60;x<=340;x+=2)for(int d:{7,12,18,26,34}){
        int streak=0;
        for(int y=37;y<191;y+=2){
            B c=m.at<B>(y,x);
            auto red=[](B p){return p[2]>138&&p[2]>p[1]+95&&p[2]>p[0]+82;};
            bool row=c[1]>93&&c[1]>c[2]+55&&c[1]>c[0]+50&&
                red(m.at<B>(y,x-d))&&red(m.at<B>(y,x+d));
            streak=row?streak+1:0;
            if(streak>=8)return x<200?-1:1;
        }
    }
    return 0;
}
// The same striped portals appear outdoors and in the final room. Require
// multiple independent openings, striped columns on BOTH sides and a lit pad.
// An isolated striped stairway or the blue ring at a shop is not a queue.
struct DoorRow {
    int count=0,x=-1,y=0,width=0,pad=-1;
};
inline DoorRow queueDoors(const Mat& m){
    DoorRow row;
    if(m.cols!=400||m.rows!=300)return row;
    auto opening=[](B p){return p[2]>=10&&p[2]<55&&p[1]>p[2]+2&&
        p[0]>p[1]+2&&p[0]<84&&p[0]-p[2]<35;};
    vector<int> found;
    for(int y=64;y<=172;y+=4){
        for(int x=32;x<368;){
            if(!opening(m.at<B>(y,x))){++x;continue;}
            int l=x;
            while(x<368&&opening(m.at<B>(y,x)))++x;
            int w=x-l,c=l+w/2;
            if(w<10||w>52||!opening(m.at<B>(y+6,c))||!opening(m.at<B>(y-5,c)))continue;
            if(std::any_of(found.begin(),found.end(),[&](int a){return std::abs(c-a)<std::max(24,w);}))continue;
            auto stripe=[&](int base,int dir){
                int red=0,cream=0;
                for(int u=2;u<=std::min(12,w/2+2);u+=2)for(int v=-16;v<=17;v+=2){
                    auto b=m.at<B>(y+v,base+u*dir);
                    red+=b[2]>139&&b[2]>b[1]+69&&b[2]>b[0]+63;
                    cream+=b[0]>107&&b[1]>135&&b[2]>149&&b[2]>=b[0];
                }
                return red>=5&&cream>=5;
            };
            if(!stripe(l,-1)||!stripe(x,1))continue;
            int best=0,foot=0,pad=c;
            for(int v=y+7;v<=std::min(230,y+3*w+10);v+=2){
                int n=0,sum=0;
                for(int u=std::max(22,c-w);u<=std::min(378,c+w);u++){
                    auto b=m.at<B>(v,u);
                    if(b[0]>130&&b[1]>95&&b[0]>b[2]+32&&b[1]>b[2]+20){n++;sum+=u;}
                }
                if(n>best){best=n;foot=v;pad=sum/n;}
            }
            if(best<std::max(7,w/3))continue;
            found.push_back(c);++row.count;
            if(row.x<0||std::abs(c-200)<std::abs(row.x-200)){
                row.x=c;row.y=foot;row.width=w;row.pad=pad;
            }
        }
    }
    return row;
}
inline int floorZone(const Mat& m){
    if(mainFloor(m))return plaza;
    if(outdoors(m))return snow;
    int wood=0;
    for(int y=165;y<232;y+=3)for(int x=50;x<350;x+=3){
        B c=m.at<B>(y,x);
        wood+=c[2]>24&&c[2]<130&&c[2]>c[0]+11&&c[2]>c[1]+5&&c[1]>c[0]+2;
    }
    // A counter or another avatar can hide most of the wood.
    return (wood>1140||(wood>230&&queueDoors(m).count>=2))?room:unknown;
}
enum class QueueDecision { wait, leave, start, wrongMode };

// A teleport may finish between visits. A saved zone or the nearest seed
// alone cannot identify the lift when the live floor says otherwise.
inline bool endlessLift(const Mat& frame){
    static const string refs[]={"BMAAAFCAQAAABDBDABANCJEAGAAAUAAAAAAMEAEAAAAEAHAJABAAAAHMBKCAAHBASAAABBBEACAKDKEBEABASABAABAMDAEAAAAEAEALBIAAAAHFFAAAAJFCABBAMFCBACAJGHEBGACBQABCABALEAFABAADADANBBAAAAEPBAAAAGNDAAAABPHAAADEGHAADEEBLBAAECCGCAFECCDBABAMDDAAAADODBBAAELKBAAABILAAAEAFQBAAABBMBABADDFAAAFAKEAAAAAQAAACAHM","ARAAAACCGAAAIEAHAHAECSBABAAAUAAAAAAJHADAAABBADALDDAAAABRBQAAAADCIAAAGEAGAHAFCQBBBABAUAAAAAAIEAHABACCBAANDLAAAAAJCAEBANBGAABAEJCFAFADFOBADACARABBABAGGAGABADAAAAIIMAAAAAICAABAMGJAAAAFGADAEALCNBADADASAABABAEEAGAFBEAAAAJIGAAAAHHDAAAADOJAAAACKNAACACDJAABEDDJAABHBCIBACFCCIAAAAEICAAAAIJ"};
    auto v=describe(frame);
    return std::min(delta(v,refs[0]),delta(v,refs[1]))<23;
}
inline QueueDecision queueDecision(const Mat& first,const Mat& second,const Landmark& at,int zone,bool endless){
    if(!at.start.x||at.start!=startButton(first))return QueueDecision::wait;
    if(endless){
        bool yard=outdoors(first),nextYard=outdoors(second);
        if(yard!=nextYard)return QueueDecision::wait;
        if(yard)return QueueDecision::leave;
        if(mainFloor(first)||mainFloor(second))return QueueDecision::wait;
        if(zone!=room&&!(endlessLift(first)&&endlessLift(second)))return QueueDecision::wait;
    }
    if(at.scene==inside&&at.error<30){
        int dim=0;
        for(int y=40;y<140;y+=2)for(int x=50;x<350;x+=2)dim+=peak(second.at<B>(y,x))<45;
        if((dim>6150)==endless)return QueueDecision::wrongMode;
    }
    return QueueDecision::start;
}
inline bool orangeGate(const Mat& m){
    int orange=0;
    for(int y=31;y<152;y+=3)for(int x=50;x<350;x+=3){
        B c=m.at<B>(y,x);
        orange+=c[2]>114&&c[2]>c[1]+50&&c[1]>c[0]+21&&c[0]<73;
    }
    return orange>670;
}
// Follow the centres of separated brown planks bounded by bright snow.
inline int plankPath(const Mat& m){
    int sum=0,count=0,previous=-12;
    for(int y=96;y<=228;y+=2){
        int best=0,mid=0,run=0;
        for(int x=51;x<350;++x){
            auto c=m.at<B>(y,x);
            run=c[2]>100&&c[2]<206&&c[2]>c[1]+14&&c[1]>c[0]+10?run+1:0;
            if(run<12||run>84||run<=best)continue;
            int center=x-run/2;
            auto upper=m.at<B>(y-9,center),lower=m.at<B>(y+10,center);
            if(upper[2]>207&&lower[2]>207&&upper[1]>176&&lower[1]>176){
                best=run;mid=center;
            }
        }
        if(best&&y-previous>=9){previous=y;sum+=mid;++count;}
    }
    return count>=2?sum/count:-1;
}
// A small nearest-prototype classifier trained on labelled strips of the
// recorded route. Distances are mean absolute errors, not probabilities.
struct LandmarkModel{
    enum Label{other,stairs,ordinary,tree,back};
    struct Prototype{int label;unsigned char rgb[96];};
    int x[5]={},cost[5]={999,999,999,999,999};
    explicit LandmarkModel(const Mat& m){
        static constexpr Prototype model[]={
#include "landmarks18.inc"
        };
        for(int center=48;center<=352;center+=6){
            int features[96],i=0;
            for(int y=16;y<208;y+=24)for(int col=center-48;col<center+48;col+=24){
                int sum[3]={};
                for(int v=y;v<y+24;v+=4)for(int u=col;u<col+24;u+=4){
                    auto c=m.at<B>(v,u);
                    for(int j=0;j<3;j++)sum[j]+=c[j];
                }
                for(int n:sum)features[i++]=n/36;
            }
            for(const auto& p:model){
                int d=0;
                for(int j=0;j<96;j++)d+=std::abs(features[j]-p.rgb[j]);
                if(d/96<cost[p.label]){cost[p.label]=d/96;x[p.label]=center;}
            }
        }
    }
    bool seen(Label label)const{return cost[label]<=(label==stairs?17:label==ordinary?20:16);}
};
// A bounded visual memory shared by windows on the navigation thread.
// Each edge contains the observed frame descriptor before and after a move.
// Only verified transitions publish a route. Repeated failures veto a move.
struct Tracks {
    struct Edge {int zone,mask,ms;string from,to;};
    struct Example {int label;string view;};
    vector<vector<Edge>> paths;
    vector<Example> examples;
    vector<Edge> failures;
    bool changed=false;
    static bool valid(const string& s){return s.size()==280&&s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTU")==string::npos;}
    static bool legal(int mask){return mask==1||mask==2||mask==8||mask==3||mask==9||mask==64||mask==128;}
    void teach(int label,const string& v){
        if(!valid(v))return;
        for(auto& e:examples)if(delta(v,e.view)<4){e.label=label;changed=true;return;}
        if(examples.size()>=96)examples.erase(examples.begin());
        examples.push_back({label,v});changed=true;
    }
    int classify(const string& v)const{
        int label=0;double best=11,second=100;
        for(auto& e:examples){
            double d=delta(v,e.view);
            if(d<best){if(label!=e.label)second=best;best=d;label=e.label;}
            else if(label!=e.label)second=std::min(second,d);
        }
        return second-best>=2?label:0;
    }
    void fail(Edge e){
        if(!legal(e.mask)||!valid(e.from))return;
        if(failures.size()>=64)failures.erase(failures.begin());
        failures.push_back(e);changed=true;
    }
    bool blocked(int zone,int mask,const string& v)const{
        int hits=0;
        for(auto& f:failures)if(f.zone==zone&&f.mask==mask&&delta(f.from,v)<9&&++hits>=2)return true;
        return false;
    }
    void publish(const vector<Edge>& trail){
        if(trail.empty())return;
        if(paths.size()>=16)paths.erase(paths.begin());
        paths.push_back(trail);changed=true;
        for(auto& e:trail)failures.erase(std::remove_if(failures.begin(),failures.end(),[&](const Edge& f){
            return e.zone==f.zone&&e.mask==f.mask&&delta(e.from,f.from)<9;
        }),failures.end());
    }
    const Edge* suggestion(int zone,const string& view,const string& previous)const{
        double best=10;const Edge* pick=nullptr;
        for(auto& path:paths)for(size_t i=0;i<path.size();++i){
            auto& e=path[i];if(e.zone!=zone)continue;
            double d=delta(view,e.from);
            if(d>=12)continue;
            if(i&&delta(previous,path[i-1].from)<10)d-=3;
            if(d<best&&!blocked(zone,e.mask,view)){best=d;pick=&e;}
        }
        return pick;
    }
    void load(const std::filesystem::path& file){
        std::ifstream in(file);int type,z,k,ms,n;string v;
        for(int i=0;i<180&&in>>type;++i){
            if(type==1&&in>>z>>v&&valid(v)&&(z==1||z==2))teach(z,v);
            else if(type==2&&in>>z>>k>>v)fail({z,k,0,v,{}});
            else if(type==3&&in>>n&&n>0&&n<=12){
                vector<Edge> path;
                for(int j=0;j<n;++j){
                    string to;
                    if(!(in>>z>>k>>ms>>v>>to)||!legal(k)||ms<20||ms>320||!valid(v)||!valid(to))return;
                    path.push_back({z,k,ms,v,to});
                }
                publish(path);
            }else break;
        }
        changed=false;
    }
    bool save(const std::filesystem::path& file){
        if(!changed)return true;
        std::ostringstream s;
        for(auto& e:examples)s<<"1 "<<e.label<<" "<<e.view<<"\n";
        for(auto& p:paths){
            s<<"3 "<<p.size()<<"\n";
            for(auto& e:p)s<<e.zone<<" "<<e.mask<<" "<<e.ms<<" "<<e.from<<" "<<e.to<<"\n";
        }
        for(auto& e:failures)s<<"2 "<<e.zone<<" "<<e.mask<<" "<<e.from<<"\n";
        QSaveFile out(QString::fromStdWString(file.wstring()));auto b=s.str();
        if(!out.open(QIODevice::WriteOnly)||out.write(b.data(),b.size())!=qint64(b.size())||!out.commit())return false;
        changed=false;return true;
    }
};
#include "teacher.inc"
struct School{
    Demonstrations demos;
    Tracks tracks;
    // One small contextual bandit for steering speed and stride. Known landmarks
    // constrain the direction; locally learned rewards select short vs long steps.
    struct Score{int n=0;double sum=0;};
    std::map<int,std::array<Score,2>> rates;
    std::filesystem::path file;
    struct Passage{int stage,mask,ms,confidence;string view;};
    vector<Passage> passages;
    int match(int stage,const string& view)const{
        int best=-1;double limit=10;
        for(int i=0;i<int(passages.size());++i){
            auto& p=passages[i];if(p.stage!=stage)continue;
            double distance=delta(view,p.view);
            if(distance<limit){best=i;limit=distance;}
        }
        return best;
    }
    void remember(int stage,const string& view,int mask,int ms){
        if(view.size()!=280||(mask!=1&&mask!=64&&mask!=128)||ms<32||ms>230)return;
        int i=match(stage,view);
        if(i>=0){
            auto& p=passages[i];
            if(p.mask==mask){p.confidence=std::min(5,p.confidence+1);p.ms=ms;}
            else if(--p.confidence<=0)p={stage,mask,ms,1,view};
        }else{
            if(passages.size()>=128)passages.erase(passages.begin());
            passages.push_back({stage,mask,ms,1,view});
        }
        ++dirty;
    }
    int dirty=0;
    void load(const std::filesystem::path& p){
        file=p;tracks.load(p.parent_path()/"routes480.txt");
        std::ifstream pathIn(p.parent_path()/"lobby-passages-v2.txt");
        Passage h;
        while(passages.size()<128&&pathIn>>h.stage>>h.mask>>h.ms>>h.confidence>>h.view)
            if(h.view.size()==280&&h.ms>=32&&h.ms<=230&&h.confidence>0&&h.confidence<=5&&
               (h.mask==1||h.mask==64||h.mask==128))passages.push_back(h);
        std::ifstream in(p);int k,n,a;double v;
        while(in>>k>>a>>n>>v)if(k>=0&&k<4096&&a>=0&&a<2&&n>0&&n<=300&&std::abs(v)<=n)
            rates[k][a]={n,v};
    }
    int choose(int k,int fallback){
        auto& pair=rates[k];
        if(!pair[fallback].n)return fallback;
        auto u=[](Score s){return (s.sum+.35)/(1+s.n)+.42/std::sqrt(1.+s.n);};
        return u(pair[1])>u(pair[0]);
    }
    void update(int k,int action,double reward){
        auto& s=rates[k][action];if(s.n>=200){s.n=100;s.sum*=.5;}
        s.sum+=std::clamp(reward,-1.,1.);s.n++;dirty++;
    }
    bool save(){
        if(file.empty())return true;
        if(!tracks.save(file.parent_path()/"routes480.txt"))return false;
        if(!dirty)return true;
        std::ostringstream stream;
        for(auto& [key,values]:rates)for(int i=0;i<2;i++)if(auto v=values[i];v.n)
            stream<<key<<" "<<i<<" "<<v.n<<" "<<v.sum<<"\n";
        auto str=stream.str();QSaveFile out(QString::fromStdWString(file.wstring()));
        if(!out.open(QIODevice::WriteOnly)||out.write(str.data(),str.size())!=qint64(str.size())||!out.commit())return false;
        std::ostringstream paths;
        for(auto& h:passages)if(h.confidence>0)
            paths<<h.stage<<" "<<h.mask<<" "<<h.ms<<" "<<h.confidence<<" "<<h.view<<"\n";
        auto bytes=paths.str();
        QSaveFile records(QString::fromStdWString((file.parent_path()/"lobby-passages-v2.txt").wstring()));
        if(!records.open(QIODevice::WriteOnly)||records.write(bytes.data(),bytes.size())!=qint64(bytes.size())||!records.commit())return false;
        dirty=0;return true;
    }
    ~School(){save();}
};
// A landing pad projects to a shallow cyan strip. Reject blue ornaments,
// signs, and the outdoor queues even if they have the same colour.
inline Landmark landing(const Mat& m){
    Landmark best{room,-1};
    if(m.empty()||outdoors(m)||mainFloor(m)||returnGate(m)||orangeGate(m))return best;
    auto lit=[&](int x,int y){
        B c=m.at<B>(y,x);
        return c[0]>110&&c[1]>85&&c[0]>c[2]+55&&c[1]>c[2]+35;
    };
    int score=0;
    for(int y=89;y<230;y+=2){
        int left=0;
        for(int x=38;x<=362;++x){
            if(x<362&&lit(x,y)){if(!left)left=x;continue;}
            if(!left)continue;
            int w=x-left,c=left+w/2;left=0;
            if(w<21||w>155||y+w/2>=m.rows)continue;
            int high=0,near=0,dark=0;
            for(int j=-2;j<=2;j++){
                int u=c+j*w/6;
                high+=lit(u,y-w/2)+lit(u,y+w/2);
                near+=lit(u,y+2)+lit(u,y-2);
                dark+=peak(m.at<B>(y-w/2,u))<100;
            }
            int value=w*3-std::abs(c-200)/3;
            if(high<=1&&near>=4&&dark>=2&&value>score){
                score=value;best={room,c,{},0,w,0,entrance};
            }
        }
    }
    return best;
}

// The model is shared read-only. Tracking, local costs and route history
// live inside the Walker so observations from different clients never mix.
struct Approach {
#include "approach490.inc"
    struct Target {int x=-1,y=0,w=0,score=0;};
    Target lock;
    int missing=0,flat=0,high=0,steer=0,blocked=0,avoidX=-1,cool=0,wait=0;
    // flat measures changes since the previous frame. Retreats and repeated
    // left/right corrections can lower it forever without getting any closer.
    int stalledVisits=0,bestOffset=0,deepest=0;
    bool stalledApproach(Target t,bool fresh){
        const int offset=std::abs(t.x-200);
        if(fresh||t.w>=high+6||t.y>=deepest+9||offset+8<=bestOffset){
            deepest=fresh?t.y:std::max(deepest,t.y);
            bestOffset=fresh?offset:std::min(bestOffset,offset);
            stalledVisits=0;
        }else ++stalledVisits;
        return stalledVisits>=8&&t.w<66;
    }
    static int colour(B c){
        int b=c[0],g=c[1],r=c[2];
        if(b>102&&g>72&&b>r+49&&g>r+30)return 0;
        if(r>105&&r>g+55&&r>b+46)return 1;
        if(std::min({b,g,r})>111)return 2;
        return std::max({b,g,r})<58?3:4;
    }
    static int floor(B c){return ground[(c[0]>>4)*256+(c[1]>>4)*16+(c[2]>>4)];}
    Target detect(const Mat& m)const{
        Target result;
        if(m.empty()||outdoors(m)||mainFloor(m))return result;
        int best=-100000;
        int prediction=lock.x-steer;
        for(int y=78;y<=216;y+=3){
            for(int x=46;x<355;x+=4){
                if(colour(m.at<B>(y,x))!=0)continue;
                for(int w:{32,38,44,50,58,66,76,88,102,118,136}){
                    if(y-10*w/8<10||x-w/2<22||x+w/2>378)continue;
                    if(lock.x>=0&&(std::abs(x-prediction)>58||w*3<lock.w*2||w>lock.w*2))continue;
                    int score=0,arc=0,black=0,cyan=0;
                    for(int i=0;i<99;i++){
                        int u=x+((i%9)*w/9-4*w/9);
                        int type=colour(m.at<B>(y-(i/9)*w/8,u));
                        score+=weights[i][type];
                        if(i<9)cyan+=type==0;
                        if(i%9==0||i%9==8)arc+=type==1||type==2;
                        if(i%9>=3&&i%9<=5&&i>=27)black+=type==3;
                    }
                    if(cyan<3||arc<6||black<9||score<3700)continue;
                    int rank=score-std::abs(x-200)*6+w*4;
                    // Demonstrations enter the left door before the tree.
                    // Give open approaches a preference over more central ones.
                    if(lock.x<0&&w<68){
                        for(int j=1;j<=4;++j){
                            int u=x+(200-x)*j/6;
                            int v=y+(221-y)*j/6;
                            if(v>145&&std::abs(u-200)<24)continue;
                            rank+=floor(m.at<B>(v,u))*2;
                        }
                    }
                    if(lock.x>=0)rank-=std::abs(x-prediction)*16+std::abs(w-lock.w)*12;
                    if(cool&&std::abs(x-avoidX)<44)rank-=2400;
                    if(rank>best){best=rank;result={x,y,w,score};}
                }
            }
        }
        return result;
    }
    // Project the visible floor onto 15 lanes. Each layer of the dynamic
    // program moves at most one lane, from the avatar towards the pad.
    struct Path {int waypoint,barrier;};
    static Path path(const Mat& m,Target t){
        int cost[15],first[15],worst[15];
        for(int i=0;i<15;i++){cost[i]=i==7?0:100000;first[i]=7;worst[i]=0;}
        for(int row=0;row<8;row++){
            int next[15],step[15],peakCost[15];
            int y=222-(222-std::min(t.y+8,213))*(row+1)/9;
            for(int i=0;i<15;i++){
                int x=200+(i-7)*19,total=0;
                for(int dy=-4;dy<=4;dy+=2)for(int dx=-8;dx<=8;dx+=4)
                    total+=floor(m.at<B>(y+dy,x+dx));
                int penalty=100-total/25;
                // The avatar obscures the centre. Use evidence from both sides.
                if(std::abs(x-200)<=20&&y>142){
                    int edges=0;
                    for(int d:{-41,-34,34,41})edges+=floor(m.at<B>(y,200+d));
                    penalty=100-edges/4;
                }
                if(t.w>=68&&std::abs(x-t.x)<t.w/2&&y<t.y+40)penalty=0;
                next[i]=1000000;
                for(int j=std::max(0,i-1);j<=std::min(14,i+1);j++){
                    int c=cost[j]+penalty+std::abs(i-j)*14+std::abs(x-t.x)/7;
                    if(c<next[i]){
                        next[i]=c;step[i]=row<=2?i:first[j];peakCost[i]=std::max(worst[j],penalty);
                    }
                }
            }
            for(int i=0;i<15;i++){cost[i]=next[i];first[i]=step[i];worst[i]=peakCost[i];}
        }
        int end=0,best=1000000;
        for(int i=0;i<15;i++){
            int c=cost[i]+std::abs(200+(i-7)*19-t.x)*4;
            if(c<best){best=c;end=i;}
        }
        return {200+(first[end]-7)*19,worst[end]};
    }
    void drop(){
        if(lock.x>=0){avoidX=lock.x;cool=8;}
        lock={};missing=flat=high=steer=wait=0;
        stalledVisits=bestOffset=deepest=0;
    }
};
#include "winter_nav.inc"
struct Walker{
    WinterRoute winter;
    StairWatch stairs;
    bool approachingSteps(double t)const{return zone==snow&&stairs.protectedAt(t);}
    Demonstrations::Trail views;
    bool hallLesson=false;
    int hallBypass=0,hallSide=0;
    Approach guide;
    int reached=0,renewed=0;
    double leftSnow=0;
    void leaveZone(int from,double t){
        if(from==snow&&zone==plaza)leftSnow=t;
    }
    // One sustained re-entry per trip, not an unlimited budget from flicker.
    bool reentry(double t)const{
        return zone==snow&&leftSnow>0&&t-leftSnow>=15&&!(renewed&(1<<snow));
    }
    bool advanceOnce(int from,double t,bool managed){
        if(!((from==plaza&&zone==snow)||(from==snow&&zone==room)))return false;
        if(reached&(1<<zone)){
            if(!reentry(t))return false;
            renewed|=1<<zone;
        }
        leftSnow=0;nearUntil=0;retryClose=0;stairs={};
        reached|=1<<zone;entered=t;walks=search=0;
        if(managed)lobbySince=t;
        return true;
    }
    double lobbySince=0,retryClose=0;
    int legMoves=0,doorFlat=0,doorBest=0,doorMiss=0;
    double nearUntil=0,doorSeen=0;
    string doorView;
    struct Action{int mask,ms;const char* reason=nullptr;};
    int signBest=0,signFlat=0;
    double archSeen=0;
    void entranceProgress(int width,double t){
        if(width>=signBest+4){signBest=width;signFlat=0;checkpoint=t;legMoves=0;}
        else ++signFlat;
        if(lobbySince>0&&signFlat<5)nearUntil=std::max(nearUntil,std::min(lobbySince+210,t+12));
    }
    int milestone=0,shopSide=0,shopZone=0;
    double shopUntil=0,relocateDue=0;
    bool checkpointSeen(int rank){
        if(rank<=milestone)return false;
        milestone=rank;return true;
    }
    Action shopEscape(double t){
        if(!shopSide)return {};
        int side=shopSide;shopSide=0;
        if(t>shopUntil||zone!=shopZone||loading)return {};
        return {side,255,"магазин · ухожу в сторону от панели"};
    }
    bool expired(double t)const{return lobbySince>0&&t-lobbySince>=180&&t>=nearUntil&&!approachingSteps(t);}
    bool lockDoor(const Landmark& at,const string& v,double t){
        if(zone!=plaza||at.scene!=holiday||at.x<0||at.start.x||at.side||
           at.cue==avoid||at.cue==wrongPad||std::abs(at.x-200)>65){
            if(++doorMiss>=2){doorFlat=doorBest=0;doorView.clear();}
            return false;
        }
        doorMiss=0;
        int score=(at.width==-1?190:std::clamp(at.width,0,150))-std::abs(at.x-200);
        bool gain=score>doorBest+5&&
            (doorView.empty()||t-doorSeen>8||delta(v,doorView)>=2);
        if(gain){doorBest=score;legMoves=0;checkpoint=t;}
        doorFlat=gain?0:doorFlat+1;
        doorSeen=t;doorView=v;
        if(doorFlat>=6)return false;
        if(lobbySince>0&&std::abs(at.x-200)<38&&(at.width==-1||at.width>=65))
            nearUntil=std::min(lobbySince+205,t+10);
        return at.width==-1||std::abs(at.x-200)<=36;
    }
    Action doorStep(const Landmark& at)const{
        int d=at.x-200;
        // A wide, verified doorway can straddle x=220 at 800x600. After
        // repeated alignment, take one short diagonal step past the jamb.
        if(doorFlat>=2&&doorFlat<6&&zone==plaza&&at.scene==holiday&&
           at.width>=90&&std::abs(d)>21&&std::abs(d)<=34&&!loading&&
           !at.start.x&&!at.side&&at.cue!=wrongPad&&at.cue!=avoid)
            return {d<0?3:9,115,"вхожу по диагонали"};
        if(std::abs(d)<=21)return {1,205,"вперёд"};
        return {d<0?2:8,std::clamp(std::abs(d)*3,65,155),"выравниваюсь"};
    }
    bool stalled(double t)const{
        return t-checkpoint>=7&&((zone!=plaza&&zone!=snow)||legMoves>=7);
    }
    int rescue=0,blockedMoves=0,zoomTries=0,landmark=0;
    double zoomDue=0,rescueDue=0;
    static bool obstructed(const Mat& m){
        int dark=0,bright=0;
        for(int y=80;y<=220;y+=3)for(int x=121;x<280;x+=3){
            auto c=m.at<B>(y,x);dark+=peak(c)<32;bright+=c[1]>155;
        }
        return dark>1650&&bright<95;
    }
    static int snowSteps(const Mat& m){
        if(!outdoors(m))return 0;
        int wood[2]={},snowCount=0;
        for(int y=146;y<=220;y+=2)for(int x=65;x<=335;x+=2){
            auto c=m.at<B>(y,x);
            if(x>120&&x<280){snowCount+=c[2]>180&&c[1]>150&&c[0]>116;continue;}
            wood[x>200]+=c[2]>30&&c[2]<135&&c[2]>c[1]+9&&c[1]>c[0]+4;
        }
        if(snowCount<800||std::max(wood[0],wood[1])<530||std::abs(wood[0]-wood[1])<325)return 0;
        return wood[1]>wood[0]?2:8;
    }


    Demonstrations::Cursor pupil;

    School* school=nullptr;
    bool active=false,joining=false;
    int attempts=0,walks=0,stuck=0,search=0,scene=unknown,err=0,key=0,choice=0,starts=0;
    double retry=0,startDue=0,waitUntil=0,entered=0;
    string before;
    vector<std::pair<int,int>> journey;
    void clear(){
        School* keep=school;*this=Walker{};school=keep;
    }
    void arrive(bool success){
        if(success&&starts){
            if(school)for(auto& step:finish)school->remember(step.stage,step.view,step.mask,step.ms);
            commitSegment();
        }
        if(school&&success){
            for(auto [k,a]:journey)school->update(k,a,.8);
            school->save();
        }
        clear();
    }

    // Associate the last approach, not the blurred popup itself, with
    // an unwanted destination. Keep the memory in this leg and client.
    struct Trap {string view;int direction;double until;};
    vector<Trap> traps;
    string lastApproach;
    int bypassTurn=0;
    void avoidShop(const string& view,int turn,double t){
        winter.resetSearch();
        if(!Tracks::valid(view))return;
        if(traps.size()>=8)traps.erase(traps.begin());
        traps.push_back({view,turn,t+55});
        invalidate();newLeg();lastApproach.clear();
        pupil.rotate();escapeUntil=t+3;stillCount=0;checkpoint=t;
        bypassTurn=turn;
    }
    Action shopGuard(const Mat& first,const Mat& second,const string& view,double t){
        if((zone!=snow&&zone!=plaza)||loading||exitStep||starts)return {};
        if(bypassTurn){
            int turn=bypassTurn;bypassTurn=0;
            if(t<escapeUntil)return {turn,210,"обхожу площадку призыва"};
        }
        int side=zone==snow?summonSide(second):0;
        if(side&&side==summonSide(first)){
            int turn=side>0?64:128;
            avoidShop(view,turn,t);
            return {4|turn,235,"Summon · подарок и площадка, отхожу от круток"};
        }
        if(t>=escapeUntil&&!traps.empty()){
            auto initial=describe(first);
            for(auto& trap:traps)if(t<trap.until&&delta(trap.view,view)<7&&delta(trap.view,initial)<7){
                int turn=trap.direction;
                trap.until=0;
                escapeUntil=t+2;before.clear();pupil.align=true;lastApproach.clear();
                return {4|turn,230,"обхожу место недавнего открытия магазина"};
            }
        }
        lastApproach=view;
        return {};
    }
    Action unstick(int side){
        if(!rescue){
            if(blockedMoves<2||now()<rescueDue)return {};
            rescue=3;sideKey=side?side:(sideKey==2?8:2);
            pupil.align=true;pupil.previous.clear();pupil.stuck=0;
            guide={};before.clear();outstanding={};detourPhase=0;
        }
        blockedMoves=0;stillCount=0;
        switch(rescue--){
        case 3:return {17,240,"нет движения · прыжок вперёд"};
        case 2:return {4,220,"нет движения · отступаю от препятствия"};
        default:rescueDue=now()+1.8;return {sideKey|16,270,"обход · боковой прыжок к проходу"};
        }
    }
    int forwardMisses=0,lastKeys=0,turns=0,wallSteps=0,wallSide=0,alignSteps=0,blockedRuns=0;
    double jumpDue=0;
    Mat ground;
    // Compare the scenery on both sides, ignoring the avatar, the upper
    // nameplates and the hotbar. A rotating camera is not a successful step.
    bool stationary(const Mat& m){
        if(m.empty())return false;
        Mat small;cv::resize(m,small,{100,75},0,0,cv::INTER_AREA);
        int same=0,total=0;
        if(!ground.empty()){
            for(int y=24;y<59;y++)for(int x=12;x<88;x++){
                if(x>=39&&x<=61)continue;
                auto a=ground.at<B>(y,x),b=small.at<B>(y,x);
                same+=std::abs(a[0]-b[0])+std::abs(a[1]-b[1])+std::abs(a[2]-b[2])<26;
                total++;
            }
        }
        ground=small;
        return total>0&&same>.88*total;
    }
    // Sparse block matches on opposite sides of the floor. Forward travel
    // expands the view, while a pan shifts both halves in the same direction.
    bool forwardFlow(const Mat& m)const{
        if(m.empty()||ground.empty())return false;
        Mat current;cv::resize(m,current,{100,75},0,0,cv::INTER_AREA);
        int votes[2]={},samples[2]={};
        for(int side=0;side<2;side++)for(int x=side?65:16;x<=(side?85:36);x+=5)
        for(int y=34;y<=54;y+=5){
            int best=100000,zero=0,bx=0,by=0;
            for(int dy=-2;dy<=5;dy++)for(int dx=-5;dx<=5;dx++){
                int cost=0;
                for(int v=-2;v<=2;v+=2)for(int u=-2;u<=2;u+=2){
                    auto a=ground.at<B>(y+v,x+u),b=current.at<B>(y+v+dy,x+u+dx);
                    for(int ch=0;ch<3;ch++)cost+=std::abs(a[ch]-b[ch]);
                }
                if(!dx&&!dy)zero=cost;
                if(cost<best){best=cost;bx=dx;by=dy;}
            }
            if(zero<155||best>480||best*2>zero)continue;
            samples[side]++;
            votes[side]+=by>=0&&(side?bx:-bx)>0;
        }
        return votes[0]>=3&&votes[1]>=3&&votes[0]*2>=samples[0]&&votes[1]*2>=samples[1];
    }
    // Only copy an observed transition, never a click or an unverified jump.
    struct Pending{int from=0,to=0,ms=0;string view;};
    Pending pending;
    int zone=unknown,mainTurns=0,doorSteps=0;
    vector<Tracks::Edge> segment;
    Tracks::Edge outstanding{};
    string priorView;
    int stillCount=0,insideScans=0,padTurns=0;

    void issued(const Action& cmd,const string& view){
        if(cmd.mask&&cmd.ms>0)++legMoves;
        outstanding={zone,cmd.mask,cmd.ms,view,{}};
    }
    bool feedback(const string& view){
        if(!outstanding.mask)return false;
        auto e=outstanding;outstanding={};
        if(e.zone!=zone)return false;
        if(loading){
            if((e.mask&1)&&Tracks::legal(e.mask)&&school&&now()>=escapeUntil){
                if(segment.size()==12)segment.erase(segment.begin());
                e.to=view;segment.push_back(e);
            }
            return false;
        }
        e.to=view;
        const double change=delta(view,e.from);
        if(rescue==2&&change>12)rescue=0;
        if(e.mask&15)blockedMoves=change<5?blockedMoves+1:0;
        else if(change>12)blockedMoves=0;
        if(change<4){
            ++stillCount;
            if(school&&stillCount>=2)school->tracks.fail(e);
            return true;
        }
        stillCount=0;priorView=e.from;
        if(school&&Tracks::legal(e.mask)&&now()>=escapeUntil&&e.ms>=20&&e.ms<=320){
            if(segment.size()==12)segment.erase(segment.begin());
            segment.push_back(e);
        }
        return false;
    }
    void commitSegment(){
        if(school&&!segment.empty()){
            school->tracks.publish(segment);
            school->save();
        }
        segment.clear();priorView.clear();stillCount=0;outstanding={};
    }
    int exitStep=0,exitCount=0,escapeDir=64;
    double insideSince=-1,escapeUntil=0,exitExpiry=0;
    int wrongSeries=0;
    double wrongAt=-100;
    bool repeatedQueue(double t)const{return zone==snow&&wrongSeries>=3&&t>=wrongAt&&t-wrongAt<32;}
    bool stillWrong(const Mat& a,const Mat& b,double t)const{
        if(!repeatedQueue(t)||!expired(t)||loading||starts)return false;
        auto at=inspectLobby(b,describe(b),true);
        return queueDecision(a,b,at,zone,true)==QueueDecision::leave;
    }
    vector<string> badViews;
    void rejected(const string& view){
        winter.resetSearch();
        pupil.rotate();newLeg();
        rescue=blockedMoves=stillCount=0;
        if(badViews.size()>=8)badViews.erase(badViews.begin());
        badViews.push_back(view);
        if(school){
            school->tracks.teach(2,view);
            for(auto i=segment.rbegin();i!=segment.rend();++i)if(i->mask&1){
                school->tracks.teach(2,i->from);school->tracks.fail(*i);break;
            }
            school->save();
        }
        segment.clear();outstanding={};priorView.clear();
        if(!exitCount||now()>escapeUntil)escapeDir=64;
        else if(exitCount%3==0)escapeDir=escapeDir==64?128:64;
        wrongSeries=now()-wrongAt<32?wrongSeries+1:1;
        wrongAt=now();
        ++exitCount;
        exitStep=3;exitExpiry=now()+22;escapeUntil=now()+22;
        trail.clear();before.clear();usedHint.clear();pending={};
        pathSteps=turns=idleMoves=0;checkpoint=now();
    }
    // Only use this after a confirmed outdoor EXIT. A real lift or a
    // changed scene always wins over a remembered direction.
    Action clearPad(const Mat& a,const Mat& b){
        if(zone!=snow||loading||!exitStep||!outdoors(a)||!outdoors(b))return {};
        int lane=WinterView::clearPair(a,b);
        if(!lane)return {};
        bool centre=WinterView::cyanFloor(a,200)||WinterView::cyanFloor(b,200);
        if(lane==1&&centre)return {};
        bool retry=wrongSeries>=2;
        exitStep=0;winter.resetSearch();
        escapeUntil=now()+8;
        return {lane|(retry?16:0),retry?315:255,"EXIT · ухожу на свободный снег, заново ищу Endless"};
    }
    Action leavePad(){
        int step=exitStep--;
        if(step==3&&repeatedQueue(now()))
            return {4|16|(wrongSeries%2?2:8),310,"EXIT · боковой прыжок от повторной очереди"};
        if(step==3)return {4|escapeDir,305,"EXIT · отхожу с поворотом"};
        return {escapeDir,step==2?285:235,"EXIT · разворачиваюсь от обычной очереди"};
    }
    bool rejectedView(const string& v)const{
        for(auto& bad:badViews)if(delta(v,bad)<15)return true;
        return false;
    }
    bool waitingInside(double t){
        if(insideSince<0)insideSince=t;
        if(t-insideSince<3)return true;
        insideSince=-1;return false;
    }
    bool loading=false;
    double checkpoint=0;
    int recoveries=0,bestWidth=0;
    vector<School::Passage> trail;
    string usedHint;
    static constexpr int winterTrail=205;
    void observe(const Mat& first,const Mat& second){
        int z=floorZone(second);
        if(z==unknown||z!=floorZone(first))return;
        if(zone==z){if(loading)segment.clear();loading=false;return;}
        // White snow and dark decoration are not a teleport to Play Here.
        if(zone==snow&&z==plaza&&!loading&&(outdoors(first)||outdoors(second)))return;
        auto hasQueues=[](const Mat& m){return landing(m).x>=0||queueDoors(m).count>=2;};
        bool hallProof=z==room&&zone==snow&&hasQueues(first)&&hasQueues(second);
        if(zone!=unknown&&!loading&&!hallProof&&!(z==room&&orangeGate(first)&&orangeGate(second))&&
           !(z==plaza&&mainFloor(first))&&!(z==snow&&zone==plaza))return;
        if((loading||hallProof)&&((zone==snow&&z==room)||(zone==plaza&&z==snow))){
            if(school&&zone==snow){
                for(auto i=segment.rbegin();i!=segment.rend();++i)if(i->mask==1){
                    school->tracks.teach(1,i->from);break;
                }
            }
            commitSegment();
        }else{segment.clear();outstanding={};priorView.clear();}
        if(zone==snow&&z==room&&school&&loading){
            for(auto& step:trail)school->remember(step.stage,step.view,step.mask,step.ms);
            school->save();
        }
        signBest=signFlat=0;archSeen=0;winter={};stairs={};views={};hallBypass=hallSide=0;hallLesson=false;
        milestone=shopSide=0;relocateDue=0;doorView.clear();nearUntil=doorSeen=0;legMoves=doorBest=doorFlat=doorMiss=0;
        traps.clear();lastApproach.clear();bypassTurn=0;
        exitStep=exitCount=wrongSeries=0;wrongAt=-100;badViews.clear();insideSince=-1;escapeUntil=0;
        landmark=rescue=blockedMoves=zoomTries=0;rescueDue=zoomDue=0;pupil={};newLeg();trail.clear();usedHint.clear();zone=z;loading=false;checkpoint=now();recoveries=bestWidth=0;
        avoidTurns=pathSteps=mainTurns=idleMoves=turns=search=0;ground.release();
    }
    Landmark local(const Mat& m,const string& desc)const{
        auto a=inspectLobby(m,desc,true);
        if(a.start.x)return a;
        if((zone==plaza||mainFloor(m))&&a.scene==inside)
            return {plaza,-1};
        if(zone==room){
            if(orangeGate(m)||returnGate(m))return {room,-1,{},0,0,0,avoid};
            auto door=guide.detect(m);
            if(door.x>=0){
                auto base=landing(m);
                if(base.x>=0&&std::abs(base.x-door.x)<=std::max(23,base.width*3/5)&&base.width>=door.w*3/4)door.x=base.x;
                return {room,door.x,{},double(door.score),door.w,0,entrance,door.y};
            }
            if(guide.lock.x>=0){
                auto base=landing(m);
                if(base.x>=0&&std::abs(base.x-guide.lock.x)<=23&&
                   base.width*2>=guide.lock.w&&base.width<=guide.lock.w*2){
                    base.foot=guide.lock.y;
                    return base;
                }
                return {room,-1};
            }
            auto row=queueDoors(m);
            if(row.count>=2&&std::abs(row.x-200)<75)
                return {room,row.pad,{},0,row.width,0,entrance,row.y};
            auto pad=landing(m);
            if(pad.x>=0)return pad;
            if(a.scene!=room||a.cue==avoid){
                a={room,striped(m)};
            }
        }else if(zone==snow&&!a.side&&outdoors(m)){
            auto row=queueDoors(m);
            if(row.count>=2&&std::abs(row.x-200)<65)
                return {snow,row.x,{},0,0,0,wrongPad};
            LandmarkModel model(m);
            int learned=school?school->tracks.classify(desc):0;
            if(learned==2)return {snow,200,{},0,0,0,wrongPad};
            if(learned==1&&model.cost[1]<24&&model.cost[1]+4<model.cost[2])
                return {snow,model.x[1],{},0,0,0,entrance};
            if(model.seen(LandmarkModel::ordinary)&&
               std::abs(model.x[2]-200)<79&&model.cost[2]<model.cost[1])
                return {snow,model.x[2],{},0,0,0,wrongPad};
            if(rejectedView(desc))return {snow,200,{},0,0,0,wrongPad};
            if(model.seen(LandmarkModel::stairs)&&model.cost[1]+3<model.cost[2]&&
               model.cost[1]+2<model.cost[4]&&(!model.seen(LandmarkModel::tree)||
               std::abs(model.x[1]-model.x[3])>46))
                return {snow,model.x[1],{},0,0,0,entrance};
            if(model.seen(LandmarkModel::back)&&std::abs(model.x[4]-200)<85)
                return {snow,-1,{},0,0,0,avoid};
            if(model.seen(LandmarkModel::tree)&&a.x<0){
                int way=model.x[3]<200?264:136;
                return {snow,way,{},0,0,0,approach};
            }
            if(a.scene==snow&&a.x>=0&&a.cue!=approach)return a;
            int x=plankPath(m);
            if(x>=0)return {snow,x,{},0,0,0,approach};
            if(a.scene!=snow)a={snow,-1};
        }
        return a;
    }
    // Per-session landmark history. Nearby views share a node, but the
    // same view in a different lobby stage cannot inherit its penalties.
    struct Visit{string view;int stage,mask;};
    vector<Visit> visits,failedEdges;
    // Learn the final approach only when a subsequent ballot/field proves
    // that START actually worked. Keep ordinary and Endless stages separate.
    vector<School::Passage> finish;
    void recordApproach(int stage,const string& v,const Action& a){
        if(!school||!Tracks::valid(v)||a.ms>230||a.ms<32||
           (a.mask!=1&&a.mask!=64&&a.mask!=128))return;
        if(finish.size()>=8)finish.erase(finish.begin());
        finish.push_back({300+stage,a.mask,a.ms,1,v});
    }
    int noGain=0,flips=0,lastTurn=0,routeStage=-1,span=0,branch=0,detourPhase=0,sideKey=0;

    void newLeg(){
        guide={};finish.clear();failedEdges.clear();visits.clear();noGain=flips=lastTurn=span=branch=detourPhase=0;
        routeStage=-1;escapePhase=boxed=0;
    }
    void invalidate(){
        views={};hallBypass=hallSide=0;hallLesson=false;winter.resetSearch();
        rescue=blockedMoves=0;pupil.align=true;pupil.previous.clear();guide={};finish.clear();outstanding={};pending={};segment.clear();trail.clear();before.clear();
        lastKeys=lastDuration=0;ground.release();detourPhase=escapePhase=0;
        priorView.clear();usedHint.clear();
    }
    Action follow(const Landmark& at,const string& v,const Mat& m){
        ++walks;search=0;detourPhase=0;hallLesson=false;
        auto& g=guide;
        if(g.cool>0)--g.cool;
        if(!at.foot){
            if(++g.missing==1)return {0,0,"маршрут · уточняю исчезнувшую цель"};
            if(g.missing==2&&archSeen>0&&now()-archSeen<9&&g.lock.x>=0&&g.lock.w<85&&
               !m.empty()&&!outdoors(m)&&!mainFloor(m)&&!orangeGate(m)&&!returnGate(m)){
                int dx=g.lock.x-g.steer-200;
                if(std::abs(dx)>17)return {dx<0?64:128,48,"арка · возвращаю последний ракурс"};
                return {0,0,"арка · сохраняю направление ещё один кадр"};
            }
            int previous=g.lock.x;
            g.drop();finish.clear();segment.clear();
            return {previous<200?6:12,175,"маршрут · цель скрыта, меняю точку обзора"};
        }
        Approach::Target t{at.x,at.foot,at.width,int(at.error)};
        const auto old=g.lock;
        bool fresh=old.x<0;
        if(fresh){hallBypass=hallSide=0;g.flat=0;g.high=t.w;g.wait=0;g.blocked=0;finish.clear();}
        archSeen=now();g.lock=t;g.missing=0;g.steer=0;
        // Test actual approach before updating the high-water mark. Do not
        // store an oscillating approach as a successful lesson.
        if(g.stalledApproach(t,fresh)){
            int side=t.x<200?8:t.x>200?2:((branch%2)?8:2);
            ++branch;g.drop();hallBypass=hallSide=stillCount=0;
            finish.clear();segment.clear();outstanding={};priorView.clear();
            pupil.rotate();
            return {4|side,245,"зал · арка не приближается, меняю подход"};
        }
        // Turning the camera and sidestepping towards the centre are not
        // failed forward steps. Otherwise a wide offset exhausts the budget.
        if(t.w>=g.high+6){g.high=t.w;g.flat=0;g.blocked=hallBypass=0;}
        else if(!fresh&&std::abs(old.x-200)>=std::abs(t.x-200)+8){
            g.flat=std::max(0,g.flat-1);g.blocked=0;
        }else if(!fresh)++g.flat;
        // A narrow distant arch can stay visible behind a table. Take one
        // lateral step before abandoning it. Never sidestep on the threshold.
        if(g.flat==5&&t.w<60&&std::abs(t.x-200)<38&&stillCount<3){
            int offset=Approach::path(m,t).waypoint-200;
            int side=std::abs(offset)>16?(offset<0?2:8):((branch+walks)%2?2:8);
            return {side,155,"арка · пять шагов без сближения, меняю угол"};
        }
        if(g.flat>=9||(!fresh&&stillCount>=3)){
            int dir=(++branch%2)?2:8;
            g.drop();segment.clear();finish.clear();stillCount=0;outstanding={};
            return {4|dir,260,"маршрут · нет сближения, снимаю фиксацию"};
        }
        int d=t.x-200;
        auto path=Approach::path(m,t);
        auto send=[&](Action a){
            if(school&&g.flat<4){
                int k=school->match(400+room,v);
                if(k>=0){
                    auto& h=school->passages[k];
                    if(h.confidence>0&&a.mask==h.mask&&std::abs(a.ms-h.ms)<40)a.ms=h.ms;
                }
            }
            recordApproach(100+room,v,a);
            return a;
        };
        if(std::abs(d)>60){
            int ms=std::clamp(std::abs(d)/2,42,90);
            g.steer=(d>0?1:-1)*ms;
            return send({d<0?64:128,ms,"маршрут · держу выбранную арку"});
        }
        if(t.w>=94&&std::abs(d)<32&&g.wait++<2)
            return {0,0,"маршрут · жду START у порога"};
        int offset=path.waypoint-200;
        if(t.w<66&&std::abs(d)<=44&&path.barrier<80&&stillCount<2&&school&&
           views.current==v&&views.zone==room&&now()>=escapeUntil&&!exitStep){
            auto next=pupil;
            auto hit=school->demos.sequence(next,views);
            if(hit&&hit->mask&1&&!(hit->mask&~11)&&!hit->dx&&!hit->dy&&!hit->wheel&&
               !(d>12&&(hit->mask&2))&&!(d<-12&&(hit->mask&8))&&
               (std::abs(d)<25||(hit->mask&10))){
                pupil=next;hallLesson=true;
                return send({hit->mask,std::min(hit->ms,150),"зал · подход по серии кадров учителя"});
            }
        }
        if(path.barrier>=80&&t.w<66&&std::abs(offset)>=19){
            if(!hallBypass)hallSide=offset<0?2:8;
            if(++hallBypass>=3){
                hallBypass=0;
                return {4|(hallSide==2?8:2),148,"зал · возвращаюсь из тупика к линии подхода"};
            }
            return {hallSide,122,"маршрут · обхожу препятствие по полу"};
        }
        g.blocked=hallBypass=0;
        if(std::abs(d)>24&&std::abs(d)<=40&&t.w<60&&path.barrier<60&&stillCount<2)
            return send({d<0?3:9,105,"зал · сближаюсь и выравниваюсь"});
        if(std::abs(d)>24)return {d<0?2:8,std::clamp(std::abs(d)*2,66,117),"маршрут · совмещаюсь с проёмом"};
        if(std::abs(offset)>=38&&t.w<55)
            return {offset<0?3:9,118,"маршрут · через промежуточную точку"};
        // Do not accelerate alignment, the final pad, a blocked path or a
        // teacher's command. Use the extra stride only on clear ground.
        bool straight=!fresh&&t.w>=old.w+3&&t.w<65&&std::abs(d)<=16&&
                      std::abs(offset)<26&&path.barrier<45&&!stillCount&&!g.flat;
        return send({1,straight?(t.w<48?255:190):t.w>=85?86:t.w>=55?138:190,
                     "маршрут · подхожу к арке"});
    }
    bool guiding(const Landmark& at)const{
        return zone==room&&at.scene==room&&at.cue!=avoid&&at.cue!=wrongPad&&
               (at.foot||guide.lock.x>=0);
    }
    bool canUseRoute(const Landmark& at)const{
        // All three sources (demonstrations, learned edges and winter trails)
        // must respect the same recovery window after a rejected queue.
        return school&&zone!=unknown&&!loading&&now()>=escapeUntil&&
               !(zone==snow&&winter.locked())&&
               !detourPhase&&!escapePhase&&!rescue&&!exitStep&&!at.start.x&&
               at.cue!=wrongPad&&at.cue!=avoid&&!at.side&&!guiding(at);
    }
    bool canReplay(const Landmark& at)const{
        return canUseRoute(at)&&!school->demos.clips.empty();
    }
    Action planStep(const Landmark& at,const string& v,const Mat& m,bool endless){
        int stage=(endless?100:0)+at.scene;
        if(routeStage!=stage){
            // A flickering label must not erase the visited views of the zone.
            if(routeStage<0)newLeg();
            if((routeStage==plaza&&stage==hall)||(routeStage==hall&&stage==lift))newLeg();
            span=0;detourPhase=0;lastTurn=flips=0;routeStage=stage;
        }
        if(endless&&guiding(at))return follow(at,v,m);
        if(guide.lock.x>=0)guide.drop();
        if(endless&&zone==room&&at.scene==room&&at.cue==none&&!at.foot&&!m.empty()){
            int left=0,right=0;
            for(int y=155;y<230;y+=5)for(int dx=38;dx<=96;dx+=5){
                left+=Approach::floor(m.at<B>(y,200-dx));
                right+=Approach::floor(m.at<B>(y,200+dx));
            }
            // Brown barrels and the timber floor have overlapping colours.
            // A stripe alone in an occluded view is not a reachable doorway.
            if(std::max(left,right)<3600||floorZone(m)==unknown){
                ++walks;
                int side=left>right?2:8;
                if(++guide.blocked%3==0)return {side==2?64:128,185,"маршрут · осматриваю свободную сторону"};
                return {4|side,195,"маршрут · передо мной преграда, отступаю"};
            }
        }
        bool pad=endless&&at.scene==room&&at.cue==entrance&&at.width>=21&&at.x>=0;
        bool gain=at.x>=0&&at.width>span+5&&at.cue!=avoid&&at.cue!=wrongPad;
        if(gain){
            span=at.width;noGain=flips=lastTurn=0;detourPhase=0;
        }
        if(at.cue==avoid||at.cue==wrongPad||at.side){detourPhase=0;finish.clear();}
        auto bypass=[&]()->Action{
            ++walks;
            if(--detourPhase==1)return {sideKey,245,"обход · меняю линию движения"};
            return {sideKey==2?64:128,165,"обход · новый сектор обзора"};
        };
        if(detourPhase)return bypass();
        Action a{};
        if(pad){
            int d=at.x-200;
            ++walks;search=0;
            if(std::abs(d)<=22)a={1,at.width>=65?110:195,"зал · иду на площадку"};
            else if(std::abs(d)<=65)a={d<0?2:8,120,"зал · выравниваюсь по площадке"};
            else a={d<0?64:128,std::clamp(std::abs(d)*2/3,48,104),"зал · поворот к площадке"};

        }else{

            a=endless?navigate(at,v,m):decide(at,v,false,m);
        }
        int turn=(a.mask==64||a.mask==128)?a.mask:0;
        if(turn&&lastTurn&&turn!=lastTurn)++flips;
        else if(!turn)flips=0;
        lastTurn=turn;
        int repeats=0,returns=0;
        for(auto& n:visits)if(n.stage==stage&&delta(n.view,v)<10){
            ++returns;
            if(n.mask==a.mask)++repeats;
        }
        if(visits.size()>=24)visits.erase(visits.begin());
        visits.push_back({v,stage,a.mask});
        ++noGain;
        bool retry=false;
        for(auto& n:failedEdges)if(n.stage==stage&&n.mask==a.mask&&delta(n.view,v)<8)retry=true;
        // Preserve the stair routine (jump, retreat, lateral step) before
        // applying the generic loop breaker to a repeated side view.
        if(returns>=(at.side?6:2)||flips>=4||noGain>=22||(retry&&repeats&&noGain>3)){
            if(failedEdges.size()>=8)failedEdges.erase(failedEdges.begin());
            failedEdges.push_back({v,stage,a.mask});
            if(endless&&school&&repeats>=2)school->tracks.fail({zone,a.mask,a.ms,v,{}});
            invalidate();visits.clear();noGain=flips=lastTurn=0;
            sideKey=(++branch%2)?2:8;
            detourPhase=2;checkpoint=now();search=idleMoves=turns=pathSteps=0;
            escapeUntil=now()+2;
            return {4|sideKey,260,"цикл · прерываю маршрут, отхожу"};
        }
        if((pad||(!endless&&at.scene==lift))&&school&&!retry&&!repeats){
            int k=school->match(300+stage,v);
            if(k>=0){
                const auto& hint=school->passages[k];
                if(hint.mask==a.mask&&hint.confidence>0&&std::abs(a.ms-hint.ms)<=65){
                    a.ms=hint.ms;a.reason="маршрут · проверенный подход к старту";
                }
            }
        }
        if(pad||(!endless&&at.scene==lift))recordApproach(stage,v,a);
        return a;
    }
    int boxed=0,escapePhase=0,escapeSide=0;
    static bool wall(const Mat& m){
        if(m.empty())return false;
        int covered[2]={},light=0;
        for(int y=83;y<214;y+=3)for(int x=46;x<354;x+=3){
            if(x>151&&x<249)continue;
            B c=m.at<B>(y,x);
            covered[x>=200]+=c[2]>28&&c[2]<149&&c[2]>c[1]+13&&c[2]>c[0]+21;
            light+=peak(c)>175;
        }
        return covered[0]>940&&covered[1]>940&&light<185;
    }
    bool escapeWall(const Mat& f,const Mat& m,Action& cmd){
        if(!escapePhase){
            if(!wall(f)||!wall(m)||landing(m).x>=0){boxed=0;return false;}
            if(++boxed<2){cmd={4,180,"проверяю расстояние до стены"};return true;}
            invalidate();escapePhase=3;escapeSide=escapeSide==2?8:2;boxed=0;
            segment.clear();before.clear();trail.clear();ground.release();
            outstanding={};stillCount=0;checkpoint=now();
        }
        int phase=escapePhase--;
        int turn=escapeSide==2?64:128;
        if(phase==3)cmd={4|escapeSide,315,"стена · отхожу по диагонали"};
        if(phase==2)cmd={4|turn,280,"стена · выхожу из угла с поворотом"};
        if(phase==1)cmd={turn,220,"стена · ищу свободный проход"};
        return true;
    }
    Action navigate(const Landmark& at,const string& desc,const Mat& m){
        double t=now();
        if(!checkpoint)checkpoint=t;
        if(at.cue==wrongPad){
            if(++padTurns>=4){
                padTurns=0;walks++;return {4|escapeDir,265,"отхожу от неподходящего входа с поворотом"};
            }
            before.clear();trail.clear();lastKeys=0;walks++;
            if(t>=escapeUntil){escapeDir=at.x<200?128:64;escapeUntil=t+4;}
            return {escapeDir,225,"модель · отворачиваюсь от обычной площадки"};
        }
        padTurns=0;
        if((at.scene==room||at.scene==snow)&&at.x>=0&&at.cue!=avoid&&
           lastKeys==1&&std::abs(at.x-200)<38&&forwardFlow(m)){checkpoint=t;legMoves=0;}
        if(at.scene==snow&&at.width>bestWidth+5&&at.x>=0&&at.cue==none){
            checkpoint=t;legMoves=0;bestWidth=at.width;
        }
        if(stalled(t)&&!at.start.x&&at.cue!=avoid&&at.cue!=entrance&&!at.side){
            checkpoint=t;legMoves=0;recoveries++;trail.clear();usedHint.clear();before.clear();ground.release();
            lastKeys=0;pathSteps=turns=idleMoves=0;++walks;
            if(zone==plaza&&recoveries%3==0){
                invalidate();pupil.rotate();pupil.progress=0;escapeUntil=t+3;
                return {4|(recoveries%2?64:128),285,"нет перехода · отступаю, меняю маршрут учителя"};
            }
            if(zone==room)return {64,280,"семь секунд без площадки · разворачиваюсь в зале"};
            if(zone==snow)return {recoveries%2?128:64,265,"нет приближения после серии шагов · осматриваю другую сторону ёлки"};
            return {recoveries%2?6:12,230,"нет сближения после серии шагов · обхожу препятствие"};
        }
        if(stillCount>=3){
            stillCount=0;segment.clear();before.clear();trail.clear();
            return {recoveries++%2?6:12,245,"кадр не изменился · отступаю по диагонали"};
        }
        Action cmd=decide(at,desc,true,m);
        if(!canUseRoute(at))return cmd;
        {
            auto& memory=school->tracks;
            if(memory.blocked(zone,cmd.mask,desc)){
                lastKeys=0;return {cmd.mask==64?128:64,176,"меняю неудачное направление"};
            }
            auto hint=memory.suggestion(zone,desc,priorView);
            if(hint&&stillCount==0&&(cmd.mask==hint->mask||(at.x<0&&(hint->mask==64||hint->mask==128)))){
                lastKeys=0;return {hint->mask,hint->ms,"маршрут · повторяю проверенный шаг"};
            }
        }
        if(zone==snow&&at.scene==snow){
            int k=school->match(winterTrail,desc);
            if(k>=0&&idleMoves<3&&pathSteps<4&&forwardMisses==0){
                auto& h=school->passages[k];
                bool searching=at.x<0&&(cmd.mask==64||cmd.mask==128);
                bool matched=cmd.mask==h.mask||(searching&&delta(h.view,desc)<5.);
                if(h.confidence>0&&matched&&usedHint!=h.view){
                    usedHint=h.view;
                    cmd={h.mask,h.ms,"использую шаг подтверждённого маршрута"};
                    lastKeys=0;lastDuration=0;
                }
            }
        }
        return cmd;
    }
    void moved(const Action& cmd,const string& desc){
        if(zone!=snow||!school||now()<escapeUntil||cmd.ms>230||(cmd.mask!=1&&cmd.mask!=64&&cmd.mask!=128))return;
        if(trail.size()>=10)trail.erase(trail.begin());
        trail.push_back({winterTrail,cmd.mask,cmd.ms,1,desc});
    }
    int pathSteps=0,avoidTurns=0;
    int lastDuration=0,previousWidth=0,idleMoves=0,detours=0,scanBudget=0,priorStage=-1;
    bool copied=false;
    Action decide(const Landmark& at,const string& desc,bool endless,const Mat& m={}){
        // The source must have made a forward step. Confirm the destination
        // on a second observation before sharing it with another window.
        if(school&&pending.ms){
            if(!before.empty()&&pending.to==(endless?100:0)+at.scene&&at.cue!=avoid)
                school->remember(pending.from,pending.view,1,pending.ms);
            pending={};
        }
        if(!endless||(at.scene!=plaza&&at.scene!=holiday)){mainTurns=doorSteps=0;}
        if(endless&&at.cue==avoid){
            ++walks;before.clear();lastKeys=0;copied=false;ground.release();
            if(zone==room){
                ++avoidTurns;
                return {64,260,"разворачиваюсь от To Lobby к площадкам"};
            }
            if(++avoidTurns%5==0)return {4,180,"отхожу от неверного входа"};
            return {64,155,"обхожу портал возврата или обычную очередь"};
        }
        avoidTurns=0;
        if(endless&&at.cue==approach&&at.x>=0){
            ++walks;before.clear();lastKeys=0;copied=false;search=0;
            bool blocked=stationary(m);
            ++pathSteps;
            if(zone==snow){
                if(pathSteps>=5||(blocked&&pathSteps>=3)){
                    pathSteps=0;return {at.x<200?64:128,140,"проверяю вход вдоль дорожки"};
                }
                if(std::abs(at.x-200)>95)return {at.x<200?64:128,90,"поворачиваюсь к доскам"};
                if(std::abs(at.x-200)>42&&pathSteps%2)return {at.x<200?3:9,145,"смещаюсь на дорожку"};
                return {1,210,"иду вдоль дорожки у ёлки"};
            }
            if(pathSteps>=6||(blocked&&pathSteps>=3)){
                pathSteps=0;return {64,160,"проверяю ориентиры вокруг ёлки"};
            }
            if(std::abs(at.x-200)>38)return {at.x<200?64:128,78,"ищу дорожку возле ёлки"};
            return {1,176,"иду по дорожке к лестнице"};
        }
        if(at.x>=0)pathSteps=0;
        int stage=(endless?100:0)+at.scene;
        int targetErr=at.x<0?200:std::abs(at.x-200);
        bool same=!before.empty()&&priorStage==stage;
        bool advanced=!before.empty()&&lastKeys==1&&lastDuration&&
            (endless?((priorStage==100+holiday&&at.scene==snow)||
                      (priorStage==100+snow&&at.scene==room&&at.x>=0)):
                     ((priorStage==plaza&&at.scene==hall)||(priorStage==hall&&at.scene==lift)));
        bool acquired=same&&err==200&&targetErr<100;
        bool closer=same&&at.scene==snow&&lastKeys==1&&previousWidth>0&&at.width>=previousWidth+5&&targetErr<38;
        bool translated=same&&lastKeys==1&&targetErr<35&&err<35&&forwardFlow(m);
        if(school&&advanced)pending={priorStage,stage,lastDuration,before};
        else if(school&&copied&&same&&!translated&&targetErr>=err){
            int i=school->match(priorStage,before);
            if(i>=0){auto& h=school->passages[i];h.confidence=std::max(0,h.confidence-1);school->dirty++;}
        }
        if(!same||closer||acquired||translated){idleMoves=0;detours=0;}
        else if(!at.side)++idleMoves;
        if(at.x>=0||!same)scanBudget=0;
        previousWidth=at.width;priorStage=stage;copied=false;
        Action a=steer(at,desc,endless,m);
        if(!at.side&&!m.empty()&&!at.start.x){
            if(at.x<0)++scanBudget;
            bool stalled=idleMoves>=8||(scanBudget>=6&&at.x<0);
            if(stalled){
                int side=detours%2?8:2;
                if(at.x>=0&&detours%2==0)side=at.x<200?2:8;
                if(at.x<0&&scene==plaza&&at.width>0){
                    // Stay on the open tiled side instead of backing into tables.
                    a={side,250,"поиск прохода · меняю точку обзора"};
                }else if(at.x>=0&&targetErr<29&&now()>=jumpDue){
                    a={17,250,"цель не приближается · перешагиваю препятствие"};jumpDue=now()+4;
                }else a={4|side,270,"нет прогресса · меняю траекторию"};
                ++detours;idleMoves=scanBudget=turns=alignSteps=0;lastKeys=0;
            }else if(school&&(!endless||now()>=escapeUntil)&&idleMoves<=3&&lastKeys==1&&a.mask==1&&forwardMisses==0){
                int i=school->match(stage,desc);
                if(i>=0){
                    auto& h=school->passages[i];
                    if(h.confidence>0&&h.mask==1&&at.x>=0&&targetErr<=41){
                        a={h.mask,h.ms,"повторяю успешный участок"};lastKeys=h.mask;copied=true;
                    }
                }
            }
        }
        if(endless&&(at.scene==holiday||at.scene==plaza)){
            if(a.mask==64||a.mask==128){
                ++mainTurns;
                if(at.scene==holiday&&at.x>=0&&mainTurns>=2){
                    a={1|(at.x<200?2:8),155,"перестаю вращаться · шаг к двери"};
                    lastKeys=0;copied=false;mainTurns=0;
                }else if(mainTurns>=5){
                    a={doorSteps++%2?2:8,170,"меняю точку обзора в основном лобби"};
                    lastKeys=0;copied=false;mainTurns=0;
                }
            }else mainTurns=0;
        }
        lastDuration=a.ms;return a;
    }
    Action steer(const Landmark& at,const string& desc,bool endless,const Mat& m={}){
        bool still=stationary(m);
        bool continuing=!before.empty()&&at.scene==scene;
        int previous=lastKeys;
        lastKeys=0;
        if(!continuing){forwardMisses=turns=wallSteps=wallSide=stuck=alignSteps=blockedRuns=0;}
        bool stepped=continuing&&previous==1;
        if(stepped){
            forwardMisses=(still||delta(before,desc)<5.)?forwardMisses+1:0;
            if(!forwardMisses)blockedRuns=0;
        }
        if(previous==64||previous==128)turns+=continuing;
        else turns=0;
        if(!at.side||at.side!=wallSide)wallSteps=0;
        wallSide=at.side;
        if(!endless||at.scene!=snow||at.side||at.width<40||at.x<0||std::abs(at.x-200)<=14)alignSteps=0;
        if(endless&&at.scene==snow&&at.side){
            // The dark riser is in front of us. Jump toward the visible
            // tread once, then back away diagonally and re-approach.
            ++walks;search=0;scene=snow;before=desc;forwardMisses=turns=stuck=0;
            int side=at.side<0?2:8;
            if(++wallSteps==1&&now()>=jumpDue){
                jumpDue=now()+2.5;
                return {1|16|side,235,"бок лестницы · прыжок к ступеням"};
            }
            if(wallSteps%3==2)return {4|side,255,"бок лестницы · отхожу к началу ступеней"};
            if(wallSteps%3==0)return {side,195,"бок лестницы · смещаюсь к проходу"};
            return {4,260,"бок лестницы · отступаю для нового захода"};
        }
        if(!before.empty()){
            double diff=delta(before,desc);
            // Scene enum order is not route order (snow precedes room).
            bool progress=endless?((scene==plaza&&at.scene==holiday)||
                                   (scene==holiday&&at.scene==snow)||(scene==snow&&at.scene==room)):
                                  ((scene==plaza&&at.scene==hall)||(scene==hall&&at.scene==lift));
            int newErr=at.x<0?200:std::abs(at.x-200);
            stuck=stepped&&!progress&&(still||diff<6.)?stuck+1:0;
            // Do not attribute a jump, strafe or blocked turn to stride training.
            if(school&&(previous==1||previous==64||previous==128)&&turns<3){
                double reward=progress?.8:stuck?-.9:newErr+15<err?.6:newErr>err+32?-.5:.12;
                if(reward<0&&previous==1)school->update(key,choice,reward);
                if(reward>0&&previous==1&&journey.size()<96)journey.emplace_back(key,choice);
                if(school->dirty>=16)school->save();
            }
        }
        before=desc;scene=at.scene;err=at.x<0?200:std::abs(at.x-200);
        bool scan=at.x<0;
        if(scan)search++;else search=0;
        bool align=err>41;
        int dir=at.x<0?1:at.x<200?-1:1;
        if(at.scene==hall)dir=-1;
        if(scan&&endless&&at.scene==room)dir=-1;
        if(scan&&detours%4>=2&&zone!=room)dir=-dir;
        key=(endless?1024:0)+scene*32+(scan?6:err/36)*2+(dir==1);
        choice=school?school->choose(key,int(!align||err>92)):int(!align||err>92);
        // Credit a decision only after seeing the next view. In particular
        // a failed attempt against a wall must not get a later success bonus.
        ++walks;
        const bool steps=endless&&scene==snow&&!scan;
        if(endless&&at.cue==entrance&&err<=32&&forwardMisses<2){
            lastKeys=1;return {1,165,"иду к входу по записи"};
        }
        if(endless&&scene==holiday&&!scan&&forwardMisses<2&&at.width!=-1&&err<=82){
            if(err<=34){lastKeys=1;return {1,160,"прохожу в Christmas Lobby"};}
            lastKeys=0;
            return {1|(dir<0?2:8),130,"подхожу к двери по диагонали"};
        }
        if(steps&&at.width>=52&&err<=24&&!m.empty()&&forwardMisses<2){
            lastKeys=1;return {1,188,"поднимаюсь по центру лестницы"};
        }
        if(steps&&turns>=3){
            turns=0;forwardMisses=0;
            return {4|(dir<0?2:8),210,"лестница · прерываю повтор поворотов, отхожу в сторону"};
        }
        if(!scan&&forwardMisses>=2){
            forwardMisses=stuck=0;
            if(++blockedRuns%2&&now()>=jumpDue){
                jumpDue=now()+3.;
                return {1|16,230,"нет продвижения · прыжок вперёд"};
            }
            return {4|(dir<0?2:8),195,"препятствие · отхожу в сторону"};
        }
        if(steps&&at.width>=40&&err>14&&err<=64){
            if(++alignSteps>=3){
                alignSteps=0;
                return {4,200,"лестница · отступаю, чтобы зайти спереди"};
            }
            return {dir<0?2:8,std::clamp(err*2,62,132),"выравниваюсь перед ступенями"};
        }
        if(endless&&scene==holiday&&at.width==-1){
            if(still&&previous==1){
                lastKeys=4|8;
                return {lastKeys,145,"у двери нет движения · отхожу вправо"};
            }
            if(err>12&&err<51){
                lastKeys=dir<0?2:8;
                return {lastKeys,std::clamp(err*4,65,171),"смещаюсь к проёму"};
            }
            if(err<=12){lastKeys=1;return {1,160,"прохожу в дверь"};}
        }
        if(steps)align=err>22;
        if(align){
            lastKeys=dir==1?128:64;
            return {lastKeys,scan?(choice?138:104):std::clamp(int(err*(choice?1.12:.78)),steps?32:48,188)};
        }
        lastKeys=1;
        return {1,steps&&at.width>=40?145:choice?220:135};
    }
};
}
}
