#include "pilot.hpp"
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <thread>
namespace wp {
namespace {
using Microsoft::WRL::ComPtr;
HWND handle(const Window& w){return reinterpret_cast<HWND>(w.id);}
Window identify(HWND h,bool exe=true){
    if(!IsWindowVisible(h)||IsIconic(h)||GetAncestor(h,GA_ROOT)!=h)return {};
    DWORD pid=0,cloak=0;GetWindowThreadProcessId(h,&pid);
    if(!pid||(SUCCEEDED(DwmGetWindowAttribute(h,DWMWA_CLOAKED,&cloak,sizeof cloak))&&cloak))return {};
    RECT r{};POINT pt{};
    if(!GetClientRect(h,&r)||!ClientToScreen(h,&pt)||r.right<480||r.bottom<270)return {};
    if(exe){
        HANDLE proc=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!proc)return {};
        wchar_t path[32768];DWORD size=32768;
        bool ok=QueryFullProcessImageNameW(proc,0,path,&size);CloseHandle(proc);
        if(!ok)return {};
        auto name=std::filesystem::path(path).filename().wstring();
        if(_wcsicmp(name.c_str(),L"RobloxPlayerBeta.exe")&&_wcsicmp(name.c_str(),L"RobloxPlayer.exe"))return {};
    }
    Window w{uintptr_t(h),pid,pt.x,pt.y,r.right,r.bottom};
    RECT outer{},frame{};
    DWORD style=DWORD(GetWindowLongPtrW(h,GWL_STYLE));
    if((style&WS_CAPTION)==WS_CAPTION&&(style&WS_THICKFRAME)&&!IsZoomed(h)&&
       GetWindowRect(h,&outer)&&pt.y==outer.top&&pt.x>outer.left&&
       AdjustWindowRectExForDpi(&frame,style,FALSE,DWORD(GetWindowLongPtrW(h,GWL_EXSTYLE)),GetDpiForWindow(h)))
        return contentArea(w,outer.top,-frame.top);
    return w;
}
bool visible(const Window& w,DWORD* blocker=nullptr){
    for(int y:{1,w.h/4,w.h/2,3*w.h/4,w.h-2})for(int x:{1,w.w/4,w.w/2,3*w.w/4,w.w-2})
        if(auto h=GetAncestor(WindowFromPoint({w.x+x,w.y+y}),GA_ROOT);h!=handle(w)){
            if(blocker&&h)GetWindowThreadProcessId(h,blocker);
            return false;
        }
    return true;
}
Mat gdi(const Window& w){
    auto src=GetDC(nullptr);if(!src)return {};
    auto dst=CreateCompatibleDC(src);
    BITMAPINFO info{};auto& hdr=info.bmiHeader;
    hdr.biSize=sizeof(hdr);hdr.biWidth=w.w;hdr.biHeight=-w.h;hdr.biPlanes=1;hdr.biBitCount=32;
    void* bits=nullptr;
    auto bmp=CreateDIBSection(src,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    Mat frame;
    if(dst&&bmp&&bits){
        auto old=SelectObject(dst,bmp);
        if(BitBlt(dst,0,0,w.w,w.h,src,w.x,w.y,SRCCOPY|CAPTUREBLT)){
            GdiFlush();frame=Mat(w.h,w.w,CV_8UC4,bits).clone();
        }
        SelectObject(dst,old);
    }
    if(bmp)DeleteObject(bmp);
    if(dst)DeleteDC(dst);
    ReleaseDC(nullptr,src);
    return frame;
}
struct Dx{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGIOutputDuplication> copy;
    ComPtr<ID3D11Texture2D> staging;
    RECT rect{};
    int width=0,height=0;double retry=0;
    bool init(HMONITOR monitor){
        if(now()<retry)return false;
        retry=now()+4;
        if(!device&&FAILED(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&ctx)))return false;
        ComPtr<IDXGIDevice> dx;ComPtr<IDXGIAdapter> adapter;
        if(FAILED(device.As(&dx))||FAILED(dx->GetAdapter(&adapter)))return false;
        for(UINT n=0;;n++){
            ComPtr<IDXGIOutput> out;
            if(FAILED(adapter->EnumOutputs(n,&out)))break;
            DXGI_OUTPUT_DESC desc{};
            if(FAILED(out->GetDesc(&desc))||desc.Monitor!=monitor||desc.Rotation!=DXGI_MODE_ROTATION_IDENTITY)continue;
            ComPtr<IDXGIOutput1> output;
            if(FAILED(out.As(&output))||FAILED(output->DuplicateOutput(device.Get(),&copy)))return false;
            rect=desc.DesktopCoordinates;return true;
        }
        return false;
    }
    Mat read(const Window& w){
        if(!copy&&!init(MonitorFromWindow(handle(w),MONITOR_DEFAULTTONEAREST)))return {};
        if(w.x<rect.left||w.y<rect.top||w.x+w.w>rect.right||w.y+w.h>rect.bottom)return {};
        DXGI_OUTDUPL_FRAME_INFO info{};ComPtr<IDXGIResource> res;
        auto hr=copy->AcquireNextFrame(20,&info,&res);
        if(hr==DXGI_ERROR_WAIT_TIMEOUT)return {};
        if(FAILED(hr)){copy.Reset();return {};}
        struct Release{IDXGIOutputDuplication* c;~Release(){c->ReleaseFrame();}}release{copy.Get()};
        ComPtr<ID3D11Texture2D> source;
        if(FAILED(res.As(&source))||info.LastPresentTime.QuadPart==0)return {};
        if(!staging||width!=w.w||height!=w.h){
            staging.Reset();
            D3D11_TEXTURE2D_DESC t{};t.Width=w.w;t.Height=w.h;t.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
            t.ArraySize=t.MipLevels=t.SampleDesc.Count=1;t.Usage=D3D11_USAGE_STAGING;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            if(FAILED(device->CreateTexture2D(&t,nullptr,&staging)))return {};
            width=w.w;height=w.h;
        }
        UINT x=w.x-rect.left,y=w.y-rect.top;
        D3D11_BOX area{x,y,0,x+w.w,y+w.h,1};
        ctx->CopySubresourceRegion(staging.Get(),0,0,0,0,source.Get(),0,&area);
        D3D11_MAPPED_SUBRESOURCE map{};
        if(FAILED(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&map)))return {};
        Mat result=Mat(height,width,CV_8UC4,map.pData,map.RowPitch).clone();
        ctx->Unmap(staging.Get(),0);
        return result;
    }
};
bool down(int k){return (GetAsyncKeyState(k)&0x8000)!=0;}
bool mouse(DWORD flags,int dx=0,int dy=0,int wheel=0){
    INPUT event{};event.type=INPUT_MOUSE;
    event.mi.dx=dx;event.mi.dy=dy;event.mi.mouseData=DWORD(wheel);event.mi.dwFlags=flags;
    return SendInput(1,&event,sizeof event)==1;
}
struct Button{
    DWORD release=0;
    Button(DWORD code,DWORD up){
        if(!mouse(code))throw Lost("Windows отклонила ввод");
        release=up;
    }
    void finish(){
        if(!mouse(release))throw Lost("Windows не приняла отпускание кнопки");
        release=0;
    }
    ~Button(){if(release&&!mouse(release))mouse(release);}
};
struct Native:IO{
    HWND owner;
    vector<Window> selected;
    void selectClients(const vector<Job>& jobs)override{
        selected.clear();
        for(const auto& j:jobs)if(j.window.id)selected.push_back(j.window);
        if(current.id&&std::none_of(selected.begin(),selected.end(),[&](const Window& w){
            return w.id==current.id&&w.pid==current.pid;
        })){
            if(owner==handle(current))owner=nullptr;
            current={};cursor.reset();
        }
    }
    bool selectedClient(HWND h)const{
        return h&&std::any_of(selected.begin(),selected.end(),[&](const Window& w){
            return handle(w)==h&&sameArea(identify(h,false),w);
        });
    }
    std::atomic<bool>& stop;
    Window current{};
    std::map<HMONITOR,Dx> sources;
    std::optional<POINT> cursor;
    string name="GDI";
    Native(uintptr_t h,std::atomic<bool>& s):owner(HWND(h)),stop(s){
        SetThreadExecutionState(ES_CONTINUOUS|ES_SYSTEM_REQUIRED|ES_DISPLAY_REQUIRED);
    }
    ~Native(){SetThreadExecutionState(ES_CONTINUOUS);}
    string backend()override{return name;}
    void check(){
        if(stop||down(VK_END))throw Stopped{};
    }
    void wait(int ms)override{
        do{check();Sleep(std::min(ms,10));ms-=10;}while(ms>0);
        check();
    }
    void requireFocus(HWND active){
        if(active&&(active==owner||selectedClient(active)))return;
        DWORD pid=0;
        if(active)GetWindowThreadProcessId(active,&pid);
        throw FocusLost(active?"другое окно, PID "+std::to_string(pid):"Windows переключает окна");
    }
    void checkFocus()override{
        check();requireFocus(GetForegroundWindow());
    }
    bool awaitFocus()override{
        // Never activate a game over another application. Only resume after a
        // selected client is foreground and the user has let go of the controls.
        cursor.reset();
        HWND candidate=nullptr;
        POINT last{};
        double since=0;
        while(true){
            check();
            if(std::all_of(selected.begin(),selected.end(),[&](const Window& w){return closed(w);}))return false;
            HWND h=GetForegroundWindow();
            POINT pt{};
            bool ready=selectedClient(h)&&GetCursorPos(&pt);
            if(ready)for(int k:{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_SHIFT,VK_CONTROL,VK_MENU,VK_LWIN,VK_RWIN,VK_TAB})
                if(down(k)){ready=false;break;}
            if(!ready)candidate=nullptr;
            else if(candidate!=h||pt.x!=last.x||pt.y!=last.y){
                candidate=h;last=pt;since=now();
            }else if(now()-since>=.30&&GetForegroundWindow()==h){
                owner=h;current={};cursor=pt;return true;
            }
            wait(40);
        }
    }
    void idle(){
        checkFocus();
        // The global mini-HUD shortcut must not turn a click into Ctrl+click.
        if(down(VK_CONTROL)||down(VK_MENU)){
            double deadline=now()+.32;
            while((down(VK_CONTROL)||down(VK_MENU))&&now()<deadline){
                if(down(VK_CONTROL)&&down(VK_MENU)&&down('W'))deadline=now()+2;
                wait(10);
            }
        }
        checkFocus();
        for(int vk:{VK_LBUTTON,VK_RBUTTON,VK_MBUTTON,VK_SHIFT,VK_CONTROL,VK_MENU,VK_LWIN,VK_RWIN})
            if(down(vk))throw Lost("Обнаружен ручной ввод");
        POINT pt{};
        if(cursor&&!GetCursorPos(&pt))throw Lost("Windows не вернула положение мыши");
        if(cursor&&(std::abs(cursor->x-pt.x)>9||std::abs(cursor->y-pt.y)>9))
            throw Lost("Смещение курсора на "+std::to_string(pt.x-cursor->x)+", "+std::to_string(pt.y-cursor->y)+" пикс. Ввод остановлен");
    }
    void guard(const Window& w){
        check();
        HWND active=GetForegroundWindow();
        if(active!=handle(w)){
            if(selectedClient(active))
                throw WindowUnavailable("Фокус перешёл на другое выбранное окно");
            if(active&&active==owner)throw FocusLost("окно Roblox не активировалось");
            requireFocus(active);
            throw WindowUnavailable("Окно сменилось при проверке фокуса");
        }
        if(!sameArea(identify(handle(w),false),w))throw WindowUnavailable("Изменились границы окна");
    }
    void move(POINT p){
        int x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
        int width=GetSystemMetrics(SM_CXVIRTUALSCREEN),height=GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if(!mouse(MOUSEEVENTF_MOVE|MOUSEEVENTF_ABSOLUTE|MOUSEEVENTF_VIRTUALDESK,
          cvRound((p.x-x+.5)*65536/width),cvRound((p.y-y+.5)*65536/height)))throw Lost("Не удалось навести указатель");
        cursor=p;wait(28);idle();
    }
    bool caption(const Window& w,POINT pt){
        DWORD_PTR hit=0;
        return WindowFromPoint(pt)==handle(w)&&SendMessageTimeoutW(handle(w),WM_NCHITTEST,0,
           MAKELPARAM(pt.x,pt.y),SMTO_ABORTIFHUNG,65,&hit)&&hit==HTCAPTION;
    }
    bool closed(const Window& w)override{
        DWORD pid=0;
        return !GetWindowThreadProcessId(handle(w),&pid)||pid!=w.pid;
    }
    void activate(const Window& w,bool titles)override{
        releases.erase(w.id);
        idle();
        auto h=handle(w);
        if(!sameArea(identify(h),w))throw WindowUnavailable("Окно закрыто, перемещено или свёрнуто");
        auto active=GetForegroundWindow();
        if(active!=owner&&active!=h){
            requireFocus(active);
            owner=active;
        }
        if(GetForegroundWindow()!=h){
            checkFocus();SetForegroundWindow(h);
            for(int i=0;i<8&&GetForegroundWindow()!=h;i++)wait(20);
        }
        if(GetForegroundWindow()==owner&&owner!=h&&titles){
            for(double k:{.48,.29,.68,.16}){
                POINT p{w.x+cvRound(k*w.w),w.y-13};
                if(!caption(w,p))continue;
                idle();move(p);idle();
                if(GetForegroundWindow()!=owner||!caption(w,p)||!sameArea(identify(h),w))break;
                {Button click(MOUSEEVENTF_LEFTDOWN,MOUSEEVENTF_LEFTUP);wait(24);}
                wait(75);break;
            }
        }
        guard(w);idle();
        if(owner!=h){wait(selected.size()>1?78:130);guard(w);idle();}
        owner=h;current=w;
    }
    // Only the owner thread starts a press. Release jobs are independent of
    // foreground input and never touch Native state or move the system cursor.
    std::map<uintptr_t,std::jthread> releases;
    bool backgroundMenu(const Window& w,P q)override{
        bool ballot=q.y==90&&std::abs(q.x-160)>=24&&std::abs(q.x-160)<=82;
        bool chooser=(q.x==149||q.x==167||q.x==232)&&q.y>=45&&q.y<=140;
        return (ballot||chooser)&&postClick(w,q);
    }
    bool postClick(const Window& w,P q){
        releases.erase(w.id);
        idle();
        auto h=handle(w);
        if(h==GetForegroundWindow()||GetForegroundWindow()!=owner||!sameArea(identify(h),w)||!visible(w))return false;
        POINT client{w.x+cvRound(q.x*w.w/320.),w.y+cvRound(q.y*w.h/180.)};
        if(!ScreenToClient(h,&client))return false;
        LPARAM pos=MAKELPARAM(client.x,client.y);
        if(!PostMessageW(h,WM_MOUSEMOVE,0,pos)||!PostMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,pos))return false;
        // Always release the logical button even if End is pressed meanwhile.
        auto release=[h,pos,pid=w.pid]{
            DWORD actual=0;
            if(GetWindowThreadProcessId(h,&actual)&&actual==pid)
                PostMessageW(h,WM_LBUTTONUP,0,pos);
        };
        try{
            releases.try_emplace(w.id,[release]{Sleep(55);release();});
        }catch(...){release();throw;}
        return true;
    }
    Mat snapshot(const Window& w)const override{
        if(!sameArea(identify(handle(w),false),w)||!visible(w))return {};
        return gdi(w);
    }
    Mat grab(const Window& w,bool background)override{
        check();
        if(background){
            if(!sameArea(identify(handle(w),false),w)||!visible(w))return {};
        }else{
            guard(w);
            if(!visible(w))throw WindowUnavailable("Часть окна перекрыта или за краем экрана");
        }
        Mat image=sources[MonitorFromWindow(handle(w),MONITOR_DEFAULTTONEAREST)].read(w);
        name="DXGI";
        if(image.empty()){image=gdi(w);name="GDI";}
        if(!background){
            guard(w);
            if(image.empty())throw WindowUnavailable("Не удалось прочитать окно");
        }
        return image;
    }
    POINT target(P p){
        return {current.x+cvRound(double(p.x)*current.w/320),current.y+cvRound(double(p.y)*current.h/180)};
    }
    void validate(POINT point){
        guard(current);idle();guard(current);
        if(GetAncestor(WindowFromPoint(point),GA_ROOT)!=handle(current))throw WindowUnavailable("Цель перекрыта другим окном");
    }
    void aim(P p)override{
        if(p.x<1||p.x>319||p.y<1||p.y>179)throw Lost("Координата за полем");
        auto point=target(p);validate(point);
        // Give the game a local motion event near the destination, even after camera rotation.
        POINT from{};
        if(GetCursorPos(&from)&&(std::abs(from.x-point.x)>40||std::abs(from.y-point.y)>40)){
            POINT approach{point.x+(point.x<current.x+current.w/2?4:-4),point.y};
            validate(approach);move(approach);
        }
        move(point);validate(point);
    }
    void press(P p)override{
        auto point=target(p);POINT actual{};
        if(!GetCursorPos(&actual)||actual.x!=point.x||actual.y!=point.y)aim(p);
        else wait(22);
        validate(point);
        if(!GetCursorPos(&actual)||std::abs(actual.x-point.x)>2||std::abs(actual.y-point.y)>2)throw Lost("Наведение прервано");
        validate(actual);
        {
            Button click(MOUSEEVENTF_LEFTDOWN,MOUSEEVENTF_LEFTUP);
            int hold=p.y>=140||p==P(253,127)||p==P(308,53)?110:85;
            for(int ms:{hold/2,hold-hold/2}){
                wait(ms);guard(current);
                if(!GetCursorPos(&actual)||std::abs(actual.x-point.x)>3||std::abs(actual.y-point.y)>3)
                    throw Lost("Курсор сместился во время клика. Проверьте Shift Lock и захват мыши в игре");
            }
            click.finish();
        }
        wait(30);
        validate(point);
    }
    void searchLegacy()override{
        // Fixed text, independent of the keyboard layout and the clipboard.
        auto key=[](WORD vk,WORD unicode=0){
            INPUT k{};k.type=INPUT_KEYBOARD;k.ki.wVk=vk;
            k.ki.wScan=unicode?unicode:WORD(MapVirtualKeyW(vk,MAPVK_VK_TO_VSC));
            if(unicode)k.ki.dwFlags=KEYEVENTF_UNICODE;
            return k;
        };
        auto up=[](INPUT k){k.ki.dwFlags|=KEYEVENTF_KEYUP;return k;};
        auto send=[&](std::initializer_list<INPUT> events){
            idle();guard(current);
            if(!visible(current))throw WindowUnavailable("Строка поиска перекрыта");
            INPUT data[4]{};
            std::copy(events.begin(),events.end(),data);
            guard(current);
            UINT n=SendInput(UINT(events.size()),data,sizeof(INPUT));
            if(n!=events.size()){
                for(size_t i=n;i<events.size();++i)
                    if(data[i].ki.dwFlags&KEYEVENTF_KEYUP)SendInput(1,&data[i],sizeof(INPUT));
                throw Lost("Windows отклонила ввод в поиск Roblox");
            }
        };
        if(down('A')||down(VK_RETURN))throw Lost("Ручной ввод в поиске");
        auto ctrl=key(VK_CONTROL),a=key('A'),enter=key(VK_RETURN);
        send({ctrl,a,up(a),up(ctrl)});wait(45);
        for(wchar_t c:L"fntd legacy"){
            if(!c)break;
            auto letter=key(0,c);
            send({letter,up(letter)});wait(14);
        }
        wait(70);send({enter,up(enter)});wait(30);guard(current);
    }
    void escapeMenu()override{
        constexpr int vk=VK_ESCAPE;
        idle();guard(current);
        if(!visible(current))throw WindowUnavailable("Меню перекрыто");
        if(down(vk))throw Lost("Ручной ввод в меню");
        INPUT e{};e.type=INPUT_KEYBOARD;e.ki.wVk=WORD(vk);
        e.ki.wScan=WORD(MapVirtualKeyW(vk,MAPVK_VK_TO_VSC));
        guard(current);
        if(SendInput(1,&e,sizeof e)!=1)throw Lost("Windows отклонила клавишу меню");
        e.ki.dwFlags=KEYEVENTF_KEYUP;
        auto release=[&]{if(SendInput(1,&e,sizeof e)!=1)SendInput(1,&e,sizeof e);};
        try{wait(65);guard(current);}catch(...){release();throw;}
        release();wait(35);guard(current);
    }
    void walk(int mask,int duration)override{
        constexpr int keys[]={'W','A','S','D',VK_SPACE,'E',VK_LEFT,VK_RIGHT};
        if(mask<=0||mask>255||duration<20||duration>320)throw Lost("Неверный шаг маршрута");
        auto send=[](int vk,bool release){
            INPUT event{};event.type=INPUT_KEYBOARD;
            event.ki.wScan=WORD(MapVirtualKeyW(vk,MAPVK_VK_TO_VSC));
            event.ki.dwFlags=KEYEVENTF_SCANCODE|(vk==VK_LEFT||vk==VK_RIGHT?KEYEVENTF_EXTENDEDKEY:0)|
                (release?KEYEVENTF_KEYUP:0);
            return SendInput(1,&event,sizeof event)==1;
        };
        auto release=[&](int held){
            for(int i=7;i>=0;i--)if(held&(1<<i))if(!send(keys[i],true))send(keys[i],true);
        };
        idle();guard(current);
        if(!visible(current))throw WindowUnavailable("Лобби перекрыто");
        for(int vk:keys)if(down(vk))throw Lost("Ручное управление персонажем");
        int held=0;
        try{
            for(int i=0;i<8;i++)if(mask&(1<<i)){
                guard(current);
                if(!send(keys[i],false))throw Lost("Windows отклонила шаг");
                held|=1<<i;
            }
            for(int t=0;t<duration;t+=12){wait(std::min(12,duration-t));guard(current);idle();}
        }catch(...){release(held);throw;}
        release(held);wait(35);guard(current);
    }
    void view(int dx,int dy,int wheel)override{
        P q(160,77);aim(q);POINT start=target(q);
        for(int n=0;n<std::abs(wheel);n++){
            validate(start);
            if(!mouse(MOUSEEVENTF_WHEEL,0,0,wheel<0?-120:120))throw Lost("Прокрутка недоступна");
            wait(40);
        }
        if(dx||dy){
            validate(start);
            // Relative motion can leave the pointer away from start even if a focus switch interrupts the turn.
            cursor.reset();
            {Button turn(MOUSEEVENTF_RIGHTDOWN,MOUSEEVENTF_RIGHTUP);
             wait(36);
             for(int i=0;i<8;i++){
                 guard(current);
                 POINT p{};
                 if(!GetCursorPos(&p)||std::abs(p.x-start.x)>std::abs(dx)*2+35||
                    std::abs(p.y-start.y)>std::abs(dy)*2+35||down(VK_LBUTTON))throw Lost("Поворот прерван");
                 if(!mouse(MOUSEEVENTF_MOVE,dx*(i+1)/8-dx*i/8,dy*(i+1)/8-dy*i/8))throw Lost("Windows отклонила поворот");
                 wait(12);
             }}
            cursor.reset();wait(50);aim(q);
        }
        wait(80);guard(current);
    }
};
}
void tileWindows(vector<Job>& jobs){
    MONITORINFO m{};m.cbSize=sizeof(m);
    if(!GetMonitorInfoW(MonitorFromWindow(handle(jobs.front().window),MONITOR_DEFAULTTONEAREST),&m))
        throw Lost("Не определена рабочая область");
    auto area=m.rcWork;
    int bx=0,by=0;
    for(auto& j:jobs){
        auto h=handle(j.window);auto w=identify(h);
        if(!w.id||w.pid!=j.window.pid||!(GetWindowLongPtrW(h,GWL_STYLE)&WS_CAPTION))
            throw Lost("Для сетки нужны открытые окна Roblox в оконном режиме");
        if(IsZoomed(h)){ShowWindow(h,SW_RESTORE);w=identify(h);}
        RECT r{};
        if(!w.id||!GetWindowRect(h,&r))throw Lost("Не удалось измерить рамку Roblox");
        bx=std::max(bx,int(r.right-r.left)-w.w);
        by=std::max(by,int(r.bottom-r.top)-w.h);
    }
    auto g=gridFor(int(jobs.size()),area.right-area.left,area.bottom-area.top,bx,by);
    if(!g.columns)throw Lost("Не хватает места для сетки от 800 × 450 · выберите меньше окон");
    for(int i=0;i<int(jobs.size());++i){
        auto h=handle(jobs[i].window);
        auto w=identify(h);RECT r{};
        if(!w.id||w.pid!=jobs[i].window.pid||!GetWindowRect(h,&r)||
           !SetWindowPos(h,HWND_TOP,area.left+i%g.columns*(g.width+bx),area.top+i/g.columns*(g.height+by),
                         g.width+r.right-r.left-w.w,g.height+r.bottom-r.top-w.h,SWP_NOACTIVATE|SWP_NOOWNERZORDER))
            throw Lost("Не удалось разместить окно Roblox");
    }
    // Allow time for Roblox to finish changing frame styles and resizing.
    for(int pass=0;pass<16;pass++){
        if(pass==5||pass==10){
            for(int i=0;i<int(jobs.size());++i){
                auto h=handle(jobs[i].window);auto w=identify(h);RECT r{};
                if(!w.id||w.pid!=jobs[i].window.pid||!GetWindowRect(h,&r))continue;
                SetWindowPos(h,HWND_TOP,area.left+i%g.columns*(g.width+bx),area.top+i/g.columns*(g.height+by),
                    g.width+r.right-r.left-w.w,g.height+r.bottom-r.top-w.h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
            }
        }
        Sleep(pass?125:250);
        string error;
        for(auto& j:jobs){
            auto w=identify(handle(j.window));
            string label="Окно №"+std::to_string(j.opt.slot)+" · ";
            if(!w.id||w.pid!=j.window.pid)error=label+"недоступно, обновите окна";
            else if(std::abs(w.w-g.width)>2||std::abs(w.h-g.height)>2)
                error=label+"размер "+std::to_string(w.w)+" × "+std::to_string(w.h)+
                    ", требуется "+std::to_string(g.width)+" × "+std::to_string(g.height);
            else if(w.x<area.left||w.y<area.top||w.x+w.w>area.right||w.y+w.h>area.bottom)
                error=label+"выходит за рабочую область";
            else if(DWORD pid=0;!visible(w,&pid))error=label+"перекрыто другим окном · PID "+std::to_string(pid);
            if(!error.empty())break;
            j.window=w;
        }
        if(error.empty())return;
        if(pass==15)throw Lost(error);
    }
}
vector<Window> enumerate(){
    vector<Window> windows;
    EnumWindows([](HWND h,LPARAM p)->BOOL{
        auto w=identify(h);
        if(w.id)reinterpret_cast<vector<Window>*>(p)->push_back(w);
        return TRUE;
    },LPARAM(&windows));
    std::sort(windows.begin(),windows.end(),[](auto a,auto b){return std::tie(a.y,a.x,a.pid)<std::tie(b.y,b.x,b.pid);});
    return windows;
}
std::unique_ptr<IO> desktop(uintptr_t owner,std::atomic<bool>& stop){return std::make_unique<Native>(owner,stop);}
}
