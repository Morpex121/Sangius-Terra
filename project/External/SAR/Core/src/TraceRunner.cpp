#include "sar/TraceRunner.h"

#include "sar/Json.h"
#include "sar/Profiles.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace sar {

namespace {

std::string Trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) { return ""; }
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string Lower(std::string s) {
    for (char& c : s) { c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
    return s;
}

Metric ParseMetric(const std::string& raw) {
    std::string s = Lower(Trim(raw));
    if (s.empty()) { return Metric::Unknown(); }
    if (s == "nan" || s == "inf" || s == "+inf" || s == "-inf" || s == "infinity" || s == "-infinity") {
        return Metric::Invalid();
    }
    try {
        size_t pos = 0;
        double v = std::stod(s, &pos);
        if (pos != s.size() || !std::isfinite(v) || v < 0.0 || v > 1e9) { return Metric::Invalid(); }
        return Metric::Known(v);
    } catch (...) {
        return Metric::Invalid();
    }
}

double ParseDoubleOrNan(const std::string& raw) {
    std::string s = Lower(Trim(raw));
    if (s.empty()) { return std::numeric_limits<double>::quiet_NaN(); }
    if (s == "nan") { return std::numeric_limits<double>::quiet_NaN(); }
    if (s == "inf" || s == "+inf") { return std::numeric_limits<double>::infinity(); }
    try {
        size_t pos = 0;
        double v = std::stod(s, &pos);
        if (pos != s.size()) { return std::numeric_limits<double>::quiet_NaN(); }
        return v;
    } catch (...) {
        return std::numeric_limits<double>::quiet_NaN();
    }
}

uint64_t ParseUInt64(const std::string& raw) {
    try { return std::stoull(Trim(raw)); } catch (...) { return 0; }
}

std::vector<std::string> SplitCsv(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : line) {
        if (c == ',') { out.push_back(cur); cur.clear(); }
        else { cur += c; }
    }
    out.push_back(cur);
    return out;
}

void RegisterDefaultActuators(ActuatorRegistry& reg, const BudgetEnvelope& env) {
    {
        ActuatorConfig c;
        c.id = "cpu_work_quota"; c.owner_subsystem = "cpu_work"; c.resource = ResourceId::CpuGame;
        c.unit = "ms"; c.freed_per_step = env.cpu_quota_step_saving_ms;
        c.min_level = env.cpu_quota_min; c.max_level = env.cpu_quota_max; c.start_level = env.cpu_quota_start;
        c.notes = "SYNTHETIC mock CPU noncritical work quota actuator";
        reg.Register(std::make_shared<MockActuator>(c));
    }
    {
        ActuatorConfig c;
        c.id = "cpu_worker_quota"; c.owner_subsystem = "cpu_workers"; c.resource = ResourceId::CpuWorkers;
        c.unit = "ms"; c.freed_per_step = env.cpu_quota_step_saving_ms;
        c.min_level = env.cpu_quota_min; c.max_level = env.cpu_quota_max; c.start_level = env.cpu_quota_start;
        c.notes = "SYNTHETIC mock CPU worker quota actuator";
        reg.Register(std::make_shared<MockActuator>(c));
    }
    {
        ActuatorConfig c;
        c.id = "gpu_decor_quality"; c.owner_subsystem = "gpu_decor"; c.resource = ResourceId::Gpu;
        c.unit = "ms"; c.freed_per_step = env.gpu_decor_step_saving_ms;
        c.min_level = env.gpu_decor_min; c.max_level = env.gpu_decor_max; c.start_level = env.gpu_decor_start;
        c.notes = "SYNTHETIC mock GPU decorative quality actuator; never physical identity";
        reg.Register(std::make_shared<MockActuator>(c));
    }
    {
        ActuatorConfig c;
        c.id = "vram_streaming"; c.owner_subsystem = "vram_stream"; c.resource = ResourceId::Vram;
        c.unit = "mb"; c.freed_per_step = env.vram_stream_step_freed_mb;
        c.latency_ms = 400.0; // explicit pending release latency
        c.min_level = env.vram_stream_min; c.max_level = env.vram_stream_max; c.start_level = env.vram_stream_start;
        c.notes = "SYNTHETIC mock VRAM visual streaming actuator with pending release latency";
        reg.Register(std::make_shared<MockActuator>(c));
    }
    // vfx_admission intentionally NOT registered: missing actuator must be explicit UNRESOLVED.
}

