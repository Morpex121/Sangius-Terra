// PHY-G2: runtime proof for the stellar gravity path of URunePhysicsComponent.
//
// What this proves on a REAL Chaos scene (fixture idioms proven by
// RuneFieldChaos.Test.cpp / RunePhysicsRuntimeTest.cpp):
//   S1. Phased stellar gravity is a REAL force: entering HotGravity admits the body
//       to a RuneFieldChaos::FController uniform field a = -9.81*amp m/s^2, and the
//       measured per-frame delta-v matches amp*g*dt. (UE 5.8 has no rigid-body
//       SetGravityScale - that API is cloth/character only - so the sanctioned
//       Chaos controller path applies the phase multiplier.)
//   S2. Self-feedback removed: the phase input reads the dedicated base
//       StellarGravityZ, never the amplified StellarField.Gravity output; repeated
//       ticks without new inputs keep the amplification and the applied force
//       constant (no exponentiation), and StellarField.Gravity.Z is not written.
//   S3. Duplicate lines removed: in the Star phase each tick adds TemperatureDelta
//       and LightDelta exactly once (old code added both twice).
//   S4. GeboCastCount grows by exactly one per single-Gebo cast.
//
// Fixture: own transient UWorld, mover = AActor + UStaticMeshComponent root (engine
// cube, PhysicsOnly, gravity disabled, zero damping, 1000 kg override, so
// amplification crosses the phase thresholds) + URunePhysicsComponent. The stellar
// controller is the only force on the body.

#include "RunePhysicsComponent.h"
#include "RunePhysicsWorldSubsystem.h"
#include "RuneTypes.h"
#include "../Physics/PhysicalUnits.h"

