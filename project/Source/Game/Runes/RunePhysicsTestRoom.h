#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RunePhysicsRoomSI.h"
#include "RuneRoomSparseVoxel.h"
#include "RuneRoomCastFunding.h"
#include "RunePhysicsSceneIdentity.h"
#include "RunePhysicsTestRoom.generated.h"
namespace RuneRoomSourcePreparation { class FPreparation; class FPreparedSource; }
namespace RuneRoomSparseFracture { struct FInput; class FRequestTicket; }
namespace RuneRoomOccupiedContact { class FBoundaryJob; class FBoundary; }
#if WITH_DEV_AUTOMATION_TESTS
struct FRuneRoomOwnerGenerationTestAccess;
struct FRuneRoomP4TestAccess;
#endif
class ARunePhysicsTestItem;
class URuneCasterComponent;
struct FRune;
struct FRuneCastContext;
class FRuneRoomFractureDispatch;
class FRuneRoomDescendantTransaction;
struct FRuneRoomFractureTransfer;
class APlayerController;
class UStaticMeshComponent;
class UPointLightComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class UPostProcessComponent;

/** Transient opt-in closed stand. Authoritative fixed-step SI translation, no Chaos double integration. */
UCLASS()
class GAME_API ARunePhysicsTestRoom : public AActor
{
 GENERATED_BODY()
public:
 ARunePhysicsTestRoom();
 virtual void BeginPlay() override;
 virtual void Tick(float DeltaSeconds) override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
 bool Step(double Dt);
 bool ResolveSceneSource(ARunePhysicsTestItem& Item, RunePhysicsSceneIdentity::FSourceAuthority& Out, FString& Error);
 void RecomputeLedger();
#if WITH_DEV_AUTOMATION_TESTS
 bool P4TestSourcesReady() const;
 bool P4TestBoundaryAttempted() const;
 bool P4TestOwnerSlotValid() const;
 FString P4TestBoundaryDiagnostic() const;
 bool P4TestPublishedBoundary() const;
 const RuneRoomOccupiedContact::FBoundary* P4TestBoundary() const;
 bool P4TestBoundaryBoundTo(const ARunePhysicsTestItem& Item) const;
 ARunePhysicsTestItem* P4TestRock() const;
 bool P4TestAuthorityRecheckRan() const { return bP4AuthorityRecheckRan; }
 bool P4TestAuthorityAccepted() const { return bP4AuthorityAccepted; }
 const FString& P4TestAuthorityFailure() const { return P4AuthorityFailure; }
 void P4TestResetAuthorityRecheck();
 int32 P4TestItemCount() const { return Items.Num(); }
 double P3TestTimeDebt() const { return Accumulator; }
 void P3TestQueueTimeDebt(double Value) { Accumulator=Value; bClockStarted=true; }
#endif
 void CastAll();
 bool ApplyDragTarget(ARunePhysicsTestItem& Item, const FVector& TargetM, double Dt);
 bool BeginDrag(ARunePhysicsTestItem* Item, double DistanceCm);
 void ReleaseDrag();
 bool IsDragging() const { return Dragged.IsValid(); }
 void Snapshot() const;
 void ToggleSourceSinkDiagnostics();
 bool IsSourceSinkDiagnosticsEnabled() const { return bSourceSinkDiagnostics; }
 ARunePhysicsTestItem* CreateItem(const FString& Id, EMaterialType Material, double Volume, double Radius, const FVector& Position);
 bool CanAllocate(int32 Count) const;
 bool IssueFractureRequest(ARunePhysicsTestItem& Item, RuneRoomSparseFracture::FInput& Input);
 bool QueueCertifiedFracture(ARunePhysicsTestItem& Item, double ProposedEnergyJ);
 static bool SelectFractureRegion(const FIntVector& Dimensions,const FVector& OriginM,
     const FVector& CellSizeM,const FVector& ImpactLocalM,FIntVector& Min,FIntVector& Max);
 void PumpFractureRequests();
 bool IsStopped() const { return bInvalid || !bSourcesReady || bPublicationExcluded; }

 // Native-stage telemetry is diagnostic only; fail-closed gates remain authoritative.
 uint64 NativeAllocationAttempts=0;
 uint64 NativeAllocationDenied=0;
 uint64 NativePublicationAttempts=0;
 uint64 NativePublicationDenied=0;
 uint64 NativeAllocationBytes=0;
 uint64 NativePublicationReceipts=0;
 uint64 NativePublicationEpoch=0;
 uint64 NativeReservationBytes=0;
 uint64 NativeReservationReleases=0;
 uint64 NativePublicationTransactions=0;
 uint64 NativePublicationSourceRevision=0;
 uint64 NativePublicationOwnership=0;
 FString NativeLastGateReason;

 bool PublicationExcluded() const { return bPublicationExcluded; }
 bool PumpSourcePreparation();
 void PumpGeneratedVisuals(); // ONE room-wide frame quota, never fixed-step
 bool TraceRoomVisibility(const FVector& StartCm,const FVector& EndCm,
     const FCollisionQueryParams& Params,ARunePhysicsTestItem*& Item,double& DistanceCm,
     FVector& Normal,uint32& MaterialKey) const;
 int32 GeneratedFrameCursor=0;
 uint64 LifecycleEpoch=0;

