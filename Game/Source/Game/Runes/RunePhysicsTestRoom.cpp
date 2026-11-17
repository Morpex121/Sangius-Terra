#include "RunePhysicsTestRoom.h"
#include "RunePhysicsSceneSubsystem.h"
#include "RunePhysicsRoomSourceBinding.h"
#include "RuneRoomGeneratedLifecycle.h"
#include "RuneRoomSparseFracture.h"
#include "RuneCasterComponent.h"
#include "RunePhysicsTestItem.h"
#include "RuneRoomSourcePreparation.h"
#include "RuneRoomOccupiedContact.h"
#include "RuneRoomContactStep.h"
#include "RuneTypes.h"
#include "RuneEffectSolver.h"
#include "Components/SceneComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/ActorComponent.h"
#include "Engine/Scene.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "HAL/UnrealMemory.h"
#include "InputCoreTypes.h"
#include "DrawDebugHelpers.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "TimerManager.h"
#include "UObject/GCObject.h"
#include "Templates/UnrealTemplate.h"
#include "Misc/ScopeExit.h"

static TAutoConsoleVariable<int32> CVarPhysicsRoomSourcePumpTrace(
	TEXT("r.PhysicsRoom.SourcePumpTrace"), 0,
	TEXT("Enable rate-limited source preparation pump tracing for PhysicsTestRoom."),
	ECVF_Cheat);
static TAutoConsoleVariable<int32> CVarPhysicsRoomRockProbe(
	TEXT("r.PhysicsRoom.RockProbe"), 0,
	TEXT("Use only Rock_01-Rock_05 stone bodies for a bounded source-preparation probe; default room population is unchanged."),
	ECVF_Cheat);

static TAutoConsoleVariable<int32> CVarPhysicsRoomContactTrace(
	TEXT("r.PhysicsRoom.ContactTrace"), 0,
	TEXT("Enable rate-limited certified-Rock contact gate diagnostics for PhysicsTestRoom."),
	ECVF_Cheat);

static bool ShouldLogPhysicsRoomContactTrace()
{
	if (CVarPhysicsRoomContactTrace.GetValueOnGameThread() == 0) { return false; }
	static double LastLogSeconds = -1.0;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastLogSeconds < 1.0) { return false; }
	LastLogSeconds = Now;
	return true;
}

static const TCHAR* PhysicsRoomOccupiedFailureName(RuneRoomOccupiedContact::EFailure Failure)
{
	switch (Failure)
	{
	case RuneRoomOccupiedContact::EFailure::None: return TEXT("None");
	case RuneRoomOccupiedContact::EFailure::InvalidInput: return TEXT("InvalidInput");
	case RuneRoomOccupiedContact::EFailure::SourceMismatch: return TEXT("SourceMismatch");
	case RuneRoomOccupiedContact::EFailure::NotReady: return TEXT("NotReady");
	case RuneRoomOccupiedContact::EFailure::Capacity: return TEXT("Capacity");
	case RuneRoomOccupiedContact::EFailure::WorkLimit: return TEXT("WorkLimit");
	case RuneRoomOccupiedContact::EFailure::UnsupportedOverlap: return TEXT("UnsupportedOverlap");
	case RuneRoomOccupiedContact::EFailure::AmbiguousFeature: return TEXT("AmbiguousFeature");
	case RuneRoomOccupiedContact::EFailure::NonFinite: return TEXT("NonFinite");
	case RuneRoomOccupiedContact::EFailure::Accuracy: return TEXT("Accuracy");
	case RuneRoomOccupiedContact::EFailure::Cancelled: return TEXT("Cancelled");
	default: return TEXT("Unknown");
	}
}

static const TCHAR* PhysicsRoomContactStepFailureName(RuneRoomContactStep::EFailure Failure)
{
	switch (Failure)
	{
	case RuneRoomContactStep::EFailure::None: return TEXT("None");
	case RuneRoomContactStep::EFailure::InvalidInput: return TEXT("InvalidInput");
	case RuneRoomContactStep::EFailure::WorkLimit: return TEXT("WorkLimit");
	case RuneRoomContactStep::EFailure::Geometry: return TEXT("Geometry");
	case RuneRoomContactStep::EFailure::ContactRequired: return TEXT("ContactRequired");
	case RuneRoomContactStep::EFailure::TemporalResolution: return TEXT("TemporalResolution");
	case RuneRoomContactStep::EFailure::UnsupportedMotion: return TEXT("UnsupportedMotion");
	case RuneRoomContactStep::EFailure::Conditioning: return TEXT("Conditioning");
	case RuneRoomContactStep::EFailure::Convergence: return TEXT("Convergence");
	case RuneRoomContactStep::EFailure::Conservation: return TEXT("Conservation");
	case RuneRoomContactStep::EFailure::PairNotImplemented: return TEXT("PairNotImplemented");
	case RuneRoomContactStep::EFailure::ImpactNotImplemented: return TEXT("ImpactNotImplemented");
	case RuneRoomContactStep::EFailure::SustainedNotImplemented: return TEXT("SustainedNotImplemented");
	case RuneRoomContactStep::EFailure::Accuracy: return TEXT("Accuracy");
	case RuneRoomContactStep::EFailure::Capacity: return TEXT("Capacity");
	default: return TEXT("Unknown");
	}
}

static const TCHAR* PhysicsRoomContactEventName(RuneRoomContactStep::EEventStatus Status)
{
	switch (Status)
	{
	case RuneRoomContactStep::EEventStatus::NoEventCertified: return TEXT("NoEventCertified");
	case RuneRoomContactStep::EEventStatus::InitiallyContacting: return TEXT("InitiallyContacting");
	case RuneRoomContactStep::EEventStatus::EventBracket: return TEXT("EventBracket");
	default: return TEXT("Unknown");
	}
}

// Sole Room-owned issuer. Output retention and capacity are acquired before any child exists.
// No gameplay publication, parent retirement or energy payment occurs in this phase.
struct FRuneRoomFractureTransfer
{
 ARunePhysicsTestItem* Parent=nullptr;
 const RuneRoomSparseFracture::FResult* Result=nullptr;
 ARunePhysicsTestItem* Children[128]={};
 FVector LocalCentersM[128]={};
 FVector PositionM[128]={},VelocityMs[128]={};
 RuneRoomRigidBody::FState States[128];
 RuneRoomRigidBody::FBody ParentBefore;
 FQuat Rotation=FQuat::Identity;
 double TemperatureK[128]={},ChargeGameplay[128]={};
 double LossJ=0, SourceDebitJ=0; uint64 FundingId=0, PhysicalTransactionId=0;
 int32 Count=0;
};

