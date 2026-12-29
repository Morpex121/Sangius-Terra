#include "SARShadowRuntime.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "sar/Json.h"
#include "sar/Profiles.h"

namespace {
std::string ExpectedProviderFor(const std::string& subsystem) {
    if (subsystem == "cpu_work_quota") { return "ue_cpu_work_quota_provider_future"; }
    if (subsystem == "cpu_worker_quota") { return "ue_cpu_worker_quota_provider_future"; }
    if (subsystem == "gpu_decor_quality") { return "ue_visual_decor_quality_provider_future"; }
    if (subsystem == "vram_streaming") { return "ue_vram_streaming_provider_future"; }
    if (subsystem == "vfx_admission") { return "ue_vfx_admission_provider_future"; }
    if (subsystem == "ram_streaming") { return "ram_provider_unavailable"; }
    if (subsystem == "io_throttle") { return "io_provider_unavailable"; }
    return "provider_unavailable";
}

void MetricJson(std::ostringstream& os, const char* name, const FSARMetricSample& m,
                uint64_t valid_count, uint64_t total) {
    os << "{\"metric\":" << sar::JStr(name)
       << ",\"unit\":" << sar::JStr(m.unit)
       << ",\"source\":" << sar::JStr(m.source.empty() ? "UNAVAILABLE" : m.source)
       << ",\"scope\":" << sar::JStr(m.scope)
       << ",\"valid\":" << sar::JBool(m.valid)
       << ",\"value\":" << (m.valid ? sar::JNum(m.value, 4) : "null")
       << ",\"age_ms\":" << sar::JNum(m.age_ms, 3)
       << ",\"confidence\":" << sar::JStr(m.confidence.empty() ? "UNKNOWN" : m.confidence)
       << ",\"valid_ratio\":" << sar::JNum(total > 0 ? static_cast<double>(valid_count) / static_cast<double>(total) : 0.0, 4)
       << "}";
}
} // namespace

FSARShadowRuntime::FSARShadowRuntime() {
    raw_ring_.resize(kRawRingCapacity);
    recommendations_.resize(kRecommendationRingCapacity);
    overhead_ring_.resize(kOverheadRingCapacity);
    timing_ring_.resize(kTimingRingCapacity);
    Initialize("terralab_33ms");
}

void FSARShadowRuntime::Initialize(const std::string& profile_name) {
    profile_name_ = profile_name;
    if (!sar::MakeProfile(profile_name, env_)) {
        sar::MakeProfile("terralab_33ms", env_);
        profile_name_ = "terralab_33ms";
    }
    controller_ = std::make_unique<sar::AdaptiveController>(env_, nullptr);
    controller_->SetRecommendationOnly(true); // explicit SHADOW default, fail-closed provider separately
    decisions_seen_ = 0;
    sequence_ = 0;
    start_ms_ = -1.0;
    raw_next_ = rec_next_ = overhead_next_ = timing_next_ = 0;
    rec_count_ = 0;
    timing_count_ = 0;
    total_samples_ = total_frames_ = total_recommendations_ = 0;
    raw_overwritten_ = rec_overwritten_ = timing_overwritten_ = 0;
    measurement_samples_ = measurement_frames_ = 0;
    measurement_frame_max_ms_ = measurement_frame_sum_ms_ = 0.0;
    total_frame_max_ms_ = total_frame_sum_ms_ = 0.0;
    invalid_frame_samples_ = stale_samples_ = reordered_samples_ = duplicate_seq_samples_ = 0;
    last_decision_ms_ = last_recommendation_ms_ = 0.0;
    for (int i = 0; i < 16; ++i) { valid_counts_[i] = 0; }
    last_raw_ = FSARProviderRawSample();
}

void FSARShadowRuntime::Shutdown() {
    controller_.reset();
}

void FSARShadowRuntime::Reset() {
    Initialize(profile_name_);
}

const sar::ControllerStats& FSARShadowRuntime::Stats() const {
    static sar::ControllerStats empty;
    return controller_ ? controller_->Stats() : empty;
}

const std::vector<sar::Decision>& FSARShadowRuntime::Decisions() const {
    static std::vector<sar::Decision> empty;
    return controller_ ? controller_->Decisions() : empty;
}

void FSARShadowRuntime::PushRaw(const FSARProviderRawSample& raw) {
    if (raw_ring_.size() < kRawRingCapacity) { raw_ring_.resize(kRawRingCapacity); }
    if (total_samples_ > kRawRingCapacity) { ++raw_overwritten_; }
    raw_ring_[raw_next_] = raw;
    raw_next_ = (raw_next_ + 1) % kRawRingCapacity;
}

void FSARShadowRuntime::PushRecommendation(const FSARShadowRecommendation& rec) {
    if (rec_count_ >= kRecommendationRingCapacity) { ++rec_overwritten_; }
    else { ++rec_count_; }
    recommendations_[rec_next_] = rec;
    rec_next_ = (rec_next_ + 1) % kRecommendationRingCapacity;
}

void FSARShadowRuntime::PushOverhead(double us) {
    overhead_ring_[overhead_next_] = us;
    overhead_next_ = (overhead_next_ + 1) % kOverheadRingCapacity;
}

void FSARShadowRuntime::PushTiming(double frame_ms) {
    timing_ring_[timing_next_] = frame_ms;
    timing_next_ = (timing_next_ + 1) % kTimingRingCapacity;
    if (timing_count_ < kTimingRingCapacity) { ++timing_count_; }
    else { ++timing_overwritten_; }
}

void FSARShadowRuntime::BeginMeasurementWindow() {
    timing_next_ = 0;
    timing_count_ = 0;
    timing_overwritten_ = 0;
    measurement_samples_ = 0;
    measurement_frames_ = 0;
    measurement_frame_max_ms_ = 0.0;
    measurement_frame_sum_ms_ = 0.0;
}

double FSARShadowRuntime::Quantile(const std::vector<double>& v, double q) const {
    const size_t n = std::min(timing_count_, v.size());
    if (n == 0) { return 0.0; }
    std::vector<double> copy(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n));
    std::sort(copy.begin(), copy.end());
    int idx = static_cast<int>(std::ceil(q * static_cast<double>(n))) - 1;
    if (idx < 0) { idx = 0; }
    if (idx >= static_cast<int>(n)) { idx = static_cast<int>(n) - 1; }
    return copy[static_cast<size_t>(idx)];
}

void FSARShadowRuntime::RecordDecisionFields(const sar::Decision& d, uint64_t frame_id) {
    FSARShadowRecommendation rec;
    rec.recommendation_id = d.decision_id;
    rec.decision_id = d.decision_id;
    rec.timestamp_ms = d.timestamp_ms;
    rec.capture_frame_id = frame_id;
    rec.resource = sar::ResourceName(d.resource);
    rec.cause = d.cause;
    rec.subsystem = d.subsystem;
    rec.from_level = d.from_level;
    rec.to_level = d.to_level;
    rec.estimated_benefit = d.projected_impact;
    rec.benefit_unit = d.impact_unit;
    rec.reason = d.reason;
    if (d.status == sar::DecisionStatus::RecommendedNotApplied) {
        rec.action_status = "RECOMMENDED_NOT_APPLIED";
    } else if (d.status == sar::DecisionStatus::RefusedOrUnresolved) {
        rec.action_status = "UNRESOLVED";
    } else if (d.status == sar::DecisionStatus::Applied || d.status == sar::DecisionStatus::Pending ||
               d.status == sar::DecisionStatus::Issued) {
        // SHADOW must never emit real action statuses; label honestly as invalid shadow status.
        rec.action_status = "INVALID_SHADOW_STATUS_NOT_APPLIED";
    } else {
        rec.action_status = "HOLD";
    }
    rec.expected_provider = ExpectedProviderFor(d.subsystem);
    rec.validity_expiry_ms = d.timestamp_ms + 2000.0;
    rec.evidence_window_samples = controller_ ? controller_->Stats().snapshots_accepted : 0;
    rec.evidence_p95_frame_ms = controller_ ? controller_->Stats().last_p95_frame_ms : 0.0;
    rec.telemetry_status = d.telemetry_status;
    rec.unserved_obligations = d.unserved_obligations;
    PushRecommendation(rec);
    ++total_recommendations_;
    last_recommendation_ms_ = d.timestamp_ms;
}

