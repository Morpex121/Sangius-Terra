# WGS-NATIVE-VERIFICATION-1 — STATIC HARNESS REVIEW (post native run)

Static review was originally performed when the gate was source-only. This
revision records the final test-only harness state after real build/native
execution under explicit `OWNER_SLOT_GRANTED`.

## 1. Source identity and structure

- File: `Game/Source/Game/Terrain/StTerrainWgsNativeReadonlyHarnessTests.cpp`
- Baseline (source-only) SHA-256:
  `e40cd1040a64d0904b35d308dcbfc71ba95d9637dac2ee0e9a52f837a4642ab3`
  (56392 bytes).
- Final SHA-256:
  `c1e9395619c497309c2dc7c0a22aecd973fcfd2ee6f6e49683ab4f24d2dec9e1`
  (61754 bytes).
- Wrapped `#if WITH_DEV_AUTOMATION_TESTS` ... `#endif`.
- Automation names exactly 4:
  `Game.WGS.Harness.ProjectionFixture`, `WaterDescriptor`, `Coordinates`,
  `Materials`.
- Static scan of code (comments stripped): no `BuildWorld`, `ApplyToWorld`,
  `SpawnActor`, `SavePackage`, `UGameplayStatics`, `UZoneStateSubsystem`,
  `SaveGame`, `LoadGameFromSlot`, `ApplyWaterBodiesToCore`, `BuildWaterBodies`,
  `SetVolume`, `SetBoundary` calls; no production callers.
- Fixture references and expected file SHA-256 pins unchanged:
  mixed `c805d902...`, region_a `2da0759d...`, region_b `7f2fc8c2...`;
  pins plan `f2aa4dc7...`, projection `7a00104b...`, Game catalog
  `cc40118c...`, SPF catalog `4d1e1bbb...`, SPF commit `43334108...`.

## 2. Test-only changes made during native verification

1. **Self-contained SHA-256.** `FPlatformMisc::GetSHA256Signature` asserts
   `No SHA256 Platform implementation` on Windows UE 5.8
   (`GenericPlatformMisc.cpp:2021`), causing run 1 critical error in
   `Coordinates`. Replaced with a FIPS 180-4 SHA-256 helper inside the test-only
   namespace; removed unused `HAL/PlatformMisc.h`. Expected fixture/catalog
   hashes and all asserts remain unchanged.
2. **Material validator fail-closed.** `WgsHarnessValidateMaterialsObject`
   previously checked required map keys/properties but not each material's
   `material_id` field, so the negative mutation `unknown material id rejected`
   was not rejected (run 2 failure at line 1075). Validator now requires
   `material_id == required key` and
   `terralab_umaterialdata_fields.MaterialId.value == required key`. No
   expected values were weakened; this is a strict strengthening.

Both fixes were verified by native build/test; production code was untouched.
Detailed failure repros: `native_verification_failing_repro_1.json`,
`native_verification_failing_repro_2.json`.

## 3. API / compile verification result

All originally reviewed includes/APIs resolve in UE 5.8 and Game headers.
Real build (`GameEditor Development Win64`, UE 5.8.4 CL 58902052, MSVC
14.50.35739) succeeded on attempt 1 and after both test-only fixes (attempts 2
and 3). Final module: `Game/Binaries/Win64/UnrealEditor-Game.dll`, 10784256
bytes, SHA-256 `f03beb550de0049b7069a8adeba67fd72860953e53a80a467902eac0ff536d02`.
Includes found statically: `Data/MaterialData.h`, `Dom/JsonObject.h`,
`Dom/JsonValue.h`, `Misc/AutomationTest.h`, `Misc/FileHelper.h`,
`Misc/Paths.h`, `Runes/FieldState.h`, `Serialization/JsonReader.h`,
`Serialization/JsonSerializer.h`, `Terrain/StTerrainChunk.h`,
`Terrain/StTerrainLod.h` (plus standard Core containers/types used via
existing includes). `HAL/PlatformMisc.h` is no longer included.

## 4. Executed native coverage

- `ProjectionFixture`: pinned fixture file SHA-256, schema/pins, 15/15 IDs,
  provenance, status counts 0 MAPPED / 1 DESCRIPTOR_ONLY / 14 UNSUPPORTED,
  water descriptor fields, route/diagnostics, material projection validation,
  and in-memory negative mutations (schema, plan hash, projection hash,
  unknown material id, invalid water geometry) — **Success**.
- `WaterDescriptor`: real `StTerrain::FWaterVolumeDescriptor` built in memory
  from pinned fields, Box `[250,250]-[550,550]` cm, SurfaceZ 0, center
  `(400,400)`, bbox area 90000 vs disc area 70685.8, lossy descriptor-only,
  no SPH/REST body — **Success**.
- `Coordinates`: real `MakeLodParams`/`BuildChunkMesh`, 3200 cm extent, 289
  verts, mm-to-cm/m/floor/error-budget bounds, half-open ownership, boundary
  fixtures 4+5 IDs disjoint — **Success**.
- `Materials`: pinned `Game/docs/data/materials.csv` SHA-256, real
  `UMaterialData::ImportFromRow` on transient objects for
  Water/Granite/Basalt/Copper/Quartz/Loam, negative fail-closed cases, no asset
  registration/SavePackage — **Success**.
- GEN-1/world-fold six tests — all **Success**, `ChunkDeterminism` hash
  `14728171355113804687` at seed 1337 coord (0,0); world fold hash
  `11759603763693644600`.

All test results/exit codes/raw logs are recorded in
`tools/wgs/evidence/native_verification_final_result.json` and
`native_verification_execution.json`; build evidence in
`native_verification_build.json`.