std::string DecisionToJson(const Decision& d) {
    std::ostringstream os;
    os << "{\"sequence\":" << d.sequence
       << ",\"decision_id\":" << JStr(d.decision_id)
       << ",\"timestamp_ms\":" << JNum(d.timestamp_ms, 3)
       << ",\"cause\":" << JStr(d.cause)
       << ",\"reason\":" << JStr(d.reason)
       << ",\"subsystem\":" << JStr(d.subsystem)
       << ",\"resource\":" << JStr(ResourceName(d.resource))
       << ",\"from_level\":" << d.from_level
       << ",\"to_level\":" << d.to_level
       << ",\"projected_impact\":" << JNum(d.projected_impact, 4)
       << ",\"impact_unit\":" << JStr(d.impact_unit)
       << ",\"quality_loss_model\":" << JStr(d.quality_loss_model)
       << ",\"status\":" << JStr(DecisionStatusName(d.status))
       << ",\"telemetry_status\":" << JStr(d.telemetry_status)
       << ",\"protected_work\":[";
    for (size_t i = 0; i < d.protected_work.size(); ++i) {
        if (i) { os << ","; }
        os << JStr(d.protected_work[i]);
    }
    os << "],\"unserved_obligations\":[";
    for (size_t i = 0; i < d.unserved_obligations.size(); ++i) {
        if (i) { os << ","; }
        os << JStr(d.unserved_obligations[i]);
    }
    os << "]}";
    return os.str();
}

std::string AckToJson(const Acknowledgement& a) {
    std::ostringstream os;
    os << "{\"decision_id\":" << JStr(a.decision_id)
       << ",\"actuator\":" << JStr(a.actuator)
       << ",\"status\":" << JStr(AckStatusName(a.status))
       << ",\"freed_or_applied\":" << JNum(a.freed_or_applied, 4)
       << ",\"unit\":" << JStr(a.unit)
       << ",\"completion_ms\":" << JNum(a.completion_ms, 3)
       << ",\"revision\":" << a.revision
       << ",\"duplicate\":" << JBool(a.duplicate)
       << ",\"message\":" << JStr(a.message) << "}";
    return os.str();
}

} // namespace

TraceLoadResult LoadTraceCsv(const std::string& path) {
    TraceLoadResult res;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        res.error = "cannot open trace: " + path;
        return res;
    }
    std::string line;
    if (!std::getline(in, line)) {
        res.error = "empty trace file";
        return res;
    }
    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
        static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
        line = line.substr(3);
    }
    std::vector<std::string> headers = SplitCsv(Trim(line));
    for (auto& h : headers) { h = Lower(Trim(h)); }
    std::map<std::string, int> idx;
    for (int i = 0; i < static_cast<int>(headers.size()); ++i) { idx[headers[i]] = i; }
    if (!idx.count("t_ms")) {
        res.error = "trace header missing t_ms";
        return res;
    }
    auto get = [&](const std::vector<std::string>& cols, const std::string& name) -> std::string {
        auto it = idx.find(name);
        if (it == idx.end() || it->second >= static_cast<int>(cols.size())) { return ""; }
        return cols[it->second];
    };
    while (std::getline(in, line)) {
        if (Trim(line).empty()) { continue; }
        std::vector<std::string> cols = SplitCsv(line);
        if (cols.size() < 2) { ++res.invalid_rows; continue; }
        ResourceSnapshot s;
        s.timestamp_ms = ParseDoubleOrNan(get(cols, "t_ms"));
        s.sequence = ParseUInt64(get(cols, "seq"));
        std::string age = Trim(get(cols, "telemetry_age_ms"));
        s.telemetry_age_ms = age.empty() ? 0.0 : ParseDoubleOrNan(age);
        if (std::isnan(s.telemetry_age_ms)) { s.telemetry_age_ms = 1e18; } // unknown/malformed age = stale
        s.frame_ms = ParseMetric(get(cols, "frame_ms"));
        s.cpu_game_ms = ParseMetric(get(cols, "cpu_game_ms"));
        s.cpu_workers_ms = ParseMetric(get(cols, "cpu_workers_ms"));
        s.render_ms = ParseMetric(get(cols, "render_ms"));
        s.gpu_ms = ParseMetric(get(cols, "gpu_ms"));
        s.ram_mb = ParseMetric(get(cols, "ram_mb"));
        s.ram_budget_mb = ParseMetric(get(cols, "ram_budget_mb"));
        s.vram_mb = ParseMetric(get(cols, "vram_mb"));
        s.vram_budget_mb = ParseMetric(get(cols, "vram_budget_mb"));
        s.io_ms = ParseMetric(get(cols, "io_ms"));
        s.grains = ParseMetric(get(cols, "grains"));
        s.grain_cap = ParseMetric(get(cols, "grain_cap"));
        s.vfx_active = ParseMetric(get(cols, "vfx_active"));
        s.vfx_cap = ParseMetric(get(cols, "vfx_cap"));
        s.bodies = ParseMetric(get(cols, "bodies"));
        s.body_cap = ParseMetric(get(cols, "body_cap"));
        s.queue_age_ms = ParseMetric(get(cols, "queue_age_ms"));
        s.backlog = ParseMetric(get(cols, "backlog"));
        s.source = path;
        res.rows.push_back(s);
    }
    res.ok = true;
    return res;
}

