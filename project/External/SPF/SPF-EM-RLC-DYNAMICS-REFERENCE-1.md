# SPF-EM-RLC-DYNAMICS-REFERENCE-1 — Pack 4 Gate A report

**Status:** `RLC_REFERENCE=VERIFIED_SCOPED`; `RLC_NATIVE_PARITY=VERIFIED_SCOPED`; `RLC_THERMAL_JOURNAL=VERIFIED_SCOPED_PYTHON`; `RLC_NATIVE_TRANSACTION_PARITY=NOT_CLAIMED`; `RLC_INDEPENDENT_ORACLE=VERIFIED_SCOPED`; `RLC_PERFORMANCE=MEASURED`; `NGSPICE_ORACLE=NOT_RUN_NOT_INSTALLED`. Bounded standalone SPF Gate A only: no production/UE/Game/SAR integration, no arbitrary MNA/DAE/switch/semiconductor/spatial Maxwell support. Owner/independent ratification pending.

## Preflight (Pack 4, preserved additive)

- Baseline `HEAD af586a73a6858f6cfb329c74c43c44a4e804ccf1`, parent `e51d06d87810ad4a5a52370b79f4270be2f920e5`; ancestry to `9af19b1e...`, `8597e7d...`, `234866e...` verified; root `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework`, branch `master`, tracked worktree clean at start.
- Baseline tests reproduced: **231 Python tests OK** (full discovery, no filtering, `Evidence/spf-em-pack4-preflight-python-tests.log`); direct native Release executables actual counts matter 72 + electrostatics 22 + magnetostatics 21 + circuit 29 + induction 24 + electromechanical 27 + eddy 35 + finite_magnet 30 + magnetic_materials 29 = **289/289** (Release+Debug not double-counted as distinct tests; `Evidence/spf-em-pack4-preflight-native.log`).
- Historical tracked Evidence manifest relative baseline `af586a7...`: **184 unchanged / 0 changed / 0 missing / 0 other**, with two pre-existing working-tree CRLF byte differences vs LF git blobs preserved byte-identically by the existing preserving verify wrapper (`Evidence/spf-em-pack4-evidence-manifest.json`).
- Pack 3 local audits: Gate A finite cylinder/cuboid uniform prescribed-M field + fixed-M pair energy/force/torque, near-boundary/pair-gap/overlap/cut-state-transfer refusals, Magpylib NOT_RUN, P1–P4 remediation facts extracted; historical eddy active/idle Python inputs non-identical, native controlled timings ~420–470 ns/loop-step, exact idle candidate documented but default retained, E1 large-step oscillation reproduced (`x=R*dt/L=2.4`: E1 default `-0.181818 A`, exact `+0.181436 A`, safe-domain `R*dt/L<=2` published, default unchanged), P4 metadata recorded. Gate B H/B/M/volume/energy convention audited: `H_int=H_applied-N*M`, `B=mu0(H_int+M)`, energy linear in V, M independent of V, compensation 0; 231 baseline Python and native Release 30+29 reproduced. No baseline model changed; no blocking defect found. `ngspice` not installed (`NOT_RUN_NOT_INSTALLED`); no new dependency.
- SPF-SAR 2.1 pin `433341086bc3736dafd903958c085bda9c60a774`, `NEW_SPF_PIN=null`; prior reports/specs/contracts/materials unchanged.

## Scope / signs / model

