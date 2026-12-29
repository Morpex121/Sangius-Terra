# КАНОН-ПАТЧ §5/§12/§13/§15.8 + LOG-41 — ПОДГОТОВЛЕН, НЕ ПРИМЕНЁН

Подпись владельца при приёмке PLAY1. Собран из фактов STATUS.md / SESSION-2026-11-23b.md
(веха B/C/E). Агент канон не правит (MASTER-PLAN §9). Дата подготовки: сессия 2026-11-23b.
Расширен 2026-11-23 (аудит владельца): §5 D5 ReimportParity, §15.8 острова,
§13 DATA-1/G/F/D/I и счётчики; PLAY1 9/12.

## Патч §5 (материалы)

Строка D5 ReimportParity:
- было: `Ассеты могут ещё нести нули в новых полях: D5 ReimportParity pending.`
- станет: `D5 ReimportParity ЗАКРЫТ 21.11 (run-20261121-175213): реимпорт 4402,
  дамп MaterialType = CSV точно (генератор: modify()+save only_if_is_dirty=False,
  legacy-repair merge). Реимпорт cp/Ea 4402 выполнен 23.11 (F2, run-20261122-221442).`

## Патч §12 (дорожная карта)

Строка этапа 1:
- было: `| 1 | Вертикальный срез (комната) | 🔄 90% |`
- станет: `| 1 | Вертикальный срез (комната) | ✅ замкнут (B/C/E green), приёмка PLAY1 владельцем |`

Абзац «Критерий замыкания этапа 1» дополнить:
«Этап 1 замкнут по коду: веха B/C/E GREEN (run-20261122-190545/191752). PLAY1: 9/12
готовы к приёмке владельцем в PIE (п.1–5,7,8,9,12); п.6 гранит разрез (FragmentBound
green broken=32, D6 в работе), п.10–11 звезда/ЧД (H в работе) — по LOG-35
не блокируют закрытие. Принято человеком: 0/12 до приёмки.»

## Патч §13 (что уже реализовано)

1. Строка Casting:
   - было: `island — p5 G1–G4 не вызывается из production`
   - станет: `остров снят (фаза A run-20261122-172846): FinishRoomPayment идемпотентен,
     production cursor-каст end-to-end; PlayRoomProductionCast green (run-20261122-190545)`
2. Строка UI:
   - было: `HudChainUpdates не подтверждён`
   - станет: `HudChainUpdates green (run-20261122-134337/150720); HUD читается в PIE
     (резонанс/Void/цепь/preview), ставится при possess`
3. Строка Physics (EM): уточнить — `EM: JouleHeating/JouleImpulseEnergy/LightningGrounds/
   PhasePlateau green (3A, run-20261122-153022); island остаётся до production-интеграции;
   em-gates.json EM1–EM3 «pass» без run-id → unverified (§15.7), 4 EM теста Fail baseline;
   MagneticField пишут только тесты (Лоренц=0), ElectricPotential мёртв`.
4. Строка Stellar:
   - было: `Stellar|—|—|island; 5 подтверждённых дефектов (LOG-26); ремонт не начат`
   - станет: `Stellar|—|—|island; H1 ремонт 4/6 green (2 red: CapturedLeavesSolver/
     TimeStopAtHorizon); stellar-gates.json unverified до run-id (§15.7)`
5. Абзац «Комната строится (B2×3, run-20261121-175213)»:
   - станет: «Комната играбельна (веха B/C/E GREEN run-20261122-190545/191752):
     L_TestRoom, GameMode=PlayRoomGameMode; 7 предметов asset-backed (Kindling 10 г,
     Log 1 кг, Nail 12 г, Bar 1 кг, Vessel 150 г, CopperPlate 0.2 кг, IceTile) с live
     MaterialState+RunePhysics; IMC+HUD в PIE; паркур C/V импульсом (LOG-09), курс
     9 кубов+маяк; бюджет 200 (BodyBudgetCap green).»
6. Абзац «Не подтверждено: Units.Work …, EM …, FragmentBound»:
   - станет: «Подтверждено: Units.Work (run-20261122-153835), EM JouleHeating/
     JouleImpulseEnergy/LightningGrounds/PhasePlateau (run-20261122-153022),
     FragmentBound green broken=32 of 32 + TerrainUntouched (run-20261123-001333),
     ThermalShock (run-20261123-001333). Не подтверждено: production GC-конвейер
     (FractureGCSpawnFragments 0 production-вызовов, GC-ассетов Content=0).»
7. Строка «PLAY1: 0/12 принято человеком»:
   - станет: «PLAY1: 9/12 готовы к приёмке владельцем в PIE (п.1–5,7,8,9,12);
     п.6 гранит разрез (FragmentBound green broken=32, D6 в работе), п.10–11
     звезда/ЧД (H в работе) — по LOG-35 не блокируют этап 1. Принято человеком: 0/12.»
