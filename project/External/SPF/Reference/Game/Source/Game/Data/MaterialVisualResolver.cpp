// Feature 11 (material-visual-4402): runtime visual resolver. See MaterialVisualResolver.h
// for the chain contract and the PlayRoomGameMode wiring hook (feature-10 owned file).
// Unity-build discipline (AGENTS §3): helpers carry the MatVis prefix in a named
// namespace; no file-scope `using namespace`.

#include "MaterialVisualResolver.h"
#include "MaterialData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "Materials/MaterialInterface.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "Algo/Sort.h"
#include "Containers/StringConv.h"

namespace MatVis
{
    // Generator contract: generate_material_assets.py writes masters + MI_ST_<Id>
    // flat into this folder (id-index/chunk-50 pass, same as the DataAsset seed).
    static const TCHAR* MatVisVisualDir = TEXT("/Game/SangiusTerra/Materials/Visuals");
    static const TCHAR* MatVisOpaqueMasterPath = TEXT("/Game/SangiusTerra/Materials/Visuals/M_ST_Master.M_ST_Master");
    static const TCHAR* MatVisGlassMasterPath = TEXT("/Game/SangiusTerra/Materials/Visuals/M_ST_Glass.M_ST_Glass");
    static const TCHAR* MatVisDefaultPath = TEXT("/Game/SangiusTerra/Materials/M_Stone.M_Stone");
    static const TCHAR* MatVisDataDir = TEXT("/Game/SangiusTerra/Data/Materials");
    static const TCHAR* MatVisTwinmotionDir = TEXT("/Game/TwinmotionMaterials/Materials");

    // Owner-added supplement packs (2026-11-24, verified in Content). They ADD to
    // the Twinmotion pools, never replace: Wood += Substance wood surfaces,
    // Crystal/Gem/Ceramic += AdvancedRealisticGlass, Soil += GrassMat. Wood scans
    // the runtime Materials/ folder ONLY (Substance_Materials/ holds duplicate
    // substance-source instances of the same surfaces). GrassMat instances use the
    // IM_ prefix, not MI_. MIRRORED in generate_material_assets.py MATVIS_EXTRA_PACKS
    // (dir + prefix + categories) — keep both in sync for hash parity.
    static const TCHAR* MatVisWoodPackDir = TEXT("/Game/Substance_Materials_Vol1_Wood/Materials");
    static const TCHAR* MatVisGlassPackDir = TEXT("/Game/AdvancedRealisticGlass/Materials");
    static const TCHAR* MatVisGrassPackDir = TEXT("/Game/GrassMat/Materials");

    // Category -> Twinmotion folder pool (owner enrichment 2026-11-24). Folder
    // names verified on disk; surface counts are MI_* assets (the raw folder file
    // counts include T_* textures). Liquid keeps the translucent M_Lake water pack.
    static void MatVisPoolFolders(FName Category, TArray<FString>& OutFolders)
    {
        OutFolders.Reset();
        if (Category == FName(TEXT("Metal")) || Category == FName(TEXT("Alloy"))
            || Category == FName(TEXT("MagicAlloy")))
        {
            OutFolders.Add(TEXT("Metal"));
        }
        else if (Category == FName(TEXT("Wood")))
        {
            OutFolders.Add(TEXT("Wood"));
            OutFolders.Add(TEXT("Parquet"));
        }
        else if (Category == FName(TEXT("Rock")) || Category == FName(TEXT("Ore")))
        {
            OutFolders.Add(TEXT("Stones"));
            OutFolders.Add(TEXT("Concrete"));
            OutFolders.Add(TEXT("Brick"));
            OutFolders.Add(TEXT("Marble"));
        }
        else if (Category == FName(TEXT("Soil")) || Category == FName(TEXT("Ice")))
        {
            // DATA-WORLD-1: Ice (cryosphere) shares the Ground pool, which already
            // holds MI_Ice01 / MI_Snow01 surfaces.
            OutFolders.Add(TEXT("Ground"));
        }
        else if (Category == FName(TEXT("Fiber")) || Category == FName(TEXT("Cloth")))
        {
            OutFolders.Add(TEXT("Fabric"));
            OutFolders.Add(TEXT("Leather"));
        }
        else if (Category == FName(TEXT("Crystal")) || Category == FName(TEXT("Gem"))
            || Category == FName(TEXT("Ceramic")))
        {
            OutFolders.Add(TEXT("Glass"));
            OutFolders.Add(TEXT("Tiles"));
        }
        else if (Category == FName(TEXT("MagicOre")))
        {
            OutFolders.Add(TEXT("Emissive"));
        }
        else if (Category == FName(TEXT("Alchemical")))
        {
            OutFolders.Add(TEXT("Glass"));
            OutFolders.Add(TEXT("Emissive"));
        }
        else if (Category == FName(TEXT("Food")) || Category == FName(TEXT("Flora"))
            || Category == FName(TEXT("Creature")))
        {
            // Organic fallback: natural ground + fabric/leather surfaces.
            OutFolders.Add(TEXT("Ground"));
            OutFolders.Add(TEXT("Fabric"));
        }
    }