#include "Misc/AutomationTest.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneStellarRt
{
    static URunePhysicsComponent* SpawnStellarMover(UWorld* World, const FVector& Location,
        UStaticMesh* Cube, AActor*& OutActor)
    {
        AActor* Actor = World->SpawnActor<AActor>();
        if (!Actor) return nullptr;
        UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(Actor, TEXT("StellarBody"));
        Actor->SetRootComponent(Body);
        Body->SetStaticMesh(Cube);
        Body->SetWorldLocation(Location);
        Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
        Body->SetEnableGravity(false);
        Body->SetLinearDamping(0.0f);
        Body->SetAngularDamping(0.0f);
        Body->RegisterComponent();
        Body->SetSimulatePhysics(true);
        Body->SetMassOverrideInKg(NAME_None, 1000.0f, true);
        URunePhysicsComponent* Comp = URunePhysicsComponent::AddToActor(Actor, EMaterialType::Metal, 0.0f);
        if (!Comp) { Actor->Destroy(); return nullptr; }
        if (!Actor->HasActorBegunPlay()) Actor->DispatchBeginPlay();
        OutActor = Actor;
        return Comp;
    }

    static FRuneCastOutcome CastGeboOnce(URunePhysicsComponent* Comp, float Magnitude)
    {
        FRune Rune;
        Rune.Id = ERuneId::Gebo;
        Rune.Magnitude = Magnitude;
        const TArray<FRune> Chain{Rune};
        FRuneCastContext Context;
        Context.CastDirection = FVector(1.0f, 0.0f, 0.0f);
        return Comp->ApplyCast(Chain, Context);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStellarRuntimeTest,
    "Game.Runes.Physics.StellarRuntime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneStellarRuntimeTest::RunTest(const FString&)
{
    using namespace RuneStellarRt;

    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("engine fixture mesh"), Cube)) return false;

    UWorld::InitializationValues IV;
    IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
        .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("RuneStellarRtWorld"),
        nullptr, true, ERHIFeatureLevel::Num, &IV);
    if (!TestNotNull(TEXT("fixture world"), World)) return false;
    if (!GEngine) { World->DestroyWorld(false); return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    FPhysScene_Chaos* Scene = World->GetPhysicsScene();
    if (!TestNotNull(TEXT("real Chaos scene"), Scene)) { World->DestroyWorld(false); return false; }

    const float Step = 1.0f / 60.0f;
    const FVector ZeroGravity = FVector::ZeroVector;
    auto ChaosFrame = [&]()
    {
        Scene->SetUpForFrame(&ZeroGravity, Step, 0, 1, Step, 1, false);
        Scene->StartFrame();
        Scene->WaitPhysScenes();
        Scene->EndFrame();
    };

    AActor* Mover = nullptr;
    URunePhysicsComponent* Comp = SpawnStellarMover(World, FVector(0.0f, 0.0f, 5000.0f), Cube, Mover);
    if (!TestNotNull(TEXT("stellar mover spawned"), Mover)) { World->DestroyWorld(false); return false; }
    if (!TestNotNull(TEXT("stellar rune component"), Comp)) { World->DestroyWorld(false); return false; }
    UStaticMeshComponent* Body = Cast<UStaticMeshComponent>(Mover->GetRootComponent());
    if (!TestNotNull(TEXT("mover root is the primitive"), Body)) { World->DestroyWorld(false); return false; }
    TestTrue(TEXT("mover actually simulating"), Body->IsSimulatingPhysics());

    ChaosFrame(); // publish the registered proxy before admission

    // --- fixture amplification: 250 Gebo casts on a 1000 kg body ----------------
    for (int32 K = 0; K < 250; ++K) Comp->NotifyGeboCast();
    TestEqual(TEXT("cast count from NotifyGeboCast"), Comp->GetStellarState().GeboCastCount, 250);
    const float ExpectedAmp = ComputeGravityAmplification(250, 0.0f, 1000.0f);
    TestTrue(TEXT("fixture amplification crosses HotGravity threshold"),
        ExpectedAmp > StellarThresholds::EM_Dominance);
    TestTrue(TEXT("fixture amplification crosses Stellar threshold"),
        ExpectedAmp > StellarThresholds::Stellar_Gravity);

    // Huge base gravity input builds stellar pressure quickly; the temperature
    // input is re-fed every tick because the field store clamps at 3000 K.
    Comp->SetStellarInput(500000.0f, 0.0f);

    // --- tick 1: None -> HotGravity, stellar controller applies the force -------
    Comp->SetStellarField(-9.81f, 600000.0f);
    Comp->TickFixedStep(Step, nullptr);
    TestTrue(TEXT("phase HotGravity after first tick"),
        Comp->GetStellarState().CosmicPhase == ECosmicState::HotGravity);

    // S1: measured per-frame delta-v is the amplified gravity amp*g*dt.
    const float VelocityBefore = Body->GetPhysicsLinearVelocity().Z;
    ChaosFrame();
    const float VelocityAfter = Body->GetPhysicsLinearVelocity().Z;
    const float MeasuredDeltaCmS = VelocityAfter - VelocityBefore;
    const float ExpectedDeltaCmS = -ExpectedAmp * 981.0f * Step;
    UE_LOG(LogTemp, Warning, TEXT("[StellarRT] amp=%.4f expectedDelta=%.2f cm/s measuredDelta=%.2f cm/s"),
        ExpectedAmp, ExpectedDeltaCmS, MeasuredDeltaCmS);
    TestTrue(TEXT("stellar force matches amp*g*dt"),
        FMath::Abs(MeasuredDeltaCmS - ExpectedDeltaCmS) < 0.02f * FMath::Abs(ExpectedDeltaCmS));
    TestTrue(TEXT("body actually accelerates downward"), MeasuredDeltaCmS < -1000.0f);

    // --- tick 2: HotGravity -> Protostar ----------------------------------------
    Comp->SetStellarField(-9.81f, 600000.0f);
    Comp->TickFixedStep(Step, nullptr);
    TestTrue(TEXT("phase Protostar after second tick"),
        Comp->GetStellarState().CosmicPhase == ECosmicState::Protostar);

    // --- tick 3: Protostar -> Star ----------------------------------------------
    Comp->SetStellarField(-9.81f, 600000.0f);
    Comp->TickFixedStep(Step, nullptr);
    TestTrue(TEXT("phase Star after third tick"),
        Comp->GetStellarState().CosmicPhase == ECosmicState::Star);

    // --- S3: Star-phase deltas are added exactly once per tick ------------------
    const float TempBefore = Comp->GetTemperature();
    const float LightBefore = Comp->GetStellarField().LightFlux;
    Comp->SetStellarField(-9.81f, 600000.0f);
    Comp->TickFixedStep(Step, nullptr);
    // The component body sits at ambient, so relaxation does not move it; the only
    // change must be the single Star self-heating rate (1000 K/s) over one tick.
    const float ExpectedTempDelta = 1000.0f * Step;
    TestTrue(TEXT("single temperature add in Star phase"),
        FMath::Abs(Comp->GetTemperature() - TempBefore - ExpectedTempDelta) < 0.5f);
    // H1 (LOG-26, CANON §15.6): тест изменён, потому что закреплял дефект.
    // The old pin 500*dt^2 codified the double-Dt bug: EvaluateStellar already
    // emits the per-tick delta 500*dt and the field store multiplied by dt again.
    // Production now accumulates the delta exactly once, so the contract is
    // linear: 500*dt per tick.
    const float ExpectedLightDelta = 500.0f * Step;
    TestTrue(TEXT("single light-flux add in Star phase"),
        FMath::Abs(Comp->GetStellarField().LightFlux - LightBefore - ExpectedLightDelta) < 1e-3f);

    // --- S2: repeated ticks without new inputs stay stable -----------------------
    const float VelocityReference = ExpectedDeltaCmS;
    for (int32 K = 0; K < 3; ++K)
    {
        Comp->SetStellarField(-9.81f, 600000.0f);
        Comp->TickFixedStep(Step, nullptr);
        const float V0 = Body->GetPhysicsLinearVelocity().Z;
        ChaosFrame();
        const float V1 = Body->GetPhysicsLinearVelocity().Z;
        TestTrue(TEXT("per-frame acceleration stable across repeated ticks"),
            FMath::Abs((V1 - V0) - VelocityReference) < 0.02f * FMath::Abs(VelocityReference));
    }
    TestTrue(TEXT("phase stays Star"), Comp->GetStellarState().CosmicPhase == ECosmicState::Star);
    TestTrue(TEXT("amplification stable across repeated ticks"),
        FMath::Abs(Comp->GetStellarState().GravityAmplification - ExpectedAmp) < 0.5f);
    TestTrue(TEXT("no gravity write-back into the field"),
        Comp->GetStellarField().Gravity.Z > -9.82f && Comp->GetStellarField().Gravity.Z < -9.80f);
    TestTrue(TEXT("body really falls"),
        Body->GetComponentLocation().Z < 5000.0f);

    // --- S4: one Gebo cast increments the counter exactly once -------------------
    const FRuneCastOutcome Granted = CastGeboOnce(Comp, 2.0f);
    TestFalse(TEXT("cast not rejected"), Granted.bRejected);
    TestTrue(TEXT("cast gravity status granted"), Granted.bGravityApplied);
    TestEqual(TEXT("one Gebo cast counted exactly once"),
        Comp->GetStellarState().GeboCastCount, 251);

    // --- teardown: controllers hold scene references; EndPlay never routes here --
    Comp->ReleaseFieldControllers();
    if (IsValid(Mover)) Mover->Destroy();
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);

    UE_LOG(LogTemp, Warning, TEXT("[StellarRT] SUMMARY: stellar runtime test complete"));
    return !HasAnyErrors();
}

