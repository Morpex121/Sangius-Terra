#include "Terrain/StTerrainStyleMesh.h"

namespace StTerrain
{
    // Integer hash: deterministic per (Seed, Channel), no global state.
    static uint32 StTerrainStyleHash1(int32 Seed, int32 Channel)
    {
        uint32 H = static_cast<uint32>(Seed) * 374761393u;
        H ^= static_cast<uint32>(Channel) * 668265263u;
        H = (H ^ (H >> 13)) * 1274126177u;
        H ^= H >> 16;
        return H;
    }

    static float StTerrainStyleRand01(int32 Seed, int32 Channel)
    {
        return static_cast<float>(StTerrainStyleHash1(Seed, Channel) & 0x00FFFFFFu) / 16777216.0f;
    }

    static float StTerrainStyleRandRange(int32 Seed, int32 Channel, float Lo, float Hi)
    {
        return Lo + (Hi - Lo) * StTerrainStyleRand01(Seed, Channel);
    }

    static void StTerrainStyleTri(FStyleMesh& M, int32 A, int32 B, int32 C)
    {
        M.Tris.Add(A);
        M.Tris.Add(B);
        M.Tris.Add(C);
    }

    static int32 StTerrainStyleAddVert(FStyleMesh& M, float X, float Y, float Z,
        float Nx, float Ny, float Nz, float U, float V)
    {
        M.Verts.Add(FVector3f(X, Y, Z));
        M.Normals.Add(FVector3f(Nx, Ny, Nz));
        M.UV.Add(FVector2f(U, V));
        return M.Verts.Num() - 1;
    }

    // Low-poly ellipsoid with smoothed (radial) normals and spherical UV.
    // Poles + Lat-1 interior rings, Seg longitudes. Outward winding.
    static void StTerrainStyleAppendSphere(FStyleMesh& M, float Cx, float Cy, float Cz,
        float Rx, float Ry, float Rz, int32 Segments, int32 Bands)
    {
        const int32 Seg = FMath::Max(Segments, 3);
        const int32 Lat = FMath::Max(Bands, 2);

        const int32 Top = StTerrainStyleAddVert(M, Cx, Cy, Cz + Rz, 0.f, 0.f, 1.f, 0.5f, 1.f);

        TArray<int32> RingStart;
        RingStart.Reserve(Lat - 1);
        for (int32 I = 1; I < Lat; ++I)
        {
            const float Theta = PI * static_cast<float>(I) / static_cast<float>(Lat);
            const float SinT = FMath::Sin(Theta);
            const float CosT = FMath::Cos(Theta);
            const float V = 1.0f - static_cast<float>(I) / static_cast<float>(Lat);
            RingStart.Add(M.Verts.Num());
            for (int32 J = 0; J < Seg; ++J)
            {
                const float Phi = 2.0f * PI * static_cast<float>(J) / static_cast<float>(Seg);
                const float Dx = SinT * FMath::Cos(Phi);
                const float Dy = SinT * FMath::Sin(Phi);
                StTerrainStyleAddVert(M, Cx + Dx * Rx, Cy + Dy * Ry, Cz + CosT * Rz,
                    static_cast<float>(Dx), Dy, CosT,
                    static_cast<float>(J) / static_cast<float>(Seg), V);
            }
        }

        const int32 Bottom = StTerrainStyleAddVert(M, Cx, Cy, Cz - Rz, 0.f, 0.f, -1.f, 0.5f, 0.f);

        for (int32 J = 0; J < Seg; ++J)
        {
            const int32 Jn = (J + 1) % Seg;
            StTerrainStyleTri(M, Top, RingStart[0] + J, RingStart[0] + Jn);
        }
        for (int32 R = 0; R + 1 < RingStart.Num(); ++R)
        {
            const int32 RA = RingStart[R];
            const int32 RB = RingStart[R + 1];
            for (int32 J = 0; J < Seg; ++J)
            {
                const int32 Jn = (J + 1) % Seg;
                StTerrainStyleTri(M, RA + J, RB + Jn, RA + Jn);
                StTerrainStyleTri(M, RA + J, RB + J, RB + Jn);
            }
        }
        const int32 LastRing = RingStart.Last();
        for (int32 J = 0; J < Seg; ++J)
        {
            const int32 Jn = (J + 1) % Seg;
            StTerrainStyleTri(M, Bottom, LastRing + Jn, LastRing + J);
        }
    }

