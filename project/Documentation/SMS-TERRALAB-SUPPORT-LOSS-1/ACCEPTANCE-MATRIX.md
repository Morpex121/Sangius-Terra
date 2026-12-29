# Границы проверки

| Проверка | Результат | Evidence |
|---|---|---|
| Центральный редактор | PASS_SCOPED | 4e8f929a, 031257 15/15 NullRHI с TL_WF2_SUBSTEP=1 |
| Обычный ввод | PASS_SCOPED | ed779cad, 223415 D3D12 InputKey в standalone через редактор, ручной ввод NOT_RUN |
| Sweep один шаг | FAIL | 223044, 8 случаев 480 м/с 30 Гц недоход 2.6 см вместо ≤2 см, без сквозного прохода |
| Реальная подгрузка | NOT_RUN | сравнивали зарегистрированное препятствие и его отсутствие |
| WMS TT5 | PASS_SCOPED | 578471ff, 223733/223912, 025206/025337, 030651/030724 |
| D1/D2 | PASS_SCOPED native | реакции и момент, все отсчёты |
| D3/D4 | PASS_SCOPED native | 60,120,240 Гц, 1 с в каждом из трёх режимов, TOI и траектория |
| D5 | PASS_SCOPED native | ENERGY-LEDGER.md, отдельный Python-аудит |
| D6 | PASS_SCOPED native | 7/7 мутаций достигнуты и отвергнуты. Gravity, Reaction, Mass, Impulse, Stable, Motion, Scale |
| D7 | PARTIAL | три идентичных файла по 1260 контрольных строк, reset нативный. UE и повторный вход NOT_RUN |
| Внутреннее разрушение, WMS стенда | BLOCKED | законы, перенос и provider не утверждены |
| Win64 | BUILD PASS | UAT exit 0. Запуск пакета, F5/F6 и ввод в нём NOT_RUN |
| D3D12 performance на финальном SHA | NOT_RUN | см. NY-BUILD-STATUS.md |

Все verdict относятся к указанным SHA. Общей приёмки нет.