// ---------------------------------------------------------------------------
// H1 (LOG-26) confirmed-defect gates. Unity: blob-unique StellarH1 names, no
// file-scope using-directive. Fixture idioms identical to StellarRuntime above.

namespace StellarH1
{
    static UWorld* MakeFixtureWorld(const TCHAR* Name)
    {
        UWorld::InitializationValues IV;
        IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
            .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name,
            nullptr, true, ERHIFeatureLevel::Num, &IV);
        if (World && GEngine) GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
        return World;
    }

    static void TeardownFixtureWorld(UWorld* World)
    {
        if (!World) return;
        World->DestroyWorld(false);
        if (GEngine) GEngine->DestroyWorldContext(World);
    }

    // One fed stellar tick: field store re-fed (it clamps at 3000 K), base gravity
    // input stays whatever SetStellarInput last set.
    static void FeedTick(URunePhysicsComponent* Comp, float Step)
    {
        Comp->SetStellarField(-9.81f, 600000.0f);
        Comp->TickFixedStep(Step, nullptr);
    }

    // 1300 Gebo casts on 1000 kg -> amp ~524 > BH_Gravity(500); four fed ticks
    // walk None -> HotGravity -> Protostar -> Star -> BlackHole. Returns the
    // phase reached after each tick so callers can assert the exact chain.
    static bool DriveToBlackHole(URunePhysicsComponent* Comp, float Step)
    {
        for (int32 K = 0; K < 1300; ++K) Comp->NotifyGeboCast();
        Comp->SetStellarInput(500000.0f, 0.0f);
        const ECosmicState Chain[] = { ECosmicState::HotGravity, ECosmicState::Protostar,
            ECosmicState::Star, ECosmicState::BlackHole };
        for (int32 K = 0; K < 4; ++K)
        {
            FeedTick(Comp, Step);
            if (Comp->GetStellarState().CosmicPhase != Chain[K]) return false;
        }
        return true;
    }
}

