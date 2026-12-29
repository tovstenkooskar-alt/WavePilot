#pragma once
#include <QSaveFile>
#include <fstream>
#include <sstream>
#include <cmath>
namespace wp {
// Normalized radial basis network. Each labelled demonstration adds one
// centre. Outputs are local reward estimates for demonstrated actions.
struct CameraSchool{
    struct Sample{string view;int dx=0,dy=0,wheel=0;double reward=0;string context="-";int opening=-1;};
    std::vector<Sample> samples;
    std::filesystem::path file;
    ViewBook known;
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
