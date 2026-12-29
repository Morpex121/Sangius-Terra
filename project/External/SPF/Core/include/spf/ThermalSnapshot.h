// SPF-THERMAL-BRIDGE-1 canonical thermal snapshot/restore/replay contract.
// Single physical authority: all thermal state transitions use ThermalMaterial.cpp.
#pragma once

#include "spf/MaterialCsv.h"
#include "spf/ThermalMaterial.h"

#include <string>
#include <vector>

namespace spf
{
struct FThermalOpStatus
{
    bool bOk = false;
    std::string Status = "ERROR";
    std::string ErrorCode;
    std::string ErrorMessage;
};

struct FThermalStateView
{
    float TemperatureK = 0.f;
    std::string TemperatureUnit = "K";
    EMaterialPhase Phase = EMaterialPhase::Solid;
    float SolidFraction = 0.f;
    bool bHasSolidFraction = true; // fusion-progress fraction only; not a general phase mixture
    float InternalEnergyJ = 0.f;
    float EnthalpyJPerKg = 0.f;
};

struct FThermalLedgerView
{
    float InternalEnergyBeforeJ = 0.f;
    double RequestedHeatJ = 0.0;
    double SignedEnergyInputJ = 0.0;
    double AppliedHeatJ = 0.0;
    double UnappliedEnergyJ = 0.0;
    double RejectedEnergyJ = 0.0;
    std::string RejectionReason = "NONE";
    double InternalEnergyAfterJ = 0.0;
    double ResidualJ = 0.0;
    double AppliedResidualJ = 0.0;
    double RequestedResidualJ = 0.0;
    double ClampedHeatJ = 0.0;
    bool bEnergyConserved = false;
    bool bRequestedEnergyConserved = false;
    bool bClamped = false;
    std::string LedgerStatus;
};

struct FThermalMaterialRevisionView
{
    std::string CatalogSourcePath;
    std::string CatalogPathUsed;
    int CatalogRow = 0;
    std::string SourceCommit;
    std::string RevisionId;
};

struct FThermalSnapshotView
{
    std::string SchemaVersion = "1.0";
    std::string ModelId = "lumped_material_state";
    std::string MaterialId;
    FThermalMaterialRevisionView MaterialRevision;
    std::string SolverId = "adapted_material_profile_enthalpy";
    std::string SolverVersion;
    std::string Algorithm = "adapted_material_profile_enthalpy";
    std::string SolverSourceCommit;
    std::string NumericDomain = "float32";
    double InputMassKg = 0.0;
    double InputInitialTemperatureK = 0.0;
    double InputHeatEnergyJ = 0.0;
    FThermalStateView Before;
    FThermalStateView After;
    FThermalLedgerView Ledger;
    std::string ChecksumAlgorithm = "fnv1a64";
    std::string ChecksumValue;
    std::string ChecksumCanonicalFormat = "spf-thermal-snapshot-v1";
    std::string ReplayPolicy = "deterministic_recompute_compare_checksum";
    std::string ReplayStateScope = "lumped_material_state_only";
};

struct FThermalSession
{
    bool bValid = false;
    MaterialRecord Record;
    FMaterialProfile Profile;
    float MassKg = 0.f;
    FThermalMaterialRevisionView Revision;
};

bool MakeThermalMaterialRevision(const MaterialRecord& Record, const std::string& CatalogPathUsed,
    FThermalMaterialRevisionView& OutRevision);

bool InitializeThermalSession(const std::string& CsvPath, const std::string& MaterialId,
    double MassKg, double InitialTemperatureK, FThermalSession& OutSession,
    FThermalOpStatus& OutStatus);

bool ReadThermalState(const FThermalSession& Session, FThermalStateView& OutState,
    FThermalOpStatus& OutStatus);

// Applies signed energy atomically: on failure the session is not modified.
bool ApplyThermalEnergy(FThermalSession& Session, double SignedEnergyJ,
    FThermalStateView& OutBefore, FThermalStateView& OutAfter,
    FThermalLedgerView& OutLedger, FThermalOpStatus& OutStatus);

bool BuildThermalSnapshot(const std::string& CsvPath, const std::string& MaterialId,
    double MassKg, double InitialTemperatureK, double HeatEnergyJ,
    FThermalSnapshotView& OutSnapshot, FThermalOpStatus& OutStatus);

std::string SnapshotCanonicalString(const FThermalSnapshotView& Snapshot);
std::string Fnv1a64Hex(const std::string& Text);

bool VerifyThermalSnapshotChecksum(const FThermalSnapshotView& Snapshot,
    std::string& OutExpectedChecksum, FThermalOpStatus& OutStatus);

std::string FormatSnapshotNumber(double Value, int Precision = 9);
std::string SerializeThermalSnapshotObject(const FThermalSnapshotView& Snapshot);
std::string SerializeThermalSnapshotResponse(const FThermalSnapshotView& Snapshot);

bool ParseThermalSnapshotJson(const std::string& Json, FThermalSnapshotView& OutSnapshot,
    FThermalOpStatus& OutStatus);

bool RestoreThermalSession(const std::string& CsvPath, const FThermalSnapshotView& Snapshot,
    FThermalSession& OutSession, FThermalOpStatus& OutStatus);

bool ReplayThermalSnapshot(const std::string& CsvPath, const FThermalSnapshotView& Snapshot,
    FThermalSnapshotView& OutReplay, FThermalOpStatus& OutStatus);

std::string PhaseNameFromCode(int Code);
int PhaseCodeFromName(const std::string& Name);
} // namespace spf
