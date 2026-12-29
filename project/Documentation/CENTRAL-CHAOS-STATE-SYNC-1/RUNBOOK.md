# Воспроизведение

PowerShell 7 в Game-CentralIntegration, только при действующем эксклюзивном слоте, чистом checkout и без постороннего UE/UBT. Сначала проверить git status -sb. Установленный UE 5.8, Win64 Development GameEditor, D3D12 проверяется отдельно. Снимок перед сборкой обязателен. Каждый запуск получает новую директорию, запуск при наличии пользовательских .sav прекращается. Не удалять данные для запуска теста.

~~~powershell
$r='C:/Temp/TLRuntime2-3cd59ad4'
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -LockWaitSeconds 0 -Tests WMS.Sync.Matrix
~~~

Полученный путь к Tests-*.log передать в tools/central/runtime2/sync_trace.py как первый аргумент, затем fixed и новый путь json. Два старых режима baseline и control применяются к 20261218-230803 и 20261219-114514. Диагностическая матрица регистрирует наблюдения. Приёмка требует ещё и успешного разбора Python. Старые красные логи 20261218-225817 и 225943 хранятся отдельно, их повторное исполнение не требуется.

На финальном кандидате запускали тот же snapshot, затем `powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -LockWaitSeconds 0 -Tests "WMS.Sync.Pending+WMS.Runtime2.MovingClose+WMS.Sync.Matrix"` при TL_SYNC_LIFT=0. Перед каждым повтором проверить отсутствие чужого процесса UE/UBT и наличие слота.

Для MovingClose в отдельных процессах установить $env:TL_SYNC_LIFT в 0 и 1 по два раза, каждый раз выполнить указанные snapshot и build с -Tests WMS.Runtime2.MovingClose. Исходные выкладки и критерии сохранены. Завершать серию при первой ошибке, не повторять одинаковую проверку после двух отказов.

~~~powershell
pwsh -NoProfile -File tools/central/runtime2/flight.ps1
pwsh -NoProfile -File tools/central/runtime2/run.ps1 -Native $r -Full
pwsh -NoProfile -File tools/central/runtime2/run.ps1 -Native $r -Full -Fehu
python -B tools/central/runtime2/probe.py $r run-sync-fresh
& ./tools/central/live.ps1 -DllSha256 08953211B61E992109AEF79C0286EE4F048D5655EACD703D2D03CEBE21E2D7E5
~~~

Раздельные команды, после каждой нужен код 0. Для probe нужен новый уникальный run-* в каталоге native. Для анализа сохранённых отчётов — flight.py с абсолютным каталогом Flight-* и двумя отметками YYYYMMDD-HHMMSS. Для compare.py указать имя Dry-* и две отметки, затем --full и при необходимости --fehu.

Зависимости вне Git — staging Game/Saved/Central/CentralCatalog.dll, materials.csv, R2-1.wms, R2-2.wms, native/build/Release/{authority,regression,ext_writer}.exe, native/pin/tests и native/pin2/tests. Подготовка blob через prepare.py, сборка CMake в tools/central/runtime2. Измерения относятся к этой машине. Сведения о пинах в Game/docs/TERRALAB-CENTRAL-RUNTIME-2/SOURCE-PINS.json. Откат — отдельная копия 6efd7aa0e48fdca033bf0c533ffecbed062adf7a, флаги WMS по умолчанию выключены. Не изменять старые поколения и историю.
