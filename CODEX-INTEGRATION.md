# CODEX-INTEGRATION — UE-интеграция и runtime

Роль Codex (локально): UE-сборка, production-код, runtime, GPU. База 09ca678c
(Game-R3A worktree, активная интеграция DeepSeek — не конфликтовать).

## CI-1 (P0, D-002) — исправить критерий теста FractureGC
- FractureGCTests.cpp:836 TestEqual("inherited Charge", Half.Charge, SourceCharge) —
  закрепляет неконсервативность. Заменить: sum(halves.Charge)==SourceCharge (float ULP),
  каждый half 0≤q≤parent. Интенсивные T/Phase оставить как есть.
- После HT-1 (partition fix): тест должен PASS с новым критерием.
- Сборка: tools/ue/build_ue.ps1 -Tests "Game.Materials.PlanarCutTwoHalves"; RESULT-коды по AGENTS.md.

## CI-2 (P0) — верификация воды в runtime
- run-20261229-144847: LakeSleepReturnsMass PASS, SphLedgerThawLatticeStep PASS,
  SphSleepFullPath FAIL (40/512 частиц, 3.776/4.096 кг в объём). Подтверждено первичным index.json.
- Задача: довести SphSleepFullPath (незавершённый переход; потеря массы не установлена).
  Заморозка DeepSeek: WaterSph* не менять без согласования; патч-кандидат + HANDOFF.
- WholeWorld 1-4 PASS (контрольное тело 315 K / 664.599609 кг / 178365248 Дж; ревизии 1/2;
  cold read; truncation recovery). Воспроизвести при следующей сборке.

## CI-3 (P1, D-003) — UE-проводка источника B (после OT-1/HT-4)
- Внедрить production-источник ненулевого MagneticField по контракту Opus.
- Тест: Lorentz force в общем мире (не только изолированный оракул).

## CI-4 (P1, D-004/D-005) — UE-внедрение замкнутого пара/горения (после OT-2/HT-2/HT-3)
- Внедрить обратный поток конденсата/давление по контракту; тесты conservation в общем мире.

## CI-5 (P2) — runtime frame budget / SIM-LOAD (E12 NOT_RUN)
- Измерить p50/p95/p99 CPU/GPU/очередь/VRAM при комбинированной нагрузке (E12 сценарий).
- Деградация при превышении бюджета SIM-LOAD; порядок обновления; starvation/overflow.
- GPU-верификация только при фактическом запуске (не заявлять без прогона).

## CI-6 (P2, D-008) — переносимость runtime-evidence
- Архивировать run-артефакты (Saved/Automation index.json, WorldProbe logs) в пакет/зеркало,
  чтобы evidence был воспроизводим не только на build-машине.

## Сборка/тесты (локально, UE 5.8.4)
- tools/ue/build_ue.ps1 -Tests "Имя+Имя"; cast-семья через _run_tests_game.ps1 (-game).
- RESULT: 0 OK, 1 BUILD_FAILED, 10 BUSY, 11 EDITOR_RUNNING, 12 TEST_FAILED, 13 NO_TESTS, 14 CRASH, 15 TEST_TIMEOUT.
- Unity-ловушки: project/BuildMetadata/AGENTS.md зеркала §3. snapshot.ps1 до/после правок.
- Known-red baseline: Game.Water.SphSleepFullPath (объявлен); pass = ноль НОВЫХ красных.

Ограничения: не отключать системы ради тестов; не ослаблять критерии; не создавать новую альфу;
уровни UE_BUILD_PASS/UE_RUNTIME_PASS/INTEGRATED — только по evidence с run-id.
