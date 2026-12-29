# SOURCE-MAP — AM-VECTORIZED-PHYSICS-KERNELS-RD-2

Baseline: RD1 handoff `c00b302de2224acecd61588c2a16800b48f67149` (inherits `Game/docs/R&D/
AM-ARITHMETIC-THROUGHPUT-RD-1/` from earlier commits; original game base `edf378e7`).
Pins/real git objects verified in `evidence/pins.json`
(including RD1 manifest blob/hash re-check: 47 files, 0 mismatches). This is an **offline CPU
research package**, not compiled UE runtime; UE/UBT/Editor/Monolith/RHI/GPU profiling is
**NOT_RUN** (no slot). Hardware/compiler/flags are in `evidence/hardware.json`,
`evidence/build_commands.txt`, vectorization reports `evidence/vectorization_reports.txt`,
assembly excerpts `evidence/asm/`. Source pins (baseline blobs in `evidence/pins.json`):

| Pin / file:lines | Law, units, RD2 transcription |
|---|---|
| `Physics/PhysicalUnits.h:31-36` | `StandardGravity=9.81 m/s^2`, `G=6.67430e-11`, `c=299792458` |
| `Runes/GravityWellActor.cpp:303-311,313-342` | gameplay pull `max(Mu/max(r^2,0.25),12)` m/s^2; tidal `4*rho*Mu*R^2/dist^3` Pa, min dist 0.5 m; used by `gravity_rd2.cpp` |
| `Runes/GravityWellActor.cpp:349-374` | cosmic heat falloff `FieldHeatPerSecond*(1-dist/RadiusCm)*dt*TimeRate`, `ApplyHeatEnergy(m*cp*DeltaK)`; offline coupling probe `coupling_well_heat_gravity` (mock/transcribed contract, not UE run) |
| `Runes/RuneFieldSI.h:20-79` | uniform / softened radial `Mu/D`, C2 quintic window/cutoff (RD1 gravity gate source pin) |
| `Runes/RunePhysicsComponent.cpp:403-436,682-801` | uniform gravity status / stellar uniform field and physical `2GM/c^2` |
| `Runes/RunePhysicsWorldSubsystem.cpp:239-322` | black-hole claim grid, game horizon `M*0.001 m`; no production N-body runtime found (offline direct N-body only; Barnes-Hut PROPOSED only) |
| `Physics/StellarPhysics.h/.cpp` | amplification formula, game horizon, capture; no new law introduced |
| `Runes/FieldState.h:47-114,151-155` | default gravity/field clamps; `EnvNorm` Stone anchor {2700,769,2.5}, Water {1000,4217,0.6}; `HeatCapacityFromSi` |
| `Runes/RuneEffects.h:16-20,103-111,199-206,292-309` | Fehu/Isa/Raidho constants, pair/triple deltas |
| `Runes/RuneMatrix.cpp:29-68,70-83,206+,682-811` | chain rune -> pair -> triple order, peak/trough shock, clamp, cost sum(M^1.2) |
| `Runes/RuneEffectSolver.cpp:100-165,200-225` | cast mapping `Factor=1-Resistance`, `EffectiveHeatCapacity=max(0.1, Env.HC*(1+Humidity))`, `MagicWeight=1/max(1-0.5*MB,0.25)`; contact `Coupling=0.1*min(cond)` |
| `Runes/RunePhysicsTypes.h:145-236` | `ResistanceMax=0.8`, `HeatCapacityFloor=0.1`, `HeatExchangeCoupling=0.1`, `MagicBackgroundExcitationOccupancy=0.5` |
| `docs/data/materials.csv` logical row 3400 `id=Water` | rho 1000, cp_s 2217, cp_l 4217, cp_g 2067, Tm 273, Tb 373, Lf 350016, Lv 2350080, kth 0.6; raw SHA in pins |
| `Runes/WaterSphCore.cpp:16-31,207-280,282-366` | Poly6 W/grad, Tait `B=2000, gamma=7, rho0=1000`, `POverRho*1e10`, equal-mass analytic common force / unequal-mass pair force, viscosity `mu*10*W*rel/m`, gravity 980 cm/s^2, box [-100,100]x[-100,100]x[0,100] restitution 0.2; CFL formula |
| `Runes/WaterSphCore.h:35-83` | runtime particle fields float Mass/Density/Pressure/Energy + double Temperature; params |
| SPH pinned package `1d30178d` | read-only `run_known_fails.py` B2/B4 known FAIL preservation |
| SMS `0313e4eb` | solver not selected / Gate B/C FAIL / strength NOT_MODELED; RD2 structural remains reference 1D bar only, BLOCKED |

