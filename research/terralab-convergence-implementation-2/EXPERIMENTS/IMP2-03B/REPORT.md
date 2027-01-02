# REPORT — IMP2-03B (review of C snapshot IMP2-02C, read-only)

**Reviewer: B (physics). Scope: read-only review of C's `TerraWakeCascade.h` sha `5e1c167c88775f1d9dbebea6d17a5be09e13edd3ef87f0bae022f67afe281d3c`
(commit `69dc3b044b6b0570a9553ff0b521b3125cf5e1dd`, branch `terralab/convergence-impl-2-runtime`). No C file was modified.
`CHANGES.tsv` = no changes. UE/GPU/Chaos/Windows NOT_RUN. No push.**

## 0. Input verification
- Attached header bytes sha256 = `5e1c167c…d3c` — matches `new_header_sha256` in BASELINE (verified).
- Attached cumulative diff: 377 added lines, all present in order in the header (0 missing).
- Pinned base header in `sandbox/alpha05-mirror` sha256 = `a8f2fc95…96c` — matches `base_sha256` in CHANGES.tsv.
- C's own driver (34 checks) recompiled and re-run against C's header: **TOTAL pass=34 fail=0, rc=0**
  (`LOGS/c_driver_02c_rerun.log`) — C's headline number reproduces.
- C's `TerraCellIndex.h` in mirror sha `740b82b5…` — real header, exercised for C11.

## 1. Findings (severity P0 > P1 > P2)

### P0-1 — Bounded mode LOSES BITS (correctness): stale `ResumeBits`/`ResumeCursor` on re-admission
- **Source**: `TerraWakeCascade.h` lines 174–178 (`ExpandVertex`):
  `if(Cursor<Out.size() && !bResume[V]) { bResume[V]=1; ResumeBits[V]=Bits; ... }`
  When `bResume[V]` is already 1 and the vertex is re-admitted with NEW bits, the `else if(Cursor>=Out.size())`
  branch is not taken and the new `Bits` are **silently dropped**: the stored `ResumeBits[V]` keeps only the old bits.
- **Reproducer** (`CODE/verify_min.cpp`, `LOGS/verify_min.log`):
  V=4, bound=2, edges `0>1,0>2,1>3,1>2,3>0`, requests `1:2` then `0:1`.
  - unbounded: masks `3,3,3,3` (drained 7)
  - bounded  : masks `3,3,**2**,3` (drained 7) — **vertex 2 never gets bit 1**.
- **Root-cause trace** (`LOGS/trace_verify_min.log`):
  `Expand V=1 bits=1 cursor_in=0 bResume=1 ResumeBits=2 ResumeCursor=1 ... STALE-RESUME V=1 newbits=1 ... kept ResumeBits=2 ResumeCursor=1`.
- **Scale** (`CODE/p0_scale.cpp`, `LOGS/p0_scale.log`, 5000 random graphs V=4..15, bound 1..4, 1..5 requests):
  `diffs=32/5000 (0.64%), lost_bit_instances=74, diffs_with_zero_refusals=11` (so it is NOT backpressure;
  the caller was never refused). Drained/repeats counters also diverge from unbounded
  (`LOGS/parity.log`: drained_diff=259/2000, repeats_diff=161/2000).
- **Severity P0**: silent loss of wake bits in bounded mode = the exact "no loss" guarantee C claims.
  Default OFF (`ResidentBound=0`) is unaffected — production is safe today, but the candidate bound is not.
