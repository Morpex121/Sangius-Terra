#include "RuneRoomSourcePreparation.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"

namespace RuneRoomSourcePreparation
{
namespace
{
bool ValidCanonicalLattice(const RuneRoomVoxelSource::FCanonicalLatticeSI& Lattice,
    const RuneRoomSparseVoxel::FSource& Snapshot)
{
    const FIntVector& D=Lattice.Dimensions();
    const FVector3d O=Lattice.OriginMeters(), S=Lattice.CellSizeMeters();
    return Snapshot && Lattice.Version()==RuneRoomVoxelSource::CanonicalLatticeVersion &&
        D==Snapshot->Dimensions() && D.X>0 && D.Y>0 && D.Z>0 &&
        D.X<=RuneRoomVoxelSource::MaxVoxelDimension && D.Y<=RuneRoomVoxelSource::MaxVoxelDimension &&
        D.Z<=RuneRoomVoxelSource::MaxVoxelDimension &&
        FMath::IsFinite(O.X) && FMath::IsFinite(O.Y) && FMath::IsFinite(O.Z) &&
        FMath::IsFinite(S.X) && FMath::IsFinite(S.Y) && FMath::IsFinite(S.Z) &&
        S.X>0 && S.Y>0 && S.Z>0;
}
bool SameCanonicalLattice(const RuneRoomVoxelSource::FCanonicalLatticeSI& A,
    const RuneRoomVoxelSource::FCanonicalLatticeSI& B)
{
    if (A.Version()!=B.Version() || A.Dimensions()!=B.Dimensions()) { return false; }
    for (int32 Axis=0; Axis<3; ++Axis)
    {
        if (A.OriginWord(Axis)!=B.OriginWord(Axis) || A.SizeWord(Axis)!=B.SizeWord(Axis)) { return false; }
    }
    return true;
}
bool SameProfile(const FRuneRoomMaterial& A, const FRuneRoomMaterial& B)
{
    return A.Valid() && B.Valid() && A.Density==B.Density && A.SpecificHeat==B.SpecificHeat &&
        A.Conductivity==B.Conductivity && A.Friction==B.Friction && A.Restitution==B.Restitution &&
        A.FractureJ==B.FractureJ;
}
}
const TCHAR* FractureValidationFailureName(EFractureValidationFailure Failure)
{
    switch (Failure)
    {
    case EFractureValidationFailure::NotIssued: return TEXT("NotIssued");
    case EFractureValidationFailure::OwnerMismatch: return TEXT("OwnerMismatch");
    case EFractureValidationFailure::GenerationMismatch: return TEXT("GenerationMismatch");
    case EFractureValidationFailure::ItemGenerationMismatch: return TEXT("ItemGenerationMismatch");
    case EFractureValidationFailure::SourceInvalidated: return TEXT("SourceInvalidated");
    case EFractureValidationFailure::CurrentStateReadFailed: return TEXT("CurrentStateReadFailed");
    case EFractureValidationFailure::CurrentGeneratedMismatch: return TEXT("CurrentGeneratedMismatch");
    case EFractureValidationFailure::CurrentSourceMeshMismatch: return TEXT("CurrentSourceMeshMismatch");
    case EFractureValidationFailure::CurrentMaterialMismatch: return TEXT("CurrentMaterialMismatch");
    case EFractureValidationFailure::CurrentTransformMismatch: return TEXT("CurrentTransformMismatch");
    case EFractureValidationFailure::CurrentProfileMismatch: return TEXT("CurrentProfileMismatch");
    case EFractureValidationFailure::RegistryMismatch: return TEXT("RegistryMismatch");
    case EFractureValidationFailure::MassInvalid: return TEXT("MassInvalid");
    case EFractureValidationFailure::SnapshotMissing: return TEXT("SnapshotMissing");
    case EFractureValidationFailure::AccuracyUnverified: return TEXT("AccuracyUnverified");
    case EFractureValidationFailure::OriginalGeometryMissing: return TEXT("OriginalGeometryMissing");
    case EFractureValidationFailure::CandidateMissing: return TEXT("CandidateMissing");
    case EFractureValidationFailure::CandidateSnapshotMismatch: return TEXT("CandidateSnapshotMismatch");
    case EFractureValidationFailure::RootMismatch: return TEXT("RootMismatch");
    case EFractureValidationFailure::DimensionsMismatch: return TEXT("DimensionsMismatch");
    case EFractureValidationFailure::MappingMismatch: return TEXT("MappingMismatch");
    case EFractureValidationFailure::OriginNonFinite: return TEXT("OriginNonFinite");
    case EFractureValidationFailure::CellSizeNonFinite: return TEXT("CellSizeNonFinite");
    case EFractureValidationFailure::CellSizeNonPositive: return TEXT("CellSizeNonPositive");
    case EFractureValidationFailure::LatticeMismatch: return TEXT("LatticeMismatch");
    default: return TEXT("None");
    }
}

bool FCurrentState::MatchesSource(const FCurrentState& Other) const
{
    return bGenerated==Other.bGenerated &&
        (bGenerated ? (Generated.Valid() && Generated==Other.Generated && !SourceMesh.IsValid() && !Other.SourceMesh.IsValid()) :
            (SourceMesh.IsValid() && SourceMesh==Other.SourceMesh)) && Material==Other.Material &&
        SourceLocalToRigidCm.GetTranslation()==Other.SourceLocalToRigidCm.GetTranslation() &&
        SourceLocalToRigidCm.GetRotation()==Other.SourceLocalToRigidCm.GetRotation() &&
        SourceLocalToRigidCm.GetScale3D()==Other.SourceLocalToRigidCm.GetScale3D() && SameProfile(Profile,Other.Profile);
}
bool FCurrentState::MatchesRegistry(const RuneRoomSourceMaterial::FRegistry& Registry) const
{
    const auto Physical=Material==EMaterialType::Wood?RuneRoomSourceMaterial::EPhysical::Wood:
        Material==EMaterialType::Metal?RuneRoomSourceMaterial::EPhysical::Metal:RuneRoomSourceMaterial::EPhysical::Stone;
    if(Material!=EMaterialType::Wood && Material!=EMaterialType::Metal && Material!=EMaterialType::Stone) return false;
    for(int32 I=0; I<256; ++I)
    {
        RuneRoomSourceMaterial::FDeclaration D;
        if(Registry.Resolve(uint8(I),D)) return D.Physical==Physical && D.FractureId==uint32(Physical) && SameProfile(Profile,D.Profile);
    }
    return false;
}
bool FPreparedSource::HasCurrentMassProperties() const
{
    RuneRoomRigidBody::EFailure Failure;
    return ValidCanonicalLattice(CanonicalLatticeSI,Snapshot) &&
        MassCanonicalVersion==CanonicalLatticeSI.Version() &&
        SameCanonicalLattice(MassCanonicalLatticeSI,CanonicalLatticeSI) &&
        MassAlgorithmVersion==RuneRoomSourceMoments::Version &&
        MassSnapshotRevision==Snapshot->Revision() && MassMappingHash==Materials.MappingHash() &&
        RuneRoomRigidBody::ValidateMass(MassProperties,Failure);
}
bool FPreparedSource::IsIssuedFor(const ARunePhysicsTestRoom& Room, const ARunePhysicsTestItem& Item) const
{ return bRoomIssued && IssuingRoom.Get()==&Room && IssuingItem.Get()==&Item; }
bool FPreparedSource::OriginalSection(const FIntVector& Cell, uint64& Root, uint8& Section) const
{ return OriginalRoot && OriginalRoot->MaterialIdentity(Cell,Root,Section); }
EFractureValidationFailure FPreparedSource::ValidateFractureFailure(
    const RuneRoomSparseVoxel::FSource& Candidate,
    const RuneRoomSourceMaterial::FRegistry& Mapping, const FVector& OriginM,
    const FVector& CellSizeM) const
{
    check(IsInGameThread());
    uint64 CurrentGeneration=0;
    if (!bRoomIssued || !IssuingRoom.IsValid() || !IssuingItem.IsValid()) return EFractureValidationFailure::NotIssued;
    if (IssuingItem->GetOwner()!=IssuingRoom.Get()) return EFractureValidationFailure::OwnerMismatch;
    if (!IssuingRoom->GetFracturableSourceGeneration(*IssuingItem,CurrentGeneration)) return EFractureValidationFailure::GenerationMismatch;
    if (CurrentGeneration!=OwnerGeneration) return EFractureValidationFailure::GenerationMismatch;
    if (!ItemGeneration || IssuingItem->RoomSourceGeneration!=ItemGeneration) return EFractureValidationFailure::ItemGenerationMismatch;
    if (IssuingItem->bRoomSourceInvalidated) return EFractureValidationFailure::SourceInvalidated;
    FCurrentState Current;
    if (!IssuingItem->ReadCurrentRoomSourceState(Current)) return EFractureValidationFailure::CurrentStateReadFailed;
    if (Current.bGenerated!=IssuedState.bGenerated ||
        (Current.bGenerated && (!Current.Generated.Valid() || !(Current.Generated==IssuedState.Generated))))
    { return EFractureValidationFailure::CurrentGeneratedMismatch; }
    if (Current.bGenerated ? (Current.SourceMesh.IsValid() || IssuedState.SourceMesh.IsValid()) :
        (!Current.SourceMesh.IsValid() || Current.SourceMesh!=IssuedState.SourceMesh))
    { return EFractureValidationFailure::CurrentSourceMeshMismatch; }
    if (Current.Material!=IssuedState.Material) return EFractureValidationFailure::CurrentMaterialMismatch;
    if (Current.SourceLocalToRigidCm.GetTranslation()!=IssuedState.SourceLocalToRigidCm.GetTranslation() ||
        Current.SourceLocalToRigidCm.GetRotation()!=IssuedState.SourceLocalToRigidCm.GetRotation() ||
        Current.SourceLocalToRigidCm.GetScale3D()!=IssuedState.SourceLocalToRigidCm.GetScale3D())
    { return EFractureValidationFailure::CurrentTransformMismatch; }
    if (!SameProfile(Current.Profile,IssuedState.Profile)) return EFractureValidationFailure::CurrentProfileMismatch;
    if (!Current.MatchesRegistry(Materials)) return EFractureValidationFailure::RegistryMismatch;
    if (!HasCurrentMassProperties()) return EFractureValidationFailure::MassInvalid;
    if (!Snapshot) return EFractureValidationFailure::SnapshotMissing;
    if (!Accuracy.bVerified) return EFractureValidationFailure::AccuracyUnverified;
    if (!OriginalGeometry) return EFractureValidationFailure::OriginalGeometryMissing;
    if (!Candidate) return EFractureValidationFailure::CandidateMissing;
    if (Candidate!=Snapshot) return EFractureValidationFailure::CandidateSnapshotMismatch;
    if (!Candidate->HasRoot(OriginalRoot)) return EFractureValidationFailure::RootMismatch;
    if (Candidate->Dimensions()!=OriginalRoot->Dimensions()) return EFractureValidationFailure::DimensionsMismatch;
    if (!Mapping.ExactlyMatches(Materials)) return EFractureValidationFailure::MappingMismatch;
    if (OriginM.ContainsNaN()) return EFractureValidationFailure::OriginNonFinite;
    if (CellSizeM.ContainsNaN()) return EFractureValidationFailure::CellSizeNonFinite;
    if (CellSizeM.X<=0 || CellSizeM.Y<=0 || CellSizeM.Z<=0) return EFractureValidationFailure::CellSizeNonPositive;
    if (OriginM!=CanonicalLatticeSI.OriginMeters() || CellSizeM!=CanonicalLatticeSI.CellSizeMeters()) return EFractureValidationFailure::LatticeMismatch;
    return EFractureValidationFailure::None;
}
bool FPreparedSource::ValidateFracture(const RuneRoomSparseVoxel::FSource& Candidate,
    const RuneRoomSourceMaterial::FRegistry& Mapping, const FVector& OriginM, const FVector& CellSizeM) const
{
    return ValidateFractureFailure(Candidate,Mapping,OriginM,CellSizeM)==EFractureValidationFailure::None;
}
#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<const FPreparedSource> FPreparedSource::UncertifiedSentinelForTest()
{ return MakeShareable(new FPreparedSource()); }
#endif
bool FPreparation::BeginRoom(ARunePhysicsTestItem& Item, UStaticMesh* Mesh, const FTransform3f& Transform,
    const FString& Asset, EMaterialType Material, uint64 AssetRevision, FString& Error)
{
    check(IsInGameThread());
    if (!HasValidLifetime()) { Error=TEXT("native Preparation lifetime guard no longer valid"); return false; }
    auto* Room=Cast<ARunePhysicsTestRoom>(Item.GetOwner());
    uint64 Generation=0;
    if (!Room || !Room->GetFracturableSourceGeneration(Item,Generation) || !Item.RoomSourceGeneration || Item.Material!=Material)
    { return Fail(TEXT("room-owned nonwater item required for fracture issuance"),Error); }
    FCurrentState Current;
    if(!Item.ReadCurrentRoomSourceState(Current) || Current.SourceMesh.Get()!=Mesh ||
        Current.SourceLocalToRigidCm.GetTranslation()!=Transform.GetTranslation() ||
        Current.SourceLocalToRigidCm.GetRotation()!=Transform.GetRotation() ||
        Current.SourceLocalToRigidCm.GetScale3D()!=Transform.GetScale3D() ||
        !SameProfile(Current.Profile,FRuneRoomMaterial::For(Material)))
    { return Fail(TEXT("live item source frame/profile required"),Error); }
    if (!Begin(Mesh,Transform,Asset,Material,AssetRevision,Error)) return false;
    RequestedState=Current;
    RoomItem=&Item; RoomOwner=Room; OwnerGeneration=Generation; ItemGeneration=Item.RoomSourceGeneration;
    bRoomRequest=true; IssuedMaterial=Material; return true;
}
bool FPreparation::BeginGeneratedRoom(ARunePhysicsTestItem& Item,
    const RuneRoomSourceAdapter::FGeneratedDescriptor& Descriptor, const FTransform3f& Transform,
    EMaterialType Material, FString& Error)
{
    check(IsInGameThread());
    if (!HasValidLifetime()) { Error=TEXT("native Preparation lifetime guard no longer valid"); return false; }
    if (HasIntersectionDiagnostic()) { Error=TEXT("occupied diagnostic holder"); return false; }
    Cancel(); RetainedStatus={}; PreparationWork=0; Revision=Descriptor.Revision;
    if (!bPolicyValid) { return Fail(TEXT("invalid AESC policy"),Error); }
    auto* Room=Cast<ARunePhysicsTestRoom>(Item.GetOwner()); uint64 Generation=0;
    FCurrentState Current, Expected;
    Expected.bGenerated=true; Expected.Generated=Descriptor; Expected.SourceLocalToRigidCm=Transform;
    Expected.Material=Material; Expected.Profile=FRuneRoomMaterial::For(Material);
    if(!Room || !Room->GetFracturableSourceGeneration(Item,Generation) || !Item.RoomSourceGeneration ||
        Item.Material!=Material || !Item.ReadCurrentRoomSourceState(Current) ||
        !Current.MatchesSource(Expected))
    { return Fail(TEXT("live enrolled generated descriptor/frame/profile required"),Error); }
    if(Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,(bGuardedLifetime?0:sizeof(FPreparation))+sizeof(FPreparedSource)+
        (bGuardedLifetime?2:3)*RuneRoomSparseVoxel::AllocationAllowance,OwnerCharge)!=RuneRoomSparseVoxel::EResult::Ok)
    { return Fail(TEXT("generated preparation owner reservation"),Error); }
    RuneRoomSourceMaterial::FRegistry Registry;
    const FString Asset=FString::Printf(TEXT("room-generated-prism:%llu"),Descriptor.Revision);
    if(!Registry.Begin(Asset,Material,Error)) { return Fail(Error,Error); }
    Copier=MakeUnique<RuneRoomSourceAdapter::FCopier>();
    if(!Copier->BeginGenerated(Descriptor,Transform,Budget,Registry,Error)) { return Fail(Error,Error); }

