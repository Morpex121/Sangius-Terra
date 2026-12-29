#include "MaterialData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
    TArray<FAssetData> MaterialAssets()
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        FARFilter Filter;
        Filter.PackagePaths.Add(TEXT("/Game/SangiusTerra/Data/Materials"));
        Filter.ClassPaths.Add(UMaterialData::StaticClass()->GetClassPathName());
        Filter.bRecursivePaths = true;
        TArray<FAssetData> Result;
        Module.Get().GetAssets(Filter, Result);
        return Result;
    }

    // Local CSV reader (MatDataTests prefix: the unity blob shares names between
    // files). The catalog size comes from docs/data/materials.csv, never a literal.
    TArray<FString> MatDataTestsParseCsvLine(const FString& Line)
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
                    if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"')) { Cur += TEXT('"'); ++i; }
                    else { bInQuotes = false; }
                }
                else { Cur += C; }
            }
            else if (C == TEXT('"')) { bInQuotes = true; }
            else if (C == TEXT(',')) { Out.Add(Cur); Cur.Empty(); }
            else { Cur += C; }
        }
        Out.Add(Cur);
        return Out;
    }

    bool MatDataTestsLoadCsvIds(TSet<FString>& OutIds, TArray<FString>& OutOrder, FString& OutError)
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
            OutError = TEXT("materials.csv has no data rows");
            return false;
        }
        const TArray<FString> Header = MatDataTestsParseCsvLine(Lines[0]);
        const int32 IdColumn = Header.IndexOfByKey(TEXT("id"));
        if (IdColumn == INDEX_NONE)
        {
            OutError = TEXT("materials.csv header has no id column");
            return false;
        }
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            const TArray<FString> Cells = MatDataTestsParseCsvLine(Lines[i]);
            if (Cells.Num() != Header.Num())
            {
                OutError = FString::Printf(TEXT("materials.csv line %d: %d cells, expected %d"),
                    i + 1, Cells.Num(), Header.Num());
                return false;
            }
            const FString Id = Cells[IdColumn];
            if (Id.IsEmpty())
            {
                OutError = FString::Printf(TEXT("materials.csv line %d: empty id"), i + 1);
                return false;
            }
            if (OutIds.Contains(Id))
            {
                OutError = FString::Printf(TEXT("materials.csv duplicate id %s"), *Id);
                return false;
            }
            OutIds.Add(Id);
            OutOrder.Add(Id);
        }
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialImportInventoryTest, "Game.Data.MaterialImport", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialImportInventoryTest::RunTest(const FString&)
{
    const TArray<FAssetData> Assets = MaterialAssets();
    // CSV is the source of truth: the expected count and the id set derive from it.
    TSet<FString> CsvIds;
    TArray<FString> CsvOrder;
    FString Error;
    if (!MatDataTestsLoadCsvIds(CsvIds, CsvOrder, Error))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("CSV has material rows"), CsvIds.Num() > 0);
    TestEqual(TEXT("CSV material asset count"), Assets.Num(), CsvIds.Num());

    TSet<FString> AssetIds;
    for (const FAssetData& AssetData : Assets)
    {
        AssetIds.Add(AssetData.AssetName.ToString());
    }

    TArray<FString> MissingIds;
    for (const FString& Id : CsvOrder)
    {
        if (!AssetIds.Contains(Id))
        {
            MissingIds.Add(Id);
        }
    }
    if (MissingIds.Num() > 0)
    {
        FString First;
        for (int32 Index = 0; Index < MissingIds.Num() && Index < 5; ++Index)
        {
            First += (Index > 0 ? TEXT(", ") : TEXT("")) + MissingIds[Index];
        }
        AddError(FString::Printf(TEXT("%d CSV ids have no asset (first %d: %s)"),
            MissingIds.Num(), FMath::Min(MissingIds.Num(), 5), *First));
    }
    TestEqual(TEXT("CSV ids without an asset"), MissingIds.Num(), 0);

    TArray<FString> ExtraIds;
    for (const FString& AssetId : AssetIds)
    {
        if (!CsvIds.Contains(AssetId))
        {
            ExtraIds.Add(AssetId);
        }
    }
    if (ExtraIds.Num() > 0)
    {
        FString First;
        for (int32 Index = 0; Index < ExtraIds.Num() && Index < 5; ++Index)
        {
            First += (Index > 0 ? TEXT(", ") : TEXT("")) + ExtraIds[Index];
        }
        AddError(FString::Printf(TEXT("%d assets have no CSV id (first %d: %s)"),
            ExtraIds.Num(), FMath::Min(ExtraIds.Num(), 5), *First));
    }
    TestEqual(TEXT("assets without a CSV id"), ExtraIds.Num(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialImportFieldsTest, "Game.Data.MaterialFields", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialImportFieldsTest::RunTest(const FString&)
{
    UMaterialData* Fixture = NewObject<UMaterialData>();
    TMap<FString, FString> Row;
    Row.Add(TEXT("id"), TEXT("test-material"));
    Row.Add(TEXT("name"), TEXT("Test Material"));
    Row.Add(TEXT("category"), TEXT("metals"));
    Row.Add(TEXT("phystype"), TEXT("Metal"));
    Row.Add(TEXT("density"), TEXT("7850"));
    Row.Add(TEXT("t_melt"), TEXT("1811"));
    Row.Add(TEXT("t_boil"), TEXT("3134"));
    Row.Add(TEXT("proc"), TEXT("ColdForge"));
    Row.Add(TEXT("flags"), TEXT("inert|paramagnetic|edible"));
    Row.Add(TEXT("aff1"), TEXT("Fire"));
    Row.Add(TEXT("aff1v"), TEXT("0.25"));
    Row.Add(TEXT("lifedrain"), TEXT("2.5"));
    TestTrue(TEXT("row imports"), UMaterialData::ImportFromRow(Fixture, Row));
    TestEqual(TEXT("material id"), Fixture->MaterialId, FName(TEXT("test-material")));
    TestEqual(TEXT("density"), Fixture->Density, 7850.0f);
    TestEqual(TEXT("processing constraint"), Fixture->ProcessingConstraint, EProcessingConstraint::ColdForge);
    TestTrue(TEXT("inert flag"), Fixture->bMagicallyInert);
    TestTrue(TEXT("paramagnetic flag"), Fixture->bParamagnetic);
    TestTrue(TEXT("edible flag"), Fixture->bEdible);
    TestEqual(TEXT("fire affinity"), Fixture->GetAffinity(EElement::Fire), 0.25f);
    TestEqual(TEXT("life drain"), Fixture->LifeDrain, 2.5f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialImportExclusionsTest, "Game.Data.MaterialExclusions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialImportExclusionsTest::RunTest(const FString&)
{
    for (const FAssetData& Asset : MaterialAssets())
    {
        const FString Name = Asset.AssetName.ToString();
        TestFalse(FString::Printf(TEXT("excluded asset %s"), *Name), Name == TEXT("DragonBlood") || Name == TEXT("AldrinsStaff") || Name.StartsWith(TEXT("Relic")) || Name == TEXT("VoidseedFlower"));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialImportCapabilitiesTest, "Game.Data.MaterialCapabilities", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialImportCapabilitiesTest::RunTest(const FString&)
{
    // MAT-R3: reaction capabilities come from data columns/flags, not names.
    TMap<FString, FString> Metal;
    Metal.Add(TEXT("id"), TEXT("cap-metal"));
    Metal.Add(TEXT("phystype"), TEXT("Metal"));
    Metal.Add(TEXT("category"), TEXT("Metal"));
    Metal.Add(TEXT("flags"), TEXT("oxidizes"));
    Metal.Add(TEXT("flammable"), TEXT("0"));
    Metal.Add(TEXT("magic_cond"), TEXT("0.3"));
    Metal.Add(TEXT("brittle_response"), TEXT("DecreasesWhenHeated"));
    UMaterialData* MetalAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("metal row imports"), UMaterialData::ImportFromRow(MetalAsset, Metal));
    TestTrue(TEXT("metal oxidizes by flag"), MetalAsset->bCanOxidize);
    TestFalse(TEXT("metal not flammable"), MetalAsset->bIsFlammable);
    TestTrue(TEXT("metal magic conductivity"), FMath::IsNearlyEqual(MetalAsset->MagicalConductivity, 0.3f));
    TestEqual(TEXT("metal brittle response"), MetalAsset->BrittlenessResponse, EBrittlenessResponse::DecreasesWhenHeated);

    TMap<FString, FString> Wood;
    Wood.Add(TEXT("id"), TEXT("cap-wood"));
    Wood.Add(TEXT("phystype"), TEXT("Wood"));
    Wood.Add(TEXT("category"), TEXT("Wood"));
    Wood.Add(TEXT("flags"), TEXT("chars"));
    Wood.Add(TEXT("flammable"), TEXT("1"));
    UMaterialData* WoodAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("wood row imports"), UMaterialData::ImportFromRow(WoodAsset, Wood));
    TestTrue(TEXT("wood flammable from column"), WoodAsset->bIsFlammable);
    TestTrue(TEXT("wood chars by flag"), WoodAsset->bCharsWhenHeated);
    TestFalse(TEXT("wood does not oxidize"), WoodAsset->bCanOxidize);

    TMap<FString, FString> Water;
    Water.Add(TEXT("id"), TEXT("cap-water"));
    Water.Add(TEXT("phystype"), TEXT("Water"));
    Water.Add(TEXT("category"), TEXT("Liquid"));
    Water.Add(TEXT("flags"), TEXT("freezable"));
    UMaterialData* WaterAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("water row imports"), UMaterialData::ImportFromRow(WaterAsset, Water));
    TestTrue(TEXT("water freezable by flag"), WaterAsset->bIsFreezable);

    // A name alone grants nothing: an Iron-named row without the flag does not oxidize.
    TMap<FString, FString> Named;
    Named.Add(TEXT("id"), TEXT("Iron"));
    Named.Add(TEXT("phystype"), TEXT("Stone"));
    UMaterialData* NamedAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("named row imports"), UMaterialData::ImportFromRow(NamedAsset, Named));
    TestFalse(TEXT("Iron name without flag does not oxidize"), NamedAsset->bCanOxidize);
    TestFalse(TEXT("no flammable column means not flammable"), NamedAsset->bIsFlammable);

    // Soil/Food rows mirror the expanded-variant shape (proc None, valid aff schools).
    TMap<FString, FString> Soil;
    Soil.Add(TEXT("id"), TEXT("cap-soil"));
    Soil.Add(TEXT("phystype"), TEXT("Soil"));
    Soil.Add(TEXT("category"), TEXT("Soil"));
    Soil.Add(TEXT("flags"), TEXT("cracks_frozen"));
    UMaterialData* SoilAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("soil minimal row imports"), UMaterialData::ImportFromRow(SoilAsset, Soil));
    TestTrue(TEXT("soil cracks when frozen"), SoilAsset->bCracksWhenFrozen);

    TMap<FString, FString> SoilProc = Soil;
    SoilProc.Add(TEXT("proc"), TEXT("None"));
    UMaterialData* SoilProcAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("soil row with proc None imports"), UMaterialData::ImportFromRow(SoilProcAsset, SoilProc));

    TMap<FString, FString> SoilAff = Soil;
    SoilAff.Add(TEXT("aff1"), TEXT("Nature"));
    SoilAff.Add(TEXT("aff1v"), TEXT("0.7"));
    UMaterialData* SoilAffAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("soil row with aff Nature imports"), UMaterialData::ImportFromRow(SoilAffAsset, SoilAff));

    TMap<FString, FString> Food;
    Food.Add(TEXT("id"), TEXT("cap-food"));
    Food.Add(TEXT("phystype"), TEXT("Food"));
    Food.Add(TEXT("category"), TEXT("Food"));
    Food.Add(TEXT("flags"), TEXT("edible|chars"));
    Food.Add(TEXT("flammable"), TEXT("1"));
    UMaterialData* FoodAsset = NewObject<UMaterialData>();
    TestTrue(TEXT("food row imports"), UMaterialData::ImportFromRow(FoodAsset, Food));
    TestTrue(TEXT("food edible preserved"), FoodAsset->bEdible);
    TestTrue(TEXT("food chars"), FoodAsset->bCharsWhenHeated);
    TestTrue(TEXT("food flammable"), FoodAsset->bIsFlammable);
    return true;
}
