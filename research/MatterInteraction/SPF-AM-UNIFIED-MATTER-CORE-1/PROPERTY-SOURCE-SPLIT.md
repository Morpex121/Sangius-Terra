# PROPERTY-SOURCE-SPLIT — Water property authorities (baseline `edf378e7`)

Status: `PROPERTY_SOURCE_SPLIT_CONFIRMED`. Owner decision recorded in AM-SPH freeze (de40b0c4 freeze report): SPF material catalog is the target property authority; migration is an explicit separate gate. This package does not edit production properties.

## Observed sources for Water (same material, divergent constants)

| Field (unit) | CSV catalog `Water` (`Game/docs/data/materials.csv`, row id Water) | Legacy `MakeWaterProfile()` (`MaterialProfile.h:173-194`) | `EnvNorm::ReferenceFor(Water)` (`FieldState.h:69`) | `WaterSph::FCoreParams` (`WaterSphCore.h`) | Delta legacy - CSV |
|---|---:|---:|---:|---:|---:|
| density kg/m3 | 1000 | 1000 | 1000 | RestDensity 1000 | 0 |
| cp_solid J/(kg K) | 2217 | 2090 | contract via cp_liquid | n/a | -127 |
| cp_liquid J/(kg K) | 4217 | 4217 | 4217 | n/a | 0 |
| cp_gas J/(kg K) | 2067 | 2020 | n/a | n/a | -47 |
| t_melt K | 273 | 273.15 | n/a | n/a | +0.15 |
| t_boil K | 373 | 373.15 | n/a | n/a | +0.15 |
| latent_fusion J/kg | 350016 | 334000 | n/a | LatentFusionJPerKg = 350016 pin | **-16016 (-4.58%)** |
| latent_vaporization J/kg | 2350080 | 2260000 | n/a | n/a | **-90080 (-3.83%)** |
| kth W/(m K) | 0.6 | 0.6 (via EnvNorm) | 0.6 | n/a | 0 |

Additional sources: `UMaterialData::ImportFromRow` imports CSV columns into `UMaterialData`; `ToProfile()` derives Phase from T and fills profile; `MakeAirProfile()` (`MaterialProfile.h:286-292`) contains a second copy of the legacy Water constants (cp_solid 2090, Tm 273.15, Lf 334000, Lv 2260000) — source duplication beyond Water. `RUNE-INPUT.csv`/R3 audit external observation reports the packaged R2/R3 Water fixture matches CSV values (density 1000, cp_s 2217, cp_l 4217, cp_g 2067, Tm 273, Tb 373, Lf 350016, Lv 2350080, kth 0.6).

## Consequences measured (Gate C, evidence/gate-c.json)

- Approved CSV authority: 1 kg Water h(293 K) = `1039597 J`, h(260.17572 K) = `576809.57124 J`, Q_cool = `-462787.42876 J`; phase at 260.17572 = Solid (solid_fraction 1), back at 293 = Liquid (solid_fraction 0). Matches R2 observed `1039597 -> 576809.5625 -> 1039597 J` within float32 rounding. (Observation is regression, not physical standard.)
- Legacy factory: h(293 K)=`988591.45 J`, h(260.17572 K)=`543767.25 J`, Q_cool=`-444824.20 J`; `LegacyMirror` reproduces stale initial state read `phase=Solid, solid_fraction=1, E=0` before first heat and `phase=Liquid` after `AddHeatEnergy(0)` lazy init.
- Gate E R2 observation reproduced with approved properties + source rune mapping, max |model-observed| = `2.334e-05 K` over 7 R2 points (`1Q` 325.82428, `Isa` 260.17572, `11Q` chain 375.06073 Gas, `1Q1Q` two casts 358.64856 Liquid, pair from ice 342.23645, Fehu/Raidho 342.23642, Raidho/Fehu 335.67157). Legacy values were NOT fitted/tuned.

## Legacy initialization/read hazards (baseline master; R2 audit also observed externally)

