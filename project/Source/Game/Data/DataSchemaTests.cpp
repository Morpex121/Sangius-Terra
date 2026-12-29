// D5/DATA-2: схема CSV материалов, интерпретация strength, органика не плавится,
// parity ассетов после реимпорта. Спека: docs/specs/2026-11-20/D-D5-data2-generator.md.
//
// Фикстуры (.qwen/skills/ue-test-fixture-idioms.md): тесты data-level — мир и акторы
// не создаются, поэтому мировые идиомы (уникальные имена миров, NotifyBeginPlay,
// ++GFrameCounter, dt=0.1) неприменимы: нагрев проверяется прямыми вызовами
// FMaterialProfile::AddHeatEnergy фиксированными порциями энергии.
//
// Unity-сборка: помощники живут в именованном namespace D5DataSchema (анонимный
// namespace не изолирует имена в блобе), using namespace на уровне файла нет.

#include "Misc/AutomationTest.h"
#include "MaterialData.h"
#include "Materials/MaterialProfile.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Data/RuneEffectScalarParity.h"
#include "Runes/RuneTypes.h"

namespace D5DataSchema
{
    // Новые колонки D5/DATA-2 (генератор build_materials.py, derive_physical).
    const TCHAR* const NewColumns[] = {
        TEXT("specific_heat_solid"), TEXT("specific_heat_liquid"), TEXT("specific_heat_gas"),
        TEXT("latent_fusion"), TEXT("latent_vaporization"), TEXT("young_modulus"),
        TEXT("thermal_expansion"), TEXT("dielectric_strength"), TEXT("emissivity"),
        TEXT("porosity"), TEXT("tensile_strength")
    };

    // Row count derives from docs/data/materials.csv; no catalog size is pinned.

    // Мини-парсер CSV с кавычками: имена содержат запятые ("Дуб (зрелое, ...)").
    TArray<FString> ParseCsvLine(const FString& Line)
    {
        TArray<FString> Out;
        FString Cur;
        bool bInQuotes = false;
        for (int32 i = 0; i < Line.Len(); ++i)
        {
            const TCHAR C = Line[i];
            if (bInQuotes)
            {
                if (C == TEXT('"'))
                {
                    if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"'))
                    {
                        Cur += TEXT('"');
                        ++i;
                    }
                    else
                    {
                        bInQuotes = false;
                    }
                }
                else
                {
                    Cur += C;
                }
            }
            else if (C == TEXT('"'))
            {
                bInQuotes = true;
            }
            else if (C == TEXT(','))
            {
                Out.Add(Cur);
                Cur.Empty();
            }
            else
            {
                Cur += C;
            }
        }
        Out.Add(Cur);
        return Out;
    }

