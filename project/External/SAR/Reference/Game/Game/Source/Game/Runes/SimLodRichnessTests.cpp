// LOG-47 production gates: importance-aware sim-LOD + raised budget, SPH fluid
// tiering (active-area rich / far semi-static + wake + GPU pool budget), and the
// thin wind layer (zone-varied wind + downwind fire-spread bias).
// Existing SimLodTiers/SimLodBudget asserts are NOT weakened; this file extends.
// Unity discipline: SimLodRich* prefix, qualified enums, no file-scope using.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Creature/CreatureFightTestFixtures.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/RuneTypes.h"
#include "Runes/RuneWindSubsystem.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "World/WorldRulesData.h"
#include "World/GameTimeSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Components/SceneComponent.h"

namespace SimLodRich
{
    using ETier = URunePhysicsComponent::ESimLodTier;

    bool BeginPlay(UWorld* World)
    {
        if (!World || !World->GetWorldSettings()) { return false; }
        if (!World->HasBegunPlay()) { World->GetWorldSettings()->NotifyBeginPlay(); }
        return World->HasBegunPlay();
    }

    URunePhysicsComponent* SpawnBody(UWorld* World, const FVector& Location)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AActor* Actor = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator, Params);
        if (!Actor) { return nullptr; }
        USceneComponent* Root = NewObject<USceneComponent>(Actor);
        Actor->SetRootComponent(Root);
        Root->RegisterComponent();
        Actor->SetActorLocation(Location);
        return URunePhysicsComponent::AddToActor(Actor, EMaterialType::Stone, 0.f);
    }

    // Body with a wood material state (fire-spread composition target).
    UMaterialStateComponent* SpawnWoodBody(UWorld* World, const FVector& Location, bool bBurning)
    {
        URunePhysicsComponent* Phys = SpawnBody(World, Location);
        if (!Phys) { return nullptr; }
        UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Phys->GetOwner());
        Material->Profile = MakeWoodProfile();
        Material->RemainingFuelSeconds = 100.f;
        Material->bIsBurning = bBurning;
        Material->RegisterComponent();
        return Material;
    }

    // Water body with a liquid material state (fluid tiering source).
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
        // Liquid water at 293.15 K (FieldComposition LiquidWater idiom): phase
        // follows the enthalpy model, so set the liquid state explicitly.
        Material->Profile = MakeWaterProfile();
        Material->Profile.Temperature_K = 293.15f;
        Material->Profile.Phase = EMaterialPhase::Liquid;
        Material->Profile.SolidFraction = 0.f;
        Material->Profile.InternalEnergy_J = 0.f;
        Material->RegisterComponent();
        return Material;
    }

    void Step(UWorld* World, float Seconds)
    {
        constexpr float Dt = 1.f / 30.f;
        const int32 Steps = FMath::Max(1, FMath::RoundToInt(Seconds / Dt));
        URunePhysicsWorldSubsystem* Coord = World->GetSubsystem<URunePhysicsWorldSubsystem>();
        if (!Coord) { return; }
        for (int32 i = 0; i < Steps; ++i) { Coord->Tick(Dt); }
    }
}

// --- Feature 1: importance-aware wake (far cast-target becomes FULL) ---------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLodImportanceWakeTest,
    "Game.Runes.SimLodImportanceWake",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLodImportanceWakeTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("SimLodImportance"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLodRich::BeginPlay(W))) { return false; }

    // Far body: semi-static, no per-frame advance.
    URunePhysicsComponent* Far = SimLodRich::SpawnBody(W, FVector(20000.f, 0.f, 50.f));
    if (!TestNotNull(TEXT("far body"), Far)) { return false; }
    Far->ApplyContactHeatDelta(40.f);
    const float FarT0 = Far->GetTemperature();
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("far body starts Far"), (int32)Far->GetSimLodTier(), (int32)SimLodRich::ETier::Far);
    TestEqual(TEXT("far semi-static: no per-frame thermal advance"), Far->GetTemperature(), FarT0, 1e-4f);

    // Importance wake: cast target promotes to FULL regardless of distance.
    Far->MarkCastTarget();
    TestTrue(TEXT("importance window armed"), Far->IsSimLodImportant());
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("far cast-target becomes FULL (Near)"), (int32)Far->GetSimLodTier(), (int32)SimLodRich::ETier::Near);
    TestTrue(TEXT("woken far body advances thermal (full sim)"), Far->GetTemperature() < FarT0);

    // Decay: after the tunable window the body returns to Far semi-static.
    SimLodRich::Step(W, WorldRules::SimLodImportanceWindowSeconds + 0.2f);
    TestFalse(TEXT("importance window expired"), Far->IsSimLodImportant());
    TestEqual(TEXT("decayed importance demotes back to Far"), (int32)Far->GetSimLodTier(), (int32)SimLodRich::ETier::Far);

    // Production path: ApplyCast itself marks the target (no manual call).
    URunePhysicsComponent* CastTarget = SimLodRich::SpawnBody(W, FVector(25000.f, 0.f, 50.f));
    if (!TestNotNull(TEXT("cast target body"), CastTarget)) { return false; }
    FRuneCastContext Ctx;
    Ctx.CastDirection = FVector::ForwardVector;
    Ctx.HitPosition = CastTarget->GetOwner()->GetActorLocation();
    CastTarget->ApplyCast({ FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector } }, Ctx);
    TestTrue(TEXT("ApplyCast armed importance"), CastTarget->IsSimLodImportant());
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("ApplyCast target woken to FULL"), (int32)CastTarget->GetSimLodTier(), (int32)SimLodRich::ETier::Near);

    // Interact seam: MarkInteracted wakes the same way.
    URunePhysicsComponent* Interacted = SimLodRich::SpawnBody(W, FVector(30000.f, 0.f, 50.f));
    if (!TestNotNull(TEXT("interacted body"), Interacted)) { return false; }
    Interacted->MarkInteracted();
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("interacted far body woken to FULL"), (int32)Interacted->GetSimLodTier(), (int32)SimLodRich::ETier::Near);
    return true;
}

