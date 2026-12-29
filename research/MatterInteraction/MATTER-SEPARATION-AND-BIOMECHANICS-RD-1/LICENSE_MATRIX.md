# LICENSE_MATRIX — source licenses and reuse policy

Fetched license files and SHA-256 are in `raw/open_source_evidence.json`. No external
code was copied into this package; all `src/` code is original. This matrix records what
*would* be permitted before any future reuse/adaptation.

| Source | Commit | License file inspected | License | Copy into closed game code? | Obligations / notes | Decision in RD-1 |
|---|---|---|---|---|---|---|
| SOFA framework | `c40c79f68e01c521f44d7bec6159231726bee4d6` | file headers (LGPL-2.1 clause lines 6-7), plugin `SofaCarving` headers | LGPL-2.1 (core and SofaCarving files fetched) | Linking possible only with LGPL compliance (relink/replaceable library, source availability); static/verbatim copy is copyleft | Plugin-by-plugin license check required (not all plugins necessarily same); LGPL-2.1 obligations + notice | **Not copied; reference/reimplement only** |
| iMSTK | `4e0ae04a5e78b0f0edcabd676770c02366eb8a4b` | `LICENSE` (Apache License 2.0 lines 1-3), file headers line 3 | Apache-2.0 | Yes with NOTICE + license + changed-file notices | Retain copyright/NOTICE; third-party subcomponents may have other licenses (not fully audited here) | **No code copied**; ideas reimplemented |
| FEBio | `32f11dd163990583f63a352aaf9be32c09ce9f13` | `LICENSE` (MIT), file headers lines 1-21 | MIT | Yes with copyright/permission notice | Copyright University of Utah/Columbia; MIT notice must remain | **No code copied**; formulas verified independently (F02) |
| OpenSim | `7e60ab548bd77562a78d1fdac1447a7bec64c17f` | file headers lines 15-24; repo metadata Apache-2.0 | Apache-2.0 | Yes with notices | Simbody subcomponents may have own terms (not audited deeply) | **No code copied**; reference |
| Chrono | `7d1f3b56655bead20ecb038419b612a7103e0c8b` | `LICENSE`, file headers lines 4-9 | BSD-3-Clause | Yes with copyright notice + disclaimer in source/binary + no endorsement | Retain three clauses | **No code copied**; reference |
| Overgrowth | `245fe482863114038e5c0f8b1f3c169c32f10a9e` (full in raw) | `LICENSE`, `README.md:22-31` | Apache-2.0 (code, "unless otherwise noted"; assets separate) | Code: yes with NOTICE; assets NOT covered by Apache-2.0 | Asset licenses must be checked separately; do not extract game assets | **No code/assets copied**; reference only |
| Cataclysm-DDA | `39571268b92b` (full in raw) | `LICENSE.txt:1` | CC-BY-SA-3.0 Unported (project; third-party libs listed separately e.g. OFL/Apache for fonts) | **Not for direct code copy** into proprietary codebase without share-alike/legal decision | Share-alike; attribution; derivative distribution under same license | **No code copied**; functional anatomy pattern reimplemented originally |
| CGAL | `6884afb24ac5f6e584e8850fbb4d2a2cc4e7bd3b` | `Installation/LICENSE`; `LICENSES/GPL-3.0-or-later.txt`; `LICENSES/LGPL-3.0-or-later.txt`; `Polygon_mesh_processing/package_info/.../license.txt` (`GPL (v3 or later)` / `GPL (v3 or later) AND MIT/X11 (BSD like)`) | Polygon Mesh Processing package: **GPL-3.0-or-later** (parts GPL+MIT); whole CGAL multi-license per package, some LGPL-3.0+ | **No** for GPL packages in closed code; LGPL packages would require LGPL compliance | Package-level license must be checked for each CGAL package; PMP boolean/remeshing = GPL | **Excluded from code reuse**; external/oracle only |
| libigl | `6ef11ac680bb` (full in raw) | `LICENSE.MPL2`, `LICENSE.GPL`, `include/igl/copyleft/cgal/mesh_boolean.h:6` (MPL 2.0 header), `LICENSE.GPL` | Core MPL-2.0; `copyleft/cgal` backend depends on CGAL (GPL-3.0), repo ships GPL file | MPL-2.0 file-level copyleft (modified MPL files must be published); CGAL backend effectively GPL-bound | Keep MPL notices; avoid `copyleft/cgal` unless GPL acceptable | **Excluded from code reuse**; reference only |
| geometry-central | UNRESOLVED (404) | not fetched | UNKNOWN | Not determinable | Source/commit missing from audit; must be re-pinned in a future task | **UNVERIFIED — not used** |
| Manifold | `48cd5251f7b7` (full in raw) | `LICENSE`, file headers lines 1-7 | Apache-2.0 | Yes with NOTICE/license | Attribution; Rust/JS bindings have own package notices (not relevant to C++ core) | **Candidate external geometry backend** if needed later; not integrated |
| UE 5.8 Geometry Framework / DynamicMesh / Chaos | engine installed locally; baseline code uses them | Unreal Engine EULA (not open source; already accepted project dependency) | Proprietary UE license | Already inside UE module dependency graph | No new third-party dependency; module already depends on GeometryFramework/ProceduralMesh | **Primary platform path**; no Build.cs changes in this task |
| Public docs: Dwarf Fortress, Metal Gear Rising | n/a | official docs/pages only, no source | Proprietary / unknown | N/A | Internals UNKNOWN; behavior reference only | **Reference only** |

## Provenance rules applied

1. Every fetched file is recorded with URL at pinned commit, SHA-256, line hits in
   `raw/open_source_evidence.json`; no file content was pasted into `src/`/`tests/`.
2. No heavy dependency was added to the game project; `Game.Build.cs`, `Config`,
   `Content`, `.uproject` are untouched.
3. Our C++ files contain only original code under `MatterSeparationRd`; they do not
   reproduce FEBio/iMSTK/SOFA/Chrono/Overgrowth/Cataclysm code.
4. Future adaptation must preserve copyright/NOTICE/provenance and be re-checked
   against this matrix; Cataclysm-DDA and CGAL/liblg-cgal are excluded from code copy.
