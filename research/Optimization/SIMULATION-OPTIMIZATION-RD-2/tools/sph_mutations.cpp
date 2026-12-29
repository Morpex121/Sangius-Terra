// SIMULATION-OPTIMIZATION-RD-2: mutation tests for neighbor-optimization contracts.
// Each mutation alters one key contract (pair set, order, kernel radius,
// skin/invalidation) and must be detected as a bitwise divergence from baseline.
#include "sph_scenarios.hpp"
#include <cstdio>
#include <type_traits>
using namespace SphModel;

static void PrintResult(const char* Name, const char* Core, bool bIsControl, bool bDetected, int DiffFrame, int DiffIndex, uint64 GoodHash, uint64 MutHash, bool bControlPass)
{
    std::printf("{\"type\":\"mutation\",\"name\":\"%s\",\"core\":\"%s\",\"is_control\":%s,"
        "\"detected\":%s,\"first_diff_frame\":%d,\"first_diff_index\":%d,"
        "\"control_pass\":%s,\"baseline_hash\":\"%016llx\",\"mutant_hash\":\"%016llx\"}\n",
        Name, Core, bIsControl ? "true" : "false", bDetected ? "true" : "false", DiffFrame, DiffIndex,
        bControlPass ? "true" : "false", (unsigned long long)GoodHash, (unsigned long long)MutHash);
}

template <class A, class B>
static bool CompareRun(A& Ref, B& Mut, int Frames, int& DiffFrame, int& DiffIndex)
{
    for (int F = 0; F < Frames; ++F)
    {
        Ref.Step(1.f / 60.f);
        Mut.Step(1.f / 60.f);
        const int D = FirstStateDiff(Ref.Particles, Mut.Particles);
        if (D != -1) { DiffFrame = F; DiffIndex = D; return false; }
    }
    DiffFrame = -1; DiffIndex = -1;
    return HashState(Ref.Particles) == HashState(Mut.Particles);
}

// Two grains approaching head-on at fixed speed. d/v chosen so per-substep
// drift is below the skin/2 invalidation threshold while the support changes.
static BaselineCore MakeApproach(double DistanceCm, double SpeedCmS)
{
    BaselineCore C;
    C.P.GravityCmS2 = 0.f; C.P.StiffnessPa = 0.f; C.P.RestDensityKgM3 = 1000.f;
    C.AddLatticeGrain(Vec3(-0.5 * DistanceCm, 0, 0), Vec3(SpeedCmS, 0, 0), 2.f);
    C.AddLatticeGrain(Vec3(0.5 * DistanceCm, 0, 0), Vec3(-SpeedCmS, 0, 0), 2.f);
    Box B; B.Valid = true; B.Min = Vec3(-500, -500, -500); B.Max = Vec3(500, 500, 500);
    C.SetBoundary(B);
    return C;
}
static BaselineCore MakeRadiusChange()
{
    BaselineCore C;
    C.P.GravityCmS2 = 0.f; C.P.StiffnessPa = 0.f; C.P.RestDensityKgM3 = 1000.f;
    C.AddLatticeGrain(Vec3(-5.0, 0, 0), Vec3(0, 0, 0), 2.f);
    C.AddLatticeGrain(Vec3(5.0, 0, 0), Vec3(0, 0, 0), 2.f);
    Box B; B.Valid = true; B.Min = Vec3(-500, -500, -500); B.Max = Vec3(500, 500, 500);
    C.SetBoundary(B);
    return C;
}
static BaselineCore MakeVariableBase()
{
    BaselineCore C;
    FillDynamic(C, 128, 20.0, 0.0, 7, 2000.f);
    for (size_t I = 0; I < C.Particles.size(); ++I)
        if ((I % 7) == 0) C.Particles[I].RadiusCm = 4.f;
    return C;
}

template <class Core>
static void Load(Core& Dst, const BaselineCore& Src)
{
    CopyParticles(Src.Particles, Dst);
    Dst.P = Src.P; Dst.Boundary = Src.Boundary; Dst.bHasBoundary = Src.bHasBoundary;
}

