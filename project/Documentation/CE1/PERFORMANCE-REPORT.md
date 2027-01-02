# Производительность CE1

UE 5.8.4, Win64, Intel i5-10200H, 32 ГиБ, RTX 3060 Laptop, D3D12. По 720 кадров при лимите 30 и 1 440 при лимите 60, с фиксированным seed, 1280×720, offscreen. Значения p50, p95, p99 и max вычислены по ближайшему рангу. Полные ряды и флаги лежат в evidence.

|Прогон|Кадр p50 / p95 / p99 / max, мс|GPU p50, мс|RAM max, МиБ|Долг SPH max, мс|Вызов сохранения, мс|
|---|---|---:|---:|---:|---:|
|baseline|33.32 / 34.46 / 34.90 / 89.89|9.05|3455|760.93|82.572|
|baseline-debt|33.33 / 34.45 / 35.18 / 88.76|9.22|3367|84.48|81.314|
|early|33.34 / 34.45 / 35.35 / 92.24|9.37|3430|1821.81|81.303|
|timed|33.34 / 34.52 / 35.25 / 90.78|9.41|3355|760.93|78.540|
|Fixed30|11.11 / 16.48 / 21.97 / 33.78|4.73|1475|47.77|24.248|
|Fixed60|10.71 / 15.49 / 20.23 / 33.27|4.70|1548|84.48|24.284|
|Full-WholeWorld|33.34 / 34.50 / 35.32 / 87.43|9.06|3390|760.93|15.024|
|Full-WinAgain|33.33 / 34.37 / 34.86 / 70.40|8.95|1598|47.77|13.504|
|Full-WinAsync|33.34 / 34.30 / 34.76 / 62.06|9.14|2053|47.77|14.561|
|Full-WinDebt|33.34 / 34.30 / 34.80 / 65.29|9.51|2015|47.77|13.817|
|Full-WinDefault|33.33 / 34.31 / 34.78 / 90.83|9.04|2076|47.77|16.456|
|LivePair|16.89 / 19.12 / 24.07 / 30.83|6.36|1660|51.14|24.917|
|Pair30|11.94 / 18.08 / 22.31 / 35.17|4.68|1449|47.77|26.840|
|Pair60|10.09 / 13.47 / 19.34 / 45.68|4.71|1545|84.48|24.215|
|Real60|16.81 / 19.37 / 23.17 / 57.50|6.37|1677|51.14|25.406|

Четыре отрезка по 180 либо 360 кадров охватывают покой, воду, нагрев и движение камеры с разрезом и сохранением. Одна запись в каждом прогоне. В baseline вызов включал запись. Для async показано время захвата на игровом потоке. Дополнительная сериализация и подтверждение после записи указаны отдельно. poll_ms включает ожидание следующего кадра.

Ранние замеры с дисковым потоком оставили паузу в 81,179 мс. Разбивка на 03d9c6a8 выделила баланс материалов в 65,771 мс. Флаги, состояние нагрузки, тип клиента и фон различаются, поэтому из отдельных прогонов нельзя вывести гарантии FPS или независимость от частоты кадров.

