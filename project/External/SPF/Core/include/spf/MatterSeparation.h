// SPF-MATTER-SEPARATION-CORE-PORT-1: standalone C++17 port of the verified
// reference SLICE geometric partition/reference ledger (SPF-MATTER-SEPARATION-1).
// Reference-only core: no UE/Game/SAR types, dependencies, runtime or actuator.
#pragma once

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <unordered_set>
#include <vector>

namespace spf
{
struct Vec3
{
    double X = 0.0;
    double Y = 0.0;
    double Z = 0.0;
};

struct Mesh
{
    std::vector<Vec3> Vertices;
    std::vector<std::array<int, 3>> Faces;
};

struct MaterialState
{
    std::string MaterialId;
    std::string Phase;
    double DensityKgM3 = 0.0;
    double TemperatureK = 0.0;
    double SpecificInternalEnergyJPerKg = 0.0;
    bool bHasSpecificCharge = false;
    double SpecificChargeCPerKg = 0.0;
};

struct Region
{
    std::string Id;
    Mesh Geometry;
    MaterialState State;
};

struct ParentState
{
    bool bHomogeneous = true;
    bool bHasHomogeneousField = true;
    bool bHasRegionsField = false;
    MaterialState Homogeneous;
    std::vector<Region> Regions;
};

struct LineageEntry
{
    std::string BodyId;
    std::string ParentBodyId;
    std::string ParentSnapshotId;
    std::string OperationId;
    std::string Side;
    int ComponentIndex = 0;
    std::string ProposalId;
};

struct Snapshot
{
    std::string BodyId;
    std::string SnapshotId;
    Vec3 Origin;
    Mesh Geometry;
    ParentState State;
    Vec3 LinearVelocity;
    Vec3 AngularVelocity;
    bool bHasLinearVelocity = true;
    bool bHasAngularVelocity = true;
    bool bLocalStateComplete = true;
    std::string Deformation = "none";
    std::string MotionModel = "rigid_body";
    std::vector<LineageEntry> Lineage;
};

struct PlaneOperation
{
    std::string OperationId;
    Vec3 Point;
    Vec3 Normal;
    bool bHasKerf = false;
    double KerfM = 0.0;
};

struct MassProps
{
    double VolumeM3 = 0.0;
    double DensityKgM3 = 0.0;
    double MassKg = 0.0;
    Vec3 CenterOfMass;
    Vec3 FirstMoment;
    double InertiaCOM[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    double InertiaSymmetricError = 0.0;
    std::array<double, 3> Eigenvalues = {0.0, 0.0, 0.0};
    bool bInertiaPsdOk = true;
};

struct RegionTransfer
{
    std::string RegionId;
    std::string MaterialId;
    std::string Phase;
    double VolumeM3 = 0.0;
    double MassKg = 0.0;
    double DensityKgM3 = 0.0;
    double TemperatureK = 0.0;
    double SpecificInternalEnergyJPerKg = 0.0;
    double InternalEnergyJ = 0.0;
    bool bHasCharge = false;
    double ChargeC = 0.0;
};

struct TemperatureRegion
{
    std::string RegionId;
    std::string MaterialId;
    std::string Phase;
    double TemperatureK = 0.0;
    double MassKg = 0.0;
    bool bHasMass = true;
};

struct PieceResult
{
    std::string ChildId;
    std::string ParentBodyId;
    std::string ParentSnapshotId;
    std::string OperationId;
    std::string Side;
    int ComponentIndex = 0;
    std::vector<LineageEntry> Lineage;
    Mesh Geometry;
    MassProps Props;
    double CapAreaM2 = 0.0;
    std::vector<RegionTransfer> Regions;
    std::map<std::string, double> MassByMaterial;
    std::map<std::string, double> MassByPhase;
    std::vector<TemperatureRegion> TemperatureByRegion;
    double InternalEnergyJ = 0.0;
    bool bChargeKnown = false;
    double ChargeC = 0.0;
    Vec3 LinearVelocity;
    Vec3 AngularVelocity;
    Vec3 LinearMomentum;
    Vec3 AngularMomentum;
    double KineticTranslationalJ = 0.0;
    double KineticRotationalJ = 0.0;
    double KineticTotalJ = 0.0;
};

struct EnergyAccounting
{
    double InternalEnergyParentJ = 0.0;
    double InternalEnergyChildrenJ = 0.0;
    double KineticEnergyParentJ = 0.0;
    double KineticEnergyChildrenJ = 0.0;
    double TotalEnergyParentJ = 0.0;
    double TotalEnergyChildrenJ = 0.0;
    double DeltaTotalJ = 0.0;
    double CompensationJ = 0.0;
    std::string NewSurfaceEnergy = "NOT_MODELED";
    std::string PhysicalCuttingWork = "NOT_MODELED";
    std::string PhysicalHeat = "NOT_MODELED";
    std::string PhysicalCuttingLaw = "NOT_MODELED";
    std::string KerfRemovedMatter = "NOT_IN_SCOPE";
};

struct LedgerInfo
{
    std::string ParentBodyId;
    std::string ParentSnapshotId;
    std::string OperationId;
    std::string ProposalId;
    std::string IdempotencyKey;
    double ParentMassKg = 0.0;
    double ChildrenMassSumKg = 0.0;
    double MassRemainderKg = 0.0;
    double GeometricVolumeRemainderM3 = 0.0;
    double PhysicalEnergyRemainderJ = 0.0;
    std::vector<std::string> ChildIds;
};

struct Diagnostics
{
    double CapAreaAM2 = 0.0;
    double CapAreaBM2 = 0.0;
    double SectionAreaM2 = 0.0;
    double NewSurfaceAreaM2 = 0.0;
    double VolumeParentM3 = 0.0;
    double VolumeChildrenSumM3 = 0.0;
    double GeometricRemainderM3 = 0.0;
    double MassChildrenSumKg = 0.0;
    double MassRemainderKg = 0.0;
    double PhysicalRemainderJ = 0.0;
    Vec3 VolumeRemainderError;
    double VolumeRemainderM3 = 0.0;
    Vec3 FirstMomentError;
    Vec3 LinearMomentumError;
    Vec3 AngularMomentumError;
    double KineticEnergyErrorJ = 0.0;
    double InternalEnergyErrorJ = 0.0;
    double InertiaReconstructionErrorKgM2 = 0.0;
    bool bChecksTol = false;
    bool bLineageUniqueChildren = false;
    bool bNonzeroMaterialPreserved = false;
    double MaxPositiveDM = 0.0;
    double MinNegativeDM = 0.0;
};

struct ValidationReport
{
    bool bPass = false;
    std::map<std::string, bool> Checks;
    std::string ErrorCode;
};

struct CutResult
{
    std::string Status;
    std::string Reason;
    std::string RefusalCode;
    std::string Gate = "SPF-MATTER-SEPARATION-1";
    std::string Classification = "REFERENCE_ONLY";
    std::string ProposalId;
    std::string OperationId;
    std::string ParentBodyId;
    std::string ParentSnapshotId;
    Vec3 Origin;
    std::string GeometryScope;
    Vec3 PlanePoint;
    Vec3 PlaneNormal;
    std::string Kerf = "NOT_IN_SCOPE";
    std::vector<PieceResult> Parts;
    int PartCount = 0;
    bool bParentUnchanged = true;
    bool bInputMutated = false;
    MassProps ParentProps;
    MaterialState ParentHomogeneousState;
    bool bParentHomogeneous = true;
    std::vector<RegionTransfer> ParentRegions;
    std::map<std::string, double> ParentMassByMaterial;
    std::map<std::string, double> ParentMassByPhase;
    double ParentInternalEnergyJ = 0.0;
    bool bParentChargeKnown = false;
    double ParentChargeC = 0.0;
    Vec3 ParentLinearVelocity;
    Vec3 ParentAngularVelocity;
    double ParentKineticTotalJ = 0.0;
    Diagnostics Diag;
    EnergyAccounting Energy;
    LedgerInfo Ledger;
    ValidationReport Validation;
    bool bNoop = false;
};

struct LedgerCommitResult
{
    bool bCommitted = false;
    std::string Reason;
    bool bIdempotentReplay = false;
    int EntryCount = 0;
};

class ReferenceLedger
{
public:
    LedgerCommitResult Commit(const CutResult& Proposal);
    int EntryCount() const { return static_cast<int>(EntriesList.size()); }
    const std::vector<LedgerInfo>& Entries() const { return EntriesList; }

private:
    std::vector<LedgerInfo> EntriesList;
    std::map<std::string, std::size_t> ByKey;
};

// Construction helpers for native tests / corpus cross-checks.
Mesh MakeBoxMesh(double X0, double X1, double Y0, double Y1, double Z0, double Z1, bool& bOk);
Mesh MakeTetraMesh(double Scale, Vec3 Center, bool& bOk);
Mesh MakePrismMesh(int Sides, double Radius, double Z0, double Z1, bool& bOk);

// Core validation / geometry / mass properties.
bool ValidateConvexMesh(const Mesh& InMesh, Mesh& OutCanonical, std::string& OutCode, std::string& OutMessage);
bool ComputeCut(const Snapshot& InSnapshot, const PlaneOperation& InOperation,
    const std::unordered_set<std::string>& KnownMaterialIds, CutResult& OutResult);
bool ValidateProposal(const Snapshot& InSnapshot, const CutResult& Proposal,
    const std::unordered_set<std::string>& KnownMaterialIds, ValidationReport& OutReport);
bool MassProperties(const Mesh& InMesh, double DensityKgM3, MassProps& OutProps,
    std::string& OutCode, std::string& OutMessage);

// JSON output helpers used by driver/tests (not a second physics source).
std::string SerializeCutResultJson(const CutResult& Result, const std::string& CaseId = "");
std::string Sha256Hex(const std::string& Bytes);
} // namespace spf
