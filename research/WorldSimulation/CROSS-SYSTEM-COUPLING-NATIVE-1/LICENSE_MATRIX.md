# LICENSE_MATRIX — CROSS-SYSTEM-COUPLING-NATIVE-1

## Task package license provenance
All code and documents in this package (`src/cpp/CrossSystem*`,
`tests/harness/*`, `scripts/*`, MD/JSON) are original clean-room authoring for
CROSS-SYSTEM-COUPLING-NATIVE-1. No candidate branch code was copied wholesale.
No third-party file with incompatible or unknown license was copied.

## Candidate inputs (read-only; no code imported)

| Candidate | SHA | License evidence in candidate |
|---|---|---|
| STRUCTURAL-REFERENCE-RD-1 | `61db3d35...` | `LICENSE_MATRIX.md` present in package |
| MATTER-INTERACTION-RD-1 | `becf3ed7...` | `LICENSE_MATRIX.md` present |
| WORLD-SIMULATION-RD-1 | `f774594c...` | `LICENSE_MATRIX.md` present |
| CHARACTER-PHYSICS-RD-1 | `03fc96a0...` | `LICENSE_MATRIX.md` present |
| AM-NUMERICAL-CORE-NATIVE-1 | `72763a86...` | in-repo original, manifest lists files |
| WORLD-SIMULATION-NATIVE-1 | `acce7359...` | manifest lists files; no third-party code |
| CHARACTER-PHYSICS-NATIVE-1 | `5d6dea12...` | manifest lists files; in-repo original |
| MATTER-INTERACTION-NATIVE-1 | `e781300f...` | manifest lists files; in-repo original |
| STRUCTURAL-MATTER-NATIVE-1 | `6f23e8ea...` | manifest lists files; in-repo original |
| WATER-SYSTEM-COMPREHENSIVE-RD-1 | `40eb6a52...` | `LICENSE_MATRIX.md` present |
| WATER-SYSTEM-COMPREHENSIVE-RD-2 | `021b0929...` | `LICENSE_NOTICES.md` present |
| WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 | `b51c5ea7...` | `LICENSE_NOTICES.md`; SPlisHSPlasH MIT-derived DFSPH clean-room port notice, CompactNSearch/splashsurf references documented, DualSPHysics LGPL-2.1 not ported |
| MATTER-SEPARATION-AND-BIOMECHANICS-RD-1 | `f6082f32...` | `LICENSE_MATRIX.md` present |
| PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1 | `84bee5b0...` | `LICENSE_MATRIX.md` + `LICENSE_NOTICES.md` present |
| SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1 | `70bbb4de...` | `LICENSE_MATRIX.md` present |
| ELECTROMAGNETIC-MATTER-INTERACTION-RD-1 | `3e2d2f22...` | `LICENSE_MATRIX.md` + `LICENSE_NOTICES.md` present |

## Rule for Codex
Before porting any candidate source, re-read its LICENSE_MATRIX/NOTICES at the
exact SHA in `INPUT_LOCK.json` and follow its attribution requirements. Our
`src/cpp` adapters intentionally re-author contracts and do not embed
third-party code. Unsupported EM B-H/PIC/MHD/FDTD remain deferred, no invented
material/biological properties.
