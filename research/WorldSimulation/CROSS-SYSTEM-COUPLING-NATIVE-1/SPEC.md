# SPEC — CROSS-SYSTEM-COUPLING-NATIVE-1 (frozen 2026-12-24)

The machine-readable freeze is `SPEC.json`. This file is the human index.
Any change after the first recorded run requires a separate commit and
`CHANGELOG.md` entry; the first run in `raw/` is preserved and thresholds are
never weakened to obtain PASS.

## Dimensions and units
- SI double (m, kg, s, K, J, W, N, Pa, C, V, A, Ohm, T, mol) at authoritative
  boundaries. UE cm/float only through explicit adapters (`cm_to_m`, `m_to_cm`,
  C++ `CmToM`/`MToCm`), converted once.
- Independent schemes: mass, linear momentum, angular momentum about an explicit
  point, energy, enthalpy, chemical species/elements, charge, volume where
  applicable. No conservation is demanded where external sources/boundaries/fields
  exist; external work is recorded explicitly.
- Energy buckets are separated: physical dissipation, numerical loss/residual,
  unresolved LOD energy, external work (including rune sources). Numerical loss
  is never automatically converted into heat.

## Precision policy
- Ledger and authoritative boundaries: IEEE-754 binary64 (Python float / C++
  double). Non-finite inputs/ops rejected (`NON_FINITE`/`OVERFLOW`).
- Comparisons use explicit relative/absolute tolerances from `SPEC.json`.
- No silent clamps; unsupported models return explicit status (`NotRun`,
  `Unsupported`, `NonlinearSuperposition`).

## Frozen scenarios E01–E16
See `SPEC.json` for inputs, dt, steps, tolerances, oracles and failure limits.
All scenarios use seed `20261224`. The Python harness is a contract/oracle
harness; it does not execute C++ and does not emulate UE gameplay.

| ID | Contract | Scoped limits / NOT_RUN |
|---|---|---|
| E01 | SI roundtrip, NaN/Inf/overflow, invalid dt, unknown material | — |
| E02 | snapshot→proposal→validate→reserve→commit/rollback; idempotency, stale, conflict, deterministic ordering | in-memory atomicity only; durable crash recovery is WMS |
| E03 | contact impulse once, effective mass, p/L conservation, proposal vs commit, dedup event | no Chaos runtime |
| E04 | two-capacity closed form, latent ledger, thermal strain work once | — |
| E05 | analytic Archimedes, reaction, moving boundary, mass/p/L | DFSPH hydro NOT_RUN |
| E06 | fine/coarse split/merge ledger, unresolved KE separate | hydrodynamic pressure/reflection NOT_RUN |
| E07 | RC KCL/KVL analytic, Joule integral, one thermal commit, circuit break | — |
| E08 | Lorentz force, zero magnetic work, electric work=KE, reaction, source once | advanced EM models NOT_RUN |
| E09 | free fall, tidal tensor arbitrary orientation, adaptive dt | tilted hydrostatic NOT_RUN |
| E10 | rates 0/0.1/1/5, pair policies A/B, stop/resume, exchange external work, save/load | fictional policy only, not GR; policy OWNER_DECISION_REQUIRED |
| E11 | portal M/t transforms, inverse, crossing once/cooldown, stale topology | continuous fields NOT_RUN |
| E12 | split→heat→deform→assemble→waste, ledger closure, property provenance, impossible rejection | — |
| E13 | functional graph vs physical body, mass/ID preservation, contact control neutrality | — |
| E14 | handoff owner checks, remote production ledger, replay/crash, local clocks, WGS seed, materialize once | WMS/WGS production NOT_RUN |
| E15 | ARS budget/backlog/continuation/stale/fallback/order determinism; SAR observe-only | GPU/RHI and timings NOT_RUN |
| E16 | scoped rune field→motion→contact→damage→fluid/heat→local time→save/restore + production/EM chains | UE gameplay/PIE NOT_RUN; test-only components marked |

## Failure criteria
Any oracle mismatch outside tolerance, unexpected exception, mutation survivor,
or manifest/LF mismatch is FAIL. Independent review is PENDING.
