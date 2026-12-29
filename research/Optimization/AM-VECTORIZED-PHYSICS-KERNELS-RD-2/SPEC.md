# AM-VECTORIZED-PHYSICS-KERNELS-RD-2 — FROZEN SPEC

Status: `SPEC_FROZEN_PRE_IMPLEMENTATION`
Baseline: RD1 handoff `c00b302de2224acecd61588c2a16800b48f67149` (branch
`terralab/am-arithmetic-throughput-rd-1`; SPEC `501db42b480ed4dea483046dd055874ef0b1bbc0`,
content `45785f315d48b1ad6e4d92d42a21dde5123f807a`, manifest `797b3ca26e049db64d3ca08ddb2578ebbc70a1f1`).
Original base `edf378e7f6949f5e3a51b5ea863ffaf34461367d`. Worktree
`C:/Users/Hasee/Desktop/projekt/Game-VectorizedPhysics`, branch
`terralab/am-vectorized-physics-kernels-rd-2`.
Freeze rule: committed FIRST with ONLY SPEC files, before any RD2 implementation or experiment.
No criterion may be relaxed after results; post-result amendments go to SPEC-CHANGES.md preserving
old results. No production/Config/Content/foreign worktree/Codex Alpha14 edits; no merge/push.
UE/UBT/Editor/Monolith/RHI/GPU runs are `NOT_RUN` without a separate slot. CPU-first R&D, not
production acceptance. Final status `REVIEW_PENDING`; independent review of exact final SHA and
owner decisions are separate.

## 0. Goal
Increase physically correct interactions per millisecond, not reduce digits for its own sake.
Answer: which optimizations give a measurable gain in correct interactions/s while preserving
physical meaning, and where is precision reduction justified? Negative results are valid results.

## 1. Gate A — reproduction and honest baseline
Reproduce RD1: FP32/FP64 ~6.03 ns; fixed Q1000 ~13 ns; FP16 emulated ~25.3 ns; 1 vs 16
decimal digits equal; INT128 1.47 ns suspicious (flag/investigate); fast-math 965x suspicious;
AVX2 32-41x vs forced scalar. Units explicit: ns per 5-op chain / element / package /
interaction, interactions/s. Exclude constant folding, LICM, DCE, unequal operation counts,
unequal inputs/results, latency-only substitution for throughput. Five 5-digit multipliers may
exceed INT64: exact wide oracle; modular arithmetic separately; physically equivalent
fixed-point separately. Use runtime-changing inputs (not loop-invariant multipliers), checksum
observed outside timer, result verification, asm and compiler vectorization reports; no
volatile only in one variant's hot loop. Compare dependent chain and independent streams.
Baselines: forced scalar diagnostic (`-O3 -fno-vectorize -fno-slp-vectorize`), normal optimized
O3 autovec, explicit SIMD, fast-math separately (never an accuracy reference). Same compiler
flags except investigated factor. Record CPU/ISA/clocks/power/thermal/threads/compiler/warmup/
repeats/p50-p95-p99/spread; randomize run order with reproducible seed. Unavailable hardware
mode = NOT_RUN (not emulated as hardware). Verify real git objects and RD1 manifest blobs, not
report acceptance.

