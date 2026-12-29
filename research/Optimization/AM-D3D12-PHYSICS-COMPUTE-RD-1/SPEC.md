# AM-D3D12-PHYSICS-COMPUTE-RD-1 - FROZEN SPEC

Status: `SPEC_FROZEN_PRE_IMPLEMENTATION`. Independent R&D of real D3D12 compute for Adaptive
Matter, not production integration, not architecture choice, not contract ratification.
Base: RD2 handoff `e8ef84948ed616fb569ac187ff0039738356c942` (RD1 `c00b302d`, RD2 content
`9a843d2e`). Worktree `C:/Users/Hasee/Desktop/projekt/Game-D3D12PhysicsCompute`, branch
`terralab/am-d3d12-physics-compute-rd-1`. Freeze rule: SPEC files committed FIRST, before any
harness/shaders/experiments. Criteria may not be relaxed later; amendments go to SPEC-CHANGES.md
and require re-running affected tests. Minimal work is done in this worktree; no production/
Config/Content/foreign worktree/system/driver changes; no merge/push.

## 0. Pins and hardware
Pins (verified by object existence, recorded in SPEC.json): RD1 handoff `c00b302d`, RD2 content
`9a843d2e`, RD2 handoff `e8ef8494`, unified matter core `b9582e2b`, adaptive precision
`7b79c63d`, SPH hydrodynamic correction `53e45606`, SMS remediation `0313e4eb`, central game
`7abb51be`, SPH adaptive water RD1 `1d30178d`, AM-SPH candidate `de40b0c4`. No merge.
Target laptop: RTX 3060 Laptop 6 GB, i5-10200H, 32 GB RAM, Windows 10 19045. Exact driver,
DXC, shader model, feature queries, clocks, power/thermal, adapter LUID, discrete/UMA, PCIe
are captured at run time in `HARDWARE-CAPABILITIES.json`; no passport TFLOPS and no
extrapolation to RTX 5080 / Ryzen 9950 (NOT_RUN, no access/permission). GPU used only when
free lease is evident (no UnrealEditor/LiveCoding process, nvidia-smi idle/free); if blocked,
status BLOCKED_GPU. No CPU emulation is ever reported as GPU.

## 1. Gate A - baseline and oracles
- Verify RD2 manifest 71 files from committed blobs at `9a843d2e` (raw SHA-256, LF SHA-256,
  git blob id). Record any manifest-generator discrepancy explicitly, do not hide it.
- Reproduce RD2 CPU baseline with clang++ 23.1.1: forced scalar, O3 autovec, explicit AVX2
  and controlled multithread rows (RD2 tools run read-only from pinned worktree; outputs in
  this package). Compare GPU with best correct CPU (O3+AVX2), not only forced scalar.
- Same inputs, same physical work/steps/outputs for CPU and GPU scenarios. Separate model,
  integrator, discretization and arithmetic error by independent oracles (analytic, FP64
  reference, high-precision accumulation), never by calling the implementation under test.
- Timings: cold/warm and sustained; shader/PSO creation excluded from steady state but
  measured as startup; raw samples retained. 30 samples, 5 warmup, >=3 independent repeats.

## 2. Gate B - native D3D12 compute harness
Real hardware adapter (WARP is NOT evidence; if only WARP available -> BLOCKED_GPU). Native
D3D12 + HLSL compiled with DXC directly to DXIL (SM 6.6 target; feature queries decide use).
Query and report: FP64, native 16-bit ops, INT64 ops, wave ops, atomics, highest SM, typed
loads/UAV, root signature, adapter LUID/VRAM, debug layer/GPU validation separately from perf.
Kernels: FP32 FMA dependent chain and independent streams; FP64; native FP16 arithmetic;
FP16 storage + FP32 arithmetic; INT32 fixed Q1000/Q1024; INT64 fixed; mixed/compensated
(Kahan/Neumaier) reduction; FMA sign; guarded rsqrt vs rsqrt+Newton 0/1/2; atomic add;
deterministic wave/shared reduction. Runtime-varying inputs, checksum observed outside timer,
no optimized-away work. Tail sizes N=0,1,7,8,9 and group boundaries (thread groups 64/128/256/
512 where supported), canaries, NaN/Inf/zero/subnormal/overflow/underflow, signed units.
Unsupported variant -> `NOT_SUPPORTED`. Device removal/timeout handled safely; TDR untouched.
Debug layer and GPU validation run separately from timing. Thread group sizes, wave reductions,
AoS/SoA/AoSoA, coalescing, LDS, register pressure: report what is measurable from DXC/reflection;
occupancy counters unavailable -> NOT_RUN, never invented.

