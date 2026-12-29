# SPF-STATE-FIX-1 • ACCEPTED_SOURCE_SCOPED

Мандат владельца на исправления получен. Исходная проверка f57118ec остаётся красной. Кандидат 9245bcf8ea241968017a86b0cc3226e7ac61d6d7 проверен в отдельном SPF-StateFix. Ревью кода выполнил отдельный агент без правок. Потребитель собран из Game-CentralIntegration 92fd24da. В Game ничего из SPF не импортировано.

| Сценарий | Факт Release и Debug |
|---|---|
| Чужая сессия | Отказ, B сохранила 500 Дж и свой снимок |
| 10000 ячеек | REFUSED_BUDGET_EXCEEDED, revision=1, журнал пуст, снимок не выдан |
| 9007199254740993 | Восстановлено точно |
| infinite | Восстановлено |
| Разошедшиеся копии | На 7d1c739 branches.exe завершился 1. После смены поколения на каждом commit на 9245bcf завершился 0 |
| Журнал | Проверено совпадение снимков на шагах 1–12 при лимите 10 |
| Числовые границы | Проверены исчерпание и выход за пределы signed int64 |

Независимое повторное ревью 9245bcf подтвердило проверку поколения и размера перед публикацией. Откат при исключении выделения памяти в ApplyJournal не гарантирован. Крупный граф по-прежнему нельзя сохранить. Размер структуры CoupledE2Session изменён, все клиенты требуют пересборки. Предыдущий benchmark не переносится. Формулы не менялись. Старые manifest и acceptance относятся к f57118ec. Применять delta.json только к его манифесту. SAR pin не изменён. UE, ASan, полный verify_all, общая интеграция не проверялись. Рабочие деревья master оставлены без правок.

Повторить из Game-CentralIntegration в PowerShell 7 для каждой конфигурации, указав новый пустой каталог в $r. Запускать штатные тесты из SPF-StateFix. Не использовать старый бинарный пакет. Откат состоит в отказе от подключения новой библиотеки.
```powershell
$r='C:/Temp/TLfix1-debug'; $cm='C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'; $src=(Resolve-Path ../SPF-StateFix).Path;
$config='Debug'
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
New-Item -ItemType Directory -Force $r | Out-Null; & $cm -S "$src/Core" -B "$r/core" -G 'Visual Studio 18 2026' -A x64 *> "$r/config.log" && & $cm --build "$r/core" --config $config --target spf_stateful_facade_tests spf_integration_contract_tests --parallel 3 *> "$r/core.log" && & $cm --install "$r/core" --config $config --prefix "$r/pkg" *> "$r/install.log"; if($LASTEXITCODE){Get-Content "$r/core.log" -Tail 6; exit 1}; powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; & $cm -S tools/central -B "$r/tests" -G 'Visual Studio 18 2026' -A x64 "-DSPF_SRC=$src" "-DCMAKE_PREFIX_PATH=$r/pkg" *> "$r/testconfig.log" && & $cm --build "$r/tests" --config $config --parallel 2 *> "$r/tests.log"
Push-Location $src
try {
  foreach($n in 'spf_stateful_facade_tests','spf_integration_contract_tests'){
    & "$r/core/$config/$n.exe"
    if($LASTEXITCODE){throw $n}
  }
  foreach($n in 'audit','baseline','branches'){
    & "$r/tests/$config/$n.exe" "$r/pkg/share/spf/materials.csv"
    if($LASTEXITCODE){throw $n}
  }
} finally { Pop-Location }
```
Следующий гейт — изолированный read-only адаптер каталога и границы UE. До запуска устранить привязку build_ue.ps1 к master и проверить эксклюзивный слот.