- **Proposed fix for owner (tested in a COPY, not applied to C's branch)** — `SRC_PROPOSED_FIX/TerraWakeCascade.h`:
  in `ExpandVertex`, when `Cursor<Out.size()` and `bResume[V]` is already set: merge
  `ResumeBits[V] |= Bits` and reset `ResumeCursor[V] = 0`; in `Drain`, when serving a vertex that has
  `bResume[I]`, walk `Bits|ResumeBits[I]` from cursor 0.
  Result on the same 5000 cases: **diffs=0/5000, lost_bit_instances=0** (`LOGS/p0_scale_fix2.log`),
  minimal case becomes `3,3,3,3` (`LOGS/verify_min_fix2.log`).
  Residual: `drained_diff=259/2000` remains (bounded re-walks re-enqueue already-seen bits as repeats) —
  a counting-parity difference, not a bit loss; document it.
- **Owner decision**: whether to accept the re-walk fix (it costs extra repeat enqueues) or to merge bits
  without restarting the cursor (needs a per-edge bit cursor). Not decided here.

### P1-1 — `DeferredEdges()` is ALWAYS 0: `bServed` is never assigned
- **Source**: `TerraWakeCascade.h` line 238: `for(const FEntry& E : Ready) if(E.bServed) D+=Edges[E.Id].size()-E.Cursor;`
  and line 82 `bool bServed=false;`. Grep of the header: `bServed` appears only at 80, 82, 238, 319, 347, 365 —
  **no assignment `=true` anywhere**. So `DeferredEdges()` is structurally 0, and `TotalOutstanding()` = `Backlog()`.
- **Consequence**: C's C1 evidence `deferred_max=0` (`LOGS/c_driver_02c_rerun.log` INFO C1) is **vacuous**.
  Measured with an instrumented COPY (`SRC_TRACE`): in C's own C1 scenario (bound 16, fan-out 200)
  the **real** deferred edges peak at **183**, resume vertices at 1 (`LOGS/r1_observe.log`:
  `public_DeferredEdges_max=0 REAL_deferred_edges_max=183`).
- Also the test loop `while(G.Residents() || G.DeferredEdges())` relies on `DeferredEdges()`; it happens to
  terminate correctly only because `Residents()` is non-empty while work remains — verified 0/5000 early
  stops (`LOGS/predicate_bug.log`), so no early stop observed, but the predicate is not what it claims.
- **Severity P1** (observability/evidence integrity; could become P0 if a caller uses `DeferredEdges()==0`
  as "done").
- **Proposed fix**: set `E.bServed=true` on the entry that enters the expansion (or compute deferred edges
  from `bResume`/`ResumeCursor` over the fixed vertex set, which is what `TraceDeferredReal()` does).

### P1-2 — `CountLostOrInconsistent()` false positive on a legitimate re-admission
- **Source**: line 406 `if(Pending[I] && Seen[I]) ++Bad; // pending and seen simultaneously is inconsistent`.
  But a vertex that was served and later receives a NEW bit is legitimately `Pending && Seen`.
- **Reproducer** (`LOGS/r2_detail.log`): serve 0 (bit 1), then `Request(0,2,7)`:
  `after re-admit new bit: bad=2 missing=1 seen=1 distinct=1 mask0=1` → returns 2 (violations) for a valid state;
  after Drain `bad=0`. The invariant is wrong, not the state.
- **Severity P1**: the "0 = no loss" invariant would fire false alarms in normal bounded operation and
  therefore cannot be used as a loss oracle as written.
- **Proposed fix**: the check must be "every bit in `Seen[I]` is not in `Pending[I]`" (`Pending[I] & Seen[I]`),
  not "both nonzero"; and `Distinct` must count `Seen|Pending` unique ids, not `SeenTargets+PendingUnique`.

### P1-3 — Age: mixed units and deferred work is unaged
- **Source**: lines 311–339 `OldestPendingAge()` = `max(ByAdmission, ByTick)` — max of two different units
  (admissions and Drain ticks); the comment admits it. `OldestPendingAgeTicks()/Seq()` (lines 342–377) return
  the age of the oldest **pending** entry only.
- **Reproducer** (`LOGS/review_driver.log` R6/R4):
  - R6: 50×`Drain(0)` with one pending → `mixed=50 ticks=50 seq=0` (mixed-unit value).
  - R4: bound 1, fan-out 10, after `Drain(1)`: `ticks_age=0 seq_age=0 missing=1 residents=1` while 8 edges
    sit deferred in `ResumeList` — deferred work contributes **no age and no debt**.
- **Severity P1** (fairness/aging evidence: a long-deferred vertex is invisible to the age metric).
- **Proposed fix**: report tick-age and seq-age separately only (drop the mixed `OldestPendingAge` or rename
  it `OldestPendingAgeMixedUnits`), and include resume-pending vertices in the age scan (they are in the
  fixed `bResume` array, so the scan stays O(V)).

### P1-4 — `SetServiceBudgetCap` bounds services, not work per tick
- **Source**: line 244 `if(BudgetCap && Budget>BudgetCap) Budget=BudgetCap;` bounds the `while(Budget …)`
  loop (one `Stats.Drained` per iteration). Each iteration calls `ExpandVertex` and `TryResume`, which can
  enqueue up to the resident bound.
- **Reproducer** (`LOGS/r5_clean.log`): bound 64, `SetServiceBudgetCap(1)`, fan-out 1000:
  `max_services_per_drain=1 max_enqueue_work_per_drain=64`. Same with `Drain(1)` and no cap: 64 enqueues.
- **Severity P1** (the "bounded work per tick" claim is true for services only; CPU cost per tick is
  `O(Budget × Bound)`).
- **Proposed fix**: state the real bound `O(Budget × Bound)` in CONTRACTS (or cap enqueues per Drain).

### P2-1 — C11 status label is inverted
- **Source**: C's `driver_02c.cpp` C11 prints `"INFO C11 index_refused=%d"` with `int(Ok)` where `Ok=false`
  means the index **refused** the query. Reproduced with the real `TerraCellIndex.h` (`LOGS/c11_label.log`):
  `INFO C11 index_refused=0 partial_visitors=0` — it prints 0 exactly when the index was refused.
  Actual behaviour is correct (`!Ok && Visited.empty()`), only the label is misleading.
- **Severity P2** (evidence readability). **Proposed fix**: print `int(!Ok)` or rename to `index_ok`.

### P2-2 — Real call-site `SliceRouter.cpp:113` ignores the `Request` return; no retry path
- **Verified in mirror** (`alpha05-mirror`, pinned base): `Runes/SliceRouter.cpp:113`
  `Graph.Request(0,Mechanical|Structural,Epoch);` — return value discarded; `:116 while(Graph.Backlog()) Graph.Drain(64);`.
  With default OFF (`ResidentBound=0`, `BacklogCap=0`) `Request` always returns true → safe today.
  If an owner enables a bound, this call-site silently drops the request (no retry path) — **confirmed as C
  itself documented** in ADAPTERS_MODEL_ONLY.md. Severity P2 for this window (default OFF), **P0 if bound is enabled**.
- **Proposed fix (owner decision)**: add a retry loop in `SliceRouter.cpp` before enabling any bound; B/C do
  not edit this file (cross-owner).

### P2-3 — Bounded mode changes per-vertex service counts vs unbounded
- `LOGS/parity.log` / `LOGS/parity_fix2.log`: `drained_diff=259/2000` even with the P0 fix; bounded mode
  serves some vertices more than once (re-admission with new bits). The claim "each vertex served once"
  (`S.Drained==200` in C1) holds only for the single-root single-bit fan-out case, not in general.
- **Severity P2** (documentation/precision). **Proposed fix**: reword to "each bit crosses each vertex once".

## 2. Verified OK (no defect found)
- Bound is honoured: bound 5, 200-vertex fan-out → `max_residents=5`, all served, missing 0 (`R8` in `LOGS/review_driver.log`).
- Default OFF: `ResidentBound=0, BacklogCap=0`, 5000 requests all accepted, backlog 5000 (`R10`).
- Counter identity `Requests == Accepted + Repeats + Stale + Invalid + RefusedBackpressure` holds (`R9`).
- No starvation found: under continuous inflow with bound 4 the oldest is served, FIFO order exact,
  `oldest0_served=1 fifo=1` (`LOGS/starvation.log`); bound 1 and bound 2 inflow cases also serve the oldest.
- External backpressure is explicit and refused entries are not counted as accepted/debt (C4 in C's driver).
- C11 real index: refusal returns no partial visitors (actual behaviour correct; label inverted, see P2-1).
- Governor ladder constants in the real `SimLoadGovernor.h`: `CapScaleLevel1=0.5`, `CapScaleLevel2=0.25`,
  `VfxCapScaleLevel2=0.5`, applied at `SimLoadGovernor.cpp:323` for `InLevel>=2` — C's MODEL_ONLY model matches.
- ARS sort order in the real `ArsSpatialPolicy.cpp:401-409` (protected → tier → distance → key) matches C's C8 model.
- Visual independence: `VfxCapScale` only scales the splash particle limit (`SimLoadGovernor.cpp:323-324`),
  it does not own any cascade state; C's statement "visuals are not authority" is consistent with the code.
- C's own 34 checks reproduce 34/34 on the attached header.

## 3. Bottom line
C's report is honest about scope (MODEL_ONLY adapters, default OFF, no UE). But the **"no loss" guarantee of
the bounded frontier is false**: P0-1 loses bits on re-admission (32/5000 random cases, minimal 4-vertex
reproducer), and two of C's own evidence items are vacuous or inverted (P1-1 `DeferredEdges()==0` because
`bServed` is never set; P2-1 C11 label). Recommended order for the owner: P0-1 fix (+ re-run 5000-case
differential), P1-1/P1-2 invariant fixes, P1-3 age semantics, P1-4 bound wording, P2 items.
Default OFF path is unchanged and safe; nothing here requires changing production defaults.
