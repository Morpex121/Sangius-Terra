#include "SliceGeometry.h"
#include "CompoundGeometry.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SliceGeometryTest
{
static SliceGeometry::FConvexPoly MakeCube(double L)
{
    SliceGeometry::FConvexPoly C;
    C.V = { {0,0,0},{L,0,0},{L,L,0},{0,L,0},{0,0,L},{L,0,L},{L,L,L},{0,L,L} };
    const int32 Tris[36] = {
        0,2,1, 0,3,2,   // -Z
        4,5,6, 4,6,7,   // +Z
        0,1,5, 0,5,4,   // -Y
        3,7,6, 3,6,2,   // +Y
        0,4,7, 0,7,3,   // -X
        1,2,6, 1,6,5 }; // +X
    for (int32 Idx : Tris)
    {
        C.I.Add(Idx);
    }
    for (int32 t = 0; t < 12; ++t)
    {
        C.TriSlot.Add(0);
    }
    return C;
}

static TArray<SliceGeometry::FCompositionEntry> MakeComp()
{
    TArray<SliceGeometry::FCompositionEntry> Comp;
    Comp.Add({ FName(TEXT("MatA")), 0.6f, 2500.f, 800.f });
    Comp.Add({ FName(TEXT("MatB")), 0.3f, 1000.f, 4200.f });
    Comp.Add({ FName(TEXT("MatC")), 0.1f, 7800.f, 450.f });
    return Comp;
}

static bool Near(double A, double B, double RelTol)
{
    return FMath::Abs(A - B) <= RelTol * FMath::Max(FMath::Abs(B), 1e-9);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryCubeCutHalvesTest,
    "Game.Runes.SliceGeometry.CubeCutHalves",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryCubeCutHalvesTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, FVector(50,50,50), FVector(1,0,0), 0.f, A, B, Cap));
    const double Vs = Volume(Cube), Va = Volume(A), Vb = Volume(B);
    TestTrue(TEXT("Vsrc=1m3"), SliceGeometryTest::Near(Vs, 1e6, 1e-3));
    TestTrue(TEXT("VA=0.5m3"), SliceGeometryTest::Near(Va, 0.5e6, 1e-3));
    TestTrue(TEXT("VB=0.5m3"), SliceGeometryTest::Near(Vb, 0.5e6, 1e-3));
    TestTrue(TEXT("sum conserved"), SliceGeometryTest::Near(Va + Vb, Vs, 1e-3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryOffCenterCutTest,
    "Game.Runes.SliceGeometry.OffCenterCut",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryOffCenterCutTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, FVector(25,50,50), FVector(1,0,0), 0.f, A, B, Cap));
    const double Va = Volume(A), Vb = Volume(B);
    TestTrue(TEXT("ratio 1/3"), SliceGeometryTest::Near(Va / Vb, 1.0 / 3.0, 1e-3));
    TestTrue(TEXT("centroid A side"), Centroid(A).X < 25.0);
    TestTrue(TEXT("centroid B side"), Centroid(B).X > 25.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryWatertightTest,
    "Game.Runes.SliceGeometry.Watertight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryWatertightTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, FVector(50,50,50), FVector(1,0,0), 0.f, A, B, Cap));
    TestTrue(TEXT("src watertight"), IsWatertight(Cube));
    TestTrue(TEXT("A watertight"), IsWatertight(A));
    TestTrue(TEXT("B watertight"), IsWatertight(B));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryCapPlanarTest,
    "Game.Runes.SliceGeometry.CapPlanar",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryCapPlanarTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    const FVector P(50,50,50), N(1,0,0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, P, N, 0.f, A, B, Cap));
    TestTrue(TEXT("cap exists"), Cap.Num() >= 3);
    for (const FVector& V : Cap)
    {
        TestTrue(TEXT("cap vertex on plane"), FMath::Abs(FVector::DotProduct(N, V - P)) < 1e-3);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryMissPlaneTest,
    "Game.Runes.SliceGeometry.MissPlane",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryMissPlaneTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestFalse(TEXT("miss returns false"),
        ClipByPlane(Cube, FVector(200,50,50), FVector(1,0,0), 0.f, A, B, Cap));
    TestTrue(TEXT("A untouched"), A.I.Num() == 0);
    TestTrue(TEXT("B untouched"), B.I.Num() == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryKerfConservationTest,
    "Game.Runes.SliceGeometry.KerfConservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryKerfConservationTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, FVector(50,50,50), FVector(1,0,0), 5.f, A, B, Cap));
    const double Vs = Volume(Cube), Va = Volume(A), Vb = Volume(B);
    const double Vk = Vs - Va - Vb;
    TestTrue(TEXT("kerf positive"), Vk > 0.0);
    TestTrue(TEXT("conservation"), SliceGeometryTest::Near(Va + Vb + Vk, Vs, 1e-3));
    double CutArea = 0.0;
    for (int32 i = 0; i + 2 < A.I.Num(); i += 3)
    {
        if (A.TriSlot.IsValidIndex(i / 3) && A.TriSlot[i / 3] == 1)
        {
            const FVector& V0 = A.V[A.I[i]];
            CutArea += FVector::CrossProduct(A.V[A.I[i+1]] - V0, A.V[A.I[i+2]] - V0).Size() * 0.5;
        }
    }
    const float s = CellSizeCm(10.f);
    const int32 k = KerfChipCount(CutArea, s);
    TestTrue(TEXT("k in [1,8]"), k >= 1 && k <= 8);
    const double Rho = 2500.0;
    const double MChip = Rho * (Vk / 1e6) / k;
    TestTrue(TEXT("chip mass sum"), SliceGeometryTest::Near(MChip * k, Rho * (Vk / 1e6), 1e-3));
    return true;
}
namespace SliceGeometryTest
{
static void Basis(FVector N, FVector& U, FVector& W)
{
    N = N.GetSafeNormal();
    const FVector Ref = (FMath::Abs(N.Z) < 0.9) ? FVector(0,0,1) : FVector(1,0,0);
    U = FVector::CrossProduct(Ref, N).GetSafeNormal();
    W = FVector::CrossProduct(N, U);
}

static bool PointInPoly2D(double X, double Y, const TArray<FVector2D>& Poly)
{
    bool Inside = false;
    const int32 Num = Poly.Num();
    for (int32 i = 0, j = Num - 1; i < Num; j = i++)
    {
        if ((Poly[i].Y > Y) != (Poly[j].Y > Y)
            && X < (Poly[j].X - Poly[i].X) * (Y - Poly[i].Y) / (Poly[j].Y - Poly[i].Y) + Poly[i].X)
        {
            Inside = !Inside;
        }
    }
    return Inside;
}

static TArray<FVector2D> ProjectPoly(const TArray<FVector>& Cap, FVector P, FVector U, FVector W)
{
    TArray<FVector2D> Out;
    for (const FVector& V : Cap)
    {
        Out.Add(FVector2D(FVector::DotProduct(V - P, U), FVector::DotProduct(V - P, W)));
    }
    return Out;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryCapRasterInsideTest,
    "Game.Runes.SliceGeometry.CapRasterInside",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryCapRasterInsideTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    const FVector P(50,50,50), N(1,0,0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, P, N, 0.f, A, B, Cap));
    const float s = 5.f;
    const int32 Seed = MakeSeed(FName(TEXT("MatA")), P, N, 10.f, 0);
    const TArray<FCapCell> Cells = RasterizeCap(Cap, P, N, s, Seed, SliceGeometryTest::MakeComp());
    TestTrue(TEXT("cells <= 512"), Cells.Num() <= 512);
    const double Expect = 10000.0 / (s * s);
    TestTrue(TEXT("count ~ A/s^2"), FMath::Abs(Cells.Num() - Expect) <= 0.1 * Expect);
    FVector U, W;
    SliceGeometryTest::Basis(N, U, W);
    const TArray<FVector2D> Poly2 = SliceGeometryTest::ProjectPoly(Cap, P, U, W);
    const double A0 = FVector::DotProduct(-P, U), B0 = FVector::DotProduct(-P, W);
    for (const FCapCell& C : Cells)
    {
        const double Cx = A0 + (C.Cell.X + 0.5) * s;
        const double Cy = B0 + (C.Cell.Y + 0.5) * s;
        TestTrue(TEXT("center inside"), SliceGeometryTest::PointInPoly2D(Cx, Cy, Poly2));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometrySeedDeterminismTest,
    "Game.Runes.SliceGeometry.SeedDeterminism",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometrySeedDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    const FVector P(50,50,50), N(1,0,0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, P, N, 0.f, A, B, Cap));
    const TArray<FCompositionEntry> Comp = SliceGeometryTest::MakeComp();
    const int32 Seed = MakeSeed(FName(TEXT("MatA")), P, N, 10.f, 0);
    const TArray<FCapCell> R1 = RasterizeCap(Cap, P, N, 5.f, Seed, Comp);
    const int32 Seed2 = MakeSeed(FName(TEXT("MatA")), P, N, 10.f, 0);
    const TArray<FCapCell> R2 = RasterizeCap(Cap, P, N, 5.f, Seed2, Comp);
    TestTrue(TEXT("seed equal"), Seed == Seed2);
    TestTrue(TEXT("count equal"), R1.Num() == R2.Num());
    bool Same = R1.Num() == R2.Num();
    for (int32 i = 0; Same && i < R1.Num(); ++i)
    {
        Same = R1[i].Cell == R2[i].Cell && R1[i].EntryIndex == R2[i].EntryIndex;
    }
    TestTrue(TEXT("identical cells"), Same);
    const FVector P2 = P + FVector(10,0,0);
    FConvexPoly A2, B2;
    TArray<FVector> Cap2;
    TestTrue(TEXT("shifted cut ok"), ClipByPlane(Cube, P2, N, 0.f, A2, B2, Cap2));
    const int32 Seed3 = MakeSeed(FName(TEXT("MatA")), P2, N, 10.f, 0);
    const TArray<FCapCell> R3 = RasterizeCap(Cap2, P2, N, 5.f, Seed3, Comp);
    bool Diff = R3.Num() != R1.Num();
    for (int32 i = 0; !Diff && i < R3.Num(); ++i)
    {
        Diff = R3[i].Cell != R1[i].Cell || R3[i].EntryIndex != R1[i].EntryIndex;
    }
    TestTrue(TEXT("shift changes pattern"), Diff);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryCompositionFracTest,
    "Game.Runes.SliceGeometry.CompositionFrac",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryCompositionFracTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    const FVector P(50,50,50), N(1,0,0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, P, N, 0.f, A, B, Cap));
    TArray<FCompositionEntry> Comp = SliceGeometryTest::MakeComp();
    NormalizeComposition(Comp);
    const int32 Seed = MakeSeed(FName(TEXT("MatA")), P, N, 10.f, 0);
    const TArray<FCapCell> Cells = RasterizeCap(Cap, P, N, 1.f, Seed, Comp, 100000);
    TestTrue(TEXT("10000 cells"), Cells.Num() == 10000);
    int32 Counts[3] = { 0, 0, 0 };
    for (const FCapCell& C : Cells)
    {
        if (C.EntryIndex >= 0 && C.EntryIndex < 3)
        {
            ++Counts[C.EntryIndex];
        }
    }
    const double Frac[3] = { 0.6, 0.3, 0.1 };
    for (int32 e = 0; e < 3; ++e)
    {
        TestTrue(TEXT("fraction +-2%"), FMath::Abs(double(Counts[e]) / Cells.Num() - Frac[e]) <= 0.02);
    }
    double RhoSum = 0.0, CpSum = 0.0;
    for (const FCompositionEntry& E : Comp)
    {
        RhoSum += E.Fraction * E.Rho;
        CpSum += E.Fraction * E.Cp;
    }
    TestTrue(TEXT("EffRho"), SliceGeometryTest::Near(EffRho(Comp), RhoSum, 1e-4));
    TestTrue(TEXT("EffCp"), SliceGeometryTest::Near(EffCp(Comp), CpSum, 1e-4));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryResonanceScalingTest,
    "Game.Runes.SliceGeometry.ResonanceScaling",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryResonanceScalingTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    const FVector P(50,50,50), N(1,0,0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, P, N, 0.f, A, B, Cap));
    const float S10 = CellSizeCm(10.f), S50 = CellSizeCm(50.f);
    TestTrue(TEXT("s smaller at R50"), S50 < S10);
    const TArray<FCompositionEntry> Comp = SliceGeometryTest::MakeComp();
    const int32 Seed = MakeSeed(FName(TEXT("MatA")), P, N, 10.f, 0);
    const TArray<FCapCell> C10 = RasterizeCap(Cap, P, N, S10, Seed, Comp, 100000);
    const int32 Seed50 = MakeSeed(FName(TEXT("MatA")), P, N, 50.f, 0);
    const TArray<FCapCell> C50 = RasterizeCap(Cap, P, N, S50, Seed50, Comp, 100000);
    TestTrue(TEXT("more cells at R50"), C50.Num() > C10.Num());
    const int32 K10 = KerfChipCount(10000.0, S10), K50 = KerfChipCount(10000.0, S50);
    TestTrue(TEXT("k monotone in s"), K50 >= K10);
    // Spec formula k=clamp(L/2s,1,8) grows as s shrinks; "chips smaller" holds
    // via per-chip mass m=Rho*Vkerf/k, not via count.
    const double VkM3 = 5000.0 / 1e6;
    TestTrue(TEXT("chip mass smaller at R50"), 2500.0 * VkM3 / K50 <= 2500.0 * VkM3 / K10);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryGreedyMergeAreaTest,
    "Game.Runes.SliceGeometry.GreedyMergeArea",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryGreedyMergeAreaTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    const FVector P(50,50,50), N(1,0,0);
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), ClipByPlane(Cube, P, N, 0.f, A, B, Cap));
    const int32 Seed = MakeSeed(FName(TEXT("MatA")), P, N, 10.f, 0);
    const TArray<FCapCell> Cells = RasterizeCap(Cap, P, N, 5.f, Seed, SliceGeometryTest::MakeComp());
    const TArray<FCapRect> Rects = GreedyMerge(Cells);
    TMap<FIntPoint, int32> EntryByCell;
    for (const FCapCell& C : Cells)
    {
        EntryByCell.Add(C.Cell, C.EntryIndex);
    }
    TSet<FIntPoint> Seen;
    int32 AreaSum = 0;
    bool SingleEntry = true, NoOverlap = true;
    for (const FCapRect& R : Rects)
    {
        AreaSum += (R.Max.X - R.Min.X + 1) * (R.Max.Y - R.Min.Y + 1);
        for (int32 y = R.Min.Y; y <= R.Max.Y; ++y)
        {
            for (int32 x = R.Min.X; x <= R.Max.X; ++x)
            {
                const FIntPoint Cell(x, y);
                if (Seen.Contains(Cell))
                {
                    NoOverlap = false;
                }
                Seen.Add(Cell);
                const int32* E = EntryByCell.Find(Cell);
                if (!E || *E != R.EntryIndex)
                {
                    SingleEntry = false;
                }
            }
        }
    }
    TestTrue(TEXT("area = cell count"), AreaSum == Cells.Num());
    TestTrue(TEXT("no overlap"), NoOverlap);
    TestTrue(TEXT("single entry per rect"), SingleEntry);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryAreaPropsTest,
    "Game.Runes.SliceGeometry.AreaProps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryAreaPropsTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    TestTrue(TEXT("surface 6m2"), SliceGeometryTest::Near(SurfaceArea(Cube), 6e4, 1e-3));
    TestTrue(TEXT("projected 1m2"), SliceGeometryTest::Near(ProjectedArea(Cube, FVector(1,0,0)), 1e4, 1e-3));
    return true;
}


