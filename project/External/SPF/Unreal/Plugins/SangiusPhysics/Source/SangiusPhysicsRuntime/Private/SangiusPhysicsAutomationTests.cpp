#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/PlatformTime.h"
#include "SangiusMaterialCatalog.h"
#include "SangiusThermalBridge.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
TArray<FString> SpfSplitTsv(const FString& Line)
{
	TArray<FString> Out;
	FString Cur;
	for (int32 i = 0; i < Line.Len(); ++i)
	{
		if (Line[i] == TEXT('\t'))
		{
			Out.Add(Cur);
			Cur.Empty();
		}
		else if (Line[i] != TEXT('\r'))
		{
			Cur += Line[i];
		}
	}
	Out.Add(Cur);
	return Out;
}

FString SpfField(const TArray<FString>& Cells, const TMap<FString, int32>& Columns, const TCHAR* Name)
{
	const int32* Idx = Columns.Find(Name);
	if (!Idx || !Cells.IsValidIndex(*Idx)) return FString();
	return Cells[*Idx];
}

bool SpfParseNumber(const FString& Text, double& Out)
{
	if (Text.IsEmpty()) return false;
	if (Text.Equals(TEXT("NaN"), ESearchCase::IgnoreCase))
	{
		Out = std::numeric_limits<double>::quiet_NaN();
		return true;
	}
	if (Text.Equals(TEXT("Inf"), ESearchCase::IgnoreCase) || Text.Equals(TEXT("+Inf"), ESearchCase::IgnoreCase))
	{
		Out = std::numeric_limits<double>::infinity();
		return true;
	}
	if (Text.Equals(TEXT("-Inf"), ESearchCase::IgnoreCase))
	{
		Out = -std::numeric_limits<double>::infinity();
		return true;
	}
	Out = FCString::Atod(*Text);
	return true;
}

bool SpfCheckState(const FString& CaseId, const TCHAR* Label,
	const SangiusPhysics::FThermalStateInfo& State,
	double ExpectedT, const FString& ExpectedPhase, double ExpectedSf, double ExpectedE,
	FString& OutDetail)
{
	const double TempTol = FMath::Max(0.05, 1.0e-5 * FMath::Max(FMath::Abs(ExpectedT), 1.0));
	const double EnergyTol = 1.0e-4 * FMath::Max(1.0, FMath::Abs(ExpectedE));
	bool bOk = true;
	auto Check = [&](bool Cond, const TCHAR* What)
	{
		if (!Cond)
		{
			bOk = false;
			OutDetail += FString::Printf(TEXT("%s:%s failed; "), *CaseId, What);
		}
	};
	Check(State.bValid, TEXT("state_valid"));
	Check(State.Phase == ExpectedPhase, TEXT("phase"));
	Check(FMath::Abs(State.TemperatureK - ExpectedT) <= TempTol, TEXT("temperature"));
	Check(FMath::Abs(State.SolidFraction - ExpectedSf) <= 1.0e-3, TEXT("solid_fraction"));
	Check(FMath::Abs(State.InternalEnergyJ - ExpectedE) <= EnergyTol, TEXT("internal_energy"));
	Check(State.bHasSolidFraction, TEXT("has_solid_fraction"));
	Check(State.LiquidFractionStatus.StartsWith(TEXT("NOT_SUPPORTED")), TEXT("liquid_fraction_not_fabricated"));
	Check(State.VaporFractionStatus.StartsWith(TEXT("NOT_SUPPORTED")), TEXT("vapor_fraction_not_fabricated"));
	if (ExpectedSf > 1.0e-6 && ExpectedSf < 1.0 - 1.0e-6)
	{
		Check(State.bPartialFusion, TEXT("partial_fusion_distinct_from_legacy_phase"));
	}
	UE_LOG(LogTemp, Verbose, TEXT("SangiusPhysics thermal parity %s %s: T=%.6f phase=%s sf=%.6f E=%.6f"),
		*CaseId, Label, State.TemperatureK, *State.Phase, State.SolidFraction, State.InternalEnergyJ);
	return bOk;
}

