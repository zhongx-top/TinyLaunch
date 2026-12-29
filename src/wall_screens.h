#pragma once
#include <cmath>
#include <random>
#include <map>

namespace gifwall {
enum class Mode { System, Gif, Picture, Folder };
struct Choice {
    Mode mode=Mode::System;
    std::wstring path;
    int minutes=10;
    bool shuffle=false;
    bool operator==(const Choice&) const = default;
};
using Profiles=std::map<std::wstring,Choice>;
inline Profiles profiles;
inline bool separate=false;
struct Screen {
    std::wstring id,label,number;
    RECT bounds{};
    bool primary=false;
};
inline constexpr int periods[]={1,5,10,15,30,60,360,1440};
inline int PeriodIndex(int minutes) {
    for(int i=0;i<(int)ARRAYSIZE(periods);i++) if(periods[i]==minutes) return i;
    return 2;
}
inline BOOL CALLBACK Collect(HMONITOR monitor,HDC,LPRECT,LPARAM param) {
    auto& list=*reinterpret_cast<std::vector<Screen>*>(param);
    MONITORINFOEXW mi{}; mi.cbSize=sizeof(mi);
    if(!GetMonitorInfoW(monitor,&mi)) return TRUE;
    DISPLAY_DEVICEW device{}; device.cb=sizeof(device);
    for(DWORD n=0;EnumDisplayDevicesW(mi.szDevice,n,&device,EDD_GET_DEVICE_INTERFACE_NAME);++n)
        if(device.StateFlags&DISPLAY_DEVICE_ACTIVE) break;
    Screen s;
    s.id=device.DeviceID[0]?device.DeviceID:mi.szDevice;
    s.bounds=mi.rcMonitor;
    s.primary=(mi.dwFlags&MONITORINFOF_PRIMARY)!=0;
    const auto& r=s.bounds;
    std::wstring name=mi.szDevice;
    if(name.starts_with(L"\\\\.\\DISPLAY")) name.erase(0,11);
    s.number=name;
    s.label=L"显示器 "+name+(s.primary?L"（主屏）":L"   ")+std::to_wstring(r.right-r.left)+L" × "+
        std::to_wstring(r.bottom-r.top);
    if(*device.DeviceString && _wcsicmp(device.DeviceString,L"Generic PnP Monitor")) s.label+=std::wstring(L"    ")+device.DeviceString;
    list.push_back(std::move(s));
    return TRUE;
}
inline std::vector<Screen> Screens() {
    std::vector<Screen> list;
    auto old=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    EnumDisplayMonitors(nullptr,nullptr,Collect,reinterpret_cast<LPARAM>(&list));
    if(old) SetThreadDpiAwarenessContext(old);
    std::sort(list.begin(),list.end(),[](const Screen& a,const Screen& b){
        if(a.primary!=b.primary) return a.primary;
        return a.label<b.label;
    });
    return list;
}
inline bool IsFolderImage(const std::wstring& path) {
    auto dot=path.find_last_of(L'.');
    if(dot==std::wstring::npos) return false;
    auto ext=path.c_str()+dot;
    return !_wcsicmp(ext,L".jpg") || !_wcsicmp(ext,L".jpeg") || !_wcsicmp(ext,L".png") || !_wcsicmp(ext,L".bmp");
}
inline std::vector<std::wstring> Pictures(const std::wstring& dir) {
    std::vector<std::wstring> paths;
    if(dir.empty()) return paths;
    auto prefix=dir+(dir.back()==L'\\'?L"":L"\\");
    WIN32_FIND_DATAW data{};
    HANDLE scan=FindFirstFileW((prefix+L"*").c_str(),&data);
    if(scan==INVALID_HANDLE_VALUE) return paths;
    do {
        if(!(data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM)) &&
           IsFolderImage(data.cFileName)) paths.push_back(prefix+data.cFileName);
    } while(FindNextFileW(scan,&data));
    FindClose(scan);
    std::sort(paths.begin(),paths.end());
    return paths;
}
}
