#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RuneTypes.h"
#include "FieldState.h"
#include "Engine/TimerHandle.h"
#include "RuneLoadoutComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnChainChanged);

UCLASS(ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class GAME_API URuneLoadoutComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    URuneLoadoutComponent();

    UFUNCTION(BlueprintCallable, Category = "Loadout")
    void AddSlotToChain(int32 SlotIndex);

    UFUNCTION(BlueprintCallable, Category = "Loadout")
    void ClearChain();

    /** Toggle the optional auto-clear: after AutoClearDelay seconds without a new
     *  rune input the pending chain clears itself (owner-requested convenience). */
    UFUNCTION(BlueprintCallable, Category = "Loadout")
    void ToggleAutoClear();
    UFUNCTION(BlueprintPure, Category = "Loadout")
    bool IsAutoClearEnabled() const { return bAutoClearChain; }

    UFUNCTION(BlueprintCallable, Category = "Loadout")
    void CycleSlotRune(int32 SlotIndex, int32 Delta);

    /** LOG-44 UI: install any rune (incl. TheOne/Cosmos) into a socket from the picker. */
    UFUNCTION(BlueprintCallable, Category = "Loadout")
    void SetSlotRune(int32 SlotIndex, ERuneId Rune);

    UFUNCTION(BlueprintCallable, Category = "Loadout")
    ERuneId GetSlotRune(int32 SlotIndex) const;

    UFUNCTION(BlueprintPure, Category = "Loadout")
    const TArray<FRune>& GetPendingChain() const { return PendingChain; }

    /**
     * Longest chain the owner's resonance allows right now. Falls back to 5 when no
     * resonance component is present (test rigs, dummies). Canon: docs/CANON.md 7.
     */
    UFUNCTION(BlueprintPure, Category = "Loadout")
    int32 GetMaxChainLength() const;

#if WITH_DEV_AUTOMATION_TESTS
    /** Test support only: seeds the pending chain verbatim (including
     *  out-of-range magnitudes the public AddSlotToChain can never
     *  produce) so automation tests can exercise validator rejections
     *  end-to-end through CastAtCursor. Never in Test/Shipping builds. */
    void DebugSetPendingChainForTesting(const TArray<FRune>& NewChain);
#endif

    UFUNCTION(BlueprintPure, Category = "Loadout")
    float PreviewThermalShock() const;

    UFUNCTION(BlueprintPure, Category = "Loadout")
    FFieldState PreviewFieldState() const;

    UFUNCTION(BlueprintCallable, Category = "Loadout")
    AActor* SpawnDummyInFront();

    UPROPERTY(BlueprintAssignable, Category = "Loadout")
    FOnChainChanged OnChainChanged;

private:
    friend class URuneCasterComponent;
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FRuneRoomPayerTestAccess;
#endif
    bool IsRoomLoadoutAuthorityActive() const;
    void RevokeRoomLoadoutAuthority();
    void AdvanceRoomChainRevision();
    uint64 RoomLoadoutEpoch=0, RoomChainRevision=0;
    bool bRoomLoadoutActive=false;

protected:
    virtual void OnRegister() override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void OnUnregister() override;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Loadout")
    TArray<ERuneId> Slots;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Loadout")
    TArray<FRune> PendingChain;

    UPROPERTY(EditDefaultsOnly, Category = "Loadout")
    float DummySpawnDistance = 300.0f;

    /** Invoker-style rolling buffer size: new rune shifts out the oldest when full. */
    UPROPERTY(EditDefaultsOnly, Category = "Loadout")
    int32 ChainBufferSize = 5;
    UPROPERTY(EditDefaultsOnly, Category = "Loadout")
    bool bAutoClearChain = false;
    UPROPERTY(EditDefaultsOnly, Category = "Loadout")
    float AutoClearDelay = 15.0f;
    FTimerHandle AutoClearTimer;
};
