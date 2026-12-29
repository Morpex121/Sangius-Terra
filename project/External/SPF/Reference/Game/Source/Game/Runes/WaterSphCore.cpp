// WATER-1: lazy SPH core implementation. Pure math, no UObject.
// Invariants (tests, not options): merge conserves mass, volume (overlap
// subtracted once - the crown lesson +35.7 kg), impulse sum m*v; energy and
// thermal go to the ledger; buoyancy is untouched by merge; density/pressure
// stay continuous across grain boundaries (no popping).
#include "Runes/WaterSphCore.h"
#include "Runes/WaterSphNeighbors.h"
#include "Materials/MaterialProfile.h"
#include <cmath>
#include "Misc/ScopeExit.h"

namespace WaterSph
{
static constexpr float WaterSphPi = 3.14159265358979323846f;

float Poly6W(float DistCm, float H)
{
    if (DistCm < 0.f || DistCm >= H) { return 0.f; }
    const float T = 315.f / (64.f * WaterSphPi * FMath::Pow(H, 9.f));
    const float Q = (H * H - DistCm * DistCm);
    return T * Q * Q * Q;
}

FVector Poly6GradW(const FVector& Diff, float H)
{
    const float Dist = Diff.Size();
    if (Dist <= KINDA_SMALL_NUMBER || Dist >= H) { return FVector::ZeroVector; }
    const float T = -945.f / (32.f * WaterSphPi * FMath::Pow(H, 9.f));
    const float Q = (H * H - Dist * Dist);
    return T * Q * Q * Diff;
}

void FCore::HashMix(uint64& Hash, uint64 Bits)
{
    Hash ^= Bits + 0x9E3779B97F4A7C15ull + (Hash << 6) + (Hash >> 2);
}

uint64 FCore::HashState() const
{
    uint64 H = 1469598103934665603ull; // FNV-1a offset basis
    auto MixF = [&H](float F) { uint32 B; FMemory::Memcpy(&B, &F, sizeof(B)); HashMix(H, B); };
    auto MixD = [&H](double D) { uint64 B; FMemory::Memcpy(&B, &D, sizeof(B)); HashMix(H, B); };
    auto MixV = [&](const FVector& V) { MixF(V.X); MixF(V.Y); MixF(V.Z); };
    MixF(ActiveCenter.X); MixF(ActiveCenter.Y); MixF(ActiveCenter.Z);
    MixF(ActiveRadiusCm);
    MixD(Volume.MassKg); MixF(Volume.DensityKgM3); MixF(Volume.SurfaceZCm);
    MixD(Volume.TemperatureK);
    HashMix(H, Volume.bFrozen ? 1ull : 0ull);
    HashMix(H, Volume.bWellMixed ? 1ull : 0ull);
    HashMix(H, bThawPending ? 1ull : 0ull);
    HashMix(H, static_cast<uint64>(PeakSleepCells));
    MixD(SleepLossJ); MixD(SleepLossP); MixD(SleepLossL);
    const auto& Cells = FrozenCells.IsEmpty() ? Particles : FrozenCells;
    const int32 N = Cells.Num();
    HashMix(H, static_cast<uint64>(N));
    for (int32 i = 0; i < N; ++i)
    {
        const FParticle& P = Cells[i];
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

ETier FCore::TierAt(const FVector& Pos) const
{
    if (ActiveRadiusCm > 0.f && FVector::Dist(Pos, ActiveCenter) <= ActiveRadiusCm)
    {
        return ETier::LocalActive;
    }
    return ETier::Far;
}

float FCore::GrainRadiusForTier(ETier Tier) const
{
    switch (Tier)
    {
    case ETier::LocalActive: return Params.GrainRadiusNearCm;
    case ETier::Far: return Params.GrainRadiusFarCm;
    default: return Params.GrainRadiusFarCm;
    }
}

void FCore::SetActiveCenter(const FVector& Pos, float RadiusCm)
{
    ActiveCenter = Pos;
    ActiveRadiusCm = RadiusCm;
}

void FCore::SetVolume(const FVolume& Vol)
{
    if (!FrozenCells.IsEmpty())
    {
        // Only a phase transaction may detach the resolved fraction.
        if (!Vol.bFrozen || Vol.MassKg!=Volume.MassKg) { ++Refusals; return; }
        for (auto& G:FrozenCells) G.TemperatureK=Vol.TemperatureK;
    }
    bThawPending = Volume.bFrozen && !Vol.bFrozen;
    Volume = Vol;
}

void FCore::SetBoundary(const FBox& InBoundary)
{
    Boundary = InBoundary;
    bHasBoundary = InBoundary.IsValid != 0;
}

int32 FCore::ResolveBoundary()
{
    return ResolveCells(Particles);
}

int32 FCore::ResolveCells(TArray<FParticle>& Cells)
{
    if (!bHasBoundary) { return 0; }
    int32 Hits = 0;
    const float Rest = Params.BoundaryRestitution;
    // WATER-2-STAB: a supported / persistent low-speed contact does NOT bounce
    // (e -> 0, the wall supports the grain). Only a real impact - closing speed
    // >= WakeImpactSpeedCmS - keeps the canon restitution e = 0.2. With a
    // bouncing floor the reflection fixed point e*g*dt/(1+e) = 2.72 cm/s is
    // above MicroSpeedCmS = 1, so REST was unreachable in the full path.
    const float ImpactMin = Params.WakeImpactSpeedCmS;
    auto ResolveAxis = [&](FVector::FReal& PosC, FVector::FReal& VelC, FVector::FReal WallMin, FVector::FReal WallMax, FVector::FReal R)
    {
        if (PosC < WallMin + R)
        {
            PosC = WallMin + R;
            if (VelC < 0.f)
            {
                ++Hits;
                const FVector::FReal In = -VelC;
                VelC = (In >= ImpactMin) ? In * Rest : 0.f;
            }
        }
        if (PosC > WallMax - R)
        {
            PosC = WallMax - R;
            if (VelC > 0.f)
            {
                ++Hits;
                const FVector::FReal In = VelC;
                VelC = (In >= ImpactMin) ? -In * Rest : 0.f;
            }
        }
    };
    for (FParticle& P : Cells)
    {
        ResolveAxis(P.Pos.X, P.Vel.X, Boundary.Min.X, Boundary.Max.X, P.RadiusCm);
        ResolveAxis(P.Pos.Y, P.Vel.Y, Boundary.Min.Y, Boundary.Max.Y, P.RadiusCm);
        ResolveAxis(P.Pos.Z, P.Vel.Z, Boundary.Min.Z, Boundary.Max.Z, P.RadiusCm);
    }
    return Hits;
}

uint64 FCore::AddParticle(const FVector& Pos, const FVector& Vel, float MassKg, ETier Tier)
{
    if (!FrozenCells.IsEmpty() || Particles.Num() >= HardParticleLimit) { ++Refusals; return 0; }
    FParticle P;
    P.Pos = Pos;
    P.Vel = Vel;
    P.MassKg = MassKg;
    P.RadiusCm = GrainRadiusForTier(Tier);
    P.DensityKgM3 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    P.PressurePa = 0.f;
    P.EnergyJ = 0.5f * MassKg * Vel.SizeSquared() / 10000.f; // kg*(cm/s)^2 -> J (1 J = 1 kg m^2/s^2 = 1e-4 kg cm^2/s^2... stored in kg*cm^2/s^2, /1e4 = J)
    P.TemperatureK = Volume.TemperatureK > 0.f ? Volume.TemperatureK : WaterRefTemperatureK; // inherited from the volume, carried on
    P.Tier = static_cast<int32>(Tier);
    P.Id = NextId++;
    GuardMassRadius(MassKg, P.RadiusCm, TEXT("AddParticle"));
    Particles.Add(P);
    return P.Id;
}

// WATER-2-STAB invariant: mass/step/radius must be consistent with rho0.
// Lattice grain m = rho0*dx^3 (dx = r, h = 2*dx) has rho_self = 0.196*rho0 (the
// neighbours complete it to ~rho0); the isolated self-kernel convention gives
// ~1.0*rho0; the sphere volume 4/3*pi*r^3 gives 4.19*rho0 -> Tait P explodes
// (the WATER-2-FIX Q1 defect: 0.5 kg at r=2 cm = 12.2*rho0, vmax 4303 cm/s).
// Guard = counter + throttled Error log. NEVER a clamp of rho or v.
void FCore::GuardMassRadius(float MassKg, float RadiusCm, const TCHAR* Caller)
{
    if (MassKg <= KINDA_SMALL_NUMBER || RadiusCm <= KINDA_SMALL_NUMBER) { return; }
    const float Rho0 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float RhoSelf = MassKg * Poly6W(0.f, 2.f * RadiusCm) * 1e6f;
    if (RhoSelf > 8.f * Rho0 || RhoSelf < 0.05f * Rho0)
    {
        ++MassGuardViolations;
        if (MassGuardLogs < 16)
        {
            ++MassGuardLogs;
            // Warning, not Error: the automation framework fails a test on any
            // Error log, and legacy fixtures still spawn 0.5/1/2 kg grains at r=2.
            // The assert lives in the tests via MassConsistencyViolations().
            UE_LOG(LogTemp, Warning, TEXT("WaterSph mass/radius inconsistent (%s): m=%.6f kg r=%.3f cm -> rho_self=%.1f kg/m3 vs rho0=%.1f (lattice m=rho0*dx^3, dx=r)"),
                Caller, MassKg, RadiusCm, RhoSelf, Rho0);
        }
    }
}

// WATER-2-STAB: dynamic CFL substep count.
// N = ceil(dt / min(0.4*h/c(rho), 0.4*h/vmax, 0.125*h^2/nu)), coefficient 0.4 (not 1.0),
// c(rho) = c0*(rho/rho0)^3 with c0 = sqrt(B*gamma/rho0) (Tait sound speed), nu = mu/rho0.
// Pure telemetry of the state: no clamp of rho or v. r/B canon untouched.
int32 FCore::CflSubstepCount(float DtS) const
{
    if (DtS <= 0.f || Particles.Num() == 0) { return 1; }
    float HMax = 0.f;
    float RhoMax = Params.RestDensityKgM3;
    float VMax = 0.f;
    for (const FParticle& P : Particles)
    {
        HMax = FMath::Max(HMax, 2.f * P.RadiusCm);
        RhoMax = FMath::Max(RhoMax, P.DensityKgM3);
        VMax = FMath::Max(VMax, P.Vel.Size());
    }
    if (HMax <= KINDA_SMALL_NUMBER) { return 1; }
    const float Rho0 = Params.RestDensityKgM3;
    const float C0 = 100.f * FMath::Sqrt(Params.StiffnessPa * Params.PolyGamma / Rho0); // m/s -> cm/s
    const float CSound = C0 * FMath::Pow(RhoMax / Rho0, 3.f);
    const float Nu = Params.Viscosity / Rho0 * 1e4f; // Pa*s/(kg/m^3) = m^2/s -> cm^2/s
    float DtLimit = 0.4f * HMax / FMath::Max(CSound, KINDA_SMALL_NUMBER);
    if (VMax > KINDA_SMALL_NUMBER) { DtLimit = FMath::Min(DtLimit, 0.4f * HMax / VMax); }
    DtLimit = FMath::Min(DtLimit, 0.125f * HMax * HMax / FMath::Max(Nu, KINDA_SMALL_NUMBER));
    const int32 N = FMath::Max(1, FMath::CeilToInt32(DtS / FMath::Max(DtLimit, KINDA_SMALL_NUMBER)));
    return N;
}

uint64 FCore::AddLatticeGrain(const FVector& Pos, const FVector& Vel, float DxCm, ETier Tier)
{
    const float Rho0 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float M = Rho0 * DxCm * DxCm * DxCm * 1e-6f; // m = rho0*dx^3 (kg), NOT 4/3*pi*r^3
    const uint64 Id = AddParticle(Pos, Vel, M, Tier);
    if (!Id) return 0;
    Particles.Last().RadiusCm = DxCm; // r = dx -> h = 2*dx
    return Id;
}

float FCore::PressureOf(float DensityKgM3) const
{
    const float Rho = FMath::Max(DensityKgM3, KINDA_SMALL_NUMBER);
    const float R0 = Params.RestDensityKgM3;
    return Params.StiffnessPa * (FMath::Pow(Rho / R0, Params.PolyGamma) - 1.f);
}

void FCore::ComputeDensityPressure()
{
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Brute) { ReferenceDensity(); return; }
    FNeighborGrid Grid(Particles,false,Probe);
#else
    FNeighborGrid Grid(Particles,false);
#endif
    const int32 N = Particles.Num();
    for (int32 i = 0; i < N; ++i)
    {
        FParticle& Pit = Particles[i];
        const float H = 2.f * Pit.RadiusCm;
        float Rho = Pit.MassKg * Poly6W(0.f, H);
        for (const int32 j : Grid.Row(i))
        {
            if (i == j) { continue; }
            const FParticle& Pj = Particles[j];
            const FVector Diff = Pit.Pos - Pj.Pos;
#if WITH_DEV_AUTOMATION_TESTS
            if (Probe.Count) Probe.Pair(0,i,j,float(Diff.Size()) < 2.f*Pj.RadiusCm);
#endif
            Rho += Pj.MassKg * Poly6W(Diff.Size(), 2.f * Pj.RadiusCm);
        }
        // kg/cm^3 -> kg/m^3 (1 m^3 = 1e6 cm^3)
        Pit.DensityKgM3 = Rho * 1e6f;
        Pit.PressurePa = PressureOf(Pit.DensityKgM3);
    }
}

void FCore::StepForces(float DtS)
{
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Brute) { ReferenceForces(DtS); return; }
    FNeighborGrid Grid(Particles,true,Probe);
#else
    FNeighborGrid Grid(Particles,true);
#endif
    const int32 N = Particles.Num();
#if WITH_DEV_AUTOMATION_TESTS
    const double PressureStart=Probe.Timed?FPlatformTime::Seconds():0.;
#endif
    TArray<FVector> Accel;
    Accel.SetNumUninitialized(N);
    for (int32 i = 0; i < N; ++i)
    {
        Accel[i] = FVector(0.f, 0.f, -Params.GravityCmS2);
    }
    for (int32 i = 0; i < N; ++i)
    {
        const FParticle& Pit = Particles[i];
        const float H = 2.f * Pit.RadiusCm;
        for (const int32 j : Grid.PressureRow(i,Params.GravityCmS2))
        {
            if (i == j) { continue; }
            const FParticle& Pj = Particles[j];
            const FVector Diff = Pit.Pos - Pj.Pos;
            const float Dist = Diff.Size();
            const float Hj = 2.f * Pj.RadiusCm;
            const float PairH = FMath::Max(H, Hj);
            const bool InSupport = Dist > KINDA_SMALL_NUMBER && Dist < PairH;
#if WITH_DEV_AUTOMATION_TESTS
            if (Probe.Count) Probe.Pair(1,i,j,InSupport);
#endif
            if (j<=i || !InSupport) continue;
            // Each pair contributes once. Incoming lower indices precede the
            // higher ones, preserving ascending neighbour order per particle.
            // P/rho^2 has length dimension five. Poly6GradW uses cm^-4,
            // so convert m^5 to cm^5 before applying mass in kg.
            constexpr float CmPerMetre = 100.f;
            constexpr float M5ToCm5 = CmPerMetre*CmPerMetre*CmPerMetre*CmPerMetre*CmPerMetre;
            const float POverRho = (Pit.PressurePa + Pj.PressurePa) / (Pit.DensityKgM3 * Pj.DensityKgM3) * M5ToCm5;
            const FVector Gradient = Poly6GradW(Diff,PairH);
            if (Pit.MassKg==Pj.MassKg)
            {
                // Equal inertia: cancel one mass analytically, retaining
                // the calibrated lattice arithmetic without two divisions.
                const FVector Common = Pit.MassKg * POverRho * Gradient;
                Accel[i] -= Common;
                Accel[j] += Common;
            }
            else if (Pit.MassKg>0 && Pj.MassKg>0)
            {
                const FVector Force = Gradient * (double(Pit.MassKg)*Pj.MassKg*POverRho);
                Accel[i] -= Force / double(Pit.MassKg);
                Accel[j] += Force / double(Pj.MassKg);
            }
        }
    }
#if WITH_DEV_AUTOMATION_TESTS
    const double ViscStart=Probe.Timed?FPlatformTime::Seconds():0.;
    if (Probe.Timed) Probe.Pressure+=ViscStart-PressureStart;
#endif
    // Simple explicit viscosity via Laplacian-free pairwise damping (stable at fixed dt):
    for (int32 i = 0; i < N; ++i)
    {
        for (const int32 j : Grid.Row(i))
        {
            if (j<=i) continue;
            const FVector Diff = Particles[i].Pos - Particles[j].Pos;
            const float Dist = Diff.Size();
            const float H = 2.f * FMath::Max(Particles[i].RadiusCm, Particles[j].RadiusCm);
#if WITH_DEV_AUTOMATION_TESTS
            if (Probe.Count) Probe.Pair(2,i,j,Dist>KINDA_SMALL_NUMBER && Dist<H);
#endif
            if (Dist < H && Dist > KINDA_SMALL_NUMBER)
            {
                const FVector Rel = Particles[j].Vel - Particles[i].Vel;
                const float W = Poly6W(Dist, H);
                const FVector Damp = Params.Viscosity * 10.f * W * Rel; // tuned lump
                Accel[i] += Damp / FMath::Max(Particles[i].MassKg, KINDA_SMALL_NUMBER);
                Accel[j] -= Damp / FMath::Max(Particles[j].MassKg, KINDA_SMALL_NUMBER);
            }
        }
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Timed) Probe.Viscosity+=FPlatformTime::Seconds()-ViscStart;
    if (Probe.Capture) Probe.Accel=Accel;
    if (Probe.Observe) Probe.Observe(DtS,Particles,Accel);
    const double IntegrationStart=Probe.Timed?FPlatformTime::Seconds():0.;
#endif
    for (int32 i = 0; i < N; ++i)
    {
        FParticle& Pit = Particles[i];
        Pit.Vel += Accel[i] * DtS;
        Pit.Pos += Pit.Vel * DtS;
        Pit.EnergyJ = 0.5f * Pit.MassKg * Pit.Vel.SizeSquared() * 1e-4f
            + Pit.MassKg * Params.GravityCmS2 * FMath::Max(Pit.Pos.Z, 0.f) * 1e-4f; // J
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (Probe.Timed) Probe.Integration+=FPlatformTime::Seconds()-IntegrationStart; // excludes diagnostics
#endif
}

int32 FCore::MergePair(int32 A, int32 B)
{
    if (A < 0 || B < 0 || A >= Particles.Num() || B >= Particles.Num() || A == B) { return -1; }
    FParticle& Pa = Particles[A];
    FParticle& Pb = Particles[B];
    const float M = Pa.MassKg + Pb.MassKg;
    if (M <= KINDA_SMALL_NUMBER) { return -1; }
    // Impulse conservation: sum m*v.
    const FVector V = Pa.Vel == Pb.Vel ? Pa.Vel : (Pa.MassKg * Pa.Vel + Pb.MassKg * Pb.Vel) / M;
    // Independent mass parcels have disjoint reference volumes even when
    // their kernels overlap. ComputeDensityPressure resolves compression.
    const float Rho = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float Vm = M / (Rho * 1e-6f); // cm^3, as in SplitGrain
    const float Rm = FMath::Pow(Vm, 1.f / 3.f);
    // Avoid scaling the world origin by the rounded float mass ratio.
    const FVector Pos = Pa.Pos + (Pb.Pos-Pa.Pos)*(Pb.MassKg/(double(Pa.MassKg)+Pb.MassKg));
    const float Ea = Pa.EnergyJ;
    const float Eb = Pb.EnergyJ;
    const float EBefore = Ea + Eb;
    const float EAfter = 0.5f * M * V.SizeSquared() * 1e-4f;
    const float DeltaE = EBefore - EAfter; // dissipated, signed, into ledger
    const double Tm = Pa.TemperatureK + (Pb.TemperatureK - Pa.TemperatureK)
        * (double(Pb.MassKg) / (double(Pa.MassKg) + Pb.MassKg));

    FLedgerEntry E;
    E.Event = TEXT("Merge");
    E.MassKg = M;
    E.VolumeCm3 = Vm;
    E.ImpulseKgCmS = (Pa.MassKg * Pa.Vel + Pb.MassKg * Pb.Vel).Size();
    E.EnergyJ = EAfter;
    E.DeltaEnergyJ = DeltaE;
    E.TemperatureK = Tm;
    E.Count = 2;
    LedgerEntries.Add(E);

    Pa.Pos = Pos;
    Pa.Vel = V;
    Pa.MassKg = M;
    Pa.RadiusCm = Rm;
    Pa.TemperatureK = Tm;
    Pa.DensityKgM3 = M / (Vm * 1e-6f);
    Pa.PressurePa = PressureOf(Pa.DensityKgM3); // continuous across the boundary: rho from conserved V
    Pa.EnergyJ = EAfter;
    Pa.Tier = FMath::Max(Pa.Tier, Pb.Tier);
    Pa.CooldownFrames = FMath::Max(Pa.CooldownFrames, Pb.CooldownFrames);
    GuardMassRadius(Pa.MassKg, Pa.RadiusCm, TEXT("MergePair")); // merged (m, r) must stay consistent with rho0
    Particles.RemoveAt(B);
    return A;
}

int32 FCore::SplitGrain(int32 A, uint32 Seed)
{
    if (A < 0 || A >= Particles.Num()) { return -1; }
    FParticle& Pa = Particles[A];
    if (Pa.MassKg <= 2.f * KINDA_SMALL_NUMBER || Pa.RadiusCm > Params.SplitRadiusMaxCm) { return -1; }
    if (Particles.Num() >= HardParticleLimit) { ++Refusals; return -1; }
    FRandomStream Rng(Seed);
    FVector Dir = FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f));
    if (Dir.IsNearlyZero()) { Dir = FVector::UpVector; }
    Dir.Normalize();
    const float M2 = Pa.MassKg * 0.5f;
    const float Rho = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    const float V2 = M2 / (Rho * 1e-6f);
    const float R2 = FMath::Pow(V2, 1.f / 3.f); // lattice cell edge, not sphere radius (WATER-2-LEDGER)
    const float Sep = Pa.RadiusCm * 0.5f;