bool SpfCheckLedger(const FString& CaseId,
	const SangiusPhysics::FThermalLedgerInfo& Ledger,
	double ExpectedApplied, double ExpectedUnapplied, double ExpectedResidual,
	const FString& ExpectedStatus, const FString& ExpectedReason, double ExpectedEnergy,
	FString& OutDetail)
{
	const double Tol = 1.0e-4 * FMath::Max(FMath::Max(1.0, FMath::Abs(ExpectedEnergy)), FMath::Max(FMath::Abs(ExpectedApplied), FMath::Abs(ExpectedUnapplied)));
	bool bOk = true;
	auto Check = [&](bool Cond, const TCHAR* What)
	{
		if (!Cond)
		{
			bOk = false;
			OutDetail += FString::Printf(TEXT("%s:ledger_%s failed; "), *CaseId, What);
		}
	};
	Check(Ledger.Status.bOk, TEXT("status_ok"));
	Check(Ledger.LedgerStatus == ExpectedStatus, TEXT("ledger_status"));
	Check(Ledger.RejectionReason == ExpectedReason, TEXT("rejection_reason"));
	Check(FMath::Abs(Ledger.AppliedHeatJ - ExpectedApplied) <= Tol, TEXT("applied_heat"));
	Check(FMath::Abs(Ledger.UnappliedEnergyJ - ExpectedUnapplied) <= Tol, TEXT("unapplied_energy"));
	Check(FMath::Abs(Ledger.RejectedEnergyJ - (ExpectedStatus == TEXT("CLAMPED_AT_ZERO_ENERGY") ? ExpectedUnapplied : 0.0)) <= Tol, TEXT("rejected_energy"));
	Check(FMath::Abs(Ledger.ResidualJ - ExpectedResidual) <= Tol, TEXT("residual"));
	if (ExpectedStatus == TEXT("CONSERVED"))
	{
		Check(Ledger.bEnergyConserved && Ledger.bRequestedEnergyConserved && !Ledger.bClamped, TEXT("conserved_flags"));
	}
	else if (ExpectedStatus == TEXT("CLAMPED_AT_ZERO_ENERGY"))
	{
		Check(Ledger.bEnergyConserved && !Ledger.bRequestedEnergyConserved && Ledger.bClamped, TEXT("clamp_flags"));
	}
	return bOk;
}

