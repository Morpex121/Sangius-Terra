#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Runes/RuneTypes.h"
#include "Terrain/StTerrainZoneHeight.h"
#include "PlayableLabDirector.generated.h"

class APawn;
class APlayerController;
class AStTerrainLabGameMode;
class AMaterialLabHeatPad;
class UInputComponent;
class UMaterialStateComponent;
class UPlayableLabHud;
class UStaticMeshComponent;
class UTextRenderComponent;

enum class EPlayableThermalCycle : uint8
{
    Idle = 0,
    Frozen = 1,
    Complete = 2
};

// TERRALAB-PLAYABLE-EXPERIENCE-1: director of the playable TerraLab slice.
// Spawned by AStTerrainLabGameMode only on the L_TerraLab map. It builds the
// start-terrace stations around the existing spawn platform (water basin,
// thermal slab + copper sample, slice log, field court, signposts), installs
// the guide/journal HUD, records real cast feedback and MaterialState values,
// and saves/loads the journal (world bodies stay owned by UZoneStateSubsystem).
UCLASS()
class GAME_API APlayableLabDirector : public AActor
{
    GENERATED_BODY()

public:
    APlayableLabDirector();

    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    void SetupPlayableSlice(const FVector& InOriginCm, APawn* InPawn, AStTerrainLabGameMode* InGameMode);

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    int32 GetObjectiveCount() const { return ObjectiveTitles.Num(); }

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    bool IsObjectiveDone(int32 Index) const;

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    int32 GetCompletedObjectiveCount() const;

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    FString GetJournalText() const;

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    FString GetFeedbackText() const { return FeedbackText; }

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    AActor* GetWaterSample() const { return WaterSample; }

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    AActor* GetCopperSample() const { return CopperSample; }

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    AActor* GetLogSample() const { return LogSample; }

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    AMaterialLabHeatPad* GetHeatPad() const { return HeatPad; }

    // Test / playtest seam: run one poll of the live objectives and refresh the HUD.
    void RunObjectivePoll();

    /** Script/MCP seam for the F5 / F6 actions (same code path as the keys). */
    UFUNCTION(BlueprintCallable, Category="TerraLab|Playable")
    bool SaveJournalForPlayer();
    bool RequestWorldSnapshot();

    UFUNCTION(BlueprintCallable, Category="TerraLab|Playable")
    bool LoadJournalForPlayer();

    /** Script/MCP seam for the R action (same code path as the key). */
    UFUNCTION(BlueprintCallable, Category="TerraLab|Playable")
    void RestoreAimedSampleForPlayer() { OnResetSamplePressed(); }

    /** Diagnostic-only HUD toggle for comparable performance measurements. */
    UFUNCTION(BlueprintCallable, Category="TerraLab|Playable")
    void SetGuideHudDiagnosticsVisible(bool bVisible);

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    bool IsGuideHudDiagnosticsVisible() const { return bHudDiagnosticsVisible; }

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    FString GetNextHintText() const;

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    int32 GetLogLineageCount() const;

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    FString GetTelemetryText() const;

    UFUNCTION(BlueprintPure, Category="TerraLab|Playable")
    FString GetCombinedExperimentText() const;

#if WITH_DEV_AUTOMATION_TESTS
    // Test seam: reset a station by index (0 water, 1 copper, 2 log, 3..5 field)
    // without depending on a focused player camera.
    void DebugLabResetStation(int32 StationIndex) { RespawnStation(StationIndex); }
    // Test seams: mirror the real pre-cast snapshot + post-cast events.
    void DebugCaptureLogPiecesForTest();
    void DebugCastRequestedForTest() { HandleCastRequested(); }
    void DebugCastFeedbackForTest(bool bAccepted, ERuneId LeadRune, AActor* HitActor, FVector HitPosition);
    void DebugResetObjectivesForTest();
    bool DebugYardLink(int32 Side,bool Connect) { return SetYardJoint(Side,Connect); }
#endif

protected:
    UFUNCTION()
    void OnChainChanged();

    UFUNCTION()
    void HandleCastRequested();

