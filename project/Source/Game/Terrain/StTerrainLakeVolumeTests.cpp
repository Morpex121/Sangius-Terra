// GEN-2l gates: the lake as a physically reachable volume (actor + Water
// MaterialState body + QueryOnly overlap, Visibility block) that wakes the
// GEN-2h LOCAL patch when a fast body enters, plus reflected SPH telemetry
// (Python/console can read grains/sleep/mass/VFX without C++ access).
// Unity discipline: StTerrainLakeVolumeTest prefix, qualified types, no
// file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Materials/MaterialStateComponent.h"
#include "Misc/Paths.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "Runes/FieldState.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/WaterSphCore.h"
#include "Terrain/StTerrainLakePatch.h"
#include "Terrain/StTerrainLakeVolume.h"

namespace StTerrainLakeVolumeTest
{
    // UFunction parms layout: the return value is the single field.
    struct FStTerrainLakeVolumeReturnInt32 { int32 ReturnValue = 0; };
    struct FStTerrainLakeVolumeReturnDouble { double ReturnValue = 0.0; };
    struct FStTerrainLakeVolumeReturnString { FString ReturnValue; };

    FString StTerrainLakeVolumeTestCsvPath()
    {
        return FPaths::ProjectDir() / TEXT("docs/data/world/water.csv");
    }

    bool StTerrainLakeVolumeTestBeginPlay(UWorld* World)
    {
        if (!World || !World->GetWorldSettings()) { return false; }
        if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
        return World->HasBegunPlay();
    }

    bool StTerrainLakeVolumeTestLoad(FAutomationTestBase& Test, StTerrain::FLakeDef& Out)
    {
        FString Error;
        if (!StTerrain::LoadLakeFromWaterCsv(StTerrainLakeVolumeTestCsvPath(), Out, Error))
        {
            Test.AddError(Error);
            return false;
        }
        return true;
    }

    // Same manual Chaos stepping as FluidGameplayTests / MaterialLabLiveSpawn:
    // World->Tick drives actor ticks (the volume's contact query), the scene
    // pass moves simulated bodies.
    void StTerrainLakeVolumeTestStep(UWorld* World, int32 Ticks)
    {
        constexpr float Dt = 1.f / 30.f;
        FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
        const FVector Gravity(0.f, 0.f, -981.f);
        for (int32 Tick = 0; Tick < Ticks; ++Tick)
        {
            ++GFrameCounter;
            World->Tick(ELevelTick::LEVELTICK_All, Dt);
            if (Scene)
            {
                Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
                Scene->StartFrame();
                Scene->WaitPhysScenes();
                Scene->EndFrame();
            }
        }
        if (Scene)
        {
            Scene->WaitSolverTasks();
        }
    }

    AActor* StTerrainLakeVolumeTestSpawnFallingBody(UWorld* World, const FVector& Location,
        const FVector& Velocity)
    {
        UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
        if (!World || !Cube) { return nullptr; }
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(Mesh);
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(Cube);
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Mesh->SetCollisionResponseToAllChannels(ECR_Block);
        Mesh->RegisterComponent();
        Actor->SetActorLocation(Location);
        Mesh->SetSimulatePhysics(true);
        Mesh->SetPhysicsLinearVelocity(Velocity);
        return Actor;
    }

    // The body starts above the lake surface and falls through it at 8 m/s.
    AActor* StTerrainLakeVolumeTestDropBody(UWorld* World, const StTerrain::FLakeDef& Lake)
    {
        const FVector Start(Lake.CenterXM * 100.0, Lake.CenterYM * 100.0, Lake.SurfaceZM * 100.0 + 250.0);
        return StTerrainLakeVolumeTestSpawnFallingBody(World, Start, FVector(0.f, 0.f, -800.f));
    }

    double StTerrainLakeVolumeTestSumParticleMass(const WaterSph::FCore& Core)
    {
        double Sum = 0.0;
        for (const WaterSph::FParticle& P : Core.GetParticles())
        {
            Sum += P.MassKg;
        }
        return Sum;
    }