bool SpfCheckChecksum(const FString& CaseId, const FString& Actual, const FString& Expected, FString& OutDetail)
{
	if (Actual != Expected)
	{
		OutDetail += FString::Printf(TEXT("%s:checksum expected=%s actual=%s; "), *CaseId, *Expected, *Actual);
		return false;
	}
	return true;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSangiusPhysicsCatalogAutomationTest,
	"SangiusPhysics.Catalog.CanonicalCsvParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSangiusPhysicsCatalogAutomationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const FString CsvPath = USangiusPhysicsSubsystem::ResolveCatalogPath();
	TestTrue(TEXT("canonical CSV resolved"), FPaths::FileExists(CsvPath));

	FString Content;
	if (!TestTrue(TEXT("canonical CSV readable"), FFileHelper::LoadFileToString(Content, *CsvPath)))
	{
		return false;
	}
	if (Content.Len() > 0 && Content[0] == 0xFEFF)
	{
		Content.RemoveAt(0);
	}
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines, true);
	int32 DataRows = 0;
	for (int32 i = 1; i < Lines.Num(); ++i)
	{
		if (!Lines[i].TrimStartAndEnd().IsEmpty()) ++DataRows;
	}

	USangiusMaterialCatalog* Catalog = USangiusMaterialCatalog::LoadFromCsv(CsvPath);
	if (!TestNotNull(TEXT("catalog loaded"), Catalog))
	{
		return false;
	}
	// Data-count-free: expected row count comes from the canonical CSV itself.
	TestEqual(TEXT("row count equals independent CSV count"), Catalog->Num(), DataRows);
	UE_LOG(LogTemp, Display, TEXT("SangiusPhysics automation: catalog rows=%d path=%s source_commit=%s"), Catalog->Num(), *CsvPath, *Catalog->SourceCommit);

	FSangiusMaterialRecord Water;
	TestTrue(TEXT("FindById Water"), Catalog->FindById(TEXT("Water"), Water));
	TestEqual(TEXT("Water density"), Water.DensityKgM3, 1000.0);
	TestEqual(TEXT("Water t_melt"), Water.TMeltK, 273.0);
	TestTrue(TEXT("Water has t_boil"), Water.bHasTBoil && Water.TBoilK == 373.0);

	FSangiusMaterialRecord Copper;
	TestTrue(TEXT("FindById Copper"), Catalog->FindById(TEXT("Copper"), Copper));
	TestEqual(TEXT("Copper density"), Copper.DensityKgM3, 8960.0);
	TestEqual(TEXT("Copper kth"), Copper.ThermalConductivity, 401.0);
	TestFalse(TEXT("Copper missing t_boil is reported as absent"), Copper.bHasTBoil);
	TestEqual(TEXT("source commit preserved"), Catalog->SourceCommit, FString(TEXT("de595b56cc575e41d6549271fbfd3178204b9417")));
	// Subsystem bootstrap status/path resolution are exercised by the live module startup/log
	// and by the public ResolveCatalogPath static; subsystem construction requires a GameInstance
	// outer and is intentionally not faked from an editor automation test.
	const FString ResolvedPath = USangiusPhysicsSubsystem::ResolveCatalogPath();
	TestEqual(TEXT("subsystem resolves canonical CSV path"), ResolvedPath, CsvPath);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSangiusThermalBridgeParityAutomationTest,
	"SangiusPhysics.ThermalBridge.Parity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSangiusThermalBridgeParityAutomationTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	const double StartSeconds = FPlatformTime::Seconds();
	const FString TsvPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../Data/Reference/thermal_bridge_parity_cases.tsv"));
	if (!TestTrue(TEXT("thermal parity TSV exists"), FPaths::FileExists(TsvPath)))
	{
		return false;
	}
	FString Content;
	if (!TestTrue(TEXT("thermal parity TSV readable"), FFileHelper::LoadFileToString(Content, *TsvPath)))
	{
		return false;
	}
	if (Content.Len() > 0 && Content[0] == 0xFEFF) Content.RemoveAt(0);
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines, true);
	if (!TestTrue(TEXT("thermal parity TSV has data"), Lines.Num() >= 2))
	{
		return false;
	}
	TArray<FString> Header = SpfSplitTsv(Lines[0]);
	TMap<FString, int32> Columns;
	for (int32 i = 0; i < Header.Num(); ++i) Columns.Add(Header[i], i);

	int32 ScenarioCount = 0;
	int32 FailedCount = 0;
	for (int32 LineIdx = 1; LineIdx < Lines.Num(); ++LineIdx)
	{
		if (Lines[LineIdx].TrimStartAndEnd().IsEmpty()) continue;
		const TArray<FString> Cells = SpfSplitTsv(Lines[LineIdx]);
		const FString Id = SpfField(Cells, Columns, TEXT("id"));
		const FString Kind = SpfField(Cells, Columns, TEXT("kind"));
		const FString Material = SpfField(Cells, Columns, TEXT("material_id"));
		double Mass = 0.0, T0 = 0.0, Heat1 = 0.0, Heat2 = 0.0, Delta = 0.0;
		SpfParseNumber(SpfField(Cells, Columns, TEXT("mass_kg")), Mass);
		SpfParseNumber(SpfField(Cells, Columns, TEXT("t0_K")), T0);
		SpfParseNumber(SpfField(Cells, Columns, TEXT("heat1_J")), Heat1);
		if (!SpfField(Cells, Columns, TEXT("heat2_J")).IsEmpty()) SpfParseNumber(SpfField(Cells, Columns, TEXT("heat2_J")), Heat2);
		if (!SpfField(Cells, Columns, TEXT("delta_energy_J")).IsEmpty()) SpfParseNumber(SpfField(Cells, Columns, TEXT("delta_energy_J")), Delta);
		const FString ExpectedStatus = SpfField(Cells, Columns, TEXT("expected_status"));
		const FString ExpectedError = SpfField(Cells, Columns, TEXT("expected_error_code"));
		const FString ExpectedPhase = SpfField(Cells, Columns, TEXT("expected_phase"));
		double ExpectedT = 0.0, ExpectedSf = 0.0, ExpectedE = 0.0, ExpectedApplied = 0.0, ExpectedUnapplied = 0.0, ExpectedResidual = 0.0;
		SpfParseNumber(SpfField(Cells, Columns, TEXT("expected_temperature_K")), ExpectedT);
		SpfParseNumber(SpfField(Cells, Columns, TEXT("expected_solid_fraction")), ExpectedSf);
		SpfParseNumber(SpfField(Cells, Columns, TEXT("expected_internal_energy_J")), ExpectedE);
		SpfParseNumber(SpfField(Cells, Columns, TEXT("expected_applied_heat_J")), ExpectedApplied);
		SpfParseNumber(SpfField(Cells, Columns, TEXT("expected_unapplied_energy_J")), ExpectedUnapplied);
		SpfParseNumber(SpfField(Cells, Columns, TEXT("expected_residual_J")), ExpectedResidual);
		const FString ExpectedLedgerStatus = SpfField(Cells, Columns, TEXT("expected_ledger_status"));
		const FString ExpectedReason = SpfField(Cells, Columns, TEXT("expected_rejection_reason"));
		const FString ExpectedChecksum = SpfField(Cells, Columns, TEXT("expected_checksum"));

		FString Detail;
		bool bCaseOk = true;
		++ScenarioCount;
		SangiusPhysics::FSangiusThermalBridge Bridge;
		FString Error;
		if (!Bridge.Initialize(Error))
		{
			bCaseOk = false;
			Detail += Id + TEXT(":initialize failed; ");
		}
		else if (ExpectedStatus == TEXT("ERROR"))
		{
			FString SnapJson;
			SangiusPhysics::FThermalSnapshotSummary Summary;
			const bool bSnapOk = Bridge.CreateSnapshot(Material, Mass, T0, Heat1, SnapJson, Summary, Error);
			if (bSnapOk || Summary.Status.ErrorCode != ExpectedError)
			{
				bCaseOk = false;
				Detail += FString::Printf(TEXT("%s:snapshot_error expected=%s actual=%s ok=%d; "), *Id, *ExpectedError, *Summary.Status.ErrorCode, bSnapOk ? 1 : 0);
			}
			SangiusPhysics::FSangiusThermalBridge ApiBridge;
			FString ApiError;
			SangiusPhysics::FThermalStateInfo ApiState;
			ApiBridge.Initialize(ApiError);
			const bool bCreated = ApiBridge.CreateThermalState(Material, Mass, T0, ApiState, ApiError);
			if (!bCreated)
			{
				if (ApiState.Status.ErrorCode != ExpectedError)
				{
					bCaseOk = false;
					Detail += FString::Printf(TEXT("%s:create_error expected=%s actual=%s; "), *Id, *ExpectedError, *ApiState.Status.ErrorCode);
				}
			}
			else
			{
				SangiusPhysics::FThermalLedgerInfo Ledger;
				const bool bApplied = ApiBridge.ApplySignedEnergy(Heat1, Ledger, ApiState, ApiError);
				if (bApplied || Ledger.Status.ErrorCode != ExpectedError)
				{
					bCaseOk = false;
					Detail += FString::Printf(TEXT("%s:apply_error expected=%s actual=%s ok=%d; "), *Id, *ExpectedError, *Ledger.Status.ErrorCode, bApplied ? 1 : 0);
				}
			}
		}
		else if (Kind == TEXT("single"))
		{
			SangiusPhysics::FThermalStateInfo State, ReadBack;
			SangiusPhysics::FThermalLedgerInfo Ledger;
			if (!Bridge.CreateThermalState(Material, Mass, T0, State, Error) ||
				!Bridge.ApplySignedEnergy(Heat1, Ledger, State, Error) ||
				!Bridge.ReadState(ReadBack, Error))
			{
				bCaseOk = false;
				Detail += Id + TEXT(":create/apply/read failed; ");
			}
			else
			{
				bCaseOk &= SpfCheckState(Id, TEXT("apply"), State, ExpectedT, ExpectedPhase, ExpectedSf, ExpectedE, Detail);
				bCaseOk &= SpfCheckState(Id, TEXT("readback"), ReadBack, ExpectedT, ExpectedPhase, ExpectedSf, ExpectedE, Detail);
				bCaseOk &= SpfCheckLedger(Id, Ledger, ExpectedApplied, ExpectedUnapplied, ExpectedResidual, ExpectedLedgerStatus, ExpectedReason, ExpectedE, Detail);
			}
			FString SnapJson;
			SangiusPhysics::FThermalSnapshotSummary Summary;
			SangiusPhysics::FThermalReplayInfo Replay;
			if (!Bridge.CreateSnapshot(Material, Mass, T0, Heat1, SnapJson, Summary, Error) ||
				!SpfCheckChecksum(Id, Summary.ChecksumValue, ExpectedChecksum, Detail) ||
				!Bridge.ReplaySnapshot(SnapJson, Replay, Error) || !Replay.bReplayVerified)
			{
				bCaseOk = false;
				Detail += Id + TEXT(":snapshot/replay failed; ");
			}
		}
		else if (Kind == TEXT("roundtrip"))
		{
			SangiusPhysics::FThermalStateInfo State;
			SangiusPhysics::FThermalLedgerInfo Ledger1;
			FString SnapJson;
			SangiusPhysics::FThermalSnapshotSummary Summary;
			if (!Bridge.CreateThermalState(Material, Mass, T0, State, Error) ||
				!Bridge.ApplySignedEnergy(Heat1, Ledger1, State, Error) ||
				!Bridge.CreateSnapshot(Material, Mass, T0, Heat1, SnapJson, Summary, Error) ||
				!SpfCheckChecksum(Id, Summary.ChecksumValue, ExpectedChecksum, Detail))
			{
				bCaseOk = false;
				Detail += Id + TEXT(":base snapshot failed; ");
			}
			// Restore + apply the cooling step from the serialized snapshot on an independent bridge.
			SangiusPhysics::FSangiusThermalBridge RestoreBridge;
			FString RestoreError;
			RestoreBridge.Initialize(RestoreError);
			SangiusPhysics::FThermalStateInfo RestoredFinal;
			SangiusPhysics::FThermalLedgerInfo RestoredLedger;
			SangiusPhysics::FThermalSnapshotSummary RestoredSummary;
			if (!RestoreBridge.RestoreAndApply(SnapJson, Heat2, RestoredFinal, RestoredLedger, RestoredSummary, RestoreError))
			{
				bCaseOk = false;
				Detail += Id + TEXT(":restore_and_apply failed; ");
			}
			else
			{
				bCaseOk &= SpfCheckState(Id, TEXT("restored_final"), RestoredFinal, ExpectedT, ExpectedPhase, ExpectedSf, ExpectedE, Detail);
				bCaseOk &= SpfCheckLedger(Id, RestoredLedger, ExpectedApplied, ExpectedUnapplied, ExpectedResidual, ExpectedLedgerStatus, ExpectedReason, ExpectedE, Detail);
			}
			// Live continuation from the same state must match restore+apply.
			SangiusPhysics::FThermalLedgerInfo Ledger2;
			if (!Bridge.ApplySignedEnergy(Heat2, Ledger2, State, Error))
			{
				bCaseOk = false;
				Detail += Id + TEXT(":live second step failed; ");
			}
			else
			{
				bCaseOk &= SpfCheckState(Id, TEXT("live_final"), State, ExpectedT, ExpectedPhase, ExpectedSf, ExpectedE, Detail);
			}
		}
		else if (Kind == TEXT("snapshot_restore"))
		{
			FString SnapJson;
			SangiusPhysics::FThermalSnapshotSummary Summary;
			SangiusPhysics::FThermalReplayInfo Replay;
			if (!Bridge.CreateSnapshot(Material, Mass, T0, Heat1, SnapJson, Summary, Error) ||
				!SpfCheckChecksum(Id, Summary.ChecksumValue, ExpectedChecksum, Detail) ||
				!Bridge.ReplaySnapshot(SnapJson, Replay, Error) || !Replay.bReplayVerified)
			{
				bCaseOk = false;
				Detail += Id + TEXT(":base snapshot/replay failed; ");
			}
			SangiusPhysics::FThermalStateInfo Restored;
			SangiusPhysics::FThermalSnapshotSummary RestoredSummary;
			if (!Bridge.RestoreSnapshot(SnapJson, Restored, RestoredSummary, Error))
			{
				bCaseOk = false;
				Detail += Id + TEXT(":restore failed; ");
			}
			else
			{
				double BaseT = 0.0, BaseSf = 0.0, BaseE = 0.0;
				SpfParseNumber(SpfField(Cells, Columns, TEXT("base_temperature_K")), BaseT);
				SpfParseNumber(SpfField(Cells, Columns, TEXT("base_solid_fraction")), BaseSf);
				SpfParseNumber(SpfField(Cells, Columns, TEXT("base_internal_energy_J")), BaseE);
				const FString BasePhase = SpfField(Cells, Columns, TEXT("base_phase"));
				bCaseOk &= SpfCheckState(Id, TEXT("restored_base"), Restored, BaseT, BasePhase, BaseSf, BaseE, Detail);
			}
			SangiusPhysics::FThermalStateInfo Final;
			SangiusPhysics::FThermalLedgerInfo FinalLedger;
			SangiusPhysics::FThermalSnapshotSummary FinalSummary;
			if (!Bridge.RestoreAndApply(SnapJson, Delta, Final, FinalLedger, FinalSummary, Error))
			{
				bCaseOk = false;
				Detail += Id + TEXT(":restore_and_apply failed; ");
			}
			else
			{
				bCaseOk &= SpfCheckState(Id, TEXT("restored_final"), Final, ExpectedT, ExpectedPhase, ExpectedSf, ExpectedE, Detail);
				bCaseOk &= SpfCheckLedger(Id, FinalLedger, ExpectedApplied, ExpectedUnapplied, ExpectedResidual, ExpectedLedgerStatus, ExpectedReason, ExpectedE, Detail);
			}
		}
		else
		{
			bCaseOk = false;
			Detail += Id + TEXT(":unknown kind; ");
		}
		if (!bCaseOk)
		{
			++FailedCount;
			AddError(Detail);
		}
		UE_LOG(LogTemp, Display, TEXT("SangiusPhysics thermal parity case=%s status=%s"), *Id, bCaseOk ? TEXT("PASS") : TEXT("FAIL"));
	}

	// Catalog lookup/revision flags through the bridge (missing t_boil is DATA_MISSING, not invented).
	{
		SangiusPhysics::FSangiusThermalBridge Bridge;
		FString Error;
		if (Bridge.Initialize(Error))
		{
			const auto Copper = Bridge.FindMaterial(TEXT("Copper"));
			const auto Water = Bridge.FindMaterial(TEXT("Water"));
			TestTrue(TEXT("bridge lookup Copper ok"), Copper.Status.bOk && Copper.MaterialId == TEXT("Copper"));
			TestFalse(TEXT("bridge Copper t_boil absent"), Copper.bHasTBoil);
			TestTrue(TEXT("bridge Water t_boil present"), Water.Status.bOk && Water.bHasTBoil);
			TestEqual(TEXT("bridge material revision id"), Copper.RevisionId, FString(TEXT("de595b56cc575e41d6549271fbfd3178204b9417:414")));
		}
		else
		{
			AddError(Error);
		}
	}

	// Stale revision and checksum tamper fixtures must fail with explicit structured codes.
	{
		SangiusPhysics::FSangiusThermalBridge Bridge;
		FString Error;
		Bridge.Initialize(Error);
		const FString StalePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../Data/Reference/thermal_bridge_stale_revision_snapshot.json"));
		const FString TamperedPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("../Data/Reference/thermal_bridge_tampered_snapshot.json"));
		FString StaleJson, TamperedJson;
		TestTrue(TEXT("stale fixture readable"), FFileHelper::LoadFileToString(StaleJson, *StalePath));
		TestTrue(TEXT("tampered fixture readable"), FFileHelper::LoadFileToString(TamperedJson, *TamperedPath));
		SangiusPhysics::FThermalStateInfo State;
		SangiusPhysics::FThermalSnapshotSummary Summary;
		FString SnapError;
		const bool bStaleOk = Bridge.RestoreSnapshot(StaleJson, State, Summary, SnapError);
		TestFalse(TEXT("stale revision restore rejected"), bStaleOk);
		TestEqual(TEXT("stale revision error code"), Summary.Status.ErrorCode, FString(TEXT("STALE_MATERIAL_REVISION")));
		const bool bTamperedOk = Bridge.RestoreSnapshot(TamperedJson, State, Summary, SnapError);
		TestFalse(TEXT("tampered checksum restore rejected"), bTamperedOk);
		TestEqual(TEXT("tampered checksum error code"), Summary.Status.ErrorCode, FString(TEXT("CHECKSUM_MISMATCH")));
	}

	// Independent bridge instances do not contaminate each other's thermal session state.
	{
		SangiusPhysics::FSangiusThermalBridge A, B;
		FString Error;
		SangiusPhysics::FThermalStateInfo StateA, StateB, StateBAfter;
		SangiusPhysics::FThermalLedgerInfo LedgerA;
		const bool bInit = A.Initialize(Error) && B.Initialize(Error);
		const bool bCreate = bInit && A.CreateThermalState(TEXT("Copper"), 2.0, 300.0, StateA, Error) &&
			B.CreateThermalState(TEXT("Water"), 1.0, 300.0, StateB, Error);
		const bool bApply = bCreate && A.ApplySignedEnergy(5000.0, LedgerA, StateA, Error);
		const bool bRead = bApply && B.ReadState(StateBAfter, Error);
		TestTrue(TEXT("independent instances create/apply/read"), bInit && bCreate && bApply && bRead);
		TestTrue(TEXT("other bridge state unchanged"), bRead &&
			FMath::Abs(StateBAfter.TemperatureK - StateB.TemperatureK) <= 1e-9 &&
			FMath::Abs(StateBAfter.InternalEnergyJ - StateB.InternalEnergyJ) <= 1e-6 &&
			StateBAfter.MaterialId == TEXT("Water"));
	}

	const double ElapsedMs = (FPlatformTime::Seconds() - StartSeconds) * 1000.0;
	UE_LOG(LogTemp, Display, TEXT("SangiusPhysics thermal parity result=%s scenarios=%d failed=%d elapsed_ms=%.3f"),
		FailedCount == 0 ? TEXT("PASS") : TEXT("FAIL"), ScenarioCount, FailedCount, ElapsedMs);
	return FailedCount == 0 && !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
