# KNOWN-DEFECTS — инженерное зеркало (30.12.2026)

Источник: CROSS-SYSTEM-VALIDATION-RD-1 (Qwen, ветка terralab/cross-system-validation-rd-1,
SHA 40b21ac) + верификация convergence. Дефекты подтверждены в коде на production
09ca678c; статус на текущем eb28d861 требует повторной проверки (откат в процессе).

| ID | Severity | Система | Локация | Суть | Статус на eb28d861 |
|---|---|---|---|---|---|
| D-001 | medium | Fracture/J | Materials/FractureGC.cpp:535 | `HalfState.Charge=BodyCharge` каждой половине → Σ=2×parent (экстенсивная величина как интенсивная). Латентный: нет живого потребителя; SLICE-путь корректен | проверить (откат) |
| D-002 | medium | Test/J | Materials/FractureGCTests.cpp:836 | `TestEqual(inherited Charge, Half.Charge, SourceCharge)` закрепляет D-001 (ложноположительный тест, проходит в 106/107 и 137/137) | проверить |
| D-003 | high | Magnetism/D | Runes/FieldState.h:147 + grep | Нет production-источника ненулевого MagneticField (только тесты) → Lorentz всегда 0 | NOT_IMPLEMENTED |
| D-004 | high | Steam/G | World/TerraSteam.h:5 | Пар — производный прогноз без обратного давления/конденсата в материал | NOT_IMPLEMENTED |
| D-005 | medium | Combustion/I | Materials/MaterialContactReactions.cpp | Замкнутая O2-атмосфера/продукты горения отсутствуют | NOT_IMPLEMENTED |
| D-006 | low | Time/K | Runes/RunePhysicsWorldSubsystem.cpp:76-135 | Хвост аккумулятора включает capped время (CENTRAL-FINAL BLOCKED carry) | documented |
| D-007 | low | Ledger/O | World/TerraSystemLinks.cpp:1148 | Знаковая конвенция Sink (ContactHeat−EntryDissipation) — знак зависит от значений | review |
| D-008 | low | Evidence/O | AM-PHYSICS-ATLAS-1/EVIDENCE.csv | 102 T-кода → runtime-артефакты Saved/Automation вне git (существуют на диске) | перенести в пакет |
| D-009 | info | Docs | EVIDENCE.csv D2 | Пины атласа 075d1957 устарели (124 drift); D2 receiver renamed MaterialProfile→Body | обновить пины |

## Новые наблюдения convergence (требуют проверки Haiku/Codex)

- SPH sleep: пик 1ef838b7 — 512/512 в покое; eb28d861 меняет WaterSphCore/World —
  повторить сценарий (H05/H06), не приписывать 512/512 текущему HEAD без прогона.
- FractureGC charge (D-001): convergence добавил «Guard conserved transfers across
  fracture» (4f3cfe62) — проверить, исправлен ли D-001 в eb28d861 (H06).
- UCT-CORE (AM/Convergence): conservation-инварианты переходов — H03.

Маршрутизация: Haiku (переносимые ядра/алгоритмы), Opus (архитектура/математика),
Codex (UE/runtime/тесты), Qwen (независимая повторная верификация).
