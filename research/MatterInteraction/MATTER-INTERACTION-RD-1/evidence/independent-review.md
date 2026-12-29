# Independent read-only review — candidate `1c234eb5`

Reviewer: independent fresh subagent session `ses_d5845c742ffeuCgrRsqte4yGFP` (general agent),
read-only instruction; it did not edit files, stage/commit/push, run UE/UBT/GPU, or grant owner
acceptance. Reviewed frozen candidate commit
`1c234eb5` on branch `terralab/matter-interaction-rd-1` (baseline
`edf378e7f6949f5e3a51b5ea863ffaf34461367d`).

## Verdict

**`ACCEPT_WITH_NOTES`** — no HIGH-severity blocker; offline R&D handoff materially complete and
internally reproducible; non-blocking methodology/documentation notes recorded. Gate E
`PARTIAL / REVIEW_PENDING` was judged appropriate at review time; owner acceptance not granted.

## Reviewer verified facts

- `git diff --name-only edf378e7..HEAD` contains only files under `Game/docs/MATTER-INTERACTION-RD-1/`;
  no production `Source/Config/Content/Game.Build.cs/.uproject` changes.
- Gate A pins/licenses and local API citations substantially supported; minor H_J/kg shorthand
  corrected to `InternalEnergy_J` / `EnthalpyJPerKgAtTemperature`.
- `scripts/verify_manifest.py` PASS (41 entries at candidate), independently checked all blobs,
  manifest excludes itself and includes hidden `.gitignore`; raw digest matches pre-amendment file.
- Gate D ownership boundaries consistent with local sources; rune-field APIs exist; adapters
  clearly proposals.

## Findings and resolutions in follow-up candidate

| ID | Severity | Finding | Resolution |
|---|---|---|---|
| R-01 | MEDIUM | Two of eight "mutations" (`negative_mass_accept`, `stale_event_apply`) aliased negative-control checks rather than executing mutant paths | Added real mutant paths in `src/matter_rd/mutants.py` + `GasChain`/`Reactor` mutation hooks; raw `mutant_controls` shows mutated predicates fail (`nonnegative=false`, `state_hash_unchanged=false`); 8/8 now actual mutant controls |
| R-02 | MEDIUM | Pre-amendment raw run failed E1/E2/E4/E5/E7/E9; changelog only explained CL-02/CL-03 fixture changes | Added `CHANGELOG.md` section "Gate C implementation corrections after first audit run": E1 CN factor 0.5, E2/E9 negative guard, E7 incremental active loop, E3 predicate, E9 check key, E8 note, mutant paths, verifier; criteria unchanged, pre-run retained |
| R-03 | LOW | E2 sweep N=16 spread `2.84e-5` > 1e-9 (main N=8 asserted) | Scope explained in REPORT/raw; species closure passes; note is explicit, no hidden failure |
| R-04 | LOW | E7 prose ratio `0.475/8.8/18.2` differed from raw JSON | Reconciled after final run: raw `main_p50_ratio=0.2799965`, `active_64 p50=4.8501 ms`, `full_64 p50=17.322 ms`; REPORT/matrix updated |
| R-05 | LOW | E3 `no_phase_skip` only checked monotonic rank | Strengthened: requires Solid/Liquid/Gas visited and rank jump <=1; raw shows `phases_seen=["Gas","Liquid","Solid"]`, `max_phase_rank_jump=1` |
| R-06 | LOW | E8 `coarse_temp_error_K=0` is tautological H/C identity | Annotated in raw `coarse_temp_error_note`; REPORT/matrix call it identity and report `refined_gradient_loss_K` as uncertainty |
| R-07 | LOW | E9 lacked explicit `rejection_state_hash_unchanged` check key; gas nonfinite missing | Added check key and gas-path nonfinite test; raw E9 checks all true, hash flags true |
| R-08 | LOW | Manifest verifier preferred index over HEAD and did not check package completeness | `scripts/verify_manifest.py` now defaults to frozen `HEAD` (`--index` optional), checks no unlisted tracked files except `manifest.json`, constant PASS/FAIL output; verified after commit |
| R-09 | INFO | `SPEC.json` SHA not printed in REPORT | REPORT now records SPEC SHA-256 `d1a3d318...`, result digest and exact raw paths |
| R-10 | INFO | `H_J/kg` shorthand not literal member | INTEGRATION_HANDOFF corrected to literal APIs |

No HIGH findings. No owner acceptance is claimed. This file records the read-only review and
the resolution trail; the next commit verifies manifest against frozen `HEAD` and keeps Gate E
`PARTIAL` until owner acceptance.

## Follow-up read-only confirmation — candidate `18f305ca`

Same independent reviewer session `ses_d5845c742ffeuCgrRsqte4yGFP` inspected delta
`1c234eb5..18f305ca` read-only (no file edits, no UE/UBT/GPU, no owner acceptance) and returned
**`ACCEPT_WITH_NOTES` — no HIGH or MEDIUM findings remain; R-01..R-10 materially resolved.**
Confirmed: actual mutant paths/mutant_controls, CHANGELOG implementation disclosure, E7 final
ratio `0.28` (`4.85 vs 17.32 ms`), E3 strengthened phase predicate (`phases_seen` all 3,
`max_phase_rank_jump=1`), E8 identity note, E9 explicit hash + gas nonfinite, manifest verifier
`HEAD` + completeness `RESULT=PASS` (43 entries, zero mismatches), SPEC SHA in REPORT, literal
API names.

Residual LOW traceability notes addressed in the next docs-only commit:
- **R-03 scope wording:** `ACCEPTANCE_MATRIX.json` E2 now explicitly scopes the `1e-9`
  pressure-spread criterion to the main N=8 fixture; N=16 sweep `2.84e-5` is scaling info only.
- **Review/candidate traceability:** matrix now records original candidate `1c234eb5`,
  follow-up candidate `18f305ca`, Gate C code commit `20e99e90` (initial `54eab47d`), and the
  follow-up verdict; this section records the follow-up session result.
- **Frozen `SPEC.md:125` historical text:** left frozen (change-log discipline); current
  matrix/REPORT state the latest review status. Gate E stays `PARTIAL` / owner acceptance pending.
