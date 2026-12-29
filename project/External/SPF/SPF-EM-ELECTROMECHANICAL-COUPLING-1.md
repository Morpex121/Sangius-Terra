# SPF-EM-ELECTROMECHANICAL-COUPLING-1 — Pack 2 Gate E2 report

**Status: `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED`** (bounded one-loop/one-mechanical-coordinate reversible coupling; no arbitrary machines/field mesh/saturation; no production/UE/Game/SAR integration). E1 `SPF-EM-INDUCTION-REFERENCE-1` remains preserved at `b39f27c0c37795adabb5c777b17a610708d13a53` and was prerequisite for this gate.

- Predecessor baseline: `b39f27c0c37795adabb5c777b17a610708d13a53` (E1); ancestry `234866e5a31e3f5b23f6aa35545c8ec2d7501ad4` (Pack 1 Gate C); SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged; `NEW_SPF_PIN=null`.
- Predeclared spec (created before implementation, `change_log=[]`): `Data/Reference/spf_em_electromechanical_coupling_spec.json`, SHA-256 `f70321445422bb0b2de6b8b7468d2e8744f0d570d501fbfb32c30982a897a987`.
- Evidence: `Evidence/spf-em-electromechanical-coupling-1.json`; raw benchmark `Evidence/spf-em-electromechanical-benchmark-raw.json`; corpus `Evidence/spf-em-electromechanical-corpus.json`; native logs `Evidence/spf-em-electromechanical-coupling-1-native-{build,release,debug}.log`.
- Pre-existing Evidence files (Pack 1, preflight, E1) preserved byte-identically via preserving verify_all wrapper; preflight `Evidence/spf-em-pack2-preflight.json` preserved.

## Scope / SI / signs

One lumped electrical loop coupled to one mechanical coordinate `q` (rotation angle `theta` rad or translation `x` m), finite generalized inertia/mass `M`, constant/smooth SPD `L(q)`, prescribed smooth external flux `lambda_ext(q)`, explicit static external field reservoir/anchored holder.

- Rotation: `L(q)=L0+L1 cos q`, `lambda_ext(q)=lambda_pm cos q`, derivatives `L'=-L1 sin q`, `lambda'=-lambda_pm sin q`; require `L0-|L1| >= 1e-12 H`.
- Translation: `L(q)=L0+L_q q`, `lambda_ext(q)=k_flux q`; require `L(q)>0` on declared `[q_min,q_max]`.
- Electrical: `lambda=L(q)i+lambda_ext(q)`; `v_applied = (R_coil+R_load) i + d(lambda)/dt`; `i_dot = [v_applied - R_total i - (L' i + lambda') v]/L(q)`. Open circuit separately: `i=0`, `v_open=d(lambda_ext)/dt=-emf`, useful power 0.
- Electromagnetic generalized force (one law for motor/generator): `F_em(q,i) = 0.5 i^2 L'(q) + i lambda_ext'(q)`; explicitly prescribed static external field/anchored holder; reciprocal motional EMF term `(L' i + lambda') v` in electrical equation; no independent torque without counter-EMF.
- Free mechanics: `M v_dot = F_em + F_ext`, `F_ext=F_const - b v`, `q_dot=v`; prescribed mode constant speed `v_prescribed`, q(t)=q0+v_pres t, actuator/constraint reaction explicit external.
- Energy ledger: `W_source + W_external_mechanical_work_input = Delta Wmag + Delta K + Q_coil + Q_load`; for prescribed mode external input = `Delta K - W_em_mech`; `Q_coil=integral R_coil i²`, `Q_load=integral R_load i²`; `compensation_J=0`. Load dissipation is recorded separately and NOT double-counted into coil thermal sink; coil heat `Q_coil` staged once per accepted request to existing verified thermal sink; `Q_load` not applied to coil sink.
- Momentum/angular ledger: free mode `Delta(Mv)=integral(F_em+F_ext)dt`; prescribed constraint/actuator impulse explicit `-integral F_em dt`; anchored field holder reaction `-integral F_em dt` explicit external; `closed_isolated_system=false`, no isolated total angular momentum conservation claimed.
- Numerical scheme: classical explicit RK4 with augmented quadrature states (`Q_coil,Q_load,W_source,W_mech_ext,W_em_mech,impulse_em,impulse_ext`); declared order 4; predeclared bounds: `dt<=0.05 s`, electrical CFL `dt R_total/L_min <=0.2`, coordinate step `dt*|v|<=0.05`, speed `v_max`, q bounds, current/energy bounds, finite SPD; violations typed atomic refusals; no clamps/hidden losses; residual tolerance `1e-5 J + 1e-6*scale`.
- Excluded: arbitrary machines/gears/contacts/field meshes/saturation/hysteresis/Curtin; finite battery/source storage `NOT_MODELED` (ideal voltage source explicit external authority); spatial Maxwell/eddy/radiation/waves; production integration/SAR/UE coupling; material magnetic parameter inference.

## Verification (actual)

