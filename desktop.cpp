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
        const double until=now()+ms*.001;
        for(;;){
            check();
            const double remaining=until-now();
            if(remaining<=0)break;
            Sleep(DWORD(std::clamp(int(std::ceil(remaining*1000)),1,10)));
        }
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
            // The previous loop slept twice per 12 ms *plus* focus checks.
            // Count all elapsed time against the teacher's movement duration.
            const double until=now()+duration*.001;
            while(true){
                const double remaining=until-now();
                if(remaining<=0)break;
                wait(std::clamp(int(std::ceil(remaining*1000)),1,10));
                guard(current);idle();
            }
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
namespace {
void gridCheck(const std::atomic<bool>* stop){
    if((stop&&stop->load())||down(VK_END))throw Stopped{};
}
void gridWait(int ms,const std::atomic<bool>* stop){
    while(ms>0){gridCheck(stop);Sleep(std::min(ms,25));ms-=25;}
    gridCheck(stop);
}
bool framed(HWND h){return (GetWindowLongPtrW(h,GWL_STYLE)&WS_CAPTION)==WS_CAPTION;}
bool fullscreen(HWND h){
    RECT r{};MONITORINFO info{};info.cbSize=sizeof(info);
    if(framed(h)||!GetWindowRect(h,&r)||!GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONULL),&info))return false;
    auto m=info.rcMonitor;
    return abs(r.left-m.left)<=2&&abs(r.top-m.top)<=2&&abs(r.right-m.right)<=2&&abs(r.bottom-m.bottom)<=2;
}
struct NativeGrid {
    const std::atomic<bool>* stop;
    void wait(int ms){gridWait(ms,stop);}
    bool prepare(const Job& j,const Logger& log){
        return prepareGridWindow(j.window,j.opt.slot,log,stop);
    }
    bool measure(Window& w,RECT& r){
        auto h=handle(w);auto current=identify(h);
        if(!current.id||current.pid!=w.pid||!framed(h)||IsZoomed(h)||!GetWindowRect(h,&r))return false;
        w=current;return true;
    }
    bool work(Window w,RECT& r){
        MONITORINFO m{};m.cbSize=sizeof(m);
        if(!GetMonitorInfoW(MonitorFromWindow(handle(w),MONITOR_DEFAULTTONEAREST),&m))return false;
        r=m.rcWork;return true;
    }
    void move(Window w,int x,int y,int width,int height){
        gridCheck(stop);
        SetWindowPos(handle(w),HWND_TOP,x,y,width,height,
                     SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_ASYNCWINDOWPOS);
    }
    bool clear(Window w,DWORD& blocker){return visible(w,&blocker);}
};
template<class Backend>
void arrangeGrid(vector<Job>& jobs,const Logger& log,Backend& api){
    auto drop=[&](auto reason){
        std::erase_if(jobs,[&](Job& j){
            string error=reason(j);
            if(error.empty())return false;
            log(j.opt.slot,"Автосетка · пропускаю окно · "+error);
            return true;
        });
        if(jobs.empty())throw Lost("Автосетка · нет доступных окон Roblox");
    };
    drop([&](Job& j){return api.prepare(j,log)?"":"нет подтверждённого оконного режима";});
    while(true){
        int bx=0,by=0;RECT area{};
        drop([&](Job& j){
            RECT r{};
            if(!api.measure(j.window,r))return "окно недоступно";
            bx=std::max(bx,int(r.right-r.left)-j.window.w);
            by=std::max(by,int(r.bottom-r.top)-j.window.h);
            return "";
        });
        if(!api.work(jobs.front().window,area))throw Lost("Не определена рабочая область");
        auto g=gridFor(int(jobs.size()),area.right-area.left,area.bottom-area.top,bx,by);
        if(!g.columns){
            log(jobs.back().opt.slot,"Автосетка · не помещается на экране, пропускаю окно");
            jobs.pop_back();
            if(jobs.empty())throw Lost("Не хватает места для сетки от 800 × 450");
            continue;
        }
        auto x=[&](int i){return area.left+i%g.columns*(g.width+bx);};
        auto y=[&](int i){return area.top+i/g.columns*(g.height+by);};
        vector<string> errors(jobs.size()),blocked(jobs.size());
        int stable=0;
        for(int pass=0;pass<16;++pass){
            if(pass==0||pass==5||pass==10){
                for(int i=0;i<int(jobs.size());++i){
                    auto& w=jobs[i].window;RECT r{};
                    if(api.measure(w,r))api.move(w,x(i),y(i),g.width+r.right-r.left-w.w,g.height+r.bottom-r.top-w.h);
                }
            }
            api.wait(pass?110:220);
            bool ok=true;
            for(int i=0;i<int(jobs.size());++i){
                auto& w=jobs[i].window;RECT r{};DWORD pid=0;
                errors[i].clear();blocked[i].clear();
                if(!api.measure(w,r))errors[i]="окно недоступно или изменился PID";
                else if(std::abs(w.w-g.width)>2||std::abs(w.h-g.height)>2)
                    errors[i]="размер "+std::to_string(w.w)+" × "+std::to_string(w.h)+", требуется "+
                        std::to_string(g.width)+" × "+std::to_string(g.height);
                else if(abs(r.left-x(i))>2||abs(r.top-y(i))>2||w.x<area.left||w.y<area.top||
                        w.x+w.w>area.right||w.y+w.h>area.bottom)errors[i]="окно вне ячейки";
                else if(!api.clear(w,pid))blocked[i]="перекрыто другим окном · PID "+std::to_string(pid);
                if(!errors[i].empty()||!blocked[i].empty())ok=false;
            }
            stable=ok?stable+1:0;
            if(stable>=2)return;
        }
        // Exclude a broken frame before blaming healthy windows underneath it.
        bool geometry=std::any_of(errors.begin(),errors.end(),[](auto& e){return !e.empty();});
        if(!geometry&&std::all_of(blocked.begin(),blocked.end(),[](auto& e){return e.empty();}))return;
        size_t index=0;
        drop([&](Job&){return (geometry?errors:blocked)[index++];});
    }
}
}
bool prepareGridWindow(Window w,int slot,const Logger& log,const std::atomic<bool>* stop){
    gridCheck(stop);
    auto h=handle(w);
    auto valid=[&]{auto current=identify(h);return current.id&&current.pid==w.pid;};
    if(!valid())return false;
    if(!framed(h)){
        if(!fullscreen(h))return false;
        if(GetForegroundWindow()!=h)SetForegroundWindow(h);
        for(int i=0;i<12&&GetForegroundWindow()!=h;++i)gridWait(25,stop);
        gridWait(60,stop);
        if(!valid())return false;
        if(!framed(h)){
            if(!fullscreen(h)||down(VK_CONTROL)||down(VK_SHIFT)||down(VK_MENU)||down(VK_LWIN)||
               down(VK_RWIN)||down(VK_F11)||down(VK_LBUTTON)||down(VK_RBUTTON))return false;
            INPUT keys[2]{};
            for(auto& k:keys){k.type=INPUT_KEYBOARD;k.ki.wVk=VK_F11;k.ki.wScan=WORD(MapVirtualKeyW(VK_F11,MAPVK_VK_TO_VSC));}
            keys[1].ki.dwFlags=KEYEVENTF_KEYUP;
            gridCheck(stop);
            if(GetForegroundWindow()!=h)return false;
            UINT sent=SendInput(2,keys,sizeof(INPUT));
            if(sent==1)SendInput(1,keys+1,sizeof(INPUT));
            if(sent!=2)return false;
            log(slot,"Автосетка · F11 отправлена, жду рамку окна");
        }
    }
    bool restored=false;
    for(int i=0;i<32;++i){
        if(valid()&&framed(h)){
            if(!IsZoomed(h)){
                if(i==0&&!restored)return true;
                gridWait(100,stop);
                if(valid()&&framed(h)&&!IsZoomed(h))return true;
            }else if(!restored){ShowWindowAsync(h,SW_RESTORE);restored=true;}
        }
        gridWait(60,stop);
    }
    return false;
}
void tileWindows(vector<Job>& jobs,const Logger& log,const std::atomic<bool>* stop){
    NativeGrid api{stop};
    arrangeGrid(jobs,log,api);
    if(log)log(0,"Автосетка · проверено окон "+std::to_string(jobs.size()));
}
bool gridSelfTest(){
    struct Fake {
        Window windows[7]{};
        int moves[7]{},reject=0,stuck=0,hidden=0,delay=0,width=2560,height=1400;
        bool cancel=false;
        void wait(int){if(cancel)throw Stopped{};}
        bool prepare(const Job& j,const Logger&){return j.opt.slot!=reject;}
        bool work(Window,RECT& r){r={0,0,width,height};return true;}
        bool measure(Window& w,RECT& r){
            if(w.pid!=windows[w.id].pid)return false;
            w=windows[w.id];r={w.x-8,w.y-31,w.x+w.w+8,w.y+w.h+8};return true;
        }
        void move(Window w,int x,int y,int width,int height){
            int n=int(w.id);++moves[n];
            if(n==stuck||(n==delay&&moves[n]==1))return;
            windows[n]={w.id,w.pid,x+8,y+31,width-16,height-39};
        }
        bool clear(Window w,DWORD&){return int(w.id)!=hidden;}
    };
    for(int test=0;test<8;++test){
        Fake api;
        vector<Job> jobs;
        for(int i=1;i<=6;++i){
            Job j{};j.opt.slot=i;j.opt.infinite=i%2;j.opt.level=i;
            j.window=api.windows[i]={uintptr_t(i),DWORD(100+i),8,31,1200,700};
            jobs.push_back(j);
        }
        if(test==1)api.reject=3;
        if(test==2)api.stuck=3;
        if(test==3)api.hidden=3;
        if(test==4)api.delay=3;
        if(test==5)api.windows[3].pid++;
        if(test==6)api.cancel=true;
        if(test==7){api.width=1920;api.height=1040;jobs.resize(4);}
        bool partial=test==1||test==2||test==3||test==5;
        int skipped=0;
        try{arrangeGrid(jobs,[&](int slot,const string&){skipped=slot;},api);}
        catch(Stopped&){if(test==6)continue;return false;}
        catch(...){return false;}
        if(test==6||jobs.size()!=(partial?5u:test==7?4u:6u)||skipped!=(partial?3:0))return false;
        if(((test==1||test==5)&&api.moves[3])||(test==4&&api.moves[3]<2))return false;
        for(auto& j:jobs){
            int n=j.opt.slot;
            if((partial&&n==3)||j.window.pid!=DWORD(100+n)||j.opt.level!=n||j.opt.infinite!=bool(n%2)||
               j.window.w<800||j.window.h<450||j.window!=api.windows[n])return false;
        }
    }
    fprintf(stderr,"RC13.3: grid 6/6, isolated failures, retry, PID swap, End, 1080p OK\n");
    return true;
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
