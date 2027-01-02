# Проверки движка

## Editor · Win64 Development

|Шаг|Ревизия|Успешно|Не прошли|
|---|---|---:|---|
|baseline-editor|877a84ad77f8|79/79|—|
|interim-editor|stage1 inter|81/81|—|
|integrated-editor|03d9c6a86c14|204/206|Game.Central.CopperProjection, WMS.01C.RaceExternalWriterAndAsync|
|ledger-editor|f011897d0551|226/226|—|
|profile-editor|5d2697c989d0|226/226|—|
|final-editor|0a782ca4716f|227/227|—|

Версия 877a84ad прошла исходную выборку. Промежуточный запуск 81 теста используется только для диагностики, поскольку индекс дорабатывался во время компиляции. В запуске 206 не были переданы TL_CATALOG_DLL_SHA256 и WMS01C_EXT_WRITER. В Verify.ps1 добавлены проверка по эталонным хешам и передача входных данных. Финальная выборка включает все прежние имена. Исторический результат 106/107 здесь не используется.

На графе с 50 000 вершинами и 200 000 повторных запросов проверены маски каналов, предел очереди и отказ при неверном поколении. Время ожидания в операциях не равно задержке в миллисекундах. Результаты для обоих режимов сохранены в evidence/editor.json.

## Клиентские сценарии

|Прогон|Вариант|Сценарий|RTX 3060 D3D12|Результат|
|---|---|---|---|---|
|Fixed30|report0|Game.Central.WholeWorld|True|PASS|
|Fixed60|report0|Game.Central.WholeWorld|True|PASS|
|Full-CE1Controls|report0|Game.Central.CE1Controls|True|PASS|
|Full-Grove|cut-1|Game.Central.Firebreak|True|PASS|
|Full-Grove|cut-2|Game.Central.Firebreak|True|PASS|
|Full-Grove|cut-3|Game.Central.Firebreak|True|PASS|
|Full-Grove|kept-1|Game.Central.Firebreak|True|PASS|
|Full-Grove|kept-2|Game.Central.Firebreak|True|PASS|
|Full-Grove|kept-3|Game.Central.Firebreak|True|PASS|
|Full-Grove|legacy-4|Game.Central.Firebreak|True|PASS|
|Full-Grove|legacy-5|Game.Central.Firebreak|True|PASS|
|Full-Recovery|report1|Game.Central.WholeWorld|True|PASS|
|Full-Recovery|report2|Game.Central.WholeWorld|True|PASS|
|Full-Recovery|report3|Game.Central.WholeWorld|True|PASS|
|Full-Recovery|report4|Game.Central.WholeWorld|True|PASS|
|Full-Recovery|report5|Game.Central.WholeWorld|True|PASS|
|Full-Stand|report0|Game.Central.SupportInput|True|PASS|
|Full-WholeWorld|report0|Game.Central.WholeWorld|True|PASS|
|Full-Win60|report0|Game.Central.WholeWorld|True|FAIL|
|Full-WinAgain|report0|Game.Central.WholeWorld|True|PASS|
|Full-WinAsync|report0|Game.Central.WholeWorld|True|PASS|
|Full-WinControls|report0|Game.Central.CE1Controls|True|PASS|
|Full-WinDebt|report0|Game.Central.WholeWorld|True|PASS|
|Full-WinDefault|report0|Game.Central.WholeWorld|True|PASS|
|Full-WinGrove|report0|Game.Central.GroveKeys|True|PASS|
|Full-WinKeys|report0|Game.Central.WorldKeys|True|PASS|
|Full-WinSupport|report0|Game.Central.SupportInput|True|FAIL|
|Full-WinWater|report0|Game.Central.WaterInput|True|PASS|
|KeysPair|report0|Game.Central.CE1Controls|True|PASS|
|LivePair|report0|Game.Central.WholeWorld|True|PASS|
|Pair30|report0|Game.Central.WholeWorld|True|PASS|
|Pair60|report0|Game.Central.WholeWorld|True|PASS|
|Real60|report0|Game.Central.WholeWorld|True|PASS|
|Restart|report0|Game.Central.CE1Controls|True|PASS|
|ResumePair|report1|Game.Central.WholeWorld|True|PASS|
|ResumePair|report2|Game.Central.WholeWorld|True|PASS|
|ResumePair|report3|Game.Central.WholeWorld|True|PASS|
|ResumePair|report4|Game.Central.WholeWorld|True|PASS|
|ResumePair|report5|Game.Central.WholeWorld|True|PASS|

