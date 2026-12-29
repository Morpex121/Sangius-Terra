# SOURCE_MAP — MASTER-REMEDIATION-1

- Coupling source: `Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-1/` @ `ca49a8b7b7cafe372bc7dc6d412b109415dceff6`
  (INPUT_LOCK, OPEN_BLOCKERS, ownership/collision/port matrices, INTEGRATION_DAG).
- Candidate full SHAs: see `INPUT_LOCK.json` (all manifests verified).
- Water evidence snapshot: `Game-WaterAdaptiveRD3/Game/docs/WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3/raw/rd3_results.json`
  `C_stability.C1` (V0 0.1364, V2 0.0884 m/s) and `E_mixed_resolution.M1` (611.608 / 191.1853 m/s2).
- Matter evidence: `Game/docs/data/materials.csv` line 3400 Water (273,373,350016);
  `TerraWaterCatalog.h` (273/373/350016); `MaterialProfile.cpp:290` 334000 fallback;
  `MaterialProfile.h:174` MakeWaterProfile.
- Spacetime evidence: `raw/S06.json` (`monopole_rel_err_p95=0.023878882798235405`,
  `slope_tree=1.5327848459498543`).
- Native source dirs (read-only, static audit): AM, WorldSimNative, CharacterPhysics,
  Materials/Matter, SMS, Crafting RD1 src/cpp.
- Own reference code: `src/python/remediation_lib.py`, `scripts/run_remediation.py`.
