#pragma once
#include "pilot.hpp"
namespace wp {
// Statistics are separate from the network that estimates whether construction is legal.
struct MatchTrace{
    string openingKey;
    int preference=-1,executed=-1;
    double start=0,last=0;
    int hp=-1,candidate=-1,wave=0,sampleWave=-1;
    void readWave(int value){
        if(value<=wave||value>999){sampleWave=-1;return;}
        if(value==sampleWave&&(!wave||value-wave<=std::max(5,int((last-lastWaveAt)/3)))){wave=value;lastWaveAt=last;}
        sampleWave=value;
    }
    double lastWaveAt=0;
    double progress(double elapsed,bool infinite)const{
        if(!infinite||!wave)return elapsed;
        double value=.35*elapsed+.65*wave/(wave+25.);
        // Promote strong Endless runs without treating one OCR spike as a win.
        if(wave>=50&&elapsed>=.5&&points.size()>=3)
            value=std::max(value,.88+.09*std::clamp((wave-50)/15.,0.,1.));
        return value;
    }
    struct Point {
        int feature; double time; int hp;
        int earlyHp=-1,lateHp=-1;
    };
    vector<Point> points;
    void observe(int value,double t){
        if(!start)start=t;
        if(value<1||value>100)return;
        if(candidate==value)hp=value;
        candidate=value;
        if(hp==value)for(auto& pt:points){
            double age=t-pt.time;
            if(age>=10&&age<=35)pt.earlyHp=value;
            if(age>=45&&age<=90)pt.lateHp=value;
        }
    }
};
class Tutor{
    struct Data;
    std::unique_ptr<Data> d;
public:
    Tutor(const std::filesystem::path&,Logger);
    ~Tutor();
    int opening(const string& key);
    static int feature(const Plan&,P);
    void finish(const MatchTrace&,bool infinite,bool win,double end);
    double bonus(bool infinite,int feature)const;
    void order(const Mat&,vector<P>&,const Plan* plan=nullptr,bool infinite=false)const;
    void sample(const Mat&,P,bool,const Options&);
    static int check(int windows=0);
};
bool redGhost(const Mat&,const Mat&,P);
}
