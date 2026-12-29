# SOURCE_MAP — internal context (read-only) and external source audit (Gate B, Gate I)

## 1. Internal read-only context branches (git object reads only; no checkout of foreign worktrees)

| Ref | Exact SHA | Paths/symbols checked | Status | EM-relevant finding |
|---|---|---|---|---|
| base `codex/central-integration-1` | `7abb51be6d543091abc9835c6a63f0f2b225ccae` | `Game/Source/Game/Physics/EM*`, `Runes/RunePhysicsComponent.*`, `Magic/CanonicalSpells.cpp`, `Materials/MaterialProfile.*` | VERIFIED_READ | production EM network + gameplay charge; see CURRENT_SYSTEM_AUDIT.md |
| `terralab/am-numerical-core-native-1` | `72763a869ccb2e389324a36182cabd0811cfb9cf` | `Game/docs/AM-NUMERICAL-CORE-NATIVE-1/*`; grep in `Game/Source` for Maxwell/Poisson/Joule/EM | VERIFIED_READ | no EM solver symbols in this branch; numerical core is separate numerical kernels package |
| `terralab/matter-interaction-native-1` | `e781300f8fdd00273754effaecbd5ed22f3efcef` | `Game/docs/MATTER-INTERACTION-NATIVE-1/*`; `Game/Source/Game/Data/MaterialData.*` | VERIFIED_READ | material data loading; no new EM equations |
| `terralab/character-physics-native-1` | `5d6dea12112d840958645c4a3f20b6a023241b51` | branch tree/docs | VERIFIED_READ | no EM-specific symbols found in grep |
| `terralab/world-simulation-native-1` | `acce73593d514351014e3eaf91b3cd29ee588485` | branch tree/docs | VERIFIED_READ | no EM-specific symbols found in grep |
| `terralab/structural-matter-native-1` | `6f23e8ea053966f849fe56a5455922e5de360998` | branch docs | VERIFIED_READ | structural candidate context; no EM solver |
| `terralab/water-system-comprehensive-rd-2` | `021b09293a4fc14e98d69517fb16bba51f3cb20c` | branch docs; water conductivity notes in base | VERIFIED_READ | water/ice salinity/SPH constraints remain (SPH stepping OFF); not EM |
| `terralab/water-adaptive-interface-and-stability-rd-3` | `b51c5ea7ffdfee5ab50e67fe00222ff0438707aa` | branch docs | VERIFIED_READ | water adaptive interface context; DFSPH candidate, mixed resolution FAIL remains |
| `terralab/matter-separation-and-biomechanics-rd-1` | `f6082f32c19552b3a48a5218226bf84466d843ee` | branch docs | VERIFIED_READ | biomechanics context only |
| `terralab/physical-crafting-and-manufacturing-rd-1` | `84bee5b0e666a9d4793b08fbceccc934ec4dc1cc` | branch docs | VERIFIED_READ | crafting context only |
| `terralab/spf-am-unified-matter-core-1` | `b9582e2bd83840fd21ba852cd843882cf9cf3415` | `Game/docs/CANON.md`; grep EM terms | VERIFIED_READ | CANON notes EM island: MagneticField test-only, ElectricPotential dead, EM gates pending; consistent with audit |
| `terralab/ars-foundation-1` | `2f6ccceace997fecb9ed2b31d3299443ca014e69` | branch tree | VERIFIED_READ | static visual backend context; no EM solver |
| `terralab/wgs-genesis-foundation-1` | `4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa` | branch docs | VERIFIED_READ | world genesis context only |
| TerraLab R3 | `Game/docs/TERRALAB-R3-PLAY/*` in base | `ALPHA-CORE.md` etc. | VERIFIED_READ | activation cadence context; not modified |
| `wms-01c-r2` | `d46865db` (short, resolved in base worktree list; commit object exists) | `WMS/*` in base | VERIFIED_READ | WMS copper-only charge mirror; current base SHA used for line numbers |
| Cross-System Coupling | UNKNOWN | — | UNKNOWN | branch not present in `git for-each-ref`; not waited for, not modified |

