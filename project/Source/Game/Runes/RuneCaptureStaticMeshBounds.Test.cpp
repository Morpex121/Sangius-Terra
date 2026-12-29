#include "RuneCaptureStaticMeshBounds.h"
#include "Misc/AutomationTest.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsEngine/BodyInstance.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace {
struct FBoundsSource final : RunePhysicsSceneIdentity::IBodySourceBinding {
    RunePhysicsSceneIdentity::FBodyDescriptor Value;
    bool Valid = true;
    TWeakObjectPtr<UStaticMeshComponent> CertifiedComponent;
    bool RevalidateComponent(const UStaticMeshComponent& Component,
        const RunePhysicsSceneIdentity::FBodyDescriptor& In, FString& Error) const override {
        if (!Revalidate(In, Error)) return false;
        if (CertifiedComponent.Get() != &Component) { Error=TEXT("FixtureComponentMismatch"); return false; }
        Error.Reset(); return true;
    }
    FBoundsSource() {
        Value.PersistentId=FGuid::NewGuid(); Value.Body=1; Value.SourceId=2;
        Value.ShapeRevision=1; Value.MaterialRevision=1; Value.Certificate=1;
    }
    bool Describe(RunePhysicsSceneIdentity::FBodyDescriptor& Out, FString& Error) const override {
        if (!Revalidate(Value, Error)) return false;
        Out=Value; return true;
    }
    bool Revalidate(const RunePhysicsSceneIdentity::FBodyDescriptor& In, FString& Error) const override {
        if (!Valid || !(In==Value)) { Error=TEXT("RevokedFixture"); return false; }
        Error.Reset(); return true;
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneCapturePhysicalBounds,
    "Game.Runes.Capture.PhysicalStaticMeshBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneCapturePhysicalBounds::RunTest(const FString&) {
    using namespace RunePhysicsSceneIdentity;
    auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("cube"),Cube)) return false;
    UWorld::InitializationValues IV;
    IV.AllowAudioPlayback(false).CreateNavigation(false).CreateAISystem(false)
        .CreateFXSystem(false).RequiresHitProxies(false).CreatePhysicsScene(true);
    auto* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&IV);
    if (!TestNotNull(TEXT("world"),World)) return false;
    auto MakeBody=[&](FVector Location) {
        auto* Actor=World->SpawnActor<AActor>();
        auto* C=NewObject<UStaticMeshComponent>(Actor);
        Actor->SetRootComponent(C); C->SetStaticMesh(Cube); C->SetWorldLocation(Location);
        C->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly); C->SetEnableGravity(false);
        C->RegisterComponent(); C->SetSimulatePhysics(true); return C;
    };
    auto* Body=MakeBody(FVector(200,0,0));
    auto Source=MakeShared<FBoundsSource>();
    Source->CertifiedComponent=Body;
    auto Binding=MakeShared<FStaticMeshWholeBodyBounds>(*Body,Source);
    FString Error;
    FBodyDescriptor Desc;
    RuneAggregateSI::FVector Min{99,99,99},Max=Min;
    TestTrue(TEXT("describe real rigid"),Binding->Describe(Desc,Error));
    auto* PlayerOwner=World->SpawnActor<APlayerController>();
    Body->GetOwner()->SetOwner(PlayerOwner);
    TestFalse(TEXT("player-owned body excluded"),Binding->Describe(Desc,Error));
    TestTrue(TEXT("explicit player exclusion reason"),Error==TEXT("PlayerBodyExcluded"));
    auto* Intermediate=World->SpawnActor<AActor>();
    Intermediate->SetOwner(PlayerOwner); Body->GetOwner()->SetOwner(Intermediate);
    TestFalse(TEXT("transitive player ownership excluded"),Binding->Describe(Desc,Error));
    Body->GetOwner()->SetOwner(nullptr);
    TestTrue(TEXT("ordinary body admitted again"),Binding->Describe(Desc,Error));
    TestTrue(TEXT("read real bounds"),Binding->ReadPhysicalBounds(Min,Max,Error));
    TestTrue(TEXT("centimeters converted to meters"),FMath::Abs(Min.X-1.5)<.001 && FMath::Abs(Max.X-2.5)<.001);
    FSourceAuthority Authority; Authority.Descriptor=Desc;
    FWholeBodySphereEligibility Fits(Binding,{0,0,0},3),Partial(Binding,{0,0,0},2);
    bool Eligible=false;
    TestTrue(TEXT("whole body fits"),Fits.Evaluate(Authority,Eligible,Error) && Eligible);
    TestTrue(TEXT("partial intersection refused"),Partial.Evaluate(Authority,Eligible,Error) && !Eligible);
    auto* ForeignBody=MakeBody(FVector(200,0,0));
    auto ForeignBinding=MakeShared<FStaticMeshWholeBodyBounds>(*ForeignBody,Source);
    FBodyDescriptor Sentinel=Desc;
    TestFalse(TEXT("same geometry foreign component refused"),ForeignBinding->Describe(Sentinel,Error));
    TestTrue(TEXT("association error"),Error==TEXT("FixtureComponentMismatch"));
    TestTrue(TEXT("failed describe preserves output"),Sentinel==Desc);
    Source->CertifiedComponent=ForeignBody;
    Min={99,99,99}; Max=Min;
    TestFalse(TEXT("reassociated source invalidates original"),Binding->ReadPhysicalBounds(Min,Max,Error));
    TestTrue(TEXT("association failure preserves bounds"),Min.X==99 && Max.X==99);
    Source->CertifiedComponent=Body;
    TestTrue(TEXT("original association restored"),Binding->Revalidate(Desc,Error));
    Body->SetWorldLocation(FVector(600,0,0),false,nullptr,ETeleportType::TeleportPhysics);
    TestTrue(TEXT("live physics bounds after teleport"),Fits.Evaluate(Authority,Eligible,Error) && !Eligible);
    auto* BodyInstance=Body->GetBodyInstance(NAME_None,false);
    BodyInstance->SetDOFLock(EDOFMode::XYPlane);
    TestTrue(TEXT("actual plane constraint fixture"),BodyInstance->DOFConstraint!=nullptr);
    Min={99,99,99}; Max=Min;
    TestFalse(TEXT("DOF constrained body refused"),Binding->ReadPhysicalBounds(Min,Max,Error));
    TestTrue(TEXT("DOF refusal diagnostic"),Error==TEXT("UnsupportedCaptureDOFConstraint"));
    TestTrue(TEXT("DOF failure preserves bounds"),Min.X==99 && Max.X==99);
    TestFalse(TEXT("live DOF change invalidates admission"),Binding->Revalidate(Desc,Error));
    BodyInstance->SetDOFLock(EDOFMode::None);
    TestTrue(TEXT("plane constraint released"),BodyInstance->DOFConstraint==nullptr);
    TestTrue(TEXT("unconstrained body readmitted"),Binding->Revalidate(Desc,Error));
    Source->Valid=false;
    Min={99,99,99}; Max=Min;
    TestFalse(TEXT("revoked source"),Binding->ReadPhysicalBounds(Min,Max,Error));
    TestTrue(TEXT("failure preserves outputs"),Min.X==99 && Max.X==99);
    Source->Valid=true;
    Body->SetSimulatePhysics(false);
    TestFalse(TEXT("anchored body"),Binding->ReadPhysicalBounds(Min,Max,Error));
    Body->SetSimulatePhysics(true);
    auto* Parent=MakeBody(FVector(0,0,300));
    Body->AttachToComponent(Parent,FAttachmentTransformRules::KeepWorldTransform);
    TestFalse(TEXT("nested body"),Binding->ReadPhysicalBounds(Min,Max,Error));
    auto ParentBinding=MakeShared<FStaticMeshWholeBodyBounds>(*Parent,Source);
    TestFalse(TEXT("nested root"),ParentBinding->ReadPhysicalBounds(Min,Max,Error));
    Body->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
    Body->WeldTo(Parent);
    TestTrue(TEXT("actual welded fixture"),Body->GetBodyInstance(NAME_None,false)->WeldParent!=nullptr);
    TestFalse(TEXT("welded child"),Binding->ReadPhysicalBounds(Min,Max,Error));
    TestFalse(TEXT("compound root"),ParentBinding->ReadPhysicalBounds(Min,Max,Error));
    Body->UnWeldFromParent();
    Body->UnregisterComponent();
    TestFalse(TEXT("unregistered body"),Binding->ReadPhysicalBounds(Min,Max,Error));
    World->DestroyWorld(false);
    TestFalse(TEXT("unloaded world"),Binding->ReadPhysicalBounds(Min,Max,Error));
    return true;
}
#endif
