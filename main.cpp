#include "learning.hpp"
#include "pilot.hpp"
#include <windows.h>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFile>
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
#include <QScreen>
#include <QVBoxLayout>
#include <QKeySequence>
#include <thread>
#include <fstream>
using namespace wp;
namespace {
QString home(){return QDir(qEnvironmentVariable("LOCALAPPDATA")).filePath("WavePilot4");}
QString local(const QString& name){return QDir(QApplication::applicationDirPath()).filePath(name);}
QStringList modes(){
    QStringList names{"Открытый уровень","Endless"};
    for(int game=1;game<=2;game++)for(int night=1;night<=6;night++)names<<QString("%1.%2").arg(game).arg(night);
    return names;
}
struct App:QWidget{
    QTableWidget* table=new QTableWidget(0,4);
    QPlainTextEdit* history=new QPlainTextEdit;
    QPushButton* refresh=new QPushButton("Обновить окна");
    QPushButton* runButton=new QPushButton("Запустить    F7");
    QPushButton* haltButton=new QPushButton("Стоп    End");
    QPushButton* legacy=new QPushButton("Записи и обучение  ·  3.0");
    QCheckBox* diagnostics=new QCheckBox("Кадры ошибок");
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
    void pollKeys(){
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
        setWindowTitle("WavePilot 4.6.3");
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
        auto top=row();top->addWidget(label("WavePilot","brand"));top->addWidget(label("4.6.3","version"));
        top->addStretch();
        auto small=new QPushButton("Мини-HUD   Ctrl+Alt+W");
        top->addWidget(small);
        connect(small,&QPushButton::clicked,this,[this]{toggleHud();});
        hud.setAttribute(Qt::WA_ShowWithoutActivating);
        hud.setAttribute(Qt::WA_TransparentForMouseEvents);
        hud.setFixedSize(370,108);
        hud.setWindowOpacity(.95);
        hud.setStyleSheet("QWidget{background:#101a29;color:#e3edf7;font:10pt 'Segoe UI';}QLabel#flag{color:#6ce4bd;font-weight:600;}");
        auto wrap=new QVBoxLayout(&hud);wrap->setContentsMargins(14,8,14,9);wrap->setSpacing(3);
        auto line=new QHBoxLayout;
        line->addWidget(new QLabel("<b>WavePilot</b>   4.6.3"));line->addStretch();
        hudState->setObjectName("flag");line->addWidget(hudState);wrap->addLayout(line);
        hudText->setWordWrap(true);wrap->addWidget(hudText,1);
        auto keys=new QLabel("F7  пуск      End  стоп      Ctrl+Alt+W  окно");
        keys->setStyleSheet("color:#aabed4;font-size:9pt;");wrap->addWidget(keys);
        auto timer=new QTimer(this);
        connect(timer,&QTimer::timeout,this,[this]{pollKeys();});
        if(!verify)timer->start(30);
        top->addWidget(legacy);top->addWidget(refresh);
        auto info=row();info->addWidget(count);info->addStretch();
        info->addWidget(label("Выберите отдельный режим для каждого окна Roblox"));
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
        auto config=row();config->addWidget(label("Пауза между проверками"));
        delay->setRange(60,2000);delay->setSingleStep(40);delay->setValue(settings.value("pause",120).toInt());delay->setSuffix(" мс");
        config->addWidget(delay);config->addStretch();
        learn->setChecked(settings.value("learnSites",true).toBool());
        learn->setToolTip("Общая память камеры по картам. Сохранять до 1024 фрагментов 33 × 33 на этом ПК и обучать выбор мест и сравнивать начало матчей по картам. Снимите флажок для работы без сбора.");
        diagnostics->setChecked(settings.value("diagnostics",false).toBool());
        diagnostics->setToolTip("Локальные снимки игрового окна при ошибках, до 12 на окно. Могут содержать игровой чат. Не отправляются.");
        tile->setChecked(settings.value("autoTile",true).toBool());
        tile->setToolTip("При F7 разместить отмеченные окна Roblox рядами, до четырёх в ряд. Работает от двух окон.");
        config->addWidget(tile);config->addWidget(diagnostics);
        config->addWidget(learn);config->addWidget(modelButton);
        history->setReadOnly(true);history->setMaximumBlockCount(400);layout->addWidget(history,3);
        auto bottom=row();bottom->addWidget(state);bottom->addStretch();
        runButton->setObjectName("start");haltButton->setObjectName("stop");haltButton->setEnabled(false);
        bottom->addWidget(arrange);
        connect(arrange,&QPushButton::clicked,this,[this]{start(true);});
        bottom->addWidget(haltButton);bottom->addWidget(runButton);
        runButton->setShortcut(QKeySequence(Qt::Key_F7));
        connect(refresh,&QPushButton::clicked,this,[this]{scan();});
        connect(runButton,&QPushButton::clicked,this,[this]{start();});
        connect(haltButton,&QPushButton::clicked,this,[this]{stop=true;state->setText("Останавливаю…");});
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
            scan();
            message("Расположите окна на экране. Не перемещайте мышь во время работы. End останавливает все окна.");
            message("Endless начинает с Naughty и чередует голос по матчам. Модель ONNX необязательна.");
        }
    }
    void message(const QString& text){
        QString line=QTime::currentTime().toString("HH:mm:ss")+"   "+text;
        history->appendPlainText(line);
        hudText->setText(text.left(95));
        if(running&&!verify){
            QDir().mkpath(home());
            QFile file(home()+"/last-run.log");
            if(file.open(QIODevice::WriteOnly|QIODevice::Append)&&file.size()<16*1024*1024)
                file.write((line+"\n").toUtf8());
        }
    }
    void scan(){
        if(running)return;
        if(!verify)windows=enumerate();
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
        running=on;hudState->setText(on?"Автопроход":"Остановлено");
        for(QWidget* button:vector<QWidget*>{table,arrange,refresh,win,lose,camera,titles,timeout,delay,tile,diagnostics,learn,runButton,legacy,modelButton})button->setEnabled(!on);
        haltButton->setEnabled(on);state->setText(on?"Автопроход работает":"Остановлено");
    }
    void start(bool layoutOnly=false){
        if(running)return;
        vector<Job> jobs;
        for(int i=0;i<int(windows.size());i++){
            auto name=static_cast<QComboBox*>(table->cellWidget(i,2))->currentText();
            settings.setValue("mode"+QString::number(i),name);
            if(table->item(i,0)->checkState()!=Qt::Checked)continue;
            Options o;
            o.diagnostics=diagnostics->isChecked();o.learn=learn->isChecked();o.infinite=name=="Endless";o.slot=i+1;o.delay=delay->value();o.turn=camera->isChecked();o.titles=titles->isChecked();
            if(name.contains('.')){o.world=name.left(1).toInt();o.level=name.right(1).toInt();}
            o.win=win->isChecked();o.loss=lose->isChecked();o.unlimited=timeout->isChecked();
            jobs.push_back({windows[i],o});
        }
        if(jobs.empty()){message("Отметьте хотя бы одно окно");return;}
        for(auto c:{win,lose,camera,timeout,titles})settings.setValue(c->text(),c->isChecked());
        settings.setValue("autoTile",tile->isChecked());settings.setValue("diagnostics",diagnostics->isChecked());
        settings.setValue("learnSites",learn->isChecked());settings.setValue("pause",delay->value());settings.sync();
        auto owner=uintptr_t(winId());
        if(mini&&!layoutOnly){
            owner=uintptr_t(GetForegroundWindow());
            if(std::none_of(jobs.begin(),jobs.end(),[&](const Job& j){return j.window.id==owner;})){
                message("Активируйте выбранное окно Roblox и нажмите F7");return;
            }
        }
        auto file=model.toStdWString();
        HANDLE lock=CreateMutexW(nullptr,FALSE,L"Local\\WavePilot.OneProcess.1");
        if(!lock||GetLastError()==ERROR_ALREADY_EXISTS){
            if(lock)CloseHandle(lock);
            message("Закройте другой экземпляр WavePilot или режим записей");return;
        }
        if(layoutOnly&&jobs.size()<2){CloseHandle(lock);message("Отметьте хотя бы два окна");return;}
        if((layoutOnly||tile->isChecked())&&jobs.size()>1){
            try{tileWindows(jobs);}
            catch(const std::exception& e){CloseHandle(lock);message(QString::fromUtf8(e.what()));return;}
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
        QFile runLog(home()+"/last-run.log");
        if(runLog.open(QIODevice::WriteOnly|QIODevice::Truncate))runLog.close();
        controls(true);stop=false;
        message(QString("WavePilot 4.6.3 · выбрано окон %1 из %2").arg(jobs.size()).arg(windows.size()));
        for(const auto& j:jobs)message(QString("№%1 · PID %2 · %3 × %4").arg(j.opt.slot).arg(j.window.pid).arg(j.window.w).arg(j.window.h));
        if(std::any_of(jobs.begin(),jobs.end(),[](const Job& j){return j.opt.infinite;}))
            message("Endless · включаю 1,5× после первой подтверждённой постановки в каждом окне");
        if(jobs.size()>=5)message("Пять окон или больше · на обычных картах ускорение отключено");
        if(diagnostics->isChecked())message("Кадры ошибок · "+home()+"/diagnostics");
        if(learn->isChecked())message("Обучение · камера по картам, до 1024 фрагментов 33 × 33 и сравнение старта на выбранных картах");
        if(worker.joinable())worker.join();
        auto data=home().toStdWString();
        worker=std::thread([this,jobs,owner,file,data,lock]{
            QString result="Остановлено";
            auto log=[this](int slot,const string& msg){
                QMetaObject::invokeMethod(this,[this,slot,msg]{
                    auto text=QString::fromStdString(msg);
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
                auto input=desktop(owner,stop);
                input->wait(380);
                run(*input,jobs,stop,log,data,model);
            }catch(Stopped&){}catch(const std::exception& e){result=QString::fromUtf8(e.what());}
            catch(...){result="Ошибка обработки игрового окна";}
            CloseHandle(lock);
            QMetaObject::invokeMethod(this,[this,result]{message(result);controls(false);},Qt::QueuedConnection);
        });
    }
    ~App(){stop=true;if(worker.joinable())worker.join();}
};
}
int main(int argc,char** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    cv::setNumThreads(1);
    QApplication app(argc,argv);
    app.setApplicationName("WavePilot");app.setApplicationVersion("4.6.3");
    auto args=app.arguments();
    bool verify=args.contains("--verify")||args.contains("--test");
    if(!verify){
        QString other;
        EnumWindows([](HWND h,LPARAM data)->BOOL{
            DWORD pid=0;GetWindowThreadProcessId(h,&pid);
            if(pid==GetCurrentProcessId())return TRUE;
            wchar_t name[100]={};GetWindowTextW(h,name,100);
            QString title=QString::fromWCharArray(name);
            if(!title.startsWith("WavePilot 4."))return TRUE;
            *reinterpret_cast<QString*>(data)=title;return FALSE;
        },reinterpret_cast<LPARAM>(&other));
        if(!other.isEmpty()){
            QMessageBox::warning(nullptr,"WavePilot 4.6.3",
                "Уже открыта программа "+other+". Закройте её и снова запустите 4.6.3, чтобы горячая клавиша работала в нужной версии.");
            return 0;
        }
    }
    App window(verify);
    if(verify){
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
        window.table->item(1,0)->setCheckState(Qt::Checked);
        static_cast<QComboBox*>(window.table->cellWidget(0,2))->setCurrentText("1.4");
        static_cast<QComboBox*>(window.table->cellWidget(1,2))->setCurrentText("Endless");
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
