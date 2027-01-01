// Winter square only. Geometry is measured on 400 x 300 images.
// Keep per-client state separate from School (read-only suggestions, verified edges).
struct WinterView {
    int x=-1,width=0,tree=-1,side=0,path=-1,stairSideKey=0;
    bool text=false,gate=false,returning=false,blue=false,crate=false,clear=false,stable=false;
    int giftSide=0,stairWidth=0,turnHint=0;
    bool atSteps()const{
        return stable&&gate&&!returning&&!blue&&!giftSide&&!stairSideKey&&
               stairWidth>=46&&std::abs(x-200)<=54;
    }
    // A ribbon and a tall cyan package in the foreground below a verified
    // sign. A flat queue pad alone must never pass this test.
    static bool wrapped(const Mat& m,int center=200){
        int rows=0,ribbon=0;
        for(int y=134;y<226;y+=2){
            int aqua=0;
            for(int x=std::max(0,center-64);x<std::min(400,center+80);x+=2){
                auto p=m.at<B>(y,x);
                aqua+=p[0]>130&&p[1]>114&&p[0]>p[2]+85&&p[1]>p[2]+73;
                ribbon+=p[2]>204&&p[1]>62&&p[1]<180&&p[0]<119&&p[2]>p[1]+70;
            }
            rows+=aqua>=12;
        }
        return rows>=14&&ribbon>=40;
    }
    // Estimate a clear landing strip on either side of the avatar. In a
    // reverse view, S sends us straight back onto the pad we just exited.
    static int openLane(const Mat& m){
        if(!outdoors(m))return 0;
        int dry[2]{},pad[2]{};
        for(int y=131;y<=205;y+=2)for(int side=0;side<2;++side){
            for(int d=35;d<=125;d+=2){
                auto c=m.at<B>(y,200+(side?d:-d));
                if(d<=82&&c[2]>175&&c[1]>151&&c[0]>116&&c[2]>c[0]+12&&
                   c[2]-c[1]<56&&c[1]-c[0]<61)++dry[side];
                if(c[0]>148&&c[1]>119&&c[0]>c[2]+53&&c[1]>c[2]+23)++pad[side];
            }
        }
        bool left=dry[0]>=530&&pad[0]<45,right=dry[1]>=530&&pad[1]<45;
        if(left&&right)return 1;
        if(left)return 2;
        if(right)return 8;
        return 0;
    }
    static int clearPair(const Mat& a,const Mat& b){
        if(delta(describe(a),describe(b))>=23)return 0;
        int lane=openLane(b);
        return lane&&lane==openLane(a)?lane:0;
    }
    static bool cyanFloor(const Mat& m,int x){
        int total=0,row=0;
        for(int y=105;y<220;y+=2){
            int n=0,run=0;
            for(int j=std::max(40,x-26);j<=std::min(359,x+26);j+=2){
                auto p=m.at<B>(y,j);
                run=(p[0]>138&&p[1]>110&&p[0]>p[2]+58&&p[1]>p[2]+24)?run+1:0;
                n=std::max(n,run);
            }
            total+=n;row=std::max(row,n);
        }
        return total>36&&row>=9;
    }
    // A side view foreshortens one post. Find the blue caption over a
    // dark arch next to a tall gold post, even far outside the centre.
    static int sidePortal(const Mat& m){
        auto gold=[](B p){return p[2]>171&&p[1]>104&&p[0]<97&&p[2]>p[1]+12;};
        auto blue=[](B p){return p[0]>106&&p[1]>48&&p[2]<80&&p[0]>p[2]+70;};
        for(int y=30;y<=149;y+=2)for(int x=38;x<362;x+=2){
            if(!blue(m.at<B>(y,x)))continue;
            int letters=0;
            for(int j=y-4;j<=y+4;j++)for(int i=x-9;i<=x+9;i++)
                letters+=blue(m.at<B>(j,i));
            if(letters<9)continue;
            for(int dx:{0,-6,6}){
                int mid=x+dx,black=0;
                for(int j=13;j<=34;j++)for(int i=-5;i<=5;i++)
                    black+=peak(m.at<B>(y+j,mid+i))<65;
                if(black<119)continue;
                for(int side:{-1,1})for(int d=12;d<=38;d+=2){
                    int col=mid+d*side;
                    if(col<20||col>379)continue;
                    int tall=0;
                    for(int j=-16;j<=22;j++){
                        int n=0;
                        for(int i=-3;i<=3;i++)n+=gold(m.at<B>(y+j,col+i));
                        tall+=n>=5;
                    }
                    if(tall>=26)return mid;
                }
            }
        }
        return -1;
    }
    int reverse=0;
    static bool goldPortal(const Mat& m){
        if(returnGate(m))return true;
        int gold=0,dark=0,blue=0;
        for(int y=22;y<174;y+=2)for(int x=109;x<=291;x+=2){
            auto p=m.at<B>(y,x);
            gold+=p[2]>164&&p[1]>96&&p[0]<61&&p[2]>p[1]+16;
            dark+=y>72&&peak(p)<56;
            blue+=y<105&&p[0]>146&&p[1]>70&&p[2]<72;
        }
        return gold>410&&dark>410&&blue>10;
    }
    // The distant lodge may have the lower stair treads hidden by player
    // names. Pair the arch with several upstairs windows and the plank trail.
    // The queue huts have one round window and a cyan floor under the arch.
    static int lodge(const Mat& m,int path,int tree,int& width){
        if(tree<0||path<0||std::abs(path-200)>95)return -1;
        auto stripe=[](B p){return p[2]>125&&p[2]>p[1]+54&&p[2]>p[0]+49;};
        int best=-1,quality=0;
        for(int x=std::max(64,path-45);x<=std::min(335,path+45);x+=2){
            if(std::abs(x-tree)<46)continue;
            for(int y=54;y<=155;y+=2){
                if(peak(m.at<B>(y,x))>=85)continue;
                for(int d=8;d<=23;d++){
                    if(y<d*2+10||(!stripe(m.at<B>(y,x-d))&&!stripe(m.at<B>(y,x+d))))continue;
                    int red[2]{},white[2]{},dark=0;
                    for(int j=-d;j<=d;j++){
                        for(int k=0;k<2;k++){
                            auto p=m.at<B>(y+j,x+(k?d:-d));
                            red[k]+=stripe(p);white[k]+=low(p)>135;
                        }
                        auto c=m.at<B>(y+j,x+j/3);
                        dark+=peak(c)<93;
                    }
                    if(std::min(red[0],red[1])<d/3||std::min(white[0],white[1])<d/3||dark<1.6*d)continue;
                    int panes[3]{},wall=0;
                    for(int j=std::max(8,y-6*d);j<y-2*d;j++)for(int i=-5*d;i<=5*d;i++){
                        if(x+i<12||x+i>387)continue;
                        B c=m.at<B>(j,x+i);
                        if(c[2]>166&&c[0]>126&&c[2]>c[1]+13&&c[0]>c[1]+5)
                            panes[i<-d?0:i>d?2:1]++;
                        wall+=c[2]>56&&c[2]<146&&c[2]>c[1]+10&&c[2]>=c[0];
                    }
                    if(panes[1]<d||std::max(panes[0],panes[2])<d||wall<2*d*d||
                       cyanFloor(m,x))continue;
                    int score=dark+red[0]+red[1]+white[0]+white[1];
                    if(score>quality){quality=score;best=x;width=d*2;}
                }
            }
        }
        return best;
    }
    static WinterView see(const Mat& a,const Mat& b,const Landmark& at,Sign sign,bool tracked){
        WinterView v;
        v.stable=delta(describe(a),describe(b))<23;
        if(!v.stable)return v;
        if(outdoors(b)&&outdoors(a)){
            int point=sidePortal(b);
            if(point>=0){
                int prev=sidePortal(a);
                if(prev>=0&&std::abs(point-prev)<=14){
                    v.returning=true;v.reverse=point<200?128:64;
                    return v;
                }
            }
        }
        v.returning=goldPortal(b)&&goldPortal(a);
        if(v.returning)return v;
        int green=0,sum=0,box[2]{},snowfall[2]{};
        for(int y=32;y<210;y+=2)for(int x=50;x<350;x+=2){
            B p=b.at<B>(y,x);
            if(y<154&&p[1]>70&&p[1]>p[0]+28&&p[1]>p[2]+34){++green;sum+=x;}
            if(y>=122&&std::abs(x-200)>30&&std::abs(x-200)<98){
                box[x>200]+=p[2]>=44&&p[2]<121&&p[2]>p[1]+12&&p[1]>p[0]+4;
                snowfall[x>200]+=p[2]>194&&p[1]>165&&p[0]>133;
            }
        }
        if(green>370)v.tree=sum/green;
        v.side=treeBypass(b);
        if(v.side!=treeBypass(a))v.side=0;
        v.path=plankPath(b);
        v.clear=outdoors(a)&&outdoors(b);
        v.blue=cyanFloor(b,200)&&cyanFloor(a,200);
        // Two separate striped queues can leave the exact centre dry.
        // Confirm both rows on snow before discarding a stale stair target.
        // A tree or stair side cue must keep its safe sidestep (RC7).
        if(v.clear&&sign.x<0&&!v.blue&&!v.side&&!at.side){
            auto row=queueDoors(b);
            if(row.count>=2&&std::abs(row.x-200)<=85){
                auto prev=queueDoors(a);
                if(prev.count>=2&&std::abs(prev.x-row.x)<=14&&std::abs(prev.y-row.y)<=14){
                    v.blue=true;
                    return v;
                }
            }
        }
        if(sign.x>=0&&v.tree>=0&&v.blue&&wrapped(a)&&wrapped(b))
            v.giftSide=v.tree>200?2:8;
        if(sign.x>=0&&(v.giftSide||!cyanFloor(b,sign.x))){
            v.text=true;v.x=sign.x;v.width=sign.width;
        }
        // Confirm stairs independently of the sign. At the top of the stairs
        // there may be too little snow for outdoors(). Reuse that view only
        // while following this entrance, never to acquire a queue from scratch.
        int width=0,x=staircase(b,&width);
        if(x>=0&&x>62&&x<338){
            bool pad=cyanFloor(b,x);
            int oldWidth=0,oldX=staircase(a,&oldWidth);
            if(oldX>=0&&std::abs(x-oldX)<=13&&std::abs(width-oldWidth)<=14){
                bool paired=(v.text&&std::abs(v.x-x)<=21);
                bool onRoute=at.scene==snow&&at.cue==entrance&&std::abs(x-at.x)<24;
                // A remembered door cannot turn a gap by the tree or a
                // rejected queue into a fresh stair observation.
                bool continuation=tracked&&!v.side&&at.cue!=wrongPad&&at.cue!=avoid;
                bool facing=v.clear&&!v.blue&&!at.side&&at.cue!=wrongPad&&at.cue!=avoid;
                bool safe=facing&&!pad&&!cyanFloor(a,oldX);
                // The sign leaves the top of the image as we reach the
                // steps. A broad, centred stairway can stand on its own.
                bool close=safe&&width>=46&&oldWidth>=42&&std::abs(x-200)<=54;
                if(!pad&&(paired||(v.x<0&&(close||continuation||(v.clear&&onRoute))))){
                    v.gate=true;
                    if(!cyanFloor(a,oldX)&&(v.clear||(hud(a)&&hud(b))))
                        v.stairWidth=std::min(width,oldWidth);
                    if(!v.text){v.x=x;v.width=width;}
                    if(v.atSteps()){v.x=x;v.width=width;}
                }else if(facing&&v.x<0&&std::abs(x-200)>74&&width>=26&&oldWidth>=26&&
                         (safe||(wrapped(a,oldX)&&wrapped(b,x)))){
                    // Outside the line of sight this is a turn cue only.
                    v.turnHint=x<200?64:128;
                }
            }
        }
        if(!v.text&&!v.gate&&v.clear&&!v.blue&&at.cue!=wrongPad&&at.cue!=avoid&&v.path>=0&&v.tree>=0){
            int w=0,priorWidth=0;
            int door=lodge(b,v.path,v.tree,w);
            if(door>=0){
                int previous=lodge(a,plankPath(a),v.tree,priorWidth);
                if(previous>=0&&std::abs(door-previous)<=10&&std::abs(w-priorWidth)<=8){
                    v.gate=true;v.x=door;v.width=w;
                }
            }
        }
        if(!v.text&&!v.gate&&v.clear&&std::max(box[0],box[1])>580&&
           std::max(snowfall[0],snowfall[1])>550){
            v.crate=true;
            v.side=snowfall[0]>snowfall[1]?2:8;
        }
        if(at.side)v.stairSideKey=at.side<0?8:2;
        return v;
    }
};

