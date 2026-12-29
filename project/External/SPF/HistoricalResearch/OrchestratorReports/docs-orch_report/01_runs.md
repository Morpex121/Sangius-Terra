# 01 — Инвентаризация запусков оркестратора (.orch/runs)

Дата инвентаризации: 2026-12-06. Только чтение; правок проекта не вносилось.
Источник: `.orch/runs/*` (final.json, trace.jsonl, events.jsonl, run.log, reports/, checkpoints/, ledger.jsonl).
Время: mtime каталога — локальное (UTC+5); `finished_at` в final.json — UTC (Z).

**Найдено run-каталогов: 20** (все в `C:/Users/Hasee/Desktop/projekt/Game/.orch/runs/`).
Файлов plan*.json / state*.json нет нигде в .orch — планы лежат в trace.jsonl (kind=plan) и final.json.

## Сводная таблица (хронологически по mtime)

| # | id | mtime (лок.) | статус final | шаги (ok/failed/pending/прочее) | $ |
|---|----|--------------|--------------|----------------------------------|---|
| 1 | 83ce1ac4263b | 12-05 14:58:58 | provider_error | план пуст (TLS-ошибка до плана) | 0 |
| 2 | 24efde3c0d29 | 12-05 15:00:50 | provider_error | план пуст (TLS-ошибка до плана) | 0 |
| 3 | 07ee70d4928f | 12-05 15:09:26 | crashed | S1=running, S2–S5=pending | 0.3307 |
| 4 | 3795b950aea3 | 12-05 15:21:37 | ok (лимит витков) | s1=ok, s2/s3=pending | 0.1131 |
| 5 | 5967afd72554 | 12-05 15:28:17 | ok (лимит витков) | r0/s2/s3/v все pending | 0.0840 |
| 6 | b332c6213765 | 12-05 16:12:51 | crashed | r0=running, s2/s3/v=pending | 0.1646 |
| 7 | 6cbaed13747c | 12-05 16:17:41 | crashed | st=running (отчёт blocked), r0/s2/s3/v=pending | 0.0730 |
| 8 | f59bbab42b56 | 12-05 17:17:08 | ok (остановлен человеком) | план пуст | 0.3087 |
| 9 | 163af412fe8b | 12-05 17:20:32 | crashed | s1=running, s2–s5=pending | 0.0882 |
| 10 | bae28b6fb864 | 12-05 17:39:20 | crashed | план пуст (краш до плана) | 0.3087 |
| 11 | 6ae5fe64219b | 12-05 17:51:59 | ok (остановлен человеком) | S1–S5 все pending | 0.0809 |
| 12 | 0d7a9a0efa8b | 12-05 20:46:53 | ok (остановлен человеком) | S1=failed, S2–S5=pending | 0.1554 |
| 13 | 8dd369cdf89a | 12-05 21:31:37 | provider_error (400) | R1=ok, R2–R6=pending | 0.0917 |
| 14 | 3605e7eda747 | 12-05 22:07:51 | partial | R0=failed, R2–R6=pending | 0.1299 |
| 15 | b21b79524369 | 12-06 00:23:05 | partial | S1=failed, S2=failed, S3–S5=pending | 0.1012 |
| 16 | 5f271076a389 | 12-06 00:35:38 | partial | A=ok, B/C=pending | 0.0805 |
| 17 | fd4e53ca37ad | 12-06 13:43:18 | partial | C1–C4=ok, C5=failed | 0.1655 |
| 18 | da71f70ad759 | 12-06 14:53:40 | ok | S1–S5 все ok | 0.1511 |
| 19 | cf806d0f8078 | 12-06 18:07:19 | нет final.json | R0/R1b/R2=ok (отчёты), R3=в работе, остановлен | 0.2939 (ledger) |
| 20 | 94c357fa85e9 | 12-06 18:23:26 | нет final.json | A1=blocked→повтор 001b в работе, A2–A5=pending | 0.1633 (ledger) |

## По каждому запуску

### 1. 83ce1ac4263b — provider_error, $0
Цель: «довести игру до конца генератора (GEN-1..3), фазами». План не создан (plan: EMPTY), отчётов нет.
Ошибка (final.json, дословно): «Сертификат сервера не проходит проверку (просрочен, самоподписанный или подменён). Если это твой прокси — включи у провайдера „не проверять сертификат“…». TLS-сбой до первого шага.

