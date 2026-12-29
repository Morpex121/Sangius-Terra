# SOURCE_MAP — Gate B

Fetched live on 2026-12-24 from `api.github.com` / `raw.githubusercontent.com`; exact commit SHAs are
the repository default-branch HEAD at fetch time (mutable; recorded in `raw/source_evidence.json`).
No source code files were downloaded for copying. Only repository metadata and license files were
read. Categories: `COPY_ALLOWED`, `REIMPLEMENT_FROM_PUBLIC_METHOD`, `REFERENCE_ONLY`, `UNKNOWN`.

| Source | URL / ref | HEAD SHA (fetched) | License (verified from API / LICENSE file) | Classification | Useful for | Assumptions / limits |
|---|---|---|---|---|---|---|
| Manifold | https://github.com/elalish/manifold | `2b2276c838a5af95574192b308a586d6ce1db896` (master) | Apache-2.0 (GitHub license API) | COPY_ALLOWED (with NOTICE) | robust mesh boolean / CSG removal, manifold guarantees | C++ library; not vendored here; would need owner approval before adding dependency |
| Open CASCADE (OCCT) | https://github.com/Open-Cascade-SAS/OCCT | `bac8398664193b20ae1c9d19f9fa7807b725ce0f` (master) | LGPL-2.1 (`LICENSE_LGPL_21.txt` fetched) | REIMPLEMENT_FROM_PUBLIC_METHOD / REFERENCE_ONLY | B-Rep modeling ideas, fillet/cut operations | LGPL obligations on combined work; do not copy files without decision; domain is CAD, not realtime |
| libigl | https://github.com/libigl/libigl | `6ef11ac680bb75910698443206ef8de21899f03d` (main) | GitHub API says GPL-3.0; repo also has `LICENSE.MPL2` (MPL-2.0) fetched | REFERENCE_ONLY (per-file license ambiguity) | mesh processing, inertia/volume routines | license varies by file; must check each file; GPL/MPL incompatible with closed code without decision |
| CGAL | https://github.com/CGAL/cgal | `6884afb24ac5937ff067d279b839423b33d61441` (main) | GitHub API NOASSERTION; `LICENSE.md` fetched: per-package licenses, CC0 for some files | REFERENCE_ONLY / UNKNOWN per module | exact predicates, booleans, hulls | multi-license by package (GPL/LGPL); check module before any use |
| MOOSE | https://github.com/idaholab/moose | `83b82a4f0841978d4947bf8c9e6f35cc34fbba24` (next) | LGPL-2.1 (API) | REFERENCE_ONLY | phase-field, material models, FEM architecture | large FEM framework; not realtime game runtime |
| DAMASK | https://github.com/damask-multiphysics/DAMASK | `542fc771d3345b0dd441b70c5a61fa6bc062e5f3` (master) | AGPL-3.0 (`LICENSE` fetched: GNU Affero) | REFERENCE_ONLY (copyleft) | crystal plasticity, homogenization | AGPL incompatible with project; do not copy |
| OpenPhase | attempted `OpenPhase/OpenPhase` and `openphase/openphase` | API 404, LICENSE 404 | UNKNOWN | UNKNOWN / UNAVAILABLE | phase-field solidification candidate | repository not located at guessed URLs; do not assume internals |
| Project Chrono | https://github.com/projectchrono/chrono | `7d1f3b56655bead20ecb038419b612a7103e0c8b` (main) | BSD-3-Clause (API) | REFERENCE_ONLY / REIMPLEMENT_FROM_PUBLIC_METHOD | multibody, granular, contact solver design | unrelated to UE Chaos; reference architecture only |
| SOFA | https://github.com/sofa-framework/sofa | `c40c79f68e01c521f44d7bec6159231726bee4d6` (master) | LGPL-2.1 (API) | REFERENCE_ONLY | soft-body/cohesive/FEM architecture | LGPL; not copied |
| iMSTK | attempted `iMSTK/iMSTK` | API 404, LICENSE 404 | UNKNOWN | UNKNOWN / UNAVAILABLE | surgical simulation, cohesive | wrong org/name not found; no claim |
| Cataclysm-DDA | https://github.com/CleverRaven/Cataclysm-DDA | `39571268b92b8e63777a2b2986ad86e83eb0ff15` (master) | CC-BY-SA-3.0 (`LICENSE.txt` fetched) | REFERENCE_ONLY (share-alike content) | crafting recipe UX, process chains | content license not compatible for copying assets; design reference only |
| OpenClonk | https://github.com/openclonk/openclonk | `556e103790eab36e9c0aa92830cc2b12c78ac877` (master) | ISC for code (`COPYING` fetched), assets may differ | REFERENCE_ONLY | object interaction/automation patterns | asset directories may have separate terms; no assets copied |
| TerraFirmaCraft | https://github.com/TerraFirmaCraft/TerraFirmaCraft | `1536d39567af5e371271f081b55469d378c32333` (1.21.x) | EUPL-1.2 (API) | REFERENCE_ONLY | knapping/anvil/forging gameplay concepts | EUPL; no code/assets copied |
| Tinkers' Construct | https://github.com/SlimeKnights/TinkersConstruct | `3975c82d58b343fbc87e53919b211fb04ae42751` (1.20.1) | MIT (API) | REFERENCE_ONLY / REIMPLEMENT_FROM_PUBLIC_METHOD | material part/modifier data-driven design | MIT applies to repo license; still verify individual assets if ever copied; not copied |
| FreeCAD | https://github.com/FreeCAD/FreeCAD | `a98869b38b41610780199fcbc162e72b7d86cee2` (main) | LGPL-2.1 (API) | REFERENCE_ONLY | parametric process/feature tree and UI workflows | LGPL; reference only |
| Vintage Story API | attempted `anvildev/vintagestory-api` / `anegostudios/vsapi` | 404 | UNKNOWN (closed game; public API parts unverified) | UNKNOWN | only public behavior if confirmed | internals UNKNOWN; no code copied |

## Public methods referenced (not code copied)

- J2 radial return with isotropic hardening: standard computational plasticity formulation
  (Simo & Taylor, CMAME 1985, DOI `10.1016/0045-7825(85)90070-2`; Simo & Hughes,
  *Computational Inelasticity*, Springer 1998, DOI `10.1007/b98846` — metadata only, no full-text access claimed).
- Phase kinetics: Avrami JMAK form (Avrami, J. Chem. Phys. 7, 1103 (1939), DOI `10.1063/1.1750380`);
  in this package used only as a synthetic `ESTIMATE` model, not calibrated hardness.
- Bilinear cohesive traction-separation: standard damage-mechanics textbook relation
  `Gc = 0.5 * sigma_max * delta_c`; mesh-objectivity aspect remains OPEN (E3-linked).
- Archard wear: `V = K * F_N * s / H` (Archard 1953, J. Appl. Phys. 24, 981; DOI `10.1063/1.1721448`
  by public citation; synthetic calibration only).
- Manifold / OCCT / CGAL used only as conceptual references for robust CSG; the CPU prototype uses its
  own convex half-space clip implementation in `scripts/craftexp/geometry.py`.

## Raw evidence

`raw/source_evidence.json` stores fetch status, exact URLs, commit SHAs, license identifiers and
short fetched license excerpts. Anything not fetched live is explicitly `UNVERIFIED` or `UNKNOWN`.
