#pragma once
#include <filesystem>

namespace firstRun {
using std::wstring;
using std::filesystem::path;
inline bool Needed(const wchar_t* command,const path& executable) {
    // Setup is for an interactive launch of a fresh copy only. In particular
    // never block the updater's startup handshake or the rollback process.
    return (!command || !*command) && !quota::File((executable.parent_path()/L"config.ini").wstring());
}
inline path Destination(const path& root) {
    return root/L"TinyLaunch"/L"TinyLaunch.exe";
}
inline bool Same(const path& a,const path& b) {
    return !_wcsicmp(a.c_str(),b.c_str());
}
inline DWORD Prepare(const path& source,const path& destination) {
    std::error_code ec;
    auto folder=destination.parent_path();
    std::filesystem::create_directories(folder,ec);
    if(ec) return (DWORD)ec.value();
    if(!agysetup::WritableFolder(folder)) return ERROR_ACCESS_DENIED;
    if(Same(source,destination)) return ERROR_SUCCESS;
    // Never replace another installation, its preferences or its backup.
    if(!CopyFileW(source.c_str(),destination.c_str(),TRUE)) return GetLastError();
    return ERROR_SUCCESS;
}
inline bool Shortcut(const path& exe,const path& link) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IShellLinkW> shell;
    ComPtr<IPersistFile> file;
    if(GetFileAttributesW(link.c_str())!=INVALID_FILE_ATTRIBUTES) return false;
    return SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&shell))) &&
           SUCCEEDED(shell->SetPath(exe.c_str())) && SUCCEEDED(shell->SetArguments(L"--show")) &&
           SUCCEEDED(shell->SetWorkingDirectory(exe.parent_path().c_str())) &&
           SUCCEEDED(shell.As(&file)) && SUCCEEDED(file->Save(link.c_str(),TRUE));
}
inline bool Launch(const path& executable) {
    auto cmd=L"\""+executable.wstring()+L"\" --show";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(executable.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,
                       executable.parent_path().c_str(),&si,&pi)) return false;
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return true;
}
struct Dialog {
    path source,target;
    std::vector<path> destinations;
    void Init(HWND h) {
        int preferred=0;
        auto add=[&](const wstring& text,const path& root) {
            if(SendDlgItemMessageW(h,601,CB_ADDSTRING,0,(LPARAM)text.c_str())>=0)
                destinations.push_back(Destination(root));
        };
        auto local=quota::Expand(L"%LOCALAPPDATA%");
        if(path(local).is_absolute()) add(L"当前用户的程序目录",path(local)/L"Programs");
        DWORD drives=GetLogicalDrives();
        for(int i=0;i<26;i++) {
            if(!(drives&(1u<<i))) continue;
            wstring root=L"A:\\";
            root[0]=(wchar_t)(L'A'+i);
            if(GetDriveTypeW(root.c_str())!=DRIVE_FIXED) continue;
            add(root.substr(0,1)+L" 盘（"+root+L"）",root);
            if(root[0]==L'D') preferred=(int)destinations.size()-1;
        }
        SendDlgItemMessageW(h,601,CB_SETCURSEL,preferred,0);
        Select(h);
        CheckDlgButton(h,603,BST_CHECKED);
    }
    void Select(HWND h) {
        int i=(int)SendDlgItemMessageW(h,601,CB_GETCURSEL,0,0);
        bool valid=i>=0 && i<(int)destinations.size();
        EnableWindow(GetDlgItem(h,IDOK),valid);
        if(!valid) return;
        target=destinations[i];
        SetDlgItemTextW(h,602,target.parent_path().c_str());
    }
    void Install(HWND h) {
        if(target.empty()) return;
        DWORD code=Prepare(source,target);
        if(code!=ERROR_SUCCESS) {
            bool exists=code==ERROR_FILE_EXISTS || code==ERROR_ALREADY_EXISTS;
            auto text=exists?L"目标目录已有 TinyLaunch.exe，未覆盖任何文件。\n请打开原程序检查更新，或选择其他位置。":
                L"无法写入安装目录，请改选其他磁盘或当前用户的程序目录。\nWindows 错误 "+std::to_wstring(code);
            MessageBoxW(h,text.c_str(),L"轻启 · 安装",MB_ICONWARNING);
            return;
        }
        if(IsDlgButtonChecked(h,603)==BST_CHECKED) {
            wchar_t desktop[MAX_PATH]{};
            if(FAILED(SHGetFolderPathW(nullptr,CSIDL_DESKTOPDIRECTORY,nullptr,SHGFP_TYPE_CURRENT,desktop)) ||
               !Shortcut(target,path(desktop)/L"TinyLaunch.lnk"))
                MessageBoxW(h,L"程序已安装。桌面快捷方式已存在或无法创建，原有文件未更改。",L"轻启",MB_ICONINFORMATION);
        }
        EndDialog(h,IDOK);
    }
    static INT_PTR CALLBACK Proc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
        auto self=(Dialog*)GetWindowLongPtrW(h,DWLP_USER);
        if(msg==WM_INITDIALOG) {
            self=(Dialog*)lp;
            SetWindowLongPtrW(h,DWLP_USER,lp);
            self->Init(h);
            return TRUE;
        }
        if(!self) return FALSE;
        if(msg==WM_CLOSE) { EndDialog(h,IDCANCEL); return TRUE; }
        if(msg!=WM_COMMAND) return FALSE;
        switch(LOWORD(wp)) {
        case 601: if(HIWORD(wp)==CBN_SELCHANGE) self->Select(h); return TRUE;
        case 604:
            if(!agysetup::WritableFolder(self->source.parent_path())) {
                MessageBoxW(h,L"当前目录不可写，无法保存配置或更新。请选择安装位置。",L"轻启",MB_ICONWARNING);
                return TRUE;
            }
            self->target=self->source;
            EndDialog(h,IDOK); return TRUE;
        case IDOK: self->Install(h); return TRUE;
        case IDCANCEL: EndDialog(h,IDCANCEL); return TRUE;
        }
        return FALSE;
    }
};
}