// --- Feature 1: raised budget (350), far not counted, importance floor -------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLodBudgetRaisedTest,
    "Game.Runes.SimLodBudgetRaised",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLodBudgetRaisedTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("SimLodBudgetRaised"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLodRich::BeginPlay(W))) { return false; }
    URunePhysicsWorldSubsystem* Coord = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestNotNull(TEXT("coordinator"), Coord)) { return false; }

    TestEqual(TEXT("budget raised to 350 (30 fps target)"), WorldRules::ActiveBodyBudget, 350);

    TArray<URunePhysicsComponent*> Bodies;
    for (int32 i = 0; i < WorldRules::ActiveBodyBudget + 1; ++i)
    {
        const FVector Loc((i % 20) * 100.f, (i / 20) * 100.f, 50.f);
        if (URunePhysicsComponent* B = SimLodRich::SpawnBody(W, Loc)) { Bodies.Add(B); }
    }
    URunePhysicsComponent* FarBody = SimLodRich::SpawnBody(W, FVector(20000.f, 0.f, 50.f));
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("full-sim count capped at raised budget"), Coord->GetLastFullSimCount(), WorldRules::ActiveBodyBudget);
    URunePhysicsComponent* Demoted = nullptr;
    for (URunePhysicsComponent* B : Bodies)
    {
        if (B->GetSimLodTier() == SimLodRich::ETier::Far) { Demoted = B; break; }
    }
    if (!TestNotNull(TEXT("over-budget near body demoted to Far"), Demoted)) { return false; }
    if (TestNotNull(TEXT("far body"), FarBody))
    {
        TestEqual(TEXT("far body stays Far (not counted)"), (int32)FarBody->GetSimLodTier(), (int32)SimLodRich::ETier::Far);
    }

    // Importance floor: over-budget demotion NEVER drops a woken body below MEDIUM.
    Demoted->MarkInteracted();
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("importance-woken over-budget body held at MEDIUM"),
        (int32)Demoted->GetSimLodTier(), (int32)SimLodRich::ETier::Medium);
    FarBody->MarkInteracted();
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("importance-woken far body promoted despite distance (budget floor MEDIUM)"),
        (int32)FarBody->GetSimLodTier(), (int32)SimLodRich::ETier::Medium);
    TestEqual(TEXT("forced-MEDIUM exceptions do not inflate the budget count"),
        Coord->GetLastFullSimCount(), WorldRules::ActiveBodyBudget);
    return true;
}