// Grazing cut (plane touches many vertices / one side degenerates): the part is NOT cut, goes whole
// to the dominant side, kerf 0, mass exact.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryGrazeFallbackConservesTest,
    "Game.Runes.SliceGeometry.GrazeFallbackConserves",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryGrazeFallbackConservesTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const CompoundGeometry::FCompound Tree = CompoundGeometry::MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
    const FVector N = FVector(0.0, 1.0, 1.0).GetSafeNormal();
    // Grazing = plane 0.05cm inside the extreme vertex along N: the thin side is < 0.1% of the part.
    const int32 Parts[2] = { 1, 3 };
    const TCHAR* Names[2] = { TEXT("branch0 tip graze"), TEXT("crown top graze") };
    for (int32 i = 0; i < 2; ++i)
    {
        const FConvexPoly& Src = Tree.Parts[Parts[i]].Poly;
        const double VSrc = Volume(Src);
        double MaxD = -1e30;
        FVector C = Centroid(Src);
        for (const FVector& V : Src.V) { MaxD = FMath::Max(MaxD, FVector::DotProduct(N, V - C)); }
        const FVector P = C + N * (MaxD - 0.05);
        FConvexPoly A, B;
        TArray<FVector> Cap;
        if (!ClipByPlane(Src, P, N, 0.678f, A, B, Cap))
        {
            TestTrue(Names[i], false);
            continue;
        }
        const double VA = Volume(A), VB = Volume(B);
        const bool bWhole = FMath::IsNearlyEqual(VA + VB, VSrc, 1.e-9 * VSrc)
            && (VA == 0.0 || VB == 0.0) && Cap.Num() == 0;
        UE_LOG(LogTemp, Display, TEXT("GRAZE-FALLBACK %s V_src=%.3f V_A=%.3f V_B=%.3f cap=%d whole=%d"),
            Names[i], VSrc, VA, VB, Cap.Num(), bWhole);
        TestTrue(FString::Printf(TEXT("%s: part goes whole, kerf 0, mass exact"), Names[i]), bWhole);
    }
    return true;
}

