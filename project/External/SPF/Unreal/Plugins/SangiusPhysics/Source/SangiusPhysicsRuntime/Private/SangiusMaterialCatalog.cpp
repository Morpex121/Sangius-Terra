#include "SangiusMaterialCatalog.h"

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	TArray<FString> SangiusPhysicsParseCsvLine(const FString& Line)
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

	double SangiusPhysicsNumber(const TArray<FString>& Cells, const TMap<FString, int32>& Columns, const TCHAR* Key)
	{
		const int32* Idx = Columns.Find(Key);
		if (!Idx || !Cells.IsValidIndex(*Idx) || Cells[*Idx].IsEmpty()) return 0.0;
		return FCString::Atod(*Cells[*Idx]);
	}

	FString SangiusPhysicsString(const TArray<FString>& Cells, const TMap<FString, int32>& Columns, const TCHAR* Key)
	{
		const int32* Idx = Columns.Find(Key);
		if (!Idx || !Cells.IsValidIndex(*Idx)) return FString();
		return Cells[*Idx];
	}
}

USangiusMaterialCatalog* USangiusMaterialCatalog::LoadFromCsv(const FString& CsvPath)
{
	USangiusMaterialCatalog* Catalog = NewObject<USangiusMaterialCatalog>();
	FString Error;
	if (!Catalog->LoadCsvInternal(CsvPath, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("SangiusPhysics catalog load failed (%s): %s"), *CsvPath, *Error);
		return nullptr;
	}
	return Catalog;
}

bool USangiusMaterialCatalog::LoadCsvInternal(const FString& CsvPath, FString& OutError)
{
	FString Content;
	if (!FFileHelper::LoadFileToString(Content, *CsvPath))
	{
		OutError = FString::Printf(TEXT("cannot read %s"), *CsvPath);
		return false;
	}
	if (Content.Len() > 0 && Content[0] == 0xFEFF)
	{
		Content.RemoveAt(0);
	}
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines, true);
	if (Lines.Num() < 2)
	{
		OutError = TEXT("materials.csv has no data rows");
		return false;
	}
	const TArray<FString> Header = SangiusPhysicsParseCsvLine(Lines[0]);
	TMap<FString, int32> Columns;
	for (int32 i = 0; i < Header.Num(); ++i) Columns.Add(Header[i].TrimStartAndEnd(), i);
	for (const TCHAR* Required : { TEXT("id"), TEXT("name"), TEXT("category"), TEXT("phystype"), TEXT("density"), TEXT("t_melt"), TEXT("t_boil"), TEXT("specific_heat_solid"), TEXT("specific_heat_liquid"), TEXT("specific_heat_gas"), TEXT("latent_fusion"), TEXT("latent_vaporization"), TEXT("kth"), TEXT("flags") })
	{
		if (!Columns.Contains(Required))
		{
			OutError = FString::Printf(TEXT("missing column %s"), Required);
			return false;
		}
	}
	Records.Reset();
	Records.Reserve(Lines.Num() - 1);
	for (int32 LineIdx = 1; LineIdx < Lines.Num(); ++LineIdx)
	{
		if (Lines[LineIdx].TrimStartAndEnd().IsEmpty()) continue;
		const TArray<FString> Cells = SangiusPhysicsParseCsvLine(Lines[LineIdx]);
		if (Cells.Num() != Header.Num())
		{
			OutError = FString::Printf(TEXT("line %d: %d cells, expected %d"), LineIdx + 1, Cells.Num(), Header.Num());
			Records.Reset();
			return false;
		}
		FSangiusMaterialRecord R;
		R.Id = SangiusPhysicsString(Cells, Columns, TEXT("id"));
		R.DisplayName = SangiusPhysicsString(Cells, Columns, TEXT("name"));
		R.Category = SangiusPhysicsString(Cells, Columns, TEXT("category"));
		R.PhysicalType = SangiusPhysicsString(Cells, Columns, TEXT("phystype"));
		R.Flags = SangiusPhysicsString(Cells, Columns, TEXT("flags"));
		R.DensityKgM3 = SangiusPhysicsNumber(Cells, Columns, TEXT("density"));
		R.TMeltK = SangiusPhysicsNumber(Cells, Columns, TEXT("t_melt"));
		R.bHasTMelt = R.TMeltK > 0.0;
		R.TBoilK = SangiusPhysicsNumber(Cells, Columns, TEXT("t_boil"));
		R.bHasTBoil = R.TBoilK > 0.0;
		R.SpecificHeatSolid = SangiusPhysicsNumber(Cells, Columns, TEXT("specific_heat_solid"));
		R.SpecificHeatLiquid = SangiusPhysicsNumber(Cells, Columns, TEXT("specific_heat_liquid"));
		R.SpecificHeatGas = SangiusPhysicsNumber(Cells, Columns, TEXT("specific_heat_gas"));
		R.LatentFusion = SangiusPhysicsNumber(Cells, Columns, TEXT("latent_fusion"));
		R.LatentVaporization = SangiusPhysicsNumber(Cells, Columns, TEXT("latent_vaporization"));
		R.ThermalConductivity = SangiusPhysicsNumber(Cells, Columns, TEXT("kth"));
		if (R.Id.IsEmpty())
		{
			OutError = FString::Printf(TEXT("line %d: empty material id"), LineIdx + 1);
			Records.Reset();
			return false;
		}
		Records.Add(MoveTemp(R));
	}
	SourceCsvPath = CsvPath;
	return Records.Num() > 0;
}