// Timed per trip, independent of teacher changes, steering resets and other clients.
// A stationary distant sign earns one grace period. A verified staircase is
// handled by local unblocking, even if the global lobby budget is exhausted.
struct StairWatch {
    int signHigh=0,gateHigh=0,alignment=201;
    double until=0,physicalUntil=0,reportDue=0;
    bool protectedAt(double t)const{return t<until||t<physicalUntil;}
    void observe(const WinterView& v,double t){
        if(!v.stable)return;
        if(v.returning||v.blue||v.giftSide||v.crate){
            until=physicalUntil=0;return;
        }
        if(v.x<0||(!v.text&&!v.stairWidth))return;
        if(v.atSteps())physicalUntil=t+14;
        int distance=std::abs(v.x-200);
        bool gain=false;
        if(v.text&&v.width>=21&&v.width>=signHigh+4){signHigh=v.width;gain=true;}
        if(v.stairWidth>=24&&v.stairWidth>=gateHigh+4){gateHigh=v.stairWidth;gain=true;}
        if((v.stairWidth>=24||(v.text&&v.width>=21))&&distance+10<=alignment){
            alignment=distance;gain=true;
        }
        if(gain)until=t+26;
    }
};

struct WinterRoute {
    enum Phase { survey, skirt, lineUp, climb, reacquire, recover };
    struct Step {
        int mask=0,ms=0;
        const char* reason=nullptr;
        int dx=0,dy=0,wheel=0,clip=-1;
        bool sequence=false;
    };
    Phase phase=survey;
    int x=-1,width=0,high=0,alignment=201,missing=0,flat=0,hits=0,turn=128,skirtSide=0;
    int clears=0,scans=0,attempt=0,escapes=0,teacherSteps=0;
    int bestRank=0,repeat=0,lastMask=0,uncertain=0;
    double seen=0,progress=0;
    string lastView,anchor,cameraView;
    int undo=0,undoMs=0,giftMoves=0;
    bool restoring=false;
    // Keep a small, local visual history while sweeping the square. A fresh
    // entrance sighting overrides it. No elapsed time while another client
    // has focus is counted as a repeated visit.
    struct Sector {string view;int count=0,last=0;};
    std::array<Sector,18> sectors{};
    int cursor=0,observations=0,breaks=0;
    int reverseLeft=0,reverseKey=0;
    bool revisited(const string& desc){
        if(!Tracks::valid(desc))return false;
        ++observations;
        for(auto& prev:sectors){
            if(!prev.count||observations-prev.last>24||
               Demonstrations::scenery(prev.view,desc)>5.5||delta(prev.view,desc)>10)continue;
            prev.last=observations;
            if(++prev.count<3)return false;
            prev.count=1;
            return true;
        }
        sectors[cursor]={desc,1,observations};
        cursor=(cursor+1)%int(sectors.size());
        return false;
    }
    void remember(const Step& move,const string& desc){
        if(!locked()||phase==recover||phase==reacquire||missing||attempt)return;
        // Only invert the most recent movement from a confirmed view.
        // Never undo a jump or replay a string of blind movement commands.
        int k=move.mask;
        undo=0;restoring=false;
        if((k&~11)||!k||!Tracks::valid(desc))return;
        undo=((k&1)?4:0)|((k&2)?8:0)|((k&8)?2:0);
        undoMs=std::min(165,move.ms);anchor=desc;
    }
    bool locked()const{return x>=0;}
    void drop(){
        x=-1;alignment=201;width=high=missing=flat=hits=0;seen=0;
        cameraView.clear();anchor.clear();undo=undoMs=giftMoves=0;restoring=false;
        phase=survey;clears=scans=teacherSteps=0;skirtSide=0;lastMask=0;
    }
    void resetSearch(){
        drop();reverseLeft=reverseKey=0;sectors={};cursor=observations=breaks=0;repeat=uncertain=0;progress=0;attempt=0;lastView.clear();
    }
    void mark(double t){progress=t;attempt=0;repeat=0;}
    // Do not reward turning in place, or an occlusion followed by the same view.
    bool update(const WinterView& v,double t){
        if(!progress)progress=t;
        if(v.x<0||(!v.text&&!v.gate))return false;
        if(!v.text&&!v.atSteps()&&locked()&&(std::abs(v.x-x)>70||v.width*2<width||v.width>width*3+12))return false;
        if(!locked()&&!v.text&&!v.clear&&!v.atSteps())return false;
        if(!locked()||std::abs(v.x-x)>116){
            if(locked())drop();
            mark(t);
        }
        // The six-client trace centred the doorway 136 -> 141 -> 145 ->
        // 149 -> 153. No single step gained 18px. Measure cumulative progress
        // against the best completed correction, not the last predicted x.
        int distance=std::abs(v.x-200);
        bool aligned=distance+10<=alignment;
        if(aligned)alignment=distance;
        bool improved=v.width>=high+4||aligned;
        if(improved){mark(t);flat=0;sectors={};breaks=0;}else ++flat;
        high=std::max(high,v.width);
        x=v.x;width=v.width;seen=t;missing=0;++hits;
        phase=width>=42?climb:lineUp;
        if(hits>=2)bestRank=std::max(bestRank,width>=42?3:2);
        return true;
    }
    Step steer(const WinterView& v,const string& desc,double t,int blocked,bool wrong,
               const Step& suggestion){

        if(!v.stable)return {0,0,"кадр меняется"};
        // Turn in short, interruptible pieces. Reacquire from two fresh
        // frames each time. Never walk into the return gate or spin forever.
        if(v.reverse&&(!reverseKey||reverseLeft>0)){
            if(!reverseKey){reverseKey=v.reverse;reverseLeft=3;}
            drop();mark(t);phase=reacquire;turn=reverseKey;
            --reverseLeft;
            return {turn,295,"To Lobby сбоку · разворачиваюсь от очередей"};
        }
        if(!v.returning&&v.turnHint&&!locked()&&!wrong&&!v.text&&!v.gate&&!v.blue&&scans<2){
            ++scans;reverseLeft=reverseKey=0;turn=v.turnHint;phase=reacquire;
            return {turn,68,"проверяю лестницу сбоку без шага вперёд"};
        }
        if(!v.returning&&v.clear&&reverseKey){
            if(reverseLeft>0&&!v.gate&&!v.text&&!v.blue&&!wrong&&!v.crate){
                --reverseLeft;
                return {reverseKey,265,"продолжаю разворот, сверяю вход Endless"};
            }
            reverseLeft=reverseKey=0;
        }
        if(!progress)progress=t;
        bool same=lastMask&&delta(lastView,desc)<5;
        repeat=same?repeat+1:0;lastView=desc;
        if(locked()&&t-seen>18)drop();
        bool hadLock=locked();
        const int beforeX=x,beforeWidth=width,priorMissing=missing;
        bool visible=update(v,t);
        // Only lengthen an established approach when the expected step
        // actually moved this doorway in the right direction.
        bool advancing=hadLock&&visible&&!priorMissing&&!wrong&&!blocked&&
            !attempt&&!v.blue&&!v.side&&!v.stairSideKey&&!v.giftSide&&
            (lastMask==1||lastMask==3||lastMask==9)&&
            std::abs(x-beforeX)<28&&std::abs(width-beforeWidth)<18&&
            (width>=beforeWidth+3||std::abs(beforeX-200)>=std::abs(x-200)+3);
        if(visible||v.clear||v.returning||v.blue)uncertain=0;
        if(visible&&v.giftSide){
            undo=0;
            if(++giftMoves>=5){
                int side=v.giftSide;
                drop();mark(t);phase=recover;
                return {4|side,225,"подарки перекрывают вид, отступаю к свободному снегу"};
            }
            if(giftMoves<=2)return {v.giftSide,174,"подарки у ёлки · удерживаю вывеску, обхожу сбоку"};
            return {4|v.giftSide,168,"выбираюсь из-за подарков"};
        }
        giftMoves=0;
        bool loop=!visible&&!hadLock&&v.clear&&!v.returning&&revisited(desc);
        if(loop&&!v.crate){
            ++breaks;
            int side=v.tree>=0?(v.tree>200?2:8):(turn==128?2:8);
            drop();phase=recover;mark(t);
            // Never push forward into an ordinary pad. Move back first
            // and keep sweeping in one direction, even after a camera loop.
            if(v.blue||wrong||breaks%2==0)return {4|turn,205,"повторный сектор · отступаю, продолжаю обзор"};
            return {4|side,184,"повторный сектор · смещаюсь в сторону от ёлки"};
        }
        if(v.returning||(!visible&&(v.blue||(wrong&&!v.side&&!hadLock)))){
            if(locked()||phase!=reacquire){drop();attempt=0;}
            phase=reacquire;
            if(++scans>=5){
                scans=0;
                return {4|turn,205,"отхожу от ряда чужих дверей"};
            }
            return {turn, v.returning?220:150, v.returning?"отворачиваюсь от To Lobby":"пропускаю обычную очередь или магазин"};
        }
        if(v.crate&&!visible&&repeat<2&&t-progress<14){
            drop();phase=recover;turn=v.side==2?64:128;
            return {4|v.side,205,"обхожу ящик со стороны снега"};
        }
        if(!v.clear&&!visible){
            // The caller has verified the lobby HUD on two captures. Keep
            // the gate for a single occlusion, then turn without walking.
            if(++uncertain==1){
                if(locked())++missing;
                return {0,0,"жду подтверждения площади"};
            }
            if(hadLock)drop();
            phase=reacquire;
            if(uncertain%6==0)turn=turn==64?128:64;
            return {turn,114,"восстанавливаю обзор площади без шага вперёд"};
        }
        if(locked()&&!visible){
            ++missing;
            if(missing==2&&undo&&!wrong&&!v.side&&!v.stairSideKey&&t-seen<=12&&
               delta(anchor,desc)>=4&&delta(anchor,desc)<48){
                int key=undo;undo=0;restoring=true;phase=reacquire;
                return {key,undoMs,"возвращаюсь к последнему виду входа"};
            }
            if(restoring){
                restoring=false;
                if(delta(anchor,desc)<7)return {0,0,"вернулся к ориентиру, уточняю положение двери"};
            }
        }
        if(attempt&&!same&&blocked==0&&!flat&&visible)mark(t);
        // Feedback comes from the scenery outside the avatar and approach
        // width. Never jump at a blue pad, an unverified target or a transition.
        // Other clients may hold focus for several seconds between observations.
        // Waiting for our turn is not evidence that a visible approach failed.
        bool gaining=visible&&hits>1&&flat==0;
        bool stuck=!gaining&&(blocked>=2||repeat>=2||flat>=5||(t-progress>=14&&(!visible||flat>=3)));
        if(stuck||attempt){
            if(!attempt&&visible&&std::abs(x-200)<45&&!v.blue&&v.stairSideKey==0){
                attempt=1;phase=recover;flat=repeat=0;
                return {17,185,"нет сближения, прыжок к ступеням"};
            }
            if(attempt<2){
                attempt=2;phase=recover;flat=repeat=0;
                int side=v.stairSideKey?v.stairSideKey:v.side?v.side:locked()&&std::abs(x-200)>15?(x<200?2:8):escapes%2?8:2;
                return {side,176,"проверяю проход сбоку"};
            }
            ++escapes;drop();mark(t);turn=turn==64?128:64;
            phase=recover;
            return {4|turn,205,"отступаю и возвращаюсь к поиску входа"};
        }
        if(visible){
            int err=std::abs(x-200),side=x<200?2:8;
            turn=side==2?64:128;
            if(err>74){
                int ms=std::clamp(err/2,46,87);
                x+=turn==64?ms:-ms;
                return {turn,ms,"направляю камеру на вход"};
            }
            if(v.blue)return {side,128,"обхожу голубую площадку"};
            if(v.stairSideKey)return {v.stairSideKey,115,"выхожу из-за борта лестницы"};
            if(v.side&&v.tree>=0&&std::abs(v.tree-200)<44&&width<35&&err<28)
                return {v.side,150,"вход за ёлкой, освобождаю обзор"};
            if(err>21){
                int ms=std::clamp(err*2,130,165);
                if(advancing&&width<55&&err>=33&&err<=64&&lastMask==(1|side))
                    ms=std::clamp(4*err,175,236);
                return {1|side,ms,"совмещаюсь с лестницей"};
            }
            int ms=width>49?165:200;
            if(advancing&&err<=17&&width<80)ms=width<48?272:225;
            // Keep the longer stride only on a straight, growing distant sign.
            if(advancing&&hits>=3&&lastMask==1&&v.text&&v.clear&&err<=10&&
               width<48&&width>=beforeWidth+3&&!v.atSteps())ms=300;
            return {1,ms,v.atSteps()?"поднимаюсь по подтверждённым ступеням":v.text?"к вывеске Endless":"к полосатой двери по ступеням"};
        }
        if(locked()){
            phase=reacquire;
            if(missing==1)return {0,0,"вход скрылся, повторяю наблюдение"};
            if(missing<=3){
                int dir=x<200?64:128;
                if(missing==3)dir=dir==64?128:64;
                return {dir,missing==2?53:104,"возвращаю ракурс последней двери"};
            }
            drop();turn=turn==64?128:64;
            return {4,155,"потерял вход, отступаю к последнему ориентиру"};
        }
        // Reacquire from the tree on one consistent side. A visible
        // landmark always overrides historical commands.
        if(v.stairSideKey)return {v.stairSideKey,130,"отхожу от боковой стенки лестницы"};
        if(v.side&&clears<3){
            if(!skirtSide)skirtSide=v.side;
            if(v.side==skirtSide){
                phase=skirt;turn=skirtSide==2?128:64;++clears;
                return {skirtSide,clears==1?225:160,"обхожу ёлку по снегу"};
            }
        }
        if(suggestion.reason&&(suggestion.sequence||teacherSteps<4)){
            ++teacherSteps;
            if(suggestion.dx)turn=suggestion.dx>0?128:64;
            return suggestion;
        }
        phase=survey;
        if(v.tree>=0&&v.path>=0&&std::abs(v.path-200)<72&&clears<4&&
           std::abs(v.tree-200)>48&&!v.blue){
            ++clears;return {std::abs(v.path-200)<27?1:v.path<200?3:9,146,"дорожка у ёлки, проверяю вход"};
        }
        if(++scans>=8){
            scans=0;teacherSteps=clears=0;skirtSide=0;
            return {4|turn,220,"меняю точку обзора после осмотра"};
        }
        return {turn,136,"ищу вывеску и ступени"};
    }
};
