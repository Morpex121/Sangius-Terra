// R1 RESONANCE-CHANNEL MVP (accounting/validation only).
//
// Model (RESONANCE_MVP_TESTPLAN.md, user-approved):
//   * The channel is THROUGHPUT, not mana and not a hard cap. A cast is
//     NEVER blocked by insufficient channel; the only rejections are
//     invalid chains (length / per-rune magnitude limits).
//   * Available = CurrentChannel * DragonBloodMultiplier (x1.5 while DB).
//   * Growth: BaseCapacity * (1 + Practice)^0.7, no upper bound (CANONICAL).
//   * Overload: allowed. The channel goes to 0 (never negative), the
//     overspend amount is recorded and broadcast via OnOverload. Risk
//     effects (damage / rune plague / mutation) have NO design formulas
//     yet and stay TODO/UNIMPLEMENTED.
//   * Recovery: +5/s, never reduces stored channel, clamped to the grown
//     capacity (x1.5 while DB) - a RECOVERY ceiling, not a spend cap.
//   * Recovery cadence: 1 s looping timer (RECOVERED log once per second).
//
// Constants live in RuneTuning::Resonance_* (RuneEffects.h).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "RuneTypes.h"
#include "RuneEffects.h"
#include "RuneCastSpeed.h"
#include "ResonanceComponent.generated.h"

class URuneMatrix;
class URuneCasterComponent;
struct FRuneRoomPayerTestAccess;

/** Why a chain was rejected by the resonance validator. */
UENUM(BlueprintType)
enum class EResonanceRejection : uint8
{
	EmptyChain UMETA(DisplayName = "Empty chain"),
	ChainLength UMETA(DisplayName = "Chain length out of range"),
	RuneMagnitude UMETA(DisplayName = "Rune magnitude out of range")
};

/** Data captured for every overload (overspend) event. Risk effects TODO. */
USTRUCT(BlueprintType)
struct GAME_API FResonanceOverloadRecord
{
	GENERATED_BODY()

	/** Total chain cost (CalculateCost). */
	UPROPERTY(BlueprintReadOnly, Category = "Resonance")
	float Cost = 0.f;

	/** Available throughput at spend time (after Dragon Blood). */
	UPROPERTY(BlueprintReadOnly, Category = "Resonance")
	float Available = 0.f;

	/** Overspend amount = Cost - Available. */
	UPROPERTY(BlueprintReadOnly, Category = "Resonance")
	float Amount = 0.f;

	/** Practice value at spend time. */
	UPROPERTY(BlueprintReadOnly, Category = "Resonance")
	float PracticeAtSpend = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnResonanceOverload,
	const FResonanceOverloadRecord&, Record);

/**
 * Broadcast whenever resonance/void state mutates: TrySpend (normal and
 * overload paths), Recover, AddVoidEnergy, ZeroChannel, SetDragonBloodActive,
 * room-debit notification and reservation cancel. Parameterless by design
 * (mirrors FOnDeath/FOnStagger): handlers read the public getters
 * (GetCurrentChannel / GetAvailableChannel / ComputeGrowth / GetVoidEnergy).
 * Teardown (EndPlay / OnUnregister authority revoke) does not broadcast.
 */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnResonanceChanged);

