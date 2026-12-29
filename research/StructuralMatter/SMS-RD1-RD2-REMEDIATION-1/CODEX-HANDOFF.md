# CODEX-HANDOFF.md — SMS-RD1-RD2-REMEDIATION-1

Base RD-2 manifest `cd4ef79000e6faf0c218873d0d374866a318cf06`; branch
`terralab/sms-rd1-rd2-remediation-1`; package `Game/docs/SMS-RD1-RD2-REMEDIATION-1/`.
SPEC freeze commit `282c13455ddc12c3b4bc1999a26ce6583a88c900`. Final content SHA is
`manifest.json:final_sha_content`; manifest commit SHA is reported externally. Status:
`REMEDIATION_CANDIDATE_LOCAL`, `REVIEW_PENDING`; UE/UBT/Editor/Monolith/GPU/RHI/lease
**NOT_RUN**. No production merge/acceptance; no RD-3 edits/acceptance.

## What is verified locally

- Provenance: committed-blob raw/LF counts RD1 22/69 raw, 15/62 LF text, 69/69 worktree;
  RD2 27/75 raw, 19/67 LF text, 75/75 worktree; adversarial clean LF/CRLF, one-byte
  corruption, missing, wrong SHA, binary corruption all caught; baseline deterministic
  diffs 0/0, timing diffs 127/83 separated; isolated temp worktree. Manifest canonical policy:
  committed git blobs raw, text LF-normalized, binary raw only; manifest separate commit.
- Gate B: old RD2 PD area recomputed with SPEC A=0.15: 559.83/472.79/467.84 kJ/m²,
  spread 18.39%, mean +66.7%; new topology/strain-stop PD primary **NOT_REACHED** at
  strain 0.035 (G_f_cut=0, G_f_total secondary budget 500.4/450.0/443.0 kJ/m²).
  FEM exact eps_c new G_f 457.9/440.1/399.2 kJ/m², spread 13.59%, mean +44.1%, FAIL;
  old 461.0/496.2/524.2 preserved. Independent lattice enumeration max rel diff 6.8e-4.
  Gate B objective remains **FAIL**; no winner claimed.
- Gate C: initial-velocity ledger reproduced K0 7235.8588 J, drift -0.03775 J, rel 5.22e-6,
  broken=0 → NOT_REACHED; load sweep 200/300/350 MPa hole first5 near hole; no-hole
  300=0, 350=36 breaks; geom 0.4×0.4 first5 near hole; rot30 0 breaks (NOT_REACHED scope).
  State-based affine patch own-virial u 14.7%, sxx/Eeps 0.9445 → **FAIL preserved**.
  C4e FEM thermoelastic stress rel err first-element .00170 / surface extrap .00239;
  temperature PASS; stress MEASURED. C4d volume-mean only (V1 note 49.3%). F2 temporal
  50-cycle solver PASS; map test separate.
- Gate D: adaptation full hidden 20 FineElement in coarse vs compact 0; resident 72,228 vs
  64,393 B; serialized compact/full ratio 0.536/0.184/0.0505 at N=64/256/1024; 3 seeds;
  observed errors not bounds; crack/no-heal/50 cycles/auto-refine/external pickle mock pass;
  worst-case exact history remains O(N) acknowledged. Hybrid static force/reaction/energy/
  interface checks pass; boundary reflection observed; E4 executable; E2 crack crossing
  BLOCKED; ghost dynamic BLOCKED.
- Gate E: 9 real-code isolated-copy mutations all CAUGHT and changed path executed; computed
  statuses/validator; no hardcoded PASS in new pipeline.
- Gate F: contracts read-only PASS_SCOPED; SAR MEMORY/MB only (step_ms proposal unsupported);
  WMS TT5 Copper/copper only; SPF/AM ownership; PROPERTY_SOURCE_SPLIT open; ARS render-only
  default OFF/NoCollision; existing ARS/WGS schemas separate from proposals; observed heads
  ARS f7a0f5334cdf..., WMS d46865db81fd..., WGS 4da50c0d1ef1... (2026-12-20). No new
  contracts. New logs UTF-8; old candidate docs/logs preserved.
- Gate G: `RD3-IMPACT.md` read-only observed RD-3 head `51b708d01fa02fc25f1c6ddbb5b1da6b23342b49`;
  RD-3 not edited/accepted. `FINDINGS-CLOSURE.json` 28 entries.

## Do not claim

- Do not claim objective fracture PASS, production readiness, UE/GPU measurements, state-based
  affine consistency, ghost dynamics, 2D hybrid crack crossing, AM/SPH bridge.
- Do not claim RD-1/RD-2/RD-3 independent acceptance; do not reuse old review.
- Do not claim arbitrary microstate lossless compression or a priori reconstruction bounds.

## Reproduction

From package dir: `python tools/provenance.py`, `python tools/reproduce_baseline.py`,
`python tools/run_all.py`, `python tools/run_mutations.py`, `python tools/contracts_check.py`,
`python tools/make_closure.py`, `python tools/gen_manifest.py` (manifest generated only after
content commit; commit separately). Fresh independent read-only review required; otherwise
`REVIEW_PENDING`.
