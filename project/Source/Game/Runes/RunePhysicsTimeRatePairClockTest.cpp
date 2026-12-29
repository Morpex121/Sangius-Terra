// G (TimeRate pair-clock) gate: Game.Runes.Physics.TimeRatePairClock.
// Proves: (a) a two-body process advances with ONE multiplier min(TimeRate_A,
// TimeRate_B) per step (A=1, B=0.5 -> exchange energy x0.5, F2b per-body
// transform progress x0.5); (b) true zero: either end TimeRate=0 -> no process
// advance; (c) division by TimeRate=0 is guarded (1e-4, divisions only);
// (d) the component clamp is [0,2] (0.05 floor removed, true zero reachable).
// Fixture idioms proven by RuneStellarRuntimeTest.cpp / RunePhysicsRuntimeTest.cpp.
// Unity: blob-unique TimeRateG names, no file-scope using-directive.

#include "RunePhysicsComponent.h"
#include "RunePhysicsWorldSubsystem.h"
#include "RunePhysicsTypes.h"
#include "RuneEffectSolver.h"
#include "RuneTypes.h"
#include "../Materials/MaterialProfile.h"
#include "../Materials/MaterialTransform.h"
#include "Misc/AutomationTest.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace TimeRateG
{
    static URunePhysicsComponent* SpawnPairBody(UWorld* World, const FVector& Location,
        UStaticMesh* Cube, float InTimeRate, AActor*& OutActor)
    {
        AActor* Actor = World->SpawnActor<AActor>();
        if (!Actor) return nullptr;
        UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(Actor, TEXT("TimeRateGBody"));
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
        Comp->SetStellarField(-9.81f, 293.15f, 0.5f, InTimeRate);
        OutActor = Actor;
        return Comp;
    }

    static float PairEnergy(URunePhysicsComponent* A, URunePhysicsComponent* B, float Dt)
    {
        return URuneEffectSolver::ComputeHeatExchange(A->GetTemperature(), B->GetTemperature(),
            A->GetProfile().GetEffectiveHeatCapacity(), B->GetProfile().GetEffectiveHeatCapacity(),
            A->GetProfile().GetEffectiveConductivity(), B->GetProfile().GetEffectiveConductivity(), Dt);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsTimeRatePairClockTest,
    "Game.Runes.Physics.TimeRatePairClock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRunePhysicsTimeRatePairClockTest::RunTest(const FString&)
{
    using namespace TimeRateG;
    const float Step = RunePhysicsTuning::FixedStepSeconds;

    // --- (d) clamp [0,2]; true zero reachable; no 0.05 floor -------------------
    TestNearlyEqual(TEXT("clamp negative to zero"), RunePhysicsTuning::TimeRateClamp(-1.f), 0.f, 1e-6f);
    TestNearlyEqual(TEXT("clamp keeps zero"), RunePhysicsTuning::TimeRateClamp(0.f), 0.f, 1e-6f);
    TestNearlyEqual(TEXT("clamp keeps small positive (no 0.05 floor)"), RunePhysicsTuning::TimeRateClamp(0.01f), 0.01f, 1e-6f);
    TestNearlyEqual(TEXT("clamp keeps mid"), RunePhysicsTuning::TimeRateClamp(0.5f), 0.5f, 1e-6f);
    TestNearlyEqual(TEXT("clamp keeps upper bound"), RunePhysicsTuning::TimeRateClamp(2.f), 2.f, 1e-6f);
    TestNearlyEqual(TEXT("clamp above to two"), RunePhysicsTuning::TimeRateClamp(5.f), 2.f, 1e-6f);

    // --- (a) pair-clock min, one multiplier ------------------------------------
    TestNearlyEqual(TEXT("pair min(1,0.5)"), RunePhysicsTuning::TimeRatePairClock(1.f, 0.5f), 0.5f, 1e-6f);
    TestNearlyEqual(TEXT("pair min symmetric"), RunePhysicsTuning::TimeRatePairClock(0.5f, 1.f), 0.5f, 1e-6f);
    TestNearlyEqual(TEXT("pair min(1,1) neutral"), RunePhysicsTuning::TimeRatePairClock(1.f, 1.f), 1.f, 1e-6f);
    TestNearlyEqual(TEXT("pair min(2,0.5)"), RunePhysicsTuning::TimeRatePairClock(2.f, 0.5f), 0.5f, 1e-6f);
    // --- (b) true zero at either end -------------------------------------------
    TestNearlyEqual(TEXT("pair zero A"), RunePhysicsTuning::TimeRatePairClock(0.f, 1.f), 0.f, 1e-6f);
    TestNearlyEqual(TEXT("pair zero B"), RunePhysicsTuning::TimeRatePairClock(1.f, 0.f), 0.f, 1e-6f);
    TestNearlyEqual(TEXT("pair zero both"), RunePhysicsTuning::TimeRatePairClock(0.f, 0.f), 0.f, 1e-6f);

    // --- (c) division guard: only divisions, 1e-4 floor -------------------------
    const float Guarded = RunePhysicsTuning::TimeRateSafeDivide(1.f, 0.f);
    TestTrue(TEXT("division by zero TimeRate is finite"), FMath::IsFinite(Guarded));
    TestNearlyEqual(TEXT("division by zero uses 1e-4 guard"), Guarded, 1.f / 1e-4f, 1.f);
    TestNearlyEqual(TEXT("division at 0.5 unguarded"), RunePhysicsTuning::TimeRateSafeDivide(1.f, 0.5f), 2.f, 1e-5f);
    TestNearlyEqual(TEXT("division at 2 unguarded"), RunePhysicsTuning::TimeRateSafeDivide(3.f, 2.f), 1.5f, 1e-5f);

    // --- (a/b) F2b per-body transform progress scaled by pair dt ----------------
    FMaterialProfile HalfWood = MakeWoodProfile();
    HalfWood.Temperature_K = 573.f;
    const float HalfClock = RunePhysicsTuning::TimeRatePairClock(1.f, 0.5f);
    TestFalse(TEXT("half-rate wood not done after 8 wall seconds"), ApplyMaterialTransform(HalfWood, 8.f * HalfClock));
    TestNearlyEqual(TEXT("half-rate progress is x0.5"), HalfWood.TransformProgressSeconds, 4.f, 1e-4f);
    TestTrue(TEXT("half-rate wood done after 10 wall seconds"), ApplyMaterialTransform(HalfWood, 2.f * HalfClock));
    TestEqual(TEXT("half-rate wood becomes charcoal"), HalfWood.MaterialName, FName(TEXT("Charcoal")));
    FMaterialProfile ZeroWood = MakeWoodProfile();
    ZeroWood.Temperature_K = 573.f;
    const float ZeroClock = RunePhysicsTuning::TimeRatePairClock(0.f, 1.f);
    TestFalse(TEXT("true-zero pair never transforms"), ApplyMaterialTransform(ZeroWood, 100.f * ZeroClock));
    TestNearlyEqual(TEXT("true-zero progress stays zero"), ZeroWood.TransformProgressSeconds, 0.f, 1e-6f);
    TestEqual(TEXT("true-zero wood stays wood"), ZeroWood.MaterialName, FName(TEXT("Wood")));

    // --- (d) component stellar clamp enforces [0,2] incl. true zero -------------
    URunePhysicsComponent* ClampComp = NewObject<URunePhysicsComponent>();
    ClampComp->SetStellarField(-9.81f, 293.15f, 0.5f, 5.f);
    ClampComp->TickStellarPhysics(Step);
    TestNearlyEqual(TEXT("component clamps above to 2"), ClampComp->GetStellarField().TimeRate, 2.f, 1e-6f);
    ClampComp->SetStellarField(-9.81f, 293.15f, 0.5f, 0.f);
    ClampComp->TickStellarPhysics(Step);
    TestNearlyEqual(TEXT("component true zero reachable"), ClampComp->GetStellarField().TimeRate, 0.f, 1e-6f);
    ClampComp->SetStellarField(-9.81f, 293.15f, 0.5f, 0.01f);
    ClampComp->TickStellarPhysics(Step);
    TestNearlyEqual(TEXT("component keeps rate below old 0.05 floor"), ClampComp->GetStellarField().TimeRate, 0.01f, 1e-6f);

    // --- (a/b) StepWorld integration: contact heat exchange on a real pair ------
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("engine fixture mesh"), Cube)) return false;
    UWorld::InitializationValues IV;
    IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
        .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("TimeRateGWorld"),
        nullptr, true, ERHIFeatureLevel::Num, &IV);
    if (!TestNotNull(TEXT("fixture world"), World)) return false;
    if (!GEngine) { World->DestroyWorld(false); return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    FPhysScene_Chaos* Scene = World->GetPhysicsScene();
    if (!TestNotNull(TEXT("real Chaos scene"), Scene)) { World->DestroyWorld(false); return false; }
    URunePhysicsWorldSubsystem* Sub = World->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestNotNull(TEXT("coordinator subsystem"), Sub)) { World->DestroyWorld(false); return false; }

    AActor *ActorA1 = nullptr, *ActorB1 = nullptr, *ActorA2 = nullptr, *ActorB2 = nullptr;
    // LOG-47: both pairs must sit INSIDE the NEAR sim-LOD tier (< SimLodNearUU
    // from the reference/origin): contact exchange is a NEAR-tier cost. The old
    // z=5000 sat exactly on the boundary (Medium) and x=50000 was Far, so the
    // exchange gate added with sim-LOD skipped these pairs. Asserts unchanged.
    URunePhysicsComponent* A1 = SpawnPairBody(World, FVector(0.f, 0.f, 1000.f), Cube, 1.f, ActorA1);
    URunePhysicsComponent* B1 = SpawnPairBody(World, FVector(150.f, 0.f, 1000.f), Cube, 0.5f, ActorB1);
    URunePhysicsComponent* A2 = SpawnPairBody(World, FVector(0.f, 4000.f, 1000.f), Cube, 1.f, ActorA2);
    URunePhysicsComponent* B2 = SpawnPairBody(World, FVector(150.f, 4000.f, 1000.f), Cube, 1.f, ActorB2);
    if (!TestNotNull(TEXT("pair bodies spawned"), A1) || !TestNotNull(TEXT("pair bodies spawned"), B1)
        || !TestNotNull(TEXT("pair bodies spawned"), A2) || !TestNotNull(TEXT("pair bodies spawned"), B2))
    { World->DestroyWorld(false); return false; }

    const FVector ZeroGravity = FVector::ZeroVector;
    Scene->SetUpForFrame(&ZeroGravity, Step, 0, 1, Step, 1, false);
    Scene->StartFrame();
    Scene->WaitPhysScenes();
    Scene->EndFrame();

    // Hot ends at 393.15 K; ambient matched so relaxation cannot pollute the
    // exchange measurement. Cold ends stay at the 293.15 K default ambient.
    A1->ApplyContactHeatDelta(100.f); A1->AmbientTemperature = A1->GetTemperature();
    A2->ApplyContactHeatDelta(100.f); A2->AmbientTemperature = A2->GetTemperature();

    // Six fixed steps: the broadphase refresh (0.1 s period) lands on step 6.
    for (int32 K = 0; K < 6; ++K) Sub->Tick(Step);
    TestEqual(TEXT("two contact pairs cached"), Sub->GetActivePairCount(), 2);
    if (Sub->GetActivePairCount() != 2) { World->DestroyWorld(false); return false; }

    // Neutralize relaxation for the measurement step, then one exact StepWorld.
    A1->AmbientTemperature = A1->GetTemperature(); B1->AmbientTemperature = B1->GetTemperature();
    A2->AmbientTemperature = A2->GetTemperature(); B2->AmbientTemperature = B2->GetTemperature();
    const float TA1 = A1->GetTemperature(), TB1 = B1->GetTemperature();
    const float ExpectedHalf = PairEnergy(A1, B1, Step * 0.5f);
    const float ExpectedFull = PairEnergy(A2, B2, Step);
    Sub->Tick(Step);
    const float MeasuredHalf = A1->GetLastContactHeatDiagnostics().TransferGameplayEnergy;
    const float MeasuredFull = A2->GetLastContactHeatDiagnostics().TransferGameplayEnergy;
    TestTrue(TEXT("half-rate pair actually exchanges"), FMath::Abs(MeasuredHalf) > 1e-6f);
    TestNearlyEqual(TEXT("pair-clock min: exchange energy x0.5"), MeasuredHalf, ExpectedHalf, 1e-5f);
    TestNearlyEqual(TEXT("neutral pair unchanged x1"), MeasuredFull, ExpectedFull, 1e-5f);
    const float Ca = A1->GetProfile().GetEffectiveHeatCapacity();
    TestNearlyEqual(TEXT("half-rate energy applied once to A"), A1->GetTemperature(), TA1 - MeasuredHalf / Ca, 1e-4f);
    TestNearlyEqual(TEXT("half-rate energy applied once to B"), B1->GetTemperature(), TB1 + MeasuredHalf / Ca, 1e-4f);

    // --- (b) true zero end freezes the pair process in StepWorld ----------------
    B1->SetStellarField(-9.81f, 293.15f, 0.5f, 0.f);
    A1->AmbientTemperature = A1->GetTemperature(); B1->AmbientTemperature = B1->GetTemperature();
    const float FrozenTA = A1->GetTemperature(), FrozenTB = B1->GetTemperature();
    const float FrozenDiag = A1->GetLastContactHeatDiagnostics().TransferGameplayEnergy;
    const float BeforeA2 = A2->GetLastContactHeatDiagnostics().TransferGameplayEnergy;
    Sub->Tick(Step);
    TestNearlyEqual(TEXT("true-zero pair records no new transfer"),
        A1->GetLastContactHeatDiagnostics().TransferGameplayEnergy, FrozenDiag, 1e-9f);
    TestNearlyEqual(TEXT("true-zero pair A temperature frozen"), A1->GetTemperature(), FrozenTA, 1e-6f);
    TestNearlyEqual(TEXT("true-zero pair B temperature frozen"), B1->GetTemperature(), FrozenTB, 1e-6f);
    TestTrue(TEXT("neutral pair still advances while other pair is frozen"),
        FMath::Abs(A2->GetLastContactHeatDiagnostics().TransferGameplayEnergy - BeforeA2) > 1e-8f);
    TestNearlyEqual(TEXT("zero TimeRate survives the stellar clamp"), B1->GetStellarField().TimeRate, 0.f, 1e-6f);

    // --- teardown: controllers hold scene references; EndPlay never routes here -
    URunePhysicsComponent* All[] = { A1, B1, A2, B2 };
    for (URunePhysicsComponent* Comp : All) if (IsValid(Comp)) Comp->ReleaseFieldControllers();
    for (AActor* Actor : { ActorA1, ActorB1, ActorA2, ActorB2 }) if (IsValid(Actor)) Actor->Destroy();
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