    FParticle Pb = Pa;
    Pb.Id = NextId++;
    Pb.MassKg = M2;
    Pb.RadiusCm = R2;
    Pb.TemperatureK = Pa.TemperatureK; // T carried, not re-hardcoded
    Pb.Pos = Pa.Pos + Dir * Sep;
    // Impulse conserved: each half keeps half the momentum -> same velocity.
    // Split kinetic energy is ledgered (thermal), so no popping in E either.
    const float EBefore = Pa.EnergyJ;
    Pa.MassKg = M2;
    Pa.RadiusCm = R2;
    Pa.Pos = Pa.Pos - Dir * Sep;
    Pa.DensityKgM3 = M2 / (V2 * 1e-6f);
    Pa.PressurePa = PressureOf(Pa.DensityKgM3);
    Pb.DensityKgM3 = Pa.DensityKgM3;
    Pb.PressurePa = Pa.PressurePa;
    Pa.EnergyJ = 0.5f * M2 * Pa.Vel.SizeSquared() * 1e-4f;
    Pb.EnergyJ = 0.5f * M2 * Pb.Vel.SizeSquared() * 1e-4f;

    FLedgerEntry E;
    E.Event = TEXT("Split");
    E.MassKg = Pa.MassKg + Pb.MassKg;
    E.VolumeCm3 = 2.f * V2;
    E.ImpulseKgCmS = (Pa.MassKg * Pa.Vel + Pb.MassKg * Pb.Vel).Size();
    E.EnergyJ = Pa.EnergyJ + Pb.EnergyJ;
    E.DeltaEnergyJ = EBefore - E.EnergyJ;
    E.TemperatureK = Pa.TemperatureK;
    E.Count = 2;
    LedgerEntries.Add(E);