SimulationResult RunTraceSimulation(const std::string& profile_name,
                                    const std::string& trace_path,
                                    const std::string& scenario_label,
                                    bool register_default_actuators) {
    SimulationResult r;
    r.profile_name = profile_name;
    r.trace_name = trace_path;
    r.scenario_label = scenario_label;
    BudgetEnvelope env;
    if (!MakeProfile(profile_name, env)) {
        r.error = "unknown profile: " + profile_name;
        return r;
    }
    TraceLoadResult tr = LoadTraceCsv(trace_path);
    if (!tr.ok) {
        r.error = tr.error;
        return r;
    }
    r.frame_count = tr.rows.size();
    ActuatorRegistry registry;
    if (register_default_actuators) { RegisterDefaultActuators(registry, env); }
    AdaptiveController controller(env, &registry);
    LegacyGovernor legacy(512, 4096, 3000, 350);
    int prev_baseline_level = 0;
    double baseline_first_t = -1.0, baseline_last_t = 0.0;
    for (const auto& snap : tr.rows) {
        controller.Observe(snap);
        if (snap.frame_ms.IsValid() && snap.timestamp_ms >= 0.0) {
            const double frame = snap.frame_ms.value;
            const int grains = snap.grains.IsValid() ? static_cast<int>(snap.grains.value) : 0;
            const int vfx = snap.vfx_active.IsValid() ? static_cast<int>(snap.vfx_active.value) : 0;
            const int bodies = snap.bodies.IsValid() ? static_cast<int>(snap.bodies.value) : 0;
            legacy.FeedFrameMs(frame, grains, vfx, bodies);
            if (baseline_first_t < 0.0) { baseline_first_t = snap.timestamp_ms; }
            baseline_last_t = snap.timestamp_ms;
            const int lv = legacy.Level();
            if (lv != prev_baseline_level) {
                BaselineTransition bt;
                bt.t_ms = snap.timestamp_ms;
                bt.from_level = prev_baseline_level;
                bt.to_level = lv;
                r.baseline_transitions.push_back(bt);
                prev_baseline_level = lv;
            }
        }
    }
    r.baseline = legacy.Stats();
    r.baseline_level_hash = legacy.LevelHash();
    r.baseline_oscillation_transitions_per_s = (baseline_last_t > baseline_first_t && baseline_first_t >= 0.0)
        ? static_cast<double>(r.baseline_transitions.size()) / ((baseline_last_t - baseline_first_t) * 0.001)
        : 0.0;
    r.stats = controller.Stats();
    r.decisions = controller.Decisions();
    r.acks = controller.Acks();
    r.final_subs = controller.Subsystems();
    r.telemetry_events = controller.TelemetryEvents();
    r.actuators = registry.List();
    r.decision_hash = controller.DecisionHash();
    r.final_state_hash = controller.FinalStateHash();
    r.sar_transitions = 0;
    for (const auto& d : r.decisions) {
        if (d.from_level != d.to_level) { ++r.sar_transitions; }
    }
    r.sar_oscillation_transitions = r.sar_transitions;
    r.ok = true;
    (void)baseline_first_t;
    (void)baseline_last_t;
    return r;
}

