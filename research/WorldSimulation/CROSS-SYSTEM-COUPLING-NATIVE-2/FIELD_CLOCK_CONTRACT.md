# FIELD_CLOCK_CONTRACT — D4 + D5

## Fields (D5)
Implementation: `src/cpp/CrossSystemFields.h` (`FFieldRegistry`), harness
`tests/harness/core.py` (`FieldRegistry`).

A sample carries field id, kind (gravity/thermal/em/spacetime/rune), units,
value, validity box in world coordinates, time validity interval, generation and
schema. Sampling outside validity returns invalid; generation mismatch returns
`StaleGeneration`. Superposition is allowed only when every contributing field
declares linear superposition; nonlinear properties are refused
(`NonlinearSuperposition`), not summed arbitrarily. Reduction order is canonical
(sorted field ids). 44 runes remain a domain constant; no hardcoded pairs and no
immunities are introduced. External source/back-reaction must be explicitly
recorded in the ledger.

## Clocks / scheduler (D4)
Implementation: `src/cpp/CrossSystemClock.h` (`FClockScheduler`), harness
`tests/harness/core.py` (`Scheduler`).

- Global monotonic event sequence; events are emitted on the step boundary.
- Local clocks advance `local_time += rate * dt`; rate 0 domain is stopped and
  does not advance or exchange.
- `dt` must be finite and > 0; zero/negative dt rejected (`InvalidDt`).
  Mutation M09 accepts dt=0 / advances stopped domain and fails E10.
- Pair-clock policies are **fictional/test policies**, never claimed as GR:
  - Policy A: `min(rA, rB)` (pair-clock min).
  - Policy B: `0.5*(rA + rB)` (symmetric mean, comparison only).
- Stopped domain: exposure rate 0, no interaction.
- Boundary exchange: energy crossing a rate mismatch records explicit external
  work `delivered − supplied` in the ledger; dropping it fails E10 (M08).
- Save/load restores local time, stopped flags, event journal and sequence
  digest exactly.
- Causality: global sequence strictly increases, local time never decreases,
  no backward causal journal, no double integration.
- Snapshot barrier and fixed/substep/CFL policy are declared in interface; full
  adaptive CFL/retry belongs to Water RD3 candidate and is NOT_RUN here.

## Owner decisions still open
Local-clock/portal policy acceptance (`OWNER_DECISION_REQUIRED`), portal
crossing rules and energy/impulse accounting for non-isometric mappings, plus
any claim of physical vs fictional time laws. S06 monopole p95 remains FAIL;
quadrupole is only a separate candidate.
