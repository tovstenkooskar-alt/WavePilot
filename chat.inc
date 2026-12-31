// The filled speech bubble is the open state. An outline with a blue
// unread badge uses the same position, so position alone is not actionable.
static P openBubble(const Mat& image){
    if(image.empty()||image.type()!=CV_8UC4)return {};
    Mat corner=image(Rect(0,0,std::min(image.cols,328),std::min(image.rows,105)));
    Mat white,labels,stats,centers;
    cv::inRange(corner,cv::Scalar(184,184,184,0),cv::Scalar(255,255,255,255),white);
    int count=cv::connectedComponentsWithStats(white,labels,stats,centers,8);
    P result;
    for(int k=1;k<count;k++){
        auto v=stats.ptr<int>(k);
        int x=v[0],y=v[1],w=v[2],h=v[3];
        if(w<14||w>47||h<w*.73||h>w*1.14||x<w*3||x>w*8||y<2||
           v[4]<w*h*.50||v[4]>w*h*.88)continue;
        int cx=x+w/2,cy=y+cvRound(w*.39);
        auto lit=[&](double u,double b){
            int px=x+cvRound(w*u),py=y+cvRound(w*b);
            return px>=0&&py>=0&&px<white.cols&&py<white.rows&&white.at<uchar>(py,px)>0;
        };
        // Require two filled sides, the top, a short tail and dark margins.
        if(!lit(.12,.34)||!lit(.83,.34)||!lit(.46,.11)||!lit(.45,.60)||
           !lit(.48,.75)||lit(.06,.81)||lit(.89,.81)||lit(-.18,.34)||lit(1.15,.34))continue;
        int lines=0;
        for(int row=y+2;row<y+w*.67;row++)
            lines+=!white.at<uchar>(row,cx)&&white.at<uchar>(row,x+w/7)&&white.at<uchar>(row,x+w*6/7);
        if(lines<1||lines>w*.35)continue;
        // The three menu strokes immediately left of the bubble distinguish
        // this from game icons, announcements and text on the map.
        int strokes=0;bool prev=false;
        for(int row=std::max(0,cy-w/2);row<std::min(white.rows,cy+w/2+1);++row){
            int n=0;
            for(int j=cx-cvRound(2.48*w);j<=cx-cvRound(1.72*w);j++)
                n+=white.at<uchar>(row,j)>0;
            bool line=n>w*.55;
            strokes+=line&&!prev;prev=line;
        }
        if(strokes!=3)continue;
        if(result.x)return {};
        result={cx,cy};
    }
    return result;
}
