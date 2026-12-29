// SAR UE 5.8 real telemetry provider: stable native UE APIs first; no synchronous
// GPU readback, no full-world census, no unbounded buffers, no resource ownership.
#pragma once

#include <memory>

#include "SARShadowRuntime.h"

class FSARTelemetryProvider {
public:
    FSARTelemetryProvider();
    ~FSARTelemetryProvider();

    // Captures one bounded sample. Missing/unavailable metrics are marked valid=false
    // (UNKNOWN), never coerced to zero or synthetic values.
    bool Sample(double monotonic_ms, double wall_delta_ms, uint64_t frame_id, uint64_t sequence,
                FSARProviderRawSample& out_raw, sar::ResourceSnapshot& out_snapshot);

private:
    struct FImpl;
    std::unique_ptr<FImpl> Impl;
};
