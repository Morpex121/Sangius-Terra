// SPF-INTEGRATION-READINESS-1 minimal external native consumer.
// Public API only; no Python/CLI subprocess; deterministic example and typed refusals.
#include "spf/PublicApi.h"
#include "spf/StatefulFacade.h"
#include "spf/SpatialThermal.h"
#include "spf/RLC.h"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <string>

#ifndef SPF_DEFAULT_CATALOG_PATH
#define SPF_DEFAULT_CATALOG_PATH "Data/Materials/materials.csv"
#endif

using namespace spf::em;

namespace
{
int Checks = 0, Failures = 0;
bool Ok(bool b, const char* name)
{
    ++Checks;
    std::cout << (b ? "PASS " : "FAIL ") << name << "\n";
    if (!b) ++Failures;
    return b;
}
bool Near(double a, double b, double tol = 1e-8)
{
    return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tol * (1.0 + std::max(std::abs(a), std::abs(b)));
}
CoupledE2Protocol Base(const std::string& catalog)
{
    CoupledE2Protocol p;
    p.StateId = "consumer_coupled";
    p.ECapacityJ = 1000.0; p.EAvailableJ = 1000.0; p.VocV = 10.0; p.RintOhm = 1.0;
    p.RcoilOhm = 0.2; p.RloadOhm = 1.0; p.ImaxA = 100.0; p.PterminalMaxW = 100000.0;
    p.L0H = 0.5; p.LqHPerM = 0.1; p.MassKg = 1.0; p.Q0 = 0.1; p.V0 = 0.0; p.I0 = 0.0;
    p.QMin = 0.0; p.QMax = 1.0; p.VMax = 100.0;
    p.ThermalMassKg = 0.2; p.ThermalInitialK = 300.0; p.ThermalValidMaxK = 400.0;
    p.ThermalCatalogCsv = catalog; p.JournalMaxEntries = 256;
    return p;
}
ConductionTxProtocol Cond()
{
    ConductionTxProtocol c;
    c.StateId = "consumer_cond"; c.Cells = 2;
    c.C_JPerK = {1000.0, 1000.0}; c.T0K = {300.0, 400.0};
    c.TMinK = {1.0, 1.0}; c.TMaxK = {2000.0, 2000.0};
    c.Edges = {{0, 1}}; c.G_WPerK = {10.0}; c.JournalMaxEntries = 256;
    return c;
}
}

