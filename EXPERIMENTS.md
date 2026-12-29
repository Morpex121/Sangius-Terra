# EXPERIMENTS — методология и результаты E01–E12

Production: `09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6`. Метод: verbatim-извлечение
чистых production-функций (provenance в harness) + прямое включение чистых
заголовков (SMS, CrossSystemLedger). UE-обвязка (UObject/Chaos/FArchive/tick) —
вне standalone; такие аспекты BLOCKED_DEPENDENCY/NOT_RUN, не заглушки.
Компиляция: `clang++ -std=c++17 -O2 -ffp-contract=off -fno-fast-math`.
Запуск: `python tools/run_experiments.py`. Результаты: `RESULTS/experiments.json`.

Статусы: PASS_RUNTIME / PASS_STANDALONE / PARTIAL / FAIL_REAL / BLOCKED_DEPENDENCY / NOT_IMPLEMENTED / NOT_RUN.

## E01 — Термическое разрушение· PASS_STANDALONE
- Физика: нагрев → градиент T → σ=E·α·ΔT (СИ, E из ГПа→Па) → критерий растяжения
  (tensile, НЕ compression; CANON §5/§7) → осколки → теплоёмкость экстенсивна.
- Начальные/граничные: Granite 2 кг, 293 K, поверхностный слой 0.5 кг, +200 кДж; ядро 293 K.
- Единицы: Дж, кг, К, Па, ГПа→Па (×1e9), МПа→Па (×1e6).
- Эталон: аналитический σ=E·α·|ΔT| (oracle check); масса 2×half==parent; C=Σ halves.
- Критерии/погрешность: stress==oracle (1e-3 rel); mass 1e-6 кг; C 1e-3 Дж/К.
- Проверка: harness E01 (GetThermalShockStressPa/EvaluateThermalShock verbatim MaterialStateComponent.cpp:201-228; энтальпия MaterialProfile.cpp).
- Границы: полная перидинамика/эволюция трещин/теплопередача осколков NOT_IMPLEMENTED в production; FractureGC charge defect D-001.
- Мутация 8 (σ без ΔT) CAUGHT E01_stress_oracle.

## E02 — Пар и давление · PARTIAL
- Физика: нагрев воды → доля пара (VaporMassFraction) → моли n=m/0.01801528 →
  p=nRT/V (V=8 м³) → нагрузка на стенку → SMS балка. Разрушение→выход газа NOT_IMPLEMENTED.
- Начальные: Water 1 кг, 293 K; нагрев до HBoilStart+0.5·(HBoilEnd−HBoilStart).
- Единицы: Дж, кг, моль, Па, м³, К. Эталон: frac=0.5; Sum==kg/M; p>0; SMS Resolve ok.
- Погрешность: frac 1e-3; moles 1e-6. Проверка: harness E02 (TerraSteam.h FLocalCloud::Add verbatim; SmsYardResponse production FEM).
- Границы: нет обратного давления/конденсата (TerraSteam.h:5 comment; D-004); разрыв→газ не реализован.

## E03 — Электротермическая связь · PASS_STANDALONE
- Физика: сеть потенциалов (Gauss-Seidel) → I=GΔV → Джоуль E=GΔV²Δt → половина
  каждому телу → рост T → σ(окисление)=σ₀(1−o) → фазовый множитель (лёд 1e-6).
- Начальные: 2 узла σ=2 См/м, A=0.01 м², L=0.1 м, V_A=3 В, V_B=0, Δt=0.1 с; Cu 2 кг cp385.
- Единицы: См/м, м², м, В, А, Дж, К. Эталон: ΣQконцов=GΔV²Δt (seam); I=GΔV; T>293; σ_ox=σ₀·0.5.
- Погрешность: seam 1e-4 rel; Ohm 1e-4. Проверка: harness E03 (SolveNetwork/EdgeConductance/PhaseFactor verbatim EMNetworkSubsystem.cpp; Джоуль half-split :712-744).
- Границы: непрерывная R(T) NOT_IMPLEMENTED (только фазовый шаг); кнопка инжекции не доказана.
- Мутация 1 (двойной учёт тепла) CAUGHT E03_joule_seam.

## E04 — Гравитационная связь · PARTIAL
- Физика: a=max(μ/max(r²,0.25),a_min) → гидростатика Tait p=B((ρ/ρ₀)^γ−1), B=2000 Па, γ=7.
- Начальные: μ=4 м³/с², r=1/2/0.1 м; ρ=1000/1010 кг/м³. Единицы: м³/с², м, м/с², Па.
- Эталон: a(1)=4, a(2)=1, core clamp μ/0.25; p(ρ₀)=0, p(1010)>0. Погрешность 1e-9.
- Проверка: harness E04 (формула atlas B1 evidence CONFIRMED_DRIFT; Tait constants WaterSphCore.h:89-90 verbatim).
- Границы: полный обмен импульсом жидкость↔тело требует UE (WaterSphWorld/Chaos); самогравитация не доказана.

## E05 — Электромагнитная связь · NOT_IMPLEMENTED
- Физика: F=q(v×B). Оракул: 2 Кл, v=3x, B=1z → −6y Н; B=0→0; B→−B знак; v∥B→0.
- Проверка: harness E05 (ComputeLorentzForce verbatim RunePhysicsComponent.cpp:60-63).
- **Цепь отсутствует**: нет production-источника ненулевого B (grep: только тесты). D-003.
- Мутация 5 (порядок cross) CAUGHT E05_lorentz_oracle/sign_flip.