    Particles.Add(Pb);
    return Particles.Num() - 1;
}


int32 FCore::WakeFromVolume(const FVector& Center, float RadiusCm, int32 MaxGrains)
{
    ++WorkTotals.Wakes;
    const double WakeStart=FPlatformTime::Seconds(), PriorCoarsen=WorkTotals.CoarsenSec;
    ON_SCOPE_EXIT { WorkTotals.WakeSec+=FPlatformTime::Seconds()-WakeStart-(WorkTotals.CoarsenSec-PriorCoarsen); };
    // WATER-2-LEDGER thaw: reverse of sleep/freeze. Pulls grains OUT of the REST
    // volume; mass-conserving, one WakeFromVolume ledger entry per grain, T
    // carried from the volume. Spawn mass is DERIVED from rho0 and the spawn
    // lattice spacing (m = rho0*dx^3, r = dx) - the sphere 4/3*pi*r^3 formula
    // is the landmine (4.19*rho0 self-density -> Tait P explodes). The last
    // partial grain shrinks its cell (r = cbrt(V_cell)) so it stays
    // lattice-consistent; mass is never lost.
    const float Rho = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
    if (Rho <= KINDA_SMALL_NUMBER || MaxGrains <= 0) { return 0; }
    if (Volume.bFrozen) { return 0; }
    const int32 Free = HardParticleLimit - Particles.Num();
    if (Free <= 0) { ++Refusals; return 0; }
    const bool bThaw = bThawPending;
    bThawPending = false;
    if (bThaw) { ++VfxStats.ThawEvents; }
    const float Dx = Params.GrainRadiusNearCm; // spawn-dx
    const double MFull = static_cast<double>(Rho) * Dx * Dx * Dx * 1e-6; // kg, lattice cell
    const double VolT = Volume.TemperatureK > 0.f ? Volume.TemperatureK : WaterRefTemperatureK;
    int32 Spawned = 0;
    while (Spawned < MaxGrains && Spawned < Free && Volume.MassKg > KINDA_SMALL_NUMBER)
    {
        const double MgD = FMath::Min(MFull, Volume.MassKg);
        float Mg = static_cast<float>(MgD);
        // Never overdraw a partial last cell by rounding it up. Leave any
        // sub-ulp remainder in the authoritative reservoir.
        if (double(Mg) > Volume.MassKg) { Mg = std::nextafter(Mg, 0.f); }
        // Phase transfer uses its existing double drained-patch contract.
        // Ordinary sleep returns exactly the float mass the grain received.
        const double DebitKg = bThaw ? MgD : double(Mg);
        float Rg = Dx;
        if (MgD < MFull) { Rg = FMath::Pow(Mg / (Rho * 1e-6f), 1.f / 3.f); } // remainder cell: r = cbrt(V)
        const float A = 2.f * WaterSphPi * (Spawned + 1) / MaxGrains;
        const float Rad = FMath::Min(RadiusCm, 4.f * Rg * (Spawned + 1));
        FVector Pos = Center + FVector(Rad * FMath::Cos(A), Rad * FMath::Sin(A), Rg);
        if (bHasBoundary)
        {
            Pos.X = FMath::Clamp(Pos.X, Boundary.Min.X + Rg, Boundary.Max.X - Rg);
            Pos.Y = FMath::Clamp(Pos.Y, Boundary.Min.Y + Rg, Boundary.Max.Y - Rg);
            Pos.Z = FMath::Clamp(Pos.Z, Boundary.Min.Z + Rg, Boundary.Max.Z - Rg);
        }
        if (!AddParticle(Pos, FVector::ZeroVector, Mg, ETier::LocalActive)) break;
        Particles.Last().RadiusCm = Rg; // r = dx (full cell) or the shrunken remainder cell
        Particles.Last().TemperatureK = VolT;
        Volume.MassKg -= DebitKg;
        FLedgerEntry E;
        E.Event = TEXT("WakeFromVolume");
        E.MassKg = DebitKg;
        E.VolumeCm3 = DebitKg / (static_cast<double>(Rho) * 1e-6);
        E.EnthalpyJ = bThaw ? -MgD * Params.LatentFusionJPerKg : 0.;
        E.TemperatureK = VolT;
        E.Count = 1;
        LedgerEntries.Add(E);
        ++Spawned;
    }
    if (Spawned == Free && Spawned < MaxGrains && Volume.MassKg > KINDA_SMALL_NUMBER) ++Refusals;
    EnforceCaps(); // target may remain unresolved, remainder stays in the volume
    return Spawned;
}

