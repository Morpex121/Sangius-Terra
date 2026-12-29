// WATER-VFX-1 (W3b) gates: the Niagara splash presenter is wired to the water
// wake path. Presentation only - zero mass in the SPH ledger, its own budget
// (facade VfxSplashGranted/Dropped), deterministic burst count from Granted.
// Headless (-nullrhi): logical counters are RHI-independent; the physical
// Niagara spawn is skipped (visual proof = separate RHI gate).
// Unity discipline: WaterSplash* prefix, qualified types, no file-scope using.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RuneWaterSplashPresenter.h"
#include "Runes/WaterSphCore.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "World/WorldRulesData.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/SceneComponent.h"
#include "NiagaraSystem.h"

namespace WaterSplash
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

    double ParticleMass(const WaterSph::FCore& Core)
    {
        double Sum = 0.0;
        for (const WaterSph::FParticle& P : Core.GetParticles()) { Sum += P.MassKg; }
        return Sum;
    }
}

// 1. Zero mass: a wake that GRANTS splash particles dispatches presenter bursts
// but leaves the SPH ledger conserved: Sum(particles) + (Vol1 - Vol0) == Mass0.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSplashPresenterZeroMassTest,
    "Game.Water.SplashPresenterZeroMass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterSplashPresenterZeroMassTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterSplashZeroMass"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterSplash::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }
    WaterSph::FCore& Core = Bridge->SphCore();

    WaterSph::FVolume V;
    V.Bounds = FBox(FVector(-1000.f, -1000.f, 0.f), FVector(1000.f, 1000.f, 200.f));
    V.MassKg = 1000.0;
    V.DensityKgM3 = URuneShallowWaterSubsystem::CatalogWaterDensityKgM3();
    V.SurfaceZCm = 200.f;
    Core.SetVolume(V);
    Core.SetBoundary(V.Bounds);
    // Grains inside the wake radius: the WakeBodyMotion ledger side really runs.
    Core.AddParticle(FVector(1.f, 0.f, 0.f), FVector::ZeroVector, 1.0f, WaterSph::ETier::LocalActive);
    Core.AddParticle(FVector(0.f, 1.f, 0.f), FVector::ZeroVector, 2.0f, WaterSph::ETier::LocalActive);

    const int32 N0 = Core.ParticleCount();
    const int32 Woken0 = Core.WokenParticleCount();
    const double Sum0 = WaterSplash::ParticleMass(Core);
    const double Vol0 = Core.GetVolume().MassKg;

    Bridge->ConsumeVfxEvents();
    // 500 cm/s / WakeBodySpeedCmS 50 = 10 splash particles requested.
    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    const FRuneWaterVfxStats S = Bridge->ConsumeVfxEvents();
    TestEqual(TEXT("wake granted the 10 splash particles"), S.Splash, 10);
    TestTrue(TEXT("wake reached the SPH grains"), Core.WokenParticleCount() > Woken0);
    URuneWaterSplashPresenter* Presenter = Bridge->GetSplashPresenter();
    if (!TestNotNull(TEXT("presenter created by the granted wake"), Presenter)) { return false; }
    TestEqual(TEXT("presenter dispatches exactly the granted bursts"), Presenter->GetSpawnCount(), S.Splash);

    const double Sum1 = WaterSplash::ParticleMass(Core);
    const double Vol1 = Core.GetVolume().MassKg;
    TestEqual(TEXT("particle count unchanged by the presentation"), Core.ParticleCount(), N0);
    TestEqual(TEXT("volume mass unchanged"), Vol1, Vol0, 1e-6);
    // Ledger residual in the canon form: Sum(t)+Vol1-Vol0-Sum0 == 0.
    TestEqual(TEXT("ledger residual Sum1 + (Vol1 - Vol0) - Sum0 == 0 (double, 1e-6)"),
        Sum1 + (Vol1 - Vol0) - Sum0, 0.0, 1e-6);
    return true;
}