Хеши сырых логов и отчётов соответствуют локальным файлам. В техническое зеркало вошли ряды измерений, агрегаты, имена тестов и события без локальных идентификаторов. Начальные ошибки плагинов Python ToolsetRegistry в редакторе и предупреждения UE сохраняются в локальных логах. PASS означает прохождение конкретного сценария.

## Воспроизведение в производственном дереве

Из корня проекта в PowerShell. Native указывает на проверенные локальные файлы внешнего процесса WMS. Требуется установленная UE 5.8, VS и тестовый каталог в Game/Saved/Central. Используйте новые каталоги с WorldProbe- в имени.

```powershell
./tools/ce1/Verify.ps1 -Native $Native
./tools/ce1/ReceiptLoad.ps1 -Out "$Scratch/load"
python tools/ce1/ReceiptAudit.py "$Scratch/load/store"
./tools/ce1/ReceiptFault.ps1 -LoadDir "$Scratch/load"
$flags="-TerraAsyncSave -TerraReceiptIndex -TerraSupportWake -TerraFairWake"
./tools/ce1/WorldProbe.ps1 -Out "$Scratch/WorldProbe-Full" -Extra $flags
./tools/ce1/WorldProbe.ps1 -Out "$Scratch/WorldProbe-Keys" -Extra $flags -Test Game.Central.CE1Controls
./tools/ce1/Package.ps1
./tools/ce1/Recovery.ps1 -Out "$Scratch/WorldProbe-Recovery" -Client $Client
./tools/central/firebreak_probe.ps1 -Out "$Scratch/WorldProbe-Grove" -Client $Client
```

## Разбор отдельных запусков

В таблице учтены 39 попыток. Full-CE1Controls и Full-WholeWorld использовали редакторский игровой процесс. Остальные 37 запусков использовали клиент Win64. Привязка программ, исходников и контрольных сумм дана в evidence/package.json и evidence/verification.json. Часть запусков сообщила об отсутствии HTML-шаблона UE. Итоги получены из JSON и логов. Два неуспеха сохранены в таблице.

- Full-WinSupport не загрузил стенд. С добавленным -TerraSupportLab проверка Full-Stand прошла. В двух повторениях наблюдались импульс 88,58894 и потеря 196,2 Дж.
- Full-Win60 при 720 кадрах получил 5000 Дж. Механическая работа была нулевой, запись ревизии 1 подтверждена. После увеличения числа кадров до 1440 пройдены Fixed60 и Real60. Значения работы и проверки массы не ослаблялись.
- Восемь запусков Full-Grove с seed 1337 охватывают вырубку, сохранение, возврат, непрерывную симуляцию и два прежних формата. Состояние на шаге 64 совпало внутри каждой пары. Изменение вырубки изменило распространение огня. Результаты в evidence/grove.json.
- Full-Recovery и ResumePair отдельно прошли пять стадий с исходным и новым приводом. Обрезание второго слота до 64 байт проверяет выбор первой ревизии на копии. Для исходных слотов проверяется открытие второй ревизии.
- Pair30 и Pair60 сопоставлены автоматически. LivePair и Real60 ограничивают частоту вывода без фиксации времени. Их результаты не являются эталоном при равных входных данных.
- Длительная 30-минутная игра оставлена владельцу, статус NOT_RUN.

Для воспроизведения укажите путь к Game-CE1-Paired.exe как $Client. Выполните в PowerShell в полном проекте.

```powershell
$flags="-TerraAsyncSave -TerraReceiptIndex -TerraSupportWake -TerraFairWake -TerraDebtBudget -TerraPairedDrive"
foreach($rate in 30,60){
 ./tools/ce1/WorldProbe.ps1 -Program $Client -Out "$Scratch/WorldProbe-Pair$rate" -FPS $rate -Extra "$flags -UseFixedTimeStep -fps=$rate"
}
python tools/ce1/DriveCompare.py "$Scratch/WorldProbe-Pair30/isolated/Saved/TerraProfile.csv" "$Scratch/WorldProbe-Pair60/isolated/Saved/TerraProfile.csv"
./tools/ce1/Recovery.ps1 -Out "$Scratch/WorldProbe-ResumePair" -Client $Client -PairedDrive
```

Контрольный отрицательный пример доступен без UE. Для Fixed30.csv и Fixed60.csv инструмент должен вернуть 1. Для Pair30.csv и Pair60.csv ожидается 0.
