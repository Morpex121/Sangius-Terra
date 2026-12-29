// CS3: per-speed cast presentation (CANON 7-8). Timing and interrupt
// accounting only; cast admission, tracing and payment stay in
// URuneCasterComponent. The caster reports accepted casts through
// BeginCastPresentation and serves refunds through its presentation hook.

#include "Magic/CastPresentationComponent.h"

#include "Runes/RuneCasterComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/HealthComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogCastPresentation, Log, All);

UCastPresentationComponent::UCastPresentationComponent()
{
    // Timer-driven; no per-frame work (CANON 2 forbids default Tick).
    PrimaryComponentTick.bCanEverTick = false;
}

void UCastPresentationComponent::BeginPlay()
{
    Super::BeginPlay();
    BindOwnerHealth();
}

void UCastPresentationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (BoundHealth.IsValid())
    {
        BoundHealth->OnDamaged.RemoveDynamic(this, &UCastPresentationComponent::HandleOwnerDamaged);
        BoundHealth.Reset();
    }
    ClearActive();
    Super::EndPlay(Reason);
}

void UCastPresentationComponent::BindOwnerHealth()
{
    if (BoundHealth.IsValid())
    {
        return;
    }
    UHealthComponent* Health = GetOwner() ? GetOwner()->FindComponentByClass<UHealthComponent>() : nullptr;
    if (!Health)
    {
        return;
    }
    Health->OnDamaged.AddDynamic(this, &UCastPresentationComponent::HandleOwnerDamaged);
    BoundHealth = Health;
}

void UCastPresentationComponent::BeginCastPresentation(ECastSpeed Speed, const TArray<FRune>& Chain, float ChannelBefore)
{
    // A newly accepted cast supersedes any running presentation. The previous
    // cast's effect was already applied by production; no refund is due here.
    ClearActive();
    // Health may have been added to the owner after this component began play.
    BindOwnerHealth();

    if (Speed == ECastSpeed::None || Chain.Num() == 0)
    {
        return;
    }

    if (Speed == ECastSpeed::Impulse)
    {
        // CANON 8: impulse is a thought - instant, no animation, no window.
        OnPresentationCompleted.Broadcast(ECastSpeed::Impulse);
        return;
    }

    ActiveSpeed = Speed;
    ActiveChain = Chain;
    ChannelBeforeCast = FMath::Max(0.f, ChannelBefore);
    ActiveDuration = (Speed == ECastSpeed::Ritual) ? RitualDuration : CastDuration;
    StartTimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

    if (ActiveDuration <= 0.f)
    {
        CompletePresentation();
        return;
    }
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().SetTimer(
            CompletionTimer, this, &UCastPresentationComponent::CompletePresentation, ActiveDuration, false);
    }
    else
    {
        UE_LOG(LogCastPresentation, Warning,
            TEXT("CastPresentation: no world, cannot time speed %d"), static_cast<int32>(Speed));
        ClearActive();
    }
}

void UCastPresentationComponent::CancelPresentation()
{
    if (!IsChanneling())
    {
        return;
    }
    if (ActiveSpeed == ECastSpeed::Ritual)
    {
        InterruptPresentation(RitualRefundFraction, true);
    }
    else if (ActiveSpeed == ECastSpeed::Cast && GetElapsedTime() <= CastEarlyInterruptWindow)
    {
        InterruptPresentation(1.f, false);
    }
    else
    {
        // Committed cast animation: cancel without refund.
        const ECastSpeed Cancelled = ActiveSpeed;
        ClearActive();
        if (URuneCasterComponent* Caster = GetOwner() ? GetOwner()->FindComponentByClass<URuneCasterComponent>() : nullptr)
        {
            Caster->StopPresentationGesture();
        }
        OnPresentationInterrupted.Broadcast(Cancelled, 0.f);
    }
}

float UCastPresentationComponent::GetElapsedTime() const
{
    if (!IsChanneling() || !GetWorld())
    {
        return 0.f;
    }
    return FMath::Max(0.f, GetWorld()->GetTimeSeconds() - StartTimeSeconds);
}

float UCastPresentationComponent::GetRemainingTime() const
{
    return IsChanneling() ? FMath::Max(0.f, ActiveDuration - GetElapsedTime()) : 0.f;
}

void UCastPresentationComponent::HandleOwnerDamaged(float Amount)
{
    if (Amount <= 0.f || !IsChanneling())
    {
        return;
    }
    if (ActiveSpeed == ECastSpeed::Ritual)
    {
        // CANON 7: a ritual in combat is vulnerable; damage breaks the channel,
        // returns 50% of the resonance and grows Void (never resets it).
        InterruptPresentation(RitualRefundFraction, true);
    }
    else if (ActiveSpeed == ECastSpeed::Cast && GetElapsedTime() <= CastEarlyInterruptWindow)
    {
        // Plan CS3: the cast animation is interruptible only at the start, and
        // an early interrupt refunds the full chain cost.
        InterruptPresentation(1.f, false);
    }
    // Damage after the early window does not interrupt a committed cast.
}

void UCastPresentationComponent::CompletePresentation()
{
    if (!IsChanneling())
    {
        return;
    }
    const ECastSpeed Finished = ActiveSpeed;
    ClearActive();
    OnPresentationCompleted.Broadcast(Finished);
}

void UCastPresentationComponent::InterruptPresentation(float RefundFraction, bool bGrowVoid)
{
    if (!IsChanneling())
    {
        return;
    }
    const ECastSpeed Interrupted = ActiveSpeed;
    const TArray<FRune> Chain = ActiveChain;
    const float PreCastChannel = ChannelBeforeCast;
    ClearActive();

    URuneCasterComponent* Caster = GetOwner() ? GetOwner()->FindComponentByClass<URuneCasterComponent>() : nullptr;
    UResonanceComponent* Resonance = GetOwner() ? GetOwner()->FindComponentByClass<UResonanceComponent>() : nullptr;

    // Non-depleting resonance (owner decision 2026-11-23): a cast never spends
    // the counter, so an interrupt refunds nothing. Void still grows on a ritual
    // interrupt (it already touched the void); interruption costs more than none.
    float Refunded = 0.f;
    (void)PreCastChannel;
    (void)RefundFraction;
    if (Caster && Resonance)
    {
        if (bGrowVoid && Interrupted == ECastSpeed::Ritual)
        {
            Resonance->AddVoidEnergy(RitualInterruptVoidPerRune * Chain.Num());
        }
    }

    if (Caster)
    {
        Caster->StopPresentationGesture();
    }
    OnPresentationInterrupted.Broadcast(Interrupted, Refunded);
}

void UCastPresentationComponent::ClearActive()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(CompletionTimer);
    }
    CompletionTimer.Invalidate();
    ActiveSpeed = ECastSpeed::None;
    ActiveDuration = 0.f;
    StartTimeSeconds = 0.f;
    ChannelBeforeCast = 0.f;
    ActiveChain.Reset();
}