// Deterministic set of oblique planes over all 10 parts: no subset ever exceeds the whole.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometrySubsetNeverExceedsWholeTest,
    "Game.Runes.SliceGeometry.SubsetNeverExceedsWhole",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometrySubsetNeverExceedsWholeTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FVector Up(0.0, 0.0, 1.0);
    const FVector BranchDir(96.0, 24.0, 126.0);
    TArray<FConvexPoly> Parts;
    Parts.Add(CompoundGeometry::MakeFrustum(FVector::ZeroVector, Up, 30.f, 30.f, 600.f, 16));
    Parts.Add(CompoundGeometry::MakeFrustum(FVector(0.0, 0.0, 270.0), BranchDir, 12.f, 6.f, BranchDir.Size(), 8));
    Parts.Add(CompoundGeometry::MakeFrustum(FVector::ZeroVector, Up, 30.f, 0.1f, 100.f, 16));
    Parts.Add(CompoundGeometry::MakeFrustum(FVector::ZeroVector, FVector(1.0, 0.2, 0.0), 10.f, 5.f, 200.f, 16));
    Parts.Add(CompoundGeometry::MakeEllipsoid(FVector(0.0, 0.0, 468.0), FVector(168.0, 168.0, 120.0), 10, 2));
    Parts.Add(CompoundGeometry::MakeEllipsoid(FVector::ZeroVector, FVector(50.0, 50.0, 50.0), 12, 4));
    const CompoundGeometry::FCompound Tree = CompoundGeometry::MakeTreeCompound(FVector::ZeroVector, 600.f, NAME_None, NAME_None);
    for (const CompoundGeometry::FCompoundPart& Pt : Tree.Parts) { Parts.Add(Pt.Poly); }
    const FVector Ns[3] = { FVector(0.0, 1.0, 1.0).GetSafeNormal(), FVector(1.0, 1.0, 1.0).GetSafeNormal(),
        FVector(0.3, 0.5, 0.81).GetSafeNormal() };
    int32 Cuts = 0, Bad = 0;
    for (int32 p = 0; p < Parts.Num(); ++p)
    {
        const double VSrc = Volume(Parts[p]);
        FVector C = Centroid(Parts[p]);
        for (int32 n = 0; n < 3; ++n)
        {
            for (int32 f = 0; f < 3; ++f)
            {
                const FVector P = C + Ns[n] * (f - 1) * 30.0 + FVector(7.0 * f, -11.0 * f, 13.0 * f);
                FConvexPoly A, B;
                TArray<FVector> Cap;
                if (!ClipByPlane(Parts[p], P, Ns[n], 0.678f, A, B, Cap)) { continue; }
                ++Cuts;
                const double VA = Volume(A), VB = Volume(B);
                if (VA > VSrc * (1.0 + 1.e-6) || VB > VSrc * (1.0 + 1.e-6)) { ++Bad; }
            }
        }
    }
    TestTrue(TEXT("at least 60 cuts exercised"), Cuts >= 60);
    TestEqual(TEXT("subset > whole violations"), Bad, 0);
    return true;
}

