// Hold a reference to the original process object. A PID alone is not
// sufficient evidence after exit. Only a child created during our close
// request can be eligible. Never enumerate and terminate all tray processes.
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
static int cleanTray(ParentExit parent,std::shared_ptr<std::atomic<bool>> cancel){
    FILETIME a{},exit{},b{},c{};
    if(*cancel||!parent.handle||WaitForSingleObject(parent.handle.get(),0)!=WAIT_OBJECT_0||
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
    std::shared_ptr<void> child(OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION|PROCESS_TERMINATE,FALSE,pid),CloseHandle);
    FILETIME born{};
    if(!child||!GetProcessTimes(child.get(),&born,&a,&b,&c)||!withinClose(parent.request,born,exit)||
       executable(child.get())!=parent.image||trayWindow(pid)||!isTrayCommand(pid,parent.image))return -1;
    // A tray instance can become an active player. An authenticated join,
    // a visible/minimized window, or a stop request vetoes termination.
    Window w{};w.pid=pid;
    if(!detect(w).name.isEmpty()||trayWindow(pid)||*cancel||(GetAsyncKeyState(VK_END)&0x8000)||
       WaitForSingleObject(child.get(),0)!=WAIT_TIMEOUT)return -1;
    return TerminateProcess(child.get(),0)&&WaitForSingleObject(child.get(),1500)==WAIT_OBJECT_0?1:-1;
}
