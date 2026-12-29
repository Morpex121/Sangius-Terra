// GEN-2h gates: water.csv lake -> one REST SPH body, local ACTIVE patch on a
// body wake, sleep back into REST. The core is the facade's SphCore; Runes is
// only consumed through its public API.
// Unity discipline: StTerrainLakePatchTest prefix, qualified types, no
// file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Terrain/StTerrainLakePatch.h"
#include "Runes/WaterSphCore.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RuneWaterSplashPresenter.h"
#include "Runes/FieldState.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/Paths.h"

namespace StTerrainLakePatchTest
{
    static FString StTerrainLakePatchTestCsvPath()
    {
        return FPaths::ProjectDir() / TEXT("docs/data/world/water.csv");
    }

    static bool StTerrainLakePatchTestBeginPlay(UWorld* World)
    {
        if (!World || !World->GetWorldSettings()) { return false; }
        if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
        return World->HasBegunPlay();
    }

    static bool StTerrainLakePatchTestLoad(FAutomationTestBase& Test, StTerrain::FLakeDef& Out)
    {
        FString Error;
        if (!StTerrain::LoadLakeFromWaterCsv(StTerrainLakePatchTestCsvPath(), Out, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }

    static double StTerrainLakePatchTestSumParticleMass(const WaterSph::FCore& Core)
    {
        double Sum = 0.0;
        for (const WaterSph::FParticle& P : Core.GetParticles())
        {
            Sum += P.MassKg;
        }
        return Sum;
    }

    static int32 StTerrainLakePatchTestCountLocalActive(const WaterSph::FCore& Core)
    {
        int32 Count = 0;
        for (const WaterSph::FParticle& P : Core.GetParticles())
        {
            if (P.Tier == static_cast<int32>(WaterSph::ETier::LocalActive)) { ++Count; }
        }
        return Count;
    }

    // The patch spawn point: inside the lake, close to the bed (a 50 cm drop
    // instead of the full 6 m column, so the sleep gate is about sleep and not
    // about a free fall).
    static FVector StTerrainLakePatchTestNearBed(const StTerrain::FLakeDef& Lake)
    {
        return FVector(Lake.CenterXM * 100.0, Lake.CenterYM * 100.0, Lake.BedZM * 100.0 + 50.0);
    }
}

// 1. Mass: rho * pi * r^2 * depth (double cylinder), relative 1e-6; the csv row
// gives ~6.786e7 kg for r=60 m and 6 m depth.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeVolumeMassTest,
    "Game.Terrain.LakeVolumeMass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeVolumeMassTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakePatchTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakePatchTestLoad(*this, Lake)) { return false; }
    if (!TestTrue(TEXT("lake radius is positive"), Lake.RadiusM > 0.0)) { return false; }
    if (!TestTrue(TEXT("lake depth is positive"), Lake.SurfaceZM > Lake.BedZM)) { return false; }

    const WaterSph::FVolume Volume = StTerrain::MakeLakeVolume(Lake);
    const double Rho = EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3;
    const double ExpectedKg = Rho * PI * Lake.RadiusM * Lake.RadiusM * (Lake.SurfaceZM - Lake.BedZM);

    AddInfo(FString::Printf(
        TEXT("GEN-2h lake %s: centre (%.1f, %.1f) m r=%.1f m depth=%.1f m -> V=%.3f m3 mass=%.3f kg (rho=%.1f)"),
        *Lake.Id, Lake.CenterXM, Lake.CenterYM, Lake.RadiusM, Lake.SurfaceZM - Lake.BedZM,
        PI * Lake.RadiusM * Lake.RadiusM * (Lake.SurfaceZM - Lake.BedZM), Volume.MassKg, Rho));

    TestTrue(TEXT("mass matches rho*pi*r^2*depth (1e-6 rel)"),
        FMath::Abs(Volume.MassKg - ExpectedKg) <= 1.0e-6 * FMath::Abs(ExpectedKg));
    TestTrue(TEXT("mass is ~6.786e7 kg as the csv row implies"),
        FMath::Abs(Volume.MassKg - 6.786e7) <= 1.0e-3 * 6.786e7);
    TestEqual(TEXT("volume density == catalog water row"), Volume.DensityKgM3, static_cast<float>(Rho));
    TestEqual(TEXT("volume T == WaterRefTemperatureK"), Volume.TemperatureK, WaterSph::WaterRefTemperatureK);
    TestTrue(TEXT("bounds valid"), Volume.Bounds.IsValid != 0);
    TestEqual(TEXT("surface Z in cm"), static_cast<double>(Volume.SurfaceZCm),
        Lake.SurfaceZM * 100.0, 1.0e-3);
    return true;
}

// 2. REST by construction: apply -> zero particles, positive volume, boundary.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeRestNoParticlesTest,
    "Game.Terrain.LakeRestNoParticles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeRestNoParticlesTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakePatchTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakePatchTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeRest"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakePatchTestBeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    const WaterSph::FVolume Expected = StTerrain::MakeLakeVolume(Lake);
    StTerrain::ApplyLakeToSubsystem(*Bridge, Lake);
    const WaterSph::FCore& Core = Bridge->SphCore();

