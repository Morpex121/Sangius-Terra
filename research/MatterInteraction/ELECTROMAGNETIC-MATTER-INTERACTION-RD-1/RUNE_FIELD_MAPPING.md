# RUNE_FIELD_MAPPING — руны -> поле -> вещество (без damage-spell и без иммунитетов)

Существующие руны/эффекты (base 7abb51be): Lightning = `{Ansuz, Fehu}` (`CanonicalSpells.cpp:39`) ->
`InjectCurrent(Target, 500 A, 0.1 s)` placeholder; Spark/TheOne дают `Charge` scalar в `RuneEffects.cpp`;
пары Ansuz/Fehu в `RuneMatrix.cpp` меняют Temperature/Memory/etc.; `FFieldState` содержит Temperature,
Charge, ElectricPotential, MagneticField. Все свободы комбинаций рун сохраняются; никакие лимиты
игрока не вводятся.

## 1. Классификация эффектов: реальная физика / приближение / вымышленный закон

| Rune/effect | Existing mechanism | Proposed physical mapping | Class | Notes |
|---|---|---|---|---|
| Lightning `{Ansuz,Fehu}` | 500 A/0.1 s InjectCurrent placeholder; C2 code-ready-not-run | rune external current/energy source event -> EQS conduction patch + Joule heat; energy/charge ledger(budget) | PHYSICAL (EQS) with FICTIONAL source tuning | source parameters driven by rune budget (`CastPhysicsLightningAmperes` formula candidate) but source itself is fictional external work; do not call it real lightning |
| Spark / Charge scalar | `S.Charge += Spark_ChargeDelta*Magnitude`; gameplay units, clamp ±1000 | map to explicit source charge/EMF event in ledger; unit conversion only via explicit adapter | GAMEPLAY_ABSTRACT (source), PHYSICAL downstream (conduction/Joule) | charge is not coulombs until adapter; keep existing scalar default until migration |
| Ansuz/Fehu pair scalars (Temperature, LifeForce, Memory, Entropy) | RuneMatrix pair deltas | unchanged gameplay scalars; temperature delta feeds thermal core; not EM field equations | FICTIONAL_LAW / GAMEPLAY | preserve combo freedom; no new restriction |
| MagneticField field in FFieldState | no production writer; Lorentz force uses it | dipole/coil magnetostatic sampler (linear mu) or rune-defined external source B with ledger; Lorentz impulse DTO | PHYSICAL (magnetostatic) / FICTIONAL source amplitude | field owner separate from matter; no free work (E06/E08) |
| ElectricPotential field | only cast pricing; clamped ±1000V | EQS potential from network/conduction patch; field patch owns local phi; global potential not clamped; pricing stays read-only | PHYSICAL (EQS) | charge energy price uses floor 1V today; candidate keeps schema |
| MagnetizationLevel | increment on lightning if bIsMagnetic or sigma>0 | gameplay scalar; NOT a hysteresis law; nonlinear B-H only with validated data (UNSUPPORTED now) | GAMEPLAY_ABSTRACT | do not claim ferromagnet physics |
| DielectricStrength | stored, unused | breakdown threshold model E10 GAMEPLAY_ABSTRACT with hysteresis + energy reservoir | GAMEPLAY_ABSTRACT | not realistic lightning claim |
| Electrochemistry / MHD / FDTD | absent | future optional contracts (E09/E11/E12) | PHYSICAL models, deferred from alpha | no activation of SPH; no mixed-resolution fix claimed |

## 2. Минимальный первый slice (alpha)

1. Управляемое руническое поле: источник события (id, generation, epoch, энергия/заряд) с ledger.
2. Проводник/изолятор: классификация материала PROXY/UNSUPPORTED (unit-tagged), сеть/патч EQS.
3. Ток: распределённый/conduction solve до tolerance (banded/PCG), без clamp и 8-sweep заглушки.
4. Измеримый нагрев: atomic Joule plan -> MaterialThermalCore, один депозит на событие, phase plateau,
   ledger J (E04/E14).
5. Магнитное воздействие: диполь/катушка B -> Lorentz force DTO -> SMS/Chaos (E05/E06/E08).
6. Простая индукция: RL/Faraday и (опционально) 1D magnetic diffusion (E07).
Плазма/MHD/FDTD — расширяемые контракты, не требуются для alpha. Field-first и gameplay-only
сравнены в MODEL_COMPARISON.md (выбран graph-first + local patches).

## 3. Что должно быть удалено/заменено при интеграции (default-OFF adapters)

- 500 A placeholder call в `CanonicalSpells.cpp` -> адаптер к rune-source ledger (несколько недель
  совместимости: оставить старый путь под флагом OFF).
- `StepPassive` arc heat с фиксированными +250/+500 K и `ArcHeat` двойной нагрев -> Joule plan/ledger.
- 8-sweep GS и clamp ±1000 V -> solver с residual gate и статусом; clamp только как UI/диагностика, не
  физика.
- Три хранилища заряда (Rune/WMS/EMNetwork) -> один owner + read-only mirrors.
