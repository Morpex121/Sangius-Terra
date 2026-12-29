// SAR UE-SHADOW-1 scoped automation tests.
// Fixtures marked SYNTHETIC are injected snapshots; provider test exercises the real
// UE telemetry provider separately. Shadow recommendations must never apply changes.
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"

#include "SARShadowRuntime.h"
#include "SARTelemetryProvider.h"
#include "sar/SpfScenario.h"
#include "sar/TraceRunner.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace {
sar::ResourceSnapshot SarMakeSnap(double t_ms, uint64_t seq) {
    sar::ResourceSnapshot s;
    s.timestamp_ms = t_ms;
    s.sequence = seq;
    s.telemetry_age_ms = 0.0;
    s.frame_ms = sar::Metric::Known(16.5);
    s.cpu_game_ms = sar::Metric::Known(3.0);
    s.cpu_workers_ms = sar::Metric::Known(2.0);
    s.render_ms = sar::Metric::Known(2.0);
    s.gpu_ms = sar::Metric::Known(5.0);
    s.ram_mb = sar::Metric::Known(4096.0);
    s.ram_budget_mb = sar::Metric::Unknown();
    s.vram_mb = sar::Metric::Known(4000.0);
    s.vram_budget_mb = sar::Metric::Known(6144.0);
    s.io_ms = sar::Metric::Known(1.0);
    s.grains = sar::Metric::Known(100.0);
    s.grain_cap = sar::Metric::Known(512.0);
    s.vfx_active = sar::Metric::Known(100.0);
    s.vfx_cap = sar::Metric::Known(3000.0);
    s.bodies = sar::Metric::Known(50.0);
    s.body_cap = sar::Metric::Known(350.0);
    return s;
}

FSARProviderRawSample SarMakeSyntheticRaw(double t_ms, uint64_t frame_id) {
    FSARProviderRawSample r;
    r.synthetic = true;
    r.provider_available = true;
    r.capture_frame_id = frame_id;
    r.monotonic_ms = t_ms;
    r.source = "SYNTHETIC_INJECTED_FIXTURE";
    r.provider_version = "SAR-UE-TELEMETRY-1.0-FIXTURE";
    r.frame_ms = {16.5, true, 0.0, "ms", "SYNTHETIC_INJECTED", "fixture", "SYNTHETIC"};
    r.game_thread_ms = {3.0, true, 0.0, "ms", "SYNTHETIC_INJECTED", "fixture", "SYNTHETIC"};
    r.render_thread_ms = {2.0, true, 0.0, "ms", "SYNTHETIC_INJECTED", "fixture", "SYNTHETIC"};
    r.gpu_frame_ms = {5.0, true, 0.0, "ms", "SYNTHETIC_INJECTED", "fixture", "SYNTHETIC"};
    r.ram_used_physical_mb = {4096.0, true, 0.0, "mb", "SYNTHETIC_INJECTED", "fixture", "SYNTHETIC"};
    r.vram_used_mb = {4000.0, true, 0.0, "mb", "SYNTHETIC_INJECTED", "fixture", "SYNTHETIC"};
    r.vram_budget_mb = {6144.0, true, 0.0, "mb", "SYNTHETIC_INJECTED", "fixture", "SYNTHETIC"};
    return r;
}

FString SarCaptureSettings() {
    const TCHAR* Names[] = {
        TEXT("r.ScreenPercentage"), TEXT("r.Shadow.Virtual.Enable"), TEXT("r.Nanite"),
        TEXT("sg.ShadowQuality"), TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("r.ReflectionMethod"),
        TEXT("r.VSync"), TEXT("t.MaxFPS")};
    FString Out;
    for (const TCHAR* Name : Names) {
        IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name, false);
        Out += FString::Printf(TEXT("%s=%s;"), Name, CVar ? *CVar->GetString() : TEXT("<absent>"));
    }
    return Out;
}

