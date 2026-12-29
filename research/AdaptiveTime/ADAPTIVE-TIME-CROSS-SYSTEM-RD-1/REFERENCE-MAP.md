# REFERENCE-MAP — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

Repository/version metadata was fetched read-only from official GitHub/GitLab APIs
on 2026-12-26 (same pinned metadata as RD-2; no source code copied). Publication
metadata not fetched via a DOI/publisher API in this session is marked
`SOURCE_NOT_VERIFIED` (bibliographic citation known, not network-verified).
Licenses with GPL/LGPL/MPL terms were used for reading concepts only; the
prototype is independently written C++17 under `tools/`.

| Ref | Source / version observed | License | Primary publication / doc | Mechanism used in RD-1 | Verification |
|---|---|---|---|---|---|
| R1 LAMMPS | https://github.com/lammps/lammps release `stable_30Sep2026_update2` (2026-12-13), default `develop` | GPL-2.0 | `docs.lammps.org` `run` / `Respa` / `neigh_modify` (r-RESPA, multiple time step, skin/Verlet); Tuckerman et al., J. Chem. Phys. 97 (1992) 1990–? (`SOURCE_NOT_VERIFIED`); Plimpton JCP 117 (1995) 1–19 (`SOURCE_NOT_VERIFIED`) | Multiple-time-step ordering and skin rebuild concepts; our synchronous integer-multiplier scheme and hysteresis controller are independent; no GPL code copied | Repo/license metadata verified 2026-12-26; publications `SOURCE_NOT_VERIFIED` |
| R2 GADGET-4 | official page https://wwwmpa.mpa-garching.mpg.de/gadget4/; public mirrors show GPL-3.0 | GPL-3.0 (mirrors; official tarball license not fetched) | Springel et al., MNRAS 506 (2021) 2871, doi 10.1093/mnras/stab1855 (`SOURCE_NOT_VERIFIED`) — hierarchical time steps, tree; Gadget-4 docs | Hierarchical power-of-two levels compared conceptually to fixed/global/integer multiples; no gravity/tree added; no code copied | Official page reachable; license mirrors; publication `SOURCE_NOT_VERIFIED` |
| R3 AMReX | https://github.com/AMReX-Codes/amrex release `26.12` (2026-12-01), default `development` | BSD-3-Clause (GitHub API NOASSERTION; `LICENSE` raw 200) | Zhang et al., JOSS 2019, doi 10.21105/joss.01370 (`SOURCE_NOT_VERIFIED`); AMReX docs AMR/subcycling/refluxing | Synchronous subcycling + conservative reflux/interface exchange concept; our GridStepper pending flux is the 1-D analogue; no AMR introduced (no field mesh on production hot path) | Repo/license verified; publication `SOURCE_NOT_VERIFIED` |
| R4 OpenFOAM | https://github.com/OpenFOAM/OpenFOAM-dev default `master`, tags `version-14/13/12`; no latest release API | GPL-3.0 (project; OpenFOAM-dev repo API NOASSERTION) | OpenFOAM User Guide: `adjustTimeStep`, `maxCo`, `maxDeltaT`, adaptive explicit time stepping; Weller et al. 1998 (`SOURCE_NOT_VERIFIED`) | `maxCo`/stability-bounded local dt and hysteresis comparison; no GPL code copied; not relevant to implicit pressure/heat solver scope here | Repo metadata verified; project license; publication `SOURCE_NOT_VERIFIED` |
| R5 Event-driven simulation (DEVS) | Zeigler/Bernard/Praehofer DEVS formalism (book/paper; no URL fetched) | n/a (bibliography only) | Zeigler et al., *Theory of Modeling and Simulation* (2nd ed. 2000) / DEVS discrete-event scheduling (`SOURCE_NOT_VERIFIED`) | Exact due-tick event queue, priority due ordering, deterministic tie-break `seq`, bounded queue/backpressure, snapshot+event-tail replay (also aligned with local WorldSimulation RD-1 evidence) | `SOURCE_NOT_VERIFIED`; local WorldSimulation-RD-1 prototype/docs read (33/33 tests, 11/11 mutants) |
| R6 SPF Spatial Thermal / Representation dirty cells | local `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` (local docs/core) | project | `SPF-SPATIAL-THERMAL-CONDUCTION-1.md`, `SPF-ADAPTIVE-INDICATORS.md`, `SPF-REPRESENTATION-MAPPING.md`, `Core/include/spf/SpatialThermal.h`, `RepresentationMapping.h` | Stability auto-substeps `h <= 0.5*min(C/S)`, typed `REFUSED_DT_STABILITY_BUDGET`, idle equilibrium no-op, dirty cells sorted + 3x3 propagation, FIFO starvation/aging research | Local evidence read; not compiled/rerun here; RD_ONLY |
| R7 MatterInteraction RD-1 CVG | local `Game-MatterInteraction-RD-1` package | project | `REPORT.md`, `INTEGRATION_HANDOFF.md`: sparse active CVG, event queue bounds 4096/512, order-permutation 0 vs 2.359 K, active chunk work reduction 27.06x, 8/8 mutants | Archived symmetric flux/order-independent idea and active-chunk event-driven concept; not integrated; DEFER production | Local evidence read; RD_ONLY Python |
| R8 WorldSimulation RD-1 | local `Game-WorldSimulation-RD1` package | project | `REPORT.md`: event queue `when <= sim_time`, single `sim_time_s`, snapshot+event-tail sha256 replay, 4 steps vs 604800, 33/33 tests, 11/11 mutants | Event-driven scheduling and snapshot/replay contract; no production clock API; DEFER | Local evidence read; RD_ONLY Python |
| R9 SAR AdaptiveController/WorkScheduler | local `SangiusAdaptiveRuntime` | project | `ADAPTIVE-CONTROLLER-CONTRACT.md`, `WORK-SCHEDULER-CONTRACT.md`; 23/23 C++, p95 window/dwell/cooldown/stale hold, DRR classes/aging/reserve | Priority classes, aging, stale generation, cooldown/dwell hysteresis concepts for prototype EventQueue/controllers; no bridge; DEFER/REJECT new controller | Local evidence read; RD_ONLY standalone |
| R10 WMS-01C-R2/R3 | local `Game-WMS-01C-R2` | project | WMS lifecycle/lease/CAS/generation/bounded queue (16), canonical JSON/checksum, local tests; R3 blocked review | Snapshot version/generation/checksum/stale rejection pattern in E7 surrogate; production ZoneDisk already has version/checksum; no new WMS | Local evidence read; RD_ONLY / integration BLOCKED |
| R11 ARS spatial hysteresis | local `Game-ARS-02` | project | `ArsSpatialPolicy`: hysteresis ratio 1.15, dwell 0.2 s, teleport epoch; visual-only, no physics | Hysteresis/anti-chatter concept only; not used for physics time | Local evidence read; RD_ONLY/frozen |
| R12 Adaptive precision RD-1 | local `Game-AdaptivePrecision` | project | `AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1`: 0.8/0.2 budget hysteresis, hold 5, no-hysteresis increases transitions 5 vs 3 | Hysteresis caution (no-hysteresis churn) referenced; not precision adoption | Local evidence read; REVIEW_PENDING |
| R13 Water RD-3 / SPH adaptive RD-1 | local `Game-WaterAdaptiveRD3`, `Game-SPH-ADAPTIVE-WATER-RD-1` | project | adaptive CFL frame, rho guard retry/rollback, activation hysteresis, 1 rebuild vs 10 Verlet; B2/B4 FAIL preserved | Conceptual stability/CFL/hysteresis limits; no production SPH step enabled | Local evidence read; RD_ONLY |
| R14 RD-2 continuation | local commit `ab4f3497`, `Game-SimulationOptimizationRD2/.../SIMULATION-OPTIMIZATION-RD-2` | project | C1+C2/C3 ADOPT_WITH_CONDITIONS, parity 19/19, mutants 14/14, dense negative 0.93x/0.97x; UE/GPU NOT_RUN | Carried forward as prior constraints; not re-researched nor claimed as production acceptance | Local committed package read; self-check PASS |

## Adopted vs rejected

- Adopted concepts: synchronous subcycling with conservative interface ledgers
  (AMReX analogue), multiple/hierarchical time-step levels (LAMMPS/GADGET-4
  analogue), stability-bounded adaptive step selection and hysteresis
  (OpenFOAM/SPF/SAR analogues), bounded event scheduling with exact due time and
  snapshot replay (DEVS/WorldSim/WMS analogues).
- Rejected/not implemented: asynchronous local clocks, tree/N-body long-range
  coupling (GADGET), AMR fields/MG (AMReX/OpenFOAM solvers), implicit pressure
  solvers, GPU residency/sparse bricks/matrix-free FEM, new central scheduler.
  Reasons: production systems are local-range or not linked; physics blockers
  (SPH/SMS) unresolved; GPU/RHI NOT_RUN; mandate forbids duplicate architecture.
