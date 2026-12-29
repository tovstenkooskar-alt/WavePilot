#include "ram.hpp"
#include <windows.h>
#include <winhttp.h>
#include <wbemidl.h>
#include <tlhelp32.h>
#include <restartmanager.h>
#include <wincrypt.h>
#include <future>
#include <QCheckBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QUrlQuery>

namespace ram {
using namespace wp;
struct Http {
    HINTERNET h;
    ~Http(){if(h)WinHttpCloseHandle(h);}
};
QString Request::path()const{
    auto enc=[](QString s){return QString::fromLatin1(QUrl::toPercentEncoding(s));};
    auto q="/LaunchAccount?Account="+enc(name)+"&PlaceId=105214520989640&Password="+enc(pass);
    if(!code.isEmpty())q+="&JoinVIP=true&JobId="+enc(code.startsWith("https://")?code:"privateServerLinkCode="+code);
    return q;
}

QByteArray callRam(const Request& r,bool list=false,DWORD* http=nullptr,bool json=false,DWORD* error=nullptr){
    Http session{WinHttpOpen(L"WavePilot",WINHTTP_ACCESS_TYPE_NO_PROXY,nullptr,nullptr,0)};
    if(!session.h)return {};
    // LaunchAccount may wait for Roblox to finish starting before writing the response.
    WinHttpSetTimeouts(session.h,1500,2000,2500,list?4000:25000);
    Http conn{WinHttpConnect(session.h,L"localhost",INTERNET_PORT(r.port),0)};
    if(!conn.h)return {};
    auto path=(list?(json?"/GetAccountsJson?Password=":"/GetAccounts?Password=")+QString::fromLatin1(QUrl::toPercentEncoding(r.pass)):r.path()).toStdWString();
    Http req{WinHttpOpenRequest(conn.h,L"GET",path.c_str(),nullptr,nullptr,nullptr,WINHTTP_FLAG_REFRESH)};
    DWORD features=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    if(!req.h||!WinHttpSetOption(req.h,WINHTTP_OPTION_DISABLE_FEATURE,&features,sizeof features)||
       !WinHttpSendRequest(req.h,nullptr,0,nullptr,0,0,0)||!WinHttpReceiveResponse(req.h,nullptr)){
        if(error)*error=GetLastError();
        return {};
    }
    DWORD status=0,len=sizeof status;
    if(!WinHttpQueryHeaders(req.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&len,nullptr))return {};
    if(http)*http=status;
    if(status!=200)return {};
    QByteArray body;char buffer[512];DWORD read=0;
    while(body.size()<65536&&WinHttpReadData(req.h,buffer,sizeof buffer,&read)&&read)body.append(buffer,int(read));
    return body;
}
static QStringList parseAccounts(const QByteArray& response){
    auto raw=QString::fromUtf8(response).trimmed().split(',',Qt::SkipEmptyParts);
    QStringList names;
    for(auto n:raw){
        n=n.trimmed();
        if(!QRegularExpression("^[A-Za-z0-9_]{3,20}$").match(n).hasMatch())return {};
        if(!names.contains(n,Qt::CaseInsensitive))names<<n;
    }
    return names;
}
QStringList accounts(const Connection& c){
    return parseAccounts(callRam({{},c.secret,{},c.port},true));
}
using Directory=std::map<QString,QString>;
static Directory parseIds(const QByteArray& response){
    Directory ids;
    for(auto entry:QJsonDocument::fromJson(response).array()){
        auto obj=entry.toObject();
        auto name=obj.value("Username").toString().toLower();
        auto id=obj.value("UserID").toVariant().toString();
        if(!QRegularExpression("^[a-z0-9_]{3,20}$").match(name).hasMatch()||
           !QRegularExpression("^[1-9][0-9]{0,18}$").match(id).hasMatch())continue;
        if(!ids.emplace(name,id).second)return {};
    }
    return ids;
}
static Directory directory(const Connection& c){
    return parseIds(callRam({{},c.secret,{},c.port},true,nullptr,true));
}
struct Joined {
    QString name,place;
    qint64 at=0;
};
struct Identity {QString key,name,place; qint64 at=0;};
static bool freshJoin(const Identity& user,const QString& expected,qint64 since){
    return since>0&&!expected.isEmpty()&&user.name==expected&&user.place=="105214520989640"&&
           user.at>0&&user.at>=since;
}
Identity detect(Window w);
static bool alive(Window w){
    DWORD actual=0;
    return w.id&&GetWindowThreadProcessId(HWND(w.id),&actual)&&actual==w.pid;
}
static Window uniqueMatch(const vector<std::pair<Window,QString>>& clients,const QString& id){
    Window match{};
    if(id.isEmpty())return {};
    for(auto& [w,user]:clients)if(user==id){
        if(match.id)return {};
        match=w;
    }
    return match;
}
using Pids=std::set<DWORD>;
Pids processes(){
    Pids ids;
    HANDLE h=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(h==INVALID_HANDLE_VALUE)return {};
    PROCESSENTRY32W e{};e.dwSize=sizeof e;
    if(Process32FirstW(h,&e))do{
        if(!_wcsicmp(e.szExeFile,L"RobloxPlayerBeta.exe")||!_wcsicmp(e.szExeFile,L"RobloxPlayer.exe"))ids.insert(e.th32ProcessID);
    }while(Process32NextW(h,&e));
    CloseHandle(h);return ids;
}
// A minimized window cannot receive input, but its account is still occupied.
static std::map<DWORD,QString> activeIds(const Pids& processes){
    std::map<DWORD,QString> users;
    for(auto pid:processes){
        Window process{};process.pid=pid;
        auto id=detect(process).name;
        if(!id.isEmpty())users.emplace(pid,id);
    }
    return users;
}
static bool occupied(const std::map<DWORD,QString>& users,const QString& id){
    return std::any_of(users.begin(),users.end(),[&](const auto& item){return item.second==id;});
}
struct LaunchReply {DWORD status;bool confirmed;bool mismatched=false;DWORD error=0;qint64 since=0;};
static LaunchReply launch(Request r,std::shared_ptr<std::atomic<bool>> cancel){
    // A profile may have been renamed, removed or rebound since the UI opened.
    auto roster=directory({r.pass,false,false,r.port});
    auto entry=roster.find(r.name.toLower());
    if(r.expectedId.isEmpty()||entry==roster.end()||entry->second!=r.expectedId)return {0,false,true};
    if(occupied(activeIds(processes()),r.expectedId)||*cancel||(GetAsyncKeyState(VK_END)&0x8000))return {0,false,true};
    DWORD status=0,error=0;
    auto since=QDateTime::currentMSecsSinceEpoch();
    auto body=QString::fromUtf8(callRam(r,false,&status,false,&error));
    return {status,status==200&&body.contains("Launched "+r.name+" to 105214520989640",Qt::CaseInsensitive),false,error,since};
}
int checkIdentities(){
    auto ids=directory(config());
    auto people=processes();auto active=activeIds(people);
    int matches=0;
    for(auto& [name,id]:ids)matches+=occupied(active,id);
    fprintf(stdout,"RAM profiles %zu, processes %zu, visible %zu, IDs %zu, matched %d\n",
            ids.size(),people.size(),enumerate().size(),active.size(),matches);
    auto windows=enumerate();
    int verified=0;
    for(const auto& w:windows){
        auto it=active.find(w.pid);
        if(it!=active.end()&&std::any_of(ids.begin(),ids.end(),[&](const auto& pair){return pair.second==it->second;}))++verified;
        else fprintf(stdout,"RAM unverified visible PID %lu\n",static_cast<unsigned long>(w.pid));
    }
    fprintf(stdout,"RAM verified visible %d/%zu\n",verified,windows.size());
    return ids.empty()||size_t(matches)!=people.size()||size_t(verified)!=windows.size()?1:0;
}
struct Queue {
    std::map<int,DWORD> clients;
    bool busy(int slot)const{return owner&&owner!=slot;}
    bool reserved(int slot,DWORD pid)const{
        for(auto [other,bound]:clients)if(slot!=other&&bound==pid)return true;
        return false;
    }
    int owner=0;
    double next=0;
};
bool available(int port){
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return false;
    bool running=false;
    PROCESSENTRY32W e{};e.dwSize=sizeof e;
    if(Process32FirstW(snap,&e))do{
        if(!_wcsicmp(e.szExeFile,L"Roblox Account Manager.exe")){running=true;break;}
    }while(Process32NextW(snap,&e));
    CloseHandle(snap);
    if(!running)return false;
    // HTTP.sys can expose both address families through a single IPv6 listener.
    extern bool loopbackReady(int);
    return loopbackReady(port);
}
#include "tray.inc"
struct Recovery {
    ParentExit parent;
    std::future<int> tray;
    bool checkedTray=false;
    std::shared_ptr<Queue> q;
    Request request;
    int slot=0,count=0;
    Logger log;
    double since=0,sent=0,stable=0;
    Pids before;
    DWORD candidate=0;
    std::shared_ptr<std::atomic<bool>> cancel=std::make_shared<std::atomic<bool>>(false);
    ~Recovery(){*cancel=true;}
    std::future<LaunchReply> response;
    struct Probe {Window window{};int visible=0,identified=0;};
    std::future<Probe> probe;
    qint64 sentUtc=0;
    int seen=-1,matched=-1;
    double probeDue=0,lastSuccess=0;
    uintptr_t handle=0;
    bool warned=false;
    std::optional<Window> fail(string msg){
        log(slot,"RAM · "+msg);
        if(q->owner==slot){q->owner=0;q->next=now()+5;}
        return Window{};
    }
    double lastClose=0,identityNotice=0;
    DWORD closing=0;
    bool closeFault(Window w){
        if((count>=3&&now()-lastSuccess<300)||q->busy(slot)||now()<q->next||(lastClose&&now()-lastClose<60&&closing!=w.pid))return false;
        if(!available(request.port)||request.expectedId.isEmpty())return false;
        // Never close a different profile if a handle was recycled or the login changed.
        auto identity=detect(w);
        if(identity.name!=request.expectedId){
            if(!identityNotice||now()-identityNotice>=20){
                identityNotice=now();
                log(slot,identity.name.isEmpty()?
                    "RAM · журнал клиента не подтверждает User ID · окно оставлено открытым":
                    "RAM · профиль изменился · закрытие запрещено");
            }
            return false;
        }
        identityNotice=0;
        auto clients=enumerate();
        if(std::count_if(clients.begin(),clients.end(),[&](Window a){return a.pid==w.pid;})!=1||
           std::none_of(clients.begin(),clients.end(),[&](Window a){return sameArea(a,w);}))return false;
        HWND hwnd=HWND(w.id);
        DWORD pid=0;
        if(GetForegroundWindow()!=hwnd||!GetWindowThreadProcessId(hwnd,&pid)||pid!=w.pid||GetAsyncKeyState(VK_END)&0x8000)return false;
        ParentExit verified=observeParent(w.pid,identity.key);
        if(!PostMessageW(hwnd,WM_CLOSE,0,0))return false;
        if(verified.handle)parent=std::move(verified);
        q->owner=slot;closing=w.pid;lastClose=now();q->next=lastClose+.75;
        return true;
    }
    std::optional<Window> poll(std::optional<Window> previous){
        // No previous window is valid only for the explicit initial launch.
        if(previous&&(!previous->id||!previous->pid))return Window{};
        const Window old=previous.value_or(Window{});
        double t=now();
        if(!since){since=t;log(slot,previous?"RAM · окно закрыто, проверяю завершение процесса":"RAM · подготовка запуска");}
        if((previous&&t-since<.6)||t<q->next||q->busy(slot))return {};
        if(!sent){
            if(lastSuccess&&t-lastSuccess>=300)count=0;
            if(count>=3)return fail("три частых перезапуска, проверьте профиль");
            if(request.expectedId.isEmpty())return fail("нет проверенного User ID, запуск отменён");
            if(old.id){
                HANDLE proc=OpenProcess(SYNCHRONIZE,FALSE,old.pid);
                if(proc){
                    auto state=WaitForSingleObject(proc,0);CloseHandle(proc);
                    if(state!=WAIT_OBJECT_0){
                        if(t-since>30)return fail("старый процесс ещё работает, повтор отменён");
                        return {};
                    }
                }else if(GetLastError()!=ERROR_INVALID_PARAMETER)return fail("не удалось проверить PID");
            }
            if(previous&&closing==old.pid&&parent.handle&&!checkedTray){
                if(!tray.valid()){
                    tray=std::async(std::launch::async,cleanTray,parent,cancel);
                    return {};
                }
                if(tray.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
                int result=tray.get();checkedTray=true;parent={};
                if(result)log(slot,result>0?"RAM · фоновый процесс --launch-to-tray завершён":
                    "RAM · фоновый процесс не подтверждён или занят, пропускаю");
            }
            before=processes();
            if(before.contains(old.pid))return {};
            q->owner=slot;sent=t;++count;seen=matched=-1;sentUtc=0;
            log(slot,"RAM · запрашиваю запуск профиля");
            response=std::async(std::launch::async,launch,request,cancel);
            return {};
        }
        if(response.valid()){
            if(response.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
            auto reply=response.get();
            if(reply.mismatched)return fail("профиль уже открыт или RAM не подтвердил его User ID перед запуском");
            if(reply.status==401||reply.status==403)return fail("доступ отклонён, проверьте разрешение LaunchAccount");
            sentUtc=reply.since;
            if(!reply.status)log(slot,"RAM · нет ответа, код WinHTTP "+std::to_string(reply.error)+" · проверяю вход без повторной команды");
            else log(slot,"RAM · HTTP "+std::to_string(reply.status)+(reply.confirmed?" · команда принята":" · ответ неоднозначен")+" · проверяю вход по User ID и игре");
        }
        if(t-sent>90)return fail("за 90 с не найден клиент с нужным User ID");
        if(!probe.valid()){
            if(t<probeDue)return {};
            // Restart Manager and log I/O must not stall other clients.
            probe=std::async(std::launch::async,[since=sentUtc,id=request.expectedId]{
                Probe result;
                vector<std::pair<Window,QString>> found;
                // Home can be running before LaunchAccount. Require a *new* join
                // for this account and this game, even when Windows reuses its PID.
                for(auto w:enumerate()){
                    auto user=detect(w);++result.visible;
                    if(!user.name.isEmpty())++result.identified;
                    if(freshJoin(user,id,since)&&alive(w))found.emplace_back(w,user.name);
                }
                result.window=uniqueMatch(found,id);
                return result;
            });
            return {};
        }
        if(probe.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
        auto result=probe.get();probeDue=t+.65;
        if(result.visible!=seen||result.identified!=matched){
            seen=result.visible;matched=result.identified;
            log(slot,"RAM · видимых окон "+std::to_string(seen)+" · с User ID "+std::to_string(matched));
        }
        auto w=result.window;
        if(!alive(w)){
            if(!warned&&t-sent>15){warned=true;log(slot,"RAM · жду вход в игру и подтверждение User ID");}
            stable=0;return {};
        }
        auto pid=w.pid;
        if(!stable||candidate!=pid||handle!=w.id){
            candidate=pid;handle=w.id;stable=t;return {};
        }
        if(t-stable<1.)return {};
        if(previous&&q->reserved(slot,pid))return fail("процесс закреплён за другим окном, повторная привязка отменена");
        if(!previous)log(slot,before.contains(pid)?"RAM · подтверждён новый вход в существующем процессе":"RAM · подтверждён вход в новом процессе");
        if(!previous){q->owner=0;return w;}
        if(w.x!=old.x||std::abs(w.y-old.y)>1||w.w!=old.w||std::abs(w.h-old.h)>1){
            auto h=HWND(w.id);RECT rect{};DWORD actual=0;
            GetWindowThreadProcessId(h,&actual);
            if(actual!=pid||!GetWindowRect(h,&rect)||t-stable>10)return fail("проверьте размер нового окна");
            SetWindowPos(h,nullptr,rect.left+old.x-w.x,rect.top+old.y-w.y,
                rect.right-rect.left+old.w-w.w,rect.bottom-rect.top+old.h-w.h,SWP_NOZORDER|SWP_NOACTIVATE);
            return {};
        }
        q->clients[slot]=pid;
        parent={};checkedTray=false;lastSuccess=t;warned=false;handle=0;closing=0;q->owner=0;q->next=t+.5;since=sent=stable=0;candidate=0;
        return w;
    }
};
Connection readConfig(const QString& path){
    if(!QFileInfo::exists(path))return {};
    QSettings ini(path,QSettings::IniFormat);
    auto enabled=[&](QString key){return ini.value(key,false).toBool();};
    if(!enabled("Developer/EnableWebServer")||!enabled("WebServer/AllowLaunchAccount")||
       enabled("WebServer/AllowExternalConnections"))return {};
    int port=ini.value("WebServer/WebServerPort",defaultPort).toInt();
    auto pass=ini.value("WebServer/Password").toString();
    if(port<1024||port>65535||pass.size()<6)return {};
    return {pass,enabled("General/AutoCloseLastProcess"),enabled("General/EnableMultiRbx"),port};
}
Connection config(){
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return {};
    std::set<QString> dirs;
    PROCESSENTRY32W e{};e.dwSize=sizeof e;
    if(Process32FirstW(snap,&e))do{
        if(_wcsicmp(e.szExeFile,L"Roblox Account Manager.exe"))continue;
        HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,e.th32ProcessID);
        if(!proc)continue;
        wchar_t buf[32768];DWORD n=32768;
        if(QueryFullProcessImageNameW(proc,0,buf,&n))
            dirs.insert(QFileInfo(QString::fromWCharArray(buf,int(n))).absolutePath());
        CloseHandle(proc);
    }while(Process32NextW(snap,&e));
    CloseHandle(snap);
    return dirs.size()==1?readConfig(*dirs.begin()+"/RAMSettings.ini"):Connection{};
}
static Joined lastJoin(const QByteArray& data){
    // Only the authenticated client's own successful join event can identify it.
    Joined result;
    static const QRegularExpression id(R"(\buserid:\s*([1-9][0-9]{0,18})\b)",QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression place(R"(\bplaceid:\s*([1-9][0-9]{0,18})\b)",QRegularExpression::CaseInsensitiveOption);
    for(qsizetype pos=0;(pos=data.indexOf("Report game_join_loadtime:",pos))>=0;){
        auto begin=pos?data.lastIndexOf('\n',pos-1)+1:0;
        auto end=data.indexOf('\n',pos);
        auto line=QString::fromLatin1(data.mid(begin,end<0?-1:end-begin));
        pos+=26;
        auto hit=id.match(line).captured(1);
        if(hit.isEmpty())continue;
        auto timestamp=QDateTime::fromString(line.left(24),Qt::ISODateWithMs);
        result={hit,place.match(line).captured(1),timestamp.isValid()?timestamp.toMSecsSinceEpoch():0};
    }
    return result;
}
QString joinId(const QByteArray& data){return lastJoin(data).name;}
Identity detect(Window w){
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,w.pid);
    if(!p)return {};
    FILETIME born{},a{},b{},c{};
    bool ok=GetProcessTimes(p,&born,&a,&b,&c);
    CloseHandle(p);
    if(!ok)return {};
    auto ticks=(quint64(born.dwHighDateTime)<<32)|born.dwLowDateTime;
    Identity out{QString("%1-%2").arg(w.pid).arg(ticks),{},{},0};
    QDir logs(qEnvironmentVariable("LOCALAPPDATA")+"/Roblox/logs");
    const auto files=logs.entryInfoList({"*_Player_?????_last.log","*_Player_?????.log"},QDir::Files,QDir::Time);
    for(const auto& file:files){
        auto delta=file.birthTime().toMSecsSinceEpoch()-(qint64(ticks/10000)-11644473600000LL);
        if(delta< -2000||file.size()==0)continue;
        // The timestamp only narrows the search. Windows must confirm the
        // PID and process creation time of the current file owner.
        DWORD session=0;WCHAR key[CCH_RM_SESSION_KEY+1]{};
        if(RmStartSession(&session,0,key)!=ERROR_SUCCESS)break;
        auto native=QDir::toNativeSeparators(file.absoluteFilePath()).toStdWString();
        LPCWSTR path=native.c_str();
        RM_PROCESS_INFO users[16]{};UINT needed=0,n=16;DWORD reason=0;
        bool found=false;
        if(RmRegisterResources(session,1,&path,0,nullptr,0,nullptr)==ERROR_SUCCESS&&
           RmGetList(session,&needed,&n,users,&reason)==ERROR_SUCCESS){
            for(UINT i=0;i<n;++i)if(users[i].Process.dwProcessId==w.pid&&
               CompareFileTime(&born,&users[i].Process.ProcessStartTime)==0)found=true;
        }
        RmEndSession(session);
        if(!found)continue;
        QFile in(file.absoluteFilePath());
        if(!in.open(QIODevice::ReadOnly))continue;
        // A long-running Home client can join several games through one log.
        // Scan backward in bounded overlapping blocks, retaining only the newest report.
        qint64 end=in.size();
        while(end>0){
            qint64 start=std::max<qint64>(0,end-256*1024);
            if(!in.seek(start))break;
            auto chunk=in.read(end-start);
            if(start>0){auto cut=chunk.indexOf('\n');if(cut>=0)chunk.remove(0,cut+1);}
            auto event=lastJoin(chunk);
            if(!event.name.isEmpty()){
                if(out.name.isEmpty()||event.at>out.at){
                    out.name=event.name;out.place=event.place;out.at=event.at;
                }
                break;
            }
            if(!start)break;
            end=start+4096;
        }
    }
    return out;
}

// One invitation per Windows user and experience, shared across updates.
QByteArray protectInvite(QByteArray input,bool encrypt){
    if(input.isEmpty())return {};
    DATA_BLOB src{DWORD(input.size()),reinterpret_cast<BYTE*>(input.data())},dst{};
    BOOL ok=encrypt?CryptProtectData(&src,L"WavePilot 105214520989640",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&dst)
                   :CryptUnprotectData(&src,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&dst);
    if(!ok)return {};
    QByteArray result(reinterpret_cast<char*>(dst.pbData),dst.cbData);
    SecureZeroMemory(dst.pbData,dst.cbData);LocalFree(dst.pbData);
    return result;
}
QString invitePath(){return qEnvironmentVariable("LOCALAPPDATA")+"/WavePilot4/private-105214520989640.bin";}
QString shareInvite(QString value);
QString readInvite(const QString& path){
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)||file.size()>16384)return {};
    auto code=QString::fromLatin1(protectInvite(file.readAll(),false));
    if(code.startsWith("https://"))return shareInvite(code);
    return QRegularExpression("^[A-Za-z0-9_-]{8,160}$").match(code).hasMatch()?code:QString{};
}
bool writeInvite(const QString& path,const QString& code){
    if(code.isEmpty())return !QFileInfo::exists(path)||QFile::remove(path);
    auto encrypted=protectInvite(code.toLatin1(),true);
    if(encrypted.isEmpty()||!QDir().mkpath(QFileInfo(path).absolutePath()))return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly)&&file.write(encrypted)==encrypted.size()&&file.commit();
}
QString shareInvite(QString value){
    value=value.trimmed();
    if(!value.contains("://"))value.prepend("https://");
    QUrl u(value,QUrl::StrictMode);
    QUrlQuery q(u);
    if(!u.isValid()||u.scheme()!="https"||!u.userInfo().isEmpty()||u.port()!=-1||
       (u.host()!="roblox.com"&&u.host()!="www.roblox.com")||
       (u.path()!="/share"&&u.path()!="/share/")||
       q.allQueryItemValues("type").size()!=1||q.allQueryItemValues("code").size()!=1||
       q.queryItemValue("type").compare("Server",Qt::CaseInsensitive))return {};
    auto code=q.queryItemValue("code");
    if(!QRegularExpression("^[A-Za-z0-9_-]{8,160}$").match(code).hasMatch())return {};
    return "https://www.roblox.com/share?code="+code+"&type=Server";
}
QString resolveInvite(bool priv,const QString& text,const QString& saved){
    if(!priv)return {};
    if(text.trimmed().isEmpty())return saved;
    if(text.contains("/share",Qt::CaseInsensitive))return shareInvite(text);
    auto numeric=QRegularExpression(R"rx(^(?:"?linkCode"?\s*:\s*)?"?([0-9]{8,64})"?,?$)rx").match(text.trimmed());
    if(numeric.hasMatch())return numeric.captured(1);
    return QRegularExpression("[?&]privateServerLinkCode=([A-Za-z0-9_-]{8,160})(?:&|#|$)").match(text.trimmed()).captured(1);
}
bool configure(QWidget* parent,vector<Job>& jobs,Profiles& profiles,bool priv,QSettings& settings){
    auto conn=config();
    auto roster=directory(conn);
    QDialog dlg(parent);dlg.setWindowTitle("RAM · восстановление после закрытия");
    QFormLayout form(&dlg);
    form.addRow(new QLabel("Сверьте ID и логины перед запуском. Проверьте строки с пометкой «по памяти».\n"
        "При Disconnected окно закроется автоматически. Перед ручным закрытием нажмите End.\n"
        "Запуск только через локальный Account Manager. Вход из Home отключён."));
    QSpinBox port;port.setRange(1024,65535);port.setValue(conn.port);
    form.addRow("Порт localhost",&port);
    QLineEdit pass,link;
    pass.setEchoMode(QLineEdit::Password);link.setEchoMode(QLineEdit::Password);
    if(conn.secret.isEmpty())form.addRow("Пароль API RAM (не Roblox)",&pass);
    else{
        port.setReadOnly(true);
        form.addRow(new QLabel("Параметры подключения получены из Account Manager"));
    }
    const auto inviteFile=invitePath();
    QString saved=priv?readInvite(inviteFile):QString{};
    QPushButton help("Другой способ · получить linkCode");
    help.setAutoDefault(false);
    QCheckBox remember("Запомнить ссылку на этом ПК");
    QPushButton forget("Забыть ссылку");
    if(priv){
        remember.setChecked(true);
        forget.setEnabled(QFileInfo::exists(inviteFile));
        forget.setAutoDefault(false);
        link.setPlaceholderText(saved.isEmpty()?"Полная ссылка share или linkCode":"Сохранена · вставьте другую для замены");
        form.addRow("Приватный сервер",&link);
        form.addRow(&help);
        QObject::connect(&help,&QPushButton::clicked,&dlg,[&]{
            if(!QDesktopServices::openUrl(QUrl("https://games.roblox.com/v1/games/105214520989640/private-servers?limit=100")))
                QMessageBox::information(&dlg,"Roblox","Откройте в браузере https://games.roblox.com/v1/games/105214520989640/private-servers?limit=100");
        });
        form.addRow(&remember,&forget);
        QObject::connect(&forget,&QPushButton::clicked,&dlg,[&]{
            if(!writeInvite(inviteFile,{})){
                QMessageBox::warning(&dlg,"RAM","Не удалось удалить сохранённую ссылку.");return;
            }
            saved.clear();link.clear();forget.setEnabled(false);
            link.setPlaceholderText("Полная ссылка share или linkCode");
        });
    }
    vector<QLineEdit*> names;
    vector<Identity> detected;
    for(auto& j:jobs){
        auto name=new QLineEdit(&dlg);names.push_back(name);
        auto id=detect(j.window);
        auto key="ramProfile/"+QString::number(j.opt.slot);
        auto value=settings.value(key+"/name").toString();
        QString note;
        if(!id.name.isEmpty()){
            value=id.name;note="ID из игры";
            for(auto& [login,uid]:roster)if(uid==id.name){value=login;note="ID подтверждён";break;}
        }
        else if(!value.isEmpty())note=(!id.key.isEmpty()&&settings.value(key+"/process").toString()==id.key)?"сохранён":"по памяти";
        else note="введите логин";
        name->setText(value);
        detected.push_back(id);
        form.addRow(QString("№%1 · PID %2 · %3").arg(j.opt.slot).arg(j.window.pid).arg(note),name);
    }
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dlg,&QDialog::accept);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    form.addRow(&buttons);
    while(dlg.exec()==QDialog::Accepted){
        auto code=resolveInvite(priv,link.text(),saved);
        auto secret=conn.secret.isEmpty()?pass.text():conn.secret;
        if(priv&&code.isEmpty()){
            QMessageBox::warning(&dlg,"Приватный сервер","Вставьте полную ссылку roblox.com/share?code=…&type=Server, ссылку с privateServerLinkCode или числовой linkCode.");
            continue;
        }
        if(secret.size()<6){
            QMessageBox::warning(&dlg,"RAM","Нужен пароль локального API Account Manager от 6 символов.");continue;
        }
        // The user may supply credentials or change the port in this dialog.
        roster=directory({secret,false,false,port.value()});
        if(roster.empty()){
            QMessageBox::warning(&dlg,"RAM","Список профилей недоступен. Проверьте пароль, порт и Allow Get Accounts.");
            continue;
        }
        std::set<QString> used;
        profiles.clear();
        for(size_t i=0;i<jobs.size();++i){
            auto n=names[i]->text().trimmed();
            auto uid=detected[i].name;
            if(uid.isEmpty()||!used.insert(uid).second)break;
            if(n==uid)for(const auto& [login,id]:roster)if(id==uid){n=login;break;}
            if(!roster.contains(n.toLower())||roster.at(n.toLower())!=uid)break;
            profiles[jobs[i].opt.slot]={n,secret,code,port.value(),uid};
        }
        if(profiles.size()!=jobs.size()){
            QMessageBox::warning(&dlg,"RAM","Логин не совпал с User ID окна или вход ещё не подтверждён. Дождитесь загрузки игры.");continue;
        }
        if(priv&&(!remember.isChecked()||saved!=code)&&
           !writeInvite(inviteFile,remember.isChecked()?code:QString{})){
            QMessageBox::warning(&dlg,"RAM","Не удалось обновить сохранённую ссылку. Проверьте доступ к папке данных.");continue;
        }
        settings.remove("ramProfile");
        for(size_t i=0;i<jobs.size();i++){
            auto key="ramProfile/"+QString::number(jobs[i].opt.slot);
            settings.setValue(key+"/name",profiles.at(jobs[i].opt.slot).name);
            settings.setValue(key+"/process",detected[i].key);
        }
        settings.sync();
        for(auto& j:jobs){j.opt.rejoin=false;j.opt.privateServer=false;}
        return true;
    }
    return false;
}
void bindProfiles(vector<Job>& jobs,const Profiles& profiles,Logger log){
    auto q=std::make_shared<Queue>();
    for(auto& j:jobs)q->clients[j.opt.slot]=j.window.pid;
    for(auto& j:jobs)if(profiles.contains(j.opt.slot)){
        auto r=std::make_shared<Recovery>();
        r->slot=j.opt.slot;r->q=q;r->log=log;r->request=profiles.at(r->slot);
        j.abortClose=[r]{
            if(r->q->owner==r->slot){r->q->owner=0;r->q->next=now()+5;}
            r->closing=0;r->parent={};
        };
        j.confirmClose=[r](Window w){
            return r->q->owner==r->slot&&r->closing==w.pid&&alive(w)&&
                !r->request.expectedId.isEmpty()&&detect(w).name==r->request.expectedId&&
                GetForegroundWindow()==HWND(w.id);
        };
        j.closeFault=[r](Window w){return r->closeFault(w);};
        j.recover=[r](Window w)->std::optional<Window>{
            try{return r->poll(w);}
            catch(...){return r->fail("ошибка восстановления окна");}
        };
    }
}
// Keep UI slots and map assignments even when a profile fails partway through.
// One repair pass only for clients we positively identified and then lost.
template<class Open,class Online>
static vector<Job> startSelected(const vector<Job>& jobs,bool repair,Open open,Online online,Logger log){
    vector<Job> ready;
    for(auto j:jobs){
        j.window=open(j.opt.slot);
        if(j.window.id)ready.push_back(j);
    }
    if(repair){
        vector<size_t> lost;
        for(size_t i=0;i<ready.size();++i)if(!online(ready[i].window))lost.push_back(i);
        for(auto i:lost){
            auto& j=ready[i];
            log(j.opt.slot,"RAM · подтверждённое окно исчезло до расстановки, проверяю этот профиль ещё раз");
            j.window=open(j.opt.slot);
        }
    }
    std::erase_if(ready,[&](auto& j){
        if(j.window.id&&online(j.window))return false;
        log(j.opt.slot,"RAM · окно исчезло до расстановки, проверьте Multi Roblox и автозакрытие");return true;
    });
    return ready;
}
uintptr_t launchBatch(vector<Job>& jobs,Profiles& profiles,Logger log,const std::atomic<bool>& stop){
    if(jobs.empty())throw Lost("RAM · выберите аккаунты");
    auto check=[&]{if(stop||(GetAsyncKeyState(VK_END)&0x8000))throw Stopped{};};
    auto conn=config();
    if(jobs.size()>1&&conn.autoClose)log(0,"RAM · AutoCloseLastProcess включён, при замене окон отключите в менеджере");
    if(jobs.size()>1&&!conn.multi)log(0,"RAM · проверьте Multi Roblox до запуска клиентов");
    auto ids=directory(conn);
    if(ids.empty())throw Lost("RAM · GetAccountsJson не вернул User ID. Проверьте Allow Get Accounts");
    std::set<QString> requested;
    const auto selected=jobs.size();
    for(auto& j:jobs){
        auto& req=profiles.at(j.opt.slot);
        req.expectedId.clear();
        auto it=ids.find(req.name.toLower());
        if(it!=ids.end()&&requested.insert(it->second).second)req.expectedId=it->second;
    }
    std::map<int,qint64> pending;
    auto open=[&](int slot)->Window{
        pending.erase(slot);
        check();
        auto& req=profiles.at(slot);
        if(req.expectedId.isEmpty()){
            log(slot,"RAM · нет уникального User ID, пропускаю профиль");return {};
        }
        if(occupied(activeIds(processes()),req.expectedId)){
            log(slot,"RAM · профиль уже в игре, второй запуск отменён · для открытого окна используйте F7");
            return {};
        }
        Recovery r;
        r.slot=slot;r.request=req;r.log=log;r.q=std::make_shared<Queue>();
        for(;;){
            check();auto result=r.poll(std::nullopt);
            if(result){
                if(result->id)log(slot,"RAM · User ID подтверждён · PID "+std::to_string(result->pid));
                else {
                    if(r.sentUtc>0)pending[slot]=r.sentUtc;
                    log(slot,"RAM · профиль пропущен, продолжаю очередь");
                }
                return *result;
            }
            Sleep(150);
        }
    };
    auto ready=startSelected(jobs,conn.multi&&!conn.autoClose,open,alive,log);
    // A slow first profile can finish loading while the next slot is being launched.
    // Reconcile twice without issuing another command, then validate the whole batch.
    if(!pending.empty()){
        auto collect=[&]{
            check();
            std::map<int,vector<std::pair<Window,QString>>> seen;
            for(auto w:enumerate()){
                auto user=detect(w);
                for(auto [slot,since]:pending)
                    if(freshJoin(user,profiles.at(slot).expectedId,since)&&alive(w))
                        seen[slot].emplace_back(w,user.name);
            }
            std::map<int,Window> matches;
            for(auto& [slot,candidates]:seen){
                auto w=uniqueMatch(candidates,profiles.at(slot).expectedId);
                if(w.id)matches.emplace(slot,w);
            }
            return matches;
        };
        auto first=collect();
        if(!first.empty()){
            for(int i=0;i<10;++i){check();Sleep(100);}
            auto second=collect();
            for(auto j:jobs){
                auto slot=j.opt.slot;
                if(!first.contains(slot)||!second.contains(slot))continue;
                j.window=second.at(slot);
                if(j.window.id!=first.at(slot).id||j.window.pid!=first.at(slot).pid)continue;
                log(slot,"RAM · подтверждён поздний вход · PID "+std::to_string(j.window.pid));
                ready.push_back(j);
            }
            std::sort(ready.begin(),ready.end(),[](auto& a,auto& b){return a.opt.slot<b.opt.slot;});
        }
    }
    // A later launch can redirect or replace an earlier client in the same process.
    std::set<DWORD> assigned;
    std::erase_if(ready,[&](auto& j){
        auto identity=detect(j.window);
        if(alive(j.window)&&identity.name==profiles.at(j.opt.slot).expectedId&&assigned.insert(j.window.pid).second)return false;
        log(j.opt.slot,"RAM · привязка изменилась во время запуска, исключаю только эту строку");
        return true;
    });
    log(0,"RAM · подтверждено окон "+std::to_string(ready.size())+" из "+std::to_string(selected));
    if(ready.empty())throw Lost("RAM · нет подтверждённых окон для запуска");
    jobs=std::move(ready);
    check();tileWindows(jobs);check();
    auto owner=uintptr_t(GetForegroundWindow());
    auto hasFocus=[&]{return std::any_of(jobs.begin(),jobs.end(),[&](const Job& j){return j.window.id==owner;});};
    if(!hasFocus()){
        SetForegroundWindow(HWND(jobs.front().window.id));Sleep(220);owner=uintptr_t(GetForegroundWindow());
        if(!hasFocus())
            throw Lost("RAM · активируйте выбранный Roblox и продолжите через F7");
    }
    return owner;
}
bool schedulerTest(){
    struct Fake:IO{
        vector<Job> seen;
        void selectClients(const vector<Job>& v)override{seen=v;}
        bool closed(const Window& w)override{return w.pid==102;}
        void checkFocus()override{throw Stopped{};}
        void activate(const Window&,bool)override{throw Stopped{};}
        Mat grab(const Window&,bool)override{return {};}
        void aim(P)override{throw Stopped{};}
        void press(P)override{throw Stopped{};}
        void view(int,int,int)override{throw Stopped{};}
        void wait(int)override{throw Stopped{};}
        string backend()override{return "test";}
    } fake;
    vector<Job> jobs(6);
    for(unsigned i=0;i<6;i++){
        jobs[i].window={1+i,101+i,int(i)*800,0,800,600};
        jobs[i].opt.slot=i+1;jobs[i].opt.world=1;jobs[i].opt.level=i+1;
    }
    jobs[1].recover=[](Window w)->std::optional<Window>{w.id=88;w.pid=777;return w;};
    std::atomic<bool> stop=false;
    try{run(fake,jobs,stop,[](int,const string&){},{});}catch(const Stopped&){}
    if(fake.seen.size()!=6)return false;
    for(int i=0;i<6;i++){
        auto expected=jobs[i].window;
        if(i==1){expected.pid=777;expected.id=88;}
        if(fake.seen[i].window!=expected||fake.seen[i].opt.slot!=i+1||fake.seen[i].opt.level!=i+1)return false;
    }
    return true;
}
bool test(){
    auto exe=QStringLiteral("C:/Program Files/RobloxPlayerBeta.exe");
    auto cmd="\""+exe+"\" --launch-to-tray";
    if(!trayOnly(cmd,exe)||trayOnly(cmd+" --game",exe)||trayOnly(cmd,exe+"2")||
       !withinClose({1,0},{2,0},{3,0})||withinClose({3,0},{2,0},{5,0})||withinClose({1,0},{4,0},{3,0}))return false;
    if(qEnvironmentVariableIsSet("WP_RC6_TRAY_PROBE")){
        int n=0;
        for(auto pid:processes()){
            std::shared_ptr<void> proc(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid),CloseHandle);
            if(!proc||trayWindow(pid))continue;
            auto path=executable(proc.get());
            auto check=std::async(std::launch::async,isTrayCommand,pid,path);
            n+=check.get();
        }
        fprintf(stderr,"RC6: read-only tray command matches %d\n",n);
    }
    auto ids=parseIds(R"([{"Username":"One","UserID":12345678901},{"Username":"Nine","UserID":"9876543210"}])");
    if(ids.size()!=2||ids["one"]!="12345678901"||ids["nine"]!="9876543210")return false;
    vector<std::pair<Window,QString>> seen={{{1,111},ids["nine"]},{{2,222},ids["one"]}};
    if(uniqueMatch(seen,ids["one"]).pid!=222||uniqueMatch(seen,ids["nine"]).pid!=111||
       uniqueMatch(seen,"").id||uniqueMatch(seen,"111").id)return false;
    seen.push_back({{3,333},ids["nine"]});
    if(uniqueMatch(seen,ids["nine"]).id)return false;

    if(!occupied({{777,ids["one"]}},ids["one"])||occupied({{777,ids["one"]}},ids["nine"]))return false;
    for(bool repair:{false,true}){
        vector<Job> batch(3);vector<int> requests;
        for(int i=0;i<3;i++){batch[i].opt.slot=i+1;batch[i].opt.level=5-i;}
        auto ready=startSelected(batch,repair,[&](int slot)->Window{
            requests.push_back(slot);
            if(slot==2)return {}; // No identity, never repeat the launch command.
            if(slot==3)return {333,222};
            return requests.size()==1?Window{777,111}:Window{778,444};
        },[](Window w){return w.pid!=111;},[](int,const string&){});
        if(ready.size()!=size_t(1+repair)||ready.back().opt.slot!=3||ready.back().opt.level!=3||
           ready.back().window.pid!=222)return false;
        if(repair&&(ready.front().window.pid!=444||requests!=vector<int>{1,2,3,1}))return false;
        if(!repair&&requests!=vector<int>{1,2,3})return false;
    }
    auto event=lastJoin("2026-12-29T16:20:01.000Z [FLog] Report game_join_loadtime: placeid:55, userid:999\n"
                        "2026-12-29T16:24:21.396Z,1 Report game_join_loadtime: placeid:105214520989640, userid:9876543210\n"
                        "other userid:333\n");
    Identity recent{"reused",event.name,event.place,event.at};
    auto sent=QDateTime::fromString("2026-12-29T16:24:03.200Z",Qt::ISODateWithMs).toMSecsSinceEpoch();
    if(!freshJoin(recent,ids["nine"],sent)||freshJoin(recent,ids["one"],sent)||
       freshJoin(recent,ids["nine"],sent+20000)||freshJoin({"old",event.name,"123",event.at},ids["nine"],sent))return false;
    Queue locked;locked.clients={{1,888},{2,111}};
    if(!locked.reserved(1,111)||locked.reserved(1,888)||locked.reserved(1,222))return false;
    if(auto path=qEnvironmentVariable("WP_RC2_RAM_LOG");!path.isEmpty()){
        QFile fixture(path);
        if(!fixture.open(QIODevice::ReadOnly))return false;
        auto real=lastJoin(fixture.readAll());
        if(real.name.isEmpty()||real.at<=sent||real.place!="105214520989640")return false;
        fprintf(stderr,"RAM: verified the delayed join timestamp and place in the local replay\n");
    }
    locked.owner=2;
    if(!locked.busy(1)||locked.busy(2))return false;
    if(!schedulerTest())return false;
    if(parseAccounts("Alice")!=QStringList{"Alice"}||
       parseAccounts("Alice, bob,ALICE,")!=QStringList{"Alice","bob"}||
       !parseAccounts("Alice,invalid name").isEmpty()||!parseAccounts("").isEmpty())return false;
    if(qEnvironmentVariableIsSet("WP_TEST_RAM_LOCAL")&&!available(config().port))return false;
    QTemporaryDir tmp;
    if(!tmp.isValid())return false;
    QString shortUrl="https://www.roblox.com/share?code=1234567890123456&type=Server";
    if(resolveInvite(true,shortUrl,"previous")!=shortUrl||
       resolveInvite(true,"123456789012","")!="123456789012"||
       resolveInvite(true,"\"linkCode\": \"123456789012\",","")!="123456789012"||
       !resolveInvite(true,"\"id\": 123456789012","").isEmpty())return false;
    auto path=tmp.filePath("invite.bin");
    QString one="sample_link_123",two="second_link_456";
    Request shared{"sample","abc&123",shortUrl};
    if(QUrlQuery(QUrl("http://localhost"+shared.path())).queryItemValue("JobId",QUrl::FullyDecoded)!=shortUrl||
       !resolveInvite(true,"https://other.example/share?code=12345678&type=Server","").isEmpty()||
       !resolveInvite(true,"https://roblox.com/share?code=12345678&type=Profile","").isEmpty()||
       !writeInvite(path,shortUrl)||readInvite(path)!=shortUrl)return false;
    if(!writeInvite(path,one)||readInvite(path)!=one)return false;
    QFile raw(path);
    if(!raw.open(QIODevice::ReadOnly)||raw.readAll().contains(one.toLatin1()))return false;
    raw.close();
    if(resolveInvite(true,"",readInvite(path))!=one||!resolveInvite(false,"",one).isEmpty()||
       !resolveInvite(true,"invalid",one).isEmpty()||
       resolveInvite(true,"https://www.roblox.com/games/105214520989640?privateServerLinkCode="+two,one)!=two||
       !writeInvite(path,two)||readInvite(path)!=two||!writeInvite(path,{})||QFileInfo::exists(path))return false;
    auto ini=tmp.filePath("RAMSettings.ini");
    QFile sample(ini);
    if(!sample.open(QIODevice::WriteOnly))return false;
    sample.write("[Developer]\nEnableWebServer=true\n[WebServer]\nAllowLaunchAccount=true\nWebServerPort=7998\nPassword=example123\nAllowExternalConnections=false\n");
    sample.close();
    auto cfg=readConfig(ini);
    if(cfg.port!=7998||cfg.secret!="example123")return false;
    if(joinId("userid:111\nReport game_join_loadtime: placeid:55, userid:12345678901\nother userid:44")!="12345678901"||
       !joinId("player userid:567").isEmpty())return false;
    Request priv{"sample","abc&123","123456789"};
    auto q=priv.path();
    if(!q.contains("JoinVIP=true")||!q.contains("privateServerLinkCode%3D")||!q.contains("abc%26123"))return false;
    priv.code.clear();
    if(priv.path().contains("JobId"))return false;
    vector<Job> jobs(2);jobs[0].opt.slot=1;jobs[1].opt.slot=2;
    bindProfiles(jobs,{{2,priv}},[](int,const string&){});
    if(jobs[0].recover||!jobs[1].recover||!jobs[1].closeFault)return false;
    auto invalid=jobs[1].recover({});
    return invalid&&invalid->id==0;
}
}
