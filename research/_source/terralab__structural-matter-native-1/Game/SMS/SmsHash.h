#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace SmsNative
{
    // Portable SHA-256 for stable-ID/manifest checks (HIGH-01: no semantic fallback).
    class FSmsSha256
    {
    public:
        FSmsSha256();
        void Update(const std::uint8_t* Data, std::size_t Size);
        void Update(const std::string& Text);
        void Final(std::uint8_t OutDigest[32]);
        static std::string Hex(const std::uint8_t Digest[32]);
        static std::string OfBytes(const std::uint8_t* Data, std::size_t Size);
        static std::string OfText(const std::string& Text);
    private:
        void Transform(const std::uint8_t Block[64]);
        std::uint32_t State[8];
        std::uint64_t BitCount;
        std::uint8_t Buffer[64];
        std::size_t BufferSize;
    };

    // HIGH-01 policy: raw hash and canonical LF hash are separate fields.
    // Text files may carry CRLF/CR bytes; canonical LF replaces CRLF and lone CR by LF.
    // Binary files have no LF form (bHasLf=false); no semantic/EOL fallback is applied to
    // the raw hash, so any byte corruption remains a MISMATCH.
    struct FSmsHashRecord
    {
        std::string RawSha256;
        std::string LfSha256;
        std::size_t RawBytes = 0;
        std::size_t LfBytes = 0;
        bool bHasLf = false;
    };

    FSmsHashRecord SmsHashWithLfPolicy(const std::vector<std::uint8_t>& Raw, bool bTreatAsText);
    bool SmsCompareHashRecord(const FSmsHashRecord& Expected, const std::vector<std::uint8_t>& Actual,
        bool bTreatAsText, std::string& OutVerdict);
}
