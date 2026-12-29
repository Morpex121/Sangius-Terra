#include "Misc/AutomationTest.h"
#include "RuneCaptureChaosSample.h"
#include "RuneCaptureStaticMeshBounds.h"
#include "RunePhysicsSceneSubsystem.h"
#include "RunePlayerBodyExclusion.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "RuneCaptureJournalSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PBDRigidsSolver.h"
#include "Chaos/PhysicsObjectInterface.h"
#include "Chaos/PhysicsObjectInternalInterface.h"
#include "Chaos/PBDRigidsEvolutionGBF.h"
#include <atomic>

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneCaptureRetirementTest, "Game.Runes.Capture.OwnerRetirementScene",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneCaptureRetirementTest::RunTest(const FString&)
{
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("fixture mesh"), Cube)) { return false; }
    UWorld::InitializationValues IV;
    IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
        .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true,
        ERHIFeatureLevel::Num, &IV);
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
    Instance->AddToRoot();
    Instance->InitializeStandalone();
    UWorld* DummyWorld = Instance->GetWorld();
    GEngine->GetWorldContextFromWorldChecked(DummyWorld).SetCurrentWorld(World);
    World->SetGameInstance(Instance);
    DummyWorld->DestroyWorld(false);
    auto* Journal = Instance->GetSubsystem<URuneCaptureJournalSubsystem>();
    if (!TestNotNull(TEXT("GameInstance journal"), Journal)) { return false; }
    FPhysScene_Chaos* Scene = World->GetPhysicsScene();
    if (!TestNotNull(TEXT("scene"), Scene)) { World->DestroyWorld(false); return false; }
    AActor* Actor = World->SpawnActor<AActor>();
    auto MakeBody = [&](FVector Position)
    {
        UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(Actor);
        Body->SetStaticMesh(Cube);
        Body->SetWorldLocation(Position);
        Body->SetEnableGravity(false);
        Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
        Body->RegisterComponent();
        Body->SetSimulatePhysics(true);
        return Body;
    };
    UStaticMeshComponent* Inside = MakeBody(FVector(0, 0, 200));
    UStaticMeshComponent* Outside = MakeBody(FVector(200, 0, 200));
    UPhysicsConstraintComponent* Owner = NewObject<UPhysicsConstraintComponent>(Actor);
    Owner->SetWorldLocation(FVector(100, 0, 200));
    Owner->SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Locked, 0);
    Owner->SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Locked, 0);
    Owner->SetAngularTwistLimit(EAngularConstraintMotion::ACM_Free, 0);
    Owner->RegisterComponent();
    Owner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    const FVector Gravity = FVector::ZeroVector;
    auto Step = [&]()
    {
        Scene->SetUpForFrame(&Gravity, 1.0f / 60, 0, 1, 1.0f / 60, 1, false);
        Scene->StartFrame();
        Scene->WaitPhysScenes();
        Scene->EndFrame();
    };
    Step();
    TestTrue(TEXT("real hinge has live GT constraint instance"), Owner->ConstraintInstance.IsValidConstraintInstance());
    struct FObservation
    {
        bool NoLinksBefore = true;
        bool NoLinksAfter = false;
        bool NullRefused = false;
        int32 Before = -1;
        int32 After = -1;
        uint64 Operation = 0;
    };
    TSharedRef<FObservation, ESPMode::ThreadSafe> Observation = MakeShared<FObservation, ESPMode::ThreadSafe>();
    Chaos::FPhysicsSolver* Solver = Scene->GetSolver();
    const auto SourceObject = Inside->GetPhysicsObjectByName(NAME_None);
    Solver->EnqueueCommandImmediate([Observation, Solver, SourceObject]()
    {
        Observation->Before = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
    });
    Step();
    Solver->EnqueueCommandImmediate([Observation, SourceObject]()
    {
        Observation->NoLinksBefore = RuneCaptureChaos::HasNoPersistentConstraintsInternal(SourceObject);
        Observation->NullRefused = !RuneCaptureChaos::HasNoPersistentConstraintsInternal(nullptr);
    });
    Step();
    TestFalse(TEXT("PT guard refuses connected source"), Observation->NoLinksBefore);
    TestTrue(TEXT("PT guard refuses missing source"), Observation->NullRefused);
    TestEqual(TEXT("real hinge present on PT"), Observation->Before, 1);
    // Cube inertia is isotropic: this fixture can use its local diagonal in world axes.
    // Measure kinetic residual only; last-reported reaction is not joint work.
    auto KineticJ = [](UStaticMeshComponent* Body)
    {
        const FVector V = Body->GetPhysicsLinearVelocity();
        const FVector W = Body->GetPhysicsAngularVelocityInRadians();
        const FVector I = Body->GetInertiaTensor();
        return 0.5e-4 * (Body->GetMass() * V.SizeSquared() +
            I.X * W.X * W.X + I.Y * W.Y * W.Y + I.Z * W.Z * W.Z);
    };
    Inside->SetPhysicsLinearVelocity(FVector(0, 150, 0));
    Outside->SetPhysicsLinearVelocity(FVector(0, -50, 0));
    Step();
    FVector ReactionForceUE, ReactionTorqueUE;
    Owner->GetConstraintForce(ReactionForceUE, ReactionTorqueUE);
    TestFalse(TEXT("live hinge force finite"), ReactionForceUE.ContainsNaN());
    TestFalse(TEXT("live hinge torque finite"), ReactionTorqueUE.ContainsNaN());
    TestTrue(TEXT("driven hinge reports reaction"),
        ReactionForceUE.SizeSquared() + ReactionTorqueUE.SizeSquared() > 0);
    const double BeforeReleaseJ = KineticJ(Inside) + KineticJ(Outside);

    // Bind the real hinge to the production GT owner bridge. These fixture
    // identities do not certify solver quiescence or authorize aggregate commit.
    struct FSceneBinding final : RunePhysicsSceneIdentity::IBodySourceBinding
    {
        RunePhysicsSceneIdentity::FBodyDescriptor Value;
        TWeakObjectPtr<UStaticMeshComponent> Component;
        bool Describe(RunePhysicsSceneIdentity::FBodyDescriptor& Out, FString&) const override
        { Out = Value; return true; }
        bool Revalidate(const RunePhysicsSceneIdentity::FBodyDescriptor& In, FString&) const override
        { return In == Value && Component.IsValid(); }
        bool RevalidateComponent(const UStaticMeshComponent& In,
            const RunePhysicsSceneIdentity::FBodyDescriptor& Desc, FString& Error) const override
        { return Component.Get() == &In && Revalidate(Desc, Error); }
    };
    struct FScenePolicy final : RunePhysicsSceneIdentity::ICaptureFieldEligibility
    {
        bool Evaluate(const RunePhysicsSceneIdentity::FSourceAuthority&, bool& Eligible, FString&) const override
        { Eligible = true; return true; }
    };
    auto* Registry = World->GetSubsystem<URunePhysicsSceneSubsystem>();
    if (!TestNotNull(TEXT("live hinge registry"), Registry))
    { World->DestroyWorld(false); return false; }
    FString BridgeError;
    RunePhysicsSceneIdentity::FSourceAuthority InsideAuthority, OutsideAuthority;
    auto EnrollEndpoint = [&](UStaticMeshComponent* Component, uint64 Id,
        RunePhysicsSceneIdentity::FSourceAuthority& Out)
    {
        auto Binding = MakeShared<FSceneBinding>();
        Binding->Component = Component;
        Binding->Value = {FGuid::NewGuid(), Id, Id, 0, 1, 1, Id};
        return Registry->Enroll(Binding, Out, BridgeError);
    };
    TestTrue(TEXT("enroll live inside"), EnrollEndpoint(Inside, 1, InsideAuthority));
    TestTrue(TEXT("enroll live outside"), EnrollEndpoint(Outside, 2, OutsideAuthority));
    Outside->DestroyPhysicsState();
    TestFalse(TEXT("registration refuses missing endpoint solver"),
        Registry->RegisterCaptureLink(1, Owner, InsideAuthority.Handle, OutsideAuthority.Handle, BridgeError));
    TestEqual(TEXT("registration solver refusal reason"), BridgeError,
        FString(TEXT("CaptureLinkSolverMismatchOrMissing")));
    TestTrue(TEXT("registration refusal preserves source"), Inside->IsSimulatingPhysics());
    Outside->RecreatePhysicsState();
    Owner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    Step();
    TestTrue(TEXT("register live hinge"), Registry->RegisterCaptureLink(1, Owner,
        InsideAuthority.Handle, OutsideAuthority.Handle, BridgeError));
    TestTrue(TEXT("register live field"), Registry->RegisterCaptureField(1,
        MakeShared<FScenePolicy>(), BridgeError));
    RunePhysicsSceneIdentity::FCapturePermit Permit;
    RuneCaptureOwnerBridge::FReservation Reservation;
    RuneCaptureOwnerBridge::FLinkSnapshot Snapshot;
    TestTrue(TEXT("prepare live hinge"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
    TestTrue(TEXT("reserve live hinge"), Registry->ReserveCaptureOwner(Permit, 42, Reservation, BridgeError));
    TestTrue(TEXT("snapshot live hinge"), Registry->SnapshotCaptureLinks(Reservation, Snapshot, BridgeError));
    if (!TestEqual(TEXT("one live hinge certificate"), Snapshot.LiveJoints.Num(), 1))
    { World->DestroyWorld(false); return false; }
    TestTrue(TEXT("certificate observes live joint"), Snapshot.LiveJoints[0]);
    TestTrue(TEXT("source uses retirement solver"),
        Chaos::FPhysicsObjectInterface::GetSolver(Inside->GetPhysicsObjectByName(NAME_None)) == Solver);
    TestTrue(TEXT("outside endpoint uses retirement solver"),
        Chaos::FPhysicsObjectInterface::GetSolver(Outside->GetPhysicsObjectByName(NAME_None)) == Solver);
    Outside->DestroyPhysicsState();
    RuneCaptureOwnerBridge::FLinkSnapshot MissingEndpointSnapshot;
    TestFalse(TEXT("missing endpoint physics refuses certificate before release"),
        Registry->SnapshotCaptureLinks(Reservation, MissingEndpointSnapshot, BridgeError));
    TestFalse(TEXT("refused certificate retains reversible ownership"),
        Registry->HasReleasedCaptureLinks(Reservation));
    Outside->RecreatePhysicsState();
    Owner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    Step();
    TestTrue(TEXT("restored endpoint refreshes certificate"),
        Registry->SnapshotCaptureLinks(Reservation, Snapshot, BridgeError));
    TestTrue(TEXT("production bridge releases live hinge"),
        Registry->ReleaseCaptureLinksOnGameThread(Snapshot, BridgeError));
    TestTrue(TEXT("release retains ownership"), Registry->HasReleasedCaptureLinks(Reservation));
    TestFalse(TEXT("irreversible release cannot abort"), Registry->ReleaseCaptureOwner(Reservation));
    TestFalse(TEXT("GT owner release invalidates joint instance"), Owner->ConstraintInstance.IsValidConstraintInstance());
    Solver->EnqueueCommandImmediate([Observation, Solver]()
    {
        Observation->After = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
        Observation->Operation = 42;
    });
    TestTrue(TEXT("queue production fence"), Registry->QueueCaptureRetirementFence(Reservation, BridgeError));
    TestFalse(TEXT("production enqueue is not completion"), Registry->IsCaptureRetirementFenceComplete(Reservation));
    TestTrue(TEXT("duplicate fence enqueue"), Registry->QueueCaptureRetirementFence(Reservation, BridgeError));
    TestEqual(TEXT("enqueue is not acknowledgement"), Observation->Operation, uint64(0));
    Step();
    TestEqual(TEXT("same solver completion identity"), Observation->Operation, uint64(42));
    TestTrue(TEXT("production fence observed"), Registry->IsCaptureRetirementFenceComplete(Reservation));
    auto WrongReservation = Reservation;
    ++WrongReservation.Generation;
    TestFalse(TEXT("stale generation cannot observe completion"), Registry->IsCaptureRetirementFenceComplete(WrongReservation));
    Solver->EnqueueCommandImmediate([Observation, SourceObject]()
    {
        Observation->NoLinksAfter = RuneCaptureChaos::HasNoPersistentConstraintsInternal(SourceObject);
    });
    Step();
    TestTrue(TEXT("PT guard accepts source after hinge retirement"), Observation->NoLinksAfter);
    TestEqual(TEXT("hinge retired before completion"), Observation->After, 0);
    const double AfterReleaseJ = KineticJ(Inside) + KineticJ(Outside);
    TestTrue(TEXT("measured endpoint kinetic energy finite"),
        FMath::IsFinite(BeforeReleaseJ) && FMath::IsFinite(AfterReleaseJ));
    AddInfo(FString::Printf(TEXT("Hinge residual: before=%.12g J after=%.12g J delta=%.12g J; last force=(%s) torque=(%s) UE units; includes post-release solver steps, not joint work or exact conservation"),
        BeforeReleaseJ, AfterReleaseJ, AfterReleaseJ - BeforeReleaseJ,
        *ReactionForceUE.ToString(), *ReactionTorqueUE.ToString()));

    TestTrue(TEXT("outside endpoint survives"), IsValid(Outside) && Outside->IsSimulatingPhysics());
    TestTrue(TEXT("source preserved pending capture"), IsValid(Inside) && Inside->IsSimulatingPhysics());
    UStaticMeshComponent* CaptureSource = MakeBody(FVector(0, 400, 200));
    Step();
    RunePhysicsSceneIdentity::FSourceAuthority CaptureAuthority;
    TestTrue(TEXT("enroll independent capture source"), EnrollEndpoint(CaptureSource, 3, CaptureAuthority));
    RunePhysicsSceneIdentity::FCapturePermit CapturePermit;
    RuneAggregateSI::FBody Authored;
    RuneAggregateSI::UniformBox(CaptureSource->GetMass(), {1, 1, 1}, 7, Authored);
    RuneAggregateSI::FAggregate Aggregate;
    const double CaptureMass = CaptureSource->GetMass();
    TestTrue(TEXT("independent source capture permit"),
        Registry->PrepareCapture(CaptureAuthority.Handle, CapturePermit, BridgeError));
    TestTrue(TEXT("production capture after retirement acknowledgement"),
        Registry->RequestDoorCapture(CapturePermit, 142, CaptureSource, Authored, BridgeError));
    TestTrue(TEXT("capture enqueue preserves simulation"), CaptureSource->IsSimulatingPhysics());
    Step();
    TestFalse(TEXT("capture requires fresh source boundary"),
        Registry->FinalizeDoorCapture(142, Aggregate, BridgeError));
    Step();
    TestTrue(TEXT("capture publishes after PT commit"),
        Registry->FinalizeDoorCapture(142, Aggregate, BridgeError));
    TestFalse(TEXT("P3 door end-to-end: acknowledged source must no longer simulate freely"),
        CaptureSource->IsSimulatingPhysics());
    TestEqual(TEXT("capture disables collision"), CaptureSource->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
    TestEqual(TEXT("independent capture publishes source mass"), Aggregate.Body.MassKg, CaptureMass);
    TestTrue(TEXT("duplicate capture publication is idempotent"),
        Registry->FinalizeDoorCapture(142, Aggregate, BridgeError));
    TestEqual(TEXT("journal publishes independent source once"), Journal->PublishedCount(), 1);
    TestEqual(TEXT("journal retains independent source mass once"), Journal->PublishedMassKg(), CaptureMass);
    TestTrue(TEXT("chain source remains independent and simulated"), Inside->IsSimulatingPhysics());
    // Two boundary links around one admitted body: releasing one must not
    // accidentally retire the other or consume either external endpoint.
    UStaticMeshComponent* OtherOutside = MakeBody(FVector(-200, 0, 200));
    UPhysicsConstraintComponent* LeftOwner = NewObject<UPhysicsConstraintComponent>(Actor);
    LeftOwner->SetWorldLocation(FVector(-100, 0, 200));
    LeftOwner->RegisterComponent();
    LeftOwner->SetConstrainedComponents(OtherOutside, NAME_None, Inside, NAME_None);
    Owner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    Solver->EnqueueCommandImmediate([Observation, Solver]()
    {
        Observation->Before = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
    });
    Step();
    TestEqual(TEXT("chain has both boundary joints"), Observation->Before, 2);
    LeftOwner->BreakConstraint();
    Solver->EnqueueCommandImmediate([Observation, Solver]()
    {
        Observation->After = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
        Observation->Operation = 43;
    });
    Step();
    TestEqual(TEXT("one release preserves other boundary joint"), Observation->After, 1);
    TestEqual(TEXT("first chain release acknowledged"), Observation->Operation, uint64(43));
    Owner->BreakConstraint();
    Solver->EnqueueCommandImmediate([Observation, Solver]()
    {
        Observation->After = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
        Observation->Operation = 44;
    });
    TestEqual(TEXT("chain final ACK not published on enqueue"), Observation->Operation, uint64(43));
    Step();
    TestEqual(TEXT("both chain boundary joints retired"), Observation->After, 0);
    TestEqual(TEXT("chain completion identity"), Observation->Operation, uint64(44));
    TestTrue(TEXT("both outside chain endpoints survive"),
        IsValid(Outside) && Outside->IsSimulatingPhysics() &&
        IsValid(OtherOutside) && OtherOutside->IsSimulatingPhysics());
    TestTrue(TEXT("chain source preserved until aggregate commit"),
        IsValid(Inside) && Inside->IsSimulatingPhysics());
    // Lost delivery is not a reason to repeat irreversible GT release. Retry
    // only the ordered observation, retaining operation AND reservation generation.
    struct FRetryAck
    {
        uint64 Operation = 0;
        uint64 Generation = 0;
        int32 Remaining = -1;
    };
    auto RetryAck = MakeShared<FRetryAck, ESPMode::ThreadSafe>();
    const uint64 Generation = 7;
    auto QueueAck = [&]()
    {
        Solver->EnqueueCommandImmediate([RetryAck, Solver, Generation]()
        {
            RetryAck->Remaining = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
            RetryAck->Operation = 44;
            RetryAck->Generation = Generation;
        });
    };
    QueueAck();
    TestEqual(TEXT("retry enqueue cannot publish ACK"), RetryAck->Operation, uint64(0));
    Step();
    TestEqual(TEXT("retry observes retired links"), RetryAck->Remaining, 0);
    TestEqual(TEXT("retry retains operation"), RetryAck->Operation, uint64(44));
    TestEqual(TEXT("retry retains generation"), RetryAck->Generation, Generation);
    // Simulate dropped delivery, not rollback: the source and outside bodies
    // remain, and a duplicate completion is observationally idempotent.
    RetryAck->Operation = 0;
    QueueAck();
    Step();
    TestEqual(TEXT("dropped ACK can be recovered"), RetryAck->Operation, uint64(44));
    TestEqual(TEXT("duplicate ACK has no new joint mutation"), RetryAck->Remaining, 0);
    TestTrue(TEXT("retry preserves all physical endpoints"),
        Inside->IsSimulatingPhysics() && Outside->IsSimulatingPhysics() &&
        OtherOutside->IsSimulatingPhysics());
    // A real player-owned boundary endpoint must survive release, while the
    // ordinary source remains eligible. Separate actors avoid accidentally
    // excluding both bodies via their common owner in the earlier fixture.
    APlayerController* Player = World->SpawnActor<APlayerController>();
    AActor* PlayerBodyActor = World->SpawnActor<AActor>();
    PlayerBodyActor->SetOwner(Player);
    UStaticMeshComponent* PlayerBody = NewObject<UStaticMeshComponent>(PlayerBodyActor);
    PlayerBodyActor->SetRootComponent(PlayerBody);
    PlayerBody->SetStaticMesh(Cube);
    PlayerBody->SetWorldLocation(FVector(0, 200, 200));
    PlayerBody->SetEnableGravity(false);
    PlayerBody->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    PlayerBody->RegisterComponent();
    PlayerBody->SetSimulatePhysics(true);
    UPhysicsConstraintComponent* PlayerLink = NewObject<UPhysicsConstraintComponent>(Actor);
    PlayerLink->RegisterComponent();
    PlayerLink->SetConstrainedComponents(Inside, NAME_None, PlayerBody, NAME_None);
    Step();
    TestTrue(TEXT("player endpoint has real simulated body"), PlayerBody->IsSimulatingPhysics());
    TestTrue(TEXT("player-owned boundary endpoint explicitly excluded"),
        RunePhysics::IsPlayerOwnedBody(PlayerBodyActor));
    TestFalse(TEXT("player link does not exclude ordinary source"),
        RunePhysics::IsPlayerOwnedBody(Inside->GetOwner()));
    TestTrue(TEXT("player boundary joint is live"), PlayerLink->ConstraintInstance.IsValidConstraintInstance());
    PlayerLink->BreakConstraint();
    auto PlayerAck = MakeShared<FRetryAck, ESPMode::ThreadSafe>();
    Solver->EnqueueCommandImmediate([PlayerAck, Solver]()
    {
        PlayerAck->Remaining = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
        PlayerAck->Operation = 47;
        PlayerAck->Generation = 9;
    });
    TestEqual(TEXT("player boundary release awaits PT ACK"), PlayerAck->Operation, uint64(0));
    Step();
    TestEqual(TEXT("player boundary joint retired"), PlayerAck->Remaining, 0);
    TestEqual(TEXT("player boundary ACK identity"), PlayerAck->Operation, uint64(47));
    TestEqual(TEXT("player boundary ACK generation"), PlayerAck->Generation, uint64(9));
    TestTrue(TEXT("player endpoint survives without ownership transfer"),
        IsValid(PlayerBodyActor) && PlayerBodyActor->GetOwner() == Player &&
        PlayerBody->IsSimulatingPhysics());
    TestTrue(TEXT("source preserved after player boundary release"), Inside->IsSimulatingPhysics());
    // Owner removal before ordered observation: never retain its joint/proxy.
    UPhysicsConstraintComponent* RemovedOwner = NewObject<UPhysicsConstraintComponent>(Actor);
    RemovedOwner->RegisterComponent();
    RemovedOwner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    Step();
    TestTrue(TEXT("lifecycle fixture joint live"), RemovedOwner->ConstraintInstance.IsValidConstraintInstance());
    RemovedOwner->DestroyComponent();
    auto LifecycleAck = MakeShared<FRetryAck, ESPMode::ThreadSafe>();
    Solver->EnqueueCommandImmediate([LifecycleAck, Solver]()
    {
        LifecycleAck->Remaining = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
        LifecycleAck->Operation = 45;
        LifecycleAck->Generation = 8;
    });
    TestEqual(TEXT("owner destruction is not PT ACK"), LifecycleAck->Operation, uint64(0));
    Step();
    TestEqual(TEXT("destroyed owner joint retired before ACK"), LifecycleAck->Remaining, 0);
    TestEqual(TEXT("lifecycle operation retained"), LifecycleAck->Operation, uint64(45));
    TestTrue(TEXT("owner removal preserves endpoints"), Inside->IsSimulatingPhysics() && Outside->IsSimulatingPhysics());
    // Teardown while a value-only completion is pending. Never capture the
    // solver, source, owner, joint or proxy in a callback that can outlive them.
    UPhysicsConstraintComponent* UnloadOwner = NewObject<UPhysicsConstraintComponent>(Actor);
    UnloadOwner->RegisterComponent();
    UnloadOwner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    Step();
    TestTrue(TEXT("unload fixture joint live"), UnloadOwner->ConstraintInstance.IsValidConstraintInstance());
    UnloadOwner->BreakConstraint();
    struct FUnloadMailbox
    {
        std::atomic<bool> SceneLive{true};
        std::atomic<uint64> DeliveredOperation{0};
        std::atomic<uint64> PublishedOperation{0};
        void Deliver(uint64 Operation)
        {
            DeliveredOperation.store(Operation);
        }
        // Publication is GT-owned; a PT delivery alone never commits capture.
        void ConsumeOnGT()
        {
            if (SceneLive.load())
            {
                PublishedOperation.store(DeliveredOperation.load());
            }
        }
    };
    auto UnloadAck = MakeShared<FUnloadMailbox, ESPMode::ThreadSafe>();
    Solver->EnqueueCommandImmediate([UnloadAck]()
    {
        UnloadAck->Deliver(46);
    });
    TestEqual(TEXT("unload completion not delivered at enqueue"), UnloadAck->DeliveredOperation.load(), uint64(0));
    UnloadAck->SceneLive.store(false);
    // A completion may be drained or discarded during teardown; neither outcome
    // authorizes publication into a scene whose identity has been invalidated.
    // Inspect the mailbox after DestroyWorld, never step the destroyed solver.
    World->DestroyWorld(false);
    const uint64 DeliveredAfterTeardown = UnloadAck->DeliveredOperation.load();
    TestTrue(TEXT("teardown mailbox retains exact identity or no delivery"),
        DeliveredAfterTeardown == 0 || DeliveredAfterTeardown == 46);
    AddInfo(FString::Printf(TEXT("Unload mailbox after DestroyWorld: operation=%llu (0=not observed, 46=delivered)"),
        static_cast<unsigned long long>(DeliveredAfterTeardown)));
    UnloadAck->ConsumeOnGT();
    TestEqual(TEXT("invalidated scene cannot publish teardown ACK"), UnloadAck->PublishedOperation.load(), uint64(0));
    // Late duplicate delivery touches no destroyed engine object.
    UnloadAck->Deliver(46);
    UnloadAck->ConsumeOnGT();
    UnloadAck->Deliver(46);
    UnloadAck->ConsumeOnGT();
    TestEqual(TEXT("late duplicate ACK cannot resurrect unloaded scene"), UnloadAck->PublishedOperation.load(), uint64(0));
    Instance->Shutdown();
    GEngine->DestroyWorldContext(World);
    Instance->RemoveFromRoot();
    return true;
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneProductionDoorTest, "Game.Runes.Capture.ProductionDoorScene", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneProductionDoorTest::RunTest(const FString&)
{
    UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("fixture mesh"), Cube)) { return false; }
    UWorld::InitializationValues IV;
    IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
        .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true,
        ERHIFeatureLevel::Num, &IV);
    if (!TestNotNull(TEXT("world"), World)) { return false; }
    UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
    Instance->AddToRoot();
    Instance->InitializeStandalone();
    UWorld* DummyWorld = Instance->GetWorld();
    GEngine->GetWorldContextFromWorldChecked(DummyWorld).SetCurrentWorld(World);
    World->SetGameInstance(Instance);
    DummyWorld->DestroyWorld(false);
    auto* Journal = Instance->GetSubsystem<URuneCaptureJournalSubsystem>();
    if (!TestNotNull(TEXT("GameInstance journal"), Journal)) { return false; }
    FPhysScene_Chaos* Scene = World->GetPhysicsScene();
    if (!TestNotNull(TEXT("scene"), Scene)) { World->DestroyWorld(false); return false; }
    AActor* Actor = World->SpawnActor<AActor>();
    auto MakeBody = [&](FVector Position)
    {
        UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(Actor);
        Body->SetStaticMesh(Cube);
        Body->SetWorldLocation(Position);
        Body->SetEnableGravity(false);
        Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
        Body->RegisterComponent();
        Body->SetSimulatePhysics(true);
        return Body;
    };
    UStaticMeshComponent* Inside = MakeBody(FVector(0, 0, 200));
    UStaticMeshComponent* Outside = MakeBody(FVector(200, 0, 200));
    UPhysicsConstraintComponent* Owner = NewObject<UPhysicsConstraintComponent>(Actor);
    Owner->SetWorldLocation(FVector(100, 0, 200));
    Owner->SetAngularSwing1Limit(EAngularConstraintMotion::ACM_Locked, 0);
    Owner->SetAngularSwing2Limit(EAngularConstraintMotion::ACM_Locked, 0);
    Owner->SetAngularTwistLimit(EAngularConstraintMotion::ACM_Free, 0);
    Owner->RegisterComponent();
    Owner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    const FVector Gravity = FVector::ZeroVector;
    auto Step = [&]()
    {
        Scene->SetUpForFrame(&Gravity, 1.0f / 60, 0, 1, 1.0f / 60, 1, false);
        Scene->StartFrame();
        Scene->WaitPhysScenes();
        Scene->EndFrame();
    };
    Step();
    TestTrue(TEXT("real hinge has live GT constraint instance"), Owner->ConstraintInstance.IsValidConstraintInstance());
    struct FObservation
    {
        bool NoLinksBefore = true;
        bool NoLinksAfter = false;
        bool NullRefused = false;
        int32 Before = -1;
        int32 After = -1;
        uint64 Operation = 0;
    };
    TSharedRef<FObservation, ESPMode::ThreadSafe> Observation = MakeShared<FObservation, ESPMode::ThreadSafe>();
    Chaos::FPhysicsSolver* Solver = Scene->GetSolver();
    const auto SourceObject = Inside->GetPhysicsObjectByName(NAME_None);
    Solver->EnqueueCommandImmediate([Observation, Solver, SourceObject]()
    {
        Observation->Before = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
    });
    Step();
    Solver->EnqueueCommandImmediate([Observation, SourceObject]()
    {
        Observation->NoLinksBefore = RuneCaptureChaos::HasNoPersistentConstraintsInternal(SourceObject);
        Observation->NullRefused = !RuneCaptureChaos::HasNoPersistentConstraintsInternal(nullptr);
    });
    Step();
    TestFalse(TEXT("PT guard refuses connected source"), Observation->NoLinksBefore);
    TestTrue(TEXT("PT guard refuses missing source"), Observation->NullRefused);
    TestEqual(TEXT("real hinge present on PT"), Observation->Before, 1);
    // Cube inertia is isotropic: this fixture can use its local diagonal in world axes.
    // Measure kinetic residual only; last-reported reaction is not joint work.
    auto KineticJ = [](UStaticMeshComponent* Body)
    {
        const FVector V = Body->GetPhysicsLinearVelocity();
        const FVector W = Body->GetPhysicsAngularVelocityInRadians();
        const FVector I = Body->GetInertiaTensor();
        return 0.5e-4 * (Body->GetMass() * V.SizeSquared() +
            I.X * W.X * W.X + I.Y * W.Y * W.Y + I.Z * W.Z * W.Z);
    };
    Inside->SetPhysicsLinearVelocity(FVector(0, 150, 0));
    Outside->SetPhysicsLinearVelocity(FVector(0, -50, 0));
    Step();
    FVector ReactionForceUE, ReactionTorqueUE;
    Owner->GetConstraintForce(ReactionForceUE, ReactionTorqueUE);
    TestFalse(TEXT("live hinge force finite"), ReactionForceUE.ContainsNaN());
    TestFalse(TEXT("live hinge torque finite"), ReactionTorqueUE.ContainsNaN());
    TestTrue(TEXT("driven hinge reports reaction"),
        ReactionForceUE.SizeSquared() + ReactionTorqueUE.SizeSquared() > 0);
    const double BeforeReleaseJ = KineticJ(Inside) + KineticJ(Outside);

    // Bind the real hinge to the production GT owner bridge. These fixture
    // identities do not certify solver quiescence or authorize aggregate commit.
    struct FSceneBinding final : RunePhysicsSceneIdentity::IBodySourceBinding
    {
        RunePhysicsSceneIdentity::FBodyDescriptor Value;
        TWeakObjectPtr<UStaticMeshComponent> Component;
        bool Describe(RunePhysicsSceneIdentity::FBodyDescriptor& Out, FString&) const override
        { Out = Value; return true; }
        bool Revalidate(const RunePhysicsSceneIdentity::FBodyDescriptor& In, FString&) const override
        { return In == Value && Component.IsValid(); }
        bool RevalidateComponent(const UStaticMeshComponent& In,
            const RunePhysicsSceneIdentity::FBodyDescriptor& Desc, FString& Error) const override
        { return Component.Get() == &In && Revalidate(Desc, Error); }
    };
    struct FScenePolicy final : RunePhysicsSceneIdentity::ICaptureFieldEligibility
    {
        void SetEligible(bool Value)
        { MutateAuthorization([&]() { bEligible = Value; }); }
    private:
        bool bEligible = true;
    public:
        bool Evaluate(const RunePhysicsSceneIdentity::FSourceAuthority&, bool& Eligible, FString&) const override
        { Eligible = bEligible; return true; }
    };
    auto* Registry = World->GetSubsystem<URunePhysicsSceneSubsystem>();
    if (!TestNotNull(TEXT("live hinge registry"), Registry))
    { World->DestroyWorld(false); return false; }
    FString BridgeError;
    RunePhysicsSceneIdentity::FSourceAuthority InsideAuthority, OutsideAuthority;
    auto EnrollEndpoint = [&](UStaticMeshComponent* Component, uint64 Id,
        RunePhysicsSceneIdentity::FSourceAuthority& Out)
    {
        auto Binding = MakeShared<FSceneBinding>();
        Binding->Component = Component;
        Binding->Value = {FGuid::NewGuid(), Id, Id, 0, 1, 1, Id};
        return Registry->Enroll(Binding, Out, BridgeError);
    };
    TestTrue(TEXT("enroll live inside"), EnrollEndpoint(Inside, 1, InsideAuthority));
    TestTrue(TEXT("enroll live outside"), EnrollEndpoint(Outside, 2, OutsideAuthority));
    Outside->DestroyPhysicsState();
    TestFalse(TEXT("registration refuses missing endpoint solver"),
        Registry->RegisterCaptureLink(1, Owner, InsideAuthority.Handle, OutsideAuthority.Handle, BridgeError));
    TestEqual(TEXT("registration solver refusal reason"), BridgeError,
        FString(TEXT("CaptureLinkSolverMismatchOrMissing")));
    TestTrue(TEXT("registration refusal preserves source"), Inside->IsSimulatingPhysics());
    Outside->RecreatePhysicsState();
    Owner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
    Step();
    TestTrue(TEXT("register live hinge"), Registry->RegisterCaptureLink(1, Owner,
        InsideAuthority.Handle, OutsideAuthority.Handle, BridgeError));
    auto MutablePolicy = MakeShared<FScenePolicy>();
    TestTrue(TEXT("register live field"), Registry->RegisterCaptureField(1,
        MutablePolicy, BridgeError));
    RunePhysicsSceneIdentity::FCapturePermit Permit;
    RuneCaptureOwnerBridge::FReservation Reservation;
    RuneCaptureOwnerBridge::FLinkSnapshot Snapshot;
    TestTrue(TEXT("prepare live hinge"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
    RuneAggregateSI::FBody Authored;
    RuneAggregateSI::UniformBox(Inside->GetMass(), {1,1,1}, 7, Authored);
    const double SourceMass = Inside->GetMass();
    TestFalse(TEXT("break energy refusal preserves hinge"), Registry->RequestDoorBreak(Permit, 97, Inside, 0, 5, BridgeError));
    TestTrue(TEXT("energy refusal leaves joint live"), Owner->ConstraintInstance.IsValidConstraintInstance());
    TestTrue(TEXT("production committed break request"), Registry->RequestDoorBreak(Permit, 98, Inside, 10, 5, BridgeError));
    RuneAggregateSI::FAggregate Aggregate;
    TestFalse(TEXT("break cannot publish capture"), Registry->FinalizeDoorCapture(98, Aggregate, BridgeError));
    TestTrue(TEXT("break keeps source simulated"), Inside->IsSimulatingPhysics());
    TestFalse(TEXT("break waits for retirement"), Registry->FinalizeDoorBreak(98, BridgeError));
    Step();
    TestTrue(TEXT("break retirement confirmed"), Registry->FinalizeDoorBreak(98, BridgeError));
    TestTrue(TEXT("free door before fresh capture"), Inside->IsSimulatingPhysics());
    TestFalse(TEXT("hinge remains broken"), Owner->ConstraintInstance.IsValidConstraintInstance());
    TestTrue(TEXT("fresh permit after break"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
    TestTrue(TEXT("cancel fixture capture request"), Registry->RequestDoorCapture(Permit, 100, Inside, Authored, BridgeError));
    TestTrue(TEXT("cancel free capture"), Registry->CancelDoorCapture(100, BridgeError));
    Step();
    TestTrue(TEXT("cancel leaves door simulated"), Inside->IsSimulatingPhysics());
    TestEqual(TEXT("cancel preserves physics collision"), Inside->GetCollisionEnabled(), ECollisionEnabled::PhysicsOnly);
    TestFalse(TEXT("cancel does not rebuild hinge"), Owner->ConstraintInstance.IsValidConstraintInstance());
    TestEqual(TEXT("cancel no aggregate mass"), Aggregate.Body.MassKg, 0.0);
    for (int32 RelinkMode = 0; RelinkMode < 4; ++RelinkMode)
    {
        const uint64 Operation = 228 + RelinkMode;
        TestTrue(TEXT("relink race fresh permit"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
        TestTrue(TEXT("relink race request"), Registry->RequestDoorCapture(Permit, Operation, Inside, Authored, BridgeError));
        TestFalse(TEXT("relink race queues commit"), Registry->FinalizeDoorCapture(Operation, Aggregate, BridgeError));
        TestEqual(TEXT("relink race waits for PT"), BridgeError, FString(TEXT("DoorAwaitingSourceBoundary")));
        if (RelinkMode == 0)
        {
            Owner->SetConstrainedComponents(Inside, NAME_None, Outside, NAME_None);
        }
        else
        {
            TestTrue(TEXT("production restore invalidates queued capture"), Registry->RestoreCaptureLink(1, BridgeError));
        }
        if (RelinkMode == 2)
        {
            TestTrue(TEXT("same endpoint live replacement"), Registry->RestoreCaptureLink(1, BridgeError));
        }
        if (RelinkMode == 3)
        {
            Owner->BreakConstraint();
        }
        Step();
        TestFalse(TEXT("independent relink refuses publication"), Registry->FinalizeDoorCapture(Operation, Aggregate, BridgeError));
        TestTrue(TEXT("independent relink preserves source"), Inside->IsSimulatingPhysics());
        TestTrue(TEXT("independent relink preserves outside"), Outside->IsSimulatingPhysics());
        TestEqual(TEXT("replacement joint lifetime matches mutation"),
            Owner->ConstraintInstance.IsValidConstraintInstance(), RelinkMode != 3);
        TestEqual(TEXT("independent relink publishes no mass"), Aggregate.Body.MassKg, 0.0);
        TestEqual(TEXT("independent relink publishes no journal mass"), Journal->PublishedMassKg(), 0.0);
        TestTrue(TEXT("cancel refused relink operation"), Registry->CancelDoorCapture(Operation, BridgeError));
        Owner->BreakConstraint();
        Step();
    }
    for (int32 Mode = 0; Mode < 3; ++Mode)
    {
        const uint64 Operation = 110 + Mode;
        TestTrue(TEXT("queued invalidation fresh permit"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
        TestTrue(TEXT("queued invalidation request"), Registry->RequestDoorCapture(Permit, Operation, Inside, Authored, BridgeError));
        TestFalse(TEXT("queued boundary not yet committed"), Registry->FinalizeDoorCapture(Operation, Aggregate, BridgeError));
        TestEqual(TEXT("real queued boundary pending"), BridgeError, FString(TEXT("DoorAwaitingSourceBoundary")));
        if (Mode == 0)
        {
            TestTrue(TEXT("cancel queued boundary"), Registry->CancelDoorCapture(Operation, BridgeError));
            TestTrue(TEXT("cancel queued boundary idempotent"), Registry->CancelDoorCapture(Operation, BridgeError));
        }
        else if (Mode == 1)
        {
            TestTrue(TEXT("revoke queued field"), Registry->RevokeCaptureField(1, BridgeError));
        }
        else
        {
            const auto OldHandle = InsideAuthority.Handle;
            TestTrue(TEXT("revoke queued source generation"), Registry->Revoke(OldHandle, BridgeError));
            auto ReplacementBinding = MakeShared<FSceneBinding>();
            ReplacementBinding->Component = Inside;
            ReplacementBinding->Value = InsideAuthority.Descriptor;
            ++ReplacementBinding->Value.SourceRevision;
            TestTrue(TEXT("reenroll source after revoke"), Registry->Enroll(ReplacementBinding, InsideAuthority, BridgeError));
            TestTrue(TEXT("source generation advanced"), InsideAuthority.Handle.Generation > OldHandle.Generation);
            RunePhysicsSceneIdentity::FSourceAuthority Stale;
            TestFalse(TEXT("old source generation refused"), Registry->Resolve(OldHandle, Stale, BridgeError));
        }
        Step();
        Step();
        TestFalse(TEXT("invalidated queued capture never publishes"), Registry->FinalizeDoorCapture(Operation, Aggregate, BridgeError));
        TestEqual(TEXT("invalidated mailbox retained"), BridgeError, FString(TEXT("DoorCancelled")));
        TestTrue(TEXT("queued invalidation preserves simulation"), Inside->IsSimulatingPhysics());
        TestEqual(TEXT("queued invalidation preserves collision"), Inside->GetCollisionEnabled(), ECollisionEnabled::PhysicsOnly);
        TestEqual(TEXT("queued invalidation publishes no mass"), Aggregate.Body.MassKg, 0.0);
        if (Mode == 1)
        {
            TestTrue(TEXT("restore field incarnation"), Registry->RegisterCaptureField(1, MakeShared<FScenePolicy>(), BridgeError));
        }
    }
    // No registry Revoke: eligibility can change independently after GT enqueue.
    MutablePolicy = MakeShared<FScenePolicy>();
    TestTrue(TEXT("replace field for independent eligibility probe"), Registry->RevokeCaptureField(1, BridgeError));
    TestTrue(TEXT("install mutable eligibility"), Registry->RegisterCaptureField(1, MutablePolicy, BridgeError));
    TestTrue(TEXT("independent eligibility permit"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
    TestTrue(TEXT("independent eligibility request"), Registry->RequestDoorCapture(Permit, 130, Inside, Authored, BridgeError));
    TestFalse(TEXT("independent eligibility enqueue"), Registry->FinalizeDoorCapture(130, Aggregate, BridgeError));
    TestEqual(TEXT("probe waits for actual PT boundary"), BridgeError, FString(TEXT("DoorAwaitingSourceBoundary")));
    MutablePolicy->SetEligible(false);
    Step();
    const bool bUnexpectedPublication = Registry->FinalizeDoorCapture(130, Aggregate, BridgeError);
    TestFalse(TEXT("independently ineligible source must not publish"), bUnexpectedPublication);
    TestTrue(TEXT("independently ineligible source remains simulated"), Inside->IsSimulatingPhysics());
    TestEqual(TEXT("independent eligibility aggregate mass remains zero"), Aggregate.Body.MassKg, 0.0);
    AddInfo(FString::Printf(TEXT("Eligibility transition probe: published=%d simulated=%d mass_kg=%.12g error=%s"),
        bUnexpectedPublication, Inside->IsSimulatingPhysics(), Aggregate.Body.MassKg, *BridgeError));
    if (bUnexpectedPublication)
    {
        World->DestroyWorld(false);
        Instance->Shutdown();
        Instance->RemoveFromRoot();
        return false;
    }
    MutablePolicy->SetEligible(true);
    Actor->SetRootComponent(Inside);
    auto SphereSource = MakeShared<FSceneBinding>();
    SphereSource->Component = Inside;
    SphereSource->Value = InsideAuthority.Descriptor;
    auto PhysicalBounds = MakeShared<RunePhysicsSceneIdentity::FStaticMeshWholeBodyBounds>(*Inside, SphereSource);
    auto SpherePolicy = MakeShared<RunePhysicsSceneIdentity::FWholeBodySphereEligibility>(
        PhysicalBounds, RuneAggregateSI::FVector{0, 0, 0}, 1000.0);
    TestTrue(TEXT("replace fake with physical sphere policy"), Registry->RevokeCaptureField(1, BridgeError));
    TestTrue(TEXT("register physical sphere policy"), Registry->RegisterCaptureField(1, SpherePolicy, BridgeError));
    APlayerController* CapturePlayer = World->SpawnActor<APlayerController>();
    TestNotNull(TEXT("capture ownership player"), CapturePlayer);
    for (int32 Mutation = 0; Mutation < 5; ++Mutation)
    {
        const uint64 Operation = 140 + Mutation;
        TestTrue(TEXT("physical sphere fresh permit"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
        TestTrue(TEXT("physical sphere request"), Registry->RequestDoorCapture(Permit, Operation, Inside, Authored, BridgeError));
        TestFalse(TEXT("physical sphere enqueue"), Registry->FinalizeDoorCapture(Operation, Aggregate, BridgeError));
        TestEqual(TEXT("physical sphere queued PT boundary"), BridgeError, FString(TEXT("DoorAwaitingSourceBoundary")));
        if (Mutation == 0)
        {
            SpherePolicy->SetSphere({10000, 0, 0}, 1.0);
        }
        else if (Mutation == 1)
        {
            FTransform Moved = Inside->GetComponentTransform();
            Moved.AddToTranslation(FVector(100, 0, 0));
            TestTrue(TEXT("production source transform mutation"), PhysicalBounds->SetSourceWorldTransform(Moved, BridgeError));
        }
        else if (Mutation == 2)
        {
            TestTrue(TEXT("production source lifecycle mutation"), PhysicalBounds->RecreateSourcePhysicsState(BridgeError));
        }
        else if (Mutation == 4)
        {
            TestTrue(TEXT("production player ownership mutation"), PhysicalBounds->SetSourceOwner(CapturePlayer, BridgeError));
            TestTrue(TEXT("source becomes player owned"), RunePhysics::IsPlayerOwnedBody(Actor));
        }
        else
        {
            TestTrue(TEXT("production source simulation mutation"), PhysicalBounds->StopSourceSimulation(BridgeError));
            Inside->SetSimulatePhysics(true);
        }
        Step();
        TestFalse(TEXT("physical policy mutation never publishes"), Registry->FinalizeDoorCapture(Operation, Aggregate, BridgeError));
        TestEqual(TEXT("physical policy mutation cancels"), BridgeError, FString(TEXT("DoorCancelled")));
        TestTrue(TEXT("physical policy mutation preserves source"), Inside->IsSimulatingPhysics());
        TestEqual(TEXT("physical policy mutation publishes no mass"), Aggregate.Body.MassKg, 0.0);
        if (Mutation == 4)
        {
            TestTrue(TEXT("restore ordinary source ownership"), PhysicalBounds->SetSourceOwner(nullptr, BridgeError));
        }
        SpherePolicy->SetSphere({0, 0, 0}, 1000.0);
    }
    Inside->SetPhysicsLinearVelocity(FVector(0, 175, 0));
    Step();
    TestTrue(TEXT("fresh permit"), Registry->PrepareCapture(InsideAuthority.Handle, Permit, BridgeError));
    TestTrue(TEXT("production free capture request"), Registry->RequestDoorCapture(Permit, 99, Inside, Authored, BridgeError));
    // Request alone does not sample or suspend: deliberately delay admission.
    Step();
    // Deliberately delay GT consumption after the PT sample. A free source must
    // either be committed at that boundary or sampled again when it is consumed.
    Inside->SetPhysicsLinearVelocity(FVector(0, 625, 0));
    Step();
    const FVector CommitVelocity = Inside->GetPhysicsLinearVelocity();
    TestFalse(TEXT("no publication before fresh boundary"), Registry->FinalizeDoorCapture(99, Aggregate, BridgeError));
    Step();
    const auto CommittedSourceObject = Inside->GetPhysicsObjectByName(NAME_None);
    struct FCommittedObservation
    {
        bool Disabled = false;
        FVector Position = FVector::ZeroVector;
        FVector LaterPosition = FVector::ZeroVector;
    };
    auto Committed = MakeShared<FCommittedObservation, ESPMode::ThreadSafe>();
    Solver->EnqueueCommandImmediate([Committed, CommittedSourceObject]()
    {
        auto Read = Chaos::FPhysicsObjectInternalInterface::GetRead();
        const auto* Rigid = Read.GetRigidParticle(CommittedSourceObject);
        Committed->Disabled = Rigid && Rigid->Disabled();
        if (Rigid) { Committed->Position = FVector(Rigid->X()); }
    });
    Step();
    TestTrue(TEXT("PT disabled before delayed GT consumption"), Committed->Disabled);
    TestFalse(TEXT("restore refuses committed endpoint before publication"), Registry->RestoreCaptureLink(1, BridgeError));
    TestEqual(TEXT("committed endpoint restore refusal"), BridgeError,
        FString(TEXT("CaptureLinkRestoreUnsupported")));
    TestFalse(TEXT("refused restore cannot recreate hinge"), Owner->ConstraintInstance.IsValidConstraintInstance());
    TestTrue(TEXT("refused restore preserves outside simulation"), Outside->IsSimulatingPhysics());
    TestTrue(TEXT("postcommit cancellation has idempotent committed outcome"), Registry->CancelDoorCapture(99, BridgeError));
    TestEqual(TEXT("postcommit cancel cannot rollback"), BridgeError, FString(TEXT("DoorAlreadyCommitted")));
    TestTrue(TEXT("postcommit field revoke"), Registry->RevokeCaptureField(1, BridgeError));
    TestTrue(TEXT("postcommit source revoke"), Registry->Revoke(InsideAuthority.Handle, BridgeError));
    Step();
    Step();
    Solver->EnqueueCommandImmediate([Committed, CommittedSourceObject]()
    {
        auto Read = Chaos::FPhysicsObjectInternalInterface::GetRead();
        const auto* Rigid = Read.GetRigidParticle(CommittedSourceObject);
        Committed->Disabled = Rigid && Rigid->Disabled();
        if (Rigid) { Committed->LaterPosition = FVector(Rigid->X()); }
    });
    Step();
    TestTrue(TEXT("PT stays disabled across delayed publication and invalidation"), Committed->Disabled);
    TestTrue(TEXT("committed source does not integrate during GT delay"), Committed->Position.Equals(Committed->LaterPosition, 1.e-6));
    TestTrue(TEXT("production finalization"), Registry->FinalizeDoorCapture(99, Aggregate, BridgeError));
    const double ExpectedMomentumY = SourceMass * double(CommitVelocity.Y) * 0.01;
    AddInfo(FString::Printf(TEXT("Delayed boundary: expected_current_Py=%.12g published_Py=%.12g velocity_cm_s=%.12g"),
        ExpectedMomentumY, Aggregate.Body.Momentum.Y, double(CommitVelocity.Y)));
    TestTrue(TEXT("delayed capture consumes current momentum, not stale PT sample"),
        FMath::IsNearlyEqual(Aggregate.Body.Momentum.Y, ExpectedMomentumY, 1.e-5));
    AddInfo(BridgeError);
    TestFalse(TEXT("P3 door end-to-end: acknowledged source must no longer simulate freely"), Inside->IsSimulatingPhysics());
    TestTrue(TEXT("frame survives"), Outside->IsSimulatingPhysics());
    TestFalse(TEXT("GT hinge retired"), Owner->ConstraintInstance.IsValidConstraintInstance());
    TestEqual(TEXT("source collision disabled"), Inside->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
    Solver->EnqueueCommandImmediate([Observation, Solver]()
    {
        Observation->After = Solver->GetEvolution()->GetJointConstraints().NumConstraints();
    });
    Step();
    TestEqual(TEXT("PT hinge retired after production ACK"), Observation->After, 0);
    const double AfterReleaseJ = KineticJ(Outside);
    AddInfo(FString::Printf(TEXT("Door accounting: source_kg=%.9g aggregate_kg=%.9g outside_kg=%.9g kinetic_before_J=%.9g outside_after_J=%.9g unresolved_capture_kinetic_J=%.9g reaction_force_UE=%.9g reaction_torque_UE=%.9g; residual excludes aggregate kinetic energy and joint work; not a conservation certificate"),
        SourceMass, Aggregate.Body.MassKg, Outside->GetMass(), BeforeReleaseJ, AfterReleaseJ,
        BeforeReleaseJ - AfterReleaseJ, ReactionForceUE.Size(), ReactionTorqueUE.Size()));
    TestEqual(TEXT("authoritative source mass once"), Aggregate.Body.MassKg, SourceMass);
    TestEqual(TEXT("authoritative material"), Aggregate.Body.MaterialId, uint32(7));
    TestTrue(TEXT("duplicate finalization"), Registry->FinalizeDoorCapture(99, Aggregate, BridgeError));
    TestEqual(TEXT("duplicate does not add mass"), Aggregate.Body.MassKg, SourceMass);
    TestEqual(TEXT("journal publishes once"), Journal->PublishedCount(), 1);
    TestEqual(TEXT("journal mass once"), Journal->PublishedMassKg(), SourceMass);
    World->DestroyWorld(false);
    TestEqual(TEXT("journal survives world destruction"), Journal->Drain(), 0);
    TestEqual(TEXT("world destruction retains material"), Journal->PublishedMassKg(), SourceMass);
    for (int32 Mode = 0; Mode < 4; ++Mode)
    {
        UWorld* TeardownWorld = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true,
            ERHIFeatureLevel::Num, &IV);
        TeardownWorld->SetGameInstance(Instance);
        GEngine->GetWorldContextFromWorldChecked(World).SetCurrentWorld(TeardownWorld);
        World = TeardownWorld;
        auto* Coordinator = World->GetSubsystem<URunePhysicsSceneSubsystem>();
        const FGuid SceneIdentity = Coordinator->SceneId();
        AActor* TargetActor = World->SpawnActor<AActor>();
        UStaticMeshComponent* Target = NewObject<UStaticMeshComponent>(TargetActor);
        TargetActor->SetRootComponent(Target);
        Target->SetStaticMesh(Cube);
        Target->SetEnableGravity(false);
        Target->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
        Target->RegisterComponent();
        Target->SetSimulatePhysics(true);
        auto Binding = MakeShared<FSceneBinding>();
        Binding->Component = Target;
        Binding->Value = {FGuid::NewGuid(), 1, 1, 0, 1, 1, 1};
        RunePhysicsSceneIdentity::FSourceAuthority Authority;
        TestTrue(TEXT("teardown enrollment"), Coordinator->Enroll(Binding, Authority, BridgeError));
        TestTrue(TEXT("teardown field"), Coordinator->RegisterCaptureField(1, MakeShared<FScenePolicy>(), BridgeError));
        TestTrue(TEXT("teardown permit"), Coordinator->PrepareCapture(Authority.Handle, Permit, BridgeError));
        const double Mass = Target->GetMass();
        TestTrue(TEXT("teardown reserve before enqueue"), Coordinator->RequestDoorCapture(Permit, 500, Target, Authored, BridgeError));
        TestFalse(TEXT("teardown queues PT capture"), Coordinator->FinalizeDoorCapture(500, Aggregate, BridgeError));
        auto* LiveScene = World->GetPhysicsScene();
        auto Advance = [&]()
        {
            LiveScene->SetUpForFrame(&Gravity, 1.0f / 60, 0, 1, 1.0f / 60, 1, false);
            LiveScene->StartFrame();
            LiveScene->WaitPhysScenes();
            LiveScene->EndFrame();
        };
        const bool PostCommit = (Mode & 1) != 0;
        const bool SubsystemFirst = Mode < 2;
        if (PostCommit) { Advance(); }
        const int32 Before = Journal->PublishedCount();
        const double BeforeMass = Journal->PublishedMassKg();
        if (SubsystemFirst)
        {
            Coordinator->Deinitialize();
            TestFalse(TEXT("closing coordinator rejects new capture"), Coordinator->RequestDoorCapture(Permit, 501, Target, Authored, BridgeError));
            if (!PostCommit)
            {
                Advance();
                TestTrue(TEXT("precommit teardown leaves source free"), Target->IsSimulatingPhysics());
                TestEqual(TEXT("precommit teardown collision unchanged"), Target->GetCollisionEnabled(), ECollisionEnabled::PhysicsOnly);
            }
        }
        World->DestroyWorld(false);
        World->SetPhysicsScene(nullptr);
        TestNull(TEXT("solver scene destroyed before drain"), World->GetPhysicsScene());
        TestEqual(TEXT("drain after dead world"), Journal->Drain(), PostCommit ? 1 : 0);
        TestEqual(TEXT("journal publication count after teardown"), Journal->PublishedCount(), Before + (PostCommit ? 1 : 0));
        TestEqual(TEXT("journal mass after teardown"), Journal->PublishedMassKg(), BeforeMass + (PostCommit ? Mass : 0));
        RuneAggregateSI::FAggregate Recovered;
        TestEqual(TEXT("direct durable operation recovery"), Journal->Finalize(SceneIdentity, 500, Recovered, BridgeError), PostCommit);
        if (PostCommit) { TestEqual(TEXT("recovered immutable material"), Recovered.Body.MaterialId, uint32(7)); }
        TestEqual(TEXT("repeat drain cannot double mass"), Journal->Drain(), 0);
    }
    Instance->Shutdown();
    GEngine->DestroyWorldContext(World);
    Instance->RemoveFromRoot();
    return true;
}

#endif
