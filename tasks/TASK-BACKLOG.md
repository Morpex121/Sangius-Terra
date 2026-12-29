Production 1ef838b7f3d6ef8d5c07f0bad166cf97290baa70 · codex/terralab-central-convergence-1 · GameEditor + Game Win64 Development PASS · UE 129/130 · WholeWorld 4/4

Current evidence in manifests/CONTROL.json. Start with NEXT.md. Earlier counts, task assumptions and SHA references below are historical.

# Очередь SYNTX · центральная интеграция

Источник 09ca678c35b84e1f1f0a0b8527e88d4dbf0bf3a6. Начинать сверху. P0 защищает целостность состояния перед расширением допуска. P1 проверяет физику. P2 ограничивает вычисления. P3 расширяет функции. P4 исследует границы применимости. Референсные случаи синтетические. Для фактических отказов см. [контроль](../STATUS.md).

|Пакет|Приоритет|Проверяемый результат|Исполнитель и проверка|
|---|---|---|---|
|[CL-001](pending/CL-001/TASK.md)|P0|Остаток REST после 600 шагов|Haiku → Opus → Haiku|
|[CL-005](pending/CL-005/TASK.md)|P0|Единственный владелец массы|Haiku → Opus → Haiku|
|[CL-006](pending/CL-006/TASK.md)|P0|Миграция World-v2 и проекций WMS|Haiku → Opus → Haiku|
|[CL-002](pending/CL-002/TASK.md)|P1|Лёд и повторное оттаивание|Haiku → Opus → Haiku|
|[CL-003](pending/CL-003/TASK.md)|P1|Замыкание импульса SPH|Haiku → Opus → Haiku|
|[CL-004](pending/CL-004/TASK.md)|P1|Работа давления на свободной границе|Haiku → Opus → Haiku|
|[CL-007](pending/CL-007/TASK.md)|P1|Заряд мелкой фракции|Haiku → Opus → Haiku|
|[CL-011](pending/CL-011/TASK.md)|P1|Пар между источниками|Haiku → Opus → Haiku|
|[CL-012](pending/CL-012/TASK.md)|P1|Стоимость новой поверхности|Haiku → Opus → Haiku|
|[CL-018](pending/CL-018/TASK.md)|P1|Восстановление нагрева EM|Haiku → Opus → Haiku|
|[CL-010](pending/CL-010/TASK.md)|P1|Горячая опора SMS|Haiku → Opus → Haiku|
|[CL-022](pending/CL-022/TASK.md)|P1|Удалённая смена и доставка|Haiku → независимый CPU-review|
|[CL-020](pending/CL-020/TASK.md)|P2|Переносимость шести упавших пакетов|Haiku → независимый CPU-review|
|[CL-008](pending/CL-008/TASK.md)|P2|Разреженные ячейки на границе LOD|Haiku → независимый CPU-review|
|[CL-014](pending/CL-014/TASK.md)|P2|Инвалидация CSR при смене фазы|Haiku → независимый CPU-review|
|[CL-015](pending/CL-015/TASK.md)|P2|Активация SAR без потери защищённых тел|Haiku → Opus → Haiku|
|[CL-016](pending/CL-016/TASK.md)|P2|Долг времени при переходе в FAR|Haiku → Opus → Haiku|
|[CL-019](pending/CL-019/TASK.md)|P2|Плавучесть при смене представления|Haiku → независимый CPU-review|
|[CL-013](pending/CL-013/TASK.md)|P3|Прерывание цепочки рун|Haiku → независимый CPU-review|
|[CL-017](pending/CL-017/TASK.md)|P3|Пробелы свойств в каталоге|Haiku → независимый CPU-review|
|[CL-009](pending/CL-009/TASK.md)|P3|Обратная реакция магнитного источника|Haiku → Opus → Haiku|
|[CL-025](pending/CL-025/TASK.md)|P4|Условия допуска F06|Haiku → Opus → Haiku|
|[CL-026](pending/CL-026/TASK.md)|P4|Обратная связь газовой фазы|Haiku → Opus → Haiku|

Предыдущие карточки сохранены в Git на d4c0fb735d80746500c9e022ce5009e0ba512dc2. CL-020 переориентирована на шесть фактических отказов. CL-021 исключена как повтор исследования. CL-023 заменён обязательным HANDOFF для каждого пакета. CL-024 перенесён в проверку перед публикацией. Версия 2 карточек сохраняет номера тематических задач.
