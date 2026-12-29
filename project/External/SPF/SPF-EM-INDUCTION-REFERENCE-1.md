# SPF-EM-INDUCTION-REFERENCE-1 — Pack 2 Gate E1 report

**Status: `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED`** (lumped linear quasistatic induction only; no spatial Maxwell solver; no production/UE/Game/SAR integration). E2 `SPF-EM-ELECTROMECHANICAL-COUPLING-1` is gated on this scoped PASS.

- Predecessor baseline: `234866e5a31e3f5b23f6aa35545c8ec2d7501ad4` (Pack 1 Gate C commit; ancestry A `91db8fe92db5d5fcd39862dc76ef542a4a9e359e`, B `8d181cd0975ca89f8368b0898fbaabb07354162c`); SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged; `NEW_SPF_PIN=null`.
- Preflight evidence preserved: `Evidence/spf-em-pack2-preflight.json` + additive baseline test logs; pre-existing Evidence files preserved byte-identically (verify_all run wrapped to snapshot/restore).
- Predeclared spec (created before implementation, `change_log=[]`): `Data/Reference/spf_em_induction_reference_spec.json`, SHA-256 `2dc394edaf9c06cad920e9cbca1268ff176e66a62f6dd03769466825ff6949e3`.
- Evidence: `Evidence/spf-em-induction-reference-1.json`; raw benchmark `Evidence/spf-em-induction-benchmark-raw.json`; corpus `Evidence/spf-em-induction-corpus.json`; native logs `Evidence/spf-em-induction-reference-1-native-{build,release,debug}.log`.

## Scope / SI / sign conventions

Lumped linear quasistatic magnetic circuits: n coupled loops (`max_coils=16`, `max_steps=10000`), flux linkage `lambda_i = sum_j L_ij(t) i_j + lambda_ext_i(t)`, passive terminal voltage `v_i = R_i i_i + d(lambda_i)/dt = R_i i_i + d(L i)_i/dt + d(lambda_ext_i)/dt`, diagonal passive resistance `R_i >= 0`, prescribed external flux `lambda_ext(t)` (constant/ramp/sinusoid, or prescribed motion linear ramp), and affine prescribed inductance `L(t)=L0+t*dLdt` (symmetric, SPD verified at endpoints; convex combination preserves SPD). SI units: s, A, H, ohm, Wb, V, J, rad, rad/s, T, m², m, m/s.

- **Induced emf / open circuit:** `e_ind = -d(lambda_ext)/dt`; open terminal voltage `v_open = d(lambda_ext)/dt = -e_ind` at i=0; open circuit has zero useful power; prescribed motion is still paid by external work (`current=0`, `useful_power=0` declared).
- **Faraday-Lenz / motional helpers:** constant flux -> 0; linear ramp -> constant emf; rotating loop `lambda = N B A cos(theta)`, `theta=theta0+omega t`, `emf = N B A omega sin(theta)`; sliding contour `lambda = sign B L x`, `emf = -sign B L v`; B/turn/orientation sign flips tested.
- **Numerical scheme:** implicit flux-linkage trapezoidal second-order: `(L_{n+1} + dt/2 R) i_{n+1} = (L_n - dt/2 R) i_n + dt/2(v_n+v_{n+1}) - (lambda_ext,n+1 - lambda_ext,n)`; dense partial-pivot solve with residual check; SPD precheck with full symmetric Jacobi eigen (not pairwise-only); no diagonal shifts/clamps; singular PSD/indefinite/nonsymmetric/near-singular/ill-conditioned/nonfinite/overflow typed refusals before mutation.
- **Discrete energy identity:** `W_port + W_ext_field_source_into = Delta Wmag + Q_Joule + W_mech_out_by_field`; `W_port = dt*avg_v·avg_i`; `Q_Joule = dt*sum R_i avg_i^2 >= 0`; `W_ext_field_source_into = -Delta lambda_ext·avg_i` (external time field origin) or 0 (prescribed motion origin); `W_mech_out_by_field = 0.5 i_{n+1}^T (L_{n+1}-L_n) i_n + Delta lambda_ext·avg_i` for prescribed motion (the `Delta lambda` part is 0 for external time field); `W_external_mechanical_input = -W_mech_out_by_field` when motion prescribed; `compensation_J=0`; lossless R=0 yields `Q_Joule=0` exactly and no fictitious numerical dissipation; no double heat count.
- **Excluded:** spatial Maxwell/field mesh, eddy currents, hysteresis/saturation/finite magnets, singular PSD/ideal coupling without constrained solver (refused), free mechanical dynamics (deferred to E2), finite source storage/battery, production integration/SAR/UE coupling. ngspice comparator `NOT_RUN` (not installed); no dependency added.

