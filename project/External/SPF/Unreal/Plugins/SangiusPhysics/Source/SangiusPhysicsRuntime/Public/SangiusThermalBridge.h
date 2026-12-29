#pragma once

#include "CoreMinimal.h"

namespace SangiusPhysics
{
struct SANGIUSPHYSICSRUNTIME_API FThermalStatus
{
	bool bOk = false;
	FString Status = TEXT("ERROR");
	FString ErrorCode;
	FString ErrorMessage;
};

struct SANGIUSPHYSICSRUNTIME_API FThermalMaterialInfo
{
	FThermalStatus Status;
	FString MaterialId;
	FString DisplayName;
	FString Category;
	FString PhysicalType;
	FString Flags;
	int32 CatalogRow = 0;
	FString SourceCommit;
	FString RevisionId;
	FString CatalogPath;
	bool bHasTMelt = false;
	bool bHasTBoil = false;
	double TMeltK = 0.0;
	double TBoilK = 0.0;
};

struct SANGIUSPHYSICSRUNTIME_API FThermalStateInfo
{
	FThermalStatus Status;
	bool bValid = false;
	FString MaterialId;
	FString RevisionId;
	double MassKg = 0.0;
	double TemperatureK = 0.0;
	FString Phase;
	int32 PhaseCode = 0;
	double SolidFraction = 0.0;
	bool bHasSolidFraction = false;
	bool bPartialFusion = false;
	// Core only stores the fusion-progress solid fraction; no liquid/vapor mixture fractions exist.
	FString LiquidFractionStatus = TEXT("NOT_SUPPORTED");
	FString VaporFractionStatus = TEXT("NOT_SUPPORTED");
	double InternalEnergyJ = 0.0;
	double EnthalpyJPerKg = 0.0;
};

struct SANGIUSPHYSICSRUNTIME_API FThermalLedgerInfo
{
	FThermalStatus Status;
	double SignedEnergyInputJ = 0.0;
	double RequestedHeatJ = 0.0;
	double AppliedHeatJ = 0.0;
	double UnappliedEnergyJ = 0.0;
	double RejectedEnergyJ = 0.0;
	FString RejectionReason = TEXT("NONE");
	double InternalEnergyBeforeJ = 0.0;
	double InternalEnergyAfterJ = 0.0;
	double ResidualJ = 0.0;
	double AppliedResidualJ = 0.0;
	double RequestedResidualJ = 0.0;
	double ClampedHeatJ = 0.0;
	bool bEnergyConserved = false;
	bool bRequestedEnergyConserved = false;
	bool bClamped = false;
	FString LedgerStatus;
};

struct SANGIUSPHYSICSRUNTIME_API FThermalSnapshotSummary
{
	FThermalStatus Status;
	FString SchemaVersion;
	FString MaterialId;
	FString RevisionId;
	int32 CatalogRow = 0;
	FString ChecksumAlgorithm;
	FString ChecksumValue;
	FString CanonicalFormat;
	bool bChecksumVerified = false;
	bool bRevisionVerified = false;
	bool bRestored = false;
	bool bReplayVerified = false;
};

struct SANGIUSPHYSICSRUNTIME_API FThermalReplayInfo
{
	FThermalStatus Status;
	bool bReplayVerified = false;
	bool bRestoredStateVerified = false;
	FString ExpectedChecksum;
	FString ReplayedChecksum;
};

/**
 * Thin native bridge over the canonical staged SPF Core thermal translation units.
 *
 * One bridge instance owns one isolated lumped thermal session; instances share
 * no mutable state. Not thread-safe per instance (call from one thread or lock
 * externally); separate instances may run on separate workers. No Chaos/SPH/field
 * integration and no second thermal formula implementation.
 */
class SANGIUSPHYSICSRUNTIME_API FSangiusThermalBridge
{
public:
	FSangiusThermalBridge();
	~FSangiusThermalBridge();
	FSangiusThermalBridge(const FSangiusThermalBridge&) = delete;
	FSangiusThermalBridge& operator=(const FSangiusThermalBridge&) = delete;

	// Default path uses USangiusPhysicsSubsystem::ResolveCatalogPath(); caller may pass an explicit catalog path.
	bool Initialize(const FString& CatalogPath, FString& OutError);
	bool Initialize(FString& OutError) { return Initialize(FString(), OutError); }
	bool IsInitialized() const;
	FString GetCatalogPath() const;

	FThermalMaterialInfo FindMaterial(const FString& MaterialId) const;

	bool CreateThermalState(const FString& MaterialId, double MassKg, double InitialTemperatureK,
		FThermalStateInfo& OutState, FString& OutError);
	bool ApplySignedEnergy(double SignedEnergyJ, FThermalLedgerInfo& OutLedger,
		FThermalStateInfo& OutState, FString& OutError);
	bool ReadState(FThermalStateInfo& OutState, FString& OutError) const;

	bool CreateSnapshot(const FString& MaterialId, double MassKg, double InitialTemperatureK,
		double SignedEnergyJ, FString& OutSnapshotJson, FThermalSnapshotSummary& OutSummary,
		FString& OutError) const;
	bool RestoreSnapshot(const FString& SnapshotJson, FThermalStateInfo& OutState,
		FThermalSnapshotSummary& OutSummary, FString& OutError);
	bool ReplaySnapshot(const FString& SnapshotJson, FThermalReplayInfo& OutReplay,
		FString& OutError) const;
	bool RestoreAndApply(const FString& SnapshotJson, double SignedEnergyJ,
		FThermalStateInfo& OutState, FThermalLedgerInfo& OutLedger,
		FThermalSnapshotSummary& OutSummary, FString& OutError);

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
} // namespace SangiusPhysics