    // "splash=N coarsen=N freeze=N thaw=N dropped=N" -> one key.
    bool StTerrainLakeVolumeTestParseStat(const FString& Stats, const TCHAR* Key, int32& OutValue)
    {
        TArray<FString> Fields;
        Stats.ParseIntoArray(Fields, TEXT(" "), true);
        for (const FString& Field : Fields)
        {
            FString FieldKey;
            FString FieldValue;
            if (Field.Split(TEXT("="), &FieldKey, &FieldValue) && FieldKey == Key
                && FieldValue.IsNumeric())
            {
                OutValue = FCString::Atoi(*FieldValue);
                return true;
            }
        }
        return false;
    }
}

// 1. Spawn: tagged actor, QueryOnly overlap with Visibility block, cylinder
// extents equal to the water.csv row (r = 60 m, depth = 6 m), Water body on
// it, lake applied as the facade's single REST body.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeVolumeActorSpawnTest,
    "Game.Terrain.LakeVolumeActorSpawn",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeVolumeActorSpawnTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakeVolumeTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakeVolumeTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeVolumeSpawn"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakeVolumeTestBeginPlay(W))) { return false; }

    AStTerrainLakeVolume* Volume = StTerrain::SpawnLakeVolume(*W, Lake);
    if (!TestNotNull(TEXT("volume actor"), Volume)) { return false; }
    TestTrue(TEXT("actor is tagged TerraLake"), Volume->ActorHasTag(FName(TEXT("TerraLake"))));

    UStaticMeshComponent* Collider = Volume->GetWaterCollider();
    if (!TestNotNull(TEXT("water collider"), Collider)) { return false; }
    TestEqual(TEXT("collider is QueryOnly"), Collider->GetCollisionEnabled(),
        ECollisionEnabled::QueryOnly);
    TestFalse(TEXT("collider does not simulate"), Collider->IsSimulatingPhysics());
    TestEqual(TEXT("Visibility blocks casts"), Collider->GetCollisionResponseToChannel(ECC_Visibility),
        ECR_Block);
    TestEqual(TEXT("Pawn overlaps"), Collider->GetCollisionResponseToChannel(ECC_Pawn), ECR_Overlap);
    TestEqual(TEXT("PhysicsBody overlaps"),
        Collider->GetCollisionResponseToChannel(ECC_PhysicsBody), ECR_Overlap);
    TestTrue(TEXT("collider is invisible"), Collider->bHiddenInGame != 0);

    FVector Origin = FVector::ZeroVector;
    FVector Extent = FVector::ZeroVector;
    Volume->GetActorBounds(false, Origin, Extent);
    const double RadiusCm = Lake.RadiusM * 100.0;
    const double HalfDepthCm = 0.5 * (Lake.SurfaceZM - Lake.BedZM) * 100.0;
    AddInfo(FString::Printf(TEXT("GEN-2l spawn: extents %.1f/%.1f/%.1f cm, center Z %.1f, want r %.1f halfDepth %.1f, mesh bounds %.1f/%.1f/%.1f scale %.2f/%.2f/%.2f"),
        Extent.X, Extent.Y, Extent.Z, Origin.Z, RadiusCm, HalfDepthCm,
        Collider->Bounds.BoxExtent.X, Collider->Bounds.BoxExtent.Y, Collider->Bounds.BoxExtent.Z,
        Collider->GetComponentScale().X, Collider->GetComponentScale().Y, Collider->GetComponentScale().Z));
    TestTrue(TEXT("X extent == r"), FMath::Abs(Extent.X - RadiusCm) <= 0.01 * RadiusCm);
    TestTrue(TEXT("Y extent == r"), FMath::Abs(Extent.Y - RadiusCm) <= 0.01 * RadiusCm);
    TestTrue(TEXT("Z extent == depth/2"), FMath::Abs(Extent.Z - HalfDepthCm) <= 0.01 * HalfDepthCm);
    TestTrue(TEXT("bounds center on the row XY"),
        FMath::Abs(Origin.X - Lake.CenterXM * 100.0) <= 1.0
        && FMath::Abs(Origin.Y - Lake.CenterYM * 100.0) <= 1.0);
    TestTrue(TEXT("bounds center Z mid-column"),
        FMath::Abs(Origin.Z - 0.5 * (Lake.SurfaceZM + Lake.BedZM) * 100.0) <= 1.0);

    UMaterialStateComponent* State = Volume->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("Water MaterialState body"), State)) { return false; }
    TestEqual(TEXT("water body density == catalog"), State->Profile.Density_kgm3,
        EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3);

    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    const double ExpectedMass = StTerrain::MakeLakeVolume(Lake).MassKg;
    TestTrue(TEXT("lake applied as the single REST body"),
        FMath::Abs(Bridge->GetSphVolumeMassKg() - ExpectedMass) <= 1.0e-9);
    TestEqual(TEXT("lazy: zero grains at REST"), Bridge->GetSphGrainCount(), 0);
    return true;
}

