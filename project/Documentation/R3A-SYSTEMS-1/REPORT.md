# R3A-SYSTEMS-1 · 26 декабря 2026

База 0a6a7d4c, codex/r3-alpha1-integration. Интеграционный прогон, без изменения обычной игры, SPH stepping OFF. Восстановлены отсутствовавшие 11 локальных ассетов из Game-CentralIntegration с проверкой SHA-256, без перезаписи. В Git хранится только assets.json. В первом логе ещё 368 отсутствующих зависимостей визуальных материалов (5,63 ГиБ в основном дереве), массовая копия не создавалась.

b0580c6a объединяет штатные tests.txt и r3a_systems.txt, проверяет каталог SPF, DLL и две версии WMS, отказывается менять чужие входы. Прогон 172127 в Game/Saved/Logs/Tests-20261226-172127.log завершил 58 проверок успешно, затем access violation во время ShardHookLargeStaysBody. В стеке Water и MonolithIndex, причинность не установлена. Это другой стек, чем у обоих предыдущих Cook.

3b91d978 добавляет опциональное исключение Monolith только для процесса тестов. Game/Saved/Automation/run-20261226-172306/index.json, RESULT=12. Состав совпал, 93/94. См. results.json. Прошли 28 ARS, 28 SimLoad, 4 WGS, 8 World, 6 Playable, включая сброс, обе проекции меди, остаток времени и экспериментальные SPH. В WMS 6/7. Единственная ошибка RaceExternalWriterAndAsync — WMS01C_EXT_WRITER not set. Прежние три REST в эту выборку не включены, остаются открытыми. Сравнение не заменяет проверку единого жизненного цикла всех систем.

В сценарий добавлены переменные процесса и проверка SHA-256 ext_writer.exe из TERRALAB-CENTRAL-RUNTIME-2/R2-UE.json и cut_tombstone_v11.json (blob 413e0116d04990e47fe8bd952e9b08800ffdfe9c на 89026028). После исправления выполнена только проверка входов с -PreflightOnly, 94 имени. По AGENTS §6 третий прогон в этой сессии исключён.

Следующая сессия — powershell -NoProfile -ExecutionPolicy Bypass -File tools/central/r3a_systems.ps1. Требуются прежнее дерево с Saved/Central либо -Source и каталог TLRuntime2-3cd59ad4 либо -Native с идентичными файлами. Проверить исключение второго писателя и неизменность обеих ревизий. Cook и упаковка остаются BLOCKED. Прежняя Alpha13 сохранена.
