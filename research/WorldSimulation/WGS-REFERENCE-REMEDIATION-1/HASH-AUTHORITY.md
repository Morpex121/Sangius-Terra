# WGS-REFERENCE-REMEDIATION-1 — HASH IS NOT AUTHORITY (R06 / F-NH-05)

Canonical hash/checksum verifies **bytes/integrity against a trusted expected
value**; it is not authority, authorship, provenance proof, virgin status or
permission to write. Hash/checksum is not authority and is not a signature.

## 1. Pins observed read-only

- Game baseline commit: `9058f15d63cf09731f010c7a13bc63494ad06069`.
- Game material catalog `Game/docs/data/materials.csv` SHA-256:
  `cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1`
  (5286 rows, observed in worktree).
- SPF pinned commit: `433341086bc3736dafd903958c085bda9c60a774`;
  pinned `Data/Materials/materials.csv` blob SHA-256:
  `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69`;
  pinned schema blob SHA-256: `e2fed2fa6cd0d99754052413ac685872bab2bf2db18bc686b8f2afb4b33417f7`.
  Observed SPF worktree HEAD (mutable, not API pin): `6cdaaf00b3ebff4ad679827f9bc5189fed02880d`.
- Game/SPF catalog file hashes differ. Only six used material rows
  (Water/Granite/Basalt/Copper/Quartz/Loam) are semantically equal as per-row
  evidence (`tools/wgs/fixtures/spf_pinned_material_rows.json`); this is not
  catalog unification and `WGS_CATALOG_AUTHORITY_RESOLVED = NOT RESOLVED`.
  WGS does not create `ResolveMaterial` or bypass owner catalogs.

## 2. Read-only observed external statuses (not changed/ratified by WGS)

- WMS-01A worktree `Game-WMS-01A` HEAD
  `d23d46cedbfb285c0c606de98439778e91279a49`; its contract candidate is
  **NOT RATIFIED / NOT IMPLEMENTED / NO RUNTIME INTEGRATION**;
  `wms_contract_ratified=false` observed, WMS API not called or implemented.
- WMS-01B worktree observed HEAD
  `86cd310ded8c7b5e214a9dc72325e8c5e4d85ba8` (mutable external reference only).
- SAR `main` observed HEAD
  `20b3162ca1ce0ee64bca16523cc376f42d8fab24`; `SAR_SCHEMA_MATCH=false`,
  `runtime_integration=false`, `actuator_grant=NONE_IN_THIS_GATE`,
  `automatic_actuator=false` per observed SAR-STATUS.md at that commit.
  WGS does not change or assert SAR_SCHEMA_MATCH=true.

## 3. Consequences for generation eligibility

- WGS reference state (`WorldMemoryStore`, projection, eligibility) is not an
  authority. A canonical hash match only shows the bytes equal expected bytes;
  it does not prove the region is virgin, does not authorize creation, and does
  not prevent rollback if the expected value/checksum is recomputed or an old
  snapshot is replayed without a trusted external anchor.
- A recomputed snapshot checksum with structurally valid changed attributes is
  accepted by the integrity check (demonstrated by R06 test); same forge
  without updating checksum is rejected. Contradictory structure (virgin with
  history etc.) is rejected by R02 importer validation, but authority remains
  external.
- Generation eligibility depends on a future authoritative WMS
  transaction/identity/virgin authorization + pinned versions/catalog authority,
  not on WGS reference state alone. Current gate has
  `production_generation_enabled=false`, `automatic_world_mutation=false`,
  `actuator_grant=NONE_IN_THIS_GATE`, `automatic_actuator=false`.
- Water shape eligibility policy likewise denies physical materialization
  regardless of caller-supplied flags (see WATER-SHAPE-CONTRACT-CANDIDATE.md).
- Cross-platform canonical hash remains NOT RUN (single Windows CPython
  3.14.7 environment).
