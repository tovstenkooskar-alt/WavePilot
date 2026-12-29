#pragma once
#include "pilot.hpp"
namespace wp {
// Text only, normalized to the measured width and height of the right button.
// A generic disconnect or two buttons alone must never trigger a click.
inline P reconnect277(const Mat& f){
    if(f.empty()||f.cols<480||f.rows<270)return {};
    int cx=f.cols/2,cy=f.rows/2;
    auto grey=[](B c){return peak(c)-low(c)<13&&c[0]>42&&c[0]<83;};
    if(!grey(f.at<B>(cy,cx))||!grey(f.at<B>(cy,cx+std::min(75,int(f.cols*.09)))))return {};
    Rect region(cx,cy,f.cols/2,f.rows/2);
    Mat light;cv::inRange(f(region),cv::Scalar(220,220,220,0),cv::Scalar::all(255),light);
    Mat ids,stats,centres;
    int total=cv::connectedComponentsWithStats(light,ids,stats,centres);
    for(int i=1;i<total;i++){
        auto v=stats.ptr<int>(i);
        Rect r(v[0],v[1],v[2],v[3]);
        if(r.width<92||r.height<16||r.x>r.width*.09||r.width>f.cols*.41||
           r.y<r.height*1.25||r.y>r.height*3.1||v[4]<.72*r.area())continue;
        int x=cx+r.x,y=cy+r.y;
        double sx=r.width/210.,sy=r.height/32.;
        auto box=[&](int left,int top,int width,int height){
            return Rect(x+cvRound(left*sx),y+cvRound(top*sy),cvRound(width*sx),cvRound(height*sy));
        };
        auto bounds=Rect(0,0,f.cols,f.rows);
        Rect dialog=box(-239,-174,465,217);
        if((dialog&bounds)!=dialog)continue;
        auto ink=[&](Rect b,int threshold){
            int n=0;
            for(int j=b.y;j<b.br().y;j++)for(int i=b.x;i<b.br().x;i++){
                B c=f.at<B>(j,i);n+=low(c)>threshold&&peak(c)-low(c)<18;
            }
            return n/double(b.area());
        };
        if(!grey(f.at<B>(y+r.height/2,cx-r.width/4))||
           ink(box(-220,-142,425,25),84)<.018||ink(box(-86,-169,160,34),142)<.04||
           ink(box(-200,-4,168,9),90)<.04||ink(box(-200,28,168,10),90)<.04||
           ink(box(18,6,171,20),215)<.58)continue;
        static uchar digits[]={57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,58,60,57,57,61,78,89,94,92,84,61,58,57,69,89,96,96,96,96,96,96,96,60,74,89,96,96,96,96,96,96,86,70,70,57,58,110,136,140,140,143,152,107,67,57,84,128,144,144,144,144,157,174,169,64,94,127,144,144,144,144,160,174,142,80,59,57,59,125,104,80,68,80,121,176,89,61,60,66,68,68,68,78,118,154,103,57,61,65,68,68,68,73,137,138,101,59,57,57,57,66,59,57,57,61,76,189,104,67,57,57,57,57,57,104,138,125,60,57,57,57,57,57,57,107,151,106,64,57,57,57,57,57,57,57,57,65,97,185,93,62,57,57,57,57,75,139,140,76,57,57,57,57,57,58,61,167,122,79,57,57,57,57,57,57,57,57,59,82,160,136,74,57,57,57,57,57,116,143,114,58,57,57,57,57,57,65,100,176,88,60,57,57,57,57,57,57,57,57,88,142,169,69,59,57,57,57,57,57,150,138,91,57,57,57,57,57,57,73,140,147,75,57,57,57,57,57,57,57,62,102,147,154,76,57,57,57,57,57,57,77,167,125,72,57,57,57,57,57,57,82,176,116,69,57,57,57,57,57,57,67,116,154,139,84,61,61,60,58,57,57,57,102,171,113,60,57,57,57,57,57,62,93,189,95,64,57,57,57,57,57,59,133,177,157,125,109,110,110,101,74,57,57,57,117,169,107,57,57,57,57,57,57,68,105,189,83,62,57,57,57,57,58,62,136,136,136,136,136,136,136,124,82,57,57,57,98,123,86,57,57,57,57,57,57,65,90,136,69,59,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,57,58};
        Mat sample(13,32,CV_8U,digits),mono,normalized;
        auto label=box(13,-67,65,41);
        cv::extractChannel(f(label),mono,2);
        cv::resize(mono,normalized,{65,41},0,0,cv::INTER_LINEAR);
        Mat scores;cv::matchTemplate(normalized,sample,scores,cv::TM_CCOEFF_NORMED);
        double best;P pos;cv::minMaxLoc(scores,nullptr,&best,nullptr,&pos);
        if(best<.68)continue;
        bool valid=true;
        for(int start:{0,11,21}){
            Rect part(start,0,10,13);
            cv::matchTemplate(normalized(part+pos),sample(part),scores,cv::TM_CCOEFF_NORMED);
            if(scores.at<float>(0,0)<.58)valid=false;
        }
        if(valid)return {cvRound((x+r.width*.5)*320./f.cols),cvRound((y+r.height*.5)*180./f.rows)};
    }
    return {};
}
}
