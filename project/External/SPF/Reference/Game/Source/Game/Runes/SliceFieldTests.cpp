#include "SliceField.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SliceFieldTest
{
static SliceGeometry::FConvexPoly MakeBox(double A, double B, double C, FVector Min = FVector::ZeroVector)
{
    SliceGeometry::FConvexPoly P;
    P.V = {
        Min + FVector(0,0,0), Min + FVector(A,0,0), Min + FVector(A,B,0), Min + FVector(0,B,0),
        Min + FVector(0,0,C), Min + FVector(A,0,C), Min + FVector(A,B,C), Min + FVector(0,B,C) };
    const int32 Tris[36] = {
        0,2,1, 0,3,2,
        4,5,6, 4,6,7,
        0,1,5, 0,5,4,
        3,7,6, 3,6,2,
        0,4,7, 0,7,3,
        1,2,6, 1,6,5 };
    for (int32 Idx : Tris)
    {
        P.I.Add(Idx);
    }
    for (int32 t = 0; t < 12; ++t)
    {
        P.TriSlot.Add(0);
    }
    return P;
}

static bool Near(double A, double B, double RelTol)
{
    return FMath::Abs(A - B) <= RelTol * FMath::Max(FMath::Abs(B), 1e-9);
}

static SliceGeometry::FCompositionEntry Entry(const TCHAR* Id, float F, float Rho, float Cp, float L)
{
    SliceGeometry::FCompositionEntry E;
    E.CatalogId = FName(Id);
    E.Fraction = F;
    E.Rho = Rho;
    E.Cp = Cp;
    E.L = L;
    return E;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldCompositionMassWeightedTest,
    "Game.Runes.SliceField.CompositionMassWeighted",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldCompositionMassWeightedTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Family = FName(TEXT("Soil"));
    Field.Origin = FVector(0, 0, 100);
    Field.ScaleCm = 50.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Light"), 0.5f, 1000.f, 800.f, 100.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Heavy"), 0.5f, 8000.f, 4200.f, 300.f));
    FMassProps P;
    TestTrue(TEXT("props ok"), ComputeMassProps(Cube, Field, P));
    // rho_eff = 4500; w = (1/9, 8/9); cp = 34400000/9000; L = 2500000/9000
    TestTrue(TEXT("rho_eff=4500"), SliceFieldTest::Near(P.RhoEff, 4500.0, 5e-3));
    TestTrue(TEXT("cp mass-weighted"), SliceFieldTest::Near(P.CpEff, 34400000.0 / 9000.0, 5e-3));
    TestTrue(TEXT("L mass-weighted"), SliceFieldTest::Near(P.LEff, 2500000.0 / 9000.0, 5e-3));
    TestTrue(TEXT("w0=1/9"), SliceFieldTest::Near(P.MassFractions[0], 1.0 / 9.0, 1e-2));
    TestTrue(TEXT("w1=8/9"), SliceFieldTest::Near(P.MassFractions[1], 8.0 / 9.0, 1e-2));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldKerfIndependentTest,
    "Game.Runes.SliceField.KerfIndependent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldKerfIndependentTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const double K1 = KerfWidthCm(1.f);
    const double K4 = KerfWidthCm(4.f);
    TestTrue(TEXT("kappa(1)=1/1.15"), SliceFieldTest::Near(K1, 1.0 / 1.15, 1e-6));
    TestTrue(TEXT("kappa != voxel size"), FMath::Abs(K1 - 5.0) > 1.0);
    TestTrue(TEXT("R up -> kappa down"), K4 < K1);
    const FKerfSplit K = ComputeKerf(10000.0, 1.f, 5.f, 2500.0);
    TestTrue(TEXT("V_kerf = A*kappa"), SliceFieldTest::Near(K.VKerfCm3, 10000.0 * K1, 1e-6));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldChipMassBalanceTest,
    "Game.Runes.SliceField.ChipMassBalance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldChipMassBalanceTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const float s = 5.f;
    const double Rho = 2500.0;
    const FKerfSplit K = ComputeKerf(10000.0, 1.f, s, Rho);
    TestTrue(TEXT("chip is cube of side s"),
        SliceFieldTest::Near(K.MChipKg, Rho * FMath::Cube(static_cast<double>(s)) * 1.e-6, 1e-6));
    const int32 Expected = FMath::Clamp(FMath::FloorToInt(K.MSpoilKg / K.MChipKg), 1, 8);
    TestEqual(TEXT("k from m_spoil/m_chip"), K.ChipCount, Expected);
    TestEqual(TEXT("k clamped to 8"), K.ChipCount, 8);
    TestTrue(TEXT("chips + dust = spoil"),
        SliceFieldTest::Near(K.ChipCount * K.MChipKg + K.MDustKg, K.MSpoilKg, 1e-3));
    TestTrue(TEXT("dust positive"), K.MDustKg > 0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldFieldWoodRingsTest,
    "Game.Runes.SliceField.FieldWoodRings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldFieldWoodRingsTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    FMaterialField Field;
    Field.Family = FName(TEXT("Wood"));
    Field.Axis = FVector(0, 0, 1);
    Field.Origin = FVector(50, 50, 50);
    Field.ScaleCm = 10.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Early"), 0.5f, 500.f, 1200.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Late"), 0.5f, 900.f, 1000.f, 0.f));
    TestEqual(TEXT("r=0 early"), SampleField(Field, FVector(50, 50, 50)), 0);
    TestEqual(TEXT("r=10 late"), SampleField(Field, FVector(60, 50, 50)), 1);
    TestEqual(TEXT("r=20 early"), SampleField(Field, FVector(70, 50, 50)), 0);
    TestEqual(TEXT("r=10 any direction late"), SampleField(Field, FVector(50, 60, 90)), 1);
    double F32 = 0.0, F64 = 0.0;
    for (int32 n : { 32, 64 })
    {
        const double s = 100.0 / n;
        int32 Late = 0, Total = 0;
        for (int32 i = 0; i < n; ++i)
        {
            for (int32 j = 0; j < n; ++j)
            {
                for (int32 k = 0; k < n; ++k)
                {
                    const FVector X((i + 0.5) * s, (j + 0.5) * s, (k + 0.5) * s);
                    Late += SampleField(Field, X) == 1 ? 1 : 0;
                    ++Total;
                }
            }
        }
        const double Fr = static_cast<double>(Late) / Total;
        if (n == 32) { F32 = Fr; } else { F64 = Fr; }
    }
    TestTrue(TEXT("fraction -> 0.5"), FMath::Abs(F64 - 0.5) < 0.03);
    TestTrue(TEXT("converges at s/2"), FMath::Abs(F64 - F32) < 0.02);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldFieldSoilHorizonsTest,
    "Game.Runes.SliceField.FieldSoilHorizons",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldFieldSoilHorizonsTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    FMaterialField Field;
    Field.Family = FName(TEXT("Soil"));
    Field.Origin = FVector(0, 0, 100);
    Field.ScaleCm = 25.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("O"), 0.25f, 800.f, 1500.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("A"), 0.25f, 1200.f, 1200.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("B"), 0.25f, 1600.f, 1000.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("C"), 0.25f, 2000.f, 900.f, 0.f));
    TestEqual(TEXT("topsoil"), SampleField(Field, FVector(50, 50, 90)), 0);
    TestEqual(TEXT("horizon A"), SampleField(Field, FVector(50, 50, 70)), 1);
    TestEqual(TEXT("horizon B"), SampleField(Field, FVector(50, 50, 40)), 2);
    TestEqual(TEXT("horizon C"), SampleField(Field, FVector(50, 50, 10)), 3);
    TestEqual(TEXT("above origin clamps to O"), SampleField(Field, FVector(50, 50, 120)), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldMassUniformExactTest,
    "Game.Runes.SliceField.MassUniformExact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldMassUniformExactTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Stone"), 1.f, 2500.f, 800.f, 0.f));
    FMassProps P;
    TestTrue(TEXT("props ok"), ComputeMassProps(Cube, Field, P));
    TestTrue(TEXT("m = rho*V_exact"), SliceFieldTest::Near(P.MassKg, 2500.0, 1e-4));
    TestEqual(TEXT("DeltaC.X exactly 0"), P.DeltaC.X, 0.0);
    TestEqual(TEXT("DeltaC.Y exactly 0"), P.DeltaC.Y, 0.0);
    TestEqual(TEXT("DeltaC.Z exactly 0"), P.DeltaC.Z, 0.0);
    TestTrue(TEXT("C_mass = C_geo"), P.CMass.Equals(P.CGeo, 1e-9));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldCentroidShiftTest,
    "Game.Runes.SliceField.CentroidShift",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldCentroidShiftTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Family = FName(TEXT("Soil"));
    Field.Origin = FVector(0, 0, 100);
    Field.ScaleCm = 50.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Light"), 0.5f, 1000.f, 800.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Heavy"), 0.5f, 8000.f, 4200.f, 0.f));
    FMassProps P;
    TestTrue(TEXT("props ok"), ComputeMassProps(Cube, Field, P));
    // heavy bottom half: mass-weighted z = (1000*75 + 8000*25)/9000 = 30.556, geo 50
    TestTrue(TEXT("shift toward heavy side"), P.DeltaC.Z < -10.0);
    TestTrue(TEXT("shift magnitude"), SliceFieldTest::Near(P.DeltaC.Z, -19.4444, 3e-2));
    TestTrue(TEXT("C_mass below C_geo"), P.CMass.Z < P.CGeo.Z);
    TestTrue(TEXT("no lateral shift"), FMath::Abs(P.DeltaC.X) < 0.5 && FMath::Abs(P.DeltaC.Y) < 0.5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldMassCentroidConservationTest,
    "Game.Runes.SliceField.MassCentroidConservation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldMassCentroidConservationTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Stone"), 1.f, 2500.f, 800.f, 0.f));
    FMassProps Src;
    TestTrue(TEXT("src props"), ComputeMassProps(Cube, Field, Src));
    const FVector P(50, 50, 30);
    const FVector N(0, 0, 1);
    const double Kerf = KerfWidthCm(1.f);
    SliceGeometry::FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), SliceGeometry::ClipByPlane(Cube, P, N, static_cast<float>(Kerf), A, B, Cap));
    SliceGeometry::FConvexPoly Slab;
    TestTrue(TEXT("slab ok"), KerfSlab(Cap, N, Kerf, Slab));
    FMassProps PA, PB, PK;
    TestTrue(TEXT("A props"), ComputeMassProps(A, Field, PA));
    TestTrue(TEXT("B props"), ComputeMassProps(B, Field, PB));
    TestTrue(TEXT("kerf props"), ComputeMassProps(Slab, Field, PK));
    TestTrue(TEXT("mass conserved"),
        SliceFieldTest::Near(PA.MassKg + PB.MassKg + PK.MassKg, Src.MassKg, 1e-3));
    const FVector Moment = PA.MassKg * PA.CMass + PB.MassKg * PB.CMass + PK.MassKg * PK.CMass;
    const FVector Expect = Src.MassKg * Src.CMass;
    TestTrue(TEXT("moment X"), SliceFieldTest::Near(Moment.X, Expect.X, 1e-3));
    TestTrue(TEXT("moment Y"), SliceFieldTest::Near(Moment.Y, Expect.Y, 1e-3));
    TestTrue(TEXT("moment Z"), SliceFieldTest::Near(Moment.Z, Expect.Z, 1e-3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldEnergyByHeatCapacityTest,
    "Game.Runes.SliceField.EnergyByHeatCapacity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldEnergyByHeatCapacityTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Family = FName(TEXT("Soil"));
    Field.Origin = FVector(0, 0, 100);
    Field.ScaleCm = 50.f;
    // equal rho, different cp: mass split == volume split, energy split must follow cp
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("LowCp"), 0.5f, 1000.f, 800.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("HighCp"), 0.5f, 1000.f, 4200.f, 0.f));
    FMassProps Src;
    TestTrue(TEXT("src props"), ComputeMassProps(Cube, Field, Src));
    const double DT = 100.0; // T_src 300, T_ref 200, fully solid
    const double ESrc = Src.MassKg * Src.CpEff * DT;
    const FVector P(50, 50, 50);
    const FVector N(0, 0, 1);
    const double Kerf = KerfWidthCm(1.f);
    SliceGeometry::FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), SliceGeometry::ClipByPlane(Cube, P, N, static_cast<float>(Kerf), A, B, Cap));
    FMassProps PA, PB;
    TestTrue(TEXT("A props"), ComputeMassProps(A, Field, PA));
    TestTrue(TEXT("B props"), ComputeMassProps(B, Field, PB));
    const FMassProps& Top = PA.CMass.Z > 50.0 ? PA : PB;
    const FMassProps& Bot = PA.CMass.Z > 50.0 ? PB : PA;
    const double EA = Top.MassKg * Top.CpEff * DT;
    const double EB = Bot.MassKg * Bot.CpEff * DT;
    // top piece is pure LowCp, bottom pure HighCp: energy ratio follows cp, not mass
    TestTrue(TEXT("top pure low cp"), SliceFieldTest::Near(Top.CpEff, 800.0, 1e-3));
    TestTrue(TEXT("bottom pure high cp"), SliceFieldTest::Near(Bot.CpEff, 4200.0, 1e-3));
    TestTrue(TEXT("energy ratio = cp ratio"), SliceFieldTest::Near(EA / EB, 800.0 / 4200.0, 1e-3));
    const double EKerf = ESrc - EA - EB; // ledger residual, same role as m_dust
    TestTrue(TEXT("kerf energy positive"), EKerf > 0.0);
    TestTrue(TEXT("ledger closes"), SliceFieldTest::Near(EA + EB + EKerf, ESrc, 1e-3));
    SliceGeometry::FConvexPoly Slab;
    TestTrue(TEXT("slab ok"), KerfSlab(Cap, N, Kerf, Slab));
    FMassProps PK;
    TestTrue(TEXT("kerf props"), ComputeMassProps(Slab, Field, PK));
    const double CpKerf = EKerf / (PK.MassKg * DT);
    // kerf straddles the interface symmetrically -> mean cp 2500
    TestTrue(TEXT("kerf cp = interface mean"), SliceFieldTest::Near(CpKerf, 2500.0, 1e-3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldLCharAndInertiaTest,
    "Game.Runes.SliceField.LCharAndInertia",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldLCharAndInertiaTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const double a = 100.0, b = 60.0, c = 40.0;
    const SliceGeometry::FConvexPoly Box = SliceFieldTest::MakeBox(a, b, c);
    FMaterialField Field;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Stone"), 1.f, 2500.f, 800.f, 0.f));
    FMassProps P;
    TestTrue(TEXT("props ok"), ComputeMassProps(Box, Field, P));
    const double V = a * b * c;
    const double Area = 2.0 * (a * b + a * c + b * c);
    TestTrue(TEXT("L = V/A"), SliceFieldTest::Near(P.LCharCm, V / Area, 1e-3));
    const double M = 2500.0 * V * 1.e-6;
    TestTrue(TEXT("Ixx = m(b^2+c^2)/12"), SliceFieldTest::Near(P.InertiaDiag.X, M * (b * b + c * c) / 12.0, 2e-2));
    TestTrue(TEXT("Iyy = m(a^2+c^2)/12"), SliceFieldTest::Near(P.InertiaDiag.Y, M * (a * a + c * c) / 12.0, 2e-2));
    TestTrue(TEXT("Izz = m(a^2+b^2)/12"), SliceFieldTest::Near(P.InertiaDiag.Z, M * (a * a + b * b) / 12.0, 2e-2));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldBuoyancySubmergedTest,
    "Game.Runes.SliceField.BuoyancySubmerged",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldBuoyancySubmergedTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100, FVector(-50, -50, -50));
    double VSub = 0.0;
    FVector CSub = FVector::ZeroVector;
    TestTrue(TEXT("submerged ok"), SubmergedProps(Cube, FVector::ZeroVector, FVector(0, 0, 1), VSub, CSub));
    TestTrue(TEXT("V_sub = V/2"), SliceFieldTest::Near(VSub, 5.e5, 1e-3));
    TestTrue(TEXT("C_sub at -25"), SliceFieldTest::Near(CSub.Z, -25.0, 1e-3));
    TestTrue(TEXT("C_sub below C_geo"), CSub.Z < SliceGeometry::Centroid(Cube).Z);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldImpactHeightLawTest,
    "Game.Runes.SliceField.ImpactHeightLaw",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldImpactHeightLawTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const double G = 981.0;
    const double M = 1.0;
    const double K = 5.44e-4; // load = k m v^2, v in cm/s (measured 401/8.6^2, 546/10^2)
    const double Dh1 = DropHeightForSpeedCm(860.0, G);
    const double Dh2 = DropHeightForSpeedCm(1000.0, G);
    TestTrue(TEXT("401 @ 8.6 m/s"), SliceFieldTest::Near(ImpactLoad(K, M, G, Dh1), 401.0, 2e-2));
    TestTrue(TEXT("546 @ 10 m/s"), SliceFieldTest::Near(ImpactLoad(K, M, G, Dh2), 546.0, 2e-2));
    const double HCrit = CriticalHeightCm(30.0, K, M, G);
    TestTrue(TEXT("h_crit ~ 28 cm"), FMath::Abs(HCrit - 28.0) < 1.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldCapMatchesFieldTest,
    "Game.Runes.SliceField.CapMatchesField",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldCapMatchesFieldTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Family = FName(TEXT("Wood"));
    Field.Axis = FVector(0, 0, 1);
    Field.Origin = FVector(50, 50, 50);
    Field.ScaleCm = 10.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Early"), 0.5f, 500.f, 1200.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Late"), 0.5f, 900.f, 1000.f, 0.f));
    const FVector P(50, 50, 50), N(0, 0, 1);
    SliceGeometry::FConvexPoly A, B;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), SliceGeometry::ClipByPlane(Cube, P, N,
        static_cast<float>(KerfWidthCm(1.f)), A, B, Cap));
    const float s = SliceGeometry::CellSizeCm(1.f);
    const TArray<SliceGeometry::FCapCell> Cells = RasterizeCapField(Cap, P, N, s, Field, A);
    TestTrue(TEXT("cap cells exist"), Cells.Num() > 0);
    FVector T, Bv;
    CapBasis(N, T, Bv);
    bool bSeen[2] = { false, false };
    for (const SliceGeometry::FCapCell& Cell : Cells)
    {
        const FVector X = CapCellCenter(P, T, Bv, s, Cell.Cell);
        TestEqual(TEXT("cell material == SampleField at center"),
            Cell.EntryIndex, SampleField(Field, X, &A));
        if (Cell.EntryIndex == 0 || Cell.EntryIndex == 1)
        {
            bSeen[Cell.EntryIndex] = true;
        }
    }
    TestTrue(TEXT("both ring entries on cap"), bSeen[0] && bSeen[1]);
    return true;
}

