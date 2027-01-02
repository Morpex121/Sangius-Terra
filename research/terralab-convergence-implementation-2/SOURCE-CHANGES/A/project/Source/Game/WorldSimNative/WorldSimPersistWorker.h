// TERRALAB-CONVERGENCE-IMPLEMENTATION-2 / IMP2-02A (owner A, durability/journal receipt).
// Bounded async persistence worker: no disk I/O in the caller's hot path.
//
// Contract:
//   * The world journal (FWsEventLog) stays authoritative; this index is a DERIVED sidecar.
//   * Enqueue() only queues an event (state Pending). It is NOT a durable receipt.
//   * A record becomes Durable only after FExactDedupIndex::Flush() succeeds (fsync + manifest)
//     on the worker thread. Until then the state is Pending or Committed.
//   * Refusal is not loss: on a transient Flush failure the batch is kept and marked Retryable,
//     the caller can retry; nothing is silently dropped.
//   * IMP2-04A (F1): a batch whose items are ALL duplicates/conflicts/bad input needs no Flush:
//     it is a SUCCESS (nothing new to persist), not an I/O failure. Only a real Flush error
//     (I/O, manifest publish, segment write) makes a batch Retryable.
//   * IMP2-04A (F2): WaitDurable() returns true ONLY when the durable target is reached. A stop
//     wakes the wait but returns false (stop is not a durable receipt).
//   * IMP2-04A (F3): RetryNow() drains the whole RetryQueue in bounded batches until it is empty
//     or a pass makes no progress (I/O still failing), then returns false. No worker-thread
//     auto-retry. Explicit caller contract: RetryNow is the retry entry point; if the caller
//     never calls it, Shutdown() reports the unflushed records and returns false.
//   * IMP2-04A (F5): Enqueue refusal (QueueFullCount/QueueFullBytes) is NOT loss: the caller
//     retries the same event (same key) after the queue drains; the world journal stays the
//     authoritative record and the derived sidecar converges by replay.
//   * Backpressure: the queue is bounded by BOTH record count and bytes; Enqueue returns
//     QueueFull instead of growing without bound.
//   * Shutdown drains the queue, performs a final Flush and joins the worker.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "WorldSimNative/WorldSimDedupIndex.h"

namespace WorldSimNative
{
    // Explicit lifecycle of a persisted event (never collapse these states).
    enum class EPersistState : uint8_t
    {
        Pending = 0,     // queued, not yet handed to the index
        Committed,       // recorded in the index pending buffer, NOT durable yet
        Durable,         // Flush succeeded (fsync + manifest publish)
        Retryable,       // Flush failed transiently; batch preserved, retry allowed
        Failed,          // permanent refusal (bad input / conflict / index closed)
    };

    const char* PersistStateName(EPersistState State);

    enum class EEnqueueResult : uint8_t
    {
        Queued = 0,
        QueueFullCount,
        QueueFullBytes,
        WorkerStopped,
        BadInput,
    };

    const char* EnqueueResultName(EEnqueueResult Result);

    struct FPersistWorkerConfig
    {
        size_t MaxQueueRecords = 4096;
        size_t MaxQueueBytes = 32u * 1024u * 1024u;
        size_t BatchRecords = 512;
        size_t BatchBytes = 4u * 1024u * 1024u;
        int MaxRetries = 3;
        int RetryBackoffMs = 1;
    };

    struct FPersistWorkerStats
    {
        uint64_t Enqueued = 0;
        uint64_t EnqueueRejectedCount = 0;
        uint64_t EnqueueRejectedBytes = 0;
        uint64_t Batches = 0;
        uint64_t RecordsDurable = 0;
        uint64_t RecordsDuplicate = 0;
        uint64_t RecordsConflict = 0;
        uint64_t RecordsBadInput = 0;
        uint64_t FlushFailures = 0;
        uint64_t Retries = 0;
        uint64_t RecordsFailed = 0;
        uint64_t QueueMaxRecords = 0;
        uint64_t QueueMaxBytes = 0;
        uint64_t EnqueueLatencyTotalNs = 0;
        uint64_t EnqueueLatencyMaxNs = 0;
        uint64_t FlushLatencyTotalNs = 0;
        uint64_t FlushLatencyMaxNs = 0;
        size_t QueueRecords = 0;
        size_t QueueBytes = 0;
        size_t RetryQueueRecords = 0;
    };

    class FPersistWorker
    {
    public:
        FPersistWorker(FExactDedupIndex& InIndex, FPersistWorkerConfig InConfig = FPersistWorkerConfig());
        ~FPersistWorker();

        FPersistWorker(const FPersistWorker&) = delete;
        FPersistWorker& operator=(const FPersistWorker&) = delete;

        bool Start(std::string& OutError);

        // Hot-path call: performs NO disk I/O. Returns Queued or a bounded-queue refusal.
        EEnqueueResult Enqueue(const std::string& Key, const std::string& Digest, int64_t Seq,
            const std::string& EventId);

        // Waits until the caller observes the durable count reach Target (or timeout).
        bool WaitDurable(uint64_t TargetDurableCount, int TimeoutMs);

        // Drains, flushes and joins. Returns false if the final flush failed.
        bool Shutdown(std::string& OutError);

        // Retry batches that were left Retryable (explicit caller action).
        bool RetryNow(std::string& OutError);

        // IMP2-04A / F9: snapshot under the mutex (a copy, not a live reference). NOTE: the worker
        // thread still updates its own latency/record counters without holding Mutex; full
        // synchronisation of every writer is a P2 follow-up (see LIMITATIONS F9 PARTIAL).
        FPersistWorkerStats Stats() const
        {
            std::lock_guard<std::mutex> Lock(Mutex);
            return StatsValue;
        }
        const FPersistWorkerConfig& Config() const { return ConfigValue; }
        bool Running() const { return bRunning.load(); }

    private:
        struct FQueueItem
        {
            std::string Key;
            std::string Digest;
            std::string EventId;
            int64_t Seq = 0;
            size_t Bytes = 0;
        };

        void ThreadMain();
        bool ProcessBatch(std::vector<FQueueItem>& Batch, std::string& OutError);
        void RunOnce(bool bRetryPass);

        FExactDedupIndex& Index;
        FPersistWorkerConfig ConfigValue;
        FPersistWorkerStats StatsValue;
        mutable std::mutex Mutex;
        std::condition_variable CvWork;
        std::condition_variable CvDurable;
        std::deque<FQueueItem> Queue;
        std::vector<FQueueItem> RetryQueue;
        size_t QueueBytes = 0;
        uint64_t DurableCount = 0;
        std::thread Thread;
        std::atomic<bool> bRunning{ false };
        std::atomic<bool> bStop{ false };
    };
}
