#include "Misc/AutomationTest.h"
#include "RuneRoomSourcePreparation.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "RuneRoomSparseFracture.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS
struct FRuneRoomGeneratedFrameTestAccess
{
    static void Commit(ARunePhysicsTestItem& Item, const FVector& Center)
    {
        Item.CommittedGeneratedDescriptor=Item.PendingGeneratedDescriptor;
        Item.CommittedSourceTransform=Item.PendingSourceTransform;
        Item.CommittedSourceCenterLocalM=Center;
        Item.SourceCenterLocalM=Center;
        Item.SetActorLocation(Item.GetActorLocation()+Item.GetActorQuat().RotateVector(Center*100),false);
        Item.PositionM=Item.GetActorLocation()*.01;
        Item.bRoomSourcePending=false;
    }
};
namespace
{
bool FinishGenerated(RuneRoomSourcePreparation::FPreparation& Preparation, FString& Error)
{
    int64 Guard=8*RuneRoomVoxelSource::MaxTriangleTests;
    while(Guard>0 && Preparation.State()!=RuneRoomSourcePreparation::EState::Ready)
    {
        int32 Used=0;
        if(!Preparation.Pump(257,Used,Error) || Used<=0 || Used>257) return false;
        Guard-=Used;
    }
    return Preparation.State()==RuneRoomSourcePreparation::EState::Ready;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneGeneratedOriginalF2b4,
    "Game.Runes.Physics.FullRoom.GeneratedOriginalF2b4",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneGeneratedOriginalF2b4::RunTest(const FString&)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!World) { AddError(TEXT("world allocation")); return false; }
    auto* Room=World->SpawnActor<ARunePhysicsTestRoom>();
    if(!Room) { World->DestroyWorld(false); return false; }
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>(); Room->SourceBudget=Budget;
    auto* Item=Room->CreateItem(TEXT("generated-wood"),EMaterialType::Wood,.09,1.1,FVector::ZeroVector);
    if(!Item) { World->DestroyWorld(false); return false; }
    Item->CancelRoomSource(); Item->bRoomSourcePending=true;
    Item->PendingSourceTransform=FTransform::Identity;
    RuneRoomSourceAdapter::FGeneratedDescriptor Descriptor;
    Descriptor.HalfExtentCm=FVector3f(18,18,75); Descriptor.Revision=5;
    Item->PendingGeneratedDescriptor=Descriptor;
    RuneRoomSourcePreparation::FPreparation Preparation(Budget); FString Error;
    auto Changed=Descriptor; Changed.HalfExtentCm.X+=1;
    TestFalse(TEXT("descriptor mismatched live context"),Preparation.BeginGeneratedRoom(*Item,Changed,
        FTransform3f::Identity,EMaterialType::Wood,Error));
    Changed=Descriptor; Changed.Revision++;
    TestFalse(TEXT("revision mismatched live context"),Preparation.BeginGeneratedRoom(*Item,Changed,
        FTransform3f::Identity,EMaterialType::Wood,Error));
    TestFalse(TEXT("frame mismatched live context"),Preparation.BeginGeneratedRoom(*Item,Descriptor,
        FTransform3f(FQuat4f::Identity,FVector3f(1,0,0)),EMaterialType::Wood,Error));
    TestFalse(TEXT("material mismatch"),Preparation.BeginGeneratedRoom(*Item,Descriptor,
        FTransform3f::Identity,EMaterialType::Metal,Error));
    Room->Items.Remove(Item);
    TestFalse(TEXT("unenrolled generated request"),Preparation.BeginGeneratedRoom(*Item,Descriptor,
        FTransform3f::Identity,EMaterialType::Wood,Error));
    Room->Items.Add(Item);
    if(!TestTrue(TEXT("legitimate generated original admission"),Preparation.BeginGeneratedRoom(*Item,Descriptor,
        FTransform3f::Identity,EMaterialType::Wood,Error)) || !TestTrue(TEXT("same bounded accuracy pipeline"),FinishGenerated(Preparation,Error)))
    { AddError(Error); World->DestroyWorld(false); return false; }
    const auto Certificate=Preparation.Published();
    if(!TestTrue(TEXT("private issuance published"),Certificate.IsValid())) { World->DestroyWorld(false); return false; }
    TestTrue(TEXT("exact item room issuance"),Certificate->IsIssuedFor(*Room,*Item));
    TestEqual(TEXT("original sparse builder revision is zero, not descriptor revision five"),Certificate->GetSnapshot()->Revision(),uint64(0));
    TestTrue(TEXT("verified accuracy"),Certificate->GetAccuracy().bVerified);
    TestTrue(TEXT("analytic center in meters"),FVector(Certificate->GetSupport().CenterOfMass()).IsNearlyZero(1.e-6));
    TestTrue(TEXT("positive charged support"),Certificate->GetSupport().Volume>0 && Budget->Used(RuneRoomSparseVoxel::EPool::Voxel)>0);
    Item->bRoomSourceInvalidated=false;
    const FVector Origin=FVector(Certificate->GetLatticeCm().Origin)*.01;
    const FVector Cell=FVector(Certificate->GetLatticeCm().CellSize)*.01;
    const auto Valid=[&](){ return Certificate->ValidateFracture(Certificate->GetSnapshot(),Certificate->GetMaterials(),Origin,Cell); };
    TestTrue(TEXT("generated certificate validates fracture"),Valid());
    Item->PendingGeneratedDescriptor.HalfExtentCm.Y+=1; TestFalse(TEXT("descriptor mutation revoked"),Valid());
    Item->PendingGeneratedDescriptor=Descriptor;
    Item->PendingSourceTransform.SetTranslation(FVector(1,0,0)); TestFalse(TEXT("frame mutation revoked"),Valid());
    Item->PendingSourceTransform=FTransform::Identity;
    Item->Material=EMaterialType::Metal; TestFalse(TEXT("material mutation revoked"),Valid()); Item->Material=EMaterialType::Wood;
    ++Item->RoomSourceGeneration; TestFalse(TEXT("item generation revoked"),Valid()); --Item->RoomSourceGeneration;
    Room->Items.Remove(Item); TestFalse(TEXT("owner enrollment revoked"),Valid()); Room->Items.Add(Item);
    TestFalse(TEXT("SI lattice mutation rejected"),Certificate->ValidateFracture(Certificate->GetSnapshot(),Certificate->GetMaterials(),Origin+FVector(.001,0,0),Cell));
    RuneRoomSparseFracture::FInput Input;
    Input.RootCertificate=Certificate; Input.Snapshot=Certificate->GetSnapshot(); Input.Materials=Certificate->GetMaterials();
    Input.OriginM=Origin; Input.CellSizeM=Cell; Input.Max=FIntVector::ZeroValue;
    TestTrue(TEXT("generated original legitimate ticket"),Room->IssueFractureRequest(*Item,Input));
    auto Queue=MakeShared<RuneRoomSparseFracture::FQueue>(Budget);
    {
        RuneRoomSparseFracture::FJob Job(Queue),Replay(Queue);
        TestTrue(TEXT("generated fracture admitted"),Job.Begin(Input));
        TestFalse(TEXT("generated ticket replay denied"),Replay.Begin(Input));
        Job.Cancel(); int32 Used=0;
        while(Job.Status()==RuneRoomSparseFracture::EStatus::Cleaning) Job.Pump(4096,Used);
    }
    Queue->ReleaseRetiredSources(); Input.Ticket.Reset();
    Preparation.Cancel(); TestFalse(TEXT("cancel clears own publication"),Preparation.Published().IsValid());
    TestTrue(TEXT("retained immutable original still valid"),Valid());
    World->DestroyWorld(false); return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneGeneratedReadyAdmissionF2b4,
    "Game.Runes.Physics.FullRoom.GeneratedReadyAdmissionF2b4",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneGeneratedReadyAdmissionF2b4::RunTest(const FString&)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!World) return false;
    auto* Room=World->SpawnActor<ARunePhysicsTestRoom>();
    if(!Room) { World->DestroyWorld(false); return false; }
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>(); Room->SourceBudget=Budget;
    auto* Item=Room->CreateItem(TEXT("generated-metal-ready"),EMaterialType::Metal,.0059,1.05,FVector::ZeroVector);
    if(!Item) { World->DestroyWorld(false); return false; }
    FString Error;
    if(!TestTrue(TEXT("initial source begin"),Item->BeginRoomSource(Budget,Error)))
    { World->DestroyWorld(false); return false; }
    int64 Guard=8*RuneRoomVoxelSource::MaxTriangleTests;
    while(Guard>0 && Item->RoomPrepStage!=6)
    {
        int32 Used=0;
        if(!Item->PumpRoomSource(257,Used,Error) || Used<=0 || Used>257) break;
        Guard-=Used;
    }
    TestEqual(TEXT("initial generated renderer awaiting fenced commit"),Item->RoomPrepStage,uint8(6));
    TestTrue(TEXT("certificate retained by item"),Item->CertifiedSource.IsValid());
    TestTrue(TEXT("preparation pending until fence"),Item->HasRoomSourcePending());
    TestFalse(TEXT("readiness not claimed before renderer fence"),Item->IsRoomSourceReady());
    TestTrue(TEXT("no static cube fallback"),Item->MeshParts.IsEmpty() && !Item->PendingSourceMesh);
    RuneRoomSourcePreparation::FCurrentState Current;
    TestTrue(TEXT("exact generated live context readable"),Item->ReadCurrentRoomSourceState(Current));
    TestTrue(TEXT("metal analytic descriptor identity"),Current.bGenerated && Current.Generated.Revision==5 &&
        Current.Generated.HalfExtentCm==FVector3f(12,12,50));
    if(Item->CertifiedSource)
        TestEqual(TEXT("ready sparse snapshot revision distinct from analytic revision"),Item->CertifiedSource->GetSnapshot()->Revision(),uint64(0));
    Item->AbortGeneratedReplacement();
    int32 TerminalUsed=0;
    TestFalse(TEXT("cancelled mesh exits stage6 instead of waiting forever"),Item->PumpRoomSource(1,TerminalUsed,Error));
    TestTrue(TEXT("terminal diagnostic and cancelled readiness"),Error.Contains(TEXT("terminal")) && !Item->HasRoomSourcePending() && !Item->IsRoomSourceReady());
    for(int32 I=0;I<4096 && !ARunePhysicsTestItem::ReleaseGeneratedAtLifecycleBoundary();++I) {}
    World->DestroyWorld(false); return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneGeneratedNonidentityFrameF2b4R,
    "Game.Runes.Physics.FullRoom.GeneratedNonidentityFrameF2b4R",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneGeneratedNonidentityFrameF2b4R::RunTest(const FString&)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!World) return false;
    auto* Room=World->SpawnActor<ARunePhysicsTestRoom>();
    if(!Room) { World->DestroyWorld(false); return false; }
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>(); Room->SourceBudget=Budget;
    auto* Item=Room->CreateItem(TEXT("generated-frame"),EMaterialType::Wood,.09,1.1,FVector(2,3,4));
    if(!Item) { World->DestroyWorld(false); return false; }
    Item->CancelRoomSource(); Item->bRoomSourcePending=true;
    Item->PendingGeneratedDescriptor.HalfExtentCm=FVector3f(18,18,75);
    Item->PendingGeneratedDescriptor.Revision=5;
    const FTransform Frame(FQuat(FVector(1,2,3).GetSafeNormal(),.173),FVector(.1,-.2,.3),FVector(1.1,.9,1.03));
    Item->PendingSourceTransform=Frame;
    RuneRoomSourcePreparation::FCurrentState Before,After;
    TestTrue(TEXT("nonidentity request readable"),Item->ReadCurrentRoomSourceState(Before));
    RuneRoomSourcePreparation::FPreparation Preparation(Budget); FString Error;
    if(!TestTrue(TEXT("nonidentity generated BeginRoom"),Preparation.BeginGeneratedRoom(*Item,
        Item->PendingGeneratedDescriptor,FTransform3f(Frame),EMaterialType::Wood,Error)) ||
        !TestTrue(TEXT("nonidentity full certification"),FinishGenerated(Preparation,Error)))
    { AddError(Error); World->DestroyWorld(false); return false; }
    const auto Certificate=Preparation.Published();
    if(!Certificate) { World->DestroyWorld(false); return false; }
    const FVector Center=FVector(Certificate->GetSupport().CenterOfMass());
    TestTrue(TEXT("nonidentity nonzero recenter"),!Center.IsNearlyZero(1.e-6));
    FRuneRoomGeneratedFrameTestAccess::Commit(*Item,Center);
    Item->bRoomSourceInvalidated=false;
    TestTrue(TEXT("committed generated context readable"),Item->ReadCurrentRoomSourceState(After));
    TestTrue(TEXT("exact authored source transform survives COM shift without inverse reconstruction"),After.MatchesSource(Before));
    const FVector Origin=FVector(Certificate->GetLatticeCm().Origin)*.01;
    const FVector Cell=FVector(Certificate->GetLatticeCm().CellSize)*.01;
    TestTrue(TEXT("nonidentity certificate live after recenter"),Certificate->ValidateFracture(
        Certificate->GetSnapshot(),Certificate->GetMaterials(),Origin,Cell));
    TestEqual(TEXT("generated original sparse revision remains zero"),Certificate->GetSnapshot()->Revision(),uint64(0));
    World->DestroyWorld(false); return true;
}
#endif