// H1 gate 1: supernova heat is a source-tagged magic injection through the
// enthalpy ledger (AddHeatEnergy), never a direct +50000 K mutation (LOG-26).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStellarSupernovaHasSourceTest,
    "Game.Runes.Physics.SupernovaHasSource",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneStellarSupernovaHasSourceTest::RunTest(const FString&)
{
    using namespace StellarH1;
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("engine fixture mesh"), Cube)) return false;
    UWorld* World = MakeFixtureWorld(TEXT("StellarH1SupernovaWorld"));
    if (!TestNotNull(TEXT("fixture world"), World)) return false;
    if (!TestNotNull(TEXT("real Chaos scene"), World->GetPhysicsScene())) { TeardownFixtureWorld(World); return false; }

    const float Step = 1.0f / 60.0f;
    AActor* Mover = nullptr;
    URunePhysicsComponent* Comp = RuneStellarRt::SpawnStellarMover(World, FVector(0.f, 0.f, 5000.f), Cube, Mover);
    if (!TestNotNull(TEXT("supernova mover"), Comp)) { TeardownFixtureWorld(World); return false; }

    // 250 casts / 1000 kg -> amp ~104: Star reachable, BlackHole NOT (amp < 500),
    // so the pressure-loss branch is the only exit from Star -> Supernova.
    for (int32 K = 0; K < 250; ++K) Comp->NotifyGeboCast();
    Comp->SetStellarInput(500000.0f, 0.0f);
    FeedTick(Comp, Step); FeedTick(Comp, Step); FeedTick(Comp, Step);
    if (!TestTrue(TEXT("fixture reached Star"), Comp->GetStellarState().CosmicPhase == ECosmicState::Star))
    { Comp->ReleaseFieldControllers(); if (IsValid(Mover)) Mover->Destroy(); TeardownFixtureWorld(World); return false; }
    TestNearlyEqual(TEXT("no injection ledgered before supernova"),
        Comp->GetMagicInjectionJ(FName(TEXT("Supernova"))), 0.f, 1e-6f);

    // Cut the gravity support: pressure decays 0.05/s; below Supernova_Drop(0.3)
    // the Star collapses into Supernova (~14 s = 840 ticks from pressure 1.0).
    Comp->SetStellarInput(0.0f, 0.0f);
    bool bReachedSupernova = false;
    for (int32 K = 0; K < 1200 && !bReachedSupernova; ++K)
    {
        FeedTick(Comp, Step);
        bReachedSupernova = Comp->GetStellarState().CosmicPhase == ECosmicState::Supernova;
    }
    TestTrue(TEXT("pressure loss triggers Supernova"), bReachedSupernova);

    // The trigger heat went through AddHeatEnergy with the source tag: ledger J>0,
    // enthalpy store grew by the ledgered joules (legacy seed <= 1% of the burst).
    const float LedgerJ = Comp->GetMagicInjectionJ(FName(TEXT("Supernova")));
    TestTrue(TEXT("supernova injection ledgered under source tag"), LedgerJ > 0.f);
    TestNearlyEqual(TEXT("unknown source tag stays empty"),
        Comp->GetMagicInjectionJ(FName(TEXT("NoSuchSource"))), 0.f, 1e-6f);
    const float EnergyJ = Comp->GetMaterialProfile().InternalEnergy_J;
    TestTrue(TEXT("heat landed in the enthalpy ledger"), EnergyJ >= LedgerJ && EnergyJ < LedgerJ * 1.05f);
    TestTrue(TEXT("body temperature stays inside the physical clamp"),
        Comp->GetTemperature() <= RunePhysicsTuning::TemperatureMaxK + 1e-3f);

    // The Supernova phase keeps injecting (10000 K/s requested) through the same
    // tagged ledger path on subsequent ticks.
    FeedTick(Comp, Step);
    TestTrue(TEXT("supernova phase keeps ledgering injections"),
        Comp->GetMagicInjectionJ(FName(TEXT("Supernova"))) > LedgerJ);

    Comp->ReleaseFieldControllers();
    if (IsValid(Mover)) Mover->Destroy();
    TeardownFixtureWorld(World);
    return !HasAnyErrors();
}

