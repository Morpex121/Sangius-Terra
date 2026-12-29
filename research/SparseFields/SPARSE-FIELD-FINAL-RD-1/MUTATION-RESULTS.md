# MUTATION-RESULTS — SPARSE-FIELD-FINAL-RD-1

20 mutants and 18 positive controls from `tools/sparse_mutations.cpp`; raw: `evidence/mutations-raw.ndjson`.
All mutants detected; all positive controls pass. Detection is by state/conservation/residual/invariant mismatch,
not by timing alone (the fallback mutant also has a measured timing comparison).

| Type | Category | Name | Result | Detail |
|---|---|---|---|---|
| mutant | sparse_field | halo_loss_drop_block_boundary_faces | DETECTED=True | cross_block_face_exchange_dropped |
| mutant | sparse_field | wrong_flux_sign | DETECTED=True | flux_direction_reversed |
| mutant | time_bridge | pending_flux_lost | DETECTED=True | non_due_endpoint_pending_discarded |
| mutant | sparse_field | wrong_face_coefficient | DETECTED=True | constant_k_instead_of_harmonic_variable_k |
| mutant | physics | positivity_violation_species | DETECTED=True | over_decay_drives_species_negative |
| mutant | adaptive_resolution | nonconservative_coarsening | DETECTED=True | parent_takes_left_child_only |
| mutant | adaptive_resolution | adaptive_wrong_flux_sign | DETECTED=True | diffusion_flux_sign_reversed |
| mutant | solver | false_residual_convergence | DETECTED=True | reports_converged_while_true_residual_large |
| mutant | solver | solver_wrong_coefficient | DETECTED=True | operator_k_forced_to_1 |
| mutant | solver | wrong_nullspace_constant | DETECTED=True | solution_shifted_by_nonzero_constant |
| mutant | solver | neumann_compatibility_bypass | DETECTED=True | incompatible_rhs_not_rejected |
| mutant | solver | nonspd_cg_guard_bypass | DETECTED=True | cg_runs_on_non_symmetric_operator |
| mutant | snapshot | stale_generation_accepted | DETECTED=True | mutated_accepts_old_generation |
| mutant | snapshot | snapshot_alias_live_tail | DETECTED=True | restored_queue_aliases_live_tail |
| mutant | snapshot | pending_loss_accepted | DETECTED=True | mutated_store_restores_zero_pending |
| mutant | snapshot | event_tail_loss_accepted | DETECTED=True | mutated_restore_drops_pending_events |
| mutant | snapshot | time_remainder_loss_accepted | DETECTED=True | mutated_restore_zeroes_remainder |
| mutant | memory | memory_cap_bypass | DETECTED=True | cap_ignored_12_blocks_present |
| mutant | order | nondeterministic_order_reversed_tie | DETECTED=True | same_due_priority_ties_reversed |
| mutant | adverse | thrash_no_fallback | DETECTED=True | thrash_without_fallback_slower |
| control | control | control_sparse_thermal | PASS=True | sparse_block_control_conserves_energy |
| control | control | control_multirate_pending | PASS=True | cross_level_pending_conserved |
| control | control | control_variable_k_interface | PASS=True | harmonic_conductance_control |
| control | control | control_species_positivity | PASS=True | exact_exponential_reaction_positive |
| control | control | control_adaptive_refine_coarsen | PASS=True | conservative_restriction_prolongation |
| control | control | control_cg_spd_residual_and_error | PASS=True | cg_spd_manufactured_solution |
| control | control | control_solver_contrast_coeff | PASS=True | variable_k_spd_cg |
| control | control | control_neumann_compatible | PASS=True | zero_mean_rhs_neumann_spd |
| control | control | control_neumann_incompatible_rejected | PASS=True | nonzero_mean_rhs_rejected |
| control | control | control_nonspd_cg_rejected | PASS=True | cg_guard_refuses_non_symmetric |
| control | control | control_snapshot_pending_tail_remainder | PASS=True | roundtrip_restores_pending_event_tail_remainder |
| control | control | control_stale_generation_rejected | PASS=True | normal_rejects_old_generation |
| control | control | control_missing_pending_rejected | PASS=True | normal_rejects_missing_pending |
| control | control | control_missing_event_tail_rejected | PASS=True | normal_rejects_missing_event_tail |
| control | control | control_missing_remainder_rejected | PASS=True | normal_rejects_missing_time_remainder |
| control | control | control_memory_cap | PASS=True | MaxBlocks4_rejects_extra8 |
| control | control | control_deterministic_order | PASS=True | queue_tie_order_control |
| control | control | control_thrash_fallback | PASS=True | fallback_triggers_and_is_faster |

Required categories covered: halo loss (`halo_loss_drop_block_boundary_faces`), wrong flux sign (`wrong_flux_sign`, `adaptive_wrong_flux_sign`), nonconservative coarsening (`nonconservative_coarsening`), wrong coefficient (`wrong_face_coefficient`, `solver_wrong_coefficient`), stale generation (`stale_generation_accepted`), alias snapshot (`snapshot_alias_live_tail`), pending/event/remainder loss (`pending_loss_accepted`, `event_tail_loss_accepted`, `time_remainder_loss_accepted`), wrong nullspace (`wrong_nullspace_constant`, `neumann_compatibility_bypass`), false residual convergence (`false_residual_convergence`), non-SPD CG bypass (`nonspd_cg_guard_bypass`), memory cap bypass (`memory_cap_bypass`), thrash without fallback (`thrash_no_fallback`), nondeterministic order (`nondeterministic_order_reversed_tie`), positivity violation (`positivity_violation_species`), plus pending flux loss (`pending_flux_lost`). Source mutation mapping: `SpMutDropBoundaryFace`, `SpMutWrongFluxSign`, `SpMutSkipPending`, `SpMutWrongCoeff`, `SpMutNegativeSpecies`, `SolMutWrongCoeff`, `SolMutFalseResidual`, `SolMutWrongNullspace`, `SolMutIgnoreNeumannCompat`, `SolMutBypassNonSPD`, `EvMutReverseOrder`; snapshot/serialize fields `bHasPending/bHasEventTail/bHasRemainder`; `Adaptive1D::Coarsen(..., bNonConservative)`; `P.MaxBlocks`; fallback conversion to dense.

