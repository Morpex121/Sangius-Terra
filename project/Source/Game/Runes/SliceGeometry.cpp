#include "SliceGeometry.h"
#include "Containers/StringConv.h"

namespace SliceGeometry
{
static const double SG_Eps = PlaneEpsCm;

static uint64 SG_HashBytes(uint64 H, const void* Data, int32 Num)
{
    const uint8* B = static_cast<const uint8*>(Data);
    for (int32 i = 0; i < Num; ++i)
    {
        H ^= B[i];
        H *= 0x100000001b3ULL;
    }
    return H;
}

static uint64 SG_HashInts(uint64 H, const int32* Vals, int32 Num)
{
    return SG_HashBytes(H, Vals, Num * sizeof(int32));
}

static int32 SG_AddVert(FConvexPoly& Poly, const FVector& Vert)
{
    for (int32 i = 0; i < Poly.V.Num(); ++i)
    {
        if (FVector::DistSquared(Poly.V[i], Vert) < SG_Eps * SG_Eps)
        {
            return i;
        }
    }
    Poly.V.Add(Vert);
    return Poly.V.Num() - 1;
}

static void SG_Basis(FVector N, FVector& U, FVector& W)
{
    const FVector Ref = (FMath::Abs(N.Z) < 0.9) ? FVector(0, 0, 1) : FVector(1, 0, 0);
    U = FVector::CrossProduct(Ref, N).GetSafeNormal();
    W = FVector::CrossProduct(N, U);
}

// Sutherland-Hodgman per triangle against half-space d<=Limit (Below) or d>=Limit.
// Crossing points at d==Limit go to CutPts. Outward winding preserved.
static void SG_ClipSide(const FConvexPoly& Src, FVector P, FVector N, double Limit,
    bool Below, FConvexPoly& Out, TArray<FVector>& CutPts)
{
    const int32 TriNum = Src.I.Num() / 3;
    for (int32 t = 0; t < TriNum; ++t)
    {
        FVector Pv[3];
        double D[3];
        for (int32 k = 0; k < 3; ++k)
        {
            Pv[k] = Src.V[Src.I[t * 3 + k]];
            D[k] = FVector::DotProduct(N, Pv[k] - P);
        }
        FVector Clip[8];
        int32 Num = 0;
        for (int32 k = 0; k < 3; ++k)
        {
            const int32 Kn = (k + 1) % 3;
            const bool InK = Below ? (D[k] <= Limit) : (D[k] >= Limit);
            const bool InN = Below ? (D[Kn] <= Limit) : (D[Kn] >= Limit);
            if (InK)
            {
                Clip[Num++] = Pv[k];
            }
            if (InK != InN)
            {
                const double Den = D[k] - D[Kn];
                if (FMath::Abs(Den) > 1e-12)
                {
                    const double T = (D[k] - Limit) / Den;
                    const FVector X = Pv[k] + T * (Pv[Kn] - Pv[k]);
                    Clip[Num++] = X;
                    CutPts.Add(X);
                }
            }
        }
        if (Num < 3)
        {
            continue;
        }
        const int32 I0 = SG_AddVert(Out, Clip[0]);
        for (int32 k = 1; k + 1 < Num; ++k)
        {
            const FVector E1 = Clip[k] - Clip[0];
            const FVector E2 = Clip[k + 1] - Clip[0];
            if (FVector::CrossProduct(E1, E2).SizeSquared() < 1e-12)
            {
                continue; // degenerate sliver
            }
            Out.I.Add(I0);
            Out.I.Add(SG_AddVert(Out, Clip[k]));
            Out.I.Add(SG_AddVert(Out, Clip[k + 1]));
            Out.TriSlot.Add(Src.TriSlot.IsValidIndex(t) ? Src.TriSlot[t] : 0);
        }
    }
}

// Dedup by Eps, angle sort in (u,w) with coordinate tie-break, fan triangulation.
static void SG_MakeCap(FConvexPoly& Poly, const TArray<FVector>& Pts,
    FVector N, bool Flip, TArray<FVector>* SortedOut = nullptr)
{
    TArray<FVector> Uniq;
    for (const FVector& V : Pts)
    {
        bool Found = false;
        for (const FVector& Q : Uniq)
        {
            if (FVector::DistSquared(Q, V) < SG_Eps * SG_Eps)
            {
                Found = true;
                break;
            }
        }
        if (!Found)
        {
            Uniq.Add(V);
        }
    }
    if (Uniq.Num() < 3)
    {
        return;
    }
    FVector U, W;
    SG_Basis(N, U, W);
    // Sort around the centroid of the section itself: the cut point P may lie outside a thin part's section,
    // and an angular sort around an exterior point does not give the boundary order (self-crossing fan).
    FVector LocalCenter = FVector::ZeroVector;
    for (const FVector& V : Uniq)
    {
        LocalCenter += V;
    }
    LocalCenter /= static_cast<double>(Uniq.Num());
    Uniq.Sort([&](const FVector& A, const FVector& B)
    {
        const FVector Da = A - LocalCenter, Db = B - LocalCenter;
        const double Aa = FMath::Atan2(FVector::DotProduct(Da, W), FVector::DotProduct(Da, U));
        const double Ab = FMath::Atan2(FVector::DotProduct(Db, W), FVector::DotProduct(Db, U));
        if (Aa != Ab) return Aa < Ab;
        if (A.X != B.X) return A.X < B.X;
        if (A.Y != B.Y) return A.Y < B.Y;
        return A.Z < B.Z;
    });
    if (SortedOut)
    {
        *SortedOut = Uniq;
    }
    TArray<int32> Idx;
    for (const FVector& V : Uniq)
    {
        Idx.Add(SG_AddVert(Poly, V)); // merge with side-wall cut verts -> watertight
    }
    for (int32 k = 1; k + 1 < Uniq.Num(); ++k)
    {
        Poly.I.Add(Idx[0]);
        Poly.I.Add(Idx[Flip ? k + 1 : k]);
        Poly.I.Add(Idx[Flip ? k : k + 1]);
        Poly.TriSlot.Add(1);
    }
}

bool ClipByPlane(const FConvexPoly& Src, FVector P, FVector N, float KerfCm,
    FConvexPoly& OutA, FConvexPoly& OutB, TArray<FVector>& OutCapPolygon)
{
    if (Src.I.Num() < 12 || Src.I.Num() % 3 != 0 || KerfCm < 0.f)
    {
        return false;
    }
    const double NLen = N.Size();
    if (NLen < 1e-9)
    {
        return false;
    }
    N /= NLen;
    const double Half = 0.5 * KerfCm;
    double MinD = TNumericLimits<double>::Max(), MaxD = TNumericLimits<double>::Lowest();
    for (const FVector& V : Src.V)
    {
        const double D = FVector::DotProduct(N, V - P);
        MinD = FMath::Min(MinD, D);
        MaxD = FMath::Max(MaxD, D);
    }
    if (MaxD <= -Half || MinD >= Half)
    {
        return false; // plane misses the body
    }
    TArray<FVector> PtsA, PtsB, PtsMid;
    FConvexPoly A, B, Mid;
    SG_ClipSide(Src, P, N, -Half, true, A, PtsA);
    SG_ClipSide(Src, P, N, Half, false, B, PtsB);
    SG_ClipSide(Src, P, N, 0.0, true, Mid, PtsMid);
    // Graze fallback: a side thinner than 0.1% of the source is not a cut. The part goes whole to the
    // dominant side (A untouched, B empty) with no cap and no kerf. Same rule for cubes and curved parts.
    const double VSrc = Volume(Src);
    const double VA = Volume(A), VB = Volume(B);
    const bool bThinA = A.I.Num() < 12 || (VSrc > 0.0 && FMath::Abs(VA) / VSrc < 1.e-3);
    const bool bThinB = B.I.Num() < 12 || (VSrc > 0.0 && FMath::Abs(VB) / VSrc < 1.e-3);
    if (bThinA || bThinB)
    {
        OutA = Src;
        OutB = FConvexPoly();
        OutCapPolygon.Reset();
        if (bThinB && !bThinA)
        {
            OutB = Src;
            OutA = FConvexPoly();
        }
        return true;
    }
    SG_MakeCap(A, PtsA, N, false); // outward +N
    SG_MakeCap(B, PtsB, N, true);  // outward -N
    SG_MakeCap(Mid, PtsMid, N, false, &OutCapPolygon);
    // Invariants: a clip never adds volume; a zero side has no cap.
    const double VAF = Volume(A), VBF = Volume(B);
    const double TolV = 1.e-6 * FMath::Max(VSrc, 1.0);
    if (VAF > VSrc + TolV || VBF > VSrc + TolV)
    {
        UE_LOG(LogTemp, Error, TEXT("SliceGeometry::ClipByPlane invariant: subset exceeds whole V_src=%.6f V_A=%.6f V_B=%.6f"),
            VSrc, VAF, VBF);
        return false;
    }
    OutA = MoveTemp(A);
    OutB = MoveTemp(B);
    return true;
}
double Volume(const FConvexPoly& Poly)
{
    double Sum = 0.0;
    for (int32 i = 0; i + 2 < Poly.I.Num(); i += 3)
    {
        const FVector& V0 = Poly.V[Poly.I[i]];
        const FVector& V1 = Poly.V[Poly.I[i + 1]];
        const FVector& V2 = Poly.V[Poly.I[i + 2]];
        Sum += FVector::DotProduct(V0, FVector::CrossProduct(V1, V2)) / 6.0;
    }
    return Sum;
}

FVector Centroid(const FConvexPoly& Poly)
{
    double Vol = 0.0;
    FVector Acc = FVector::ZeroVector;
    for (int32 i = 0; i + 2 < Poly.I.Num(); i += 3)
    {
        const FVector& V0 = Poly.V[Poly.I[i]];
        const FVector& V1 = Poly.V[Poly.I[i + 1]];
        const FVector& V2 = Poly.V[Poly.I[i + 2]];
        const double Vt = FVector::DotProduct(V0, FVector::CrossProduct(V1, V2)) / 6.0;
        Vol += Vt;
        Acc += ((V0 + V1 + V2) / 4.0) * Vt;
    }
    return (FMath::Abs(Vol) > 1e-12) ? FVector(Acc / Vol) : FVector::ZeroVector;
}

double SurfaceArea(const FConvexPoly& Poly)
{
    double Sum = 0.0;
    for (int32 i = 0; i + 2 < Poly.I.Num(); i += 3)
    {
        const FVector& V0 = Poly.V[Poly.I[i]];
        Sum += FVector::CrossProduct(Poly.V[Poly.I[i + 1]] - V0,
            Poly.V[Poly.I[i + 2]] - V0).Size() * 0.5;
    }
    return Sum;
}

double ProjectedArea(const FConvexPoly& Poly, FVector N)
{
    N = N.GetSafeNormal();
    double Sum = 0.0;
    for (int32 i = 0; i + 2 < Poly.I.Num(); i += 3)
    {
        const FVector& V0 = Poly.V[Poly.I[i]];
        const FVector Cr = FVector::CrossProduct(Poly.V[Poly.I[i + 1]] - V0,
            Poly.V[Poly.I[i + 2]] - V0);
        const double Area = Cr.Size() * 0.5;
        if (Area > 0.0)
        {
            Sum += FMath::Max(0.0, FVector::DotProduct(Cr / (2.0 * Area), N)) * Area;
        }
    }
    return Sum;
}

bool IsWatertight(const FConvexPoly& Poly)
{
    if (Poly.I.Num() < 12 || Poly.I.Num() % 3 != 0)
    {
        return false;
    }
    TMap<uint64, int32> Edges;
    for (int32 i = 0; i < Poly.I.Num(); i += 3)
    {
        for (int32 k = 0; k < 3; ++k)
        {
            const int32 A = Poly.I[i + k], B = Poly.I[i + (k + 1) % 3];
            if (!Poly.V.IsValidIndex(A) || !Poly.V.IsValidIndex(B) || A == B)
            {
                return false;
            }
            const uint64 Key = (static_cast<uint64>(FMath::Min(A, B)) << 32)
                | static_cast<uint32>(FMath::Max(A, B));
            ++Edges.FindOrAdd(Key);
        }
    }
    for (const auto& Pair : Edges)
    {
        if (Pair.Value != 2)
        {
            return false;
        }
    }
    return true;
}

int32 MakeSeed(FName MaterialId, FVector P, FVector N, float R, int32 CutIndex)
{
    uint64 H = 0xcbf29ce484222325ULL;
    const FString Id = MaterialId.ToString();
    const FTCHARToUTF8 Utf8(*Id);
    H = SG_HashBytes(H, Utf8.Get(), Utf8.Length());
    N = N.GetSafeNormal();
    const int32 Vals[11] = {
        FMath::RoundToInt(P.X), FMath::RoundToInt(P.Y), FMath::RoundToInt(P.Z),
        FMath::RoundToInt(N.X * 64.0), FMath::RoundToInt(N.Y * 64.0), FMath::RoundToInt(N.Z * 64.0),
        FMath::RoundToInt(R * 10.f), CutIndex, 0, 0, 0 };
    H = SG_HashInts(H, Vals, 8);
    H ^= H >> 33;
    H *= 0xff51afd7ed558ccdULL;
    H ^= H >> 33;
    return static_cast<int32>(H & 0x7fffffff);
}

float CellSizeCm(float R)
{
    return FMath::Clamp(8.f / (1.f + 0.15f * FMath::Sqrt(FMath::Max(R, 0.f))), 2.f, 12.f);
}

static bool SG_PointInPoly(double X, double Y, const TArray<FVector2D>& Poly)
{
    bool Inside = false;
    const int32 Num = Poly.Num();
    for (int32 i = 0, j = Num - 1; i < Num; j = i++)
    {
        const FVector2D& A = Poly[i];
        const FVector2D& B = Poly[j];
        if ((A.Y > Y) != (B.Y > Y)
            && X < (B.X - A.X) * (Y - A.Y) / (B.Y - A.Y) + A.X)
        {
            Inside = !Inside;
        }
    }
    return Inside;
}

TArray<FCapCell> RasterizeCap(const TArray<FVector>& CapPolygon, FVector P, FVector N,
    float s, int32 Seed, const TArray<FCompositionEntry>& Comp, int32 MaxCells)
{
    TArray<FCapCell> Out;
    if (CapPolygon.Num() < 3 || s <= 0.f || Comp.Num() == 0)
    {
        return Out;
    }
    N = N.GetSafeNormal();
    FVector U, W;
    SG_Basis(N, U, W);
    TArray<FVector2D> Poly2;
    double MinA = TNumericLimits<double>::Max(), MaxA = TNumericLimits<double>::Lowest();
    double MinB = MinA, MaxB = MaxA;
    for (const FVector& V : CapPolygon)
    {
        const FVector D = V - P;
        const FVector2D Q(FVector::DotProduct(D, U), FVector::DotProduct(D, W));
        Poly2.Add(Q);
        MinA = FMath::Min(MinA, Q.X); MaxA = FMath::Max(MaxA, Q.X);
        MinB = FMath::Min(MinB, Q.Y); MaxB = FMath::Max(MaxB, Q.Y);
    }
    // Anchor = projection of WORLD origin: shifting the cut shifts the pattern.
    const double A0 = FVector::DotProduct(-P, U);
    const double B0 = FVector::DotProduct(-P, W);
    TArray<FCompositionEntry> Norm = Comp;
    NormalizeComposition(Norm);
    double Step = s;
    for (int32 Attempt = 0; Attempt < 16; ++Attempt)
    {
        Out.Reset();
        const int32 IMin = FMath::FloorToInt((MinA - A0) / Step) - 1;
        const int32 IMax = FMath::CeilToInt((MaxA - A0) / Step) + 1;
        const int32 JMin = FMath::FloorToInt((MinB - B0) / Step) - 1;
        const int32 JMax = FMath::CeilToInt((MaxB - B0) / Step) + 1;
        for (int32 i = IMin; i <= IMax; ++i)
        {
            for (int32 j = JMin; j <= JMax; ++j)
            {
                const double Cx = A0 + (i + 0.5) * Step;
                const double Cy = B0 + (j + 0.5) * Step;
                if (!SG_PointInPoly(Cx, Cy, Poly2))
                {
                    continue;
                }
                const int32 CellVals[3] = { Seed, i, j };
                uint64 H = SG_HashInts(0xcbf29ce484222325ULL, CellVals, 3);
                H ^= H >> 33;
                const double X = static_cast<double>(H % 1000000ULL) / 1e6;
                double Cum = 0.0;
                int32 Pick = Norm.Num() - 1;
                for (int32 e = 0; e < Norm.Num(); ++e)
                {
                    Cum += Norm[e].Fraction;
                    if (X < Cum)
                    {
                        Pick = e;
                        break;
                    }
                }
                FCapCell Cell;
                Cell.Cell = FIntPoint(i, j);
                Cell.EntryIndex = Pick;
                Out.Add(Cell);
            }
        }
        if (Out.Num() <= MaxCells)
        {
            return Out;
        }
        Step *= 2.0;
    }
    return Out;
}

TArray<FCapRect> GreedyMerge(const TArray<FCapCell>& Cells)
{
    TArray<FCapCell> Sorted = Cells;
    Sorted.Sort([](const FCapCell& A, const FCapCell& B)
    {
        if (A.Cell.Y != B.Cell.Y) return A.Cell.Y < B.Cell.Y;
        return A.Cell.X < B.Cell.X;
    });
    TMap<FIntPoint, int32> Grid;
    for (const FCapCell& C : Sorted)
    {
        Grid.Add(C.Cell, C.EntryIndex);
    }
    TSet<FIntPoint> Used;
    TArray<FCapRect> Out;
    for (const FCapCell& C : Sorted)
    {
        if (Used.Contains(C.Cell))
        {
            continue;
        }
        int32 Width = 1;
        while (true)
        {
            const FIntPoint Next(C.Cell.X + Width, C.Cell.Y);
            const int32* E = Grid.Find(Next);
            if (!E || *E != C.EntryIndex || Used.Contains(Next))
            {
                break;
            }
            ++Width;
        }
        int32 Height = 1;
        while (true)
        {
            bool RowOk = true;
            for (int32 dx = 0; dx < Width; ++dx)
            {
                const FIntPoint Next(C.Cell.X + dx, C.Cell.Y + Height);
                const int32* E = Grid.Find(Next);
                if (!E || *E != C.EntryIndex || Used.Contains(Next))
                {
                    RowOk = false;
                    break;
                }
            }
            if (!RowOk)
            {
                break;
            }
            ++Height;
        }
        for (int32 dy = 0; dy < Height; ++dy)
        {
            for (int32 dx = 0; dx < Width; ++dx)
            {
                Used.Add(FIntPoint(C.Cell.X + dx, C.Cell.Y + dy));
            }
        }
        FCapRect R;
        R.Min = C.Cell;
        R.Max = FIntPoint(C.Cell.X + Width - 1, C.Cell.Y + Height - 1);
        R.EntryIndex = C.EntryIndex;
        Out.Add(R);
    }
    return Out;
}

int32 KerfChipCount(double CutAreaCm2, float s)
{
    if (CutAreaCm2 <= 0.0 || s <= 0.f)
    {
        return 1;
    }
    const double L = FMath::Sqrt(CutAreaCm2);
    return FMath::Clamp(FMath::RoundToInt(L / (2.0 * s)), 1, 8);
}

void NormalizeComposition(TArray<FCompositionEntry>& Comp)
{
    if (Comp.Num() > 4)
    {
        Comp.SetNum(4);
    }
    double Sum = 0.0;
    for (FCompositionEntry& E : Comp)
    {
        E.Fraction = FMath::Max(E.Fraction, 0.f);
        Sum += E.Fraction;
    }
    if (Sum <= 0.0)
    {
        for (FCompositionEntry& E : Comp)
        {
            E.Fraction = 1.f / Comp.Num();
        }
        return;
    }
    for (FCompositionEntry& E : Comp)
    {
        E.Fraction = static_cast<float>(E.Fraction / Sum);
    }
}

double EffRho(const TArray<FCompositionEntry>& Comp)
{
    double Sum = 0.0;
    for (const FCompositionEntry& E : Comp)
    {
        Sum += E.Fraction * E.Rho;
    }
    return Sum;
}

double EffCp(const TArray<FCompositionEntry>& Comp)
{
    double Sum = 0.0;
    for (const FCompositionEntry& E : Comp)
    {
        Sum += E.Fraction * E.Cp;
    }
    return Sum;
}
}