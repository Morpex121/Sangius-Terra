#include "Components/BoxComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PBDRigidsSolver.h"
AActor* TerraSyncSpawnTT5(UWorld&,FVector);
namespace WmsSyncFixture
{
    struct FMovingFixture
    {
        TStrongObjectPtr<UWorld> World;
        explicit FMovingFixture(FName Name)
        {
            const auto Init=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
                .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true);
            World.Reset(UWorld::CreateWorld(EWorldType::Game,false,Name,GetTransientPackage(),false,GMaxRHIFeatureLevel,&Init));
            if (World.IsValid())
            {
                GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(Get());
                Get()->InitializeActorsForPlay(FURL());
                Get()->BeginPlay();
            }
        }
        UWorld* Get() const { return World.Get(); }
        ~FMovingFixture()
        {
            if (World.IsValid())
            {
                Get()->DestroyWorld(false);
                GEngine->DestroyWorldContext(Get());
            }
        }
    };
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraSyncMatrix,"WMS.Sync.Matrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraSyncMatrix::RunTest(const FString&)
{
    using namespace Wms01C;
    using WmsSyncFixture::FMovingFixture;
    for (int32 I=0;I<48;++I)
    {
        const int32 Type=I<32 ? I/8 : (I-32)/8;
        const bool Move=I>=32 || (I&4)!=0, Gravity=(I&2)!=0, Impulse=(I&1)!=0;
        const auto Zone=MakeZone(TEXT("SyncZone"));
        const auto Id=MakeWorld(TEXT("SyncWorld"));
        const auto Store=MakeRoot(TEXT("Sync"));
        TUniquePtr<FScopedWmsConfig> Config;
        if(Type>=2) Config=MakeUnique<FScopedWmsConfig>(Store,Id);
        FMovingFixture Fixture(FName(*FString::Printf(TEXT("SyncWorld_%d"),I)));
        auto* W=Fixture.Get();
        if (!W) return false;
        auto* S=UWmsCopperRuntimeSubsystem::Get(W);
        auto* Z=W->GetSubsystem<UZoneStateSubsystem>();
        if(!Z || !S) {AddError(TEXT("subsystem unavailable"));return false;}
        Z->ZoneIdOverride=Zone;
        if(Type>=2 && (!S->BeginActivation(W,Zone,Store,Id) ||
            !WaitUntil(W,nullptr,S,[&](){return S->IsActivationReady();}))) {AddError(TEXT("activation"));return false;}
        const FVector End(22000.,0.,5000.);
        const FVector Base=Move?FVector(365.,-45.,0.):End;
        AActor* A=nullptr;
        if(Type==0)
        {
            A=W->SpawnActor<AActor>();
            auto* Box=NewObject<UBoxComponent>(A);
            A->SetRootComponent(Box);
            Box->InitBoxExtent(FVector(15.));
            Box->SetMobility(EComponentMobility::Movable);
            Box->SetCollisionProfileName(TEXT("PhysicsActor"));
            if(I<32) Box->SetWorldLocation(Base);
            Box->RegisterComponent();
            if(I>=32) Box->SetWorldLocation(Base);
            Box->SetSimulatePhysics(true);
        }
        else A=TerraSyncSpawnTT5(*W,Base);
        if(!A) {AddError(TEXT("spawn"));return false;}
        A->Tags.AddUnique(TEXT("ZBID:TT5_Copper"));
        auto* P=Cast<UPrimitiveComponent>(A->GetRootComponent());
        if (!P || !P->IsSimulatingPhysics()) {AddError(TEXT("not simulated"));return false;}
        if (Type>=2)
        {
            if(!S->ApplyActivationRestore(W) || !WaitUntil(W,nullptr,S,[&](){return !S->GetTestOutstanding();}))
            {AddError(TEXT("handoff"));return false;}
            Z->MarkSnapshotApplied(Zone);
        }
        auto Sample=[&](const TCHAR* Label)
        {
            auto* BI=P->GetBodyInstance();
            if (!BI || !BI->GetPhysicsActor()) {AddError(TEXT("missing handle"));return;}
            const auto& H=BI->GetPhysicsActor()->GetGameThreadAPI();
            auto* Solver=W->GetPhysicsScene()->GetSolver();
            FString Time=TEXT("NOT_OBSERVABLE");
            if (Solver && Solver->IsPendingTasksComplete() && W->GetPhysicsScene()->IsCompletionEventComplete())
                Time=FString::Printf(TEXT("%.9g/%.9g/%.9g"),double(Solver->GetSolverTime()),double(Solver->GetLastDt()),double(Solver->GetAsyncDeltaTime()));
            auto Vec=[](FVector V){return FString::Printf(TEXT("%.12g,%.12g,%.12g"),V.X,V.Y,V.Z);};
            UE_LOG(LogTemp,Display,TEXT("SYNCTRACE i=%d event=%s w=%s session=%s uid=%u component=%u thread=%u frame=%llu time_dt_async=%s actor=%s root=%s bi=%s proxy=%s com=%s v=%s omega=%s impulse=%s acc=%s angularImpulse=%s angularAcc=%s scale=%s mass=%.9g inertia=%s gravity=%d awake=%d role=%s"),
                I,Label,*W->GetName(),*Id,A->GetUniqueID(),P->GetUniqueID(),FPlatformTLS::GetCurrentThreadId(),(unsigned long long)GFrameCounter,*Time,
                *Vec(A->GetActorLocation()),*Vec(P->GetComponentLocation()),*Vec(BI->GetUnrealWorldTransform().GetLocation()),*Vec(H.X()),
                *Vec(P->GetCenterOfMass()),*Vec(P->GetPhysicsLinearVelocity()),*Vec(P->GetPhysicsAngularVelocityInRadians()),
                *Vec(H.LinearImpulseVelocity()),*Vec(H.Acceleration()),*Vec(H.AngularImpulseVelocity()),*Vec(H.AngularAcceleration()),
                *Vec(P->GetComponentScale()),P->GetMass(),*Vec(P->GetInertiaTensor()),P->IsGravityEnabled(),P->RigidBodyIsAwake(),*S->GetStateName());
        };
        Sample(TEXT("birth"));
        P->SetEnableGravity(Gravity);
        if(Move) A->SetActorLocation(End,false,nullptr,ETeleportType::TeleportPhysics);
        Sample(TEXT("pose"));
        if (I>=36)
        {
            // Diagnostic intervention only in isolated, non-WMS worlds.
            FPhysicsCommand::ExecuteWrite(P->GetBodyInstance()->GetPhysicsActor(),[I](const FPhysicsActorHandle& Handle)
            {
                auto& Proxy=Handle->GetGameThreadAPI();
                if (I>=44) Proxy.SetKinematicTarget(Chaos::FRigidTransform3(FVector(12345.,40.,6000.),FQuat::Identity));
                else Proxy.SetKinematicTarget(Chaos::FKinematicTarget());
            });
        }
        if(Impulse) P->AddImpulse(FVector(37.,0.,0.),NAME_None,true);
        Sample(TEXT("input"));
        if(Type==3)
        {
            const bool Accepted=S->RequestManagedClose(W);
            UE_LOG(LogTemp,Display,TEXT("SYNC_CLOSE i=%d accepted=%d error=%s"),I,Accepted,*S->GetLastError());
        }
        Sample(TEXT("zero"));
        for(int32 N=1;N<=3;++N)
        {
            ++GFrameCounter;
            W->Tick(LEVELTICK_All,1.f/60.f);
            Sample(*FString::Printf(TEXT("step%d"),N));
            if(Type==3) S->Poll(W);
        }
    }
    return true;
}
#include "WMS/WmsSyncFlight.inl"
#include "WMS/WmsSyncPending.inl"
#include "WMS/WmsRuntime3Tests.inl"
#include "WMS/WmsCutGroupTests.inl"
