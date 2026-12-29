# Спека C-1B-DATA1 — DATA-1 + SI среды + Arrhenius (один ребаланс)

Зона: Data/* (генераторы, RuneData.h, MaterialData.*), Runes/FieldState.h,
Runes/RunePhysicsTypes.cpp (среда), Physics/ChemTuning.h, Physics/MaterialReactions.h,
Materials/MaterialStateComponent.cpp, Materials/MaterialTransform.cpp.
Зависит: G0B ✓ (PhysicalUnits, MolarGasConstant), G0C ✓ (массы). HUMAN-QUEUE: референс
SI-нормализации + таблица A/Ea (предложения, ждут владельца). Пары/тройки RuneMatrix НЕ трогать.

## 1. runes.csv генератор (скаляры RuneTuning → URuneData)
- generate_rune_assets.py сейчас OMIT RuneId/Element и сбрасывает descriptions/synergies/
  opposites (Sam). Сохранять metadata; скаляры эффектов из RuneTuning → URuneData поля.
- RuneData.h:30-65 нет scalar-effect authoring schema — добавить.
- Пары/тройки остаются в RuneMatrix.cpp (363 комбинации верифицированы, не переписывать).
- Тесты: RuneParity, RuneEffectParity, SchemaComplete.

## 2. SI-нормализация среды (10 phystype) + дельта-таблица
- FieldState.h:122-149 switch коэффициентов; Soil/Fiber/Food fall through. RunePhysicsTypes.cpp:29-64
  humidity adjustment + profile→environment information-loss seam.
- Нормализовать из SI material/phase inputs (materials.csv); влажность применять ОДИН раз;
  identity и SI поля сохранять через round trips.
- MaterialData.cpp:121-149 generic cp читает отсутствующую колонку `cp` → fallback 840;
  phase-specific cp отдельно. Granite solid cp 769 (materials.csv:1052), Water liquid 4217 (:3031).
- Тест-контракт: «Stone не изменился, остальные — дельта» (EnvironmentParity новый контракт).
  Референс/дельты — HUMAN-QUEUE (гранит-калибровка Stone 1/.1 — предложение).
- Экспорт tensile_strength / porosity для D2 (сейчас в профиле нет — Sam).

## 3. Arrhenius вместо порогов (БАТЧИТЬ с DATA-1)
- ChemTuning.h:5-16 ignition 450K, oxidation 600K, fixed increments — магические числа.
  k = A*exp(-Ea/(R*T)), R = PhysicalUnits::MolarGasConstant, Ea — колонка CSV рядом с cp/alpha.
- MaterialReactions.h:22-27 нет elapsed-time аргумента — добавить bounded elapsed-time integration.
- MaterialStateComponent.cpp:97-117 fuel уменьшается со временем, нагрев fixed per call —
  тепло через AddHeatEnergy РОВНО один раз на потреблённую массу; убрать duplicate fixed heat.
- MaterialTransform.cpp:5,76-104 процесс-глобальный sustained timer + прямые мутации продукта —
  per-body progress (изоляция тел), отделить immutable reaction definitions от per-body state.
- RunePhysicsWorldSubsystem.cpp:175-203 separate fixed-step reaction path с default 1кг масс —
  согласовать с реальными массами (G0C).
- Тесты: ContactOxidation, FireSpreads, ReactionData.* (ContactHeatAddsEnergyOnce,
  IronNameAloneDoesNotOxidize, OxidationUsesCapability), Enthalpy.*. FI2/FI3 зелёные на порогах
  → осознанный ребаланс, одна повторная верификация.

## Гейты
RuneParity, RuneEffectParity, EnvironmentParity, SchemaComplete, MaterialImport/Fields/
ReimportParity, ContactOxidation, FireSpreads, ReactionData.*, Enthalpy.*. RESULT=0.
один ребаланс → одна reverification (не две). ANTI-LOOP: 2 неудачи → стоп.