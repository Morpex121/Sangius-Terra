// SPF-INTEGRATION-READINESS-1 Gate C native state/transaction boundary tests.
#include "spf/PublicApi.h"
#include "spf/StatefulFacade.h"
#include "spf/SpatialThermal.h"
#include "spf/MagneticMaterials.h"
#include "spf/RepresentationMapping.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

namespace
{
using namespace spf::em;
int P = 0, F = 0;
void Check(bool b, const char* n)
{
    if (b) { ++P; std::cout << "PASS " << n << "\n"; }
    else { ++F; std::cout << "FAIL " << n << "\n"; }
}
bool Near(double a, double b, double t = 1e-8) { return std::abs(a - b) <= t * (1.0 + std::max(std::abs(a), std::abs(b))); }
CoupledE2Protocol Base()
{
    CoupledE2Protocol p;
    p.StateId = "gatec"; p.ECapacityJ = 1000.0; p.EAvailableJ = 1000.0; p.VocV = 10.0; p.RintOhm = 1.0;
    p.RcoilOhm = 0.2; p.RloadOhm = 1.0; p.ImaxA = 100.0; p.PterminalMaxW = 100000.0;
    p.L0H = 0.5; p.LqHPerM = 0.1; p.MassKg = 1.0; p.Q0 = 0.1; p.V0 = 0.0; p.I0 = 0.0;
    p.QMin = 0.0; p.QMax = 1.0; p.VMax = 100.0; p.ThermalMassKg = 0.2; p.ThermalInitialK = 300.0;
    p.ThermalValidMaxK = 400.0; p.JournalMaxEntries = 256;
    return p;
}
}
int main()
{
    std::cout << std::unitbuf;
    EmStatus St; TxResult R;
    // Public API version/schema constants are compile-time visible and stable.
    Check(std::string(spf::integration::kStateSchemaVersion) == kStateSchemaVersion &&
        std::string(spf::integration::kStateSchemaVersion) == "spf.state.v1" &&
        spf::integration::kSnapshotMaxBytes == 65536 && spf::integration::kJournalMaxEntries == 256,
        "GC_public_api_constants_schema_bounds");

    // Core closed-ledger step and replay/conflict/stale.
    CoupledE2Protocol P0 = Base(); CoupledE2Session S;
    Check(S.Init(P0, St) && S.Env.Revision == 1, "GC_init");
    Check(S.Step("r1", 0.05, nullptr, R, St) && R.bOk && R.Metrics["Q_joule_J"] > 0.0 &&
        Near(R.Metrics["residual_J"], 0.0, 1e-4) && R.Metrics["compensation_J"] == 0.0 &&
        Near(R.Metrics["W_terminal_J"], R.Metrics["W_source_oc_J"] - R.Metrics["Q_internal_J"], 1e-9) &&
        Near(R.Metrics["Q_joule_J"], R.Metrics["Q_internal_J"] + R.Metrics["Q_coil_J"] + R.Metrics["Q_load_J"], 1e-11),
        "GC_closed_ledger");
    const double E1 = S.EAvailableJ, Hc1 = S.ThermalCumulativeHeatJ; const long long Rv1 = S.Env.Revision;
    Check(S.Step("r1", 0.05, nullptr, R, St) && R.bIdempotentReplay && !R.bStateChanged &&
        S.Env.Revision == Rv1 && S.EAvailableJ == E1 && S.ThermalCumulativeHeatJ == Hc1,
        "GC_duplicate_same_payload_replay_no_double_heat");
    Check(!S.Step("r1", 0.04, nullptr, R, St) && St.Code == "REFUSED_REQUEST_ID_CONFLICT" &&
        S.Env.Revision == Rv1 && S.EAvailableJ == E1 && S.ThermalCumulativeHeatJ == Hc1,
        "GC_duplicate_changed_payload_conflict_unchanged");
    std::string stale = "1";
    Check(!S.Step("r2", 0.001, &stale, R, St) && St.Code == "REFUSED_STALE_REVISION" &&
        S.Env.Revision == Rv1 && S.EAvailableJ == E1, "GC_stale_revision_unchanged");

    // prepare/commit/abort semantics and stale prepared token.
    TxResult Prep; std::string Sig; CoupledE2Session Cand; bool Rep = false;
    Check(S.Prepare("p1", 0.001, nullptr, Prep, Sig, Cand, Rep, St) && !Rep && Prep.bOk &&
        S.Env.Revision == Rv1 && S.EAvailableJ == E1, "GC_prepare_no_mutation");
    // Successfully commit a prepared candidate.
    Check(S.Commit("p1", Sig, Cand, R, St) && R.bOk && R.bStateChanged && S.Env.Revision == Rv1 + 1, "GC_commit_publishes_atomically");
    TxResult Prep2; std::string Sig2; CoupledE2Session Cand2;
    Check(S.Prepare("p2", 0.001, nullptr, Prep2, Sig2, Cand2, Rep, St) && !Rep, "GC_prepare_second");
    Check(S.Step("r3", 0.001, nullptr, R, St) && S.Env.Revision == Rv1 + 2, "GC_step_between_prepare_commit");
    const long long RvAfter = S.Env.Revision; const double EAfter = S.EAvailableJ;
    Check(!S.Commit("p2", Sig2, Cand2, R, St) && St.Code == "REFUSED_STALE_PREPARED_REVISION" &&
        S.Env.Revision == RvAfter && S.EAvailableJ == EAfter, "GC_stale_prepared_refused_unchanged");

    // Exact serialized snapshot metadata vs restored journal: bounded exactly-once within journal only.
    const std::string snap = S.SerializeSnapshot(St);
    Check(!snap.empty() && snap.size() <= 65536 && snap.find("\"journal_size\"") != std::string::npos &&
        snap.find("\"last_request_id\"") != std::string::npos && snap.find("r1") == std::string::npos,
        "GC_snapshot_metadata_not_full_journal");

    // Bounded journal eviction and explicit replay after eviction (not recognized as idempotent).
    CoupledE2Protocol PE = Base(); PE.JournalMaxEntries = 2; CoupledE2Session SE;
    SE.Init(PE, St);
    SE.Step("a", 0.001, nullptr, R, St); SE.Step("b", 0.001, nullptr, R, St); SE.Step("c", 0.001, nullptr, R, St);
    Check(SE.Journal.size() == 2 && SE.Journal.front().RequestId == "b" && SE.Journal.back().RequestId == "c",
        "GC_journal_eviction_bound_2");
    const long long evRev = SE.Env.Revision;
    Check(SE.Step("b", 0.001, nullptr, R, St) && R.bIdempotentReplay && !R.bStateChanged && SE.Env.Revision == evRev,
        "GC_replay_within_window_after_eviction_of_other_id");
    // Evicted "a" is no longer known: replay payload executes as a new request (no unbounded exactly-once).
    Check(SE.Step("a", 0.001, nullptr, R, St) && !R.bIdempotentReplay && R.bStateChanged &&
        SE.Env.Revision == evRev + 1 && SE.Journal.front().RequestId == "c" && SE.Journal.back().RequestId == "a",
        "GC_replay_after_eviction_not_recognized_documented");

    // Restart: snapshot restores physical state but NOT the journal; replay after restart is new.
    CoupledE2Session SR;
    Check(SR.DeserializeSnapshot(snap, St) && SR.Env.Revision == S.Env.Revision && Near(SR.EAvailableJ, S.EAvailableJ, 1e-9) &&
        SR.Journal.empty(), "GC_restart_restores_physical_state_journal_empty");
    Check(Near(SR.ThermalCumulativeHeatJ, S.ThermalCumulativeHeatJ, 1e-9) && SR.Thermal.TemperatureK > 300.0,
        "GC_restart_restores_thermal_sink");
    const long long srRev = SR.Env.Revision; const double srE = SR.EAvailableJ;
    Check(SR.Step("r1", 0.05, nullptr, R, St) && !R.bIdempotentReplay && R.bStateChanged &&
        SR.Env.Revision == srRev + 1 && SR.EAvailableJ < srE,
        "GC_replay_after_restart_not_recognized_documented_no_unbounded_claim");
    TxResult A, B;
    CoupledE2Session X = S, Y;
    Y.DeserializeSnapshot(snap, St);
    Check(X.Step("cont", 0.002, nullptr, A, St) && Y.Step("cont", 0.002, nullptr, B, St) &&
        Near(A.Metrics["E_after_J"], B.Metrics["E_after_J"], 1e-9) &&
        Near(A.Metrics["final_i_A"], B.Metrics["final_i_A"], 1e-8) &&
        Near(A.Metrics["thermal_temp_K"], B.Metrics["thermal_temp_K"], 1e-6),
        "GC_restart_continuation_deterministic");

    // Corrupt/truncated/unknown/oversized/nonfinite/bounds snapshot refusals leave state unchanged.
    CoupledE2Session Bad; Bad.Init(Base(), St);
    const long long badRev = Bad.Env.Revision; const double badE = Bad.EAvailableJ; const double badH = Bad.ThermalCumulativeHeatJ;
    auto Refused = [&](const std::string& j, const char* code) -> bool
    {
        EmStatus E; return !Bad.DeserializeSnapshot(j, E) && E.Code == code &&
            Bad.Env.Revision == badRev && Bad.EAvailableJ == badE && Bad.ThermalCumulativeHeatJ == badH;
    };
    Check(Refused("{\"schema_version\":\"spf.state.v1\"", "REFUSED_SNAPSHOT_INVALID"), "GC_truncated_snapshot_refused_unchanged");
    std::string unk = snap; const size_t up = unk.find("spf.state.v1");
    if (up != std::string::npos) unk.replace(up, 12, "spf.state.v2");
    Check(Refused(unk, "REFUSED_SNAPSHOT_INVALID"), "GC_unknown_schema_refused_unchanged");
    std::string big = snap; big.append(70000, ' ');
    Check(Refused(big, "REFUSED_SNAPSHOT_INVALID"), "GC_oversized_snapshot_refused_unchanged");
    std::string corrupt = snap; const size_t cp = corrupt.find("\"current_Q\":");
    if (cp != std::string::npos) corrupt.replace(cp + 12, 1, "x");
    Check(Refused(corrupt, "REFUSED_SNAPSHOT_INVALID"), "GC_corrupt_snapshot_refused_unchanged");
    std::string nanj = snap; const size_t np = nanj.find("\"E_available_J\":");
    if (np != std::string::npos) nanj.insert(np + 16, "1e999,");
    Check(Refused(nanj, "REFUSED_SNAPSHOT_INVALID"), "GC_nonfinite_or_missing_field_refused_unchanged");
    // Duplicate request ID is journal-keyed, never duplicate stored entries.
    CoupledE2Protocol PD = Base(); PD.JournalMaxEntries = 4; CoupledE2Session SD; SD.Init(PD, St);
    SD.Step("dup", 0.001, nullptr, R, St); SD.Step("dup", 0.001, nullptr, R, St);
    Check(SD.Journal.size() == 1 && SD.Env.Revision == 2, "GC_duplicate_request_id_single_journal_entry");

    // Failed thermal sink atomic rollback and restart/continuation after refusal.
    CoupledE2Protocol PS = Base(); PS.StateId = "sinkfail"; PS.ThermalValidMaxK = 300.0001; CoupledE2Session SS;
    Check(SS.Init(PS, St), "GC_sink_fail_init");
    const long long ssRev = SS.Env.Revision; const double ssE = SS.EAvailableJ; const double ssH = SS.ThermalCumulativeHeatJ;
    Check(!SS.Step("overheat", 0.05, nullptr, R, St) && St.Code == "REFUSED_THERMAL_SINK_FAILURE" &&
        SS.Env.Revision == ssRev && SS.EAvailableJ == ssE && SS.ThermalCumulativeHeatJ == ssH,
        "GC_failed_sink_atomic_rollback_unchanged");
    const std::string ssSnap = SS.SerializeSnapshot(St);
    CoupledE2Session SSR;
    Check(SSR.DeserializeSnapshot(ssSnap, St) && SSR.Env.Revision == ssRev && SSR.EAvailableJ == ssE &&
        SSR.ThermalCumulativeHeatJ == ssH, "GC_failed_sink_state_snapshot_restart");
    Check(SS.Step("small-ok", 0.001, nullptr, R, St) && R.bOk && SS.Env.Revision == ssRev + 1 && R.Metrics["Q_joule_J"] >= 0.0,
        "GC_recovery_after_failed_sink_refusal");

    // Constant-C conduction transaction conservation + snapshot/rollback/refusal.
    ConductionTxProtocol C; C.StateId = "cond"; C.Cells = 2; C.C_JPerK = {1000.0, 1000.0}; C.T0K = {300.0, 400.0};
    C.TMinK = {1.0, 1.0}; C.TMaxK = {2000.0, 2000.0}; C.Edges = {{0, 1}}; C.G_WPerK = {10.0};
    ConductionTxSession CS;
    Check(CS.Init(C, St) && CS.Step("s", 1.0, nullptr, R, St) && R.bOk &&
        Near(R.Metrics["total_internal_energy_J"], 700000.0, 1e-12) && R.Metrics["external_reservoir_J"] == 0.0 &&
        Near(R.Metrics["energy_residual_J"], 0.0, 1e-9), "GC_conduction_const_c_conservation");
    const std::string csnap = CS.SerializeSnapshot(St); ConductionTxSession CR;
    Check(CR.DeserializeSnapshot(csnap, St) && Near(CR.T[0], CS.T[0], 1e-12) && CR.Env.Revision == CS.Env.Revision,
        "GC_conduction_snapshot_roundtrip");
    Check(!CR.DeserializeSnapshot("{\"schema_version\":\"spf.state.v1\",\"model_id\":\"conduction_graph_const_c\",\"state_id\":\"cond\",\"revision\":1,\"time_s\":0,\"units\":\"SI\",\"cells\":2,\"C\":[1000,1000],\"Tmin\":[1,1],\"Tmax\":[2000,2000],\"temperature\":[300,400],\"edges\":\"bad\",\"journal_max_entries\":256}", St) &&
        St.Code == "REFUSED_SNAPSHOT_INVALID", "GC_conduction_invalid_edge_snapshot_refused");
    Check(!CR.DeserializeSnapshot("{\"schema_version\":\"spf.state.v1\",\"model_id\":\"conduction_graph_const_c\",\"state_id\":\"cond\",\"revision\":1,\"time_s\":0,\"units\":\"SI\",\"cells\":2,\"C\":[1000,1000],\"Tmin\":[1,1],\"Tmax\":[2000,2000],\"temperature\":[300,400],\"edges\":[\"a:1:1\"],\"journal_max_entries\":256}", St) &&
        St.Code == "REFUSED_SNAPSHOT_INVALID", "GC_conduction_malformed_edge_numeric_refused_no_throw");

    // External prescribed field closed coupling and cut magnetic state transfer remain refused.
    MagMaterialProtocol MP; MP.Operation = EMagMaterialOp::Cut; MP.Model = EMagMaterialModel::Play;
    MP.VolumeM3 = 2e-4; MP.TemperatureK = 300.0; MP.TempMinK = 280.0; MP.TempMaxK = 400.0;
    MP.Weights = {1.0}; MP.Thresholds = {1e3}; MP.History = {0.0, 1e3};
    MagMaterialResult MR;
    Check(!SimulateMagneticMaterial(MP, MR, St) && St.Code == "REFUSED_MAGNETIC_STATE_TRANSFER_ON_CUT_NOT_SUPPORTED",
        "GC_cut_magnetic_state_transfer_refused");
    // ARS/LOD visual/collision representation policy does not mutate physical matter state.
    spf::FRepresentationController RC;
    const uint64_t Mid = RC.CreateMatter("Copper", 2.0, 300.0, 1000.0, 0.0, 0, 1.0);
    const spf::FMatterState Before = *RC.FindMatter(Mid);
    RC.EnsureRepresentation(Mid, spf::ERepresentationKind::Visual, 3);
    RC.EnsureRepresentation(Mid, spf::ERepresentationKind::Collision, 0);
    RC.SetRepresentationPresent(Mid, spf::ERepresentationKind::Visual, false);
    const spf::FMatterState After = *RC.FindMatter(Mid);
    Check(After.MassKg == Before.MassKg && After.TemperatureK == Before.TemperatureK &&
        After.EnthalpyJPerKg == Before.EnthalpyJPerKg && After.ChargeC == Before.ChargeC &&
        After.Revision == Before.Revision && After.MaterialId == Before.MaterialId,
        "GC_ars_lod_presentation_does_not_mutate_physical_state");

    std::cout << (F == 0 ? "ALL TESTS PASSED" : "TESTS FAILED") << "\n";
    return F == 0 ? 0 : 1;
}
