# SPF-ELECTROSTATIC-REFERENCE-1 — Gate A report

**Status: `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED`** (standalone SPF only; no production/UE/Game/SAR integration).

- Baseline commit: `2e1223852a0838055bff9133cf60bbcff97e5e7b` (verified HEAD before this gate; SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged; `NEW_SPF_PIN=null`).
- Predeclared spec (created before implementation, `change_log=[]`): `Data/Reference/spf_electrostatic_reference_spec.json`, SHA-256 `af9388d4342dbfdb35f3c1066461defd8b9ee0198b4a08f268aeac83d56512f2`.
- Evidence: `Evidence/spf-electrostatic-reference-1.json`; raw benchmark: `Evidence/spf-electrostatic-benchmark-raw.json`; seeded corpus: `Evidence/spf-electrostatic-corpus.json`.

## Physical scope / assumptions

Stationary point charges separated by more than declared `near_field_radius_m` (default `1e-6 m`) in vacuum or homogeneous linear isotropic dielectric of declared positive `epsilon_r`. SI units only: positions m, charge C, potential V = J/C, E V/m = N/C, force N, energy/work J, permittivity F/m.

- Potential gauge `phi(|r|->infinity)=0`; `k = 1/(4*pi*epsilon0*epsilon_r)` with declared `epsilon0 = 8.8541878128e-12 F/m` (CODATA 2018 convention).
- `E(r) = sum k q_i (r-r_i)/|r-r_i|^3`; pair force `F_i = sum_{j!=i} k q_i q_j (r_i-r_j)/|r_i-r_j|^3` (self excluded); pair energy `U = sum_{i<j} k q_i q_j/r_ij`; per-charge `phi_due_to_others`, `q_i phi_i = 2 U_i` share; total `sum q_i phi_i = 2U`.
- Work: for fixed prescribed external sources, field work `W = q(phi(start)-phi(end))` (path-independent), external-agent work `-W`; isolated pair `W_field = U_start - U_end` with declared closed bookkeeping; `compensation_J=0`; externally maintained fields are open authority, not free energy.
- Coincidence / near-field (`<= near_field_radius_m`) explicitly refused `REFUSED_NEAR_FIELD_OR_COINCIDENT`, never clipped. Also refused: nonfinite values, duplicate/empty IDs, invalid epsilon, budget exceeded (`max_sources=2048`), stale revision, unknown source ID. Atomic typed results with no partial values.
- Unsupported: conductors/surface charge redistribution, breakdown/ionization, radiation/retardation, self-force/self-energy, nonlinear/anisotropic/inhomogeneous media, finite-size regularization, production SPH/UE/Game/SAR integration. No claim of full electromagnetism.

## Implementation

- Independent Python reference: `Core/python/spf/electrostatics.py` + acceptance/parity/benchmark suite `Core/python/spf/electrostatics_suite.py`; deterministic API sorted by source ID; immutable `ElectrostaticModel` revision guard.
- Native C++17 typed fast path: `Core/include/spf/Electrostatics.h`, `Core/src/Electrostatics.cpp`, line-protocol test driver `Core/cli/electrostatics_driver.cpp`, native tests `Core/tests/test_electrostatics.cpp` (23/23 PASS, MSVC `/W4 /permissive- /utf-8`). Added to default offline CMake/build (no new dependency).
- Gate runner: `Tools/run_electrostatics_gate.py`; tests: `Tests/test_electrostatics.py`; allowlisted CLI/MCP suite `electrostatic_reference` (MCP tool count unchanged 21).

## Verification (actual)

- Independent analytic oracles + finite differences: opposite/same/zero charges, inverse-square scaling, potential gradient `E=-grad phi`, force `F=-grad U`, path work equals `q*Delta phi` and numerical line integral, permutation invariance, rigid translation/rotation covariance, superposition, symmetric cancellation, action-reaction, dielectric scaling, analytic 2- and 3-charge closed forms, extreme finite + NaN/Inf/budget guards, fixed-external vs isolated-pair work accounting, no self terms. All 14 acceptance-matrix items PASS.
- Seeded differential corpus seed `20261220`: 40 cases (34 valid, 6 refusal), 162 numeric checks, 6/6 refusal matches, **0 mismatches**, worst error/tolerance ratio `4.06e-06`; Python repeat semantic exact; C++ driver repeat bitwise identical.
- Negative controls: 12/12 detected (`force_sign_mutation`, `energy_shift`, `missed_dielectric_scaling`, source coincidence, near query, duplicate ID, unknown source, nonfinite, nonpositive epsilon, budget exceeded, stale revision, atomic refusal no partial value).
- Benchmark (CPython direct reference over prevalidated immutable model; 2 warmup + 5 repeats; raw values in raw JSON; no UE/GPU/FPS claim, `UE_SPEEDUP=NOT_MEASURED`):
  - N=16: potential+field queries at 16 points median 0.469 ms (p95 0.611); pair energy median 0.165 ms (p95 0.166); net forces median 0.161 ms (p95 0.164); tracemalloc peak pair call 4,288 B.
  - N=128: 25.632 ms (p95 26.328); 9.460 ms (p95 9.684); 9.865 ms (p95 12.893); peak 54,392 B.
  - N=512: 411.176 ms (p95 426.366); 152.217 ms (p95 157.396); 150.914 ms (p95 156.081); peak 237,688 B.
  - Quadratic growth ~16x per 4x N confirms direct O(N^2) scope; no spatial trees/FMM/cutoff approximation implemented.
- Technology scout (pack D): `Evidence/spf-em-technology-scout.json` records observed public docs/licenses for Magpylib 6.3.0 (BSD-2-Clause, deps numpy/scipy/matplotlib/plotly; not installed), MFEM miniapps (BSD-3-Clause LICENSE observed; not installed/built), FEMM 4.2 (Aladdin Free Public License restrictions; no embedding/copying; not installed), ngspice manual v47 (modified BSD-3-Clause with exceptions; not installed), Eigen 5.0.1 (MPL-2.0; header-only C++14; not needed), COMSOL 6.3 quasistatic applicability note (commercial docs; scope distinction only). No external code/dependency added; no unavailable comparator claimed.
- Workspace read-only audit recorded in evidence; only SPF owned additive files touched; Game/SAR/WMS/SPF-UE-Lab not modified; no UE/UBT/editor/GPU-heavy execution.

## Limitations / next decision

Scoped reference + native parity only for the declared electrostatic point-charge model. Not a conductor/finite-size/dielectric-breakdown model, not electrodynamics, not production integration. Next bounded work is Gate B `SPF-MAGNETOSTATIC-REFERENCE-1` per pack; owner/independent review remains pending.
