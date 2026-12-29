// FIELD-RES-1: разрешение следует за вариацией поля, не за геометрией.
// Полный охват -> объёмный депозит (dT_s==dT_c, sigma=0, 0 делений);
// частичный -> деление по границе поля, керф=0, точный леджер.
// Data-level: мир не создаётся, проверки прямыми вызовами (ThermalShockTests).

#include "Runes/FieldResolution.h"
#include "Runes/SliceField.h"
#include "Materials/MaterialStateComponent.h"
#include "Data/MaterialData.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace FieldResTest
{
    SliceGeometry::FConvexPoly FieldResMakeBox(double HalfCm)
    {
        SliceGeometry::FConvexPoly Out;
        const double E = HalfCm;
        const FVector Local[8] = {
            FVector(-E, -E, -E), FVector(E, -E, -E),
            FVector(E, E, -E), FVector(-E, E, -E),
            FVector(-E, -E, E), FVector(E, -E, E),
            FVector(E, E, E), FVector(-E, E, E) };
        for (const FVector& V : Local)
        {
            Out.V.Add(V);
        }
        const int32 Tris[36] = {
            0, 2, 1, 0, 3, 2,
            4, 5, 6, 4, 6, 7,
            0, 1, 5, 0, 5, 4,
            3, 7, 6, 3, 6, 2,
            0, 4, 7, 0, 7, 3,
            1, 2, 6, 1, 6, 5 };
        for (int32 Idx : Tris)
        {
            Out.I.Add(Idx);
        }
        Out.TriSlot.Init(0, 12);
        return Out;
    }

    // Строка Granite (phystype=Stone, t_melt=1500) -> ToProfile, как ThermalShockTests.
    FMaterialProfile FieldResLoadGranite(FString& OutError)
    {
        const FString Path = FPaths::ProjectDir() / TEXT("docs/data/materials.csv");
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            OutError = FString::Printf(TEXT("cannot read %s"), *Path);
            return FMaterialProfile();
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2)
        {
            OutError = TEXT("materials.csv has no data rows");
            return FMaterialProfile();
        }
        TArray<FString> Header;
        Lines[0].ParseIntoArray(Header, TEXT(","), false);
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            if (!Lines[i].StartsWith(TEXT("Granite,")))
            {
                continue;
            }
            TArray<FString> Cells;
            Lines[i].ParseIntoArray(Cells, TEXT(","), false);
            if (Cells.Num() != Header.Num())
            {
                OutError = TEXT("Granite row cell count mismatch");
                return FMaterialProfile();
            }
            TMap<FString, FString> Row;
            for (int32 c = 0; c < Header.Num(); ++c)
            {
                Row.Add(Header[c], Cells[c]);
            }
            UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
            if (!UMaterialData::ImportFromRow(Asset, Row))
            {
                OutError = TEXT("Granite ImportFromRow failed");
                return FMaterialProfile();
            }
            return Asset->ToProfile();
        }
        OutError = TEXT("Granite row not found in materials.csv");
        return FMaterialProfile();
    }

    UMaterialStateComponent* FieldResMakeBody(const FMaterialProfile& Profile, float MassKg)
    {
        UMaterialStateComponent* Body = NewObject<UMaterialStateComponent>();
        Body->Profile = Profile;
        Body->MassKg = MassKg;
        return Body;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldResFullCoverNoSplitTest, "Game.Levels.FieldResolution.FullCoverNoSplit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFieldResFullCoverNoSplitTest::RunTest(const FString&)
{
    using namespace FieldResTest;
    FString Err;
    const FMaterialProfile Granite = FieldResLoadGranite(Err);
    if (!Err.IsEmpty())
    {
        AddError(Err);
        return false;
    }
    // Тело r_b=50см в центре поля R_f=50м: d+r_b <= R_f -> FULL, 0 делений.
    const FieldResolution::ECoverage Cov = FieldResolution::ClassifyCoverage(
        FVector::ZeroVector, 50.f, FVector::ZeroVector, 5000.f);
    TestTrue(TEXT("full coverage classified"), Cov == FieldResolution::ECoverage::Full);
    const FieldResolution::FSplitPlan Plan = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, 50.f, FVector::ZeroVector, 5000.f, true, 1.f);
    TestTrue(TEXT("full coverage never splits"), !Plan.bSplit && Plan.Planes == 0);

    UMaterialStateComponent* Body = FieldResMakeBody(Granite, 10.f);
    const float Cp = Granite.GetSpecificHeatForPhase(EMaterialPhase::Solid);
    Body->ApplyVolumetricHeatEnergy(10.f * Cp * 100.f);
    TestEqual(TEXT("dT_surface == dT_core"), Body->SurfaceTemperatureK, Body->CoreTemperatureK);
    TestTrue(TEXT("thermal-shock load zero"), Body->GetThermalShockStressPa() < 1e-3f);
    TestTrue(TEXT("no thermal shock"), !Body->EvaluateThermalShock());
    UE_LOG(LogTemp, Display, TEXT("FIELDRES1 full dT_s=%.6f dT_c=%.6f sigma=%.6f"),
        Body->SurfaceTemperatureK - 293.f, Body->CoreTemperatureK - 293.f,
        Body->GetThermalShockStressPa());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldResFullCoverMeltsStoneTest, "Game.Levels.FieldResolution.FullCoverMeltsStoneNoFracture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFieldResFullCoverMeltsStoneTest::RunTest(const FString&)
{
    using namespace FieldResTest;
    FString Err;
    const FMaterialProfile Granite = FieldResLoadGranite(Err);
    if (!Err.IsEmpty())
    {
        AddError(Err);
        return false;
    }
    TestTrue(TEXT("stone t_melt=1500"), FMath::IsNearlyEqual(Granite.MeltingPoint_K, 1500.f, 1.f));
    UMaterialStateComponent* Body = FieldResMakeBody(Granite, 10.f);
    const float T0 = Granite.Temperature_K;
    const float H0 = Granite.EnthalpyJPerKgAtTemperature(T0);
    const float H1 = Granite.EnthalpyJPerKgAtTemperature(1600.f);
    Body->ApplyVolumetricHeatEnergy(10.f * (H1 - H0));
    TestTrue(TEXT("stone melts to liquid"), Body->Profile.Phase == EMaterialPhase::Liquid);
    TestTrue(TEXT("solid fraction zero"), Body->Profile.SolidFraction < 0.01f);
    TestTrue(TEXT("lava without fracture: sigma=0"), Body->GetThermalShockStressPa() < 1e-3f);
    TestTrue(TEXT("no thermal shock"), !Body->EvaluateThermalShock());
    // 0 фрагментов: полный охват не планирует деление, тело остаётся целым.
    const FieldResolution::FSplitPlan Plan = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, 50.f, FVector::ZeroVector, 5000.f, true, 1.f);
    TArray<FieldResolution::FFieldPiece> Pieces;
    FieldResolution::FFieldSplitLedger Ledger;
    const SliceGeometry::FConvexPoly Box = FieldResMakeBox(50.0);
    TestTrue(TEXT("split executes"), FieldResolution::SplitByFieldBoundary(
        Box, Plan, Granite.Density_kgm3, 10.f * H0, 10.f * (H1 - H0), Pieces, Ledger));
    TestEqual(TEXT("fragments zero"), Pieces.Num(), 1);
    UE_LOG(LogTemp, Display, TEXT("FIELDRES1 melt T=%.2f phase=%d pieces=%d"),
        Body->Profile.Temperature_K, static_cast<int32>(Body->Profile.Phase), Pieces.Num());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldResPartialSplitsTwoTest, "Game.Levels.FieldResolution.PartialSplitsTwo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFieldResPartialSplitsTwoTest::RunTest(const FString&)
{
    using namespace FieldResTest;
    // Куб 100см: r_b = 50*sqrt(3). Поле R_f=50м, d=R_f -> граница через центр тела.
    const float Rb = 50.f * FMath::Sqrt(3.f);
    const FVector FieldCenter(5000.f, 0.f, 0.f);
    const FieldResolution::FSplitPlan Plan = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, Rb, FieldCenter, 5000.f, false, 1.f);
    TestTrue(TEXT("partial splits"), Plan.bSplit);
    TestEqual(TEXT("sagitta<delta -> k=1"), Plan.Planes, 1);
    TestTrue(TEXT("boundary at sphere +/- delta"),
        FMath::Abs(Plan.PlanePointCm.X) <= FieldResolution::BoundaryResolutionCm);
    const SliceGeometry::FConvexPoly Box = FieldResMakeBox(50.0);
    TArray<FieldResolution::FFieldPiece> Pieces;
    FieldResolution::FFieldSplitLedger Ledger;
    TestTrue(TEXT("split executes"), FieldResolution::SplitByFieldBoundary(
        Box, Plan, 2700.0, 6.0e8, 1.0e6, Pieces, Ledger));
    TestEqual(TEXT("two parts"), Pieces.Num(), 2);
    TestEqual(TEXT("kerf zero"), Ledger.KerfCm, 0.0);
    TestTrue(TEXT("volume conserved"),
        FMath::Abs(Pieces[0].VolumeCm3 + Pieces[1].VolumeCm3 - 1.0e6) < 1.0e-4 * 1.0e6);
    TestTrue(TEXT("field-side piece toward field"),
        SliceGeometry::Centroid(Pieces[0].Poly).X > 0.0
        && SliceGeometry::Centroid(Pieces[1].Poly).X < 0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldResPlaneCountByRadiusTest, "Game.Levels.FieldResolution.PlaneCountByRadius",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFieldResPlaneCountByRadiusTest::RunTest(const FString&)
{
    // s = r_b^2/(2R_f), k = clamp(ceil(s/1cm),1,4): r_b=50см.
    const FieldResolution::FSplitPlan P50 = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, 50.f, FVector(5000.f, 0.f, 0.f), 5000.f, true, 0.f);
    TestTrue(TEXT("R_f=50m: s=0.25cm"), FMath::IsNearlyEqual(P50.SagittaCm, 0.25f, 1e-4f));
    TestEqual(TEXT("R_f=50m: k=1"), P50.Planes, 1);
    const FieldResolution::FSplitPlan P10 = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, 50.f, FVector(1000.f, 0.f, 0.f), 1000.f, true, 0.f);
    TestTrue(TEXT("R_f=10m: s=1.25cm"), FMath::IsNearlyEqual(P10.SagittaCm, 1.25f, 1e-4f));
    TestEqual(TEXT("R_f=10m: k=2"), P10.Planes, 2);

    // FIX 4: k_max(R) = clamp(round(8*((1+0.15*sqrt(R))/1.15)^2), 8, 26).
    TestEqual(TEXT("k_max(1)=8"), SliceField::KerfMaxChips(1.f), 8);
    TestEqual(TEXT("k_max(10)=13"), SliceField::KerfMaxChips(10.f), 13);
    TestEqual(TEXT("k_max(50)=26"), SliceField::KerfMaxChips(50.f), 26);
    // dustFrac не растёт с R (дискретизация floor/clamp: допуск 0.5 п.п.).
    const SliceField::FKerfSplit K1 = SliceField::ComputeKerf(10000.0, 1.f, SliceGeometry::CellSizeCm(1.f), 2600.0);
    const SliceField::FKerfSplit K10 = SliceField::ComputeKerf(10000.0, 10.f, SliceGeometry::CellSizeCm(10.f), 2600.0);
    const SliceField::FKerfSplit K50 = SliceField::ComputeKerf(10000.0, 50.f, SliceGeometry::CellSizeCm(50.f), 2600.0);
    const double F1 = K1.MDustKg / K1.MSpoilKg;
    const double F10 = K10.MDustKg / K10.MSpoilKg;
    const double F50 = K50.MDustKg / K50.MSpoilKg;
    TestTrue(TEXT("dustFrac(50) < dustFrac(1)"), F50 < F1);
    TestTrue(TEXT("dustFrac(10) <= dustFrac(1)+0.005"), F10 <= F1 + 0.005);
    UE_LOG(LogTemp, Display,
        TEXT("FIELDRES1 k_max(1/10/50)=%d/%d/%d dustFrac=%.5f/%.5f/%.5f"),
        SliceField::KerfMaxChips(1.f), SliceField::KerfMaxChips(10.f), SliceField::KerfMaxChips(50.f),
        F1, F10, F50);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldResLedgerExactTest, "Game.Levels.FieldResolution.FieldLedgerExact",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFieldResLedgerExactTest::RunTest(const FString&)
{
    using namespace FieldResTest;
    const float Rb = 50.f * FMath::Sqrt(3.f);
    const FieldResolution::FSplitPlan Plan = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, Rb, FVector(1000.f, 0.f, 0.f), 1000.f, false, 1.f);
    TestEqual(TEXT("k=4 for s=3.75cm"), Plan.Planes, 4);
    const SliceGeometry::FConvexPoly Box = FieldResMakeBox(50.0);
    const double Rho = 2700.0;
    const double MSrc = Rho * 1.0e6 * 1.e-6;
    const double ESrc = 6.0e8;
    const double QField = 1.0e6;
    TArray<FieldResolution::FFieldPiece> Pieces;
    FieldResolution::FFieldSplitLedger Ledger;
    TestTrue(TEXT("split executes"), FieldResolution::SplitByFieldBoundary(
        Box, Plan, Rho, ESrc, QField, Pieces, Ledger));
    TestTrue(TEXT("pieces <= k+1"), Pieces.Num() <= Plan.Planes + 1);
    TestTrue(TEXT("sum mass = m_src +/-0.01%"),
        FMath::Abs(Ledger.MPiecesKg - MSrc) <= 1.0e-4 * MSrc);
    TestTrue(TEXT("Q_in + Q_out = Q_field +/-0.01%"),
        FMath::Abs(Ledger.QInJ + Ledger.QOutJ - QField) <= 1.0e-4 * QField);
    TestEqual(TEXT("kerf zero"), Ledger.KerfCm, 0.0);
    for (const FieldResolution::FFieldPiece& Piece : Pieces)
    {
        const double EExpected = ESrc * (Piece.MassKg / MSrc) + Piece.QJ;
        TestTrue(TEXT("E_i = E_src*m_i/m_src + Q_i"),
            FMath::Abs(Piece.EnergyJ - EExpected) <= 1.0e-6 * FMath::Max(1.0, EExpected));
    }
    UE_LOG(LogTemp, Display, TEXT("FIELDRES1 ledger m_src=%.6f m_sum=%.6f Q_in=%.1f Q_out=%.1f pieces=%d"),
        Ledger.MSrcKg, Ledger.MPiecesKg, Ledger.QInJ, Ledger.QOutJ, Pieces.Num());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldResPhaseCrossingTest, "Game.Levels.FieldResolution.PhaseCrossingForcesSplit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFieldResPhaseCrossingTest::RunTest(const FString&)
{
    using namespace FieldResTest;
    // Мелкое пятно заморозки на воде: депозит пересекает плато 273.15 К.
    FMaterialProfile Spot = MakeWaterProfile();
    Spot.Temperature_K = 293.15f;
    Spot.Phase = EMaterialPhase::Liquid;
    const double QCold = Spot.EnthalpyJPerKgAtTemperature(260.f)
        - Spot.EnthalpyJPerKgAtTemperature(293.15f);
    TestTrue(TEXT("freezing deposit crosses plateau"),
        FieldResolution::CrossesPhaseTransition(Spot, 1.0, QCold));
    TestTrue(TEXT("small deposit stays liquid"),
        !FieldResolution::CrossesPhaseTransition(Spot, 1.0, -1000.0));

    // Куб 10см, поле R_f=2см у грани: частичный охват, s=18.75 -> k=4.
    const float Rb = 5.f * FMath::Sqrt(3.f);
    const FVector FieldCenter(5.f, 0.f, 0.f);
    const FieldResolution::FSplitPlan Forced = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, Rb, FieldCenter, 2.f, true, 0.f);
    TestTrue(TEXT("phase crossing forces split even at dq/q=0"), Forced.bSplit);
    const FieldResolution::FSplitPlan Optional = FieldResolution::PlanBoundarySplit(
        FVector::ZeroVector, Rb, FieldCenter, 2.f, false, 0.f);
    TestTrue(TEXT("no phase + no variation -> no split"), !Optional.bSplit);

    const SliceGeometry::FConvexPoly Box = FieldResMakeBox(5.0);
    TArray<FieldResolution::FFieldPiece> Pieces;
    FieldResolution::FFieldSplitLedger Ledger;
    TestTrue(TEXT("split executes"), FieldResolution::SplitByFieldBoundary(
        Box, Forced, 1000.0, 1.0e5, QCold * 10.0, Pieces, Ledger));
    TestTrue(TEXT("pieces <= k+1"), Pieces.Num() <= Forced.Planes + 1);
    bool bAnyVfx = false;
    for (const FieldResolution::FFieldPiece& Piece : Pieces)
    {
        bAnyVfx |= Piece.bVfxTier;
    }
    TestTrue(TEXT("thin part marked VFX-tier (s<3cm)"), bAnyVfx);
    TestTrue(TEXT("mass conserved"),
        FMath::Abs(Ledger.MPiecesKg - Ledger.MSrcKg) <= 1.0e-4 * Ledger.MSrcKg);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFieldResPartialCanFractureTest, "Game.Levels.FieldResolution.PartialCoverCanFracture",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFieldResPartialCanFractureTest::RunTest(const FString&)
{
    using namespace FieldResTest;
    FString Err;
    const FMaterialProfile Granite = FieldResLoadGranite(Err);
    if (!Err.IsEmpty())
    {
        AddError(Err);
        return false;
    }
    TestTrue(TEXT("granite E/tensile exported"),
        Granite.YoungModulus_GPa > 0.f && Granite.TensileStrength_MPa > 0.f);
    const float Cp = Granite.GetSpecificHeatForPhase(EMaterialPhase::Solid);
    const float Q = 10.f * Cp * 200.f;

    // Локальный (поверхностный) депозит: ядро отстаёт -> градиент -> sigma>0.
    UMaterialStateComponent* Local = FieldResMakeBody(Granite, 10.f);
    Local->SurfaceTemperatureK = Granite.Temperature_K;
    Local->CoreTemperatureK = Granite.Temperature_K;
    Local->bThermalNodesInitialized = true;
    Local->ApplyHeatEnergy(Q);
    Local->UpdateThermalNodes(1.0f);
    TestTrue(TEXT("local deposit: sigma > 0"), Local->GetThermalShockStressPa() > 0.f);
    TestTrue(TEXT("local deposit exceeds tensile"),
        Local->GetThermalShockStressPa() > Granite.GetTensileStrengthPa());
    TestTrue(TEXT("fracture allowed"), Local->EvaluateThermalShock());

    // Контраст: тот же депозит объёмно при полном охвате -> sigma=0.
    UMaterialStateComponent* Full = FieldResMakeBody(Granite, 10.f);
    Full->ApplyVolumetricHeatEnergy(Q);
    TestTrue(TEXT("full cover: no fracture"), !Full->EvaluateThermalShock());
    UE_LOG(LogTemp, Display, TEXT("FIELDRES1 partial sigma=%.3f Pa tensile=%.3f Pa shock=%d"),
        Local->GetThermalShockStressPa(), Granite.GetTensileStrengthPa(),
        Local->bThermalShock ? 1 : 0);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS