#pragma once
#include "pilot.hpp"
#include <fstream>
namespace wp {
// Counters are scoped to one window and reset after real progress.
struct Recovery{
    int misses=0;
    double lastProgress=0;
    void success(double t){misses=0;lastProgress=t;}
    void failed(){misses=std::min(12,misses+1);}
    bool widen(double t)const{return misses>=2||(misses&&t-lastProgress>=8);}
    bool changeView()const{return misses>=3;}
    int budget(bool shared,bool preview)const{return shared?(preview?3:2):(preview?7:4);}
};
struct Budget{
    int cash,cheapest,quote;
    bool buildAvailable,alternate,underAttack,stuck;
    int towers;
    double sinceProbe,sinceUpgrade;
    bool improve()const{
        if(!towers||cash<=0||quote>cash)return false;
        if(!buildAvailable)return sinceProbe>=1.5;
        if(alternate||sinceProbe<2)return false;
        bool spare=cheapest>0&&cash>=cheapest+std::max(quote,cheapest);
        if(stuck)return true;
        if(towers==1&&!underAttack)return false;
        return spare||(underAttack&&quote>0&&sinceUpgrade>3)||(towers>=3&&sinceUpgrade>6);
    }
};
struct ViewBook{
    struct View{string key;int wins=0,losses=0;vector<P> sites;};
    vector<View> views;
    std::filesystem::path path;
    void load(){
        views.clear();if(path.empty())return;
        std::ifstream in(path);
        View v;int n;
        while(views.size()<12&&in>>v.key>>v.wins>>v.losses>>n){
            if(n<1||n>64||v.key.size()>180||v.wins<1||v.wins>10000||v.losses<0||v.losses>10000)break;
            v.sites.clear();
            for(int i=0;i<n;++i){
                P q;if(!(in>>q.x>>q.y)||q.x<1||q.x>=320||q.y<1||q.y>=180)return;
                v.sites.push_back(q);
            }
            views.push_back(v);
        }
    }
    void finish(const string& key,const vector<P>& units,bool win){
        if(key.empty()||units.empty())return;
        auto it=std::find_if(views.begin(),views.end(),[&](auto& v){return v.key==key;});
        if(it==views.end()){
            if(!win)return;
            if(views.size()==12)views.erase(views.begin());
            views.push_back({key,0,0,{}});it=views.end()-1;
        }
        if(win){
            it->wins=std::min(10000,it->wins+1);
            it->sites.assign(units.begin(),units.begin()+std::min<size_t>(64,units.size()));
        }else it->losses=std::min(10000,it->losses+1);
        if(path.empty())return;
        std::ofstream out(path);
        for(auto& v:views){
            out<<v.key<<' '<<v.wins<<' '<<v.losses<<' '<<v.sites.size();
            for(auto q:v.sites)out<<' '<<q.x<<' '<<q.y;
            out<<'\n';
        }
    }
    const View* match(const string& key)const{
        auto pos=key.rfind('_');
        if(pos==string::npos||key.size()-pos<30)return nullptr;
        const View* best=nullptr;int cost=4;
        for(auto& v:views){
            if(v.wins<=v.losses||v.key.size()!=key.size()||v.key.compare(0,pos+1,key,0,pos+1))continue;
            int mismatch=0;
            for(size_t i=pos+1;i<key.size();++i)mismatch+=key[i]!=v.key[i];
            if(mismatch<cost){best=&v;cost=mismatch;}
        }
        return best;
    }
};
}