    // Supplement-pack scan: same surface discipline as the Twinmotion scan
    // (asset-name prefix filter, MI_BaseContext utility excluded), recursive under
    // the pack dir. Object paths are appended to the category pool BEFORE the
    // case-sensitive sort + dedup, so the merged order matches the Python glob.
    static void MatVisScanPack(IAssetRegistry& Registry, const TCHAR* PackDir,
        const TCHAR* NamePrefix, TArray<FString>& OutPaths)
    {
        FARFilter PackFilter;
        PackFilter.ClassPaths.Add(UMaterialInterface::StaticClass()->GetClassPathName());
        PackFilter.bRecursiveClasses = true;
        PackFilter.PackagePaths.Add(FName(PackDir));
        PackFilter.bRecursivePaths = true;
        TArray<FAssetData> PackAssets;
        Registry.GetAssets(PackFilter, PackAssets);
        for (const FAssetData& AssetData : PackAssets)
        {
            const FString AssetName = AssetData.AssetName.ToString();
            if (!AssetName.StartsWith(NamePrefix) || AssetName == TEXT("MI_BaseContext"))
            {
                continue;
            }
            OutPaths.Add(AssetData.PackageName.ToString() + TEXT(".") + AssetName);
        }
    }

    // FNV-1a 32-bit over UTF-8 — MUST match generate_material_assets.py matvis_hash
    // so the editor-side texture pick and the runtime fallback pick the same surface.
    static uint32 MatVisFnv1a32(const FString& Text)
    {
        const auto Utf8 = StringCast<UTF8CHAR>(*Text);
        uint32 Hash = 0x811C9DC5u;
        for (const UTF8CHAR* Byte = Utf8.Get(); *Byte; ++Byte)
        {
            Hash ^= static_cast<uint32>(*Byte);
            Hash *= 0x01000193u;
        }
        return Hash;
    }

    static bool MatVisIsGlassCategory(FName Category)
    {
        return Category == FName(TEXT("Liquid")) || Category == FName(TEXT("Crystal"))
            || Category == FName(TEXT("Gem")) || Category == FName(TEXT("Ceramic"))
            || Category == FName(TEXT("Alchemical"));
    }

    // Pack fallbacks: assets ALREADY in Content (design §C), used when the
    // Twinmotion pool is empty/unloadable and the ST masters are absent. The packs
    // supplement Twinmotion; runtime MIDs still go over MI_ST_* (Tint contract).
    static const TCHAR* MatVisFamilyFallbackPath(FName Category)
    {
        if (Category == FName(TEXT("Metal")) || Category == FName(TEXT("Alloy"))
            || Category == FName(TEXT("MagicAlloy")))
        {
            return TEXT("/Game/MetalMat/Materials/MM/MM_MetallMat.MM_MetallMat");
        }
        if (Category == FName(TEXT("Ore")) || Category == FName(TEXT("MagicOre"))
            || Category == FName(TEXT("Rock")))
        {
            return TEXT("/Game/Rock_Collection_04/MasterMaterial/MM_Rocks.MM_Rocks");
        }
        if (Category == FName(TEXT("Wood")) || Category == FName(TEXT("Food"))
            || Category == FName(TEXT("Flora")) || Category == FName(TEXT("Creature")))
        {
            return TEXT("/Game/Materials_TreeBark/Materials/Base/M_MasterBase.M_MasterBase");
        }
        if (Category == FName(TEXT("Soil")) || Category == FName(TEXT("Fiber"))
            || Category == FName(TEXT("Cloth")))
        {
            return TEXT("/Game/StylizedSurface_Lite/Materials/Master/M_StylizedMaster_Lite.M_StylizedMaster_Lite");
        }
        if (Category == FName(TEXT("Liquid")))
        {
            return TEXT("/Game/WaterMaterials/Materials/M_Lake.M_Lake");
        }
        // Crystal/Gem/Ceramic/Alchemical have no pack fallback: glass master or default.
        return nullptr;
    }

