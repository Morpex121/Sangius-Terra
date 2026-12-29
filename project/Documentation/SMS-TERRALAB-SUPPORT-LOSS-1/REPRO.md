# Повторение из центрального worktree

Перед каждой сборкой snapshot.ps1. UE, UAT и D3D12 только при эксклюзивном слоте, свободном mutex и отсутствии сторонних процессов. Новый каталог для каждого результата. Исторический запуск 03 (пути заняты, сменить суффикс при повторении).

```powershell
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; $out='C:/Temp/TerraNY-03'; if(Test-Path $out){throw 'occupied'}; $lock=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest'); if(!$lock.WaitOne(0)){exit 10}; try { & 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/RunUAT.bat' BuildCookRun '-project=C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration/Game/Game.uproject' -nop4 -unattended -platform=Win64 -clientconfig=Development -build -cook -map=/Game/SangiusTerra/L_TerraLab -stage -pak -NoDebugInfo ('-stagingdirectory='+$out) *> ($out+'.log'); $rc=$LASTEXITCODE; Get-Content ($out+'.log') -Tail 8; exit $rc } finally {$lock.ReleaseMutex();$lock.Dispose()}
```

Контроль запуска имеющегося пакета через реальный клиент (после получения нового слота).

```powershell
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1
pwsh -File tools/central/packaged.ps1 -Package 'C:/Users/Hasee/Desktop/projekt/TerraLab-NY-2027-Win64' -Out C:/Temp/TerraNY-keys01 -Mode Keys
```

Для следующего билда поддержаны режимы Support, Journal, Benchmark, Empty, StandBench. Только в новом профиле. Убедиться, что для пустой карты есть /Engine/Maps/Entry. StandBench требует подтверждение равновесия, отдельно проверить длительность присутствия. В текущем билде нет новых тестов Support и Journal. Ручной маршрут WASD, Space два раза, V, двойной Shift, 1 Fehu или 2 Isa затем Q на теле, F5 и F6. F6 восстанавливает только историю. Зональная запись F5 best effort.

Native из Developer Command Prompt VS x64. Каталог C:/Temp/TLSmsNY содержит оригиналы. Воспроизведение в новом каталоге из корня ветки.

```cmd
mkdir C:\Temp\TLSmsRepeat
cl /nologo /EHsc /std:c++20 /fp:strict /O2 tools\central\sms\check.cpp /Fe:C:\Temp\TLSmsRepeat\verify.exe /Fo:C:\Temp\TLSmsRepeat\verify.obj
for %i in (1 2 3) do C:\Temp\TLSmsRepeat\verify.exe >C:\Temp\TLSmsRepeat\raw%i.csv 2>C:\Temp\TLSmsRepeat\audit%i.txt
python -B tools/central/sms/audit.py C:/Temp/TLSmsRepeat Game/Saved/WmsCopperTests/Dry-ef28875a305f4a8ca6183c4338600f47 Game/Saved/WmsCopperTests/Dry-3b0ee9d66d9e406faf04f5478a28cd83
```

Проба RD3 через аналогичный cl для evidence/probe.cpp без определения SMS_LINK (exit 0, запуск 0) и с /DSMS_LINK (exit 2, LNK2019). Не использовать как реализацию решателя.
