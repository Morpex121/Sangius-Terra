# OVERNIGHT — автономный прогон 2026-11-23 (владелец спит)

Принципы: без вопросов; стоп-лосс фазы жёсткий; checkpoint после каждой зелёной
фазы; журнал дописывается после каждой фазы. Предрешённые ответы — §2 брифа.
Не переделывать закрытое: G0A/G0B/G0C/G1A-core (run-20261122-134337/135357/140423/141227).
6 эталонных падений: Units.Work, EM JouleHeating/JouleImpulseEnergy/LightningGrounds/
PhasePlateau, FragmentBound. PLAY1 старт 0/12.

## Фазы (статус / run-id / замер)
- ФАЗА 1 Швы каста (лимит 12): PARTIAL — части 1/2/4 green, часть 3 blocked
- ФАЗА 2 3A EM (лимит 16): GREEN run-20261122-153022 (24/24)
- ФАЗА 3 Units.Work (лимит 8): GREEN run-20261122-153835
- ФАЗА 4 DATA-1+SI+Arrhenius (лимит 16): CONTINUATION (крупный ребаланс, спека готова)
- ФАЗА 5 TimeRate (лимит 8): CONTINUATION (спека готова)
- ФАЗА 6 Stellar (лимит 16): CONTINUATION (ждёт фазу 5; спека готова)
- ФАЗА 7 Разрушение+бюджет (лимит 12): PARTIAL/BLOCKED (FragmentBound GC-debug; frame time не мерен)
- ФАЗА 8 Комната+паркур (лимит 12): CONTINUATION (спека готова)

## Журнал
(дописывается после каждой фазы)

### ФАЗА 1 — швы каста (PARTIAL, checkpoint run-20261122-151235)
Сделано (green): (1) публичный UResonanceComponent::RefundChannel(float) — finite-check,
raw-channel без clamp потолка, broadcast OnResonanceChanged; RefundPresentationResonance
переведён на него (friend-хук refund устранён; friend class оставлен для room-механики —
она использует private ReserveRoomSpend/PrepareRoomDebit/CommitRoomDebitNoNotify).
(2) RuneCastSpeed::ResolveSpeedWithRequest — явный ритуал при bRitualUnlocked && len<=RitualMaxChain,
иначе табличный авто-выбор; тест Game.Magic.CastLimits.ExplicitRitual Success.
(4) FRuneCastContext.CasterActor (TWeakObjectPtr<AActor>) + CastSpeed (uint8);
FRuneCastObservation + FOnRuneCastObserved на URunePhysicsComponent, broadcast ровно раз
после commitment в ApplyCast (predicted/actual ΔT/ΔQ, среда цели, кастер, скорость).
CastAtCursor заполняет CasterActor/CastSpeed. Провод, не прибор — прогрессия не реализована.
Гейты: RitualInterrupt Success, ExplicitRitual Success, BelowThreshold Success, CastLimits×8 green.
Заблокировано (часть 3): production cursor reservation. 4 ПРЕДСУЩЕСТВУЮЩИХ красных теста
(run-20261122-151235, подтверждено откатом — не регрессия): F3c.ActualCaster.ImmediateAllMaterials/
NoopMissAdmissionFailure/WaterNonfracturing + F3c.Payer.NotificationReplayReentry. Они вызывают
CastAtCursor без SeedReservation и ждут production-резервацию. BeginRoomReservation (зеркало
SeedReservation+ReserveRoomSpend) не сработал: фикстура/production не enroll'ит кастера
(bRoomCasterActive/RoomCasterEpoch) и item не имеет source-owner generation (GetCastOwnerGeneration).
Нужен полный enrollment+reservation поток в cursor-пути — отдельная careful-работа, вне стоп-лосса.
Неработающий метод удалён (код чист). Регрессий нет: 6 эталонных падений без изменений.

