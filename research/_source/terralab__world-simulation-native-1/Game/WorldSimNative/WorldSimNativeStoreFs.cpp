// File-system primitives for the test-only store. Kept in a separate local
// translation unit so the crash-point logic stays readable and auditable.
#include "WorldSimNative/WorldSimNativeStore.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace WorldSimNative
{
    namespace WsStoreFs
    {
        bool Exists(const std::string& Path)
        {
            std::error_code Ec;
            return std::filesystem::exists(std::filesystem::path(Path), Ec);
        }

        bool ReadAll(const std::string& Path, std::string& Out)
        {
            FILE* F = nullptr;
#if defined(_WIN32)
            if (fopen_s(&F, Path.c_str(), "rb") != 0) F = nullptr;
#else
            F = std::fopen(Path.c_str(), "rb");
#endif
            if (!F) return false;
            Out.clear();
            char Buffer[8192];
            size_t N = 0;
            while ((N = std::fread(Buffer, 1, sizeof(Buffer), F)) > 0) Out.append(Buffer, N);
            std::fclose(F);
            return true;
        }

        bool RemoveIfExists(const std::string& Path)
        {
            std::error_code Ec;
            std::filesystem::remove(std::filesystem::path(Path), Ec);
            return !Ec;
        }

        void SyncDirectory(const std::string& Dir)
        {
#if defined(_WIN32)
            const std::wstring WDir = std::filesystem::path(Dir).wstring();
            HANDLE H = CreateFileW(WDir.c_str(), 0,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (H != INVALID_HANDLE_VALUE)
            {
                FlushFileBuffers(H);
                CloseHandle(H);
            }
#else
            const int Fd = ::open(Dir.c_str(), O_RDONLY);
            if (Fd >= 0)
            {
                ::fsync(Fd);
                ::close(Fd);
            }
#endif
        }

        bool WriteTemp(const std::string& TempPath, const std::string& Data,
            const std::string& CrashPoint, bool& bCrashed, std::string& OutCrash, std::string& OutError)
        {
            bCrashed = false;
            FILE* F = nullptr;
#if defined(_WIN32)
            if (fopen_s(&F, TempPath.c_str(), "wb") != 0) F = nullptr;
#else
            F = std::fopen(TempPath.c_str(), "wb");
#endif
            if (!F)
            {
                OutError = "cannot open temp file: " + TempPath;
                return false;
            }
            if (CrashPoint == "mid_temp")
            {
                const size_t Half = Data.empty() ? 1 : (Data.size() / 2 > 0 ? Data.size() / 2 : 1);
                const size_t Bytes = Half > Data.size() ? Data.size() : Half;
                if (Bytes > 0) std::fwrite(Data.data(), 1, Bytes, F);
                std::fflush(F);
#if defined(_WIN32)
                _commit(_fileno(F));
#else
                ::fsync(fileno(F));
#endif
                std::fclose(F);
                bCrashed = true;
                OutCrash = "mid_temp";
                return false;
            }
            if (!Data.empty()) std::fwrite(Data.data(), 1, Data.size(), F);
            std::fflush(F);
#if defined(_WIN32)
            _commit(_fileno(F));
#else
            ::fsync(fileno(F));
#endif
            std::fclose(F);
            if (CrashPoint == "after_temp_fsync")
            {
                bCrashed = true;
                OutCrash = "after_temp_fsync";
                return false;
            }
            return true;
        }

        bool ReplaceFile(const std::string& TempPath, const std::string& FinalPath, std::string& OutError)
        {
#if defined(_WIN32)
            const std::wstring WTemp = std::filesystem::path(TempPath).wstring();
            const std::wstring WFinal = std::filesystem::path(FinalPath).wstring();
            if (!MoveFileExW(WTemp.c_str(), WFinal.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                OutError = "replace failed";
                return false;
            }
            return true;
#else
            if (::rename(TempPath.c_str(), FinalPath.c_str()) != 0)
            {
                OutError = "replace failed";
                return false;
            }
            return true;
#endif
        }
    }
}