## Verification (actual)

- **Faraday/motional:** constant flux emf 0; ramp +2 Wb/s -> emf -2 V, open terminal +2 V; -3 Wb/s -> emf +3 V; rotating-loop analytic vs finite difference relative diff `4.97e-11`; B/turn/omega sign reversals flip emf; sliding contour 0.8 T × 0.5 m × 3 m/s -> emf -1.2 V, orientation flip +1.2 V, zero velocity 0; open circuit useful power 0.
- **RL step/decay:** step L=1.5,R=0.6,V=12,i0=0 -> final vs `V/R(1-exp(-RT/L))`; decay vs `i0 exp(-RT/L)`; time constant L/R; refinement dt=0.04/0.02/0.01 errors step `1.53e-4/3.83e-5/9.59e-6 A`, orders `2.00003/2.00001`; decay errors `1.53e-5/3.83e-6/9.59e-7 A`, orders `2.00003/2.00001`; declared order 2 met.
- **Lossless R=0:** constant V/L linear current ramp exact; Q_Joule=0; W_port=Delta Wmag; residual <=1e-9; no fictitious dissipation.
- **Coupled coils:** SPD eigen check matches independent 2×2 analytic eigen; common-mode decay `exp(-t/3)` and differential-mode decay `exp(-t)` at t=1 within 1e-5; permutation invariance; coil orientation sign flip `S=diag(1,-1)` maps currents/flux/energy consistently; full eigen rejects pairwise-only indefinite 3×3 `[[1,.9,.9],[.9,1,-.9],[.9,-.9,1]]` (`|M_ij| <= sqrt(L_i L_j)` holds pairwise but matrix is indefinite).
- **Matrix/protocol refusals:** indefinite, nonsymmetric, singular, near-singular, ill-conditioned, nonfinite, negative R, invalid dt, budget, overflow, endpoint undefined L all typed `REFUSED_*` with no mutation; 12/12 invalid parity matches.
- **Variable L / energy split:** lossless scalar L0=2,dLdt=1,i0=1,T=1 -> final current 2/3 exact, Delta Wmag = -1/3 J, W_mech_out_by_field=+1/3 J, external mechanical input=-1/3 J; variable L + external flux ramp L=2+t, lambda=2t -> final current -2/3 exact analytic within 2e-3; prescribed-motion flux ramp -> W_ext_field=0, W_mech_out_by_field=-2 J, external input=+2 J; per-step/cumulative residual <=1e-9, compensation 0.
- **Thermal staging/state:** Constant heat capacity sink C=10 J/K, L=2,R=1,I0=5, T=2 s -> Q=21.6167 J, T=302.161667 K, one thermal update; replay same request returns idempotent no second update; conflict/stale/invalid dt refused with unchanged state snapshot; failing injected sink returns `REFUSED_THERMAL_SINK_FAILURE` with electrical state/revision/journal unchanged; lossless Q=0 performs zero thermal API calls; existing verified SPF thermal API `CoreThermalSink` (Copper 0.2 kg 300 K) receives 15.8031 J once, API ledger energy-conserved, T=300.088898 K, cumulative heat equals Q.
- **Negative controls:** Lenz sign, mutual sign, missing dL/dt, double heat, free energy, invalid matrix, stale/conflict, sink-failure rollback, negative R all detected (9/9).
- **Seeded differential parity:** seed `20261223`; **40 valid/boundary + 12 typed invalid = 52 cases**; **2277 numeric checks**, **0 mismatches**, 12/12 refusal matches, worst error/tolerance `3.52e-07`; Python repeat semantic exact; C++ driver repeat semantic exact. Modes include RL step, RL decay, lossless R=0, external flux ramp/sinusoid, prescribed motion ramp, variable-L linear, coupled 2-4 coils.
- **Native:** C++17 `Core/include/spf/Induction.h`, `Core/src/Induction.cpp`, `Core/cli/induction_driver.cpp`, `Core/tests/test_induction.cpp`; Release **24/24 PASS**, Debug **24/24 PASS**; MSVC `/W4 /permissive- /utf-8`, CMake Release+Debug, no dependency. Clang-cl ASan compile/run of Electrostatics.cpp+Induction.cpp+test_induction.cpp: **PASS 24/24** (isolated TUs; not full CMake/Python/other TUs; UBSan NOT_RUN/not claimed).
- **Benchmark (CPython trapezoidal reference; 5 warmup + 30 repeats; raw JSON; no UE/FPS claim):**
  - dimension sweep (steps 20, dt 0.01): coils 1/2/4/8 median `1.300/2.097/4.343/15.108 ms`, p95 `2.269/4.531/4.912/16.353 ms`, tracemalloc peak `20,792/22,896/28,320/47,480 B`, max energy residual <=`8.14e-16 J`, deterministic repeat exact.
  - timestep sweep (2 coils, horizon 0.2 s): dt 0.02/0.01/0.005 (steps 10/20/40) median `1.162/2.058/3.766 ms`, p95 `1.212/2.312/4.179 ms`, memory `12,376/22,896/43,280 B`, residual <=`5.24e-16 J`.
  - Environment CPython 3.14 Windows x64; solver residuals reported in entry; no cross-hardware/UE speedup claim.
