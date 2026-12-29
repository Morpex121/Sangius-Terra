// WORLD-SIMULATION-NATIVE-1: test-only crash-safe store (temp + fsync + replace
// + manifest + retained previous manifest + sha256). Never points at production
// Saved slots by default; all roots are caller-supplied or OS-temp prefixes.
// Atomic disk semantics are NOT claimed beyond the OS calls used; see REPORT.
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"

#include <cstdint>
#include <string>

namespace WorldSimNative
{
    struct FWsStoreCommitResult
    {
        bool bOk = false;
        bool bCrashed = false;
        std::string CrashPoint;
        int64_t Generation = 0;
        std::string Path;
        std::string PayloadSha256;
        std::string Error;
    };

    struct FWsStoreRecoverResult
    {
        bool bOk = false;
        int64_t Generation = 0;
        FWsJson Payload;
        FWsJson Manifest;
        std::string Error;
    };

    std::string WsStoreMakeTestRoot();
    bool WsStoreIsValidCrashPoint(const std::string& CrashPoint);

    class FWsTestStore
    {
    public:
        explicit FWsTestStore(const std::string& InRoot);

        FWsStoreCommitResult Commit(const FWsJson& Payload, const std::string& CrashAt = std::string());
        FWsStoreRecoverResult Recover() const;
        void Cleanup() const;

        const std::string& GetRoot() const { return Root; }
        std::string GetManifestPath() const;
        std::string GetPrevManifestPath() const;
        std::string GetGenerationPath(int64_t Generation) const;

    private:
        std::string Root;
    };
}
