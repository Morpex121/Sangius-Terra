# LICENSE_MATRIX — CHARACTER-PHYSICS-RD-1

Access date: 2026-12-24. This matrix records licenses/terms checked for external references
and confirms the handling policy: **no external code or assets were copied** into this package
or the repository; external sources are cited as evidence only.

| Source | Pin / location | License (observed) | Evidence | Use in this package | Copy allowed? |
|---|---|---|---|---|---|
| Overgrowth source | `WolfireGames/overgrowth` @ `245fe4828631c84c0023d29d1525f5716ccb6106` | Apache-2.0 for code (`LICENSE`, `README.md`); game data/assets commercial and not in repo | `LICENSE` (Apache 2.0 full text); `README.md` license section says code Apache-2.0, original assets need written permission | Read-only analysis; no file copied | Code: Apache-2.0 permits reuse with notice/attribution, but **nothing copied here**; assets: NOT copied |
| Overgrowth bundled Bullet 2.89 | `Projects/bullet3-2.89/` in same commit | zlib license (`Projects/bullet3-2.89/LICENSE.txt`) | license file in tree | Concept reference only (joint/constraint names) | Not copied |
| Overgrowth other `Libraries/*` (SDL2, breakpad, freetype, glm, imgui, jsoncpp, libogg, libvorbis, openal, openvr, qhull, recastnavigation, tut-framework, zstd, etc.) | same commit | per-directory `LICENSE*`/`COPYING*` files observed in tree listing; multiple permissive/BSD/zlib-style; not individually audited in depth | tree listing shows `COPYING.txt`/`LICENSE*` per library | Not used in this package | Not copied; individual audit required if ever reused |
| Lugaru (osslugaru) | `WolfireGames/lugaru` @ `6a58b62858d9c3c3630abf00bf43075f65a09d38` | Code: GPL-2.0-or-later (`COPYING.txt`, per-file headers "GNU General Public License ... version 2 ... or any later version"); assets: CC-BY-SA 3.0 Unported for original Wolfire assets, some OSS Lugaru assets CC-BY-SA 4.0, other listed assets per `CONTENT-LICENSE.txt` | `COPYING.txt`; `Source/Animation/Muscle.hpp` header; `CONTENT-LICENSE.txt` | Read-only analysis of constraint/weapon concepts; no code/assets copied | **No GPL code copied**; copyleft incompatible with proprietary reuse unless a licensing decision is made; not needed for this R&D |
| Exanima / Sui Generis | Steam app 362490; `baremettle.com/games/` | Proprietary/closed source; EULA linked on store page; no public source found on official pages | Steam page "Requires agreement to a 3rd-party EULA — Exanima EULA"; no repository on official site | Documentation-level functional evidence only | No copying; no source |
| Toribash | `toribash.com`; Steam app 248570 | Proprietary/closed source; EULA/ToS linked in site footer; no public source inspected | official site footer "EULA Terms of Service Privacy Policy"; store page developer Nabi Studios | Documentation-level functional evidence only | No copying; no source |
| Rain World | `rainworldgame.com`; Steam app 312520 | Proprietary/closed source; © Joar Jakobsson; no public source on official page | site footer "© Joar Jakobsson 2017"; no source link besides TIGSource devlog | Documentation-level functional evidence only | No copying; no source |
| UE official documentation | `dev.epicgames.com/documentation/...` pages fetched 2026-12-24 | Epic docs copyright / terms; read as documentation, not copied | fetched pages | Citation only | No text/code copied |
| UE 5.8 installation | `C:/Program Files/Epic Games/UE_5.8` | Epic EULA; local read-only inspection | directory/header existence checked | Read-only existence check only | Not copied |
| Project baseline files | `Game` @ `edf378e7...` | Project-internal; not altered | git status / read-only reads | Gate D references only; no production edits | Not copied into external places; package docs quote small identifiers/line references |

## Handling rules applied

1. Only original Python code and original JSON/Markdown authored for this package are committed.
2. No Overgrowth/Lugaru/UE/Bullet source snippets are embedded; only short identifiers/paths/line
   references and paraphrased observations.
3. No game assets, data tables, or binaries were downloaded or committed.
4. If a future integration reuses Apache-2.0 code, preserve `LICENSE` and change notices; GPL
   Lugaru code is excluded from any proprietary integration path.
5. Unknown-license external material is excluded (none used).
