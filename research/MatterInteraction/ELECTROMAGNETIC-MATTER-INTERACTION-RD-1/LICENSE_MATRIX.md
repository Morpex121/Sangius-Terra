# LICENSE_MATRIX — external projects considered

No external code/assets were copied into this package. All implementation is original, authored in
this package from standard physics/linear-algebra mathematics.

| Project | License (evidence) | Copy/import compatibility | Decision | Borrowed code? |
|---|---|---|---|---|
| MFEM | BSD-3-Clause (LICENSE text fetched 2026-12-24) | permissive, would be compatible with notice | reference only, no import | none |
| WarpX | BSD-3-Clause-style (LICENSE.txt fetched 2026-12-24) | permissive with notice | reference only, no import | none |
| Project Chrono | BSD-3-Clause (LICENSE fetched 2026-12-24) | permissive with notice | reference only, no import | none |
| Meep | GPL-2.0 (GitHub API metadata) | not auto-compatible; owner decision required | reference only, no import | none |
| The Powder Toy | GPL-3.0 (LICENSE fetched 2026-12-24) | not compatible for copying; owner decision required | reference only, no import | none |
| Elmer FEM | UNVERIFIED | unknown | no import | none |
| OpenFOAM | UNVERIFIED | unknown / GPL family caution | no import | none |
| ngspice | UNVERIFIED | unknown | no import | none |
| GetDP / Gmsh | UNVERIFIED | unknown / GPL family caution | no import | none |

Python/numpy/scipy are used as local runtime tools for CPU experiments only; no Python package code
is vendored into the repository. Versions recorded in raw/experiment_results.json (Python 3.14.7,
numpy 2.5.2, scipy 1.18.1).
