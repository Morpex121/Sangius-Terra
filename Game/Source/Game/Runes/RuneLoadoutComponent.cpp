#include "RuneLoadoutComponent.h"
#include "RuneCasterComponent.h"
#include "GameFramework/Actor.h"
#include "RuneMatrix.h"
#include "DummyTarget.h"
#include "FieldState.h"
#include "ResonanceComponent.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"

URuneLoadoutComponent::URuneLoadoutComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void URuneLoadoutComponent::BeginPlay()
{
    Super::BeginPlay();
    if(RoomLoadoutEpoch<MAX_uint64) { ++RoomLoadoutEpoch; bRoomLoadoutActive=true; }

    if (Slots.Num() != 5)
    {
        Slots = { ERuneId::Fehu, ERuneId::Isa, ERuneId::Raidho, ERuneId::Uruz, ERuneId::Gebo };
    }
}

void URuneLoadoutComponent::AddSlotToChain(int32 SlotIndex)
{
    // Chain length is bounded by the caster's resonance, not by a fixed five.
    // Below 100 throughput the impulse limit is 2, so an early mage cannot hold
    // the chain a ritualist holds. Canon: docs/CANON.md section 7.
    const int32 MaxChain = GetMaxChainLength();
    if (Slots.IsValidIndex(SlotIndex) && PendingChain.Num() < MaxChain)
    {
        FRune Rune;
        Rune.Id = Slots[SlotIndex];
        Rune.Magnitude = 1.0f;
        Rune.Direction = FVector::ZeroVector;

        PendingChain.Add(Rune);
        AdvanceRoomChainRevision();
        OnChainChanged.Broadcast();
    }
    else
    {
        UE_LOG(LogTemp, Warning,
            TEXT("Loadout: slot/cap invalid (slot %d, chain %d, cap %d)"),
            SlotIndex, PendingChain.Num(), MaxChain);
    }
}

int32 URuneLoadoutComponent::GetMaxChainLength() const
{
    if (const AActor* Owner = GetOwner())
    {
        if (const UResonanceComponent* Res = Owner->FindComponentByClass<UResonanceComponent>())
        {
            return FMath::Max(1, Res->GetCastLimits().GetMaxChain());
        }
    }
    // No resonance component (test rigs, dummies): keep the historical ceiling.
    return 5;
}

void URuneLoadoutComponent::ClearChain()
{
    PendingChain.Empty();
    AdvanceRoomChainRevision();
    OnChainChanged.Broadcast();
}

void URuneLoadoutComponent::CycleSlotRune(int32 SlotIndex, int32 Delta)
{
    if (!Slots.IsValidIndex(SlotIndex))
    {
        return;
    }

    int32 raw = static_cast<int32>(Slots[SlotIndex]) + Delta;
    const int32 minId = static_cast<int32>(ERuneId::Fehu);
    const int32 maxId = static_cast<int32>(ERuneId::Eye);
    if (raw < minId) { raw = maxId; }
    if (raw > maxId) { raw = minId; }
    Slots[SlotIndex] = static_cast<ERuneId>(raw);

    UE_LOG(LogTemp, Log, TEXT("Loadout: slot %d = %s"), SlotIndex, *StaticEnum<ERuneId>()->GetNameStringByValue(raw));

    OnChainChanged.Broadcast();
}

ERuneId URuneLoadoutComponent::GetSlotRune(int32 SlotIndex) const
{
    return Slots.IsValidIndex(SlotIndex) ? Slots[SlotIndex] : ERuneId::Fehu;
}

float URuneLoadoutComponent::PreviewThermalShock() const
{
    if (PendingChain.Num() == 0)
    {
        return 0.0f;
    }

    FRuneChain Chain;
    Chain.Runes = PendingChain;

    FFieldState Initial;
    FEnvironmentState Env;
    Env.Material = EMaterialType::Stone;
    Env.ApplyMaterialDefaults();

    const FFieldState Result = URuneMatrix::ApplyChain(Chain, Initial, Env);

    return Result.ThermalShock;
}

FFieldState URuneLoadoutComponent::PreviewFieldState() const
{
    if (PendingChain.Num() == 0)
    {
        return FFieldState();
    }

    FRuneChain Chain;
    Chain.Runes = PendingChain;

    FFieldState Initial;
    FEnvironmentState Env;
    Env.Material = EMaterialType::Stone;
    Env.ApplyMaterialDefaults();

    return URuneMatrix::ApplyChain(Chain, Initial, Env);
}

AActor* URuneLoadoutComponent::SpawnDummyInFront()
{
    APawn* OwnerPawn = Cast<APawn>(GetOwner());
    if (!OwnerPawn)
    {
        return nullptr;
    }

    const FVector Aim = OwnerPawn->GetActorLocation() +
        OwnerPawn->GetActorForwardVector() * DummySpawnDistance;

    if (!GetWorld())
    {
        return nullptr;
    }

    return GetWorld()->SpawnActor<ADummyTarget>(
        ADummyTarget::StaticClass(), Aim, FRotator::ZeroRotator);
}
#if WITH_DEV_AUTOMATION_TESTS
void URuneLoadoutComponent::DebugSetPendingChainForTesting(const TArray<FRune>& NewChain)
{
    // Seeds verbatim (see header): deliberately NOT clamped or validated
    // so tests can drive out-of-range magnitudes through the full cast
    // path. Broadcasts like every other chain mutation.
    PendingChain = NewChain;
    AdvanceRoomChainRevision();
    OnChainChanged.Broadcast();
}
#endif

void URuneLoadoutComponent::OnRegister()
{
    Super::OnRegister();
    // BeginPlay is not repeated when an alive component re-registers.
    if(HasBegunPlay() && RoomLoadoutEpoch<MAX_uint64)
    { ++RoomLoadoutEpoch; bRoomLoadoutActive=true; }
}
bool URuneLoadoutComponent::IsRoomLoadoutAuthorityActive() const
{
    return bRoomLoadoutActive && IsRegistered() && HasBegunPlay() && GetOwner() &&
        GetOwner()->HasAuthority() && GetOwner()->FindComponentByClass<URuneLoadoutComponent>()==this;
}
void URuneLoadoutComponent::AdvanceRoomChainRevision()
{
    if(RoomChainRevision<MAX_uint64) ++RoomChainRevision;
    else RevokeRoomLoadoutAuthority();
}
void URuneLoadoutComponent::RevokeRoomLoadoutAuthority()
{
    bRoomLoadoutActive=false;
    if(RoomLoadoutEpoch<MAX_uint64) ++RoomLoadoutEpoch;
    if(GetOwner()) if(auto* Caster=GetOwner()->FindComponentByClass<URuneCasterComponent>())
        Caster->RevokeRoomLoadoutReservation(*this);
}
void URuneLoadoutComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    RevokeRoomLoadoutAuthority(); Super::EndPlay(Reason);
}
void URuneLoadoutComponent::OnUnregister()
{
    RevokeRoomLoadoutAuthority(); Super::OnUnregister();
}
