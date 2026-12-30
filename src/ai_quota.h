#pragma once
#include <appmodel.h>
#include "agy_signature.h"
#include <filesystem>
#include <sstream>
#pragma comment(lib,"crypt32.lib")
#include <roapi.h>
#include <thread>
#include <mutex>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#pragma comment(lib,"windowsapp.lib")

namespace quota {
using namespace winrt::Windows::Data::Json;
using std::wstring;
struct Reading {
    int percent=-1;
    wstring detail;
    bool stale=false;
    bool loginRequired=false;
    int byPeriod[2]={-1,-1}; // Weekly, five-hour. Missing periods stay unavailable.
};
inline bool fiveHour[2]={false,false};
inline Reading cache[2];
inline std::mutex guard;
inline std::thread workers[2];
inline HANDLE cancel=nullptr;
inline bool enabled[2]={false,false};
inline int interval=60;
inline Reading Get(int i) { std::lock_guard lock(guard); return cache[i]; }
inline wstring Expand(const wchar_t* pattern) {
    wchar_t path[32768]{};
    DWORD n=ExpandEnvironmentStringsW(pattern,path,32768);
    return n && n<=32768 ? path:L"";
}
inline bool File(const wstring& path) {
    auto attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && !(attr&FILE_ATTRIBUTE_DIRECTORY);
}
inline wstring LocalGoogle() {
    wchar_t path[32768]{};
    DWORD n=GetModuleFileNameW(nullptr,path,32768);
    if(!n || n>=32768) return {};
    return (std::filesystem::path(path).parent_path()/L"agy.exe").wstring();
}
// Only use the exact verified Google binary shipped in the portable folder.
inline bool VerifiedGoogle(const wstring& file) {
    HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
    if(h==INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    bool valid=false;
    if(GetFileInformationByHandle(h,&info) && !info.nFileSizeHigh && info.nFileSizeLow==334714944) {
        static std::mutex m;
        std::lock_guard lock(m);
        static BY_HANDLE_FILE_INFORMATION last{};
        if(last.dwVolumeSerialNumber==info.dwVolumeSerialNumber && last.nFileIndexLow==info.nFileIndexLow &&
           last.nFileIndexHigh==info.nFileIndexHigh && CompareFileTime(&last.ftLastWriteTime,&info.ftLastWriteTime)==0)
            valid=true;
        else if(auto map=CreateFileMappingW(h,nullptr,PAGE_READONLY,0,0,nullptr)) {
            if(auto data=MapViewOfFile(map,FILE_MAP_READ,0,0,0)) {
                BYTE hash[32]; DWORD bytes=sizeof(hash);
                constexpr BYTE expected[]={0x65,0xbe,0x95,0xb0,0x87,0xd2,0x5a,0x79,0xa0,0x54,0x54,0xa0,0xec,0xf2,0x0c,0x55,
                    0xf1,0x72,0x68,0xf1,0x62,0xf9,0x5f,0x90,0x8c,0xe9,0x26,0xac,0xc3,0x37,0x99,0x54};
                valid=CryptHashCertificate2(L"SHA256",0,nullptr,(const BYTE*)data,info.nFileSizeLow,hash,&bytes) &&
                    bytes==sizeof(expected) && !memcmp(hash,expected,bytes);
                if(valid) last=info;
                UnmapViewOfFile(data);
            }
            CloseHandle(map);
        }
    }
    CloseHandle(h);
    return valid;
}
inline bool TrustedGoogle(const wstring& path) {
    return File(path) && (VerifiedGoogle(path) || agysetup::SignedByGoogle(path));
}
inline wstring preferredCodex; // Protected by guard. Never persist a path across machines.
inline void PreferCodex(std::vector<wstring>& paths,const wstring& preferred) {
    auto it=std::find_if(paths.begin(),paths.end(),[&](const auto& p){return !_wcsicmp(p.c_str(),preferred.c_str());});
    if(it!=paths.end()) std::rotate(paths.begin(),it,it+1);
}
inline std::vector<wstring> CodexPaths(bool packageOnly=false) {
    std::vector<wstring> paths;
    auto add=[&](const wstring& file) {
        if(!File(file) || !std::filesystem::path(file).is_absolute()) return;
        for(auto& p:paths) if(!_wcsicmp(p.c_str(),file.c_str())) return;
        paths.push_back(file);
    };
    wchar_t path[32768]{};
    UINT32 count=0,size=0;
    auto family=L"OpenAI.Codex_2p2nqsd0c76g0";
    if(GetPackagesByPackageFamily(family,&count,nullptr,&size,nullptr)==ERROR_INSUFFICIENT_BUFFER) {
        std::vector<PWSTR> names(count);
        std::vector<wchar_t> data(size);
        if(!GetPackagesByPackageFamily(family,&count,names.data(),&size,data.data()))
            for(auto name:names) {
                UINT32 length=32768;
                if(name && !GetPackagePathByFullName(name,&length,path)) {
                    auto file=wstring(path)+L"\\app\\resources\\codex.exe";
                    add(file);
                }
            }
    }
    if(packageOnly) return paths;
    auto addCli=[&](const wstring& file) {
        if(!File(file)) return;
        for(const auto& p:paths) if(!_wcsicmp(p.c_str(),file.c_str())) return;
        if(agysetup::SignedBy(file,L"OpenAI OpCo, LLC") || agysetup::SignedBy(file,L"OpenAI, LLC")) add(file);
    };
    for(auto pat:{L"%LOCALAPPDATA%\\Programs\\Codex\\resources\\codex.exe",L"%ProgramFiles%\\Codex\\resources\\codex.exe",
                  L"%USERPROFILE%\\.local\\bin\\codex.exe",L"%USERPROFILE%\\.cargo\\bin\\codex.exe",
                  L"%APPDATA%\\npm\\node_modules\\@openai\\codex\\node_modules\\@openai\\codex-win32-x64\\vendor\\x86_64-pc-windows-msvc\\codex\\codex.exe",
                  L"%APPDATA%\\npm\\node_modules\\@openai\\codex\\vendor\\x86_64-pc-windows-msvc\\codex\\codex.exe"})
        addCli(Expand(pat));
    // Additional PATH entries must be absolute, local and signed by OpenAI.
    DWORD length=GetEnvironmentVariableW(L"PATH",path,32768);
    if(length && length<32768) {
        std::wistringstream dirs(path);
        for(wstring dir;std::getline(dirs,dir,L';');) {
            if(dir.size()>=2 && dir.front()==L'"' && dir.back()==L'"') dir=dir.substr(1,dir.size()-2);
            std::filesystem::path root(dir);
            if(!root.is_absolute() || dir.starts_with(L"\\\\") || GetDriveTypeW(root.root_path().c_str())!=DRIVE_FIXED) continue;
            for(const auto& rel:{L"codex.exe",L"node_modules\\@openai\\codex\\node_modules\\@openai\\codex-win32-x64\\vendor\\x86_64-pc-windows-msvc\\codex\\codex.exe"}) {
                addCli((root/rel).wstring());
            }
        }
    }
    std::lock_guard lock(guard);
    PreferCodex(paths,preferredCodex);
    return paths;
}
inline wstring Executable(int i) {
    if(!i) {
        auto paths=CodexPaths();
        return paths.empty()?wstring{}:paths.front();
    }
    wchar_t path[32768]{};
    auto local=LocalGoogle();
    if(TrustedGoogle(local)) return local;
    if(!local.empty()) {
        auto legacy=(std::filesystem::path(local).parent_path()/L"tools"/L"agy.exe").wstring();
        if(TrustedGoogle(legacy)) return legacy;
    }
    DWORD n=ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\agy\\bin\\agy.exe",path,32768);
    if(n && n<=32768 && File(path)) return path;
    for(auto pat:{L"%USERPROFILE%\\.local\\bin\\agy.exe",L"%LOCALAPPDATA%\\Programs\\antigravity\\resources\\bin\\agy.exe",
                  L"%USERPROFILE%\\.agy\\bin\\agy.exe",L"%ProgramFiles%\\Antigravity\\resources\\bin\\agy.exe"})
        if(auto candidate=Expand(pat); File(candidate)) return candidate;
    DWORD length=GetEnvironmentVariableW(L"PATH",path,32768);
    if(!length || length>=32768) return {};
    wchar_t result[32768];
    n=SearchPathW(path,L"agy.exe",nullptr,32768,result,nullptr);
    if(!n || n>=32768) return {};
    if(_wcsicmp(result,LocalGoogle().c_str())==0 && !TrustedGoogle(result)) return {};
    return result;
}
 struct Handle {
    HANDLE h=nullptr;
    ~Handle(){close();}
    void close(){ if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); h=nullptr; }
};
// Use only CLI stdout. Neither credentials nor raw responses are written to disk.
inline thread_local wstring failure;
inline void SetupStatus(wstring text) {
    std::lock_guard lock(guard);
    cache[1]=Reading{-1,text};
}
inline std::string Run(int i,const wstring& file,bool status=false,bool install=false,DWORD* launchError=nullptr) {
    if(launchError) *launchError=ERROR_SUCCESS;
    failure=L"无法初始化命令行通信";
    SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
    Handle input,writer,reader,output,err,child,thread,job;
    if(!CreatePipe(&input.h,&writer.h,&sa,0) || !CreatePipe(&reader.h,&output.h,&sa,0) ||
       !SetHandleInformation(writer.h,HANDLE_FLAG_INHERIT,0) || !SetHandleInformation(reader.h,HANDLE_FLAG_INHERIT,0)) return {};
    err.h=CreateFileW(L"NUL",GENERIC_WRITE,FILE_SHARE_WRITE|FILE_SHARE_READ,&sa,OPEN_EXISTING,0,nullptr);
    STARTUPINFOEXW startup{};
    auto& si=startup.StartupInfo;
    si.cb=sizeof(startup);
    SIZE_T bytes=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
    std::vector<unsigned char> storage(bytes);
    startup.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if(!InitializeProcThreadAttributeList(startup.lpAttributeList,1,0,&bytes)) return {};
    struct Attributes {
        LPPROC_THREAD_ATTRIBUTE_LIST list;
        ~Attributes(){ DeleteProcThreadAttributeList(list); }
    } attrs{startup.lpAttributeList};
    HANDLE handles[]={input.h,output.h,err.h};
    if(!UpdateProcThreadAttribute(attrs.list,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,handles,sizeof(handles),nullptr,nullptr)) return {};
    si.dwFlags=STARTF_USESTDHANDLES; si.hStdInput=input.h; si.hStdOutput=output.h; si.hStdError=err.h;
    PROCESS_INFORMATION pi{};
    wstring cmd=L"\""+file+L"\""+(i?(status?L" login --status":L" usage --json"):(status?L" login status":L" app-server"));
    if(install) cmd=L"\""+file+L"\" --install-agy";
    job.h=CreateJobObjectW(nullptr,nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if(!job.h || !SetInformationJobObject(job.h,JobObjectExtendedLimitInformation,&limits,sizeof(limits))) return {};
    wchar_t cwd[MAX_PATH]{};
    GetSystemDirectoryW(cwd,MAX_PATH);
    if(!CreateProcessW(file.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW|CREATE_SUSPENDED|EXTENDED_STARTUPINFO_PRESENT,nullptr,cwd,&si,&pi)) {
        const DWORD error=GetLastError();
        if(launchError) *launchError=error;
        failure=L"启动失败，Windows 错误 "+std::to_wstring(error); return {};
    }
    failure=L"命令行启动后未响应";
    child.h=pi.hProcess; thread.h=pi.hThread;
    if(!AssignProcessToJobObject(job.h,child.h)) { TerminateProcess(child.h,1); return {}; }
    ResumeThread(thread.h); input.close(); output.close();
    auto send=[&](const char* s){ DWORD written=0; return WriteFile(writer.h,s,(DWORD)strlen(s),&written,nullptr) && written==strlen(s); };
    if(i || status) writer.close();
    else if(!send(R"({"id":1,"method":"initialize","params":{"clientInfo":{"name":"TinyLaunch","version":"1"}}})" "\n")) return {};
    std::string data;
    auto start=GetTickCount64();
    bool done=false;
    while(GetTickCount64()-start<(install?3600000:status?8000:35000) && data.size()<1024*1024 && WaitForSingleObject(cancel,install?200:25)==WAIT_TIMEOUT) {
        DWORD count=0;
        if(!PeekNamedPipe(reader.h,nullptr,0,nullptr,&count,nullptr) || !count) {
            if(done) {
                DWORD code=1; GetExitCodeProcess(child.h,&code);
                if(install) {
                    switch(code) {
                    case 0: return "installed";
                    case 10: failure=L"无法获取 Google 发布清单，请检查网络和代理"; break;
                    case 11: failure=L"Google CLI 下载中断，稍后自动续传"; break;
                    case 12: failure=L"无法写入 agy 目录，请检查磁盘空间和权限"; break;
                    case 13: failure=L"下载内容 SHA-512 校验失败，已丢弃"; break;
                    case 14: failure=L"Google 数字签名校验失败，已取消安装"; break;
                    default: failure=L"安装失败，退出码 "+std::to_wstring(code);
                    }
                    return {};
                }
                if(status) return code==0?"ok":code==1?"login":"";
                failure=L"命令行未返回额度，退出码 "+std::to_wstring(code);
                return i && !code ? data:"";
            }
            done=WaitForSingleObject(child.h,0)==WAIT_OBJECT_0;
            continue;
        }
        char buf[8192]; DWORD got=0;
        if(!ReadFile(reader.h,buf,std::min<DWORD>(sizeof(buf),count),&got,nullptr)) break;
        data.append(buf,got);
        if(install) {
            auto end=data.rfind('\n');
            if(end!=data.npos) {
                auto begin=end?data.rfind('\n',end-1):data.npos;
                auto mb=atoi(data.c_str()+(begin==data.npos?0:begin+1));
                SetupStatus(mb==9998?L"正在通过 GitHub CLI 获取反重力组件…":
                    mb==9997?L"正在连接 Google 官方下载源…":
                    mb==9999?L"正在校验 Google CLI 文件和数字签名…":
                    L"正在下载 Google CLI，已下载 "+std::to_wstring(mb)+L" MiB");
                data.erase(0,end+1);
            }
            continue;
        }
        if(i || status) continue;
        size_t end;
        while((end=data.find('\n'))!=std::string::npos) {
            auto line=data.substr(0,end); data.erase(0,end+1);
            JsonObject obj{nullptr};
            if(!JsonObject::TryParse(winrt::to_hstring(line),obj)) continue;
            double id=obj.GetNamedNumber(L"id",0);
            if(id==1 && !send(R"({"method":"initialized"})" "\n" R"({"id":2,"method":"account/rateLimits/read","params":{}})" "\n")) return {};
            if(id==2) return line;
        }
    }
    failure=install?L"下载超时，稍后自动续传":L"查询超时或响应过大，请检查网络和代理";
    return {};
}

inline void Add(Reading& r,double percent,wstring label,int minutes,bool taskbar=true) {
    if(!(percent>=0 && percent<=100)) return;
    int p=(int)std::lround(percent);
    if(!r.detail.empty()) r.detail+=L"\r\n";
    r.detail+=label+L"  "+std::to_wstring(p)+L"%";
    if(!taskbar) return;
    if(r.percent<0 || p<r.percent) r.percent=p;
    if(minutes==10080 || minutes==300) {
        auto& value=r.byPeriod[minutes==300];
        if(value<0 || p<value) value=p;
    }
}
inline Reading Codex(const std::string& text) {
    Reading r;
    auto obj=JsonObject::Parse(winrt::to_hstring(text));
    if(obj.HasKey(L"error")) {
        auto msg=wstring(obj.GetNamedObject(L"error").GetNamedString(L"message",L""));
        if(msg.find(L"401")!=wstring::npos || msg.find(L"login")!=wstring::npos || msg.find(L"not authenticated")!=wstring::npos)
            { r.detail=L"请登录 Codex"; r.loginRequired=true; }
        else failure=L"Codex 接口错误 "+std::to_wstring((int)obj.GetNamedObject(L"error").GetNamedNumber(L"code",0));
        return r;
    }
    auto result=obj.GetNamedObject(L"result");
    auto limits=result;
    if(result.HasKey(L"rateLimits") && result.GetNamedValue(L"rateLimits").ValueType()==JsonValueType::Object)
        limits=result.GetNamedObject(L"rateLimits");
    if(result.HasKey(L"rateLimitsByLimitId") && result.GetNamedValue(L"rateLimitsByLimitId").ValueType()==JsonValueType::Object) {
        auto all=result.GetNamedObject(L"rateLimitsByLimitId");
        if(all.HasKey(L"codex") && all.GetNamedValue(L"codex").ValueType()==JsonValueType::Object)
            limits=all.GetNamedObject(L"codex");
    }
    for(auto k:{L"primary",L"secondary"}) {
        if(!limits.HasKey(k) || limits.GetNamedValue(k).ValueType()!=JsonValueType::Object) continue;
        auto w=limits.GetNamedObject(k);
        int mins=(int)w.GetNamedNumber(L"windowDurationMins",0);
        auto label=mins==10080?wstring(L"每周"):mins==300?wstring(L"5 小时"):std::to_wstring(mins)+L" 分钟";
        double reset=w.GetNamedNumber(L"resetsAt",0);
        if(reset>0 && reset<32503680000.) {
            time_t t=(time_t)reset; tm local{}; wchar_t buf[64]{};
            if(!localtime_s(&local,&t)) { wcsftime(buf,64,L"  ·  %m/%d %H:%M 重置",&local); label+=buf; }
        }
        Add(r,100-w.GetNamedNumber(L"usedPercent",-1),label,mins);
    }
    return r;
}
inline Reading Google(const std::string& data) {
    Reading r;
    auto root=JsonObject::Parse(winrt::to_hstring(data));
    auto groups=root.GetNamedObject(L"command").GetNamedObject(L"data").GetNamedArray(L"groups");
    for(auto group:groups) {
        auto g=group.GetObject();
        wstring name=g.GetNamedString(L"name",L"AG").c_str();
        if(name==L"Gemini Models") name=L"Gemini";
        if(name==L"Claude and GPT models") name=L"Claude/GPT";
        for(auto bucket:g.GetNamedArray(L"buckets")) {
            auto b=bucket.GetObject();
            wstring period=b.GetNamedString(L"window",L"").c_str();
            int minutes=period==L"weekly"?10080:period==L"5h"?300:0;
            if(period==L"weekly") period=L"每周";
            if(period==L"5h") period=L"5 小时";
            auto label=name+L" "+period;
            auto iso=b.GetNamedString(L"reset_time",L"");
            tm utc{};
            if(swscanf_s(iso.c_str(),L"%d-%d-%dT%d:%d:%d",&utc.tm_year,&utc.tm_mon,&utc.tm_mday,&utc.tm_hour,&utc.tm_min,&utc.tm_sec)==6 && iso.back()==L'Z') {
                utc.tm_year-=1900; --utc.tm_mon;
                time_t t=_mkgmtime(&utc); tm local{}; wchar_t buf[64]{};
                if(t>0 && !localtime_s(&local,&t)) { wcsftime(buf,64,L"  ·  %m/%d %H:%M 重置",&local); label+=buf; }
            }
            // Keep other groups in the detail dialog only.
            wstring id=b.GetNamedString(L"id",L"").c_str();
            bool gemini=_wcsicmp(name.c_str(),L"Gemini")==0 || _wcsnicmp(id.c_str(),L"gemini-",7)==0;
            Add(r,b.GetNamedNumber(L"remaining_fraction",-1)*100,label,minutes,gemini);
        }
    }
    return r;
}
inline time_t IsoTime(const wstring& iso) {
    tm t{};
    if(iso.empty() || iso.back()!=L'Z' || swscanf_s(iso.c_str(),L"%d-%d-%dT%d:%d:%d",
        &t.tm_year,&t.tm_mon,&t.tm_mday,&t.tm_hour,&t.tm_min,&t.tm_sec)!=6) return 0;
    if(t.tm_year<2020 || t.tm_year>3000) return 0;
    t.tm_year-=1900; --t.tm_mon;
    return _mkgmtime(&t);
}
inline Reading SnapshotLine(std::string_view line,time_t now,time_t& newest) {
    Reading r;
    if(line.size()>65536 || line.find("token_count")==line.npos || line.find("rate_limits")==line.npos) return r;
    auto event=JsonObject::Parse(winrt::to_hstring(std::string(line)));
    if(event.GetNamedString(L"type",L"")!=L"event_msg") return r;
    auto payload=event.GetNamedObject(L"payload");
    if(payload.GetNamedString(L"type",L"")!=L"token_count") return r;
    auto limits=payload.GetNamedObject(L"rate_limits");
    if(limits.GetNamedString(L"limit_id",L"codex")!=L"codex") return r;
    time_t stamp=IsoTime(event.GetNamedString(L"timestamp",L"").c_str());
    if(stamp<=newest || stamp>now+300 || now-stamp>86400) return r;
    for(auto k:{L"primary",L"secondary"}) {
        if(!limits.HasKey(k) || limits.GetNamedValue(k).ValueType()!=JsonValueType::Object) continue;
        auto w=limits.GetNamedObject(k);
        int mins=(int)w.GetNamedNumber(L"window_minutes",0);
        if(mins!=300 && mins!=10080) continue;
        time_t reset=(time_t)w.GetNamedNumber(L"resets_at",0);
        if(reset<=now) continue;
        tm local{}; wchar_t buf[56]{};
        if(!localtime_s(&local,&reset)) wcsftime(buf,56,L"  ·  %m/%d %H:%M 重置",&local);
        Add(r,100-w.GetNamedNumber(L"used_percent",-1),wstring(mins==300?L"5 小时":L"每周")+buf,mins);
    }
    if(r.percent>=0) {
        newest=stamp;
        tm local{}; wchar_t buf[72]{};
        if(!localtime_s(&local,&stamp)) wcsftime(buf,72,L"本机记录 %m/%d %H:%M（账号未核实）\r\n",&local);
        r.detail=buf+r.detail; r.stale=true;
    }
    return r;
}
// Inspect only recent event tails, never persist log contents.
inline Reading RecentCodex() {
    using namespace std::filesystem;
    auto home=Expand(L"%CODEX_HOME%");
    if(home.empty() || home==L"%CODEX_HOME%") home=Expand(L"%USERPROFILE%\\.codex");
    time_t now=time(nullptr),newest=0;
    Reading best;
    std::vector<std::pair<file_time_type,path>> files;
    for(int day=0;day<3;++day) {
        time_t date=now-day*86400;
        tm local{}; wchar_t folder[32]{};
        localtime_s(&local,&date); wcsftime(folder,32,L"%Y\\%m\\%d",&local);
        std::error_code ec;
        directory_iterator it(path(home)/L"sessions"/folder,ec),end;
        for(;!ec && it!=end;it.increment(ec)) {
            const auto& f=*it;
            if(f.path().extension()!=L".jsonl" || !f.path().filename().wstring().starts_with(L"rollout-")) continue;
            auto modified=f.last_write_time(ec);
            if(!ec && modified>file_time_type::clock::now()-std::chrono::hours(25)) files.emplace_back(modified,f.path());
        }
    }
    std::sort(files.rbegin(),files.rend());
    for(size_t i=0;i<files.size() && i<8;++i) {
        if(cancel && WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT) break;
        Handle f;
        f.h=CreateFileW(files[i].second.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        LARGE_INTEGER size{};
        if(f.h==INVALID_HANDLE_VALUE || !GetFileSizeEx(f.h,&size)) continue;
        size.QuadPart=std::max<LONGLONG>(0,size.QuadPart-1024*1024);
        if(!SetFilePointerEx(f.h,size,nullptr,FILE_BEGIN)) continue;
        std::string data(1024*1024,0); DWORD got=0;
        if(!ReadFile(f.h,data.data(),(DWORD)data.size(),&got,nullptr)) continue;
        data.resize(got);
        size_t end=data.size();
        while(end) {
            auto pos=data.rfind('\n',end-1);
            auto start=pos==data.npos?0:pos+1;
            try {
                auto row=SnapshotLine(std::string_view(data).substr(start,end-start),now,newest);
                if(row.percent>=0) { best=row; break; }
            } catch(...) {}
            if(!start) break;
            end=pos;
        }
    }
    return best;
}
inline ULONGLONG retryAfter=0;
inline wstring installFailure;
inline void RememberCodex(const wstring& file) {
    std::lock_guard lock(guard);
    preferredCodex=file;
}
template<class Launch>
inline std::string LaunchCodex(const std::vector<wstring>& paths,wstring& exe,Launch launch) {
    exe.clear();
    wstring errors;
    for(const auto& path:paths) {
        if(cancel && WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT) return {};
        DWORD error=0;
        auto data=launch(path,error);
        if(!error) {
            exe=path;
            return data;
        }
        if(!errors.empty()) errors+=L"\r\n";
        errors+=error==ERROR_ACCESS_DENIED?L"Windows 拒绝访问（错误 5）":L"启动失败，Windows 错误 "+std::to_wstring(error);
        errors+=L"\r\n"+path;
    }
    failure=paths.empty()?L"未找到 Codex，请安装并登录桌面端":
        errors+L"\r\n请检查应用执行权限，或安装官方 Codex CLI 后刷新。";
    return {};
}
inline Reading Query(int i) {
    wstring exe;
    std::string data;
    if(WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT) return {};
    if(!i) {
        data=LaunchCodex(CodexPaths(),exe,[](const wstring& path,DWORD& error){
            return Run(0,path,false,false,&error);
        });
    } else {
        exe=Executable(1);
        if(exe.empty()) {
            if(GetTickCount64()<retryAfter) return {-1,installFailure};
            wchar_t self[32768]{};
            DWORD len=GetModuleFileNameW(nullptr,self,32768);
            if(!len || len>=32768) return {-1,L"无法定位轻启程序"};
            SetupStatus(L"未检测到 agy.exe，正在准备自动安装…");
            if(Run(1,self,false,true)!="installed") {
                installFailure=failure+L"\r\n约 10 分钟后重试，或点“保存并刷新”立即重试";
                retryAfter=GetTickCount64()+600000;
                return {-1,installFailure};
            }
            exe=Executable(1);
            if(exe.empty()) return {-1,L"安装后未找到 agy.exe，请检查安全软件"};
            SetupStatus(L"Google CLI 已安装，正在查询 Gemini 额度…");
        }
    }
    if(!exe.empty()) {
        if(WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT) return {};
        if(i) data=Run(i,exe);
        if(!data.empty()) {
            failure=i?L"未返回模型额度，请确认使用 Google 账号":L"账号未返回额度，请确认使用 ChatGPT 登录";
            try {
                Reading r=i?Google(data):Codex(data);
                if(!r.detail.empty()) {
                    if(!i) RememberCodex(exe);
                    return r;
                }
            } catch(...) { failure=L"额度响应格式不兼容，请更新客户端"; }
        }
        auto cause=failure;
        if(WaitForSingleObject(cancel,0)!=WAIT_TIMEOUT) return {};
        if(Run(i,exe,true)=="login")
        {
            if(!i) RememberCodex(exe);
            Reading auth{-1,i?L"请登录 Google 账号，完成后点击保存并刷新":L"请登录 ChatGPT 账号，完成后点击保存并刷新"};
            auth.loginRequired=true;
            return auth;
        }
        failure=cause;
    }
    if(!i && WaitForSingleObject(cancel,0)==WAIT_TIMEOUT) {
        auto local=RecentCodex();
        if(local.percent>=0) { local.detail+=L"\r\n"+failure; return local; }
    }
    Reading error{-1,failure};
    error.stale=true;
    return error;
}
inline void Stop() {
    if(cancel) SetEvent(cancel);
    for(auto& worker:workers) if(worker.joinable()) worker.join();
    if(cancel) CloseHandle(cancel);
    cancel=nullptr;
}
inline void Start() {
    Stop();
    retryAfter=0;
    for(auto& r:cache) r={};
    if(!enabled[0] && !enabled[1]) return;
    cancel=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!cancel) return;
    try {
        for(int i=0;i<2;++i) if(enabled[i]) workers[i]=std::thread([i]{
            HRESULT hr=RoInitialize(RO_INIT_MULTITHREADED);
            do {
                auto start=GetTickCount64();
                if(WaitForSingleObject(cancel,0)==WAIT_TIMEOUT) {
                    Reading next;
                    try { next=Query(i); } catch(...) {}
                    std::lock_guard lock(guard);
                    if(next.percent<0 && next.stale && cache[i].percent>=0 && !cache[i].stale) {
                        cache[i].stale=true;
                        if(!i) cache[i].detail+=L"\r\n"+next.detail;
                    }
                    else if(next.percent>=0 || !next.detail.empty()) cache[i]=next;
                    else if(cache[i].percent>=0) cache[i].stale=true;
                    else cache[i].detail=L"未取得额度，请检查网络和登录状态";
                }
                auto elapsed=GetTickCount64()-start;
                DWORD period=interval*1000;
                if(WaitForSingleObject(cancel,elapsed>=period?1000:period-(DWORD)elapsed)!=WAIT_TIMEOUT) break;
            } while(true);
            if(SUCCEEDED(hr)) RoUninitialize();
        });
    } catch(...) { Stop(); }
}
}
