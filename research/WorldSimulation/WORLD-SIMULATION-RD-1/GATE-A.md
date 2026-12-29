# GATE A — первичные источники, лицензии, baseline

Дата доступа ко всем URL: **2026-12-24**.
Статус Gate A: **PASS (offline evidence)**. Это не production acceptance и не UE-проверка.

Обозначения:
- **SOURCE_VERIFIED** — проверено по исходному коду/тексту первичного источника с точным пин-коммитом и строками.
- **DOCUMENTED** — официальная документация/страница разработчика; внутренняя реализация не проверяема.
- **OBSERVED** — наблюдение сообщества/вторичного источника; не принимается за факт реализации.
- **HYPOTHESIS** — инженерная гипотеза для эксперимента.
- **UNKNOWN** — данных нет; закрытый код не реконструируется.

## Baseline проекта (SOURCE_VERIFIED, локальный git)

- Репозиторий: `C:/Users/Hasee/Desktop/projekt/Game`.
- Baseline SHA: `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (`master`, 2026-12-24).
- Рабочее дерево baseline грязное чужими изменениями (`Saved/Logs/MonolithCalls.jsonl`, untracked `.orch/`, `.qwen/tmp/`, `docs/`); они **не тронуты**.
- R&D worktree: `C:/Users/Hasee/Desktop/projekt/Game-WorldSimulation-RD1`, ветка `terralab/world-simulation-rd-1`, создана от `edf378e7`.
- Машина: Windows 10 (10.0.19045), Intel Core i5-10200H (4 ядра / 8 потоков), 31.8 GB RAM; Python 3.14.7; git 2.55.0.
- UE/UBT/GPU/Monolith **не запускались**; lease не запрашивался. Все измерения — офлайн CPU Python.
- В production-зоны (`Game/Source`, `Config`, `Content`, `Build.cs`, `.uproject`) изменений нет; все артефакты — в `Game/docs/WORLD-SIMULATION-RD-1/`.

## Первичные источники

| ID | Класс | Источник | Пин / доступ | Что подтверждено |
|---|---|---|---|---|
| S-01 | SOURCE_VERIFIED | Cataclysm-DDA `LICENSE.txt`, `README.md` | `CleverRaven/Cataclysm-DDA` @ `39571268b92b8e63777a2b2986ad86e83eb0ff15`; URL `https://raw.githubusercontent.com/CleverRaven/Cataclysm-DDA/39571268b92b8e63777a2b2986ad86e83eb0ff15/LICENSE.txt` | Код и контент под **CC BY-SA 3.0** (`LICENSE.txt:1`); отдельные шрифты/компоненты под OFL/GPL/Apache — собственные уведомления. GitHub API SPDX: `NOASSERTION` (`other`). |
| S-02 | SOURCE_VERIFIED | CDDA seed и детерминизм генерации | тот же commit; `src/savegame.cpp:1862`, `src/overmap.cpp:2048,2076,2090,2137,3584`, `src/rng.cpp:200-218` | `seed` сериализуется в master save; слои шума overmap получают `g->get_seed()`; есть явный `rng_set_engine_seed(unsigned)`; первый seed по умолчанию — high-resolution clock. Значит, детерминизм достигается сохранением seed и передачей его в генераторы, а не глобальным порядком вызовов. |
| S-03 | SOURCE_VERIFIED | CDDA потоковая загрузка/выгрузка регионов | `src/overmapbuffer.cpp:101-125,247-252`; `src/mapbuffer.cpp:68-82,178-231,282+` | `overmapbuffer::get(p)` лениво создаёт/загружает overmap и вызывает `populate()`; `overmapbuffer::save()` сохраняет все; `mapbuffer::clear_outside_reality_bubble()` удаляет submaps вне bubble; `mapbuffer::save(delete_after_save)` сохраняет quad и удаляет submaps вне reality bubble; полностью uniform quad **не пишется на диск** («will be regenerated faster than re-read»). |
| S-04 | SOURCE_VERIFIED | CDDA событийная очередь и персистентность | `src/timed_event.cpp:399-410,412-447`; `src/savegame.cpp:84,1654-1655,1855-1856,1916` | `timed_event_manager::process()` обходит список событий, применяет `when <= calendar::turn`, удаляет применённые; события сериализуются в master save (`timed_events`). |
| S-05 | SOURCE_VERIFIED | CDDA стабильные ID и миграции схемы | `src/savegame.cpp:84,1642-1645,1849-1850,413,494,599-600` | `next_npc_id`, `next_item_uid` и mission id счётчики сериализуются в master save; `savegame_version = 40`, при загрузке выполняются legacy-миграции (`load_legacy_monstergroups`, `migrate_oter_ids`, `oter_id_migrations`). |
| S-06 | SOURCE_VERIFIED | CDDA бюджет обновления NPC | `src/npc.cpp:3557,3700-3705,3694+` | Обновления NPC привязаны к интервалам `calendar::once_every(10_seconds / 1_minutes / 1_hours)`, а не к каждому кадру/ходу. |
| S-07 | SOURCE_VERIFIED | CDDA производство/базы/требования | `src/faction_camp.cpp:325,1142,1809,4642-4663`; `src/requirements.cpp:952+` | Миссии базы имеют `companion_mission_time_ret = calendar::turn + total_time`, готовность проверяется сравнением с `calendar::turn`; `recipe_batch_max` ограничивает batch инвентарём и food supply; `can_make_with_inventory` проверяет рецепт против инвентаря. |
| S-08 | DOCUMENTED | Dwarf Fortress (Bay 12 Games) | `https://www.bay12games.com/dwarves/features.html`; `https://www.bay12games.com/dwarves/` (v53.18, 2026-12-17) | Официально: «randomly generated, persistent world», «centuries of detailed history», «world persists … recording historical events and tracking changes», retire/unretire. Devlog `dev_now.html` (01/20/2010) упоминает «weird invisible sites to store the changes permanently». Внутренний код закрыт → **UNKNOWN**. |
| S-09 | DOCUMENTED / UNKNOWN | Rain World (official site) | `https://rainworldgame.com/` (official, ©Joar Jakobsson) | Официально: «dynamic, ever-changing ecosystem of predators and prey», «over 1600 rooms», «creatures … responsive to their surroundings». Ссылка официального devlog — TIGSource topic 25183 (HTTP 403 при автоматическом доступе 2026-12-24). Внутренние механизмы regional loading / off-screen simulation не задокументированы → **UNKNOWN**, не реконструируются. |
| S-10 | DOCUMENTED | Caves of Qud (official site/roadmap/wiki) | `https://cavesofqud.com/`, `https://cavesofqud.com/roadmap/`, `https://wiki.cavesofqud.com/wiki/Sultan` (oldid 78882, 2022-06-23) | Официально: generated histories пяти султанов, historic sites, cults, procedurally generated villages (faction/history/relationship with local resources), world seeds, faction/reputation, biome noise; «every monster and NPC is as fully simulated as the player» — маркетинговое описание, не архитектурная гарантия. Внутренняя реализация → **UNKNOWN**. |
| S-11 | DOCUMENTED / UNKNOWN | Kenshi (official site / Steam) | `https://www.lofigames.com/about-kenshi/`, `https://www.lofigames.com/`, Steam app 233860 | Официально: seamless 870 km² world, «the world will never stop moving», no level-scaling, dynamic factions/war/trade/base building; «world will never stop moving» — документированное поведение, детали off-screen симуляции не опубликованы → **UNKNOWN**. |