- **Preflight/defect audit:** baseline 202 Python tests reproduced; native baseline actual `72+22+21+29` (pack label said electrostatics 23; actual rebuilt executable reports 22 PASS/0 FAIL; discrepancy recorded in preflight without altering historical tests/evidence); sign/unit/thermal ledger audit PASS; Boris synchronized uniform-B dt refinement velocity/position/phase orders `~1.994-1.9996` (order ~2), norm/KE drift machine precision (no ~1-order defect; correction not required); DC taxonomy accepts open leaf/no-load voltage branches and independent local-reference components, refuses nonzero open current source as contradictory, zero open current source as singular, no hidden gmin. No baseline code correction required; original evidence preserved.

## Capability matrix / limits

| Capability | Status |
|---|---|
| Lumped RL / Faraday-Lenz / open/motional EMF (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Coupled coils SPD trapezoidal / eigen checks (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Variable-L prescribed-motion/external-flux energy ledger (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| State revision/journal/thermal staging | `REFERENCE_VERIFIED_SCOPED_PYTHON` (uses existing verified SPF thermal sink; C++ stateless parity solver) |
| Spatial Maxwell / eddy / hysteresis / finite magnet | `NOT_IMPLEMENTED` |
| Free mechanical dynamics | `DEFERRED_TO_E2` |
| ngspice comparator | `NOT_RUN_NOT_INSTALLED` |
| Production integration | `NOT_STARTED_OFF` |

Not spatial Maxwell/field solver, not full electrodynamics, not free mechanics (E2), not finite-source storage; no material property inferred from catalogue; no production activation/SAR actuator; UE R1 PARTIAL/inertia mismatch and SAR 2.1 pending decisions preserved. Next gate in Pack 2 is E2 only after this scoped PASS; owner/independent review remains pending.
