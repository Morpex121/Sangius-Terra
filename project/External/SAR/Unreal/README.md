# SAR Unreal 5.8 shadow adapter (independent test project)

Gate: **SAR-UE-SHADOW-1-CONTINUATION**.
Current honest status: **PARTIAL — COMPILED + LOADED + SHADOW_NULLRHI_VERIFIED (5/5 automation, exit 0); SHADOW_RHI_VERIFIED=false**.
Build: `Tools/build_ue_shadow.ps1` RESULT=0 BUILD_OK (`Evidence/logs/ue-build-20261216-023236.log`), after two in-scope fixes (Build.cs Core relative path; SpfScenario.cpp in shared Core adapter; see `Evidence/ue-build-attempts.json`).
NullRHI automation: `SangiusAdaptiveRuntime.Shadow.{TraceParity,RecommendationFixturesAndIsolation,InvalidTelemetry,ProviderHonestyNullRhiOrReal,SpfContractMock}` all Success, exit 0 (`Evidence/ue-automation.json`). NullRHI verifies logic only, NOT GPU/RHI.
Real RHI run attempt returned RESULT=11 because foreign original Game `UnrealEditor-Cmd` PID 16540 was active; no foreign process was stopped; no retry loop. Real RHI/DXGI/GPU providers remain unverified at runtime; proposed pre-measurement overhead threshold p95 <=0.2 ms/frame (not measured). ACTUATOR_VERIFIED=false. See `Evidence/ue-shadow-status.json`, `Evidence/telemetry-source-audit.json`.

## Design (same Core, one source of truth)

- `SangiusAdaptiveRuntimeTest.uproject` + `Source/SangiusAdaptiveRuntimeTest*` + `Config/DefaultEngine.ini` (`/Engine/Maps/Entry`, fixed timestep smoothing off). Completely separate from original Game.
- Plugin `Plugins/SangiusAdaptiveRuntime`:
  - `SarCoreUnityAdapter.cpp` includes the exact same `Core/src/{AdaptiveController,Actuators,LegacyGovernor,Profiles,SpfContract,TraceRunner,WorkScheduler}.cpp` via UBT `PrivateIncludePaths` (no copied algorithm; `bEnableExceptions=true` only for module compatibility).
  - `SARTelemetryProvider.*`: real native UE 5.8 APIs only: `FPlatformTime::Seconds` real wall interval; `RenderTimer.h` raw Game/Render/RHI cycle globals (converted via `FPlatformTime::ToSeconds`, labelled lagged last-presented-frame scope); `RHIGetGPUFrameCycles(0)` (lagged/unknown when 0); `FPlatformMemory::GetStats` (process/system fields distinct); DXGI `IDXGIAdapter3::QueryVideoMemoryInfo` local/nonlocal segment CurrentUsage/Budget throttled <=4 Hz; `RHIGetTextureMemoryStats` allocated streaming/non-streaming; selection of highest-dedicated-VRAM adapter recorded with vendor/device/segment. Missing worker/io/grains/vfx/body metrics remain UNKNOWN (never zero/synthetic).
  - `SARShadowRuntime.*`: shared Core `AdaptiveController::SetRecommendationOnly(true)` (no actuator registry), bounded rings raw 256 / recommendations 128 / overhead 256 / timing 8192, versioned report `SAR-UE-SHADOW-REPORT-1`, recommendations with cause/evidence/reason/estimated benefit/validity expiry/expected provider/action_status `RECOMMENDED_NOT_APPLIED` or `UNRESOLVED`, settings probe initial/final, no-write proof.
  - `SARShadowSubsystem.*`: Tick only in Game/PIE/GamePreview; fail-closed when provider unavailable; optional `-SarAutoRun -SarWarmupSec=10 -SarMeasureSec=30 -SarOut=<file>` harness; `-SarShadowEnabled=0` for off-mode timing-only comparison. No CVar/GameUserSettings/Scalability/physics writes.
  - `SARShadowAutomationTests.cpp`: scoped tests `SangiusAdaptiveRuntime.Shadow.{TraceParity,RecommendationFixturesAndIsolation,InvalidTelemetry,ProviderHonestyNullRhiOrReal,SpfContractMock}`.
- No attachment to original Game project; full-suite tests/engine edits forbidden; NullRHI is logic evidence only, real RHI is a separate future run once a safe UE window is available.
