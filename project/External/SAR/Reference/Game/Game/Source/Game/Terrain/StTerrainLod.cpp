#include "Terrain/StTerrainLod.h"

// Unity discipline: file-prefixed helpers, no file-scope using namespace.
namespace StTerrain
{
    namespace
    {
        constexpr float StTerrainLodChunkSizeM = 32.0f;
        constexpr float StTerrainLodNearMaxM = 96.0f;
        constexpr float StTerrainLodMidMaxM = 256.0f;
        constexpr float StTerrainLodDiscM = 512.0f + 16.0f;

        struct StTerrainLodEdge
        {
            TArray<float> AlongCm; // ascending world coordinate along the border
            TArray<float> Zcm;     // world height in cm at that border vertex
        };

        // Side order is fixed: 0=W, 1=E, 2=S, 3=N.
        const FIntPoint StTerrainLodSideOffset[4] = {
            FIntPoint(-1, 0), FIntPoint(1, 0), FIntPoint(0, -1), FIntPoint(0, 1)};

        int32 StTerrainLodEdgeIndex(int32 Side, int32 CellIndex, int32 Cells, int32 Width)
        {
            if (Side == 0) { return CellIndex * Width + 0; }
            if (Side == 1) { return CellIndex * Width + Cells; }
            if (Side == 2) { return 0 * Width + CellIndex; }
            return Cells * Width + CellIndex;
        }

        // One mesh border, ascending along its world axis (Y for W/E, X for S/N).
        void StTerrainLodExtractEdge(const FChunkMesh& Mesh, const FChunkParams& Params,
            int32 Side, StTerrainLodEdge& Out)
        {
            const int32 Cells = FMath::Max(Params.Cells, 1);
            const int32 Width = Cells + 1;
            const float OriginX = static_cast<float>(Params.Coord.X) * Cells * Params.CellSizeCm;
            const float OriginY = static_cast<float>(Params.Coord.Y) * Cells * Params.CellSizeCm;
            Out.AlongCm.Reset(Cells + 1);
            Out.Zcm.Reset(Cells + 1);
            for (int32 Index = 0; Index <= Cells; ++Index)
            {
                const int32 VertIndex = StTerrainLodEdgeIndex(Side, Index, Cells, Width);
                const float Along = (Side <= 1)
                    ? OriginY + static_cast<float>(Index) * Params.CellSizeCm
                    : OriginX + static_cast<float>(Index) * Params.CellSizeCm;
                Out.AlongCm.Add(Along);
                Out.Zcm.Add(Mesh.Verts[VertIndex].Z);
            }
        }

        // Pulls this chunk's border onto the neighbour's edge by linear interpolation.
        // Coarse cell size always divides the fine one (800/400/200), so the aligned
        // vertex indices use an integer ratio.
        void StTerrainLodPullEdge(FChunkMesh& Mesh, const FChunkParams& Params,
            const FIntPoint& NeighborCoord, int32 Side, FVector2D FocusM)
        {
            const ELodRing NeighborRing = ClassifyChunk(NeighborCoord, FocusM);
            const FChunkParams NeighborParams = MakeLodParams(Params.Seed, NeighborCoord,
                NeighborRing, Params.HeightCtx);
            const FChunkMesh NeighborMesh = BuildLodChunkMesh(Params.Seed, NeighborCoord,
                Params.HeightCtx, FocusM);

            StTerrainLodEdge NeighborEdge;
            StTerrainLodExtractEdge(NeighborMesh, NeighborParams, Side ^ 1, NeighborEdge);

            const int32 Cells = FMath::Max(Params.Cells, 1);
            const int32 NeighborCells = FMath::Max(NeighborParams.Cells, 1);
            const int32 Ratio = FMath::Max(Cells / NeighborCells, 1);
            const int32 Width = Cells + 1;
            if (NeighborEdge.Zcm.Num() != NeighborCells + 1)
            {
                return;
            }

            for (int32 Index = 0; Index <= Cells; ++Index)
            {
                int32 Seg = Index / Ratio;
                if (Seg >= NeighborCells)
                {
                    Seg = NeighborCells - 1;
                }
                const float T = static_cast<float>(Index - Seg * Ratio) / static_cast<float>(Ratio);
                const float ZInterp = FMath::Lerp(NeighborEdge.Zcm[Seg], NeighborEdge.Zcm[Seg + 1], T);
                Mesh.Verts[StTerrainLodEdgeIndex(Side, Index, Cells, Width)].Z = ZInterp;
            }
        }
    }

    ELodRing ClassifyChunk(FIntPoint Coord)
    {
        return ClassifyChunk(Coord, FVector2D(0.0, 0.0));
    }

