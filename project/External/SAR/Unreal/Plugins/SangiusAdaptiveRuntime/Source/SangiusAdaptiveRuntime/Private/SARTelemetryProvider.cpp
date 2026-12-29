#include "SARTelemetryProvider.h"

#include <cctype>
#include <cmath>
#include <string>

#include "Containers/StringConv.h"
#include "CoreGlobals.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "DynamicRHI.h"
#include "RHIStats.h"
#include "RHIGlobals.h"
#include "RenderTimer.h"

#include "Windows/AllowWindowsPlatformTypes.h"
#include <dxgi1_4.h>
#include "Windows/HideWindowsPlatformTypes.h"

namespace {
constexpr double kSlowMetricIntervalMs = 250.0;   // DXGI/texture stats sampled at <=4 Hz
constexpr double kSlowMetricMaxAgeMs = 2000.0;    // older slow metrics are UNKNOWN in snapshot
constexpr double kRamMetricIntervalMs = 500.0;    // FPlatformMemory::GetStats is documented slow; <=2 Hz
constexpr double kRamMetricMaxAgeMs = 2000.0;     // older RAM metrics are UNKNOWN in snapshot

void SetMetric(FSARMetricSample& m, double value, bool valid, const char* unit, const char* source,
               const char* scope, const char* confidence, double age_ms = 0.0) {
    m.value = value;
    m.valid = valid;
    m.age_ms = age_ms;
    m.unit = unit;
    m.source = source;
    m.scope = scope;
    m.confidence = confidence;
}
} // namespace

struct FSARTelemetryProvider::FImpl {
    IDXGIFactory1* Factory = nullptr;
    IDXGIAdapter3* Adapter3 = nullptr;
    DXGI_ADAPTER_DESC1 AdapterDesc{};
    std::string AdapterName;
    bool bDxgiInitialized = false;
    bool bDxgiAvailable = false;
    double LastDxgiQueryMs = -1e18;
    double DxgiLocalUsedMb = 0.0;
    double DxgiLocalBudgetMb = 0.0;
    double DxgiNonLocalUsedMb = 0.0;
    double DxgiNonLocalBudgetMb = 0.0;
    double DxgiAgeMs = 0.0;

    bool bTextureStatsValid = false;
    double TextureStreamingMb = 0.0;
    double TextureNonStreamingMb = 0.0;
    double GpuDedicatedMb = 0.0;
    double LastTextureQueryMs = -1e18;
    double TextureAgeMs = 0.0;

    uint32 LastGpuCycles = 0;
    double LastGpuChangeMs = -1.0;
    double GpuAgeMs = 0.0;

    bool bRamValid = false;
    double RamUsedPhysicalMb = 0.0;
    double RamAvailableMb = 0.0;
    double RamTotalMb = 0.0;
    double RamUsedVirtualMb = 0.0;
    double LastRamQueryMs = -1e18;
    double RamAgeMs = 0.0;

    bool bAdapterMatchResolved = false;
    bool bAdapterMatchOkay = false;
    std::string AdapterMatchNote = "UNRESOLVED_RHI_ADAPTER_METADATA";

    FImpl() { InitDxgi(); }
    ~FImpl() {
        if (Adapter3) { Adapter3->Release(); Adapter3 = nullptr; }
        if (Factory) { Factory->Release(); Factory = nullptr; }
    }

