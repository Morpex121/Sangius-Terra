# LICENSE_MATRIX

Access date: 2026-12-24. This package copies **no** external source code, YAML, data rows,
textures, audio or other assets. External files were fetched only to a temporary directory for
line/symbol evidence; they are not committed. References below are design/evidence citations.

| Source / component | Pin | License (evidence) | Use in this package | Obligations / status |
|---|---|---|---|---|
| The Powder Toy (whole repo) | `302ef02aa7712f4da5b6621a82f8249c96b92913` | GPL-3.0 (`LICENSE`; `README.md:13` says GPL) | Read-only reference for cellular model, air grid, heat/phase transitions | No code/assets copied; no derivative GPL code distributed. Any future reuse would require GPL compliance review. **REFERENCE_ONLY** |
| TPT listed dependencies (bzip2, FFTW, JsonCpp, libcurl, libpng, Lua/LuaJIT, Mallangche, mbedtls, SDL) | versions UNKNOWN | README lists dependencies but versions/licenses not audited in this pass | None copied/installed | **UNKNOWN / PARTIAL** — do not assume compatible; separate audit required if ever linked |
| Space Station 14 content repo | `d42c9c4e0687b8ab9f45336f371b5a9e685ea5de` | Code MIT (`LICENSE.TXT`; `README.md:61-63`). Most assets CC-BY-SA 3.0; some assets CC-BY-NC-SA 3.0 or similar (`README.md:65-68`) | Read-only reference for `GasMixture`, tile atmosphere active/staged processing, LINDA archive, Monstermos, gas reaction prototypes; inspected only | No code/YAML/assets copied. **REFERENCE_ONLY**; asset-NC and CC-BY-SA obligations noted, no asset use |
| RobustToolbox | `e78a51d5ee9b5d86db8ce552dc593df092cd0407` | Code before 2019-03-13 GPLv3, after that MIT (`legal.md`; `LICENSE-GPLv3.TXT`, `LICENSE-MIT.TXT`); assets CC-BY-SA 3.0 (`legal.md`, `LICENSE-ASSETS.TXT`) | Read-only reference for entity-system update order, fixed-tick loop, chunk partition, physics islands/sleep, bounded queue, end-of-tick event queue | No code/assets copied. Mixed GPL/MIT history means a future code reuse needs per-file provenance; **REFERENCE_ONLY** |
| SangiusPhysicsFramework (SPF) | `f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8` | Project-internal; no license file added/changed by this gate | Read-only contract/architecture reference (`SpatialThermal.h`, `Integration/TerraLab/`) | No SPF files modified/copied; **read-only** |
| SangiusAdaptiveRuntime (SAR) | `20b3162ca1ce0ee64bca16523cc376f42d8fab24` | Project-internal; README says SAR license is owner decision, no license added | Read-only budget/scheduler contract reference | No files modified; **read-only**, no actuator claim |
| WMS worktree `Game-WMS-01C-R2` | `d46865db81fd4430a82ced03110fbd3233087123` | Project-internal | Read-only status/contract reference | No files modified; copper-only scope, **read-only** |
| ARS worktree `Game-ARS-02` | `f7a0f5334cdf2386c60c95ef5162bf5f51074d6f` | Project-internal | Read-only status/API/blocker reference | No files modified; default OFF, **read-only** |
| WGS worktree `Game-WGS` | `4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa` | Project-internal | Not needed in this gate; pin recorded only | Not touched |
| Original R&D code/docs in this directory | new worktree changes | Original work by this session; no third-party snippet copied | Offline Python prototype, tests, docs, raw results | No external license applies; project owner decides project license |

## Source-file notes

- SS14 `Resources/Prototypes/Atmospherics/gases.yml` and `reactions.yml` were read only to
  understand data structure (molar heat capacity/mass, reaction temperature/mole requirements,
  priority). They are not copied into this package.
- TPT GPL header applies to the whole TPT program; reading and citing file paths/symbols/line
  numbers is not copying program code. No TPT algorithm code was transplanted; the Python
  prototype implements standard finite-volume/control-volume formulas independently.
- Robust `legal.md` split is by contribution date, not file extension. Referenced files are at
  HEAD and not redistributed here; future reuse must establish file-level permission.
- No third-party package is imported by the offline prototype (Python standard library only), so
  no runtime dependency license graph is introduced.
