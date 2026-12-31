// Private Windows fixtures only. No account manager calls, input or interaction
// with installed clients. The runner copies itself to a new temporary directory.
#include "../ram.hpp"
#include <windows.h>
#include <QCoreApplication>
#include <QTemporaryDir>
#include <filesystem>
#include <string>
#include <atomic>
#include <cstdio>

namespace {
enum Case { tray, peer, visible, minimized, extra, switched, duplicate, cancelled,
            tray2, tray3, tray4, tray5, tray6, parentStays, count };
bool removable(int i){return i==tray||(i>=tray2&&i<=tray6);}
struct Slot {
    volatile LONG open,leave,ready,done;
    DWORD parent,child,sibling;
    uintptr_t hwnd;
};
using Page=Slot[count];

HANDLE launch(const std::wstring& image,const std::wstring& args){
    auto cmd=L"\""+image+L"\" "+args;
    STARTUPINFOW si{};si.cb=sizeof si;si.dwFlags=STARTF_USESHOWWINDOW;si.wShowWindow=SW_HIDE;
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(image.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,
                       nullptr,nullptr,&si,&pi))return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}
bool waitFlag(volatile LONG& flag,int ms){
    for(int k=0;k<ms&&!flag;k+=20)Sleep(20);
    return flag;
}
// Non-activating tool window outside the visible desktop. The test only checks
// the OS window flags, never presses a button or sends a keyboard event.
HWND window(DWORD flags){
    return CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"WP test",
        WS_POPUP|flags,-31000,-31000,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
}
int fixture(bool parent){
    auto tag=std::getenv("WP_TEST_MAP"),idx=std::getenv("WP_TEST_SLOT");
    if(!tag||!idx)return 61;
    int i=std::atoi(idx);if(i<0||i>=count)return 62;
    auto page=static_cast<Slot*>(MapViewOfFile(reinterpret_cast<HANDLE>(std::strtoull(tag,nullptr,10)),
                                                FILE_MAP_ALL_ACCESS,0,0,sizeof(Page)));
    if(!page)return 63;
    Slot& s=page[i];
    if(parent){
        auto h=window(i==parentStays?WS_VISIBLE:0);if(!h)return 64;
        s.parent=GetCurrentProcessId();s.hwnd=reinterpret_cast<uintptr_t>(h);
        InterlockedExchange(&s.open,1);
        if(i==parentStays){
            waitFlag(s.done,40000);DestroyWindow(h);return 0;
        }
        if(!waitFlag(s.leave,25000))return 65;
        wchar_t self[32768];if(!GetModuleFileNameW(nullptr,self,32768))return 66;
        auto child=launch(self,i==extra?L"--launch-to-tray --other":L"--launch-to-tray");
        if(!child)return 67;
        s.child=GetProcessId(child);CloseHandle(child);
        if(i==duplicate){
            auto sibling=launch(self,L"--launch-to-tray");if(!sibling)return 68;
            s.sibling=GetProcessId(sibling);CloseHandle(sibling);
        }
        DestroyWindow(h);
        return 0;
    }
    HWND h=nullptr;
    if(i==visible)h=window(WS_VISIBLE);
    if(i==minimized)h=window(WS_MINIMIZE);
    if(i==visible&&(!h||!IsWindowVisible(h)))return 69;
    if(i==minimized&&(!h||!IsIconic(h)))return 70;
    InterlockedIncrement(&s.ready);
    if(i==switched){
        Sleep(5150);
        h=window(WS_VISIBLE);
        if(!h||!IsWindowVisible(h))return 71;
        InterlockedIncrement(&s.ready);
    }
    waitFlag(s.done,25000);
    if(h)DestroyWindow(h);
    return 0;
}
int run(){
    QTemporaryDir tmp;if(!tmp.isValid())return 72;
    auto image=(std::filesystem::path(tmp.path().toStdWString())/"RobloxPlayerBeta.exe").wstring();
    wchar_t self[32768];if(!GetModuleFileNameW(nullptr,self,32768)||!CopyFileW(self,image.c_str(),TRUE))return 73;
    SECURITY_ATTRIBUTES sa{sizeof sa,nullptr,TRUE};
    auto map=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,sizeof(Page),nullptr);
    auto page=static_cast<Slot*>(MapViewOfFile(map,FILE_MAP_ALL_ACCESS,0,0,sizeof(Page)));
    if(!page)return 74;
    SetEnvironmentVariableW(L"WP_TEST_MAP",std::to_wstring(reinterpret_cast<uintptr_t>(map)).c_str());
    HANDLE parents[count]{},children[count]{},sibling=nullptr;
    std::atomic<int> cleaned=0;
    auto record=[&](int slot,const std::string& msg){
        if(msg.find("--launch-to-tray")!=std::string::npos)++cleaned;
        std::fprintf(stderr,"case %d: %s\n",slot,msg.c_str());
    };
    int ec=0;
    {
        ram::TrayWatch observer(record),stopped(record);
        for(int i=0;i<count;i++){
            SetEnvironmentVariableW(L"WP_TEST_SLOT",std::to_wstring(i).c_str());
            auto& s=page[i];parents[i]=launch(image,L"--test-parent");
            if(!parents[i]||!waitFlag(s.open,5000))return 75;
            wp::Window w{s.hwnd,s.parent};
            // Simulate overlapping F7 starts for the same client and a peer
            // that was never selected in this session.
            if(i==cancelled)stopped.watch(w,i+1);
            else if(i!=peer){observer.watch(w,i+1);observer.watch(w,i+1);}
        }
        stopped.cancel();
        for(int i=0;i<count;i++){
            if(WaitForSingleObject(parents[i],0)!=WAIT_TIMEOUT)ec=76;
            InterlockedExchange(&page[i].leave,1);
        }
        for(int i=0;i<count;i++){
            auto& s=page[i];
            if(i==parentStays)continue;
            if(WaitForSingleObject(parents[i],5000)!=WAIT_OBJECT_0||!waitFlag(s.ready,3000))ec=77;
            children[i]=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,s.child);
            if(!children[i])ec=78;
            if(i==duplicate)sibling=OpenProcess(SYNCHRONIZE,FALSE,s.sibling);
        }
        for(int k=0;k<160&&cleaned.load()<6;k++)Sleep(100);
        Sleep(2300);
        for(int i=0;i<count;i++){
            if(i==parentStays){
                if(WaitForSingleObject(parents[i],0)!=WAIT_TIMEOUT||
                   !IsWindowVisible(reinterpret_cast<HWND>(page[i].hwnd)))ec=81;
                continue;
            }
            bool alive=WaitForSingleObject(children[i],0)==WAIT_TIMEOUT;
            std::fprintf(stderr,"case %d alive=%d flags=%ld\n",i+1,alive,page[i].ready);
            if(alive==removable(i)||page[i].ready!=((i==switched||i==duplicate)?2:1))ec=79;
        }
        if(!sibling||WaitForSingleObject(sibling,0)!=WAIT_TIMEOUT||cleaned!=6)ec=80;
    }
    for(int i=0;i<count;i++)InterlockedExchange(&page[i].done,1);
    for(auto h:children)if(h){WaitForSingleObject(h,2000);CloseHandle(h);}
    if(sibling){WaitForSingleObject(sibling,2000);CloseHandle(sibling);}
    for(auto h:parents){WaitForSingleObject(h,2000);CloseHandle(h);}
    UnmapViewOfFile(page);CloseHandle(map);
    if(!ec)std::fprintf(stderr,"PASS: 6 orphans removed, 8 protected children and a live parent preserved\n");
    return ec;
}
}
int main(int argc,char** argv){
    if(argc>1)return fixture(std::string(argv[1])=="--test-parent");
    QCoreApplication app(argc,argv);
    return run();
}
