#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/Object.h"
#include "SangiusMaterialCatalog.generated.h"

/** One row of the canonical SPF material catalog. Raw source units are preserved. */
USTRUCT(BlueprintType)
struct SANGIUSPHYSICSRUNTIME_API FSangiusMaterialRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	FString Id;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	FString Category;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	FString PhysicalType;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	FString Flags;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double DensityKgM3 = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double TMeltK = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	bool bHasTMelt = false;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double TBoilK = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	bool bHasTBoil = false;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double SpecificHeatSolid = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double SpecificHeatLiquid = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double SpecificHeatGas = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double LatentFusion = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double LatentVaporization = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	double ThermalConductivity = 0.0;
};

/** Read-only material catalog loaded from SPF's canonical materials.csv. */
UCLASS(BlueprintType)
class SANGIUSPHYSICSRUNTIME_API USangiusMaterialCatalog : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	FString SourceCommit = TEXT("de595b56cc575e41d6549271fbfd3178204b9417");

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	FString SourceCsvPath;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics|Catalog")
	TArray<FSangiusMaterialRecord> Records;

	UFUNCTION(BlueprintCallable, Category = "SangiusPhysics|Catalog")
	static USangiusMaterialCatalog* LoadFromCsv(const FString& CsvPath);

	UFUNCTION(BlueprintPure, Category = "SangiusPhysics|Catalog")
	int32 Num() const { return Records.Num(); }

	UFUNCTION(BlueprintCallable, Category = "SangiusPhysics|Catalog")
	bool FindById(const FString& MaterialId, FSangiusMaterialRecord& OutRecord) const;

	UFUNCTION(BlueprintCallable, Category = "SangiusPhysics|Catalog")
	TArray<FSangiusMaterialRecord> SearchByName(const FString& Query, int32 MaxResults = 50) const;

	UFUNCTION(BlueprintCallable, Category = "SangiusPhysics|Catalog")
	TArray<FString> ListIds() const;

private:
	bool LoadCsvInternal(const FString& CsvPath, FString& OutError);
};

/** World-accessible SPF catalog service (one canonical CSV; no duplicate material data). */
UCLASS()
class SANGIUSPHYSICSRUNTIME_API USangiusPhysicsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	UPROPERTY(BlueprintReadOnly, Category = "SangiusPhysics")
	TObjectPtr<USangiusMaterialCatalog> Catalog;

	UFUNCTION(BlueprintCallable, Category = "SangiusPhysics")
	bool EnsureCatalogLoaded();

	UFUNCTION(BlueprintCallable, Category = "SangiusPhysics")
	static FString ResolveCatalogPath();

	UFUNCTION(BlueprintCallable, Category = "SangiusPhysics")
	FString GetBootstrapStatus() const;
};
