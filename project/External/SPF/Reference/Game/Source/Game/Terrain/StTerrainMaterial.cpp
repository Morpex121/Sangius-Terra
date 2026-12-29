#include "Terrain/StTerrainMaterial.h"

#include "Data/MaterialVisualResolver.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace StTerrain
{
    TMap<FString, UMaterialInterface*> ResolveZoneMaterials(const TArray<FZoneDef>& Zones)
    {
        TMap<FString, UMaterialInterface*> Out;
        TSet<FString> Seen;
        UMaterialVisualResolver& Resolver = UMaterialVisualResolver::Get();
        for (const FZoneDef& Zone : Zones)
        {
            if (Zone.MaterialName.IsEmpty() || Seen.Contains(Zone.MaterialName))
            {
                continue;
            }
            Seen.Add(Zone.MaterialName);
            UMaterialInterface* Material = Resolver.GetVisualMaterial(FName(*Zone.MaterialName));
            if (Material == nullptr)
            {
                UE_LOG(LogTemp, Warning,
                    TEXT("StTerrainMaterial: zone material '%s' did not resolve - default grey."),
                    *Zone.MaterialName);
                continue;
            }
            Out.Add(Zone.MaterialName, Material);
        }
        return Out;
    }

    void BuildZoneSectionGroups(const FChunkMesh& Mesh, FIntPoint Coord,
        const TArray<FZoneDef>& Zones, TArray<FZoneSectionGroup>& OutGroups)
    {
        OutGroups.Reset();
        const int32 TriCount = Mesh.Tris.Num() / 3;
        if (TriCount <= 0)
        {
            return;
        }

        // No zone data = one section over the whole mesh (GEN-1 fallback).
        if (Zones.Num() == 0)
        {
            FZoneSectionGroup All;
            All.ZoneIndex = INDEX_NONE;
            All.Tris = Mesh.Tris;
            OutGroups.Add(MoveTemp(All));
            return;
        }

        const float OriginXCm = static_cast<float>(Coord.X) * StTerrainMaterialChunkWidthCm;
        const float OriginYCm = static_cast<float>(Coord.Y) * StTerrainMaterialChunkWidthCm;

        TMap<int32, TArray<int32>> TrisByZone;
        for (int32 Tri = 0; Tri < TriCount; ++Tri)
        {
            const int32 IA = Mesh.Tris[3 * Tri];
            const int32 IB = Mesh.Tris[3 * Tri + 1];
            const int32 IC = Mesh.Tris[3 * Tri + 2];
            const FVector& A = Mesh.Verts[IA];
            const FVector& B = Mesh.Verts[IB];
            const FVector& C = Mesh.Verts[IC];
            const double CentroidXCm = (A.X + B.X + C.X) / 3.0 + OriginXCm;
            const double CentroidYCm = (A.Y + B.Y + C.Y) / 3.0 + OriginYCm;
            int32 ZoneIndex = DominantZoneIndex(Zones,
                CentroidXCm * 0.01, CentroidYCm * 0.01);

            // A centroid inside the river can belong to a nearly vertical
            // bank triangle. Translucent water there exposes alternating
            // strips of sky. Only the render material follows the solid bank.
            // Keep the original three indices, winding and collision geometry.
            if (Zones.IsValidIndex(ZoneIndex) && Zones[ZoneIndex].Shape == TEXT("polyline")
                && Zones[ZoneIndex].Phase == TEXT("Liquid") && Zones[ZoneIndex].MaterialName == TEXT("Water"))
            {
                const FVector Face = FVector::CrossProduct(B - A, C - A);
                // Steeper than 45 degrees. Avoid extra zone queries on the bed.
                if (Face.X * Face.X + Face.Y * Face.Y > Face.Z * Face.Z)
                {
                    bool bTouchesChannel = false;
                    bool bSingleBank = true;
                    int32 Bank = INDEX_NONE;
                    for (const FVector* V : { &A, &B, &C })
                    {
                        const int32 Corner = DominantZoneIndex(Zones,
                            (OriginXCm + V->X) * .01, (OriginYCm + V->Y) * .01);
                        if (Corner == ZoneIndex)
                        {
                            bTouchesChannel = true;
                        }
                        else if (Zones.IsValidIndex(Corner) && Zones[Corner].Phase == TEXT("Solid")
                            && (Bank == INDEX_NONE || Bank == Corner))
                        {
                            Bank = Corner;
                        }
                        else
                        {
                            bSingleBank = false; // confluence, world edge or ambiguous material
                        }
                    }
                    if (bTouchesChannel && bSingleBank && Bank != INDEX_NONE)
                    {
                        ZoneIndex = Bank;
                    }
                }
            }
            TArray<int32>& Tris = TrisByZone.FindOrAdd(ZoneIndex);
            Tris.Add(IA);
            Tris.Add(IB);
            Tris.Add(IC);
        }

        TArray<int32> ZoneIndices;
        TrisByZone.GetKeys(ZoneIndices);
        ZoneIndices.Sort();
        for (const int32 ZoneIndex : ZoneIndices)
        {
            FZoneSectionGroup Group;
            Group.ZoneIndex = ZoneIndex;
            Group.Tris = MoveTemp(TrisByZone.FindChecked(ZoneIndex));
            OutGroups.Add(MoveTemp(Group));
        }
    }

    void ApplyZoneSections(UProceduralMeshComponent& ProcMesh, const FChunkMesh& Mesh,
        const TArray<FZoneSectionGroup>& Groups, const TArray<FZoneDef>& Zones,
        const TMap<FString, UMaterialInterface*>& Materials, bool bCreateCollision)
    {
        ProcMesh.ClearAllMeshSections();
        ProcMesh.bUseComplexAsSimpleCollision = bCreateCollision;

        for (int32 Section = 0; Section < Groups.Num(); ++Section)
        {
            const FZoneSectionGroup& Group = Groups[Section];
            ProcMesh.CreateMeshSection(
                Section,
                Mesh.Verts,
                Group.Tris,
                Mesh.Normals,
                TArray<FVector2D>(),
                TArray<FColor>(),
                TArray<FProcMeshTangent>(),
                bCreateCollision);

            if (!Zones.IsValidIndex(Group.ZoneIndex))
            {
                continue;
            }
            if (UMaterialInterface* const* Material = Materials.Find(Zones[Group.ZoneIndex].MaterialName))
            {
                if (*Material != nullptr)
                {
                    ProcMesh.SetMaterial(Section, *Material);
                }
            }
        }
    }
}