- Separate single-source lumped series topologies: **RC** (`R_total>0,C>0`), **RL** (`R_total>0,L>0`), **RLC** (`L>0,C>0,R_total>=0`), with `R_total=R_coil_ohm+R_load_ohm`. Additional topologies/arbitrary MNA/DAE/ideal switches/semiconductors/spatial Maxwell refused `NOT_MODELED`.
- State/sign: RC state `q [C]`, `i=dq/dt [A]`, `v_C=q/C [V]`, `R_total*i+q/C=V_s(t)`; RL state `i [A]`, flux linkage `L*i [Wb]`, `L*di/dt+R_total*i=V_s(t)`; RLC `dq/dt=i`, `L*di/dt=V_s(t)-R_total*i-q/C`. Positive current leaves ideal voltage source positive terminal and charges series storage; `W_source=integral V_s*i dt` positive delivered by source (negative allowed external absorption in Gate A).
- Prescribed ideal voltage source: constant on event-free subintervals; `voltage_initial_V` plus `voltage_events {time_s, voltage_V}` sorted right-continuous; exact interval splitting at event times; q continuous RC/RLC, q and i continuous RLC, i continuous RL; no topology jump/disconnect/arc/contact/severing/impulse; no automatic capacitor discharge or deletion of inductive energy.
- Parameters validated SI: `dt_s ∈ [1e-9,1e6]`, `steps ∈ [1,10000]`, `L ∈ [1e-12,1e6] H`, `C ∈ [1e-12,1e6] F`, `R_coil,R_load ∈ [0,1e12] ohm`, state/voltage/energy bounds declared; nonfinite/negative/budget/event/topology/overflow/residual typed atomic refusals.

## Numerical method / energy

- RC/RL: closed-form exact exponential segment updates with stable `expm1`/small-x series for source work and Joule integral.
- RLC: exact 2x2 state-transition matrix exponential via scaling-and-squaring Taylor (<=32 terms, <=80 squarings; no eigenvalue-subtraction critical singularity); `R=0` exact lossless rotation (`cos/sin`, exact `Q=0`, energy conserved); `R>0` independent `Q_total` from exact 4x4 monomial ODE `(x^2, x*i, i^2, integral i^2)` matrix exponential, using deviations `x=q-C*V`; no hidden damping/gmin/clamp.
- Ledger: `U=0.5*L*i^2+q^2/(2C)`; `W_source` independent source integral; `Q_total=integral R_total*i^2 dt`; `Q_coil=(R_coil/R_total)*Q_total`, `Q_load=(R_load/R_total)*Q_total` (R=0 => both 0); residual `W_source - (Delta U + Q_total)` checked with abs+rel tolerance; `compensation_J=0`; negative source work reflected in RC/RL/RLC.
- Python stateful journal `RLCTransientState`: request-id signature replay idempotent, conflict/stale/invalid atomic, candidate deep-copied thermal sink receives `Q_coil` once if `>0` (constant-C fixture and existing verified `CoreThermalSink` over `spf-core run_thermal`), sink failure rollback leaves state/revision/journal/sink unchanged; `Q_load` and `Q_coil` distinct; lossless/zero-coil-heat no sink call; zero-residual idle shortcut only `q=i=0,V=0` with state preserved.

## Verification (actual per acceptance item)