## 3. Gate C - physical kernels (SI units; internal SPH cm conversion explicit)
C1 Thermal: constants and law pinned to RD2/loads_rd2 + WaterSphCore: W_CS=2217, W_CL=4217,
W_CG=2067, W_TM=273, W_TB=373, W_LF=350016, W_LV=2350080 J/kg/K/J. Enthalpy state mapping
exact piecewise; variants FP64, FP32, INT64 fixed 1e6 with overflow checks, mixed
FP32+FP64 residual, Kahan/compensated energy ledger. Scenarios: 3D periodic diffusion on
16^3/32^3/64^3 (+holdout 24^3) vs discrete FP64 and analytic decay (model vs discretization
vs arithmetic separated); 1D RD2 diffusion 32/64/128 x dt sub 1/2/4; weak heat +0.037 K
1e4 same/alternating/cooling and 1e5; enthalpy Q=W_CL*0.037 1e4/1e5; contact water 1 kg 350 K
<-> 3 kg 300 K 600 steps exact ODE; 50 freeze/thaw cycles and 50 boil/condense cycles;
thresholds; no silent clamp; mass 1e-6 kg, latent 1e-3 J, enthalpy cycle 0.01 J/kg, phase
fraction 1e-4, temperature 1e-3 K strict (candidate game 0.05 K / 0.01 phase / 1 J/kg separate).
C2 Runes: real pinned Fehu(0)/Isa(1)/Raidho(2) chain rules (single, adjacent pair, adjacent
triple, shock, clamps) from RD2; 18 chain cases, AB/BA, grouping, weak repeats 1e4/1e5,
threshold 373 K, same material/resistance/magic/order; GPU batch must not change semantics
(per-event ownership; conflicting writes must be detected/serialized). Only these 3 runes
claimed, never all 44. Strict rune cast T 1e-4 K, cost rel 1e-6 (candidate 1e-2 K separate).
C3 SPH: pinned WaterSphCore law in cm (poly6, poly6Grad, Tait gamma=7 B=2000 rho0=1000,
viscosity 0.018*10, box [-100,100]x[-100,100]x[0,100] restitution 0.2, c0/CFL). Direct and
grid neighbor; GPU gather density/pressure, pair scatter (atomic, nondeterministic within
declared tolerance) vs deterministic per-thread pair accumulation; mixed radii 2/4 cm; 4^3
and 8^3 (and holdout 6^3 maybe); symmetry residual; pair omission/duplicate; mass/p/L/energy
ledger; wall leakage; hydrostatic/resting and dam-break short runs. Known-red B2/B4 of
original model reproduced read-only via pinned awlib and preserved FAIL; corrected model
(SPH correction pin) available at source only -> GPU hydrodynamic acceptance NOT_RUN, and
speedup of wrong hydrodynamics is never called a fix. Production stepping OFF.
C4 Structural: reference elastic 1D bar N=16/64/256 (static tridiagonal FP64 oracle;
FP32/GPU iterative/Thomas not assumed equal) and dynamic spring-chain energy/momentum,
strain/stress/bond force/torque/damage threshold crossing at step 100 (declared synthetic),
sparse graph traversal (fixed degree), synthetic support removal. Strict rel 1e-6.
SMS strength/fracture/ice load BLOCKED/NOT_MODELED; removing bonds is not fracture.
C5 Gravity: Newtonian only (GR out of scope). Uniform trajectory, central force, tidal
differential, direct all-pairs N-body N=64/256/512, softening only explicit (soft=0 main,
soft=0.01 separate model row), Kepler eccentricities e=0/0.3/0.7, 100 periods >=10000 steps
on GPU, energy/momentum/angular momentum/phase/pericenter, large coordinates + local-frame
rebase (false impulse check), guarded rsqrt + Newton; FP64 vs FP32 vs mixed. RD2 verdicts
reproduced by CPU harness: FP64 PASS_SCOPED; FP32/FP16/FIXED/MIXED FAIL_ACCURACY; local-frame
3D error 2.73 mm (x 0.477 mm) not hidden. Strict gravity budgets unchanged (accel rel 1e-5,
local position 1e-4 m, phase 1e-3 rad, pericenter rel 1e-4, tidal rel 1e-4, energy drift rel
1e-5, momentum/angular abs 1e-9, COM 1e-6 m). Tiled GPU direct; tree/BH only proposed not
built on GPU -> NOT_RUN.
C6 Adaptivity: active/rest flags with hysteresis, deterministic compact via block prefix
sum/scan, refine/coarsen, sparse work queue, dirty regions, stable IDs/revisions, deterministic
transfer conservation, 50 cycles; metadata cost; no hidden full copies; REST need not be
GPU-resident. WGS/WMS native water/SMS/tree fragment untouched; SAR observe-only, no actuator.

