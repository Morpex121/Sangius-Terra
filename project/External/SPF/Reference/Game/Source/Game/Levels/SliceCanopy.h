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
    // Use the generator's meridians, so the pattern follows a falling branch.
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
        const double Scale = .075 + .027 * ((J * 7) % 5);
        const int32 D = Positions.Add(Middle + Out * (HalfHeight * Scale));
        Normals.Add((Normals[A] + Normals[B] + Normals[C] + .55 * Axis).GetSafeNormal());
        Indices[Offset+2] = D;
        Indices.Add(B); Indices.Add(C); Indices.Add(D);
        Indices.Add(C); Indices.Add(A); Indices.Add(D);
    }
}
}
