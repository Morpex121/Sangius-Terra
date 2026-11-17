#include "MaterialData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"
#include "Misc/AutomationTest.h"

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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialImportInventoryTest, "Game.Data.MaterialImport", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialImportInventoryTest::RunTest(const FString&)
{
    const TArray<FAssetData> Assets = MaterialAssets();
    TestEqual(TEXT("CSV material asset count"), Assets.Num(), 4400);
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
