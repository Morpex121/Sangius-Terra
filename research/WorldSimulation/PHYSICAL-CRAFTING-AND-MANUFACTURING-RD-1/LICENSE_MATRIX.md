# LICENSE_MATRIX — Gate B

No external source file was copied into this package. The matrix records what would be permitted if a
future owner explicitly approved a dependency, and what is forbidden by default.

| Source | License | Copy code into project? | Conditions / exceptions | Decision |
|---|---|---|---|---|
| Manifold | Apache-2.0 | Only with explicit owner decision + NOTICE + license text | patent grant, attribution, NOTICE preservation | NOT_COPIED; future dependency candidate |
| OCCT | LGPL-2.1 | No (default) | dynamic linking/relinking obligations; per-file notices | NOT_COPIED; reference only |
| libigl | GitHub API GPL-3.0 / repo `LICENSE.MPL2` | No | file-level licenses vary; GPL infects; MPL file-level copyleft | NOT_COPIED; do not assume MIT/Apache |
| CGAL | multi-license per package (LGPL/GPL/CC0) | No (default) | per-module license; check exact file/package notice | NOT_COPIED; UNKNOWN until per-module audit |
| MOOSE | LGPL-2.1 | No (default) | LGPL obligations | NOT_COPIED; reference only |
| DAMASK | AGPL-3.0 | NO | network copyleft, incompatible | FORBIDDEN to copy |
| Project Chrono | BSD-3-Clause | Only with explicit decision + copyright notice | retain copyright/license/disclaimer | NOT_COPIED |
| SOFA | LGPL-2.1 | No (default) | LGPL obligations | NOT_COPIED |
| Cataclysm-DDA | CC-BY-SA-3.0 | NO for content/assets | share-alike; attribution | NOT_COPIED; design reference only |
| OpenClonk | ISC for code; assets may differ | Only code with explicit decision + notice | check per-directory asset licenses | NOT_COPIED |
| TerraFirmaCraft | EUPL-1.2 | NO (default) | compatible copyleft obligations only under EUPL terms | NOT_COPIED; reference only |
| Tinkers' Construct | MIT | Only with explicit decision + notice | verify assets separately | NOT_COPIED |
| FreeCAD | LGPL-2.1 | No (default) | LGPL obligations | NOT_COPIED |
| OpenPhase | UNKNOWN (repo not located) | NO | unknown license => do not transfer | UNKNOWN |
| iMSTK | UNKNOWN (repo not located at tested URL) | NO | unknown license => do not transfer | UNKNOWN |
| Vintage Story API | UNKNOWN (404) | NO | closed game; internals UNKNOWN | UNKNOWN |

## Package-internal licensing

All files authored in `Game/docs/PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1/` are original experimental
text/code/prose created for this study; they carry the repository's licensing and the notices in
`LICENSE_NOTICES.md`. Python code uses only the standard library. No third-party packages were added.