Known limitations preserved and NOT closed by this work: E3 mesh objectivity / fracture energy FAIL;
HIGH-04 dynamic PD ledger open; SPH stepping OFF; DFSPH preferred candidate, mixed resolution and
hydrostatic FAIL; WMS copper-only scoped; SAR/SPF schema mismatch; legacy thermal float/double and
catalog discrepancies. Both dashes, double jump and rune combination freedom are preserved by design
(no gameplay restriction introduced; see RUNE_FIELD_MAPPING.md).

## 2. External source audit (Gate B)

No external code, asset or data file was copied or imported into this package. All Python/C++/HLSL
models are independent implementations of textbook mathematics (Coulomb, FVM/FEM conduction, MNA,
Joule, Biot-Savart/mutual elliptic, Boris, Faraday, Nernst-Planck/SG, Hartmann low-Rm, Yee/CN FDTD).

Attempted verification on 2026-12-24 (network requests; GitHub API returned HTTP 403 for several
repositories; raw license files succeeded for five). Because algorithm files/lines were not audited
at an exact commit for every project, status is honest:

| Project | Official repository attempted | Exact commit | LICENSE evidence | Status | Why relevant / not imported |
|---|---|---|---|---|---|
| MFEM | `mfem/mfem` | UNKNOWN (API 403) | BSD-3-Clause text fetched from `raw.githubusercontent.com/mfem/mfem/master/LICENSE` (LLNS 2010-2026) | LICENSE_VERIFIED, DOC_ONLY | high-order FEM electrostatics reference; only math comparison; no code copied |
| Meep | `NanoComp/meep` | UNKNOWN (API metadata has `default_branch=master`, no commit SHA) | GitHub API metadata `license.spdx_id=GPL-2.0` | METADATA_ONLY | FDTD reference; GPL-2.0 not auto-compatible; no import; deferred |
| WarpX | `ECP-WarpX/WarpX` | UNKNOWN (API 403) | BSD-3-Clause-like LBNL/LLNL text fetched from `raw.githubusercontent.com/ECP-WarpX/WarpX/development/LICENSE.txt` | LICENSE_VERIFIED, DOC_ONLY | explicit PIC/FDTD reference for future plasma; no import, deferred |
| Project Chrono | `projectchrono/chrono` | UNKNOWN (API 403) | BSD-3-Clause text fetched from `raw.githubusercontent.com/projectchrono/chrono/main/LICENSE` | LICENSE_VERIFIED, DOC_ONLY | multibody/electromechanical DTO reference; no import |
| The Powder Toy | `ThePowderToy/The-Powder-Toy` | UNKNOWN (API 403) | GPL-3.0 text fetched from `raw.githubusercontent.com/ThePowderToy/The-Powder-Toy/master/LICENSE` | LICENSE_VERIFIED, DOC_ONLY | gameplay cellular EM ideas only; GPL-3 not compatible for copy; no import |
| Elmer FEM | `ElmerCSC/elmerfem` | UNKNOWN (API 403) | UNVERIFIED in this session | UNVERIFIED | multiphysics FEM reference; no import |
| OpenFOAM | `OpenFOAM/OpenFOAM-dev` (or Foundation) | UNKNOWN | UNVERIFIED in this session | UNVERIFIED | MHD/CFD reference; GPL family caution; no import |
| ngspice | `ngspice/ngspice` (mirror) | UNKNOWN | UNVERIFIED in this session | UNVERIFIED | MNA/sparse circuit reference; no import |
| GetDP / Gmsh | `getdp/getdp`, ONELAB gmsh (GitLab upstream) | UNKNOWN | UNVERIFIED in this session | UNVERIFIED | FEM mesh/solver reference; no import |

Rules applied: metadata/README not treated as algorithm verification; closed internals UNKNOWN;
404/403 not treated as license permission; GPL/AGPL/LGPL/EUPL not assumed compatible; nothing
borrowed => LICENSE_NOTICES.md contains only attribution of knowledge references, no copied fragments.
