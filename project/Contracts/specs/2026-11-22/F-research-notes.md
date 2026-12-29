# F-research-notes — C-1B-DATA1. Пути от `Game/Source/Game/`.

## 1. Руны
- **runes.csv НЕ существует** — создать.
- `Data/generate_rune_assets.py` (37 строк, 44 руны :3-15): RuneId/Element не set'ятся; :29 затирает
  description; :32-33 synergies/opposites=[]; :34 save БЕЗ modify()/only_if_is_dirty=False (dirty-ловушка D5!).
  Запуск: UE Python -ExecutePythonScript, -unattended -nopause -nullrhi -nosound
  (образец generate_physical_material_assets.py:10-11).
- **Merge-паттерн готов**: `Data/generate_material_assets.py` :173-183 seed()=modify() перед import_from_row
  (не MarkPackageDirty); :209 save(asset,False); :58-69 flags merge-never-overwrite; :88-95 disk_index
  --dry-run; :157-164 registry-индекс по id. Offline: `set "PYTHONUTF8=1" && python .../material_pipeline.py`.
- **RuneTuning**: `Runes/RuneEffects.h:8-336` (namespace!). Per-rune :11-95; каналы: Temperature/LightFlux/
  Entropy/Velocity/LifeForce/Memory/GravityZ/Resistance/TimeRate/SpaceDistortion/Void/Charge/DeathForce;
  Perthro_RandomShift :32. Пары :98-284/тройки :287-304/Resonance_* :311-335 — НЕ трогать.
  Применение: RuneEffects.cpp ApplyRuneById :329-384.
- `Data/RuneData.h:30-65`: RuneId:37/TrueName:40/Description:43/Element:46/MagnitudeDefault:49/
  ResonanceCost:52/Synergies:55/Opposites:58/Icon:61/Decal:64. **Scalar-полей НЕТ**.

## 2. SI среды
- `Runes/FieldState.h:8-22` EMaterialType 10 типов. :122-135 GetHeatCapacity: Stone 1/Wood 1.5/Metal .5/
  Water 4/Flesh 3.5/Crystal .8/Air .25. :137-150 GetConductivity: .1/.05/2/1.5/.75/.5/.01.
  **Soil/Fiber/Food fall through → default 1.0/1.0**. :172-182 ApplyMaterialDefaults (4 типа).
- Влажность — ДВА места: (1) `Runes/RunePhysicsTypes.cpp:47-55` GetEffective*=base*(1+Humidity);
  (2) `Runes/RuneEffectSolver.cpp:153-155` solver сам *(1+Humidity).
- Seam: RunePhysicsTypes.cpp:29-45 FromMaterial берёт gameplay-коэф. (SI не участвует); :57-65
  ToEnvironmentState теряет HeatCapacity/Conductivity (round trip теряет SI).
- `Data/MaterialData.cpp:124-128` HeatCapacity=Number(row,"cp") — **cp НЕТ → всегда 840**. :130-139 phase
  cp/latent (+legacy cp_s/cp_l/cp_g/lf/lv). :140-145 young/thermal_exp/dielectric/emissivity/porosity/
  tensile импортируются, но в профиль среды не экспортируются.

## 3. Arrhenius
- `Physics/ChemTuning.h`: WoodIgnitionTemperatureK 450 :5, MetalOxidationTemperatureK 600 :6,
  MetalOxidationEntropyThreshold .3 :7, OxidationLevelStep .001 :9, ExothermicEnergy 1000 :10,
  WoodBurnTemperatureDelta 25 :11, WoodBurnEntropyDelta .1 :12, WaterFreezeTemperatureK 273.15 :13,
  StoneCrack -5/.05 :14-15, OxidationEntropyStep .001 :16.
- `Physics/MaterialReactions.h:22-27`: ApplyContactReaction(A,B,T,Entropy,MassA=1,MassB=1)/ApplyOxidation/
  TryReact — **elapsed-time нет**. FMaterialReaction :5-15.
- `Physics/MaterialReactions.cpp`: ApplyOxidation :6-15 (порог :9, step per call); ApplyContactReaction
  :17-35 (+25K per call, без dt); TryReact :50-78 (пороги :56,:64); GetTable :37-48.
- **Duplicate fixed heat**: (a) `Materials/MaterialStateComponent.cpp:97-118` UpdateBurning: fuel=секунды
  :102 (не кг), каждый тик AddHeatEnergy до max(T+25,450K) :113-117; (b) `Materials/MaterialContactReactions.cpp:74-84`
  per tick per edge: ignition :74 + ApplyContactReaction :81 (ещё +25K) + ApplyOxidation :83-84.
- `Materials/MaterialTransform.cpp:5` **процесс-глобальный** SustainedSeconds; :76-84 сброс/накопление
  (общий на все тела); :87-108 прямые мутации (Density*=.3, Fracture=.9, ElecCond*=.2). Таблица :8-44:
  Wood→Charcoal 573K/5s, Stone→Lava 1700K, Water→Ice 273.15, Iron→Rust oxid>.8 :65.