## E06 — Химико-термическая связь · PARTIAL
- Физика: Δm=m·min(Δt,t_ост)/t_бюдж; Q=Δm·Exo; рост T; бюджет не перерасходуется.
- Начальные: Wood 2 кг, бюджет 10 с, Δt 0.25 с, 40 шагов, Exo 1.5e7 Дж/кг, cp1700.
- Единицы: кг, с, Дж, К. Эталон: consumed==m0; Q==m·Exo; T>293; remaining≥0. Погрешность 1e-6 кг / 1 Дж.
- Проверка: harness E06 (формула atlas I1/I2; энтальпия production).
- Границы: Arrhenius feedback/замкнутая O2 атмосфера NOT_IMPLEMENTED (D-005).

## E07 — Адаптивная детализация · PASS_STANDALONE (+ FAIL_REAL дефект)
- Физика: ledger энергии (opening+work−loss+residual, paired±, conversions) + разделение
  заряда по массе с остатком крупнейшему (production Partition).
- Эталон: ledger Closes(1e-6); PairedSum==0; Σcharge детей==parent; каждый 0≤q≤parent.
- Проверка: harness E07 (CrossSystemLedger.h production; PartitionCharge verbatim ZoneBodyPersistence.cpp:413-429).
- **FAIL_REAL**: FractureGC.cpp:535 полный заряд каждой половине → Σ=2×parent (D-001); тест закрепляет (D-002).
- Мутация 3 (полная копия заряда) CAUGHT E07_charge_physical.
- Границы: ARS визуальный переход UE_REQUIRED.

## E08 — Адаптивное время · PASS_STANDALONE
- Физика: TimeRatePairClock=min(clamp(a,0,2),clamp(b,0,2)); истинный 0 замораживает;
  division guard 1e-4; аккумулятор fixed 1/60, max 8 шагов, backlog cap 0.25 с (drop+count),
  Frame сохраняет хвост.
- Эталон: pair(0.25,1)=0.25; pair(0,1)=0; clamp; 60 тиков→60 шагов/0 drop; hitch 0.5→cap+drop; 55мс→3 шага+хвост.
- Проверка: harness E08 (TimeRatePairClock verbatim RunePhysicsTypes.h:61-78; Tick accumulator verbatim RunePhysicsWorldSubsystem.cpp:76-135).
- Границы: хвост включает capped время (D-006 documented, CENTRAL-FINAL BLOCKED carry); EM таймер 0.1 с отдельный.
- Мутации 2 (min→max), 7 (drop хвоста) CAUGHT.

## E09 — Сохранение активного процесса · PARTIAL
- Физика: ledger round-trip (serialize entries→restore via AddFlow) сохраняет expected energy и paired sum.
- Эталон: |restore−before|<1e-9 Дж. Проверка: harness E09 (CrossSystemLedger production).
- Границы: UE FArchive/ZoneDisk путь и продолжение живого процесса BLOCKED_DEPENDENCY (UE); RestoreClockRates симметрия проверена статически (K2/K5 evidence CONFIRMED).

## E10 — Универсальность материалов · PASS_STANDALONE
- Физика: ОДИН алгоритм (нагрев 100 кДж/кг → состояние → σ → разрушение → σ_cond) для
  разных материалов; различия поведения ТОЛЬКО из параметров каталога.
- Данные: materials.csv (5286 ID), 8 материалов разных классов (Stone/Metal/Soil/Wood/Water/Fiber/Food/Crystal).
- Результат: 3 различных поведения (phase/fracture) из 8 материалов; все checks finite.
  Азурит/Алюминий/Иней fracture=1; Аллювий/Биоуголь/Волокно/Бульон/Апатит fracture=0; Иней phase=1 (Liquid).
- Проверка: tools/run_experiments.py E10 sweep (params из CSV, алгоритм неизменен).
- Вывод: различия возникают из свойств материала, не из сценария — универсальность подтверждена на computable цепочке.

## E11 — Переход между регионами · PASS_STANDALONE
- Физика: ledger transfer active→remote (sink −200 + source +200), заряд −0.05/+0.05;
  сумма энергий==opening; opening charge+Δ==parent.
- Эталон: conserved 1e-9 Дж; charge 1e-12 Кл. Проверка: harness E11 (CrossSystemLedger production; Sink convention negative per TerraCasting.cpp:86).
- Границы: полный cold streaming/передача владения BLOCKED_DEPENDENCY (UE zone runtime).

## E12 — Комбинированная нагрузка · PARTIAL
- Физика: SMS FEM solve + EM 64 узла Gauss-Seidel 64 итерации + энтальпия; стабильность (no NaN),
  коммутативность энергии (enthalpy — функция состояния), стоимость.
- Проверка: harness E12 (production solvers). Результат: stable, order-commutative, cost зафиксирован.
- Границы: runtime frame budget/SIM-LOAD деградация NOT_RUN (UE required).

## Mutation testing (критические межсистемные связи)
6/6 CAUGHT целевыми проверками (новые падения относительно base):
1 Джоуль double-count→E03_joule_seam; 2 PairClock min→max→E08_pair_min/zero_freeze/clamp;
3 заряд full-copy→E07_charge_physical; 5 Lorentz sign→E05_lorentz_oracle/sign_flip;
7 accumulator drop tail→E08_tail_preserved; 8 stress без ΔT→E01_stress_oracle.
Тавтологичность: E07_fracturegc_charge_conserved намеренно FAIL (дефект D-001); мутации
оцениваются по НОВЫМ падениям, не по постоянному дефекту.
