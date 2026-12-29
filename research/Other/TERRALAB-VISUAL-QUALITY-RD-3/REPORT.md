# TERRALAB-VISUAL-QUALITY-RD-3 — REPORT

Date: 2026-12-16. Branch `terralab/visual-quality-rd-3` (isolated worktree `Game-Tree1B`, base pin `d566ab27` = TERRALAB-VISUAL-MATERIAL-TRIAL-1; prior gates RD-2 `e461ea12`, TREE-1B `d33a5cdd`). Master, the shared `Game` checkout, `Game-Playable`, owner assets, physics, MaterialIds, LOD/SPF/SAR/WMS were not modified. One bounded commit on the RD-3 branch; no merge, no push. All new files live under `Game/docs/TERRALAB-VISUAL-QUALITY-RD-3/`.

## Statuses

| Track | Status | Note |
|---|---|---|
| **BLENDER R&D** | **PASS** (self-review; owner art review pending) | 22 × 1920×1080 Cycles GPU OptiX renders, `.blend` scenes A/B/C, 22 original generated textures, contact sheets, reproducible scripts. |
| **OWNER MATERIAL SOURCE VERIFICATION** | **PASS** (reference pin) | Verified in MT1 via real UE 5.8.4 headless dump of 20 owner assets (`../TERRALAB-VISUAL-MATERIAL-TRIAL-1/material_ue_dump.json`, `MATERIAL-SAMPLES.md`); acknowledged and re-used as the baseline/defect source. Not re-dumped in RD-3. |
| **UE PREVIEW** | **NOT RUN** | RD-3 is Blender-first R&D. All renders are `BLENDER_RENDER` (Cycles GPU OptiX approximations), **not** UE RHI frames; no UE asset was imported or edited. |
| **REAL RHI PERF** | **NOT RUN** | No UE scene/PIE session, no FPS or GPU timestamps measured; geometry is not optimized for runtime budgets. |
| **PHYSICAL CONTRACT REGRESSION** | **NOT APPLICABLE** | No UE code, physics, collision, hull, MaterialId, data asset or owner content changes; docs/Blender artifacts only. |
| **HANDOFF** | **READY** | `ASSET-HANDOFF.md` / `.json`, `MATERIALS.md`, `SOURCES.md`, `.blend` scenes, textures, renders, generators, checksum manifest, phone JPEG ZIP. |
| **OWNER ART REVIEW** | **PENDING** | Visual direction, stylization level, density and handoff-to-UE scope await owner decision. |

## 1. MT1 confirmed defects — checked and acknowledged

Real UE dump evidence (MT1) and how RD-3 treats each defect:

| MT1 defect (owner content, real UE dump) | RD-3 acknowledgement / treatment |
|---|---|
| `M_ST_Master` is **texture-free**; texture slots (`BaseColorTexture`, `NormalTexture`, `ORMTexture`) are inert on `MI_ST_*` | Confirmed in MT1 dump. RD-3 does **not** modify owner materials. B/C show what textured preview materials would look like in Blender (copy/preview overrides `RD3_*`); assigning those textures in-engine would require a future owner parent/MI change. |
| **Iron / MildSteel / Aluminium near-identical** (all on flat `M_ST_Master`, Metallic 1, Roughness 0.349–0.376, similar light grey tints) | Baseline A deliberately reproduces this (flat grey ingots, identical except slight roughness). B/C give distinct PBR previews: dark hammered Iron, brushed MildSteel, cast light Aluminium; beveled ingot geometry + real reflections. |
| **Shared `Leafcrown`** (`MI_ST_Leafcrown` on two-sided `M_ST_GroveCanopy` for both tree species) | Baseline A uses one shared flat leaf material and faceted crown blobs for both trees. B/C use separate Acacia and Alder leaf-twig atlases, per-card `LeafTint`, different translucency/roughness and distinct branch/crown architecture. |
| **Loam visually grass-like** (`MI_ST_Loam` on `M_ST_GroveMeadow`) | Baseline A ground is flat green-grey. B/C ground material mixes a dedicated brown soil/path map set with a darker moss/grass map via `GroundMask` UV mask; the soil boundary/path is readable in `05_grass_soil_close`. |
| Alder on flat `M_ST_Master` (not distinct wood) | Baseline A uses flat tan. B/C use dedicated generated Alder bark maps (albedo/normal/roughness + moss at base). |
| Only `MI_ST_Copper` specialized on `M_ST_GroveMineral` with preview `CutSurface/Damage/Oxidation` params | A copper is flat orange. B/C copper is hammered rough-varied PBR; the oxidized copper ingot is a clearly labelled **PREVIEW_ONLY** override (`RD3_Cu_Oxidized_PREVIEW`), not a simulation result and not an engine implementation. |

B/C material changes are **copy/preview overrides only** (`RD3_*` Blender node materials in the RD-3 `.blend` files). No owner `M_ST_*` / `MI_ST_*` / MaterialId / `.uasset` was edited.

## 2. What was built

