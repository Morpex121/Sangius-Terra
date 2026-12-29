#include "Terrain/StTerrainChunk.h"

#include "ProceduralMeshComponent.h"
#include "Terrain/StTerrainZoneHeight.h"

namespace StTerrain
{
    // Integer hash: deterministic per (X,Y,Seed), no global state.
    static uint32 StTerrainChunkHash2D(int32 X, int32 Y, int32 Seed)
    {
        uint32 H = static_cast<uint32>(Seed) * 374761393u;
        H ^= static_cast<uint32>(X) * 668265263u;
        H ^= static_cast<uint32>(Y) * 2246822519u;
        H = (H ^ (H >> 13)) * 1274126177u;
        H ^= H >> 16;
        return H;
    }

    // Corner value in [0,1) from the integer hash.
    static float StTerrainChunkCorner(int32 X, int32 Y, int32 Seed)
    {
        const uint32 H = StTerrainChunkHash2D(X, Y, Seed);
        return static_cast<float>(H & 0x00FFFFFFu) / 16777216.0f;
    }

    // Single octave of value noise: bilinear with smoothstep weights.
    static float StTerrainChunkValue(float Fx, float Fy, int32 Seed)
    {
        const int32 X0 = FMath::FloorToInt(Fx);
        const int32 Y0 = FMath::FloorToInt(Fy);
        const float Tx = Fx - static_cast<float>(X0);
        const float Ty = Fy - static_cast<float>(Y0);
        const float Sx = Tx * Tx * (3.0f - 2.0f * Tx);
        const float Sy = Ty * Ty * (3.0f - 2.0f * Ty);

        const float V00 = StTerrainChunkCorner(X0, Y0, Seed);
        const float V10 = StTerrainChunkCorner(X0 + 1, Y0, Seed);
        const float V01 = StTerrainChunkCorner(X0, Y0 + 1, Seed);
        const float V11 = StTerrainChunkCorner(X0 + 1, Y0 + 1, Seed);

        const float A = V00 + (V10 - V00) * Sx;
        const float B = V01 + (V11 - V01) * Sx;
        return A + (B - A) * Sy;
    }

    float HeightCm(int32 Seed, float WorldXCm, float WorldYCm)
    {
        // Octave 0 feature size ~50 m; each octave doubles frequency, halves weight.
        const float BaseWavelengthCm = 5000.0f;
        float Sum = 0.0f;
        float Weight = 1.0f;
        float Norm = 0.0f;
        float Freq = 1.0f / BaseWavelengthCm;
        for (int32 Octave = 0; Octave < 3; ++Octave)
        {
            const int32 OctaveSeed = Seed + Octave * 1013;
            Sum += Weight * StTerrainChunkValue(WorldXCm * Freq, WorldYCm * Freq, OctaveSeed);
            Norm += Weight;
            Weight *= 0.5f;
            Freq *= 2.0f;
        }
        const float N = (Norm > 0.0f) ? (Sum / Norm) : 0.0f; // [0,1]
        return N * 2.0f - 1.0f;                              // [-1,1]
    }

    // GEN-2g: surface Z in cm at a world point. Zone source when Params carries
    // one (metres at world XY -> cm); GEN-1 noise otherwise.
    static float StTerrainChunkSampleCm(const FChunkParams& Params, float WorldXCm, float WorldYCm)
    {
        if (Params.HeightCtx != nullptr)
        {
            return static_cast<float>(ZoneHeightM(*Params.HeightCtx,
                static_cast<double>(WorldXCm) * 0.01,
                static_cast<double>(WorldYCm) * 0.01) * 100.0);
        }
        return HeightCm(Params.Seed, WorldXCm, WorldYCm) * Params.AmplitudeCm;
    }

    FChunkMesh BuildChunkMesh(const FChunkParams& Params)
    {
        FChunkMesh Mesh;
        const int32 Cells = FMath::Max(Params.Cells, 1);
        const int32 Width = Cells + 1;
        const float CellSize = Params.CellSizeCm;

        const float OriginXCm = static_cast<float>(Params.Coord.X) * Cells * CellSize;
        const float OriginYCm = static_cast<float>(Params.Coord.Y) * Cells * CellSize;

        const int32 NumVerts = Width * Width;
        Mesh.Verts.Reserve(NumVerts);
        Mesh.Normals.Reserve(NumVerts);

        // Vertex order: iy outer, ix inner. Local X/Y, world-sampled Z.
        for (int32 Iy = 0; Iy < Width; ++Iy)
        {
            for (int32 Ix = 0; Ix < Width; ++Ix)
            {
                const float LocalX = static_cast<float>(Ix) * CellSize;
                const float LocalY = static_cast<float>(Iy) * CellSize;
                const float WorldX = OriginXCm + LocalX;
                const float WorldY = OriginYCm + LocalY;
                const float Z = StTerrainChunkSampleCm(Params, WorldX, WorldY);
                Mesh.Verts.Add(FVector(LocalX, LocalY, Z));

                // Normal from central differences of the height field.
                const float Hxr = StTerrainChunkSampleCm(Params, WorldX + CellSize, WorldY);
                const float Hxl = StTerrainChunkSampleCm(Params, WorldX - CellSize, WorldY);
                const float Hyr = StTerrainChunkSampleCm(Params, WorldX, WorldY + CellSize);
                const float Hyl = StTerrainChunkSampleCm(Params, WorldX, WorldY - CellSize);
                const float Dx = (Hxr - Hxl) / (2.0f * CellSize);
                const float Dy = (Hyr - Hyl) / (2.0f * CellSize);
                FVector Normal(-Dx, -Dy, 1.0f);
                Normal.Normalize();
                Mesh.Normals.Add(Normal);
            }
        }

        Mesh.Tris.Reserve(Cells * Cells * 6);
        for (int32 Iy = 0; Iy < Cells; ++Iy)
        {
            for (int32 Ix = 0; Ix < Cells; ++Ix)
            {
                const int32 A = Iy * Width + Ix;
                const int32 B = A + 1;
                const int32 C = A + Width;
                const int32 D = C + 1;
                Mesh.Tris.Add(A); Mesh.Tris.Add(C); Mesh.Tris.Add(B);
                Mesh.Tris.Add(B); Mesh.Tris.Add(C); Mesh.Tris.Add(D);
            }
        }

        return Mesh;
    }