// 2. A body above threshold enters the volume: a LOCAL patch is born (<= cap)
// and splash VFX is granted - read through the reflected string.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeBodyWakesPatchTest,
    "Game.Terrain.LakeBodyWakesPatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeBodyWakesPatchTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakeVolumeTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakeVolumeTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeBodyWake"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakeVolumeTestBeginPlay(W))) { return false; }
    if (!TestNotNull(TEXT("volume actor"), StTerrain::SpawnLakeVolume(*W, Lake))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();

    if (!TestNotNull(TEXT("falling body"),
        StTerrainLakeVolumeTestDropBody(W, Lake))) { return false; }
    StTerrainLakeVolumeTestStep(W, 24);

    const int32 Grains = Bridge->GetSphGrainCount();
    const FString Stats = Bridge->GetSphVfxStatsString();
    int32 Splash = 0;
    const bool bSplashParsed = StTerrainLakeVolumeTestParseStat(Stats, TEXT("splash"), Splash);
    int32 Coarsen = 0;
    int32 Freeze = 0;
    int32 Thaw = 0;
    int32 Dropped = 0;
    const bool bAllKeys = StTerrainLakeVolumeTestParseStat(Stats, TEXT("coarsen"), Coarsen)
        && StTerrainLakeVolumeTestParseStat(Stats, TEXT("freeze"), Freeze)
        && StTerrainLakeVolumeTestParseStat(Stats, TEXT("thaw"), Thaw)
        && StTerrainLakeVolumeTestParseStat(Stats, TEXT("dropped"), Dropped);

    AddInfo(FString::Printf(
        TEXT("GEN-2l wake: grains=%d (cap %d) grainGuard=%d stats=[%s]"),
        Grains, Core.Params.ActiveCapLocal, Bridge->GetSphMassGuardViolations(), *Stats));

    TestTrue(TEXT("body entry woke a local patch"), Grains > 0);
    TestTrue(TEXT("patch within ActiveCapLocal"), Grains <= Core.Params.ActiveCapLocal);
    TestTrue(TEXT("vfx string carries all five counters"), bAllKeys);
    TestTrue(TEXT("splash was granted on the wake"), bSplashParsed && Splash > 0);
    TestEqual(TEXT("mass guard silent"), Bridge->GetSphMassGuardViolations(), 0);
    return true;
}

// 3. Ledger closure after the wake: Sum(particles) + (Vol1 - Vol0) == 0 in
// double 1e-6 relative (the REST volume pays for exactly the patch mass).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeBodyLedgerTest,
    "Game.Terrain.LakeBodyLedger",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeBodyLedgerTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakeVolumeTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakeVolumeTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeBodyLedger"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakeVolumeTestBeginPlay(W))) { return false; }
    if (!TestNotNull(TEXT("volume actor"), StTerrain::SpawnLakeVolume(*W, Lake))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    const double Mass0 = Bridge->GetSphVolumeMassKg();
    if (!TestNotNull(TEXT("falling body"),
        StTerrainLakeVolumeTestDropBody(W, Lake))) { return false; }
    StTerrainLakeVolumeTestStep(W, 24);

    WaterSph::FCore& Core = Bridge->SphCore();
    const double PatchMass = StTerrainLakeVolumeTestSumParticleMass(Core);
    const double Vol1 = Bridge->GetSphVolumeMassKg();
    const double ClosureKg = PatchMass + (Vol1 - Mass0);
    const int32 Grains = Bridge->GetSphGrainCount();

    AddInfo(FString::Printf(
        TEXT("GEN-2l ledger: grains=%d patchMass=%.6f kg volumeDelta=%.6f kg closure=%.3e kg (1e-6 rel of %.3f)"),
        Grains, PatchMass, Vol1 - Mass0, ClosureKg, Mass0));

    TestTrue(TEXT("patch was born before the ledger check"), Grains > 0);
    TestTrue(TEXT("Sum(particles)+(Vol1-Vol0)==0 (1e-6 rel)"),
        FMath::Abs(ClosureKg) <= 1.0e-6 * Mass0);
    return true;
}

