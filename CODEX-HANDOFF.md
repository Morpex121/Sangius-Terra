# TerraLab · 877a84ad

Технический срез 877a84ad77f8194a78be740f8e2af65b0dfa2d9d. GameEditor 79/79 выбранных проверок. Два запуска L_TerraLab с рендером D3D12 по 720 кадров. В варианте B включён экспериментальный TerraDebtBudget. Сводка и отпечатки исходных журналов в manifests/CONTROL.json, замеры в evidence/877a84ad. Свежая упаковка и длительный прогон не проводились. Сборка affc69d9 и результат 198/198 относятся к предыдущей версии.

## Историческая справка · affc69d9

# Локальному интегратору

Источник `codex/terralab-deepseek-05` @ `affc69d9109ec48e981a814aef873252a2013695`. Предыдущая игровая база `7686d82fb19262e3f4fbbc24ca475987e31cfcb2`. Применять старые патчи этапов 01–04 повторно не нужно. Сопоставить файлы по [изменениям](evidence/alpha05/changes.csv). Путь `project/Source` в зеркале соответствует `Game/Source` в полной копии, `project/Config` соответствует `Game/Config`, `tools/ue-reference/central` соответствует `tools/central`.

Локально применён UE 5.8.4 Development, MSVC 14.50.35739, SDK 10.0.22621.0. Игровой модуль требует точной арифметики. Проверять /fp:precise у игрового target. Планы metal_lab и mixed_lab загружаются как UFS. Не подменять проверку хеша. Включать в Cook ресурсы Niagara, WaterAdvanced, Input и динамически загружаемое окружение.

Карта `/Game/SangiusTerra/L_TerraLab`. Основной режим `-TerraWorldSave -TerraFord -TerraLiveWater -TerraSteamDrive -TerraFirebreak`. В отдельных профилях с префиксом WorldProbe- проверены сценарии Game.Central.GroveKeys, WorldKeys, WaterInput, Firebreak, WholeWorld. Для пяти этапов WholeWorld также использовались `-TerraObserveSPH -TerraSupportWake -TerraExactP95 -TerraWakeIndex -TerraArsCellCollect -TerraDebtBudget`, без `-TerraSteamDrive`. Не переносить тестовые флаги в обычный запуск автоматически.

Последовательность локальных команд из полной рабочей копии после подготовки окружения WMS, каталога и подключённых ресурсов. Подставить новые пути и уникальные профили.

```powershell
& ./tools/central/r3a_systems.ps1 -PreflightOnly
& ./tools/ue/build_ue.ps1 -WithoutMonolith -Tests ((Import-Csv $EditorCsv).test -join '+')
& ./tools/central/firebreak_package.ps1 -Label Alpha05
& ./tools/central/firebreak_client.ps1 -Client $GameExe -Out $FreshClientProfile
& ./tools/central/firebreak_probe.ps1 -Client $GameExe -Out $FreshForestProfile
```

Список для $EditorCsv лежит в `evidence/alpha05/editor.csv`. Вариант пяти прогонов Win64 использовал логику `world_probe.ps1` с заменой редактора на игровой процесс и добавлением просеки. В облаке только переносимые проверки. Не запускать snapshot.ps1 из зеркала.

Откат изменений нового пакета должен сохранять пользовательские профили. Новую версию снимка проверять на изолированной копии. Следующие работы перечислены в NEXT.md.
