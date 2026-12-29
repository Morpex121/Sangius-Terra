#include "SangiusMatterRuntimeAdapter.h"
#include "SangiusStagedManifest.generated.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include <limits>

namespace
{
std::unordered_set<std::string> KnownIds()
{
	return {"Water", "Copper", "Granite", "Quartz"};
}

spf::MaterialState MakeState(const FString& MaterialId, double DensityKgM3)
{
	spf::MaterialState S;
	S.MaterialId = TCHAR_TO_UTF8(*MaterialId);
	S.Phase = "Liquid";
	S.DensityKgM3 = DensityKgM3;
	S.TemperatureK = 300.0;
	S.SpecificInternalEnergyJPerKg = 100.0;
	S.bHasSpecificCharge = false;
	return S;
}
}

namespace SangiusMatterAdapter
{
	FVector SpfMetersToUeCm(const spf::Vec3& In)
	{
		// Declared mapping; verify axes/units against local UE headers during owner-slot run.
		return FVector(In.X * 100.0, -In.Y * 100.0, In.Z * 100.0);
	}

	FVector UeCmToSpfMeters(const FVector& In)
	{
		return FVector(In.X / 100.0, -In.Y / 100.0, In.Z / 100.0);
	}

	FVector SpfMetersPerSecToUeCmS(const spf::Vec3& In)
	{
		return FVector(In.X * 100.0, -In.Y * 100.0, In.Z * 100.0);
	}

	FVector SpfAngularRadSToUeRadS(const spf::Vec3& In)
	{
		// Provisional component mapping; UE angular conventions must be verified by runtime readback.
		return FVector(In.X, In.Y, In.Z);
	}

	FVector SpfMomentumToUe(const spf::Vec3& In)
	{
		return FVector(In.X * 100.0, -In.Y * 100.0, In.Z * 100.0);
	}

	FVector SpfToUeHandednessMeters(const spf::Vec3& In)
	{
		return FVector(In.X, -In.Y, In.Z);
	}

	double SpfInertiaKgM2ToUeKgCm2(double InKgM2)
	{
		return InKgM2 * 10000.0;
	}

	FSangiusAdapterIdentity GetIdentity()
	{
		FSangiusAdapterIdentity I;
		I.StagedManifestSha256 = TEXT(SPF_UE_LAB_STAGED_MANIFEST_SHA256);
		I.LoadedModulePath = FPaths::ConvertRelativePathToFull(FPlatformProcess::ExecutableName());
#if UE_BUILD_DEBUG
		I.BuildConfiguration = TEXT("Debug");
#elif UE_BUILD_SHIPPING
		I.BuildConfiguration = TEXT("Shipping");
#else
		I.BuildConfiguration = TEXT("Development_or_Other");
#endif
#if defined(SPF_UE_LAB_STAGED_CORE) && SPF_UE_LAB_STAGED_CORE == 1
		I.bCoreIdentityValid = !I.StagedManifestSha256.IsEmpty() && I.StagedManifestSha256 != TEXT("MISSING");
#else
		I.bCoreIdentityValid = false;
#endif
		return I;
	}

	bool ValidateStagedHashText(const FString& StagedHash)
	{
		return StagedHash.Len() == 64 && StagedHash == FString(TEXT(SPF_UE_LAB_STAGED_MANIFEST_SHA256));
	}

	bool ValidateCoreIdentity(FSangiusAdapterStatus& OutStatus)
	{
		const FSangiusAdapterIdentity I = GetIdentity();
		OutStatus.bOk = ValidateStagedHashText(I.StagedManifestSha256) && !I.LoadedModulePath.IsEmpty();
		OutStatus.Status = OutStatus.bOk ? TEXT("CORE_IDENTITY_OK") : TEXT("REFUSED_CORE_IDENTITY_MISMATCH");
		OutStatus.ReasonCode = OutStatus.bOk ? TEXT("") : TEXT("REFUSED_CORE_IDENTITY_MISMATCH");
		OutStatus.ReasonMessage = OutStatus.bOk ? TEXT("staged canonical core manifest hash present") : TEXT("staged core identity missing/invalid");
		return OutStatus.bOk;
	}

