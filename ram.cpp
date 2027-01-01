#include "ram.hpp"
#include <windows.h>
#include <winhttp.h>
#include <wbemidl.h>
#include <tlhelp32.h>
#include <restartmanager.h>
#include <wincrypt.h>
#include <future>
#include <mutex>
#include <thread>
#include <condition_variable>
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
// Only retain a read handle to a log whose owner Windows verified. The
// client may unlink that file during another launch. Never block its removal.
struct JoinLog {
    std::shared_ptr<void> file;
    QString process;
    uintptr_t hwnd=0;
    qint64 joined=0;
    bool same(const Identity& current,Window w)const{
        return file&&hwnd&&hwnd==w.id&&!process.isEmpty()&&current.key==process&&joined>0;
    }
    QByteArray tail()const{
        if(!file)return {};
        LARGE_INTEGER size{},at{};
        if(!GetFileSizeEx(file.get(),&size)||size.QuadPart<=0)return {};
        at.QuadPart=std::max<LONGLONG>(0,size.QuadPart-1024*1024);
        if(!SetFilePointerEx(file.get(),at,nullptr,FILE_BEGIN))return {};
        QByteArray bytes(int(size.QuadPart-at.QuadPart),Qt::Uninitialized);
        DWORD got=0;
        if(!ReadFile(file.get(),bytes.data(),DWORD(bytes.size()),&got,nullptr))return {};
        bytes.truncate(got);return bytes;
    }
};
static Joined lastJoin(const QByteArray&);
Identity detect(Window w,JoinLog* keep=nullptr);
static bool fromRetained(Identity& current,const JoinLog& anchor,Window w,const Joined& last,const QString& expected){
    if(!current.name.isEmpty()||!anchor.same(current,w)||expected.isEmpty()||
       last.name!=expected||last.at<anchor.joined)return false;
    current.name=last.name;current.place=last.place;current.at=last.at;return true;
}
static string connectionTrace(const QByteArray& data){
    auto start=data.lastIndexOf("Report game_join_loadtime:");
    auto lost=data.lastIndexOf("Lost connection to the game server");
    const QByteArray marker="setting replicator disconnect reason to ";
    auto pos=data.lastIndexOf(marker);
    if(pos>start&&pos>lost){
        auto code=data.mid(pos+marker.size(),3);
        if(code=="264"||code=="277"||code=="278")
            return " · журнал клиента · код отключения "+code.toStdString();
    }
    if(lost>start)return " · клиент сообщил о потере связи с сервером";
    if(start>=0)return " · журнал содержит успешное подключение";
    return {};
}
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
static bool deferRepeat(const Pids& before,const Pids& live,const std::map<DWORD,QString>& known){
    for(auto pid:live)if(!before.contains(pid)&&!known.contains(pid))return true;
    return false;
}
static LaunchReply launch(Request r,std::shared_ptr<std::atomic<bool>> cancel,std::optional<Pids> original){
    // A profile may have been renamed, removed or rebound since the UI opened.
    auto roster=directory({r.pass,false,false,r.port});
    auto entry=roster.find(r.name.toLower());
    if(r.expectedId.isEmpty()||entry==roster.end()||entry->second!=r.expectedId)return {0,false,true};
    auto live=processes();auto known=activeIds(live);
    if(occupied(known,r.expectedId)||*cancel||(GetAsyncKeyState(VK_END)&0x8000))return {0,false,true};
    if(original){
        // A new player may already be starting but its log has no ID yet.
        // Include hidden clients once, then block on visible unknowns.
        for(auto w:enumerate())if(!known.contains(w.pid))return {0,false,true};
        if(deferRepeat(*original,processes(),known))return {0,false,true};
    }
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
    JoinLog journal;
    Identity confirmed(Window w){
        JoinLog latest;
        auto id=detect(w,&latest);
        if(!alive(w))return {};
        if(!id.name.isEmpty()){
            if(id.name!=request.expectedId)journal={};
            else if(latest.file)journal=std::move(latest);
        }else if(journal.same(id,w)&&fromRetained(id,journal,w,lastJoin(journal.tail()),request.expectedId)){
            log(slot,"RAM · повторно сверил вход по открытому журналу того же процесса");
        }
        return id;
    }
    ParentExit parent;
    std::future<Cleanup> tray;
    Identity requestedJoin;
    uintptr_t closeWindow=0;
    bool forceChecked=false;
    std::future<Identity> recheck;
    bool checkedTray=false;
    std::shared_ptr<Queue> q;
    Request request;
    int slot=0,count=0;
    Logger log;
    double since=0,sent=0,stable=0;
    Pids before;
    DWORD candidate=0;
    bool gridPrepared=false;
    std::shared_ptr<std::atomic<bool>> cancel=std::make_shared<std::atomic<bool>>(false);
    ~Recovery(){*cancel=true;}
    std::future<LaunchReply> response;
    struct Probe {Window window{};int visible=0,identified=0;JoinLog journal;};
    std::future<Probe> probe;
    qint64 sentUtc=0;
    bool initialBatch=false;
    static bool firstTimeout(double elapsed,int beforeCount,int seen,int identified,bool stable){
        // A new/unknown client may still be loading. Leave it the full join deadline.
        return elapsed>=30&&seen>=0&&seen==identified&&seen<=beforeCount&&!stable;
    }
    int seen=-1,matched=-1;
    double probeDue=0,lastSuccess=0;
    uintptr_t handle=0;
    bool warned=false,recovering=false;
    int retries=0;
    double retryAt=0;
    qint64 firstSentUtc=0;
    double replyAt=0;
    bool pendingResponse=false;
    static bool retryTimeout(double elapsed,double afterReply,bool ambiguous,int beforeCount,int seen,int identified,bool stable){
        // A slow LaunchAccount reply used to consume almost the whole
        // observation period. Allow delayed clients to claim their slot.
        return elapsed>=30&&afterReply>=(ambiguous?45.:15.)&&
               firstTimeout(elapsed,beforeCount,seen,identified,stable);
    }
    static int backoff(int misses){
        return misses==0?15:misses==1?30:misses==2?60:180;
    }
    std::optional<Window> fail(string msg){
        log(slot,"RAM · "+msg);
        if(q->owner==slot){q->owner=0;q->next=now()+5;}
        // An empty Window retires the session. A pending optional lets the
        // engine continue polling this slot without blocking the other five.
        if(recovering&&!request.expectedId.isEmpty()&&!*cancel){
            int delay=backoff(retries);
            retries=std::min(3,retries+1);
            retryAt=now()+delay;
            since=sent=stable=probeDue=0;
            seen=matched=-1;warned=gridPrepared=checkedTray=false;
            candidate=0;handle=0;
            log(slot,"RAM · повтор проверки и запуска через "+std::to_string(delay)+" с");
            return {};
        }
        return Window{};
    }
    double lastClose=0,identityNotice=0;
    DWORD closing=0;
    bool closeFault(Window w){
        if((count>=3&&now()-lastSuccess<300)||q->busy(slot)||now()<q->next||(lastClose&&now()-lastClose<60&&closing!=w.pid))return false;
        if(!available(request.port)||request.expectedId.isEmpty())return false;
        // Never close a different profile if a handle was recycled or the login changed.
        auto identity=confirmed(w);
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
        if(!verified.handle||q->reserved(slot,w.pid)||!PostMessageW(hwnd,WM_CLOSE,0,0))return false;
        if(!closing){
            parent=std::move(verified);requestedJoin=identity;closeWindow=w.id;forceChecked=false;
        }
        q->owner=slot;closing=w.pid;lastClose=now();q->next=lastClose+.75;
        return true;
    }
    static bool sameJoin(const Identity& old,const Identity& latest,const QString& expected){
        return !expected.isEmpty()&&old.name==expected&&latest.name==expected&&
               !old.key.isEmpty()&&old.key==latest.key&&old.at>0&&old.at==latest.at&&old.place==latest.place;
    }
    bool ownsClose(Window w,double t)const{
        auto it=q->clients.find(slot);
        return closing&&w.pid==closing&&closeWindow==w.id&&parent.pid==w.pid&&
               q->owner==slot&&it!=q->clients.end()&&it->second==w.pid&&!q->reserved(slot,w.pid)&&
               lastClose>0&&t-lastClose>=3&&t-lastClose<26&&!forceChecked&&!sent&&!*cancel;
    }
    // Called even if the HWND is unresponsive or has already disappeared.
    // The slow file-owner lookup runs outside the input loop.
    void finishClose(Window w){
        if(!ownsClose(w,now())||!parent.handle||WaitForSingleObject(parent.handle.get(),0)!=WAIT_TIMEOUT)return;
        if(!recheck.valid()){
            recheck=std::async(std::launch::async,[w]{return detect(w);});
            return;
        }
        if(recheck.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return;
        auto id=recheck.get();
        forceChecked=true;
        auto last=lastJoin(journal.tail());
        if(id.name.isEmpty())fromRetained(id,journal,w,last,request.expectedId);
        bool changed=!last.name.isEmpty()&&(last.name!=request.expectedId||last.at!=requestedJoin.at);
        if(changed||!sameJoin(requestedJoin,id,request.expectedId)||!available(request.port)){
            log(slot,"RAM · повторная проверка не пройдена, принудительное закрытие отменено");return;
        }
        // A newly visible window for this PID may be a new user session.
        for(auto other:enumerate())if(other.pid==w.pid&&other.id!=w.id)return;
        if(!alive(w)&&trayWindow(w.pid))return;
        bool sentKill=finishOriginal(parent,*cancel);
        log(slot,sentKill?"RAM · после 3 с отправлено завершение проверенного клиента, жду выхода":
                          "RAM · процесс завершился или недоступен для завершения");
    }
    std::optional<Window> poll(std::optional<Window> previous){
        // No previous window is valid only for the explicit initial launch.
        if(previous&&(!previous->id||!previous->pid))return Window{};
        recovering=previous.has_value();
        if(*cancel)return Window{};
        if(retryAt){
            if(now()<retryAt)return {};
            // Drain the expired attempt without blocking the input thread.
            if(probe.valid()){
                if(probe.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
                probe.get();
            }
            retryAt=0;
        }
        const Window old=previous.value_or(Window{});
        double t=now();
        if(!since){since=t;log(slot,previous?"RAM · окно закрыто, проверяю завершение процесса":"RAM · подготовка запуска");}
        if((previous&&t-since<.6)||t<q->next||q->busy(slot))return {};
        if(!sent){
            if(lastSuccess&&t-lastSuccess>=300)count=0;
            if(!previous&&count>=3)return fail("три частых перезапуска, проверьте профиль");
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
                if(t-lastClose<3)return {};
                if(!tray.valid()){
                    log(slot,"RAM · выход клиента подтверждён, проверяю его подпроцессы");
                    tray=std::async(std::launch::async,cleanRemainder,parent,cancel);
                    return {};
                }
                if(tray.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
                auto cleanup=tray.get();checkedTray=true;
                if(cleanup.handlers||cleanup.skipped)log(slot,"RAM · завершено CrashHandler "+
                    std::to_string(cleanup.handlers)+" · пропущено "+std::to_string(cleanup.skipped));
                int result=cleanup.tray;
                if(result)log(slot,result>0?"RAM · фоновый процесс --launch-to-tray завершён":
                    "RAM · фоновый процесс не подтверждён или занят, пропускаю");
            }
            std::optional<Pids> original;
            if(previous&&firstSentUtc)original=before;
            before=processes();
            if(before.contains(old.pid))return {};
            replyAt=0;pendingResponse=false;
            q->owner=slot;sent=t;if(!retries)++count;seen=matched=-1;sentUtc=0;
            log(slot,"RAM · запрашиваю запуск профиля");
            response=std::async(std::launch::async,launch,request,cancel,std::move(original));
            return {};
        }
        if(response.valid()){
            if(response.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};
            auto reply=response.get();
            replyAt=t;pendingResponse=!reply.status||reply.mismatched;
            // The profile may have joined during backoff. Only a fresh,
            // unique match for the original ID and game can resume this slot.
            if(reply.mismatched&&recovering&&firstSentUtc){
                sentUtc=firstSentUtc;
                log(slot,"RAM · повторный запуск не отправлен, сверяю поздний вход");
            }else{
            if(reply.mismatched)return fail("профиль уже открыт или RAM не подтвердил его User ID перед запуском");
            if(reply.status==401||reply.status==403)return fail("доступ отклонён, проверьте разрешение LaunchAccount");
            if(!firstSentUtc)firstSentUtc=reply.since;
            sentUtc=firstSentUtc;
            if(!reply.status)log(slot,"RAM · нет ответа, код WinHTTP "+std::to_string(reply.error)+" · проверяю вход без повторной команды");
            else log(slot,"RAM · HTTP "+std::to_string(reply.status)+(reply.confirmed?" · команда принята":" · ответ неоднозначен")+" · проверяю вход по User ID и игре");
            }
        }
        if(recovering&&retryTimeout(t-sent,t-replyAt,pendingResponse,int(before.size()),seen,matched,stable>0)&&
           !probe.valid()&&processes()==before)
            return fail(std::to_string(int(t-sent))+" с без подтверждения входа и без изменения списка процессов");
        if(initialBatch&&firstTimeout(t-sent,int(before.size()),seen,matched,stable>0)&&
           !probe.valid()&&processes()==before)
            return fail("30 с без нового клиента · перейду к другим профилям");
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
                    JoinLog current;
                    auto user=detect(w,&current);++result.visible;
                    if(!user.name.isEmpty())++result.identified;
                    if(freshJoin(user,id,since)&&alive(w)){
                        found.emplace_back(w,user.name);
                        result.journal=std::move(current);
                    }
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
            candidate=pid;handle=w.id;stable=t;gridPrepared=false;return {};
        }
        if(t-stable<1.)return {};
        if(previous&&q->reserved(slot,pid))return fail("процесс закреплён за другим окном, повторная привязка отменена");
        if(!previous)log(slot,before.contains(pid)?"RAM · подтверждён новый вход в существующем процессе":"RAM · подтверждён вход в новом процессе");
        if(!previous){journal=std::move(result.journal);q->owner=0;return w;}
        if(!gridPrepared&&(!(GetWindowLongPtrW(HWND(w.id),GWL_STYLE)&WS_CAPTION)||IsZoomed(HWND(w.id)))){
            if(!prepareGridWindow(w,slot,log,cancel.get()))return fail("не удалось восстановить оконный режим");
            gridPrepared=true;
            return {}; // Obtain fresh geometry and identity before restoring the original cell.
        }
        if(w.x!=old.x||std::abs(w.y-old.y)>1||w.w!=old.w||std::abs(w.h-old.h)>1){
            auto h=HWND(w.id);RECT rect{};DWORD actual=0;
            GetWindowThreadProcessId(h,&actual);
            if(actual!=pid||!GetWindowRect(h,&rect)||t-stable>10)return fail("проверьте размер нового окна");
            SetWindowPos(h,nullptr,rect.left+old.x-w.x,rect.top+old.y-w.y,
                rect.right-rect.left+old.w-w.w,rect.bottom-rect.top+old.h-w.h,SWP_NOZORDER|SWP_NOACTIVATE);
            return {};
        }
        // The successful async probe already verified the latest join and
        // returned its handle. No second blocking scan on the input thread.
        journal=std::move(result.journal);
        retries=0;retryAt=0;firstSentUtc=0;recovering=false;
        q->clients[slot]=pid;
        requestedJoin={};closeWindow=0;forceChecked=false;recheck={};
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
    // QSettings maps the INI [General] section to root keys.
    auto general=[&](QString key){return ini.value(key,ini.value("General/"+key,false)).toBool();};
    return {pass,general("AutoCloseLastProcess"),general("EnableMultiRbx"),port};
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
Identity detect(Window w,JoinLog* keep){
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
        std::shared_ptr<void> held;
        if(keep){
            auto h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                               nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(h!=INVALID_HANDLE_VALUE)held.reset(h,CloseHandle);
        }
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
                    if(keep)*keep={held,out.key,w.id,event.at};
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
void bindProfiles(vector<Job>& jobs,const Profiles& profiles,Logger log,TrayWatch* monitor){
    auto q=std::make_shared<Queue>();
    for(auto& j:jobs)q->clients[j.opt.slot]=j.window.pid;
    for(auto& j:jobs)if(profiles.contains(j.opt.slot)){
        auto r=std::make_shared<Recovery>();
        r->slot=j.opt.slot;r->q=q;r->log=log;r->request=profiles.at(r->slot);
        if(j.window.id&&alive(j.window)){
            if(auto held=r->request.verified;held&&held->hwnd==j.window.id)r->journal=*held;
            else{
                auto id=detect(j.window,&r->journal);
                if(id.name!=r->request.expectedId)r->journal={};
            }
            r->request.verified.reset();
        }
        j.connectionTrace=[r](Window w){
            if(w.id!=r->journal.hwnd||!alive(w))return string{};
            return connectionTrace(r->journal.tail());
        };
        j.finishClose=[r](Window w){
            try{r->finishClose(w);}
            catch(...){r->forceChecked=true;r->log(r->slot,"RAM · проверка процесса недоступна, жду штатного выхода");}
        };
        j.abortClose=[r]{
            if(r->q->owner==r->slot){r->q->owner=0;r->q->next=now()+5;}
            r->closing=0;r->parent={};
        };
        j.confirmClose=[r](Window w){
            return r->q->owner==r->slot&&r->closing==w.pid&&alive(w)&&
                !r->request.expectedId.isEmpty()&&r->confirmed(w).name==r->request.expectedId&&
                GetForegroundWindow()==HWND(w.id);
        };
        j.closeFault=[r](Window w){return r->closeFault(w);};
        j.recover=[r,monitor](Window w)->std::optional<Window>{
            try{
                auto next=r->poll(w);
                if(next&&next->id&&monitor)monitor->watch(*next,r->slot);
                return next;
            }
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
// Retry only a request we actually sent and could not bind. Missing IDs,
// pre-existing users and rejected credentials never enter this queue.
template<class Open>
static void retryMissing(const vector<Job>& jobs,vector<Job>& ready,const std::map<int,qint64>& pending,
                         bool enabled,Open open,Logger log){
    if(!enabled)return;
    for(auto j:jobs){
        int slot=j.opt.slot;
        if(!pending.contains(slot)||std::any_of(ready.begin(),ready.end(),
           [&](const Job& present){return present.opt.slot==slot;}))continue;
        log(slot,"RAM · повтор пропущенного профиля после основной очереди");
        j.window=open(slot);
        if(!j.window.id||std::any_of(ready.begin(),ready.end(),[&](const Job& known){
            return known.window.id==j.window.id||known.window.pid==j.window.pid;
        }))continue;
        ready.push_back(j);
    }
    std::sort(ready.begin(),ready.end(),[](auto& a,auto& b){return a.opt.slot<b.opt.slot;});
}
bool validSix(const Profiles& profiles){
    auto conn=config();
    if(profiles.size()!=6||conn.secret.isEmpty()||!conn.multi||conn.autoClose)return false;
    auto ids=directory(conn);
    std::set<QString> selected;
    for(auto& [slot,r]:profiles){
        auto it=ids.find(r.name.toLower());
        if(it==ids.end()||it->second.isEmpty()||!selected.insert(it->second).second)return false;
    }
    return true;
}
uintptr_t launchBatch(vector<Job>& jobs,Profiles& profiles,Logger log,const std::atomic<bool>& stop,TrayWatch* monitor,bool resume){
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
    if(resume&&(selected!=6||requested.size()!=6||!conn.multi||conn.autoClose))
        throw Lost("RAM · план изменился, отмена обновления");
    std::map<int,qint64> pending;
    std::map<int,int> attempts;
    auto open=[&](int slot)->Window{
        profiles.at(slot).verified.reset();
        check();
        auto& req=profiles.at(slot);
        if(req.expectedId.isEmpty()){
            log(slot,"RAM · нет уникального User ID, пропускаю профиль");return {};
        }
        if(resume){
            vector<std::pair<Window,QString>> found;
            for(auto w:enumerate())found.emplace_back(w,detect(w).name);
            auto existing=uniqueMatch(found,req.expectedId);
            if(existing.id&&alive(existing)){
                if(monitor)monitor->watch(existing,slot);
                log(slot,"RAM · подхвачено открытое окно по User ID");
                return existing;
            }
        }
        if(occupied(activeIds(processes()),req.expectedId)){
            log(slot,"RAM · профиль уже в игре, второй запуск отменён · для открытого окна используйте F7");
            return {};
        }
        if(++attempts[slot]>2)return {}; // retain original start time for late clients
        Recovery r;
        r.initialBatch=attempts[slot]==1&&jobs.size()>1;
        r.slot=slot;r.request=req;r.log=log;r.q=std::make_shared<Queue>();
        for(;;){
            check();auto result=r.poll(std::nullopt);
            if(result){
                if(result->id){
                    if(monitor)monitor->watch(*result,slot);
                    if(r.journal.file)req.verified=std::make_shared<JoinLog>(std::move(r.journal));
                    log(slot,"RAM · User ID подтверждён · PID "+std::to_string(result->pid));
                }
                else {
                    if(r.sentUtc>0)pending.try_emplace(slot,r.sentUtc);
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
        auto reconcile=[&]{
        auto first=collect();
        if(!first.empty()){
            for(int i=0;i<10;++i){check();Sleep(100);}
            auto second=collect();
            for(auto j:jobs){
                auto slot=j.opt.slot;
                if(!first.contains(slot)||!second.contains(slot)||std::any_of(ready.begin(),ready.end(),
                    [&](const Job& known){return known.opt.slot==slot;}))continue;
                j.window=second.at(slot);
                if(j.window.id!=first.at(slot).id||j.window.pid!=first.at(slot).pid)continue;
                if(monitor)monitor->watch(j.window,slot);
                log(slot,"RAM · подтверждён поздний вход · PID "+std::to_string(j.window.pid));
                ready.push_back(j);
            }
            std::sort(ready.begin(),ready.end(),[](auto& a,auto& b){return a.opt.slot<b.opt.slot;});
        }
        };
        reconcile();
        const auto missing=pending; // open() updates pending
        retryMissing(jobs,ready,missing,!conn.autoClose&&(conn.multi||ready.size()>=2||jobs.size()==1),
            [&](int slot)->Window{
                check();
                const auto& id=profiles.at(slot).expectedId;
                // Do not race a late client or a second profile with an unknown owner.
                auto live=activeIds(processes());
                if(occupied(live,id))return {};
                for(auto w:enumerate())if(!live.contains(w.pid)){
                    log(slot,"RAM · есть окно с неподтверждённым владельцем, повтор отменён");return {};
                }
                return open(slot);
            },log);
        if(!pending.empty())reconcile();
    }
    // A later launch can redirect or replace an earlier client in the same process.
    std::set<DWORD> assigned;
    std::erase_if(ready,[&](auto& j){
        JoinLog current;
        auto identity=detect(j.window,&current);
        auto& req=profiles.at(j.opt.slot);
        if(req.verified&&identity.name.isEmpty()&&req.verified->same(identity,j.window))
            fromRetained(identity,*req.verified,j.window,lastJoin(req.verified->tail()),req.expectedId);
        if(alive(j.window)&&identity.name==req.expectedId&&assigned.insert(j.window.pid).second){
            if(current.file)req.verified=std::make_shared<JoinLog>(std::move(current));
            return false;
        }
        req.verified.reset();
        log(j.opt.slot,"RAM · привязка изменилась во время запуска, исключаю только эту строку");
        return true;
    });
    log(0,"RAM · подтверждено окон "+std::to_string(ready.size())+" из "+std::to_string(selected));
    if(ready.empty())throw Lost("RAM · нет подтверждённых окон для запуска");
    jobs=std::move(ready);
    if(resume){
        for(auto& j:jobs){
            check();
            if(alive(j.window))SetWindowPos(HWND(j.window.id),HWND_TOP,0,0,0,0,
                SWP_NOACTIVATE|SWP_NOMOVE|SWP_NOSIZE|SWP_ASYNCWINDOWPOS);
        }
        Sleep(180);
    }
    check();tileWindows(jobs,log,&stop);check();
    auto owner=uintptr_t(GetForegroundWindow());
    auto hasFocus=[&]{return std::any_of(jobs.begin(),jobs.end(),[&](const Job& j){return j.window.id==owner;});};
    if(!hasFocus()){
        for(const auto& j:jobs){
            check();
            DWORD pid=0;auto h=HWND(j.window.id);GetWindowThreadProcessId(h,&pid);
            if(pid!=j.window.pid)continue;
            SetForegroundWindow(h);Sleep(180);owner=uintptr_t(GetForegroundWindow());
            if(hasFocus())break;
        }
        if(!hasFocus())
            throw Lost("RAM · активируйте выбранный Roblox и продолжите через F7");
    }
    return owner;
}
bool schedulerTest(){
    {
        Recovery r;r.q=std::make_shared<Queue>();r.slot=1;r.request.expectedId="42";
        r.log=[](int,const string&){};
        for(int i=1;i<=6;++i)r.q->clients[i]=100+i;
        auto clients=r.q->clients;
        if(!r.fail("initial"))return false;
        Window old{};old.id=1;old.pid=101;
        r.recovering=true;r.firstSentUtc=123;
        for(int seconds:{15,30,60,180,180}){
            r.q->owner=1;r.sent=1;r.checkedTray=true;
            auto start=now();
            if(r.fail("timeout")||r.retryAt<start+seconds||r.retryAt>now()+seconds||
               r.q->owner||r.checkedTray||r.sent||r.poll(old)||r.firstSentUtc!=123||
               r.q->clients!=clients)return false;
        }
        r.q->owner=2;
        if(r.fail("busy")||r.q->owner!=2)return false;
        *r.cancel=true;
        if(!r.poll(old)||!r.fail("cancelled"))return false;
        if(Recovery::retryTimeout(31,4,true,5,5,5,false)||
           Recovery::retryTimeout(31,6,false,5,5,5,false)||
           !Recovery::retryTimeout(72,46,true,5,5,5,false)||
           !Recovery::retryTimeout(31,20,false,5,5,5,false)||
           Recovery::retryTimeout(72,46,true,5,6,5,false)||
           Recovery::retryTimeout(72,46,true,5,5,5,true)||
           !deferRepeat({1,2},{1,2,3},{{1,"a"},{2,"b"}})||
           deferRepeat({1,2},{1,2,3},{{1,"a"},{2,"b"},{3,"c"}}))return false;
        fprintf(stderr,"RC20: slow RAM response, new unknown PID, identified peer, stable join OK\n");
        fprintf(stderr,"RC19: startup vs recovery, 15/30/60/180/180s, late join timestamp, 5 peers, cancellation OK\n");
    }
    {
        QTemporaryDir tmp;if(!tmp.isValid())return false;
        QFile file(tmp.filePath("general.ini"));
        if(!file.open(QIODevice::WriteOnly))return false;
        file.write("[General]\nEnableMultiRbx=true\nAutoCloseLastProcess=false\n[Developer]\nEnableWebServer=true\n[WebServer]\nAllowLaunchAccount=true\nPassword=fixture\n");
        file.close();auto conn=readConfig(file.fileName());
        if(!conn.multi||conn.autoClose)return false;
    }
    {
        JoinLog anchor{std::make_shared<int>(0),"77-1000",101,200};
        Identity missing{"77-1000",{},{},0};
        Joined line{"42","100",210};
        if(fromRetained(missing,anchor,{102,77},line,"42")||
           fromRetained(missing,anchor,{101,77},line,"41")||
           fromRetained(missing,anchor,{101,77},{"42","100",190},"42"))return false;
        missing.key="77-1001";
        if(fromRetained(missing,anchor,{101,77},line,"42"))return false;
        missing.key=anchor.process;
        if(!fromRetained(missing,anchor,{101,77},line,"42")||
           fromRetained(missing,anchor,{101,77},line,"42"))return false;
        if(connectionTrace("Lost connection to the game server").empty()||
           !connectionTrace("no event").empty())return false;
        for(auto code:{"264","277","278"}){
            auto disconnect=QByteArray("Client:Disconnect setting replicator disconnect reason to ")+code;
            if(connectionTrace(disconnect).find(code)==string::npos||
               connectionTrace(disconnect+"\nReport game_join_loadtime:").find(code)!=string::npos)return false;
        }
    }
    {
        // A launcher may remove the file name between two player starts.
        // Test an actual Windows handle without touching any Roblox log.
        QTemporaryDir tmp;
        if(!tmp.isValid())return false;
        QString name=tmp.filePath("trial.log");
        QFile f(name);
        if(!f.open(QIODevice::WriteOnly))return false;
        QByteArray event="2026-12-30T12:00:00.000Z Report game_join_loadtime: userid: 42 placeid: 100\n";
        if(f.write(event)!=event.size())return false;
        f.close();
        auto path=QDir::toNativeSeparators(name).toStdWString();
        HANDLE h=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                             nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(h==INVALID_HANDLE_VALUE)return false;
        JoinLog log;log.file.reset(h,CloseHandle);
        if(!DeleteFileW(path.c_str())||log.tail()!=event||lastJoin(log.tail()).name!="42")return false;
    }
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
    {
        Recovery r;r.slot=1;r.q=std::make_shared<Queue>();r.q->owner=1;
        r.closing=r.parent.pid=r.q->clients[1]=1001;r.closeWindow=23;r.lastClose=100;
        Window original{23,1001};
        if(r.ownsClose(original,102.99)||!r.ownsClose(original,103)||r.ownsClose(original,130)||
           r.ownsClose({23,1002},104)||r.ownsClose({25,1001},104))return false;
        r.q->clients[2]=1001;if(r.ownsClose(original,104))return false;
        r.q->clients[2]=1002;r.q->owner=2;if(r.ownsClose(original,104))return false;
        r.q->owner=1;*r.cancel=true;if(r.ownsClose(original,104))return false;
        Identity first{"1001-999","1234","place",55},other=first;
        if(!Recovery::sameJoin(first,first,"1234"))return false;
        other.at++;if(Recovery::sameJoin(first,other,"1234"))return false;
        other=first;other.name="1235";if(Recovery::sameJoin(first,other,"1234"))return false;
        other=first;other.key="1001-1000";if(Recovery::sameJoin(first,other,"1234"))return false;
        auto child=[](QString file,DWORD owner,DWORD born){
            return handlerOf("C:\\v\\RobloxPlayerBeta.exe",file,101,owner,{10,0},{born,0},{50,0});
        };
        auto crash=QStringLiteral("C:\\v\\RobloxCrashHandler.exe");
        if(!child(crash,101,11)||child(crash,102,11)||child(crash,101,9)||child(crash,101,51)||
           child("C:\\other\\RobloxCrashHandler.exe",101,11)||child("C:\\v\\RobloxPlayerBeta.exe",101,11))return false;
        fprintf(stderr,"RC12: owner, PID reuse, rejoin, 3s grace, child path, cancellation OK\n");
    }
    {
        TrayCandidate original{401,{225,0},{}},reused{401,{226,0},{}},peer{402,{225,0},{}};
        if(!sameCandidate(original,original)||sameCandidate(original,reused)||sameCandidate(original,peer)||
           !exitChild({100,0},{225,0},{250,0})||exitChild({230,0},{225,0},{250,0})||
           exitChild({100,0},{260,0},{250,0})||exitChild({100,0},{225,0},{130000250,0}))return false;
        TrayWatch monitor([](int,const string&){});
        monitor.watch({},1);monitor.cancel();
        fprintf(stderr,"RC13.2: exited parent, child birth, unrelated/reused PID, shutdown OK\n");
    }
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
    {
        if(Recovery::firstTimeout(29,0,0,0,false)||!Recovery::firstTimeout(31,0,0,0,false)||
           Recovery::firstTimeout(35,1,1,0,false)||Recovery::firstTimeout(35,1,2,2,false)||
           Recovery::firstTimeout(35,1,1,1,true))return false;
        vector<Job> jobs(6),ready;
        for(int i=1;i<=6;++i){
            Job& j=jobs[i-1];j.opt.slot=i;j.opt.infinite=i!=2;j.opt.level=i;
            if(i>1){j.window={uintptr_t(i),DWORD(100+i)};ready.push_back(j);}
        }
        auto quiet=[](int,const string&){};
        int calls=0;
        auto second=[&](int i)->Window{++calls;return {uintptr_t(i),DWORD(100+i)};};
        retryMissing(jobs,ready,{{1,100},{2,100}},false,second,quiet);
        if(calls)return false;
        retryMissing(jobs,ready,{{1,100},{2,100}},true,second,quiet);
        retryMissing(jobs,ready,{{1,100}},true,second,quiet);
        if(calls!=1||ready.size()!=6)return false;
        for(int i=0;i<6;++i)if(ready[i].window.pid!=unsigned(101+i)||ready[i].opt.slot!=i+1||
            ready[i].opt.level!=i+1||ready[i].opt.infinite!=(i!=1))return false;
        ready.erase(ready.begin());
        retryMissing(jobs,ready,{{1,100}},true,[](int)->Window{return {8,102};},quiet);
        if(ready.size()!=5)return false;
        fprintf(stderr,"RC13: missing first profile recovered 6/6 in simulation, late and duplicate clients skipped\n");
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
