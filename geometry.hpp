#pragma once
#include "pilot.hpp"
namespace wp {
// Compare fixed scenery outside the cursor, HUD and the placement disk centre.
// The reference is immutable until a new camera pose has been verified.
struct Geometry {
    Mat reference;
    Plan layout;
    double confirmed=0;
    void lock(const Mat& f,const Plan& p,double t){
        reference=scaled(f).clone();layout=p;confirmed=t;
    }
    bool aligned(const Mat& f,const Plan& p,P skip={-100,-100},bool strict=false)const{
        if(reference.empty()||p.roof||p.road.empty()||!layout.exits()||f.empty())return false;
        for(auto& gate:layout.gates)if(gate.exit)
            for(auto& g:p.gates)if(!g.exit&&dist(g.center,gate.center)<15)return false;
        auto m=scaled(f);
        int matched=0,all=0,sectors=0,road=0,hits=0;
        for(int by=0;by<3;by++)for(int bx=0;bx<5;bx++){
            int good=0,total=0;
            for(int y=40+by*32;y<72+by*32;y+=2)for(int x=12+bx*59;x<71+bx*59;x+=2){
                P q(x,y);
                if(std::abs(x-skip.x)<20&&std::abs(y-skip.y)<26)continue;
                if(layout.road.at<uchar>(q)){road++;hits+=p.road.at<uchar>(q)!=0;}
                auto c=reference.at<B>(q);
                int contrast=0;
                for(auto d:{P(2,0),P(0,2)})
                    contrast=std::max(contrast,std::abs(peak(c)-peak(reference.at<B>(q+d))));
                if(contrast<24)continue;
                auto v=m.at<B>(q);
                int diff=0;
                for(int k=0;k<3;k++)diff+=std::abs(v[k]-c[k]);
                total++;good+=diff<94;
            }
            all+=total;matched+=good;sectors+=total>=5&&good*2>=total;
        }
        if(strict)return all>=75&&matched*100>=all*70&&sectors>=6&&road>=75&&hits*100>=road*72;
        return all>=55&&matched*100>=all*55&&sectors>=4&&road>=55&&hits*100>=road*52;
    }
    bool usable(const Mat& f,const Plan& p,double t,P skip={-100,-100})const{
        const double age=t-confirmed;
        return age>=0&&age<=45&&aligned(f,p,skip,age>10);
    }
};
// Locate an existing base only in a small neighbourhood of its own saved position.
inline P trackBase(const Mat& f,P base){
    int best=0;P result=base;
    for(int y=-3;y<=3;y++)for(int x=-4;x<=4;x++){
        P q=base+P(x,y);if(q.x<12||q.x>307||q.y<40||q.y>138)continue;
        if(!star(f,q))continue;
        int score=30-x*x-y*y;
        if(score>best){best=score;result=q;}
    }
    return result;
}
}