    // Truncated prism: R0 at Z=0, R1 at Z=H, N sides, optional caps.
    static void StTerrainStyleAppendPrism(FStyleMesh& M, float R0, float R1, float H,
        int32 Sides, bool bCaps)
    {
        const int32 N = FMath::Max(Sides, 3);
        const int32 Base = M.Verts.Num();
        for (int32 J = 0; J < N; ++J)
        {
            const float Phi = 2.0f * PI * static_cast<float>(J) / static_cast<float>(N);
            const float Dx = FMath::Cos(Phi);
            const float Dy = FMath::Sin(Phi);
            StTerrainStyleAddVert(M, R0 * Dx, R0 * Dy, 0.f, Dx, Dy, 0.f,
                static_cast<float>(J) / static_cast<float>(N), 0.f);
        }
        for (int32 J = 0; J < N; ++J)
        {
            const float Phi = 2.0f * PI * static_cast<float>(J) / static_cast<float>(N);
            const float Dx = FMath::Cos(Phi);
            const float Dy = FMath::Sin(Phi);
            StTerrainStyleAddVert(M, R1 * Dx, R1 * Dy, H, Dx, Dy, 0.f,
                static_cast<float>(J) / static_cast<float>(N), 1.f);
        }
        for (int32 J = 0; J < N; ++J)
        {
            const int32 Jn = (J + 1) % N;
            const int32 A = Base + J;
            const int32 B = Base + Jn;
            const int32 C = Base + N + Jn;
            const int32 D = Base + N + J;
            StTerrainStyleTri(M, A, B, C);
            StTerrainStyleTri(M, A, C, D);
        }
        if (bCaps)
        {
            const int32 CB = StTerrainStyleAddVert(M, 0.f, 0.f, 0.f, 0.f, 0.f, -1.f, 0.5f, 0.5f);
            const int32 CT = StTerrainStyleAddVert(M, 0.f, 0.f, H, 0.f, 0.f, 1.f, 0.5f, 0.5f);
            for (int32 J = 0; J < N; ++J)
            {
                const int32 Jn = (J + 1) % N;
                StTerrainStyleTri(M, CB, Base + Jn, Base + J);
                StTerrainStyleTri(M, CT, Base + N + J, Base + N + Jn);
            }
        }
    }

