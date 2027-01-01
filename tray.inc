// Hold a reference to the original process object. A PID alone is not
// sufficient evidence after exit. Tray clients must be born during the
// close request. Crash handlers normally launch alongside the game.
struct ParentExit {
    std::shared_ptr<void> handle;
    DWORD pid=0;
    QString image;
    FILETIME request{};
};
static QString executable(HANDLE h){
    wchar_t path[32768];DWORD n=32768;
    return QueryFullProcessImageNameW(h,0,path,&n)?QString::fromWCharArray(path,int(n)):QString{};
}
static ParentExit observeParent(DWORD pid,const QString& identity){
    ParentExit info;
    std::shared_ptr<void> h(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid),CloseHandle);
    FILETIME born{},a{},b{},c{};
    if(!h||!GetProcessTimes(h.get(),&born,&a,&b,&c))return {};
    auto ticks=(quint64(born.dwHighDateTime)<<32)|born.dwLowDateTime;
    if(identity!=QString("%1-%2").arg(pid).arg(ticks))return {};
    info.image=executable(h.get());
    if(!info.image.endsWith("\\RobloxPlayerBeta.exe",Qt::CaseInsensitive))return {};
    info.pid=pid;info.handle=h;GetSystemTimeAsFileTime(&info.request);
    return info;
}
template<class T> struct ComObject{
    T* p=nullptr;
    ~ComObject(){if(p)p->Release();}
};
struct TrayText{
    BSTR data;
    explicit TrayText(const wchar_t* t):data(SysAllocString(t)){}
    ~TrayText(){SysFreeString(data);}
};
static bool trayOnly(const QString& command,const QString& image){
    return !image.isEmpty()&&command.trimmed().compare("\""+image+"\" --launch-to-tray",Qt::CaseInsensitive)==0;
}
static bool isTrayCommand(DWORD pid,const QString& image){
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return false;
    struct Scope{~Scope(){CoUninitialize();}} scope;
    ComObject<IWbemLocator> loc;ComObject<IWbemServices> svc;
    if(FAILED(CoCreateInstance(CLSID_WbemLocator,nullptr,CLSCTX_INPROC_SERVER,IID_IWbemLocator,
        reinterpret_cast<void**>(&loc.p))))return false;
    TrayText ns(L"ROOT\\CIMV2");
    if(FAILED(loc.p->ConnectServer(ns.data,nullptr,nullptr,nullptr,0,nullptr,nullptr,&svc.p)))return false;
    if(FAILED(CoSetProxyBlanket(svc.p,RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,nullptr,
        RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,nullptr,EOAC_NONE)))return false;
    ComObject<IEnumWbemClassObject> rows;ComObject<IWbemClassObject> row;
    TrayText lang(L"WQL"),query((L"SELECT CommandLine FROM Win32_Process WHERE ProcessId="+std::to_wstring(pid)).c_str());
    if(FAILED(svc.p->ExecQuery(lang.data,query.data,WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,nullptr,&rows.p)))return false;
    ULONG n=0;if(FAILED(rows.p->Next(1200,1,&row.p,&n))||n!=1||!row.p)return false;
    VARIANT text;VariantInit(&text);
    bool ok=SUCCEEDED(row.p->Get(L"CommandLine",0,&text,nullptr,nullptr))&&text.vt==VT_BSTR&&text.bstrVal&&
        trayOnly(QString::fromWCharArray(text.bstrVal),image);
    VariantClear(&text);return ok;
}
static bool trayWindow(DWORD pid){
    struct Check{DWORD pid;bool visible; } check{pid,false};
    auto visit=[](HWND w,LPARAM ctx)->BOOL{
        auto& c=*reinterpret_cast<Check*>(ctx);DWORD owner=0;
        if(GetWindowThreadProcessId(w,&owner)&&owner==c.pid&&(IsWindowVisible(w)||IsIconic(w)))c.visible=true;
        return TRUE;
    };
    return !EnumWindows(visit,reinterpret_cast<LPARAM>(&check))||check.visible;
}
static bool withinClose(FILETIME request,FILETIME born,FILETIME exit){
    return CompareFileTime(&born,&request)>=0&&CompareFileTime(&born,&exit)<=0;
}
// No PID-only kill. The original process handle is held from before
// WM_CLOSE, and the handle used to terminate must refer to the same birth.
static bool finishOriginal(const ParentExit& old,const std::atomic<bool>& cancel){
    if(!old.handle||!old.pid||WaitForSingleObject(old.handle.get(),0)!=WAIT_TIMEOUT)return false;
    std::shared_ptr<void> proc(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE,
                                         FALSE,old.pid),CloseHandle);
    FILETIME original{},born{},a{},b{},c{};
    if(!proc||!GetProcessTimes(old.handle.get(),&original,&a,&b,&c)||
       !GetProcessTimes(proc.get(),&born,&a,&b,&c)||CompareFileTime(&original,&born)||
       executable(proc.get())!=old.image||!old.image.endsWith("\\RobloxPlayerBeta.exe",Qt::CaseInsensitive)||
       cancel||(GetAsyncKeyState(VK_END)&0x8000))return false;
    return TerminateProcess(proc.get(),0)!=FALSE;
}
static bool handlerOf(const QString& player,const QString& child,DWORD root,DWORD parent,
                      FILETIME start,FILETIME born,FILETIME exited){
    int sep=player.lastIndexOf('\\');
    return sep>0&&root&&root==parent&&withinClose(start,born,exited)&&
        !child.compare(player.left(sep+1)+"RobloxCrashHandler.exe",Qt::CaseInsensitive);
}
struct Cleanup {int tray=0,handlers=0,skipped=0;};
static void cleanHandlers(const ParentExit& parent,const std::atomic<bool>& cancel,Cleanup& result){
    FILETIME start{},exit{},a{},b{};
    if(!parent.handle||WaitForSingleObject(parent.handle.get(),0)!=WAIT_OBJECT_0||
       !GetProcessTimes(parent.handle.get(),&start,&exit,&a,&b))return;
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE){++result.skipped;return;}
    std::shared_ptr<void> snapshot(snap,CloseHandle);
    PROCESSENTRY32W e{};e.dwSize=sizeof e;
    if(!Process32FirstW(snap,&e)){++result.skipped;return;}
    do{
        if(cancel||(GetAsyncKeyState(VK_END)&0x8000))return;
        if(e.th32ParentProcessID!=parent.pid||_wcsicmp(e.szExeFile,L"RobloxCrashHandler.exe"))continue;
        std::shared_ptr<void> child(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE,
            FALSE,e.th32ProcessID),CloseHandle);
        if(!child){if(GetLastError()!=ERROR_INVALID_PARAMETER)++result.skipped;continue;}
        FILETIME born{},ignored{};
        if(!GetProcessTimes(child.get(),&born,&ignored,&a,&b)||
           !handlerOf(parent.image,executable(child.get()),parent.pid,e.th32ParentProcessID,start,born,exit)||
           trayWindow(e.th32ProcessID)){++result.skipped;continue;}
        if(WaitForSingleObject(child.get(),0)==WAIT_OBJECT_0)continue;
        if(cancel||(GetAsyncKeyState(VK_END)&0x8000))return;
        if(TerminateProcess(child.get(),0)&&WaitForSingleObject(child.get(),1500)==WAIT_OBJECT_0)
            ++result.handlers;
        else ++result.skipped;
    }while(Process32NextW(snap,&e));
}
static quint64 stamp(FILETIME ft){
    return (quint64(ft.dwHighDateTime)<<32)|ft.dwLowDateTime;
}
// A tracked parent can live for hours. Only accept children created around
// the actual exit, after enrolment and before Windows recorded parent death.
static bool exitChild(FILETIME watched,FILETIME born,FILETIME exit){
    return withinClose(watched,born,exit)&&stamp(exit)-stamp(born)<=12ULL*10000000;
}
static bool sameDesktopSession(DWORD pid){
    DWORD ours=0,theirs=0;
    return ProcessIdToSessionId(GetCurrentProcessId(),&ours)&&
           ProcessIdToSessionId(pid,&theirs)&&ours==theirs;
}
struct TrayCandidate {
    DWORD pid=0;
    FILETIME born{};
    std::shared_ptr<void> handle;
};
static bool sameCandidate(const TrayCandidate& a,const TrayCandidate& b){
    return a.pid&&a.pid==b.pid&&stamp(a.born)==stamp(b.born);
}
static bool hiddenTray(const TrayCandidate& child,const ParentExit& parent){
    if(!child.handle||WaitForSingleObject(child.handle.get(),0)!=WAIT_TIMEOUT||
       !sameDesktopSession(child.pid)||trayWindow(child.pid)||
       executable(child.handle.get())!=parent.image||!isTrayCommand(child.pid,parent.image))return false;
    Window w{};w.pid=child.pid;
    auto user=detect(w);
    return user.key==QString("%1-%2").arg(child.pid).arg(stamp(child.born))&&
           user.name.isEmpty()&&!trayWindow(child.pid)&&WaitForSingleObject(child.handle.get(),0)==WAIT_TIMEOUT;
}
// First pass of the background watcher keeps a read-only handle to the exact
// child. Recovery also calls this routine for its own, explicitly closed PID.
static int findTray(const ParentExit& parent,const std::atomic<bool>& cancel,TrayCandidate& out,
                    bool readOnly){
    FILETIME a{},exit{},b{},c{};
    if(cancel||!parent.handle||WaitForSingleObject(parent.handle.get(),0)!=WAIT_OBJECT_0||
       !GetProcessTimes(parent.handle.get(),&a,&exit,&b,&c))return -1;
    HANDLE snap=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snap==INVALID_HANDLE_VALUE)return -1;
    PROCESSENTRY32W e{};e.dwSize=sizeof e;
    vector<DWORD> children;
    if(Process32FirstW(snap,&e))do{
        if(e.th32ParentProcessID==parent.pid&&!_wcsicmp(e.szExeFile,L"RobloxPlayerBeta.exe"))
            children.push_back(e.th32ProcessID);
    }while(Process32NextW(snap,&e));
    CloseHandle(snap);
    if(children.empty())return 0;
    if(children.size()!=1)return -1;
    DWORD pid=children.front();
    DWORD access=SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION;
    if(!readOnly)access|=PROCESS_TERMINATE;
    out.pid=pid;
    out.handle=std::shared_ptr<void>(OpenProcess(access,FALSE,pid),CloseHandle);
    if(!out.handle||!GetProcessTimes(out.handle.get(),&out.born,&a,&b,&c)||
       !exitChild(parent.request,out.born,exit)||!hiddenTray(out,parent))return -1;
    return 1;
}
static int cleanTray(const ParentExit& parent,const std::atomic<bool>& cancel,Cleanup& result,
                     const TrayCandidate* first=nullptr){
    TrayCandidate child;
    int status=findTray(parent,cancel,child,false);
    if(status!=1)return status;
    if(first&&(!sameCandidate(*first,child)||!first->handle||
              WaitForSingleObject(first->handle.get(),0)!=WAIT_TIMEOUT))return -1;
    DWORD foreground=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&foreground);
    if(foreground==child.pid||trayWindow(child.pid)||cancel||(GetAsyncKeyState(VK_END)&0x8000)||
       WaitForSingleObject(child.handle.get(),0)!=WAIT_TIMEOUT)return -1;
    if(!TerminateProcess(child.handle.get(),0)||WaitForSingleObject(child.handle.get(),1500)!=WAIT_OBJECT_0)return -1;
    cleanHandlers({child.handle,child.pid,parent.image,{}},cancel,result);
    return 1;
}
static Cleanup cleanRemainder(ParentExit parent,std::shared_ptr<std::atomic<bool>> cancel){
    Cleanup result;
    // A transient child can still become an interactive client. Check twice
    // on this worker, holding the first handle across the observation gap.
    TrayCandidate first;
    result.tray=findTray(parent,*cancel,first,true);
    if(result.tray==1){
        for(int i=0;i<8 && !*cancel;++i)Sleep(100);
        result.tray=cleanTray(parent,*cancel,result,&first);
    }
    cleanHandlers(parent,*cancel,result);
    return result;
}

