// WATER-1: lazy SPH core for water. Pure math, NO UObject, no AActor per drop.
// Canon (owner): water = lazy SPH, grain size follows visibility/budget,
// merge conserves the ledger. Tiers: REST volume (hydrostatic, no particles),
// LOCAL ACTIVE patch, FAR coarse grain. Wake on impact/body-motion/field
// deposit/phase transition/boundary change ONLY - never on camera, presence,
// resting floating body or micro-oscillation. Sleep = low energy for N frames
// + cooldown/hysteresis, then merge back into the volume.
// Unity discipline: everything in namespace WaterSph (unique prefix).
#pragma once

#include "CoreMinimal.h"

namespace WaterSph
{
// Ambient reference temperature for water, kelvin (20 C). SINGLE source for the
// default grain/volume temperature and for the "unset temperature" fallback in
// sleep/wake/merge and lattice spawn: a thermal carry must inherit the volume,
// never a scattered literal. One constant, no shadow copies.
inline constexpr double WaterRefTemperatureK = 293.15f;

// Tier of a grain / region.
enum class ETier : uint8
{
    Rest = 0,       // volume + hydrostatic pressure only, no particles
    LocalActive = 1,// full SPH patch (near / recently interacted)
    Far = 2         // coarse grain (large radius, cheap)
};

struct FParticle
{
    FVector Pos = FVector::ZeroVector;
    FVector Vel = FVector::ZeroVector;
    float MassKg = 0.f;
    float RadiusCm = 0.f;      // variable radius (grain size)
    float DensityKgM3 = 1000.f;
    float PressurePa = 0.f;
    float EnergyJ = 0.f;       // kinetic + potential of this grain
    double TemperatureK = WaterRefTemperatureK; // preserve the mixed temperature on partial wake
    int32 Tier = static_cast<int32>(ETier::LocalActive);
    int32 LowEnergyFrames = 0;
    int32 CooldownFrames = 0;  // post-wake cooldown before sleep is allowed
    uint64 Id = 0;
    int32 RegionId = 0; // Default: one connected domain per core. Split inherits this tag.
};

// REST-tier water body: volume + surface, hydrostatic only.
// WATER-2-LEDGER: MassKg is a DOUBLE accumulator - 800000 kg + 512*0.008 kg must
// give +4.096 kg, not zero (float ulp at 8e5 is 0.0625 > 0.008).
struct FVolume
{
    FBox Bounds = FBox(ForceInit);
    double MassKg = 0.0;
    float DensityKgM3 = 1000.f;
    float SurfaceZCm = 0.f;
    double TemperatureK = WaterRefTemperatureK;
    // A standalone reservoir represents one homogeneous, well-mixed liquid.
    // Spatial/externally owned thermal domains must retain off-temperature grains.
    bool bWellMixed = true;
    bool bFrozen = false;         // while set, SleepToVolume ledger carries latent fusion
};

// Ledger entry: every merge/split/wake/sleep writes here (conservation audit).
// Mass/volume/enthalpy are double: the ledger is the exact audit, not a float log.
struct FLedgerEntry
{
    FName Event;
    double MassKg = 0.0;
    double VolumeCm3 = 0.0;
    float ImpulseKgCmS = 0.f; // |sum m*v| magnitude context
    float EnergyJ = 0.f;
    float DeltaEnergyJ = 0.f;  // dissipated on merge, signed
    double EnthalpyJ = 0.0;    // latent moved by the event (+freeze / -thaw), 0 on merge/split
    float TemperatureK = 0.f;
    int32 Count = 0;
};

struct FCoreParams
{
    // --- SPH numerics (hypothesis defaults, canon only after WATER-3 measure) ---
    float RestDensityKgM3 = 1000.f;
    float StiffnessPa = 2000.f;      // Tait EOS B
    float PolyGamma = 7.f;
    float Viscosity = 0.018f;        // Pa*s, water-like
    float GravityCmS2 = 980.f;
    float FixedDtS = 1.f / 60.f;