    // Static byte-feed helper for FNV-1a (file prefix, no leak under unity).
    static void StTerrainChunkFeed(uint64& Hash, const void* Data, int32 NumBytes)
    {
        const uint8* Ptr = static_cast<const uint8*>(Data);
        for (int32 i = 0; i < NumBytes; ++i)
        {
            Hash ^= static_cast<uint64>(Ptr[i]);
            Hash *= 1099511628211ull;
        }
    }

    uint64 HashChunk(const FChunkMesh& Mesh)
    {
        uint64 Hash = 1469598103934665603ull;
        const int32 VertCount = Mesh.Verts.Num();
        const int32 TriCount = Mesh.Tris.Num();
        const int32 NormCount = Mesh.Normals.Num();
        StTerrainChunkFeed(Hash, &VertCount, sizeof(VertCount));
        StTerrainChunkFeed(Hash, &TriCount, sizeof(TriCount));
        StTerrainChunkFeed(Hash, &NormCount, sizeof(NormCount));
        for (const FVector& V : Mesh.Verts)
        {
            StTerrainChunkFeed(Hash, &V, sizeof(FVector));
        }
        for (const int32 T : Mesh.Tris)
        {
            StTerrainChunkFeed(Hash, &T, sizeof(int32));
        }
        for (const FVector& N : Mesh.Normals)
        {
            StTerrainChunkFeed(Hash, &N, sizeof(FVector));
        }
        return Hash;
    }

    TArray<FWaterVolumeDescriptor> BuildWaterDescriptors(
        const FChunkParams& Params, const FChunkMesh& Mesh, float SeaLevelCm)
    {
        TArray<FWaterVolumeDescriptor> Out;
        const int32 Cells = FMath::Max(Params.Cells, 1);
        const int32 Width = Cells + 1;
        const float CellSize = Params.CellSizeCm;
        const float OriginXCm = static_cast<float>(Params.Coord.X) * Cells * CellSize;
        const float OriginYCm = static_cast<float>(Params.Coord.Y) * Cells * CellSize;

        if (Mesh.Verts.Num() != Width * Width)
        {
            return Out;
        }

        // Cell center height = average of its four corner Z values.
        auto CellHeight = [&](int32 Ix, int32 Iy) -> float
        {
            const int32 A = Iy * Width + Ix;
            const int32 B = A + 1;
            const int32 C = A + Width;
            const int32 D = C + 1;
            return (Mesh.Verts[A].Z + Mesh.Verts[B].Z +
                    Mesh.Verts[C].Z + Mesh.Verts[D].Z) * 0.25f;
        };

        // Row-major scan: contiguous below-sea cells merge into an XY rectangle.
        for (int32 Iy = 0; Iy < Cells; ++Iy)
        {
            int32 RunStart = -1;
            for (int32 Ix = 0; Ix <= Cells; ++Ix)
            {
                const bool bBelow = (Ix < Cells) && (CellHeight(Ix, Iy) < SeaLevelCm);
                if (bBelow && RunStart < 0)
                {
                    RunStart = Ix;
                }
                else if (!bBelow && RunStart >= 0)
                {
                    const float X0 = OriginXCm + static_cast<float>(RunStart) * CellSize;
                    const float X1 = OriginXCm + static_cast<float>(Ix) * CellSize;
                    const float Y0 = OriginYCm + static_cast<float>(Iy) * CellSize;
                    const float Y1 = Y0 + CellSize;
                    FWaterVolumeDescriptor Desc;
                    Desc.BoundsCm = FBox2D(FVector2D(X0, Y0), FVector2D(X1, Y1));
                    Desc.SurfaceZCm = SeaLevelCm;
                    Out.Add(Desc);
                    RunStart = -1;
                }
            }
        }

        return Out;
    }

    void ApplyToProcMesh(UProceduralMeshComponent& ProcMesh, const FChunkMesh& Mesh)
    {
        // Order matters: collision config first, then the section creates collision.
        ProcMesh.bUseComplexAsSimpleCollision = true;
        ProcMesh.CreateMeshSection(
            /*SectionIndex*/ 0,
            Mesh.Verts,
            Mesh.Tris,
            Mesh.Normals,
            TArray<FVector2D>(),
            TArray<FColor>(),
            TArray<FProcMeshTangent>(),
            /*bCreateCollision*/ true);
    }
}