// --- Feature 2: SPH tiering — active-full vs far semi-static + wake + pool ---
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLodFluidTierTest,
    "Game.Runes.SimLodFluidTier",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLodFluidTierTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("SimLodFluidTier"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLodRich::BeginPlay(W))) { return false; }
    URuneShallowWaterSubsystem* Bridge = URuneShallowWaterSubsystem::Get(W);
    if (!TestNotNull(TEXT("fluid bridge (headless-safe facade)"), Bridge)) { return false; }

    TestTrue(TEXT("fluid particle budget in tunable 2000..5000 range"),
        WorldRules::SimLodFluidParticleBudget >= 2000 && WorldRules::SimLodFluidParticleBudget <= 5000);

    // No sources: legacy polygon default stays active (existing behavior).
    TestTrue(TEXT("no sources: legacy default active"), Bridge->IsFluidActiveArea());

    // Far water source -> semi-static area, no per-frame wave advance.
    const FVector FarWaterPos(30000.f, 0.f, 0.f);
    UMaterialStateComponent* FarWater = SimLodRich::SpawnWaterBody(W, FarWaterPos);
    if (!TestNotNull(TEXT("far water source"), FarWater)) { return false; }
    Bridge->RegisterPhaseSource(FarWater);
    TestFalse(TEXT("far-only water: area semi-static"), Bridge->IsFluidActiveArea());
    TestEqual(TEXT("far water tier SemiStatic"), (int32)Bridge->GetFluidTierAt(FarWaterPos), (int32)ERuneFluidLodTier::SemiStatic);
    TestEqual(TEXT("near-reference position still Active"), (int32)Bridge->GetFluidTierAt(FVector::ZeroVector), (int32)ERuneFluidLodTier::Active);
    TestEqual(TEXT("semi-static water refuses splash particles"), Bridge->RequestSplashParticles(FarWaterPos, 100), 0);

    // Wake-on-interact: cast impact promotes the far fluid even headless (NoSim).
    const ERuneWaterImpactResult Impact = URuneShallowWaterSubsystem::RegisterCastImpact(
        W, FarWaterPos, FVector(0.f, 0.f, -100.f), 50.f);
    TestEqual(TEXT("headless impact reports NoSim (GPU sim absent, not faked)"), (int32)Impact, (int32)ERuneWaterImpactResult::NoSim);
    TestTrue(TEXT("impact armed fluid wake"), Bridge->GetFluidWakeRemaining() > 0.f);
    TestTrue(TEXT("wake promotes fluid area to active"), Bridge->IsFluidActiveArea());
    TestEqual(TEXT("woken far water tier Active"), (int32)Bridge->GetFluidTierAt(FarWaterPos), (int32)ERuneFluidLodTier::Active);

    // GPU splash pool budget (independent of Chaos ActiveBodyBudget).
    const int32 Budget = WorldRules::SimLodFluidParticleBudget;
    TestEqual(TEXT("pool grants up to budget"), Bridge->RequestSplashParticles(FarWaterPos, Budget), Budget);
    TestEqual(TEXT("pool exhausted: no over-budget grant"), Bridge->RequestSplashParticles(FarWaterPos, 100), 0);
    TestEqual(TEXT("active fluid particles tracked"), Bridge->GetActiveFluidParticleCount(), Budget);
    Bridge->ReleaseSplashParticles(500);
    TestEqual(TEXT("release returns particles"), Bridge->GetActiveFluidParticleCount(), Budget - 500);
    TestEqual(TEXT("released capacity re-grantable"), Bridge->RequestSplashParticles(FarWaterPos, 500), 500);
    URunePhysicsWorldSubsystem* Coord = W->GetSubsystem<URunePhysicsWorldSubsystem>();
    SimLodRich::Step(W, 0.1f);
    TestEqual(TEXT("fluid GPU particles never count against Chaos body budget"), Coord->GetLastFullSimCount(), 0);

    // Wake decays on the fixed-step clock -> far water semi-static again.
    const int32 DecaySteps = FMath::CeilToInt((WorldRules::SimLodImportanceWindowSeconds + 0.2f) / 0.1f);
    for (int32 i = 0; i < DecaySteps; ++i) { Bridge->TickFluidLod(0.1f); }
    TestEqual(TEXT("fluid wake expired"), Bridge->GetFluidWakeRemaining(), 0.f, 1e-4f);
    TestFalse(TEXT("far water semi-static after wake decay"), Bridge->IsFluidActiveArea());

    // Near water source keeps the area active without any wake.
    UMaterialStateComponent* NearWater = SimLodRich::SpawnWaterBody(W, FVector(1000.f, 0.f, 0.f));
    if (!TestNotNull(TEXT("near water source"), NearWater)) { return false; }
    Bridge->RegisterPhaseSource(NearWater);
    TestTrue(TEXT("near water: active-area full sim"), Bridge->IsFluidActiveArea());
    return true;
}