    // --- Variable radius: grain r by visibility/budget (hypotheses) ---
    float GrainRadiusNearCm = 2.f;   // LOCAL ACTIVE
    float GrainRadiusFarCm = 8.f;    // FAR coarse (4x)
    float SplitRadiusMaxCm = 12.f;   // above this a woken grain may split

    // --- Caps: data-driven, local + global (hypotheses until WATER-3) ---
    int32 ActiveCapGlobal = 4096;
    int32 ActiveCapLocal = 512;

    // --- Wake thresholds (hypotheses) ---
    float WakeImpactSpeedCmS = 100.f;   // closing speed of an impact
    float WakeBodySpeedCmS = 50.f;      // body motion speed
    float WakeFieldEnergyJ = 1000.f;    // field deposit energy
    float BoundaryRestitution = 0.2f;   // wall bounce fraction of normal speed
    float MicroSpeedCmS = 1.f;           // below: resting/micro -> NO wake
    float MicroAmplitudeCm = 2.f;

    // --- Sleep: energy below threshold N frames + cooldown/hysteresis ---
    float SleepEnergyJ = 50.f;
    int32 SleepFramesRequired = 30;
    int32 SleepCooldownFrames = 60;
    float WakeEnergyJ = 200.f;          // hysteresis: wake > sleep threshold

    // WATER-2-LEDGER: latent heat of fusion for the freeze/thaw ledger cycle.
    // Source is the catalog resolver (materials.csv:3031 latent_fusion = 350016
    // J/kg via UMaterialData::ImportFromRow); pinned against the CSV by
    // Game.Data.EnvironmentParity. CSV is the authority, this is the pin.
    float LatentFusionJPerKg = 350016.f;
};

// WATER-3a: presentation event counters (VFX hooks). Zero mass in the ledger -
// these never touch caps, grain state or the volume.
struct FVfxStats
{
    int32 CoarsenFines = 0; // merges performed by cap coarsening (EnforceCaps)
    int32 FreezeEvents = 0; // one per freeze call (facade DrainSphOnFreeze)
    int32 ThawEvents = 0;   // one per thaw call (WakeFromVolume), not per grain
};

// Last coarsening request. Counts actual work, not a complexity estimate.
struct FCoarsenStats
{
    int32 Before = 0, Target = 0, After = 0;
    int32 Merges = 0, Rejected = 0, Passes = 0, Visits = 0;
    int64 Distances = 0;
    double IndexUs = 0.;
    bool bExhausted = false;
    bool bIndexUnavailable = false;
    bool bStale = false, bComplete = false, bResumed = false, bCached = false;
    int32 CoveredRows = 0;
    int64 CoveredVisits = 0;
    bool OverTarget() const { return After > Target; }
    bool Unresolved() const { return OverTarget() && bComplete && !bStale && !bExhausted && !bIndexUnavailable; }
};

// Cumulative, one core per world. Snapshot deltas include repeated calls in a frame.
struct FWaterWork
{
    int64 Steps=0, Substeps=0, Wakes=0, Enforces=0, Singles=0, Sleeps=0;
    double StepSec=0, DensitySec=0, ForceSec=0, BoundarySec=0, SleepSec=0;
    double WakeSec=0, CoarsenSec=0;
};

#if WITH_DEV_AUTOMATION_TESTS
struct FNeighborProbe
{
    bool Brute=false, Timed=false, Trace=false, Capture=false, Count=false;
    int64 Builds=0, Fallbacks=0, Candidates=0, Hits=0;
    uint64 Bytes=0;
    double Build=0, Gather=0, Sort=0, Pressure=0, Viscosity=0, Integration=0;
    TFunction<void(float,const TArray<FParticle>&,const TArray<FVector>&)> Observe;
    TArray<int32> Pairs[3];
    TArray<FVector> Accel;
    void Pair(int32 Kind,int32 I,int32 J,bool Hit)
    {
        ++Candidates;
        if (!Hit) return;
        ++Hits;
        if (Trace) Pairs[Kind].Add(I*4096+J);
    }
};
#endif

class FCore
{
public:
    FCore() = default;
    const FWaterWork& Work() const { return WorkTotals; }
#if WITH_DEV_AUTOMATION_TESTS
    // Per-fixture opt-in until moving-water phase transfer is validated.
    bool bProbeWorldStep = false;
    FNeighborProbe Probe;
    void ReferenceDensity();
    void ReferenceForces(float DtS);
#endif
    // Admission ceiling independent of governor targets. Add returns id 0 on refusal.
    static constexpr int32 HardParticleLimit = 4096;
    int64 AdmissionRefusals() const { return Refusals; }

