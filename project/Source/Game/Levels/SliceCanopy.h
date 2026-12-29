#pragma once
#include "Runes/SliceGeometry.h"

namespace SliceCanopy
{
// Fold fourteen exterior triangles into overhanging leaf tips on each
// intact eight-sided, six-ring canopy. The convex source stays immutable.
// Arbitrary SLICE caps have no ring topology and keep their own cut edges.
inline void FoldLeaves(const SliceGeometry::FConvexPoly& Source, TArray<FVector>& Positions,
    TArray<int32>& Indices, TArray<FVector>& Normals)
{
    if (Source.V.Num() != 50 || Source.I.Num() != 288 || Source.TriSlot.Contains(1)) { return; }
    const FVector Axis = (Positions.Last() - Positions[0]).GetSafeNormal();
    const FVector Center = (Positions.Last() + Positions[0]) * .5;
    const double HalfHeight = FVector::Dist(Positions.Last(), Center);
    double MinZ = Positions[0].Z, MaxZ = Positions[0].Z;
    for (const FVector& V : Positions) { MinZ = FMath::Min(MinZ, V.Z); MaxZ = FMath::Max(MaxZ, V.Z); }
    // Use the generator's meridians, so the pattern follows a falling branch.
    // TERRALAB-VISUAL-TREE-1: turn the 14 folds into larger asymmetric leaf
    // lobes (same 14 verts / 28 tris budget, never above the physical crown top)
    // so the silhouette reads as foliage groups, not smooth stones.
    for (int32 J = 0; J < 14; ++J)
    {
        const int32 Ring = J < 7 ? 1 : 3;
        const int32 Sector = (J * 5 + Ring) % 8;
        const int32 Offset = 3 * (8 + 16 * Ring + 2 * Sector);
        const int32 A = Indices[Offset], B = Indices[Offset+1], C = Indices[Offset+2];
        // Subdivide inside the face and displace along its outward normal.
        // Projected on the source plane all three children retain winding.
        const FVector Middle = (Positions[A] + Positions[B] + Positions[C]) / 3.;
        const FVector Out = ((Positions[C]-Positions[A]) ^ (Positions[B]-Positions[A])).GetSafeNormal();
        double Rnd = FMath::Fmod(FMath::Sin(J * 12.9898 + Center.X * .013 + Center.Y * .017 + Center.Z * .019) * 43758.5453, 1.0);
        if (Rnd < 0.) { Rnd = -Rnd; }
        const double Scale = .25 + .085 * ((J * 7 + 3) % 5) + .14 * Rnd;
        FVector Tangent = Axis.Cross(Out).GetSafeNormal();
        if (Tangent.IsNearlyZero()) { Tangent = FVector(1., 0., 0.); }
        const double Twist = (J % 2 ? 1. : -1.) * (.22 + .26 * Rnd);
        const double VertBias = ((J % 3) - 1) * .17 + (Out.Z > 0. ? -.10 : .06);
        FVector Dir = (Out + Tangent * Twist + Axis * VertBias).GetSafeNormal();
        FVector Displaced = Middle + Dir * (HalfHeight * Scale);
        Displaced.Z = FMath::Clamp(Displaced.Z, MinZ - 2., MaxZ);
        const int32 D = Positions.Add(Displaced);
        Normals.Add((Normals[A] + Normals[B] + Normals[C] + .80 * Axis + .35 * Out).GetSafeNormal());
        Indices[Offset+2] = D;
        Indices.Add(B); Indices.Add(C); Indices.Add(D);
        Indices.Add(C); Indices.Add(A); Indices.Add(D);
    }
}
}