- **Scene**: single shared forest-glade layout (`scripts/rd3_layout.py`) for A/B/C: Acacia at `(-3.35, 2.25)`, Alder at `(3.45, 2.75)`, slate metal stand at `(2.55, -1.55)` with 4 ingots (Copper / Iron / MildSteel / Aluminium), boulder `(-4.15, 0.85)`, RD-2 `RD2_Fern_Sword` and `RD2_Broadleaf_Hosta` appended read-only, generated terrain/path hill, background tree ring.
- **A — MT1-style baseline reconstruction**: flat texture-free materials, straight 8-segment tube trunks with 4 plain limbs, shared faceted icosphere crown blobs, flat ground, sparse 180-clump 3-segment grass, 4 flat icosphere rocks, flat grey stand, 4 near-identical flat metal ingots (only copper orange). Intentionally crude, matched layout/cameras/lighting.
- **B — moderate modern stylization**: curved organic trunks with root flare/tubes and forked/leaning Acacia vs tall curved Alder leader; multi-level branch scaffolds (wood tubes with UVs); alpha-cutout leaf-card crowns (491 Acacia cards / 30 pads; 977 Alder cards / 70 pads); generated bark/ground/rock textures + normal maps; 1550 curved grass clumps (turf/meadow/sedge, flowers, seed heads); 6 displaced rocks + 48 pebbles; PBR metal previews with hammered/brushed/cast normals and beveled ingots; slate stand; generated neutral/hero sky equirect maps; background tree ring.
- **C — quality-first**: denser, richer everything: Acacia 1680 cards / 68 pads, Alder 4587 cards / 208 pads; 2600 grass clumps with more blades per clump; 8 rocks + 95 pebbles; higher terrain/rock subdivision; stronger micro-normals; leaf translucency 0.27/0.25, roughness 0.62/0.60; metal pointiness edge wear + grain/cast/brushed roughness variation. Heavier geometry (see table) — quality-first look, not runtime-optimized.
- **RD-2 plants**: both objects appended unchanged from `../../TERRALAB-BLENDER-RD-2/assets/RD2_assets.blend` (flat opaque Principled RD-2 materials preserved; source untouched).
- **Lighting**: neutral outdoor sun + generated sky environment + softbox/fill/rim; identical rig/exposure for A/B/C neutral shots. Separate warm golden-hour hero rig for B/C hero shots. No fog, volumetrics, DOF, bloom or compositing; `film_transparent=false`. AgX Medium High Contrast, exposure 0.16 (neutral) / 0.52 (hero).
- **Rendering**: Blender 5.2.2 LTS, Cycles GPU OptiX on RTX 3060 Laptop, 1920×1080, 40 spp adaptive + OIDN denoise, 22 PNGs.

### Geometry / asset stats

| Variant | Acacia cards / pads | Alder cards / pads | Grass clumps (tris) | Rocks / pebbles | Scene verts / tris | Blender materials |
|---|---:|---:|---:|---:|---:|---:|
| A | 0 / 6 (flat icosphere blobs) | 0 / 7 | 180 (3 264) | 4 / 0 | 21 598 / 24 822 | 23 (incl. 9 RD-2) |
| B | 491 / 30 | 977 / 70 | 1550 (296 476) | 6 / 48 | 327 810 / 360 684 | 25 (incl. 9 RD-2) |
| C | 1680 / 68 | 4587 / 208 | 2600 (802 058) | 8 / 95 | 828 497 / 915 292 | 25 (incl. 9 RD-2) |

Generated textures: 22 original PNGs (1024² bark basecolor/normal/rough for 2 species, 2 RGBA 1024² leaf atlases, ground soil+moss basecolor/normal, rock basecolor/normal; 512² metal normals / roughness maps / copper patina mask; 2 × 2048×1024 equirect sky maps). Exact dims/hashes: `assets/sha256_manifest.json`, `ASSET-HANDOFF.json`.

## 3. Render matrix and observations

All neutral frames: 1920×1080, same camera transform/lens/light rig/exposure across A/B/C. Shot specs are listed in `ASSET-HANDOFF.json` → `shots.neutral_abc`.

| Shot | Camera lens | A (baseline) | B | C |
|---|---:|---|---|---|
| `01_wide` | 30 mm | bare faceted crowns, flat ground, identical metals | acacia umbrella + tall alder read clearly; textured ground/rocks/metals | richer crown volume, denser meadow/flowers, more rocks/pebbles |
| `02_eye_level` | 27 mm | crude flat wall of blobs | layered canopies, visible trunks/roots, soil path | denser layered cards, more grass/flowers, richer path boundary |
| `03_acacia_close` | 31 mm | straight tube trunk, polygonal blob crown | forked/leaning trunk, root flare, umbrella leaf pads, bark normal/moss at base | higher card count/pad definition, stronger bark normal, richer understory |
| `04_alder_close` | 28 mm | single pale pole, blobs | tall curved leader + ascending tiers, distinct blue-green alder atlas, root flare | denser tiered crown, more cards, stronger bark/leaf detail |
| `05_grass_soil_close` | 40 mm | flat green plane, sparse spikes, no soil | readable brown soil path + pebbles + moss boundary, curved multi-blade clumps, flowers/seed heads, RD-2 hosta | denser/taller clumps, more flowers/seed heads, richer soil/rock detail |
| `06_metals_close` | 58 mm | flat grey stand, copper orange + three near-identical grey ingots | dark slate slab, beveled Cu/Fe/MildSteel/Al with distinct colors/normals/reflections | stronger edge wear, hammered/grain/cast/brushed micro-detail, nicer blade-like bevels |
| `07_metals_states_preview` (B/C) | 66 mm | — | **PREVIEW_ONLY**: clean Cu vs verdigris Cu side by side | same, sharper edge/material detail |
| `hero` (B/C) | 29 mm | — | warm golden-hour glade with both species, boulder, path, stand | same with denser C foliage/grass/rocks |