8. Добавить абзац (первый замер производительности):
   «Frame time (PIE, L_TestRoom, dev-машина — НЕ целевая RTX3060): покой (6 тел)
   p50=16.667 / p95=17.412 / max=81.2 мс; 200 тел p50=20.456 / p95=24.994 / max=34.9 мс.
   Цель 16.6 мс: покой достигнут; 200 тел выше цели на этой машине. Консоль:
   Room.FrameBench N / Room.SpawnStress N. Оптимизация 200 тел — решение владельца.»

9. Абзац «Не работает: DATA-1 в работе (эффекты рун и среда из ассетов)»:
   - станет: «DATA-1 ЗАКРЫТ (фаза F): F1 руны 6/6 (run-20261122-210556) + F2
     SI/Arrhenius 13/13 (run-20261122-221442), реимпорт cp/Ea 4402. Не работает:
     симуляция полей в пространстве (PH2, отложена); разрушение Geometry
     Collections (PH3 — FragmentBound green, но production-конвейер остров);
     персистентность (WD3); паркур-телепорт через стену (PA1/PA2); планета; LLM для NPC.»
10. Абзац «Работает дополнительно к перечисленному» дополнить:
   «G TimeRate pair-clock min(TimeRate) концов (run-20261122-223233, 5/5);
   F2 SI/Arrhenius k=A*exp(-Ea/RT), дельта-таблицы provisional на ревью
   (run-20261122-221442, 13/13); D FragmentBound broken=32/32 + TerrainUntouched
   (run-20261123-001333); I ThermalShock σ=E·α·ΔT против tensile_strength
   (run-20261123-001333).»
11. Счётчики таблицы §13 (файлы/строки/тесты: Runes 195/62953/168, Materials 12/794,
    Magic 10/652, Casting 15/593, Physics 9/514 и др.) — устарели, ТРЕБУЮТ АУДИТА:
    точный пересчёт не выполнен; при применении патча пометить «требует аудита»,
    не выдумывать числа.

## Патч §15.8 (острова)

Строка островов:
- было: `Острова: Casting, EM, Stellar. GAME-DESIGN-CANON §11 помечает их «done» — не верить.`
- станет: `Острова: EM, Stellar. Casting снят (фаза A run-20261122-172846, 30/30):
  production cursor-каст end-to-end; прочие входы Casting (DispatchCast/
  ReplayProtection/CastSnapshot/NPCCastRequest) — 0 внешних ссылок, NPC не кастует.
  EM island остаётся: em-gates.json «pass» без run-id → unverified (§15.7), 4 EM
  теста Fail baseline; MagneticField пишут только тесты (Лоренц=0), ElectricPotential
  мёртв. Stellar island остаётся: H1 ремонт 4/6 green (2 red: CapturedLeavesSolver/
  TimeStopAtHorizon), stellar-gates.json unverified до run-id. GAME-DESIGN-CANON §11
  помечает их «done» — не верить.`

## Запись §14 (LOG-41)

### LOG-41 | 2026-11-23 | Этап 1 замкнут, PLAY1 9/12 | §5, §12, §13, §15.8
Веха B/C/E GREEN (run-20261122-190545/191752): комната L_TestRoom (PlayRoomGameMode)
играбельна — 7 предметов asset-backed, live MaterialState+RunePhysics, IMC+HUD в PIE,
паркур C/V импульсом (LOG-09), курс 9 кубов+маяк, бюджет 200.
PLAY1: 9/12 готовы к приёмке владельцем (п.1–5,7,8,9,12); п.6 гранит разрез
(FragmentBound green broken=32, D6 в работе), п.10–11 звезда/ЧД (H в работе) —
по LOG-35 не блокируют.
Остров Casting снят (фаза A run-20261122-172846): FinishRoomPayment идемпотентен,
production cursor-каст end-to-end (прочие входы Casting — 0 внешних ссылок).
EM: 3A green (run-20261122-153022), island остаётся; em-gates.json без run-id →
unverified (§15.7), 4 EM теста Fail baseline. Stellar: island, H1 ремонт 4/6 green.
D5 ReimportParity закрыт 21.11 (run-20261121-175213), реимпорт cp/Ea 4402 — 23.11
(run-20261122-221442). DATA-1 закрыт: F1 run-20261122-210556 + F2 run-20261122-221442.
G TimeRate run-20261122-223233 (5/5). D FragmentBound + I ThermalShock green
(run-20261123-001333). Счётчики §13 требуют аудита.
Первый frame time (PIE, dev-машина): покой p50=16.667/p95=17.412/max=81.2 мс;
200 тел p50=20.456/p95=24.994/max=34.9 мс. Оптимизация — решение владельца.
HUD: HudChainUpdates green (run-20261122-134337/150720), в PIE читается.
Калибровка B сверена с каноном: гвоздь ~11 кДж, пруток ~929 кДж (83×), сосуд ~63 кДж,
ток 2А·2Ом·0.5с=4Дж. Режимы переключает агент (LOG-39).

## Подпись

Принято владельцем: ____________________  Дата: ____________
(до подписи патч не применять; после подписи внести §5/§12/§13/§15.8/§14 и обновить STATUS)
