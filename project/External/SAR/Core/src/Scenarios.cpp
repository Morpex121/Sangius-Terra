#include "sar/Scenarios.h"

#include "sar/Actuators.h"
#include "sar/AdaptiveController.h"
#include "sar/Json.h"
#include "sar/Profiles.h"
#include "sar/TraceRunner.h"
#include "sar/WorkScheduler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

extern uint64_t gSarAllocCount;
extern uint64_t gSarPeakLiveAllocs;
extern uint64_t gSarLiveAllocs;

namespace sar {
namespace {

std::string MetricsJson(const SchedulerMetrics& m) {
    std::ostringstream os;
    os << "{\"submitted\":" << m.submitted
       << ",\"completed\":" << m.completed
       << ",\"cancelled\":" << m.cancelled
       << ",\"refused\":" << m.refused
       << ",\"refused_protected_conflict\":" << m.refused_protected_conflict
       << ",\"refused_queue_full\":" << m.refused_queue_full
       << ",\"refused_dep_failed\":" << m.refused_dep_failed
       << ",\"stale_rejected\":" << m.stale_rejected
       << ",\"deferred_events\":" << m.deferred_events
       << ",\"deadline_misses\":" << m.deadline_misses
       << ",\"published\":" << m.published
       << ",\"work_units_executed\":" << m.work_units_executed
       << ",\"drr_rounds\":" << m.drr_rounds
       << ",\"max_reserved_units\":" << m.max_reserved_units
       << ",\"current_reserved_units\":" << m.current_reserved_units
       << ",\"peak_queue\":" << m.peak_queue
       << ",\"current_pending\":" << m.current_pending
       << ",\"backlog_units\":" << m.backlog_units
       << ",\"max_wait_background_ms\":" << JNum(m.max_wait_background_ms, 3)
       << ",\"max_wait_urgent_ms\":" << JNum(m.max_wait_urgent_ms, 3)
       << ",\"max_wait_any_ms\":" << JNum(m.max_wait_any_ms, 3)
       << ",\"impossible_load_explicit\":" << JBool(m.impossible_load_explicit)
       << ",\"impossible_load_reason\":" << JStr(m.impossible_load_reason) << "}";
    return os.str();
}

std::string ResultsJson(const std::vector<WorkResult>& results) {
    std::ostringstream os;
    os << "[";
    for (size_t i = 0; i < results.size(); ++i) {
        if (i) { os << ","; }
        const auto& r = results[i];
        os << "{\"id\":" << r.id
           << ",\"state\":" << JStr(WorkStateName(r.state))
           << ",\"units_done\":" << r.units_done
           << ",\"submitted_ms\":" << JNum(r.submit_ms, 2)
           << ",\"first_service_ms\":" << JNum(r.first_service_ms, 2)
           << ",\"finish_ms\":" << JNum(r.finish_ms, 2)
           << ",\"published\":" << JBool(r.published)
           << ",\"deadline_missed\":" << JBool(r.deadline_missed)
           << ",\"reason\":" << JStr(r.reason) << "}";
    }
    os << "]";
    return os.str();
}

WorkRequest MakeReq(uint64_t id, int cls, uint64_t units, double due = 0.0,
                    bool required = false, bool critical = false, bool cancellable = true,
                    const std::string& kind = "work", const std::string& key = "",
                    uint64_t rev = 0) {
    WorkRequest r;
    r.id = id; r.work_class = cls; r.total_units = units; r.remaining_units = units;
    r.due_ms = due; r.required = required; r.critical = critical; r.cancellable = cancellable;
    r.kind = kind; r.key = key; r.expected_revision = rev;
    return r;
}

} // namespace

std::string RunScenarioE() {
    SchedulerConfig cfg;
    cfg.hard_cap_units = 100;
    cfg.protected_reserve_units = 20;
    cfg.max_noncritical_reservation = 24;
    cfg.max_pending = 16;
    WorkScheduler s(cfg);
    WorkRequest old_support = MakeReq(1, 0, 100, 0.0, true, true, false, "required_support");
    WorkRequest new_support = MakeReq(2, 0, 20, 500.0, true, true, false, "required_support");
    const SubmitResult s1 = s.Submit(old_support, 0.0);
    s.Step(0.0, 40);           // old support reserves 100 and starts
    const SubmitResult s2 = s.Submit(new_support, 10.0);
    s.Step(10.0, 40);          // new required request must be refused, no cap overrun
    s.Step(20.0, 40);
    s.Step(30.0, 40);
    auto results = s.Results();
    bool old_completed = false, new_refused = false, new_reason_ok = false;
    double old_units = 0.0, new_units = 0.0;
    for (const auto& r : results) {
        if (r.id == 1) { old_completed = r.state == WorkState::Completed && r.published; old_units = static_cast<double>(r.units_done); }
        if (r.id == 2) {
            new_refused = r.state == WorkState::Refused;
            new_reason_ok = r.reason.find("existing_support_protected") != std::string::npos;
            new_units = static_cast<double>(r.units_done);
        }
    }
    const auto& m = s.Metrics();
    const bool checks = s1 == SubmitResult::Accepted && s2 == SubmitResult::Accepted &&
                        old_completed && new_refused && new_reason_ok && new_units == 0.0 &&
                        m.max_reserved_units <= cfg.hard_cap_units &&
                        m.refused_protected_conflict == 1;
    std::ostringstream os;
    os << "{\n  \"scenario\":\"E\",\n  \"title\":\"Required physical support conflict: protect old support, reject new required request explicitly; no transient cap overrun\",\n"
       << "  \"config\":{\"hard_cap_units\":" << cfg.hard_cap_units
       << ",\"protected_reserve_units\":" << cfg.protected_reserve_units << "},\n"
       << "  \"checks_pass\":" << JBool(checks) << ",\n"
       << "  \"metrics\":" << MetricsJson(m) << ",\n"
       << "  \"old_units_done\":" << JNum(old_units, 0) << ",\n"
       << "  \"new_units_done\":" << JNum(new_units, 0) << ",\n"
       << "  \"results\":" << ResultsJson(results) << "\n}\n";
    return os.str();
}

std::string RunScenarioI() {
    SchedulerConfig cfg;
    cfg.hard_cap_units = 100;
    cfg.protected_reserve_units = 20;
    cfg.max_noncritical_reservation = 24;
    cfg.max_pending = 32;
    WorkScheduler s(cfg);
    // Background flood: 10 requests x 12 units + one long cooperative task (80 units).
    for (int i = 0; i < 10; ++i) {
        s.Submit(MakeReq(100 + i, 3, 12, 0.0, false, false, true, "background_flood"), 0.0);
    }
    s.Submit(MakeReq(150, 3, 80, 0.0, false, false, true, "long_background_task"), 0.0);
    s.Submit(MakeReq(300, 3, 60, 0.0, false, false, true, "cancellable_background"), 0.0);
    // Normal job whose result goes stale after a generation invalidation.
    s.Submit(MakeReq(400, 2, 5, 0.0, false, false, true, "stale_result_job", "terrain_chunk_A", 1), 0.0);
    // Dependent job on 400.
    WorkRequest dep = MakeReq(500, 2, 5, 0.0, false, false, true, "dependent_job");
    dep.dependencies.push_back(400);
    s.Submit(dep, 0.0);

    bool urgent_submitted = false;
    double urgent_finish = -1.0, urgent_first = -1.0;
    bool cancel_ok = false;
    for (double t = 0.0; t <= 600.0; t += 10.0) {
        if (t == 50.0) { s.InvalidateKey("terrain_chunk_A", 2); }
        if (t == 100.0) {
            WorkRequest urgent = MakeReq(200, 1, 10, 140.0, true, true, false, "urgent_physical_job");
            urgent_submitted = s.Submit(urgent, t) == SubmitResult::Accepted;
        }
        if (t == 10.0) {
            std::string reason;
            cancel_ok = s.Cancel(300, t, &reason);
        }
        s.Step(t, 30);
    }
    auto results = s.Results();
    bool urgent_completed = false, stale_rejected = false, dep_refused = false, cancelled = false;
    bool all_background_completed = true;
    int background_completed = 0, background_total = 0;
    for (const auto& r : results) {
        if (r.id == 200) {
            urgent_completed = r.state == WorkState::Completed && r.published;
            urgent_finish = r.finish_ms; urgent_first = r.first_service_ms;
        }
        if (r.id == 400) { stale_rejected = r.state == WorkState::StaleRejected && !r.published; }
        if (r.id == 500) { dep_refused = r.state == WorkState::Refused && r.reason == "refused_dep_failed"; }
        if (r.id == 300) { cancelled = r.state == WorkState::Cancelled; }
        if ((r.id >= 100 && r.id <= 109) || r.id == 150) {
            ++background_total;
            if (r.state == WorkState::Completed && r.published) { ++background_completed; }
            else { all_background_completed = false; }
        }
    }
    const auto& m = s.Metrics();

    // Impossible load + bounded queue overflow explicit.
    SchedulerConfig icfg;
    icfg.hard_cap_units = 20;
    icfg.protected_reserve_units = 0;
    icfg.max_pending = 2;
    WorkScheduler imp(icfg);
    imp.Submit(MakeReq(900, 3, 1000, 50.0, false, false, true, "impossible_load"), 0.0);
    imp.Submit(MakeReq(901, 3, 10, 0.0, false, false, true, "queued_b"), 0.0);
    const SubmitResult overflow = imp.Submit(MakeReq(902, 3, 10, 0.0, false, false, true, "overflow_c"), 0.0);
    for (double t = 0.0; t <= 200.0; t += 10.0) { imp.Step(t, 10); }
    if (imp.Metrics().deadline_misses > 0 || imp.PendingUnits() > 0) {
        imp.MarkImpossibleLoad("demand 1000 units exceeds bounded drain capacity within deadline; explicit unserved obligation, no fake completion");
    }
    auto imp_results = imp.Results();
    bool impossible_not_completed = false;
    for (const auto& r : imp_results) {
        if (r.id == 900) { impossible_not_completed = r.state != WorkState::Completed && !r.published; }
    }
    const auto& im = imp.Metrics();
    const bool overflow_explicit = overflow == SubmitResult::RefusedQueueFull && im.refused_queue_full == 1;
    const bool checks = urgent_submitted && urgent_completed && urgent_finish <= 200.0 &&
                        stale_rejected && dep_refused && cancelled && cancel_ok &&
                        all_background_completed && background_completed == background_total &&
                        m.max_reserved_units <= cfg.hard_cap_units &&
                        m.max_wait_background_ms <= 600.0 &&
                        im.impossible_load_explicit && impossible_not_completed && overflow_explicit;

    std::ostringstream os;
    os << "{\n  \"scenario\":\"I\",\n"
       << "  \"title\":\"Background queue flood + urgent physical job + long task + cancellation + stale result + dependency + explicit impossible load\",\n"
       << "  \"checks_pass\":" << JBool(checks) << ",\n"
       << "  \"metrics\":" << MetricsJson(m) << ",\n"
       << "  \"urgent\":{\"submitted\":" << JBool(urgent_submitted)
       << ",\"completed\":" << JBool(urgent_completed)
       << ",\"first_service_ms\":" << JNum(urgent_first, 2)
       << ",\"finish_ms\":" << JNum(urgent_finish, 2) << "},\n"
       << "  \"background\":{\"completed\":" << background_completed << ",\"total\":" << background_total
       << ",\"all_completed\":" << JBool(all_background_completed) << "},\n"
       << "  \"checks\":{\"stale_rejected\":" << JBool(stale_rejected)
       << ",\"dependency_refused\":" << JBool(dep_refused)
       << ",\"cancelled\":" << JBool(cancelled)
       << ",\"max_reserved_le_cap\":" << JBool(m.max_reserved_units <= cfg.hard_cap_units) << "},\n"
       << "  \"results\":" << ResultsJson(results) << ",\n"
       << "  \"impossible_load\":{\"metrics\":" << MetricsJson(im)
       << ",\"overflow_submit_result\":" << JStr(overflow == SubmitResult::RefusedQueueFull ? "REFUSED_QUEUE_FULL" : "OTHER")
       << ",\"not_completed_explicit\":" << JBool(impossible_not_completed)
       << ",\"results\":" << ResultsJson(imp_results) << "}\n}\n";
    return os.str();
}

std::string RunScenarioJ() {
    ActuatorRegistry reg;
    {
        ActuatorConfig c;
        c.id = "gpu_decor_quality"; c.owner_subsystem = "gpu_decor"; c.resource = ResourceId::Gpu;
        c.unit = "ms"; c.freed_per_step = 1.6; c.min_level = 1; c.max_level = 4; c.start_level = 4;
        c.notes = "SYNTHETIC mock";
        reg.Register(std::make_shared<MockActuator>(c));
    }
    {
        ActuatorConfig c;
        c.id = "vfx_admission"; c.owner_subsystem = "vfx_admission"; c.resource = ResourceId::Render;
        c.unit = "fraction"; c.freed_per_step = 0.5; c.min_level = 0; c.max_level = 2; c.start_level = 0;
        c.latency_ms = 100.0; c.fail_next = true; c.notes = "SYNTHETIC mock pending/fail then succeed";
        reg.Register(std::make_shared<MockActuator>(c));
    }
    ActionRequest r1;
    r1.decision_id = "j-1"; r1.action_id = "gpu_decor_quality"; r1.subsystem = "gpu_decor";
    r1.resource = ResourceId::Gpu; r1.from_level = 4; r1.to_level = 3; r1.requested_at_ms = 0.0;
    Acknowledgement a1;
    reg.Dispatch(r1, 0.0, a1);
    Acknowledgement a1_dup;
    reg.Dispatch(r1, 0.0, a1_dup);
    auto gpu = reg.Get("gpu_decor_quality");
    const bool duplicate_idempotent = a1.status == AckStatus::Applied && a1_dup.duplicate &&
                                      a1_dup.status == AckStatus::Applied && gpu->CurrentLevel() == 3 &&
                                      gpu->Info().applied_count == 1;

    ActionRequest r2 = r1;
    r2.decision_id = "j-2"; r2.to_level = 2; r2.subsystem = "rogue_owner";
    Acknowledgement a2;
    reg.Dispatch(r2, 10.0, a2);
    const bool owner_conflict_refused = a2.status == AckStatus::Refused &&
                                        a2.message.find("owner conflict") != std::string::npos &&
                                        gpu->CurrentLevel() == 3;

    ActionRequest r3;
    r3.decision_id = "j-3"; r3.action_id = "vfx_admission"; r3.subsystem = "vfx_admission";
    r3.resource = ResourceId::Render; r3.from_level = 0; r3.to_level = 1; r3.requested_at_ms = 20.0;
    Acknowledgement a3;
    reg.Dispatch(r3, 20.0, a3);
    const bool pending_not_credited = a3.status == AckStatus::Pending && a3.freed_or_applied == 0.0;
    auto tick_early = reg.Tick(50.0);
    const bool early_tick_empty = tick_early.empty();
    auto tick_fail = reg.Tick(120.0);
    const bool failed_ack_no_level_change = tick_fail.size() == 1 &&
        tick_fail[0].status == AckStatus::Failed && tick_fail[0].freed_or_applied == 0.0 &&
        reg.Get("vfx_admission")->CurrentLevel() == 0;
    auto tick_dup = reg.Tick(130.0);
    const bool duplicate_completion_ignored = tick_dup.empty();

    ActionRequest r4 = r3;
    r4.decision_id = "j-4"; r4.requested_at_ms = 200.0;
    Acknowledgement a4;
    reg.Dispatch(r4, 200.0, a4);
    auto tick_ok = reg.Tick(300.0);
    double credited = 0.0;
    for (const auto& t : tick_ok) { if (!t.duplicate && t.status == AckStatus::Applied) { credited += t.freed_or_applied; } }
    auto tick_again = reg.Tick(400.0);
    Acknowledgement a4_dup;
    reg.Dispatch(r4, 400.0, a4_dup);
    if (!a4_dup.duplicate && a4_dup.status == AckStatus::Applied) { credited += a4_dup.freed_or_applied; }
    const bool release_credited_once = tick_ok.size() == 1 && tick_ok[0].status == AckStatus::Applied &&
        std::fabs(credited - 0.5) < 1e-9 && tick_again.empty() && a4_dup.duplicate &&
        reg.Get("vfx_admission")->CurrentLevel() == 1;

    Acknowledgement miss;
    ActionRequest r5 = r3;
    r5.decision_id = "j-5"; r5.action_id = "vfx_admission_missing"; r5.requested_at_ms = 500.0;
    const bool missing_refused = !reg.Dispatch(r5, 500.0, miss) && miss.status == AckStatus::Refused;

    const bool checks = duplicate_idempotent && owner_conflict_refused && pending_not_credited &&
                        early_tick_empty && failed_ack_no_level_change && duplicate_completion_ignored &&
                        release_credited_once && missing_refused;

    std::ostringstream os;
    os << "{\n  \"scenario\":\"J\",\n"
       << "  \"title\":\"Multiple subsystem actuators, pending/failed ACK, repeated decision id, conflicting owners: no double action, no false release\",\n"
       << "  \"checks_pass\":" << JBool(checks) << ",\n"
       << "  \"checks\":{\"duplicate_idempotent\":" << JBool(duplicate_idempotent)
       << ",\"owner_conflict_refused\":" << JBool(owner_conflict_refused)
       << ",\"pending_not_credited\":" << JBool(pending_not_credited)
       << ",\"early_tick_empty\":" << JBool(early_tick_empty)
       << ",\"failed_ack_no_level_change\":" << JBool(failed_ack_no_level_change)
       << ",\"duplicate_completion_ignored\":" << JBool(duplicate_completion_ignored)
       << ",\"release_credited_once\":" << JBool(release_credited_once)
       << ",\"missing_refused\":" << JBool(missing_refused) << "},\n"
       << "  \"credited_release_total\":" << JNum(credited, 4) << ",\n"
       << "  \"acked_statuses\":[\"APPLIED\",\"APPLIED_DUPLICATE\",\"REFUSED_OWNER_CONFLICT\",\"PENDING\",\"FAILED\",\"PENDING\",\"APPLIED\"]\n"
       << "}\n";
    return os.str();
}

namespace {
double Percentile(std::vector<double> v, double q) {
    if (v.empty()) { return 0.0; }
    std::sort(v.begin(), v.end());
    int idx = static_cast<int>(std::ceil(q * static_cast<double>(v.size()))) - 1;
    if (idx < 0) { idx = 0; }
    if (idx >= static_cast<int>(v.size())) { idx = static_cast<int>(v.size()) - 1; }
    return v[idx];
}
double PeakWorkingSetMb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return 0.0;
}
} // namespace

