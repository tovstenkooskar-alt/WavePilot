#include "learning.hpp"
#include "seed.hpp"
#include <QSaveFile>
#include <QImageReader>
#include <QImage>
#include <QDir>
#include <QTemporaryDir>
#include <QDateTime>
#include <random>
#include <sstream>
#include <numeric>
#include <cstring>
namespace wp {
namespace {
constexpr int N=18,K=8,offset=(N+1)*K,capacity=1024;
using Vec=std::array<float,N>;
using Hidden=std::array<float,K>;
struct Example{Vec x;int label;unsigned key;};
Vec extract(const Mat& m,P q){
    Vec v{};int ix=0;
    for(int r:{3,8,16}){
        double sums[3]={},contrast=0,light=0,square=0,edge=0;
        for(int y=q.y-r;y<=q.y+r;y++){
            auto row=m.ptr<B>(y);
            double prev=0;
            for(int x=q.x-r;x<=q.x+r;x++){
                B c=row[x];
                for(int k=0;k<3;k++)sums[k]+=c[k];
                double l=(c[0]+c[1]+c[2])/3.;
                light+=l;square+=l*l;contrast+=peak(c)-low(c);
                if(x!=q.x-r)edge+=std::abs(l-prev);
                prev=l;
            }
        }
        double n=(2*r+1)*(2*r+1);
        for(double s:sums)v[ix++]=s/n/128-1;
        v[ix++]=std::min(2.,std::sqrt(std::max(0.,square/n-light*light/n/n))/32)-.5;
        v[ix++]=contrast/n/64-.5;
        v[ix++]=edge/n/18-.4;
    }
    return v;
}
struct Net{
    std::array<float,161> w;
    Net(){std::copy_n(initial,w.size(),w.begin());}
    float score(const Vec& x,Hidden* h=nullptr)const{
        float z=w.back();
        for(int k=0;k<K;k++){
            const float* t=w.data()+k*(N+1);
            float a=std::tanh(std::inner_product(x.begin(),x.end(),t,t[N]));
            if(h)(*h)[k]=a;
            z+=a*w[offset+k];
        }
        return 1.f/(1.f+std::exp(-z));
    }
    void step(const Example& e,float rate){
        Hidden h;
        float delta=rate*(e.label-score(e.x,&h));
        for(int k=0;k<K;k++){
            float u=delta*w[offset+k]*(1-h[k]*h[k]);
            float* t=w.data()+k*(N+1);
            for(int i=0;i<N;i++)t[i]+=u*e.x[i];
            t[N]+=u;
            w[offset+k]+=delta*h[k];
        }
        w.back()+=delta;
    }
};
unsigned hashPatch(const Mat& m){
    unsigned key=2166136261u;
    for(int y=1;y<33;y+=4)for(int x=1;x<33;x+=4){
        B c=m.at<B>(y,x);
        for(int k=0;k<3;k++)key=(key^(c[k]>>4))*16777619u;
    }
    return key;
}
bool inside(P q){return q.x>=16&&q.x<304&&q.y>=44&&q.y<=136;}
QString fileName(int n){return QString("site-%1.png").arg(n,4,10,QChar('0'));}
}
struct Tutor::Data{
    Logger log;
    Net net;
    QString folder;
    std::map<int,Example> rows;
    int pos=0,added=0;
    bool writable=false;
    struct Value{double sum=0;int n=0;};
    std::array<Value,128> value{};
    struct Opening {std::array<Value,2> result{};int assigned=0;};
    std::map<string,Opening> openings;
    Data(const std::filesystem::path& path,Logger l):log(l){
        if(path.empty())return;
        folder=QString::fromStdWString((path/"Sites-v1").wstring());
        if(!QDir().mkpath(folder)){log(0,"Нет доступа к папке обучения · работает базовая модель");return;}
        writable=true;
        QFile stats(folder+"/outcomes-v1.txt");
        if(stats.open(QIODevice::ReadOnly)&&stats.size()<16384){
            std::istringstream input(stats.readAll().toStdString());
            int k,n;double sum;
            while(input>>k>>n>>sum)if(k>=0&&k<128&&n>0&&n<=200&&std::isfinite(sum)&&std::abs(sum)<=n)
                value[k]={sum,n};
        }
        QFile book(folder+"/openings-v1.txt");
        if(book.open(QIODevice::ReadOnly)&&book.size()<65536){
            std::istringstream input(book.readAll().toStdString());
            string k;int arm,n;double sum;
            while(input>>k>>arm>>n>>sum)if(k.size()<96&&arm>=0&&arm<2&&n>0&&n<=200&&
                std::isfinite(sum)&&sum>=0&&sum<=n)openings[k].result[arm]={sum,n};
        }
        QFile weights(folder+"/model.bin");
        bool local=false;
        if(weights.open(QIODevice::ReadOnly)&&weights.size()==sizeof(net.w)){
            Net disk;
            if(weights.read(reinterpret_cast<char*>(disk.w.data()),sizeof(disk.w))==sizeof(disk.w)&&
               std::all_of(disk.w.begin(),disk.w.end(),[](float v){return std::isfinite(v)&&std::abs(v)<20;})){
                net=disk;local=true;
            }
        }
        qint64 latest=-1;
        for(auto& info:QDir(folder).entryInfoList({"site-????.png"},QDir::Files|QDir::NoSymLinks)){
            bool ok=false;
            int id=info.fileName().mid(5,4).toInt(&ok);
            if(!ok||id>=capacity||id<0||info.size()>16384)continue;
            QImageReader reader(info.absoluteFilePath(),"png");
            if(reader.size()!=QSize(33,33))continue;
            auto pic=reader.read();
            auto label=pic.text("valid");
            if(pic.isNull()||(label!="0"&&label!="1"))continue;
            pic=pic.convertToFormat(QImage::Format_RGB32);
            Mat m(33,33,CV_8UC4,pic.bits(),pic.bytesPerLine());
            rows[id]={extract(m,{16,16}),label.toInt(),hashPatch(m)};
            if(info.lastModified().toMSecsSinceEpoch()>latest){
                latest=info.lastModified().toMSecsSinceEpoch();pos=(id+1)%capacity;
            }
        }
        log(0,string("Гибрид · ")+(local?"локальная":"стартовая")+" модель · примеров "+std::to_string(rows.size()));
    }
    void fail(){
        writable=false;log(0,"Ошибка записи · сбор остановлен, прежняя модель сохранена");
    }
    bool train(){
        vector<Example> train[2],valid[2];
        for(auto& [id,e]:rows)(e.key%5==0?valid:train)[e.label].push_back(e);
        for(int j:{0,1})if(train[j].size()<8||valid[j].size()<3)return false;
        Net candidate=net;
        std::mt19937 rng(1729+rows.size());
        for(int epoch=0;epoch<12;epoch++){
            for(auto& group:train)std::shuffle(group.begin(),group.end(),rng);
            for(size_t n=0;n<std::max(train[0].size(),train[1].size());n++)
                for(int j:{0,1})candidate.step(train[j][n%train[j].size()],.006f);
        }
        auto loss=[&](Net& m,int j){
            double v=0;
            for(auto& e:valid[j]){double diff=m.score(e.x)-e.label;v+=diff*diff;}
            return v/valid[j].size();
        };
        double a=loss(net,0),b=loss(net,1),c=loss(candidate,0),d=loss(candidate,1);
        if(!(c+d+.002<a+b&&c<=a+.03&&d<=b+.03)){
            log(0,"Обучение · проверка не показала улучшения, оставлена прежняя модель");return false;
        }
        QSaveFile file(folder+"/model.bin");
        if(!file.open(QIODevice::WriteOnly)||file.write(reinterpret_cast<const char*>(candidate.w.data()),sizeof(candidate.w))!=sizeof(candidate.w)||!file.commit()){
            fail();return false;
        }
        net=candidate;
        log(0,"Обучение · обновлена модель мест · отложено для проверки "+std::to_string(valid[0].size()+valid[1].size()));
        return true;
    }
};
Tutor::Tutor(const std::filesystem::path& p,Logger log):d(std::make_unique<Data>(p,log)){}
Tutor::~Tutor()=default;
int Tutor::feature(const Plan& plan,P q){
    double range=999;
    for(auto g:plan.gates)if(g.exit)range=std::min(range,dist(g.contact,q));
    Rect area=Rect(q.x-17,q.y-17,35,35)&Rect(0,0,320,180);
    int coverage=std::min(3,cv::countNonZero(plan.road(area))/95);
    return coverage+4*std::min(3,int(range/16))+16*int(near(q,plan.forks,25))+32*int(plan.ring);
}
double Tutor::bonus(bool infinite,int key)const{
    if(key<0||key>=64)return 0;
    auto v=d->value[key+64*int(infinite)];
    return v.n<2?0.:.19*v.sum/(v.n+4.);
}
// Two choices at the same decision point. Only completed, confirmed
// choices receive credit. Untried choices are split across concurrent clients.
int Tutor::opening(const string& key){
    if(!d->writable||key.empty())return -1;
    auto& o=d->openings[key];
    auto& v=o.result;
    int serial=o.assigned++;
    if(v[0].n<2||v[1].n<2){
        if(v[0].n>=2)return 1;
        if(v[1].n>=2)return 0;
        return (serial+v[0].n+v[1].n)%2;
    }
    auto score=[&](int i){
        return v[i].sum/v[i].n+.28*std::sqrt(std::log(1.+v[0].n+v[1].n)/v[i].n);
    };
    return score(1)>score(0);
}
void Tutor::finish(const MatchTrace& match,bool infinite,bool win,double end){
    if(!d->writable||!match.start||match.points.empty())return;
    if(match.executed>=0&&match.executed<2&&!match.openingKey.empty()&&end-match.start>=12){
        auto& v=d->openings[match.openingKey].result[match.executed];
        if(v.n>=200){v.sum*=.5;v.n=100;}
        double duration=std::clamp((end-match.start)/(infinite?600.:240.),0.,1.);
        double reward=win?1.:match.progress(duration,infinite)*(infinite?1.:.35);
        v.sum+=reward;++v.n;
        std::ostringstream text;
        for(auto& [key,entry]:d->openings)for(int i=0;i<2;i++){
            auto r=entry.result[i];if(r.n)text<<key<<" "<<i<<" "<<r.n<<" "<<r.sum<<"\n";
        }
        QSaveFile out(d->folder+"/openings-v1.txt");
        auto bytes=text.str();
        if(!out.open(QIODevice::WriteOnly)||out.write(bytes.data(),bytes.size())!=qint64(bytes.size())||!out.commit())
            d->log(0,"Не удалось записать опыт начала матча");
        else d->log(0,"Старт "+match.openingKey+(match.executed?" · улучшение":" · ещё юнит")+" · матчей "+std::to_string(v.n));
    }
    std::array<double,64> sums{};std::array<int,64> counts{};
    for(auto& site:match.points){
        double age=end-site.time;
        if(age<12||site.feature<0||site.feature>=64)continue;
        double duration=std::min(1.,(end-match.start)/(infinite?600.:360.));
        double survival=std::min(1.,age/180.);
        double hp=(site.hp>0&&match.hp>0)?1.-2.*std::clamp((site.hp-match.hp)/100.,0.,1.):0.;
        double reward=.35*(win?1.:-1.)+.25*(2*match.progress(duration,infinite)-1)+.20*(2*survival-1)+.20*hp;
        if(infinite&&match.wave>=50&&duration>=.5&&match.points.size()>=3&&age>=90)
            reward+=.35;
        // Use the short-term team outcome too. Late waves should not erase a good opening.
        if(site.hp>0&&site.earlyHp>0&&site.lateHp>0){
            auto defense=[](int start,int end){return 1.-2.*std::clamp((start-end)/40.,0.,1.);};
            double held=.6*defense(site.hp,site.earlyHp)+.4*defense(site.earlyHp,site.lateHp);
            reward=.7*reward+.3*held;
        }
        sums[site.feature]+=std::clamp(reward,-1.,1.);
        counts[site.feature]++;
    }
    int changed=0;
    for(int i=0;i<64;i++)if(counts[i]){
        auto& v=d->value[i+64*int(infinite)];
        if(v.n>=200){v.sum*=.5;v.n=100;}
        v.sum+=sums[i]/counts[i];v.n++;changed++;
    }
    if(!changed)return;
    std::ostringstream data;
    for(int i=0;i<128;i++)if(d->value[i].n)data<<i<<" "<<d->value[i].n<<" "<<d->value[i].sum<<"\n";
    QSaveFile file(d->folder+"/outcomes-v1.txt");
    auto str=data.str();
    if(!file.open(QIODevice::WriteOnly)||file.write(str.data(),str.size())!=qint64(str.size())||!file.commit()){
        d->log(0,"Не удалось сохранить статистику расстановки");return;
    }
    d->log(0,"Опыт расстановки · групп "+std::to_string(changed)+" · секунд "+std::to_string(int(end-match.start))+" · последнее здоровье "+(match.hp<0?"?":std::to_string(match.hp)+"%"));
}
void Tutor::order(const Mat& frame,vector<P>& sites,const Plan* plan,bool infinite)const{
    // At most eight alternatives compete. No network output can create a click target.
    if(sites.size()<2)return;
    auto f=scaled(frame);
    vector<std::pair<float,P>> keys;
    for(int i=0;i<std::min(8,int(sites.size()));i++){
        P q=sites[i];
        if(!inside(q))return;
        keys.emplace_back(d->net.score(extract(f,q))-.072f*i+(plan?bonus(infinite,feature(*plan,q)):0.),q);
    }
    std::stable_sort(keys.begin(),keys.end(),[](auto a,auto b){return a.first>b.first;});
    for(size_t i=0;i<keys.size();i++)sites[i]=keys[i].second;
}
void Tutor::sample(const Mat& frame,P q,bool success,const Options& options){
    if(!d->writable||!inside(q))return;
    // Keep chat, leaderboards and the card strip outside saved training samples.
    if((q.x<102&&q.y<95)||(q.x>246&&q.y<78)||q.y>126)return;
    auto m=scaled(frame)(Rect(q.x-16,q.y-16,33,33)).clone();
    auto key=hashPatch(m);
    for(auto& [id,e]:d->rows)if(e.key==key)return;
    QImage pic(m.data,33,33,int(m.step),QImage::Format_RGB32);
    pic=pic.copy();
    pic.setText("valid",success?"1":"0");
    pic.setText("mode",options.infinite?"Endless":QString("%1.%2").arg(options.world).arg(options.level));
    QSaveFile file(d->folder+"/"+fileName(d->pos));
    if(!file.open(QIODevice::WriteOnly)||!pic.save(&file,"PNG")||file.size()>16384||!file.commit()){d->fail();return;}
    d->rows[d->pos]={extract(m,{16,16}),int(success),key};
    d->pos=(d->pos+1)%capacity;
    d->added++;
    if(d->added==1||d->added%12==0){
        int good=0;
        for(auto& [id,e]:d->rows)good+=e.label;
        d->log(0,"Примеры мест · приняты "+std::to_string(good)+" · запрещены "+std::to_string(d->rows.size()-good));
        if(d->rows.size()>=24)d->train();
    }
}
bool redGhost(const Mat& before,const Mat& after,P q){
    if(!inside(q))return false;
    auto b=scaled(before),a=scaled(after);
    int body=0,feet=0,green=0,lines=0;
    for(int y=-9;y<=1;y++){
        int n=0;
        for(int x=-4;x<=4;x++){
            P t=q+P(x,y);B c=a.at<B>(t),old=b.at<B>(t);
            green+=c[1]>75&&c[1]>2*std::max(c[2],c[0])&&c[1]>old[1]+30;
            if(c[2]>100&&std::max(c[0],c[1])<.31*c[2]&&old[2]<.65*c[2]){
                n++;body+=y<-2;feet+=y>=-2;
            }
        }
        lines+=n>0;
    }
    return lines>=5&&body>=8&&feet>=3&&green<3;
}
int Tutor::check(int windows){
    QTemporaryDir tmp;
    if(!tmp.isValid())return 100;
    auto dir=tmp.path().toStdWString();
    auto silent=[](int,const string&){};
    Tutor t(dir,silent);
    Mat f(180,320,CV_8UC4,cv::Scalar(140,160,120,255));
    P p(122,73);
    auto red=f.clone();red(Rect(119,65,6,9)).setTo(cv::Scalar(5,5,220,255));
    if(!redGhost(f,red,p)||redGhost(red,red,p))return 101;
    auto start=now();
    if(windows>0){
        for(int n=0;n<windows*100;n++){
            vector<P> sites={{45,64},{69,94},{74,64},{61,46},{140,102},{60,55},{120,80},{95,90}};
            t.order(f,sites);if(sites.size()!=8)return 110;
        }
        fprintf(stderr,"%d windows, 100 passes, %.2f ms ranking only\\n",windows,(now()-start)*1000);
        return 0;
    }
    for(int i=0;i<120;i++){
        bool valid=i%2;
        f.setTo(valid?cv::Scalar(12,10,9,255):cv::Scalar(145,150,155,255));
        f.at<B>(p+P(-15,-15))=B((i%16)*16,(i/16)*16,0,255);
        t.sample(f,p,valid,{});
        t.sample(f,p,valid,{});
    }
    MatchTrace match;
    match.observe(100,1);match.observe(100,2);
    match.points.push_back({3,5,match.hp});
    match.observe(5,6);
    if(match.hp!=100)return 135;
    t.finish(match,true,true,605);t.finish(match,true,true,605);
    if(t.bonus(true,3)<=0||t.bonus(false,3)!=0)return 136;
    match.observe(5,7);
    t.finish(match,false,false,32);t.finish(match,false,false,32);
    if(t.bonus(false,3)>=0)return 137;
    if(t.opening("1.1-300")!=0||t.opening("1.1-300")!=1)return 143;
    match.openingKey="1.1-300";
    for(int k:{0,1,0,1}){match.executed=k;t.finish(match,false,k==1,60);}
    Tutor loaded(dir,silent);
    if(loaded.opening("1.1-300")!=1||loaded.opening("1.2-300")!=0)return 144;
    if(loaded.bonus(true,3)<=0||loaded.bonus(false,3)>=0)return 138;
    if(loaded.d->rows.size()!=120)return 102;
    if(t.d->net.w!=loaded.d->net.w||t.d->net.w==Net{}.w)return 103;
    return 0;
}
}
