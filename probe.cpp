#include "pilot.hpp"
#include <fstream>
#include <sstream>
namespace wp {
Mat raw(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in)return {};
    int pixels=in.tellg()/4;
    int w=pixels==2060*1159?2060:cvRound(std::sqrt(pixels*16./9));
    if(!w||pixels%w)return {};
    Mat f(pixels/w,w,CV_8UC4);in.seekg(0);in.read((char*)f.data,pixels*4);return f;
}
#ifdef WP_PROBE
string inspect(const Mat& f){
    std::ostringstream s;
    auto end=outcome(f);auto c=placed(f);auto p=panel(f);
    s<<"$"<<balance(f)<<" [";
    for(auto a:cards(f))s<<a.x<<":"<<a.cost<<" ";
    s<<"] "<<c.count<<"/"<<c.limit<<" vote="<<vote(f)<<" speed="<<speed(f)<<" panel="<<p.open<<","<<p.offer<<","<<p.price<<" result="<<int(end.state)<<":"<<end.yes.x<<","<<end.yes.y;
    for(int i=1;i<=2;i++){auto q=menu(f,i,4);if(q.x)s<<" menu"<<i<<"="<<q.x<<","<<q.y;}
#ifdef WP_ROUTE
    auto a=analyze(f);
    s<<" roof="<<a.roof<<" road="<<cv::countNonZero(a.road)<<" score="<<a.score<<" routes="<<a.paths.size()<<" fork="<<a.forks.size();
    for(auto& g:a.gates)s<<(g.exit?" E":" I")<<g.center.x<<","<<g.center.y<<"->"<<g.contact.x<<","<<g.contact.y;
    auto pts=a.sites({},{},true);s<<" points="<<pts.size();
    for(int i=0;i<std::min(3,int(pts.size()));i++)s<<" "<<pts[i].x<<","<<pts[i].y;
#endif
    return s.str();
}
#endif
}
#ifdef WP_PROBE
#include <iostream>
int main(int argc,char** argv){
    for(int n=1;n<argc;n++){
        auto f=wp::raw(argv[n]);if(f.empty())continue;
        std::cout<<std::filesystem::path(argv[n]).stem().string()<<" "<<wp::inspect(f)<<std::endl;
    }
}
#endif
