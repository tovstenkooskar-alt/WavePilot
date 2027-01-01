#include "pilot.hpp"
#include "lobby_popup.hpp"
#include "digits.hpp"
#include <bit>
#include <numeric>
namespace wp {
namespace {
template<class Test>Mat mask(const Mat& m,Test test){
    Mat out(m.rows,m.cols,CV_8U);
    for(int y=0;y<m.rows;y++){
        auto p=m.ptr<B>(y);auto q=out.ptr<uchar>(y);
        for(int x=0;x<m.cols;x++) q[x]=test(p[x])?255:0;
    }
    return out;
}
Rect bounds(const Mat& img){vector<P> pts;cv::findNonZero(img,pts);if(pts.empty())return {};int l=img.cols,r=0,t=img.rows,b=0;for(auto p:pts){l=std::min(l,p.x);r=std::max(r,p.x);t=std::min(t,p.y);b=std::max(b,p.y);}return {l,t,r-l+1,b-t+1};}
bool green(B c){return c[1]>98&&c[1]>std::max(c[0],c[2])+60;}
bool white(B c){return low(c)>=168&&peak(c)-low(c)<48;}
vector<Rect> runs(const Mat& ink,int gap=0){
    vector<Rect> result;
    for(int x=0;x<ink.cols;x++){
        if(!cv::countNonZero(ink.col(x)))continue;
        if(result.empty()||x>result.back().br().x+gap) result.emplace_back(x,0,1,ink.rows);
        else result.back().width=x-result.back().x+1;
    }
    for(auto& q:result) {auto b=bounds(ink(q));b.x+=q.x;q=b;}
    return result;
}
int cost(const Mask&a,const Mask& b){int sum=0;for(int i=0;i<6;i++)sum+=std::popcount(a[i]^b[i]);return sum;}
Mask shape(const Mat& m,int w=14,int h=18){
    Mask bits{};
    auto rect=bounds(m);if(!rect.area())return bits;
    auto r=m(rect);
    for(int i=0;i<w*h;i++)if(r.at<uchar>((2*(i/w)+1)*r.rows/(2*h),(2*(i%w)+1)*r.cols/(2*w)))bits[i/64]|=1ULL<<(i%64);
    return bits;
}
int readDigit(const Mat& glyph,int margin=11,int tolerance=62){
    if(cv::countNonZero(glyph)<3)return -1;
    auto ink=shape(glyph);
    int s[10];std::fill_n(s,10,999);
    for(auto& g:digits)if(g.c>='0'&&g.c<='9')s[g.c-'0']=std::min(s[g.c-'0'],cost(g.bits,ink));
    int best=std::min_element(s,s+10)-s,score=s[best];s[best]=999;
    return score>tolerance||*std::min_element(s,s+10)-score<margin?-1:best;
}
bool dollar(const Mat& glyph){
    auto ink=shape(glyph);
    for(auto& g:digits)if(g.c=='$'&&cost(ink,g.bits)<=65)return true;
    return false;
}
int number(const Mat& ink,int minHeight){
    int n=0;auto chars=runs(ink);if(chars.empty()||chars.size()>6)return -1;
    for(auto c:chars){
        if(c.height<minHeight)return -1;
        int v=readDigit(ink(c),11);
        if(v<0)return -1;
        n=10*n+v;
    }
    return n;
}
int cardPrice(const Mat& mask,int width){
    auto b=bounds(mask);if(!b.area())return -1;
    int n=cvRound(b.width/(width*.132));if(n<2||n>7)return -1;
    int amount=0;
    for(int j=0;j<n;j++){
        int l=int(std::ceil(double(j)*b.width/n-.5)),r=int(std::ceil(double(j+1)*b.width/n-.5));
        auto glyph=mask(Rect(l+b.x,b.y,r-l,b.height));
        if(!j){if(!dollar(glyph))return -1;continue;}
        int v=readDigit(glyph,10,63);if(v<0||(!v&&j==1))return -1;
        amount=10*amount+v;
    }
    return amount;
}
int parseCash(const Mat& ink){
    auto cols=runs(ink);std::set<int> values;
    for(auto first:cols){
        if(first.x<2||first.x>=ink.cols*.49)continue;
        for(auto last:cols){
            if(last.x<=first.x||std::abs(last.br().x+first.x-ink.cols)>std::max(2,cvRound(ink.rows*.045)))continue;
            Mat line=ink.colRange(first.x,last.br().x);
            auto chars=runs(line);
            for(int n:{2,3,4,6,7,8,10,11,12}){
                if(n<int(chars.size())||line.cols<n*6)continue;
                double pitch=double(line.cols)/n;
                if(pitch<ink.rows*.19||pitch>ink.rows*.46)continue;
                auto start=n==int(chars.size())?chars.front():bounds(line.colRange(0,int(std::ceil(pitch-.5))));
                int h=start.height;
                if(h<.72*pitch||h>1.3*pitch||start.width<.57*pitch||!dollar(line(start)))continue;
                int value=0;
                for(int j=1;j<n;j++){
                    Rect q;
                    if(n==int(chars.size()))q=chars[j];
                    else{
                        int x=int(std::ceil(j*pitch-.5));
                        q=bounds(line.colRange(x,int(std::ceil((j+1)*pitch-.5))));q.x+=x;
                    }
                    if((n-j)%4==0){
                        if(q.y<start.y+.43*h||q.height<.2*h||q.height>.72*h||q.width>.8*h||q.br().y<start.br().y-1){value=-1;break;}
                        continue;
                    }
                    if(q.width<2||std::abs(q.y-start.y)>.22*h||std::abs(q.br().y-start.br().y)>.22*h){value=-1;break;}
                    int v=readDigit(line(q),14,h<=10?52:47);
                    if(v<0||(!v&&j==1&&n>2)){value=-1;break;}
                    value=value*10+v;
                }
                if(value>=0)values.insert(value);
            }
        }
    }
    return values.size()==1?*values.begin():-1;
}
}
// Short 16:9 windows can have the same vertical offset as a 4:3 HUD.
// Anchor to the framed health bar, independently of the monitor aspect ratio.
static int shiftedBar(const Mat& m,int* center=nullptr){
    int best=-1,confidence=0;
    for(int y=21;y<=47;y++){
        int dark=0,fill=0,end=0,frame=0,caption=0;
        for(int x=100;x<218;x++){
            frame+=(peak(m.at<B>(y-4,x))<65||peak(m.at<B>(y-5,x))<65||peak(m.at<B>(y-6,x))<65)&&
                   (peak(m.at<B>(y+4,x))<65||peak(m.at<B>(y+5,x))<65||peak(m.at<B>(y+6,x))<65);
            int votes=0;
            for(int dy:{-2,-1,1,2}){
                B c=m.at<B>(y+dy,x);
                votes+=c[1]>140&&c[1]>c[2]+26&&c[1]>c[0]+40;
                dark+=peak(c)<50;
                if(x>=144&&x<178)caption+=low(c)>146;
            }
            if(votes>=2){++fill;end=x-99;}
        }
        if(frame<78||caption<4||end<2||fill<end*.73||dark+4*end<332)continue;
        int score=2*frame+fill+dark/4;
        if(score>confidence){confidence=score;best=cvRound(end*100./118);if(center)*center=y;}
    }
    return best;
}
static int shiftedBalance(const Mat& f,bool normalize=false){
    int center=0;
    if(shiftedBar(scaled(f),&center)<0)return -1;
    auto band=f(viewport(f,.415,(center+4.)/180.,.17,13./180));
    if(normalize){
        Mat compact;
        cv::resize(band,compact,{band.cols,cvRound(f.cols*13./320.)},0,0,cv::INTER_AREA);
        band=compact;
    }
    int value=-1,count=0;
    for(int t:{115,85,65,136}){
        auto ink=mask(band,[t](B c){return c[1]>t&&c[2]<c[1]*.27&&c[0]<c[1]*.61;});
        Mat vertical;cv::transpose(ink,vertical);
        for(auto r:runs(vertical)){
            if(r.width<band.rows*.18||r.width>band.rows*.48)continue;
            Mat line=Mat::zeros(ink.size(),ink.type());
            ink.rowRange(r.x,r.br().x).copyTo(line.rowRange(r.x,r.br().x));
            int amount=parseCash(line);
            if(amount<0)continue;
            if(value>=0&&value!=amount)return -1;
            value=amount;count++;break;
        }
    }
    if(count==0&&!normalize&&f.rows>f.cols*.63)return shiftedBalance(f,true);
    return count>=2?value:-1;
}
int balance(const Mat& f){
    if(f.empty()||f.cols<320||f.rows<180)return -1;
    if(f.rows>f.cols*.63){
        int h=cvRound(f.cols*9./16);
        int center=cvRound(.195*h+.395*(f.rows-h));
        int height=cvRound(h*.066);
        Mat bar=f(Rect(f.cols/2-f.cols/12,center-height/2,f.cols/6,height));
        for(int t:{100,75}){
            auto ink=mask(bar,[&](B c){return c[1]>t&&c[2]<c[1]*.23&&std::abs(c[0]-.25*c[1])<std::max(30.,.26*c[1]);});
            Mat vertical;cv::transpose(ink,vertical);
            for(auto r:runs(vertical)){
                if(r.width<height*.26||std::abs(r.x+r.width/2-height/2)>height*.23)continue;
                Mat line=Mat::zeros(ink.size(),ink.type());
                ink.colRange(0,ink.cols).rowRange(r.x,r.br().x).copyTo(line.rowRange(r.x,r.br().x));
                int value=parseCash(line);if(value>=0)return value;
                auto glyphs=bounds(line);
                int delta=glyphs.x+glyphs.br().x-line.cols;
                if(std::abs(delta)>2&&std::abs(delta)<=f.cols/60){
                    // Some window captures trim several pixels from one side.
                    auto centered=line.colRange(std::max(0,delta),line.cols+std::min(0,delta));
                    value=parseCash(centered);if(value>=0)return value;
                }
            }
        }
    }
    Mat crop=f(viewport(f,.421875,.167,.15625,.066));
    Mat ink=mask(crop,[](B c){return c[1]>108&&c[2]<c[1]*.23&&std::abs(c[0]-.25*c[1])<std::max(30.,.26*c[1]);});
    ink.rowRange(0,cvRound(ink.rows*.16)).setTo(0);
    int a=parseCash(ink);
    if(a>=0)return a;
    a=parseCash(mask(crop,green));
    if(a>=0)return a;
    if(crop.rows>50){
        auto shifted=shiftedBalance(f);
        if(shifted>=0||f.cols<1500||f.rows>f.cols*.63)return shifted;
        // A window inset or UI offset can move the dollar line outside
        // the default strip. Never infer funds from green text alone.
        if(waveNumber(f)<0)return -1;
        int confirmed=-1;
        for(int dy:{-4,4,8,12}){
            auto band=f(viewport(f,.421875,.167+dy/180.,.15625,.066));
            auto parse=[&](int threshold){
                return parseCash(mask(band,[threshold](B c){
                    return c[1]>threshold&&c[2]<c[1]*.27&&c[0]<c[1]*.61;
                }));
            };
            int n=parse(108);
            if(n<0||n!=parse(83))continue;
            if(confirmed>=0&&confirmed!=n)return -1;
            confirmed=n;
        }
        return confirmed;
    }
    // At small scales require agreement across two green thresholds.
    auto sample=[&](int threshold){
        return parseCash(mask(crop,[threshold](B c){
            return c[1]>threshold&&c[1]>std::max(c[0],c[2])+50;
        }));
    };
    int soft=sample(70);
    return soft>=0&&soft==sample(85)?soft:shiftedBalance(f);
}
static vector<Card> readDeck(const Mat& f,int threshold=98){
    auto region=viewport(f,.1,.877,.8,.123);
    auto ink=mask(f(region),[=](B c){return c[1]>threshold&&c[1]>std::max(c[0],c[2])+60;});
    vector<Card> result;
    for(int y=0;y<ink.rows;y++){
        if(!cv::countNonZero(ink.row(y)))continue;
        for(auto span:runs(ink.row(y),f.cols<=960?1:std::max(1,f.cols/250))){
            int w=span.width;
            if(w<f.cols*.025||w>f.cols*.07||cv::countNonZero(ink.row(y)(span))<.73*w)continue;
            int x=cvRound((region.x+span.x+w*.5)*320./f.cols);
            if(std::any_of(result.begin(),result.end(),[&](Card c){return std::abs(x-c.x)<8;}))continue;
            // The portrait sits half a price-tag width above its upper border.
            // In a 4:3 window y=161 is already on the price label.
            int portraitY=cvRound((region.y+y-.46*w)*180./f.rows);
            if(portraitY<145||portraitY>169)continue;
            int pad=std::max(3,cvRound(w*.085)),top=y+cvRound(w*.08),bottom=std::min(ink.rows,y+cvRound(w*.295));
            if(top>=bottom||w<32)continue;
            if(w<=46&&f.cols<=960){
                int first=y+cvRound(w*.08),last=y+cvRound(w*.29);
                if(last+2>=ink.rows||first<=y||last<=first)continue;
                auto box=Rect(span.x+pad,first,w-2*pad,last-first);
                auto small=f(region)(box);
                int price=-1,agree=0;
                for(int t:{80,90,115,125}){
                    auto clean=mask(small,[&](B c){return c[1]>t&&c[1]>std::max(c[0],c[2])+45;});
                    auto b=bounds(clean);
                    if(b.height<4||std::abs(b.x+b.br().x-small.cols)>4)continue;
                    int v=cardPrice(clean,w);
                    if(v<=0)continue;
                    if(price>0&&price!=v){agree=0;break;}
                    price=v;++agree;
                }
                if(agree>=2){
                    result.push_back({x,price,portraitY});continue;
                }
            }
            auto digits=ink(Rect(span.x+pad,top,w-2*pad,bottom-top));
            auto b=bounds(digits);
            if(b.y<1||b.height<.07*w||b.height>.19*w||std::abs(b.x+b.br().x-digits.cols)>.12*w||cv::countNonZero(digits)<w*.48)continue;
            int mid=top+b.y+b.height/2;
            if(!cv::countNonZero(ink.row(mid).colRange(span.x,span.x+pad))||
               !cv::countNonZero(ink.row(mid).colRange(span.br().x-pad,span.br().x)))continue;
            result.push_back({x,cardPrice(digits,w),portraitY});
        }
    }
    std::sort(result.begin(),result.end(),[](auto a,auto b){return a.x<b.x;});
    return result;
}
// Tightly packed glyphs can merge on small price tags. Require a dollar,
// readable digits and agreement across two masks before using a new slot.
static int tightTag(const Mat& pixels){
    struct Pattern{int value;const char* gray;};
    static constexpr Pattern samples[]={
        {10,"3464218bb8428cd9538aca64466532"},{1,"13642225b95524ca7735ba77246644"},
        {0,"245422678876997899898776455432"},{0,"235531776974a96995887874345531"},
        {10,"11461248cd657ced8559cea7124621"},{5,"4777638cb8846877ca6975ca256674"},
        {0,"0257524898b8ad83ad79b798126642"},{0,"136741696ab6cd54ab7aa897136741"},
        {10,"12552348cb666bed8658cc86235522"},{5,"5776428b98757878a96867a8356653"},
        {0,"246632687987ab58bb8a7887356532"},{0,"256520887963c85884997863356421"},
        {10,"3554217bb9528cca637bba74466542"},{1,"03543105985215aa6326aa75246654"},
        {3,"24665326aa8627bb9858aa97456654"},{0,"2355326788769a7899798776346432"},
        {10,"23563158bc7359cd8458bc95356653"},{1,"113632236c74236d85347b97234665"},
        {2,"245654579ab879bcb98abb97566654"},{3,"235664247ba7358cb8568aa8455665"},
        {0,"23454267788789878b678778345543"},{0,"234552777797aa978b788887234552"},
        {10,"2454209dda519bc9539deea4556531"},{10,"1345316bde935abc745aded6355651"},
        {10,"2345307bdd917acb737bded5455651"},
        {1,"02542106ca5202aa5137dc96256654"},{1,"013631028e83214d83348eb7135665"},
        {1,"12542116e94412d95737ec87256643"},
        {2,"24565359abd969abc99deda6566554"},
        {3,"24665337cda605bb867acdc8555553"},{3,"135664259dc7127ca668bcda555564"},
        {5,"4666529ccca64567b96778ca555564"},
        {0,"135521689a86bb56bb7ab986246531"},{0,"135531797a95be26b96ba985146531"},
        {0,"124641678aa79b947d68ba98235642"},{0,"1136515789a89ba55e58aa89124652"},
        {0,"1235516888b7bc937e69ba98124651"},{0,"124541479a979b759c79ba97235541"},
        {0,"1245415789a89c857e49ba99125542"},{0,"1245416888b7ad748e5aaa98035541"}
    };
    int result=0,agree=0;
    for(int t:{68,76,88,96}){
        auto box=bounds(mask(pixels,[&](B c){return c[1]>t&&c[1]>std::max(c[0],c[2])+45;}));
        int glyphs=box.width>=34&&box.width<=37?6:box.width>=24&&box.width<=27?4:0;
        if(!glyphs||box.height<4||box.height>(glyphs==4?7:6)||
           std::abs(box.x+box.br().x-pixels.cols)>4)continue;
        Mat row;cv::resize(pixels(box),row,{glyphs*6,5},0,0,cv::INTER_AREA);
        int amount=0;
        for(int i=0;i<glyphs;i++){
            int scores[11];std::fill_n(scores,11,99999);
            for(auto p:samples){
                int sum=0;
                for(int j=0;j<30;++j){
                    char c=p.gray[j];
                    int diff=int(row.at<B>(j/6,i*6+j%6)[1]/16)-(c>'9'?c-'a'+10:c-'0');
                    sum+=diff*diff;
                }
                scores[p.value]=std::min(scores[p.value],sum);
            }
            int value=int(std::min_element(scores,scores+11)-scores),best=scores[value];
            scores[value]=99999;
            if(best>105||*std::min_element(scores,scores+11)<best+25||
               (i==0)!=(value==10)||(i==1&&!value)){amount=0;break;}
            if(i)amount=10*amount+value;
        }
        if(!amount)continue;
        if(result&&result!=amount)return -1;
        result=amount;++agree;
    }
    return agree>=2?result:-1;
}
static void fillTightTags(const Mat& f,vector<Card>& result){
    if(f.cols<640||f.rows<360||f.cols>4096||(result.size()>=5&&
       std::all_of(result.begin(),result.end(),[](Card c){return c.cost>0;})))return;
    // Search only the bottom strip. Detect the tag border instead of assuming slot positions.
    int first=cvRound(f.rows*.85);
    Mat band;cv::resize(f.rowRange(first,f.rows),band,{960,81},0,0,cv::INTER_AREA);
    for(int y=16;y+13<band.rows;++y){
        for(int x=116;x<800;){
            if(!green(band.at<B>(y,x))){++x;continue;}
            int start=x;
            while(x<850&&green(band.at<B>(y,x)))++x;
            if(x-start<44||x-start>49)continue;
            int mid=(start+x)/2,slot=cvRound(mid/3.);
            auto old=std::find_if(result.begin(),result.end(),[&](Card c){return std::abs(c.x-slot)<8;});
            if(old!=result.end()&&(old->cost>0||std::abs(old->x-slot)>2))continue;
            auto edge=[&](int side){
                for(int dx=-1;dx<=1;dx++)if(green(band.at<B>(y+6,side+dx)))return true;
                return false;
            };
            if(!edge(start+1)||!edge(x-2))continue;
            int price=-1;
            for(int offset:{3,2,4}){
                price=tightTag(band(Rect(mid-20,y+offset,40,7)));
                if(price>0)break;
            }
            if(price<=0)continue;
            if(old!=result.end())old->cost=price;
            else if(result.size()<5)result.push_back({slot,price,cvRound((first+(y-21)*(f.rows-first)/81.)*180/f.rows)});
        }
    }
    std::sort(result.begin(),result.end(),[](Card a,Card b){return a.x<b.x;});
}
vector<Card> cards(const Mat& f){
    if(f.empty())return {};
    auto result=readDeck(f);
    fillTightTags(f,result);
    if(f.cols<600||f.rows<330||f.cols>4096)return result;
    bool missing=result.empty()||std::any_of(result.begin(),result.end(),[](Card c){return c.cost<=0;});
    if(!missing)return result;
    // Retry just the lower strip. Keep the actual aspect ratio and convert
    // positions back into the same 320x180 input coordinates.
    auto band=f.rowRange(f.rows*7/8,f.rows);
    if(result.empty()){
        int hits=0;
        for(int y=0;y<band.rows;y+=2)for(int x=band.cols/5;x<4*band.cols/5;x+=2)
            hits+=green(band.at<B>(y,x));
        if(hits<10)return result;
    }
    vector<Card> hits;
    int width=f.cols<1152?1600:1280;
    int h=cvRound(double(f.rows)*width/f.cols);
    if(h<360||h>1800)return result;
    Mat canvas(h,width,CV_8UC4);
    int top=cvRound((f.rows*7/8)*double(h)/f.rows);
    if(top>cvRound(h*.877))return result;
    auto strip=canvas.rowRange(top,h);
    cv::resize(band,strip,strip.size(),0,0,width>f.cols?cv::INTER_LINEAR:cv::INTER_AREA);
    for(int t:{78,102,124}){
        auto alt=readDeck(canvas,t);
        for(auto c:alt)if(c.cost>0)hits.push_back(c);
    }
    for(auto c:hits){
        int count=0;bool conflict=false;
        for(auto a:hits)if(std::abs(a.x-c.x)<=2){
            if(a.cost!=c.cost)conflict=true;else count++;
        }
        if(conflict||count<2)continue;
        auto found=std::find_if(result.begin(),result.end(),[&](Card a){return std::abs(a.x-c.x)<8;});
        if(found==result.end())result.push_back(c);
        else if(found->cost<=0&&std::abs(found->x-c.x)<=2)found->cost=c.cost;
    }
    std::sort(result.begin(),result.end(),[](Card a,Card b){return a.x<b.x;});
    return result;
}
Counter placed(const Mat& f){
    auto ink=mask(f(viewport(f,.37,.741,.26,.075)),[](B c){return low(c)>=170&&peak(c)-low(c)<42;});
    Mat transpose;cv::transpose(ink,transpose);
    for(auto row:runs(transpose)){
        int h=row.width;if(h<6||h>ink.rows*.58)continue;
        auto line=ink.rowRange(row.x,row.br().x);
        auto chunks=runs(line,cvRound(h*.56)-1);
        for(size_t j=1;j<chunks.size();j++){
            auto a=chunks[j-1],b=chunks[j];
            if(a.width<6*h||a.width>10*h||b.width<2*h||b.width>8*h||std::abs(a.x+b.br().x-ink.cols)>h*2)continue;
            if(cost(shape(line(a),48,8),placedLabel)>93)continue;
            for(int i=b.x+cvRound(.48*h);i<b.br().x-h;i++){
                auto slash=line.colRange(i,i+h+1);
                int hits=0,len=cv::countNonZero(slash);
                if(len<2||len>.32*h*h||bounds(slash).height<h*.7)continue;
                for(int y=0;y<h;y++)for(int x=0;x<=h;x++)hits+=slash.at<uchar>(y,x)&&std::abs(x+y-h+1)<.27*h;
                if(hits<len*.88||i+h+1>=b.br().x)continue;
                int n=number(line.colRange(b.x,i),int(.73*h)),limit=number(line.colRange(i+h+1,b.br().x),int(.73*h));
                if(n>=0&&limit>0&&n<=limit)return {n,limit};
            }
        }
    }
    return {};
}
namespace {
int upgradePrice(const Mat& ink,const vector<Rect>& gs,bool wrapped=false){
    int result=0;
    for(size_t i=1;i<gs.size();i++){
        auto g=gs[i];
        // Below 12 pixels, thinning to one column makes a blurred 4 look like a 1.
        if(g.height<=11&&g.height>=(wrapped?6:7)&&g.width>=5){
            auto digit=ink(g);
            int w=g.width,h=g.height;
            auto fill=[&](int a,int b,int c,int d){
                auto box=digit(Rect(a,b,c-a,d-b));
                return double(cv::countNonZero(box))/box.total();
            };
            if(wrapped&&w>=5){
                // Wide 0 and 8 differ in the centre stroke. A weak middle row
                // can disappear entirely with nearest-neighbour sampling.
                auto band=[&](int row){return fill(w/3,row,w-w/3,row+1);};
                double mid=std::max(band((h-1)/2),band(h/2));
                bool top=std::max(band(0),band(1))>.6;
                bool base=std::max(band(h-1),band(h-2))>.6;
                bool sides=fill(0,1,(w+2)/3,h-1)>.32&&fill(w-(w+2)/3,1,w,h-1)>.32;
                bool lowerHole=false;
                for(int r=h/2+1;r<h-1;r++)if(band(r)<.36&&fill(0,r,w/3,r+1)>.25&&fill(w-w/3,r,w,r+1)>.25)
                    lowerHole=true;
                if(top&&base&&sides&&mid>.67&&lowerHole&&fill(w-w/3,1,w,h/2)>.27&&fill(0,1,w/3,h/2)>.27){
                    result=result*10+8;continue;
                }
                if(top&&base&&sides&&mid<.21){result*=10;continue;}
                if(base&&fill(0,h/3,w/4,h-2)<.25&&fill(w-w/4,h/3,w,h-2)<.25&&
                   fill(w/3,1,w-w/3,h-1)>.5&&fill(0,0,w/2,2)>.24){
                    result=result*10+1;continue;
                }
            }
            // A wrapped font has wide pixels. A centred stem with a
            // baseline can be almost as wide as it is tall at 800x600.
            if(wrapped&&fill(0,h/3,w/4,h-h/3)<.18&&
               fill(w-1,h/3,w,h-h/3)<.25&&fill(w/2,h/3,w/2+1,h-h/3)>.9&&
               fill(0,h-1,w,h)>.84&&fill(0,0,w/2,2)>.5){
                result=result*10+1;continue;
            }
            if(wrapped&&fill(0,1,w,h-1)>.84&&fill(0,h/2,w,h/2+1)<.81&&
               fill(0,1,w,3)>.84&&fill(0,h-3,w,h-1)>.84){
                result=result*10+8;continue;
            }
            if(fill((w-1)/2,h/3,w-(w-1)/2,h-h/3)<.20&&
               fill(0,h/3,2,h-h/3)>.55&&fill(w-2,h/3,w,h-h/3)>.55&&
               fill(w/3,0,w-w/3,2)>.65&&fill(w/3,h-2,w-w/3,h)>.65){
                result*=10;continue;
            }
            if(fill(0,h/3,w,2*h/3)>.85&&fill(0,h-2,w/3,h)<.2&&
               fill(0,0,w/3,h/3)>.55&&fill(w-2,0,w,h/3)>=.25&&
               fill(w/2,h-2,w,h)>.48){
                result=10*result+4;continue;
            }
        }
        double scores[10];std::fill_n(scores,10,1.);
        for(auto pattern:prices){
            if(pattern.digit==1&&(g.width>=g.height*.79||(pattern.width==1&&g.width>g.height*.45)))continue;
            unsigned bits=shape(ink(g),pattern.width,5)[0];
            double d=double(std::popcount(bits^pattern.bits))/std::max(1,std::popcount(bits|pattern.bits));
            scores[pattern.digit]=std::min(scores[pattern.digit],d);
        }
        int digit=0;
        if(scores[0]>.15){
            digit=std::min_element(scores+1,scores+10)-scores;
            double best=scores[digit];scores[digit]=1;
            if(best>.24||*std::min_element(scores+1,scores+10)-best<.06)return -1;
        }
        result=10*result+digit;
    }
    return result>0?result:-1;
}
}
int healthPercent(const Mat& f){
    if(f.empty())return -1;
    auto m=scaled(f);
    // 4:3 HUD is displaced vertically while the bar width stays fixed.
    if(f.rows>f.cols*.63){
        int best=-1,quality=0;
        for(int y=26;y<=47;y++){
            int frame=0,dark=0,greenCount=0,end=0;
            for(int x=100;x<218;x++){
                frame+=peak(m.at<B>(y-4,x))<65||peak(m.at<B>(y+4,x))<65;
                int hits=0;
                for(int dy:{-2,-1,1,2}){
                    B c=m.at<B>(y+dy,x);
                    hits+=c[1]>142&&c[1]>c[2]+26&&c[1]>c[0]+40;
                    dark+=peak(c)<44;
                }
                if(hits>=2){end=x-99;++greenCount;}
            }
            int score=frame+dark/4+greenCount;
            if(frame>=85&&end>=2&&greenCount>=end*.75&&dark+4*end>=335&&score>quality){
                best=cvRound(end*100./118);quality=score;
            }
        }
        if(best>0)return best;
        // A black fill needs the central white HP caption and the wave line.
        // Never interpret an empty screen as defeat.
        for(int y=30;y<=44;y++){
            int ink=0,black=0,wave=0;
            for(int x=101;x<218;x++)for(int dy=-2;dy<=2;dy++){
                B c=m.at<B>(y+dy,x);
                if(x>=144&&x<=175)ink+=low(c)>130;
                else black+=peak(c)<35;
                if(x>=123&&x<=197)wave+=low(m.at<B>(y-10+dy,x))>140;
            }
            if(black>=404&&ink>=6&&ink<125&&wave>=8)return 0;
        }
    }
    int end=0,frame=0,dark=0;
    for(int x=100;x<218;x++){
        frame+=peak(m.at<B>(19,x))<65||peak(m.at<B>(29,x))<65;
        int n=0;
        for(int y:{22,23,27,28}){
            B c=m.at<B>(y,x);
            n+=c[1]>148&&c[1]>c[2]+28&&c[1]>c[0]+45;
            dark+=peak(c)<44;
        }
        if(n>=2)end=x-99;
    }
    if(end<2&&frame>=87&&dark>=360&&f.rows<=f.cols*.63){
        int ink=0;
        for(int y=22;y<=27;y++)for(int x=145;x<=175;x++)ink+=low(m.at<B>(y,x))>145;
        if(ink>=6&&ink<135)return 0;
    }
    if(frame<87||end<2||dark+4*end<360)return shiftedBar(m);
    return std::min(100,cvRound(end*100./118));
}
// The cursor can cover the centre of A. Keep both outer letters mandatory
// and allow missing ink only where a light pointer overlaps the middle.
static bool greenMax(const Mat& region){
    auto letters=mask(region,green);
    auto parts=runs(letters);
    if(parts.size()!=3)return false;
    auto m=parts.front(),a=parts[1],x=parts.back();
    if(m.width<5||m.height<5||x.width<5||x.height<5||
       std::abs(m.y-x.y)>2||std::abs(m.height-x.height)>2||
       std::abs(m.width-x.width)>2||a.width<m.width*.55||a.width>m.width*1.35||
       std::abs(a.y-m.y)>2||a.height<m.height*.75||a.height>m.height*1.25||
       x.br().x-m.x<region.cols*.60||m.height>region.rows*.72)return false;
    constexpr int font[3][5]={{17,27,21,17,17},{14,17,31,17,17},{17,10,4,10,17}};
    for(int k=0;k<3;++k){
        auto r=parts[k];int errors=0,hidden=0,lit=0;
        for(int j=0;j<5;++j)for(int i=0;i<5;++i){
            P p{r.x+(2*i+1)*r.width/10,r.y+(2*j+1)*r.height/10};
            if(k==1&&white(region.at<B>(p))){++hidden;continue;}
            bool on=letters.at<uchar>(p)!=0;
            lit+=on;
            errors+=on!=bool(font[k][j]&(16>>i));
        }
        if(errors>(k==1?5:3)||hidden>13||lit<(k==1?5:7))return false;
    }
    return true;
}
static bool maxLabel(const Mat& region){
    if(greenMax(region))return true;
    auto letters=mask(region,[](B c){return green(c)||white(c)||(c[2]>175&&c[1]>140&&c[0]<80);});
    auto gs=runs(letters);
    if(gs.size()<3||gs.size()>6)return false;
    constexpr int glyph[3][7]={{17,27,21,21,17,17,17},{14,17,17,31,17,17,17},{17,17,10,4,10,17,17}};
    for(int k=0;k<3;k++){
        auto g=gs[k];if(g.height<region.rows*.13||g.width<3)return false;
        int err=0;
        for(int y=0;y<7;y++)for(int x=0;x<5;x++){
            bool lit=letters.at<uchar>(g.y+(2*y+1)*g.height/14,g.x+(2*x+1)*g.width/10)>0;
            err+=lit!=bool(glyph[k][y]&(16>>x));
        }
        if(err>8)return false;
    }
    return true;
}
static Panel readPanel(const Mat& f){
    auto m=scaled(f);Panel p;
    auto bar=[&](int x,int y,int width,int type){
        for(int dy=-1;dy<=1;dy++){
            int n=0;
            for(int k=x;k<x+width;k++){
                B c=m.at<B>(y+dy,k);
                n+=type==1?green(c):type==2?c[0]>125&&c[1]>75&&c[2]<75:type==3?c[2]>135&&std::max(c[0],c[1])<75:low(c)>155;
            }
            if(n>=width*.74)return true;
        }
        return false;
    };
    if(!bar(248,115,60,4))return p;
    for(int y:{119,135})if(!bar(269,y,18,2)||!bar(293,y,18,3))return p;
    p.open=true;
    p.stamp=m(Rect(248,53,56,60)).clone();
    p.name=mask(f(viewport(f,249./320,54./180,51./320,6./180)),white);
    auto level=mask(f(viewport(f,257./320,61./180,38./320,6./180)),white);
    auto parts=runs(level,std::max(1,f.rows/720));
    if(parts.size()==6||parts.size()==7){
        int value=0;
        for(size_t i=4;i+1<parts.size();i++){
            auto glyph=level(parts[i]);
            int digit=readDigit(glyph,6,76);
            // The level label uses a narrow pixel font. Read a centred stem with a full baseline.
            if(digit<0&&glyph.rows>=7&&glyph.cols>=3&&glyph.cols<glyph.rows*.8){
                int width=glyph.cols,mid=glyph.rows/2;
                if(cv::countNonZero(glyph.row(mid))<=width*.5&&
                   cv::countNonZero(glyph.row(glyph.rows-2))>=width*.8&&
                   cv::countNonZero(glyph.col(width/2))>=glyph.rows*.75)digit=1;
            }
            if(digit<0){value=-1;break;}
            value=value*10+digit;
        }
        if(value>0)p.level=value;
    }
    p.maximum=maxLabel(f(viewport(f,244./320,121./180,18./320,12./180)));
    if(p.maximum)return p;
    if(!bar(244,119,18,1)||!bar(244,135,18,1))return p;
    p.upgradeRim=true;
    auto region=f(viewport(f,244./320,121./180,18./320,12./180));
    // The price is smaller and dimmer than the button border. Recover antialiased strokes.
    for(int pass=0;pass<3;++pass){
        auto ink=mask(region,[pass](B c){
            if(!pass)return c[1]>114&&c[1]>2*std::max(c[0],c[2]);
            return c[1]>(pass==1?75:52)&&c[1]>std::max(c[0],c[2])+(pass==1?38:24);
        });
        // At some scales the top/bottom border connects all digit columns.
        int trim=ink.rows/5;
        ink.rowRange(0,trim).setTo(0);
        ink.rowRange(ink.rows-trim,ink.rows).setTo(0);
        auto gs=runs(ink);
        std::erase_if(gs,[&](Rect r){return r.height>ink.rows*.85&&(r.x<ink.cols*.09||r.br().x>ink.cols*.91);});
        if(gs.size()<3||gs.size()>8)continue;
        int h=0;for(size_t i=1;i<gs.size();i++)h=std::max(h,gs[i].height);
        if(h<5||gs[0].height<(pass?1.:1.09)*h||gs[0].height>2*h||gs[1].x-gs[0].br().x+1<h*.38)continue;
        if(h>ink.rows*.67)continue;
        if(std::any_of(gs.begin()+1,gs.end(),[&](Rect r){return r.height<h*.72;}))continue;
        if(pass&&gs[1].x-gs[0].br().x<h*.65)continue;
        p.maximum=false;p.offer=true;p.price=upgradePrice(ink,gs);
        if(p.price>0)break;
    }
    return p;
}
// Small clients can dock the stats on the left. The price wraps below
// the currency symbol. Require both neighbouring buttons and the stats frame.
// The small docked panel uses a wide pixel font. Read the green row
// separately from the mixed-colour full-size font and the overlapping speed icon.
static bool compactMax(const Mat& ink){
    auto gs=runs(ink);
    if(gs.size()!=3)return false;
    for(auto g:gs)if(g.width<10||g.width>18||g.height<7||g.height>14||
        std::abs(g.y-gs[0].y)>2)return false;
    auto lit=[&](int i,int x,int y){
        auto r=gs[i];
        return ink.at<uchar>(r.y+cvRound(y*(r.height-1)/8.),r.x+cvRound(x*(r.width-1)/8.))!=0;
    };
    int score=0;
    for(int x:{1,7}){
        score+=lit(0,x,1)+lit(0,x,7)+lit(1,x,7)+lit(2,x,0)+lit(2,x,8);
        score+=!lit(2,x,4);
    }
    return score>=10&&lit(0,4,4)&&!lit(0,4,7)&&lit(1,4,0)&&!lit(1,4,7)&&
        lit(2,4,4)&&!lit(2,4,0)&&!lit(2,4,8);
}
// Compact panels use a different font. Compare the green intensity before
// binarisation loses the middle strokes. Each glyph is a 7x7, 4-bit prototype.
static int compactDigits(const Mat& row,const vector<Rect>& parts){
    struct Glyph{int n;const char* pixels;};
    static constexpr Glyph fonts[]={
        {0,"1379951367776458634877a612997a623996a988a8258a963"},
        {0,"248a73146777637842586993159799315978a88996369a852"},
        {1,"9bba7417acc85237bc85216ac85227ac8527acdb969bbcb98"},
        {3,"89aa9756789987247888714799751245567577777789aa974"},
        {5,"7baaa989cb98869ba87527aa98633455566467777669aa963"},
        {7,"69aaaa65678aa712368740137631148631016c510015a4100"},
        {0,"03aed5025677637c502aa7c502aa7c502aa6b978b915bed72"},
        {0,"15bfb51ac868d8aa404c8aa404c86754585149c9410145410"},
        {0,"28cfd61fb767cdf9302adf9302ad975447816acb510245420"},
        {0,"15ceb203677752ba204b8ba204b8ba204b89b879b727deb41"},
        {0,"04afd6124788539b5029b9b5029b9b5029b8c967ba36bed83"},
        {1,"7eff60037df60000ae60000ae60000ae60037dfa637efffc7"},
        {1,"7ceec7036acc70006ab70005ab70006ab70259cda66beffee"},
        {2,"5bffe7124555530136687248ba515a955436ceccc92455554"},
        {3,"7deed6236777a70146786028cb40013447636777867deed61"},
        {3,"cfffb316777896025569715dda2002555754666796beeeb41"},
        {5,"bfeeed7bc87763bc865109ccc92034445855777785aeeeb31"},
        {5,"9fffffc9d977769d754207dddb51355557636666888eeeb72"},
        {7,"aeeefe857779c800047850119920049631015d510015d5100"}
    };
    if(parts.size()<3||parts.size()>5)return -1;
    int amount=0;
    for(auto g:parts){
        if(g.height<5||g.height>9||g.width<5||g.width>11)return -1;
        Mat sample;cv::resize(row(g),sample,{7,7},0,0,cv::INTER_AREA);
        int score[10];std::fill_n(score,10,99999);
        for(auto pattern:fonts){
            int sum=0;
            for(int j=0;j<49;j++){
                char ch=pattern.pixels[j];
                int diff=(ch<='9'?ch-'0':ch-'a'+10)-int(sample.at<B>(j/7,j%7)[1]/16);
                sum+=diff*diff;
            }
            score[pattern.n]=std::min(score[pattern.n],sum);
        }
        int digit=int(std::min_element(score,score+10)-score),best=score[digit];
        score[digit]=99999;
        if(best>230||*std::min_element(score,score+10)<best+100||(!amount&&!digit))return -1;
        amount=amount*10+digit;
    }
    return amount;
}
static Panel docked(const Mat& f){
    auto m=scaled(f,960,540);
    for(int left:{0,706,714})for(int y=330;y<=390;y++){
        auto row=m.ptr<B>(y)+left;
        if(!white(row[45])||!white(row[190]))continue;
        int line=0;
        for(int x=36;x<212;x+=2)line+=white(row[x]);
        if(line<79)continue;
        auto bar=[&](int x,int dy,int channel){
            for(int j=-3;j<=3;j++){
                int n=0;
                for(int i=x;i<x+54;i++){
                    B c=m.at<B>(y+dy+j,left+i);
                    n+=channel==0?c[0]>128&&c[1]>75&&c[2]<80:
                       channel==2?c[2]>125&&std::max(c[0],c[1])<80:green(c);
                }
                if(n>=45)return true;
            }
            return false;
        };
        if(!bar(99,13,0)||!bar(99,58,0)||!bar(174,13,2)||!bar(174,58,2))continue;
        Panel p;p.open=true;
        p.buy={(left+51)/3,cvRound((y+35)/3.)};
        p.dismiss={cvRound((left+219)/3.),cvRound((y-176)/3.)};
        p.stamp=m(Rect(left+39,y-174,161,165)).clone();
        p.name=mask(m(Rect(left+40,y-172,161,17)),white);
        // The speed control overlaps the lower left corner on 4:3.
        int rim=0,side=0;
        for(int dy=55;dy<=62;dy++){
            int n=0;
            for(int x=57;x<80;x++)n+=green(m.at<B>(y+dy,left+x));
            rim=std::max(rim,n);
        }
        for(int dy=19;dy<54;dy++){
            bool hit=false;
            for(int x=79;x<=86;x++)hit|=green(m.at<B>(y+dy,left+x));
            side+=hit;
        }
        if(!bar(24,13,1)||rim<17||side<28)return p;
        p.upgradeRim=true;
        auto ink=mask(m(Rect(left+25,y+18,54,36)),[](B c){return c[1]>72&&c[1]>std::max(c[0],c[2])+39;});
        p.maximum=maxLabel(m(Rect(left+25,y+18,54,36)))||compactMax(ink);
        if(p.maximum)return p;
        // Sample only the price strip with linear interpolation. Nearest-neighbour
        // downscaling can drop a stroke (e.g. the right edge of a 3).
        if(f.cols!=960||f.rows!=540){
            Mat strip(36,54,CV_8UC4),mx(36,54,CV_32F),my(36,54,CV_32F);
            for(int j=0;j<36;++j)for(int i=0;i<54;++i){
                mx.at<float>(j,i)=(left+25+i+.5f)*f.cols/960-.5f;
                my.at<float>(j,i)=(y+18+j+.5f)*f.rows/540-.5f;
            }
            cv::remap(f,strip,mx,my,cv::INTER_LINEAR);
            int quote=0,agree=0;
            for(int t:{68,76,84,92,100,108,116,124}){
                Mat binary=mask(strip,[t](B c){return c[1]>t&&c[1]>std::max(c[0],c[2])+39;});
                Mat transposed;cv::transpose(binary,transposed);
                auto bands=runs(transposed,1);
                if(bands.size()!=2||bands[1].x<15||bands[0].width<5||bands[0].height>17||
                   std::abs(bands[0].y+bands[0].height/2-27)>5)continue;
                auto row=strip.rowRange(bands[1].x,bands[1].br().x);
                auto parts=runs(binary.rowRange(bands[1].x,bands[1].br().x));
                int number=compactDigits(row,parts);
                if(number<=0)continue;
                if(quote&&number!=quote)return p;
                quote=number;++agree;
            }
            if(agree>=2){p.offer=true;p.price=quote;return p;}
        }
        Mat trans;cv::transpose(ink,trans);
        auto rows=runs(trans,1);
        if(rows.size()!=2)return p;
        auto sign=rows[0],line2=rows[1];
        if(sign.width<5||line2.width<4||sign.height>17||std::abs(sign.y+sign.height/2-27)>5)return p;
        auto digitsLine=ink.rowRange(line2.x,line2.br().x);
        auto gs=runs(digitsLine);
        if(gs.size()<2||gs.size()>6)return p;
        for(auto g:gs)if(g.height<line2.width*.65)return p;
        p.offer=true;
        auto greenRow=m(Rect(left+25,y+18+line2.x,54,line2.width));
        int compact=compactDigits(greenRow,gs);
        if(compact>0){
            auto confirm=runs(mask(greenRow,[](B c){return c[1]>80&&c[1]>std::max(c[0],c[2])+39;}));
            if(compact==compactDigits(greenRow,confirm)){p.price=compact;return p;}
        }
        gs.insert(gs.begin(),Rect{});
        int best=-1,votes=0;
        for(int t:{72,90,110,128}){
            auto digits=mask(m(Rect(left+25,y+18+line2.x,54,line2.width)),[t](B c){
                return c[1]>t&&c[1]>std::max(c[0],c[2])+39;
            });
            auto parts=runs(digits);
            if(parts.size()+1!=gs.size())continue;
            parts.insert(parts.begin(),Rect{});
            int price=upgradePrice(digits,parts,true);
            if(price<=0)continue;
            if(price!=best){
                if(votes>0){best=-1;votes=0;break;}
                best=price;
            }
            votes++;
        }
        p.price=votes>=2?best:-1;
        // Thin strokes on small panels can disappear at 110 and above.
        // Count only complete readings with the original number of glyphs.
        if(p.price<0){
            int weak=-1,agree=0;
            for(int t:{63,69,76,82,88,96,102,110,118,128}){
                auto digits=mask(m(Rect(left+25,y+18+line2.x,54,line2.width)),[t](B c){
                    return c[1]>t&&c[1]>std::max(c[0],c[2])+39;
                });
                auto parts=runs(digits);
                if(parts.size()+1!=gs.size())continue;
                parts.insert(parts.begin(),Rect{});
                int value=upgradePrice(digits,parts,true);
                if(value<=0||std::to_string(value).size()+1!=gs.size())continue;
                if(agree&&value!=weak){agree=0;break;}
                weak=value;++agree;
            }
            if(agree>=4)p.price=weak;
        }

        return p;
    }
    return {};
}
// On a docked card the currency sign occupies its own row. Never guess
// a numeric value here. The blue and red neighbours are checked by docked().
// Both panel readers require the white stats divider and the blue and red
// neighbours. Check the green button independently of numeral segmentation.
bool upgradeSurface(const Mat& frame,const Panel& p){
    if(frame.empty()||!p.open||p.maximum||!p.upgradeRim||p.name.empty()||
       cv::countNonZero(p.name)<12||p.stamp.empty())return false;
    Mat region;
    if(p.buy.x){
        if(!p.dismiss.x||p.buy.y<120||p.buy.y>143||
           (p.buy.x!=17&&p.buy.x!=252&&p.buy.x!=255))return false;
        region=scaled(frame,960,540)(Rect(3*p.buy.x-26,3*p.buy.y-17,54,36));
    }else{
        Mat area=panelArea(frame,p);
        region=area(viewport(area,244./320,121./180,18./320,12./180));
    }
    if(region.empty()||maxLabel(region))return false;
    auto ink=mask(region,[](B c){return c[1]>66&&c[1]>std::max(c[0],c[2])+32;});
    if(p.buy.x&&compactMax(ink))return false;
    // Ignore border bleed. Even fused or partly clipped digits have ink.
    auto inner=ink(viewport(ink,.07,.12,.86,.76));
    int n=cv::countNonZero(inner);
    return n>=std::max(5,int(inner.total()/100))&&n<int(inner.total()*.85);
}
bool compactOffer(const Mat& frame,const Panel& p){
    if(frame.empty()||!p.open||!p.offer||p.maximum||p.name.empty()||
       cv::countNonZero(p.name)<12||!p.dismiss.x||p.buy.y<120||p.buy.y>143||
       !(p.buy.x==17||p.buy.x==252||p.buy.x==255))return false;
    auto image=scaled(frame,960,540);
    auto region=image(Rect(3*p.buy.x-26,3*p.buy.y-17,54,36));
    if(maxLabel(region))return false;
    auto binary=mask(region,[](B c){return c[1]>72&&c[1]>std::max(c[0],c[2])+39;});
    Mat trans;cv::transpose(binary,trans);
    auto bands=runs(trans,1);
    if(bands.size()!=2||bands[0].width<5||bands[0].width>17||bands[0].height>17||
       std::abs(bands[0].y+bands[0].height/2-27)>5||bands[1].x<16||
       bands[1].width<5||bands[1].height<20)return false;
    auto glyphs=runs(binary.rowRange(bands[1].x,bands[1].br().x));
    return glyphs.size()>=2&&glyphs.size()<=6;
}
UpgradeStats readStats(const Mat& frame,const Panel& p){
    if(!p.open||p.maximum||frame.empty())return {};
    Mat area=panelArea(frame,p);
    Mat roi=p.buy.x?p.stamp:area(viewport(area,.769,.388,.195,.177));
    if(roi.empty())return {};
    UpgradeStats out;
    for(int channel=0;channel<3;channel++){
        Mat ink=mask(roi,[&](B c){
            if(channel==0)return c[2]>125&&c[0]<55&&c[1]<55;
            if(channel==1)return c[0]>125&&c[1]>68&&c[2]<55;
            return c[0]>100&&c[0]>c[1]+12&&c[1]>c[2]+10&&c[2]>70;
        });
        Mat rows;cv::transpose(ink,rows);
        vector<Rect> glyphs;
        int n=0;
        for(auto row:runs(rows)){
            if(row.width<std::max(4,roi.rows/28))continue;
            if(++n>2)return {};
            auto gs=runs(ink.rowRange(row.x,row.br().x));
            for(auto r:gs){r.y+=row.x;glyphs.push_back(r);}
        }
        // DAMAGE:, RANGE:, COOLDOWN: in the English pixel HUD. Require
        // an actual colon and the short dash + arrow before the new value.
        int first=channel==0?7:channel==1?6:9;
        if(int(glyphs.size())<first+4)return {};
        int height=glyphs[0].height;
        if(height<6||glyphs[first-1].width>height*.55)return {};
        int arrow=-1;
        for(int i=first+1;i+2<int(glyphs.size());i++){
            auto r=glyphs[i],next=glyphs[i+1];
            if(r.height<height*.46&&r.width>height*.4&&next.height>height*.75&&
               r.y<next.y+height*.68&&r.y>next.y+height*.18){arrow=i;break;}
        }
        if(arrow<0)return {};
        auto value=[&](int a,int b){
            double x=0,divisor=1;bool dot=false;
            for(int i=a;i<b;i++){
                auto r=glyphs[i];
                if(r.height<height*.45&&r.width<height*.5&&i>a&&i+1<b&&!dot){
                    dot=true;continue;
                }
                if(r.height<height*.65)return -1.;
                auto glyph=ink(r);
                int digit=readDigit(glyph,7,69);
                if(digit<0&&r.width>=6&&r.height>=8){
                    // The stat font has different 5/8 shapes from the money font.
                    string bits;
                    for(int j=0;j<5;j++)for(int k=0;k<4;k++)
                        bits+=glyph.at<uchar>((2*j+1)*r.height/10,(2*k+1)*r.width/8)?'#':'.';
                    if(bits=="####" "#..." "###." "...#" "###.")digit=5;
                    if(bits==".##." "#..#" ".##." "#..#" ".##.")digit=8;
                }
                if(digit<0)return -1.;
                x=x*10+digit;if(dot)divisor*=10;
            }
            return x/divisor;
        };
        auto attr=channel==0?&Stats::damage:channel==1?&Stats::range:&Stats::cooldown;
        out.current.*attr=value(first,arrow);
        out.next.*attr=value(arrow+2,int(glyphs.size()));
    }
    return out.valid()?out:UpgradeStats{};
}
Panel panel(const Mat& f){
    if(f.empty())return {};
    int h=cvRound(f.cols*9./16);
    if(f.rows>h+3){
        auto side=docked(f);
        if(side.open&&(side.offer||side.maximum||side.upgradeRim))return side;
        // Locate the blue targeting border and red sell border together.
        // On tall clients the HUD remains proportional to the client width.
        int gap=f.rows-h;
        auto at=[&](int top){
            auto p=readPanel(f.rowRange(top,top+h));
            p.top=top;p.height=h;return p;
        };
        for(int top:{gap/2,gap/2+16,0,gap}){
            if(top>gap)continue;
            auto p=at(top);if(p.open)return p;
        }
        for(int top=0;top<=gap;top++){
            auto row=f.ptr<B>(top+cvRound(h*119./180));
            int pairs=0;
            for(int x=270;x<286;x+=2){
                auto blue=row[x*f.cols/320],red=row[(x+24)*f.cols/320];
                pairs+=blue[0]>125&&blue[1]>75&&blue[2]<75&&red[2]>135&&std::max(red[0],red[1])<75;
            }
            if(pairs>=6){auto p=at(top);if(p.open)return p;}
        }
    }
    auto normal=readPanel(f);
    if(normal.open)return normal;
    return docked(f);
}
int waveNumber(const Mat& f){
    if(f.empty()||f.cols<500)return -1;
    auto band=viewport(f,.455,.045,.157,.126);
    auto ink=mask(f(band),white);Mat rows;cv::transpose(ink,rows);
    for(auto line:runs(rows)){
        int h=line.width;if(h<6||h<f.rows*.009||h>f.rows*.045)continue;
        auto m=ink.rowRange(line.x,line.br().x);
        auto glyphs=runs(m);
        for(int i=1;i+1<int(glyphs.size());++i){
            auto slash=glyphs[i];
            if(slash.x+band.x<f.cols*.49||slash.x+band.x>f.cols*.57||slash.height<h*.8||slash.width<.6*h||slash.width>1.65*h)continue;
            int diag=0,total=0;
            for(int y=0;y<slash.height;y++)for(int x=0;x<slash.width;x++)
                if(m.at<uchar>(y+slash.y,x+slash.x)){
                    ++total;diag+=std::abs((x+.5)/slash.width+(y+.5)/slash.height-1)<.23;
                }
            if(total<4||diag<total*.89||total>.38*slash.area())continue;
            int j=i-1;
            while(j>0&&glyphs[j].x-glyphs[j-1].br().x<h*.42)--j;
            if(i-j>3||slash.x-glyphs[i-1].br().x>h*.5)continue;
            int value=0;
            for(;j<i;j++){
                if(glyphs[j].height<.72*h){value=-1;break;}
                int d=readDigit(m(glyphs[j]),5,76);
                if(d<0){value=-1;break;}
                value=value*10+d;
            }
            if(value>=0)return value;
        }
    }
    return -1;
}
int speed(const Mat& f){
    Mat roi=f(viewport(f,.0126,.7635,.046,.053));
    if(f.rows>f.cols*.63){
        int h=cvRound(f.cols*9./16);
        roi=f(Rect(cvRound(.0126*f.cols),f.rows-cvRound(.304*h),cvRound(.046*f.cols),cvRound(.053*h)));
    }
    if(cv::countNonZero(mask(roi,[](B c){return peak(c)<65;}))<roi.total()*.43)return 0;
    auto gold=mask(roi,[](B c){return c[2]>155&&c[1]>113&&c[0]<88&&c[2]>=c[1];});
    if(cv::countNonZero(gold)>roi.total()*.025&&bounds(gold).width>roi.cols*.36)return 2;
    auto ink=mask(roi,white);auto gs=runs(ink);
    // The active 1.5x label can also be white, including during hover.
    std::erase_if(gs,[&](Rect r){return r.width<roi.cols*.025;});
    if(gs.size()>=3&&gs.size()<=4&&bounds(ink).width>roi.cols*.62&&
       gs.front().width>=std::max(2,cvRound(roi.cols*.09))&&gs.back().width>=roi.cols*.13&&
       cv::countNonZero(ink)>roi.total()*.025)return 2;
    if(gs.size()!=2||gs[0].width<roi.cols*.11||gs[1].width<roi.cols*.13||gs[1].width>.34*roi.cols)return 0;
    return readDigit(ink(gs[0]),5,72)==1?1:0;
}
namespace {
// Measure horizontal spacing and vertical scale independently (windowed, wide and cropped clients).
int ballotLayout(const Mat& frame,bool partial){
    auto f=scaled(frame);
    auto darkSides=[&](int cx,int s,int h){
        int good=0;
        for(int sign:{-1,1}){
            int best=0;
            for(double scale:{.58,.69,.76}){
                int x=cx+sign*cvRound(s*scale),n=0;
                for(int y=90-h;y<=90+h;y+=2)n+=peak(f.at<B>(y,x))<40;
                best=std::max(best,n);
            }
            good+=best>=h*.75;
        }
        return good==2;
    };
    int best=0,quality=-10000;
    for(int s=24;s<=84;s+=2){
        if(!darkSides(160-s,s,16)||!darkSides(160+s,s,16))continue;
        for(int h=19;h<=75;h+=2){
            if(h<s*.44||h>s*1.6)continue;
            int y=90-cvRound(.82*h);
            int header=0;
            for(int j=std::max(0,90-h-23);j<90-h;j+=2)
                for(int x=160-s-6;x<=166+s;x+=2)header+=low(f.at<B>(j,x))>150;
            if(header<9)continue;
            int score=0,found=0;
            for(int side:{-1,1}){
                int x=160+side*s;
                if(!darkSides(x,s,h-5))break;
                int count=0,xsum=0,ysum=0,caption=0;
                for(int i=x-s/2;i<=x+s/2;i++)for(int j=y-6;j<=y+6;j++){
                    auto c=f.at<B>(j,i);
                    if(side==1?(c[1]>114&&c[1]>std::max(c[0],c[2])*1.38):(c[2]>70&&c[2]>std::max(c[0],c[1])*1.48)){
                        count++;xsum+=i-x;ysum+=j-y;
                    }
                }
                if(count<s*.65||std::abs(xsum)>count*s*.3)break;
                for(int j=90+h/4;j<=90+h;j++)for(int i=x-s/2;i<=x+s/2;i++)caption+=low(f.at<B>(j,i))>144;
                if(!partial&&caption<std::max(14,s/2))break;
                score+=std::min(count,2*s)-12*std::abs(xsum)/count-8*std::abs(ysum)/count;
                found++;
            }
            if(found==2&&score>quality){quality=score;best=s;}
        }
    }
    return best;
}
}
int vote(const Mat& frame){
    int dx=ballotLayout(frame,false);
    return dx&&lobby::popup(frame).x?0:dx;
}
bool voting(const Mat& frame){
    if(lobby::popup(frame).x)return false;
    if(ballotLayout(frame,true))return true;
    auto f=scaled(frame);
    // During fade-in the black cards can cover the board before the colour captions arrive.
    int head=0;
    for(int y=5;y<63;y+=2)for(int x=98;x<223;x+=2)head+=low(f.at<B>(y,x))>154;
    if(head<14)return false;
    for(int s=26;s<=80;s+=3){
        int good=0;
        for(int side:{-1,1})for(double edge:{.34,1.66}){
            int n=0;
            for(int y=72;y<=108;y+=2)n+=peak(f.at<B>(y,160+side*cvRound(s*edge)))<29;
            good+=n>=16;
        }
        if(good==4){
            int gap=0;
            for(int y=70;y<=110;y+=2)for(int x=156;x<=164;x+=2)gap+=peak(f.at<B>(y,x))>36;
            if(gap>25)return true;
        }
    }
    return false;
}
namespace {
bool label(const Mat& ink,const Mask& target){
    auto r=bounds(ink);
    if(r.width<ink.cols*.55||r.height<ink.rows*.26||r.area()<64)return false;
    int cells[384]={};
    for(int y=0;y<r.height;y++)for(int x=0;x<r.width;x++)
        if(ink.at<uchar>(y+r.y,x+r.x))cells[y*6/r.height*64+x*64/r.width]++;
    Mask sum{};
    for(int i=0;i<384;i++)if(cells[i]>=.35*r.area()/384)sum[i/64]|=1ULL<<(i%64);
    return cost(sum,target)<80;
}
}
EndScreen outcome(const Mat& f){
    EndScreen end;
    const auto bannerArea=viewport(f,.26,.026,.48,.343);
    bool redTitle=false,goldTitle=false;
    for(auto result:{Outcome::win,Outcome::loss}){
        auto ink=mask(f(bannerArea),[&](B c){return result==Outcome::win?
            c[2]>=200&&c[1]>130&&c[1]<230&&c[0]<100:c[2]>155&&std::max(c[1],c[0])<75;});
        Mat rows;cv::transpose(ink,rows);
        for(auto row:runs(rows,2)){
            if(row.width<f.rows*.012||row.width>f.rows*.125)continue;
            for(double scale:{1.,.72,.5,.36,.25}){
                int dx=int((1-scale)*.5*ink.cols);
                auto m=ink(Rect(dx,row.x,ink.cols-2*dx,row.width));
                auto r=bounds(m);
                if(std::abs(r.x+r.br().x-m.cols)>.06*f.cols)continue;
                // Localized headings have different lengths and letter shapes.
                // Colour alone never enables replay. Validate the rest of the dialog below.
                if(scale==1.&&r.width>f.cols*.075&&r.width>r.height*2.3&&
                   cv::countNonZero(m(r))>r.area()*.11&&cv::countNonZero(m(r))<r.area()*.85){
                    if(result==Outcome::win)goldTitle=true;else redTitle=true;
                }
                if(r.width<r.height*5)continue;
                if(label(m,result==Outcome::win?bannerWIN:bannerLOSS)){
                    if(end.state!=Outcome::unknown&&end.state!=result)return {};
                    end.state=result;break;
                }
            }
        }
    }
    if(end.state==Outcome::unknown&&redTitle==goldTitle)return {};
    int left=f.cols/8,upper=f.rows/2;
    Mat roi=f(Rect(left,upper,f.cols-2*left,f.rows-upper));
    Mat yes=mask(roi,[](B c){return c[1]>75&&c[1]>1.65*std::max(c[0],c[2]);});
    Mat no=mask(roi,[](B c){return c[2]>=90&&c[2]>2*std::max(c[0],c[1]);});
    for(int y=0;y<roi.rows;y++){
        if(cv::countNonZero(no.row(y))<f.cols*.047)continue;
        for(auto bar:runs(no.row(y))){
            int w=bar.width,x=bar.x-cvRound(1.3*w),h=cvRound(.288*w);
            if(w<f.cols*.047||w>.28*f.cols||x<0||y+h>=roi.rows||std::abs(bar.x+x+w-roi.cols)>.18*w)continue;
            auto edge=[&](const Mat& m,int l,int t){
                for(int j=std::max(0,t-w/15-1);j<=std::min(m.rows-1,t+w/15+1);j++)
                    if(cv::countNonZero(m.row(j).colRange(l,l+w))>.77*w)return true;
                return false;
            };
            if(!edge(no,bar.x,y+h)||!edge(yes,x,y)||!edge(yes,x,y+h))continue;
            bool caption=cv::countNonZero(yes(Rect(x+w/3,y+h/4,w/3,h/2)))>=w*.15;
            if(!caption&&end.state!=Outcome::unknown)continue;
            Rect msg(roi.cols/2-cvRound(.85*w),y-cvRound(.59*w),cvRound(1.7*w),cvRound(.26*w));
            bool prompt=msg.y>=0&&msg.x>=0&&msg.br().x<=roi.cols&&label(mask(roi(msg),white),bannerAGAIN);
            // Endless reward animations can shift Play Again independently of both buttons.
            if(!prompt&&y>=cvRound(.60*w)&&w>=36&&w<=f.cols*.14){
                // Small windows wrap the red caption. Verify the prompt line,
                // both symmetric borders and the centred green label.
                auto title=mask(roi(Rect(roi.cols/2-w,y-cvRound(.60*w),2*w,cvRound(.30*w))),white);
                auto text=bounds(title);
                auto glyph=yes(Rect(x+w/4,y+h/5,w/2,3*h/5));
                auto r=bounds(glyph);
                prompt=text.width>1.45*w&&text.height>.06*w&&text.height<.21*w&&
                    std::abs(text.x+text.br().x-2*w)<.10*w&&r.width>.22*w&&r.width<.43*w&&
                    std::abs(r.x+r.br().x-glyph.cols)<.1*w&&cv::countNonZero(glyph)>w*.55;
            }
            if(end.state==Outcome::unknown){
                // Localized or scaled title. Require the reward panel, prompt and
                // two framed buttons. A red title by itself never triggers input.
                int cy=upper+y,mid=f.cols/2;
                if(w<36||w>f.cols*.145||cy<2.5*w||y<.61*w)continue;
                int span=cvRound(1.9*w);
                auto line=bounds(mask(roi(Rect(roi.cols/2-span,y-cvRound(.61*w),
                    2*span,cvRound(.39*w))),white));
                if(line.width<.75*w||line.height<.045*w||line.height>.34*w||
                    std::abs(line.x+line.br().x-2*span)>.22*w)continue;
                auto word=bounds(yes(Rect(x+w/5,y+h/5,3*w/5,3*h/5)));
                if(caption&&(word.width<.08*w||word.width>.57*w||std::abs(word.x+word.br().x-w*.6)>.12*w))continue;
                // Exclude the frame itself. There must be a label on the red button too.
                auto redWord=mask(roi(Rect(bar.x+w/6,y+h/5,2*w/3,3*h/5)),[](B c){
                    return c[2]>=42&&c[2]>1.45*c[1]&&c[2]>.85*c[0];
                });
                auto redBox=bounds(redWord);
                if(cv::countNonZero(redWord)<w*.18||redBox.width<.08*w||
                   std::abs(redBox.x+redBox.br().x-redWord.cols)>.26*w)continue;
                int neutral=0;
                for(int sign:{-1,1})for(int k=0;k<8;k++){
                    B c=f.at<B>(cy-cvRound((.86+k*.175)*w),mid+sign*w);
                    neutral+=peak(c)>=16&&peak(c)<59&&peak(c)-low(c)<7;
                }
                if(neutral<14)continue;
                end.state=goldTitle?Outcome::win:Outcome::loss;
                if(!caption)return end; // hover may hide text, never start a click here
                prompt=true;
            }
            if(!prompt){
                constexpr Mask yesText={0x640603066f83f181ULL,0x3018783f01806030ULL,0xe3f0188003018000ULL,0x7e3f0187ULL,0x0ULL,0x0ULL};
                auto glyph=yes(Rect(x+w/4,y+h/5,w/2,3*h/5));
                auto r=bounds(glyph);
                if(r.width<.19*w||r.width>.41*w||std::abs(r.x+r.br().x-glyph.cols)>.09*w||
                   cost(shape(glyph,28,8),yesText)>55)continue;
            }
            end.yes={cvRound((left+x+w*.5)*320/f.cols),cvRound((upper+y+h*.5)*180/f.rows)};
            return end;
        }
    }
    return end;
}
static P menuPanel(const Mat& f,int world,int level){
    if(world<1||world>2||level<1||level>6)return {};
    auto mark=[&](int x,int y){
        B c=f.at<B>(y*f.rows/720,x*f.cols/1280);
        return c[1]>=125&&c[1]>std::max(c[2],c[0])*1.55?2:int(low(c)>145);
    };
    int head=0;
    for(int y=166;y<197;y+=3)for(int x=510;x<768;x+=4)head+=mark(x,y)==1;
    if(head<44)return {};
    struct Edge{int y,b,color;};
    auto edges=[&](int x,int r,int t,int b){
        vector<Edge> v;
        for(int y=t;y<b;y++){
            int n[3]={};for(int i=x;i<r;i+=5)n[mark(i,y)]++;
            if(std::max(n[1],n[2])<.76*((r-x+4)/5))continue;
            if(v.size()&&v.back().b==y-1)v.back().b=y;
            else v.push_back({y,y,n[2]>n[1]?2:1});
        }
        return v;
    };
    P game;
    for(int x:{596,669}){
        auto bars=edges(x-26,x+26,205,315);
        if(bars.size()!=2||bars[1].b-bars[0].y<55||bars[1].b-bars[0].y>79||bars[0].color!=bars[1].color)return {};
        int mid=(bars[0].y+bars[1].b)/2,ink=0;
        for(int j=mid-14;j<=mid+14;j+=2)for(int i=x-14;i<=x+14;i+=2)ink+=mark(i,j)>0;
        if(ink<16)return {};
        if(x==(world==1?596:669)&&bars[0].color==1)game={x/4,mid/4};
    }
    if(game.x)return game;
    // At 800px the one-pixel row outlines are blended with black. Inspect
    // both edges of the requested row, never renumbering around locked rows.
    auto stripe=[&](int expected){
        int best=0,color=0;
        for(int y=expected-3;y<=expected+3;y++){
            int count[4]={};
            for(int x=854;x<1002;x+=3){
                B c=f.at<B>(y*f.rows/720,x*f.cols/1280);
                if(c[2]>45&&c[2]>1.6*std::max(c[0],c[1]))++count[3];
                else if(c[1]>45&&c[1]>1.6*std::max(c[0],c[2]))++count[2];
                else if(low(c)>57&&peak(c)-low(c)<32)++count[1];
            }
            for(int k=1;k<=3;k++)if(count[k]>best){best=count[k];color=k;}
        }
        return best>=37?color:0;
    };
    int shift=cvRound((level-1)*28.8);
    int status=stripe(230+shift);
    if(!status||status==3||stripe(253+shift)!=status)return {};
    int label=0;
    for(int y=235+shift;y<=248+shift;y+=2)for(int x=875;x<980;x+=2)
        label+=mark(x,y)!=0;
    if(label<5)return {};
    if(status==1)return {232,cvRound((242+shift)/4.)};
    auto v=edges(879,974,453,539);
    if(v.size()!=2||v[0].color!=2||v[1].color!=2||v[1].b-v[0].y<34||v[1].b-v[0].y>55)return {};
    int ink=0;
    for(int y=v[0].y+10;y<v[1].b-7;y+=2)for(int x=886;x<970;x+=3)ink+=mark(x,y)==2;
    return ink>=18?P(232,(v[0].y+v[1].b)/8):P{};
}
P menu(const Mat& f,int world,int level){
    if(f.empty())return {};
    // The chooser scales with width in tiled windows. Locate the first
    // button border and validate both buttons and heading in panel space.
    int h=cvRound(f.cols*9./16);
    if(h>=f.rows-3||h<300)return menuPanel(f,world,level);
    int top=(f.rows-h)/2;
    int expected=226*h/720;
    for(int y=std::max(expected,top+expected-40);y<=std::min(f.rows-h+expected,top+expected+40);++y){
        int count=0;
        for(int x=571;x<=621;x+=5){
            B c=f.at<B>(y,x*f.cols/1280);
            count+=low(c)>145||(c[1]>=125&&c[1]>std::max(c[2],c[0])*1.55);
        }
        if(count<9)continue;
        int offset=y-expected;
        auto button=menuPanel(f.rowRange(offset,offset+h),world,level);
        if(button.x)return {button.x,cvRound((180.*offset+button.y*h)/f.rows)};
    }
    return {};
}
bool preview(const Mat& before,const Mat& after,P q){
    if(q.x<7||q.x>312||q.y<10||q.y>155)return false;
    auto a=scaled(before),b=scaled(after);
    int body=0,feet=0,rows=0,red=0;
    for(int y=-9;y<=2;y++){
        int n=0;
        for(int x=-6;x<=6;x++){
            B c=b.at<B>(q+P(x,y)),old=a.at<B>(q+P(x,y));
            red+=std::abs(x)<=3&&c[2]>100&&std::max(c[0],c[1])<.28*c[2]&&old[2]<.7*c[2];
            if(c[1]>=70&&std::max(c[0],c[2])<.39*c[1]&&c[1]>old[1]+30){
                n++;body+=y<-2;feet+=y>=-2&&y<=1&&std::abs(x)<=4;
            }
        }
        rows+=n>0;
    }
    if(red>=5||before.size()!=after.size())return false;
    bool coarse=rows>=4&&body>=5&&(feet>=2||body>=20);
    // Inspect the native patch too. Thin distant models can fall between samples.
    int u=std::clamp(after.rows/180,2,12);
    int cx=cvRound(q.x*after.cols/320.),cy=cvRound(q.y*after.rows/180.);
    if(cx<3*u||cx+3*u>=after.cols||cy<6*u||cy+u>=after.rows)return coarse;
    int hits=0,lines=0,center=0,invalid=0;
    for(int y=-6*u;y<=u;y++){
        auto cur=after.ptr<B>(cy+y)+cx,prev=before.ptr<B>(cy+y)+cx;
        int n=0;
        for(int x=-3*u;x<=3*u;x++){
            B c=cur[x],old=prev[x];
            invalid+=c[2]>105&&std::max(c[0],c[1])<.35*c[2]&&c[2]>old[2]+30;
            if(c[1]>80&&std::max(c[0],c[2])<.36*c[1]&&c[1]>old[1]+30){
                n++;center+=std::abs(x)<=u&&y>=-2*u;
            }
        }
        hits+=n;lines+=n>0;
    }
    return invalid<u*u&&(coarse||(hits>=u*u&&lines>=2*u&&center>=u));
}
bool star(const Mat& m,P q){
    auto r=viewport(m,(q.x-10)/320.,(q.y-3)/180.,20./320,6./180);
    if(!r.area())return false;
    auto w=mask(m(r),[](B c){return low(c)>=185&&peak(c)-low(c)<38;});
    double ratio=double(cv::countNonZero(w))/w.total();
    return ratio>.015&&ratio<.26&&cv::countNonZero(w(viewport(w,.05,.15,.3,.7)))>=w.cols/10
        &&cv::countNonZero(w(viewport(w,.65,.15,.3,.7)))>=w.cols/10&&cv::countNonZero(w(viewport(w,.4,.55,.2,.44)))>=w.cols/20;
}
}

