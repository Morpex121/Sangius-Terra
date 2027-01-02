#pragma once
#include "WorldSimNative/WorldSimDedupIndex.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace WorldSimNative
{
    // CE1 adaptation of IMP2-04A. One disk owner. A queue slot stays charged
    // through flush/retries, so failures cannot grow a separate retry vector.
    enum class EAdmission { Queued, Busy, Invalid, Stopped };
    struct FReceiptStats
    {
        std::string LastError;
        uint64_t Submitted=0, Retryable=0, Published=0, Duplicate=0, Conflict=0;
        uint64_t Failed=0, Retries=0, Peak=0, PeakBytes=0, Batches=0;
    };
    class FPersistWorker
    {
    public:
        FPersistWorker(FExactDedupIndex& Store,size_t MaxRecords,size_t MaxBytes);
        ~FPersistWorker();
        EAdmission Enqueue(const FDedupRecord& Record);
        FReceiptStats Stats() const;
        // Producers must stop before the owner's single Shutdown call.
        FReceiptStats Shutdown();
    private:
        void Run();
        FExactDedupIndex& Index;
        const size_t Capacity,ByteLimit;
        mutable std::mutex Gate;
        std::condition_variable Ready;
        std::deque<FDedupRecord> Queue;
        size_t Outstanding=0,Memory=0;
        bool Stop=false;
        FReceiptStats Counts;
        std::thread Thread;
    };
}
