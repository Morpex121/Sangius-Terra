# Спека C-3A-EM-verify — верификация C2/C3 (EM→тепло)

Зона: Physics/EMNetworkSubsystem.*, Physics/EMJouleTests.cpp, Physics/EMLightningTests.cpp,
Magic/CanonicalSpells.cpp, Materials/MaterialStateComponent.cpp (фаза).
Зависит: G0C ✓ (массы верны). Решение владельца: Джоуль = два тела по +0.5K, ΣΔU=4Дж.

## Эталонные падения (run-20261122-141227) и диагностика
1. JouleHeating: «contact resistance near nominal 2 Ohm» — R=DeltaV/I вне [0.5,8] Ом.
   Ток I≈2А проходит (assert series current passes), значит DeltaV неверен.
2. JouleImpulseEnergy: «contact resistance near nominal 1 Ohm» — та же природа.
3. LightningGrounds: «injected current flows Iron->Copper» / «Iron node above Copper» —
   инъекция не маршрутизируется между проводниками.
4. PhasePlateau: «phase stays Solid on the fusion plateau» — GetPhase (по T) расходится
   с энтальпийной фазой на плато плавления.

## Установлено этой сессией (не повторять)
- Площадь контакта УЖЕ корректно cm²→m²: ThermalPropagationSubsystem.cpp:270
  `Record.AreaM2 = AreaCm2 * 1.0e-4f`. Units-гипотеза ОПРОВЕРГНУТА.
- EdgeConductance = SigmaSeries * AreaM2 / Length (EMNetworkSubsystem.cpp:83-95);
  Length = dist/100 (cm→m, верно). SigmaSeries = harmonic mean conductivities.
- Подозрение A: оценка площади патча manifold (OverlapU*OverlapV / WidthCm²,
  ThermalPropagationSubsystem.cpp:243/262) мала против полной грани 1м² → G мал → R>8.
- Подозрение B: проводники tau→0 (ChargeRelaxation) мгновенно выравнивают потенциал →
  нет устойчивого тока Iron->Copper (LightningGrounds).

## RESEARCH-шаг (первым, продукт = замер, не фикс)
Диагностический тест/лог: фактические AreaM2, LengthM, SigmaEff, DeltaV, R для пары
Iron-Soil (1м кубы, sigma 0.5). Сравнить с номиналом A=1м², L=1м, R=2Ом. Без этого не фиксить.

## Фиксы (после замера)
- Если площадь патча мала: калибровать оценку площади контакта под полную грань (или
  принять патч-модель и расширить тест-номинал осознанно — ребаланс, документировать).
- Lightning: CanonicalSpells.cpp placeholder 20000А/0.1с reports success без реальной
  инъекции → реальная InjectCurrent, success только при фактическом токе.
- PhasePlateau: фаза на плато должна читаться из энтальпии (латентное плато), не из T.
  MaterialStateComponent GetPhase vs Profile enthalpy phase — согласовать.
- Джоуль-шов АНАЛИТИЧЕСКИ: I=2А R=2Ом t=0.5с → 4Дж → два тела 10г c=400 по +0.5K,
  ΣΔU=4Дж. EMJouleTests уже так устроен (строки 255-264); чинить производство, не тест.
  SI-леджер тепло НЕ учитывает (LOG-21) — сверять через GetTotalJouleEnergyJ/GetBodyJouleEnergyJ.

## Гейты
EM.LightningInjects/Grounds, JouleHeating, JouleImpulseEnergy, ThermalSeamConservation,
PhasePlateau, JouleTriggersOxidation. RESULT=0. ANTI-LOOP: 2 неудачи замера → стоп, спека.