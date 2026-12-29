# TIME-CONTRACTS — ADAPTIVE-TIME-CROSS-SYSTEM-RD-1

## 1. What a time contract must guarantee

1. **Single causal base clock per offline model**: one integer `Tick` at
   `DtBase`; every region/cell step multiplier `m` is an integer (1, 2, 4; 0 =
   sleeping). No independent clocks; asynchronous local stepping was deliberately
   not attempted before synchronous multirate conservation was established.
2. **No silent lost simulation time**: a frame/interval converted to base ticks
   by `TemporalClock::ConsumeFrame` carries exact double remainder; dropped
   steps only from explicit bounded catch-up (`MaxCatchupTicks`) with counters
   (`LostTicks`, `ClampEvents`). Mutation `StMutDropRemainder` loses 0.04 s after
   60×(1/60 s) frames against 0.004 s base ticks and is detected.
3. **Exact due time for events**: `SimEvent.DueTick` is an integer tick. An event
   is processed only when `DueTick <= Tick`, in deterministic order
   `(effective priority, dueTick, seq)`; sleeping target is woken at/before
   processing (`RequestWake`), next base tick update (wake latency ≤1 base tick).
   Mutation `EvMutWrongDueTick` shifts by +1 tick and is detected.
4. **No hidden work loss / starvation**: `EventQueue` has explicit capacity,
   per-tick budget, backpressure return, additive-only coalescing, priority
   classes and aging. Overflow mutation drops events and breaks
   `submitted_payload == processed + queued + deferred`; no-aging mutation
   increases background wait from 60 to 156 ticks in E8 starvation scenario.
5. **Deterministic replay**: faces and cells are processed in ascending index
   order; event tie order uses monotonic sequence; state hash includes tick,
   all fields, pending and levels. Snapshot stores tick/version/generation/
   checksum; restore/migration roundtrip matches uninterrupted run hash.

## 2. Synchronous multirate scheme (GridStepper)

- Cells `c=0..N-1`, fields `F`; each cell has level `L[c] ∈ {0,1,2,4,...}`;
  `Dt_cell = DtBase * L[c]`; due when `L>0 && Tick % L == 0`.
- Face `f=(c, c+1)` (periodic wrap optional) is active when
  `M = (L[c]==0 && L[c+1]==0) ? 0 : (L[c]==0 ? L[c+1] : (L[c+1]==0 ? L[c] : min(L[c],L[c+1])))`
  satisfies `M>0 && Tick % M == 0`. Flux is computed from the **start-of-tick
  read state** (explicit), with `dt = DtBase * M`.
- For each field, delta `D = Flux * dt` is applied as `-D` to left, `+D` to
  right:
  - if endpoint is due this tick, into `DNow[endpoint]` (applied at end of face
    loop);
  - otherwise into `Pending[endpoint]` (held until its due tick; sleeping cells
    hold it while waking).
  Because both endpoints receive exactly opposite `D`, **total field
  `sum(U)+sum(Pending)` is conserved to roundoff** at every tick independent of
  the number of cross-level faces. Pending is applied exactly once when the
  slower cell becomes due; mutation `StMutDropPending` breaks conservation.
- Due cells apply `U += DNow + Pending`, clear pending, then run cell-local
  source/reaction/phase update with `Dt_cell`; order ascending cell index.
- Sleeping cell (`L=0`): no flux/face processing on itself (unless paired with an
  active neighbor, which drives the face at the active cadence), no source; wake
  predicate checks `|Pending| > threshold` (or external event) at end of tick;
  wake sets `L=1` effective next tick; pending is then applied. If it never
  wakes, pending remains in ledger and is not lost.
- **Stability/max dt**: levels are bounded by the model's explicit stability
  condition (diffusion `0.5 dx²/α`; advection `dx/|v|`; diffusion `0.5 dx²/D`;
  wave CFL `dx/c`). Controller `DesiredLevel` chooses only among allowed levels;
  no stability parameter is changed. `StMutWrongDt` (dt×2) changes state hash
  and is detected.
- **Hysteresis / anti-thrash**: promotion to finer level is immediate when
  activity exceeds threshold; coarsening/sleep requires activity below
  `DownRatio` (0.5) of current threshold for `HoldControls` consecutive control
  passes and minimum dwell `MinDwellTicks` after the last switch. Waking is
  physical (pending/external), not an activity heuristic. Mutation/negative
  churn E10 shows 309 switches / 118 wakes and 13% slowdown without fallback;
  fallback switches to fixed-fine at tick 100 and holds overhead 1.7%.
