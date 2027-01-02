// TERRALAB-CONVERGENCE-IMPLEMENTATION-2 / IMP2-02A (owner A, durability/journal receipt).
// Platform backend split: POSIX and Windows implementations with documented guarantees.
//
// Guarantees (per backend):
//   Sync(h):        POSIX fsync(fd) | Windows FlushFileBuffers(handle). Data+file metadata durable.
//   SyncDirectory:  POSIX open(dir)+fsync | Windows has no directory fsync; returns true and relies on
//                   MOVEFILE_WRITE_THROUGH on replace (documented, NOT equivalent to POSIX dir fsync).
//   ReplaceDurable: POSIX rename(2)+dir fsync | Windows MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH).
//   PublishNoReplace: POSIX link(2) (EEXIST if target exists) | Windows CreateHardLinkW (fails if target
//                   exists; requires NTFS). Never overwrites, never truncates. Durability of the final
//                   name is only guaranteed after Sync(h) on the handle and SyncDirectory(dir) on POSIX.
//   AcquireExclusiveLock: POSIX flock(LOCK_EX|LOCK_NB) | Windows LockFileEx(EXCLUSIVE|FAIL_IMMEDIATELY).
//                   Advisory single-writer lock; acquiring a second time in the same process fails
//                   closed (returns InvalidHandle + error), never silently ignores the conflict.
//
// A plain close()/CloseHandle() is NOT durability: callers must call Sync() before publishing.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace WorldSimNative
{
    namespace Platform
    {
        using FHandle = intptr_t;
        constexpr FHandle InvalidHandle = static_cast<FHandle>(-1);

        inline bool HandleValid(FHandle H) { return H != InvalidHandle; }

        FHandle OpenRead(const std::string& Path);
        FHandle OpenReadWrite(const std::string& Path, bool bTruncate);
        bool Close(FHandle H);

        // Return bytes transferred, or < 0 on error.
        int64_t ReadAt(FHandle H, uint64_t Offset, void* Dst, size_t Size);
        int64_t WriteAt(FHandle H, uint64_t Offset, const void* Src, size_t Size);
        int64_t ReadSeq(FHandle H, void* Dst, size_t Size);
        int64_t WriteSeq(FHandle H, const void* Src, size_t Size);
        bool SeekStart(FHandle H);
        bool SeekTo(FHandle H, uint64_t Offset);

        bool FileSize(FHandle H, uint64_t& OutSize);
        bool Sync(FHandle H, std::string& OutError);
        bool SyncDirectory(const std::string& Dir, std::string& OutError);

        bool Exists(const std::string& Path);
        bool Unlink(const std::string& Path);
        bool ReplaceDurable(const std::string& TempPath, const std::string& FinalPath, std::string& OutError);
        bool PublishNoReplace(const std::string& TempPath, const std::string& FinalPath, std::string& OutError);
        bool ListDirEntries(const std::string& Dir, std::vector<std::string>& OutNames);

        uint64_t ProcessId();
        const char* BackendName();

        FHandle AcquireExclusiveLock(const std::string& Path, std::string& OutError);
        void ReleaseLock(FHandle H);
    }
}
