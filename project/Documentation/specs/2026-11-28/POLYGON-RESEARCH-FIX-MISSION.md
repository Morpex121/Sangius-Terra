# МИССИЯ QWEN-CODER: research → fix полигона (Sangius Terra)

Дата: 2026-11-28. Заказчик: владелец (у ПК). Цель: **НАКОНЕЦ получить рабочий полигон** —
рендер не чёрный, текстуры на месте, касты работают (рубка/fracture/ignition/гравитация),
трава 3D, земля реагирует на гравитацию, FPS приемлемый.

## ПРОТОКОЛ (строго)
**ФАЗА 1 — ТОЛЬКО RESEARCH, НИКАКИХ ФИКСОВ.** Прочитай ВСЮ документацию + код, выяви ВСЕ
ошибки/корни, выдай отчёт: список ошибок + root cause каждой + приоритетный план фикса.
НЕ правь код в фазе 1. НЕ запускай сборки/правки. Только чтение + анализ + отчёт.
**ФАЗА 2 — фиксы ПООЧЕРЁДНО** после ревью отчёта владельцем/оркестром. Один фикс → сборка →
регрессия → verify → следующий. НЕ чинить всё сразу.

## СИМПТОМЫ (текущая регрессия, playtest владельца 2026-11-28)
- Чёрный экран местами / текстуры пропали.
- Часть объектов не кастовалась (касты не срабатывают).
- Ранее: трава плоская «столбики», земля не реагировала на гравитацию, FPS низкий.
- Последние правки сессии (коммиты 50d449db/45491d48): cast-trace→sphere-sweep(60uu),
  3D-grass меши Advanced_Auto_Material, 24 simulating soil-тела, box-пол видимый MI_GrassPlain01,
  landscape опущен Z=-20. Что-то из этого сломало рендер/касты.

## ДОКУМЕНТАЦИЯ — ПРОЧИТАТЬ ВСЮ (Game/docs/)
1. `CANON.md` — авторитет дизайна (§5 материалы/формула-функция, §6 композиция полей,
   §7 резонанс, §11 мир/сим-LOD/воксели, §13 реализовано, §15 дисциплина сборки, LOG-45/46/47).
2. `AGENTS.md` (корень репо) — железные правила: safe_replace >10КБ, snapshot, unity-blob
   префиксы, один писатель на файл, ANTI-LOOP, build_ue.ps1 RESULT-коды.
3. `SESSION-ROLES.md` — lean-чтение, token-дисциплина, кэш-префикс, отчёт 4 строки.
4. `NEXT.md` / `STATUS.md` / `HUMAN-QUEUE.md` — текущее состояние/решения/долги.
5. `docs/specs/2026-11-24/` + `2026-11-22/` — WORK-PLAN, material-visual-4402, polygon-2km-assets,
   GC-runtime-clustering, CANON-PATCH-LOG41.
6. `MATERIALS-TAXONOMY.md` §21/§22/§26 — континенты/редкость/origin.
7. Журнал сессии `SESSION-2026-11-23b.md` + история landscape/playtest (коммиты 2026-11-27/28).

## КОД — ИНСПЕКТ (Game/Source/Game/)
- `Levels/PolygonGameMode.cpp` — спавн полигона: пол(:691/:709 Indestructible), landscape
  интеграция(Z=-20), grass-ковёр HISM(:259/:845), soil-тела, water-зоны(:927), зоны.
- `Runes/RuneCasterComponent.cpp` — cast-trace(:313 sphere-sweep ECC_Visibility), cut-dispatch(:423),
  PropagateCastAlongPath. Почему касты не hits пропы / не срабатывают.
- `World/LandscapeAuthorHelper.cpp` — ALandscape Import (FGuid() ключи, пустой ImportLayers,
  SizeQuads 2016), Water Height OneMinus-инверсия, RefreshMaterialInstances.
- `Materials/MaterialVisualAuthor.cpp` — MI_ST authoring, MI-оверрайды, RefreshMaterialInstances.
- `Runes/RunePhysicsWorldSubsystem.cpp` — StepWorld sim-LOD tiering, collision.
- `Runes/RunePhysicsComponent.cpp` — fracture triggers, impact hook, cast heat ledger.
- `Materials/MaterialStatePresentationComponent.cpp` — визуал фаз (molten/frozen/fluid).
- Конфиг `Config/DefaultEngine.ini` — Water plugin, GameMode, рендер-настройки.

## ИЗВЕСТНЫЕ НАХОДКИ САГИ (учти, проверь актуальность)
- Landscape auto-material MM_Adv_MM_Landscape_30: Water Height feed OneMinus (знак инвертирован:
  −100000 ВКЛЮЧАЕТ воду). Height Limit-Base гейтит grass по Z. Combination наследует MI-оверрайды.
- «Синий низин» оказался sky-blue сквозь СКРЫТЫЙ box-пол (не water plane). Фикс: пол видимый.
- Grass StyleHex SM_Fol_Grass_Clump = плоские столбики → заменены на 3D Advanced_Auto_Material.
- Reachability: касты RUNECAST hit=Actor_0 (пол) → sphere-sweep(60uu) попытка.
- bAllowCPUAccess гейт FractureGC.cpp:864 (#if !WITH_EDITOR) — в editor-сборке пропущен.
- Game.log Python errors AIModuleToolset/ToolsetRegistry (unreal.ToolsetDefinition/PythonTestRunner)
  — plugin init noise, проверь влияет ли на рендер/касты.

## ЗАДАЧИ RESEARCH (выяви корни)
1. ЧЁРНЫЙ ЭКРАН/ТЕКСТУРЫ: что сломало рендер? (пол/landscape Z-порядок, материал MI, shader compile,
   grass-mesh swap, soil-тела, camera/light). Инспект Game.log LogShaderCompilers/Default Material.
2. КАСТЫ НЕ РАБОТАЮТ: sphere-sweep trace params, collision пропов runtime, reachability, cut-dispatch
   гейты, fracture eligibility. Почему effect=0 / hit=пол.
3. ТРАВА: 3D-меши рендерятся? материал? density/LOD.
4. ЗЕМЛЯ+ГРАВИТАЦИЯ: soil-тела simulating+fracture-eligible? gravity well действует?
5. FPS: density ковра/пропов, O(N²) fire-spread, sim-LOD active, render cull.
6. РЕГРЕССИЯ: какие из последних правок (50d449db/45491d48) сломали что. git diff этих коммитов.

## ОТЧЁТ ФАЗЫ 1 (выдай владельцу/оркестру)
Список ВСЕХ ошибок: каждая = симптом + root cause (файл:строка) + приоритет (P0 блокер рендера/кастов,
P1 gameplay, P2 визуал/FPS) + предлагаемый фикс (конкретно). БЕЗ правок кода. План фиксов поочерёдно.

## ПРАВИЛА ФИКСА (фаза 2, после ревью)
- safe_replace.ps1 по якорям для файлов >10КБ; snapshot.ps1 до/после; unity-blob префиксы helper-имён,
  квалифицировать enum, не открывать namespace на уровне файла.
- build_ue.ps1 (мьютекс, editor закрыт, RESULT=0 успех). Точные имена тестов. НЕ ослаблять assert.
- Регрессия после каждого фикса (fracture/composition/sim-LOD/wind/fluid 10/10). ANTI-LOOP: 2 неудачи→стоп.
- verify PRODUCTION (Game.log/PIE скрин), не только green тесты. НЕ фейковать. Приёмка владелец.