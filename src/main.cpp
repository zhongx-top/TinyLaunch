#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shldisp.h>
#include <commdlg.h>
#include <commctrl.h>
#include <UIAutomation.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <imm.h>
#pragma comment(lib,"imm32.lib")
#pragma comment(lib,"comctl32.lib")
#pragma comment(lib,"iphlpapi.lib")
#pragma comment(lib,"pdh.lib")
#include <string>
#include <vector>
#include <algorithm>
#include <unordered_map>
#include <cmath>
#include "metrics.h"
#include "startup.h"
#include "slideshow.h"
#include "gifwall.h"

#include "ai_quota.h"
#include "agy_install.h"
#include "updates.h"
#include "first_run.h"
struct Item { std::wstring name, target, args, dir, group, icon; };
enum class SystemAction { None,Desktop,MonitorOff,Lock,SignOut };
SystemAction SystemActionFor(const std::wstring& target) {
    if(target==L"tinylaunch:desktop") return SystemAction::Desktop;
    if(target==L"tinylaunch:monitor-off") return SystemAction::MonitorOff;
    if(target==L"tinylaunch:lock") return SystemAction::Lock;
    if(target==L"tinylaunch:sign-out") return SystemAction::SignOut;
    return SystemAction::None;
}
HINSTANCE app;
HWND host, panel, settings, startupCheck, autoHideCheck, opacitySlider, opacityLabel, themeCombo, launchCombo, spacePathEdit, metricsCheck;
HFONT font;
HFONT iconFont;
HFONT tileGlyphFont=nullptr;
int tileGlyphFontSize=0;
HBRUSH darkBrush, inputBrush;
std::vector<HICON> icons;
std::vector<std::wstring> groups;
std::vector<size_t> visibleItems;
struct SpaceFile { Item item; DWORD attributes=0; bool parent=false; };
std::vector<SpaceFile> spaceFiles;
std::vector<HICON> spaceIcons;
std::wstring spaceRoot,spaceDirectory,spaceError;
bool spaceActive=false;
bool metricsEnabled=true;
bool systemToolsInitialized=false;
bool advancedNetworkInitialized=false;
HWND metricsWindow=nullptr;
constexpr UINT MetricsTimer=71;
constexpr UINT MonitorOffTimer=72;
struct PanelEntry { int id; RECT rect; std::wstring text; };
std::vector<PanelEntry> entries;
int hoveredId=0, focusedId=0, iconSize=36, wheelRemainder=0;
int tileWidth=98, tileHeight=90;
bool panelInteraction=false;
bool autoHide=true, darkTheme=true, doubleClickLaunch=true;
int backgroundTransparency=0, themeMode=1;
struct Palette { COLORREF background,sidebar,input,hover,selected,focus,text,muted,accent; };
Palette colors{RGB(32,32,32),RGB(29,29,29),RGB(44,44,44),RGB(61,61,61),RGB(46,46,46),RGB(43,43,43),RGB(238,238,238),RGB(175,175,175),RGB(96,165,250)};
HDC canvasDC=nullptr;
HBITMAP canvasBitmap=nullptr;
DWORD* canvasBits=nullptr;
int canvasWidth=0, canvasHeight=0;
bool animationActive=false;
HDC animationSourceDC=nullptr, animationFrameDC=nullptr;
HBITMAP animationSourceBitmap=nullptr, animationFrameBitmap=nullptr;
DWORD* animationSourceBits=nullptr;
DWORD* animationFrameBits=nullptr;
RECT animationBounds{};
POINT animationAnchor{};
ULONGLONG animationStart=0;
bool animationShowing=false;
constexpr UINT AnimationTimer=70;
int activeGroup=0, scrollRow=0;
int panelWidth=650, panelHeight=470, groupScroll=0;
int layoutColumns=5, layoutRows=5, layoutGroupRows=1;
bool resizing=false;
int resizeCorner=0;
POINT resizeStart{};
RECT resizeBounds{};
struct IconDragState { int source=-1,target=-1; POINT origin{}; bool active=false; } iconDrag;
IconDragState categoryDrag;
bool panelDirty=true;
bool previewMode=false; // Layout review only; normal launches always auto-hide.
int Scale(int value) { return MulDiv(value,GetDpiForSystem(),96); }
struct DoubleClickTracker {
    DWORD lastTime=0; POINT lastPoint{}; bool armed=false;
    bool Click(POINT p,DWORD time) {
        bool doubleClick=armed && time-lastTime<=GetDoubleClickTime() &&
            abs(p.x-lastPoint.x)<=GetSystemMetrics(SM_CXDOUBLECLK)/2 &&
            abs(p.y-lastPoint.y)<=GetSystemMetrics(SM_CYDOUBLECLK)/2;
        lastPoint=p; lastTime=time; armed=!doubleClick; return doubleClick;
    }
} doubleClickTracker;
DoubleClickTracker iconClickTracker;
int iconClickId=0;
bool ShouldActivateClick(int id,POINT point,DWORD time) {
    if(id<3000 || !doubleClickLaunch) { iconClickTracker.armed=false; iconClickId=0; return id!=0; }
    if(iconClickId!=id) iconClickTracker.armed=false;
    iconClickId=id;
    return iconClickTracker.Click(point,time);
}
void RebuildPanel();
void Rounded(HDC dc,RECT r,COLORREF color,int radius);
void Label(HDC dc,const std::wstring& text,RECT rect,COLORREF color,UINT flags);
void HidePanel();
void TickAnimation();
void StopAnimation();
void ShowPanelInstant();
bool ReloadSpace();
void SpaceContextMenu(POINT p,int id);
void ConfigureMetrics();
void StopMetrics();
void UpdateMetrics();
void RenderMetrics();
HBITMAP CreateARGB(int width,int height,DWORD** bits);
std::wstring configPath;
std::vector<Item> items;
HANDLE workerEvent, workerThread;
SRWLOCK pointLock = SRWLOCK_INIT;
POINT pendingPoint{};
volatile LONG stopping = 0;
POINT mouseDown{};
bool taskbarDown = false;
constexpr UINT ShowMenuMessage = WM_APP + 1;

