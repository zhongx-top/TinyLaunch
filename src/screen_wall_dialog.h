#pragma once
namespace gifwall {
inline std::wstring PickStill(HWND owner) {
    std::vector<wchar_t> path(32768);
    OPENFILENAMEW ofn{sizeof(ofn)};
    ofn.hwndOwner=owner;
    ofn.lpstrTitle=L"选择静态壁纸";
    ofn.lpstrFilter=L"本地图片\0*.jpg;*.jpeg;*.bmp;*.png\0";
    ofn.lpstrFile=path.data(); ofn.nMaxFile=(DWORD)path.size();
    ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn)?path.data():L"";
}
inline LRESULT CALLBACK NumberProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg==WM_TIMER) { DestroyWindow(h); return 0; }
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{}; auto dc=BeginPaint(h,&ps);
        RECT r{}; GetClientRect(h,&r);
        SetDCBrushColor(dc,RGB(18,29,48)); FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
        SetTextColor(dc,RGB(255,255,255)); SetBkMode(dc,TRANSPARENT);
        HFONT numberFont=CreateFontW(-r.bottom*2/3,0,0,0,FW_SEMIBOLD,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        auto old=SelectObject(dc,numberFont);
        wchar_t number[64]{}; GetWindowTextW(h,number,64);
        DrawTextW(dc,number,-1,&r,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
        SelectObject(dc,old); DeleteObject(numberFont);
        EndPaint(h,&ps); return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
inline void Identify(HWND h,const std::vector<Screen>& screens) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr); wc.lpszClassName=L"TinyLaunchScreenNumber"; wc.lpfnWndProc=NumberProc;
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return;
    auto old=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    for(auto& s:screens) {
        int size=std::clamp<int>((s.bounds.bottom-s.bounds.top)/9,88,210);
        HWND id=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,
            wc.lpszClassName,s.number.c_str(),WS_POPUP,s.bounds.left+size/3,s.bounds.top+size/3,
            size*3/2,size,h,nullptr,wc.hInstance,nullptr);
        if(id && SetTimer(id,1,2000,nullptr)) ShowWindow(id,SW_SHOWNOACTIVATE);
        else if(id) DestroyWindow(id);
    }
    if(old) SetThreadDpiAwarenessContext(old);
}
struct ScreenDialog {
    enum Display { Windows, Span, Individual };
    Display display=separate?Individual:enabled?Span:Windows;
    std::wstring spanFile=file;
    Profiles draft=profiles;
    void Layout(HWND h) {
        bool individual=display==Individual;
        for(int id:{502,503,504,505,506,507,508,509,511,512,513})
            ShowWindow(GetDlgItem(h,id),individual?SW_SHOW:SW_HIDE);
        ShowWindow(GetDlgItem(h,514),individual?SW_HIDE:SW_SHOW);
        ShowWindow(GetDlgItem(h,510),display==Windows?SW_SHOW:SW_HIDE);
        for(int id:{515,516}) ShowWindow(GetDlgItem(h,id),display==Span?SW_SHOW:SW_HIDE);
        SetDlgItemTextW(h,514,display==Windows?
            L"使用 Windows 桌面背景，停止轻启的壁纸播放。下方的系统轮播设置会直接应用到 Windows。":
            L"选择一张动态 GIF 覆盖整个桌面。支持最多 1000 万像素，最高 30 帧/秒。");
        SetDlgItemTextW(h,515,spanFile.empty()?L"尚未选择 GIF":spanFile.c_str());
        RECT client{},outer{},units{0,0,0,individual?215:156};
        GetClientRect(h,&client); GetWindowRect(h,&outer); MapDialogRect(h,&units);
        SetWindowPos(h,nullptr,0,0,outer.right-outer.left,outer.bottom-outer.top-client.bottom+units.bottom,
            SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        for(int id:{517,IDOK,IDCANCEL}) {
            RECT r{}; GetWindowRect(GetDlgItem(h,id),&r); MapWindowPoints(nullptr,h,(POINT*)&r,2);
            RECT y{0,0,0,(individual?215:156)-(id==517?38:30)}; MapDialogRect(h,&y);
            SetWindowPos(GetDlgItem(h,id),nullptr,r.left,y.bottom,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        }
    }
    std::vector<Screen> screens;
    int selected=0;
    Choice& Current() { return draft[screens[selected].id]; }
    void ShowChoice(HWND h) {
        if(screens.empty()) return;
        auto& c=Current();
        SendDlgItemMessageW(h,503,CB_SETCURSEL,(int)c.mode,0);
        SendDlgItemMessageW(h,506,CB_SETCURSEL,PeriodIndex(c.minutes),0);
        CheckDlgButton(h,507,c.shuffle?BST_CHECKED:BST_UNCHECKED);
        bool slide=c.mode==Mode::Folder;
        SetDlgItemTextW(h,504,c.mode==Mode::System?L"使用当前 Windows 桌面背景":c.path.c_str());
        SetDlgItemTextW(h,505,slide?L"选文件夹…":L"选文件…");
        EnableWindow(GetDlgItem(h,505),c.mode!=Mode::System);
        for(int id:{506,507}) EnableWindow(GetDlgItem(h,id),slide);
        SetDlgItemTextW(h,508,slide?L"选择至少有两张 JPG、PNG 或 BMP 图片的文件夹。":
            c.mode==Mode::Gif?L"多帧 GIF，最多 1000 万像素。当前屏幕全屏时暂停。":
            c.mode==Mode::Picture?L"支持 JPG、PNG 和 BMP。图片将等比例居中铺满这一屏。":
            L"这块屏幕不叠加轻启壁纸，其他屏幕仍按各自设置播放。");
    }
    void Reload(HWND h) {
        std::wstring last=screens.empty()?L"":screens[selected].id;
        screens=Screens(); selected=0;
        SendDlgItemMessageW(h,502,CB_RESETCONTENT,0,0);
        for(size_t i=0;i<screens.size();++i) {
            auto& s=screens[i];
            if(s.id==last) selected=(int)i;
            if(!draft.count(s.id) && s.primary && !separate && enabled && !file.empty())
                draft[s.id]=Choice{Mode::Gif,file};
            SendDlgItemMessageW(h,502,CB_ADDSTRING,0,(LPARAM)s.label.c_str());
        }
        SendDlgItemMessageW(h,502,CB_SETCURSEL,selected,0);
        for(int id:{502,503,505,506,507}) EnableWindow(GetDlgItem(h,id),!screens.empty());
        ShowChoice(h);
    }
    bool Validate(HWND h) {
        if(display==Windows) return true;
        if(display==Span) {
            try { Decoder decoder; if(!spanFile.empty() && decoder.Open(spanFile)) return true; } catch(...) {}
            MessageBoxW(h,L"请选择有效的本地多帧 GIF。",L"桌面壁纸设置",MB_ICONWARNING);
            return false;
        }
        for(size_t i=0;i<screens.size();++i) {
            auto& c=draft[screens[i].id];
            if(c.mode==Mode::System) continue;
            if(separate && profiles.count(screens[i].id) && profiles.at(screens[i].id)==c &&
               running.count(screens[i].id)) continue;
            bool valid=false;
            try {
                Decoder d;
                valid=!c.path.empty() && (c.mode==Mode::Folder?slideshow::HasPictures(c.path):
                    c.mode==Mode::Picture?d.Picture(c.path):d.Open(c.path));
            } catch(...) {}
            if(!valid) {
                selected=(int)i;
                SendDlgItemMessageW(h,502,CB_SETCURSEL,selected,0); ShowChoice(h);
                MessageBoxW(h,c.mode==Mode::Folder?L"请为当前显示器选择至少含两张可用图片的本地文件夹。":
                    c.mode==Mode::Gif?L"请为当前显示器选择有效的本地多帧 GIF。":L"请为当前显示器选择可读取的本地图片。",
                    L"分屏壁纸",MB_ICONWARNING);
                return false;
            }
        }
        return true;
    }
    static INT_PTR CALLBACK Proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        auto self=(ScreenDialog*)GetWindowLongPtrW(h,DWLP_USER);
        if(msg==WM_INITDIALOG) {
            self=(ScreenDialog*)lp;
            SetWindowLongPtrW(h,DWLP_USER,lp);
            for(auto label:{L"Windows 系统壁纸",L"跨屏 GIF 动态壁纸",L"按显示器分别设置"})
                SendDlgItemMessageW(h,501,CB_ADDSTRING,0,(LPARAM)label);
            SendDlgItemMessageW(h,501,CB_SETCURSEL,self->display,0);
            self->Layout(h);
            for(auto label:{L"系统壁纸",L"GIF 动态壁纸",L"静态图片",L"图片轮播"})
                SendDlgItemMessageW(h,503,CB_ADDSTRING,0,(LPARAM)label);
            for(int m:periods) {
                auto label=std::to_wstring(m<60?m:m/60)+(m<60?L" 分钟":L" 小时");
                SendDlgItemMessageW(h,506,CB_ADDSTRING,0,(LPARAM)label.c_str());
            }
            self->Reload(h);
            return TRUE;
        }
        if(!self) return FALSE;
        if(msg==WM_DISPLAYCHANGE || msg==WM_DEVICECHANGE) { SetTimer(h,1,850,nullptr); return TRUE; }
        if(msg==WM_TIMER && wp==1) { KillTimer(h,1); self->Reload(h); return TRUE; }
        if(msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)) { EndDialog(h,IDCANCEL); return TRUE; }
        if(msg!=WM_COMMAND) return FALSE;
        int id=LOWORD(wp),code=HIWORD(wp);
        if(id==501 && code==CBN_SELCHANGE) {
            int index=(int)SendDlgItemMessageW(h,501,CB_GETCURSEL,0,0);
            if(index>=Windows && index<=Individual) self->display=(Display)index;
            self->Layout(h);
            return TRUE;
        }
        if(id==516) {
            auto path=Pick(h);
            if(!path.empty()) { self->spanFile=path; self->Layout(h); }
            return TRUE;
        }
        if(id==510) {
            if(!slideshow::Open(h)) return TRUE;
            id=IDOK;
        }
        if(id==IDOK) {
            if(!self->Validate(h)) return TRUE;
            bool prior=separate,priorGif=enabled;
            auto previous=profiles;
            auto oldFile=file;
            separate=self->display==Individual;
            enabled=self->display==Span;
            if(enabled) file=self->spanFile;
            if(separate) profiles=self->draft;
            if(!SavePreferences(h)) {
                separate=prior; enabled=priorGif; file=std::move(oldFile);
                profiles=std::move(previous); return TRUE;
            }
            EndDialog(h,IDOK); return TRUE;
        }
        if(id==509 && code==BN_CLICKED) { Identify(h,self->screens); return TRUE; }
        if(self->screens.empty()) return FALSE;
        auto get=[&](){ return (int)SendDlgItemMessageW(h,id,CB_GETCURSEL,0,0); };
        if(id==502 && code==CBN_SELCHANGE) {
            int index=get();
            if(index>=0 && index<(int)self->screens.size()) { self->selected=index; self->ShowChoice(h); }
            return TRUE;
        }
        auto& c=self->Current();
        if(id==503 && code==CBN_SELCHANGE) {
            int index=get();
            if(index<0 || index>3 || (int)c.mode==index) return TRUE;
            c.mode=(Mode)index; c.path.clear();
        } else if(id==505 && code==BN_CLICKED) {
            auto mode=c.mode;
            auto key=self->screens[self->selected].id;
            auto path=mode==Mode::Folder?slideshow::PickFolder(h,L"选择轮播文件夹"):mode==Mode::Gif?Pick(h):PickStill(h);
            if(path.empty()) return TRUE;
            self->draft[key].path=path;
        } else if(id==506 && code==CBN_SELCHANGE) {
            int index=get();
            if(index>=0 && index<(int)ARRAYSIZE(periods)) c.minutes=periods[index];
        } else if(id==507 && code==BN_CLICKED) c.shuffle=IsDlgButtonChecked(h,507)==BST_CHECKED;
        else return FALSE;
        self->ShowChoice(h);
        return TRUE;
    }
};
}