    bool LoadCsv(TArray<TMap<FString, FString>>& OutRows, TArray<FString>& OutHeader, FString& OutError)
    {
        const FString Path = FPaths::ProjectDir() / TEXT("docs/data/materials.csv");
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            OutError = FString::Printf(TEXT("cannot read %s"), *Path);
            return false;
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2)
        {
            OutError = TEXT("csv has no data rows");
            return false;
        }
        OutHeader = ParseCsvLine(Lines[0]);
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            const TArray<FString> Values = ParseCsvLine(Lines[i]);
            if (Values.Num() != OutHeader.Num())
            {
                OutError = FString::Printf(TEXT("line %d: %d cells, expected %d"),
                    i + 1, Values.Num(), OutHeader.Num());
                return false;
            }
            TMap<FString, FString> Row;
            for (int32 c = 0; c < OutHeader.Num(); ++c)
            {
                Row.Add(OutHeader[c], Values[c]);
            }
            OutRows.Add(MoveTemp(Row));
        }
        return true;
    }

    const TMap<FString, FString>* FindRow(const TArray<TMap<FString, FString>>& Rows, const TCHAR* Id)
    {
        for (const TMap<FString, FString>& Row : Rows)
        {
            if (Row.FindRef(TEXT("id")) == Id)
            {
                return &Row;
            }
        }
        return nullptr;
    }

    float Num(const TMap<FString, FString>& Row, const TCHAR* Key)
    {
        return FCString::Atof(*Row.FindRef(Key));
    }

    bool HasCsvFlag(const TMap<FString, FString>& Row, const TCHAR* Flag)
    {
        TArray<FString> Parts;
        Row.FindRef(TEXT("flags")).ParseIntoArray(Parts, TEXT("|"), true);
        return Parts.Contains(Flag);
    }

    UMaterialData* ImportRow(const TMap<FString, FString>& Row)
    {
        UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
        return UMaterialData::ImportFromRow(Asset, Row) ? Asset : nullptr;
    }

    // Зеркало load_rows() из generate_material_assets.py: такие строки не импортируются.
    // Импортны все строки: в текущем CSV нет Relic/исключённых id.
    bool IsImportable(const TMap<FString, FString>& Row)
    {
        const FString Id = Row.FindRef(TEXT("id"));
        if (Id.StartsWith(TEXT("Relic")))
        {
            return false;
        }
        return Id != TEXT("DragonBlood") && Id != TEXT("AldrinsStaff") && Id != TEXT("VoidseedFlower");
    }

    // Обе стороны парсят одну и ту же строку CSV через Atof → расхождение только
    // от float-округления; допуск относительный с полом на малых величинах (alpha ~1e-5).
    bool Near(float A, float B)
    {
        return FMath::Abs(A - B) <= 1e-4f * FMath::Max(FMath::Abs(B), 1e-6f);
    }
}

