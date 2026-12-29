## Win64 и рабочая альфа

Новый пакет BLOCKED. UBT Win64 Development собрал Game.exe, stamp a1e0e6eef6ffb85ab77275ec1fb713ba35593a2e-20261226170802. Оба Cook остановились в движке с Array index out of bounds 1/1, Array.h:1339. UAT 25. В C:/Temp/TLR3A/FinalRD1 сохранены uat.log (17:08, последняя запись 10994/11160) и retry.log (17:15, 9609/11160, повтор без пересборки с -ini:Editor:[CookSettings]:SoftGCTimeFractionBudget=0). Логи прогресса не идентифицируют проблемный пакет. Третья попытка исключена по AGENTS §6. В следующей сессии сверить игнорируемый Content с Game-CentralIntegration. В R3A нет девяти файлов HighPoly_Tree_Model и двух текстур T_GrassPlain01_BC/N из TwinmotionMaterials. Причинная связь не установлена. Нужна символизация стека Engine и идентификация ассета до следующего Cook.

Рабочая резервная Alpha13, совпали 57/57 SHA-256 с release.json. tools/central/packaged.ps1 -Package ../TerraLab-Genesis-Alpha13 -Out <отдельный каталог> -Mode Keys, Water, Support, Journal. Все четыре отдельные проверки D3D12 прошли с exit 0. Для Water скрипт также проверил наличие двух PNG. Это не приёмка нового пакета. В текущем цикле не запускались дополнительные тесты миграции, starvation и восстановления после падения. Проверены CopperSliceRoundTrip, SlotStatuses, ZoneBodyStateRoundTrip в UE.

## Профиль R3A

FinalRD1/editor.ps1 -Package . -Out C:/Temp/TLR3A/FinalRD1/Benchmark -Mode Benchmark. UnrealEditor-Cmd -game, L_TerraLab, TerraForestRestore, TerraBuildYard, TerraFord, D3D12 offscreen 1280×720, RTX 3060 Laptop. Включён stat Tickables, dumpframe на кадре 301, отложенный quit. Код 0. Есть ошибки PythonTestRunner и пропуск слоя rock из-за недоступного меша. Одиночный прогон с диагностикой, репрезентативность для финального мира не доказана.

python tools/central/pack_metrics.py C:/Temp/TLR3A/FinalRD1/Benchmark. Из 480 кадров взяты последние 240. p50 / p95 / p99 в мс, см. profile.json.

|Область|p50|p95|p99|
|---|---:|---:|---:|
|Кадр|7,90|12,79|76,28|
|Игровой поток|5,75|12,28|78,32|
|Поток рендера|7,05|9,03|9,83|
|GPU|3,71|3,91|3,94|
|Tickables|0,142|0,265|0,527|
|AsyncLoading|0,015|6,14|68,06|
|Broadphase, 64 записи всего лога|0,018|0,026|0,028|

Кадры 328, 329, 332 и 333 превысили 33,3 мс. Пик на 332 составил 532,70 мс, из них AsyncLoading 381,79 и Tickables 89,50. В broadphase 16 тел, 6 пар, droppedTotal 0. Сначала исследовать загрузку и единичный пик Tickables. RAM процесса до 3374 МиБ, видеопамять устройства до 1130 МиБ по периодическим отсчётам nvidia-smi. Бюджет 6 ГиБ не подтверждён. p95 EventWait 2,978 мс, SyncBodies 0,0103 мс, ConsolidateInstanceDataAllocations 0,0023 мс. Общее число и объём аллокаций, копии CPU↔GPU и полная стоимость синхронизации NOT_MEASURED.

Диск C до очистки после Kimi 7,24 ГиБ, при сборке 49,83, после проверок около 47,9 ГиБ. Размеры во время сборки в disk-GiB-during-build.json. Это изменение свободного места с учётом сборок и фоновых процессов.
