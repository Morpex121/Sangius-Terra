// SIMULATION-OPTIMIZATION-RD-2: standalone extraction of the WaterSph math
// used by the neighbor-list benchmark. NOT production code.
// Mirrors Game/Source/Game/Runes/WaterSphCore.h/.cpp and WaterSphNeighbors.h
// at base SHA edf378e7; FVector = TVector<double> (UE5 LWC default).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>
#include <limits>

namespace SphModel
{
using int32 = int32_t;
using uint32 = uint32_t;
using int64 = int64_t;
using uint64 = uint64_t;
static constexpr float KINDA_SMALL_NUMBER = 1.e-4f;
static constexpr float WaterSphPi = 3.14159265358979323846f;

struct Vec3
{
    double X = 0.0, Y = 0.0, Z = 0.0;
    Vec3() = default;
    Vec3(double InX, double InY, double InZ) : X(InX), Y(InY), Z(InZ) {}
    Vec3 operator+(const Vec3& O) const { return Vec3(X + O.X, Y + O.Y, Z + O.Z); }
    Vec3 operator-(const Vec3& O) const { return Vec3(X - O.X, Y - O.Y, Z - O.Z); }
    Vec3 operator-() const { return Vec3(-X, -Y, -Z); }
    Vec3& operator+=(const Vec3& O) { X += O.X; Y += O.Y; Z += O.Z; return *this; }
    Vec3& operator-=(const Vec3& O) { X -= O.X; Y -= O.Y; Z -= O.Z; return *this; }
    Vec3 operator*(double S) const { return Vec3(X * S, Y * S, Z * S); }
    Vec3 operator/(double S) const { return Vec3(X / S, Y / S, Z / S); }
    Vec3& operator*=(double S) { X *= S; Y *= S; Z *= S; return *this; }
    double SizeSquared() const { return X * X + Y * Y + Z * Z; }
    double Size() const { return std::sqrt(SizeSquared()); }
    double GetAbsMax() const
    {
        double M = std::fabs(X);
        if (std::fabs(Y) > M) M = std::fabs(Y);
        if (std::fabs(Z) > M) M = std::fabs(Z);
        return M;
    }
    bool ContainsNaN() const { return std::isnan(X) || std::isnan(Y) || std::isnan(Z); }
    bool operator==(const Vec3& O) const { return X == O.X && Y == O.Y && Z == O.Z; }
    bool operator!=(const Vec3& O) const { return !(*this == O); }
};
inline Vec3 operator*(double S, const Vec3& V) { return Vec3(S * V.X, S * V.Y, S * V.Z); }

struct Particle
{
    Vec3 Pos, Vel;
    float MassKg = 0.f;
    float RadiusCm = 0.f;
    float DensityKgM3 = 1000.f;
    float PressurePa = 0.f;
    float EnergyJ = 0.f;
    double TemperatureK = 293.15;
    int32 Tier = 1;
    int32 LowEnergyFrames = 0;
    int32 CooldownFrames = 0;
    uint64 Id = 0;
    int32 RegionId = 0;
};

struct Params
{
    float RestDensityKgM3 = 1000.f;
    float StiffnessPa = 2000.f;
    float PolyGamma = 7.f;
    float Viscosity = 0.018f;
    float GravityCmS2 = 980.f;
    float FixedDtS = 1.f / 60.f;
    float GrainRadiusNearCm = 2.f;
    float GrainRadiusFarCm = 8.f;
    int32 ActiveCapGlobal = 4096;
    int32 ActiveCapLocal = 512;
    float WakeImpactSpeedCmS = 100.f;
    float BoundaryRestitution = 0.2f;
};

struct Box
{
    Vec3 Min = Vec3(0, 0, 0), Max = Vec3(0, 0, 0);
    bool Valid = false;
};

inline float Poly6W(float DistCm, float H)
{
    if (DistCm < 0.f || DistCm >= H) { return 0.f; }
    const float T = 315.f / (64.f * WaterSphPi * std::pow(H, 9.f));
    const float Q = (H * H - DistCm * DistCm);
    return T * Q * Q * Q;
}

inline Vec3 Poly6GradW(const Vec3& Diff, float H)
{
    const float Dist = static_cast<float>(Diff.Size());
    if (Dist <= KINDA_SMALL_NUMBER || Dist >= H) { return Vec3(); }
    const float T = -945.f / (32.f * WaterSphPi * std::pow(H, 9.f));
    const float Q = (H * H - Dist * Dist);
    return Diff * static_cast<double>(T * Q * Q);
}

inline float PressureOf(float DensityKgM3, const Params& P)
{
    const float Rho = std::fmax(DensityKgM3, KINDA_SMALL_NUMBER);
    return P.StiffnessPa * (std::pow(Rho / P.RestDensityKgM3, P.PolyGamma) - 1.f);
}

inline void HashMix(uint64& Hash, uint64 Bits)
{
    Hash ^= Bits + 0x9E3779B97F4A7C15ull + (Hash << 6) + (Hash >> 2);
}

inline uint64 HashState(const std::vector<Particle>& Cells)
{
    uint64 H = 1469598103934665603ull;
    auto MixF = [&H](float F) { uint32 B; std::memcpy(&B, &F, sizeof(B)); HashMix(H, B); };
    auto MixD = [&H](double D) { uint64 B; std::memcpy(&B, &D, sizeof(B)); HashMix(H, B); };
    auto MixV = [&](const Vec3& V) { MixF(static_cast<float>(V.X)); MixF(static_cast<float>(V.Y)); MixF(static_cast<float>(V.Z)); };
    HashMix(H, static_cast<uint64>(Cells.size()));
    for (const auto& P : Cells)
    {
        HashMix(H, P.Id);
        HashMix(H, static_cast<uint64>(P.RegionId));
        MixV(P.Pos); MixV(P.Vel);
        MixF(P.MassKg); MixF(P.RadiusCm); MixF(P.DensityKgM3);
        MixF(P.PressurePa); MixF(P.EnergyJ); MixD(P.TemperatureK);
        HashMix(H, static_cast<uint64>(P.Tier));
        HashMix(H, static_cast<uint64>(P.LowEnergyFrames));
        HashMix(H, static_cast<uint64>(P.CooldownFrames));
    }
    return H;
}

// Exact bitwise state comparator (all simulation fields). Returns first diff or -1.
inline int FirstStateDiff(const std::vector<Particle>& A, const std::vector<Particle>& B)
{
    if (A.size() != B.size()) return -2;
    for (size_t i = 0; i < A.size(); ++i)
    {
        const auto& P = A[i]; const auto& Q = B[i];
        auto Beat = [](const void* X, const void* Y, size_t N) { return std::memcmp(X, Y, N) != 0; };
        if (P.Pos != Q.Pos || P.Vel != Q.Vel) return static_cast<int>(i);
        if (Beat(&P.DensityKgM3, &Q.DensityKgM3, 4) || Beat(&P.PressurePa, &Q.PressurePa, 4) ||
            Beat(&P.EnergyJ, &Q.EnergyJ, 4)) return static_cast<int>(i);
    }
    return -1;
}

struct Probe
{
    int64 Builds = 0, Fallbacks = 0, Candidates = 0, Hits = 0;
    int64 RowGathers = 0, RowSorts = 0, PairDistanceTests = 0;
    uint64 Bytes = 0;
    void Reset() { Builds = Fallbacks = Candidates = Hits = RowGathers = RowSorts = PairDistanceTests = 0; Bytes = 0; }
};

// Allocation counters (global new/delete overrides live in the bench .cpp).
struct AllocCounters { uint64 Calls = 0, Bytes = 0; };
inline AllocCounters& Allocs() { static AllocCounters C; return C; }
}
