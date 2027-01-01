#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WMS/wms_storage.h"
#include "WMS/WmsOpAudit.h"
#include <memory>
#include "WmsCopperRuntime.generated.h"

class AActor;

struct FWmsCopperPart
{
    FName MaterialId;
    double FillFraction = 1.0;
    TArray<FVector> V;
    TArray<int32> I;
    TArray<uint8> TriSlot;
};

struct FWmsCopperFieldEntry
{
    FName CatalogId;
    float Fraction = 0.f;
    float Rho = 0.f;
    float Cp = 0.f;
    float L = 0.f;
};

struct FWmsCopperField
{
    FName Family;
    FVector Axis = FVector::UpVector;
    FVector Origin = FVector::ZeroVector;
    float SkinCm = 1.f;
    float ScaleCm = 10.f;
    int32 Seed = 0;
    TArray<FWmsCopperFieldEntry> Entries;
};

struct FWmsCopperBody
{
    FString BodyId;
    FString ParentId;
    int32 CutOrdinal = 0;
    FString Role;
    FString MaterialId;
    FTransform WorldXf = FTransform::Identity;
    FVector LinearVelocityCmS = FVector::ZeroVector;
    FVector AngularVelocityRadS = FVector::ZeroVector;
    double MassKg = 0.0;
    double InternalEnergyJ = 0.0;
    float SolidFraction = 1.f;
    float StoredCharge = 0.f;
    float Humidity = 0.f;
    float TemperatureK = 0.f;
    float SurfaceTemperatureK = 0.f;
    float CoreTemperatureK = 0.f;
    TMap<FName, float> MagicInjectionJBySource;
    float OxidationLevel = 0.f;
    float MagnetizationLevel = 0.f;
    float ElectricalConductivity = 0.f;
    bool bIsBurning = false;
    float RemainingFuelSeconds = 0.f;
    float FuelTotalSeconds = 0.f;
    bool bThermalNodesInitialized = false;
    float AmbientK = 293.15f;
    bool bThermalTarget = false;
    bool bCatalogBody = false;
    TArray<FWmsCopperPart> Parts;
    TArray<FWmsCopperField> Fields;
};

struct FWmsCopperSnapshot
{
    TArray<FWmsCopperBody> Bodies;
    FString Fingerprint;
};

UENUM()
enum class EWmsDoctrineState : uint8
{
    Inactive = 0,
    Loading = 1,
    Active = 2,
    CapturePending = 3,
    Durable = 4,
    HandoffPending = 5,
    Evicted = 6,
    Restoring = 7,
    Failed = 8,
    Quarantined = 9,
    Retiring = 10
};

// WMS-01C scoped copper runtime: production-intended controller/provider for the
// TerraLab copper zone. Explicit opt-in via ST.Wms.CopperRuntime cvar; legacy
// AM-02 path remains default/unchanged when disabled.
UCLASS()
class GAME_API UWmsCopperRuntimeSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual bool IsReadyForFinishDestroy() override;
    bool HasRetired() const { return Retirement && Retirement->load(std::memory_order_acquire); }

    static UWmsCopperRuntimeSubsystem* Get(const UWorld* World);
    static bool IsWmsEnabledByConfig();
    static FString ConfiguredRootDir();
    static FString ConfiguredWorldId();
    // Pure WMS 1.1 export for a single world checkpoint. No independent storage lease.
    static bool ProjectCatalogFrame(const TArray<struct FZoneBodyRecord>& Rows,const TMap<FName,FName>& Expected,
        int64 Revision,const FString& Transaction,FString& OutDigest,FString& Error);
    static bool ProjectStoneFrame(const TArray<struct FZoneBodyRecord>& Rows, int64 Revision,
        const FString& Transaction,FString& OutDigest,FString& Error);
    static bool ProjectFrame(const TArray<struct FZoneBodyRecord>& Rows, int64 Revision,
        const FString& Transaction, FString& OutCanonical, FString& Error);

    bool BeginActivation(UWorld* World, FName InZoneId, const FString& InRootDir, const FString& InWorldId);
    bool IsActivationPending() const { return State == EWmsDoctrineState::Loading; }
    bool IsActivationReady() const;
    bool IsActivationFailed() const { return State == EWmsDoctrineState::Failed || State == EWmsDoctrineState::Quarantined || State == EWmsDoctrineState::Retiring; }
    FString GetLastError() const { return LastError; }
    const FString& BoundWorldId() const { return WorldId; }
    bool ApplyActivationRestore(UWorld* World);
    bool HadDiskSnapshotOnActivation() const { return bActivationHadSnapshot; }

    static bool IsWmsActiveForWorld(const UWorld* World, FName ZoneId);
    bool RequestCaptureCommit(UWorld* World, FName ZoneId);
    bool RequestEvict(UWorld* World);
    bool RequestRestore(UWorld* World);
    void Poll(UWorld* World);
    // Game thread only. The caller retains the token until delivery or cancellation.
    FGuid QueueVelocityChange(AActor* Body, const FVector& DeltaCmS);
    bool CancelVelocityChange(const FGuid& Ticket);
    bool RequestManagedClose(UWorld* World);
    bool CancelManagedClose();
    bool IsClosePending() const { return bClosing && !IsReadyToClose(); }
    bool IsReadyToClose() const { return bManagedDetached && HasRetired(); }
    void NotifyLiveMutation(UWorld* World, FName BodyId = NAME_None);
    void NotifyCutMutation(UWorld* World);
