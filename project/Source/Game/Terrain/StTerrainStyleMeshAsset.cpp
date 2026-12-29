#include "Terrain/StTerrainStyleMeshAsset.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Terrain/StTerrainStyleMesh.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    const TCHAR* StTerrainStylePoolTree = TEXT("tree");
    const TCHAR* StTerrainStylePoolGrass = TEXT("grass");

    TMap<FString, TObjectPtr<UStaticMesh>>& StTerrainStyleCache()
    {
        static TMap<FString, TObjectPtr<UStaticMesh>> Cache;
        return Cache;
    }

    bool& StTerrainStyleForcedFailure()
    {
        static bool bForced = false;
        return bForced;
    }

    FVector3f StTerrainStyleTangentFor(const FVector3f& Normal)
    {
        const FVector3f Axis = (FMath::Abs(Normal.Z) < 0.9f)
            ? FVector3f(0.f, 0.f, 1.f) : FVector3f(1.f, 0.f, 0.f);
        FVector3f Tangent = FVector3f::CrossProduct(Normal, Axis).GetSafeNormal();
        if (Tangent.IsNearlyZero())
        {
            Tangent = FVector3f(1.f, 0.f, 0.f);
        }
        return Tangent;
    }

    // The editor derives streaming data from mesh build metadata. Runtime fast
    // builds lack that metadata. Compute world cm per UV unit from the same
    // validated triangles, weighted by surface area, before creating resources.
    void StTerrainStyleSetMaterial(UStaticMesh& Mesh, UMaterialInterface* Material,
        const StTerrain::FStyleMesh& Source)
    {
        double Weighted = 0., Area = 0.;
        for (int32 I=0; I+2<Source.Tris.Num(); I+=3)
        {
            const int32 A=Source.Tris[I], B=Source.Tris[I+1], C=Source.Tris[I+2];
            const FVector2f U=Source.UV[B]-Source.UV[A], V=Source.UV[C]-Source.UV[A];
            const double Tex=FMath::Abs(double(U.X)*V.Y-double(U.Y)*V.X);
            const double Surface=FVector3f::CrossProduct(Source.Verts[B]-Source.Verts[A],
                Source.Verts[C]-Source.Verts[A]).Size();
            if (Tex>1.e-12 && Surface>0.)
            {
                Weighted+=Surface*FMath::Sqrt(Surface/Tex);
                Area+=Surface;
            }
        }
        auto& Slot=Mesh.GetStaticMaterials().Emplace_GetRef(Material);
        Slot.UVChannelData=FMeshUVChannelInfo(0.f);
        Slot.UVChannelData.LocalUVDensities[0]=Area>0. ? float(Weighted/Area) : 0.f;
    }

    // FStyleMesh (flat index list, per-vertex normals/UVs) -> FMeshDescription.
    // One polygon group = one material slot; triangles are triangulated so the
    // render-data build sees a non-empty mesh.
    bool StTerrainStyleFillDescription(const StTerrain::FStyleMesh& Source,
        FMeshDescription& Out)
    {
        if (Source.Verts.Num() == 0 || Source.Tris.Num() < 3
            || Source.Normals.Num() != Source.Verts.Num()
            || Source.UV.Num() != Source.Verts.Num())
        {
            return false;
        }

        FStaticMeshAttributes Attributes(Out);
        Attributes.Register();
        const auto Positions = Attributes.GetVertexPositions();
        const auto Normals = Attributes.GetVertexInstanceNormals();
        const auto Tangents = Attributes.GetVertexInstanceTangents();
        const auto BinormalSigns = Attributes.GetVertexInstanceBinormalSigns();
        const auto UVs = Attributes.GetVertexInstanceUVs();
        UVs.SetNumChannels(1);

        for (int32 Index = 0; Index < Source.Verts.Num(); ++Index)
        {
            const FVertexID Vertex = Out.CreateVertex();
            Positions[Vertex] = Source.Verts[Index];
        }

        const FPolygonGroupID Group = Out.CreatePolygonGroup();
        Attributes.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Style"));

        TArray<FVertexInstanceID> CornerInstances;
        CornerInstances.SetNum(3);
        for (int32 Tri = 0; Tri + 2 < Source.Tris.Num(); Tri += 3)
        {
            for (int32 Corner = 0; Corner < 3; ++Corner)
            {
                const int32 VertexIndex = Source.Tris[Tri + Corner];
                if (!Source.Verts.IsValidIndex(VertexIndex))
                {
                    return false;
                }
                const FVertexInstanceID Instance =
                    Out.CreateVertexInstance(FVertexID(VertexIndex));
                const FVector3f Normal = Source.Normals[VertexIndex];
                Normals[Instance] = Normal;
                Tangents[Instance] = StTerrainStyleTangentFor(Normal);
                BinormalSigns[Instance] = 1.0f;
                UVs.Set(Instance, 0, Source.UV[VertexIndex]);
                CornerInstances[Corner] = Instance;
            }
            Out.CreatePolygon(Group, CornerInstances);
        }
        Out.TriangulateMesh();
        return Out.Triangles().Num() > 0;
    }
}

namespace StTerrain
{
    int32 StTerrainStyleLodForPoolRing(const FString& Pool, ELodRing Ring)
    {
        if (Pool != StTerrainStylePoolTree && Pool != StTerrainStylePoolGrass)
        {
            return -1;
        }
        if (Ring == ELodRing::Outside)
        {
            return -1;
        }
        return static_cast<int32>(Ring); // Near 0, Mid 1, Far 2
    }

    UStaticMesh* StTerrainStyleGetOrBuildMesh(const FString& Pool, int32 Lod)
    {
        if ((Pool != StTerrainStylePoolTree && Pool != StTerrainStylePoolGrass)
            || Lod < 0 || Lod > 2)
        {
            return nullptr;
        }

        const FString Key = FString::Printf(TEXT("%s|%d|%d"), *Pool, Lod,
            StTerrainStyleMeshSeed);
        TMap<FString, TObjectPtr<UStaticMesh>>& Cache = StTerrainStyleCache();
        if (const TObjectPtr<UStaticMesh>* Cached = Cache.Find(Key))
        {
            return Cached->Get();
        }

        if (StTerrainStyleForcedFailure())
        {
            Cache.Add(Key, nullptr);
            UE_LOG(LogTemp, Warning,
                TEXT("StTerrainStyleMeshAsset: forced build failure for '%s' LOD %d - callers fall back to the content mesh."),
                *Pool, Lod);
            return nullptr;
        }

        const FStyleMesh Source = (Pool == StTerrainStylePoolTree)
            ? BuildStyleTree(StTerrainStyleMeshSeed, Lod)
            : BuildStyleGrassClump(StTerrainStyleMeshSeed, Lod);

        FMeshDescription Description;
        if (!StTerrainStyleFillDescription(Source, Description))
        {
            Cache.Add(Key, nullptr);
            UE_LOG(LogTemp, Warning,
                TEXT("StTerrainStyleMeshAsset: description for '%s' LOD %d is invalid - falling back to the content mesh."),
                *Pool, Lod);
            return nullptr;
        }

        const FName MeshName = MakeUniqueObjectName(GetTransientPackage(),
            UStaticMesh::StaticClass(),
            (Pool == StTerrainStylePoolTree) ? FName(TEXT("StStyleTree"))
                : FName(TEXT("StStyleGrass")));
        UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), MeshName,
            RF_Transient);
        Mesh->bSupportRayTracing = false;
        // TERRALAB-VISUAL-1: grass clumps use the two-sided cel foliage family
        // (world scatter and the TerraLab grove share the same blade mesh look).
        const TCHAR* StyleMaterialPath = Pool == StTerrainStylePoolTree
            ? TEXT("/Game/SangiusTerra/Materials/M_TerraGrove.M_TerraGrove")
            : TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_GroveGrass.MI_ST_GroveGrass");
        UMaterialInterface* StyleMaterial = LoadObject<UMaterialInterface>(nullptr, StyleMaterialPath);
        StTerrainStyleSetMaterial(*Mesh, StyleMaterial, Source);

        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bMarkPackageDirty = false;
        Params.bUseHashAsGuid = false;
        Params.bBuildSimpleCollision = false;
        Params.bCommitMeshDescription = false;
        Params.bFastBuild = true;
        Params.bAllowCpuAccess = false;
        const TArray<const FMeshDescription*> Descriptions{ &Description };
        if (!Mesh->BuildFromMeshDescriptions(Descriptions, Params))
        {
            Cache.Add(Key, nullptr);
            UE_LOG(LogTemp, Warning,
                TEXT("StTerrainStyleMeshAsset: BuildFromMeshDescriptions failed for '%s' LOD %d - falling back to the content mesh."),
                *Pool, Lod);
            return nullptr;
        }

        // The cache is not a UPROPERTY holder; the mesh must outlive it.
        Mesh->AddToRoot();
        Cache.Add(Key, Mesh);
        return Mesh;
    }

    UStaticMesh* StTerrainStyleGetOrBuildGrassVariant(int32 Variant)
    {
        const int32 Index = ((Variant % 3) + 3) % 3;
        if (Index == 0)
        {
            return StTerrainStyleGetOrBuildMesh(TEXT("grass"), 0);
        }
        const int32 Seeds[3] = { StTerrainStyleMeshSeed, 2027, 3851 };
        const int32 Seed = Seeds[Index];
        const FString Key = FString::Printf(TEXT("grass|0|%d"), Seed);
        TMap<FString, TObjectPtr<UStaticMesh>>& Cache = StTerrainStyleCache();
        if (const TObjectPtr<UStaticMesh>* Cached = Cache.Find(Key))
        {
            return Cached->Get();
        }
        if (StTerrainStyleForcedFailure())
        {
            Cache.Add(Key, nullptr);
            return nullptr;
        }
        const FStyleMesh Source = BuildStyleGrassClump(Seed, 0);
        FMeshDescription Description;
        if (!StTerrainStyleFillDescription(Source, Description))
        {
            Cache.Add(Key, nullptr);
            return nullptr;
        }
        const FName MeshName = MakeUniqueObjectName(GetTransientPackage(),
            UStaticMesh::StaticClass(), FName(TEXT("StStyleGrassVar")));
        UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage(), MeshName, RF_Transient);
        Mesh->bSupportRayTracing = false;
        UMaterialInterface* StyleMaterial = LoadObject<UMaterialInterface>(nullptr,
            TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_GroveGrass.MI_ST_GroveGrass"));
        StTerrainStyleSetMaterial(*Mesh, StyleMaterial, Source);
        UStaticMesh::FBuildMeshDescriptionsParams Params;
        Params.bMarkPackageDirty = false;
        Params.bUseHashAsGuid = false;
        Params.bBuildSimpleCollision = false;
        Params.bCommitMeshDescription = false;
        Params.bFastBuild = true;
        Params.bAllowCpuAccess = false;
        const TArray<const FMeshDescription*> Descriptions{ &Description };
        if (!Mesh->BuildFromMeshDescriptions(Descriptions, Params))
        {
            Cache.Add(Key, nullptr);
            return nullptr;
        }
        Mesh->AddToRoot();
        Cache.Add(Key, Mesh);
        return Mesh;
    }

    void StTerrainStyleSetForceBuildFailure(bool bForce)
    {
        StTerrainStyleForcedFailure() = bForce;
        StTerrainStyleCache().Reset();
    }
}
