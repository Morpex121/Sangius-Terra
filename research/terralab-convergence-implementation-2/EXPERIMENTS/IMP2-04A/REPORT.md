# REPORT — TERRALAB-CONVERGENCE-IMPLEMENTATION-2 / IMP2-04A (агент A, durability/journal receipt)

**Статус: FIXES IMPLEMENTED + TESTED (standalone C++20), 03C findings закрыты частично: 4 FIXED, 4 PARTIAL/OPEN.
UE/GPU/Chaos/Windows runtime — NOT_RUN. Push — НЕ выполнялся (см. §5).**

Ветка: `terralab/convergence-impl-2-persistence`
- pinned base: `0c4a83f4f4d2c227c5c6eacb695287c810329f9a`
- prior commit (02A): `4ab647e0dd83a0fea478cbe99e8b6bf56cbfad00`
- **new final commit (04A): `1a7e519d9c0775d61d80e794669e6970c6f46348`**
- delta `4ab647e0..1a7e519d`: 4 файла, +99/−23 строк.

## 1. Статус каждого дефекта 03C (исходный repro → повторный тест)
| id | статус | что сделано | повторный тест (expected/actual) |
|---|---|---|---|
| **F1 (P0)** duplicate-only batch | **FIXED** | `ProcessBatch` различает «нет новых pending» (все дубликаты/conflict/badinput) → успех, от ошибки I/O. Если pending не пуст, flush выполняется как раньше. | `neg2_03c`: было `retryable=1 shutdown_ok=0` → стало `durable=2 dup=1 retryable=0 flush_failures=0 shutdown_ok=1`; `neg4 F1` PASS, `F1b` (pending не потерян) PASS |
| **F2 (P1)** WaitDurable при bStop | **FIXED** | возврат `true` только если `DurableCount >= Target`; stop будит wait, но даёт `false`; CvDurable на Shutdown. | `neg_03c N3`: было `ret=1` → `ret=0` PASS; `neg4 F2` (target reached → true) PASS |
| **F3 (P1)** RetryNow не дренит | **FIXED** | цикл до пустой очереди батчами `BatchRecords`, остановка при отсутствии прогресса (I/O сломан) → false, без спина. Контракт описан в заголовке. | `neg_03c N2`: было `retryable_left=8` → `after_one_RetryNow=true left=0`; `neg4 F3` no-progress и drain PASS |
| **F4 (P1)** RebuildFromRecords O(N) | **PARTIAL** | добавлен opt-in `FDedupConfig.RebuildMaxRecords` (0 = без изменений) — fail-closed ДО аллокации map; внешний streaming rebuild **не реализован** (OPEN). | 200k: `delta_kib=48896` (без изменений, как и было); cap=100 N=200 → `rebuild refused … RebuildMaxRecords=100` PASS |
| **F5 (P1)** caller retry | **FIXED (контракт+тест)** | контракт ретрая вызывающим задокументирован в `WorldSimPersistWorker.h` (journal авторитетен, вызывающий повторяет тот же key; отказ ≠ потеря); добавлен тест конвергенции. | `neg4 F5`: `sent=2000 retries=523 durable=2000 shutdown=1` — покрытие 2000/2000 (было 9.6% в 120k без ретраев) |
| **F6 (P2)** логический учёт bytes | OPEN | задокументировано как логический учёт (не RSS-лимит); код не менялся | — |
| **F7 (P2)** temp-файлы | OPEN | не менялось | N4/N5 по-прежнему `tmp=0` после нормального flush |
| **F8 (P2)** flush отдаёт false при auto-compact fail | OPEN | не менялось | — |
| **F9 (P2)** гонка в Stats() | **PARTIAL** | `Stats()` теперь возвращает копию под мьютексом; писатели в worker-потоке вне Mutex остаются (P2 follow-up) | TSan по-прежнему следует прогнать (не запускался в этом окне) |
| **F10 (P2)** Windows ssize_t | **PARTIAL** | 12× `ssize_t` → `int64_t` в `WorldSimDedupIndex.cpp`; Linux/windows-syntax по-прежнему OK. Реального MSVC/UE build нет. | `neg4 F10`: `hits=0`; `-fsyntax-only -D_WIN32` 3/3 rc=0 (только синтаксис) |
| **F11 (P2)** 1M/peak | **PASS (worker-путь)** | 1M worker прогон выполнен | `N=1000000 queued=28161 refused=971839 durable=28161 batches=56`, 42/42 PASS, peak VmHWM=11016 KiB, `rss_delta_kib=7260` |

