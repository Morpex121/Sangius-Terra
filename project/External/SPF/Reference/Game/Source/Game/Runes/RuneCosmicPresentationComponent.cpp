#include "RuneCosmicPresentationComponent.h"

#include "RunePhysicsComponent.h"
#include "Components/MeshComponent.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

// LOG-44 F3: unity-blob unique name. Direct component creation (not
// SpawnSystemAttached): the spawn helper pre-culls/pools and returns null in
// headless automation; a persistent effect must spawn deterministically.
static UNiagaraComponent* RuneCosmic3CreateAttachedNiagara(UObject* Outer, UNiagaraSystem* Sys, USceneComponent* Attach)
{
    if (!Sys || !Attach || !Outer)
    {
        return nullptr;
    }
    UNiagaraComponent* Comp = NewObject<UNiagaraComponent>(Outer);
    if (!Comp)
    {
        return nullptr;
    }
    Comp->SetAsset(Sys);
    Comp->SetupAttachment(Attach);
    Comp->RegisterComponent();
    Comp->Activate(true);
    return Comp;
}

URuneCosmicPresentationComponent::URuneCosmicPresentationComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickInterval = 0.25f;
    GravityWellEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Shockwave.NS_Free_Spells_Shockwave")));
    StarEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Buff_Fire.NS_Free_Spells_Buff_Fire")));
    SupernovaEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Explosion.NS_Free_Spells_Explosion")));
    BlackHoleEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Circle.NS_Free_Spells_Circle")));
}

void URuneCosmicPresentationComponent::BeginPlay()
{
    Super::BeginPlay();
    AActor* Owner = GetOwner();
    Physics = Owner ? Owner->FindComponentByClass<URunePhysicsComponent>() : nullptr;
    Mesh = Owner ? Owner->FindComponentByClass<UMeshComponent>() : nullptr;
    Refresh();
}

void URuneCosmicPresentationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    SetGravityWell(false);
    if (CosmicComp)
    {
        CosmicComp->DestroyComponent();
        CosmicComp = nullptr;
    }
    CurrentPhase = ECosmicState::None;
    Super::EndPlay(Reason);
}

void URuneCosmicPresentationComponent::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaSeconds, TickType, ThisTickFunction);
    Refresh();
}

void URuneCosmicPresentationComponent::RefreshState()
{
    Refresh();
}

void URuneCosmicPresentationComponent::Refresh()
{
    AActor* Owner = GetOwner();
    if (!Physics && Owner)
    {
        Physics = Owner->FindComponentByClass<URunePhysicsComponent>();
    }
    if (!Mesh && Owner)
    {
        Mesh = Owner->FindComponentByClass<UMeshComponent>();
    }
    if (!Physics)
    {
        return;
    }
    SetGravityWell(!FMath::IsNearlyZero(Physics->GetGravityDelta()));
    SetCosmicPhase(Physics->GetStellarState().CosmicPhase);
}

void URuneCosmicPresentationComponent::SetGravityWell(bool bEnabled)
{
    if (bEnabled)
    {
        if (GravityComp)
        {
            return;
        }
        USceneComponent* Attach = Mesh ? static_cast<USceneComponent*>(Mesh) : (GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
        GravityComp = RuneCosmic3CreateAttachedNiagara(GetOwner(), GravityWellEffect.LoadSynchronous(), Attach);
    }
    else if (GravityComp)
    {
        GravityComp->DestroyComponent();
        GravityComp = nullptr;
    }
}

void URuneCosmicPresentationComponent::SetCosmicPhase(ECosmicState Phase)
{
    if (Phase == CurrentPhase)
    {
        return;
    }
    CurrentPhase = Phase;
    if (CosmicComp)
    {
        CosmicComp->DestroyComponent();
        CosmicComp = nullptr;
    }
    TSoftObjectPtr<UNiagaraSystem>* Effect = nullptr;
    switch (Phase)
    {
    case ECosmicState::Star: Effect = &StarEffect; break;
    case ECosmicState::Supernova: Effect = &SupernovaEffect; break;
    case ECosmicState::BlackHole: Effect = &BlackHoleEffect; break;
    default: break;
    }
    if (!Effect)
    {
        return;
    }
    USceneComponent* Attach = Mesh ? static_cast<USceneComponent*>(Mesh) : (GetOwner() ? GetOwner()->GetRootComponent() : nullptr);
    CosmicComp = RuneCosmic3CreateAttachedNiagara(GetOwner(), Effect->LoadSynchronous(), Attach);
}