# SPF-UE-RUNTIME-VALIDATION-1 — R1 RUNTIME REPORT

**Overall runtime verdict: `PARTIAL_RUNTIME_VERIFIED_SCOPED`** — real UE 5.8.4 build, scoped automation, real D3D12 game run with visible fragments/collision/physics, benchmark and bounded stability were executed in the isolated owner-slot host. **`UE_CORE_RUNTIME_VERIFIED_SCOPED` is NOT awarded** (exact full inertia handoff unsupported/measured mismatch; performance measurement partial; optional/secondary paths NOT_RUN). Owner ratification remains **PENDING**.

## 1. Pins / preserved prep

- SPF source pin under test: `ec9d8811d2ded0158e923b1df05af48798ef88d0` (R1 prep commit), parent `5128b6dae5fc4d0a18c5dc225128e23d07cbd25c` (R0), base `4ccfd92a27baabb7b06f8727b4ebc393cb555c4f`; canonical SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged; `NEW_SPF_PIN=null`; no normative publication/SAR remediation.
- R0 `R0_SCOPE_RATIFIED_LOCAL` evidence preserved; R1 prep evidence `Evidence/spf-ue-runtime-validation-1.json` / prep manifest / host-prepare log preserved unchanged (`R1_prep_evidence_preserved=true`).
- Harness source updates (host template `Unreal/SPF-UE-Lab/`) committed in the runtime gate; host materialized at `C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/` with exact-byte canonical staged SPF Core (`MatterSeparation.h/.cpp`), manifest verified.
- Owner-slot authorization: owner sent `SPF-UE-RUNTIME-VALIDATION-R1-OWNER-SLOT.txt` explicitly allocating SPF-UE-Lab heavy build/editor/D3D12/benchmark slot; no foreign slot conflict observed (only idle MSBuild node-reuse processes; no editor/UBT/shader workers). Slot released at end; no foreign processes killed.

## 2. Build / environment

- UE: `C:/Program Files/Epic Games/UE_5.8`, Build.version 5.8.4 Changelist 58902052; toolchain MSVC Visual Studio 14.50.35739 (`C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/MSVC/14.50.35717`), Windows SDK 10.0.22621.0.
- Build command: `Build.bat SPFUELabEditor Win64 Development -Project=C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/SPFUELab.uproject -WaitMutex` — **Result: Succeeded**; target module binary `C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/Binaries/Win64/UnrealEditor-SPFUELab.dll` SHA-256 `b5599a2bbb0d006e289db633894a789bcb48a366429a469bbc07ca34acd503a6` (902656 bytes). Final build log `Evidence/ue-runtime-validation-build-10.log` (earlier intermediate compile errors were fixed locally in harness; final build succeeded). Host manifest SHA-256 `eb339e89ad5e32aa20e0658ee4692b059052ae16c0793d0ef9ac8e38349ee104`; staged canonical core manifest `3c90cd0cd1df9c346f888d79a816e238753da96b0444803f11509595cad756f0` (both staged files exact-byte match canonical).
- Real adapter calls canonical staged `spf::ComputeCut` / `spf::ValidateProposal`; no Python/JSON/mock fallback; identity check validates staged manifest SHA-256 string; wrong/missing staged hash rejected in automation.

## 3. Scoped automation (NullRHI logic; not visual runtime)

Log: `Evidence/ue-runtime-validation-automation-6.log` (4/4 **Success**, exit 0):
- `SangiusPhysics.Lab.CoreIdentity` — staged core identity/path/hash present; optional backend UE status blocked; wrong/missing staged hash rejected.
- `SangiusPhysics.Lab.CubeCutParity` — analytic cube x=1/3: 2 fragments, volumes 1/3 & 2/3, masses 1000/3 & 2000/3 kg, COM x=1/6 m & 2/3 m, cap area sum ~2 m², mass conserved, compensation 0, cutting law NOT_MODELED; SI↔UE conversion roundtrip.
- `SangiusPhysics.Lab.PiecewiseRigidRepeated` — convex piecewise Water/Copper regions (mass 4980 kg, side A Water 200 kg/Copper 1792 kg, charge 2.192 C); rigid translated/shifted-origin/rotating body P/L/K/internal checks; repeated split of fragment conserves mass/volume; outside/tangent no-op; open mesh typed refusal.
- `SangiusPhysics.Lab.NegativeControls` — harness-injected material label swap, unit conversion error, wrong COM/inertia, nonfinite output, duplicate replay, stale snapshot all detected.

