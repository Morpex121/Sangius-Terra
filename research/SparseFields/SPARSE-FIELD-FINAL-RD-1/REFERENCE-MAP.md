# REFERENCE-MAP — SPARSE-FIELD-FINAL-RD-1

Repository/version metadata fetched read-only from official GitHub/GitLab APIs on
2026-12-26 (same pinned metadata as RD-2/RD-1). Publication citations not
DOI-fetched in this session are marked `SOURCE_NOT_VERIFIED`. No external code
was copied; all prototypes are independently written C++17 under `tools/`.
GPL/LGPL/MPL projects were used as conceptual reading only.

| Ref | Primary source / version observed | License | Publication / limitation | Used in RD-1 |
|---|---|---|---|---|
| R1 AMReX | https://github.com/AMReX-Codes/amrex release `26.12` (2026-12-01), branch `development` | BSD-3-Clause (API NOASSERTION; `LICENSE` raw 200) | Zhang et al., JOSS 2019 doi 10.21105/joss.01370 (`SOURCE_NOT_VERIFIED`); AMR, subcycling, refluxing | Concepts: conservative face flux / subcycling / halo boundaries. We did not add AMR fields to production; our 2-D sparse tiled grid and 1-D 2:1 refinement are independent prototypes. |
| R2 OpenVDB | https://github.com/AcademySoftwareFoundation/openvdb release `v14.0.0` (2026-10-29), branch `master` | Apache-2.0 per GitHub API 2026-12-26 (historically MPL-2.0; LICENSE file not fetched this session) | Museth, ACM TOG 32(4) 2013, doi 10.1145/2487228.2487235 (`SOURCE_NOT_VERIFIED`); sparse voxel volumes | Concepts: compact blocks, occupancy/metadata overhead, sparse active regions. No OpenVDB code copied; production `RuneRoomSparseVoxel` already exists and was not modified. |
| R3 NanoVDB | https://github.com/AcademySoftwareFoundation/openvdb/tree/master/nanovdb (part of 14.0.0) | Apache-2.0 (same repo; API/license caveat above) | Museth NanoVDB (SIGGRAPH/TOG; `SOURCE_NOT_VERIFIED`) | GPU residency/compact sparse lookup screening only; GPU/RHI NOT_RUN, no GPU prototype; VRAM bytes are estimates only. |
| R4 OpenFOAM | https://github.com/OpenFOAM/OpenFOAM-dev rolling `master`, tags `version-14/13/12` | GPL-3.0 (OpenFOAM Foundation) | OpenFOAM User Guide adaptive time / matrix solvers (`adjustTimeStep`, `maxCo`, `maxDeltaT`); Weller et al. 1998 (`SOURCE_NOT_VERIFIED`) | Solver/linear-system and adaptive-step concepts only; no GPL code copied; CG/geometric MG independently implemented. |
| R5 MFEM | https://github.com/mfem/mfem release `v4.10` (2026-09-01), branch `master` | BSD-3-Clause | MFEM matrix-free FEM/preconditioners (doi 10.1016/j.softx.2021.100566, `SOURCE_NOT_VERIFIED`) | Matrix-free stencil and preconditioned CG concepts; our operator is a simple 5-point FV/FD SPD stencil, not a FEM library integration. |
| R6 PETSc | https://github.com/petsc/petsc, branch `main` (latest release tag not returned by API in session) | BSD-2-Clause | PETSc (Balay et al.; docs `petsc.org`) Krylov/preconditioner contracts (`SOURCE_NOT_VERIFIED` version) | Concepts: SPD CG only, residual vs true residual/solution error, preconditioner setup vs re-solve; no code copied. |
| R7 HYPRE | https://github.com/hypre-space/hypre release `v3.2.1` (2026-11-03), branch `master` | API NOASSERTION (LLNL/open-source; license file not fetched) | HYPRE parallel multigrid / BoomerAMG docs (`SOURCE_NOT_VERIFIED`) | Multigrid concept/contrast limitations; geometric V-cycle implemented independently; no HYPRE code copied. |
| R8 RD-2 neighbor optimization | local commit `ab4f3497`, `Game-SimulationOptimizationRD2/Game/docs/R&D/SIMULATION-OPTIMIZATION-RD-2/` | project | C1+C2 CSR/half-pairs ADOPT_WITH_CONDITIONS, C3 Verlet ADOPT_WITH_CONDITIONS + dense negative 0.93/0.97; 19 parity, 14 mutants; UE/GPU NOT_RUN | Provenance and constraints carried into final handoff; not re-researched here. |
| R9 RD-1 adaptive time | local commit `1ea59078e705505bae039c16026f05a441c04bf0`, `Game-AdaptiveTimeRD1/Game/docs/R&D/ADAPTIVE-TIME-CROSS-SYSTEM-RD-1/` | project | multirate, exact remainder, sleep/wake, bounded queue, snapshot; E3 energy FAIL, E2 adaptive FAIL, E10 churn fallback, E9 SURROGATE_NOT_SMS; 18/18 mutants | `common.hpp` / `event_queue.hpp` copied with provenance comments; only passed time modes used for C5 (no E3 energy claim, no E2/E10 failing modes adopted). |
| R10 prior packages | MatterInteraction RD-1 `becf3ed7`; WorldSim RD-1 `f774594c`; Structural RD-1 `f9d4885e`, RD-2 `cd4ef790`, Reference `61db3d35`, Remediation `0313e4eb`; ARS-02 `f7a0f533`; WMS-01C-R2 `d46865db`; WGS `4da50c0d`; Water RD-3 `b51c5ea7`; SPH adaptive `1d30178d`; SAR `20b3162`; SPF `f57118e` | project/external project licenses | prior reports read; statuses preserved; no package accepted as production without owner/independent review | Consolidated in `FINAL-RD-INTEGRATION-HANDOFF.md`; no new production integration. |
| R11 production contract sources | `Game/Source/Game` base `edf378e7`: SIM-LOAD, SimLoadShard, ZoneDisk/ZoneState, WaterSph, ThermalPropagation, RuneFieldChaos, RunePhysicsWorldSubsystem, RunePhysicsStepTime, GameTimeSubsystem | project | production is the authority for contracts; see `ALGORITHM-MATRIX.md` and prior audits | Read-only pins; no production files modified. |