namespace SliceFieldTest
{
static SliceGeometry::FConvexPoly MakeCylinder(double RadiusCm, double HeightCm, int32 Sides, FVector Center)
{
    SliceGeometry::FConvexPoly P;
    const double RPoly = RadiusCm * FMath::Sqrt((2.0 * UE_PI) / (Sides * FMath::Sin(2.0 * UE_PI / Sides)));
    const double HalfH = HeightCm * 0.5;
    for (int32 i = 0; i < Sides; ++i)
    {
        const double A = (2.0 * UE_PI * i) / Sides;
        P.V.Add(Center + FVector(RPoly * FMath::Cos(A), RPoly * FMath::Sin(A), -HalfH));
    }
    for (int32 i = 0; i < Sides; ++i)
    {
        const double A = (2.0 * UE_PI * i) / Sides;
        P.V.Add(Center + FVector(RPoly * FMath::Cos(A), RPoly * FMath::Sin(A), HalfH));
    }
    for (int32 i = 1; i + 1 < Sides; ++i)
    {
        P.I.Add(0); P.I.Add(i + 1); P.I.Add(i);
        P.I.Add(Sides); P.I.Add(Sides + i); P.I.Add(Sides + i + 1);
    }
    for (int32 i = 0; i < Sides; ++i)
    {
        const int32 j = (i + 1) % Sides;
        P.I.Add(i); P.I.Add(j); P.I.Add(Sides + j);
        P.I.Add(i); P.I.Add(Sides + j); P.I.Add(Sides + i);
    }
    P.TriSlot.Init(0, P.I.Num() / 3);
    return P;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldRingMassExact28mTest,
    "Game.Runes.SliceField.RingMassExact28m",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldRingMassExact28mTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const double R = 140.0, H = 2800.0, Scale = 10.0;
    const SliceGeometry::FConvexPoly Cyl = SliceFieldTest::MakeCylinder(R, H, 64, FVector::ZeroVector);
    FMaterialField Field;
    Field.Family = FName(TEXT("Wood"));
    Field.Axis = FVector(0, 0, 1);
    Field.Origin = FVector::ZeroVector;
    Field.ScaleCm = static_cast<float>(Scale);
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Early"), 0.5f, 500.f, 1200.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Late"), 0.5f, 900.f, 1000.f, 0.f));
    FMassProps P;
    TestTrue(TEXT("props ok"), ComputeMassProps(Cyl, Field, P));
    double AnalyticalMass = 0.0;
    for (int32 k = 0; k < 14; ++k)
    {
        const double R0 = k * Scale, R1 = (k + 1) * Scale;
        const double Vk = UE_PI * (R1 * R1 - R0 * R0) * H;
        const double Rho = (k % 2 == 0) ? 500.0 : 900.0;
        AnalyticalMass += Rho * Vk * 1.e-6;
    }
    TestTrue(TEXT("28m ring mass matches analytical +/-0.1%"),
        SliceFieldTest::Near(P.MassKg, AnalyticalMass, 1e-3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldRingMassConservationOnCutTest,
    "Game.Runes.SliceField.RingMassConservationOnCut",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldRingMassConservationOnCutTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cyl = SliceFieldTest::MakeCylinder(140.0, 2800.0, 64, FVector::ZeroVector);
    FMaterialField Field;
    Field.Family = FName(TEXT("Wood"));
    Field.Axis = FVector(0, 0, 1);
    Field.Origin = FVector::ZeroVector;
    Field.ScaleCm = 10.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Early"), 0.5f, 500.f, 1200.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Late"), 0.5f, 900.f, 1000.f, 0.f));
    FMassProps Src;
    TestTrue(TEXT("src props"), ComputeMassProps(Cyl, Field, Src));
    const FVector P(0, 0, 200), N(0, 0, 1);
    const double Kerf = KerfWidthCm(1.f);
    SliceGeometry::FConvexPoly A, B, Slab;
    TArray<FVector> Cap;
    TestTrue(TEXT("cut ok"), SliceGeometry::ClipByPlane(Cyl, P, N, static_cast<float>(Kerf), A, B, Cap));
    TestTrue(TEXT("slab ok"), KerfSlab(Cap, N, Kerf, Slab));
    FMassProps PA, PB, PK;
    TestTrue(TEXT("A props"), ComputeMassProps(A, Field, PA));
    TestTrue(TEXT("B props"), ComputeMassProps(B, Field, PB));
    TestTrue(TEXT("kerf props"), ComputeMassProps(Slab, Field, PK));
    TestTrue(TEXT("28m cut mass conserved +/-0.01%"),
        SliceFieldTest::Near(PA.MassKg + PB.MassKg + PK.MassKg, Src.MassKg, 1e-4));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldSoilSlabExactTest,
    "Game.Runes.SliceField.SoilSlabExact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldSoilSlabExactTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Family = FName(TEXT("Soil"));
    Field.Origin = FVector(0, 0, 100);
    Field.ScaleCm = 25.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("O"), 0.25f, 800.f, 1500.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("A"), 0.25f, 1200.f, 1200.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("B"), 0.25f, 1600.f, 1000.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("C"), 0.25f, 2000.f, 900.f, 0.f));
    FMassProps P;
    TestTrue(TEXT("props ok"), ComputeMassProps(Cube, Field, P));
    TestTrue(TEXT("soil mass = 1400kg +/-0.1%"), SliceFieldTest::Near(P.MassKg, 1400.0, 1e-3));
    for (int32 j = 0; j < 4; ++j)
    {
        TestTrue(TEXT("band fraction = 0.25 +/-0.1%"), SliceFieldTest::Near(P.VolumeFractions[j], 0.25, 1e-3));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldMetalSkinExactTest,
    "Game.Runes.SliceField.MetalSkinExact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldMetalSkinExactTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cube = SliceFieldTest::MakeBox(100, 100, 100);
    FMaterialField Field;
    Field.Family = FName(TEXT("Metal"));
    Field.SkinCm = 5.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Skin"), 0.271f, 2000.f, 500.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Core"), 0.729f, 8000.f, 400.f, 0.f));
    FMassProps P;
    TestTrue(TEXT("props ok"), ComputeMassProps(Cube, Field, P));
    // Core 90^3 = 0.729 m^3 * 8000 = 5832 kg; Skin 0.271 m^3 * 2000 = 542 kg; Total = 6374 kg
    TestTrue(TEXT("metal mass = 6374kg +/-0.1%"), SliceFieldTest::Near(P.MassKg, 6374.0, 1e-3));
    TestTrue(TEXT("skin fraction = 0.271 +/-0.1%"), SliceFieldTest::Near(P.VolumeFractions[0], 0.271, 1e-3));
    TestTrue(TEXT("core fraction = 0.729 +/-0.1%"), SliceFieldTest::Near(P.VolumeFractions[1], 0.729, 1e-3));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSliceFieldNyquistGuardTest,
    "Game.Runes.SliceField.NyquistGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSliceFieldNyquistGuardTest::RunTest(const FString& Parameters)
{
    using namespace SliceField;
    const SliceGeometry::FConvexPoly Cyl = SliceFieldTest::MakeCylinder(140.0, 2800.0, 32, FVector::ZeroVector);
    FMaterialField Field;
    Field.Family = FName(TEXT("Wood"));
    Field.Axis = FVector(0, 0, 1);
    Field.ScaleCm = 10.f;
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Early"), 0.5f, 500.f, 1200.f, 0.f));
    Field.Entries.Add(SliceFieldTest::Entry(TEXT("Late"), 0.5f, 900.f, 1000.f, 0.f));
    FMassProps P;
    AddExpectedError(TEXT("Nyquist guard refused"), EAutomationExpectedErrorFlags::Contains, 1);
    TestFalse(TEXT("refuses s_int=175 > ScaleCm/2=5"), VerifyMassPropsQuadrature(Cyl, Field, P, 16));
    const SliceGeometry::FConvexPoly Small = SliceFieldTest::MakeBox(50, 50, 50);
    TestTrue(TEXT("accepts s_int=3.125 <= ScaleCm/2=5"), VerifyMassPropsQuadrature(Small, Field, P, 16));
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS