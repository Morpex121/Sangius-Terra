# SPF-MAGNETOSTATIC-REFERENCE-1 — Gate B report

**Status: `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED`** (separate capability matrix per model; not blanket MAGNETISM PASS; no production/UE/Game/SAR integration).

- Baseline commit: `91db8fe92db5d5fcd39862dc76ef542a4a9e359e` (Gate A commit; parent `2e1223852a0838055bff9133cf60bbcff97e5e7b`); SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged, `NEW_SPF_PIN=null`.
- Predeclared spec (created before implementation, `change_log=[]`): `Data/Reference/spf_magnetostatic_reference_spec.json`, SHA-256 `f9838420c9db36533ee931f241fe2ff15c328bbe2a0a5328b25f8c8989d78d6e`.
- Evidence: `Evidence/spf-magnetostatic-reference-1.json`; raw benchmark: `Evidence/spf-magnetostatic-benchmark-raw.json`; seeded corpus: `Evidence/spf-magnetostatic-corpus.json`; shared scout: `Evidence/spf-em-technology-scout.json`.

## Scope / conventions

SI units: m, A, A m², T, H/m, N, N m, J, Wb, H. Vacuum convention `mu0 = 4*pi*1e-7 H/m` exactly declared (CODATA measured uncertainty not modeled).

- **Ideal point dipoles (far-field only):** fixed moment in body coordinates, proper rotation `R` (`R^T R=I`, det=+1 within 1e-9), world moment `m=R m_body`; `B(r)=mu0/(4π)[3(m·rhat)rhat - m]/r^3`. Query/source separation must exceed `near_field_radius_m` (default 1e-6 m) and, when `characteristic_size_m>0`, exceed `5*size` (`REFUSED_NEAR_FIELD_DIPOLE_VALIDITY`), never clipped.
- **Pair energy/force/torque:** `U=-m_i·B_j(r_i)` symmetric; `F=grad(m_i·B_j)` with analytic field gradient; intrinsic `tau_i=m_i×B_ext`; total torque about origin = intrinsic + orbital `r×F`; closed pair net force zero and total torque zero. No monopoles/scalar "magnet strength"; no finite cuboid/cylinder field.
- **Closed finite polyline current loops:** steady current `I` A, implicit closing edge, analytic straight-segment Biot-Savart formula; query within `wire_radius_m` of any segment/vertex refused `REFUSED_INSIDE_WIRE_OR_SINGULAR`; zero-length/open/degenerate loop refused; vector area moment `m=(I/2)Σ r_i×r_{i+1}`; circular-loop helper with center/axis and right-hand normal. Far-field convergence to dipole checked; not finite-wire-radius near field.
- **Uniform field:** `tau=m×B`, `U=-m·B`; orientation/rotation work by external agent `Delta U`; prescribed field is external authority open system.
- **Weak linear induced dipole:** explicit fixture only `alpha_m = V chi/(1+N chi)` sphere `N=1/3`, `abs(chi)<=0.1`; `m_ind=alpha_m H_ext=alpha_m B_ext/mu0`; `U=-1/2 m_ind·B_ext`; `F=(alpha_m/(2 mu0)) grad(|B|^2)`. Saturation/linear limit refusal when `|H|>max_abs_H`; hysteresis/ferromagnetic fixture with remanence/coercivity refused `REFUSED_NONLINEAR_HYSTERESIS_UNSUPPORTED`; mutual coupled induced moments refused. Material catalogue audit: 5286 rows, no verified SI mu/chi/remanence/coercivity columns, 114 `paramagnetic` boolean tag rows only, `magic_cond` is game stat not permeability; **no metals inferred ferromagnetic**, explicit fixtures separate.
- **Geometry/source probes:** uniform magnetization `m=M V` additive under volume-conserving split; separated half field/pair energy depends on geometry and is not constant; field energy not conserved as state function across arbitrary cuts (`compensation_J=0`, production cutting law NOT_MODELED); magnetic state in existing matter-separation state explicitly refused transfer rather than lost. Linear inductance held-current coenergy `W'=1/2 L I²` / held-flux `W=λ²/(2L)` both give same force; supplied electrical work at fixed current `I² dL/dx` vs zero at fixed flux with energy balance; no free energy from field switching.
- **Optional Lorentz/Boris test particle:** Python reference only, uniform prescribed E/B, B-only rotation preserves `|v|` (no magnetic work); gyro-radius/period and dt convergence checked; no backreaction/radiation claim; no C++ parity claimed.

## Implementation

