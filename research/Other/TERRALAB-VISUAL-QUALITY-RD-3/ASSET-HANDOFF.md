# TERRALAB-VISUAL-QUALITY-RD-3 — ASSET HANDOFF

Blender visual R&D showcase (forest glade + metals); **visual-only experimental preview**, not UE assets. All renders are **BLENDER_RENDER** (Cycles GPU OptiX, 1920×1080), not UE RHI frames.

| Field | Value |
|---|---|
| Gate | TERRALAB-VISUAL-QUALITY-RD-3 (2026-12-16) |
| Branch / worktree | `terralab/visual-quality-rd-3` / `Game-Tree1B` |
| Base pin | `d566ab27` (MT1); parent RD-2 `e461ea12`; TREE-1B `d33a5cdd` |
| Units / scale | metres, 1.0 |
| Blender | 5.2.2 LTS |
| Render | Cycles GPU OptiX (RTX 3060 Laptop), 40 spp + OIDN, AgX Medium High Contrast, 1920×1080 PNG |
| Statuses | BLENDER R&D PASS; UE PREVIEW NOT RUN; REAL RHI PERF NOT RUN; PHYSICAL CONTRACT REGRESSION NOT APPLICABLE; HANDOFF READY; OWNER ART REVIEW PENDING |
| Ownership | no owner assets / UE code / MaterialId / physics changed; all `RD3_*` materials are Blender copy/preview overrides |

## Variants

| Variant | Blend | Description | Acacia cards / Alder cards | Grass clumps | Rocks / pebbles | Scene verts / tris | Materials / images |
|---|---|---|---:|---:|---:|---:|---:|
| A | assets/RD3_scene_A.blend | MT1-style baseline reconstruction | 0 / 0 | 180 | 4 / 0 | 21598 / 24822 | 23 / 1 |
| B | assets/RD3_scene_B.blend | moderate modern stylization | 491 / 977 | 1550 | 6 / 48 | 327810 / 360684 | 25 / 20 |
| C | assets/RD3_scene_C.blend | quality-first | 1680 / 4587 | 2600 | 8 / 95 | 828497 / 915292 | 25 / 21 |

`RD3_Fern_Sword`/`RD2_Fern_Sword` and `RD2_Broadleaf_Hosta` are appended read-only from `TERRALAB-BLENDER-RD-2/assets/RD2_assets.blend` and keep the RD-2 flat materials.

## Material summary (preview overrides)

See `MATERIALS.md` for the complete A/B/C table, MT1 defect acknowledgement, texture list and lighting rig. Highlights:
- Bark: `RD3_BarkAcacia_*` / `RD3_BarkAlder_*` use generated basecolor/normal/rough textures + moss-at-base blend.
- Leaves: separate `leaf_acacia_atlas.png` / `leaf_alder_atlas.png` alpha-cutout cards with per-card `LeafTint`; shared flat `RD3_A_Leaf` only in baseline A.
- Ground/rocks: soil/moss/blob masks (`GroundMask`, `MossMask`) over generated maps; A ground is flat green-grey.
- Metals: beveled trapezoid ingots Copper / Iron / MildSteel / Aluminium with distinct PBR preview materials; `RD3_Cu_Oxidized_PREVIEW` is PREVIEW_ONLY.

## Shots / renders (22 PNG, 1920×1080)

| Variant | Neutral A/B/C shots | Extra |
|---|---|---|
| A | 01_wide, 02_eye_level, 03_acacia_close, 04_alder_close, 05_grass_soil_close, 06_metals_close | — |
| B | same 6 shots (identical cameras / light rig / exposure) | 07_metals_states_preview, hero_B |
| C | same 6 shots (identical cameras / light rig / exposure) | 07_metals_states_preview, hero_C |

Contact sheets: `renders/contact_sheet_ABC.png` (equal-camera A/B/C grid), `renders/contact_sheet_hero_states.png` (hero + PREVIEW_ONLY states).

## Deliverables

- `assets/RD3_scene_A.blend` (0.63 MB, sha256 `a42fb1ac72c71017`)
- `assets/RD3_scene_B.blend` (9.55 MB, sha256 `b9305742b77dbb3f`)
- `assets/RD3_scene_C.blend` (24.16 MB, sha256 `636ac70f2cd52646`)
- `renders/contact_sheet_ABC.png` (6455138 bytes, sha256 `5e35e72118850159`)
- `renders/contact_sheet_hero_states.png` (2978838 bytes, sha256 `56e907e4e7b5cf0a`)
- `renders/final_A.log` (3970 bytes, sha256 `dfa20a7882c8c249`)
- `renders/final_B.log` (4708 bytes, sha256 `a4a6b17f17da8370`)
- `renders/final_C.log` (4708 bytes, sha256 `9f20173ebf5b8551`)
- `textures/*.png` — 22 generated textures
- `renders/{A,B,C}/*.png`, `renders/hero/hero_{B,C}.png` — 22 renders
- `scripts/rd3_*.py` — reproducible generators (11 scripts)
- `REPORT.md`, `MATERIALS.md`, `SOURCES.md`, `ASSET-HANDOFF.md`, `ASSET-HANDOFF.json`, `assets/sha256_manifest.json`, `validate_rd3.log`
- `RD3_preview.zip` — phone-friendly JPEG ZIP; ignored by `.gitignore`, local artifact only (not in Git). SHA-256 and size are recorded in `ASSET-HANDOFF.json` (this markdown is also bundled inside the ZIP).

## Important notes

- All images are BLENDER_RENDER approximations, not Unreal Engine RHI frames.
- A is an intentionally crude reconstruction of MT1 limitations in a matched scene layout; it is not a UE capture.
- B/C textures and PBR overrides are original R&D preview materials; no UE material asset was changed.
- Oxidized copper is a PREVIEW_ONLY experimental override, not a simulation result.
- RD2_Fern_Sword and RD2_Broadleaf_Hosta are appended read-only from TERRALAB-BLENDER-RD-2/assets/RD2_assets.blend and keep their flat RD-2 Principled materials.
- C is heavier than B (e.g. 2600 vs 1550 grass clumps, 1680+4587 vs 491+977 leaf cards); geometry is not optimized for runtime budgets.
- No fog, DOF, bloom or compositing used to hide defects; neutral A/B/C frames share identical cameras, light rig and exposure.