void FSARShadowRuntime::Process(const sar::ResourceSnapshot& snapshot, const FSARProviderRawSample& raw) {
    if (!controller_) { return; }
    ++total_samples_;
    ++measurement_samples_;
    if (start_ms_ < 0.0) { start_ms_ = snapshot.timestamp_ms; }
    PushRaw(raw);
    last_raw_ = raw;
    const FSARMetricSample* metrics[16] = {
        &raw.frame_ms, &raw.game_thread_ms, &raw.render_thread_ms, &raw.rhi_thread_ms,
        &raw.gpu_frame_ms, &raw.ram_used_physical_mb, &raw.ram_available_mb, &raw.ram_total_mb,
        &raw.ram_used_virtual_mb, &raw.vram_used_mb, &raw.vram_budget_mb,
        &raw.vram_nonlocal_used_mb, &raw.vram_nonlocal_budget_mb, &raw.texture_streaming_mb,
        &raw.texture_nonstreaming_mb, &raw.gpu_dedicated_mb};
    for (int i = 0; i < 16; ++i) { if (metrics[i]->valid) { ++valid_counts_[i]; } }
    const size_t before_decisions = controller_->Decisions().size();
    const double t0 = raw.monotonic_ms;
    (void)t0;
    controller_->Observe(snapshot);
    const size_t after_decisions = controller_->Decisions().size();
    for (size_t i = before_decisions; i < after_decisions; ++i) {
        RecordDecisionFields(controller_->Decisions()[i], raw.capture_frame_id);
    }
    decisions_seen_ = after_decisions;
    if (snapshot.frame_ms.IsValid()) {
        const double frame = snapshot.frame_ms.value;
        ++total_frames_;
        ++measurement_frames_;
        total_frame_sum_ms_ += frame;
        measurement_frame_sum_ms_ += frame;
        total_frame_max_ms_ = std::max(total_frame_max_ms_, frame);
        measurement_frame_max_ms_ = std::max(measurement_frame_max_ms_, frame);
        PushTiming(frame);
    } else {
        ++invalid_frame_samples_;
    }
    if (!std::isfinite(snapshot.telemetry_age_ms) || snapshot.telemetry_age_ms > env_.max_telemetry_age_ms) {
        ++stale_samples_;
    }
    const auto& st = controller_->Stats();
    reordered_samples_ = st.snapshots_rejected_reordered;
    duplicate_seq_samples_ = st.snapshots_rejected_duplicate_seq;
}

void FSARShadowRuntime::RecordFrameOnly(double frame_ms) {
    if (!(frame_ms >= 0.0) || !std::isfinite(frame_ms)) { ++invalid_frame_samples_; return; }
    ++total_samples_;
    ++measurement_samples_;
    ++total_frames_;
    ++measurement_frames_;
    total_frame_sum_ms_ += frame_ms;
    measurement_frame_sum_ms_ += frame_ms;
    total_frame_max_ms_ = std::max(total_frame_max_ms_, frame_ms);
    measurement_frame_max_ms_ = std::max(measurement_frame_max_ms_, frame_ms);
    PushTiming(frame_ms);
}

