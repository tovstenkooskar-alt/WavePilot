#include "field.hpp"
#include "field_seed.inc"
#include <QSaveFile>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QDir>
#include <thread>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <unordered_set>

namespace wp::field {
namespace {
constexpr int limit=15000, pixels=160*90*4;
struct Example {
    uint32_t version=0x46503101,key=0;
    int x,y,slot,cost,map,good;
    Input input;
    bool valid()const{
        return version==0x46503101&&(good==0||good==1)&&x>=0&&x<320&&y>=0&&y<180&&
            std::all_of(input.begin(),input.end(),[](float f){return f>=0&&f<=1;});
    }
};
static_assert((sizeof(Example)+2*pixels+4096LL)*(limit+1)<2000000000LL);
struct Weights {uint32_t version=0x4e343701,updates=0;Net net=initial;};
struct Item {Example sample; Mat before,after;};
Mat thumb(const Mat& m){
    Mat out;cv::resize(m,out,{160,90},0,0,cv::INTER_AREA);
    for(Rect box:{Rect(0,0,160,18),Rect(0,70,160,20),Rect(0,0,50,46),Rect(122,0,38,38)})
        out(box).setTo(cv::Scalar::all(0));
    return out;
}
template<class T>bool get(QString name,T& data){
    QFile file(name);
    return file.open(QIODevice::ReadOnly)&&file.read(reinterpret_cast<char*>(&data),sizeof(T))==sizeof(T);
}
template<class T>bool put(QString name,const T& header,Mat a={},Mat b={}){
    QSaveFile file(name);
    if(!file.open(QIODevice::WriteOnly)||file.write(reinterpret_cast<const char*>(&header),sizeof(T))!=sizeof(T))return false;
    for(auto m:{a,b})if(!m.empty()&&file.write((const char*)m.data,pixels)!=pixels)return false;
    return file.commit();
}
uint32_t signature(const Observation& s){
    // No target label in the key: the same position stays in one split.
    uint32_t h=2166136261u;
    auto mix=[&](int i){h=(h^uint32_t(i))*16777619u;};
    mix(s.map);mix(s.site.x/5);mix(s.site.y/5);
    for(int i=0;i<S*K;i+=C)for(int c=3;c<=8;c++)mix(cvRound(3*s.x[i+c]));
    return h;
}
}
struct School::Impl {
    Logger log;
    QString root;
    Weights current;
    std::mutex guard;
    std::condition_variable cv;
    std::deque<Item> queue;
    std::deque<Example> samples;
    std::unordered_set<uint32_t> keys;
    int cursor=0,pending=0;
    int ranked=0,changed=0;
    bool done=false,warned=false;
    std::thread worker;
    Impl(const std::filesystem::path& data,Logger out):log(out){
        if(data.empty())return;
        root=QString::fromStdWString((data/"Field-v1").wstring())+"/";
        Weights w;
        if(get(root+"net.bin",w)&&w.version==current.version&&w.net.valid())current=w;
        worker=std::thread([this]{
            try{loop();}catch(...){if(log)log(0,"Обучение поля приостановлено · оставляю проверенные веса");}
        });
    }
    ~Impl(){
        {std::lock_guard lock(guard);done=true;}
        cv.notify_one();
        if(worker.joinable())worker.join();
    }
    QString path(int i)const{return root+QString::number(i)+".pair";}
    void remember(Example e){
        if(!keys.insert(e.key).second)return;
        samples.push_back(e);
        if(samples.size()>1024){keys.erase(samples.front().key);samples.pop_front();}
    }
    void train(){
        vector<const Example*> sets[2][2];
        for(auto& e:samples)sets[e.key%5==0][e.good].push_back(&e);
        for(int label:{0,1})if(sets[0][label].size()<8||sets[1][label].size()<3)return;
        auto loss=[&](const Net& model,int label){
            double sum=0;
            const auto& group=sets[1][label];
            for(auto p:group){
                double error=model.predict(p->input)-p->good;
                sum+=error*error;
            }
            return sum/group.size();
        };
        auto trial=current;
        std::mt19937 rnd(470+trial.updates);
        for(int i=0;i<384;i++){
            auto& g=sets[0][i%2];
            auto p=g[rnd()%g.size()];
            trial.net.fit(p->input,p->good,.0015f);
        }
        double oldBlocked=loss(current.net,0),newBlocked=loss(trial.net,0);
        double old=.5*(oldBlocked+loss(current.net,1)),next=.5*(newBlocked+loss(trial.net,1));
        // A better average is not sufficient if rejected points become less reliable.
        if(!trial.net.valid()||!std::isfinite(next)||next+.0005>=old||newBlocked>oldBlocked){
            if(log)log(0,"Поле · оставлены прежние веса · примеров "+std::to_string(samples.size()));
            return;
        }
        trial.updates++;
        if(!put(root+"net.bin",trial)){warn();return;}
        {std::lock_guard lock(guard);current=trial;}
        if(log)log(0,"Поле · обновление "+std::to_string(trial.updates)+" · ошибка на отложенных точках "+std::to_string(old)+" → "+std::to_string(next));
    }
    void warn(){
        if(!warned&&log)log(0,"Не удалось сохранить обучение поля · проверьте свободное место");
        warned=true;
    }
    void loop(){
        QDir dir(root);
        if(!dir.mkpath(".")){warn();return;}
        if(!get(root+"cursor",cursor)||cursor<0||cursor>=limit)cursor=0;
        for(int i=1024;i>0;i--){
            Example e;
            if(get(path((cursor+limit-i)%limit),e)&&e.valid())remember(e);
        }
        if(log)log(0,"Поле · в памяти "+std::to_string(samples.size())+" · обновлений "+std::to_string(current.updates));
        // Include small batches accumulated across short runs.
        int last=cursor;
        if(get(root+"trained",last)&&last>=0&&last<limit)pending=(limit+cursor-last)%limit;
        else pending=int(samples.size())%24;
        while(true){
            Item item;
            {
                std::unique_lock lock(guard);
                cv.wait(lock,[&]{return done||!queue.empty();});
                if(queue.empty())break;
                item=std::move(queue.front());queue.pop_front();
            }
            auto& e=item.sample;
            if(keys.count(e.key)||!e.valid())continue;
            // Do not exhaust the volume while collecting overnight examples.
            auto available=QStorageInfo(root).bytesAvailable();
            if(available>=0&&available<512LL*1024*1024){warn();continue;}
            if(!put(path(cursor),e,thumb(item.before),thumb(item.after))){warn();continue;}
            cursor=(cursor+1)%limit;
            if(!put(root+"cursor",cursor))warn();
            remember(e);
            if(++pending>=24){
                pending=0;train();
                if(!put(root+"trained",cursor))warn();
            }
        }
    }
};
School::School(const std::filesystem::path& p,Logger log):d(new Impl(p,log)){}
School::~School()=default;
void School::sample(const Observation& o,bool good,const Mat& after){
    if(d->root.isEmpty()||o.frame.empty()||after.empty()||o.frame.type()!=CV_8UC4||after.type()!=CV_8UC4)return;
    Example e{0x46503101,signature(o),o.site.x,o.site.y,o.slot,o.cost,o.map,int(good),o.x};
    Mat small=scaled(after).clone();
    {
        std::lock_guard lock(d->guard);
        if(d->queue.size()>=48)return;
        d->queue.push_back({e,o.frame,std::move(small)});
    }
    d->cv.notify_one();
}
void School::order(const Map& m,const Plan& plan,vector<P>& sites,const vector<P>& units,int misses,double range,const Options& opt){
    if(sites.size()<2)return;
    Net model;
    {std::lock_guard lock(d->guard);model=d->current.net;}
    const int n=std::min<int>(32,sites.size());
    const int radius=range>0?std::clamp(cvRound(range*1.6),22,48):32;
    // Merge overlapping path segments. Several routes often share the same last bend.
    std::array<bool,40*23> seen{};
    vector<P> openPath;
    for(const auto& path:plan.paths)for(auto p:path){
        if(unsigned(p.x)>=320||unsigned(p.y)>=180)continue;
        int k=(p.y/8)*40+p.x/8;
        if(seen[k]||near(p,units,radius*.76))continue;
        seen[k]=true;openPath.push_back(p);
    }
    struct Rank {P point;double merit;};
    vector<Rank> order;
    double baseline=-1e9;P withoutNet{};
    for(int i=0;i<n;i++){
        P q=sites[i];
        double road=0,free=0;
        for(int y=std::max(0,q.y-radius);y<std::min(180,q.y+radius);y+=4)
        for(int x=std::max(0,q.x-radius);x<std::min(320,q.x+radius);x+=4){
            if(!plan.road.at<uchar>(y,x)||dist(q,{x,y})>radius)continue;
            road++;
            if(!near({x,y},units,radius*.76))free++;
        }
        double prob=model.predict(m.input(q));
        double neural=(std::abs(prob-.5)<.09?0:(prob-.5))*(misses?9:17);
        double quality=0;
        quality+=std::min(11.,road*.14)+std::min(7.,free*.16);
        int fresh=0;
        for(auto p:openPath)if(dist(p,q)<=radius)++fresh;
        quality+=std::min(5.,fresh*.55);
        quality+=near(q,m.enemies,radius)?1.5:0;
        quality+=near(q,units,11)?-9:near(q,units,25)?2:0;
        for(auto g:plan.gates)if(g.exit&&dist(g.contact,q)<radius&&!near(g.contact,units,radius))
            quality+=opt.infinite?6:5;
        quality-=i*.58;
        if(quality>baseline){baseline=quality;withoutNet=q;}
        order.push_back({q,quality+neural});
    }
    std::stable_sort(order.begin(),order.end(),[](auto& a,auto& b){return a.merit>b.merit;});
    for(int i=0;i<n;i++)sites[i]=order[i].point;
    // Counts only the contribution to ranking, before any click or purchase.
    ++d->ranked;
    if(sites.front()!=withoutNet)++d->changed;
    if(d->log&&(d->ranked==1||d->ranked%20==0))
        d->log(0,"Поле · сеть изменила первую рекомендацию "+std::to_string(d->changed)+
            " из "+std::to_string(d->ranked)+" сравнений до проверки места");
}
int School::check(){
    QTemporaryDir tmp;
    if(!tmp.isValid()||!initial.valid())return 1;
    auto path=std::filesystem::path(tmp.path().toStdWString());
    Plan p;p.road=Mat::zeros(180,320,CV_8U);p.road.colRange(145,156).setTo(255);p.blocked=p.road.clone();
    Mat f(180,320,CV_8UC4,cv::Scalar::all(90));
    Map a(f,p,{}),b(f,p,{{240,100}});
    auto x=a.input({132,95});
    if(x==b.input({132,95})||a.frame.at<B>(0,0)[0]||f.at<B>(0,0)[0]!=90)return 2;
    {
        School model(path,{});
        vector<P> sites{{135,90},{240,100}};
        model.order(b,p,sites,{{240,100}},0,0,{});
        if(sites.front()!=P(135,90))return 3;
        // Two empty sites with equal map pixels. A reachable path beats empty floor.
        Plan lanes;lanes.road=Mat::zeros(180,320,CV_8U);lanes.blocked=lanes.road.clone();
        lanes.paths={{{208,72},{208,80},{208,88},{208,96},{208,104},{208,112}}};
        Map neutral(f,lanes,{});
        sites={{100,90},{200,90}};
        model.order(neutral,lanes,sites,{},0,0,{});
        if(sites.front()!=P(200,90))return 9;
        for(int i=0;i<36;i++){
            P q(i%2?132:149,90);
            model.sample({a.frame,a.input(q),q,1,300,i},i%2,f);
        }
    }
    // A validated snapshot survives restarts; corrupt parameters must be ignored.
    Weights saved;saved.updates=8;saved.net.offset+=.01f;
    if(!put(tmp.path()+"/Field-v1/net.bin",saved))return 6;
    {
        School restored(path,{});
        if(restored.d->current.updates!=8||restored.d->current.net.offset!=saved.net.offset)return 7;
    }
    saved.net.bias[0]=std::numeric_limits<float>::infinity();
    if(!put(tmp.path()+"/Field-v1/net.bin",saved))return 8;
    School verify(path,{});
    if(verify.d->current.updates||!verify.d->current.net.valid())return 9;
    Example e;
    if(!get(verify.d->path(0),e)||!e.valid()||QFileInfo(verify.d->path(0)).size()!=sizeof(e)+2*pixels)return 4;
    Net t=initial;float score=t.predict(x);
    for(int i=0;i<16;i++)t.fit(x,score<.5f,.002f);
    if(!t.valid()||std::abs(score-t.predict(x))<.000001)return 5;
    return 0;
}
}