## 4. Real D3D12 game run / interactive demo / collision / physics

Logs: `Evidence/ue-runtime-validation-rhi-game-5.log`; screenshots committed at `Evidence/ue-runtime-validation-before.png` and `Evidence/ue-runtime-validation-after-cut.png` (1280x720 real captured PNGs).
- RHI: `LogRHI: RHI D3D12 with Feature Level SM5 is supported and will be used`; chosen adapter 0 NVIDIA GeForce RTX 3060 Laptop GPU, 5994 MB dedicated video memory; windowed `-game` 1280x720 (not NullRHI).
- Scene: C++ GameMode spawns floor static mesh, directional/sky light, camera view target, procedural parent cube; UI HUD shows real status/M/COM/E/time and controls (`Space=Cut`, `R=Reset`, `N=Next`, `Up/Down=plane offset`). AutoDemo timer triggered the actual cut; key controls compiled (manual key presses not separately evidenced).
- Cut result: oblique cut `plane_normal=(0.3,0.4,0.5)`, point Z=1.2 through cube center -> 2 visible fragments ~500 kg each; final run `time_ms` 2.650 ms (earlier run 1.06-1.14 ms); `SPF_LAB_CUT_PUBLISHED ... compensation_J=0.000 law=NOT_MODELED`.
- Readback: real ProceduralMesh convex collision (`bUseComplexAsSimpleCollision=false` + `AddCollisionConvexMesh`) cooked; `SetSimulatePhysics(true)` true (`telesim=2`), gravity/floor collision: fragments moved and settled on floor with finite velocity/position; total UE mass `1000.000000 kg` vs SPF child mass `1000.000000 kg`. Fragment masses/COM match SPF within float precision (e.g. 500.000031/499.999969 kg; COM `(40.463,-37.153,32.722)` and `(59.537,-62.847,67.278)` cm match). **Inertia readback differs** from SPF full tensor (e.g. SPF diagonal `601547/638595/705330` vs Chaos `833333/556069/556069` kg cm²): public Chaos `UPrimitiveComponent` API exposes `GetInertiaTensor`/mass/COM setters but no direct full tensor setter; we did not fit/override; exact inertia handoff recorded as unsupported limitation (`UE_MATERIAL_INVARIANTS=PARTIAL`, `UE_CHAOS_HANDOFF=PARTIAL`).
- Negative control real run: `-SPFInjectCollisionFail -SPFAutoDemo` (`Evidence/ue-runtime-validation-rhi-negcollision.log`, screenshots `Evidence/ue-runtime-validation-negcollision-before.png`/`...after.png`) skipped convex collision; publication validation failed -> `SPF_LAB_PUBLISH_FAILED ... parent_unchanged=1`, `fragments=0`, final status `REFUSED_COLLISION_OR_PUBLISH_FAILED_PARENT_UNCHANGED`, parent preserved (no orphan fragments). Other negative controls: harness automation above.
- Collision shape fidelity: convex fragments use vertex hull (`AddCollisionConvexMesh`); for convex SPF fragments hull equals geometry; collision cook/sim/floor contact observed; non-convex optional fragments would require decomposition (out of convex host scope).

## 5. Benchmark / measurements (raw logs parsed to JSON)

