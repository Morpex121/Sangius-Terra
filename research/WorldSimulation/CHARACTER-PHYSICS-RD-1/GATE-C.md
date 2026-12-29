# Gate C — independent minimal experiments (offline CPU)

Status: **PASS (offline CPU only; NOT production acceptance)**. Frozen spec `SPEC.json` version
`1.0.0-frozen` + one pre-implementation arithmetic correction (`SPEC_CHANGELOG.md`), spec sha256
`b7358672564fef3aa35bc41a8c4a5096c891b0195c788c6c3d993cfb2ef0f83f`.

## Commands and environment

Working directory: `Game/docs/CHARACTER-PHYSICS-RD-1/` in worktree
`C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysics-RD-1`.

```powershell
python -B tools/run_experiments.py --out raw/results.json
python -B -m unittest discover -s tests -v
python -B scripts/run_all.py --verify-only
```

- Python 3.14.7, stdlib only (`math`, `random`, `time`, `tracemalloc`, `unittest`, `json`).
- Raw results: `raw/results.json` (includes environment, spec sha256, all metrics/criteria,
  per-run timings, state hashes, RNG seeds, diagnostic details). Unit log: `raw/unittest.log`.
- Exit codes: experiments 0; unittest 0 (17 tests OK); manifest verify 0 (after manifest finalize).
- No GPU/UE/UBT run; CPU offline model only. Fixed seed `20261224`; timing measured separately
  from model state; model is deterministic.
- Model implementation: `tools/cp_model.py`; scenario runner: `tools/run_experiments.py`;
  tests: `tests/test_invariants.py`.

## Results (all 11 scenarios PASS; 77/77 frozen criteria)

| Scenario | Key measured values | Status |
|---|---|---|
| S1_PENDULUM | linear max error `8.646e-6 rad`; period rel error `2.500e-5`; nonlinear energy drift `7.873e-13`; high-res state error `1.317e-11 rad` | PASS 4/4 |
| S2_TWO_LINK | 2 independent RHS agree `2.309e-14 rad`; high-res error `3.496e-9 rad`; energy drift `2.602e-10`; static hold starts offset `(0.15, -0.10)` rad, max transient `0.1463 rad`, final angle error `6.661e-16 rad`, torque errors `1.776e-15 N·m`; IK 8 distinct targets (4 reachable, 1 boundary/singular, 2 genuinely clamped unreachable, 1 extra reachable): reachable error `1.388e-16 m`, clamped residual `0`, singular flagged `true` | PASS 9/9 |
| S3_PD_STABILITY | nominal grid (dt 1/240..1/30, masses 0.2..20 kg) bounded, final max abs theta `9.48e-27 rad`, max mass response difference `2.94e-39 rad`; dt=0.25 diverges `true`; fixed-gain mass spread `0.09427 rad`; fixed-gain J=0.2 dt=1/60 unstable `true`; zero damping final `0.21227 rad` | PASS 7/7 |
| S4_IMPACT | collision momentum error `5.68e-14 kg*m/s`; energy error `2.56e-13 J`; equal-mass elastic exchange error `0`; off-center linear `3.55e-15`, angular `0`, energy ledger `2.84e-14 J` | PASS 6/6 |
| S5_BALANCE | push 20 N*s: max abs theta `0.02329 rad`, final `1.16e-5 rad` at 4 s, COM excursion `0.02212 m`, min N `730.14 N`, max friction ratio `0.2465`; grid {5,10,20} all recover; 250 N*s unrecoverable (max theta `4.41 rad`, min N `-235 N`); passive final `8.137 rad`; kinematic push momentum error `20.0 N*s` | PASS 9/9 |
| S6_TRANSITION | correct handoff velocity jump `0`, position jump `0`, momentum error `0`; naive zero-velocity jump `1.29034 m/s`; reverse visual jump `0`, authoritative momentum change `0` (measured over integrated blend steps), blend endpoint error `0`; negative controls detected: missing pose-capture jump `true`, reverse missing-capture jump `true`, injected visual-blend impulse detected `true` | PASS 7/7 |
| S7_LOCAL_GRAVITY_DASH | uniform gravity momentum error `3.09e-11 kg*m/s`, energy rel `4.11e-14`; two-body Newtonian mutual gravity: COM drift `2.17e-19 kg*m/s`, energy rel `8.07e-14`, relative-accel error vs circular-orbit oracle `1.61e-16`; dash momentum/energy errors `0`; recoil total momentum error `0`; 2 dashes and 2 air jumps allowed, third refused by count; no stamina resource; local field ledger error `9.66e-12` | PASS 12/12 |
| S8_CONTACT_TUNNEL_LIMITS | contact max penetration `0`, resting normal force rel error `1.45e-16`, resting speed RMS `0`; swept missed `0/40`, naive missed `27/40`; joint exceedance `0 rad`, limit impulse positive, no-clamp mutation violates limit `true` | PASS 8/8 |
| S9_COST | scaling exponent p50 `0.978` (per-step samples); deterministic state hash equal `true`; all finite `true` | PASS 3/3 |
| S10_WALL_RECOVERY | 2D wall contact with sequential impulse: post-solve penetration `0`, pre-projection trial violation `2.78e-4 m` (diagnostic), solved min N `1200 N`, friction ratio `0.7381`, height gain `0.25208 m`; detach no penetration; kinematic prescribed path required force `885.75 N` vs zero contact ledger fails; 3/3 recovery runs reach standing (final max abs theta `0.01509 rad`), post-solve penetration `0`; passive stays lying `true` | PASS 10/10 |
| S11_MUTATIONS | 10/10 negative controls/mutations detected (m9 energy ledger omitted error `222.35 J`; m10 dash without source event: actual `840 N*s` vs ledger `0`, error `840 N*s`) | PASS 2/2 |

