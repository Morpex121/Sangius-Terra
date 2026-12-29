// PHY-G2: Game.Runes.Physics.F3_GravityStatusRuntime - the gravity-delta status
// of URunePhysicsComponent proven on a real simulating primitive through the
// production RuneFieldChaos::FController path; no game-thread AddImpulse path
// exists for it. Cast [Gebo 2.0] -> dG=(0,0,-10) m/s^2 as a uniform field
// (phi=-a*r) centered on the body for 3 s; expected v = dG*T = -30 m/s, fall
// ~45.75 m, |PathWork - kinetic| <= 0.5*m*a^2*dt*T + 1 J, reaction balances
// measured momentum. Derivations: appendix in RuneStellarRuntimeTest.cpp.
// UNITY SIZE CONTRACT: bUseAdaptiveUnityBuild=false groups blobs at 384 KiB;
// this file must stay <= 16391 bytes or RuneRoomContact.Test.cpp's file-scope
// using-directive leaks into blob 5 (foreign C2872). Do not grow it.

#include "RunePhysicsComponent.h"
#include "RunePhysicsWorldSubsystem.h"
#include "RuneTypes.h"
#include "Misc/AutomationTest.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace RuneF3Rt
{
    static URunePhysicsComponent* SpawnSimulatingMover(UWorld* World, const FVector& Location,
        UStaticMesh* Cube, AActor*& OutActor)
    {
        AActor* Actor = World->SpawnActor<AActor>();
        if (!Actor) return nullptr;
        UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(Actor, TEXT("RuneBody"));
        Actor->SetRootComponent(Body);
        Body->SetStaticMesh(Cube);
        Body->SetWorldLocation(Location);
        Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
        Body->SetEnableGravity(false);
        Body->SetLinearDamping(0.0f);
        Body->SetAngularDamping(0.0f);
        Body->RegisterComponent();
        Body->SetSimulatePhysics(true);
        Body->SetMassOverrideInKg(NAME_None, 10.0f, true);
        URunePhysicsComponent* Comp = URunePhysicsComponent::AddToActor(Actor, EMaterialType::Metal, 0.0f);
        if (!Comp) { Actor->Destroy(); return nullptr; }
        if (!Actor->HasActorBegunPlay()) Actor->DispatchBeginPlay();
        OutActor = Actor;
        return Comp;
    }
    static URunePhysicsComponent* SpawnStaticDummy(UWorld* World, const FVector& Location,
        const FString& DebugName, AActor*& OutActor)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Params.Name = *DebugName;
        AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(),
            FTransform(FRotator::ZeroRotator, Location), Params);
        if (!Actor) return nullptr;
        UBoxComponent* Box = NewObject<UBoxComponent>(Actor, TEXT("RuneBounds"));
        Box->SetBoxExtent(FVector(50.0f, 50.0f, 50.0f));
        Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Actor->SetRootComponent(Box);
        Box->RegisterComponent();
        Box->SetWorldLocation(Location);
        URunePhysicsComponent* Comp = URunePhysicsComponent::AddToActor(Actor, EMaterialType::Stone, 0.0f);
        if (!Comp) { Actor->Destroy(); return nullptr; }
        if (!Actor->HasActorBegunPlay()) Actor->DispatchBeginPlay();
        OutActor = Actor;
        return Comp;
    }
    static FRuneCastOutcome CastGebo(URunePhysicsComponent* Comp, float Magnitude)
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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePhysicsGravityRuntimeTest,
    "Game.Runes.Physics.F3_GravityStatusRuntime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRunePhysicsGravityRuntimeTest::RunTest(const FString&)
{
    using namespace RuneF3Rt;
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("engine fixture mesh"), Cube)) return false;
    UWorld::InitializationValues IV;
    IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
        .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("RuneF3RtWorld"),
        nullptr, true, ERHIFeatureLevel::Num, &IV);
    if (!TestNotNull(TEXT("fixture world"), World)) return false;
    if (!GEngine) { World->DestroyWorld(false); return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    FPhysScene_Chaos* Scene = World->GetPhysicsScene();
    if (!TestNotNull(TEXT("real Chaos scene"), Scene)) { World->DestroyWorld(false); return false; }
    URunePhysicsWorldSubsystem* Sub = World->GetSubsystem<URunePhysicsWorldSubsystem>();
    if (!TestNotNull(TEXT("coordinator subsystem exists"), Sub)) { World->DestroyWorld(false); return false; }
    TestEqual(TEXT("coordinator starts empty"), Sub->GetRegisteredComponentCount(), 0);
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
    URunePhysicsComponent* MoverComp = SpawnSimulatingMover(World, FVector(0.0f, 0.0f, 5000.0f), Cube, Mover);
    if (!TestNotNull(TEXT("mover actor spawned"), Mover)) { World->DestroyWorld(false); return false; }
    if (!TestNotNull(TEXT("mover rune component"), MoverComp)) { World->DestroyWorld(false); return false; }
    TestEqual(TEXT("mover registered through BeginPlay"), Sub->GetRegisteredComponentCount(), 1);
    UStaticMeshComponent* MoverBody = Cast<UStaticMeshComponent>(Mover->GetRootComponent());
    if (!TestNotNull(TEXT("mover root is the primitive"), MoverBody)) { World->DestroyWorld(false); return false; }
    TestTrue(TEXT("mover actually simulating"), MoverBody->IsSimulatingPhysics());
    TestTrue(TEXT("mover mass override is 10 kg"),
        FMath::IsNearlyEqual(MoverBody->GetMass(), 10.0f, 1e-3f));
    ChaosFrame(); // publish the registered proxy before the impulse train
    const FRuneCastOutcome Granted = CastGebo(MoverComp, 2.0f);
    TestFalse(TEXT("cast not rejected"), Granted.bRejected);
    TestTrue(TEXT("gravity status granted"), Granted.bGravityApplied);
    TestFalse(TEXT("no unsupported flag on simulating body"), Granted.bUnsupportedGravity);
    TestTrue(TEXT("known local delta -10 m/s^2"),
        FMath::IsNearlyEqual(MoverComp->GetGravityDelta(), -10.0f, 1e-4f));
    const FRuneMomentumDiagnostics& GrantDiag = MoverComp->GetLastMomentumDiagnostics();
    TestTrue(TEXT("grant diagnostic mass known"), GrantDiag.bMassKnown);
    TestTrue(TEXT("grant diagnostic mass is the override"),
        FMath::IsNearlyEqual(GrantDiag.MassKg, 10.0f, 1e-3f));
    TestTrue(TEXT("grant diagnostic m*dg*dt"),
        FMath::IsNearlyEqual(GrantDiag.GravityImpulseKgMs.Z, 10.0f * -10.0f * Step, 1e-3f));
    TestEqual(TEXT("one Gebo cast counted exactly once"),
        MoverComp->GetStellarState().GeboCastCount, 1);
    const FVector StartLoc = MoverBody->GetComponentLocation();
    for (int32 K = 0; K < 181; ++K)
    {
        Sub->Tick(Step);
        ChaosFrame();
    }
    const FVector VelocityMs = MoverBody->GetPhysicsLinearVelocity()
        * RunePhysicsTuning::UEMetersPerCentimeter;
    const float DeltaZCm = MoverBody->GetComponentLocation().Z - StartLoc.Z;
    const FRuneMomentumDiagnostics& LastDiag = MoverComp->GetLastMomentumDiagnostics();
    const RuneFieldStepSI::FLedger& Ledger = MoverComp->GetLastFieldLedger();
    const FVector& ReactionKgMs = MoverComp->GetFieldReactionImpulseKgMs();
    UE_LOG(LogTemp, Warning, TEXT("[F3RT] v=(%.3f,%.3f,%.3f) m/s dz=%.1f cm pathJ=%.4f sampledJ=%.4f switchJ=%.4f reactionZ=%.4f"),
        VelocityMs.X, VelocityMs.Y, VelocityMs.Z, DeltaZCm,
        Ledger.PathWorkJ, Ledger.SampledForceWorkJ, Ledger.SwitchingWorkJ, ReactionKgMs.Z);
    TestTrue(TEXT("final Z velocity exactly dG*T = -30 m/s"),
        VelocityMs.Z < -29.75f && VelocityMs.Z > -30.25f);
    TestTrue(TEXT("no lateral drift"),
        FMath::Abs(VelocityMs.X) < 0.05f && FMath::Abs(VelocityMs.Y) < 0.05f);
    TestTrue(TEXT("body really fell ~45.75 m"), DeltaZCm < -4525.0f && DeltaZCm > -4625.0f);
    const float TotalMomentumKgMs = 10.0f * VelocityMs.Z;
    TestTrue(TEXT("total impulse ~ m*dG*T = -300 kg*m/s"),
        TotalMomentumKgMs < -299.0f && TotalMomentumKgMs > -301.0f);
    TestTrue(TEXT("grant diagnostic retained through the pump"),
        FMath::IsNearlyEqual(LastDiag.GravityImpulseKgMs.Z, 10.0f * -10.0f * Step, 1e-3f));
    TestEqual(TEXT("one expiry receipt only"), MoverComp->GetFieldTerminalReceipts(), 1u);    TestTrue(TEXT("closed switching work equals path work"),
        FMath::Abs(Ledger.SwitchingWorkJ - Ledger.PathWorkJ) < 1e-6 + 1e-9 * FMath::Abs(Ledger.PathWorkJ));
    TestTrue(TEXT("sampled work bounded against endpoint work"),
        FMath::Abs(Ledger.PathWorkJ - Ledger.SampledForceWorkJ) < 0.1);
    const double KineticDeltaJ = 0.5 * 10.0 * FMath::Square((double)VelocityMs.Z);
    const double DiscretizationBoundJ = 0.5 * 10.0 * FMath::Square(10.0) * (double)Step * 3.0 + 1.0;
    TestTrue(TEXT("endpoint work vs measured kinetic energy within discretization bound"),
        FMath::Abs(Ledger.PathWorkJ - KineticDeltaJ) < DiscretizationBoundJ);
    const FVector MeasuredMomentumKgMs = VelocityMs * 10.0f;
    TestTrue(TEXT("reaction balances independently measured momentum"),
        FVector::Dist(ReactionKgMs, -MeasuredMomentumKgMs) < 0.05f);
    TestTrue(TEXT("status delta cleared at expiry"),
        FMath::IsNearlyEqual(MoverComp->GetGravityDelta(), 0.0f, 1e-6f));
    const FVector SettledVelocity = MoverBody->GetPhysicsLinearVelocity();
    for (int32 K = 0; K < 30; ++K)
    {
        Sub->Tick(Step);
        ChaosFrame();
    }
    const FVector AfterVelocity = MoverBody->GetPhysicsLinearVelocity();
    TestTrue(TEXT("velocity constant after expiry (no residual force)"),
        FVector::Dist(SettledVelocity, AfterVelocity) < 2.0f);
    AActor* StaticActor = nullptr;
    URunePhysicsComponent* StaticComp = SpawnStaticDummy(World,
        FVector(20000.0f, 0.0f, 5000.0f), TEXT("RuneF3Rt_Static"), StaticActor);
    if (!TestNotNull(TEXT("static dummy spawned"), StaticComp)) { World->DestroyWorld(false); return false; }
    const FRuneCastOutcome StaticOutcome = CastGebo(StaticComp, 2.0f);
    TestFalse(TEXT("static: gravity not applied"), StaticOutcome.bGravityApplied);
    TestTrue(TEXT("static: unsupported flagged"), StaticOutcome.bUnsupportedGravity);
    TestTrue(TEXT("static: no status granted"),
        FMath::IsNearlyEqual(StaticComp->GetGravityDelta(), 0.0f, 1e-6f));
    AActor* CharActor = World->SpawnActor<ACharacter>(
        FVector(20000.0f, 20000.0f, 5000.0f), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("character spawned"), CharActor)) { World->DestroyWorld(false); return false; }
    URunePhysicsComponent* CharComp = URunePhysicsComponent::AddToActor(
        CharActor, EMaterialType::Stone, 0.0f);
    if (!TestNotNull(TEXT("character rune component"), CharComp))
    {
        CharActor->Destroy();
        World->DestroyWorld(false);
        return false;
    }
    if (!CharActor->HasActorBegunPlay()) CharActor->DispatchBeginPlay();
    const FRuneCastOutcome CharOutcome = CastGebo(CharComp, 2.0f);
    TestFalse(TEXT("character: gravity not applied"), CharOutcome.bGravityApplied);
    TestTrue(TEXT("character: unsupported flagged"), CharOutcome.bUnsupportedGravity);
    TestTrue(TEXT("character: no status granted"),
        FMath::IsNearlyEqual(CharComp->GetGravityDelta(), 0.0f, 1e-6f));
    if (IsValid(MoverComp)) MoverComp->ReleaseFieldControllers();
    if (IsValid(Mover)) Mover->Destroy();
    if (IsValid(StaticActor)) StaticActor->Destroy();
    if (IsValid(CharActor)) CharActor->Destroy();
    World->DestroyWorld(false);
    GEngine->DestroyWorldContext(World);
    UE_LOG(LogTemp, Warning, TEXT("[F3RT] SUMMARY: gravity status runtime test complete"));
    return !HasAnyErrors();
}
#endif // WITH_DEV_AUTOMATION_TESTS
