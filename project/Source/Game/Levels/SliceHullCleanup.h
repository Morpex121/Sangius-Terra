#pragma once
#include "Runes/SliceGeometry.h"

namespace SliceContinuation
{
// Triangle clipping also intersects internal diagonals. On a convex body
// an actual corner belongs to at least three independent supporting planes.
// Rebuild each planar face from those corners without approximating its shape.
inline bool CompactClippedHull(SliceGeometry::FConvexPoly& Poly)
{
    if (!Poly.TriSlot.Contains(1) || Poly.V.Num() < 4) { return false; }
    struct FSupport
    {
        FVector Point;
        FVector Normal;
        uint8 Slot;
    };
    constexpr double Eps = 1.e-6; // cm
    TArray<FSupport> Faces;
    for (int32 I = 0; I + 2 < Poly.I.Num(); I += 3)
    {
        const FVector A = Poly.V[Poly.I[I]];
        FVector N = FVector::CrossProduct(Poly.V[Poly.I[I+1]] - A, Poly.V[Poly.I[I+2]] - A);
        if (!N.Normalize(1.e-12)) { continue; }
        bool bKnown = false;
        for (const FSupport& Face : Faces)
        {
            if (N.Equals(Face.Normal, 1.e-8) && FMath::Abs((A - Face.Point) | Face.Normal) < Eps)
            {
                bKnown = true;
                break;
            }
        }
        if (!bKnown)
        {
            Faces.Add(FSupport{A, N, Poly.TriSlot[I / 3]});
        }
    }

    SliceGeometry::FConvexPoly Out;
    for (const FVector& V : Poly.V)
    {
        FVector First = FVector::ZeroVector, Line = FVector::ZeroVector;
        bool bCorner = false;
        for (const FSupport& Face : Faces)
        {
            const double D = (V - Face.Point) | Face.Normal;
            if (D > Eps) { return false; }
            if (D < -Eps || bCorner) { continue; }
            if (First.IsZero()) { First = Face.Normal; }
            else if (Line.IsZero())
            {
                Line = (First ^ Face.Normal).GetSafeNormal(1.e-16);
            }
            else if (FMath::Abs(Line | Face.Normal) > 1.e-8) { bCorner = true; }
        }
        if (bCorner) { Out.V.Add(V); }
    }
    if (Out.V.Num() < 4 || Out.V.Num() == Poly.V.Num()) { return false; }

    for (const FSupport& Face : Faces)
    {
        TArray<int32> Ring;
        FVector Center = FVector::ZeroVector;
        for (int32 I = 0; I < Out.V.Num(); ++I)
        {
            if (FMath::Abs((Out.V[I] - Face.Point) | Face.Normal) < Eps)
            {
                Ring.Add(I);
                Center += Out.V[I];
            }
        }
        if (Ring.Num() < 3) { return false; }
        Center /= Ring.Num();
        const FVector U = (Out.V[Ring[0]] - Center).GetSafeNormal();
        const FVector V = Face.Normal ^ U;
        auto Angle = [&](int32 I)
        {
            const FVector Delta = Out.V[I] - Center;
            return FMath::Atan2(Delta | V, Delta | U);
        };
        Ring.Sort([&](int32 A, int32 B) { return Angle(A) < Angle(B); });
        for (int32 I = 2; I < Ring.Num(); ++I)
        {
            Out.I.Add(Ring[0]);
            Out.I.Add(Ring[I-1]);
            Out.I.Add(Ring[I]);
            Out.TriSlot.Add(Face.Slot);
        }
    }
    const double Original = SliceGeometry::Volume(Poly);
    if (Original <= 0. || !SliceGeometry::IsWatertight(Out) ||
        FMath::Abs(SliceGeometry::Volume(Out) - Original) > Original * 1.e-8 ||
        !SliceGeometry::Centroid(Out).Equals(SliceGeometry::Centroid(Poly), 1.e-5)) { return false; }
    Poly = MoveTemp(Out);
    return true;
}
}