template <class Core>
static void RunSimpleMutation(const char* Name, const BaselineCore& Base, uint32 Mut, int Frames, double SkinFactor)
{
    BaselineCore Ref; Load(Ref, Base);
    // good and mutant runs use the same optimized core type.
    Core GoodOpt; Load(GoodOpt, Base);
    if constexpr (std::is_same_v<Core, VerletCore>) { GoodOpt.SkinFactor = SkinFactor; }
    Core MutOpt; Load(MutOpt, Base);
    if constexpr (std::is_same_v<Core, VerletCore>) { MutOpt.SkinFactor = SkinFactor; }
    MutOpt.Mut = Mut;
    int MdF = -1, MdI = -1;
    bool bControlOk = true;
    for (int F = 0; F < Frames; ++F)
    {
        Ref.Step(1.f / 60.f); GoodOpt.Step(1.f / 60.f);
        if (bControlOk && FirstStateDiff(Ref.Particles, GoodOpt.Particles) != -1) { bControlOk = false; }
    }
    BaselineCore Ref2; Load(Ref2, Base);
    bool bDetected = !CompareRun(Ref2, MutOpt, Frames, MdF, MdI);
    const char* CoreName = std::is_same_v<Core, VerletCore> ? "VerletCore" : "CsrCore";
    PrintResult(Name, CoreName, false, bDetected, MdF, MdI, HashState(GoodOpt.Particles), HashState(MutOpt.Particles), bControlOk);
}

static void RunApproachMutation(const char* Name, const char* CoreName, double DistanceCm, double SpeedCmS,
    double SkinFactor, uint32 Mut, bool bVerlet, int Frames)
{
    BaselineCore Base = MakeApproach(DistanceCm, SpeedCmS);
    BaselineCore Ref; Load(Ref, Base);
    BaselineCore Ref2; Load(Ref2, Base);
    int MdF = -1, MdI = -1; bool bDetected = false, bControlOk = true;
    uint64 GoodHash = 0, MutHash = 0;
    if (bVerlet)
    {
        VerletCore Good; Load(Good, Base); Good.SkinFactor = SkinFactor;
        VerletCore M; Load(M, Base); M.SkinFactor = SkinFactor; M.Mut = Mut;
        for (int F = 0; F < Frames; ++F)
        {
            Good.Step(1.f / 60.f); Ref.Step(1.f / 60.f);
            if (FirstStateDiff(Ref.Particles, Good.Particles) != -1) bControlOk = false;
            M.Step(1.f / 60.f); Ref2.Step(1.f / 60.f);
            if (!bDetected)
            {
                const int D = FirstStateDiff(Ref2.Particles, M.Particles);
                if (D != -1 || HashState(Ref2.Particles) != HashState(M.Particles))
                { bDetected = true; MdF = F; MdI = D; }
            }
        }
        GoodHash = HashState(Good.Particles); MutHash = HashState(M.Particles);
    }
    PrintResult(Name, CoreName, false, bDetected, MdF, MdI, GoodHash, MutHash, bControlOk);
}

