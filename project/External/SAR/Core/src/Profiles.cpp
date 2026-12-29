#include "sar/Profiles.h"

namespace sar {

std::vector<std::string> ProfileNames() {
    return {"terralab_33ms", "standalone_60fps", "standalone_33ms"};
}

bool MakeProfile(const std::string& name, BudgetEnvelope& out) {
    BudgetEnvelope e;
    if (name == "terralab_33ms") {
        e.profile_name = name;
        e.device_profile = "rtx3060_laptop_6gb";
        e.target_frame_ms = 33.3;
        e.calm_ratio = 0.80;
        e.cpu_game_soft_ms = Metric::Known(8.0);
        e.cpu_workers_soft_ms = Metric::Known(8.0);
        e.render_soft_ms = Metric::Known(6.0);
        e.gpu_soft_ms = Metric::Known(12.0);
        e.vram_hard_mb = Metric::Known(6144.0);
        e.vram_reserve_mb = Metric::Known(320.0);
        e.io_soft_ms = Metric::Known(4.0);
        // Historical TerraLab caps preserved as read-only indicators.
        out = e;
        return true;
    }
    if (name == "standalone_60fps") {
        // Additional standalone 60 FPS profile; NOT a new mandatory game acceptance.
        e.profile_name = name;
        e.device_profile = "standalone_reference_16ms";
        e.target_frame_ms = 16.67;
        e.calm_ratio = 0.85;
        e.cpu_game_soft_ms = Metric::Known(4.0);
        e.cpu_workers_soft_ms = Metric::Known(4.0);
        e.render_soft_ms = Metric::Known(3.0);
        e.gpu_soft_ms = Metric::Known(6.0);
        e.cpu_game_hard_ms = 12.0;
        e.cpu_workers_hard_ms = 12.0;
        e.render_hard_ms = 8.0;
        e.gpu_hard_ms = 14.0;
        e.io_soft_ms = Metric::Known(2.0);
        e.vram_hard_mb = Metric::Known(6144.0);
        e.vram_reserve_mb = Metric::Known(384.0);
        e.calm_hold_ms = 6000.0;
        e.min_transition_interval_ms = 2000.0;
        out = e;
        return true;
    }
    if (name == "standalone_33ms") {
        // Same envelope numbers as terralab_33ms but clearly labelled standalone;
        // does not raise or replace original caps.
        if (!MakeProfile("terralab_33ms", e)) { return false; }
        e.profile_name = name;
        out = e;
        return true;
    }
    return false;
}

} // namespace sar