// 4. Reflected telemetry: the Python/console view finds the five getters on
// the UClass and calls them through ProcessEvent.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStTerrainLakeStatsReflectedTest,
    "Game.Terrain.LakeStatsReflected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStTerrainLakeStatsReflectedTest::RunTest(const FString& Parameters)
{
    using namespace StTerrainLakeVolumeTest;
    StTerrain::FLakeDef Lake;
    if (!StTerrainLakeVolumeTestLoad(*this, Lake)) { return false; }

    CreatureFightFixture::FWorld World(TEXT("StTerrainLakeStatsReflected"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), StTerrainLakeVolumeTestBeginPlay(W))) { return false; }
    if (!TestNotNull(TEXT("volume actor"), StTerrain::SpawnLakeVolume(*W, Lake))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    UClass* Class = URuneShallowWaterSubsystem::StaticClass();
    UFunction* FnGrain = Class->FindFunctionByName(FName(TEXT("GetSphGrainCount")));
    UFunction* FnSleep = Class->FindFunctionByName(FName(TEXT("GetSphSleepEntries")));
    UFunction* FnMass = Class->FindFunctionByName(FName(TEXT("GetSphVolumeMassKg")));
    UFunction* FnVfx = Class->FindFunctionByName(FName(TEXT("GetSphVfxStatsString")));
    UFunction* FnGuard = Class->FindFunctionByName(FName(TEXT("GetSphMassGuardViolations")));
    if (!TestNotNull(TEXT("reflected GetSphGrainCount"), FnGrain)
        || !TestNotNull(TEXT("reflected GetSphSleepEntries"), FnSleep)
        || !TestNotNull(TEXT("reflected GetSphVolumeMassKg"), FnMass)
        || !TestNotNull(TEXT("reflected GetSphVfxStatsString"), FnVfx)
        || !TestNotNull(TEXT("reflected GetSphMassGuardViolations"), FnGuard))
    {
        return false;
    }

    FStTerrainLakeVolumeReturnInt32 RetGrain;
    Bridge->ProcessEvent(FnGrain, &RetGrain);
    FStTerrainLakeVolumeReturnInt32 RetSleep;
    Bridge->ProcessEvent(FnSleep, &RetSleep);
    FStTerrainLakeVolumeReturnDouble RetMass;
    Bridge->ProcessEvent(FnMass, &RetMass);
    FStTerrainLakeVolumeReturnString RetVfx;
    Bridge->ProcessEvent(FnVfx, &RetVfx);
    FStTerrainLakeVolumeReturnInt32 RetGuard;
    Bridge->ProcessEvent(FnGuard, &RetGuard);

    AddInfo(FString::Printf(TEXT("GEN-2l reflected: grains=%d sleep=%d mass=%.3f kg guard=%d vfx=[%s]"),
        RetGrain.ReturnValue, RetSleep.ReturnValue, RetMass.ReturnValue,
        RetGuard.ReturnValue, *RetVfx.ReturnValue));

    TestEqual(TEXT("reflected grain count == direct"), RetGrain.ReturnValue, Bridge->GetSphGrainCount());
    TestEqual(TEXT("reflected sleep entries == direct"), RetSleep.ReturnValue, Bridge->GetSphSleepEntries());
    TestTrue(TEXT("reflected mass == direct"),
        FMath::Abs(RetMass.ReturnValue - Bridge->GetSphVolumeMassKg()) <= 1.0e-9);
    TestEqual(TEXT("reflected guard count == direct"), RetGuard.ReturnValue,
        Bridge->GetSphMassGuardViolations());
    TestEqual(TEXT("reflected vfx string == direct"), RetVfx.ReturnValue,
        Bridge->GetSphVfxStatsString());
    int32 DroppedReflected = 0;
    TestTrue(TEXT("vfx string format"), StTerrainLakeVolumeTestParseStat(
        RetVfx.ReturnValue, TEXT("dropped"), DroppedReflected));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
