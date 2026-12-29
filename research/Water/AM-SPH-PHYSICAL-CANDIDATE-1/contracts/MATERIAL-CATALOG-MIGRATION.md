# MakeWaterProfile → SPF material catalog migration contract (v1, proposal only)

Status: **CONTRACT_PROPOSAL_ONLY** — no production `MaterialProfile.h` / `MaterialData.cpp` edit in
this gate (UE build slot unavailable; Game Materials owner must apply). Target authority:
**SPF material catalog** pinned at SPF commit `d737d47a310926d629fcc4bb116c65addcd1e052`,
`Data/Materials/materials.csv`, logical record `Water` (3400 at this pin; older citations
`:3031` drifted). Game copy `Game/docs/data/materials.csv` is byte-different only by CRLF; after
LF normalization both have SHA-256
`4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69` (5286 data rows).

## Findings driving the contract

| Source | density | cp_liquid | cp_solid | cp_gas | kth | t_melt K | t_boil K | latent_fusion | latent_vap |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| catalog Water row (target) | 1000 | 4217 | **2217** | 2067 | 0.6 | **273** | **373** | **350016** | **2350080** |
| `MakeWaterProfile()` legacy literal | 1000* | 4217* | **2090** | 2020 | 0.6* | **273.15** | **373.15** | **334000** | **2260000** |
| `WaterSphCore` explicit pin | 1000 | — | — | — | — | — | — | 350016 | — |

`*` density/cp_liquid/kth come from `EnvNorm::ReferenceFor(Water)` hardcoded `{1000,4217,0.6}`
(`FieldState.h:69`), not runtime CSV read. The legacy literal path drifts from the CSV authority:
latent fusion −16016 J/kg, cp_solid −127 J/kgK, t_melt +0.15 K, etc. `MakeWaterProfile()` must not
be silently replaced with catalog values because existing states/tests carry legacy expectations
and thermal enthalpy anchors would jump.

## Versioning and provenance

- Contract schema version: `water-profile-contract.v1`.
- Profile versions (immutable fingerprints = SHA-256 of canonical sorted JSON of the 9 thermal
  fields):
  - `water.catalog_v1` — extracted from catalog row `Water` at pinned commit with normalized CSV
    SHA-256 `4d1e1bbb...`; provenance `{kind:"SPF_MATERIAL_CATALOG", commit, row_id:"Water",
    logical_record:3400, normalized_sha256}`; the only version allowed for **new** states.
  - `water.legacy_make_v1` — frozen historical fingerprint of `MakeWaterProfile()` literals
    (values above); allowed only for **read-only replay** of historical states and explicit
    migration; never for new state creation.
- Every persisted thermal state must carry `profile_version` and `profile_fingerprint`.
  Unversioned historical records are classified `LEGACY_UNVERSIONED`; loading them without an
  explicit policy returns `LEGACY_REQUIRES_EXPLICIT_MIGRATION` (or `LEGACY_REPLAY_ONLY` when
  caller opts into read-only legacy replay with audit note).

## Resolution rules (fail-closed, no silent fallback)

| Input | Result |
|---|---|
| known version + matching canonical fingerprint + matching catalog provenance | `OK` |
| unknown version string | `UNSUPPORTED_PROFILE_VERSION` |
| catalog row missing | `CATALOG_ROW_MISSING` (no hardcoded fallback) |
| catalog/content/commit hash mismatch or row id changed | `PROVENANCE_MISMATCH` |
| stored fingerprint ≠ fingerprint(profile_version) | `FINGERPRINT_MISMATCH` |
| new state requested with `water.legacy_make_v1` | `LEGACY_PROFILE_NOT_FOR_NEW_STATE` |

## Explicit migration (no silent parameter replacement)

`MigrateLegacy(state, target=water.catalog_v1)` computes for the unchanged `(T, phase, mass)`:
`delta_enthalpy_J = m * (h_catalog(T,phase) - h_legacy(T,phase))` with reference
`h(solid, T_melt)=0`, `h(liquid,T)=Lf+cp_liquid*(T-T_melt)`,
`h(solid,T)=cp_solid*(T-T_melt)`. It **refuses** by default if `|delta_enthalpy_J| > 1e-9 J`
with `MIGRATION_REQUIRES_ENERGY_SHIFT_DECISION` and reports the delta. Explicit policies:

1. `accept_energy_shift=true` + `owner_decision_ref`: state T/phase preserved; state energy is
   adjusted by exactly `delta_enthalpy_J`; a `PROFILE_MIGRATION_ENTHALPY_ADJUSTMENT` ledger entry
   with `delta_J`, before/after version/fingerprint and receipt hash is emitted; input object is
   not mutated; same receipt replay -> `UNCHANGED_IDEMPOTENT`.
2. `preserve_energy=true`: solve `h_catalog(T_new,phase)=h_legacy(T,phase)` within the same phase;
   if T_new leaves phase bounds (e.g., crosses melt/boil) -> `MIGRATION_PHASE_BOUNDARY_UNSAFE`
   (no phase flip without phase transaction).
3. No flag -> refusal. Historical state can stay on `water.legacy_make_v1` replay indefinitely.

## Proposed Game diff (for Materials owner; NOT applied)

- Replace `MakeWaterProfile()` literal thermal fields with catalog resolver call keyed by row id
  `Water`; fail-closed when catalog missing/mismatched; keep legacy values in an explicit
  `water.legacy_make_v1` migration table for historical state load.
- Add `ProfileVersion`/`ProfileFingerprint` to `FMaterialProfile`/`UMaterialStateComponent` save
  data and `UMaterialData::ToProfile` provenance; read old unversioned saves only through the
  explicit migration command/receipt above.
- Pin `Game.Data.EnvironmentParity` to catalog provenance and add migration contract fixtures;
  do not edit WaterSph `LatentFusionJPerKg=350016` pin (already matches catalog).
- Update stale CSV line citations (`:3031` -> logical record 3400 at current pin; prefer row id).

Machine contract: `material_profile_contract.v1.schema.json`; validator/tests:
`tools/material_migration.py`; evidence `evidence/material-migration.json`.