// H1 gate 2: a captured body LEAVES the solver — UnregisterComponent + component
// destruction + mass write-off into the hole (LOG-26). Spatial admission must
// capture the near body and leave the far witness untouched.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStellarCapturedLeavesSolverTest,
    "Game.Runes.Physics.CapturedLeavesSolver",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneStellarCapturedLeavesSolverTest::RunTest(const FString&)
{
    using namespace StellarH1;
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("engine fixture mesh"), Cube)) return false;
    UWorld* World = MakeFixtureWorld(TEXT("StellarH1CaptureWorld"));
    if (!TestNotNull(TEXT("fixture world"), World)) return false;
    FPhysScene_Chaos* Scene = World->GetPhysicsScene();
    if (!TestNotNull(TEXT("real Chaos scene"), Scene)) { TeardownFixtureWorld(World); return false; }
    URunePhysicsWorldSubsystem* Sub = World->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestNotNull(TEXT("coordinator subsystem"), Sub)) { TeardownFixtureWorld(World); return false; }

    const float Step = 1.0f / 60.0f;
    AActor *HoleActor = nullptr, *VictimActor = nullptr, *WitnessActor = nullptr;
    URunePhysicsComponent* Hole = RuneStellarRt::SpawnStellarMover(World, FVector(0.f, 0.f, 5000.f), Cube, HoleActor);
    URunePhysicsComponent* Victim = RuneStellarRt::SpawnStellarMover(World, FVector(50.f, 0.f, 5000.f), Cube, VictimActor);
    URunePhysicsComponent* Witness = RuneStellarRt::SpawnStellarMover(World, FVector(50000.f, 0.f, 5000.f), Cube, WitnessActor);
    if (!TestNotNull(TEXT("hole spawned"), Hole) || !TestNotNull(TEXT("victim spawned"), Victim)
        || !TestNotNull(TEXT("witness spawned"), Witness))
    { TeardownFixtureWorld(World); return false; }

    if (!TestTrue(TEXT("hole driven to BlackHole"), DriveToBlackHole(Hole, Step)))
    { Hole->ReleaseFieldControllers(); TeardownFixtureWorld(World); return false; }
    // Game capture horizon: 1000 kg * 0.001 = 1 m = 100 cm. Victim at 50 cm is
    // inside; witness at 500 m is far outside the queried grid window.
    TestNearlyEqual(TEXT("game horizon before capture"), Hole->GetMagicHorizonM(), 1.0f, 1e-4f);
    TestEqual(TEXT("three components registered"), Sub->GetRegisteredComponentCount(), 3);

    const FVector ZeroGravity = FVector::ZeroVector;
    Scene->SetUpForFrame(&ZeroGravity, Step, 0, 1, Step, 1, false);
    Scene->StartFrame(); Scene->WaitPhysScenes(); Scene->EndFrame();

    Sub->Tick(Step); // one fixed StepWorld: ticks, then StepBlackHoles captures

    TestFalse(TEXT("captured component destroyed"), IsValid(Victim));
    TestEqual(TEXT("captured component unregistered from solver"), Sub->GetRegisteredComponentCount(), 2);
    TestTrue(TEXT("captured owner hidden"), VictimActor && VictimActor->IsHidden());
    TestNearlyEqual(TEXT("captured mass written off into the hole"),
        Hole->GetStellarState().AggregatedMassKg, 2000.0f, 1e-3f);
    TestNearlyEqual(TEXT("game horizon grows with captured mass"), Hole->GetMagicHorizonM(), 2.0f, 1e-4f);
    TestTrue(TEXT("far witness untouched by spatial admission"), IsValid(Witness) && !WitnessActor->IsHidden());

    // Further world steps: the destroyed component can never tick again; the
    // witness keeps stepping and stays registered.
    const float WitnessStepBefore = Witness->LastStepSeconds;
    Sub->Tick(Step);
    TestEqual(TEXT("registered count stable after capture"), Sub->GetRegisteredComponentCount(), 2);
    TestTrue(TEXT("witness still in solver"), IsValid(Witness));
    TestNearlyEqual(TEXT("witness still steps"), Witness->LastStepSeconds, WitnessStepBefore, 1e-9f);
    TestEqual(TEXT("hole mass stable without new captures"),
        FMath::RoundToInt(Hole->GetStellarState().AggregatedMassKg), 2000);

    Hole->ReleaseFieldControllers();
    if (IsValid(Witness)) Witness->ReleaseFieldControllers();
    for (AActor* Actor : { HoleActor, VictimActor, WitnessActor }) if (IsValid(Actor)) Actor->Destroy();
    TeardownFixtureWorld(World);
    return !HasAnyErrors();
}

