#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "Runes/RuneTypes.h"
#include "Runes/RuneCastSpeed.h"
#include "World/WorldRulesData.h"
#include "CastPresentationComponent.generated.h"

class URuneCasterComponent;
class UResonanceComponent;
class UHealthComponent;

/**
 * CS3 presentation events. Native (non-dynamic) multicast so C++ observers
 * (tests, future VFX/sound hooks) can bind lambdas; the damage input side uses
 * the existing dynamic UHealthComponent::OnDamaged delegate instead.
 */
DECLARE_MULTICAST_DELEGATE_OneParam(FCastPresentationCompleted, ECastSpeed /*Speed*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FCastPresentationInterrupted, ECastSpeed /*Speed*/, float /*RefundedResonance*/);

/**
 * Per-speed cast presentation (CANON 7-8, plan CS3).
 *
 *  Impulse - instant, no animation, no interrupt window (a thought).
 *  Cast    - short animation (CastDuration), interruptible only inside
 *            CastEarlyInterruptWindow; an early interrupt refunds the full
 *            chain cost, a late one refunds nothing.
 *  Ritual  - long channel (RitualDuration); damage cancels it, returns
 *            RitualRefundFraction of the pre-cast resonance channel and GROWS
 *            Void (CANON 7: an interrupted ritual already touched the void;
 *            interruption must always cost more than no ritual at all).
 *
 * This component owns timing and interrupt accounting only. Cast admission,
 * tracing and payment stay in URuneCasterComponent; the caster reports an
 * accepted cast through BeginCastPresentation and serves the refund through
 * its presentation hook. No assets are required: null gestures are safe
 * (the caster's gesture cache simply skips missing entries).
 *
 * Timer-driven; no per-frame Tick (CANON 2).
 */
UCLASS(ClassGroup=(Magic), meta=(BlueprintSpawnableComponent))
class GAME_API UCastPresentationComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UCastPresentationComponent();

    /** Cast profile: total animation length (plan CS3: 0.4 s). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cast|Presentation", meta = (ClampMin = "0.0"))
    float CastDuration = 0.4f;

    /** Cast profile: prefix in which an interrupt refunds the full cost (plan CS3: 0.15 s). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cast|Presentation", meta = (ClampMin = "0.0"))
    float CastEarlyInterruptWindow = 0.15f;

    /** Ritual profile: channel length (plan CS3: 2.5 s). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cast|Presentation", meta = (ClampMin = "0.0"))
    float RitualDuration = 2.5f;

    /** CANON 7: damage during a ritual returns this fraction of the pre-cast channel. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cast|Presentation", meta = (ClampMin = "0.0", ClampMax = "1.0"))
    float RitualRefundFraction = WorldRules::RitualRefundFraction;

    /**
     * CANON 7: Void grown per rune when a ritual is interrupted. The exact rate
     * is a balance parameter; the rule is that interruption always costs more
     * than the ritual's absence. Defaults to the full ritual void price.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cast|Presentation", meta = (ClampMin = "0.0"))
    float RitualInterruptVoidPerRune = RuneCastSpeed::RitualVoidPerRune;

    /**
     * Presentation hook called by URuneCasterComponent after an accepted cast.
     * ChannelBefore is the resonance channel captured before payment: a
     * completed ritual zeroes the channel, so its interrupt refund is a
     * fraction of this captured value. A newly accepted cast supersedes any
     * running presentation without refund (its effect was already applied).
     */
    void BeginCastPresentation(ECastSpeed Speed, const TArray<FRune>& Chain, float ChannelBefore);

    /**
     * Explicit cancel (input/UI). Damage interrupts through
     * UHealthComponent::OnDamaged. Ritual: fraction refund + Void growth.
     * Cast inside the early window: full refund. Committed cast: no refund.
     */
    UFUNCTION(BlueprintCallable, Category = "Cast|Presentation")
    void CancelPresentation();

    UFUNCTION(BlueprintPure, Category = "Cast|Presentation")
    bool IsChanneling() const { return ActiveSpeed != ECastSpeed::None; }

    UFUNCTION(BlueprintPure, Category = "Cast|Presentation")
    ECastSpeed GetActiveSpeed() const { return ActiveSpeed; }

    UFUNCTION(BlueprintPure, Category = "Cast|Presentation")
    float GetActiveDuration() const { return ActiveDuration; }

    /** Seconds since the active presentation started; 0 when idle. */
    UFUNCTION(BlueprintPure, Category = "Cast|Presentation")
    float GetElapsedTime() const;

    /** Seconds until the active presentation completes; 0 when idle. */
    UFUNCTION(BlueprintPure, Category = "Cast|Presentation")
    float GetRemainingTime() const;

    /** Fired when a presentation runs to its natural end (impulse: immediately). */
    FCastPresentationCompleted OnPresentationCompleted;

    /** Fired when a presentation is cut short; carries the resonance refunded. */
    FCastPresentationInterrupted OnPresentationInterrupted;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    /** Damage interrupt: ritual always, cast only inside the early window. */
    UFUNCTION()
    void HandleOwnerDamaged(float Amount);

private:
    void BindOwnerHealth();
    void CompletePresentation();
    void InterruptPresentation(float RefundFraction, bool bGrowVoid);
    void ClearActive();

    ECastSpeed ActiveSpeed = ECastSpeed::None;
    float ActiveDuration = 0.f;
    float StartTimeSeconds = 0.f;
    float ChannelBeforeCast = 0.f;
    TArray<FRune> ActiveChain;
    FTimerHandle CompletionTimer;
    TWeakObjectPtr<UHealthComponent> BoundHealth;
};
