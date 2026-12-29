// Feature 11 (material-visual-4402): C++ authoring gate. Authors the ST masters
// (Tint contract is mandatory for char/incandescence MIDs), generates a SAMPLE of
// MI_ST_<Id> across categories (the full 5286 run is the headless utility path,
// NOT this test), and asserts per-material parameters DIFFER by profile and the
// parent routes by category. Idempotency: a second sample run skips everything.
// Unity-build discipline (AGENTS §3): MatVisAuthTest prefix, no file-scope using.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR

#include "MaterialVisualAuthor.h"
#include "MaterialEditingLibrary.h"
#include "Data/MaterialData.h"
#include "Data/MaterialVisualResolver.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectGlobals.h"

namespace MatVisAuthTest
{
    // Real materials.csv ids spanning every derive branch: metals (Metallic=1),
    // non-metals (elec/porosity-driven), gangue-tinted Ore, school-glow MagicOre/
    // MagicAlloy, all five glass categories, organics. Verified present in CSV.
    static const TCHAR* MatVisAuthSampleIds[] = {
        TEXT("Iron"), TEXT("Copper"), TEXT("BronzeArsenic"), TEXT("VolcanicIridium"),
        TEXT("Azurite"), TEXT("Anchorite"), TEXT("Granite"), TEXT("Basalt"),
        TEXT("Clay"), TEXT("Oak"), TEXT("Apricotwood"), TEXT("Jute"), TEXT("Velvet"),
        TEXT("Wine"), TEXT("Water"), TEXT("Quartz"), TEXT("Amethyst"),
        TEXT("Borosilicate"), TEXT("Azoth"), TEXT("StarFern"), TEXT("DemonHide")
    };

    static const TCHAR* MatVisAuthVisualDir = TEXT("/Game/SangiusTerra/Materials/Visuals");

    static UObject* MatVisAuthLoad(UClass* Class, const FString& ObjectPath)
    {
        return StaticLoadObject(Class, nullptr, *ObjectPath, nullptr, LOAD_Quiet | LOAD_NoWarn);
    }