    // --- Tier / grain control ---
    ETier TierAt(const FVector& Pos) const;                 // by distance to active center
    float GrainRadiusForTier(ETier Tier) const;
    void SetActiveCenter(const FVector& Pos, float RadiusCm); // LOCAL ACTIVE patch around pos
    void SetVolume(const FVolume& Vol);
    // Ice cells resolve a subset of Volume.MassKg. Never add their mass to it.
    const TArray<FParticle>& IceCells() const { return FrozenCells; }
    int32 FreezeMovingPatch(const FVolume& Ice);
    int32 ThawMovingPatch(double TemperatureK);
    void StepIce(float DtS);
    const FVolume& GetVolume() const { return Volume; }

    // --- Particle ops ---
    uint64 AddParticle(const FVector& Pos, const FVector& Vel, float MassKg, ETier Tier);
    // WATER-2-STAB: lattice grain. Mass is DERIVED from rho0 and the lattice
    // spacing (m = rho0*dx^3, radius = dx so h = 2*dx). The sphere volume
    // 4/3*pi*r^3 is wrong for a lattice: self-density 4.19*rho0, Tait P explodes.
    uint64 AddLatticeGrain(const FVector& Pos, const FVector& Vel, float DxCm, ETier Tier);
    // Consistency guard telemetry (m/radius vs rho0); never a clamp.
    int32 MassConsistencyViolations() const { return MassGuardViolations; }
    int32 LastSubstepCount() const { return LastSubsteps; }
    int32 ParticleCount() const { return Particles.Num(); }
    const TArray<FParticle>& GetParticles() const { return Particles; }
    TArray<FParticle>& GetParticlesMutable() { return Particles; }

    // Merge two grains conserving mass, reference cell volume and impulse; the rest
    // (dissipated KE, thermal) goes to the ledger. Returns merged index or -1.
    int32 MergePair(int32 A, int32 B);
    // Split a grain into two equal-mass grains (direction from seed). Conserves
    // m, V, impulse. Returns new index or -1.
    int32 SplitGrain(int32 A, uint32 Seed);
    // Coarsen: attempt one compatible local pair. False leaves active matter intact.
    bool CoarsenOnce();

    // WATER-2-FIX thaw: reverse of sleep/freeze — pull grains OUT of the REST
    // volume. Mass-conserving (Volume.MassKg drops by exactly the spawned mass),
    // one WakeFromVolume ledger entry per grain, T carried like sleep.
    int32 WakeFromVolume(const FVector& Center, float RadiusCm, int32 MaxGrains);

    // --- Wake / sleep (the only wake sources; camera/presence/rest never wake) ---
    void NotifyImpact(float ClosingSpeedCmS, float MassKg, const FVector& Pos);
    void NotifyBodyMotion(float SpeedCmS, const FVector& Pos);
    void NotifyFieldDeposit(float EnergyJ, const FVector& Pos);
    void NotifyPhaseTransition(const FVector& Pos);
    void NotifyBoundaryChange(const FVector& Pos);
    // Explicitly NON-waking notifications (kept as API so callers cannot
    // accidentally wake): camera, presence, resting support, micro-oscillation.
    void NotifyCamera(const FVector& Pos);
    void NotifyPresence(const FVector& Pos);
    void NotifySupportRest(const FVector& Pos);   // hydrostatic floating body
    void NotifyMicroOscillation(float AmplitudeCm, const FVector& Pos);
    int32 WokenParticleCount() const { return WokenCount; }