    FStyleMesh BuildStyleTree(int32 Seed, int32 Lod)
    {
        FStyleMesh Mesh;
        Lod = FMath::Clamp(Lod, 0, 2);
        const float H = StTerrainStyleRandRange(Seed, 0, 820.f, 1040.f);
        // M_TerraGrove uses UV.y bands for bark, crown light and distant cutout.
        if (Lod == 2)
        {
            for (int32 I = 0; I < 4; ++I)
            {
                const float U = (I == 1 || I == 2) ? 1.f : 0.f;
                const float V = I >= 2 ? 1.f : 0.f;
                StTerrainStyleAddVert(Mesh, (U - .5f) * .55f * H, 0.f, V * H,
                    0.f, -1.f, 0.f, U, 4.f + V);
            }
            StTerrainStyleTri(Mesh, 0, 1, 2);
            StTerrainStyleTri(Mesh, 0, 2, 3);
            return Mesh;
        }

        StTerrainStyleAppendPrism(Mesh, .037f * H, .012f * H, .79f * H, Lod ? 6 : 8, true);
        const int32 Count = Lod ? 4 : 7;
        for (int32 K = 0; K < Count; ++K)
        {
            const float A = K * 2.4f + StTerrainStyleRandRange(Seed, 20 + K, -.15f, .15f);
            const float T = static_cast<float>(K) / Count;
            const float Reach = (.157f - .063f * T) * H;
            const float X = Reach * FMath::Cos(A);
            const float Y = Reach * FMath::Sin(A);
            const float Z = (.54f + .31f * T) * H;
            if (!Lod)
            {
                const int32 First = Mesh.Verts.Num();
                StTerrainStyleAppendPrism(Mesh, .016f * H, .005f * H, .19f * H, 4, false);
                for (int32 I = First; I < Mesh.Verts.Num(); ++I)
                {
                    const float F = Mesh.UV[I].Y;
                    Mesh.Verts[I] += FVector3f(F * X, F * Y, Z - .19f * H);
                }
            }
            const float R = H * StTerrainStyleRandRange(Seed, 10 + K, .126f, .151f);
            const int32 First = Mesh.Verts.Num();
            StTerrainStyleAppendSphere(Mesh, X, Y, Z, R, R * .95f, R * .79f, Lod ? 5 : 6, Lod ? 2 : 3);
            for (int32 I = First; I < Mesh.Verts.Num(); ++I)
            {
                Mesh.UV[I].Y += 1.88f + .19f * T;
            }
        }
        const int32 First = Mesh.Verts.Num();
        StTerrainStyleAppendSphere(Mesh, -.018f * H, .01f * H, .85f * H,
            .174f * H, .16f * H, .15f * H, Lod ? 5 : 7, Lod ? 2 : 3);
        for (int32 I = First; I < Mesh.Verts.Num(); ++I)
        {
            Mesh.UV[I].Y += 2.08f;
        }
        return Mesh;
    }

    // One blade: two ribbon segments bending outward, tip collapsed to a point.
    // All normals point up (cel ground-cover look). 5 verts / 3 tris.
    static void StTerrainStyleAppendBlade(FStyleMesh& M, int32 Seed, int32 K, float Angle, float RootR)
    {
        const float H = StTerrainStyleRandRange(Seed, 200 + K, 34.0f, 50.0f);
        const float Bend = H * StTerrainStyleRandRange(Seed, 500 + K, 0.25f, 0.5f);
        const float HalfW = StTerrainStyleRandRange(Seed, 600 + K, 0.8f, 1.3f);

        const float RootX = RootR * FMath::Cos(Angle);
        const float RootY = RootR * FMath::Sin(Angle);
        const float DirX = FMath::Cos(Angle);
        const float DirY = FMath::Sin(Angle);
        const float PerpX = -DirY;
        const float PerpY = DirX;

        const float MidX = RootX + DirX * (0.25f * Bend);
        const float MidY = RootY + DirY * (0.25f * Bend);
        const float TipX = RootX + DirX * Bend;
        const float TipY = RootY + DirY * Bend;

        const float MidHalfW = 0.55f * HalfW;
        StTerrainStyleAddVert(M, RootX - PerpX * HalfW, RootY - PerpY * HalfW, 0.f,
            0.f, 0.f, 1.f, 0.f, 0.f);
        StTerrainStyleAddVert(M, RootX + PerpX * HalfW, RootY + PerpY * HalfW, 0.f,
            0.f, 0.f, 1.f, 1.f, 0.f);
        StTerrainStyleAddVert(M, MidX - PerpX * MidHalfW, MidY - PerpY * MidHalfW, 0.5f * H,
            0.f, 0.f, 1.f, 0.f, 0.5f);
        StTerrainStyleAddVert(M, MidX + PerpX * MidHalfW, MidY + PerpY * MidHalfW, 0.5f * H,
            0.f, 0.f, 1.f, 1.f, 0.5f);
        StTerrainStyleAddVert(M, TipX, TipY, H, 0.f, 0.f, 1.f, 0.5f, 1.f);

        const int32 Base = M.Verts.Num() - 5;
        StTerrainStyleTri(M, Base + 0, Base + 1, Base + 3);
        StTerrainStyleTri(M, Base + 0, Base + 3, Base + 2);
        StTerrainStyleTri(M, Base + 2, Base + 3, Base + 4);
    }

