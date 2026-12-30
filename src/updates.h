#pragma once
#include <wincred.h>
#include <array>
#include <memory>
#include <atomic>


namespace updates {
using std::wstring;
using agysetup::Internet;
using agysetup::FileHandle;
using namespace winrt::Windows::Data::Json;
inline constexpr wchar_t version[]=L"v1.1.2";
inline constexpr wchar_t api[]=L"/repos/zhongx-top/TinyLaunch/releases";
inline constexpr DWORD limit=32*1024*1024;
inline bool enabled=true;
inline constexpr UINT tick=831;


struct Auth {
    wstring headers;
    ~Auth(){ SecureZeroMemory(headers.data(),headers.size()*sizeof(wchar_t)); }
    bool set(std::wstring_view value) {
        if(value.empty() || value.size()>1024 || value.find_first_not_of(
           L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-")!=value.npos) return false;
        headers=L"Authorization: Bearer ";
        headers.append(value);
        headers+=L"\r\n";
        return true;
    }
};
// Optional repository-scoped Windows generic credential, otherwise ask Git for
// Windows' credential manager for this repository, with interaction disabled.
inline bool Authorize(Auth& auth) {
    PCREDENTIALW cred=nullptr;
    if(CredReadW(L"TinyLaunch:github.com/zhongx-top/TinyLaunch",CRED_TYPE_GENERIC,0,&cred)) {
        bool ok=auth.set({(wchar_t*)cred->CredentialBlob,cred->CredentialBlobSize/2});
        SecureZeroMemory(cred->CredentialBlob,cred->CredentialBlobSize);
        CredFree(cred);
        return ok;
    }
    wchar_t git[MAX_PATH]{};
    DWORD size=sizeof(git);
    if(RegGetValueW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\GitForWindows",L"InstallPath",RRF_RT_REG_SZ,nullptr,git,&size)!=ERROR_SUCCESS) return false;
    wstring tool=wstring(git)+L"\\cmd\\git.exe";
    if(!quota::File(tool)) return false;
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    quota::Handle in,writer,reader,out,err;
    if(!CreatePipe(&in.h,&writer.h,&sa,0) || !CreatePipe(&reader.h,&out.h,&sa,8192) ||
       !SetHandleInformation(writer.h,HANDLE_FLAG_INHERIT,0) || !SetHandleInformation(reader.h,HANDLE_FLAG_INHERIT,0)) return false;
    err.h=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_WRITE|FILE_SHARE_READ,&sa,OPEN_EXISTING,0,nullptr);
    if(err.h==INVALID_HANDLE_VALUE) return false;
    STARTUPINFOEXW si{};
    si.StartupInfo.cb=sizeof(si);
    si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput=in.h; si.StartupInfo.hStdOutput=out.h; si.StartupInfo.hStdError=err.h;
    SIZE_T bytes=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
    std::vector<BYTE> mem(bytes);
    si.lpAttributeList=(LPPROC_THREAD_ATTRIBUTE_LIST)mem.data();
    if(!InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&bytes)) return false;
    HANDLE list[]={in.h,out.h,err.h};
    std::vector<wchar_t> env;
    auto block=GetEnvironmentStringsW();
    if(block) {
        for(auto p=block;*p;p+=wcslen(p)+1) {
            if(_wcsnicmp(p,L"GCM_INTERACTIVE=",16) && _wcsnicmp(p,L"GIT_TERMINAL_PROMPT=",20))
                env.insert(env.end(),p,p+wcslen(p)+1);
        }
        FreeEnvironmentStringsW(block);
    }
    constexpr wchar_t flags[]=L"GCM_INTERACTIVE=never\0GIT_TERMINAL_PROMPT=0\0";
    env.insert(env.end(),std::begin(flags),std::end(flags));
    PROCESS_INFORMATION pi{};
    auto cmd=L"\""+tool+L"\" -c credential.interactive=false -c credential.helper= -c credential.helper=manager credential fill";
    bool started=UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,list,sizeof(list),nullptr,nullptr) &&
        CreateProcessW(tool.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_UNICODE_ENVIRONMENT|EXTENDED_STARTUPINFO_PRESENT,
                       env.data(),git,&si.StartupInfo,&pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    SecureZeroMemory(env.data(),env.size()*sizeof(wchar_t));
    if(!started) return false;
    FileHandle process{pi.hProcess},thread{pi.hThread};
    in.close();out.close();
    constexpr char query[]="protocol=https\nhost=github.com\npath=zhongx-top/TinyLaunch.git\n\n";
    DWORD n=0;
    WriteFile(writer.h,query,sizeof(query)-1,&n,nullptr); writer.close();
    if(WaitForSingleObject(pi.hProcess,12000)!=WAIT_OBJECT_0) { TerminateProcess(pi.hProcess,1); return false; }
    DWORD code=1;
    char buf[8192]{};
    bool ok=false;
    if(GetExitCodeProcess(pi.hProcess,&code) && !code) {
        DWORD got=0;
        n=0;
        while(n<sizeof(buf) && ReadFile(reader.h,buf+n,(DWORD)sizeof(buf)-n,&got,nullptr) && got) n+=got;
        std::string_view data(buf,n);
        auto pos=data.find("\npassword=");
        if(pos!=data.npos) {
            data.remove_prefix(pos+10);
            data=data.substr(0,data.find_first_of("\r\n"));
            wstring value(data.begin(),data.end());
            ok=auth.set(value);
            SecureZeroMemory(value.data(),value.size()*sizeof(wchar_t));
        }
    }
    SecureZeroMemory(buf,sizeof(buf));
    return ok;
}

using Version=std::array<int,3>;
inline Version Parse(std::wstring_view tag) {
    Version v{};
    if(!tag.starts_with(L"v")) return {};
    tag.remove_prefix(1);
    for(int i=0;i<3;i++) {
        auto end=tag.find(L'.');
        if((i==2)!=(end==tag.npos)) return {};
        auto field=tag.substr(0,end);
        if(field.empty() || field.size()>6 || (field.size()>1 && field[0]==L'0')) return {};
        for(auto ch:field) {
            if(ch<L'0'||ch>L'9') return {};
            v[i]=v[i]*10+ch-L'0';
        }
        if(i<2) tag.remove_prefix(end+1);
    }
    return v;
}
struct Release {
    wstring tag,digest;
    UINT64 id=0;
    DWORD size=0;
    bool valid() const {
        return id && size && size<=limit && digest.starts_with(L"sha256:") && digest.size()==71 &&
            digest.find_first_not_of(L"0123456789abcdefABCDEF",7)==wstring::npos;
    }
};
inline Release Latest(const JsonArray& releases) {
    Release best;
    for(auto item:releases) {
        auto r=item.GetObject();
        if(r.GetNamedBoolean(L"draft")||r.GetNamedBoolean(L"prerelease")) continue;
        wstring tag=r.GetNamedString(L"tag_name").c_str();
        if(Parse(tag)<=Parse(best.tag)) continue;
        best={tag,{}};
        for(auto val:r.GetNamedArray(L"assets")) {
            auto a=val.GetObject();
            if(a.GetNamedString(L"name")!=L"TinyLaunch.exe" || a.GetNamedString(L"state")!=L"uploaded") continue;
            auto id=a.GetNamedNumber(L"id"),size=a.GetNamedNumber(L"size");
            if(id>0 && id<9007199254740992. && size>0 && size<=limit) {
                best.id=(UINT64)id; best.size=(DWORD)size;
                if(a.HasKey(L"digest") && a.GetNamedValue(L"digest").ValueType()==JsonValueType::String)
                    best.digest=a.GetNamedString(L"digest").c_str();
            }
        }
    }
    return best;
}
inline bool ReadBody(HINTERNET request,std::string& bytes,DWORD cap) {
    char buffer[16384];DWORD n=0;
    do {
        if(!WinHttpReadData(request,buffer,sizeof(buffer),&n) || bytes.size()+n>cap) return false;
        bytes.append(buffer,n);
    } while(n);
    return true;
}
inline bool Download(HINTERNET session,HINTERNET github,const Auth& auth,const Release& release,std::string& bytes) {
    Internet req{};
    wstring path=wstring(api)+L"/assets/"+std::to_wstring(release.id);
    auto headers=auth.headers+L"Accept: application/octet-stream\r\n";
    DWORD status=agysetup::Request(github,path.c_str(),headers.c_str(),req);
    SecureZeroMemory(headers.data(),headers.size()*sizeof(wchar_t));
    if(status==200) return ReadBody(req.h,bytes,release.size);
    if(status!=302) return false;
    wchar_t url[8192]{};DWORD len=sizeof(url);
    if(!WinHttpQueryHeaders(req.h,WINHTTP_QUERY_LOCATION,nullptr,url,&len,nullptr)) return false;
    // Never forward GitHub authentication to a redirect destination.
    for(auto host:{L"release-assets.githubusercontent.com",L"objects.githubusercontent.com"}) {
        wstring prefix=wstring(L"https://")+host+L"/";
        if(!std::wstring_view(url).starts_with(prefix)) continue;
        Internet cdn{WinHttpConnect(session,host,443,0)},asset{};
        return cdn.h && agysetup::Request(cdn.h,url+prefix.size()-1,nullptr,asset)==200 &&
            ReadBody(asset.h,bytes,release.size);
    }
    return false;
}
inline bool Verify(const Release& release,const std::string& bytes) {
    if(!release.valid() || bytes.size()!=release.size || !bytes.starts_with("MZ")) return false;
    BYTE hash[32];DWORD n=sizeof(hash);
    if(!CryptHashCertificate2(L"SHA256",0,nullptr,(const BYTE*)bytes.data(),release.size,hash,&n)||n!=32) return false;
    wchar_t hex[65]{};
    for(int i=0;i<32;i++) swprintf_s(hex+2*i,3,L"%02x",hash[i]);
    return !_wcsicmp(hex,release.digest.c_str()+7);
}
struct Check {
    wstring message;
    Release release;
    std::string bytes;
    void run() {
        Auth auth;
        Authorize(auth);
        Internet session{WinHttpOpen(L"TinyLaunch Update",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
        message=L"无法连接 GitHub，请检查网络和系统代理。";
        if(!session.h) return;
        WinHttpSetTimeouts(session.h,5000,7000,10000,15000);
        Internet github{WinHttpConnect(session.h,L"api.github.com",443,0)},req{};
        if(!github.h) return;
        auto path=wstring(api)+L"?per_page=100";
        DWORD status=agysetup::Request(github.h,path.c_str(),auth.headers.c_str(),req);
        if(!status) return;
        if(status!=200) {
            message=L"GitHub 返回 "+std::to_wstring(status)+L"。请确认本机 Git 已登录并有私有仓库读取权限。";
            return;
        }
        std::string body;
        message=L"无法读取 GitHub 发布信息。";
        if(!ReadBody(req.h,body,8*1024*1024)) return;
        release=Latest(JsonArray::Parse(winrt::to_hstring(body)));
        if(release.tag.empty()) {message=L"未找到正式版。";return;}
        if(Parse(release.tag)<=Parse(version)) { message=L"当前已是最新版本。";return; }
        if(!release.valid()) { message=release.tag+L" 缺少 TinyLaunch.exe 或 SHA-256 校验信息。";return; }
        std::string data;
        message=L"下载失败或校验不通过，已保留当前版本。";
        if(!Download(session.h,github.h,auth,release,data)||!Verify(release,data)) return;
        bytes.swap(data);
    }
};

inline bool StartExe(const wstring& path,const wstring& args,PROCESS_INFORMATION& pi) {
    STARTUPINFOW si{sizeof(si)};
    auto cmd=L"\""+path+L"\" --background"+args;
    return CreateProcessW(path.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,
        std::filesystem::path(path).parent_path().c_str(),&si,&pi)!=FALSE;
}
// Move the running image aside on the same volume. No scripts or elevated helper.
inline bool Swap(const wstring& path,const Check& update) {
    if(Parse(update.release.tag)<=Parse(version) || !Verify(update.release,update.bytes)) return false;
    auto stage=path+L".update-"+std::to_wstring(GetCurrentProcessId());
    auto backup=path+L".previous";
    {
        FileHandle file{CreateFileW(stage.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr)};
        if(file.h==INVALID_HANDLE_VALUE) return false;
        DWORD written=0;
        bool ok=WriteFile(file.h,update.bytes.data(),update.release.size,&written,nullptr) &&
            written==update.release.size && FlushFileBuffers(file.h);
        CloseHandle(file.h);file.h=nullptr;
        if(!ok) {DeleteFileW(stage.c_str());return false;}
    }
    if(!MoveFileExW(path.c_str(),backup.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(stage.c_str());return false;
    }
    if(!MoveFileExW(stage.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH)) {
        MoveFileExW(backup.c_str(),path.c_str(),MOVEFILE_WRITE_THROUGH);
        DeleteFileW(stage.c_str());return false;
    }
    return true;
}
inline wstring EventName(DWORD pid) {
    return L"Local\\TinyLaunch.Started."+std::to_wstring(pid);
}
inline wstring restartTag,failedTag;
inline void Acknowledge(const wchar_t* command) {
    constexpr std::wstring_view prefix=L"--background --updated ";
    std::wstring_view args(command);
    constexpr std::wstring_view rollback=L"--background --rollback ";
    if(args.starts_with(rollback)) {failedTag=args.substr(rollback.size());return;}
    if(!args.starts_with(prefix)) return;
    args.remove_prefix(prefix.size());
    auto pos=args.find(L' ');
    if(pos==args.npos || args.substr(pos+1)!=version) return;
    auto pid=wcstoul(args.data(),nullptr,10);
    FileHandle ready{OpenEventW(EVENT_MODIFY_STATE,FALSE,EventName(pid).c_str())};
    if(ready.h) SetEvent(ready.h);
}
inline bool Restart(const wstring& path,const wstring& tag,bool notify=true) {
    auto pid=GetCurrentProcessId();
    FileHandle ready{CreateEventW(nullptr,TRUE,FALSE,EventName(pid).c_str())};
    PROCESS_INFORMATION pi{};
    if(ready.h && StartExe(path,L" --updated "+std::to_wstring(pid)+L" "+tag,pi)) {
        FileHandle process{pi.hProcess},thread{pi.hThread};
        HANDLE wait[]={pi.hProcess,ready.h};
        if(WaitForMultipleObjects(2,wait,FALSE,30000)==WAIT_OBJECT_0+1 &&
           WaitForSingleObject(pi.hProcess,1500)==WAIT_TIMEOUT) return true;
        if(WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess,1);
            WaitForSingleObject(pi.hProcess,5000);
        }
    }
    auto backup=path+L".previous";
    if(MoveFileExW(backup.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)
       && StartExe(path,L" --rollback "+tag,pi)) {
        CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
        if(notify) MessageBoxW(nullptr,L"新版启动失败，已恢复上一版。请检查发布版本号和程序。",L"轻启更新",MB_ICONWARNING);
    } else if(notify) MessageBoxW(nullptr,L"更新未能启动。请检查程序目录和 .previous 备份。",L"轻启更新",MB_ICONERROR);
    return false;
}

struct Job {
    Check check;
    std::atomic<bool> done=false;
};
inline std::shared_ptr<Job> job;
inline bool manual=false,install=false;

inline constexpr UINT poll=832;
inline void Begin(HWND owner,bool user) {
    if(job) {manual|=user;return;}
    if(!user && !enabled) return;
    try {
        job=std::make_shared<Job>();
        manual=user;
        std::thread([state=job]{
            try {
                winrt::init_apartment();
                state->check.run();
                winrt::uninit_apartment();
            } catch(...) {state->check.message=L"无法读取更新信息，请稍后重试。";}
            state->done=true;
        }).detach();
        SetTimer(owner,poll,500,nullptr);
    } catch(...) {job.reset();}
}
inline void Poll(HWND owner,HWND dialog,bool busy,const wstring& exe) {
    if(!job || !job->done) return;
    auto& result=job->check;
    if(manual) {
        manual=false;
        if(dialog) SetDlgItemTextW(dialog,138,L"检查更新");
        auto title=wstring(L"轻启 · ")+version;
        if(result.bytes.empty()) {
            auto msg=result.message;
            job.reset();KillTimer(owner,poll);
            MessageBoxW(dialog?dialog:owner,msg.c_str(),title.c_str(),MB_OK|MB_ICONINFORMATION);
            return;
        }
        // Do not let nested modal message loops install an update.
        KillTimer(owner,poll);
        auto prompt=L"发现新版 "+result.release.tag+L"，已通过 SHA-256 校验。\n关闭设置和启动面板后重启轻启并安装？";
        if(MessageBoxW(dialog?dialog:owner,prompt.c_str(),title.c_str(),MB_YESNO|MB_ICONQUESTION)!=IDYES) {
            job.reset();install=false;return;
        }
        install=true;
        SetTimer(owner,poll,500,nullptr);
        return;
    }
    if(!result.bytes.empty() && (install || (enabled && result.release.tag!=failedTag))) {
        if(busy) { SetTimer(owner,poll,2000,nullptr); return; }
        if(Swap(exe,result)) {
            restartTag=result.release.tag;
            KillTimer(owner,tick);
            KillTimer(owner,poll);
            job.reset();
            DestroyWindow(owner);
            return;
        }
        if(install) {
            KillTimer(owner,poll);
            MessageBoxW(owner,L"无法替换程序，请检查安装目录写入权限。",L"轻启更新",MB_ICONWARNING);
        }
    }
    job.reset();install=false;KillTimer(owner,poll);
}
}
