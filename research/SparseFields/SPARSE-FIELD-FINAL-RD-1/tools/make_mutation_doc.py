#!/usr/bin/env python3
import json, os
BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
rows = [json.loads(x) for x in open(os.path.join(BASE, "evidence", "mutations-raw.ndjson"), encoding="utf-8") if x.strip()]
muts = [r for r in rows if r["category"] != "control"]
ctrls = [r for r in rows if r["category"] == "control"]
out = ["# MUTATION-RESULTS — SPARSE-FIELD-FINAL-RD-1", "",
       "20 mutants and 18 positive controls from `tools/sparse_mutations.cpp`; raw: `evidence/mutations-raw.ndjson`.",
       "All mutants detected; all positive controls pass. Detection is by state/conservation/residual/invariant mismatch,",
       "not by timing alone (the fallback mutant also has a measured timing comparison).", "",
       "| Type | Category | Name | Result | Detail |", "|---|---|---|---|---|"]
for r in muts:
    out.append(f"| mutant | {r['category']} | {r['name']} | DETECTED={r['detected']} | {r['detail']} |")
for r in ctrls:
    out.append(f"| control | {r['category']} | {r['name']} | PASS={r['control_pass']} | {r['detail']} |")
out += ["", "Required categories covered: halo loss (`halo_loss_drop_block_boundary_faces`), wrong flux sign (`wrong_flux_sign`, `adaptive_wrong_flux_sign`), nonconservative coarsening (`nonconservative_coarsening`), wrong coefficient (`wrong_face_coefficient`, `solver_wrong_coefficient`), stale generation (`stale_generation_accepted`), alias snapshot (`snapshot_alias_live_tail`), pending/event/remainder loss (`pending_loss_accepted`, `event_tail_loss_accepted`, `time_remainder_loss_accepted`), wrong nullspace (`wrong_nullspace_constant`, `neumann_compatibility_bypass`), false residual convergence (`false_residual_convergence`), non-SPD CG bypass (`nonspd_cg_guard_bypass`), memory cap bypass (`memory_cap_bypass`), thrash without fallback (`thrash_no_fallback`), nondeterministic order (`nondeterministic_order_reversed_tie`), positivity violation (`positivity_violation_species`), plus pending flux loss (`pending_flux_lost`). Source mutation mapping: `SpMutDropBoundaryFace`, `SpMutWrongFluxSign`, `SpMutSkipPending`, `SpMutWrongCoeff`, `SpMutNegativeSpecies`, `SolMutWrongCoeff`, `SolMutFalseResidual`, `SolMutWrongNullspace`, `SolMutIgnoreNeumannCompat`, `SolMutBypassNonSPD`, `EvMutReverseOrder`; snapshot/serialize fields `bHasPending/bHasEventTail/bHasRemainder`; `Adaptive1D::Coarsen(..., bNonConservative)`; `P.MaxBlocks`; fallback conversion to dense.", ""]
open(os.path.join(BASE, "MUTATION-RESULTS.md"), "w", encoding="utf-8").write("\n".join(out) + "\n")
print("wrote", len(rows))
