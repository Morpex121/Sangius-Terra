#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RunePhysicsSceneBinding.h"
#include "RuneCaptureOwnerReservation.h"
#include "RuneAggregateSI.h"
#include "RunePhysicsSceneSubsystem.generated.h"

struct FRuneCaptureRecord;
class URuneCaptureJournalSubsystem;
class UPhysicsConstraintComponent;
class UPrimitiveComponent;
class UStaticMeshComponent;
namespace RunePhysicsSceneIdentity { class FBindingAuthorityProvider; }

UCLASS()
class GAME_API URunePhysicsSceneSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    bool Enroll(const TSharedRef<const RunePhysicsSceneIdentity::IBodySourceBinding>& Binding,
        RunePhysicsSceneIdentity::FSourceAuthority& Out, FString& Error);
    bool Resolve(const RunePhysicsSceneIdentity::FBodyHandle& Handle,
        RunePhysicsSceneIdentity::FSourceAuthority& Out, FString& Error) const;
    bool Revoke(const RunePhysicsSceneIdentity::FBodyHandle& Handle, FString& Error);
    bool RegisterCaptureField(uint64 FieldId, FString& Error);
    bool RegisterCaptureField(uint64 FieldId,
        const TSharedRef<const RunePhysicsSceneIdentity::ICaptureFieldEligibility>& Eligibility, FString& Error);
    bool DiscoverCaptureWinner(const RunePhysicsSceneIdentity::FBodyHandle& Handle,
        uint64& WinningField, FString& Error) const;
    bool RevokeCaptureField(uint64 FieldId, FString& Error);
    bool ArbitrateCaptureFields(const RunePhysicsSceneIdentity::FBodyHandle& Handle,
        const TArray<uint64>& CompleteEligibleFields, uint64& WinningField, FString& Error) const;
    // Preflight only: neither method transfers ownership nor consumes a receipt.
    bool PrepareCapture(const RunePhysicsSceneIdentity::FBodyHandle& Handle,
        RunePhysicsSceneIdentity::FCapturePermit& Out, FString& Error) const;
    bool ValidateCapture(const RunePhysicsSceneIdentity::FCapturePermit& Permit, FString& Error) const;
    bool ReserveCaptureOwner(const RunePhysicsSceneIdentity::FCapturePermit& Permit, uint64 Operation,
        RuneCaptureOwnerBridge::FReservation& Out, FString& Error);
    bool ReleaseCaptureOwner(const RuneCaptureOwnerBridge::FReservation& Reservation);
    bool IsCaptureOwnerCurrent(const RuneCaptureOwnerBridge::FReservation& Reservation) const;
    bool RegisterCaptureLink(uint64 LinkId, UPhysicsConstraintComponent* Owner,
        const RunePhysicsSceneIdentity::FBodyHandle& A,
        const RunePhysicsSceneIdentity::FBodyHandle& B, FString& Error);
    bool UnregisterCaptureLink(uint64 LinkId, FString& Error);
    bool RestoreCaptureLink(uint64 LinkId, FString& Error);
    bool ValidateCaptureLinks(const RuneCaptureOwnerBridge::FReservation& Reservation,
        TArray<uint64>& OutLinks, FString& Error) const;
    bool SnapshotCaptureLinks(const RuneCaptureOwnerBridge::FReservation& Reservation,
        RuneCaptureOwnerBridge::FLinkSnapshot& Out, FString& Error) const;
    bool RevalidateCaptureLinkSnapshot(const RuneCaptureOwnerBridge::FLinkSnapshot& Snapshot,
        FString& Error) const;
    bool ReleaseCaptureLinksOnGameThread(const RuneCaptureOwnerBridge::FLinkSnapshot& Snapshot,
        FString& Error);
    bool HasReleasedCaptureLinks(const RuneCaptureOwnerBridge::FReservation& Reservation) const;
    bool QueueCaptureRetirementFence(const RuneCaptureOwnerBridge::FReservation& Reservation, FString& Error);
    bool IsCaptureRetirementFenceComplete(const RuneCaptureOwnerBridge::FReservation& Reservation) const;
#if WITH_DEV_AUTOMATION_TESTS
    void SetCaptureReleaseFailureAfterForTest(int32 CompletedLinks) { CaptureReleaseFailureAfter = CompletedLinks; }
#endif
    // Bounded single-source adapter. Authored volume/material must come from the caller's
    // certified geometry. Reservation is retained after irreversible release, including failure.
    bool RequestDoorCapture(const RunePhysicsSceneIdentity::FCapturePermit& Permit,
        uint64 Operation, UStaticMeshComponent* Source, const RuneAggregateSI::FBody& Authored,
        FString& Error);
    // Explicit fixture energy contract in joules, not resonance conversion.
    bool RequestDoorBreak(const RunePhysicsSceneIdentity::FCapturePermit& Permit,
        uint64 Operation, UStaticMeshComponent* Source, double BudgetJ, double CostJ, FString& Error);
    bool FinalizeDoorBreak(uint64 Operation, FString& Error);
    bool CancelDoorCapture(uint64 Operation, FString& Error);
    bool FinalizeDoorCapture(uint64 Operation, RuneAggregateSI::FAggregate& Out, FString& Error);
    const FGuid& SceneId() const;

private:
    TSharedPtr<RunePhysicsSceneIdentity::FBindingAuthorityProvider> Provider;
    TUniquePtr<RunePhysicsSceneIdentity::FSceneRegistry> Registry;
    struct FCaptureLinkOwner
    {
        TWeakObjectPtr<UPhysicsConstraintComponent> Owner;
        TWeakObjectPtr<UPrimitiveComponent> ComponentA;
        TWeakObjectPtr<UPrimitiveComponent> ComponentB;
        RunePhysicsSceneIdentity::FBodyHandle A;
        RunePhysicsSceneIdentity::FBodyHandle B;
    };
    TMap<uint64, FCaptureLinkOwner> CaptureLinks;
    RuneCaptureOwnerBridge::FReservations CaptureOwners;
    struct FReleasedCaptureLinks
    {
        RuneCaptureOwnerBridge::FReservation Reservation;
        RuneCaptureOwnerBridge::FLinkSnapshot Snapshot;
        bool bOwnerReleaseComplete = false;
        TSharedPtr<TAtomic<bool>, ESPMode::ThreadSafe> RetirementFence;
    };
    TMap<uint64, FReleasedCaptureLinks> ReleasedCaptureLinks;
#if WITH_DEV_AUTOMATION_TESTS
    int32 CaptureReleaseFailureAfter = INDEX_NONE;
#endif
    struct FDoorCapture
    {
        RuneCaptureOwnerBridge::FReservation Reservation;
        TWeakObjectPtr<UStaticMeshComponent> Source;
        RuneAggregateSI::FAggregate Aggregate;
        bool bPublished = false;
        RuneCaptureOwnerBridge::FLinkSnapshot Snapshot;
        TSharedPtr<FRuneCaptureRecord, ESPMode::ThreadSafe> Boundary;
        bool bReleaseStarted = false;
        TFunction<void()> CommitCommand;
    };
    void InvalidateDoorCaptures(uint64 BodyId, uint64 FieldId);
    TMap<uint64, FDoorCapture> DoorCaptures;
    struct FDoorBreak
    {
        RuneCaptureOwnerBridge::FReservation Reservation;
        TWeakObjectPtr<UStaticMeshComponent> Source;
        double CostJ = 0;
        bool Complete = false;
    };
    TMap<uint64, FDoorBreak> DoorBreaks;
    TWeakObjectPtr<URuneCaptureJournalSubsystem> Journal;
    bool bAcceptingCaptures = true;
    mutable bool bOperationInProgress = false;
};
