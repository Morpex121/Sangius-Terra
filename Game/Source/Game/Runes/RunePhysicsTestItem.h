#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RunePhysicsRoomSI.h"
#include "RunePhysicsTypes.h"
#include "RuneTypes.h"
#include "RuneConvexFracture.h"
#include "RuneVoxelFracture.h"
#include "RuneRoomSourcePreparation.h"
#include "Engine/StreamableManager.h"
#include "MeshDescription.h"
#include "RuneRoomRenderAdapter.h"
#include "RunePhysicsTestItem.generated.h"

class UMaterialInterface;
class UStaticMeshComponent;
class UTextRenderComponent;
class ARunePhysicsTestRoom;
class URuneRoomGeneratedMeshComponent;
struct FRuneGeneratedVisualOwner;

UENUM(BlueprintType)
enum class ERunePhysicsTestItemPhase : uint8 { Pending, Implemented, Pass, Fail, Blocked, Unknown };
// Native bitmask, deliberately NOT a uint32 Blueprint UENUM.
enum class ERunePhysicsTestItemError : uint32
{
 None=0, RoomAssets=1<<0, SI=1<<1, Material=1<<2, Heat=1<<3, Charge=1<<4,
 Movement=1<<5, Fracture=1<<6, Ledger=1<<7, Cast=1<<8, Drag=1<<9,
 Automation=1<<10, UnknownObservation=1<<11, InvalidGeometry=1<<12,
 UnsupportedPhysics=1<<13, MassConservation=1<<14
};
ENUM_CLASS_FLAGS(ERunePhysicsTestItemError)

USTRUCT(BlueprintType)
struct GAME_API FRuneRoomDiagnostic
{
 GENERATED_BODY()
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") ERunePhysicsTestItemPhase Phase = ERunePhysicsTestItemPhase::Pending;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") FString Reason;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") FString Evidence;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") int32 Count = 0;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") double TimeSeconds = 0;
};

/** Stand-only SI rigid translation integrator; never registered in legacy world physics. */
UCLASS()
class GAME_API ARunePhysicsTestItem : public AActor
{
 GENERATED_BODY()
public:
 ARunePhysicsTestItem();
 virtual ~ARunePhysicsTestItem() override;
 virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
 void Configure(const FString& Id, EMaterialType InMaterial, double VolumeM3, double RadiusM, ARunePhysicsTestRoom* InRoom);
 bool AddPart(const TCHAR* Path, const FVector& OffsetCm, const FVector& Scale, const FRotator& Rotation = FRotator::ZeroRotator);
 void BuildShape();
 // Original generated certification only; descendants still require F2c issuance.
 bool BeginGeneratedVisual(const RuneRoomMeshJobs::FInput& Input,
     const TArray<UMaterialInterface*>& Bindings, FString& Error,uint64 PhysicalTransactionId=0);
 void PumpGeneratedVisual(int32& MeshAllowance,int32& CompletionAllowance,
     int32& CpuAllowance,uint32& UploadAllowance,bool& AsyncAllowance);
 void AbortGeneratedReplacement();
 // Explicit NON-FRAME global lifecycle servicing; never called by Tick/Step.
 static bool ReleaseGeneratedAtLifecycleBoundary();
 bool TraceGeneratedVisibility(const FVector& StartCm,const FVector& EndCm,
     double& Fraction,FVector& Normal,uint32& MaterialKey) const;
 static bool TraceGeneratedBundle(const RuneRoomRenderAdapter::FPublication& Bundle,
     const FTransform& LocalToWorld,const FVector& StartCm,const FVector& EndCm,
     double& Fraction,FVector& Normal,uint32& MaterialKey);
 UPROPERTY() TObjectPtr<URuneRoomGeneratedMeshComponent> GeneratedVisual;

