#pragma once
#include <algorithm>
namespace wp::dispatch {
// The budget is a scheduling preference in seconds, never a click deadline.
// Replay has its own queue. Aging prevents repeated ballots starving a client.
struct Demand {
    int signal=0,units=0;
    bool pending=false,answered=false;
    double score(double age,bool approaching=false,bool stalled=false)const{
        double credit=0;
        switch(signal){
        case 4:credit=answered?.2:7.;break; // result
        case 6:credit=6.;break;             // disconnect
        case 3:credit=5.;break;             // vote
        case 5:credit=1.5;break;            // zero health
        case 1:case 2:credit=units==0?4.:units<3?1.8:1.;break;
        case 7:case 8:credit=approaching?.95:stalled?0.:.35;break;
        }
        if(pending)credit+=.55;
        // After three seconds a neglected window gains one extra second
        // per second, capped to keep disconnect and replay preemption.
        return std::max(0.,age)+credit+std::clamp(age-3.,0.,3.);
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
// Do not starve the rest of the queue if a broken profile cannot
// be verified. First observation alone never reserves a recovery slot.
inline bool reserveForDisconnect(double since,double confirmed,double t){
    return since>0&&confirmed>=since+1.6&&t>=confirmed&&t-confirmed<=6.&&t-since<45.;
}
inline bool test(){
    if(reserveForDisconnect(10,0,13)||reserveForDisconnect(10,11,12)||
       !reserveForDisconnect(10,12,17)||reserveForDisconnect(10,12,19)||
       reserveForDisconnect(10,60,61))return false;
    return Demand{4}.score(0)>Demand{6}.score(0)&&Demand{6}.score(0)>Demand{3}.score(0)&&
        Demand{3}.score(0)>Demand{1}.score(0)&&Demand{1}.score(0)>Demand{2,3}.score(0)&&
        Demand{7}.score(8)>Demand{6}.score(0)&&
        Demand{7}.score(4)>Demand{1}.score(.5)&&Demand{7}.score(4)<Demand{6}.score(0)&&
        Demand{7}.score(0,true)<Demand{1}.score(0)&&
        Demand{7}.score(1.,false,true)>Demand{7}.score(0,true)&&
        Demand{7}.score(.5,true)>Demand{7}.score(.5);
}
}
