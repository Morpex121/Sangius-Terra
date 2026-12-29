# SPF-UE-RUNTIME-VALIDATION-1 — R0 LIMITED-SCOPE RATIFICATION

**Status: `R0_SCOPE_RATIFIED_LOCAL`** (local, limited, non-production; separate from R1 UE validation verdict).
Authorization input: owner-supplied `SPF-UE-RUNTIME-VALIDATION-1-R1.txt` (hash in evidence).

## Verified pin / provenance / results

- SPF HEAD exact: `4ccfd92a27baabb7b06f8727b4ebc393cb555c4f` (SPF-MATTER-SEPARATION-BACKEND-HOMOGENEOUS-ADOPTION-1), branch `master`, tracked tree clean; parent `24e374c61c820c9981347816f2cad64aa5a8f73e`; required ancestor `1ab0891f5d283de2558ee5433e92333a82b0bde7` verified.
- Canonical SPF-SAR-2.1 pin unchanged: `433341086bc3736dafd903958c085bda9c60a774` / `spf-sar-contract-v2.1`; `NEW_SPF_PIN=null`; no normative publication or SAR remediation.
- Adoption spec SHA-256 `2fa7c2f5...`; adoption evidence SHA-256 `a11985b850b06da2853fbfc24c518a4fbfea06eb7d6bcd592a71001988fc8c37`; all 15 artifact hashes match committed adoption evidence; pinned Manifold cache archive/license/AUTHORS hashes verified; optional evidence status `BACKEND_HOMOGENEOUS_ADOPTION_READY_LOCAL`, all checks pass, 6-item issue ledger present.
- Baseline reproduced: **181 Python tests PASS** (`Evidence/spf-ue-runtime-validation-baseline-python-tests.log`), **72 native tests PASS Release** and **72 PASS Debug** (`Evidence/spf-ue-runtime-validation-baseline-native-release.log`, `...debug.log`).

## Ratified scope (strictly from commit 4ccfd92)

- Closed valid oriented general triangle mesh within predeclared adoption budgets; convex single-component fast path unchanged; convex piecewise scope preserved.
- Homogeneous constant-state rigid material only; flat plane no kerf; geometry adapter + SPF boundary homogeneous physical transfer; `compensation_J=0`, `PHYSICAL_CUTTING_LAW=NOT_MODELED`.
- Heterogeneous non-convex physical transfer remains **NOT ratified** and explicitly `REFUSED_HETEROGENEOUS_VOLUME_TRANSFER_UNPROVEN`.
- Default backend OFF, offline, pinned verified local cache only, no mandatory/vendored dependency, no CGAL/GPL.
- Test-only isolated UE harness R1 only; **not production activation**; `GENERAL_MESH_BACKEND=EXPERIMENTAL` outside bounded scope; `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `PRODUCTION_SPH_STEPPING=OFF`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `SAR_migration=PARTIAL`, `SAR_SCHEMA_MATCH=false`, `runtime_integration=false`.
- No UE heavy build/editor/PIE/D3D12/benchmark was run in R0. Owner slot for heavy work is **BLOCKED_OWNER_SLOT** until separately allocated.

Evidence: `Evidence/spf-ue-runtime-validation-r0-ratification.json`; runner: `Tools/run_spf_ue_runtime_validation_r0_gate.py`.
