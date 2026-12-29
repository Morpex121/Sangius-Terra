# Work Scheduler Guide

`Core/include/sar/WorkScheduler.h` is a standalone deterministic bounded cooperative scheduler.

- Classes: 0 critical (protected physical support), 1 urgent (deadline), 2 normal, 3 background.
- DRR across classes with bounded quantum (`class_quantum`), ordered queues by (due, submit, id), aging promotion once per Step.
- Hard cap accounting: **reserve before allocate**. `hard_cap_units` is never exceeded including staging/reserved; `max_reserved_units` is exposed. `protected_reserve_units` stays free from normal/background admission so urgent jobs fit.
- Required support conflict: existing protected support is retained; a new required request that cannot fit is refused explicitly (`refused_protected_conflict_existing_support_protected`), zero units done, no transient overrun.
- Cancellation: queued cancels immediately; running cancellable stops at next bounded boundary; non-cancellable protected work completes.
- Stale generation: `InvalidateKey(key, rev)`; publish checks expected revision; stale results become `STALE_REJECTED` and are never published; dependents refuse explicitly.
- Bounded queue: `Submit` returns `REFUSED_QUEUE_FULL` over `max_pending`; impossible load is explicit via `MarkImpossibleLoad`, deadline misses and backlog.
- Fairness/starvation-free guarantees hold only under feasible load, bounded quantum and available resource. No hard real-time guarantee on Windows/UE.
- In UE, real execution would delegate to UE TaskGraph/RDG; SAR does not create an uncontrolled thread pool. Core is single-threaded.

Run `python CLI/sar.py scenario-e`, `scenario-i`, `scenario-j`.
