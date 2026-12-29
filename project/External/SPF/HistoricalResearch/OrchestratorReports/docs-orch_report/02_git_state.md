# 02 — Git-состояние и ключевые конфиги

Задача #002b · 2026-12-06 · ТОЛЬКО ЧТЕНИЕ (git-команды чтения, grep, netstat/tasklist; ничего не правилось, не коммитилось; создан только этот отчёт).
Корень git: `C:\Users\Hasee\Desktop\projekt\Game`. Настоящий UE-проект: `Game\Game.uproject` (корневой `Game.uproject` устарел, см. §3).

## 1. Git-команды

### git log --oneline -40 (полностью, дословно)

```
04a2a92a (HEAD -> master) auto: 2026-12-06 14:53:04
f4419dcb auto: 2026-12-06 14:30:19
fd02f2f7 auto: 2026-12-06 14:27:51
6af051fe auto: 2026-12-06 14:17:50
ec8d1f51 auto: 2026-12-06 13:15:03
dd417278 auto: 2026-12-06 12:47:00
509c95da auto: 2026-12-04 16:17:51
aff333bf auto: 2026-12-04 16:10:18
ea32a75a auto: 2026-12-04 16:03:31
d191caf4 auto: 2026-12-04 14:35:41
729f7254 auto: 2026-12-04 14:29:17
d0bcc8ef auto: 2026-12-04 13:41:19
f1f5729a auto: 2026-12-04 13:36:58
3a769123 auto: 2026-12-04 13:31:08
789aeff7 auto: 2026-12-04 06:57:18
1fbd598a auto: 2026-12-03 19:09:37
1bbf8c3a auto: 2026-12-03 19:08:31
92f38eec auto: 2026-12-03 18:28:40
bdbed86a auto: 2026-12-03 18:21:27
2e092623 auto: 2026-12-03 18:14:15
bc1baaff auto: 2026-12-03 17:27:36
67483054 auto: 2026-12-03 16:10:51
300d7b6b auto: 2026-12-03 15:40:02
2ae8ac5d auto: 2026-12-03 14:08:52
681b7a03 auto: 2026-12-03 13:58:37
4adea096 auto: 2026-12-03 13:53:43
27b8952d auto: 2026-12-03 13:45:14
1a79fbb6 auto: 2026-12-03 13:41:41
ea1cb01e auto: 2026-12-03 13:35:32
1c9f04b2 auto: 2026-12-03 13:31:54
7f1a4382 auto: 2026-12-03 13:28:32
ce7e1c93 auto: 2026-12-03 13:25:15
88d4403a auto: 2026-12-03 13:20:44
fedce122 auto: 2026-12-03 13:19:51
57990701 auto: 2026-12-03 13:19:30
24960c04 auto: 2026-12-03 13:17:29
7f029e42 auto: 2026-12-03 13:01:39
74929373 auto: 2026-12-03 12:50:39
8d9f3a3a auto: 2026-12-03 12:49:58
4b12c0dc auto: 2026-12-03 12:44:27
```

Все 40 — авто-снапшоты `tools/ue/snapshot.ps1` (стиль `auto: <timestamp>`).

### git diff --stat (дословно)

```
Saved/Logs/MonolithCalls.jsonl | 3 +++
1 file changed, 3 insertions(+)
```

### git status --porcelain

60 записей: 1 `M` + 59 `??` (из них 2 — каталоги `.orch/`, `docs/`). Сгруппировано в §2.

## 2. Незакоммиченные файлы: 334 = 333 untracked + 1 modified

Подсчёт: `git ls-files --others --exclude-standard` (раскрывает каталоги). Замер до создания этого отчёта; отчёт добавит +1 untracked в docs/.

| Группа | Файлов | Примеры / состав |
|---|---|---|
| `.orch/` | 275 | runs/ 242, logs/ 11, sessions/ 5, reports-s4/ 4, корневые 13: context.json, S1-REPORT.md, R0-REPORT.md, R2-REPORT.md, S4-REPORT.md, S5-REPORT.md, C1-RESTORE-REPORT.md, tmp_goal.txt, s4-errors.txt |
| `.qwen/tmp/` | 55 | c5_* 14, r3_* 17, s5_* 22, slice3f_edit.ps1, slice3f_gate.ps1 (скрипты/выводы прошлых сессий) |
| `docs/` | 1 | docs/orch_report/01_runs.md |
| `Game/` | 1 | Game/Plugins/Source — мусорный ФАЙЛ 70 Б (не каталог!), содержимое: `.ue_deps - False` / `DccMcpUnreal - True` / `Monolith-v0.24.0-UE5.8 - True` |
| `$null` (корень) | 1 | 0 байт — артефакт ошибочного редиректа |
| `Saved/` (modified) | 1 | Saved/Logs/MonolithCalls.jsonl, +3 строки (единственный изменённый tracked) |