	spf::Snapshot MakeBoxSnapshot(const FString& BodyId, const FString& SnapshotId, double X0, double X1, double Y0, double Y1, double Z0, double Z1,
		const FString& MaterialId, double DensityKgM3, bool& bOutOk)
	{
		spf::Snapshot Snapshot;
		Snapshot.BodyId = TCHAR_TO_UTF8(*BodyId);
		Snapshot.SnapshotId = TCHAR_TO_UTF8(*SnapshotId);
		bool bMeshOk = false;
		Snapshot.Geometry = spf::MakeBoxMesh(X0, X1, Y0, Y1, Z0, Z1, bMeshOk);
		bOutOk = bMeshOk;
		Snapshot.State.bHomogeneous = true;
		Snapshot.State.bHasHomogeneousField = true;
		Snapshot.State.bHasRegionsField = false;
		Snapshot.State.Homogeneous = MakeState(MaterialId, DensityKgM3);
		Snapshot.Origin = {0.0, 0.0, 0.0};
		Snapshot.LinearVelocity = {0.0, 0.0, 0.0};
		Snapshot.AngularVelocity = {0.0, 0.0, 0.0};
		return Snapshot;
	}

	spf::Snapshot MakePrismSnapshot(const FString& BodyId, const FString& SnapshotId, int32 Sides, double Radius, double Z0, double Z1,
		const FString& MaterialId, double DensityKgM3, bool& bOutOk)
	{
		spf::Snapshot Snapshot;
		Snapshot.BodyId = TCHAR_TO_UTF8(*BodyId);
		Snapshot.SnapshotId = TCHAR_TO_UTF8(*SnapshotId);
		bool bMeshOk = false;
		Snapshot.Geometry = spf::MakePrismMesh(Sides, Radius, Z0, Z1, bMeshOk);
		bOutOk = bMeshOk;
		Snapshot.State.bHomogeneous = true;
		Snapshot.State.bHasHomogeneousField = true;
		Snapshot.State.bHasRegionsField = false;
		Snapshot.State.Homogeneous = MakeState(MaterialId, DensityKgM3);
		Snapshot.Origin = {0.0, 0.0, 0.0};
		return Snapshot;
	}

	spf::Snapshot MakeTetraSnapshot(const FString& BodyId, const FString& SnapshotId, double Scale,
		const FString& MaterialId, double DensityKgM3, bool& bOutOk)
	{
		spf::Snapshot Snapshot;
		Snapshot.BodyId = TCHAR_TO_UTF8(*BodyId);
		Snapshot.SnapshotId = TCHAR_TO_UTF8(*SnapshotId);
		bool bMeshOk = false;
		Snapshot.Geometry = spf::MakeTetraMesh(Scale, spf::Vec3{0.0, 0.0, 0.0}, bMeshOk);
		bOutOk = bMeshOk;
		Snapshot.State.bHomogeneous = true;
		Snapshot.State.bHasHomogeneousField = true;
		Snapshot.State.bHasRegionsField = false;
		Snapshot.State.Homogeneous = MakeState(MaterialId, DensityKgM3);
		Snapshot.Origin = {0.0, 0.0, 0.0};
		return Snapshot;
	}

