// Test-only all-pairs traversal. Density and viscosity follow 634e9c88.
// Pressure uses the common support contract, independent of spatial buckets.
#include "Runes/WaterSphCore.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace WaterSph
{
void FCore::ReferenceDensity()
{
    const int32 N = Particles.Num();
    for (int32 i = 0; i < N; ++i)
    {
        FParticle& Pit = Particles[i];
        const float H = 2.f * Pit.RadiusCm;
        float Rho = Pit.MassKg * Poly6W(0.f, H);
        for (int32 j = 0; j < N; ++j)
        {
            if (i == j) { continue; }
            const FParticle& Pj = Particles[j];
            const FVector Diff = Pit.Pos - Pj.Pos;
            if (Probe.Count) Probe.Pair(0,i,j,float(Diff.Size())<2.f*Pj.RadiusCm);
            Rho += Pj.MassKg * Poly6W(Diff.Size(), 2.f * Pj.RadiusCm);
        }
        // kg/cm^3 -> kg/m^3 (1 m^3 = 1e6 cm^3)
        Pit.DensityKgM3 = Rho * 1e6f;
        Pit.PressurePa = PressureOf(Pit.DensityKgM3);
    }
}

void FCore::ReferenceForces(float DtS)
{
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
        for (int32 j = 0; j < N; ++j)
        {
            if (i == j) { continue; }
            const FParticle& Pj = Particles[j];
            const FVector Diff = Pit.Pos - Pj.Pos;
            const float Dist = Diff.Size();
            const float Hj = 2.f * Pj.RadiusCm;
            const float PairH = FMath::Max(H, Hj);
            const bool InSupport = Dist > KINDA_SMALL_NUMBER && Dist < PairH;
            if (Probe.Count) Probe.Pair(1,i,j,InSupport);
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
        for (int32 j = i + 1; j < N; ++j)
        {
            const FVector Diff = Particles[i].Pos - Particles[j].Pos;
            const float Dist = Diff.Size();
            const float H = 2.f * FMath::Max(Particles[i].RadiusCm, Particles[j].RadiusCm);
            if (Probe.Count) Probe.Pair(2,i,j,Dist>KINDA_SMALL_NUMBER && Dist<H);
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
#endif
    for (int32 i = 0; i < N; ++i)
    {
        FParticle& Pit = Particles[i];
        Pit.Vel += Accel[i] * DtS;
        Pit.Pos += Pit.Vel * DtS;
        Pit.EnergyJ = 0.5f * Pit.MassKg * Pit.Vel.SizeSquared() * 1e-4f
            + Pit.MassKg * Params.GravityCmS2 * FMath::Max(Pit.Pos.Z, 0.f) * 1e-4f; // J
    }
}

}
#endif
