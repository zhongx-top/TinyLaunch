#pragma once
#include <wrl/client.h>
#include <wincodec.h>
#pragma comment(lib,"windowscodecs.lib")
#include "slideshow_ids.h"

namespace slideshow {
using Microsoft::WRL::ComPtr;
struct ShellText {
    PWSTR value=nullptr;
    ~ShellText() { CoTaskMemFree(value); }
};
inline std::wstring PathOf(IShellItem* item) {
    ShellText path;
    if(item && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path.value)) && path.value)
        return path.value;
    return {};
}
inline std::wstring PickFolder(HWND owner,const wchar_t* title) {
    ComPtr<IFileOpenDialog> dialog;
    ComPtr<IShellItem> item;
    DWORD flags=0;
    if(FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog))) ||
       FAILED(dialog->GetOptions(&flags)) ||
       FAILED(dialog->SetOptions(flags|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST))) return {};
    dialog->SetTitle(title);
    if(FAILED(dialog->Show(owner)) || FAILED(dialog->GetResult(&item))) return {};
    return PathOf(item.Get());
}
inline bool HasPictures(const std::wstring& path) {
    if(path.size()<3 || path[1]!=L':' || path[2]!=L'\\') return false;
    UINT drive=GetDriveTypeW(path.substr(0,3).c_str());
    if(drive!=DRIVE_FIXED && drive!=DRIVE_REMOVABLE && drive!=DRIVE_RAMDISK) return false;
    ComPtr<IWICImagingFactory> factory;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))) return false;
    WIN32_FIND_DATAW data{};
    HANDLE scan=FindFirstFileW((path+(path.back()==L'\\'?L"*":L"\\*")).c_str(),&data);
    if(scan==INVALID_HANDLE_VALUE) return false;
    int count=0;
    do {
        if(data.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM)) continue;
        auto ext=wcsrchr(data.cFileName,L'.');
        if(ext && (data.nFileSizeHigh || data.nFileSizeLow) &&
           (!_wcsicmp(ext,L".jpg") || !_wcsicmp(ext,L".jpeg") || !_wcsicmp(ext,L".png") || !_wcsicmp(ext,L".bmp"))) {
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            auto file=path+(path.back()==L'\\'?L"":L"\\")+data.cFileName;
            if(SUCCEEDED(factory->CreateDecoderFromFilename(file.c_str(),nullptr,GENERIC_READ,
                WICDecodeMetadataCacheOnDemand,&decoder)) && SUCCEEDED(decoder->GetFrame(0,&frame))) ++count;
        }
    } while(count<2 && FindNextFileW(scan,&data));
    FindClose(scan);
    return count>=2;
}
inline bool FolderItems(const std::wstring& folder,IShellItemArray** result) {
    ComPtr<IShellItem> item;
    return SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(),nullptr,IID_PPV_ARGS(&item))) &&
        SUCCEEDED(SHCreateShellItemArrayFromShellItem(item.Get(),IID_PPV_ARGS(result)));
}
inline std::wstring CurrentFolder(IDesktopWallpaper* desktop) {
    ComPtr<IShellItemArray> collection;
    ComPtr<IShellItem> item;
    DWORD count=0;
    SFGAOF flags=0;
    if(FAILED(desktop->GetSlideshow(&collection)) || !collection || FAILED(collection->GetCount(&count)) || count!=1 ||
       FAILED(collection->GetItemAt(0,&item)) || FAILED(item->GetAttributes(SFGAO_FOLDER,&flags)) ||
       !(flags&SFGAO_FOLDER)) return {};
    return PathOf(item.Get());
}
inline bool Active(IDesktopWallpaper* desktop) {
    DESKTOP_SLIDESHOW_STATE state{};
    return SUCCEEDED(desktop->GetStatus(&state)) && (state&DSS_SLIDESHOW);
}
inline bool Freeze(IDesktopWallpaper* desktop) {
    // Capture all screens before the first SetWallpaper switches Windows to picture mode.
    UINT count=0;
    if(!Active(desktop) || FAILED(desktop->GetMonitorDevicePathCount(&count))) return false;
    std::vector<std::pair<std::wstring,std::wstring>> images;
    for(UINT i=0;i<count;++i) {
        ShellText id,path;
        RECT area{};
        if(FAILED(desktop->GetMonitorDevicePathAt(i,&id.value))) return false;
        if(desktop->GetMonitorRECT(id.value,&area)!=S_OK) continue;
        if(FAILED(desktop->GetWallpaper(id.value,&path.value)) || !path.value || !*path.value ||
           GetFileAttributesW(path.value)==INVALID_FILE_ATTRIBUTES) return false;
        images.emplace_back(id.value,path.value);
    }
    for(const auto& image:images)
        if(FAILED(desktop->SetWallpaper(image.first.c_str(),image.second.c_str()))) return false;
    DESKTOP_SLIDESHOW_STATE state{};
    return !images.empty() && SUCCEEDED(desktop->GetStatus(&state)) && !(state&DSS_SLIDESHOW);
}
struct Dialog {
    IDesktopWallpaper* desktop;
    std::wstring folder;
    static constexpr UINT minutes[]={1,10,30,60,360,1440};
    void Init(HWND h) {
        bool active=Active(desktop);
        if(active) folder=CurrentFolder(desktop);
        SetDlgItemTextW(h,IDC_SLIDE_STATE,active?L"已设置系统轮播":L"未开启轮播");
        SetDlgItemTextW(h,IDC_SLIDE_FOLDER,folder.c_str());
        EnableWindow(GetDlgItem(h,IDC_SLIDE_STOP),active);
        EnableWindow(GetDlgItem(h,IDOK),!folder.empty());
        DESKTOP_SLIDESHOW_OPTIONS options{};
        UINT tick=0;
        if(active) desktop->GetSlideshowOptions(&options,&tick);
        CheckDlgButton(h,IDC_SLIDE_SHUFFLE,(options&DSO_SHUFFLEIMAGES)?BST_CHECKED:BST_UNCHECKED);
        HWND combo=GetDlgItem(h,IDC_SLIDE_INTERVAL);
        const wchar_t* labels[]={L"1 分钟",L"10 分钟",L"30 分钟",L"1 小时",L"6 小时",L"1 天"};
        int selected=1;
        for(int i=0;i<(int)ARRAYSIZE(minutes);++i) {
            SendMessageW(combo,CB_ADDSTRING,0,(LPARAM)labels[i]);
            if(tick==minutes[i]*60000) selected=i;
        }
        SendMessageW(combo,CB_SETCURSEL,selected,0);
    }
    void Apply(HWND h) {
        int index=(int)SendDlgItemMessageW(h,IDC_SLIDE_INTERVAL,CB_GETCURSEL,0,0);
        if(index<0 || index>=(int)ARRAYSIZE(minutes)) return;
        ComPtr<IShellItemArray> collection;
        if(!HasPictures(folder) || !FolderItems(folder,&collection)) {
            MessageBoxW(h,L"请选择至少包含两张 JPG、PNG 或 BMP 图片的本地文件夹。子文件夹不计入。",L"桌面壁纸轮播",MB_ICONINFORMATION);
            return;
        }
        auto options=IsDlgButtonChecked(h,IDC_SLIDE_SHUFFLE)==BST_CHECKED?DSO_SHUFFLEIMAGES:DESKTOP_SLIDESHOW_OPTIONS{};
        if(FAILED(desktop->SetSlideshow(collection.Get()))) {
            MessageBoxW(h,L"Windows 未能设置轮播，请检查图片格式、文件权限和系统个性化设置。",L"桌面壁纸轮播",MB_ICONERROR);
            return;
        }
        EnableWindow(GetDlgItem(h,IDC_SLIDE_STOP),TRUE);
        SetDlgItemTextW(h,IDC_SLIDE_STATE,L"已设置系统轮播");
        if(FAILED(desktop->SetSlideshowOptions(options,minutes[index]*60000))) {
            MessageBoxW(h,L"已设置图片文件夹，但未能更新轮播间隔或随机顺序。",L"桌面壁纸轮播",MB_ICONWARNING);
            return;
        }
        EndDialog(h,IDOK);
    }
    static INT_PTR CALLBACK Proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        if(msg==WM_INITDIALOG) {
            SetWindowLongPtrW(h,DWLP_USER,lp);
            reinterpret_cast<Dialog*>(lp)->Init(h);
            return TRUE;
        }
        if(msg!=WM_COMMAND) return FALSE;
        auto self=reinterpret_cast<Dialog*>(GetWindowLongPtrW(h,DWLP_USER));
        switch(LOWORD(wp)) {
        case IDC_SLIDE_BROWSE: {
            auto path=PickFolder(h,L"选择桌面壁纸文件夹");
            if(!path.empty()) {
                self->folder=path;
                SetDlgItemTextW(h,IDC_SLIDE_FOLDER,path.c_str());
                EnableWindow(GetDlgItem(h,IDOK),TRUE);
            }
            return TRUE;
        }
        case IDC_SLIDE_STOP:
            if(MessageBoxW(h,L"停止 Windows 桌面轮播，并保留各显示器的当前图片？",L"桌面壁纸轮播",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK) return TRUE;
            if(Freeze(self->desktop)) EndDialog(h,IDC_SLIDE_STOP);
            else MessageBoxW(h,L"未能确认所有屏幕已停止轮播，请检查 Windows 个性化设置。",L"桌面壁纸轮播",MB_ICONWARNING);
            return TRUE;
        case IDOK: self->Apply(h); return TRUE;
        case IDCANCEL: EndDialog(h,IDCANCEL); return TRUE;
        }
        return FALSE;
    }
};
inline bool Open(HWND owner) {
    ComPtr<IDesktopWallpaper> desktop;
    if(SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop)))) {
        Dialog dialog{desktop.Get(),{}};
        auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_SLIDESHOW),owner,Dialog::Proc,(LPARAM)&dialog);
        if(result!=-1) return result==IDOK;
    }
    MessageBoxW(owner,L"无法打开 Windows 壁纸设置。",L"桌面壁纸轮播",MB_ICONERROR);
    return false;
}
}
