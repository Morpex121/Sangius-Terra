# SPF-UE-RUNTIME-VALIDATION-1 (Revision R1)

**Overall R1 verdict: `BLOCKED_OWNER_SLOT`** — light preparation only; **no UE build/UBT/shader compilation/editor/PIE/D3D12/heavy benchmark executed**. No fake screenshots, runtime logs, timings, or UE PASS are claimed. `UE_CORE_RUNTIME_VERIFIED_SCOPED` is **NOT ACHIEVED** (owner slot required).

## 1. Separate verdicts / pins

- **R0 limited-scope ratification:** `R0_SCOPE_RATIFIED_LOCAL` at separate commit `5128b6dae5fc4d0a18c5dc225128e23d07cbd25c` (parent `4ccfd92a27baabb7b06f8727b4ebc393cb555c4f`), evidence `Evidence/spf-ue-runtime-validation-r0-ratification.json` (`e8bd23ea...`), report `SPF-UE-RUNTIME-VALIDATION-1-R0-RATIFICATION.md`. Ratified strictly bounded optional homogeneous adoption readiness at `4ccfd92` scope; not production activation; `GENERAL_MESH_BACKEND=EXPERIMENTAL` outside bounded scope; heterogeneous non-convex physical still refused.
- **R1 UE validation harness:** `BLOCKED_OWNER_SLOT`. Predeclared spec `Data/Reference/spf_ue_runtime_validation_spec.json` (`f6f31c46c2c9df1ce6ec38c4ca920e2073dff29c40d83e85a53ef99b17aa0fd2`, `created_before_implementation=true`, change_log empty). Host/harness sources prepared only; not compiled/run.
- **SPF pin/ancestry:** required `4ccfd92a27baabb7b06f8727b4ebc393cb555c4f`, parent `24e374c61c820c9981347816f2cad64aa5a8f73e`, ancestor `1ab0891f5d283de2558ee5433e92333a82b0bde7` verified. R0 commit adds only ratification evidence/report/runner/logs; no product/spec change.
- **Baseline reproduction:** 181 Python tests PASS (`Evidence/spf-ue-runtime-validation-baseline-python-tests.log`, `Ran 181 tests ... OK`); native `spf_matter_separation_tests` 72/72 PASS Release + 72/72 PASS Debug logs. Native SPF remains offline/default unchanged; optional backend default OFF with pinned cache.
- **SPF-SAR-2.1 unchanged:** canonical pin `433341086bc3736dafd903958c085bda9c60a774` / `spf-sar-contract-v2.1`; `NEW_SPF_PIN=null`; no normative publication; 10 policy decisions remain owner-owned; SAR remediation not started. `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`.

## 2. Owner-slot status / preflight (light checks)

- **Owner slot for heavy UE work:** **BLOCKED_OWNER_SLOT** — task file explicitly says UE build/shader/PIE/D3D12/heavy benchmark require separate explicit owner slot allocation for SPF-UE-Lab; absence of foreign processes is not permission. Guard script without slot returns exit 20 `BLOCKED_OWNER_SLOT`.
- Environment observed: UE install `C:/Program Files/Epic Games/UE_5.8`, `Build.version` 5.8.4 / Changelist 58902052; GPU WMI: NVIDIA RTX 3060 Laptop GPU driver 32.0.16.2147 + Intel UHD (WMI AdapterRAM 4GiB-class; actual 6GB VRAM not heavier-verified in prep); C: free ~55.9 GB; no UnrealEditor/LiveCoding/MSBuild/UBT/ShaderCompileWorker processes observed at preflight.
- Read-only neighbors: Game actual head `9058f15d63cf09731f010c7a13bc63494ad06069` with external dirty entries (not used as source, untouched); SAR head `20b3162ca1ce0ee64bca16523cc376f42d8fab24` clean observed; WMS absent. No writes to Game/SAR/WMS/ARS/WGS.

## 3. Prepared isolated host/harness artifacts (source-only, uncompiled, NOT UE PASS)