Raw parsed JSON: `Evidence/spf-ue-runtime-validation-benchmark-raw.json` (plus raw log `Evidence/ue-runtime-validation-rhi-bench.log`). Actual measured medians (p95/max/raw in JSON):
- 5 warmup + 30 repeats synchronous UE game-thread adapter/core cuts: box Water 0.825 ms (p95 0.833, max 0.850); prism16 2.783 ms; prism64 Copper 13.083 ms (p95 14.050, max 14.616); tetra 0.209 ms; box2x1x1 Copper 0.685 ms; all 30 repeats ok.
- Bounded bodies 1/10/100 x 30 repeats: 0.684 / 6.809 / 68.139 ms median (p95 0.691 / 6.864 / 69.692; max 0.693 / 6.868 / 70.024) — bounded kernel/adapter loop, no oversubscription/refusal triggered within this loop.
- Publication/cook/readback one-shot: 1.849 ms for 2 fragments (cold-ish combined create+convex collision+simulate+readback, not separated stages).
- Frame deltas 120 GameMode Tick samples: median 4.363 ms, p95 15.257 ms, p99 81.211 ms, max 132.620 ms (short session includes initial/hitch spikes; not a sustained render benchmark; settings 1280x720 windowed D3D12, background MSBuild idle nodes).
- Process physical memory at bench end: used 2222.203 MB, peak 2222.207 MB (FPlatformMemory stats; no GPU VRAM telemetry captured).
- No UE speedup claim (`UE_SPEEDUP=NOT_MEASURED`); missing Insights/GPU thread/VRAM/full before-during-after frametime intervals and 5+30 separated cook/publication stages -> `UE_PERFORMANCE_MEASURED=PARTIAL`.

## 6. Stability

Log `Evidence/ue-runtime-validation-rhi-stability.log`: `-SPFStability -SPFStabilitySec=600` completed **600/600 cycles** (~10 min), every cycle status `PARTITION_OK` with 2 fragments, bad_cycles=0, errors=[]; process used physical memory start 2039435264 bytes, end 2361556992 bytes, peak 2361700352 bytes; cycle-window trend first-60 median 2212.025 MB -> last-60 median 2252.080 MB (min 2208.211 / max 2252.289 MB): some growth/caching observed, not a flat plateau and not proof of zero leaks; no lost/duplicated state observed in logged body counts/status. `UE_STABILITY=PASS` scoped to functional repeated run with memory trend reported honestly.

## 7. Status matrix

| Status | Value | Scope |
|---|---|---|
| SPF_NATIVE_REGRESSION | **PASS** | Native SPF tests/parity/verify_all; no native regressions |
| UE_BUILD | **PASS** | SPFUELabEditor Win64 Development Editor build succeeded |
| UE_CORE_PARITY | **PASS** | 4/4 UE automation tests with real staged core + analytic/piecewise/rigid/repeated/refusal checks (not full 176 corpus in UE) |
| UE_MATERIAL_INVARIANTS | **PARTIAL** | Adapter mass/com/energy/charge/P/L/K PASS; real Chaos mass/COM match; exact inertia tensor handoff unsupported/readback differs; no full in-UE free-motion pre/post readback |
| UE_CHAOS_HANDOFF | **PARTIAL** | Mass override + COM offset readback exact; simulation/collision active; inertia tensor limitation documented, no fit |
| UE_COLLISION | **PASS** | Simple convex collision cook + simulate + floor collision; collision-fail negative control atomic parent preserved |
| UE_REAL_RHI_RUN | **PASS** | Real D3D12 adapter RTX 3060 5994MB, windowed 1280x720, not NullRHI |
| UE_INTERACTIVE_DEMO | **PASS** | Real D3D12 HUD session, visible parent + 2 visible fragments before/after cut, fall/rest; AutoDemo timer triggered cut, controls compiled (manual key press not separately evidenced) |
| UE_THERMAL | **NOT_RUN** | Secondary; no native thermal path compiled/run in this host; historical evidence not claimed |
| UE_SPH_DIAGNOSTIC | **NOT_RUN** | No verified native SPH path; Python/reference only; production SPH OFF |
| UE_UNIFORM_PATCH | **NOT_RUN** | No verified world transition; mixed resolution unsupported unchanged |
| UE_OPTIONAL_BACKEND | **NOT_RUN** | R0 ratified scope but optional Manifold UE link/build/demo not performed; convex path unblocked |
| UE_PERFORMANCE_MEASURED | **PARTIAL** | 5+30 cuts, 1/10/100 bodies, publication, 120 frames, process RAM measured; missing Insights/GPU thread/VRAM/full intervals |
| UE_STABILITY | **PASS** | 600 cycles / ~10 min repeated cut/reset/teardown, 2 fragments each, memory trend logged (first/last-60 medians 2212→2252 MB; not leak proof) |
| UE_PACKAGE | **NOT_RUN** | Cook/package smoke not attempted; editor RHI != packaged PASS |
| SANITIZERS | **PARTIAL** | Historical native 4ccfd92 ASan/UBSan-trap only; new UE adapter sanitizer NOT_RUN (MSVC editor toolchain) |
| ISOLATION | **PASS** | Isolated SPF-UE-Lab; Game/SAR/WMS read-only; own writes only; slot released |
| **UE_CORE_RUNTIME_VERIFIED_SCOPED** | **NOT AWARDED** | Mandatory exact material/inertia handoff and complete performance criteria not fully met -> PARTIAL scope reported honestly |