Чисто (незакоммиченных нет): **Autonomix** (213 tracked), **unreal-mcp** (35 tracked — обычные файлы в индексе, НЕ gitlink, вопреки AGENTS.md), **tools/**, **Game/Config/**, **Game/Source/**, **Game/Plugins/**, Game/Content (whitelist LOG-44 в .gitignore).

Gitlink'и (mode 160000) с вложенным .git, но **.gitmodules отсутствует**:
- `omni-unreal-mcp` → 5f91f0365451f65ca31b75f0934b1103e0ad1082
- `UnrealGenAISupport` → 6514568278e4921eba13530a29c332658b615f2b

`git submodule status` → `fatal: no submodule mapping found in .gitmodules for path 'UnrealGenAISupport'`. Содержимое этих каталогов в 333 не входит (git не раскрывает gitlink'и); в status они не светятся, т.к. HEAD вложенных репо совпадает с записанным коммитом.

## 3. Source/, Target.cs, BuildSettingsVersion (пункт 3)

- **Корневой Source/ — ОТСУТСТВУЕТ** (`Test-Path Source` = False). Корневой Config/ — тоже отсутствует.
- Код проекта: `Game/Source` (единственный подкаталог `Game`). Target.cs во всём репо ровно 2 (glob `**/*.Target.cs`):

| Файл | Строка | Дословно |
|---|---|---|
| Game/Source/Game.Target.cs | 8 | `DefaultBuildSettings = BuildSettingsVersion.Latest;` |
| Game/Source/GameEditor.Target.cs | 8 | `DefaultBuildSettings = BuildSettingsVersion.Latest;` |

- **`BuildSettingsVersion.V7` — НЕ НАЙДЕН.** Grep `BuildSettingsVersion` по всем *.cs даёт только 2 строки выше (Latest). IncludeOrderVersion = EngineIncludeOrderVersion.Latest (строка 9 в обоих). Замена Latest→V7 не требуется: сборка зелёная на Latest (подтверждено задачей #003, build-20261206-131504.log RESULT=0).
- Build.cs в Game/Source: `Game/Source/Game/Game.Build.cs` — модуль **Game** (bUseUnity=true; зависимости Chaos, Niagara, Water/WaterAdvanced, GameplayAbilities, GeometryCollectionEngine/FractureEngine и др.).
- **GameTests — фантомный модуль**: объявлен в корневом `Game.uproject` (Modules: Game Runtime + GameTests Editor PostDefault), каталога GameTests на диске нет. Настоящий `Game/Game.uproject` объявляет только **Game**. Сборка использует именно его: `tools/ue/build_ue.ps1:25` `$Project = "C:\Users\Hasee\Desktop\projekt\Game\Game\Game.uproject"`, движок `:22` `C:\Program Files\Epic Games\UE_5.8`.
- Build.cs вне Source/ (всего 31 по репо): Monolith 20 (Game/Plugins/Monolith-v0.24.0-UE5.8), Autonomix 5 (корень, плагин Enabled:false), DccMcpUnreal 1 (+1 копия в python/), omni-unreal-mcp/Source/UnrealMCP 1 (gitlink), UnrealGenAISupport 2 (gitlink). В сборку GameEditor входят Game + Monolith + DccMcpUnreal + движковые плагины.
- **Источник ошибки брифа «Source/ нет, Blueprint-only»**: `.orch/context.json` — детектор оркестратора читает устаревший КОРНЕВОЙ Game.uproject: `"modules":["Game","GameTests"]`, `"has_source":false`, `"has_config":false`, `"is_blueprint_only":true`, `"monolith":false`. Для настоящего Game/Game.uproject всё это неверно.

## 4. bShouldDiscardSubLevelNavData (пункт 4)

**НЕ НАЙДЕНО.** Grep `bShouldDiscardSubLevelNavData` по всему `Game/Config` (6 ini: DefaultEngine, DefaultEditor, DefaultEditorPerProjectUserSettings, DefaultGame, DefaultGameplayTags, DefaultInput) — 0 совпадений. В `Game/Config/DefaultEngine.ini` секции `[/Script/NavigationSystem.RecastNavMesh]` нет вообще. Корневого `Config/DefaultEngine.ini` не существует (каталога Config/ в корне нет). Переопределения в World Settings конкретных карт лежат в бинарных .umap — текстовыми средствами не проверяются (нужен редактор/MCP; редактор сейчас не запущен).

## 5. Порты 8000 / 8010 / 8011 (пункт 5)

| Сервис | Порт | Где задан (файл:строка / факт) |
|---|---|---|
| UI оркестратора (orch.py) | **8000** (фактически слушает) | CLI-аргумент, не конфиг: `C:\Python314\python.exe orch.py ui --host 127.0.0.1 --port 8000 --open` (PID 15492). netstat: `TCP 127.0.0.1:8000 LISTENING 15492`. orch.py вне корня проекта (glob `**/orch.py` — не найден). |
| Официальный UE MCP (ModelContextProtocol, Enabled:true в Game/Game.uproject) | **8000** (дефолт движка) | `C:\Program Files\Epic Games\UE_5.8\Engine\Plugins\Experimental\ModelContextProtocol\Source\ModelContextProtocol\Public\ModelContextProtocol.h:45` `static constexpr uint32 DefaultServerPort = 8000;`; `ModelContextProtocolEngine\Public\ModelContextProtocolSettings.h:38` `uint32 ServerPortNumber = 8000;`, `:42` `bool bAutoStartServer = false;`. Проектные хелперы: `Game/Plugins/DccMcpUnreal/python/dcc_mcp_unreal/official_mcp.py:13` `DEFAULT_OFFICIAL_MCP_URL = "http://127.0.0.1:8000/mcp"`; `.../skills/unreal-official-mcp/scripts/prepare_official_mcp.py:112` `"ServerPortNumber": "8000"` (секция `:21` `/Script/ModelContextProtocolEngine.ModelContextProtocolSettings`). Этой секции в Game/Config/DefaultEngine.ini НЕТ → действуют дефолты движка. |
| Monolith MCP (MCP агентских сессий) | **9316** | `Game/Plugins/Monolith-v0.24.0-UE5.8/Config/MonolithSettings.ini:3` `ServerPort=9316` |
| 8010 / 8011 | **не найдены нигде** | Grep `\b(8010\|8011)\b` по *.py,*.ps1,*.ini,*.json,*.ts,*.js,*.cs,*.cpp,*.h → только 4 ложных совпадения (hex-хеши в SBOM DccMcpUnreal). Числа встречаются лишь в ТЕКСТАХ .orch-отчётов (план брифа «UI 8010 / MCP 8011»), ни в одном конфиге/скрипте не заданы. |

Дополнительно: `tools/` — 0 совпадений по 8000/8010/8011; `unreal-mcp/`, `omni-unreal-mcp/` — 0; `Autonomix/` — 18 ложных (128000 токенов и т.п.); `.qwen/` — 0.

**Вердикт по конфликту:**
- **Сейчас реального конфликта НЕТ**: на 8000 ровно один слушатель — python UI оркестратора. `UnrealEditor.exe` и `LiveCodingConsole.exe` не запущены (tasklist пуст) → официальный UE MCP не слушает; 8010/8011 свободны. Утверждение брифа «оба висят на 8000» не подтверждено: второй сервис не запущен.
- **Потенциальный конфликт ЕСТЬ**: дефолт официального MCP — 8000, а UI оркестратора уже занял 127.0.0.1:8000. Автостарта не будет (движковый `bAutoStartServer = false`, в проектном ini переопределения нет); коллизия возникнет только при явном запуске MCP-сервера (консоль `ModelContextProtocol.StartServer` либо скрипт `prepare_official_mcp.py`, который прописывает ServerPortNumber=8000 + bAutoStartServer=True).
- Разведение (рекомендация, НЕ правка — задача read-only): UI запускать с `--port 8010`, либо официальному MCP задать 8011 (`ModelContextProtocol.StartServer 8011` / `ServerPortNumber=8011` в секции `[/Script/ModelContextProtocolEngine.ModelContextProtocolSettings]` DefaultEngine.ini). Monolith (9316) ни с чем не конфликтует.

## 6. Прочие наблюдения

- Мусорные файлы `$null` (0 Б, корень) и `Game/Plugins/Source` (70 Б) — артефакты ошибочных редиректов прошлых сессий; не код и не ассеты. Не удалены (read-only).
- Корневой `Saved/Logs/MonolithCalls.jsonl` отслеживается git (корневой .gitignore исключает только `Game/Saved/`) — единственный modified-файл, +3 строки лога MCP-вызовов.
- Связка «устаревший корневой Game.uproject + детектор .orch/context.json» — системный источник ложных брифов («нет Source/», «Blueprint-only», фантомный GameTests). Чинить детектор — отдельная задача (вне scope #002b).

## Проверка (verify)

Команда: `powershell -Command "$p='C:\Users\Hasee\Desktop\projekt\Game\docs\orch_report\02_git_state.md'; if (Test-Path $p) { (Get-Item $p).Length } else { 'MISSING' }"`
Результат: `12993` (exit=0) — файл существует, непустой; ответы на пункты 3/4/5 в §3/§4/§5. Замер до вписывания этой строки.
