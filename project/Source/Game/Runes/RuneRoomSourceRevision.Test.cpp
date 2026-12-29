#include "Misc/AutomationTest.h"
#include "RuneRoomSourceMaterial.h"
#include <limits>
#include "RuneRoomResidentDescription.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "RuneRoomSparseFracture.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshAttributes.h"
#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
struct FRuneRoomOwnerGenerationTestAccess
{
    static bool Read(const ARunePhysicsTestRoom& Room, const ARunePhysicsTestItem& Item, uint64& Token)
    { return Room.GetFracturableSourceGeneration(Item,Token); }
    static void Revoke(ARunePhysicsTestRoom& Room) { Room.bSourceOwnersRevoked=true; }
    static void Exhaust(ARunePhysicsTestRoom& Room) { Room.NextSourceOwnerGeneration=MAX_uint64; }
    static void ExhaustRequests(ARunePhysicsTestRoom& Room) { Room.NextFractureOrdinal=MAX_uint64; }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomOwnerGenerationR2C,
    "Game.Runes.Physics.FullRoom.OwnerGenerationR2C",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomOwnerGenerationR2C::RunTest(const FString&)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!World) { AddError(TEXT("world allocation failed")); return false; }
    ARunePhysicsTestRoom* Room=World->SpawnActor<ARunePhysicsTestRoom>();
    if(!Room) { AddError(TEXT("room allocation failed")); World->DestroyWorld(false); return false; }
    ARunePhysicsTestItem* First=Room->CreateItem(TEXT("generation-first"),EMaterialType::Stone,.01,.1,FVector::ZeroVector);
    if(!First) { AddError(TEXT("native room enrollment failed")); World->DestroyWorld(false); return false; }
    uint64 Old=0, Current=0;
    TestTrue(TEXT("native legitimate enrollment"),FRuneRoomOwnerGenerationTestAccess::Read(*Room,*First,Old));
    TestTrue(TEXT("nonzero enrollment token"),Old!=0);
    First->Material=EMaterialType::Water;
    TestFalse(TEXT("water replacement rejected"),FRuneRoomOwnerGenerationTestAccess::Read(*Room,*First,Current));
    TestEqual(TEXT("rejection clears token"),Current,uint64(0));
    First->Material=EMaterialType::Stone;
    Room->Items.Remove(First);
    TestFalse(TEXT("membership revocation rejected"),FRuneRoomOwnerGenerationTestAccess::Read(*Room,*First,Current));
    First->Destroy();
    ARunePhysicsTestItem* Second=Room->CreateItem(TEXT("generation-second"),EMaterialType::Stone,.01,.1,FVector::ZeroVector);
    if(!Second) { AddError(TEXT("replacement enrollment failed")); World->DestroyWorld(false); return false; }
    TestTrue(TEXT("replacement legitimate enrollment"),FRuneRoomOwnerGenerationTestAccess::Read(*Room,*Second,Current));
    TestTrue(TEXT("slot reuse cannot reproduce old token"),Current>Old);
    FRuneRoomOwnerGenerationTestAccess::Exhaust(*Room);
    TestNull(TEXT("generation exhaustion fails closed"),Room->CreateItem(TEXT("overflow"),EMaterialType::Stone,.01,.1,FVector::ZeroVector));
    FRuneRoomOwnerGenerationTestAccess::Revoke(*Room);
    TestFalse(TEXT("room revocation rejects token"),FRuneRoomOwnerGenerationTestAccess::Read(*Room,*Second,Current));
    World->DestroyWorld(false);
    return true;
}
struct FRuneRoomCommittedFrameTestAccess
{
    static void Commit(ARunePhysicsTestItem& Item, UStaticMeshComponent& Visual, const FVector& Center)
    {
        Item.CommittedSourceTransform=Item.PendingSourceTransform;
        Item.CommittedVisualTransform=Item.PendingSourceTransform;
        Item.CommittedVisualTransform.SetTranslation(Item.PendingSourceTransform.GetTranslation()-Center*100);
        Item.CommittedSourceCenterLocalM=Center;
        Visual.SetRelativeTransform(Item.PendingSourceTransform);
        Visual.SetRelativeLocation(Item.PendingSourceTransform.GetTranslation()-Center*100);
        Item.SourceCenterLocalM=Center;
        Item.bRoomSourcePending=false;
    }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomLiveAdmissionR2D,
    "Game.Runes.Physics.FullRoom.LiveAdmissionR2D",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomLiveAdmissionR2D::RunTest(const FString&)
{
#if WITH_EDITORONLY_DATA
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!World) { AddError(TEXT("world allocation failed")); return false; }
    ARunePhysicsTestRoom* Room=World->SpawnActor<ARunePhysicsTestRoom>();
    if(!Room) { AddError(TEXT("room allocation failed")); World->DestroyWorld(false); return false; }
    ARunePhysicsTestItem* Item=Room->CreateItem(TEXT("live-admission"),EMaterialType::Stone,.01,.1,FVector::ZeroVector);
    if(!Item) { AddError(TEXT("native enrollment failed")); World->DestroyWorld(false); return false; }
    UStaticMesh* Mesh=NewObject<UStaticMesh>(Item);
    if(!Mesh) { AddError(TEXT("mesh allocation failed")); World->DestroyWorld(false); return false; }
    Mesh->AddSourceModel();
    FMeshDescription* D=Mesh->CreateMeshDescription(0);
    if(!D) { AddError(TEXT("resident description allocation failed")); World->DestroyWorld(false); return false; }
    FStaticMeshAttributes Attributes(*D); Attributes.Register();
    auto Positions=Attributes.GetVertexPositions();
    const FPolygonGroupID Group=D->CreatePolygonGroup();
    Attributes.GetPolygonGroupMaterialSlotNames()[Group]=FName(TEXT("Stone"));
    Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr,FName(TEXT("Stone")),FName(TEXT("Stone"))));
    const FVector3f P[]={FVector3f(0,0,0),FVector3f(100,0,0),FVector3f(100,100,0),FVector3f(0,100,0),
        FVector3f(0,0,100),FVector3f(100,0,100),FVector3f(100,100,100),FVector3f(0,100,100)};
    FVertexID Vertices[8];
    for(int32 I=0; I<8; ++I) { Vertices[I]=D->CreateVertex(); Positions[Vertices[I]]=P[I]; }
    const int32 Faces[][3]={{0,2,1},{0,3,2},{4,5,6},{4,6,7},{0,1,5},{0,5,4},
        {1,2,6},{1,6,5},{2,3,7},{2,7,6},{3,0,4},{3,4,7}};
    for(const auto& Face:Faces)
    {
        TArray<FVertexInstanceID> Instances;
        for(int32 V:Face) Instances.Add(D->CreateVertexInstance(Vertices[V]));
        D->CreatePolygon(Group,Instances);
    }
    Item->CancelRoomSource(); Item->bRoomSourcePending=true;
    const FTransform SourceTransform(FQuat(FVector(1,2,3).GetSafeNormal(),.173),
        FVector(.1,-.2,.3),FVector(1.1,.9,1.03));
    Item->PendingSourceMesh=Mesh; Item->PendingSourceTransform=SourceTransform;
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>();
    RuneRoomSourcePreparation::FPreparation Preparation(Budget); FString Error;
    if(!TestTrue(TEXT("legitimate native BeginRoom"),Preparation.BeginRoom(*Item,Mesh,FTransform3f(SourceTransform),
        TEXT("synthetic:R2D"),EMaterialType::Stone,1,Error)))
    { World->DestroyWorld(false); return false; }
    int64 Guard=8*RuneRoomVoxelSource::MaxTriangleTests;
    while(Guard>0 && Preparation.State()!=RuneRoomSourcePreparation::EState::Ready)
    {
        int32 Used=0;
        if(!Preparation.Pump(RuneRoomVoxelSource::PumpUnits,Used,Error) || Used<=0) break;
        Guard-=Used;
    }
    const auto Certificate=Preparation.Published();
    if(!TestTrue(TEXT("legitimate issued certificate"),Certificate.IsValid()))
    { AddError(Error); World->DestroyWorld(false); return false; }
    Item->bRoomSourceInvalidated=false;
    RuneRoomSparseFracture::FInput Input;
    Input.RootCertificate=Certificate; Input.Snapshot=Certificate->GetSnapshot(); Input.Materials=Certificate->GetMaterials();
    Input.OriginM=FVector(Certificate->GetLatticeCm().Origin)*.01;
    Input.CellSizeM=FVector(Certificate->GetLatticeCm().CellSize)*.01;
    Input.Max=FIntVector::ZeroValue;
    const auto Valid=[&](){ return Certificate->ValidateFracture(Input.Snapshot,Input.Materials,Input.OriginM,Input.CellSizeM); };
    auto Queue=MakeShared<RuneRoomSparseFracture::FQueue>(Budget);
    TestTrue(TEXT("legitimate live validation"),Valid());
    Room->SourceBudget=Budget;
    TestTrue(TEXT("room ticket issuance"),Room->IssueFractureRequest(*Item,Input));
    { RuneRoomSparseFracture::FJob Job(Queue); TestTrue(TEXT("legitimate FJob admission"),Job.Begin(Input)); }
    { RuneRoomSparseFracture::FJob Replay(Queue); TestFalse(TEXT("cancelled admission ticket cannot replay"),Replay.Begin(Input)); }
    Input.Ticket.Reset();
    // Tickets bind exact parameters and are single-use across independent queues.
    auto Fresh=[&]() { auto I=Input; I.Ticket.Reset(); return I; };
    auto A=Fresh(), B=Fresh(); A.Seed=113; B.Seed=113;
    TestTrue(TEXT("sibling request A"),Room->IssueFractureRequest(*Item,A));
    TestTrue(TEXT("sibling request B"),Room->IssueFractureRequest(*Item,B));
    TestTrue(TEXT("room-wide sibling ordinals differ"),A.RequestOrdinal!=0 && B.RequestOrdinal>A.RequestOrdinal);
    auto Third=Fresh(); TestFalse(TEXT("two retained ticket cap"),Room->IssueFractureRequest(*Item,Third));
    auto Queue2=MakeShared<RuneRoomSparseFracture::FQueue>(Budget);
    { RuneRoomSparseFracture::FJob J(Queue); TestTrue(TEXT("first queue consumes"),J.Begin(A)); J.Cancel(); int32 U=0;
      while(J.Status()==RuneRoomSparseFracture::EStatus::Cleaning) J.Pump(1,U);
      TestTrue(TEXT("ticket cancel exact terminal"),J.Status()==RuneRoomSparseFracture::EStatus::Cancelled); }
    Queue->ReleaseRetiredSources();
    { RuneRoomSparseFracture::FJob J(Queue2); TestFalse(TEXT("second queue cannot replay"),J.Begin(A)); }
    const uint64 Burned=B.RequestOrdinal;
    // The active first job owns its ticket until destruction; replay fails while running too.
    { RuneRoomSparseFracture::FJob Running(Queue), Replay(Queue2);
      TestTrue(TEXT("second ticket running admission"),Running.Begin(B));
      TestFalse(TEXT("running replay across queues"),Replay.Begin(B)); Running.Cancel(); int32 U=0;
      while(Running.Status()==RuneRoomSparseFracture::EStatus::Cleaning) Running.Pump(1,U);
      TestTrue(TEXT("running ticket cancel exact terminal"),Running.Status()==RuneRoomSparseFracture::EStatus::Cancelled); }
    Queue->ReleaseRetiredSources();
    B.Ticket.Reset(); B=Fresh(); TestTrue(TEXT("fresh mutation ticket"),Room->IssueFractureRequest(*Item,B));
    auto Changed=B; ++Changed.Seed;
    { RuneRoomSparseFracture::FJob J(Queue2); TestFalse(TEXT("seed mutation rejected"),J.Begin(Changed)); }
    { RuneRoomSparseFracture::FJob J(Queue); TestFalse(TEXT("failed ticket burned"),J.Begin(B)); }
    A.Ticket.Reset(); B.Ticket.Reset(); Changed.Ticket.Reset();
    auto Parameters=Fresh(); TestTrue(TEXT("parameter ticket"),Room->IssueFractureRequest(*Item,Parameters));
    TestTrue(TEXT("no ordinal refund"),Parameters.RequestOrdinal>Burned);
    Parameters.WorkLimit++;
    { RuneRoomSparseFracture::FJob J(Queue); TestFalse(TEXT("work limit mutation rejected"),J.Begin(Parameters)); }
    Parameters.Ticket.Reset();
    auto Ready=Fresh(); TestTrue(TEXT("ready ticket"),Room->IssueFractureRequest(*Item,Ready));
    { RuneRoomSparseFracture::FJob J(Queue); TestTrue(TEXT("ready admission"),J.Begin(Ready));
      int32 Used=0; int64 ReadyGuard=Ready.WorkLimit+(RuneRoomSparseFracture::MaxFragments*(RuneRoomSparseVoxel::MaxChunks+1)+RuneRoomSparseVoxel::MaxChunks+16)*(RuneRoomSparseVoxel::MaxChunks+RuneRoomSparseFracture::MaxFragments+1);
      while((J.Status()==RuneRoomSparseFracture::EStatus::Running || J.Status()==RuneRoomSparseFracture::EStatus::Cleaning) && ReadyGuard>0) { J.Pump(4096,Used); ReadyGuard-=Used; if(!Used) break; }
      if(Queue->Retirements()) Queue->ReleaseRetiredSources();
      TestTrue(TEXT("ready result"),J.Status()==RuneRoomSparseFracture::EStatus::Ready);
      auto Result=J.Output();
      if(Result) for(int32 K=0; K<Result->FragmentCount; ++K)
      {
          const auto& Id=Result->Fragments[K].Id;
          TestEqual(TEXT("production ID root"),Id.Root,Ready.Snapshot->SourceId());
          TestEqual(TEXT("production ID seed"),Id.Seed,Ready.Seed);
          TestEqual(TEXT("production ID ordinal"),Id.Ordinal,Ready.RequestOrdinal);
          TestEqual(TEXT("production ID version"),Id.Version,RuneRoomSparseFracture::AlgorithmVersion);
          TestTrue(TEXT("production ID namespace valid"),Id.RoomNamespace.IsValid());
          TestTrue(TEXT("production ID anchor valid"),Id.Anchor>=0);
      } }
    { RuneRoomSparseFracture::FJob J(Queue2); TestFalse(TEXT("ready ticket replay rejected"),J.Begin(Ready)); }
    Ready.Ticket.Reset();
    auto Stale=Fresh(); TestTrue(TEXT("stale enrollment ticket"),Room->IssueFractureRequest(*Item,Stale));
    Room->Items.Remove(Item);
    { RuneRoomSparseFracture::FJob J(Queue); TestFalse(TEXT("revoked enrollment ticket"),J.Begin(Stale)); }
    Room->Items.Add(Item); Stale.Ticket.Reset();
    // Every bound field gets its own capability. Rejected mutation burns that capability.
    using FInput=RuneRoomSparseFracture::FInput;
    TArray<TFunction<void(FInput&)>> Mutations;
    Mutations.Add([](FInput& I){ I.Snapshot.Reset(); });
    Mutations.Add([](FInput& I){ I.RootCertificate.Reset(); });
    Mutations.Add([](FInput& I){ I.Materials=RuneRoomSourceMaterial::FRegistry(); });
    Mutations.Add([](FInput& I){ I.OriginM.X+=.001; });
    Mutations.Add([](FInput& I){ I.CellSizeM.Y+=.001; });
    Mutations.Add([](FInput& I){ I.Min.X++; });
    Mutations.Add([](FInput& I){ I.Max.Z++; });
    Mutations.Add([](FInput& I){ I.Seed++; });
    Mutations.Add([](FInput& I){ I.RequestOrdinal++; });
    Mutations.Add([](FInput& I){ I.WorkLimit++; });
    Mutations.Add([](FInput& I){ I.ProposedEnergyJ+=1; });
    Mutations.Add([](FInput& I){ I.FragmentCap--; });
    Mutations.Add([](FInput& I){ I.GrainAxis=(I.GrainAxis+1)%3; });
    Mutations.Add([](FInput& I){ I.bWater=true; });
    Mutations.Add([](FInput& I){ I.bProtectedShell=true; });
    for(int32 K=0; K<Mutations.Num(); ++K)
    {
        auto Original=Fresh(); TestTrue(FString::Printf(TEXT("field%d issuance"),K),Room->IssueFractureRequest(*Item,Original));
        const uint64 Before=Budget->Used(RuneRoomSparseVoxel::EPool::Voxel);
        auto Mutated=Original; Mutations[K](Mutated);
        RuneRoomSparseFracture::FJob Bad(Queue), Replay(Queue2);
        TestFalse(FString::Printf(TEXT("field%d rejects"),K),Bad.Begin(Mutated));
        TestFalse(FString::Printf(TEXT("field%d burned"),K),Replay.Begin(Original));
        TestEqual(TEXT("mutation no scratch/admission"),Queue->Jobs(),0);
        TestEqual(TEXT("mutation retains reservation"),Budget->Used(RuneRoomSparseVoxel::EPool::Voxel),Before);
    }
    auto Synthetic=Fresh(); Synthetic.bUncertifiedFixtureForTest=true;
    TestFalse(TEXT("synthetic flag cannot issue production ticket"),Room->IssueFractureRequest(*Item,Synthetic));
    for(int32 K=0; K<4; ++K)
    {
        auto Invalid=Fresh();
        if(K==0) Invalid.WorkLimit=0;
        if(K==1) Invalid.ProposedEnergyJ=-1;
        if(K==2) Invalid.FragmentCap=0;
        if(K==3) Invalid.Max=FIntVector(-1,0,0);
        TestFalse(TEXT("invalid fields refused at issuance"),Room->IssueFractureRequest(*Item,Invalid));
        TestFalse(TEXT("invalid issuance no capability"),Invalid.Ticket.IsValid());
    }
    auto Failed=Fresh(); Failed.WorkLimit=1;
    TestTrue(TEXT("workfail issuance"),Room->IssueFractureRequest(*Item,Failed));
    { RuneRoomSparseFracture::FJob J(Queue); TestTrue(TEXT("workfail admission"),J.Begin(Failed));
      int32 Used=0; J.Pump(4096,Used); TestTrue(TEXT("workfail terminal"),J.Status()==RuneRoomSparseFracture::EStatus::Failed); }
    { RuneRoomSparseFracture::FJob J(Queue2); TestFalse(TEXT("failed replay across queues"),J.Begin(Failed)); }
    Failed.Ticket.Reset();
    auto* OtherItem=Room->CreateItem(TEXT("not-original-owner"),EMaterialType::Stone,.01,.1,FVector::ZeroVector);
    if(OtherItem) { auto Cross=Fresh(); TestFalse(TEXT("original certificate cannot impersonate child"),Room->IssueFractureRequest(*OtherItem,Cross)); }
    auto RevisionTicket=Fresh(); TestTrue(TEXT("revision ticket"),Room->IssueFractureRequest(*Item,RevisionTicket));
    RuneRoomSparseVoxel::FEdit RevisionEdit; RuneRoomSparseVoxel::FSource Revised;
    TestTrue(TEXT("revision edit begin"),RevisionEdit.Begin(Input.Snapshot)==RuneRoomSparseVoxel::EResult::Ok);
    RuneRoomSparseVoxel::FCell Cell; Input.Snapshot->Read(FIntVector::ZeroValue,Cell);
    TestTrue(TEXT("revision cell write"),RevisionEdit.Set(FIntVector::ZeroValue,Cell)==RuneRoomSparseVoxel::EResult::Ok);
    TestTrue(TEXT("revision commit"),RevisionEdit.Commit(Revised)==RuneRoomSparseVoxel::EResult::Ok);
    auto RevisionMutation=RevisionTicket; RevisionMutation.Snapshot=Revised;
    { RuneRoomSparseFracture::FJob J(Queue), Replay(Queue2); TestFalse(TEXT("replacement revision rejected"),J.Begin(RevisionMutation)); TestFalse(TEXT("revision burns ticket"),Replay.Begin(RevisionTicket)); }
    RevisionTicket.Ticket.Reset(); RevisionMutation.Ticket.Reset();
    RuneRoomSparseVoxel::FSource Unrelated;
    TestTrue(TEXT("same numeric root constructed"),RuneRoomSparseVoxel::FSnapshot::Create(Budget,Input.Snapshot->Dimensions(),Input.Snapshot->SourceId(),Unrelated)==RuneRoomSparseVoxel::EResult::Ok);
    auto RootTicket=Fresh(); TestTrue(TEXT("root ticket"),Room->IssueFractureRequest(*Item,RootTicket));
    auto RootMutation=RootTicket; RootMutation.Snapshot=Unrelated;
    TestFalse(TEXT("same numeric ID is not root authority"),Certificate->ValidateFracture(Unrelated,Input.Materials,Input.OriginM,Input.CellSizeM));
    { RuneRoomSparseFracture::FJob J(Queue), Replay(Queue2); TestFalse(TEXT("unrelated pointer rejects"),J.Begin(RootMutation)); TestFalse(TEXT("unrelated root burns ticket"),Replay.Begin(RootTicket)); }
    RootTicket.Ticket.Reset(); RootMutation.Ticket.Reset();
    auto* OtherRoom=World->SpawnActor<ARunePhysicsTestRoom>();
    if(OtherRoom) { auto Cross=Fresh(); TestFalse(TEXT("cross-room certificate cannot issue"),OtherRoom->IssueFractureRequest(*Item,Cross)); }
    FRuneRoomOwnerGenerationTestAccess::ExhaustRequests(*Room);
    auto Exhausted=Fresh(); TestFalse(TEXT("ordinal exhaustion no wrap"),Room->IssueFractureRequest(*Item,Exhausted));
    TestFalse(TEXT("exhaustion no ticket"),Exhausted.Ticket.IsValid());
    Item->PositionM+=FVector(2,3,4);
    TestTrue(TEXT("finite body translation does not change local source"),Valid());
    Item->PendingSourceTransform.SetTranslation(FVector(1,0,0));
    TestFalse(TEXT("stale source translation"),Valid());
    { RuneRoomSparseFracture::FJob Job(Queue); TestFalse(TEXT("stale FJob admission"),Job.Begin(Input)); TestEqual(TEXT("no admitted work"),Queue->Jobs(),0); }
    Item->PendingSourceTransform=SourceTransform;
    Item->PendingSourceTransform.SetScale3D(FVector(2,1,1));
    TestFalse(TEXT("stale source scale"),Valid());
    Item->PendingSourceTransform=SourceTransform;
    Item->PendingSourceTransform.SetRotation(FQuat(FVector::UpVector,.1));
    TestFalse(TEXT("stale source rotation"),Valid());
    Item->PendingSourceTransform=SourceTransform;
    Item->PositionM.X=std::numeric_limits<double>::infinity();
    TestFalse(TEXT("nonfinite moving body rejected"),Valid());
    Item->PositionM=FVector::ZeroVector;
    UStaticMeshComponent* Visual=NewObject<UStaticMeshComponent>(Item);
    if(!Visual) { AddError(TEXT("visual allocation failed")); World->DestroyWorld(false); return false; }
    Visual->SetStaticMesh(Mesh); Item->MeshParts.Add(Visual);
    const FVector Center=FVector(Certificate->GetSupport().CenterOfMass());
    FRuneRoomCommittedFrameTestAccess::Commit(*Item,*Visual,Center);
    const FTransform ExpectedVisual=Visual->GetRelativeTransform();
    TestTrue(TEXT("nonidentity committed recentered source matches exact preparation frame"),Valid());
    Visual->SetRelativeLocation(ExpectedVisual.GetTranslation()+FVector(.001,0,0));
    TestFalse(TEXT("committed live translation mutation rejected"),Valid());
    Visual->SetRelativeTransform(ExpectedVisual);
    Visual->SetRelativeScale3D(FVector(2,1,1));
    TestFalse(TEXT("committed live scale mutation rejected"),Valid());
    Visual->SetRelativeTransform(ExpectedVisual);
    Visual->SetRelativeRotation(FQuat(FVector::UpVector,.1));
    TestFalse(TEXT("committed live rotation mutation rejected"),Valid());
    Visual->SetRelativeTransform(ExpectedVisual);
    Item->SourceCenterLocalM+=FVector(.001,0,0);
    TestFalse(TEXT("committed center mutation rejected"),Valid());
    Item->SourceCenterLocalM=Center;
    TestTrue(TEXT("unchanged committed frame restored"),Valid());
    double FRuneRoomMaterial::* Fields[]={&FRuneRoomMaterial::Density,&FRuneRoomMaterial::SpecificHeat,
        &FRuneRoomMaterial::Conductivity,&FRuneRoomMaterial::Friction,&FRuneRoomMaterial::Restitution,&FRuneRoomMaterial::FractureJ};
    const auto Profile=Item->Profile;
    for(auto Field:Fields) { Item->Profile.*Field+=.001; TestFalse(TEXT("stale live profile field"),Valid()); Item->Profile=Profile; }
    ++Item->RoomSourceGeneration;
    TestFalse(TEXT("stale item generation"),Valid());
    --Item->RoomSourceGeneration;
    const auto Prior=Preparation.Published();
    for(int32 Mutation=0; Mutation<4; ++Mutation)
    {
        Item->bRoomSourcePending=true; Item->PendingSourceMesh=Mesh;
        Item->PendingSourceTransform=SourceTransform; Item->Profile=Profile;
        if(!TestTrue(TEXT("replacement legitimate BeginRoom"),Preparation.BeginRoom(*Item,Mesh,
            FTransform3f(SourceTransform),TEXT("synthetic:R2D"),EMaterialType::Stone,1,Error))) break;
        TestTrue(TEXT("prior publication retained during replacement"),Preparation.Published()==Prior);
        Guard=8*RuneRoomVoxelSource::MaxTriangleTests;
        while(Guard>0 && Preparation.State()!=RuneRoomSourcePreparation::EState::CacheWriting)
        {
            int32 Used=0;
            if(!Preparation.Pump(1,Used,Error) || Used<=0) break;
            Guard-=Used;
        }
        if(!TestTrue(TEXT("replacement reaches prepublication boundary"),
            Preparation.State()==RuneRoomSourcePreparation::EState::CacheWriting)) break;
        if(Mutation==0) Item->PendingSourceTransform.SetTranslation(SourceTransform.GetTranslation()+FVector(.001,0,0));
        else if(Mutation==1) Item->Profile.Friction+=.001;
        else if(Mutation==2) ++Item->RoomSourceGeneration;
        else Item->CancelRoomSource();
        bool Accepted=true;
        Guard=8*RuneRoomVoxelSource::MaxTriangleTests;
        while(Guard>0 && Preparation.State()!=RuneRoomSourcePreparation::EState::Failed &&
            Preparation.State()!=RuneRoomSourcePreparation::EState::Ready)
        {
            int32 Used=0;
            Accepted=Preparation.Pump(1,Used,Error);
            if(!Accepted || Used<=0) break;
            Guard-=Used;
        }
        TestFalse(FString::Printf(TEXT("publication mutation %d rejected"),Mutation),Accepted);
        TestTrue(TEXT("replacement fails closed"),Preparation.State()==RuneRoomSourcePreparation::EState::Failed);
        TestTrue(TEXT("failed replacement retains exact prior publication"),Preparation.Published()==Prior);
        TestTrue(TEXT("failed replacement retains prior snapshot"),Preparation.Published()->GetSnapshot()==Input.Snapshot);
        TestTrue(TEXT("failed replacement retains prior registry"),Preparation.Published()->GetMaterials().ExactlyMatches(Input.Materials));
        if(Mutation==0 || Mutation==1)
        {
            Item->PendingSourceTransform=SourceTransform; Item->Profile=Profile;
            TestTrue(TEXT("prior certificate valid after reversible mutation restored"),Valid());
        }
        else TestFalse(TEXT("prior certificate retained but generation-revoked"),Valid());
    }
    Item->CancelRoomSource();
    TestFalse(TEXT("cancelled certificate rejected"),Valid());
    TestTrue(TEXT("preparation prior publication retained"),Preparation.Published()==Prior);
    FRuneRoomOwnerGenerationTestAccess::Revoke(*Room);
    TestFalse(TEXT("revoked native owner rejected"),Valid());
    World->DestroyWorld(false);