## 2. Что подтверждено повторным прогоном (raw logs в LOGS/)
- `repro_02a_20k_on_04a.log` — 42/42 PASS, rc=0 (регрессия 02A не сломана).
- `repro_02a_120k_on_04a.log` — 42/42 PASS, rc=0, `queued=11265 refused=108735 durable=11265`.
- `neg4_04a.log` — **24/24 PASS**: F1/F1b/F2/F3/F3b, restart replay (dup=20 acc=0), disk fail (manifest dir)
  + recover, corrupt segment → open fail-closed (`segment crc mismatch`), truncated segment → fail-closed
  (`segment too small`), failed rename no-overwrite (pending kept), saturation (acc=4 ref=6, после flush accepted),
  interrupted compaction (flush 4×, disk=32, segs=2, потерь нет), F4 cap, F5 convergence, F10 no ssize_t.
- `repro_neg_03c_on_04a.log` — **10/10 PASS** (включая ранее FAIL N2, N3 → PASS; N7 те же 48896 KiB — F4 PARTIAL).
- `repro_neg2_03c_on_04a.log` — все INFO PASS: P1 `durable=2 retryable=0 shutdown_ok=1`; P2 `call=1 ok=1 left=0`;
  P3 flush1=false pending=1 → flush2=true pending=0 disk=1.
- Windows syntax shim: 3/3 rc=0 (`-D_WIN32 -fsyntax-only`), **только синтаксис**.
- `PATCHES`: cumulative от pinned, delta от 4ab647e0, commit patch, bundle; оба `git apply --check` OK,
  `git bundle verify` OK.

## 3. Ключевые строки (expected → actual)
- F1: expected `retryable=0 flush_failures=0 shutdown_ok=1` → actual `durable=2 dup=1 retryable=0 flush_failures=0` / `shutdown_ok=1`.
- F2: expected `WaitDurable(999999)=false` → actual `ret=0`.
- F3: expected один `RetryNow` дренит очередь → actual `after_one_RetryNow=true retryable_left=0`.
- F4: expected ограниченный rebuild → actual `RebuildMaxRecords` fail-closed; без cap 200k `+48896 KiB` (OPEN).
- F5: expected все N durable при caller-retry → actual `durable=2000 of 2000`.

## 4. Честно о границах
- Изменены только 4 файла своей ветки. Production/master/cloud-lab не тронуты; defaults/save schema/семантика
  рун не менялись. Второй durable authority не создавался: журнал (FWsEventLog) остаётся авторитетным,
  ledger/индекс — производными.
- Модель не выдаётся за реальные call-sites: использованы реальные исходники ветки A (hash совпал).
- UE/UHT/Chaos/GPU/Windows runtime — NOT_RUN. 1M worker-путь выполнен (peak VmHWM 11016 KiB).

## 5. Push
`git remote -v` проверен; `git ls-remote origin` не дал авторизованного доступа (см. LOGS/push_attempt.log).
Push **не выполнялся и не имитировался как GitHub**; доставка — bundle + cumulative/delta patch в `PATCHES/`.
Владелец с доступом: `git fetch <bundle>` / `git apply` от pinned `0c4a83f4`, затем push ветки
`terralab/convergence-impl-2-persistence` @ `1a7e519d9c0775d61d80e794669e6970c6f46348` (без force/merge).