### ФАЗА 2 — 3A EM (GREEN, checkpoint run-20261122-153022, 24/24 RESULT=0)
RESEARCH-замеры (без угадывания): EMDIAG AreaM2=0.25 (вместо 1.0), R=8.0004; THERMALAREA
Touching=2→fallback 2500см², Touching=4→главный путь 10000см². Корень: порог главного
AABB-пути `TouchingPoints.Num() >= 3` ошибочно отправлял 2-точечный граневой контакт в
fallback WidthCm² (min half-extent 50см → 0.25м²). Размерность формул ВЕРНА (OverlapU*OverlapV
= см², Extents() Chaos = полный размер, конверсия :270 ×1e-4 верна — не тронута).
Фиксы: (1) ThermalPropagationSubsystem порог >=3 → >=2 (одиночные sphere-контакты остаются
в fallback); площадь грани стала 1.0м² → R=2.0007 Ом (номинал 2). (2) MaterialStateComponent::GetPhase
возвращает Profile.Phase (энтальпийная модель AddHeatEnergy/GetStateFromEnthalpy), не пересчёт
из T — на плато плавления T=t_melt, но фаза Solid пока скрытая теплота не поглощена.
(3) CanonicalSpells Lightning: ампераж 20000→500 (placeholder saturate'ил clamp 1000V →
V_Iron=V_Copper, ток Iron→Copper=0); success только при реальной инъекции (EMNetwork жив).
Гейты: JouleHeating/JouleImpulseEnergy/LightningGrounds/PhasePlateau Success (4 эталонных
падения закрыты). Thermal (HeatSpreads/ContactOxidation/FireSpreads/ExchangeConservesEnergy/
MassSource/ContactGraph) и EM1×7 — Success, ребаланс площади регрессий не дал.
Джоуль-шов аналитически: E=4Дж, два тела по +0.5K (решение владельца), через GetTotalJouleEnergyJ/
GetBodyJouleEnergyJ. Диагностический тест EMDIAG удалён после замера (research-артефакт).

### ФАЗА 3 — Units.Work (GREEN, checkpoint run-20261122-153835)
RESEARCH-замер WORKDIAG: AddForce VelCm=33.33, 100/Δv=3.000 → 3 сабстепа в 0.1с.
Корень: AddForce пер-тиковый — аккумулятор силы расходуется на первом сабстепе,
одиночный AddForce перед multi-substep кадром даёт dv=F/m·dt/substeps (33.3), не F/m·dt (100).
Это семантика API, не баг Chaos. ImpulseScale/KineticEnergy зелёные (AddImpulse мгновенный).
Решение (бриф option b, задокументировано): тест переведён на AddImpulse(F·t)=100 кг·см/с
→ dv=100 см/с=1 м/с (substep-независимо). Работа импульса из покоя = ΔKE=0.5·m·v²=0.5 Дж
(work-energy theorem), не F·d=1 Дж (сценарий постоянной силы). Гейт проверяет SI↔Chaos
energy-unit junction: KE_chaos=0.5·m·v_cm²=5000 кг·см²/с², /1e4=0.5 Дж = SI KE (1e-6).
Дрейф ограничен v·dt (substep-тайминг), не точные 10 см. Production: силу прикладывать каждый
тик пока эффект длится (канон §10 «авторство силами») — это разблокирует паркур-силы (фаза 8).
Гейты Units.Work/ImpulseScale/KineticEnergy Success. 5/6 эталонных падений закрыто.

### ФАЗА 7 — разрушение+бюджет (PARTIAL/BLOCKED)
FragmentBound (последнее эталонное падение): broken=0 из 32. Спавн (FractureGCSpawnFragments)
создаёт GC-компоненты, тест включает физику + ApplyExternalStrain(RootIndex, loc, Radius=100,
Depth=1, Factor=1, Strain=1000) + CrumbleCluster. Сигнатура engine верна
(GeometryCollectionComponent.h:714). Корень: модель повреждения/кластеризация GC не настроена
на разрушение в фикстуре (strain не накапливает damage выше порога / clustering). Engine-GC
debug — отдельный RESEARCH-гейт, не угадывание (ANTI-LOOP). D1 FractureThreshold/
BrittlenessTemperature зелёные (вариант C). D3 бюджет + ЗАМЕР frame time НЕ выполнены
(первое измерение производительности — приоритет продолжения). D6 разрез по прицелу — спека.

### ФАЗЫ 4/5/6/8 — CONTINUATION (спеки docs/specs/2026-11-22/ + ниже)
Стоп-лосс сессии: контекст исчерпан после фаз 1–3. Работа сохранена checkpoint'ами.
- ФАЗА 4 DATA-1+SI+Arrhenius: крупный осознанный ребаланс. runes.csv генератор (скаляры
  RuneTuning→URuneData, сохранить RuneId/Element/metadata — generate_rune_assets.py сейчас
  сбрасывает); SI-нормализация среды FieldState.h:122-149 (10 phystype, дельта-таблица
  provisional); Arrhenius k=A·exp(-Ea/RT) вместо порогов ChemTuning.h (450K/600K), якорь A
  под зелёный FI2/FI3, Ea колонка CSV (пиролиз 100-150, окисление 100-170 кДж/моль),
  per-body progress вместо глобального таймера MaterialTransform.cpp. Решение владельца §2
  уже в силе (Stone不变, дельта documented, один ребаланс).