- `Runes/RunePhysicsWorldSubsystem.cpp:175-204` StepWorld: :198 ApplyContactReaction **default 1кг**
  (в MaterialContactReactions.cpp:81 массы реальные); :202 ApplyOxidation без dt.
- R: `Physics/PhysicalUnits.h:33` MolarGasConstant=8.314462618 ✓.

## 4. materials.csv (Game/docs/data/)
- 4403 строки = header + **4402 данных**, utf-8-sig. 37 колонок: id,name,category,phystype,density,t_melt,
  t_boil,strength,mohs,kth,elec,aff1,aff1v,aff2,aff2v,lifedrain,memory,timeres,proc,flags,origin,yield_pct,
  gangue,flammable,magic_cond,brittle_response + specific_heat_solid/liquid/gas, latent_fusion/vaporization,
  young_modulus, thermal_expansion, dielectric_strength, emissivity, porosity, tensile_strength.
  **Ea/activation_energy НЕТ, cp НЕТ.**
- Granite :1052 (cp 769/852/462); Water :3031 (cp_l 4217). CSV из gen_materials_part1-6.py через
  build_materials.py — Ea добавлять в исходники.

## 5. Тесты (точные имена)
- Game.Data.RuneParity — Data/RuneDataRegistry.Test.cpp:5-34.
- Game.Data.RuneEffectParity — Data/RuneDataParityTests.cpp:213-318 (Perthro seed :238).
- **Game.Data.EnvironmentParity УЖЕ ЕСТЬ** (спека ошибочно считает новым) — RuneDataParityTests.cpp:324-399:
  пины 10 типов :333-345 (Soil/Fiber/Food 1/1 :342-344), humidity-независимость :351-357, defaults :362-396.
  Ребаланс = осознанное обновление пина.
- Game.Data.SchemaComplete — Data/DataSchemaTests.cpp:167; TensileVsCompressive :251; OrganicDecomposes :312;
  **ReimportParity :406-537** (count 4402 :438, dupes :453, Checks[16] :461-478, flammable :516, decomposes :525).
  MaterialImport/Fields/Exclusions/Capabilities — MaterialDataTests.cpp:21/32/61/72.
- Game.Materials.ContactOxidation — Materials/FieldInteractionTests.cpp:134 (Iron 700K :148); HeatSpreads
  :170 (900K :184); FireSpreads :229 (700K :254). Пороги 450/600 в тестах не хардкожены (входы выше);
  пороги: MaterialReactions.cpp:9,56; MaterialContactReactions.cpp:74; ThermalPropagationSubsystem.cpp:512.
- Game.Materials.ReactionData.OxidationUsesCapability/.IronNameAloneDoesNotOxidize/.ContactHeatAddsEnergyOnce —
  MaterialReactionDataTests.cpp:13/36/54 (ContactHeat пинит +25K/+50K за 1/2 вызова :64-88 — переписать осознанно).
- Game.Materials.Enthalpy.WaterBoilingPlateau/.FreezingCondensationReversible/.ExchangeConservesEnergy/
  .ProfileDataFlow/.MassSource — MaterialEnthalpyTests.cpp:19/50/96/219/278.
- Game.Physics.Chem.ContactCombustion/.Oxidation — Physics/ChemTests.cpp:5/22 (:27 через константу).
- FI1=HeatSpreads FI2=ContactOxidation FI3=FireSpreads pass (field-gates.json, run-20261121-172529).
  DATA-1=blocked (data-gates.json:8). **ReimportNoFieldLoss НЕ существует**.

## 6. Страж D5 → ReimportNoFieldLoss
- Паттерн: ReimportParity + `docs/data/dump_material_types.py` (read-only дамп →
  C:/Temp/ue-runs/dump-material-types-result.txt). Evidence: data-gates.json:12, HUMAN-QUEUE.md:14,
  run-20261121-175213 (дамп=CSV: Stone 600/Wood 1000/Metal 600/Water 200/Crystal 840/Soil 200/Fiber 401/
  Flesh 361/Food 200). Новый: Checks[] на ВСЕ генераторы, все поля до/после, incl. rune metadata.

## Порядок работ
1. RuneData schema + runes.csv + генератор (merge) → RuneParity/RuneEffectParity/SchemaComplete.
2. SI: cp-колонка, нормализация FromMaterial, влажность в ОДНО место, обновить пин EnvironmentParity
   (Stone-калибровка HUMAN-QUEUE), tensile/porosity в профиль → дельта-таблица.
3. Arrhenius (БАТЧ с п.2): Ea в part1-6, elapsed-time, убрать duplicate heat, per-body timer, массы
   StepWorld:198. Один ребаланс → одна reverification. 4. ReimportNoFieldLoss.
Ловушки: unity-build (префиксы хелперов, using только в функции); ANTI-LOOP 2→стоп; snapshot.ps1;
>10КБ safe_replace.ps1.