#include "field.hpp"
#include <iostream>
#include <fstream>
using namespace wp;
int main(){
    Mat f(599,800,CV_8UC4);
    std::ifstream in("../fight456-2.raw",std::ios::binary);
    if(!in.read((char*)f.data,800*599*4))return 1;
    auto p=analyze(f);
    if(p.blocked.empty())return 2;
    auto candidates=p.sites({},{},false,true);
    int count=int(candidates.size());
    if(count==0)return 3;
    while(candidates.size()<32)candidates.push_back(candidates.front());
    field::School net({},{});
    vector<double> times;
    for(int i=0;i<151;i++){
        auto points=candidates;
        double start=now();
        field::Map m(f,p,{});
        net.order(m,p,points,{},0,0,{});
        if(i)times.push_back((now()-start)*1000);
    }
    std::sort(times.begin(),times.end());
    std::cout<<"sites "<<count<<" n "<<times.size()<<" bytes "<<sizeof(field::Net)<<" p50 "<<times[75]<<" p95 "<<times[142]<<"\n";
}