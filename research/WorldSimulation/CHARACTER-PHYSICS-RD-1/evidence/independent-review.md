# Independent read-only review log — CHARACTER-PHYSICS-RD-1

Review is read-only; no file was modified by the reviewer. Owner acceptance is separate and is
not implied by any verdict here.

## Review #1 — frozen candidate `f7c52ec4d3286475e3ce4866ec36e4ae4525f266`

**VERDICT: REJECT** (blocking findings in Gate C evidence/model).

Findings recorded verbatim in summary:

- HIGH: S7 two-body gravity acceleration missing mass factors (`a1 = G*Δr/d³`, `a2 = -a1`):
  non-zero COM force and wrong relative acceleration; criteria passed only due tiny ambient G.
- HIGH: hardcoded/tautological checks: S5 kinematic push error literal; S10 wall kinematic
  ledger literal; S10 `wall_run` assigned `x=0,vx=0,N=F_in` without updating penetration.
- HIGH: S11 m10 only checked a normal dash impulse is non-zero; did not run a mutation omitting
  the source event; mutation description overstated.
- MEDIUM: S6 reverse transition checks tautological by construction.
- MEDIUM: S2 IK targets had duplicate and no genuine unreachable; static hold initialized exactly
  at target with exact feedforward.
- LOW: caveats/absence of this review file; S9 p95 from total-run averages not per-step.
- CONFIRMED: scope diff clean (only package docs changed); manifest 22 files verified; Gate B
  freeze order and pre-implementation changelog valid; Gate A/D claims/symbols confirmed.

### Response to review #1 (fixes applied; no frozen criterion changed)

- S7: corrected Newtonian mutual acceleration with `m2`/`m1` factors; added relative-acceleration
  oracle check vs `v_rel²/r0`; COM drift `2.17e-19`, energy rel `8.07e-14`, relative accel error
  `1.61e-16`.
- S5/S10: kinematic push and wall kinematic ledger now computed by explicit kinematic models
  (finite-difference prescribed trajectory), not literals. `wall_run` is a 2D sequential-impulse
  contact solve computing solved N/friction from trial normal velocity; pre-projection trial
  violation (`2.78e-4 m`) disclosed in raw and docs.
- S11: standalone `dash_without_source_ledger()` mutation added: actual `840 N*s` vs ledger `0`;
  m9 explicit energy-ledger error `222.35 J`. Description clarified as negative controls.
- S6: forward missing-pose-capture mutation and reverse missing-pose-capture / injected-visual-
  impulse mutations added; authoritative momentum measured over integrated blend steps.
- S2: 8 distinct IK targets including far `(0.9,0)` and near `(0.01,0)` genuine unreachable
  (2 clamped); static hold starts offset `(0.15,-0.10) rad` and rejects transient to final error
  `6.66e-16 rad` (max transient `0.1463 rad` disclosed).
- S9: individual per-step timing samples (300 steps × 7 repeats = 2100 per N), p50/p95 from
  step samples; exponent `0.978`, numbers updated in docs.
- Unit tests extended to 17, including new mutation/oracle tests.

## Review #2 — revised candidate `78d1fc316d4eac70398de9d62a89995afe420b46`

**VERDICT: ACCEPT_WITH_NOTES** (read-only re-review; no files modified).

Confirmed fixes:
- S7: correct `m2`/`m1` acceleration factors; COM drift `2.17e-19`, energy rel `8.07e-14`,
  relative-accel oracle error `1.61e-16`.
- S5/S10: `wall_run` solves normal contact from trial velocity (N=`1200 N`, friction ratio
  `0.738` computed, post-solve penetration 0, pre-projection violation `2.78e-4 m` disclosed);
  kinematic wall required force finite-differenced (`885.75 N`) vs zero contact ledger; kinematic
  push error `20 N*s`. Inherent negative-control definitions disclosed as such.
- S11: m10 standalone `dash_without_source_ledger()` (`840 N*s` actual vs `0` ledger); m9 explicit
  missing energy-ledger error `222.35 J`; GATE-C note 4 clarifies m1–m9 reuse parent negative
  controls and m10 is standalone.
- S6: negative controls meaningful (pose offset, reverse missing capture `0.15 m`, injected
  visual-blend impulse `125 kg*m/s` detected); good path measured over integrated steps.
- S2: 8 distinct targets with `clamped_count==2` (`(0.9,0)` far, `(0.01,0)` near); static hold
  offset `(0.15,-0.10)` rad, max transient `0.1463 rad`, final error `6.66e-16 rad`, torque error
  `~1.8e-15 N*m`.
- S9: 2100 per-step samples/N; p50/p95 from individual step timings; exponent `0.978`.
- Package: only package files changed; `SPEC.json` untouched since freeze correction; manifest
  independently verified (23 files, sha256+blob+size match, no extras/missing); raw criteria
  independently recomputed 77/77 pass; ACCEPTANCE_MATRIX matches raw; 17/17 unittest OK.

Non-blocking notes (both docs-only; fixed in the docs-only evidence commit after this review):
- LOW: `GATE-C.md` still showed S9 exponent `1.005` in one row and old p95 wording; fixed to
  `0.978` and individual per-step timing samples.
- LOW: `REPORT.md` cited pre-correction SPEC hash `72405e83…`; clarified base frozen hash
  `72405e83…` vs current corrected hash `b735867…`.

Owner acceptance remains separate and is not claimed by this review or package.