## 4. Gate D - full CPU/GPU cost
Separately measure GPU timestamps with frequency, CPU wall-clock, end-to-end latency
(fence wait outside kernel-only but inside E2E). Account upload/default/readback heaps,
packing/unpacking, dispatch, barriers, queue submit, fences, transfers, reductions, sort/
neighbor build, state commit, sync, readback. Compare GPU-resident state vs upload+readback
each step; sparse vs full readback; batched vs small dispatch; double buffering; async compute
vs direct queue (if supported); ownership/revision rollback; latency/age/backpressure/stale
state/snapshot consistency; CPU-only, GPU pipeline with CPU orchestration explicit, hybrid split;
never two authoritative state copies. Only candidates, no production contract.

## 5. Gate E - scaling, VRAM and render contention
At least 3 sizes + holdout per core; crossover points measured; research sizes only. VRAM
peak/resident/transient, allocator overhead, RAM, serialized bytes, transfer bandwidth;
safe refusal when memory insufficient. 3+ independent repeats, warmup, >=30 samples for
p50/p95/p99/max, raw samples, variance, sustained run, temperature/clock drift not hidden.
Mixed workloads thermal+SPH+gravity+structural proxy+rune events, dense/sparse, burst
destruction proxy (synthetic bond removal), adaptation churn. Same physical work under
different CPU/GPU split. Synthetic graphics contention (`SYNTHETIC_RENDER`) on a graphics
command list at several levels: frame-time p50/p95/p99/max, physics step latency, overlap,
queue stalls, VRAM headroom, missed 33.33 ms frames. Isolated UE/RHI competition NOT_RUN
(requires separate permission/heavy run); no game graphics changes; no 30 FPS promise.

## 6. Gate F - architecture comparison (no winner)
Three full candidates CPU-first, GPU-first, hybrid (adaptive dispatch variant of hybrid):
ownership, storage layout, precision per quantity, execution graph, scheduler, sync, event
ordering, save/load, deterministic replay (bitwise vs tolerance), failure recovery, UE/Chaos
interoperability (analysis only), CPU fallback, portability, VRAM pressure, render contention,
integration complexity; crossover by size/density/event rate, migration cost, limits, unknowns.
Separate SPF/AM/SPH/SMS/ARS/WMS/WGS/SAR interfaces; contracts unchanged; no GPU-first/hybrid
winner by throughput alone; no budgets/architecture ratification. Deliver decision matrix and
remaining experiments for AM-COMPUTE-ARCHITECTURE-DECISION-1.

## 7. Gate G - independence, tests and mutations
Automatic tests of real harness/shaders. Mutations (real code/input contract, not report
flags): missing pair, double pair, wrong unit, wrong FMA sign, incorrect rsqrt (Newton0 vs
Newton2), overflow wrap, lost residual, wrong barrier/fence (safe validator/result test, no
intentional hang), stale readback/revision, wrong rebase, omitted packing/transfer cost,
optimized-away benchmark (sink removed), incorrect reduction. 3 repeats, compare checksums and
physical invariants; nondeterministic atomics judged by tolerance declared here: FP32 SPH
atomic pair-force relative L2 difference vs deterministic <= 1e-4 and momentum residual <=1e-4
relative; bitwise parity NOT claimed for atomics. Independent oracles do not call kernels.
Save build commands, compiler logs, shader binaries/hashes, raw timings, adapter/feature
evidence, tests, errors, negative results. No PASS without measurement.

## 8. Gate H - delivery
Package files: REPORT.md, SPEC.md/json/sha256, SPEC-CHANGES.md, SOURCE-MAP.md,
HARDWARE-CAPABILITIES.json, CPU-BASELINE-AUDIT.md, GPU-KERNEL-BENCHMARKS.csv,
ACCURACY-MATRIX.csv, TRANSFER-SYNC-BENCHMARKS.csv, END-TO-END-BENCHMARKS.csv,
RENDER-CONTENTION.csv, VRAM-BUDGET.csv, CROSSOVER-MATRIX.csv, ARCHITECTURE-CANDIDATES.md,
DECISION-MATRIX.md, PRECISION-CANDIDATES.md, OPEN-BLOCKERS.json, CODEX-HANDOFF.md,
REPRODUCE.md, tools/, shaders/, tests/, evidence/, manifest.json, HANDOFF-COMMIT.txt.
Unperformed items contain `NOT_RUN` and reason, no invented rows. Manifest records committed
blob raw/LF SHA-256, LF-normalized git blob id (declared method), source pins, commands; no
self-hash/commit cycles. Commits: SPEC freeze, content, manifest, handoff; clean worktree;
no production diff. Final status `REVIEW_PENDING` or `PARTIAL`/`BLOCKED` with exact reasons.
Independent review of exact final SHA by another agent required before architecture decision.
Principal rule: evidence, then architecture, then implementation; negative result is a result.

## 9. Change history
- v1: initial frozen SPEC before implementation/experiments.