 enum class ESourceCheckpoint : uint8 { SourcePreparation, SourceCertified, SourcePublication, DiagnosticExport,
     InputReceived, LoadoutResolved, ImpulseCommitted, PassiveStep, ContactRest, FracturePrepared, FractureCommitted, ChildrenActive, Count };
 enum class ESourceRunState : uint8 { NOT_IMPLEMENTED, NOT_RUN, RUNNING, PASS, FAIL, BLOCKED };
 enum class ESourceReason : uint8 { None, ItemRejected, SourceRejected, Cancelled, WireBindingPending, WaterNotCertified, InputAuthenticated, LoadoutValidated, CastRejected, PaymentReserved, ImpulseApplied, PassiveStepAccepted, PassiveStepRejected, ContactRestAccepted, FracturePrepared, FractureCommitted, ChildrenActive };
 struct FSourceRuntimeStatus
 {
     ESourceRunState Checkpoints[uint8(ESourceCheckpoint::Count)] = {
         ESourceRunState::NOT_RUN, ESourceRunState::NOT_RUN, ESourceRunState::NOT_RUN, ESourceRunState::NOT_RUN };
     ESourceReason Reasons[uint8(ESourceCheckpoint::Count)] = {};
     ESourceCheckpoint FirstFailure = ESourceCheckpoint::Count, LastSuccess = ESourceCheckpoint::Count;
     uint64 Generation = 0;
     RuneRoomSourcePreparation::FRuntimeStatus Preparation;
     TCHAR FirstFailureDetail[192] = {};
 };
 // Game-thread read-only snapshot; checkpoints are published only after their corresponding authoritative operation completes.
 FSourceRuntimeStatus ReadSourceRuntimeStatus() const;
 bool BeginRoomSource(const TSharedRef<RuneRoomSparseVoxel::FBudget>& Budget, FString& Error,
     const RuneRoomVoxelSource::FIntersectionDiagnosticRequest* DiagnosticRequest = nullptr);
 bool PumpRoomSource(int32 Limit, int32& Used, FString& Error);
 void CancelRoomSource();
 bool TakeIntersectionDiagnostic(RuneRoomVoxelSource::FIntersectionDiagnosticHandle& Out);
 bool DiscardIntersectionDiagnostic();
 void ResetSourcePreparation();
 bool IsRoomSourceReady() const { return bRoomVisualReady && !bRoomSourcePending && !bRoomSourceInvalidated && (Material==EMaterialType::Water || CertifiedSource.IsValid()); }
 bool HasRoomSourcePending() const { return bRoomSourcePending; }
private:
 FSourceRuntimeStatus SourceRuntime;
 void SourceTransition(ESourceCheckpoint Checkpoint, ESourceRunState State, ESourceReason Reason=ESourceReason::None, const TCHAR* Detail=TEXT(""), bool bLog=true);
 void CaptureSourceRuntime();
 friend class ARunePhysicsTestRoom;
 friend class URuneCasterComponent;
public:
 bool bRoomSourcePending=false, bRoomVisualReady=false, bRoomSourceInvalidated=true;
 uint64 RoomSourceGeneration=0, RoomJobGeneration=0;
 bool IsRoomJobCurrent(uint64 Token) const { return bRoomSourcePending && Token==RoomJobGeneration && Token==RoomSourceGeneration; }
#if WITH_DEV_AUTOMATION_TESTS
 // Called at the hidden registration boundary only; false injects native failure.
 TFunction<bool()> RoomRegistrationGateForTest;
 FString SourceReadinessDiagnosticForTest() const;
#endif
 TSharedPtr<FStreamableHandle> RoomLoadHandle;
 TUniquePtr<FMeshDescription> PendingDescription;
 RuneRoomSparseVoxel::FReservation PendingRenderCharge, CommittedRenderCharge, PendingGeometryCharge;
 UPROPERTY() TObjectPtr<UStaticMesh> PendingSourceMesh;
 UPROPERTY() TObjectPtr<UStaticMeshComponent> PendingVisual;
 UPROPERTY() TObjectPtr<UMaterialInterface> PendingSurface;
 FTransform PendingSourceTransform;
 RuneRoomSourceAdapter::FGeneratedDescriptor PendingGeneratedDescriptor;
 RuneRoomSourceAdapter::FGeneratedDescriptor CommittedGeneratedDescriptor;
 bool ReadCurrentRoomSourceState(RuneRoomSourcePreparation::FCurrentState& Out, const TCHAR** FailureDetail=nullptr) const;
 int32 NativeCommitCalls=0;
 static constexpr int32 MaxNativeCommitsPerPump=1;
 int32 GeneratedRecord=0;
 uint8 RoomPrepStage=0;
 RuneRoomSourcePreparation::FPublished CertifiedSource;
 RuneRoomSparseVoxel::FSource RoomCells;
 FVector SourceCenterLocalM = FVector::ZeroVector;
 TUniquePtr<RuneRoomSourcePreparation::FPreparation> SourcePreparation;
 bool BuildConfiguredVisual();
 bool BuildFragmentVisual();
 bool ReadFractureSource(RuneConvexFracture::FSolid& Out, FString& Reason) const;
 RuneConvexFracture::FSolid FragmentSolid;
 RuneVoxelFracture::FGrid FragmentGrid;
 FVector VoxelOriginCm = FVector::ZeroVector;
 FVector VoxelCellSizeCm = FVector::OneVector;
 UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> FragmentMaterials;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") FSoftObjectPath VisualMesh;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") FSoftObjectPath SurfaceMaterial;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") FSoftObjectPath InteriorMaterial;
 int32 VisualVariant = 0;
 bool bVisualProvisional = true;
 bool bHasInteriorFaces = false;
 bool bVoxelSource = false;
 RuneVoxelFracture::FGrid SourceGrid;
 FVector SourceGridOriginCm = FVector::ZeroVector;
 FVector SourceGridCellSizeCm = FVector::OneVector;
 void Diagnose(ERunePhysicsTestItemError Category, ERunePhysicsTestItemPhase Phase, const FString& Reason, const FString& Evidence);
 void SetDiagnostic(ERunePhysicsTestItemError Category, const FString& Reason, const FString& Evidence);
 void RefreshLabel();
 void SetHighlighted(bool Enabled);
 bool IsDragEligible() const;
 FRuneCastOutcome ApplyRoomCast(const TArray<FRune>& Chain, const FRuneCastContext& Context);
 bool ApplyBudgetedPackage(const FRuneEffectPackage& Package, double BudgetJ);
 bool Fracture(double& BudgetJ);
 double Capacity() const { return MassKg * Profile.SpecificHeat; }
 double ThermalEnergy() const { return Capacity()*TemperatureK; }
 double KineticEnergy() const;
 bool ReadRigidBody(RuneRoomRigidBody::FBody& Out) const;
 bool AdoptCertifiedRigidMass();
 void CommitRigidState(const RuneRoomRigidBody::FState& State);
 RuneRoomRigidBody::FMassProperties RigidMass;
 RuneRoomRigidBody::FState RigidState;
 bool bRigidCertified=false;

 const FString& GetStableItemId() const { return StableId; }
 FString DiagnosticSummary() const;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") FString StableId;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") EMaterialType Material = EMaterialType::Stone;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") int32 ErrorFlags = 0;
 UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Room") TMap<int32, FRuneRoomDiagnostic> Diagnostics;
 FRuneRoomMaterial Profile;
 double Volume = 0, MassKg = 0, Radius = 0, TemperatureK = RuneRoomSI::AmbientK, ChargeGameplay = 0;
 FVector PositionM = FVector::ZeroVector, VelocityMs = FVector::ZeroVector;
 int32 FractureDepth = 0;
 static constexpr int32 MaxFractureDepth = 4;
 double FractureCost() const { return Profile.FractureJ * FMath::Pow(0.5, FractureDepth); }
 bool bActive = true, bFragment = false;
 UPROPERTY() TObjectPtr<ARunePhysicsTestRoom> Room;
 UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> MeshParts;
 UPROPERTY() TObjectPtr<UTextRenderComponent> Label;