    void InitDxgi() {
        bDxgiInitialized = true;
        HRESULT hr = CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&Factory));
        if (FAILED(hr) || !Factory) { bDxgiAvailable = false; return; }
        IDXGIAdapter1* BestAdapter = nullptr;
        SIZE_T BestDedicated = 0;
        for (UINT i = 0; ; ++i) {
            IDXGIAdapter1* Adapter = nullptr;
            if (Factory->EnumAdapters1(i, &Adapter) == DXGI_ERROR_NOT_FOUND) { break; }
            if (!Adapter) { break; }
            DXGI_ADAPTER_DESC1 Desc{};
            if (SUCCEEDED(Adapter->GetDesc1(&Desc))) {
                if (BestAdapter == nullptr || Desc.DedicatedVideoMemory > BestDedicated) {
                    if (BestAdapter) { BestAdapter->Release(); }
                    BestAdapter = Adapter;
                    BestDedicated = Desc.DedicatedVideoMemory;
                    AdapterDesc = Desc;
                    continue;
                }
            }
            Adapter->Release();
        }
        if (!BestAdapter) { bDxgiAvailable = false; return; }
        HRESULT qi = BestAdapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&Adapter3));
        BestAdapter->Release();
        if (FAILED(qi) || !Adapter3) { Adapter3 = nullptr; bDxgiAvailable = false; return; }
        char NameBuf[256] = {0};
        int pos = 0;
        for (int i = 0; i < 128 && AdapterDesc.Description[i] != 0 && pos < 250; ++i) {
            const wchar_t c = AdapterDesc.Description[i];
            NameBuf[pos++] = (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
        }
        AdapterName = NameBuf;
        bDxgiAvailable = true;
    }

    void TryResolveAdapterMatch() {
        if (bAdapterMatchResolved) { return; }
        if (!bDxgiAvailable || !Adapter3) {
            bAdapterMatchResolved = true;
            bAdapterMatchOkay = false;
            AdapterMatchNote = "DXGI_UNAVAILABLE_OR_NULLRHI";
            return;
        }
        // RHI public GpuInfo has no LUID. Match with multiple identifiers (vendor/device/name/dedicated)
        // and only accept a UNIQUE match; otherwise keep DXGI VRAM UNKNOWN (never guess wrong adapter).
        const FRHIGlobals::FGpuInfo& Rhi = GRHIGlobals.GpuInfo;
        if (Rhi.VendorId == 0 && Rhi.DeviceId == 0) {
            AdapterMatchNote = "UNRESOLVED_RHI_GPUINFO_EMPTY_MAYBE_NULLRHI";
            return; // retry later if RHI not initialized yet
        }
        bAdapterMatchResolved = true;
        const bool bVendorDevice = (Rhi.VendorId == AdapterDesc.VendorId && Rhi.DeviceId == AdapterDesc.DeviceId);
        const bool bDedicated = (Rhi.DedicatedVideoMemory == 0 ||
                                 static_cast<uint64>(Rhi.DedicatedVideoMemory) == static_cast<uint64>(AdapterDesc.DedicatedVideoMemory));
        bool bName = true;
        if (!Rhi.AdapterName.IsEmpty()) {
            const std::string RhiName(TCHAR_TO_UTF8(*Rhi.AdapterName));
            // ASCII-filtered DXGI name vs RHI name: conservative prefix/case-insensitive comparison.
            std::string A = AdapterName;
            std::string B = RhiName;
            for (char& c : A) { c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
            for (char& c : B) { c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
            bName = !A.empty() && !B.empty() && (A.find(B) != std::string::npos || B.find(A) != std::string::npos);
        }
        // Dedicated/name match is "other proven identifier" only when unique and RHI metadata present.
        bAdapterMatchOkay = bVendorDevice && bDedicated && bName;
        if (bAdapterMatchOkay) {
            AdapterMatchNote = "RHI_METADATA_UNIQUE_MATCH_VENDOR_DEVICE_DEDICATED_NAME_NO_LUID";
        } else {
            AdapterMatchNote = "RHI_METADATA_MISMATCH_OR_AMBIGUOUS_DXGI_REPORTED_AS_UNKNOWN";
        }
    }

    void RefreshSlowMetrics(double now_ms) {
        if (bDxgiAvailable && Adapter3) {
            TryResolveAdapterMatch();
        }
        if (bDxgiAvailable && Adapter3 && bAdapterMatchOkay && (now_ms - LastDxgiQueryMs) >= kSlowMetricIntervalMs) {
            DXGI_QUERY_VIDEO_MEMORY_INFO Local{};
            DXGI_QUERY_VIDEO_MEMORY_INFO NonLocal{};
            HRESULT hrL = Adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &Local);
            HRESULT hrN = Adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &NonLocal);
            if (SUCCEEDED(hrL)) {
                DxgiLocalUsedMb = static_cast<double>(Local.CurrentUsage) / (1024.0 * 1024.0);
                DxgiLocalBudgetMb = static_cast<double>(Local.Budget) / (1024.0 * 1024.0);
                LastDxgiQueryMs = now_ms;
                DxgiAgeMs = 0.0;
            }
            if (SUCCEEDED(hrN)) {
                DxgiNonLocalUsedMb = static_cast<double>(NonLocal.CurrentUsage) / (1024.0 * 1024.0);
                DxgiNonLocalBudgetMb = static_cast<double>(NonLocal.Budget) / (1024.0 * 1024.0);
            }
        }
        if (LastDxgiQueryMs > -1e17) { DxgiAgeMs = std::max(0.0, now_ms - LastDxgiQueryMs); }

        if (GDynamicRHI != nullptr && (now_ms - LastTextureQueryMs) >= kSlowMetricIntervalMs) {
            FTextureMemoryStats Stats;
            RHIGetTextureMemoryStats(Stats);
            // Only report hardware/texture stats when the RHI provides meaningful data.
            const bool bHardware = Stats.AreHardwareStatsValid();
            const bool bHasAllocated = (Stats.StreamingMemorySize + Stats.NonStreamingMemorySize) > 0;
            if (bHardware || bHasAllocated) {
                TextureStreamingMb = static_cast<double>(Stats.StreamingMemorySize) / (1024.0 * 1024.0);
                TextureNonStreamingMb = static_cast<double>(Stats.NonStreamingMemorySize) / (1024.0 * 1024.0);
                GpuDedicatedMb = Stats.DedicatedVideoMemory > 0
                    ? static_cast<double>(Stats.DedicatedVideoMemory) / (1024.0 * 1024.0) : 0.0;
                bTextureStatsValid = bHasAllocated || bHardware;
                LastTextureQueryMs = now_ms;
                TextureAgeMs = 0.0;
            } else {
                bTextureStatsValid = false;
            }
        }
        if (LastTextureQueryMs > -1e17) { TextureAgeMs = std::max(0.0, now_ms - LastTextureQueryMs); }

        // FPlatformMemory::GetStats (Windows GlobalMemoryStatusEx + GetProcessMemoryInfo) is documented
        // slow in engine source; throttle and expose age instead of calling every frame.
        if ((now_ms - LastRamQueryMs) >= kRamMetricIntervalMs) {
            const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
            const double ToMb = 1.0 / (1024.0 * 1024.0);
            RamUsedPhysicalMb = static_cast<double>(Mem.UsedPhysical) * ToMb;
            RamAvailableMb = static_cast<double>(Mem.AvailablePhysical) * ToMb;
            RamTotalMb = static_cast<double>(Mem.TotalPhysical) * ToMb;
            RamUsedVirtualMb = static_cast<double>(Mem.UsedVirtual) * ToMb;
            bRamValid = Mem.UsedPhysical > 0;
            LastRamQueryMs = now_ms;
            RamAgeMs = 0.0;
        }
        if (LastRamQueryMs > -1e17) { RamAgeMs = std::max(0.0, now_ms - LastRamQueryMs); }
    }
};

