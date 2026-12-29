#include "EcologicalEffectSubsystem.h"

#include "CreatureData.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/HealthComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"

int32 UEcologicalEffectSubsystem::ApplyDeathEcologicalEffect(const AActor* Creature, const UCreatureDefinition* Definition)
{
    if (!Definition || !Definition->bEcologicalKeystone || Definition->EcologicalEffectOnDeath.IsNone())
    {
        return 0;
    }
    if (!Creature)
    {
        return 0;
    }
    UWorld* World = GetWorld();
    if (!World)
    {
        return 0;
    }

    const FVector Origin = Creature->GetActorLocation();
    if(auto* Frame=FTerraWorldFrame::Get(World))
    {
        if(!Frame->CanSimulate() || Creature->GetWorld()!=World || !Creature->HasAuthority()) return 0;
        FTerraSoilChange Change;
        Change.CenterCm=Origin;
        Change.RadiusCm=EffectRadiusUU;
        Change.From=SoilMaterialName;
        Change.To=Definition->EcologicalEffectOnDeath;
        if(!Frame->Links->RecordSoilChange(Change)) return 0;
    }
    const double RadiusSq = FMath::Square(double(EffectRadiusUU));
    int32 TransformedCount = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        const AActor* Actor = *It;
        if (!Actor || Actor == Creature)
        {
            continue;
        }
        if (FVector::DistSquared(Actor->GetActorLocation(), Origin) > RadiusSq)
        {
            continue;
        }

        TArray<UMaterialStateComponent*> Components;
        Actor->GetComponents<UMaterialStateComponent>(Components);
        for (UMaterialStateComponent* Component : Components)
        {
            if (Component && Component->Profile.MaterialName == SoilMaterialName)
            {
                Component->Profile.MaterialName = Definition->EcologicalEffectOnDeath;
                ++TransformedCount;
            }
        }
    }
    return TransformedCount;
}

UEcologicalDeathComponent::UEcologicalDeathComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UEcologicalDeathComponent::BeginPlay()
{
    Super::BeginPlay();
    if (AActor* Owner = GetOwner())
    {
        if (UHealthComponent* Health = Owner->FindComponentByClass<UHealthComponent>())
        {
            Health->OnDeath.AddDynamic(this, &UEcologicalDeathComponent::HandleDeath);
        }
    }
}

void UEcologicalDeathComponent::HandleDeath()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    if (UEcologicalEffectSubsystem* Ecology = World->GetSubsystem<UEcologicalEffectSubsystem>())
    {
        Ecology->ApplyDeathEcologicalEffect(GetOwner(), Definition);
    }
}
