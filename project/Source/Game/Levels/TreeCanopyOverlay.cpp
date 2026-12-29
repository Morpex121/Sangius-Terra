#include "Levels/TreeCanopyOverlay.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectGlobals.h"

namespace TreeCanopyOverlay
{
    namespace
    {
        const TCHAR* TreeCanopyOverlayMeshPath =
            TEXT("/Game/SangiusTerra/VisualTreeLab/SM_ST_LeafRosettes_B.SM_ST_LeafRosettes_B");
        const TCHAR* TreeCanopyOverlayMaterialPath =
            TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_Leafcrown.MI_ST_Leafcrown");
        const FName TreeCanopyOverlayTag(TEXT("TreeCanopyOverlay"));

        TAutoConsoleVariable<int32> TreeCanopyOverlayCVar(
            TEXT("ST.Tree1B.CrownOverlay"),
            1,
            TEXT("TERRALAB-VISUAL-TREE-1B: 1 = Blender leaf-rosette crown overlay on intact trees (default), 0 = TREE-1 folded-lobe fallback."),
            ECVF_Cheat);
    }

    bool IsEnabled()
    {
        return TreeCanopyOverlayCVar.GetValueOnAnyThread() != 0;
    }

    UStaticMeshComponent* TryAttach(UWorld* World, AActor* Tree,
        UProceduralMeshComponent* TreeMesh, const CompoundGeometry::FCompound& WorldParts)
    {
        if (!World || !Tree || !TreeMesh || WorldParts.Parts.Num() != 13 || !IsEnabled())
        {
            return nullptr;
        }
        UStaticMesh* LeafMesh = LoadObject<UStaticMesh>(nullptr, TreeCanopyOverlayMeshPath);
        UMaterialInterface* LeafMaterial = LoadObject<UMaterialInterface>(nullptr,
            TreeCanopyOverlayMaterialPath);
        if (!LeafMesh || !LeafMaterial)
        {
            UE_LOG(LogTemp, Warning,
                TEXT("TreeCanopyOverlay: missing imported crown asset/material - TREE-1 crown fallback kept"));
            return nullptr;
        }
        const FBoxSphereBounds MeshBounds = LeafMesh->GetBounds();
        if (MeshBounds.BoxExtent.X <= KINDA_SMALL_NUMBER || MeshBounds.BoxExtent.Y <= KINDA_SMALL_NUMBER
            || MeshBounds.BoxExtent.Z <= KINDA_SMALL_NUMBER)
        {
            return nullptr;
        }

        const FTransform WorldToActor = Tree->GetActorTransform().Inverse();
        const int32 MaterialSlots = LeafMesh->GetStaticMaterials().Num();
        TArray<FTransform,TInlineAllocator<6>> Instances;
        for (int32 PartIndex = 1; PartIndex <= 6; ++PartIndex)
        {
            const SliceGeometry::FConvexPoly& Poly = WorldParts.Parts[PartIndex].Poly;
            if (Poly.V.Num() == 0)
            {
                continue;
            }
            const FBox PartBox(Poly.V);
            const FVector LocalCenter = WorldToActor.TransformPosition(PartBox.GetCenter());
            const FVector TargetExtent = PartBox.GetExtent();
            const double YawDeg = (PartIndex == 1) ? 0.0 : static_cast<double>((PartIndex * 67 + 23) % 360);
            const double YawRad = FMath::DegreesToRadians(YawDeg);
            const double C = FMath::Abs(FMath::Cos(YawRad));
            const double S = FMath::Abs(FMath::Sin(YawRad));
            const double FitX = C * MeshBounds.BoxExtent.X + S * MeshBounds.BoxExtent.Y;
            const double FitY = S * MeshBounds.BoxExtent.X + C * MeshBounds.BoxExtent.Y;
            const double ScaleXY = FMath::Min(
                FitX > KINDA_SMALL_NUMBER ? TargetExtent.X / FitX : 0.0,
                FitY > KINDA_SMALL_NUMBER ? TargetExtent.Y / FitY : 0.0);
            const double ScaleZ = MeshBounds.BoxExtent.Z > KINDA_SMALL_NUMBER
                ? TargetExtent.Z / MeshBounds.BoxExtent.Z : 0.0;
            if (ScaleXY <= KINDA_SMALL_NUMBER || ScaleZ <= KINDA_SMALL_NUMBER)
            {
                continue;
            }
            // Place the GLB bounds centre on the physical crown-part centre.
            const FVector ScaledCenter(MeshBounds.Origin.X * ScaleXY,
                MeshBounds.Origin.Y * ScaleXY, MeshBounds.Origin.Z * ScaleZ);
            const FQuat Rotation(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
            const FVector RotatedCenter = Rotation.RotateVector(ScaledCenter);
            FTransform RelXf(Rotation, LocalCenter - RotatedCenter, FVector(ScaleXY, ScaleXY, ScaleZ));

            Instances.Add(RelXf);
        }
        // Keep the entire procedural crown if any physical lobe cannot be fitted.
        if (Instances.Num()!=6 || MaterialSlots<1) return nullptr;
        auto* FirstOverlay=NewObject<UInstancedStaticMeshComponent>(Tree);
        if (!FirstOverlay) return nullptr;
        FirstOverlay->SetMobility(EComponentMobility::Movable);
        FirstOverlay->SetupAttachment(TreeMesh);
        FirstOverlay->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        FirstOverlay->SetCollisionResponseToAllChannels(ECR_Ignore);
        FirstOverlay->SetGenerateOverlapEvents(false);
        FirstOverlay->SetCanEverAffectNavigation(false);
        FirstOverlay->bUseAsOccluder=false;
        FirstOverlay->ComponentTags.Add(TreeCanopyOverlayTag);
        FirstOverlay->SetStaticMesh(LeafMesh);
        for (int32 Slot=0;Slot<MaterialSlots;++Slot)
            FirstOverlay->SetMaterial(Slot,LeafMaterial);
        for (const auto& Transform:Instances)
            FirstOverlay->AddInstance(Transform,false);
        FirstOverlay->RegisterComponent();
        if (!FirstOverlay->IsRegistered() || FirstOverlay->GetInstanceCount()!=Instances.Num())
        {
            FirstOverlay->DestroyComponent();
            return nullptr;
        }

        // Hide only the visual PMC crown sections; hulls, collision and the
        // registered SLICE compound stay untouched. On any failure above these
        // sections remain visible as the TREE-1 folded-lobe fallback.
        for (int32 Section = 0; Section < TreeMesh->GetNumSections(); ++Section)
        {
            if (TreeMesh->GetMaterial(Section) == LeafMaterial)
            {
                TreeMesh->SetMeshSectionVisible(Section, false);
            }
        }
        UE_LOG(LogTemp, Verbose,
            TEXT("TreeCanopyOverlay attached parts=6 visual_only=1 collision=0 asset=%s"),
            TreeCanopyOverlayMeshPath);
        return FirstOverlay;
    }
}
