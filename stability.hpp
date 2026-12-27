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
struct PurchaseProof{
    Card card;
    P site;
    int cash;
    bool marked;
    int debits=0,stars=0;
    bool observe(int after,bool newStar,bool visible){
        bool paid=after>=0&&cash-after>=std::max(1,card.cost/3);
        debits=paid?debits+1:0;
        stars=(!marked&&newStar&&!visible)?stars+1:0;
        return (debits>=2&&!visible)||stars>=2;
    }
};
}