## 8. Evidence / reproducible commands

- R0: `Evidence/spf-ue-runtime-validation-r0-ratification.json`; report `SPF-UE-RUNTIME-VALIDATION-1-R0-RATIFICATION.md`.
- R1 prep preserved: `Evidence/spf-ue-runtime-validation-1.json`, `Evidence/spf-ue-runtime-validation-manifest.json`, `Evidence/spf-ue-runtime-validation-host-prepare.json`, report `SPF-UE-RUNTIME-VALIDATION-1.md`.
- R1 runtime additive: `Evidence/spf-ue-runtime-validation-1-runtime.json`; benchmark raw `Evidence/spf-ue-runtime-validation-benchmark-raw.json`; runtime manifest `Evidence/spf-ue-runtime-validation-runtime-manifest.json`; logs `Evidence/ue-runtime-validation-*.log`; screenshots `Evidence/ue-runtime-validation-*.png`; spec `Data/Reference/spf_ue_runtime_validation_spec.json` (`f6f31c46...`) unchanged; owner decision packet `SPF-SAR-OWNER-DECISION-PACKET-1.md` / `Evidence/spf-sar-owner-decision-packet.json` preserved read-only.
- Reproduce build: materialize via `python -X utf8 Tools/prepare_spf_ue_lab.py`, then `powershell -ExecutionPolicy Bypass -File Tools/build_spf_ue_lab.ps1 -OwnerSlotAllocated` (or `Build.bat ...`); automation/run/benchmark/stability commands in `Unreal/SPF-UE-Lab/docs/HOST-BUILD-AND-RUN.md`.
- Native `python Tools/verify_all.py` run after harness/template/runtime changes; result in `Evidence/verify-all-summary.json`.

## 9. Remaining limitations / next bounded step

Exact full inertia tensor handoff via public UE/Chaos setter unavailable and measured mismatch; full in-UE free-motion M/P/L/K/internal/charge readback across physics steps not measured; performance measurement lacks Insights/GPU thread/VRAM/full frametime intervals; optional homogeneous Manifold UE adapter/demo NOT_RUN; thermal/SPH/uniform patch/package NOT_RUN; new UE adapter sanitizer NOT_RUN; manual key-press interactivity not separately evidenced (AutoDemo timer triggered real cut); screenshots show white default material fragments (no authored art assets). No production activation/SAR actuator/SPH stepping; owner ratification pending; independent review remains separate. Next proposed bounded step: owner/independent review of PARTIAL scope and separate decision whether to accept typed limited-inertia scope or add an explicit inertia/decomposition adapter contract, full in-UE conservation/perf/optional-backend/package gates.