std::string FSARShadowRuntime::BuildReportJson(bool shadow_enabled, const std::string& settings_initial_json,
                                               const std::string& settings_final_json,
                                               double measurement_elapsed_ms, double total_elapsed_ms) const {
    std::ostringstream os;
    os << "{\n";
    os << "  \"schema_version\":\"SAR-UE-SHADOW-REPORT-1\",\n";
    os << "  \"telemetry_schema_version\":\"" << last_raw_.provider_version << "\",\n";
    os << "  \"sar_version\":\"0.1.0\",\n";
    os << "  \"profile\":" << sar::JStr(profile_name_) << ",\n";
    os << "  \"shadow_mode\":" << sar::JBool(shadow_enabled) << ",\n";
    os << "  \"actuator_writes_enabled\":false,\n";
    os << "  \"real_settings_written\":false,\n";
    os << "  \"real_visual_or_physics_mutation\":false,\n";
    os << "  \"provider\":{\"name\":" << sar::JStr(last_raw_.source)
       << ",\"version\":" << sar::JStr(last_raw_.provider_version)
       << ",\"synthetic\":" << sar::JBool(last_raw_.synthetic)
       << ",\"available\":" << sar::JBool(last_raw_.provider_available)
       << ",\"dxgi_available\":" << sar::JBool(last_raw_.dxgi_available)
       << ",\"dxgi_adapter_matched\":" << sar::JBool(last_raw_.dxgi_adapter_matched)
       << ",\"dxgi_adapter_match\":" << sar::JStr(last_raw_.dxgi_adapter_match)
       << ",\"dxgi_adapter\":" << sar::JStr(last_raw_.dxgi_adapter)
       << ",\"dxgi_vendor_id\":" << last_raw_.dxgi_vendor_id
       << ",\"dxgi_device_id\":" << last_raw_.dxgi_device_id
       << ",\"dxgi_segment\":" << last_raw_.dxgi_segment
       << "},\n";
    os << "  \"provider_table\":[\n    ";
    const FSARMetricSample* metrics[16] = {
        &last_raw_.frame_ms, &last_raw_.game_thread_ms, &last_raw_.render_thread_ms, &last_raw_.rhi_thread_ms,
        &last_raw_.gpu_frame_ms, &last_raw_.ram_used_physical_mb, &last_raw_.ram_available_mb,
        &last_raw_.ram_total_mb, &last_raw_.ram_used_virtual_mb, &last_raw_.vram_used_mb,
        &last_raw_.vram_budget_mb, &last_raw_.vram_nonlocal_used_mb, &last_raw_.vram_nonlocal_budget_mb,
        &last_raw_.texture_streaming_mb, &last_raw_.texture_nonstreaming_mb, &last_raw_.gpu_dedicated_mb};
    const char* names[16] = {"frame_ms", "game_thread_ms", "render_thread_ms", "rhi_thread_ms",
                             "gpu_frame_ms", "ram_used_physical_mb", "ram_available_mb", "ram_total_mb",
                             "ram_used_virtual_mb", "vram_used_mb", "vram_budget_mb",
                             "vram_nonlocal_used_mb", "vram_nonlocal_budget_mb", "texture_streaming_mb",
                             "texture_nonstreaming_mb", "gpu_dedicated_mb"};
    for (int i = 0; i < 16; ++i) {
        if (i) { os << ",\n    "; }
        MetricJson(os, names[i], *metrics[i], valid_counts_[i], total_samples_);
    }
    os << "\n  ],\n";
    os << "  \"samples\":{\"total\":" << total_samples_
       << ",\"measurement_samples\":" << measurement_samples_
       << ",\"raw_ring_capacity\":" << kRawRingCapacity
       << ",\"raw_ring_overwritten\":" << raw_overwritten_
       << ",\"invalid_frame_samples\":" << invalid_frame_samples_
       << ",\"stale_samples\":" << stale_samples_
       << ",\"reordered_rejected\":" << reordered_samples_
       << ",\"duplicate_seq_rejected\":" << duplicate_seq_samples_ << "},\n";
    os << "  \"frame_timing\":{\"measurement_elapsed_ms\":" << sar::JNum(measurement_elapsed_ms, 3)
       << ",\"total_elapsed_ms\":" << sar::JNum(total_elapsed_ms, 3)
       << ",\"frame_samples\":" << measurement_frames_
       << ",\"timing_ring_capacity\":" << kTimingRingCapacity
       << ",\"timing_overwritten\":" << timing_overwritten_
       << ",\"p50_ms\":" << sar::JNum(Quantile(timing_ring_, 0.50), 4)
       << ",\"p95_ms\":" << sar::JNum(Quantile(timing_ring_, 0.95), 4)
       << ",\"p99_ms\":" << sar::JNum(Quantile(timing_ring_, 0.99), 4)
       << ",\"max_ms\":" << sar::JNum(measurement_frame_max_ms_, 4)
       << ",\"mean_ms\":" << sar::JNum(measurement_frames_ ? measurement_frame_sum_ms_ / static_cast<double>(measurement_frames_) : 0.0, 4)
       << ",\"missing_frame_ratio\":" << sar::JNum(measurement_samples_ ? static_cast<double>(invalid_frame_samples_) / static_cast<double>(measurement_samples_) : 0.0, 4)
       << "},\n";
    const double overhead_avg = [&]() {
        double sum = 0.0; size_t n = 0;
        for (size_t i = 0; i < overhead_ring_.size(); ++i) {
            if (i < total_samples_ || total_samples_ >= overhead_ring_.size()) { sum += overhead_ring_[i]; ++n; }
        }
        return n ? sum / static_cast<double>(n) : 0.0;
    }();
    os << "  \"shadow_overhead\":{\"ring_capacity\":" << kOverheadRingCapacity
       << ",\"avg_us\":" << sar::JNum(overhead_avg, 4)
       << ",\"note\":\"avg includes provider Sampling + controller Observe per tick; synthetic/real overhead is NOT game FPS\"},\n";
    const auto& st = Stats();
    os << "  \"controller\":{\"recommendation_only\":" << sar::JBool(controller_ ? controller_->IsRecommendationOnly() : false)
       << ",\"decisions\":" << st.decisions
       << ",\"recommendations\":" << st.recommendations
       << ",\"applied_acks\":" << st.applied_acks
       << ",\"pending_acks\":" << st.pending_acks
       << ",\"upgrades\":" << st.upgrades
       << ",\"downgrades\":" << st.downgrades
       << ",\"unresolved_events\":" << st.unresolved_events
       << ",\"snapshots_accepted\":" << st.snapshots_accepted
       << ",\"invalid_metric_count\":" << st.invalid_metric_count
       << ",\"physical_pressure_observations\":" << st.physical_pressure_observations
       << ",\"physical_caps_modified\":" << sar::JBool(st.physical_caps_modified)
       << ",\"last_p95_frame_ms\":" << sar::JNum(st.last_p95_frame_ms, 4)
       << ",\"last_p95_cpu_game_ms\":" << sar::JNum(st.last_p95_cpu_game_ms, 4)
       << ",\"last_p95_gpu_ms\":" << sar::JNum(st.last_p95_gpu_ms, 4)
       << "},\n";
    os << "  \"recommended_levels\":[";
    if (controller_) {
        const auto& subs = controller_->Subsystems();
        for (size_t i = 0; i < subs.size(); ++i) {
            if (i) { os << ","; }
            os << "{\"action_id\":" << sar::JStr(subs[i].action_id)
               << ",\"recommended_level\":" << subs[i].level
               << ",\"min\":" << subs[i].min_level
               << ",\"max\":" << subs[i].max_level
               << ",\"applied_by_shadow\":false}";
        }
    }
    os << "],\n";
    os << "  \"recommendations\":{\"total\":" << total_recommendations_
       << ",\"ring_capacity\":" << kRecommendationRingCapacity
       << ",\"ring_overwritten\":" << rec_overwritten_
       << ",\"real_actions_applied\":0,\"items\":[\n";
    const size_t rec_count = rec_count_;
    for (size_t k = 0; k < rec_count; ++k) {
        const size_t idx = (rec_next_ + kRecommendationRingCapacity - rec_count + k) % kRecommendationRingCapacity;
        const auto& rec = recommendations_[idx];
        if (k) { os << ",\n"; }
        os << "    {\"recommendation_id\":" << sar::JStr(rec.recommendation_id)
           << ",\"timestamp_ms\":" << sar::JNum(rec.timestamp_ms, 3)
           << ",\"capture_frame_id\":" << rec.capture_frame_id
           << ",\"resource\":" << sar::JStr(rec.resource)
           << ",\"cause\":" << sar::JStr(rec.cause)
           << ",\"subsystem\":" << sar::JStr(rec.subsystem)
           << ",\"from_level\":" << rec.from_level
           << ",\"to_level\":" << rec.to_level
           << ",\"estimated_benefit\":" << sar::JNum(rec.estimated_benefit, 4)
           << ",\"benefit_unit\":" << sar::JStr(rec.benefit_unit)
           << ",\"reason\":" << sar::JStr(rec.reason)
           << ",\"action_status\":" << sar::JStr(rec.action_status)
           << ",\"expected_provider\":" << sar::JStr(rec.expected_provider)
           << ",\"validity_expiry_ms\":" << sar::JNum(rec.validity_expiry_ms, 3)
           << ",\"evidence_window_samples\":" << rec.evidence_window_samples
           << ",\"evidence_p95_frame_ms\":" << sar::JNum(rec.evidence_p95_frame_ms, 4)
           << ",\"telemetry_status\":" << sar::JStr(rec.telemetry_status)
           << ",\"unserved_obligations\":[";
        for (size_t j = 0; j < rec.unserved_obligations.size(); ++j) {
            if (j) { os << ","; }
            os << sar::JStr(rec.unserved_obligations[j]);
        }
        os << "]}";
    }
    os << "\n  ]},\n";
    os << "  \"settings_probe\":{\"initial\":" << (settings_initial_json.empty() ? "{}" : settings_initial_json)
       << ",\"final\":" << (settings_final_json.empty() ? "{}" : settings_final_json) << "},\n";
    os << "  \"no_actuator_changes_proof\":\"Core compiled in recommendation-only mode; no registry/actuator attached; no CVar/GameUserSettings/Scalability/physics APIs are called by the shadow runtime; settings_probe captures read-only CVar strings before/after.\",\n";
    os << "  \"honesty\":\"SHADOW recommendation telemetry only; NOT a runtime actuator; no performance improvement is claimed from these numbers alone.\"\n";
    os << "}\n";
    return os.str();
}
