#include "WorldSimNative/WorldSimNativeCrypto.h"

#include <array>
#include <cstring>
#include <vector>

namespace WorldSimNative
{
    namespace WsCryptoDetail
    {
        const char* const HexDigits = "0123456789abcdef";

        std::string ToHex(const uint8_t* Bytes, size_t Count)
        {
            std::string Out;
            Out.resize(Count * 2);
            for (size_t i = 0; i < Count; ++i)
            {
                Out[i * 2] = HexDigits[Bytes[i] >> 4];
                Out[i * 2 + 1] = HexDigits[Bytes[i] & 0x0f];
            }
            return Out;
        }

        uint32_t RotR32(uint32_t X, uint32_t N) { return (X >> N) | (X << (32 - N)); }
        uint64_t RotR64(uint64_t X, uint64_t N) { return (X >> N) | (X << (64 - N)); }

        const uint32_t Sha256K[64] = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
        };

        std::array<uint8_t, 32> Sha256Raw(const uint8_t* Data, size_t Size)
        {
            uint32_t H[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                             0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
            std::vector<uint8_t> Msg(Data, Data + Size);
            const uint64_t BitLen = static_cast<uint64_t>(Size) * 8ull;
            Msg.push_back(0x80);
            while ((Msg.size() % 64) != 56) Msg.push_back(0);
            for (int i = 7; i >= 0; --i) Msg.push_back(static_cast<uint8_t>((BitLen >> (i * 8)) & 0xff));
            for (size_t Off = 0; Off < Msg.size(); Off += 64)
            {
                uint32_t W[64];
                for (int i = 0; i < 16; ++i)
                {
                    const uint8_t* P = &Msg[Off + i * 4];
                    W[i] = (uint32_t(P[0]) << 24) | (uint32_t(P[1]) << 16) | (uint32_t(P[2]) << 8) | uint32_t(P[3]);
                }
                for (int i = 16; i < 64; ++i)
                {
                    const uint32_t S0 = RotR32(W[i-15],7) ^ RotR32(W[i-15],18) ^ (W[i-15] >> 3);
                    const uint32_t S1 = RotR32(W[i-2],17) ^ RotR32(W[i-2],19) ^ (W[i-2] >> 10);
                    W[i] = W[i-16] + S0 + W[i-7] + S1;
                }
                uint32_t A=H[0],B=H[1],C=H[2],D=H[3],E=H[4],F=H[5],G=H[6],Hh=H[7];
                for (int i = 0; i < 64; ++i)
                {
                    const uint32_t S1 = RotR32(E,6) ^ RotR32(E,11) ^ RotR32(E,25);
                    const uint32_t Ch = (E & F) ^ ((~E) & G);
                    const uint32_t T1 = Hh + S1 + Ch + Sha256K[i] + W[i];
                    const uint32_t S0 = RotR32(A,2) ^ RotR32(A,13) ^ RotR32(A,22);
                    const uint32_t Maj = (A & B) ^ (A & C) ^ (B & C);
                    const uint32_t T2 = S0 + Maj;
                    Hh=G; G=F; F=E; E=D+T1; D=C; C=B; B=A; A=T1+T2;
                }
                const uint32_t V[8] = {A,B,C,D,E,F,G,Hh};
                for (int i = 0; i < 8; ++i) H[i] += V[i];
            }
            std::array<uint8_t, 32> Out;
            for (int i = 0; i < 8; ++i)
            {
                Out[i*4]   = static_cast<uint8_t>(H[i] >> 24);
                Out[i*4+1] = static_cast<uint8_t>(H[i] >> 16);
                Out[i*4+2] = static_cast<uint8_t>(H[i] >> 8);
                Out[i*4+3] = static_cast<uint8_t>(H[i]);
            }
            return Out;
        }

        const uint64_t Blake2bIV[8] = {
            0x6a09e667f3bcc908ull,0xbb67ae8584caa73bull,0x3c6ef372fe94f82bull,0xa54ff53a5f1d36f1ull,
            0x510e527fade682d1ull,0x9b05688c2b3e6c1full,0x1f83d9abfb41bd6bull,0x5be0cd19137e2179ull
        };
        const uint8_t Blake2bSigma[12][16] = {
            {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},
            {14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3},
            {11,8,12,0,5,2,15,13,10,14,3,6,7,1,9,4},
            {7,9,3,1,13,12,11,14,2,6,5,10,4,0,15,8},
            {9,0,5,7,2,4,10,15,14,1,11,12,6,8,3,13},
            {2,12,6,10,0,11,8,3,4,13,7,5,15,14,1,9},
            {12,5,1,15,14,13,4,10,0,7,6,3,9,2,8,11},
            {13,11,7,14,12,1,3,9,5,0,15,4,8,6,2,10},
            {6,15,14,9,11,3,0,8,12,2,13,7,1,4,10,5},
            {10,2,8,4,7,6,1,5,15,11,9,14,3,12,13,0},
            {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},
            {14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3}
        };

        void Blake2bCompress(uint64_t H[8], const uint8_t Block[128], uint64_t T0, uint64_t T1, bool bLast)
        {
            uint64_t V[16];
            for (int i = 0; i < 8; ++i) { V[i] = H[i]; V[i+8] = Blake2bIV[i]; }
            V[12] ^= T0; V[13] ^= T1; if (bLast) V[14] = ~V[14];
            uint64_t M[16];
            for (int i = 0; i < 16; ++i)
            {
                uint64_t W = 0;
                for (int b = 7; b >= 0; --b) W = (W << 8) | Block[i*8 + b];
                M[i] = W;
            }
            auto G = [&V](int a, int b, int c, int d, uint64_t x, uint64_t y)
            {
                V[a] = V[a] + V[b] + x; V[d] = RotR64(V[d] ^ V[a], 32);
                V[c] = V[c] + V[d];     V[b] = RotR64(V[b] ^ V[c], 24);
                V[a] = V[a] + V[b] + y; V[d] = RotR64(V[d] ^ V[a], 16);
                V[c] = V[c] + V[d];     V[b] = RotR64(V[b] ^ V[c], 63);
            };
            for (int r = 0; r < 12; ++r)
            {
                const uint8_t* S = Blake2bSigma[r];
                G(0,4,8,12,M[S[0]],M[S[1]]);   G(1,5,9,13,M[S[2]],M[S[3]]);
                G(2,6,10,14,M[S[4]],M[S[5]]);  G(3,7,11,15,M[S[6]],M[S[7]]);
                G(0,5,10,15,M[S[8]],M[S[9]]);  G(1,6,11,12,M[S[10]],M[S[11]]);
                G(2,7,8,13,M[S[12]],M[S[13]]); G(3,4,9,14,M[S[14]],M[S[15]]);
            }
            for (int i = 0; i < 8; ++i) H[i] ^= V[i] ^ V[i+8];
        }

        std::vector<uint8_t> Blake2bRaw(const uint8_t* Data, size_t Size, size_t DigestSize)
        {
            uint64_t H[8];
            for (int i = 0; i < 8; ++i) H[i] = Blake2bIV[i];
            H[0] ^= 0x01010000ull ^ static_cast<uint64_t>(DigestSize & 0xff);
            uint64_t T0 = 0, T1 = 0;
            size_t Off = 0;
            while (Size - Off > 128)
            {
                T0 += 128; if (T0 < 128) T1++;
                Blake2bCompress(H, Data + Off, T0, T1, false);
                Off += 128;
            }
            uint8_t Block[128];
            std::memset(Block, 0, sizeof(Block));
            const size_t Rem = Size - Off;
            if (Rem > 0) std::memcpy(Block, Data + Off, Rem);
            T0 += Rem; if (T0 < Rem) T1++;
            Blake2bCompress(H, Block, T0, T1, true);
            std::vector<uint8_t> Out(DigestSize);
            for (size_t i = 0; i < DigestSize; ++i)
                Out[i] = static_cast<uint8_t>((H[i / 8] >> (8 * (i % 8))) & 0xff);
            return Out;
        }
    }

