// WATER-3a gates: VFX hooks and water budget counters. Splash/coarsen/freeze/
// thaw events are presentation metrics with ZERO mass in the ledger; the splash
// pool has its own cap (SimLodFluidParticleBudget) independent of the SPH grain
// caps. Niagara is NOT touched here - ConsumeVfxEvents is its future feed.
// Unity discipline: WaterVfx* prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "World/WorldRulesData.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"

namespace WaterVfx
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

// 1. Rest is silent: semi-static water grants no splash particles and emits no
// VFX events at all (REST tier is silence, not a zero-particle event stream).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterVfxRestSilentTest,
    "Game.Water.VfxRestSilent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterVfxRestSilentTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterVfxRest"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterVfx::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    // A far water source makes its neighbourhood SemiStatic (LOG-47 tiers).
    const FVector FarPos(30000.f, 0.f, 0.f);
    UMaterialStateComponent* FarWater = WaterVfx::SpawnWaterBody(W, FarPos);
    if (!TestNotNull(TEXT("far water source"), FarWater)) { return false; }
    Bridge->RegisterPhaseSource(FarWater);
    TestEqual(TEXT("premise: far water is SemiStatic"), (int32)Bridge->GetFluidTierAt(FarPos),
        (int32)ERuneFluidLodTier::SemiStatic);

    Bridge->ConsumeVfxEvents(); // zero the baseline
    TestEqual(TEXT("semi-static grants no splash particles"), Bridge->RequestSplashParticles(FarPos, 100), 0);

    // Below the body-speed threshold: support rest, never a wake, never a splash.
    Bridge->WakeOnBody(W, FarPos, 1.f);
    const FRuneWaterVfxStats S = Bridge->ConsumeVfxEvents();
    TestEqual(TEXT("rest: splash events 0"), S.Splash, 0);
    TestEqual(TEXT("rest: coarsen events 0"), S.CoarsenFines, 0);
    TestEqual(TEXT("rest: freeze events 0"), S.Freeze, 0);
    TestEqual(TEXT("rest: thaw events 0"), S.Thaw, 0);
    TestEqual(TEXT("rest: pool untouched"), Bridge->GetActiveFluidParticleCount(), 0);
    return true;
}

// 2. Impact splash is counted against the pool: granted <= VFX cap and
// granted + dropped == request (nothing silently invented or lost).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterVfxImpactSplashCountedTest,
    "Game.Water.VfxImpactSplashCounted",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterVfxImpactSplashCountedTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterVfxImpact"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterVfx::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    const int32 Cap = Bridge->GetVfxCap();
    TestEqual(TEXT("VFX cap is the existing fluid particle budget"), Cap, WorldRules::SimLodFluidParticleBudget);

    Bridge->ConsumeVfxEvents();
    const int32 Dropped0 = Bridge->GetVfxSplashDropped();
    // 500 cm/s / WakeBodySpeedCmS 50 = 10 requested splash particles.
    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    const FRuneWaterVfxStats S1 = Bridge->ConsumeVfxEvents();
    const int32 Dropped1 = Bridge->GetVfxSplashDropped() - Dropped0;
    TestTrue(TEXT("granted within the VFX cap"), S1.Splash >= 1 && S1.Splash <= Cap);
    TestEqual(TEXT("granted + dropped == request (10)"), S1.Splash + Dropped1, 10);

    // Exhaust the pool: the next splash is fully dropped, and it is COUNTED as
    // dropped (the SPH side is not touched - that is VfxCapIndependent below).
    Bridge->ReleaseSplashParticles(S1.Splash); // empty the pool before the exhaust check
    TestEqual(TEXT("pool exhausts to the VFX cap"), Bridge->RequestSplashParticles(FVector::ZeroVector, Cap), Cap);
    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    const FRuneWaterVfxStats S2 = Bridge->ConsumeVfxEvents();
    const int32 Dropped2 = Bridge->GetVfxSplashDropped() - Dropped0 - Dropped1;
    TestEqual(TEXT("exhausted pool: nothing granted"), S2.Splash, 0);
    TestEqual(TEXT("exhausted pool: full request dropped"), Dropped2, 10);
    Bridge->ReleaseSplashParticles(Cap);
    return true;
}