- **Open circuit:** prescribed rotation sinusoidal emf analytic `0.5 sin(theta) omega` signs at `t=0` (emf 0) and `t=0.3 s` (q=1.5 rad); lambda/turn/omega sign flips; translation linear `emf=-k_flux v`; terminal open `v_open=-emf`; current 0/useful power 0.
- **Prescribed loaded generator:** actuator input 1.5954 J > 0 pays Q_coil 0.2300 J + Q_load 1.1501 J + Delta Wmag 0.2152 J; energy residual `-1.23e-8 J` <= tolerance; momentum residual <=1e-8; holder reaction explicit; no free energy.
- **Free rotor generator:** coasting with initial K=2.5 J loses kinetic energy to Q_coil+Q_load and magnetic energy (`Delta Wmag+Delta K+Q=0` within tolerance; source/external input zero); driven case external mechanical input positive; energy residual <=1e-4; momentum balance residual ~1e-17.
- **Motor quadrant/sign reversal:** positive source voltage drives current and torque; source work >0 pays K+Q+Delta Wmag; source sign reversal reverses current/torque, source still pays losses/K with external load work; energy residual <=1e-4.
- **Lossless closed system:** R=0/Source=0/F_ext=0 free rotor conserves Wmag+K to ~1e-4 (actual residual ~1e-12), Q=0, no fictitious dissipation, no energy gain; compensation 0.
- **Dynamic rotor/slider:** finite K/mass, zero-coupling mechanical decoupling exact velocity/K; resisting load verified; independent separately-coded high-resolution RK4 oracle at `h=0.00025 s` for rotation free dynamic case; q errors at dt 0.02/0.01/0.005 s are `1.11e-8/7.15e-10/4.53e-11`, observed orders `3.958/3.981` (>=3.5 declared); translation coasting generator energy ledger.
- **Reciprocity:** finite-difference coenergy gradient matches `F_em` (`-0.425740424914` vs `-0.425740424940`); fixed-flux variable-L `-dW/dq` matches `0.5 i² L'`; translation back-EMF/force power equality `i(k v) = (i k)v` exact.
- **Axis/loop sign invariance:** combined coordinate-axis reversal + loop orientation transformation maps q/v/current signs and leaves Q/W_source/energy invariant; loop-only orientation flip leaves mechanical trajectory and energy, flips current; anchored holder reaction `-impulse_em` explicit; no isolated momentum claim.
- **Bounds/refusals:** 12/12 invalid controls typed atomic (q out of bounds, speed limit, dt max, electrical CFL, coordinate step limit, zero inertia, negative R, nonpositive L rotation/translation, nonfinite dt, budget, overflow); no partial state fields.
- **Thermal state coupling:** Constant-C fixture C=10 J/K: prescribed generator Q_coil=0.230021 J applied once -> delta internal energy = Q_coil, T after 300.023002 K; Q_load=1.150106 J NOT in coil sink; thermal balance residual <=1e-9; replay idempotent no second update; conflict/stale/invalid dt no state change; failing injected sink returns `REFUSED_THERMAL_SINK_FAILURE` with electrical/mechanical/revision/journal state unchanged; existing verified `CoreThermalSink` (Copper 0.2 kg 300 K) API energy-conserved, T=300.001312 K, cumulative heat equals Q_coil, API calls once per accepted request.
- **Negative controls:** wrong torque sign, wrong back-EMF sign, double heat, load heat into coil sink, free energy, stale/replay/conflict, sink failure rollback, invalid params all detected.
- **Seeded differential parity:** seed `20261224`; **40 valid/boundary + 12 typed invalid = 52 cases**; **9220 numeric checks**, **0 mismatches**, 12/12 refusal matches; Python repeat semantic exact; C++ driver repeat semantic exact; min error/tolerance ratio worst 0.0 (double identical within checks; state fields all compared).
- **Native:** C++17 `Core/include/spf/Electromechanical.h`, `Core/src/Electromechanical.cpp`, `Core/cli/electromechanical_driver.cpp`, `Core/tests/test_electromechanical.cpp`; Release **27/27 PASS**, Debug **27/27 PASS**; MSVC `/W4 /permissive- /utf-8`; isolated clang-cl ASan compile/run of Electrostatics.cpp+Electromechanical.cpp+existing thermal TUs+test **PASS 27/27** (scope exact TUs; UBSan not attempted/claimed). C++ native thermal coupling applies Q_coil to existing `FThermalSession`/`ApplyThermalEnergy` and confirms load heat separate.
- **Benchmark (CPython augmented RK4; 5 warmup + 30 repeats; raw JSON; no UE/FPS claim):**
  - step sweep rotation_free_generator dt=0.005: steps 20/80/320 median `0.484/1.910/7.820 ms`, p95 `0.547/2.052/9.099 ms`, tracemalloc peak `27,216/99,952/405,392 B`, max energy residual <=`2.53e-10 J`, deterministic repeat exact.
  - timestep sweep horizon 0.2 s: dt 0.02/0.01/0.005 (steps 10/20/40) median `0.262/0.453/0.978 ms`, p95 `0.322/0.725/1.160 ms`, memory `15,152/27,216/51,344 B`, residual <=`3.10e-8 J`.
  - Environment CPython 3.14 Windows x64; no cross-hardware/UE speedup claim.

## Capability matrix / limits

| Capability | Status |
|---|---|
| Single-loop/one-coordinate electromechanical coupling (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Prescribed rotation sinusoidal flux + translation linear | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Free dynamic rotor/slider RK4 | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Thermal staging/state journal | `REFERENCE_VERIFIED_SCOPED_PYTHON` (existing verified thermal sink + constant-C fixture; C++ stateless parity) |
| Arbitrary machines / field mesh / saturation / hysteresis / Curie | `NOT_IMPLEMENTED` |
| Finite battery/source storage | `NOT_MODELED` |
| ngspice comparator | `NOT_RUN_NOT_INSTALLED` |
| Production integration | `NOT_STARTED_OFF` |

Not universal electromagnetism/machines, not spatial Maxwell/eddy/radiation, not finite battery storage, not production/UE/SAR actuator; anchored field holder reaction is external and no isolated angular momentum claim; no material magnetic parameter inference. Owner/independent review remains pending; Pack 2 stops at this boundary.
