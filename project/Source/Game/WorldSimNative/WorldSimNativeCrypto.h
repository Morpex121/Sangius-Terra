// WORLD-SIMULATION-NATIVE-1: local deterministic hash primitives.
// Pure C++ (no UE runtime, no RHI, no production call sites).
// Portable endianness: all digest inputs are byte sequences; hex output is lowercase.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace WorldSimNative
{
    std::string WsCryptoSha256Hex(const std::string& Data);
    std::string WsCryptoSha256Hex(const uint8_t* Data, size_t Size);

    // Unkeyed BLAKE2b with configurable digest size (RD uses 8 and 16 bytes).
    std::string WsCryptoBlake2bHex(const std::string& Data, size_t DigestSize);
    std::string WsCryptoBlake2bHex(const uint8_t* Data, size_t Size, size_t DigestSize);

    // Big-endian integer from the first bytes of a BLAKE2b digest (RD _hash_u64 helper).
    uint64_t WsCryptoBlake2bU64(const std::string& Data);
}