 TSharedPtr<RuneRoomSparseVoxel::FBudget> SourceBudget;
 int32 BoundaryOwnerSlot = INDEX_NONE;
 bool bBoundaryAttempted = false;
 int32 SourceCursor = 0;
 bool bSourcesReady = false;
 void ExitRoom();
 FRuneRoomLedger Ledger;
 FVector OriginM;
 static constexpr double HalfWidthM = 6;
 static constexpr double HeightM = 5;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> WoodMeshes;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> StoneMeshes;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> MetalMeshes;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> WaterMeshes;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> WoodMaterials;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> StoneMaterials;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> MetalMaterials;
 UPROPERTY(EditAnywhere, Category="Room|Visuals") TArray<FSoftObjectPath> WaterMaterials;
 UPROPERTY() TArray<TObjectPtr<ARunePhysicsTestItem>> Items;
 UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Architecture;
 UPROPERTY() TObjectPtr<UPointLightComponent> KeyLight;
 UPROPERTY() TObjectPtr<UDirectionalLightComponent> FillLight;
 UPROPERTY() TObjectPtr<USkyLightComponent> SkyLight;
 UPROPERTY() TObjectPtr<UPostProcessComponent> PostProcess;
private:
 friend class RuneRoomSparseFracture::FRequestTicket;
 friend class FRuneRoomDescendantTransaction;
 friend class FRuneRoomFractureDispatch;
 friend class RuneRoomSourcePreparation::FPreparation;
 friend class RuneRoomSourcePreparation::FPreparedSource;
#if WITH_DEV_AUTOMATION_TESTS
 friend struct FRuneRoomOwnerGenerationTestAccess;
struct FRuneRoomP4TestAccess;
 friend struct FRuneRoomPayerTestAccess;
#endif
 friend class URuneCasterComponent;
 friend class ARunePhysicsTestItem;
 bool DispatchAuthenticatedCast(URuneCasterComponent& Caster,ARunePhysicsTestItem& Item,
     const TArray<FRune>& Chain,const FRuneCastContext& Context,bool& Immediate,bool& Admitted);
 bool PayCastSource();
 bool CommitImmediateCastSource(double J);
 void RevokeCastAuthority(URuneCasterComponent& Caster,uint64 Id);
 void RevokeItemCastAuthority(ARunePhysicsTestItem& Item);
 bool SpendCastSource(double J) { return AuthenticatedCaster.IsValid() && Funding.Spend(J); }
 TWeakObjectPtr<URuneCasterComponent> AuthenticatedCaster;
 uint64 AuthenticatedCastId=0;
 RuneRoomCastFunding::FBank Funding;
 TMap<uint32, RunePhysicsSceneIdentity::FBodyHandle> SceneBodyHandles;
 bool bPublicationExcluded=false, bStepInProgress=false;
 FRuneRoomFractureDispatch* FractureDispatch = nullptr;
 int32 FractureDispatchSlot = INDEX_NONE;
 bool IsFracturableSourceOwner(const ARunePhysicsTestItem& Item) const;
 bool GetFracturableSourceGeneration(const ARunePhysicsTestItem& Item, uint64& Generation) const;
 bool GetCastOwnerGeneration(const ARunePhysicsTestItem& Item,uint64& Generation) const;
 bool RebaseFractureTransfer(FRuneRoomFractureTransfer& Transfer) const; // F3 authority seam, fail-closed until implemented
 int32 ReservedDescendantSlots = 0;
 bool HiddenSourceOwners[128] = {};
 uint64 SourceOwnerGenerations[128] = {};
 uint64 NextSourceOwnerGeneration = 0;
 uint64 NextFractureOrdinal = 0;
 uint64 NextPhysicalTransactionId = 0;
 FGuid FractureNamespace;
 TWeakPtr<RuneRoomSparseFracture::FRequestTicket> FractureTickets[2];
 bool bSourceOwnersRevoked = false;
 // Private native enrollment, independent of mutable public Items/tags/material fields.
 TWeakObjectPtr<ARunePhysicsTestItem> SourceOwners[128];
 const FRuneRoomDescendantTransaction* ReservedSourceOwners[128]={};
 EMaterialType SourceOwnerMaterials[128] = {};
 void InputStep(double Dt);
 void Contact(ARunePhysicsTestItem& A, ARunePhysicsTestItem& B, double Dt);
 void UpdateHUD();
 FVector ReturnLocation = FVector::ZeroVector;
 FRotator ReturnRotation = FRotator::ZeroRotator;
 TWeakObjectPtr<APlayerController> Controller;
 TWeakObjectPtr<ARunePhysicsTestItem> Dragged;
 double Accumulator = 0, HUDTime = 0, DragDistanceCm = 250;
 bool bWasF5 = false, bSourceSinkDiagnostics = false;
 bool bWasF = false, bInvalid = false, bClockStarted = false;
#if WITH_DEV_AUTOMATION_TESTS
 bool bP4AuthorityRecheckRan = false;
 bool bP4AuthorityAccepted = false;
 FString P4AuthorityFailure;
#endif
};
