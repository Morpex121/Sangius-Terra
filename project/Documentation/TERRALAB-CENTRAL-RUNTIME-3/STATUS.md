# Runtime-3 · D1 · SOURCE_PENDING_UE

Кандидат 1443945f7ada69850bc75466b07db61078f1ee0e. Предыдущий проверенный снимок 47b9e8a0. Изменённый C++ пока не собран. Предыдущий слот закончился, новый запрошен. Данные и хеши нативных проверок в native.json. Нативные 20/20, 11/11 и 6/6 относятся к прежнему бинарнику хранилища. Один исторический отложенный случай не засчитывался.

- ThermalPropagationSubsystem::ApplyPair и парный обмен рун проверяют обе стороны до начала переноса. Контактная химия, воспламенение и отток заряда получили дополнительные проверки. Физические формулы не менялись.
- QueueVelocityChange — новый явно вызываемый путь для зарегистрированной меди WMS в автоматизации. Допуск до постановки на таймер, до 64 ожидающих запросов в мире, отмена по GUID. Запись проверяет сессию, идентификатор тела, актора и компонент. Неисполненный запрос блокирует закрытие до явной отмены. После доставки проверяются накопители Chaos и при обычном снимке. Синхронный путь PublishCut сохранён. Неконтролируемый teardown с очередью пишет предупреждение, сохранность очереди при этом не гарантируется.
- Записи мимо этого API остаются возможными. Реестр C:/Temp/TLRuntime3-47b9e8a0/writers.csv — статические кандидаты до правок, не доказательство полного покрытия. Не изменены master и включение WMS. Общий D1, lifecycle, независимое ревью и процессные C1–C6 x2 открыты.

После получения действующего слота выполнить из Game-CentralIntegration по одной команде, проверяя результат каждого этапа.

~~~powershell
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -LockWaitSeconds 0 -Tests "WMS.Runtime3.PairedAdmission+WMS.Runtime3.ReservedImpulse+WMS.Sync.Pending+WMS.Runtime2.ManagedClose+WMS.Runtime2.MovingClose+WMS.Sync.Matrix"
pwsh -NoProfile -File tools/central/runtime2/flight.ps1
pwsh -NoProfile -File tools/central/runtime2/run.ps1 -Native C:/Temp/TLRuntime2-3cd59ad4 -Full
pwsh -NoProfile -File tools/central/runtime2/run.ps1 -Native C:/Temp/TLRuntime2-3cd59ad4 -Full -Fehu
~~~

Матрицу отдельно проверить sync_trace.py в режиме fixed. Порядок приёмки описан в соседнем CENTRAL-CHAOS-STATE-SYNC-1/RUNBOOK.md.