## 2. Gate B — SPEC and error budgets
SI units, ranges, independent oracles, stability/conservation criteria, calibration/holdout.
Preserve all RD1 strict budgets unchanged (thermal T 1e-3 K, phase fraction 1e-4, transition
step exact, H cycle 0.01 J/kg, latent 1e-3 J, mass 1e-6 kg; rune cast T 1e-4 K, cost rel 1e-6,
field/order exact; SPH known B2/B4 FAIL preserved; structural SMS BLOCKED; gravity accel/force
rel 1e-5, local position 1e-4 m, fall time 1e-4 s, orbit phase 1e-3 rad, pericenter 1e-4,
tidal 1e-4, energy drift rel 1e-5, momentum/angular 1e-9 abs, COM 1e-6 m; speed PASS if
speedup >=1.10 and p50/p95 spread non-overlapping else FAIL_SPEED/PARITY). SEPARATELY propose
a game error-budget candidate (not ratified, not canon) derived from observables: e.g.
temperature 0.05 K, phase fraction 0.01, H 1 J/kg per trajectory, gravity local position 2e-3 m,
orbit phase 5e-3 rad, force 1e-4 rel, with scale/duration dependence; evaluate strict AND
candidate on holdout and keep both verdict columns. Precision evaluated at integer, 0.1, 0.01,
0.001 physical units and FP64/FP32/fixed/mixed, separating input, storage, arithmetic,
accumulator, output precision. No artificial mass/force/speed/temperature/cast limits; range
exit -> checked fallback, never silent clamp. Target laptop RTX3060 Laptop 6GB / i5-10th gen /
RAM32GB at 30 FPS (33.33 ms whole frame, not one kernel). Second platform RTX5080 / Ryzen 9950
(exact SKU TBD) / 64GB DDR5-6000 is future comparison, NOT_RUN. No FPS claim from CPU microbench.

## 3. Gate C — compute kernels
Real compiled C++17 (clang++ 23.1.1). Scalar FP64 reference; optimized FP64/FP32 autovec;
AVX2/FMA explicit; other available ISA if present. SoA/AoS/AoSoA, batching, tail handling
(N=0,1,W-1,W,W+1), alignment/unaligned, masks, gather/scatter, branch divergence, cache
locality. Measure conversion/packing/neighbor/reduction cost separately and combined.
Fixed-point only where physics/range equivalent. rsqrt+Newton 0/1/2 iterations, division/
reciprocal, polynomial approximations and LUT only with range/sign/zero/NaN/Inf/error checks;
approximation is not a physical law. Kahan/Neumaier/pairwise/FP64 accumulators/quantization
residual with cost of each. Determinism: fixed reduction order or explicitly bounded
nondeterministic mode; no bitwise parity required across different ISA.

## 4. Gate D — real physical loads
D1 Thermal: weak heat 0.037 K x10000 and x100000; cooling; alternating signs; inhomogeneous
contact; diffusion 3 grids x 3 dt; phase thresholds; 50 freeze/thaw cycles; reproduce RD1 FP32
drift -0.1269 K; investigate energy/enthalpy accumulation instead of T; independent balance.
D2 Runes: real source pins Fehu/Isa/Raidho, AB/BA, grouping, weak repeats (RD1 1.56e-3 K),
different resonance/material/phase; thresholds and no double counting; do not declare all 44
runes verified or change semantics.
D3 SPH: density/kernel/pressure pair/viscosity/neighbor traversal/CFL/contact; force symmetry
and accumulation; H^9 overflow; dimensional scaling; preserve B2/B4 known-red; acceleration of
a wrong solver is not physical acceptance; use pinned bundle read-only, do not fix parallel SPH
RD2. Measure hot kernel and full step including neighbor traversal separately.
D4 Structural: reference 1D bar/stress-strain/elastic energy/force accumulation/torque/contact;
clarify fixed Q32 error 1.70e-6 vs 1e-6 budget (units/scale); SMS strength/fracture BLOCKED;
heterogeneous materials/states packing benchmark, not only homogeneous arrays.
D5 Gravity mandatory separate gate (section 5).

