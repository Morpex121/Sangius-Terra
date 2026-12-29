// SPF-UE-RUNTIME-VALIDATION-1 test-only native adapter (source prepared; UE build BLOCKED_OWNER_SLOT).
// SPF owns material/geometry/physical proposal; Chaos owns contacts/rigid dynamics/render.
#pragma once

#include "CoreMinimal.h"
#include "spf/MatterSeparation.h"

struct FSangiusAdapterIdentity
{
	FString AdapterName = TEXT("SangiusMatterRuntimeAdapter");
	FString AdapterVersion = TEXT("0.1.0-spf-ue-runtime-validation-1");
	FString CoreGate = TEXT("SPF-MATTER-SEPARATION-CORE-PORT-1");
	FString StagedManifestSha256;
	FString LoadedModulePath;
	FString BuildConfiguration;
	bool bCoreIdentityValid = false;
};

struct FSangiusAdapterStatus
{
	bool bOk = false;
	FString Status;
	FString ReasonCode;
	FString ReasonMessage;
};

struct FSangiusFragmentView
{
	FString ChildId;
	FString Side;
	int32 ComponentIndex = 0;
	TArray<FVector> VerticesCm; // converted SI meters -> UE cm using declared mapping
	TArray<int32> Triangles;    // triangle indices into VerticesCm
	FVector CenterOfMassCm = FVector::ZeroVector;
	FVector FirstMomentKgCm = FVector::ZeroVector;
	double VolumeM3 = 0.0;
	double MassKg = 0.0;
	double InertiaKgM2[3][3] = {{0,0,0},{0,0,0},{0,0,0}};
	double InertiaUeKgCm2[3][3] = {{0,0,0},{0,0,0},{0,0,0}}; // x1e4 conversion; verify against UE API at slot run
	double InternalEnergyJ = 0.0;
	double ChargeC = 0.0;
	bool bChargeKnown = false;
	double CapAreaM2 = 0.0;
	FString MaterialStateSummary;
	TMap<FString, double> MassByMaterialKg;
	FVector LinearVelocityCmS = FVector::ZeroVector;
	FVector AngularVelocityRadS = FVector::ZeroVector;
};

struct FSangiusConservationReport
{
	double ParentMassKg = 0.0;
	double ChildMassSumKg = 0.0;
	double MassDeltaKg = 0.0;
	double ParentInternalEnergyJ = 0.0;
	double ChildInternalEnergySumJ = 0.0;
	double InternalEnergyDeltaJ = 0.0;
	FVector ParentLinearMomentum = FVector::ZeroVector;
	FVector ChildLinearMomentumSum = FVector::ZeroVector;
	FVector LinearMomentumDelta = FVector::ZeroVector;
	FVector ParentAngularMomentum = FVector::ZeroVector;
	FVector ChildAngularMomentumSum = FVector::ZeroVector;
	FVector AngularMomentumDelta = FVector::ZeroVector;
	double ParentKineticJ = 0.0;
	double ChildKineticSumJ = 0.0;
	double KineticDeltaJ = 0.0;
	double CompensationJ = 0.0;
	FString PhysicalCuttingLaw = TEXT("NOT_MODELED");
	bool bChecksPass = false;
};

struct FSangiusCutOutput
{
	bool bOk = false;
	FSangiusAdapterStatus Status;
	FString ProposalId;
	FString OperationId;
	FString ParentBodyId;
	FString ParentSnapshotId;
	FString RefusalCode;
	FString GeometryScope;
	bool bNoop = false;
	bool bParentUnchanged = true;
	TArray<FSangiusFragmentView> Fragments;
	FSangiusConservationReport Conservation;
};

namespace SangiusMatterAdapter
{
	// SI<->UE declared mappings (must be verified against local UE headers at slot run):
	// length/velocity/acceleration/force scale x100; mass kg unchanged; inertia kg*m^2 -> kg*cm^2 x1e4;
	// handedness mapping X_ue=X_spf*100, Y_ue=-Y_spf*100, Z_ue=Z_spf*100.
	FVector SpfMetersToUeCm(const spf::Vec3& In);
	FVector UeCmToSpfMeters(const FVector& In);
	FVector SpfMetersPerSecToUeCmS(const spf::Vec3& In);
	FVector SpfAngularRadSToUeRadS(const spf::Vec3& In);
	FVector SpfMomentumToUe(const spf::Vec3& In);
	FVector SpfToUeHandednessMeters(const spf::Vec3& In);
	double SpfInertiaKgM2ToUeKgCm2(double InKgM2);

	FSangiusAdapterIdentity GetIdentity();
	bool ValidateStagedHashText(const FString& StagedHash);
	bool ValidateCoreIdentity(FSangiusAdapterStatus& OutStatus);

	spf::Snapshot MakeBoxSnapshot(const FString& BodyId, const FString& SnapshotId, double X0, double X1, double Y0, double Y1, double Z0, double Z1,
		const FString& MaterialId, double DensityKgM3, bool& bOutOk);
	spf::Snapshot MakePrismSnapshot(const FString& BodyId, const FString& SnapshotId, int32 Sides, double Radius, double Z0, double Z1,
		const FString& MaterialId, double DensityKgM3, bool& bOutOk);
	spf::Snapshot MakeTetraSnapshot(const FString& BodyId, const FString& SnapshotId, double Scale,
		const FString& MaterialId, double DensityKgM3, bool& bOutOk);

	// Executes real staged SPF convex core; no Python/JSON/mock fallback.
	FSangiusCutOutput ExecuteConvexCut(const spf::Snapshot& Snapshot, const spf::PlaneOperation& Operation,
		const std::unordered_set<std::string>& KnownMaterialIds);

	// Harness-only negative control transforms applied to a valid proposal/output copy; never production path.
	enum class ENegativeControl : uint8
	{
		None,
		MaterialLabelSwap,
		UnitConversionError,
		WrongComInertia,
		NonFiniteOutput,
		DuplicateReplay,
		StaleSnapshot
	};
	bool ApplyNegativeControl(FSangiusCutOutput& InOut, ENegativeControl Control);

	// Optional homogeneous backend status (R0 ratified scope only; requires owner slot + pinned cache build).
	FString GetOptionalBackendUeStatus();
}
