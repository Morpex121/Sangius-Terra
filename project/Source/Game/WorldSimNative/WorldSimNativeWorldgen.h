// WORLD-SIMULATION-NATIVE-1: deterministic seed+coordinate world generation.
// Port of WORLD-SIMULATION-RD-1 prototype/worldsim/worldgen.py (offline core).
// Pure functions of (seed, world x, world y); no global RNG, no world mutation.
#pragma once

#include "WorldSimNative/WorldSimNativeJson.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace WorldSimNative
{
    struct FWsWorldgenConfig
    {
        int32_t Seed = 1337;
        double DiameterM = 1024.0;
        double ChunkM = 32.0;
        double RadiusM = 512.0;
        int32_t GridN = 32;
        int32_t HeightOctaves = 3;
        double HeightAmplitudeM = 600.0;
    };

    FWsWorldgenConfig WsWorldgenDefaultConfig();

    struct FWsResourceField
    {
        double Fertility=0., Ore=0., Wood=0.;
        uint64_t Key=0;
    };
    FWsResourceField WsResourcesAt(int32_t Seed,int32_t Ix,int32_t Iy);
    bool WsSettlementCandidate(int32_t Seed,int32_t Ix,int32_t Iy);
    FWsJson WsSettlementAt(int32_t Seed,int32_t Ix,int32_t Iy,double H,const std::string& Biome,uint64_t ResHash);

    double WsWorldgenHashRand01(const std::string& SaltPrefix);
    double WsWorldgenHeightAtM(double XM, double YM, int32_t Seed);
    double WsWorldgenMoistureAtM(double XM, double YM, int32_t Seed);
    std::string WsWorldgenBiome(double HeightM, double Moisture);

    bool WsWorldgenInDisc(int32_t Ix, int32_t Iy);
    std::vector<std::pair<int32_t, int32_t>> WsWorldgenAllDiscCoords();

    std::string WsWorldgenStableId(const std::string& Prefix, const std::string& Namespace, const FWsJson& KeyObj);

    struct FWsWorldgenResult
    {
        FWsJson State;
        std::string StateHash;
        int32_t Chunks = 0;
        int32_t Settlements = 0;
        int32_t HistoryEvents = 0;
        bool bOk = false;
        std::string Error;
    };

    // ChunkOrder == nullptr means canonical coordinate order. Any non-null order
    // must be an exact permutation of WsWorldgenAllDiscCoords(); otherwise bOk=false.
    FWsWorldgenResult WsWorldgenGenerate(int32_t Seed,
        const std::vector<std::pair<int32_t, int32_t>>* ChunkOrder = nullptr);

    struct FWsWorldgenSampleResult
    {
        FWsJson Document;
        std::string Hash;
        int32_t PointCount = 0;
        bool bOk = false;
        std::string Error;
    };

    FWsWorldgenSampleResult WsWorldgenSampleHeightPoints(int32_t Seed, double ResolutionM);
}
