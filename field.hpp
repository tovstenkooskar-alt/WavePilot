#pragma once
#include "pilot.hpp"
#include <random>
namespace wp::field {
// A four-scale map pyramid. Only requested spatial outputs of the shared
// convolution are evaluated. The last scale pools the entire 3 x 3 field.
constexpr int C=10,S=4,K=3*3*C,H=16;
using Input=std::array<float,K*S>;
using Activation=std::array<float,H*S>;
struct Net {
    std::array<float,K*H> kernel{};
    std::array<float,H> bias{};
    Activation readout{};
    float offset=0;
    float predict(const Input& x,Activation* save=nullptr)const{
        float y=offset;
        for(int s=0;s<S;++s)for(int j=0;j<H;++j){
            float v=bias[j];
            for(int k=0;k<K;++k)v+=kernel[j*K+k]*x[s*K+k];
            float a=std::tanh(v);
            if(save)(*save)[s*H+j]=a;
            y+=readout[s*H+j]*a;
        }
        return 1.f/(1.f+std::exp(-std::clamp(y,-20.f,20.f)));
    }
    void fit(const Input& x,float label,float rate){
        Activation a;
        float g=rate*(label-predict(x,&a));
        offset+=g;
        for(int j=0;j<H;++j)for(int s=0;s<S;++s){
            int i=s*H+j;
            float d=g*readout[i]*(1-a[i]*a[i]);
            readout[i]+=g*a[i];bias[j]+=d;
            for(int k=0;k<K;++k)kernel[j*K+k]+=d*x[s*K+k];
        }
    }
    bool valid()const{
        auto ok=[](auto& v){for(float f:v)if(!std::isfinite(f)||std::abs(f)>32)return false;return true;};
        return std::abs(offset)<32&&ok(kernel)&&ok(bias)&&ok(readout);
    }
};
using Cell=cv::Vec<float,C>;
struct Map {
    Mat sums,frame;
    vector<P> enemies;
    Map(const Mat& original,const Plan& plan,const vector<P>& units){
        cv::resize(original,frame,{320,180},0,0,cv::INTER_AREA);
        // Keep interface, chat and leaderboard out of the stored playfield.
        for(Rect box:{Rect(0,0,320,36),Rect(0,141,320,39),Rect(0,0,100,92),Rect(244,0,76,76)})
            frame(box).setTo(cv::Scalar::all(0));
        Mat cells(45,80,CV_32FC(C));
        for(int y=0;y<45;y++)for(int x=0;x<80;x++){
            Cell v=Cell::all(0);
            for(int b=4*y;b<4*y+4;b++)for(int a=4*x;a<4*x+4;a++){
                auto p=frame.at<B>(b,a);
                for(int c=0;c<3;c++)v[c]+=p[c]/4080.f;
                v[3]+=(plan.road.at<uchar>(b,a)!=0)/16.f;
                v[4]+=(plan.blocked.at<uchar>(b,a)!=0)/16.f;
            }
            cells.at<Cell>(y,x)=v;
        }
        auto mark=[&](P p,int channel,int radius){
            for(int y=std::max(0,p.y/4-radius);y<=std::min(44,p.y/4+radius);y++)
            for(int x=std::max(0,p.x/4-radius);x<=std::min(79,p.x/4+radius);x++)
                if(dist({x*4+2,y*4+2},p)<radius*4)cells.at<Cell>(y,x)[channel]=1;
        };
        for(auto g:plan.gates)mark(g.contact,g.exit?5:6,4);
        for(P q:units)mark(q,7,3);
        for(P q:plan.forks)mark(q,8,3);
        // Short green health bars are only a weak hint when a road lies below.
        for(int y=37;y<125;y++){
            auto green=[](B p){return p[1]>114&&p[1]>p[0]+54&&p[1]>p[2]+65;};
            for(int x=18;x<303;x++){
                int start=x;
                while(x<303&&green(frame.at<B>(y,x)))x++;
                if(x-start<5||x-start>21)continue;
                int mid=(x+start)/2;
                if(green(frame.at<B>(y-1,mid))||green(frame.at<B>(y+3,mid)))continue;
                for(int dy=5;dy<=23;dy+=2)if(plan.road.at<uchar>(y+dy,mid)){
                    P q(mid,y+dy);
                    if(!near(q,enemies,6)){enemies.push_back(q);mark(q,9,3);}
                    break;
                }
            }
        }
        cv::integral(cells,sums,CV_32F);
    }
    Input input(P q)const{
        Input out{};
        for(int s=0;s<S;s++)for(int y=0;y<3;y++)for(int x=0;x<3;x++){
            int stride=1<<(s*2);
            int l=q.x/4+(x-1)*stride-stride/2,t=q.y/4+(y-1)*stride-stride/2;
            int r=l+stride,b=t+stride;
            if(s==S-1){l=x*80/3;r=(x+1)*80/3;t=y*15;b=t+15;}
            l=std::max(0,l);t=std::max(0,t);r=std::min(80,r);b=std::min(45,b);
            if(r<=l||b<=t)continue;
            auto v=sums.at<Cell>(b,r)-sums.at<Cell>(b,l)-sums.at<Cell>(t,r)+sums.at<Cell>(t,l);
            for(int c=0;c<C;c++)out[s*K+(y*3+x)*C+c]=std::clamp(v[c]/((r-l)*(b-t)),0.f,1.f);
        }
        return out;
    }
};
struct Observation{
    Mat frame;
    Input x{};
    P site{};
    int slot=0,cost=0,map=0;
};
class School {
    struct Impl;
    std::unique_ptr<Impl> d;
public:
    School(const std::filesystem::path&,Logger);
    ~School();
    void order(const Map&,const Plan&,vector<P>&,const vector<P>&,int,double,const Options&);
    void sample(const Observation&,bool,const Mat&);
    static int check();
};
}