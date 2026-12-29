# Independent read-only review record — AM-SPH-PHYSICAL-CANDIDATE-1

## Round 1 — candidate 69bcf67edd02205ec119041e483f9cabb4ddea2f

Reviewer: fresh subagent session (`ses_d77aea937ffenIDd4pdXg7lXrz`), read-only; no repo files
modified by reviewer; all rerun outputs confined to temp
`C:/Users/Hasee/AppData/Local/Temp/opencode/am-review-69bc`.

Verdict: **BLOCKED_REVIEW** (offline package reproducible/honest; core policy and research/contract
defects required fixing).

Findings and resolution in remediation commit `377004545ea54cff1089f810b3b72f3162b5c713`:

| ID | Severity | Finding | Resolution |
|---|---|---|---|
| R1-01 | HIGH | C2 mixed policy checked only at Step entry; SEPARATE gap could close mid-substep and compute mixed density/force while returning OK | `Step` now re-evaluates `EvaluateState` on tentative post-integration state before any post density/force/EOS publication; mixed overlap restores last completed substep atomically and returns `MIXED_RESOLUTION_UNSUPPORTED` with conflicts. New T1 mid-step gap-closing test; independent probe later confirmed state restored byte-identically. |
| R1-02 | MED | Resolution classes keyed by `printf` 12g string split H values within 1e-9 tolerance into different classes | Classes now grouped by declared `SameClass` relative tolerance; T1 tolerance case H=1.0 vs 1.0000000005 returns `UNIFORM_INTERACTION_SUPPORTED`. |
| R1-03 | MED | REST research runner never set gravity; T10 matrix missed R0 columns | `research_runner.cpp` sets `GravityMS2=(0,0,-9.8)` (Ug nonzero in traces); added `tools/rest_research_compare.py` + `evidence/rest-research-comparison.json` running R0 bath with baseline viscosity 0.018 (26/27 active, vmax 11.2937 cm/s) and without viscosity (24/27, 221.7507 cm/s), candidate bath 27/27 vmax 0.9486 m/s, L-column 64/64 vmax 1.019 m/s; report corrected. |
| R1-04 | MED | SAR proposal schema checks validated root telemetry instead of embedded proposal; some invalid checks passed for missing root fields | Proposal now validated embedded in valid root telemetry; valid proposal passes schema, all six forbidden/invalid proposals fail schema for their specific constraints (and are refused by semantic model). Test count 15/15. |
| R1-05 | MED/LOW | WMS duplicate-tx conflict test was tautological/dead placeholders `and False`/`or True` | Session model compares canonical live bytes at retry: unchanged -> `UNCHANGED_IDEMPOTENT`, mutated -> `CONFLICT_TX_ID` (tested byte-conflict); dead code removed. |
| R1-06 | LOW | Manifest candidate/review null; summary head stale; WMS fixture path; material evidence missing raw hash | Manifest updated in final docs commit; summary refreshed with explicit worktree head/dirty fields; WMS doc path fixed; material-migration evidence emits both catalog hashes. |

## Round 2 — remediation candidate 377004545ea54cff1089f810b3b72f3162b5c713

Reviewer: fresh subagent session (`ses_d77aa0187ffeSjvoGOs7vDHbB7`), read-only; no repo files
modified by reviewer; outputs in `C:/Users/Hasee/AppData/Local/Temp/opencode/review-37700454`.

Verdict: **ACCEPT_WITH_NOTES** — no HIGH/MED findings; all prior findings remediated.

Verified: diff `edf378e7..37700454` only adds files under `Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/`;
no production edits; SPEC sha256 unchanged; C2 mid-step policy refusal atomic (independent probe:
after one completed substep `MIXED_RESOLUTION_UNSUPPORTED`, `Substeps=1`, `RefusedSubstep=1`,
conflict d=0.0744/maxH=0.08, state equals reference single-substep state; first-substep refusal
leaves input unchanged); tolerance grouping passes; REST evidence has gravity/Ug nonzero and both
R0 viscosity/no-viscosity columns; SAR embed validation specific; WMS conflict real; all offline
reruns exit 0 and reproduce committed evidence JSON.

### LOW notes from Round 2 (non-blocking, disposition)

1. `tools/ars_contract_check.py` retains harmless no-op `pass` blocks (dead code; semantics
   unaffected) — documented, not changed after freeze to preserve exact reviewed candidate.
2. SPF pin bookkeeping: candidate SPEC/manifest pins `d737d47a...`; external SPF repo head moved to
   `37e777aeda037f182b985b2f0f29a46fe9edd7f3` while evidence scripts archived `HEAD`; committed
   `evidence/spf-parity.json` records archived head `37e777ae...`. The C1/C2 source blobs
   (`e3412e69b594c84c55bdd3d1502d9a6e940bcb27` mixed, `774ea384b5789c555b33d371d10d33aa822518be`
   uniform), docs and material CSV blob/hash are identical at both commits (verified independently),
   so parity content is valid for pinned `d737d47a...`; recorded as known bookkeeping note (future
   script hardening: pin constants/hard assertions, separate gate).
3. `candidate/research_runner.cpp` comment says perturbation `1e-4 m`; code/docs/evidence use
   `1e-3 m` — comment-only inaccuracy, behavior/evidence correct; documented.
4. Documentation attribution/wording notes (implementation commit should include remediation
   `37700454`; "before density/force" wording should say post-substep density/EOS publication) —
   corrected in the final docs/evidence commit (this file's commit).

## Verdict for handoff

Candidate `377004545ea54cff1089f810b3b72f3162b5c713` is independently reviewed
**ACCEPT_WITH_NOTES**. This is not owner acceptance and does not authorize production stepping.