UCLASS(ClassGroup = (Gameplay), meta = (BlueprintSpawnableComponent))
class GAME_API UResonanceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UResonanceComponent();

	// ------------------------------------------------------------------
	// Queries (const)
	// ------------------------------------------------------------------

	/** Practice-scaled capacity: Base * (1 + Practice)^0.7, unbounded. */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	float ComputeGrowth() const;

	/** Raw channel state (before the Dragon Blood multiplier). */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	float GetCurrentChannel() const { return CurrentChannel; }

	/** Available throughput = CurrentChannel * (DB ? 1.5 : 1.0). */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	float GetAvailableChannel() const;

	/**
	 * Chain length limits for the current throughput. Drives how many runes a chain
	 * can hold and which cast speeds are unlocked. See docs/CANON.md section 7.
	 */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	FRuneCastLimits GetCastLimits() const;

	/**
	 * Adds void energy directly. Used by the cast pipeline to charge the
	 * per-speed void price (impulse 0.01, cast 0.02, ritual 0.05 per rune) and
	 * by a broken ritual, which still touches the void even when interrupted.
	 * Clamped to the canonical void maximum.
	 */
	UFUNCTION(BlueprintCallable, Category = "Resonance")
	void AddVoidEnergy(float DeltaVoid);

	/**
	 * Empties the channel without refunding. A completed ritual leaves the caster
	 * with nothing to push until the channel recovers.
	 */
	UFUNCTION(BlueprintCallable, Category = "Resonance")
	void ZeroChannel();

	/** Dragon Blood flag (temporary +50% available throughput). */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	bool IsDragonBloodActive() const { return bDragonBloodActive; }

	/** Total practice gained across spends (feeds ComputeGrowth). */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	float GetPractice() const { return Practice; }

	/**
	 * Persistent void energy from Mechanic 2 (the void price), 0..10.
	 * Grows by RuneTuning::Resonance_VoidGainPerCast on every spend
	 * (+ Resonance_VoidOverloadSurcharge on overload) and decays
	 * proportionally with time constant Resonance_VoidDecayTau inside
	 * Recover(). 0 = clean caster, Resonance_VoidMax = fully paid price.
	 */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	float GetVoidEnergy() const { return VoidEnergy; }

	/**
	 * Per-rune absolute cost contributions (weights M^1.2, mirroring
	 * URuneMatrix::CalculateCost so the sum is identical). Validation is
	 * separate (see ValidateChain); an empty chain yields an empty array.
	 */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	TArray<float> DistributeCost(const TArray<FRune>& Chain) const;

	/**
	 * Validates a chain against the resonance limits only:
	 * EMPTY_CHAIN / CHAIN_LENGTH / RUNE_MAGNITUDE. Per-rune limit echoes
	 * the FRune ClampMin/ClampMax range [0.1, 10]; chain length echoes
	 * FRuneChain::IsValid (1..5).
	 */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	bool ValidateChain(const TArray<FRune>& Chain, EResonanceRejection& OutReason) const;

	/**
	 * Logs the TESTPLAN section 4 rejection contract line
	 * ("RESONANCE: REJECTED_INVALID reason=...") for an already-computed
	 * rejection reason. Side-effect-free apart from the log line: no
	 * state is read or changed. Public so the caster's preflight can
	 * report exactly the line TrySpend would - one source of truth for
	 * the format.
	 */
	UFUNCTION(BlueprintCallable, Category = "Resonance")
	void ReportInvalidChain(EResonanceRejection Reason) const;

	// ------------------------------------------------------------------
	// State changes
	// ------------------------------------------------------------------

	/**
	 * Tries to spend the cost of a chain.
	 *   Invalid chain  -> REJECTED_INVALID log, nothing changes, returns false.
	 *   Valid chain    -> ALWAYS spends (no hard block), returns true:
	 *     - enough available: channel = (Available - Cost) / DB-multiplier,
	 *       SPENT log (overload=0);
	 *     - overload: channel -> 0 (never negative), amount = Cost - Available,
	 *       SPENT log (overload=1) + OVERLOAD log + OnOverload + record.
	 *     Practice += PracticePerCast in both spend cases.
	 *     VoidEnergy += VoidGainPerCast in both spend cases, plus
	 *     VoidOverloadSurcharge on overload (Mechanic 2: void price).
	 */
	UFUNCTION(BlueprintCallable, Category = "Resonance")
	bool TrySpend(const TArray<FRune>& Chain);

	/**
	 * Recovery step: adds RecoveryPerSecond * DeltaSeconds, clamped to the
	 * grown capacity (x1.5 while DB). Never reduces the stored channel.
	 */
	UFUNCTION(BlueprintCallable, Category = "Resonance")
	void Recover(float DeltaSeconds);

	/** Refund spent channel (interrupted ritual). Restores raw channel, NOT clamped
	 *  to recovery capacity; broadcasts OnResonanceChanged. Public replaces friend hook. */
	UFUNCTION(BlueprintCallable, Category = "Resonance")
	void RefundChannel(float Amount);

	/** Sets the temporary Dragon Blood flag (+50% available). */
	UFUNCTION(BlueprintCallable, Category = "Resonance")
	void SetDragonBloodActive(bool bActive);

	/** Latest overload record, if any (for tests / debugging). */
	UFUNCTION(BlueprintPure, Category = "Resonance")
	bool GetLastOverloadRecord(FResonanceOverloadRecord& OutRecord) const;

	/** Broadcast for every overload event. Risk effects TODO. */
	UPROPERTY(BlueprintAssignable, Category = "Resonance")
	FOnResonanceOverload OnOverload;

	/** Broadcast for every resonance/void mutation; query the getters for values. */
	UPROPERTY(BlueprintAssignable)
	FOnResonanceChanged OnResonanceChanged;

