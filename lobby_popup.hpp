#pragma once
#include "pilot.hpp"
namespace wp::lobby {
// Lobby pop-ups have a black modal and a separately framed X. Match both
// diagonals and reject outlined purchase buttons and empty frames.
inline P popup(const Mat& f){
    if(f.cols<380||f.rows<250)return {};
    int black=0;
    for(int y=65;y<117;y+=2)for(int x=112;x<208;x+=2)
        black+=peak(f.at<B>(y*f.rows/180,x*f.cols/320))<46;
    if(black<590)return {};
    Rect roi=viewport(f,.61,.16,.21,.26);
    Mat mask(roi.size(),CV_8U);
    for(int y=0;y<roi.height;y++)for(int x=0;x<roi.width;x++){
        auto c=f.at<B>(roi.y+y,roi.x+x);
        mask.at<uchar>(y,x)=((c[2]>143&&c[1]<75&&c[0]<103)||(c[0]>138&&c[2]<146&&c[1]>58))?255:0;
    }
    Mat labels,stats,centres;
    int count=cv::connectedComponentsWithStats(mask,labels,stats,centres);
    for(int i=1;i<count;i++){
        auto v=stats.ptr<int>(i);
        Rect b(v[0],v[1],v[2],v[3]);
        if(b.width<f.cols*.024||b.width>f.cols*.059||std::abs(b.width-b.height)>b.width*.19||v[4]<b.width*2)continue;
        int bits=0,ink=0,background=0;
        for(int y=0;y<b.height;y++)for(int x=0;x<b.width;x++){
            double dx=(x+.5)/b.width-.5,dy=(y+.5)/b.height-.5;
            if(std::max(std::abs(dx),std::abs(dy))>.32)continue;
            P p=b.tl()+P(x,y);
            if(peak(f.at<B>(p+roi.tl()))<65)++background;
            if(!mask.at<uchar>(p))continue;
            ++ink;
            if(std::abs(std::abs(dx)-std::abs(dy))<.09&&std::min(std::abs(dx),std::abs(dy))>.075)
                bits|=1<<((dx>0)+2*(dy>0));
        }
        if(bits==15&&background>.20*b.area()&&ink>.028*b.area()&&ink<.21*b.area())
            return {cvRound((roi.x+b.x+b.width*.5)*320/f.cols),cvRound((roi.y+b.y+b.height*.5)*180/f.rows)};
    }
    return {};
}
}
