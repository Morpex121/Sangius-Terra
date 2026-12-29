# SOURCE-MAP — AM-ARITHMETIC-THROUGHPUT-RD-1

Baseline pins are recorded in `evidence/pins.json` (commit/blob IDs). This gate is an
**offline CPU transcription** of pinned hot loops; it is NOT a compiled UE runtime measurement.
UE/UBT/Editor/Monolith/RHI/GPU profiling is **NOT_RUN** (no exclusive slot). Hot-loop
identification is from source inspection plus the preflight dependency map
(`Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/DEPENDENCY-MAP.json`, historical 512x4 timing
148.144 ms median under NullRHI — cited as historical external context, not re-measured here).
No hardware perf counters or thermal sensors were used; `evidence/hardware.json` records CPU,
clocks, toolchain and the short-batch/TSC caveat.

## 1. Gravity runtime pins (baseline `edf378e7`)

| Source pin | Lines | Law / unit | Offline harness |
|---|---|---|---|
| `Physics/PhysicalUnits.h` | 31-36 | `StandardGravity=9.81 m/s^2`, `G=6.67430e-11 m^3 kg^-1 s^-2`, `c` | `accel`, `tidal`, `nbody` |
| `Runes/FieldState.h` | 151-155 | `Gravity = (0,0,-StandardGravity)` m/s^2 (not UE cm) | uniform fall |
| `Runes/GravityWellActor.cpp` | 141-149 | cosmic `Mu *= RadiusCm/CosmicRadiusUU(10)`, heat baseline | source pin only |
| `Runes/GravityWellActor.cpp` | 303-311 | `DistM=DistCm*0.01`, `Accel=max(Mu/max(DistM^2,0.25),12)` m/s^2; direction to centre | `accel_well_pull` |
| `Runes/GravityWellActor.cpp` | 313-342 | tidal `sigma=4*rho*Mu*R_body^2/dist^3` Pa, `dist>=0.5 m`; load MPa*20 | `tidal_stress` |
| `Runes/GravityWellActor.cpp` | 44-47 | `RuneWellTidalMinDistM=0.5`, `RuneWellPullMinAccelMs2=12`, `RuneWellPullMinRadiusCm=4000` | constants in SPEC/notes |
| `Runes/RuneFieldSI.h` | 20-79 | `FProfile{Mu m^3/s^2, EpsilonM softening m, WindowStartM, CutoffM}`; uniform or softened radial `Mu/D`, C2 quintic window, `DW=-30*T^2*Q^2/Width` | `runefield_eval` |
| `Runes/RuneFieldChaos.cpp` | 126-171 | controller `Start` admission `DistanceM<=CutoffM`, candidate budget <=32; `FController` uniform field in `RunePhysicsComponent.cpp:416-420,791-795` | source pin only |
| `Runes/RunePhysicsComponent.cpp` | 403-436 | `ApplyGravityStatus`: uniform profile `bUniform=true`, `WindowStartM=1`, `CutoffM=10000` | source pin only |
| `Runes/RunePhysicsComponent.cpp` | 682-801 | `TickStellarPhysics`: amplification `GravityMultiplier`, uniform `StandardGravity*multiplier`, physical `r_s=2GM/c^2` at 708-709 | horizon formula |
| `Runes/RunePhysicsWorldSubsystem.cpp` | 239-322 | black hole claims by grid, `DistanceCm<RadiusCm`, game horizon `M*0.001 m` -> cm | horizon formula |
| `Physics/StellarPhysics.h/.cpp` | 22-73,1-124 | thresholds/game formulas (`CastGain 0.25`, `Schwarzschild 0.001 m/kg`), `CaptureWithinRadius` | horizon formula |
| `Levels/FieldMatrixTests.cpp` | 400-447,605-634 | existing gravity equivalence / tidal tests | pins only |

Gravity model boundaries are explicit and not changed: Newtonian 1/r² is never replaced;
gameplay `GravityWellActor` floor 12 m/s² and `r^2` min 0.25 m² are gameplay limits of the
existing law, not new physics; tidal guard 0.5 m is documented; `RuneFieldSI` softening/window
is existing; direct N-body uses `G` with no softening except the offline scenario's declared
softening (1 mm pair kernel benchmark, 0.5 m 8-body cluster integration; no production contract
claimed); game horizon `0.001*M kg` vs physical `2GM/c^2` are distinct and both reported;
relativistic regimes are `OUT_OF_SCOPE_BLOCKED`. Barnes-Hut was not implemented and is not
mixed with arithmetic results (`NOT_IMPLEMENTED_SEPARATE_FROM_ARITHMETIC`).

## 2. Thermal / rune / SPH / structural pins