// One read-only process reference per selected client. The application owns this
// queue, not the input worker. An End press never asks a live window to close.
struct TrayWatch::Impl {
    struct Watch {
        ParentExit parent;
        int slot=0;
        double due=0;
        TrayCandidate first;
    };
    Logger log;
    std::atomic<bool> closing=false;
    std::mutex guard;
    std::condition_variable changed;
    std::map<DWORD,Watch> pending;
    std::thread thread;
    explicit Impl(Logger f):log(std::move(f)),thread([this]{loop();}){}
    ~Impl(){shutdown();if(thread.joinable())thread.join();}
    void shutdown(){
        {std::lock_guard lock(guard);closing=true;}
        changed.notify_one();
    }
    void track(Window w,int slot){
        if(closing||!w.pid||!alive(w)||!sameDesktopSession(w.pid))return;
        ParentExit parent;
        parent.handle=std::shared_ptr<void>(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,w.pid),CloseHandle);
        if(!parent.handle)return;
        parent.pid=w.pid;parent.image=executable(parent.handle.get());
        GetSystemTimeAsFileTime(&parent.request);
        if(!parent.image.endsWith("\\RobloxPlayerBeta.exe",Qt::CaseInsensitive)||
           !alive(w)||WaitForSingleObject(parent.handle.get(),0)!=WAIT_TIMEOUT)return;
        std::lock_guard lock(guard);
        if(!closing&&pending.try_emplace(w.pid,Watch{std::move(parent),slot,0,{}}).second)
            changed.notify_one();
    }
    // Never hold the registry lock for WMI, log reads, or process waits.
    bool visit(Watch& item){
        if(closing)return false;
        auto& root=item.parent;
        if(!item.first.handle){
            int status=findTray(root,closing,item.first,true);
            if(status==1){
                item.due=now()+2;return true;
            }
            if(status<0&&!closing)log(item.slot,"пропуск · нет однозначного подтверждения скрытого клиента");
            if(status<0)return false;
        }
        if(item.first.handle){
            std::lock_guard lock(guard);
            if(pending.contains(item.first.pid))return false; // became a selected client
        }
        Cleanup result;
        if(item.first.handle)result.tray=cleanTray(root,closing,result,&item.first);
        if(!closing)cleanHandlers(root,closing,result);
        if(!closing&&(result.tray||result.handlers)){
            string msg=result.tray>0?"завершён --launch-to-tray":result.tray<0?
                "пропуск · окно, вход или процесс изменились":"клиент уже закрыт";
            if(result.handlers)msg+=" · завершено CrashHandler "+std::to_string(result.handlers);
            log(item.slot,msg);
        }
        return false;
    }
    void loop(){
        std::unique_lock lock(guard);
        while(!closing){
            if(pending.empty())changed.wait(lock,[&]{return closing||!pending.empty();});
            else changed.wait_for(lock,std::chrono::milliseconds(500),[&]{return bool(closing);});
            if(closing)break;
            for(auto it=pending.begin();it!=pending.end()&&!closing;){
                auto& item=it->second;
                if(!item.due){
                    auto state=WaitForSingleObject(item.parent.handle.get(),0);
                    if(state==WAIT_FAILED){it=pending.erase(it);continue;}
                    // Give Roblox time to create its windows, and RAM time to
                    // complete its own immediate recovery cleanup first.
                    if(state==WAIT_OBJECT_0)item.due=now()+4;
                }
                if(!item.due||now()<item.due||(GetAsyncKeyState(VK_END)&0x8000)){++it;continue;}
                lock.unlock();
                bool again=false;
                try{
                    if(!item.first.handle)log(item.slot,"tray-refresh");
                    again=visit(item);
                    if(!again&&!closing&&item.first.handle)log(item.slot,"tray-refresh");
                }catch(...){/* fail closed */}
                lock.lock();
                if(again)++it;else it=pending.erase(it);
            }
        }
    }
};
TrayWatch::TrayWatch(Logger log):d(std::make_unique<Impl>(std::move(log))){}
TrayWatch::~TrayWatch()=default;
void TrayWatch::watch(Window w,int slot){d->track(w,slot);}
void TrayWatch::cancel(){d->shutdown();}
