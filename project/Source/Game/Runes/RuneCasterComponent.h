#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataTable.h"
#include "RuneTypes.h"
#include "RuneCastSpeed.h"
#include "ResonanceComponent.h"
#include "RuneCasterComponent.generated.h"

class AActor;
class UNiagaraSystem;
class UDataTable;
class UTexture2D;
class UAnimSequence;
class USkeletalMeshComponent;
struct FStreamableHandle;
class URuneLoadoutComponent;
class UResonanceComponent;
class UCastPresentationComponent;
class ARunePhysicsTestRoom;
class ARunePhysicsTestItem;
struct FRuneCastContext;

/**
 * One row of the rune presentation table: which icon and gesture
 * belong to a rune. Owned here because the table is a caster-side
 * cosmetic concern and nothing else reads it.
 */
USTRUCT(BlueprintType)
struct FRunePresentationRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rune")
    ERuneId Rune = ERuneId::Fehu;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rune")
    TSoftObjectPtr<UTexture2D> Icon;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rune")
    TSoftObjectPtr<UAnimSequence> Gesture;

    /** World/target Niagara effect spawned at the cast impact point for this rune.
     *  Null falls back to the caster's generic AcceptedCastEffect. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rune")
    TSoftObjectPtr<UNiagaraSystem> CastEffect;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRunePresentationReady);
DECLARE_DELEGATE_RetVal_OneParam(TArray<FRune>, FRuneCastChainProvider, const FVector&);

// TERRALAB-PLAYABLE-EXPERIENCE-1: UI/journal feedback for every CastAtCursor
// exit (accepted cast or refusal reason). Presentation-only; never affects
// admission, payment or physics.
DECLARE_DYNAMIC_MULTICAST_DELEGATE_SixParams(FOnCastFeedback,
    bool, bAccepted, ERuneId, LeadRune, int32, ChainLength,
    AActor*, HitActor, FString, Reason, FVector, HitPosition);

// Presentation-only pre-cast notification: lets journal/lab UI snapshot the
// current world actor set before a cast spawns cut pieces. No gameplay effect.
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCastRequested);

UCLASS(Config=Game, ClassGroup=(Runes), meta=(BlueprintSpawnableComponent))
class GAME_API URuneCasterComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    URuneCasterComponent();

    UFUNCTION(BlueprintCallable, Category = "Runes")
    bool CastAtCursor();

    /** OWNER FEATURE 14: penetrating energy cast. When enabled, an accepted cast
     *  propagates along the aim path beyond the first hit, applying the same chain
     *  to additional targets until a resonance-derived energy budget is exhausted.
     *  Resonance itself is never depleted by propagation (LOG-43). Default on;
     *  disable (or r.Rune.PenetratingCast 0) to recover single-target behavior. */
    UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Runes")
    bool bPenetratingCast = true;

    /** Applies the chain to additional targets along Direction beyond InitialHit,
     *  spending RunePhysicsTuning::CastEnergyBudget(resonance). The initial hit is
     *  applied by the normal cast path; this returns the number of ADDITIONAL
     *  targets affected. No extra resonance spend per hit (LOG-43). */
    int32 PropagateCastAlongPath(const TArray<FRune>& Chain, const FVector& Origin,
        const FVector& Direction, AActor* InitialHit, const FVector& InitialHitPoint,
        UResonanceComponent* Resonance, const TArray<AActor*>* InitialCutPieces = nullptr);

    /** Additional targets affected by the most recent cast's propagation (0 when
     *  single-target). Diagnostic/test observable; does not affect admission. */
    UFUNCTION(BlueprintPure, Category = "Runes")
    int32 GetLastPenetrationHits() const { return LastPenetrationHits; }

    /**
     * Speed of the most recent accepted cast. Presentation reads this to pick the
     * animation length, and the chain-builder menu uses it to preview the cost
     * before the player commits. ECastSpeed::None means nothing cast yet.
     */
    UFUNCTION(BlueprintPure, Category = "Runes")
    ECastSpeed GetLastCastSpeed() const { return LastCastSpeed; }

    void SetCastChainProvider(FRuneCastChainProvider Provider) { CastChainProvider = MoveTemp(Provider); }

    // LOG-48 fix 2 (2026-11-28): the 2 km polygon spreads zones 600-900 m out and
    // scatter props across the floor; the old 50 m trace only ever hit the floor
    // from spawn (RUNECAST hit=Actor_0 effect=0). 500 m reaches scatter/soil/zone
    // props once the player is anywhere near them. Per-instance override still available.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes")
    float TraceDistance = 50000.0f;

    /** Cosmetic admission feedback; does not assert deferred physical completion. */
    UPROPERTY(Config, EditDefaultsOnly, Category = "Runes|Presentation")
    TSoftObjectPtr<UNiagaraSystem> AcceptedCastEffect;

    /** Per-rune world/target Niagara effects, config-driven (DefaultGame.ini).
     *  Spawned at the cast impact point; falls back to the presentation table
     *  CastEffect, then to the generic AcceptedCastEffect. No character gestures. */
    UPROPERTY(Config, EditDefaultsOnly, Category = "Runes|Presentation")
    TMap<ERuneId, TSoftObjectPtr<UNiagaraSystem>> RuneCastEffectMap;


    UPROPERTY(Config, EditDefaultsOnly, Category = "Runes|Presentation")
    TSoftObjectPtr<UDataTable> RunePresentationTable;

    UPROPERTY(Config, EditDefaultsOnly, Category = "Runes|Presentation")
    FName GestureSlot = TEXT("DefaultSlot");

    /** Enables cosmetic rune cast gestures without changing cast admission or effects. */
    UPROPERTY(Config, EditDefaultsOnly, Category = "Runes|Presentation")
    bool bEnableCastGesture = false;

    UFUNCTION(BlueprintPure, Category = "Runes|Presentation")
    UTexture2D* GetRuneIcon(ERuneId Rune) const;

    UPROPERTY(BlueprintAssignable, Category = "Runes|Presentation")
    FRunePresentationReady OnPresentationReady;

    /** Broadcast on every CastAtCursor exit: accepted cast or refusal reason. */
    UPROPERTY(BlueprintAssignable, Category = "Runes|Presentation")
    FOnCastFeedback OnCastFeedback;

    /** Broadcast at the start of CastAtCursor (presentation lab snapshot hook). */
    UPROPERTY(BlueprintAssignable, Category = "Runes|Presentation")
    FOnCastRequested OnCastRequested;

    /** CS3: per-speed presentation component created on BeginPlay (CANON 7-8). */
    UFUNCTION(BlueprintPure, Category = "Runes|Presentation")
    UCastPresentationComponent* GetCastPresentation() const { return CastPresentation; }

    /**
     * CS3 presentation hook: returns resonance after an interrupted cast
     * presentation. Never called from cast admission or payment. Uses the
     * existing UResonanceComponent friend access because the channel exposes
     * no public refund entry point (CS3 dependency note for the main session).
     */
    void RefundPresentationResonance(float Amount);

    /** CS3 presentation hook: stops the cosmetic gesture on interrupt. */
    void StopPresentationGesture();

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void OnUnregister() override;

    UPROPERTY(VisibleAnywhere, Category = "Runes")
    TObjectPtr<URuneLoadoutComponent> Loadout;

