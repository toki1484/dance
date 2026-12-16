#include "mn1_windows.hpp"
#include <shellscalingapi.h>
#include <algorithm>
#include <set>
#include <tuple>

namespace hi::mn1 {
namespace {
template<size_t N> Model identify(const WCHAR (&name)[N]){
    char utf8[4*N];
    const int len=int(std::find(name,name+N,L'\0')-name);
    const int bytes=WideCharToMultiByte(CP_UTF8,0,name,len,utf8,sizeof(utf8),nullptr,nullptr);
    return bytes>0 ? classify(std::string_view(utf8,size_t(bytes))) : Model::Unknown;
}

std::vector<DISPLAYCONFIG_PATH_INFO> activePaths(){
    // Re-query the sizes if a display is attached between the two calls.
    for(int attempt=0;attempt<4;++attempt){
        UINT32 n=0,m=0;
        constexpr UINT32 flags=QDC_ONLY_ACTIVE_PATHS;
        if(GetDisplayConfigBufferSizes(flags,&n,&m)!=ERROR_SUCCESS || !n || !m)break;
        std::vector<DISPLAYCONFIG_PATH_INFO> paths(n);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(m);
        LONG rc=QueryDisplayConfig(flags,&n,paths.data(),&m,modes.data(),nullptr);
        if(rc==ERROR_INSUFFICIENT_BUFFER)continue;
        if(rc!=ERROR_SUCCESS)break;
        paths.resize(n);
        return paths;
    }
    return {};
}
struct Scan {
    Screens* screens;
    const ScreenMap* map;
};
struct Observe {
    const Screens* screens;
    std::vector<HWND>* snapshot;
    bool includeHidden=false;
    Model result=Model::Unknown;
};
bool clientBounds(HWND hwnd,RECT& out);
bool presentation(HWND hwnd,bool onMini);
}
bool Fit::isAperture(const RECT& signal,const RECT& client){
    // The MN1 shows only the central portrait strip of the desktop signal.
    // Stretching an already composed strip changes its pixel registration.
    const LONG w=signal.right-signal.left,h=signal.bottom-signal.top;
    if(!((w==3840 && h==2160) || (w==1920 && h==1080)))return false;
    const LONG inset=(w-h/2)/2;
    return client.left==signal.left+inset && client.right==signal.right-inset &&
           client.top==signal.top && client.bottom==signal.bottom;
}
Model ScreenMap::combine(Model a,Model b){
    if(a==Model::Unknown)return b;
    if(b==Model::Unknown||a==b)return a;
    return Model::Other;
}
void ScreenMap::add(const std::wstring& source,Model model){
    if(model==Model::Unknown)return;
    if(model==Model::MN1)++inventory.mini;
    else ++inventory.others;
    if(model==Model::SR1)++inventory.sr1;
    if(model==Model::SR2)++inventory.sr2;
    if(!source.empty())targets.push_back({source,model});
}
Model ScreenMap::lookup(const wchar_t* source) const{
    Model result=Model::Unknown;
    for(const auto& t:targets)
        if(_wcsicmp(source,t.source.c_str())==0)result=combine(result,t.model);
    return result;
}
bool ScreenMap::sameRoutes(const ScreenMap& other) const{
    // Include physical targets whose source name was unavailable. CCD path
    // enumeration order and the casing of a GDI source name are immaterial.
    const auto& b=other.inventory;
    return inventory.mini==b.mini && inventory.others==b.others &&
        inventory.sr1==b.sr1 && inventory.sr2==b.sr2 &&
        std::is_permutation(targets.begin(),targets.end(),other.targets.begin(),other.targets.end(),
            [](const Target& a,const Target& b){
                return a.model==b.model && _wcsicmp(a.source.c_str(),b.source.c_str())==0;
            });
}
ScreenMap ScreenMap::active(){
    ScreenMap map;
    std::set<std::tuple<LONG,DWORD,UINT32>> seen;
    std::vector<Model> unassigned;
    for(const auto& path:activePaths()){
        if(!(path.flags&DISPLAYCONFIG_PATH_ACTIVE))continue;
        const auto& dst=path.targetInfo;
        DISPLAYCONFIG_TARGET_DEVICE_NAME info{};
        info.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(info),dst.adapterId,dst.id};
        if(DisplayConfigGetDeviceInfo(&info.header)!=ERROR_SUCCESS)continue;
        const Model model=identify(info.monitorFriendlyDeviceName);
        if(model==Model::Unknown)continue;
        if(!seen.emplace(dst.adapterId.HighPart,dst.adapterId.LowPart,dst.id).second)continue;
        const auto& src=path.sourceInfo;
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(name),src.adapterId,src.id};
        if(DisplayConfigGetDeviceInfo(&name.header)==ERROR_SUCCESS)map.add(name.viewGdiDeviceName,model);
        else unassigned.push_back(model);
    }
    // Drivers without a CCD friendly name may still expose the monitor name.
    // Only fill missing sources, never double count CCD targets.
    for(DWORD i=0;;++i){
        DISPLAY_DEVICEW adapter{};adapter.cb=sizeof(adapter);
        if(!EnumDisplayDevicesW(nullptr,i,&adapter,0))break;
        if(!(adapter.StateFlags&DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
           (adapter.StateFlags&DISPLAY_DEVICE_MIRRORING_DRIVER) ||
           map.lookup(adapter.DeviceName)!=Model::Unknown)continue;
        for(DWORD j=0;;++j){
            DISPLAY_DEVICEW monitor{};monitor.cb=sizeof(monitor);
            if(!EnumDisplayDevicesW(adapter.DeviceName,j,&monitor,0))break;
            if(!(monitor.StateFlags&DISPLAY_DEVICE_ACTIVE))continue;
            const Model model=identify(monitor.DeviceString);
            map.add(adapter.DeviceName,model);
            auto old=std::find(unassigned.begin(),unassigned.end(),model);
            if(old!=unassigned.end())unassigned.erase(old);
        }
    }
    // Keep any target without a usable source in the counts, never guess
    // which desktop monitor it belongs to.
    for(auto model:unassigned)map.add(L"",model);
    return map;
}