class FRuneRoomDescendantTransaction : public FGCObject
{
public:
 static TUniquePtr<FRuneRoomDescendantTransaction> Create(ARunePhysicsTestRoom& R)
 {
  RuneRoomSparseVoxel::FReservation Storage;
  if(!R.SourceBudget || R.SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,
      sizeof(FRuneRoomDescendantTransaction)+RuneRoomSparseVoxel::AllocationAllowance,Storage)!=RuneRoomSparseVoxel::EResult::Ok) return {};
  auto T=MakeUnique<FRuneRoomDescendantTransaction>(R); T->Charge=MoveTemp(Storage); return T;
 }
 explicit FRuneRoomDescendantTransaction(ARunePhysicsTestRoom& InRoom) : Room(&InRoom) {}
 ~FRuneRoomDescendantTransaction() { Rollback(); } // bank retains owner until paused release
 virtual void AddReferencedObjects(FReferenceCollector& Collector) override
 { for(auto& Child:Children) Collector.AddReferencedObject(Child); }
 virtual FString GetReferencerName() const override { return TEXT("RuneRoomDescendantTransaction"); }
 bool Begin(const RuneRoomSparseFracture::FOutput& In)
 {
  using namespace RuneRoomSparseVoxel;
  auto* R=Room.Get();
  if(Output || !R || !In || !In->ProductionTicket || !In->ProductionTicket->bConsumed || In->bDescendantClaimed) return false;
  const auto& T=*In->ProductionTicket;
  auto* P=T.Item.Get(); uint64 G=0;
  if(T.Room.Get()!=R || !P || !R->GetFracturableSourceGeneration(*P,G) || G!=T.Enrollment ||
     P->RoomSourceGeneration!=T.ItemGeneration || P->FractureDepth>=P->MaxFractureDepth ||
     In->Parent!=T.Bound.Snapshot || In->RootCertificate!=T.Bound.RootCertificate ||
     !In->RootCertificate || !In->RootCertificate->ValidateFracture(In->Parent,T.Bound.Materials,T.Bound.OriginM,T.Bound.CellSizeM) ||
     In->FragmentCount<2 || In->FragmentCount>RuneRoomSparseFracture::MaxFragments ||
     In->RemovedCount!=0 || !R->CanAllocate(In->FragmentCount) ||
     !FSnapshot::ValidateDimensions(In->Parent->Dimensions(),CellCount) || !R->SourceBudget) return false;
  double Credit=0;
  if(!T.FundingId || !R->Funding.Credit(T.FundingId,Credit) || Credit<In->FractureWorkJ || !Charge.GetBytes()) return false;
  int32 Free=0; for(int32 I=0;I<128;++I)
   if(!R->SourceOwners[I].IsValid() && !R->ReservedSourceOwners[I]) ++Free;
  if(Free<In->FragmentCount) return false;
  int32 Claim=0; for(int32 I=0;I<128 && Claim<In->FragmentCount;++I)
   if(!R->SourceOwners[I].IsValid() && !R->ReservedSourceOwners[I])
   { Slots[Claim++]=I; R->ReservedSourceOwners[I]=this; }
  In->bDescendantClaimed=true;
  R->ReservedDescendantSlots+=In->FragmentCount; Reserved=In->FragmentCount;
  Output=In; Parent=P; Enrollment=G;
  P->SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::FracturePrepared,
   ARunePhysicsTestItem::ESourceRunState::PASS,
   ARunePhysicsTestItem::ESourceReason::FracturePrepared,
   TEXT("validated fracture output admitted to retained transaction"));
  return true;
 }
 bool Pump(int32 Limit,int32& Used)
 { bool Native=true; return Pump(Limit,Used,Native); }
 bool Pump(int32 Limit,int32& Used,bool& NativeStage)
 {
  Used=0; Limit=FMath::Clamp(Limit,0,4096);
  auto* R=Room.Get(); auto* P=Parent.Get(); uint64 G=0;
  if(Failed) return false;
  if(!Output || !R || !P || !R->GetFracturableSourceGeneration(*P,G) || G!=Enrollment ||
     !Output->RootCertificate->ValidateFracture(Output->Parent,Output->ProductionTicket->Bound.Materials,
       Output->ProductionTicket->Bound.OriginM,Output->ProductionTicket->Bound.CellSizeM)) return Fail();
#if WITH_DEV_AUTOMATION_TESTS
  if(bFailAfterFirstChild && ChildCursor==1) return Fail();
#endif
  if(Ready) return true;
  const auto& T=*Output->ProductionTicket;
  // Sparse immutable occupancy traversal: descriptor/word cursors persist. No
  // dimension x component scan. Each occupied coordinate is audited once, and
  // a prepaid fixed bitmap proves global disjointness/removal exclusion.
  while(ComponentCursor<Output->FragmentCount && Limit-Used>=128)
  {
   const int32 F=ComponentCursor; const auto& Fragment=Output->Fragments[F]; const auto& S=Fragment.Snapshot;
   if(!S || !S->HasRoot(Output->RootCertificate->OriginalRoot) || S->Dimensions()!=Output->Parent->Dimensions() ||
      S->Dimensions()!=Output->RootCertificate->GetCanonicalLatticeSI().Dimensions() ||
      !S->UsesBudget(R->SourceBudget.ToSharedRef()) || Fragment.Id.Ordinal!=T.Bound.RequestOrdinal ||
      Fragment.Id.Seed!=T.Bound.Seed || Fragment.Id.Version!=RuneRoomSparseFracture::AlgorithmVersion ||
      Fragment.Id.RoomNamespace!=T.Namespace || Fragment.Id.Anchor<0 || Fragment.Id.Anchor>=CellCount) return Fail();
   if(ChunkCursor==RuneRoomSparseVoxel::MaxChunks)
   { ++ComponentCursor; ChunkCursor=WordCursor=0; continue; }
   const auto& Chunk=S->Chunks[ChunkCursor];
   if(!Chunk || WordCursor==RuneRoomSparseVoxel::CellsPerChunk/64)
   {
    if(ValidationWork+16>ValidationCeiling) return Fail(); ValidationWork+=16; Used+=16;
    ++ChunkCursor; WordCursor=0; continue;
   }
   if(!WordLoaded)
   {
    if(ValidationWork+16>ValidationCeiling) return Fail(); ValidationWork+=16; Used+=16;
    WordBits=Chunk->Occupancy[WordCursor]; WordLoaded=true; continue;
   }
   if(!WordBits) { ++WordCursor; WordLoaded=false; continue; }
   if(ValidationWork+128>ValidationCeiling) return Fail(); ValidationWork+=128; Used+=128;
   const int32 Bit=FMath::CountTrailingZeros64(WordBits); WordBits&=WordBits-1;
   const int32 Local=WordCursor*64+Bit; const auto Dimensions=S->Dimensions();
   const int32 CX=(Dimensions.X+15)/16,CY=(Dimensions.Y+15)/16;
   const FIntVector C((ChunkCursor%CX)*16+Local%16,
       ((ChunkCursor/CX)%CY)*16+(Local/16)%16,(ChunkCursor/(CX*CY))*16+Local/256);
   if(!S->Index(C,CellCursor)) return Fail();
   RuneRoomSparseVoxel::FCell Original,V; Output->Parent->Read(C,Original); S->Read(C,V);
   if(!V.bOccupied) return Fail();
    RuneRoomSparseVoxel::FCellId A,B; uint64 Root=0; uint8 Section=0;
    if(!Original.bOccupied || (Seen[CellCursor/64] & (1ull<<(CellCursor%64))) || V.Material!=Original.Material ||
       !S->Identity(C,A) || !Output->Parent->Identity(C,B) || A.Source!=B.Source || A.Index!=B.Index ||
       Fragment.Id.Root!=A.Source || !S->MaterialIdentity(C,Root,Section) || Root!=A.Source || Section!=V.Material ||
       (V.InteriorFaces & Original.InteriorFaces)!=Original.InteriorFaces || (V.InteriorFaces & 0xc0)) return Fail();
    if(CellCursor<Fragment.Id.Anchor) return Fail();
    if(CellCursor==Fragment.Id.Anchor)
     if(Fragment.LocalFrameOffsetM!=T.Bound.OriginM+FVector(C)*T.Bound.CellSizeM) return Fail();
    RuneRoomSourceMaterial::FDeclaration D;
    if(!T.Bound.Materials.Resolve(V.Material,D)) return Fail();
    for(int32 Face=0;Face<6;++Face)
    {
     FIntVector N; RuneRoomSparseVoxel::FCell O,W;
     if(Output->Parent->Neighbor(C,RuneRoomSparseVoxel::EFace(Face),N))
     {
      Output->Parent->Read(N,O); S->Read(N,W);
      if(O.bOccupied && !W.bOccupied && !(V.InteriorFaces & (1<<Face))) return Fail();
      if(!O.bOccupied && (V.InteriorFaces & (1<<Face)) && !(Original.InteriorFaces & (1<<Face))) return Fail();
     }
     else if((V.InteriorFaces & (1<<Face)) && !(Original.InteriorFaces & (1<<Face))) return Fail();
    }
    Seen[CellCursor/64]|=1ull<<(CellCursor%64); ++Surviving;
    auto& Sum=Supports[F]; const FVector Center=T.Bound.OriginM+(FVector(C)+FVector(.5))*T.Bound.CellSizeM;
    const FVector CellMin=T.Bound.OriginM+FVector(C)*T.Bound.CellSizeM;
    const FVector CellMax=T.Bound.OriginM+(FVector(C)+FVector(1))*T.Bound.CellSizeM;
    const double Volume=T.Bound.CellSizeM.X*T.Bound.CellSizeM.Y*T.Bound.CellSizeM.Z;
    if(!Sum.OccupiedCells) { Sum.BoundsMin=CellMin; Sum.BoundsMax=CellMax; }
    else { Sum.BoundsMin=Sum.BoundsMin.ComponentMin(CellMin); Sum.BoundsMax=Sum.BoundsMax.ComponentMax(CellMax); }
    ++Sum.OccupiedCells; Sum.Volume+=Volume; Sum.FirstMoment+=Center*Volume;
    RuneRoomRigidBody::EFailure MassFailure;
    if(!D.Profile.Valid() || !RuneRoomRigidBody::AccumulateCell(FVector3d(Center),FVector3d(T.Bound.CellSizeM),
        D.Profile.Density,ComponentMoments[F],MassFailure)) return Fail();
    Masses[F]+=Volume*D.Profile.Density;

  }
  while(ComponentCursor==Output->FragmentCount && RemovedCursor<Output->RemovedCount && Limit-Used>=128)
  {
   if(ValidationWork+128>ValidationCeiling) return Fail(); ValidationWork+=128; Used+=128;
   const auto& A=Output->Removed[RemovedCursor]; FIntVector C; RuneRoomSparseVoxel::FCell V; RuneRoomSparseVoxel::FCellId Id;
   if(!Output->Parent->Coordinates(A.Index,C) || !Output->Parent->Read(C,V) || !V.bOccupied ||
      !Output->Parent->Identity(C,Id) || A.Root!=Id.Source || A.Material!=V.Material ||
      !FMath::IsNearlyEqual(A.VolumeM3,T.Bound.CellSizeM.X*T.Bound.CellSizeM.Y*T.Bound.CellSizeM.Z,1.e-12) ||
      (RemovedCursor && A.Index<=Output->Removed[RemovedCursor-1].Index) ||
      (Seen[A.Index/64] & (1ull<<(A.Index%64)))) return Fail();
   ++RemovedCursor;
  }
  if(ComponentCursor!=Output->FragmentCount || RemovedCursor!=Output->RemovedCount) return false;
  if(Surviving!=Output->SurvivingCount ||
     int64(Surviving)+Output->RemovedCount!=Output->RootCertificate->Support.OccupiedCells) return Fail();
  while(MassCursor<Output->FragmentCount && Limit-Used>=128)
  {
   if(ValidationWork+128>ValidationCeiling) return Fail(); ValidationWork+=128; Used+=128;
   RuneRoomRigidBody::EFailure MassFailure;
   if(!RuneRoomRigidBody::FinalizeMass(ComponentMoments[MassCursor],ComponentMass[MassCursor],MassFailure)) return Fail();
   ++MassCursor;
  }
  if(MassCursor!=Output->FragmentCount) return false;
  // Actor spawning / UObject allocation is an explicit one-per-turn native stage,
  // NOT reported as 256 elementary units or a bounded allocator-time claim.
  if(ChildCursor<Output->FragmentCount && Used==0 && NativeStage)
  {
   NativeStage=false; const int32 F=ChildCursor; const auto& Fragment=Output->Fragments[F]; const auto& Sum=Supports[F];
   if(Sum.OccupiedCells!=Fragment.Cells || Sum.OccupiedCells<=0 ||
      !FMath::IsNearlyEqual(Sum.Volume,Fragment.VolumeM3,1.e-9) || !FMath::IsNearlyEqual(Masses[F],Fragment.MassKg,1.e-7) ||
      !SpawnChild(F)) return Fail();
  }
  Ready=ChildCursor==Output->FragmentCount; return Ready;
 }
 // Called at the room-wide renderer frame boundary, after kernel/certificate readiness.
 void PumpRender(int32& Mesh,int32& Completion,int32& Cpu,uint32& Upload,bool& Async,bool& Admission)
 {
  if(!Ready || Failed || Committed) return;
  auto* R=Room.Get(); auto* P=Parent.Get(); uint64 G=0;
  if(!R || !P || !P->bActive || !R->GetFracturableSourceGeneration(*P,G) || G!=Enrollment ||
     !Output->RootCertificate->ValidateFracture(Output->Parent,Output->ProductionTicket->Bound.Materials,
      Output->ProductionTicket->Bound.OriginM,Output->ProductionTicket->Bound.CellSizeM)) { Fail(); return; }
  if(RenderCursor<ChildCursor && Admission)
  {
   Admission=false; FString Error; auto* C=Children[RenderCursor].Get();
   if(!Output->ProductionTicket || !Output->ProductionTicket->PhysicalTransactionId || !C || !C->BeginDescendantRender(Output->ProductionTicket->PhysicalTransactionId,Error)) { Fail(); return; }
   ++RenderCursor; // one explicit native admission/registration stage per room frame
  }
  for(int32 I=0;I<RenderCursor;++I)
  {
   auto* C=Children[I].Get(); if(!C) { Fail(); return; }
   C->PumpGeneratedVisual(Mesh,Completion,Cpu,Upload,Async);
   if(C->DescendantRenderFailed()) { Fail(); return; }
  }
 }
 bool CommitIfWholeSetReady()
 {
  if(Committed) return true;
  if(CommitInProgress) return false;
  TGuardValue<bool> CommitGuard(CommitInProgress,true);
  auto* R=Room.Get(); auto* P=Parent.Get(); uint64 G=0;
  if(!R || R->bPublicationExcluded || R->bStepInProgress || !Output->ProductionTicket->PhysicalTransactionId) return false;
  TGuardValue<bool> PublicationGuard(R->bPublicationExcluded,true);
  if(Failed || !Ready || RenderCursor!=ChildCursor || !R || !P || !P->bActive ||
     !R->GetFracturableSourceGeneration(*P,G) || G!=Enrollment ||
     !Output->RootCertificate->ValidateFracture(Output->Parent,Output->ProductionTicket->Bound.Materials,
       Output->ProductionTicket->Bound.OriginM,Output->ProductionTicket->Bound.CellSizeM)) return false;
  FRuneRoomFractureTransfer Transfer; Transfer.Parent=P; Transfer.Result=Output.Get(); Transfer.Count=ChildCursor; Transfer.FundingId=Output->ProductionTicket->FundingId; Transfer.PhysicalTransactionId=Output->ProductionTicket->PhysicalTransactionId;
  if(Transfer.PhysicalTransactionId!=Output->ProductionTicket->Bound.PhysicalTransactionId) return false;
  for(int32 I=0;I<ChildCursor;++I)
  {
   auto* C=Children[I].Get(); if(!C || !C->DescendantRenderReady()) return false;
   Transfer.Children[I]=C; Transfer.LocalCentersM[I]=C->SourceCenterLocalM-P->SourceCenterLocalM;
  }
  // F3 computes all proposed states from LATEST rigid state, validates mass/energy/
  // momentum and removed residuals. False leaves both parent and hidden set untouched.
  R->Items.Reserve(R->Items.Num()+ChildCursor); // explicit native allocation stage, before barrier
  if(!R->RebaseFractureTransfer(Transfer)) return Fail();
  RuneRoomRigidBody::FBody CurrentBody;
  if(Failed || !R || !P || !P->bActive || !R->GetFracturableSourceGeneration(*P,G) || G!=Enrollment ||
     !P->ReadRigidBody(CurrentBody) || CurrentBody.State.COMWorldM!=Transfer.ParentBefore.State.COMWorldM ||
     CurrentBody.State.VelocityMs!=Transfer.ParentBefore.State.VelocityMs ||
     CurrentBody.State.AngularMomentumWorld!=Transfer.ParentBefore.State.AngularMomentumWorld ||
     CurrentBody.State.QBodyToWorld!=Transfer.ParentBefore.State.QBodyToWorld ||
     !Output->RootCertificate->ValidateFracture(Output->Parent,Output->ProductionTicket->Bound.Materials,
       Output->ProductionTicket->Bound.OriginM,Output->ProductionTicket->Bound.CellSizeM)) return Fail();
  for(int32 I=0;I<ChildCursor;++I)
   if(!Children[I].IsValid() || !Children[I]->DescendantRenderReady()) return Fail();
  const double Cost=Output->FractureWorkJ;
  if(!FMath::IsFinite(Cost) || Cost<0 || Cost>Output->RequestedEnergyJ ||
     !FMath::IsFinite(Transfer.LossJ) || Transfer.LossJ<0) { Fail(); return false; }
  for(int32 I=0;I<ChildCursor;++I)
   if(!RuneRoomSI::VectorFinite(Transfer.PositionM[I]) || !RuneRoomSI::VectorFinite(Transfer.VelocityMs[I]) ||
      !FMath::IsFinite(Transfer.TemperatureK[I]) || Transfer.TemperatureK[I]<0 || !FMath::IsFinite(Transfer.ChargeGameplay[I]))
    { Fail(); return false; }
  if(Transfer.Rotation.ContainsNaN() || FMath::Abs(Transfer.Rotation.SizeSquared()-1)>RuneRoomRigidBody::QuaternionTolerance) { Fail(); return false; }
  // No fallible operation after this barrier. Same GT boundary publishes the complete
  // source/visual/query set and attributes creation work exactly once.
  ++R->NativePublicationAttempts;
  if(!NativePublicationVerified())
  {
   ++R->NativePublicationDenied;
   R->NativeLastGateReason=TEXT("publication-measurement-missing");
   UE_LOG(LogTemp,Warning,TEXT("PHYSROOM native-publication denied attempt=%llu reason=%s"),R->NativePublicationAttempts,*R->NativeLastGateReason);
   return Fail();
  }
  // No callbacks/input/query admission after final proposal validation. Owner is
  // retained by the lifecycle bank through retirement; credit is consumed once.
  if(!R->Funding.Commit(Output->ProductionTicket->FundingId,Transfer.SourceDebitJ)) return Fail();
  // Publication receipt counts committed publication events, not allocator bytes.
  // Emit only after funding commit, bound to the current lifecycle authority epoch.
  R->NativePublicationReceipts+=PublicationReceiptCount;
  ++R->NativePublicationTransactions;
  R->NativePublicationEpoch=R->LifecycleEpoch;
  for(int32 I=0;I<ChildCursor;++I)
  {
   auto* C=Children[I].Get(); C->CommitRigidState(Transfer.States[I]);
   R->NativePublicationSourceRevision=C->CertifiedSource->Snapshot->Revision();
   R->NativePublicationOwnership=C->CertifiedSource->OwnerGeneration;
   UE_LOG(LogTemp,Log,TEXT("PHYSROOM publication-receipt physical_tx=%llu funding_id=%llu source_revision=%llu epoch=%llu ownership=%llu allocation_events=%llu publication_events=%llu coverage=commit-event-only"),
       Output->ProductionTicket->PhysicalTransactionId,Output->ProductionTicket->FundingId,R->NativePublicationSourceRevision,R->NativePublicationEpoch,
       R->NativePublicationOwnership,AllocationReceiptCount,PublicationReceiptCount);
   C->TemperatureK=Transfer.TemperatureK[I]; C->ChargeGameplay=Transfer.ChargeGameplay[I];
   C->SetActorLocationAndRotation(C->PositionM*100,Transfer.Rotation,false);
   R->Items.Add(C); for(int32 S=0;S<128;++S) if(R->SourceOwners[S].Get()==C) R->HiddenSourceOwners[S]=false;
   C->PublishDescendantRender();
  }
  for(int32 I=0;I<Reserved;++I) if(R->ReservedSourceOwners[Slots[I]]==this) R->ReservedSourceOwners[Slots[I]]=nullptr;
  R->ReservedDescendantSlots-=Reserved; Reserved=0;
  P->bActive=false; P->SetActorHiddenInGame(true); P->SetActorEnableCollision(false);
  P->CancelRoomSource(); R->Items.Remove(P);
  for(int32 S=0;S<128;++S) if(R->SourceOwners[S].Get()==P)
  { R->SourceOwners[S].Reset(); R->SourceOwnerGenerations[S]=0; R->HiddenSourceOwners[S]=false; }
  R->Ledger.FractureJ+=Cost; R->Ledger.MagicJ+=Transfer.SourceDebitJ; R->Ledger.LossJ+=Transfer.LossJ;
  Committed=true;
  P->SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::FractureCommitted,
   ARunePhysicsTestItem::ESourceRunState::PASS,
   ARunePhysicsTestItem::ESourceReason::FractureCommitted,
   TEXT("fracture transfer and payer settlement committed atomically"));
  for(int32 I=0;I<ChildCursor;++I) if(auto* C=Children[I].Get())
   C->SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::ChildrenActive,
    ARunePhysicsTestItem::ESourceRunState::PASS,
    ARunePhysicsTestItem::ESourceReason::ChildrenActive,
    TEXT("descendant source and render publication became active"));
  // Pending completion is drained only by the outer room tick after PumpGeneratedVisuals returns.
  return true;
 }
 bool IsCommitted() const { return Committed; }

 bool IsReady() const { return Ready; }
 bool HasFailed() const { return Failed; }
#if WITH_DEV_AUTOMATION_TESTS
 void AllowUnmeasuredNativeFixture() { bUnmeasuredNativeFixture=true; }
 void FailAfterFirstChildForTest() { bFailAfterFirstChild=true; }
 int32 SpawnedForTest() const { return ChildCursor; }
 uint64 WorkForTest() const { return ValidationWork; }
 ARunePhysicsTestItem* ChildForTest(int32 I) const { return Ready && I>=0 && I<ChildCursor ? Children[I].Get() : nullptr; }
#endif
 void Rollback()
 {
  if(Committed) return;
  if(CommitInProgress || RuneRoomGeneratedLifecycle::Bank().State()!=RuneRoomGeneratedLifecycle::EPhase::PausedMaintenance)
  { Failed=true; RuneRoomGeneratedLifecycle::RequestMaintenance(); return; }
  auto* R=Room.Get();
  if(R && Output && Output->ProductionTicket) R->Funding.Cancel(Output->ProductionTicket->FundingId);
  for(int32 F=0;F<ChildCursor;++F) if(auto* C=Children[F].Get())
  {
   if(R) for(int32 I=0;I<128;++I) if(R->SourceOwners[I].Get()==C)
   { R->SourceOwners[I].Reset(); R->HiddenSourceOwners[I]=false; R->SourceOwnerGenerations[I]=0; }
   C->Destroy(); Children[F].Reset();
  }
  if(R) { for(int32 I=0;I<Reserved;++I) if(R->ReservedSourceOwners[Slots[I]]==this) R->ReservedSourceOwners[Slots[I]]=nullptr;
   R->ReservedDescendantSlots-=Reserved; }
  Reserved=0; ChildCursor=0; Output.Reset(); Charge.Reset();
 }
private:
 bool NativePublicationVerified() const
 {
  auto* R=Room.Get();
  if(!R || !NativeAllocationVerified() || AllocationReceiptCount!=uint64(ChildCursor) || AllocationBytes==0 ||
   PublicationReceiptCount!=uint64(ChildCursor) || Enrollment==0 || R->LifecycleEpoch<Enrollment) return false;
  for(int32 I=0;I<ChildCursor;++I)
  {
   auto* C=Children[I].Get();
   if(!C || !C->CertifiedSource.IsValid() || C->CertifiedSource->IssuingRoom.Get()!=R ||
    C->CertifiedSource->IssuingItem.Get()!=C || C->CertifiedSource->OwnerGeneration==0 ||
    C->CertifiedSource->ItemGeneration!=C->RoomSourceGeneration || !C->DescendantRenderReady()) return false;
  }
  return true;
 }
 bool NativeAllocationVerified() const
 {
#if WITH_DEV_AUTOMATION_TESTS
  return bUnmeasuredNativeFixture;
#else
  return false; // UObject ledger is diagnostic only; sparse-source/native/render ownership is not fully covered.
#endif
 }
 bool MeasureChildUObjects(ARunePhysicsTestItem& Child,uint64& OutBytes,uint32& OutObjects) const
 {
  OutBytes=0; OutObjects=0;
  auto AddObject=[&](UObject* Object)->bool
  {
   if(!Object) return true;
   SIZE_T Bytes=0;
   if(!GMalloc || !GMalloc->GetAllocationSize(Object,Bytes) || Bytes==0 || OutBytes>MAX_uint64-uint64(Bytes)) return false;
   OutBytes+=uint64(Bytes); ++OutObjects; return true;
  };
  if(!AddObject(&Child)) return false;
  TInlineComponentArray<UActorComponent*> Components;
  Child.GetComponents(Components);
  for(UActorComponent* Component:Components) if(!AddObject(Component)) return false;
  return OutObjects>1;
 }
 bool Fail() { Failed=true; return false; } // teardown only at paused lifecycle boundary
 bool SpawnChild(int32 F)
 {
  auto* R=Room.Get(); auto* P=Parent.Get(); if(!R || !P || R->bSourceOwnersRevoked || R->NextSourceOwnerGeneration==MAX_uint64) return false;
  const int32 Slot=Slots[F];
  if(Slot<0 || Slot>=128 || R->ReservedSourceOwners[Slot]!=this || R->SourceOwners[Slot].IsValid()) return false;
  ++R->NativeAllocationAttempts;
  RuneRoomSparseVoxel::FReservation CertificateCharge;
  const uint64 CertificateReservationBytes=sizeof(RuneRoomSourcePreparation::FPreparedSource)+256*sizeof(UMaterialInterface*)+
      uint64(Output->RootCertificate->Materials.SourceAsset().Len()+1)*sizeof(TCHAR)+
      2*RuneRoomSparseVoxel::AllocationAllowance;
  if(R->SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,sizeof(RuneRoomSourcePreparation::FPreparedSource)+256*sizeof(UMaterialInterface*)+
      uint64(Output->RootCertificate->Materials.SourceAsset().Len()+1)*sizeof(TCHAR)+
      2*RuneRoomSparseVoxel::AllocationAllowance,CertificateCharge)!=RuneRoomSparseVoxel::EResult::Ok) return false;
  R->NativeReservationBytes+=CertificateReservationBytes;
  UE_LOG(LogTemp,Log,TEXT("PHYSROOM allocation-ledger tx=%llu category=CertificateReservation reserved_bytes=%llu coverage=budget-reservation-not-allocator-measurement"),
      Output->ProductionTicket->FundingId,CertificateReservationBytes);
  FActorSpawnParameters Params; Params.Owner=R; Params.ObjectFlags|=RF_Transient;
  auto* C=R->GetWorld()->SpawnActor<ARunePhysicsTestItem>(ARunePhysicsTestItem::StaticClass(),P->GetActorTransform(),Params); if(!C) return false;
  uint64 UObjectBytes=0; uint32 UObjectCount=0;
  if(!MeasureChildUObjects(*C,UObjectBytes,UObjectCount))
  { ++R->NativeAllocationDenied; R->NativeLastGateReason=TEXT("uobject-component-allocation-measurement-missing"); C->Destroy(); return false; }
  AllocationBytes+=UObjectBytes; ++AllocationReceiptCount; R->NativeAllocationBytes+=UObjectBytes;
  UE_LOG(LogTemp,Log,TEXT("PHYSROOM allocation-ledger tx=%llu child=%s category=UObject+ActorComponent objects=%u bytes=%llu coverage=partial uncovered=sparse-native-render"),
      Output->ProductionTicket->FundingId,*C->GetPathName(),UObjectCount,UObjectBytes);
  Children[F]=C; ++ChildCursor; // transaction retains partial child on ALL later failures
  C->SetActorHiddenInGame(true); C->SetActorEnableCollision(false); C->bActive=false;
  C->Configure(FString::Printf(TEXT("%s.%llu.%d"),*P->StableId,Output->ProductionTicket->Bound.RequestOrdinal,F),
      P->Material,Supports[F].Volume,(Supports[F].BoundsMax-Supports[F].BoundsMin).Size()*.5,R);
  C->bActive=false; C->bFragment=true; C->FractureDepth=P->FractureDepth+1;
  C->RoomSourceGeneration=1; C->RoomCells=Output->Fragments[F].Snapshot;
  C->bRoomSourcePending=false; C->bRoomSourceInvalidated=false; C->bRoomVisualReady=false;
  C->bGeneratedTransactionHidden=true;
  if(!P->CopyDescendantBindings(*C)) return false;
  C->bDescendantSource=true; C->DescendantSourceState=Output->RootCertificate->IssuedState;
  C->CommittedSourceTransform=FTransform(Output->RootCertificate->MeshToRigidCm);
  C->SourceCenterLocalM=FVector(ComponentMass[F].COMLocalM); C->CommittedSourceCenterLocalM=C->SourceCenterLocalM;
  C->DescendantSourceState.BodyPositionM=C->PositionM; C->DescendantSourceState.BodyRotation=C->GetActorQuat();
  TSharedPtr<RuneRoomSourcePreparation::FPreparedSource> Cert=MakeShareable(new RuneRoomSourcePreparation::FPreparedSource()); const auto& Root=*Output->RootCertificate;
  Cert->OriginalRoot=Root.OriginalRoot; Cert->Snapshot=C->RoomCells; Cert->OriginalGeometry=Root.OriginalGeometry;
  Cert->Identity=Root.Identity; Cert->Accuracy=Root.Accuracy; Cert->LatticeCm=Root.LatticeCm; Cert->Materials=Root.Materials;
  Cert->MeshToRigidCm=Root.MeshToRigidCm; Cert->CacheKey=Root.CacheKey; Cert->Support=Supports[F];
  Cert->MassProperties=ComponentMass[F]; Cert->MassSnapshotRevision=Cert->Snapshot->Revision();
  Cert->MassMappingHash=Cert->Materials.MappingHash(); Cert->MassAlgorithmVersion=RuneRoomSourceMoments::Version;
  Cert->CanonicalLatticeSI=Root.GetCanonicalLatticeSI();
  Cert->MassCanonicalLatticeSI=Cert->CanonicalLatticeSI;
  Cert->MassCanonicalVersion=Cert->CanonicalLatticeSI.Version();
  if(!Cert->HasCurrentMassProperties()) return false;
  Cert->IssuedState=C->DescendantSourceState; Cert->IssuingRoom=R; Cert->IssuingItem=C;
  Cert->OwnerGeneration=++R->NextSourceOwnerGeneration; Cert->ItemGeneration=C->RoomSourceGeneration; Cert->bRoomIssued=true;
  Cert->PublicationCharge=MoveTemp(CertificateCharge);
  R->SourceOwners[Slot]=C; R->SourceOwnerMaterials[Slot]=C->Material;
  R->SourceOwnerGenerations[Slot]=Cert->OwnerGeneration; R->HiddenSourceOwners[Slot]=true;
  C->CertifiedSource=Cert; if(!C->AdoptCertifiedRigidMass()) return false;
  if(!C->CertifiedSource.IsValid() || !C->CertifiedSource->IsIssuedFor(*R,*C) || !C->DescendantRenderReady()) return false;
  ++PublicationReceiptCount;
  Children[F]=C; return true;
 }
 TWeakObjectPtr<ARunePhysicsTestRoom> Room;
 TWeakObjectPtr<ARunePhysicsTestItem> Parent,Children[128];
 RuneRoomSparseFracture::FOutput Output;
 RuneRoomSparseVoxel::FReservation Charge;
 RuneRoomVoxelSource::FSupportSums Supports[128]; double Masses[128]={};
 RuneRoomRigidBody::FMoments ComponentMoments[128];
 RuneRoomRigidBody::FMassProperties ComponentMass[128];
 int32 MassCursor=0;
 uint64 Enrollment=0;
 int32 Reserved=0,CellCount=0,CellCursor=0,ComponentCursor=0,RemovedCursor=0,ChildCursor=0;
 int32 ChunkCursor=0,WordCursor=0,Surviving=0,Slots[128]={};
 uint64 Seen[RuneRoomSparseVoxel::MaxCells/64]={},WordBits=0;
 bool WordLoaded=false;
#if WITH_DEV_AUTOMATION_TESTS
 bool bUnmeasuredNativeFixture=false,bFailAfterFirstChild=false;
#endif
 bool Ready=false,Failed=false,Committed=false,CommitInProgress=false;
 uint64 ValidationWork=0;
 uint64 AllocationBytes=0,PublicationBytes=0,AllocationReceiptCount=0,PublicationReceiptCount=0;
 static constexpr uint64 ValidationCeiling=RuneRoomSparseFracture::JobWork;
 int32 RenderCursor=0;
};

// Production transactions are bank-owned BEFORE any child/reference is created.
// Dispatch/Room teardown never destroys the FGCObject outside paused maintenance.
class FRuneRetainedTransaction final : public RuneRoomGeneratedLifecycle::IOwner
{
public:
 RuneRoomSparseVoxel::FReservation Charge;
 TUniquePtr<FRuneRoomDescendantTransaction> Transaction;
 bool Cancelled=false, Released=false;
 virtual void Cancel() override { Cancelled=true; RuneRoomGeneratedLifecycle::RequestMaintenance(); }
 virtual bool NeedsService() const override { return Cancelled && !Released; }
 virtual void PumpBounded() override {}
 virtual bool NeedsRelease() const override { return Cancelled && !Released; }
 virtual void ReleaseGraphs() override
 {
  if(RuneRoomGeneratedLifecycle::Bank().State()!=RuneRoomGeneratedLifecycle::EPhase::PausedMaintenance) { Cancel(); return; }
  Transaction.Reset(); Released=true;
 }
 virtual bool Finished() const override { return Released; }
};

class FRuneRoomFractureDispatch final : public RuneRoomGeneratedLifecycle::IOwner
{
public:
 explicit FRuneRoomFractureDispatch(ARunePhysicsTestRoom& InRoom,const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget)
  : Room(&InRoom), Queue(MakeShared<RuneRoomSparseFracture::FQueue>(Budget))
 { for(int32 I=0;I<2;++I) Jobs[I]=MakeUnique<RuneRoomSparseFracture::FJob>(Queue.ToSharedRef()); }
 RuneRoomSparseVoxel::FReservation Charge;
 TUniquePtr<RuneRoomGeneratedLifecycle::IOwner> PendingTransactionOwner;
 TWeakObjectPtr<ARunePhysicsTestRoom> Room;
 FRuneRoomDescendantTransaction* Transactions[2]={};
 int32 TransactionSlots[2]={INDEX_NONE,INDEX_NONE};
 uint64 FundingIds[2]={};
 uint64 PhysicalTransactionIds[2]={};
 bool TransactionStarted[2]={};
 TSharedPtr<RuneRoomSparseFracture::FQueue> Queue;
 TUniquePtr<RuneRoomSparseFracture::FJob> Jobs[2];
 TWeakObjectPtr<ARunePhysicsTestItem> Parents[2];
 RuneRoomSourcePreparation::FCurrentState Frames[2];
 int32 Cursor=0;
 bool bShutdown=false,bReleased=false;
 bool Admit(ARunePhysicsTestItem& Item,const RuneRoomSparseFracture::FInput& Input)
 {
  for(int32 I=0;I<2;++I) if(Parents[I].Get()==&Item) return false;
  for(int32 I=0;I<2;++I) if(Jobs[I]->Status()==RuneRoomSparseFracture::EStatus::Empty)
  {
   if(!Item.ReadCurrentRoomSourceState(Frames[I]) || !Jobs[I]->Begin(Input)) return false;
   Parents[I]=&Item; FundingIds[I]=Input.Ticket->FundingId; PhysicalTransactionIds[I]=Input.PhysicalTransactionId; return true;
  }
  return false;
 }
 void PumpFixed()
 {
  using namespace RuneRoomSparseFracture;
  for(int32 I=0;I<2;++I) FCurrentGuard(I,Parents[I].Get());
  bool KernelWork=false;
  for(const auto& Job:Jobs) KernelWork |= Job->Status()==EStatus::Running || Job->Status()==EStatus::Cleaning;
  if(KernelWork) PumpShared(*Jobs[0],*Jobs[1],Cursor);
  else
  {
   int32 Remaining=4096; bool NativeStage=true;
   for(int32 N=0;N<2;++N)
   {
    const int32 I=(Cursor+N)%2;
    if(Jobs[I]->Status()!=EStatus::Ready) continue;
    if(!TransactionStarted[I])
    {
     TransactionStarted[I]=true;
     if(!Room.IsValid()) { Cancel(); break; }
     RuneRoomSparseVoxel::FReservation RetentionCharge;
     if(!Room->SourceBudget || Room->SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,
         sizeof(FRuneRetainedTransaction)+RuneRoomSparseVoxel::AllocationAllowance,RetentionCharge)!=RuneRoomSparseVoxel::EResult::Ok)
     { Cancel(); break; }
     auto Owner=MakeUnique<FRuneRetainedTransaction>(); Owner->Charge=MoveTemp(RetentionCharge);
     Owner->Transaction=FRuneRoomDescendantTransaction::Create(*Room);
     if(!Owner->Transaction) { Cancel(); break; }
     auto* Tx=Owner->Transaction.Get(); TUniquePtr<RuneRoomGeneratedLifecycle::IOwner> Base=MoveTemp(Owner);
     TransactionSlots[I]=RuneRoomGeneratedLifecycle::Bank().Admit(Base);
     if(TransactionSlots[I]==INDEX_NONE)
     {
      if(Base) { Base->Cancel(); PendingTransactionOwner=MoveTemp(Base); }
      Cancel(); break;
     }
     Transactions[I]=Tx;
     if(!Tx->Begin(Jobs[I]->Output())) { Cancel(); break; }
    }
    int32 Used=0; Transactions[I]->Pump(Remaining,Used,NativeStage); Remaining-=Used;
    if(Transactions[I]->HasFailed()) { Cancel(); RuneRoomGeneratedLifecycle::RequestMaintenance(); break; }
   }
   Cursor=(Cursor+1)%2;
  }
  for(int32 I=0;I<2;++I)
   if(Jobs[I]->Status()==EStatus::Failed || Jobs[I]->Status()==EStatus::Cancelled)
   { Cancel(); RuneRoomGeneratedLifecycle::RequestMaintenance(); }
 }
 void FCurrentGuard(int32 I,ARunePhysicsTestItem* Parent)
 {
  if(Transactions[I] && Transactions[I]->IsCommitted()) return;
  if(!Parents[I].IsValid()) { if(Jobs[I]->Status()!=RuneRoomSparseFracture::EStatus::Empty) Jobs[I]->Cancel(); return; }
  RuneRoomSourcePreparation::FCurrentState Current;
  if(!Parent->ReadCurrentRoomSourceState(Current) || !Current.MatchesSource(Frames[I]) ||
     !Parent->CertifiedSource || !Parent->CertifiedSource->ValidateFracture(Parent->RoomCells,
       Parent->CertifiedSource->GetMaterials(),FVector(Parent->CertifiedSource->GetCanonicalLatticeSI().OriginMeters()),
       FVector(Parent->CertifiedSource->GetCanonicalLatticeSI().CellSizeMeters()))) Jobs[I]->Cancel();
 }
 void PumpRender(int32& Mesh,int32& Completion,int32& Cpu,uint32& Upload,bool& Async)
 {
  bool Admission=true;
  for(int32 N=0;N<2;++N)
  {
   const int32 I=(Cursor+N)%2; if(!Transactions[I]) continue;
   Transactions[I]->PumpRender(Mesh,Completion,Cpu,Upload,Async,Admission);
   if(Transactions[I]->HasFailed()) { Cancel(); RuneRoomGeneratedLifecycle::RequestMaintenance(); return; }
   Transactions[I]->CommitIfWholeSetReady();
   if(Transactions[I]->HasFailed()) { Cancel(); RuneRoomGeneratedLifecycle::RequestMaintenance(); return; }
  }
  bool Finished=true;
  for(int32 I=0;I<2;++I) if(Parents[I].IsValid() && (!Transactions[I] || !Transactions[I]->IsCommitted())) Finished=false;
  if(Finished) { Cancel(); RuneRoomGeneratedLifecycle::RequestMaintenance(); }
 }
 virtual void Cancel() override
 {
  bShutdown=true; for(auto& Job:Jobs) if(Job) Job->Cancel();
  if(auto* R=Room.Get()) for(uint64 Id:FundingIds) R->Funding.Cancel(Id);
  for(int32 I=0;I<2;++I) if(auto* Owner=RuneRoomGeneratedLifecycle::Bank().Get(TransactionSlots[I])) Owner->Cancel();
  if(PendingTransactionOwner) PendingTransactionOwner->Cancel();
  Transactions[0]=Transactions[1]=nullptr;
 }
 virtual void PumpBounded() override
 { if(!bReleased) RuneRoomSparseFracture::PumpShared(*Jobs[0],*Jobs[1],Cursor); }
 virtual bool NeedsService() const override { return bShutdown && !bReleased; }
 virtual bool NeedsRelease() const override
 {
  if(!bShutdown || bReleased) return false;
  for(const auto& Job:Jobs) if(Job && (Job->Status()==RuneRoomSparseFracture::EStatus::Running ||
      Job->Status()==RuneRoomSparseFracture::EStatus::Cleaning)) return false;
  return true;
 }
 virtual void ReleaseGraphs() override
 {
  if(RuneRoomGeneratedLifecycle::Bank().State()!=RuneRoomGeneratedLifecycle::EPhase::PausedMaintenance)
  { Cancel(); RuneRoomGeneratedLifecycle::RequestMaintenance(); return; }
  for(int32 I=0;I<2;++I) if(auto* Owner=RuneRoomGeneratedLifecycle::Bank().Get(TransactionSlots[I])) Owner->Cancel();
  PendingTransactionOwner.Reset();
  for(auto& Job:Jobs) Job.Reset(); Queue->ReleaseRetiredSources(); Queue.Reset(); bReleased=true;
 }
 virtual bool Finished() const override { return bShutdown && bReleased; }
};

namespace
{
class FRuneRoomBoundaryOwner final : public RuneRoomGeneratedLifecycle::IOwner
{
public:
 RuneRoomOccupiedContact::FJobOwner Job;
 RuneRoomOccupiedContact::FWorkBudget Work;
 RuneRoomOccupiedContact::FPublished Published;
 TWeakObjectPtr<ARunePhysicsTestItem> Item;
 RuneRoomOccupiedContact::EFailure BeginFailure=RuneRoomOccupiedContact::EFailure::None;
 RuneRoomOccupiedContact::EFailure LastPumpFailure=RuneRoomOccupiedContact::EFailure::None;
 uint32 LastPumpUsed=0;
 uint32 PumpCalls=0;
 bool bBeginSucceeded=false, bCancelled=false, bReleased=false, bPublished=false;
 virtual void Cancel() override { if(!bCancelled) { bCancelled=true; if(Job.Get()) Job.Get()->Cancel(); } RuneRoomGeneratedLifecycle::RequestMaintenance(); }
 bool PumpOrdinaryTick()
 {
  if(bCancelled || bReleased || bPublished || !Job.Get()) return false;
  uint32 Used=0; RuneRoomOccupiedContact::EFailure Failure=RuneRoomOccupiedContact::EFailure::None;
  auto* Active=Job.Get();
  const bool bPumpSucceeded=Active->Pump(RuneRoomOccupiedContact::PumpLimit,Used,Failure);
  LastPumpUsed=Used;
  LastPumpFailure=Failure;
  ++PumpCalls;
  if(!bPumpSucceeded) { Cancel(); return false; }
  if(Active->State()==RuneRoomOccupiedContact::EState::Ready)
  {
   if(!Active->TakePublished(Published) || !Published)
   {
    uint32 TerminalUsed=0;
    Active->Pump(RuneRoomOccupiedContact::PumpLimit,TerminalUsed,LastPumpFailure);
    Cancel();
    return false;
   }
   // Cancel the job directly: it drops only its weak actor authority. Candidate has
   // moved, so the separately owned Published boundary and its weak binding survive.
   // Keep Job/Work/Published charged until a real owner cancellation and paused release.
   Active->Cancel();
   bPublished=true;
   return true;
  }
  if(Active->State()==RuneRoomOccupiedContact::EState::Failed) Cancel();
  return false;
 }
 FString Diagnostic() const
 {
  const RuneRoomOccupiedContact::FBoundaryJob* Active=Job.Get();
  const int32 State=Active?int32(Active->State()):-1;
  return FString::Printf(TEXT("begin=%d begin_failure=%s job=%d state=%d pump_calls=%u last_pump_used=%u last_pump_failure=%s detail=%s work=%llu published=%d cancelled=%d released=%d"),
   bBeginSucceeded?1:0,PhysicsRoomOccupiedFailureName(BeginFailure),Active?1:0,State,PumpCalls,LastPumpUsed,
   PhysicsRoomOccupiedFailureName(LastPumpFailure),Active?Active->FailureDetail():TEXT(""),
   static_cast<unsigned long long>(Work.Consumed()),bPublished?1:0,bCancelled?1:0,bReleased?1:0);
 }
 virtual void PumpBounded() override
 {
  // Ordinary Tick owns progress; lifecycle maintenance only releases cancelled work.
  if(bCancelled || bReleased || bPublished || !Job.Get()) return;
  if(Job.Get()->State()==RuneRoomOccupiedContact::EState::Failed) Cancel();
 }
 virtual bool NeedsService() const override
 {
  // Published owners are passive while Running; an existing paused maintenance
  // epoch may safely release both retained allocations.
  return !bReleased && (bCancelled || (bPublished &&
   RuneRoomGeneratedLifecycle::Bank().State()==RuneRoomGeneratedLifecycle::EPhase::PausedMaintenance));
 }
 virtual bool NeedsRelease() const override { return NeedsService(); }
 virtual void ReleaseGraphs() override
 {
  if(RuneRoomGeneratedLifecycle::Bank().State()!=RuneRoomGeneratedLifecycle::EPhase::PausedMaintenance) { Cancel(); return; }
  Job.ResetAtMaintenanceBoundary();
  Published=RuneRoomOccupiedContact::FPublished();
  bReleased=true;
 }
 virtual bool Finished() const override { return bReleased; }
};

 ARunePhysicsTestRoom* FindRoom(UWorld* World)
 {
  if (!World) return nullptr;
  for (TActorIterator<ARunePhysicsTestRoom> It(World); It; ++It) return *It;
  return nullptr;
 }
 void EnterRoom(const TArray<FString>& Args,UWorld* World)
 {
  if (!World || !World->IsGameWorld() || World->GetNetMode()==NM_Client) { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM entry blocked: invalid game world")); return; }
  if (FindRoom(World)) { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM entry result=already-active")); return; }
  APlayerController* PC=World->GetFirstPlayerController();
  if (!PC || !PC->GetPawn()) { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM entry result=unavailable possessed-pawn-required")); return; }
  FVector Location=PC->GetPawn()->GetActorLocation()+FVector(0,0,20000);
  FActorSpawnParameters Params; Params.ObjectFlags|=RF_Transient;
  ARunePhysicsTestRoom* Room=World->SpawnActor<ARunePhysicsTestRoom>(Location,FRotator::ZeroRotator,Params);
  UE_LOG(LogTemp,Log,TEXT("PHYSROOM entry result=%s"),Room?TEXT("spawned"):TEXT("spawn-failed"));
 }
 FAutoConsoleCommandWithWorldAndArgs Enter(TEXT("Rune.PhysicsRoom.Enter"),TEXT("Spawn transient isolated SI stand above current prototype; teleport pawn. No map save."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&EnterRoom));
 FAutoConsoleCommandWithWorldAndArgs CastCommand(TEXT("Rune.PhysicsRoom.Cast"),TEXT("Budgeted deterministic Fehu/Uruz cast on all active stand bodies."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&,UWorld* W){ UE_LOG(LogTemp,Log,TEXT("PHYSROOM cast request")); ARunePhysicsTestRoom* R=FindRoom(W); if(!R){UE_LOG(LogTemp,Warning,TEXT("PHYSROOM cast result=unavailable room-not-found"));return;} if(R->IsStopped() || !R->HasAuthority()){UE_LOG(LogTemp,Warning,TEXT("PHYSROOM cast result=unavailable room-stopped-or-no-authority"));return;} UE_LOG(LogTemp,Log,TEXT("PHYSROOM cast dispatch")); R->CastAll(); UE_LOG(LogTemp,Log,TEXT("PHYSROOM cast result=%s"),R->IsStopped()?TEXT("failed room-stopped"):TEXT("complete")); }));
 FAutoConsoleCommandWithWorldAndArgs FractureCommand(TEXT("Rune.PhysicsRoom.Fracture"),TEXT("Budgeted source cuts on active supported solid bodies; 12000J per requested body; diagnostic showcase, not keyboard proof."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&,UWorld* W)
 {
  auto* R=FindRoom(W); if(!R || R->IsStopped() || !R->HasAuthority()) return;
  const auto Targets=R->Items;
  for(ARunePhysicsTestItem* I:Targets) if(IsValid(I) && I->bActive) { double Budget=RuneRoomSI::CastBudgetJ; I->Fracture(Budget); }
  R->RecomputeLedger(); R->Ledger.Reconcile(); R->Snapshot();
 }));
 FAutoConsoleCommandWithWorldAndArgs CaptureCommand(TEXT("Rune.PhysicsRoom.CaptureCandidate"),TEXT("Final evidence only: delayed intact screenshot, source cut, fractured screenshot. Not input or simulation fidelity acceptance."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&,UWorld* W)
 {
  if(!W || !W->IsGameWorld()) return;
  TWeakObjectPtr<UWorld> WeakWorld=W; FTimerHandle A,B,C;
  W->GetTimerManager().SetTimer(A,[WeakWorld](){ if(auto* World=WeakWorld.Get()) if(auto* PC=World->GetFirstPlayerController()) PC->ConsoleCommand(TEXT("HighResShot 960x540 filename=RoomFinalIntact"),true); },3.f,false);
  W->GetTimerManager().SetTimer(B,[WeakWorld](){ if(auto* World=WeakWorld.Get()) IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Rune.PhysicsRoom.Fracture"),*GLog,World); },5.f,false);
  W->GetTimerManager().SetTimer(C,[WeakWorld](){ if(auto* World=WeakWorld.Get()) if(auto* PC=World->GetFirstPlayerController()) PC->ConsoleCommand(TEXT("HighResShot 960x540 filename=RoomFinalFractured"),true); },6.f,false);
 }));
 FAutoConsoleCommandWithWorldAndArgs Exit(TEXT("Rune.PhysicsRoom.Exit"),TEXT("Return pawn to original location and remove transient stand."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&,UWorld* W){if(auto* R=FindRoom(W)) R->ExitRoom();}));
 FAutoConsoleCommandWithWorldAndArgs Dump(TEXT("Rune.PhysicsRoom.Dump"),TEXT("Persist room diagnostic/ledger snapshot under Saved/RuneTests/PhysicsRoom."),FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&,UWorld* W){if(auto* R=FindRoom(W)) R->Snapshot();}));
}
ARunePhysicsTestRoom::ARunePhysicsTestRoom()
{
 PrimaryActorTick.bCanEverTick=true;
 SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("RoomRoot")));
 Tags.Add(TEXT("RuneDedicatedRoomShell"));
 SetCanBeDamaged(false);
 for (int32 I=0; I<5; ++I)
 {
  WoodMeshes.Add(FSoftObjectPath());
  StoneMeshes.Add(FSoftObjectPath(FString::Printf(TEXT("/Game/Rock_Collection_04/Meshes/Rock_0%d/StaticMeshes/SM_Rock_0%d"),I+1,I+1)));
  MetalMeshes.Add(FSoftObjectPath());
  WaterMeshes.Add(FSoftObjectPath(TEXT("/Game/Singapore_Canal/Meshes/SM_River_2x2")));
  WoodMaterials.Add(FSoftObjectPath(FString::Printf(TEXT("/Game/Materials_TreeBark/Materials/Instances/MI_TreeBark_0%d"),I+1)));
  StoneMaterials.Add(FSoftObjectPath());
  MetalMaterials.Add(FSoftObjectPath(TEXT("/Game/SangiusTerra/Materials/M_Metal")));
  WaterMaterials.Add(FSoftObjectPath(TEXT("/Game/SangiusTerra/Materials/M_Water")));
 }
}
void ARunePhysicsTestRoom::BeginPlay()
{
 Super::BeginPlay();
 if (!HasAuthority()) { SetActorTickEnabled(false); return; }
 SourceBudget=MakeShared<RuneRoomSparseVoxel::FBudget>();
 OriginM=GetActorLocation()*0.01;
 Controller=GetWorld()->GetFirstPlayerController();
 if(Controller.IsValid() && Controller->GetPawn()) { ReturnLocation=Controller->GetPawn()->GetActorLocation(); ReturnRotation=Controller->GetControlRotation(); }
 UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
 const FVector Offsets[] = {FVector(0,0,-10),FVector(-610,0,250),FVector(610,0,250),FVector(0,-610,250),FVector(0,610,250),FVector(0,0,510)};
 const FVector Scales[] = {FVector(12,12,.2),FVector(.2,12,5),FVector(.2,12,5),FVector(12,.2,5),FVector(12,.2,5),FVector(12,12,.2)};
 for (int32 I=0; I<6; ++I)
 {
  auto* Wall=NewObject<UStaticMeshComponent>(this); AddInstanceComponent(Wall); Wall->SetupAttachment(GetRootComponent());
  Wall->SetStaticMesh(Cube); Wall->SetRelativeLocation(Offsets[I]); Wall->SetRelativeScale3D(Scales[I]);
  Wall->SetCollisionProfileName(TEXT("BlockAll")); Wall->ComponentTags.Add(TEXT("RuneDedicatedRoomShell"));
 if (UMaterialInterface* ShellMaterial=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Singapore_Canal/Materials/MI_PlasterOld_01"))) Wall->SetMaterial(0,ShellMaterial);
 Wall->RegisterComponent(); Architecture.Add(Wall);
 }
 const EMaterialType Materials[]={EMaterialType::Wood,EMaterialType::Stone,EMaterialType::Metal,EMaterialType::Water};
 const TCHAR* Ids[]={TEXT("tree"),TEXT("stone"),TEXT("bar"),TEXT("water-proxy")};
 KeyLight=NewObject<UPointLightComponent>(this); AddInstanceComponent(KeyLight); KeyLight->SetupAttachment(GetRootComponent()); KeyLight->SetRelativeLocation(FVector(0,0,400)); KeyLight->SetIntensity(25000); KeyLight->SetAttenuationRadius(1800); KeyLight->SetLightColor(FLinearColor(1.0f,0.86f,0.68f)); KeyLight->SetMobility(EComponentMobility::Movable); KeyLight->SetVisibility(true); KeyLight->RegisterComponent();
 FillLight=NewObject<UDirectionalLightComponent>(this); AddInstanceComponent(FillLight); FillLight->SetupAttachment(GetRootComponent()); FillLight->SetRelativeRotation(FRotator(-48.0f,-35.0f,0.0f)); FillLight->SetIntensity(4.0f); FillLight->SetLightColor(FLinearColor(0.65f,0.78f,1.0f)); FillLight->SetMobility(EComponentMobility::Movable); FillLight->SetVisibility(true); FillLight->RegisterComponent();
 SkyLight=NewObject<USkyLightComponent>(this); AddInstanceComponent(SkyLight); SkyLight->SetupAttachment(GetRootComponent()); SkyLight->SourceType=SLS_SpecifiedCubemap; SkyLight->SetIntensity(1.2f); SkyLight->SetLightColor(FLinearColor(0.55f,0.65f,0.9f)); SkyLight->SetMobility(EComponentMobility::Movable); SkyLight->SetVisibility(true); SkyLight->RegisterComponent(); SkyLight->RecaptureSky();
 PostProcess=NewObject<UPostProcessComponent>(this); AddInstanceComponent(PostProcess); PostProcess->SetupAttachment(GetRootComponent()); PostProcess->bUnbound=false; PostProcess->BlendWeight=1.0f; PostProcess->Settings.bOverride_AutoExposureMethod=true; PostProcess->Settings.AutoExposureMethod=AEM_Histogram; PostProcess->Settings.bOverride_AutoExposureBias=true; PostProcess->Settings.AutoExposureBias=1.0f; PostProcess->RegisterComponent();
 UE_LOG(LogTemp,Log,TEXT("PHYSROOM lighting initialized point=%s directional=%s sky=%s postprocess=%s"),KeyLight?TEXT("ok"):TEXT("fail"),FillLight?TEXT("ok"):TEXT("fail"),SkyLight?TEXT("ok"):TEXT("fail"),PostProcess?TEXT("ok"):TEXT("fail"));
 // Explicit effective material volumes (compound overlap calibrated), not bounds cube measurements.
 const double Volumes[]={.09,.024,.0059,.0138}, Radii[]={1.1,.6,1.05,.8};
 const bool bRockProbe=CVarPhysicsRoomRockProbe.GetValueOnGameThread()!=0;
 const int32 FirstCategory=bRockProbe?1:0;
 const int32 CategoryCount=bRockProbe?1:4;
 const int32 VariantCount=bRockProbe?1:5;
 if(bRockProbe) UE_LOG(LogTemp,Warning,TEXT("PHYSROOM source-probe mode=Rock_01 categories=1 variants=1; budgets and publication gates unchanged"));
 for(int32 Category=FirstCategory; Category<FirstCategory+CategoryCount; ++Category)
 {
  const TArray<FSoftObjectPath>* Meshes[]={&WoodMeshes,&StoneMeshes,&MetalMeshes,&WaterMeshes};
  const TArray<FSoftObjectPath>* MaterialsOverride[]={&WoodMaterials,&StoneMaterials,&MetalMaterials,&WaterMaterials};
  for(int32 Variant=0; Variant<VariantCount; ++Variant)
  {
   const FString Id=FString::Printf(TEXT("%s-%02d"),Ids[Category],Variant+1);
   auto* Item=CreateItem(Id,Materials[Category],Volumes[Category],Radii[Category],OriginM+FVector(-4.5+2.25*Variant,-2.5+2.5*Category,1.5));
   if(Item)
   {
    Item->VisualVariant=Variant;
    if(Meshes[Category]->IsValidIndex(Variant)) Item->VisualMesh=(*Meshes[Category])[Variant];
    if(MaterialsOverride[Category]->IsValidIndex(Variant)) Item->SurfaceMaterial=(*MaterialsOverride[Category])[Variant];
    Item->InteriorMaterial=FSoftObjectPath(Category==0?TEXT("/Game/Singapore_Canal/Materials/MI_WoodRaw_01"):Category==1?TEXT("/Game/SangiusTerra/Materials/M_Stone"):TEXT("/Game/SangiusTerra/Materials/M_Metal"));
    Item->BuildShape();

   }
  }
 }
 RecomputeLedger(); Ledger.InitialJ=Ledger.ThermalJ+Ledger.KineticJ+Ledger.PotentialJ; Ledger.Reconcile();
 if (Controller.IsValid() && Controller->GetPawn()) Controller->GetPawn()->SetActorLocation((OriginM+FVector(0,-4,1))*100,false);
 UE_LOG(LogTemp,Log,TEXT("PHYSROOM initialized; F hold/release drag; Rune.PhysicsRoom.Cast; Rune.PhysicsRoom.Dump; initial=%g J"),Ledger.InitialJ);
}
ARunePhysicsTestItem* ARunePhysicsTestRoom::CreateItem(const FString& Id,EMaterialType M,double V,double R,const FVector& Pos)
{
 check(IsInGameThread());
 if(bSourceOwnersRevoked || NextSourceOwnerGeneration==MAX_uint64 || !CanAllocate(1) || !RuneRoomSI::VectorFinite(Pos)) return nullptr;
 int32 SourceSlot=INDEX_NONE;
 for(int32 I=0; I<128; ++I) if(!SourceOwners[I].IsValid() && !ReservedSourceOwners[I]) { SourceSlot=I; break; }
 if(SourceSlot==INDEX_NONE) return nullptr;
 FActorSpawnParameters P; P.Owner=this; P.ObjectFlags|=RF_Transient; P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 auto* Item=GetWorld()->SpawnActor<ARunePhysicsTestItem>(Pos*100,FRotator::ZeroRotator,P);
 if(Item) { Item->Configure(Id,M,V,R,this); Items.Add(Item); SourceOwners[SourceSlot]=Item; SourceOwnerMaterials[SourceSlot]=M; SourceOwnerGenerations[SourceSlot]=++NextSourceOwnerGeneration; }
 return Item;
}
bool ARunePhysicsTestRoom::IsFracturableSourceOwner(const ARunePhysicsTestItem& Item) const
{
 // Native room membership/ownership, not mutable shell tags or fracture caller flags.
 // Architecture is owned by this room itself and never admitted as an item.
 check(IsInGameThread());
 if(bSourceOwnersRevoked || !HasAuthority() || !IsValid(&Item) || Item.GetOwner()!=this) return false;
 for(int32 I=0; I<128; ++I)
  if(SourceOwners[I].Get()==&Item)
   return (Items.Contains(&Item) || HiddenSourceOwners[I]) &&
       SourceOwnerMaterials[I]!=EMaterialType::Water && SourceOwnerMaterials[I]==Item.Material;
 return false;
}
bool ARunePhysicsTestRoom::GetFracturableSourceGeneration(const ARunePhysicsTestItem& Item, uint64& Generation) const
{
 Generation=0;
 if(!IsFracturableSourceOwner(Item)) return false;
 for(int32 I=0; I<128; ++I)
 {
  if(SourceOwners[I].Get()==&Item)
  {
   Generation=SourceOwnerGenerations[I];
   return Generation!=0;
  }
 }
 return false;
}
bool ARunePhysicsTestRoom::CanAllocate(int32 Count) const { return Count>0 && Items.Num()+ReservedDescendantSlots+Count<=64; }
void ARunePhysicsTestRoom::Tick(float DeltaSeconds)
{
 Super::Tick(DeltaSeconds);
 auto& Lifecycle=RuneRoomGeneratedLifecycle::Bank();
 if(Lifecycle.ClockStopped()) { ReleaseDrag(); UpdateHUD(); return; }
 if(LifecycleEpoch!=Lifecycle.Epoch())
 {
  LifecycleEpoch=Lifecycle.Epoch();
  // First post-maintenance Delta contains paused wall time. Explicit clock
  // transition, not lost SI: accumulated pre-pause debt is left untouched.
  UpdateHUD(); return;
 }
 PumpFractureRequests();
 PumpGeneratedVisuals();
 if(BoundaryOwnerSlot!=INDEX_NONE)
  if(auto* RetainedBoundary=static_cast<FRuneRoomBoundaryOwner*>(Lifecycle.Get(BoundaryOwnerSlot))) RetainedBoundary->PumpOrdinaryTick();
 if(!bBoundaryAttempted && bSourcesReady && SourceBudget && !bSourceOwnersRevoked)
 {
  bBoundaryAttempted=true;
  ARunePhysicsTestItem* BoundaryItem=nullptr;
  for(ARunePhysicsTestItem* Candidate:Items) if(IsValid(Candidate) && Candidate->Material==EMaterialType::Stone && Candidate->CertifiedSource && Candidate->IsRoomSourceReady()) { BoundaryItem=Candidate; break; }
  if(BoundaryItem)
  {
   auto Reservation=RuneRoomGeneratedLifecycle::Bank().Reserve();
   if(!Reservation.IsValid()) RuneRoomGeneratedLifecycle::RequestMaintenance();
   else
   {
    auto BoundaryOwnerAllocation=MakeUnique<FRuneRoomBoundaryOwner>();
    TUniquePtr<RuneRoomGeneratedLifecycle::IOwner> Base=MoveTemp(BoundaryOwnerAllocation);
    auto* BoundaryOwner=static_cast<FRuneRoomBoundaryOwner*>(Base.Get());
    BoundaryOwner->Item=BoundaryItem;
    RuneRoomOccupiedContact::EFailure Failure=RuneRoomOccupiedContact::EFailure::None;
    if(Reservation.Commit(Base)==INDEX_NONE)
    {
     if(Reservation.IsValid()) Reservation.Release();
     Base.Reset(); RuneRoomGeneratedLifecycle::RequestMaintenance();
    }
    else
    {
     for(int32 Slot=0;Slot<RuneRoomGeneratedLifecycle::Capacity;++Slot) if(RuneRoomGeneratedLifecycle::Bank().Get(Slot)==BoundaryOwner) { BoundaryOwnerSlot=Slot; break; }
     BoundaryOwner->bBeginSucceeded=RuneRoomOccupiedContact::FBoundaryJob::Begin(*this,*BoundaryItem,SourceBudget.ToSharedRef(),BoundaryOwner->Work,BoundaryOwner->Job,Failure);
    BoundaryOwner->BeginFailure=Failure;
    if(!BoundaryOwner->bBeginSucceeded) BoundaryOwner->Cancel();
    }
   }
  }
 }
 const bool bTraceSourceTick=CVarPhysicsRoomSourcePumpTrace.GetValueOnGameThread()!=0 && !bSourcesReady;
 static int64 DiagSourceTick=0;
 const int64 DiagTick=bTraceSourceTick?++DiagSourceTick:0;
 const bool bTraceThisTick=bTraceSourceTick && (DiagTick<=32 || (DiagTick%256)==0);
 const double DiagTickStart=bTraceThisTick?FPlatformTime::Seconds():0.0;
 if(bTraceThisTick)
 { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_TICK_SOURCE phase=begin tick=%lld thread=%u cursor=%d/%d ready=%d t=%.3f"),DiagTick,FPlatformTLS::GetCurrentThreadId(),SourceCursor,Items.Num(),bSourcesReady?1:0,DiagTickStart); GLog->Flush(); }
 // Pump stack/transaction/publication guards are gone. Consume the callback before
 // delivery and do not dereference this room afterwards without a weak lifetime check.
 TWeakObjectPtr<ARunePhysicsTestRoom> LiveRoom=this;
 Funding.CompleteCommit();
 if(!LiveRoom.IsValid()) return;
 if (!HasAuthority() || bInvalid) { UpdateHUD(); return; }
 if(!bSourcesReady)
 {
  PumpSourcePreparation();
  if(bTraceThisTick)
  { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_TICK_SOURCE phase=pump-return tick=%lld cursor=%d/%d ready=%d dt-ms=%.3f"),DiagTick,SourceCursor,Items.Num(),bSourcesReady?1:0,(FPlatformTime::Seconds()-DiagTickStart)*1000.0); GLog->Flush(); }
  UpdateHUD();
  if(bTraceThisTick)
  { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_TICK_SOURCE phase=hud-return tick=%lld cursor=%d/%d ready=%d dt-ms=%.3f"),DiagTick,SourceCursor,Items.Num(),bSourcesReady?1:0,(FPlatformTime::Seconds()-DiagTickStart)*1000.0); GLog->Flush(); }
  return;
 }
 if(!RuneRoomSI::Finite(DeltaSeconds) || DeltaSeconds<0) { bInvalid=true; return; }
 // A room spawned by a timer mid-frame must not inherit the pre-spawn frame delta
 // (asset loading can make that delta exceed the safety budget). Start its clock
 // at its first tick; subsequent stalls still halt instead of dropping SI time.
 if(!bClockStarted)
 {
  bClockStarted=true;
  UE_LOG(LogTemp,Log,TEXT("PHYSROOM clock started; pre-spawn frame excluded delta=%g"),DeltaSeconds);
  UpdateHUD();
  return;
 }
 Accumulator+=DeltaSeconds;
 if(Accumulator>0.25)
 {
  for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item)) Item->SetDiagnostic(ERunePhysicsTestItemError::Movement,TEXT("Backlog overflow; room paused rather than dropping time"),FString::SanitizeFloat(Accumulator));
  bInvalid=true; return;
 }
 int32 Steps=0;
 while(Accumulator>=RuneRoomSI::Step && Steps++<24 && !bInvalid &&
       !RuneRoomGeneratedLifecycle::Bank().ClockStopped())
 {
  if(!Step(RuneRoomSI::Step)) { break; }
  Accumulator-=RuneRoomSI::Step;
 }
 HUDTime+=DeltaSeconds; if(HUDTime>=.1) { UpdateHUD(); HUDTime=0; }
}
void ARunePhysicsTestRoom::InputStep(double Dt)
{
 if(!Controller.IsValid() || !Controller->IsLocalController()) { Dragged.Reset(); return; }
 const bool F5=Controller->IsInputKeyDown(EKeys::F5);
 if(F5 && !bWasF5) ToggleSourceSinkDiagnostics();
 bWasF5=F5;
 const bool F=Controller->IsInputKeyDown(EKeys::F);
 FVector View; FRotator Rot; Controller->GetPlayerViewPoint(View,Rot);
 if(F && !bWasF)
 {
  FHitResult Hit; FCollisionQueryParams Params(SCENE_QUERY_STAT(RuneRoomDrag),false,Controller->GetPawn());
  ARunePhysicsTestItem* Candidate=nullptr; double Distance=0; FVector Normal; uint32 MaterialKey=0;
  if(TraceRoomVisibility(View,View+Rot.Vector()*600,Params,Candidate,Distance,Normal,MaterialKey))
   BeginDrag(Candidate,Distance);
 }
 bWasF=F;
 if(!F && Dragged.IsValid())
 {
  UE_LOG(LogTemp,Log,TEXT("PHYSROOM drag release source=F-up target=%s"),*Dragged->GetName());
  ReleaseDrag();
 }
 if(!Dragged.IsValid()) return;
 auto& Item=*Dragged.Get();
 if(!Item.IsDragEligible()) { Dragged.Reset(); return; }
 FVector Target=(View+Rot.Vector()*DragDistanceCm)*.01;
 Target.X=FMath::Clamp(Target.X,OriginM.X-HalfWidthM+Item.Radius,OriginM.X+HalfWidthM-Item.Radius);
 Target.Y=FMath::Clamp(Target.Y,OriginM.Y-HalfWidthM+Item.Radius,OriginM.Y+HalfWidthM-Item.Radius);
 Target.Z=FMath::Clamp(Target.Z,OriginM.Z+Item.Radius,OriginM.Z+HeightM-Item.Radius);
 if(!RuneRoomSI::VectorFinite(Target)) { Item.SetDiagnostic(ERunePhysicsTestItemError::Drag,TEXT("Nonfinite drag target"),TEXT("Release")); Dragged.Reset(); return; }
 if(!ApplyDragTarget(Item,Target,Dt)) Dragged.Reset();
}
bool ARunePhysicsTestRoom::BeginDrag(ARunePhysicsTestItem* Item,double DistanceCm)
{
 ReleaseDrag();
 if(IsStopped() || bStepInProgress || !HasAuthority() || !IsValid(Item) || Item->Room!=this || !Item->IsDragEligible() || !RuneRoomSI::Finite(DistanceCm) || DistanceCm<0 || DistanceCm>600) return false;
 Dragged=Item; DragDistanceCm=FMath::Clamp(DistanceCm,100.0,500.0);
 Item->Diagnose(ERunePhysicsTestItemError::Drag,ERunePhysicsTestItemPhase::Implemented,TEXT("Drag acquired"),TEXT("F rising edge; eligible visibility trace target"));
 return true;
}
void ARunePhysicsTestRoom::ReleaseDrag()
{
 Dragged.Reset();
}
bool ARunePhysicsTestRoom::ApplyDragTarget(ARunePhysicsTestItem& Item,const FVector& Target,double Dt)
{
 if(bPublicationExcluded || bStepInProgress || !HasAuthority() || !Item.IsDragEligible() || Item.Room!=this || !RuneRoomSI::VectorFinite(Target) || !RuneRoomSI::Finite(Dt) || Dt<=0 || Dt>.02) return false;
 // Force bound scales with physical mass: 25 N/kg, not a fixed teleport speed.
 const FVector Accel=((Target-Item.PositionM)*18-Item.VelocityMs*8+FVector(0,0,RuneRoomSI::Gravity)).GetClampedToMaxSize(25);
 const FVector After=(Item.VelocityMs+Accel*Dt).GetClampedToMaxSize(8);
 double Work=RuneRoomSI::ImpulseWork(Item.MassKg,Item.VelocityMs,After);
 if(!FMath::IsFinite(Work) || !FMath::IsFinite(Ledger.ExternalJ+Work)) return false;
 if(Item.bRigidCertified)
 {
  RuneRoomRigidBody::FBody B; RuneRoomRigidBody::FState Candidate; RuneRoomRigidBody::EFailure Failure;
  if(!Item.ReadRigidBody(B) || !RuneRoomRigidBody::ApplyImpulse(B.Mass,B.State,B.State.COMWorldM,
      FVector3d((After-Item.VelocityMs)*Item.MassKg),Candidate,Work,Failure)) return false;
  if(!FMath::IsFinite(Ledger.ExternalJ+Work)) return false;
  Item.CommitRigidState(Candidate);
 }
 else Item.VelocityMs=After;
 Ledger.ExternalJ+=Work;
 Item.Diagnose(ERunePhysicsTestItemError::Drag,ERunePhysicsTestItemPhase::Pass,TEXT("Fixed-step bounded mass-aware drag"),TEXT("authority; 25 N/kg; 8 m/s; input path visibility trace and wall-clamped target"));
 return true;
}
void ARunePhysicsTestRoom::Contact(ARunePhysicsTestItem& A,ARunePhysicsTestItem& B,double Dt)
{
 FVector Delta=B.PositionM-A.PositionM; const double Distance=Delta.Size(), Reach=A.Radius+B.Radius;
 if(Distance>Reach) return;
 const FVector N=Distance>1.e-8?Delta/Distance:FVector(1,0,0);
 // Conservative bound contact; signed heat with equal/opposite energy; no legacy units.
 const double Heat=RuneRoomSI::PairHeat(A.TemperatureK,B.TemperatureK,A.Capacity(),B.Capacity(),FMath::Min(A.Profile.Conductivity,B.Profile.Conductivity),.01,.02,Dt);
 if(!RuneRoomSI::Finite(Heat)) { A.SetDiagnostic(ERunePhysicsTestItemError::Heat,TEXT("Invalid contact heat"),B.StableId); bInvalid=true; return; }
 A.TemperatureK-=Heat/A.Capacity(); B.TemperatureK+=Heat/B.Capacity();
 const double Before=A.KineticEnergy()+B.KineticEnergy()+A.MassKg*RuneRoomSI::Gravity*(A.PositionM.Z-OriginM.Z)+B.MassKg*RuneRoomSI::Gravity*(B.PositionM.Z-OriginM.Z);
 const double InvA=1/A.MassKg,InvB=1/B.MassKg;
 const double Relative=FVector::DotProduct(B.VelocityMs-A.VelocityMs,N);
 if(Relative<0)
 {
  const double J=-(1+FMath::Min(A.Profile.Restitution,B.Profile.Restitution))*Relative/(InvA+InvB);
  A.VelocityMs-=N*J*InvA; B.VelocityMs+=N*J*InvB;
  const FVector Tangent=(B.VelocityMs-A.VelocityMs)-N*FVector::DotProduct(B.VelocityMs-A.VelocityMs,N);
  const double FrictionImpulse=FMath::Min(Tangent.Size()/(InvA+InvB),J*FMath::Min(A.Profile.Friction,B.Profile.Friction));
  A.VelocityMs+=Tangent.GetSafeNormal()*FrictionImpulse*InvA; B.VelocityMs-=Tangent.GetSafeNormal()*FrictionImpulse*InvB;
 }
 const double Penetration=FMath::Max(0.0,Reach-Distance);
 A.PositionM-=N*Penetration*InvA/(InvA+InvB); B.PositionM+=N*Penetration*InvB/(InvA+InvB);
 const double After=A.KineticEnergy()+B.KineticEnergy()+A.MassKg*RuneRoomSI::Gravity*(A.PositionM.Z-OriginM.Z)+B.MassKg*RuneRoomSI::Gravity*(B.PositionM.Z-OriginM.Z);
 const double Dissipated=Before-After;
 // Energy projection includes gravitational work of overlap correction, never invents residual energy.
 A.TemperatureK+=Dissipated*.5/A.Capacity(); B.TemperatureK+=Dissipated*.5/B.Capacity();
 A.SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::ContactRest,ARunePhysicsTestItem::ESourceRunState::PASS,ARunePhysicsTestItem::ESourceReason::ContactRestAccepted,TEXT("authoritative occupied contact and rest response accepted"));
 B.SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::ContactRest,ARunePhysicsTestItem::ESourceRunState::PASS,ARunePhysicsTestItem::ESourceReason::ContactRestAccepted,TEXT("authoritative occupied contact and rest response accepted"));
 for(ARunePhysicsTestItem* Item:{&A,&B}) { Item->Diagnose(ERunePhysicsTestItemError::Heat,ERunePhysicsTestItemPhase::Pass,TEXT("Equal/opposite SI contact transfer"),TEXT("Fourier W*m2/m; capped at equalization")); Item->Diagnose(ERunePhysicsTestItemError::Movement,ERunePhysicsTestItemPhase::Pass,TEXT("Pair momentum impulse + Coulomb friction"),TEXT("Mechanical dissipation/position work projected into thermal store")); }
}
#if WITH_DEV_AUTOMATION_TESTS
bool ARunePhysicsTestRoom::P4TestSourcesReady() const { return bSourcesReady; }
bool ARunePhysicsTestRoom::P4TestBoundaryAttempted() const { return bBoundaryAttempted; }
bool ARunePhysicsTestRoom::P4TestOwnerSlotValid() const { return BoundaryOwnerSlot!=INDEX_NONE && RuneRoomGeneratedLifecycle::Bank().Get(BoundaryOwnerSlot)!=nullptr; }
FString ARunePhysicsTestRoom::P4TestBoundaryDiagnostic() const
{
 if(!P4TestOwnerSlotValid()) return TEXT("owner=missing");
 return static_cast<FRuneRoomBoundaryOwner*>(RuneRoomGeneratedLifecycle::Bank().Get(BoundaryOwnerSlot))->Diagnostic();
}
const RuneRoomOccupiedContact::FBoundary* ARunePhysicsTestRoom::P4TestBoundary() const
{
 if(!P4TestOwnerSlotValid()) { return nullptr; }
 return static_cast<FRuneRoomBoundaryOwner*>(RuneRoomGeneratedLifecycle::Bank().Get(BoundaryOwnerSlot))->Published.Get();
}
bool ARunePhysicsTestRoom::P4TestPublishedBoundary() const
{
 if(!P4TestOwnerSlotValid()) return false;
 auto* BoundaryOwner=static_cast<FRuneRoomBoundaryOwner*>(RuneRoomGeneratedLifecycle::Bank().Get(BoundaryOwnerSlot));
 return BoundaryOwner->Published.Get()!=nullptr;
}
bool ARunePhysicsTestRoom::P4TestBoundaryBoundTo(const ARunePhysicsTestItem& Item) const
{
 if(!P4TestOwnerSlotValid()) return false;
 auto* BoundaryOwner=static_cast<FRuneRoomBoundaryOwner*>(RuneRoomGeneratedLifecycle::Bank().Get(BoundaryOwnerSlot));
 return BoundaryOwner->Item.Get()==&Item && BoundaryOwner->Published.Get()!=nullptr;
}
ARunePhysicsTestItem* ARunePhysicsTestRoom::P4TestRock() const
{
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item) && Item->StableId==TEXT("stone-01")) return Item;
 return nullptr;
}
void ARunePhysicsTestRoom::P4TestResetAuthorityRecheck()
{
 bP4AuthorityRecheckRan=false; bP4AuthorityAccepted=false; P4AuthorityFailure.Reset();
}
#endif

bool ARunePhysicsTestRoom::ResolveSceneSource(ARunePhysicsTestItem& Item,
 RunePhysicsSceneIdentity::FSourceAuthority& Out, FString& Error)
{
 check(IsInGameThread());
 URunePhysicsSceneSubsystem* Scene=GetWorld()?GetWorld()->GetSubsystem<URunePhysicsSceneSubsystem>():nullptr;
 if(!Scene || Item.GetWorld()!=GetWorld() || Item.GetOwner()!=this)
 { Error=TEXT("RoomSceneUnavailableOrOwnerMismatch"); return false; }
 const uint32 Key=Item.GetUniqueID();
 if(const auto* Handle=SceneBodyHandles.Find(Key))
 { return Scene->Resolve(*Handle,Out,Error); }
 const auto Binding=MakeShared<FRunePhysicsRoomSourceBinding>(*this,Item);
 RunePhysicsSceneIdentity::FSourceAuthority Candidate;
 if(!Scene->Enroll(Binding,Candidate,Error)) { return false; }
 SceneBodyHandles.Add(Key,Candidate.Handle);
 Out=Candidate;
 return true;
}

bool ARunePhysicsTestRoom::Step(double Dt)
{
 if(bPublicationExcluded || bStepInProgress || RuneRoomGeneratedLifecycle::Bank().ClockStopped() || !HasAuthority()) return false;
 if(!RuneRoomSI::Finite(Dt) || Dt<=0 || Dt>RuneRoomSI::Step || Items.Num()>128)
 {
  bInvalid=true;
  for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item) && Item->bActive)
   Item->SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::PassiveStep,
    ARunePhysicsTestItem::ESourceRunState::FAIL,ARunePhysicsTestItem::ESourceReason::PassiveStepRejected,
    TEXT("authoritative room step rejected invalid delta or item capacity"),false);
  return false;
 }
 RuneRoomOccupiedContact::FWorkBudget QueryWork;
 uint64 IntegrationUsed=0;
 const RuneRoomOccupiedContact::FBoundary* StepBoundary=nullptr;
 RuneRoomContact::FPlane StepPlanes[6];
 ARunePhysicsTestItem* CertifiedRock=nullptr;
 for(ARunePhysicsTestItem* Candidate:Items)
  if(IsValid(Candidate) && Candidate->bActive && Candidate->Material==EMaterialType::Stone && Candidate->CertifiedSource)
  { CertifiedRock=Candidate; break; }
 if(CertifiedRock)
 {
  auto FailRockGate=[&](ARunePhysicsTestItem::ESourceRunState State,const TCHAR* Detail)
  {
   CertifiedRock->SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::ContactRest,State,
    ARunePhysicsTestItem::ESourceReason::None,Detail,false);
   CertifiedRock->SetDiagnostic(ERunePhysicsTestItemError::Movement,TEXT("ContactRest gate blocked"),Detail);
  };
  FRuneRoomBoundaryOwner* BoundaryOwner=nullptr;
  if(BoundaryOwnerSlot!=INDEX_NONE)
   BoundaryOwner=static_cast<FRuneRoomBoundaryOwner*>(RuneRoomGeneratedLifecycle::Bank().Get(BoundaryOwnerSlot));
  const RuneRoomOccupiedContact::FBoundary* Boundary=BoundaryOwner?BoundaryOwner->Published.Get():nullptr;
  const bool bBoundaryPublished=Boundary!=nullptr;
  const bool bBoundOwner=BoundaryOwner && BoundaryOwner->Item.IsValid() && BoundaryOwner->Item.Get()==CertifiedRock;
  // The retained Work ledger is exclusively for job admission/build/Pump. Each Step
  // gets one fresh bounded query ledger shared by authority and event geometry scans.
  RuneRoomOccupiedContact::EFailure AuthorityFailure=RuneRoomOccupiedContact::EFailure::None;
  RuneRoomContactStep::EFailure EventFailure=RuneRoomContactStep::EFailure::None;
  const TCHAR* AuthorityResult=TEXT("not_run");
  const TCHAR* EventResult=TEXT("not_run");
  auto TraceRockGate=[&]()
  {
   if(!ShouldLogPhysicsRoomContactTrace()) return;
   UE_LOG(LogTemp,Log,TEXT("PHYSROOM_ROCK_GATE boundary_published=%d bound_owner=%d authority=%s authority_failure=%s event=%s event_failure=%s geometry_work=%llu integration_work=%llu"),
    bBoundaryPublished?1:0,bBoundOwner?1:0,AuthorityResult,PhysicsRoomOccupiedFailureName(AuthorityFailure),
    EventResult,PhysicsRoomContactStepFailureName(EventFailure),
    static_cast<unsigned long long>(QueryWork.Consumed()),static_cast<unsigned long long>(IntegrationUsed));
  };
  if(!Boundary || !BoundaryOwner->Item.IsValid() || BoundaryOwner->Item.Get()!=CertifiedRock ||
     !CertifiedRock->IsRoomSourceReady())
  {
   TraceRockGate();
   FailRockGate(ARunePhysicsTestItem::ESourceRunState::BLOCKED,TEXT("ContactRest=BLOCKED: retained boundary not Ready or not bound to first certified Rock")); return false;
  }
  RunePhysicsSceneIdentity::FSourceAuthority SceneAuthority;
  FString SceneError;
  if(!ResolveSceneSource(*CertifiedRock,SceneAuthority,SceneError))
  {
   TraceRockGate();
   FailRockGate(ARunePhysicsTestItem::ESourceRunState::BLOCKED,*SceneError);
   return false;
  }
  const bool bAuthorityAccepted=Boundary->RecheckCurrentAuthority(QueryWork,AuthorityFailure);
#if WITH_DEV_AUTOMATION_TESTS
  bP4AuthorityRecheckRan=true;
  bP4AuthorityAccepted=bAuthorityAccepted;
  P4AuthorityFailure=PhysicsRoomOccupiedFailureName(AuthorityFailure);
