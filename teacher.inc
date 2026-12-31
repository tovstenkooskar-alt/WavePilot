// Instance-based imitation. Each saved example pairs a visual descriptor
// before an action with its duration and the view observed afterwards.
struct Demonstrations {
    struct Step {int zone,mask,ms,dx,dy,wheel;string before,after;};
    using Lesson=vector<Step>;
    vector<Lesson> clips;
    // Per-session feedback is shared by the scheduler. Indexes are invalidated on reload.
    struct Evidence {int attempts=0,passed=0;};
    static constexpr int capacity=24;
    Evidence transitions[capacity][9]{};
    Evidence crossings[capacity][9]{};
    // Keep an actual change of location distinct from a short-term landmark.
    void crossed(int clip,int zone,bool passed){
        if(clip<0||clip>=capacity||clip>=int(clips.size())||zone<=0||zone>=9)return;
        auto& e=crossings[clip][zone];
        if(e.attempts>=16){e.attempts/=2;e.passed/=2;}
        ++e.attempts;e.passed+=passed;
    }
    void grade(int clip,int zone,bool passed){
        if(clip<0||clip>=int(clips.size())||zone<0||zone>=9)return;
        auto& e=transitions[clip][zone];
        if(e.attempts>=12){e.attempts/=2;e.passed/=2;}
        ++e.attempts;e.passed+=passed;
    }
    double preference(int clip,int zone)const{
        if(clip<0||clip>=int(clips.size())||zone<0||zone>=9)return 0;
        auto e=transitions[clip][zone];
        auto c=crossings[clip][zone];
        return (2.*e.passed-e.attempts)/(4+e.attempts)+
            3.5*(2.*c.passed-c.attempts)/(2+c.attempts);
    }
    static constexpr int limit=1200;
    static bool valid(const Step& s){
        return (s.zone==plaza||s.zone==snow||s.zone==room)&&Tracks::valid(s.before)&&Tracks::valid(s.after)&&
          s.mask>=0&&s.mask<=255&&!(s.mask&32)&&(s.mask&5)!=5&&(s.mask&10)!=10&&(s.mask&192)!=192&&
          s.ms>=32&&s.ms<=240&&s.dx>=-170&&s.dx<=170&&s.dy>=-85&&s.dy<=85&&s.wheel>=-2&&s.wheel<=2&&
          (s.mask||s.dx||s.dy||s.wheel);
    }
    bool load(const std::filesystem::path& path){
        clips.clear();for(auto& row:crossings)for(auto& e:row)e={};
        for(auto& row:transitions)for(auto& e:row)e={};
        if(!std::filesystem::exists(path))return true;
        if(std::filesystem::file_size(path)>20000000)return false;
        std::ifstream in(path);int n;string tag;
        if(!(in>>tag>>n)||tag!="WPTeacher1"||n<1||n>capacity)return false;
        vector<Lesson> result;
        for(int i=0;i<n;++i){
            int count;if(!(in>>count)||count<3||count>limit)return false;
            Lesson lesson;
            for(int j=0;j<count;++j){
                Step s{};
                if(!(in>>s.zone>>s.mask>>s.ms>>s.dx>>s.dy>>s.wheel>>s.before>>s.after)||!valid(s))return false;
                lesson.push_back(s);
            }
            result.push_back(std::move(lesson));
        }
        if(in>>tag)return false;
        clips=std::move(result);return true;
    }
    bool append(const std::filesystem::path& path,const Lesson& sample){
        if(sample.size()<3||sample.size()>limit||!std::all_of(sample.begin(),sample.end(),valid)||!load(path))return false;
        if(clips.size()>=capacity)return false;
        clips.push_back(sample);
        return write(path);
    }
    bool write(const std::filesystem::path& path)const{
        if(clips.empty())return QFile::remove(QString::fromStdWString(path.wstring()));
        std::ostringstream stream;stream<<"WPTeacher1 "<<clips.size()<<"\n";
        for(auto& lesson:clips){
            stream<<lesson.size()<<"\n";
            for(auto& s:lesson)stream<<s.zone<<" "<<s.mask<<" "<<s.ms<<" "<<s.dx<<" "<<s.dy<<" "<<s.wheel<<" "<<s.before<<" "<<s.after<<"\n";
        }
        auto bytes=stream.str();QSaveFile file(QString::fromStdWString(path.wstring()));
        return file.open(QIODevice::WriteOnly)&&file.write(bytes.data(),bytes.size())==qint64(bytes.size())&&file.commit();
    }
    struct Cursor {
        int clip=-1,index=-1,miss=0,stuck=0,zone=unknown,seed=0;
        int tried=0,changes=0,actions=0,burst=0;
        bool align=false;
        int drift=0;
        double nearest=100;
        bool tentative=false;
        double progress=0,pause=0;
        string previous;
        void rotate(){
            if(clip>=0)tried|=1<<clip;
            ++changes;drift=0;tentative=false;clip=index=-1;miss=stuck=actions=burst=0;align=true;previous.clear();
        }
    };
    // Ignore HUD corners and the player silhouette only for a second,
    // constrained pass. Preserve the original score for exact alignments.
    static double scenery(const string& a,const string& b){
        if(a.size()!=280||b.size()!=280)return 100;
        int total=0;
        for(int cell=0;cell<40;++cell){
            int x=cell%8,y=cell/8;
            if((y==0&&(x<2||x>=6))||(y>=2&&(x==3||x==4)))continue;
            for(int i=cell*7;i<cell*7+7;i++)total+=std::abs(a[i]-b[i]);
        }
        return total/16.;
    }
    // Three distinct observations per client. An adjacent lesson can span
    // several short samples between two visits by the input scheduler.
    struct Trail {
        int zone=unknown;
        string older,prior,current;
        void observe(int z,const string& v){
            if(zone!=z||!Tracks::valid(v)){*this={};zone=z;}
            if(!Tracks::valid(v)||delta(current,v)<2)return;
            older=prior;prior=current;current=v;
        }
    };
    const Step* sequence(Cursor& c,const Trail& h)const{
        int z=h.zone;
        if((z!=snow&&z!=room)||h.prior.empty()||c.pause>now())return nullptr;
        if(c.zone!=z){int seed=c.seed;c={};c.zone=z;c.seed=seed;}
        int id=-1,index=-1;double best=1e6,progress=0;
        for(int k=0;k<int(clips.size());++k){
            int i=(int(clips.size())-1-k+c.seed)%int(clips.size());
            if(c.tried&(1<<i))continue;
            auto& lesson=clips[i];
            int lo=0,hi=int(lesson.size());
            while(lo<hi&&lesson[lo].zone!=z)++lo;
            hi=lo;while(hi<int(lesson.size())&&lesson[hi].zone==z)++hi;
            for(int j=lo+1;j<hi;++j){
                const auto& s=lesson[j];
                if(i==c.clip&&j<=c.index)continue;
                double f=double(j+1-lo)/(hi-lo),d=delta(h.current,s.before);
                if(d>29||scenery(h.current,s.before)>20)continue;
                if((s.dx||s.dy||s.wheel||(s.mask&~11))&&d>15)continue;
                if(c.progress>0&&f<c.progress-.12&&d>9)continue;
                double history=1e6;
                for(int u=std::max(lo,j-5);u<j;++u){
                    double p=delta(h.prior,lesson[u].before);
                    if(p>31||scenery(h.prior,lesson[u].before)>22)continue;
                    double a=0;
                    if(!h.older.empty()){
                        a=100;
                        for(int t=std::max(lo,u-5);t<u;t++)a=std::min(a,delta(h.older,lesson[t].before));
                        if(a>35)continue;
                    }
                    history=std::min(history,.58*p+.32*a+.3*(j-u-1));
                }
                if(history>25)continue;
                double cost=d+history-preference(i,z);
                if(i==c.clip&&j<=c.index+4)cost-=3;
                if(cost<best){best=cost;id=i;index=j;progress=f;}
            }
        }
        if(id<0)return nullptr;
        c.clip=id;c.index=index;c.progress=progress;c.previous=h.current;
        c.align=false;c.miss=c.drift=c.stuck=0;++c.actions;c.tentative=best>27;
        return &clips[id][index];
    }
    // Short mouse rotations in the recordings depend more on the current
    // orientation than on the preceding walk. Re-evaluate the view for them.
    const Step* squareHint(Cursor& c,const Trail& h)const{
        if(h.zone!=snow||h.prior.empty()||c.pause>now())return nullptr;
        Cursor fresh;
        if(c.zone==snow){fresh.zone=snow;fresh.tried=c.tried;}
        auto turn=predict(fresh,snow,h.current,true);
        if(turn&&!turn->mask&&delta(h.current,turn->before)<=23){
            fresh.seed=c.seed;c=fresh;return turn;
        }
        Cursor motion=c;
        auto move=sequence(motion,h);
        if(!move||!move->mask)return nullptr;
        c=motion;return move;
    }
    // An already centered portal provides independent position evidence.
    // Two DIFFERENT demonstrations must agree before borrowing a late step.
    const Step* approachStep(Cursor& c,int z,const string& view,bool centered)const{
        if(z!=plaza||!Tracks::valid(view)||c.pause>now())return nullptr;
        int support=0,id=-1,index=-1,end=0;double best=100;
        for(int i=0;i<int(clips.size());++i){
            if(c.zone==z&&(c.tried&(1<<i)))continue;
            const auto& r=clips[i];bool agrees=false;
            int last=0;while(last<int(r.size())&&r[last].zone==z)++last;
            for(int j=0;j<last;++j){
                auto& s=r[j];
                if(s.mask!=1||s.dx||s.dy||s.wheel)continue;
                double d=delta(view,s.before),a=scenery(view,s.before);
                if(d>(centered?38:29)||a>(centered?27:20))continue;
                agrees=true;
                double score=a+.25*d-(i==c.clip?.8:0)-(d>0?std::min(d*.5,preference(i,z)):0);
                if(score<best){best=score;id=i;index=j;end=last;}
            }
            support+=agrees;
        }
        if(support<2||id<0)return nullptr;
        if(c.zone!=z){int seed=c.seed;c={};c.zone=z;c.seed=seed;}
        c.clip=id;c.index=index;c.progress=double(index+1)/end;c.previous=view;
        c.align=false;c.drift=0;c.tentative=true;++c.actions;
        return &clips[id][index];
    }
    // Reacquire after a detour, even outside the old progress band. Never
    // extrapolate a turn or jump from an approximate visual match.
    const Step* relocate(Cursor& c,int z,const string& view)const{
        if((z!=snow&&z!=plaza)||!Tracks::valid(view)||now()<c.pause)return nullptr;
        struct Match {int id,j;double score,progress;};
        vector<Match> matches;
        for(int i=0;i<int(clips.size());++i){
            const auto& r=clips[i];
            int begin=0,end;
            while(begin<int(r.size())&&r[begin].zone!=z)++begin;
            end=begin;while(end<int(r.size())&&r[end].zone==z)++end;
            Match best{i,-1,100,0};
            for(int j=begin;j<end;++j){
                auto& a=r[j];
                if(a.mask!=1||a.dx||a.dy||a.wheel)continue;
                double d=delta(view,a.before),bg=scenery(view,a.before);
                if(d>35||bg>21)continue;
                double score=d+.65*bg-(d>0?std::min(d*.5,preference(i,z)):0);
                if(score<best.score)best={i,j,score,double(j+1-begin)/(end-begin)};
            }
            if(best.j>=0)matches.push_back(best);
        }
        std::sort(matches.begin(),matches.end(),[](auto a,auto b){return a.score<b.score;});
        for(auto a:matches)for(auto b:matches){
            if(a.id==b.id||std::abs(a.progress-b.progress)>.20)continue;
            c={};c.zone=z;c.clip=a.id;c.index=a.j;c.progress=a.progress;
            c.previous=view;c.tentative=true;c.actions=1;
            return &clips[a.id][a.j];
        }
        return nullptr;
    }
    const Step* predict(Cursor& c,int z,const string& view,bool stable=false)const{
        if(clips.empty()||z==unknown||!Tracks::valid(view))return nullptr;
        if(c.zone!=z){int seed=c.seed;c={};c.zone=z;c.seed=seed;}
        if(c.pause>now())return nullptr;
        c.nearest=100;c.tentative=false;
        if(!c.previous.empty()){
            c.stuck=delta(c.previous,view)<4?c.stuck+1:0;c.previous.clear();
            if(c.stuck>=2)c.rotate();
        }
        // Advance only within this leg. Never run an entire macro without new frames.
        if(!c.align&&c.clip>=0&&c.clip<int(clips.size())){
            const auto& r=clips[c.clip];
            int j=c.index+1;
            if(j>0&&j<int(r.size())&&r[j].zone==z){
                const auto& last=r[j-1];const auto& step=r[j];
                double d=std::min(delta(view,last.after),delta(view,step.before));
                bool check=c.burst>=3||last.wheel||last.dx||last.dy;
                c.nearest=d;
                if(d<=(check?28:37)||(stable&&d<39&&scenery(view,step.before)<21)){
                    c.drift=0;
                    int first=j,end=j+1;
                    while(first&&r[first-1].zone==z)--first;
                    while(end<int(r.size())&&r[end].zone==z)++end;
                    c.index=j;c.previous=view;c.miss=0;++c.actions;
                    c.burst=check?0:c.burst+1;c.progress=double(j-first+1)/(end-first);
                    return &step;
                }
                if(stable&&++c.drift<2)return nullptr;
                c.align=true;
            }
        }
        // Keep the next recorded action when visual continuity is plausible.
        // On drift, align against the same leg in every remaining demonstration.
        for(int pass=0;pass<2;++pass){
            double best=1e6;int id=-1,index=-1;double fraction=0;
            bool approximate=false;
            for(int k=0;k<int(clips.size());++k){
                int i=(k+c.seed)%int(clips.size());
                if((c.tried>>i)&1)continue;
                auto& r=clips[i];
                int first=0;while(first<int(r.size())&&r[first].zone!=z)++first;
                int end=first;while(end<int(r.size())&&r[end].zone==z)++end;
                for(int j=first;j<end;++j){
                    bool same=c.clip==i;
                    if(same&&(j<=c.index||j>c.index+(c.align?8:4)))continue;
                    double f=double(j-first)/(end-first);
                    if(c.progress>0&&(f<c.progress-.13||f>c.progress+.24))continue;
                    double d=delta(view,r[j].before);
                    bool next=same&&j==c.index+1;
                    c.nearest=std::min(c.nearest,d);
                    bool weak=d>(next?28:same?25:c.progress>0?24:23);
                    if(weak){
                        if(!stable||d>36||z==room||r[j].wheel||r[j].dx||r[j].dy||
                           !(r[j].mask&1)||r[j].mask&~11||scenery(view,r[j].before)>20)continue;
                    }
                    // Prefer a plausible start over jumping straight to the end of a new leg.
                    if(!c.progress&&f>.55&&d>16)continue;
                    double score=d+(next?-14:same?-5:0)+
                        (c.progress>0?18*std::abs(f-c.progress):3*f);
                    // Evidence can break a near tie, never open a rejected route or shift an exact match.
                    if(!same&&d>0)score-=std::min(d*.5,preference(i,z));
                    if(weak)score+=14;
                    if(score<best){approximate=weak;best=score;id=i;index=j;fraction=double(j-first+1)/(end-first);}
                }
            }
            if(id>=0){
                if(c.clip>=0&&id!=c.clip)c.rotate();
                c.drift=0;c.tentative=approximate;c.align=false;c.burst=0;c.miss=0;c.clip=id;c.index=index;++c.actions;
                c.progress=std::max(fraction,c.progress);c.previous=view;
                return &clips[id][index];
            }
            if(c.clip>=0){c.rotate();continue;}
            if(++c.miss>=3){
                c.tried=0;c.miss=0;c.pause=now()+.7;
                c.progress=std::max(0.,c.progress-.15);
            }
            break;
        }
        return nullptr;
    }
};
