#pragma once
#include "pilot.hpp"
#include "stability.hpp"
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
    // Keep an established camera lock when enemies hide the gate.
    // Require both an unchanged background and a substantial surviving lane.
    bool sameLane(const Mat& f,const Plan& live)const{
        if(reference.empty()||f.empty()||live.roof||live.road.empty()||!layout.exits()||
           layout.road.empty()||live.road.size()!=layout.road.size())return false;
        for(auto& g:live.gates)for(auto& old:layout.gates)
            if(old.exit&&!g.exit&&dist(g.center,old.center)<15)return false;
        Mat common;cv::bitwise_and(layout.road,live.road,common);
        int hit=cv::countNonZero(common),area=cv::countNonZero(layout.road);
        auto m=scaled(f);
        if(hit<145||hit*100<area*46||hit*100<cv::countNonZero(live.road)*38){
            // The route detector deliberately drops the entire red carpet if
            // enemies hide the two exit lamps. Test only previously locked
            // carpet pixels; red scenery cannot establish a new route here.
            auto carpet=[](B c){return c[2]>=52&&c[2]<=143&&c[2]>2.6*std::max(c[0],c[1])&&c[0]<38&&c[1]<35;};
            int total=0,same=0;unsigned sectors=0;
            for(int y=40;y<140;y++)for(int x=12;x<308;x++){
                P q(x,y);if(!layout.road.at<uchar>(q)||!carpet(reference.at<B>(q)))continue;
                ++total;
                if(carpet(m.at<B>(q))){++same;sectors|=1u<<((y/35)*6+x/54);}
            }
            if(total<200||same*100<total*52||same<145||!(sectors&(sectors-1)))return false;
        }
        return previewStill(reference,m,m,{-100,-100});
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
