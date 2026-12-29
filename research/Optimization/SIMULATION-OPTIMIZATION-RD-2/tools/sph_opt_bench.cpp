// SIMULATION-OPTIMIZATION-RD-2: offline CPU benchmark for WaterSph neighbor
// representations (baseline replica vs CSR/pair/Verlet prototypes).
// Compile with clang++ -std=c++17 -O2 -fno-fast-math -ffp-contract=off.
#include "sph_scenarios.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <vector>
#include <type_traits>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

using namespace SphModel;

static uint64 gNewCalls = 0, gNewBytes = 0;
void* operator new(std::size_t N)
{
    ++gNewCalls; gNewBytes += N;
    void* P = std::malloc(N ? N : 1);
    if (!P) throw std::bad_alloc();
    return P;
}
void operator delete(void* P) noexcept { std::free(P); }
void operator delete(void* P, std::size_t) noexcept { std::free(P); }
void* operator new[](std::size_t N) { return operator new(N); }
void operator delete[](void* P) noexcept { std::free(P); }
void operator delete[](void* P, std::size_t) noexcept { std::free(P); }

using Clock = std::chrono::steady_clock;
static double NowUs() { return std::chrono::duration<double, std::micro>(Clock::now().time_since_epoch()).count(); }

struct Sample { double Us; uint64 AllocCalls, AllocBytes; };

static double Percentile(std::vector<double> V, double P)
{
    if (V.empty()) return 0.0;
    std::sort(V.begin(), V.end());
    int Idx = static_cast<int>(std::ceil(P * V.size())) - 1;
    if (Idx < 0) Idx = 0;
    if (Idx >= static_cast<int>(V.size())) Idx = static_cast<int>(V.size()) - 1;
    return V[Idx];
}
static double Median(std::vector<double> V) { return Percentile(V, 0.5); }

static void PrintStats(const char* Variant, const char* Layout, int N, const std::vector<double>& Times,
    const std::vector<Sample>& Raw, const Probe& Pr, uint64 Rebuilds, uint64 Reuses, bool bParity, const char* Diff, uint64 Hash, uint64 ExtraAllocCalls, bool bFirstRow, const char* Type = "layout")
{
    (void)bFirstRow;
    std::printf("{\"type\":\"%s\",\"variant\":\"%s\",\"layout\":\"%s\",\"particles\":%d,\"samples\":%d,"
        "\"median_us\":%.3f,\"p95_us\":%.3f,\"max_us\":%.3f,\"min_us\":%.3f,"
        "\"builds\":%lld,\"fallbacks\":%lld,\"row_gathers\":%lld,\"row_sorts\":%lld,"
        "\"candidates\":%lld,\"hits\":%lld,\"distance_tests\":%lld,\"bytes\":%llu,"
        "\"rebuilds\":%llu,\"reuses\":%llu,\"parity\":%s,\"first_diff\":\"%s\",\"hash\":\"%016llx\","
        "\"alloc_calls\":%llu,\"alloc_bytes\":%llu}\n",
        Type, Variant, Layout, N, static_cast<int>(Times.size()),
        Median(Times), Percentile(Times, 0.95), *std::max_element(Times.begin(), Times.end()),
        *std::min_element(Times.begin(), Times.end()),
        (long long)Pr.Builds, (long long)Pr.Fallbacks, (long long)Pr.RowGathers, (long long)Pr.RowSorts,
        (long long)Pr.Candidates, (long long)Pr.Hits, (long long)Pr.PairDistanceTests, (unsigned long long)Pr.Bytes,
        (unsigned long long)Rebuilds, (unsigned long long)Reuses, bParity ? "true" : "false", Diff,
        (unsigned long long)Hash, (unsigned long long)ExtraAllocCalls,
        (unsigned long long)(Raw.empty() ? 0 : Raw[0].AllocBytes));
}