## Подтверждение записи
- early · CE1_CAPTURE async=1 accepted=1 game_ms=81.179
- early · CE1_RECEIPT revision=1 indexed=1
- early · CE1_SAVE published=1 revision=1 bytes=276850 poll_ms=34.348 queue_peak=1 refused=0
- timed · CE1_CAPTURE async=1 accepted=1 game_ms=78.453
- timed · CE1_RECEIPT revision=1 indexed=1
- timed · CE1_SAVE published=1 revision=1 bytes=276803 poll_ms=34.215 queue_peak=1 refused=0
- Fixed30 · CE1_CAPTURE async=1 accepted=1 game_ms=24.124
- Fixed30 · CE1_LEDGER worker_ms=1.380 ok=1
- Fixed30 · CE1_SERIALIZE resume_ms=1.047
- Fixed30 · CE1_RECEIPT revision=1 indexed=1
- Fixed30 · CE1_SAVE published=1 revision=1 bytes=276747 poll_ms=77.833 queue_peak=1 refused=0
- Fixed60 · CE1_CAPTURE async=1 accepted=1 game_ms=24.138
- Fixed60 · CE1_LEDGER worker_ms=1.388 ok=1
- Fixed60 · CE1_SERIALIZE resume_ms=1.050
- Fixed60 · CE1_RECEIPT revision=1 indexed=1
- Fixed60 · CE1_SAVE published=1 revision=1 bytes=276691 poll_ms=80.408 queue_peak=1 refused=0
- Full-WholeWorld · CE1_CAPTURE async=1 accepted=1 game_ms=14.949
- Full-WholeWorld · CE1_LEDGER worker_ms=0.705 ok=1
- Full-WholeWorld · CE1_SERIALIZE resume_ms=0.706
- Full-WholeWorld · CE1_RECEIPT revision=1 indexed=1
- Full-WholeWorld · CE1_SAVE published=1 revision=1 bytes=276850 poll_ms=49.068 queue_peak=1 refused=0
- Full-WinAgain · CE1_CAPTURE async=1 accepted=1 game_ms=13.413
- Full-WinAgain · CE1_LEDGER worker_ms=0.855 ok=1
- Full-WinAgain · CE1_SERIALIZE resume_ms=0.423
- Full-WinAgain · CE1_RECEIPT revision=1 indexed=1
- Full-WinAgain · CE1_SAVE published=1 revision=1 bytes=276900 poll_ms=51.390 queue_peak=1 refused=0
- Full-WinAsync · CE1_CAPTURE async=1 accepted=1 game_ms=14.454
- Full-WinAsync · CE1_LEDGER worker_ms=1.045 ok=1
- Full-WinAsync · CE1_SERIALIZE resume_ms=0.455
- Full-WinAsync · CE1_RECEIPT revision=1 indexed=1
- Full-WinAsync · CE1_SAVE published=1 revision=1 bytes=276947 poll_ms=50.393 queue_peak=1 refused=0
- Full-WinDebt · CE1_CAPTURE async=1 accepted=1 game_ms=13.736
- Full-WinDebt · CE1_LEDGER worker_ms=0.735 ok=1
- Full-WinDebt · CE1_SERIALIZE resume_ms=0.492
- Full-WinDebt · CE1_RECEIPT revision=1 indexed=1
- Full-WinDebt · CE1_SAVE published=1 revision=1 bytes=276947 poll_ms=50.565 queue_peak=1 refused=0
- Full-WinDefault · CE1_CAPTURE async=0 accepted=1 game_ms=16.326
- LivePair · CE1_CAPTURE async=1 accepted=1 game_ms=24.786
- LivePair · CE1_LEDGER worker_ms=2.007 ok=1
- LivePair · CE1_SERIALIZE resume_ms=1.421
- LivePair · CE1_RECEIPT revision=1 indexed=1
- LivePair · CE1_SAVE published=1 revision=1 bytes=276819 poll_ms=53.100 queue_peak=1 refused=0
- Pair30 · CE1_CAPTURE async=1 accepted=1 game_ms=26.694
- Pair30 · CE1_LEDGER worker_ms=1.737 ok=1
- Pair30 · CE1_SERIALIZE resume_ms=1.097
- Pair30 · CE1_RECEIPT revision=1 indexed=1
- Pair30 · CE1_SAVE published=1 revision=1 bytes=276747 poll_ms=110.652 queue_peak=1 refused=0
- Pair60 · CE1_CAPTURE async=1 accepted=1 game_ms=24.072
- Pair60 · CE1_LEDGER worker_ms=1.956 ok=1
- Pair60 · CE1_SERIALIZE resume_ms=0.976
- Pair60 · CE1_RECEIPT revision=1 indexed=1
- Pair60 · CE1_SAVE published=1 revision=1 bytes=276691 poll_ms=82.443 queue_peak=1 refused=0
- Real60 · CE1_CAPTURE async=1 accepted=1 game_ms=25.269
- Real60 · CE1_LEDGER worker_ms=1.796 ok=1
- Real60 · CE1_SERIALIZE resume_ms=1.141
- Real60 · CE1_RECEIPT revision=1 indexed=1
- Real60 · CE1_SAVE published=1 revision=1 bytes=276820 poll_ms=205.769 queue_peak=1 refused=0

