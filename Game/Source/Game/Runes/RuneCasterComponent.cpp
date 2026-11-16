// Rune caster: turns a pending rune chain into a physical effect on a traced
// target, pays for it through the resonance channel, and coordinates the
// two-phase room payment used by ARunePhysicsTestRoom.
//
// Recovered 2026-11-16 after the file was truncated to a single newline. The
// public contract is the header; the room payment protocol is reconstructed
// against UResonanceComponent::FRoomPreparedDebit and the call sites in
// RunePhysicsTestRoom.cpp.

#include "RuneCasterComponent.h"

#include "RuneLoadoutComponent.h"
#include "ResonanceComponent.h"
#include "RuneMatrix.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/AssetManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"
#include "Engine/Texture2D.h"

DEFINE_LOG_CATEGORY_STATIC(LogRuneCastPresentation, Log, All);

static TAutoConsoleVariable<int32> CVarRuneCastVFX(
    TEXT("r.Rune.CastVFX"),
    1,
    TEXT("Draw the accepted-cast Niagara effect (1 on, 0 off)."),
    ECVF_Default);

URuneCasterComponent::URuneCasterComponent()
{
    // Casting itself is event driven; no per-frame work.
    PrimaryComponentTick.bCanEverTick = false;

    // Default chain so a fresh caster has something meaningful to fire.
    CurrentChain.Runes.Add(FRune{ ERuneId::Fehu, 1.0f, FVector::ZeroVector });
    CurrentChain.Runes.Add(FRune{ ERuneId::Isa, 1.0f, FVector::ZeroVector });
}

void URuneCasterComponent::BeginPlay()
{
    Super::BeginPlay();

    if (RoomCasterEpoch < MAX_uint64)
    {
        ++RoomCasterEpoch;
    }
    bRoomCasterActive = true;

    Loadout = GetOwner() ? GetOwner()->FindComponentByClass<URuneLoadoutComponent>() : nullptr;
    if (!Loadout)
    {
        UE_LOG(LogRuneCastPresentation, Warning,
            TEXT("RuneCaster: no URuneLoadoutComponent on %s"),
            *GetNameSafe(GetOwner()));
    }

    if (GetNetMode() != NM_DedicatedServer)
    {
        if (!AcceptedCastEffect.IsNull())
        {
            AcceptedCastEffectLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(
                AcceptedCastEffect.ToSoftObjectPath(),
                FStreamableDelegate::CreateWeakLambda(this, [this]()
                {
                    LoadedAcceptedCastEffect = AcceptedCastEffect.Get();
                    if (!LoadedAcceptedCastEffect)
                    {
                        UE_LOG(LogRuneCastPresentation, Warning,
                            TEXT("RuneCaster: cast effect failed to load"));
                    }
                }));
        }

        CacheRunePresentation();
    }
}

void URuneCasterComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    RevokeRoomCasterAuthority();

    if (PresentationLoad.IsValid())
    {
        PresentationLoad->ReleaseHandle();
        PresentationLoad.Reset();
    }
    if (AcceptedCastEffectLoad.IsValid())
    {
        AcceptedCastEffectLoad->ReleaseHandle();
        AcceptedCastEffectLoad.Reset();
    }

    Super::EndPlay(Reason);
}

void URuneCasterComponent::OnUnregister()
{
    RevokeRoomCasterAuthority();
    Super::OnUnregister();
}