#endif
  AuthorityResult=bAuthorityAccepted?TEXT("accepted"):TEXT("rejected");
  if(!bAuthorityAccepted)
  {
   TraceRockGate();
   FailRockGate(ARunePhysicsTestItem::ESourceRunState::BLOCKED,TEXT("ContactRest=BLOCKED: retained boundary not Ready or not bound to first certified Rock")); return false;
  }
  RuneRoomRigidBody::FBody Body;
  if(!CertifiedRock->ReadRigidBody(Body))
  { TraceRockGate(); FailRockGate(ARunePhysicsTestItem::ESourceRunState::BLOCKED,TEXT("ContactRest=BLOCKED: certified rigid pose/mass/inertia unavailable")); return false; }
  RuneRoomContactStep::FInput Input;
  Input.Boundary=Boundary; Input.Initial=Body.State;
  Input.Planes[0]={FVector3d(1,0,0),OriginM.X-HalfWidthM};
  Input.Planes[1]={FVector3d(-1,0,0),-(OriginM.X+HalfWidthM)};
  Input.Planes[2]={FVector3d(0,1,0),OriginM.Y-HalfWidthM};
  Input.Planes[3]={FVector3d(0,-1,0),-(OriginM.Y+HalfWidthM)};
  Input.Planes[4]={FVector3d(0,0,1),OriginM.Z};
  Input.Planes[5]={FVector3d(0,0,-1),-(OriginM.Z+HeightM)};
  RuneRoomContactStep::FSettings Settings;
  Settings.H=Dt; Settings.GravityMs2=FVector3d(0,0,-RuneRoomSI::Gravity);
  RuneRoomContactStep::FEventBracket Event;
  if(!RuneRoomContactStep::FindFirstEvent(Input,Settings,QueryWork,IntegrationUsed,Event,EventFailure))
  {
   EventResult=TEXT("query_failure");
   TraceRockGate();
   FailRockGate(ARunePhysicsTestItem::ESourceRunState::BLOCKED,TEXT("ContactRest=BLOCKED: event gate unsupported/error")); return false;
  }
  EventResult=PhysicsRoomContactEventName(Event.Status);
  TraceRockGate();
  if(Event.Status!=RuneRoomContactStep::EEventStatus::NoEventCertified)
  { FailRockGate(ARunePhysicsTestItem::ESourceRunState::NOT_IMPLEMENTED,TEXT("ContactRest=NOT_IMPLEMENTED: contact event/rest response is not implemented")); return false; }
  StepBoundary=Boundary;
  for(int32 P=0;P<6;++P) { StepPlanes[P]=Input.Planes[P]; }
 }
 struct FPrevious { ARunePhysicsTestItem* Item=nullptr; FVector X,V; RuneRoomRigidBody::FState State; double T=0,Q=0; };
 FPrevious Previous[128]; bool Participating[128]={}; const int32 Count=Items.Num(); const FRuneRoomLedger PreviousLedger=Ledger;
 for(int32 I=0;I<Count;++I) if(auto* B=Items[I].Get())
 { Previous[I]={B,B->PositionM,B->VelocityMs,B->RigidState,B->TemperatureK,B->ChargeGameplay}; Participating[I]=B->bActive; }
 bool Accepted=false;
 ON_SCOPE_EXIT
 {
  if(!Accepted)
  {
   Ledger=PreviousLedger;
   for(int32 I=0;I<Count;++I) if(auto* B=Previous[I].Item)
   { B->PositionM=Previous[I].X; B->VelocityMs=Previous[I].V; B->RigidState=Previous[I].State;
     B->TemperatureK=Previous[I].T; B->ChargeGameplay=Previous[I].Q; }
  }
  for(int32 I=0;I<Count;++I) if(Participating[I]) if(auto* B=Previous[I].Item)
   B->SourceTransition(ARunePhysicsTestItem::ESourceCheckpoint::PassiveStep,
    Accepted?ARunePhysicsTestItem::ESourceRunState::PASS:ARunePhysicsTestItem::ESourceRunState::FAIL,
    Accepted?ARunePhysicsTestItem::ESourceReason::PassiveStepAccepted:ARunePhysicsTestItem::ESourceReason::PassiveStepRejected,
    Accepted?TEXT("authoritative room step passed state, energy and ledger validation and published"):TEXT("authoritative room step rejected or rolled back before accepted publication"),false);
 };
 InputStep(Dt); // signed drag channel included in same rollback snapshot
 TGuardValue<bool> StepGuard(bStepInProgress,true);
 TGuardValue<bool> QueryGuard(bPublicationExcluded,true);
 for(ARunePhysicsTestItem* Item:Items)
 {
  if(!IsValid(Item) || !Item->bActive) continue;
  if(!RuneRoomSI::VectorFinite(Item->PositionM) || !RuneRoomSI::VectorFinite(Item->VelocityMs) || !RuneRoomSI::Finite(Item->TemperatureK) || Item->TemperatureK<0 || !RuneRoomSI::Finite(Item->ChargeGameplay))
  { Item->SetDiagnostic(ERunePhysicsTestItemError::UnknownObservation,TEXT("Invalid state; entire room stopped"),TEXT("No zero/clamp substitution")); bInvalid=true; return false; }
  const double Before=Item->KineticEnergy()+Item->MassKg*RuneRoomSI::Gravity*(Item->PositionM.Z-OriginM.Z);
  if(Item->bRigidCertified)
  {
   RuneRoomRigidBody::FBody Body; RuneRoomRigidBody::FState Next; RuneRoomRigidBody::EFailure Failure;
   if(!Item->ReadRigidBody(Body)) { bInvalid=true; return false; }
   if(Item==CertifiedRock)
   {
    RuneRoomContactStep::FInput FreeInput;
    FreeInput.Boundary=StepBoundary; FreeInput.Initial=Body.State;
    for(int32 P=0;P<6;++P) { FreeInput.Planes[P]=StepPlanes[P]; }
    RuneRoomContactStep::FSettings FreeSettings;
    FreeSettings.H=Dt; FreeSettings.GravityMs2=FVector3d(0,0,-RuneRoomSI::Gravity);
    RuneRoomContactStep::FResult Candidate;
    RuneRoomContactStep::EFailure StageFailure;
    if(!RuneRoomContactStep::StageStep(FreeInput,FreeSettings,QueryWork,IntegrationUsed,Candidate,StageFailure))
    { return false; }
    Next=Candidate.End;
   }
   else if(!RuneRoomRigidBody::AdvanceFree(Body.Mass,Body.State,
       FVector3d(0,0,-RuneRoomSI::Gravity),Dt,Next,Failure))
   { bInvalid=true; return false; } // reject, never substitute translation-only motion
   Item->CommitRigidState(Next);
  }
  else
  {
   Item->PositionM+=Item->VelocityMs*Dt+FVector(0,0,-.5*RuneRoomSI::Gravity*Dt*Dt);
   Item->VelocityMs.Z-=RuneRoomSI::Gravity*Dt;
  }
  double* Coordinates[]={&Item->PositionM.X,&Item->PositionM.Y,&Item->PositionM.Z};
  double* Velocities[]={&Item->VelocityMs.X,&Item->VelocityMs.Y,&Item->VelocityMs.Z};
  const double Low[]={OriginM.X-HalfWidthM+Item->Radius,OriginM.Y-HalfWidthM+Item->Radius,OriginM.Z+Item->Radius};
  const double High[]={OriginM.X+HalfWidthM-Item->Radius,OriginM.Y+HalfWidthM-Item->Radius,OriginM.Z+HeightM-Item->Radius};
  for(int32 Axis=0; Axis<3; ++Axis)
  {
   const bool Below=*Coordinates[Axis]<Low[Axis], Above=*Coordinates[Axis]>High[Axis];
   if(Item!=CertifiedRock && (Below || Above))
   {
    *Coordinates[Axis]=Below?Low[Axis]:High[Axis];
    if((Below && *Velocities[Axis]<0)||(Above && *Velocities[Axis]>0)) *Velocities[Axis]*=-Item->Profile.Restitution;
    for(int32 Tangent=0; Tangent<3; ++Tangent) if(Tangent!=Axis) *Velocities[Tangent]*=FMath::Max(0.0,1-Item->Profile.Friction*RuneRoomSI::Gravity*Dt);
   }
  }
  const double After=Item->KineticEnergy()+Item->MassKg*RuneRoomSI::Gravity*(Item->PositionM.Z-OriginM.Z);
  Item->TemperatureK+=(Before-After)/Item->Capacity();
  Item->ChargeGameplay*=FMath::Exp(-Dt/5); // deliberately separate from energy ledger
 }
 for(int32 I=0; I<Items.Num(); ++I) for(int32 J=I+1; J<Items.Num(); ++J)
  if(IsValid(Items[I]) && IsValid(Items[J]) && Items[I]->bActive && Items[J]->bActive &&
     Items[I]!=CertifiedRock && Items[J]!=CertifiedRock) Contact(*Items[I],*Items[J],Dt);
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item) && Item->bActive)
 {
  if(!RuneRoomSI::Finite(Item->TemperatureK) || Item->TemperatureK<0 || !RuneRoomSI::VectorFinite(Item->PositionM) || !RuneRoomSI::VectorFinite(Item->VelocityMs))
  { Item->SetDiagnostic(ERunePhysicsTestItemError::SI,TEXT("Post-contact invalid state; halted"),TEXT("No silent thermal clamp")); bInvalid=true; return false; }
  if(Item->bRigidCertified)
  { Item->RigidState.COMWorldM=FVector3d(Item->PositionM); Item->RigidState.VelocityMs=FVector3d(Item->VelocityMs); }
  Item->Diagnose(ERunePhysicsTestItemError::SI,ERunePhysicsTestItemPhase::Pass,TEXT("Finite SI step executed"),TEXT("1/120s exact ballistic gravity; contact energy projection"));
 }
 if(CertifiedRock)
 {
  RunePhysicsSceneIdentity::FSourceAuthority CommitSource;
  FString CommitError;
  RuneRoomOccupiedContact::EFailure CommitFailure;
  if(!ResolveSceneSource(*CertifiedRock,CommitSource,CommitError) || !StepBoundary ||
     !StepBoundary->RecheckCurrentAuthority(QueryWork,CommitFailure)) { return false; }
 }
 RecomputeLedger();
 double StoredDelta=0, Affected=0;
 for(int32 I=0;I<Count;++I) if(auto* B=Previous[I].Item)
 {
  const auto& Old=Previous[I];
  const double Translation=.5*B->MassKg*FVector::DotProduct(B->VelocityMs-Old.V,B->VelocityMs+Old.V);
  const double Potential=B->MassKg*RuneRoomSI::Gravity*(B->PositionM.Z-Old.X.Z);
  const double Heat=B->Capacity()*(B->TemperatureK-Old.T);
  double Spin=0;
  if(B->bRigidCertified)
  {
   RuneRoomRigidBody::FEnergy E0,E1; RuneRoomRigidBody::EFailure F;
   if(!RuneRoomRigidBody::Energy(B->RigidMass,Old.State,FVector3d::ZeroVector,E0,F) ||
      !RuneRoomRigidBody::Energy(B->RigidMass,B->RigidState,FVector3d::ZeroVector,E1,F)) { bInvalid=true; return false; }
   Spin=E1.SpinJ-E0.SpinJ;
  }
  StoredDelta+=Translation+Potential+Heat+Spin;
  Affected+=FMath::Abs(Translation)+FMath::Abs(Potential)+FMath::Abs(Heat)+FMath::Abs(Spin);
 }
 const double SourceDelta=Ledger.ExternalJ-PreviousLedger.ExternalJ+Ledger.MagicJ-PreviousLedger.MagicJ;
 const double SinkDelta=Ledger.FractureJ-PreviousLedger.FractureJ+Ledger.LossJ-PreviousLedger.LossJ;
 if(!RuneRoomSI::IncrementalEnergyValid(StoredDelta+SinkDelta-SourceDelta,Affected+FMath::Abs(SourceDelta)+FMath::Abs(SinkDelta)))
 { bInvalid=true; return false; }
 if(!Ledger.Reconcile())
 {
  bInvalid=true;
  for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item)) Item->SetDiagnostic(ERunePhysicsTestItemError::Ledger,TEXT("Energy residual invalid; room paused"),FString::Printf(TEXT("residual=%g J"),Ledger.ResidualJ));
 }
 else
 {
  Accepted=true; // all states/channels validated before first visual exposure
  for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item) && Item->bActive)
  {
   if(Item->bRigidCertified) Item->SetActorLocationAndRotation(Item->PositionM*100,FQuat(Item->RigidState.QBodyToWorld),false);
   else Item->SetActorLocation(Item->PositionM*100,false);
  }
 }
 return Accepted;
}
void ARunePhysicsTestRoom::RecomputeLedger()
{
 Ledger.ThermalJ=Ledger.KineticJ=Ledger.PotentialJ=0;
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item) && Item->bActive)
 { Ledger.ThermalJ+=Item->ThermalEnergy(); Ledger.KineticJ+=Item->KineticEnergy(); Ledger.PotentialJ+=Item->MassKg*RuneRoomSI::Gravity*(Item->PositionM.Z-OriginM.Z); }
}
void ARunePhysicsTestRoom::CastAll()
{
 if(RuneRoomGeneratedLifecycle::Bank().ClockStopped()) return;
 if(bPublicationExcluded || bStepInProgress || !HasAuthority() || bInvalid) return;
 TArray<FRune> Chain; FRune Heat; Heat.Id=ERuneId::Fehu; Chain.Add(Heat); FRune Strength; Strength.Id=ERuneId::Uruz; Chain.Add(Strength);
 FRuneCastContext Context; Context.CastDirection=FVector(0,0,1);
 const auto Targets=Items; // spawning fragments cannot invalidate traversal
 for(ARunePhysicsTestItem* Item:Targets) if(IsValid(Item) && Item->bActive)
 { Item->SetDiagnostic(ERunePhysicsTestItemError::Cast,TEXT("Caster/payer required"),TEXT("CastAll cannot authorize SI source; use CastAtCursor")); }
 RecomputeLedger();
 if(!Ledger.Reconcile()) { bInvalid=true; for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item)) Item->SetDiagnostic(ERunePhysicsTestItemError::Ledger,TEXT("Cast residual violated; halted"),FString::Printf(TEXT("%g J"),Ledger.ResidualJ)); }
 UpdateHUD();
}
void ARunePhysicsTestRoom::UpdateHUD()
{
 if(GEngine && bSourceSinkDiagnostics) GEngine->AddOnScreenDebugMessage(uint64(GetUniqueID())+1,.2f,FColor::Yellow,TEXT("F5 SOURCES: cast/fracture MagicJ + signed drag ExternalJ | SINKS: creation FractureJ + LossJ | charge separate; full spin included; contacts F4"));
 if(GEngine) GEngine->AddOnScreenDebugMessage(uint64(GetUniqueID()),.2f,bInvalid?FColor::Red:FColor::Green,FString::Printf(TEXT("SI ROOM %s | F drag | Rune.PhysicsRoom.Cast / Dump\nthermal %.3fJ kinetic %.3fJ potential %.3fJ fracture %.3fJ magic %.3fJ external %.3fJ loss %.3fJ residual %.6fJ"),bInvalid?TEXT("STOPPED"):TEXT("RUNNING"),Ledger.ThermalJ,Ledger.KineticJ,Ledger.PotentialJ,Ledger.FractureJ,Ledger.MagicJ,Ledger.ExternalJ,Ledger.LossJ,Ledger.ResidualJ));
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item))
 {
  Item->RefreshLabel(); if(Item->bActive) Item->SetHighlighted(Dragged.Get()==Item);
  if(GEngine && !Item->bFragment) GEngine->AddOnScreenDebugMessage(uint64(Item->GetUniqueID()),.2f,Item->ErrorFlags?FColor::Red:FColor::Cyan,Item->DiagnosticSummary());
 }
}
void ARunePhysicsTestRoom::ToggleSourceSinkDiagnostics()
{
 bSourceSinkDiagnostics=!bSourceSinkDiagnostics;
 UE_LOG(LogTemp,Log,TEXT("PHYSROOM F5 source-sink lifecycle enabled=%d source=magic+external sink=fracture+loss storage=thermal+kinetic+potential charge=separate angular=rigid-spin-contact-F4"),bSourceSinkDiagnostics);
 RecomputeLedger(); Ledger.Reconcile(); Snapshot();
}
void ARunePhysicsTestRoom::Snapshot() const
{
 const FString Directory=FPaths::ProjectSavedDir()/TEXT("RuneTests/PhysicsRoom"); IFileManager::Get().MakeDirectory(*Directory,true);
 const FString Path=Directory/FString::Printf(TEXT("snapshot-%s-%llu.txt"),*FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")),static_cast<unsigned long long>(GFrameCounter));
 FString Text=FString::Printf(TEXT("valid=%d stopped=%d initial=%g thermal=%g kinetic=%g potential=%g fracture=%g magic=%g external=%g loss=%g residual=%g J\n"),Ledger.bValid,bInvalid,Ledger.InitialJ,Ledger.ThermalJ,Ledger.KineticJ,Ledger.PotentialJ,Ledger.FractureJ,Ledger.MagicJ,Ledger.ExternalJ,Ledger.LossJ,Ledger.ResidualJ);
 Text+=FString::Printf(TEXT("F5_enabled=%d ownership: magic=cast/fracture external=drag fracture=creation loss=explicit; charge!=J angular=rigid-spin-contact-F4\n"),bSourceSinkDiagnostics);
 Text+=FString::Printf(TEXT("native_allocation attempts=%llu denied=%llu native_publication attempts=%llu denied=%llu last_reason=%s\n"),NativeAllocationAttempts,NativeAllocationDenied,NativePublicationAttempts,NativePublicationDenied,NativeLastGateReason.IsEmpty()?TEXT("none") : *NativeLastGateReason);
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item)) Text+=Item->DiagnosticSummary()+TEXT("\n\n");
 const bool Saved=FFileHelper::SaveStringToFile(Text,*Path);
 UE_LOG(LogTemp,Log,TEXT("PHYSROOM snapshot saved=%d path=%s"),Saved,*Path);
}
void ARunePhysicsTestRoom::EndPlay(const EEndPlayReason::Type Reason)
{
 check(IsInGameThread());
 RuneRoomGeneratedLifecycle::RequestMaintenance();
 bSourceOwnersRevoked=true;
 if(URunePhysicsSceneSubsystem* Scene=GetWorld()?GetWorld()->GetSubsystem<URunePhysicsSceneSubsystem>():nullptr)
 {
  for(const auto& Pair:SceneBodyHandles)
  { FString Error; Scene->Revoke(Pair.Value,Error); }
 }
 SceneBodyHandles.Reset();
 if(BoundaryOwnerSlot!=INDEX_NONE)
 {
  if(auto* RetainedBoundary=RuneRoomGeneratedLifecycle::Bank().Get(BoundaryOwnerSlot)) RetainedBoundary->Cancel();
  BoundaryOwnerSlot=INDEX_NONE;
 }
 // Revoke payer handles before native cancellation or callback-bearing teardown.
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item)) RevokeItemCastAuthority(*Item);
 Funding.RevokeAllNoNotify();
 for(int32 I=0; I<128; ++I) { SourceOwners[I].Reset(); SourceOwnerGenerations[I]=0; }
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item)) Item->CancelRoomSource();
 if(FractureDispatch && RuneRoomGeneratedLifecycle::Bank().Get(FractureDispatchSlot)==FractureDispatch)
 { FractureDispatch->Cancel(); }
 FractureDispatch=nullptr; FractureDispatchSlot=INDEX_NONE;
 SourceBudget.Reset();
 for(ARunePhysicsTestItem* Item:Items) if(IsValid(Item)) Item->Destroy();
 Items.Reset(); Dragged.Reset(); bSourceSinkDiagnostics=false; Super::EndPlay(Reason);
}

void ARunePhysicsTestRoom::ExitRoom()
{
 if(Controller.IsValid() && Controller->GetPawn()) { Controller->GetPawn()->SetActorLocation(ReturnLocation,false); Controller->SetControlRotation(ReturnRotation); }
 ReleaseDrag(); bSourceSinkDiagnostics=false;
 Snapshot(); Destroy();
}

