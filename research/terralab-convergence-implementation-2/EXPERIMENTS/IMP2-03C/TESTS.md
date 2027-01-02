# TESTS — IMP2-03C (ревью A: команды, expected/actual, rc)

Среда: g++ 14.2.0, C++20, `-O2 -ffp-contract=off -fno-fast-math -pthread`, 2 vCPU, 1982 MiB, без UE/GPU/mingw.
База: чистый клон pinned `0c4a83f4` + приложенный cumulative patch 02A (`git apply --check` OK).
SHA256 6/6 исходников совпали с BASELINE 02A.

## Восстановление и сборка
```sh
git clone sandbox/alpha05-mirror /tmp/rev03 && cd /tmp/rev03
git checkout 0c4a83f4f4d2c227c5c6eacb695287c810329f9a
git apply --check REPRO/imp2-02a-cumulative-from-base.patch   # OK
git apply REPRO/imp2-02a-cumulative-from-base.patch
cd project/Source/Game && sha256sum WorldSimNative/WorldSim*   # 6/6 == BASELINE 02A
g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -pthread -I. \
  REPRO/test_imp2_02a.cpp WorldSimNative/WorldSimDedupIndex.cpp \
  WorldSimNative/WorldSimDedupPlatform.cpp WorldSimNative/WorldSimPersistWorker.cpp -o /tmp/revbuild/t3   # rc=0
g++ ... -I SRC REPRO/neg_03c.cpp ... -o /tmp/revbuild/neg03c      # rc=0
g++ ... -I SRC REPRO/neg2_03c.cpp ... -o /tmp/revbuild/neg2       # rc=0
```

## Прогоны
| Лог | Команда | rc | Результат |
|---|---|---|---|
| `LOGS/repro_02a_20k.log` | `t3 20000 /tmp/rev03c_20k` | 0 | **42/42 PASS** (подтверждает приложенный лог 20k) |
| `LOGS/repro_02a_120k.log` | `t3 120000 /tmp/rev03c_120k` | 0 | **42/42 PASS** (перезапуск 120k; queued=11465 refused=108535 — F5) |
| `LOGS/neg_03c.log` | `neg03c` | 1 | 8 PASS / **2 FAIL** (N2, N3 — дефекты A) + N7 наблюдение |
| `LOGS/neg2_03c.log` | `neg2` | 0 | P1 (F1), P2 (F3), P3 (pending preserved) |
| `LOGS/windows_syntax_probe.log` | `-fsyntax-only -D_WIN32` (минимальный shim) | 0 | 3/3 rc=0, **только синтаксис**; cross/runtime NOT_RUN |

## Ключевые строки (expected → actual)
- **N2 (F3)**: expected — один `RetryNow` дренит RetryQueue; actual — `after_one_RetryNow=false retryable_left=8`.
- **N3 (F2)**: expected — `WaitDurable(999999)` = false; actual — `ret=1`.
- **P1 (F1)**: expected — duplicate-only батч завершён, Shutdown ok; actual — `retryable=1`, `shutdown_ok=0
  err=unflushed records remain after shutdown: 1`.
- **N7 (F4)**: expected — rebuild ограничен бюджетом; actual — `delta_kib=48896` на 200k записей.
- **N1 PASS**: `accepted=4 refused_io=6 pending=4`, после Flush повтор `Accepted`.
- **N6 PASS**: `flush_ret=0 ... pending_after=8` — сбой публикации не теряет pending.
- **N4/N5 PASS**: tmp-файлов после Flush нет (`tmp_files=0`, `manifest_tmp=0`).
- **42/42 PASS**: orphan fail-closed, replay accept=0 dup=100, w1/w2/w3/bench/rec.

## Не выполнялось
Windows cross-compile (нет mingw) — NOT_RUN; Windows runtime — NOT_RUN; 1M worker — NOT_RUN; UE/GPU/Chaos — NOT_RUN.
Внешний SHA архива 02A не проверялся (OUTER_MISMATCH зафиксирован координатором; у меня только приложенные bytes).
