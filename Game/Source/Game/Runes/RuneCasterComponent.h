#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataTable.h"
#include "RuneTypes.h"
#include "RuneCastSpeed.h"
#include "ResonanceComponent.h"
#include "RuneCasterComponent.generated.h"

class UNiagaraSystem;
class UDataTable;
class UTexture2D;
class UAnimSequence;
class USkeletalMeshComponent;
struct FStreamableHandle;
class URuneLoadoutComponent;
class UResonanceComponent;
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
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRunePresentationReady);
DECLARE_DELEGATE_RetVal_OneParam(TArray<FRune>, FRuneCastChainProvider, const FVector&);

UCLASS(Config=Game, ClassGroup=(Runes), meta=(BlueprintSpawnableComponent))
class GAME_API URuneCasterComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    URuneCasterComponent();

    UFUNCTION(BlueprintCallable, Category = "Runes")
    bool CastAtCursor();

    /**
     * Speed of the most recent accepted cast. Presentation reads this to pick the
     * animation length, and the chain-builder menu uses it to preview the cost
     * before the player commits. ECastSpeed::None means nothing cast yet.
     */
    UFUNCTION(BlueprintPure, Category = "Runes")
    ECastSpeed GetLastCastSpeed() const { return LastCastSpeed; }

    void SetCastChainProvider(FRuneCastChainProvider Provider) { CastChainProvider = MoveTemp(Provider); }

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes")
    float TraceDistance = 5000.0f;

    /** Cosmetic admission feedback; does not assert deferred physical completion. */
    UPROPERTY(Config, EditDefaultsOnly, Category = "Runes|Presentation")
    TSoftObjectPtr<UNiagaraSystem> AcceptedCastEffect;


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
    void CacheRunePresentation();
    void PlayAcceptedGesture(ERuneId LeadRune);

    UPROPERTY(Transient)
    TObjectPtr<UDataTable> LoadedPresentationTable;
    UPROPERTY(Transient)
    TMap<ERuneId, TObjectPtr<UTexture2D>> RuneIcons;
    UPROPERTY(Transient)
    TMap<ERuneId, TObjectPtr<UAnimSequence>> RuneGestures;
    UPROPERTY(Transient)
    TObjectPtr<USkeletalMeshComponent> GestureMesh;
    TSharedPtr<FStreamableHandle> PresentationLoad;

    void PlayAcceptedCastEffect(const FVector& Location, const FVector& Normal);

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
    bool DispatchRoomCast(ARunePhysicsTestItem& Item, const TArray<FRune>& Chain, const FRuneCastContext& Context);
    bool PayRoomReservation(uint64 Id);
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