#else
    AddError(TEXT("resident synthetic issuance fixture requires editor-only data"));
    return false;
#endif
    return true;
}
namespace RuneRoomSourceMaterial
{
// Private mutation seam cannot issue certificates.
struct FRegistryBindingTestAccess
{
    static FDeclaration& Declaration(FRegistry& R) { return R.Declaration; }
    static void Invalidate(FRegistry& R) { R.bValid = false; }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRegistryCertificateBindingR2B,
    "Game.Runes.Physics.FullRoom.RegistryCertificateBindingR2B",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRegistryCertificateBindingR2B::RunTest(const FString&)
{
    using namespace RuneRoomSourceMaterial;
    FString Error;
    FRegistry Base;
    TestTrue(TEXT("legitimate declaration"), Base.Begin(TEXT("synthetic:R2B"), EMaterialType::Stone, Error));
    Base.DeclareSection(0, Error); Base.DeclareSection(255, Error);
    const FRegistry Prior = Base;
    for (EMaterialType Material : { EMaterialType::Wood, EMaterialType::Metal, EMaterialType::Stone })
    {
        FRegistry Legitimate;
        TestTrue(TEXT("all supported solid declarations"), Legitimate.Begin(TEXT("synthetic:R2B"), Material, Error));
        Legitimate.DeclareSection(7, Error);
        const FRegistry Copy = Legitimate;
        TestTrue(TEXT("legitimate solid copy"), Legitimate.ExactlyMatches(Copy));
    }
    FRegistry Independent;
    Independent.Begin(TEXT("synthetic:R2B"), EMaterialType::Stone, Error);
    Independent.DeclareSection(255, Error); Independent.DeclareSection(0, Error);
    TestTrue(TEXT("independent legitimate match both ways"), Base.ExactlyMatches(Independent) && Independent.ExactlyMatches(Base));
    FRegistry Empty;
    TestFalse(TEXT("uninitialized self invalid"), Empty.ExactlyMatches(Empty));
    FRegistry Swap;
    Swap.Begin(TEXT("synthetic:R2B"), EMaterialType::Stone, Error);
    Swap.DeclareSection(0, Error); Swap.DeclareSection(254, Error);
    TestFalse(TEXT("same count swapped section"), Base.ExactlyMatches(Swap));
    FRegistry Asset;
    Asset.Begin(TEXT("synthetic:r2b"), EMaterialType::Stone, Error);
    Asset.DeclareSection(0, Error); Asset.DeclareSection(255, Error);
    TestEqual(TEXT("provenance same hash"), Base.MappingHash(), Asset.MappingHash());
    TestFalse(TEXT("case-sensitive provenance"), Base.ExactlyMatches(Asset));
    double FRuneRoomMaterial::* Fields[] = { &FRuneRoomMaterial::Density, &FRuneRoomMaterial::SpecificHeat,
        &FRuneRoomMaterial::Conductivity, &FRuneRoomMaterial::Friction, &FRuneRoomMaterial::Restitution, &FRuneRoomMaterial::FractureJ };
    const TCHAR* Names[] = { TEXT("Density"), TEXT("SpecificHeat"), TEXT("Conductivity"), TEXT("Friction"), TEXT("Restitution"), TEXT("FractureJ") };
    for (int32 I = 0; I < UE_ARRAY_COUNT(Fields); ++I)
    {
        FRegistry Mutated = Base;
        FRegistryBindingTestAccess::Declaration(Mutated).Profile.*Fields[I] += 0.001;
        TestEqual(FString::Printf(TEXT("same hash %s"), Names[I]), Base.MappingHash(), Mutated.MappingHash());
        TestFalse(FString::Printf(TEXT("profile mutation %s"), Names[I]), Base.ExactlyMatches(Mutated));
        const double BadValues[] = { std::numeric_limits<double>::quiet_NaN(),
            std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() };
        for (double Bad : BadValues)
        {
            FRegistry Nonfinite = Base;
            FRegistryBindingTestAccess::Declaration(Nonfinite).Profile.*Fields[I] = Bad;
            TestFalse(FString::Printf(TEXT("nonfinite self %s"), Names[I]), Nonfinite.ExactlyMatches(Nonfinite));
            TestFalse(TEXT("nonfinite candidate"), Base.ExactlyMatches(Nonfinite));
        }
    }
    FRegistry Fracture = Base;
    ++FRegistryBindingTestAccess::Declaration(Fracture).FractureId;
    TestEqual(TEXT("fracture id same hash"), Base.MappingHash(), Fracture.MappingHash());
    TestFalse(TEXT("fracture id mismatch"), Base.ExactlyMatches(Fracture));
    FRegistry Physical = Base;
    FRegistryBindingTestAccess::Declaration(Physical).Physical = EPhysical::Wood;
    TestFalse(TEXT("physical mismatch"), Base.ExactlyMatches(Physical));
    FRegistry Invalid = Base;
    FRegistryBindingTestAccess::Invalidate(Invalid);
    TestFalse(TEXT("invalid registry"), Base.ExactlyMatches(Invalid));
    FRegistry Negative = Base;
    FRegistryBindingTestAccess::Declaration(Negative).Profile.Density = -1;
    TestFalse(TEXT("invalid negative density self"), Negative.ExactlyMatches(Negative));
    FRegistry Zero = Base, SignedZero = Base;
    FRegistryBindingTestAccess::Declaration(Zero).Profile.Conductivity = 0.0;
    FRegistryBindingTestAccess::Declaration(SignedZero).Profile.Conductivity = -0.0;
    const bool bZeroValid = FRegistryBindingTestAccess::Declaration(Zero).Profile.Valid();
    TestEqual(TEXT("signed zero follows existing profile validity"), Zero.ExactlyMatches(SignedZero), bZeroValid);
    TestTrue(TEXT("rejects preserve prior registry"), Base.ExactlyMatches(Prior));
    return true;
}

namespace
{
void SparseDescription(FMeshDescription& D, TArray<FStaticMaterial>& Slots)
{
    FStaticMeshAttributes A(D); A.Register();
    const FVertexID Hole=D.CreateVertex();
    const FVertexID V0=D.CreateVertex(), V1=D.CreateVertex(), V2=D.CreateVertex();
    A.GetVertexPositions()[V0]=FVector3f(0,0,0);
    A.GetVertexPositions()[V1]=FVector3f(1,0,0);
    A.GetVertexPositions()[V2]=FVector3f(0,1,1);
    D.DeleteVertex(Hole);
    const FPolygonGroupID Empty=D.CreatePolygonGroup();
    const FPolygonGroupID Group=D.CreatePolygonGroup(); D.DeletePolygonGroup(Empty);
    A.GetPolygonGroupMaterialSlotNames()[Group]=FName(TEXT("OriginalSlot"));
    TArray<FVertexInstanceID> I{D.CreateVertexInstance(V0),D.CreateVertexInstance(V1),D.CreateVertexInstance(V2)};
    D.CreatePolygon(Group,I);
    Slots.Add(FStaticMaterial(nullptr,FName(TEXT("Other")),FName(TEXT("Other"))));
    Slots.Add(FStaticMaterial(nullptr,FName(TEXT("OriginalSlot")),FName(TEXT("OriginalSlot"))));
}
bool Finish(RuneRoomSourceAdapter::FResidentDescriptionCopier& Copier, int32 Limit, int32& Total, FString& Error)
{
    Total=0;
    for(int32 Pump=0; Pump<10000 && !Copier.Ready(); ++Pump)
    {
        int32 Used=0;
        if(!Copier.Pump(Limit,Used,Error) || Used<=0 || Used>Limit) return false;
        Total+=Used;
    }
    return Copier.Ready();
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneResidentDescriptionR1,"Game.Runes.Physics.FullRoom.ResidentDescriptionR1",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneResidentDescriptionR1::RunTest(const FString&)
{
    FMeshDescription D; TArray<FStaticMaterial> Slots; SparseDescription(D,Slots);
    RuneRoomSourceMaterial::FRegistry Registry; FString Error;
    TestTrue(TEXT("explicit registry"),Registry.Begin(TEXT("synthetic:R1"),EMaterialType::Stone,Error));
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>();
    RuneRoomSourceAdapter::FResidentDescriptionCopier One, Many;
    const FTransform3f T(FQuat4f::Identity,FVector3f(10,20,30),FVector3f(-2,3,4));
    TestTrue(TEXT("borrowed sparse source"),One.Begin(D,Slots,T,Budget,Registry,Error));
    TestTrue(TEXT("same source distinct pending reservation"),Many.Begin(D,Slots,T,Budget,Registry,Error));
    int32 Work1=0, Work2=0;
    TestTrue(TEXT("single-record completion"),Finish(One,1,Work1,Error));
    TestTrue(TEXT("aggregate completion"),Finish(Many,8192,Work2,Error));
    TestEqual(TEXT("pump determinism work"),Work1,Work2);
    TestEqual(TEXT("dense output vertices"),One.Input().Vertices.Num(),3);
    TestEqual(TEXT("original sparse group identity"),int32(One.Input().Triangles[0].Material),1);
    TestEqual(TEXT("original material slot"),int32(One.Input().OriginalMaterialSlot[1]),1);
    TestEqual(TEXT("explicit physical stone alias"),int32(One.Input().SectionPhysical[1]),3);
    TestTrue(TEXT("canonical transform preserved"),One.Input().LocalToWorld.Equals(T));
    TestEqual(TEXT("no source compact/mutation"),D.Vertices().GetArraySize(),4);
    Slots.Empty(); RuneRoomSourceAdapter::FResidentDescriptionCopier Missing;
    TestTrue(TEXT("missing slots input starts bounded traversal"),Missing.Begin(D,Slots,T,Budget,Registry,Error));
    int32 Work=0; TestFalse(TEXT("missing original slot rejected"),Finish(Missing,1,Work,Error));
    One.Cancel(); Many.Cancel();
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneResidentDescriptionGuardsR1,"Game.Runes.Physics.FullRoom.ResidentDescriptionGuardsR1",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneResidentDescriptionGuardsR1::RunTest(const FString&)
{
    FMeshDescription D; TArray<FStaticMaterial> Slots; SparseDescription(D,Slots);
    RuneRoomSourceMaterial::FRegistry Registry; FString Error; Registry.Begin(TEXT("synthetic:R1"),EMaterialType::Wood,Error);
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>(); RuneRoomSourceAdapter::FResidentDescriptionCopier Copier;
    TestFalse(TEXT("zero scale rejected before allocation"),Copier.Begin(D,Slots,FTransform3f(FQuat4f::Identity,FVector3f::ZeroVector,FVector3f(0,1,1)),Budget,Registry,Error));
    TestTrue(TEXT("valid begin"),Copier.Begin(D,Slots,FTransform3f::Identity,Budget,Registry,Error));
    int32 Used=0; TestFalse(TEXT("aggregate cap"),Copier.Pump(8193,Used,Error));
    TestEqual(TEXT("invalid cap no record consumed"),Used,0);
    TestTrue(TEXT("restart"),Copier.Begin(D,Slots,FTransform3f::Identity,Budget,Registry,Error));
    D.CreateVertex(); TestFalse(TEXT("borrowed mutation invalidates copy"),Copier.Pump(1,Used,Error));
    Copier.Cancel(); TestFalse(TEXT("cancel releases borrowed lifetime"),Copier.Pump(1,Used,Error));
    RuneRoomSourceAdapter::FCopier Null;
    TestFalse(TEXT("CPU+description missing explicit unreadable"),Null.Begin(nullptr,FTransform3f::Identity,Budget,Registry,Error));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomAcquisitionCancelR1,"Game.Runes.Physics.FullRoom.AcquisitionCancelR1",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomAcquisitionCancelR1::RunTest(const FString&)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    ARunePhysicsTestItem* Item=World->SpawnActor<ARunePhysicsTestItem>();
    Item->Material=EMaterialType::Stone;
    Item->VisualMesh=FSoftObjectPath(TEXT("/Game/DoesNotExist/R1.R1"));
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>(); FString Error;
    const bool Began=Item->BeginRoomSource(Budget,Error);
    if(Began)
    {
        TestFalse(TEXT("async acquisition not ready"),Item->IsRoomSourceReady());
        const uint64 Generation=Item->RoomSourceGeneration;
        Item->CancelRoomSource();
        TestTrue(TEXT("cancel generation"),Item->RoomSourceGeneration>Generation);
        TestFalse(TEXT("cancel clears pending"),Item->HasRoomSourcePending());
        TestFalse(TEXT("cancel cannot establish readiness"),Item->IsRoomSourceReady());
        TestFalse(TEXT("no callback owns item"),Item->RoomLoadHandle.IsValid());
        int32 Used=0; TestFalse(TEXT("stale completion cannot pump/commit"),Item->PumpRoomSource(1,Used,Error));
        TestEqual(TEXT("prior component count retained"),Item->MeshParts.Num(),0);
    }
    else TestFalse(TEXT("acquisition rejection not ready"),Item->IsRoomSourceReady());
    Item->CancelRoomSource();
    TestEqual(TEXT("cancel releases pending render budget"),Budget->Used(RuneRoomSparseVoxel::EPool::Render),uint64(0));
    auto Prior=RuneRoomSourcePreparation::FPreparedSource::UncertifiedSentinelForTest();
    Item->CertifiedSource=Prior;
    Item->bRoomVisualReady=true;
    const FVector PriorLocation=Item->GetActorLocation();
    Item->MeshParts.Add(nullptr); Item->MeshParts.Add(nullptr);
    TestFalse(TEXT("render prior count failure"),Item->BeginRoomSource(Budget,Error));
    TestTrue(TEXT("failure retains prior source output"),Item->CertifiedSource==Prior);
    TestTrue(TEXT("failure retains prior frame"),Item->GetActorLocation().Equals(PriorLocation));
    TestEqual(TEXT("failure retains prior visual array"),Item->MeshParts.Num(),2);
    Item->MeshParts.Reset();
    auto Tiny=MakeShared<RuneRoomSparseVoxel::FBudget>(uint64(1),uint64(1));
    TestFalse(TEXT("shared render cap fails before acquire"),Item->BeginRoomSource(Tiny,Error));
    TestTrue(TEXT("cap retains prior source"),Item->CertifiedSource==Prior);
    TestFalse(TEXT("cap no pending acquisition"),Item->HasRoomSourcePending());
    World->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneResidentIntegrityR2,"Game.Runes.Physics.FullRoom.ResidentIntegrityR2",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneResidentIntegrityR2::RunTest(const FString&)
{
    RuneRoomSourceMaterial::FRegistry Registry; FString Error;
    Registry.Begin(TEXT("synthetic:R2"),EMaterialType::Stone,Error);
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>();
    for(int32 Case=0; Case<4; ++Case)
    {
        FMeshDescription D; TArray<FStaticMaterial> Slots; SparseDescription(D,Slots);
        if(Case==0) Slots.Add(FStaticMaterial(nullptr,FName(TEXT("OriginalSlot")),FName(TEXT("OtherAlias"))));
        RuneRoomSourceAdapter::FResidentDescriptionCopier Copier;
        TestTrue(TEXT("integrity begin"),Copier.Begin(D,Slots,FTransform3f::Identity,Budget,Registry,Error));
        int32 Used=0, Work=0;
        if(Case!=0)
        {
            for(int32 N=0; N<100 && Copier.Input().Triangles.Num()==0; ++N)
                if(!Copier.Pump(1,Used,Error)) break;
            TestEqual(TEXT("captured triangle before same-count edit"),Copier.Input().Triangles.Num(),1);
            FStaticMeshAttributes A(D);
            if(Case==1) A.GetVertexPositions()[FVertexID(1)]=FVector3f(8,9,10);
            if(Case==2) A.GetPolygonGroupMaterialSlotNames()[FPolygonGroupID(1)]=FName(TEXT("Other"));
            if(Case==3)
            {
                // Same-count polygon/triangle group reassignment is topology,
                // not a revision inferred from counts (API remains T1-uncompiled).
                const FPolygonGroupID Other=D.CreatePolygonGroup();
                D.SetPolygonPolygonGroup(FPolygonID(0),Other);
                D.DeletePolygonGroup(FPolygonGroupID(1));
            }
        }
        TestFalse(TEXT("duplicate or same-count geometry edit fails closed"),Finish(Copier,1,Work,Error));
        TestFalse(TEXT("failed capture never ready"),Copier.Ready());
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomTransactionR2,"Game.Runes.Physics.FullRoom.TransactionR2",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomTransactionR2::RunTest(const FString&)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    ARunePhysicsTestItem* Item=World->SpawnActor<ARunePhysicsTestItem>();
    auto Budget=MakeShared<RuneRoomSparseVoxel::FBudget>(); FString Error; int32 Used=0;
    auto Prior=RuneRoomSourcePreparation::FPreparedSource::UncertifiedSentinelForTest();
    Item->CertifiedSource=Prior;
    UStaticMeshComponent* PriorVisual=NewObject<UStaticMeshComponent>(Item);
    Item->MeshParts.Add(PriorVisual); PriorVisual->SetVisibility(true);
    const FVector Frame=Item->GetActorLocation();
    Item->Material=EMaterialType::Water;
    const auto Stage=[&](uint8 Value)
    {
        Item->bRoomSourcePending=true; Item->RoomJobGeneration=++Item->RoomSourceGeneration;
        Item->SourcePreparation=MakeUnique<RuneRoomSourcePreparation::FPreparation>(Budget);
        Item->RoomPrepStage=Value;
    };
    Stage(0); const uint64 Old=Item->RoomJobGeneration; ++Item->RoomSourceGeneration;
    TestFalse(TEXT("old captured token rejected"),Item->IsRoomJobCurrent(Old));
    TestFalse(TEXT("stale token rejected before asset resolution"),Item->PumpRoomSource(1,Used,Error));
    TestEqual(TEXT("stale no work"),Used,0); TestEqual(TEXT("stale no native commit"),Item->NativeCommitCalls,0);
    Item->CancelRoomSource(); Stage(5);
    Item->PendingSourceMesh=NewObject<UStaticMesh>(Item);
    Item->RoomRegistrationGateForTest=[](){ return false; };
    TestFalse(TEXT("injected registration failure"),Item->PumpRoomSource(1,Used,Error));
    TestTrue(TEXT("source retained"),Item->CertifiedSource==Prior);
    TestTrue(TEXT("frame retained"),Item->GetActorLocation().Equals(Frame));
    TestTrue(TEXT("prior visual retained"),Item->MeshParts.Num()==1 && Item->MeshParts[0]==PriorVisual && PriorVisual->IsVisible());
    TestNull(TEXT("failed hidden visual destroyed"),Item->PendingVisual.Get());
    // Reentrant invalidation at the registration boundary must not publish either.
    Stage(5); Item->PendingSourceMesh=NewObject<UStaticMesh>(Item);
    Item->RoomRegistrationGateForTest=[Item](){ Item->CancelRoomSource(); return true; };
    TestFalse(TEXT("stale committing token rejected"),Item->PumpRoomSource(1,Used,Error));
    TestEqual(TEXT("stale registration not executed"),Item->NativeCommitCalls,0);
    TestTrue(TEXT("stale commit retains source/frame/visual"),Item->CertifiedSource==Prior && Item->GetActorLocation().Equals(Frame) && Item->MeshParts[0]==PriorVisual);
    Item->RoomRegistrationGateForTest=nullptr; Item->CancelRoomSource(); World->DestroyWorld(false);
    return true;
}
#endif