std::string SimulationResultToJson(const SimulationResult& r) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"ok\":" << JBool(r.ok) << ",\n";
    if (!r.ok) {
        os << "  \"error\":" << JStr(r.error) << "\n}\n";
        return os.str();
    }
    os << "  \"schema_version\":\"1.0\",\n";
    os << "  \"sar_version\":\"0.1.0\",\n";
    os << "  \"profile\":" << JStr(r.profile_name) << ",\n";
    os << "  \"trace\":" << JStr(r.trace_name) << ",\n";
    os << "  \"scenario\":" << JStr(r.scenario_label) << ",\n";
    os << "  \"frame_count\":" << r.frame_count << ",\n";
    os << "  \"window_capacity\":2048,\n";
    os << "  \"window_bounded\":true,\n";
    os << "  \"baseline\":{\n";
    os << "    \"model\":\"BASELINE_MODEL_LEGACY_L0_L3_NOT_UE_RUNTIME\",\n";
    os << "    \"source_provenance\":\"Reference/Game/Game/Source/Game/World/SimLoadGovernor.h/.cpp + simload-gates.json at committed Game snapshot\",\n";
    os << "    \"level\":" << r.baseline.level << ",\n";
    os << "    \"transitions\":" << r.baseline.transitions << ",\n";
    os << "    \"p95_ms\":" << JNum(r.baseline.p95_ms, 4) << ",\n";
    os << "    \"elapsed_s\":" << JNum(r.baseline.elapsed_s, 4) << ",\n";
    os << "    \"grain_merges\":" << r.baseline.grain_merges << ",\n";
    os << "    \"unresolved_warnings\":" << r.baseline.unresolved_warnings << ",\n";
    os << "    \"cap_local\":" << r.baseline.cap_local << ",\n";
    os << "    \"cap_global\":" << r.baseline.cap_global << ",\n";
    os << "    \"vfx_cap_scale\":" << JNum(r.baseline.vfx_cap_scale, 3) << ",\n";
    os << "    \"grains\":" << r.baseline.grains << ",\n";
    os << "    \"vfx_active\":" << r.baseline.vfx_active << ",\n";
    os << "    \"vfx_cap\":" << r.baseline.vfx_cap << ",\n";
    os << "    \"bodies\":" << r.baseline.bodies << ",\n";
    os << "    \"body_cap\":" << r.baseline.body_cap << ",\n";
    os << "    \"overload_unresolved\":" << JBool(r.baseline.overload_unresolved) << ",\n";
    os << "    \"level_hash\":" << r.baseline_level_hash << ",\n";
    os << "    \"transitions_log\":[";
    for (size_t i = 0; i < r.baseline_transitions.size(); ++i) {
        if (i) { os << ","; }
        const auto& t = r.baseline_transitions[i];
        os << "{\"t_ms\":" << JNum(t.t_ms, 3) << ",\"from\":" << t.from_level
           << ",\"to\":" << t.to_level << "}";
    }
    os << "]\n  },\n";
    os << "  \"sar\":{\n";
    os << "    \"stats\":{";
    const auto& s = r.stats;
    os << "\"snapshots_accepted\":" << s.snapshots_accepted;
    os << ",\"snapshots_rejected_reordered\":" << s.snapshots_rejected_reordered;
    os << ",\"snapshots_rejected_duplicate_seq\":" << s.snapshots_rejected_duplicate_seq;
    os << ",\"snapshots_rejected_invalid_timestamp\":" << s.snapshots_rejected_invalid_timestamp;
    os << ",\"stale_samples\":" << s.stale_samples;
    os << ",\"invalid_metric_count\":" << s.invalid_metric_count;
    os << ",\"evaluations\":" << s.evaluations;
    os << ",\"fast_evaluations\":" << s.fast_evaluations;
    os << ",\"decisions\":" << s.decisions;
    os << ",\"downgrades\":" << s.downgrades;
    os << ",\"upgrades\":" << s.upgrades;
    os << ",\"applied_acks\":" << s.applied_acks;
    os << ",\"pending_acks\":" << s.pending_acks;
    os << ",\"duplicate_acks_ignored\":" << s.duplicate_acks_ignored;
    os << ",\"failed_acks\":" << s.failed_acks;
    os << ",\"unresolved_events\":" << s.unresolved_events;
    os << ",\"unresolved_repeats\":" << s.unresolved_repeats;
    os << ",\"unattributed_frame_pressure\":" << s.unattributed_frame_pressure;
    os << ",\"physical_pressure_observations\":" << s.physical_pressure_observations;
    os << ",\"pending_count\":" << s.pending_count;
    os << ",\"idle_like_samples\":" << s.idle_like_samples;
    os << ",\"recommendations\":" << s.recommendations;
    os << ",\"applied_vram_freed_mb\":" << JNum(s.applied_vram_freed_mb, 3);
    os << ",\"pending_vram_freed_mb\":" << JNum(s.pending_vram_freed_mb, 3);
    os << ",\"last_p95_frame_ms\":" << JNum(s.last_p95_frame_ms, 4);
    os << ",\"last_p95_cpu_game_ms\":" << JNum(s.last_p95_cpu_game_ms, 4);
    os << ",\"last_p95_cpu_workers_ms\":" << JNum(s.last_p95_cpu_workers_ms, 4);
    os << ",\"last_p95_render_ms\":" << JNum(s.last_p95_render_ms, 4);
    os << ",\"last_p95_gpu_ms\":" << JNum(s.last_p95_gpu_ms, 4);
    os << ",\"last_p95_io_ms\":" << JNum(s.last_p95_io_ms, 4);
    os << ",\"last_effective_vram_mb\":" << JNum(s.last_effective_vram_mb, 3);
    os << ",\"last_vram_budget_mb\":" << JNum(s.last_vram_budget_mb, 3);
    os << ",\"physical_caps_modified\":" << JBool(s.physical_caps_modified);
    os << "},\n";
    os << "    \"final_subsystems\":[";
    for (size_t i = 0; i < r.final_subs.size(); ++i) {
        if (i) { os << ","; }
        const auto& sub = r.final_subs[i];
        os << "{\"action_id\":" << JStr(sub.action_id)
           << ",\"owner\":" << JStr(sub.owner_subsystem)
           << ",\"resource\":" << JStr(ResourceName(sub.resource))
           << ",\"level\":" << sub.level
           << ",\"min\":" << sub.min_level
           << ",\"max\":" << sub.max_level
           << ",\"pending\":" << JBool(sub.pending)
           << ",\"applied_count\":" << sub.applied_count
           << ",\"failed_count\":" << sub.failed_count << "}";
    }
    os << "],\n";
    os << "    \"decisions\":[\n";
    for (size_t i = 0; i < r.decisions.size(); ++i) {
        os << "      " << DecisionToJson(r.decisions[i]) << (i + 1 < r.decisions.size() ? ",\n" : "\n");
    }
    os << "    ],\n";
    os << "    \"acks\":[\n";
    for (size_t i = 0; i < r.acks.size(); ++i) {
        os << "      " << AckToJson(r.acks[i]) << (i + 1 < r.acks.size() ? ",\n" : "\n");
    }
    os << "    ],\n";
    os << "    \"telemetry_events\":[\n";
    size_t ev_limit = std::min<size_t>(r.telemetry_events.size(), 200);
    for (size_t i = 0; i < ev_limit; ++i) {
        const auto& e = r.telemetry_events[i];
        os << "      {\"t_ms\":" << JNum(e.timestamp_ms, 3) << ",\"kind\":" << JStr(e.kind)
           << ",\"detail\":" << JStr(e.detail) << "}" << (i + 1 < ev_limit ? ",\n" : "\n");
    }
    os << "    ],\n";
    os << "    \"actuators\":[";
    for (size_t i = 0; i < r.actuators.size(); ++i) {
        if (i) { os << ","; }
        const auto& a = r.actuators[i];
        os << "{\"id\":" << JStr(a.id)
           << ",\"owner\":" << JStr(a.owner_subsystem)
           << ",\"resource\":" << JStr(ResourceName(a.resource))
           << ",\"mock\":" << JBool(a.mock)
           << ",\"implementation\":" << JStr(a.implementation)
           << ",\"available\":" << JBool(a.available)
           << ",\"unit\":" << JStr(a.unit)
           << ",\"current_level\":" << a.current_level
           << ",\"applied_count\":" << a.applied_count
           << ",\"failed_count\":" << a.failed_count
           << ",\"refused_count\":" << a.refused_count
           << ",\"pending_count\":" << a.pending_count
           << ",\"status\":" << JStr(a.status)
           << ",\"notes\":" << JStr(a.notes) << "}";
    }
    os << "],\n";
    os << "    \"decision_hash\":" << r.decision_hash << ",\n";
    os << "    \"final_state_hash\":" << r.final_state_hash << "\n";
    os << "  },\n";
    os << "  \"comparison\":{";
    os << "\"baseline_transitions\":" << r.baseline.transitions
       << ",\"baseline_oscillation_transitions_per_s\":" << JNum(r.baseline_oscillation_transitions_per_s, 6)
       << ",\"sar_transitions\":" << r.sar_transitions
       << ",\"sar_oscillation_transitions\":" << r.sar_oscillation_transitions
       << ",\"physical_caps_modified\":" << JBool(r.stats.physical_caps_modified)
       << ",\"note\":\"BASELINE_MODEL is standalone policy model, not the original UE runtime; SAR figures are synthetic-model trace results, not game FPS\"\n";
    os << "  }\n}\n";
    return os.str();
}