static void RunRadiusChangeMutation()
{
    BaselineCore Base = MakeRadiusChange();
    BaselineCore Ref; Load(Ref, Base);
    VerletCore Good; Load(Good, Base); Good.SkinFactor = 0.25;
    VerletCore M; Load(M, Base); M.SkinFactor = 0.25; M.Mut = MutNoRadiusCheck;
    bool bControlOk = true;
    for (int F = 0; F < 2; ++F)
    {
        Ref.Step(1.f / 60.f); Good.Step(1.f / 60.f);
        if (FirstStateDiff(Ref.Particles, Good.Particles) != -1) bControlOk = false;
    }
    // Radius changes on both sides; only a radius-aware cache must rebuild.
    Ref.Particles[1].RadiusCm = 8.f;
    Good.Particles[1].RadiusCm = 8.f;
    M.Particles[1].RadiusCm = 8.f;
    BaselineCore Ref2; Load(Ref2, Base);
    VerletCore M2; Load(M2, Base); M2.SkinFactor = 0.25; M2.Mut = MutNoRadiusCheck;
    for (int F = 0; F < 2; ++F) { Ref2.Step(1.f / 60.f); M2.Step(1.f / 60.f); }
    Ref2.Particles[1].RadiusCm = 8.f; M2.Particles[1].RadiusCm = 8.f;
    Ref.Step(1.f / 60.f); Good.Step(1.f / 60.f);
    if (FirstStateDiff(Ref.Particles, Good.Particles) != -1) bControlOk = false;
    Ref2.Step(1.f / 60.f); M2.Step(1.f / 60.f);
    int DiffIndex = FirstStateDiff(Ref2.Particles, M2.Particles);
    bool bDetected = DiffIndex != -1 || HashState(Ref2.Particles) != HashState(M2.Particles);
    PrintResult("radius_change_ignored", "VerletCore", false, bDetected, bDetected ? 2 : -1, DiffIndex,
        HashState(Good.Particles), HashState(M2.Particles), bControlOk);
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const BaselineCore Variable = MakeVariableBase();
    // Contract mutants: pair set, ordering, kernel radius, density self term, signs.
    RunSimpleMutation<CsrCore>("drop_every_17th_pair", Variable, MutDropPair, 2, 0.0);
    RunSimpleMutation<CsrCore>("duplicate_density_pair", Variable, MutDuplicatePair, 2, 0.0);
    RunSimpleMutation<CsrCore>("wrong_kernel_H", Variable, MutWrongKernelH, 2, 0.0);
    RunSimpleMutation<CsrCore>("reverse_pair_order", Variable, MutReversePairOrder, 2, 0.0);
    RunSimpleMutation<CsrCore>("swapped_force_sign", Variable, MutSwapAccelSign, 2, 0.0);
    RunSimpleMutation<CsrCore>("omit_self_density", Variable, MutSkipSelfDensity, 2, 0.0);
    RunSimpleMutation<VerletCore>("verlet_drop_pair", Variable, MutDropPair, 2, 0.25);
    RunSimpleMutation<VerletCore>("verlet_duplicate_pair", Variable, MutDuplicatePair, 2, 0.25);
    RunSimpleMutation<VerletCore>("verlet_wrong_kernel_H", Variable, MutWrongKernelH, 2, 0.25);
    RunSimpleMutation<VerletCore>("verlet_reverse_order", Variable, MutReversePairOrder, 2, 0.25);
    RunSimpleMutation<VerletCore>("verlet_omit_self_density", Variable, MutSkipSelfDensity, 2, 0.25);
    // Negative controls: unmutated optimized cores must stay bitwise exact.
    {
        BaselineCore R1; Load(R1, Variable);
        CsrCore C1; Load(C1, Variable);
        int DF = -1, DI = -1;
        bool bCOk = CompareRun(R1, C1, 4, DF, DI);
        PrintResult("control_csr_unmutated", "CsrCore", true, false, DF, DI, HashState(R1.Particles), HashState(C1.Particles), bCOk);
        BaselineCore R2; Load(R2, Variable);
        VerletCore V2; Load(V2, Variable); V2.SkinFactor = 0.25;
        bool bVOk = CompareRun(R2, V2, 4, DF, DI);
        PrintResult("control_verlet_unmutated", "VerletCore", true, false, DF, DI, HashState(R2.Particles), HashState(V2.Particles), bVOk);
    }
    // Skin / invalidation mutants use drift scenes designed for each contract.
    RunApproachMutation("too_small_skin_misses_new_support", "VerletCore", 4.05, 10.0, 0.25, MutTooSmallSkin, true, 2);
    RunApproachMutation("no_displacement_invalidation", "VerletCore", 6.0, 100.0, 0.25, MutNoDisplacementCheck, true, 2);
    RunRadiusChangeMutation();
    return 0;
}
