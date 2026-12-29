#include "actions.hpp"
#include <QImage>
#include <QSaveFile>
namespace wp {
bool saveFailure(const std::filesystem::path& dir,int slot,int index,const string& reason,const Mat& f){
    if(dir.empty()||f.empty()||f.type()!=CV_8UC4)return false;
    std::error_code err;std::filesystem::create_directories(dir,err);if(err)return false;
    auto file=dir/("window-"+std::to_string(slot)+"-"+std::to_string(index%12)+".png");
    QSaveFile out(QString::fromStdWString(file.wstring()));
    if(!out.open(QIODevice::WriteOnly))return false;
    Mat shot;cv::resize(f,shot,{960,540},0,0,cv::INTER_AREA);
    // Hide common chat, scoreboard and owner-label areas.
    for(Rect box:{Rect(0,0,260,150),Rect(680,0,280,112)})
        shot(box).setTo(cv::Scalar::all(0));
    QImage img(shot.data,shot.cols,shot.rows,shot.step,QImage::Format_RGB32);
    img.setText("Failure",QString::fromStdString(reason));
    return img.save(&out,"PNG")&&out.commit();
}
}