    // Quiet load: a missing asset is an expected fallback step, not a log warning.
    static UMaterialInterface* MatVisLoadQuiet(const TCHAR* ObjectPath)
    {
        if (!ObjectPath)
        {
            return nullptr;
        }
        return Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr,
            ObjectPath, nullptr, LOAD_Quiet | LOAD_NoWarn));
    }
}

UMaterialVisualResolver& UMaterialVisualResolver::Get()
{
    static UMaterialVisualResolver* MatVisSingleton = nullptr;
    if (!MatVisSingleton)
    {
        MatVisSingleton = NewObject<UMaterialVisualResolver>(GetTransientPackage());
        MatVisSingleton->AddToRoot();
    }
    return *MatVisSingleton;
}

bool UMaterialVisualResolver::IsGlassCategory(FName Category)
{
    return MatVis::MatVisIsGlassCategory(Category);
}

void UMaterialVisualResolver::ClearCache()
{
    Cache.Reset();
    VisualAssetPaths.Reset();
    MaterialCategories.Reset();
    CategoryPools.Reset();
    bIndexBuilt = false;
}

const TArray<FString>& UMaterialVisualResolver::GetCategoryPool(FName Category)
{
    EnsureIndex();
    if (const TArray<FString>* Pool = CategoryPools.Find(Category))
    {
        return *Pool;
    }
    static const TArray<FString> MatVisEmptyPool;
    return MatVisEmptyPool;
}

