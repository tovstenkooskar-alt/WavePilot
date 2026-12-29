#pragma once
#include "pilot.hpp"
namespace wp {
// A sent click is never a successful purchase by itself.
struct UpgradeProof{
    int cash,cost,debits=0;
    bool observe(int value,bool changed){
        debits=(value>=0&&cash-value>=std::max(1,cost/3))?debits+1:0;
        return changed||debits>=2;
    }
};
struct ButtonGuard{
    int attempts=0;
    double due=0;
    bool allow(double t)const{return attempts<4&&t>=due;}
    void sent(double t){due=t+std::min(6.,.8*(1<<attempts));++attempts;}
    void reset(){attempts=0;due=0;}
};
bool saveFailure(const std::filesystem::path&,int,int,const string&,const Mat&);
}