- Isolated host materialized at `C:/Users/Hasee/Desktop/projekt/SPF-UE-Lab/` from committed template `Unreal/SPF-UE-Lab/` by light script `Tools/prepare_spf_ue_lab.py` (no UE invocation/network). Host manifest `HostManifest.json` SHA-256 `5ff7b1283f746761b9c6c8b467d565493be56f8ab22da4e2c71c92bf7c3d73f4`; 14 template source/config files + 2 exact-byte staged canonical SPF Core files (`Core/include/spf/MatterSeparation.h`, `Core/src/MatterSeparation.cpp`) + `STAGING-MANIFEST.json` + generated manifest header.
- Host project: `SPFUELab.uproject` (Engine 5.8), module `SPFUELab`, `Source/SPFUELabEditor.Target.cs`, Config defaults GameMode `/Script/SPFUELab.SangiusMatterLabGameMode` on engine entry map, optional `ProceduralMeshComponent` plugin enabled. Build.cs enables exceptions for staged canonical SPF core; default SPF build unchanged/offline.
- Prepared adapter `SangiusMatterRuntimeAdapter.h/.cpp`: direct call to staged real `spf::ComputeCut` + `spf::ValidateProposal` (no Python/JSON/mock fallback), identity/staged manifest SHA check, declared SI↔UE mapping (m→cm x100, kg unchanged, inertia kg*m²→kg*cm² x1e4, axes `X_ue=X_spf*100, Y_ue=-Y_spf*100, Z_ue=Z_spf*100`; must be verified against local UE headers at slot run), fragment view/conservation report structs, negative-control injection helpers for tests. Optional backend status correctly reports blocked/no UE build.
- Prepared source-only GameMode `SangiusMatterLabGameMode` (fixture selection, cut/reset, HUD status/M/E/time; publication/collision cooking/readback not verified) and automation tests `SangiusPhysics.Lab.CoreIdentity`, `.CubeCutParity`, `.NegativeControls` (not compiled/run).
- Guarded build script `Tools/build_spf_ue_lab.ps1` refuses without `-OwnerSlotAllocated`; exact build/run/automation commands and screenshot/trace instructions are in `Unreal/SPF-UE-Lab/docs/HOST-BUILD-AND-RUN.md`. Optional backend UE plan in `docs/OPTIONAL_BACKEND_PLAN.md` (R0 scope only, pinned cache, default OFF, no UE link/run yet).

## 4. R1 status matrix (machine-readable in evidence)

| Status | Value | Scope/reason |
|---|---|---|
| SPF_NATIVE_REGRESSION | **PASS** | Native SPF only: 181 Python tests PASS; 72/72 C++ tests Release+Debug PASS |
| UE_BUILD | **BLOCKED_OWNER_SLOT** | No owner slot; source prepared not compiled |
| UE_CORE_PARITY | **BLOCKED_OWNER_SLOT** | Requires UE build/run |
| UE_MATERIAL_INVARIANTS | **BLOCKED_OWNER_SLOT** | Requires UE build/Chaos/collision readback |
| UE_CHAOS_HANDOFF | **BLOCKED_OWNER_SLOT** | Requires UE build/run |
| UE_COLLISION | **BLOCKED_OWNER_SLOT** | Requires UE build/cook/readback |
| UE_REAL_RHI_RUN | **BLOCKED_OWNER_SLOT** | No editor/PIE/D3D12 run |
| UE_INTERACTIVE_DEMO | **BLOCKED_OWNER_SLOT** | No screenshots/recording; source prep only |
| UE_THERMAL | **NOT_RUN** | Secondary; no native thermal run in this host without slot; historical evidence not claimed as current UE run |
| UE_SPH_DIAGNOSTIC | **NOT_RUN** | No verified native callable SPH path; Python/reference only; production SPH OFF |
| UE_UNIFORM_PATCH | **NOT_RUN** | No verified world transition; MIXED_RESOLUTION_UNSUPPORTED/CANDIDATE_ACCEPTANCE unchanged |
| UE_OPTIONAL_BACKEND | **BLOCKED_OWNER_SLOT** | R0 ratified bounded scope but no UE build/link/run; pinned cache prepared for slot |
| UE_PERFORMANCE_MEASURED | **BLOCKED_OWNER_SLOT** | No UE timing/FPS/benchmark samples; UE_SPEEDUP=NOT_MEASURED |
| UE_STABILITY | **BLOCKED_OWNER_SLOT** | No 10–15min repeated cut/reset/teardown run |
| UE_PACKAGE | **NOT_RUN** | Packaged build not attempted |
| SANITIZERS | **PARTIAL** | Historical 4ccfd92 ASan/UBSan-trap PASS listed native TUs/Manifold/adapter/driver/tests only; new UE adapter NOT_RUN/uninstrumented; not extrapolated to UE |
| ISOLATION | **PASS** | Neighbors read-only unchanged; own isolated host; no foreign edits/processes |
| **UE_CORE_RUNTIME_VERIFIED_SCOPED** | **NOT ACHIEVED** | Blocked owner slot; preparation is not runtime PASS |