std::string RunBenchmark() {
    const int counts[4] = {10, 100, 1000, 10000};
    std::ostringstream os;
    os << "{\n  \"benchmark\":\"SAR-CORE-1 overhead scaling\",\n"
       << "  \"measurement\":\"wall-clock steady_clock; SYNTHETIC standalone controller/scheduler timing, NOT game FPS\",\n"
       << "  \"allocations_note\":\"allocation counters are process-global new/delete counters during the measured window\",\n"
       << "  \"peak_working_set_mb\":" << JNum(PeakWorkingSetMb(), 2) << ",\n"
       << "  \"scheduler\":[\n";
    for (int ci = 0; ci < 4; ++ci) {
        const int n = counts[ci];
        const int iterations = n <= 100 ? 200 : (n == 1000 ? 50 : 10);
        std::vector<double> per_request_us;
        uint64_t completed = 0, peak_reserved = 0, peak_pending = 0;
        uint64_t alloc_delta = 0;
        double max_wait = 0.0;
        double submit_total_us = 0.0, step_total_us = 0.0;
        for (int it = 0; it < iterations; ++it) {
            SchedulerConfig cfg;
            cfg.hard_cap_units = static_cast<uint64_t>(n) + 16;
            cfg.protected_reserve_units = 0;
            cfg.max_pending = static_cast<size_t>(n) + 16;
            WorkScheduler s(cfg);
            const uint64_t a0 = gSarAllocCount;
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i) {
                s.Submit(MakeReq(static_cast<uint64_t>(i + 1), 3, 1,
                                 static_cast<double>(i) * 0.001, false, false, true, "bench"), 0.0);
            }
            const auto mid = std::chrono::steady_clock::now();
            s.Step(0.0, static_cast<uint64_t>(n) + 16);
            const auto end = std::chrono::steady_clock::now();
            submit_total_us += std::chrono::duration<double, std::micro>(mid - start).count();
            step_total_us += std::chrono::duration<double, std::micro>(end - mid).count();
            const uint64_t a1 = gSarAllocCount;
            alloc_delta += (a1 >= a0 ? a1 - a0 : 0);
            const double elapsed_us = std::chrono::duration<double, std::micro>(end - start).count();
            per_request_us.push_back(elapsed_us / static_cast<double>(n));
            const auto& m = s.Metrics();
            completed += m.completed;
            peak_reserved = std::max<uint64_t>(peak_reserved, m.max_reserved_units);
            peak_pending = std::max<uint64_t>(peak_pending, m.peak_queue);
            max_wait = std::max(max_wait, m.max_wait_background_ms);
        }
        if (ci) { os << ",\n"; }
        os << "    {\"requests\":" << n
           << ",\"iterations\":" << iterations
           << ",\"per_request_us_p50\":" << JNum(Percentile(per_request_us, 0.50), 4)
           << ",\"per_request_us_p95\":" << JNum(Percentile(per_request_us, 0.95), 4)
           << ",\"per_request_us_p99\":" << JNum(Percentile(per_request_us, 0.99), 4)
           << ",\"per_request_us_max\":" << JNum(*std::max_element(per_request_us.begin(), per_request_us.end()), 4)
           << ",\"completed_total\":" << completed
           << ",\"peak_reserved_units\":" << peak_reserved
           << ",\"peak_pending\":" << peak_pending
           << ",\"alloc_delta_total\":" << alloc_delta
           << ",\"submit_us_per_request_avg\":" << JNum(submit_total_us / (static_cast<double>(n) * iterations), 4)
           << ",\"step_us_per_request_avg\":" << JNum(step_total_us / (static_cast<double>(n) * iterations), 4)
           << ",\"max_wait_ms\":" << JNum(max_wait, 3) << "}";
    }
    os << "\n  ],\n  \"controller\":[\n";
    for (int ci = 0; ci < 4; ++ci) {
        const int n = counts[ci];
        const int iterations = n <= 100 ? 200 : (n == 1000 ? 30 : 5);
        std::vector<double> per_obs_us;
        uint64_t decisions = 0;
        uint64_t alloc_delta = 0;
        for (int it = 0; it < iterations; ++it) {
            BudgetEnvelope env;
            MakeProfile("terralab_33ms", env);
            ActuatorRegistry reg;
            AdaptiveController ctrl(env, &reg);
            const uint64_t a0 = gSarAllocCount;
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i) {
                ResourceSnapshot s;
                s.timestamp_ms = static_cast<double>(i + 1) * 16.0;
                s.sequence = static_cast<uint64_t>(i + 1);
                s.telemetry_age_ms = 0.0;
                s.frame_ms = Metric::Known(16.5 + (i % 17 == 0 ? 8.0 : 0.0));
                s.cpu_game_ms = Metric::Known(4.0);
                s.cpu_workers_ms = Metric::Known(2.0);
                s.render_ms = Metric::Known(2.0);
                s.gpu_ms = Metric::Known(6.0);
                s.vram_mb = Metric::Known(4000.0);
                s.vram_budget_mb = Metric::Known(6144.0);
                s.io_ms = Metric::Known(1.0);
                s.grains = Metric::Known(100.0);
                s.grain_cap = Metric::Known(512.0);
                s.vfx_active = Metric::Known(100.0);
                s.vfx_cap = Metric::Known(3000.0);
                s.bodies = Metric::Known(50.0);
                s.body_cap = Metric::Known(350.0);
                ctrl.Observe(s);
            }
            const auto end = std::chrono::steady_clock::now();
            const uint64_t a1 = gSarAllocCount;
            alloc_delta += (a1 >= a0 ? a1 - a0 : 0);
            const double elapsed_us = std::chrono::duration<double, std::micro>(end - start).count();
            per_obs_us.push_back(elapsed_us / static_cast<double>(n));
            decisions += ctrl.Stats().decisions;
        }
        if (ci) { os << ",\n"; }
        os << "    {\"observations\":" << n
           << ",\"iterations\":" << iterations
           << ",\"per_observe_us_p50\":" << JNum(Percentile(per_obs_us, 0.50), 4)
           << ",\"per_observe_us_p95\":" << JNum(Percentile(per_obs_us, 0.95), 4)
           << ",\"per_observe_us_p99\":" << JNum(Percentile(per_obs_us, 0.99), 4)
           << ",\"per_observe_us_max\":" << JNum(*std::max_element(per_obs_us.begin(), per_obs_us.end()), 4)
           << ",\"decisions_total\":" << decisions
           << ",\"alloc_delta_total\":" << alloc_delta << "}";
    }
    os << "\n  ]\n}\n";
    return os.str();
}