// H1 gate 3: at the black-hole horizon TimeRate reaches TRUE zero (G clamp [0,2])
// and the shared pair process stops advancing (pair-clock min = 0, LOG-26 §8).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStellarTimeStopAtHorizonTest,
    "Game.Runes.Physics.TimeStopAtHorizon",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneStellarTimeStopAtHorizonTest::RunTest(const FString&)
{
    using namespace StellarH1;
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("engine fixture mesh"), Cube)) return false;
    UWorld* World = MakeFixtureWorld(TEXT("StellarH1HorizonWorld"));
    if (!TestNotNull(TEXT("fixture world"), World)) return false;
    FPhysScene_Chaos* Scene = World->GetPhysicsScene();
    if (!TestNotNull(TEXT("real Chaos scene"), Scene)) { TeardownFixtureWorld(World); return false; }
    URunePhysicsWorldSubsystem* Sub = World->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestNotNull(TEXT("coordinator subsystem"), Sub)) { TeardownFixtureWorld(World); return false; }

    const float Step = 1.0f / 60.0f;
    AActor *HoleActor = nullptr, *PartnerActor = nullptr;
    URunePhysicsComponent* Hole = RuneStellarRt::SpawnStellarMover(World, FVector(0.f, 0.f, 5000.f), Cube, HoleActor);
    // Partner at 150 cm: inside contact reach (bounds ~86.6 cm each + 10 cm
    // proximity) but OUTSIDE the 100 cm game capture horizon -> not captured.
    URunePhysicsComponent* Partner = RuneStellarRt::SpawnStellarMover(World, FVector(150.f, 0.f, 5000.f), Cube, PartnerActor);
    if (!TestNotNull(TEXT("hole spawned"), Hole) || !TestNotNull(TEXT("partner spawned"), Partner))
    { TeardownFixtureWorld(World); return false; }
    if (!TestTrue(TEXT("hole driven to BlackHole"), DriveToBlackHole(Hole, Step)))
    { Hole->ReleaseFieldControllers(); TeardownFixtureWorld(World); return false; }

    const FVector ZeroGravity = FVector::ZeroVector;
    Scene->SetUpForFrame(&ZeroGravity, Step, 0, 1, Step, 1, false);
    Scene->StartFrame(); Scene->WaitPhysScenes(); Scene->EndFrame();

    // BlackHole drains TimeRate by 0.9/s; from 1.0 true zero lands after ~67
    // steps and the G clamp keeps it exactly 0 (no 0.05 floor).
    for (int32 K = 0; K < 120 && Hole->GetStellarField().TimeRate > 0.f; ++K) Sub->Tick(Step);
    TestNearlyEqual(TEXT("TimeRate true zero at the horizon"), Hole->GetStellarField().TimeRate, 0.f, 1e-6f);
    TestNearlyEqual(TEXT("owner dilation stopped at the horizon"), HoleActor->CustomTimeDilation, 0.f, 1e-6f);
    TestTrue(TEXT("partner outside horizon not captured"), IsValid(Partner) && !PartnerActor->IsHidden());

    // Broadphase must hold the pair; then neutralize relaxation on both ends so
    // only the pair process could move temperature (pair-clock test idiom).
    for (int32 K = 0; K < 6; ++K) Sub->Tick(Step);
    if (!TestTrue(TEXT("horizon pair cached"), Sub->GetActivePairCount() >= 1))
    { Hole->ReleaseFieldControllers(); if (IsValid(Partner)) Partner->ReleaseFieldControllers(); TeardownFixtureWorld(World); return false; }
    Partner->ApplyContactHeatDelta(100.f);
    Hole->AmbientTemperature = Hole->GetTemperature();
    Partner->AmbientTemperature = Partner->GetTemperature();
    const float FrozenHoleT = Hole->GetTemperature();
    const float FrozenPartnerT = Partner->GetTemperature();
    const float FrozenDiag = Hole->GetLastContactHeatDiagnostics().TransferGameplayEnergy;
    TestTrue(TEXT("pair has a real temperature gap"), FrozenPartnerT > FrozenHoleT + 1.f);

    Sub->Tick(Step); // pair-clock min(0,1)=0 -> ProcessDt=0 -> exchange skipped
    TestNearlyEqual(TEXT("no new contact transfer at zero clock"),
        Hole->GetLastContactHeatDiagnostics().TransferGameplayEnergy, FrozenDiag, 1e-9f);
    TestNearlyEqual(TEXT("hole temperature frozen at horizon"), Hole->GetTemperature(), FrozenHoleT, 1e-6f);
    TestNearlyEqual(TEXT("partner temperature frozen at horizon"), Partner->GetTemperature(), FrozenPartnerT, 1e-6f);
    TestNearlyEqual(TEXT("TimeRate stays true zero"), Hole->GetStellarField().TimeRate, 0.f, 1e-6f);

    Hole->ReleaseFieldControllers();
    if (IsValid(Partner)) Partner->ReleaseFieldControllers();
    for (AActor* Actor : { HoleActor, PartnerActor }) if (IsValid(Actor)) Actor->Destroy();
    TeardownFixtureWorld(World);
    return !HasAnyErrors();
}