private:
    /** Speed resolved during the current CastAtCursor call, consumed on success. */
    ECastSpeed PendingCastSpeed = ECastSpeed::None;

    /** Speed of the last accepted cast, mirrored for presentation and UI. */
    ECastSpeed LastCastSpeed = ECastSpeed::None;

    /** OWNER FEATURE 14: additional targets hit by the last cast's propagation. */
    int32 LastPenetrationHits = 0;
    void CacheRunePresentation();
    void PlayAcceptedGesture(ERuneId LeadRune);

    /** CS3: starts the per-speed presentation after an accepted cast. */
    void StartCastPresentation(const TArray<FRune>& Chain);

    /** CS3: read-only channel capture before payment, for interrupt refunds. */
    float PresentationChannelBefore = 0.f;

    UPROPERTY(Transient)
    TObjectPtr<UCastPresentationComponent> CastPresentation;

    UPROPERTY(Transient)
    TObjectPtr<UDataTable> LoadedPresentationTable;
    UPROPERTY(Transient)
    TMap<ERuneId, TObjectPtr<UTexture2D>> RuneIcons;
    UPROPERTY(Transient)
    TMap<ERuneId, TObjectPtr<UAnimSequence>> RuneGestures;
    UPROPERTY(Transient)
    TMap<ERuneId, TObjectPtr<UNiagaraSystem>> RuneCastEffects;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> GestureMesh;
    TSharedPtr<FStreamableHandle> PresentationLoad;

    void PlayAcceptedCastEffect(const FVector& Location, const FVector& Normal, ERuneId LeadRune);

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraSystem> LoadedAcceptedCastEffect;

    TSharedPtr<FStreamableHandle> AcceptedCastEffectLoad;

    friend class URuneLoadoutComponent;
    friend class UResonanceComponent;
    friend class ARunePhysicsTestRoom;
    friend class ARunePhysicsTestItem;
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FRuneRoomPayerTestAccess;
#endif
    bool ApplyWorldThermalEffects(const TArray<FRune>& Chain, const FRuneCastContext& Context, const AActor* DirectHit);
    bool DispatchRoomCast(ARunePhysicsTestItem& Item, const TArray<FRune>& Chain, const FRuneCastContext& Context);
    /** Production cursor reservation: seed the caster reservation FIRST (so the payer
     *  debit captures D.CastId=RoomReservationId), then ReserveRoomSpend. Returns false
     *  if the caster is not enrolled or the item has no source-owner generation. */
    bool BeginRoomReservation(ARunePhysicsTestRoom& Room, ARunePhysicsTestItem& Item, const TArray<FRune>& Chain);
    bool PayRoomReservation(uint64 Id);
    /** Post-commit completion (notify/emit/chain-clear/release); debit already committed. */
    bool FinishRoomPayment(uint64 Id);
    bool PrepareRoomPayment(uint64 Id);
    void CommitRoomPaymentNoNotify();
    bool NotifyPayer_Internal(uint64 Id, UResonanceComponent::FRoomNotification& Out) const;
    UResonanceComponent::FRoomPreparedDebit PreparedRoomDebit;
    bool bRoomDebitPrepared=false;
    void CancelRoomReservation(uint64 Id);
    bool RoomReservationMatches(const ARunePhysicsTestRoom& Room, const ARunePhysicsTestItem& Item) const;
    bool IsRoomCasterAuthorityActive() const;
    void RevokeRoomCasterAuthority();
    void RevokeRoomLoadoutReservation(const URuneLoadoutComponent& Source);
    uint64 ReservedLoadoutEpoch=0, ReservedChainRevision=0;
    uint64 RoomCasterEpoch=0, ReservedCasterEpoch=0, PayerDebitId=0;
    bool bRoomCasterActive=false;
    TWeakObjectPtr<URuneLoadoutComponent> ReservedLoadout;
    uint64 ReservedEnrollment=0;
    TWeakObjectPtr<ARunePhysicsTestRoom> ReservedRoom;
    TWeakObjectPtr<ARunePhysicsTestItem> ReservedItem;
    TWeakObjectPtr<UResonanceComponent> ReservedPayer;
    TArray<FRune> ReservedChain;
    uint64 RoomReservationId=0, NextRoomReservationId=0, ReservedGeneration=0;
    float ReservedCost=0;
    bool bRoomPaid=false, bRoomPaying=false, bRoomDispatch=false;
    FRuneChain CurrentChain;
    FRuneCastChainProvider CastChainProvider;
};