## Method selection (GATE B) and applicability

| Mathematical type | Where in project | Chosen minimal kernel | Rejected / not applied |
|---|---|---|---|
| Local heat flux (parabolic/diffusive) | thermal/contact/lake/phase fields | 2-D cell-centered conservative finite-volume sparse tiled grid + dense SoA/AoS reference; 1-D 2:1 adaptive refinement | No AMR production integration; no OpenVDB dependency; phase is surrogate enthalpy only |
| Elliptic SPD (Poisson/variable k/Neumann) | no production elliptic field solver on master (FieldResolution is coverage math, RuneFieldChaos is force callback) | matrix-free 5-point operator; Jacobi, CG, geometric MG V-cycle, MGPCG | CG is refused on non-SPD; no CG for hyperbolic/advection; no multigrid claim for non-SPD/general contrast |
| Hyperbolic/advective | prior RD-1 wave/reaction surrogate | not re-run; RD-1 E3 energy FAIL preserved; C5 only exact tick/pending/event/snapshot contracts | No E3 energy adoption; no production SPH stepping |
| Long-range/tree/FFT | not present in production fields (44-rune magic is contract state, not a grid PDE) | not applicable | No GADGET/PETSc/HYPRE tree/FFT integration |
| Gameplay abstract fields/runes | `RuneFieldChaos`, `FieldState`, `RuneFieldSI` | untouched; no equations invented | 44-rune canon and pairs/triples untouched |

Reference scale: target laptop RTX 3060 Laptop 6 GB, i5 10th gen, 32 GB RAM.
CPU measurements here are not GPU/FPS claims; VRAM budget is an estimate only.
