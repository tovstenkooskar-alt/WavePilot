// Included inside wp to exercise the internal Session and replay fixtures.
int testSessions(const std::filesystem::path& data){
    if(auto dir=qEnvironmentVariable("WP_RC2_FIXTURES");!dir.isEmpty()){
        for(auto name:{"upgrade","playing","waiting","plaza","hall"}){
            auto img=QImage(dir+"/"+name+".png").convertToFormat(QImage::Format_ARGB32);
            if(img.isNull())return 1301;
            for(auto size:{cv::Size(960,540),cv::Size(800,599),cv::Size(1280,720),cv::Size(1920,1080)}){
                Mat f;cv::resize(Mat(img.height(),img.width(),CV_8UC4,img.bits()),f,size,0,0,cv::INTER_LINEAR);
                auto p=panel(f);
                if(string(name)=="upgrade"){
                    if(!p.open||p.price!=1800||!p.offer||!crossAt(f,p.dismiss))return 1302;
                    if(!board(f)||balance(f)!=900)return 1303;
                }else if(string(name)=="playing"||string(name)=="waiting"){
                    if(healthPercent(f)<96||balance(f)!=2000||!board(f)||
                        (f.cols>=960&&waveNumber(f)!=(string(name)=="playing"?1:0)))return 1304;
                }else if(board(f)||balance(f)>=0||healthPercent(f)>=0||p.open)return 1305;
                if(string(name)=="plaza"||string(name)=="hall"){
                    auto m=lobby::normalize(f);lobby::Walker walker;
                    walker.zone=lobby::snow;
                    walker.observe(m,m);
                    auto at=walker.local(m,lobby::describe(m));
                    auto doors=lobby::queueDoors(m);
                    if(doors.count<2)return 1308;
                    if(string(name)=="plaza"){
                        if(walker.zone!=lobby::snow||at.cue!=lobby::wrongPad||walker.canReplay(at)||
                           (walker.navigate(at,lobby::describe(m),m).mask&1))return 1309;
                    }else if(walker.zone!=lobby::room||!walker.guiding(at)||at.x<155||at.x>205)return 1310;
                    fprintf(stderr,"doors=%d center=%d, ",doors.count,doors.x);
                    fprintf(stderr,"%s zone=%d scene=%d x=%d cue=%d foot=%d\n",name,walker.zone,at.scene,at.x,at.cue,at.foot);
                }
                fprintf(stderr,"%s %d: hp=%d cash=%d wave=%d board=%d lobby=%d panel=%d price=%d offer=%d X=%d,%d cross=%d\n",name,f.cols,healthPercent(f),balance(f),waveNumber(f),board(f),lobby::hud(lobby::normalize(f)),p.open,p.price,p.offer,p.dismiss.x,p.dismiss.y,p.dismiss.x&&crossAt(f,p.dismiss));
            }
        }
    }
    if(std::filesystem::exists(data/"summon500.png")){
        QImage img(QString::fromStdWString((data/"summon500.png").wstring()));
        if(img.isNull())return 1200;
        img=img.convertToFormat(QImage::Format_ARGB32);
        auto m=lobby::normalize(Mat(img.height(),img.width(),CV_8UC4,img.bits()));
        lobby::Walker route,peer;route.zone=peer.zone=lobby::snow;
        auto v=lobby::describe(m);
        if(lobby::summonSide(m)!=1)return 1201;
        auto cmd=route.shopGuard(m,m,v,10);
        if(cmd.mask!=68||peer.bypassTurn||route.shopGuard(m,m,v,11).mask!=64)return 1202;
        Mat blank=Mat::zeros(m.size(),m.type());
        if(peer.shopGuard(blank,m,v,10).mask||!peer.traps.empty())return 1203;
        for(int k:{101,102,104,108}){
            std::ifstream clip(data/"left15.raw",std::ios::binary);
            if(clip.seekg(k*480000).read((char*)m.data,480000)&&lobby::summonSide(m))return 1204;
        }
    }
    if(auto folder=qEnvironmentVariable("WAVEPILOT_TEST_OBSTACLES");!folder.isEmpty()){
        for(int i:{1,2}){
            QImage img(folder+"/window-"+QString::number(i)+"-1.png");
            if(img.isNull())return 1146;
            img=img.convertToFormat(QImage::Format_ARGB32);
            auto m=lobby::normalize(Mat(img.height(),img.width(),CV_8UC4,img.bits()));
            if(lobby::Walker::obstructed(m)!=(i==1))return 1147;
            if(i==2&&lobby::Walker::snowSteps(m)!=2)return 1148;
        }
    }
    {
        lobby::Walker a,b;a.blockedMoves=2;
        if(a.unstick(2).mask!=17||b.unstick(2).mask||a.unstick(0).mask!=4||
           a.unstick(0).mask!=18||a.unstick(0).mask)return 1149;
    }
    {
        PurchaseProof bill{{110,1200},{140,90},34243,false};
        if(bill.observe(243,false,false)||bill.observe(243,false,false)||bill.debit(243,2))return 1210;
        if(bill.observe(33043,false,false)||!bill.observe(33043,false,false))return 1211;
    }
    {
        lobby::Demonstrations bank;
        string view(280,'A'),similar(280,'B');
        bank.clips={{{lobby::snow,1,80,0,0,0,similar,view}},{{lobby::snow,2,80,0,0,0,similar,view}}};
        lobby::Demonstrations::Cursor cursor;
        if(!bank.predict(cursor,lobby::snow,view)||cursor.clip!=0)return 1219;
        bank.grade(0,lobby::snow,false);bank.grade(1,lobby::snow,true);
        cursor={};
        if(!bank.predict(cursor,lobby::snow,view)||cursor.clip!=1)return 1220;
        bank.clips[0][0].before=view;cursor={};
        if(!bank.predict(cursor,lobby::snow,view)||cursor.clip!=0)return 1221;
    }
    if(auto file=qEnvironmentVariable("WAVEPILOT_RC_LESSONS");!file.isEmpty()){
        lobby::Demonstrations bank;
        if(!bank.load(file.toStdWString())||bank.clips.empty())return 1212;
        bank.grade(0,lobby::snow,true);
        if(bank.preference(0,lobby::snow)<=0||bank.preference(0,lobby::room)!=0)return 1217;
        bank.grade(0,lobby::snow,false);bank.grade(0,lobby::snow,false);
        if(bank.preference(0,lobby::snow)>=0)return 1218;
        int zones[3]={};int total=0;
        for(auto& sequence:bank.clips){
            if(sequence.empty())return 1213;
            for(auto& item:sequence){
                total++;zones[0]+=item.zone==lobby::plaza;zones[1]+=item.zone==lobby::snow;zones[2]+=item.zone==lobby::room;
            }
        }
        fprintf(stderr,"RC lessons: %zu routes, %d actions, %d/%d/%d\n",bank.clips.size(),total,zones[0],zones[1],zones[2]);
    }
    if(auto file=qEnvironmentVariable("WAVEPILOT_TEST_LESSONS");!file.isEmpty()){
        lobby::Demonstrations bank;
        if(!bank.load(file.toStdWString())||bank.clips.size()!=5)return 1130;
        for(int i=0;i<5;i++){
            lobby::Demonstrations::Cursor seq;
            seq.seed=i;
            for(auto& step:bank.clips[i]){
                auto result=bank.predict(seq,step.zone,step.before);
                if(result!=&step)return 1140+i;
            }
            lobby::Demonstrations::Cursor a,b;
            for(int z:{lobby::plaza,lobby::snow,lobby::room}){
                a.seed=i;
                auto& r=bank.clips[i];
                auto it=std::find_if(r.begin(),r.end(),[&](auto& x){return x.zone==z;});
                if(it==r.end()||bank.predict(a,z,it->before)!=&*it||b.index!=-1)return 1131;
                a.rotate();
                int j=(i+1)%5;
                for(auto& x:bank.clips[j])if(x.zone==z){
                    if(!bank.predict(a,z,x.before)||a.clip==i)return 1132;
                    break;
                }
            }
        }
    }
    {
        CameraSchool net;string view(168,'A');
        Options a;a.world=1;a.level=1;auto b=a;b.slot=5;
        if(CameraSchool::key(a)!=CameraSchool::key(b))return 272;
        b.infinite=true;if(CameraSchool::key(a)==CameraSchool::key(b))return 273;
        QTemporaryDir tmp;if(!tmp.isValid())return 274;
        auto path=std::filesystem::path(tmp.path().toStdWString())/"camera.txt";
        net.load(path);
        vector<CameraSchool::Sample> demo={{view,86,0,-1}};
        if(!net.train(demo,1,view,"1.1-300",1,1)||net.predict(view)||net.predict(view,"1.1-300"))return 275;
        if(!net.train(demo,1,view,"1.1-300",1,1))return 276;
        CameraSchool fresh;fresh.load(path);
        auto move=fresh.predict(view);
        if(!move||move->dx!=86||move->wheel!=-1||fresh.predict(string(168,'H')))return 277;
        auto opening=fresh.predict(view,"1.1-300");
        if(!opening||opening->opening!=1||fresh.predict(view,"1.1-500"))return 279;
        for(int i=0;i<3;i++){
            auto path=demo;
            if(!fresh.rejectMove(path)||!path.empty()||fresh.rejectMove(path))return 340;
        }
        if(fresh.predict(view))return 278;
    }
    vector<Card> deck={{100,500},{140,1500},{180,2300}};
    std::map<int,Slot> slots;
    if(choose(deck,1500,slots,0)!=1)return 1;
    slots[140].update({2,2});
    if(choose(deck,1500,slots,0)!=0)return 2;
    slots[100].update({7,7});slots[180].update({12,12});
    if(choose(deck,150000,slots,0)!=-1)return 3;
    struct Fake:IO{
        vector<uintptr_t> visited;std::atomic<bool> stop=false;uintptr_t active=0;
        void activate(const Window& w,bool)override{active=w.id;visited.push_back(active);if(visited.size()>=4)stop=true;}
        Mat grab(const Window& w,bool bg)override{
            if(bg)return {};
            if(active!=w.id)throw Lost("Mixed windows");
            return Mat(180,320,CV_8UC4,cv::Scalar::all(100));
        }
        void aim(P)override{throw Lost("Unexpected input");}
        void press(P)override{throw Lost("Unexpected input");}
        void view(int,int,int)override{throw Lost("Unexpected motion");}
        void wait(int)override{}
        string backend()override{return "mock";}
    } io;
    Job one{{1,101},{}},two{{2,102},{}};
    one.opt.world=1;one.opt.level=4;two.opt.infinite=true;two.opt.slot=2;
    Session a(io,one,[](int,const string&){},nullptr,{}),b(io,two,[](int,const string&){},nullptr,{});
    a.slots=slots;a.units.push_back({{100,100}});b.memory.nice=true;
    if(!b.slots.empty()||b.upgradeTarget(10000)>=0||a.upgradeTarget(10000)!=0)return 4;
    a.units[0].deferBlind(3000,now());
    b.units.push_back({{100,100}});
    if(a.upgradeTarget(3200)!=-1||b.upgradeTarget(3200)!=0||
       a.upgradeTarget(4500)!=0||a.units[0].waiting(3000,now()+9))return 202;
    b.units.clear();a.units[0].clearBlind();
    {
        Unit u(P{100,100},114);
        u.trialCash=3000;u.retryAt=130;
        if(!u.waiting(3000,101)||u.waiting(3001,101)||u.waiting(3000,131))return 20101;
        u.maximum=true;
        if(!u.retired())return 20102;
    }
    a.units[0].maximum=true;
    a.units.push_back({{110,92},137});a.units.push_back({{126,91},183});
    if(a.upgradeTarget(700000)!=1)return 132;
    a.units[1].lastVisit=1;
    if(a.upgradeTarget(700000)!=2)return 133;
    a.units[2].maximum=true;a.units[1].maximum=true;
    if(a.upgradeTarget(700000)!=-1)return 134;
    a.reset();if(!a.slots.empty()||!a.units.empty()||!b.memory.nice)return 5;
    run(io,{one,two},io.stop,[](int,const string&){},{});
    if(io.visited!=vector<uintptr_t>{1,2,1,2})return 6;
    {
        struct Broken:Fake{
            bool external=false;
            void activate(const Window& w,bool titles)override{
                Fake::activate(w,titles);
                if(external)throw Lost("manual input");
                if(w.id==1)throw WindowUnavailable("resized");
            }
        } partial;
        run(partial,{one,two},partial.stop,[](int,const string&){},{});
        if(partial.visited!=vector<uintptr_t>{1,2,2,2})return 301;
        Broken manual;manual.external=true;
        try{run(manual,{one,two},manual.stop,[](int,const string&){},{});return 302;}
        catch(const Lost&){}
        Session s(io,one,[](int,const string&){},nullptr,{});
        s.owned={{75,80},{95,80}};
        if(!s.openingBuild(0)||s.openingBuild(-1))return 303;
        s.owned.push_back({105,80});if(s.openingBuild(1))return 304;
        s.units.push_back({{75,80},114});s.quotes[{114,1}]={500,now()+30};
        if(s.upgradeTarget(499)!=-1||s.upgradeTarget(500)!=0)return 305;
        s.reset();if(!s.quotes.empty())return 306;
    }
    {
        Recovery r;r.success(10);r.failed();if(r.widen(11))return 160;
        r.failed();if(!r.widen(11)||r.changeView())return 161;
        r.failed();if(!r.changeView()||r.budget(true,true)>=r.budget(false,true))return 162;
        r.success(20);if(r.changeView()||r.widen(45))return 163;
        Budget budget{34243,1200,1800,true,false,false,false,2,7,10};
        if(!budget.improve())return 164;
        budget.alternate=true;if(budget.improve())return 165;
        budget.buildAvailable=false;if(!budget.improve())return 166;
        budget.cash=1100;if(budget.improve())return 167;
        ViewBook book;string key="4_6_"+string(50,'0');
        book.finish(key,{{34,56}},true);
        key.back()='1';if(!book.match(key))return 168;
        key[0]='9';if(book.match(key))return 169;
        ButtonGuard b;b.sent(5);if(b.allow(5.1)||!b.allow(6))return 170;
    }
    MatchTrace window;
    window.points.push_back({1,1,100});
    for(int t:{14,15,51,52})window.observe(t<20?80:60,t);
    if(window.points[0].earlyHp!=80||window.points[0].lateHp!=60)return 197;
    {
        // RC17 no. 6, 13:56–13:59. An oscillating x used to keep reducing
        // flat as often as it increased. No new width or depth was gained.
        std::array<lobby::Walker,6> hall;
        Mat m(300,400,CV_8UC4,cv::Scalar(40,40,40,255));
        const string view(280,'B');
        int released=0;
        for(int i=0;i<9;i++){
            int x=i%2?150:174;
            auto& lane=hall[5];lane.zone=lobby::room;
            auto action=lane.follow({lobby::room,x,{},0,i%2?38:44,0,lobby::entrance,126},view,m);
            if(lane.guide.lock.x<0){
                if(i!=8||!(action.mask&4)||!lane.guide.cool||!lane.finish.empty())return 2801;
                ++released;
            }
            // Same alignment noise, but each visit really advances.
            auto& clear=hall[0];clear.zone=lobby::room;
            clear.follow({lobby::room,x,{},0,32+6*i,0,lobby::entrance,126+i*4},view,m);
            if(clear.guide.lock.x<0||clear.guide.stalledVisits)return 2802;
        }
        if(released!=1||hall[1].guide.lock.x>=0||hall[0].guide.cool)return 2803;
        auto& gate=hall[2];gate.zone=lobby::plaza;
        lobby::Landmark doorway{lobby::holiday,222,{},0,112};
        for(int i=0;i<3;i++){
            if(!gate.lockDoor(doorway,view,90+i)||gate.doorStep(doorway).mask!=(i==2?9:8))return 2804;
        }
        doorway.x=178;if(gate.doorStep(doorway).mask!=3)return 2805;
        doorway.width=48;if(gate.doorStep(doorway).mask!=2)return 2806;
        doorway.cue=lobby::wrongPad;if(gate.lockDoor(doorway,view,96))return 2807;
        Session s(io,two,[](int,const string&){},nullptr,{});
        s.playing=s.crowded=true;
        Plan entry;entry.gates.push_back({{90,80},{95,90},false,1.f});
        s.scoutSteps=1;if(s.continueOpeningScan(entry,.19))return 2808;
        s.scoutSteps=2;
        if(!s.continueOpeningScan(entry,.19)||s.continueOpeningScan(entry,.40))return 2809;
        s.urgent=[](){return true;};if(s.continueOpeningScan(entry,.1))return 2810;
        s.urgent=[](){return false;};s.history.wave=3;if(s.continueOpeningScan(entry,.1))return 2811;
        s.history.wave=1;s.job.opt.infinite=false;if(s.continueOpeningScan(entry,.1))return 2812;
        s.job.opt.infinite=true;entry.gates[0].exit=true;if(s.continueOpeningScan(entry,.1))return 2813;
        entry.gates[0].exit=false;s.slots[101].made=1;if(s.continueOpeningScan(entry,.1))return 2814;
        if(s.confirmLobbyReturn(100)||s.confirmLobbyReturn(100.2)||!s.confirmLobbyReturn(101)||
           s.confirmLobbyReturn(130))return 2815;
        s.openingLog.cards=2;s.openingLog.locked=1;
        if(s.openingLog.summary().find("место не подтверждено")==string::npos)return 2816;
        s.reset();
        if(s.lobbyCandidate||s.openingLog.cards||s.openingLog.locked||s.deployedCount()||
           s.openingLog.summary().find("дорога не подтверждены")==string::npos)return 2817;
        fprintf(stderr,"RC18: six isolated routes, stalled vs advancing arch, wide vs narrow door, bounded scan, reset OK\n");
    }
    if(data.empty())return 0;
    {
        Session a(io,one,[](int,const string&){},nullptr,{}),b(io,two,[](int,const string&){},nullptr,{});
        Card c{114,300};
        a.record(c,{60,70});a.record(c,{90,72});
        a.slots[114].update({2,2});a.slots[114].update({0,2});
        a.units[0].level=4;a.units[0].maximum=true;
        a.units[0].title=Mat(5,6,CV_8U,cv::Scalar(255));
        a.detachView();a.detachView();
        if(a.deployedCount()!=2||a.offscreen.size()!=2||!a.units.empty()||!a.slots[114].full()||b.deployedCount())return 331;
        Unit seen({110,82});Panel p;p.name=a.offscreen.front().title;p.level=4;
        a.relink(seen,p);
        if(!seen.maximum||seen.slot!=114||seen.base!=P(110,82)||a.offscreen.size()!=1)return 332;
        a.failedBuild({137,1200},{135,80},14);a.failedBuild({137,1200},{142,91},14);
        if(!a.preferUpgrade||choose({{137,1200},{114,300},{160,400}},3000,a.slots,now())!=2)return 333;
        a.record({160,400},{120,80});
        a.refreshSites(now()+35);
        if(!near({142,91},a.failed,5)||a.deployedCount()!=3)return 334;
        a.refreshSites(now()+95);if(!a.failed.empty())return 340;
        a.reset();if(a.deployedCount()||!a.offscreen.empty()||a.preferUpgrade)return 335;
        MatchTrace w;w.readWave(40);w.readWave(40);w.readWave(99);w.readWave(99);
        if(w.wave!=40||w.progress(.2,true)<=.2)return 336;
        w.wave=65;if(w.progress(.7,true)>=.9)return 373;
        w.points.resize(3);if(w.progress(.7,true)<.95||w.progress(.7,false)!=.7)return 374;
        lobby::School steer;int first=steer.choose(18,1);
        steer.update(18,first,-1.);
        if(first!=1||steer.choose(18,1)!=0)return 375;
        for(auto [name,value]:std::vector<std::pair<string,int>>{{"5-1",40},{"2-9",33},{"4-4",15}}){
            auto path=data/("waves463-"+name+".raw");
            if(std::filesystem::exists(path)&&waveNumber(raw(path))!=value)return 337;
        }
    }
    // Exercise the real session scheduler without injection or screen capture.
    struct VoteQueue:IO{
        std::atomic<bool> stop=false;
        Mat menu;
        size_t count=0;uintptr_t active=0;
        int ms=0;
        std::set<uintptr_t> votes;
        mutable std::atomic<int> scans=0;
        Mat snapshot(const Window&)const override{++scans;return menu.clone();}
        void activate(const Window& w,bool)override{active=w.id;ms+=72;}
        Mat grab(const Window& w,bool bg)override{
            if(bg)return {};
            if(active!=w.id)throw Lost("Cross-window frame");
            return menu;
        }
        void aim(P)override{ms+=28;}
        void press(P p)override{
            if(!votes.insert(active).second||p.x>=160||p.y!=90)throw Lost("Duplicate vote");
            ms+=22+85+30;
            if(votes.size()==count)stop=true;
        }
        void view(int,int,int)override{throw Lost("Motion during voting");}
        void wait(int n)override{ms+=n;if(ms>30000)throw Lost("Vote timeout");}
        string backend()override{return "simulated";}
    };
    if(std::filesystem::exists(data/"disconnect466-1-2.png")){
        Mat disc;
        for(auto id:{"1-2","5-6","6-2"}){
            auto path=data/(string("disconnect466-")+id+".png");
            QImage img(QString::fromStdWString(path.wstring()));
            if(img.isNull())return 361;
            img=img.convertToFormat(QImage::Format_ARGB32);
            Mat capture(img.height(),img.width(),CV_8UC4,img.bits());
            if(dist(reconnect277(capture),{197,116})>1)return 362;
            cv::resize(capture,disc,{800,600});
            if(dist(reconnect277(disc),{197,116})>1)return 363;
            auto wrong=capture.clone();wrong(Rect(514,280,32,14)).setTo(cv::Scalar(61,59,57,255));
            if(reconnect277(wrong).x)return 364;
            wrong=capture.clone();wrong(Rect(526,280,10,14)).setTo(cv::Scalar(61,59,57,255));
            if(reconnect277(wrong).x)return 365;
            if(home::fault(wrong)!=1||home::fault(disc)!=1)return 630;
            wrong(Rect(406,171,148,20)).setTo(cv::Scalar(61,59,57,255));
            if(home::fault(wrong))return 631;
        }
        for(auto id:{"loss270-1280","exit","fullring","winter","ring418"}){
            if(!std::filesystem::exists(data/(string(id)+".raw")))continue;
            Mat f=raw(data/(string(id)+".raw"));
            if(reconnect277(f).x||lobby::hud(lobby::normalize(f)))return 366;
        }
        for(int i=0;i<5;i++){
            auto path=data/("tab470-"+std::to_string(i)+".raw");
            if(!std::filesystem::exists(path))continue;
            Mat f(600,800,CV_8UC4);
            std::ifstream in(path,std::ios::binary);
            if(!in.read((char*)f.data,800*600*4))return 477;
            if(!lobby::hud(lobby::normalize(f)))return 480+i;
            if(dist(lobby::scoreboard(f),{226,22})>1)return 490+i;
            if(lobby::popup(f).x||lobby::startButton(lobby::normalize(f)).x)return 500+i;
            f(Rect(559,68,11,11)).setTo(cv::Scalar::all(0));
            if(lobby::scoreboard(f).x)return 510+i;
        }
        for(int k:{0,1}){
            std::ifstream in(data/("door"+std::to_string(k)+".raw"),std::ios::binary);
            if(!in)continue;
            Mat f(705,1264,CV_8UC4);
            if(!in.read((char*)f.data,f.total()*4))return 601;
            auto m=lobby::normalize(f);auto a=lobby::inspectLobby(m,lobby::describe(m),true);
            std::ofstream(data/"door-check.txt",std::ios::app)<<k<<" "<<a.scene<<" "<<a.x<<" "<<lobby::closeDoor(m)<<" "<<lobby::hud(m)<<" "<<lobby::popup(f).x<<std::endl;
            if(a.scene!=lobby::holiday||a.start.x||!lobby::hud(m)||lobby::popup(f).x||
               (k==0?(a.x<202||a.x>240):(a.x<142||a.x>181)))return 602+k;
        }
        {
            lobby::School pool;
            lobby::Walker outdoors,indoors;
            outdoors.school=indoors.school=&pool;
            int progress=0;
            Mat yard,gate;
            for(int w=1;w<=2;++w)for(int k=w==1?2:3;k<(w==1?6:10);k++){
                std::ifstream input(data/("nav17-window-"+std::to_string(w)+"-"+std::to_string(k)+".raw"),std::ios::binary);
                if(!input)continue;
                Mat m(300,400,CV_8UC4);
                if(!input.read((char*)m.data,m.total()*4))return 850;
                auto& walker=w==1?outdoors:indoors;
                walker.observe(m,m);
                auto v=lobby::describe(m);
                auto a=walker.local(m,v);
                auto cmd=walker.navigate(a,v,m);
                if(w==1){
                    if(walker.zone!=lobby::snow||a.scene!=lobby::snow)return 851+k;
                    if(cmd.mask&1){progress++;yard=m;}
                }else{
                    if(walker.zone!=lobby::room||cmd.mask!=64||cmd.ms<230)return 862+k;
                    gate=m;
                }
                walker.moved(cmd,v);
            }
            if(!gate.empty()&&!yard.empty()){
                if(!progress||!pool.passages.empty())return 875;
                outdoors.loading=true;outdoors.observe(gate,gate);
                if(outdoors.zone!=lobby::room||pool.match(205,lobby::describe(yard))<0)return 876;
                lobby::Walker third;
                third.school=&pool;third.observe(yard,yard);
                auto view=lobby::describe(yard);
                auto hint=third.navigate({lobby::snow,-1},view,yard);
                if(hint.mask!=1||third.usedHint.empty())return 879;
                if(third.navigate({lobby::snow,-1},view,yard).mask==1)return 880;
                lobby::Walker exiting;
                exiting.school=&pool;exiting.zone=lobby::snow;
                exiting.rescue=2;exiting.blockedMoves=2;
                exiting.rejected(string(280,'Y'));
                while(exiting.exitStep)exiting.leavePad();
                pool.demos.clips={{{lobby::snow,1,160,0,0,0,view,view}}};
                lobby::Landmark lost{lobby::snow,-1};
                if(exiting.rescue||exiting.blockedMoves||exiting.canReplay(lost))return 1177;
                exiting.navigate(lost,view,yard);
                if(!exiting.usedHint.empty()||!third.canReplay(lost))return 1178;
                exiting.escapeUntil=0;
                if(!exiting.canReplay(lost))return 1179;
                lost.side=1;
                if(exiting.canReplay(lost))return 1180;
                Mat blank(300,400,CV_8UC4,cv::Scalar::all(0));
                indoors.observe(blank,blank);
                auto a=indoors.local(blank,lobby::describe(blank));
                if(a.scene!=lobby::room||indoors.navigate(a,lobby::describe(blank),blank).mask!=64)return 877;
                indoors.checkpoint=now()-8;
                if(indoors.navigate(a,lobby::describe(blank),blank).ms!=280)return 878;
            }
        }
        {
            lobby::Walker route;
            if(!route.waitingInside(10)||!route.waitingInside(12.9)||route.waitingInside(13.1))return 890;
            string bad(280,'C');route.rejected(bad);
            if(!route.rejectedView(bad)||route.leavePad().mask!=68||route.leavePad().mask!=64||
               route.leavePad().mask!=64||route.exitStep)return 891;
            route.rejected(bad);
            if(route.leavePad().mask!=68||route.leavePad().mask!=64)return 892;
            route.rejected(bad);route.rejected(bad);
            if(route.leavePad().mask!=132)return 902;
            Mat m(300,400,CV_8UC4);
            std::ifstream in(data/"nav18-window-2-1.raw",std::ios::binary);
            if(in.read((char*)m.data,m.total()*4)){
                route.zone=lobby::snow;
                auto a=route.local(m,lobby::describe(m));
                if(a.cue!=lobby::wrongPad||route.navigate(a,lobby::describe(m),m).mask&1)return 893;
            }
            std::ifstream held(data/"left15.raw",std::ios::binary);
            for(int k:{101,102}){
                if(!held)break;
                held.seekg(k*480000);
                if(!held.read((char*)m.data,m.total()*4))return 894;
                lobby::LandmarkModel model(m);
                if(!model.seen(lobby::LandmarkModel::stairs)||std::abs(model.x[1]-215)>18)return 895;
                if(lobby::inspectLobby(m,lobby::describe(m),false).cue!=lobby::none)return 896;
            }
        }
        {
            QTemporaryDir tmp;if(!tmp.isValid())return 903;
            auto file=std::filesystem::path(tmp.path().toStdWString())/"steps.txt";
            lobby::School school;school.load(file);
            lobby::Walker a,b;a.school=b.school=&school;a.zone=b.zone=lobby::snow;
            string v(280,'A'),w(280,'D'),end(280,'G');
            a.issued({1,160},v);a.feedback(w);
            a.issued({64,120},w);a.feedback(end);
            if(!school.tracks.paths.empty())return 904;
            a.commitSegment();
            auto hint=b.school->tracks.suggestion(b.zone,w,v);
            if(!hint||hint->mask!=64||school.tracks.suggestion(lobby::room,w,v))return 905;
            for(int i=0;i<3;i++){a.issued({1,190},v);if(!a.feedback(v))return 906;}
            if(!school.tracks.blocked(a.zone,1,v))return 907;
            a.rejected(end);
            lobby::School reload;reload.load(file);
            if(reload.tracks.classify(end)!=2||!reload.tracks.blocked(a.zone,1,v)||
               reload.tracks.paths.size()!=1||reload.tracks.paths.front().size()!=2)return 908;
        }
        std::array<lobby::Walker,2> cycle;
        std::array<int,2> cycleForward{};
        for(int k=0;k<6;++k){
            std::ifstream in(data/("nav16-"+std::to_string(k)+".raw"),std::ios::binary);
            if(!in)continue;
            Mat m(300,400,CV_8UC4);
            if(!in.read((char*)m.data,m.total()*4))return 800;
            auto view=lobby::describe(m);
            auto a=lobby::inspectLobby(m,view,true);
            if(!lobby::mainFloor(m)||a.cue==lobby::avoid||
                (a.scene!=lobby::holiday&&a.scene!=lobby::plaza))return 801+k;
            auto command=cycle[k/3].decide(a,view,true,m);
            if(command.mask&1)cycleForward[k/3]++;
            if(k%3==2&&!cycleForward[k/3])return 830+k;
            lobby::Walker walker;
            bool advanced=false;
            for(int t=0;t<6;t++){
                auto act=walker.decide(a,view,true,m);
                if(act.mask&1)advanced=true;
                if(t==5&&act.mask==128&&walker.mainTurns>=5)return 808;
            }
            if(a.scene==lobby::holiday&&!advanced)return 810+k;
        }
        for(int k=0;k<9;++k){
            std::ifstream in(data/("nav14-"+std::to_string(k)+".raw"),std::ios::binary);
            if(!in)continue;
            Mat m(300,400,CV_8UC4);
            if(!in.read((char*)m.data,m.total()*4))return 604;
            auto a=lobby::inspectLobby(m,lobby::describe(m),true);
            if(k<3&&(a.scene!=lobby::snow||a.x>=0||a.start.x))return 710+k;
            if(k>=3&&a.start.x)return 719;
            if((k==5||k==6||k==8)&&(a.scene!=lobby::holiday||a.x<180))return 720+k;
        }
        for(int side=0;side<2;side++){
            std::ifstream clip(data/(side?"left15.raw":"right15.raw"),std::ios::binary);
            if(!clip)continue;
            Mat m(300,400,CV_8UC4);
            lobby::Walker route;
            for(int k=0;clip.read((char*)m.data,m.total()*4);k++){
                if(side?(k<61):(k<26))continue;
                auto view=lobby::describe(m);
                auto a=lobby::inspectLobby(m,view,true);
                if(!side&&k==43&&(!lobby::hud(m)||dist(a.start,{142,139})>3))return 771;
                if(a.start.x)continue;
                auto action=route.decide(a,view,true,m);
                if((side&&(k==63||k==68||k==80))||(!side&&(k==26||k==27))){
                    if(action.mask&1)return 772;
                }
                if((side&&(k==75||k==104))||(!side&&k==34))
                    if(a.scene!=lobby::snow||action.mask!=1)return 773;
                if(!side&&k==40&&(a.scene!=lobby::room||action.mask!=1))return 774;
                if(lobby::inspectLobby(m,view,false).cue!=lobby::none)return 775;
            }
        }
        auto dir=data/"walkdata466";
        if(std::filesystem::exists(dir/"266.raw")){
            auto footage=[&](int k){
                Mat m(300,400,CV_8UC4);
                std::ifstream in(dir/(std::to_string(k)+".raw"),std::ios::binary);
                if(!in.read((char*)m.data,m.total()*4))throw Lost("Missing lobby frame");
                Mat large;cv::resize(m,large,{800,600});return large;
            };
            for(int k:{200,380,450,500})if(lobby::hud(lobby::normalize(footage(k))))return 367;
            for(int k:{222,266,405}){
                Mat m=lobby::normalize(footage(k));
                if(!lobby::hud(m)||dist(lobby::startButton(m),{142,139})>5)return 368;
                m(Rect(0,40,40,170)).setTo(cv::Scalar::all(0));
                if(!lobby::hud(m))return 469;
            }
            for(int k:{139,144,365,369,372,122,129,135,346,354,360}){
                auto m=lobby::normalize(footage(k));auto a=lobby::inspectLobby(m,lobby::describe(m),true);
                bool valid=k==139||k==144||k==365||k==369||k==372;
                if((a.scene==lobby::holiday)!=valid)return 1000+k;
            }
            for(int k:{392,398,405,185}){
                auto m=lobby::normalize(footage(k));
                auto a=lobby::inspectLobby(m,lobby::describe(m),true);
                if(a.scene!=lobby::snow||(k!=185?a.x>=0:std::abs(a.x-200)>12))return 411;
            }
            struct ReturnTrip:VoteQueue{
                vector<Mat> stills;
                std::array<std::atomic<int>,7> stage{};
                std::array<int,7> taps{};
                int seen=0;
                std::array<vector<Mat>,7> intro;
                Mat get(int i)const{
                    int s=stage[i].load();
                    if(s<0)return intro[i].at(s+3);
                    return stills.at((i%3)*6+std::min(5,s));
                }
                Mat snapshot(const Window& w)const override{return get(w.id);}
                Mat grab(const Window& w,bool)override{
                    if(active!=w.id)throw Lost("Focus mismatch");
                    if(++seen>900)throw Lost("Recovery stuck");
                    return get(w.id);
                }
                void walk(int mask,int duration)override{
                    auto& s=stage[active];
                    if(s<1||s>3||!mask||duration<20||duration>300)throw Lost("Unexpected walk");
                    ++s;
                }
                void wait(int n)override{if(n==25)std::this_thread::sleep_for(std::chrono::milliseconds(4));}
                void press(P p)override{
                    auto& s=stage[active];
                    if(s<0){
                        P expected=s==-3?(active==5?P(160,116):P(123,116)):s==-2?
                            (active%2?P(63,97):P(63,140)):P(174,76);
                        if(dist(p,expected)>2)throw Lost("Wrong return click");
                        if(++s==0)++s;
                        return;
                    }
                    if(!s&&dist(p,{197,116})<=1){++s;return;}
                    if(s==4&&dist(p,{142,139})<=5){++s;return;}
                    if(s!=5||(active%3==0?p.x!=149:p.y!=90))throw Lost("Wrong lobby click");
                    taps[active]++;
                    votes.insert(active);if(votes.size()==6)stop=true;
                }
            } q;
            Mat night(599,800,CV_8UC4);
            std::ifstream input(data/"menu452-1.raw",std::ios::binary);
            if(!input.read((char*)night.data,night.total()*4))return 369;
            q.stills={disc,footage(249),footage(258),footage(261),footage(266),night,
                      disc,footage(139),footage(144),footage(214),footage(222),raw(data/"exit.raw"),
                      disc,footage(346),footage(369),footage(185),footage(222),raw(data/"exit.raw")};
            vector<Job> jobs;
            for(int i=1;i<=6;i++){
                Job j=i%3?two:one;j.opt.transit=true;j.opt.learn=true;
                if(std::filesystem::exists(data/"rejoin467/24-2.raw")){
                    j.opt.rejoin=true;
                    if(i>=2){
                        for(auto name:{string("24-")+std::to_string(i),string(i%2?"280-4":"70-2"),string(i%2?"280-3":"305-1")}){
                            Mat small(300,400,CV_8UC4),large;
                            std::ifstream input(data/"rejoin467"/(name+".raw"),std::ios::binary);
                            if(!input.read((char*)small.data,small.total()*4))return 400;
                            cv::resize(small,large,{800,600});q.intro[i].push_back(large);
                        }
                        q.stage[i]=-3;
                    }
                }
                j.opt.slot=i;j.window.id=i;jobs.push_back(j);
            }
            QTemporaryDir tmp;if(!tmp.isValid())return 370;
            auto target=std::filesystem::path(tmp.path().toStdWString());
            run(q,jobs,q.stop,[](int,const string&){},target);
            lobby::School learner;learner.load(target/"lobby-steps-v2.txt");
            if(learner.rates.empty()||q.votes.size()!=6)return 371;
            for(int i=1;i<=6;i++)if(!q.taps[i])return 372;
        }
    }
    {
        struct Glitch:VoteQueue{
            int checks=0,activated=0;
            mutable std::atomic<int> seen=0;
            void checkFocus()override{
                if(++checks==1)throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
            }
            Mat snapshot(const Window& w)const override{
                if(w.id==1&&++seen==1)throw std::runtime_error("test capture");
                return {};
            }
            void activate(const Window& w,bool)override{
                if(++activated==1)throw cv::Exception(cv::Error::StsError,"test","activate","test",0);
                if(activated>10)throw Lost("Too many retries");
                if(activated==2){
                    auto until=now()+2;
                    while(seen<2&&now()<until)std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
                active=w.id;
            }
            void wait(int n)override{std::this_thread::sleep_for(std::chrono::milliseconds(n));}
        } q;
        q.menu=raw(data/"exit.raw");q.count=6;
        vector<Job> jobs;
        for(int i=1;i<=6;++i){Job j=two;j.window.id=i;j.opt.slot=i;jobs.push_back(j);}
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.seen<2||q.votes.size()!=6||q.activated!=7)return 1610;
        struct End:VoteQueue{
            int n=0;
            void checkFocus()override{++n;throw Stopped{};}
        } halt;
        try{run(halt,jobs,halt.stop,[](int,const string&){},{});return 1611;}
        catch(const Stopped&){if(halt.n!=1||!halt.votes.empty())return 1612;}
        fprintf(stderr,"RC16: background capture, first activation and transient dispatcher fault recovered, six unique votes, End respected\n");
    }
    // Interrupt a click, then present the result screen. Replaying a vote
    // from the old frame would click the wrong target.
    for(int n:{1,6}){
        struct Interrupted:VoteQueue{
            Mat lost;
            int pauses=0,attempts=0;
            Mat snapshot(const Window&)const override{return {};}
            bool awaitFocus()override{++pauses;menu=lost;return true;}
            void press(P p)override{
                ++attempts;
                if(attempts==1&&p.y==90)throw FocusLost("test");
                if(pauses!=1||p.y<130||p.x>=160)throw Lost("Stale vote after focus loss");
                stop=true;
            }
        } q;
        q.menu=raw(data/"exit.raw");q.lost=raw(data/"loss270-1280.raw");
        vector<Job> jobs;
        for(int i=1;i<=n;i++){Job j=two;j.window.id=i;j.opt.slot=i;jobs.push_back(j);}
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.pauses!=1||q.attempts!=2)return 351;
    }
    {
        struct DuringRestart:VoteQueue {
            bool closed(const Window& w)override{return w.pid==102;}
        } q;
        q.menu=raw(data/"exit.raw");q.count=5;
        int pending=0;
        vector<Job> jobs;
        for(int i=1;i<=6;++i){
            Job j=two;j.window.id=i;j.window.pid=100+i;j.opt.slot=i;
            if(i==2)j.recover=[&](Window w)->std::optional<Window>{
                if(w.pid!=102)throw Lost("Cross-slot recovery");
                ++pending;return {};
            };
            jobs.push_back(j);
        }
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(!pending||q.votes.size()!=5||q.votes.contains(2))return 1214;
        fprintf(stderr,"isolated recovery: 5 votes during one pending restart\n");
    }
    for(int n:{6,10,12}){
        VoteQueue q;q.menu=raw(data/"exit.raw");q.count=n;
        vector<Job> jobs;
        for(int i=1;i<=n;i++){Job j=two;j.window.id=i;j.opt.slot=i;jobs.push_back(j);}
        double t=now();
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.votes.size()!=size_t(n)||!q.scans)return 75;
        fprintf(stderr,"%d votes: simulated mouse and wait %d ms; computation %.1f ms\n",n,q.ms,1000*(now()-t));
    }
    {
        struct Six:VoteQueue{
            Mat lost;
            std::atomic<bool> started=false;
            mutable std::atomic<int> rounds=0;
            Mat snapshot(const Window& w)const override{
                if(w.id==6&&started){++rounds;return lost;}
                return {};
            }
            void activate(const Window& w,bool)override{
                active=w.id;
                if(!started.exchange(true)){
                    double deadline=now()+3;
                    while(rounds<2&&now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                if(++count>8)throw Lost("Urgent retry starved");
            }
            Mat grab(const Window& w,bool)override{return w.id==6?lost:menu;}
            void press(P p)override{
                if(active!=6||p.x>=160||p.y<130)throw Lost("Wrong replay window");
                stop=true;
            }
        } q;
        q.menu=raw(data/"exit.raw");q.lost=raw(data/"loss270-1280.raw");
        vector<Job> jobs;
        for(int i=1;i<=6;i++){Job j=two;j.window.id=i;j.opt.slot=i;j.opt.loss=true;jobs.push_back(j);}
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.count!=2||q.active!=6)return 267;
    }
    if(std::filesystem::exists(data/"fight456-2.raw")){
        // Run all six through focus, card selection and a simulated green preview.
        // Each client must receive its own field click on the first pass.
        struct Openings:VoteQueue{
            Mat field;
            bool selected=false;
            P hover;
            std::set<uintptr_t> built;
            Mat snapshot(const Window&)const override{return field.clone();}
            void activate(const Window& w,bool)override{
                if(!votes.insert(w.id).second)throw Lost("Repeated opening");
                active=w.id;hover={};selected=false;
            }
            Mat grab(const Window& w,bool)override{
                if(w.id!=active)throw Lost("Wrong first card");
                Mat f=field.clone();
                if(selected&&hover.y>42&&hover.y<140)
                    f(Rect(cvRound(hover.x*2.5)-6,cvRound(hover.y*599./180)-21,13,24)).setTo(cv::Scalar(2,240,2,255));
                return f;
            }
            void aim(P p)override{hover=p;}
            void press(P p)override{
                if(!selected&&p.x>=107&&p.x<=121&&p.y>=149&&p.y<=161){selected=true;return;}
                if(!selected||p.y>=140||p!=hover||!built.insert(active).second)throw Lost("Opening click");
                if(built.size()==6)stop=true;
            }
        } six;
        six.field=Mat(599,800,CV_8UC4);
        std::ifstream input(data/"fight456-2.raw",std::ios::binary);
        if(!input.read((char*)six.field.data,six.field.total()*4))return 349;
        vector<Job> jobs;
        for(int i=1;i<=6;i++){
            Job j=one;j.opt.level=1;j.opt.turn=true;j.opt.learn=false;
            j.window.id=i;j.opt.slot=i;jobs.push_back(j);
        }
        run(six,jobs,six.stop,[](int,const string&){},{});
        if(six.built.size()!=6)return 350;
        fprintf(stderr,"RC12: six different windows clicked their first site in simulated play on 1.1\n");
    }
    if(std::filesystem::exists(data/"win401.raw")&&std::filesystem::exists(data/"side4512-2-7.raw")){
        // Unknown locale: no English heading or prompt. Preserve the captured
        // reward panel and border positions. Half of the clients finish with a loss.
        Mat won=raw(data/"win401.raw").clone();
        won(Rect(505,75,270,53)).setTo(cv::Scalar::all(0));
        for(int x=524;x<756;x+=16)won(Rect(x,88,9,23)).setTo(cv::Scalar(40,185,255,255));
        won(Rect(485,490,310,40)).setTo(cv::Scalar::all(0));
        for(int x=496;x<784;x+=13)won(Rect(x,500,7,18)).setTo(cv::Scalar::all(255));
        auto translated=outcome(won);
        if(translated.state!=Outcome::win||translated.yes!=P(136,150))return 314;
        Mat bad=won.clone();
        bad(Rect(445,220,390,220)).setTo(cv::Scalar::all(0));
        if(outcome(bad).yes.x)return 315;
        bad=won.clone();bad(Rect(655,562,175,69)).setTo(cv::Scalar::all(0));
        if(outcome(bad).yes.x)return 316;
        struct Simultaneous:VoteQueue{
            Mat won,lost;
            Mat snapshot(const Window& w)const override{++scans;return (w.id%2)?won:lost;}
            Mat grab(const Window& w,bool)override{
                if(active!=w.id)throw Lost("Replay switched clients");
                return snapshot(w);
            }
            void press(P p)override{
                if(dist(p,{130,152})>2||!votes.insert(active).second)throw Lost("Unsafe replay");
                ms+=137;
                if(votes.size()==count)stop=true;
            }
        } q;
        auto compact=raw(data/"side4512-2-7.raw").clone();
        cv::resize(compact,q.lost,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        compact(Rect(300,115,360,40)).setTo(cv::Scalar::all(0));
        for(int x=355;x<605;x+=15)compact(Rect(x,120,8,24)).setTo(cv::Scalar(40,185,255,255));
        compact(Rect(345,378,270,38)).setTo(cv::Scalar::all(0));
        for(int x=360;x<600;x+=10)compact(Rect(x,386,5,14)).setTo(cv::Scalar::all(255));
        cv::resize(compact,q.won,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        auto result=outcome(q.won);
        if(result.state!=Outcome::win||dist(result.yes,{136,152})>2)return 317;
        q.count=6;
        vector<Job> jobs;
        for(int i=1;i<=6;++i){
            Job j=i==6?two:one;j.window.id=i;j.opt.slot=i;jobs.push_back(j);
        }
        run(q,jobs,q.stop,[](int,const string&){},{});
        if(q.votes.size()!=6||q.ms>2500)return 318;
    }
    if(std::filesystem::exists(data/"six4515-5-0.raw")){
        Mat f;cv::resize(raw(data/"six4515-5-0.raw"),f,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        if(!star(f,trackBase(f,{72,83})))return 268;
    }
    {
        struct ParallelChoice:VoteQueue{
            int messages=0;
            bool backgroundMenu(const Window&,P p)override{
                ++messages;return p.x<160&&p.y==90;
            }
        } bg;
        bg.menu=raw(data/"exit.raw");
        Session s(bg,two,[](int,const string&){},nullptr,{});
        s.shared=s.crowded=true;
        P hint(160+vote(bg.menu),90);
        if(!s.tryMenu(hint)||s.tryMenu(hint)||bg.messages!=1)return 269;
        s.menuUntil=0;
        if(s.tryMenu(hint)||!s.menuUnsupported||bg.messages!=1)return 270;
        bg.active=two.window.id;s.tick();
        if(bg.votes.size()!=1||bg.messages!=1)return 271;
    }
    struct Replay:IO{
        Mat frame;
        vector<P> clicks;
        std::function<void(P)> action,onAim;
        void activate(const Window&,bool)override{}
        Mat grab(const Window&,bool)override{return frame;}
        void aim(P p)override{if(onAim)onAim(p);}
        void press(P p)override{clicks.push_back(p);if(action)action(p);}
        void view(int,int,int)override{throw Lost("Неожиданный поворот");}
        void wait(int)override{}
        string backend()override{return "replay";}
    } replay;
    {
        // Recreate a whole line of expensive towers, not just an isolated button.
        auto ground=raw(data/"fullring.raw"),source=raw(data/"panel40.raw");
        if(ground.empty()||source.empty())return 20201;
        auto blind=[](Mat& frame){
            frame(viewport(frame,.40,.17,.20,.08)).setTo(cv::Scalar::all(0));
            auto label=frame(viewport(frame,244./320,121./180,18./320,12./180));
            label.setTo(cv::Scalar::all(0));
            // Fused price strokes with no separable digits or currency gap.
            label(viewport(label,.15,.4,.7,.15)).setTo(cv::Scalar(0,200,0,255));
        };
        for(int w:{1280,1920,2560}){
            Replay ui;
            cv::resize(source,ui.frame,{w,w*9/16});
            blind(ui.frame);
            auto p=panel(ui.frame);
            if(!board(ui.frame)||balance(ui.frame)>=0||p.price>0||p.offer||
               priceLayout(ui.frame,p)||!upgradeSurface(ui.frame,p)){
                fprintf(stderr,"RC202: %d blind fixture invalid board=%d balance=%d offer=%d rim=%d open=%d max=%d\n",
                  w,int(board(ui.frame)),balance(ui.frame),int(p.offer),int(p.upgradeRim),int(p.open),int(p.maximum));
                return 20202;
            }
            Session s(ui,two,[](int,const string&){},nullptr,{});
            s.job.opt.forceAll=true;s.playing=s.shared=s.crowded=true;
            s.units.emplace_back(P{120,84},137);
            s.units[0].failedVisits=10;s.units[0].price=999999;s.units[0].priceUntil=now()+180;
            s.upgrade(0,ui.frame);
            if(!s.upgradeTicket||ui.clicks!=vector<P>{P(253,127)}||s.upgrades)return 20203;
            auto ticket=*s.upgradeTicket;
            s.upgradeTicket.reset();
            s.verifyUpgrade(0,ticket.panel,ticket.cash,ticket.cost,ui.frame);
            if(s.upgrades||s.units[0].next<=now()||s.roundTarget(now()+11)!=0)return 20204;
            Replay deny;deny.frame=ui.frame.clone();
            deny.frame(viewport(deny.frame,244./320,121./180,18./320,12./180)).setTo(cv::Scalar::all(0));
            Session guard(deny,two,[](int,const string&){},nullptr,{});
            guard.job.opt.forceAll=true;guard.shared=guard.crowded=guard.playing=true;
            guard.units.emplace_back(P{120,84},137);
            guard.upgrade(0,deny.frame);
            if(guard.upgradeTicket||std::any_of(deny.clicks.begin(),deny.clicks.end(),
                [](P q){return q!=P(308,53);}))return 20205;
        }
        for(auto job:{one,two}){
            Replay io;cv::resize(source,io.frame,{1920,1080});blind(io.frame);
            auto damaged=io.frame.clone();io.frame=ground.clone();
            io.frame(viewport(io.frame,.40,.17,.2,.08)).setTo(cv::Scalar::all(0));
            Session s(io,job,[](int,const string&){},nullptr,{});
            s.playing=s.job.opt.forceAll=true;s.job.opt.field=true;s.shared=s.crowded=true;
            for(int i=0;i<11;++i){
                s.units.emplace_back(P{70+i*11,91},114);
                auto& u=s.units.back();u.price=999999;u.priceUntil=now()+60;
                u.trialCash=999999;u.retryAt=now()+60;u.failedVisits=10;
            }
            s.units[3].maximum=true;
            for(int expected:{0,1,2,4,5,6,7,8,9,10,0}){
                s.lastProbe=0;
                if(!s.roundStep(io.frame,true)||s.awaitPanel!=expected){
                    fprintf(stderr,"RC202: expected=%d selected=%d\n",expected,s.awaitPanel);
                    return 20206;
                }
                io.frame=damaged;
                s.tick();
                if(!s.upgradeTicket||s.upgradeTicket->index!=expected||io.clicks.back()!=P(253,127))return 20207;
                if(s.roundStep(io.frame,true))return 20208;
                s.tick();
                if(s.upgrades||s.upgradeTicket)return 20209;
                io.frame=ground;s.closing=false;s.panelIndex=-1;s.lastProbe=0;
                if(s.roundStep(io.frame,true))return 20210;
                s.units[expected].next=0;
            }
            if(std::count(io.clicks.begin(),io.clicks.end(),P(253,127))!=11)return 20211;
            s.reset();
            if(s.upgradeCursor||s.yieldToBuild||s.roundTarget(now())!=-1)return 20212;
        }
        fprintf(stderr,"RC202: missing balance and price at 3 sizes, blank veto, 11-unit rotation incl MAX, no false receipts, story and Endless OK\n");
    }
    for(auto key:{"WP_RC202_PANEL","WP_RC202_SINGLE","WP_RC202_LONG"}){
        auto path=qEnvironmentVariable(key);
        if(path.isEmpty())continue;
        QImage image=QImage(path).convertToFormat(QImage::Format_ARGB32);
        if(image.isNull())return 20214;
        Mat input(image.height(),image.width(),CV_8UC4,image.bits());
        int oldClicks=0,newClicks=0;
        for(int w:{0,800,960,1280,1366,1920,2560}){
            Mat frame;
            if(w)cv::resize(input,frame,{w,cvRound(w*9./16)});
            else frame=input;
            auto original=panel(frame);
            auto buy=panelPoint(frame,original,{253,127}),dismiss=panelPoint(frame,original,{308,53});
            if(dist(buy,P(253,127))>2||dist(buy,dismiss)<30)return 20220;
            if(!original.open||original.maximum||!upgradeSurface(frame,original))return 20215;
            for(bool force:{false,true}){
                Replay ui;ui.frame=frame;
                Session s(ui,two,[](int,const string&){},nullptr,{});
                s.playing=true;s.job.opt.forceAll=force;
                s.units.emplace_back(P{156,83},137);
                s.upgrade(0,ui.frame);
                int hits=std::count(ui.clicks.begin(),ui.clicks.end(),buy);
                fprintf(stderr,"RC202: %s %dx%d force=%d hits=%d price=%d cash=%d\n",
                    key,frame.cols,frame.rows,int(force),hits,original.price,balance(frame));
                if(s.upgrades||hits>1||std::any_of(ui.clicks.begin(),ui.clicks.end(),
                    [&](P p){return p!=buy&&p!=dismiss;}))return 20216;
                if(force){
                    if(hits!=1)return 20217;
                    newClicks+=hits;
                }else oldClicks+=hits;
            }
            if(!w){
                Replay loose;loose.frame=frame;
                Session x(loose,two,[](int,const string&){},nullptr,{});
                x.job.opt.forceAll=x.playing=x.shared=x.crowded=true;
                x.tick();
                if(!x.upgradeTicket||x.upgradeTicket->index!=-1||loose.clicks!=vector<P>{buy}){
                    fprintf(stderr,"RC202: %s unassigned panel failed\n",key);return 20221;
                }
                x.tick();
                if(x.upgrades||x.upgradeTicket||!x.units.empty())return 20222;
            }
            // The panel disappeared immediately before the input.
            Replay moved;moved.frame=frame;
            moved.onAim=[&](P point){if(point==buy)moved.frame=raw(data/"fullring.raw");};
            Session skip(moved,one,[](int,const string&){},nullptr,{});
            skip.playing=skip.job.opt.forceAll=true;
            skip.units.emplace_back(P{156,83},137);
            skip.upgrade(0,moved.frame);
            if(!moved.clicks.empty()||skip.upgrades||skip.upgradeTicket)return 20218;
        }
        fprintf(stderr,"RC202: panel old=%d force=%d, disappeared panel veto x7 OK\n",oldClicks,newClicks);
    }
    if(auto dir=qEnvironmentVariable("WP_RC16_PANELS");!dir.isEmpty()){
        QImage crop=QImage(qEnvironmentVariable("WP_RC15_MAX")).convertToFormat(QImage::Format_ARGB32);
        if(crop.width()<194||crop.height()<663)return 1601;
        Mat label=Mat(crop.height(),crop.width(),CV_8UC4,crop.bits())(Rect(78,587,116,76));
        int trials=0,priced=0;
        for(auto id:{"1-2","1-11","1-6","2-6","3-4","5-3","5-7","5-8","6-1","6-3","6-7"}){
            auto img=QImage(dir+"/window-"+id+".png").convertToFormat(QImage::Format_ARGB32);
            if(img.size()!=QSize(960,540))return 1602;
            Mat source(img.height(),img.width(),CV_8UC4,img.bits());
            Replay ui;cv::resize(source,ui.frame,{800,600});
            auto p=panel(ui.frame);
            {
                Replay forced;forced.frame=ui.frame;
                Session cycle(forced,one,[](int,const string&){},nullptr,{});
                cycle.job.opt.forceAll=true;cycle.shared=cycle.crowded=cycle.playing=true;
                cycle.units.emplace_back(P{100,91},114);
                cycle.upgrade(0,forced.frame);
                if(!cycle.upgradeTicket||forced.clicks!=vector<P>{p.buy}){
                    fprintf(stderr,"RC202: missing compact press %s\n",id);return 20213;
                }
            }
            if(!compactOffer(ui.frame,p)){fprintf(stderr,"RC16: invalid offer %s\n",id);return 1603;}
            int cash=balance(ui.frame);
            Session s(ui,one,[](int,const string&){},nullptr,{});
            s.playing=s.shared=s.crowded=true;
            s.units.emplace_back(P{100,91},114);
            s.units.emplace_back(P{145,95},137);
            s.upgrade(0,ui.frame);
            if(!s.upgradeTicket||ui.clicks!=vector<P>{p.buy}||s.upgrades){
                fprintf(stderr,"RC16: failed press %s cash=%d price=%d board=%d attempts=%zu\n",id,cash,p.price,int(board(ui.frame)),ui.clicks.size());
                return 1604;
            }
            if(p.price<=0){
                ++trials;
                if(s.upgradeTicket->cost>0||s.units[0].trialCash!=cash)return 1605;
                s.upgradeTicket.reset();
                s.verifyUpgrade(0,p,cash,p.price,ui.frame);
                if(s.upgrades||!s.units[0].waiting(cash,now())||s.units[0].waiting(cash+1,now())||
                   s.upgradeTarget(cash)!=1||s.units[0].failedVisits!=1||
                   std::count(ui.clicks.begin(),ui.clicks.end(),p.buy)!=1)return 1606;
                s.afterPurchase(cash-200);
                if(s.units[0].waiting(cash-100,now())||!s.units[0].waiting(cash-200,now()))return 1613;
                for(int simulated:{1,2,3}){
                    // Test the receipt separately. One change alone must not count.
                    Replay proof;proof.frame=ui.frame;
                    Session verify(proof,one,[](int,const string&){},nullptr,{});
                    verify.shared=verify.crowded=verify.playing=true;
                    verify.units.emplace_back(P{100,91},114);
                    verify.units[0].title=p.name.clone();
                    Panel base=p;base.stamp=p.stamp.clone();
                    if(simulated&1)cv::bitwise_not(base.stamp(Rect(8,62,20,20)),base.stamp(Rect(8,62,20,20)));
                    verify.verifyUpgrade(0,base,cash+((simulated&2)?16000:0),-1,ui.frame);
                    if(verify.upgrades!=(simulated==3))return 1614;
                }
                Replay poor;poor.frame=ui.frame;
                Session skip(poor,one,[](int,const string&){},nullptr,{});
                skip.shared=skip.crowded=skip.playing=true;
                skip.units.emplace_back(P{100,91},114);
                skip.units[0].price=cash+1;skip.units[0].priceUntil=now()+10;
                skip.upgrade(0,poor.frame);
                if(skip.upgradeTicket||skip.units[0].failedVisits||
                   std::count(poor.clicks.begin(),poor.clicks.end(),p.buy))return 1615;
            }else ++priced;
            for(int blank:{0,1}){
                Mat blocked=source.clone();
                auto box=blocked(Rect(3*p.buy.x-26,3*p.buy.y-17,54,36));
                if(blank)box.setTo(cv::Scalar::all(0));
                else cv::resize(label,box,box.size(),0,0,cv::INTER_AREA);
                Replay deny;cv::resize(blocked,deny.frame,{800,600});
                auto shown=panel(deny.frame);
                if(compactOffer(deny.frame,shown)||upgradeSurface(deny.frame,shown))return 1607;
                Session check(deny,one,[](int,const string&){},nullptr,{});
                check.shared=check.crowded=check.playing=true;
                check.units.emplace_back(P{100,91},114);
                check.upgrade(0,deny.frame);
                if(check.upgradeTicket||check.upgrades||check.units[0].failedVisits||
                   std::any_of(deny.clicks.begin(),deny.clicks.end(),[&](P v){return v!=p.dismiss;}))return 1608;
            }
        }
        if(!trials||!priced)return 1609;
        fprintf(stderr,"RC16: docked panels at 800x600, %d trials, %d readable, 22 MAX/blank controls, income, quotes, receipts and rotation OK\n",trials,priced);
    }
    {
        Replay ui;
        Session s(ui,one,[](int,const string&){},nullptr,{});
        s.units={Unit({100,91},114),Unit({125,91},114),Unit({143,91},160)};
        s.units[1].maximum=true;
        s.units[0].lastVisit=1;
        s.failedVisit(0);
        if(s.sweepLeft||s.upgradeTarget(50000)!=2)return 1501;
        s.failedVisit(0);
        if(s.sweepLeft!=10||s.sweepUpgrade)return 1502;
        vector<Card> choices{{114,500},{137,3000},{160,6000},{183,7000},{206,13000}};
        s.slots[114].made=1;s.slots[137].update({1,1});
        s.slots[183].next=now()+30;
        if(s.sweepCard(choices,12000,now())!=2||s.sweepCard(choices,499,now())!=-1)return 1503;
        // A failed attempt on the unused card must not starve the four
        // previously placed cards when they become available again.
        s.slots.clear();
        for(int i:{0,1,3,4}){
            s.slots[choices[i].x].made=1;
            s.units.emplace_back(P(choices[i].x,82),choices[i].x);
        }
        for(int i=0;i<5;i++){
            int pick=s.sweepCard(choices,20000,now());
            if(pick<0||s.sweepAttempts.count(choices[pick].x)||(!i&&pick!=2))return 1515;
            s.sweepStep(false,choices[pick].x);
            if(!s.sweepUpgrade)return 1504;
            int target=s.upgradeTarget(20000);
            if(target!=i+2)return 1516;
            s.units[target].lastVisit=++s.visit;
            s.sweepStep(true,target);
        }
        if(s.sweepAttempts.size()!=5)return 1517;
        s.units.erase(s.units.begin()+3,s.units.end());
        if(s.sweepLeft||s.sweepUpgrade)return 1505;
        for(int i=0;i<8;i++)s.failedVisit(0);
        s.units[0].next=0;s.units[2].lastVisit=20;
        if(s.units[0].failedVisits!=10||s.upgradeTarget(50000)!=2)return 1506;
        s.units[2].maximum=true;
        if(s.upgradeTarget(50000)!=-1)return 1507;
        Session other(ui,two,[](int,const string&){},nullptr,{});
        other.units.emplace_back(P{100,91},114);
        if(other.sweepLeft||other.upgradeTarget(50000)!=0)return 1508;
        s.reset();
        if(s.sweepLeft||!s.units.empty()||s.lastCardX||!s.sweepAttempts.empty())return 1509;
        fprintf(stderr,"RC15: 10 failed visits, 5 cards and 5 units, limits, funds, isolated windows and new match OK\n");
    }
    if(auto crop=qEnvironmentVariable("WP_RC15_MAX");!crop.isEmpty()){
        QImage img=QImage(crop).convertToFormat(QImage::Format_ARGB32);
        if(img.width()<194||img.height()<663)return 1510;
        Mat label=Mat(img.height(),img.width(),CV_8UC4,img.bits())(Rect(78,587,116,76));
        Mat source=raw(data/"panel40.raw");
        if(source.empty())return 1511;
        for(int w:{800,960,1280,1366,1920,2560}){
            Mat frame;cv::resize(source,frame,{w,cvRound(w*9./16)});
            auto rect=viewport(frame,244./320,121./180,18./320,12./180);
            cv::resize(label,frame(rect),rect.size(),0,0,cv::INTER_AREA);
            auto info=panel(frame);
            if(!info.open||!info.maximum||info.offer||info.price>0||upgradeSurface(frame,info))return 1512;
        }
        Replay ui;
        ui.frame=source.clone();
        Rect area(1952,968,144,96);
        Mat clean=source.clone();
        cv::resize(label,clean(area),area.size(),0,0,cv::INTER_AREA);
        ui.frame(area).setTo(cv::Scalar::all(0));
        ui.onAim=[&](P q){if(q==P(160,33))ui.frame=clean;};
        ui.action=[&](P q){if(q==P(308,53))ui.frame=raw(data/"fullring.raw");};
        Session s(ui,one,[](int,const string&){},nullptr,{});
        s.units={Unit({101,93},114),Unit({150,92},114)};
        s.upgrade(0,ui.frame);
        if(!s.units[0].maximum||s.units[1].maximum||s.upgrades||s.upgradeTarget(50000)!=1||
           ui.clicks!=vector<P>{P(308,53)})return 1513;
        ui.clicks.clear();ui.frame=source;s.upgrade(0,ui.frame);
        if(ui.clicks!=vector<P>{P(308,53)}||s.upgrades)return 1514;
        for(int transition:{0,1,2}){
            Replay ui2;ui2.frame=transition==0?clean:source;
            Session check(ui2,one,[](int,const string&){},nullptr,{});
            check.job.opt.forceAll=check.playing=true;
            check.units.emplace_back(P{101,93},114);
            ui2.onAim=[&](P q){if(q==P(253,127)&&transition==1)ui2.frame=clean;};
            ui2.action=[&](P q){
                if(q==P(253,127)&&transition==2)ui2.frame=clean;
                if(q==P(308,53))ui2.frame=raw(data/"fullring.raw");
            };
            check.upgrade(0,ui2.frame);
            if(std::count(ui2.clicks.begin(),ui2.clicks.end(),P(253,127))!=(transition==2)||
               check.upgrades!=(transition==2)||check.units[0].maximum!=(transition!=1))return 20219;
        }
        fprintf(stderr,"RC202: MAX before hover, on hover and after purchase OK\n");
        fprintf(stderr,"RC15: pointer over MAX, six scales, off-hover reread, close only, peer still eligible OK\n");
    }
    {
        lobby::WinterView bad;bad.clear=bad.stable=bad.blue=true;
        lobby::WinterRoute walk;
        string same(280,'C');
        for(int k=1;k<=3;k++){
            auto move=walk.steer(bad,same,k,0,true,{1,185,"teacher"});
            if((move.mask&1)||(k==3&&!(move.mask&4)))return 1905;
        }
        lobby::WinterRoute peer;
        if(peer.steer(bad,same,4,0,true,{}).mask&4)return 1906;
        bad.blue=false;bad.x=199;bad.gate=true;bad.width=27;
        if(walk.steer(bad,same,5,0,false,{}).mask!=1)return 1907;
        lobby::School school;school.demos.clips.resize(3);
        Session a(replay,two,[](int,const string&){},nullptr,{});
        a.route.school=&school;a.route.zone=lobby::snow;
        a.taught({1,lobby::snow,now()+3});a.taught({1,lobby::snow,now()+3});
        a.gradeRoute(true,lobby::snow,true);
        a.taught({2,lobby::snow,now()+3});a.finishLeg(lobby::snow,true);
        a.finishLeg(lobby::snow,false);
        if(school.demos.crossings[1][lobby::snow].attempts!=1||
           school.demos.crossings[2][lobby::snow].passed!=1||
           school.demos.preference(2,lobby::snow)<1||school.demos.preference(2,lobby::room)!=0)return 1908;
    }
    auto rc9Frame=[](QString name)->Mat{
        auto im=QImage(name).convertToFormat(QImage::Format_ARGB32);
        if(im.isNull())return {};
        return Mat(im.height(),im.width(),CV_8UC4,im.bits()).clone();
    };
    if(auto dir=qEnvironmentVariable("WP_RC20_LOBBY");!dir.isEmpty()){
        for(auto size:{cv::Size(800,600),cv::Size(960,540),cv::Size(1280,720),cv::Size(1920,1080)}){
            auto shot=[&](QString id){
                Mat src=rc9Frame(dir+"/window-"+id+".png"),dst;
                if(src.empty())throw Lost("RC20 sample missing");
                cv::resize(src,dst,size);return lobby::normalize(dst);
            };
            auto queue=shot("1-3"),open=shot("1-0"),side=shot("5-1");
            lobby::Walker lane;lane.zone=lobby::snow;lane.exitStep=3;lane.wrongSeries=2;
            auto mixed=lane.clearPad(queue,open);
            int a=lobby::WinterView::openLane(open),b=lobby::WinterView::openLane(side);
            auto clear=lane.clearPad(open,open);
            fprintf(stderr,"RC20: %dx%d clear lane %d, side %d, mixed %d, move %d\n",size.width,size.height,a,b,mixed.mask,clear.mask);
            if(mixed.mask||!a||!b||!(clear.mask&16)||(clear.mask&4)||lane.exitStep)return 2920;
            lane.exitStep=3;lane.zone=lobby::room;
            if(lane.clearPad(open,open).mask)return 2921;
            lane.zone=lobby::snow;lane.loading=true;
            if(lane.clearPad(open,open).mask)return 2922;
        }
    }
    if(auto dir=qEnvironmentVariable("WP_RC18_LOBBY");!dir.isEmpty()){
        // Offline observations only. Never persist screenshots or connect a client.
        struct Walk18:Replay{
            vector<int> moves;
            void walk(int mask,int ms)override{
                if(ms<20||ms>320)throw Lost("RC18 duration");
                moves.push_back(mask);
            }
        };
        auto field=rc9Frame(qEnvironmentVariable("WP_RC2_FIXTURES")+"/playing.png");
        if(field.empty())return 2820;
        for(auto size:{cv::Size(800,600),cv::Size(960,540),cv::Size(1280,720),cv::Size(1920,1080)}){
            Mat samples[4];
            for(int i=0;i<4;i++){
                auto shot=rc9Frame(dir+QString("/window-6-%1.png").arg(i));
                if(shot.empty())return 2821;
                cv::resize(shot,samples[i],size);
            }
            auto snow=lobby::normalize(samples[0]),room=lobby::normalize(samples[1]);
            auto plaza=lobby::normalize(samples[2]),blocked=lobby::normalize(samples[3]);
            if(lobby::floorZone(snow)!=lobby::snow||lobby::floorZone(room)!=lobby::room||
               lobby::floorZone(plaza)!=lobby::plaza||lobby::floorZone(blocked)!=lobby::room)return 2822;
            lobby::Walker outdoors;outdoors.zone=lobby::snow;
            auto at=outdoors.local(snow,lobby::describe(snow));
            auto v=lobby::WinterView::see(snow,snow,at,lobby::winterSign(snow),false);
            auto steer=outdoors.winter.steer(v,lobby::describe(snow),10,0,false,{1,175,"teacher"});
            if(!v.blue||!steer.mask||(steer.mask&1)||outdoors.winter.locked())return 2823;
            auto inside=lobby::WinterView::see(room,room,{}, {},false);
            if(inside.clear)return 2824;
            int releases=0;
            lobby::Walker stuck;stuck.zone=lobby::room;
            for(int i=0;i<12;i++){
                auto desc=lobby::describe(blocked);
                auto target=stuck.local(blocked,desc);
                if(!target.foot)return 2825;
                auto action=stuck.planStep(target,desc,blocked,true);
                if(stuck.guide.lock.x<0){if(!(action.mask&4))return 2826;++releases;break;}
            }
            if(releases!=1)return 2827;
            // Keep the genuine match bar, balance and cards. Add just enough
            // sidebar colour to reproduce RC17's ambiguous lobby classifier.
            Mat match;cv::resize(field,match,size);
            auto paint=[&](int x,int y,cv::Scalar c){
                match(Rect(x*size.width/400,y*size.height/300,14*size.width/400,12*size.height/300)).setTo(c);
            };
            paint(8,80,{15,190,230,255});paint(8,104,{15,198,17,255});
            paint(8,128,{195,45,22,255});paint(368,138,{25,190,230,255});paint(286,10,{5,216,10,255});
            if(!lobby::hud(lobby::normalize(match))||!board(match)||healthPercent(match)<80)return 2828;
            for(bool endless:{true,false}){
                Walk18 sim;Job j=two;j.opt.transit=true;j.opt.infinite=endless;j.opt.world=endless?0:1;
                string result;
                Session s(sim,j,[&](int,const string& msg){if(msg.starts_with("Итог матча"))result=msg;},nullptr,{});
                s.playing=true;s.history.wave=29;s.slots[114].made=3;s.upgrades=8;s.started=now()-300;
                auto intact=[&]{return s.playing&&!s.route.active&&s.upgrades==8&&s.deployedCount()==3&&
                    s.history.wave==29&&sim.moves.empty()&&sim.clicks.empty();};
                sim.frame=match;
                if(s.travel(match)||!intact())return 2829;
                sim.frame=samples[1];
                if(!s.travel(sim.frame)||!s.lobbyCandidate||!intact())return 2830;
                s.lobbyCandidate-=2;sim.frame=match;
                if(!s.travel(samples[1])||s.lobbyCandidate||!intact())return 2831;
                s.history.wave=30;s.observeEnd({Outcome::loss,{}});
                if(result.find("постановок 3 · волна 30 · улучшений 8")==string::npos)return 2832;
                if(endless){
                    s.reset();s.playing=true;s.upgrades=8;s.slots[114].made=3;
                    sim.frame=samples[1];
                    if(!s.travel(sim.frame)||!s.lobbyCandidate||s.route.active)return 2833;
                    s.lobbyCandidate-=2;
                    if(!s.travel(sim.frame)||!s.route.active||s.playing||s.deployedCount()||
                       s.upgrades||s.lobbyCandidate||!sim.clicks.empty())return 2834;
                }
            }
            fprintf(stderr,"RC18: %dx%d ordinary queues, blocked hall, mixed HUD, wave 29->30 counters 3/8, real lobby reset OK\n",size.width,size.height);
        }
    }
    {
        std::array<lobby::Walker,6> lanes;
        for(auto& n:lanes){n.zone=lobby::snow;n.lobbySince=1;}
        lobby::WinterView look;look.clear=look.stable=look.text=true;look.width=30;
        // Real RC10 lane 2, corrected by only 4-5 pixels per visit.
        double t=165;
        for(int x:{136,141,145,149,153,157,161,167,171,174}){
            look.x=x;
            auto& lane=lanes[1];
            lane.stairs.observe(look,t);
            auto move=lane.winter.steer(look,string(280,char(x/2)),t,0,false,{});
            if(move.mask!=3||move.ms<120||lane.expired(t))return 2101;
            t+=4;
        }
        for(int k=0;k<6;k++)if(lanes[k].expired(t)!=(k!=1))return 2102;
        {
            lobby::WinterRoute fast;
            auto moving=look;moving.x=140;
            auto start=fast.steer(moving,string(280,'A'),10,0,false,{});
            fast.lastMask=start.mask;moving.x=146;
            auto next=fast.steer(moving,string(280,'N'),14,0,false,{});
            if(start.mask!=3||next.mask!=3||next.ms<=start.ms||next.ms>236)return 2201;
            fast.lastMask=3;moving.blue=true;
            if(fast.steer(moving,string(280,'W'),17,0,false,{}).mask&1)return 2202;
            moving.blue=false;moving.x=198;moving.width=35;
            lobby::WinterRoute lane;
            auto forward=lane.steer(moving,string(280,'L'),10,0,false,{});
            lane.lastMask=forward.mask;moving.width=40;
            auto second=lane.steer(moving,string(280,'Y'),13,0,false,{});
            if(second.mask!=1||second.ms<=forward.ms||second.ms>280)return 2203;
            lane.lastMask=1;moving.width=44;
            auto stride=lane.steer(moving,string(280,'Q'),15,0,false,{});
            if(stride.mask!=1||stride.ms!=300)return 2331;
            moving.stable=false;
            if(lane.steer(moving,string(280,'Z'),16,0,false,{}).mask)return 2204;
            fprintf(stderr,"RC12: verified progress %d -> %d ms, straight %d -> %d ms; pad and unstable frame stopped\n",
                start.ms,next.ms,forward.ms,second.ms);
        }
        auto& n=lanes[1];
        for(int k=0;k<20;k++)n.stairs.observe(look,t+k*4);
        if(!n.expired(t+80))return 2103;
        look.gate=true;look.text=false;look.stairWidth=look.width=58;look.x=196;
        for(double at:{300.,360.,450.}){
            n.stairs.observe(look,at);
            if(n.expired(at+10))return 2104;
        }
        n.zone=lobby::plaza;if(!n.expired(452))return 2105;
        n.zone=lobby::snow;look.blue=true;n.stairs.observe(look,452);
        if(!n.expired(452))return 2106;
        Job endless=two;endless.opt.infinite=true;
        Session combat(replay,endless,[](int,const string&){},nullptr,{});
        combat.units.emplace_back(P(122,63),114);
        combat.units.emplace_back(P(133,68),114);
        for(int seconds:{4,8,16,32,60,60})
            if(combat.units.front().deferUnreadable(now())!=seconds||combat.upgradeTarget(34243)!=1)return 2107;
        combat.failedBuild({184,10000},{213,74},14);combat.refreshSites(now()+95);
        if(!combat.failed.empty())return 2108;
        combat.failedBuild({184,10000},{213,74},14);combat.refreshSites(now()+150);
        if(combat.failed.empty())return 2109;
        combat.clearSites();if(!combat.unpaidSites.empty())return 2110;
        fprintf(stderr,"RC11: six isolated timers, slow alignment, stalled sign, stairs, battle retry limits OK\n");
    }
    {
        QTemporaryDir tmp;
        if(!tmp.isValid())return 2320;
        StrongOpenings store;store.file=std::filesystem::path(tmp.path().toStdWString())/"examples.txt";
        field::Input x{};x[275]=.12f;x[273]=.3f;
        auto good=StrongOpenings::encode({105,65},x);
        if(store.remember({good},3)||!store.remember({good},43))return 2321;
        StrongOpenings copy;copy.read(store.file);
        if(copy.items.size()!=1||!StrongOpenings::similar(good,copy.items.front()))return 2322;
        x[275]=0;x[285]=.12f;
        if(StrongOpenings::similar(good,StrongOpenings::encode(good.q,x)))return 2323;
    }
    if(qEnvironmentVariableIsSet("WP_RC13_SEED")){
        StrongOpenings saved;
        saved.read(std::filesystem::path(qEnvironmentVariable("WP_RC13_SEED").toStdWString()));
        if(saved.items.size()!=6)return 2326;
        for(int i=0;i<6;i++){
            const auto& spot=saved.items[i];
            if(spot.wave!=(i<3?43:53)||!StrongOpenings::similar(spot,spot)||
               StrongOpenings::similar(spot,saved.items[(i+3)%6]))return 2327;
        }
        fprintf(stderr,"RC13: two independent Endless openings, 3 sites each, no cross-match\n");
    }
    if(qEnvironmentVariableIsSet("WP_RC13_LOSS")){
        for(int i=0;i<12;++i){
            auto frame=rc9Frame(qEnvironmentVariable("WP_RC13_LOSS")+QString("/window-6-%1.png").arg(i));
            if(frame.empty())return 2314;
            for(auto size:{cv::Size(800,600),cv::Size(960,540),cv::Size(1280,720),cv::Size(1920,1080)}){
                Mat image;cv::resize(frame,image,size);
                auto end=outcome(image);
                if(i<=4||i>=10){
                    if(end.state!=Outcome::loss||dist(end.yes,{136,152})>2)return 2315;
                    Replay input;input.frame=image;
                    Job repeat=two;repeat.opt.loss=true;
                    Session ru(input,repeat,[](int,const string&){},nullptr,{});ru.shared=true;
                    ru.retry(end);
                    if(input.clicks.size()!=1||dist(input.clicks[0],{130,152})>2)return 2324;
                    if(i==0){
                        input.clicks.clear();
                        Session gone(input,repeat,[](int,const string&){},nullptr,{});gone.shared=true;
                        input.onAim=[&](P){input.frame=Mat::zeros(image.size(),image.type());};
                        gone.retry(end);
                        if(!input.clicks.empty())return 2325;
                    }
                }else if(end.yes.x)return 2316;
            }
            if(i==0)for(Rect box:{Rect(490,437,125,44),Rect(375,447,65,17),Rect(310,370,340,50)}){
                Mat neg=frame.clone();neg(box).setTo(cv::Scalar(34,34,34,255));
                if(outcome(neg).yes.x)return 2317;
            }
        }
        fprintf(stderr,"RC13: RU replay 7 x 4, loading/battle 5 x 4, missing controls x 3 OK\n");
    }
    if(qEnvironmentVariableIsSet("WP_RC11_NINE")&&qEnvironmentVariableIsSet("WP_RC11_TEN")){
        auto shot=[&](int rc,const char* name){
            return rc9Frame(qEnvironmentVariable(rc==9?"WP_RC11_NINE":"WP_RC11_TEN")+
                "/diagnostics/window-"+QString::fromLatin1(name)+".png");
        };
        auto observe=[](const Mat& frame){
            auto m=lobby::normalize(frame);lobby::Walker w;w.zone=lobby::snow;
            auto at=w.local(m,lobby::describe(m));
            return lobby::WinterView::see(m,m,at,lobby::winterSign(m),false);
        };
        for(auto name:{"5-4","6-2"}){
            auto f=shot(9,name);if(f.empty())return 2111;
            for(auto size:{cv::Size(800,600),cv::Size(960,540),cv::Size(1280,720)}){
                Mat sample;cv::resize(f,sample,size);
                auto v=observe(sample);
                lobby::Walker lane;lane.zone=lobby::snow;lane.lobbySince=1;lane.stairs.observe(v,288);
                auto move=lane.winter.steer(v,lobby::describe(lobby::normalize(sample)),288,0,false,{});
                fprintf(stderr,"RC11: stairs %s %dx%d x%d width%d mask%d\n",name,size.width,size.height,v.x,v.stairWidth,move.mask);
                if(!v.atSteps()||lane.expired(289)||move.mask!=1)return 2112;
            }
        }
        for(auto name:{"5-2","5-6","5-11","1-1","3-5"}){
            auto f=shot(9,name);if(f.empty()||observe(f).atSteps()||home::homeTour(f))return 2113;
        }
        for(auto name:{"1-0","2-0","2-2"}){
            auto f=shot(10,name);if(f.empty())return 2114;
            auto view=observe(f);
            lobby::Walker lane;lane.zone=lobby::snow;lane.lobbySince=1;lane.stairs.observe(view,178);
            if(!view.text||lane.expired(190)||!lane.expired(222))return 2115;
        }
        auto side=shot(10,"4-3"),shop=shot(10,"4-1");
        if(side.empty()||shop.empty())return 2116;
        auto angle=observe(side);
        fprintf(stderr,"RC11: side stairs cue %d, shop cue %d\n",angle.turnHint,observe(shop).turnHint);
        if(angle.turnHint!=128||observe(shop).turnHint)return 2117;
        lobby::WinterRoute nav;
        if(nav.steer(angle,lobby::describe(lobby::normalize(side)),100,0,false,{}).mask!=128)return 2118;
        auto tour=shot(9,"4-7");
        if(tour.empty()||!home::homeTour(tour))return 2119;
        auto missing=tour.clone();missing(Rect(740,343,187,45)).setTo(cv::Scalar(10,10,10,255));
        if(home::homeTour(missing))return 2120;
        Job managed=two;managed.opt.infinite=managed.opt.transit=true;
        int requests=0;bool owner=false;
        managed.recover=[](Window){return std::optional<Window>{};};
        managed.confirmClose=[&](Window w){return owner&&w==two.window;};
        managed.closeFault=[&](Window w){if(w!=two.window)return false;++requests;return true;};
        // Force both timers past their limits before the first full travel()
        // call. No previously cached sign, stair watch or teacher is available.
        for(int slot=1;slot<=6;++slot){
            struct StepReplay:Replay{
                int mask=0;
                void walk(int k,int)override{mask=k;}
                void view(int,int,int)override{mask=-1;}
            } screen;
            auto f=shot(9,slot%2?"5-4":"6-2");
            cv::resize(f,screen.frame,{800,600});
            auto j=managed;j.opt.slot=slot;j.opt.rejoin=true;
            Session trial(screen,j,[](int,const string&){},nullptr,{});
            trial.route.active=true;trial.route.zone=lobby::snow;
            trial.route.lobbySince=trial.route.entered=now()-250;
            bool handled=trial.travel(screen.frame);
            if(!handled||screen.mask!=1||requests||trial.closeSent||trial.route.expired(now())||
               !screen.clicks.empty()){
                fprintf(stderr,"RC11: timer trace slot %d handled %d mask %d close %d zone %d guard %d\n",
                    slot,handled,screen.mask,requests,trial.route.zone,trial.route.approachingSteps(now()));
                return 2124;
            }
        }
        fprintf(stderr,"RC11: all 6 timer replays walked after 250s, zero close requests\n");
        Replay ui;ui.frame=tour;
        Session test(ui,managed,[](int,const string&){},nullptr,{});
        test.closeSent=now()-7;test.travel(tour);if(requests)return 2121;
        owner=true;ui.frame=missing;test.travel(tour);if(requests)return 2122;
        ui.frame=tour;test.travel(tour);test.travel(tour);
        if(requests!=1||!test.homeClose||!ui.clicks.empty())return 2123;
        fprintf(stderr,"RC11: Home tour, owner, stale frame and single retry OK\n");
    }
    if(qEnvironmentVariableIsSet("WP_RC10_PAIR")){
        auto pair=rc9Frame(qEnvironmentVariable("WP_RC10_PAIR"));
        auto tree=rc9Frame(qEnvironmentVariable("WP_RC10_TREE"));
        if(pair.cols<1614||pair.rows<630||tree.cols<787||tree.rows<610)return 2010;
        int n=0;
        for(auto f:{pair(Rect(0,31,798,599)),pair(Rect(814,31,800,599)),tree(Rect(4,20,783,590))}){
            ++n;
            for(int width:{800,1280,1920}){
                Mat frame;cv::resize(f,frame,{width,width==800?600:width*9/16});
                auto m=lobby::normalize(frame);auto desc=lobby::describe(m);
                lobby::Walker lane;lane.zone=lobby::snow;
                auto at=lane.local(m,desc);
                auto v=lobby::WinterView::see(m,m,at,lobby::winterSign(m),false);
                auto move=lane.winter.steer(v,desc,1,0,false,{1,175,"teacher"});
                fprintf(stderr,"RC10: example %d width %d portal %d outdoors %d reverse %d mask %d\n",
                    n,width,lobby::WinterView::sidePortal(m),lobby::outdoors(m),v.reverse,move.mask);
                if(!v.reverse||move.mask!=v.reverse||move.ms!=295)return 2011;
                lobby::WinterView door;door.clear=door.stable=door.text=true;door.x=200;door.width=32;
                if(lane.winter.steer(door,desc,2,0,false,{}).mask!=1)return 2012;
            }
        }
    }
    if(qEnvironmentVariableIsSet("WP_CHAT_OPEN")){
        for(auto name:{"WP_CHAT_OPEN","WP_CHAT_CLOSED"}){
            auto f=rc9Frame(qEnvironmentVariable(name));
            if(f.empty())return 1901;
            for(double scale:{.9,1.,1.25,1.5}){
                Mat a;cv::resize(f,a,{},scale,scale);
                auto p=openBubble(a);
                if((name==string("WP_CHAT_OPEN"))!=(p.x>0))return 1904;
                fprintf(stderr,"RC9: %s %.2f = %d,%d\n",name,scale,p.x,p.y);
            }
        }
    }
    if(qEnvironmentVariableIsSet("WP_CHAT_OPEN")&&qEnvironmentVariableIsSet("WP_RC2_FIXTURES")){
        auto src=rc9Frame(qEnvironmentVariable("WP_RC2_FIXTURES")+"/playing.png");
        auto open=rc9Frame(qEnvironmentVariable("WP_CHAT_OPEN"));
        auto closed=rc9Frame(qEnvironmentVariable("WP_CHAT_CLOSED"));
        for(int w:{800,1280,1920}){
            Replay screen;cv::resize(src,screen.frame,{w,w==800?600:w*9/16});
            Session s(screen,two,[](int,const string&){},nullptr,{});
            auto draw=[&](Mat icon){icon.copyTo(screen.frame(Rect(0,0,icon.cols,icon.rows)));s.chatDue=0;};
            draw(open);
            Mat original=screen.frame.clone();draw(closed);
            if(s.hideChat(original,false)||!screen.clicks.empty())return 1919;
            draw(open);
            if(!s.hideChat(screen.frame,false)||screen.clicks.size()!=1)return 1920;
            auto p=screen.clicks.front();
            if(std::abs(p.x*w/320.-117)>3.1||std::abs(p.y*screen.frame.rows/180.-15)>3.1)return 1921;
            draw(closed);
            if(s.hideChat(screen.frame,false)||screen.clicks.size()!=1)return 1922;
        }
        fprintf(stderr,"RC9: chat: changed state cancelled, open clicked once, closed left alone at 800/1280/1920\n");
    }
    if(auto dir=qEnvironmentVariable("WP_RC9_LOBBY");!dir.isEmpty()){
        for(int id:{3,5,6}){
            auto f=rc9Frame(dir+"/diagnostics/window-"+QString::number(id)+"-0.png");
            if(f.empty())return 1902;
            auto m=lobby::normalize(f);auto d=lobby::describe(m);
            lobby::Walker w;w.zone=lobby::snow;
            auto at=w.local(m,d);
            auto view=lobby::WinterView::see(m,m,at,lobby::winterSign(m),false);
            auto move=w.winter.steer(view,d,1,0,at.cue==lobby::wrongPad||at.cue==lobby::avoid,{});
            if(id==5){
                if(!view.gate||std::abs(view.x-182)>9||!(move.mask&1))return 1915;
                auto rejected=at;rejected.cue=lobby::wrongPad;
                if(lobby::WinterView::see(m,m,rejected,{},false).gate)return 1916;
            }else if(view.gate||(move.mask&1))return 1917;
            int width=0,x=lobby::staircase(m,&width);
            fprintf(stderr,"RC9: lobby %d x %d w %d cue %d clear %d blue %d tree %d path %d side %d text %d gate %d return %d crate %d\n",
                id,x,width,int(at.cue),view.clear,view.blue,view.tree,view.path,view.side,view.text,view.gate,view.returning,view.crate);
        }
        Replay screen;screen.frame=rc9Frame(dir+"/diagnostics/window-2-6.png");
        if(screen.frame.empty())return 1903;
        // Diagnostic snapshots were stretched to 960x540. Restore the
        // original game client dimensions before reading the digits.
        cv::resize(screen.frame,screen.frame,{800,600},0,0,cv::INTER_LINEAR);
        Session sc(screen,two,[](int,const string&){},nullptr,{});
        sc.job.opt.field=sc.playing=sc.shared=sc.crowded=true;sc.started=now();
        sc.units.push_back({{93,77},114});sc.units[0].verifiedPanel=true;
        sc.panelIndex=0;sc.closing=sc.recheckFunds=sc.buildNext=true;sc.closeFailures=2;
        auto p=panel(screen.frame);sc.tick();
        if(balance(screen.frame)!=2895||p.price!=1800||screen.clicks.size()!=1||
           screen.clicks[0]!=p.buy||!sc.upgradeTicket||sc.upgrades)return 1918;
        fprintf(stderr,"RC9: closing cash %d price %d clicks %d ticket %d buy %d\n",balance(screen.frame),p.price,int(screen.clicks.size()),
            int(bool(sc.upgradeTicket)),int(!screen.clicks.empty()&&screen.clicks.front()==p.buy));
    }
    {
        struct Steps:Replay{int moves=0;void walk(int,int)override{++moves;}} s;
        Session sc(s,two,[](int,const string&){},nullptr,{});
        sc.playing=sc.job.opt.turn=true;sc.started=now();
        s.frame=raw(data/"c96a.raw");auto a=analyze(s.frame,nullptr,true);
        fprintf(stderr,"RC9: scout board %d hp %d vote %d entries %d road %d scout %d\n",board(s.frame),healthPercent(s.frame),vote(s.frame),a.entries(),cv::countNonZero(a.road),int(sc.scout(s.frame,a)));
        if(s.moves!=1||sc.scout(s.frame,a))return 1909;
        sc.scoutDue=0;sc.units.push_back({{93,77},114});
        if(sc.scout(s.frame,a))return 1910;
        sc.units.clear();
        if(sc.scout(s.frame,analyze(raw(data/"exit.raw"),nullptr,true)))return 1911;
        if(!sc.scout(s.frame,a))return 1912;
        sc.scoutDue=0;
        if(sc.scout(s.frame,a)||s.moves!=2)return 1913;
    }
    {
        // RC6 slot 3 turned, then consumed a teacher step on the very next
        // visit. An occlusion may only rescan; when the caption leaves the
        // screen the two posts and stairs must take over.
        using Way=lobby::WinterRoute;
        const string view(280,'C');
        Way nav;
        lobby::WinterView look;look.clear=look.stable=true;
        look.x=99;look.width=30;look.text=true;
        Way::Step bad{1,194,"teacher"};
        if(nav.steer(look,view,10,0,false,bad).mask!=64)return 1801;
        lobby::WinterView lost;lost.stable=lost.clear=true;
        if(nav.steer(lost,view,13,0,false,bad).mask||!nav.locked()||
           nav.steer(lost,view,16,0,false,bad).mask!=64)return 1802;
        look.text=false;look.gate=true;look.x=196;look.width=58;look.clear=false;
        if(nav.steer(look,view,19,0,false,bad).mask!=1||nav.phase!=Way::climb)return 1803;
        look.clear=true;
        if(nav.steer(look,view,22,2,false,bad).mask!=17||
           !(nav.steer(look,view,25,2,false,bad).mask&10)||
           !(nav.steer(look,view,28,2,false,bad).mask&4)||nav.locked())return 1804;
        lost.blue=true;
        if(nav.steer(lost,view,30,0,false,bad).mask&1)return 1805;
        Way occluded;
        lobby::WinterView dark;dark.stable=true;
        if(occluded.steer(dark,view,2,0,false,bad).mask||
           !(occluded.steer(dark,view,4,0,false,bad).mask&(64|128)))return 1817;
        dark.stable=false;
        if(occluded.steer(dark,view,6,0,false,bad).mask)return 1818;
        Session trial(replay,two,[](int,const string&){},nullptr,{});
        for(int i:{8,19}){
            trial.lastWalk={1,lobby::snow,now()-56,1};trial.squareDecisions=i;
            trial.gradeRoute(true,lobby::snow,true);
            trial.gradeRoute(true,lobby::snow);
        }
        trial.lastWalk={1,lobby::snow,0,1};trial.squareDecisions=26;
        trial.gradeRoute(true,lobby::snow);
        if(trial.routeScores[1][lobby::snow].runs!=2||trial.routeScores[1][lobby::snow].passed!=2)return 1806;
        fprintf(stderr,"RC7: hidden sign, stairs, blocked jump/side/retreat and delayed route credits OK\n");
    }
    if(std::filesystem::exists(data/"right15.raw")&&std::filesystem::exists(data/"left15.raw")){
        // Feed real changes of view. These are replay decisions, not a closed
        // loop simulation of Roblox physics. Each client owns a different lock.
        auto loadFrame=[&](bool left,int k){
            std::ifstream f(data/(left?"left15.raw":"right15.raw"),std::ios::binary);
            Mat m(300,400,CV_8UC4);
            if(!f.seekg(k*480000).read((char*)m.data,480000))throw Lost("winter sample");
            return m;
        };
        struct Walk:Replay{
            int mask=0;
            void walk(int k,int ms)override{
                if(ms<20||ms>320)throw Lost("winter duration");
                mask=k;
            }
            void view(int,int,int)override{mask=-1;}
        };
        for(int slot=1;slot<=6;++slot){
            Walk sim;Job job=two;job.opt.slot=slot;job.opt.transit=job.opt.infinite=true;
            Session client(sim,job,[](int,const string&){},nullptr,{});
            client.route.active=true;client.route.zone=lobby::snow;client.route.entered=now();
            bool left=slot%3!=0;
            auto frames=slot%3==0?vector<int>{26,27,30,32,33,34}:
                slot%3==1?vector<int>{67,68,72,73,74,75}:vector<int>{99,100,101,102,103,104};
            for(int k:frames){
                sim.mask=0;sim.frame=loadFrame(left,k);
                if(!client.travel(sim.frame)||!sim.clicks.empty())return 1807;
                if((k==26||k==27||k==67||k==68)&&(sim.mask&1))return 1808;
                if(k==frames.back()&&(!(sim.mask&1)||!client.route.winter.locked())){
                    fprintf(stderr,"RC7: top of stairs %d, mask %d, zone %d, lock %d\n",
                        k,sim.mask,client.route.zone,client.route.winter.x);
                    return 1809;
                }
            }
            sim.mask=0;sim.frame=loadFrame(false,36);
            if(!client.travel(sim.frame)||sim.mask||!sim.clicks.empty())return 1810;
            for(int k:{38,39,40,43,43}){
                sim.frame=loadFrame(false,k);
                if(!client.travel(sim.frame))return 1811;
            }
            if(client.route.zone!=lobby::room||client.route.winter.locked()||sim.clicks.size()!=1||
               dist(sim.clicks.front(),{142,139})>4)return 1812;
            client.newConnection();
            if(client.route.zone!=lobby::unknown||client.route.starts||client.route.winter.locked())return 1813;
        }
        fprintf(stderr,"RC7: 6 isolated replays, 3 stair sequences plus same teleport, hall and START, no duplicate clicks\n");
    }
    {
        using Bank=lobby::Demonstrations;
        string a(280,'C'),b(280,'D'),c(280,'E'),other(280,'M');
        Bank bank;Bank::Cursor cursor;Bank::Trail trail;
        for(auto first:{a,other})bank.clips.push_back({
            {lobby::snow,1,125,0,0,0,first,b},{lobby::snow,1,125,0,0,0,b,c},
            {lobby::snow,first==a?2:8,120,0,0,0,c,c}});
        trail.observe(lobby::snow,a);trail.observe(lobby::snow,b);trail.observe(lobby::snow,c);
        auto pick=bank.sequence(cursor,trail);
        if(!pick||pick->mask!=2)return 1822;
        trail.observe(lobby::room,c);
        if(bank.sequence(cursor,trail))return 1823;
        lobby::WinterRoute route;lobby::WinterView obs;
        obs.stable=obs.clear=obs.text=true;obs.x=196;obs.width=39;
        auto move=route.steer(obs,a,1,0,false,{});
        route.remember(move,a);obs.x=-1;obs.text=false;
        if(route.steer(obs,b,2,0,false,{}).mask||route.steer(obs,b,3,0,false,{}).mask!=4||
           route.steer(obs,a,4,0,false,{}).mask)return 1824;
        lobby::Walker hall;hall.zone=lobby::room;
        Mat m(300,400,CV_8UC4,cv::Scalar(40,40,40,255));
        for(int x:{110,123,136,150,165,174})hall.follow({lobby::room,x,{},0,38,0,lobby::entrance,160},a,m);
        if(hall.guide.flat||hall.guide.lock.x!=174)return 1825;
        fprintf(stderr,"RC8: sequence disambiguation, bounded reversal and hall alignment OK\n");
    }
    if(auto dir=qEnvironmentVariable("WP_RC8_LOBBY");!dir.isEmpty()){
        lobby::Demonstrations demos;
        if(!demos.load(std::filesystem::path(dir.toStdWString())/"teacher-endless-v1.txt")||demos.clips.size()!=8)return 1826;
        int clips=0,steps=0,angles=0,matched[2]{};
        for(int i=0;i<8;i++){
            lobby::Demonstrations::Trail trail;
            bool found[2]{};
            for(auto& step:demos.clips[i]){
                if(step.zone!=lobby::snow&&step.zone!=lobby::room)continue;
                trail.observe(step.zone,step.before);
                if(trail.older.empty())continue;
                lobby::Demonstrations::Cursor cur;
                auto hit=demos.sequence(cur,trail);
                if(hit==&step){
                    ++steps;angles+=!!(hit->dx||hit->dy||hit->wheel);
                    found[step.zone==lobby::room]=true;
                }
            }
            matched[0]+=found[0];matched[1]+=found[1];clips+=found[0]&&found[1];
        }
        fprintf(stderr,"RC8: teacher self-match snow %d/8 hall %d/8, %d steps including %d camera\n",matched[0],matched[1],steps,angles);
        if(clips!=8||!angles)return 1827;
        // For each new recording, hide that whole route and compare the
        // resulting suggestions with the recorded input, before motion guards.
        for(int mode=0;mode<2;++mode){
            int keys=0,turns=0,walkSamples=0,cameraSamples=0;
            for(int i=3;i<8;i++){
                auto other=demos;other.clips.erase(other.clips.begin()+i);
                lobby::Demonstrations::Trail trail;
                for(auto& step:demos.clips[i]){
                    if(step.zone!=lobby::snow)continue;
                    trail.observe(step.zone,step.before);
                    if(trail.older.empty())continue;
                    lobby::Demonstrations::Cursor cur;
                    auto hit=mode?other.squareHint(cur,trail):other.predict(cur,lobby::snow,trail.current,true);
                    if(step.mask){++walkSamples;keys+=hit&&hit->mask==step.mask;}
                    else{
                        ++cameraSamples;
                        turns+=hit&&!hit->mask&&(step.dx*hit->dx+step.dy*hit->dy>0||step.wheel*hit->wheel>0);
                    }
                }
            }
            fprintf(stderr,"RC8: held-out %s keys %d/%d camera direction %d/%d\n",
                    mode?"hybrid":"single",keys,walkSamples,turns,cameraSamples);
        }
        lobby::School pool;
        pool.demos=demos;
        int tile=0;
        for(int k=1;k<4096;++k)if(lobby::Approach::ground[k]>lobby::Approach::ground[tile])tile=k;
        Mat floor(300,400,CV_8UC4,cv::Scalar((tile>>8)*16,((tile>>4)&15)*16,(tile&15)*16,255));
        int used=0;
        for(int i=0;i<8;i++){
            lobby::Walker lane;lane.zone=lobby::room;lane.school=&pool;
            for(auto& step:demos.clips[i]){
                if(step.zone!=lobby::room)continue;
                lane.views.observe(lobby::room,step.before);
                if(!lane.views.older.empty()&&step.mask==1){
                    lane.guide={};
                    auto cmd=lane.follow({lobby::room,200,{},0,45,0,lobby::entrance,160},step.before,floor);
                    if(lane.hallLesson&&lane.pupil.clip==i&&cmd.mask==1){++used;break;}
                }
            }
        }
        fprintf(stderr,"RC8: hall movement accepted on %d/8 teacher sequences with clear synthetic floor\n",used);
        if(used!=8)return 1831;
        for(int id:{1,2,3,4,5}){
            auto img=QImage(dir+"/diagnostics/window-"+QString::number(id)+"-0.png").convertToFormat(QImage::Format_ARGB32);
            if(img.isNull())return 1828;
            auto m=lobby::normalize(Mat(img.height(),img.width(),CV_8UC4,img.bits()));
            auto desc=lobby::describe(m);
            lobby::Walker w;w.zone=lobby::snow;
            auto at=w.local(m,desc);
            auto view=lobby::WinterView::see(m,m,at,lobby::winterSign(m),false);
            auto step=w.winter.steer(view,desc,1,0,at.cue==lobby::wrongPad||at.cue==lobby::avoid,{});
            fprintf(stderr,"RC8: sample %d sign %d gift side %d action %d\n",id,view.text,view.giftSide,step.mask);
            if(id==2){
                auto prev=lobby::WinterView::see(m,m,at,{},true);
                if(prev.gate)return 1832;
            }
            if(id==5&&(!view.text||step.mask!=2||!w.winter.locked()||!view.giftSide))return 1829;
            if((id==3||id==4)&&((step.mask&1)||view.giftSide))return 1830;
            if(id==5){
                struct Gift:Replay{int mask=0;void walk(int k,int)override{mask=k;}} screen;
                screen.frame=Mat(img.height(),img.width(),CV_8UC4,img.bits()).clone();
                Job job=two;job.opt.transit=job.opt.infinite=true;
                Session client(screen,job,[](int,const string&){},nullptr,{});
                client.route.active=true;client.route.zone=lobby::snow;
                client.route.entered=now();client.route.school=&pool;
                if(!client.travel(screen.frame)||screen.mask!=2||!client.route.winter.locked())return 1833;
            }
        }
    }
    if(auto dir=qEnvironmentVariable("WP_RC7_LOBBY");!dir.isEmpty()){
        for(int id:{1,4,5,6}){
            auto img=QImage(dir+"/diagnostics/window-"+QString::number(id)+"-0.png").convertToFormat(QImage::Format_ARGB32);
            if(img.isNull())return 1814;
            for(int width:{800,960,1280,1920}){
                Mat f;cv::resize(Mat(img.height(),img.width(),CV_8UC4,img.bits()),f,{width,width==800?600:width*9/16});
                auto m=lobby::normalize(f);auto desc=lobby::describe(m);
                lobby::Walker route;route.zone=lobby::snow;
                auto at=route.local(m,desc);
                auto obs=lobby::WinterView::see(m,m,at,lobby::winterSign(m),false);
                auto move=route.winter.steer(obs,desc,1,0,at.cue==lobby::wrongPad||at.cue==lobby::avoid,{1,175,"teacher"});
                if((move.mask&1)||!move.mask||route.winter.locked()||(id==4&&!obs.crate)||
                   (id==1&&!obs.returning)||(id==5&&move.mask!=2)||(id==6&&!obs.blue)){
                    fprintf(stderr,"RC7: negative %d width %d mask %d crate %d return %d cyan %d side %d\n",
                        id,width,move.mask,obs.crate,obs.returning,obs.blue,obs.side);
                    return 1815;
                }
                // The high-level controller must not override this protection.
                struct Guard:Replay{
                    int mask=0;
                    void walk(int k,int)override{mask=k;}
                } screen;
                screen.frame=f;
                Job guardJob=two;
                guardJob.opt.slot=id;
                guardJob.opt.transit=guardJob.opt.infinite=true;
                Session client(screen,guardJob,[](int,const string&){},nullptr,{});
                client.route.active=true;client.route.zone=lobby::snow;client.route.entered=now();
                if(!client.travel(f)||!screen.clicks.empty()||!screen.mask||(screen.mask&1)||
                   client.route.winter.locked())return 1819;
            }
        }
        fprintf(stderr,"RC7: 4 RC6 failures x 4 sizes, no forward into To Lobby, box, tree or Christmas Pass\n");
    }
    {
        lobby::Walker route;route.zone=lobby::snow;
        if(!route.advanceOnce(lobby::plaza,30,true))return 1701;
        route.zone=lobby::plaza;route.leaveZone(lobby::snow,33);
        route.zone=lobby::snow;
        if(route.advanceOnce(lobby::plaza,36,true)||!route.advanceOnce(lobby::plaza,189,true)||
           route.expired(213)||!route.expired(370))return 1702;
        route.zone=lobby::plaza;route.leaveZone(lobby::snow,371);route.zone=lobby::snow;
        if(route.advanceOnce(lobby::plaza,398,true))return 1703;
        route.zone=lobby::room;
        route.guide.lock={256,138,46,0};route.archSeen=now();
        Mat dim(300,400,CV_8UC4,cv::Scalar(68,68,68,255));
        if(route.follow({lobby::room,-1},"",dim).mask||
           route.follow({lobby::room,-1},"",dim).mask!=128||
           route.follow({lobby::room,-1},"",dim).mask!=12)return 1704;
        Session test(replay,two,[](int,const string&){},nullptr,{});
        vector<Card> opts={{114,5000},{137,1200},{160,1000},{182,-1}};
        if(test.pickCard(opts,5000,50)!=2||test.pickCard(opts,900,50)!=-1)return 1705;
        test.baseStats[114]={200,18,1};test.baseStats[137]={125,19,.8};test.baseStats[160]={40,16,1};
        if(test.pickCard(opts,5000,50)!=1)return 1706;
        test.slots[137].limit=test.slots[137].made=2;test.slots[114].next=99;
        if(test.pickCard(opts,5000,50)!=2)return 1707;
        fprintf(stderr,"RC6: bounded re-entry, lost arch, loadout and spending checks OK\n");
    }
    if(auto dir=qEnvironmentVariable("WP_RC6_LOBBY");!dir.isEmpty()){
        for(auto id:{"1-0","2-0","3-0","3-1","4-0","4-1","5-0"}){
            auto im=QImage(dir+"/diagnostics/window-"+id+".png").convertToFormat(QImage::Format_ARGB32);
            if(im.isNull())return 1708;
            for(int width:{800,960,1280,1920}){
                Mat f;cv::resize(Mat(im.height(),im.width(),CV_8UC4,im.bits()),f,{width,width==800?600:width*9/16});
                auto m=lobby::normalize(f);auto sign=lobby::winterSign(m);
                if(string(id)=="2-0"){
                    lobby::Walker route;route.zone=lobby::snow;route.lobbySince=1;
                    route.entranceProgress(sign.width,180);
                    if(std::abs(sign.x-250)>6||route.expired(182)||route.winter.steer(lobby::WinterView::see(m,m,route.local(m,lobby::describe(m)),sign,false),lobby::describe(m),181,0,false,{}).mask!=9)return 1709;
                }else if(sign.x>=0)return 1710;
                if(string(id)=="5-0"&&lobby::treeBypass(m)!=8)return 1711;
                if(string(id)=="2-0"&&lobby::treeBypass(m))return 1712;
            }
        }
        fprintf(stderr,"RC6: 7 winter cases at 4 sizes, sign, tree and false targets OK\n");
    }
    if(std::filesystem::exists(data/"placed1080.raw")){
        auto original=raw(data/"placed1080.raw");
        for(int dy:{0,24,32,40,52}){
            Mat f=original.clone();
            f.rowRange(0,320).setTo(cv::Scalar(68,73,71,255));
            original.rowRange(58,255).copyTo(f.rowRange(58+dy,255+dy));
            if(balance(f)!=1179||!board(f))return 1713;
        }
        fprintf(stderr,"RC6: 1920x1080 cash 1179, five HUD offsets OK\n");
    }
    {
        lobby::Walker nav;nav.zone=lobby::room;
        if(!nav.checkpointSeen(2)||nav.checkpointSeen(1)||nav.checkpointSeen(2))return 1601;
        nav.shopZone=nav.zone;nav.shopSide=8;nav.shopUntil=11;
        if(nav.shopEscape(10).mask!=8||nav.shopEscape(10).mask)return 1602;
        nav.shopZone=lobby::snow;nav.shopSide=2;
        if(nav.shopEscape(10).mask)return 1603;
        Mat m(300,400,CV_8UC4,cv::Scalar(40,40,40,255));
        string v(280,'B');
        lobby::Landmark gate{lobby::room,194,{},0,38,0,lobby::none,160};
        for(int i=0;i<5;i++)nav.follow(gate,v,m);
        int side=nav.follow(gate,v,m).mask;
        if(side!=8&&side!=2)return 1604;
        lobby::Demonstrations demos;
        lobby::Demonstrations::Cursor cur;
        demos.clips.push_back({{lobby::snow,1,180,0,0,0,v,v}});
        if(demos.relocate(cur,lobby::snow,v))return 1605;
        demos.clips.push_back(demos.clips[0]);
        if(!demos.relocate(cur,lobby::snow,v)||!cur.tentative||demos.relocate(cur,lobby::room,v)||
            demos.relocate(cur,lobby::snow,string(280,'T')))return 1606;
        fprintf(stderr,"RC5: checkpoint, shop sidestep, stalled arch, teacher realignment OK\n");
    }
    if(auto dir=qEnvironmentVariable("WP_RC5_LOBBY");!dir.isEmpty()){
        auto sample=[&](QString id){
            auto im=QImage(dir+"/diagnostics/window-"+id+".png").convertToFormat(QImage::Format_ARGB32);
            if(im.isNull())return Mat{};
            return Mat(im.height(),im.width(),CV_8UC4,im.bits()).clone();
        };
        auto card=sample("6-0"),error=sample("1-1"),plaza=sample("5-0");
        if(card.empty()||error.empty()||plaza.empty())return 1607;
        auto m=lobby::normalize(card);
        if(!Session::loadingCard(m)||Session::loadingCard(lobby::normalize(error))||
           Session::loadingCard(lobby::normalize(plaza))||Session::loadingCard(Mat::zeros(300,400,CV_8UC4)))return 1608;
        Replay r;Job job=two;job.opt.transit=job.opt.infinite=true;
        job.recover=[](Window){return std::optional<Window>{};};
        int requests=0;
        job.closeFault=[&](Window w){if(w!=job.window)return false;++requests;return true;};
        Session sim(r,job,[](int,const string&){},nullptr,{});
        sim.route.active=true;
        if(sim.stalledCard(m,1))return 1609;
        sim.route.starts=1;
        for(int i=1;i<=75;i++)if(sim.stalledCard(m,i))return 1610;
        if(!sim.stalledCard(m,76)||sim.stalledCard(m,100))return 1611;
        sim.cardSince=now()-80;sim.cardLast=now();r.frame=card;
        sim.waitingDisconnect=[](){return true;};
        if(!sim.travel(card)||requests||sim.closeSent)return 1816;
        sim.waitingDisconnect=[](){return false;};
        if(!sim.travel(card)||requests!=1)return 1612;
        fprintf(stderr,"RC7: stalled load yields to confirmed disconnect and retries on release\n");
        Session broken(r,job,[](int,const string&){},nullptr,{});
        r.frame=error;
        if(!broken.travel(error)||requests!=1)return 1613;
        broken.faultSince=now()-3;
        if(!broken.travel(error)||requests!=2)return 1614;
        fprintf(stderr,"RC5: loading card timed out only after START, confirmed disconnect, isolated restart OK\n");
    }
    {
        lobby::Walker route;route.zone=lobby::plaza;route.checkpoint=10;route.lobbySince=10;
        string view(280,'B');
        for(int k=1;k<=7;k++){
            route.issued({1,160},view);
            if(route.stalled(10+3*k)!=(k==7))return 1501;
        }
        if(!route.lockDoor({lobby::holiday,209,{},0,-1},view,191)||
           route.expired(192)||!route.expired(216)||route.legMoves)return 1502;
        for(int k=0;k<7;k++)route.lockDoor({lobby::holiday,209,{},0,-1},view,192+k);
        if(route.lockDoor({lobby::holiday,209,{},0,-1},view,201))return 1503;
        if(route.lockDoor({lobby::plaza,200},view,202))return 1504;
        if(Session::scaleKey(lobby::plaza,Mat(600,800,CV_8UC4))==
           Session::scaleKey(lobby::plaza,Mat(720,1280,CV_8UC4)))return 1505;
    }
    if(auto dir=qEnvironmentVariable("WP_RC4_LOBBY");!dir.isEmpty()){
        lobby::School pool;
        if(!pool.demos.load(std::filesystem::path(dir.toStdWString())/"teacher-endless-v1.txt"))return 1506;
        lobby::Walker six[6];
        if(pool.demos.clips.size()<6)return 1512;
        for(int i=0;i<6;++i){
            auto& lesson=pool.demos.clips[i];
            auto first=std::find_if(lesson.begin(),lesson.end(),[](auto& st){return st.zone==lobby::plaza;});
            if(first==lesson.end()||!pool.demos.predict(six[i].pupil,lobby::plaza,first->before,true))return 1513;
            for(int j=0;j<6;++j)if(six[j].pupil.actions!=(j<=i))return 1514;
        }
        fprintf(stderr,"RC4: 6 isolated teacher cursors on recorded views\n");
        int near=0,teachers=0;
        for(auto id:{"4-0","4-1","5-0","6-0"}){
            auto im=QImage(dir+"/diagnostics/window-"+id+".png").convertToFormat(QImage::Format_ARGB32);
            if(im.isNull())return 1507;
            auto m=lobby::normalize(Mat(im.height(),im.width(),CV_8UC4,im.bits()));
            lobby::Walker nav;nav.zone=lobby::plaza;nav.lobbySince=10;
            auto view=lobby::describe(m);auto at=nav.local(m,view);
            bool close=nav.lockDoor(at,view,191);near+=close;
            if(string(id)=="4-1"&&(!close||nav.expired(192)))return 1508;
            auto step=pool.demos.approachStep(nav.pupil,nav.zone,view,close);
            teachers+=step!=nullptr;
            if(step&&(step->mask!=1||step->dx||step->dy||step->wheel))return 1509;
            if(pool.demos.approachStep(nav.pupil,lobby::snow,view,true))return 1510;
        }
        fprintf(stderr,"RC4: close doors %d, teacher agreement %d/4, no premature restart at 181s\n",near,teachers);
        if(near<3||teachers<3)return 1511;
    }
    {
        lobby::Walker route;route.zone=lobby::snow;route.lobbySince=1;
        if(!route.advanceOnce(lobby::plaza,177,true)||route.expired(185)||
           route.advanceOnce(lobby::plaza,222,true)||!route.expired(358))return 1401;
        route.zone=lobby::room;
        if(!route.advanceOnce(lobby::snow,360,true)||route.expired(390))return 1402;
    }
    if(auto path=qEnvironmentVariable("WP_RC3_SCREEN");!path.isEmpty()){
        QImage screen=QImage(path).convertToFormat(QImage::Format_ARGB32);
        if(screen.width()<2440||screen.height()<1270)return 1403;
        for(int i=0;i<6;i++){
            auto client=screen.copy(8+i%3*816,i<3?31:670,800,600);
            Replay r;r.frame=Mat(600,800,CV_8UC4,client.bits()).clone();
            Job j=one;j.opt.transit=j.opt.infinite=true;
            j.closeFault=[](Window){return false;};
            j.recover=[](Window)->std::optional<Window>{return {};};
            bool permitted=false;
            j.confirmClose=[&](Window){return permitted;};
            Session sc(r,j,[](int,const string&){},nullptr,{});
            sc.shared=true;sc.route.active=true;sc.route.zone=lobby::plaza;
            if(vote(r.frame)||voting(r.frame))return 1404;
            if(i==3){
                if(Session::closeDialog(r.frame).x)return 1405;
                sc.voted=true;sc.voteTries=3;sc.tick();sc.tick();
                if(r.clicks.size()!=1||dist(r.clicks.front(),{213,65})>2||sc.voted||sc.voteTries)return 1406;
                continue;
            }
            if(dist(Session::closeDialog(r.frame),{110,169})>2)return 1407;
            sc.tick();if(!r.clicks.empty())return 1408;
            sc.closeSent=now()-.5;sc.tick();if(!r.clicks.empty())return 1409;
            permitted=true;sc.tick();sc.tick();
            if(r.clicks.size()!=1||dist(r.clicks.front(),{110,169})>2)return 1410;
            r.frame(Rect(150,540,260,50)).setTo(cv::Scalar::all(40));
            if(Session::closeDialog(r.frame).x)return 1411;
        }
        fprintf(stderr,"RC3: 5 pending close dialogs, blocked unrequested/mismatched closes, 1 Summon X, no false vote\\n");
    }
    {
        Replay r;Session sc(r,one,[](int,const string&){},nullptr,{});
        sc.lastWalk={2,lobby::snow,now()+8};
        sc.gradeRoute(true,lobby::snow);sc.gradeRoute(true,lobby::snow);
        sc.lastWalk={2,lobby::snow,now()-1};sc.gradeRoute(false,lobby::snow);
        if(sc.routeScores[2][lobby::snow].runs!=1||sc.routeScores[2][lobby::snow].passed!=1)return 1306;
    }
    if(auto dir=qEnvironmentVariable("WP_RC2_FIXTURES");!dir.isEmpty()){
        Replay r;Session sc(r,one,[](int,const string&){},nullptr,{});
        auto img=QImage(dir+"/upgrade.png").convertToFormat(QImage::Format_ARGB32);
        cv::resize(Mat(img.height(),img.width(),CV_8UC4,img.bits()),r.frame,{800,599});
        sc.job.opt.field=true;sc.shared=true;sc.playing=true;
        sc.units.push_back({{93,77},114});auto info=panel(r.frame);
        sc.upgrade(0,r.frame);
        if(r.clicks.size()!=1||r.clicks.front()!=info.dismiss||sc.upgrades||sc.knownPrice(sc.units[0])!=1800)return 1307;
        // A second client can afford this offer. Use the other real HUD as
        // a controlled input and keep the first client's panel state isolated.
        Replay rich;Session other(rich,two,[](int,const string&){},nullptr,{});
        auto game=QImage(dir+"/playing.png").convertToFormat(QImage::Format_ARGB32);
        cv::resize(Mat(game.height(),game.width(),CV_8UC4,game.bits()),rich.frame,{800,599});
        auto copy=Rect(0,170,210,312);
        r.frame(copy).copyTo(rich.frame(copy));
        other.job.opt.field=true;other.shared=other.playing=other.crowded=true;
        other.units.push_back({{93,77},114});other.upgrade(0,rich.frame);
        if(rich.clicks.size()!=1||rich.clicks.front()!=info.buy||!other.upgradeTicket||
           other.upgrades||sc.upgradeTicket||!sc.closing)return 1311;
        r.clicks.clear();r.frame=rich.frame;sc.crowded=true;sc.closeFailures=2;sc.buildNext=true;
        sc.units[0].next=0;sc.closeAfter=0;sc.started=now();
        sc.tick();
        fprintf(stderr,"RC9: delayed upgrade: %d attempts, ticket %d\n",int(r.clicks.size()),int(bool(sc.upgradeTicket)));
        if(r.clicks.size()!=1||r.clicks.front()!=info.buy||!sc.upgradeTicket||sc.upgrades)return 1914;
    }
    if(std::filesystem::exists(data/"start15.raw")){
        Replay r;r.frame.create(711,1264,CV_8UC4);
        std::ifstream in(data/"start15.raw",std::ios::binary);
        if(!in.read((char*)r.frame.data,1264*711*4))return 780;
        Job j=two;j.opt.transit=true;j.opt.infinite=true;j.opt.rejoin=true;
        Session s(r,j,[](int,const string&){},nullptr,{});
        s.route.active=true;s.route.entered=now();
        if(!s.travel(r.frame)||r.clicks.size()!=1||dist(r.clicks.front(),{142,139})>3)return 781;
        if(!s.travel(r.frame)||r.clicks.size()!=1)return 782;
        for(int slot=1;slot<=6;++slot){
            Replay sim;sim.frame=r.frame.clone();auto job=j;job.opt.slot=slot;
            Session trial(sim,job,[](int,const string&){},nullptr,{});
            trial.shared=true;trial.route.active=true;trial.route.zone=lobby::room;trial.route.entered=now();
            if(!trial.travel(sim.frame)||!trial.travel(sim.frame)||sim.clicks.size()!=1||
               dist(sim.clicks.front(),{142,139})>3)return 1515;
        }
        fprintf(stderr,"RC4: 6 independent START clicks with duplicate suppression\n");
        if(auto dir=qEnvironmentVariable("WP_RC6_LOBBY");!dir.isEmpty()){
            // Same two real approaches in three pairs of slots. Restore
            // only the masked HUD corners, not the signs or path.
            for(int i=1;i<=6;++i){
                struct WalkReplay:Replay{
                    int mask=0;
                    void walk(int k,int)override{mask=k;}
                } sim;
                auto id=i%2?"2-0":"5-0";
                auto img=QImage(dir+"/diagnostics/window-"+id+".png").convertToFormat(QImage::Format_ARGB32);
                if(img.isNull())return 1714;
                cv::resize(Mat(img.height(),img.width(),CV_8UC4,img.bits()),sim.frame,{800,600});
                Mat hud;cv::resize(r.frame,hud,sim.frame.size());
                for(auto rect:{Rect(0,0,217,168),Rect(566,0,234,125)})hud(rect).copyTo(sim.frame(rect));
                auto job=j;job.opt.slot=i;job.opt.rejoin=false;
                int closes=0;
                job.closeFault=[&](Window){++closes;return true;};
                job.recover=[](Window){return std::optional<Window>{};};
                Session trial(sim,job,[](int,const string&){},nullptr,{});
                trial.shared=trial.crowded=trial.route.active=true;
                trial.route.zone=lobby::snow;trial.route.entered=now()-24;
                trial.route.lobbySince=now()-(i%2?184:24);
                if(!trial.travel(sim.frame)||closes||sim.mask!=(i%2?9:8)){
                    fprintf(stderr,"RC6: slot %d, input %d, closes %d, HUD %d\n",i,sim.mask,closes,lobby::hud(lobby::normalize(sim.frame)));
                    return 1715;
                }
            }
            fprintf(stderr,"RC6: 6 simulated approach decisions with restored HUD corners OK\n");
        }
        std::ifstream snowIn(data/"nav18-window-2-1.raw",std::ios::binary);
        if(snowIn){
            struct PadReplay:Replay{
                vector<int> moves;
                void walk(int k,int ms)override{if(ms>320)throw Lost("duration");moves.push_back(k);}
            } pad;
            Mat yard(300,400,CV_8UC4);
            if(!snowIn.read((char*)yard.data,yard.total()*4))return 910;
            cv::resize(yard,pad.frame,{1264,711});
            // Diagnostics redact the upper HUD. Restore both HUD corners
            // from the same-size recorded client before simulating the queue.
            for(auto rect:{Rect(0,0,350,195),Rect(880,0,384,145)})
                r.frame(rect).copyTo(pad.frame(rect));
            auto original=pad.frame.clone();
            Rect buttons(470,504,320,78);
            r.frame(buttons).copyTo(pad.frame(buttons));
            auto outside=lobby::normalize(pad.frame),lift=lobby::normalize(r.frame);
            auto at=lobby::inspectLobby(outside,lobby::describe(outside),true);
            auto inLift=lobby::inspectLobby(lift,lobby::describe(lift),true);
            using Decision=lobby::QueueDecision;
            if(lobby::queueDecision(lift,outside,at,lobby::room,true)!=Decision::wait||
               lobby::queueDecision(outside,lift,inLift,lobby::room,true)!=Decision::wait)return 1174;
            if(lobby::queueDecision(outside,outside,at,lobby::room,true)!=Decision::leave||
               lobby::queueDecision(outside,outside,at,lobby::room,false)!=Decision::start)return 1175;
            if(lobby::queueDecision(lift,lift,inLift,lobby::snow,true)!=Decision::start)return 1176;
            lobby::Walker looping;looping.zone=lobby::snow;looping.lobbySince=1;
            looping.wrongSeries=3;looping.wrongAt=175;
            if(looping.stillWrong(outside,outside,180)||!looping.stillWrong(outside,outside,189)||
               looping.stillWrong(lift,lift,189)||looping.stillWrong(lift,outside,189)||
               looping.stillWrong(outside,outside,230))return 2311;
            looping.nearUntil=199;
            if(looping.stillWrong(outside,outside,189))return 2312;
            looping.exitStep=3;looping.wrongAt=now();
            auto side=looping.leavePad();
            if(!(side.mask&16)||side.ms>320||side.ms<20)return 2313;
            {
                auto selected=j;int requests=0;
                selected.recover=[](Window){return std::optional<Window>{};};
                selected.closeFault=[&](Window w){if(w!=selected.window)return false;++requests;return true;};
                Session block(pad,selected,[](int,const string&){},nullptr,{});
                block.route.active=true;block.route.zone=lobby::snow;
                block.route.lobbySince=now()-190;block.route.wrongAt=now();
                block.route.wrongSeries=2;
                if(block.tryLegRestart(outside,outside)||requests)return 2328;
                block.route.wrongSeries=3;
                auto wrongFrame=pad.frame;
                pad.frame=r.frame;
                if(block.tryLegRestart(outside,outside)||requests)return 2329;
                pad.frame=wrongFrame;
                if(!block.tryLegRestart(outside,outside)||requests!=1||
                   block.tryLegRestart(outside,outside)||requests!=1)return 2330;
                fprintf(stderr,"RC13: wrong queue reset once, cancelled on last-frame lift change, sidestep %d ms\n",side.ms);
            }
            Session q(pad,j,[](int,const string&){},nullptr,{});
            q.route.active=true;q.route.entered=now();q.route.zone=lobby::snow;
            if(!q.travel(pad.frame)||pad.clicks.size()!=1||dist(pad.clicks[0],{178,139})>3)return 911;
            pad.frame=original;
            for(int t=0;t<3;t++)if(!q.travel(pad.frame))return 912;
            if(pad.moves!=vector<int>{68,64,64}||pad.clicks.size()!=1)return 913;
        }
    }
    for(int i=0;i<5;i++){
        auto file=data/("tab470-"+std::to_string(i)+".raw");
        if(!std::filesystem::exists(file))continue;
        Replay r;r.frame.create(600,800,CV_8UC4);
        std::ifstream in(file,std::ios::binary);
        if(!in.read((char*)r.frame.data,800*600*4))return 520;
        Job j=two;j.opt.transit=true;j.opt.rejoin=true;j.opt.field=true;
        Session s(r,j,[](int,const string&){},nullptr,{});
        s.route.joining=true;
        if(!s.travel(r.frame)||r.clicks.size()!=1||dist(r.clicks.front(),{226,22})>1)return 521+i;
        s.route.clear();
        // An actual loading screen must be left alone, even after 10s.
        r.frame.setTo(cv::Scalar::all(0));s.route.joining=true;s.lostLobby=now()-11;
        if(!s.travel(r.frame)||r.clicks.size()!=1||s.nextLobbyDiagnostic<=now())return 530+i;
    }
    {
        lobby::Walker flow;
        Mat texture(75,100,CV_8UC4),expanded(75,100,CV_8UC4),pan(75,100,CV_8UC4);
        cv::RNG rng(314);rng.fill(texture,cv::RNG::UNIFORM,0,255);
        flow.stationary(texture);
        for(int y=0;y<75;y++)for(int x=0;x<100;x++){
            expanded.at<B>(y,x)=texture.at<B>(std::max(0,y-1),x<50?x+2:x-2);
            pan.at<B>(y,x)=texture.at<B>(y,std::max(0,x-2));
        }
        if(!flow.forwardFlow(expanded)||flow.forwardFlow(pan)||flow.forwardFlow(texture))return 731;
        lobby::School shared;
        lobby::Walker guide,follower;
        guide.school=follower.school=&shared;
        Mat flat(300,400,CV_8UC4,cv::Scalar::all(20));
        lobby::Landmark fog;fog.scene=lobby::plaza;
        string view(280,'C');
        guide.decide(fog,view,true,flat);
        lobby::Landmark found;found.scene=lobby::holiday;found.x=200;
        guide.decide(found,string(280,'E'),true,flat);
        if(!shared.passages.empty())return 820;
        lobby::Landmark winter;winter.scene=lobby::snow;winter.x=204;
        guide.decide(winter,string(280,'F'),true,flat);
        if(!shared.passages.empty())return 821;
        guide.decide(winter,string(280,'F'),true,flat);
        if(shared.passages.size()!=1||shared.passages[0].stage!=100+lobby::holiday||
           shared.passages[0].mask!=1)return 822;
        auto replay=follower.decide(found,string(280,'E'),true,flat);
        if(!follower.copied||replay.mask!=1||replay.ms!=shared.passages[0].ms)return 605;
        follower.clear();follower.decide(fog,view,false,flat);
        if(follower.copied)return 606;
        bool changed=false;
        for(int k=0;k<8;k++)changed|=bool(follower.decide(fog,view,false,flat).mask&14);
        if(!changed)return 607;
        lobby::Walker route;
        lobby::Landmark stair;stair.scene=lobby::snow;stair.x=201;stair.width=72;
        string same(280,'A');
        if(route.decide(stair,same,true).mask!=1||route.decide(stair,same,true).mask!=1||
           route.decide(stair,same,true).mask!=17)return 570;
        route.jumpDue=0;
        for(int i=0;i<3;i++)if(route.decide(stair,same,true).mask&16)return 571;
        route.clear();stair.x=92;
        for(int i=0;i<3;i++)if(route.decide(stair,string(280,char('A'+i)),true).mask!=64)return 572;
        if(route.decide(stair,same,true).mask!=6)return 573;
        route.clear();stair.x=174;
        if(route.decide(stair,same,true).mask!=2)return 574;
        stair.x=201;
        if(route.decide(stair,same,true).mask!=1)return 575;
        route.clear();stair.scene=lobby::hall;stair.x=196;
        for(int i=0;i<6;i++)if(route.decide(stair,string(280,char('A'+i)),false).mask!=1)return 576;
    }
    if(std::filesystem::exists(data/"steps473.png")){
        QImage im(QString::fromStdWString((data/"steps473.png").wstring()));
        im=im.convertToFormat(QImage::Format_ARGB32);
        if(im.width()<824||im.height()<631)return 577;
        Mat desktop(im.height(),im.width(),CV_8UC4,im.bits());
        Mat left=desktop(Rect(24,31,800,600)).clone(),right;cv::flip(left,right,1);
        auto m=lobby::normalize(left);
        if(lobby::stairSide(m)!=-1||lobby::stairSide(lobby::normalize(right))!=1)return 578;
        if(lobby::inspectLobby(m,lobby::describe(m),false).side)return 579;
        struct Obstacle:Replay{
            vector<int> steps;
            void walk(int keys,int ms)override{
                if(ms<20||ms>300)throw Lost("Bad step");
                steps.push_back(keys);
            }
        } obs;
        auto j=two;j.opt.transit=j.opt.rejoin=j.opt.privateServer=true;
        Session s(obs,j,[](int,const string&){},nullptr,{});
        obs.frame=left;
        if(!s.travel(left)||obs.steps!=vector<int>{19}||!obs.clicks.empty())return 580;
        for(int i=0;i<5;i++)s.travel(left);
        if(obs.steps.size()!=6||obs.steps[1]!=6||obs.steps[2]!=2||
            std::count_if(obs.steps.begin(),obs.steps.end(),[](int k){return k&16;})!=1)return 581;
        Session mismatch(obs,j,[](int,const string&){},nullptr,{});
        obs.frame=Mat(left.size(),left.type(),cv::Scalar::all(0));
        if(!mismatch.travel(left)||obs.steps.size()!=6)return 582;
        if(std::filesystem::exists(data/"walkdata466/185.raw")){
            Mat front(300,400,CV_8UC4);
            std::ifstream in(data/"walkdata466/185.raw",std::ios::binary);
            if(!in.read((char*)front.data,front.total()*4))return 583;
            cv::resize(front,obs.frame,{800,600});
            if(!s.travel(obs.frame)||obs.steps.size()!=7||obs.steps.back()!=1)return 584;
        }
    }
    if(std::filesystem::exists(data/"replay469/1.png")){
        P expected[]={{},{},{},{251,46},{212,56},{237,42},{220,65}};
        for(int i=1;i<=6;++i){
            QImage im(QString::fromStdWString((data/"replay469"/(std::to_string(i)+".png")).wstring()));
            if(im.isNull())return 412;
            im=im.convertToFormat(QImage::Format_ARGB32);
            Mat f(im.height(),im.width(),CV_8UC4,im.bits());
            if(dist(lobby::popup(f),expected[i])>2)return 413;
            if(i<=2){
                auto m=lobby::normalize(f);auto a=lobby::inspectLobby(m,lobby::describe(m),true);
                if(i==1?a.x>=0:std::abs(a.x-195)>9)return 414;
            }else{
                Replay r;r.frame=f;Job j=two;j.opt.transit=true;
                Session s(r,j,[](int,const string&){},nullptr,{});
                s.travel(f);s.travel(f);
                if(r.clicks.size()!=1||dist(r.clicks[0],expected[i])>2)return 415;
            }
        }
    }
    if(std::filesystem::exists(data/"rejoin467/24-2.raw")){
        auto grab467=[&](string name,int height=600){
            Mat source(300,400,CV_8UC4),out;
            std::ifstream in(data/"rejoin467"/(name+".raw"),std::ios::binary);
            if(!in.read((char*)source.data,source.total()*4))throw Lost("Missing rejoin frame");
            cv::resize(source,out,{800,height});return out;
        };
        for(int h:{600,599}){
            for(auto [name,page]:std::map<string,home::Page>{
                {"24-1",home::none},{"24-2",home::connection279},{"24-3",home::connection2},
                {"24-4",home::connection279},{"24-5",home::leave769},{"24-6",home::connection2},
                {"70-2",home::card},{"280-4",home::card},{"280-6",home::feed},{"305-1",home::play},
                {"280-3",home::play},{"290-1",home::pause},{"295-1",home::confirmLeave},{"500-4",home::loading}
            }){
                if(home::scan(grab467(name,h),true).page!=page)return 381;
            }
        }
        auto decoy=grab467("305-1");
        decoy(Rect(305,193,113,32)).setTo(cv::Scalar::all(252));
        if(home::scan(decoy).page==home::play)return 382;
        auto feed=grab467("70-2");
        feed(Rect(100,451,144,42)).setTo(cv::Scalar::all(252));
        if(home::scan(feed).page!=home::feed)return 383;
        for(auto id:{"loss270-1280","exit","fullring","winter","ring418","c96a"}){
            auto file=data/(string(id)+".raw");
            if(std::filesystem::exists(file)&&home::scan(raw(file),true).page!=home::none)return 384;
        }
        struct Return:Replay{
            int esc=0,scroll=0;Mat changed;
            void escapeMenu()override{++esc;}
            void view(int dx,int dy,int wheel)override{
                if(dx||dy||std::abs(wheel)!=2)throw Lost("Unexpected camera motion");
                ++scroll;
            }
            void wait(int n)override{if(n==85&&!changed.empty())frame=changed;}
        } sim;
        Job j=two;j.opt.transit=j.opt.rejoin=true;
        Session s(sim,j,[](int,const string&){},nullptr,{});
        auto step=[&](string name){sim.frame=grab467(name);return s.travel(sim.frame);};
        sim.changed=grab467("24-1");
        {
            Job ramJob=j;ramJob.opt.infinite=true;ramJob.opt.rejoin=false;
            int closes=0;
            ramJob.recover=[](Window){return std::optional<Window>{};};
            ramJob.closeFault=[&](Window w){if(w!=j.window)return false;++closes;return true;};
            Return probe;probe.frame=grab467("24-1");
            Session stuck(probe,ramJob,[](int,const string&){},nullptr,{});
            Session peer(probe,ramJob,[](int,const string&){},nullptr,{});
            auto m=lobby::normalize(probe.frame);
            stuck.route.lobbySince=now()-179;
            if(stuck.tryLegRestart(m,m)||closes||peer.route.lobbySince)return 1161;
            stuck.route.lobbySince=now()-181;
            if(stuck.tryLegRestart(m,Mat::zeros(m.size(),m.type()))||closes)return 1162;
            if(!stuck.tryLegRestart(m,m)||closes!=1||peer.closeSent)return 1163;
            if(stuck.tryLegRestart(m,m)||closes!=1)return 1164;
            if(peer.route.expired(now()))return 1165;
            stuck.newConnection();if(stuck.route.lobbySince)return 1166;
        }
        auto crossOnly=grab467("24-3");
        crossOnly(Rect(215,360,360,48)).setTo(cv::Scalar(61,59,57,255));
        if(home::scan(crossOnly).page!=home::closeError)return 399;
        if(!step("24-2")||!sim.clicks.empty())return 385;
        sim.changed.release();
        s.owned={{75,80}};s.playing=true;
        if(!step("24-2")||sim.clicks!=vector<P>{{123,116}}||!s.owned.empty()||s.playing)return 386;
        step("24-2");if(sim.clicks.size()!=1)return 387;
        s.ret.due=0;step("24-2");if(sim.clicks.back()!=P(16,12))return 388;
        step("280-6");if(sim.scroll!=1)return 389;
        step("280-4");if(sim.clicks.back()!=P(63,97))return 390;
        step("280-3");step("280-3");if(sim.clicks.size()!=4||sim.clicks.back()!=P(174,76))return 391;
        step("500-4");if(sim.clicks.size()!=4)return 392;
        s.ret.loadingSince=now()-91;step("500-4");if(sim.clicks.size()!=5||sim.clicks.back()!=P(16,12))return 393;
        step("24-5");if(sim.clicks.back()!=P(160,116))return 394;
        sim.clicks.clear();
        s.route.clear();s.ret={};s.route.active=true;s.route.entered=now()-160;
        s.job.opt.infinite=true;
        if(!step("24-1")||sim.esc||now()-s.route.entered>5||!sim.clicks.empty())return 1133;
        s.job.opt.infinite=false;s.job.opt.world=1;s.job.opt.level=1;
        s.route.clear();s.ret={};s.route.active=true;s.route.entered=now()-160;
        if(!step("24-1")||sim.esc!=1)return 395;
        s.job.opt=j.opt;
        step("290-1");step("295-1");
        if(sim.clicks!=vector<P>{{59,155},{116,108}})return 396;
        s.ret={};s.route.clear();sim.clicks.clear();
        s.job.opt.rejoin=false;
        if(step("24-2")||!sim.clicks.empty())return 397;
        s.job.opt.rejoin=true;
        if(std::filesystem::exists(data/"private471.png")&&std::filesystem::exists(data/"detail471.png")){
            auto readPage=[&](string name){
                QImage capture(QString::fromStdWString((data/name).wstring()));
                if(capture.isNull())throw Lost("Missing server screenshot");
                capture=capture.convertToFormat(QImage::Format_ARGB32);
                return Mat(capture.height(),capture.width(),CV_8UC4,capture.bits()).clone();
            };
            auto detail=readPage("detail471.png"),list=readPage("private471.png");
            auto view=home::vip::scanPage(detail,false,false),join=home::vip::scanPage(list,false,false);
            if(std::filesystem::exists(data/"lens474.png")&&std::filesystem::exists(data/"search474.png")){
                Mat start(600,800,CV_8UC4,cv::Scalar::all(255));
                readPage("lens474.png")(Rect(7,30,795,77)).copyTo(start(Rect(0,0,795,77)));
                auto grid=readPage("search474.png")(Rect(0,30,792,600)).clone();
                auto empty=grid.clone();
                empty(Rect(0,62,792,538)).setTo(cv::Scalar::all(255));
                auto first=home::search::locate(start),field=home::search::locate(empty),tile=home::search::locate(grid);
                if(first.page!=home::magnify||dist(first.point,{266,8})>2)return 574;
                if(field.page!=home::searchBar||dist(field.point,{131,8})>2)return 575;
                if(tile.page!=home::searchImage||dist(tile.point,{221,86})>2)return 576;
                auto other=grid.clone();
                other(Rect(550,355,124,22)).setTo(cv::Scalar::all(255));
                if(home::search::locate(other).page!=home::searchBar)return 577;
                auto moved=other.clone();
                grid(Rect(427,357,241,20)).copyTo(moved(Rect(88,357,241,20)));
                auto left=home::search::locate(moved);
                if(left.page!=home::searchImage||dist(left.point,{84,86})>2)return 578;
                auto blue=grid.clone();
                blue(Rect(433,267,219,40)).setTo(cv::Scalar(255,87,55,255));
                if(home::search::locate(blue).page!=home::searchWait)return 579;
                auto loaded=grid.clone();
                loaded(Rect(429,157,332,184)).setTo(cv::Scalar(73,45,24,255));
                if(!home::search::locate(loaded).same(tile))return 580;
                auto noLogo=start.clone();noLogo(Rect(90,10,120,40)).setTo(cv::Scalar::all(255));
                if(home::search::locate(noLogo).page!=home::none)return 581;
                struct SearchIO:Return{
                    int queries=0;
                    void searchLegacy()override{++queries;}
                };
                if(std::filesystem::exists(data/"popup477.png")){
                    auto popup=readPage("popup477.png")(Rect(7,30,792,599)).clone();
                    auto bar=home::search::locate(popup);
                    if(bar.page!=home::searchBar||dist(bar.point,{77,8})>3)return 620;
                    auto missing=popup.clone();
                    missing(Rect(644,8,83,42)).setTo(cv::Scalar::all(255));
                    if(home::search::header(missing).page!=home::none)return 621;
                    for(int i=1;i<=6;++i){
                        Job job=j;job.opt.slot=i;job.opt.privateServer=true;
                        SearchIO probe;
                        Session client(probe,job,[](int,const string&){},nullptr,{});
                        auto visit=[&](Mat m){probe.frame=m;return client.travel(m);};
                        if(!visit(start)||!visit(popup)||!visit(popup)||probe.queries!=1)return 622;
                        if(!visit(grid)||probe.clicks!=vector<P>{first.point,bar.point,tile.point})return 623;
                    }
                }
                for(int i=1;i<=6;++i){
                    Job priv=j;priv.opt.privateServer=true;priv.opt.slot=i;
                    SearchIO probe;
                    Session client(probe,priv,[](int,const string&){},nullptr,{});
                    auto visit=[&](Mat m){probe.frame=m;return client.travel(m);};
                    if(!visit(start)||!visit(start)||probe.clicks!=vector<P>{first.point})return 582;
                    if(!visit(empty)||!visit(other)||probe.queries!=1||probe.clicks!=vector<P>{first.point,field.point})return 583;
                    probe.onAim=[&](P){probe.frame=moved;};
                    if(!visit(grid)||probe.clicks.size()!=2)return 584;
                    probe.onAim={};
                    if(!visit(grid)||probe.clicks.size()!=3||probe.clicks.back()!=tile.point)return 585;
                    if(!visit(grab467("305-1"))||probe.scroll!=1||probe.clicks.size()!=3)return 586;
                    if(!visit(detail)||!visit(list)||probe.clicks!=vector<P>{first.point,field.point,tile.point,view.point,join.point})return 587;
                }
            }
            if(std::filesystem::exists(data/"edge475.png")){
                auto edge=readPage("edge475.png")(Rect(0,29,792,597)).clone();
                auto bottom=home::vip::locate(edge,false);
                if(bottom.page!=home::vipView||dist(bottom.point,{294,174})>2)return 601;
                if(dist(bottom.arrow,{305,174})>2)return 602;
                Options o;o.transit=true;
                configureEntry(o,true,true);
                if(!o.rejoin||!o.privateServer)return 603;
                configureEntry(o,true,false);
                if(o.rejoin||o.privateServer)return 604;
                configureEntry(o,false,true);
                if(o.rejoin||o.privateServer)return 605;
                for(int i=1;i<=6;++i){
                    Job priv=j;priv.opt.infinite=i==2;priv.opt.world=0;priv.opt.slot=i;
                    configureEntry(priv.opt,true,true);
                    Return probe;
                    Session client(probe,priv,[](int,const string&){},nullptr,{});
                    auto visit=[&](Mat m){probe.frame=m;return client.travel(m);};
                    if(!visit(edge)||!visit(edge)||probe.scroll!=1||!probe.clicks.empty())return 606;
                    client.ret.viewDue=0;
                    probe.onAim=[&](P){probe.frame=edge;};
                    if(!visit(detail)||!probe.clicks.empty())return 607;
                    probe.onAim={};
                    if(!visit(detail)||!visit(detail)||probe.clicks!=vector<P>{view.point})return 608;
                    client.ret.viewDue=0;
                    if(!visit(detail)||probe.clicks!=vector<P>{view.point,view.arrow})return 609;
                    if(i==6){
                        client.ret.viewDue=0;
                        if(!visit(detail)||probe.clicks!=vector<P>{view.point,view.arrow,view.point})return 611;
                        client.ret.viewDue=0;
                        if(!visit(detail)||!visit(detail)||probe.clicks.size()!=3||client.ret.viewDue<now()+13)return 612;
                        // A late list is still valid during the View backoff.
                        if(!visit(list)||!visit(list)||probe.clicks.size()!=4||probe.clicks.back()!=join.point)return 613;
                    }else if(!visit(list)||!visit(list)||probe.clicks!=vector<P>{view.point,view.arrow,join.point})return 610;
                }
            }
            if(view.page!=home::vipView||dist(view.point,{289,143})>2)return 550;
            if(join.page!=home::vipJoin||dist(join.point,{292,89})>2)return 551;
            auto store=detail.clone();store(Rect(49,465,70,21)).setTo(cv::Scalar::all(255));
            if(home::vip::scanPage(store,false,false).page!=home::vipScroll)return 552;
            auto hidden=list.clone();hidden(Rect(55,296,155,17)).setTo(cv::Scalar::all(255));
            auto noJoin=list.clone();noJoin(Rect(695,298,63,32)).setTo(cv::Scalar::all(255));
            auto disabled=list.clone();
            for(int y=299;y<330;y++)for(int x=696;x<757;x++){
                B& c=disabled.at<B>(y,x);if(c[0]>210)c=B(225,225,225,255);
            }
            auto other=list.clone();
            list(Rect(50,291,715,48)).copyTo(other(Rect(50,445,715,48)));
            other(Rect(50,291,715,48)).setTo(cv::Scalar::all(255));
            for(auto& bad:{hidden,noJoin,disabled,other})
                if(home::vip::scanPage(bad,false,false).page!=home::vipMissing)return 553;
            for(int i=1;i<=6;i++){
                Job priv=j;priv.opt.privateServer=true;priv.opt.infinite=i%2;priv.opt.world=i%2?0:1;priv.opt.slot=i;
                Return probe;
                Session client(probe,priv,[](int,const string&){},nullptr,{});
                auto visit=[&](Mat m){probe.frame=m;return client.travel(probe.frame);};
                if(!visit(grab467("305-1"))||probe.scroll!=1||!probe.clicks.empty())return 554;
                if(!visit(detail)||probe.clicks!=vector<P>{view.point})return 555;
                probe.changed=hidden;
                if(!visit(list)||probe.clicks.size()!=1)return 556;
                probe.changed.release();
                if(!visit(list)||!visit(list)||probe.clicks!=vector<P>{view.point,join.point})return 557;
                if(!visit(hidden)||probe.clicks.size()!=2)return 558;
            }
            Mat client(600,800,CV_8UC4,cv::Scalar::all(255));
            list(Rect(0,30,789,600)).copyTo(client(Rect(11,0,789,600)));
            if(home::vip::scanPage(client,false,false).page!=home::vipJoin)return 559;
        }
        QImage img(QString::fromStdWString((data/"disconnect466-1-2.png").wstring()));
        if(!img.isNull()){
            img=img.convertToFormat(QImage::Format_ARGB32);
            sim.frame=Mat(img.height(),img.width(),CV_8UC4,img.bits());
            {
                Job managed=j;int requests=0;
                managed.recover=[](Window){return std::optional<Window>{};};
                managed.closeFault=[&](Window w){if(w==j.window)++requests;return true;};
                Return probe;probe.frame=sim.frame;
                Session test(probe,managed,[](int,const string&){},nullptr,{});
                test.travel(sim.frame);if(requests)return 632;
                test.faultSince=now()-2;probe.frame=grab467("280-6");
                test.travel(sim.frame);if(requests||test.faultType)return 633;
                probe.frame=sim.frame;test.travel(sim.frame);test.faultSince=now()-2;
                test.travel(sim.frame);test.travel(sim.frame);
                if(requests!=1||!probe.clicks.empty())return 634;
                test.closeSent=now()-6;
                probe.frame=grab467("280-6");
                test.travel(probe.frame);
                if(requests!=2||!test.homeClose)return 1170;
                test.travel(probe.frame);if(requests!=2)return 1171;
            }
            for(int i=0;i<4;i++){s.route.retry=0;s.travel(sim.frame);}
            if(sim.clicks!=vector<P>{{197,116},{197,116},{197,116},{123,116}})return 398;
            s.route.clear();s.ret={};s.job.opt.privateServer=true;sim.clicks.clear();
            s.travel(sim.frame);
            if(sim.clicks!=vector<P>{{123,116}})return 560;
        }
    }

    if(std::filesystem::exists(data/"c96a.raw")){
        // RC10 started buying here after 4 s, at wave 2 or at low HP.
        // None of those conditions can manufacture an exit.
        struct Search:Replay {
            int turns=0;
            void view(int,int,int)override{++turns;}
        } entrances;
        auto onlyIn=raw(data/"c96a.raw");
        for(auto job:{one,two}){
            job.opt.level=1;
            for(int width:{800,1280,1920}){
                cv::resize(onlyIn,entrances.frame,{width,width==800?600:width*9/16});
                Session s(entrances,job,[](int,const string&){},nullptr,{});
                s.playing=s.shared=s.crowded=true;
                s.started=now()-7;s.history.hp=30;s.history.wave=3;s.job.opt.turn=true;
                auto late=s.viewOf(entrances.frame);
                if(late.exits()||late.usable(job.opt.infinite)||s.ready(late)||
                   !late.sites({},{},job.opt.infinite,true).empty())return 342;
                Mat valid;cv::resize(raw(data/"winter.raw"),valid,entrances.frame.size());
                auto playable=s.viewOf(valid);
                if(!s.ready(playable)||!playable.sameExitLane(playable))return 2205;
                auto before=entrances.turns;
                if(s.newPose(entrances.frame,late)||s.accepted==1||!entrances.clicks.empty()||
                   entrances.turns==before)return 347;
            }
        }
        auto bad=analyze(onlyIn,nullptr,true);
        if(!bad.entries()||bad.defenseForks.empty())return 341;
        auto good=analyze(raw(data/"winter.raw"),nullptr,true);
        if(!good.exits()||!good.sameExitLane(good)||good.sameExitLane(bad))return 343;
        auto switched=good;switched.gates.front().exit=false;
        if(!good.conflictsWith(switched)||good.sameExitLane(switched))return 344;
        auto moved=good;moved.road=Mat(good.road.size(),CV_8U,cv::Scalar(0));
        moved.road(Rect(0,0,320,4)).setTo(255);
        if(good.sameExitLane(moved))return 345;
        fprintf(stderr,"RC12: entry only, low HP and late wave blocked at 3 sizes x 2 modes; changed lane denied\n");
        if(!dispatch::test())return 348;
    }
    {
        Replay stuck;stuck.frame=Mat(180,320,CV_8UC4,cv::Scalar::all(0));
        Session s(stuck,two,[](int,const string&){},nullptr,{});
        s.shared=s.playing=s.voted=s.resultSeen=true;s.resultAt=now()-60;
        s.tick();
        if(s.recoveryChecks!=1||!stuck.clicks.empty()||s.voted)return 338;
        stuck.frame=raw(data/"exit.raw");s.tick();
        if(stuck.clicks.size()!=1||s.resultSeen||s.recoveryChecks)return 339;
    }
    if(std::filesystem::exists(data/"night460-2-4.raw")){
        Mat f;cv::resize(raw(data/"night460-2-4.raw"),f,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        auto p=panel(f);if(!p.open||!p.maximum||p.offer)return 307;
    }
    if(std::filesystem::exists(data/"zero4518.raw")){
        Replay dead;
        cv::resize(raw(data/"zero4518.raw"),dead.frame,{800,600},0,0,cv::INTER_NEAREST_EXACT);
        if(healthPercent(dead.frame)!=0)return 292;
        Session s(dead,one,[](int,const string&){},nullptr,{});
        s.playing=true;s.crowded=s.shared=true;s.tick();
        if(!s.zeroAt||s.resultSeen||!dead.clicks.empty())return 293;
        dead.frame=raw(data/"loss270-1280.raw");s.tick();
        if(!s.resultSeen||dead.clicks.size()!=1)return 294;
    }
    if(std::filesystem::exists(data/"six4514-7-0.raw")){
        auto compact=[&](string name){
            Mat out;cv::resize(raw(data/("six4514-"+name+".raw")),out,{800,600},0,0,cv::INTER_NEAREST_EXACT);
            return out;
        };
        auto offer=panel(compact("7-0"));
        if(!offer.open||!offer.offer||dist(offer.buy,{252,131})>2)return 263;
        if(offer.price!=1800)return 264;
        for(auto name:{"1-0","4-0"}){
            auto shot=compact(name);
            if(!board(shot)||healthPercent(shot)<96)return 265;
            if(!star(shot,name==string("1-0")?P(87,68):P(81,80)))return 266;
        }
    }
    for(auto name:{"lobby4513-1069.raw","lobby4513-1555.raw"}){
        if(!std::filesystem::exists(data/name))continue;
        Mat shot(756,1004,CV_8UC4);
        std::ifstream input(data/name,std::ios::binary);
        if(!input.read((char*)shot.data,shot.total()*4))return 261;
        for(int size:{1004,800}){
            Replay screen;
            cv::resize(shot,screen.frame,{size,size==800?600:756});
            Job campaign=one;campaign.opt.world=campaign.opt.level=1;
            Session client(screen,campaign,[](int,const string&){},nullptr,{});
            client.tick();
            if(client.playing||!screen.clicks.empty()||client.resultSeen)return 262;
        }
    }
    if(std::filesystem::exists(data/"side4512-2-5.raw")){
        Replay bg;
        auto compactFrame=[&](string id){
            Mat out;cv::resize(raw(data/("side4512-"+id+".raw")),out,{800,600},0,0,cv::INTER_NEAREST_EXACT);
            return out;
        };
        if(std::abs(healthPercent(compactFrame("1-8"))-40)>3||
           std::abs(healthPercent(compactFrame("2-5"))-20)>3)return 253;
        bg.frame=compactFrame("2-7");
        Job campaign=one;campaign.opt.loss=true;
        Session retryTest(bg,campaign,[](int,const string&){},nullptr,{});
        retryTest.shared=retryTest.crowded=true;
        retryTest.tick();retryTest.tick();
        if(bg.clicks.size()!=1||!retryTest.resultSeen||dist(bg.clicks.front(),{130,152})>2)return 249;
        retryTest.lastReplay=now()-.8;retryTest.tick();
        if(bg.clicks.size()!=2||retryTest.memory.losses!=1)return 250;
        campaign.opt.loss=false;
        Session disabled(bg,campaign,[](int,const string&){},nullptr,{});
        disabled.tick();
        if(!disabled.finished||bg.clicks.size()!=2)return 254;
        campaign.opt.loss=true;
        Replay stats;
        Session upgradeTest(stats,campaign,[](int,const string&){},nullptr,{});
        upgradeTest.shared=true;upgradeTest.units.push_back({{230,80},114});
        stats.frame=compactFrame("1-8");
        auto info=panel(stats.frame);
        Mat paid(599,800,CV_8UC4);
        std::ifstream input(data/"fight456-2.raw",std::ios::binary);
        if(input.read((char*)paid.data,paid.total()*4)){
            stats.action=[&](P pos){
                if(pos==info.buy){
                    Rect amount(306,133,188,30);paid(amount).copyTo(stats.frame(amount));
                }else if(pos==info.dismiss)stats.frame=paid.clone();
            };
            upgradeTest.upgrade(0,stats.frame);
            if(stats.clicks.empty()||stats.clicks.front()!=info.buy)return 251;
            if(upgradeTest.upgrades!=1||stats.clicks.size()!=2||stats.clicks.back()!=info.dismiss)return 252;
            stats.frame=compactFrame("1-8");stats.clicks.clear();
            Session delayed(stats,campaign,[](int,const string&){},nullptr,{});
            delayed.shared=delayed.crowded=delayed.playing=true;
            delayed.units.push_back({{230,80},114});
            delayed.upgrade(0,stats.frame);
            if(!delayed.upgradeTicket||stats.clicks.size()!=1||delayed.upgrades)return 1215;
            delayed.tick();
            if(delayed.upgradeTicket||delayed.upgrades!=1||stats.clicks.size()!=2||stats.clicks.back()!=info.dismiss)return 1216;
        }
        for(auto id:{"2-7","3-8"}){
            auto f=raw(data/(string("side4512-")+id+".raw"));
            auto end=outcome(f);
            if(end.state!=Outcome::loss||dist(end.yes,{136,152})>2)return 246;
            f(Rect(349,438,117,36)).setTo(cv::Scalar::all(0));
            if(outcome(f).yes.x)return 247;
        }
        for(auto id:{"1-8","2-5"}){
            auto f=raw(data/(string("side4512-")+id+".raw"));
            auto info=panel(f);
            if(!info.open||!info.offer||info.price!=500||dist(info.buy,{17,131})>2||
                dist(info.dismiss,{73,60})>2||!crossAt(f,info.dismiss))return 248;
        }
    }
    for(auto file:{"pick5.raw","menu452-1.raw","menu452-807.raw","menu452-1617.raw"}){
        if(!std::filesystem::exists(data/file))continue;
        Replay chooser;
        Session selection(chooser,one,[](int,const string&){},nullptr,{});
        auto original=raw(data/file);
        if(string(file)!="pick5.raw"){
            std::ifstream input(data/file,std::ios::binary);
            original=Mat(599,800,CV_8UC4);
            if(!input.read((char*)original.data,original.total()*4))return 211;
        }
        chooser.frame=original.clone();
        chooser.onAim=[&](P pos){
            chooser.frame=original.clone();
            if(pos.x==149){
                chooser.frame(original.cols==800?Rect(350,230,45,46):Rect(561,222,70,76)).setTo(cv::Scalar(10,240,10,255));
                // Level preview and chat animation outside the target.
                chooser.frame(viewport(original,.66,.36,.13,.24)).setTo(cv::Scalar::all(80));
                chooser.frame(Rect(5,70,120,40)).setTo(cv::Scalar::all(180));
            }
        };
        selection.tick();
        if(chooser.clicks.size()!=1||chooser.clicks.front().x!=149)return 208;
        selection.tick();
        if(chooser.clicks.size()!=1)return 209;
        selection.mapClick.reset();
        chooser.onAim=[&](P pos){if(pos.x==149)chooser.frame=Mat::zeros(original.size(),original.type());};
        selection.tick();
        if(chooser.clicks.size()!=1)return 210;
    }
    if(std::filesystem::exists(data/"preview4510-0.raw")){
        auto capture=[&](int index){
            Mat m(540,960,CV_8UC4);
            std::ifstream input(data/("preview4510-"+std::to_string(index)+".raw"),std::ios::binary);
            if(!input.read((char*)m.data,m.total()*4))return Mat{};
            return m;
        };
        auto clean=capture(0),first=capture(1),last=capture(4);
        if(!previewStill(clean,first,first,{92,91}))return 238;
        if(!previewStill(clean,last,last,{87,85}))return 239;
    }
    for(auto file:{"fight456-2.raw","fight456-807.raw","fight456-1611.raw"}){
        if(!std::filesystem::exists(data/file))continue;
        Replay ui;
        Mat field(599,800,CV_8UC4);
        std::ifstream input(data/file,std::ios::binary);
        if(!input.read((char*)field.data,field.total()*4))return 232;
        Job normal=one;normal.opt.level=1;
        Session story(ui,normal,[](int,const string&){},nullptr,{});
        story.shared=true;story.plan=analyze(field);story.accepted=1;
        auto options=story.plan.sites({},{},false);
        if(options.empty()||cards(field).size()!=1)return 233;
        Card card=cards(field).front();
        if(string(file)=="fight456-2.raw"){
            struct ReturnToField:Replay{
                int turns=0;
                void view(int dx,int dy,int wheel)override{
                    if(dx!=54||dy||wheel)throw Lost("Unexpected sector");
                    ++turns;
                }
            } back;
            back.frame=field.clone();auto queued=normal;queued.opt.turn=true;
            Session revisit(back,queued,[](int,const string&){},nullptr,{});
            revisit.shared=revisit.crowded=revisit.playing=true;
            revisit.plan=story.plan;revisit.accepted=1;revisit.openingVetoes=2;
            revisit.pending=card;revisit.finishSelection();
            if(back.turns||!revisit.pending)return 2332;
            revisit.tick();
            if(back.turns||revisit.pending)return 2333;
            revisit.tick();
            if(back.turns!=1||revisit.openingVetoes||!back.clicks.empty())return 2334;
            field::Map layout(field,story.plan,{});
            StrongOpenings saved;auto spot=StrongOpenings::encode(options.front(),layout.input(options.front()));
            spot.wave=43;saved.items.push_back(spot);
            vector<P> list={{1,1},options.front()};
            if(saved.prefer(layout,list)!=43||list.front()!=options.front())return 2335;
            fprintf(stderr,"RC13: two vetoes, deferred cancellation then single safe turn, opening tie-break OK\n");
        }
        Mat shifted=field.clone();
        field(Rect(0,0,770,599)).copyTo(shifted(Rect(30,0,770,599)));
        Mat dome=field.clone();
        dome(Rect(0,100,310,230)).setTo(cv::Scalar(10,110,10,255));
        if(!previewStill(field,dome,dome,{80,85})||previewStill(field,dome,shifted,{80,85})||
           previewStill(field,shifted,shifted,{80,85}))return 237;
        bool obscured=true;
        ui.onAim=[&](P q){
            ui.frame=field.clone();
            if(q.y==card.portraitY||obscured)ui.frame(Rect(255,529,63,27)).setTo(cv::Scalar::all(0));
        };
        story.buy(card,options);
        if(!ui.clicks.empty()||story.recovery.misses||story.slots[card.x].miss)return 234;
        obscured=false;
        ui.action=[&](P){ui.frame=Mat(field.size(),field.type(),cv::Scalar::all(100));ui.onAim={};};
        story.buy(card,options);
        if(ui.clicks.size()!=1||ui.clicks.front()!=P(card.x,card.portraitY))return 235;
        // An independent hit box from the captured portrait. The price below
        // y=536 must not be used. Simulate a preview only after a real hit.
        Replay sim;
        Session trial(sim,normal,[](int,const string&){},nullptr,{});
        field::School testField({},{});
        trial.fieldModel=&testField;trial.job.opt.field=true;trial.job.opt.learn=true;
        trial.plan=story.plan;trial.shared=true;trial.crowded=string(file)!="fight456-2.raw";
        bool selected=false;
        sim.onAim=[&](P pos){
            sim.frame=field.clone();
            if(selected&&pos.y<140&&pos.y>42){
                auto r=Rect(cvRound(pos.x*2.5)-6,cvRound(pos.y*599./180)-21,13,24);
                sim.frame(r).setTo(cv::Scalar(2,240,2,255));
            }
        };
        sim.action=[&](P pos){
            if(pos.y>=140){
                int y=cvRound(pos.y*599./180);
                selected=pos.x>=107&&pos.x<=121&&y>=498&&y<536;
            }else sim.frame=Mat(field.size(),field.type(),cv::Scalar::all(100));
        };
        trial.buy(card,options);
        if(!selected||sim.clicks.size()!=2||sim.clicks.back().y>=140||!trial.receipt)return 236;
        // Reuse a captured field with a simulated placement acknowledgement.
        // Leave the cash unchanged to exercise the star-only confirmation path.
        trial.playing=true;trial.accepted=1;trial.crowded=true;
        trial.geometry.lock(field,trial.plan,now());
        trial.lockedRoad=trial.plan.road.clone();trial.lastLock=now();
        sim.action=[&](P pos){selected=pos.y>=140;sim.frame=field.clone();};
        for(int count=1;count<=3;count++){
            if(!trial.receipt||!trial.attempt)return 311;
            sim.frame=field.clone();selected=false;
            auto q=trial.receipt->site;int x=cvRound(q.x*2.5),y=cvRound(q.y*599./180);
            sim.frame(Rect(x-17,y,34,2)).setTo(cv::Scalar::all(255));
            sim.frame(Rect(x-4,y+4,8,2)).setTo(cv::Scalar::all(255));
            trial.tick();
            if(trial.owned.size()!=size_t(count)||trial.receipt||trial.attempt)return 312;
            if(count<3){
                sim.frame=field.clone();trial.tick();
                if(!trial.receipt||sim.clicks.size()!=size_t(2*(count+1)))return 313;
            }
        }
    }
    if(std::filesystem::exists(data/"six4515-6-0.raw")&&std::filesystem::exists(data/"ring418.raw")){
        auto nearFrame=raw(data/"six4515-6-0.raw"),wide=raw(data/"ring418.raw");
        auto nearPlan=analyze(nearFrame,nullptr,true),widePlan=analyze(wide,nullptr,true);
        string source=CameraSchool::encode(nearFrame,nearPlan),destination=CameraSchool::encode(wide,widePlan);
        if(source.empty()||destination.empty()||!widePlan.exits()||CameraSchool::distance(source,destination)<3.5)return 287;
        QTemporaryDir tmp;if(!tmp.isValid())return 288;
        auto root=std::filesystem::path(tmp.path().toStdWString());
        ViewBook prior;prior.path=root/"window2-endless.views";
        prior.finish(widePlan.signature(),{{140,72}},true);
        CameraSchool common;common.importViews(two.opt,root);
        CameraSchool isolated;isolated.importViews(one.opt,root);
        if(!common.known.match(widePlan.signature())||isolated.known.match(widePlan.signature()))return 289;
        auto file=root/"camera-v1-endless.txt";common.load(file);
        for(int i=0;i<2;i++){
            Session longGame(replay,two,[](int,const string&){},nullptr,{});
            longGame.school=&common;longGame.cameraFrozen=true;
            longGame.steps.push_back({source,0,48,-4});longGame.finalViewKey=destination;
            longGame.owned={{140,72},{142,77},{175,60}};longGame.upgrades=3;
            longGame.history.start=now()-420;longGame.history.openingKey="endless-1200";
            longGame.history.executed=0;
            // Directly supply synthetic elapsed time independent of process uptime.
            if(longGame.history.start<=0){
                vector<CameraSchool::Sample> demo=longGame.steps;
                if(!common.train(demo,.85,destination,"endless-1200",0,.7))return 290;
            }else longGame.teach(false);
        }
        CameraSchool again;again.load(file);
        auto action=again.predict(source),build=again.predict(destination,"endless-1200");
        if(!action||action->dy!=48||action->wheel!=-4||!build||build->opening!=0||
           again.predict(destination,"endless-1000")||again.predict(destination))return 291;
    }
    if(std::filesystem::exists(data/"cam457-798.raw")){
        struct Camera:Replay{
            int moves=0,pitch=0;
            void view(int,int dy,int)override{moves++;pitch+=dy;}
        } cam;
        auto load=[&](int w,int h){
            cam.frame=Mat(h,w,CV_8UC4);
            std::ifstream input(data/("cam457-"+std::to_string(w)+".raw"),std::ios::binary);
            return bool(input.read((char*)cam.frame.data,cam.frame.total()*4));
        };
        Job normal=one;normal.opt.turn=true;normal.opt.level=1;
        Session story(cam,normal,[](int,const string&){},nullptr,{});
        if(!load(793,600))return 226;
        auto floorView=analyze(cam.frame);
        {
            CameraSchool sharedNet;auto start=cam.frame.clone();
            for(int i=0;i<2;i++){
                normal.opt.slot=i+1;
                Session teacher(cam,normal,[](int,const string&){},nullptr,{});
                teacher.school=&sharedNet;cam.frame=start;
                if(teacher.newPose(start,floorView)||teacher.steps.size()!=1||teacher.guided)return 280;
                if(!load(798,592)||!teacher.newPose(cam.frame,analyze(cam.frame)))return 281;
                teacher.record({114,300},{72,83});
                if(!teacher.cameraFrozen)return 282;
                teacher.observeEnd({Outcome::win,{}});
                teacher.observeEnd({Outcome::win,{}});
                if(sharedNet.samples.size()!=size_t(i+1))return 283;
            }
            normal.opt.slot=5;cam.frame=start;
            Session pupil(cam,normal,[](int,const string&){},nullptr,{});
            pupil.school=&sharedNet;
            if(pupil.newPose(start,floorView)||pupil.guided!=1||pupil.steps.size()!=1)return 284;
            if(pupil.newPose(start,floorView)||pupil.guided!=1)return 285;
            pupil.reset();
            if(pupil.guided||!pupil.steps.empty()||sharedNet.samples.size()!=2)return 286;
            cam.moves=cam.pitch=0;
        }
        story.tick();
        if(!story.playing||cam.pitch>=0||!cam.clicks.empty()||balance(cam.frame)!=1050)return 227;
        for(int i=0;i<24;i++){
            if(story.newPose(cam.frame,floorView)||cam.pitch < -54||cam.pitch>22)return 228;
        }
        int prior=cam.moves;
        if(!load(798,592))return 229;
        auto view=analyze(cam.frame);
        Geometry fixed;fixed.lock(cam.frame,view,now()-80);
        auto hidden=view;hidden.gates.clear();
        if(!fixed.sameLane(cam.frame,hidden))return 308;
        hidden.road.release();hidden.road=Mat::zeros(180,320,CV_8U);
        if(!fixed.sameLane(cam.frame,hidden))return 310;
        if(fixed.sameLane(Mat(cam.frame.size(),CV_8UC4,cv::Scalar::all(100)),hidden))return 309;
        if(view.exits()!=1||view.gates.front().center.x>115||!story.newPose(cam.frame,view)||cam.moves!=prior)return 230;
        for(auto q:view.sites({},{},false))if(view.road.at<uchar>(q)||view.blocked.at<uchar>(q))return 231;
    }
    for(auto file:{"night455-2.raw","night455-807.raw","night455-1611.raw"}){
        if(!std::filesystem::exists(data/file))continue;
        Replay ui;
        ui.frame=Mat(599,800,CV_8UC4);
        std::ifstream input(data/file,std::ios::binary);
        if(!input.read((char*)ui.frame.data,ui.frame.total()*4))return 212;
        Job normal=one;normal.opt.level=1;
        Session story(ui,normal,[](int,const string&){},nullptr,{});
        story.resultSeen=true;story.mapClick.attempts=4;
        story.tick();
        if(story.resultSeen||ui.clicks.size()!=1||ui.clicks[0].x!=232||std::abs(ui.clicks[0].y-72)>1)return 213;
        for(int n=2;n<=6;n++)if(menu(ui.frame,1,n).x)return 214;
        // A selected night alone must not trigger the dim, disabled Vote button.
        for(int y:{234,248})ui.frame(Rect(528,y,102,1)).setTo(cv::Scalar(0,100,0,255));
        if(menu(ui.frame,1,1).x)return 215;
        for(int y:{385,411})ui.frame(Rect(546,y,68,2)).setTo(cv::Scalar(0,240,0,255));
        ui.frame(Rect(560,396,38,7)).setTo(cv::Scalar(0,240,0,255));
        story.tick();
        if(ui.clicks.size()!=2||ui.clicks[1].x!=232||std::abs(ui.clicks[1].y-120)>1)return 216;
    }
    if(std::filesystem::exists(data/"pick10.8.raw")){
        auto choice=menu(raw(data/"pick10.8.raw"),1,6);
        if(choice.x!=232||choice.y<115)return 217;
    }
    {

        {
            {
                QTemporaryDir tmp;if(!tmp.isValid())return 1100;
                auto dir=std::filesystem::path(tmp.path().toStdWString());
                auto name=dir/"teacher-endless-v1.txt";
                auto demo=teacher(dir);
                lobby::Demonstrations bank;
                if(demo->sample(raw(data/"exit.raw"),0,0,0,0,1)||std::filesystem::exists(name))return 1101;
                if(std::filesystem::exists(data/"right15.raw")){
                    std::ifstream clip(data/"right15.raw",std::ios::binary);
                    auto show=[&](int k,int mask,int dx,double t){
                        Mat f(300,400,CV_8UC4);
                        if(!clip.seekg(k*480000).read((char*)f.data,480000))return -9;
                        return demo->sample(f,mask,dx,0,0,t);
                    };
                    if(show(38,0,0,2)||show(38,64,0,2.1)||show(39,1,0,2.28)||
                       show(39,1,0,2.5)||show(40,0,30,2.71)||show(40,1,0,2.93)||show(43,0,0,3.15))return 1102;
                    if(!demo->waiting()||demo->count()<4||std::filesystem::exists(name))return 1103;
                    auto ballot=raw(data/"exit.raw");
                    if(demo->sample(ballot,0,0,0,0,4)||demo->sample(ballot,0,0,0,0,4.2)!=1)return 1104;
                    if(!bank.load(name)||bank.clips.size()!=1||bank.clips.front()[0].mask!=64)return 1105;
                    const auto& route=bank.clips[0];
                    if(!std::any_of(route.begin(),route.end(),[](auto& s){return s.dx==30;}))return 1106;
                    lobby::Demonstrations::Cursor a,b;
                    if(bank.predict(a,lobby::snow,route[0].before))return 1107;
                    if(!bank.predict(a,lobby::room,route[0].before)||b.index!=-1||
                        !bank.predict(b,lobby::room,route[0].before))return 1108;
                    struct PupilIO:Replay{
                        int mask=0,ms=0;
                        void walk(int k,int duration)override{mask=k;ms=duration;}
                    } learner,peer;
                    Job task=two;task.opt.infinite=task.opt.transit=task.opt.learn=true;
                    lobby::School pool;pool.demos=bank;
                    Session first(learner,task,[](int,const string&){},nullptr,{});
                    Session second(peer,task,[](int,const string&){},nullptr,{});
                    first.route.school=second.route.school=&pool;
                    learner.frame.create(300,400,CV_8UC4);
                    if(!clip.seekg(38*480000).read((char*)learner.frame.data,480000))return 1112;
                    peer.frame=learner.frame.clone();
                    // An exact recorded match wants to turn right, but the
                    // visible doorway is on the left. Do not consume the step.
                    pool.demos.clips[0][0].mask=128;
                    if(!first.travel(learner.frame)||learner.mask!=64||first.route.pupil.index!=-1||
                       first.route.guide.lock.x<0||second.route.guide.lock.x>=0)return 1170;
                    if(first.route.canReplay({lobby::room,-1}))return 1171;
                    if(!second.travel(peer.frame)||peer.mask!=64||second.route.pupil.index!=-1)return 1172;
                    if(std::filesystem::exists(data/"walkdata466/139.raw")){
                        // The same recording mechanism must still steer both
                        // clients independently on the open plaza.
                        PupilIO left,right;
                        left.frame.create(300,400,CV_8UC4);
                        std::ifstream plazaClip(data/"walkdata466/139.raw",std::ios::binary);
                        if(!plazaClip.read((char*)left.frame.data,480000))return 1173;
                        right.frame=left.frame.clone();
                        auto plazaStep=route[0];
                        plazaStep.zone=lobby::plaza;
                        plazaStep.before=plazaStep.after=lobby::describe(left.frame);
                        lobby::School shared;shared.demos.clips={{plazaStep}};
                        Session l(left,task,[](int,const string&){},nullptr,{});
                        Session r(right,task,[](int,const string&){},nullptr,{});
                        l.route.school=r.route.school=&shared;
                        if(!l.travel(left.frame)||left.mask!=64||l.route.pupil.index!=0||
                           r.route.pupil.index!=-1||left.ms!=plazaStep.ms)return 1113;
                        if(!r.travel(right.frame)||right.mask!=64||r.route.pupil.index!=0)return 1114;
                    }
                    if(!clip.seekg(43*480000).read((char*)learner.frame.data,480000))return 1115;
                    if(!first.travel(learner.frame)||learner.clicks.size()!=1||!peer.clicks.empty())return 1116;
                    F8Button button;
                    if(!button.pressed(true)||button.pressed(true)||button.pressed(false)||!button.pressed(true))return 1120;
                    auto old=demo->count();demo->pause(6);
                    if(!demo->checkpoint()||!editLesson(dir,-1)||lessonSizes(dir)!=vector<int>{old,old})return 1121;
                    if(!editLesson(dir,0)||!editLesson(dir,0)||!lessonSizes(dir).empty())return 1122;
                    demo=teacher(dir);
                    if(show(38,0,0,7)||show(38,64,0,7.1)||show(39,1,0,7.3)||show(39,1,0,7.51))return 1123;
                    demo->pause(7.7);
                    if(!demo->checkpoint()||!demo->save()||demo->waiting()||lessonSizes(dir).size()!=1)return 1124;
                    if(std::filesystem::exists(dir/"teacher-draft-v1.txt"))return 1125;
                    auto copy=route;
                    for(int i=0;i<9;i++)if(!bank.append(name,copy))return 1109;
                    if(bank.clips.size()!=10)return 1110;
                    while(bank.clips.size()<lobby::Demonstrations::capacity)
                        if(!bank.append(name,copy))return 1820;
                    if(bank.append(name,copy)||!bank.load(name)||bank.clips.size()!=24)return 1821;
                    copy[0].mask=32;
                    if(bank.append(name,copy)||!bank.load(name)||bank.clips.size()!=24)return 1111;
                }
            }
            // The left clip and 4.8.2 diagnostics are excluded from model fitting.
            auto grab=[&](string name,int offset=0){
                std::ifstream in(data/(name+".raw"),std::ios::binary);
                Mat m(300,400,CV_8UC4);
                if(!in.seekg(480000*offset).read((char*)m.data,480000))return Mat{};
                return m;
            };
            for(int w=1;w<=2;++w)for(int k=0;k<(w==1?7:6);++k){
                Mat m=grab("nav490-window-"+std::to_string(w)+"-"+std::to_string(k));
                if(m.empty())continue;
                auto t=lobby::Approach{}.detect(m);
                if(((w==1&&k<=3)||(w==2&&(k<=1||k==5)))&&t.x>=0)return 960;
                if(w==2&&(k==2||k==4)&&(t.x<215||t.x>275))return 961;
                if(w==1&&k>=5){
                    lobby::Walker route;route.zone=lobby::room;
                    auto move=route.planStep({lobby::room,195},lobby::describe(m),m,true);
                    if(move.mask&1)return 962;
                }
            }
            if(std::filesystem::exists(data/"left15.raw")&&std::filesystem::exists(data/"right15.raw")){
                struct Demo:Replay{
                    vector<int> steps;
                    void walk(int k,int ms)override{
                        if(k<1||ms<20||ms>320)throw Lost("route command");
                        steps.push_back(k);
                    }
                } first,second;
                Job j=two;j.opt.transit=true;j.opt.infinite=true;
                Session one(first,j,[](int,const string&){},nullptr,{});
                Session other(second,j,[](int,const string&){},nullptr,{});
                one.route.active=other.route.active=true;
                for(int k=0;k<4;k++){
                    first.frame=grab("right15",38+k);
                    second.frame=grab("left15",108+k);
                    if(first.frame.empty()||second.frame.empty())return 963;
                    if(!one.travel(first.frame)||!other.travel(second.frame))return 964;
                    if(k==0&&(one.route.guide.lock.x<60||one.route.guide.lock.x>120||
                             other.route.guide.lock.x<78||other.route.guide.lock.x>140))return 965;
                    if(k==1&&(one.route.guide.lock.x>180||one.route.guide.lock.x<115))return 966;
                    if(k==2&&(std::abs(one.route.guide.lock.x-200)>25||std::abs(other.route.guide.lock.x-200)>30))return 967;
                }
                if(first.steps.empty()||second.steps.empty()||first.steps[0]!=64||second.steps[0]!=64)return 968;
                if(first.clicks.size()!=1||dist(first.clicks[0],{142,139})>4||!second.clicks.empty())return 969;
                if(!one.travel(first.frame)||first.clicks.size()!=1)return 970;
            }
        }
        for(int w=1;w<=2;++w)for(int k=0;k<7;++k){
            std::ifstream in(data/("nav482-window-"+std::to_string(w)+"-"+std::to_string(k)+".raw"),std::ios::binary);
            if(!in)continue;
            Mat m(300,400,CV_8UC4);
            if(!in.read((char*)m.data,480000))return 940;
            lobby::Walker route;route.zone=lobby::snow;route.observe(m,m);
            auto at=route.local(m,lobby::describe(m));
            if(w==2&&k==5){

                if(route.zone!=lobby::room||at.cue!=lobby::entrance||std::abs(at.x-80)>8)return 941;
                if(route.planStep(at,lobby::describe(m),m,true).mask!=64)return 942;
            }else if(lobby::landing(m).x>=0)return 943;
        }
        {
            lobby::School pool;
            lobby::Walker a,b;
            a.school=b.school=&pool;
            string v(280,'A');
            lobby::Landmark pad{lobby::room,200,{},0,55,0,lobby::entrance};
            Mat m(300,400,CV_8UC4,cv::Scalar::all(0));
            for(int i=0;i<2;i++)if(a.planStep(pad,v,m,true).mask!=1)return 944;
            if(!(a.planStep(pad,v,m,true).mask&4)||!a.finish.empty())return 945;
            if(b.detourPhase||b.branch||!pool.passages.empty())return 946;
            if(a.planStep(pad,v,m,true).mask!=2||a.planStep(pad,v,m,true).mask!=64)return 947;
            a.invalidate();
            if(a.detourPhase||a.escapePhase||a.outstanding.mask)return 948;
            a.newLeg();
            for(int i=0;i<5;i++){
                pad.x=i%2?300:100;
                auto action=a.planStep(pad,string(280,char('A'+i)),m,true);
                if(i==4&&!(action.mask&4))return 949;
            }
            pad.x=200;a.newLeg();
            a.planStep(pad,v,m,true);a.starts=1;a.arrive(false);
            if(!pool.passages.empty())return 950;
            a.planStep(pad,v,m,true);a.starts=1;a.arrive(true);
            if(pool.match(400+lobby::room,v)<0||pool.match(300+lobby::lift,v)>=0)return 951;
            auto suggested=b.planStep(pad,v,m,true);
            if(!suggested.reason||string(suggested.reason).find("маршрут")==string::npos)return 952;
            lobby::Walker regular;
            lobby::Landmark lift{lobby::lift,196};
            for(int i=0;i<3;i++)regular.planStep(lift,v,m,false);
            if(!regular.branch||!regular.detourPhase)return 953;
            regular.newLeg();
            if(regular.branch||regular.detourPhase||!regular.visits.empty())return 954;
        }
        auto original=raw(data/"fullring.raw");
        for(int w:{800,960,1024,1152,1264,1280,1366,1440,1600,1920,2560}){
            Replay screen;
            cv::resize(original,screen.frame,{w,cvRound(w*9./16)},0,0,cv::INTER_AREA);
            auto deck=cards(screen.frame);
            if(balance(screen.frame)!=2000||deck.size()!=5)return 930;
            if(w>=960&&deck[1].cost!=1200)return 931;
            Session live(screen,two,[](int,const string&){},nullptr,{});
            live.job.opt.turn=false;live.voted=true;live.lastVote=now()-2;
            live.tick();
            if(!live.playing)return 932;
        }
        for(int i=1;i<=2;++i)for(int k=0;k<(i==1?3:5);++k){
            std::ifstream input(data/("nav481-window-"+std::to_string(i)+"-"+std::to_string(k)+".raw"),std::ios::binary);
            if(!input)continue;
            Mat f(300,400,CV_8UC4);
            if(!input.read(reinterpret_cast<char*>(f.data),480000))return 933;
            lobby::Walker walker;
            lobby::Walker::Action move{};
            bool stuck=i==2&&k>=2;
            if(walker.escapeWall(f,f,move)!=stuck)return 934;
            if(stuck&&(!walker.escapeWall(f,f,move)||!(move.mask&4)||!(move.mask&10)))return 935;
        }
    }
    Session match(replay,two,[](int,const string&){},nullptr,{});
    replay.frame=raw(data/"exit.raw");match.tick();
    if(replay.clicks.size()!=1||replay.clicks.back().x>=160)return 7;
    match.lastVote=now()-5;match.tick();
    if(replay.clicks.size()!=1)return 40;
    replay.frame=raw(data/"fullring.raw");match.job.opt.turn=false;
    match.tick();
    if(!match.memory.nice||!match.playing)return 8;
    replay.frame=raw(data/"loss270-1280.raw");match.tick();match.tick();
    if(replay.clicks.size()!=2||replay.clicks.back()!=P(136,150)||match.memory.losses!=1)return 9;
    match.resultSeen=false;match.tick();
    if(match.memory.losses!=1||replay.clicks.size()!=2)return 41;
    replay.frame=Mat(180,320,CV_8UC4,cv::Scalar::all(0));match.tick();
    if(!match.resultSeen||match.playing==false||replay.clicks.size()!=2)return 42;
    replay.frame=raw(data/"exit.raw");match.tick();
    if(replay.clicks.size()!=3||replay.clicks.back().x<=160||match.resultSeen)return 30;
    match.lastVote=now()-2;replay.frame=raw(data/"fullring.raw");match.tick();
    if(!match.playing||match.memory.awaiting||match.memory.nice)return 46;
    replay.frame=raw(data/"placed720.raw");
    match.buy({206,1000},{{105,85}});
    if(!match.slots[206].full()||replay.clicks.size()!=3)return 31;
    {
        Mat wide=raw(data/"panel40.raw"),small;
        cv::resize(wide,small,{800,450},0,0,cv::INTER_AREA);
        for(int top:{75,91,113}){
            Mat window(600,800,CV_8UC4,cv::Scalar::all(0));
            small.copyTo(window(Rect(0,top,800,450)));
            auto info=panel(window);
            if(!info.open||!cross(panelArea(window,info)))return 240;
            if(std::abs(panelPoint(window,info,{253,127}).y-cvRound((top+317.5)*.3))>1)return 241;
            if(!info.offer&&!priceLayout(window,info))return 242;
            if(top==75){
                Replay tiled;
                Session tower(tiled,one,[](int,const string&){},nullptr,{});
                tower.shared=true;tower.units.push_back({{105,80},114});
                Mat field(599,800,CV_8UC4);
                std::ifstream input(data/"fight456-2.raw",std::ios::binary);
                if(input.read((char*)field.data,field.total()*4)){
                    tiled.frame=window.clone();
                    // A small-client cash HUD stays fixed when the panel changes.
                    auto hud=Rect(285,85,220,84);
                    field(hud).copyTo(tiled.frame(hud));
                    field.rowRange(470,599).copyTo(tiled.frame.rowRange(470,599));
                    if(!board(tiled.frame)||balance(tiled.frame)!=500||info.price!=1800)return 245;
                    tiled.action=[&](P pos){
                        if(pos==panelPoint(window,info,{308,53}))tiled.frame=field.clone();
                    };
                    tower.upgrade(0,tiled.frame);
                    if(tiled.clicks.empty()||tiled.clicks[0]!=panelPoint(window,info,{308,53}))return 244;
                }
            }
        }
    }
    replay.frame=raw(data/"panel40.raw");
    match.playing=true;match.units.push_back({{165,86},206});match.panelIndex=0;
    replay.action=[&](P pos){
        if(pos==P(253,127)){
            // Use a real lower balance on the following frame.
            auto paid=raw(data/"placed1440.raw");
            Rect amount=viewport(paid,.436,.167,.128,.066);
            paid(amount).copyTo(replay.frame(amount));
        }else if(pos==P(308,53))replay.frame=raw(data/"fullring.raw");
        else throw Lost("Лишний клик по панели");
    };
    if(panel(replay.frame).price!=1800)return 32;
    match.units[0].failedVisits=9;
    match.tick();
    if(replay.clicks.size()<4||replay.clicks[3]!=P(253,127))return 35;
    if(match.upgrades!=1||match.units[0].failedVisits)return 33;
    replay.frame=raw(data/"panel40.raw");match.panelIndex=0;match.units[0].next=0;replay.action={};
    match.tick();
    if(match.upgrades!=1||match.units[0].miss!=1||match.units[0].failedVisits!=1)return 34;
    replay.frame=raw(data/"placed720.raw");
    match.pending=Card{206,1000};
    match.settle();match.settle();match.settle();
    if(match.cancelTries!=1)return 36;
    match.lastCancel=now()-2;match.settle();
    if(match.cancelTries!=2)return 90;
    replay.frame=raw(data/"fullring.raw");match.settle();
    if(match.pending)return 37;
    if(std::filesystem::exists(data/"win401.raw")){
        match.reset();replay.clicks.clear();
        replay.frame=raw(data/"win401.raw");match.tick();match.tick();
        if(replay.clicks!=vector<P>{P(136,150)}||match.memory.wins!=1)return 43;
        replay.frame=raw(data/"6559.raw");match.tick();
        if(replay.clicks.size()!=2||match.resultSeen)return 44;
        match.lastVote=now()-2;replay.frame=raw(data/"fullring.raw");match.tick();
        if(!match.playing||match.memory.awaiting)return 45;
    }
    {
        Replay ui;
        vector<string> messages;
        Session test(ui,two,[&](int,const string& msg){messages.push_back(msg);},nullptr,{});
        test.playing=true;test.panelIndex=0;
        test.units.push_back({{165,86},206});
        auto original=raw(data/"panel40.raw"),poor=original.clone();
        auto lowCash=raw(data/"placed1440.raw");
        Rect amount=viewport(poor,.436,.167,.128,.066);
        lowCash(amount).copyTo(poor(amount));
        ui.frame=poor.clone();
        int closes=0;
        ui.onAim=[&](P pos){
            if(pos==P(308,53))ui.frame(Rect(304*8,49*8,9*8,9*8)).setTo(cv::Scalar::all(0));
            if(pos==P(231,93)&&closes<2)ui.frame=poor.clone();
        };
        ui.action=[&](P pos){
            if(pos!=P(308,53))throw Lost("Неожиданный клик при нехватке денег");
            if(++closes==2)ui.frame=raw(data/"fullring.raw");
        };
        test.tick();
        if(test.units[0].failedVisits||closes!=2||test.panelIndex!=-1||messages.empty()||messages[0].find("$1179")==string::npos||messages[0].find("$1800")==string::npos)return 70;
        ui.onAim={};ui.action={};ui.clicks.clear();messages.clear();
        test.panelIndex=0;test.units[0].next=0;
        ui.frame=poor.clone();ui.frame(amount).setTo(cv::Scalar::all(0));
        test.tick();
        if(test.panelIndex!=0||ui.clicks.size()!=2||messages[0].find("Баланс не распознан")==string::npos)return 71;
        ui.frame=original.clone();ui.clicks.clear();test.units[0].next=0;
        ui.onAim=[&](P pos){
            if(pos==P(253,127))ui.frame(amount).setTo(cv::Scalar::all(0));
        };
        ui.action=[&](P pos){
            if(pos==P(253,127))ui.frame=poor.clone();
            else if(pos==P(308,53))ui.frame=raw(data/"fullring.raw");
            else throw Lost("Неверная кнопка");
        };
        test.tick();
        if(test.upgrades!=1||ui.clicks.empty()||ui.clicks[0]!=P(253,127))return 72;
        test.units[0].price=1800;test.units[0].next=0;test.units[0].priceUntil=now()+6;
        if(test.upgradeTarget(1179)!=-1||test.upgradeTarget(2000)!=0)return 73;
        test.units[0].priceUntil=now()-1;
        if(test.upgradeTarget(1179)!=0)return 74;
        // Render a five-digit balance over a clean captured panel.
        ui.frame=original.clone();ui.clicks.clear();ui.onAim={};
        auto money=ui.frame(amount);money.setTo(cv::Scalar::all(0));
        auto renderCash=[&](string label){
        money.setTo(cv::Scalar::all(0));
        for(int i=0;i<int(label.size());i++){
            int left=money.cols/2-7+(2*i-int(label.size())+1)*21/2;
            if(label[i]==','){
                money(Rect(left+4,45,6,9)).setTo(cv::Scalar(40,200,0,255));continue;
            }
            for(auto& glyph:digits)if(glyph.c==label[i]){
                for(int bit=0;bit<252;bit++)
                    if((glyph.bits[bit/64]>>(bit%64))&1)
                        money.at<B>(34+bit/14,left+bit%14)=B(40,200,0,255);
                break;
            }
        }
        };
        renderCash("$3,317,015");if(balance(ui.frame)!=3317015)return 203;
        renderCash("$123,456,789");if(balance(ui.frame)!=123456789)return 204;
        renderCash("$3,31,7015");if(balance(ui.frame)!=-1)return 205;
        renderCash("$34,243");if(balance(ui.frame)!=34243)return 153;
        Mat obscured=ui.frame.clone();
        // One price glyph partly hidden. The framed amount should still be distinguishable from MAX.
        auto button=obscured(Rect(1952,968,144,96));
        button(Rect(66,43,20,13)).setTo(cv::Scalar::all(0));
        if(panel(obscured).offer||!priceLayout(obscured,panel(obscured)))return 177;
        Mat noPrice=obscured.clone();noPrice(Rect(1952,968,144,96)).setTo(cv::Scalar::all(0));
        if(priceLayout(noPrice,panel(noPrice)))return 178;
        test.panelIndex=0;test.units[0].next=0;
        test.tick();
        if(test.upgrades!=2||ui.clicks.empty()||ui.clicks.front()!=P(253,127))return 154;
        ui.clicks.clear();ui.frame=obscured.clone();test.panelIndex=0;
        ui.onAim=[&](P pos){
            if(pos==P(253,127))ui.frame(Rect(1952,968,144,96)).setTo(cv::Scalar::all(0));
            if(pos==P(231,93)&&ui.clicks.empty())ui.frame=obscured.clone();
        };test.units[0].next=0;
        test.tick();
        if(test.upgrades!=3||ui.clicks.empty()||ui.clicks.front()!=P(253,127))return 179;
        ui.onAim={};ui.clicks.clear();ui.frame=raw(data/"fullring.raw");test.panelIndex=-1;
        auto purchaseAction=ui.action;ui.action={};test.upgrade(0,ui.frame);
        if(test.awaitPanel!=0||ui.clicks.size()!=1)return 180;
        ui.frame=original.clone();ui.action=purchaseAction;test.tick();
        if(test.awaitPanel!=-1||test.upgrades!=4||ui.clicks.size()<2||ui.clicks[1]!=P(253,127))return 181;
    }
    {
        // The price border bleeds into the crop.
        Mat sample;
        sample=raw(data/"panel40.raw").clone();
        sample(Rect(1952,968,144,5)).setTo(cv::Scalar(0,255,0,255));
        if(panel(sample).price!=1800)return 151;
    }
    // Replay a complete purchase. Use a frame with a verified portal and a high-resolution hotbar.
    auto scene=scaled(raw(data/"517fecde.raw"),2560,1440).clone();
    auto hud=raw(data/"fullring.raw");
    for(auto r:{Rect(770,70,1020,232),Rect(770,1160,1020,260)})
        hud(r).copyTo(scene(r));
    struct Purchase:IO{
        Mat viewFrame,receipt;
        P hover,spot;
        bool selected=false,bought=false,valid=true;
        void activate(const Window&,bool)override{}
        Mat grab(const Window&,bool)override{
            Mat f=viewFrame.clone();
            if(hover==P(11,142))f(Rect(0,1040,190,166)).setTo(cv::Scalar::all(0));
            if(selected&&hover.y<140&&hover.y>42){
                if(lag>0){--lag;return f;}
                if(valid)f(viewport(f,.436,.167,.128,.066)).setTo(cv::Scalar::all(0));
                auto r=Rect((hover.x-2)*8,(hover.y-7)*8,40,64);
                f(r).setTo(valid?cv::Scalar(2,240,2,255):cv::Scalar(2,5,240,255));
            }
            if(bought){
                Rect roi=viewport(f,.436,.167,.128,.066);
                receipt(roi).copyTo(f(roi));
            }
            return f;
        }
        void aim(P p)override{hover=p;}
        void press(P p)override{
            if(p==P(11,142)){++toggles;return;}
            if(p==P(137,161)){if(++presses>ignore)selected=!selected;return;}
            if(!selected||!valid||hover!=p)throw Lost("Неожиданный клик на поле");
            spot=p;selected=false;bought=true;
        }
        void view(int,int,int)override{throw Lost("Неожиданный поворот");}
        void wait(int)override{}
        string backend()override{return "replay";}
        int presses=0,ignore=1,toggles=0,lag=2;
    } purchase;
    purchase.viewFrame=scene;purchase.receipt=raw(data/"placed1440.raw");
    two.opt.turn=false;
    Session combat(purchase,two,[](int,const string& msg){fprintf(stderr,"%s\n",msg.c_str());},nullptr,{});
    combat.playing=true;combat.tick();
    if(purchase.presses!=1||purchase.bought||combat.pending)return 91;
    combat.slots[137].next=0;
    combat.tick();
    if(purchase.presses!=2||!purchase.bought||combat.owned.size()!=1||combat.plan.blocked.at<uchar>(purchase.spot))return 38;
    // Delayed speed HUD keeps showing 1x. Revisit after a minute of failed builds.
    Rect speedArea(0,1040,190,166);
    hud(speedArea).copyTo(purchase.viewFrame(speedArea));
    purchase.bought=false;
    combat.tick();
    if(purchase.toggles!=1)return 86;
    combat.lastBuy=now()-65;combat.lastProbe=now();combat.slots[137].miss=5;
    combat.reject(purchase.spot,12);
    combat.tick();
    if(!purchase.bought||combat.owned.size()!=2||purchase.toggles!=1)return 87;
    purchase.bought=false;
    if(combat.adjustSpeed(scene)||purchase.toggles!=1)return 96;
    auto fast=scene.clone();
    purchase.receipt(speedArea).copyTo(fast(speedArea));
    if(speed(fast)!=2)return 99;
    auto whiteFast=fast.clone();
    for(int y=1040;y<1206;y++)for(int x=0;x<190;x++){
        auto& c=whiteFast.at<B>(y,x);
        if(c[2]>155&&c[1]>113&&c[0]<88&&c[2]>=c[1])c=B(255,255,255,255);
    }
    if(speed(whiteFast)!=2)return 100;
    // Exercise the per-window scheduler with 4:3 HUD captures, including
    // delayed rendering and clicks that have to yield to another client's YES.
    for(int i=0;i<6;i++){
        int height=i%2?599:600;
        Mat slow(height,800,CV_8UC4,cv::Scalar::all(0));
        std::ifstream input(data/"fight456-2.raw",std::ios::binary);
        if(!input.read((char*)slow.data,800*599*4))break;
        Mat quick=slow.clone();
        Mat tile;
        cv::resize((i<3?fast:whiteFast)(Rect(0,1024,192,192)),tile,{60,60},0,0,cv::INTER_AREA);
        // The captured 4:3 control is centred 123 px above the bottom.
        // Match that observed position, not the bottom margin of the 16:9 capture.
        tile.copyTo(quick(Rect(0,height-160,60,60)));
        if(speed(slow)!=1)return 319;
        if(speed(quick)!=2)return i<3?320:321;
        Replay ui;ui.frame=slow.clone();
        Job endless=two;endless.opt.slot=i+1;
        Session s(ui,endless,[](int,const string&){},nullptr,{});
        s.playing=s.crowded=s.shared=true;
        if(s.adjustSpeed(slow)||!ui.clicks.empty())return 322;
        s.owned={{83,78}};
        s.urgent=[](){return true;};
        if(s.adjustSpeed(slow)||!ui.clicks.empty())return 323;
        s.urgent=[](){return false;};
        s.tick();
        if(ui.clicks!=vector<P>{P(11,142)}||s.switched||s.speedTries!=1)return 324;
        if(s.adjustSpeed(slow)||ui.clicks.size()!=1)return 325;
        ui.frame=quick;
        if(s.adjustSpeed(quick)||!s.switched||ui.clicks.size()!=1)return 326;
        s.speedDue=now()-1;
        if(s.adjustSpeed(slow)||ui.clicks.size()!=1)return 327;
        s.reset();s.owned={{85,95}};
        if(s.adjustSpeed(quick)||!s.switched||ui.clicks.size()!=1)return 328;
        s.reset();s.owned={{85,95}};ui.frame=slow;
        ui.onAim=[&](P pos){if(pos==P(11,142))ui.frame=quick;};
        if(s.adjustSpeed(slow)||ui.clicks.size()!=1)return 329;
    }
    combat.speedDue=now()-1;
    Session delayed(purchase,two,[](int,const string&){},nullptr,{});
    delayed.owned.push_back(purchase.spot);delayed.speedTries=1;
    if(delayed.adjustSpeed(whiteFast)||!delayed.switched||purchase.toggles!=1)return 101;
    if(!combat.adjustSpeed(scene)||purchase.toggles!=2)return 97;
    if(combat.adjustSpeed(scene)||purchase.toggles!=2)return 98;
    combat.speedDue=now()-1;
    if(combat.adjustSpeed(fast)||purchase.toggles!=2||!combat.switched)return 152;
    // A successful purchase keeps unrelated rejected sites. Test expiry
    // of two new entries separately from penalties accumulated in combat.
    combat.clearSites();
    combat.reject({88,88},2);combat.reject({99,99},12);
    combat.refreshSites(now()+3);
    if(combat.failed.size()!=1||combat.failed.front()!=P(99,99))return 88;
    combat.reset();
    if(!combat.failed.empty()||!combat.rejected.empty()||combat.speedTries)return 89;
    purchase.bought=purchase.valid=false;
    combat.reset();combat.playing=true;combat.tick();
    if(purchase.bought||purchase.selected||!combat.owned.empty()||combat.failed.empty())return 39;
    purchase.selected=false;purchase.presses=0;purchase.ignore=10;
    combat.reset();combat.playing=true;combat.tick();
    if(purchase.presses!=1||!combat.failed.empty()||!combat.owned.empty())return 81;
    // A late preview from our own last selection must not get toggled off.
    purchase.selected=purchase.valid=true;purchase.bought=false;
    combat.slots[137].next=0;
    combat.tick();
    if(!purchase.bought||purchase.presses!=1||combat.owned.size()!=1)return 146;
    {
        // Delayed debit in window A, a new ballot in B. No repeated purchase or shared state.
        Session late(purchase,one,[](int,const string&){},nullptr,{});
        late.shared=late.playing=true;late.plan=analyze(scene);late.accepted=1;
        late.pending=Card{137,1200};late.receipt=PurchaseProof{*late.pending,{111,101},2000,false};
        late.receiptDeadline=now()-1;
        Replay other;other.frame=raw(data/"6559.raw");
        Session ballot(other,two,[](int,const string&){},nullptr,{});
        ballot.shared=true;ballot.resultSeen=true;ballot.tick();
        if(other.clicks.size()!=1||!late.receipt||!ballot.voted)return 171;
        int clicks=purchase.presses;late.tick();
        if(late.owned.size()!=1||late.receipt||purchase.presses!=clicks||!ballot.owned.empty())return 172;
        QTemporaryDir tmp;
        if(!tmp.isValid())return 173;
        auto dir=std::filesystem::path(tmp.path().toStdWString());
        if(!saveFailure(dir,1,12,"test",scene)||!std::filesystem::exists(dir/"window-1-0.png"))return 174;
        ViewBook book;book.path=dir/"views";book.finish(late.plan.signature(),late.owned,true);
        ViewBook copy;copy.path=book.path;copy.load();
        if(!copy.match(late.plan.signature()))return 175;
        copy.finish(late.plan.signature(),late.owned,false);
        if(copy.match(late.plan.signature()))return 176;
    }
    {
        Session retry(purchase,two,[](int,const string&){},nullptr,{});
        retry.failedBuild({114,13000},{66,68},18);
        if(choose({{114,13000},{160,10000}},34243,retry.slots,now())!=1)return 194;
        retry.failedBuild({160,10000},{76,68},18);
        if(!retry.recovery.widen(now())||retry.failed.size()!=2)return 195;
        retry.units.push_back({{81,56},137});retry.units.back().maximum=true;
        retry.discover(scene);
        if(retry.units.size()!=1||retry.upgradeTarget(34243)!=-1)return 196;
        retry.slots[137].update({3,3});retry.detachView();
        if(retry.lostUnits!=3||!retry.units.empty()||!retry.slots[137].full())return 198;
    }
    // A one-frame OCR dip must not confirm a debit. A delayed receipt prevents a duplicate.
    PurchaseProof proof{{137,1200},{111,101},2000,false};
    if(proof.observe(800,false,false)||proof.observe(2000,false,false)||
       proof.observe(800,false,false)||!proof.observe(800,false,false))return 124;
    combat.reset();combat.playing=true;combat.plan=analyze(scene);combat.accepted=1;
    combat.pending=Card{137,1200};combat.receipt=PurchaseProof{*combat.pending,{111,101},2000,false};
    combat.receiptDeadline=now()+5;
    purchase.bought=false;combat.tick();
    purchase.bought=true;combat.tick();combat.tick();
    if(combat.owned.size()!=1||combat.pending||combat.receipt||purchase.presses!=1)return 125;
    Mat blank(1440,2560,CV_8UC4,cv::Scalar::all(0)),thin=blank.clone();
    thin(Rect(801,660,7,20)).setTo(cv::Scalar(0,240,0,255));
    if(!preview(blank,thin,{100,85})||preview(thin,thin,{100,85}))return 82;
    thin(Rect(789,660,8,16)).setTo(cv::Scalar(0,0,255,255));
    if(preview(blank,thin,{100,85}))return 83;
    Mat floor(1440,2560,CV_8UC4,cv::Scalar(68,76,94,255));
    Mat translucent=floor.clone();
    Rect body(786,630,28,52);
    translucent(body).setTo(cv::Scalar(75,150,106,255));
    auto tint=inspectSite(floor,translucent,{100,85});
    if(tint!=Hint::tinted||!verified(tint,tint,{},{}))return 92;
    translucent(Rect(790,634,9,8)).setTo(cv::Scalar(2,2,245,255));
    if(!positive(inspectSite(floor,translucent,{100,85})))return 155;
    translucent(body).setTo(cv::Scalar(146,145,150,255));
    auto neutral=inspectSite(floor,translucent,{100,85});
    if(neutral!=Hint::model||verified(neutral,neutral,{},{})||
       !verified(neutral,neutral,{0,2},{0,2})||verified(neutral,neutral,{2,2},{2,2}))return 93;
    translucent(body).setTo(cv::Scalar(75,90,160,255));
    if(inspectSite(floor,translucent,{100,85})!=Hint::blocked||
       verified(tint,Hint::blocked,{1,2},{1,2}))return 94;
    if(inspectSite(floor,floor,{100,85})!=Hint::none)return 95;
    {
        Replay hover;
        Session retry(hover,two,[](int,const string&){},nullptr,{});
        retry.shared=retry.crowded=true;
        auto clean=raw(data/"loss270-1280.raw");
        hover.frame=clean.clone();
        hover.onAim=[&](P p){
            if(p.y>135)hover.frame(Rect(504,585,78,30)).setTo(cv::Scalar::all(0));
        };
        retry.tick();
        if(hover.clicks.size()!=1||hover.clicks.front()!=P(130,150))return 267;
        retry.reset();hover.clicks.clear();hover.frame=clean.clone();
        hover.onAim=[&](P p){
            if(p.y>135)hover.frame(Rect(450,565,380,70)).setTo(cv::Scalar::all(0));
        };
        retry.tick();
        if(!hover.clicks.empty()||retry.next<=now())return 268;
    }
    Replay ignored;ignored.frame=raw(data/"loss270-1280.raw");
    Session again(ignored,two,[](int,const string&){},nullptr,{});
    again.tick();again.lastReplay=now()-7;again.tick();
    if(ignored.clicks.size()!=2||again.memory.losses!=1)return 84;
    if(choose({{137,1200},{160,10000}},2200,{},now())!=0)return 85;
    return 0;
}
