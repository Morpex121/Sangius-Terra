// MATTER-INTERACTION-NATIVE-1: read-only snapshots and PROPOSED local adapters to
// existing project interfaces. Nothing here is registered or called by production;
// there is no global singleton and no inter-system bus. Inter-system event queue
// ownership belongs to the sixth integration task.
#pragma once

#include "CoreMinimal.h"
#include "Materials/Matter/MatterTypes.h"
#include "Materials/Matter/MatterThermalCore.h"
#include "Materials/Matter/MatterGasCore.h"

struct FMaterialProfile;
struct FFieldState;
struct FEnvironmentState;
class UMaterialStateComponent;

namespace MatterNative
{
enum class EMatterFieldCoverage : uint8
{
    Full = 0,
    Partial = 1,
    Outside = 2
};

enum class EMatterWaterPropertyAuthority : uint8
{
    UnresolvedBlocked = 0,
    FixtureTextbook = 1,
    CsvCatalog = 2,
    LegacyProfile = 3
};

struct FMatterWaterProfileDecision
{
    bool bRatified = false;
    EMatterWaterPropertyAuthority Authority = EMatterWaterPropertyAuthority::UnresolvedBlocked;
    FString Provenance;
};

// Material provider snapshot: explicit read-only conversion from the owner profile.
// Water is blocked unless explicitly allowed; the water authority question is OPEN.
FMatterResult MatterNativeBuildEnthalpyMaterial(const FMaterialProfile& Profile, bool bAllowUnratifiedWater, FMatterEnthalpyMaterial& OutMaterial);
FMatterResult MatterNativeResolveWaterEnthalpyMaterial(const FMatterWaterProfileDecision& Decision, const FMaterialProfile* LegacyProfile, FMatterEnthalpyMaterial& OutMaterial);

struct FMatterContactThermalInput
{
    double AreaM2 = 1.0;
    double ConductivityA_WmK = 1.0;
    double ConductivityB_WmK = 1.0;
    double LengthA_M = 0.1;
    double LengthB_M = 0.1;
};

struct FMatterThermalCalibration
{
    // Existing production subsystem calibration (Materials/ThermalPropagationSubsystem.cpp:37).
    // Default here is SI (bUseCalibratedGameScale=false); calibrated mode is explicit and
    // never changes the production default 20000.
    double ThermalConductionScale = 20000.0;
    bool bUseCalibratedGameScale = false;
};

FMatterResult MatterNativeSeriesConductanceSI(const FMatterContactThermalInput& In, double& OutConductanceWK);
FMatterResult MatterNativeContactConductance(const FMatterContactThermalInput& In, const FMatterThermalCalibration& Calibration, double& OutConductanceWK);

// Field source path: one combination -> medium snapshot -> deposit. No per-rune branch.
struct FMatterFieldSourceSpec
{
    double FieldTemperatureK = 293.15;
    double ThermalShockK = 0.0;
    bool bThermalShockRequested = false;
    double ThermalShockMultiplier = 1.0;
    double LightFlux = 0.0;
    double Entropy = 0.5;
    int32 MediumMaterialRaw = 0;
    double Humidity = 0.0;
    double GameplayHeatCapacity = 1.0;
    double GameplayConductivity = 0.1;
    double DensityKgPerM3 = 2700.0;
    double SpecificHeatJPerKgK = 769.0;
    double ConductivityWPerMK = 2.5;
    double MaterialBrittleness = 0.8;
    double FractureThreshold = 50.0;
};

struct FMatterFieldDeposit
{
    double QFieldJ = 0.0;
    double EffectiveHeatCapacityJK = 0.0;
    double TemperatureDeltaK = 0.0;
    double ThermalShockK = 0.0;
    bool bVolumetric = false;
    bool bNeedsBoundarySplit = false;
    bool bOutsideNoOp = false;
    bool bPhaseCrossing = false;
};

FMatterResult MatterNativeCaptureFieldSource(const FFieldState& Field, const FEnvironmentState& Env, FMatterFieldSourceSpec& OutSpec);
FMatterResult MatterNativeResolveFieldDeposit(const FMatterFieldSourceSpec& Spec, EMatterFieldCoverage Coverage,
    double QFieldJ, double MassKg, const FMatterEnthalpyMaterial* MaterialForPhase, FMatterFieldDeposit& OutDeposit);

// Heat -> SMS property update proposal only; structural solver is not touched.
struct FMatterSmsPropertyUpdateProposal
{
    bool bProposedOnly = true;
    FString MaterialName;
    double TemperatureK = 0.0;
    double TemperatureDeltaK = 0.0;
    double ThermalShockK = 0.0;
    double DensityKgPerM3 = 0.0;
    double SpecificHeatJPerKgK = 0.0;
    double ConductivityWPerMK = 0.0;
    double LatentHeatFusionJPerKg = 0.0;
    double LatentHeatVaporizationJPerKg = 0.0;
};

FMatterResult MatterNativeBuildSmsPropertyProposal(const FMaterialProfile& Profile, const FMatterFieldDeposit& Deposit, FMatterSmsPropertyUpdateProposal& OutProposal);

// Owner API commit adapter: dormant, explicit call only. Does not create a second T/Phase owner.
FMatterResult MatterNativeCommitHeatToState(UMaterialStateComponent* Component, double DeltaJ, bool bVolumetric);

// WMS snapshot DTO for water/gases: snapshot only, no WMS provider approval, legacy save preserved.
struct FMatterWmsSnapshotDto
{
    FString SchemaVersion = TEXT("matter.native.wms.snapshot.v1");
    FString Kind;
    FString EntityId;
    uint32 Generation = 1;
    int64 Revision = 0;
    double MassKg = 0.0;
    double VolumeM3 = 0.0;
    double TemperatureK = 0.0;
    TArray<FMatterNamedAmount> SpeciesMoles;
    bool bPersistable = false;
    bool bPreserveLegacySave = true;
};

FMatterResult MatterNativeBuildWmsGasSnapshot(const FMatterGasChain& Chain, int32 VolumeIndex, const FString& EntityId, int64 Revision, FMatterWmsSnapshotDto& OutDto);
FMatterResult MatterNativeBuildWmsPhaseSnapshot(const FMatterPhaseCV& CV, const FString& EntityId, int64 Revision, FMatterWmsSnapshotDto& OutDto);

// ARS read-only visual snapshot proposal (ARS contract default OFF, never writes physics).
struct FMatterArsVisualSnapshot
{
    FString SchemaVersion = TEXT("matter.native.ars.visual.snapshot.v1");
    FString EntityId;
    uint32 Generation = 1;
    int64 Revision = 0;
    double TemperatureK = 0.0;
    double MassKg = 0.0;
    FString Phase;
    bool bReadOnly = true;
    bool bMutatesPhysics = false;
};

FMatterResult MatterNativeBuildArsVisualSnapshot(const FMatterPhaseCV& CV, const FString& EntityId, int64 Revision, FMatterArsVisualSnapshot& OutSnapshot);

// SAR/SPF advisory budget proposal: observe-only, no actuator, no schema-match claim.
struct FMatterSarBudgetProposal
{
    double SoftBudgetMs = 2.0;
    double HardBudgetMs = 4.0;
    int32 MaxActiveChunksPerFrame = 64;
    int32 EventQueueCap = 4096;
    int32 EventsPerFrameCap = 512;
    bool bDistanceOnlyCulling = false;
    bool bStoredEnergyDropping = false;
    bool bActuatorGranted = false;
    bool bSchemaMatchClaimed = false;
    FString Status = TEXT("ADVISORY_HYPOTHESIS_NOT_MEASURED");
};

struct FMatterSarWorkUnitProposal
{
    double EstimatedMatterMs = 0.0;
    int32 ActiveChunks = 0;
    int64 EdgeEvaluations = 0;
    bool bAdvisoryOnly = true;
    bool bActuator = false;
};

FMatterSarBudgetProposal MatterNativeBuildSarBudgetProposal();
FMatterSarWorkUnitProposal MatterNativeMapWorkToSarProposal(int64 EdgeEvaluations, int32 ActiveChunks, double MicrosecondsPerEdge);

// Local coupling request/response mailbox (no global bus): bounded, generation-stamped,
// idempotent request ids, deterministic order by (TickId, StableNodeId, RequestId).
struct FMatterCouplingRequest
{
    uint64 RequestId = 0;
    uint32 Generation = 1;
    int64 TickId = 0;
    int32 StableNodeId = 0;
    FName Kind;
    double TimestampS = 0.0;
    double Payload = 0.0;
};

struct FMatterCouplingResponse
{
    uint64 RequestId = 0;
    int64 TickId = 0;
    int32 StableNodeId = 0;
    uint64 StateHash = 0;
    FMatterResult Result;
};

class FMatterLocalCouplingMailbox
{
public:
    int32 QueueCap = 4096;
    int32 MaxDrainPerFrame = 512;
    uint32 CurrentGeneration = 1;
    int64 LastDrainedTickId = -1;
    TArray<FMatterCouplingRequest> Pending;
    TArray<uint64> SeenRequestIds;
    TArray<uint64> DrainedRequestIds;

    FMatterResult Enqueue(const FMatterCouplingRequest& Request);
    int32 DrainFrame(int32 BudgetOverride, TArray<FMatterCouplingResponse>& OutResponses, int32& OutBacklog);
    int32 NumPending() const { return Pending.Num(); }
    uint64 StateHash() const;
};
} // namespace MatterNative