## 5. Owner decision packet (read-only; separate from R0/R1)

- `Evidence/spf-sar-owner-decision-packet.json` (`058cb9c4...`) + `SPF-SAR-OWNER-DECISION-PACKET-1.md` (`8169f634...`). Built read-only from actual register `Integration/SAR/spf-sar-normative-decision-register-2.json` (`9d21e155...`, unchanged, status `BLOCKED_OWNER_DECISION`, new_pin/new_tag null) and evidence.
- Contains 10 policy decisions (F-02, F-04, F-05, F-06, F-07, F-09, F-10, F-11, F-12, F-13) each with minimal reproducer/observed SPF reference output, exact current clause/fixture, all alternatives, register recommendation + reason, consequences for SPF and SAR, breaking/compatibility, acceptance test; plus separate non-policy defect/clarification items F-01, F-03, F-08. No register modification/new normative pin.

## 6. Evidence / manifest / reproducible commands

- R1 evidence: `Evidence/spf-ue-runtime-validation-1.json` (hash in manifest/commit); manifest `Evidence/spf-ue-runtime-validation-manifest.json` (all SPF + host files SHA-256); host prepare log `Evidence/spf-ue-runtime-validation-host-prepare.json`; R0 evidence `Evidence/spf-ue-runtime-validation-r0-ratification.json`; baseline logs; predeclared spec `Data/Reference/spf_ue_runtime_validation_spec.json`.
- Prepared commands (only slot-authorized ones execute UE): `python -X utf8 Tools/prepare_spf_ue_lab.py`; `powershell -ExecutionPolicy Bypass -File Tools/build_spf_ue_lab.ps1 -OwnerSlotAllocated` (currently blocked/exit 20 without flag); detailed Build.bat/UnrealEditor-Cmd/D3D12 commands in `Unreal/SPF-UE-Lab/docs/HOST-BUILD-AND-RUN.md`.
- Preserved: `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `PRODUCTION_SPH_STEPPING=OFF`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`, `PHYSICAL_CUTTING_LAW=NOT_MODELED`, `UE_SPEEDUP=NOT_MEASURED`, `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `GENERAL_MESH_BACKEND=EXPERIMENTAL`.

## 7. Limits / next bounded step

- Prepared UE adapter/GameMode/automation/mesh publication/collision cooking/readback are **uncompiled and unverified**; source-only preparation cannot be counted as UE build/parity/material/Chaos/collision/RHI/demo/performance/stability/package PASS. Thermal/SPH/uniform patch/hot-fragment had no verified native UE execution path in this prep and remain NOT_RUN; no Python models ported.
- **Next bounded step:** owner explicitly allocates the heavy SPF-UE-Lab build/render slot; then resume R1 execution under the predeclared spec: compile Win64 Editor host, run scoped automation, complete/verify fragment visual+collision publication and readback, real D3D12 interactive map, negative controls, 5+30 staged benchmarks/frametime/bounded 1/10/100 stability run, sanitizer attempt on new adapter where supported, packaged smoke if possible. No production activation/SAR actuator; owner ratification remains PENDING. Do not start another gate.
