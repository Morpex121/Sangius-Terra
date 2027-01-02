# OWNER-DECISIONS — IMP2-04C

1. **P0-1 форма фикса**: принять copy/rewalk (0/5000, но +698/5000 repeat enqueues) или делать per-edge bit cursor
   (0 повторных обходов, сложнее и новый код без теста) — решает владелец. Сейчас интегрирован rewalk.
2. **Ре-включение bound/cap в production**: NO (default OFF). Требуется регресс на целевом масштабе и решение по
   SliceRouter retry (P2-2) до любого включения.
3. **P1-4**: вводить ли cap на enqueues (сделает Drain O(Bound×Budget) → O(1) по работе) — это изменит fairness;
   нужен отдельный тест starvation/fairness.
4. **P2-2 SliceRouter.cpp:113**: добавить retry-цикл в SliceRouter (cross-owner) до включения bound.
5. **1M**: отдельным окном с замером VmHWM/временем (200k занял ~1.9 с компиляции/прогона; 1M не гонялся).
6. **Durable overflow с A**: не создавался; нужен контракт «refused → caller retry → journal» (A).
7. Открытые решения 02C/01C (#V limit, remote call-site, ARS/governor confirmation) остаются.