bool URuneCasterComponent::CastAtCursor()
{
    if (bRoomDispatch || RoomReservationId) { return false; }
    if (!Loadout)
    {
        // The owner may register its loadout after this component begins play
        // (runtime-added components, deferred spawn). Re-resolve instead of
        // hard-failing on a stale cache.
        Loadout = GetOwner() ? GetOwner()->FindComponentByClass<URuneLoadoutComponent>() : nullptr;
    }
    if (!Loadout)
    {
        UE_LOG(LogRuneCastPresentation, Warning, TEXT("RuneCaster: no URuneLoadoutComponent on owner"));
        return false;
    }

    TArray<FRune> Chain = Loadout->GetPendingChain();
    if (Chain.Num() == 0) { return false; }

    const ERuneId LeadRune = Chain[0].Id;

    UResonanceComponent* Resonance =
        GetOwner() ? GetOwner()->FindComponentByClass<UResonanceComponent>() : nullptr;
    if (Resonance)
    {
        // Magnitudes are validated side-effect free BEFORE the matrix runs, so a
        // rejected chain never produces a free effect.
        EResonanceRejection Reason = EResonanceRejection::EmptyChain;
        if (!Resonance->ValidateChain(Chain, Reason))
        {
            Resonance->ReportInvalidChain(Reason);
            return false;
        }

        // Cast speed gate (CANON 7): chain length must fit the current throughput.
        const FRuneCastLimits Limits = Resonance->GetCastLimits();
        const ECastSpeed Resolved = RuneCastSpeed::ResolveSpeed(Chain.Num(), Limits);
        if (Resolved == ECastSpeed::None)
        {
            UE_LOG(LogRuneCastPresentation, Warning,
                TEXT("RuneCaster: chain %d exceeds limits (impulse %d cast %d ritual %d)"),
                Chain.Num(), Limits.ImpulseMaxChain, Limits.CastMaxChain, Limits.RitualMaxChain);
            return false;
        }
        PendingCastSpeed = Resolved;
    }
    else
    {
        PendingCastSpeed = ECastSpeed::Impulse;
    }

    APawn* OwnerPawn = Cast<APawn>(GetOwner());
    if (!OwnerPawn) { return false; }

    APlayerController* PC = Cast<APlayerController>(OwnerPawn->GetController());
    if (!PC) { return false; }

    FVector CamLoc;
    FRotator CamRot;
    PC->GetPlayerViewPoint(CamLoc, CamRot);

    const FVector TraceEnd = CamLoc + CamRot.Vector() * TraceDistance;

    FCollisionQueryParams Params;
    Params.AddIgnoredActor(OwnerPawn);

    FHitResult Hit;
    bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, CamLoc, TraceEnd, ECC_Visibility, Params);

    // Room seam: a certified item inside a physics room can win over the raw hit.
    for (TActorIterator<ARunePhysicsTestRoom> It(GetWorld()); It; ++It)
    {
        if (It->PublicationExcluded()) { return false; }
        ARunePhysicsTestItem* Item = nullptr;
        double Distance = 0;
        FVector Normal = FVector::ZeroVector;
        uint32 Key = 0;
        if (It->TraceRoomVisibility(CamLoc, TraceEnd, Params, Item, Distance, Normal, Key) && Item &&
            (!bHit || Distance <= Hit.Distance))
        {
            Hit = FHitResult(Item, nullptr, CamLoc + CamRot.Vector() * Distance, Normal);
            Hit.Distance = Distance;
            bHit = true;
        }
    }

    if (!bHit || !Hit.GetActor()) { return false; }

    FRuneCastContext Context;
    Context.CastDirection = CamRot.Vector();
    Context.HitPosition = Hit.ImpactPoint;
    Context.HitComponent = Hit.GetComponent();
    Context.HitBone = Hit.BoneName;

    // An external provider may substitute the chain (environment adjustment).
    if (CastChainProvider.IsBound())
    {
        const TArray<FRune> Provided = CastChainProvider.Execute(Hit.ImpactPoint);
        if (Provided.Num() > 0)
        {
            Chain = Provided;
        }
    }

    if (ARunePhysicsTestItem* RoomItem = Cast<ARunePhysicsTestItem>(Hit.GetActor()))
    {
        const bool bAccepted = DispatchRoomCast(*RoomItem, Chain, Context);
        if (bAccepted)
        {
            PlayAcceptedCastEffect(Hit.ImpactPoint, Hit.ImpactNormal);
        }
        return bAccepted;
    }

    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Hit.GetActor(), Chain, Context);
    const bool bCast = Outcome.AnyEffect();

    if (bCast)
    {
        if (Resonance)
        {
            if (!Resonance->TrySpend(Chain))
            {
                return false;
            }

            // Per-speed void price (CANON 7). TrySpend charges the baseline;
            // this adds the difference the resolved speed implies.
            const FCastCost Cost = RuneCastSpeed::MakeCost(PendingCastSpeed);
            const float ExtraVoid =
                (Cost.VoidPerRune - RuneCastSpeed::ImpulseVoidPerRune) * Chain.Num();
            Resonance->AddVoidEnergy(FMath::Max(0.f, ExtraVoid));

            if (Cost.bZeroesResonance)
            {
                Resonance->ZeroChannel();
            }
        }

        LastCastSpeed = PendingCastSpeed;
        Loadout->ClearChain();
        PlayAcceptedCastEffect(Hit.ImpactPoint, Hit.ImpactNormal);
    }

    return bCast;
}

