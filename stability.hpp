#pragma once
#include "pilot.hpp"
namespace wp {
// Only for a short, uninterrupted preview after a verified exit. Never creates a gate.
inline bool anchoredPreview(const Plan& base,const Plan& live,const Mat& before,
                            const Mat& a,const Mat& b,P site){
    if(!base.exits()||live.roof||before.size()!=a.size()||a.size()!=b.size())return false;
    auto reference=scaled(before),first=scaled(a),second=scaled(b);
    const Gate* anchor=nullptr;
    for(const auto& g:base.gates)if(g.exit&&(!anchor||dist(site,g.contact)<dist(site,anchor->contact)))anchor=&g;
    if(!anchor||dist(site,anchor->contact)>98)return false;
    for(const auto& g:live.gates)if(!g.exit&&dist(g.center,anchor->center)<15)return false;
    auto red=[](B p){return p[2]>=190&&p[2]>2*std::max(p[0],p[1]);};
    auto dark=[](B p){return peak(p)<72;};
    int lamps=0,lit=0,hole=0,shade=0,road=0,aligned=0,local=0,nearby=0;
    for(int y=2;y<145;y++)for(int x=2;x<318;x++){
        P p(x,y),d=p-anchor->center;
        if(std::abs(x-site.x)<9&&std::abs(y-site.y)<14)continue;
        if(std::abs(d.x)<=19&&std::abs(d.y)<=17){
            B t=reference.at<B>(p),u=first.at<B>(p),v=second.at<B>(p);
            if(red(t)){lamps++;lit+=red(u)&&red(v);}
            if(d.dot(d)<=36&&dark(t)){hole++;shade+=dark(u)&&dark(v);}
        }
        if(!base.road.at<uchar>(p))continue;
        bool stays=live.road.at<uchar>(p)!=0;
        road++;aligned+=stays;
        P rel=p-anchor->contact;
        if(rel.dot(rel)<32*32){local++;nearby+=stays;}
    }
    return lamps>=3&&lit>=3&&lit*5>=lamps*3&&hole>=20&&shade*4>=hole*3&&
           road>=140&&aligned*100>=road*68&&local>=38&&nearby*2>=local;
}
// A range dome can erase the road mask. Compare stationary edges in
// both preview frames against the clean frame, independent of lane color.
inline bool previewStill(const Mat& before,const Mat& a,const Mat& b,P site){
    if(before.empty()||before.size()!=a.size()||a.size()!=b.size())return false;
    auto ref=scaled(before),one=scaled(a),two=scaled(b);
    int total=0,matched=0,sectors=0,columns=0;
    for(int col=0;col<6;col++){
        bool found=false;
        for(int row=0;row<3;row++){
            int edges=0,hits=0;
            for(int y=42+row*32;y<74+row*32;y++)for(int x=12+col*49;x<61+col*49;x++){
                if((y<55&&x>60&&x<260)||(x>137&&x<183&&y>76)||
                   (std::abs(x-site.x)<16&&std::abs(y-site.y)<23))continue;
                P pt(x,y);
                auto delta=[&](const Mat& m,P step){
                    return int(peak(m.at<B>(pt)))-int(peak(m.at<B>(pt+step)));
                };
                P step=std::abs(delta(ref,{2,0}))>std::abs(delta(ref,{0,2}))?P(2,0):P(0,2);
                int contrast=delta(ref,step);
                if(std::abs(contrast)<18)continue;
                auto agrees=[&](const Mat& m){
                    return std::abs(delta(m,step)-contrast)<=std::abs(contrast)*.48+4;
                };
                edges++;hits+=agrees(one)&&agrees(two);
            }
            total+=edges;matched+=hits;
            if(edges>=12&&hits*2>=edges){sectors++;found=true;}
        }
        columns+=found;
    }
    return total>=120&&matched*100>=total*55&&sectors>=4&&columns>=3;
}
// Reuse a clean lane only for the same target. Range circles can move the
// detected contact a few pixels. A different gate cannot stand in for it.
inline bool compatibleTarget(const Plan& base,const Plan& live,P q){
    if(live.roof||base.conflictsWith(live)||live.conflictsWith(base)||
       !base.openingSite(q,base)||base.road.empty()||base.road.size()!=live.road.size())return false;
    for(const auto& g:live.gates)if(!g.exit&&
        (dist(q,g.center)<32||dist(q,g.contact)<24))return false;
    for(const auto& out:base.gates)if(out.exit){
        Plan only;only.gates={out};
        if(!base.openingSite(q,only))continue;
        for(const auto& other:live.gates)if(other.exit&&dist(out.center,other.center)<=12&&
            dist(out.contact,other.contact)<=18&&dist(q,other.center)>=26&&
            (other.contact-other.center).dot(q-other.center)>=0){
            Mat overlap;cv::bitwise_and(base.road,live.road,overlap);
            if(cv::countNonZero(overlap)*100>=55*std::max(290,cv::countNonZero(base.road)))return true;
        }
    }
    return false;
}
struct PurchaseProof{
    Card card;
    P site;
    int cash;
    bool marked;
    int debits=0,stars=0;
    bool debit(int after,int divisor=3)const{
        // Income can reduce a debit. A lost leading digit can make it impossibly large.
        return card.cost>0&&after>=0&&cash-after>=std::max(1,card.cost/divisor)&&
               cash-after<=card.cost+std::max(2,card.cost/10);
    }
    bool observe(int after,bool newStar,bool visible){
        bool paid=debit(after);
        debits=paid?debits+1:0;
        stars=(!marked&&newStar&&!visible)?stars+1:0;
        return (debits>=2&&!visible)||stars>=2;
    }
};
}
