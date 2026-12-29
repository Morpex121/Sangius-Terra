#include "Terrain/StTerrainInstances.h"

#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Terrain/StTerrainStyleMeshAsset.h"

namespace
{
    // Fixed emission order keeps layers and their keys deterministic.
    const TCHAR* const StTerrainIsmPoolOrder[] = {
        TEXT("tree"), TEXT("grass"), TEXT("reed"), TEXT("rock"), TEXT("boulder")};

    // GEN-2o: style mesh fallbacks taken; warnings are one per (pool, ring).
    int32 StTerrainIsmStyleFallbacks = 0;
    TSet<FString>& StTerrainIsmWarnedFallbacks()
    {
        static TSet<FString> Warned;
        return Warned;
    }
}

namespace StTerrain
{
    // One mesh per pool, verified on disk (grep under Content). GrassMat holds no
    // meshes, so the grass/reed meshes come from Advanced_Auto_Material/Models/Grass.
    static const TCHAR* StTerrainIsmMeshTree = TEXT("/Game/HighPoly_Tree_Model/Meshes/SM_HP_Tree.SM_HP_Tree");
    static const TCHAR* StTerrainIsmMeshGrass = TEXT("/Game/Advanced_Auto_Material/Models/Grass/SM_Grass_Clump_A.SM_Grass_Clump_A");
    static const TCHAR* StTerrainIsmMeshReed = TEXT("/Game/Advanced_Auto_Material/Models/Grass/SM_Grass_Thin_Stem_2.SM_Grass_Thin_Stem_2");
    static const TCHAR* StTerrainIsmMeshRock = TEXT("/Game/Rock_Collection_04/Meshes/Rock_01/StaticMeshes/SM_Rock_01.SM_Rock_01");
    static const TCHAR* StTerrainIsmMeshBoulder = TEXT("/Game/Rock_Collection_04/Meshes/Rock_05/StaticMeshes/SM_Rock_05.SM_Rock_05");

    static int32 StTerrainIsmRingRank(ELodRing Ring)
    {
        return static_cast<int32>(Ring);
    }

    FString StTerrainIsmPoolForKind(const FString& Kind)
    {
        if (Kind == TEXT("tree")) { return TEXT("tree"); }
        if (Kind == TEXT("grass")) { return TEXT("grass"); }
        if (Kind == TEXT("reed")) { return TEXT("reed"); }
        if (Kind == TEXT("rock")) { return TEXT("rock"); }
        if (Kind == TEXT("boulder")) { return TEXT("boulder"); }
        return FString();
    }

    bool StTerrainIsmPoolAllowedInRing(const FString& Pool, ELodRing Ring)
    {
        if (Ring == ELodRing::Outside)
        {
            return false;
        }
        if (Pool == TEXT("tree") || Pool == TEXT("grass") || Pool == TEXT("reed"))
        {
            return Ring == ELodRing::Near || Ring == ELodRing::Mid;
        }
        if (Pool == TEXT("rock") || Pool == TEXT("boulder"))
        {
            return true;
        }
        return false;
    }

    const TCHAR* StTerrainIsmMeshPath(const FString& Pool)
    {
        if (Pool == TEXT("tree")) { return StTerrainIsmMeshTree; }
        if (Pool == TEXT("grass")) { return StTerrainIsmMeshGrass; }
        if (Pool == TEXT("reed")) { return StTerrainIsmMeshReed; }
        if (Pool == TEXT("rock")) { return StTerrainIsmMeshRock; }
        if (Pool == TEXT("boulder")) { return StTerrainIsmMeshBoulder; }
        return nullptr;
    }

    bool StTerrainIsmPoolCastsShadow(const FString& Pool)
    {
        return Pool != TEXT("grass") && Pool != TEXT("reed");
    }

    float StTerrainIsmCullDistanceCm(ELodRing Ring)
    {
        if (Ring == ELodRing::Near) { return StTerrainIsmNearCullCm; }
        if (Ring == ELodRing::Mid) { return StTerrainIsmMidCullCm; }
        return StTerrainIsmFarCullCm;
    }

    float StTerrainIsmInstanceCullCm(const FString& Pool, ELodRing Ring)
    {
        if (Pool == TEXT("grass") || Pool == TEXT("reed"))
        {
            return StTerrainIsmGrassCullCm;
        }
        return StTerrainIsmCullDistanceCm(Ring);
    }

    float StTerrainIsmComponentCullCm(const FString& Pool, ELodRing Ring)
    {
        return StTerrainIsmInstanceCullCm(Pool, Ring) + StTerrainIsmCullMarginCm;
    }