// 3. Cap coarsening is a zero-mass VFX event: it converts grain count, never
// mass. Sum(m) + (Vol1 - Vol0) == Mass0 in double, CoarsenFines counts merges.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterVfxCoarsenZeroMassTest,
    "Game.Water.VfxCoarsenZeroMass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterVfxCoarsenZeroMassTest::RunTest(const FString& Parameters)
{
    WaterSph::FCore C;
    WaterSph::FVolume V;
    V.Bounds = FBox(FVector(-1000.f, -1000.f, 0.f), FVector(1000.f, 1000.f, 200.f));
    V.MassKg = 800000.0;
    V.DensityKgM3 = 1000.f;
    V.SurfaceZCm = 200.f;
    C.SetVolume(V);
    C.Params.ActiveCapGlobal = 64;
    C.Params.ActiveCapLocal = 32;

    // Lattice grains (m = rho0*dx^3, r = dx): guard stays clean, no Tait landmine.
    for (int32 i = 0; i < 100; ++i)
    {
        C.AddLatticeGrain(FVector(2.f * i, 0.f, 50.f), FVector::ZeroVector, 2.f, WaterSph::ETier::LocalActive);
    }
    const int32 N0 = C.ParticleCount();
    const double Vol0 = C.GetVolume().MassKg;
    double Mass0 = 0.0; // particle mass of the patch: coarsening may only reshape it
    for (const WaterSph::FParticle& P : C.GetParticles()) { Mass0 += P.MassKg; }

    C.EnforceCaps();

    const double Vol1 = C.GetVolume().MassKg;
    double MassAfter = 0.0;
    for (const WaterSph::FParticle& P : C.GetParticles()) { MassAfter += P.MassKg; }
    TestEqual(TEXT("coarsening trimmed the count to the local cap"), C.ParticleCount(), 32);
    TestEqual(TEXT("CoarsenFines counts every cap merge"), C.GetVfxStats().CoarsenFines, N0 - 32);
    TestEqual(TEXT("volume untouched by a VFX coarsen event"), Vol1, Vol0, 1e-12);
    TestEqual(TEXT("Sum(m) + (Vol1 - Vol0) == Mass0 (particle mass, double, 1e-5)"),
        MassAfter + (Vol1 - Vol0), Mass0, 1e-5);
    TestTrue(TEXT("caps respected after coarsening"), C.CapsRespected());
    return true;
}

// 4. Cap independence: an exhausted VFX pool denies splashes (dropped, logged as
// Warning) but leaves the SPH grain caps and grain mass exactly where they were.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterVfxCapIndependentTest,
    "Game.Water.VfxCapIndependent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterVfxCapIndependentTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterVfxIndep"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterVfx::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();

    for (int32 i = 0; i < 8; ++i)
    {
        Core.AddLatticeGrain(FVector(2.f * i, 0.f, 50.f), FVector::ZeroVector, 2.f, WaterSph::ETier::LocalActive);
    }
    const int32 N0 = Core.ParticleCount();
    const int32 CapLocal = Core.Params.ActiveCapLocal;
    const int32 CapGlobal = Core.Params.ActiveCapGlobal;
    const double Mass0 = Core.GetVolume().MassKg;
    double GrainMass0 = 0.0;
    for (const WaterSph::FParticle& P : Core.GetParticles()) { GrainMass0 += P.MassKg; }

    // Exhaust the VFX pool, then push a splash through the wake path.
    const int32 VfxCap = Bridge->GetVfxCap();
    TestEqual(TEXT("pool grants the full VFX cap"), Bridge->RequestSplashParticles(FVector::ZeroVector, VfxCap), VfxCap);
    TestEqual(TEXT("pool is exhausted"), Bridge->RequestSplashParticles(FVector::ZeroVector, 10), 0);
    Bridge->ConsumeVfxEvents();
    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    const FRuneWaterVfxStats S = Bridge->ConsumeVfxEvents();
    TestEqual(TEXT("exhausted pool: splash granted 0"), S.Splash, 0);
    TestEqual(TEXT("exhausted pool: whole request dropped"), Bridge->GetVfxSplashDropped(), 10);

    // SPH side untouched: same grains, same mass, same caps.
    double GrainMass1 = 0.0;
    for (const WaterSph::FParticle& P : Core.GetParticles()) { GrainMass1 += P.MassKg; }
    TestEqual(TEXT("SPH grain count unchanged by the VFX budget"), Core.ParticleCount(), N0);
    TestEqual(TEXT("SPH grain mass unchanged by the VFX budget"), GrainMass1, GrainMass0, 1e-5);
    TestEqual(TEXT("volume mass unchanged"), Core.GetVolume().MassKg, Mass0, 1e-12);
    TestEqual(TEXT("ActiveCapLocal unchanged by the VFX budget"), Core.Params.ActiveCapLocal, CapLocal);
    TestEqual(TEXT("ActiveCapGlobal unchanged by the VFX budget"), Core.Params.ActiveCapGlobal, CapGlobal);
    TestTrue(TEXT("SPH caps still respected"), Core.CapsRespected());

    Bridge->ReleaseSplashParticles(VfxCap);
    return true;
}