    TestEqual(TEXT("lazy lake: zero particles at REST"), Core.ParticleCount(), 0);
    TestTrue(TEXT("REST volume has mass"), Core.GetVolume().MassKg > 0.0);
    TestTrue(TEXT("mass == MakeLakeVolume"), FMath::Abs(Core.GetVolume().MassKg - Expected.MassKg) <= 1.0e-9);
    TestTrue(TEXT("boundary is set"), Core.HasBoundary());
    TestTrue(TEXT("boundary mirrors the volume bounds"), Core.GetBoundary().Equals(Core.GetVolume().Bounds));
    TestEqual(TEXT("core rest density == catalog"), Core.Params.RestDensityKgM3,
        URuneShallowWaterSubsystem::CatalogWaterDensityKgM3());
    return true;
}

// 3. Body wake inside the lake: LOCAL ACTIVE patch within ActiveCapLocal, mass
// conserved in the ledger (double), splash VFX counted.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeWakeLocalPatchTest,
    "Game.Terrain.LakeWakeLocalPatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeWakeLocalPatchTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakePatchTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakePatchTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeWake"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakePatchTestBeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    StTerrain::ApplyLakeToSubsystem(*Bridge, Lake);

    WaterSph::FCore& Core = Bridge->SphCore();
    const double Mass0 = Core.GetVolume().MassKg;
    const int32 Spawned = StTerrain::WakeLakePatchFromBody(
        *Bridge, StTerrainLakePatchTestNearBed(Lake), 500.f, Core.Params.ActiveCapLocal);

    const double Vol1 = Core.GetVolume().MassKg;
    const double PatchMass = StTerrainLakePatchTestSumParticleMass(Core);
    const double ClosureKg = PatchMass + (Vol1 - Mass0); // invariant: patch + REST == initial

    AddInfo(FString::Printf(
        TEXT("GEN-2h wake: spawned=%d particles=%d (cap %d) patchMass=%.6f kg volumeDelta=%.6f kg closure=%.3e kg"),
        Spawned, Core.ParticleCount(), Core.Params.ActiveCapLocal, PatchMass, Vol1 - Mass0, ClosureKg));

    TestTrue(TEXT("wake spawned a local patch"), Spawned > 0);
    TestTrue(TEXT("patch within ActiveCapLocal"), Core.ParticleCount() > 0
        && Core.ParticleCount() <= Core.Params.ActiveCapLocal);
    TestEqual(TEXT("all patch grains are LOCAL ACTIVE"), StTerrainLakePatchTestCountLocalActive(Core), Core.ParticleCount());
    TestTrue(TEXT("mass conserved Sum(particles)+(Vol1-Vol0)==0 (1e-6 rel)"),
        FMath::Abs(ClosureKg) <= 1.0e-6 * Mass0);
    TestTrue(TEXT("splash VFX was granted"), Bridge->GetVfxStats().Splash > 0);
    const auto* Spray=Bridge->GetSplashPresenter();
    if(!TestTrue(TEXT("lake sends Niagara a world"),Spray && Spray->HasSplashWorld())) return false;
    TestTrue(TEXT("near-bed wake displays at surface"),
        FMath::Abs(Spray->GetLastSplashPosition().Z-Core.GetVolume().SurfaceZCm)<.01);
    TestTrue(TEXT("one wake at most one Niagara component"),Spray->GetPhysicalSpawnCount()<=1);
    return true;
}