    std::string WsCryptoSha256Hex(const std::string& Data)
    {
        return WsCryptoSha256Hex(reinterpret_cast<const uint8_t*>(Data.data()), Data.size());
    }

    std::string WsCryptoSha256Hex(const uint8_t* Data, size_t Size)
    {
        const auto Raw = WsCryptoDetail::Sha256Raw(Data, Size);
        return WsCryptoDetail::ToHex(Raw.data(), Raw.size());
    }

    std::string WsCryptoBlake2bHex(const std::string& Data, size_t DigestSize)
    {
        return WsCryptoBlake2bHex(reinterpret_cast<const uint8_t*>(Data.data()), Data.size(), DigestSize);
    }

    std::string WsCryptoBlake2bHex(const uint8_t* Data, size_t Size, size_t DigestSize)
    {
        const auto Raw = WsCryptoDetail::Blake2bRaw(Data, Size, DigestSize);
        return WsCryptoDetail::ToHex(Raw.data(), Raw.size());
    }

    uint64_t WsCryptoBlake2bU64(const std::string& Data)
    {
        const auto Raw = WsCryptoDetail::Blake2bRaw(
            reinterpret_cast<const uint8_t*>(Data.data()), Data.size(), 8);
        uint64_t V = 0;
        for (size_t i = 0; i < 8; ++i) V = (V << 8) | Raw[i];
        return V;
    }
}
