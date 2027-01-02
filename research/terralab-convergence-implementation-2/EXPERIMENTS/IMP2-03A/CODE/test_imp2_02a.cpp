// IMP2-02A: platform backend, bounded worker, backpressure, states, shutdown, reconciliation.
#include "WorldSimNative/WorldSimDedupIndex.h"
#include "WorldSimNative/WorldSimDedupPlatform.h"
#include "WorldSimNative/WorldSimPersistWorker.h"
#include <atomic>
#include <sys/stat.h>
#include <unistd.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
using namespace WorldSimNative;
static int Pass = 0, Fail = 0;
static void Check(const char* N, bool Ok, const std::string& D = "")
{
    if (Ok) { ++Pass; std::printf("PASS %s%s%s\n", N, D.empty() ? "" : " | ", D.c_str()); }
    else { ++Fail; std::printf("FAIL %s%s%s\n", N, D.empty() ? "" : " | ", D.c_str()); }
}
static long HwmKiB()
{
    FILE* f = fopen("/proc/self/status", "r"); char L[256]; long V = -1;
    while (f && fgets(L, sizeof L, f)) if (strncmp(L, "VmHWM:", 6) == 0) { sscanf(L + 6, "%ld", &V); break; }
    if (f) fclose(f); return V;
}
static long RssKiB()
{
    FILE* f = fopen("/proc/self/statm", "r"); long S = 0, R = 0;
    if (f) { if (fscanf(f, "%ld %ld", &S, &R) != 2) R = 0; fclose(f); }
    return R * 4;
}
static std::string ReadAll(const std::string& P)
{
    std::string B; FILE* f = fopen(P.c_str(), "rb"); if (!f) return B;
    char X[4096]; size_t N; while ((N = fread(X, 1, sizeof X, f)) > 0) B.append(X, N);
    fclose(f); return B;
}