int main(int argc, char** argv)
{
    std::ios::sync_with_stdio(false);
    std::cout << std::setprecision(12) << std::fixed;
    const std::string catalog = argc > 1 ? std::string(argv[1]) : std::string(SPF_DEFAULT_CATALOG_PATH);
    std::cout << "API_VERSION=" << spf::integration::kPublicApiVersion << "\n";
    std::cout << "CORE_VERSION=" << spf::integration::kCoreVersion << "\n";
    std::cout << "ABI_POLICY=" << spf::integration::kAbiPolicy << "\n";
    std::cout << "STATE_SCHEMA=" << spf::integration::kStateSchemaVersion << "\n";
    Ok(std::string(spf::integration::kStateSchemaVersion) == kStateSchemaVersion, "public_api_version_and_schema_constants");

    EmStatus St; TxResult R;
    CoupledE2Protocol P = Base(catalog);
    CoupledE2Session S;
    Ok(S.Init(P, St), "coupled_init_with_explicit_catalog_path");
    const double E0 = S.EAvailableJ, T0 = S.Thermal.TemperatureK;
    Ok(S.Step("slice-1", 0.05, nullptr, R, St) && R.bOk && R.bStateChanged, "coupled_supported_step");
    const bool ledger =
        Near(R.Metrics["residual_J"], 0.0, 1e-6) &&
        R.Metrics["compensation_J"] == 0.0 &&
        Near(R.Metrics["W_terminal_J"], R.Metrics["W_source_oc_J"] - R.Metrics["Q_internal_J"], 1e-9) &&
        Near(R.Metrics["Q_joule_J"], R.Metrics["Q_internal_J"] + R.Metrics["Q_coil_J"] + R.Metrics["Q_load_J"], 1e-12) &&
        Near(R.Metrics["E_before_J"] - R.Metrics["E_after_J"], R.Metrics["W_source_oc_J"], 1e-9) &&
        R.Metrics["Q_joule_J"] > 0.0 && S.Thermal.TemperatureK > T0 &&
        Near(S.ThermalCumulativeHeatJ, R.Metrics["Q_joule_J"], 1e-9);
    Ok(ledger, "coupled_closed_ledger_copper_sink_staged_once");
    const double EAfter1 = S.EAvailableJ, QJ1 = R.Metrics["Q_joule_J"], T1 = S.Thermal.TemperatureK;
    const long long Rev1 = S.Env.Revision;

    Ok(S.Step("slice-1", 0.05, nullptr, R, St) && R.bIdempotentReplay && !R.bStateChanged &&
        S.Env.Revision == Rev1 && S.EAvailableJ == EAfter1 &&
        Near(S.ThermalCumulativeHeatJ, QJ1, 1e-12), "replay_same_request_no_double_heat");
    Ok(!S.Step("slice-1", 0.04, nullptr, R, St) && St.Code == "REFUSED_REQUEST_ID_CONFLICT" &&
        S.Env.Revision == Rev1 && S.EAvailableJ == EAfter1, "typed_refusal_request_id_conflict_unchanged");
    std::string staleRevision = "1";
    Ok(!S.Step("slice-stale", 0.001, &staleRevision, R, St) && St.Code == "REFUSED_STALE_REVISION" &&
        S.Env.Revision == Rev1 && S.EAvailableJ == EAfter1, "typed_refusal_stale_revision_unchanged");

    // prepare/commit/abort semantics: prepare has no side effect; stale prepared token refused.
    TxResult Prep; std::string Sig; CoupledE2Session Candidate; bool IsReplay = false;
    Ok(S.Prepare("prep-1", 0.001, nullptr, Prep, Sig, Candidate, IsReplay, St) && !IsReplay &&
        S.Env.Revision == Rev1 && S.EAvailableJ == EAfter1, "prepare_no_side_effect");
    Ok(S.Step("slice-after-prepare", 0.0005, nullptr, R, St) && S.Env.Revision == Rev1 + 1, "step_after_prepare");
    Ok(!S.Commit("prep-1", Sig, Candidate, R, St) && St.Code == "REFUSED_STALE_PREPARED_REVISION" &&
        S.Env.Revision == Rev1 + 1, "stale_prepared_token_refused_unchanged");

    // Snapshot roundtrip/restart (continuation) and bounded/corrupt/unknown/oversized refusals.
    const std::string snap = S.SerializeSnapshot(St);
    Ok(!snap.empty() && snap.size() <= static_cast<size_t>(kStateMaxSnapshotBytes) && St.bOk, "snapshot_serialize_bounded");
    CoupledE2Session Rest;
    Ok(Rest.DeserializeSnapshot(snap, catalog, St) && Rest.Env.Revision == S.Env.Revision &&
        Near(Rest.EAvailableJ, S.EAvailableJ, 1e-9) && Near(Rest.Q, S.Q, 1e-9) &&
        Near(Rest.I, S.I, 1e-9) && Rest.Thermal.TemperatureK > T0 && Near(Rest.ThermalCumulativeHeatJ, S.ThermalCumulativeHeatJ, 1e-9), "snapshot_roundtrip_restore");
    TxResult A, B;
    Ok(S.Step("continue", 0.002, nullptr, A, St) && Rest.Step("continue", 0.002, nullptr, B, St) &&
        A.bOk && B.bOk && Near(A.Metrics["E_after_J"], B.Metrics["E_after_J"], 1e-9) &&
        Near(A.Metrics["final_i_A"], B.Metrics["final_i_A"], 1e-8) &&
        Near(A.Metrics["thermal_temp_K"], B.Metrics["thermal_temp_K"], 1e-6), "restart_continuation_matches");
    // Deterministic restart continuation output check (explicit fields; snapshot bytes are stable too).
    CoupledE2Session RestCheck;
    RestCheck.DeserializeSnapshot(snap, catalog, St);
    TxResult RC;
    Ok(RestCheck.Step("continue", 0.002, nullptr, RC, St) && Near(RC.Metrics["E_after_J"], A.Metrics["E_after_J"], 1e-9) &&
        Near(RC.Metrics["thermal_temp_K"], A.Metrics["thermal_temp_K"], 1e-6), "restart_continuation_deterministic");

    EmStatus St2; CoupledE2Session Bad;
    CoupledE2Protocol BadP = Base(catalog);
    Ok(Bad.Init(BadP, St2), "fresh_session_for_invalid_snapshot_controls");
    const long long badRev = Bad.Env.Revision; const double badE = Bad.EAvailableJ;
    Ok(!Bad.DeserializeSnapshot("{\"schema_version\":\"spf.state.v1\"", catalog, St2) &&
        St2.Code == "REFUSED_SNAPSHOT_INVALID" && Bad.Env.Revision == badRev && Bad.EAvailableJ == badE,
        "typed_refusal_truncated_snapshot_unchanged");
    std::string unknown = snap; const size_t pos = unknown.find("spf.state.v1");
    if (pos != std::string::npos) unknown.replace(pos, 12, "spf.state.v2");
    Ok(!Bad.DeserializeSnapshot(unknown, catalog, St2) && St2.Code == "REFUSED_SNAPSHOT_INVALID" &&
        Bad.Env.Revision == badRev && Bad.EAvailableJ == badE, "typed_refusal_unknown_schema_version_unchanged");
    std::string oversized = snap; oversized.append(70000, ' ');
    Ok(!Bad.DeserializeSnapshot(oversized, catalog, St2) && St2.Code == "REFUSED_SNAPSHOT_INVALID" &&
        Bad.Env.Revision == badRev && Bad.EAvailableJ == badE, "typed_refusal_oversized_snapshot_unchanged");
    std::string corrupt = snap; const size_t pj = corrupt.find("\"current_Q\":");
    if (pj != std::string::npos) corrupt.replace(pj + 12, 1, "x");
    Ok(!Bad.DeserializeSnapshot(corrupt, catalog, St2) && St2.Code == "REFUSED_SNAPSHOT_INVALID" &&
        Bad.Env.Revision == badRev && Bad.EAvailableJ == badE, "typed_refusal_corrupt_snapshot_unchanged");

    // Negative terminal power / recharge is refused atomically; no free energy, no zeroed current.
    CoupledE2Protocol Neg = Base(catalog);
    Neg.StateId = "consumer_neg"; Neg.I0 = 50.0; Neg.VocV = 10.0; Neg.RintOhm = 1.0; Neg.RloadOhm = 1.0;
    Neg.RcoilOhm = 0.0; Neg.L0H = 1.0; Neg.LqHPerM = 0.0; Neg.ImaxA = 100.0;
    CoupledE2Session SN;
    Ok(SN.Init(Neg, St2), "negative_terminal_fixture_init");
    const double negE = SN.EAvailableJ; const double negI = SN.I; const long long negRev = SN.Env.Revision;
    Ok(!SN.Step("neg", 0.001, nullptr, R, St2) &&
        St2.Code == "REFUSED_SOURCE_NEGATIVE_TERMINAL_POWER" &&
        SN.EAvailableJ == negE && SN.I == negI && SN.Env.Revision == negRev,
        "typed_refusal_negative_terminal_power_unchanged");

    // Failed thermal sink atomic rollback.
    CoupledE2Protocol Sink = Base(catalog);
    Sink.StateId = "consumer_sink_fail";
    Sink.ThermalValidMaxK = 300.0001;
    CoupledE2Session SF;
    Ok(SF.Init(Sink, St2), "failed_sink_fixture_init");
    const double sinkE = SF.EAvailableJ; const long long sinkRev = SF.Env.Revision;
    Ok(!SF.Step("overheat", 0.05, nullptr, R, St2) &&
        St2.Code == "REFUSED_THERMAL_SINK_FAILURE" &&
        SF.EAvailableJ == sinkE && SF.Env.Revision == sinkRev && SF.ThermalCumulativeHeatJ == 0.0,
        "typed_refusal_failed_thermal_sink_atomic_rollback");

    // Constant-capacity conduction graph native transaction.
    ConductionTxProtocol CP = Cond();
    ConductionTxSession CS;
    Ok(CS.Init(CP, St2) && CS.Step("c1", 1.0, nullptr, R, St2) && R.bOk &&
        Near(R.Metrics["total_internal_energy_J"], 700000.0, 1e-12) &&
        R.Metrics["external_reservoir_J"] == 0.0 && Near(R.Metrics["energy_residual_J"], 0.0, 1e-9),
        "conduction_constant_c_conservation");
    const std::string csnap = CS.SerializeSnapshot(St2);
    ConductionTxSession CR;
    Ok(!csnap.empty() && CR.DeserializeSnapshot(csnap, St2) &&
        Near(CR.T[0], CS.T[0], 1e-12) && CR.Env.Revision == CS.Env.Revision, "conduction_snapshot_roundtrip");
    const double Tcell0 = CS.T[0];
    Ok(CS.Step("c1", 1.0, nullptr, R, St2) && R.bIdempotentReplay && Near(CS.T[0], Tcell0, 1e-12),
        "conduction_replay_no_evolution");
    Ok(!CR.DeserializeSnapshot("{\"schema_version\":\"spf.state.v1\",\"model_id\":\"conduction_graph_const_c\",\"state_id\":\"consumer_cond\",\"revision\":1,\"time_s\":0,\"units\":\"SI\",\"cells\":2,\"C\":[1000,1000],\"Tmin\":[1,1],\"Tmax\":[2000,2000],\"temperature\":[300,400],\"edges\":\"bad\",\"journal_max_entries\":256}", St2) &&
        St2.Code == "REFUSED_SNAPSHOT_INVALID", "typed_refusal_invalid_conduction_snapshot");

    // Stateless kernel explicitly separate from stateful sessions.
    RlcProtocol RP; RP.Topology = ERlcTopology::RC; RP.Steps = 1; RP.DtS = 0.001;
    RP.RCoilOhm = 1.0; RP.RLoadOhm = 1.0; RP.CF = 1.0; RP.VoltageInitialV = 1.0; RP.Q0C = 0.0; RP.I0A = 0.0;
    RlcResult RR;
    Ok(SimulateRlc(RP, RR, St2) && RR.bOk && RR.CompensationJ == 0.0 && Near(RR.EnergyResidualJ, 0.0, 1e-6),
        "stateless_rlc_kernel_call");

    std::cout << "METRIC_E_AFTER_J=" << A.Metrics["E_after_J"] << "\n";
    std::cout << "METRIC_Q_JOULE_J=" << QJ1 << "\n";
    std::cout << "METRIC_THERMAL_TEMP_K=" << T1 << "\n";
    std::cout << "METRIC_CONDUCTION_T0_K=" << CS.T[0] << "\n";
    std::cout << "METRIC_CONDUCTION_T1_K=" << CS.T[1] << "\n";
    std::cout << "SNAPSHOT_BYTES=" << snap.size() << "\n";
    std::cout << "CONSUMER_STATUS=" << (Failures == 0 ? "PASS" : "FAIL") << "\n";
    std::cout << "CONSUMER_CHECKS=" << Checks << " FAILURES=" << Failures << "\n";
    return Failures == 0 ? 0 : 1;
}
