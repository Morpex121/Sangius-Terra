# LIMITATIONS — IMP2-03C

1. Ревью по **приложенным plaintext bytes** (патч + исходники + тесты + raw logs); внешний ZIP 02A мне недоступен,
   поэтому OUTER_MISMATCH (`391cc348…` ≠ объявленный) зафиксирован как факт координатора, а не перепроверен мной.
2. Внутренние SHA 6/6 и `git apply --check` на чистом клоне pinned base — PASS.
3. Windows: только `-fsyntax-only -D_WIN32` с самодельным shim; Linux glibc сам предоставляет `ssize_t`, поэтому
   shim не доказывает сборку MSVC (F10). Cross-compile (mingw отсутствует) и Windows runtime — NOT_RUN.
4. 1M worker не гонялся; 120k перезапуск выполнен: 42/42 PASS, rc=0 (`LOGS/repro_02a_120k.log`).
5. F8 — анализ кода (Flush false при неудачном auto-compact → duplicate-only → F1), end-to-end не воспроизводился.
6. F9 (гонка `Stats()`) — анализ кода, TSAN не запускался.
7. Не проверялись production call-sites `FWsEventLog`/WMS (в 02A их нет — «долина» заявлена честно).
8. Я не менял код A и свою ветку; push не выполнялся; production/defaults не трогал.