bool SarTraceFileHashes(const FString& TraceFile, FString& OutDecision, FString& OutFinal) {
    const FString TraceDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../Data/Traces")));
    const FString HashFile = FPaths::Combine(TraceDir, TEXT("trace-hashes.txt"));
    FString Content;
    if (!FFileHelper::LoadFileToString(Content, *HashFile)) { return false; }
    TArray<FString> Lines;
    Content.ParseIntoArrayLines(Lines, true);
    for (const FString& Line : Lines) {
        if (Line.StartsWith(TraceFile + TEXT(","))) {
            TArray<FString> Parts;
            Line.ParseIntoArray(Parts, TEXT(","), false);
            if (Parts.Num() >= 3) { OutDecision = Parts[1]; OutFinal = Parts[2]; return true; }
        }
    }
    return false;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSarShadowTraceParityTest,
    "SangiusAdaptiveRuntime.Shadow.TraceParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSarShadowTraceParityTest::RunTest(const FString& Parameters) {
    (void)Parameters;
    const FString TraceDir = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("../Data/Traces")));
    const TCHAR* Files[] = {TEXT("trace_a_cpu_only.csv"), TEXT("trace_b_gpu_only.csv"),
                            TEXT("trace_d_vfx_full.csv"), TEXT("trace_g_calm_upgrade_stale.csv")};
    for (const TCHAR* File : Files) {
        const FString FullPath = FPaths::Combine(TraceDir, File);
        if (!TestTrue(FString::Printf(TEXT("trace exists %s"), File), FPaths::FileExists(FullPath))) { return false; }
        FString ExpectedDecision, ExpectedFinal;
        if (!TestTrue(FString::Printf(TEXT("expected hash present %s"), File), SarTraceFileHashes(File, ExpectedDecision, ExpectedFinal))) { return false; }
        const std::string PathStd(TCHAR_TO_UTF8(*FullPath));
        const sar::SimulationResult R = sar::RunTraceSimulation("terralab_33ms", PathStd, TCHAR_TO_UTF8(File), true);
        if (!TestTrue(FString::Printf(TEXT("simulate ok %s"), File), R.ok)) { return false; }
        const FString GotDecision = FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(R.decision_hash));
        const FString GotFinal = FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(R.final_state_hash));
        TestEqual(FString::Printf(TEXT("decision hash parity vs standalone CLI %s"), File), GotDecision, ExpectedDecision);
        TestEqual(FString::Printf(TEXT("final state hash parity vs standalone CLI %s"), File), GotFinal, ExpectedFinal);
        UE_LOG(LogTemp, Display, TEXT("SARShadow automation: trace parity %s hash=%s final=%s"), File, *GotDecision, *GotFinal);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSarShadowFixturesTest,
    "SangiusAdaptiveRuntime.Shadow.RecommendationFixturesAndIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSarShadowFixturesTest::RunTest(const FString& Parameters) {
    (void)Parameters;
    const FString SettingsBefore = SarCaptureSettings();

    // CPU-only synthetic fixture: only CPU work quota recommendations, never APPLIED.
    {
        FSARShadowRuntime Rt;
        Rt.Initialize("terralab_33ms");
        double T = 0.0;
        for (int i = 0; i < 200; ++i) {
            sar::ResourceSnapshot S = SarMakeSnap(T, static_cast<uint64_t>(i + 1));
            S.frame_ms = sar::Metric::Known(45.0);
            S.cpu_game_ms = sar::Metric::Known(20.0);
            S.gpu_ms = sar::Metric::Known(4.0);
            FSARProviderRawSample Raw = SarMakeSyntheticRaw(T, static_cast<uint64_t>(1000 + i));
            Raw.frame_ms.value = 45.0;
            Raw.game_thread_ms.value = 20.0;
            Raw.gpu_frame_ms.value = 4.0;
            Rt.Process(S, Raw);
            T += 40.0;
        }
        const auto& D = Rt.Decisions();
        bool bHasCpuRec = false;
        for (const sar::Decision& Dec : D) {
            if (Dec.from_level != Dec.to_level) {
                TestTrue(TEXT("CPU fixture only cpu_work_quota"), Dec.subsystem == "cpu_work_quota");
                TestTrue(TEXT("recommendation status RECOMMENDED_NOT_APPLIED"),
                         Dec.status == sar::DecisionStatus::RecommendedNotApplied);
                bHasCpuRec = true;
            }
        }
        TestTrue(TEXT("CPU fixture produced recommendation"), bHasCpuRec);
        TestEqual(TEXT("no applied acks in shadow"), static_cast<int>(Rt.Stats().applied_acks), 0);
        TestTrue(TEXT("shadow recommendations recorded"), Rt.Stats().recommendations >= 1);
        TestFalse(TEXT("physical caps untouched"), Rt.Stats().physical_caps_modified);
        const std::string Report = Rt.BuildReportJson(true, "{}", "{}", 8000.0, 8000.0);
        TestTrue(TEXT("report marks shadow mode"), Report.find("\"shadow_mode\":true") != std::string::npos);
        TestTrue(TEXT("report has no real setting writes"), Report.find("\"real_settings_written\":false") != std::string::npos);
        TestTrue(TEXT("report recommendation status"), Report.find("RECOMMENDED_NOT_APPLIED") != std::string::npos);
        TestTrue(TEXT("synthetic provider labelled"), Report.find("\"synthetic\":true") != std::string::npos);
        UE_LOG(LogTemp, Display, TEXT("SARShadow automation: CPU synthetic fixture recommendations=%llu applied=%llu"),
               static_cast<unsigned long long>(Rt.Stats().recommendations),
               static_cast<unsigned long long>(Rt.Stats().applied_acks));
    }

    // GPU-only synthetic fixture + world isolation against a second runtime.
    {
        FSARShadowRuntime RtGpu; RtGpu.Initialize("terralab_33ms");
        FSARShadowRuntime RtCpu; RtCpu.Initialize("terralab_33ms");
        double T = 0.0;
        for (int i = 0; i < 200; ++i) {
            sar::ResourceSnapshot G = SarMakeSnap(T, static_cast<uint64_t>(i + 1));
            G.frame_ms = sar::Metric::Known(45.0);
            G.cpu_game_ms = sar::Metric::Known(3.0);
            G.gpu_ms = sar::Metric::Known(20.0);
            G.render_ms = sar::Metric::Known(2.0);
            FSARProviderRawSample Rg = SarMakeSyntheticRaw(T, static_cast<uint64_t>(2000 + i));
            Rg.gpu_frame_ms.value = 20.0;
            RtGpu.Process(G, Rg);

            sar::ResourceSnapshot C = SarMakeSnap(T, static_cast<uint64_t>(i + 1));
            C.frame_ms = sar::Metric::Known(45.0);
            C.cpu_game_ms = sar::Metric::Known(20.0);
            C.gpu_ms = sar::Metric::Known(4.0);
            RtCpu.Process(C, SarMakeSyntheticRaw(T, static_cast<uint64_t>(3000 + i)));
            T += 40.0;
        }
        bool bGpuOnly = !RtGpu.Decisions().empty();
        for (const sar::Decision& Dec : RtGpu.Decisions()) {
            if (Dec.from_level != Dec.to_level && Dec.subsystem != "gpu_decor_quality") { bGpuOnly = false; }
            if (Dec.status == sar::DecisionStatus::Applied || Dec.status == sar::DecisionStatus::Pending) { bGpuOnly = false; }
        }
        TestTrue(TEXT("GPU fixture only visual recommendations"), bGpuOnly);
        const std::string GpuReport = RtGpu.BuildReportJson(true, "{}", "{}", 8000.0, 8000.0);
        TestTrue(TEXT("GPU fixture recommends GPU quality step"), GpuReport.find("gpu_decor_quality") != std::string::npos);
        TestTrue(TEXT("GPU fixture CPU recommended level untouched"),
                 GpuReport.find("\"action_id\":\"cpu_work_quota\",\"recommended_level\":0") != std::string::npos);
        TestTrue(TEXT("two runtimes isolated"), RtCpu.Stats().recommendations >= 1 &&
                 RtGpu.Stats().recommendations >= 1);
        const size_t CpuRecBefore = RtCpu.RecommendationCount();
        RtGpu.Reset();
        TestEqual(TEXT("reset clears own recommendations"), static_cast<int>(RtGpu.RecommendationCount()), 0);
        TestEqual(TEXT("reset does not touch other world state"), static_cast<int>(RtCpu.RecommendationCount()), static_cast<int>(CpuRecBefore));
    }

    // Bounded retention: > ring capacities; raw and recommendation rings cap and count overwrite.
    {
        FSARShadowRuntime Rt; Rt.Initialize("terralab_33ms");
        double T = 0.0;
        for (int i = 0; i < 5000; ++i) {
            sar::ResourceSnapshot S = SarMakeSnap(T, static_cast<uint64_t>(i + 1));
            Rt.Process(S, SarMakeSyntheticRaw(T, static_cast<uint64_t>(5000 + i)));
            T += 16.5;
        }
        const std::string Report = Rt.BuildReportJson(true, "{}", "{}", T, T);
        TestTrue(TEXT("raw ring capacity bounded 256"), Report.find("\"raw_ring_capacity\":256") != std::string::npos);
        TestTrue(TEXT("recommendation ring capacity bounded 128"), Report.find("\"ring_capacity\":128") != std::string::npos);
        TestTrue(TEXT("raw ring overwrite counted"), Report.find("\"raw_ring_overwritten\":4744") != std::string::npos);
        TestTrue(TEXT("recommendations ring bounded"), Rt.RecommendationCount() <= 128);
    }

    // VFX full fixture: no physical caps mutation, only VFX admission/unresolved recommendation.
    {
        FSARShadowRuntime Rt; Rt.Initialize("terralab_33ms");
        double T = 0.0;
        for (int i = 0; i < 200; ++i) {
            sar::ResourceSnapshot S = SarMakeSnap(T, static_cast<uint64_t>(i + 1));
            S.vfx_active = sar::Metric::Known(3000.0);
            S.vfx_cap = sar::Metric::Known(3000.0);
            Rt.Process(S, SarMakeSyntheticRaw(T, static_cast<uint64_t>(7000 + i)));
            T += 40.0;
        }
        bool bOnlyVfx = !Rt.Decisions().empty();
        for (const sar::Decision& Dec : Rt.Decisions()) {
            if (Dec.subsystem != "vfx_admission") { bOnlyVfx = false; }
            if (Dec.status == sar::DecisionStatus::Applied || Dec.status == sar::DecisionStatus::Pending) { bOnlyVfx = false; }
        }
        TestTrue(TEXT("VFX fixture only vfx recommendations/unresolved"), bOnlyVfx);
        TestFalse(TEXT("VFX fixture physical caps untouched"), Rt.Stats().physical_caps_modified);
    }

    const FString SettingsAfter = SarCaptureSettings();
    TestEqual(TEXT("read-only CVar probe unchanged"), SettingsAfter, SettingsBefore);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSarShadowInvalidTelemetryTest,
    "SangiusAdaptiveRuntime.Shadow.InvalidTelemetry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSarShadowInvalidTelemetryTest::RunTest(const FString& Parameters) {
    (void)Parameters;
    FSARShadowRuntime Rt; Rt.Initialize("terralab_33ms");
    double T = 0.0;
    for (int i = 0; i < 120; ++i) {
        sar::ResourceSnapshot S = SarMakeSnap(T, static_cast<uint64_t>(i + 1));
        if (i % 5 == 0) { S.gpu_ms = sar::Metric::Invalid(); }
        if (i % 7 == 0) { S.telemetry_age_ms = 2000.0; }
        Rt.Process(S, SarMakeSyntheticRaw(T, static_cast<uint64_t>(8000 + i)));
        if (i == 40) {
            sar::ResourceSnapshot Reordered = SarMakeSnap(T - 500.0, 1);
            Rt.Process(Reordered, SarMakeSyntheticRaw(T - 500.0, 9000));
        }
        if (i == 60) {
            sar::ResourceSnapshot Duplicate = SarMakeSnap(T + 1.0, static_cast<uint64_t>(i + 1));
            Rt.Process(Duplicate, SarMakeSyntheticRaw(T + 1.0, 9001));
        }
        T += 40.0;
    }
    TestEqual(TEXT("invalid/stale/reordered fixture produces no recommendations"), static_cast<int>(Rt.RecommendationCount()), 0);
    TestTrue(TEXT("invalid metrics counted"), Rt.Stats().invalid_metric_count > 0);
    TestTrue(TEXT("stale samples counted"), Rt.Stats().stale_samples > 0);
    TestTrue(TEXT("reordered rejected"), Rt.Stats().snapshots_rejected_reordered >= 1);
    TestTrue(TEXT("duplicate seq rejected"), Rt.Stats().snapshots_rejected_duplicate_seq >= 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSarShadowProviderHonestyTest,
    "SangiusAdaptiveRuntime.Shadow.ProviderHonestyNullRhiOrReal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSarShadowProviderHonestyTest::RunTest(const FString& Parameters) {
    (void)Parameters;
    FSARTelemetryProvider Provider;
    FSARProviderRawSample Raw;
    sar::ResourceSnapshot Snap;
    const bool bOk = Provider.Sample(1234.0, 16.666, 100, 1, Raw, Snap);
    TestTrue(TEXT("provider version set"), Raw.provider_version == "SAR-UE-TELEMETRY-1.0");
    TestFalse(TEXT("real provider is not synthetic"), Raw.synthetic);
    TestTrue(TEXT("frame wall metric valid"), Raw.frame_ms.valid && Snap.frame_ms.IsValid());
    TestTrue(TEXT("RAM stats readable or honest unknown"), !Raw.ram_total_mb.valid || Raw.ram_total_mb.value > 0.0);
    if (!Raw.gpu_frame_ms.valid) { TestFalse(TEXT("unknown GPU timing is not coerced to zero in snapshot"), Snap.gpu_ms.IsValid()); }
    if (!Raw.vram_used_mb.valid) { TestFalse(TEXT("unknown VRAM is not coerced in snapshot"), Snap.vram_mb.IsValid()); }
    if (Raw.vram_used_mb.valid) { TestTrue(TEXT("DXGI usage >= 0 MB"), Raw.vram_used_mb.value >= 0.0); }
    if (Raw.vram_budget_mb.valid) { TestTrue(TEXT("DXGI budget > 0 MB"), Raw.vram_budget_mb.value > 0.0); }
    TestTrue(TEXT("snapshot has no synthetic worker/vfx/body metrics"), !Snap.cpu_workers_ms.IsValid() &&
             !Snap.vfx_active.IsValid() && !Snap.bodies.IsValid());
    UE_LOG(LogTemp, Display, TEXT("SARShadow provider: available=%d dxgi=%d frame=%.2f game=%d render=%d gpu=%d ram=%.1fMB vram=%d budget=%d adapter=%s"),
           bOk ? 1 : 0, Raw.dxgi_available ? 1 : 0, Raw.frame_ms.value, Raw.game_thread_ms.valid ? 1 : 0,
           Raw.render_thread_ms.valid ? 1 : 0, Raw.gpu_frame_ms.valid ? 1 : 0,
           Raw.ram_used_physical_mb.valid ? Raw.ram_used_physical_mb.value : -1.0,
           Raw.vram_used_mb.valid ? 1 : 0, Raw.vram_budget_mb.valid ? 1 : 0,
           UTF8_TO_TCHAR(Raw.dxgi_adapter.c_str()));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSarShadowSpfContractTest,
    "SangiusAdaptiveRuntime.Shadow.SpfContractMock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSarShadowSpfContractTest::RunTest(const FString& Parameters) {
    (void)Parameters;
    const std::string Spf = sar::RunScenarioSpf();
    TestTrue(TEXT("SPF contract mock checks pass"), Spf.find("\"checks_pass\":true") != std::string::npos);
    TestTrue(TEXT("SPF contract mock labelled MOCK_VERIFIED"), Spf.find("MOCK_VERIFIED_NOT_RUNTIME_INTEGRATION") != std::string::npos);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