    UFUNCTION()
    void HandleCastFeedback(bool bAccepted, ERuneId LeadRune, int32 ChainLength,
        AActor* HitActor, FString Reason, FVector HitPosition);

private:
    bool bCE1Metrics=false,bCE1Step=false;
    uint64 CE1StepFrame=0;
    double CE1ConfirmUntil=0.;
    int64 CE1RestoreRevision=0;
    void ToggleLabPause();
    void StepLabFrame();
    void ToggleLabMetrics();
    void CycleLabIndex();
    void CycleLabDebt();
    void ReloadLabWorld();
    void OnSavePressed();
    void OnLoadPressed();
    void OnResetSamplePressed();
    void ToggleWoodGrip();
    void RotateWoodGrip();
    void InspectCraft();
    void ToggleWorkshop();
    void InspectRegion();
    void TransferWorkshopLot();
    void BlendWorkshopLots();
    void SortWorkshopLots();
    void CastWorkshopLot();
    void ProcessWorkshopLots(bool Sorting);
    uint64 LastCargoFrame=MAX_uint64;
    int32 CraftOffset=0;
    void UpdateWoodGrip(float DeltaSeconds);
    void ReleaseWoodGrip();
    void SaveForestForPlayer();
    TWeakObjectPtr<class UPrimitiveComponent> HeldWood;
    FQuat WoodRotation = FQuat::Identity;
    double WoodDistance = 0.;
    double GripTensionN=0.;
    double GripExtension=-1.;
    double GripSampleS=-1.;
    FVector WoodLocalContact = FVector::ZeroVector;
    uint64 LastWoodGripFrame = MAX_uint64;
    uint64 LastWoodTurnFrame = MAX_uint64;
    void EnsurePawnBindings();
    void LoadZoneHeights();
    float GroundZ(float X, float Y) const;

    void BuildStations();
    void BindExchangeIds();
    void SpawnBuildYard();
    void TraceBuildYard();
    void ToggleYardJoint();
    bool SetYardJoint(int32 Side, bool Connect);
    void UpdateYardJoints();
    bool WorkshopConnected() const;
    bool SaveYard();
    bool LoadYard();
    bool bYardLoadFailed = false;
    TWeakObjectPtr<class UPhysicsConstraintComponent> YardJoints[2];
    TWeakObjectPtr<class AStTerrainWorld> RegionTerrain;
    TWeakObjectPtr<AActor> YardDeck;
    TWeakObjectPtr<AActor> YardNorth;
    TWeakObjectPtr<AActor> YardSouth;
    AActor* SpawnSign(const FString& Text, float X, float Y, const FLinearColor& Color);
    void SpawnWaterSample();
    void SpawnCopperStation();
    void SpawnSliceLog();
    void SpawnFieldProps();
    AActor* SpawnFieldPropAt(int32 Index);
    void SpawnGroveAndLakeSigns();
    void RespawnSample(AActor* Sample);
    void RespawnStation(int32 StationIndex);
    void CollectLogLineage();
    int32 DestroyLogLineage();
    FVector StationAnchor(int32 StationIndex) const;
    void ActivateHeatPad();

    void InstallHud();
    void LoadJournal();
    bool SaveJournal(bool bBackground=false);
    bool FrameScene(class UTerraSystemsSave& S,bool Loading);
    bool bFrameAttempted=false;
    bool LoadJournalFromSlot();
    void AppendJournal(const FString& Line);
    void SetFeedback(const FString& Text, const FLinearColor& Color);
    void CompleteObjective(int32 Index);
    void EvaluateObjectives();
    FString DescribeMaterial(const AActor* Actor) const;
    FString BuildObjectivesText() const;
    FString BuildTelemetryText() const;
    FString BuildJournalText() const;
    FString BuildStatusText() const;
    FString BuildControlsText() const;
    void RefreshPanels();
    bool ValidateAndStoreLogLedger();
    bool IsWaterFrozenState(const UMaterialStateComponent* State) const;

    UPROPERTY(Transient)
    TObjectPtr<UPlayableLabHud> Hud;

    UPROPERTY(Transient)
    TObjectPtr<AActor> WaterSample;

    UPROPERTY(Transient)
    TObjectPtr<AActor> CopperSample;