// A zero-volume side carries no cap: its polygon is empty and the body has no cap triangles.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceGeometryZeroSideHasNoCapTest,
    "Game.Runes.SliceGeometry.ZeroSideHasNoCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceGeometryZeroSideHasNoCapTest::RunTest(const FString& Parameters)
{
    using namespace SliceGeometry;
    const FConvexPoly Cube = SliceGeometryTest::MakeCube(100.0);
    // Plane on a cube edge (grazing): one side is empty.
    FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("grazing cube clip ok"), ClipByPlane(Cube, FVector::ZeroVector, FVector(0.0, 1.0, 1.0), 2.f, A, B, Cap));
    const double VA = Volume(A), VB = Volume(B);
    UE_LOG(LogTemp, Display, TEXT("ZERO-SIDE cube V_src=%.3f V_A=%.3f V_B=%.3f cap=%d"), Volume(Cube), VA, VB, Cap.Num());
    TestTrue(TEXT("exactly one side is zero"), (VA == 0.0) != (VB == 0.0));
    TestTrue(TEXT("zero side has no cap polygon"), Cap.Num() == 0);
    const FConvexPoly& Zero = VA == 0.0 ? A : B;
    TestEqual(TEXT("zero side has no triangles"), Zero.I.Num(), 0);
    TestTrue(TEXT("sum = V_src (kerf 0 on graze)"), SliceGeometryTest::Near(VA + VB, Volume(Cube), 1.e-9));
    return true;
}
#endif