- **Bounded catch-up**: `TemporalClock` can clamp ticks per frame with
  `MaxCatchupTicks` and counts lost ticks rather than hiding them. In the
  offline grid models, the base tick loop always advances one base tick at a
  time; no time is implicitly skipped. E3/E6/E9 are driven by base ticks.

## 3. Model-specific conservation contracts

| Model | Field(s) conserved | Source/ledger | Accuracy contract |
|---|---|---|---|
| Thermal single-phase / phase (E1/E2/E4/E9) | Enthalpy `H` (cell + pending + removed sink ledger in E9) vs initial + external heat events | Conductance `kA(T_L-T_R)/dx`; phase `SpecificEnthalpy(T)` piecewise `CpSolid/Latent/CpLiquid`; external `Power*dtCell` logged; E9 damage sink logged in `RemovedJ` | E2/E4/E9 conservation ≤1e-10 relative; phase peak liquid>0 and final liquid 0 after cooling; analytic/fine reference error bounds in ACCEPTANCE |
| Reaction (E5/E9) | `A+B` total (mobile A flux only, B immobile product), reaction heat `sum(H_react)` vs ledger | Conservative advection-diffusion flux `v*A_up - D dA/dx`; exact local exponential `decay=A(1-exp(-k dt))`; `A-=decay`, `B+=decay`, `H+=decay*Q` | positivity `min(A,B)≥0`; stoichiometry ≤1e-10; reaction enthalpy ledger ≤1e-10; front error ≤2 cells |
| Wave/acoustic (E3/E6/E7/E9/E10) | Linear invariants `sum(p dx)`, `sum(q dx)` including pending | Conservative Rusanov face flux `0.5(F_L+F_R)-0.5 c(U_R-U_L)`; external pressure impulses logged | linear invariants ≤1e-10 (measured ~1e-16); quadratic energy drift reported (Rusanov dissipative; A5 energy clause FAIL recorded) |
| Event queue (E8/E9) | Additive payload | Coalescing only for `bAdditive` same `(target,kind,dueTick,priority,generation)` sums payload; non-additive mutation overwrites and is detected; backpressure deferred ledger | `processed+queued+deferred == submitted` payload; no dropped events; bounded queue ≤cap; finite aging wait |
| Snapshot (E7/E9) | Complete grid state (U, pending, level, tick, fields, N, dx, dt, periodic) + checksum/version/generation | `SerializeSnapshotLE` / `DeserializeSnapshotLE`, `RemoteStore::Save/Restore` | Byte-exact roundtrip; stale generation / bad version / bad checksum rejected; replay/migration hash equal |

## 4. What is explicitly NOT claimed

- No asynchronous local stepping, no independent local clocks, no global scalar
  changing actor time dilation, no production SPH stepping, no UE/Chaos clock
  modification. All models are offline synthetic/surrogate prototypes.
- No bitwise parity is required or claimed between different numerical methods
  (fixed fine vs multirate vs adaptive); accuracy is judged against fixed-fine /
  analytic references under pre-registered tolerances in `ACCEPTANCE.md`.
- Production TimerManager/accumulator fixes are **handoff only**; production
  source was not edited in this RD.

## 5. Handoff-relevant production time gaps (observed, not changed)

- `RunePhysicsWorldSubsystem::Tick`: `FixedAccumulator` excess above 0.25 s is
  dropped and counted, not carried; `StepWorld` overflow after 8 steps resets
  accumulator to 0. A TemporalClock-style exact remainder + explicit bounded
  catch-up counter is the minimal candidate, requiring owner approval and UE
  tests (Game.Runes.*).
- Reset accumulators: `RadiationElapsed`, `FireSpreadAccumulator`,
  `FocusAccumulatorSeconds`, `MediumThermalAccum`, `TickMediumStep` all clear
  fractional remainder. Changing them is a behavior/timing contract change not
  done here; acceptance must include fixed-schedule determinism + existing
  `Game.Runes`/`SimLoad`/`Terrain` gates.
- `RunePhysicsStepTime::FLedger` already provides exact step partition; reuse
  it in any production integration rather than adding a second ledger.
