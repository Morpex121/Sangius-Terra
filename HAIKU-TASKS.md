# HAIKU-TASKS — переносимые алгоритмы и физические ядра

Роль Haiku: переносимые CPU-алгоритмы, исправления ядер, тесты. Не трогать UE-интеграцию
(Codex) и архитектурные решения (Opus). База: production 09ca678c. Заморозка DeepSeek:
Runes/WaterSph*, World/SimLoadGovernor, Terrain/StTerrainLake* — не менять без согласования.

## HT-1 (P0, D-001) — FractureGC: разделение заряда по массе/объёму
- Файл: Game/Source/Game/Materials/FractureGC.cpp:535 (HalfState.Charge=BodyCharge).
- Сделать:.partition как SLICE (SliceContinuation.cpp:145 Share*Src; ZoneBodyPersistence.cpp:413-429
  mass partition + residual to largest)._charge extensive: Σ halves == parent (float ULP).
- Тест: новый CPU-тест sum(halves charge)==parent; обновить FractureGCTests criterion (с Codex).
- Критерий: E07_fracturegc_charge_conserved PASS; мутация full-copy CAUGHT.
- Артефакты: патч + тест + REPORT/LIMITATIONS/HANDOFF/MANIFEST/SHA256SUMS. Уровень CPU_TESTS_PASS.

## HT-2 (P1, D-004) — переносимая модель замкнутого пара
- Сделать: portable C++/python модель конденсации с обратным потоком массы в материал
  (эталон для production TerraSteam). Conservation молей/массы/энергии.
- Не внедрять в production (Opus архитектура, Codex UE). CPU-прототип + оракулы.
- Критерий: постоянное облако живёт >N шагов; обратный поток возвращает массу; нет двойного списания.

## HT-3 (P1, D-005) — переносимая модель замкнутого горения
- Portable: O2 транспорт, продукты горения, баланс реагентов с газом. Arrhenius rate feedback.
- CPU-прототип + оракулы; не внедрять.

## HT-4 (P2, D-003) — переносимый источник B (после решения Opus)
- Portable: токовые петли/намагниченность → B; оракул Лоренца. Ждёт архитектурного решения OT-1.

## HT-5 (P2) — воспроизводимость research-пакетов
- Повторить CENTRAL-FINAL sparse/time/optimization на CPU (python -B tests/test_package.py;
  clang++ мутации). Объяснить CRLF/common.hpp. Не дублировать закрытое без причины.

Ограничения: CPU-only, без UE/GPU; ANTI-LOOP (2 попытки); не ослаблять assert;
не присваивать UE/GPU/INTEGRATED. Комплект результата по tasks/PROTOCOL.md зеркала.
