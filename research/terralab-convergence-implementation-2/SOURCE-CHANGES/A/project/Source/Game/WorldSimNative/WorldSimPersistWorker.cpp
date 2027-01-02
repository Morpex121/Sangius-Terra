// TERRALAB-CONVERGENCE-IMP-2 / IMP2-02A: bounded async persistence worker (see header).
#include "WorldSimNative/WorldSimPersistWorker.h"

#include <algorithm>

namespace WorldSimNative
{
    const char* PersistStateName(EPersistState State)
    {
        switch (State)
        {
        case EPersistState::Pending: return "Pending";
        case EPersistState::Committed: return "Committed";
        case EPersistState::Durable: return "Durable";
        case EPersistState::Retryable: return "Retryable";
        case EPersistState::Failed: return "Failed";
        }
        return "Unknown";
    }

    const char* EnqueueResultName(EEnqueueResult Result)
    {
        switch (Result)
        {
        case EEnqueueResult::Queued: return "Queued";
        case EEnqueueResult::QueueFullCount: return "QueueFullCount";
        case EEnqueueResult::QueueFullBytes: return "QueueFullBytes";
        case EEnqueueResult::WorkerStopped: return "WorkerStopped";
        case EEnqueueResult::BadInput: return "BadInput";
        }
        return "Unknown";
    }

    FPersistWorker::FPersistWorker(FExactDedupIndex& InIndex, FPersistWorkerConfig InConfig)
        : Index(InIndex), ConfigValue(InConfig)
    {
    }

    FPersistWorker::~FPersistWorker()
    {
        if (bRunning.load())
        {
            std::string Ignored;
            Shutdown(Ignored);
        }
    }

    bool FPersistWorker::Start(std::string& OutError)
    {
        if (bRunning.load()) return true;
        bStop.store(false);
        bRunning.store(true);
        Thread = std::thread(&FPersistWorker::ThreadMain, this);
        (void)OutError;
        return true;
    }

