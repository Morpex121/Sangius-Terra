#pragma once

#include "sar/AdaptiveController.h"
#include "sar/LegacyGovernor.h"

#include <string>
#include <vector>

namespace sar {

struct TraceLoadResult {
    bool ok = false;
    std::string error;
    std::vector<ResourceSnapshot> rows;
    size_t invalid_rows = 0;
};

TraceLoadResult LoadTraceCsv(const std::string& path);

struct BaselineTransition {
    double t_ms = 0.0;
    int from_level = 0;
    int to_level = 0;
};

struct SimulationResult {
    bool ok = false;
    std::string error;
    std::string profile_name;
    std::string trace_name;
    std::string scenario_label;
    size_t frame_count = 0;
    ControllerStats stats;
    LegacyStats baseline;
    std::vector<Decision> decisions;
    std::vector<Acknowledgement> acks;
    std::vector<SubsystemState> final_subs;
    std::vector<TelemetryEvent> telemetry_events;
    std::vector<ActuatorInfo> actuators;
    std::vector<BaselineTransition> baseline_transitions;
    uint64_t decision_hash = 0;
    uint64_t final_state_hash = 0;
    uint64_t baseline_level_hash = 0;
    uint64_t baseline_policy_hash = 0;
    double baseline_oscillation_transitions_per_s = 0.0;
    int sar_transitions = 0;
    int sar_oscillation_transitions = 0;
};

SimulationResult RunTraceSimulation(const std::string& profile_name,
                                    const std::string& trace_path,
                                    const std::string& scenario_label,
                                    bool register_default_actuators = true);

std::string SimulationResultToJson(const SimulationResult& r);
std::string DescribeJson();
std::string ProfilesJson();

} // namespace sar
