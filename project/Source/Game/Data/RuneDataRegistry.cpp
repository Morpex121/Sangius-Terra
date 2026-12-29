#include "RuneDataRegistry.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Modules/ModuleManager.h"

namespace
{
	const TMap<ERuneId, TObjectPtr<URuneData>>& GetRuneIndex()
	{
		static TMap<ERuneId, TObjectPtr<URuneData>> Index;
		static bool bInitialized = false;
		if (!bInitialized)
		{
			bInitialized = true;
			FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
			FARFilter Filter;
			Filter.PackagePaths.Add(FName(TEXT("/Game/SangiusTerra/Data/Runes")));
			Filter.ClassPaths.Add(URuneData::StaticClass()->GetClassPathName());
			Filter.bRecursivePaths = false;

			TArray<FAssetData> Assets;
			AssetRegistryModule.Get().GetAssets(Filter, Assets);
			for (const FAssetData& Asset : Assets)
			{
				if (URuneData* RuneData = Cast<URuneData>(Asset.GetAsset()))
				{
					// The static index is not a GC reference; root each asset so the
					// cached pointer cannot dangle after a collect (HUD RefreshSchool crash).
					RuneData->AddToRoot();
					Index.FindOrAdd(RuneData->RuneId) = RuneData;
				}
			}
		}
		return Index;
	}
}

URuneData* URuneDataRegistry::GetRuneData(ERuneId RuneId)
{
	const TObjectPtr<URuneData>* Found = GetRuneIndex().Find(RuneId);
	return Found ? Found->Get() : nullptr;
}

bool URuneDataRegistry::HasRuneData(ERuneId RuneId)
{
	return GetRuneIndex().Contains(RuneId);
}
