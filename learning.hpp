#pragma once
#include "pilot.hpp"
namespace wp {
// Statistics are separate from the network that estimates whether construction is legal.
struct MatchTrace{
    double start=0,last=0;
    int hp=-1,candidate=-1;
    struct Point {int feature; double time; int hp;};
    vector<Point> points;
    void observe(int value,double t){
        if(!start)start=t;
        if(value<1||value>100)return;
        if(candidate==value)hp=value;
        candidate=value;
    }
};
class Tutor{
    struct Data;
    std::unique_ptr<Data> d;
public:
    Tutor(const std::filesystem::path&,Logger);
    ~Tutor();
    static int feature(const Plan&,P);
    void finish(const MatchTrace&,bool infinite,bool win,double end);
    double bonus(bool infinite,int feature)const;
    void order(const Mat&,vector<P>&,const Plan* plan=nullptr,bool infinite=false)const;
    void sample(const Mat&,P,bool,const Options&);
    static int check(int windows=0);
};
bool redGhost(const Mat&,const Mat&,P);
}