	FSangiusCutOutput ExecuteConvexCut(const spf::Snapshot& Snapshot, const spf::PlaneOperation& Operation,
		const std::unordered_set<std::string>& KnownMaterialIds)
	{
		FSangiusCutOutput Out;
		FSangiusAdapterStatus IdStatus;
		if (!ValidateCoreIdentity(IdStatus))
		{
			Out.Status = IdStatus;
			return Out;
		}
		spf::CutResult R;
		const bool bComputed = spf::ComputeCut(Snapshot, Operation, KnownMaterialIds, R);
		Out.bOk = bComputed && R.Status == "PARTITION_OK";
		Out.ProposalId = UTF8_TO_TCHAR(R.ProposalId.c_str());
		Out.OperationId = UTF8_TO_TCHAR(R.OperationId.c_str());
		Out.ParentBodyId = UTF8_TO_TCHAR(R.ParentBodyId.c_str());
		Out.ParentSnapshotId = UTF8_TO_TCHAR(R.ParentSnapshotId.c_str());
		Out.RefusalCode = UTF8_TO_TCHAR(R.RefusalCode.c_str());
		Out.GeometryScope = UTF8_TO_TCHAR(R.GeometryScope.c_str());
		Out.bNoop = R.bNoop;
		Out.bParentUnchanged = R.bParentUnchanged;
		Out.Status.bOk = Out.bOk;
		Out.Status.Status = UTF8_TO_TCHAR(R.Status.c_str());
		Out.Status.ReasonCode = UTF8_TO_TCHAR(R.RefusalCode.c_str());
		Out.Status.ReasonMessage = UTF8_TO_TCHAR(R.Reason.c_str());
		if (!Out.bOk)
		{
			return Out;
		}
		spf::ValidationReport V;
		if (!spf::ValidateProposal(Snapshot, R, KnownMaterialIds, V) || !V.bPass)
		{
			Out.bOk = false;
			Out.Status.bOk = false;
			Out.Status.Status = TEXT("REFUSED_VALIDATION_FAILED");
			Out.Status.ReasonCode = UTF8_TO_TCHAR(V.ErrorCode.c_str());
			Out.Status.ReasonMessage = TEXT("SPF ValidateProposal rejected proposal");
			Out.Fragments.Reset();
			return Out;
		}
		for (const spf::PieceResult& P : R.Parts)
		{
			FSangiusFragmentView F;
			F.ChildId = UTF8_TO_TCHAR(P.ChildId.c_str());
			F.Side = UTF8_TO_TCHAR(P.Side.c_str());
			F.ComponentIndex = P.ComponentIndex;
			for (const spf::Vec3& Vv : P.Geometry.Vertices)
			{
				F.VerticesCm.Add(SpfMetersToUeCm(Vv));
			}
			for (const std::array<int, 3>& T : P.Geometry.Faces)
			{
				F.Triangles.Add(T[0]); F.Triangles.Add(T[1]); F.Triangles.Add(T[2]);
			}
			F.CenterOfMassCm = SpfMetersToUeCm(P.Props.CenterOfMass);
			F.FirstMomentKgCm = SpfMomentumToUe(P.Props.FirstMoment);
			F.VolumeM3 = P.Props.VolumeM3;
			F.MassKg = P.Props.MassKg;
			for (int I = 0; I < 3; ++I)
			{
				for (int J = 0; J < 3; ++J)
				{
					F.InertiaKgM2[I][J] = P.Props.InertiaCOM[I][J];
					F.InertiaUeKgCm2[I][J] = SpfInertiaKgM2ToUeKgCm2(P.Props.InertiaCOM[I][J]);
				}
			}
			F.InternalEnergyJ = P.InternalEnergyJ;
			F.ChargeC = P.ChargeC;
			F.bChargeKnown = P.bChargeKnown;
			F.CapAreaM2 = P.CapAreaM2;
			F.MaterialStateSummary = FString::Printf(TEXT("materials=%d phases=%d"), (int32)P.MassByMaterial.size(), (int32)P.MassByPhase.size());
			for (const auto& KV : P.MassByMaterial)
			{
				F.MassByMaterialKg.Add(UTF8_TO_TCHAR(KV.first.c_str()), KV.second);
			}
			F.LinearVelocityCmS = SpfMetersPerSecToUeCmS(P.LinearVelocity);
			F.AngularVelocityRadS = SpfAngularRadSToUeRadS(P.AngularVelocity);
			Out.Fragments.Add(MoveTemp(F));
		}
		Out.Conservation.ParentMassKg = R.ParentProps.MassKg;
		Out.Conservation.ChildMassSumKg = R.Diag.MassChildrenSumKg;
		Out.Conservation.MassDeltaKg = R.Ledger.MassRemainderKg;
		Out.Conservation.ParentInternalEnergyJ = R.ParentInternalEnergyJ;
		Out.Conservation.ChildInternalEnergySumJ = R.Energy.InternalEnergyChildrenJ;
		Out.Conservation.InternalEnergyDeltaJ = R.Diag.InternalEnergyErrorJ;
		Out.Conservation.ParentLinearMomentum = FVector(R.ParentProps.MassKg * R.ParentLinearVelocity.X, R.ParentProps.MassKg * R.ParentLinearVelocity.Y, R.ParentProps.MassKg * R.ParentLinearVelocity.Z);
		Out.Conservation.LinearMomentumDelta = FVector(R.Diag.LinearMomentumError.X, R.Diag.LinearMomentumError.Y, R.Diag.LinearMomentumError.Z);
		Out.Conservation.AngularMomentumDelta = FVector(R.Diag.AngularMomentumError.X, R.Diag.AngularMomentumError.Y, R.Diag.AngularMomentumError.Z);
		Out.Conservation.ParentKineticJ = R.ParentKineticTotalJ;
		Out.Conservation.ChildKineticSumJ = R.Energy.KineticEnergyChildrenJ;
		Out.Conservation.KineticDeltaJ = R.Diag.KineticEnergyErrorJ;
		Out.Conservation.CompensationJ = R.Energy.CompensationJ;
		Out.Conservation.PhysicalCuttingLaw = UTF8_TO_TCHAR(R.Energy.PhysicalCuttingLaw.c_str());
		Out.Conservation.bChecksPass = R.Validation.bPass && R.Diag.bChecksTol;
		return Out;
	}