    ELodRing ClassifyChunk(FIntPoint Coord, FVector2D FocusM)
    {
        const float CenterX = static_cast<float>(Coord.X) * StTerrainLodChunkSizeM;
        const float CenterY = static_cast<float>(Coord.Y) * StTerrainLodChunkSizeM;
        const float DiscDist = FMath::Sqrt(CenterX * CenterX + CenterY * CenterY);
        if (DiscDist > StTerrainLodDiscM)
        {
            return ELodRing::Outside;
        }
        const float FocusDx = CenterX - static_cast<float>(FocusM.X);
        const float FocusDy = CenterY - static_cast<float>(FocusM.Y);
        const float Dist = FMath::Sqrt(FocusDx * FocusDx + FocusDy * FocusDy);
        if (Dist < StTerrainLodNearMaxM)
        {
            return ELodRing::Near;
        }
        if (Dist < StTerrainLodMidMaxM)
        {
            return ELodRing::Mid;
        }
        return ELodRing::Far;
    }

    FChunkParams MakeLodParams(int32 Seed, FIntPoint Coord, ELodRing Ring,
        const FZoneHeightCtx* HeightCtx)
    {
        FChunkParams Params;
        Params.Seed = Seed;
        Params.Coord = Coord;
        Params.HeightCtx = HeightCtx;
        switch (Ring)
        {
        case ELodRing::Near:
            Params.Cells = 16;
            Params.CellSizeCm = 200.0f;
            break;
        case ELodRing::Mid:
            Params.Cells = 8;
            Params.CellSizeCm = 400.0f;
            break;
        default: // Far and Outside keep the coarsest grid
            Params.Cells = 4;
            Params.CellSizeCm = 800.0f;
            break;
        }
        return Params;
    }

    bool RingHasCollision(ELodRing Ring)
    {
        return Ring == ELodRing::Near;
    }

    FChunkMesh BuildLodChunkMesh(int32 Seed, FIntPoint Coord, const FZoneHeightCtx* HeightCtx,
        FVector2D FocusM)
    {
        const ELodRing Ring = ClassifyChunk(Coord, FocusM);
        const FChunkParams Params = MakeLodParams(Seed, Coord, Ring, HeightCtx);
        FChunkMesh Mesh = BuildChunkMesh(Params);
        if (Ring == ELodRing::Outside)
        {
            return Mesh;
        }

        for (int32 Side = 0; Side < 4; ++Side)
        {
            const FIntPoint NeighborCoord(
                Coord.X + StTerrainLodSideOffset[Side].X,
                Coord.Y + StTerrainLodSideOffset[Side].Y);
            const ELodRing NeighborRing = ClassifyChunk(NeighborCoord, FocusM);
            if (NeighborRing == ELodRing::Outside)
            {
                continue;
            }
            if (static_cast<int32>(NeighborRing) <= static_cast<int32>(Ring))
            {
                continue; // equal or finer neighbour: this chunk keeps its vertices
            }
            StTerrainLodPullEdge(Mesh, Params, NeighborCoord, Side, FocusM);
        }
        return Mesh;
    }

    FLodStats CountChunksByRing(float RadiusM, FVector2D FocusM)
    {
        FLodStats Stats;
        if (RadiusM <= 0.0f)
        {
            return Stats;
        }
        const int32 Range = FMath::CeilToInt(RadiusM / StTerrainLodChunkSizeM);
        for (int32 X = -Range; X <= Range; ++X)
        {
            for (int32 Y = -Range; Y <= Range; ++Y)
            {
                const FIntPoint Coord(X, Y);
                const ELodRing Ring = ClassifyChunk(Coord, FocusM);
                if (Ring == ELodRing::Outside)
                {
                    continue;
                }
                const float CenterX = static_cast<float>(X) * StTerrainLodChunkSizeM;
                const float CenterY = static_cast<float>(Y) * StTerrainLodChunkSizeM;
                if (FMath::Sqrt(CenterX * CenterX + CenterY * CenterY) > RadiusM)
                {
                    continue;
                }

                const FChunkParams Params = MakeLodParams(0, Coord, Ring);
                Stats.TotalVerts += (Params.Cells + 1) * (Params.Cells + 1);
                switch (Ring)
                {
                case ELodRing::Near:
                    ++Stats.NearChunks;
                    break;
                case ELodRing::Mid:
                    ++Stats.MidChunks;
                    break;
                default:
                    ++Stats.FarChunks;
                    break;
                }
                if (RingHasCollision(Ring))
                {
                    ++Stats.CollisionChunks;
                }
            }
        }
        return Stats;
    }
}