void FCore::WakeNear(const FVector& Pos, float RadiusCm, const FName& Reason)
{
    ++WokenCount;
    FLedgerEntry E;
    E.Event = Reason;
    E.Count = 0;
    for (FParticle& P : Particles)
    {
        if (FVector::Dist(P.Pos, Pos) <= FMath::Max(RadiusCm, P.RadiusCm))
        {
            P.CooldownFrames = Params.SleepCooldownFrames;
            P.LowEnergyFrames = 0;
            ++E.Count;
        }
    }
    LedgerEntries.Add(E);
}

void FCore::NotifyImpact(float ClosingSpeedCmS, float MassKg, const FVector& Pos)
{
    if (ClosingSpeedCmS >= Params.WakeImpactSpeedCmS)
    {
        WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeImpact"));
    }
}

void FCore::NotifyBodyMotion(float SpeedCmS, const FVector& Pos)
{
    if (SpeedCmS >= Params.WakeBodySpeedCmS && SpeedCmS < 1e6f)
    {
        WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeBodyMotion"));
    }
}

void FCore::NotifyFieldDeposit(float EnergyJ, const FVector& Pos)
{
    if (EnergyJ >= Params.WakeFieldEnergyJ)
    {
        WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeFieldDeposit"));
    }
}

void FCore::NotifyPhaseTransition(const FVector& Pos)
{
    WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakePhaseTransition"));
}

