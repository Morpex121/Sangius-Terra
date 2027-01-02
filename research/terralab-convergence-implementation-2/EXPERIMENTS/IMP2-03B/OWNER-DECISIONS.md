# OWNER-DECISIONS — IMP2-03B (review findings; nothing changed)

| id | question | recommendation |
|---|---|---|
| rev-P0-1 | Bounded frontier loses bits on re-admission (`ExpandVertex` keeps stale `ResumeBits` when `bResume[V]` is already 1, line 174-178). 32/5000 random cases, minimal 4-vertex reproducer. | Fix before enabling any bound. Proposed (tested in `SRC_PROPOSED_FIX`, 0/5000 diffs): merge `ResumeBits[V]|=Bits` and reset cursor to 0 when re-walking, and in `Drain` walk `Bits|ResumeBits[I]` from cursor 0. Owner chooses re-walk (extra repeats) vs per-edge bit cursor. |
| rev-P1-1 | `DeferredEdges()` always 0 because `bServed` is never assigned (line 238); C1 `deferred_max=0` is vacuous (real 183). | Set `bServed=true` when the entry expands, or compute deferred from `bResume/ResumeCursor`. Re-run C1 evidence after. |
| rev-P1-2 | `CountLostOrInconsistent()` false positive when a served vertex gets a new bit (line 406). | Check `Pending[I] & Seen[I]` instead of both-nonzero; fix `Distinct` accounting. |
| rev-P1-3 | `OldestPendingAge()` is `max(seq_age, tick_age)` (mixed units); deferred resume work has no age/debt. | Keep only separate tick/seq accessors (or rename mixed), include resume-pending vertices in age scan (still O(V)). |
| rev-P1-4 | `SetServiceBudgetCap` bounds services, not enqueues (bound 64 → 64 enqueues per Drain). | Document real bound `O(Budget × Bound)` or cap enqueues per Drain. |
| rev-P2-1 | C11 label `index_refused=0` printed when refused (inverted `int(Ok)`). | Print `int(!Ok)` or rename `index_ok`. |
| rev-P2-2 | `SliceRouter.cpp:113` ignores `Request` return; safe only while default OFF. | Add retry loop in `SliceRouter.cpp` before enabling any bound (cross-owner, owner decision). |
| rev-P2-3 | "each vertex served once" holds only for single-root single-bit; bounded re-admission re-serves. | Reword to "each bit crosses each vertex once". |
| default | Enable bound/cap in production? | **NO** — unchanged (0/0); default OFF verified safe. |
| journal | durable overflow with A? | Not addressed here; C/A owner decision, no second journal exists. |
