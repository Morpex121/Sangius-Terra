// SPF-THERMAL-BRIDGE-1 canonical snapshot/restore/replay and atomic energy tests.
#include "spf/ThermalSnapshot.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <string>

namespace
{
int Failures = 0;
void Check(const char* Name, bool Ok)
{
    std::cout << (Ok ? "PASS " : "FAIL ") << Name << "\n";
    if (!Ok) ++Failures;
}
bool Near(double A, double B, double Tol) { return std::abs(A - B) <= Tol; }
}

int main()
{
    const std::string Csv = "Data/Materials/materials.csv";
    spf::FThermalOpStatus St;

    // Snapshot build + canonical checksum, independent of CLI.
    spf::FThermalSnapshotView Snap;
    Check("build_water_partial_snapshot", spf::BuildThermalSnapshot(Csv, "Water", 1.0, 270.0, 10000.0, Snap, St));
    Check("snapshot_status_ok", St.bOk && St.Status == "OK");
    Check("snapshot_checksum_verifies", spf::VerifyThermalSnapshotChecksum(Snap, St.ErrorMessage, St));
    Check("snapshot_partial_fusion_distinct_from_legacy_phase",
        Snap.After.Phase == spf::EMaterialPhase::Solid && Snap.After.SolidFraction > 0.f && Snap.After.SolidFraction < 1.f);
    Check("snapshot_ledger_no_unapplied_for_normal_heat", Near(Snap.Ledger.UnappliedEnergyJ, 0.0, 1e-9) && !Snap.Ledger.bClamped);
    Check("snapshot_revision_id", Snap.MaterialRevision.RevisionId == "de595b56cc575e41d6549271fbfd3178204b9417:3400");

    // Serialize -> parse -> restore -> replay.
    const std::string Json = spf::SerializeThermalSnapshotResponse(Snap);
    spf::FThermalSnapshotView Parsed;
    Check("parse_snapshot_json", spf::ParseThermalSnapshotJson(Json, Parsed, St));
    Check("parsed_equals_serialized_checksum", Parsed.ChecksumValue == Snap.ChecksumValue);
    spf::FThermalSession Restored;
    Check("restore_session_from_snapshot", spf::RestoreThermalSession(Csv, Parsed, Restored, St));
    spf::FThermalStateView ReadState;
    Check("read_restored_state", spf::ReadThermalState(Restored, ReadState, St) &&
        Near(ReadState.TemperatureK, Snap.After.TemperatureK, 1e-4) &&
        Near(ReadState.SolidFraction, Snap.After.SolidFraction, 1e-6));
    spf::FThermalSnapshotView Replay;
    Check("replay_snapshot_matches", spf::ReplayThermalSnapshot(Csv, Parsed, Replay, St) &&
        Replay.ChecksumValue == Snap.ChecksumValue);

    // Actual continuation from restored state (atomic energy ledger).
    spf::FThermalStateView Before, After;
    spf::FThermalLedgerView Ledger;
    Check("apply_signed_energy_after_restore", spf::ApplyThermalEnergy(Restored, 10000.0, Before, After, Ledger, St));
    Check("continuation_solid_fraction_decreases", After.SolidFraction < Snap.After.SolidFraction &&
        After.Phase == spf::EMaterialPhase::Solid);
    Check("continuation_ledger_conserved", Ledger.bEnergyConserved && Ledger.bRequestedEnergyConserved &&
        Near(Ledger.ResidualJ, 0.0, 1e-6) && Near(Ledger.UnappliedEnergyJ, 0.0, 1e-9));
    // Compare against an independent fresh transition from original inputs + sum heat.
    spf::FThermalSnapshotView Fresh;
    Check("fresh_two_step_energy_compare", spf::BuildThermalSnapshot(Csv, "Water", 1.0, 270.0, 20000.0, Fresh, St));
    Check("restored_continuation_matches_fresh_energy",
        Near(Fresh.After.InternalEnergyJ, After.InternalEnergyJ, 1e-3) &&
        Near(Fresh.After.SolidFraction, After.SolidFraction, 1e-4) &&
        Fresh.After.Phase == After.Phase);

    // Atomic failure must not mutate state or emit partial state.
    const float TBeforeFail = Restored.Profile.Temperature_K;
    const float EBeforeFail = Restored.Profile.InternalEnergy_J;
    const float SBeforeFail = Restored.Profile.SolidFraction;
    Check("apply_nan_rejected", !spf::ApplyThermalEnergy(Restored, std::numeric_limits<double>::quiet_NaN(), Before, After, Ledger, St) && St.ErrorCode == "INVALID_INPUT");
    Check("apply_overflow_rejected", !spf::ApplyThermalEnergy(Restored, 1.0e39, Before, After, Ledger, St) && St.ErrorCode == "NUMERIC_OVERFLOW");
    Check("failed_apply_did_not_mutate_state", Restored.Profile.Temperature_K == TBeforeFail &&
        Restored.Profile.InternalEnergy_J == EBeforeFail && Restored.Profile.SolidFraction == SBeforeFail);

    // Cooling clamp ledger distinguishes signed input, applied, unapplied/rejected.
    spf::FThermalSession Cool;
    Check("init_cool_session", spf::InitializeThermalSession(Csv, "Water", 1.0, 300.0, Cool, St));
    Check("cooling_clamp_ledger", spf::ApplyThermalEnergy(Cool, -1.0e12, Before, After, Ledger, St) &&
        Ledger.bClamped && !Ledger.bRequestedEnergyConserved && Ledger.LedgerStatus == "CLAMPED_AT_ZERO_ENERGY" &&
        Ledger.RejectionReason == "CLAMPED_AT_ZERO_ENERGY" &&
        Near(Ledger.UnappliedEnergyJ, -1.0e12 - Ledger.AppliedHeatJ, 1e-6) &&
        Near(Ledger.RejectedEnergyJ, Ledger.UnappliedEnergyJ, 1e-9) && After.InternalEnergyJ == 0.f);

    // Invalid fresh inputs and independent instances.
    spf::FThermalSnapshotView Bad;
    Check("invalid_mass_rejected", !spf::BuildThermalSnapshot(Csv, "Water", 0.0, 300.0, 0.0, Bad, St) && St.ErrorCode == "INVALID_INPUT");
    Check("unknown_material_rejected", !spf::BuildThermalSnapshot(Csv, "NoSuchMaterial", 1.0, 300.0, 0.0, Bad, St) &&
        St.ErrorCode == "MATERIAL_NOT_FOUND");
    Check("overflow_heat_rejected", !spf::BuildThermalSnapshot(Csv, "Water", 1.0, 300.0, 1.0e39, Bad, St) &&
        St.ErrorCode == "NUMERIC_OVERFLOW");
    spf::FThermalSession A, B;
    Check("independent_instances", spf::InitializeThermalSession(Csv, "Copper", 1.0, 300.0, A, St) &&
        spf::InitializeThermalSession(Csv, "Water", 1.0, 300.0, B, St) && A.Record.Id == "Copper" && B.Record.Id == "Water");

    // Tamper detection via checksum; stale material revision with valid checksum.
    spf::FThermalSnapshotView Tampered = Parsed;
    Tampered.After.TemperatureK += 1.0f;
    std::string Expected;
    Check("tampered_snapshot_checksum_fails", !spf::VerifyThermalSnapshotChecksum(Tampered, Expected, St) &&
        St.ErrorCode == "CHECKSUM_MISMATCH");
    spf::FThermalSnapshotView Stale = Parsed;
    Stale.MaterialRevision.CatalogRow = 999;
    Stale.MaterialRevision.RevisionId = "de595b56cc575e41d6549271fbfd3178204b9417:999";
    Stale.ChecksumValue = spf::Fnv1a64Hex(spf::SnapshotCanonicalString(Stale));
    Check("stale_revision_snapshot_checksum_valid", spf::VerifyThermalSnapshotChecksum(Stale, Expected, St));
    spf::FThermalSession StaleSession;
    Check("stale_material_revision_rejected", !spf::RestoreThermalSession(Csv, Stale, StaleSession, St) &&
        St.ErrorCode == "STALE_MATERIAL_REVISION");

    std::cout << (Failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return Failures == 0 ? 0 : 1;
}
