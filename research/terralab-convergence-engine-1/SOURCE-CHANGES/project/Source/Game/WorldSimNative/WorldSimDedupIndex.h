// TERRALAB-CONVERGENCE-IMP-01A (candidate, branch terralab/convergence-impl-1-persistence).
// Bounded exact dedup cache + durable exact disk index for the World event journal.
//
// Contract (see sandbox/IMP-01A/CONTRACTS.md):
//  - The world journal (FWsEventLog::Events) stays authoritative and is NOT changed.
//  - This index is a durable, exact, sidecar dedup authority: same key + same digest => duplicate;
//    same key + different digest => Conflict (refused, nothing recorded).
//  - NOT a Bloom filter: lookups are exact byte comparisons against stored keys.
//  - RAM is bounded: bounded LRU cache + bounded pending buffer + bounded segment count.
//  - On-disk format is versioned (segment magic/version + manifest version) and fail-closed.
//  - Losing the index file never loses world history: it can be rebuilt from the journal.
#pragma once

#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace WorldSimNative
{
    enum class EDedupOutcome : uint8_t
    {
        Accepted = 0,
        DuplicateSamePayload,
        Conflict,
        RefusedBadInput,
        RefusedIO,
    };

    const char* DedupOutcomeName(EDedupOutcome Outcome);

    struct FDedupRecord
    {
        std::string Key;
        std::string Digest;
        std::string EventId;
        int64_t Seq = 0;
    };

    struct FDedupLookup
    {
        EDedupOutcome Outcome = EDedupOutcome::Accepted;
        int64_t Seq = 0;
        std::string EventId;
        std::string Message;
    };

    struct FDedupStats
    {
        uint64_t Accepted = 0;
        uint64_t Duplicates = 0;
        uint64_t Conflicts = 0;
        uint64_t CacheHits = 0;
        uint64_t CacheMisses = 0;
        uint64_t CacheEvictions = 0;
        uint64_t DiskLookups = 0;
        uint64_t MaintenanceFailures = 0;
        uint64_t SegmentMerges = 0;
        uint64_t RefusedBadInput = 0;
        uint64_t RefusedIO = 0;
        size_t CacheCount = 0;
        size_t PendingCount = 0;
        size_t SegmentCount = 0;
        uint64_t DiskRecords = 0;
        // IMP2-01A compaction telemetry
        uint64_t CompactionPasses = 0;
        uint64_t CompactionDuplicatesRemoved = 0;
        uint64_t CompactionTempPeakBytes = 0;
        uint64_t CompactionRecordsEmitted = 0;
    };

    struct FDedupConfig
    {
        size_t CacheCapacity = 65536;   // bounded LRU cache entries in RAM
        size_t PendingCapacity = 8192;  // bounded pending buffer before a segment flush
        size_t MaxSegments = 8;         // bounded number of segments; merge on overflow
        size_t MaxKeyBytes = 512;       // explicit limit; longer keys are refused, never truncated
        size_t MaxDigestBytes = 128;
        size_t MaxEventIdBytes = 128;
        // IMP2-01A (R-04): streaming compaction budget. Working buffers are bounded by this;
        // the value 32 MiB is a configurable target, NOT a production requirement.
        size_t CompactBufferBytes = 32u * 1024u * 1024u;
        size_t CompactFanIn = 8;        // max runs merged in one pass (also bounds open files)
        size_t CompactSparseStride = 64; // one sparse key per N records in RAM
        // IMP2-04A / F4: optional fail-closed cap for RebuildFromRecords (0 = unlimited, the
        // default, so existing behaviour is unchanged). Rebuild peak memory is O(N); a positive
        // value refuses a rebuild whose input exceeds it BEFORE the map is allocated.
        size_t RebuildMaxRecords = 0;
    };

    class FExactDedupIndex
    {
    public:
        explicit FExactDedupIndex(std::string InDirectory, FDedupConfig InConfig = FDedupConfig());
        ~FExactDedupIndex();

        FExactDedupIndex(const FExactDedupIndex&) = delete;
        FExactDedupIndex& operator=(const FExactDedupIndex&) = delete;

        // Loads the manifest and all segments (exact, fail-closed on unknown version / bad CRC).
        bool Open(std::string& OutError);

        // Exact check + record. Duplicate and Conflict do NOT modify state.
        FDedupLookup CheckAndRecord(const std::string& Key, const std::string& Digest, int64_t Seq,
            const std::string& EventId);

        // Persist the pending buffer as a new sorted segment (fsync + atomic rename + manifest).
        bool Flush(std::string& OutError);

        // Rebuild the durable index from an authoritative journal (records only; no journal change).
        bool RebuildFromRecords(const std::vector<FDedupRecord>& Records, std::string& OutError);

        // Explicit compaction: merge every segment + pending into one segment (equivalence checked).
        bool Compact(std::string& OutError);

        // Drop the in-memory cache only (RAM bound test); durable index is untouched.
        void ClearCache();

        const FDedupStats& Stats() const { return StatsValue; }
        const FDedupConfig& Config() const { return ConfigValue; }
        const std::string& Directory() const { return DirectoryValue; }

    private:
        struct FCacheEntry
        {
            std::string Digest;
            std::string EventId;
            int64_t Seq = 0;
        };

        struct FSegmentInfo
        {
            std::string FileName;
            uint64_t RecordCount = 0;
            uint64_t DataEnd = 0;
            uint64_t OffsetsBegin = 0;
            // Sparse key index (RAM = O(DiskRecords / 64)), rebuilt from the segment on Open.
            std::string LastVerifiedKey;
            std::vector<std::string> SparseKeys;
            std::vector<uint64_t> SparseOffsets;
        };

        bool LoadManifest(std::string& OutError);
        bool SaveManifest(std::string& OutError);
        bool SaveManifestFor(const std::vector<FSegmentInfo>& NewSegments, uint64_t NewNextSegmentId,
            const std::vector<std::string>& SupersededNames, std::string& OutError);
        bool WriteSegment(const std::string& FileName, const std::vector<FDedupRecord>& Sorted, std::string& OutError);
        bool ReadSegmentInfo(const std::string& FileName, FSegmentInfo& OutInfo, std::string& OutError);
        bool BinarySearchSegment(const FSegmentInfo& Info, const std::string& Key, bool& bFound,
            FDedupRecord& OutRecord, std::string& OutError) const;
        bool FindDurable(const std::string& Key, bool& bFound, FDedupRecord& OutRecord, std::string& OutError);
        void CacheInsert(const std::string& Key, const FCacheEntry& Entry);
        bool CacheFind(const std::string& Key, FCacheEntry& OutEntry);
        void FlushPendingInto(std::vector<FDedupRecord>& OutRecords) const;

        std::string DirectoryValue;
        FDedupConfig ConfigValue;
        FDedupStats StatsValue;
        std::vector<FSegmentInfo> Segments;
        std::vector<std::string> SupersededFromManifest;
        std::map<std::string, FCacheEntry> Pending;
        std::list<std::pair<std::string, FCacheEntry>> CacheList;
        std::unordered_map<std::string, std::list<std::pair<std::string, FCacheEntry>>::iterator> CacheMap;
        uint64_t NextSegmentId = 1;
        bool bOpen = false;
    };
}