| ID | Result | Evidence / fact |
|---|---|---|
| A1 RC charge/discharge analytic time constants/events | PASS | 3 analytic cases + exact event split: q/i/Q/source work within 1e-9/1e-10; exact event split q matches composed piecewise exponential |
| A2 RL step/decay analytic + stiff no oscillation | PASS | analytic step/decay/polarity cases; x=2.4 new solver `+0.18143590658 A` exact positive vs E1 default `-0.181818 A` |
| A3 RLC lossless LC resonance/phase/energy | PASS | quarter cycle `q=0,i=-1,Q=0,U=0.5`; 5 cycles long step phase retained; driven lossless `W_source=Delta U,Q=0` |
| A4 RLC under/critical/over analytic | PASS | independent modal closed-form + dense Simpson Q oracle; q/i/U matched 1e-8/1e-9, Q 1e-7/1e-6; critical/over/under energy closure |
| A5 steady DC, polarity reversal, zero source | PASS | DC steady q≈C*V, i≈0; source reversal event flips q/i; zero-source passive decay energy nonincreasing |
| A6 energy ledger independent integrals | PASS | R=0 Q=0 exact; passive discharge DeltaU=-Q; negative source work reflected; residuals <=1e-8; compensation 0 |
| A7 coil/load heat split + existing thermal staging once | PASS | Q_coil=12.273381 J, Q_load=6.136691 J exactly ratio; constant-C T=301.227338 K, deltaU=Q_coil; CoreThermalSink Copper T=300.069031 K cumulative heat matches; load-only/lossless zero sink calls |
| A8 state journal replay/conflict/stale/failure/restart | PASS | replay idempotent no double apply; conflict/stale/invalid refused; injected sink failure leaves snapshot/revision unchanged; fresh state repeats trajectory |
| A9 exact event splits/continuity/refused topology jumps | PASS | internal event single protocol matches sequential split state/work; switch topology refused; boundary event gives 2 exact substeps |
| A10 extreme valid ratios/subdivision invariance | PASS | RC/RL exact 1/2/4 subdivision invariance including tiny/large x; RLC under/critical/extreme dt 1/2/4 refinement within 1e-7 |
| A11 invalid inputs/refusals | PASS | 12/12 seeded typed invalid + extra budget/dt/NaN/Inf/zero L/bad events refused atomically without state fields |
| A12 seeded 40 valid/boundary + 12 invalid parity | PASS | seed 20261228: 52 cases, 2760 numeric checks, 0 mismatches, 12/12 refusal matches, Python/C++ repeat exact, worst error/tolerance 0.0 (bit-consistent double math) |
| A13 negative controls | PASS | 10/10 detected: sign, resistance, capacitor/inductor energy double count, stiff trapezoid oscillation, event jump, E1 not repeated, thermal double apply, replay/conflict/stale/failure, NaN/negative, R0 heat/conservation |
| A14 native Release/Debug + sanitizer honest | PASS | MSVC Release **30/30**, Debug **30/30**; isolated clang-cl **ASan PASS 30/30**, **UBSan NOT_RUN** (compile unavailable, exact coverage/reason recorded; not false PASS) |
| A15 benchmark stages raw | PASS | native in-process Release 26 cases, Python 13 stages, CLI subprocess separately measured; 5 warmup + 30 repeats; raw p50/p95/p99/max/MAD/checksums/work counts/memory methods in `Evidence/spf-em-rlc-dynamics-benchmark-raw.json` |
| A16 isolation/archive/historical evidence | PASS | baseline read-only audit; 184/184 tracked Evidence unchanged; pre-existing Evidence preserved; precommit archive extracted twice byte-identical; no UE/Game/SAR changes |

- **Native tests:** 30 checks per configuration (same tests counted once; Release+Debug not counted as distinct test cases). **ASan isolated coverage:** `Electrostatics.cpp + RLC.cpp + ThermalMaterial.cpp + MaterialCsv.cpp + ThermalSnapshot.cpp + Core/tests/test_rlc.cpp`; not full CMake/Python/fuzzing.
- **Independent oracle vs parity:** analytic/modal/Simpson oracles are independent Python computations; C++ driver parity is differential numerical parity, not physical validation by itself.

## Measured performance (5 warmup + 30 repeats; wall ms per invocation; raw samples in raw benchmark)

