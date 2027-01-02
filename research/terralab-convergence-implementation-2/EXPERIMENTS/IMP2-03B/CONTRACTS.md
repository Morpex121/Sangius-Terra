# CONTRACTS — IMP2-03B (review of C snapshot; no code changed)

Scope: read-only review of `project/Source/Game/World/TerraWakeCascade.h` sha
`5e1c167c88775f1d9dbebea6d17a5be09e13edd3ef87f0bae022f67afe281d3c`
(commit `69dc3b044b6b0570a9553ff0b521b3125cf5e1dd`, branch `terralab/convergence-impl-2-runtime`).

## Ownership respected
- C owns `World/TerraWakeCascade.h` (scheduler / FCascade / ARS / wake queue / time counters).
- B (this review) changed **nothing**: no C file, no own branch, no production defaults, no journal.
- A owns durability journal; no second journal exists in this snapshot; `FMemoryReport`/`FAtomicLedger`
  are in-memory derived structures.

## Contract claims checked against actual code (lines in the reviewed header)
| claim | code line | verdict |
|---|---|---|
| bounded resident frontier, no loss | 133-139, 164-179, 282-302 | **FALSE for re-admission** (P0-1, lines 174-178) |
| `DeferredEdges()` shows deferred work | 235-240 (`E.bServed`) | **always 0** (P1-1): `bServed` never assigned |
| `CountLostOrInconsistent()==0` = no loss | 402-412 | **false positive** on re-admission (P1-2, line 406) |
| age in ticks/seq, not seconds | 311-377 | components correct; mixed `OldestPendingAge` max of two units (P1-3); deferred work unaged |
| bounded work per tick | 244 (`BudgetCap`) | bounds services, not enqueues (P1-4) |
| default OFF (bound 0) | 97-98, 226 | verified: default unbounded, safe |
| counter identity | 121-158 | verified holds (R9) |
| C11 label | C driver C11 | label inverted (P2-1), behaviour correct |
| real call-site `SliceRouter.cpp:113` ignores return | mirror line 113 | confirmed; safe only while default OFF (P2-2) |

## Units
- `Ticks` = `Drain()` invocations; `Seq` = admissions (new entries); neither is seconds.
- `FMemoryReport` bytes = payload only (no allocator/deque block overhead) — stated by C.
- Energies in J (B contracts); cascade carries channel bitmasks, no physical units.

## Not changed / open
- No policy change: `ResidentBound=0`, `BacklogCap=0` remain the production defaults.
- Owner decisions for P0-1 fix shape (re-walk vs per-edge bit cursor), P1-1/P1-2 invariant fixes,
  P1-3 age semantics, P1-4 bound wording, P2-2 retry path in SliceRouter.
- Proposed fix is in `SRC_PROPOSED_FIX/TerraWakeCascade.h` — a **copy**, not applied to C's branch.
