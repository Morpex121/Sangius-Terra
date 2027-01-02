// TERRALAB-CONVERGENCE-IMP-01A/02A candidate (branch terralab/convergence-impl-1-persistence).
// Portable C++20, no UE dependency, no Windows-only API.
// Bounded RAM cache + durable exact disk index (NOT a Bloom filter): every hit is an exact
// byte comparison against a stored key, either in the bounded LRU cache or in a sorted on-disk segment.
#include "WorldSimNative/WorldSimDedupIndex.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <filesystem>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <sys/stat.h>
#include <sys/types.h>

#include "WorldSimNative/WorldSimDedupPlatform.h"

#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace WorldSimNative
{
    namespace
    {
        using FHandle = Platform::FHandle;
        using Platform::InvalidHandle;

        const char GSegmentMagic[8] = { 'W', 'S', 'D', 'E', 'D', 'U', 'P', '\0' };
        const char GSegmentMagicEnd[8] = { 'W', 'S', 'D', 'E', 'D', 'E', 'N', 'D' };
        const uint32_t GSegmentVersion = 1;
        const char* const GManifestName = "dedup.manifest";
        const char* const GManifestHeader = "DEDUP_MANIFEST v1";
        const size_t GSparseStride = 64;
        const uint64_t GTrailer = 8 + 8 + 4 + 8;

        uint32_t Crc32(const void* Data, size_t Size)
        {
            static uint32_t Table[256];
            static bool bInit = false;
            if (!bInit)
            {
                for (uint32_t i = 0; i < 256; ++i)
                {
                    uint32_t c = i;
                    for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
                    Table[i] = c;
                }
                bInit = true;
            }
            const uint8_t* P = static_cast<const uint8_t*>(Data);
            uint32_t C = 0xFFFFFFFFu;
            for (size_t i = 0; i < Size; ++i) C = Table[(C ^ P[i]) & 0xFFu] ^ (C >> 8);
            return C ^ 0xFFFFFFFFu;
        }

        void AppendU32(std::string& Out, uint32_t V)
        {
            char B[4];
            for (int i = 0; i < 4; ++i) B[i] = static_cast<char>((V >> (8 * i)) & 0xFFu);
            Out.append(B, 4);
        }
        void AppendU64(std::string& Out, uint64_t V)
        {
            char B[8];
            for (int i = 0; i < 8; ++i) B[i] = static_cast<char>((V >> (8 * i)) & 0xFFu);
            Out.append(B, 8);
        }
        uint32_t ReadU32(const char* P)
        {
            uint32_t V = 0;
            for (int i = 0; i < 4; ++i) V |= (static_cast<uint32_t>(static_cast<uint8_t>(P[i])) << (8 * i));
            return V;
        }
        uint64_t ReadU64(const char* P)
        {
            uint64_t V = 0;
            for (int i = 0; i < 8; ++i) V |= (static_cast<uint64_t>(static_cast<uint8_t>(P[i])) << (8 * i));
            return V;
        }

        bool WriteFileDurable(const std::string& Path, const std::string& Bytes, std::string& OutError)
        {
            const std::string TempPath = Path + ".tmp";
            const FHandle Fd = Platform::OpenReadWrite(TempPath.c_str(), true);
            if (Fd < 0)
            {
                OutError = "open temp failed: " + std::string(std::strerror(errno)) + " (" + TempPath + ")";
                return false;
            }
            size_t Written = 0;
            while (Written < Bytes.size())
            {
                const int64_t N = Platform::WriteSeq(Fd, Bytes.data() + Written, Bytes.size() - Written);
                if (N <= 0)
                {
                    OutError = "write failed: " + std::string(std::strerror(errno));
                    Platform::Close(Fd);
                    Platform::Unlink(TempPath.c_str());
                    return false;
                }
                Written += static_cast<size_t>(N);
            }
            if (!Platform::Sync(Fd, OutError))
            {
                Platform::Close(Fd);
                Platform::Unlink(TempPath.c_str());
                return false;
            }
            Platform::Close(Fd);
            // IMP2-02A (R-05): platform backend — POSIX rename+dir fsync / Windows
            // MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH). See WorldSimDedupPlatform.h.
            return Platform::ReplaceDurable(TempPath, Path, OutError);
        }

        bool ReadWholeFile(const std::string& Path, std::string& OutBytes, std::string& OutError)
        {
            const FHandle Fd = Platform::OpenRead(Path.c_str());
            if (Fd < 0)
            {
                OutError = "open failed: " + std::string(std::strerror(errno)) + " (" + Path + ")";
                return false;
            }
            uint64_t OutFileSize = 0;
            if (!Platform::FileSize(Fd, OutFileSize))
            {
                OutError = "fstat failed";
                Platform::Close(Fd);
                return false;
            }
            OutBytes.resize(static_cast<size_t>(OutFileSize));
            size_t Got = 0;
            while (Got < OutBytes.size())
            {
                const int64_t N = Platform::ReadSeq(Fd, &OutBytes[Got], OutBytes.size() - Got);
                if (N <= 0)
                {
                    OutError = "short read";
                    Platform::Close(Fd);
                    return false;
                }
                Got += static_cast<size_t>(N);
            }
            Platform::Close(Fd);
            return true;
        }

        bool PReadExact(const std::string& Path, uint64_t Offset, size_t Size, std::string& OutBytes,
            std::string& OutError)
        {
            const FHandle Fd = Platform::OpenRead(Path.c_str());
            if (Fd < 0)
            {
                OutError = "pread open failed: " + std::string(std::strerror(errno));
                return false;
            }
            OutBytes.resize(Size);
            size_t Got = 0;
            while (Got < Size)
            {
                const int64_t N = Platform::ReadAt(Fd, Offset + Got, &OutBytes[Got], Size - Got);
                if (N <= 0)
                {
                    OutError = "pread short";
                    Platform::Close(Fd);
                    return false;
                }
                Got += static_cast<size_t>(N);
            }
            Platform::Close(Fd);
            return true;
        }


        bool ParseU64Strict(const std::string& Text, uint64_t& Out)
        {
            if (Text.empty()) return false;
            const char* B = Text.data();
            const char* E = B + Text.size();
            uint64_t V = 0;
            const auto R = std::from_chars(B, E, V);
            if (R.ec != std::errc() || R.ptr != E) return false;
            Out = V;
            return true;
        }

        bool ParseHexU32Strict(const std::string& Text, uint32_t& Out)
        {
            if (Text.empty() || Text.size() > 8) return false;
            const char* B = Text.data();
            const char* E = B + Text.size();
            uint32_t V = 0;
            const auto R = std::from_chars(B, E, V, 16);
            if (R.ec != std::errc() || R.ptr != E) return false;
            Out = V;
            return true;
        }

        bool IsSegmentFileName(const std::string& Name)
        {
            const size_t N = Name.size();
            if (N < 8) return false;
            if (Name.compare(0, 4, "seg-") != 0) return false;
            return Name.compare(N - 6, 6, ".dedup") == 0;
        }

        uint64_t SegmentIdFromName(const std::string& Name)
        {
            uint64_t Id = 0;
            if (Name.size() < 8) return 0;
            if (!ParseU64Strict(Name.substr(4, Name.size() - 10), Id)) return 0;
            return Id;
        }

        // Writes the file without ever replacing an existing one: temp -> fsync -> link()
        // (link fails with EEXIST if the destination exists) -> unlink temp -> fsync dir.
        bool WriteFileDurableNoReplace(const std::string& Path, const std::string& Bytes, std::string& OutError)
        {
            if (Platform::Exists(Path))
            {
                OutError = "refusing to overwrite existing file " + Path;
                return false;
            }
            char Suffix[64];
            std::snprintf(Suffix, sizeof(Suffix), ".tmp.%ld", static_cast<long>(Platform::ProcessId()));
            const std::string TempPath = Path + Suffix;
            const FHandle Fd = Platform::OpenReadWrite(TempPath.c_str(), true);
            if (Fd < 0)
            {
                OutError = "open temp failed: " + std::string(std::strerror(errno));
                return false;
            }
            size_t Written = 0;
            while (Written < Bytes.size())
            {
                const int64_t N = Platform::WriteSeq(Fd, Bytes.data() + Written, Bytes.size() - Written);
                if (N <= 0)
                {
                    OutError = "write failed: " + std::string(std::strerror(errno));
                    Platform::Close(Fd);
                    Platform::Unlink(TempPath.c_str());
                    return false;
                }
                Written += static_cast<size_t>(N);
            }
            if (!Platform::Sync(Fd, OutError))
            {
                Platform::Close(Fd);
                Platform::Unlink(TempPath.c_str());
                return false;
            }
            Platform::Close(Fd);
            // IMP2-02A (R-05): platform backend — POSIX link(2) / Windows CreateHardLinkW.
            // Never overwrites; an existing destination is a hard failure.
            return Platform::PublishNoReplace(TempPath, Path, OutError);
        }

        bool ListSegmentFiles(const std::string& Dir, std::vector<std::string>& OutNames)
        {
            OutNames.clear();
            std::vector<std::string> All;
            if (!Platform::ListDirEntries(Dir, All)) return false;
            for (const std::string& Name : All)
            {
                if (IsSegmentFileName(Name)) OutNames.push_back(Name);
            }
            std::sort(OutNames.begin(), OutNames.end());
            return true;
        }

        std::string JoinPath(const std::string& Dir, const std::string& Name)
        {
            if (Dir.empty()) return Name;
            if (Dir.back() == '/') return Dir + Name;
            return Dir + "/" + Name;
        }

        bool MakeDirRecursive(const std::string& Dir)
        {
            if (Dir.empty()) return true;
            std::error_code Error;
#if defined(__cpp_char8_t)
            const std::filesystem::path Target(std::u8string(Dir.begin(),Dir.end()));
#else
            const auto Target=std::filesystem::u8path(Dir);
#endif
            std::filesystem::create_directories(Target,Error);
            return !Error && std::filesystem::is_directory(Target,Error);
        }

        bool DecodeRecord(const char* Base, size_t Size, uint64_t Offset, FDedupRecord& Out)
        {
            if (Offset + 4 > Size) return false;
            const char* P = Base + Offset;
            const uint32_t KeyLen = ReadU32(P); P += 4;
            if (static_cast<uint64_t>(P - Base) + KeyLen + 4 > Size) return false;
            Out.Key.assign(P, KeyLen); P += KeyLen;
            const uint32_t DigestLen = ReadU32(P); P += 4;
            if (static_cast<uint64_t>(P - Base) + DigestLen + 8 + 4 > Size) return false;
            Out.Digest.assign(P, DigestLen); P += DigestLen;
            Out.Seq = static_cast<int64_t>(ReadU64(P)); P += 8;
            const uint32_t EidLen = ReadU32(P); P += 4;
            if (static_cast<uint64_t>(P - Base) + EidLen > Size) return false;
            Out.EventId.assign(P, EidLen);
            return true;
        }
    }

    const char* DedupOutcomeName(EDedupOutcome Outcome)
    {
        switch (Outcome)
        {
        case EDedupOutcome::Accepted: return "Accepted";
        case EDedupOutcome::DuplicateSamePayload: return "DuplicateSamePayload";
        case EDedupOutcome::Conflict: return "Conflict";
        case EDedupOutcome::RefusedBadInput: return "RefusedBadInput";
        case EDedupOutcome::RefusedIO: return "RefusedIO";
        }
        return "Unknown";
    }

    FExactDedupIndex::FExactDedupIndex(std::string InDirectory, FDedupConfig InConfig)
        : DirectoryValue(std::move(InDirectory)), ConfigValue(InConfig)
    {
    }

    FExactDedupIndex::~FExactDedupIndex() = default;


namespace
{
    // ---- IMP2-01A (R-04): bounded-memory helpers --------------------------------
    inline uint32_t LoadU32(const char* P) { return ReadU32(P); }
    inline uint64_t LoadU64(const char* P) { return ReadU64(P); }
    inline void StoreU32(char* P, uint32_t V)
    {
        for (int i = 0; i < 4; ++i) P[i] = static_cast<char>((V >> (8 * i)) & 0xFFu);
    }
    inline void StoreU64(char* P, uint64_t V)
    {
        for (int i = 0; i < 8; ++i) P[i] = static_cast<char>((V >> (8 * i)) & 0xFFu);
    }
    inline uint32_t CrcTableEntry(uint32_t I)
    {
        uint32_t C = I;
        for (int k = 0; k < 8; ++k) C = (C & 1u) ? (0xEDB88320u ^ (C >> 1)) : (C >> 1);
        return C;
    }
    uint32_t Crc32Init() { return 0xFFFFFFFFu; }
    uint32_t Crc32Update(uint32_t Cap, const void* Data, size_t Size)
    {
        static uint32_t Table[256];
        static bool bInit = false;
        if (!bInit) { for (uint32_t i = 0; i < 256; ++i) Table[i] = CrcTableEntry(i); bInit = true; }
        const uint8_t* P = static_cast<const uint8_t*>(Data);
        for (size_t i = 0; i < Size; ++i) Cap = Table[(Cap ^ P[i]) & 0xFFu] ^ (Cap >> 8);
        return Cap;
    }
    uint32_t Crc32Final(uint32_t Cap) { return Cap ^ 0xFFFFFFFFu; }

    bool WriteAllFd(Platform::FHandle Fd, const void* Data, size_t Size, std::string& OutError)
    {
        const char* P = static_cast<const char*>(Data);
        size_t Done = 0;
        while (Done < Size)
        {
            const int64_t N = Platform::WriteSeq(Fd, P + Done, Size - Done);
            if (N <= 0)
            {
                OutError = "write failed: " + std::string(std::strerror(errno));
                return false;
            }
            Done += static_cast<size_t>(N);
        }
        return true;
    }

    // Bounded buffered sequential reader (fixed 64 KiB window).
    class FSegmentStreamReader
    {
    public:
        static const size_t GBufBytes = 65536;
        FSegmentStreamReader() = default;
        ~FSegmentStreamReader() { Close(); }
        FSegmentStreamReader(const FSegmentStreamReader&) = delete;
        FSegmentStreamReader& operator=(const FSegmentStreamReader&) = delete;

        int64_t Order = 0;
        FDedupRecord Current;

        bool Open(const std::string& InPath, int64_t InOrder, std::string& OutError)
        {
            Path = InPath;
            Order = InOrder;
            Fd = Platform::OpenRead(Path);
            if (Fd < 0)
            {
                OutError = "run open failed: " + std::string(std::strerror(errno)) + " (" + Path + ")";
                return false;
            }
            char Hdr[16];
            if (!ReadExact(Hdr, 16, OutError)) { OutError = "run header short: " + OutError; return false; }
            if (std::memcmp(Hdr, GSegmentMagic, 8) != 0) { OutError = "run magic mismatch"; return false; }
            const uint32_t Version = LoadU32(Hdr + 8);
            if (Version != GSegmentVersion) { OutError = "segment version unsupported: " + std::to_string(Version); return false; }
            Count = LoadU32(Hdr + 12);
            if (!Platform::FileSize(Fd, FileSize)) { OutError = "run fstat failed"; return false; }
            if (FileSize < 16 + GTrailer) { OutError = "segment too small"; return false; }
            char Tr[28];
            if (Platform::ReadAt(Fd, FileSize - 28, Tr, 28) != 28) { OutError = "run trailer short"; return false; }
            OffsetsBegin = LoadU64(Tr);
            DataEnd = LoadU64(Tr + 8);
            if (std::memcmp(Tr + 20, GSegmentMagicEnd, 8) != 0) { OutError = "segment end magic mismatch"; return false; }
            if (DataEnd != OffsetsBegin || OffsetsBegin < 16 || OffsetsBegin > FileSize) { OutError = "segment layout invalid"; return false; }
            if (Count > (FileSize - GTrailer - OffsetsBegin) / 8) { OutError = "segment layout overflow"; return false; }
            if (FileSize != OffsetsBegin + 8ull * Count + GTrailer) { OutError = "segment size mismatch"; return false; }
            DataPos = 16;
            Index = 0;
            return true;
        }

        void Close() { if (Fd >= 0) { Platform::Close(Fd); Fd = -1; } }

        // Reads the next record into Current; bHave=false at end of run.
        bool Next(bool& bHave, std::string& OutError)
        {
            bHave = false;
            if (Index >= Count) return true;
            constexpr uint64_t PerBlock=sizeof(OffsetBlock)/8;
            if(Index%PerBlock==0)
            {
                const auto Want=8*std::min<uint64_t>(PerBlock,Count-Index);
                if(Platform::ReadAt(Fd,OffsetsBegin+8*Index,OffsetBlock,Want)!=static_cast<int64_t>(Want))
                {
                    OutError="offset table short";
                    return false;
                }
            }
            const uint64_t Off = LoadU64(OffsetBlock+8*(Index%PerBlock));
            if (Off != DataPos) { OutError = "segment offset table mismatch at record " + std::to_string(Index); return false; }
            if (DataPos + 4 > DataEnd) { OutError = "segment record overrun"; return false; }
            uint32_t KeyLen = 0, DigLen = 0, EidLen = 0;
            uint64_t Seq = 0;
            if (!GetU32(KeyLen, OutError)) return false;
            if (KeyLen > 4096 || DataPos + 4 + KeyLen > DataEnd) { OutError = "segment key overrun"; return false; }
            Current.Key.resize(KeyLen);
            if (KeyLen && !ReadExact(&Current.Key[0], KeyLen, OutError)) return false;
            DataPos += 4 + KeyLen;
            if (!GetU32(DigLen, OutError)) return false;
            if (DigLen > 4096 || DataPos + 4 + DigLen > DataEnd) { OutError = "segment digest overrun"; return false; }
            Current.Digest.resize(DigLen);
            if (DigLen && !ReadExact(&Current.Digest[0], DigLen, OutError)) return false;
            DataPos += 4 + DigLen;
            if (!GetU64(Seq, OutError)) return false;
            Current.Seq = static_cast<int64_t>(Seq);
            DataPos += 8;
            if (!GetU32(EidLen, OutError)) return false;
            if (EidLen > 4096 || DataPos + 4 + EidLen > DataEnd) { OutError = "segment event id overrun"; return false; }
            Current.EventId.resize(EidLen);
            if (EidLen && !ReadExact(&Current.EventId[0], EidLen, OutError)) return false;
            DataPos += 4 + EidLen;
            ++Index;
            bHave = true;
            return true;
        }

    private:
        bool ReadExact(void* Dst, size_t Size, std::string& OutError)
        {
            char* P = static_cast<char*>(Dst);
            size_t Got = 0;
            while (Got < Size)
            {
                if (Pos == Len)
                {
                    const int64_t N = Platform::ReadAt(Fd, BufferOffset, Buf, sizeof(Buf));
                    if (N > 0) BufferOffset+=static_cast<uint64_t>(N);
                    if (N <= 0) { OutError = "short read"; return false; }
                    Pos = 0;
                    Len = static_cast<size_t>(N);
                }
                const size_t Take = std::min(Size - Got, Len - Pos);
                std::memcpy(P + Got, Buf + Pos, Take);
                Got += Take;
                Pos += Take;
            }
            return true;
        }
        bool GetU32(uint32_t& V, std::string& E) { char B[4]; if (!ReadExact(B, 4, E)) return false; V = LoadU32(B); return true; }
        bool GetU64(uint64_t& V, std::string& E) { char B[8]; if (!ReadExact(B, 8, E)) return false; V = LoadU64(B); return true; }

        std::string Path;
        Platform::FHandle Fd = -1;
        uint64_t BufferOffset = 0;
        char OffsetBlock[8192];
        uint32_t Count = 0;
        uint64_t FileSize = 0, OffsetsBegin = 0, DataEnd = 0, DataPos = 16, Index = 0;
        char Buf[GBufBytes];
        size_t Pos = 0, Len = 0;
    };

    // Streaming segment writer: temp data file + temp offsets file, fixed buffers.
    // Publishes with link() (never overwrites). Memory is O(buffer), independent of record count.
    class FSegmentStreamWriter
    {
    public:
        ~FSegmentStreamWriter() { Abort(); }
        uint64_t RecordsWritten() const { return Count; }
        uint64_t TempPeakBytes() const { return PeakBytes; }

        bool Begin(const std::string& InDir, const std::string& InFinalName, std::string& OutError)
        {
            Dir = InDir;
            FinalName = InFinalName;
            char Suffix[64];
            std::snprintf(Suffix, sizeof(Suffix), ".tmp.%ld", static_cast<long>(Platform::ProcessId()));
            TmpPath = Dir + "/tmp-" + FinalName + Suffix;
            OffPath = TmpPath + ".off";
            DataFd = Platform::OpenReadWrite(TmpPath, true);
            if (DataFd < 0) { OutError = "compaction temp open failed: " + std::string(std::strerror(errno)); return false; }
            OffFd = Platform::OpenReadWrite(OffPath, true);
            if (OffFd < 0)
            {
                OutError = "compaction offsets temp open failed: " + std::string(std::strerror(errno));
                Abort();
                return false;
            }
            char Hdr[16];
            std::memcpy(Hdr, GSegmentMagic, 8);
            StoreU32(Hdr + 8, GSegmentVersion);
            StoreU32(Hdr + 12, 0);
            if (!WriteAllFd(DataFd, Hdr, 16, OutError)) { Abort(); return false; }
            Pos = 16;
            DataLen = 0;
            OffLen = 0;
            Count = 0;
            PeakBytes = 0;
            bPublished = false;
            return true;
        }

        bool Append(const FDedupRecord& R, std::string& OutError)
        {
            char Ob[8];
            StoreU64(Ob, Pos + DataLen);
            if (!PutOff(Ob, 8, OutError)) return false;
            char H[4];
            StoreU32(H, static_cast<uint32_t>(R.Key.size()));
            if (!PutData(H, 4, OutError)) return false;
            if (!PutData(R.Key.data(), R.Key.size(), OutError)) return false;
            StoreU32(H, static_cast<uint32_t>(R.Digest.size()));
            if (!PutData(H, 4, OutError)) return false;
            if (!PutData(R.Digest.data(), R.Digest.size(), OutError)) return false;
            StoreU64(Ob, static_cast<uint64_t>(R.Seq));
            if (!PutData(Ob, 8, OutError)) return false;
            StoreU32(H, static_cast<uint32_t>(R.EventId.size()));
            if (!PutData(H, 4, OutError)) return false;
            if (!PutData(R.EventId.data(), R.EventId.size(), OutError)) return false;
            ++Count;
            return true;
        }

        bool Finish(std::string& OutError)
        {
            if (!FlushData(OutError) || !FlushOff(OutError)) return false;
            // 1) patch record count in header
            char Cb[4];
            StoreU32(Cb, static_cast<uint32_t>(Count));
            if (Platform::WriteAt(DataFd, 12, Cb, 4) != 4) { OutError = "count patch failed"; return false; }
            const uint64_t DataEnd = Pos;
            const uint64_t OffsetsBegin = DataEnd;
            // Win32 synchronous WriteFile with an offset updates the shared file pointer.
            if (!Platform::SeekTo(DataFd, DataEnd)) { OutError = "data end seek failed"; return false; }
            // 2) append the offsets table (streamed from the temp offsets file)
            if (!Platform::SeekStart(OffFd)) { OutError = "offsets seek failed"; return false; }
            char CopyBuf[65536];
            for (;;)
            {
                const int64_t N = Platform::ReadSeq(OffFd, CopyBuf, sizeof(CopyBuf));
                if (N < 0) { OutError = "offsets read failed"; return false; }
                if (N == 0) break;
                if (!WriteAllFd(DataFd, CopyBuf, static_cast<size_t>(N), OutError)) return false;
            }
            const uint64_t CrcEnd = OffsetsBegin + 8ull * Count;
            // 3) stream the CRC over [0, CrcEnd)
            if (!Platform::SeekStart(DataFd)) { OutError = "crc seek failed"; return false; }
            uint32_t CrcState = Crc32Init();
            uint64_t Left = CrcEnd;
            while (Left > 0)
            {
                const size_t Want = static_cast<size_t>(std::min<uint64_t>(Left, sizeof(CopyBuf)));
                const int64_t N = Platform::ReadSeq(DataFd, CopyBuf, Want);
                if (N <= 0) { OutError = "crc read failed"; return false; }
                CrcState = Crc32Update(CrcState, CopyBuf, static_cast<size_t>(N));
                Left -= static_cast<uint64_t>(N);
            }
            const uint32_t Crc = Crc32Final(CrcState);
            // 4) trailer
            char Tr[28];
            StoreU64(Tr, OffsetsBegin);
            StoreU64(Tr + 8, DataEnd);
            StoreU32(Tr + 16, Crc);
            std::memcpy(Tr + 20, GSegmentMagicEnd, 8);
            if (!Platform::SeekTo(DataFd, CrcEnd)) { OutError = "trailer seek failed"; return false; }
            if (!WriteAllFd(DataFd, Tr, 28, OutError)) return false;
            if (!Platform::Sync(DataFd, OutError)) return false;
            Platform::Close(DataFd);
            DataFd = -1;
            Platform::Close(OffFd);
            OffFd = -1;
            Platform::Unlink(OffPath.c_str());
            // 5) publish without overwrite
            const std::string FinalPath = Dir + "/" + FinalName;
            if (Platform::Exists(FinalPath))
            {
                OutError = "refusing to overwrite existing file " + FinalPath;
                Abort();
                return false;
            }
            // IMP2-02A (R-05): publish through the platform backend (no overwrite).
            if (!Platform::PublishNoReplace(TmpPath, FinalPath, OutError))
            {
                Abort();
                return false;
            }
            bPublished = true;
            return true;
        }

        void Abort()
        {
            if (DataFd >= 0) { Platform::Close(DataFd); DataFd = -1; }
            if (OffFd >= 0) { Platform::Close(OffFd); OffFd = -1; }
            if (!bPublished)
            {
                if (!TmpPath.empty()) { Platform::Unlink(TmpPath.c_str()); Platform::Unlink(OffPath.c_str()); }
            }
        }

        void DisableTempCleanup() { TmpPath.clear(); OffPath.clear(); }

    private:
        bool FlushData(std::string& OutError)
        {
            if (DataLen == 0) return true;
            if (!WriteAllFd(DataFd, DataBuf, DataLen, OutError)) return false;
            Pos += DataLen;
            DataLen = 0;
            return true;
        }
        bool FlushOff(std::string& OutError)
        {
            if (OffLen == 0) return true;
            if (!WriteAllFd(OffFd, OffBuf, OffLen, OutError)) return false;
            OffLen = 0;
            return true;
        }
        bool PutData(const void* Data, size_t Size, std::string& OutError)
        {
            const char* P = static_cast<const char*>(Data);
            while (Size > 0)
            {
                if (DataLen == sizeof(DataBuf) && !FlushData(OutError)) return false;
                const size_t Take = std::min(Size, sizeof(DataBuf) - DataLen);
                std::memcpy(DataBuf + DataLen, P, Take);
                DataLen += Take;
                P += Take;
                Size -= Take;
                if (DataLen + DataLen > PeakBytes) PeakBytes = 2ull * DataLen;
            }
            return true;
        }
        bool PutOff(const void* Data, size_t Size, std::string& OutError)
        {
            const char* P = static_cast<const char*>(Data);
            while (Size > 0)
            {
                if (OffLen == sizeof(OffBuf) && !FlushOff(OutError)) return false;
                const size_t Take = std::min(Size, sizeof(OffBuf) - OffLen);
                std::memcpy(OffBuf + OffLen, P, Take);
                OffLen += Take;
                P += Take;
                Size -= Take;
            }
            return true;
        }

        std::string Dir, FinalName, TmpPath, OffPath;
        Platform::FHandle DataFd = -1, OffFd = -1;
        uint64_t Pos = 0, Count = 0, PeakBytes = 0;
        bool bPublished = false;
        char DataBuf[65536];
        size_t DataLen = 0;
        char OffBuf[65536];
        size_t OffLen = 0;
    };
}

    bool FExactDedupIndex::Open(std::string& OutError)
    {
        Segments.clear();
        Pending.clear();
        CacheList.clear();
        CacheMap.clear();
        StatsValue = FDedupStats();
        if (DirectoryValue.empty())
        {
            OutError = "empty directory";
            return false;
        }
        if (!MakeDirRecursive(DirectoryValue))
        {
            OutError = "cannot create directory " + DirectoryValue;
            return false;
        }
        const std::string ManifestPath = JoinPath(DirectoryValue, GManifestName);
        std::vector<std::string> OnDiskSegments;
        if (!ListSegmentFiles(DirectoryValue, OnDiskSegments))
        {
            OutError = "cannot enumerate directory " + DirectoryValue;
            return false;
        }
        uint64_t MaxSegmentIdOnDisk = 0;
        for (const std::string& Name : OnDiskSegments)
        {
            const uint64_t Id = SegmentIdFromName(Name);
            if (Id > MaxSegmentIdOnDisk) MaxSegmentIdOnDisk = Id;
        }
        if (!Platform::Exists(ManifestPath))
        {
            if (!OnDiskSegments.empty())
            {
                // IMP-04A (R-01): an orphan segment without a manifest is an UNDETERMINED
                // origin. It is NOT adopted and NOT a durable receipt. Fail closed; the
                // caller must run RebuildFromRecords(journal) or discard the index.
                OutError = "orphan segments without manifest: recovery required (RebuildFromRecords or discard); refusing to treat unconfirmed events as durable";
                return false;
            }
            NextSegmentId = 1;
            bOpen = true;
            StatsValue.SegmentCount = 0;
            return true;
        }
        if (!LoadManifest(OutError)) return false;
        // IMP-04A (R-01b): a segment present on disk but absent from the manifest means the
        // manifest is stale (crash between segment publish and manifest publish). Fail closed.
        // IMP2-01A (R-04): a segment listed as "superseded" is a previous generation kept until
        // the new manifest is acknowledged; it is deleted only after this Open() validates the
        // current generation, and is never treated as live data.
        {
            std::vector<std::string> Listed;
            for (const FSegmentInfo& Info : Segments) Listed.push_back(Info.FileName);
            std::sort(Listed.begin(), Listed.end());
            std::vector<std::string> SupersededSorted = SupersededFromManifest;
            std::sort(SupersededSorted.begin(), SupersededSorted.end());
            for (const std::string& Name : OnDiskSegments)
            {
                if (std::binary_search(Listed.begin(), Listed.end(), Name)) continue;
                if (std::binary_search(SupersededSorted.begin(), SupersededSorted.end(), Name)) continue;
                OutError = "manifest is stale: segment " + Name + " is not referenced by the manifest (recovery required)";
                return false;
            }
        }
        // Never reuse an id that already exists on disk.
        if (NextSegmentId <= MaxSegmentIdOnDisk)
        {
            OutError = "manifest next_segment_id " + std::to_string(NextSegmentId) +
                " would reuse an existing segment id (max on disk " + std::to_string(MaxSegmentIdOnDisk) + ")";
            return false;
        }
        for (FSegmentInfo& Info : Segments)
        {
            std::string SegError;
            if (!ReadSegmentInfo(Info.FileName, Info, SegError))
            {
                OutError = "segment " + Info.FileName + ": " + SegError;
                return false;
            }
            StatsValue.DiskRecords += Info.RecordCount;
        }
        StatsValue.SegmentCount = Segments.size();
        // IMP2-01A (R-04): acknowledgement — the current generation verified, so previous
        // generations listed as superseded can now be removed.
        for (const std::string& Name : SupersededFromManifest)
        {
            bool bLive = false;
            for (const FSegmentInfo& Info : Segments) if (Info.FileName == Name) bLive = true;
            if (!bLive) Platform::Unlink(JoinPath(DirectoryValue, Name).c_str());
        }
        bOpen = true;
        return true;
    }

    bool FExactDedupIndex::LoadManifest(std::string& OutError)
    {
        std::string Bytes;
        if (!ReadWholeFile(JoinPath(DirectoryValue, GManifestName), Bytes, OutError)) return false;
        std::vector<std::string> Lines;
        size_t Pos = 0;
        while (Pos <= Bytes.size())
        {
            const size_t Next = Bytes.find('\n', Pos);
            if (Next == std::string::npos)
            {
                if (Pos < Bytes.size()) Lines.push_back(Bytes.substr(Pos));
                break;
            }
            Lines.push_back(Bytes.substr(Pos, Next - Pos));
            Pos = Next + 1;
        }
        if (Lines.empty() || Lines[0] != GManifestHeader)
        {
            OutError = "manifest version unsupported or header corrupt";
            return false;
        }
        Segments.clear();
        SupersededFromManifest.clear();
        auto ValidName=[](const std::string& N)
        {
            return N.size()>=18 && N.size()<=30 && N.compare(0,4,"seg-")==0 &&
                N.compare(N.size()-6,6,".dedup")==0 && N.find_first_not_of("0123456789",4)==N.size()-6;
        };
        bool bSawCrc = false;
        uint32_t ExpectedCrc = 0;
        std::string Body;
        Body += Lines[0];
        Body += '\n';
        for (size_t i = 1; i < Lines.size(); ++i)
        {
            const std::string& Line = Lines[i];
            if (Line.rfind("crc ", 0) == 0)
            {
                if (!ParseHexU32Strict(Line.substr(4), ExpectedCrc))
                {
                    OutError = "manifest crc malformed";
                    return false;
                }
                bSawCrc = true;
                break;
            }
            Body += Line;
            Body += '\n';
            if (Line.rfind("next_segment_id ", 0) == 0)
            {
                if (!ParseU64Strict(Line.substr(16), NextSegmentId))
                {
                    OutError = "manifest next_segment_id malformed";
                    return false;
                }
                if (NextSegmentId == 0)
                {
                    OutError = "manifest next_segment_id must be >= 1";
                    return false;
                }
            }
            else if (Line.rfind("superseded ", 0) == 0)
            {
                const std::string Name = Line.substr(11);
                if (!ValidName(Name))
                {
                    OutError = "manifest superseded line malformed";
                    return false;
                }
                SupersededFromManifest.push_back(Name);
            }
            else if (Line.rfind("segment ", 0) == 0)
            {
                FSegmentInfo Info;
                std::istringstream Iss(Line.substr(8));
                Iss >> Info.FileName >> Info.RecordCount >> Info.DataEnd >> Info.OffsetsBegin;
                if (!Iss || !ValidName(Info.FileName))
                {
                    OutError = "manifest segment line malformed";
                    return false;
                }
                Segments.push_back(Info);
            }
            else
            {
                OutError = "manifest unknown line";
                return false;
            }
        }
        if (!bSawCrc)
        {
            OutError = "manifest has no crc";
            return false;
        }
        if (Crc32(Body.data(), Body.size()) != ExpectedCrc)
        {
            OutError = "manifest crc mismatch";
            return false;
        }
        return true;
    }

    bool FExactDedupIndex::SaveManifestFor(const std::vector<FSegmentInfo>& NewSegments, uint64_t NewNextSegmentId,
        const std::vector<std::string>& SupersededNames, std::string& OutError)
    {
        std::string Body;
        Body += GManifestHeader;
        Body += "\n";
        Body += "next_segment_id " + std::to_string(NewNextSegmentId) + "\n";
        for (const FSegmentInfo& Info : NewSegments)
        {
            Body += "segment " + Info.FileName + " " + std::to_string(Info.RecordCount) + " " +
                std::to_string(Info.DataEnd) + " " + std::to_string(Info.OffsetsBegin) + "\n";
        }
        // IMP2-01A (R-04): a superseded segment stays on disk until the next Open() acknowledges
        // that it is no longer referenced. The manifest records it so the old generation can be
        // verified/recovered instead of being silently lost on a crash between publish and unlink.
        for (const std::string& Name : SupersededNames)
        {
            Body += "superseded " + Name + "\n";
        }
        const uint32_t Crc = Crc32(Body.data(), Body.size());
        char CrcText[32];
        std::snprintf(CrcText, sizeof(CrcText), "crc %08x\n", Crc);
        std::string All = Body + CrcText;
        return WriteFileDurable(JoinPath(DirectoryValue, GManifestName), All, OutError);
    }

    bool FExactDedupIndex::SaveManifest(std::string& OutError)
    {
        return SaveManifestFor(Segments, NextSegmentId, SupersededFromManifest, OutError);
    }

    bool FExactDedupIndex::WriteSegment(const std::string& FileName, const std::vector<FDedupRecord>& Sorted,
        std::string& OutError)
    {
        // IMP2-01A (R-04): streamed writer, bounded buffers, no whole-file byte vector.
        // Never overwrites an existing file (temp -> fsync -> link -> fsync dir).
        FSegmentStreamWriter Writer;
        if (!Writer.Begin(DirectoryValue, FileName, OutError)) return false;
        for (const FDedupRecord& R : Sorted)
        {
            if (!Writer.Append(R, OutError))
            {
                Writer.Abort();
                return false;
            }
        }
        if (!Writer.Finish(OutError))
        {
            Writer.Abort();
            return false;
        }
        return true;
    }

    // Verifies the whole segment (magic/version/CRC/layout) and builds a sparse key index in RAM
    // (one entry per GSparseStride records) so lookups need a single pread of at most one block.
    bool FExactDedupIndex::ReadSegmentInfo(const std::string& FileName, FSegmentInfo& OutInfo, std::string& OutError)
    {
        // IMP2-01A (R-04): streamed verification. The segment is never loaded as a whole file.
        // Memory here is O(CompactBufferBytes) for the CRC window + O(RecordCount/stride) sparse keys.
        const std::string Path = JoinPath(DirectoryValue, FileName);
        const FHandle Fd = Platform::OpenRead(Path.c_str());
        if (Fd < 0)
        {
            OutError = "open failed: " + std::string(std::strerror(errno)) + " (" + Path + ")";
            return false;
        }
        uint64_t FileSize = 0;
        if (!Platform::FileSize(Fd, FileSize))
        {
            OutError = "fstat failed";
            Platform::Close(Fd);
            return false;
        }
        if (FileSize < 16 + GTrailer)
        {
            OutError = "segment too small";
            Platform::Close(Fd);
            return false;
        }
        char Hdr[16];
        if (Platform::ReadAt(Fd, 0, Hdr, 16) != 16)
        {
            OutError = "segment header short";
            Platform::Close(Fd);
            return false;
        }
        if (std::memcmp(Hdr, GSegmentMagic, 8) != 0)
        {
            OutError = "segment magic mismatch";
            Platform::Close(Fd);
            return false;
        }
        const uint32_t Version = LoadU32(Hdr + 8);
        if (Version != GSegmentVersion)
        {
            OutError = "segment version unsupported: " + std::to_string(Version);
            Platform::Close(Fd);
            return false;
        }
        const uint32_t Count = LoadU32(Hdr + 12);
        char Tr[28];
        if (Platform::ReadAt(Fd, FileSize - 28, Tr, 28) != 28)
        {
            OutError = "segment trailer short";
            Platform::Close(Fd);
            return false;
        }
        if (std::memcmp(Tr + 20, GSegmentMagicEnd, 8) != 0)
        {
            OutError = "segment end magic mismatch";
            Platform::Close(Fd);
            return false;
        }
        const uint64_t OffsetsBegin = LoadU64(Tr);
        const uint64_t DataEnd = LoadU64(Tr + 8);
        const uint32_t Crc = LoadU32(Tr + 16);
        if (DataEnd != OffsetsBegin || OffsetsBegin < 16 || OffsetsBegin > FileSize)
        {
            OutError = "segment layout invalid";
            Platform::Close(Fd);
            return false;
        }
        if (Count > (FileSize - 16) / 8) { OutError = "segment count overflow"; Platform::Close(Fd); return false; }
        const uint64_t CrcEnd = OffsetsBegin + 8ull * Count;
        if (CrcEnd > FileSize - GTrailer)
        {
            OutError = "segment layout invalid";
            Platform::Close(Fd);
            return false;
        }
        if (FileSize != CrcEnd + GTrailer)
        {
            OutError = "segment size mismatch";
            Platform::Close(Fd);
            return false;
        }
        // streaming CRC over [0, CrcEnd)
        {
            char Buf[65536];
            uint32_t State = Crc32Init();
            uint64_t Pos = 0;
            while (Pos < CrcEnd)
            {
                const size_t Want = static_cast<size_t>(std::min<uint64_t>(CrcEnd - Pos, sizeof(Buf)));
                const int64_t N = Platform::ReadAt(Fd, Pos, Buf, Want);
                if (N <= 0)
                {
                    OutError = "segment crc read failed";
                    Platform::Close(Fd);
                    return false;
                }
                State = Crc32Update(State, Buf, static_cast<size_t>(N));
                Pos += static_cast<uint64_t>(N);
            }
            if (Crc32Final(State) != Crc)
            {
                OutError = "segment crc mismatch";
                Platform::Close(Fd);
                return false;
            }
        }
        // Sequential decode of the data region, checking the offset table and building the
        // sparse key index (one exact key per GSparseStride records).
        OutInfo.FileName = FileName;
        OutInfo.RecordCount = Count;
        OutInfo.DataEnd = DataEnd;
        OutInfo.OffsetsBegin = OffsetsBegin;
        OutInfo.SparseKeys.clear();
        OutInfo.SparseOffsets.clear();
        OutInfo.SparseKeys.reserve(static_cast<size_t>(Count / GSparseStride) + 2);
        OutInfo.SparseOffsets.reserve(static_cast<size_t>(Count / GSparseStride) + 2);
        {
            char Buf[65536];
            uint64_t Pos = 16;            // next file offset to read
            uint64_t BufBase = 16;        // file offset of Buf[0]
            size_t BufLen = 0;
            size_t BufPos = 0;
            bool bOk = true;
            auto Refill = [&](size_t Need) -> bool
            {
                while (BufLen - BufPos < Need)
                {
                    if (BufPos > 0)
                    {
                        const size_t Remaining = BufLen - BufPos;
                        if (Remaining) std::memmove(Buf, Buf + BufPos, Remaining);
                        BufBase += BufPos;
                        BufLen = Remaining;
                        BufPos = 0;
                    }
                    if (Pos >= DataEnd) return false;
                    const size_t Want = static_cast<size_t>(std::min<uint64_t>(sizeof(Buf) - BufLen, DataEnd - Pos));
                    const int64_t N = Platform::ReadAt(Fd, Pos, Buf + BufLen, Want);
                    if (N <= 0) return false;
                    BufLen += static_cast<size_t>(N);
                    Pos += static_cast<uint64_t>(N);
                }
                return true;
            };
            for (uint64_t i = 0; i < Count && bOk; ++i)
            {
                char Ob[8];
                if (Platform::ReadAt(Fd, OffsetsBegin + 8 * i, Ob, 8) != 8)
                {
                    OutError = "segment offset table short";
                    bOk = false;
                    break;
                }
                const uint64_t Off = LoadU64(Ob);
                if (Off != BufBase + BufPos)
                {
                    OutError = "segment offset table mismatch";
                    bOk = false;
                    break;
                }
                if (!Refill(4)) { OutError = "segment record truncated"; bOk = false; break; }
                const uint32_t KeyLen = LoadU32(Buf + BufPos);
                if (KeyLen > 4096) { OutError = "segment key length invalid"; bOk = false; break; }
                if (!Refill(4 + KeyLen)) { OutError = "segment record truncated"; bOk = false; break; }
                // Refill may relocate the buffer before we reach the event id.
                const std::string ValidatedKey(Buf + BufPos + 4, KeyLen);
                if (i && ValidatedKey <= OutInfo.LastVerifiedKey)
                {
                    OutError = "non-monotone segment key";
                    bOk = false;
                    break;
                }
                OutInfo.LastVerifiedKey = ValidatedKey;
                BufPos += 4 + KeyLen;
                if (!Refill(4)) { OutError = "segment record truncated"; bOk = false; break; }
                const uint32_t DigLen = LoadU32(Buf + BufPos);
                if (DigLen > 4096) { OutError = "segment digest length invalid"; bOk = false; break; }
                if (!Refill(4 + DigLen)) { OutError = "segment record truncated"; bOk = false; break; }
                BufPos += 4 + DigLen;
                if (!Refill(8)) { OutError = "segment record truncated"; bOk = false; break; }
                BufPos += 8;
                if (!Refill(4)) { OutError = "segment record truncated"; bOk = false; break; }
                const uint32_t EidLen = LoadU32(Buf + BufPos);
                if (EidLen > 4096) { OutError = "segment event id length invalid"; bOk = false; break; }
                if (!Refill(4 + EidLen)) { OutError = "segment record truncated"; bOk = false; break; }
                BufPos += 4 + EidLen;
                if (i % GSparseStride == 0)
                {
                    OutInfo.SparseKeys.push_back(ValidatedKey);
                    OutInfo.SparseOffsets.push_back(Off);
                }
            }
            if (bOk && (BufBase + BufPos) != DataEnd)
            {
                OutError = "segment data end mismatch";
                bOk = false;
            }
            if (!bOk)
            {
                Platform::Close(Fd);
                return false;
            }
        }
        // End sentinel: search bound and block end.
        OutInfo.SparseOffsets.push_back(DataEnd);
        OutInfo.SparseKeys.push_back(std::string(1, '\xFF'));
        Platform::Close(Fd);
        return true;
    }

    bool FExactDedupIndex::BinarySearchSegment(const FSegmentInfo& Info, const std::string& Key, bool& bFound,
        FDedupRecord& OutRecord, std::string& OutError) const
    {
        bFound = false;
        if (Info.RecordCount == 0) return true;
        if (Key < Info.SparseKeys.front() || Key > Info.LastVerifiedKey) return true;
        // Find the last sparse entry with SparseKeys[i] <= Key.
        size_t Lo = 0;
        size_t Hi = Info.SparseKeys.size() - 1; // sentinel
        while (Lo + 1 < Hi)
        {
            const size_t Mid = Lo + (Hi - Lo) / 2;
            if (Info.SparseKeys[Mid] <= Key) Lo = Mid;
            else Hi = Mid;
        }
        const uint64_t BlockBegin = Info.SparseOffsets[Lo];
        const uint64_t BlockEnd = Info.SparseOffsets[Lo + 1];
        if (BlockEnd <= BlockBegin) return true;
        std::string Block;
        if (!PReadExact(JoinPath(DirectoryValue, Info.FileName), BlockBegin,
            static_cast<size_t>(BlockEnd - BlockBegin), Block, OutError)) return false;
        // Linear scan inside the block (<= GSparseStride records), exact byte comparison.
        uint64_t Offset = 0;
        while (Offset < Block.size())
        {
            FDedupRecord Rec;
            if (!DecodeRecord(Block.data(), Block.size(), Offset, Rec))
            {
                OutError = "block record decode failed";
                return false;
            }
            if (Rec.Key == Key)
            {
                OutRecord = Rec;
                bFound = true;
                return true;
            }
            if (Rec.Key > Key) return true; // sorted: not present
            // advance past this record
            Offset += 4 + Rec.Key.size() + 4 + Rec.Digest.size() + 8 + 4 + Rec.EventId.size();
        }
        return true;
    }

    void FExactDedupIndex::CacheInsert(const std::string& Key, const FCacheEntry& Entry)
    {
        auto It = CacheMap.find(Key);
        if (It != CacheMap.end())
        {
            It->second->second = Entry;
            CacheList.splice(CacheList.begin(), CacheList, It->second);
            return;
        }
        if (ConfigValue.CacheCapacity == 0) return;
        CacheList.emplace_front(Key, Entry);
        CacheMap[Key] = CacheList.begin();
        while (CacheList.size() > ConfigValue.CacheCapacity)
        {
            const auto& Back = CacheList.back();
            CacheMap.erase(Back.first);
            CacheList.pop_back();
            ++StatsValue.CacheEvictions;
        }
    }

    bool FExactDedupIndex::CacheFind(const std::string& Key, FCacheEntry& OutEntry)
    {
        auto It = CacheMap.find(Key);
        if (It == CacheMap.end()) return false;
        OutEntry = It->second->second;
        CacheList.splice(CacheList.begin(), CacheList, It->second);
        return true;
    }

    bool FExactDedupIndex::FindDurable(const std::string& Key, bool& bFound, FDedupRecord& OutRecord,
        std::string& OutError)
    {
        bFound = false;
        for (const FSegmentInfo& Info : Segments)
        {
            bool bLocal = false;
            if (!BinarySearchSegment(Info, Key, bLocal, OutRecord, OutError)) return false;
            ++StatsValue.DiskLookups;
            if (bLocal)
            {
                bFound = true;
                return true;
            }
        }
        return true;
    }

    FDedupLookup FExactDedupIndex::CheckAndRecord(const std::string& Key, const std::string& Digest, int64_t Seq,
        const std::string& EventId)
    {
        FDedupLookup Out;
        if (!bOpen)
        {
            Out.Outcome = EDedupOutcome::RefusedIO;
            Out.Message = "index not open";
            ++StatsValue.RefusedIO;
            return Out;
        }
        if (Key.empty() || Digest.empty() || Key.size() > ConfigValue.MaxKeyBytes ||
            Digest.size() > ConfigValue.MaxDigestBytes || EventId.size() > ConfigValue.MaxEventIdBytes)
        {
            Out.Outcome = EDedupOutcome::RefusedBadInput;
            Out.Message = "empty or oversized key/digest/event id";
            ++StatsValue.RefusedBadInput;
            return Out;
        }

        FCacheEntry Cached;
        if (CacheFind(Key, Cached))
        {
            ++StatsValue.CacheHits;
            if (Cached.Digest == Digest)
            {
                Out.Outcome = EDedupOutcome::DuplicateSamePayload;
                Out.Seq = Cached.Seq;
                Out.EventId = Cached.EventId;
                ++StatsValue.Duplicates;
                return Out;
            }
            Out.Outcome = EDedupOutcome::Conflict;
            Out.Seq = Cached.Seq;
            Out.EventId = Cached.EventId;
            Out.Message = "same key reused with different digest";
            ++StatsValue.Conflicts;
            return Out;
        }
        ++StatsValue.CacheMisses;

        bool bFound = false;
        FDedupRecord Durable;
        std::string Error;
        if (!FindDurable(Key, bFound, Durable, Error))
        {
            Out.Outcome = EDedupOutcome::RefusedIO;
            Out.Message = Error;
            ++StatsValue.RefusedIO;
            return Out;
        }
        if (bFound)
        {
            CacheInsert(Key, FCacheEntry{ Durable.Digest, Durable.EventId, Durable.Seq });
            StatsValue.CacheCount = CacheList.size();
            if (Durable.Digest == Digest)
            {
                Out.Outcome = EDedupOutcome::DuplicateSamePayload;
                Out.Seq = Durable.Seq;
                Out.EventId = Durable.EventId;
                ++StatsValue.Duplicates;
                return Out;
            }
            Out.Outcome = EDedupOutcome::Conflict;
            Out.Seq = Durable.Seq;
            Out.EventId = Durable.EventId;
            Out.Message = "same key reused with different digest (durable index)";
            ++StatsValue.Conflicts;
            return Out;
        }

        const auto PendingIt = Pending.find(Key);
        if (PendingIt != Pending.end())
        {
            if (PendingIt->second.Digest == Digest)
            {
                Out.Outcome = EDedupOutcome::DuplicateSamePayload;
                Out.Seq = PendingIt->second.Seq;
                Out.EventId = PendingIt->second.EventId;
                ++StatsValue.Duplicates;
                return Out;
            }
            Out.Outcome = EDedupOutcome::Conflict;
            Out.Seq = PendingIt->second.Seq;
            Out.EventId = PendingIt->second.EventId;
            Out.Message = "same key reused with different digest (pending)";
            ++StatsValue.Conflicts;
            return Out;
        }

        if (Pending.size() >= ConfigValue.PendingCapacity)
        {
            Out.Outcome = EDedupOutcome::RefusedIO;
            Out.Message = "pending buffer full: caller must Flush before recording more keys";
            ++StatsValue.RefusedIO;
            return Out;
        }
        Pending[Key] = FCacheEntry{ Digest, EventId, Seq };
        CacheInsert(Key, FCacheEntry{ Digest, EventId, Seq });
        StatsValue.PendingCount = Pending.size();
        StatsValue.CacheCount = CacheList.size();
        ++StatsValue.Accepted;
        Out.Outcome = EDedupOutcome::Accepted;
        Out.Seq = Seq;
        Out.EventId = EventId;
        return Out;
    }

    void FExactDedupIndex::FlushPendingInto(std::vector<FDedupRecord>& OutRecords) const
    {
        for (const auto& Pair : Pending)
        {
            OutRecords.push_back(FDedupRecord{ Pair.first, Pair.second.Digest, Pair.second.EventId, Pair.second.Seq });
        }
    }

    bool FExactDedupIndex::Flush(std::string& OutError)
    {
        if (!bOpen)
        {
            OutError = "index not open";
            return false;
        }
        if (Pending.empty())
        {
            OutError = "nothing pending";
            return false;
        }
        std::vector<FDedupRecord> Records;
        FlushPendingInto(Records);
        std::sort(Records.begin(), Records.end(),
            [](const FDedupRecord& A, const FDedupRecord& B) { return A.Key < B.Key; });

        char Name[64];
        std::snprintf(Name, sizeof(Name), "seg-%08llu.dedup", static_cast<unsigned long long>(NextSegmentId));
        const std::string FileName = Name;
        // IMP-04A (R-02): transactional ordering. The manifest is written for the NEW segment
        // list BEFORE Pending is cleared and before Segments/Stats are swapped. On any failure
        // Pending and Segments stay untouched and only the new (unreferenced) file is removed.
        if (!WriteSegment(FileName, Records, OutError)) return false;

        FSegmentInfo Info;
        if (!ReadSegmentInfo(FileName, Info, OutError))
        {
            Platform::Unlink(JoinPath(DirectoryValue, FileName).c_str());
            return false;
        }
        std::vector<FSegmentInfo> NewSegments = Segments;
        NewSegments.push_back(Info);
        const uint64_t NewNextSegmentId = NextSegmentId + 1;
        if (!SaveManifestFor(NewSegments, NewNextSegmentId, SupersededFromManifest, OutError))
        {
            Platform::Unlink(JoinPath(DirectoryValue, FileName).c_str());
            OutError = "manifest publish failed (pending preserved): " + OutError;
            return false;
        }
        // Manifest is durable: now commit in-memory state.
        Segments = NewSegments;
        NextSegmentId = NewNextSegmentId;
        StatsValue.DiskRecords += Info.RecordCount;
        StatsValue.SegmentCount = Segments.size();
        Pending.clear();
        StatsValue.PendingCount = 0;

        if (Segments.size() > ConfigValue.MaxSegments)
        {
            std::string MergeError;
            if (!Compact(MergeError))
            {
                // Segment + manifest are already durable and consistent; report the merge failure
                // without rolling back committed dedup state.
                ++StatsValue.MaintenanceFailures;
                OutError = "committed, auto-compact failed: " + MergeError;
                return true;
            }
        }
        return true;
    }

    // IMP2-01A (R-04). Streamed k-way merge of already-sorted runs.
    // Memory: O(fan-in) record buffers + fixed 64 KiB stream buffers + one solid 32-bit CRC pass
    //         + one sparse key per CompactSparseStride records.
    // Disk:  each output pass writes one run; when the number of runs exceeds CompactFanIn,
    //        runs are merged in groups until it fits.
    bool FExactDedupIndex::Compact(std::string& OutError)
    {
        if (!bOpen)
        {
            OutError = "index not open";
            return false;
        }
        const size_t FanIn = std::max<size_t>(2, ConfigValue.CompactFanIn);
        const size_t Stride = std::max<size_t>(1, ConfigValue.CompactSparseStride);

        // Gather the input run list: existing segments + pending records flushed to a run.
        std::vector<FDedupRecord> PendingRecords;
        for (const auto& Pair : Pending)
        {
            PendingRecords.push_back(FDedupRecord{ Pair.first, Pair.second.Digest, Pair.second.EventId, Pair.second.Seq });
        }
        std::sort(PendingRecords.begin(), PendingRecords.end(),
            [](const FDedupRecord& A, const FDedupRecord& B) { return A.Key < B.Key; });

        struct FRun { std::string Path; uint64_t Records = 0; bool bTemp = false; };
        std::vector<FRun> Runs;
        for (const FSegmentInfo& Info : Segments)
        {
            Runs.push_back(FRun{ JoinPath(DirectoryValue, Info.FileName), Info.RecordCount, false });
        }

        // Temp run for pending (if any) — written streamed under tmp- names.
        std::string PendingRunPath;
        if (!PendingRecords.empty())
        {
            char Nm[64];
            std::snprintf(Nm, sizeof(Nm), "tmp-pending-%ld.run", static_cast<long>(Platform::ProcessId()));
            PendingRunPath = JoinPath(DirectoryValue, Nm);
            const FHandle Fd = Platform::OpenReadWrite(PendingRunPath, true);
            if (Fd < 0)
            {
                OutError = "pending run open failed";
                return false;
            }
            std::string Buf;
            auto PutU32 = [&](uint32_t V) { char B[4]; StoreU32(B, V); Buf.append(B, 4); };
            for (const FDedupRecord& R : PendingRecords)
            {
                PutU32(static_cast<uint32_t>(R.Key.size()));
                Buf.append(R.Key);
                PutU32(static_cast<uint32_t>(R.Digest.size()));
                Buf.append(R.Digest);
                char B[8];
                StoreU64(B, static_cast<uint64_t>(R.Seq));
                Buf.append(B, 8);
                PutU32(static_cast<uint32_t>(R.EventId.size()));
                Buf.append(R.EventId);
            }
            std::string WE;
            if (!Buf.empty() && !WriteAllFd(Fd, Buf.data(), Buf.size(), WE))
            {
                Platform::Close(Fd);
                Platform::Unlink(PendingRunPath.c_str());
                OutError = "pending run write failed: " + WE;
                return false;
            }
            if (!Platform::Sync(Fd, OutError))
            {
                Platform::Close(Fd);
                Platform::Unlink(PendingRunPath.c_str());
                OutError = "pending run fsync failed: " + OutError;
                return false;
            }
            Platform::Close(Fd);
            Runs.push_back(FRun{ PendingRunPath, PendingRecords.size(), true });
        }

        // Streamed run reader for the compact merge format (records with 4-byte length prefixes,
        // no file CRC; the final segment writer adds the segment envelope).
        struct FRunReader
        {
            std::vector<FDedupRecord> Records;
            size_t Pos = 0;
            void Load(const std::string& InPath, uint64_t Count, std::string& Err, bool& bOk)
            {
                const FHandle Fd = Platform::OpenRead(InPath.c_str());
                if (Fd < 0) { bOk = false; Err = "run open failed: " + InPath; return; }
                Records.clear();
                Records.reserve(static_cast<size_t>(Count));
                std::string Data;
                char Buf[65536];
                for (;;)
                {
                    const int64_t N = Platform::ReadSeq(Fd, Buf, sizeof(Buf));
                    if (N < 0) { Platform::Close(Fd); bOk = false; Err = "run read failed"; return; }
                    if (N == 0) break;
                    Data.append(Buf, static_cast<size_t>(N));
                }
                Platform::Close(Fd);
                size_t P = 0;
                auto Take = [&](size_t Need) -> bool { return P + Need <= Data.size(); };
                while (P < Data.size())
                {
                    if (!Take(4)) { bOk = false; Err = "run truncated"; return; }
                    const uint32_t KL = LoadU32(Data.data() + P); P += 4;
                    if (KL > 4096 || !Take(KL)) { bOk = false; Err = "run key truncated"; return; }
                    FDedupRecord R;
                    R.Key.assign(Data, P, KL); P += KL;
                    if (!Take(4)) { bOk = false; Err = "run truncated"; return; }
                    const uint32_t DL = LoadU32(Data.data() + P); P += 4;
                    if (DL > 4096 || !Take(DL)) { bOk = false; Err = "run digest truncated"; return; }
                    R.Digest.assign(Data, P, DL); P += DL;
                    if (!Take(8)) { bOk = false; Err = "run truncated"; return; }
                    R.Seq = static_cast<int64_t>(LoadU64(Data.data() + P)); P += 8;
                    if (!Take(4)) { bOk = false; Err = "run truncated"; return; }
                    const uint32_t EL = LoadU32(Data.data() + P); P += 4;
                    if (EL > 4096 || !Take(EL)) { bOk = false; Err = "run id truncated"; return; }
                    R.EventId.assign(Data, P, EL); P += EL;
                    Records.push_back(std::move(R));
                }
                bOk = true;
            }
        };

        // NOTE: the temp run format above is not sorted for segments, so the merge reads segments
        // through the segment reader instead (sorted by key) and the pending run (already sorted).
        auto MergeGroup = [&](const std::vector<FRun>& Group, const std::string& OutPath, uint64_t& OutRecords,
            bool& bConflict, std::string& Err) -> bool
        {
            // Readers: segments via FSegmentStreamReader, temp pending run via FRunReader.
            std::vector<FSegmentStreamReader*> SegReaders;
            FRunReader PendingReader;
            bool bHasPendingRun = false;
            FDedupRecord PendingCurrent;
            bool bPendingHas = false;
            struct FHead { FDedupRecord Rec; size_t Src; };
            std::vector<FHead> Heads;
            const size_t N = Group.size();
            for (size_t i = 0; i < N; ++i)
            {
                if (Group[i].bTemp)
                {
                    bool bOk = false;
                    PendingReader.Load(Group[i].Path, Group[i].Records, Err, bOk);
                    if (!bOk) return false;
                    bHasPendingRun = true;
                }
                else
                {
                    auto* R = new FSegmentStreamReader();
                    if (!R->Open(Group[i].Path, static_cast<int64_t>(i), Err))
                    {
                        delete R;
                        for (auto* X : SegReaders) delete X;
                        return false;
                    }
                    SegReaders.push_back(R);
                }
            }
            // Initial heads.
            for (size_t i = 0; i < N; ++i)
            {
                if (Group[i].bTemp) continue;
                auto* R = SegReaders[static_cast<size_t>(0)];
                (void)R;
            }
            // Simpler: pull heads by index using a helper lambda.
            std::vector<FDedupRecord> Cur(N);
            std::vector<bool> Has(N, false);
            std::vector<int> SegIndexForGroup(N, -1);
            {
                size_t S = 0;
                for (size_t i = 0; i < N; ++i) { if (!Group[i].bTemp) SegIndexForGroup[i] = static_cast<int>(S++); }
            }
            auto Pull = [&](size_t i) -> bool
            {
                bool bHave = false;
                if (Group[i].bTemp)
                {
                    if (PendingReader.Pos < PendingReader.Records.size())
                    {
                        Cur[i] = PendingReader.Records[PendingReader.Pos++];
                        bHave = true;
                    }
                }
                else
                {
                    auto* R = SegReaders[static_cast<size_t>(SegIndexForGroup[i])];
                    if (!R->Next(bHave, Err)) return false;
                    if (bHave) Cur[i] = R->Current;
                }
                Has[i] = bHave;
                return true;
            };
            for (size_t i = 0; i < N; ++i) if (!Pull(i)) { for (auto* X : SegReaders) delete X; return false; }

            // k-way merge with exact key comparison.
            FSegmentStreamWriter Writer;
            if (!Writer.Begin(DirectoryValue, OutPath, Err)) { for (auto* X : SegReaders) delete X; return false; }
            OutRecords = 0;
            std::string LastKey;
            std::string LastDigest;
            bool bHaveLast = false;
            for (;;)
            {
                size_t Best = N;
                for (size_t i = 0; i < N; ++i)
                {
                    if (!Has[i]) continue;
                    if (Best == N || Cur[i].Key < Cur[Best].Key) Best = i;
                }
                if (Best == N) break;
                FDedupRecord Rec = Cur[Best];
                if (bHaveLast && Rec.Key == LastKey)
                {
                    // exact duplicate of the same key: digest must match, otherwise refuse
                    if (Rec.Digest != LastDigest) { bConflict = true; Err = "compaction conflict for key " + Rec.Key; for (auto* X : SegReaders) delete X; Writer.Abort(); return false; }
                    ++StatsValue.CompactionDuplicatesRemoved;
                }
                else
                {
                    if (!Writer.Append(Rec, Err)) { for (auto* X : SegReaders) delete X; Writer.Abort(); return false; }
                    LastKey = Rec.Key;
                    LastDigest = Rec.Digest;
                    bHaveLast = true;
                    ++OutRecords;
                }
                if (!Pull(Best)) { for (auto* X : SegReaders) delete X; Writer.Abort(); return false; }
            }
            for (auto* X : SegReaders) delete X;
            if (!Writer.Finish(Err)) { Writer.Abort(); return false; }
            return true;
        };

        // Multi-pass: merge groups of FanIn runs until one run remains.
        const std::string Dir = DirectoryValue;
        std::vector<std::string> TempFiles;
        auto CleanupTemp = [&]() { for (const auto& T : TempFiles) Platform::Unlink(T.c_str()); };
        (void)Dir;

        // NOTE: run inputs above are segments, and MergeGroup writes a segment-shaped file.
        // For multi-pass we must be able to read those intermediate outputs too; FSegmentStreamReader
        // handles them, so every intermediate output is a valid segment file.
        // Seed with the pending run: it is raw records, so first normalise it into a segment file.
        // (kept simple: pending is merged in the first group as a temp run handled by FRunReader)

        while (Runs.size() > 1 && Runs.size() > FanIn)
        {
            std::vector<FRun> Next;
            for (size_t i = 0; i < Runs.size(); i += FanIn)
            {
                const size_t Take = std::min(FanIn, Runs.size() - i);
                if (Take == 1)
                {
                    Next.push_back(Runs[i]);
                    continue;
                }
                std::vector<FRun> Group(Runs.begin() + i, Runs.begin() + i + Take);
                char Nm[64];
                std::snprintf(Nm, sizeof(Nm), "tmp-merge-%ld-%llu.dedup", static_cast<long>(Platform::ProcessId()),
                    static_cast<unsigned long long>(TempFiles.size()));
                uint64_t RecCount = 0;
                bool bConflict = false;
                std::string Err;
                if (!MergeGroup(Group, Nm, RecCount, bConflict, Err))
                {
                    CleanupTemp();
                    OutError = Err;
                    return false;
                }
                TempFiles.push_back(JoinPath(Dir, Nm));
                Next.push_back(FRun{ JoinPath(Dir, Nm), RecCount, false });
            }
            // drop the runs consumed by this pass
            std::vector<FRun> Surviving;
            for (const FRun& R : Next)
            {
                Surviving.push_back(R);
            }
            Runs = Surviving;
            ++StatsValue.CompactionPasses;
        }

        // Final merge into the new published segment id.
        char FinalNm[64];
        std::snprintf(FinalNm, sizeof(FinalNm), "seg-%08llu.dedup", static_cast<unsigned long long>(NextSegmentId));
        const std::string FinalName = FinalNm;
        const std::string FinalPath = JoinPath(Dir, FinalName);
        {
            FSegmentStreamWriter Writer;
            if (!Writer.Begin(Dir, FinalName, OutError)) { CleanupTemp(); OutError = "final compact writer: " + OutError; return false; }
            if (Runs.size() == 1)
            {
                // single run: stream it through record by record (exact dedup not needed: already sorted, unique)
                bool bHave = false;
                std::string Err;
                if (Runs[0].bTemp)
                {
                    std::string Raw;
                    const FHandle Fd = Platform::OpenRead(Runs[0].Path.c_str());
                    if (Fd < 0) { Writer.Abort(); CleanupTemp(); OutError = "single run open failed"; return false; }
                    char Buf[65536];
                    for (;;)
                    {
                        const int64_t N = Platform::ReadSeq(Fd, Buf, sizeof(Buf));
                        if (N < 0) { Platform::Close(Fd); Writer.Abort(); CleanupTemp(); OutError = "single run read failed"; return false; }
                        if (N == 0) break;
                        Raw.append(Buf, static_cast<size_t>(N));
                    }
                    Platform::Close(Fd);
                    size_t P = 0;
                    while (P < Raw.size())
                    {
                        auto Need = [&](size_t C) { return P + C <= Raw.size(); };
                        if (!Need(4)) { Writer.Abort(); CleanupTemp(); OutError = "single run truncated"; return false; }
                        const uint32_t KL = LoadU32(Raw.data() + P); P += 4;
                        if (!Need(KL)) { Writer.Abort(); CleanupTemp(); OutError = "single run truncated"; return false; }
                        FDedupRecord R; R.Key.assign(Raw, P, KL); P += KL;
                        if (!Need(4)) { Writer.Abort(); CleanupTemp(); OutError = "single run truncated"; return false; }
                        const uint32_t DL = LoadU32(Raw.data() + P); P += 4;
                        if (!Need(DL)) { Writer.Abort(); CleanupTemp(); OutError = "single run truncated"; return false; }
                        R.Digest.assign(Raw, P, DL); P += DL;
                        if (!Need(8)) { Writer.Abort(); CleanupTemp(); OutError = "single run truncated"; return false; }
                        R.Seq = static_cast<int64_t>(LoadU64(Raw.data() + P)); P += 8;
                        if (!Need(4)) { Writer.Abort(); CleanupTemp(); OutError = "single run truncated"; return false; }
                        const uint32_t EL = LoadU32(Raw.data() + P); P += 4;
                        if (!Need(EL)) { Writer.Abort(); CleanupTemp(); OutError = "single run truncated"; return false; }
                        R.EventId.assign(Raw, P, EL); P += EL;
                        if (!Writer.Append(R, OutError)) { Writer.Abort(); CleanupTemp(); return false; }
                    }
                }
                else
                {
                    FSegmentStreamReader Reader;
                    if (!Reader.Open(Runs[0].Path, 0, OutError)) { Writer.Abort(); CleanupTemp(); OutError = "single run open: " + OutError; return false; }
                    while (Reader.Next(bHave, OutError))
                    {
                        if (!bHave) break;
                        if (!Writer.Append(Reader.Current, OutError)) { Writer.Abort(); CleanupTemp(); OutError = "single run append: " + OutError; return false; }
                    }
                }
                if (!Writer.Finish(OutError)) { Writer.Abort(); CleanupTemp(); return false; }
            }
            else
            {
                // multiple runs: merge via a segment-shaped output. Reuse MergeGroup but write final directly:
                // prepare readers, k-way merge into Writer.
                std::vector<FSegmentStreamReader*> SegReaders;
                FRunReader PendingReader;
                std::vector<FDedupRecord> Cur(Runs.size());
                std::vector<bool> Has(Runs.size(), false);
                std::vector<int> SegIndexForGroup(Runs.size(), -1);
                size_t S = 0;
                for (size_t i = 0; i < Runs.size(); ++i)
                {
                    if (Runs[i].bTemp)
                    {
                        // pending run: load into the reader directly
                        bool bOk = false;
                        std::string Err;
                        PendingReader.Load(Runs[i].Path, Runs[i].Records, Err, bOk);
                        if (!bOk) { for (auto* X : SegReaders) delete X; Writer.Abort(); CleanupTemp(); OutError = Err; return false; }
                    }
                    else
                    {
                        auto* R = new FSegmentStreamReader();
                        if (!R->Open(Runs[i].Path, 0, OutError)) { delete R; for (auto* X : SegReaders) delete X; Writer.Abort(); CleanupTemp(); OutError = "run open: " + OutError; return false; }
                        SegIndexForGroup[i] = static_cast<int>(S++);
                        SegReaders.push_back(R);
                    }
                }
                auto Pull = [&](size_t i) -> bool
                {
                    bool bHave = false;
                    if (Runs[i].bTemp)
                    {
                        if (PendingReader.Pos < PendingReader.Records.size()) { Cur[i] = PendingReader.Records[PendingReader.Pos++]; bHave = true; }
                    }
                    else
                    {
                        auto* R = SegReaders[static_cast<size_t>(SegIndexForGroup[i])];
                        if (!R->Next(bHave, OutError)) return false;
                        if (bHave) Cur[i] = R->Current;
                    }
                    Has[i] = bHave;
                    return true;
                };
                for (size_t i = 0; i < Runs.size(); ++i) if (!Pull(i)) { for (auto* X : SegReaders) delete X; Writer.Abort(); CleanupTemp(); OutError = "run pull: " + OutError; return false; }
                std::string LastKey, LastDigest;
                bool bHaveLast = false;
                for (;;)
                {
                    size_t Best = Runs.size();
                    for (size_t i = 0; i < Runs.size(); ++i)
                    {
                        if (!Has[i]) continue;
                        if (Best == Runs.size() || Cur[i].Key < Cur[Best].Key) Best = i;
                    }
                    if (Best == Runs.size()) break;
                    FDedupRecord Rec = Cur[Best];
                    if (bHaveLast && Rec.Key == LastKey)
                    {
                        if (Rec.Digest != LastDigest) { for (auto* X : SegReaders) delete X; Writer.Abort(); CleanupTemp(); OutError = "compaction conflict for key " + Rec.Key; return false; }
                        ++StatsValue.CompactionDuplicatesRemoved;
                    }
                    else
                    {
                        if (!Writer.Append(Rec, OutError)) { for (auto* X : SegReaders) delete X; Writer.Abort(); CleanupTemp(); OutError = "final append failed: " + OutError; return false; }
                        LastKey = Rec.Key; LastDigest = Rec.Digest; bHaveLast = true;
                    }
                    if (!Pull(Best)) { for (auto* X : SegReaders) delete X; Writer.Abort(); CleanupTemp(); OutError = "run pull: " + OutError; return false; }
                }
                for (auto* X : SegReaders) delete X;
                if (!Writer.Finish(OutError)) { Writer.Abort(); CleanupTemp(); return false; }
            }
            if (Writer.TempPeakBytes() > StatsValue.CompactionTempPeakBytes) StatsValue.CompactionTempPeakBytes = Writer.TempPeakBytes();
            StatsValue.CompactionRecordsEmitted += Writer.RecordsWritten();
        }

        // Verify the published segment (streamed CRC + sparse index) before switching generations.
        FSegmentInfo Info;
        if (!ReadSegmentInfo(FinalName, Info, OutError))
        {
            Platform::Unlink(FinalPath.c_str());
            CleanupTemp();
            OutError = "compaction verification failed: " + OutError;
            return false;
        }
        const std::vector<FSegmentInfo> OldSegments = Segments;
        std::vector<std::string> Superseded;
        // Carry forward generations already superseded by earlier compactions and not yet
        // acknowledged by an Open(); they must stay listed so a reopen still recognises them.
        for (const std::string& Name : SupersededFromManifest)
        {
            if (Name != FinalName) Superseded.push_back(Name);
        }
        for (const FSegmentInfo& Old : OldSegments)
        {
            if (Old.FileName == FinalName) continue;
            if (std::find(Superseded.begin(), Superseded.end(), Old.FileName) == Superseded.end())
                Superseded.push_back(Old.FileName);
        }
        std::sort(Superseded.begin(), Superseded.end());
        Superseded.erase(std::unique(Superseded.begin(), Superseded.end()), Superseded.end());
        const std::vector<FSegmentInfo> NewSegments = { Info };
        const uint64_t NewNextSegmentId = NextSegmentId + 1;
        if (!SaveManifestFor(NewSegments, NewNextSegmentId, Superseded, OutError))
        {
            Platform::Unlink(FinalPath.c_str());
            CleanupTemp();
            OutError = "compact manifest publish failed (old segments preserved): " + OutError;
            return false;
        }
        // Manifest is durable: commit in-memory state. The previous generation is NOT unlinked
        // here — IMP2-01A contract: old generation remains on disk until the next Open()
        // acknowledges the new manifest (and only then are superseded files removed).
        Segments = NewSegments;
        NextSegmentId = NewNextSegmentId;
        Pending.clear();
        StatsValue.PendingCount = 0;
        StatsValue.DiskRecords = Info.RecordCount;
        StatsValue.SegmentCount = Segments.size();
        ++StatsValue.SegmentMerges;
        SupersededFromManifest = Superseded;
        if (!PendingRunPath.empty()) Platform::Unlink(PendingRunPath.c_str());
        CleanupTemp();
        return true;
    }

    bool FExactDedupIndex::RebuildFromRecords(const std::vector<FDedupRecord>& Records, std::string& OutError)
    {
        if (!bOpen)
        {
            OutError = "index not open";
            return false;
        }
        // IMP2-04A / F4: peak memory is O(N) records (map + sorted vector, ~250 B/record):
        // 200k records measured +48896 KiB. A streaming rebuild (chunked external merge with a
        // CompactBufferBytes budget) is the proper fix and is still OPEN. In the meantime the
        // caller can set Config.RebuildMaxRecords > 0 to fail closed BEFORE allocating the map
        // when the journal would exceed the budget (0 = unlimited, default unchanged).
        if (ConfigValue.RebuildMaxRecords > 0 &&
            Records.size() > static_cast<size_t>(ConfigValue.RebuildMaxRecords))
        {
            OutError = "rebuild refused: " + std::to_string(Records.size()) +
                " records exceed RebuildMaxRecords=" + std::to_string(ConfigValue.RebuildMaxRecords) +
                " (O(N) memory; streaming rebuild is still OPEN)";
            return false;
        }
        std::map<std::string, FDedupRecord> Merged;
        for (const FDedupRecord& Rec : Records)
        {
            if (Rec.Key.empty() || Rec.Digest.empty() || Rec.Key.size() > ConfigValue.MaxKeyBytes ||
                Rec.Digest.size() > ConfigValue.MaxDigestBytes)
            {
                OutError = "rebuild refused: bad record input";
                return false;
            }
            auto It = Merged.find(Rec.Key);
            if (It != Merged.end())
            {
                if (It->second.Digest != Rec.Digest)
                {
                    OutError = "rebuild refused: conflicting digest for key " + Rec.Key;
                    return false;
                }
                continue;
            }
            Merged.emplace(Rec.Key, Rec);
        }
        std::vector<FDedupRecord> Sorted;
        Sorted.reserve(Merged.size());
        for (auto& Pair : Merged) Sorted.push_back(Pair.second);

        const std::vector<FSegmentInfo> OldSegments = Segments;

        if (Sorted.empty())
        {
            const uint64_t EmptyNextId = NextSegmentId + 1;
            if (!SaveManifestFor({}, EmptyNextId, SupersededFromManifest, OutError))
            {
                OutError = "rebuild manifest publish failed (old segments preserved): " + OutError;
                return false;
            }
            Segments.clear();
            Pending.clear();
            CacheList.clear();
            CacheMap.clear();
            NextSegmentId = EmptyNextId;
            StatsValue.DiskRecords = 0;
            StatsValue.SegmentCount = 0;
            StatsValue.PendingCount = 0;
            StatsValue.CacheCount = 0;
            for (const FSegmentInfo& Old : OldSegments) Platform::Unlink(JoinPath(DirectoryValue, Old.FileName).c_str());
            return true;
        }
        char Name[64];
        std::snprintf(Name, sizeof(Name), "seg-%08llu.dedup", static_cast<unsigned long long>(NextSegmentId));
        const std::string FileName = Name;
        if (!WriteSegment(FileName, Sorted, OutError)) return false;
        FSegmentInfo Info;
        if (!ReadSegmentInfo(FileName, Info, OutError))
        {
            Platform::Unlink(JoinPath(DirectoryValue, FileName).c_str());
            return false;
        }
        const std::vector<FSegmentInfo> NewSegments = { Info };
        const uint64_t NewNextSegmentId = NextSegmentId + 1;
        if (!SaveManifestFor(NewSegments, NewNextSegmentId, SupersededFromManifest, OutError))
        {
            Platform::Unlink(JoinPath(DirectoryValue, FileName).c_str());
            OutError = "rebuild manifest publish failed (old segments preserved): " + OutError;
            return false;
        }
        Segments = NewSegments;
        NextSegmentId = NewNextSegmentId;
        Pending.clear();
        CacheList.clear();
        CacheMap.clear();
        StatsValue.DiskRecords = Info.RecordCount;
        StatsValue.SegmentCount = Segments.size();
        StatsValue.PendingCount = 0;
        StatsValue.CacheCount = 0;
        for (const FSegmentInfo& Old : OldSegments)
        {
            if (Old.FileName != FileName) Platform::Unlink(JoinPath(DirectoryValue, Old.FileName).c_str());
        }
        return true;
    }

    void FExactDedupIndex::ClearCache()
    {
        CacheList.clear();
        CacheMap.clear();
        StatsValue.CacheCount = 0;
    }
}