#if WITH_DEV_AUTOMATION_TESTS
	/**
	 * Test support only: seeds exact channel/practice/DB/void state so unit
	 * tests can assert deterministic transitions (e.g. Current=49 with
	 * Practice=0 to prove the recovery clamp). Never available in
	 * Test/Shipping builds.
	 */
	void DebugSetStateForTesting(float NewCurrentChannel, float NewPractice,
		bool bNewDragonBlood = false, float NewVoidEnergy = 0.f);
#endif

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void OnUnregister() override;

	/** Base storage before growth. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resonance|Balance")
	float BaseCapacity = RuneTuning::Resonance_BaseCapacity;

	/** Recovery rate per second. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resonance|Balance")
	float RecoveryPerSecond = RuneTuning::Resonance_RecoveryPerSecond;

	/** Practice gained per successful spend. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resonance|Balance")
	float PracticePerCast = RuneTuning::Resonance_PracticePerCast;

	/** Void energy gained per successful spend (Mechanic 2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resonance|Balance")
	float VoidGainPerCast = RuneTuning::Resonance_VoidGainPerCast;

	/** Extra void energy per overloading spend (Mechanic 2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resonance|Balance")
	float VoidOverloadSurcharge = RuneTuning::Resonance_VoidOverloadSurcharge;

	/** Void decay time constant in seconds (Mechanic 2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resonance|Balance")
	float VoidDecayTau = RuneTuning::Resonance_VoidDecayTau;

private:
    friend class URuneCasterComponent;
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FRuneRoomPayerTestAccess;
#endif
    struct FRoomDebit
    {
        uint64 Id=0, Epoch=0, CasterEpoch=0, CastId=0;
        float HeldRaw=0, Cost=0, Available=0, Multiplier=1;
        bool Overload=false;
        TWeakObjectPtr<URuneCasterComponent> Caster;
        FRune Chain[15]; // structural ceiling RuneTuning::Resonance_MaxChainLength
        int32 ChainCount=0;
    };
    struct FRoomPreparedDebit
    {
        FRoomDebit Debit;
        int32 SlotIndex=INDEX_NONE;
        float BeforeChannel=0,BeforePractice=0,BeforeVoid=0;
        float Channel=0, NextPractice=0, NextVoid=0;
    };
    struct FRoomNotification
    {
        uint64 Id=0;
        float Cost=0, Available=0, Channel=0, Practice=0, Capacity=0, Void=0;
        bool Overload=false;
        FResonanceOverloadRecord Record;
    };
    uint64 ReserveRoomSpend(URuneCasterComponent& Caster,const TArray<FRune>& Chain);
    bool PrepareRoomDebit(uint64 Id,FRoomPreparedDebit& Out) const;
    void CommitRoomDebitNoNotify(const FRoomPreparedDebit& Prepared);
    void CancelRoomSpend(uint64 Id);
    bool TakeRoomNotification(uint64 Id,FRoomNotification& Out);
    void EmitRoomNotification(const FRoomNotification& Notification);
    void RevokeRoomPayerAuthority();
    float HeldRoomRaw() const;
    float FreeChannel() const;
    FRoomDebit RoomDebits[2];
    FRoomNotification RoomNotifications[2];
    uint64 RoomPayerEpoch=0,NextRoomDebit=0;
    bool bRoomPayerActive=false;

	/** 1 s looping recovery tick (BALANCE #16); logs RECOVERED each fire. */
	void OnRecoveryTimer();

	/** Non-depleting resonance counter (owner 2026-11-23): starts at BaseCapacity
	 *  (10), grows +1/rune, never decreases. Default initializer so a fresh
	 *  component starts at 10 without BeginPlay overwriting test seeds. */
	UPROPERTY(VisibleAnywhere, Category = "Resonance")
	float CurrentChannel = RuneTuning::Resonance_BaseCapacity;

	/** Grows with every successful spend; feeds ComputeGrowth. */
	UPROPERTY(VisibleAnywhere, Category = "Resonance")
	float Practice = 0.f;

	/** Temporary Dragon Blood state. */
	UPROPERTY(VisibleAnywhere, Category = "Resonance")
	bool bDragonBloodActive = false;

	/**
	 * Persistent void energy (Mechanic 2), 0..Resonance_VoidMax.
	 * Lives on the component - not in FFieldState - because it prices the
	 * CASTER (who pays per cast), while FFieldState::Void prices the FIELD
	 * (target state produced by Wyrd/TheOne runes).
	 */
	UPROPERTY(VisibleAnywhere, Category = "Resonance")
	float VoidEnergy = 0.f;

	/** Last overload record (invalid until an overload happens). */
	FResonanceOverloadRecord LastOverload;
	bool bHasOverloadRecord = false;

	/** Looping recovery timer handle. */
	FTimerHandle RecoveryTimerHandle;
};