### 2. 24efde3c0d29 — provider_error, $0
Та же цель и та же TLS-ошибка сертификата, план пуст, отчётов нет. Повтор через 2 минуты после 83ce1ac4263b.

### 3. 07ee70d4928f — crashed
Цель: ФАЗА 1 (остаток воды). План S1–S5: S1[hard] разведка по диску=running; S2[hard] прогон EnvironmentParity, S3[code] мина 4 (293.15f→константа), S4[code] мина 6 (легаси-тесты), S5[bulk] доки — все pending.
Ошибка: `UnicodeEncodeError: 'charmap' codec can't encode characters in position 157-162: character maps to <undefined>` — краш оркестратора на кодировке консоли, не кода проекта. Отчётов нет (reports пуст), checkpoints/001.json есть.

### 4. 3795b950aea3 — ok (лимит витков бригадира)
Цель: «Пусть qwen использует уже заданную модель». s1[code]=ok — найдено, где задаётся/перезаписывается модель Qwen (hard/ACP); s2/s3=pending. Отчёты 001 (partial→ok), 002. Итог: «Бригадир исчерпал лимит витков… выполнено 1 из 3».

### 5. 5967afd72554 — ok (лимит витков)
Цель: «Запускай дальше, идем до победы…». План r0[hard]/s2/s3/v — все pending, ни один шаг не делегирован (reports пуст). Итог: «Бригадир исчерпал лимит витков… выполнено 0 из 4».

### 6. b332c6213765 — crashed
Цель: «Продолжаем». r0[hard] разведка=running; s2/s3/v=pending. Отчётов нет.
Ошибка: тот же `UnicodeEncodeError: 'charmap' codec can't encode characters in position 157-162`.

### 7. 6cbaed13747c — crashed
Цель: «Так, ты 15 минут что-то делал, что-то сделано?». st[code] сверка состояния=running; отчёт 001=blocked: «остановлено человеком на середине задачи». r0/s2/s3/v=pending.
Ошибка финала: тот же `UnicodeEncodeError: 'charmap'… position 157-162`.

### 8. f59bbab42b56 — ok (остановлен человеком)
Цель: полный бриф оркестратора («Ты — планировщик и оркестратор…»). План пуст, отчётов нет. Итог: «Остановлено человеком. Сделано то, что успели». $0.3087 потрачено на мозг/бригадира.

### 9. 163af412fe8b — crashed
Цель: «Дай им шаги, ты же супер крут». s1[hard] разбор git/Target.cs=running; s2–s5 (V7, порты 8010/8011, navmesh, FJsonObject)=pending. Отчётов нет.
Ошибка: тот же `UnicodeEncodeError: 'charmap'… position 157-162`.

### 10. bae28b6fb864 — crashed
Цель: полный бриф оркестратора; в final.json сохранён дословный текст исходного поручения владельца (ФАЗА 1, остаток воды). План не создан (краш до плана), отчётов нет.
Ошибка: `ConnectionResetError: [WinError 10054] Удаленный хост принудительно разорвал существующее подключение`.

### 11. 6ae5fe64219b — ok (остановлен человеком)
Цель: «Ну дружище, ну поехали». План S1–S5 (аудит, порты, navmesh, FJsonObject, сборка) — все pending, делегаций не было (reports пуст).

### 12. 0d7a9a0efa8b — ok (остановлен человеком, stop.flag)
Цель: «Поехали дружище». План S1–S5 (брифовый: Target.cs/FJsonObject/порты/navmesh).
- S1[hard]=failed. Отчёт 001: «ACP-сессия оборвалась: session/prompt: Internal error», модель `Qwen Coder·qwen-4-max`, $0. Детали (из отчётов b21b79524369 и C1-RESTORE): `data: { details: 'model is not allowed for this credential' }` — выдуманное имя модели qwen-4-max не разрешено креденшелу.
- S2[code]/S3[bulk]/S4[code]/S5[hard]=pending, не выполнялись.

### 13. 8dd369cdf89a — provider_error (ПОДТВЕРЖДЁН, см. раздел ниже)
Цель: «Попробуй продолжить». План R1–R6. R1[code]=ok (отчёт 001, verify `git status --porcelain=v1` exit=0): разведка без правок, восстановлено состояние дерева и следы SLICE-3-F. R2[code]/R3[code]/R4[bulk]/R5[code]/R6[hard]=pending.
Ошибка 400 invalid_request — дословно в разделе «Подтверждение 8dd369cdf89a».

