#pragma once
#include <winhttp.h>
#include <wintrust.h>
#include <softpub.h>
#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"wintrust.lib")

namespace agysetup {
using std::wstring;
using namespace winrt::Windows::Data::Json;
struct Internet {
    HINTERNET h;
    ~Internet(){ if(h) WinHttpCloseHandle(h); }
};
struct FileHandle {
    HANDLE h;
    ~FileHandle(){ if(h && h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
};
inline void Progress(DWORD mb) {
    DWORD n=0;
    auto line=std::to_string(mb)+"\n";
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),line.data(),(DWORD)line.size(),&n,nullptr);
}
inline bool SignedByGoogle(const wstring& file) {
    WINTRUST_FILE_INFO info{sizeof(info)};
    info.pcwszFilePath=file.c_str();
    WINTRUST_DATA trust{sizeof(trust)};
    trust.dwUIChoice=WTD_UI_NONE;
    trust.fdwRevocationChecks=WTD_REVOKE_NONE;
    trust.dwUnionChoice=WTD_CHOICE_FILE;
    trust.pFile=&info;
    trust.dwStateAction=WTD_STATEACTION_VERIFY;
    trust.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID action=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    bool valid=false;
    if(WinVerifyTrust(nullptr,&action,&trust)==ERROR_SUCCESS) {
        auto provider=WTHelperProvDataFromStateData(trust.hWVTStateData);
        auto signer=provider?WTHelperGetProvSignerFromChain(provider,0,FALSE,0):nullptr;
        if(signer && signer->csCertChain && signer->pasCertChain[0].pCert) {
            wchar_t name[256]{};
            CertGetNameStringW(signer->pasCertChain[0].pCert,CERT_NAME_ATTR_TYPE,0,
                (void*)szOID_ORGANIZATION_NAME,name,256);
            valid=wcscmp(name,L"Google LLC")==0;
        }
    }
    trust.dwStateAction=WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr,&action,&trust);
    return valid;
}
inline bool Digest(HANDLE file,DWORD length,const wstring& expected) {
    if(!length) return false;
    FileHandle map{CreateFileMappingW(file,nullptr,PAGE_READONLY,0,0,nullptr)};
    if(!map.h) return false;
    auto bytes=(const BYTE*)MapViewOfFile(map.h,FILE_MAP_READ,0,0,0);
    if(!bytes) return false;
    BYTE hash[64]; DWORD n=sizeof(hash);
    bool ok=CryptHashCertificate2(L"SHA512",0,nullptr,bytes,length,hash,&n) && n==64;
    UnmapViewOfFile(bytes);
    if(!ok || expected.size()!=128) return false;
    wchar_t hex[129]{};
    for(int i=0;i<64;++i) swprintf_s(hex+2*i,3,L"%02x",hash[i]);
    return _wcsicmp(hex,expected.c_str())==0;
}
inline DWORD Request(HINTERNET connection,const wchar_t* path,const wchar_t* extra,Internet& request) {
    request.h=WinHttpOpenRequest(connection,L"GET",path,nullptr,WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_REFRESH);
    DWORD redirects=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if(!request.h || !WinHttpSetOption(request.h,WINHTTP_OPTION_REDIRECT_POLICY,&redirects,sizeof(redirects)) ||
        !WinHttpSendRequest(request.h,extra,extra?(DWORD)wcslen(extra):0,nullptr,0,0,0) ||
        !WinHttpReceiveResponse(request.h,nullptr)) return 0;
    DWORD status=0,n=sizeof(status);
    WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&status,&n,nullptr);
    return status;
}
inline bool ValidRelease(const wstring& url,const wstring& hash) {
    return url.starts_with(L"https://storage.googleapis.com/antigravity-public/antigravity-cli/") &&
        url.ends_with(L"/windows-x64/cli_windows_x64.exe") && url.find(L"..")==wstring::npos &&
        url.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789./:_-")==wstring::npos &&
        hash.size()==128 && hash.find_first_not_of(L"0123456789abcdefABCDEF")==wstring::npos;
}
inline bool Manifest(HINTERNET session,wstring& url,wstring& hash) {
    Internet host{WinHttpConnect(session,L"antigravity-cli-auto-updater-974169037036.us-central1.run.app",443,0)};
    Internet request{};
    if(!host.h || Request(host.h,L"/manifests/windows_amd64.json",nullptr,request)!=200) return false;
    std::string body;
    char buf[4096]; DWORD got=0;
    do {
        if(!WinHttpReadData(request.h,buf,sizeof(buf),&got) || body.size()+got>65536) return false;
        body.append(buf,got);
    } while(got);
    auto obj=JsonObject::Parse(winrt::to_hstring(body));
    url=obj.GetNamedString(L"url").c_str();
    hash=obj.GetNamedString(L"sha512").c_str();
    return ValidRelease(url,hash);
}
inline int Download(HINTERNET session,const wstring& url,const wstring& hash,const wstring& partial) {
    constexpr DWORD cap=1024*1024*1024,chunk=8*1024*1024;
    FileHandle out{CreateFileW(partial.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
    BY_HANDLE_FILE_INFORMATION meta{};
    if(out.h==INVALID_HANDLE_VALUE || !GetFileInformationByHandle(out.h,&meta) ||
        meta.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT || meta.nNumberOfLinks!=1 ||
        meta.nFileSizeHigh || meta.nFileSizeLow>cap) return 12;
    DWORD pos=meta.nFileSizeLow,total=0;
    if(SetFilePointer(out.h,0,nullptr,FILE_END)==INVALID_SET_FILE_POINTER) return 12;
    Internet host{WinHttpConnect(session,L"storage.googleapis.com",443,0)};
    if(!host.h) return 11;
    auto path=url.substr(wcslen(L"https://storage.googleapis.com"));
    std::vector<char> buf(128*1024);
    for(int retries=0;!total || pos<total;) {
        Progress(pos>>20);
        Internet request{};
        wstring header=L"Range: bytes="+std::to_wstring(pos)+L"-"+std::to_wstring(pos+chunk-1);
        auto status=Request(host.h,path.c_str(),header.c_str(),request);
        if(status==416 && pos) break; // Fully downloaded before a previous interruption. Verify below.
        DWORD target=0;
        if(status==206) {
            wchar_t range[128]{}; DWORD size=sizeof(range),first=0,last=0,full=0;
            if(!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_CONTENT_RANGE,nullptr,range,&size,nullptr) ||
               swscanf_s(range,L"bytes %lu-%lu/%lu",&first,&last,&full)!=3 || first!=pos ||
               last<first || last>=full || full>cap || (total && total!=full)) return 11;
            total=full; target=last+1;
        } else if(status==200) {
            DWORD size=sizeof(total);
            if(!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_CONTENT_LENGTH|WINHTTP_QUERY_FLAG_NUMBER,nullptr,&total,&size,nullptr)
               || !total || total>cap) return 11;
            if(pos && (SetFilePointer(out.h,0,nullptr,FILE_BEGIN)!=0 || !SetEndOfFile(out.h))) return 12;
            pos=0; target=total;
        }
        while(pos<target) {
            DWORD got=0,written=0;
            if(!WinHttpReadData(request.h,buf.data(),std::min<DWORD>((DWORD)buf.size(),target-pos),&got) || !got) break;
            if(!WriteFile(out.h,buf.data(),got,&written,nullptr) || got!=written) return 12;
            if((pos>>20)!=((pos+got)>>20)) Progress((pos+got)>>20);
            pos+=got;
        }
        if(!target || pos!=target) {
            if(++retries>2) return 11;
            Sleep(retries*1000);
        } else retries=0;
    }
    Progress(9999);
    return Digest(out.h,pos,hash)?0:13;
}
// A private GitHub release is available only through the machine's authenticated gh.
// gh handles authentication directly. Never embed a token or send one to the Google mirror.
inline wstring GitHubCLI() {
    for(auto pat:{L"%ProgramFiles%\\GitHub CLI\\gh.exe",L"%LOCALAPPDATA%\\Programs\\GitHub CLI\\gh.exe"}) {
        auto file=quota::Expand(pat);
        if(quota::File(file)) return file;
    }
    auto paths=quota::Expand(L"%PATH%");
    wchar_t file[32768]{};
    DWORD n=SearchPathW(paths.c_str(),L"gh.exe",nullptr,32768,file,nullptr);
    return n && n<32768?file:L"";
}
inline bool GitHub(const std::filesystem::path& folder,const wstring& target) {
    auto gh=GitHubCLI();
    if(gh.empty()) return false;
    Progress(9998);
    auto part=(folder/L"tinylaunch-gh-1.6.5.part").wstring();
    if(quota::File(part) && !DeleteFileW(part.c_str())) return false;
    wstring cmd=L"\""+gh+L"\" release download agy-v1.6.5 --repo github.com/zhongx-top/TinyLaunch"
        L" --pattern agy.exe --output tinylaunch-gh-1.6.5.part";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(gh.c_str(),cmd.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,folder.c_str(),&si,&pi))
        return false;
    FileHandle process{pi.hProcess},thread{pi.hThread};
    DWORD code=1,lastBytes=0;
    int lastProgress=0;
    for(int tick=0;tick<1800;++tick) {
        DWORD state=WaitForSingleObject(process.h,1000);
        if(state==WAIT_OBJECT_0) { GetExitCodeProcess(process.h,&code); break; }
        if(state!=WAIT_TIMEOUT) break;
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if(GetFileAttributesExW(part.c_str(),GetFileExInfoStandard,&info) && info.nFileSizeLow>lastBytes) {
            lastBytes=info.nFileSizeLow;
            lastProgress=tick;
            Progress(lastBytes>>20);
        }
        // Avoid holding the official fallback behind an unreachable or very slow mirror.
        if(tick-lastProgress>=60 || (tick>=44 && lastBytes<1024*1024)) break;
    }
    if(WaitForSingleObject(process.h,0)!=WAIT_OBJECT_0) {
        TerminateProcess(process.h,1);
        WaitForSingleObject(process.h,2000);
    }
    if(code==0) {
        Progress(9999);
        if(quota::VerifiedGoogle(part) && SignedByGoogle(part) &&
            MoveFileExW(part.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)) return true;
    }
    DeleteFileW(part.c_str());
    return quota::File(target);
}
inline int Install() {
    auto target=quota::Expand(L"%LOCALAPPDATA%\\agy\\bin\\agy.exe");
    if(target.empty() || !std::filesystem::path(target).is_absolute()) return 12;
    if(quota::File(target)) return 0;
    auto folder=std::filesystem::path(target).parent_path();
    std::error_code ec;
    std::filesystem::create_directories(folder,ec);
    if(ec) return 12;
    if(GitHub(folder,target)) return 0;
    Progress(9997);
    Internet session{WinHttpOpen(L"TinyLaunch/1.0",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,nullptr,nullptr,0)};
    if(!session.h) return 10;
    WinHttpSetTimeouts(session.h,12000,12000,20000,30000);
    wstring url,hash;
    if(!Manifest(session.h,url,hash)) return 10;
    auto part=(folder/(L"tinylaunch-"+hash.substr(0,20)+L".part")).wstring();
    int code=Download(session.h,url,hash,part);
    if(code==13) DeleteFileW(part.c_str());
    if(code) return code;
    if(!SignedByGoogle(part)) { DeleteFileW(part.c_str()); return 14; }
    if(MoveFileExW(part.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)) return 0;
    if(quota::File(target)) { DeleteFileW(part.c_str()); return 0; }
    return 12;
}
}
