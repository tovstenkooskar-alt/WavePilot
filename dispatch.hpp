#pragma once
#include <algorithm>
namespace wp::dispatch {
// The budget is a scheduling preference in seconds, never a click deadline.
// Replay has its own queue. Aging prevents repeated ballots starving a client.
struct Demand {
    int signal=0,units=0;
    bool pending=false,answered=false;
    double score(double age)const{
        double credit=0;
        switch(signal){
        case 4:credit=answered?.2:7.;break; // result
        case 6:credit=6.;break;             // disconnect
        case 3:credit=5.;break;             // vote
        case 5:credit=1.5;break;            // zero health
        case 1:case 2:credit=units==0?4.:units<3?1.8:1.;break;
        case 7:case 8:credit=.35;break;
        }
        if(pending)credit+=.55;
        return std::max(0.,age)+credit;
    }
};
struct Latency {
    double gap=0,held=0,focus=0;
    int count=0;
    void record(double end,double acquired,double start,double last){
        if(last>0)gap=std::max(gap,start-last);
        focus=std::max(focus,acquired-start);
        held=std::max(held,end-acquired);++count;
    }
};
inline bool test(){
    return Demand{4}.score(0)>Demand{6}.score(0)&&Demand{6}.score(0)>Demand{3}.score(0)&&
        Demand{3}.score(0)>Demand{1}.score(0)&&Demand{1}.score(0)>Demand{2,3}.score(0)&&
        Demand{7}.score(8)>Demand{6}.score(0);
}
}
