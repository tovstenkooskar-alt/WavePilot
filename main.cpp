#include "learning.hpp"
#include "pilot.hpp"
#include <windows.h>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDesktopServices>
#include <QUrl>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QScreen>
#include <QVBoxLayout>
#include <QKeySequence>
#include <thread>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include "ram.hpp"
#include "tray_icons.hpp"

using namespace wp;
namespace {
// Distinct from WavePilot.OneProcess.1, which protects active automation
// and is intentionally released when a run ends.
struct AppInstance {
    HANDLE token=nullptr;
    DWORD error=ERROR_SUCCESS;
    AppInstance()=default;
    AppInstance(const AppInstance&)=delete;
    AppInstance& operator=(const AppInstance&)=delete;
    ~AppInstance(){if(token)CloseHandle(token);}
    bool acquire(const wchar_t* name){
        SetLastError(ERROR_SUCCESS);
        token=CreateMutexW(nullptr,FALSE,name);
        error=GetLastError();
        if(!token)return false;
        if(error!=ERROR_ALREADY_EXISTS)return true;
        CloseHandle(token);token=nullptr;
        return false;
    }
};
bool legacyOwner(const QString& title,const QString& exe){
    return title.startsWith("WavePilot 4.")&&
           QFileInfo(exe).fileName().compare("WavePilot.exe",Qt::CaseInsensitive)==0;
}
struct PreviousApp {
    QString title;
    DWORD pid=0;
};
BOOL CALLBACK findPreviousApp(HWND h,LPARAM data){
    DWORD pid=0;GetWindowThreadProcessId(h,&pid);
    if(!pid||pid==GetCurrentProcessId())return TRUE;
    wchar_t text[100]={};
    if(!GetWindowTextW(h,text,100))return TRUE;
    const auto title=QString::fromWCharArray(text);
    if(!title.startsWith("WavePilot 4."))return TRUE;
    // Before 4.8.1 there was no UI mutex. Never infer ownership from a
    // window caption alone, including folder names shown by Explorer.
    HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if(!process)return TRUE;
    wchar_t path[32768];DWORD size=32768;
    bool ok=QueryFullProcessImageNameW(process,0,path,&size);
    CloseHandle(process);
    if(!ok||!legacyOwner(title,QString::fromWCharArray(path,int(size))))return TRUE;
    *reinterpret_cast<PreviousApp*>(data)={title,pid};
    return FALSE;
}
// Append-only run segments plus a live mirror of the current segment.
class RunLogs {
    QString root,last,archive,base,header;
    qint64 limit=16*1024*1024;
    int part=0;
    bool warned=false;
    static bool append(const QString& path,const QByteArray& bytes){
        if(path.isEmpty())return false;
        QFile file(path);
        return file.open(QIODevice::WriteOnly|QIODevice::Append)&&
            file.write(bytes)==bytes.size()&&file.flush();
    }
    void prune(){
        static const QRegularExpression generated(R"(^session-\d{8}-\d{6}-\d{3}-\d{1,2}(-part-\d+)?\.log$)");
        QDir dir(root+"/runs");
        qint64 size=0;int count=0;
        for(auto& info:dir.entryInfoList({"session-*.log"},QDir::Files|QDir::NoSymLinks,QDir::Time)){
            if(info.filePath()==archive||!generated.match(info.fileName()).hasMatch())continue;
            size+=info.size();
            if(++count>=40||size>64LL*1024*1024)QFile::remove(info.absoluteFilePath());
        }
    }
    bool mirror(){
        QFile file(root+"/last-run.log");last.clear();
        if(!file.open(QIODevice::WriteOnly|QIODevice::Truncate))return false;
        last=file.fileName();return true;
    }
    bool rotate(){
        if(base.isEmpty())return false;
        QString name=base+QString("-part-%1.log").arg(part+1,4,10,QChar('0'));
        QFile file(name);
        if(!file.open(QIODevice::WriteOnly|QIODevice::NewOnly))return false;
        auto stamp=QDateTime::currentDateTime();
        auto prefix=(header+"\n"+stamp.toString("HH:mm:ss")+"   Продолжение · "+stamp.toString("yyyy-MM-dd")+
                     " · часть "+QString::number(part+1)+"\n").toUtf8();
        if(file.write(prefix)!=prefix.size()||!file.flush()){file.remove();return false;}
        file.close();archive=name;++part;
        if(mirror())append(last,prefix);
        prune();return true;
    }
public:
    // Independent of the Qt log queue, including on exit from the worker.
    static void state(const QString& dir,const QString& msg){
        auto path=dir+"/run-state.log";
        if(QFileInfo(path).size()>1024*1024){
            QFile::remove(dir+"/run-state.previous.log");
            QFile::rename(path,dir+"/run-state.previous.log");
        }
        append(path,(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")+"   "+msg+"\n").toUtf8());
    }
    bool start(const QString& folder){
        root=folder;archive.clear();last.clear();base.clear();header.clear();part=1;warned=false;
        QDir dir(root+"/runs");
        if(QDir().mkpath(dir.absolutePath())){
            QString tag=QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz");
            for(int i=0;i<100;i++){
                QFile file(dir.filePath("session-"+tag+"-"+QString::number(i)+".log"));
                if(file.open(QIODevice::WriteOnly|QIODevice::NewOnly)){
                    archive=file.fileName();base=archive.chopped(4);break;
                }
                if(!file.exists())break;
            }
            if(!archive.isEmpty())prune();
        }
        return mirror()&&!archive.isEmpty();
    }
    bool write(const QString& line){
        if(header.isEmpty())header=line;
        auto bytes=(line+"\n").toUtf8();
        if(std::max(QFileInfo(last).size(),QFileInfo(archive).size())+bytes.size()>limit&&!rotate()){
            if(!warned){warned=true;return false;}
            return true;
        }
        bool stored=append(archive,bytes);
        bool mirrored=append(last,bytes);
        if((!stored||!mirrored)&&!warned){warned=true;return false;}
        return true;
    }
    static bool check(){
        QTemporaryDir tmp;if(!tmp.isValid())return false;
        RunLogs out;out.limit=200;
        if(!out.start(tmp.path()))return false;
        auto first=out.archive;out.write("test-one");out.write(QString(177,'a'));
        if(!out.write("test-after-limit")||out.archive==first||out.part!=2)return false;
        auto text=[](QString path){QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};};
        if(!text(first).startsWith("test-one\n")||!text(out.archive).endsWith("test-after-limit\n")||
           text(out.last)!=text(out.archive))return false;
        state(tmp.path(),"End");
        if(!text(tmp.path()+"/run-state.log").endsWith("End\n"))return false;
        if(!out.start(tmp.path())||first==out.archive)return false;
        out.write("test-two");
        return text(out.last)=="test-two\n"&&text(out.archive)==text(out.last);
    }
};
bool verifyInstance(){
    const QString title="WavePilot 4.7.5";
    if(legacyOwner(title,"C:/Windows/explorer.exe")||
       legacyOwner(title,"C:/Tools/not-WavePilot.exe")||
       legacyOwner("WavePilot 3.0.0","F:/compat/WavePilot.exe")||
       !legacyOwner(title,"F:/wevepilot/WavePilot 4.7.5/WavePilot.exe"))return false;
    const auto key=L"Local\\WavePilot.Test.UI."+std::to_wstring(GetCurrentProcessId());
    {
        AppInstance first,second;
        if(!first.acquire(key.c_str())||second.acquire(key.c_str())||
           second.error!=ERROR_ALREADY_EXISTS)return false;
    }
    AppInstance afterClose;
    return afterClose.acquire(key.c_str());
}
QString home(){
    if(QCoreApplication::arguments().contains("--six")||QCoreApplication::arguments().contains("--six-check"))
        return QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("WavePilotSix/Data");
    QDir application(QApplication::applicationDirPath());
    if(QFile::exists(application.filePath("local-data.flag")))return application.filePath("Data");
    return QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("WavePilot4");
}
QString local(const QString& name){return QDir(QApplication::applicationDirPath()).filePath(name);}
QStringList modes(){
    QStringList names{"Открытый уровень","Endless"};
    for(int game=1;game<=2;game++)for(int night=1;night<=6;night++)names<<QString("%1.%2").arg(game).arg(night);
    return names;
}
struct App:QWidget{
    QTableWidget* table=new QTableWidget(0,4);
    QPlainTextEdit* history=new QPlainTextEdit;
    QPushButton* selectAllClients=new QPushButton("Выбрать все");
    QCheckBox* recoveryBox=new QCheckBox("RAM");
    QPushButton* batch=new QPushButton("Запуск через RAM");
    QPushButton* refresh=new QPushButton("Обновить окна");
    QPushButton* runButton=new QPushButton("Запустить    F7");
    QPushButton* haltButton=new QPushButton("Стоп    End");
    QPushButton* legacy=new QPushButton("Записи и обучение  ·  3.0");
    QCheckBox* diagnostics=new QCheckBox("Кадры ошибок");
    QCheckBox* privateServer=new QCheckBox("Приватный сервер");
    QCheckBox* rejoin=new QCheckBox("Автовход из Home");
    QCheckBox* transit=new QCheckBox("Лобби и 277");
    QCheckBox* fieldMode=new QCheckBox("Модель поля");
    QCheckBox* forceAll=new QCheckBox("Качать всех");
    QPushButton* openLogs=new QPushButton("Логи");
    QCheckBox* learn=new QCheckBox("Обучение");
    QPushButton* modelButton=new QPushButton("Модель ONNX…");
    QCheckBox* win=new QCheckBox("После победы");
    QCheckBox* lose=new QCheckBox("После поражения");
    QCheckBox* camera=new QCheckBox("Автообзор");
    QCheckBox* timeout=new QCheckBox("Без тайм-аута");
    QPushButton* arrange=new QPushButton("Расставить окна");
    QCheckBox* tile=new QCheckBox("Автосетка");
    QCheckBox* titles=new QCheckBox("Переключать по заголовку");
    QSpinBox* delay=new QSpinBox;
    QLabel* state=new QLabel("Готов");
    QLabel* count=new QLabel;
    QSettings settings{home()+"/settings.ini",QSettings::IniFormat};
    vector<Window> windows;
    std::atomic<bool> stop=false;
    std::thread worker;
    std::unique_ptr<ram::TrayWatch> trayWatch;
    bool trayScheduled=false;
    void refreshTray(){
        if(verify)return;
        auto result=icons::refresh();
        if(result.before>=0&&result.after>=0)
            message(QString("Трей Windows · значков до %1 · после %2").arg(result.before).arg(result.after));
    }
    void enableTrayWatch(){
        if(verify||trayWatch)return;
        trayWatch=std::make_unique<ram::TrayWatch>([this](int slot,const string& event){
            QMetaObject::invokeMethod(this,[this,slot,event]{
                if(event=="tray-refresh"){
                    if(!trayScheduled){
                        trayScheduled=true;
                        QTimer::singleShot(800,this,[this]{trayScheduled=false;refreshTray();});
                    }
                    return;
                }
                // A former slot may now belong to a new run. Do not write to its
                // status, HUD or match log, and never steal foreground focus.
                QString line=QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")+
                    QString("   Очистка · №%1 · ").arg(slot)+QString::fromStdString(event);
                history->appendPlainText(line);
                QFile file(home()+"/cleanup.log");
                if(file.size()<=1024*1024&&file.open(QIODevice::WriteOnly|QIODevice::Append))
                    file.write((line+"\n").toUtf8());
            },Qt::QueuedConnection);
        });
    }
    bool running=false,verify=false;
    QString model;
    QWidget hud{nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|
        Qt::WindowDoesNotAcceptFocus|Qt::WindowTransparentForInput};
    QLabel* hudState=new QLabel("Готов");
    QLabel* hudText=new QLabel("Выберите окна и режимы в WavePilot");
    bool mini=false,shortcutDown=false,f7Down=false;
    void toggleHud(){
        mini=!mini;
        if(mini){
            auto area=screen()->availableGeometry();
            hud.move(area.left()+14,area.top()+14);
            hud.show();
            if(!verify)SetWindowDisplayAffinity(HWND(hud.winId()),0x11);
            showMinimized();
        }else{
            hud.hide();
            if(!running){showNormal();raise();activateWindow();}
            else{
                setAttribute(Qt::WA_ShowWithoutActivating,true);
                showNormal();
                SetWindowPos(HWND(winId()),HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
                setAttribute(Qt::WA_ShowWithoutActivating,false);
            }
        }
    }
    void changeEvent(QEvent* e)override{
        QWidget::changeEvent(e);
        if(e->type()==QEvent::WindowStateChange&&mini&&!isMinimized()){
            mini=false;hud.hide();
        }
    }
    QPushButton* teachButton=new QPushButton("Учитель");
    HANDLE lessonLock=nullptr;
    Window student{};
    std::unique_ptr<Teacher> lesson;
    std::unique_ptr<IO> lens;
    double armed=0,recordAt=0,notice=0;
    bool rawMouse=false;
    int mouseX=0,mouseY=0,scroll=0;
    bool nativeEvent(const QByteArray& type,void* event,qintptr* result)override{
        MSG* msg=static_cast<MSG*>(event);
        if(lesson&&!paused&&rawMouse&&msg->message==WM_INPUT&&
           uintptr_t(GetForegroundWindow())==student.id){
            RAWINPUT packet{};UINT length=sizeof packet;
            if(GetRawInputData(HRAWINPUT(msg->lParam),RID_INPUT,&packet,&length,sizeof(RAWINPUTHEADER))==sizeof packet&&
               packet.header.dwType==RIM_TYPEMOUSE){
                const auto& m=packet.data.mouse;
                if((GetAsyncKeyState(VK_RBUTTON)&0x8000)&&!(m.usFlags&MOUSE_MOVE_ABSOLUTE)){
                    mouseX=std::clamp(mouseX+int(std::clamp<LONG>(m.lLastX,-2000,2000)),-4000,4000);
                    mouseY=std::clamp(mouseY+int(std::clamp<LONG>(m.lLastY,-2000,2000)),-4000,4000);
                }
                if(m.usButtonFlags&RI_MOUSE_WHEEL)scroll+=short(m.usButtonData)/WHEEL_DELTA;
            }
        }
        return QWidget::nativeEvent(type,event,result);
    }
    F8Button f8;
    bool paused=false,asking=false;
    double draftTime=0;
    int drafted=0;
    QLabel badge{nullptr,Qt::Tool|Qt::FramelessWindowHint|Qt::WindowStaysOnTopHint|
        Qt::WindowDoesNotAcceptFocus|Qt::WindowTransparentForInput};
    std::filesystem::path lessonDir()const{return std::filesystem::path(home().toStdWString());}
    void indicator(QString text){
        state->setText(text);hudState->setText(text);
        badge.setText(text);badge.adjustSize();
        if(badge.isVisible())return;
        auto area=screen()->availableGeometry();
        for(auto point:{area.bottomRight()-QPoint(badge.width()+6,badge.height()+6),area.topLeft()+QPoint(6,6),
                        area.bottomLeft()+QPoint(6,-badge.height()-6),area.topRight()+QPoint(-badge.width()-6,6)}){
            QRect box(point,badge.size());
            double scale=screen()->devicePixelRatio();
            QRect physical(int(point.x()*scale),int(point.y()*scale),int(box.width()*scale),int(box.height()*scale));
            if(!physical.intersects(QRect(student.x,student.y,student.w,student.h))){
                badge.move(point);badge.show();break;
            }
        }
    }
    void manageLessons(){
        if(running)return;
        try{
            auto dir=lessonDir();
            auto sizes=lessonSizes(dir);
            QDialog dlg(this);dlg.setWindowTitle("Маршруты Endless");
            QVBoxLayout layout(&dlg);
            QComboBox list;
            for(int i=0;i<int(sizes.size());i++)list.addItem(QString("Маршрут %1 · шагов %2").arg(i+1).arg(sizes[i]));
            if(sizes.empty())list.addItem("Сохранённых маршрутов нет");
            layout.addWidget(&list);
            QPushButton erase("Удалить выбранный маршрут"),restore("Сохранить черновик как маршрут"),discard("Удалить черновик");
            erase.setEnabled(!sizes.empty());layout.addWidget(&erase);
            bool exists=std::filesystem::exists(dir/"teacher-draft-v1.txt");
            if(exists){layout.addWidget(&restore);layout.addWidget(&discard);}
            else layout.addWidget(new QLabel("Черновика нет"));
            auto apply=[&](int i){
                QString action=i==-1?"Добавить черновик в список маршрутов?":i==-2?"Удалить черновик?":"Удалить выбранный маршрут?";
                if(QMessageBox::question(&dlg,"Маршруты",action,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
                try{
                    if(!editLesson(dir,i))throw Lost("file");
                    if(i==-1){learn->setChecked(true);transit->setChecked(true);}
                    message(i==-1?"Учитель · черновик сохранён как маршрут":"Учитель · удалено");
                    dlg.accept();
                }catch(...){QMessageBox::warning(&dlg,"Маршруты","Не удалось изменить файл");}
            };
            connect(&erase,&QPushButton::clicked,&dlg,[&]{apply(list.currentIndex());});
            connect(&restore,&QPushButton::clicked,&dlg,[&]{apply(-1);});
            connect(&discard,&QPushButton::clicked,&dlg,[&]{apply(-2);});
            dlg.exec();
        }catch(...){message("Учитель · ошибка чтения маршрутов");}
    }
    void checkpoint(){
        if(lesson->count()<3||lesson->count()==drafted)return;
        if(lesson->checkpoint())drafted=lesson->count();
        else message("Учитель · ошибка записи черновика");
    }
    void saveTeacher(){
        lesson->pause(now());
        if(lesson->count()<3){
            indicator("Мало шагов · продолжайте");notice=now()+1.5;return;
        }
        checkpoint();
        if(!lesson->save()){endTeacher("Учитель · проверьте черновик и лимит 24 маршрутов");return;}
        learn->setChecked(true);transit->setChecked(true);
        endTeacher(QString("Учитель · сохранено шагов %1").arg(lesson->count()));
        QApplication::beep();
    }
    void stopTeacher(){
        if(!lesson){endTeacher("Учитель · подготовка отменена");return;}
        lesson->pause(now());checkpoint();
        if(lesson->count()<3){endTeacher("Учитель · меньше трёх шагов");return;}
        asking=true;paused=true;badge.hide();
        auto choice=QMessageBox::question(this,"Учитель","Сохранить маршрут? При отказе останется черновик.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::Yes);
        asking=false;
        if(choice==QMessageBox::Yes)saveTeacher();
        else endTeacher(drafted==lesson->count()?"Учитель · оставлен черновик":"Учитель · ошибка черновика");
    }

    void closeTeacher(){
        badge.hide();paused=asking=false;draftTime=0;drafted=0;f8={};
        if(rawMouse){
            RAWINPUTDEVICE off{1,2,RIDEV_REMOVE,nullptr};
            RegisterRawInputDevices(&off,1,sizeof off);
            rawMouse=false;
        }
        if(lessonLock){CloseHandle(lessonLock);lessonLock=nullptr;}
        lesson.reset();lens.reset();armed=recordAt=notice=0;mouseX=mouseY=scroll=0;
    }
    void endTeacher(QString why){
        closeTeacher();controls(false);state->setText(why);message(why);
    }
    QPushButton* routesButton=new QPushButton("Маршруты");
    void armTeacher(){
        if(running)return;
        int idx=-1;
        for(int i=0;i<int(windows.size());++i)if(table->item(i,0)->checkState()==Qt::Checked){
            if(idx>=0){message("Учитель · оставьте галочку у одного окна");return;}
            idx=i;
        }
        if(idx<0||static_cast<QComboBox*>(table->cellWidget(idx,2))->currentText()!="Endless"){
            message("Учитель · отметьте одно окно и выберите Endless");return;
        }
        if(QFile::exists(home()+"/teacher-draft-v1.txt")&&QMessageBox::question(this,"Учитель",
            "Новый показ заменит черновик. Продолжить? Чтобы сохранить его, выберите Нет и откройте «Маршруты».",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        if(QMessageBox::question(this,"Учитель Endless",
            "Перейдите в выбранное окно Roblox и нажмите F8 в лобби. Пройдите до площадки Endless. Повторное F8 сохраняет маршрут сразу.\n\n"
            "Записываются признаки игрового кадра, WASD, пробел, стрелки влево/вправо, повороты с правой кнопкой и колесо. Закройте чат и не вводите текст. "
            "Смена окна ставит запись на паузу. End предлагает сохранить. Хранится до 24 маршрутов. При заполнении удали ненужную запись вручную.\n\nПодготовить запись?",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::Yes)!=QMessageBox::Yes)return;
        lessonLock=CreateMutexW(nullptr,FALSE,L"Local\\WavePilot.OneProcess.1");
        if(!lessonLock||GetLastError()==ERROR_ALREADY_EXISTS){
            closeTeacher();message("Закройте другой режим WavePilot");return;
        }
        badge.setAttribute(Qt::WA_ShowWithoutActivating);
        badge.setStyleSheet("background:#102532;color:#68f0cb;padding:6px;font-weight:bold;");
        badge.setMinimumWidth(295);
        f8.held=(GetAsyncKeyState(VK_F8)&0x8000)!=0;
        student=windows[idx];stop=false;armed=now();controls(true);
        state->setText(QString("Учитель · окно №%1 → F8").arg(idx+1));
        hudState->setText("Ожидаю F8");
    }
    void teacherTick(){
        if(asking)return;
        if(stop||GetAsyncKeyState(VK_END)&0x8000){stopTeacher();return;}
        bool toggle=f8.pressed((GetAsyncKeyState(VK_F8)&0x8000)!=0);
        bool active=uintptr_t(GetForegroundWindow())==student.id;
        if(!lesson){
            if(now()-armed>60){endTeacher("Учитель · время ожидания F8 истекло");return;}
            if(!active||!toggle)return;
            if(!QDir().mkpath(home())){endTeacher("Учитель · папка данных недоступна");return;}
            lens=desktop(student.id,stop);
            lesson=teacher(std::filesystem::path(home().toStdWString()));
            RAWINPUTDEVICE mouseDevice{1,2,RIDEV_INPUTSINK,HWND(winId())};
            rawMouse=RegisterRawInputDevices(&mouseDevice,1,sizeof mouseDevice);
            recordAt=now();hudState->setText("Учитель · запись");
            state->setText("Учитель · запись");QApplication::beep();
        }
        else if(toggle&&(active||GetForegroundWindow()==HWND(winId()))){saveTeacher();return;}
        Mat frame;
        if(active&&!(GetAsyncKeyState(VK_CONTROL)&0x8000)&&!(GetAsyncKeyState(VK_MENU)&0x8000))
            frame=lens->snapshot(student);
        if(frame.empty()||uintptr_t(GetForegroundWindow())!=student.id){
            mouseX=mouseY=scroll=0;
            if(!paused){
                paused=true;lesson->pause(now());checkpoint();
                indicator("Пауза · вернитесь в Roblox");
            }
            return;
        }
        if(paused){paused=false;mouseX=mouseY=scroll=0;notice=0;}
        if(now()-draftTime>=2){checkpoint();draftTime=now();}
        int keys=0;
        for(auto pair:{std::pair<int,int>{'W',1},{'A',2},{'S',4},{'D',8},{VK_SPACE,16},{VK_LEFT,64},{VK_RIGHT,128}})
            if(GetAsyncKeyState(pair.first)&0x8000)keys|=pair.second;
        int code=lesson->sample(frame,keys,mouseX,mouseY,scroll,now());mouseX=mouseY=scroll=0;
        if(code==1){
            auto count=lesson->count();learn->setChecked(true);transit->setChecked(true);
            endTeacher(QString("Учитель · сохранено шагов %1").arg(count));QApplication::beep();return;
        }
        if(code==-2){stopTeacher();return;}
        if(code<0){checkpoint();endTeacher(code==-3?"Учитель · мало шагов":"Учитель · не сохранено, проверьте черновик");return;}
        if(now()-notice>.35){
            notice=now();
            indicator(QString("%1 · %2 · F8 сохранить").arg(rawMouse?"Запись":"Без мыши").arg(lesson->count()));
        }
    }

    void pollKeys(){
        if(QApplication::activeModalWidget())return;
        if(lessonLock){
            try{teacherTick();}catch(...){endTeacher("Учитель · ошибка захвата или сохранения");}
            return;
        }
        bool chord=(GetAsyncKeyState(VK_CONTROL)&GetAsyncKeyState(VK_MENU)&GetAsyncKeyState('W')&0x8000)!=0;
        bool f7=(GetAsyncKeyState(VK_F7)&0x8000)!=0;
        if((chord&&!shortcutDown)||(f7&&!f7Down&&mini&&!running)){
            HANDLE other=running?nullptr:OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\WavePilot.OneProcess.1");
            if(other)CloseHandle(other);
            else if(chord)toggleHud();
            else if(runButton->isEnabled())start();
        }
        shortcutDown=chord;f7Down=f7;
    }
    App(bool verify):verify(verify){
        setWindowTitle("WavePilot 5.0 RC 20.2");
        setWindowIcon(QIcon(local("compat/wave.ico")));
        setMinimumSize(866,575);resize(975,655);
        setStyleSheet(R"(
            QWidget {background:#0e1520; color:#e1edf6; font:10pt "Segoe UI"; }
            QLabel#brand {font:700 22pt "Segoe UI"; letter-spacing:-1px;}
            QLabel#version {font:600 10pt "Segoe UI"; color:#71e6c6; background:#153338; border-radius:6px; padding:4px 9px;}
            QLabel#muted {color:#9cadc5;}
            QTableWidget, QPlainTextEdit {background:#151f2f; border:1px solid #29374a; border-radius:8px; padding:3px;selection-background-color:#25394f;}
            QPlainTextEdit {font:10pt "Consolas";color:#adc2d5;padding:9px;}
            QHeaderView::section {background:#1b283b; color:#aec2d8; font:600 9pt "Segoe UI"; border:0px; padding:9px;}
            QPushButton, QComboBox, QSpinBox {background:#1b293e; border:1px solid #334661; border-radius:6px; padding:7px 12px;}
            QComboBox {margin:4px 5px;padding:4px 8px;}
            QComboBox QAbstractItemView {selection-background-color:#27585d;}
            QPushButton:hover {background:#29415e;}
            QPushButton#start {background:#65e8c1;color:#072821; font:700 11pt "Segoe UI";padding:10px 24px;border:0;}
            QPushButton#start:hover {background:#9df6dc;}
            QPushButton#stop {color:#ffabb2; padding:9px 16px;}
            QPushButton:disabled, QPushButton#start:disabled, QPushButton#stop:disabled {background:#172231;color:#657993;}
            QCheckBox {spacing:7px;}
            QCheckBox::indicator {width:15px;height:15px; border:1px solid #53667c; border-radius:4px; background:#152133;}
            QCheckBox::indicator:checked {background:#6ce4bd;border:2px solid #338774;width:13px;height:13px;}
        )");
        auto layout=new QVBoxLayout(this);layout->setContentsMargins(23,18,23,20);layout->setSpacing(13);
        auto row=[&](){auto r=new QHBoxLayout;layout->addLayout(r);r->setSpacing(12);return r;};
        auto label=[](QString text,const char* key="muted"){auto l=new QLabel(text);l->setObjectName(key);return l;};
        auto top=row();top->addWidget(label("WavePilot","brand"));top->addWidget(label("5.0 RC 20.2","version"));
        top->addStretch();
        auto small=new QPushButton("Мини-HUD   Ctrl+Alt+W");
        recoveryBox->setToolTip("Перезапуск при отключении или закрытии через Roblox Account Manager. Привязка логинов при F7.");
        top->addWidget(batch);connect(batch,&QPushButton::clicked,this,[this]{planBatch();});
        top->addWidget(recoveryBox);top->addWidget(small);
        connect(small,&QPushButton::clicked,this,[this]{toggleHud();});
        hud.setAttribute(Qt::WA_ShowWithoutActivating);
        hud.setAttribute(Qt::WA_TransparentForMouseEvents);
        hud.setFixedSize(370,108);
        hud.setWindowOpacity(.95);
        hud.setStyleSheet("QWidget{background:#101a29;color:#e3edf7;font:10pt 'Segoe UI';}QLabel#flag{color:#6ce4bd;font-weight:600;}");
        auto wrap=new QVBoxLayout(&hud);wrap->setContentsMargins(14,8,14,9);wrap->setSpacing(3);
        auto line=new QHBoxLayout;
        line->addWidget(new QLabel("<b>WavePilot</b>   5.0 RC 20.2"));line->addStretch();
        hudState->setObjectName("flag");line->addWidget(hudState);wrap->addLayout(line);
        hudText->setWordWrap(true);wrap->addWidget(hudText,1);
        auto keys=new QLabel("F7  пуск      End  стоп      Ctrl+Alt+W  окно");
        keys->setStyleSheet("color:#aabed4;font-size:9pt;");wrap->addWidget(keys);
        auto timer=new QTimer(this);
        connect(timer,&QTimer::timeout,this,[this]{pollKeys();});
        if(!verify)timer->start(30);
        top->addWidget(legacy);top->addWidget(refresh);
        auto info=row();info->addWidget(count);info->addStretch();
        transit->setChecked(settings.value("transit",true).toBool());
        transit->setToolTip("При ошибке 277 нажать Reconnect. В знакомом лобби управлять персонажем по ориентирам до START. Выберите Endless или номер карты. End останавливает ввод.");
        fieldMode->setChecked(settings.value("field470",true).toBool());
        fieldMode->setToolTip("Общий анализ карты и выбор мест. Снимите для сравнения с прежней расстановкой.");
        info->addWidget(fieldMode);
        info->addWidget(transit);
        rejoin->setChecked(settings.value("rejoin",true).toBool());
        rejoin->setToolTip("При ошибках 2, 279, 769, повторе 277 или застревании в лобби вернуться через Home в Five Nights TD Legacy в том же окне. Требуется «Лобби и 277». С приватным сервером режим «Открытый уровень» позволяет войти до лобби.");
        info->addWidget(rejoin);
        privateServer->setChecked(settings.value("private471",true).toBool());
        privateServer->setToolTip("Из Home через лупу → fntd legacy → обложку → Servers → View → нужный приватный сервер → Join. Если сервер недоступен, публичный Play не используется. Нужен доступ с каждого аккаунта.");
        info->addWidget(privateServer);
        auto updatePrivate=[this]{privateServer->setEnabled(!running&&transit->isChecked()&&rejoin->isChecked());};
        connect(transit,&QCheckBox::toggled,this,updatePrivate);
        connect(rejoin,&QCheckBox::toggled,this,updatePrivate);
        updatePrivate();
        info->addWidget(selectAllClients);
        connect(selectAllClients,&QPushButton::clicked,this,[this]{
            for(int i=0;i<table->rowCount();++i)table->item(i,0)->setCheckState(Qt::Checked);
        });
        table->setHorizontalHeaderLabels({"Пуск","Окно и размер","Карта","Состояние"});
        table->verticalHeader()->hide();table->verticalHeader()->setDefaultSectionSize(51);
        table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        table->setColumnWidth(0,63);table->setColumnWidth(1,212);table->setColumnWidth(2,197);
        table->horizontalHeader()->setSectionResizeMode(3,QHeaderView::Stretch);table->setShowGrid(false);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);table->setSelectionMode(QAbstractItemView::NoSelection);
        layout->addWidget(table,4);
        auto repeat=row();
        repeat->addWidget(label("Повтор"));
        for(auto c:{win,lose,camera,timeout,titles}){
            c->setChecked(settings.value(c->text(),true).toBool());repeat->addWidget(c);
        }
        repeat->addStretch();
        forceAll->setChecked(settings.value("forceAll202",true).toBool());
        forceAll->setToolTip("Обходить установленных юнитов по кругу. При подтверждённой зелёной кнопке пробовать улучшение независимо от цены и баланса. Пропускать MAX.");
        repeat->addWidget(forceAll);
        openLogs->setToolTip("Открыть папку с last-run.log и архивом runs после остановки");
        repeat->addWidget(openLogs);
        connect(openLogs,&QPushButton::clicked,this,[this]{
            if(running)return;
            if(!QDir().mkpath(home())||!QDesktopServices::openUrl(QUrl::fromLocalFile(home())))
                message("Папка журналов · "+QDir::toNativeSeparators(home()));
        });
        auto config=row();config->addWidget(label("Пауза между проверками"));
        delay->setRange(60,2000);delay->setSingleStep(40);delay->setValue(settings.value("pause",120).toInt());delay->setSuffix(" мс");
        config->addWidget(delay);config->addStretch();
        learn->setChecked(settings.value("learnSites",true).toBool());
        learn->setToolTip("Использовать маршруты учителя в Endless. Камера и позиции. С моделью поля сохраняются пары кадров 160 × 90 до и после действия, до 2 ГБ на ПК. Без неё используются фрагменты 33 × 33. Снимите флажок для работы без сбора.");
        diagnostics->setChecked(settings.value("diagnostics",true).toBool());
        diagnostics->setToolTip("Локальные снимки игрового окна при ошибках, до 12 на окно. Могут содержать игровой чат. Не отправляются.");
        tile->setChecked(settings.value("autoTile",true).toBool());
        tile->setToolTip("При F7 разместить отмеченные окна Roblox рядами, до четырёх в ряд. Работает от двух окон.");
        config->addWidget(tile);config->addWidget(diagnostics);
        config->addWidget(learn);config->addWidget(modelButton);
        history->setReadOnly(true);history->setMaximumBlockCount(400);layout->addWidget(history,3);
        auto bottom=row();bottom->addWidget(state);bottom->addStretch();
        runButton->setObjectName("start");haltButton->setObjectName("stop");haltButton->setEnabled(false);
        bottom->addWidget(routesButton);
        connect(routesButton,&QPushButton::clicked,this,[this]{manageLessons();});
        bottom->addWidget(teachButton);
        teachButton->setToolTip("Запись своего пути в Endless. Отметьте одно окно, нажмите здесь, затем F8 в игре.");
        connect(teachButton,&QPushButton::clicked,this,[this]{armTeacher();});
        bottom->addWidget(arrange);
        connect(arrange,&QPushButton::clicked,this,[this]{start(true);});
        bottom->addWidget(haltButton);bottom->addWidget(runButton);
        runButton->setShortcut(QKeySequence(Qt::Key_F7));
        refresh->setToolTip("Обновить список окон и значки скрытой области трея Windows");
        connect(refresh,&QPushButton::clicked,this,[this]{scan();refreshTray();});
        connect(runButton,&QPushButton::clicked,this,[this]{start();});
        connect(haltButton,&QPushButton::clicked,this,[this]{
            if(six){QFile halt(home()+"/PAUSE");if(!halt.open(QIODevice::WriteOnly))message("Не удалось сохранить PAUSE");}
            stop=true;state->setText("Останавливаю…");});
        connect(modelButton,&QPushButton::clicked,this,[this]{
            if(!model.isEmpty())model.clear();
            else model=QFileDialog::getOpenFileName(this,"Выберите доверенную модель сегментации",{},"ONNX (*.onnx)");
            modelButton->setText(model.isEmpty()?"Модель ONNX…":"Убрать "+QFileInfo(model).fileName());
        });
        connect(legacy,&QPushButton::clicked,this,[this]{
            if(!QProcess::startDetached(local("compat/WavePilot.exe"),{},local("compat")))
                message("Не удалось открыть встроенный режим");
            else message("Открыл режим 3.0.0 · закройте его перед запуском автопрохода 4.0");
        });
        if(!verify){
            scan();refreshTray();
            message("Папка данных · "+QDir::toNativeSeparators(home()));
            message("Расположите окна на экране. Не перемещайте мышь во время работы. End останавливает все окна.");
            message("Endless начинает с Naughty и чередует голос по матчам. Модель ONNX необязательна.");
        }
    }
    RunLogs logs;
    void message(const QString& text){
        QString line=QTime::currentTime().toString("HH:mm:ss")+"   "+text;
        history->appendPlainText(line);
        hudText->setText(text.left(95));
        if(running&&!verify&&!lessonLock&&!logs.write(line))
            history->appendPlainText("Не удалось записать журнал · проверьте свободное место");
    }
    bool six=false;
    bool resumeSix(bool checkOnly){
        auto conn=ram::config();
        ram::Profiles plan;QStringList maps;
        bool priv=settings.value("private471",true).toBool();
        QString code=priv?ram::readInvite(ram::invitePath()):QString{};
        if(priv&&code.isEmpty()){fprintf(stderr,"Private server unavailable\n");return false;}
        settings.beginGroup("batch");
        auto keys=settings.childGroups();settings.endGroup();
        std::sort(keys.begin(),keys.end(),[](auto a,auto b){return a.toInt()<b.toInt();});
        for(auto k:keys){
            auto key="batch/"+k+"/";
            if(!settings.value(key+"on").toBool())continue;
            auto user=settings.value(key+"name").toString(),map=settings.value(key+"map").toString();
            if(user.isEmpty()||!modes().contains(map)||map==modes().first())return false;
            maps<<map;plan[int(maps.size())]={user,conn.secret,code,conn.port};
        }
        if(checkOnly)fprintf(stderr,"saved=%d selected=%d multi=%d close=%d\n",int(keys.size()),int(plan.size()),int(conn.multi),int(conn.autoClose));
        if(!ram::validSix(plan))return false;
        if(checkOnly)return true;
        six=true;
        recoveryBox->setChecked(true);transit->setChecked(true);tile->setChecked(true);
        privateServer->setChecked(priv);windows.assign(6,Window{});scan(false);
        for(int i=0;i<6;i++){
            table->item(i,0)->setCheckState(Qt::Checked);
            static_cast<QComboBox*>(table->cellWidget(i,2))->setCurrentText(maps[i]);
        }
        start(false,std::move(plan));return running;
    }
    void planBatch(){
        if(running||mini)return;
        auto conn=ram::config();
        if(conn.secret.isEmpty()||!ram::available(conn.port)){
            message("RAM · запустите менеджер, проверьте Web Server и Allow Launch Account");return;
        }
        auto names=ram::accounts(conn);
        if(names.isEmpty()){message("RAM · список пуст, проверьте Allow Get Accounts и пароль");return;}
        QDialog dlg(this);dlg.setWindowTitle("Запуск через RAM");
        QVBoxLayout layout(&dlg);
        layout.addWidget(new QLabel("Выберите свободные аккаунты. Для открытых клиентов используйте F7.\nЗапуск проверяется по User ID. Один профиль на каждое окно."));
        if(conn.autoClose||!conn.multi){
            QStringList fixes;
            if(!conn.multi)fixes<<"включите Multi Roblox";
            if(conn.autoClose)fixes<<"отключите Auto Close Last Process";
            auto info=new QLabel("RAM может заменить первое окно при запуске второго. В настройках менеджера "+fixes.join(" и ")+".");
            info->setStyleSheet("color: #ffc573;");
            info->setWordWrap(true);layout.addWidget(info);
        }
        QTableWidget list(int(names.size()),3);
        list.setHorizontalHeaderLabels({"Окно","Аккаунт","Карта"});
        list.verticalHeader()->hide();list.verticalHeader()->setDefaultSectionSize(46);
        list.horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        layout.addWidget(&list);
        auto choices=modes();choices.removeFirst();
        for(int i=0;i<list.rowCount();++i){
            auto item=new QTableWidgetItem(QString("№%1").arg(i+1));
            item->setFlags(Qt::ItemIsUserCheckable|Qt::ItemIsEnabled);
            auto key="batch/"+QString::number(i);
            auto saved=settings.value(key+"/name").toString();
            auto user=new QComboBox;user->addItems(names);user->setCurrentIndex(i);
            if(names.contains(saved))user->setCurrentText(saved);
            item->setCheckState(names.contains(saved)&&settings.value(key+"/on").toBool()?Qt::Checked:Qt::Unchecked);
            auto map=new QComboBox;map->addItems(choices);map->setCurrentText(settings.value(key+"/map","Endless").toString());
            list.setItem(i,0,item);list.setCellWidget(i,1,user);list.setCellWidget(i,2,map);
        }
        QString path=ram::invitePath();
        auto saved=ram::readInvite(path);
        QCheckBox priv("Приватный сервер");priv.setChecked(privateServer->isChecked());
        QLineEdit link;link.setEchoMode(QLineEdit::Password);
        link.setPlaceholderText(saved.isEmpty()?"Полная ссылка share или privateServerLinkCode":"Ссылка сохранена · вставьте новую для замены");
        link.setEnabled(priv.isChecked());connect(&priv,&QCheckBox::toggled,&link,&QWidget::setEnabled);
        layout.addWidget(&priv);layout.addWidget(&link);
        QDialogButtonBox buttons(QDialogButtonBox::Cancel);
        buttons.addButton("Запустить",QDialogButtonBox::AcceptRole);
        connect(&buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
        connect(&buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
        layout.addWidget(&buttons);dlg.resize(660,620);
        while(dlg.exec()==QDialog::Accepted){
            auto code=ram::resolveInvite(priv.isChecked(),link.text(),saved);
            if(priv.isChecked()&&code.isEmpty()){QMessageBox::warning(&dlg,"RAM","Вставьте полную ссылку roblox.com/share?code=…&type=Server или privateServerLinkCode.");continue;}
            ram::Profiles plan;QStringList maps,used;
            bool dup=false;
            for(int i=0;i<list.rowCount();++i){
                auto user=static_cast<QComboBox*>(list.cellWidget(i,1))->currentText();
                auto map=static_cast<QComboBox*>(list.cellWidget(i,2))->currentText();
                bool on=list.item(i,0)->checkState()==Qt::Checked;
                if(!on)continue;
                if(used.contains(user,Qt::CaseInsensitive)){dup=true;break;}
                used<<user;maps<<map;plan[int(maps.size())]={user,conn.secret,code,conn.port};
            }
            if(dup||plan.empty()){QMessageBox::warning(&dlg,"RAM","Выберите хотя бы один аккаунт без повторов.");continue;}
            RECT area{};
            if(!SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0)||!gridFor(int(plan.size()),area.right-area.left,area.bottom-area.top,16,39).columns){
                QMessageBox::warning(&dlg,"RAM","На экране мало места. Выберите меньше окон.");continue;
            }
            if(priv.isChecked()&&code!=saved&&!ram::writeInvite(path,code)){message("RAM · не удалось сохранить код");return;}
            // A rejected or cancelled selection must not replace the last usable plan.
            for(int i=0;i<list.rowCount();++i){
                auto key="batch/"+QString::number(i);
                settings.setValue(key+"/name",static_cast<QComboBox*>(list.cellWidget(i,1))->currentText());
                settings.setValue(key+"/map",static_cast<QComboBox*>(list.cellWidget(i,2))->currentText());
                settings.setValue(key+"/on",list.item(i,0)->checkState()==Qt::Checked);
            }
            recoveryBox->setChecked(true);transit->setChecked(true);tile->setChecked(true);privateServer->setChecked(priv.isChecked());
            windows.assign(plan.size(),Window{});scan(false);
            for(int i=0;i<maps.size();++i){
                table->item(i,0)->setCheckState(Qt::Checked);
                table->item(i,1)->setText(QString("№%1   %2").arg(i+1).arg(used[i]));
                static_cast<QComboBox*>(table->cellWidget(i,2))->setCurrentText(maps[i]);
                table->item(i,3)->setText("Ожидает запуска");
            }
            start(false,std::move(plan));if(!running)scan();return;
        }
    }
    void scan(bool refreshList=true){
        if(running)return;
        if(!verify&&refreshList)windows=enumerate();
        table->clearSpans();table->setRowCount(0);count->setText(QString("Окон Roblox · %1").arg(windows.size()));
        for(int i=0;i<int(windows.size());i++){
            auto w=windows[i];table->insertRow(i);
            auto checked=new QTableWidgetItem("  ");
            checked->setFlags(Qt::ItemIsUserCheckable|Qt::ItemIsEnabled);checked->setCheckState(i?Qt::Unchecked:Qt::Checked);
            table->setItem(i,0,checked);
            table->setItem(i,1,new QTableWidgetItem(QString("№%1   PID %2\n%3 × %4    (%5, %6)").arg(i+1).arg(w.pid).arg(w.w).arg(w.h).arg(w.x).arg(w.y)));
            auto options=new QComboBox;options->addItems(modes());
            options->setCurrentText(settings.value("mode"+QString::number(i),i==1?"Endless":"Открытый уровень").toString());
            table->setCellWidget(i,2,options);
            table->setItem(i,3,new QTableWidgetItem(w.w<800||w.h<450?"Мелкий HUD · увеличьте окно":"Ожидание запуска"));
        }
        if(windows.empty()){
            table->setRowCount(1);table->setSpan(0,0,1,4);
            table->setItem(0,0,new QTableWidgetItem("   Откройте игру в оконном режиме и нажмите «Обновить окна»"));
        }
        runButton->setEnabled(!windows.empty());
    }
    void controls(bool on){
        batch->setEnabled(!on);routesButton->setEnabled(!on);teachButton->setEnabled(!on);recoveryBox->setEnabled(!on);running=on;hudState->setText(on?"Автопроход":"Остановлено");
        for(QWidget* button:vector<QWidget*>{table,arrange,refresh,selectAllClients,transit,rejoin,win,lose,camera,titles,timeout,delay,tile,diagnostics,learn,fieldMode,forceAll,openLogs,runButton,legacy,modelButton})button->setEnabled(!on);
        privateServer->setEnabled(!on&&transit->isChecked()&&rejoin->isChecked());
        haltButton->setEnabled(on);state->setText(on?"Автопроход работает":"Остановлено");
    }
    void start(bool layoutOnly=false,ram::Profiles prepared={}){
        bool launching=!prepared.empty();
        if(running)return;
        vector<Job> jobs;
        for(int i=0;i<int(windows.size());i++){
            auto name=static_cast<QComboBox*>(table->cellWidget(i,2))->currentText();
            settings.setValue("mode"+QString::number(i),name);
            if(table->item(i,0)->checkState()!=Qt::Checked)continue;
            Options o;
            o.forceAll=forceAll->isChecked();
            o.transit=transit->isChecked();o.diagnostics=diagnostics->isChecked();o.field=fieldMode->isChecked();o.learn=learn->isChecked();o.infinite=name=="Endless";o.slot=i+1;o.delay=delay->value();o.turn=camera->isChecked();o.titles=titles->isChecked();
            if(name.contains('.')){o.world=name.left(1).toInt();o.level=name.right(1).toInt();}
            configureEntry(o,rejoin->isChecked(),privateServer->isChecked());
            o.win=win->isChecked();o.loss=lose->isChecked();o.unlimited=timeout->isChecked();
            jobs.push_back({windows[i],o});
        }
        if(jobs.empty()){message("Отметьте хотя бы одно окно");return;}
        for(auto c:{win,lose,camera,timeout,titles})settings.setValue(c->text(),c->isChecked());
        settings.setValue("private471",privateServer->isChecked());
        settings.setValue("transit",transit->isChecked());
        settings.setValue("rejoin",rejoin->isChecked());
        settings.setValue("autoTile",tile->isChecked());settings.setValue("diagnostics",diagnostics->isChecked());
        settings.setValue("forceAll202",forceAll->isChecked());
        settings.setValue("field470",fieldMode->isChecked());settings.setValue("learnSites",learn->isChecked());settings.setValue("pause",delay->value());settings.sync();
        auto owner=uintptr_t(winId());
        if(mini&&!layoutOnly){
            owner=uintptr_t(GetForegroundWindow());
            if(std::none_of(jobs.begin(),jobs.end(),[&](const Job& j){return j.window.id==owner;})){
                message("Активируйте выбранное окно Roblox и нажмите F7");return;
            }
        }
        ram::Profiles profiles=std::move(prepared);
        if(launching){
            for(auto& j:jobs){j.opt.rejoin=false;j.opt.privateServer=false;}
        }else if(!layoutOnly&&recoveryBox->isChecked()){
            if(mini){message("Для настройки RAM откройте основное окно");return;}
            if(!ram::configure(this,jobs,profiles,privateServer->isChecked(),settings))return;
        }
        auto file=model.toStdWString();
        HANDLE lock=CreateMutexW(nullptr,FALSE,L"Local\\WavePilot.OneProcess.1");
        if(!lock||GetLastError()==ERROR_ALREADY_EXISTS){
            if(lock)CloseHandle(lock);
            message("Закройте другой экземпляр WavePilot или режим записей");return;
        }
        if(layoutOnly&&jobs.size()<2){CloseHandle(lock);message("Отметьте хотя бы два окна");return;}
        // Minimize on the GUI thread before RAM creates its first window.
        bool tucked=!verify&&!layoutOnly&&(launching||jobs.size()>1);
        if(tucked){
            mini=false;hud.hide();showMinimized();
            if(!launching){
                auto first=HWND(jobs.front().window.id);
                if(IsWindow(first))SetForegroundWindow(first);
                owner=jobs.front().window.id;
            }
        }
        if(!launching&&(layoutOnly||tile->isChecked())&&jobs.size()>1){
            try{tileWindows(jobs,[this](int slot,const string& msg){
                message(slot?QString("№%1 · %2").arg(slot).arg(QString::fromStdString(msg)):QString::fromStdString(msg));
            });}
            catch(Stopped&){CloseHandle(lock);if(tucked)showNormal();message("Остановлено");return;}
            catch(const std::exception& e){CloseHandle(lock);if(tucked)showNormal();message(QString::fromUtf8(e.what()));return;}
            for(const auto& j:jobs){
                auto w=j.window;int i=j.opt.slot-1;windows[i]=w;
                table->item(i,1)->setText(QString("№%1   PID %2\n%3 × %4    (%5, %6)").arg(i+1).arg(w.pid).arg(w.w).arg(w.h).arg(w.x).arg(w.y));
            }
            message(QString("Автосетка · %1 окон · %2 × %3").arg(jobs.size()).arg(jobs[0].window.w).arg(jobs[0].window.h));
            auto active=uintptr_t(GetForegroundWindow());
            if(std::any_of(jobs.begin(),jobs.end(),[&](const Job& j){return j.window.id==active;}))owner=active;
        }
        if(layoutOnly){CloseHandle(lock);message("Сетка готова · автопроход не запущен");return;}
        QDir().mkpath(home());
        bool logging=verify||logs.start(home());
        if(!verify)RunLogs::state(home(),QString("RC 20.2 · запуск · окон %1").arg(jobs.size()));
        controls(true);stop=false;
        if(!logging)message("Не удалось создать журнал запуска · проверьте доступ к папке данных");
        message(QString("WavePilot 5.0 RC 20.2 · выбрано окон %1 из %2").arg(jobs.size()).arg(windows.size()));
        message("Папка данных · "+QDir::toNativeSeparators(home()));
        message(jobs.front().opt.forceAll?"Качать всех · включено · цена и баланс не ограничивают попытку":"Качать всех · выключено");
        for(const auto& j:jobs){
            const auto& o=j.opt;
            QString mode=o.infinite?"Endless":o.world?QString("%1.%2").arg(o.world).arg(o.level):"Открытый уровень";
            QString entry=!profiles.empty()?"RAM":o.privateServer?"приватный сервер":o.rejoin?"обычный вход":"автовход выключен";
            if(o.privateServer&&!o.infinite&&!o.world)entry+=" до лобби";
            if(launching){message(QString("№%1 · RAM · %2 · в очереди").arg(o.slot).arg(mode));continue;}
            message(QString("№%1 · PID %2 · %3 × %4 · %5 · %6").arg(o.slot).arg(j.window.pid).arg(j.window.w).arg(j.window.h).arg(mode).arg(entry));
        }
        if(std::any_of(jobs.begin(),jobs.end(),[](const Job& j){return j.opt.infinite;}))
            message("Endless · включаю 1,5× после первой подтверждённой постановки в каждом окне");
        if(jobs.size()>=5)message("Пять окон или больше · на обычных картах ускорение отключено");
        if(diagnostics->isChecked())message("Кадры ошибок · "+home()+"/diagnostics");
        if(std::any_of(jobs.begin(),jobs.end(),[](auto& j){return j.opt.privateServer;}))
            message("Приватный сервер · нужный приватный сервер · только Join · при 277 возврат через Home");
        else if(std::any_of(jobs.begin(),jobs.end(),[](auto& j){return j.opt.rejoin;}))message("Автовход · 2/279 Cancel, 769 Leave, 277 Reconnect · проверка Five Nights TD Legacy");
        if(transit->isChecked())message("Лобби и 277 · восстановление, движение до площадки и START · остановка End");
        if(fieldMode->isChecked())message(learn->isChecked()?"Модель поля · общая для окон · обучение до 2 ГБ · Field-v1":"Модель поля · встроенные веса, без сбора");
        else if(learn->isChecked())message("Обучение · камера по картам, до 1024 фрагментов 33 × 33 и сравнение старта на выбранных картах");
        if(worker.joinable())worker.join();
        try{enableTrayWatch();}
        catch(const std::exception&){message("Очистка трея недоступна · продолжаю без неё");}
        if(trayWatch){
            message("Очистка трея · после End слежу за закрытием выбранных клиентов до выхода из WavePilot");
            if(!launching)for(const auto& j:jobs)trayWatch->watch(j.window,j.opt.slot);
        }
        auto data=home().toStdWString();
        if(!profiles.empty())message("RAM · восстановление после закрытия · перезапуск через 180 с в лобби");
        else message("RAM · восстановление через Account Manager выключено");
        worker=std::thread([this,jobs,owner,file,data,lock,launching,tucked,profiles=std::move(profiles)]() mutable {
            QString result="Все задания завершены";
            const QString root=QString::fromStdWString(data);
            auto log=[this,root](int slot,const string& msg){
                if(!verify&&!slot&&msg.starts_with("Контроль ·"))RunLogs::state(root,QString::fromStdString(msg));
                QMetaObject::invokeMethod(this,[this,slot,msg]{
                    auto text=QString::fromStdString(msg);
                    if(!slot&&running&&!stop){
                        if(text.startsWith("Пауза ввода")){
                            hudState->setText("Пауза");
                            state->setText("Пауза · верните фокус выбранному окну Roblox");
                        }else if(text.startsWith("Фокус восстановлен")){
                            hudState->setText("Автопроход");state->setText("Автопроход работает");
                        }
                    }
                    if(slot>0&&slot<=table->rowCount())table->item(slot-1,3)->setText(text);
                    message(slot?QString("№%1   ").arg(slot)+text:text);
                },Qt::QueuedConnection);
            };
            try{
                std::shared_ptr<Inference> model;
                if(!file.empty()){
                    try{model=loadModel(file);model->predict(Mat(180,320,CV_8UC4,cv::Scalar::all(0)));log(0,"Сегментация ONNX включена");}
                    catch(const std::exception&){model.reset();log(0,"Модель несовместима · использую OpenCV");}
                }
                if(launching){
                    owner=ram::launchBatch(jobs,profiles,log,stop,trayWatch.get(),six);
                    if(six)RunLogs::state(root,QString("BOUND %1").arg(jobs.size()));
                    QMetaObject::invokeMethod(this,[this,jobs]{
                        for(auto& j:jobs){
                            auto w=j.window;int i=j.opt.slot-1;windows[i]=w;
                            table->item(i,1)->setText(table->item(i,1)->text()+QString("\nPID %1 · %2 × %3").arg(w.pid).arg(w.w).arg(w.h));
                            message(QString("№%1 · RAM · строка привязана · PID %2 · %3 × %4").arg(i+1).arg(w.pid).arg(w.w).arg(w.h));
                        }
                        message("RAM · сетка проверена, начинаю автопроход");
                    },Qt::QueuedConnection);
                }
                ram::bindProfiles(jobs,profiles,log,trayWatch.get());
                profiles.clear();
                auto input=desktop(owner,stop);
                input->wait(380);
                run(*input,jobs,stop,log,data,model);
                if(stop)result="Остановлено кнопкой Стоп или при закрытии";
            }catch(Stopped&){result=stop?"Остановлено кнопкой Стоп или при закрытии":"Остановлено клавишей End";}
            catch(const Lost& e){result="Остановка ввода · "+QString::fromUtf8(e.what());}
            catch(const cv::Exception& e){result=QString("Ошибка обработки кадра OpenCV · код %1").arg(e.code);}
            catch(const std::exception&){result="Ошибка рабочего потока";}
            catch(...){result="Ошибка обработки игрового окна";}
            if(six&&(result.contains("клавишей End")||(result.startsWith("Остановка ввода")&&!result.contains("Автосетка")&&!result.contains("RAM ·"))||
                      (stop&&!QFileInfo::exists(root+"/switch-"+QString::number(QCoreApplication::applicationPid()))))){
                QFile halt(root+"/PAUSE");if(!halt.open(QIODevice::WriteOnly))RunLogs::state(root,"Не удалось сохранить PAUSE");
            }
            if(!verify)RunLogs::state(root,"RC 20.2 · завершение · "+result);
            CloseHandle(lock);
            QMetaObject::invokeMethod(this,[this,result,launching,tucked]{message(result);controls(false);if(launching)scan();if(tucked&&isMinimized())showNormal();},Qt::QueuedConnection);
        });
    }
    ~App(){if(lesson)try{lesson->pause(now());checkpoint();}catch(...){}closeTeacher();stop=true;
        if(trayWatch)trayWatch->cancel();
        if(worker.joinable())worker.join();
        trayWatch.reset();
    }
};
}
int main(int argc,char** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    cv::setNumThreads(1);
    QApplication app(argc,argv);
    app.setApplicationName("WavePilot");app.setApplicationVersion("5.0 RC 20.2");
    auto args=app.arguments();
    if(args.contains("--ram-check"))return ram::checkIdentities();
    bool preflight=args.contains("--six-check");
    bool verify=preflight||args.contains("--verify")||args.contains("--test");
    AppInstance instance;
    if(!verify){
        if(!instance.acquire(L"Local\\WavePilot.Desktop.UI.4")){
            QString reason=instance.error==ERROR_ALREADY_EXISTS?
                QString("WavePilot уже запущен. Переключитесь в его окно через Alt+Tab."):
                QString("Не удалось проверить запуск WavePilot. Код Windows %1.").arg(instance.error);
            QMessageBox::warning(nullptr,"WavePilot 5.0 RC 20.2",reason);
            return 0;
        }
        PreviousApp other;
        EnumWindows(findPreviousApp,reinterpret_cast<LPARAM>(&other));
        if(other.pid){
            QMessageBox::warning(nullptr,"WavePilot 5.0 RC 20.2",
                QString("Уже открыта программа %1 (PID %2). Закройте её и снова запустите 5.0 RC 20.2.").arg(other.title).arg(other.pid));
            return 0;
        }
    }else if(!icons::grid(240,240,40,40,34)||icons::grid(240,240,40,40,37)||icons::grid(0,0,0,0,0)||!gridSelfTest()||!verifyInstance()||!RunLogs::check()||!ram::test())return 99;
    App window(verify);
    if(preflight)return window.resumeSix(true)?0:111;
    if(!verify&&args.contains("--six")){
        if(QFileInfo::exists(home()+"/PAUSE"))return 113;
        window.show();
        QTimer::singleShot(400,&window,[&]{if(!window.resumeSix(false))app.exit(112);});
        return app.exec();
    }
    if(verify){
        if(qEnvironmentVariableIsSet("WP_TEST_RAM_LIST")){
            bool valid=false;
            QTimer::singleShot(0,&window,[&]{
                auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!dialog)return;
                auto list=dialog->findChild<QTableWidget*>();
                if(list&&list->rowCount()>0){
                    auto accounts=qobject_cast<QComboBox*>(list->cellWidget(0,1));
                    auto levels=qobject_cast<QComboBox*>(list->cellWidget(0,2));
                    valid=accounts&&accounts->count()>0&&list->rowCount()==std::min(12,accounts->count())&&levels&&levels->findText("Endless")>=0&&levels->findText("1.1")>=0;
                }
                dialog->reject();
            });
            window.planBatch();if(!valid)return 107;
        }
        window.ensurePolished();
        if(window.hud.size()!=QSize(370,108)||!window.hud.windowFlags().testFlag(Qt::WindowTransparentForInput))return 96;
        if(app.platformName()=="offscreen"){
            window.show();window.toggleHud();
            if(!window.mini||!window.hud.isVisible())return 97;
            window.toggleHud();if(window.mini||window.hud.isVisible())return 98;
            window.hide();
        }
        window.windows={{1,100,0,0,1280,720},{2,200,1280,0,1280,720}};
        window.scan();
        if(window.table->rowCount()!=2)return 93;
        window.selectAllClients->click();
        if(window.table->item(1,0)->checkState()!=Qt::Checked)return 89;
        static_cast<QComboBox*>(window.table->cellWidget(0,2))->setCurrentText("1.4");
        static_cast<QComboBox*>(window.table->cellWidget(1,2))->setCurrentText("Endless");
        window.controls(true);
        if(window.teachButton->isEnabled())return 105;
        window.controls(false);
        if(!window.teachButton->isEnabled())return 106;
        if(args.contains("--preview-test")&&app.platformName()=="offscreen"){
            window.message("Проверка интерфейса · пример двух окон");
            window.grab().save("preview-test.png");
        }
        if(args.contains("--test-model")){
            try{
                auto net=loadModel(args.value(args.indexOf("--test-model")+1).toStdWString());
                Mat data(180,320,CV_8UC4,cv::Scalar::all(255));
                if(!net||net->predict(data).at<B>(90,160)!=B(255,255,255,255))return 95;
            }catch(...){return 94;}
        }
        if(!QFileInfo::exists(local("compat/WavePilot.exe")))return 90;
        try{
            std::filesystem::path fixtures;
            if(args.contains("--test"))fixtures=args.value(args.indexOf("--test")+1).toStdWString();
            if(args.contains("--bench-sites"))return Tutor::check(std::clamp(args.last().toInt(),1,12));
            if(!fixtures.empty()){if(int err=Tutor::check())return err;}
            return selfTest(fixtures);
        }catch(const std::exception& e){
            if(args.contains("--test"))fprintf(stderr,"%s",e.what());
            return 91;
        }catch(...){return 92;}
    }
    window.show();return app.exec();
}
