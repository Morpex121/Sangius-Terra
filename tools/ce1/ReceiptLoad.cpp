// Standalone load on production receipt code. Use an empty disposable directory.
#include "WorldSimNative/WorldSimPersistWorker.h"
#include <iostream>
#include <chrono>
#include <algorithm>
#include <filesystem>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif
using namespace WorldSimNative;
using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point Start)
{
    return std::chrono::duration<double,std::milli>(Clock::now()-Start).count();
}
int main(int argc,char** argv)
{
    if(argc!=2 || !std::filesystem::create_directory(argv[1])) return 2;
    constexpr int n=1000000;
    FDedupConfig cfg;
    cfg.PendingCapacity=32768;
    cfg.MaxSegments=32;
    cfg.CacheCapacity=8192;
    std::string err;
    auto start=Clock::now();
    FReceiptStats stats;
    auto key=[](int i){return std::to_string(10000000+i);};
    {
        FExactDedupIndex index(argv[1],cfg);
        if(!index.Open(err)){std::cerr<<err;return 3;}
        FPersistWorker worker(index,32768,32<<20);
        for(int i=1;i<=n;++i)
        {
            FDedupRecord record{key(i),"digest"+key(i),"id"+key(i),i};
            for(;;)
            {
                auto admission=worker.Enqueue(record);
                if(admission==EAdmission::Queued) break;
                if(admission!=EAdmission::Busy || elapsed(start)>600000) {std::cout<<i<<" "<<worker.Stats().LastError<<std::endl;return 4;}
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        }
        stats=worker.Shutdown(); if(index.Stats().MaintenanceFailures || !index.Stats().SegmentMerges) stats.LastError="compaction";
        std::cout<<"submitted="<<stats.Submitted<<" published="<<stats.Published<<" failed="<<stats.Failed
            <<" retryable="<<stats.Retryable<<" batches="<<stats.Batches<<" peak_queue="<<stats.Peak
            <<" peak_queue_bytes="<<stats.PeakBytes<<" merges="<<index.Stats().SegmentMerges
            <<" maintenance_errors="<<index.Stats().MaintenanceFailures<<" write_ms="<<elapsed(start)<<std::endl;
    }
    start=Clock::now();
    FExactDedupIndex fresh(argv[1],cfg);
    if(!fresh.Open(err)){std::cerr<<err;return 5;}
    std::cout<<"reopen_ms="<<elapsed(start)<<" disk="<<fresh.Stats().DiskRecords<<std::endl;
    if(stats.Published!=n || stats.Submitted!=n || stats.Failed || stats.LastError.size() || fresh.Stats().DiskRecords!=n) return 6;
    for(int i:{1,64,1000,123456,500000,999999,n})
    {
        if(fresh.CheckAndRecord(key(i),"digest"+key(i),i,"other").Outcome!=EDedupOutcome::DuplicateSamePayload ||
           fresh.CheckAndRecord(key(i),"mismatch",i,"other").Outcome!=EDedupOutcome::Conflict) return 7;
    }
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS m{};
    if(GetProcessMemoryInfo(GetCurrentProcess(),&m,sizeof(m))) std::cout<<"peak_working_set="<<m.PeakWorkingSetSize<<std::endl;
#endif
    std::cout<<"PASS"<<std::endl;
}
