# RD3-IMPACT.md — read-only impact map (RD-3 not edited, not accepted)

Observed read-only worktree `C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-3`,
HEAD `51b708d01fa02fc25f1c6ddbb5b1da6b23342b49` (date 2026-12-20). No files in RD-3 were
edited, run, or accepted by this remediation. RD-3 remains `REVIEW_PENDING`; its own Gate B
FAIL and blockers stay as recorded. This document is a handoff to the RD-3 executor: repeat
the listed checks at RD-3's exact SHA before any acceptance.

RD-3 copies the RD-2 `src/structural_rd` tree and adds `phasefield.py`, `sbpd_pf.py`,
`collapse.py`, `lefm_ref.py`, `sms_core.py`, `rd3_experiments.py`. Direct evidence:
`STRUCTURAL-MATTER-RD-3/SPEC.md` declares base RD-2 `cd4ef790...`; `src/structural_rd/pd2.py`
— copy of old RD-2 `pd2.py` (old A_nom lines 445-446/520-521, old W_ext=0 drift line 451/527,
old initial-velocity lines 541-631); `damage_fem.py:194-195` old `epsc=2Gc/(sigma0 h)`;
`adaptive.py:42,181-204` old FineElement history + post-hoc err_*; `experiments.py:587-589`
old C4e tautology; `rd2_experiments.py:222-228` old tautological lattice `vals.append(Gval)`;
`phasefield.py:11,22` imports `damage_fem` (mesh helper only; own `_D_plane`), `sbpd_pf.py:12-13`
imports old `pd2` (`_cg_dirichlet`), `sms_core.py:16-18` imports contact/hybrid/phase.

| Finding | RD-3 impacted? | Evidence / required repeat |
|---|---|---|
| HIGH-01 manifest/EOL | AFFECTED (provenance layer) | RD-3 `tools/gen_manifest.py:22` raw file sha; `RD2-REPRODUCTION.md` §1 uses raw or LF/CR normalization; implement canonical raw/LF hashes + adversarial checks from this package R-01 before claiming hash PASS |
| HIGH-02 PD A_nominal / overdrive | AFFECTED (copied `pd2.py`) | `src/structural_rd/pd2.py:445-446,520-521` old ligand formula; RD-3 Gate B uses new PF/SBPD (own A_plane), but any bond-based Gate A reproduction/reuse must repeat with SPEC A_nominal=0.15 + topology stop; RD-3 SB-PD `sbpd_pf.py` inherits `pd2` CG only, its own area/energy claims need independent audit |
| HIGH-03 FEM damage eps_c | AFFECTED (copied `damage_fem.py`) | `damage_fem.py:194-195` old formula; RD-3 phasefield imports only mesh helper, so new PF G_f not directly derived from this law, but Gate A/legacy FEM damage numbers and any reuse must re-run exact_epsc/factor experiment |
| HIGH-04 W_ext=0 ledger / initial velocity | AFFECTED (copied `pd2.py`) | `pd2.py:451,527,541-631` old denominator; RD-3 collapse/contact does not use it, but any RD-3 reuse/reproduction of initial-velocity must normalize on E0 and classify NOT_REACHED |
| HIGH-05 state-based affine patch | AFFECTED/UNKNOWN | old `pd2.py` state-based solver copied; RD-3 `sbpd_pf.py` is new AT2 on particle graph, not the same linear solver; recheck affine patch, own virial stress, rigid motion, force balance at RD-3 exact SHA before claiming state-based consistency |
| HIGH-06 RD1 C4e stress tautology | AFFECTED (copied `experiments.py`) | `experiments.py:587-589` exact old sigma=oracle; RD-3 does not report C4e in main Gate B but Gate A/reuse inherits it; replace with independent FEM thermoelastic check (this package C_c4e_fixed) |
| HIGH-07 calibration lattice tautology | AFFECTED (copied `rd2_experiments.py`) | `rd2_experiments.py:222-228` old `vals.append(Gval)` inside unused shift loop; RD-3 Gate A cites RD-2 calibration/audit; repeat independent enumeration from this package before claiming calibration verification |
| MED-01 hardcoded PASS | AFFECTED | RD-3 `rd3_experiments.py:119,138,196` literal PASS for audit/LEFM/measurement-style records; run computed-criterion validator as in this package Gate E; do not treat exit 0 as pass |
| MED-02 adaptation hidden O(N)/bounds | AFFECTED | RD-3 `adaptive.py:42,181-204` old members list and post-hoc err_*; RD-3 D1 reports storage 4416 B but must measure resident/peak/serialized/I/O with compact history and include every invariant in verdict; our compact implementation is not inherited automatically |
| MED-03 D2 load/SPEC/no-hole sensitivity | PARTIAL/UNKNOWN | RD-3 D3 collapse/contact and B cavity/no-hole use own phasefield/SBPD parameters; no-hole/cavity results must be repeated across load margin (300/350 MPa style) and orientation/geometry; RD-3 SPEC A_plane definition is explicit, do not assume old D2 PASS transfers |
| MED-04 mutation quality | UNKNOWN/AFFECTED | RD-3 tests M13-M18 (`tests/test_rd3.py:82-177`) need independent review for real-code vs dict edits; use our isolated-copy mutation harness pattern; M6-M12 old tests remain preserved |
| MED-05 Gate E coverage/gating | AFFECTED | RD-3 copied old `hybrid.py`, `adaptive.py`, `phase.py`; RD-3 Gate C hybrid BLOCKED is consistent; E1 uniform force/reaction/reflection/E4 executable oracle and D4 plastic_abs must be repeated at RD-3 SHA |
| MED-06 contract wording | AFFECTED | RD-3 `CONTRACT-DELTA.md:16` lists SAR `step_ms` under MB/ms supported wording; current SAR accepts MEMORY/MB only (master preflight); mark step_ms/time/work proposal-unsupported and observed heads as in R-11 |
| LOW-01 numeric/doc mismatches | UNKNOWN | Recheck RD-3 REPORT/CONVERGENCE numbers against raw JSON (e.g. N/dof, reaction errors, accuracy units, placeholders) at its exact SHA |
| LOW-02 exploratory raw evidence | UNKNOWN | RD-3 has own results; inherited RD1/V1-V5 prose-only historical evidence remains prose-only; do not fabricate; label any new rerun NEW_REPRODUCTION with SHA/conditions |
| LOW-03 UTF-16LE logs | AFFECTED | RD-3 `results/run_log.txt` begins UTF-16LE BOM (verified read-only); new logs must be UTF-8 |
| R01–R12 remediation | NOT INHERITED | Fixes in `SMS-RD1-RD2-REMEDIATION-1` do not edit RD-3; RD-3 executor must cherry-pick/port consciously and re-run at RD-3 exact content SHA; no RD-3 acceptance is granted here |

**RD-3 handoff:** keep own Gate B FAIL and blocked items; port only after owner decision, with a
new RD-3 SPEC amendment commit and old/new results. Required minimum repeat before any RD-3
acceptance: canonical provenance, exact A_nominal/topology/stop PD if used, exact FEM damage law
if used, own-virial state-based patch, independent lattice enumeration, adaptive memory/compact
history verdict, real-code mutations, contract wording, numeric correction, UTF-8 logs.
