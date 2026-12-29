# LICENSE_MATRIX.md — STRUCTURAL-REFERENCE-RD-1

Access date: 2026-12-24. No external source code, meshes, textures, data files or assets
were copied into this package. Reference projects were read via public GitHub/raw
endpoints or public documentation only.

| Project | Pin / version | License evidence | Compatibility with this repo / use in RD | Code/assets copied? |
|---|---|---|---|---|
| Rigs of Rods | commit `02b1e08a887f1da07250c8e0b5f780d4c0986258` (2026-12-21) | GPL-3.0 (GitHub API license; root `COPYING` GPLv3 text; file headers e.g. `source/main/physics/ActorForcesEuler.cpp:1-17`) | Copyleft GPL-3.0: copying source into this proprietary-style game codebase would impose GPL; not done. Only factual principles/line references recorded in SOURCE_MAP. | NO |
| BeamNG.drive | proprietary; docs observed 2026-12-24, page header Patch Notes 0.40.2.0; no source pin | Closed source / commercial EULA; documentation copyright BeamNG GmbH; GitHub API not applicable | Documentation facts only (Node/Beam soft-body, 2000 Hz physics); internal implementation `UNKNOWN`; no code/assets used. | NO |
| Teardown | proprietary; scripting API page "Teardown scripting API (2.3.0)" observed 2026-12-24; no source pin | Closed source / proprietary EULA; public API documentation only | API-level facts only (voxel Shape owned by Body, dynamic/static functions, MakeHole/Explosion/SplitShape); internal voxel connectivity `UNKNOWN`; no code/assets used. | NO |
| Cortex Command Community Project Source | commit `6537c94eb3b0c60c7e93dc3a200cc4b75cecd819` (2024-01-05) | AGPL-3.0 (GitHub API license; root `LICENSE` AGPLv3 text); separate third-party licenses under `Licences/` and `external/sources/*` | AGPL-3.0 copyleft/network clause: copying code would require AGPL compliance; not done. Only factual principles/line references recorded. | NO |
| External Rust/Python packages used locally (Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1) | runtime environment in manifest | Installed in system Python; not vendored | Used as general numerical libraries; no project code copied. | NO |
| This RD package (`Game/docs/STRUCTURAL-REFERENCE-RD-1/`) | worktree branch `terralab/structural-reference-rd-1` | Original independent implementations written for this task; project-internal docs/evidence; no separate public license granted | Owned by project; reference-only with prior SMS RD/Audit packages. | N/A |

## Notes

- Rigs of Rods and Cortex Command licenses are incompatible with copying code into a
  closed-source shipping product without releasing under GPL/AGPL respectively; therefore
  all prototypes in `src/structural_ref/` are independent Python implementations from
  textbooks/first principles (triangular axial lattice, Q4 plane stress, damage law,
  union-find/BFS connectivity, rigid disk impulse), not ports.
- BeamNG and Teardown are proprietary; their documentation is cited only for publicly
  stated architecture/API behavior. No closed-source internals were reconstructed as
  established fact; such items are marked `UNKNOWN`.
- Prior project packages (SMS RD-1/RD-2/RD-3/remediation/audit) were read-only; no license
  or content was altered.
