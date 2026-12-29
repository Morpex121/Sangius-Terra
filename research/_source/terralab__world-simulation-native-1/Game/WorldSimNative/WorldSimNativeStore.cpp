#include "WorldSimNative/WorldSimNativeStore.h"

#include "WorldSimNative/WorldSimNativeCrypto.h"
#include "WorldSimNative/WorldSimNativeFaults.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace WorldSimNative
{
    namespace WsStoreFs
    {
        bool Exists(const std::string& Path);
        bool ReadAll(const std::string& Path, std::string& Out);
        bool RemoveIfExists(const std::string& Path);
        void SyncDirectory(const std::string& Dir);
        bool WriteTemp(const std::string& TempPath, const std::string& Data,
            const std::string& CrashPoint, bool& bCrashed, std::string& OutCrash, std::string& OutError);
        bool ReplaceFile(const std::string& TempPath, const std::string& FinalPath, std::string& OutError);
    }

    namespace WsStoreDetail
    {
        std::string JoinPath(const std::string& Dir, const std::string& Name)
        {
            return (std::filesystem::path(Dir) / std::filesystem::path(Name)).string();
        }

        std::string GenName(int64_t Gen)
        {
            char Buffer[64];
            std::snprintf(Buffer, sizeof(Buffer), "gen_%06lld.json", static_cast<long long>(Gen));
            return std::string(Buffer);
        }

        // Implements the Python _atomic_write crash-point semantics without exceptions.
        bool AtomicWrite(const std::string& TempPath, const std::string& FinalPath, const std::string& Data,
            const std::string& CrashPoint, const std::string& CrashOnReplace,
            std::string& OutCrash, std::string& OutError)
        {
            OutCrash.clear();
            if (CrashPoint == "before_temp")
            {
                OutCrash = "before_temp";
                return false;
            }
            if (WsStoreFs::Exists(TempPath)) WsStoreFs::RemoveIfExists(TempPath);
            std::string WriteCrash = CrashPoint;
            if (CrashPoint == "mid_manifest")
            {
                if (WsStoreFs::Exists(TempPath)) WsStoreFs::RemoveIfExists(TempPath);
                bool bCrashed = false;
                std::string InnerCrash, Err;
                if (!WsStoreFs::WriteTemp(TempPath, Data, "mid_temp", bCrashed, InnerCrash, Err))
                {
                    OutCrash = "mid_manifest";
                    OutError = Err;
                    return false;
                }
                return true;
            }
            bool bCrashed = false;
            std::string CrashName, WriteError;
            if (!WsStoreFs::WriteTemp(TempPath, Data, WriteCrash, bCrashed, CrashName, WriteError))
            {
                OutCrash = CrashName.empty() ? CrashPoint : CrashName;
                OutError = WriteError;
                return false;
            }
            std::string ReplaceError;
            if (!WsStoreFs::ReplaceFile(TempPath, FinalPath, ReplaceError))
            {
                OutError = ReplaceError;
                return false;
            }
            if (!CrashOnReplace.empty())
            {
                OutCrash = CrashOnReplace;
                return false;
            }
            WsStoreFs::SyncDirectory(std::filesystem::path(FinalPath).parent_path().string());
            return true;
        }

        bool ParseJsonFile(const std::string& Path, FWsJson& Out, std::string& OutError)
        {
            std::string Raw;
            if (!WsStoreFs::ReadAll(Path, Raw))
            {
                OutError = "missing";
                return false;
            }
            return WsParseJsonStrict(Raw, Out, OutError);
        }

        FWsJson NullOrValue(const FWsJson& Value) { return Value; }
    }

    std::string WsStoreMakeTestRoot()
    {
        namespace Fs = std::filesystem;
        static std::atomic<uint64_t> Counter{0};
        std::error_code Ec;
        Fs::path Base = Fs::temp_directory_path(Ec);
        if (Ec) Base = Fs::path(".");
        for (int Attempt = 0; Attempt < 1000; ++Attempt)
        {
            const uint64_t Tick = static_cast<uint64_t>(
                std::chrono::high_resolution_clock::now().time_since_epoch().count());
            const uint64_t Seq = Counter.fetch_add(1);
            const uint32_t Mix = static_cast<uint32_t>((Tick ^ (Seq * 0x9E3779B97F4A7C15ull)) & 0xffffffffull);
            char Suffix[32];
            std::snprintf(Suffix, sizeof(Suffix), "worldsim-rd-store-%08x", Mix);
            const Fs::path Candidate = Base / Suffix;
            if (Fs::create_directory(Candidate, Ec) && !Ec)
                return Candidate.string();
            Ec.clear();
        }
        return std::string();
    }

    bool WsStoreIsValidCrashPoint(const std::string& CrashPoint)
    {
        return CrashPoint == "before_temp" || CrashPoint == "mid_temp"
            || CrashPoint == "after_temp_fsync" || CrashPoint == "after_gen_replace"
            || CrashPoint == "mid_manifest" || CrashPoint == "after_manifest";
    }

    FWsTestStore::FWsTestStore(const std::string& InRoot)
    {
        std::error_code Ec;
        const std::filesystem::path Abs = std::filesystem::absolute(std::filesystem::path(InRoot), Ec);
        Root = Ec ? InRoot : Abs.string();
        std::filesystem::create_directories(std::filesystem::path(Root), Ec);
    }

    std::string FWsTestStore::GetManifestPath() const { return WsStoreDetail::JoinPath(Root, "manifest.json"); }
    std::string FWsTestStore::GetPrevManifestPath() const { return WsStoreDetail::JoinPath(Root, "manifest.prev.json"); }
    std::string FWsTestStore::GetGenerationPath(int64_t Generation) const
    {
        return WsStoreDetail::JoinPath(Root, WsStoreDetail::GenName(Generation));
    }

    namespace WsStoreDetail
    {
        bool ReadCurrentManifest(const std::string& Root, FWsJson& Out, bool& bPresent)
        {
            bPresent = false;
            const std::string Path = JoinPath(Root, "manifest.json");
            if (!WsStoreFs::Exists(Path)) return false;
            bPresent = true;
            std::string Error;
            if (!ParseJsonFile(Path, Out, Error) || !Out.IsObject()) return false;
            return true;
        }

        int64_t NextGeneration(const std::string& Root)
        {
            int64_t MaxGen = 0;
            std::error_code Ec;
            for (const auto& Entry : std::filesystem::directory_iterator(std::filesystem::path(Root), Ec))
            {
                const std::string Name = Entry.path().filename().string();
                if (Name.size() > 9 && Name.compare(0, 4, "gen_") == 0 && Name.compare(Name.size() - 5, 5, ".json") == 0)
                {
                    const std::string Num = Name.substr(4, Name.size() - 9);
                    int64_t Parsed = 0;
                    const auto Res = std::from_chars(Num.data(), Num.data() + Num.size(), Parsed);
                    if (Res.ec == std::errc() && Res.ptr == Num.data() + Num.size())
                        MaxGen = std::max(MaxGen, Parsed);
                }
            }
            FWsJson M; bool bPresent = false;
            if (ReadCurrentManifest(Root, M, bPresent))
            {
                const FWsJson* G = M.Find("generation");
                if (G && G->IsInt() && G->IntValue > MaxGen) MaxGen = G->IntValue;
            }
            return MaxGen + 1;
        }

        std::string MakeManifest(int64_t Gen, const std::string& Data, const FWsJson& Payload)
        {
            FWsJson M = FWsJson::MakeObject();
            M.Set("format", FWsJson::MakeString("worldsim-store/v1"));
            M.Set("generation", FWsJson::MakeInt(Gen));
            M.Set("size", FWsJson::MakeInt(static_cast<int64_t>(Data.size())));
            M.Set("payload_sha256", FWsJson::MakeString(WsCryptoSha256Hex(Data)));
            const FWsJson* SH = Payload.IsObject() ? Payload.Find("state_hash") : nullptr;
            M.Set("state_hash", SH ? *SH : FWsJson::MakeNull());
            return WsCanonicalJsonOrEmpty(M);
        }

        bool ReadGeneration(const std::string& Root, const FWsJson& Manifest,
            int64_t& OutGen, FWsJson& OutPayload, std::string& OutError)
        {
            const FWsJson* GenField = Manifest.Find("generation");
            const FWsJson* DigestField = Manifest.Find("payload_sha256");
            if (!GenField || !GenField->IsInt() || GenField->IntValue < 1
                || !DigestField || !DigestField->IsString())
            {
                OutError = "manifest fields invalid";
                return false;
            }
            const int64_t Gen = GenField->IntValue;
            const std::string Path = JoinPath(Root, GenName(Gen));
            if (!WsStoreFs::Exists(Path))
            {
                OutError = "generation file missing";
                return false;
            }
            std::string Data;
            if (!WsStoreFs::ReadAll(Path, Data))
            {
                OutError = "generation file unreadable";
                return false;
            }
            const bool bFaultNoChecksum = WsIsFault(EWsFault::StoreNonatomicNoChecksum);
            if (!bFaultNoChecksum && WsCryptoSha256Hex(Data) != DigestField->StringValue)
            {
                OutError = "checksum mismatch";
                return false;
            }
            std::string ParseError;
            FWsJson Payload;
            if (!WsParseJsonStrict(Data, Payload, ParseError))
            {
                OutError = "payload JSON invalid: " + ParseError;
                return false;
            }
            if (!bFaultNoChecksum && Payload.IsObject())
            {
                const FWsJson* ManifestStateHash = Manifest.Find("state_hash");
                if (ManifestStateHash && !ManifestStateHash->IsNull())
                {
                    const FWsJson* PayloadStateHash = Payload.Find("state_hash");
                    if (!PayloadStateHash || !WsJsonEqual(*PayloadStateHash, *ManifestStateHash))
                    {
                        OutError = "manifest state_hash mismatch";
                        return false;
                    }
                }
            }
            OutGen = Gen;
            OutPayload = std::move(Payload);
            return true;
        }
    }

    FWsStoreCommitResult FWsTestStore::Commit(const FWsJson& Payload, const std::string& CrashAt)
    {
        using namespace WsStoreDetail;
        FWsStoreCommitResult R;
        if (!CrashAt.empty() && !WsStoreIsValidCrashPoint(CrashAt))
        {
            R.Error = "unknown crash point: " + CrashAt;
            return R;
        }
        std::string CanonError;
        std::string Data;
        if (!WsCanonicalJson(Payload, Data, CanonError))
        {
            R.Error = CanonError;
            return R;
        }
        const int64_t Gen = NextGeneration(Root);
        const std::string GenPath = GetGenerationPath(Gen);
        if (WsIsFault(EWsFault::StoreNonatomicNoChecksum))
        {
            const std::string ManifestBytes = MakeManifest(Gen, Data, Payload);
            {
                FILE* F = nullptr;
#if defined(_WIN32)
                if (fopen_s(&F, GetManifestPath().c_str(), "wb") != 0) F = nullptr;
#else
                F = std::fopen(GetManifestPath().c_str(), "wb");
#endif
                if (F)
                {
                    std::fwrite(ManifestBytes.data(), 1, ManifestBytes.size(), F);
                    std::fflush(F);
#if defined(_WIN32)
                    _commit(_fileno(F));
#else
                    ::fsync(fileno(F));
#endif
                    std::fclose(F);
                }
            }
            {
                FILE* F = nullptr;
#if defined(_WIN32)
                if (fopen_s(&F, GenPath.c_str(), "wb") != 0) F = nullptr;
#else
                F = std::fopen(GenPath.c_str(), "wb");
#endif
                if (F)
                {
                    if (CrashAt == "mid_temp" || CrashAt == "after_temp_fsync")
                    {
                        const size_t Half = Data.empty() ? 1 : (Data.size() / 2 > 0 ? Data.size() / 2 : 1);
                        const size_t Bytes = Half > Data.size() ? Data.size() : Half;
                        if (Bytes > 0) std::fwrite(Data.data(), 1, Bytes, F);
                        std::fflush(F);
                        std::fclose(F);
                        R.bCrashed = true; R.CrashPoint = CrashAt;
                        return R;
                    }
                    std::fwrite(Data.data(), 1, Data.size(), F);
                    std::fflush(F);
                    std::fclose(F);
                }
            }
            if (!CrashAt.empty())
            {
                R.bCrashed = true; R.CrashPoint = CrashAt;
                return R;
            }
            R.bOk = true; R.Generation = Gen; R.Path = GenPath;
            R.PayloadSha256 = WsCryptoSha256Hex(Data);
            return R;
        }

        std::string Crash, Err;
        if (!AtomicWrite(GenPath + ".tmp", GenPath, Data, CrashAt,
            CrashAt == "after_gen_replace" ? std::string("after_gen_replace") : std::string(), Crash, Err))
        {
            if (!Crash.empty()) { R.bCrashed = true; R.CrashPoint = Crash; R.Error = Err; }
            else R.Error = Err.empty() ? "gen write failed" : Err;
            return R;
        }
        if (WsStoreFs::Exists(GetManifestPath()))
        {
            std::string PrevBytes;
            if (WsStoreFs::ReadAll(GetManifestPath(), PrevBytes))
            {
                std::string PrevCrash, PrevErr;
                const bool bPrevOk = AtomicWrite(GetPrevManifestPath() + ".tmp", GetPrevManifestPath(),
                    PrevBytes, std::string(), std::string(), PrevCrash, PrevErr);
                if (!bPrevOk) { R.Error = PrevErr.empty() ? "prev manifest write failed" : PrevErr; return R; }
            }
        }
        const std::string NewManifest = MakeManifest(Gen, Data, Payload);
        const std::string ManifestCrash = CrashAt == "mid_manifest" ? "mid_manifest" : std::string();
        const std::string ReplaceCrash = CrashAt == "after_manifest" ? "after_manifest" : std::string();
        if (!AtomicWrite(GetManifestPath() + ".tmp", GetManifestPath(), NewManifest,
            ManifestCrash, ReplaceCrash, Crash, Err))
        {
            if (!Crash.empty()) { R.bCrashed = true; R.CrashPoint = Crash; R.Error = Err; }
            else R.Error = Err.empty() ? "manifest write failed" : Err;
            return R;
        }
        R.bOk = true;
        R.Generation = Gen;
        R.Path = GenPath;
        R.PayloadSha256 = WsCryptoSha256Hex(Data);
        return R;
    }

    FWsStoreRecoverResult FWsTestStore::Recover() const
    {
        using namespace WsStoreDetail;
        FWsStoreRecoverResult R;
        std::string Errors;
        const std::pair<const char*, std::string> Sources[2] = {
            {"current", GetManifestPath()}, {"previous", GetPrevManifestPath()}
        };
        for (const auto& Source : Sources)
        {
            if (!WsStoreFs::Exists(Source.second))
            {
                if (!Errors.empty()) Errors += "; ";
                Errors += std::string(Source.first) + ": missing";
                continue;
            }
            FWsJson Manifest;
            std::string JsonErr;
            if (!ParseJsonFile(Source.second, Manifest, JsonErr) || !Manifest.IsObject())
            {
                if (!Errors.empty()) Errors += "; ";
                Errors += std::string(Source.first) + ": " + (JsonErr.empty() ? std::string("bad manifest") : JsonErr);
                continue;
            }
            int64_t Gen = 0;
            FWsJson Payload;
            std::string ReadErr;
            if (ReadGeneration(Root, Manifest, Gen, Payload, ReadErr))
            {
                R.bOk = true;
                R.Generation = Gen;
                R.Payload = std::move(Payload);
                R.Manifest = std::move(Manifest);
                return R;
            }
            if (!Errors.empty()) Errors += "; ";
            Errors += std::string(Source.first) + ": " + ReadErr;
        }
        R.bOk = false;
        R.Error = "StoreCorrupt: no valid committed generation: " + Errors;
        return R;
    }

    void FWsTestStore::Cleanup() const
    {
        std::error_code Ec;
        std::filesystem::remove_all(std::filesystem::path(Root), Ec);
    }
}