## RD2 kernels/tools (offline, real compiled C++17)
- `tools/vec_bench.cpp` (+ `vp_common.hpp`, `vp_simd.hpp`): Gate A/C microbenchmarks, runtime-varying
  row-scaled 5-multiplier chains, dependent chains and array throughput, explicit AVX2 vs scalar,
  layouts AoS/SoA/AoSoA8, reductions naive/Kahan/Neumaier/pairwise, rsqrt Newton grids/specials,
  seeded shuffled row order, 30 samples/5 warmup, p50/p95/p99, first/second-half medians.
- `tools/gravity_rd2.cpp`: Gate E reproduction+extended gravity: uniform/fall event, circular and
  Kepler e=0, 1/3, 0.6, 0.714 at 100 periods and 3 dt; two-body COM/energy/pair symmetry;
  opposing/cancellation; dynamic moving sources; tidal stress and tidal differential vs exact and
  small-L limit; local frame FP64 origin + FP32 local, rebase roundtrip/false impulse, moving
  origin; rsqrt 0/1/2 iters RD1 grid + extreme [1e-30,1e30] + specials; AVX2/scalar central and
  N-body pairwise (pairs counted once); reduction/tail rows; proposed Barnes-Hut monopole theta=0.5
  with build/traverse/direct timings and error; cosmic well heat + gravity coupling probe.
- `tools/loads_rd2.cpp`: Gate D: thermal weak T 1e4/1e5, cooling, alternating, enthalpy
  accumulation, contact exact ODE, diffusion 3 grids x 3 dt, 50 cycles/partial phases; rune
  chains/order/grouping/cast mapping water/stone/humidity/resistance/magic/thresholds/weak
  repeats; SPH grid vs direct, mixed radii 2cm/4cm, pair-symmetry residual, B2-like offline check,
  H9 FP16 overflow, Tait scaling; structural bar FP64/FP32/Q32, residual, elastic energy,
  Q32 error accounting, overflow refusal at N=256 (k=5.12e9 > Q32 ±2.1e9), torque reference,
  damage crossing; heterogeneous packing AoS/SoA; thermal/rune/SPH hot and full rows.
- `tools/e2e_bench.cpp`: Gate F full-path: thermal/gravity/n-body/SPH/structural at 3 sizes,
  uniform/dense N-body, mixed SPH radii, stage rows (pack, reduce, neighbor, kernel, full),
  combined pipeline, holdout scenarios, controlled 4-thread thermal rows, p50/p95/p99, memory
  metadata, 3 repeats with checksum identity.
- `tools/kernel_tests.cpp`: tails N=0,1,W-1,W,W+1 (FP32 W=8, FP64 W=4), unaligned buffers with
  canaries, all ops vs scalar reference, guarded rsqrt specials, reduction accuracy/determinism;
  ASan build/run PASS (`evidence/sanitizer.json`).
- `tools/mutations_rd2.cpp`: 12 real executable-path mutations, guarded vs `-DMUT_NO_SINK` DCE
  probe, 3 repeats raw evidence; `tools/run_known_fails.py` read-only pinned SPH B2/B4;
  `tools/analyze_rd2.py` + `oracle_rd2.py` independent Decimal/numpy-half/mpmath oracles.
- `tools/run_all.py`: reproducible compile/run/asm/vectorization/meta/pins/analyze driver.

## Explicit limits / honest negative results
- `vec_bench` layout result: on forced-scalar 4096-body central update, **AoS (8.90 ns/body) is
  faster than SoA (12.87) and AoSoA8 (9.03)**: SoA is not automatically faster for memory-stream
  bound scalar loops (cache-line stream locality). Explicit AVX2 wins only where vectorization
  and tail-safe kernels apply.
- C++ B2-like SPH transcription gives much larger vmax than pinned Python awlib B2 (1637/902 vs
  11.45 cm/s) because boundary/restitution/grid path differs; both are FAIL and neither is used
  for acceptance; pinned awlib is the known-red authority (`evidence/known-fails.json`).
- `FIXED_Q32` structural N=256 refuses range overflow explicitly (`overflow=1`) rather than
  silent wrap; N=16 rel error 1.6987e-6 is 0.73 Q32 LSB (LSB relative 4.6566e-6, half-LSB
  2.3283e-6) explained in `ACCURACY-MATRIX.csv`; strict 1e-6 fails, candidate 1e-4 passes.
- Gravity+thermal coupling is an offline transcription of `GravityWellActor` heat/pull contract;
  gravity+SPH water coupling is BLOCKED (no validated runtime contract); strong fields are
  Newtonian-scoped; relativistic regimes OUT_OF_SCOPE_BLOCKED and not simulated.
- No GPU/UE/FPS run; D3D12 plan only in `GPU-BENCHMARK-PLAN.md`; CPU->GPU extrapolation rejected.
