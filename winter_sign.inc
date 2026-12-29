// A compact mask of the lettering above the winter staircase. The
// coloured glow and the striped doorway below must agree with the text.
struct Sign{int x=-1,width=0;double score=0;};
inline Sign winterSign(const Mat& m){
    Sign out;
    if(m.empty()||!outdoors(m))return out;
    static const auto templates=[]{
        const char* text[]={
            ".####...##....................###...####..................................",
            ".###.........................####....###..................................",
            ".###........########....#########....###.....######.....######....#######.",
            ".####.......####..###..####..####....###....###..###...###........##......",
            ".####.......###....###.###....###....###...##########.####.......####.....",
            ".###........###....###.###....###....###...##########.......###........###",
            ".###........###....###.####.#####...#####..####.............###........###",
            "..#########.##.....###..########...#######...######...########...########."};
        Mat shape(8,74,CV_8U);
        for(int y=0;y<8;y++)for(int x=0;x<74;x++)shape.at<uchar>(y,x)=text[y][x]=='#'?255:0;
        vector<Mat> result;
        for(int w:{23,27,30,32,35,39,44,50,58,66})
            for(double ratio:{.112,.15}){
                Mat glyph;cv::resize(shape,glyph,{w,cvRound(w*ratio)},0,0,cv::INTER_AREA);result.push_back(glyph);
            }
        return result;
    }();
    // Find blue-to-pink transitions first so there is no whole-frame
    // correlation on every observation of a snowy scene.
    auto pink=[](B p){return p[2]>171&&p[2]>p[1]+35&&p[0]>106&&p[1]>40;};
    auto violet=[](B p){return p[0]>163&&p[0]>p[1]+32&&p[2]>103&&p[1]>49;};
    Mat green;cv::extractChannel(m,green,1);
    for(int y=9;y<148;y+=2)for(int x=32;x<368;x+=3){
        if(!pink(m.at<B>(y,x)))continue;
        int n=0;
        for(int u=x;u<std::min(377,x+15);++u)n+=pink(m.at<B>(y,u));
        if(n<5)continue;
        for(auto& glyph:templates){
            int w=glyph.cols,h=glyph.rows;
            if(x-w<0||x+w>=400||y+w*2>=296)continue;
            int left=0;
            for(int j=y-2;j<=y+2;++j)for(int u=x-w*2/3;u<x-w/5;++u)left+=violet(m.at<B>(j,u));
            if(left<w/4)continue;
            Rect roi(x-w*3/4,y-h-1,w+w/2,2*h+3);
            if(roi.y<0)continue;
            Mat scores;cv::matchTemplate(green(roi),glyph,scores,cv::TM_CCOEFF_NORMED);
            double best;P pos;cv::minMaxLoc(scores,nullptr,&best,nullptr,&pos);
            if(best<std::max(.54,out.score))continue;
            int cx=roi.x+pos.x+w/2,top=roi.y+pos.y+h;
            int red=0,white=0,dark=0,cyan=0;
            for(int j=top+3;j<top+w*3/2;++j)for(int u=-w/2;u<=w/2;++u){
                auto p=m.at<B>(j,cx+u);
                if(std::abs(u)<w/5){
                    dark+=peak(p)<100;
                    cyan+=p[0]>150&&p[1]>110&&p[0]>p[2]+65;
                }else{
                    red+=p[2]>120&&p[2]>p[0]+64&&p[2]>p[1]+60;
                    white+=low(p)>140;
                }
            }
            if(red>w*w/35&&white>w*w/35&&dark>w*w/8&&cyan<w*w/33)out={cx,w,best};
        }
        x+=6;
    }
    return out;
}
// Only skirt a close green tree with snow in the foreground. Do not
// treat the coloured ornaments, queue lights or a small fir as the trunk.
inline int treeBypass(const Mat& m){
    if(!outdoors(m))return 0;
    int count[2]{},snowPath[2]{};
    for(int y=50;y<186;y+=2)for(int x=54;x<346;x+=2){
        B p=m.at<B>(y,x);
        count[x>=200]+=p[1]>65&&p[1]>p[0]+28&&p[1]>p[2]+32;
        if(y>118&&std::abs(x-200)>36)
            snowPath[x>=200]+=p[2]>172&&p[1]>150&&p[0]>115&&p[2]>p[0]+10;
    }
    int side=count[0]>count[1]?1:0;
    if(count[1-side]<730||count[1-side]<2*count[side]||snowPath[side]<320)return 0;
    return side?8:2;
}