## Cost on 1/10/50 characters (offline Python, NOT UE cost)

Each character: 8-link planar PD/impedance chain + base ground contact, 300 steps, dt=1/60,
7 repetitions after warmup; individual per-step timings (2100 samples per N) feed p50/p95.

Per-step samples are individual timed steps (300 steps × 7 repeats = 2100 samples per N), not
total-run averages.

| Characters | p50 ms/step | p95 ms/step | tracemalloc peak bytes | samples |
|---:|---:|---:|---:|---:|
| 1 | 0.004800 | 0.008400 | 4,248 | 2100 |
| 10 | 0.069900 | 0.092700 | 17,192 | 2100 |
| 50 | 0.219900 | 0.465200 | 97,760 | 2100 |

Scaling exponent `0.978` (near-linear). Memory grows ~linearly. Deterministic state hash equal
across repeated runs. **These numbers are an offline CPython model, not Chaos/ControlRig/UE runtime;
GPU/UE cost is NOT_MEASURED (see `REPORT.md` estimates marked HYPOTHESIS).**

## Caveats and honesty notes

1. The model is reduced-order: 1-DOF/2-DOF/planar chains, ideal sensors/actuators with declared
   saturation; it is not a full humanoid muscle/skin simulation.
2. S10 recovery uses position projection for the ground constraint; post-solve penetration is 0
   by construction, while the raw pre-projection trial violation (`solver_preprojection_violation`)
   is ~`2.25e-3 m` at dt=1/240. The wall contact test uses a velocity-level sequential impulse:
   post-solve penetration is 0 while the pre-solve trial violation (`preprojection_violation`) is
   `2.78e-4 m` at dt=1/240. Both are solver-discretization diagnostics, not independent CCD proofs;
   owner-side Chaos validation is required before production use.
3. S9 measures Python model overhead only (individual per-step timing samples, p50/p95); it
   cannot prove a frame budget on RTX 3060.
4. S11 contains ten deliberate negative controls/mutations; m1–m9 reuse the parent scenario
   negative controls through their invariant checkers, m10 is a standalone mutation (`dash` gets
   `840 N*s` actual delta-p with empty source ledger). Passing them means checkers detect broken
   invariants, not that production code is correct.
5. First implementation run exposed four model bugs (zero-crossing period factor, rigid-body
   angular momentum definition, contact impulse sign, missing damping term in recovery tracking);
   they were fixed in the model and all criteria were re-run. No frozen threshold was changed
   except the pre-implementation S10 arithmetic correction documented in `SPEC_CHANGELOG.md`.
6. Independent read-only review #1 (of candidate `f7c52ec4`) returned **REJECT** with valid
   findings: missing mass factors in two-body gravity, hardcoded/tautological S5/S10 checks,
   weak S11 m10, tautological S6 reverse checks, weak S2 IK targets/static hold, per-step p95
   semantics. All were fixed in the model/runner/tests without changing any frozen criterion;
   review #2 is recorded in `evidence/independent-review.md`.

## Verdict

Gate C: **PASS** for offline CPU experiments (11/11 scenarios, 77/77 criteria, 17/17 unit tests).
Production acceptance: **NOT_CLAIMED**.