private:
    void ShutdownRuntime(UWorld* World);
public:

    // Diagnostics / evidence
    FString GetStateName() const;
    int64 GetRevision() const { return StorageRevision; }
    int64 GetProviderFence() const { return ProviderFence; }
    int64 GetEpoch() const { return StorageEpoch; }
    bool HasReceipt() const { return bHasReceipt; }
    bool IsEvicted() const { return State == EWmsDoctrineState::Evicted; }
    bool IsAuthorityActive() const { return State == EWmsDoctrineState::Active || State == EWmsDoctrineState::Durable || State == EWmsDoctrineState::CapturePending; }
    int32 CountLiveCopperActors(UWorld* World) const;
    int32 GetWorkerStorageOpCount() const { return WorkerStorageOps; }
    uint32 GetWorkerStorageThreadId() const { return LastWorkerThreadId; }
    int32 GetGameThreadStorageOpCount() const { return WmsOpAudit::Violations.load() - AuditStart; }
    uint64 GetLastCanonicalBytes() const { return LastCanonicalBytes; }
    uint64 GetLastRawBytes() const { return LastRawBytes; }
    int32 GetQueueHighWater() const { return QueueHighWater; }
    bool IsLeaseHeld() const { return bLeaseHeld && !HasRetired(); }
    bool IsLeaseReleased() const { return !IsLeaseHeld(); }
    bool IsSessionHeld() const { return bSessionHeld && !HasRetired(); }
    FString GetLastReceiptJson() const;

#if WITH_DEV_AUTOMATION_TESTS
    // Test-only seams (production defaults: empty plan / -1)
    void SetTestCommitFaultPlan(const wms::FaultPlan& Plan) { TestCommitFault = Plan; bHasTestFault = true; }
    void ClearTestCommitFaultPlan() { bHasTestFault = false; TestCommitFault = wms::FaultPlan(); }
    void SetTestRestoreFailAfterBodies(int32 Count) { TestFailRestoreAfterBodies = Count; }
    void SetTestDetachFailBeforeLinearization(bool bFail) { bTestFailDetach = bFail; }
    void SetTestDetachProbe(TFunction<void(int32)> Probe) { DetachProbe=MoveTemp(Probe); }
    void SetTestWorkerDelayMs(int32 Ms) { TestWorkerDelayMs = Ms; }
    void SetTestPauseHandoffBeforeDetach(bool bPause) { bTestPauseHandoff = bPause; }
    bool IsHandoffPausedWithLease() const { return bHandoffVerifiedPaused && bLeaseHeld; }
    void InvalidateTestHandoff() { ++PendingJobToken; }
    int32 GetTestOutstanding() const { return HasRetired() ? 0 : PendingRequestCount + PendingReleases; }
    void TestRetireUnpublished() { if (State == EWmsDoctrineState::Loading && !bActivationReady) ShutdownRuntime(GetWorld()); }
#endif
    int32 GetCommitSuccessCount() const { return CommitSuccessCount; }
    int32 GetCommitRefusedCount() const { return CommitRefusedCount; }
    int32 GetEvictRefusedCount() const { return EvictRefusedCount; }

