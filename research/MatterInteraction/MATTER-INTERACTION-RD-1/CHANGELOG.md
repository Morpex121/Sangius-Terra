# Change log — MATTER-INTERACTION-RD-1

## Gate B freeze

- `SPEC.json` / `SPEC.md` frozen before any Gate C prototype code or results.
- Change log entries:
  - **CL-01 (2026-12-24, before any Gate C code/result):** E5 duration `steps` 2000 -> 20000
    (40 s -> 400 s). Reason: dimensional estimate `C/G ~ 16 s` per cell means 40 s cannot reach
    cell 11. PASS criteria unchanged; not fitted to results.
  - **CL-02 (2026-12-24, after first Gate C audit run):** E2 `t_s` 120 -> 1200 s. Reason: the
    chain slowest analytical mode `lambda ~ 0.038 1/s` gives ~2% spread at 120 s by physics;
    criterion 1e-9 unchanged, duration corrected. Pre-amendment raw run retained at
    `raw/gate-c-results-pre-cl02-cl03.json`.
  - **CL-03 (2026-12-24, after first Gate C audit run):** E4 fixture molar masses corrected to
    element-consistent values (CH4 16.043, CO2 44.009, N2 28.014; O2/H2O unchanged). Reason:
    rounded values broke stoichiometric mass closure at 1.4e-5; criterion 1e-12 unchanged.
    Pre-amendment raw run retained at `raw/gate-c-results-pre-cl02-cl03.json`.
- Subsequent changes to criteria require an explicit entry here and in `SPEC.json.change_log`,
  with reason and evidence; criteria are not fitted to observed results.

## Gate C implementation corrections after first audit run (criteria unchanged)

First Gate C audit run is preserved at `raw/gate-c-results-pre-cl02-cl03.json`. Besides fixture
amendments CL-02/CL-03, the following implementation defects were fixed before the accepted
Gate C run; no PASS criterion was weakened or changed:

- **E1:** Crank-Nicolson matrix used `C/dt + sum(G)` instead of `C/dt + 0.5*sum(G)` on the
  diagonal and `C/dt - sum(G)` instead of `C/dt - 0.5*sum(G)` on RHS, causing excess decay and
  drift ~1.0; coefficient factor corrected to 0.5.
- **E2/E9:** `GasChain.inject` rejected only overdrafts (target < 0) instead of any negative
  injection amount; now any `delta_mol < 0` raises typed `NEGATIVE_MASS` and leaves state hash
  unchanged. Added gas-path nonfinite rejection check.
- **E7:** active-step implementation scanned/rebuilt all nodes and edges per step, so p50 ratio
  failed (1.055); replaced with an incremental active-node/edge loop (precomputed adjacency,
  touched-node delta), making exact active-vs-full result unchanged and p50 ratio ~0.28.
- **E3:** `no_phase_skip` now also requires all Solid/Liquid/Gas phases visited and rank jump
  <=1, not only monotonic rank.
- **E9:** explicit `rejection_state_hash_unchanged` check key surfaced from per-case flags.
- **E8:** raw `coarse_temp_error_K` annotated as an `H/C` weighted-mean identity, not an
  accuracy metric; `refined_gradient_loss_K` is the reported uncertainty.
- **Mutations:** added real mutant paths (`src/matter_rd/mutants.py`): `negative_mass_accept`
  bypasses the negative guard and fails the nonnegativity predicate; `stale_event_apply`
  bypasses generation validation and fails the state-hash-unchanged predicate. All 8 mutation
  controls now exercise a mutant path rather than aliasing negative-control checks.
- **Manifest verifier:** default source is now frozen `HEAD` (not index), package completeness
  checks no unlisted tracked files (except `manifest.json`), and output is a constant PASS/FAIL
  line so the verification log is itself hash-stabilizable.

## Gate A

- Primary sources, license matrix, preflight baseline and project source map recorded.