    void StTerrainIsmBuildChunkLayers(FIntPoint Coord, ELodRing Ring,
        const TArray<FScatterInstance>& Instances, const TArray<double>* Zs,
        const TArray<FScatterRule>& Rules, FIntPoint CenterChunk,
        TArray<FIsmLayerData>& OutLayers, double Growth, double Wet, double Wood, double Ore)
    {
        OutLayers.Reset();
        if (Ring == ELodRing::Outside)
        {
            return;
        }

        const FVector OriginCm(
            static_cast<double>(Coord.X - CenterChunk.X) * StTerrainIsmChunkSizeCm,
            static_cast<double>(Coord.Y - CenterChunk.Y) * StTerrainIsmChunkSizeCm,
            0.0);

        TMap<FString, TArray<FTransform>> ByPool;
        for (int32 Index = 0; Index < Instances.Num(); ++Index)
        {
            const FScatterInstance& Instance = Instances[Index];
            if (!Rules.IsValidIndex(Instance.RuleIndex))
            {
                continue;
            }
            const FString Pool = StTerrainIsmPoolForKind(Rules[Instance.RuleIndex].Kind);
            if (Pool.IsEmpty() || !StTerrainIsmPoolAllowedInRing(Pool, Ring))
            {
                continue;
            }
            const double ZM = (Zs != nullptr && Zs->IsValidIndex(Index)) ? (*Zs)[Index] : 0.0;
            float VisualScale=Instance.Scale;
            if(Growth>=0. && Wet>=0. && (Pool==TEXT("reed") || Pool==TEXT("grass")))
            {
                const auto& Rule=Rules[Instance.RuleIndex];
                const double Response=Pool==TEXT("reed") ? Wet*Wet : Growth;
                const float Target=FMath::Lerp(Rule.ScaleMin,Rule.ScaleMax,float(FMath::Clamp(Response,0.,1.)));
                VisualScale=FMath::Lerp(Instance.Scale,Target,.45f);
            }
            if((Pool==TEXT("tree") && Wood>=0.) ||
                ((Pool==TEXT("rock") || Pool==TEXT("boulder")) && Ore>=0.))
            {
                const auto& Rule=Rules[Instance.RuleIndex];
                const double Value=Pool==TEXT("tree")?Wood:Ore;
                const float Target=FMath::Lerp(Rule.ScaleMin,Rule.ScaleMax,float(FMath::Clamp(Value,0.,1.)));
                VisualScale=FMath::Lerp(Instance.Scale,Target,.25f);
            }
            ByPool.FindOrAdd(Pool).Add(FTransform(
                FRotator(0.0f, Instance.YawDeg, 0.0f),
                FVector(Instance.PosM.X * 100.0 - OriginCm.X,
                    Instance.PosM.Y * 100.0 - OriginCm.Y, ZM * 100.0),
                FVector(VisualScale)));
        }

        for (const TCHAR* PoolName : StTerrainIsmPoolOrder)
        {
            TArray<FTransform>* Transforms = ByPool.Find(FString(PoolName));
            if (Transforms == nullptr || Transforms->Num() == 0)
            {
                continue;
            }

            FIsmLayerData& Layer = OutLayers.AddDefaulted_GetRef();
            Layer.Pool = PoolName;
            Layer.Ring = Ring;
            Layer.Coord = Coord;
            Layer.OriginCm = OriginCm;

            double ZMin = (*Transforms)[0].GetLocation().Z;
            double ZMax = ZMin;
            for (const FTransform& Transform : *Transforms)
            {
                ZMin = FMath::Min(ZMin, static_cast<double>(Transform.GetLocation().Z));
                ZMax = FMath::Max(ZMax, static_cast<double>(Transform.GetLocation().Z));
            }
            const double AboveCm = (Layer.Pool == TEXT("tree"))
                ? StTerrainIsmCanopyZAboveCm : StTerrainIsmGroundZAboveCm;
            Layer.LocalBox = FBox(
                FVector(0.0, 0.0, ZMin - StTerrainIsmBoxZBelowCm),
                FVector(StTerrainIsmChunkSizeCm, StTerrainIsmChunkSizeCm, ZMax + AboveCm));
            Layer.Transforms = MoveTemp(*Transforms);
        }
    }

    FString StTerrainIsmLayerKey(const FIsmLayerData& Layer)
    {
        return FString::Printf(TEXT("%s|%d|%d|%d"), *Layer.Pool,
            StTerrainIsmRingRank(Layer.Ring), Layer.Coord.X, Layer.Coord.Y);
    }