// 2. Budget: spawns derive from Granted and never exceed the VFX cap; an
// exhausted pool is fully DROPPED (counter grows) and dispatches no burst.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSplashPresenterBudgetTest,
    "Game.Water.SplashPresenterBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterSplashPresenterBudgetTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterSplashBudget"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterSplash::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    const int32 Cap = Bridge->GetVfxCap();
    TestEqual(TEXT("VFX cap is the existing fluid particle budget"), Cap, WorldRules::SimLodFluidParticleBudget);
    TestNull(TEXT("no presenter before the first granted wake"), Bridge->GetSplashPresenter());

    Bridge->ConsumeVfxEvents();
    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f); // grants 10
    URuneWaterSplashPresenter* Presenter = Bridge->GetSplashPresenter();
    if (!TestNotNull(TEXT("presenter created on the first splash"), Presenter)) { return false; }
    TestEqual(TEXT("ten granted -> ten bursts"), Presenter->GetSpawnCount(), 10);
    TestTrue(TEXT("spawns within the VFX cap"), Presenter->GetSpawnCount() <= Cap);
    const int32 Dropped0 = Bridge->GetVfxSplashDropped();
    TestEqual(TEXT("first wake drops nothing"), Dropped0, 0);
    TestNotNull(TEXT("existing splash NS asset loads (no RHI needed)"), Presenter->LoadSplashSystem());

    // Exhaust the pool through the public budget path, then wake again.
    TestEqual(TEXT("pool fills up to the cap"), Bridge->RequestSplashParticles(FVector::ZeroVector, Cap), Cap - 10);
    const int32 SpawnBefore = Presenter->GetSpawnCount();
    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    TestEqual(TEXT("exhausted pool: whole request dropped"), Bridge->GetVfxSplashDropped() - Dropped0, 10);
    TestEqual(TEXT("exhausted pool: no presenter burst"), Presenter->GetSpawnCount(), SpawnBefore);
    TestTrue(TEXT("total spawns never exceed the VFX cap"), Presenter->GetSpawnCount() <= Cap);

    Bridge->ReleaseSplashParticles(Cap);
    return true;
}

// 3. Null presenter: presentation disabled -> one Warning, water unchanged
// (budget still counts, wake window still arms, no crashes).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSplashPresenterNoPresenterTest,
    "Game.Water.SplashPresenterNoPresenter",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterSplashPresenterNoPresenterTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterSplashNoPresenter"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterSplash::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    Bridge->SetSplashPresenterEnabled(false);
    TestFalse(TEXT("presenter disabled"), Bridge->IsSplashPresenterEnabled());
    AddExpectedMessage(TEXT("WaterVfx: splash presenter disabled"),
        EAutomationExpectedMessageFlags::Contains, 1);

    Bridge->ConsumeVfxEvents();
    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    const FRuneWaterVfxStats S = Bridge->ConsumeVfxEvents();
    TestEqual(TEXT("water still grants the splash budget"), S.Splash, 10);
    TestEqual(TEXT("budget still counts the grant"), Bridge->GetActiveFluidParticleCount(), 10);
    TestTrue(TEXT("wake window still arms"), Bridge->GetFluidWakeRemaining() > 0.f);
    TestNull(TEXT("null presenter: nothing created"), Bridge->GetSplashPresenter());

    Bridge->ReleaseSplashParticles(10);
    Bridge->SetSplashPressure(2);
    Bridge->WakeOnBody(W,FVector::ZeroVector,500.f);
    TestEqual(TEXT("quarter strength rounds up"),Bridge->GetActiveFluidParticleCount(),3);
    Bridge->TickFluidLod(.5f);
    Bridge->WakeOnBody(W,FVector::ZeroVector,500.f);
    TestEqual(TEXT("two age groups"),Bridge->GetActiveFluidParticleCount(),6);
    Bridge->TickFluidLod(.5f);
    TestEqual(TEXT("only first grant expires"),Bridge->GetActiveFluidParticleCount(),3);
    Bridge->TickFluidLod(1.f);
    TestEqual(TEXT("all automatic grants expire"),Bridge->GetActiveFluidParticleCount(),0);
    Bridge->WakeOnBody(W,FVector::ZeroVector,500.f);
    TestEqual(TEXT("stale GPU sample releases pressure"),Bridge->GetActiveFluidParticleCount(),10);
    Bridge->ReleaseSplashParticles(10);
    return true;
}

// 4. Determinism: equal wakes dispatch equal burst counts; a fresh presenter
// repeats the same input exactly (no RNG in the feed).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSplashPresenterDeterminismTest,
    "Game.Water.SplashPresenterDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWaterSplashPresenterDeterminismTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("WaterSplashDeterminism"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), WaterSplash::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("facade"), Bridge)) { return false; }

    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    URuneWaterSplashPresenter* Presenter = Bridge->GetSplashPresenter();
    if (!TestNotNull(TEXT("presenter created"), Presenter)) { return false; }
    const int32 First = Presenter->GetSpawnCount();
    TestEqual(TEXT("first wake: 10 bursts"), First, 10);

    Bridge->WakeOnBody(W, FVector::ZeroVector, 500.f);
    const int32 Second = Presenter->GetSpawnCount() - First;
    TestEqual(TEXT("same wake -> same burst count"), Second, First);

    // Fresh presenter, same input: identical dispatch (deterministic mapping).
    URuneWaterSplashPresenter* Probe = NewObject<URuneWaterSplashPresenter>(Bridge);
    TestEqual(TEXT("fresh presenter repeats the burst count"),
        Probe->SpawnSplash(W, FVector::ZeroVector, static_cast<float>(First)), First);
    TestEqual(TEXT("fresh presenter counter matches"), Probe->GetSpawnCount(), First);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
