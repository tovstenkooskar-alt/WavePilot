#pragma once
#include "pilot.hpp"
#include <QStringList>
class QSettings;
class QWidget;

namespace ram {
inline constexpr int defaultPort=7963;
struct Request {
    QString name,pass,code;
    int port=defaultPort;
    QString expectedId{};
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
void bindProfiles(std::vector<wp::Job>&,const Profiles&,wp::Logger);
uintptr_t launchBatch(std::vector<wp::Job>&,Profiles&,wp::Logger,const std::atomic<bool>&);
bool test();
}
