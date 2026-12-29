# SPF-UE-Lab Host Build and Run Instructions (owner-slot gated)

Status without explicit owner slot: **BLOCKED_OWNER_SLOT** — do not run UBT, Build.bat, shader compilation, editor, PIE/D3D12, or benchmarks. With owner slot allocated, build/automation/D3D12 demo/benchmark/stability were executed for the bounded R1 session; see `SPF-UE-RUNTIME-VALIDATION-1-RUNTIME.md` and `Evidence/spf-ue-runtime-validation-1-runtime.json` for actual results and limitations.

## Paths (isolated from Game)

- SPF source/template: `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework/Unreal/SPF-UE-Lab/`
- Materialized disposable host: `C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/`
- Project: `C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/SPFUELab.uproject`
- Engine: `C:/Program Files/Epic Games/UE_5.8` (Build.version observed 5.8.4, Changelist 58902052)
- Game, SAR, ARS, WGS, WMS are read-only and never used as source or build host.

## Step 0 — light preparation (allowed without slot)

```
python -X utf8 Tools/prepare_spf_ue_lab.py
```

This copies the template and exact-byte staged canonical SPF Core `MatterSeparation.h/.cpp` into the isolated host, writes `STAGING-MANIFEST.json` and `HostManifest.json` with SHA-256; it performs no UE build/run and no network access.

## Step 1 — owner slot gate (required before any heavy action)

Owner must explicitly allocate the SPF-UE-Lab heavy build/render slot (separate from task/file authorization and from absence of foreign processes). Until then all build/editor/PIE/D3D12/benchmark commands are **BLOCKED_OWNER_SLOT**. Record slot allocation identity/time and active process/GPU/disk state in evidence before starting.

## Step 2 — build once slot is allocated (not executed in prep)

```
powershell -ExecutionPolicy Bypass -File Tools/build_spf_ue_lab.ps1 -OwnerSlotAllocated
```

or manually (Win64 Development Editor):

```
"C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/Build.bat" SPFUELabEditor Win64 Development -Project="C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/SPFUELab.uproject" -WaitMutex
```

Capture full UBT/build log; verify loaded module/runtime identity via `GetIdentity()` and staged manifest SHA-256; no fallback to Python/JSON driver/mock. If compile errors occur in the prepared (uncompiled) source, fix only local harness defects with predeclared regression; do not change physical model/scope.

## Step 3 — scoped automation

```
"C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/SPFUELab.uproject" -ExecCmds="Automation RunTests SangiusPhysics.Lab;Quit" -unattended -nop4 -nosplash -NullRHI -log
```

Automation tests prepared: `SangiusPhysics.Lab.CoreIdentity`, `SangiusPhysics.Lab.CubeCutParity`, `SangiusPhysics.Lab.NegativeControls` (source-only until compiled). Headless/NullRHI is not visual runtime PASS.

## Step 4 — real interactive D3D12 run (slot allocated only)

Prepared game mode: `GlobalDefaultGameMode=/Script/SPFUELab.SangiusMatterLabGameMode` on `/Engine/Maps/Entry` (C++ lab stage/floor/light/camera spawned at BeginPlay); optional `L_SPF_RuntimeLab` map can be created later. Launch real windowed D3D12 (not NullRHI), e.g.:

```
"C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe" "C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/SPFUELab.uproject" -game -windowed -ResX=1280 -ResY=720 -log
```

Controls compiled in `ASangiusMatterLabPlayerController`: `Space` = cut at current plane offset, `R` = reset, `N` = next fixture, `Up/Down` = change cut plane offset (default 1.2 -> oblique plane through cube center). HUD displays real status/M/COM/E/time. Fragments publish visible ProceduralMesh sections with explicit simple convex collision (`bUseComplexAsSimpleCollision=false` + `AddCollisionConvexMesh`), simulate with gravity/floor collision; parent hidden/disabled only after all staged fragment/collision/physics validation succeeds. Real D3D12 telemetry logs `SPF_LAB_FRAGMENT`, `SPF_LAB_CUT_PUBLISHED`, `SPF_LAB_TELEMETRY`, `SPF_LAB_TELEMETRY_SUMMARY`.

Automated/visual modes:
- `-SPFAutoDemo` — captures real before/after screenshots (`Saved/Screenshots/spf_runtime_before.png`, `spf_runtime_after_cut.png`) around a real cut and exits after telemetry. Used for automated real RHI demo evidence (controls still available).
- `-SPFInjectCollisionFail` — harness-only negative control skipping convex collision; must refuse atomically (`REFUSED_COLLISION_OR_PUBLISH_FAILED_PARENT_UNCHANGED`, parent preserved, zero fragments).
- `-SPFBench` — 5 warmup + 30 repeats adapter/core cuts on 5 fixtures, bounded 1/10/100 body loop, publication cook/readback one-shot, 120 game-frame delta samples, process memory log (`SPF_BENCH_*`), auto exit.
- `-SPFStability -SPFStabilitySec=600` — repeated reset/cut/teardown for 600 cycles (~10 min), logs fragments/memory per cycle (`SPF_STABILITY*`), auto exit.

Known R1 runtime limitation: exact full inertia tensor cannot be set through public Chaos `UPrimitiveComponent` API (only mass/COM offset + read shape-derived `GetInertiaTensor`); mass/COM readback match SPF, inertia readback differs and is reported honestly (not fitted). Non-convex optional fragments would require collision decomposition and are not in this host scope.

## Step 5 — results not achieved / NOT_RUN in bounded R1 runtime session

Actual results are recorded in `SPF-UE-RUNTIME-VALIDATION-1-RUNTIME.md` / `Evidence/spf-ue-runtime-validation-1-runtime.json`. Overall verdict is PARTIAL scoped (not `UE_CORE_RUNTIME_VERIFIED_SCOPED`) due exact inertia handoff limitation/incomplete full performance telemetry. UE_THERMAL, UE_SPH_DIAGNOSTIC, UE_UNIFORM_PATCH, UE_OPTIONAL_BACKEND, UE_PACKAGE, UE adapter sanitizers remain NOT_RUN; no fake screenshots/timings/parity. Package readiness is separate from editor RHI run.
