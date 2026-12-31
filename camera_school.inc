#pragma once
#include <QSaveFile>
#include <fstream>
#include <sstream>
#include <cmath>
namespace wp {
// Only lane masks and gate contacts, never images, unit IDs or account data.
// A prior can break ties between legal candidates, never generate a site.
struct StrongOpenings {
    struct Spot {
        int wave=0;
        P q{};
        std::array<float,54> cells{};
    };
    vector<Spot> items;
    std::filesystem::path file;
    static Spot encode(P q,const field::Input& x){
        Spot spot;spot.q=q;
        int n=0;
        for(int i=2*field::K;i<field::S*field::K;i+=field::C)
            for(int c:{3,5,6})spot.cells[n++]=x[i+c];
        return spot;
    }
    void read(const std::filesystem::path& path){
        std::ifstream in(path);Spot s;
        while(items.size()<48&&in>>s.wave>>s.q.x>>s.q.y){
            if(s.wave<40||s.wave>999||s.q.x<=0||s.q.x>=320||s.q.y<=0||s.q.y>=180)return;
            for(float& x:s.cells)if(!(in>>x)||!std::isfinite(x)||x<0||x>1)return;
            items.push_back(s);
        }
    }
    void load(const std::filesystem::path& root){
        file=root/"openings-endless-v1.txt";items.clear();read(file);
        if(items.empty()){
            auto local=qEnvironmentVariable("LOCALAPPDATA");
            if(!local.isEmpty())read(std::filesystem::path(local.toStdWString())/"WavePilot4"/"rc13-openings-endless.txt");
        }
    }
    bool remember(vector<Spot> spots,int wave){
        if(spots.empty()||wave<40||file.empty())return false;
        auto next=items;
        for(auto s:spots){
            s.wave=wave;
            auto same=std::find_if(next.begin(),next.end(),[&](const Spot& a){
                return dist(a.q,s.q)<5&&similar(a,s);
            });
            if(same==next.end())next.push_back(s);
            else if(same->wave<=wave)*same=s;
        }
        while(next.size()>48)next.erase(next.begin());
        std::ostringstream out;
        for(const auto& s:next){
            out<<s.wave<<" "<<s.q.x<<" "<<s.q.y;
            for(auto x:s.cells)out<<" "<<x;
            out<<"\n";
        }
        QSaveFile save(QString::fromStdWString(file.wstring()));
        auto str=out.str();
        if(!save.open(QIODevice::WriteOnly)||save.write(str.data(),str.size())!=qint64(str.size())||!save.commit())return false;
        items=std::move(next);return true;
    }
    static bool similar(const Spot& a,const Spot& b){
        double local=0,roads=0,exits=0,entries=0,signal=0;
        for(int k=0;k<27;++k)local+=std::abs(a.cells[k]-b.cells[k]);
        for(int k=27;k<54;k+=3){
            roads+=std::abs(a.cells[k]-b.cells[k]);
            exits+=std::abs(a.cells[k+1]-b.cells[k+1]);
            entries+=std::abs(a.cells[k+2]-b.cells[k+2]);
            signal+=std::min(a.cells[k+1],b.cells[k+1]);
        }
        return signal>.06&&exits<.055&&entries<.10&&roads<.22&&local<.85;
    }
    int prefer(const field::Map& scene,vector<P>& sites)const{
        if(items.empty()||sites.size()<2)return 0;
        auto winner=sites.end();int wave=0;double best=0;
        for(auto i=sites.begin();i!=sites.end();++i){
            auto s=encode(*i,scene.input(*i));
            for(const auto& a:items){
                double d=dist(*i,a.q);
                if(d>11||!similar(a,s))continue;
                double score=12-d+std::min(100,a.wave)*.03;
                if(score>best){best=score;winner=i;wave=a.wave;}
            }
        }
        if(winner==sites.end()||winner==sites.begin())return 0;
        std::rotate(sites.begin(),winner,winner+1);return wave;
    }
};
// Normalized radial basis network. Each labelled demonstration adds one
// centre. Outputs are local reward estimates for demonstrated actions.
struct CameraSchool{
    struct Sample{string view;int dx=0,dy=0,wheel=0;double reward=0;string context="-";int opening=-1;};
    std::vector<Sample> samples;
    std::filesystem::path file;
    ViewBook known;
    StrongOpenings openings;
    // Old per-window records contain terminal poses only, never infer a turn from them.
    void importViews(const Options& o,const std::filesystem::path& data){
        string suffix=o.infinite?"endless":std::to_string(o.world)+"."+std::to_string(o.level);
        for(int i=1;i<=12;i++){
            ViewBook old;
            old.path=data/("window"+std::to_string(i)+"-"+suffix+".views");
            old.load();
            for(auto& v:old.views)if(v.wins>v.losses&&!known.match(v.key)){
                if(known.views.size()==12)known.views.erase(known.views.begin());
                known.views.push_back(v);
            }
        }
    }
    static string key(const Options& o){
        return o.infinite?"endless":std::to_string(o.world)+"-"+std::to_string(o.level);
    }
    static string encode(const Mat& frame,const Plan& plan){
        if(frame.type()!=CV_8UC4||frame.empty()||plan.road.size()!=cv::Size(320,180))return {};
        Mat small;cv::resize(frame,small,{16,12},0,0,cv::INTER_AREA);
        string s;
        for(int y=3;y<9;y++)for(int x=1;x<15;x++){
            B c=small.at<B>(y,x);
            s+=char('A'+std::min(7,peak(c)/32));
            s+=plan.road.at<uchar>(15*y+7,20*x+10)?'H':'A';
        }
        return s;
    }
    static double distance(const string& a,const string& b){
        if(a.size()!=168||b.size()!=168)return 100;
        double d=0;
        for(size_t i=0;i<a.size();i++){int v=int(a[i])-int(b[i]);d+=v*v;}
        return d/84;
    }
    static bool valid(const Sample& s){
        bool terminal=s.context!="-";
        if(terminal){
            if(s.dx||s.dy||s.wheel||s.opening<0||s.opening>1||s.context.empty()||
                s.context.size()>100||s.context.find_first_not_of("0123456789.-endls")!=string::npos)return false;
        }else if(s.opening!=-1||(!s.dx&&!s.dy&&!s.wheel))return false;
        return s.view.size()==168&&s.view.find_first_not_of("ABCDEFGH")==string::npos&&
            s.dx>=-152&&s.dx<=152&&s.dy>=-66&&s.dy<=66&&s.wheel>=-4&&s.wheel<=2&&
            s.reward>=0&&s.reward<=1;
    }
    void load(std::filesystem::path p){
        file=p;samples.clear();std::ifstream in(p);Sample s;
        while(samples.size()<768&&in>>s.view>>s.dx>>s.dy>>s.wheel>>s.reward>>s.context>>s.opening)
            if(valid(s))samples.push_back(s);
    }
    // A portal contradicted by a blue entrance on the clean recheck
    // discredits the move that led to it, even if the match later succeeds.
    bool rejectMove(std::vector<Sample>& path){
        if(path.empty())return false;
        Sample bad=path.back();path.pop_back();
        return train({bad},0.);
    }
    bool train(const std::vector<Sample>& path,double reward,const string& finalView={},
               const string& deck={},int action=-1,double strategyReward=0){
        // Only one vote per similar state in a match, keeping its last action.
        for(size_t i=0;i<path.size();i++){
            auto s=path[i];bool repeat=false;
            for(size_t j=i+1;j<path.size();j++)if(distance(s.view,path[j].view)<2.5){repeat=true;break;}
            if(repeat)continue;
            s.reward=reward*std::pow(.94,double(path.size()-1-i));
            if(valid(s))samples.push_back(s);
        }
        Sample opening{finalView,0,0,0,strategyReward,deck,action};
        if(valid(opening))samples.push_back(opening);
        if(samples.size()>768)samples.erase(samples.begin(),samples.end()-768);
        if(file.empty())return true;
        std::ostringstream out;
        for(auto& s:samples)out<<s.view<<" "<<s.dx<<" "<<s.dy<<" "<<s.wheel<<" "<<s.reward<<" "<<s.context<<" "<<s.opening<<"\n";
        auto str=out.str();QSaveFile save(QString::fromStdWString(file.wstring()));
        return save.open(QIODevice::WriteOnly)&&save.write(str.data(),str.size())==qint64(str.size())&&save.commit();
    }
    std::optional<Sample> predict(const string& view,const string& context="-")const{
        struct Value{double sum=0,weight=0;int strong=0,strikes=0;};
        std::map<std::array<int,4>,Value> outputs;

        for(auto it=samples.rbegin();it!=samples.rend();++it){
            auto& s=*it;
            if(s.context!=context)continue;
            double d=distance(view,s.view);if(d>3.5)continue;
            // Recent failures outweigh old demonstrations at the same pose.
            auto& out=outputs[{s.dx,s.dy,s.wheel,s.opening}];
            if(out.strikes>=3)continue;
            if(context=="-"&&d<1.6&&s.reward<.25)++out.strikes;
            double w=std::exp(-.55*d);
            out.sum+=w*s.reward;out.weight+=w;out.strong+=s.reward>=.52&&d<2.5;
        }
        double best=.45;std::optional<Sample> action;
        for(auto& [a,v]:outputs){
            double score=v.sum/(v.weight+.25);
            if(v.strong>=2&&v.weight>=.8&&score>best){
                best=score;action=Sample{view,a[0],a[1],a[2],score,context,a[3]};
            }
        }
        return action;
    }
};
}