- ФАЗА 5 TimeRate: pair-clock min(TimeRate) концов (§2 принято), один множитель на шаге
  процессов, guard 1e-4 только в делениях, true-zero=нет продвижения. Сейчас TimeRate через
  CustomTimeDilation + clamp 0.05..2 (RunePhysicsComponent.cpp:423). Разблокирует Stellar
  TimeStopAtHorizon.
- ФАЗА 6 Stellar (LOG-26, ждёт фазу 5 + caster identity фазы 1 ✓): TimeRate clamp→[0,2];
  сверхновая через AddHeatEnergy + MagicInjectionJ тег; захват UnregisterComponent+удаление+
  списание массы; r_s физический 2GM/c² vs MagicHorizonM (HUD оба); LightFlux 500·Dt² —
  RuneStellarRuntimeTest.cpp:171-173 ЗАКРЕПЛЯЕТ дефект, править ОБА (LOG-36/15.6);
  StepBlackHoles O(n²)→spatial admission; stellar-gates S1-S5 без evidence→unverified.
  Достижимость: CastGain 0.1→0.25, Гебо×5=chainLength×3, корм 2×2700=5400кг. НЕ чинить
  опровергнутое F3 (S1/S5/Gravity.Z/двойное Dt).
- ФАЗА 8 комната+паркур (ждёт Units.Work ✓): предметы под массу (щепка Pine 8-12г, гвоздь
  Iron 10-15г, клинок 90-110г, пруток 1.0-1.2кг, проволока Copper 20г×7, сосуд Water 120-180г,
  бассейн ~1.9кг, ниша Granite+Water 200г, блок Granite 1м³×2); паркур 9 кубов 0.5→7.6м+маяк,
  Райдо ИМПУЛЬСОМ (сила каждый тик, фаза 3), Гебо(C) притяжение силой. PlayRoomGameMode сейчас
  не wire'ит live material/rune-physics компоненты.
- ФАЗА 1 часть 3 (production cursor reservation): 4 красных F3c.ActualCaster/NotificationReplayReentry
  (предсуществующие). Нужен enrollment кастера (bRoomCasterActive/RoomCasterEpoch) +
  source-owner generation item + ReserveRoomSpend в cursor-пути. BeginRoomReservation-зеркало
  не сработало без enrollment.
## ОТЧЁТ (утром владелец читает первым)
Закрыто с run-id: ФАЗА 1 швы каста частично (RefundChannel/ExplicitRitual/observation green);
ФАЗА 2 3A EM run-20261122-153022 (24/24); ФАЗА 3 Units.Work run-20261122-153835.
Эталонные падения: 5/6 закрыто (JouleHeating/JouleImpulseEnergy/LightningGrounds/PhasePlateau/
Units.Work). Осталось FragmentBound.
Заблокировано: FragmentBound (GC broken=0, engine-debug модель повреждения/кластеризация);
Фаза 1 часть 3 cursor reservation (enrollment кастера + source-owner generation);
Фазы 4/5/6/8 — continuation (стоп-лосс контекста после фаз 1–3, спеки готовы).
ЗАМЕРЫ: GraniteCube 2700 кг ✓; Джоуль E=4Дж два тела по +0.5K ✓; Work импульс ΔKE=0.5 Дж ✓
(AddForce пер-тиковый, 3 сабстепа); frame time ✗ НЕ мерен (D3 не начат — приоритет продолжения).
PLAY1 (0/12 принято человеком): 1 щепка✗ 2 гвоздь✗ 3 пруток✗ 4 сосуд✗ 5 лёд✗ 6 разрез✗
7 термошок✗ 8 медь✗ 9 паркур✗ 10 звезда✗ 11 ЧД✗ 12 HUD✗. Фундамент заложен, приёмка впереди.
Дельта-таблица SI и A/Ea: ещё НЕ произведены (фаза 4 continuation); будут в docs/ provisional.
Что играть утром: пока нечего — комната не наполнена предметами под массу (фаза 8), Stellar не
отремонтирован (фаза 6). Ближайший играбельный шаг: фаза 7 FragmentBound+D3+frame time, фаза 8
комната; затем PLAY1 приёмка владельцем.
Канон: LOG-37 (импульс=3) и LOG-38 (синхронизация) внесены 22.11. Новых решений прогона нет
(§2 предрешён); правок канона не требуется.
