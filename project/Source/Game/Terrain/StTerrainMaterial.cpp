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

    // TERRALAB-VISUAL-2: zone edge blend weights. The function only reads the
    // canonical zone definitions and writes a visual vertex color mask.
    void BuildZoneEdgeBlendColors(const FChunkMesh& Mesh, FIntPoint Coord,
        const TArray<FZoneDef>& Zones, float BlendWidthM, TArray<FColor>& OutColors)
    {
        OutColors.Init(FColor(0, 0, 0, 255), Mesh.Verts.Num());
        if (Zones.Num() == 0 || BlendWidthM <= 0.f)
        {
            return;
        }
        const double OriginXM = static_cast<double>(Coord.X) * StTerrainMaterialChunkWidthCm * 0.01;
        const double OriginYM = static_cast<double>(Coord.Y) * StTerrainMaterialChunkWidthCm * 0.01;
        for (int32 VertexIndex = 0; VertexIndex < Mesh.Verts.Num(); ++VertexIndex)
        {
            const FVector& Vertex = Mesh.Verts[VertexIndex];
            const double XM = OriginXM + Vertex.X * 0.01;
            const double YM = OriginYM + Vertex.Y * 0.01;
            const int32 HereZone = DominantZoneIndex(Zones, XM, YM);
            if (!Zones.IsValidIndex(HereZone))
            {
                continue;
            }
            const FString& HereMaterial = Zones[HereZone].MaterialName;
            double BestDistanceM = static_cast<double>(BlendWidthM);
            for (const FZoneDef& Candidate : Zones)
            {
                if (Candidate.Shape != TEXT("disc") && Candidate.Shape != TEXT("polyline"))
                {
                    continue;
                }
                const double DistanceM = StTerrainZonesDistanceToEdge(Candidate, XM, YM);
                if (FMath::Abs(DistanceM) >= BestDistanceM)
                {
                    continue;
                }
                // Probe 0.6 m across the edge; only a real material boundary
                // (not an inner polygon hidden under a higher-priority zone) blends.
                const double Eps = 0.05;
                const double GradX = StTerrainZonesDistanceToEdge(Candidate, XM + Eps, YM)
                    - StTerrainZonesDistanceToEdge(Candidate, XM - Eps, YM);
                const double GradY = StTerrainZonesDistanceToEdge(Candidate, XM, YM + Eps)
                    - StTerrainZonesDistanceToEdge(Candidate, XM, YM - Eps);
                const double Len = FMath::Sqrt(GradX * GradX + GradY * GradY);
                if (Len <= 1.0e-9)
                {
                    continue;
                }
                const double Nx = GradX / Len;
                const double Ny = GradY / Len;
                // Project to the zone edge, then probe 0.4 m on each side.
                const double EdgeX = XM - DistanceM * Nx;
                const double EdgeY = YM - DistanceM * Ny;
                const int32 OutZone = DominantZoneIndex(Zones, EdgeX + Nx * 0.4, EdgeY + Ny * 0.4);
                const int32 InZone = DominantZoneIndex(Zones, EdgeX - Nx * 0.4, EdgeY - Ny * 0.4);
                if (!Zones.IsValidIndex(OutZone) || !Zones.IsValidIndex(InZone))
                {
                    continue;
                }
                const FString& OutMaterial = Zones[OutZone].MaterialName;
                const FString& InMaterial = Zones[InZone].MaterialName;
                if (OutMaterial == InMaterial
                    || (OutMaterial != HereMaterial && InMaterial != HereMaterial))
                {
                    continue;
                }
                BestDistanceM = FMath::Abs(DistanceM);
            }
            if (BestDistanceM < static_cast<double>(BlendWidthM))
            {
                const double T = FMath::Clamp(BestDistanceM / static_cast<double>(BlendWidthM), 0.0, 1.0);
                const double Weight = 1.0 - T * T * (3.0 - 2.0 * T);
                const int32 Byte = FMath::Clamp(FMath::RoundToInt(Weight * 255.0), 0, 255);
                OutColors[VertexIndex] = FColor(static_cast<uint8>(Byte), 0, 0, 255);
            }
        }
    }

    void ApplyZoneSections(UProceduralMeshComponent& ProcMesh, const FChunkMesh& Mesh,
        const TArray<FZoneSectionGroup>& Groups, const TArray<FZoneDef>& Zones,
        const TMap<FString, UMaterialInterface*>& Materials, bool bCreateCollision,
        const TArray<FColor>* VertexColors)
    {
        ProcMesh.ClearAllMeshSections();
        ProcMesh.bUseComplexAsSimpleCollision = bCreateCollision;
        static const TArray<FColor> EmptyColors;

        for (int32 Section = 0; Section < Groups.Num(); ++Section)
        {
            const FZoneSectionGroup& Group = Groups[Section];
            ProcMesh.CreateMeshSection(
                Section,
                Mesh.Verts,
                Group.Tris,
                Mesh.Normals,
                TArray<FVector2D>(),
                VertexColors ? *VertexColors : EmptyColors,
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
