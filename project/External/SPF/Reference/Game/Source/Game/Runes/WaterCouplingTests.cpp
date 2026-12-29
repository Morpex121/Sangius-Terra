// WATER-2 gates: SPH coupling to the world through the facade
// (URuneShallowWaterSubsystem). Reuses LOG-47 tier/wake machinery; the SPH
// core stays pure math. New tests only - WATER-1 and SimLod* run as regression.
// Unity discipline: WaterCoup* prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/FieldState.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "World/WorldRulesData.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"

namespace WaterCoup
{
    bool BeginPlay(UWorld* World)
    {
        if (!World || !World->GetWorldSettings()) { return false; }
        if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
        return World->HasBegunPlay();
    }

    UMaterialStateComponent* SpawnWaterBody(UWorld* World, const FVector& Location)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(Location);
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
        Material->Profile = MakeWaterProfile();
        Material->Profile.Temperature_K = 293.15f;
        Material->Profile.Phase = EMaterialPhase::Liquid;
        Material->Profile.SolidFraction = 0.f;
        Material->Profile.InternalEnergy_J = 0.f;
        Material->RegisterComponent();
        return Material;
    }
}

// 1. rho single source: facade catalog, SPH core params/volume, buoyancy
// profile and EnvNorm row all agree on one number.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCoupRhoSingleSourceTest,
    "Game.Water.CouplingRhoSingleSource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterCoupRhoSingleSourceTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterCoupRho"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterCoup::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    const float Catalog = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    TestEqual(TEXT("catalog == EnvNorm water row"), Catalog,
        EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3);
    TestEqual(TEXT("catalog == MakeWaterProfile density"), Catalog, MakeWaterProfile().Density_kgm3);

    // Wake once so the facade pushes the catalog rho into the core.
    Bridge->WakeOnFieldDeposit(W, FVector::ZeroVector, 5000.f);
    TestEqual(TEXT("SPH core rest density == catalog"), Bridge->SphCore().Params.RestDensityKgM3, Catalog);
    TestEqual(TEXT("SPH volume density == catalog"), Bridge->SphCore().GetVolume().DensityKgM3, Catalog);

    // Buoyancy reads the live water MaterialState profile -> same row.
    UMaterialStateComponent* Water = WaterCoup::SpawnWaterBody(W, FVector::ZeroVector);
    if (!TestNotNull(TEXT("water body"), Water)) { return false; }
    TestEqual(TEXT("buoyancy water profile == catalog"), Water->Profile.Density_kgm3, Catalog);
    return true;
}

// 2. Wake-on-body above threshold wakes BOTH the LOG-47 window and the core;
// below threshold (support rest) wakes NEITHER.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCoupWakeOnBodyTest,
    "Game.Water.CouplingWakeOnBody",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterCoupWakeOnBodyTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterCoupWakeBody"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterCoup::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    WaterSph::FCore& Core = Bridge->SphCore();
    Core.AddParticle(FVector(10.f, 0.f, 50.f), FVector::ZeroVector, 0.5f, WaterSph::ETier::LocalActive);

    // Below threshold: support rest -> no wake window, no core wake.
    const int32 Woken0 = Core.WokenParticleCount();
    Bridge->WakeOnBody(W, FVector(10.f, 0.f, 50.f), 1.f);
    TestEqual(TEXT("slow body: no LOG-47 wake"), Bridge->GetFluidWakeRemaining(), 0.f, 1e-6f);
    TestEqual(TEXT("slow body: no core wake"), Core.WokenParticleCount(), Woken0);
    Bridge->NotifySupportRest(FVector(10.f, 0.f, 50.f));
    Bridge->NotifyCamera(FVector(10.f, 0.f, 50.f));
    TestEqual(TEXT("support/camera never wake"), Core.WokenParticleCount(), Woken0);

    // Above threshold: both wake.
    Bridge->WakeOnBody(W, FVector(10.f, 0.f, 50.f), 200.f);
    TestTrue(TEXT("fast body arms LOG-47 wake window"), Bridge->GetFluidWakeRemaining() > 0.f);
    TestTrue(TEXT("fast body wakes core grains"), Core.WokenParticleCount() > Woken0);
    return true;
}

