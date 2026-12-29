// SAR Core C++ unit/property tests. Standalone assertions, real failures both ways.
#include "sar/Actuators.h"
#include "sar/AdaptiveController.h"
#include "sar/LegacyGovernor.h"
#include "sar/Profiles.h"
#include "sar/JsonValue.h"
#include "sar/Scenarios.h"
#include "sar/SpfContractV2.h"
#include "sar/SpfScenario.h"
#include "sar/TraceRunner.h"
#include "sar/WorkScheduler.h"

#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

uint64_t gSarAllocCount = 0;
uint64_t gSarLiveAllocs = 0;
uint64_t gSarPeakLiveAllocs = 0;

namespace {

int g_tests = 0;
int g_failures = 0;
std::string g_current;

void BeginTest(const std::string& name) { g_current = name; ++g_tests; }
void Fail(const std::string& msg) {
    ++g_failures;
    std::cerr << "FAIL [" << g_current << "]: " << msg << "\n";
}
#define CHECK(cond) do { if (!(cond)) { Fail(std::string("CHECK failed: ") + #cond + " at line " + std::to_string(__LINE__)); } } while (0)
#define CHECK_NEAR(a, b, tol) do { if (!(std::fabs((a) - (b)) <= (tol))) { Fail(std::string("CHECK_NEAR failed: ") + #a + "=" + std::to_string(a) + " vs " + #b + "=" + std::to_string(b) + " at line " + std::to_string(__LINE__)); } } while (0)

sar::ResourceSnapshot Snap(double t, uint64_t seq) {
    sar::ResourceSnapshot s;
    s.timestamp_ms = t;
    s.sequence = seq;
    s.telemetry_age_ms = 0.0;
    s.frame_ms = sar::Metric::Known(16.5);
    s.cpu_game_ms = sar::Metric::Known(3.0);
    s.cpu_workers_ms = sar::Metric::Known(2.0);
    s.render_ms = sar::Metric::Known(2.0);
    s.gpu_ms = sar::Metric::Known(5.0);
    s.ram_mb = sar::Metric::Known(4096.0);
    s.ram_budget_mb = sar::Metric::Known(16384.0);
    s.vram_mb = sar::Metric::Known(4000.0);
    s.vram_budget_mb = sar::Metric::Known(6144.0);
    s.io_ms = sar::Metric::Known(1.0);
    s.grains = sar::Metric::Known(100.0);
    s.grain_cap = sar::Metric::Known(512.0);
    s.vfx_active = sar::Metric::Known(100.0);
    s.vfx_cap = sar::Metric::Known(3000.0);
    s.bodies = sar::Metric::Known(50.0);
    s.body_cap = sar::Metric::Known(350.0);
    s.queue_age_ms = sar::Metric::Known(0.0);
    s.backlog = sar::Metric::Known(0.0);
    return s;
}

void RegisterMocks(sar::ActuatorRegistry& reg, const sar::BudgetEnvelope& env) {
    auto regOne = [&](const std::string& id, const std::string& owner, sar::ResourceId res,
                      const std::string& unit, double freed, int minl, int maxl, int start,
                      double latency) {
        sar::ActuatorConfig c;
        c.id = id; c.owner_subsystem = owner; c.resource = res; c.unit = unit;
        c.freed_per_step = freed; c.min_level = minl; c.max_level = maxl; c.start_level = start;
        c.latency_ms = latency; c.notes = "SYNTHETIC test mock";
        reg.Register(std::make_shared<sar::MockActuator>(c));
    };
    regOne("cpu_work_quota", "cpu_work", sar::ResourceId::CpuGame, "ms", env.cpu_quota_step_saving_ms,
           env.cpu_quota_min, env.cpu_quota_max, env.cpu_quota_start, 0.0);
    regOne("cpu_worker_quota", "cpu_workers", sar::ResourceId::CpuWorkers, "ms", env.cpu_quota_step_saving_ms,
           env.cpu_quota_min, env.cpu_quota_max, env.cpu_quota_start, 0.0);
    regOne("gpu_decor_quality", "gpu_decor", sar::ResourceId::Gpu, "ms", env.gpu_decor_step_saving_ms,
           env.gpu_decor_min, env.gpu_decor_max, env.gpu_decor_start, 0.0);
    regOne("vram_streaming", "vram_stream", sar::ResourceId::Vram, "mb", env.vram_stream_step_freed_mb,
           env.vram_stream_min, env.vram_stream_max, env.vram_stream_start, 400.0);
    // vfx_admission deliberately absent
}

void TestLegacyUnderBudgetAndLadder() {
    BeginTest("LegacyGovernorUnderBudget");
    {
        sar::LegacyGovernor g(512, 4096, 3000, 350);
        for (int i = 0; i < 600; ++i) { g.FeedFrameMs(16.0, 0, 0, 0); }
        const auto st = g.Stats();
        CHECK(st.level == 0);
        CHECK(st.transitions == 0);
        CHECK(st.cap_local == 512);
        CHECK(st.cap_global == 4096);
    }
    BeginTest("LegacyGovernorLadderUpAndRestore");
    {
        sar::LegacyGovernor g(512, 4096, 3000, 350);
        double last_t = 0.0;
        int prev = 0;
        std::vector<double> trans_t;
        for (int i = 0; i < 1500; ++i) { // 60 s of 40 ms frames
            g.FeedFrameMs(40.0, 0, 0, 0);
            if (g.Level() != prev) {
                const double t = (i + 1) * 0.040;
                trans_t.push_back(t);
                if (last_t > 0.0) { CHECK(t - last_t >= 3.0 - 1e-6); }
                last_t = t;
                prev = g.Level();
            }
        }
        auto st = g.Stats();
        CHECK(st.level == 3);
        CHECK(st.transitions == 3);
        CHECK(st.cap_local == 128);
        CHECK(st.cap_global == 1024);
        CHECK(st.unresolved_warnings >= 1);
        CHECK(st.overload_unresolved);
        CHECK(trans_t.size() == 3);
        if (trans_t.size() == 3) {
            // Historical SIMLOAD-C2 reference: 3.12 / 6.20 / 9.28 s (policy model; see evidence).
            CHECK_NEAR(trans_t[0], 3.12, 0.35);
            CHECK_NEAR(trans_t[1], 6.20, 0.35);
            CHECK_NEAR(trans_t[2], 9.28, 0.35);
        }
        // Calm descent one step at a time, caps restored exactly.
        prev = g.Level();
        int descents = 0;
        for (int i = 0; i < 2250; ++i) { // 45 s of 20 ms frames
            g.FeedFrameMs(20.0, 0, 0, 0);
            if (g.Level() != prev) {
                CHECK(g.Level() == prev - 1);
                --prev;
                ++descents;
            }
        }
        st = g.Stats();
        CHECK(st.level == 0);
        CHECK(descents == 3);
        CHECK(st.cap_local == 512);
        CHECK(st.cap_global == 4096);
        CHECK_NEAR(st.vfx_cap_scale, 1.0, 1e-9);
    }
    BeginTest("LegacyGovernorDeterminismAndOscillation");
    {
        auto run = [](std::vector<int>* out_samples) {
            sar::LegacyGovernor g(512, 4096, 3000, 350);
            for (int i = 0; i < 600; ++i) { g.FeedFrameMs(16.0, 0, 0, 0); }
            for (int i = 0; i < 600; ++i) { g.FeedFrameMs(40.0, 0, 0, 0); }
            for (int i = 0; i < 600; ++i) { g.FeedFrameMs(20.0, 0, 0, 0); }
            if (out_samples) { for (int i = 0; i < 0; ++i) { out_samples->push_back(0); } }
            return g;
        };
        sar::LegacyGovernor a = run(nullptr);
        sar::LegacyGovernor b = run(nullptr);
        CHECK(a.Level() == b.Level());
        CHECK(a.TransitionCount() == b.TransitionCount());
        CHECK(a.LevelHash() == b.LevelHash());
        // Oscillating 16/40 ms frames: bound by MaxLevel transitions in the historical C2 check.
        sar::LegacyGovernor osc(512, 4096, 3000, 350);
        int transitions = 0, prev = 0;
        for (int i = 0; i < 300; ++i) {
            osc.FeedFrameMs((i % 2 == 0) ? 16.0 : 40.0, 0, 0, 0);
            if (osc.Level() != prev) { ++transitions; prev = osc.Level(); }
        }
        CHECK(transitions <= sar::LegacyGovernor::MaxLevel);
    }
    BeginTest("LegacyGovernorVfxFullEscalatesEvenWithCalmFrame");
    {
        sar::LegacyGovernor g(512, 4096, 3000, 350);
        for (int i = 0; i < 750; ++i) { g.FeedFrameMs(16.0, 0, 3000, 0); }
        CHECK(g.Level() >= 1);
        CHECK(g.Stats().cap_local < 512);
    }
}

void TestActuators() {
    BeginTest("ActuatorDuplicatePendingFailNoDoubleCredit");
    {
        sar::ActuatorRegistry reg;
        sar::ActuatorConfig vc;
        vc.id = "vfx_admission"; vc.owner_subsystem = "vfx_admission"; vc.resource = sar::ResourceId::Render;
        vc.unit = "fraction"; vc.freed_per_step = 0.5; vc.min_level = 0; vc.max_level = 2; vc.start_level = 0;
        vc.latency_ms = 100.0; vc.fail_next = true;
        reg.Register(std::make_shared<sar::MockActuator>(vc));
        sar::ActionRequest r;
        r.decision_id = "x-1"; r.action_id = "vfx_admission"; r.subsystem = "vfx_admission";
        r.resource = sar::ResourceId::Render; r.from_level = 0; r.to_level = 1; r.requested_at_ms = 0.0;
        sar::Acknowledgement a;
        CHECK(reg.Dispatch(r, 0.0, a));
        CHECK(a.status == sar::AckStatus::Pending);
        CHECK_NEAR(a.freed_or_applied, 0.0, 1e-12);
        sar::Acknowledgement dup;
        CHECK(reg.Dispatch(r, 0.0, dup));
        CHECK(dup.duplicate);
        auto early = reg.Tick(50.0);
        CHECK(early.empty());
        auto fail = reg.Tick(100.0);
        CHECK(fail.size() == 1 && fail[0].status == sar::AckStatus::Failed && fail[0].freed_or_applied == 0.0);
        CHECK(reg.Get("vfx_admission")->CurrentLevel() == 0);
        CHECK(reg.Tick(200.0).empty());
        r.decision_id = "x-2"; r.requested_at_ms = 200.0;
        CHECK(reg.Dispatch(r, 200.0, a));
        CHECK(a.status == sar::AckStatus::Pending);
        auto ok = reg.Tick(300.0);
        CHECK(ok.size() == 1 && ok[0].status == sar::AckStatus::Applied);
        CHECK_NEAR(ok[0].freed_or_applied, 0.5, 1e-12);
        CHECK(reg.Get("vfx_admission")->CurrentLevel() == 1);
        CHECK(reg.Tick(400.0).empty()); // no duplicate completion
        CHECK(reg.Dispatch(r, 400.0, dup));
        CHECK(dup.duplicate);
        CHECK(reg.Get("vfx_admission")->CurrentLevel() == 1); // no double action
    }
    BeginTest("ActuatorOwnerConflictAndMissing");
    {
        sar::ActuatorRegistry reg;
        sar::ActuatorConfig c;
        c.id = "gpu_decor_quality"; c.owner_subsystem = "gpu_decor"; c.resource = sar::ResourceId::Gpu;
        c.unit = "ms"; c.freed_per_step = 1.6; c.min_level = 1; c.max_level = 4; c.start_level = 4;
        reg.Register(std::make_shared<sar::MockActuator>(c));
        sar::ActionRequest r;
        r.decision_id = "conflict"; r.action_id = "gpu_decor_quality"; r.subsystem = "rogue";
        r.resource = sar::ResourceId::Gpu; r.from_level = 4; r.to_level = 3;
        sar::Acknowledgement a;
        CHECK(reg.Dispatch(r, 0.0, a));
        CHECK(a.status == sar::AckStatus::Refused);
        CHECK(a.message.find("owner conflict") != std::string::npos);
        CHECK(reg.Get("gpu_decor_quality")->CurrentLevel() == 4);
        sar::ActionRequest m = r;
        m.decision_id = "missing"; m.action_id = "no_such_actuator"; m.subsystem = "no_such";
        sar::Acknowledgement mm;
        CHECK(!reg.Dispatch(m, 0.0, mm));
        CHECK(mm.status == sar::AckStatus::Refused);
    }
}

void TestScheduler() {
    BeginTest("SchedulerRequiredSupportConflict");
    {
        sar::SchedulerConfig cfg;
        cfg.hard_cap_units = 100; cfg.protected_reserve_units = 20; cfg.max_noncritical_reservation = 24;
        sar::WorkScheduler s(cfg);
        sar::WorkRequest oldr; oldr.id = 1; oldr.work_class = 0; oldr.total_units = 100;
        oldr.remaining_units = 100; oldr.required = true; oldr.critical = true; oldr.cancellable = false;
        sar::WorkRequest newr = oldr; newr.id = 2; newr.total_units = 20; newr.remaining_units = 20;
        newr.due_ms = 500.0;
        CHECK(s.Submit(oldr, 0.0) == sar::SubmitResult::Accepted);
        s.Step(0.0, 40);
        CHECK(s.Submit(newr, 10.0) == sar::SubmitResult::Accepted);
        s.Step(10.0, 40);
        for (int i = 0; i < 10; ++i) { s.Step(20.0 + i * 10.0, 40); }
        bool old_done = false, new_refused = false;
        for (const auto& r : s.Results()) {
            if (r.id == 1) { old_done = r.state == sar::WorkState::Completed && r.published; }
            if (r.id == 2) {
                new_refused = r.state == sar::WorkState::Refused &&
                              r.reason.find("existing_support_protected") != std::string::npos &&
                              r.units_done == 0;
            }
        }
        CHECK(old_done);
        CHECK(new_refused);
        CHECK(s.Metrics().max_reserved_units <= cfg.hard_cap_units);
        CHECK(s.Metrics().refused_protected_conflict == 1);
    }
    BeginTest("SchedulerFloodUrgentStaleCancelDeps");
    {
        sar::SchedulerConfig cfg;
        cfg.hard_cap_units = 100; cfg.protected_reserve_units = 20; cfg.max_noncritical_reservation = 24;
        cfg.max_pending = 32;
        sar::WorkScheduler s(cfg);
        auto req = [](uint64_t id, int cls, uint64_t units, double due = 0.0) {
            sar::WorkRequest r; r.id = id; r.work_class = cls; r.total_units = units;
            r.remaining_units = units; r.due_ms = due; r.kind = "test"; return r;
        };
        for (int i = 0; i < 10; ++i) { s.Submit(req(100 + i, 3, 12), 0.0); }
        s.Submit(req(150, 3, 80), 0.0);
        s.Submit(req(300, 3, 60), 0.0);
        sar::WorkRequest stale = req(400, 2, 5); stale.key = "chunk"; stale.expected_revision = 1;
        s.Submit(stale, 0.0);
        sar::WorkRequest dep = req(500, 2, 5); dep.dependencies.push_back(400);
        s.Submit(dep, 0.0);
        for (double t = 0.0; t <= 600.0; t += 10.0) {
            if (std::fabs(t - 50.0) < 1e-6) { s.InvalidateKey("chunk", 2); }
            if (std::fabs(t - 100.0) < 1e-6) { s.Submit(req(200, 1, 10, 140.0), t); }
            if (std::fabs(t - 10.0) < 1e-6) { CHECK(s.Cancel(300, t)); }
            s.Step(t, 30);
        }
        bool urgent_ok = false, stale_ok = false, dep_ok = false, cancel_ok = false;
        int bg_ok = 0;
        for (const auto& r : s.Results()) {
            if (r.id == 200) { urgent_ok = r.state == sar::WorkState::Completed && r.published && r.finish_ms <= 200.0; }
            if (r.id == 400) { stale_ok = r.state == sar::WorkState::StaleRejected && !r.published; }
            if (r.id == 500) { dep_ok = r.state == sar::WorkState::Refused && r.reason == "refused_dep_failed"; }
            if (r.id == 300) { cancel_ok = r.state == sar::WorkState::Cancelled; }
            if ((r.id >= 100 && r.id <= 109) || r.id == 150) {
                if (r.state == sar::WorkState::Completed && r.published) { ++bg_ok; }
            }
        }
        CHECK(urgent_ok);
        CHECK(stale_ok);
        CHECK(dep_ok);
        CHECK(cancel_ok);
        CHECK(bg_ok == 11);
        CHECK(s.Metrics().max_reserved_units <= cfg.hard_cap_units);
        CHECK(s.Metrics().max_wait_background_ms <= 600.0);
    }
    BeginTest("SchedulerQueueFullAndImpossibleExplicit");
    {
        sar::SchedulerConfig cfg;
        cfg.hard_cap_units = 20; cfg.protected_reserve_units = 0; cfg.max_pending = 2;
        sar::WorkScheduler s(cfg);
        sar::WorkRequest a; a.id = 900; a.work_class = 3; a.total_units = 1000; a.remaining_units = 1000; a.due_ms = 50.0;
        sar::WorkRequest b = a; b.id = 901; b.total_units = 10; b.remaining_units = 10; b.due_ms = 0.0;
        sar::WorkRequest c = b; c.id = 902;
        CHECK(s.Submit(a, 0.0) == sar::SubmitResult::Accepted);
        CHECK(s.Submit(b, 0.0) == sar::SubmitResult::Accepted);
        CHECK(s.Submit(c, 0.0) == sar::SubmitResult::RefusedQueueFull);
        for (double t = 0.0; t <= 200.0; t += 10.0) { s.Step(t, 10); }
        CHECK(s.Metrics().refused_queue_full == 1);
        CHECK(s.Metrics().deadline_misses >= 1);
        CHECK(s.PendingUnits() > 0);
        s.MarkImpossibleLoad("demand exceeds bounded drain capacity");
        CHECK(s.Metrics().impossible_load_explicit);
        bool a_completed = false;
        for (const auto& r : s.Results()) { if (r.id == 900 && r.state == sar::WorkState::Completed) { a_completed = true; } }
        CHECK(!a_completed);
    }
}

void TestControllerScenarios() {
    BeginTest("ScenarioA_CPUOnly_GPUUntouched");
    {
        sar::BudgetEnvelope env; CHECK(sar::MakeProfile("terralab_33ms", env));
        sar::ActuatorRegistry reg; RegisterMocks(reg, env);
        sar::AdaptiveController c(env, &reg);
        double t = 0.0; uint64_t seq = 1;
        for (int i = 0; i < 200; ++i) {
            auto s = Snap(t, seq++);
            s.frame_ms = sar::Metric::Known(45.0);
            s.cpu_game_ms = sar::Metric::Known(20.0);
            s.gpu_ms = sar::Metric::Known(4.0);
            c.Observe(s); t += 40.0;
        }
        CHECK(c.LevelOf("cpu_work_quota") >= 1);
        CHECK(c.LevelOf("gpu_decor_quality") == 4);
        CHECK(c.LevelOf("cpu_worker_quota") == 0);
        bool only_cpu = !c.Decisions().empty();
        for (const auto& d : c.Decisions()) {
            if (d.subsystem != "cpu_work_quota") { only_cpu = false; }
            if (d.from_level != d.to_level) {
                CHECK(d.subsystem == "cpu_work_quota" && d.to_level == d.from_level + 1);
            }
        }
        CHECK(only_cpu);
        CHECK(!c.Stats().physical_caps_modified);
    }
    BeginTest("ScenarioB_GPUOnly_CPUCapsUntouched");
    {
        sar::BudgetEnvelope env; CHECK(sar::MakeProfile("terralab_33ms", env));
        sar::ActuatorRegistry reg; RegisterMocks(reg, env);
        sar::AdaptiveController c(env, &reg);
        double t = 0.0; uint64_t seq = 1;
        for (int i = 0; i < 200; ++i) {
            auto s = Snap(t, seq++);
            s.frame_ms = sar::Metric::Known(45.0);
            s.cpu_game_ms = sar::Metric::Known(3.0);
            s.gpu_ms = sar::Metric::Known(20.0);
            c.Observe(s); t += 40.0;
        }
        CHECK(c.LevelOf("gpu_decor_quality") < 4);
        CHECK(c.LevelOf("cpu_work_quota") == 0);
        CHECK(c.LevelOf("cpu_worker_quota") == 0);
        bool only_gpu = !c.Decisions().empty();
        for (const auto& d : c.Decisions()) {
            if (d.subsystem != "gpu_decor_quality") { only_gpu = false; }
        }
        CHECK(only_gpu);
    }
    BeginTest("ScenarioC_VramPendingNotCreditedUntilApplied");
    {
        sar::BudgetEnvelope env; CHECK(sar::MakeProfile("terralab_33ms", env));
        sar::ActuatorRegistry reg; RegisterMocks(reg, env);
        sar::AdaptiveController c(env, &reg);
        double t = 0.0; uint64_t seq = 1;
        double first_pending_time = -1.0;
        double first_applied_time = -1.0;
        for (int i = 0; i < 300; ++i) { // 12 s at 40 ms
            auto s = Snap(t, seq++);
            s.vram_mb = sar::Metric::Known(5550.0);
            s.vram_budget_mb = sar::Metric::Known(5200.0); // budget shrinks below nominal 6 GB
            c.Observe(s);
            for (const auto& d : c.Decisions()) {
                if (d.subsystem == "vram_streaming" && d.from_level != d.to_level &&
                    d.status == sar::DecisionStatus::Pending && first_pending_time < 0.0) {
                    first_pending_time = d.timestamp_ms;
                }
            }
            for (const auto& a : c.Acks()) {
                if (a.actuator == "vram_streaming" && a.status == sar::AckStatus::Applied &&
                    !a.duplicate && first_applied_time < 0.0) {
                    first_applied_time = a.completion_ms;
                }
            }
            if (first_pending_time >= 0.0 && t >= first_pending_time && t < first_pending_time + 400.0) {
                // While pending, no applied credit may exist yet.
                CHECK(c.Stats().applied_vram_freed_mb == 0.0);
                CHECK(c.Stats().pending_vram_freed_mb >= 384.0 - 1e-9);
            }
            t += 40.0;
        }
        CHECK(first_pending_time >= 0.0);
        CHECK(first_applied_time >= first_pending_time + 399.0);
        CHECK(c.LevelOf("vram_streaming") >= 1);
        CHECK_NEAR(c.Stats().applied_vram_freed_mb,
                   static_cast<double>(c.LevelOf("vram_streaming")) * env.vram_stream_step_freed_mb, 1e-6);
        CHECK(c.LevelOf("cpu_work_quota") == 0);
        CHECK(c.LevelOf("gpu_decor_quality") == 4);
    }
    BeginTest("ScenarioD_VfxFullOnlyVfxUnresolved");
    {
        sar::BudgetEnvelope env; CHECK(sar::MakeProfile("terralab_33ms", env));
        sar::ActuatorRegistry reg; RegisterMocks(reg, env);
        sar::AdaptiveController c(env, &reg);
        double t = 0.0; uint64_t seq = 1;
        for (int i = 0; i < 300; ++i) { // 12 s normal frame time
            auto s = Snap(t, seq++);
            s.vfx_active = sar::Metric::Known(3000.0);
            s.vfx_cap = sar::Metric::Known(3000.0);
            c.Observe(s); t += 40.0;
        }
        CHECK(c.LevelOf("cpu_work_quota") == 0);
        CHECK(c.LevelOf("gpu_decor_quality") == 4);
        CHECK(c.LevelOf("vfx_admission") == 0);
        CHECK(c.Stats().unresolved_events >= 1);
        CHECK(!c.Decisions().empty());
        bool only_vfx = true, has_unserved = false;
        for (const auto& d : c.Decisions()) {
            if (d.subsystem != "vfx_admission") { only_vfx = false; }
            if (d.status == sar::DecisionStatus::RefusedOrUnresolved) {
                for (const auto& o : d.unserved_obligations) {
                    if (o.find("missing_actuator") != std::string::npos) { has_unserved = true; }
                }
            }
        }
        CHECK(only_vfx);
        CHECK(has_unserved);
        CHECK(!c.Stats().physical_caps_modified);
    }
    BeginTest("ScenarioF_G_H_CeilStaleInvalidDeterminism");
    {
        sar::BudgetEnvelope env; CHECK(sar::MakeProfile("terralab_33ms", env));
        // Reduce GPU with sustained overload, then calm; include stale window; verify upgrades only fresh.
        sar::ActuatorRegistry reg1; RegisterMocks(reg1, env);
        sar::AdaptiveController c(env, &reg1);
        double t = 0.0; uint64_t seq = 1;
        for (int i = 0; i < 200; ++i) { // 8 s overload
            auto s = Snap(t, seq++);
            s.frame_ms = sar::Metric::Known(48.0);
            s.gpu_ms = sar::Metric::Known(22.0);
            c.Observe(s); t += 40.0;
        }
        const int low_level = c.LevelOf("gpu_decor_quality");
        CHECK(low_level < 4);
        double stale_start = 14000.0, stale_end = 18000.0;
        int upgrades_before_stale = 0;
        for (int i = 0; i < 1050; ++i) { // 42 s calm, total t->50 s
            auto s = Snap(t, seq++);
            if (t >= stale_start && t < stale_end) { s.telemetry_age_ms = 2000.0; } // stale
            // low noise near threshold elsewhere but calm values below ratio
            c.Observe(s);
            if (c.Stats().upgrades > upgrades_before_stale) {
                // Record upgrades; none may happen inside stale window.
                CHECK(!(t >= stale_start && t < stale_end));
                for (const auto& d : c.Decisions()) {
                    if (d.from_level != d.to_level && d.to_level > d.from_level && d.subsystem == "gpu_decor_quality") {
                        CHECK(!(d.timestamp_ms >= stale_start && d.timestamp_ms < stale_end));
                    }
                }
                upgrades_before_stale = static_cast<int>(c.Stats().upgrades);
            }
            t += 40.0;
        }
        CHECK(c.Stats().stale_samples > 0);
        CHECK(c.LevelOf("gpu_decor_quality") == 4);
        CHECK(c.Stats().upgrades >= 1);
        for (const auto& d : c.Decisions()) {
            CHECK(d.to_level >= env.gpu_decor_min && d.to_level <= env.gpu_decor_max);
        }

        // Determinism: same feed -> identical hashes.
        sar::ActuatorRegistry reg2; RegisterMocks(reg2, env);
        sar::AdaptiveController c2(env, &reg2);
        double t2 = 0.0; uint64_t seq2 = 1;
        for (int i = 0; i < 200; ++i) {
            auto s = Snap(t2, seq2++); s.frame_ms = sar::Metric::Known(48.0); s.gpu_ms = sar::Metric::Known(22.0);
            c2.Observe(s); t2 += 40.0;
        }
        for (int i = 0; i < 1050; ++i) {
            auto s = Snap(t2, seq2++);
            if (t2 >= stale_start && t2 < stale_end) { s.telemetry_age_ms = 2000.0; }
            c2.Observe(s); t2 += 40.0;
        }
        CHECK(c2.DecisionHash() == c.DecisionHash());
        CHECK(c2.FinalStateHash() == c.FinalStateHash());
    }
    BeginTest("ScenarioH_InvalidTelemetryNoInvalidDecisions");
    {
        sar::BudgetEnvelope env; CHECK(sar::MakeProfile("terralab_33ms", env));
        sar::ActuatorRegistry reg; RegisterMocks(reg, env);
        sar::AdaptiveController c(env, &reg);
        double t = 0.0; uint64_t seq = 1;
        for (int i = 0; i < 100; ++i) {
            auto s = Snap(t, seq++);
            if (i % 5 == 0) { s.gpu_ms = sar::Metric::Invalid(); } // NaN/Inf-like GPU telemetry
            if (i % 7 == 0) { s.telemetry_age_ms = 2000.0; }        // late telemetry
            if (i % 11 == 0) { s.render_ms = sar::Metric::Invalid(); }
            c.Observe(s);
            if (i == 50) {
                auto reordered = Snap(t - 100.0, 1);
                c.Observe(reordered);
            }
            t += 40.0;
        }
        CHECK(c.Stats().invalid_metric_count > 0);
        CHECK(c.Stats().stale_samples > 0);
        CHECK(c.Stats().snapshots_rejected_reordered >= 1);
        CHECK(c.Decisions().empty()); // no invalid decisions from bad telemetry/frame cap
        CHECK(c.LevelOf("gpu_decor_quality") == 4);
        CHECK(c.LevelOf("cpu_work_quota") == 0);
    }
    BeginTest("ScenarioJ_ActuatorChecks");
    {
        const std::string j = sar::RunScenarioJ();
        CHECK(j.find("\"checks_pass\":true") != std::string::npos);
    }
    BeginTest("ScenarioE_I_JsonChecks");
    {
        const std::string e = sar::RunScenarioE();
        CHECK(e.find("\"checks_pass\":true") != std::string::npos);
        const std::string i = sar::RunScenarioI();
        CHECK(i.find("\"checks_pass\":true") != std::string::npos);
    }
}

void TestShadowRecommendationAndSpfContract() {
    BeginTest("ShadowRecommendationOnlyNoApplied");
    {
        sar::BudgetEnvelope env; CHECK(sar::MakeProfile("terralab_33ms", env));
        sar::AdaptiveController c(env, nullptr); // no actuator attached
        c.SetRecommendationOnly(true);
        CHECK(c.IsRecommendationOnly());
        double t = 0.0; uint64_t seq = 1;
        for (int i = 0; i < 200; ++i) {
            auto s = Snap(t, seq++);
            s.frame_ms = sar::Metric::Known(45.0);
            s.cpu_game_ms = sar::Metric::Known(20.0);
            s.gpu_ms = sar::Metric::Known(4.0);
            c.Observe(s); t += 40.0;
        }
        CHECK(c.LevelOf("cpu_work_quota") >= 1);
        CHECK(c.Stats().applied_acks == 0);
        CHECK(c.Stats().recommendations >= 1);
        CHECK(!c.Decisions().empty());
        bool all_recommended = true;
        for (const auto& d : c.Decisions()) {
            if (d.from_level != d.to_level) {
                if (d.status != sar::DecisionStatus::RecommendedNotApplied) { all_recommended = false; }
                if (d.subsystem != "cpu_work_quota") { all_recommended = false; }
            }
        }
        CHECK(all_recommended);
        CHECK(!c.Stats().physical_caps_modified);
    }
    BeginTest("SpfContractMockChecks");
    {
        const std::string spf = sar::RunScenarioSpf();
        CHECK(spf.find("\"checks_pass\":true") != std::string::npos);
        CHECK(spf.find("MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION") != std::string::npos);
    }
}

sar::JsonValue LoadFixture(const std::string& relative) {
    const std::string path = "Data/SPFContract/v2/Integration/SAR/v2/fixtures/" + relative;
    std::ifstream in(path);
    if (!in) { Fail("fixture missing: " + path); return sar::JsonValue::Object(); }
    std::ostringstream ss;
    ss << in.rdbuf();
    try {
        return sar::JsonValue::Parse(ss.str());
    } catch (const std::exception& exc) {
        Fail("fixture JSON parse failed: " + std::string(exc.what()));
        return sar::JsonValue::Object();
    }
}

void TestSpfContractV2Adapter() {
    BeginTest("SpfContractV2CanonicalLifecycleMeasuredCredit");
    {
        const sar::JsonValue offer = LoadFixture("positive/offer_optional_preload.json");
        const sar::JsonValue ack = LoadFixture("positive/ack_applied_pending_reconcile.json");
        const sar::JsonValue rec = LoadFixture("positive/reconcile_measured_once.json");
        sar::SpfContractV2 adapter;
        adapter.SetReference(offer);
        const auto sub = adapter.SubmitOffer(offer);
        CHECK(sub.Get("status").AsString() == "ACCEPTED");
        const auto res = adapter.ReserveOffer("offer_A");
        CHECK(res.Get("status").AsString() == "ACCEPTED");
        CHECK(res.Get("lifecycle_state").AsString() == "RESERVED");
        const auto pend = adapter.MarkPending("offer_A");
        CHECK(pend.Get("status").AsString() == "ACCEPTED");
        const auto ack_out = adapter.SubmitAck(ack);
        CHECK(ack_out.Get("status").AsString() == "ACCEPTED");
        CHECK(ack_out.Get("credits_resource").AsBool(true) == false);
        CHECK(adapter.Ledger().Get("measured_credits_mb").AsNumber() == 0.0);
        const auto rec_out = adapter.Reconcile(rec);
        CHECK(rec_out.Get("status").AsString() == "ACCEPTED");
        CHECK(rec_out.Get("credit_applied").AsBool() == true);
        CHECK_NEAR(rec_out.Get("measured_savings_credited_mb").AsNumber(), 200.0, 1e-9);
        CHECK_NEAR(rec_out.Get("theoretical_cost_credited_mb").AsNumber(), 0.0, 1e-9);
        CHECK_NEAR(rec_out.Get("theoretical_cost_not_credited_mb").AsNumber(), 250.0, 1e-9);
        const auto dup_ack = adapter.SubmitAck(ack);
        CHECK(dup_ack.Get("status").AsString() == "IGNORED_DUPLICATE");
        const auto dup_rec = adapter.Reconcile(rec);
        CHECK(dup_rec.Get("status").AsString() == "IGNORED_DUPLICATE");
        CHECK_NEAR(adapter.Ledger().Get("measured_credits_mb").AsNumber(), 200.0, 1e-9);
        CHECK(adapter.Snapshot().Get("offers").Get("offer_A").AsString() == "APPLIED_RECONCILED");
    }
    BeginTest("SpfContractV2MandatoryOverCapAndShrink");
    {
        sar::SpfContractV2 mandatory(5000.0, 6144.0, 60, 40);
        std::vector<std::string> mandatory_ids;
        for (int i = 0; i < 60; ++i) { mandatory_ids.push_back("m" + std::to_string(i)); }
        std::vector<std::pair<std::string, double>> optional;
        for (int i = 0; i < 20; ++i) { optional.push_back({"o" + std::to_string(i), static_cast<double>(i)}); }
        const auto plan = mandatory.AdmissionPlan(mandatory_ids, optional, 40);
        CHECK(plan.Get("admission_status").AsString() == "REFUSED");
        CHECK(plan.Get("reason").AsString() == "MANDATORY_REQUIRED_OVER_HARD_CAP");
        CHECK(plan.Get("unsatisfied_required").AsArray().size() == 60);
        CHECK(plan.Get("granted_optional").AsArray().empty());

        sar::SpfContractV2 over(5800.0, 6144.0, 20, 40);
        over.SetReference(LoadFixture("positive/offer_optional_preload.json"));
        over.ApplyCapacityShrink(LoadFixture("positive/capacity_shrink_overcommitted.json"));
        const auto l = over.Ledger();
        CHECK(l.Get("overcommitted").AsBool() == true);
        CHECK_NEAR(l.Get("committed_steady_mb").AsNumber(), 5800.0, 1e-9);
        const auto refused = over.SubmitOffer(LoadFixture("positive/offer_optional_preload.json"));
        CHECK(refused.Get("status").AsString() == "REFUSED_OR_UNRESOLVED");
        CHECK(refused.Get("reason").AsString() == "OVERCOMMITTED_NO_NEW_ALLOCATIONS");
    }
    BeginTest("SpfContractV2StrictUnitsNoImplicitConversion");
    {
        sar::JsonValue offer = LoadFixture("positive/offer_optional_preload.json");
        auto& rv = offer.AsObjectMutable()["resource_vector"].AsObjectMutable();
        auto& tp = rv["temporary_peak"].AsArrayMutable()[0].AsObjectMutable();
        tp["unit"] = sar::JsonValue("GB");
        sar::SpfContractV2 adapter;
        adapter.SetReference(LoadFixture("positive/offer_optional_preload.json"));
        const auto r = adapter.SubmitOffer(offer);
        CHECK(r.Get("status").AsString() == "REFUSED");
        CHECK(r.Get("reason").AsString().find("INVALID_COST_VALUE") != std::string::npos);
        CHECK(adapter.Snapshot().Get("offers").AsObject().empty());
        CHECK(adapter.Ledger().Get("transitional_reserved_mb").AsNumber() == 0.0);
    }
}

void TestProfiles() {
    BeginTest("ProfilesAndHonesty");
    {
        auto names = sar::ProfileNames();
        CHECK(names.size() == 3);
        for (const auto& n : names) {
            sar::BudgetEnvelope env;
            CHECK(sar::MakeProfile(n, env));
            CHECK(env.target_frame_ms > 0.0);
            CHECK(env.vram_reserve_mb.value > 0.0);
            CHECK(env.physical_caps_read_only);
        }
        sar::BudgetEnvelope bad;
        CHECK(!sar::MakeProfile("unknown", bad));
    }
}

} // namespace

int main() {
    TestLegacyUnderBudgetAndLadder();
    TestActuators();
    TestScheduler();
    TestControllerScenarios();
    TestShadowRecommendationAndSpfContract();
    TestSpfContractV2Adapter();
    TestProfiles();
    std::cout << "{\"suite\":\"sar_core_tests\",\"tests\":" << g_tests
              << ",\"failures\":" << g_failures
              << ",\"result\":\"" << (g_failures == 0 ? "PASS" : "FAIL") << "\"}\n";
    return g_failures == 0 ? 0 : 1;
}