### 14. 3605e7eda747 — partial
Цель: «Повторяй». План R0,R2–R6 (R1 пропущен намеренно — уже закрыт в 8dd369cdf89a).
- R0[bulk]=failed: отчёт 001=partial (каталог 8dd369cdf89a прочитан и выписан дословно), но verify шага не прошла: «[001] проверка ❌ … → exit=1» (events.jsonl:49). Профиль bulk = mistralai/mistral-large-4.
- R2–R6=pending. Итог (final.json summary): «Бригадир не смог вести работу (модель не вызывает инструменты)… выполнено 0 из 6».

### 15. b21b79524369 — partial (ПОДТВЕРЖДЕНИЕ «S1 и S2 упали, остальное не выполнялось»)
Цель: «Погнали». План S1–S5.
- S1[hard]=failed, ДВЕ попытки (отчёты 001, 002): «ACP-сессия оборвалась: session/prompt: Internal error», модель `Qwen Coder·qwen-4-max`, $0; детали: `data: { details: 'model is not allowed for this credential' }`.
- S2[code]=failed: попытка 003=blocked «остановлено человеком на середине задачи» (stop.flag, 25 шагов, правок нет); попытка 003b[hard]=failed — та же ACP-ошибка.
- S3[code]/S4[code]/S5[hard]=pending — не выполнялись. verify ни у одного шага не запускалась (verify: null во всех отчётах).

### 16. 5f271076a389 — partial
Цель: «Давай заново этот шаг». План A/B/C.
- A[hard]=ok: впервые hard-профиль отработал (params.json: `use_model=false`, агент взял свою модель; отчёт 001 ok, stopReason=end_turn). Восстановлены цель и причина провалов S1/S2 (тулинг, не код).
- B[hard]/C[code]=pending; запуск остановлен (stop.flag 00:34:22).

### 17. fd4e53ca37ad — partial
Цель: «Продолжаем)». План C1–C5 (повтор S1–S5 по восстановленному ТЗ).
- C1[hard]=ok — восстановление цели/ТЗ (.orch/C1-RESTORE-REPORT.md).
- C2[hard]=ok — повтор S1 (.orch/S1-REPORT.md).
- C3[code]=ok — повтор S2.
- C4[code]=ok — S3+S4: мина 4 (4 хардкода 293.15f → WaterSph::WaterRefTemperatureK), EnvironmentParity 1/1; коммит dd417278. ФАЗА 1 по воде закрыта.
- C5[hard]=failed: отчёт 005=partial — «ACP-агент оборвался на полуслове, но работу не потерял: изменено файлов 60…». Полная регрессия не завершена (Levels-батч крашится, ~38 notRun; разбор в .orch/R0-REPORT.md следующего запуска).

### 18. da71f70ad759 — ok (единственный полностью зелёный запуск)
Цель: «Посмотри чо как и продолжи с того места где остановился, уже были сборки ue». План S1–S5 — ВСЕ ok:
S1 разведка (цель владельца восстановлена, фаза 1 закрыта на диске); S2 сборка GameEditor Result: Succeeded (up-to-date честно); S3 проверка «ошибок сборки» — чеклист брифа не соответствует реальным дефектам, правок не потребовалось; S4 автотесты: 149 стартовало, 139 Success, 9 Fail (known-red древесный набор + кандидаты); S5 known-red baseline подтверждён. Отчёты 001–005.

### 19. cf806d0f8078 — нет final.json (остановлен, stop.flag 18:21:41)
Цель: разведка R0 + догон регрессии. План из trace.jsonl: R0[hard], R1b[code], R2[hard], R3[code].
- R0=ok (отчёт 001; итог .orch/R0-REPORT.md): полная регрессия C5 оборвана, Levels-батч крашится на MaterialLabMoltenPresentation, ~38 notRun, 2 кандидата новых красных.
- R1b=ok (отчёт 002): GameEditor собирается без ошибок; причина прошлых «падений сборки» — висящий UnrealEditor-Cmd.exe (PID 15752), не код.
- R2=ok (отчёт 003, hard/Qwen Coder): правки тестов Levels (коммиты 6af051fe, fd02f2f7, f4419dcb — PlayRoomTests/PolygonZoneTests/PropMaterialAuditTests).
- R3=в работе (задача 004, code): батчи автотестов r3_* (последняя активность run.log 15:09:58, write_file .qwen/tmp/r3_run.ps1); отчёта 004 нет, финал не записан. Ledger: $0.2939.