void UMaterialVisualResolver::EnsureIndex()
{
    if (bIndexBuilt)
    {
        return;
    }
    bIndexBuilt = true;
    FAssetRegistryModule& Module = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
    IAssetRegistry& Registry = Module.Get();
    if (!Registry.IsSearchAllAssets())
    {
        Registry.SearchAllAssets(true);
    }
    Registry.WaitForCompletion();

    // MI_ST_* index (mirrors the generator's id index). Empty before the first
    // generator run — the chain then falls back without any failed-load spam.
    FARFilter VisualFilter;
    VisualFilter.ClassPaths.Add(UMaterialInterface::StaticClass()->GetClassPathName());
    VisualFilter.bRecursiveClasses = true;
    VisualFilter.PackagePaths.Add(FName(MatVis::MatVisVisualDir));
    VisualFilter.bRecursivePaths = true;
    TArray<FAssetData> VisualAssets;
    Registry.GetAssets(VisualFilter, VisualAssets);
    for (const FAssetData& AssetData : VisualAssets)
    {
        if (AssetData.AssetName.ToString().StartsWith(TEXT("MI_ST_")))
        {
            VisualAssetPaths.Add(AssetData.AssetName,
                AssetData.PackageName.ToString() + TEXT(".") + AssetData.AssetName.ToString());
        }
    }

    // Id -> Category from registry tags (Category is BlueprintReadOnly, so it is
    // tagged); no need to load 5286 data assets just to route a fallback.
    FARFilter DataFilter;
    DataFilter.ClassPaths.Add(UMaterialData::StaticClass()->GetClassPathName());
    DataFilter.PackagePaths.Add(FName(MatVis::MatVisDataDir));
    DataFilter.bRecursivePaths = true;
    TArray<FAssetData> DataAssets;
    Registry.GetAssets(DataFilter, DataAssets);
    for (const FAssetData& AssetData : DataAssets)
    {
        FName Category = AssetData.GetTagValueRef<FName>(TEXT("Category"));
        if (Category.IsNone())
        {
            if (const UMaterialData* Data = Cast<UMaterialData>(AssetData.GetAsset()))
            {
                Category = Data->Category;
            }
        }
        MaterialCategories.Add(AssetData.AssetName, Category);
    }

    // Twinmotion surface pools: one registry scan of the whole Materials tree,
    // bucketed by top-level folder, then assembled per category. MI_* surfaces
    // only; MI_BaseContext is a utility base, not a surface. Sorted by object path
    // — identical order to the generator's disk glob, so hash picks agree.
    FARFilter TwinmotionFilter;
    TwinmotionFilter.ClassPaths.Add(UMaterialInterface::StaticClass()->GetClassPathName());
    TwinmotionFilter.bRecursiveClasses = true;
    TwinmotionFilter.PackagePaths.Add(FName(MatVis::MatVisTwinmotionDir));
    TwinmotionFilter.bRecursivePaths = true;
    TArray<FAssetData> TwinmotionAssets;
    Registry.GetAssets(TwinmotionFilter, TwinmotionAssets);
    const FString TwinmotionPrefix = FString(MatVis::MatVisTwinmotionDir) + TEXT("/");
    TMap<FString, TArray<FString>> MatVisFolderAssets;
    for (const FAssetData& AssetData : TwinmotionAssets)
    {
        const FString AssetName = AssetData.AssetName.ToString();
        if (!AssetName.StartsWith(TEXT("MI_")) || AssetName == TEXT("MI_BaseContext"))
        {
            continue;
        }
        const FString PackageName = AssetData.PackageName.ToString();
        if (!PackageName.StartsWith(TwinmotionPrefix))
        {
            continue;
        }
        const FString Relative = PackageName.RightChop(TwinmotionPrefix.Len());
        FString Folder;
        FString Rest;
        if (Relative.Split(TEXT("/"), &Folder, &Rest))
        {
            MatVisFolderAssets.FindOrAdd(Folder).Add(PackageName + TEXT(".") + AssetName);
        }
    }
    // Owner-added supplement packs (keep Twinmotion; the hash pick spans both).
    TArray<FString> MatVisWoodPackAssets;
    TArray<FString> MatVisGlassPackAssets;
    TArray<FString> MatVisGrassPackAssets;
    MatVis::MatVisScanPack(Registry, MatVis::MatVisWoodPackDir, TEXT("MI_"), MatVisWoodPackAssets);
    MatVis::MatVisScanPack(Registry, MatVis::MatVisGlassPackDir, TEXT("MI_"), MatVisGlassPackAssets);
    MatVis::MatVisScanPack(Registry, MatVis::MatVisGrassPackDir, TEXT("IM_"), MatVisGrassPackAssets);

    static const TCHAR* MatVisPooledCategories[] = {
        TEXT("Metal"), TEXT("Alloy"), TEXT("MagicAlloy"), TEXT("Wood"), TEXT("Rock"),
        TEXT("Ore"), TEXT("Soil"), TEXT("Fiber"), TEXT("Cloth"), TEXT("Crystal"),
        TEXT("Gem"), TEXT("Ceramic"), TEXT("MagicOre"), TEXT("Alchemical"),
        TEXT("Food"), TEXT("Flora"), TEXT("Creature")
    };
    for (const TCHAR* CategoryName : MatVisPooledCategories)
    {
        TArray<FString> Folders;
        MatVis::MatVisPoolFolders(FName(CategoryName), Folders);
        TArray<FString> Pool;
        for (const FString& Folder : Folders)
        {
            if (const TArray<FString>* Assets = MatVisFolderAssets.Find(Folder))
            {
                Pool.Append(*Assets);
            }
        }
        // Supplement packs (mirrors MATVIS_EXTRA_PACKS category routing in Python).
        const FName PoolCategory(CategoryName);
        if (PoolCategory == FName(TEXT("Wood")))
        {
            Pool.Append(MatVisWoodPackAssets);
        }
        else if (PoolCategory == FName(TEXT("Crystal")) || PoolCategory == FName(TEXT("Gem"))
            || PoolCategory == FName(TEXT("Ceramic")))
        {
            Pool.Append(MatVisGlassPackAssets);
        }
        else if (PoolCategory == FName(TEXT("Soil")))
        {
            Pool.Append(MatVisGrassPackAssets);
        }
        // Case-SENSITIVE order to match Python sorted() (FString::Sort defaults to
        // ignore-case; Ground contains MI_grassFlower01 vs MI_Grass* — order matters
        // for hash parity with the generator). Sorts the MERGED Twinmotion+pack pool.
        Pool.Sort([](const FString& A, const FString& B)
        {
            return A.Compare(B, ESearchCase::CaseSensitive) < 0;
        });
        // TArray has no Unique(); drop consecutive duplicates from the sorted pool.
        for (int32 Idx = Pool.Num() - 1; Idx > 0; --Idx)
        {
            if (Pool[Idx] == Pool[Idx - 1]) { Pool.RemoveAt(Idx); }
        }
        if (Pool.Num() > 0)
        {
            CategoryPools.Add(FName(CategoryName), MoveTemp(Pool));
        }
    }
}

