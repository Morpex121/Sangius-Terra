# ENERGY_LEDGER — D3 contract

One ledger per committed system boundary. Implementation:
`src/cpp/CrossSystemLedger.h` (`FEnergyLedger`), harness `tests/harness/core.py`
(`EnergyLedger`). Subsystem-local DTOs (`FSmsLedger`, `FTransferLedger`,
`FJouleEvent`, `FLedger`) stay private and publish into this ledger.

## Fields
- opening: energy J, momentum kg·m/s, angular momentum kg·m²/s about an explicit
  point, charge C.
- flows: `source`, `sink`, `paired_transfer`, `field_work`.
- categories: `mechanical`, `thermal`, `chemical`, `em`.
- buckets kept separate: `physical_loss`, `numerical_residual`,
  `unresolved_energy` (LOD/coarse-graining), `external_work` (including rune
  sources and fictional clock/portal external work).
- paired transfer records equal and opposite sides; paired sum closes to zero.

## Closure
`E_end = E_start + external_work − physical_loss + numerical_residual + unresolved_energy`.
Closure tolerance per scenario (`1e-6 J` default). Numerical residual is never
converted to heat. Momentum and angular momentum about a stated point are
accepted/committed separately with equal/opposite impulses.

## Anti-double-counting rules
- Contact impulse applied once per contact event id (E03).
- Joule energy committed exactly once per event id; thermal state updated once
  (E07, `CommitJouleHeatOnce`).
- Field work recorded by one owner only; clock/portal external work is explicit
  and must not be re-counted by another subsystem (E10, E11).
- Rune field contributions enter through explicit field work/source entries,
  never as free energy creation under the name of physics (E16).
- Unresolved KE from fine→coarse merge is recorded as `unresolved_energy`, not
  as numerical residual or heat (E06).
- External rune sources: explicit ledger source; no hidden free energy.

## Verified
E04 latent/sensible ledger, E06 unresolved KE 16.8 J separate, E07 source =
capacitor + Joule with one thermal commit, E08 work = KE once, E10 external work
recorded for rate mismatch, E12 mass/species/energy closure. Mutation M02
double heat and M08 missing external work are killed.
