// Feature 11 (material-visual): resolver contract test.
// Parity-style: every sampled material id across categories must resolve to a
// NON-default visual (never an engine default material), the per-profile MI_ST_<Id>
// must win once generated, and absent MI/unknown ids must fall back gracefully.
// Owner enrichment: without MI_ST, ids resolve to a Twinmotion/owner-pack PBR
// surface picked by FNV-1a hash(id) from the category pool (Twinmotion + supplement
// packs: Substance wood, AdvancedRealisticGlass, GrassMat) — different ids in the
// same category MUST land on DIFFERENT surfaces (variety), deterministically across
// ClearCache.
// Green BEFORE the generator runs (Twinmotion pools + pack fallbacks exist in
// Content) and stays green after (MI/master steps take precedence). No
// UMaterialData schema change (v1).
// Unity-build discipline (AGENTS §3): MatVisTest prefix, no file-scope using.

#include "Misc/AutomationTest.h"
#include "MaterialVisualResolver.h"
#include "MaterialData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"
#include "UObject/UObjectGlobals.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace MatVisTest
{
    struct FSample
    {
        const TCHAR* Id;
        const TCHAR* Category;
        bool bFamilySpecific; // a pack fallback exists in Content for this category
    };

    // Category list is read from docs/data/materials.csv (distinct values). No
    // count is pinned; a new category shows up automatically. Local parser uses
    // the MatVis prefix so the unity blob cannot collide with other files.
    static TArray<FString> MatVisParseCsvLine(const FString& Line)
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

    static bool MatVisLoadCsvCategories(TArray<FString>& OutCategories, FString& OutError)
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
        const TArray<FString> Header = MatVisParseCsvLine(Lines[0]);
        const int32 CategoryColumn = Header.IndexOfByKey(TEXT("category"));
        if (CategoryColumn == INDEX_NONE)
        {
            OutError = TEXT("materials.csv header has no category column");
            return false;
        }
        TSet<FString> Seen;
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            const TArray<FString> Cells = MatVisParseCsvLine(Lines[i]);
            if (Cells.Num() != Header.Num())
            {
                OutError = FString::Printf(TEXT("materials.csv line %d: %d cells, expected %d"),
                    i + 1, Cells.Num(), Header.Num());
                return false;
            }
            const FString Category = Cells[CategoryColumn];
            if (!Category.IsEmpty() && !Seen.Contains(Category))
            {
                Seen.Add(Category);
                OutCategories.Add(Category);
            }
        }
        return true;
    }

    // Real materials.csv ids (Iron/Copper Metal, Oak Wood, Granite/Basalt Rock,
    // Water Liquid, Quartz Crystal, Amethyst Gem, Wine Food).
    static const FSample MatVisSamples[] = {
        { TEXT("Iron"), TEXT("Metal"), true },
        { TEXT("Copper"), TEXT("Metal"), true },
        { TEXT("Oak"), TEXT("Wood"), true },
        { TEXT("Granite"), TEXT("Rock"), true },
        { TEXT("Basalt"), TEXT("Rock"), true },
        { TEXT("Water"), TEXT("Liquid"), true },
        { TEXT("Quartz"), TEXT("Crystal"), false },
        { TEXT("Amethyst"), TEXT("Gem"), false },
        { TEXT("Wine"), TEXT("Food"), true },
    };


    // Hash-variety samples: real materials.csv ids whose FNV-1a picks were verified
    // collision-free offline against the sorted Twinmotion+pack pools (Metal 37,
    // Rock 124, Soil 76, Wood 61 surfaces; owner packs added 2026-11-24). Wood
    // Oak/Apricotwood now pick Substance wood surfaces — variety spans both sources.
    // Post-generator the per-id MI_ST_* wins and is unique per id, so the
    // distinctness assertion holds in both states.
    static const TCHAR* MatVisMetalVariety[] = {
        TEXT("Iron"), TEXT("Copper"), TEXT("Gold"), TEXT("Silver"), TEXT("Tin"), TEXT("Lead")
    };
    static const TCHAR* MatVisRockVariety[] = {
        TEXT("Granite"), TEXT("Basalt"), TEXT("Siltstone"), TEXT("Amphibolite"),
        TEXT("Anorthosite"), TEXT("Mudstone")
    };
    static const TCHAR* MatVisSoilVariety[] = {
        TEXT("Clay"), TEXT("Loam"), TEXT("Permafrost"), TEXT("VolcanicAsh")
    };
    static const TCHAR* MatVisWoodVariety[] = {
        TEXT("Oak"), TEXT("Apricotwood"), TEXT("Quincewood")
    };

    static bool MatVisTwinmotionAvailable()
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        FARFilter Filter;
        Filter.ClassPaths.Add(UMaterialInterface::StaticClass()->GetClassPathName());
        Filter.bRecursiveClasses = true;
        Filter.PackagePaths.Add(FName(TEXT("/Game/TwinmotionMaterials/Materials")));
        Filter.bRecursivePaths = true;
        TArray<FAssetData> Assets;
        Module.Get().GetAssets(Filter, Assets);
        for (const FAssetData& AssetData : Assets)
        {
            if (AssetData.AssetName.ToString().StartsWith(TEXT("MI_")))
            {
                return true;
            }
        }
        return false;
    }

    // Pool roots: Twinmotion + owner-added supplement packs (2026-11-24). A hash
    // pick may land in ANY of them; the contract is "concrete pool surface", not
    // "Twinmotion specifically" (packs supplement, never replace).
    static bool MatVisIsPoolSurface(const FString& Path)
    {
        return Path.StartsWith(TEXT("/Game/TwinmotionMaterials/Materials/"))
            || Path.StartsWith(TEXT("/Game/Substance_Materials_Vol1_Wood/Materials/"))
            || Path.StartsWith(TEXT("/Game/AdvancedRealisticGlass/Materials/"))
            || Path.StartsWith(TEXT("/Game/GrassMat/Materials/"));
    }

    static bool MatVisPackAvailable(const TCHAR* PackDir, const TCHAR* NamePrefix)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        FARFilter Filter;
        Filter.ClassPaths.Add(UMaterialInterface::StaticClass()->GetClassPathName());
        Filter.bRecursiveClasses = true;
        Filter.PackagePaths.Add(FName(PackDir));
        Filter.bRecursivePaths = true;
        TArray<FAssetData> Assets;
        Module.Get().GetAssets(Filter, Assets);
        for (const FAssetData& AssetData : Assets)
        {
            if (AssetData.AssetName.ToString().StartsWith(NamePrefix))
            {
                return true;
            }
        }
        return false;
    }

    static UMaterialInterface* MatVisLoad(const TCHAR* ObjectPath)
    {
        return Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr,
            ObjectPath, nullptr, LOAD_Quiet | LOAD_NoWarn));
    }

    static bool MatVisIsEngineDefault(const UMaterialInterface* Visual)
    {
        if (!Visual)
        {
            return false;
        }
        const FString Path = Visual->GetPathName();
        return Path.StartsWith(TEXT("/Engine/"));
    }

    static bool MatVisHasGeneratedInstance(FName MaterialId)
    {
        FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
        FARFilter Filter;
        Filter.ClassPaths.Add(UMaterialInterface::StaticClass()->GetClassPathName());
        Filter.bRecursiveClasses = true;
        Filter.PackagePaths.Add(FName(TEXT("/Game/SangiusTerra/Materials/Visuals")));
        Filter.bRecursivePaths = true;
        TArray<FAssetData> Assets;
        Module.Get().GetAssets(Filter, Assets);
        const FName Expected = FName(TEXT("MI_ST_") + MaterialId.ToString());
        for (const FAssetData& AssetData : Assets)
        {
            if (AssetData.AssetName == Expected)
            {
                return true;
            }
        }
        return false;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialVisualResolverTest, "Game.Data.MaterialVisualResolver",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialVisualResolverTest::RunTest(const FString& Parameters)
{
    UMaterialVisualResolver& Resolver = UMaterialVisualResolver::Get();
    Resolver.ClearCache();

    UMaterialInterface* ProjectDefault = MatVisTest::MatVisLoad(TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone"));
    TestNotNull(TEXT("project default M_Stone exists"), ProjectDefault);

    // --- Sample ids across categories: non-default visual, cache identity ------
    for (const MatVisTest::FSample& Sample : MatVisTest::MatVisSamples)
    {
        const FName Id(Sample.Id);
        UMaterialInterface* Visual = Resolver.GetVisualMaterial(Id);
        TestNotNull(FString::Printf(TEXT("%s resolves a visual"), Sample.Id), Visual);
        if (!Visual)
        {
            continue;
        }
        TestFalse(FString::Printf(TEXT("%s visual is not an engine default"), Sample.Id),
            MatVisTest::MatVisIsEngineDefault(Visual));
        if (Sample.bFamilySpecific)
        {
            // Metal/Wood/Rock/Liquid/Food have a family pack (or master/MI) — the
            // generic M_Stone default would mean the category routing is broken.
            TestFalse(FString::Printf(TEXT("%s visual is family-specific, not generic default"), Sample.Id),
                Visual == ProjectDefault);
        }
        // MI precedence: once the generator has run, MI_ST_<Id> MUST win.
        if (MatVisTest::MatVisHasGeneratedInstance(Id))
        {
            TestEqual(FString::Printf(TEXT("%s resolves its MI_ST instance"), Sample.Id),
                Visual->GetFName(), FName(FString(TEXT("MI_ST_")) + Sample.Id));
        }
        // Cache: second call returns the identical object.
        TestTrue(FString::Printf(TEXT("%s cached visual identity"), Sample.Id),
            Resolver.GetVisualMaterial(Id) == Visual);
    }

    // --- Every CSV category routes to a non-default visual ---------------------
    // The category list comes from docs/data/materials.csv; no count is pinned.
    TArray<FString> CsvCategories;
    FString CsvError;
    if (!MatVisTest::MatVisLoadCsvCategories(CsvCategories, CsvError))
    {
        AddError(CsvError);
        return false;
    }
    for (const FString& Category : CsvCategories)
    {
        UMaterialInterface* Visual = Resolver.GetVisualMaterialForCategory(FName(*Category));
        TestNotNull(FString::Printf(TEXT("category %s resolves a visual (add pool mapping in MatVisPoolFolders)"), *Category), Visual);
        if (Visual)
        {
            TestFalse(FString::Printf(TEXT("category %s visual is not an engine default (add pool mapping in MatVisPoolFolders)"), *Category),
                MatVisTest::MatVisIsEngineDefault(Visual));
        }
    }

    // --- Graceful fallback: unknown id / unknown category / null data ----------
    UMaterialInterface* Unknown = Resolver.GetVisualMaterial(FName(TEXT("MatVisNoSuchMaterialId")));
    TestNotNull(TEXT("unknown id falls back gracefully"), Unknown);
    TestFalse(TEXT("unknown id fallback is not an engine default"), MatVisTest::MatVisIsEngineDefault(Unknown));
    UMaterialInterface* UnknownCategory = Resolver.GetVisualMaterialForCategory(FName(TEXT("MatVisNoSuchCategory")));
    TestNotNull(TEXT("unknown category falls back gracefully"), UnknownCategory);
    TestNotNull(TEXT("null data falls back gracefully"), Resolver.GetVisualMaterialForData(nullptr));

    // --- Data-asset routing: category comes from UMaterialData, no registry -----
    UMaterialData* Fixture = NewObject<UMaterialData>();
    Fixture->MaterialId = FName(TEXT("MatVisFixtureMetal"));
    Fixture->Category = FName(TEXT("Metal"));
    UMaterialInterface* FixtureVisual = Resolver.GetVisualMaterialForData(Fixture);
    TestNotNull(TEXT("fixture data resolves a visual"), FixtureVisual);
    TestFalse(TEXT("fixture visual is family-specific, not generic default"), FixtureVisual == ProjectDefault);
    // Hash variety means an id-based pick and a category-only pick are generally
    // DIFFERENT surfaces; Category routing is verified by pool membership instead.
    UMaterialInterface* FixtureCategoryVisual = Resolver.GetVisualMaterialForCategory(FName(TEXT("Metal")));
    if (MatVisTest::MatVisTwinmotionAvailable())
    {
        TestTrue(TEXT("fixture routes by its Category field into the Metal pool"),
            FixtureVisual->GetPathName().StartsWith(TEXT("/Game/TwinmotionMaterials/Materials/Metal/")));
        TestTrue(TEXT("category-only Metal routes into the Metal pool"),
            FixtureCategoryVisual && FixtureCategoryVisual->GetPathName().StartsWith(
                TEXT("/Game/TwinmotionMaterials/Materials/Metal/")));
    }
    else
    {
        TestTrue(TEXT("fixture routes by its Category field"), FixtureVisual == FixtureCategoryVisual);
    }

    // --- Twinmotion hash variety: different ids, same category -> different -----
    // surfaces (pre-generator: hash picks from the pool; post-generator: unique
    // MI_ST_*). Skipped only when neither source can provide distinct visuals.
    const bool bTwinmotion = MatVisTest::MatVisTwinmotionAvailable();
    auto MatVisCheckVariety = [&](const TCHAR* Category, const TCHAR* const* Ids, int32 Count)
    {
        TSet<FString> Paths;
        bool bDistinctSources = true;
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const FName Id(Ids[Index]);
            UMaterialInterface* Visual = Resolver.GetVisualMaterial(Id);
            TestNotNull(FString::Printf(TEXT("%s/%s resolves a visual"), Category, Ids[Index]), Visual);
            if (!Visual)
            {
                bDistinctSources = false;
                continue;
            }
            Paths.Add(Visual->GetPathName());
            if (!MatVisTest::MatVisHasGeneratedInstance(Id))
            {
                if (bTwinmotion)
                {
                    TestTrue(FString::Printf(TEXT("%s/%s fallback is a pool surface (Twinmotion or owner pack)"), Category, Ids[Index]),
                        MatVisTest::MatVisIsPoolSurface(Visual->GetPathName()));
                }
                else
                {
                    bDistinctSources = false;
                }
            }
        }
        if (bDistinctSources)
        {
            TestEqual(FString::Printf(TEXT("%s hash variety: %d ids resolve to %d distinct visuals"),
                Category, Count, Count), Paths.Num(), Count);
        }
    };
    MatVisCheckVariety(TEXT("Metal"), MatVisTest::MatVisMetalVariety, UE_ARRAY_COUNT(MatVisTest::MatVisMetalVariety));
    MatVisCheckVariety(TEXT("Rock"), MatVisTest::MatVisRockVariety, UE_ARRAY_COUNT(MatVisTest::MatVisRockVariety));
    MatVisCheckVariety(TEXT("Soil"), MatVisTest::MatVisSoilVariety, UE_ARRAY_COUNT(MatVisTest::MatVisSoilVariety));
    MatVisCheckVariety(TEXT("Wood"), MatVisTest::MatVisWoodVariety, UE_ARRAY_COUNT(MatVisTest::MatVisWoodVariety));

    // --- Category-only calls route into the Twinmotion pool (hash of category) --
    if (bTwinmotion)
    {
        for (const TCHAR* PooledCategory : { TEXT("Metal"), TEXT("Rock"), TEXT("Soil"), TEXT("Wood"),
            TEXT("Fiber"), TEXT("Crystal"), TEXT("MagicOre"), TEXT("Alchemical"), TEXT("Food") })
        {
            UMaterialInterface* Visual = Resolver.GetVisualMaterialForCategory(FName(PooledCategory));
            TestNotNull(FString::Printf(TEXT("pooled category %s resolves"), PooledCategory), Visual);
            if (Visual)
            {
                TestTrue(FString::Printf(TEXT("pooled category %s resolves a pool surface (Twinmotion or owner pack)"), PooledCategory),
                    MatVisTest::MatVisIsPoolSurface(Visual->GetPathName()));
            }
        }
    }

    // --- Owner-added packs SUPPLEMENT the Twinmotion pools (variety increased) --
    // Wood += Substance wood, Crystal/Gem/Ceramic += AdvancedRealisticGlass,
    // Soil += GrassMat (verified in Content 2026-11-24). Guarded by registry
    // presence so a pack-less checkout still resolves Twinmotion-only. Also checks
    // the merged pool stays case-sensitive sorted + deduplicated — the exact order
    // the Python generator hash-picks from (parity contract).
    const struct FMatVisPackCheck
    {
        const TCHAR* Category;
        const TCHAR* PackDir;
        const TCHAR* NamePrefix;
    } MatVisPackChecks[] = {
        { TEXT("Wood"), TEXT("/Game/Substance_Materials_Vol1_Wood/Materials"), TEXT("MI_") },
        { TEXT("Crystal"), TEXT("/Game/AdvancedRealisticGlass/Materials"), TEXT("MI_") },
        { TEXT("Gem"), TEXT("/Game/AdvancedRealisticGlass/Materials"), TEXT("MI_") },
        { TEXT("Ceramic"), TEXT("/Game/AdvancedRealisticGlass/Materials"), TEXT("MI_") },
        { TEXT("Soil"), TEXT("/Game/GrassMat/Materials"), TEXT("IM_") },
    };
    for (const FMatVisPackCheck& Check : MatVisPackChecks)
    {
        if (!MatVisTest::MatVisPackAvailable(Check.PackDir, Check.NamePrefix))
        {
            continue;
        }
        const TArray<FString>& Pool = Resolver.GetCategoryPool(FName(Check.Category));
        const FString PackRoot = FString(Check.PackDir) + TEXT("/");
        int32 PackCount = 0;
        int32 TwinmotionCount = 0;
        bool bSortedUnique = true;
        for (int32 Index = 0; Index < Pool.Num(); ++Index)
        {
            if (Pool[Index].StartsWith(PackRoot))
            {
                ++PackCount;
            }
            else if (Pool[Index].StartsWith(TEXT("/Game/TwinmotionMaterials/Materials/")))
            {
                ++TwinmotionCount;
            }
            if (Index > 0 && Pool[Index - 1].Compare(Pool[Index], ESearchCase::CaseSensitive) >= 0)
            {
                bSortedUnique = false;
            }
        }
        TestTrue(FString::Printf(TEXT("%s pool includes owner pack surfaces (variety increased)"), Check.Category),
            PackCount > 0);
        TestTrue(FString::Printf(TEXT("%s pool keeps Twinmotion surfaces (pack supplements, not replaces)"), Check.Category),
            TwinmotionCount > 0);
        TestTrue(FString::Printf(TEXT("%s pool is case-sensitive sorted + deduplicated (Python parity)"), Check.Category),
            bSortedUnique);
    }

    // --- Glass routing: Liquid/Crystal/Gem/Ceramic/Alchemical are translucent ----
    for (const TCHAR* GlassCategory : { TEXT("Liquid"), TEXT("Crystal"), TEXT("Gem"), TEXT("Ceramic"), TEXT("Alchemical") })
    {
        TestTrue(FString::Printf(TEXT("%s is a glass category"), GlassCategory),
            UMaterialVisualResolver::IsGlassCategory(FName(GlassCategory)));
    }
    TestFalse(TEXT("Metal is not a glass category"), UMaterialVisualResolver::IsGlassCategory(FName(TEXT("Metal"))));

    // --- ClearCache rebuilds without breaking resolution; hash pick deterministic
    UMaterialInterface* BeforeClear = Resolver.GetVisualMaterial(FName(TEXT("Iron")));
    const FString BeforePath = BeforeClear ? BeforeClear->GetPathName() : FString();
    Resolver.ClearCache();
    UMaterialInterface* AfterClear = Resolver.GetVisualMaterial(FName(TEXT("Iron")));
    TestTrue(TEXT("resolution survives ClearCache"),
        AfterClear == Resolver.GetVisualMaterial(FName(TEXT("Iron"))));
    TestTrue(TEXT("hash pick is deterministic across ClearCache"),
        AfterClear && AfterClear->GetPathName() == BeforePath);
    return true;
}
