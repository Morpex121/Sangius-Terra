// TERRALAB-CONVERGENCE-IMP-2 / IMP2-02A: platform backends (POSIX + Windows).
// See WorldSimDedupPlatform.h for the documented per-backend guarantees.
#include "WorldSimNative/WorldSimDedupPlatform.h"

#include <cerrno>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#if __has_include("Windows/WindowsHWrapper.h")
#include "Windows/WindowsHWrapper.h"
#else
#include <windows.h>
#endif
#include <string>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace WorldSimNative
{
    namespace Platform
    {
#if defined(_WIN32)

        namespace
        {
            std::wstring Widen(const std::string& S)
            {
                if (S.empty()) return std::wstring();
                const int N = ::MultiByteToWideChar(CP_UTF8, 0, S.data(), static_cast<int>(S.size()), nullptr, 0);
                std::wstring W(static_cast<size_t>(N > 0 ? N : 0), L'\0');
                if (N > 0) ::MultiByteToWideChar(CP_UTF8, 0, S.data(), static_cast<int>(S.size()), &W[0], N);
                return W;
            }
            FHandle FromHandle(HANDLE H) { return (H == INVALID_HANDLE_VALUE || H == nullptr) ? InvalidHandle : reinterpret_cast<FHandle>(H); }
            HANDLE ToHandle(FHandle H) { return reinterpret_cast<HANDLE>(H); }
            void SetLastErrorText(const char* What, std::string& OutError)
            {
                OutError = std::string(What) + " failed: win32 error " + std::to_string(::GetLastError());
            }
        }

        const char* BackendName() { return "windows"; }

        FHandle OpenRead(const std::string& Path)
        {
            const std::wstring W = Widen(Path);
            HANDLE H = ::CreateFileW(W.c_str(), GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            return FromHandle(H);
        }

        FHandle OpenReadWrite(const std::string& Path, bool bTruncate)
        {
            const std::wstring W = Widen(Path);
            HANDLE H = ::CreateFileW(W.c_str(), GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, bTruncate ? CREATE_ALWAYS : OPEN_ALWAYS,
                FILE_ATTRIBUTE_NORMAL, nullptr);
            return FromHandle(H);
        }

        bool Close(FHandle H)
        {
            if (!HandleValid(H)) return false;
            return ::CloseHandle(ToHandle(H)) != 0;
        }

        int64_t ReadAt(FHandle H, uint64_t Offset, void* Dst, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            OVERLAPPED Ov;
            std::memset(&Ov, 0, sizeof(Ov));
            Ov.Offset = static_cast<DWORD>(Offset & 0xFFFFFFFFull);
            Ov.OffsetHigh = static_cast<DWORD>(Offset >> 32);
            DWORD Got = 0;
            if (!::ReadFile(ToHandle(H), Dst, static_cast<DWORD>(Size), &Got, &Ov)) return -1;
            return static_cast<int64_t>(Got);
        }

        int64_t WriteAt(FHandle H, uint64_t Offset, const void* Src, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            OVERLAPPED Ov;
            std::memset(&Ov, 0, sizeof(Ov));
            Ov.Offset = static_cast<DWORD>(Offset & 0xFFFFFFFFull);
            Ov.OffsetHigh = static_cast<DWORD>(Offset >> 32);
            DWORD Done = 0;
            if (!::WriteFile(ToHandle(H), Src, static_cast<DWORD>(Size), &Done, &Ov)) return -1;
            return static_cast<int64_t>(Done);
        }

        int64_t ReadSeq(FHandle H, void* Dst, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            DWORD Got = 0;
            if (!::ReadFile(ToHandle(H), Dst, static_cast<DWORD>(Size), &Got, nullptr)) return -1;
            return static_cast<int64_t>(Got);
        }

        int64_t WriteSeq(FHandle H, const void* Src, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            DWORD Done = 0;
            if (!::WriteFile(ToHandle(H), Src, static_cast<DWORD>(Size), &Done, nullptr)) return -1;
            return static_cast<int64_t>(Done);
        }

        bool SeekStart(FHandle H) { return SeekTo(H, 0); }

        bool SeekTo(FHandle H, uint64_t Offset)
        {
            if (!HandleValid(H)) return false;
            LARGE_INTEGER Li;
            Li.QuadPart = static_cast<LONGLONG>(Offset);
            return ::SetFilePointerEx(ToHandle(H), Li, nullptr, FILE_BEGIN) != 0;
        }

        bool FileSize(FHandle H, uint64_t& OutSize)
        {
            if (!HandleValid(H)) return false;
            LARGE_INTEGER Sz;
            if (!::GetFileSizeEx(ToHandle(H), &Sz)) return false;
            OutSize = static_cast<uint64_t>(Sz.QuadPart);
            return true;
        }

        bool Sync(FHandle H, std::string& OutError)
        {
            if (!HandleValid(H)) { OutError = "sync invalid handle"; return false; }
            if (!::FlushFileBuffers(ToHandle(H))) { SetLastErrorText("FlushFileBuffers", OutError); return false; }
            return true;
        }

        bool SyncDirectory(const std::string&, std::string&)
        {
            // Documented limitation: Windows has no portable directory fsync. Durability of the
            // rename itself relies on MOVEFILE_WRITE_THROUGH in ReplaceDurable.
            return true;
        }

        bool Exists(const std::string& Path)
        {
            const std::wstring W = Widen(Path);
            return ::GetFileAttributesW(W.c_str()) != INVALID_FILE_ATTRIBUTES;
        }

        bool Unlink(const std::string& Path)
        {
            const std::wstring W = Widen(Path);
            return ::DeleteFileW(W.c_str()) != 0;
        }

        bool ReplaceDurable(const std::string& TempPath, const std::string& FinalPath, std::string& OutError)
        {
            const std::wstring T = Widen(TempPath);
            const std::wstring F = Widen(FinalPath);
            if (!::MoveFileExW(T.c_str(), F.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                SetLastErrorText("MoveFileExW", OutError);
                return false;
            }
            return true;
        }

        bool PublishNoReplace(const std::string& TempPath, const std::string& FinalPath, std::string& OutError)
        {
            const std::wstring T = Widen(TempPath);
            const std::wstring F = Widen(FinalPath);
            // CreateHardLinkW fails if the destination exists: no overwrite. Requires NTFS.
            if (!::CreateHardLinkW(F.c_str(), T.c_str(), nullptr))
            {
                SetLastErrorText("CreateHardLinkW (no overwrite)", OutError);
                return false;
            }
            ::DeleteFileW(T.c_str());
            return true;
        }

        bool ListDirEntries(const std::string& Dir, std::vector<std::string>& OutNames)
        {
            OutNames.clear();
            const std::wstring Pattern = Widen(Dir) + L"\\*";
            WIN32_FIND_DATAW Data;
            HANDLE H = ::FindFirstFileW(Pattern.c_str(), &Data);
            if (H == INVALID_HANDLE_VALUE) return false;
            do
            {
                if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
                const int N = ::WideCharToMultiByte(CP_UTF8, 0, Data.cFileName, -1, nullptr, 0, nullptr, nullptr);
                if (N <= 1) continue;
                std::string Name(static_cast<size_t>(N - 1), '\0');
                ::WideCharToMultiByte(CP_UTF8, 0, Data.cFileName, -1, &Name[0], N, nullptr, nullptr);
                OutNames.push_back(Name);
            } while (::FindNextFileW(H, &Data));
            ::FindClose(H);
            return true;
        }

        uint64_t ProcessId() { return static_cast<uint64_t>(::GetCurrentProcessId()); }

        FHandle AcquireExclusiveLock(const std::string& Path, std::string& OutError)
        {
            const std::wstring W = Widen(Path);
            HANDLE H = ::CreateFileW(W.c_str(), GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (H == INVALID_HANDLE_VALUE) { SetLastErrorText("CreateFileW(lock)", OutError); return InvalidHandle; }
            OVERLAPPED Ov;
            std::memset(&Ov, 0, sizeof(Ov));
            if (!::LockFileEx(H, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &Ov))
            {
                SetLastErrorText("LockFileEx", OutError);
                ::CloseHandle(H);
                return InvalidHandle;
            }
            return FromHandle(H);
        }

        void ReleaseLock(FHandle H)
        {
            if (!HandleValid(H)) return;
            OVERLAPPED Ov;
            std::memset(&Ov, 0, sizeof(Ov));
            ::UnlockFileEx(ToHandle(H), 0, 1, 0, &Ov);
            ::CloseHandle(ToHandle(H));
        }

#else

        namespace
        {
            FHandle FromFd(int Fd) { return Fd < 0 ? InvalidHandle : static_cast<FHandle>(Fd); }
            int ToFd(FHandle H) { return static_cast<int>(H); }
        }

        const char* BackendName() { return "posix"; }

        FHandle OpenRead(const std::string& Path)
        {
            return FromFd(::open(Path.c_str(), O_RDONLY));
        }

        FHandle OpenReadWrite(const std::string& Path, bool bTruncate)
        {
            return FromFd(::open(Path.c_str(), O_RDWR | O_CREAT | (bTruncate ? O_TRUNC : 0), 0644));
        }

        bool Close(FHandle H)
        {
            if (!HandleValid(H)) return false;
            return ::close(ToFd(H)) == 0;
        }

        int64_t ReadAt(FHandle H, uint64_t Offset, void* Dst, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            return static_cast<int64_t>(::pread(ToFd(H), Dst, Size, static_cast<off_t>(Offset)));
        }

        int64_t WriteAt(FHandle H, uint64_t Offset, const void* Src, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            return static_cast<int64_t>(::pwrite(ToFd(H), Src, Size, static_cast<off_t>(Offset)));
        }

        int64_t ReadSeq(FHandle H, void* Dst, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            return static_cast<int64_t>(::read(ToFd(H), Dst, Size));
        }

        int64_t WriteSeq(FHandle H, const void* Src, size_t Size)
        {
            if (!HandleValid(H)) return -1;
            return static_cast<int64_t>(::write(ToFd(H), Src, Size));
        }

        bool SeekStart(FHandle H) { return SeekTo(H, 0); }

        bool SeekTo(FHandle H, uint64_t Offset)
        {
            if (!HandleValid(H)) return false;
            return ::lseek(ToFd(H), static_cast<off_t>(Offset), SEEK_SET) >= 0;
        }

        bool FileSize(FHandle H, uint64_t& OutSize)
        {
            if (!HandleValid(H)) return false;
            struct stat St;
            if (::fstat(ToFd(H), &St) != 0) return false;
            OutSize = static_cast<uint64_t>(St.st_size);
            return true;
        }

        bool Sync(FHandle H, std::string& OutError)
        {
            if (!HandleValid(H)) { OutError = "sync invalid handle"; return false; }
            if (::fsync(ToFd(H)) != 0)
            {
                OutError = "fsync failed: " + std::string(std::strerror(errno));
                return false;
            }
            return true;
        }

        bool SyncDirectory(const std::string& Dir, std::string& OutError)
        {
            if (Dir.empty()) return true;
            const int DirFd = ::open(Dir.c_str(), O_RDONLY);
            if (DirFd < 0)
            {
                OutError = "dir open failed: " + std::string(std::strerror(errno));
                return false;
            }
            const bool bOk = ::fsync(DirFd) == 0;
            if (!bOk) OutError = "dir fsync failed: " + std::string(std::strerror(errno));
            ::close(DirFd);
            return bOk;
        }

        bool Exists(const std::string& Path)
        {
            struct stat St;
            return ::stat(Path.c_str(), &St) == 0;
        }

        bool Unlink(const std::string& Path)
        {
            return ::unlink(Path.c_str()) == 0;
        }

        bool ReplaceDurable(const std::string& TempPath, const std::string& FinalPath, std::string& OutError)
        {
            if (::rename(TempPath.c_str(), FinalPath.c_str()) != 0)
            {
                OutError = "rename failed: " + std::string(std::strerror(errno));
                return false;
            }
            const std::string Dir = FinalPath.substr(0, FinalPath.find_last_of('/'));
            if (!Dir.empty()) return SyncDirectory(Dir, OutError);
            return true;
        }

        bool PublishNoReplace(const std::string& TempPath, const std::string& FinalPath, std::string& OutError)
        {
            if (::link(TempPath.c_str(), FinalPath.c_str()) != 0)
            {
                OutError = "link failed (no overwrite): " + std::string(std::strerror(errno));
                return false;
            }
            ::unlink(TempPath.c_str());
            const std::string Dir = FinalPath.substr(0, FinalPath.find_last_of('/'));
            if (!Dir.empty()) return SyncDirectory(Dir, OutError);
            return true;
        }

        bool ListDirEntries(const std::string& Dir, std::vector<std::string>& OutNames)
        {
            OutNames.clear();
            DIR* D = ::opendir(Dir.c_str());
            if (!D) return false;
            struct dirent* Ent = nullptr;
            while ((Ent = ::readdir(D)) != nullptr)
            {
                const std::string Name = Ent->d_name;
                if (Name == "." || Name == "..") continue;
                OutNames.push_back(Name);
            }
            ::closedir(D);
            return true;
        }

        uint64_t ProcessId() { return static_cast<uint64_t>(::getpid()); }

        FHandle AcquireExclusiveLock(const std::string& Path, std::string& OutError)
        {
            const int Fd = ::open(Path.c_str(), O_RDWR | O_CREAT, 0644);
            if (Fd < 0)
            {
                OutError = "lock open failed: " + std::string(std::strerror(errno));
                return InvalidHandle;
            }
            if (::flock(Fd, LOCK_EX | LOCK_NB) != 0)
            {
                OutError = "lock already held: " + std::string(std::strerror(errno));
                ::close(Fd);
                return InvalidHandle;
            }
            return FromFd(Fd);
        }

        void ReleaseLock(FHandle H)
        {
            if (!HandleValid(H)) return;
            ::flock(ToFd(H), LOCK_UN);
            ::close(ToFd(H));
        }

#endif
    }
}
