#pragma once
#include "pilot.hpp"
#include <QStringList>
class QSettings;
class QWidget;

namespace ram {
inline constexpr int defaultPort=7963;
struct JoinLog;
struct Request {
    QString name,pass,code;
    int port=defaultPort;
    QString expectedId{};
    std::shared_ptr<JoinLog> verified{}; // RAM batch -> active worker only, never persisted
    QString path() const;
};
struct Connection {QString secret;bool autoClose=false,multi=false;int port=defaultPort;};
using Profiles=std::map<int,Request>;

Connection config();
bool available(int port);
int checkIdentities();
QStringList accounts(const Connection&);
QString invitePath();
QString readInvite(const QString&);
bool writeInvite(const QString&,const QString&);
QString resolveInvite(bool,const QString&,const QString&);
bool configure(QWidget*,std::vector<wp::Job>&,Profiles&,bool,QSettings&);
// App lifetime, independent of the End key and the input worker.
class TrayWatch {
    struct Impl;
    std::unique_ptr<Impl> d;
public:
    explicit TrayWatch(wp::Logger);
    ~TrayWatch();
    void watch(wp::Window,int slot);
    void cancel();
};
void bindProfiles(std::vector<wp::Job>&,const Profiles&,wp::Logger,TrayWatch* =nullptr);
uintptr_t launchBatch(std::vector<wp::Job>&,Profiles&,wp::Logger,const std::atomic<bool>&,TrayWatch*,bool resume=false);
bool validSix(const Profiles&);
bool test();
}