    UStaticMesh* StTerrainIsmResolveMesh(const FString& Pool, ELodRing Ring)
    {
        const int32 StyleLod = StTerrainStyleLodForPoolRing(Pool, Ring);
        if (StyleLod >= 0)
        {
            if (UStaticMesh* StyleMesh = StTerrainStyleGetOrBuildMesh(Pool, StyleLod))
            {
                return StyleMesh;
            }
            ++StTerrainIsmStyleFallbacks;
            const FString WarnedKey = FString::Printf(TEXT("%s|%d"), *Pool, StyleLod);
            if (!StTerrainIsmWarnedFallbacks().Contains(WarnedKey))
            {
                StTerrainIsmWarnedFallbacks().Add(WarnedKey);
                UE_LOG(LogTemp, Warning,
                    TEXT("StTerrainInstances: style mesh '%s' LOD %d unavailable - falling back to the content mesh %s."),
                    *Pool, StyleLod,
                    StTerrainIsmMeshPath(Pool) ? StTerrainIsmMeshPath(Pool) : TEXT("<none>"));
            }
        }
        const TCHAR* MeshPath = StTerrainIsmMeshPath(Pool);
        return MeshPath
            ? Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr,
                MeshPath, nullptr, LOAD_NoWarn))
            : nullptr;
    }

    int32 StTerrainIsmStyleFallbackCount()
    {
        return StTerrainIsmStyleFallbacks;
    }

    void StTerrainIsmResetStyleFallbackCount()
    {
        StTerrainIsmStyleFallbacks = 0;
        StTerrainIsmWarnedFallbacks().Reset();
    }

    UInstancedStaticMeshComponent* StTerrainIsmCreateComponent(AActor& Owner,
        USceneComponent& Root, const FIsmLayerData& Layer)
    {
        UStaticMesh* Mesh = StTerrainIsmResolveMesh(Layer.Pool, Layer.Ring);
        if (Mesh == nullptr)
        {
            UE_LOG(LogTemp, Warning,
                TEXT("StTerrainInstances: mesh for pool '%s' (%s) not found - layer skipped."),
                *Layer.Pool, StTerrainIsmMeshPath(Layer.Pool)
                    ? StTerrainIsmMeshPath(Layer.Pool) : TEXT("<none>"));
            return nullptr;
        }

        UStTerrainIsmChunkComponent* Component = NewObject<UStTerrainIsmChunkComponent>(&Owner);
        Component->Pool = Layer.Pool;
        Component->SetStaticMesh(Mesh);
        Component->SetMobility(EComponentMobility::Movable);
        Component->SetupAttachment(&Root);
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Component->SetGenerateOverlapEvents(false);
        Component->SetCanEverAffectNavigation(false);
        Component->NumCustomDataFloats = 0;
        StTerrainIsmApplyPlacement(*Component, Layer);
        Component->RegisterComponent();
        return Component;
    }

    void StTerrainIsmApplyPlacement(UInstancedStaticMeshComponent& Component,
        const FIsmLayerData& Layer)
    {
        if (UStTerrainIsmChunkComponent* ChunkComponent = Cast<UStTerrainIsmChunkComponent>(&Component))
        {
            ChunkComponent->LocalBox = Layer.LocalBox;
        }
        // A pooled component keeps its pool but changes rings, so its style LOD
        // follows the new ring; non-styled pools never touch their mesh here.
        if (StTerrainStyleLodForPoolRing(Layer.Pool, Layer.Ring) >= 0)
        {
            if (UStaticMesh* Mesh = StTerrainIsmResolveMesh(Layer.Pool, Layer.Ring))
            {
                if (Component.GetStaticMesh() != Mesh)
                {
                    Component.SetStaticMesh(Mesh);
                }
            }
        }
        Component.SetRelativeLocation(Layer.OriginCm);
        const int32 InstanceCullCm = FMath::RoundToInt(
            StTerrainIsmInstanceCullCm(Layer.Pool, Layer.Ring));
        Component.SetCullDistances(InstanceCullCm, InstanceCullCm);
        Component.SetCullDistance(StTerrainIsmComponentCullCm(Layer.Pool, Layer.Ring));
        Component.SetCastShadow(StTerrainIsmPoolCastsShadow(Layer.Pool));
        Component.SetVisibility(true, true);
        if (Component.IsRegistered())
        {
            Component.UpdateBounds();
        }
    }
}

FBoxSphereBounds UStTerrainIsmChunkComponent::CalcBounds(const FTransform& BoundTransform) const
{
    const FBox Box = LocalBox.IsValid
        ? LocalBox
        : FBox(FVector(0.0, 0.0, -StTerrain::StTerrainIsmBoxZBelowCm),
            FVector(StTerrain::StTerrainIsmChunkSizeCm, StTerrain::StTerrainIsmChunkSizeCm,
                StTerrain::StTerrainIsmGroundZAboveCm));
    return FBoxSphereBounds(Box.TransformBy(BoundTransform));
}