	bool ApplyNegativeControl(FSangiusCutOutput& InOut, ENegativeControl Control)
	{
		// Harness/injection only; caller asserts independent checker detects corruption. Never production.
		if (!InOut.bOk || InOut.Fragments.Num() == 0)
		{
			return false;
		}
		switch (Control)
		{
		case ENegativeControl::MaterialLabelSwap:
			InOut.Fragments[0].MaterialStateSummary = TEXT("INJECTED_MATERIAL_LABEL_SWAP");
			return true;
		case ENegativeControl::UnitConversionError:
			InOut.Fragments[0].MassKg *= 1000.0;
			return true;
		case ENegativeControl::WrongComInertia:
			InOut.Fragments[0].CenterOfMassCm += FVector(1000.0, 0.0, 0.0);
			InOut.Fragments[0].InertiaUeKgCm2[0][0] *= 2.0;
			return true;
		case ENegativeControl::NonFiniteOutput:
			InOut.Fragments[0].VolumeM3 = std::numeric_limits<double>::quiet_NaN();
			return true;
		case ENegativeControl::DuplicateReplay:
		{
			const FSangiusFragmentView Copy = InOut.Fragments[0];
			InOut.Fragments.Add(Copy);
			return true;
		}
		case ENegativeControl::StaleSnapshot:
			InOut.ParentSnapshotId = TEXT("STALE_SNAPSHOT_INJECTED");
			return true;
		default:
			return false;
		}
	}

	FString GetOptionalBackendUeStatus()
	{
		// R0 ratified only bounded homogeneous scope; UE optional adapter build/run not executed without owner slot.
		return TEXT("UE_OPTIONAL_BACKEND_BLOCKED_OWNER_SLOT_NO_UE_BUILD_NO_UE_PINNED_CACHE_LINK");
	}
}