// S5 (LOG-26: stellar-gates S5 had no real test): full stellar path on a real
// component — None -> HotGravity -> Protostar -> Star -> BlackHole with amplified
// gravity, plus the H1 dual-horizon contract (physical r_s vs game MagicHorizonM).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStellarFullPathTest,
    "Game.Runes.Physics.StellarFullPath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneStellarFullPathTest::RunTest(const FString&)
{
    using namespace StellarH1;
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("engine fixture mesh"), Cube)) return false;
    UWorld* World = MakeFixtureWorld(TEXT("StellarH1FullPathWorld"));
    if (!TestNotNull(TEXT("fixture world"), World)) return false;
    if (!TestNotNull(TEXT("real Chaos scene"), World->GetPhysicsScene())) { TeardownFixtureWorld(World); return false; }

    const float Step = 1.0f / 60.0f;
    AActor* Mover = nullptr;
    URunePhysicsComponent* Comp = RuneStellarRt::SpawnStellarMover(World, FVector(0.f, 0.f, 5000.f), Cube, Mover);
    if (!TestNotNull(TEXT("full-path mover"), Comp)) { TeardownFixtureWorld(World); return false; }
    TestTrue(TEXT("path starts at None"), Comp->GetStellarState().CosmicPhase == ECosmicState::None);

    // DriveToBlackHole asserts each intermediate phase internally; re-walk the
    // chain here with explicit per-phase amplification assertions (S5 contract).
    for (int32 K = 0; K < 1300; ++K) Comp->NotifyGeboCast();
    Comp->SetStellarInput(500000.0f, 0.0f);
    const ECosmicState Chain[] = { ECosmicState::HotGravity, ECosmicState::Protostar,
        ECosmicState::Star, ECosmicState::BlackHole };
    for (int32 K = 0; K < 4; ++K)
    {
        FeedTick(Comp, Step);
        TestTrue(TEXT("full path reaches the next phase"), Comp->GetStellarState().CosmicPhase == Chain[K]);
        TestTrue(TEXT("gravity amplified along the whole path"), Comp->GetStellarState().GravityAmplification > 1.f);
    }
    TestTrue(TEXT("collapse crossed BH_Gravity"),
        Comp->GetStellarState().GravityAmplification > StellarThresholds::BH_Gravity);

    // H1 dual horizon: physical r_s = 2GM/c^2 is tiny next to the game capture
    // horizon; both are exposed for the HUD, capture keeps the game scale.
    const float PhysicalRs = Comp->GetPhysicalSchwarzschildRadiusM();
    const float GameHorizon = Comp->GetMagicHorizonM();
    const float ExpectedPhysicalRs = static_cast<float>(2.0 * PhysicalUnits::GravitationalConstant
        * Comp->GetStellarState().AggregatedMassKg / (PhysicalUnits::SpeedOfLight * PhysicalUnits::SpeedOfLight));
    TestNearlyEqual(TEXT("physical r_s is 2GM/c^2"), PhysicalRs, ExpectedPhysicalRs, 1e-30f);
    TestTrue(TEXT("physical r_s positive"), PhysicalRs > 0.f);
    TestTrue(TEXT("game horizon keeps the gameplay scale"), PhysicalRs < GameHorizon);
    TestNearlyEqual(TEXT("game horizon unchanged MassKg*0.001"), GameHorizon,
        Comp->GetStellarState().AggregatedMassKg * StellarThresholds::Schwarzschild, 1e-4f);

    Comp->ReleaseFieldControllers();
    if (IsValid(Mover)) Mover->Destroy();
    TeardownFixtureWorld(World);
    return !HasAnyErrors();
}

