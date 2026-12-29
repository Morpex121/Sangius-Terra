#include "Runes/SliceField.h"

namespace SliceField
{
static uint32 SliceFieldHash3(int32 X, int32 Y, int32 Z, int32 Seed)
{
    uint32 H = static_cast<uint32>(Seed) * 0x9E3779B9u;
    H ^= static_cast<uint32>(X) + 0x9E3779B9u + (H << 6) + (H >> 2);
    H ^= static_cast<uint32>(Y) + 0x9E3779B9u + (H << 6) + (H >> 2);
    H ^= static_cast<uint32>(Z) + 0x9E3779B9u + (H << 6) + (H >> 2);
    H ^= H >> 16; H *= 0x85EBCA6Bu;
    H ^= H >> 13; H *= 0xC2B2AE35u;
    H ^= H >> 16;
    return H;
}

static bool SliceFieldInside(const SliceGeometry::FConvexPoly& Poly, FVector X)
{
    const FVector D(0.57735, 0.51371, 0.63592);
    int32 Hits = 0;
    for (int32 t = 0; t + 2 < Poly.I.Num(); t += 3)
    {
        const FVector& A = Poly.V[Poly.I[t]];
        const FVector& B = Poly.V[Poly.I[t + 1]];
        const FVector& C = Poly.V[Poly.I[t + 2]];
        const FVector E1 = B - A, E2 = C - A;
        const FVector Pv = FVector::CrossProduct(D, E2);
        const double Det = FVector::DotProduct(E1, Pv);
        if (FMath::Abs(Det) < 1e-12)
        {
            continue;
        }
        const double Inv = 1.0 / Det;
        const FVector Tv = X - A;
        const double U = FVector::DotProduct(Tv, Pv) * Inv;
        if (U < 0.0 || U > 1.0)
        {
            continue;
        }
        const FVector Qv = FVector::CrossProduct(Tv, E1);
        const double Vv = FVector::DotProduct(D, Qv) * Inv;
        if (Vv < 0.0 || U + Vv > 1.0)
        {
            continue;
        }
        if (FVector::DotProduct(E2, Qv) * Inv > 1e-6)
        {
            ++Hits;
        }
    }
    return (Hits & 1) != 0;
}

static double SliceFieldDistToTri(FVector P, FVector A, FVector B, FVector C)
{
    const FVector AB = B - A, AC = C - A, AP = P - A;
    const double D1 = FVector::DotProduct(AB, AP), D2 = FVector::DotProduct(AC, AP);
    if (D1 <= 0.0 && D2 <= 0.0) { return (P - A).Size(); }
    const FVector BP = P - B;
    const double D3 = FVector::DotProduct(AB, BP), D4 = FVector::DotProduct(AC, BP);
    if (D3 >= 0.0 && D4 <= D3) { return (P - B).Size(); }
    const double VC = D1 * D4 - D3 * D2;
    if (VC <= 0.0 && D1 >= 0.0 && D3 <= 0.0)
    {
        return (P - (A + AB * (D1 / (D1 - D3)))).Size();
    }
    const FVector CP = P - C;
    const double D5 = FVector::DotProduct(AB, CP), D6 = FVector::DotProduct(AC, CP);
    if (D6 >= 0.0 && D5 <= D6) { return (P - C).Size(); }
    const double VB = D5 * D2 - D1 * D6;
    if (VB <= 0.0 && D2 >= 0.0 && D6 <= 0.0)
    {
        return (P - (A + AC * (D2 / (D2 - D6)))).Size();
    }
    const double VA = D3 * D6 - D5 * D4;
    if (VA <= 0.0 && (D4 - D3) >= 0.0 && (D5 - D6) >= 0.0)
    {
        const double W = (D4 - D3) / ((D4 - D3) + (D5 - D6));
        return (P - (B + (C - B) * W)).Size();
    }
    const double Denom = 1.0 / (VA + VB + VC);
    return (P - (A + AB * (VB * Denom) + AC * (VC * Denom))).Size();
}

int32 SampleField(const FMaterialField& Field, FVector LocalPos,
    const SliceGeometry::FConvexPoly* Poly)
{
    const int32 Num = Field.Entries.Num();
    if (Num <= 1)
    {
        return 0;
    }
    static const FName WoodName(TEXT("Wood"));
    static const FName SoilName(TEXT("Soil"));
    static const FName MetalName(TEXT("Metal"));
    static const FName StoneName(TEXT("Stone"));
    const float Scale = FMath::Max(Field.ScaleCm, 0.01f);
    if (Field.Family == WoodName)
    {
        const FVector D = LocalPos - Field.Origin;
        const FVector A = Field.Axis.GetSafeNormal();
        const double R = (D - A * FVector::DotProduct(D, A)).Size();
        const int32 Ring = FMath::FloorToInt(R / Scale);
        return Ring % 2; // 0 = early wood, 1 = late wood
    }
    if (Field.Family == SoilName)
    {
        const double D = Field.Origin.Z - LocalPos.Z;
        return FMath::Clamp(FMath::FloorToInt(D / Scale), 0, Num - 1);
    }
    if (Field.Family == MetalName)
    {
        if (!Poly)
        {
            return Num - 1;
        }
        double Best = TNumericLimits<double>::Max();
        for (int32 t = 0; t + 2 < Poly->I.Num(); t += 3)
        {
            Best = FMath::Min(Best, SliceFieldDistToTri(LocalPos,
                Poly->V[Poly->I[t]], Poly->V[Poly->I[t + 1]], Poly->V[Poly->I[t + 2]]));
        }
        return Best < Field.SkinCm ? 0 : FMath::Min(1, Num - 1);
    }
    if (Field.Family == StoneName)
    {
        const uint32 H = SliceFieldHash3(
            FMath::FloorToInt(LocalPos.X / Scale),
            FMath::FloorToInt(LocalPos.Y / Scale),
            FMath::FloorToInt(LocalPos.Z / Scale), Field.Seed);
        const double U = static_cast<double>(H & 0xFFFFFFu) / 16777216.0;
        double Sum = 0.0;
        for (const SliceGeometry::FCompositionEntry& E : Field.Entries)
        {
            Sum += FMath::Max(E.Fraction, 0.f);
        }
        if (Sum <= 0.0)
        {
            return 0;
        }
        double Acc = 0.0;
        for (int32 j = 0; j < Num; ++j)
        {
            Acc += FMath::Max(Field.Entries[j].Fraction, 0.f) / Sum;
            if (U < Acc)
            {
                return j;
            }
        }
        return Num - 1;
    }
    return 0;
}

struct SliceFieldLattice
{
    int32 N = 0;
    int32 Nj[4] = { 0, 0, 0, 0 };
    FVector SumX = FVector::ZeroVector;
    FVector SumRhoX = FVector::ZeroVector;
    double SumRho = 0.0;
    FVector SumRhoSq = FVector::ZeroVector; // rho * (x^2, y^2, z^2)
};

static SliceFieldLattice SliceFieldSampleLattice(const SliceGeometry::FConvexPoly& Poly,
    const FMaterialField& Field, int32 CellsPerAxis)
{
    SliceFieldLattice L;
    const FBox Bounds(Poly.V);
    const FVector Ext = Bounds.GetSize();
    const double Lmax = FMath::Max3(Ext.X, Ext.Y, Ext.Z);
    if (Lmax <= 0.0)
    {
        return L;
    }
    const double s = Lmax / CellsPerAxis;
    const int32 Nx = FMath::Max(1, FMath::CeilToInt(Ext.X / s));
    const int32 Ny = FMath::Max(1, FMath::CeilToInt(Ext.Y / s));
    const int32 Nz = FMath::Max(1, FMath::CeilToInt(Ext.Z / s));
    // Exact per-axis tiling: a cubic step overshoots thin extents (kerf slab),
    // leaving every center outside the body.
    const FVector Spacing(Ext.X / Nx, Ext.Y / Ny, Ext.Z / Nz);
    for (int32 i = 0; i < Nx; ++i)
    {
        for (int32 j = 0; j < Ny; ++j)
        {
            for (int32 k = 0; k < Nz; ++k)
            {
                const FVector X = Bounds.Min + FVector((i + 0.5) * Spacing.X, (j + 0.5) * Spacing.Y, (k + 0.5) * Spacing.Z);
                if (!SliceFieldInside(Poly, X))
                {
                    continue;
                }
                const int32 e = FMath::Clamp(SampleField(Field, X, &Poly), 0, 3);
                const double Rho = Field.Entries.IsValidIndex(e) ? Field.Entries[e].Rho : 0.0;
                ++L.N;
                ++L.Nj[e];
                L.SumX += X;
                L.SumRhoX += Rho * X;
                L.SumRho += Rho;
                L.SumRhoSq += Rho * FVector(X.X * X.X, X.Y * X.Y, X.Z * X.Z);
            }
        }
    }
    return L;
}

static SliceGeometry::FConvexPoly SliceFieldClipKeepMinus(
    const SliceGeometry::FConvexPoly& Poly, FVector P, FVector N)
{
    if (Poly.V.Num() < 4 || Poly.I.Num() < 12 || SliceGeometry::Volume(Poly) <= 0.0)
    {
        return SliceGeometry::FConvexPoly();
    }
    N = N.GetSafeNormal();
    if (N.IsNearlyZero())
    {
        return Poly;
    }
    // Project Poly's centroid onto the plane so ClipByPlane's cap-fan center
    // lies inside the cap polygon even when P is on a corner or outside Poly.
    const FVector C = SliceGeometry::Centroid(Poly);
    const FVector POnPlane = C - N * FVector::DotProduct(C - P, N);
    SliceGeometry::FConvexPoly A, B;
    TArray<FVector> Cap;
    if (!SliceGeometry::ClipByPlane(Poly, POnPlane, N, 0.f, A, B, Cap))
    {
        return FVector::DotProduct(C - POnPlane, N) <= 0.0
            ? Poly : SliceGeometry::FConvexPoly();
    }
    const SliceGeometry::FConvexPoly* Pieces[2] = { &A, &B };
    for (const SliceGeometry::FConvexPoly* Piece : Pieces)
    {
        if (SliceGeometry::Volume(*Piece) > 0.0
            && FVector::DotProduct(SliceGeometry::Centroid(*Piece) - POnPlane, N) <= 0.0)
        {
            return *Piece;
        }
    }
    return SliceGeometry::FConvexPoly();
}

static FVector SliceFieldUniformInertia(const SliceGeometry::FConvexPoly& Poly,
    double V, double MassKg, double RhoEff, FVector CMass, int32& OutSamples)
{
    const FBox Bounds(Poly.V);
    const FVector Ext = Bounds.GetSize();
    const double Lmax = FMath::Max3(Ext.X, Ext.Y, Ext.Z);
    if (Lmax <= 0.0)
    {
        OutSamples = 0;
        return FVector::ZeroVector;
    }
    const double s = Lmax / 16.0;
    const int32 Nx = FMath::Max(1, FMath::CeilToInt(Ext.X / s));
    const int32 Ny = FMath::Max(1, FMath::CeilToInt(Ext.Y / s));
    const int32 Nz = FMath::Max(1, FMath::CeilToInt(Ext.Z / s));
    const FVector Spacing(Ext.X / Nx, Ext.Y / Ny, Ext.Z / Nz);
    int32 N = 0;
    FVector SumRhoSq = FVector::ZeroVector;
    for (int32 i = 0; i < Nx; ++i)
    {
        for (int32 j = 0; j < Ny; ++j)
        {
            for (int32 k = 0; k < Nz; ++k)
            {
                const FVector X = Bounds.Min + FVector((i + 0.5) * Spacing.X, (j + 0.5) * Spacing.Y, (k + 0.5) * Spacing.Z);
                if (!SliceFieldInside(Poly, X))
                {
                    continue;
                }
                ++N;
                SumRhoSq += RhoEff * FVector(X.X * X.X, X.Y * X.Y, X.Z * X.Z);
            }
        }
    }
    OutSamples = N;
    if (N <= 0)
    {
        return FVector::ZeroVector;
    }
    const double Vk = V / N * 1.e-6; // cm^3 -> m^3, inertia in kg*cm^2
    const FVector Inertia(
        Vk * (SumRhoSq.Y + SumRhoSq.Z) - MassKg * (CMass.Y * CMass.Y + CMass.Z * CMass.Z),
        Vk * (SumRhoSq.X + SumRhoSq.Z) - MassKg * (CMass.X * CMass.X + CMass.Z * CMass.Z),
        Vk * (SumRhoSq.X + SumRhoSq.Y) - MassKg * (CMass.X * CMass.X + CMass.Y * CMass.Y));
    return Inertia.ComponentMax(FVector::ZeroVector);
}

bool ComputeMassProps(const SliceGeometry::FConvexPoly& Poly, const FMaterialField& Field,
    FMassProps& Out)
{
    Out = FMassProps();
    const double V = SliceGeometry::Volume(Poly);
    if (V <= 0.0 || Field.Entries.Num() == 0)
    {
        return false;
    }
    Out.VolumeCm3 = V;
    Out.CGeo = SliceGeometry::Centroid(Poly);
    const double A = SliceGeometry::SurfaceArea(Poly);
    Out.LCharCm = A > 0.0 ? V / A : 0.0;
    const int32 Num = FMath::Min(Field.Entries.Num(), 4);

    if (Num == 1)
    {
        // Uniform fast path: DeltaC is EXACTLY zero, rebase invariant intact.
        const SliceGeometry::FCompositionEntry& E = Field.Entries[0];
        Out.RhoEff = E.Rho;
        Out.MassKg = E.Rho * V * 1.e-6;
        Out.CpEff = E.Cp;
        Out.LEff = E.L;
        Out.CMass = Out.CGeo;
        Out.DeltaC = FVector::ZeroVector;
        Out.VolumeFractions.Add(1.0);
        Out.MassFractions.Add(1.0);
        Out.bConverged = true;
        Out.InertiaDiag = SliceFieldUniformInertia(Poly, V, Out.MassKg, Out.RhoEff, Out.CMass, Out.SampleCells);
        return true;
    }

    TArray<double> EntryVol;
    TArray<FVector> EntryM1;
    EntryVol.Init(0.0, Num);
    EntryM1.Init(FVector::ZeroVector, Num);

    static const FName WoodName(TEXT("Wood"));
    static const FName SoilName(TEXT("Soil"));
    static const FName MetalName(TEXT("Metal"));
    const double Scale = FMath::Max(static_cast<double>(Field.ScaleCm), 0.01);

    if (Field.Family == WoodName)
    {
        FVector Axis = Field.Axis.GetSafeNormal();
        if (Axis.IsNearlyZero())
        {
            Axis = FVector::UpVector;
        }
        FVector T, B;
        CapBasis(Axis, T, B);
        constexpr int32 Sides = 32;
        const double EqualAreaScale = FMath::Sqrt(UE_PI / (Sides * FMath::Tan(UE_PI / Sides)));
        TArray<FVector> Normals;
        Normals.Reserve(Sides);
        for (int32 i = 0; i < Sides; ++i)
        {
            // Non-zero phase offset avoids coplanar/vertex degeneracies against axis-aligned cylinders.
            const double Angle = (2.0 * UE_PI * (i + 0.37)) / Sides;
            Normals.Add(T * FMath::Cos(Angle) + B * FMath::Sin(Angle));
        }
        double RMax = 0.0;
        for (const FVector& Vert : Poly.V)
        {
            const FVector D = Vert - Field.Origin;
            const double R = (D - Axis * FVector::DotProduct(D, Axis)).Size();
            RMax = FMath::Max(RMax, R);
        }
        const int32 KMax = FMath::Max(1, FMath::CeilToInt(RMax / (Scale * EqualAreaScale)));
        double MaxV = 0.0;
        FVector MaxM1 = FVector::ZeroVector;
        for (int32 k = 0; k < KMax; ++k)
        {
            const double Radius = (k + 1) * Scale;
            const double Apothem = Radius * EqualAreaScale;
            SliceGeometry::FConvexPoly Sub = Poly;
            if (Apothem < RMax + 1e-2)
            {
                for (int32 i = 0; i < Sides && Sub.V.Num() >= 4; ++i)
                {
                    Sub = SliceFieldClipKeepMinus(Sub, Field.Origin + Normals[i] * Apothem, Normals[i]);
                }
            }
            const double RawV = Sub.V.Num() >= 4 ? SliceGeometry::Volume(Sub) : 0.0;
            if (RawV > MaxV && RawV <= V * 1.001)
            {
                const double CurV = FMath::Min(RawV, V);
                const FVector CurM1 = CurV * SliceGeometry::Centroid(Sub);
                const double DV = CurV - MaxV;
                const FVector DM1 = CurM1 - MaxM1;
                const int32 e = FMath::Min(k % 2, Num - 1);
                EntryVol[e] += DV;
                EntryM1[e] += DM1;
                MaxV = CurV;
                MaxM1 = CurM1;
            }
        }
    }
    else if (Field.Family == SoilName)
    {
        TArray<double> Vk;
        TArray<FVector> M1k;
        Vk.SetNum(Num);
        M1k.SetNum(Num);
        Vk[0] = V;
        M1k[0] = V * Out.CGeo;
        for (int32 k = 1; k < Num; ++k)
        {
            const SliceGeometry::FConvexPoly Sub = SliceFieldClipKeepMinus(
                Poly, FVector(0.0, 0.0, Field.Origin.Z - k * Scale), FVector(0.0, 0.0, 1.0));
            const double Vol = Sub.V.Num() >= 4 ? SliceGeometry::Volume(Sub) : 0.0;
            Vk[k] = Vol;
            M1k[k] = Vol > 0.0 ? Vol * SliceGeometry::Centroid(Sub) : FVector::ZeroVector;
        }
        for (int32 k = 0; k < Num - 1; ++k)
        {
            EntryVol[k] = FMath::Max(0.0, Vk[k] - Vk[k + 1]);
            EntryM1[k] = M1k[k] - M1k[k + 1];
        }
        EntryVol[Num - 1] = FMath::Max(0.0, Vk[Num - 1]);
        EntryM1[Num - 1] = M1k[Num - 1];
    }
    else if (Field.Family == MetalName)
    {
        struct FPlanePair { FVector P; FVector N; };
        TArray<FPlanePair> Planes;
        for (int32 t = 0; t + 2 < Poly.I.Num(); t += 3)
        {
            const FVector& PA = Poly.V[Poly.I[t]];
            const FVector& PB = Poly.V[Poly.I[t + 1]];
            const FVector& PC = Poly.V[Poly.I[t + 2]];
            const FVector N = FVector::CrossProduct(PB - PA, PC - PA).GetSafeNormal();
            if (N.IsNearlyZero())
            {
                continue;
            }
            bool bDup = false;
            for (const FPlanePair& Exist : Planes)
            {
                if (FVector::DotProduct(N, Exist.N) > 0.9999
                    && FMath::Abs(FVector::DotProduct(PA - Exist.P, N)) < 1e-3)
                {
                    bDup = true;
                    break;
                }
            }
            if (!bDup)
            {
                Planes.Add({ PA, N });
            }
        }
        SliceGeometry::FConvexPoly Core = Poly;
        const double Skin = FMath::Max(static_cast<double>(Field.SkinCm), 0.0);
        if (Skin > 0.0)
        {
            for (const FPlanePair& Pl : Planes)
            {
                Core = SliceFieldClipKeepMinus(Core, Pl.P - Pl.N * Skin, Pl.N);
                if (Core.V.Num() < 4)
                {
                    break;
                }
            }
        }
        const double VCore = Core.V.Num() >= 4 ? SliceGeometry::Volume(Core) : 0.0;
        const FVector M1Core = VCore > 0.0 ? VCore * SliceGeometry::Centroid(Core) : FVector::ZeroVector;
        EntryVol[0] = FMath::Max(0.0, V - VCore);
        EntryM1[0] = V * Out.CGeo - M1Core;
        const int32 CoreIdx = FMath::Min(1, Num - 1);
        EntryVol[CoreIdx] += VCore;
        EntryM1[CoreIdx] += M1Core;
    }
    else
    {
        // Stone (statistical field): exact declared fractions without sampling.
        double SumF = 0.0;
        for (int32 j = 0; j < Num; ++j)
        {
            SumF += FMath::Max(Field.Entries[j].Fraction, 0.f);
        }
        for (int32 j = 0; j < Num; ++j)
        {
            const double f = SumF > 0.0 ? FMath::Max(Field.Entries[j].Fraction, 0.f) / SumF : (j == 0 ? 1.0 : 0.0);
            EntryVol[j] = V * f;
            EntryM1[j] = EntryVol[j] * Out.CGeo;
        }
    }

    double TotalRhoV = 0.0;
    FVector TotalRhoM1 = FVector::ZeroVector;
    bool bAllSameRho = true;
    for (int32 j = 0; j < Num; ++j)
    {
        const double Rho = Field.Entries[j].Rho;
        TotalRhoV += Rho * EntryVol[j];
        TotalRhoM1 += Rho * EntryM1[j];
        if (j > 0 && !FMath::IsNearlyEqual(Field.Entries[j].Rho, Field.Entries[0].Rho, 1e-5f))
        {
            bAllSameRho = false;
        }
    }
    Out.RhoEff = V > 0.0 ? TotalRhoV / V : 0.0;
    Out.MassKg = Out.RhoEff * V * 1.e-6;
    if (bAllSameRho || TotalRhoV <= 0.0)
    {
        Out.CMass = Out.CGeo;
        Out.DeltaC = FVector::ZeroVector;
    }
    else
    {
        Out.CMass = TotalRhoM1 / TotalRhoV;
        Out.DeltaC = Out.CMass - Out.CGeo;
    }
    double Cp = 0.0, Lat = 0.0;
    for (int32 j = 0; j < Num; ++j)
    {
        const double f = V > 0.0 ? EntryVol[j] / V : 0.0;
        const double w = TotalRhoV > 0.0 ? (EntryVol[j] * Field.Entries[j].Rho) / TotalRhoV : 0.0;
        Out.VolumeFractions.Add(f);
        Out.MassFractions.Add(w);
        Cp += w * Field.Entries[j].Cp;
        Lat += w * Field.Entries[j].L;
    }
    Out.CpEff = Cp;
    Out.LEff = Lat;
    Out.bConverged = true;
    Out.InertiaDiag = SliceFieldUniformInertia(Poly, V, Out.MassKg, Out.RhoEff, Out.CMass, Out.SampleCells);
    return true;
}

bool VerifyMassPropsQuadrature(const SliceGeometry::FConvexPoly& Poly,
    const FMaterialField& Field, FMassProps& Out, int32 CellsPerAxis)
{
    Out = FMassProps();
    const double V = SliceGeometry::Volume(Poly);
    if (V <= 0.0 || Field.Entries.Num() == 0 || CellsPerAxis <= 0)
    {
        return false;
    }
    const FBox Bounds(Poly.V);
    const FVector Ext = Bounds.GetSize();
    const double Lmax = FMath::Max3(Ext.X, Ext.Y, Ext.Z);
    if (Lmax <= 0.0)
    {
        return false;
    }
    const double sInt = Lmax / CellsPerAxis;
    const double Scale = FMath::Max(static_cast<double>(Field.ScaleCm), 0.01);
    if (Field.Entries.Num() > 1 && sInt > Scale * 0.5)
    {
        UE_LOG(LogTemp, Warning,
            TEXT("SliceField::VerifyMassPropsQuadrature Nyquist guard refused: s_int=%.2f > ScaleCm/2=%.2f"),
            sInt, Scale * 0.5);
        return false;
    }
    Out.VolumeCm3 = V;
    Out.CGeo = SliceGeometry::Centroid(Poly);
    const double A = SliceGeometry::SurfaceArea(Poly);
    Out.LCharCm = A > 0.0 ? V / A : 0.0;
    const int32 Num = FMath::Min(Field.Entries.Num(), 4);
    const SliceFieldLattice Coarse = SliceFieldSampleLattice(Poly, Field, FMath::Max(1, CellsPerAxis / 2));
    const SliceFieldLattice Fine = SliceFieldSampleLattice(Poly, Field, CellsPerAxis);
    if (Fine.N == 0)
    {
        return false;
    }
    Out.SampleCells = Fine.N;
    const double RhoC = Coarse.N > 0 ? Coarse.SumRho / Coarse.N : 0.0;
    const double RhoF = Fine.SumRho / Fine.N;
    const FVector DCc = Coarse.N > 0
        ? Coarse.SumRhoX / Coarse.SumRho - Coarse.SumX / Coarse.N : FVector::ZeroVector;
    const FVector DCf = Fine.SumRhoX / Fine.SumRho - Fine.SumX / Fine.N;
    Out.bConverged = RhoF > 0.0
        && FMath::Abs(RhoF - RhoC) < 0.005 * RhoF
        && (DCf - DCc).Size() < 0.005 * FMath::Max(DCf.Size(), 1.e-3);
    Out.RhoEff = RhoF;
    Out.MassKg = RhoF * V * 1.e-6;
    Out.DeltaC = DCf;
    Out.CMass = Out.CGeo + DCf;
    double Cp = 0.0, Lat = 0.0;
    for (int32 j = 0; j < Num; ++j)
    {
        const double f = static_cast<double>(Fine.Nj[j]) / Fine.N;
        const double w = RhoF > 0.0 ? f * Field.Entries[j].Rho / RhoF : 0.0;
        Out.VolumeFractions.Add(f);
        Out.MassFractions.Add(w);
        Cp += w * Field.Entries[j].Cp;
        Lat += w * Field.Entries[j].L;
    }
    Out.CpEff = Cp;
    Out.LEff = Lat;
    const double Vk = V / Fine.N * 1.e-6;
    const FVector C = Out.CMass;
    Out.InertiaDiag = FVector(
        Vk * (Fine.SumRhoSq.Y + Fine.SumRhoSq.Z) - Out.MassKg * (C.Y * C.Y + C.Z * C.Z),
        Vk * (Fine.SumRhoSq.X + Fine.SumRhoSq.Z) - Out.MassKg * (C.X * C.X + C.Z * C.Z),
        Vk * (Fine.SumRhoSq.X + Fine.SumRhoSq.Y) - Out.MassKg * (C.X * C.X + C.Y * C.Y));
    Out.InertiaDiag = Out.InertiaDiag.ComponentMax(FVector::ZeroVector);
    return true;
}

double KerfWidthCm(float R)
{
    return 1.0 / (1.0 + 0.15 * FMath::Sqrt(FMath::Max(R, 0.f)));
}

int32 KerfMaxChips(float R)
{
    const double Scale = (1.0 + 0.15 * FMath::Sqrt(static_cast<double>(FMath::Max(R, 0.f)))) / 1.15;
    return FMath::Clamp(FMath::RoundToInt(8.0 * Scale * Scale), 8, 26);
}

FKerfSplit ComputeKerf(double CutAreaCm2, float R, float CellSizeCm, double RhoEffKgm3)
{
    FKerfSplit K;
    K.KerfCm = KerfWidthCm(R);
    K.VKerfCm3 = CutAreaCm2 * K.KerfCm;
    K.MSpoilKg = RhoEffKgm3 * K.VKerfCm3 * 1.e-6;
    K.MChipKg = RhoEffKgm3 * FMath::Cube(static_cast<double>(CellSizeCm)) * 1.e-6;
    const int32 MaxChips = KerfMaxChips(R);
    K.ChipCount = K.MChipKg > 0.0
        ? FMath::Clamp(FMath::FloorToInt(K.MSpoilKg / K.MChipKg), 1, MaxChips) : 1;
    K.MDustKg = K.MSpoilKg - K.ChipCount * K.MChipKg;
    return K;
}

bool KerfSlab(const TArray<FVector>& CapPolygon, FVector N, double KerfCm,
    SliceGeometry::FConvexPoly& OutSlab)
{
    OutSlab = SliceGeometry::FConvexPoly();
    const int32 n = CapPolygon.Num();
    if (n < 3 || KerfCm <= 0.0)
    {
        return false;
    }
    N = N.GetSafeNormal();
    const FVector Half = N * (KerfCm * 0.5);
    for (int32 i = 0; i < n; ++i)
    {
        OutSlab.V.Add(CapPolygon[i] - Half);
    }
    for (int32 i = 0; i < n; ++i)
    {
        OutSlab.V.Add(CapPolygon[i] + Half);
    }
    for (int32 i = 1; i + 1 < n; ++i)
    {
        OutSlab.I.Add(n); OutSlab.I.Add(n + i); OutSlab.I.Add(n + i + 1);
        OutSlab.I.Add(0); OutSlab.I.Add(i + 1); OutSlab.I.Add(i);
    }
    for (int32 i = 0; i < n; ++i)
    {
        const int32 j = (i + 1) % n;
        OutSlab.I.Add(i); OutSlab.I.Add(j); OutSlab.I.Add(n + j);
        OutSlab.I.Add(i); OutSlab.I.Add(n + j); OutSlab.I.Add(n + i);
    }
    // Convex fixup: orient every face away from the centroid (cap loop order unknown).
    FVector Center = FVector::ZeroVector;
    for (const FVector& V : OutSlab.V)
    {
        Center += V;
    }
    Center /= OutSlab.V.Num();
    for (int32 t = 0; t + 2 < OutSlab.I.Num(); t += 3)
    {
        const FVector& A = OutSlab.V[OutSlab.I[t]];
        const FVector& B = OutSlab.V[OutSlab.I[t + 1]];
        const FVector& C = OutSlab.V[OutSlab.I[t + 2]];
        if (FVector::DotProduct(FVector::CrossProduct(B - A, C - A),
            (A + B + C) / 3.0 - Center) < 0.0)
        {
            Swap(OutSlab.I[t + 1], OutSlab.I[t + 2]);
        }
        OutSlab.TriSlot.Add(0);
    }
    return true;
}

double ImpactLoad(double KImp, double MassKg, double GravityCmS2, double DropCm)
{
    return 2.0 * KImp * MassKg * GravityCmS2 * DropCm;
}

double CriticalHeightCm(double Threshold, double KImp, double MassKg, double GravityCmS2)
{
    const double Den = 2.0 * KImp * MassKg * GravityCmS2;
    return Den > 0.0 ? Threshold / Den : 0.0;
}

double DropHeightForSpeedCm(double SpeedCmS, double GravityCmS2)
{
    return GravityCmS2 > 0.0 ? SpeedCmS * SpeedCmS / (2.0 * GravityCmS2) : 0.0;
}

double PotentialEnergyJ(double MassKg, double GravityCmS2, double ZCm, double ZRefCm)
{
    return MassKg * (GravityCmS2 * 0.01) * ((ZCm - ZRefCm) * 0.01);
}

bool SubmergedProps(const SliceGeometry::FConvexPoly& Poly, FVector WaterP, FVector WaterN,
    double& OutVSubCm3, FVector& OutCSub)
{
    OutVSubCm3 = 0.0;
    OutCSub = SliceGeometry::Centroid(Poly);
    const double V = SliceGeometry::Volume(Poly);
    if (V <= 0.0)
    {
        return false;
    }
    WaterN = WaterN.GetSafeNormal();
    SliceGeometry::FConvexPoly A, B;
    TArray<FVector> Cap;
    if (!SliceGeometry::ClipByPlane(Poly, WaterP, WaterN, 0.f, A, B, Cap))
    {
        if (FVector::DotProduct(OutCSub - WaterP, WaterN) < 0.0)
        {
            OutVSubCm3 = V;
        }
        return true;
    }
    const SliceGeometry::FConvexPoly* Pieces[2] = { &A, &B };
    for (const SliceGeometry::FConvexPoly* P : Pieces)
    {
        const double Vp = SliceGeometry::Volume(*P);
        if (Vp <= 0.0)
        {
            continue;
        }
        const FVector Cp = SliceGeometry::Centroid(*P);
        if (FVector::DotProduct(Cp - WaterP, WaterN) < 0.0)
        {
            OutVSubCm3 = Vp;
            OutCSub = Cp;
            return true;
        }
    }
    return true;
}

void CapBasis(FVector N, FVector& OutT, FVector& OutB)
{
    N = N.GetSafeNormal();
    const FVector Ref = FMath::Abs(N.Z) < 0.9 ? FVector::UpVector : FVector::RightVector;
    OutT = FVector::CrossProduct(N, Ref).GetSafeNormal();
    OutB = FVector::CrossProduct(N, OutT);
}

FVector CapCellCenter(FVector P, FVector T, FVector B, float s, FIntPoint Cell)
{
    return P + T * ((Cell.X + 0.5) * s) + B * ((Cell.Y + 0.5) * s);
}

static bool SliceFieldPointInPoly2D(const TArray<FVector2D>& Poly, FVector2D X)
{
    bool bInside = false;
    const int32 n = Poly.Num();
    for (int32 i = 0, j = n - 1; i < n; j = i++)
    {
        if ((Poly[i].Y > X.Y) != (Poly[j].Y > X.Y)
            && X.X < (Poly[j].X - Poly[i].X) * (X.Y - Poly[i].Y) / (Poly[j].Y - Poly[i].Y) + Poly[i].X)
        {
            bInside = !bInside;
        }
    }
    return bInside;
}

TArray<SliceGeometry::FCapCell> RasterizeCapField(const TArray<FVector>& CapPolygon,
    FVector P, FVector N, float s, const FMaterialField& Field,
    const SliceGeometry::FConvexPoly& Piece, int32 MaxCells)
{
    TArray<SliceGeometry::FCapCell> Cells;
    if (CapPolygon.Num() < 3 || s <= 0.f)
    {
        return Cells;
    }
    FVector T, B;
    CapBasis(N, T, B);
    TArray<FVector2D> Poly2D;
    FVector2D Mn(1.e30, 1.e30), Mx(-1.e30, -1.e30);
    for (const FVector& V : CapPolygon)
    {
        const FVector D = V - P;
        const FVector2D Q(FVector::DotProduct(D, T), FVector::DotProduct(D, B));
        Poly2D.Add(Q);
        Mn.X = FMath::Min(Mn.X, Q.X); Mn.Y = FMath::Min(Mn.Y, Q.Y);
        Mx.X = FMath::Max(Mx.X, Q.X); Mx.Y = FMath::Max(Mx.Y, Q.Y);
    }
    const int32 i0 = FMath::FloorToInt(Mn.X / s), i1 = FMath::CeilToInt(Mx.X / s);
    const int32 j0 = FMath::FloorToInt(Mn.Y / s), j1 = FMath::CeilToInt(Mx.Y / s);
    for (int32 i = i0; i < i1 && Cells.Num() < MaxCells; ++i)
    {
        for (int32 j = j0; j < j1 && Cells.Num() < MaxCells; ++j)
        {
            const FVector2D Q((i + 0.5) * s, (j + 0.5) * s);
            if (!SliceFieldPointInPoly2D(Poly2D, Q))
            {
                continue;
            }
            const FVector X = CapCellCenter(P, T, B, s, FIntPoint(i, j));
            SliceGeometry::FCapCell Cell;
            Cell.Cell = FIntPoint(i, j);
            Cell.EntryIndex = SampleField(Field, X, &Piece);
            Cells.Add(Cell);
        }
    }
    return Cells;
}

TArray<SliceGeometry::FCapCell> RasterizeCapStratified(const TArray<FVector>& CapPolygon,
    FVector P, FVector N, float s, int32 Seed, const TArray<SliceGeometry::FCompositionEntry>& Comp,
    int32 MaxCells)
{
    TArray<SliceGeometry::FCapCell> Cells =
        SliceGeometry::RasterizeCap(CapPolygon, P, N, s, Seed, Comp, MaxCells);
    const int32 NCells = Cells.Num();
    const int32 Num = Comp.Num();
    if (NCells == 0 || Num == 0)
    {
        return Cells;
    }
    double Sum = 0.0;
    for (const SliceGeometry::FCompositionEntry& E : Comp)
    {
        Sum += FMath::Max(E.Fraction, 0.f);
    }
    if (Sum <= 0.0)
    {
        return Cells;
    }
    TArray<int32> Quota;
    TArray<double> Remainder;
    int32 Assigned = 0;
    for (int32 j = 0; j < Num; ++j)
    {
        const double Exact = FMath::Max(Comp[j].Fraction, 0.f) / Sum * NCells;
        const int32 Base = FMath::FloorToInt(Exact);
        Quota.Add(Base);
        Remainder.Add(Exact - Base);
        Assigned += Base;
    }
    while (Assigned < NCells)
    {
        int32 Best = 0;
        for (int32 j = 1; j < Num; ++j)
        {
            if (Remainder[j] > Remainder[Best])
            {
                Best = j;
            }
        }
        ++Quota[Best];
        Remainder[Best] = -1.0;
        ++Assigned;
    }
    TArray<int32> Multiset;
    for (int32 j = 0; j < Num; ++j)
    {
        for (int32 q = 0; q < Quota[j]; ++q)
        {
            Multiset.Add(j);
        }
    }
    FRandomStream Rng(Seed);
    for (int32 i = NCells - 1; i > 0; --i)
    {
        const int32 j = Rng.RandRange(0, i);
        Swap(Multiset[i], Multiset[j]);
    }
    for (int32 i = 0; i < NCells; ++i)
    {
        Cells[i].EntryIndex = Multiset[i];
    }
    return Cells;
}
}