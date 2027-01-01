#pragma once
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
namespace wp::icons {
// Only ask the classic Explorer overflow toolbar to re-evaluate its buttons.
// No cursor movement, clicks, process memory access or icon deletion.
struct Result { int before=-1,after=-1; };
inline bool grid(int w,int h,int dx,int dy,int n){
    return w>=dx&&h>=dy&&dx>=12&&dy>=12&&dx<=256&&dy<=256&&
        n>=0&&n<=256&&w<=8192&&h<=8192&&(w/dx)*(h/dy)>=n;
}
inline Result refresh(){
    auto shell=GetShellWindow();
    auto host=FindWindowW(L"NotifyIconOverflowWindow",nullptr);
    if(!shell||!host)return {};
    auto bar=FindWindowExW(host,nullptr,L"ToolbarWindow32",nullptr);
    DWORD owner=0;
    if(!bar||!GetWindowThreadProcessId(shell,&owner)||!owner)return {};
    auto valid=[&]{
        DWORD a=0,b=0;
        return GetParent(bar)==host&&GetWindowThreadProcessId(host,&a)&&
            GetWindowThreadProcessId(bar,&b)&&owner==a&&a==b;
    };
    auto query=[&](UINT msg,LPARAM coords=0)->int{
        DWORD_PTR reply=0;
        if(!valid()||!SendMessageTimeoutW(bar,msg,0,coords,SMTO_ABORTIFHUNG|SMTO_BLOCK|SMTO_ERRORONEXIT,35,&reply))return -1;
        return int(reply);
    };
    RECT r{};
    if(!GetClientRect(bar,&r))return {};
    int n=query(TB_BUTTONCOUNT),size=query(TB_GETBUTTONSIZE);
    int dx=LOWORD(size),dy=HIWORD(size);
    if(!grid(r.right,r.bottom,dx,dy,n))return {};
    const int columns=r.right/dx;
    auto start=GetTickCount64();
    // Backwards so a removed entry cannot skip its successor.
    for(int k=n-1;k>=0&&GetTickCount64()-start<180;--k){
        int x=(k%columns)*dx+dx/2,y=(k/columns)*dy+dy/2;
        if(query(WM_MOUSEMOVE,MAKELPARAM(x,y))<0)break;
    }
    return {n,query(TB_BUTTONCOUNT)};
}
}