// Все строки CSV несут новые колонки (не пустые); ImportFromRow парсит их.
// Ассетная часть полностью проверяется в ReimportParity после реимпорта.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataSchemaCompleteTest, "Game.Data.SchemaComplete",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDataSchemaCompleteTest::RunTest(const FString& Parameters)
{
    namespace DS = D5DataSchema;
    TArray<TMap<FString, FString>> Rows;
    TArray<FString> Header;
    FString Error;
    if (!DS::LoadCsv(Rows, Header, Error))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("CSV has data rows"), Rows.Num() >= 1);
    TSet<FString> CsvIds;
    TArray<FString> DuplicateIds;
    for (const TMap<FString, FString>& Row : Rows)
    {
        const FString Id = Row.FindRef(TEXT("id"));
        if (CsvIds.Contains(Id))
        {
            DuplicateIds.Add(Id);
        }
        else
        {
            CsvIds.Add(Id);
        }
    }
    if (DuplicateIds.Num() > 0)
    {
        AddError(FString::Printf(TEXT("duplicate CSV ids, first: %s"), *DuplicateIds[0]));
    }
    TestEqual(TEXT("unique CSV ids == row count"), CsvIds.Num(), Rows.Num());
    for (const TCHAR* Col : DS::NewColumns)
    {
        TestTrue(FString::Printf(TEXT("header contains %s"), Col), Header.Contains(Col));
    }

    int32 EmptyCells = 0;
    FString FirstEmpty;
    for (const TMap<FString, FString>& Row : Rows)
    {
        for (const TCHAR* Col : DS::NewColumns)
        {
            const FString* Value = Row.Find(Col);
            if (!Value || Value->IsEmpty())
            {
                ++EmptyCells;
                if (FirstEmpty.IsEmpty())
                {
                    FirstEmpty = FString::Printf(TEXT("%s.%s"), *Row.FindRef(TEXT("id")), Col);
                }
            }
        }
    }
    if (EmptyCells > 0)
    {
        AddError(FString::Printf(TEXT("first empty new cell: %s"), *FirstEmpty));
    }
    TestEqual(TEXT("empty new-column cells"), EmptyCells, 0);

    // ImportFromRow wiring на известной строке Granite (все новые поля > 0).
    const TMap<FString, FString>* Granite = DS::FindRow(Rows, TEXT("Granite"));
    TestNotNull(TEXT("Granite row present"), Granite);
    if (Granite)
    {
        UMaterialData* Asset = DS::ImportRow(*Granite);
        TestNotNull(TEXT("Granite ImportFromRow accepted"), Asset);
        if (Asset)
        {
            TestTrue(TEXT("Granite SpecificHeatSolid > 0"), Asset->SpecificHeatSolid > 0.f);
            TestTrue(TEXT("Granite SpecificHeatLiquid > 0"), Asset->SpecificHeatLiquid > 0.f);
            TestTrue(TEXT("Granite SpecificHeatGas > 0"), Asset->SpecificHeatGas > 0.f);
            TestTrue(TEXT("Granite LatentHeatFusion > 0"), Asset->LatentHeatFusion > 0.f);
            TestTrue(TEXT("Granite LatentHeatVaporization > 0"), Asset->LatentHeatVaporization > 0.f);
            TestTrue(TEXT("Granite YoungModulus > 0"), Asset->YoungModulus > 0.f);
            TestTrue(TEXT("Granite ThermalExpansion > 0"), Asset->ThermalExpansion > 0.f);
            TestTrue(TEXT("Granite DielectricStrength > 0"), Asset->DielectricStrength > 0.f);
            TestTrue(TEXT("Granite Emissivity > 0"), Asset->Emissivity > 0.f);
            TestTrue(TEXT("Granite Porosity > 0"), Asset->Porosity > 0.f);
            TestTrue(TEXT("Granite TensileStrength > 0"), Asset->TensileStrength > 0.f);
            TestTrue(TEXT("Granite CompressiveStrength == 150"), DS::Near(Asset->CompressiveStrength, 150.f));
            TestFalse(TEXT("Granite is not organic"), Asset->bDecomposesInsteadOfMelting);
        }
    }

    // Органика получает флаг разложения из category/phystype.
    const TMap<FString, FString>* Oak = DS::FindRow(Rows, TEXT("Oak"));
    TestNotNull(TEXT("Oak row present"), Oak);
    if (Oak)
    {
        UMaterialData* Asset = DS::ImportRow(*Oak);
        TestNotNull(TEXT("Oak ImportFromRow accepted"), Asset);
        if (Asset)
        {
            TestTrue(TEXT("Oak bDecomposesInsteadOfMelting"), Asset->bDecomposesInsteadOfMelting);
        }
    }

    // DATA-1/F1: runes.csv schema — 44 runes, rune_id + 15 scalar columns, ids
    // cover ERuneId exactly once, every scalar cell == the RuneTuning constant.
    {
        const FString RuneCsvPath = FPaths::ProjectDir() / TEXT("docs/data/runes.csv");
        FString RuneContent;
        if (!FFileHelper::LoadFileToString(RuneContent, *RuneCsvPath))
        {
            AddError(FString::Printf(TEXT("cannot read %s"), *RuneCsvPath));
            return false;
        }
        TArray<FString> RuneLines;
        RuneContent.ParseIntoArrayLines(RuneLines, true);
        if (RuneLines.Num() < 2)
        {
            AddError(TEXT("runes.csv has no data rows"));
            return false;
        }
        TestEqual(TEXT("runes.csv row count"), RuneLines.Num() - 1, 44);
        const TArray<FString> RuneHeader = DS::ParseCsvLine(RuneLines[0]);
        TestTrue(TEXT("runes.csv header has rune_id"), RuneHeader.Contains(TEXT("rune_id")));
        int32 ColumnCount = 0;
        const F1RuneScalarParity::FCsvColumn* Columns = F1RuneScalarParity::CsvColumns(ColumnCount);
        for (int32 c = 0; c < ColumnCount; ++c)
        {
            TestTrue(FString::Printf(TEXT("runes.csv header has %s"), Columns[c].Column),
                RuneHeader.Contains(Columns[c].Column));
        }
        const UEnum* RuneEnum = StaticEnum<ERuneId>();
        TSet<FString> SeenRuneIds;
        int32 RuneSchemaErrors = 0;
        for (int32 i = 1; i < RuneLines.Num(); ++i)
        {
            const TArray<FString> Cells = DS::ParseCsvLine(RuneLines[i]);
            if (Cells.Num() != RuneHeader.Num())
            {
                ++RuneSchemaErrors;
                AddError(FString::Printf(TEXT("runes.csv line %d: %d cells, expected %d"),
                    i + 1, Cells.Num(), RuneHeader.Num()));
                continue;
            }
            TMap<FString, FString> RuneRow;
            for (int32 c = 0; c < RuneHeader.Num(); ++c)
            {
                RuneRow.Add(RuneHeader[c], Cells[c]);
            }
            const FString RuneIdStr = RuneRow.FindRef(TEXT("rune_id"));
            const int64 EnumValue = RuneEnum->GetValueByNameString(RuneIdStr);
            if (EnumValue == INDEX_NONE || SeenRuneIds.Contains(RuneIdStr))
            {
                ++RuneSchemaErrors;
                AddError(FString::Printf(TEXT("runes.csv bad/duplicate rune_id %s"), *RuneIdStr));
                continue;
            }
            SeenRuneIds.Add(RuneIdStr);
            const TMap<FName, float> Expected =
                F1RuneScalarParity::ExpectedScalars(static_cast<ERuneId>(EnumValue));
            for (int32 c = 0; c < ColumnCount; ++c)
            {
                const FString Cell = RuneRow.FindRef(Columns[c].Column);
                if (Cell.IsEmpty() || !Cell.IsNumeric())
                {
                    ++RuneSchemaErrors;
                    AddError(FString::Printf(TEXT("runes.csv %s.%s not numeric"),
                        *RuneIdStr, Columns[c].Column));
                    continue;
                }
                const float ExpectedValue = Expected.FindRef(FName(Columns[c].Key));
                if (!DS::Near(FCString::Atof(*Cell), ExpectedValue))
                {
                    ++RuneSchemaErrors;
                    AddError(FString::Printf(TEXT("runes.csv %s.%s != RuneTuning"),
                        *RuneIdStr, Columns[c].Column));
                }
            }
        }
        TestEqual(TEXT("runes.csv covers all 44 ERuneId values"), SeenRuneIds.Num(), 44);
        TestEqual(TEXT("runes.csv schema errors"), RuneSchemaErrors, 0);
    }
    return true;
}