private:
    friend class FWmsWorker;
    friend class FWmsWriteScope;
    int32 InFlightWriters = 0;
    struct FVelocityReservation
    {
        TWeakObjectPtr<AActor> Actor;
        TWeakObjectPtr<class UPrimitiveComponent> Primitive;
        FName BodyId;
        FVector DeltaCmS;
        uint64 Session;
    };
    TMap<FGuid,FVelocityReservation> QueuedVelocity;
    void DeliverVelocityChange(FGuid Ticket);
    bool bClosing = false;
    bool bManagedDetached = false;
    bool bCloseCommitSubmitted = false;
    bool bCloseHandoffSubmitted = false;
    double CloseWorldTime = 0.;
    void AdvanceManagedClose(UWorld* World);
    bool IsBoundaryQuiet(UWorld* World) const;

    class FWmsWorker* Worker = nullptr;
    std::shared_ptr<std::atomic<bool>> Retirement;
    FName ZoneId;
    FString WorldId;
    FString RootDir;
    EWmsDoctrineState State = EWmsDoctrineState::Inactive;
    FString LastError;
    wms::Receipt LatestReceipt;
    bool bHasReceipt = false;
    int64 ProviderFence = 0;
    int64 StorageRevision = 0;
    int64 StorageEpoch = 1;
    uint64 SessionSerial = 0;
    uint64 PendingJobToken = 0;
    bool bActivationHadSnapshot = false;
    bool bPendingRecapture = false;
    bool bCommitInFlight = false;
    bool bLeaseHeld = false;
    bool bWaitingLeaseRelease = false;
    bool bHasCommittedFingerprint = false;
    FString CommittedFingerprint;
    FString PendingCommitFingerprint;
    wms::Receipt PendingCommitReceipt;
    uint64 PendingCommitToken = 0;
    int64 PendingCommitFence = 0;
    int64 PendingCommitBaseRevision = 0;
    int32 PendingCommitBaseAttempt = 0;

    // Restore/activation staging plan kept only while operation active; cleared after publish/abort.
    TArray<FWmsCopperBody> StagedPlanBodies;
    int64 StagedPlanSnapshotFence = 0;
    int64 StagedPlanEpoch = 1;
    int64 StagedPlanRevision = 0;
    FString StagedPlanChecksum;
    FString StagedPlanReceiptId;
    bool bStagingPlanValid = false;
    uint64 StagedPlanToken = 0;
    int32 StagedRestoreAttempt = 0;
    bool bActivationPublishPending = false;
    bool bActivationReady = false;
    std::shared_ptr<wms::HandoffLease> HeldLease;
    std::shared_ptr<wms::SessionLease> HeldSessionLease;
    bool bSessionHeld = false;
    bool bHandoffCancelRequested = false;
    bool bHandoffVerifiedPaused = false;
    wms::Receipt PendingHandoffReceipt;
    int64 PendingHandoffFence = 0;
    uint64 PendingHandoffToken = 0;

    // Worker stats/completions (drained on Game Thread)
    int32 WorkerStorageOps = 0;
    int32 AuditStart = WmsOpAudit::Violations.load();
    uint32 LastWorkerThreadId = 0;
    uint64 LastCanonicalBytes = 0;
    uint64 LastRawBytes = 0;
    int32 QueueHighWater = 0;
    int32 PendingRequestCount = 0;
    int32 PendingReleases = 0;
    int32 CommitSuccessCount = 0;
    int32 CommitRefusedCount = 0;
    int32 EvictRefusedCount = 0;

    wms::FaultPlan TestCommitFault;
    bool bHasTestFault = false;
    int32 TestFailRestoreAfterBodies = -1;
    bool bTestFailDetach = false;
    bool bDetachInProgress = false;
#if WITH_DEV_AUTOMATION_TESTS
    TFunction<void(int32)> DetachProbe;
#endif
    int32 TestWorkerDelayMs = 0;
    bool bTestPauseHandoff = false;
    bool bNextCommitIsCut = false;

    bool CaptureLiveSnapshot(UWorld* World, FWmsCopperSnapshot& Out, FString& OutError, const AActor* Only=nullptr) const;
    bool ComputeLiveFingerprint(UWorld* World, FString& OutFingerprint, FString& OutError) const;
    bool ApplyRestorePlan(UWorld* World, const TArray<FWmsCopperBody>& Bodies, bool bActivation, FString& OutError);
    bool DetachLiveActors(UWorld* World, FString& OutError, int32& OutDestroyed, int64& OutReleasedMassBytes);
    bool PublishAtomicHandoff(UWorld* World, uint64 Token);
    bool PublishRestorePlan(UWorld* World, uint64 Token);
    void FailActive(const FString& Why);
    void EnsureWorker();
    void ReleaseLeaseAsync(std::shared_ptr<wms::HandoffLease> Lease);
    EWmsDoctrineState LiveStateAfterFailedHandoff(bool bDirty) const;
};

#if WITH_DEV_AUTOMATION_TESTS
// Test-only bridge to the production envelope builder (no production caller).
GAME_API bool WmsTestBuildEnvelopeRaw(const TArray<FWmsCopperBody>& Bodies, const FString& WorldId, const FString& ZoneId,
                                      int64 Epoch, const FString& TxId, const FString& Kind, int64 BaseRev, int64 Rev, int64 Fence,
                                      std::string& OutRaw, std::string& OutError);
#endif