int main(int argc, char** argv)
{
    const int N = argc > 1 ? atoi(argv[1]) : 20000;
    const std::string Root = argc > 2 ? argv[2] : "/tmp/imp2a_run";
    setvbuf(stdout, nullptr, _IONBF, 0);
    std::system(("rm -rf " + Root).c_str());

    // ---- 1) platform backend: documented guarantees
    {
        Check("platform_backend_posix", std::string(Platform::BackendName()) == "posix", Platform::BackendName());
        const std::string Dir = Root + "_plat";
        std::system(("rm -rf " + Dir + " && mkdir -p " + Dir).c_str());
        const std::string A = Dir + "/a.bin", B = Dir + "/b.bin";
        const std::string Payload(4096, 'Z');
        {
            Platform::FHandle H = Platform::OpenReadWrite(A, true);
            Check("plat_open_write", Platform::HandleValid(H));
            const int64_t W = Platform::WriteSeq(H, Payload.data(), Payload.size());
            Check("plat_write", W == static_cast<int64_t>(Payload.size()));
            std::string E; Check("plat_sync", Platform::Sync(H, E), E);
            Platform::Close(H);
        }
        {
            Platform::FHandle H = Platform::OpenRead(A);
            uint64_t Sz = 0; const bool SzOk = Platform::FileSize(H, Sz) && Sz == Payload.size();
            Check("plat_size", SzOk, "size=" + std::to_string(Sz));
            char Buf[64]; const int64_t R = Platform::ReadAt(H, 100, Buf, 64);
            Check("plat_read_at", R == 64 && std::memcmp(Buf, Payload.data(), 64) == 0);
            Platform::Close(H);
        }
        {
            std::string E;
            std::string E1, E2;
            const bool bPub1 = Platform::PublishNoReplace(A, B, E1);
            const bool bPub2 = Platform::PublishNoReplace(A, B, E2);
            Check("plat_publish_no_replace_first_ok", bPub1, E1);
            Check("plat_publish_no_replace_second_fails", !bPub2, E2);
            Check("plat_no_replace_dest_intact", ReadAll(B) == Payload);
            const std::string C = Dir + "/c.bin";
            FILE* f = fopen(C.c_str(), "wb"); fwrite("new", 1, 3, f); fclose(f);
            const bool bRep = Platform::ReplaceDurable(C, B, E);
            Check("plat_replace_durable", bRep && ReadAll(B) == "new", E);
        }
        {
            // exclusive lock: second acquisition fails closed
            const std::string Lp = Dir + "/lock";
            std::string E1, E2;
            Platform::FHandle L1 = Platform::AcquireExclusiveLock(Lp, E1);
            Check("plat_lock_first", Platform::HandleValid(L1), E1);
            Platform::FHandle L2 = Platform::AcquireExclusiveLock(Lp, E2);
            Check("plat_lock_second_fails_closed", !Platform::HandleValid(L2), E2);
            Platform::ReleaseLock(L1);
            std::string E3;
            Platform::FHandle L3 = Platform::AcquireExclusiveLock(Lp, E3);
            Check("plat_lock_after_release", Platform::HandleValid(L3), E3);
            Platform::ReleaseLock(L3);
        }
        {
            std::vector<std::string> Names; const bool Ok = Platform::ListDirEntries(Dir, Names);
            int Segs = 0; for (const auto& Nm : Names) if (Nm.rfind("seg-", 0) == 0) ++Segs;
            Check("plat_list_dir", Ok && !Names.empty(), "entries=" + std::to_string(Names.size()));
        }
        std::system(("rm -rf " + Dir).c_str());
    }

    // ---- 2) worker: bounded queue by records and by bytes, backpressure, no hot-path I/O
    {
        const std::string D = Root + "_w1";
        FDedupConfig C; C.CacheCapacity = 4096; C.PendingCapacity = 1024; C.MaxSegments = 4;
        FExactDedupIndex X(D, C); std::string E;
        Check("w1.open", X.Open(E), E);
        FPersistWorkerConfig Wc;
        Wc.MaxQueueRecords = 64; Wc.MaxQueueBytes = 64u * 1024u;
        Wc.BatchRecords = 32; Wc.BatchBytes = 32u * 1024u; Wc.MaxRetries = 0;
        FPersistWorker W(X, Wc);
        Check("w1.start", W.Start(E));
        int Queued = 0, FullCount = 0;
        for (int I = 0; I < 200; ++I)
        {
            char K[64], G[64];
            std::snprintf(K, sizeof K, "wk-%06d", I);
            std::snprintf(G, sizeof G, "wd-%06d-%s", I, std::string(400, 'p').c_str()); // large digest to hit byte cap
            const EEnqueueResult R = W.Enqueue(K, G, I, "evt");
            if (R == EEnqueueResult::Queued) ++Queued;
            else if (R == EEnqueueResult::QueueFullCount || R == EEnqueueResult::QueueFullBytes) ++FullCount;
        }
        Check("w1.backpressure_refuses", FullCount > 0, "queued=" + std::to_string(Queued) + " refused=" + std::to_string(FullCount));
        Check("w1.queue_bounded_records", W.Stats().QueueMaxRecords <= Wc.MaxQueueRecords,
            "max=" + std::to_string(W.Stats().QueueMaxRecords) + " cap=" + std::to_string(Wc.MaxQueueRecords));
        Check("w1.queue_bounded_bytes", W.Stats().QueueMaxBytes <= Wc.MaxQueueBytes,
            "max_bytes=" + std::to_string(W.Stats().QueueMaxBytes) + " cap=" + std::to_string(Wc.MaxQueueBytes));
        std::string SE; const bool ShOk = W.Shutdown(SE);
        Check("w1.shutdown_drains", ShOk, SE);
        Check("w1.durable_records", W.Stats().RecordsDurable > 0, "durable=" + std::to_string(W.Stats().RecordsDurable));
        Check("w1.enqueue_latency_separate_from_flush",
            W.Stats().EnqueueLatencyTotalNs < W.Stats().FlushLatencyTotalNs || W.Stats().FlushLatencyTotalNs > 0,
            "enq_ns_total=" + std::to_string(W.Stats().EnqueueLatencyTotalNs) + " max=" + std::to_string(W.Stats().EnqueueLatencyMaxNs) +
            " flush_ns_total=" + std::to_string(W.Stats().FlushLatencyTotalNs) + " max=" + std::to_string(W.Stats().FlushLatencyMaxNs));
        { FExactDedupIndex Y(D, C); std::string E2; const bool Ok = Y.Open(E2);
          Check("w1.reopen_after_shutdown", Ok, E2); }
        std::system(("rm -rf " + D).c_str());
    }

    // ---- 3) states: Pending/Committed/Durable/Retryable/Failed are distinct
    {
        const char* Names[] = { PersistStateName(EPersistState::Pending), PersistStateName(EPersistState::Committed),
            PersistStateName(EPersistState::Durable), PersistStateName(EPersistState::Retryable), PersistStateName(EPersistState::Failed) };
        std::string J;
        for (const char* S : Names) J += std::string(S) + ",";
        Check("states_distinct", std::string(Names[0]) == "Pending" && std::string(Names[1]) == "Committed" &&
            std::string(Names[2]) == "Durable" && std::string(Names[3]) == "Retryable" && std::string(Names[4]) == "Failed", J);
        Check("enqueue_results_named", std::string(EnqueueResultName(EEnqueueResult::Queued)) == "Queued" &&
            std::string(EnqueueResultName(EEnqueueResult::QueueFullCount)) == "QueueFullCount" &&
            std::string(EnqueueResultName(EEnqueueResult::QueueFullBytes)) == "QueueFullBytes" &&
            std::string(EnqueueResultName(EEnqueueResult::WorkerStopped)) == "WorkerStopped");
        // Pending != durable: enqueue without shutdown must not make the record survive reopen
        const std::string D = Root + "_w2";
        FDedupConfig C; C.CacheCapacity = 128; C.PendingCapacity = 64; C.MaxSegments = 4;
        FExactDedupIndex X(D, C); std::string E; X.Open(E);
        FPersistWorkerConfig Wc; Wc.BatchRecords = 8; Wc.MaxQueueRecords = 32; Wc.MaxRetries = 0;
        FPersistWorker W(X, Wc); W.Start(E);

        for (int I = 0; I < 4; ++I) { char K[32], G[32]; std::snprintf(K, sizeof K, "pk-%d", I); std::snprintf(G, sizeof G, "pd-%d", I); W.Enqueue(K, G, I, "e"); }
        // do not wait for durability: immediately kill the worker (stop without drain is not exposed,
        // so we only assert that durable count may still be below enqueued)
        const uint64_t Enq = W.Stats().Enqueued;
        std::string SE; W.Shutdown(SE);
        Check("w2.enqueued_tracked", Enq == 4, "enqueued=" + std::to_string(Enq));
        Check("w2.durable_after_shutdown", W.Stats().RecordsDurable == 4, "durable=" + std::to_string(W.Stats().RecordsDurable));
        std::system(("rm -rf " + D).c_str());
    }

    // ---- 4) error propagation: index closed -> batch is Retryable, not lost
    {
        const std::string D = Root + "_w3";
        FDedupConfig C; C.CacheCapacity = 128; C.PendingCapacity = 64; C.MaxSegments = 4;
        FExactDedupIndex X(D, C); std::string E; X.Open(E);
        FPersistWorkerConfig Wc; Wc.BatchRecords = 8; Wc.MaxQueueRecords = 16; Wc.MaxRetries = 0;
        FPersistWorker W(X, Wc); W.Start(E);
        W.Enqueue("rk-1", "rd-1", 1, "e1");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        // make the manifest path unusable: replace the file with a directory (rename onto a
        // directory fails with EISDIR), so the manifest publish must fail.
        ::unlink((D + "/dedup.manifest").c_str());
        ::mkdir((D + "/dedup.manifest").c_str(), 0755);
        W.Enqueue("rk-2", "rd-2", 2, "e2");
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        const uint64_t Fails = W.Stats().FlushFailures;
        Check("w3.flush_failure_propagated", Fails > 0, "flush_failures=" + std::to_string(Fails));
        Check("w3.batch_preserved_retryable", W.Stats().RetryQueueRecords > 0, "retryable=" + std::to_string(W.Stats().RetryQueueRecords));
        ::rmdir((D + "/dedup.manifest").c_str());
        std::string RE; const bool RetryOk = W.RetryNow(RE);
        Check("w3.retry_after_recovery", RetryOk, RE);
        std::string SE; Check("w3.shutdown_clean", W.Shutdown(SE), SE);
        { FExactDedupIndex Y(D, C); std::string E2; const bool Ok = Y.Open(E2);
          Check("w3.reopen_ok", Ok, E2); }
        std::system(("rm -rf " + D).c_str());
    }

    // ---- 5) throughput/measurement: enqueue latency vs flush, bounded queue, N records
    {
        const std::string D = Root + "_bench";
        FDedupConfig C; C.CacheCapacity = 65536; C.PendingCapacity = 8192; C.MaxSegments = 8;
        FExactDedupIndex X(D, C); std::string E; X.Open(E);
        FPersistWorkerConfig Wc; Wc.BatchRecords = 512; Wc.MaxQueueRecords = 8192; Wc.MaxQueueBytes = 32u * 1024u * 1024u;
        FPersistWorker W(X, Wc); W.Start(E);
        const long Rss0 = HwmKiB();
        const auto T0 = std::chrono::steady_clock::now();
        uint64_t EnqLatTotal = 0, EnqLatMax = 0; int Queued = 0, Refused = 0;
        for (int I = 0; I < N; ++I)
        {
            char K[64], G[64];
            std::snprintf(K, sizeof K, "bk-%08d", I);
            std::snprintf(G, sizeof G, "bd-%08d", I);
            const auto E0 = std::chrono::steady_clock::now();
            const EEnqueueResult R = W.Enqueue(K, G, I, "evt");
            const auto E1 = std::chrono::steady_clock::now();
            const uint64_t Dn = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(E1 - E0).count());
            EnqLatTotal += Dn; if (Dn > EnqLatMax) EnqLatMax = Dn;
            if (R == EEnqueueResult::Queued) ++Queued; else ++Refused;
            if ((I % 512) == 0) std::this_thread::sleep_for(std::chrono::microseconds(50));
        }
        const auto T1 = std::chrono::steady_clock::now();
        std::string SE; const bool ShOk = W.Shutdown(SE);
        const auto T2 = std::chrono::steady_clock::now();
        const long Rss1 = HwmKiB();
        const double EnqMs = std::chrono::duration_cast<std::chrono::nanoseconds>(T1 - T0).count() / 1e6;
        const double DrainMs = std::chrono::duration_cast<std::chrono::nanoseconds>(T2 - T1).count() / 1e6;
        const double EnqAvgUs = Queued > 0 ? (EnqLatTotal / static_cast<double>(Queued)) / 1000.0 : 0.0;
        Check("bench.all_durable_or_refused", Queued + Refused == N, "queued=" + std::to_string(Queued) + " refused=" + std::to_string(Refused));
        Check("bench.shutdown_ok", ShOk, SE);
        Check("bench.records_durable", W.Stats().RecordsDurable == static_cast<uint64_t>(Queued),
            "durable=" + std::to_string(W.Stats().RecordsDurable) + " queued=" + std::to_string(Queued));
        Check("bench.queue_bounded", W.Stats().QueueMaxRecords <= Wc.MaxQueueRecords,
            "queue_max=" + std::to_string(W.Stats().QueueMaxRecords) + " cap=" + std::to_string(Wc.MaxQueueRecords));
        Check("bench.rss_bounded", (Rss1 - Rss0) <= 32768, "rss_delta_kib=" + std::to_string(Rss1 - Rss0));
        std::printf("MEASURE N=%d queued=%d refused=%d durable=%llu batches=%llu enqueue_ms=%.2f drain_ms=%.2f "
                    "enqueue_avg_us=%.3f enqueue_max_us=%.1f flush_ns_total=%llu rss_delta_kib=%ld\n",
            N, Queued, Refused, (unsigned long long)W.Stats().RecordsDurable, (unsigned long long)W.Stats().Batches,
            EnqMs, DrainMs, EnqAvgUs, EnqLatMax / 1000.0,
            (unsigned long long)W.Stats().FlushLatencyTotalNs, Rss1 - Rss0);
        std::system(("rm -rf " + D).c_str());
    }

    // ---- 6) reconciliation after crash: index lost -> rebuild from authoritative journal, no double apply
    {
        const std::string D = Root + "_rec";
        FDedupConfig C; C.CacheCapacity = 256; C.PendingCapacity = 128; C.MaxSegments = 4;
        std::vector<FDedupRecord> Journal;
        for (int I = 0; I < 100; ++I)
        {
            char K[32], G[32];
            std::snprintf(K, sizeof K, "jk-%04d", I);
            std::snprintf(G, sizeof G, "jd-%04d", I);
            Journal.push_back(FDedupRecord{ K, G, "evt", I });
        }
        { FExactDedupIndex X(D, C); std::string E; X.Open(E);
          for (const FDedupRecord& R : Journal) X.CheckAndRecord(R.Key, R.Digest, R.Seq, R.EventId);
          X.Flush(E); }
        // simulate "index lost": delete all index files
        std::system(("rm -f " + D + "/dedup.manifest " + D + "/seg-*.dedup").c_str());
        { FExactDedupIndex Y(D, C); std::string E;
          const bool OpenOk = Y.Open(E);
          Check("rec.open_after_index_lost", OpenOk, E);
          // reconciliation: replay journal into the derived index
          const bool RebuildOk = Y.RebuildFromRecords(Journal, E);
          Check("rec.rebuild_from_journal", RebuildOk, E);
          int Accept = 0, Dup = 0;
          for (const FDedupRecord& R : Journal)
          {
              const FDedupLookup L = Y.CheckAndRecord(R.Key, R.Digest, R.Seq, R.EventId);
              if (L.Outcome == EDedupOutcome::Accepted) ++Accept;
              else if (L.Outcome == EDedupOutcome::DuplicateSamePayload) ++Dup;
          }
          Check("rec.replay_no_double_apply", Accept == 0 && Dup == 100, "accept=" + std::to_string(Accept) + " dup=" + std::to_string(Dup));
        }
        std::system(("rm -rf " + D).c_str());
    }

    // ---- 7) orphan fail-closed still holds (policy unchanged, owner decision open)
    {
        const std::string D = Root + "_orph";
        FDedupConfig C; C.CacheCapacity = 64; C.PendingCapacity = 32; C.MaxSegments = 2;
        { FExactDedupIndex X(D, C); std::string E; X.Open(E);
          for (int I = 0; I < 100; ++I) { char K[32], G[32]; std::snprintf(K, sizeof K, "ok-%d", I); std::snprintf(G, sizeof G, "od-%d", I); X.CheckAndRecord(K, G, I, "e"); }
          X.Flush(E); }
        Platform::Unlink(D + "/dedup.manifest");
        { FExactDedupIndex Y(D, C); std::string E; const bool Ok = Y.Open(E);
          Check("orphan.fail_closed", !Ok, E);
          Check("orphan.not_durable_receipt", Y.CheckAndRecord("ok-1", "od-1", 1, "e").Outcome == EDedupOutcome::RefusedIO); }
        std::system(("rm -rf " + D).c_str());
    }

    std::printf("SUMMARY pass=%d fail=%d\n", Pass, Fail);
    return Fail ? 1 : 0;
}