private:
 bool ReadFiniteWaterCastFrame() const;
 double AdmittedWaterMassKg=0,AdmittedWaterVolumeM3=0;
#if WITH_DEV_AUTOMATION_TESTS
 friend struct FRuneRoomCommittedFrameTestAccess;
 friend struct FRuneRoomGeneratedFrameTestAccess;
#endif
 friend class FRuneRoomDescendantTransaction;
 friend class ARunePhysicsTestRoom;
 // Writable only during the authenticated room/caster dispatch, never by matrix callers.
 FVector CastHitLocalM=FVector::ZeroVector, CastDirectionLocal=FVector::ZeroVector;
 uint64 CastContextGeneration=0;
 bool bCastContextValid=false, bCastImmediateEffect=false, bCastAdmission=false;
 bool bDescendantSource = false;
 bool bGeneratedTransactionHidden = false;
 bool BeginDescendantRender(uint64 PhysicalTransactionId,FString& Error);
 bool CopyDescendantBindings(ARunePhysicsTestItem& Child) const;
 bool DescendantRenderReady() const;
 bool DescendantRenderFailed() const;
 void PublishDescendantRender();
 RuneRoomSourcePreparation::FCurrentState DescendantSourceState;
 FRuneGeneratedVisualOwner* GeneratedOwner=nullptr; // fixed lifecycle bank owns native work
 FTransform CommittedSourceTransform = FTransform::Identity;
 FTransform CommittedVisualTransform = FTransform::Identity;
 FVector CommittedSourceCenterLocalM = FVector::ZeroVector;
};