### 20. 94c357fa85e9 — нет final.json (ТЕКУЩИЙ запуск, породил эту задачу)
Старт 12-06 18:22:16 лок. (13:22:46Z). План из trace.jsonl: A1–A5 (инвентаризация → 01_runs.md, git → 02_git_state.md, логи сборок → 03_builds.md, контрольная сборка → 04_build_now.md, итог REPORT.md).
- A1: попытка 001=blocked (отчёт 001: «модель трижды ответила текстом и не вызвала ни одного инструмента», 54 шага, $0.0734, code·claude-haiku-5-5, 13:32:39Z); повтор 001b — данная задача, в работе.
- A2–A5=pending. Ledger на момент инвентаризации: $0.1633.

## Подтверждение 8dd369cdf89a (задача #001b, п.3)

**R1 закрыт — ПОДТВЕРЖДЕНО.** `.orch/runs/8dd369cdf89a/final.json`: план R1 `status: "ok"`; отчёт `reports/001.md` «# Отчёт 001 — ok», verify `git status --porcelain=v1` → exit=0. Суть R1: разведка без правок — дерево (1 изменённый + 3 untracked), Source/ есть в подкаталоге Game/, следы прерванной работы = SLICE-3-F (уже закоммичен 2026-12-01).

**Ошибка 400 invalid_request — ПОДТВЕРЖДЕНА.** final.json, поле `error`, дословно:

> Провайдер отверг запрос (400). Обычно это неверное имя модели или лишнее поле. Ответ: {"error":{"message":"Некорректный запрос: проверьте параметры и формат запроса. Подробнее: https://plusvibeapi.ru/docs/errors-limits#err-invalid-request","type":"invalid_request_error","code":"invalid_request","param":null,"request_id":"be276b4a-d928-4d13-b8c3-82adaf999adf"}}

`status: "provider_error"`, finished_at 2026-12-05T16:31:37Z. Это ошибка формата запроса/имени модели у провайдера plusvibeapi.ru, не сеть. R2–R6 остались pending.

## Проверка утверждений брифа

- «8dd369cdf89a закрыл R1 и оборвался 400 invalid_request» — **подтверждено** (выше).
- «Планы R0..R6»: R1–R6 в 8dd369cdf89a; R0+R2–R6 в 3605e7eda747 (R0 failed, остальные pending); R0/R1b/R2/R3 в cf806d0f8078 (R0/R1b/R2 ok, R3 не завершён).
- «S1 и S2 упали, остальное не выполнялось» — **подтверждено для двух запусков**: 0d7a9a0efa8b (S1 failed, S2–S5 pending) и b21b79524369 (S1 failed ×2, S2 failed ×2, S3–S5 pending). Причина обоих — инфраструктурная: ACP `model is not allowed for this credential` (выдуманное имя qwen-4-max), не код. **Неверно глобально**: позже fd4e53ca37ad закрыл C1–C4 (повторы S1–S4, фаза 1 воды, коммит dd417278), а da71f70ad759 закрыл S1–S5 полностью.
- Дополнительно: 4 запуска (07ee70d4928f, b332c6213765, 6cbaed13747c, 163af412fe8b) крашнулись с одинаковой `UnicodeEncodeError 'charmap' position 157-162` — баг кодировки консоли оркестратора; 2 (83ce1ac4263b, 24efde3c0d29) не стартовали из-за TLS-сертификата; bae28b6fb864 — ConnectionReset 10054.

## Итог для верификации

- Run-каталогов найдено: **20**, все перечислены выше (таблица + разделы 1–20).
- Путь отчёта: `C:/Users/Hasee/Desktop/projekt/Game/docs/orch_report/01_runs.md`.
- Провал 8dd369cdf89a (400 invalid_request) и закрытие его шага R1: **подтверждены** по final.json и reports/001.md.
- «Нет данных»: собственные ТЗ шагов R2–R6 запуска 8dd369cdf89a (только заголовки); финальные статусы cf806d0f8078 и 94c357fa85e9 (final.json отсутствует); отчёты шагов, не дошедших до делегации (reports пуст у 8 запусков).