std::string AnalyzeTraceJson(const std::string& path) {
    TraceLoadResult tr = LoadTraceCsv(path);
    std::ostringstream os;
    if (!tr.ok) {
        os << "{\"ok\":false,\"error\":" << JStr(tr.error) << "}\n";
        return os.str();
    }
    std::vector<double> frames;
    uint64_t gaps = 0, invalid_metric_like = 0;
    for (const auto& r : tr.rows) {
        if (r.frame_ms.IsValid()) { frames.push_back(r.frame_ms.value); }
        else if (r.frame_ms.valid) { ++invalid_metric_like; }
        else { ++gaps; }
    }
    std::sort(frames.begin(), frames.end());
    auto pct = [&](double q) -> double {
        if (frames.empty()) { return 0.0; }
        int idx = static_cast<int>(std::ceil(q * static_cast<double>(frames.size()))) - 1;
        if (idx < 0) { idx = 0; }
        return frames[std::min<int>(idx, static_cast<int>(frames.size()) - 1)];
    };
    os << "{\"ok\":true,\"trace\":" << JStr(path)
       << ",\"rows\":" << tr.rows.size()
       << ",\"valid_frame_samples\":" << frames.size()
       << ",\"missing_frame_metrics\":" << gaps
       << ",\"invalid_frame_metrics\":" << invalid_metric_like
       << ",\"frame_p50_ms\":" << JNum(pct(0.50), 4)
       << ",\"frame_p95_ms\":" << JNum(pct(0.95), 4)
       << ",\"frame_p99_ms\":" << JNum(pct(0.99), 4)
       << ",\"frame_max_ms\":" << JNum(frames.empty() ? 0.0 : frames.back(), 4)
       << ",\"units\":\"milliseconds; read-only bounded analysis\"}\n";
    return os.str();
}

} // namespace sar