    UPROPERTY(Transient)
    TObjectPtr<AActor> GroundPlate;

    UPROPERTY(Transient)
    TObjectPtr<AActor> LabPool;
    bool CreateLabPool();
    void AdvanceLabPool(float DeltaSeconds);
    void AdvanceWorldBatch(float DeltaSeconds);
    double LabPoolCarryJ=0.;
    TMap<FName,FVector2D> PendingPoolContacts;
    TMap<TWeakObjectPtr<AActor>,FVector2D> PoolContacts;

    UPROPERTY(Transient)
    TObjectPtr<AActor> LogSample;

    UPROPERTY(Transient)
    TObjectPtr<AMaterialLabHeatPad> HeatPad;

    UPROPERTY(Transient)
    TArray<TObjectPtr<AActor>> FieldProps;

    // Cut halves + kerf chips created from the Playable slice log (all generations).
    // Lab reset destroys these with the log so R never leaves orphaned pieces.
    UPROPERTY(Transient)
    TArray<TObjectPtr<AActor>> LogLineagePieces;

    TArray<FVector> PreCastFieldPositions;

    TWeakObjectPtr<APawn> BoundPawn;
    UFUNCTION()
    void ObserveCargoContact(UPrimitiveComponent* SelfComponent,AActor* OtherActor,
        UPrimitiveComponent* OtherComponent,FVector NormalImpulse,const FHitResult& Hit);
    void UnbindContactObserver();
    bool bEnabledHitEvents=false;
    uint64 MeasuredFrame=MAX_uint64;
    double MeasuredNs=0.,MeasuredTime=-1.;
    uint64 ContactFrame=0;
    TSet<TWeakObjectPtr<UPrimitiveComponent>> ContactBodies;
    double ContactNs=0.;
    double ContactTime=-1.;
    TWeakObjectPtr<AStTerrainLabGameMode> LabGameMode;
    FVector OriginCm = FVector::ZeroVector;
    FVector CopperAnchorCm = FVector::ZeroVector;
    FVector LogAnchorCm = FVector::ZeroVector;
    FVector WaterAnchorCm = FVector::ZeroVector;
    TArray<FVector> FieldPropAnchors;

    StTerrain::FZoneHeightCtx HeightCtx;
    TArray<StTerrain::FZoneDef> ZoneStorage;
    bool bHeightsLoaded = false;

    TArray<FString> ObjectiveTitles;
    TArray<FString> ObjectiveExpected;
    TArray<FString> ObjectiveHints;
    TArray<bool> ObjectivesDone;
    TArray<FString> Journal;
    FString FeedbackText;
    FLinearColor FeedbackColor = FLinearColor(0.94f, 0.96f, 1.0f, 1.0f);
    FString LastPanelsKey;
    float PlaySeconds = 0.f;
    float PollAccumulator = 0.f;
    bool bKeysBound = false;
    bool bHudInstalled = false;
    bool bSuppressCompleteLog = false;
    bool bHudDiagnosticsVisible = true;

    // P3 causal experiment tracking (current live state; history lives in
    // ObjectivesDone + Journal and is not erased by R or F6).
    float CopperBaselineT = 293.15f;
    float WaterBaselineT = 293.15f;
    bool bCopperTouchedByExperiment = false;
    bool bWaterTouchedByExperiment = false;

    bool bLogSliceLedgerValid = false;
    double LastLogSliceSrcKg = 0.0;
    double LastLogSlicePiecesKg = 0.0;
    double LastLogSliceKerfKg = 0.0;
    int32 LastLogSliceChips = 0;
    bool bHasLastLogSliceResult = false;

    bool bFieldCastCandidate = false;
    TArray<FVector> FieldCastBaseline;

    // Optional combined experiment: freeze fresh water, then cast a heat rune
    // near it while it is frozen; observe the real thermal-area thaw.
    EPlayableThermalCycle ThermalCycleState = EPlayableThermalCycle::Idle;
    bool bPreCastWaterFrozen = false;
    float PreCastWaterT = 0.f;
    bool bThermalCycleHeatCast = false;
    float ThermalCycleFreezeT = 0.f;
    float ThermalCycleThawT = 0.f;
};