// ---------------------------------------------------------------------------
// PHY-G2 derivation appendix (full version; the F3_GravityStatusRuntime file
// carries only a compact pointer here because its unity-blob byte budget is
// bounded - see the size contract in that file).
//
// A. Why the gravity-status velocity is exactly dG*T:
//    the old AddImpulse path applied m*dG*dt at grant time AND once more on
//    the first passive step, so the impulse train had N+1 applications for N
//    steps and no closed-form total. The controller path applies F = m*a for
//    exactly LifetimeS = 3.0 s of solver time: RemainingS decrements by the
//    actual Chaos step dt each OnPreSimulate, and the final step is
//    fractionally scaled by AppliedDtS/ActualDtS instead of shortening the
//    solver step. Total delta-v is a*LifetimeS = -10*3 = -30 m/s independent
//    of frame rate.
//
// B. Semi-implicit position sum (the ~45.75 m fall):
//    the solver integrates v += (F/m)*dt before x += v*dt, so after the k-th
//    force frame v_k = a*dt*k and x = dt*sum(v_k, k=1..180). With dt = 1/60 s
//    that is a*dt^2*(180*181/2) = 10*(1/3600)*16290 = 45.25 m; pump 181 adds
//    one constant-velocity drift frame of |v|*dt = 0.5 m.
//
// C. Energy ledger identities and the discretization bound:
//    the uniform profile phi(r) = -a.r makes StaticWork telescope, so closed
//    path work over the status equals m*a*x_end measured through the
//    callback's endpoint observations. For constant acceleration under
//    semi-implicit Euler,
//        x_end = a*dt^2*N(N+1)/2,  v_end = a*dt*N,
//        PathWork - DeltaK = m*a^2*dt^2*N/2 = 0.5*m*a^2*dt*T,
//    i.e. exactly 25 J for the 10 kg / 10 m/s^2 / 3 s fixture. The asserted
//    bound is that exact residual plus one joule of float slack - an empirical
//    fudge would hide real accounting defects.
//    SwitchingWork closes the ledger: activation at offset ~0 (center = body
//    at cast) contributes ~0; the terminal observation on the expiry step adds
//    -m*phi(x_end) = +m*a*x_end, giving |Switching - Path| ~ 0 (1e-6 relative),
//    the same closed-ledger identity SceneMatrix proves for the central field.
//    SampledForceWork = sum(F.v)*dt equals the telescoped path work up to the
//    O(1-f)*dt partial-step rounding of the final frame (< 1e-3 J), hence the
//    0.1 J bound.
//
// D. Reaction balance: per force step SupportImpulse = -F*dt; summed over the
//    status that is -m*a*T = -300 kg*m/s, cancelling the independently
//    measured body momentum m*v = -300 kg*m/s to 0.05 kg*m/s. A parallel
//    game-thread impulse path would leave an uncancelled m*a*dt residual.
//
// E. Terminal receipts: Output.bTerminal is produced exactly once per admitted
//    generation, on the expiry step's post-solve; post-expiry callbacks and
//    the game-side Cancel generation emit none. The component counts receipts
//    while polling; one granted status closes its ledger exactly once.
//
// F. Expiry contract: the game-side countdown mirrors the controller lifetime.
//    While GravityTimeRemaining > 0 each fixed step drains outputs (ledger,
//    terminal, reaction); at zero the delta clears and the generation is
//    cancelled, and the solver-side field has already spent its RemainingS -
//    R4 sees constant velocity afterwards.
//
// G. Refusal contract: non-simulating root, character owner, and a failed
//    FController::Start (wrong world, welded, attached, compound candidate)
//    all surface as bUnsupportedGravity before any status state is granted.
//    Player-owned bodies are skipped at admission and revoked on ownership
//    change (OwnershipRevocation test).
//
// H. Fixture teardown: FController holds a scene-solver reference and a world
//    pre-tick delegate. Transient fixture worlds never route EndPlay, so both
//    runtime tests call ReleaseFieldControllers() while the scene is alive;
//    production worlds release in EndPlay.
//
// I. Stellar controller (this file's S1-S4): the second owned controller is a
//    uniform field a = -9.81*GravityAmplification m/s^2 with a 30 s horizon,
//    re-Started when the amplification changes or the horizon closes. UE 5.8
//    has no rigid-body SetGravityScale (cloth/character only), so this is the
//    sanctioned force path for phased stellar gravity. The multiplier is
//    absolute: TickStellarPhysics evaluates amplification from (GeboCastCount,
//    Resonance, AggregatedMassKg) against the base StellarGravityZ input and
//    Starts with the full target; it never reads back the amplified
//    StellarField.Gravity output, so repeated ticks cannot exponentiate (S2).
//
// J. Evidence chain that the callback is the only force path:
//    R2 velocity exactly a*T (a grant-time impulse would add a*dt);
//    R6 reaction cancels momentum to 0.05 kg*m/s (a parallel impulse would
//    leave m*a*dt uncancelled); R4 constant velocity after expiry (a residual
//    game-side impulse train would keep adding a*dt per step). Reintroducing
//    a game-thread gravity impulse fails at least one of the three.

#endif // WITH_DEV_AUTOMATION_TESTS
