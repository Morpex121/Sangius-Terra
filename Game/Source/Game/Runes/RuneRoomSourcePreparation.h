#pragma once

#include "CoreMinimal.h"
#include "RuneRoomSourceAdapter.h"
#include "RuneRoomSourceCache.h"
#include "RuneRoomSourceMoments.h"

class ARunePhysicsTestItem;
class ARunePhysicsTestRoom;
class FRuneRoomDescendantTransaction;

namespace RuneRoomSourcePreparation
{
enum class EState : uint8 { Empty, Copying, CacheReading, Certifying, CacheWriting, Moments, Ready, Failed, Cancelled };
enum class EFractureValidationFailure : uint8
{
    None, NotIssued, OwnerMismatch, GenerationMismatch, ItemGenerationMismatch,
    SourceInvalidated, CurrentStateReadFailed, CurrentGeneratedMismatch,
    CurrentSourceMeshMismatch, CurrentMaterialMismatch, CurrentTransformMismatch,
    CurrentProfileMismatch, RegistryMismatch, MassInvalid,
    SnapshotMissing, AccuracyUnverified, OriginalGeometryMissing, CandidateMissing,
    CandidateSnapshotMismatch, RootMismatch, DimensionsMismatch, MappingMismatch,
    OriginNonFinite, CellSizeNonFinite, CellSizeNonPositive, LatticeMismatch
};
GAME_API const TCHAR* FractureValidationFailureName(EFractureValidationFailure Failure);
// Inline snapshots only: included automatically in sizeof(FPreparation) admission.
struct FRuntimeStatus
{
    EState State = EState::Empty;
    EState FailureState = EState::Empty;
    RuneRoomVoxelSource::EStage SourceStage = RuneRoomVoxelSource::EStage::Empty;
    RuneRoomVoxelSource::EError SourceError = RuneRoomVoxelSource::EError::None;
    RuneRoomVoxelSource::FWorkCounters Work;
    int64 PreparationWork = 0;
    uint64 VoxelBytes = 0, RenderBytes = 0, Revision = 0;
    bool bFailed = false;
    TCHAR FirstFailure[192] = {};
};
struct FCurrentState
{
    TWeakObjectPtr<UStaticMesh> SourceMesh;
    RuneRoomSourceAdapter::FGeneratedDescriptor Generated;
    bool bGenerated = false;
    FTransform3f SourceLocalToRigidCm = FTransform3f::Identity;
    FVector BodyPositionM = FVector::ZeroVector;
    FQuat BodyRotation = FQuat::Identity;
    EMaterialType Material = EMaterialType::Water;
    FRuneRoomMaterial Profile;
    bool MatchesSource(const FCurrentState& Other) const;
    bool MatchesRegistry(const RuneRoomSourceMaterial::FRegistry& Registry) const;
};
class FPreparedSource
{
public:
    const RuneRoomSparseVoxel::FSource& GetSnapshot() const { return Snapshot; }
    const RuneRoomSparseVoxel::FSource& GetOriginalRoot() const { return OriginalRoot; }
    const RuneRoomVoxelSource::FSupportSums& GetSupport() const { return Support; }
    const RuneRoomRigidBody::FMassProperties& GetMassProperties() const { return MassProperties; }
    bool HasCurrentMassProperties() const;
    const RuneRoomVoxelSource::FAccuracyAudit& GetAccuracy() const { return Accuracy; }
    const RuneRoomSourceMaterial::FRegistry& GetMaterials() const { return Materials; }
    // Declared source settings/diagnostics only; never SI geometry authority.
    const RuneRoomVoxelSource::FVoxelSettings& GetLatticeCm() const { return LatticeCm; }
    const RuneRoomVoxelSource::FCanonicalLatticeSI& GetCanonicalLatticeSI() const { return CanonicalLatticeSI; }
    EFractureValidationFailure ValidateFractureFailure(
        const RuneRoomSparseVoxel::FSource& Candidate,
        const RuneRoomSourceMaterial::FRegistry& Mapping, const FVector& OriginM,
        const FVector& CellSizeM) const;
    bool ValidateFracture(const RuneRoomSparseVoxel::FSource& Candidate,
        const RuneRoomSourceMaterial::FRegistry& Mapping, const FVector& OriginM, const FVector& CellSizeM) const;
    bool OriginalSection(const FIntVector& Cell, uint64& Root, uint8& Section) const;
    bool IsIssuedFor(const ARunePhysicsTestRoom& Room, const ARunePhysicsTestItem& Item) const;
#if WITH_DEV_AUTOMATION_TESTS
    // A nonnull retention sentinel ONLY. Never issued and always rejected by ValidateFracture.
    static TSharedPtr<const FPreparedSource> UncertifiedSentinelForTest();
#endif
private:
    friend class FPreparation;
    friend class ::FRuneRoomDescendantTransaction;
    FPreparedSource() = default;
    FPreparedSource(const FPreparedSource&) = delete;
    FPreparedSource& operator=(const FPreparedSource&) = delete;
    bool bRoomIssued = false;
    TWeakObjectPtr<ARunePhysicsTestRoom> IssuingRoom;
    TWeakObjectPtr<ARunePhysicsTestItem> IssuingItem;
    uint64 OwnerGeneration = 0;
    uint64 ItemGeneration = 0;
    FCurrentState IssuedState;
    FTransform3f MeshToRigidCm = FTransform3f::Identity;
    RuneRoomSparseVoxel::FReservation PublicationCharge;
    RuneRoomSparseVoxel::FSource Snapshot;
    RuneRoomSparseVoxel::FSource OriginalRoot; // immutable lineage anchor, NEVER the component
    RuneRoomVoxelSource::FSourceIdentity Identity;
    RuneRoomVoxelSource::FSupportSums Support;
    RuneRoomRigidBody::FMassProperties MassProperties;
    uint64 MassSnapshotRevision = 0, MassMappingHash = 0;
    uint32 MassAlgorithmVersion = 0;
    RuneRoomVoxelSource::FCanonicalLatticeSI CanonicalLatticeSI;
    RuneRoomVoxelSource::FCanonicalLatticeSI MassCanonicalLatticeSI;
    uint32 MassCanonicalVersion = 0;
    RuneRoomVoxelSource::FAccuracyAudit Accuracy;
    RuneRoomVoxelSource::FVoxelSettings LatticeCm;
    RuneRoomSourceMaterial::FRegistry Materials;
    TSharedPtr<const RuneRoomSourceAdapter::FCopier> OriginalGeometry;
    RuneRoomSourceCache::FKey CacheKey;
};
using FPublished = TSharedPtr<const FPreparedSource>;
class FPreparation
{
public:
    explicit FPreparation(const TSharedRef<RuneRoomSparseVoxel::FBudget>& RoomBudget,
        const RuneRoomAescPolicy::FPolicy& Policy = RuneRoomAescPolicy::FPolicy::Defaults());
    ~FPreparation();
    static TUniquePtr<FPreparation> CreateGuarded(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget,
        const RuneRoomAescPolicy::FPolicy& Policy = RuneRoomAescPolicy::FPolicy::Defaults());
    static void DestroyGuarded(TUniquePtr<FPreparation>& Owner);
    bool HasIntersectionDiagnostic() const;
    bool TakeIntersectionDiagnostic(RuneRoomVoxelSource::FIntersectionDiagnosticHandle& Out);
    bool DiscardIntersectionDiagnostic();
    bool RequestIntersectionDiagnostic(const RuneRoomVoxelSource::FIntersectionDiagnosticRequest& Request);
    const RuneRoomVoxelSource::FIntersectionDiagnosticBinding& DiagnosticBinding() const { return CapturedDiagnosticBinding; }
    RuneRoomVoxelSource::EDiagnosticBindingStatus DiagnosticBindingStatus() const { return CapturedDiagnosticBinding.Status(); }
    bool IsActive() const { return Status!=EState::Empty && Status!=EState::Ready && Status!=EState::Failed && Status!=EState::Cancelled; }
    uint64 NativeGuardBytes() const { return LifetimeGuard.Bytes(); }
    bool Begin(UStaticMesh* Mesh, const FTransform3f& MeshToRigidCm, const FString& Asset,
        EMaterialType Material, uint64 AssetRevision, FString& Error);
    // Owner membership is checked internally; no caller classification flags accepted.
    bool BeginRoom(ARunePhysicsTestItem& Item, UStaticMesh* Mesh, const FTransform3f& MeshToRigidCm,
        const FString& Asset, EMaterialType Material, uint64 AssetRevision, FString& Error);
    bool BeginGeneratedRoom(ARunePhysicsTestItem& Item,
        const RuneRoomSourceAdapter::FGeneratedDescriptor& Descriptor, const FTransform3f& SourceToRigidCm,
        EMaterialType Material, FString& Error);
    bool Pump(int32 Limit, int32& Used, FString& Error);
    void Cancel();
    EState State() const { return Status; }
    FRuntimeStatus RuntimeStatus() const;