// ---------------------------------------------------------------------------
// Room payment: two-phase. Reserve a debit, prepare it (snapshot the channel),
// then commit or cancel. The room owns the cast identity; the caster owns the
// reservation id and the prepared snapshot.
// ---------------------------------------------------------------------------

bool URuneCasterComponent::RoomReservationMatches(
    const ARunePhysicsTestRoom& Room, const ARunePhysicsTestItem& Item) const
{
    return RoomReservationId != 0 &&
        ReservedRoom.Get() == &Room &&
        ReservedItem.Get() == &Item &&
        ReservedCasterEpoch == RoomCasterEpoch &&
        ReservedGeneration == Item.RoomSourceGeneration;
}

bool URuneCasterComponent::IsRoomCasterAuthorityActive() const
{
    return bRoomCasterActive && RoomCasterEpoch != 0;
}

bool URuneCasterComponent::DispatchRoomCast(
    ARunePhysicsTestItem& Item, const TArray<FRune>& Chain, const FRuneCastContext& Context)
{
    ARunePhysicsTestRoom* Room = Cast<ARunePhysicsTestRoom>(Item.GetOwner());
    if (!Room || !Loadout || !IsRoomCasterAuthorityActive())
    {
        return false;
    }

    // The room validates and publishes the authenticated cast; it calls back
    // into PrepareRoomPayment / PayRoomReservation for the money side.
    const bool bAccepted = Room->DispatchAuthenticatedCast(*this, Item, Chain, Context, bRoomDispatch, bRoomPaid);
    if (!bAccepted)
    {
        CancelRoomReservation(RoomReservationId);
    }
    return bAccepted;
}

bool URuneCasterComponent::PrepareRoomPayment(uint64 Id)
{
    if (!Id || Id != RoomReservationId || bRoomPaying || !ReservedPayer.IsValid())
    {
        return false;
    }
    if (!ReservedRoom.IsValid() || !ReservedItem.IsValid() || !Loadout)
    {
        return false;
    }
    if (!ReservedPayer->PrepareRoomDebit(Id, PreparedRoomDebit))
    {
        return false;
    }
    bRoomDebitPrepared = true;
    return true;
}

bool URuneCasterComponent::PayRoomReservation(uint64 Id)
{
    if (!Id || Id != RoomReservationId || bRoomPaying || !ReservedPayer.IsValid())
    {
        return false;
    }
    if (!bRoomDebitPrepared || !ReservedRoom.IsValid() || !ReservedItem.IsValid())
    {
        return false;
    }

    check(bRoomDebitPrepared && ReservedPayer.IsValid());

    bRoomPaying = true;
    CommitRoomPaymentNoNotify();

    UResonanceComponent::FRoomNotification Notification;
    const bool bConsumed = NotifyPayer_Internal(Id, Notification);
    bRoomPaying = false;

    if (!bConsumed)
    {
        // The payer lost the debit (epoch advanced); roll the reservation back.
        bRoomPaid = false;
        return false;
    }

    bRoomPaid = true;
    LastCastSpeed = PendingCastSpeed;
    Loadout->ClearChain();
    return true;
}

bool URuneCasterComponent::NotifyPayer_Internal(uint64 Id, UResonanceComponent::FRoomNotification& Out) const
{
    return ReservedPayer.IsValid() && const_cast<URuneCasterComponent*>(this)->ReservedPayer->TakeRoomNotification(Id, Out);
}