// 5. Freeze/thaw events are counted once per call (not per grain) and the
// latent ledger cycle still sums to zero; ConsumeVfxEvents is a delta feed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterVfxFreezeThawEventsTest,
    "Game.Water.VfxFreezeThawEvents",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterVfxFreezeThawEventsTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterVfxFreezeThaw"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterVfx::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();
    WaterSph::FVolume V;
    V.Bounds = FBox(FVector(-1000.f, -1000.f, 0.f), FVector(1000.f, 1000.f, 200.f));
    V.MassKg = 1000.0;
    V.DensityKgM3 = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    Core.SetVolume(V);
    Core.SetBoundary(V.Bounds);

    UMaterialStateComponent* Water = WaterVfx::SpawnWaterBody(W, FVector::ZeroVector);
    if (!TestNotNull(TEXT("water body"), Water)) { return false; }
    Water->Profile.Temperature_K = 277.15f;
    Bridge->RegisterPhaseSource(Water);

    // Non-stepping ledger test: arbitrary legacy masses allowed, explicitly marked.
    Core.AddParticle(FVector(0.f, 0.f, 50.f), FVector::ZeroVector, 1.0f, WaterSph::ETier::LocalActive);
    Core.AddParticle(FVector(10.f, 0.f, 50.f), FVector::ZeroVector, 2.0f, WaterSph::ETier::LocalActive);

    Water->Profile.Phase = EMaterialPhase::Solid;
    const int32 Drained = Bridge->DrainSphOnFreeze();
    TestEqual(TEXT("freeze drained all grains"), Drained, 2);
    Water->Profile.Phase = EMaterialPhase::Liquid;
    const int32 Woke = Bridge->UndrainSphOnThaw(FVector::ZeroVector, 50.f);
    TestEqual(TEXT("thaw returned the drained patch (375 lattice grains)"), Woke, 375);

    const FRuneWaterVfxStats S = Bridge->GetVfxStats();
    TestEqual(TEXT("one freeze event for the whole drain"), S.Freeze, 1);
    TestEqual(TEXT("one thaw event for the whole wake"), S.Thaw, 1);
    TestEqual(TEXT("no cap merges at 375 grains"), S.CoarsenFines, 0);

    double LatentSum = 0.0;
    for (const WaterSph::FLedgerEntry& E : Core.Ledger())
    {
        if (E.Event == TEXT("SleepToVolume") || E.Event == TEXT("WakeFromVolume")) { LatentSum += E.EnthalpyJ; }
    }
    TestEqual(TEXT("freeze/thaw latent cycle sums to zero (J)"), LatentSum, 0.0, 1e-6);

    const FRuneWaterVfxStats Delta = Bridge->ConsumeVfxEvents();
    TestEqual(TEXT("consume returns the freeze delta"), Delta.Freeze, 1);
    TestEqual(TEXT("consume returns the thaw delta"), Delta.Thaw, 1);
    const FRuneWaterVfxStats Again = Bridge->ConsumeVfxEvents();
    TestEqual(TEXT("consume resets the deltas"),
        Again.Splash + Again.CoarsenFines + Again.Freeze + Again.Thaw, 0);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