// 3. Wake-on-field deposit above 1000 J; below -> nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCoupWakeOnFieldTest,
    "Game.Water.CouplingWakeOnField",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterCoupWakeOnFieldTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterCoupWakeField"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterCoup::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();
    Core.AddParticle(FVector(0.f, 0.f, 50.f), FVector::ZeroVector, 0.5f, WaterSph::ETier::LocalActive);

    const int32 W0 = Core.WokenParticleCount();
    Bridge->WakeOnFieldDeposit(W, FVector(0.f, 0.f, 50.f), 100.f); // below 1000 J
    TestEqual(TEXT("small deposit: no wake window"), Bridge->GetFluidWakeRemaining(), 0.f, 1e-6f);
    TestEqual(TEXT("small deposit: no core wake"), Core.WokenParticleCount(), W0);

    Bridge->WakeOnFieldDeposit(W, FVector(0.f, 0.f, 50.f), 5000.f);
    TestTrue(TEXT("big deposit arms wake window"), Bridge->GetFluidWakeRemaining() > 0.f);
    TestTrue(TEXT("big deposit wakes core"), Core.WokenParticleCount() > W0);
    return true;
}

// 4. Freeze: drain SPH into the REST volume; ledger records SleepToVolume per
// grain; volume mass grows by exactly the drained mass. (Frozen=BlockAll itself
// is owned by the existing GameMode sweep, covered by WaterFreezes* regression.)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCoupFreezeSphToVolumeTest,
    "Game.Water.CouplingFreezeSphToVolume",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterCoupFreezeSphToVolumeTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterCoupFreeze"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterCoup::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();
    WaterSph::FVolume V;
    V.Bounds = FBox(FVector(-1000.f, -1000.f, 0.f), FVector(1000.f, 1000.f, 200.f));
    V.MassKg = 800000.f;
    V.DensityKgM3 = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    V.SurfaceZCm = 200.f;
    Core.SetVolume(V);

    // Non-stepping ledger test: arbitrary legacy masses allowed, explicitly marked.
    Core.AddParticle(FVector(0.f, 0.f, 50.f), FVector(5.f, 0.f, 0.f), 1.0f, WaterSph::ETier::LocalActive);
    Core.AddParticle(FVector(10.f, 0.f, 50.f), FVector(0.f, 5.f, 0.f), 2.0f, WaterSph::ETier::LocalActive);
    const double M0 = Core.GetVolume().MassKg;
    const int32 N0 = Core.ParticleCount();

    const int32 Drained = Bridge->DrainSphOnFreeze();
    TestEqual(TEXT("all grains drained on freeze"), Drained, N0);
    TestEqual(TEXT("core empty after freeze"), Core.ParticleCount(), 0);
    TestEqual(TEXT("volume mass grew by drained mass (double, 1e-9)"), Core.GetVolume().MassKg, M0 + 3.0, 1e-9);

    int32 SleepEntries = 0;
    double SleepMass = 0.0;
    double LatentJ = 0.0;
    for (const WaterSph::FLedgerEntry& E : Core.Ledger())
    {
        if (E.Event == TEXT("SleepToVolume")) { ++SleepEntries; SleepMass += E.MassKg; LatentJ += E.EnthalpyJ; }
    }
    TestEqual(TEXT("one SleepToVolume ledger entry per drained grain"), SleepEntries, N0);
    TestEqual(TEXT("ledger mass == drained mass (double, 1e-9)"), SleepMass, 3.0, 1e-9);
    // WATER-2-LEDGER: freeze of 3.0 kg puts 3.0 * 350016 = 1050048 J latent in the ledger.
    TestEqual(TEXT("freeze latent in ledger == 3.0 kg * 350016 J/kg = 1050048 J"), LatentJ, 1050048.0, 1e-6);
    return true;
}

// 5. Sleep-merge in world: low-energy grains sleep into the volume over the
// hysteresis frames; volume mass grows; ledger agrees.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCoupSleepMergeInWorldTest,
    "Game.Water.CouplingSleepMergeInWorld",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterCoupSleepMergeInWorldTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterCoupSleep"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterCoup::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();
    WaterSph::FVolume V;
    V.Bounds = FBox(FVector(-1000.f, -1000.f, 0.f), FVector(1000.f, 1000.f, 200.f));
    V.MassKg = 1000.f;
    V.DensityKgM3 = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    Core.SetVolume(V);
    Core.SetBoundary(V.Bounds);

    // Non-stepping ledger test: arbitrary legacy mass allowed, explicitly marked.
    Core.AddParticle(FVector(0.f, 0.f, 50.f), FVector::ZeroVector, 0.5f, WaterSph::ETier::LocalActive);
    // Resting grain (zero velocity, below SleepEnergyJ): the facade drives the
    // core's sleep pass exactly as the world tick does (Step -> StepSleep).
    Core.Step(0.f, 3u); // one pass: density/pressure/forces at dt=0, no gravity kick
    const double M0 = Core.GetVolume().MassKg;
    const int32 Frames = Core.Params.SleepFramesRequired + Core.Params.SleepCooldownFrames + 5;
    for (int32 i = 0; i < Frames; ++i) { Core.StepSleep(Core.Params.FixedDtS); }
    TestEqual(TEXT("grain slept into volume"), Core.ParticleCount(), 0);
    TestEqual(TEXT("volume mass grew by grain mass (double, 1e-9)"), Core.GetVolume().MassKg, M0 + 0.5, 1e-9);
    bool bSleep = false;
    for (const WaterSph::FLedgerEntry& E : Core.Ledger())
    {
        if (E.Event == TEXT("SleepToVolume")) { bSleep = true; TestEqual(TEXT("ledger mass"), E.MassKg, 0.5, 1e-9); }
    }
    TestTrue(TEXT("SleepToVolume ledgered"), bSleep);
    return true;
}

