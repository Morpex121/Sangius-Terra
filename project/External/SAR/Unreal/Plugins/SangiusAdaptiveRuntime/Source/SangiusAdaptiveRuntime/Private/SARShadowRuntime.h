// SAR UE SHADOW runtime (non-UObject, pure C++17 + shared SAR Core).
// Collects versioned provider telemetry, runs the same AdaptiveController in
// recommendation-only mode, keeps bounded rings and exports a JSON report.
// Never applies a recommendation; never writes settings/CVars/physics.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sar/Types.h"
#include "sar/AdaptiveController.h"

struct FSARMetricSample {
    double value = 0.0;
    bool valid = false;
    double age_ms = 0.0;
    std::string unit;
    std::string source;
    std::string scope;
    std::string confidence;
};

struct FSARProviderRawSample {
    bool synthetic = false;
    bool provider_available = false;
    uint64_t capture_frame_id = 0;
    double monotonic_ms = 0.0;
    std::string source = "ue58_shadow_provider";
    std::string provider_version = "SAR-UE-TELEMETRY-1.0";

    FSARMetricSample frame_ms;
    FSARMetricSample game_thread_ms;
    FSARMetricSample render_thread_ms;
    FSARMetricSample rhi_thread_ms;
    FSARMetricSample gpu_frame_ms;
    FSARMetricSample ram_used_physical_mb;
    FSARMetricSample ram_available_mb;
    FSARMetricSample ram_total_mb;
    FSARMetricSample ram_used_virtual_mb;
    FSARMetricSample vram_used_mb;
    FSARMetricSample vram_budget_mb;
    FSARMetricSample vram_nonlocal_used_mb;
    FSARMetricSample vram_nonlocal_budget_mb;
    FSARMetricSample texture_streaming_mb;
    FSARMetricSample texture_nonstreaming_mb;
    FSARMetricSample gpu_dedicated_mb;
    std::string dxgi_adapter;
    uint32_t dxgi_vendor_id = 0;
    uint32_t dxgi_device_id = 0;
    uint32_t dxgi_segment = 0;
    bool dxgi_available = false;
    bool dxgi_adapter_matched = false;
    std::string dxgi_adapter_match = "NO_RHI_METADATA_MATCH";
    double shadow_overhead_us = 0.0;
};

struct FSARShadowRecommendation {
    std::string recommendation_id;
    std::string decision_id;
    double timestamp_ms = 0.0;
    uint64_t capture_frame_id = 0;
    std::string resource;
    std::string cause;
    std::string subsystem;
    int from_level = 0;
    int to_level = 0;
    double estimated_benefit = 0.0;
    std::string benefit_unit;
    std::string reason;
    std::string action_status = "RECOMMENDED_NOT_APPLIED";
    std::string expected_provider;
    double validity_expiry_ms = 0.0;
    uint64_t evidence_window_samples = 0;
    double evidence_p95_frame_ms = 0.0;
    std::string telemetry_status = "FRESH";
    std::vector<std::string> unserved_obligations;
};

class FSARShadowRuntime {
public:
    static constexpr size_t kRawRingCapacity = 256;
    static constexpr size_t kRecommendationRingCapacity = 128;
    static constexpr size_t kOverheadRingCapacity = 256;
    static constexpr size_t kTimingRingCapacity = 8192;

    FSARShadowRuntime();

    void Initialize(const std::string& profile_name);
    void Shutdown();
    void Reset();

    // Full shadow sample: provider raw record + mapped Core snapshot.
    void Process(const sar::ResourceSnapshot& snapshot, const FSARProviderRawSample& raw);
    // Off-mode timing-only frame sample (no provider/controller).
    void RecordFrameOnly(double frame_ms);
    void NoteOverhead(double us) { PushOverhead(us); }
    void BeginMeasurementWindow();
    const FSARProviderRawSample& LastRaw() const { return last_raw_; }
    const sar::ControllerStats& Stats() const;
    const std::vector<FSARShadowRecommendation>& Recommendations() const { return recommendations_; }
    size_t RecommendationCount() const { return rec_count_; }
    const std::vector<sar::Decision>& Decisions() const;

    std::string BuildReportJson(bool shadow_enabled, const std::string& settings_initial_json,
                                const std::string& settings_final_json, double measurement_elapsed_ms,
                                double total_elapsed_ms) const;

private:
    void PushRaw(const FSARProviderRawSample& raw);
    void PushRecommendation(const FSARShadowRecommendation& rec);
    void PushOverhead(double us);
    void PushTiming(double frame_ms);
    double Quantile(const std::vector<double>& v, double q) const;
    void RecordDecisionFields(const sar::Decision& d, uint64_t frame_id);

    sar::BudgetEnvelope env_;
    std::string profile_name_ = "terralab_33ms";
    std::unique_ptr<sar::AdaptiveController> controller_;
    size_t decisions_seen_ = 0;
    uint64_t sequence_ = 0;
    double start_ms_ = -1.0;

    std::vector<FSARProviderRawSample> raw_ring_;
    size_t raw_next_ = 0;
    std::vector<FSARShadowRecommendation> recommendations_;
    size_t rec_next_ = 0;
    size_t rec_count_ = 0;
    std::vector<double> overhead_ring_;
    size_t overhead_next_ = 0;
    std::vector<double> timing_ring_;
    size_t timing_next_ = 0;
    size_t timing_count_ = 0;

    uint64_t total_samples_ = 0;
    uint64_t total_frames_ = 0;
    uint64_t total_recommendations_ = 0;
    uint64_t raw_overwritten_ = 0;
    uint64_t rec_overwritten_ = 0;
    uint64_t timing_overwritten_ = 0;
    uint64_t measurement_samples_ = 0;
    uint64_t measurement_frames_ = 0;
    double measurement_frame_max_ms_ = 0.0;
    double measurement_frame_sum_ms_ = 0.0;
    double total_frame_max_ms_ = 0.0;
    double total_frame_sum_ms_ = 0.0;
    uint64_t invalid_frame_samples_ = 0;
    uint64_t stale_samples_ = 0;
    uint64_t reordered_samples_ = 0;
    uint64_t duplicate_seq_samples_ = 0;
    double last_decision_ms_ = 0.0;
    double last_recommendation_ms_ = 0.0;
    uint64_t valid_counts_[16] = {0};
    FSARProviderRawSample last_raw_;
};
