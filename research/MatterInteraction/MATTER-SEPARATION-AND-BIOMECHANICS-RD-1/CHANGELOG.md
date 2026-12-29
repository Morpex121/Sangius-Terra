# CHANGELOG — MATTER-SEPARATION-AND-BIOMECHANICS-RD-1

## SPEC V1 (frozen 2026-12-24, commit `a0cba578f2118c36b43155dc45232d0a1dbf3a23`)

Created `SPEC.md`/`SPEC.json` V1 before any `src/` implementation, with equations,
units, fixtures, tolerances, PASS/FAIL criteria, oracles and scope. Seed `20261224`.
No criterion was changed after results existed.

### Implementation clarifications (criteria unchanged)

- **F01 rigid-rotation check**: linear Q4 elasticity represents infinitesimal rigid
  rotations exactly (`u = θ W x`, `W=[[0,-1],[1,0]]`). A finite-angle field `(R-I)x`
  contains O(θ²) strain that linear elements cannot reproduce; using it would test
  geometric nonlinearity, not objectivity. Criterion threshold unchanged (`≤1e-12`),
  measured ratio 4.69e-14.
- **F03 local relabel**: after an edge cut the side not containing the old canonical
  label receives the new min-id label; earlier naive relabel could merge label classes.
  Fix is in implementation, oracle criteria unchanged (0 mismatches vs full/union-find).
- **F05 frame validation**: centroid-moment validation transforms parent centroid by
  the frame rotation+boost when a frame variant is tested; no tolerance change.
- **F06 scoped analogue**: coarse triangulated lattice SENT (`dx=0.10/0.075/0.05 m`)
  is explicitly labelled CHANGED_MODEL analogue of prior E3 (`.04/.025/.02` grids not
  re-run); notch line offset `+0.3dx` to avoid isolated slit-line DOFs. Result is
  honest **FAIL** (G_f_nom 330.0/369.2/347.4 kJ/m² vs Gc 300; spread 11.2%; max dev
  23.1%; through-crack false; solver_limit true at 8×8/12×12). E3 remains
  FAIL/open blocker; no post-hoc area normalization.
- **F09 momentum fixture**: added a rigid drift velocity so linear momentum is
  non-zero and conservation/mutation M08 are meaningful; criteria unchanged.
- **F13 mutations**: M05 mutates removal of both support and resource structural checks
  in `available` (single support-check bypass was still caught by the resource check
  and therefore not a valid mutant); M08 mutates the unique coarsen momentum field;
  M10 mutates both relabel branches. 12/12 real source mutations CAUGHT.

No SPEC V2. No production files, build files, configs, content or other branches were
modified. No merge/push.