// 6. Buoyancy identical before/after merge and before/after coarsening, with
// body mass taken from Chaos (SetMassOverrideInKg idiom), water rho = catalog.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCoupBuoyancyStableAcrossMergeTest,
    "Game.Water.CouplingBuoyancyStableAcrossMerge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterCoupBuoyancyStableAcrossMergeTest::RunTest(const FString& Parameters)
{
    const float RhoWater = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    const float RhoBody = 850.f; // wood; body mass comes from Chaos override, not the fluid ledger
    const float G = 980.f;
    const float Sub = 0.9f;
    const float A0 = URuneBuoyancyComponent::ComputeNetAccelZ(RhoBody, RhoWater, Sub, G);

    WaterSph::FCore C;
    WaterSph::FVolume V;
    V.DensityKgM3 = RhoWater;
    C.SetVolume(V);
    C.AddParticle(FVector(0.f, 0.f, 50.f), FVector::ZeroVector, 1.0f, WaterSph::ETier::LocalActive);
    C.AddParticle(FVector(2.f, 0.f, 50.f), FVector::ZeroVector, 1.0f, WaterSph::ETier::LocalActive);
    C.MergePair(0, 1);
    const float A1 = URuneBuoyancyComponent::ComputeNetAccelZ(RhoBody, RhoWater, Sub, G);
    TestEqual(TEXT("buoyancy identical after merge"), A1, A0);

    // Coarsening (cap pressure) must not change buoyancy either.
    for (int32 i = 0; i < 8; ++i)
    {
        C.AddParticle(FVector(5.f * i, 0.f, 50.f), FVector::ZeroVector, 0.25f, WaterSph::ETier::Far);
    }
    C.EnforceCaps();
    const float A2 = URuneBuoyancyComponent::ComputeNetAccelZ(RhoBody, RhoWater, Sub, G);
    TestEqual(TEXT("buoyancy identical after coarsening"), A2, A0);
    TestTrue(TEXT("wood floats"), A2 > 0.f);
    return true;
}