## Принципы, извлечённые из источников (для Gate B/C)

1. **Seed как часть сохраняемого состояния.** CDDA хранит `seed` в master save и передаёт его в генераторы; детерминизм проверяется хэшем состояния, а не надеждой на порядок вызовов (S-02).
2. **Персистентность дельт + ленивая регенерация uniform.** CDDA не пишет на диск uniform-quad, если он воспроизводим; пишутся только изменённые/неоднородные данные; reality bubble определяет активную память (S-03).
3. **Событийная очередь как первоклассный слой.** `timed_event` применяются по `when <= turn` и сериализуются; состояние времени и очереди переживает save/load (S-04).
4. **Явные счётчики идентификаторов и версии/миграции.** `next_*_id`, `savegame_version`, legacy-миграции — стабильные ID и схема требуют явной версии и процедуры миграции (S-05).
5. **Бюджет обновления агентов.** NPC в CDDA обновляются по интервалам/событиям, а не каждый кадр (S-06).
6. **Производство = рецепт + требования + календарь + food supply.** Завершение миссий/рецептов привязано к `calendar::turn`, batch ограничен инвентарём/продовольствием (S-07).
7. **История/мир как долгоживущий документ.** DF/Qud/Kenshi документируют persistent history, generated factions/sites, «мир не останавливается»; это требования к модели, но не доказательство внутренней архитектуры (S-08..S-11).

## Ограничения Gate A

- Для Dwarf Fortress, Rain World, Caves of Qud, Kenshi исходный код закрыт; использованы только официальные страницы/документы. Community wiki — только как **OBSERVED** и не основное доказательство.
- Лицензии: только Cataclysm-DDA имеет проверенный исходный код; его код/данные **не копировались** (принципы переписаны независимо, см. `LICENSE_MATRIX.md`).
- Внешние веб-страницы могли измениться после даты доступа; зафиксированные пин-коммиты и SHA-256 ответов — в `evidence/gate-a-sources.json`.