    FStyleMesh BuildStyleGrassClump(int32 Seed, int32 Lod)
    {
        FStyleMesh Mesh;
        Lod = FMath::Clamp(Lod, 0, 1);

        const int32 Blades = 5 + static_cast<int32>(StTerrainStyleHash1(Seed, 100) % 2u);
        float HMax = 0.0f;
        for (int32 K = 0; K < Blades; ++K)
        {
            HMax = FMath::Max(HMax, StTerrainStyleRandRange(Seed, 200 + K, 34.0f, 50.0f));
        }

        if (Lod == 1)
        {
            // Two crossed quads (8 verts). Quad A in XZ faces -Y, quad B in YZ faces +X.
            const float HalfW = StTerrainStyleRandRange(Seed, 700, 9.0f, 15.0f);
            StTerrainStyleAddVert(Mesh, -HalfW, 0.f, 0.f, 0.f, -1.f, 0.f, 0.f, 0.f);
            StTerrainStyleAddVert(Mesh, HalfW, 0.f, 0.f, 0.f, -1.f, 0.f, 1.f, 0.f);
            StTerrainStyleAddVert(Mesh, HalfW, 0.f, HMax, 0.f, -1.f, 0.f, 1.f, 1.f);
            StTerrainStyleAddVert(Mesh, -HalfW, 0.f, HMax, 0.f, -1.f, 0.f, 0.f, 1.f);
            StTerrainStyleAddVert(Mesh, 0.f, -HalfW, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f);
            StTerrainStyleAddVert(Mesh, 0.f, HalfW, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f);
            StTerrainStyleAddVert(Mesh, 0.f, HalfW, HMax, 1.f, 0.f, 0.f, 1.f, 1.f);
            StTerrainStyleAddVert(Mesh, 0.f, -HalfW, HMax, 1.f, 0.f, 0.f, 0.f, 1.f);
            StTerrainStyleTri(Mesh, 0, 1, 2);
            StTerrainStyleTri(Mesh, 0, 2, 3);
            StTerrainStyleTri(Mesh, 4, 5, 6);
            StTerrainStyleTri(Mesh, 4, 6, 7);
            return Mesh;
        }

        for (int32 K = 0; K < Blades; ++K)
        {
            const float Angle = 2.0f * PI * static_cast<float>(K) / static_cast<float>(Blades)
                + StTerrainStyleRandRange(Seed, 300 + K, -0.25f, 0.25f);
            const float RootR = StTerrainStyleRandRange(Seed, 400 + K, 0.0f, 3.5f);
            StTerrainStyleAppendBlade(Mesh, Seed, K, Angle, RootR);
        }
        return Mesh;
    }

    static void StTerrainStyleFeed(uint64& Hash, const void* Data, int32 NumBytes)
    {
        const uint8* Ptr = static_cast<const uint8*>(Data);
        for (int32 I = 0; I < NumBytes; ++I)
        {
            Hash ^= static_cast<uint64>(Ptr[I]);
            Hash *= 1099511628211ull;
        }
    }

    uint64 HashStyleMesh(const FStyleMesh& Mesh)
    {
        uint64 Hash = 1469598103934665603ull;
        const int32 Counts[4] = {
            Mesh.Verts.Num(), Mesh.Tris.Num(), Mesh.Normals.Num(), Mesh.UV.Num() };
        StTerrainStyleFeed(Hash, Counts, sizeof(Counts));
        for (const FVector3f& V : Mesh.Verts)
        {
            StTerrainStyleFeed(Hash, &V, sizeof(FVector3f));
        }
        for (const int32 T : Mesh.Tris)
        {
            StTerrainStyleFeed(Hash, &T, sizeof(int32));
        }
        for (const FVector3f& N : Mesh.Normals)
        {
            StTerrainStyleFeed(Hash, &N, sizeof(FVector3f));
        }
        for (const FVector2f& U : Mesh.UV)
        {
            StTerrainStyleFeed(Hash, &U, sizeof(FVector2f));
        }
        return Hash;
    }
}