// strength = СЖАТИЕ (evidence: Granite 150 МПа ∈ 100–250, породы 5–218 МПа);
// tensile_strength пород 10–20 МПа (гранитный класс) и всегда < compressive.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataTensileVsCompressiveTest, "Game.Data.TensileVsCompressive",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDataTensileVsCompressiveTest::RunTest(const FString& Parameters)
{
    namespace DS = D5DataSchema;
    TArray<TMap<FString, FString>> Rows;
    TArray<FString> Header;
    FString Error;
    if (!DS::LoadCsv(Rows, Header, Error))
    {
        AddError(Error);
        return false;
    }

    int32 RockCount = 0;
    int32 BadRocks = 0;
    for (const TMap<FString, FString>& Row : Rows)
    {
        if (Row.FindRef(TEXT("category")) != TEXT("Rock"))
        {
            continue;
        }
        ++RockCount;
        const float Tensile = DS::Num(Row, TEXT("tensile_strength"));
        const float Compressive = DS::Num(Row, TEXT("strength"));
        if (!(Tensile > 0.f && Tensile < Compressive))
        {
            ++BadRocks;
            if (BadRocks <= 10)
            {
                AddError(FString::Printf(TEXT("%s: tensile %.2f not < compressive %.2f"),
                    *Row.FindRef(TEXT("id")), Tensile, Compressive));
            }
        }
    }
    TestTrue(TEXT("at least one Rock row"), RockCount >= 1);
    TestEqual(TEXT("rocks with tensile >= compressive"), BadRocks, 0);

    // Гранит: сжатие 150 МПа, растяжение в классе 10–20 МПа.
    const TMap<FString, FString>* Granite = DS::FindRow(Rows, TEXT("Granite"));
    TestNotNull(TEXT("Granite row present"), Granite);
    if (Granite)
    {
        const float Compressive = DS::Num(*Granite, TEXT("strength"));
        const float Tensile = DS::Num(*Granite, TEXT("tensile_strength"));
        TestTrue(TEXT("Granite compressive == 150 MPa"), DS::Near(Compressive, 150.f));
        TestTrue(TEXT("Granite tensile in [10, 20] MPa"), Tensile >= 10.f && Tensile <= 20.f);

        UMaterialData* Asset = DS::ImportRow(*Granite);
        TestNotNull(TEXT("Granite ImportFromRow accepted"), Asset);
        if (Asset)
        {
            TestTrue(TEXT("asset TensileStrength < CompressiveStrength"),
                Asset->TensileStrength > 0.f && Asset->TensileStrength < Asset->CompressiveStrength);
        }
    }
    return true;
}