Contact sheets: `renders/contact_sheet_ABC.png` (all 6 neutral shots × A/B/C, equal-camera), `renders/contact_sheet_hero_states.png` (B/C hero + B/C PREVIEW_ONLY states). Phone-friendly JPEG archive: `RD3_preview.zip` (local artifact; `*.zip` is in `.gitignore`).

## 4. Honest limitations / not claimed

- All renders are **Blender approximations**, not UE RHI frames; node graphs approximate rather than replicate the owner UE Shader Graph / HLSL. No claim about how these materials would look inside UE 5.8 `M_ST_*` / SM6, cooked builds, or PIE.
- **UE preview and real-RHI perf were not run**; no LOD/HLOD/ISM/Nanite or SIM-LOAD runtime budgets were tested. Scene geometry is heavy (C ≈ 0.83 M verts / 0.92 M tris; grass alone 0.80 M tris) and not intended as a cooked runtime asset as-is.
- A is a deliberately crude reconstruction of MT1 limitations in the RD-3 layout, not a capture of MT1's UE scene; it exists to quantify the visual jump under equal cameras/lighting.
- B/C compare a moderate versus a quality-first look; the quality-first C is only a visual R&D target and is substantially heavier than B. No texture packing/atlas optimization or UV re-layout for engine budgets was done.
- Leaf cards use alpha-cutout atlases with translucency (not opaque geometry, not Nanite foliage); grass/seed heads/flowers are stylized low-poly blade/cone geometry; RD-2 understory keeps its flat RD-2 Principled materials and looks flatter than the RD-3 foliage.
- Oxidized copper is a **PREVIEW_ONLY** experimental override, not a thermodynamic oxidation simulation; it does not change MaterialIds or owner shaders.
- Hero and states shots use separate lighting/visibility and are not part of the equal-camera A/B/C quality grid.
- Test/iteration renders during tuning were not kept as deliverables; only final 1920×1080 PNGs, sheets, final logs, `.blend`, textures, generators and docs are committed. `RD3_preview.zip` is intentionally local-only (ignored `.zip` pattern).

## 5. Reproduce

From `Game/docs/TERRALAB-VISUAL-QUALITY-RD-3/`:

1. `python scripts/rd3_textures.py` — regenerates 22 textures.
2. `& 'C:/Program Files/Blender Foundation/Blender 5.2/blender.exe' --background --python scripts/rd3_scene.py` — builds A/B/C, saves compressed `.blend` files, renders all frames (use `-- --variants=B --only=01_wide,hero --fast` for quick preview; `--only=__none__` rebuilds/saves scenes only).
3. `blender --background --python scripts/rd3_blend_inventory.py` — re-inspects the saved `.blend` files → `assets/blend_inventory.json`.
4. `python scripts/rd3_sheet.py` — contact sheets + `RD3_preview.zip`.
5. `python scripts/rd3_handoff.py` — `ASSET-HANDOFF.md/.json`, `assets/sha256_manifest.json`.
6. `python scripts/rd3_validate.py` — validation log `validate_rd3.log`.

## 6. Evidence index

- `REPORT.md` — this report; `MATERIALS.md` — full A/B/C material table + textures + lighting; `SOURCES.md` — pins/tools/inputs/ownership; `ASSET-HANDOFF.md/.json` — handoff contract, stats, hashes, shot list; `validate_rd3.log` — machine checks.
- `assets/RD3_scene_A.blend`, `RD3_scene_B.blend`, `RD3_scene_C.blend` — saved scenes with relative `//../textures/...` image paths, compressed save, no external linked libraries; `assets/rd3_meta.json`, `assets/blend_inventory.json`, `assets/sha256_manifest.json`.
- `textures/` — 22 original generated PNG maps; `renders/{A,B,C}/`, `renders/hero/` — 22 final 1920×1080 PNG frames; `renders/contact_sheet_ABC.png`, `renders/contact_sheet_hero_states.png`; `renders/final_{A,B,C}.log`.
- `scripts/rd3_layout.py`, `rd3_lib.py`, `rd3_textures.py`, `rd3_trees.py`, `rd3_ground.py`, `rd3_metals.py`, `rd3_scene.py`, `rd3_blend_inventory.py`, `rd3_sheet.py`, `rd3_handoff.py`, `rd3_validate.py`.
- `RD3_preview.zip` — phone-friendly JPEG ZIP (local-only, gitignored; SHA-256 in `ASSET-HANDOFF.json` / `validate_rd3.log`).