    // --- Integration ---
    void Step(float DtS, uint32 Seed);
    void ComputeDensityPressure();
    void StepForces(float DtS);
    void StepSleep(float DtS);

    // --- WATER-2: basin boundary (walls + floor). Grains are confined to the
    // volume bounds: elastic reflection with restitution, zero tangential loss.
    // Leak test: after N steps inside a box every grain stays inside the box.
    void SetBoundary(const FBox& InBoundary);
    const FBox& GetBoundary() const { return Boundary; }
    bool HasBoundary() const { return bHasBoundary; }
    // One integrate pass with boundary resolution; returns grains that hit a wall.
    int32 ResolveBoundary();

    // --- Determinism: FNV-1a over all state bits, fixed order ---
    uint64 HashState() const;

    // --- Ledger / caps ---
    const TArray<FLedgerEntry>& Ledger() const { return LedgerEntries; }
    void EnforceCaps();
    FCoarsenStats LastCoarsen() const;

    // WATER-3a: VFX event counters (the only read path for presentation).
    const FVfxStats& GetVfxStats() const { return VfxStats; }
    FVfxStats& GetVfxStatsMutable() { return VfxStats; }
    bool CapsRespected() const;

    FCoreParams Params;

private:
    FVector ActiveCenter = FVector::ZeroVector;
    float ActiveRadiusCm = 0.f;
    int64 Refusals = 0;
    void CoarsenTo(int32 Target);
    FWaterWork WorkTotals;
    FCoarsenStats CoarsenStats;
    // Snapshot only when a request leaves a budget deficit. A retained
    // mutable array reference can bypass every mutator, including setters.
    struct FSearchState
    {
        TArray<FParticle> Snapshot;
        FBox Bounds=FBox(ForceInit), Wall=FBox(ForceInit);
        double Rho=0;
        bool Frozen=false, HasWall=false, Valid=false;
        int32 Row=0, Offset=0, Entry=0, Remaining=0;
        int64 Visits=0;
    };
    FSearchState Search;
    bool SearchMatches() const;
    void SaveSearch();
    FVolume Volume;
    TArray<FParticle> FrozenCells;
    int32 ResolveCells(TArray<FParticle>& Cells);
    void AuditPhaseCell(const FParticle& Cell, bool Freezing);
    // Lifetime absolute bounds on discarded hydrostatic residuals (SI).
    int32 PeakSleepCells=0;
    double SleepLossJ=0, SleepLossP=0, SleepLossL=0;
    bool bThawPending = false; // only the first withdrawal after a frozen -> liquid transition
    FBox Boundary = FBox(ForceInit);
    bool bHasBoundary = false;
    TArray<FParticle> Particles;
    TArray<FLedgerEntry> LedgerEntries;
    int32 WokenCount = 0;
    uint64 NextId = 1;

    void WakeNear(const FVector& Pos, float RadiusCm, const FName& Reason);

    float PressureOf(float DensityKgM3) const;
    static void HashMix(uint64& Hash, uint64 Bits);
    int32 CflSubstepCount(float DtS) const;
    void GuardMassRadius(float MassKg, float RadiusCm, const TCHAR* Caller);
    int32 MassGuardViolations = 0;
    int32 MassGuardLogs = 0;
    int32 LastSubsteps = 0;
    FVfxStats VfxStats;
};

// Kernel helpers (poly6), exposed for tests.
float Poly6W(float DistCm, float H);
FVector Poly6GradW(const FVector& Diff, float H);

} // namespace WaterSph