// Органика (дерево), нагретая выше t_melt, НЕ переходит в Liquid: t_melt — точка
// разложения. Guard в FMaterialProfile (bNoLiquid) + флаг из ImportFromRow/ToProfile.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataOrganicDecomposesTest, "Game.Data.OrganicDecomposes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDataOrganicDecomposesTest::RunTest(const FString& Parameters)
{
    namespace DS = D5DataSchema;
    TArray<TMap<FString, FString>> Rows;
    TArray<FString> Header;
    FString Error;
    if (!DS::LoadCsv(Rows, Header, Error))
    {
        AddError(Error);
        return false;
    }

    const TMap<FString, FString>* Oak = DS::FindRow(Rows, TEXT("Oak"));
    TestNotNull(TEXT("Oak row present"), Oak);
    if (!Oak)
    {
        return false;
    }
    UMaterialData* Asset = DS::ImportRow(*Oak);
    TestNotNull(TEXT("Oak ImportFromRow accepted"), Asset);
    if (!Asset)
    {
        return false;
    }
    TestTrue(TEXT("Oak bDecomposesInsteadOfMelting"), Asset->bDecomposesInsteadOfMelting);

    FMaterialProfile Profile = Asset->ToProfile();
    TestTrue(TEXT("profile carries decomposition flag"), Profile.bDecomposesInsteadOfMelting);
    TestTrue(TEXT("initial phase Solid at 293 K"), Profile.Phase == EMaterialPhase::Solid);
    TestTrue(TEXT("Oak t_melt in decomposition range 500-650 K"),
        Profile.MeltingPoint_K >= 500.f && Profile.MeltingPoint_K <= 650.f);

    // Нагрев фиксированными порциями энергии выше точки разложения.
    const float Mass = 1.f;
    const float Cp = Profile.GetSpecificHeatForPhase(EMaterialPhase::Solid);
    const float QTotal = Cp * (Profile.MeltingPoint_K + 60.f) + Profile.LatentHeatFusion_JPerKg;
    bool bEverLiquid = false;
    for (int32 Step = 0; Step < 100; ++Step)
    {
        Profile.AddHeatEnergy(QTotal / 100.f, Mass);
        if (Profile.Phase == EMaterialPhase::Liquid)
        {
            bEverLiquid = true;
            break;
        }
    }
    TestFalse(TEXT("wood never becomes Liquid"), bEverLiquid);
    TestTrue(TEXT("temperature above decomposition point"), Profile.Temperature_K > Profile.MeltingPoint_K);
    TestTrue(TEXT("final phase Gas (pyrolysis, no liquid interval)"), Profile.Phase == EMaterialPhase::Gas);

    // Органика с t_melt=0 (959 строк датасета): точки разложения нет — остаётся Solid.
    const TMap<FString, FString>* NoMeltOrganic = nullptr;
    for (const TMap<FString, FString>& Row : Rows)
    {
        if (DS::HasCsvFlag(Row, TEXT("decomposes")) && DS::Num(Row, TEXT("t_melt")) <= 0.f)
        {
            NoMeltOrganic = &Row;
            break;
        }
    }
    TestNotNull(TEXT("organic row with t_melt=0 present"), NoMeltOrganic);
    if (NoMeltOrganic)
    {
        UMaterialData* NoMeltAsset = DS::ImportRow(*NoMeltOrganic);
        TestNotNull(TEXT("t_melt=0 organic ImportFromRow accepted"), NoMeltAsset);
        if (NoMeltAsset)
        {
            FMaterialProfile NoMeltProfile = NoMeltAsset->ToProfile();
            const float NoMeltCp = NoMeltProfile.GetSpecificHeatForPhase(EMaterialPhase::Solid);
            NoMeltProfile.AddHeatEnergy(NoMeltCp * 1000.f, Mass);
            TestTrue(TEXT("t_melt=0 organic stays Solid (never Liquid)"),
                NoMeltProfile.Phase == EMaterialPhase::Solid);
        }
    }

    // Канонические профили: дерево и плоть тоже разлагаются, а не плавятся.
    FMaterialProfile Wood = MakeWoodProfile();
    TestTrue(TEXT("MakeWoodProfile decomposition flag"), Wood.bDecomposesInsteadOfMelting);
    Wood.AddHeatEnergy(Wood.GetSpecificHeatForPhase(EMaterialPhase::Solid) * 700.f + 10000.f, Mass);
    TestTrue(TEXT("wood profile above 573 K not Liquid"), Wood.Phase != EMaterialPhase::Liquid);
    TestTrue(TEXT("wood profile temperature above melt"), Wood.Temperature_K > Wood.MeltingPoint_K);

    FMaterialProfile Flesh = MakeFleshProfile();
    TestTrue(TEXT("MakeFleshProfile decomposition flag"), Flesh.bDecomposesInsteadOfMelting);
    Flesh.AddHeatEnergy(Flesh.GetSpecificHeatForPhase(EMaterialPhase::Solid) * 400.f + 1000.f, Mass);
    TestTrue(TEXT("flesh profile above 333 K not Liquid"), Flesh.Phase != EMaterialPhase::Liquid);
    return true;
}