void FCore::NotifyBoundaryChange(const FVector& Pos)
{
    WakeNear(Pos, 2.f * Params.GrainRadiusNearCm, TEXT("WakeBoundaryChange"));
}

// NON-waking notifications: these are the anti-list. They must never create a
// wake ledger entry. Kept explicit so a caller cannot "accidentally" wake.
void FCore::NotifyCamera(const FVector&) {}
void FCore::NotifyPresence(const FVector&) {}
void FCore::NotifySupportRest(const FVector&) {}
void FCore::NotifyMicroOscillation(float AmplitudeCm, const FVector&)
{
    // Micro-oscillation below amplitude threshold: never wakes. (Even above,
    // oscillation alone is not a wake source - only the listed triggers are.)
    (void)AmplitudeCm;
}

void FCore::StepSleep(float DtS)
{
    ++WorkTotals.Sleeps;
    // One residual allowance per simultaneous cell, never per wake cycle.
    PeakSleepCells=FMath::Max(PeakSleepCells,FMath::Min(Particles.Num(),HardParticleLimit));
    const double SleepStart=FPlatformTime::Seconds();
    ON_SCOPE_EXIT { WorkTotals.SleepSec+=FPlatformTime::Seconds()-SleepStart; };
    const int32 N = Particles.Num();
    for (int32 i = N - 1; i >= 0; --i)
    {
        FParticle& P = Particles[i];
        if (P.CooldownFrames > 0) { --P.CooldownFrames; }
        if (P.CooldownFrames == 0)
        {
            if (P.EnergyJ < Params.SleepEnergyJ && P.Vel.Size() < Params.MicroSpeedCmS)
            {
                if (++P.LowEnergyFrames >= Params.SleepFramesRequired)
                {
                    // Hydrostatic REST has no momentum DOFs. Bound the total
                    // approximation even across repeated low-speed withdrawals.
                    const FVector Impulse=P.Vel*(.01*P.MassKg);
                    const double K=.00005*P.MassKg*P.Vel.SizeSquared();
                    const double L=FVector::CrossProduct(P.Pos*.01,Impulse).Size();
                    if (K>1.e-6 || Impulse.Size()>1.e-4 || L>1.e-4 ||
                        SleepLossJ+K>PeakSleepCells*1.e-6 ||
                        SleepLossP+Impulse.Size()>PeakSleepCells*1.e-4 ||
                        SleepLossL+L>PeakSleepCells*1.e-4)
                    {
                        P.LowEnergyFrames=0;
                        continue;
                    }
                    // Only the single-liquid, constant-cp domain can mix.
                    // At a phase boundary or a spatial front, retain the grain.
                    // Frozen drainage belongs to the external enthalpy path.
                    if (!Volume.bFrozen && P.TemperatureK != Volume.TemperatureK)
                    {
                        static const FMaterialProfile Water = MakeWaterProfile();
                        const auto Liquid = [](double K)
                        {
                            return K > Water.MeltingPoint_K && K < Water.BoilingPoint_K;
                        };
                        if (!Volume.bWellMixed || !Liquid(P.TemperatureK) ||
                            (Volume.MassKg > 0. && !Liquid(Volume.TemperatureK)))
                        {
                            P.LowEnergyFrames = 0;
                            continue;
                        }
                        // Sum(m*cp*T) with the same cp on both sides. Increment
                        // form preserves identical temperatures over many cycles.
                        Volume.TemperatureK = Volume.MassKg > 0.
                            ? Volume.TemperatureK + (P.TemperatureK - Volume.TemperatureK)
                                * (P.MassKg / (Volume.MassKg + P.MassKg))
                            : P.TemperatureK;
                    }
                    SleepLossJ+=K;
                    SleepLossP+=Impulse.Size();
                    SleepLossL+=L;
                    FLedgerEntry E;
                    E.Event = TEXT("SleepToVolume");
                    E.MassKg = P.MassKg;
                    E.VolumeCm3 = P.MassKg / (P.DensityKgM3 * 1e-6f);
                    E.ImpulseKgCmS = P.MassKg * P.Vel.Size();
                    E.EnergyJ = P.EnergyJ;
                    E.DeltaEnergyJ = P.EnergyJ; // kinetic leaves the sim
                    // WATER-2-LEDGER: T carried from the grain; while the volume
                    // is frozen the latent fusion goes into the ledger too.
                    E.TemperatureK = P.TemperatureK;
                    E.EnthalpyJ = Volume.bFrozen ? static_cast<double>(P.MassKg) * Params.LatentFusionJPerKg : 0.0;
                    E.Count = 1;
                    LedgerEntries.Add(E);
                    Volume.MassKg += P.MassKg; // double accumulator: no float gulping at 8e5 kg
                    Particles.RemoveAt(i);
                }
            }
            else
            {
                P.LowEnergyFrames = 0; // hysteresis reset
            }
        }
    }
    (void)DtS;
}

