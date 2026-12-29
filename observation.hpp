#pragma once
#include "learning.hpp"
namespace wp {
inline bool board(const Mat& f){
    if(f.empty())return false;
    auto m=scaled(f);int line=0,bar=0;
    for(int x=102;x<218;x++){
        auto c=m.at<B>(24,x);
        line+=peak(m.at<B>(19,x))<65||peak(m.at<B>(29,x))<65;
        bar+=peak(c)<32||(c[1]>127&&c[1]>c[2]&&c[1]>c[0])||low(c)>157;
    }
    if(line>77&&bar>81)return true;
    // A card can dim or vanish temporarily during a purchase. The health
    // bar in 4:3 is below the 16:9 sampling line.
    const int hp=healthPercent(f);
    if(f.rows>f.cols*.63&&hp>0)return true;
    // In a short wide client the cards can be hidden behind the selected unit.
    // Require two independent HUD elements before accepting this alternate layout.
    if(hp>0&&(balance(f)>=0||waveNumber(f)>0))return true;
    return hp<=0&&!cards(f).empty()&&balance(f)>=0;
}
inline bool hasCard(const Mat& f,Card c){
    for(auto a:cards(f))if(std::abs(a.x-c.x)<=2&&a.cost==c.cost)return true;
    return false;
}
// Distinguish a tinted model from a flat range disk, a static road and a floating health bar.
enum class Hint { none, blocked, green, tinted, model };
inline Hint inspectSite(const Mat& base,const Mat& f,P q){
    if(f.empty()||base.size()!=f.size())return Hint::none;
    int u=std::max(1,f.rows/180),cx=cvRound(q.x*f.cols/320.),cy=cvRound(q.y*f.rows/180.);
    if(cx<5*u||cy<9*u||cx+5*u>=f.cols||cy+2*u>=f.rows)return Hint::none;
    int red=0,green=0,feet=0,lines=0,body=0,anchor=0,span=0,fringe=0;
    for(int y=-8*u;y<=u;y++){
        auto cur=f.ptr<B>(cy+y)+cx,old=base.ptr<B>(cy+y)+cx;
        int n=0,m=0;
        for(int x=-5*u;x<=5*u;x++){
            B c=cur[x],b=old[x];
            int dr=c[2]-b[2],dg=c[1]-b[1],db=c[0]-b[0];
            bool change=std::max({std::abs(dr),std::abs(dg),std::abs(db)})>=36;
            if(std::abs(x)>3*u){fringe+=change;continue;}
            if(dr>=22&&dr-std::max(db,dg)>30&&c[2]>std::max(c[1],c[0])+30)red++;
            bool foot=y>=-2*u&&std::abs(x)<=2*u;
            if(dg>=20&&dg-std::max(dr,db)>24&&c[1]>std::max(c[0],c[2])+15){
                n++;feet+=foot;
            }
            if(change){m++;anchor+=foot;}
        }
        green+=n;lines+=n>=u;body+=m;span+=m>=u;
    }
    // Small red details on a green preview are not an invalid placement disk.
    if(redGhost(base,f,q)||(red>=u*u&&(red*4>=green||feet<u*u||lines<3*u)))return Hint::blocked;
    if(preview(base,f,q))return Hint::green;
    if(green>=3*u*u&&lines>=3*u&&feet>=u*u&&fringe<12*u*u)return Hint::tinted;
    if(body>=6*u*u&&anchor>=u*u&&span>=4*u&&fringe*2<body)return Hint::model;
    return Hint::none;
}
inline bool positive(Hint h){return h==Hint::green||h==Hint::tinted;}
inline bool verified(Hint a,Hint b,Counter first,Counter second){
    if(first.full()||second.full())return false;
    if(positive(a)&&positive(b))return true;
    return first.limit>0&&first.count>=0&&first==second&&
        (a==Hint::model||positive(a))&&(b==Hint::model||positive(b));
}
inline bool crossAt(const Mat& f,P center){
    if(f.empty()||center.x<5||center.x>314||center.y<5||center.y>174)return false;
    auto m=scaled(f);int n=0;
    for(int y=-4;y<=4;y++)for(int x=-4;x<=4;x++)n+=low(m.at<B>(center+P(x,y)))>155;
    if(n>=5)return true;
    // The thin diagonal strokes can be lost when a small X is sampled at 320x180.
    auto region=f(viewport(f,(center.x-4)/320.,(center.y-4)/180.,8./320,8./180));
    int quadrants[4]{},ink=0;
    for(int y=0;y<region.rows;y++)for(int x=0;x<region.cols;x++){
        if(low(region.at<B>(y,x))<138)continue;
        ++ink;
        double dx=(x+.5)/region.cols-.5,dy=(y+.5)/region.rows-.5;
        if(std::abs(std::abs(dx)-std::abs(dy))<.18&&std::abs(dx)>.06&&std::abs(dy)>.06)
            ++quadrants[(dx>0)+2*(dy>0)];
    }
    return ink>=region.total()*.035&&ink<region.total()*.55&&
        std::all_of(quadrants,quadrants+4,[](int hits){return hits>=2;});
}
inline bool cross(const Mat& f){
    Mat m=scaled(f);int n=0;
    for(int x=304;x<=312;x++)for(int y=49;y<=57;y++)n+=low(m.at<B>(y,x))>155;
    return n>=5;
}
inline bool changedUnit(const Panel& old,const Panel& p){
    if(old.level>0&&p.level>0&&old.level!=p.level)return true;
    if(old.stamp.size()!=p.stamp.size()||p.stamp.empty())return true;
    Mat diff;cv::absdiff(old.stamp,p.stamp,diff);
    return cv::countNonZero(diff.reshape(1)>70)>54;
}
inline bool different(const Panel& old,const Panel& p){
    if(!old.open||!p.open)return false;
    if(old.price>0&&p.price>0&&old.price!=p.price)return true;
    return changedUnit(old,p);
}
// Backup for clipped or antialiased prices. Require a framed green button,
 // the currency gap, several digit strokes, and a stable unit panel.
inline bool priceLayout(const Mat& frame,const Panel& p){
    Mat f=panelArea(frame,p);
    if(!p.open||p.maximum||p.name.empty()||cv::countNonZero(p.name)<12)return false;
    auto m=scaled(f,960,540);
    int bars=0;
    for(int y:{357,405}){
        int best=0;
        for(int d=-4;d<=4;d++){
            int n=0;
            for(int x=735;x<783;x++){
                B c=m.at<B>(y+d,x);n+=c[1]>110&&c[1]>std::max(c[0],c[2])+60;
            }
            best=std::max(best,n);
        }
        bars+=best>=38;
    }
    if(bars!=2)return false;
    auto area=f(viewport(f,244./320,124./180,18./320,6./180));
    vector<int> ink;
    for(int x=0;x<area.cols;x++){
        int n=0;
        for(int y=0;y<area.rows;y++){
            auto c=area.at<B>(y,x);
            n+=c[1]>75&&c[1]>std::max(c[0],c[2])+38;
        }
        if(n>=std::max(1,area.rows/10)&&n<area.rows*.92)ink.push_back(x);
    }
    if(ink.size()<area.cols*.18||ink.size()>area.cols*.8)return false;
    for(size_t i=1;i<ink.size();i++){
        if(ink[i]-ink[i-1]<area.cols*.085)continue;
        if(ink[i-1]-ink[0]>=area.cols*.045&&ink[i-1]<area.cols*.4&&
           ink.back()-ink[i]>area.cols*.31&&ink.size()-i>i)return true;
    }
    return false;
}
}