## Автономный индекс

Windows, MSVC 14.50, C++20, /O2, один производитель, последовательные восьмизначные ключи. Миллион строк опубликован за 20,238 с. Повторное открытие и проверка сегментов заняли 2,376 с. Пик рабочего набора 18,08 МиБ, пик очереди 32 768 строк при 1 270 возвратах Busy. Логический объём очереди 4 456 448 байт. Один проход слияния, ноль ошибок. Измерение выполнено при параллельной компиляции. C++ сверил семь ключей и их конфликты. Дополнительная проверка ReceiptAudit.py последовательно сравнила все 1 000 000 записей, смещения и контрольные суммы 30 активных сегментов. Сценарий проверяет индекс квитанций. Миллион полных игровых сохранений не запускался.

## Разделение задержек

Столбец окна сохранения даёт максимум wall_ms на кадрах 120–125 фазы 3. Вызов происходит на кадре 120. Разрез выполняется на кадре 30. В исправленном варианте 60 Гц все номера кадров удвоены. Пик в другом месте серии не приписывается сохранению. В каждый прогон входит одна запись. Десятые доли миллисекунды чувствительны к фоновой нагрузке.

|Серия|Окно записи max, мс|Общий пик на фазе / кадре|Размах массы воды, кг|
|---|---:|---|---:|
|baseline|89.888|3 / 121|0|
|baseline-debt|88.495|3 / 33|0|
|early|86.618|3 / 33|0|
|timed|83.111|3 / 33|0|
|Fixed30|31.046|1 / 164|0|
|Fixed60|29.491|2 / 207|0|
|Full-WholeWorld|35.357|3 / 33|0|
|Full-WinAgain|35.032|3 / 105|0|
|Full-WinAsync|35.036|2 / 153|0|
|Full-WinDebt|34.623|0 / 3|0|
|Full-WinDefault|36.740|3 / 89|0|
|LivePair|30.724|0 / 272|0|
|Pair30|35.168|3 / 121|0|
|Pair60|29.400|3 / 295|0|
|Real60|31.837|3 / 167|0|

Масса включает водоём, локальную тепловую массу и частицы. Изменения этого столбца без полного баланса источников и стоков не являются доказательством потери массы.

## Повторное испытание Win64

- save_ms · значения 13.5037 и 14.5611
- wall_ms · значения 70.3998 и 62.0597
- backlog_s · значения 0.04777 и 0.04777

Двух повторов достаточно для сравнения приведённых значений. Устойчивый перцентиль времени сохранения по ним не оценивался.

## Работа поршня на общей шкале времени

В исходном профиле при одинаковом нагреве работа привода различалась максимум на 29.007 Дж. После включения -TerraPairedDrive расхождение на 720 общих отметках 30 и 60 Гц составило 0.000000 Дж по CSV. Энергия нагрева совпала. Проверка не распространяется на произвольное время кадра.

Индекс n на 30 Гц соответствует 2n на 60 Гц. Последние строки записаны с разницей 1/60 секунды. В исходном режиме их значения 74,145567 и 133,019307 Дж не относятся к одной точке. На последней общей отметке получены 74.145567 и 82.789186 Дж. В новом режиме получены 82.789186 и 82.789186 Дж. Разрешение записи энергии в этих файлах составляет 0,000001 Дж. В тесте UE отдельно сравнивались все числовые поля состояния привода на 360 временных границах без округления в CSV.

Максимальная разница массы воды на совпадающих отметках Pair30 и Pair60 составила 0 кг. Разница долга воды достигла 67.3831 мс. Траектории привода и долга проверяются отдельно. Время рендера в режиме фиксированного шага не задаёт длительность физического интервала.