bool ARunePhysicsTestRoom::PumpSourcePreparation()
{
 const bool bTraceSourcePump=CVarPhysicsRoomSourcePumpTrace.GetValueOnGameThread()!=0;
 static int64 DiagPumpCalls=0; const int64 DiagCall=bTraceSourcePump ? ++DiagPumpCalls : 0;
 if(bTraceSourcePump && (DiagCall<=24 || (DiagCall%256)==0))
 { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_ROOM_PUMP call=%lld thread=%u cursor=%d/%d remaining=%d ready=%d"),DiagCall,FPlatformTLS::GetCurrentThreadId(),SourceCursor,Items.Num(),RuneRoomVoxelSource::PumpUnits,bSourcesReady); GLog->Flush(); }
 int32 Remaining=RuneRoomVoxelSource::PumpUnits;
 while(Remaining>0 && SourceCursor<Items.Num())
 {
  ARunePhysicsTestItem* Item=Items[SourceCursor];
  if(!IsValid(Item)) { bInvalid=true; return false; }
  if(Item->IsRoomSourceReady()) { ++SourceCursor; --Remaining; continue; }
  FString Error;
  if(!Item->HasRoomSourcePending())
  {
   --Remaining;
   if(!Item->BeginRoomSource(SourceBudget.ToSharedRef(),Error))
   {
    Item->SetDiagnostic(ERunePhysicsTestItemError::InvalidGeometry,Error,TEXT("source readiness blocked; no substitute/cost"));
    for(ARunePhysicsTestItem* Other:Items) if(IsValid(Other)) Other->CancelRoomSource();
    bInvalid=true; return false;
   }
   continue;
  }
  // A moments record is atomic at CellWork. Do not call a pending room source
  // with a tail smaller than that record: preparation correctly returns Used=0
  // for the unspendable tail, which this caller otherwise mistakes for failure.
  if(Remaining<RuneRoomSourceMoments::CellWork) break;
  int32 Used=0;
  static int64 DiagItemPumpCalls=0; const int64 DiagItemPump=bTraceSourcePump ? ++DiagItemPumpCalls : 0;
  const bool bTraceItemPump=bTraceSourcePump && (DiagItemPump<=8 || (DiagItemPump%256)==0);
  const int32 DiagRemaining=Remaining;
  const double DiagItemStart=bTraceItemPump?FPlatformTime::Seconds():0.0;
  if(bTraceItemPump)
  { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_ROOM_ITEM_PUMP phase=begin call=%lld cursor=%d remaining=%d ready=%d pending=%d t=%.3f"),DiagItemPump,SourceCursor,DiagRemaining,Item->IsRoomSourceReady()?1:0,Item->HasRoomSourcePending()?1:0,DiagItemStart); GLog->Flush(); }
  const bool bItemPumpOk=Item->PumpRoomSource(Remaining,Used,Error);
  if(bTraceItemPump)
  { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_ROOM_ITEM_PUMP phase=return call=%lld ok=%d used=%d remaining=%d ready=%d pending=%d dt-ms=%.3f error=%s"),DiagItemPump,bItemPumpOk?1:0,Used,DiagRemaining,Item->IsRoomSourceReady()?1:0,Item->HasRoomSourcePending()?1:0,(FPlatformTime::Seconds()-DiagItemStart)*1000.0,*Error); GLog->Flush(); }
  if(!bItemPumpOk)
  {
   Item->SetDiagnostic(ERunePhysicsTestItemError::InvalidGeometry,Error,TEXT("certification failed; clock never started"));
   for(ARunePhysicsTestItem* Other:Items) if(IsValid(Other)) Other->CancelRoomSource();
   bInvalid=true; return false;
  }
  if(Used==0 && Item->RoomLoadHandle && !Item->RoomLoadHandle->HasLoadCompleted()) return false;
  if(Used<=0 || Used>Remaining) { bInvalid=true; return false; }
  Remaining-=Used;
 }
 if(SourceCursor==Items.Num())
 {
  bSourcesReady=true; Accumulator=0; bClockStarted=false;
  RecomputeLedger(); Ledger.InitialJ=Ledger.ThermalJ+Ledger.KineticJ+Ledger.PotentialJ; Ledger.Reconcile();
 }
 if(bTraceSourcePump && (DiagCall<=24 || (DiagCall%256)==0))
 { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_ROOM_PUMP_RETURN call=%lld cursor=%d/%d remaining=%d ready=%d t=%.3f"),DiagCall,SourceCursor,Items.Num(),Remaining,bSourcesReady?1:0,FPlatformTime::Seconds()); GLog->Flush(); }
 return bSourcesReady;
}

// No dispatch/payment here; F2c owns the transaction consumer.
bool ARunePhysicsTestRoom::QueueCertifiedFracture(ARunePhysicsTestItem& Item,double ProposedEnergyJ)
{
 check(IsInGameThread());
 if(FractureDispatch && RuneRoomGeneratedLifecycle::Bank().Get(FractureDispatchSlot)!=FractureDispatch)
 { FractureDispatch=nullptr; FractureDispatchSlot=INDEX_NONE; }
 if(IsStopped() || bStepInProgress || !HasAuthority() || RuneRoomGeneratedLifecycle::Bank().ClockStopped() ||
    !SourceBudget || !Item.bActive || !Item.IsRoomSourceReady() || Item.FractureDepth>=Item.MaxFractureDepth ||
    !FMath::IsFinite(ProposedEnergyJ) || ProposedEnergyJ<Item.FractureCost() || !Item.CertifiedSource || !Item.RoomCells ||
    !Item.bCastContextValid || Item.CastContextGeneration!=Item.RoomSourceGeneration) return false;
 if(!FractureDispatch)
 {
  RuneRoomSparseVoxel::FReservation Charge;
  if(SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,sizeof(FRuneRoomFractureDispatch)+
      sizeof(RuneRoomSparseFracture::FQueue)+2*sizeof(RuneRoomSparseFracture::FJob)+
      4*RuneRoomSparseVoxel::AllocationAllowance,Charge)!=RuneRoomSparseVoxel::EResult::Ok) return false;
  auto DispatchOwner=MakeUnique<FRuneRoomFractureDispatch>(*this,SourceBudget.ToSharedRef()); DispatchOwner->Charge=MoveTemp(Charge);
  auto* Native=DispatchOwner.Get(); TUniquePtr<RuneRoomGeneratedLifecycle::IOwner> Base=MoveTemp(DispatchOwner);
  FractureDispatchSlot=RuneRoomGeneratedLifecycle::Bank().Admit(Base);
  if(FractureDispatchSlot==INDEX_NONE) return false;
  FractureDispatch=Native;
 }
 if(FractureDispatch->bShutdown) return false;
 RuneRoomSparseFracture::FInput Input;
 Input.Snapshot=Item.RoomCells; Input.RootCertificate=Item.CertifiedSource;
 Input.Materials=Item.CertifiedSource->GetMaterials();
 Input.OriginM=FVector(Item.CertifiedSource->GetCanonicalLatticeSI().OriginMeters());
 Input.CellSizeM=FVector(Item.CertifiedSource->GetCanonicalLatticeSI().CellSizeMeters());
 if(!Item.CertifiedSource->ValidateFracture(Input.Snapshot,Input.Materials,Input.OriginM,Input.CellSizeM)) return false;
 const FIntVector D=Input.Snapshot->Dimensions();
 // Actual cast hit is sealed in source-local meters for continued parent motion.
 if(!SelectFractureRegion(D,Input.OriginM,Input.CellSizeM,
      Item.CastHitLocalM,Input.Min,Input.Max)) return false;
 const double CreationAuthorizationJ=RuneRoomSI::CastBudgetJ*.25;
 Input.Seed=NextFractureOrdinal+1; Input.ProposedEnergyJ=FMath::Min(ProposedEnergyJ,CreationAuthorizationJ); Input.bPreserveCells=true;
 const uint64 Credit=Funding.Hold(CreationAuthorizationJ); if(!Credit) return false;
 if(!Funding.Bind(Credit)) { Funding.Cancel(Credit); return false; }
 if(NextPhysicalTransactionId==MAX_uint64) { Funding.Cancel(Credit); return false; }
 Input.PhysicalTransactionId=++NextPhysicalTransactionId; // burned on every later rejection/replay
 if(!IssueFractureRequest(Item,Input)) { Funding.Cancel(Credit); return false; }
 Input.Ticket->FundingId=Credit; Input.Ticket->PhysicalTransactionId=Input.PhysicalTransactionId; Input.Ticket->HitLocalM=Item.CastHitLocalM;
 Input.Ticket->DirectionLocal=Item.CastDirectionLocal;
 if(!FractureDispatch->Admit(Item,Input)) { Funding.Cancel(Credit); return false; }
 return true;
}
void ARunePhysicsTestRoom::PumpFractureRequests()
{
 if(!FractureDispatch) return;
 if(RuneRoomGeneratedLifecycle::Bank().Get(FractureDispatchSlot)!=FractureDispatch)
 { FractureDispatch=nullptr; FractureDispatchSlot=INDEX_NONE; return; }
 if(FractureDispatch->bShutdown) { FractureDispatch=nullptr; return; }
 FractureDispatch->PumpFixed();
 if(FractureDispatch->bShutdown) FractureDispatch=nullptr;
}
bool ARunePhysicsTestRoom::IssueFractureRequest(ARunePhysicsTestItem& Item, RuneRoomSparseFracture::FInput& Input)
{
 if(bPublicationExcluded || bStepInProgress || RuneRoomGeneratedLifecycle::Bank().ClockStopped()) return false;
 check(IsInGameThread());
 using namespace RuneRoomSparseFracture;
 uint64 Enrollment=0;
#if WITH_DEV_AUTOMATION_TESTS
 if(Input.bUncertifiedFixtureForTest) return false; // synthetic flag can never obtain production authority
#endif
 if(Input.bWater || Input.bProtectedShell || !Input.bPreserveCells || !RequestFieldsValid(Input)) return false;
 if(Item.FractureDepth>=Item.MaxFractureDepth || Input.Ticket || NextFractureOrdinal==MAX_uint64 || !GetFracturableSourceGeneration(Item,Enrollment) ||
    !Input.RootCertificate || !Input.RootCertificate->IsIssuedFor(*this,Item) ||
    !Input.RootCertificate->ValidateFracture(Input.Snapshot,Input.Materials,Input.OriginM,Input.CellSizeM)) return false;
 int32 Slot=INDEX_NONE;
 for(int32 I=0; I<2; ++I)
 {
  const auto Existing=FractureTickets[I].Pin();
  if(!Existing || Existing->bConsumed) { Slot=I; break; } // retained seal is not a live admission ticket
 }
 if(Slot==INDEX_NONE || !SourceBudget || !Input.Snapshot->UsesBudget(SourceBudget.ToSharedRef())) return false;
 RuneRoomSparseVoxel::FReservation Charge;
 if(SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,sizeof(FRequestTicket)+RuneRoomSparseVoxel::AllocationAllowance,Charge)!=RuneRoomSparseVoxel::EResult::Ok) return false;
 if(!FractureNamespace.IsValid()) FractureNamespace=FGuid::NewGuid();
 if(!FractureNamespace.IsValid()) return false;
 TSharedPtr<FRequestTicket> Ticket=MakeShareable(new FRequestTicket());
 Input.RequestOrdinal=++NextFractureOrdinal; // burned forever, including subsequent failures
 Ticket->PhysicalTransactionId=Input.PhysicalTransactionId;
 Ticket->Charge=MoveTemp(Charge); Ticket->Room=this; Ticket->Item=&Item;
 Ticket->Enrollment=Enrollment; Ticket->ItemGeneration=Item.RoomSourceGeneration;
 Ticket->Revision=Input.Snapshot->Revision(); Ticket->Namespace=FractureNamespace;
 Ticket->Bound=Input; Ticket->Bound.Ticket.Reset();
 Input.Ticket=Ticket; FractureTickets[Slot]=Ticket;
 return true;
}

void ARunePhysicsTestRoom::PumpGeneratedVisuals()
{
 int32 Mesh=4096,Completions=4,Cpu=4096; uint32 Upload=RuneRoomRenderAdapter::UploadBlockBytes; bool Async=true;
 if(FractureDispatch && RuneRoomGeneratedLifecycle::Bank().Get(FractureDispatchSlot)==FractureDispatch && !FractureDispatch->bShutdown)
  FractureDispatch->PumpRender(Mesh,Completions,Cpu,Upload,Async);
 const int32 Count=FMath::Min(Items.Num(),128);
 if(Count==0) return;
 const int32 Start=GeneratedFrameCursor%Count;
 for(int32 N=0;N<Count;++N)
 {
  auto* Item=Items[(Start+N)%Count].Get();
  const bool HadAsync=Async;
  if(IsValid(Item)) Item->PumpGeneratedVisual(Mesh,Completions,Cpu,Upload,Async);
  // Persist successor of the actual async consumer, not an arbitrary ordinary
  // Item. Skipping non-generated Items must not repeatedly favor the same owner.
  if(HadAsync && !Async) GeneratedFrameCursor=(Start+N+1)%Count;
 }
 if(Async) GeneratedFrameCursor=(Start+1)%Count;
}
bool ARunePhysicsTestRoom::TraceRoomVisibility(const FVector& StartCm,const FVector& EndCm,
 const FCollisionQueryParams& Params,ARunePhysicsTestItem*& Item,double& DistanceCm,
 FVector& Normal,uint32& MaterialKey) const
{
 if(bPublicationExcluded) { Item=nullptr; DistanceCm=0; Normal=FVector::ZeroVector; MaterialKey=0; return false; }
 FHitResult Ordinary; const bool HasOrdinary=GetWorld()->LineTraceSingleByChannel(Ordinary,StartCm,EndCm,ECC_Visibility,Params);
 const double Length=(EndCm-StartCm).Size(); double Best=HasOrdinary ? Ordinary.Time : 1;
 bool Hit=HasOrdinary; Item=HasOrdinary ? Cast<ARunePhysicsTestItem>(Ordinary.GetActor()) : nullptr;
 Normal=HasOrdinary ? Ordinary.ImpactNormal : FVector::ZeroVector; MaterialKey=0;
 // Bounded128 originals/descendants; nearest ordinary blocking hit wins ties.
 for(int32 N=0;N<FMath::Min(Items.Num(),128);++N) if(IsValid(Items[N]))
 {
  double T=0; FVector Nrm; uint32 Key=0;
  if(Items[N]->TraceGeneratedVisibility(StartCm,EndCm,T,Nrm,Key) && T>=0 && T<=1 && (!Hit || T<Best))
  { Hit=true; Best=T; Item=Items[N]; Normal=Nrm; MaterialKey=Key; }
 }
 DistanceCm=Best*Length; return Hit;
}

#include "RuneRoomDescendantIssuance.Test.inl"

bool ARunePhysicsTestRoom::SelectFractureRegion(const FIntVector& D,const FVector& Origin,
 const FVector& Size,const FVector& Impact,FIntVector& Min,FIntVector& Max)
{
 if(D.X<=0 || D.Y<=0 || D.Z<=0 || !RuneRoomSI::VectorFinite(Origin) || !RuneRoomSI::VectorFinite(Size) ||
    !RuneRoomSI::VectorFinite(Impact) || Size.X<=0 || Size.Y<=0 || Size.Z<=0) return false;
 const FVector P=(Impact-Origin)/Size;
 for(int32 A=0;A<3;++A)
 {
  // Clamp before integer conversion; far-away finite impacts can exceed int32.
  if(!FMath::IsFinite(P[A])) return false;
  const int32 Center=FMath::FloorToInt(FMath::Clamp(double(P[A]),0.0,double(D[A]-1)));
  Min[A]=FMath::Clamp(Center-7,0,FMath::Max(0,D[A]-16)); Max[A]=FMath::Min(D[A]-1,Min[A]+15);
 }
 return RuneRoomSparseFracture::CandidateCountAllowed(int64(Max.X-Min.X+1)*(Max.Y-Min.Y+1)*(Max.Z-Min.Z+1));
}
bool ARunePhysicsTestRoom::RebaseFractureTransfer(FRuneRoomFractureTransfer& Transfer) const
{
 using namespace RuneRoomRigidBody;
 auto* P=Transfer.Parent;
 if(!P || !Transfer.Result || Transfer.Result->RemovedCount!=0 || Transfer.Count<2 || Transfer.Count>MaxBodies ||
    !P->ReadRigidBody(Transfer.ParentBefore) || !FMath::IsFinite(P->TemperatureK) || P->TemperatureK<0 ||
    !FMath::IsFinite(P->ChargeGameplay)) return false;
 FBody ChildBodies[MaxBodies]; EFailure Failure; FVector3d W;
 if(!Omega(Transfer.ParentBefore.Mass,Transfer.ParentBefore.State,W,Failure)) return false;
 double HeatRemaining=P->ThermalEnergy(),ChargeRemaining=P->ChargeGameplay;
 for(int32 I=0;I<Transfer.Count;++I)
 {
  auto* C=Transfer.Children[I]; if(!C || !C->bRigidCertified) return false;
  ChildBodies[I].Mass=C->RigidMass; auto& S=ChildBodies[I].State; S=Transfer.ParentBefore.State;
  const FVector3d R=S.QBodyToWorld.RotateVector(C->RigidMass.COMLocalM-P->RigidMass.COMLocalM);
  S.COMWorldM+=R; S.VelocityMs+=FVector3d::CrossProduct(W,R);
  FTensor WorldI; if(!RotateTensor(C->RigidMass.BodyInertia,S.QBodyToWorld,WorldI,Failure)) return false;
  S.AngularMomentumWorld=WorldI.Apply(W);
  const double Capacity=C->Capacity(); if(!FMath::IsFinite(Capacity) || Capacity<=0) return false;
  const double Heat=I==Transfer.Count-1?HeatRemaining:Capacity*P->TemperatureK;
  const double Charge=I==Transfer.Count-1?ChargeRemaining:P->ChargeGameplay*C->MassKg/P->MassKg;
  HeatRemaining-=Heat; ChargeRemaining-=Charge;
  Transfer.States[I]=S; Transfer.PositionM[I]=FVector(S.COMWorldM); Transfer.VelocityMs[I]=FVector(S.VelocityMs);
  Transfer.TemperatureK[I]=Heat/Capacity; Transfer.ChargeGameplay[I]=Charge;
 }
 double Credit=0;
 // Debit is bounded by separately held cast authorization, never minted by the kernel.
 if(!Transfer.FundingId || !Funding.Credit(Transfer.FundingId,Credit) ||
    Transfer.Result->FractureWorkJ<0 || Transfer.Result->FractureWorkJ>Credit) return false;
 if(!Funding.Settlement(Transfer.FundingId,Transfer.Result->FractureWorkJ,
     Transfer.SourceDebitJ,Transfer.LossJ)) return false;
 FChannels Channels; Channels.FractureJ=Transfer.Result->FractureWorkJ;
 Channels.MagicJ=Transfer.SourceDebitJ; Channels.LossJ=Transfer.LossJ;
 FTransferDiagnostics Diagnostics;
 if(!ValidateTransfer(Transfer.ParentBefore,ChildBodies,Transfer.Count,nullptr,0,Channels,
    Transfer.ParentBefore.State.COMWorldM,FVector3d(0,0,-RuneRoomSI::Gravity),Diagnostics,Failure)) return false;
 Transfer.Rotation=FQuat(Transfer.ParentBefore.State.QBodyToWorld);
 return true;
}

bool ARunePhysicsTestRoom::DispatchAuthenticatedCast(URuneCasterComponent& Caster,ARunePhysicsTestItem& Item,
 const TArray<FRune>& Chain,const FRuneCastContext& Context,bool& Immediate,bool& Admitted)
{
 Immediate=false; Admitted=false;
 if(AuthenticatedCaster.IsValid() || IsStopped() || bStepInProgress || !HasAuthority() ||
    Item.Room!=this || !Caster.RoomReservationMatches(*this,Item)) return false;
 const uint64 Id=Caster.RoomReservationId;
 TWeakObjectPtr<URuneCasterComponent> Weak=&Caster;
 if(!Funding.Begin(RuneRoomSI::CastBudgetJ,
     [Weak,Id]() { return Weak.IsValid() && Weak->PayRoomReservation(Id); },
     [Weak,Id]() { if(Weak.IsValid()) Weak->CancelRoomReservation(Id); },&Caster,Id)) return false;
 AuthenticatedCaster=&Caster; AuthenticatedCastId=Id;
 const auto Outcome=Item.ApplyRoomCast(Chain,Context);
 Immediate=Item.bCastImmediateEffect; Admitted=Item.bCastAdmission;
 Item.bCastContextValid=false; AuthenticatedCaster.Reset(); AuthenticatedCastId=0; Funding.End();
 return !Outcome.bRejected;
}
bool ARunePhysicsTestRoom::PayCastSource()
{
 return AuthenticatedCaster.IsValid() && AuthenticatedCastId &&
     AuthenticatedCaster->PayRoomReservation(AuthenticatedCastId);
}

bool ARunePhysicsTestRoom::CommitImmediateCastSource(double J)
{
 RuneRoomCastFunding::FBank::FPreparedSpend PreparedSI;
 auto* Caster=AuthenticatedCaster.Get();
 if(!Caster || !AuthenticatedCastId || !Funding.PrepareSpend(J,PreparedSI) ||
    !Caster->PrepareRoomPayment(AuthenticatedCastId)) return false;
 // Both candidates checked before either account mutates. No allocations, engine
 // setters, delegates or other callback-bearing operations within this GT boundary.
 Caster->CommitRoomPaymentNoNotify();
 Funding.CommitSpendNoNotify(PreparedSI);
 return true;
}

bool ARunePhysicsTestRoom::GetCastOwnerGeneration(const ARunePhysicsTestItem& Item,uint64& Generation) const
{
 Generation=0;
 if(bSourceOwnersRevoked || !HasAuthority() || !IsValid(&Item) ||
    Item.GetOwner()!=this || Item.Room!=this || !Item.bActive || !Items.Contains(&Item)) return false;
 for(int32 I=0;I<128;++I) if(SourceOwners[I].Get()==&Item && !HiddenSourceOwners[I] &&
    SourceOwnerMaterials[I]==Item.Material && SourceOwnerGenerations[I])
 { Generation=SourceOwnerGenerations[I]; return true; }
 return false;
}

void ARunePhysicsTestRoom::RevokeCastAuthority(URuneCasterComponent& Caster,uint64 Id)
{
 Funding.RevokeAuthority(&Caster,Id);
 if(AuthenticatedCaster.Get()==&Caster && AuthenticatedCastId==Id)
 { AuthenticatedCaster.Reset(); AuthenticatedCastId=0; }
 // Funding Credit now fails synchronously. Native owners are not released here.
 RuneRoomGeneratedLifecycle::RequestMaintenance();
}
void ARunePhysicsTestRoom::RevokeItemCastAuthority(ARunePhysicsTestItem& Item)
{
 if(!GetWorld()) return;
 for(TActorIterator<AActor> It(GetWorld());It;++It)
  if(auto* Caster=It->FindComponentByClass<URuneCasterComponent>())
   if(Caster->ReservedRoom.Get()==this && Caster->ReservedItem.Get()==&Item)
   { Caster->bRoomPaid=false; Caster->CancelRoomReservation(Caster->RoomReservationId); }
}
