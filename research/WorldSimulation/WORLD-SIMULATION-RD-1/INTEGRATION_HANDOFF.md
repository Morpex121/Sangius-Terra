# INTEGRATION HANDOFF — WORLD-SIMULATION-RD-1

**Статус пакета:** `OFFLINE_HANDOFF_REVIEW_RECORDED_OWNER_PENDING` (production integration **НЕ** выполнена, **НЕ** разрешена, **НЕ** является production acceptance).
**Owner acceptance:** `PENDING`. **Independent read-only review:** `INDEPENDENT_READ_ONLY_REVIEW_ACCEPT_WITH_NOTES` для замороженного кандидата `1a225ea3bae2335f4f7e0b722c2390ed3c94b049` (`evidence/independent-review.md`, сессия `ses_d5843181bffe7SSxFrrVzTEYsK`); замечания неблокирующие, закрыты docs-only; это ревью-свидетельство, не самоприёмка и не owner acceptance.

## 1. База и коммиты

- Repository: `C:/Users/Hasee/Desktop/projekt/Game`
- Baseline: `master` @ `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
- R&D worktree: `C:/Users/Hasee/Desktop/projekt/Game-WorldSimulation-RD1`
- Branch: `terralab/world-simulation-rd-1`
- Gate A (sources/licenses): `0a6bf9469ac04f49a3440d5d685a1c3ae200cd74`
- Gate B (frozen spec): `9e10031c197cb0784af030167d4c16214d9153af`
- Gate C/D (prototype, tests, evidence, architecture map): `59df0375075059a89ab79d4fc8423ac988c6e2bc`
- Handoff manifest commit: HEAD после коммита `manifest.json` (точный SHA — в финальном сообщении; манифест не может содержать собственный хеш).
- Замороженный кандидат для ревью: `1a225ea3bae2335f4f7e0b722c2390ed3c94b049`; вердикт и reviewed SHA — `evidence/independent-review.md`. Запись вердикта — docs-only коммит после кандидата.

## 2. Изменения и границы scope

Изменён **только** каталог `Game/docs/WORLD-SIMULATION-RD-1/**`:
- `GATE-A.md`, `GATE-B.md`, `GATE-C.md`, `GATE-D.md`, `REPORT.md`, `SOURCE_MAP.md`, `LICENSE_MATRIX.md`
- `SPEC.json`, `ACCEPTANCE_MATRIX.json`, `OPEN_BLOCKERS.json`, `INTEGRATION_HANDOFF.md`, `manifest.json`
- `prototype/worldsim/*.py`, `tests/*.py`, `scripts/run_all`, `scripts/make_manifest.py`, `scripts/verify_manifest.py`
- `evidence/raw/*.json`, `evidence/*.log`, `evidence/gate-a-sources.json`, `evidence/reproducibility-runs.json`, `evidence/independent-review.md`

Не изменялись: `Game/Source`, `Config`, `Content`, `Build.cs`, `Game.uproject`, существующие контракты/гейты, чужие worktree/ветки, `Saved/`. Merge/push не выполнялись. Другие worktree (WMS/WGS/ARS/SAR) только читались.

Проверка scope:

```powershell
git -C C:\Users\Hasee\Desktop\projekt\Game-WorldSimulation-RD1 diff --name-only edf378e7..HEAD
```

## 3. Флаги (все постоянные ограничения)

```json
{
  "production_integration": false,
  "production_acceptance": false,
  "ue_ubt_gpu_run": false,
  "automatic_world_mutation": false,
  "actuator_grant": "NONE_IN_THIS_GATE",
  "automatic_actuator": false,
  "runtime_called": false,
  "wms_contract_ratified": false,
  "wgs_production_generation_enabled": false,
  "SAR_SCHEMA_MATCH": false,
  "ARS_SAR_SCHEMA_MATCH": "NOT_VERIFIED",
  "owner_slot_granted": false,
  "master_merge": false
}
```

## 4. Воспроизведение и проверка

```powershell
cd C:\Users\Hasee\Desktop\projekt\Game-WorldSimulation-RD1\Game\docs\WORLD-SIMULATION-RD-1
python scripts/run_all
python scripts/make_manifest.py
python scripts/verify_manifest.py
```

Ожидаемо:
- `scripts/run_all` → `tests_exit=0`, `benchmark_exit=0`, `exit_code=0`; 33 теста OK; wall ≤180 с (измерено 118.36 и 128.73 с).
- `reproducibility.json` digest = `e09bfd0a61cc95b92ae47831322fcc5abe3869b129f7040335dc90dededfbf41` (совпал в двух прогонах).
- `verify_manifest.py` → `ok: true`, все `git_blob_sha1`/`sha256`/size совпадают, unlisted/missing пусты.
- Окружение: Windows 10 19045, Python 3.14.7, i5-10200H, 31.8 GB RAM; сеть при прогоне не нужна; сторонних пакетов нет.

## 5. Что передаётся интегратору (принципы, не готовый runtime)

1. **Seed+coords как чистая функция** для генерации; порядок обхода чанков не влияет на канонический hash; seed хранится вместе с состоянием (как CDDA `master.gsav::seed`).
2. **Event-sourced журнал** с sha256-цепочкой, snapshot+tail replay, idempotency key без конфликтов, дубликаты no-op, порядок загрузки не влияет на hash, миграция схемы v1→v2 идемпотентна и fail-closed.
3. **Регион + движущийся объект:** пересечение границы ровно один раз; save/load в любой момент продолжает без дубля/потери; выгрузка/загрузка региона не дублирует объект.
4. **Active↔Remote без двойного учёта:** один владелец `sim_time_s`; переключение закрывает интервал; 20 смешанных расписаний: clock error 0, ledger residual 1.6e-16, state error 1.2e-5.
5. **Агенты:** событийный планировщик с абсолютным временем, per-day AP budget, max decisions/frame, явный food ledger; 1.6% вычислительных проверок full tick при N=1600.
6. **Производственная сеть:** явные sources/sinks/processes, per-material ledger, причинная трассировка дефицита к `grain_field` (32400 кг хлеба = 43200 кг зерна, начало 207360 с).
7. **Сравнение моделей:** full tick O(dt)→0 сходится; event-driven точен и дёшев на разреженных изменениях; aggregated coarse дёшев, но требует запаса на ошибку (1 ч: 6.6e-3; 1 сут: 0.158).
8. **Краш-безопасная запись:** temp+fsync+replace+manifest+prev generation+checksum; 30/30 сбоев восстановлены; повреждённый latest без резерва → явный `StoreCorrupt`.
9. **Империи Жизни/Смерти:** агрегированная модель O(провинции), не O(население); 32 seed × 3650 сут: Life 8/22/2, Death 20/10/2 (collapse/stagnant/thrive) — нет жёстко заданного победителя; физическая истина (persons, kg, J) замкнута с residual ≤8.3e-15 и отделена от социальных ESTIMATE.
10. **WMS/WGS/ARS/SAR:** сопоставлены read-only; scoped lifecycle не расширен до общего PASS (см. `GATE-D.md`).

## 6. Чего НЕЛЬЗЯ выводить из этого пакета

- Нельзя считать это UE-интеграцией, production acceptance, разрешением на изменение `Source/Config/Content`, включение stepping/actuator, merge или push.
- Нельзя ссылаться на Python p50/p95 как на UE frame budget; замер на UE/RHI/RTX 3060 не проводился.
- Нельзя считать WMS/WGS/ARS/SAR принятыми глобально: их собственные open blockers и scoped-статусы сохранены (WS-B5).
- Нельзя считать параметры society/economy каноном или данными `materials.csv` (WS-B7/WS-B8).
- Нельзя считать offline детерминизм доказательством C++/UE bitwise parity (WS-B3).

## 7. Порядок будущей интеграции (только после решения владельца)

0. Решение владельца по scope и владельцу мира/часов (WS-B1, B4, B6).
1. Контракт персистентности игрового клока/режима региона (расширение WMS/zone snapshot; fail-closed). НЕ в этом R&D.
2. Уточнение WMS provider scope для региона/событий (их remediation gates B1/C1/D1/D2/E1/F + PROV-1); WMS остаётся durable authority.
3. Отдельный UE-слот: чистый C++ core (по образцу `SimLoadShard`), exact automation names, RHI/GPU perf на RTX 3060 Laptop; кандидат default OFF.
4. Только после этого — интеграция адаптеров и свежее независимое ревью точного SHA; owner acceptance отдельным актом (ревью текущего offline-кандидата уже записано).

## 8. Rollback

Весь пакет — docs-only в `Game/docs/WORLD-SIMULATION-RD-1/`. Откат = удалить/ревертнуть этот каталог; база `edf378e7…` не затронута. Будущие feature flags — default OFF, атомарный revert; WMS durable state никогда не откатывать автоматически поверх более новой ревизии и не воскрешать tombstone.

## 9. Открытые блокеры

Полный список — `OPEN_BLOCKERS.json` (WS-B1…WS-B10): production integration, UE/GPU не запускались, cross-language детерминизм, персистентность клока, открытые WMS/WGS/ARS/SAR блокеры, отсутствие production API, калибровочные параметры society/economy, независимое ревью/owner acceptance, средовая воспроизводимость/симулированные crash points.
