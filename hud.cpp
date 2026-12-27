#include "pilot.hpp"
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
int balance(const Mat& f){
    Mat crop=f(viewport(f,.421875,.167,.15625,.066));
    Mat ink=mask(crop,[](B c){return c[1]>108&&c[2]<c[1]*.23&&std::abs(c[0]-.25*c[1])<std::max(30.,.26*c[1]);});
    ink.rowRange(0,cvRound(ink.rows*.16)).setTo(0);
    int a=parseCash(ink);
    if(a>=0)return a;
    a=parseCash(mask(crop,green));
    if(a>=0||crop.rows>50)return a;
    // At small scales require agreement across two green thresholds.
    auto sample=[&](int threshold){
        return parseCash(mask(crop,[threshold](B c){
            return c[1]>threshold&&c[1]>std::max(c[0],c[2])+50;
        }));
    };
    int soft=sample(70);
    return soft>=0&&soft==sample(85)?soft:-1;
}
vector<Card> cards(const Mat& f){
    auto region=viewport(f,.1,.877,.8,.123);
    auto ink=mask(f(region),green);
    vector<Card> result;
    for(int y=0;y<ink.rows;y++){
        if(!cv::countNonZero(ink.row(y)))continue;
        for(auto span:runs(ink.row(y),std::max(1,f.cols/250))){
            int w=span.width;
            if(w<f.cols*.025||w>f.cols*.07||cv::countNonZero(ink.row(y)(span))<.73*w)continue;
            int x=cvRound((region.x+span.x+w*.5)*320./f.cols);
            if(std::any_of(result.begin(),result.end(),[&](Card c){return std::abs(x-c.x)<8;}))continue;
            int pad=std::max(3,cvRound(w*.085)),top=y+cvRound(w*.08),bottom=std::min(ink.rows,y+cvRound(w*.295));
            if(top>=bottom||w<32)continue;
            auto digits=ink(Rect(span.x+pad,top,w-2*pad,bottom-top));
            auto b=bounds(digits);
            if(b.y<1||b.height<.07*w||b.height>.19*w||std::abs(b.x+b.br().x-digits.cols)>.12*w||cv::countNonZero(digits)<w*.48)continue;
            int mid=top+b.y+b.height/2;
            if(!cv::countNonZero(ink.row(mid).colRange(span.x,span.x+pad))||
               !cv::countNonZero(ink.row(mid).colRange(span.br().x-pad,span.br().x)))continue;
            result.push_back({x,cardPrice(digits,w)});
        }
    }
    std::sort(result.begin(),result.end(),[](auto a,auto b){return a.x<b.x;});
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
int upgradePrice(const Mat& ink,const vector<Rect>& gs){
    int result=0;
    for(size_t i=1;i<gs.size();i++){
        auto g=gs[i];
        // Below 12 pixels, thinning to one column makes a blurred 4 look like a 1.
        if(g.height<=11&&g.height>=7&&g.width>=5){
            auto digit=ink(g);
            int w=g.width,h=g.height;
            auto fill=[&](int a,int b,int c,int d){
                auto box=digit(Rect(a,b,c-a,d-b));
                return double(cv::countNonZero(box))/box.total();
            };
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
    if(frame<87||end<2||dark+4*end<360)return -1;
    return std::min(100,cvRound(end*100./118));
}
static bool maxLabel(const Mat& region){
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
Panel panel(const Mat& f){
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
    if(!bar(244,119,18,1)||!bar(244,135,18,1))return p;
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
        if(pass&&(p.maximum||gs[1].x-gs[0].br().x<h*.65))continue;
        p.maximum=false;p.offer=true;p.price=upgradePrice(ink,gs);
        if(p.price>0)break;
    }
    return p;
}
int speed(const Mat& f){
    Mat roi=f(viewport(f,.0126,.7635,.046,.053));
    if(cv::countNonZero(mask(roi,[](B c){return peak(c)<65;}))<roi.total()*.43)return 0;
    auto gold=mask(roi,[](B c){return c[2]>155&&c[1]>113&&c[0]<88&&c[2]>=c[1];});
    if(cv::countNonZero(gold)>roi.total()*.025&&bounds(gold).width>roi.cols*.36)return 2;
    auto ink=mask(roi,white);auto gs=runs(ink);
    // The active 1.5x label can also be white, including during hover.
    std::erase_if(gs,[&](Rect r){return r.width<roi.cols*.025;});
    if(gs.size()>=3&&gs.size()<=4&&bounds(ink).width>roi.cols*.62&&
       gs.front().width>=roi.cols*.09&&gs.back().width>=roi.cols*.13&&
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
int vote(const Mat& frame){return ballotLayout(frame,false);}
bool voting(const Mat& frame){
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
                if(std::abs(r.x+r.br().x-m.cols)>.06*f.cols||r.width<r.height*5)continue;
                if(label(m,result==Outcome::win?bannerWIN:bannerLOSS)){
                    if(end.state!=Outcome::unknown&&end.state!=result)return {};
                    end.state=result;break;
                }
            }
        }
    }
    if(end.state==Outcome::unknown)return {};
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
                for(int j=std::max(0,t-w/23-1);j<=std::min(m.rows-1,t+w/23+1);j++)
                    if(cv::countNonZero(m.row(j).colRange(l,l+w))>.77*w)return true;
                return false;
            };
            if(!edge(no,bar.x,y+h)||!edge(yes,x,y)||!edge(yes,x,y+h))continue;
            if(cv::countNonZero(yes(Rect(x+w/3,y+h/4,w/3,h/2)))<w*.15)continue;
            Rect msg(roi.cols/2-cvRound(.85*w),y-cvRound(.59*w),cvRound(1.7*w),cvRound(.26*w));
            bool prompt=msg.y>=0&&msg.x>=0&&msg.br().x<=roi.cols&&label(mask(roi(msg),white),bannerAGAIN);
            // Endless reward animations can shift Play Again independently of both buttons.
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
P menu(const Mat& f,int world,int level){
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
    auto bars=edges(858,998,214,419);vector<P> rows;
    for(size_t i=1;i<bars.size();i++){
        auto a=bars[i-1],b=bars[i];
        if(b.b-a.y<18||b.b-a.y>27||a.color!=b.color)continue;
        int y=(a.y+b.b)/2;
        if(rows.empty()?std::abs(y-242)>12:y-rows.back().y<25||y-rows.back().y>33)return {};
        rows.emplace_back(a.color,y);
    }
    if(int(rows.size())<level)return {};
    if(rows[level-1].x==1)return {232,rows[level-1].y/4};
    auto v=edges(879,974,453,539);
    if(v.size()!=2||v[0].color!=2||v[1].color!=2||v[1].b-v[0].y<34||v[1].b-v[0].y>55)return {};
    int ink=0;
    for(int y=v[0].y+10;y<v[1].b-7;y+=2)for(int x=886;x<970;x+=3)ink+=mark(x,y)==2;
    return ink>=18?P(232,(v[0].y+v[1].b)/8):P{};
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

