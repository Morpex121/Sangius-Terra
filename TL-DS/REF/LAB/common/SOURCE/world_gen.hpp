// GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . SOURCE/world_gen.hpp
// Deterministic chunk generation, order-independent fold and region mapping.
// MODEL_ONLY: no UE World Partition, no engine RNG. Seed -> chunk is pure.
#pragma once
#include "world_core.hpp"

namespace w7 {

struct ChunkCoord {
    int x = 0, y = 0;
    bool operator<(const ChunkCoord& o) const { return x != o.x ? x < o.x : y < o.y; }
    bool operator==(const ChunkCoord& o) const { return x == o.x && y == o.y; }
};

struct Chunk {
    int x = 0, y = 0;
    u64 digest = 0;
    i64 water = 0, ore = 0, biomass = 0;
    bool operator<(const Chunk& o) const { return ChunkCoord{x, y} < ChunkCoord{o.x, o.y}; }
};

class ChunkGen {
public:
    static constexpr int kChunkSize = 16;   // cells per chunk edge (model constant)
    static constexpr int kRegionChunks = 8; // chunks per region edge

    explicit ChunkGen(u64 seed) : seed_(seed) {}
    u64 seed() const { return seed_; }

    // Region id: floor division of chunk coords by region edge, packed.
    static int region_of(int cx, int cy) {
        int rx = floor_div_int(cx, kRegionChunks);
        int ry = floor_div_int(cy, kRegionChunks);
        // Bias to keep ids positive and stable; int32 packing in decimal.
        return (rx + 4096) * 8192 + (ry + 4096);
    }

    Chunk gen(int cx, int cy) const {
        Chunk c; c.x = cx; c.y = cy;
        // Per-chunk independent stream: no dependency on visit order.
        u64 base = mix64(seed_ ^ (static_cast<u64>(static_cast<std::uint32_t>(cx)) << 32) ^
                         static_cast<u64>(static_cast<std::uint32_t>(cy)));
        u64 s = base;
        auto next = [&s]() { s = mix64(s + 0x2545f4914f6cdd1dull); return s; };
        u64 h = next();
        i64 water = static_cast<i64>((h >> 8) % 12000);
        i64 ore = static_cast<i64>((next() >> 12) % 400);
        i64 bio = static_cast<i64>((next() >> 12) % 900);
        c.water = water; c.ore = ore; c.biomass = bio;
        std::string key = "chunk|" + u64s(seed_) + "|" + std::to_string(cx) + "|" + std::to_string(cy) +
                          "|" + i64s(water) + "|" + i64s(ore) + "|" + i64s(bio);
        c.digest = hash64(key, seed_);
        return c;
    }

    // Order-independent fold: sort by coordinate, then sequential hash with a
    // canonical salt. Verified against reversed/permuted input in tests.
    static u64 fold(std::vector<Chunk> chunks, u64 seed) {
        std::sort(chunks.begin(), chunks.end());
        std::string acc = "fold|" + u64s(seed) + "|" + std::to_string(chunks.size()) + "|";
        for (const auto& c : chunks) {
            acc += std::to_string(c.x) + "," + std::to_string(c.y) + ":" + hex64(c.digest) + ";";
        }
        return hash64(acc, seed);
    }

    // Region summary: deterministic list of chunks for a region id.
    std::vector<Chunk> gen_region(int region_id) const {
        int rx = region_id / 8192 - 4096;
        int ry = region_id % 8192 - 4096;
        std::vector<Chunk> out;
        for (int dy = 0; dy < kRegionChunks; ++dy)
            for (int dx = 0; dx < kRegionChunks; ++dx)
                out.push_back(gen(rx * kRegionChunks + dx, ry * kRegionChunks + dy));
        return out;
    }

    // Deterministic permutation of a chunk list (used for order-invariance tests).
    static std::vector<Chunk> shuffle_det(std::vector<Chunk> v, u64 salt) {
        if (v.size() < 2) return v;
        for (std::size_t i = v.size() - 1; i > 0; --i) {
            u64 r = mix64(salt + static_cast<u64>(i) * 0x9e3779b97f4a7c15ull);
            std::size_t j = static_cast<std::size_t>(r % (i + 1));
            std::swap(v[i], v[j]);
        }
        return v;
    }

private:
    u64 seed_;
};

} // namespace w7
