# Условия испытаний

Ветка codex/central-integration-1. Только при наличии свободного эксклюзивного слота, в рабочей копии без чужих процессов и с уникальными путями результатов. Перед сборками и тестами выполнялся tools/ue/snapshot.ps1. Предыдущие каталоги сохранены, подставить новые пути. Первоначальный редакторский прогон 111045 перед возвратом дерева. Повторный 111239.

```powershell
$env:TL_WF2_SUBSTEP='1';powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; powershell -ExecutionPolicy Bypass -File tools/ue/build_ue.ps1 -LockWaitSeconds 0 -Tests 'Game.Terrain.StyleWireNoCollision+Game.Terrain.StyleWireTreeTris+Game.Terrain.StyleWireGrassTris+Game.Terrain.StyleWireBudget+Game.Terrain.StyleWireFallback+Game.Characters.WorldFirstMotion+Game.Characters.VDashScalesWithResonance+Game.Characters.ShiftDashIsConstant+Game.Characters.DashProductionDistance+Game.Characters.WorldSweep'
```

Команда упаковки accd2fca (перед этим редактор собран на b10340cc, последующие изменения игрового кода касались только теста WaterInput).

```powershell
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; $out='C:/Temp/TerraNY-05'; if(Test-Path $out){throw 'occupied'}; $lock=[Threading.Mutex]::new($false,'Global\GameProject_UE_BuildTest'); if(!$lock.WaitOne(0)){exit 10}; try { & 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/RunUAT.bat' BuildCookRun '-project=C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration/Game/Game.uproject' -nop4 -unattended -platform=Win64 -clientconfig=Development -build -skipbuildeditor -cook -map=/Game/SangiusTerra/L_TerraLab -stage -pak -NoDebugInfo ('-stagingdirectory='+$out) *> ($out+'.log'); $rc=$LASTEXITCODE; Get-Content ($out+'.log') -Tail 8; exit $rc } finally {$lock.ReleaseMutex();$lock.Dispose()}
```

Сценарии выполнялись последовательно через pwsh. Перед командой snapshot. Тестовые профили изолированы под каталогами Out. Образец запуска воды и команды для остальных запусков.

```powershell
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; pwsh -NoProfile -File tools/central/packaged.ps1 -Package 'C:/Temp/TerraNY-05/Windows' -Out C:/Temp/TLNY-05aWater -Mode Water -Height 720
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; pwsh -NoProfile -File tools/central/packaged.ps1 -Package 'C:/Temp/TerraNY-05/Windows' -Out C:/Temp/TLNY-05aJournal -Mode Journal -Height 720
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; pwsh -NoProfile -File tools/central/packaged.ps1 -Package 'C:/Temp/TerraNY-05/Windows' -Out C:/Temp/TLNY-05aSupport -Mode Support -Height 720
powershell -ExecutionPolicy Bypass -File tools/ue/snapshot.ps1; if($LASTEXITCODE){exit 2}; pwsh -NoProfile -File tools/central/packaged.ps1 -Package 'C:/Temp/TerraNY-05/Windows' -Out C:/Temp/TLNY-05aKeys -Mode Keys -Height 720
```

Support также запускался с префиксами 05b и 05c. Тест ключей и стенда дополнительно через корневой exe копии. Команды конкретных сеансов, в том числе двух неудачных выходов из CSV и отдельного теста quit, сохранены под C:/Temp/TLNY-*/args.txt. На диагностику сырых CSV распространяется остановка по §6. Не повторять эти два прогона без отдельной причины и нового этапа. Отказавшие запуски не включать в итоговое сравнение.

Откат поставки — запуск первой сборки из соседнего каталога без -TerraSupportLab. Не смешивать UFS и бинарные файлы разных выпусков. Для воспроизведения cook из git требуются также разрешённые локальные неотслеживаемые ассеты HighPoly_Tree_Model и две текстуры T_GrassPlain01_BC и T_GrassPlain01_N в Game/Content/TwinmotionMaterials/Materials/Ground/Nature/Textures. В готовой папке R2 необходимые cooked файлы уже находятся на месте.