BOOL CALLBACK Screens::enumerate(HMONITOR monitor,HDC,LPRECT,LPARAM data){
    auto& scan=*reinterpret_cast<Scan*>(data);
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    if(!GetMonitorInfoW(monitor,&info))return FALSE;
    scan.screens->surfaces.push_back({monitor,info.rcMonitor,scan.map->lookup(info.szDevice)});
    return TRUE;
}
void Screens::scan(HWND previewWindow,const ScreenMap& map){
    preview=previewWindow;
    refresh(map);
    existing.clear();
    Observe capture{this,&existing,true};
    EnumWindows(inspect,reinterpret_cast<LPARAM>(&capture));
}
bool Screens::refresh(const ScreenMap& map){
    // A driver changing resolution at XR startup can change every HMONITOR
    // and rectangle. Refresh those bounds without closing a valid session,
    // or hiding the runtime window by taking another HWND snapshot.
    Screens next;
    Scan scan{&next,&map};
    if(!EnumDisplayMonitors(nullptr,nullptr,enumerate,reinterpret_cast<LPARAM>(&scan)))return false;
    const bool changed=!routes.sameRoutes(map);
    routes=map;
    inventory=map.inventory;
    surfaces.swap(next.surfaces);
    return changed;
}
HMONITOR Screens::previewMonitor() const{
    HMONITOR primary=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    HMONITOR alternate=nullptr;
    for(const auto& surface:surfaces){
        if(surface.model!=Model::Unknown)continue;
        if(surface.monitor==primary)return primary;
        if(!alternate)alternate=surface.monitor;
    }
    return alternate?alternate:primary;
}
BOOL CALLBACK Screens::inspect(HWND hwnd,LPARAM data){
    auto& query=*reinterpret_cast<Observe*>(data);
    const auto& screens=*query.screens;
    if(hwnd==screens.preview)return TRUE;
    DWORD pid=0;
    GetWindowThreadProcessId(hwnd,&pid);
    if(pid!=GetCurrentProcessId())return TRUE;
    // Remember even hidden pre-existing windows so showing a dialog after
    // startup cannot turn it into an XR surface.
    if(!query.includeHidden && (!IsWindowVisible(hwnd) || IsIconic(hwnd)))return TRUE;
    if(query.snapshot){
        query.snapshot->push_back(hwnd);
        return TRUE;
    }
    if(std::find(screens.existing.begin(),screens.existing.end(),hwnd)!=screens.existing.end())return TRUE;
    RECT window{};
    if(!GetWindowRect(hwnd,&window))return TRUE;
    for(const auto& surface:screens.surfaces){
        if(surface.model==Model::Unknown)continue;
        const RECT& r=surface.bounds;
        // Allow a few pixels of non-client border rounding. An output spanning
        // both SR models counts against the target even if the MN1 is covered.
        if(window.left<=r.left+3 && window.top<=r.top+3 &&
           window.right>=r.right-3 && window.bottom>=r.bottom-3)
            query.result=ScreenMap::combine(query.result,surface.model);
        else if(surface.model==Model::MN1){
            RECT client{};
            if(clientBounds(hwnd,client) && Fit::isAperture(r,client) && presentation(hwnd,true))
                query.result=ScreenMap::combine(query.result,Model::MN1);
        }
    }
    return TRUE;
}
namespace {
// Client coordinates are the pixels receiving the compositor's output. The
// outer frame may include a DPI-dependent border or extend under the taskbar.
bool clientBounds(HWND hwnd,RECT& out){
    RECT local{};
    POINT topLeft{};
    if(!GetClientRect(hwnd,&local) || !ClientToScreen(hwnd,&topLeft))return false;
    out=local;
    OffsetRect(&out,topLeft.x,topLeft.y);
    return true;
}

// Only inspect a new presentation surface in this process. Don't synchronously
// ask a separate runtime thread for its title while it may be waiting for XR.
bool presentation(HWND hwnd,bool onMini){
    wchar_t name[192]{},title[256]{};
    if(!GetClassNameW(hwnd,name,192) || name[0]==L'#' ||
       !_wcsicmp(name,L"HiyoriNative") || !_wcsicmp(name,L"tooltips_class32") ||
       !_wcsicmp(name,L"ComboLBox") || !_wcsicmp(name,L"IME"))return false;
    const auto style=GetWindowLongPtrW(hwnd,GWL_STYLE);
    const auto ex=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
    if((style&(WS_CHILD|WS_DISABLED)) || (ex&(WS_EX_TRANSPARENT|WS_EX_LAYERED|WS_EX_DLGMODALFRAME)) ||
       GetMenu(hwnd))return false;
    // Read the system-maintained caption without sending WM_GETTEXT to a
    // rendering thread that might be waiting for xrEndFrame.
    const int chars=InternalGetWindowText(hwnd,title,256);
    const auto kind=identify(name),caption=identify(title);
    for(auto model:{kind,caption})
        if(model==Model::SR1 || model==Model::SR2 || model==Model::Other)return false;
    const bool branded=kind==Model::MN1 || kind==Model::Generic ||
                       caption==Model::MN1 || caption==Model::Generic;
    if(branded)return !GetWindow(hwnd,GW_OWNER) || (style&WS_POPUP);
    // Some renderers use a generic, borderless OpenXR popup. Its physical
    // MN1 destination must be independently known in this case.
    const bool generic=!chars || !_wcsicmp(title,L"OpenXR") || !_wcsicmp(title,L"OpenXR Output");
    return onMini && generic && (style&WS_POPUP) && !(style&WS_CAPTION) &&
           !(ex&WS_EX_TOOLWINDOW) && !GetWindow(hwnd,GW_OWNER);
}
}
SIZE Screens::miniSize() const{
    // The desktop signal determines pixel density only. It never identifies
    // a model or authorizes moving a window.
    for(const auto& s:surfaces)if(inventory.mini==1 && s.model==Model::MN1)
        return {s.bounds.right-s.bounds.left,s.bounds.bottom-s.bounds.top};
    if(!inventory.mini && !inventory.others && surfaces.size()==1){
        const auto& r=surfaces.front().bounds;
        return {r.right-r.left,r.bottom-r.top};
    }
    return {};
}
int Screens::scalePercent() const{
    if(inventory.mini!=1)return 0;
    for(const auto& s:surfaces)if(s.model==Model::MN1){
        DEVICE_SCALE_FACTOR factor{};
        if(SUCCEEDED(GetScaleFactorForMonitor(s.monitor,&factor)))return int(factor);
    }
    return 0;
}
Fit Screens::fitOutput(bool namedMini,bool manual) const{
    // If EDID is absent, require BOTH an explicit MN1 from XR and a named
    // SR presentation window. Never infer an MN1 from its signal resolution.
    const bool unnamed=namedMini && !inventory.mini && !inventory.others;
    if(!unnamed && inventory.mini!=1)return {};
    std::vector<HWND> windows;
    Observe capture{this,&windows};
    EnumWindows(inspect,reinterpret_cast<LPARAM>(&capture));
    HWND output=nullptr;
    Fit fit{};
    for(auto hwnd:windows){
        if(std::find(existing.begin(),existing.end(),hwnd)!=existing.end())continue;
        RECT client{};
        if(!clientBounds(hwnd,client) || client.right-client.left<120 || client.bottom-client.top<80)continue;
        auto monitor=MonitorFromRect(&client,MONITOR_DEFAULTTONULL);
        const auto match=std::find_if(surfaces.begin(),surfaces.end(),
            [monitor](const Surface& s){return s.monitor==monitor;});
        if(match==surfaces.end() || (match->model!=Model::MN1 && !unnamed))continue;
        if(!presentation(hwnd,!unnamed))continue;
        if(output)return {Fit::Ambiguous}; // a second plausible renderer
        output=hwnd;
        fit.before=fit.after=client;
        fit.target=match->bounds;
    }
    if(!output)return {};
    const auto& b=fit.target;
    if(EqualRect(&fit.before,&b)){
        fit.state=Fit::Full;
        return fit;
    }
    if(Fit::isAperture(b,fit.before)){
        fit.state=Fit::Aperture;
        return fit;
    }
    if(!manual){
        fit.state=Fit::Observed;
        return fit;
    }
    fit.state=Fit::Failed;
    DWORD pid=0;
    const DWORD thread=GetWindowThreadProcessId(output,&pid);
    if(!thread || pid!=GetCurrentProcessId())return fit;
    // Never change Z order, focus, Windows display mode or desktop scaling.
    // Don't block on a compositor's message loop on another thread.
    UINT flags=SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOOWNERZORDER;
    if(thread!=GetCurrentThreadId())flags|=SWP_ASYNCWINDOWPOS;
    const auto style=GetWindowLongPtrW(output,GWL_STYLE);
    const auto ex=GetWindowLongPtrW(output,GWL_EXSTYLE);
    constexpr LONG_PTR borders=WS_CAPTION|WS_THICKFRAME;
    constexpr LONG_PTR edges=WS_EX_WINDOWEDGE|WS_EX_CLIENTEDGE|WS_EX_STATICEDGE;
    if((style&borders) || (ex&edges)){
        // Changing styles on another thread can deadlock while it is waiting
        // for the next frame. Fit the client area including its existing trim.
        if(thread!=GetCurrentThreadId()){
            RECT outer{};
            if(GetWindowRect(output,&outer) &&
               SetWindowPos(output,nullptr,b.left+outer.left-fit.before.left,b.top+outer.top-fit.before.top,
                            b.right-b.left+outer.right-outer.left-(fit.before.right-fit.before.left),
                            b.bottom-b.top+outer.bottom-outer.top-(fit.before.bottom-fit.before.top),flags))
                fit.state=Fit::Pending;
            return fit;
        }
        SetWindowLongPtrW(output,GWL_STYLE,(style&~borders)|WS_POPUP);
        SetWindowLongPtrW(output,GWL_EXSTYLE,ex&~edges);
        flags|=SWP_FRAMECHANGED;
    }
    if(SetWindowPos(output,nullptr,b.left,b.top,b.right-b.left,b.bottom-b.top,flags)){
        if(clientBounds(output,fit.after) && EqualRect(&fit.after,&b))fit.state=Fit::Adjusted;
        else if(flags&SWP_ASYNCWINDOWPOS)fit.state=Fit::Pending;
    }else if(flags&SWP_FRAMECHANGED){
        SetWindowLongPtrW(output,GWL_STYLE,style);
        SetWindowLongPtrW(output,GWL_EXSTYLE,ex);
    }
    return fit;
}
Model Screens::output() const{
    Observe query{this,nullptr};
    EnumWindows(inspect,reinterpret_cast<LPARAM>(&query));
    return query.result;
}
}