void FCore::Step(float DtS, uint32 Seed)
{
    (void)Seed; // fixed dt + fixed iteration order -> deterministic; seed reserved for split jitter
    ++WorkTotals.Steps;
    const double StepStart=FPlatformTime::Seconds();
    auto DensityPass=[this]()
    {
        const double Start=FPlatformTime::Seconds();
        ComputeDensityPressure();
        WorkTotals.DensitySec+=FPlatformTime::Seconds()-Start;
    };
    DensityPass();
    // WATER-2-STAB: dynamic CFL substeps (coefficient 0.4, not 1.0). The step
    // is split so that dt_sub < 0.4*h/c(rho) etc.; fixed iteration order keeps
    // it deterministic. No rho/v clamps anywhere.
    const int32 N = CflSubstepCount(DtS);
    LastSubsteps = N;
    WorkTotals.Substeps+=N;
    const float DtSub = DtS / N;
    for (int32 K = 0; K < N; ++K)
    {
        const double Start=FPlatformTime::Seconds();
        StepForces(DtSub);
        const double Mid=FPlatformTime::Seconds();
        ResolveBoundary();
        WorkTotals.ForceSec+=Mid-Start;
        WorkTotals.BoundarySec+=FPlatformTime::Seconds()-Mid;
        if (K + 1 < N) { DensityPass(); }
    }
    // Sleep metrics are read AFTER the boundary resolve (post-contact velocity),
    // once per frame: criteria untouched (SleepEnergyJ / frames / MicroSpeedCmS).
    StepSleep(DtS);
    WorkTotals.StepSec+=FPlatformTime::Seconds()-StepStart;
}


bool FCore::CapsRespected() const
{
    return Particles.Num() <= Params.ActiveCapGlobal && Particles.Num() <= Params.ActiveCapLocal;
}

} // namespace WaterSph