FSARTelemetryProvider::FSARTelemetryProvider() : Impl(std::make_unique<FImpl>()) {}
FSARTelemetryProvider::~FSARTelemetryProvider() = default;

bool FSARTelemetryProvider::Sample(double monotonic_ms, double wall_delta_ms, uint64_t frame_id, uint64_t sequence,
                                   FSARProviderRawSample& raw, sar::ResourceSnapshot& snap) {
    raw = FSARProviderRawSample();
    snap = sar::ResourceSnapshot();
    raw.capture_frame_id = frame_id;
    raw.monotonic_ms = monotonic_ms;
    raw.provider_version = "SAR-UE-TELEMETRY-1.0";
    raw.source = "ue58_shadow_provider";
    raw.synthetic = false;
    raw.provider_available = false;

    snap.timestamp_ms = monotonic_ms;
    snap.sequence = sequence;
    snap.telemetry_age_ms = 0.0;
    snap.source = "ue58_shadow_provider";

    // 1) Real wall-clock frame interval from subsystem Tick (authoritative; engine dt is not used here).
    const bool bFrameValid = std::isfinite(wall_delta_ms) && wall_delta_ms > 0.0 && wall_delta_ms < 60000.0;
    SetMetric(raw.frame_ms, wall_delta_ms, bFrameValid, "ms",
              "FPlatformTime::Seconds real wall interval between ticks", "game-thread tick interval",
              "HIGH", 0.0);
    if (bFrameValid) { snap.frame_ms = sar::Metric::Known(wall_delta_ms); }

    // 2) Native UE cycle counters from RenderTimer.h (raw stat-unit style, last frame; may lag).
    const bool bGameValid = GGameThreadTime > 0;
    const double GameMs = bGameValid ? static_cast<double>(FPlatformTime::ToSeconds(GGameThreadTime)) * 1000.0 : 0.0;
    SetMetric(raw.game_thread_ms, GameMs, bGameValid && std::isfinite(GameMs), "ms",
              "RenderTimer.h GGameThreadTime cycles -> FPlatformTime::ToSeconds", "last presented frame; raw not smoothed",
              "MEDIUM_lagged_frame_scope", 0.0);
    if (bGameValid && std::isfinite(GameMs)) { snap.cpu_game_ms = sar::Metric::Known(GameMs); }

    const bool bRenderValid = GRenderThreadTime > 0;
    const double RenderMs = bRenderValid ? static_cast<double>(FPlatformTime::ToSeconds(GRenderThreadTime)) * 1000.0 : 0.0;
    SetMetric(raw.render_thread_ms, RenderMs, bRenderValid && std::isfinite(RenderMs), "ms",
              "RenderTimer.h GRenderThreadTime cycles -> FPlatformTime::ToSeconds", "last presented frame; raw not smoothed",
              "MEDIUM_lagged_frame_scope", 0.0);
    if (bRenderValid && std::isfinite(RenderMs)) { snap.render_ms = sar::Metric::Known(RenderMs); }

    const bool bRhiValid = GRHIThreadTime > 0;
    const double RhiMs = bRhiValid ? static_cast<double>(FPlatformTime::ToSeconds(GRHIThreadTime)) * 1000.0 : 0.0;
    SetMetric(raw.rhi_thread_ms, RhiMs, bRhiValid && std::isfinite(RhiMs), "ms",
              "RenderTimer.h GRHIThreadTime cycles -> FPlatformTime::ToSeconds", "last frame RHI thread",
              "MEDIUM_lagged_frame_scope", 0.0);

    // 3) GPU frame timing via RHI (cached hardware timing; may be delayed/lagged; never synchronous readback).
    if (GDynamicRHI != nullptr) {
        const uint32 Cycles = RHIGetGPUFrameCycles(0);
        if (Cycles > 0) {
            if (Cycles != Impl->LastGpuCycles) {
                Impl->LastGpuCycles = Cycles;
                Impl->LastGpuChangeMs = monotonic_ms;
            }
            Impl->GpuAgeMs = Impl->LastGpuChangeMs >= 0.0 ? std::max(0.0, monotonic_ms - Impl->LastGpuChangeMs) : 0.0;
        }
        const bool bGpuValid = Cycles > 0;
        const double GpuMs = bGpuValid ? static_cast<double>(FPlatformTime::ToSeconds(Cycles)) * 1000.0 : 0.0;
        SetMetric(raw.gpu_frame_ms, GpuMs, bGpuValid && std::isfinite(GpuMs), "ms",
                  "RHI RHIGetGPUFrameCycles(0) -> FPlatformTime::ToSeconds", "GPU frame timing (may be delayed vs CPU frame)",
                  "LOW_TO_MEDIUM_lagged", bGpuValid ? Impl->GpuAgeMs : 0.0);
        if (bGpuValid && std::isfinite(GpuMs)) { snap.gpu_ms = sar::Metric::Known(GpuMs); }
    } else {
        SetMetric(raw.gpu_frame_ms, 0.0, false, "ms", "RHI unavailable (NullRHI or no GDynamicRHI)",
                  "platform", "UNAVAILABLE", 0.0);
    }

    // 4) RAM process/system memory via throttled FPlatformMemory::GetStats (distinct fields, not conflated).
    Impl->RefreshSlowMetrics(monotonic_ms);
    {
        const bool bRamFresh = Impl->bRamValid && Impl->RamAgeMs <= kRamMetricMaxAgeMs;
        SetMetric(raw.ram_used_physical_mb, Impl->RamUsedPhysicalMb, bRamFresh, "mb",
                  "FPlatformMemory::GetStats().UsedPhysical (throttled <=2 Hz)", "process physical working set (platform stat)",
                  "MEDIUM", Impl->RamAgeMs);
        SetMetric(raw.ram_available_mb, Impl->RamAvailableMb, bRamFresh, "mb",
                  "FPlatformMemory::GetStats().AvailablePhysical (throttled <=2 Hz)", "system available physical", "MEDIUM", Impl->RamAgeMs);
        SetMetric(raw.ram_total_mb, Impl->RamTotalMb, bRamFresh, "mb",
                  "FPlatformMemory::GetStats().TotalPhysical (throttled <=2 Hz)", "system total physical", "HIGH", Impl->RamAgeMs);
        SetMetric(raw.ram_used_virtual_mb, Impl->RamUsedVirtualMb, bRamFresh && Impl->RamUsedVirtualMb > 0.0, "mb",
                  "FPlatformMemory::GetStats().UsedVirtual (throttled <=2 Hz)", "process virtual/commit", "MEDIUM", Impl->RamAgeMs);
        if (bRamFresh) {
            snap.ram_mb = sar::Metric::Known(Impl->RamUsedPhysicalMb);
            // ram_budget_mb intentionally UNKNOWN: system TotalPhysical is not a process budget.
        }
    }

    // 5) Slow metrics: DXGI QueryVideoMemoryInfo (local/nonlocal segment, process scope, dynamic budget)
    //    and RHI texture memory stats (allocated/resident separate from budget/usage).
    //    RefreshSlowMetrics was already called above for RAM; cached DXGI/texture values are reused.
    const bool bDxgiSampleFresh = Impl->bDxgiAvailable && Impl->bAdapterMatchOkay && Impl->LastDxgiQueryMs > -1e17 &&
                                  Impl->DxgiAgeMs <= kSlowMetricMaxAgeMs;
    raw.dxgi_available = bDxgiSampleFresh;
    raw.dxgi_adapter_matched = Impl->bAdapterMatchOkay;
    raw.dxgi_adapter_match = Impl->AdapterMatchNote;
    raw.dxgi_adapter = Impl->AdapterName;
    raw.dxgi_vendor_id = Impl->AdapterDesc.VendorId;
    raw.dxgi_device_id = Impl->AdapterDesc.DeviceId;
    raw.dxgi_segment = 0; // LOCAL segment group
    SetMetric(raw.vram_used_mb, Impl->DxgiLocalUsedMb, bDxgiSampleFresh, "mb",
              "DXGI IDXGIAdapter3::QueryVideoMemoryInfo(0, LOCAL).CurrentUsage", "process VRAM usage (local segment)",
              "HIGH", Impl->DxgiAgeMs);
    SetMetric(raw.vram_budget_mb, Impl->DxgiLocalBudgetMb, bDxgiSampleFresh && Impl->DxgiLocalBudgetMb > 0.0, "mb",
              "DXGI IDXGIAdapter3::QueryVideoMemoryInfo(0, LOCAL).Budget", "process dynamic VRAM budget (local segment)",
              "HIGH", Impl->DxgiAgeMs);
    SetMetric(raw.vram_nonlocal_used_mb, Impl->DxgiNonLocalUsedMb, bDxgiSampleFresh, "mb",
              "DXGI QueryVideoMemoryInfo(0, NON_LOCAL).CurrentUsage", "process VRAM usage (nonlocal segment)",
              "MEDIUM", Impl->DxgiAgeMs);
    SetMetric(raw.vram_nonlocal_budget_mb, Impl->DxgiNonLocalBudgetMb, bDxgiSampleFresh && Impl->DxgiNonLocalBudgetMb > 0.0,
              "mb", "DXGI QueryVideoMemoryInfo(0, NON_LOCAL).Budget", "process dynamic VRAM budget (nonlocal segment)",
              "MEDIUM", Impl->DxgiAgeMs);
    if (bDxgiSampleFresh && Impl->DxgiLocalBudgetMb > 0.0) {
        snap.vram_mb = sar::Metric::Known(Impl->DxgiLocalUsedMb);
        snap.vram_budget_mb = sar::Metric::Known(Impl->DxgiLocalBudgetMb);
    }
    const bool bTexFresh = Impl->bTextureStatsValid && Impl->TextureAgeMs <= kSlowMetricMaxAgeMs;
    SetMetric(raw.texture_streaming_mb, Impl->TextureStreamingMb, bTexFresh, "mb",
              "RHI RHIGetTextureMemoryStats().StreamingMemorySize", "allocated streaming textures (NOT budget/resident)",
              "MEDIUM", Impl->TextureAgeMs);
    SetMetric(raw.texture_nonstreaming_mb, Impl->TextureNonStreamingMb, bTexFresh, "mb",
              "RHI RHIGetTextureMemoryStats().NonStreamingMemorySize", "allocated non-streaming textures (NOT budget/resident)",
              "MEDIUM", Impl->TextureAgeMs);
    SetMetric(raw.gpu_dedicated_mb, Impl->GpuDedicatedMb, bTexFresh && Impl->GpuDedicatedMb > 0.0, "mb",
              "RHI RHIGetTextureMemoryStats().DedicatedVideoMemory", "hardware dedicated VRAM (NOT process usage/budget)",
              "HIGH", Impl->TextureAgeMs);

    // Metrics with no safe provider in this gate remain UNKNOWN (not zero/synthetic):
    // cpu_workers_ms, io_ms, grains, grain_cap, vfx_active, vfx_cap, bodies, body_cap,
    // queue_age_ms, backlog, ram_budget_mb.
    raw.provider_available = bFrameValid || bGameValid || bRenderValid || bDxgiSampleFresh || bTexFresh;
    return raw.provider_available;
}