void URuneCasterComponent::CommitRoomPaymentNoNotify()
{
    if (!bRoomDebitPrepared || !ReservedPayer.IsValid())
    {
        return;
    }
    ReservedPayer->CommitRoomDebitNoNotify(PreparedRoomDebit);
    bRoomDebitPrepared = false;
    bRoomPaid = true;
}

void URuneCasterComponent::CancelRoomReservation(uint64 Id)
{
    if (Id && ReservedPayer.IsValid())
    {
        ReservedPayer->CancelRoomSpend(Id);
    }
    if (ReservedRoom.IsValid() && Id)
    {
        ReservedRoom->RevokeCastAuthority(*this, Id);
    }

    RoomReservationId = 0;
    ReservedRoom.Reset();
    ReservedItem.Reset();
    ReservedPayer.Reset();
    ReservedLoadout.Reset();
    ReservedChain.Reset();
    ReservedCost = 0.f;
    bRoomDebitPrepared = false;
    bRoomPaid = false;
    bRoomPaying = false;
    bRoomDispatch = false;
}

void URuneCasterComponent::RevokeRoomCasterAuthority()
{
    if (RoomReservationId)
    {
        CancelRoomReservation(RoomReservationId);
    }
    bRoomCasterActive = false;
    if (RoomCasterEpoch < MAX_uint64)
    {
        ++RoomCasterEpoch;
    }
}

void URuneCasterComponent::RevokeRoomLoadoutReservation(const URuneLoadoutComponent& Source)
{
    if (ReservedLoadout.Get() == &Source)
    {
        CancelRoomReservation(RoomReservationId);
    }
}

// ---------------------------------------------------------------------------
// Presentation: icons and gestures come from a data table; the accepted-cast
// Niagara effect is a soft reference cached on BeginPlay.
// ---------------------------------------------------------------------------

void URuneCasterComponent::CacheRunePresentation()
{
    RuneIcons.Reset();
    RuneGestures.Reset();

    if (RunePresentationTable.IsNull())
    {
        return;
    }

    LoadedPresentationTable = RunePresentationTable.LoadSynchronous();
    if (!LoadedPresentationTable)
    {
        UE_LOG(LogRuneCastPresentation, Warning,
            TEXT("RuneCaster: presentation table failed to load"));
        return;
    }

    static const FString Context(TEXT("RunePresentation"));
    TArray<FRunePresentationRow*> Rows;
    LoadedPresentationTable->GetAllRows<FRunePresentationRow>(Context, Rows);
    for (const FRunePresentationRow* Row : Rows)
    {
        if (!Row)
        {
            continue;
        }
        if (!Row->Icon.IsNull())
        {
            RuneIcons.Add(Row->Rune, Row->Icon.LoadSynchronous());
        }
        if (!Row->Gesture.IsNull())
        {
            RuneGestures.Add(Row->Rune, Row->Gesture.LoadSynchronous());
        }
    }

    OnPresentationReady.Broadcast();
}

UTexture2D* URuneCasterComponent::GetRuneIcon(ERuneId Rune) const
{
    if (const TObjectPtr<UTexture2D>* Found = RuneIcons.Find(Rune))
    {
        return Found->Get();
    }
    return nullptr;
}

void URuneCasterComponent::PlayAcceptedGesture(ERuneId LeadRune)
{
    if (!bEnableCastGesture || !GestureMesh)
    {
        return;
    }
    if (const TObjectPtr<UAnimSequence>* Found = RuneGestures.Find(LeadRune))
    {
        if (UAnimSequence* Gesture = Found->Get())
        {
            GestureMesh->PlayAnimation(Gesture, false);
        }
    }
}

void URuneCasterComponent::PlayAcceptedCastEffect(const FVector& Location, const FVector& Normal)
{
    if (CVarRuneCastVFX.GetValueOnGameThread() == 0)
    {
        return;
    }
    if (!LoadedAcceptedCastEffect)
    {
        return;
    }

    const FRotator Rotation = Normal.IsNearlyZero() ? FRotator::ZeroRotator : Normal.Rotation();
    UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        GetWorld(), LoadedAcceptedCastEffect.Get(), Location, Rotation, FVector::OneVector, true, true);
}