| Source pin | Lines | Law / unit | Offline harness |
|---|---|---|---|
| `docs/data/materials.csv` (raw SHA in pins.json; LF SHA `4d1e1b...`) | logical row 3400 / `id=Water` | rho 1000 kg/m³, cp_s 2217, cp_l 4217, cp_g 2067 J/(kg K), Tm 273, Tb 373 K, Lf 350016, Lv 2350080 J/kg, kth 0.6 W/(m K) | `solver_bench` thermal |
| AM-ADAPTIVE / SPF enthalpy anchors | frozen evidence | `h(293)=1039597`, `h(260.17572)=576809.57124 J/kg`; partial midpoints 780249 / 2551997 J/kg | `oracle.py` Decimal |
| `Runes/RuneEffects.h` | 16-20,103-111,199-206,292-309 | Fehu +100 K/+50 flux, Isa -100 K/+0.02 entropy, Raidho +10 velocity; pair/triple deltas (FehuRaidho 50/50, RaidhoFehu 30/30, IsaRaidho -30/30, FehuFehu 50/25, triple FehuIsaFehu 150/1.5x, FehuFehuIsa 200, IsaIsaFehu -200, etc.) | `rune_pair/triple` |
| `Runes/RuneMatrix.cpp` | 29-68,70-83,206+,682-811 | chain order: runes magnitude, then adjacent pairs, then adjacent triples, peak/trough shock `(peak-trough)*brittleness*mult`, clamp; cost `sum(M^1.2)` | `apply_chain`, oracle |
| `Runes/FieldState.h` | 95-114 | field clamps: Entropy/LifeForce/Resistance/Memory/Space 0..1, T>=0, Void 0..1000 | `apply_chain` |
| `Runes/WaterSphCore.cpp` | 16-31,245-280,282-366 | Poly6 W `315/(64*pi*H^9)*(H^2-r^2)^3`, grad `-945/(32*pi*H^9)*(H^2-r^2)^2*diff`; density `m*W(0,H)+sum m_j W(r,H_j) *1e6`; Tait `P=B((rho/rho0)^7-1)`, B=2000 Pa, rho0=1000; pair `POverRho=(Pi+Pj)/(rhoi*rhoj)*1e10`; equal-mass analytic common force; viscosity `mu*10*W*rel/m`, mu=0.018 Pa*s; gravity 980 cm/s² | `sph_step` (cm internals) |
| `Runes/WaterSphCore.cpp` | 207-243 | CFL substeps `N=ceil(dt/min(0.4H/c,0.4H/vmax,0.125H^2/nu))`, `c0=100*sqrt(B*gamma/rho0)`, `c=c0*(rho_max/rho0)^3` | `sph_cfl_substeps` |
| `Runes/WaterSphCore.h` | 80-83,35-53 | params B=2000, gamma=7, mu=0.018; particle fields float Mass/Density/Pressure/Energy + double Temperature in runtime | `SphArrays` |
| `Runes/WaterSphNeighbors.h` | grid | neighbor rows pair ordering; offline C++ uses direct O(N²) reference for same law | `sph_step` |
| SPH-ADAPTIVE-WORLD-WATER-RD-1 `1d30178d` | package `Game/docs/SPH-ADAPTIVE-WORLD-WATER-RD-1/` | known B2 resting bath FAIL (vmax 11.45 cm/s, pressure err 87.6%), B4 dam break FAIL (75.5%); production SPH stepping OFF | `tools/run_known_fails.py` read-only awlib |
| SMS-RD1-RD2-REMEDIATION-1 `0313e4eb` | preflight/AM-ADAPTIVE | solver not selected, Gate B/C FAIL, strength `NOT_MODELED`, `REVIEW_PENDING` | structural reference-only 1D bar; status BLOCKED |

## 3. Offline abstraction limits (honest)

- C++ kernels are single-file offline transcriptions using `std::chrono` + `rdtsc`; they do not
  link UE symbols. SPH C++ uses O(N²) pairs; runtime uses `FNeighborGrid`; same pair law,
  so speed numbers are **offline reference** not production frame time.
- Gravity C++ keeps a double public state API; FP32/FP16/FIXED conversions are part of the
  measured cost. `FIXED_Q32_MIXED` uses checked int64 Q32.32 multiplication and long-double
  sqrt/reciprocal (mixed transcendental is explicitly labelled); `FP16_emulated` rounds after
  every op using F16C conversion (not a claim of hardware FP16 throughput).
- Thermal/rune/SPH benchmarks are focused loops; no UE actor/component overhead, no Chaos,
  no allocator/GC. Amdahl fractions are not extrapolated to game FPS.
- Build metadata/flags: `tools/run_all.py`, `evidence/build_commands.txt`,
  `evidence/hardware.json`, assembly excerpts `evidence/asm/`.
