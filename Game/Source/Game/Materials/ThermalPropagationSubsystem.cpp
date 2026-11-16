#include "ThermalPropagationSubsystem.h"

#include "MaterialStateComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

// Unity builds merge every file's anonymous namespace into one translation unit,
// and MaterialContactReactions.cpp already defines its own FindPrimitive. These
// helpers carry a file-scoped prefix so the merge stays unambiguous.
namespace
{
    constexpr float ThermalTickSeconds = 0.25f;
    constexpr float ThermalContactRadius = 200.0f;
    constexpr int32 ThermalMaxNeighbours = 64;

    float BoundsVolume(const FBoxSphereBounds& Bounds)
    {
        // Unreal bounds are in centimetres; material density is kg/m^3.
        const FVector Extent = Bounds.BoxExtent * 2.0f;
        const float VolumeCm3 = Extent.X * Extent.Y * Extent.Z;
        return FMath::Max(VolumeCm3 * 1.0e-6f, SMALL_NUMBER);
    }

    float ContactArea(const FBoxSphereBounds& A, const FBoxSphereBounds& B)
    {
        const FVector E = FVector(
            FMath::Min(A.BoxExtent.X, B.BoxExtent.X),
            FMath::Min(A.BoxExtent.Y, B.BoxExtent.Y),
            FMath::Min(A.BoxExtent.Z, B.BoxExtent.Z));
        const float FacesCm2 = FMath::Max3(E.X * E.Y, E.X * E.Z, E.Y * E.Z) * 4.0f;
        return FMath::Max(FacesCm2 * 1.0e-4f, SMALL_NUMBER);
    }

    UPrimitiveComponent* ThermalFindPrimitive(UMaterialStateComponent* Component)
    {
        return Component && Component->GetOwner()
            ? Component->GetOwner()->FindComponentByClass<UPrimitiveComponent>()
            : nullptr;
    }
} // namespace

void UThermalPropagationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    InWorld.GetTimerManager().SetTimer(TickHandle, this, &UThermalPropagationSubsystem::PropagateHeat,
        ThermalTickSeconds, true, ThermalTickSeconds);
}

void UThermalPropagationSubsystem::Deinitialize()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(TickHandle);
    }
    Super::Deinitialize();
}

void UThermalPropagationSubsystem::PropagateHeat()
{
    UWorld* World = GetWorld();
    if (!World) return;

    TArray<UMaterialStateComponent*> Components;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (UMaterialStateComponent* Component = It->FindComponentByClass<UMaterialStateComponent>())
        {
            Components.Add(Component);
        }
    }

    TArray<int32> NeighbourCounts;
    NeighbourCounts.Init(0, Components.Num());
    for (int32 AIndex = 0; AIndex < Components.Num(); ++AIndex)
    {
        UPrimitiveComponent* PrimitiveA = ThermalFindPrimitive(Components[AIndex]);
        if (!PrimitiveA || NeighbourCounts[AIndex] >= ThermalMaxNeighbours) continue;
        for (int32 BIndex = AIndex + 1; BIndex < Components.Num(); ++BIndex)
        {
            if (NeighbourCounts[AIndex] >= ThermalMaxNeighbours || NeighbourCounts[BIndex] >= ThermalMaxNeighbours) continue;
            UPrimitiveComponent* PrimitiveB = ThermalFindPrimitive(Components[BIndex]);
            if (!PrimitiveB || FVector::DistSquared(PrimitiveA->Bounds.Origin, PrimitiveB->Bounds.Origin) > FMath::Square(ThermalContactRadius)) continue;
            ApplyPair(Components[AIndex], Components[BIndex], ThermalTickSeconds);
            ++NeighbourCounts[AIndex];
            ++NeighbourCounts[BIndex];
        }
    }
}

void UThermalPropagationSubsystem::ApplyPair(UMaterialStateComponent* A, UMaterialStateComponent* B, float DeltaSeconds)
{
    UPrimitiveComponent* PrimitiveA = ThermalFindPrimitive(A);
    UPrimitiveComponent* PrimitiveB = ThermalFindPrimitive(B);
    if (!PrimitiveA || !PrimitiveB) return;

    const float Difference = A->Profile.Temperature_K - B->Profile.Temperature_K;
    const float Conductance = FMath::Min(A->Profile.GetEffectiveConductivity(), B->Profile.GetEffectiveConductivity());
    const float Energy = Difference * Conductance * ContactArea(PrimitiveA->Bounds, PrimitiveB->Bounds) * DeltaSeconds;
    const float CapacityA = FMath::Max(A->Profile.Density_kgm3 * BoundsVolume(PrimitiveA->Bounds) * A->Profile.HeatCapacity_JkgK, 1.0f);
    const float CapacityB = FMath::Max(B->Profile.Density_kgm3 * BoundsVolume(PrimitiveB->Bounds) * B->Profile.HeatCapacity_JkgK, 1.0f);
    A->Profile.Temperature_K -= Energy / CapacityA;
    B->Profile.Temperature_K += Energy / CapacityB;
    A->Profile.Phase = A->GetPhase();
    B->Profile.Phase = B->GetPhase();
}