    static UMaterialData* MatVisAuthLoadData(FName Id)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        FARFilter Filter;
        Filter.ClassPaths.Add(UMaterialData::StaticClass()->GetClassPathName());
        Filter.PackagePaths.Add(FName(TEXT("/Game/SangiusTerra/Data/Materials")));
        Filter.bRecursivePaths = true;
        TArray<FAssetData> Assets;
        Module.Get().GetAssets(Filter, Assets);
        for (const FAssetData& AssetData : Assets)
        {
            if (AssetData.AssetName == Id)
            {
                return Cast<UMaterialData>(AssetData.GetAsset());
            }
        }
        return nullptr;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialVisualAuthoringTest, "Game.Data.MaterialVisualAuthoring",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialVisualAuthoringTest::RunTest(const FString& Parameters)
{
    // --- Masters: authored, compiled, full parameter contract (Tint mandatory) --
    TestTrue(TEXT("AuthorMasters succeeds"), UMaterialVisualAuthor::AuthorMasters());
    UMaterial* Opaque = Cast<UMaterial>(MatVisAuthTest::MatVisAuthLoad(UMaterial::StaticClass(),
        TEXT("/Game/SangiusTerra/Materials/Visuals/M_ST_Master.M_ST_Master")));
    UMaterial* Glass = Cast<UMaterial>(MatVisAuthTest::MatVisAuthLoad(UMaterial::StaticClass(),
        TEXT("/Game/SangiusTerra/Materials/Visuals/M_ST_Glass.M_ST_Glass")));
    TestNotNull(TEXT("M_ST_Master exists"), Opaque);
    TestNotNull(TEXT("M_ST_Glass exists"), Glass);
    if (!Opaque || !Glass)
    {
        return false;
    }
    TestTrue(TEXT("M_ST_Master is opaque"), Opaque->BlendMode == BLEND_Opaque);
    TestTrue(TEXT("M_ST_Glass is translucent"), Glass->BlendMode == BLEND_Translucent);
    for (UMaterial* Master : { Opaque, Glass })
    {
        TArray<FName> Scalars, Vectors;
        UMaterialEditingLibrary::GetScalarParameterNames(Master, Scalars);
        UMaterialEditingLibrary::GetVectorParameterNames(Master, Vectors);
        const FString Name = Master->GetName();
        TestTrue(FString::Printf(TEXT("%s exposes Tint (char/incandescence hook)"), *Name),
            Vectors.Contains(FName(TEXT("Tint"))));
        TestTrue(FString::Printf(TEXT("%s exposes EmissiveColor"), *Name),
            Vectors.Contains(FName(TEXT("EmissiveColor"))));
        for (const TCHAR* Scalar : { TEXT("Metallic"), TEXT("Roughness"), TEXT("EmissiveStrength") })
        {
            TestTrue(FString::Printf(TEXT("%s exposes %s"), *Name, Scalar),
                Scalars.Contains(FName(Scalar)));
        }
    }
    // Texture-free masters (decisive SM6 fix): NO texture parameters on either
    // master. Per-material surface textures live on the MI_ST overrides below.
    TArray<FName> OpaqueTextures, GlassTextures, GlassScalars;
    UMaterialEditingLibrary::GetTextureParameterNames(Opaque, OpaqueTextures);
    UMaterialEditingLibrary::GetTextureParameterNames(Glass, GlassTextures);
    UMaterialEditingLibrary::GetScalarParameterNames(Glass, GlassScalars);
    TestEqual(TEXT("M_ST_Master is texture-free (no texture params)"), OpaqueTextures.Num(), 0);
    TestEqual(TEXT("M_ST_Glass is texture-free (no texture params)"), GlassTextures.Num(), 0);
    TestTrue(TEXT("M_ST_Glass exposes Opacity"), GlassScalars.Contains(FName(TEXT("Opacity"))));

    // --- Sample generation across categories (NOT the full 5286) ---------------
    TArray<FName> SampleIds;
    for (const TCHAR* Id : MatVisAuthTest::MatVisAuthSampleIds)
    {
        SampleIds.Add(FName(Id));
    }
    const int32 FirstRun = UMaterialVisualAuthor::GenerateVisualsForIds(SampleIds);
    TestTrue(TEXT("sample generation succeeds"), FirstRun >= 0);
    if (FirstRun < 0)
    {
        return false;
    }

    // --- Per-instance: parent by category, per-profile params DIFFER -----------
    TSet<FString> DistinctTints;
    float IronMetallic = -1.0f, OakMetallic = -1.0f;
    float GraniteRoughness = -1.0f, ClayRoughness = -1.0f;
    FLinearColor IronTint = FLinearColor::Black, CopperTint = FLinearColor::Black;
    for (const FName Id : SampleIds)
    {
        UMaterialData* Data = MatVisAuthTest::MatVisAuthLoadData(Id);
        TestNotNull(FString::Printf(TEXT("%s data asset loads"), *Id.ToString()), Data);
        if (!Data)
        {
            continue;
        }
        const bool bGlass = UMaterialVisualResolver::IsGlassCategory(Data->Category);
        const FString InstancePath = FString(MatVisAuthTest::MatVisAuthVisualDir)
            + TEXT("/MI_ST_") + Id.ToString() + TEXT(".MI_ST_") + Id.ToString();
        UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(
            MatVisAuthTest::MatVisAuthLoad(UMaterialInstanceConstant::StaticClass(), InstancePath));
        TestNotNull(FString::Printf(TEXT("MI_ST_%s exists"), *Id.ToString()), Instance);
        if (!Instance)
        {
            continue;
        }
        TestTrue(*FString::Printf(TEXT("MI_ST_%s parent routes by category (%s)"), *Id.ToString(), *Data->Category.ToString()),
            Instance->Parent == (bGlass ? Glass : Opaque));
        const float Metallic = UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(Instance, FName(TEXT("Metallic")));
        const float Roughness = UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(Instance, FName(TEXT("Roughness")));
        const FLinearColor Tint = UMaterialEditingLibrary::GetMaterialInstanceVectorParameterValue(Instance, FName(TEXT("Tint")));
        DistinctTints.Add(Tint.ToString());
        if (bGlass)
        {
            TestTrue(FString::Printf(TEXT("MI_ST_%s overrides Opacity"), *Id.ToString()),
                UMaterialEditingLibrary::IsMaterialInstanceParameterOverridden(Instance, FName(TEXT("Opacity"))));
            TestTrue(FString::Printf(TEXT("MI_ST_%s glass Metallic is 0"), *Id.ToString()),
                FMath::IsNearlyEqual(Metallic, 0.0f));
        }
        if (Id == FName(TEXT("Iron"))) { IronMetallic = Metallic; IronTint = Tint; }
        if (Id == FName(TEXT("Copper"))) { CopperTint = Tint; }
        if (Id == FName(TEXT("Oak"))) { OakMetallic = Metallic; }
        if (Id == FName(TEXT("Granite"))) { GraniteRoughness = Roughness; }
        if (Id == FName(TEXT("Clay"))) { ClayRoughness = Roughness; }
        if (Id == FName(TEXT("Anchorite")))
        {
            // MagicOre school glow x MagicalConductivity (0.7 -> 0.35).
            const float Glow = UMaterialEditingLibrary::GetMaterialInstanceScalarParameterValue(Instance, FName(TEXT("EmissiveStrength")));
            TestTrue(TEXT("MagicOre Anchorite has school glow"), Glow > 0.0f);
        }
    }
    TestTrue(TEXT("Metal Iron is fully metallic"), FMath::IsNearlyEqual(IronMetallic, 1.0f));
    TestTrue(TEXT("Wood Oak is not metallic"), OakMetallic >= 0.0f && OakMetallic < 0.5f);
    TestFalse(TEXT("per-material Tint differs (Iron vs Copper, same category)"),
        IronTint.Equals(CopperTint, 1e-4f));
    TestFalse(TEXT("per-material Roughness differs by Porosity (Granite vs Clay)"),
        FMath::IsNearlyEqual(GraniteRoughness, ClayRoughness, 1e-3f));
    TestTrue(FString::Printf(TEXT("Tint variety across %d samples (>= 15 distinct)"), SampleIds.Num()),
        DistinctTints.Num() >= 15);

    // --- Texture pick parity: with a Metal pool present, at least one metal MI --
    // carries a surface/pack BaseColor or Normal override (hash pick, not generic).
    if (UMaterialVisualResolver::Get().GetCategoryPool(FName(TEXT("Metal"))).Num() > 0)
    {
        bool bAnyTexture = false;
        for (const TCHAR* MetalId : { TEXT("Iron"), TEXT("Copper") })
        {
            const FString Path = FString(MatVisAuthTest::MatVisAuthVisualDir)
                + TEXT("/MI_ST_") + MetalId + TEXT(".MI_ST_") + MetalId;
            UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(
                MatVisAuthTest::MatVisAuthLoad(UMaterialInstanceConstant::StaticClass(), Path));
            if (Instance && (UMaterialEditingLibrary::IsMaterialInstanceParameterOverridden(Instance, FName(TEXT("BaseColorTexture")))
                || UMaterialEditingLibrary::IsMaterialInstanceParameterOverridden(Instance, FName(TEXT("NormalTexture")))))
            {
                bAnyTexture = true;
            }
        }
        TestTrue(TEXT("metal MIs carry hash-picked surface textures"), bAnyTexture);
    }

    // --- Idempotency: correct-parent instances are skipped on the second run ---
    const int32 SecondRun = UMaterialVisualAuthor::GenerateVisualsForIds(SampleIds);
    TestEqual(TEXT("second sample run skips all (idempotent)"), SecondRun, 0);
    return true;
}

#endif // WITH_EDITOR