## 5. Gate E — gravity
Reproduce RD1 FP64 PASS_SCOPED, FP32/MIXED/FIXED/FP16 FAIL_ACCURACY, local frame 0.48 mm vs
strict 0.1 mm (do not relax old criterion). Separate integrator, model, coordinate-frame and
force-arithmetic errors. Compare central, uniform, N-body pairwise, opposing fields +
cancellation, tidal differential acceleration, dynamic sources. Independent analytic oracles:
uniform trajectory, Kepler orbit, two-body COM, tidal limit; verify approximation applicability.
100 orbits, >=10000 steps, 3 dt, eccentricities e=0, ~0.3, ~0.7, scales. Energy, angular
momentum, phase drift, momentum pair symmetry; relative/absolute errors with units. Local
frames/origin rebasing: FP64 origin + FP32 relative, mixed accumulation, transitions, moving
origin, large coordinates + small offsets, roundtrip, cancellation, no false impulse on rebase.
rsqrt+Newton accuracy 4.61e-6 reproduced plus extreme range checks. Compare AVX2 vs O3 autovec;
real interactions/s, horizontal reductions and tails cost; pairwise both sides never counted
as independent gain (same physical pair work once). Tree/multipole only as separate proposed
algorithm with error and full build cost, never production solver selection. Newtonian validity
explicit; GR not implemented/not relativistic; synthetic tidal load != SMS fracture; fluid !=
validated SPH. Gravity + thermal/rune coupling only where real contract exists, otherwise
mock/BLOCKED.

## 6. Gate F — full-path measurements
At least 3 load sizes (small, cache-resident, large), different neighbor densities, mixed
materials. Single-thread and controlled multithread separately. Throughput (interactions/s,
ns/interaction), latency, p50/p95/p99; RAM/bytes secondary. Packing/conversion/dispatch/
neighbor/reduction/end-to-end separately and combined. Speedup table vs O3 baseline and forced
scalar separately. Gain robustness across repeats and holdout; never report peak SIMD width as
speedup. Conditional 33.33 ms frame budget model with separate CPU/GPU/physics costs; do not
sum parallel stages as sequential without evidence. Future GPU D3D12 compute benchmark plan
(FP32/FP64/native FP16/INT32, shader ISA, timestamp queries, dispatch overhead, occupancy,
bandwidth, supported features); RTX3060/5080 results `NOT_RUN`, no CPU->GPU extrapolation.

## 7. Gate G — checks and mutations
Independent oracles must not call the same kernel. Tests: SIMD tail N=0,1,W-1,W,W+1, unaligned
buffers, overflow, underflow, cancellation, lost remainder, wrong units, incorrect rsqrt, wrong
FMA sign, missing pair, double pair, bad rebase, omitted packing cost, optimized-away benchmark.
Real executable-path mutations, not fake flags. >=3 reproducible runs, raw evidence. Preserve
RD1 regressions, do not mask known-red. Sanitizers where available (else NOT_RUN). Separate
correctness/speed/scope verdicts; FAIL_SPEED and FAIL_ACCURACY are acceptable; PASS computed
from evidence.

## 8. Gate H — delivery and handoff
Package `Game/docs/R&D/AM-VECTORIZED-PHYSICS-KERNELS-RD-2/`: REPORT.md, SPEC.md/json,
SPEC-CHANGES.md, SOURCE-MAP.md, BASELINE-AUDIT.md, ERROR-BUDGET-CANDIDATE.md,
KERNEL-BENCHMARKS.csv, GRAVITY-BENCHMARKS.csv, ACCURACY-MATRIX.csv,
END-TO-END-BENCHMARKS.csv, GPU-BENCHMARK-PLAN.md, PRECISION-DISPATCH-CANDIDATE.md,
OPEN-BLOCKERS.json, CODEX-HANDOFF.md, REPRODUCE.md, tools/, tests/, evidence/ (raw timings,
asm, compiler commands/vectorization reports, hardware, logs), manifest.json. Manifest raw/LF
SHA-256 + git blob IDs, verify committed blobs, never self-hash manifest. Separate SPEC freeze,
content, manifest, handoff commits; clean worktree. Pass exact SHAs and reproducible commands.
CODEX-HANDOFF: which kernels really exist, proposed API, measured gain/error, fallback,
enable conditions, rollback, future UE tests for separate slot. Do not change SPF/AM/SMS/WMS/
WGS/ARS/SAR contracts; SAR MEMORY/MB observe-only until separate ratification. Final status
`REVIEW_PENDING`; do not ratify tolerances or select solver for owner.

## 9. Change history
- v1: initial frozen SPEC before any RD2 implementation/experiment.