    EEnqueueResult FPersistWorker::Enqueue(const std::string& Key, const std::string& Digest, int64_t Seq,
        const std::string& EventId)
    {
        const auto T0 = std::chrono::steady_clock::now();
        if (Key.empty() || Digest.empty())
        {
            const auto D = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - T0).count();
            StatsValue.EnqueueLatencyTotalNs += static_cast<uint64_t>(D);
            if (static_cast<uint64_t>(D) > StatsValue.EnqueueLatencyMaxNs) StatsValue.EnqueueLatencyMaxNs = static_cast<uint64_t>(D);
            return EEnqueueResult::BadInput;
        }
        FQueueItem Item;
        Item.Key = Key;
        Item.Digest = Digest;
        Item.EventId = EventId;
        Item.Seq = Seq;
        Item.Bytes = Key.size() + Digest.size() + EventId.size() + sizeof(FQueueItem);
        EEnqueueResult Result = EEnqueueResult::Queued;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            if (!bRunning.load()) Result = EEnqueueResult::WorkerStopped;
            else if (Queue.size() >= ConfigValue.MaxQueueRecords)
            {
                Result = EEnqueueResult::QueueFullCount;
                ++StatsValue.EnqueueRejectedCount;
            }
            else if (QueueBytes + Item.Bytes > ConfigValue.MaxQueueBytes)
            {
                Result = EEnqueueResult::QueueFullBytes;
                ++StatsValue.EnqueueRejectedBytes;
            }
            else
            {
                QueueBytes += Item.Bytes;
                Queue.push_back(std::move(Item));
                ++StatsValue.Enqueued;
                if (Queue.size() > StatsValue.QueueMaxRecords) StatsValue.QueueMaxRecords = Queue.size();
                if (QueueBytes > StatsValue.QueueMaxBytes) StatsValue.QueueMaxBytes = QueueBytes;
            }
        }
        const auto D = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - T0).count();
        StatsValue.EnqueueLatencyTotalNs += static_cast<uint64_t>(D);
        if (static_cast<uint64_t>(D) > StatsValue.EnqueueLatencyMaxNs) StatsValue.EnqueueLatencyMaxNs = static_cast<uint64_t>(D);
        if (Result == EEnqueueResult::Queued) CvWork.notify_one();
        return Result;
    }

    bool FPersistWorker::WaitDurable(uint64_t TargetDurableCount, int TimeoutMs)
    {
        // IMP2-04A / F2: true ONLY when the durable target is actually reached. A stop (bStop)
        // wakes the wait so a shutdown cannot hang the caller, but it is NOT a durable receipt:
        // the return value is then false. Use DurableCount()/Stats().RecordsDurable for the
        // observed count; stop is reported separately by Running()/Shutdown().
        std::unique_lock<std::mutex> Lock(Mutex);
        CvDurable.wait_for(Lock, std::chrono::milliseconds(TimeoutMs),
            [&]() { return DurableCount >= TargetDurableCount || bStop.load(); });
        return DurableCount >= TargetDurableCount;
    }

    bool FPersistWorker::ProcessBatch(std::vector<FQueueItem>& Batch, std::string& OutError)
    {
        // 1) Commit to the index pending buffer: NOT durable yet (state Committed).
        bool bAnyAccepted = false;
        for (const FQueueItem& Item : Batch)
        {
            const FDedupLookup L = Index.CheckAndRecord(Item.Key, Item.Digest, Item.Seq, Item.EventId);
            switch (L.Outcome)
            {
            case EDedupOutcome::Accepted: bAnyAccepted = true; break;
            case EDedupOutcome::DuplicateSamePayload: ++StatsValue.RecordsDuplicate; break;
            case EDedupOutcome::Conflict: ++StatsValue.RecordsConflict; break;
            case EDedupOutcome::RefusedBadInput: ++StatsValue.RecordsBadInput; ++StatsValue.RecordsFailed; break;
            case EDedupOutcome::RefusedIO:
                // index not open / I/O refusal: keep the batch for retry, do not drop it.
                OutError = "CheckAndRecord refused: " + L.Message;
                return false;
            }
        }
        // IMP2-04A / F1: a batch that produced NO new pending record (every item was a duplicate,
        // a conflict or a bad-input refusal) has nothing to flush. Flush() would return false with
        // "nothing pending", which used to be misread as an I/O failure and put the batch into the
        // RetryQueue forever. Classify it explicitly as success: duplicates are already durable
        // (their key was accepted and persisted earlier), conflicts/bad-input are terminal and
        // counted in RecordsConflict/RecordsBadInput. Durability of existing pending is untouched:
        // if the index still has pending records from a failed earlier batch, we DO flush below.
        if (!bAnyAccepted && Index.Stats().PendingCount == 0)
        {
            return true;
        }
        // 2) Durable boundary.
        const auto T0 = std::chrono::steady_clock::now();
        std::string FlushError;
        const bool bOk = Index.Flush(FlushError);
        const auto D = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - T0).count();
        StatsValue.FlushLatencyTotalNs += static_cast<uint64_t>(D);
        if (static_cast<uint64_t>(D) > StatsValue.FlushLatencyMaxNs) StatsValue.FlushLatencyMaxNs = static_cast<uint64_t>(D);
        if (!bOk)
        {
            OutError = FlushError;
            return false;
        }
        return true;
    }

    void FPersistWorker::RunOnce(bool bRetryPass)
    {
        std::vector<FQueueItem> Batch;
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            // Retryable batches are ONLY reprocessed on an explicit RetryNow() pass: an automatic
            // re-attempt loop would spin forever on a persistently failing manifest and would
            // also hide the Retryable state from the caller.
            if (bRetryPass && !RetryQueue.empty())
            {
                const size_t Take = std::min(ConfigValue.BatchRecords, RetryQueue.size());
                Batch.assign(RetryQueue.begin(), RetryQueue.begin() + Take);
                RetryQueue.erase(RetryQueue.begin(), RetryQueue.begin() + Take);
                StatsValue.RetryQueueRecords = RetryQueue.size();
            }
            else if (!bRetryPass && !Queue.empty())
            {
                size_t Bytes = 0;
                while (!Queue.empty() && Batch.size() < ConfigValue.BatchRecords && Bytes < ConfigValue.BatchBytes)
                {
                    FQueueItem& Front = Queue.front();
                    if (!Batch.empty() && Bytes + Front.Bytes > ConfigValue.BatchBytes) break;
                    Bytes += Front.Bytes;
                    Batch.push_back(std::move(Front));
                    Queue.pop_front();
                }
                QueueBytes = QueueBytes >= Bytes ? QueueBytes - Bytes : 0;
            }
        }
        if (Batch.empty()) return;

        ++StatsValue.Batches;
        std::string Error;
        bool bOk = false;
        int Attempts = 0;
        for (; Attempts <= std::max(0, ConfigValue.MaxRetries); ++Attempts)
        {
            bOk = ProcessBatch(Batch, Error);
            if (bOk) break;
            ++StatsValue.FlushFailures;
            if (Attempts < ConfigValue.MaxRetries)
            {
                ++StatsValue.Retries;
                std::this_thread::sleep_for(std::chrono::milliseconds(std::max(0, ConfigValue.RetryBackoffMs)));
            }
        }
        std::lock_guard<std::mutex> Lock(Mutex);
        if (bOk)
        {
            StatsValue.RecordsDurable += Batch.size();
            DurableCount += Batch.size();
        }
        else
        {
            // Preserved for an explicit retry: refusal is not loss.
            RetryQueue.insert(RetryQueue.end(), Batch.begin(), Batch.end());
            StatsValue.RetryQueueRecords = RetryQueue.size();
        }
        CvDurable.notify_all();
    }

    void FPersistWorker::ThreadMain()
    {
        for (;;)
        {
            bool bHasWork = false;
            {
                std::unique_lock<std::mutex> Lock(Mutex);
                CvWork.wait_for(Lock, std::chrono::milliseconds(2), [&]() {
                    return !Queue.empty() || bStop.load();
                });
                bHasWork = !Queue.empty();
            }
            if (bHasWork)
            {
                RunOnce(false);
                continue;
            }
            if (bStop.load()) break;
        }
        // Final drain.
        for (;;)
        {
            bool bHasWork = false;
            {
                std::lock_guard<std::mutex> Lock(Mutex);
                bHasWork = !Queue.empty();
            }
            if (!bHasWork) break;
            RunOnce(false);
        }
    }

    bool FPersistWorker::Shutdown(std::string& OutError)
    {
        if (!bRunning.load()) return true;
        bStop.store(true);
        CvWork.notify_all();
        CvDurable.notify_all();
        if (Thread.joinable()) Thread.join();
        bRunning.store(false);
        std::lock_guard<std::mutex> Lock(Mutex);
        if (!RetryQueue.empty())
        {
            OutError = "unflushed records remain after shutdown: " + std::to_string(RetryQueue.size());
            return false;
        }
        return true;
    }

    bool FPersistWorker::RetryNow(std::string& OutError)
    {
        // IMP2-04A / F3. Contract: one RetryNow() call drains the whole RetryQueue in batches of
        // BatchRecords: it returns true with RetryQueue empty, or false as soon as a full retry
        // pass makes NO progress (I/O still failing) or the worker is not running.
        // Bounded: every successful iteration removes at least one record from RetryQueue, so the
        // loop terminates; a failing pass is detected immediately (size does not shrink) and does
        // not spin. No automatic retry happens on the worker thread - RetryNow stays explicit.
        if (!bRunning.load())
        {
            OutError = "worker not running";
            return false;
        }
        for (;;)
        {
            size_t Before = 0;
            {
                std::lock_guard<std::mutex> Lock(Mutex);
                Before = RetryQueue.size();
                if (Before == 0) return true;
            }
            RunOnce(true);
            size_t After = 0;
            {
                std::lock_guard<std::mutex> Lock(Mutex);
                After = RetryQueue.size();
            }
            if (After == 0) return true;
            if (After >= Before)
            {
                std::lock_guard<std::mutex> Lock(Mutex);
                OutError = "retry failed: " + std::to_string(RetryQueue.size()) +
                    " records still Retryable (no progress)";
                return false;
            }
        }
    }
}
