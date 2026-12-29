#include "CreatureDropComponent.h"

#include "Runes/HealthComponent.h"
#include "Engine/World.h"
#include "World/GameTimeSubsystem.h"

ACreatureMaterialDrop::ACreatureMaterialDrop()
{
    PrimaryActorTick.bCanEverTick = false;
}

UCreatureDropComponent::UCreatureDropComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UCreatureDropComponent::BeginPlay()
{
    Super::BeginPlay();
    if (AActor* Owner = GetOwner())
    {
        if (UHealthComponent* Health = Owner->FindComponentByClass<UHealthComponent>())
        {
            Health->OnDeath.AddDynamic(this, &UCreatureDropComponent::HandleDeath);
        }
    }
}

void UCreatureDropComponent::SetKiller(AActor* InKiller)
{
    Killer = InKiller;
}

void UCreatureDropComponent::HandleDeath()
{
    DropNow();
}

void UCreatureDropComponent::DropNow()
{
    if (!Definition || !GetWorld())
    {
        return;
    }

    for (const FCreatureDrop& Drop : Definition->Drops)
    {
        if (Drop.MaterialId.IsNone() || FMath::FRand() > FMath::Clamp(Drop.Chance, 0.0f, 1.0f))
        {
            continue;
        }

        const EProcessingConstraint Constraint = UCreatureDropConstraintLibrary::ResolveConstraint(Drop.MaterialId);
        const bool bBlocked = Constraint != EProcessingConstraint::None && !IsConstraintSatisfiedInWorld(Constraint, Killer, GetWorld());
        const int32 Count = bBlocked ? 1 : FMath::RandRange(FMath::Min(Drop.MinCount, Drop.MaxCount), FMath::Max(Drop.MinCount, Drop.MaxCount));

        FActorSpawnParameters Params;
        Params.Owner = GetOwner();
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ACreatureMaterialDrop* Spawned = GetWorld()->SpawnActor<ACreatureMaterialDrop>(GetOwner()->GetActorLocation(), FRotator::ZeroRotator, Params);
        if (Spawned)
        {
            Spawned->MaterialId = Drop.MaterialId;
            Spawned->Count = Count;
            Spawned->bRawFallback = bBlocked;
        }
        OnMaterialDropped.Broadcast(Drop.MaterialId, Count);
    }
}

bool UCreatureDropComponent::IsConstraintSatisfied(EProcessingConstraint Constraint, const AActor* InKiller)
{
    return IsConstraintSatisfiedInWorld(Constraint, InKiller, nullptr);
}

bool UCreatureDropComponent::IsConstraintSatisfiedInWorld(EProcessingConstraint Constraint, const AActor* InKiller, const UWorld* World)
{
    if (Constraint == EProcessingConstraint::None)
    {
        return true;
    }

    // WD0: DaylightOnly is a world-clock constraint, not a killer-tag one, so
    // it is resolved before the killer null-check below.
    if (Constraint == EProcessingConstraint::DaylightOnly)
    {
        if (World)
        {
            if (const UGameTimeSubsystem* GameTime = World->GetSubsystem<UGameTimeSubsystem>())
            {
                return GameTime->IsDay();
            }
            UE_LOG(LogTemp, Warning,
                TEXT("DaylightOnly: world '%s' has no UGameTimeSubsystem; falling back to the legacy real-time stub (WD0)."),
                *World->GetName());
        }
        // Legacy stub fallback: real 120 s cycle, first half is day.
        return FPlatformTime::Seconds() - FMath::FloorToDouble(FPlatformTime::Seconds() / 120.0) * 120.0 < 60.0;
    }

    if (!InKiller)
    {
        return false;
    }

    // Authorization is represented by gameplay tags on the killer, keeping this component independent of player classes.
    const TArray<FName>& Tags = InKiller->Tags;
    const auto HasTag = [&Tags](const TCHAR* Name) { return Tags.Contains(FName(Name)); };
    switch (Constraint)
    {
    case EProcessingConstraint::RequiresIsa: return HasTag(TEXT("Magic.Isa"));
    case EProcessingConstraint::MagmaOnly: return HasTag(TEXT("Environment.Magma"));
    case EProcessingConstraint::WillOnly: return HasTag(TEXT("Magic.Will"));
    case EProcessingConstraint::TimeMagicOnly: return HasTag(TEXT("Magic.Time"));
    case EProcessingConstraint::BloodMagicOnly: return HasTag(TEXT("Magic.Blood"));
    case EProcessingConstraint::ColdForge: return HasTag(TEXT("Craft.ColdForge"));
    default: return false;
    }
}

EProcessingConstraint UCreatureDropConstraintLibrary::ResolveConstraint(FName MaterialId)
{
    // Keep the drop component usable before the material asset registry is loaded.
    static const TMap<FName, EProcessingConstraint> CanonicalConstraints = {
        {FName(TEXT("TearSilver")), EProcessingConstraint::RequiresIsa},
        {FName(TEXT("AncientAlloy")), EProcessingConstraint::WillOnly},
        {FName(TEXT("ShardFragment")), EProcessingConstraint::WillOnly},
        // WD0: SolarSteel is the canonical DaylightOnly material (MATERIALS-CANON.md:81).
        {FName(TEXT("SolarSteel")), EProcessingConstraint::DaylightOnly}
    };

    if (const EProcessingConstraint* Constraint = CanonicalConstraints.Find(MaterialId))
    {
        return *Constraint;
    }
    return EProcessingConstraint::None;
}