std::wstring Read(const wchar_t* section, const wchar_t* key, const wchar_t* fallback=L"") {
    wchar_t buf[32768];
    GetPrivateProfileStringW(section, key, fallback, buf, ARRAYSIZE(buf), configPath.c_str());
    return buf;
}
std::wstring Text(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s(n + 1, L'\0');
    GetWindowTextW(h, s.data(), n + 1); s.resize(n); return s;
}
std::wstring ExePath() {
    wchar_t buf[32768]; GetModuleFileNameW(nullptr, buf, ARRAYSIZE(buf)); return buf;
}
bool LegacyStartupEnabled() {
    HKEY key; bool enabled = false;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE, &key)==ERROR_SUCCESS) {
        wchar_t value[32768]; DWORD bytes=sizeof(value), type=0;
        if (RegQueryValueExW(key,L"TinyLaunch",nullptr,&type,(BYTE*)value,&bytes)==ERROR_SUCCESS && type==REG_SZ) {
            value[ARRAYSIZE(value)-1]=0;
            enabled = std::wstring(value)==L"\"" + ExePath() + L"\"";
        }
        RegCloseKey(key);
} return enabled;
}
bool RemoveLegacyStartup() {
    HKEY key;
    LSTATUS opened=RegOpenKeyExW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",0,KEY_SET_VALUE,&key);
    if(opened==ERROR_FILE_NOT_FOUND) return true;
    if(opened!=ERROR_SUCCESS) return false;
    LSTATUS result=RegDeleteValueW(key,L"TinyLaunch");
    RegCloseKey(key); return result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND;
}
bool StartupEnabled() { return startup::EnabledForPath(ExePath()) || LegacyStartupEnabled(); }
bool SetStartup(bool enabled) {
    if(enabled) return startup::Install(ExePath()) && RemoveLegacyStartup();
    return startup::Remove() && RemoveLegacyStartup();
}
void EnsureGroups() {
    for(auto& it:items) {
        if(it.group.empty()) it.group=L"常用";
        if(std::find(groups.begin(),groups.end(),it.group)==groups.end()) groups.push_back(it.group);
    }
    if(groups.empty()) groups.push_back(L"常用");
    activeGroup=std::clamp(activeGroup,0,(int)groups.size()-1);
}
void Load() {
    updates::enabled=GetPrivateProfileIntW(L"General",L"AutoUpdate",1,configPath.c_str())!=0;
    gifwall::separate=GetPrivateProfileIntW(L"General",L"SeparateWallpapers",0,configPath.c_str())!=0;
    gifwall::profiles.clear();
    auto countScreens=std::min(128u,GetPrivateProfileIntW(L"General",L"WallpaperCount",0,configPath.c_str()));
    for(UINT i=0;i<countScreens;++i) {
        auto section=L"Wallpaper"+std::to_wstring(i);
        auto id=Read(section.c_str(),L"Device");
        auto integer=[&](const wchar_t* k,int d){return GetPrivateProfileIntW(section.c_str(),k,d,configPath.c_str());};
        auto mode=integer(L"Mode",0);
        if(id.empty() || mode>3) continue;
        gifwall::profiles[id]={(gifwall::Mode)mode,Read(section.c_str(),L"Path"),
            gifwall::periods[gifwall::PeriodIndex(integer(L"Minutes",10))],integer(L"Shuffle",0)!=0};
    }
    gifwall::file=Read(L"General",L"GifFile");
    gifwall::enabled=!gifwall::file.empty() && GetPrivateProfileIntW(L"General",L"GifEnabled",0,configPath.c_str())!=0;
    quota::enabled[0]=GetPrivateProfileIntW(L"General",L"CodexQuota",1,configPath.c_str())!=0;
    quota::enabled[1]=GetPrivateProfileIntW(L"General",L"AntigravityQuota",1,configPath.c_str())!=0;
    quota::fiveHour[0]=GetPrivateProfileIntW(L"General",L"CodexQuotaHours",168,configPath.c_str())==5;
    quota::fiveHour[1]=GetPrivateProfileIntW(L"General",L"AntigravityQuotaHours",168,configPath.c_str())==5;
    int seconds=GetPrivateProfileIntW(L"General",L"QuotaInterval",60,configPath.c_str());
    quota::interval=seconds==30 || seconds==300 ? seconds:60;
    metricsEnabled=GetPrivateProfileIntW(L"General",L"MetricsEnabled",1,configPath.c_str())!=0;
    systemToolsInitialized=GetPrivateProfileIntW(L"General",L"SystemToolsInitialized",0,configPath.c_str())!=0;
    advancedNetworkInitialized=GetPrivateProfileIntW(L"General",L"AdvancedNetworkInitialized",0,configPath.c_str())!=0;
    spaceRoot=Read(L"General",L"SpacePath"); spaceDirectory=spaceRoot;
    doubleClickLaunch=GetPrivateProfileIntW(L"General",L"DoubleClickLaunch",1,configPath.c_str())!=0;
    autoHide=GetPrivateProfileIntW(L"General",L"AutoHide",1,configPath.c_str())!=0;
    backgroundTransparency=std::clamp((int)GetPrivateProfileIntW(L"General",L"BackgroundTransparency",0,configPath.c_str()),0,80);
    auto theme=Read(L"General",L"Theme",L"dark"); themeMode=theme==L"dark"?1:theme==L"light"?2:0;
    panelWidth=std::clamp((int)GetPrivateProfileIntW(L"General",L"PanelWidth",650,configPath.c_str()),360,4096);
    panelHeight=std::clamp((int)GetPrivateProfileIntW(L"General",L"PanelHeight",470,configPath.c_str()),220,2160);
    iconSize=std::clamp((int)GetPrivateProfileIntW(L"General",L"IconSize",36,configPath.c_str()),24,80);
    groups.clear();
    int groupCount=(int)std::min(200u,GetPrivateProfileIntW(L"General",L"GroupCount",0,configPath.c_str()));
    for(int i=0;i<groupCount;++i) {
        auto group=Read(L"Groups",std::to_wstring(i).c_str());
        if(!group.empty() && std::find(groups.begin(),groups.end(),group)==groups.end()) groups.push_back(group);
    }
    items.clear(); int count=(int)std::min(200u, GetPrivateProfileIntW(L"General",L"Count",0,configPath.c_str()));
    for(int i=0;i<count;++i) {
        auto sec=L"Item"+std::to_wstring(i);
        Item it{Read(sec.c_str(),L"Name"),Read(sec.c_str(),L"Target"),Read(sec.c_str(),L"Arguments"),Read(sec.c_str(),L"Directory"),Read(sec.c_str(),L"Group",L"常用"),Read(sec.c_str(),L"Icon")};
        if (!it.name.empty() && !it.target.empty()) items.push_back(it);
    }
    if (GetFileAttributesW(configPath.c_str())==INVALID_FILE_ATTRIBUTES) {
        items={{L"文件资源管理器",L"explorer.exe",L"",L""},{L"记事本",L"notepad.exe",L"",L""},{L"Windows 设置",L"ms-settings:",L"",L""}};
    }
    EnsureGroups(); panelDirty=true;
}
bool Save() {
    EnsureGroups();
    auto temp=configPath+L".tmp";
    HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    WORD bom=0xFEFF; DWORD written;
    bool ok=WriteFile(file,&bom,sizeof(bom),&written,nullptr)!=FALSE;
    CloseHandle(file);
    auto put=[&](const wchar_t* sec,const wchar_t* key,const std::wstring& value) {
        auto quoted=L"\""+value+L"\"";
        if(!WritePrivateProfileStringW(sec,key,quoted.c_str(),temp.c_str())) ok=false;
    };
    put(L"General",L"AutoUpdate",updates::enabled?L"1":L"0");
    put(L"General",L"SeparateWallpapers",gifwall::separate?L"1":L"0");
    put(L"General",L"WallpaperCount",std::to_wstring(gifwall::profiles.size()));
    int screenIndex=0;
    for(auto& [device,choice]:gifwall::profiles) {
        auto section=L"Wallpaper"+std::to_wstring(screenIndex++);
        put(section.c_str(),L"Device",device);
        put(section.c_str(),L"Mode",std::to_wstring((int)choice.mode));
        put(section.c_str(),L"Path",choice.path);
        put(section.c_str(),L"Minutes",std::to_wstring(choice.minutes));
        put(section.c_str(),L"Shuffle",choice.shuffle?L"1":L"0");
    }
    put(L"General",L"GifFile",gifwall::file);
    put(L"General",L"GifEnabled",gifwall::enabled?L"1":L"0");
    put(L"General",L"Count",std::to_wstring(items.size()));
    put(L"General",L"PanelWidth",std::to_wstring(panelWidth));
    put(L"General",L"PanelHeight",std::to_wstring(panelHeight));
    put(L"General",L"IconSize",std::to_wstring(iconSize));
    put(L"General",L"AutoHide",autoHide?L"1":L"0");
    put(L"General",L"DoubleClickLaunch",doubleClickLaunch?L"1":L"0");
    put(L"General",L"BackgroundTransparency",std::to_wstring(backgroundTransparency));
    put(L"General",L"Theme",themeMode==1?L"dark":themeMode==2?L"light":L"system");
    put(L"General",L"SpacePath",spaceRoot);
    put(L"General",L"CodexQuota",quota::enabled[0]?L"1":L"0");
    put(L"General",L"AntigravityQuota",quota::enabled[1]?L"1":L"0");
    put(L"General",L"CodexQuotaHours",quota::fiveHour[0]?L"5":L"168");
    put(L"General",L"AntigravityQuotaHours",quota::fiveHour[1]?L"5":L"168");
    put(L"General",L"QuotaInterval",std::to_wstring(quota::interval));
    put(L"General",L"MetricsEnabled",metricsEnabled?L"1":L"0");
    put(L"General",L"SystemToolsInitialized",systemToolsInitialized?L"1":L"0");
    put(L"General",L"AdvancedNetworkInitialized",advancedNetworkInitialized?L"1":L"0");
    put(L"General",L"GroupCount",std::to_wstring(groups.size()));
    for(size_t i=0;i<groups.size();++i) put(L"Groups",std::to_wstring(i).c_str(),groups[i]);
    for(size_t i=0;i<items.size();++i) {
        auto sec=L"Item"+std::to_wstring(i); const auto& it=items[i];
        put(sec.c_str(),L"Name",it.name); put(sec.c_str(),L"Target",it.target);
        put(sec.c_str(),L"Arguments",it.args); put(sec.c_str(),L"Directory",it.dir);
        put(sec.c_str(),L"Group",it.group); put(sec.c_str(),L"Icon",it.icon);
    }
    WritePrivateProfileStringW(nullptr,nullptr,nullptr,temp.c_str());
    if(ok) ok=MoveFileExW(temp.c_str(),configPath.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
    if(!ok) DeleteFileW(temp.c_str()); return ok;
}
bool SeedSystemTools() {
    if(systemToolsInitialized) return true;
    const Item defaults[]={
        {L"显示桌面",L"tinylaunch:desktop",L"",L"",L"系统工具",L""},
        {L"关闭屏幕",L"tinylaunch:monitor-off",L"",L"",L"系统工具",L""},
        {L"锁定电脑",L"tinylaunch:lock",L"",L"",L"系统工具",L""},
        {L"任务管理器",L"taskmgr.exe",L"",L"",L"系统工具",L""},
        {L"系统设置",L"ms-settings:",L"",L"",L"系统工具",L""},
        {L"注销登录",L"tinylaunch:sign-out",L"",L"",L"系统工具",L""}
    };
    auto previousItems=items;
    auto previousGroups=groups;
    if(std::find(groups.begin(),groups.end(),L"系统工具")==groups.end()) groups.push_back(L"系统工具");
    for(const auto& candidate:defaults) {
        bool present=std::any_of(items.begin(),items.end(),[&](const Item& current) {
            return current.group==candidate.group && _wcsicmp(current.target.c_str(),candidate.target.c_str())==0;
        });
        if(!present) {
            if(items.size()>=200) { items=previousItems; groups=previousGroups; return false; }
            items.push_back(candidate);
        }
    }
    systemToolsInitialized=true;
    if(!Save()) { items=previousItems; groups=previousGroups; systemToolsInitialized=false; return false; }
    panelDirty=true;
    return true;
}
bool SeedAdvancedNetwork() {
    if(advancedNetworkInitialized) return true;
    auto previousItems=items;
    const Item candidate{L"网络设置",L"ms-settings:network-advancedsettings",L"",L"",L"系统工具",L""};
    if(std::find(groups.begin(),groups.end(),candidate.group)!=groups.end() &&
       std::none_of(items.begin(),items.end(),[&](const Item& item) {
           return item.group==candidate.group && _wcsicmp(item.target.c_str(),candidate.target.c_str())==0;
       })) {
        if(items.size()>=200) return false;
        items.push_back(candidate);
    }
    advancedNetworkInitialized=true;
    if(!Save()) { items=previousItems; advancedNetworkInitialized=false; return false; }
    panelDirty=true;
    return true;
}
std::wstring FullPath(const std::wstring& path) {
    wchar_t buffer[32768]; DWORD length=GetFullPathNameW(path.c_str(),ARRAYSIZE(buffer),buffer,nullptr);
    if(!length || length>=ARRAYSIZE(buffer)) return L"";
    std::wstring result=buffer;
    while(result.size()>3 && (result.back()==L'\\' || result.back()==L'/')) result.pop_back();
    return result;
}
std::wstring JoinPath(const std::wstring& directory,const std::wstring& name) {
    return directory+(directory.empty() || directory.back()==L'\\'?L"":L"\\")+name;
}
std::wstring ParentPath(const std::wstring& path) {
    auto slash=path.find_last_of(L"\\/"); if(slash==std::wstring::npos) return L"";
    return path.substr(0,slash==2?3:slash);
}
bool PathInside(const std::wstring& path,const std::wstring& root) {
    if(root.empty()) return false;
    if(!_wcsicmp(path.c_str(),root.c_str())) return true;
    auto prefix=JoinPath(root,L"");
    return path.size()>prefix.size() && !_wcsnicmp(path.c_str(),prefix.c_str(),prefix.size());
}
std::wstring RealDirectory(const std::wstring& path) {
    HANDLE directory=CreateFileW(path.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(directory==INVALID_HANDLE_VALUE) return L"";
    wchar_t buffer[32768]; DWORD length=GetFinalPathNameByHandleW(directory,buffer,ARRAYSIZE(buffer),FILE_NAME_NORMALIZED|VOLUME_NAME_DOS); CloseHandle(directory);
    if(!length || length>=ARRAYSIZE(buffer)) return L"";
    std::wstring result=buffer;
    if(result.rfind(L"\\\\?\\",0)==0) result.erase(0,4);
    return FullPath(result);
}
bool SafeSpaceDirectory(const std::wstring& directory) {
    if(!PathInside(FullPath(directory),spaceRoot)) return false;
    DWORD attributes=GetFileAttributesW(directory.c_str());
    if(attributes==INVALID_FILE_ATTRIBUTES || !(attributes&FILE_ATTRIBUTE_DIRECTORY)) return false;
    auto root=RealDirectory(spaceRoot),actual=RealDirectory(directory);
    return !root.empty() && !actual.empty() && PathInside(actual,root);
}
bool SetSpaceMapping(const std::wstring& value) {
    std::wstring path=value;
    if(!path.empty()) {
        path=FullPath(path);
        if(path.size()<3 || path[1]!=L':' || path[2]!=L'\\') return false;
        UINT type=GetDriveTypeW(path.substr(0,3).c_str());
        if(type!=DRIVE_FIXED && type!=DRIVE_REMOVABLE && type!=DRIVE_RAMDISK) return false;
        DWORD attributes=GetFileAttributesW(path.c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES || !(attributes&FILE_ATTRIBUTE_DIRECTORY)) return false;
    }
    auto previous=spaceRoot,previousDirectory=spaceDirectory;
    spaceRoot=path; spaceDirectory=path;
    if(!Save()) { spaceRoot=previous; spaceDirectory=previousDirectory; return false; }
    if(spaceActive) { ReloadSpace(); RebuildPanel(); }
    return true;
}
bool ReloadSpace() {
    for(HICON icon:spaceIcons) if(icon) DestroyIcon(icon);
    spaceIcons.clear(); spaceFiles.clear(); spaceError.clear();
    if(spaceRoot.empty()) { spaceError=L"请在设置中映射临时空间文件夹"; return false; }
    if(spaceDirectory.empty() || !PathInside(spaceDirectory,spaceRoot)) spaceDirectory=spaceRoot;
    if(!SafeSpaceDirectory(spaceDirectory)) { spaceError=L"目录不可用，请检查映射路径或权限"; return false; }
    if(_wcsicmp(spaceDirectory.c_str(),spaceRoot.c_str()))
        spaceFiles.push_back({{L"返回上级",ParentPath(spaceDirectory),L"",L"",L"",L""},FILE_ATTRIBUTE_DIRECTORY,true});
    WIN32_FIND_DATAW data{}; HANDLE search=FindFirstFileW(JoinPath(spaceDirectory,L"*").c_str(),&data);
    if(search!=INVALID_HANDLE_VALUE) {
        do {
            if(!wcscmp(data.cFileName,L".") || !wcscmp(data.cFileName,L"..")) continue;
            spaceFiles.push_back({{data.cFileName,JoinPath(spaceDirectory,data.cFileName),L"",spaceDirectory,L"",L""},data.dwFileAttributes,false});
        } while(FindNextFileW(search,&data));
        FindClose(search);
    } else if(GetLastError()!=ERROR_FILE_NOT_FOUND) { spaceFiles.clear(); spaceError=L"无法读取此目录"; return false; }
    auto begin=spaceFiles.begin(); if(begin!=spaceFiles.end() && begin->parent) ++begin;
    std::sort(begin,spaceFiles.end(),[](const SpaceFile& a,const SpaceFile& b) {
        bool ad=(a.attributes&FILE_ATTRIBUTE_DIRECTORY)!=0,bd=(b.attributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        if(ad!=bd) return ad>bd;
        return _wcsicmp(a.item.name.c_str(),b.item.name.c_str())<0;
    });
    spaceIcons.assign(spaceFiles.size(),nullptr); return true;
}
bool ValidFileName(const std::wstring& name) {
    if(name.empty() || name.size()>255 || name==L"." || name==L".." || name.back()==L'.' || name.back()==L' ') return false;
    if(name.find_first_of(L"\\/:*?\"<>|\r\n")!=std::wstring::npos) return false;
    for(wchar_t ch:name) if(ch<32) return false;
    auto stem=name.substr(0,name.find(L'.')); while(!stem.empty() && stem.back()==L' ') stem.pop_back();
    for(const wchar_t* reserved:{L"CON",L"PRN",L"AUX",L"NUL",L"CLOCK$",L"CONIN$",L"CONOUT$"}) if(!_wcsicmp(stem.c_str(),reserved)) return false;
    if(stem.size()==4 && (!_wcsnicmp(stem.c_str(),L"COM",3) || !_wcsnicmp(stem.c_str(),L"LPT",3)) && stem[3]>=L'1' && stem[3]<=L'9') return false;
    return true;
}
bool SpaceEntryAllowed(int index) {
    return index>=0 && index<(int)spaceFiles.size() && !spaceFiles[index].parent && SafeSpaceDirectory(spaceDirectory) &&
        !_wcsicmp(ParentPath(spaceFiles[index].item.target).c_str(),spaceDirectory.c_str());
}
bool ModifySpaceName(int operation,int index,const std::wstring& name) {
    if(!ValidFileName(name) || !SafeSpaceDirectory(spaceDirectory)) { SetLastError(ERROR_INVALID_NAME); return false; }
    auto target=JoinPath(spaceDirectory,name);
    if(operation==3) {
        if(!SpaceEntryAllowed(index)) { SetLastError(ERROR_ACCESS_DENIED); return false; }
        if(spaceFiles[index].item.target==target) return true;
        return MoveFileExW(spaceFiles[index].item.target.c_str(),target.c_str(),0)!=FALSE;
    }
    if(operation==2) return CreateDirectoryW(target.c_str(),nullptr)!=FALSE;
    HANDLE file=CreateFileW(target.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return false;
    CloseHandle(file); return true;
}
HRESULT RecycleSpaceEntry(int index,HWND owner) {
    if(!SpaceEntryAllowed(index)) return E_ACCESSDENIED;
    IShellItem* item=nullptr; IFileOperation* operation=nullptr;
    HRESULT result=SHCreateItemFromParsingName(spaceFiles[index].item.target.c_str(),nullptr,IID_PPV_ARGS(&item));
    if(SUCCEEDED(result)) result=CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&operation));
    if(SUCCEEDED(result)) result=operation->SetOwnerWindow(owner);
    if(SUCCEEDED(result)) result=operation->SetOperationFlags(FOF_ALLOWUNDO|FOFX_RECYCLEONDELETE|FOF_NOCONFIRMATION|FOF_WANTNUKEWARNING);
    if(SUCCEEDED(result)) result=operation->DeleteItem(item,nullptr);
    if(SUCCEEDED(result)) result=operation->PerformOperations();
    BOOL aborted=FALSE; if(operation) operation->GetAnyOperationsAborted(&aborted);
    if(operation) operation->Release(); if(item) item->Release();
    return aborted?HRESULT_FROM_WIN32(ERROR_CANCELLED):result;
}
HRESULT CopyIntoSpace(const std::vector<std::wstring>& paths,HWND owner) {
    if(!SafeSpaceDirectory(spaceDirectory)) return E_ACCESSDENIED;
    IShellItem* destination=nullptr; IFileOperation* operation=nullptr;
    HRESULT result=SHCreateItemFromParsingName(spaceDirectory.c_str(),nullptr,IID_PPV_ARGS(&destination));
    if(SUCCEEDED(result)) result=CoCreateInstance(CLSID_FileOperation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&operation));
    if(SUCCEEDED(result)) result=operation->SetOwnerWindow(owner);
    if(SUCCEEDED(result)) result=operation->SetOperationFlags(FOF_ALLOWUNDO|FOF_NOCONFIRMMKDIR);
    for(const auto& path:paths) {
        if(FAILED(result)) break;
        auto full=FullPath(path);
        if(!_wcsicmp(ParentPath(full).c_str(),spaceDirectory.c_str())) continue;
        DWORD attributes=GetFileAttributesW(full.c_str());
        if(attributes!=INVALID_FILE_ATTRIBUTES && (attributes&FILE_ATTRIBUTE_DIRECTORY) && PathInside(RealDirectory(spaceDirectory),RealDirectory(full))) { result=E_INVALIDARG; break; }
        IShellItem* source=nullptr; result=SHCreateItemFromParsingName(full.c_str(),nullptr,IID_PPV_ARGS(&source));
        if(SUCCEEDED(result)) result=operation->CopyItem(source,destination,nullptr,nullptr);
        if(source) source->Release();
    }
    if(SUCCEEDED(result)) result=operation->PerformOperations();
    BOOL aborted=FALSE; if(operation) operation->GetAnyOperationsAborted(&aborted);
    if(operation) operation->Release(); if(destination) destination->Release();
    return aborted?HRESULT_FROM_WIN32(ERROR_CANCELLED):result;
}
bool UpdateGroup(int index,std::wstring name) {
    auto begin=name.find_first_not_of(L" \t\r\n"), end=name.find_last_not_of(L" \t\r\n");
    if(begin==std::wstring::npos) return false;
    name=name.substr(begin,end-begin+1);
    if(name.size()>64 || groups.size()>=200 && index<0) return false;
    auto found=std::find(groups.begin(),groups.end(),name);
    if(found!=groups.end() && (index<0 || found-groups.begin()!=index)) return false;
    auto beforeGroups=groups; auto beforeItems=items; int beforeActive=activeGroup;
    if(index<0) { groups.push_back(name); activeGroup=(int)groups.size()-1; }
    else {
        if(index>=(int)groups.size()) return false;
        auto old=groups[index]; groups[index]=name;
        for(auto& item:items) if(item.group==old) item.group=name;
    }
    if(!Save()) { groups=beforeGroups; items=beforeItems; activeGroup=beforeActive; return false; }
    scrollRow=0; return true;
}
bool DeleteGroup(int index) {
    if(index<0 || index>=(int)groups.size()) return false;
    auto beforeGroups=groups; auto beforeItems=items; int beforeActive=activeGroup;
    auto old=groups[index]; groups.erase(groups.begin()+index);
    std::wstring destination=old==L"未分类"?L"常用":L"未分类";
    for(auto& item:items) if(item.group==old) item.group=destination;
    EnsureGroups(); activeGroup=std::min(index,(int)groups.size()-1);
    if(!Save()) { groups=beforeGroups; items=beforeItems; activeGroup=beforeActive; return false; }
    scrollRow=0; return true;
}
std::wstring Expand(const std::wstring& s) {
    DWORD n=ExpandEnvironmentStringsW(s.c_str(),nullptr,0);
    std::wstring result(n,L'\0'); ExpandEnvironmentStringsW(s.c_str(),result.data(),n);
    if(!result.empty()) result.pop_back(); return result;
}
// Read shell metadata only. Do not launch the link or invoke interactive resolution.
bool ResolveLaunchLink(Item& entry) {
    using Microsoft::WRL::ComPtr;
    std::vector<wchar_t> buf(32768);
    for(int depth=0;depth<8;++depth) {
        ComPtr<IShellLinkW> link;
        ComPtr<IPersistFile> file;
        if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))) ||
           FAILED(link.As(&file)) || FAILED(file->Load(entry.target.c_str(),STGM_READ))) return false;
        if(link->GetPath(buf.data(),(int)buf.size(),nullptr,SLGP_RAWPATH)!=S_OK || !buf[0]) return false;
        std::filesystem::path dest(Expand(buf.data()));
        if(dest.is_relative()) dest=std::filesystem::path(entry.target).parent_path()/dest;
        entry.target=dest.lexically_normal().wstring();
        auto attrs=GetFileAttributesW(entry.target.c_str());
        if(attrs==INVALID_FILE_ATTRIBUTES) return false;
        if(SUCCEEDED(link->GetArguments(buf.data(),(int)buf.size())) && buf[0])
            entry.args=std::wstring(buf.data())+(entry.args.empty()?L"":L" "+entry.args);
        if(entry.dir.empty() && SUCCEEDED(link->GetWorkingDirectory(buf.data(),(int)buf.size())) && buf[0])
            entry.dir=Expand(buf.data());
        int index=0;
        if(entry.icon.empty() && SUCCEEDED(link->GetIconLocation(buf.data(),(int)buf.size(),&index)) && buf[0]) {
            auto icon=Expand(buf.data());
            if(_wcsicmp(std::filesystem::path(icon).extension().c_str(),L".lnk") && quota::File(icon))
                entry.icon=icon+L","+std::to_wstring(index);
        }
        if((attrs&FILE_ATTRIBUTE_DIRECTORY) || _wcsicmp(dest.extension().c_str(),L".lnk")) {
            if(entry.dir.empty()) entry.dir=dest.parent_path().wstring();
            return entry.args.find_first_of(L"\r\n")==std::wstring::npos &&
                   entry.dir.find_first_of(L"\r\n")==std::wstring::npos;
        }
    }
    return false;
}
struct DropResult { int added=0,duplicate=0,invalid=0; bool full=false,saved=true; };
DropResult AddDroppedPaths(const std::vector<std::wstring>& paths) {
    DropResult result; auto beforeItems=items; auto beforeGroups=groups;
    EnsureGroups(); const auto group=groups[activeGroup];
    for(auto path:paths) {
        wchar_t absolute[32768]; DWORD length=GetFullPathNameW(path.c_str(),ARRAYSIZE(absolute),absolute,nullptr);
        if(!length || length>=ARRAYSIZE(absolute)) { ++result.invalid; continue; }
        path=absolute; while(path.size()>3 && (path.back()==L'\\' || path.back()==L'/')) path.pop_back();
        DWORD attributes=GetFileAttributesW(path.c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES) { ++result.invalid; continue; }
        auto slash=path.find_last_of(L"\\/");
        auto name=slash==std::wstring::npos?path:path.substr(slash+1);
        if(name.empty()) name=path;
        if(!(attributes&FILE_ATTRIBUTE_DIRECTORY)) {
            auto dot=name.find_last_of(L'.');
            if(dot!=std::wstring::npos) {
                auto extension=name.substr(dot);
                if(!_wcsicmp(extension.c_str(),L".exe") || !_wcsicmp(extension.c_str(),L".lnk") || !_wcsicmp(extension.c_str(),L".url")) name.resize(dot);
            }
        }
        auto directory=slash==std::wstring::npos?L"":path.substr(0,slash+1);
        Item entry{name,path,L"",directory,group,L""};
        if(!(attributes&FILE_ATTRIBUTE_DIRECTORY) && !_wcsicmp(std::filesystem::path(path).extension().c_str(),L".lnk")) {
            entry.dir.clear();
            if(!ResolveLaunchLink(entry)) { ++result.invalid; continue; }
        }
        if(std::any_of(items.begin(),items.end(),[&](const Item& item) {
            return item.group==group && !_wcsicmp(Expand(item.target).c_str(),entry.target.c_str()) && item.args==entry.args;
        })) { ++result.duplicate; continue; }
        if(items.size()>=200) { result.full=true; continue; }
        items.push_back(std::move(entry)); ++result.added;
    }
    if(result.added && !Save()) { items=beforeItems; groups=beforeGroups; result.added=0; result.saved=false; }
    if(result.added) { panelDirty=true; scrollRow=0; }
    return result;
}
std::vector<std::wstring> PathsFromDrop(HDROP drop) {
    UINT count=DragQueryFileW(drop,0xFFFFFFFF,nullptr,0);
    std::vector<std::wstring> paths;
    for(UINT i=0;i<std::min(count,1000u);++i) {
        UINT length=DragQueryFileW(drop,i,nullptr,0);
        std::wstring path(length+1,L'\0');
        DragQueryFileW(drop,i,path.data(),length+1); path.resize(length); paths.push_back(path);
    }
    return paths;
}
void AcceptPaths(const std::vector<std::wstring>& paths,bool truncated=false) {
    StopAnimation();
    if(spaceActive) {
        panelInteraction=true;
        HRESULT result=CopyIntoSpace(paths,panel);
        if(FAILED(result) && result!=HRESULT_FROM_WIN32(ERROR_CANCELLED)) MessageBoxW(panel,L"未能完成复制。请先映射可写的本地文件夹，并检查源文件及目录权限。",L"临时空间",MB_ICONINFORMATION);
        ReloadSpace(); RebuildPanel(); panelInteraction=false; return;
    }
    auto result=AddDroppedPaths(paths); RebuildPanel();
    if(!result.saved || result.invalid || result.full || truncated) {
        panelInteraction=true;
        MessageBoxW(panel,!result.saved?L"保存失败，未添加项目。":result.full || truncated?L"最多支持 200 个启动项目，超出的项目未添加。":L"部分文件不存在，或快捷方式无法解析为本地目标。已跳过这些项目。",L"轻启",MB_ICONINFORMATION);
        panelInteraction=false;
    }
}
void AcceptDrop(HDROP drop) {
    UINT count=DragQueryFileW(drop,0xFFFFFFFF,nullptr,0);
    auto paths=PathsFromDrop(drop);
    DragFinish(drop);
    AcceptPaths(paths,count>1000);
}
HGLOBAL PathDropHandle(const std::wstring& path) {
    const size_t bytes=sizeof(DROPFILES)+(path.size()+2)*sizeof(wchar_t);
    HGLOBAL handle=GlobalAlloc(GMEM_MOVEABLE|GMEM_ZEROINIT,bytes);
    if(!handle) return nullptr;
    auto drop=(DROPFILES*)GlobalLock(handle);
    if(!drop) { GlobalFree(handle); return nullptr; }
    drop->pFiles=sizeof(DROPFILES); drop->fWide=TRUE;
    memcpy((BYTE*)drop+sizeof(DROPFILES),path.c_str(),(path.size()+1)*sizeof(wchar_t));
    GlobalUnlock(handle);
    return handle;
}
void CopyFocusedPath() {
    std::wstring path;
    if(spaceActive && focusedId>=4000 && focusedId-4000<(int)spaceFiles.size()) path=spaceFiles[focusedId-4000].item.target;
    else if(!spaceActive && focusedId>=3000 && focusedId-3000<(int)items.size()) path=Expand(items[focusedId-3000].target);
    if(path.empty()) return;
    wchar_t absolute[32768]; DWORD length=GetFullPathNameW(path.c_str(),ARRAYSIZE(absolute),absolute,nullptr);
    if(!length || length>=ARRAYSIZE(absolute) || GetFileAttributesW(absolute)==INVALID_FILE_ATTRIBUTES) return;
    HGLOBAL handle=PathDropHandle(absolute);
    if(!handle) return;
    if(OpenClipboard(panel)) {
        if(EmptyClipboard() && SetClipboardData(CF_HDROP,handle)) handle=nullptr;
        CloseClipboard();
    }
    if(handle) GlobalFree(handle);
}
void PasteClipboardPaths() {
    if(!OpenClipboard(panel)) return;
    HDROP drop=(HDROP)GetClipboardData(CF_HDROP);
    UINT count=drop?DragQueryFileW(drop,0xFFFFFFFF,nullptr,0):0;
    auto paths=drop?PathsFromDrop(drop):std::vector<std::wstring>{};
    CloseClipboard();
    if(!paths.empty()) AcceptPaths(paths,count>1000);
}
void RunItem(const Item& it) {
    switch(SystemActionFor(it.target)) {
    case SystemAction::Desktop: {
        IShellDispatch* shell=nullptr;
        HRESULT result=CoCreateInstance(CLSID_Shell,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&shell));
        if(SUCCEEDED(result)) { result=shell->MinimizeAll(); shell->Release(); }
        if(FAILED(result)) MessageBoxW(host,L"无法显示桌面。",L"轻启",MB_ICONERROR);
        return;
    }
    case SystemAction::MonitorOff:
        if(!SetTimer(host,MonitorOffTimer,350,nullptr)) MessageBoxW(host,L"无法关闭屏幕。",L"轻启",MB_ICONERROR);
        return;
    case SystemAction::Lock:
        if(!LockWorkStation()) MessageBoxW(host,L"无法锁定电脑。",L"轻启",MB_ICONERROR);
        return;
    case SystemAction::SignOut:
        if(MessageBoxW(nullptr,L"确定要注销当前 Windows 账户吗？请先保存正在编辑的文件。",L"注销登录",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)==IDYES &&
            !ExitWindowsEx(EWX_LOGOFF,0)) MessageBoxW(host,L"注销未成功。请检查系统权限。",L"轻启",MB_ICONERROR);
        return;
    case SystemAction::None: break;
    }
    auto target=Expand(it.target), dir=Expand(it.dir), args=Expand(it.args);
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask=SEE_MASK_FLAG_NO_UI; info.hwnd=host; info.lpVerb=L"open"; info.lpFile=target.c_str();
    info.lpParameters=args.empty()?nullptr:args.c_str(); info.lpDirectory=dir.empty()?nullptr:dir.c_str(); info.nShow=SW_SHOWNORMAL;
    if(!ShellExecuteExW(&info)) MessageBoxW(host,(L"无法打开："+target+L"\n请检查目标路径、启动参数和工作目录。\n错误代码："+std::to_wstring(GetLastError())).c_str(),L"轻启",MB_ICONERROR);
}
void Run(size_t index) { if(index<items.size()) RunItem(items[index]); }
HWND Control(const wchar_t* cls,const wchar_t* text,DWORD style,int x,int y,int w,int h,int id) {
    if(wcscmp(cls,L"BUTTON")==0 && (style&BS_TYPEMASK)!=BS_AUTOCHECKBOX) style=(style&~BS_TYPEMASK)|BS_OWNERDRAW;
    HWND c=CreateWindowExW(0,cls,text,WS_CHILD|WS_VISIBLE|style,Scale(x),Scale(y),Scale(w),Scale(h),settings,(HMENU)(INT_PTR)id,app,nullptr);
    SendMessageW(c,WM_SETFONT,(WPARAM)font,TRUE); return c;
}
bool ResolveDarkTheme(int mode) {
    if(mode) return mode==1;
    DWORD light=1,bytes=sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&bytes);
    return light==0;
}
void ApplyWindowTheme(HWND window) {
    BOOL dark=darkTheme;
    if(window) DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
}
void RefreshTheme() {
    darkTheme=ResolveDarkTheme(themeMode);
    colors=darkTheme?Palette{RGB(32,32,32),RGB(29,29,29),RGB(44,44,44),RGB(61,61,61),RGB(46,46,46),RGB(43,43,43),RGB(238,238,238),RGB(175,175,175),RGB(96,165,250)}:
        Palette{RGB(248,248,248),RGB(239,239,239),RGB(255,255,255),RGB(220,230,240),RGB(222,233,246),RGB(231,235,240),RGB(30,33,38),RGB(95,100,110),RGB(0,103,192)};
    if(darkBrush) DeleteObject(darkBrush); if(inputBrush) DeleteObject(inputBrush);
    darkBrush=CreateSolidBrush(colors.background); inputBrush=CreateSolidBrush(colors.input);
    for(HWND window:{panel,settings}) if(window) {
        ApplyWindowTheme(window);
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_ALLCHILDREN);
    }
}
bool SavePreferences(HWND owner) {
    if(Save()) return true;
    MessageBoxW(owner,L"设置保存失败，请检查配置文件权限和磁盘空间。",L"轻启",MB_ICONERROR); return false;
}
void UpdateOpacityLabel() {
    auto text=L"背景透明度  "+std::to_wstring(backgroundTransparency)+L"%";
    SetWindowTextW(opacityLabel,text.c_str());
}
bool CommitSettings(HWND owner) {
    auto path=Text(spacePathEdit);
    if(path!=spaceRoot && !SetSpaceMapping(path)) {
        MessageBoxW(owner,L"请填写已存在的本地文件夹路径，或用“浏览”选择。也请检查配置文件是否可写。",L"临时空间",MB_ICONINFORMATION); return false;
    }
    return SavePreferences(owner);
}
void BrowseSpaceFolder(HWND owner) {
    auto path=slideshow::PickFolder(owner,L"选择临时空间映射的本地文件夹");
    if(path.empty()) return;
    if(SetSpaceMapping(path)) SetWindowTextW(spacePathEdit,spaceRoot.c_str());
    else MessageBoxW(owner,L"无法保存此映射，请选择可访问的本地文件夹。",L"临时空间",MB_ICONINFORMATION);
}
#include "screen_wall_dialog.h"
INT_PTR CALLBACK QuotaProc(HWND h,UINT msg,WPARAM wp,LPARAM) {
    constexpr int periods[]={30,60,300};
    if(msg==WM_INITDIALOG) {
        for(int i=0;i<3;++i) {
            auto label=std::to_wstring(periods[i])+L" 秒";
            SendDlgItemMessageW(h,403,CB_ADDSTRING,0,(LPARAM)label.c_str());
            if(periods[i]==quota::interval) SendDlgItemMessageW(h,403,CB_SETCURSEL,i,0);
        }
        SetTimer(h,1,1000,nullptr);
    }
    if(msg==WM_INITDIALOG || msg==WM_TIMER) {
        for(int i=0;i<2;++i) {
            auto r=quota::Get(i);
            ShowWindow(GetDlgItem(h,406+i),quota::enabled[i] && r.loginRequired?SW_SHOWNA:SW_HIDE);
            std::wstring text=!quota::enabled[i]?L"已关闭":r.detail.empty()?L"查询中…":r.detail;
            if(i==1 && quota::enabled[i] && r.percent<0 && r.detail.find(L'%')!=std::wstring::npos)
                text=L"未提供 Gemini 额度\r\n"+text;
            else if(r.percent>=0 && r.byPeriod[quota::fiveHour[i]]<0)
                text=std::wstring(quota::fiveHour[i]?L"未提供 5 小时额度\r\n":L"未提供周额度\r\n")+text;
            if(r.stale && r.percent>=0) text=L"* "+text;
            if(Text(GetDlgItem(h,404+i))!=text) SetDlgItemTextW(h,404+i,text.c_str());
        }
        return TRUE;
    }
    if(msg==WM_COMMAND && (LOWORD(wp)==406 || LOWORD(wp)==407)) {
        int i=LOWORD(wp)-406;
        if(!quota::Get(i).loginRequired) return TRUE;
        auto exe=quota::Executable(i);
        if(exe.empty() || (INT_PTR)ShellExecuteW(h,L"open",exe.c_str(),L"login",nullptr,SW_SHOWNORMAL)<=32)
            MessageBoxW(h,L"无法打开官方登录程序，请检查客户端安装。",L"轻启",MB_ICONERROR);
        return TRUE;
    }
    if(msg==WM_COMMAND && LOWORD(wp)==IDOK) {
        int old=quota::interval;
        quota::Stop();
        quota::interval=periods[std::clamp((int)SendDlgItemMessageW(h,403,CB_GETCURSEL,0,0),0,2)];
        bool saved=SavePreferences(h);
        if(!saved) quota::interval=old;
        ConfigureMetrics(); quota::Start();
        if(saved) EndDialog(h,IDOK);
        return TRUE;
    }
    if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)) { EndDialog(h,IDCANCEL); return TRUE; }
    return FALSE;
}
LRESULT CALLBACK SettingsProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    switch(msg) {
    case WM_CREATE: {
        settings=h;
        startupCheck=Control(L"BUTTON",L"开机自启",WS_TABSTOP|BS_AUTOCHECKBOX,24,22,180,30,107);
        Control(L"BUTTON",L"桌面壁纸设置…",WS_TABSTOP,216,22,140,30,136);
        autoHideCheck=Control(L"BUTTON",L"点击其它区域自动隐藏",WS_TABSTOP|BS_AUTOCHECKBOX,24,67,190,30,109);
        auto updateCheck=Control(L"BUTTON",L"自动更新",WS_TABSTOP|BS_AUTOCHECKBOX,216,67,140,30,137);
        SetWindowTheme(updateCheck,L"",L"");
        CheckDlgButton(h,137,updates::enabled?BST_CHECKED:BST_UNCHECKED);
        Control(L"BUTTON",L"检查更新",WS_TABSTOP,148,535,98,34,138);
        for(HWND check:{startupCheck,autoHideCheck}) SetWindowTheme(check,L"",L"");
        SendMessageW(startupCheck,BM_SETCHECK,StartupEnabled()?BST_CHECKED:BST_UNCHECKED,0);
        SendMessageW(autoHideCheck,BM_SETCHECK,autoHide?BST_CHECKED:BST_UNCHECKED,0);
        opacityLabel=Control(L"STATIC",L"",0,24,122,330,25,0); UpdateOpacityLabel();
        opacitySlider=Control(TRACKBAR_CLASSW,L"",WS_TABSTOP|TBS_NOTICKS,20,153,340,32,120);
        SendMessageW(opacitySlider,TBM_SETRANGE,TRUE,MAKELPARAM(0,80));
        SendMessageW(opacitySlider,TBM_SETPAGESIZE,0,10);
        SendMessageW(opacitySlider,TBM_SETPOS,TRUE,backgroundTransparency);
        Control(L"STATIC",L"主题",0,24,209,70,28,0);
        themeCombo=Control(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS,128,204,228,150,121);
        for(const wchar_t* name:{L"跟随系统",L"dark",L"light"}) SendMessageW(themeCombo,CB_ADDSTRING,0,(LPARAM)name);
        SendMessageW(themeCombo,CB_SETITEMHEIGHT,(WPARAM)-1,Scale(28));
        SendMessageW(themeCombo,CB_SETITEMHEIGHT,0,Scale(28));
        SendMessageW(themeCombo,CB_SETCURSEL,themeMode,0);
        Control(L"STATIC",L"图标启动",0,24,261,100,28,0);
        launchCombo=Control(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS,128,256,228,120,123);
        for(const wchar_t* name:{L"双击",L"单击"}) SendMessageW(launchCombo,CB_ADDSTRING,0,(LPARAM)name);
        SendMessageW(launchCombo,CB_SETITEMHEIGHT,(WPARAM)-1,Scale(28));
        SendMessageW(launchCombo,CB_SETITEMHEIGHT,0,Scale(28));
        SendMessageW(launchCombo,CB_SETCURSEL,doubleClickLaunch?0:1,0);
        Control(L"STATIC",L"临时空间映射",0,24,313,330,28,0);
        spacePathEdit=Control(L"EDIT",spaceRoot.c_str(),WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,24,345,262,30,124);
        SendMessageW(spacePathEdit,EM_SETLIMITTEXT,32700,0);
        Control(L"BUTTON",L"浏览…",WS_TABSTOP,296,345,60,30,125);
        metricsCheck=Control(L"BUTTON",L"任务栏系统指标",WS_TABSTOP|BS_AUTOCHECKBOX,24,394,185,30,126);
        Control(L"BUTTON",L"AI 额度明细…",WS_TABSTOP,216,394,140,30,131);
        SetWindowTheme(metricsCheck,L"",L""); SendMessageW(metricsCheck,BM_SETCHECK,metricsEnabled?BST_CHECKED:BST_UNCHECKED,0);
        for(int i=0;i<2;++i) {
            int y=439+45*i;
            HWND check=Control(L"BUTTON",i?L"Antigravity 额度":L"Codex 额度",WS_TABSTOP|BS_AUTOCHECKBOX,24,y,185,30,132+i);
            SetWindowTheme(check,L"",L"");
            SendMessageW(check,BM_SETCHECK,quota::enabled[i]?BST_CHECKED:BST_UNCHECKED,0);
            HWND combo=Control(L"COMBOBOX",L"",WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS,216,y,140,120,134+i);
            for(auto name:{L"周额度",L"5 小时额度"}) SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)name);
            SendMessageW(combo,CB_SETITEMHEIGHT,(WPARAM)-1,Scale(28));
            SendMessageW(combo,CB_SETITEMHEIGHT,0,Scale(28));
            SendMessageW(combo,CB_SETCURSEL,quota::fiveHour[i],0);
            EnableWindow(combo,quota::enabled[i]);
        }
        Control(L"BUTTON",L"退出程序",WS_TABSTOP,24,535,116,34,122);
        Control(L"BUTTON",L"完成",WS_TABSTOP|BS_DEFPUSHBUTTON,254,535,102,34,108);
        ApplyWindowTheme(h); return 0;
    }
    case WM_COMMAND: {
        int id=LOWORD(wp),code=HIWORD(wp);
        if(id==137 && code==BN_CLICKED) {
            bool old=updates::enabled;
            updates::enabled=IsDlgButtonChecked(h,137)==BST_CHECKED;
            if(!SavePreferences(h)) {
                updates::enabled=old;
                CheckDlgButton(h,137,old?BST_CHECKED:BST_UNCHECKED);
            } else if(updates::enabled) updates::Begin(host,false);
        } else if(id==138 && code==BN_CLICKED) {
            updates::Begin(host,true);
            if(updates::job) SetDlgItemTextW(h,138,L"检查中…");
        } else if(id==107 && code==BN_CLICKED) {
            bool enabled=SendMessageW(startupCheck,BM_GETCHECK,0,0)==BST_CHECKED;
            if(!SetStartup(enabled)) {
                SendMessageW(startupCheck,BM_SETCHECK,StartupEnabled()?BST_CHECKED:BST_UNCHECKED,0);
                MessageBoxW(h,L"开机自启设置失败。",L"轻启",MB_ICONERROR);
            }
        } else if(id==109 && code==BN_CLICKED) {
            bool previous=autoHide; autoHide=SendMessageW(autoHideCheck,BM_GETCHECK,0,0)==BST_CHECKED;
            if(!SavePreferences(h)) { autoHide=previous; SendMessageW(autoHideCheck,BM_SETCHECK,autoHide?BST_CHECKED:BST_UNCHECKED,0); }
        } else if(id==121 && code==CBN_SELCHANGE) {
            int previous=themeMode; themeMode=(int)SendMessageW(themeCombo,CB_GETCURSEL,0,0);
            if(!SavePreferences(h)) { themeMode=previous; SendMessageW(themeCombo,CB_SETCURSEL,themeMode,0); }
            RefreshTheme();
        } else if(id==123 && code==CBN_SELCHANGE) {
            bool previous=doubleClickLaunch; doubleClickLaunch=SendMessageW(launchCombo,CB_GETCURSEL,0,0)==0;
            if(!SavePreferences(h)) { doubleClickLaunch=previous; SendMessageW(launchCombo,CB_SETCURSEL,doubleClickLaunch?0:1,0); }
            iconClickTracker.armed=false; iconClickId=0;
        } else if((id==132 || id==133) && code==BN_CLICKED) {
            int i=id-132;
            bool previous=quota::enabled[i];
            quota::enabled[i]=IsDlgButtonChecked(h,id)==BST_CHECKED;
            if(!SavePreferences(h)) {
                quota::enabled[i]=previous;
                CheckDlgButton(h,id,previous?BST_CHECKED:BST_UNCHECKED);
            } else {
                EnableWindow(GetDlgItem(h,134+i),quota::enabled[i]);
                quota::Start(); ConfigureMetrics();
            }
        } else if((id==134 || id==135) && code==CBN_SELCHANGE) {
            int i=id-134;
            bool previous=quota::fiveHour[i];
            quota::fiveHour[i]=SendDlgItemMessageW(h,id,CB_GETCURSEL,0,0)==1;
            if(!SavePreferences(h)) {
                quota::fiveHour[i]=previous;
                SendDlgItemMessageW(h,id,CB_SETCURSEL,previous,0);
            }
            RenderMetrics();
        } else if(id==131 && code==BN_CLICKED) DialogBoxW(app,MAKEINTRESOURCEW(400),h,QuotaProc);
        else if(id==126 && code==BN_CLICKED) {
            bool previous=metricsEnabled; metricsEnabled=SendMessageW(metricsCheck,BM_GETCHECK,0,0)==BST_CHECKED;
            if(!SavePreferences(h)) { metricsEnabled=previous; SendMessageW(metricsCheck,BM_SETCHECK,metricsEnabled?BST_CHECKED:BST_UNCHECKED,0); }
            ConfigureMetrics();
        } else if(id==125 && code==BN_CLICKED) BrowseSpaceFolder(h);
        else if(id==136 && code==BN_CLICKED) {
            gifwall::ScreenDialog dlg;
            if(DialogBoxParamW(app,MAKEINTRESOURCEW(500),h,gifwall::ScreenDialog::Proc,(LPARAM)&dlg)==IDOK) {
                if(!gifwall::Apply(host)) MessageBoxW(h,L"部分屏幕未能启动壁纸。",L"分屏壁纸",MB_ICONWARNING);
            }
        } else if(id==108) SendMessageW(h,WM_CLOSE,0,0);
        else if(id==122 && code==BN_CLICKED) {
            if(MessageBoxW(h,L"确认退出轻启？\n退出后将停止响应任务栏双击。",L"退出程序",MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)==IDOK && CommitSettings(h))
                PostMessageW(host,WM_CLOSE,0,0);
        }
        return 0;
    }
    case WM_HSCROLL:
        if((HWND)lp==opacitySlider) {
            backgroundTransparency=(int)SendMessageW(opacitySlider,TBM_GETPOS,0,0); UpdateOpacityLabel();
            if(panel && !animationActive) InvalidateRect(panel,nullptr,FALSE);
            if(LOWORD(wp)!=TB_THUMBTRACK) SavePreferences(h);
        } return 0;
    case WM_NOTIFY: {
        auto draw=(NMCUSTOMDRAW*)lp;
        if(draw->hdr.hwndFrom==opacitySlider && draw->hdr.code==NM_CUSTOMDRAW) {
            if(draw->dwDrawStage==CDDS_PREPAINT) {
                RECT r; GetClientRect(opacitySlider,&r); FillRect(draw->hdc,&r,darkBrush);
                return CDRF_NOTIFYITEMDRAW;
            }
            if(draw->dwDrawStage==CDDS_ITEMPREPAINT) {
                RECT r=draw->rc;
                if(draw->dwItemSpec==TBCD_CHANNEL) {
                    r.top=(r.top+r.bottom)/2-Scale(2); r.bottom=r.top+Scale(4);
                    Rounded(draw->hdc,r,colors.hover,4);
                } else if(draw->dwItemSpec==TBCD_THUMB) Rounded(draw->hdc,r,colors.accent,8);
                return CDRF_SKIPDEFAULT;
            }
        } break;
    }
    case WM_CLOSE:
        if(CommitSettings(h)) { DestroyWindow(h); if(panel && IsWindowVisible(panel)) ShowPanelInstant(); }
        return 0;
    case WM_ERASEBKGND: { RECT r; GetClientRect(h,&r); FillRect((HDC)wp,&r,darkBrush); return 1; }
    case WM_MEASUREITEM: ((MEASUREITEMSTRUCT*)lp)->itemHeight=Scale(28); return TRUE;
    case WM_DRAWITEM: {
        auto draw=(DRAWITEMSTRUCT*)lp;
        if(draw->CtlType==ODT_COMBOBOX) {
            HBRUSH brush=CreateSolidBrush(draw->itemState&ODS_SELECTED?colors.selected:colors.input);
            FillRect(draw->hDC,&draw->rcItem,brush); DeleteObject(brush);
            RECT r=draw->rcItem; r.left+=Scale(10);
            if(draw->itemID!=(UINT)-1) {
                wchar_t label[64]{};
                if(SendMessageW(draw->hwndItem,CB_GETLBTEXTLEN,draw->itemID,0)<64 &&
                   SendMessageW(draw->hwndItem,CB_GETLBTEXT,draw->itemID,(LPARAM)label)!=CB_ERR)
                    Label(draw->hDC,label,r,draw->itemState&ODS_DISABLED?GetSysColor(COLOR_GRAYTEXT):colors.text,DT_LEFT|DT_VCENTER|DT_SINGLELINE);
            }
        } else {
            FillRect(draw->hDC,&draw->rcItem,darkBrush); Rounded(draw->hDC,draw->rcItem,colors.selected,8);
            Label(draw->hDC,Text(draw->hwndItem),draw->rcItem,draw->itemState&ODS_DISABLED?GetSysColor(COLOR_GRAYTEXT):colors.text,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        }
        if(draw->itemState&ODS_FOCUS) { RECT focus=draw->rcItem; InflateRect(&focus,-3,-3); DrawFocusRect(draw->hDC,&focus); }
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetTextColor((HDC)wp,colors.text); SetBkColor((HDC)wp,colors.background); return (LRESULT)darkBrush;
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
        SetTextColor((HDC)wp,colors.text); SetBkColor((HDC)wp,colors.input); return (LRESULT)inputBrush;
    case WM_DESTROY: settings=nullptr; panelInteraction=false; if(panel) EnableWindow(panel,TRUE); return 0;
    } return DefWindowProcW(h,msg,wp,lp);
}
void OpenSettings() {
    panelInteraction=true; StopAnimation();
    if(panel && IsWindowVisible(panel)) { ShowPanelInstant(); EnableWindow(panel,FALSE); }
    if(!settings) CreateWindowExW(WS_EX_DLGMODALFRAME|WS_EX_TOPMOST,L"TinyLaunchSettings",L"轻启 · 设置",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,
        CW_USEDEFAULT,CW_USEDEFAULT,Scale(396),Scale(633),nullptr,nullptr,app,nullptr);
    if(!settings) { panelInteraction=false; if(panel) EnableWindow(panel,TRUE); return; }
    ShowWindow(settings,SW_SHOWNORMAL); ShowWindow(settings,SW_SHOW); SetForegroundWindow(settings);
}
HICON LoadItemIcon(const Item& it) {
    int stock=-1;
    switch(SystemActionFor(it.target)) {
    case SystemAction::Desktop: stock=SIID_DESKTOPPC; break;
    case SystemAction::MonitorOff: stock=SIID_MOBILEPC; break;
    case SystemAction::Lock: stock=SIID_LOCK; break;
    case SystemAction::SignOut: stock=SIID_USERS; break;
    case SystemAction::None: if(it.target==L"ms-settings:" && it.icon.empty()) stock=SIID_SETTINGS; break;
    }
    if(stock>=0 && it.icon.empty()) {
        SHSTOCKICONINFO info{sizeof(info)};
        if(SUCCEEDED(SHGetStockIconInfo((SHSTOCKICONID)stock,SHGSI_ICON|SHGSI_LARGEICON,&info))) return info.hIcon;
    }
    std::wstring path=Expand(it.icon.empty()?it.target:it.icon);
    HICON icon=nullptr;
    if(!it.icon.empty()) {
        int index=0; auto comma=path.find_last_of(L',');
        if(comma!=std::wstring::npos) { index=_wtoi(path.c_str()+comma+1); path.resize(comma); }
        UINT iconId=0;
        PrivateExtractIconsW(path.c_str(),index,Scale(iconSize),Scale(iconSize),&icon,&iconId,1,0);
    }
    if(!icon) {
        if(path.find(L"://")!=std::wstring::npos || path.find(L"ms-settings:")==0) path=L".html";
        if(path.find_first_of(L"\\/")==std::wstring::npos && path.find(L'.')!=0) {
            wchar_t found[32768]; if(SearchPathW(nullptr,path.c_str(),L".exe",ARRAYSIZE(found),found,nullptr)) path=found;
        }
        SHFILEINFOW info{};
        DWORD flags=SHGFI_ICON|SHGFI_LARGEICON;
        if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES) flags|=SHGFI_USEFILEATTRIBUTES;
        if(SHGetFileInfoW(path.c_str(),FILE_ATTRIBUTE_NORMAL,&info,sizeof(info),flags)) icon=info.hIcon;
    }
    return icon?icon:CopyIcon(LoadIconW(nullptr,IDI_APPLICATION));
}
wchar_t BuiltInGlyph(const Item& item) {
    if(!item.icon.empty()) return 0;
    if(item.target==L"tinylaunch:monitor-off") return L'\xE7F4';
    if(item.target==L"ms-settings:") return L'\xE713';
    if(item.target==L"ms-settings:network-advancedsettings") return L'\xE968';
    return 0;
}
void EnsureTileGlyphFont() {
    if(tileGlyphFont && tileGlyphFontSize==iconSize) return;
    if(tileGlyphFont) DeleteObject(tileGlyphFont);
    LOGFONTW lf{}; lf.lfHeight=-Scale(iconSize); lstrcpyW(lf.lfFaceName,L"Segoe MDL2 Assets");
    tileGlyphFont=CreateFontIndirectW(&lf); tileGlyphFontSize=iconSize;
}
void Rounded(HDC dc,RECT r,COLORREF color,int radius=8) {
    HBRUSH brush=CreateSolidBrush(color); HGDIOBJ oldBrush=SelectObject(dc,brush), oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
    RoundRect(dc,r.left,r.top,r.right,r.bottom,Scale(radius),Scale(radius));
    SelectObject(dc,oldPen); SelectObject(dc,oldBrush); DeleteObject(brush);
}
void Label(HDC dc,const std::wstring& text,RECT rect,COLORREF color,UINT flags=DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS) {
    SelectObject(dc,font); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
    DrawTextW(dc,text.c_str(),(int)text.size(),&rect,flags|DT_NOPREFIX);
}
int Logical(int value) { return MulDiv(value,96,GetDpiForSystem()); }
int ResizeCorner(POINT p,int width) {
    if(p.y<0 || p.y>=Scale(12)) return 0;
    if(p.x>=0 && p.x<Scale(12)) return HTTOPLEFT;
    if(p.x>=width-Scale(12) && p.x<width) return HTTOPRIGHT;
    return 0;
}
void SavePanelSize() {
    WritePrivateProfileStringW(L"General",L"PanelWidth",std::to_wstring(panelWidth).c_str(),configPath.c_str());
    WritePrivateProfileStringW(L"General",L"PanelHeight",std::to_wstring(panelHeight).c_str(),configPath.c_str());
}
void DropCanvas() {
    if(canvasDC) DeleteDC(canvasDC);
    if(canvasBitmap) DeleteObject(canvasBitmap);
    canvasDC=nullptr; canvasBitmap=nullptr; canvasBits=nullptr; canvasWidth=canvasHeight=0;
}
void EnsureCanvas(HDC dc,int width,int height) {
    if(canvasDC && width==canvasWidth && height==canvasHeight) return;
    DropCanvas(); canvasDC=CreateCompatibleDC(dc); canvasBitmap=CreateARGB(width,height,&canvasBits);
    SelectObject(canvasDC,canvasBitmap); canvasWidth=width; canvasHeight=height;
}
void RebuildPanel() {
    iconClickTracker.armed=false; iconClickId=0;
    if(!panel) return;
    RECT r; GetClientRect(panel,&r);
    int width=Logical(r.right),height=Logical(r.bottom);
    tileWidth=std::max(82,iconSize+62); tileHeight=iconSize+54;
    layoutColumns=std::max(1,(width-144-12)/tileWidth);
    layoutRows=std::max(1,(height-5-8)/tileHeight);
    layoutGroupRows=std::max(1,(height-5-54)/42);
    if(panelDirty) {
        for(HICON icon:icons) if(icon) DestroyIcon(icon);
        icons.assign(items.size(),nullptr); EnsureGroups(); panelDirty=false;
        for(HICON icon:spaceIcons) if(icon) DestroyIcon(icon);
        spaceIcons.assign(spaceFiles.size(),nullptr);
    }
    EnsureGroups(); visibleItems.clear(); entries.clear();
    if(spaceActive) { for(size_t i=0;i<spaceFiles.size();++i) visibleItems.push_back(i); }
    else for(size_t i=0;i<items.size();++i) if(items[i].group==groups[activeGroup]) visibleItems.push_back(i);
    scrollRow=std::clamp(scrollRow,0,std::max(0,((int)visibleItems.size()+layoutColumns-1)/layoutColumns-layoutRows));
    layoutGroupRows=std::max(1,layoutGroupRows-1);
    groupScroll=std::clamp(groupScroll,0,std::max(0,(int)groups.size()-layoutGroupRows));
    entries.push_back({1999,{Scale(12),Scale(5),Scale(116),Scale(41)},L"临时空间"});
    for(int slot=0;slot<layoutGroupRows && slot+groupScroll<(int)groups.size();++slot) {
        int i=slot+groupScroll;
        entries.push_back({2000+i,{Scale(12),Scale(47+slot*42),Scale(116),Scale(83+slot*42)},groups[i]});
    }
    for(int slot=0;slot<layoutColumns*layoutRows;++slot) {
        size_t at=(size_t)(scrollRow*layoutColumns+slot); if(at>=visibleItems.size()) break;
        size_t index=visibleItems[at]; auto& cache=spaceActive?spaceIcons:icons;
        const auto& item=spaceActive?spaceFiles[index].item:items[index];
        if(!BuiltInGlyph(item) && !cache[index]) cache[index]=LoadItemIcon(item);
        int x=144+(slot%layoutColumns)*tileWidth,y=5+(slot/layoutColumns)*tileHeight;
        entries.push_back({(spaceActive?4000:3000)+(int)index,{Scale(x),Scale(y),Scale(x+tileWidth-8),Scale(y+tileHeight-8)},item.name});
    }
    entries.push_back({1001,{Scale(12),r.bottom-Scale(48),Scale(48),r.bottom-Scale(12)},L"配置"});
    hoveredId=0; InvalidateRect(panel,nullptr,FALSE);
}
int HitEntry(POINT point) {
    for(const auto& entry:entries) if(PtInRect(&entry.rect,point)) return entry.id;
    return 0;
}
int IconDropTarget(POINT point) {
    if(spaceActive || visibleItems.empty()) return -1;
    RECT bounds; GetClientRect(panel,&bounds);
    if(point.x<Scale(144) || point.x>=bounds.right || point.y<Scale(5) || point.y>=bounds.bottom) return -1;
    int id=HitEntry(point);
    if(id>=3000 && id-3000<(int)items.size()) return id-3000;
    int column=std::clamp(((int)point.x-Scale(144))/Scale(tileWidth),0,layoutColumns-1);
    int row=std::max(0,((int)point.y-Scale(5))/Scale(tileHeight));
    size_t slot=(size_t)(scrollRow+row)*layoutColumns+column;
    return (int)visibleItems[std::min(slot,visibleItems.size()-1)];
}
int CategoryDropTarget(POINT point) {
    if(point.x<Scale(12) || point.x>=Scale(128) || point.y<Scale(47) ||
       point.y>=Scale(47+layoutGroupRows*42) || groups.empty()) return -1;
    int slot=std::clamp((int)(point.y-Scale(47))/Scale(42),0,layoutGroupRows-1);
    return std::min(groupScroll+slot,(int)groups.size()-1);
}
void SetHover(int id) {
    if(id==hoveredId) return;
    int old=hoveredId; hoveredId=id;
    for(const auto& entry:entries) if(entry.id==old || entry.id==id) InvalidateRect(panel,&entry.rect,FALSE);
}
void PaintScene(HDC dc,int width,int height) {
    RECT all{0,0,width,height}; FillRect(dc,&all,darkBrush);
    RECT side{0,Scale(5),Scale(128),height};
    HBRUSH brush=CreateSolidBrush(colors.sidebar); FillRect(dc,&side,brush); DeleteObject(brush);
    for(const auto& entry:entries) {
        RECT r=entry.rect;
        bool selected=entry.id==1999?spaceActive:!spaceActive && entry.id>=2000 && entry.id<3000 && entry.id-2000==activeGroup;
        bool hover=entry.id==hoveredId;
        if(selected || hover || entry.id==focusedId || iconDrag.active && entry.id==3000+iconDrag.source ||
           categoryDrag.active && entry.id==2000+categoryDrag.source)
            Rounded(dc,r,hover?colors.hover:selected?colors.selected:colors.focus);
        if((entry.id==focusedId && entry.id>=3000 && entry.id<4000 && !iconDrag.active) ||
           (iconDrag.active && entry.id==3000+iconDrag.target) || (categoryDrag.active && entry.id==2000+categoryDrag.target)) {
            HPEN pen=CreatePen(PS_SOLID,Scale(2),colors.accent);
            HGDIOBJ oldPen=SelectObject(dc,pen),oldBrush=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));
            RoundRect(dc,r.left,r.top,r.right,r.bottom,Scale(8),Scale(8));
            SelectObject(dc,oldBrush); SelectObject(dc,oldPen); DeleteObject(pen);
        }
        if(selected) { RECT accent{r.left+Scale(2),r.top+Scale(10),r.left+Scale(5),r.bottom-Scale(10)}; Rounded(dc,accent,colors.accent,3); }
        if(entry.id>=3000) {
            int index=entry.id-(spaceActive?4000:3000),size=Scale(iconSize); auto& cache=spaceActive?spaceIcons:icons;
            const Item* item=index>=0 && index<(int)(spaceActive?spaceFiles.size():items.size())?
                (spaceActive?&spaceFiles[index].item:&items[index]):nullptr;
            wchar_t glyph=item?BuiltInGlyph(*item):0;
            if(glyph) {
                EnsureTileGlyphFont(); HGDIOBJ old=SelectObject(dc,tileGlyphFont);
                SetBkMode(dc,TRANSPARENT); SetTextColor(dc,colors.text);
                RECT iconRect{r.left,r.top+Scale(8),r.right,r.top+Scale(iconSize+12)};
                DrawTextW(dc,&glyph,1,&iconRect,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
                SelectObject(dc,old);
            } else if(index>=0 && index<(int)cache.size() && cache[index])
                DrawIconEx(dc,r.left+(r.right-r.left-size)/2,r.top+Scale(10),cache[index],size,size,0,nullptr,DI_NORMAL);
            RECT text{r.left+Scale(4),r.top+Scale(iconSize+17),r.right-Scale(4),r.bottom-Scale(3)};
            Label(dc,entry.text,text,colors.text,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
        } else if(entry.id==1001) {
            HGDIOBJ old=SelectObject(dc,iconFont); SetBkMode(dc,TRANSPARENT); SetTextColor(dc,hover?colors.text:colors.muted);
            DrawTextW(dc,L"\xE713",1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE); SelectObject(dc,old);
        } else {
            r.left+=Scale(10); r.right-=Scale(8); Label(dc,entry.text,r,colors.text);
        }
    }
    if(spaceActive && (spaceFiles.empty() || !spaceError.empty())) {
        RECT hint{Scale(150),Scale(40),width-Scale(20),Scale(120)};
        Label(dc,spaceError.empty()?L"此文件夹为空，右键可新建文件或文件夹":spaceError,hint,colors.muted,DT_CENTER|DT_VCENTER|DT_WORDBREAK);
    }
}
HBITMAP CreateARGB(int width,int height,DWORD** bits) {
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height; info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    return CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,(void**)bits,nullptr,0);
}
DWORD ColorPixel(COLORREF color) { return ((DWORD)GetRValue(color)<<16)|((DWORD)GetGValue(color)<<8)|GetBValue(color); }
void SceneAlpha(DWORD* bits,int width,int height,int stride) {
    GdiFlush();
    DWORD background=ColorPixel(colors.background),sidebar=ColorPixel(colors.sidebar);
    DWORD hover=ColorPixel(colors.hover),selected=ColorPixel(colors.selected),focus=ColorPixel(colors.focus);
    unsigned alpha=255*(100-backgroundTransparency)/100;
    int radius=std::min({Scale(8),width/2,height/2});
    for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
        int dx=x<radius?radius-x:x>=width-radius?x-(width-radius-1):0;
        int dy=y<radius?radius-y:y>=height-radius?y-(height-radius-1):0;
        auto& pixel=bits[y*stride+x];
        DWORD rgb=pixel&0xFFFFFF;
        if(dx && dy && dx*dx+dy*dy>radius*radius) pixel=0;
        else if(rgb==background || rgb==sidebar || rgb==hover || rgb==selected || rgb==focus) {
            pixel=(alpha<<24)|((((rgb>>16)&255)*alpha/255)<<16)|((((rgb>>8)&255)*alpha/255)<<8)|((rgb&255)*alpha/255);
        } else pixel=rgb|0xFF000000;
    }
}
bool PresentPanel() {
    RECT r; GetWindowRect(panel,&r);
    int width=r.right-r.left,height=r.bottom-r.top;
    if(width<=0 || height<=0) return false;
    EnsureCanvas(nullptr,width,height);
    if(!canvasDC || !canvasBitmap || !canvasBits) return false;
    PaintScene(canvasDC,width,height);
    SceneAlpha(canvasBits,width,height,width);
    POINT destination{r.left,r.top},source{}; SIZE size{width,height};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    return UpdateLayeredWindow(panel,nullptr,&destination,&size,canvasDC,&source,0,&blend,ULW_ALPHA)!=FALSE;
}
bool SystemAnimations() {
    ANIMATIONINFO info{sizeof(info)}; BOOL client=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&client,0);
    return !previewMode && client && SystemParametersInfoW(SPI_GETANIMATION,sizeof(info),&info,0) && info.iMinAnimate;
}
void ShowPanelInstant() {
    PresentPanel();
    ShowWindow(panel,SW_SHOW); ShowWindow(panel,SW_SHOW); SetForegroundWindow(panel); SetFocus(panel);
    ValidateRect(panel,nullptr);
}
void StopAnimation() {
    if(host) KillTimer(host,AnimationTimer);
    // The real window owns every frame; there is no animation-window handoff.
    // Restore layout geometry before accepting WM_SIZE again, including cancellation.
    if(animationActive && panel && IsWindow(panel))
        SetWindowPos(panel,nullptr,animationBounds.left,animationBounds.top,
            animationBounds.right-animationBounds.left,animationBounds.bottom-animationBounds.top,
            SWP_NOZORDER|SWP_NOACTIVATE);
    animationActive=false;
    if(animationSourceDC) DeleteDC(animationSourceDC);
    if(animationFrameDC) DeleteDC(animationFrameDC);
    if(animationSourceBitmap) DeleteObject(animationSourceBitmap);
    if(animationFrameBitmap) DeleteObject(animationFrameBitmap);
    animationSourceDC=animationFrameDC=nullptr; animationSourceBitmap=animationFrameBitmap=nullptr;
    animationSourceBits=animationFrameBits=nullptr;
}
void TickAnimation() {
    if(!animationActive) return;
    double t=std::min(1.0,(double)(GetTickCount64()-animationStart)/160.0);
    double eased=1.0-(1.0-t)*(1.0-t)*(1.0-t), progress=animationShowing?eased:1.0-eased;
    int fullWidth=animationBounds.right-animationBounds.left,fullHeight=animationBounds.bottom-animationBounds.top;
    int width=std::max(1,(int)(Scale(48)+(fullWidth-Scale(48))*progress));
    int height=std::max(1,(int)(Scale(12)+(fullHeight-Scale(12))*progress));
    POINT destination{(LONG)(animationAnchor.x-Scale(24)+(animationBounds.left-animationAnchor.x+Scale(24))*progress),
        (LONG)(animationAnchor.y-Scale(6)+(animationBounds.top-animationAnchor.y+Scale(6))*progress)};
    // Copy premultiplied RGBA directly so background alpha survives scaling.
    for(int y=0;y<height;++y) {
        const DWORD* sourceRow=animationSourceBits+(size_t)(y*fullHeight/height)*fullWidth;
        DWORD* targetRow=animationFrameBits+(size_t)y*fullWidth;
        for(int x=0;x<width;++x) targetRow[x]=sourceRow[x*fullWidth/width];
    }
    SIZE size{width,height}; POINT source{};
    BLENDFUNCTION blend{AC_SRC_OVER,0,(BYTE)(255*progress),AC_SRC_ALPHA};
    BOOL ok=UpdateLayeredWindow(panel,nullptr,&destination,&size,animationFrameDC,&source,0,&blend,ULW_ALPHA);
    if(t>=1.0 || !ok) {
        bool show=animationShowing;
        if(!show) ShowWindow(panel,SW_HIDE);
        StopAnimation();
        if(show) ShowPanelInstant();
    }
}
bool StartAnimation(bool show) {
    if(!SystemAnimations()) return false;
    StopAnimation(); GetWindowRect(panel,&animationBounds);
    int width=animationBounds.right-animationBounds.left,height=animationBounds.bottom-animationBounds.top;
    animationSourceBitmap=CreateARGB(width,height,&animationSourceBits);
    animationFrameBitmap=CreateARGB(width,height,&animationFrameBits);
    animationSourceDC=CreateCompatibleDC(nullptr); animationFrameDC=CreateCompatibleDC(nullptr);
    if(!animationSourceBitmap || !animationFrameBitmap || !animationSourceDC || !animationFrameDC) { StopAnimation(); return false; }
    SelectObject(animationSourceDC,animationSourceBitmap); SelectObject(animationFrameDC,animationFrameBitmap);
    PaintScene(animationSourceDC,width,height); SceneAlpha(animationSourceBits,width,height,width);
    animationActive=true; animationShowing=show; animationStart=GetTickCount64();
    TickAnimation();
    if(!animationActive) return show;
    ShowWindow(panel,SW_SHOWNOACTIVATE); ShowWindow(panel,SW_SHOWNOACTIVATE);
    if(!SetTimer(host,AnimationTimer,16,nullptr)) { StopAnimation(); return false; }
    return true;
}
void HidePanel() {
    if(!panel) return;
    iconDrag={}; categoryDrag={};
    if(GetCapture()==panel) ReleaseCapture();
    if(animationActive) {
        if(!animationShowing) return;
        ShowWindow(panel,SW_HIDE); StopAnimation(); return;
    }
    if(!IsWindowVisible(panel)) return;
    if(!StartAnimation(false)) ShowWindow(panel,SW_HIDE);
}
bool UpdateItemName(int index,std::wstring name) {
    if(index<0 || index>=(int)items.size()) return false;
    auto first=name.find_first_not_of(L" \t"),last=name.find_last_not_of(L" \t");
    if(first==std::wstring::npos) return false;
    name=name.substr(first,last-first+1);
    if(name.size()>128 || name.find_first_of(L"\r\n")!=std::wstring::npos) return false;
    auto previous=items[index].name; items[index].name=name;
    if(!Save()) { items[index].name=previous; return false; }
    return true;
}
bool RemoveShortcut(int index) {
    if(index<0 || index>=(int)items.size()) return false;
    auto previous=items; items.erase(items.begin()+index);
    if(!Save()) { items=previous; return false; }
    panelDirty=true; focusedId=0; return true;
}
bool MoveShortcut(int source,int target) {
    if(source<0 || target<0 || source>=(int)items.size() || target>=(int)items.size() ||
        items[source].group!=items[target].group) return false;
    if(source==target) return true;
    auto previous=items;
    if(source<target) std::rotate(items.begin()+source,items.begin()+source+1,items.begin()+target+1);
    else std::rotate(items.begin()+target,items.begin()+source,items.begin()+source+1);
    if(!Save()) { items=previous; return false; }
    panelDirty=true;
    return true;
}
bool MoveCategory(int source,int target) {
    if(source<0 || target<0 || source>=(int)groups.size() || target>=(int)groups.size()) return false;
    if(source==target) return true;
    auto previous=groups;
    int previousActive=activeGroup;
    auto selected=groups[activeGroup];
    if(source<target) std::rotate(groups.begin()+source,groups.begin()+source+1,groups.begin()+target+1);
    else std::rotate(groups.begin()+target,groups.begin()+source,groups.begin()+source+1);
    activeGroup=(int)(std::find(groups.begin(),groups.end(),selected)-groups.begin());
    if(!Save()) { groups=previous; activeGroup=previousActive; return false; }
    return true;
}
struct CategoryDialog { HWND window=nullptr,edit=nullptr; int index=-1,spaceOperation=0; bool done=false,editingItem=false; };
LRESULT CALLBACK CategoryProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    auto data=(CategoryDialog*)GetWindowLongPtrW(h,GWLP_USERDATA);
    if(msg==WM_NCCREATE) { data=(CategoryDialog*)((CREATESTRUCTW*)lp)->lpCreateParams; SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)data); }
    switch(msg) {
    case WM_CREATE: {
        data->window=h;
        ApplyWindowTheme(h);
        HWND label=CreateWindowExW(0,L"STATIC",data->spaceOperation?L"名称":data->editingItem?L"显示名称":L"分类名称",WS_CHILD|WS_VISIBLE,Scale(20),Scale(18),Scale(280),Scale(24),h,nullptr,app,nullptr);
        const wchar_t* initial=data->spaceOperation==3?spaceFiles[data->index].item.name.c_str():data->spaceOperation==1?L"新建文本文档.txt":data->spaceOperation==2?L"新建文件夹":data->editingItem?items[data->index].name.c_str():data->index>=0?groups[data->index].c_str():L"";
        data->edit=CreateWindowExW(0,L"EDIT",initial,WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL,Scale(20),Scale(48),Scale(300),Scale(30),h,(HMENU)10,app,nullptr);
        HWND cancel=CreateWindowExW(0,L"BUTTON",L"取消",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,Scale(140),Scale(98),Scale(82),Scale(32),h,(HMENU)IDCANCEL,app,nullptr);
        HWND save=CreateWindowExW(0,L"BUTTON",L"保存",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,Scale(238),Scale(98),Scale(82),Scale(32),h,(HMENU)IDOK,app,nullptr);
        for(HWND c:{label,data->edit,cancel,save}) SendMessageW(c,WM_SETFONT,(WPARAM)font,TRUE);
        SendMessageW(data->edit,EM_SETLIMITTEXT,data->spaceOperation?255:data->editingItem?128:64,0); return 0;
    }
    case WM_COMMAND:
        if(LOWORD(wp)==IDOK) {
            if(data->spaceOperation) {
                if(!ModifySpaceName(data->spaceOperation,data->index,Text(data->edit))) {
                    auto error=L"操作失败。请检查名称是否合法、是否重名，以及目录权限。\n错误代码："+std::to_wstring(GetLastError());
                    MessageBoxW(h,error.c_str(),L"临时空间",MB_ICONINFORMATION); return 0;
                }
                ReloadSpace(); DestroyWindow(h); return 0;
            }
            bool saved=data->editingItem?UpdateItemName(data->index,Text(data->edit)):UpdateGroup(data->index,Text(data->edit));
            if(!saved) { MessageBoxW(h,data->editingItem?L"名称不能为空；也请检查配置文件是否可写。":L"名称不能为空或与其它分类重复；也请检查配置文件是否可写。",data->editingItem?L"编辑名称":L"分类",MB_ICONINFORMATION); return 0; }
            DestroyWindow(h);
        } else if(LOWORD(wp)==IDCANCEL) DestroyWindow(h);
        return 0;
    case WM_DRAWITEM: {
        auto draw=(DRAWITEMSTRUCT*)lp; FillRect(draw->hDC,&draw->rcItem,darkBrush);
        Rounded(draw->hDC,draw->rcItem,colors.selected);
        Label(draw->hDC,Text(draw->hwndItem),draw->rcItem,draw->itemState&ODS_DISABLED?GetSysColor(COLOR_GRAYTEXT):colors.text,DT_CENTER|DT_VCENTER|DT_SINGLELINE); return TRUE;
    }
    case WM_ERASEBKGND: { RECT r; GetClientRect(h,&r); FillRect((HDC)wp,&r,darkBrush); return 1; }
    case WM_CTLCOLORSTATIC: SetTextColor((HDC)wp,colors.text); SetBkColor((HDC)wp,colors.background); return (LRESULT)darkBrush;
    case WM_CTLCOLOREDIT: SetTextColor((HDC)wp,colors.text); SetBkColor((HDC)wp,colors.input); return (LRESULT)inputBrush;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY: data->done=true; return 0;
    } return DefWindowProcW(h,msg,wp,lp);
}
void EditCategory(int index,bool editingItem=false,int spaceOperation=0) {
    CategoryDialog data; data.index=index; data.editingItem=editingItem; data.spaceOperation=spaceOperation;
    RECT r; GetWindowRect(panel,&r);
    const wchar_t* title=spaceOperation==1?L"新建文件":spaceOperation==2?L"新建文件夹":spaceOperation==3?L"重命名":editingItem?L"编辑名称":index<0?L"添加分类":L"修改分类";
    HWND dialog=CreateWindowExW(WS_EX_DLGMODALFRAME,L"TinyLaunchCategory",title,WS_CAPTION|WS_SYSMENU,r.left+Scale(120),r.top+Scale(60),Scale(356),Scale(184),panel,nullptr,app,&data);
    if(!dialog) return;
    ApplyWindowTheme(dialog);
    EnableWindow(panel,FALSE); ShowWindow(dialog,SW_SHOW); SetForegroundWindow(dialog); SetFocus(data.edit); SendMessageW(data.edit,EM_SETSEL,0,-1);
    MSG msg{};
    while(!data.done && GetMessageW(&msg,nullptr,0,0)>0) {
        if(msg.message==WM_KEYDOWN && (msg.wParam==VK_RETURN || msg.wParam==VK_ESCAPE)) SendMessageW(dialog,WM_COMMAND,msg.wParam==VK_RETURN?IDOK:IDCANCEL,0);
        else if(!IsDialogMessageW(dialog,&msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    }
    if(IsWindow(dialog)) DestroyWindow(dialog);
    EnableWindow(panel,TRUE); SetForegroundWindow(panel); SetFocus(panel); RebuildPanel();
    if(msg.message==WM_QUIT) PostQuitMessage((int)msg.wParam);
}
void CategoryMenu(POINT p) {
    POINT local=p; ScreenToClient(panel,&local); if(local.x>=Scale(128)) return;
    int id=HitEntry(local),index=id>=2000 && id<3000?id-2000:-1;
    HMENU menu=CreatePopupMenu(); AppendMenuW(menu,MF_STRING,1,L"添加分类…");
    if(index>=0) { AppendMenuW(menu,MF_SEPARATOR,0,nullptr); AppendMenuW(menu,MF_STRING,2,L"修改分类…"); AppendMenuW(menu,MF_STRING,3,L"删除分类…"); }
    panelInteraction=true;
    int command=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,panel,nullptr); DestroyMenu(menu);
    if(command==1) EditCategory(-1); else if(command==2) EditCategory(index);
    else if(command==3) {
        auto destination=groups[index]==L"未分类"?L"常用":L"未分类";
        auto prompt=L"删除分类「"+groups[index]+L"」？\n其中的启动项目会移到「"+destination+L"」，不会删除软件或文件。";
        if(MessageBoxW(panel,prompt.c_str(),L"删除分类",MB_YESNO|MB_ICONQUESTION)==IDYES) {
            if(!DeleteGroup(index)) MessageBoxW(panel,L"保存失败，分类未删除。",L"轻启",MB_ICONERROR);
            RebuildPanel();
        }
    }
    panelInteraction=false; SetFocus(panel); SetHover(0);
    if(autoHide && !previewMode && GetForegroundWindow()!=panel) HidePanel();
}
void ActivateEntry(int id) {
    focusedId=id;
    if(id==1001) OpenSettings();
    else if(id==1999) { spaceActive=true; scrollRow=0; ReloadSpace(); RebuildPanel(); }
    else if(spaceActive && id>=4000 && id-4000<(int)spaceFiles.size()) {
        int index=id-4000; auto file=spaceFiles[index];
        if(file.attributes&FILE_ATTRIBUTE_DIRECTORY) {
            if(SafeSpaceDirectory(file.item.target)) { spaceDirectory=file.item.target; scrollRow=0; ReloadSpace(); RebuildPanel(); }
            else MessageBoxW(panel,L"无法进入此目录。请检查路径、权限，或目录链接是否位于映射范围内。",L"临时空间",MB_ICONINFORMATION);
        } else if(SpaceEntryAllowed(index)) { HidePanel(); RunItem(file.item); }
    }
    else if(!spaceActive && id>=3000 && id-3000<(int)items.size()) { HidePanel(); Run((size_t)(id-3000)); }
    else if(id>=2000 && id<3000 && id-2000<(int)groups.size()) { spaceActive=false; activeGroup=id-2000; scrollRow=0; RebuildPanel(); }
}
void SpaceContextMenu(POINT p,int id) {
    bool previous=panelInteraction; panelInteraction=true;
    int index=id>=4000?id-4000:-1; bool existing=SpaceEntryAllowed(index),ready=SafeSpaceDirectory(spaceDirectory);
    HMENU menu=CreatePopupMenu();
    if(existing) { AppendMenuW(menu,MF_STRING,1,L"打开 / 编辑"); AppendMenuW(menu,MF_STRING,2,L"重命名…"); AppendMenuW(menu,MF_STRING,3,L"删除文件或文件夹…"); AppendMenuW(menu,MF_SEPARATOR,0,nullptr); }
    AppendMenuW(menu,MF_STRING|(ready?0:MF_GRAYED),4,L"新建文件…");
    AppendMenuW(menu,MF_STRING|(ready?0:MF_GRAYED),5,L"新建文件夹…");
    AppendMenuW(menu,MF_STRING,6,L"刷新");
    AppendMenuW(menu,MF_STRING|(ready?0:MF_GRAYED),7,L"在资源管理器中打开");
    AppendMenuW(menu,MF_STRING,8,L"设置映射路径…");
    int command=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,panel,nullptr); DestroyMenu(menu);
    if(command==1) ActivateEntry(id);
    else if(command==2) EditCategory(index,false,3);
    else if(command==3) {
        auto prompt=L"删除「"+spaceFiles[index].item.name+L"」？\n将使用系统删除操作，优先移入回收站。";
        if(MessageBoxW(panel,prompt.c_str(),L"删除文件或文件夹",MB_OKCANCEL|MB_ICONWARNING|MB_DEFBUTTON2)==IDOK) {
            HRESULT result=RecycleSpaceEntry(index,panel);
            if(FAILED(result) && result!=HRESULT_FROM_WIN32(ERROR_CANCELLED)) MessageBoxW(panel,L"删除未完成，请检查文件是否正在使用及目录权限。",L"临时空间",MB_ICONINFORMATION);
        }
    } else if(command==4 || command==5) EditCategory(-1,false,command==4?1:2);
    else if(command==7) RunItem({L"",spaceDirectory,L"",spaceDirectory,L"",L""});
    else if(command==8) { panelInteraction=previous; OpenSettings(); return; }
    ReloadSpace(); RebuildPanel(); panelInteraction=previous; SetFocus(panel);
    if(autoHide && !previewMode && !panelInteraction && GetForegroundWindow()!=panel) HidePanel();
}
bool CanRemoveShortcut(int id) {
    return !spaceActive && id>=3000 && id-3000<(int)items.size() &&
        std::any_of(entries.begin(),entries.end(),[&](const auto& e){return e.id==id;});
}
void RemovePanelShortcut(int id, bool confirm) {
    if(!CanRemoveShortcut(id)) return;
    bool previous=panelInteraction; panelInteraction=true;
    iconClickTracker.armed=false; iconClickId=0;
    bool approved=!confirm;
    if(confirm) {
        auto prompt=L"从面板删除「"+items[id-3000].name+L"」快捷图标？\n不会删除源程序、文件或文件夹。";
        approved=MessageBoxW(panel,prompt.c_str(),L"删除快捷图标",MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)==IDOK;
    }
    if(approved) {
        if(!RemoveShortcut(id-3000)) MessageBoxW(panel,L"保存失败，快捷图标未删除。",L"轻启",MB_ICONINFORMATION);
        RebuildPanel();
    }
    panelInteraction=previous; SetFocus(panel);
}
void PanelContextMenu(POINT p) {
    POINT local=p; ScreenToClient(panel,&local); int id=HitEntry(local);
    if(id==1999) { OpenSettings(); return; }
    if(spaceActive && local.x>=Scale(128)) { SpaceContextMenu(p,id); return; }
    if(id<3000 || id-3000>=(int)items.size()) { CategoryMenu(p); return; }
    bool previous=panelInteraction; panelInteraction=true;
    HMENU menu=CreatePopupMenu(); AppendMenuW(menu,MF_STRING,1,L"编辑名称…");
    AppendMenuW(menu,MF_STRING,2,L"删除快捷图标…");
    int command=TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,p.x,p.y,panel,nullptr); DestroyMenu(menu);
    if(command==1) EditCategory(id-3000,true);
    else if(command==2) RemovePanelShortcut(id,true);
    panelInteraction=previous; SetHover(0);
    if(autoHide && !previewMode && !panelInteraction && GetForegroundWindow()!=panel) HidePanel();
}
LRESULT CALLBACK PanelProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(animationActive && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONDOWN || msg==WM_LBUTTONUP || msg==WM_MOUSEWHEEL || msg==WM_CONTEXTMENU)) return 0;
    switch(msg) {
    case WM_CREATE: ImmAssociateContextEx(h,nullptr,0); DragAcceptFiles(h,TRUE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(h,&ps); EndPaint(h,&ps);
        if(!animationActive) PresentPanel();
        return 0;
    }
    case WM_CONTEXTMENU: {
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(p.x==-1 && p.y==-1) { for(const auto& entry:entries) if(entry.id==focusedId) { p={entry.rect.left+Scale(12),entry.rect.top+Scale(12)}; ClientToScreen(h,&p); break; } }
        PanelContextMenu(p); return 0;
    }
    case WM_COMMAND: ActivateEntry(LOWORD(wp)); return 0;
    case WM_DROPFILES: AcceptDrop((HDROP)wp); return 0;
    case WM_MOUSEWHEEL: {
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}; ScreenToClient(h,&p);
        wheelRemainder+=GET_WHEEL_DELTA_WPARAM(wp); int steps=wheelRemainder/WHEEL_DELTA; wheelRemainder%=WHEEL_DELTA;
        if(!steps) return 0;
        if((GET_KEYSTATE_WPARAM(wp)&MK_CONTROL) || (GetKeyState(VK_CONTROL)&0x8000)) {
            int size=std::clamp(iconSize+steps*4,24,80);
            if(size!=iconSize) { iconSize=size; panelDirty=true; scrollRow=0; WritePrivateProfileStringW(L"General",L"IconSize",std::to_wstring(iconSize).c_str(),configPath.c_str()); }
        } else if(p.x<Scale(128)) groupScroll-=steps; else scrollRow-=steps;
        RebuildPanel(); return 0;
    }
    case WM_SIZE: {
        if(animationActive) return 0;
        RECT r; GetClientRect(h,&r); if(!r.right || !r.bottom) return 0;
        panelWidth=Logical(r.right); panelHeight=Logical(r.bottom);
        if(panel) RebuildPanel();
        return 0;
    }
    case WM_SETCURSOR: {
        POINT p; GetCursorPos(&p); ScreenToClient(h,&p); RECT r; GetClientRect(h,&r);
        if(iconDrag.active || categoryDrag.active) { SetCursor(LoadCursorW(nullptr,IDC_SIZEALL)); return TRUE; }
        int corner=resizing?resizeCorner:ResizeCorner(p,r.right);
        if(corner) { SetCursor(LoadCursorW(nullptr,corner==HTTOPLEFT?IDC_SIZENWSE:IDC_SIZENESW)); return TRUE; }
        SetCursor(LoadCursorW(nullptr,HitEntry(p)?IDC_HAND:IDC_ARROW)); return TRUE;
    }
    case WM_ACTIVATE: if(LOWORD(wp)==WA_INACTIVE && autoHide && !previewMode && !panelInteraction) HidePanel(); return 0;
    case WM_KEYDOWN:
        if((GetKeyState(VK_CONTROL)&0x8000) && wp=='C') CopyFocusedPath();
        else if((GetKeyState(VK_CONTROL)&0x8000) && wp=='V') PasteClipboardPaths();
        else if(wp==VK_ESCAPE) HidePanel();
        else if(wp==VK_DELETE && !(lp&(1L<<30)) && !panelInteraction && !animationActive && GetCapture()!=h)
            RemovePanelShortcut(focusedId,false);
        else if(wp==VK_F5 && spaceActive) { ReloadSpace(); RebuildPanel(); }
        else if(wp==VK_RETURN || wp==VK_SPACE) ActivateEntry(focusedId);
        else if(wp==VK_TAB || wp==VK_RIGHT || wp==VK_DOWN || wp==VK_LEFT || wp==VK_UP) {
            int current=-1; for(size_t i=0;i<entries.size();++i) if(entries[i].id==focusedId) current=(int)i;
            int step=wp==VK_LEFT || wp==VK_UP || wp==VK_TAB && (GetKeyState(VK_SHIFT)&0x8000)?-1:1;
            if(!entries.empty()) { current=(current+step+(int)entries.size())%(int)entries.size(); focusedId=entries[current].id; InvalidateRect(h,nullptr,FALSE); }
        } return 0;
    case WM_LBUTTONDOWN: {
        SetFocus(h); RECT r; GetClientRect(h,&r); POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        iconDrag={}; categoryDrag={};
        resizeCorner=ResizeCorner(p,r.right);
        if(resizeCorner) { resizing=true; GetCursorPos(&resizeStart); GetWindowRect(h,&resizeBounds); SetCapture(h); }
        else if(p.y<Scale(5)) SendMessageW(h,WM_NCLBUTTONDOWN,HTCAPTION,0);
        else {
            focusedId=HitEntry(p);
            if(!spaceActive && focusedId>=3000 && focusedId-3000<(int)items.size()) {
                iconDrag.source=focusedId-3000; iconDrag.origin=p;
            } else if(focusedId>=2000 && focusedId<3000 && focusedId-2000<(int)groups.size()) {
                categoryDrag.source=focusedId-2000; categoryDrag.origin=p;
            }
            SetCapture(h); InvalidateRect(h,nullptr,FALSE);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,h,0}; TrackMouseEvent(&track);
        if(resizing) {
            POINT p; GetCursorPos(&p); RECT r=resizeBounds;
            MONITORINFO monitor{sizeof(monitor)}; GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST),&monitor);
            r.top=std::clamp(resizeBounds.top+p.y-resizeStart.y,monitor.rcWork.top,std::max(monitor.rcWork.top,r.bottom-Scale(220)));
            if(resizeCorner==HTTOPLEFT) r.left=std::clamp(resizeBounds.left+p.x-resizeStart.x,monitor.rcWork.left,std::max(monitor.rcWork.left,r.right-Scale(360)));
            else r.right=std::clamp(resizeBounds.right+p.x-resizeStart.x,std::min(monitor.rcWork.right,r.left+Scale(360)),monitor.rcWork.right);
            SetWindowPos(h,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS);
            RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        } else {
            POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if(iconDrag.source>=0 && GetCapture()==h && (wp&MK_LBUTTON)) {
                if(!iconDrag.active &&
                    (abs(point.x-iconDrag.origin.x)>=GetSystemMetrics(SM_CXDRAG) ||
                     abs(point.y-iconDrag.origin.y)>=GetSystemMetrics(SM_CYDRAG))) {
                    iconDrag.active=true; iconClickTracker.armed=false; iconClickId=0;
                    InvalidateRect(h,nullptr,FALSE);
                }
                if(iconDrag.active) {
                    int target=IconDropTarget(point);
                    if(target!=iconDrag.target) { iconDrag.target=target; InvalidateRect(h,nullptr,FALSE); }
                    SetHover(target>=0?3000+target:0);
                    return 0;
                }
            }
            if(categoryDrag.source>=0 && GetCapture()==h && (wp&MK_LBUTTON)) {
                if(!categoryDrag.active &&
                    (abs(point.x-categoryDrag.origin.x)>=GetSystemMetrics(SM_CXDRAG) ||
                     abs(point.y-categoryDrag.origin.y)>=GetSystemMetrics(SM_CYDRAG))) {
                    categoryDrag.active=true; iconClickTracker.armed=false; iconClickId=0;
                    InvalidateRect(h,nullptr,FALSE);
                }
                if(categoryDrag.active) {
                    int target=CategoryDropTarget(point);
                    if(target!=categoryDrag.target) { categoryDrag.target=target; InvalidateRect(h,nullptr,FALSE); }
                    SetHover(target>=0?2000+target:0);
                    return 0;
                }
            }
            SetHover(HitEntry(point));
        }
        return 0;
    }
    case WM_MOUSELEAVE: SetHover(0); return 0;
    case WM_LBUTTONUP: {
        bool wasResizing=resizing,hadCapture=GetCapture()==h; int selected=focusedId;
        bool wasDragging=iconDrag.active; int source=iconDrag.source,target=iconDrag.target;
        bool wasCategoryDragging=categoryDrag.active;
        int categorySource=categoryDrag.source,categoryTarget=categoryDrag.target;
        iconDrag={}; categoryDrag={};
        if(GetCapture()==h) ReleaseCapture();
        if(wasDragging) {
            iconClickTracker.armed=false; iconClickId=0;
            if(hadCapture && target>=0 && target!=source) {
                if(!MoveShortcut(source,target)) {
                    panelInteraction=true;
                    MessageBoxW(h,L"排序未保存，请检查配置文件权限和磁盘空间。",L"轻启",MB_ICONINFORMATION);
                    panelInteraction=false;
                } else focusedId=3000+target;
            }
            RebuildPanel(); return 0;
        }
        if(wasCategoryDragging) {
            iconClickTracker.armed=false; iconClickId=0;
            if(hadCapture && categoryTarget>=0 && categoryTarget!=categorySource) {
                if(!MoveCategory(categorySource,categoryTarget)) {
                    panelInteraction=true;
                    MessageBoxW(h,L"分类排序未保存，请检查配置文件权限和磁盘空间。",L"轻启",MB_ICONINFORMATION);
                    panelInteraction=false;
                } else focusedId=2000+categoryTarget;
            }
            RebuildPanel(); return 0;
        }
        POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if(hadCapture && !wasResizing && selected && selected==HitEntry(point)) {
            if((wp&MK_CONTROL) && CanRemoveShortcut(selected)) { iconClickTracker.armed=false; iconClickId=0; }
            else if(ShouldActivateClick(selected,point,(DWORD)GetMessageTime())) ActivateEntry(selected);
        } else { iconClickTracker.armed=false; iconClickId=0; }
        return 0;
    }
    case WM_RBUTTONDOWN: iconDrag={}; categoryDrag={}; iconClickTracker.armed=false; iconClickId=0; return 0;
    case WM_CANCELMODE: iconDrag={}; categoryDrag={}; if(GetCapture()==h) ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED:
        iconDrag={}; categoryDrag={};
        if(resizing) { resizing=false; resizeCorner=0; SavePanelSize(); }
        return 0;
    case WM_CLOSE: HidePanel(); return 0;
    } return DefWindowProcW(h,msg,wp,lp);
}
void Popup(POINT p) {
    if(panelInteraction && !settings) return;
    if(settings) { ShowWindow(settings,SW_SHOWNORMAL); SetForegroundWindow(settings); return; }
    if(animationActive) ShowWindow(panel,SW_HIDE);
    StopAnimation();
    if(!panel) {
        panel=CreateWindowExW((previewMode?0:WS_EX_TOOLWINDOW)|WS_EX_TOPMOST|WS_EX_LAYERED,L"TinyLaunchPanel",L"轻启 · 启动面板",WS_POPUP,0,0,Scale(panelWidth),Scale(panelHeight),nullptr,nullptr,app,nullptr);
        ApplyWindowTheme(panel);
        BOOL customTransition=TRUE;
        DwmSetWindowAttribute(panel,DWMWA_TRANSITIONS_FORCEDISABLED,&customTransition,sizeof(customTransition));
    }
    MONITORINFO monitor{sizeof(monitor)}; GetMonitorInfoW(MonitorFromPoint(p,MONITOR_DEFAULTTONEAREST),&monitor);
    int width=std::min<int>(Scale(panelWidth),monitor.rcWork.right-monitor.rcWork.left),height=std::min<int>(Scale(panelHeight),monitor.rcWork.bottom-monitor.rcWork.top);
    int x=std::clamp(p.x-width/2,monitor.rcWork.left,std::max(monitor.rcWork.left,monitor.rcWork.right-width));
    int y=std::clamp(p.y-height-Scale(12),monitor.rcWork.top,std::max(monitor.rcWork.top,monitor.rcWork.bottom-height));
    bool wasVisible=IsWindowVisible(panel)!=FALSE;
    if(!wasVisible) focusedId=0;
    SetWindowPos(panel,HWND_TOPMOST,x,y,width,height,SWP_NOACTIVATE);
    if(spaceActive) ReloadSpace();
    RebuildPanel(); animationAnchor={p.x,std::max(p.y,monitor.rcWork.bottom+Scale(6))};
    if(wasVisible || !StartAnimation(true)) ShowPanelInstant();
}