// 4. A body far from the lake wakes nothing and moves no mass.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeFarBodyNoWakeTest,
    "Game.Terrain.LakeFarBodyNoWake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeFarBodyNoWakeTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakePatchTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakePatchTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeFar"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakePatchTestBeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    StTerrain::ApplyLakeToSubsystem(*Bridge, Lake);

    WaterSph::FCore& Core = Bridge->SphCore();
    const double Mass0 = Core.GetVolume().MassKg;
    const int32 Spawned = StTerrain::WakeLakePatchFromBody(
        *Bridge, FVector(200000.f, 200000.f, -300.f), 800.f, Core.Params.ActiveCapLocal);

    TestEqual(TEXT("far body spawned no grains"), Spawned, 0);
    TestEqual(TEXT("far body left zero particles"), Core.ParticleCount(), 0);
    TestTrue(TEXT("far body did not touch the REST mass"),
        FMath::Abs(Core.GetVolume().MassKg - Mass0) <= 1.0e-9);
    TestEqual(TEXT("far body granted no splash"), Bridge->GetVfxStats().Splash, 0);
    return true;
}

// 5. Sleep returns the patch: grains merge back, ledger count balances, volume
// returns to its pre-wake mass.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeSleepReturnsMassTest,
    "Game.Terrain.LakeSleepReturnsMass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeSleepReturnsMassTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakePatchTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakePatchTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeSleep"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakePatchTestBeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    StTerrain::ApplyLakeToSubsystem(*Bridge, Lake);

    WaterSph::FCore& Core = Bridge->SphCore();
    const double Mass0 = Core.GetVolume().MassKg;
    const int32 N = StTerrain::WakeLakePatchFromBody(
        *Bridge, StTerrainLakePatchTestNearBed(Lake), 500.f, Core.Params.ActiveCapLocal);
    if (!TestTrue(TEXT("patch spawned before sleep"), N > 0)) { return false; }

    const int32 MaxFrames = 1800; // 30 s at 60 Hz: settle + 30 low-energy frames
    int32 Frames = 0;
    for (; Frames < MaxFrames && Core.ParticleCount() > 0; ++Frames)
    {
        Core.Step(Core.Params.FixedDtS, 11u);
    }

    int32 SleepEntries = 0;
    double SleepMass = 0.0;
    for (const WaterSph::FLedgerEntry& E : Core.Ledger())
    {
        if (E.Event == TEXT("SleepToVolume"))
        {
            ++SleepEntries;
            SleepMass += E.MassKg;
        }
    }

    const double Vol1 = Core.GetVolume().MassKg;
    const double ReturnedKg = Vol1 - Mass0;
    const double Vmax = [&Core]()
    {
        float V = 0.f;
        for (const WaterSph::FParticle& P : Core.GetParticles()) { V = FMath::Max(V, P.Vel.Size()); }
        return V;
    }();

    AddInfo(FString::Printf(
        TEXT("GEN-2h sleep: N=%d frames=%d remaining=%d sleepEntries=%d returned=%.6f kg (expected patch mass, 1e-6 rel) vmax_remaining=%.3f cm/s"),
        N, Frames, Core.ParticleCount(), SleepEntries, ReturnedKg, Vmax));

    TestEqual(TEXT("all patch grains slept back to REST"), Core.ParticleCount(), 0);
    TestTrue(TEXT("Num() + SleepEntries == N"), Core.ParticleCount() + SleepEntries == N);
    TestTrue(TEXT("volume returned to pre-wake mass (1e-6 rel)"),
        FMath::Abs(ReturnedKg) <= 1.0e-6 * Mass0);
    TestTrue(TEXT("sleep ledger mass is positive"), SleepMass > 0.0);
    TestEqual(TEXT("ledger sleep count matches the patch"), SleepEntries, N);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
