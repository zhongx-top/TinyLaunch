#pragma once

namespace metrics {
struct Snapshot {
    double upload=0,download=0,cpu=0,gpu=0;
    DWORD memory=0;
    bool cpuValid=false,networkValid=false,gpuValid=false,memoryValid=false;
};
inline double CpuPercent(ULONGLONG idle,ULONGLONG kernel,ULONGLONG user) {
    double total=(double)kernel+(double)user;
    return total>0?std::clamp(100.0*(total-(double)idle)/total,0.0,100.0):0;
}
inline std::wstring FormatRate(double bytes) {
    double rate=std::max(0.0,bytes)/1024.0; const wchar_t* unit=L"KB/s";
    if(rate>=1024) { rate/=1024; unit=L"MB/s"; }
    if(rate>=1024 && unit[0]==L'M') { rate/=1024; unit=L"GB/s"; }
    wchar_t buffer[64]; swprintf_s(buffer,L"%.2f %s",rate,unit); return buffer;
}
inline std::wstring DominantRate(const Snapshot& sample) {
    if(!sample.networkValid) return L"↕ --";
    bool uploading=sample.upload>sample.download;
    return std::wstring(uploading?L"↑ ":L"↓ ")+FormatRate(uploading?sample.upload:sample.download);
}
inline std::wstring CompactRate(const Snapshot& sample) {
    if(!sample.networkValid) return L"↕ --";
    bool uploading=sample.upload>sample.download;
    double rate=std::max(0.0,uploading?sample.upload:sample.download)/1024.0;
    wchar_t unit=L'K';
    if(rate>=1024) { rate/=1024; unit=L'M'; }
    if(rate>=1024 && unit==L'M') { rate/=1024; unit=L'G'; }
    wchar_t buffer[64];
    if(rate>=999.5) swprintf_s(buffer,L"%lc %.0f%lc/s",uploading?L'↑':L'↓',rate,unit);
    else if(rate>=100) swprintf_s(buffer,L"%lc %.1f%lc/s",uploading?L'↑':L'↓',rate,unit);
    else swprintf_s(buffer,L"%lc %.2f%lc/s",uploading?L'↑':L'↓',rate,unit);
    return buffer;
}
inline double BusiestEngine(const std::vector<std::pair<std::wstring,double>>& values) {
    std::unordered_map<std::wstring,double> engines;
    for(const auto& value:values) {
        auto start=value.first.find(L"luid_");
        if(start==std::wstring::npos || !std::isfinite(value.second) || value.second<0) continue;
        engines[value.first.substr(start)]+=value.second;
    }
    double busiest=0; for(const auto& engine:engines) busiest=std::max(busiest,engine.second);
    return std::clamp(busiest,0.0,100.0);
}
struct NetworkCounter { ULONGLONG received=0,sent=0; };
using NetworkCounters=std::unordered_map<ULONGLONG,NetworkCounter>;
inline bool ReadNetwork(NetworkCounters& counters) {
    MIB_IF_TABLE2* table=nullptr;
    if(GetIfTable2(&table)!=NO_ERROR) return false;
    for(ULONG i=0;i<table->NumEntries;++i) {
        const auto& row=table->Table[i];
        if(row.OperStatus!=IfOperStatusUp || !row.InterfaceAndOperStatusFlags.HardwareInterface || row.Type==IF_TYPE_SOFTWARE_LOOPBACK) continue;
        counters[row.InterfaceLuid.Value]={row.InOctets,row.OutOctets};
    }
    FreeMibTable(table); return true;
}
inline std::pair<double,double> NetworkRates(const NetworkCounters& previous,const NetworkCounters& current,double seconds) {
    double received=0,sent=0;
    if(seconds<=0) return {0,0};
    for(const auto& counter:current) {
        auto old=previous.find(counter.first); if(old==previous.end()) continue;
        if(counter.second.received>=old->second.received) received+=(double)(counter.second.received-old->second.received);
        if(counter.second.sent>=old->second.sent) sent+=(double)(counter.second.sent-old->second.sent);
    }
    return {sent/seconds,received/seconds};
}
class Sampler {
    PDH_HQUERY query=nullptr;
    PDH_HCOUNTER gpuCounter=nullptr;
    std::vector<BYTE> gpuBuffer;
    NetworkCounters network;
    ULONGLONG idle=0,kernel=0,user=0,timestamp=0;
    bool cpuReady=false,networkReady=false;
    static ULONGLONG Ticks(FILETIME value) { return ((ULONGLONG)value.dwHighDateTime<<32)|value.dwLowDateTime; }
public:
    ~Sampler() { Stop(); }
    void Stop() {
        if(query) PdhCloseQuery(query);
        query=nullptr; gpuCounter=nullptr; gpuBuffer.clear(); gpuBuffer.shrink_to_fit(); network.clear();
        cpuReady=networkReady=false; timestamp=0;
    }
    void Start() {
        Stop();
        FILETIME i{},k{},u{}; cpuReady=GetSystemTimes(&i,&k,&u)!=FALSE;
        idle=Ticks(i); kernel=Ticks(k); user=Ticks(u); timestamp=GetTickCount64();
        networkReady=ReadNetwork(network);
        if(PdhOpenQueryW(nullptr,0,&query)==ERROR_SUCCESS) {
            if(PdhAddEnglishCounterW(query,L"\\GPU Engine(*)\\Utilization Percentage",0,&gpuCounter)!=ERROR_SUCCESS) {
                PdhCloseQuery(query); query=nullptr; gpuCounter=nullptr;
            } else PdhCollectQueryData(query);
        }
    }
    Snapshot Sample() {
        Snapshot result;
        MEMORYSTATUSEX memory{sizeof(memory)};
        if(GlobalMemoryStatusEx(&memory)) { result.memory=memory.dwMemoryLoad; result.memoryValid=true; }
        FILETIME i{},k{},u{};
        if(GetSystemTimes(&i,&k,&u)) {
            auto nextIdle=Ticks(i),nextKernel=Ticks(k),nextUser=Ticks(u);
            if(cpuReady && nextIdle>=idle && nextKernel>=kernel && nextUser>=user) {
                result.cpu=CpuPercent(nextIdle-idle,nextKernel-kernel,nextUser-user); result.cpuValid=true;
            }
            idle=nextIdle; kernel=nextKernel; user=nextUser; cpuReady=true;
        } else cpuReady=false;
        ULONGLONG now=GetTickCount64(); NetworkCounters current;
        if(ReadNetwork(current)) {
            if(networkReady && now>timestamp) {
                auto rates=NetworkRates(network,current,(now-timestamp)/1000.0);
                result.upload=rates.first; result.download=rates.second; result.networkValid=true;
            }
            network=std::move(current); networkReady=true;
        } else networkReady=false;
        timestamp=now;
        if(query && gpuCounter && PdhCollectQueryData(query)==ERROR_SUCCESS) {
            DWORD bytes=0,count=0;
            auto status=PdhGetFormattedCounterArrayW(gpuCounter,PDH_FMT_DOUBLE|PDH_FMT_NOCAP100,&bytes,&count,nullptr);
            if(status==PDH_MORE_DATA && bytes<=4*1024*1024) {
                gpuBuffer.resize(bytes);
                auto rows=(PDH_FMT_COUNTERVALUE_ITEM_W*)gpuBuffer.data();
                status=PdhGetFormattedCounterArrayW(gpuCounter,PDH_FMT_DOUBLE|PDH_FMT_NOCAP100,&bytes,&count,rows);
                if(status==ERROR_SUCCESS) {
                    std::vector<std::pair<std::wstring,double>> engines; engines.reserve(count);
                    for(DWORD index=0;index<count;++index) {
                        if(rows[index].szName && (rows[index].FmtValue.CStatus==PDH_CSTATUS_VALID_DATA || rows[index].FmtValue.CStatus==PDH_CSTATUS_NEW_DATA))
                            engines.push_back({rows[index].szName,rows[index].FmtValue.doubleValue});
                    }
                    result.gpuValid=!engines.empty(); result.gpu=BusiestEngine(engines);
                }
            }
        }
        return result;
    }
};
}