    Revision=Descriptor.Revision; PreparationWork=0; bCacheHit=false;
    RequestedState=Current; RoomItem=&Item; RoomOwner=Room; OwnerGeneration=Generation;
    ItemGeneration=Item.RoomSourceGeneration; bRoomRequest=true; IssuedMaterial=Material;
    Status=EState::Copying; return true;
}
FPreparation::FPreparation(const TSharedRef<RuneRoomSparseVoxel::FBudget>& RoomBudget,
    const RuneRoomAescPolicy::FPolicy& Policy)
    : Budget(RoomBudget), RequestedPolicy(Policy), bPolicyValid(RuneRoomAescPolicy::Validate(Policy,FrozenPolicy)) {}
FPreparation::FPreparation(const TSharedRef<RuneRoomSparseVoxel::FBudget>& RoomBudget,
    RuneRoomVoxelSource::FNativeObjectGuard&& Guard, const RuneRoomAescPolicy::FPolicy& Policy)
    : FPreparation(RoomBudget,Policy)
{
    LifetimeGuard=MoveTemp(Guard);
    bGuardedLifetime=true;
    if (!LifetimeGuard.CanAdmit(Budget,sizeof(FPreparation)) || !LifetimeGuard.Bind(this,sizeof(FPreparation)) ||
        !LifetimeGuard.MatchesObject(Budget,sizeof(FPreparation),this))
    { UE_LOG(LogTemp,Fatal,TEXT("G1_PREPARATION_PRECONSTRUCTION_GUARD")); }
    LifetimeAdmission=LifetimeGuard.AdmissionIdentity();
#if WITH_DEV_AUTOMATION_TESTS
    RuneRoomVoxelSource::FNativeLifetimeScope::Record(RuneRoomVoxelSource::ENativeLifetimeEvent::ConstructPreparation,LifetimeGuard.Bytes(),Budget->Used(RuneRoomSparseVoxel::EPool::Voxel),this);
#endif
}
TUniquePtr<FPreparation> FPreparation::CreateGuarded(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
    const RuneRoomAescPolicy::FPolicy& Policy)
{
    RuneRoomVoxelSource::FNativeObjectGuard Guard;
    if (!Guard.Reserve(Budget,sizeof(FPreparation)) || !Guard.CanAdmit(Budget,sizeof(FPreparation))) { return nullptr; }
    return TUniquePtr<FPreparation>(new FPreparation(Budget,MoveTemp(Guard),Policy));
}
void FPreparation::DestroyGuarded(TUniquePtr<FPreparation>& Owner)
{
    if (!Owner) { return; }
    // Extract to a surviving local: release occurs AFTER destructor AND operator delete.
    auto Guard=MoveTemp(Owner->LifetimeGuard);
#if WITH_DEV_AUTOMATION_TESTS
    const void* Address=Owner.Get();
#endif
    Owner.Reset();
#if WITH_DEV_AUTOMATION_TESTS
    RuneRoomVoxelSource::FNativeLifetimeScope::Record(RuneRoomVoxelSource::ENativeLifetimeEvent::DeletePreparation,Guard.Bytes(),0,Address);
#endif
    Guard.Reset();
}
FPreparation::~FPreparation()
{
    Cancel(); RetainedDiagnostic.Discard();
#if WITH_DEV_AUTOMATION_TESTS
    RuneRoomVoxelSource::FNativeLifetimeScope::Record(RuneRoomVoxelSource::ENativeLifetimeEvent::DestroyPreparation,0,Budget->Used(RuneRoomSparseVoxel::EPool::Voxel),this);
#endif
    if (LifetimeGuard.Bytes()) { UE_LOG(LogTemp,Fatal,TEXT("G1_PREPARATION_DELETE_REQUIRES_GUARD_EXTRACTION")); }
}
bool FPreparation::HasValidLifetime() const
{
    return !bGuardedLifetime || (LifetimeAdmission==LifetimeGuard.AdmissionIdentity() &&
        LifetimeGuard.MatchesObject(Budget,sizeof(FPreparation),this));
}
bool FPreparation::HasIntersectionDiagnostic() const
{ return !RetainedDiagnostic.IsEmpty() || (Job && (Job->HasIntersectionDiagnostic() || Job->DiagnosticAdmission()==RuneRoomVoxelSource::EDiagnosticAdmission::Admitting)); }
bool FPreparation::RequestIntersectionDiagnostic(const RuneRoomVoxelSource::FIntersectionDiagnosticRequest& Request)
{
    if (!bGuardedLifetime || !HasValidLifetime() || IsActive() || HasIntersectionDiagnostic() ||
        DiagnosticRequest.Generation || !Request.Generation ||
        Request.Binding.Status() != RuneRoomVoxelSource::EDiagnosticBindingStatus::SuppliedUnverified) { return false; }
    DiagnosticRequest=Request; CapturedDiagnosticBinding=Request.Binding; return true;
}
bool FPreparation::TakeIntersectionDiagnostic(RuneRoomVoxelSource::FIntersectionDiagnosticHandle& Out)
{
    if (Job) { return Job->TakeIntersectionDiagnostic(Out); }
    if (!HasValidLifetime() || !Out.IsEmpty() ||
        !CapturedDiagnosticBinding.IsFrozenFixtureValidated() ||
        !RetainedDiagnostic.DetachSealed(DiagnosticRequest.Generation)) { return false; }
    Out=MoveTemp(RetainedDiagnostic); return true;
}
bool FPreparation::DiscardIntersectionDiagnostic()
{
    if (Job && !Job->DiscardIntersectionDiagnostic()) { return false; }
    RetainedDiagnostic.Discard(); DiagnosticRequest={}; CapturedDiagnosticBinding={}; return true;
}
void FPreparation::ResetJob()
{
    if (Job)
    {
        CaptureRuntimeStatus();
        Job->Cancel(); // Seal/preserve before destruction. Never export unbound wire.
        if (Job->HasIntersectionDiagnostic())
        {
            if (!RetainedDiagnostic.IsEmpty()) { UE_LOG(LogTemp,Fatal,TEXT("G1_PREPARATION_OCCUPIED_HOLDER")); }
            CapturedDiagnosticBinding=Job->DiagnosticBinding();
            RetainedDiagnostic=MoveTemp(Job->DiagnosticOwner);
        }
#if WITH_DEV_AUTOMATION_TESTS
        const void* Address=Job.Get();
#endif
        Job.Reset();
#if WITH_DEV_AUTOMATION_TESTS
        RuneRoomVoxelSource::FNativeLifetimeScope::Record(RuneRoomVoxelSource::ENativeLifetimeEvent::DeleteJob,JobGuard.Bytes(),Budget->Used(RuneRoomSparseVoxel::EPool::Voxel),Address);
#endif
    }
    JobGuard.Reset(); // deletion has completed
}
FRuntimeStatus FPreparation::RuntimeStatus() const
{
    FRuntimeStatus Out=RetainedStatus;
    Out.State=Status;
    if (!Out.bFailed)
    {
        Out.PreparationWork=PreparationWork; Out.Revision=Revision;
        Out.VoxelBytes=Budget->Used(RuneRoomSparseVoxel::EPool::Voxel);
        Out.RenderBytes=Budget->Used(RuneRoomSparseVoxel::EPool::Render);
        if (Job) { Out.SourceStage=Job->State(); Out.SourceError=Job->Error().Error; Out.Work=Job->Counters(); }
    }
    return Out;
}
void FPreparation::CaptureRuntimeStatus()
{ if (!RetainedStatus.bFailed) { RetainedStatus=RuntimeStatus(); } }
bool FPreparation::Fail(const FString& Reason, FString& Error, RuneRoomVoxelSource::EError SourceError)
{
    Error=Reason;
    if (!RetainedStatus.bFailed)
    {
        CaptureRuntimeStatus(); RetainedStatus.FailureState=Status; RetainedStatus.bFailed=true;
        if(SourceError!=RuneRoomVoxelSource::EError::None) RetainedStatus.SourceError=SourceError;
        FCString::Strncpy(RetainedStatus.FirstFailure,*Reason,UE_ARRAY_COUNT(RetainedStatus.FirstFailure));
    }
    Cancel(); Status=EState::Failed; return false;
}
bool FPreparation::Begin(UStaticMesh* Mesh, const FTransform3f& Transform, const FString& Asset,
    EMaterialType Material, uint64 AssetRevision, FString& Error)
{
    check(IsInGameThread());
    if (!HasValidLifetime()) { Error=TEXT("native Preparation lifetime guard no longer valid"); return false; }
    if (HasIntersectionDiagnostic()) { Error=TEXT("occupied diagnostic holder"); return false; }
    Cancel(); RetainedStatus={}; Revision=AssetRevision; PreparationWork=0; bCacheHit=false;
    if (!bPolicyValid) { return Fail(TEXT("invalid AESC policy"),Error); }
    if (!Revision) { return Fail(TEXT("current asset revision required; no stale-cache-only readiness"),Error); }
    if (Budget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,(bGuardedLifetime?0:sizeof(FPreparation))+sizeof(FPreparedSource)+
        (bGuardedLifetime?2:3)*RuneRoomSparseVoxel::AllocationAllowance,OwnerCharge)!=RuneRoomSparseVoxel::EResult::Ok)
    { return Fail(TEXT("shared preparation owner reservation"),Error); }
    RuneRoomSourceMaterial::FRegistry Registry;
    if (!Registry.Begin(Asset,Material,Error)) { return Fail(Error,Error); }
    Copier=MakeUnique<RuneRoomSourceAdapter::FCopier>();
    if (!Copier->Begin(Mesh,Transform,Budget,Registry,Error)) { return Fail(Error,Error); }

    Status=EState::Copying; return true;
}
void FPreparation::CaptureEffectiveSettingsAndKey()
{
    EffectiveSettings=Copier->Settings();
    EffectiveSettings.Policy=RuneRoomAescPolicy::AsPolicy(FrozenPolicy);
    // Preliminary declared-input geometry key, not the final selected-SI identity.
    // Even a raw cache hit must pass StartCertification before publication.
    Key={Revision,Copier->GeometryDigest(),RuneRoomVoxelSource::FSourceJob::HashSettings(
        EffectiveSettings,Copier->Input().LocalToWorld,0),Copier->Materials().MappingHash()};
}
bool FPreparation::StartCertification(const RuneRoomVoxelSource::FMeshInput& Input, FString& Error)
{
    if (!HasValidLifetime()) { Error=TEXT("native Preparation lifetime guard no longer valid"); return false; }
    if (!JobGuard.Reserve(Budget,sizeof(RuneRoomVoxelSource::FSourceJob)))
    { return Fail(TEXT("native Job preconstruction reservation"),Error); }
    Job=RuneRoomVoxelSource::FSourceJob::CreateGuarded(Budget,JobGuard);
    if (!Job) { return Fail(TEXT("native Job preconstruction admission"),Error); }
    if (DiagnosticRequest.Generation && !Job->RequestIntersectionDiagnostic(DiagnosticRequest))
    { return Fail(TEXT("guarded diagnostic request rejected"),Error); }
    RuneRoomVoxelSource::FSourceJob* Owner=nullptr;
    const auto R=Job->Begin(Budget,Input,EffectiveSettings,0,Owner);
    if (R.Error!=RuneRoomVoxelSource::EError::None) { return Fail(R.Detail,Error,R.Error); }
    Status=EState::Certifying; return true;
}
bool FPreparation::AdvanceCertificate(FString& Error)
{
    using namespace RuneRoomVoxelSource;
    RuneRoomVoxelSource::FResult R;
    switch (Job->State())
    {
    case EStage::TopologyReady:
        R=Job->BeginGeometryPreparation(MaxTriangleTests,FMath::Min(MaxBvhNodes,Copier->Input().Triangles.Num()*2-1)); break;
    case EStage::BvhReady:
        // Admission deliberately remains BvhReady until all paid records/setup finish.
        if (Job->DiagnosticAdmission()==EDiagnosticAdmission::Admitting) { return true; }
        R=Job->BeginIntersectionCertification(); break;
    case EStage::IntersectionCertified: R=Job->BeginContainmentCertification(); break;
    case EStage::ContainmentCertified: R=Job->BeginSurfaceMarking(); break;
    case EStage::SurfaceMarked: R=Job->BeginCellMembership(); break;
    case EStage::MembershipCertified: R=Job->BeginEmptyComponentFlood(); break;
    case EStage::FloodCertified: R=Job->BeginCertifiedPublication(); break;
    default: return true;
    }
    if (R.Error!=EError::None) { return Fail(R.Detail,Error,R.Error); }
    return true;
}
bool FPreparation::Pump(int32 Limit, int32& Used, FString& Error)
{
    check(IsInGameThread()); Used=0;
    if (!HasValidLifetime()) { Error=TEXT("native Preparation lifetime guard no longer valid"); return false; }
    if (Limit<=0 || Limit>RuneRoomVoxelSource::PumpUnits)
    { return Fail(TEXT("shared preparation pump limit"),Error); }
    while (Used<Limit && Status!=EState::Ready)
    {
        if (Status==EState::Moments && Limit-Used<RuneRoomSourceMoments::CellWork) { break; }
        const int64 Charge=Status==EState::Moments ? RuneRoomSourceMoments::CellWork : 1;
        int64 NextPreparationWork=0;
        if (!RuneRoomAescPolicy::TryCharge(PreparationWork,Charge,FrozenPolicy.AggregateLimit,NextPreparationWork))
        { return Fail(TEXT("preparation aggregate policy ceiling"),Error); }
        PreparationWork=NextPreparationWork;
        if (Status==EState::Copying)
        {
            int32 N=0;
            if (!Copier->Pump(1,N,Error)) { return Fail(Error,Error); }
            Used+=N;
            if (Copier->State()==RuneRoomSourceAdapter::EState::Ready)
            {
                CaptureEffectiveSettingsAndKey();
                Cache=MakeUnique<RuneRoomSourceCache::FTransfer>();
                FString CacheError;
                if (Cache->BeginRead(Key,Copier->Input(),Budget,CacheError)) { Status=EState::CacheReading; }
                else { Cache.Reset(); if (!StartCertification(Copier->Input(),Error)) { return false; } }
            }
        }
        else if (Status==EState::CacheReading)
        {
            int32 N=0; FString CacheError;
            if (!Cache->Pump(1,N,CacheError))
            { Used+=N; Cache.Reset(); if (!StartCertification(Copier->Input(),Error)) { return false; } continue; }
            Used+=N;
            if (Cache->State()==RuneRoomSourceCache::EState::Ready)
            { bCacheHit=true; if (!StartCertification(Cache->DecodedGeometry(),Error)) { return false; } }
        }
        else if (Status==EState::Certifying)
        {
            const auto Before=Job->State();
            const bool bArming=DiagnosticRequest.Generation && Before==RuneRoomVoxelSource::EStage::BvhReady &&
                Job->DiagnosticAdmission()==RuneRoomVoxelSource::EDiagnosticAdmission::None;
            const auto GrantAllowance=[&]()
            {
                if (!DiagnosticRequest.Generation) { return true; }
                const TCHAR* Refusal=nullptr;
                if (Job->GrantDiagnosticWrapperAllowance(PreparationWork,&Refusal)) { return true; }
                // Capture the exact rejecting predicate while Job/request still exist.
                return Fail(FString::Printf(TEXT("wrapper diagnostic allowance rejected: %s generation=%llu job-generation=%llu stage=%u admission=%u paid=%lld"),
                    Refusal?Refusal:TEXT("unspecified"),DiagnosticRequest.Generation,Job->DiagnosticGeneration(),
                    uint32(Job->State()),uint32(Job->DiagnosticAdmission()),PreparationWork),Error,
                    RuneRoomVoxelSource::EError::InvalidState);
            };
            // Arming spends this paid transition; admission starts on the NEXT paid call.
            if (bArming && !GrantAllowance()) { return false; }
            if (!AdvanceCertificate(Error)) { return false; }
            if (Job->State()!=Before || bArming) { ++Used; continue; }
            if (!GrantAllowance()) { return false; }
            const auto R=Job->Pump(1);
            Used+=int32(Job->Counters().PumpUnits);
            if (R.Error!=RuneRoomVoxelSource::EError::None) { return Fail(R.Detail,Error,R.Error); }
            if (Job->IsDone())
            {
                UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_JOB_DONE")); GLog->Flush();
                if (!Job->Snapshot() || !Job->AccuracyAudit().bVerified || Job->Support().OccupiedCells<=0)
                { return Fail(TEXT("immutable certified publication required"),Error); }
                UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_SNAPSHOT_OK cells=%lld cache-hit=%d"),Job->Support().OccupiedCells,bCacheHit?1:0); GLog->Flush();
                Cache.Reset();
                if (!bCacheHit)
                {
                    Cache=MakeUnique<RuneRoomSourceCache::FTransfer>();
                    FString CacheError;
                    const bool bBegin=Cache->BeginWrite(Key,Copier->Input(),Budget,CacheError);
                    UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_CACHE_BEGIN ok=%d error=%s"),bBegin?1:0,*CacheError); GLog->Flush();
                    if (bBegin) { Status=EState::CacheWriting; continue; }
                    Cache.Reset();
                }
                Status=EState::CacheWriting;
                UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_ISDONE_TAIL status=%u"),uint32(Status)); GLog->Flush();
            }
        }
        else if (Status==EState::CacheWriting)
        {
            { static int64 DiagCw=0; const int64 DiagC=++DiagCw;
              if (DiagC<=8 || (DiagC%64)==0)
              { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_CACHEWRITE n=%lld cache=%d state=%u used=%d"),DiagC,Cache?1:0,Cache?uint32(Cache->State()):0,Used); GLog->Flush(); } }
            if (Cache)
            {
                int32 N=0; FString CacheError;
                if (!Cache->Pump(1,N,CacheError)) { Cache.Reset(); }
                else if (Cache->State()!=RuneRoomSourceCache::EState::Ready) { Used+=N; continue; }
                Used+=N;
            }
            else { ++Used; }
            const auto* Canonical=Job->CanonicalLatticeSI();
            if (!Canonical || !ValidCanonicalLattice(*Canonical,Job->Snapshot()))
            { return Fail(TEXT("successful canonical SI lattice required for moments"),Error); }
            const FVector3d CellSizeM=Canonical->CellSizeMeters();
            const FVector3d CellZeroCenterM=Canonical->OriginMeters()+CellSizeM*.5;
            if (!MassJob.Begin(Job->Snapshot(),Copier->Materials(),CellZeroCenterM,CellSizeM))
            { return Fail(TEXT("staged source moments admission"),Error); }
            UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_MOMENTS_BEGIN")); GLog->Flush();
            Status=EState::Moments;
        }
        else if (Status==EState::Moments)
        {
            int32 N=0;
            static int64 DiagMo=0; const int64 DiagM=++DiagMo;
            const bool bTraceMoments=DiagM<=64 || (DiagM%256)==0;
            const double DiagMomentsStart=bTraceMoments?FPlatformTime::Seconds():0.0;
            if(bTraceMoments)
            { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_MOMENTS phase=begin n=%lld used=%d ready=%d status=%u work=%lld t=%.3f"),DiagM,Used,MassJob.Ready()?1:0,uint32(Status),PreparationWork,DiagMomentsStart); GLog->Flush(); }
#if WITH_DEV_AUTOMATION_TESTS
            ++MomentsPumpCallsForTest;
#endif
            const bool bMomentsOk=MassJob.Pump(RuneRoomSourceMoments::CellWork,N);
            if(bTraceMoments)
            { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_MOMENTS phase=return n=%lld ok=%d used=%d ready=%d status=%u work=%lld dt-ms=%.3f"),DiagM,bMomentsOk?1:0,N,MassJob.Ready()?1:0,uint32(Status),PreparationWork,(FPlatformTime::Seconds()-DiagMomentsStart)*1000.0); GLog->Flush(); }
            Used+=N;
            if (!bMomentsOk) { return Fail(TEXT("staged exact source moments failed"),Error); }
            if (N!=RuneRoomSourceMoments::CellWork)
            { return Fail(TEXT("preparation moments record contract"),Error); }
            if (!MassJob.Ready()) { continue; }
            if(bTraceMoments)
            { UE_LOG(LogTemp,Warning,TEXT("PHYSROOM_PREP_MOMENTS phase=ready n=%lld"),DiagM); GLog->Flush(); }
            // Revalidate actual owner at publication, after asynchronous acquisition/certification.
            auto* Owner=RoomItem.IsValid()?Cast<ARunePhysicsTestRoom>(RoomItem->GetOwner()):nullptr;
            uint64 CurrentGeneration=0;
            if (bRoomRequest && (!RoomItem.IsValid() || !Owner || Owner!=RoomOwner.Get() ||
                !Owner->GetFracturableSourceGeneration(*RoomItem,CurrentGeneration) ||
                CurrentGeneration!=OwnerGeneration || RoomItem->RoomSourceGeneration!=ItemGeneration ||
                RoomItem->Material!=IssuedMaterial))
            { return Fail(TEXT("room source owner changed before issuance"),Error); }
            FCurrentState Current;
            if(bRoomRequest && (!RoomItem->ReadCurrentRoomSourceState(Current) ||
                !Current.MatchesSource(RequestedState) || !Current.MatchesRegistry(Copier->Materials())))
            { return Fail(TEXT("live source frame/profile changed before issuance"),Error); }
            const auto* Canonical=Job->CanonicalLatticeSI();
            if (!Canonical || !ValidCanonicalLattice(*Canonical,Job->Snapshot()))
            { return Fail(TEXT("successful canonical SI lattice required for issuance"),Error); }
            TSharedPtr<FPreparedSource> Ready=MakeShareable(new FPreparedSource());
            Ready->CanonicalLatticeSI=*Canonical;
            Ready->MassCanonicalLatticeSI=*Canonical;
            Ready->MassCanonicalVersion=Canonical->Version();
            Ready->IssuedState=RequestedState;
            Ready->bRoomIssued=bRoomRequest;
            Ready->IssuingRoom=RoomOwner; Ready->IssuingItem=RoomItem;
            Ready->OwnerGeneration=OwnerGeneration; Ready->ItemGeneration=ItemGeneration;
            Ready->MeshToRigidCm=Copier->Input().LocalToWorld;
            Ready->Snapshot=Job->Snapshot(); Ready->OriginalRoot=Ready->Snapshot; Ready->Identity=Job->Identity(); Ready->Support=Job->Support();
            Ready->Accuracy=Job->AccuracyAudit(); Ready->LatticeCm=EffectiveSettings; Ready->Materials=Copier->Materials();
            Ready->MassProperties=MassJob.Mass();
            Ready->MassSnapshotRevision=Ready->Snapshot->Revision();
            Ready->MassMappingHash=Ready->Materials.MappingHash(); Ready->MassAlgorithmVersion=RuneRoomSourceMoments::Version;
            if (!Ready->HasCurrentMassProperties()) { return Fail(TEXT("mass certificate binding failed"),Error); }
            Ready->CacheKey=Key; Ready->OriginalGeometry=MakeShareable(Copier.Release());
            Ready->PublicationCharge=MoveTemp(OwnerCharge);
            Output=Ready; Cache.Reset(); ResetJob(); Status=EState::Ready;
        }
        else { return Fail(TEXT("preparation invalid state"),Error); }
    }
    return true;
}
FString FPreparation::ProgressDiagnostic() const
{
    return FString::Printf(TEXT("preparation-work=%lld remaining=%lld shared-pump=%d retained-credit=0 moments-cells=%d/%d moments-ready=%d moments-failed=%d %s"),
        PreparationWork,FrozenPolicy.AggregateLimit-PreparationWork,RuneRoomVoxelSource::PumpUnits,
        MassJob.ProcessedCells(),MassJob.TotalCells(),MassJob.Ready()?1:0,MassJob.Failed()?1:0,
        Job?*Job->ProgressDiagnostic():TEXT("certifier=none"));
}
void FPreparation::Cancel()
{
    Output.Reset(); MassJob=RuneRoomSourceMoments::FJob(); Cache.Reset(); ResetJob(); Copier.Reset(); OwnerCharge.Reset(); RoomItem.Reset(); RoomOwner.Reset();
    OwnerGeneration=0; ItemGeneration=0; bRoomRequest=false; Status=EState::Cancelled;
}
}