- Python reference `Core/python/spf/magnetostatics.py` + suite `Core/python/spf/magnetostatics_suite.py`; deterministic ID ordering; stale-revision model guard; atomic typed refusals.
- C++17 typed fast path `Core/include/spf/Magnetostatics.h`, `Core/src/Magnetostatics.cpp`, line-protocol driver `Core/cli/magnetostatics_driver.cpp`, native tests `Core/tests/test_magnetostatics.cpp` (21/21 PASS, `/W4 /permissive- /utf-8`), built offline via additive `Tools/build_em_core.ps1` (prior `Tools/build_core.ps1` untouched).
- Gate runner `Tools/run_magnetostatic_gate.py`; tests `Tests/test_magnetostatics.py`; allowlisted CLI/MCP suite `magnetostatic_reference` (MCP tool count unchanged 21).

## Verification (actual)

- Analytic oracles / finite differences / guards: axial/equatorial/inverse-cube dipole; loop on-axis vs circular formula (N=128 relative error 2.81e-4, tolerance 2e-3), loop center, loop superposition, polygon area moment; far-field errors at 10a/20a/50a = 1.4809e-2 / 3.7368e-3 / 5.9946e-4 (max at 50a <=1e-3; decay >=4 vs 10a and 20a); attraction/repulsion polarity (coaxial parallel attract, anti repel, side-by-side opposite); body-frame rotation, permutation, rigid transform covariance; uniform torque sign/energy/orientation work; pair force vs -grad U and torque vs orientation derivative; closed pair and 3-dipole force/torque balance (intrinsic alone nonzero, orbital contributes); near-source/far-field/wire/invalid rotation/invalid loop/nonfinite/budget refusals; induced paramagnetic attraction/diamagnetic repulsion, energy convention, force vs -grad U, nonmagnetic zero, linear limit/hysteresis/mutual refusal; material fixture audit; geometry split/moment/field-energy/state-transfer refusal; held-current/held-flux energy balances; Boris KE drift <=1.98e-15, velocity error 5.039/1.261/0.315 m/s at 64/128/256 steps (ratio ~4), max distance from start 1999.998/1999.9999/1999.99999 m vs 2*r_L=2000 m. All 18 acceptance-matrix items PASS.
- Seeded differential corpus seed `20261221`: 36 cases (32 valid, 4 refusal), 300 numeric checks, 4/4 refusal matches, **0 mismatches**, worst error/tolerance ratio `1.69e-12`; Python repeat semantic exact; C++ driver repeat semantic exact.
- Negative controls: 15/15 detected (field/force/energy mutations, coincidence, far-field size, wire, invalid rotation, duplicate ID, nonfinite, budget, hysteresis, mutual induced, stale revision, atomic no-partial fields, magnetic state transfer).
- Benchmark (CPython reference direct calls; 2 warmup + 5 repeats; raw values in raw JSON; `UE_SPEEDUP=NOT_MEASURED`; no GPU/FPS claim):
  - Dipole pair energy/forces N=16: median 3.643 ms (p95 3.778); N=64: 54.788 ms (p95 55.341); N=128: 225.731 ms (p95 240.851); tracemalloc peak pair N=16/64/128 = 13,560 / 64,152 / 142,112 B.
  - Loop field segments 16/64/128: 0.1233 / 0.4704 / 0.9669 ms median (p95 0.1310 / 0.4956 / 0.9732); induced single-dipole force 0.0619 ms (p95 0.0632).
- Workspace read-only audit in evidence; only SPF owned additive/status/evidence files modified; Game/SAR/WMS/SPF-UE-Lab untouched; no UE/UBT/editor/GPU-heavy execution.

## Separate capability matrix (no blanket MAGNETISM PASS)

| Model | Status |
|---|---|
| Dipole field / pairs / torques / energy (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` for ideal point dipoles far-field only |
| Closed polyline loop field + far-field moment (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` for analytic segment Biot-Savart outside wire radius |
| Weak linear induced dipole in prescribed field (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` single explicit fixture, weak linear limit |
| Linear inductance held-current/held-flux convention (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Uniform magnetization moment/split field-energy/state transfer probe | `REFERENCE_PROBE_ONLY` (Python) |
| Boris uniform-field Lorentz test particle | `PYTHON_REFERENCE_ONLY_OPTIONAL` (no C++ parity) |
| Finite permanent magnets (cuboid/cylinder) | `NOT_IMPLEMENTED` |
| Nonlinear/hysteresis/saturation material model | `UNSUPPORTED_REFUSED` |
| Mutual induced moments | `UNSUPPORTED_REFUSED` |
| Magpylib external comparison | `NOT_RUN_NOT_INSTALLED` |

## Limitations / next decision

Not full magnetism/electrodynamics; no finite-magnet near field, hysteresis, mutual induction, induction/Faraday/RLC or production cutting-law/magnetic-state transfer. No material catalogue magnetic property invented; explicit fixtures only. Next bounded work is Gate C `SPF-DC-CIRCUIT-ELECTROTHERMAL-1`; owner/independent review remains pending.
