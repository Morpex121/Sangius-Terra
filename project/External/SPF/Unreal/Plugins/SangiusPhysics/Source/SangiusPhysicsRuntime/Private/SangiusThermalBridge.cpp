#include "SangiusThermalBridge.h"
#include "SangiusMaterialCatalog.h"

#include "spf/ThermalSnapshot.h"

#include <fstream>
#include <string>

namespace SangiusPhysics
{
namespace
{
std::string SpfBridgeToStd(const FString& S)
{
	return std::string(TCHAR_TO_UTF8(*S));
}

FString SpfBridgeFromStd(const std::string& S)
{
	return FString(UTF8_TO_TCHAR(S.c_str()));
}

void SpfBridgeSetStatus(FThermalStatus& Out, const spf::FThermalOpStatus& In)
{
	Out.bOk = In.bOk;
	Out.Status = SpfBridgeFromStd(In.Status);
	Out.ErrorCode = SpfBridgeFromStd(In.ErrorCode);
	Out.ErrorMessage = SpfBridgeFromStd(In.ErrorMessage);
}

FString SpfBridgeErrorText(const spf::FThermalOpStatus& In)
{
	FString Code = SpfBridgeFromStd(In.ErrorCode);
	FString Msg = SpfBridgeFromStd(In.ErrorMessage);
	return Code.IsEmpty() ? Msg : FString::Printf(TEXT("%s: %s"), *Code, *Msg);
}

void SpfBridgeFillState(const FString& MaterialId, const FString& RevisionId, double MassKg,
	const spf::FThermalStateView& View, const spf::FThermalOpStatus& Op, FThermalStateInfo& Out)
{
	Out = FThermalStateInfo{};
	SpfBridgeSetStatus(Out.Status, Op);
	Out.bValid = true;
	Out.MaterialId = MaterialId;
	Out.RevisionId = RevisionId;
	Out.MassKg = MassKg;
	Out.TemperatureK = static_cast<double>(View.TemperatureK);
	Out.Phase = SpfBridgeFromStd(spf::PhaseName(View.Phase));
	Out.PhaseCode = static_cast<int32>(View.Phase);
	Out.SolidFraction = static_cast<double>(View.SolidFraction);
	Out.bHasSolidFraction = View.bHasSolidFraction;
	Out.bPartialFusion = (View.SolidFraction > 1.0e-6f && View.SolidFraction < 1.0f - 1.0e-6f);
	Out.LiquidFractionStatus = TEXT("NOT_SUPPORTED: canonical thermal core tracks no liquid/vapor mixture fraction");
	Out.VaporFractionStatus = TEXT("NOT_SUPPORTED: canonical thermal core tracks no vapor fraction");
	Out.InternalEnergyJ = static_cast<double>(View.InternalEnergyJ);
	Out.EnthalpyJPerKg = static_cast<double>(View.EnthalpyJPerKg);
}

void SpfBridgeFillLedger(const spf::FThermalLedgerView& L, const spf::FThermalOpStatus& Op,
	FThermalLedgerInfo& Out)
{
	Out = FThermalLedgerInfo{};
	SpfBridgeSetStatus(Out.Status, Op);
	Out.SignedEnergyInputJ = L.SignedEnergyInputJ;
	Out.RequestedHeatJ = L.RequestedHeatJ;
	Out.AppliedHeatJ = L.AppliedHeatJ;
	Out.UnappliedEnergyJ = L.UnappliedEnergyJ;
	Out.RejectedEnergyJ = L.RejectedEnergyJ;
	Out.RejectionReason = SpfBridgeFromStd(L.RejectionReason);
	Out.InternalEnergyBeforeJ = static_cast<double>(L.InternalEnergyBeforeJ);
	Out.InternalEnergyAfterJ = L.InternalEnergyAfterJ;
	Out.ResidualJ = L.ResidualJ;
	Out.AppliedResidualJ = L.AppliedResidualJ;
	Out.RequestedResidualJ = L.RequestedResidualJ;
	Out.ClampedHeatJ = L.ClampedHeatJ;
	Out.bEnergyConserved = L.bEnergyConserved;
	Out.bRequestedEnergyConserved = L.bRequestedEnergyConserved;
	Out.bClamped = L.bClamped;
	Out.LedgerStatus = SpfBridgeFromStd(L.LedgerStatus);
}

void SpfBridgeFillSummary(const spf::FThermalSnapshotView& Snap, const spf::FThermalOpStatus& Op,
	FThermalSnapshotSummary& Out)
{
	Out = FThermalSnapshotSummary{};
	SpfBridgeSetStatus(Out.Status, Op);
	Out.SchemaVersion = SpfBridgeFromStd(Snap.SchemaVersion);
	Out.MaterialId = SpfBridgeFromStd(Snap.MaterialId);
	Out.RevisionId = SpfBridgeFromStd(Snap.MaterialRevision.RevisionId);
	Out.CatalogRow = Snap.MaterialRevision.CatalogRow;
	Out.ChecksumAlgorithm = SpfBridgeFromStd(Snap.ChecksumAlgorithm);
	Out.ChecksumValue = SpfBridgeFromStd(Snap.ChecksumValue);
	Out.CanonicalFormat = SpfBridgeFromStd(Snap.ChecksumCanonicalFormat);
	Out.bChecksumVerified = Op.bOk;
	Out.bRevisionVerified = Op.bOk;
	Out.bRestored = Op.bOk;
}
} // namespace

struct FSangiusThermalBridge::FImpl
{
	bool bInitialized = false;
	FString CatalogPath;
	spf::FThermalSession Session;
};

FSangiusThermalBridge::FSangiusThermalBridge() : Impl(MakeUnique<FImpl>()) {}
FSangiusThermalBridge::~FSangiusThermalBridge() = default;

bool FSangiusThermalBridge::Initialize(const FString& CatalogPath, FString& OutError)
{
	FString Resolved = CatalogPath;
	if (Resolved.IsEmpty())
	{
		Resolved = USangiusPhysicsSubsystem::ResolveCatalogPath();
	}
	std::ifstream Probe(SpfBridgeToStd(Resolved), std::ios::binary);
	if (!Probe)
	{
		OutError = FString::Printf(TEXT("CATALOG_ERROR: cannot open canonical catalog: %s"), *Resolved);
		return false;
	}
	Impl->CatalogPath = Resolved;
	Impl->Session = spf::FThermalSession{};
	Impl->bInitialized = true;
	OutError.Reset();
	return true;
}

bool FSangiusThermalBridge::IsInitialized() const
{
	return Impl.IsValid() && Impl->bInitialized;
}

FString FSangiusThermalBridge::GetCatalogPath() const
{
	return Impl.IsValid() ? Impl->CatalogPath : FString();
}

FThermalMaterialInfo FSangiusThermalBridge::FindMaterial(const FString& MaterialId) const
{
	FThermalMaterialInfo Out;
	Out.Status.Status = TEXT("ERROR");
	spf::FThermalOpStatus Op;
	if (!IsInitialized())
	{
		Op.ErrorCode = "NOT_INITIALIZED";
		Op.ErrorMessage = "thermal bridge catalog is not initialized";
		SpfBridgeSetStatus(Out.Status, Op);
		return Out;
	}
	spf::MaterialRecord Rec;
	std::string Err;
	if (!spf::LoadMaterialById(SpfBridgeToStd(Impl->CatalogPath), SpfBridgeToStd(MaterialId), Rec, Err))
	{
		Op.ErrorCode = Err.find("not found") != std::string::npos ? "MATERIAL_NOT_FOUND" : "CATALOG_ERROR";
		Op.ErrorMessage = Err;
		SpfBridgeSetStatus(Out.Status, Op);
		return Out;
	}
	spf::FThermalMaterialRevisionView Rev;
	spf::MakeThermalMaterialRevision(Rec, SpfBridgeToStd(Impl->CatalogPath), Rev);
	Op.bOk = true;
	Op.Status = "OK";
	SpfBridgeSetStatus(Out.Status, Op);
	Out.MaterialId = SpfBridgeFromStd(Rec.Id);
	Out.DisplayName = SpfBridgeFromStd(Rec.Name);
	Out.Category = SpfBridgeFromStd(Rec.Category);
	Out.PhysicalType = SpfBridgeFromStd(Rec.PhysicalType);
	Out.Flags = SpfBridgeFromStd(Rec.Flags);
	Out.CatalogRow = Rec.SourceLine;
	Out.SourceCommit = SpfBridgeFromStd(Rev.SourceCommit);
	Out.RevisionId = SpfBridgeFromStd(Rev.RevisionId);
	Out.CatalogPath = Impl->CatalogPath;
	Out.bHasTMelt = Rec.MeltingPoint > 0.0f;
	Out.bHasTBoil = Rec.BoilingPoint > 0.0f;
	Out.TMeltK = static_cast<double>(Rec.MeltingPoint);
	Out.TBoilK = static_cast<double>(Rec.BoilingPoint);
	return Out;
}

bool FSangiusThermalBridge::CreateThermalState(const FString& MaterialId, double MassKg,
	double InitialTemperatureK, FThermalStateInfo& OutState, FString& OutError)
{
	OutState = FThermalStateInfo{};
	if (!IsInitialized())
	{
		OutError = TEXT("NOT_INITIALIZED: thermal bridge catalog is not initialized");
		return false;
	}
	spf::FThermalSession Next;
	spf::FThermalOpStatus Op;
	if (!spf::InitializeThermalSession(SpfBridgeToStd(Impl->CatalogPath), SpfBridgeToStd(MaterialId),
			MassKg, InitialTemperatureK, Next, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutState.Status, Op);
		return false;
	}
	spf::FThermalStateView View;
	spf::ReadThermalState(Next, View, Op);
	Impl->Session = Next;
	SpfBridgeFillState(SpfBridgeFromStd(Next.Record.Id), SpfBridgeFromStd(Next.Revision.RevisionId),
		static_cast<double>(Next.MassKg), View, Op, OutState);
	OutError.Reset();
	return true;
}

bool FSangiusThermalBridge::ApplySignedEnergy(double SignedEnergyJ, FThermalLedgerInfo& OutLedger,
	FThermalStateInfo& OutState, FString& OutError)
{
	OutLedger = FThermalLedgerInfo{};
	OutState = FThermalStateInfo{};
	if (!IsInitialized() || !Impl->Session.bValid)
	{
		OutError = TEXT("INVALID_SESSION: create or restore thermal state first");
		OutLedger.Status.ErrorCode = TEXT("INVALID_SESSION");
		OutLedger.Status.ErrorMessage = OutError;
		return false;
	}
	spf::FThermalStateView Before, After;
	spf::FThermalLedgerView Ledger;
	spf::FThermalOpStatus Op;
	if (!spf::ApplyThermalEnergy(Impl->Session, SignedEnergyJ, Before, After, Ledger, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeFillLedger(Ledger, Op, OutLedger);
		SpfBridgeSetStatus(OutState.Status, Op);
		return false;
	}
	SpfBridgeFillLedger(Ledger, Op, OutLedger);
	SpfBridgeFillState(SpfBridgeFromStd(Impl->Session.Record.Id),
		SpfBridgeFromStd(Impl->Session.Revision.RevisionId), static_cast<double>(Impl->Session.MassKg),
		After, Op, OutState);
	OutError.Reset();
	return true;
}

bool FSangiusThermalBridge::ReadState(FThermalStateInfo& OutState, FString& OutError) const
{
	OutState = FThermalStateInfo{};
	if (!IsInitialized() || !Impl->Session.bValid)
	{
		OutError = TEXT("INVALID_SESSION: thermal state is not initialized or restored");
		OutState.Status.ErrorCode = TEXT("INVALID_SESSION");
		OutState.Status.ErrorMessage = OutError;
		return false;
	}
	spf::FThermalStateView View;
	spf::FThermalOpStatus Op;
	if (!spf::ReadThermalState(Impl->Session, View, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutState.Status, Op);
		return false;
	}
	SpfBridgeFillState(SpfBridgeFromStd(Impl->Session.Record.Id),
		SpfBridgeFromStd(Impl->Session.Revision.RevisionId), static_cast<double>(Impl->Session.MassKg),
		View, Op, OutState);
	OutError.Reset();
	return true;
}

bool FSangiusThermalBridge::CreateSnapshot(const FString& MaterialId, double MassKg,
	double InitialTemperatureK, double SignedEnergyJ, FString& OutSnapshotJson,
	FThermalSnapshotSummary& OutSummary, FString& OutError) const
{
	OutSnapshotJson.Reset();
	OutSummary = FThermalSnapshotSummary{};
	if (!IsInitialized())
	{
		OutError = TEXT("NOT_INITIALIZED: thermal bridge catalog is not initialized");
		return false;
	}
	spf::FThermalSnapshotView Snap;
	spf::FThermalOpStatus Op;
	if (!spf::BuildThermalSnapshot(SpfBridgeToStd(Impl->CatalogPath), SpfBridgeToStd(MaterialId),
			MassKg, InitialTemperatureK, SignedEnergyJ, Snap, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutSummary.Status, Op);
		return false;
	}
	OutSnapshotJson = SpfBridgeFromStd(spf::SerializeThermalSnapshotResponse(Snap));
	SpfBridgeFillSummary(Snap, Op, OutSummary);
	OutError.Reset();
	return true;
}

bool FSangiusThermalBridge::RestoreSnapshot(const FString& SnapshotJson,
	FThermalStateInfo& OutState, FThermalSnapshotSummary& OutSummary, FString& OutError)
{
	OutState = FThermalStateInfo{};
	OutSummary = FThermalSnapshotSummary{};
	if (!IsInitialized())
	{
		OutError = TEXT("NOT_INITIALIZED: thermal bridge catalog is not initialized");
		return false;
	}
	spf::FThermalSnapshotView Snap;
	spf::FThermalOpStatus Op;
	if (!spf::ParseThermalSnapshotJson(SpfBridgeToStd(SnapshotJson), Snap, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutSummary.Status, Op);
		return false;
	}
	spf::FThermalSession Next;
	if (!spf::RestoreThermalSession(SpfBridgeToStd(Impl->CatalogPath), Snap, Next, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutSummary.Status, Op);
		return false;
	}
	spf::FThermalStateView View;
	spf::ReadThermalState(Next, View, Op);
	Impl->Session = Next;
	SpfBridgeFillState(SpfBridgeFromStd(Next.Record.Id), SpfBridgeFromStd(Next.Revision.RevisionId),
		static_cast<double>(Next.MassKg), View, Op, OutState);
	SpfBridgeFillSummary(Snap, Op, OutSummary);
	OutSummary.bRestored = true;
	OutError.Reset();
	return true;
}

bool FSangiusThermalBridge::ReplaySnapshot(const FString& SnapshotJson,
	FThermalReplayInfo& OutReplay, FString& OutError) const
{
	OutReplay = FThermalReplayInfo{};
	if (!IsInitialized())
	{
		OutError = TEXT("NOT_INITIALIZED: thermal bridge catalog is not initialized");
		return false;
	}
	spf::FThermalSnapshotView Snap, Replay;
	spf::FThermalOpStatus Op;
	if (!spf::ParseThermalSnapshotJson(SpfBridgeToStd(SnapshotJson), Snap, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutReplay.Status, Op);
		return false;
	}
	OutReplay.ExpectedChecksum = SpfBridgeFromStd(Snap.ChecksumValue);
	spf::FThermalSession Restored;
	if (!spf::RestoreThermalSession(SpfBridgeToStd(Impl->CatalogPath), Snap, Restored, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutReplay.Status, Op);
		return false;
	}
	OutReplay.bRestoredStateVerified = true;
	if (!spf::ReplayThermalSnapshot(SpfBridgeToStd(Impl->CatalogPath), Snap, Replay, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutReplay.Status, Op);
		return false;
	}
	OutReplay.ReplayedChecksum = SpfBridgeFromStd(Replay.ChecksumValue);
	OutReplay.bReplayVerified = true;
	SpfBridgeSetStatus(OutReplay.Status, Op);
	OutError.Reset();
	return true;
}

bool FSangiusThermalBridge::RestoreAndApply(const FString& SnapshotJson, double SignedEnergyJ,
	FThermalStateInfo& OutState, FThermalLedgerInfo& OutLedger, FThermalSnapshotSummary& OutSummary,
	FString& OutError)
{
	OutState = FThermalStateInfo{};
	OutLedger = FThermalLedgerInfo{};
	OutSummary = FThermalSnapshotSummary{};
	if (!IsInitialized())
	{
		OutError = TEXT("NOT_INITIALIZED: thermal bridge catalog is not initialized");
		return false;
	}
	spf::FThermalSnapshotView Snap;
	spf::FThermalOpStatus Op;
	if (!spf::ParseThermalSnapshotJson(SpfBridgeToStd(SnapshotJson), Snap, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutSummary.Status, Op);
		return false;
	}
	spf::FThermalSession Next;
	if (!spf::RestoreThermalSession(SpfBridgeToStd(Impl->CatalogPath), Snap, Next, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeSetStatus(OutSummary.Status, Op);
		return false;
	}
	spf::FThermalStateView Before, After;
	spf::FThermalLedgerView Ledger;
	if (!spf::ApplyThermalEnergy(Next, SignedEnergyJ, Before, After, Ledger, Op))
	{
		OutError = SpfBridgeErrorText(Op);
		SpfBridgeFillLedger(Ledger, Op, OutLedger);
		SpfBridgeSetStatus(OutSummary.Status, Op);
		return false;
	}
	// Commit only after restore + energy application both succeed.
	Impl->Session = Next;
	SpfBridgeFillState(SpfBridgeFromStd(Next.Record.Id), SpfBridgeFromStd(Next.Revision.RevisionId),
		static_cast<double>(Next.MassKg), After, Op, OutState);
	SpfBridgeFillLedger(Ledger, Op, OutLedger);
	SpfBridgeFillSummary(Snap, Op, OutSummary);
	OutSummary.bRestored = true;
	OutError.Reset();
	return true;
}
} // namespace SangiusPhysics