    FString ProgressDiagnostic() const;
    FPublished Published() const { return Output; }
    const TSharedRef<RuneRoomSparseVoxel::FBudget>& SharedBudget() const { return Budget; }
private:
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FPreparationB2Access;
    friend struct FPreparationG1Access;
    int64 MomentsPumpCallsForTest = 0;
#endif
    FPreparation(const TSharedRef<RuneRoomSparseVoxel::FBudget>& RoomBudget,
        RuneRoomVoxelSource::FNativeObjectGuard&& Guard, const RuneRoomAescPolicy::FPolicy& Policy);
    bool HasValidLifetime() const;
    void ResetJob();
    void CaptureEffectiveSettingsAndKey();
    bool Fail(const FString& Reason, FString& Error, RuneRoomVoxelSource::EError SourceError=RuneRoomVoxelSource::EError::None);
    bool StartCertification(const RuneRoomVoxelSource::FMeshInput& Input, FString& Error);
    bool AdvanceCertificate(FString& Error);
    TSharedRef<RuneRoomSparseVoxel::FBudget> Budget;
    RuneRoomAescPolicy::FPolicy RequestedPolicy;
    RuneRoomAescPolicy::FValidatedPolicy FrozenPolicy;
    bool bPolicyValid = true;
    RuneRoomVoxelSource::FVoxelSettings EffectiveSettings;
    TUniquePtr<RuneRoomSourceAdapter::FCopier> Copier;
    // Reverse member destruction destroys Job before its external allocation guard.
    RuneRoomVoxelSource::FNativeObjectGuard JobGuard;
    TUniquePtr<RuneRoomVoxelSource::FSourceJob> Job;
    TUniquePtr<RuneRoomSourceCache::FTransfer> Cache;
    RuneRoomSourceMoments::FJob MassJob;
    RuneRoomSparseVoxel::FReservation OwnerCharge;
    RuneRoomVoxelSource::FNativeObjectGuard LifetimeGuard;
    bool bGuardedLifetime = false;
    uint64 LifetimeAdmission = 0;
    RuneRoomVoxelSource::FIntersectionDiagnosticHandle RetainedDiagnostic;
    RuneRoomVoxelSource::FIntersectionDiagnosticRequest DiagnosticRequest;
    RuneRoomVoxelSource::FIntersectionDiagnosticBinding CapturedDiagnosticBinding;
    FPublished Output;
    RuneRoomSourceCache::FKey Key;
    uint64 Revision = 0;
    int64 PreparationWork = 0;
    TWeakObjectPtr<ARunePhysicsTestItem> RoomItem;
    TWeakObjectPtr<ARunePhysicsTestRoom> RoomOwner;
    uint64 OwnerGeneration = 0;
    uint64 ItemGeneration = 0;
    FCurrentState RequestedState;
    bool bRoomRequest = false;
    EMaterialType IssuedMaterial = EMaterialType::Water;
    bool bCacheHit = false;
    EState Status = EState::Empty;
    FRuntimeStatus RetainedStatus;
    void CaptureRuntimeStatus();
};
}