bool TaskbarPoint(POINT p) {
    HWND w=WindowFromPoint(p); if(!w) return false;
    HWND root=GetAncestor(w,GA_ROOT); wchar_t cls[128]{};
    GetClassNameW(root,cls,ARRAYSIZE(cls));
    return wcscmp(cls,L"Shell_TrayWnd")==0 || wcscmp(cls,L"Shell_SecondaryTrayWnd")==0;
}
bool BlankPoint(IUIAutomation* automation,POINT p) {
    if(!TaskbarPoint(p) || !automation) return false;
    if(metricsWindow && IsWindowVisible(metricsWindow)) { RECT r; GetWindowRect(metricsWindow,&r); if(PtInRect(&r,p)) return true; }
    IUIAutomationElement* el=nullptr;
    if(FAILED(automation->ElementFromPoint(p,&el)) || !el) return false;
    CONTROLTYPEID type=0; BSTR cls=nullptr;
    el->get_CurrentControlType(&type); el->get_CurrentClassName(&cls);
    // Fail closed: unknown Explorer surfaces never count as blank taskbar.
    bool allowed=cls && (wcscmp(cls,L"Shell_TrayWnd")==0 || wcscmp(cls,L"Shell_SecondaryTrayWnd")==0 ||
        wcscmp(cls,L"MSTaskListWClass")==0 || wcscmp(cls,L"MSTaskSwWClass")==0 ||
        wcscmp(cls,L"Taskbar.TaskbarFrame")==0 || wcscmp(cls,L"TaskbarFrame")==0 ||
        wcscmp(cls,L"Taskbar.TaskbarFrameAutomationPeer")==0);
    bool container=type==UIA_PaneControlTypeId || type==UIA_ToolBarControlTypeId || type==UIA_ListControlTypeId || type==UIA_CustomControlTypeId || type==UIA_WindowControlTypeId;
    SysFreeString(cls); el->Release(); return allowed && container;
}
DWORD WINAPI Worker(void*) {
    HRESULT initialized=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    IUIAutomation* automation=nullptr;
    if(SUCCEEDED(initialized)) CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation));
    while(WaitForSingleObject(workerEvent,INFINITE)==WAIT_OBJECT_0) {
        if(InterlockedCompareExchange(&stopping,0,0)) break;
        AcquireSRWLockShared(&pointLock); POINT p=pendingPoint; ReleaseSRWLockShared(&pointLock);
        if(BlankPoint(automation,p)) PostMessageW(host,ShowMenuMessage,(WPARAM)p.x,(LPARAM)p.y);
    }
    if(automation) automation->Release(); if(SUCCEEDED(initialized)) CoUninitialize(); return 0;
}
void QueuePoint(POINT p) {
    AcquireSRWLockExclusive(&pointLock); pendingPoint=p; ReleaseSRWLockExclusive(&pointLock);
    if(!workerThread) workerThread=CreateThread(nullptr,0,Worker,nullptr,0,nullptr);
    if(workerThread) SetEvent(workerEvent);
}
metrics::Sampler metricSampler;
metrics::Snapshot metricSample;
HDC metricDC=nullptr;
HBITMAP metricBitmap=nullptr;
DWORD* metricBits=nullptr;
HFONT metricFont=nullptr;
RECT metricPosition{},metricTaskbar{},metricTray{};
HWND metricTaskbarHandle=nullptr;
bool metricPlaced=false;
int metricWidth=0,metricHeight=0;
HICON quotaIcons[2]{};
HICON codexLightIcon=nullptr;
HICON LoadQuotaIcon(int index,bool light=false) {
    const int size=Scale(16);
    if(index==0) {
        auto packages=quota::CodexPaths(true);
        if(packages.empty()) return nullptr;
        const auto& cli=packages.front();
        const auto root=cli.rfind(L"\\app\\resources\\");
        if(root==std::wstring::npos) return nullptr;
        auto path=cli.substr(0,root)+L"\\assets\\Square44x44Logo.targetsize-"+
            std::to_wstring(size==16 || size==20 || size==24 || size==40 || size==48?size:32)+
            (light?L"_altform-lightunplated.png":L"_altform-unplated.png");
        HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(file==INVALID_HANDLE_VALUE) return nullptr;
        BYTE png[32768]; DWORD n=0;
        BOOL ok=ReadFile(file,png,sizeof(png),&n,nullptr);
        CloseHandle(file);
        return ok && n>8 && n<sizeof(png)?CreateIconFromResourceEx(png,n,TRUE,0x30000,size,size,LR_DEFAULTCOLOR):nullptr;
    }
    wchar_t path[MAX_PATH]{};
    DWORD n=ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Programs\\antigravity\\Antigravity.exe",path,MAX_PATH);
    HICON icon=nullptr;
    if(n && n<=MAX_PATH) PrivateExtractIconsW(path,0,size,size,&icon,nullptr,1,0);
    return icon;
}
ULONGLONG metricTaskbarUnavailableSince=0,metricTaskbarSmallSince=0,metricFullscreenSince=0,metricNoRoomSince=0;
constexpr ULONGLONG MetricHideDelayMs=2000;
bool DelayedMetricHide(bool candidate,ULONGLONG& since,ULONGLONG now) {
    if(!candidate) { since=0; return false; }
    if(!since) since=now;
    return now-since>=MetricHideDelayMs;
}
std::wstring MetricPercent(double value,bool valid) {
    return valid?std::to_wstring((int)std::lround(std::clamp(value,0.0,100.0)))+L"%":L"--";
}
void RenderMetrics() {
    if(!metricsWindow || !metricPlaced || !metricDC || !metricBitmap || !metricBits) return;
    RECT all{0,0,metricWidth,metricHeight}; FillRect(metricDC,&all,(HBRUSH)GetStockObject(BLACK_BRUSH));
    SelectObject(metricDC,metricFont); SetBkMode(metricDC,TRANSPARENT); SetTextColor(metricDC,RGB(255,255,255));
    wchar_t gpuText[32];
    if(metricSample.gpuValid) swprintf_s(gpuText,L"GPU: %d%%",(int)std::lround(std::clamp(metricSample.gpu,0.0,100.0)));
    else wcscpy_s(gpuText,L"GPU: --");
    const std::wstring values[]={L"C: "+MetricPercent(metricSample.cpu,metricSample.cpuValid),
        L"M: "+MetricPercent(metricSample.memory,metricSample.memoryValid),
        metrics::CompactRate(metricSample),gpuText};
    const bool threeColumns=metricsEnabled && (quota::enabled[0] || quota::enabled[1]);
    // Keep both rows aligned as the readings change. Reserve the left column for AI.
    const int aiLeft=Scale(threeColumns?30:4);
    const int cpuLeft=Scale(threeColumns?92:34);
    const int aiRight=metricsEnabled?(threeColumns?cpuLeft:0):metricWidth;
    const int rateLeft=Scale(threeColumns?150:78);
    for(int i=0;metricsEnabled && i<4;++i) {
        int row=i%2;
        int left=i<2?cpuLeft:rateLeft,right=i<2?cpuLeft+Scale(52):metricWidth-Scale(1);
        RECT r{left,row*metricHeight/2,right,(row+1)*metricHeight/2};
        UINT align=(i<2 || threeColumns)?DT_LEFT:DT_RIGHT;
        DrawTextW(metricDC,values[i].c_str(),-1,&r,align|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    }
    quota::Reading readings[2]={quota::Get(0),quota::Get(1)};
    for(int i=0;i<2;++i) if(quota::enabled[i]) {
        auto& r=readings[i];
        r.percent=r.byPeriod[quota::fiveHour[i]];
        std::wstring label=quotaIcons[i]?L"":(i?L"AG: ":L"CX: ");
        label+=r.percent<0?L"--":std::to_wstring(r.percent)+L"%";
        if(r.stale && r.percent>=0) label+=L"*";
        RECT rect{aiLeft+(quotaIcons[i]?Scale(20):0),i*metricHeight/2,aiRight,(i+1)*metricHeight/2};
        DrawTextW(metricDC,label.c_str(),-1,&rect,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    }
    GdiFlush();
    DWORD light=0,bytes=sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"SystemUsesLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&bytes);
    unsigned shade=light?25:245;
    for(int y=0;y<metricHeight;++y) for(int x=0;x<metricWidth;++x) {
        auto& pixel=metricBits[y*metricWidth+x];
        unsigned alpha=std::max({pixel&255,(pixel>>8)&255,(pixel>>16)&255});
        unsigned rgb=shade*0x010101;
        if(x>=aiLeft && x<aiRight) {
            const auto& r=readings[y>=metricHeight/2];
            if(r.percent>=0 && !r.stale)
                rgb=r.percent<10?(light?0xB01922:0xFF7979):r.percent<=30?(light?0x965000:0xFFCE61):(light?0x00663D:0x76E3AA);
        }
        pixel=(alpha<<24)|((((rgb>>16)*alpha)/255)<<16)|(((((rgb>>8)&255)*alpha)/255)<<8)|((rgb&255)*alpha/255);
    }
    // Draw full-color icons after the monochrome text alpha conversion.
    for(int i=0;i<2;++i) if(quota::enabled[i] && quotaIcons[i]) {
        int top=i*metricHeight/2, bottom=(i+1)*metricHeight/2;
        int size=std::min(Scale(16),bottom-top);
        HICON icon=i==0 && light && codexLightIcon?codexLightIcon:quotaIcons[i];
        DrawIconEx(metricDC,aiLeft,top+(bottom-top-size)/2,icon,size,size,0,nullptr,DI_NORMAL);
    }
    GdiFlush();
    POINT destination{metricPosition.left,metricPosition.top},source{}; SIZE size{metricWidth,metricHeight};
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    UpdateLayeredWindow(metricsWindow,nullptr,&destination,&size,metricDC,&source,0,&blend,ULW_ALPHA);
}
LRESULT CALLBACK MetricsProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg==WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT) { PAINTSTRUCT paint; BeginPaint(h,&paint); EndPaint(h,&paint); return 0; }
    return DefWindowProcW(h,msg,wp,lp);
}
bool ShellPopup(const wchar_t* cls,bool sameExplorerProcess) {
    if(!wcscmp(cls,L"TopLevelWindowForOverflowXamlIsland") || !wcscmp(cls,L"NotifyIconOverflowWindow") || !wcscmp(cls,L"XamlExplorerHostIslandWindow")) return true;
    return sameExplorerProcess && wcscmp(cls,L"CabinetWClass") && wcscmp(cls,L"ExploreWClass");
}
bool TaskbarButtons(IUIAutomation* automation,HWND taskbar,RECT bounds,RECT trayBounds,std::vector<RECT>& occupied,int& edge) {
    IUIAutomationElement* root=nullptr; IUIAutomationCondition* condition=nullptr; IUIAutomationElementArray* elements=nullptr;
    HRESULT result=automation->ElementFromHandle(taskbar,&root);
    if(SUCCEEDED(result)) result=automation->CreateTrueCondition(&condition);
    if(SUCCEEDED(result)) result=root->FindAll(TreeScope_Descendants,condition,&elements);
    if(SUCCEEDED(result)) {
        int count=0; elements->get_Length(&count);
        for(int i=0;i<count;++i) {
            IUIAutomationElement* element=nullptr;
            if(FAILED(elements->GetElement(i,&element)) || !element) continue;
            CONTROLTYPEID type=0; BOOL offscreen=TRUE,focusable=FALSE;
            element->get_CurrentControlType(&type); element->get_CurrentIsOffscreen(&offscreen);
            element->get_CurrentIsKeyboardFocusable(&focusable);
            bool interactive=type==UIA_ButtonControlTypeId || type==UIA_CheckBoxControlTypeId || type==UIA_ComboBoxControlTypeId ||
                type==UIA_EditControlTypeId || type==UIA_HyperlinkControlTypeId || type==UIA_SplitButtonControlTypeId ||
                type==UIA_MenuItemControlTypeId || (type==UIA_CustomControlTypeId && focusable);
            RECT r{};
            if(interactive && !offscreen && SUCCEEDED(element->get_CurrentBoundingRectangle(&r)) && r.right>r.left &&
                r.top<bounds.top+(bounds.bottom-bounds.top)/2 && r.bottom>bounds.top+(bounds.bottom-bounds.top)/2 && r.left>=bounds.left && r.right<=bounds.right) {
                occupied.push_back(r); BSTR cls=nullptr; element->get_CurrentClassName(&cls);
                bool notification=(cls && wcsncmp(cls,L"SystemTray.",11)==0) || (trayBounds.right>trayBounds.left && r.left>=trayBounds.left);
                if(notification) edge=std::min<int>(edge,r.left);
                SysFreeString(cls);
            }
            element->Release();
        }
    }
    if(elements) elements->Release(); if(condition) condition->Release(); if(root) root->Release();
    return SUCCEEDED(result) && !occupied.empty();
}
bool FreeMetricRectangle(RECT candidate,const std::vector<RECT>& occupied) {
    for(const auto& button:occupied) { RECT intersection; if(IntersectRect(&intersection,&candidate,&button)) return false; }
    return true;
}
bool PositionMetrics() {
    HWND taskbar=FindWindowW(L"Shell_TrayWnd",nullptr); RECT bounds{},trayBounds{};
    bool taskbarUnavailable=!taskbar || !IsWindowVisible(taskbar) || !GetWindowRect(taskbar,&bounds);
    if(DelayedMetricHide(taskbarUnavailable,metricTaskbarUnavailableSince,GetTickCount64())) {
        ShowWindow(metricsWindow,SW_HIDE); return false;
    }
    if(taskbarUnavailable) return metricPlaced;
    MONITORINFO monitor{sizeof(monitor)}; GetMonitorInfoW(MonitorFromWindow(taskbar,MONITOR_DEFAULTTOPRIMARY),&monitor);
    HWND foreground=GetForegroundWindow(); RECT front{}; wchar_t frontClass[64]{};
    bool fullscreen=false;
    if(foreground && foreground!=taskbar && !IsZoomed(foreground) && GetWindowRect(foreground,&front)) {
        GetClassNameW(foreground,frontClass,ARRAYSIZE(frontClass));
        DWORD foregroundProcess=0,explorerProcess=0; GetWindowThreadProcessId(foreground,&foregroundProcess); GetWindowThreadProcessId(taskbar,&explorerProcess);
        fullscreen=!ShellPopup(frontClass,foregroundProcess==explorerProcess) && front.left<=monitor.rcMonitor.left && front.top<=monitor.rcMonitor.top &&
            front.right>=monitor.rcMonitor.right && front.bottom>=monitor.rcMonitor.bottom;
    }
    if(DelayedMetricHide(fullscreen,metricFullscreenSince,GetTickCount64())) { ShowWindow(metricsWindow,SW_HIDE); return false; }
    RECT visible{}; IntersectRect(&visible,&bounds,&monitor.rcMonitor);
    if(DelayedMetricHide(visible.bottom-visible.top<Scale(24) || bounds.right-bounds.left<Scale(500),
        metricTaskbarSmallSince,GetTickCount64())) { ShowWindow(metricsWindow,SW_HIDE); return false; }
    if(visible.bottom-visible.top<Scale(24) || bounds.right-bounds.left<Scale(500)) return metricPlaced;
    HWND tray=FindWindowExW(taskbar,nullptr,L"TrayNotifyWnd",nullptr); if(tray) GetWindowRect(tray,&trayBounds);
    if(taskbar==metricTaskbarHandle && EqualRect(&bounds,&metricTaskbar) && EqualRect(&trayBounds,&metricTray) && metricPlaced) {
        metricNoRoomSince=0;
        SetWindowPos(metricsWindow,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW); return true;
    }
    int width=Scale(metricsEnabled?(quota::enabled[0] || quota::enabled[1]?224:148):72),height=std::min<int>(Scale(38),bounds.bottom-bounds.top-Scale(4));
    int y=bounds.top+(bounds.bottom-bounds.top-height)/2;
    int edge=bounds.right;
    IUIAutomation* automation=nullptr;
    if(FAILED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation)))) return metricPlaced;
    std::vector<RECT> occupied;
    bool haveButtons=TaskbarButtons(automation,taskbar,bounds,trayBounds,occupied,edge);
    if(!haveButtons) { automation->Release(); return metricPlaced; }
    int selected=-1;
    for(int x=edge-width-Scale(3);x>=bounds.left+Scale(12);x-=Scale(4)) {
        if(FreeMetricRectangle({x,y,x+width,y+height},occupied)) { selected=x; break; }
    }
    automation->Release();
    if(DelayedMetricHide(selected<0,metricNoRoomSince,GetTickCount64())) {
        ShowWindow(metricsWindow,SW_HIDE); metricPlaced=false; return false;
    }
    if(selected<0) {
        if(metricPlaced) SetWindowPos(metricsWindow,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
        return metricPlaced;
    }
    if(metricWidth!=width || metricHeight!=height) {
        if(metricDC) DeleteDC(metricDC); if(metricBitmap) DeleteObject(metricBitmap);
        metricDC=CreateCompatibleDC(nullptr); metricBitmap=CreateARGB(width,height,&metricBits);
        if(!metricDC || !metricBitmap) return false;
        SelectObject(metricDC,metricBitmap); metricWidth=width; metricHeight=height;
    }
    metricTaskbarHandle=taskbar; metricTaskbar=bounds; metricTray=trayBounds;
    metricPosition={selected,y,selected+width,y+height}; metricPlaced=true; RenderMetrics();
    ShowWindow(metricsWindow,SW_SHOWNOACTIVATE); ShowWindow(metricsWindow,SW_SHOWNOACTIVATE);
    return true;
}
void StopMetrics() {
    if(host) KillTimer(host,MetricsTimer);
    metricSampler.Stop();
    if(codexLightIcon) { DestroyIcon(codexLightIcon); codexLightIcon=nullptr; }
    for(auto& icon:quotaIcons) if(icon) { DestroyIcon(icon); icon=nullptr; }
    if(metricsWindow) DestroyWindow(metricsWindow); metricsWindow=nullptr;
    if(metricDC) DeleteDC(metricDC); if(metricBitmap) DeleteObject(metricBitmap); if(metricFont) DeleteObject(metricFont);
    metricDC=nullptr; metricBitmap=nullptr; metricFont=nullptr; metricBits=nullptr;
    metricWidth=metricHeight=0; metricPlaced=false; metricTaskbarHandle=nullptr;
    metricTaskbarUnavailableSince=metricTaskbarSmallSince=metricFullscreenSince=metricNoRoomSince=0;
}
void UpdateMetrics() {
    if(!metricsWindow) return;
    if(metricsEnabled) metricSample=metricSampler.Sample();
    if(PositionMetrics()) RenderMetrics();
}
void ConfigureMetrics() {
    StopMetrics(); if((!metricsEnabled && !quota::enabled[0] && !quota::enabled[1]) || !host) return;
    LOGFONTW type{}; type.lfHeight=-Scale(12); type.lfQuality=ANTIALIASED_QUALITY; lstrcpyW(type.lfFaceName,L"Segoe UI"); metricFont=CreateFontIndirectW(&type);
    metricsWindow=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_NOACTIVATE,
        L"TinyLaunchMetrics",L"轻启 · 系统指标",WS_POPUP,0,0,1,1,nullptr,nullptr,app,nullptr);
    if(!metricsWindow) { StopMetrics(); return; }
    for(int i=0;i<2;++i) if(quota::enabled[i]) quotaIcons[i]=LoadQuotaIcon(i);
    if(quotaIcons[0]) codexLightIcon=LoadQuotaIcon(0,true);
    if(metricsEnabled) metricSampler.Start();
    metricSample={};
    MEMORYSTATUSEX memory{sizeof(memory)};
    if(GlobalMemoryStatusEx(&memory)) { metricSample.memory=memory.dwMemoryLoad; metricSample.memoryValid=true; }
    PositionMetrics();
    if(!SetTimer(host,MetricsTimer,1000,nullptr)) StopMetrics();
}
LRESULT CALLBACK HostProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    static const UINT explorerReady=RegisterWindowMessageW(L"TaskbarCreated");
    constexpr UINT screenTimer=810;
    if(msg==WM_TIMER && wp==updates::tick) {
        SetTimer(h,updates::tick,6*60*60*1000,nullptr);
        updates::Begin(h,false);
        return 0;
    }
    if(msg==WM_TIMER && wp==updates::poll) {
        updates::Poll(h,settings,settings || panelInteraction || (panel && IsWindowVisible(panel)),ExePath(),CommitSettings);
        return 0;
    }
    if(msg==WM_DISPLAYCHANGE || (msg==WM_DEVICECHANGE && wp==7) || (explorerReady && msg==explorerReady)) {
        SetTimer(h,screenTimer,1200,nullptr);
        return DefWindowProcW(h,msg,wp,lp);
    }
    if(msg==WM_TIMER && wp==screenTimer) {
        KillTimer(h,screenTimer);
        if(gifwall::separate || gifwall::enabled) gifwall::Apply(h,true);
        return 0;
    }
    switch(msg) {
    case WM_INPUT: {
        RAWINPUT input{}; UINT bytes=sizeof(input);
        if(GetRawInputData((HRAWINPUT)lp,RID_INPUT,&input,&bytes,sizeof(RAWINPUTHEADER))!=(UINT)-1 && input.header.dwType==RIM_TYPEMOUSE) {
            if(input.data.mouse.usButtonFlags&RI_MOUSE_LEFT_BUTTON_DOWN) {
                GetCursorPos(&mouseDown); taskbarDown=TaskbarPoint(mouseDown);
                if(autoHide && !previewMode && !panelInteraction && panel && (IsWindowVisible(panel) || animationActive) && GetAncestor(WindowFromPoint(mouseDown),GA_ROOT)!=panel) HidePanel();
                if(!taskbarDown) doubleClickTracker.armed=false;
            }
            if(input.data.mouse.usButtonFlags&RI_MOUSE_LEFT_BUTTON_UP) {
                POINT p; GetCursorPos(&p);
                if(taskbarDown && abs(p.x-mouseDown.x)<=4 && abs(p.y-mouseDown.y)<=4 && TaskbarPoint(p) && doubleClickTracker.Click(p,(DWORD)GetMessageTime())) QueuePoint(p);
                taskbarDown=false;
            }
        }
        return DefWindowProcW(h,msg,wp,lp);
    }
    case gifwall::Ready: return 0;
    case gifwall::Failed: {
        auto& layers=gifwall::running;
        auto it=std::find_if(layers.begin(),layers.end(),[&](const auto& e){ return e.second->token==wp; });
        if(it==layers.end()) return 0;
        auto id=it->first;
        layers.erase(it);
        if(settings) {
            std::wstring label=L"壁纸";
            for(const auto& s:gifwall::Screens()) if(s.id==id) label=s.label;
            MessageBoxW(settings,(label+L" 播放失败，请检查文件和桌面资源管理器。").c_str(),L"轻启",MB_ICONWARNING);
        }
        return 0;
    }
    case ShowMenuMessage: { POINT p{(LONG)wp,(LONG)lp}; Popup(p); return 0; }
    case WM_TIMER:
        if(wp==AnimationTimer) { TickAnimation(); return 0; }
        if(wp==MetricsTimer) { UpdateMetrics(); return 0; }
        if(wp==MonitorOffTimer) { KillTimer(h,MonitorOffTimer); DefWindowProcW(h,WM_SYSCOMMAND,SC_MONITORPOWER,2); return 0; }
        break;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED: if(themeMode==0) RefreshTheme(); return 0;
    case WM_HOTKEY: { POINT p; GetCursorPos(&p); Popup(p); return 0; }
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY:
        quota::Stop();
        gifwall::Stop();
        InterlockedExchange(&stopping,1); SetEvent(workerEvent);
        StopMetrics();
        KillTimer(h,MonitorOffTimer);
        StopAnimation(); DropCanvas();
        if(settings) DestroyWindow(settings);
        if(panel) DestroyWindow(panel);
        UnregisterHotKey(h,1); PostQuitMessage(0); return 0;
    } return DefWindowProcW(h,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR command,int) {
    if(command && wcscmp(command,L"--install-agy")==0) {
        try { winrt::init_apartment(); return agysetup::Install(); }
        catch(...) { return 10; }
    }
    app=instance; SetProcessDPIAware();
    previewMode=wcsstr(command,L"--preview")!=nullptr;
    bool backgroundLaunch=wcsstr(command,L"--background")!=nullptr;
    HANDLE single=CreateMutexW(nullptr,TRUE,L"Local\\TinyLaunch.SingleInstance");
    if(!single || GetLastError()==ERROR_ALREADY_EXISTS) {
        HWND existing=FindWindowW(L"TinyLaunchHost",nullptr);
        if(existing && !backgroundLaunch) { AllowSetForegroundWindow(ASFW_ANY); POINT p; GetCursorPos(&p); PostMessageW(existing,ShowMenuMessage,p.x,p.y); }
        if(single) CloseHandle(single); return 0;
    }
    struct Apartment { HRESULT result=OleInitialize(nullptr); ~Apartment() { if(SUCCEEDED(result)) OleUninitialize(); } } apartment;
    const auto executable=ExePath();
    bool firstLaunch=firstRun::Needed(command,executable);
    if(firstLaunch) {
        firstRun::Dialog setup{executable,{},{}};
        auto result=DialogBoxParamW(instance,MAKEINTRESOURCEW(600),nullptr,firstRun::Dialog::Proc,(LPARAM)&setup);
        if(result==-1) MessageBoxW(nullptr,L"无法打开首次运行向导。",L"轻启",MB_ICONERROR);
        if(result!=IDOK || !firstRun::Same(executable,setup.target)) {
            ReleaseMutex(single); CloseHandle(single);
            if(result==IDOK && !firstRun::Launch(setup.target)) {
                auto msg=L"程序已复制，但启动失败。请打开：\n"+setup.target.wstring()+L"\nWindows 错误 "+std::to_wstring(GetLastError());
                MessageBoxW(nullptr,msg.c_str(),L"轻启",MB_ICONERROR);
                return 1;
            }
            return result==-1?1:0;
        }
    }
    const auto separator=executable.find_last_of(L"\\/");
    if(separator==std::wstring::npos) return 1;
    configPath=executable.substr(0,separator+1)+L"config.ini";
    if(GetFileAttributesW(configPath.c_str())==INVALID_FILE_ATTRIBUTES) {
        wchar_t base[MAX_PATH];
        if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,base))) {
            std::wstring folder=std::wstring(base)+L"\\TinyLaunch";
            const auto legacy=folder+L"\\config.ini";
            if(GetFileAttributesW(legacy.c_str())!=INVALID_FILE_ATTRIBUTES) {
                if(!CopyFileW(legacy.c_str(),configPath.c_str(),TRUE)) configPath=legacy;
            }
        }
    }
    Load(); SeedSystemTools(); SeedAdvancedNetwork();
    if(LegacyStartupEnabled() || (startup::Enabled() && !startup::EnabledForPath(ExePath()))) SetStartup(true);
    LOGFONTW lf{}; lf.lfHeight=-Scale(13); lstrcpyW(lf.lfFaceName,L"Microsoft YaHei UI"); font=CreateFontIndirectW(&lf);
    lf.lfHeight=-Scale(16); lstrcpyW(lf.lfFaceName,L"Segoe MDL2 Assets"); iconFont=CreateFontIndirectW(&lf);
    RefreshTheme();
    INITCOMMONCONTROLSEX common{sizeof(common),ICC_BAR_CLASSES}; InitCommonControlsEx(&common);
    WNDCLASSW wc{}; wc.hInstance=app; wc.lpfnWndProc=HostProc; wc.lpszClassName=L"TinyLaunchHost";
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW); wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION); wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);
    RegisterClassW(&wc); wc.lpfnWndProc=SettingsProc; wc.hbrBackground=nullptr; wc.lpszClassName=L"TinyLaunchSettings"; RegisterClassW(&wc);
    wc.lpfnWndProc=PanelProc; wc.lpszClassName=L"TinyLaunchPanel"; wc.style=CS_DROPSHADOW; RegisterClassW(&wc);
    wc.lpfnWndProc=CategoryProc; wc.lpszClassName=L"TinyLaunchCategory"; wc.style=0; RegisterClassW(&wc);
    wc.lpfnWndProc=MetricsProc; wc.lpszClassName=L"TinyLaunchMetrics"; RegisterClassW(&wc);
    workerEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    host=CreateWindowExW(WS_EX_TOOLWINDOW,L"TinyLaunchHost",L"轻启",WS_POPUP,0,0,0,0,nullptr,nullptr,app,nullptr);
    RAWINPUTDEVICE device{0x01,0x02,RIDEV_INPUTSINK,host};
    if(!host || !workerEvent || !RegisterRawInputDevices(&device,1,sizeof(device))) {
        MessageBoxW(nullptr,L"鼠标事件注册失败，轻启无法启动。",L"轻启",MB_ICONERROR); return 1;
    }
    RegisterHotKey(host,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,'Q');
    ConfigureMetrics(); quota::Start();
    gifwall::Apply(host);
    updates::Acknowledge(command);
    if(!previewMode) SetTimer(host,updates::tick,20000,nullptr);
    if(wcsstr(command,L"--settings")) OpenSettings();
    else if(firstLaunch || wcsstr(command,L"--show")) { POINT p; GetCursorPos(&p); Popup(p); }
    MSG message;
    while(GetMessageW(&message,nullptr,0,0)>0) {
        if(settings && IsDialogMessageW(settings,&message)) continue;
        if(panel && IsWindowVisible(panel) && message.message==WM_KEYDOWN && message.wParam==VK_ESCAPE) { HidePanel(); continue; }
        TranslateMessage(&message); DispatchMessageW(&message);
    }
    // UI Automation calls can block inside Explorer; never hold application exit hostage.
    if(workerThread && WaitForSingleObject(workerThread,1500)==WAIT_OBJECT_0) CloseHandle(workerThread);
    for(HICON icon:icons) if(icon) DestroyIcon(icon);
    for(HICON icon:spaceIcons) if(icon) DestroyIcon(icon);
    DeleteObject(font); DeleteObject(iconFont); if(tileGlyphFont) DeleteObject(tileGlyphFont);
    DeleteObject(darkBrush); DeleteObject(inputBrush);
    ReleaseMutex(single); CloseHandle(single);
    if(!updates::restartTag.empty()) updates::Restart(executable,updates::restartTag);
    return 0;
}
