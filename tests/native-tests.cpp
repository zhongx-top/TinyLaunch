#include "../src/main.cpp"
#include <iostream>
#include "slideshow-tests.h"
#include "gif-tests.h"
volatile LONG menuSeen=0;
volatile LONG hideSeen=0;
volatile LONG animationClean=0;
volatile LONG zoomSeen=0;
volatile LONG bufferSeen=0;
volatile LONG reopenSeen=0;
volatile LONG resizeSeen=0;
volatile LONG motionFrames=0;
volatile LONG cancelSeen=0;
volatile LONG newFeaturesSeen=0;
volatile LONG firstClickSeen=0;
volatile LONG dragReorderSeen=0;
volatile LONG categoryDragSeen=0;
volatile LONG spacePanelSeen=0;
volatile LONG monitorSeen=0;
volatile LONG monitorHideEvents=0;
volatile LONG monitorRepositionSeen=0;
LRESULT CALLBACK TestMetricsProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_SHOWWINDOW && !wp) InterlockedIncrement(&monitorHideEvents);
    return MetricsProc(h,msg,wp,lp);
}
std::wstring testDropPath;
POINT testBlank{};
DWORD testUiThread;
LRESULT CALLBACK TestPanelProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_WINDOWPOSCHANGED && animationActive) InterlockedIncrement(&motionFrames);
    if(msg==WM_APP+100) {
        doubleClickLaunch=true; iconClickTracker.armed=false; iconClickId=0;
        for(const auto& entry:entries) if(entry.id>=3000) {
            LPARAM point=MAKELPARAM((entry.rect.left+entry.rect.right)/2,(entry.rect.top+entry.rect.bottom)/2);
            SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,point); SendMessageW(h,WM_LBUTTONUP,0,point);
            RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
            if(IsWindowVisible(h) && !animationActive && iconClickTracker.armed) InterlockedExchange(&firstClickSeen,1);
            iconClickTracker.armed=false; iconClickId=0; break;
        }
        int before=iconSize;
        SendMessageW(h,WM_MOUSEWHEEL,MAKEWPARAM(MK_CONTROL,WHEEL_DELTA),0);
        if(iconSize==before+4) InterlockedExchange(&zoomSeen,1);
        SendMessageW(h,WM_MOUSEWHEEL,MAKEWPARAM(MK_CONTROL,-WHEEL_DELTA),0);
        SendMessageW(h,WM_MOUSEMOVE,0,MAKELPARAM(Scale(20),Scale(65)));
        if(hoveredId==2000 && GetDlgItem(h,2000)==nullptr && GetDlgItem(h,3000)==nullptr) InterlockedExchange(&bufferSeen,1);
        RECT beforeRect; GetWindowRect(h,&beforeRect);
        int width=beforeRect.right-beforeRect.left,height=beforeRect.bottom-beforeRect.top;
        SetWindowPos(h,nullptr,0,0,width+42,height+23,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        if(canvasWidth==width+42 && canvasHeight==height+23 && canvasBits &&
            (canvasBits[(canvasHeight/2)*canvasWidth+canvasWidth/2]>>24)==255 && canvasBits[0]==0)
            InterlockedExchange(&resizeSeen,1);
        SetWindowPos(h,nullptr,0,0,width,height,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_NOERASE);
        autoHide=false; SendMessageW(h,WM_ACTIVATE,WA_INACTIVE,0);
        bool featuresOk=IsWindowVisible(h) && !animationActive; autoHide=true;
        backgroundTransparency=40; PresentPanel();
        featuresOk=featuresOk && (canvasBits[(canvasHeight/2)*canvasWidth+canvasWidth-20]>>24)==153;
        backgroundTransparency=0; themeMode=2; RefreshTheme(); PresentPanel();
        featuresOk=featuresOk && !darkTheme && (canvasBits[(canvasHeight/2)*canvasWidth+canvasWidth-20]&0xFFFFFF)==ColorPixel(colors.background);
        themeMode=1; RefreshTheme(); PresentPanel();
        size_t bytes=sizeof(DROPFILES)+(testDropPath.size()+2)*sizeof(wchar_t);
        HGLOBAL handle=GlobalAlloc(GHND,bytes); auto drop=(DROPFILES*)GlobalLock(handle);
        drop->pFiles=sizeof(DROPFILES); drop->fWide=TRUE;
        memcpy((BYTE*)drop+sizeof(DROPFILES),testDropPath.c_str(),(testDropPath.size()+1)*sizeof(wchar_t)); GlobalUnlock(handle);
        size_t beforeDrop=items.size(); SendMessageW(h,WM_DROPFILES,(WPARAM)handle,0);
        featuresOk=featuresOk && items.size()==beforeDrop+1 && items.back().target==testDropPath && icons.size()==items.size();
        if(entries.size()>=2) {
            RECT first{},second{}; bool foundFirst=false,foundSecond=false;
            for(const auto& entry:entries) {
                if(entry.id==3000) { first=entry.rect; foundFirst=true; }
                if(entry.id==3001) { second=entry.rect; foundSecond=true; }
            }
            if(foundFirst && foundSecond) {
                LPARAM start=MAKELPARAM((first.left+first.right)/2,(first.top+first.bottom)/2);
                LPARAM finish=MAKELPARAM((second.left+second.right)/2,(second.top+second.bottom)/2);
                SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,start);
                SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,finish);
                SendMessageW(h,WM_LBUTTONUP,0,finish);
                if(items.size()==beforeDrop+1 && items.front().target==testDropPath && IsWindowVisible(h))
                    InterlockedExchange(&dragReorderSeen,1);
            }
        }
        focusedId=3000;
        SendMessageW(h,WM_KEYDOWN,VK_DELETE,1L<<30);
        featuresOk=featuresOk && items.size()==beforeDrop+1;
        SendMessageW(h,WM_KEYDOWN,VK_DELETE,1);
        featuresOk=featuresOk && items.size()==beforeDrop && focusedId==0 &&
            GetFileAttributesW(testDropPath.c_str())!=INVALID_FILE_ATTRIBUTES;
        if(groups.size()<2) { groups.push_back(L"拖动测试分类"); Save(); RebuildPanel(); }
        RECT firstGroup{},secondGroup{}; bool foundFirstGroup=false,foundSecondGroup=false;
        for(const auto& entry:entries) {
            if(entry.id==2000) { firstGroup=entry.rect; foundFirstGroup=true; }
            if(entry.id==2001) { secondGroup=entry.rect; foundSecondGroup=true; }
        }
        if(foundFirstGroup && foundSecondGroup) {
            auto firstName=groups[0],secondName=groups[1];
            LPARAM start=MAKELPARAM((firstGroup.left+firstGroup.right)/2,(firstGroup.top+firstGroup.bottom)/2);
            LPARAM finish=MAKELPARAM((secondGroup.left+secondGroup.right)/2,(secondGroup.top+secondGroup.bottom)/2);
            SendMessageW(h,WM_LBUTTONDOWN,MK_LBUTTON,start);
            SendMessageW(h,WM_MOUSEMOVE,MK_LBUTTON,finish);
            SendMessageW(h,WM_LBUTTONUP,0,finish);
            if(groups[0]==secondName && groups[1]==firstName && IsWindowVisible(h))
                InterlockedExchange(&categoryDragSeen,1);
        }
        size_t launcherCount=items.size();
        bool spacePanelOk=SetSpaceMapping(testDropPath) && ModifySpaceName(2,-1,L"界面测试目录") && ModifySpaceName(1,-1,L"界面测试.txt");
        ActivateEntry(1999); groupScroll=999; RebuildPanel();
        spacePanelOk=spacePanelOk && spaceActive && entries.front().id==1999 && spaceIcons.size()==spaceFiles.size() && items.size()==launcherCount;
        int directoryIndex=-1;
        for(size_t i=0;i<spaceFiles.size();++i) if(spaceFiles[i].item.name==L"界面测试目录") directoryIndex=(int)i;
        if(directoryIndex>=0) {
            ActivateEntry(4000+directoryIndex);
            spacePanelOk=spacePanelOk && spaceDirectory==JoinPath(testDropPath,L"界面测试目录") && spaceFiles[0].parent;
            ActivateEntry(4000); spacePanelOk=spacePanelOk && spaceDirectory==testDropPath;
        } else spacePanelOk=false;
        ActivateEntry(2000); spacePanelOk=spacePanelOk && !spaceActive;
        SetSpaceMapping(L""); groupScroll=0; RebuildPanel();
        DeleteFileW(JoinPath(testDropPath,L"界面测试.txt").c_str()); RemoveDirectoryW(JoinPath(testDropPath,L"界面测试目录").c_str());
        if(spacePanelOk) InterlockedExchange(&spacePanelSeen,1);
        quota::enabled[0]=quota::enabled[1]=false; metricsEnabled=true; ConfigureMetrics();
        bool monitorOk=metricsWindow && metricDC && metricFont && metricPlaced;
        if(monitorOk) {
            SIZE leftText{},rateText{},gpuText{};
            const wchar_t* longestLeft=L"M: 100%";
            const wchar_t* longestRate=L"↓ 1024M/s";
            const wchar_t* longestGpu=L"GPU: 100%";
            GetTextExtentPoint32W(metricDC,longestLeft,(int)wcslen(longestLeft),&leftText);
            GetTextExtentPoint32W(metricDC,longestRate,(int)wcslen(longestRate),&rateText);
            GetTextExtentPoint32W(metricDC,longestGpu,(int)wcslen(longestGpu),&gpuText);
            monitorOk=leftText.cx<=Scale(52) && metricWidth==Scale(148) &&
                metricWidth-Scale(1)-std::max(rateText.cx,gpuText.cx)>=Scale(34)+leftText.cx+Scale(6);
            POINT point{(metricPosition.left+metricPosition.right)/2,(metricPosition.top+metricPosition.bottom)/2};
            monitorOk=monitorOk && TaskbarPoint(point) && GetForegroundWindow()!=metricsWindow;
            bool ink=false,transparent=false;
            for(int i=0;i<metricWidth*metricHeight;++i) { if(metricBits[i]>>24) ink=true; else transparent=true; }
            monitorOk=monitorOk && ink && transparent;
            InterlockedExchange(&monitorHideEvents,0);
            --metricTray.left; // Exercise geometry changes while the monitor is visible.
            bool positioned=PositionMetrics();
            IUIAutomation* automation=nullptr; int edge=metricTaskbar.right; std::vector<RECT> occupied;
            bool close=false;
            if(SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation)))) {
                close=TaskbarButtons(automation,metricTaskbarHandle,metricTaskbar,metricTray,occupied,edge) && edge-metricPosition.right==Scale(3);
                automation->Release();
            }
            if(positioned && close && IsWindowVisible(metricsWindow) && monitorHideEvents==0) InterlockedExchange(&monitorRepositionSeen,1);
        }
        quota::enabled[0]=quota::enabled[1]=true;
        ConfigureMetrics();
        monitorOk=monitorOk && metricPlaced && metricWidth==Scale(224);
        metricsEnabled=false; ConfigureMetrics();
        monitorOk=monitorOk && metricPlaced && metricWidth==Scale(72);
        quota::enabled[0]=quota::enabled[1]=false; ConfigureMetrics();
        monitorOk=monitorOk && !metricsWindow && !metricDC && !metricFont && !metricBitmap;
        if(monitorOk) InterlockedExchange(&monitorSeen,1);
        HWND compact=CreateWindowExW(0,L"TinyLaunchSettings",L"Settings test",WS_OVERLAPPED,0,0,Scale(396),Scale(633),nullptr,nullptr,app,nullptr);
        featuresOk=featuresOk && compact && GetDlgItem(compact,137) && GetDlgItem(compact,138) && GetDlgItem(compact,107) && GetDlgItem(compact,109) && GetDlgItem(compact,120) && GetDlgItem(compact,122) &&
            GetDlgItem(compact,124) && GetDlgItem(compact,125) && GetDlgItem(compact,126) && GetDlgItem(compact,136) && !GetDlgItem(compact,127) && !GetDlgItem(compact,128) && !GetDlgItem(compact,129) && !GetDlgItem(compact,130) && !GetDlgItem(compact,100) && SendMessageW(GetDlgItem(compact,121),CB_GETCOUNT,0,0)==3 && SendMessageW(GetDlgItem(compact,123),CB_GETCOUNT,0,0)==2;
        if(compact) {
            for(int i=0;i<2;++i) {
                HWND combo=GetDlgItem(compact,134+i);
                featuresOk=featuresOk && GetDlgItem(compact,132+i) && combo && SendMessageW(combo,CB_GETCOUNT,0,0)==2 && !IsWindowEnabled(combo);
            }
            DestroyWindow(compact);
        }
        if(featuresOk) InterlockedExchange(&newFeaturesSeen,1);
        return 0;
    }
    return PanelProc(h,msg,wp,lp);
}
DWORD WINAPI MenuObserver(void*) {
    for(int i=0;i<60;++i) {
        if(panel && IsWindowVisible(panel) && !animationActive) {
            InterlockedExchange(&menuSeen,1);
            SendMessageW(panel,WM_APP+100,0,0);
            PostMessageW(panel,WM_ACTIVATE,WA_INACTIVE,0);
            Sleep(350);
            if(!IsWindowVisible(panel)) InterlockedExchange(&hideSeen,1);
            if(!animationActive && !animationSourceDC && !animationFrameDC && !animationSourceBitmap && !animationFrameBitmap) InterlockedExchange(&animationClean,1);
            bool repeatsOk=true;
            int width=panelWidth,height=panelHeight;
            for(int cycle=0;cycle<3;++cycle) {
                SendMessageW(host,ShowMenuMessage,testBlank.x,testBlank.y);
                Sleep(350);
                repeatsOk=repeatsOk && IsWindowVisible(panel) && !animationActive;
                SendMessageW(panel,WM_ACTIVATE,WA_INACTIVE,0);
                Sleep(350);
                repeatsOk=repeatsOk && !IsWindowVisible(panel) && !animationActive && !animationSourceDC && !animationFrameDC;
                repeatsOk=repeatsOk && panelWidth==width && panelHeight==height;
            }
            if(repeatsOk) InterlockedExchange(&reopenSeen,1);
            SendMessageW(host,ShowMenuMessage,testBlank.x,testBlank.y);
            Sleep(30);
            SendMessageW(panel,WM_ACTIVATE,WA_INACTIVE,0);
            SendMessageW(host,ShowMenuMessage,testBlank.x,testBlank.y);
            Sleep(350);
            bool cancelOk=IsWindowVisible(panel) && !animationActive && panelWidth==width && panelHeight==height;
            SendMessageW(panel,WM_ACTIVATE,WA_INACTIVE,0);
            Sleep(350);
            if(cancelOk && !IsWindowVisible(panel) && !animationActive && !animationSourceDC && !animationFrameDC)
                InterlockedExchange(&cancelSeen,1);
            break;
        }
        Sleep(50);
    }
    PostMessageW(host,WM_CLOSE,0,0); return 0;
}
bool TestInstallWizard() {
    using namespace firstRun;
    path root=path(testDropPath)/L"安装测试";
    auto exe=Destination(root),link=root/L"轻启.lnk",ini=exe.parent_path()/L"config.ini";
    if(Destination(L"D:\\")!=L"D:\\TinyLaunch\\TinyLaunch.exe" || !Needed(L"",exe) ||
       Needed(L"--background",exe) || Needed(L"--show",exe) || Needed(L"--install-agy",exe) ||
       Needed(L"--background --updated 123 v1.1.2",exe) || Needed(L"--background --rollback v1.1.2",exe)) return false;
    Dialog wizard{ExePath(),{},{}};
    HWND h=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(600),nullptr,Dialog::Proc,(LPARAM)&wizard);
    if(!h) return false;
    bool ok=!wizard.destinations.empty() && GetDlgItem(h,604) && GetDlgItem(h,603);
    for(int i=0;i<(int)wizard.destinations.size();++i) {
        SendDlgItemMessageW(h,601,CB_SETCURSEL,i,0);
        SendMessageW(h,WM_COMMAND,MAKEWPARAM(601,CBN_SELCHANGE),0);
        ok=ok && wizard.target==wizard.destinations[i] && Text(GetDlgItem(h,602))==wizard.target.parent_path().wstring();
    }
    DestroyWindow(h);
    if(Prepare(ExePath(),exe)!=ERROR_SUCCESS) return false;
    ok=ok && quota::File(exe.wstring()) && Prepare(exe,exe)==0 && Shortcut(exe,link) && !Shortcut(exe,link);
    Item item{L"轻启",link.wstring()};
    ok=ok && ResolveLaunchLink(item) && Same(item.target,exe) && item.args==L"--show";
    ok=ok && WritePrivateProfileStringW(L"General",L"AutoUpdate",L"0",ini.c_str()) &&
        !Needed(L"",exe) && Prepare(ExePath(),exe)!=0 && GetPrivateProfileIntW(L"General",L"AutoUpdate",1,ini.c_str())==0;
    DeleteFileW(link.c_str()); DeleteFileW(ini.c_str()); DeleteFileW(exe.c_str());
    RemoveDirectoryW(exe.parent_path().c_str()); RemoveDirectoryW(root.c_str());
    return ok;
}
bool TestSlideshow() {
    using Microsoft::WRL::ComPtr;
    auto folder=JoinPath(testDropPath,L"轮播 测试");
    if(!CreateDirectoryW(folder.c_str(),nullptr)) return false;
    auto first=JoinPath(folder,L"春天.BMP"),second=JoinPath(folder,L"夏天.bmp");
    BITMAPFILEHEADER header{0x4d42,58,0,0,54};
    BITMAPINFOHEADER info{40,1,1,1,24,BI_RGB,4,0,0,0,0};
    DWORD written=0,pixel=0xff00;
    HANDLE file=CreateFileW(first.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE) {
        WriteFile(file,&header,sizeof(header),&written,nullptr);
        WriteFile(file,&info,sizeof(info),&written,nullptr);
        WriteFile(file,&pixel,sizeof(pixel),&written,nullptr);
        CloseHandle(file);
    }
    ComPtr<IShellItemArray> collection;
    DWORD count=0;
    bool valid=!slideshow::HasPictures(folder) && CopyFileW(first.c_str(),second.c_str(),TRUE) &&
        slideshow::HasPictures(folder) && slideshow::FolderItems(folder,&collection) &&
        SUCCEEDED(collection->GetCount(&count)) && count==1;
    valid=valid && TestSlideActions(folder,first,second);
    gifwall::Decoder still;
    valid=valid && still.Picture(first) && still.canvas.size()==1 && (still.canvas[0]&0xffffff)==0xff00 &&
        gifwall::Pictures(folder).size()==2 && !still.Picture(folder+L".gif");
    gifwall::ScreenDialog editor;
    HWND screenUi=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(500),nullptr,
        gifwall::ScreenDialog::Proc,(LPARAM)&editor);
    valid=valid && screenUi && !editor.screens.empty() && editor.screens.front().primary &&
        SendDlgItemMessageW(screenUi,503,CB_GETCOUNT,0,0)==4 && !IsWindowEnabled(GetDlgItem(screenUi,506));
    if(screenUi && !editor.screens.empty()) {
        auto select=[&](int id,int index) {
            SendDlgItemMessageW(screenUi,id,CB_SETCURSEL,index,0);
            SendMessageW(screenUi,WM_COMMAND,MAKEWPARAM(id,CBN_SELCHANGE),0);
        };
        auto shown=[&](int id){return (GetWindowLongW(GetDlgItem(screenUi,id),GWL_STYLE)&WS_VISIBLE)!=0;};
        select(501,0);
        valid=valid && shown(510) && !shown(515) && !shown(502) && editor.Validate(screenUi);
        select(501,1);
        valid=valid && !shown(510) && shown(515) && !shown(502);
        select(501,2);
        valid=valid && !shown(510) && !shown(515) && shown(502);
        select(503,3); select(506,4);
        editor.Current().path=folder;
        valid=valid && IsWindowEnabled(GetDlgItem(screenUi,506)) && editor.display==gifwall::ScreenDialog::Individual;
        if(editor.screens.size()>1) {
            select(502,1); select(503,2); editor.Current().path=second;
            valid=valid && !IsWindowEnabled(GetDlgItem(screenUi,507));
            select(502,0);
            valid=valid && editor.Current().path==folder && editor.Current().minutes==30 &&
                SendDlgItemMessageW(screenUi,503,CB_GETCURSEL,0,0)==3;
        }
        valid=valid && editor.Validate(screenUi);
        std::wcout << L"Independent desktop wallpaper modes / live monitor count=" << editor.screens.size()
                   << (valid?L" PASS":L" FAIL") << std::endl;
        DestroyWindow(screenUi);
    }
    DeleteFileW(first.c_str()); DeleteFileW(second.c_str()); RemoveDirectoryW(folder.c_str());
    // Read Windows settings and build the dialog without applying any changes.
    ComPtr<IDesktopWallpaper> desktop;
    if(FAILED(CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop)))) return false;
    slideshow::Dialog dialog{desktop.Get(),{}};
    HWND window=CreateDialogParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SLIDESHOW),nullptr,slideshow::Dialog::Proc,(LPARAM)&dialog);
    if(!window) return false;
    valid=valid && GetDlgItem(window,IDC_SLIDE_BROWSE) && GetDlgItem(window,IDC_SLIDE_SHUFFLE) &&
        SendDlgItemMessageW(window,IDC_SLIDE_INTERVAL,CB_GETCOUNT,0,0)==6 &&
        !!IsWindowEnabled(GetDlgItem(window,IDC_SLIDE_STOP))==slideshow::Active(desktop.Get());
    DestroyWindow(window);
    return valid;
}
int wmain() {
    SetProcessDPIAware();
    wchar_t temp[MAX_PATH]; GetTempPathW(MAX_PATH,temp);
    configPath=std::wstring(temp)+L"TinyLaunch-test-"+std::to_wstring(GetCurrentProcessId())+L".ini";
    autoHide=false; backgroundTransparency=40; themeMode=2; doubleClickLaunch=false; metricsEnabled=false;
    items={{L"中文 & 项目",L"C:\\Program Files\\demo.exe",L"\"C:\\含 空格\\file.txt\"",L"C:\\含 空格",L"开发工具",L"shell32.dll,15"},{L"网址",L"https://example.com",L"",L"",L"常用",L""}};
    bool defaultsGif=!gifwall::enabled && gifwall::file.empty();
    gifwall::enabled=true; gifwall::file=L"D:\\高清 图.gif";
    quota::fiveHour[0]=false; quota::fiveHour[1]=true;
    gifwall::separate=true;
    gifwall::profiles={{L"\\\\?\\DISPLAY#A",{gifwall::Mode::Gif,gifwall::file}},
                       {L"\\\\?\\DISPLAY#B",{gifwall::Mode::Folder,L"D:\\轮播 目录",30,true}},
                       {L"Offline",{gifwall::Mode::Picture,L"D:\\海景.jpg"}}};
    updates::enabled=false;
    auto savedDisplays=gifwall::profiles;
    auto expected=items;
    if(!Save()) return 1;
    gifwall::enabled=false; gifwall::file.clear();
    gifwall::separate=false; gifwall::profiles.clear();
    updates::enabled=true;
    quota::fiveHour[0]=true; quota::fiveHour[1]=false;
    items.clear(); Load();
    bool configDisplays=!updates::enabled && gifwall::separate && gifwall::profiles==savedDisplays;
    gifwall::separate=false; gifwall::profiles.clear();
    bool gifConfig=configDisplays && defaultsGif && gifwall::enabled && gifwall::file==L"D:\\高清 图.gif";
    gifwall::enabled=false; gifwall::file.clear();
    bool ok=gifConfig && !quota::fiveHour[0] && quota::fiveHour[1] && items.size()==expected.size() && !autoHide && backgroundTransparency==40 && themeMode==2 && !doubleClickLaunch && !metricsEnabled;
    for(size_t i=0;ok && i<items.size();++i) ok=items[i].name==expected[i].name && items[i].target==expected[i].target && items[i].args==expected[i].args && items[i].dir==expected[i].dir && items[i].group==expected[i].group && items[i].icon==expected[i].icon;
    items.clear(); ok=Save() && ok; Load(); ok=items.empty() && ok;
    std::wcout << L"Config Unicode / quoted arguments / empty list: " << (ok?L"PASS":L"FAIL") << L"\n";
    WritePrivateProfileStringW(L"General",L"DoubleClickLaunch",nullptr,configPath.c_str()); Load();
    bool launchOk=doubleClickLaunch && !ShouldActivateClick(3000,{100,100},100) && ShouldActivateClick(3000,{100,100},110);
    launchOk=launchOk && !ShouldActivateClick(3000,{100,100},120) && !ShouldActivateClick(3001,{100,100},130);
    launchOk=launchOk && !ShouldActivateClick(3001,{100,100},140+GetDoubleClickTime()) && ShouldActivateClick(2000,{20,20},150);
    launchOk=launchOk && !ShouldActivateClick(3000,{100,100},160) && !ShouldActivateClick(3000,{300,300},170);
    doubleClickLaunch=false; launchOk=launchOk && ShouldActivateClick(3000,{100,100},180) && ShouldActivateClick(1001,{20,20},190);
    doubleClickLaunch=true; iconClickTracker.armed=false; iconClickId=0;
    std::wcout << L"Default double click / single-click option / same icon / system timing / category and settings single click: " << (launchOk?L"PASS":L"FAIL") << L"\n";
    groups={L"常用"}; activeGroup=0;
    bool groupOk=UpdateGroup(-1,L"空分类"); groups.clear(); Load();
    groupOk=groupOk && std::find(groups.begin(),groups.end(),L"空分类")!=groups.end();
    int index=(int)(std::find(groups.begin(),groups.end(),L"空分类")-groups.begin());
    items={{L"Test",L"notepad.exe",L"",L"",L"空分类",L""}};
    groupOk=UpdateGroup(index,L"重命名") && items[0].group==L"重命名" && !UpdateGroup(-1,L"重命名") && groupOk;
    groupOk=DeleteGroup(index) && items.size()==1 && items[0].group==L"未分类" && groupOk;
    groups.clear(); Load();
    groupOk=groupOk && std::find(groups.begin(),groups.end(),L"重命名")==groups.end() && items[0].group==L"未分类";
    groups={L"常用"}; items.clear(); activeGroup=0;
    std::wcout << L"Empty category persistence / rename / duplicate validation / safe category deletion: " << (groupOk?L"PASS":L"FAIL") << L"\n";
    testDropPath=std::wstring(temp)+L"TinyLaunch-drop-test-"+std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(testDropPath.c_str(),nullptr);
    auto executable=testDropPath+L"\\中文软件.exe", shortcut=testDropPath+L"\\快捷方式.lnk";
    for(const auto& path:{executable,shortcut}) { HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr); if(file!=INVALID_HANDLE_VALUE) CloseHandle(file); }
    if(FAILED(OleInitialize(nullptr))) return 3;
    {
        Microsoft::WRL::ComPtr<IShellLinkW> link;
        Microsoft::WRL::ComPtr<IPersistFile> file;
        if(FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))) ||
           FAILED(link->SetPath(executable.c_str())) || FAILED(link->SetArguments(L"--profile \"测试 1\"")) ||
           FAILED(link->SetWorkingDirectory(testDropPath.c_str())) || FAILED(link->SetIconLocation(executable.c_str(),2)) ||
           FAILED(link.As(&file)) || FAILED(file->Save(shortcut.c_str(),TRUE))) return 4;
    }
    HGLOBAL copiedHandle=PathDropHandle(shortcut);
    bool clipboardFormatOk=copiedHandle && PathsFromDrop((HDROP)copiedHandle)==std::vector<std::wstring>{shortcut};
    if(copiedHandle) GlobalFree(copiedHandle);
    std::wcout << L"Clipboard shortcut path format: " << (clipboardFormatOk?L"PASS":L"FAIL") << L"\n";
    ok=ok && clipboardFormatOk;
    groups={L"常用",L"拖入分类"}; activeGroup=1; items.clear();
    auto dropped=AddDroppedPaths({testDropPath,executable,shortcut,testDropPath,testDropPath+L"\\missing"});
    bool dropOk=dropped.saved && dropped.added==3 && dropped.duplicate==1 && dropped.invalid==1 && items[0].target==testDropPath &&
        items[1].name==L"中文软件" && items[2].name==L"快捷方式" && items[0].group==L"拖入分类";
    dropOk=dropOk && AddDroppedPaths({shortcut}).duplicate==1 && DeleteFileW(shortcut.c_str());
    OleUninitialize();
    items.clear(); Load(); dropOk=dropOk && items.size()==3 && items[0].target==testDropPath && items[2].target==executable &&
        items[2].args==L"--profile \"测试 1\"" && items[2].dir==testDropPath && items[2].icon==executable+L",2";
    if(items.size()!=3) return 5;
    entries={{3002,{},L"快捷方式"}};
    dropOk=dropOk && CanRemoveShortcut(3002) && !CanRemoveShortcut(3000) && !CanRemoveShortcut(2000);
    spaceActive=true; dropOk=dropOk && !CanRemoveShortcut(3002); spaceActive=false; entries.clear();
    auto original=items[0];
    bool renameOk=UpdateItemName(0,L"  文件夹快捷入口  ") && items[0].name==L"文件夹快捷入口" &&
        items[0].target==original.target && items[0].args==original.args && items[0].dir==original.dir && items[0].group==original.group &&
        GetFileAttributesW(testDropPath.c_str())!=INVALID_FILE_ATTRIBUTES && !UpdateItemName(0,L"  ") && !UpdateItemName(-1,L"无效");
    items.clear(); Load(); renameOk=renameOk && items[0].name==L"文件夹快捷入口";
    auto savedConfig=configPath; configPath=testDropPath+L"\\missing\\config.ini";
    renameOk=renameOk && !UpdateItemName(0,L"不应保存") && items[0].name==L"文件夹快捷入口"; configPath=savedConfig;
    auto shortcuts=items;
    bool removeOk=RemoveShortcut(0) && items.size()==shortcuts.size()-1 && GetFileAttributesW(testDropPath.c_str())!=INVALID_FILE_ATTRIBUTES;
    items.clear(); Load(); removeOk=removeOk && items.size()==shortcuts.size()-1;
    configPath=testDropPath+L"\\missing\\config.ini";
    removeOk=removeOk && !RemoveShortcut(0) && items.size()==shortcuts.size()-1; configPath=savedConfig;
    items=shortcuts; Save();
    auto reorderFixture=std::vector<Item>{shortcuts[0],{L"另一分类",shortcut,L"",L"",L"常用",L""},shortcuts[1],shortcuts[2]};
    items=reorderFixture; bool reorderOk=Save() && MoveShortcut(0,3) && items[0].name==L"另一分类" &&
        items[1].target==executable && items[2].target==executable && items[2].args==shortcuts[2].args && items[3].target==testDropPath;
    items.clear(); Load();
    reorderOk=reorderOk && items.size()==4 && items[3].target==testDropPath && MoveShortcut(3,1) &&
        items[1].target==testDropPath && !MoveShortcut(0,1);
    auto beforeFailedMove=items; configPath=testDropPath+L"\\missing\\config.ini";
    reorderOk=reorderOk && !MoveShortcut(1,3) && items[1].target==beforeFailedMove[1].target;
    configPath=savedConfig; items=shortcuts; Save();
    std::wcout << L"Shortcut drag ordering / persistence / rollback: " << (reorderOk?L"PASS":L"FAIL") << L"\n";
    auto originalGroups=groups;
    auto originalItems=items;
    int originalActive=activeGroup;
    items.clear(); groups={L"常用",L"开发工具",L"系统工具"}; activeGroup=1;
    bool categoryOrderOk=Save() && MoveCategory(0,2) &&
        groups==std::vector<std::wstring>({L"开发工具",L"系统工具",L"常用"}) &&
        groups[activeGroup]==L"开发工具" && items.empty();
    groups.clear(); Load();
    categoryOrderOk=categoryOrderOk && groups==std::vector<std::wstring>({L"开发工具",L"系统工具",L"常用"}) &&
        MoveCategory(2,0) && groups==std::vector<std::wstring>({L"常用",L"开发工具",L"系统工具"}) &&
        !MoveCategory(-1,1);
    auto groupsBeforeFailedMove=groups; configPath=testDropPath+L"\\missing\\config.ini";
    categoryOrderOk=categoryOrderOk && !MoveCategory(0,2) && groups==groupsBeforeFailedMove;
    configPath=savedConfig; groups=originalGroups; items=originalItems; activeGroup=originalActive; Save();
    std::wcout << L"Category drag ordering / selected category / persistence / rollback: " << (categoryOrderOk?L"PASS":L"FAIL") << L"\n";
    auto beforeDefaults=items;
    auto groupsBeforeDefaults=groups;
    systemToolsInitialized=false;
    bool defaultsOk=SeedSystemTools() && systemToolsInitialized && items.size()==beforeDefaults.size()+6 &&
        std::find(groups.begin(),groups.end(),L"系统工具")!=groups.end() &&
        SystemActionFor(items[beforeDefaults.size()].target)==SystemAction::Desktop &&
        SystemActionFor(items.back().target)==SystemAction::SignOut;
    items.clear(); groups.clear(); Load();
    defaultsOk=defaultsOk && systemToolsInitialized && items.size()==beforeDefaults.size()+6 && SeedSystemTools();
    int defaultIndex=(int)beforeDefaults.size();
    defaultsOk=defaultsOk && RemoveShortcut(defaultIndex) && items.size()==beforeDefaults.size()+5;
    items.clear(); Load();
    defaultsOk=defaultsOk && SeedSystemTools() && items.size()==beforeDefaults.size()+5;
    configPath=testDropPath+L"\\missing\\config.ini"; items=beforeDefaults; groups=groupsBeforeDefaults; systemToolsInitialized=false;
    defaultsOk=defaultsOk && !SeedSystemTools() && !systemToolsInitialized && items.size()==beforeDefaults.size() && groups==groupsBeforeDefaults;
    configPath=savedConfig; Save();
    std::wcout << L"One-time system tools defaults / no resurrection / rollback: " << (defaultsOk?L"PASS":L"FAIL") << L"\n";
    auto beforeNetworkItems=items; auto beforeNetworkGroups=groups;
    groups.push_back(L"系统工具"); advancedNetworkInitialized=false;
    bool networkOk=Save() && SeedAdvancedNetwork() && advancedNetworkInitialized &&
        items.size()==beforeNetworkItems.size()+1 && items.back().target==L"ms-settings:network-advancedsettings" &&
        BuiltInGlyph({L"关闭屏幕",L"tinylaunch:monitor-off"})!=0 &&
        BuiltInGlyph({L"系统设置",L"ms-settings:"})!=0 && BuiltInGlyph(items.back())!=0;
    items.clear(); groups.clear(); Load();
    networkOk=networkOk && advancedNetworkInitialized && items.size()==beforeNetworkItems.size()+1;
    networkOk=networkOk && RemoveShortcut((int)items.size()-1) && SeedAdvancedNetwork() &&
        items.size()==beforeNetworkItems.size();
    advancedNetworkInitialized=false; configPath=testDropPath+L"\\missing\\config.ini";
    networkOk=networkOk && !SeedAdvancedNetwork() && !advancedNetworkInitialized &&
        items.size()==beforeNetworkItems.size();
    configPath=savedConfig; items=beforeNetworkItems; groups=beforeNetworkGroups; Save();
    std::wcout << L"Advanced network shortcut / built-in glyphs / one-time migration: " << (networkOk?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Shortcut removal / source preservation / persistence / failed-save rollback: " << (removeOk?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Icon display-name edit / Unicode persistence / target preservation / failure rollback: " << (renameOk?L"PASS":L"FAIL") << L"\n";
    DeleteFileW(executable.c_str()); DeleteFileW(shortcut.c_str());
    auto spaceFixture=JoinPath(testDropPath,L"space"),outside=JoinPath(testDropPath,L"outside");
    CreateDirectoryW(spaceFixture.c_str(),nullptr); CreateDirectoryW(outside.c_str(),nullptr);
    bool spaceOk=SetSpaceMapping(spaceFixture) && ReloadSpace() && spaceFiles.empty();
    spaceOk=ModifySpaceName(2,-1,L"中文文件夹") && ModifySpaceName(1,-1,L"记录.txt") &&
        !ModifySpaceName(1,-1,L"记录.txt") && !ModifySpaceName(1,-1,L"..\\escape.txt") && !ModifySpaceName(1,-1,L"CON.txt") && spaceOk;
    ReloadSpace(); int fileIndex=-1;
    for(size_t i=0;i<spaceFiles.size();++i) if(spaceFiles[i].item.name==L"记录.txt") fileIndex=(int)i;
    spaceOk=ModifySpaceName(3,fileIndex,L"新记录.txt") && GetFileAttributesW(JoinPath(spaceFixture,L"新记录.txt").c_str())!=INVALID_FILE_ATTRIBUTES && spaceOk;
    spaceDirectory=JoinPath(spaceFixture,L"中文文件夹");
    spaceOk=ReloadSpace() && !spaceFiles.empty() && spaceFiles[0].parent && !SpaceEntryAllowed(0) && RecycleSpaceEntry(0,nullptr)==E_ACCESSDENIED && spaceOk;
    spaceDirectory=outside;
    spaceOk=!SafeSpaceDirectory(outside) && !ModifySpaceName(1,-1,L"不应创建.txt") && !PathInside(spaceFixture+L"-other",spaceFixture) && spaceOk;
    spaceDirectory=spaceFixture;
    auto sourceFile=JoinPath(outside,L"复制测试.txt");
    HANDLE source=CreateFileW(sourceFile.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(source!=INVALID_HANDLE_VALUE) CloseHandle(source);
    HRESULT apartment=OleInitialize(nullptr);
    bool recycleOk=false,shellActionAvailable=false;
    if(SUCCEEDED(apartment)) {
        bool installOk=TestInstallWizard();
        std::wcout << L"Install wizard / disk / shortcut / update bypass / existing files: " << (installOk?L"PASS":L"FAIL") << L"\n";
        ok=ok && installOk;
        bool gifOk=TestGifWallpaper(testDropPath);
        std::wcout << L"GIF timing / disposal / transparency / loop / desktop layer / cleanup: " << (gifOk?L"PASS":L"FAIL") << L"\n";
        ok=ok && gifOk;
        bool slideshowOk=TestSlideshow();
        std::wcout << L"Wallpaper folder / image count / Shell collection / native dialog / apply / multi-monitor stop: " << (slideshowOk?L"PASS":L"FAIL") << L"\n";
        ok=ok && slideshowOk;
        IShellDispatch* shell=nullptr;
        shellActionAvailable=SUCCEEDED(CoCreateInstance(CLSID_Shell,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&shell)));
        if(shell) shell->Release();
        spaceOk=SUCCEEDED(CopyIntoSpace({sourceFile},nullptr)) && GetFileAttributesW(JoinPath(spaceFixture,L"复制测试.txt").c_str())!=INVALID_FILE_ATTRIBUTES && spaceOk;
        ReloadSpace(); int deletion=-1;
        for(size_t i=0;i<spaceFiles.size();++i) if(spaceFiles[i].item.name==L"复制测试.txt") deletion=(int)i;
        recycleOk=SUCCEEDED(RecycleSpaceEntry(deletion,nullptr)) && GetFileAttributesW(JoinPath(spaceFixture,L"复制测试.txt").c_str())==INVALID_FILE_ATTRIBUTES;
        OleUninitialize();
    }
    Save(); spaceRoot.clear(); Load(); spaceOk=spaceRoot==spaceFixture && spaceOk && recycleOk;
    SetSpaceMapping(L"");
    DeleteFileW(sourceFile.c_str()); RemoveDirectoryW(outside.c_str());
    DeleteFileW(JoinPath(spaceFixture,L"新记录.txt").c_str()); RemoveDirectoryW(JoinPath(spaceFixture,L"中文文件夹").c_str()); RemoveDirectoryW(spaceFixture.c_str());
    std::wcout << L"Temporary-space mapping / create / real rename / scope / copy / recycle / persistence: " << (spaceOk?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Windows Shell desktop action available: " << (shellActionAvailable?L"PASS":L"FAIL") << L"\n";
    groups={L"常用"}; activeGroup=0; items.clear(); autoHide=true; backgroundTransparency=0; themeMode=1;
    std::wcout << L"Dropped folder / executable / shortcut / duplicate / persistence: " << (dropOk?L"PASS":L"FAIL") << L"\n";
    bool metricsOk=std::abs(metrics::CpuPercent(50,70,30)-50)<0.01 && metrics::CpuPercent(100,100,0)==0 && metrics::FormatRate(1024)==L"1.00 KB/s";
    metricsOk=metricsOk && ShellPopup(L"TopLevelWindowForOverflowXamlIsland",false) && ShellPopup(L"XamlExplorerHostIslandWindow",true) && !ShellPopup(L"GameWindow",false) && !ShellPopup(L"CabinetWClass",true);
    ULONGLONG hideSince=0;
    metricsOk=metricsOk && !DelayedMetricHide(true,hideSince,1000) && !DelayedMetricHide(true,hideSince,2999) &&
        DelayedMetricHide(true,hideSince,3000) && !DelayedMetricHide(false,hideSince,3001) && hideSince==0 &&
        !DelayedMetricHide(true,hideSince,3002);
    metrics::Snapshot direction; direction.networkValid=true; direction.upload=2048; direction.download=1024;
    metricsOk=metricsOk && metrics::DominantRate(direction)==L"↑ 2.00 KB/s";
    metricsOk=metricsOk && metrics::CompactRate(direction)==L"↑ 2.00K/s";
    direction.download=4096; metricsOk=metricsOk && metrics::DominantRate(direction)==L"↓ 4.00 KB/s";
    direction.upload=4096; metricsOk=metricsOk && metrics::DominantRate(direction)==L"↓ 4.00 KB/s";
    metrics::NetworkCounters oldNetwork{{1,{1000,2000}}},newNetwork{{1,{3048,4048}},{2,{9999,9999}}};
    auto rate=metrics::NetworkRates(oldNetwork,newNetwork,2); metricsOk=metricsOk && rate.first==1024 && rate.second==1024;
    metricsOk=metricsOk && metrics::BusiestEngine({{L"pid_1_luid_A_eng_0",20},{L"pid_2_luid_A_eng_0",30},{L"pid_3_luid_A_eng_1",80}})==80;
    metrics::Sampler sampler; sampler.Start(); Sleep(1100); auto live= sampler.Sample(); sampler.Stop();
    metricsOk=metricsOk && live.cpuValid && live.networkValid && live.memoryValid && live.cpu>=0 && live.cpu<=100 && live.memory<=100 && (!live.gpuValid || (live.gpu>=0 && live.gpu<=100));
    std::wcout << L"CPU / network deltas / GPU engine aggregation / live sampling: " << (metricsOk?L"PASS":L"FAIL") << L" cpu=" << live.cpu << L" memory=" << live.memory << L" gpu=" << (live.gpuValid?std::to_wstring(live.gpu):L"unavailable") << L"\n";
    DoubleClickTracker clicks;
    bool clickOk=!clicks.Click({100,100},100) && clicks.Click({100,100},110) && !clicks.Click({100,100},120);
    clickOk=clickOk && !clicks.Click({100,100},120+GetDoubleClickTime()+1) && !clicks.Click({200,200},130+GetDoubleClickTime()+1);
    std::wcout << L"Single click ignored / double click accepted / timeout / movement: " << (clickOk?L"PASS":L"FAIL") << L"\n";
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    std::wstring release=L"https://storage.googleapis.com/antigravity-public/antigravity-cli/1.6.5/windows-x64/cli_windows_x64.exe";
    std::wstring digest(128,L'a');
    auto localCli=std::filesystem::path(quota::LocalGoogle());
    bool installOk=localCli.filename()==L"agy.exe" && localCli.parent_path()==std::filesystem::path(ExePath()).parent_path() &&
        agysetup::WritableFolder(localCli.parent_path()) && !quota::TrustedGoogle(ExePath()) && agysetup::ValidRelease(release,digest) && !agysetup::ValidRelease(release,L"bad") &&
        !agysetup::ValidRelease(L"http://storage.googleapis.com/test",digest) &&
        !agysetup::ValidRelease(L"https://example.com/antigravity-public/antigravity-cli/1/windows-x64/cli_windows_x64.exe",digest);
    std::wcout << L"Google installer release validation: " << (installOk?L"PASS":L"FAIL") << std::endl;
    ok=ok && installOk;
    std::vector<std::wstring> candidates={L"blocked.exe",L"backup.exe",L"last.exe"};
    std::wstring selected;
    int attempts=0;
    auto response=quota::LaunchCodex(candidates,selected,[&](const auto& path,DWORD& err){
        ++attempts;
        if(path==L"blocked.exe") err=ERROR_ACCESS_DENIED;
        return err?std::string{}:std::string("ok");
    });
    bool fallbackOk=attempts==2 && response=="ok" && selected==L"backup.exe";
    quota::PreferCodex(candidates,L"BACKUP.EXE");
    fallbackOk=fallbackOk && candidates.front()==selected;
    quota::PreferCodex(candidates,L"removed.exe");
    attempts=0;
    quota::LaunchCodex(candidates,selected,[&](const auto&,DWORD&){++attempts;return std::string{};});
    fallbackOk=fallbackOk && attempts==1 && selected==L"backup.exe";
    quota::LaunchCodex(candidates,selected,[](const auto&,DWORD& err){err=ERROR_ACCESS_DENIED;return std::string{};});
    fallbackOk=fallbackOk && selected.empty() && quota::failure.find(L"错误 5")!=std::wstring::npos &&
        quota::failure.find(L"blocked.exe")!=std::wstring::npos && quota::failure.find(L"last.exe")!=std::wstring::npos;
    std::wcout << L"Codex launch fallback / preference / errors: " << (fallbackOk?L"PASS":L"FAIL") << L"\n";
    ok=ok && fallbackOk;

    auto stable=updates::Latest(winrt::Windows::Data::Json::JsonArray::Parse(LR"([
        {"draft":false,"prerelease":false,"tag_name":"agy-v8.0.0"},
        {"draft":false,"prerelease":true,"tag_name":"v7.0.0"},
        {"draft":true,"prerelease":false,"tag_name":"v6.0.0"},
        {"draft":false,"prerelease":false,"tag_name":"v1.10.0","assets":[{"name":"TinyLaunch.exe","id":11,"state":"uploaded","size":2,"digest":"sha256:9b8db510ef42b8ed54a3712636fda55a4f8cfcd5493e20b74ab00cd4f3979f2d"}]},
        {"draft":false,"prerelease":false,"tag_name":"v1.9.9","assets":[]}
    ])"));
    bool updateOk=stable.tag==L"v1.10.0" && stable.id==11 && updates::Verify(stable,"MZ") &&
        !updates::Verify(stable,"MX") && !updates::Verify(stable,"MZ1") &&
        updates::Parse(L"v1.10.0-beta")==updates::Version{} && updates::Parse(L"v2.0")==updates::Version{};
    stable.digest[8]=L'x';
    updateOk=updateOk && !stable.valid() && !updates::Verify(stable,"MZ");
    std::wcout << L"GitHub stable version / asset / integrity: " << (updateOk?L"PASS":L"FAIL") << L"\n";
    ok=ok && updateOk;
    // A pending automatic update must not interrupt an open settings window.
    auto oldUpdateSetting=updates::enabled;
    updates::enabled=true;
    updates::job=std::make_shared<updates::Job>();
    updates::job->check.bytes="mock";
    updates::job->done=true;
    HWND updateOwner=CreateWindowW(L"STATIC",L"Update test",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!updateOwner) return 7;
    updates::Poll(updateOwner,nullptr,true,L"",CommitSettings);
    bool pending=updates::job!=nullptr;
    updates::enabled=false;
    updates::Poll(updateOwner,nullptr,true,L"",CommitSettings);
    pending=pending && !updates::job && updates::restartTag.empty() && IsWindow(updateOwner);
    DestroyWindow(updateOwner);
    updates::enabled=oldUpdateSetting;
    std::wcout<<L"Background update deferral / disable: "<<(pending?L"PASS":L"FAIL")<<L"\n";
    ok=ok && pending;
    auto cx=quota::Codex(R"({"result":{"rateLimits":{"primary":{"usedPercent":55,"windowDurationMins":10080},"secondary":null}}})");
    auto ag=quota::Google(R"({"command":{"data":{"groups":[{"name":"Gemini Models","buckets":[{"window":"weekly","remaining_fraction":0.87},{"window":"5h","remaining_fraction":0.18}]},{"name":"Claude","buckets":[{"window":"weekly","remaining_fraction":0.50},{"window":"5h","remaining_fraction":0}]}]}}})");
    auto both=quota::Codex(R"({"result":{"rateLimits":{"primary":{"usedPercent":80,"windowDurationMins":300},"secondary":{"usedPercent":5,"windowDurationMins":10080}}}})");
    auto noGemini=quota::Google(R"({"command":{"data":{"groups":[{"name":"Claude","buckets":[{"window":"weekly","remaining_fraction":0.5}]}]}}})");
    auto alternate=quota::Codex(R"({"result":{"rateLimits":null,"rateLimitsByLimitId":{"codex":{"primary":{"windowDurationMins":300,"usedPercent":12}}}}})");
    auto auth=quota::Codex(R"({"error":{"message":"401 unauthorized"}})");
    auto line=R"({"timestamp":"2026-12-29T10:14:57.081Z","type":"event_msg","payload":{"type":"token_count","rate_limits":{"limit_id":"codex","primary":{"used_percent":56,"window_minutes":10080,"resets_at":1799109671},"secondary":{"used_percent":70,"window_minutes":300,"resets_at":1}}}})";
    auto now=quota::IsoTime(L"2026-12-29T10:15:00Z");
    time_t latest=0,empty=0;
    auto snapshot=quota::SnapshotLine(line,now,latest);
    bool quotaOk=alternate.byPeriod[1]==88 && auth.loginRequired && snapshot.stale && snapshot.byPeriod[0]==44 && snapshot.byPeriod[1]==-1 &&
        quota::SnapshotLine(line,now,latest).percent==-1 && quota::SnapshotLine(line,now+86400,empty).percent==-1 &&
        noGemini.byPeriod[0]==-1 && noGemini.percent==-1 && noGemini.detail.find(L"50%")!=std::wstring::npos &&
        both.byPeriod[0]==95 && both.byPeriod[1]==20 && cx.byPeriod[0]==45 && cx.byPeriod[1]==-1 &&
        ag.byPeriod[0]==87 && ag.byPeriod[1]==18 && cx.percent==45 && ag.percent==18 && ag.detail.find(L"Claude")!=std::wstring::npos && ag.detail.find(L"18%")!=std::wstring::npos;
    std::wcout << L"Quota parsing: " << (quotaOk?L"PASS":L"FAIL") << L"\n";
    ok=ok && quotaOk;
    IUIAutomation* automation=nullptr; CoCreateInstance(CLSID_CUIAutomation,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation));
    HWND taskbar=FindWindowW(L"Shell_TrayWnd",nullptr); RECT rect{}; GetWindowRect(taskbar,&rect);
    int blank=0, other=0; POINT firstBlank{};
    if(automation && taskbar) {
        for(int x=rect.left+8;x<rect.right;x+=40) {
            POINT p{x,(rect.top+rect.bottom)/2}; IUIAutomationElement* element=nullptr;
            if(SUCCEEDED(automation->ElementFromPoint(p,&element)) && element) {
                BSTR cls=nullptr; CONTROLTYPEID type=0;
                element->get_CurrentClassName(&cls); element->get_CurrentControlType(&type);
                bool allowed=BlankPoint(automation,p); if(allowed) { if(!blank) firstBlank=p; ++blank; } else ++other;
                std::wcout << x << L"," << p.y << L" type=" << type << L" class=" << (cls?cls:L"") << L" blank=" << allowed << L"\n";
                SysFreeString(cls); element->Release();
            }
        }
        automation->Release();
    }
    CoUninitialize();
    std::wcout << L"Taskbar scan: blank=" << blank << L" protected=" << other << L"\n";
    if(blank>0) {
        HRESULT uiApartment=OleInitialize(nullptr);
        app=GetModuleHandleW(nullptr); testUiThread=GetCurrentThreadId();
        WNDCLASSW wc{}; wc.hInstance=app; wc.lpfnWndProc=HostProc; wc.lpszClassName=L"TinyLaunchTestHost"; RegisterClassW(&wc);
        darkBrush=CreateSolidBrush(RGB(32,32,32)); inputBrush=CreateSolidBrush(RGB(44,44,44));
        font=(HFONT)GetStockObject(DEFAULT_GUI_FONT);
        INITCOMMONCONTROLSEX common{sizeof(common),ICC_BAR_CLASSES}; InitCommonControlsEx(&common);
        wc.lpfnWndProc=SettingsProc; wc.lpszClassName=L"TinyLaunchSettings"; RegisterClassW(&wc);
        wc.lpfnWndProc=TestMetricsProc; wc.lpszClassName=L"TinyLaunchMetrics"; RegisterClassW(&wc);
        wc.lpfnWndProc=TestPanelProc; wc.lpszClassName=L"TinyLaunchPanel"; RegisterClassW(&wc);
        wc.lpfnWndProc=HostProc; wc.lpszClassName=L"TinyLaunchTestHost";
        host=CreateWindowExW(WS_EX_TOOLWINDOW,wc.lpszClassName,L"Test",WS_POPUP,0,0,0,0,nullptr,nullptr,app,nullptr);
        workerEvent=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        items={{L"Test",L"notepad.exe",L"",L"",L"常用",L""}};
        testBlank=firstBlank;
        QueuePoint(firstBlank);
        HANDLE observer=CreateThread(nullptr,0,MenuObserver,nullptr,0,nullptr);
        MSG msg; while(GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        WaitForSingleObject(observer,4000); CloseHandle(observer);
        if(workerThread) { WaitForSingleObject(workerThread,2000); CloseHandle(workerThread); }
        CloseHandle(workerEvent);
        if(SUCCEEDED(uiApartment)) OleUninitialize();
    }
    bool iconOk=!icons.empty() && icons[0]!=nullptr;
    std::wcout << L"Worker / native icon panel / icon loading / auto hide: " << (menuSeen && hideSeen && iconOk?L"PASS":L"FAIL") << L"\n";
    DeleteFileW(configPath.c_str());
    RemoveDirectoryW(testDropPath.c_str());
    std::wcout << L"Ctrl-wheel zoom / hover / buffered canvas / animation resource release: " << (zoomSeen && bufferSeen && animationClean?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Zoom=" << zoomSeen << L" hover/canvas=" << bufferSeen << L" animation cleanup=" << animationClean << L"\n";
    bool motionOk=!SystemAnimations() || motionFrames>2;
    std::wcout << L"Repeated single-window show / hide / layout preservation: " << (reopenSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Layered resize / opaque content / transparent corners: " << (resizeSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Animated geometry frames: " << motionFrames << L" " << (motionOk?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Animation interruption / immediate reopen / resource cleanup: " << (cancelSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Auto-hide switch / background alpha / light theme / WM_DROPFILES / compact settings: " << (newFeaturesSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"First icon click waits for second click across redraw: " << (firstClickSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Drag gesture reorders without launching: " << (dragReorderSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Category drag gesture reorders sidebar: " << (categoryDragSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Fixed temporary row / file icons / folder navigation / parent / launcher isolation: " << (spacePanelSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Taskbar monitor placement / enabled / disabled resources: " << (monitorSeen?L"PASS":L"FAIL") << L"\n";
    std::wcout << L"Tray button gap / reposition without hiding / shell-popup classification: " << (monitorRepositionSeen?L"PASS":L"FAIL") << L"\n";
    return ok && shellActionAvailable && defaultsOk && networkOk && reorderOk && categoryOrderOk && dragReorderSeen && categoryDragSeen && monitorRepositionSeen && metricsOk && monitorSeen && removeOk && spacePanelSeen && spaceOk && launchOk && groupOk && dropOk && renameOk && clickOk && blank>0 && other>0 && menuSeen && hideSeen && iconOk && zoomSeen && bufferSeen && animationClean && reopenSeen && resizeSeen && motionOk && cancelSeen && newFeaturesSeen && firstClickSeen ? 0 : 2;
}