Native C++17 Release in-process (no process startup/JSON/Python/logging):
- RC active 5 steps 1/10/100/1000 circuits: p50 `0.0029 / 0.0309 / 0.2892 / 2.0918 ms`; p95 `0.0172 / 0.0587 / 0.3833 / 2.9633`; max `0.0223 / 0.0614 / 0.3892 / 3.2422`; 5/50/500/5000 work substeps/calls.
- RL long-step decay 1/10/100/1000 circuits: p50 `0.0016 / 0.0154 / 0.1520 / 1.7231 ms`; p95 `0.0017 / 0.0157 / 0.1647 / 2.8235`; max `0.0017 / 0.0158 / 0.1687 / 2.9111`.
- RLC underdamped active 1/10/100/1000 circuits: p50 `0.0975 / 0.8798 / 9.3121 / 100.1376 ms`; p95 `0.1348 / 0.9264 / 15.245 / 172.8025`; max `0.1429 / 0.9527 / 15.5068 / 176.9266`.
- RLC lossless oscillation 1/10/100/1000 circuits: p50 `0.0014 / 0.0129 / 0.1379 / 1.4059 ms`; p95 `0.0021 / 0.0176 / 0.1527 / 2.0889`; max `0.0022 / 0.0182 / 0.1669 / 2.1903`; exact Q=0.
- Idle zero-residual no-op 1/10/100/1000 circuits: p50 `0.0015 / 0.0147 / 0.1545 / 1.4098 ms`; p95 `0.0016 / 0.022 / 0.1632 / 2.0968`; max `0.0017 / 0.0221 / 0.1687 / 2.6353`; zero-state branch only.
- Long single-step decay p50 `0.0004 ms`; lossless long step p50 `0.0004 ms`; thermal apply-only 1/10/100/1000 loops p50 `0.0006 / 0.0062 / 0.0619 / 0.6828 ms` (existing verified thermal API, init outside timed region).
- Native harness records Windows working/peak set bytes before/after, MSVC 1951, single thread, checksum consumed, `allocation_counter=NOT_MEASURED_STDLIB`. Actual raw values are in JSON.
- Python reference stages: validation `0.0085 ms`; RC active 5 steps `0.0538 ms`; RL long-step decay `0.0271 ms`; RLC active 4 steps `1.6401 ms`; RLC lossless 4 steps `0.0423 ms`; idle zero-no-op `0.0441 ms`; RC batch 1/10/100/1000 circuits `0.0517 / 0.5181 / 5.0933 / 64.225 ms`; RLC batch 1/10/100 `1.4897 / 17.4319 / 147.2882 ms`; tracemalloc peaks in raw JSON.
- CLI subprocess startup+JSON single protocol p50 `181.5149 ms`, p95 `238.1769`, max `274.3501` (Python process startup includes interpreter import; not kernel latency; memory not measured for subprocess).
- Complexity: RC/RL O(1) per event-free subsegment; RLC O(1) bounded 2x2/4x4 matrix exponential; state Python-only; no UE/FPS claim (`UE_SPEEDUP=NOT_MEASURED`).

## Capability matrix / preserved flags

| Capability | Status |
|---|---|
| RC/RL/RLC transient Python+C++ numeric kernel | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Lossless R=0 LC | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Python state journal + existing thermal staging | `VERIFIED_SCOPED_PYTHON` |
| Native stateful transaction parity | `NOT_CLAIMED` (stateless C++ kernel + native thermal application test only) |
| Independent analytic/oracle | `VERIFIED_SCOPED` |
| ngspice independent oracle | `NOT_RUN_NOT_INSTALLED` |
| Arbitrary MNA/DAE/switches/semiconductors/spatial Maxwell | `NOT_MODELED` |
| Production integration | `NOT_STARTED_OFF` |

Preserved: `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`, `PRODUCTION_SPH_STEPPING=OFF`, `MIXED_RESOLUTION_SUPPORT=MIXED_RESOLUTION_UNSUPPORTED`, `PHYSICAL_CUTTING_LAW=NOT_MODELED`, `UE_SPEEDUP=NOT_MEASURED`, `ACTUATOR_GRANT=NONE_IN_THIS_GATE`, `automatic_actuator=false`, `SAR_SCHEMA_MATCH=false`, `SAR_migration=PARTIAL`, `runtime_integration=false`, `GENERAL_MESH_BACKEND=EXPERIMENTAL`; UE R1 PARTIAL and `UE_CORE_RUNTIME_VERIFIED_SCOPED` not awarded; SPF-SAR-2.1 pin unchanged `4333410...`, `NEW_SPF_PIN=null`.

## Limitations / next

Excluded: arbitrary graph/MNA/DAE, ideal switches/semiconductors/arcs/contacts/severing, spatial Maxwell/waves/radiation, catalog electrical/magnetic parameter inference, native stateful transaction parity, UE integration. Stiffness handled by exact analytic/matrix branch within declared finite bounds; extreme overflow refused typed. Gate B finite energy storage is separate next gate; do not start beyond authorized pack sequence.
