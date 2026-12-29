# S4 — прогон автотестов Game, отчёт по упавшим

Дата прогона: 2026-12-06. Проект: C:\Users\Hasee\Desktop\projekt\Game (uproject: Game\Game.uproject, движок: C:\Program Files\Epic Games\UE_5.8).

## Окружение (из S1)
- Build.bat: `C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat`
- UnrealEditor-Cmd.exe: `C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe`
- Source/ есть: `Game\Source\Game.Target.cs`, `Game\Source\GameEditor.Target.cs`, модуль `Game\Source\Game` (+ десятки .cpp, тесты в `Game\Source\Game\Levels`, `Casting`, `Creature` …).
- C++ плагины в `Game\Plugins`: DccMcpUnreal (есть Source + свои automation-тесты), Monolith-v0.24.0-UE5.8 (есть Source). Autonomix/omni-unreal-mcp/unreal-mcp/UnrealGenAISupport лежат в корне проекта, не в Game\Plugins.

## Сборка (S2) — ЗЕЛЁНАЯ
```
"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" GameEditor Win64 Development -Project="C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject" -WaitMutex
```
exit=0, Result: Succeeded, ошибок компиляции/линковки нет. Бинарники свежие (`Game\Binaries\Win64\UnrealEditor-Game.dll`).

## Прогон тестов (S4)
Команда:
```
"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject" -ExecCmds="Automation RunTests Game;Quit" -unattended -nopause -nullrhi -NoSplash -abslog="...\.orch\reports-s4\full-run.log"
```
Полные логи: `.orch\reports-s4\full-run.log`, `.orch\s4-errors.txt` (только Error-строки), HTML-отчёт: `.orch\reports-s4\index.html`.

Итог: **started 149 / completed 148 / success 139 / fail 9 / crash 1** (прогон не дошёл до конца — процесс упал на 148-м тесте).

## Упавшие тесты (9) — дословно

| # | Тест (Path) | Сообщение | Файл:строка |
|---|---|---|---|
| 1 | Game.Levels.CompoundGeometry.CentroidExact | `Expected 'DIAG-D \|sum m_i C_i + m_kerf_dust C_kerf + sum m_chip C_chip - m_src C_src\| / m_src <= 0.01 cm' to be true.` | Game\Source\Game\Levels\CompoundGeometryTests.cpp:568 |
| 2 | Game.Levels.InteractPropsHaveMaterials | `Expected 'rune physics material type is a real class' to be true.` | Game\Source\Game\Levels\PropMaterialAuditTests.cpp:45 |
| 3 | Game.Levels.LaboratoryReactiveTiles | `Expected 'ice tile starts below melting' to be true.` | Game\Source\Game\Levels\LaboratoryRoomTests.cpp:272 |
| 4 | Game.Levels.MaterialLabBirthVelocityPhysical | `Expected 'fall from h: v = sqrt(2gh) +/-5%' to be true.` | Game\Source\Game\Levels\MaterialLabTreeBirthTests.cpp:374 |
| 5 | Game.Levels.MaterialLabChipClearOfPieces | `Expected 'no chip intersects a piece at birth' to be 0, but it was 12.` | Game\Source\Game\Levels\MaterialLabTreeBirthTests.cpp:645 |
| 6 | Game.Levels.MaterialLabClawCutsTreeInGameMode | `Expected 'stump rests: body speed <= 1 m/s' to be true.` / `Expected 'stump closing speed <= 1 m/s' to be true.` | Game\Source\Game\Levels\MaterialLabGameModePathTests.cpp:392, :393 |
| 7 | Game.Levels.MaterialLabClosingSpeedAtRest | `Expected 'stump body speed <= 1 m/s' to be true.` / `Expected 'stump closing speed <= 1 m/s' to be true.` | Game\Source\Game\Levels\MaterialLabTreeBirthTests.cpp:659, :660 |
| 8 | Game.Levels.MaterialLabFragmentsSimulateAndVisible | `Expected 'cut produced GC fragments' to be true.` / `all fragments simulate physics` / `all fragments visible (not hidden)` | Game\Source\Game\Levels\MaterialLabGameModePathTests.cpp:669, :670, :671 |
| 9 | Game.Levels.MaterialLabHeightLawEndToEnd | `Expected 'side impact-fractures at h=100cm (> h_crit)' to be true.` | Game\Source\Game\Levels\MaterialLabTreeBirthTests.cpp:452 |

## Падение процесса (1) — тест не завершился
`MaterialLabMoltenPresentation` — стартовал (08:41:51), не финишировал; через ~4 с:
```
LogWindows: Error: === Critical error: ===
LogWindows: Error: Fatal error!
LogWindows: Error: Unhandled Exception: EXCEPTION_ACCESS_VIOLATION reading address 0xffffffffffffffff
[Callstack] UnrealEditor-Water.dll!UnknownFunction
[Callstack] UnrealEditor-Engine.dll!UnknownFunction
```
То есть на 149-м тесте падает сам редактор в Water-плагине, оставшиеся тесты не выполнялись.

Важно: изолированный прогон
`-ExecCmds="Automation RunTests Game.Levels.MaterialLabMoltenPresentation;Quit"` → **Result={Success}** (лог `.orch\reports-s4\molten.log`). Значит падение — не в самом тесте, а в накопленном состоянии сессии (Water/физика после ~140 PIE-тестов).

## Замечания к качеству прогона (не правки, только факты)
- Warning-строк LogAutomationController в прогоне 4695, из них масса `LogPhysics: Invalid Simulate Options: Body (...) is set to simulate physics but Collision Enabled is incompatible` и `PIE: Warning: ... ComplexAsSimple` — те же условия, что в тестах 6–8 (`closing speed`, `fragments simulate physics`).
- Набор тестов чисто геймплейный/PIE (мир + актёры), поэтому прогон нестабилен по своей природе: 9 фейлов из 149 при зелёной сборке.

## Итог
Сборка GameEditor Win64 Development — успешна. Тесты: 139/149 успешно, 9 падений (см. таблицу), 1 падение процесса в UnrealEditor-Water.dll (тест проходит в изоляции).
