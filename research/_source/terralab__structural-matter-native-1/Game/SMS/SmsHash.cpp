#include "SMS/SmsHash.h"

#include <cstring>

namespace SmsNative
{
    namespace
    {
        const std::uint32_t SmsShaK[64] = {
            0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
            0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
            0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
            0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
            0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
            0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
            0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
            0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
        };

        inline std::uint32_t SmsRotR(std::uint32_t V, std::uint32_t N)
        {
            return (V >> N) | (V << (32u - N));
        }
    }

    FSmsSha256::FSmsSha256()
        : State{0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u}
        , BitCount(0)
        , Buffer{}
        , BufferSize(0)
    {
    }

    void FSmsSha256::Transform(const std::uint8_t Block[64])
    {
        std::uint32_t W[64];
        for (int I = 0; I < 16; ++I)
        {
            W[I] = (static_cast<std::uint32_t>(Block[I * 4]) << 24) |
                (static_cast<std::uint32_t>(Block[I * 4 + 1]) << 16) |
                (static_cast<std::uint32_t>(Block[I * 4 + 2]) << 8) |
                static_cast<std::uint32_t>(Block[I * 4 + 3]);
        }
        for (int I = 16; I < 64; ++I)
        {
            const std::uint32_t S0 = SmsRotR(W[I - 15], 7) ^ SmsRotR(W[I - 15], 18) ^ (W[I - 15] >> 3);
            const std::uint32_t S1 = SmsRotR(W[I - 2], 17) ^ SmsRotR(W[I - 2], 19) ^ (W[I - 2] >> 10);
            W[I] = W[I - 16] + S0 + W[I - 7] + S1;
        }
        std::uint32_t A = State[0], B = State[1], C = State[2], D = State[3];
        std::uint32_t E = State[4], F = State[5], G = State[6], H = State[7];
        for (int I = 0; I < 64; ++I)
        {
            const std::uint32_t S1 = SmsRotR(E, 6) ^ SmsRotR(E, 11) ^ SmsRotR(E, 25);
            const std::uint32_t Ch = (E & F) ^ ((~E) & G);
            const std::uint32_t T1 = H + S1 + Ch + SmsShaK[I] + W[I];
            const std::uint32_t S0 = SmsRotR(A, 2) ^ SmsRotR(A, 13) ^ SmsRotR(A, 22);
            const std::uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
            const std::uint32_t T2 = S0 + Maj;
            H = G; G = F; F = E; E = D + T1;
            D = C; C = B; B = A; A = T1 + T2;
        }
        State[0] += A; State[1] += B; State[2] += C; State[3] += D;
        State[4] += E; State[5] += F; State[6] += G; State[7] += H;
    }

    void FSmsSha256::Update(const std::uint8_t* Data, std::size_t Size)
    {
        BitCount += static_cast<std::uint64_t>(Size) * 8u;
        while (Size > 0)
        {
            const std::size_t Take = (BufferSize + Size <= 64) ? Size : (64 - BufferSize);
            if (Take > 0)
            {
                std::memcpy(Buffer + BufferSize, Data, Take);
                BufferSize += Take;
                Data += Take;
                Size -= Take;
            }
            if (BufferSize == 64)
            {
                Transform(Buffer);
                BufferSize = 0;
            }
        }
    }

    void FSmsSha256::Update(const std::string& Text)
    {
        Update(reinterpret_cast<const std::uint8_t*>(Text.data()), Text.size());
    }

    void FSmsSha256::Final(std::uint8_t OutDigest[32])
    {
        const std::uint64_t Bits = BitCount;
        std::uint8_t Pad[64] = {};
        Pad[0] = 0x80u;
        const std::size_t PadLen = (BufferSize < 56) ? (56 - BufferSize) : (120 - BufferSize);
        Update(Pad, PadLen);
        std::uint8_t Len[8];
        for (int I = 0; I < 8; ++I)
        {
            Len[7 - I] = static_cast<std::uint8_t>((Bits >> (I * 8)) & 0xffu);
        }
        Update(Len, 8);
        for (int I = 0; I < 8; ++I)
        {
            OutDigest[I * 4] = static_cast<std::uint8_t>(State[I] >> 24);
            OutDigest[I * 4 + 1] = static_cast<std::uint8_t>(State[I] >> 16);
            OutDigest[I * 4 + 2] = static_cast<std::uint8_t>(State[I] >> 8);
            OutDigest[I * 4 + 3] = static_cast<std::uint8_t>(State[I]);
        }
    }

    std::string FSmsSha256::Hex(const std::uint8_t Digest[32])
    {
        static const char* Digits = "0123456789abcdef";
        std::string Out;
        Out.resize(64);
        for (int I = 0; I < 32; ++I)
        {
            Out[I * 2] = Digits[(Digest[I] >> 4) & 0xf];
            Out[I * 2 + 1] = Digits[Digest[I] & 0xf];
        }
        return Out;
    }

    std::string FSmsSha256::OfBytes(const std::uint8_t* Data, std::size_t Size)
    {
        FSmsSha256 H;
        H.Update(Data, Size);
        std::uint8_t D[32];
        H.Final(D);
        return Hex(D);
    }

    std::string FSmsSha256::OfText(const std::string& Text)
    {
        return OfBytes(reinterpret_cast<const std::uint8_t*>(Text.data()), Text.size());
    }

    FSmsHashRecord SmsHashWithLfPolicy(const std::vector<std::uint8_t>& Raw, bool bTreatAsText)
    {
        FSmsHashRecord R;
        R.RawBytes = Raw.size();
        R.RawSha256 = Raw.empty() ? FSmsSha256::OfBytes(nullptr, 0) : FSmsSha256::OfBytes(Raw.data(), Raw.size());
        R.bHasLf = bTreatAsText;
        if (!bTreatAsText)
        {
            return R;
        }
        std::vector<std::uint8_t> Lf;
        Lf.reserve(Raw.size());
        for (std::size_t I = 0; I < Raw.size(); ++I)
        {
            if (Raw[I] == '\r')
            {
                if (I + 1 < Raw.size() && Raw[I + 1] == '\n')
                {
                    ++I;
                }
                Lf.push_back('\n');
            }
            else
            {
                Lf.push_back(Raw[I]);
            }
        }
        R.LfBytes = Lf.size();
        R.LfSha256 = Lf.empty() ? FSmsSha256::OfBytes(nullptr, 0) : FSmsSha256::OfBytes(Lf.data(), Lf.size());
        return R;
    }

    bool SmsCompareHashRecord(const FSmsHashRecord& Expected, const std::vector<std::uint8_t>& Actual,
        bool bTreatAsText, std::string& OutVerdict)
    {
        const FSmsHashRecord Got = SmsHashWithLfPolicy(Actual, bTreatAsText);
        if (bTreatAsText && Expected.bHasLf)
        {
            if (Got.LfSha256 == Expected.LfSha256 && Got.RawSha256 == Expected.RawSha256)
            {
                OutVerdict = "MATCH_RAW_AND_LF";
                return true;
            }
            if (Got.LfSha256 == Expected.LfSha256)
            {
                OutVerdict = "MATCH_CANONICAL_LF";
                return true;
            }
            OutVerdict = "MISMATCH";
            return false;
        }
        if (Got.RawSha256 == Expected.RawSha256)
        {
            OutVerdict = "MATCH_RAW";
            return true;
        }
        OutVerdict = "MISMATCH";
        return false;
    }
}