std::string DescribeJson() {
    std::ostringstream os;
    os << "{\n"
       << "  \"name\":\"Sangius Adaptive Runtime (SAR)\",\n"
       << "  \"sar_version\":\"0.1.0\",\n"
       << "  \"gate\":\"SAR-BOOTSTRAP / SAR-CORE-1 / SAR-MCP-1\",\n"
       << "  \"architecture\":\"SAR coordinates budgets/envelopes/queues; SPF owns physical admissibility; Unreal owns native execution/GPU/Chaos. No second physics engine or scheduler.\",\n"
       << "  \"core_language\":\"C++17\",\n"
       << "  \"core_dependencies\":\"standard library only; no UObject, UE headers, GPU API, SPF internals or Python runtime in Core\",\n"
       << "  \"implemented\":[\"AdaptiveController multi-resource bidirectional\",\"LegacyGovernor BASELINE_MODEL (policy port, not UE runtime)\",\"WorkScheduler DRR bounded cooperative queues\",\"MockActuators SYNTHETIC CPU/GPU/VRAM\",\"CLI\",\"Python oracle/invariants\"],\n"
       << "  \"not_implemented_or_not_proven\":[\"UE runtime plugin compile/load/telemetry (SOURCE_CREATED only)\",\"real RHI/GPU timing evidence\",\"production SPH physics\",\"real UE actuators\",\"OpenCode end-to-end CLIENT_AGENT_VERIFIED\"],\n"
       << "  \"statuses\":[\"DATA != IMPLEMENTED != VERIFIED != AVAILABLE\",\"historical PASS is not current runtime PASS\",\"standalone synthetic measurements are not game FPS\"],\n"
       << "  \"profiles\":[\"terralab_33ms\",\"standalone_60fps\",\"standalone_33ms\"],\n"
       << "  \"limits\":{\"max_window_samples\":2048,\"max_telemetry_events\":2048,\"scheduler_max_pending_default\":4096}\n"
       << "}\n";
    return os.str();
}