UMaterialInterface* UMaterialVisualResolver::ResolveChain(FName MaterialId, FName Category)
{
    // 1. Per-profile instance MI_ST_<Id> (generated, textures + derived params).
    if (!MaterialId.IsNone())
    {
        const FName VisualName = FName(TEXT("MI_ST_") + MaterialId.ToString());
        if (const FString* ObjectPath = VisualAssetPaths.Find(VisualName))
        {
            if (UMaterialInterface* Visual = MatVis::MatVisLoadQuiet(**ObjectPath))
            {
                return Visual;
            }
        }
    }
    // 2. Twinmotion category pool: FNV-1a hash(seed) % pool size picks a concrete
    // PBR surface (deterministic variety instead of one generic pack material).
    // Seed is the MaterialId; category-only callers hash the category name.
    if (!Category.IsNone())
    {
        if (const TArray<FString>* Pool = CategoryPools.Find(Category))
        {
            if (Pool->Num() > 0)
            {
                const FName Seed = MaterialId.IsNone() ? Category : MaterialId;
                const int32 Index = static_cast<int32>(MatVis::MatVisFnv1a32(Seed.ToString()) % static_cast<uint32>(Pool->Num()));
                if (UMaterialInterface* Surface = MatVis::MatVisLoadQuiet(*(*Pool)[Index]))
                {
                    return Surface;
                }
            }
        }
    }
    // 3. Category master (M_ST_Glass translucent / M_ST_Master opaque).
    const TCHAR* MasterPath = MatVis::MatVisIsGlassCategory(Category)
        ? MatVis::MatVisGlassMasterPath : MatVis::MatVisOpaqueMasterPath;
    if (UMaterialInterface* Master = MatVis::MatVisLoadQuiet(MasterPath))
    {
        return Master;
    }
    // 4. Category pack fallback already in Content.
    if (UMaterialInterface* Family = MatVis::MatVisLoadQuiet(MatVis::MatVisFamilyFallbackPath(Category)))
    {
        return Family;
    }
    // 5. Project default (never an engine default material).
    return MatVis::MatVisLoadQuiet(MatVis::MatVisDefaultPath);
}

UMaterialInterface* UMaterialVisualResolver::GetVisualMaterial(FName MaterialId)
{
    if (const TObjectPtr<UMaterialInterface>* Cached = Cache.Find(MaterialId))
    {
        if (UMaterialInterface* Visual = Cached->Get())
        {
            return Visual;
        }
        Cache.Remove(MaterialId);
    }
    EnsureIndex();
    const FName* Category = MaterialCategories.Find(MaterialId);
    UMaterialInterface* Result = ResolveChain(MaterialId, Category ? *Category : NAME_None);
    if (Result)
    {
        Cache.Add(MaterialId, Result);
    }
    return Result;
}

UMaterialInterface* UMaterialVisualResolver::GetVisualMaterialForData(const UMaterialData* Data)
{
    if (!Data)
    {
        return ResolveChain(NAME_None, NAME_None);
    }
    if (const TObjectPtr<UMaterialInterface>* Cached = Cache.Find(Data->MaterialId))
    {
        if (UMaterialInterface* Visual = Cached->Get())
        {
            return Visual;
        }
        Cache.Remove(Data->MaterialId);
    }
    EnsureIndex();
    UMaterialInterface* Result = ResolveChain(Data->MaterialId, Data->Category);
    if (Result && !Data->MaterialId.IsNone())
    {
        Cache.Add(Data->MaterialId, Result);
    }
    return Result;
}

UMaterialInterface* UMaterialVisualResolver::GetVisualMaterialForCategory(FName Category)
{
    // No per-id MI step; loads are cheap once the asset is in memory. Not cached:
    // the cache is keyed by MaterialId and a category key would collide.
    EnsureIndex();
    return ResolveChain(NAME_None, Category);
}