bool USangiusMaterialCatalog::FindById(const FString& MaterialId, FSangiusMaterialRecord& OutRecord) const
{
	for (const FSangiusMaterialRecord& R : Records)
	{
		if (R.Id.Equals(MaterialId, ESearchCase::IgnoreCase))
		{
			OutRecord = R;
			return true;
		}
	}
	return false;
}

TArray<FSangiusMaterialRecord> USangiusMaterialCatalog::SearchByName(const FString& Query, int32 MaxResults) const
{
	TArray<FSangiusMaterialRecord> Out;
	const int32 Limit = FMath::Max(0, MaxResults);
	for (const FSangiusMaterialRecord& R : Records)
	{
		if (R.Id.Contains(Query, ESearchCase::IgnoreCase) || R.DisplayName.Contains(Query, ESearchCase::IgnoreCase))
		{
			Out.Add(R);
			if (Out.Num() >= Limit) break;
		}
	}
	return Out;
}

TArray<FString> USangiusMaterialCatalog::ListIds() const
{
	TArray<FString> Ids;
	Ids.Reserve(Records.Num());
	for (const FSangiusMaterialRecord& R : Records) Ids.Add(R.Id);
	return Ids;
}

void USangiusPhysicsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	EnsureCatalogLoaded();
}

FString USangiusPhysicsSubsystem::ResolveCatalogPath()
{
	const FString Candidates[] = {
		FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../Data/Materials/materials.csv")),
		FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("SangiusPhysics/materials.csv")),
		FPaths::ConvertRelativePathToFull(FPaths::ProjectPluginsDir() / TEXT("SangiusPhysics/Content/Data/materials.csv"))
	};
	for (const FString& Candidate : Candidates)
	{
		if (FPaths::FileExists(Candidate)) return Candidate;
	}
	return Candidates[0];
}

bool USangiusPhysicsSubsystem::EnsureCatalogLoaded()
{
	if (Catalog && Catalog->Num() > 0) return true;
	const FString Path = ResolveCatalogPath();
	Catalog = USangiusMaterialCatalog::LoadFromCsv(Path);
	if (!Catalog)
	{
		UE_LOG(LogTemp, Error, TEXT("SangiusPhysics: catalog not loaded; expected canonical CSV near %s"), *Path);
		return false;
	}
	UE_LOG(LogTemp, Log, TEXT("SangiusPhysics: loaded %d materials from %s (source commit %s)"),
		Catalog->Num(), *Catalog->SourceCsvPath, *Catalog->SourceCommit);
	return true;
}

FString USangiusPhysicsSubsystem::GetBootstrapStatus() const
{
	return FString::Printf(
		TEXT("SPF 0.1.0 catalog-only plugin; materials=%d; catalog=%s; physical solver bridge NOT_IMPLEMENTED; runtime verification NOT_PROVEN"),
		Catalog ? Catalog->Num() : 0,
		Catalog ? *Catalog->SourceCsvPath : TEXT("<not loaded>"));
}