std::string ProfilesJson() {
    std::ostringstream os;
    os << "{\n  \"profiles\":[\n";
    auto names = ProfileNames();
    for (size_t i = 0; i < names.size(); ++i) {
        BudgetEnvelope e;
        MakeProfile(names[i], e);
        if (i) { os << ",\n"; }
        os << "    {\"name\":" << JStr(e.profile_name)
           << ",\"device_profile\":" << JStr(e.device_profile)
           << ",\"target_frame_ms\":" << JNum(e.target_frame_ms, 3)
           << ",\"calm_ratio\":" << JNum(e.calm_ratio, 3)
           << ",\"cpu_game_soft_ms\":" << JNum(e.cpu_game_soft_ms.value, 3)
           << ",\"cpu_workers_soft_ms\":" << JNum(e.cpu_workers_soft_ms.value, 3)
           << ",\"render_soft_ms\":" << JNum(e.render_soft_ms.value, 3)
           << ",\"gpu_soft_ms\":" << JNum(e.gpu_soft_ms.value, 3)
           << ",\"vram_hard_mb\":" << JNum(e.vram_hard_mb.value, 3)
           << ",\"vram_reserve_mb\":" << JNum(e.vram_reserve_mb.value, 3)
           << ",\"dwell_windows\":" << e.dwell_windows
           << ",\"calm_hold_ms\":" << JNum(e.calm_hold_ms, 3)
           << ",\"min_transition_interval_ms\":" << JNum(e.min_transition_interval_ms, 3)
           << ",\"user_quality_range\":{\"gpu_decor\":[" << e.gpu_decor_min << "," << e.gpu_decor_max
           << "],\"cpu_quota\":[" << e.cpu_quota_min << "," << e.cpu_quota_max
           << "],\"vram_stream\":[" << e.vram_stream_min << "," << e.vram_stream_max
           << "],\"vfx_admission\":[" << e.vfx_adm_min << "," << e.vfx_adm_max << "]}"
           << ",\"note\":\"parameter model; synthetic cost estimates; terralab_33ms mirrors historical targets/caps without changing them\"}";
    }
    os << "\n  ]\n}\n";
    return os.str();
}

} // namespace sar
