#include "MaterialContactReactions.h"

#include "MaterialStateComponent.h"
#include "../Physics/MaterialReactions.h"
#include "../Physics/ChemTuning.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

namespace
{
    constexpr float TickSeconds = 0.25f;
    constexpr float ContactRadius = 200.0f;
    constexpr int32 MaxNeighbours = 64;

    UPrimitiveComponent* FindPrimitive(UMaterialStateComponent* Component)
    {
        return Component && Component->GetOwner()
            ? Component->GetOwner()->FindComponentByClass<UPrimitiveComponent>() : nullptr;
    }
}

void UMaterialContactReactions::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    InWorld.GetTimerManager().SetTimer(TickHandle, this,
        &UMaterialContactReactions::ProcessContacts, TickSeconds, true, TickSeconds);
}

void UMaterialContactReactions::Deinitialize()
{
    if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(TickHandle);
    Super::Deinitialize();
}

void UMaterialContactReactions::ProcessContacts()
{
    UWorld* World = GetWorld();
    if (!World) return;

    TArray<UMaterialStateComponent*> Components;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (UMaterialStateComponent* Component = It->FindComponentByClass<UMaterialStateComponent>())
            Components.Add(Component);
    }

    TArray<int32> NeighbourCounts;
    NeighbourCounts.Init(0, Components.Num());
    for (int32 AIndex = 0; AIndex < Components.Num(); ++AIndex)
    {
        UPrimitiveComponent* PrimitiveA = FindPrimitive(Components[AIndex]);
        for (int32 BIndex = AIndex + 1; BIndex < Components.Num(); ++BIndex)
        {
            if (NeighbourCounts[AIndex] >= MaxNeighbours || NeighbourCounts[BIndex] >= MaxNeighbours) continue;
            UPrimitiveComponent* PrimitiveB = FindPrimitive(Components[BIndex]);
            if (!PrimitiveA || !PrimitiveB || FVector::DistSquared(PrimitiveA->Bounds.Origin, PrimitiveB->Bounds.Origin) > FMath::Square(ContactRadius)) continue;

            UMaterialStateComponent* A = Components[AIndex];
            UMaterialStateComponent* B = Components[BIndex];
            const float Temperature = FMath::Max(A->Profile.Temperature_K, B->Profile.Temperature_K);
            MaterialReactions::ApplyContactReaction(A->Profile, B->Profile, Temperature, 1.0f);
            MaterialReactions::ApplyOxidation(A->Profile, Temperature, 1.0f);
            MaterialReactions::ApplyOxidation(B->Profile, Temperature, 1.0f);
            A->Profile.Phase = A->GetPhase();
            B->Profile.Phase = B->GetPhase();
            ++NeighbourCounts[AIndex];
            ++NeighbourCounts[BIndex];
        }
    }
}
