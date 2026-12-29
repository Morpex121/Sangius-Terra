#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Runes/WaterSphCore.h"
#include "HAL/PlatformTime.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSphRepresentationIntegrityTest,
    "Game.Water.SphRepresentationIntegrity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterSphRepresentationIntegrityTest::RunTest(const FString& Parameters)
{
    using namespace WaterSph;
    FVolume Rest;
    Rest.DensityKgM3 = 1000.f;
    Rest.MassKg = 0.016;
    Rest.TemperatureK = 290.f;
    for (const float Distance : {2.f, 100.f})
    {
        FCore Core;
        Core.SetVolume(Rest);
        Core.Params.GravityCmS2 = 0.f;
        const FVector A(10, -20, 12), B(-4, 6, 8);
        Core.AddLatticeGrain(FVector(0,0,50), A, 2.f, ETier::LocalActive);
        Core.AddLatticeGrain(FVector(Distance,0,50), B, 2.f, ETier::LocalActive);
        const double Start = FPlatformTime::Seconds();
        const int32 Index = Core.MergePair(0, 1);
        const double Us = (FPlatformTime::Seconds() - Start) * 1.e6;
        if (!TestTrue(TEXT("one merged cell"), Core.ParticleCount() == 1 && Index == 0)) return false;
        // Two independent 2 cm lattice cells. After kernel evaluation the isolated
        // self term is rho0 * 315/(64*pi*8), not the material reference density.
        const double Self = 1000.0 * 315.0 / (512.0 * UE_DOUBLE_PI);
        for (int32 Stage = 0; Stage < 3; ++Stage)
        {
            if (Stage == 1) Core.ComputeDensityPressure();
            if (Stage == 2) Core.Step(Core.Params.FixedDtS, 17);
            if (!TestEqual(TEXT("cell remains active"), Core.ParticleCount(), 1)) return false;
            const FParticle& P = Core.GetParticles()[0];
            const double Cell = FMath::Cube(double(P.RadiusCm));
            const FVector Momentum = P.Vel * P.MassKg;
            AddInfo(FString::Printf(TEXT("AM01 d=%.0f stage=%d m=%.9f p=%s cell=%.7f rho=%.7f pressure=%.7g merge_us=%.3f"),
                Distance, Stage, P.MassKg, *Momentum.ToString(), Cell, P.DensityKgM3, P.PressurePa, Us));
            TestTrue(TEXT("mass kg"), FMath::Abs(P.MassKg - 0.016) < 1.e-8);
            TestTrue(TEXT("vector momentum kg cm/s"), Momentum.Equals((A+B)*0.008, 1.e-6));
            TestTrue(TEXT("two full material cells cm3"), FMath::Abs(Cell - 16.0) < 1.e-4);
            TestTrue(TEXT("finite density and pressure"), FMath::IsFinite(P.DensityKgM3) && FMath::IsFinite(P.PressurePa));
            TestTrue(TEXT("reference then isolated Poly6 density"), FMath::Abs(P.DensityKgM3 - (Stage ? Self : 1000.0)) < 0.01);
        }
    }

    // Characterization only. These observations are not acceptance criteria.
    FCore Remote;
    Remote.SetVolume(Rest);
    Remote.Params.ActiveCapLocal = 1;
    for (float X : {0.f, 10000.f})
        Remote.AddLatticeGrain(FVector(X,0,50), FVector::ZeroVector, 2.f, ETier::LocalActive);
    const double T = FPlatformTime::Seconds();
    Remote.EnforceCaps();
    const double CapUs = (FPlatformTime::Seconds() - T) * 1.e6;
    AddInfo(FString::Printf(TEXT("AM01 cap=1 n=%d firstX=%.3f cap_us=%.3f"),
        Remote.ParticleCount(), Remote.GetParticles()[0].Pos.X, CapUs));

    FCore Mix;
    Mix.SetVolume(Rest);
    Mix.AddLatticeGrain(FVector(0,0,50), FVector(0.5,0,0), 2.f, ETier::LocalActive);
    Mix.GetParticlesMutable()[0].TemperatureK = 320.f;
    // Single phase diagnostic with constant cp=4180 J/kg/K relative to 290 K.
    for (int32 Stage = 0; Stage < 3; ++Stage)
    {
        if (Stage == 1)
            for (int32 I=0; I<=Mix.Params.SleepFramesRequired+Mix.Params.SleepCooldownFrames; ++I)
                Mix.StepSleep(Mix.Params.FixedDtS);
        if (Stage == 2) Mix.WakeFromVolume(FVector(0,0,50), 10.f, 1);
        const FVolume& V = Mix.GetVolume();
        double Mass = V.MassKg, Heat = Mass * 4180.0 * (V.TemperatureK - 290.0), KE = 0.;
        FVector Momentum = FVector::ZeroVector;
        for (const FParticle& P : Mix.GetParticles())
        {
            Mass += P.MassKg;
            Heat += P.MassKg * 4180.0 * (P.TemperatureK - 290.0);
            Momentum += P.Vel * P.MassKg;
            KE += 0.5e-4 * P.MassKg * P.Vel.SizeSquared();
        }
        AddInfo(FString::Printf(TEXT("AM01 thermal stage=%d n=%d m=%.9f restK=%.3f heatJ=%.6f px=%.7f KE=%.7g"),
            Stage, Mix.ParticleCount(), Mass, V.TemperatureK, Heat, Momentum.X, KE));
    }
    return true;
}
#endif
