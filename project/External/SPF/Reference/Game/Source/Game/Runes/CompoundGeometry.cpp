#include "Runes/CompoundGeometry.h"

namespace CompoundGeometry
{
namespace
{
void CompoundOrientOutward(SliceGeometry::FConvexPoly& Poly)
{
    if (SliceGeometry::Volume(Poly) < 0.0)
    {
        for (int32 t = 0; t + 2 < Poly.I.Num(); t += 3)
        {
            Swap(Poly.I[t + 1], Poly.I[t + 2]);
        }
    }
    Poly.TriSlot.Init(0, Poly.I.Num() / 3);
}

void CompoundBasis(FVector Axis, FVector& U, FVector& W)
{
    const FVector Ref = (FMath::Abs(Axis.Z) < 0.9) ? FVector::UpVector : FVector(1.0, 0.0, 0.0);
    U = FVector::CrossProduct(Ref, Axis).GetSafeNormal();
    W = FVector::CrossProduct(Axis, U);
}

void CompoundAddPart(FCompound& C, const SliceGeometry::FConvexPoly& Poly, FName MaterialId)
{
    FCompoundPart Part;
    Part.Poly = Poly;
    Part.MaterialId = MaterialId;
    C.Parts.Add(Part);
}

bool CompoundPartProps(const FCompound& C, int32 Index, SliceField::FMassProps& Out)
{
    if (!C.Fields.IsValidIndex(Index) || C.Fields[Index].Entries.Num() == 0)
    {
        return false;
    }
    if (!SliceField::ComputeMassProps(C.Parts[Index].Poly, C.Fields[Index], Out))
    {
        return false;
    }
    Out.MassKg *= C.Parts[Index].FillFraction;
    return Out.MassKg > 0.0;
}
}

SliceGeometry::FConvexPoly MakeFrustum(FVector Base, FVector Axis, float RadiusBaseCm,
    float RadiusTopCm, float HeightCm, int32 Sides)
{
    SliceGeometry::FConvexPoly P;
    Axis = Axis.GetSafeNormal();
    FVector U, W;
    CompoundBasis(Axis, U, W);
    const FVector Top = Base + Axis * HeightCm;
    for (int32 i = 0; i < Sides; ++i)
    {
        const double A = 2.0 * PI * i / Sides;
        const FVector Dir = U * FMath::Cos(A) + W * FMath::Sin(A);
        P.V.Add(Base + Dir * RadiusBaseCm);
    }
    for (int32 i = 0; i < Sides; ++i)
    {
        const double A = 2.0 * PI * i / Sides;
        const FVector Dir = U * FMath::Cos(A) + W * FMath::Sin(A);
        P.V.Add(Top + Dir * RadiusTopCm);
    }
    for (int32 i = 0; i < Sides; ++i)
    {
        const int32 N = (i + 1) % Sides;
        P.I.Add(i); P.I.Add(N); P.I.Add(Sides + N);
        P.I.Add(i); P.I.Add(Sides + N); P.I.Add(Sides + i);
        if (i > 0 && i + 1 < Sides)
        {
            P.I.Add(0); P.I.Add(i + 1); P.I.Add(i);
            P.I.Add(Sides); P.I.Add(Sides + i); P.I.Add(Sides + i + 1);
        }
    }
    CompoundOrientOutward(P);
    return P;
}

SliceGeometry::FConvexPoly MakeEllipsoid(FVector Center, FVector RadiiCm, int32 Longitudes,
    int32 Latitudes)
{
    SliceGeometry::FConvexPoly P;
    P.V.Add(Center + FVector(0.0, 0.0, -RadiiCm.Z)); // 0 = bottom pole
    for (int32 k = 0; k < Latitudes; ++k)
    {
        const double Phi = -0.5 * PI + PI * (k + 1) / (Latitudes + 1);
        const double R = FMath::Cos(Phi), Z = FMath::Sin(Phi);
        for (int32 i = 0; i < Longitudes; ++i)
        {
            const double A = 2.0 * PI * i / Longitudes;
            P.V.Add(Center + FVector(RadiiCm.X * R * FMath::Cos(A),
                RadiiCm.Y * R * FMath::Sin(A), RadiiCm.Z * Z));
        }
    }
    const int32 Top = P.V.Add(Center + FVector(0.0, 0.0, RadiiCm.Z));
    for (int32 i = 0; i < Longitudes; ++i)
    {
        P.I.Add(0); P.I.Add(1 + (i + 1) % Longitudes); P.I.Add(1 + i);
    }
    for (int32 k = 0; k + 1 < Latitudes; ++k)
    {
        const int32 A0 = 1 + k * Longitudes, B0 = 1 + (k + 1) * Longitudes;
        for (int32 i = 0; i < Longitudes; ++i)
        {
            const int32 N = (i + 1) % Longitudes;
            P.I.Add(A0 + i); P.I.Add(B0 + N); P.I.Add(B0 + i);
            P.I.Add(A0 + i); P.I.Add(A0 + N); P.I.Add(B0 + N);
        }
    }
    const int32 L0 = 1 + (Latitudes - 1) * Longitudes;
    for (int32 i = 0; i < Longitudes; ++i)
    {
        P.I.Add(Top); P.I.Add(L0 + i); P.I.Add(L0 + (i + 1) % Longitudes);
    }
    CompoundOrientOutward(P);
    return P;
}

FCompound MakeTreeCompound(FVector Base, float HeightCm, FName WoodId, FName CrownId)
{
    FCompound C;
    const float H = HeightCm;
    const FVector Up(0.0, 0.0, 1.0);
    // The taper has the same volume as the catalog 20-gon prism:
    // Rb^2 + Rb*Rt + Rt^2 = 3*R^2. Keep 40 vertices for SLICE.
    constexpr float Tip = .80f;
    const float Foot = .5f * (FMath::Sqrt(12.f - 3.f * Tip * Tip) - Tip);
    CompoundAddPart(C, MakeFrustum(Base, Up, .05f * H * Foot, .05f * H * Tip, H, 20), WoodId);

    // Each lateral crown sits directly on its branch. The first pair
    // shares a broad shelf. The leader covers the end of the trunk.
    static constexpr double Tips[6][2] = {
        {.16,.04}, {.165,.10}, {.05,.165}, {-.14,-.10}, {-.17,.04}, {-.05,-.165}
    };
    static constexpr double Heights[6] = {.696,.723,.795,.751,.644,.672};
    const double Phase = FMath::Sin(H * .041);
    const double Yaw = 17. * Phase;
    const auto TipOffset = [&](int32 I)
    {
        return FVector(Tips[I][0] * H, Tips[I][1] * H,
            (Heights[I] + .016 * Phase * (I % 2 ? 1. : -1.)) * H).RotateAngleAxis(Yaw, Up);
    };
    const double R = 85. * .948732;
    const double VolumeScale = R * R * (75. * .948732);
    static constexpr double RadiusZ[6] = {49., 49., 61., 55., 44., 51.};
    static constexpr double Aspect[6] = {1.05, 1.54, 1.24, 1.39, 1.48, 1.19};
    for (int32 K = 0; K < CrownClusters; ++K)
    {
        const double Z = RadiusZ[K];
        const double X = FMath::Sqrt(VolumeScale * Aspect[K] / Z);
        const double Y = VolumeScale / (X * Z);
        const FVector Branch = K == 1 ? .5 * (TipOffset(0) + TipOffset(1)) : TipOffset(K);
        const FVector Center = K == 0 ? Base + Up * (H + 4. - Z)
            : Base + Branch + Up * (Z * .35);
        const double Angle = K == 0 ? Yaw : Branch.Rotation().Yaw + 73. + 13. * Phase;
        auto Cluster = MakeEllipsoid(FVector::ZeroVector, FVector(X, Y, Z), 8, 6);
        for (FVector& V : Cluster.V)
        {
            // Volume-preserving shear and rotation keep the hull convex.
            if (K != 0) { V.X += (K % 2 ? .28 : -.24) * V.Z; V.Z += .11 * V.Y; }
            V = Center + V.RotateAngleAxis(Angle, Up);
        }
        CompoundAddPart(C, Cluster, CrownId);
        C.Parts.Last().FillFraction = CrownFillFraction;
    }
    for (int32 B = 0; B < 6; ++B)
    {
        const FVector Start = Up * (H * (.39 + .023 * B));
        const FVector Dir = TipOffset(B) - Start;
        const double OldLength = FVector(Tips[B][0], Tips[B][1], .21).Size() * H;
        const float Scale = static_cast<float>(FMath::Sqrt(OldLength / Dir.Size()));
        CompoundAddPart(C, MakeFrustum(Base + Start, Dir, .02f * H * Scale, .01f * H * Scale,
            static_cast<float>(Dir.Size()), 12), WoodId);
    }
    return C;
}

bool ClipCompoundByPlane(const FCompound& Src, FVector P, FVector N, float KerfCm,
    FCompound& OutA, FCompound& OutB, TArray<TArray<FVector>>& OutCaps,
    TArray<int32>& OutCapPartIndex)
{
    OutA = FCompound();
    OutB = FCompound();
    OutCaps.Reset();
    OutCapPartIndex.Reset();
    N = N.GetSafeNormal();
    if (N.IsNearlyZero() || Src.Parts.Num() == 0)
    {
        return false;
    }
    const double Half = 0.5 * KerfCm;
    for (int32 i = 0; i < Src.Parts.Num(); ++i)
    {
        const SliceGeometry::FConvexPoly& Poly = Src.Parts[i].Poly;
        double MinD = TNumericLimits<double>::Max(), MaxD = TNumericLimits<double>::Lowest();
        for (const FVector& V : Poly.V)
        {
            const double D = FVector::DotProduct(N, V - P);
            MinD = FMath::Min(MinD, D);
            MaxD = FMath::Max(MaxD, D);
        }
        int32 WholeSide = 0; // 0 = crossing, -1 = whole to A, +1 = whole to B
        if (MaxD <= -Half)
        {
            WholeSide = -1;
        }
        else if (MinD >= Half)
        {
            WholeSide = 1;
        }
        if (WholeSide != 0)
        {
            FCompound& Dst = WholeSide < 0 ? OutA : OutB;
            Dst.Parts.Add(Src.Parts[i]);
            Dst.Fields.Add(Src.Fields.IsValidIndex(i) ? Src.Fields[i] : SliceField::FMaterialField());
            continue;
        }
        SliceGeometry::FConvexPoly A, B;
        TArray<FVector> Cap;
        if (SliceGeometry::ClipByPlane(Poly, P, N, KerfCm, A, B, Cap))
        {
            FCompoundPart PA = Src.Parts[i], PB = Src.Parts[i];
            PA.Poly = MoveTemp(A);
            PB.Poly = MoveTemp(B);
            OutA.Parts.Add(PA);
            OutA.Fields.Add(Src.Fields.IsValidIndex(i) ? Src.Fields[i] : SliceField::FMaterialField());
            OutB.Parts.Add(PB);
            OutB.Fields.Add(OutA.Fields.Last());
            OutCaps.Add(MoveTemp(Cap));
            OutCapPartIndex.Add(i);
        }
        else
        {
            // Sliver too thin to clip: whole part follows its centroid.
            const FVector C = SliceGeometry::Centroid(Poly);
            FCompound& Dst = FVector::DotProduct(N, C - P) <= 0.0 ? OutA : OutB;
            Dst.Parts.Add(Src.Parts[i]);
            Dst.Fields.Add(Src.Fields.IsValidIndex(i) ? Src.Fields[i] : SliceField::FMaterialField());
        }
    }
    return OutA.Parts.Num() > 0 || OutB.Parts.Num() > 0;
}

double MassKg(const FCompound& C)
{
    double M = 0.0;
    SliceField::FMassProps Props;
    for (int32 i = 0; i < C.Parts.Num(); ++i)
    {
        if (CompoundPartProps(C, i, Props))
        {
            M += Props.MassKg;
        }
    }
    return M;
}

FVector MassCentroid(const FCompound& C)
{
    double M = 0.0;
    FVector Moment = FVector::ZeroVector;
    SliceField::FMassProps Props;
    for (int32 i = 0; i < C.Parts.Num(); ++i)
    {
        if (CompoundPartProps(C, i, Props))
        {
            M += Props.MassKg;
            Moment += Props.MassKg * Props.CMass;
        }
    }
    return M > 0.0 ? Moment / M : FVector::ZeroVector;
}

double HeatCapacity(const FCompound& C)
{
    double H = 0.0;
    SliceField::FMassProps Props;
    for (int32 i = 0; i < C.Parts.Num(); ++i)
    {
        if (CompoundPartProps(C, i, Props))
        {
            H += Props.MassKg * Props.CpEff;
        }
    }
    return H;
}

bool IsBounded(const FCompound& C)
{
    if (C.Parts.Num() <= 0 || C.Parts.Num() > MaxParts)
    {
        return false;
    }
    for (const FCompoundPart& Part : C.Parts)
    {
        if (!SliceGeometry::IsWatertight(Part.Poly) || SliceGeometry::Volume(Part.Poly) <= 0.0)
        {
            return false;
        }
    }
    return true;
}
}