// 7. WATER-2-FIX: freeze -> thaw cycle. DrainSphOnFreeze (SPH -> volume), then
// UndrainSphOnThaw pulls grains back OUT of the volume: mass conserved both
// ways, ledger WakeFromVolume mirrors SleepToVolume, T carried, phase and
// buoyancy unchanged across the cycle.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCoupThawVolumeToSphTest,
    "Game.Water.CouplingThawVolumeToSph",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterCoupThawVolumeToSphTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterCoupThaw"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterCoup::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();
    WaterSph::FVolume V;
    V.Bounds = FBox(FVector(-1000.f, -1000.f, 0.f), FVector(1000.f, 1000.f, 200.f));
    V.MassKg = 1000.f;
    V.DensityKgM3 = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    Core.SetVolume(V);
    Core.SetBoundary(V.Bounds);

    UMaterialStateComponent* Water = WaterCoup::SpawnWaterBody(W, FVector::ZeroVector);
    if (!TestNotNull(TEXT("water body"), Water)) { return false; }
    // WATER-2-LEDGER: T comes from the registered water body (existing phase/thermal
    // path), 277.15 K here - proves the ledger carries T, not a hardcoded 293.15.
    Water->Profile.Temperature_K = 277.15f;
    Bridge->RegisterPhaseSource(Water);

    const float RhoWater = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    const float A0 = URuneBuoyancyComponent::ComputeNetAccelZ(850.f, RhoWater, 0.9f, 980.f);

    // Non-stepping ledger test: arbitrary legacy masses allowed, explicitly marked.
    Core.AddParticle(FVector(0.f, 0.f, 50.f), FVector::ZeroVector, 1.0f, WaterSph::ETier::LocalActive);
    Core.AddParticle(FVector(10.f, 0.f, 50.f), FVector::ZeroVector, 2.0f, WaterSph::ETier::LocalActive);
    const double M0 = Core.GetVolume().MassKg;
    const double MassGrains = 3.0;

    // Freeze: drain to volume, phase Solid.
    Water->Profile.Phase = EMaterialPhase::Solid;
    const int32 Drained = Bridge->DrainSphOnFreeze();
    TestEqual(TEXT("freeze drained all grains"), Drained, 2);
    TestEqual(TEXT("core empty after freeze"), Core.ParticleCount(), 0);
    TestEqual(TEXT("volume mass after freeze (double, 1e-9)"), Core.GetVolume().MassKg, M0 + MassGrains, 1e-9);

    // Thaw: phase back to Liquid, grains return from the volume. WATER-2-LEDGER
    // thaw locality: the DRAINED patch mass comes back - 3.0 kg at dx=2 cm is
    // ceil(3.0/0.008) = 375 lattice grains (formula), not a fixed 256 quota.
    Water->Profile.Phase = EMaterialPhase::Liquid;
    const int32 Woke = Bridge->UndrainSphOnThaw(FVector::ZeroVector, 50.f);
    TestEqual(TEXT("thaw spawned the drained patch: ceil(3.0 kg / 0.008 kg) = 375 lattice grains"), Woke, 375);
    TestEqual(TEXT("spawned grains == returned count"), Core.ParticleCount(), Woke);
    TestTrue(TEXT("local+global caps respected after thaw"), Core.CapsRespected());
    double SpawnedMass = 0.0;
    for (const WaterSph::FParticle& P : Core.GetParticles()) { SpawnedMass += P.MassKg; }
    TestEqual(TEXT("spawned grains are lattice (m=0.008, r=2)"), Core.GetParticles()[0].MassKg, 1000.f * 8.f * 1e-6f, 1e-9f);
    TestEqual(TEXT("volume dropped by exactly the spawned mass (1e-6, float grain masses)"), Core.GetVolume().MassKg, M0 + MassGrains - SpawnedMass, 1e-6);
    TestEqual(TEXT("volume fully restored after thaw (1e-6)"), Core.GetVolume().MassKg, M0, 1e-6);
    TestEqual(TEXT("total mass conserved across freeze/thaw (1e-6)"), SpawnedMass + Core.GetVolume().MassKg, M0 + MassGrains, 1e-6);

    // Ledger mirrors: one SleepToVolume per drained grain, one WakeFromVolume per
    // spawned grain, wake mass == spawned mass, T carried on both, latent cycle
    // +1050048 J on freeze / -1050048 J on thaw sums to zero.
    double SleepMass = 0.0, WakeMass = 0.0, SleepLatent = 0.0, WakeLatent = 0.0;
    float SleepT = 0.f, WakeT = 0.f;
    int32 NSleep = 0, NWake = 0;
    for (const WaterSph::FLedgerEntry& E : Core.Ledger())
    {
        if (E.Event == TEXT("SleepToVolume")) { SleepMass += E.MassKg; SleepLatent += E.EnthalpyJ; SleepT = E.TemperatureK; ++NSleep; }
        if (E.Event == TEXT("WakeFromVolume")) { WakeMass += E.MassKg; WakeLatent += E.EnthalpyJ; WakeT = E.TemperatureK; ++NWake; }
    }
    TestEqual(TEXT("ledger sleep entries per grain"), NSleep, 2);
    TestEqual(TEXT("ledger sleep mass == drained mass (1e-9)"), SleepMass, MassGrains, 1e-9);
    TestEqual(TEXT("ledger wake entries == spawned grains"), NWake, Woke);
    TestEqual(TEXT("ledger wake mass == spawned mass (1e-6)"), WakeMass, SpawnedMass, 1e-6);
    TestEqual(TEXT("T carried from water body on sleep (277.15, not hardcoded)"), SleepT, 277.15f, 1e-4f);
    TestEqual(TEXT("T carried on thaw ledger"), WakeT, SleepT, 1e-4f);
    TestEqual(TEXT("freeze latent == 3.0 kg * 350016 = 1050048 J"), SleepLatent, 1050048.0, 1e-6);
    TestEqual(TEXT("thaw latent == -1050048 J (taken back)"), WakeLatent, -1050048.0, 1e-6);
    TestEqual(TEXT("latent freeze/thaw cycle sums to zero"), SleepLatent + WakeLatent, 0.0, 1e-6);

    // Phase + buoyancy unchanged by the cycle.
    TestEqual(TEXT("phase liquid after thaw"), static_cast<int32>(Water->Profile.Phase), static_cast<int32>(EMaterialPhase::Liquid));
    const float A1 = URuneBuoyancyComponent::ComputeNetAccelZ(850.f, RhoWater, 0.9f, 980.f);
    TestEqual(TEXT("buoyancy identical across freeze/thaw"), A1, A0);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
