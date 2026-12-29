#pragma once
#include "wall_screens.h"
#include <wrl/client.h>
#include <wincodec.h>
#include <thread>
#include <memory>
#include <chrono>
#include <cstdint>

namespace gifwall {
using Microsoft::WRL::ComPtr;
constexpr UINT Failed=WM_APP+81,Ready=WM_APP+82;
inline ULONGLONG Now() {
    using namespace std::chrono;
    return (ULONGLONG)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
constexpr UINT FrameFloor=34; // Millisecond clock, never exceed 30 fps.
inline UINT Number(IWICMetadataQueryReader* reader,LPCWSTR key) {
    PROPVARIANT v{};
    UINT n=0;
    if(SUCCEEDED(reader->GetMetadataByName(key,&v))) {
        if(v.vt==VT_UI2) n=v.uiVal;
        if(v.vt==VT_UI1) n=v.bVal;
    }
    PropVariantClear(&v);
    return n;
}
struct Decoder {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    UINT width=0,height=0,count=0,index=0,delay=0,disposal=0;
    RECT last{};
    std::vector<DWORD> canvas,patch,previous;
    bool Open(const std::wstring& path) {
        if(path.size()<7 || path[1]!=L':' || path[2]!=L'\\' || _wcsicmp(path.c_str()+path.size()-4,L".gif")) return false;
        UINT drive=GetDriveTypeW(path.substr(0,3).c_str());
        if(drive!=DRIVE_FIXED && drive!=DRIVE_REMOVABLE && drive!=DRIVE_RAMDISK) return false;
        GUID format{};
        ComPtr<IWICMetadataQueryReader> info;
        if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
           FAILED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder)) ||
           FAILED(decoder->GetContainerFormat(&format)) || format!=GUID_ContainerFormatGif ||
           FAILED(decoder->GetFrameCount(&count)) || count<2 ||
           FAILED(decoder->GetMetadataQueryReader(&info))) return false;
        width=Number(info.Get(),L"/logscrdesc/Width");
        height=Number(info.Get(),L"/logscrdesc/Height");
        if(!width || !height || width>8192 || height>8192 || uint64_t(width)*height>10000000) return false;
        canvas.resize(width*height);
        return Next();
    }
    bool Picture(const std::wstring& path) {
        if(!IsFolderImage(path)) return false;
        ComPtr<IWICBitmapDecoder> source;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        if(!factory && FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))) return false;
        UINT w=0,h=0;
        if(FAILED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&source)) ||
           FAILED(source->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) || !w || !h ||
           w>32768 || h>32768 || uint64_t(w)*h>200000000 || FAILED(factory->CreateFormatConverter(&converter))) return false;
        ComPtr<IWICBitmapScaler> scaler;
        IWICBitmapSource* input=frame.Get();
        if(uint64_t(w)*h>10000000) {
            double scale=std::sqrt(10000000.0/(double(w)*h));
            w=std::max(1u,UINT(w*scale)); h=std::max(1u,UINT(h*scale));
            if(FAILED(factory->CreateBitmapScaler(&scaler)) ||
               FAILED(scaler->Initialize(input,w,h,WICBitmapInterpolationModeFant))) return false;
            input=scaler.Get();
        }
        if(FAILED(converter->Initialize(input,GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return false;
        std::vector<DWORD> next(w*h);
        if(FAILED(converter->CopyPixels(nullptr,w*4,w*h*4,(BYTE*)next.data()))) return false;
        canvas.swap(next); width=w; height=h; return true;
    }
    bool Next() {
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICMetadataQueryReader> info;
        ComPtr<IWICFormatConverter> pixels;
        UINT w=0,h=0;
        if(FAILED(decoder->GetFrame(index,&frame)) || FAILED(frame->GetSize(&w,&h)) ||
           FAILED(frame->GetMetadataQueryReader(&info)) || FAILED(factory->CreateFormatConverter(&pixels)) ||
           FAILED(pixels->Initialize(frame.Get(),GUID_WICPixelFormat32bppBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) return false;
        UINT x=Number(info.Get(),L"/imgdesc/Left"),y=Number(info.Get(),L"/imgdesc/Top");
        if(!w || !h || w>width || h>height || x>width-w || y>height-h) return false;
        patch.resize(w*h);
        if(FAILED(pixels->CopyPixels(nullptr,w*4,w*h*4,(BYTE*)patch.data()))) return false;
        // Dispose the preceding rectangle before composing this possibly partial frame.
        if(index==0) std::fill(canvas.begin(),canvas.end(),0);
        else if(disposal==2) {
            for(LONG row=last.top;row<last.bottom;++row)
                std::fill_n(canvas.data()+row*width+last.left,last.right-last.left,0);
        } else if(disposal==3) canvas.swap(previous);
        disposal=Number(info.Get(),L"/grctlext/Disposal");
        if(disposal==3) previous=canvas;
        last={(LONG)x,(LONG)y,(LONG)(x+w),(LONG)(y+h)};
        for(UINT row=0;row<h;++row) {
            auto dest=canvas.data()+(y+row)*width+x;
            auto data=patch.data()+row*w;
            for(UINT col=0;col<w;++col) if(data[col]>>24) dest[col]=data[col];
        }
        UINT ms=Number(info.Get(),L"/grctlext/Delay")*10;
        delay=ms?std::max(FrameFloor,ms):100;
        index=(index+1)%count;
        return true;
    }
    void Paint(HWND window,HDC dc) const {
        RECT area{}; GetClientRect(window,&area);
        int w=area.right,h=area.bottom;
        if(w<=0 || h<=0) return;
        int sw=std::min((int)width,std::max(1,MulDiv(height,w,h)));
        int sh=std::min((int)height,std::max(1,MulDiv(width,h,w)));
        BITMAPINFO bmi{};
        bmi.bmiHeader={sizeof(BITMAPINFOHEADER),(LONG)width,-(LONG)height,1,32,BI_RGB,0,0,0,0,0};
        SetStretchBltMode(dc,HALFTONE);
        SetBrushOrgEx(dc,0,0,nullptr);
        StretchDIBits(dc,0,0,w,h,(width-sw)/2,(height-sh)/2,sw,sh,canvas.data(),&bmi,DIB_RGB_COLORS,SRCCOPY);
    }
};
struct Desktop {
    HWND parent=nullptr,below=nullptr;
    bool Locate() {
        HWND prog=FindWindowW(L"Progman",nullptr);
        if(!prog) return false;
        // Explorer has no public animated-wallpaper API. Never use a foreground fallback.
        if(!FindWindowExW(prog,nullptr,L"WorkerW",nullptr)) {
            DWORD_PTR reply=0;
            SendMessageTimeoutW(prog,0x052c,0xD,0,SMTO_ABORTIFHUNG,500,&reply);
            SendMessageTimeoutW(prog,0x052c,0xD,1,SMTO_ABORTIFHUNG,500,&reply);
        }
        auto view=FindWindowExW(prog,nullptr,L"SHELLDLL_DefView",nullptr);
        if(view && (GetWindowLongPtrW(prog,GWL_EXSTYLE)&WS_EX_NOREDIRECTIONBITMAP)) {
            parent=prog; below=view; return true;
        }
        HWND layer=view?prog:nullptr;
        if(!layer) {
            while((layer=FindWindowExW(nullptr,layer,L"WorkerW",nullptr)))
                if(FindWindowExW(layer,nullptr,L"SHELLDLL_DefView",nullptr)) break;
        }
        if(!layer) return false;
        DWORD shellPid=0;
        GetWindowThreadProcessId(prog,&shellPid);
        HWND next=layer;
        while((next=FindWindowExW(nullptr,next,L"WorkerW",nullptr))) {
            DWORD pid=0; GetWindowThreadProcessId(next,&pid);
            RECT r{};
            if(pid==shellPid && GetWindowRect(next,&r) && r.right-r.left>=GetSystemMetrics(SM_CXSCREEN) &&
               r.bottom-r.top>=GetSystemMetrics(SM_CYSCREEN) && !FindWindowExW(next,nullptr,L"SHELLDLL_DefView",nullptr)) {
                parent=next; return true;
            }
        }
        return false;
    }
    bool Covered(HWND layer) const {
        HWND front=GetForegroundWindow();
        if(front && GetAncestor(front,GA_ROOT)==GetAncestor(parent,GA_ROOT)) return false;
        if(!front || front==parent || front==GetShellWindow() || IsIconic(front)) return false;
        RECT r{};
        if(FAILED(DwmGetWindowAttribute(front,DWMWA_EXTENDED_FRAME_BOUNDS,&r,sizeof(r))) && !GetWindowRect(front,&r)) return false;
        RECT desk{}; GetWindowRect(layer,&desk);
        return r.left<=desk.left && r.top<=desk.top && r.right>=desk.right && r.bottom>=desk.bottom;
    }
};
inline LRESULT CALLBACK Proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
    if(msg==WM_NCCREATE) SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)((CREATESTRUCTW*)lp)->lpCreateParams);
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(h,&ps);
        auto decoder=reinterpret_cast<Decoder*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(decoder) decoder->Paint(h,dc);
        EndPaint(h,&ps); return 0;
    }
    return DefWindowProcW(h,msg,wp,lp);
}
inline bool LayerBounds(HWND parent,const RECT& screen,RECT& area) {
    if(IsRectEmpty(&screen)) return GetClientRect(parent,&area) && !IsRectEmpty(&area);
    area=screen;
    MapWindowPoints(HWND_DESKTOP,parent,(POINT*)&area,2);
    return !IsRectEmpty(&area);
}
inline HWND CreateLayer(const Desktop& desk,Decoder& decoder,RECT screen={}) {
    WNDCLASSW wc{};
    wc.hInstance=GetModuleHandleW(nullptr); wc.lpszClassName=L"TinyLaunchGifLayer"; wc.lpfnWndProc=Proc;
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    RECT bounds{};
    if(!LayerBounds(desk.parent,screen,bounds)) return nullptr;
    DWORD ex=WS_EX_NOACTIVATE|WS_EX_TRANSPARENT|(desk.below?WS_EX_LAYERED:0);
    HWND h=CreateWindowExW(ex,wc.lpszClassName,L"",WS_CHILD,bounds.left,bounds.top,bounds.right-bounds.left,bounds.bottom-bounds.top,
        desk.parent,nullptr,wc.hInstance,&decoder);
    if(!h) return nullptr;
    if((desk.below && !SetLayeredWindowAttributes(h,0,255,LWA_ALPHA)) ||
       !SetWindowPos(h,desk.below,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW)) {
        DestroyWindow(h); return nullptr;
    }
    return h;
}
struct Session {
    HWND owner;
    UINT_PTR token;
    Choice choice;
    RECT screen;
    HANDLE cancel=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    ~Session() { if(cancel) CloseHandle(cancel); }
    bool Play(Desktop desk={}) {
        Decoder decoder;
        std::vector<std::wstring> paths;
        size_t next=0;
        std::wstring current;
        std::mt19937 random((unsigned)(Now()+token));
        auto advance=[&]() {
            if(next>=paths.size()) {
                paths=Pictures(choice.path); next=0;
                if(choice.shuffle && paths.size()>1) {
                    std::shuffle(paths.begin(),paths.end(),random);
                    if(paths.front()==current) std::swap(paths.front(),paths.back());
                }
            }
            while(next<paths.size() && WaitForSingleObject(cancel,0)==WAIT_TIMEOUT) {
                const auto& path=paths[next++];
                if(decoder.Picture(path)) { current=path; return true; }
            }
            return false;
        };
        bool gif=choice.mode==Mode::Gif,folder=choice.mode==Mode::Folder;
        if(!(gif?decoder.Open(choice.path):folder?advance():decoder.Picture(choice.path)) ||
           WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT) return false;
        if(!desk.parent && !desk.Locate()) return false;
        HWND h=CreateLayer(desk,decoder,screen);
        if(!h) return false;
        struct Cleanup {
            HWND window;
            ~Cleanup() { if(IsWindow(window)) DestroyWindow(window); }
        } cleanup{h};
        PostMessageW(owner,Ready,token,0);
        auto delay=[&](){ return gif?decoder.delay:UINT(choice.minutes*60000); };
        ULONGLONG due=Now()+delay(),check=0;
        bool paused=false;
        for(;;) {
            if(WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT || !IsWindow(h)) break;
            auto now=Now();
            if(now>=check) {
                paused=(gif||folder) && desk.Covered(h);
                check=now+(gif?500:1500);
                RECT area{},actual{};
                if(!LayerBounds(desk.parent,screen,area) || !GetWindowRect(h,&actual)) break;
                MapWindowPoints(HWND_DESKTOP,desk.parent,(POINT*)&actual,2);
                if(!EqualRect(&area,&actual))
                    SetWindowPos(h,nullptr,area.left,area.top,area.right-area.left,area.bottom-area.top,SWP_NOZORDER|SWP_NOACTIVATE);
                // Sibling monitor layers share the same icon layer. Do not reorder them on each tick.
                if(desk.below) {
                    HWND prev=GetWindow(h,GW_HWNDPREV);
                    while(prev && prev!=desk.below) {
                        wchar_t cls[64]{};
                        GetClassNameW(prev,cls,64);
                        if(wcscmp(cls,L"TinyLaunchGifLayer")) break;
                        prev=GetWindow(prev,GW_HWNDPREV);
                    }
                    if(prev!=desk.below) SetWindowPos(h,desk.below,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
                }
            }
            if((gif||folder) && !paused && now>=due) {
                if(gif && !decoder.Next()) break;
                if(gif || advance()) { InvalidateRect(h,nullptr,FALSE); UpdateWindow(h); }
                due=Now()+delay();
            }
            now=Now();
            auto until=paused||(!gif&&!folder)?check:std::min(check,due);
            DWORD result=MsgWaitForMultipleObjectsEx(1,&cancel,(DWORD)(until>now?until-now:0),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(result==WAIT_OBJECT_0 || result==WAIT_FAILED) break;
            MSG message;
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&message);
        }
        return WaitForSingleObject(cancel,0)==WAIT_OBJECT_0;
    }
};
inline std::map<std::wstring,std::shared_ptr<Session>> running;
inline UINT_PTR serial=0;
inline std::wstring file;
inline bool enabled=false;
inline void Stop() {
    for(auto& [id,s]:running) SetEvent(s->cancel);
    running.clear();
}
inline bool Launch(HWND owner,const std::wstring& id,const Choice& choice,RECT bounds) {
    try {
        auto session=std::shared_ptr<Session>(new Session{owner,++serial,choice,bounds});
        if(!session->cancel) return false;
        running[id]=session;
        std::thread worker([session] {
            auto old=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            bool ok=false;
            try { ok=SUCCEEDED(hr) && session->Play(); } catch(...) {}
            if(SUCCEEDED(hr)) CoUninitialize();
            if(old) SetThreadDpiAwarenessContext(old);
            if(!ok) PostMessageW(session->owner,Failed,session->token,0);
        });
        worker.detach();
        return true;
    } catch(...) { running.erase(id); return false; }
}
inline bool Start(HWND owner,const std::wstring& path) {
    Stop();
    return Launch(owner,L"",Choice{Mode::Gif,path},{});
}
inline bool Apply(HWND owner,bool force=false) {
    if(force) Stop();
    if(!separate) {
        if(enabled) return Start(owner,file);
        Stop(); return true;
    }
    auto screens=Screens();
    for(auto it=running.begin();it!=running.end();) {
        auto cfg=profiles.find(it->first);
        auto display=std::find_if(screens.begin(),screens.end(),[&](const Screen& s){return s.id==it->first;});
        if(display==screens.end() || cfg==profiles.end() || cfg->second.mode==Mode::System ||
           it->second->choice!=cfg->second || !EqualRect(&display->bounds,&it->second->screen)) {
            SetEvent(it->second->cancel); it=running.erase(it);
        } else ++it;
    }
    bool ok=true;
    for(auto& s:screens) {
        auto cfg=profiles.find(s.id);
        if(cfg!=profiles.end() && cfg->second.mode!=Mode::System && !running.count(s.id))
            if(!Launch(owner,s.id,cfg->second,s.bounds)) ok=false;
    }
    return ok;
}
inline std::wstring Pick(HWND owner) {
    std::vector<wchar_t> path(32768);
    OPENFILENAMEW ofn{sizeof(OPENFILENAMEW)};
    ofn.hwndOwner=owner;
    ofn.lpstrTitle=L"选择本地 GIF 动态壁纸";
    ofn.lpstrFilter=L"GIF 动图 (*.gif)\0*.gif\0\0";
    ofn.lpstrFile=path.data(); ofn.nMaxFile=(DWORD)path.size();
    ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_EXPLORER;
    return GetOpenFileNameW(&ofn)?path.data():L"";
}
}