// --- Feature 3: wind varies by zone + fire spreads downwind ------------------
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLodWindZoneFireTest,
    "Game.Runes.WindZoneAndFire",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSimLodWindZoneFireTest::RunTest(const FString& Parameters)
{
    CreatureFightFixture::FWorld World(TEXT("SimLodWindZone"));
    UWorld* W = World.Get();
    if (!TestTrue(TEXT("world begun play"), SimLodRich::BeginPlay(W))) { return false; }
    URuneWindSubsystem* Wind = W->GetSubsystem<URuneWindSubsystem>();
    if (!TestNotNull(TEXT("wind subsystem"), Wind)) { return false; }

    // Zone variance from WorldRules data (Forest channeling vs Coast base).
    Wind->AssignZoneSphere(FName(TEXT("Forest")), FVector::ZeroVector, 5000.f);
    Wind->AssignZoneSphere(FName(TEXT("Coast")), FVector(20000.f, 0.f, 0.f), 5000.f);
    TestEqual(TEXT("zone assignment Forest"), Wind->GetZoneAtPosition(FVector(1000.f, 0.f, 0.f)), FName(TEXT("Forest")));
    TestEqual(TEXT("zone assignment Coast"), Wind->GetZoneAtPosition(FVector(20000.f, 0.f, 0.f)), FName(TEXT("Coast")));
    const FVector ForestWind = Wind->GetWindAtPosition(FVector(1000.f, 0.f, 0.f));
    const FVector CoastWind = Wind->GetWindAtPosition(FVector(20000.f, 0.f, 0.f));
    TestTrue(TEXT("wind varies by zone"), !ForestWind.Equals(CoastWind, 1.f));
    TestTrue(TEXT("Forest wind channels along +X"), ForestWind.X > 0.f && FMath::IsNearlyZero(ForestWind.Y));
    TestTrue(TEXT("Coast wind has cross-shore component"), CoastWind.Y > 0.f);
    TestTrue(TEXT("unassigned zone: windless default (legacy physics inert)"),
        Wind->GetWindAtPosition(FVector(100000.f, 0.f, 0.f)).IsNearlyZero());

    // Runtime tuning seam: authored base wind for the fire composition below.
    WorldRules::FWindZoneCoefficients FireZone;
    FireZone.BaseWindUU = FVector(500.f, 0.f, 0.f);
    Wind->SetZoneCoefficients(FName(TEXT("Forest")), FireZone);
    TestTrue(TEXT("zone override applied"), Wind->GetWindAtPosition(FVector::ZeroVector).Equals(FVector(500.f, 0.f, 0.f), 1.f));

    // Fire-spread direction bias: downwind > upwind.
    const FVector SrcLoc(0.f, 0.f, 50.f);
    const FVector DownLoc(1000.f, 0.f, 50.f);
    const FVector UpLoc(-1000.f, 0.f, 50.f);
    const float DownBias = Wind->GetFireSpreadBias(SrcLoc, DownLoc);
    const float UpBias = Wind->GetFireSpreadBias(SrcLoc, UpLoc);
    TestTrue(TEXT("downwind spread bias > upwind"), DownBias > UpBias);
    TestEqual(TEXT("downwind bias = 1 + WindFireSpreadBias"), DownBias, 1.f + WorldRules::WindFireSpreadBias, 1e-3f);
    TestEqual(TEXT("upwind bias clamped to 0 (no assist)"), UpBias, 0.f, 1e-3f);

    // Composition: burning source heats the downwind neighbour, not the upwind one.
    UMaterialStateComponent* Src = SimLodRich::SpawnWoodBody(W, SrcLoc, true);
    UMaterialStateComponent* Down = SimLodRich::SpawnWoodBody(W, DownLoc, false);
    UMaterialStateComponent* Up = SimLodRich::SpawnWoodBody(W, UpLoc, false);
    if (!TestNotNull(TEXT("burning source"), Src) || !TestNotNull(TEXT("downwind wood"), Down) || !TestNotNull(TEXT("upwind wood"), Up)) { return false; }
    const float DownT0 = Down->Profile.Temperature_K;
    const float UpT0 = Up->Profile.Temperature_K;
    SimLodRich::Step(W, 1.0f);
    TestTrue(TEXT("downwind assist applied"), Wind->GetFireSpreadAssistCount() >= 1);
    TestTrue(TEXT("fire-spread heats downwind neighbour"), Down->Profile.Temperature_K > DownT0 + 50.f);
    TestEqual(TEXT("upwind neighbour gets no wind assist"), Up->Profile.Temperature_K, UpT0, 1e-3f);

    // FFieldState wind vector written for NEAR bodies each step.
    URunePhysicsComponent* SrcPhys = Src->GetOwner()->FindComponentByClass<URunePhysicsComponent>();
    if (!TestNotNull(TEXT("source rune physics"), SrcPhys)) { return false; }
    TestTrue(TEXT("FFieldState::Wind populated for NEAR body"),
        SrcPhys->GetStellarField().Wind.Equals(FVector(500.f, 0.f, 0.f), 1.f));

    // Thermal breeze: with zone base zeroed, a hot body still generates outflow.
    WorldRules::FWindZoneCoefficients CalmZone;
    Wind->SetZoneCoefficients(FName(TEXT("Forest")), CalmZone);
    SrcPhys->ApplyContactHeatDelta(400.f);
    SimLodRich::Step(W, 0.1f);
    const FVector Breeze = Wind->GetWindAtPosition(FVector(500.f, 0.f, 50.f));
    TestTrue(TEXT("thermal breeze from temperature gradient"), Breeze.Size() > 0.f);
    TestTrue(TEXT("breeze flows away from the hot body"), Breeze.X > 0.f);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS