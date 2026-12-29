#include "Terrain/StTerrainWaterBridge.h"

#include "Runes/FieldState.h" // EnvNorm::ReferenceFor - single rho source

namespace StTerrain
{
    // Square-grid check: width from the vertex count, cell size from the first row.
    static bool StTerrainWaterBridgeGrid(const FChunkMesh& Mesh, int32& OutWidth, float& OutCellSizeCm)
    {
        const int32 Num = Mesh.Verts.Num();
        const int32 Width = FMath::RoundToInt(FMath::Sqrt(static_cast<float>(Num)));
        if (Width < 2 || Width * Width != Num)
        {
            return false;
        }
        const float CellSize = Mesh.Verts[1].X - Mesh.Verts[0].X;
        if (!(CellSize > 0.0f))
        {
            return false;
        }
        OutWidth = Width;
        OutCellSizeCm = CellSize;
        return true;
    }

    // Summed cell volume under one descriptor. Returns a negative value when no
    // mesh cell falls inside the descriptor (no floor can be read there).
    static double StTerrainWaterBridgeVolumeCm3(
        const FWaterVolumeDescriptor& Desc,
        const FChunkMesh& Mesh,
        int32 Width,
        float CellSize,
        float DepthFloorCm,
        float& OutMinFloorZ)
    {
        const int32 Cells = Width - 1;
        const float Extent = static_cast<float>(Cells) * CellSize;
        if (!(Extent > 0.0f))
        {
            return -1.0;
        }

        // Mesh XY is local, descriptor XY is world; the chunk origin is an
        // integer multiple of the chunk extent, so floor-division recovers it.
        const float OriginX = FMath::FloorToFloat(Desc.BoundsCm.Min.X / Extent) * Extent;
        const float OriginY = FMath::FloorToFloat(Desc.BoundsCm.Min.Y / Extent) * Extent;
        const float SurfaceZ = Desc.SurfaceZCm;
        const double CellArea = static_cast<double>(CellSize) * static_cast<double>(CellSize);

        double VolumeCm3 = 0.0;
        bool bAnyCell = false;
        float MinFloorZ = 0.0f;
        for (int32 Iy = 0; Iy < Cells; ++Iy)
        {
            for (int32 Ix = 0; Ix < Cells; ++Ix)
            {
                const float CenterX = OriginX + (static_cast<float>(Ix) + 0.5f) * CellSize;
                const float CenterY = OriginY + (static_cast<float>(Iy) + 0.5f) * CellSize;
                if (CenterX < Desc.BoundsCm.Min.X || CenterX >= Desc.BoundsCm.Max.X ||
                    CenterY < Desc.BoundsCm.Min.Y || CenterY >= Desc.BoundsCm.Max.Y)
                {
                    continue;
                }

                const int32 A = Iy * Width + Ix;
                const int32 B = A + 1;
                const int32 C = A + Width;
                const int32 D = C + 1;
                const float Height = (Mesh.Verts[A].Z + Mesh.Verts[B].Z +
                                      Mesh.Verts[C].Z + Mesh.Verts[D].Z) * 0.25f;
                const float CornerMinZ = FMath::Min(FMath::Min(Mesh.Verts[A].Z, Mesh.Verts[B].Z),
                                                    FMath::Min(Mesh.Verts[C].Z, Mesh.Verts[D].Z));
                if (!bAnyCell || CornerMinZ < MinFloorZ)
                {
                    MinFloorZ = CornerMinZ;
                }
                bAnyCell = true;

                const float Depth = SurfaceZ - Height;
                if (Depth > DepthFloorCm)
                {
                    VolumeCm3 += CellArea * static_cast<double>(Depth);
                }
            }
        }

        if (!bAnyCell)
        {
            return -1.0;
        }
        OutMinFloorZ = MinFloorZ;
        return VolumeCm3;
    }

    TArray<FWaterBody> BuildWaterBodies(
        const TArray<FWaterVolumeDescriptor>& Descs,
        const FChunkMesh& Mesh,
        float DepthFloorCm)
    {
        TArray<FWaterBody> Bodies;
        int32 Width = 0;
        float CellSize = 0.0f;
        if (!StTerrainWaterBridgeGrid(Mesh, Width, CellSize))
        {
            return Bodies;
        }

        const float DensityKgM3 = EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3;
        for (const FWaterVolumeDescriptor& Desc : Descs)
        {
            float MinFloorZ = 0.0f;
            const double VolumeCm3 = StTerrainWaterBridgeVolumeCm3(
                Desc, Mesh, Width, CellSize, DepthFloorCm, MinFloorZ);
            if (VolumeCm3 <= 0.0)
            {
                continue;
            }

            FWaterBody Body;
            Body.Volume.Bounds = FBox(
                FVector(Desc.BoundsCm.Min.X, Desc.BoundsCm.Min.Y, MinFloorZ),
                FVector(Desc.BoundsCm.Max.X, Desc.BoundsCm.Max.Y, Desc.SurfaceZCm));
            Body.Volume.SurfaceZCm = Desc.SurfaceZCm;
            Body.Volume.DensityKgM3 = DensityKgM3;
            Body.Volume.TemperatureK = WaterSph::WaterRefTemperatureK;
            Body.Volume.bWellMixed = false; // spatial water is not a stirred reservoir
            Body.Volume.MassKg = static_cast<double>(DensityKgM3) * (VolumeCm3 * 1.0e-6);
            Body.Boundary = Body.Volume.Bounds;
            Bodies.Add(Body);
        }

        return Bodies;
    }

    int32 ApplyWaterBodiesToCore(
        WaterSph::FCore& Core,
        const TArray<FWaterBody>& Bodies,
        int32& OutSkipped)
    {
        OutSkipped = (Bodies.Num() > 1) ? (Bodies.Num() - 1) : 0;
        if (Bodies.Num() == 0)
        {
            return INDEX_NONE;
        }

        int32 BestIndex = 0;
        for (int32 Index = 1; Index < Bodies.Num(); ++Index)
        {
            if (Bodies[Index].Volume.MassKg > Bodies[BestIndex].Volume.MassKg)
            {
                BestIndex = Index;
            }
        }

        Core.SetVolume(Bodies[BestIndex].Volume);
        Core.SetBoundary(Bodies[BestIndex].Boundary);

        if (OutSkipped > 0)
        {
            UE_LOG(LogTemp, Warning,
                TEXT("StTerrainWaterBridge: core holds ONE REST body; applied %d of %d, skipped %d (mass %.3f kg)."),
                BestIndex, Bodies.Num(), OutSkipped, Bodies[BestIndex].Volume.MassKg);
        }
        return BestIndex;
    }
}
