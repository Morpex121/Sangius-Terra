# WORK-SCHEDULER-CONTRACT

Status: CURRENT_CORE_CONTRACT. Implementation: `Core/include/sar/WorkScheduler.h`, `Core/src/WorkScheduler.cpp`.

## Model

- Deterministic single-threaded cooperative scheduler; caller drives `Step(now_ms, budget_units)`.
- Work classes: 0 critical (protected physical support), 1 urgent (deadline), 2 normal, 3 background.
- DRR: per-class deficit += class quantum per round; ordered queues by (effective due, submit, id); aging promotion moves aged requests ahead once per Step; bounded per-call work budget; resumable remaining_units.
- Reserve-before-allocate: each request reserves before its first unit executes. Critical/required reserves full remaining_units; noncritical reserves min(remaining, max_noncritical_reservation). `reserved_units <= hard_cap_units` always; `max_reserved_units` exposed and asserted by tests.
- Protected reserve: `protected_reserve_units` of hard cap is excluded from normal/background admission (limit = cap - reserve) so urgent/critical jobs fit. Critical/urgent may use full cap.
- Required support conflict: existing protected support is never preempted/dropped; new required request that cannot fit is REFUSED explicitly (`refused_protected_conflict_existing_support_protected`) with zero units done. Request larger than hard cap refused explicitly at admission.
- Dependencies: dependent not eligible until deps Completed+published; failed/cancelled/stale dep -> dependent REFUSED `refused_dep_failed`.
- Cancellation: queued cancels immediately; running cancellable stops at next bounded boundary; non-cancellable returns false `non_cancellable_protected`.
- Stale generation: `InvalidateKey(key, revision)`; publish checks request expected_revision; mismatch -> `STALE_REJECTED`, not published; dependent refuses explicitly. No stale result applied.
- Backpressure: bounded queue (`max_pending`); over limit `REFUSED_QUEUE_FULL`. Deadlines tracked; misses explicit; impossible load flagged via `impossible_load_explicit` + backlog/deadline metrics, no fake completion.
- Fairness guarantee assumptions: feasible load, bounded quantum, available resource. No starvation guarantee under infinite critical overload; no hard real-time guarantee on Windows/UE.
- UE execution: future adapter maps bounded work units onto UE TaskGraph/RDG; SAR Core creates no uncontrolled thread pool and never blocks Game Thread on GPU readback/long background tasks.

## Verification

Scenario E (required support conflict/no overrun), Scenario I (background flood + urgent + long + cancellation + stale + dependency + impossible load + queue overflow), Scenario J (actuator pending/fail/idempotence/owner conflict), C++ tests and oracle checks. Evidence in `Evidence/`.
