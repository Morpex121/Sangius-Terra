#include "Terrain/StTerrainWorld.h"
#include "Terrain/StTerrainTreeAim.h"
#include "World/TerraWorldFrame.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialStateComponent.h"
#include "ProceduralMeshComponent.h"

bool AStTerrainWorld::ActivateTreeOnRay(const FVector& Start, const FVector& End, FHitResult& OutHit)
{
    StTerrainTreeAim::FTarget Target;
    if (!StTerrainTreeAim::Trace(*this, Start, End, Target) || ActivatedTreeIds.Contains(Target.Id))
        return false;
    auto* Source = Target.Component.Get();
    if (!Source || !Source->GetStaticMesh()) return false;
    const FBox Bounds = Source->GetStaticMesh()->GetBoundingBox();
    const FVector Base = Target.Transform.TransformPosition(FVector(0, 0, Bounds.Min.Z));
    const double Height = Bounds.GetSize().Z * Target.Transform.GetScale3D().Z;
    // forest,tree in props.csv uses Acacia. The compound owns both rendering and hulls.
    AActor* Tree = MaterialLabSliceBody::SpawnProceduralTree(GetWorld(), Base, Height,
        TEXT("Acacia"), NAME_None);
    if (!IsValid(Tree)) return false;
    auto* Body = Cast<UProceduralMeshComponent>(Tree->GetRootComponent());
    auto* State = Tree->FindComponentByClass<UMaterialStateComponent>();
    FHitResult Hit;
    FTransform Check;
    FCollisionQueryParams Params;
    // Confirm an actual hit on the replacement before changing the source layer.
    if (!Body || !Body->IsSimulatingPhysics() || !State || !(State->MassKg > 0.f) ||
        !Body->LineTraceComponent(Hit, Start, End, Params) || Hit.GetActor() != Tree ||
        !Target.Component.IsValid() || !Source->GetInstanceTransform(Target.Index, Check, true) ||
        !Check.Equals(Target.Transform) || !Source->RemoveInstance(Target.Index))
    {
        Tree->Destroy();
        return false;
    }
    if(FTerraWorldFrame::Get(GetWorld()))
        State->ExchangeBodyId=FName(*(FString(TEXT("forest_"))+FGuid::NewGuid().ToString(EGuidFormats::Digits)));
    ActivatedTreeIds.Add(Target.Id);
    Tree->Tags.Add(FName(*Target.Id));
    Tree->Tags.AddUnique(TEXT("ForestBody"));
    Tree->Tags.AddUnique(TEXT("SliceConserveVolume"));
    Tree->Tags.AddUnique(TEXT("RuneWorldThermalTarget"));
    Tree->Tags.AddUnique(TEXT("RuneCatalogBody"));
    OutHit = Hit;
    UE_LOG(LogTemp, Display, TEXT("TREE_ACTIVE id=%s mass=%.3f height=%.2f point=%s"),
        *Target.Id, State->MassKg, Height, *Hit.ImpactPoint.ToString());
    return true;
}