// Число ассетов = число строк CSV после регенерации. Прогоняется ПОСЛЕ
// реимпорта (generate_material_assets.py/commandlet); до реимпорта тест честно
// красный. Зависит от решения по 208 расхождениям имён (asset_name_reconciliation).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataReimportParityTest, "Game.Data.ReimportParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDataReimportParityTest::RunTest(const FString& Parameters)
{
    namespace DS = D5DataSchema;
    TArray<TMap<FString, FString>> Rows;
    TArray<FString> Header;
    FString Error;
    if (!DS::LoadCsv(Rows, Header, Error))
    {
        AddError(Error);
        return false;
    }

    TArray<const TMap<FString, FString>*> Importable;
    for (const TMap<FString, FString>& Row : Rows)
    {
        if (DS::IsImportable(Row))
        {
            Importable.Add(&Row);
        }
    }
    TestEqual(TEXT("importable CSV rows == CSV rows"), Importable.Num(), Rows.Num());

    FAssetRegistryModule& AssetRegistry =
        FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
    FARFilter Filter;
    Filter.ClassPaths.Add(UMaterialData::StaticClass()->GetClassPathName());
    Filter.PackagePaths.Add(TEXT("/Game/SangiusTerra/Data/Materials"));
    Filter.bRecursivePaths = true;
    TArray<FAssetData> Assets;
    AssetRegistry.Get().GetAssets(Filter, Assets);
    TestEqual(TEXT("material asset count == CSV (after reimport)"), Assets.Num(), Importable.Num());

    TMap<FName, FAssetData> ByName;
    int32 DuplicateNames = 0;
    for (const FAssetData& AssetData : Assets)
    {
        if (ByName.Contains(AssetData.AssetName))
        {
            ++DuplicateNames;
        }
        else
        {
            ByName.Add(AssetData.AssetName, AssetData);
        }
    }
    TestEqual(TEXT("duplicate asset names"), DuplicateNames, 0);

    // Скалярные поля: CSV-колонка -> поле ассета (обе стороны из одной строки CSV).
    struct FFieldCheck
    {
        const TCHAR* CsvKey;
        float UMaterialData::* Field;
    };
    static const FFieldCheck Checks[] = {
        { TEXT("density"), &UMaterialData::Density },
        { TEXT("t_melt"), &UMaterialData::MeltingPoint },
        { TEXT("t_boil"), &UMaterialData::BoilingPoint },
        { TEXT("specific_heat_solid"), &UMaterialData::SpecificHeatSolid },
        { TEXT("specific_heat_liquid"), &UMaterialData::SpecificHeatLiquid },
        { TEXT("specific_heat_gas"), &UMaterialData::SpecificHeatGas },
        { TEXT("latent_fusion"), &UMaterialData::LatentHeatFusion },
        { TEXT("latent_vaporization"), &UMaterialData::LatentHeatVaporization },
        { TEXT("young_modulus"), &UMaterialData::YoungModulus },
        { TEXT("thermal_expansion"), &UMaterialData::ThermalExpansion },
        { TEXT("dielectric_strength"), &UMaterialData::DielectricStrength },
        { TEXT("emissivity"), &UMaterialData::Emissivity },
        { TEXT("porosity"), &UMaterialData::Porosity },
        { TEXT("tensile_strength"), &UMaterialData::TensileStrength },
        { TEXT("activation_energy"), &UMaterialData::ActivationEnergy },
        { TEXT("strength"), &UMaterialData::CompressiveStrength },
        { TEXT("magic_cond"), &UMaterialData::MagicalConductivity },
    };

    int32 Mismatches = 0;
    for (const TMap<FString, FString>* Row : Importable)
    {
        const FString Id = Row->FindRef(TEXT("id"));
        const FAssetData* AssetData = ByName.Find(FName(*Id));
        if (!AssetData)
        {
            ++Mismatches;
            if (Mismatches <= 20)
            {
                AddError(FString::Printf(TEXT("missing asset for %s"), *Id));
            }
            continue;
        }
        UMaterialData* Asset = Cast<UMaterialData>(AssetData->GetAsset());
        if (!Asset)
        {
            ++Mismatches;
            if (Mismatches <= 20)
            {
                AddError(FString::Printf(TEXT("cannot load asset for %s"), *Id));
            }
            continue;
        }
        for (const FFieldCheck& Check : Checks)
        {
            if (!DS::Near(Asset->*(Check.Field), DS::Num(*Row, Check.CsvKey)))
            {
                ++Mismatches;
                if (Mismatches <= 20)
                {
                    AddError(FString::Printf(TEXT("%s.%s: asset %.6g != csv %s"),
                        *Id, Check.CsvKey, Asset->*(Check.Field), *Row->FindRef(Check.CsvKey)));
                }
            }
        }
        const bool bFlammable = Row->FindRef(TEXT("flammable")) == TEXT("1");
        if (Asset->bIsFlammable != bFlammable)
        {
            ++Mismatches;
            if (Mismatches <= 20)
            {
                AddError(FString::Printf(TEXT("%s.flammable mismatch"), *Id));
            }
        }
        const bool bDecomposes = DS::HasCsvFlag(*Row, TEXT("decomposes"));
        if (Asset->bDecomposesInsteadOfMelting != bDecomposes)
        {
            ++Mismatches;
            if (Mismatches <= 20)
            {
                AddError(FString::Printf(TEXT("%s.decomposes mismatch"), *Id));
            }
        }
    }
    TestEqual(TEXT("asset/CSV field mismatches"), Mismatches, 0);
    return true;
}