static void RunLayout(const char* LayoutName, int LayoutId, int N, int Samples)
{
    // Build a reference baseline and run protocol: density + forces (dt=1e-4) like LayoutCost.
    std::vector<double> Buf;
    std::vector<Sample> Raw;
    Probe ProbeB, ProbeC, ProbeV;
    uint64 HashB = 0, HashC = 0, HashV = 0;
    bool bPC = true, bPV = true;
    // Warmup (not measured) for JIT/page/caches.
    {
        BaselineCore W; FillLayout(W, N, LayoutId); W.ComputeDensityPressure(); W.StepForces(0.0001f);
    }
    for (int S = 0; S < Samples; ++S)
    {
        BaselineCore B; FillLayout(B, N, LayoutId); ProbeB.Reset(); B.Pr = &ProbeB;
        uint64 A0 = gNewCalls, B0 = gNewBytes; double T0 = NowUs();
        B.ComputeDensityPressure(); B.StepForces(0.0001f);
        double T1 = NowUs();
        Buf.push_back(T1 - T0); Raw.push_back({T1 - T0, gNewCalls - A0, gNewBytes - B0});
        HashB = HashState(B.Particles);
    }
    PrintStats("baseline", LayoutName, N, Buf, Raw, ProbeB, 0, 0, true, "-", HashB, Raw.empty() ? 0 : Raw[0].AllocCalls, true);

    Buf.clear(); Raw.clear(); ProbeC.Reset(); uint64 CAlloc = 0;
    for (int S = 0; S < Samples; ++S)
    {
        CsrCore C; C.Pr = &ProbeC; FillLayout(C, N, LayoutId);
        uint64 A0 = gNewCalls, B0 = gNewBytes; double T0 = NowUs();
        C.ComputeDensityPressure(); C.StepForces(0.0001f);
        double T1 = NowUs();
        Buf.push_back(T1 - T0); Raw.push_back({T1 - T0, gNewCalls - A0, gNewBytes - B0});
        HashC = HashState(C.Particles); CAlloc = gNewCalls - A0;
        if (HashC != HashB) { bPC = false; }
    }
    ProbeC.Builds /= std::max(1, Samples); ProbeC.Candidates /= std::max(1, Samples); ProbeC.Hits /= std::max(1, Samples);
    ProbeC.RowGathers /= std::max(1, Samples); ProbeC.RowSorts /= std::max(1, Samples); ProbeC.PairDistanceTests /= std::max(1, Samples);
    // Parity against a fresh baseline run on same deterministic layout.
    PrintStats("csr_pair_symmetric", LayoutName, N, Buf, Raw, ProbeC, 1, 0, bPC, bPC ? "-" : "hash", HashC, CAlloc, false);

    Buf.clear(); Raw.clear(); ProbeV.Reset(); uint64 VAlloc = 0;
    for (int S = 0; S < Samples; ++S)
    {
        VerletCore V; V.Pr = &ProbeV; V.SkinFactor = 0.25; FillLayout(V, N, LayoutId);
        uint64 A0 = gNewCalls, B0 = gNewBytes; double T0 = NowUs();
        V.ComputeDensityPressure(); V.StepForces(0.0001f);
        double T1 = NowUs();
        Buf.push_back(T1 - T0); Raw.push_back({T1 - T0, gNewCalls - A0, gNewBytes - B0});
        HashV = HashState(V.Particles); VAlloc = gNewCalls - A0;
        if (HashV != HashB) { bPV = false; }
    }
    ProbeV.Builds /= std::max(1, Samples); ProbeV.Candidates /= std::max(1, Samples); ProbeV.Hits /= std::max(1, Samples);
    ProbeV.RowGathers /= std::max(1, Samples); ProbeV.RowSorts /= std::max(1, Samples); ProbeV.PairDistanceTests /= std::max(1, Samples);
    PrintStats("verlet_skin_0.25", LayoutName, N, Buf, Raw, ProbeV, 1, 0, bPV, bPV ? "-" : "hash", HashV, VAlloc, false);
}

struct DynSpecV2 { const char* Name; int N; double Amp; double Gravity; int Frames; int Samples; float Stiffness; };

template <class Core>
static void RunDynamicVariant(const char* Variant, const DynSpecV2& Spec, const BaselineCore& Base, uint64 HashB, double SkinFactor = 0.0)
{
    std::vector<double> T; std::vector<Sample> R;
    bool bParity = true; int Diff = -1; uint64 Hash = 0;
    for (int S = 0; S < Spec.Samples; ++S)
    {
        Core Run; CopyParticles(Base.Particles, Run); Run.P = Base.P; Run.Boundary = Base.Boundary; Run.bHasBoundary = true;
        if constexpr (std::is_same_v<Core, VerletCore>) { Run.SkinFactor = SkinFactor; }
        uint64 A0 = gNewCalls, B0 = gNewBytes; double T0 = NowUs();
        for (int F = 0; F < Spec.Frames; ++F) Run.Step(1.f / 60.f);
        double T1 = NowUs();
        T.push_back(T1 - T0); R.push_back({T1 - T0, gNewCalls - A0, gNewBytes - B0});
        Hash = HashState(Run.Particles);
        if (S == 0 && Hash != HashB) { bParity = false; Diff = Spec.Frames; }
    }
    Core Cnt; CopyParticles(Base.Particles, Cnt); Cnt.P = Base.P; Cnt.Boundary = Base.Boundary; Cnt.bHasBoundary = true;
    if constexpr (std::is_same_v<Core, VerletCore>) { Cnt.SkinFactor = SkinFactor; }
    Probe Pr; Pr.Reset(); Cnt.Pr = &Pr;
    for (int F = 0; F < Spec.Frames; ++F) Cnt.Step(1.f / 60.f);
    uint64 Rebuilds = 0, Reuses = 0, DriftRejects = 0, RadiusRejects = 0; size_t Pairs = 0; double BuiltSkin = 0.0;
    if constexpr (std::is_same_v<Core, VerletCore>)
    {
        Rebuilds = Cnt.Rebuilds; Reuses = Cnt.Reuses; DriftRejects = Cnt.DriftRejects;
        RadiusRejects = Cnt.RadiusRejects; Pairs = Cnt.Pairs.size(); BuiltSkin = Cnt.BuiltSkin;
    }
    std::printf("{\"type\":\"dynamic\",\"variant\":\"%s\",\"layout\":\"%s\",\"particles\":%d,\"samples\":%d,"
        "\"median_us\":%.3f,\"p95_us\":%.3f,\"max_us\":%.3f,\"min_us\":%.3f,"
        "\"frames\":%d,\"last_substeps\":%lld,\"rebuilds\":%llu,\"reuses\":%llu,\"drift_rejects\":%llu,\"radius_rejects\":%llu,"
        "\"pairs\":%zu,\"built_skin_cm\":%.4f,\"builds\":%lld,\"candidates\":%lld,\"hits\":%lld,"
        "\"parity\":%s,\"first_diff\":\"%d\",\"hash\":\"%016llx\",\"alloc_calls\":%llu,\"alloc_bytes\":%llu}\n",
        Variant, Spec.Name, Spec.N, static_cast<int>(T.size()),
        Median(T), Percentile(T, 0.95), *std::max_element(T.begin(), T.end()), *std::min_element(T.begin(), T.end()),
        Spec.Frames, (long long)Cnt.LastSubsteps, (unsigned long long)Rebuilds, (unsigned long long)Reuses,
        (unsigned long long)DriftRejects, (unsigned long long)RadiusRejects, Pairs, BuiltSkin,
        (long long)Pr.Builds, (long long)Pr.Candidates, (long long)Pr.Hits,
        bParity ? "true" : "false", Diff, (unsigned long long)Hash,
        (unsigned long long)R[0].AllocCalls, (unsigned long long)R[0].AllocBytes);
}

static void RunDynamicV2(const DynSpecV2& Spec)
{
    BaselineCore Base; FillDynamic(Base, Spec.N, Spec.Amp, Spec.Gravity, 7, Spec.Stiffness);
    std::vector<double> Buf; std::vector<Sample> Raw; Probe PB; PB.Reset();
    uint64 HashB = 0;
    for (int S = 0; S < Spec.Samples; ++S)
    {
        BaselineCore B; CopyParticles(Base.Particles, B); B.P = Base.P; B.Boundary = Base.Boundary; B.bHasBoundary = true;
        uint64 A0 = gNewCalls, B0 = gNewBytes; double T0 = NowUs();
        for (int F = 0; F < Spec.Frames; ++F) B.Step(1.f / 60.f);
        double T1 = NowUs();
        Buf.push_back(T1 - T0); Raw.push_back({T1 - T0, gNewCalls - A0, gNewBytes - B0});
        HashB = HashState(B.Particles);
    }
    // Fresh instrumented baseline for operation counters.
    BaselineCore Cnt; CopyParticles(Base.Particles, Cnt); Cnt.P = Base.P; Cnt.Boundary = Base.Boundary; Cnt.bHasBoundary = true; Cnt.Pr = &PB;
    for (int F = 0; F < Spec.Frames; ++F) Cnt.Step(1.f / 60.f);
    std::printf("{\"type\":\"dynamic\",\"variant\":\"baseline\",\"layout\":\"%s\",\"particles\":%d,\"samples\":%d,"
        "\"median_us\":%.3f,\"p95_us\":%.3f,\"max_us\":%.3f,\"min_us\":%.3f,"
        "\"frames\":%d,\"last_substeps\":%lld,\"rebuilds\":0,\"reuses\":0,\"drift_rejects\":0,\"radius_rejects\":0,"
        "\"pairs\":0,\"built_skin_cm\":0.0,\"builds\":%lld,\"candidates\":%lld,\"hits\":%lld,"
        "\"parity\":true,\"first_diff\":\"-1\",\"hash\":\"%016llx\",\"alloc_calls\":%llu,\"alloc_bytes\":%llu}\n",
        Spec.Name, Spec.N, static_cast<int>(Buf.size()),
        Median(Buf), Percentile(Buf, 0.95), *std::max_element(Buf.begin(), Buf.end()), *std::min_element(Buf.begin(), Buf.end()),
        Spec.Frames, (long long)Cnt.LastSubsteps, (long long)PB.Builds, (long long)PB.Candidates, (long long)PB.Hits,
        (unsigned long long)HashB, (unsigned long long)Raw[0].AllocCalls, (unsigned long long)Raw[0].AllocBytes);
    RunDynamicVariant<CsrCore>("csr_pair_symmetric", Spec, Base, HashB, 0.0);
    RunDynamicVariant<VerletCore>("verlet_skin_0.10", Spec, Base, HashB, 0.10);
    RunDynamicVariant<VerletCore>("verlet_skin_0.25", Spec, Base, HashB, 0.25);
    RunDynamicVariant<VerletCore>("verlet_skin_0.50", Spec, Base, HashB, 0.50);
}

static void GoldenBruteCheck()
{
    // Validate the extracted baseline replica against the all-pairs reference.
    BaselineCore G; FillLayout(G, 64, 2);
    for (auto& Q : G.Particles) Q.Vel = Vec3(std::sin(Q.Id * 0.7) * 20.0, 0.0, std::cos(Q.Id * 0.3) * 10.0);
    BaselineCore R = G;
    G.ComputeDensityPressure(); R.ReferenceDensity();
    int DensDiff = FirstStateDiff(G.Particles, R.Particles);
    BaselineCore G2 = G; BaselineCore R2 = R;
    // Force check after both have identical density/pressure.
    for (auto& Q : R2.Particles) { Q.DensityKgM3 = G2.Particles[&Q - R2.Particles.data()].DensityKgM3; Q.PressurePa = G2.Particles[&Q - R2.Particles.data()].PressurePa; }
    G2.StepForces(1e-4f); R2.ReferenceForces(1e-4f);
    int ForceDiff = FirstStateDiff(G2.Particles, R2.Particles);
    std::printf("{\"type\":\"golden\",\"density_fields_bitwise\":%s,\"forces_fields_bitwise\":%s,\"density_diff_index\":%d,\"force_diff_index\":%d}\n",
        DensDiff == -1 ? "true" : "false", ForceDiff == -1 ? "true" : "false", DensDiff, ForceDiff);
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    GoldenBruteCheck();
    struct L { const char* Name; int Id; int N; int Samples; };
    const L Layouts[] = {
        {"uniform",0,128,15},{"cluster",1,128,15},{"variable",2,128,15},{"dense",3,128,15},
        {"uniform",0,512,11},{"cluster",1,512,11},{"variable",2,512,11},{"dense",3,512,11},
        {"uniform",0,2048,5},{"uniform",0,4096,3}
    };
    for (const L& X : Layouts) RunLayout(X.Name, X.Id, X.N, X.Samples);
    const DynSpecV2 Dyns[] = {
        {"kin_slow_N128",128,5.0,0.0,10,15,0.f},
        {"kin_fast_N128",128,80.0,0.0,10,11,0.f},
        {"kin_slow_N512",512,5.0,0.0,8,7,0.f},
        {"kin_fast_N512",512,80.0,0.0,8,5,0.f},
        {"kin_slow_N2048",2048,5.0,0.0,3,3,0.f},
        {"kin_fast_N2048",2048,80.0,0.0,3,3,0.f},
        {"pressure_N128",128,5.0,0.0,10,7,2000.f},
        {"pressure_N512",512,5.0,0.0,8,3,2000.f},
        {"pressure_N2048",2048,5.0,0.0,3,2,2000.f}
    };
    for (const DynSpecV2& D : Dyns) RunDynamicV2(D);
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX Mem; Mem.cb = sizeof(Mem);
    unsigned long long Peak = 0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&Mem, sizeof(Mem)))
        Peak = (unsigned long long)Mem.PeakWorkingSetSize;
    std::printf("{\"type\":\"meta\",\"benchmark\":\"SIMULATION-OPTIMIZATION-RD-2-water-sph-neighbor\",\"timer\":\"steady_clock\",\"unit\":\"us\","
        "\"process_peak_working_set_bytes\":%llu,\"base_sha\":\"edf378e7\","
        "\"cpu\":\"Intel Core i5-10200H @ 2.40GHz (4C/8T)\",\"memory_gb\":31.83,"
        "\"gpu\":\"RTX 3060 Laptop 6GB (NOT_RUN)\",\"ue_ubt_run\":false}\n", Peak);
#endif
    return 0;
}