| Hazard | Source fact | Evidence | Candidate handling |
|---|---|---|---|
| `Liquid` at 293 K reads `solid=1, E=0` | `FMaterialProfile` defaults `Temperature_K=293`, `Phase=Solid`, `SolidFraction=1`, `InternalEnergy_J=0`; `MakeWaterProfile()` does not set Phase/SolidFraction/E; lazy init occurs only inside `AddHeatEnergy` when `E<=0 && T>0` | gate-ab.json facts; gate-c.json initial_state; Codex R2 REPORT P0 item 3 | `MatterState.from_temperature` initializes enthalpy/phase/fractions explicitly; `thermal_summary` reads consistent state before first heat; no lazy fallback |
| `Phase=Solid` on fusion plateau, `Liquid` on vaporization plateau | `GetStateFromEnthalpy` returns `OutPhase=Solid` inside fusion plateau and `Liquid` inside vaporization plateau; `SolidFraction` computed only in AddHeatEnergy | MaterialProfile.cpp:156-210,225-246 | Core exposes solid/liquid/gas fractions (partial phase) plus dominant phase label per declared convention; tested C-B |
| Silent clamps/fallbacks | `SafeMass=max(Mass,SMALL_NUMBER)`, `H=max(h,0)`, `T=max(T,0)`, lazy init, `GetSpecificHeatForPhase` fallback to cp_solid/1 | MaterialProfile.cpp:121-246 | Core refuses `INVALID_TEMPERATURE/INVALID_ENTHALPY/INVALID_MASS/UNKNOWN_MATERIAL/INVALID_PROPERTY_SOURCE`; unknown units owner refused in envelope |
| Imported asset vs factory vs EnvNorm split | `UMaterialData::ToProfile` sets Phase from T (so imported asset Liquid at 293) while `MakeWaterProfile` default is Solid; three property sites | MaterialData.cpp:37-92; gate-ab.json | Approved property record explicit (`APPROVED_SPF_CATALOG_WATER`), legacy side-by-side only; migration contract required |
| R3 external remediation | R3 report (Codex CentralIntegration, read-only) says basin now runs `PrepareBasin` before registration; raw zero energy for other materials still not literally interpretable | external observation recorded | Not applied on baseline edf378e7; non-water lazy-init hazard remains owner/next gate |

## Migration proposal (tests required, no arbitrary constants)

1. Single resolver for material property records: catalog row + source row/line/commit hash; explicit `property_source_id` ("approved_spf_csv" vs legacy factory) in state envelope `mc.state.v1`; no silent fallback to defaults.
2. Migrate `MakeWaterProfile`/`EnvNorm`/`MakeAirProfile` callers via versioned adapter: either resolve catalog row or pin legacy snapshot as explicit `legacy` source; never blend (per owner decision catalog is target).
3. Fix initialization: construct state from T via explicit `h(T)` and phase/fraction computation before any read; remove lazy init dependence; return structured refusal on negative/zero mass and invalid state.
4. Add regression tests: (a) Water 293 K initial Liquid solid=0 h=1039597; (b) legacy vs approved table equality/expected deltas; (c) partial plateaus; (d) no silent clamps; (e) old save `InternalEnergyJ` replay compatibility with explicit version/adaptation.
5. Owner decision still needed for: exact catalog row/variant for Water (generic `Water` recommended), Copper t_boil anomaly (`0` baseline CSV vs 3134 external expected), and how much legacy compatibility to retain.

## Disputed values requiring owner decision

- Which Water variant row (generic `Water` vs Saturated/Dilute/Seawater families) is canonical for gameplay water; current approved test uses generic `Water`.
- Whether `MakeWaterProfile` legacy values (cp_s 2090, Lm 273.15, Lf 334000, Lv 2260000) remain any gameplay path or are migrated to catalog.
- Copper `t_boil`: baseline CSV `0` (boiling branch disabled) vs external R3 authority expects `3134`; do not silently substitute.
- `EnvNorm` Stone anchor relative scaling and humidity 0.5 fixture convention (R2 observed coefficient 0.328243) need explicit documented fixture contract rather than hidden fixture humidity.
