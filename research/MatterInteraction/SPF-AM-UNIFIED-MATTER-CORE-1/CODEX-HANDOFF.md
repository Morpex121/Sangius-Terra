# CODEX-HANDOFF — SPF-AM-UNIFIED-MATTER-CORE-1

Status: **`RESEARCH_PASS_SCOPED / REVIEW_PENDING`**. Not production acceptance, not UE-verified, not contract-ratified. Do not enable production SPH stepping, do not merge foreign branches, do not rewrite WMS tree IDs.

## 1. Where things are

- Package: `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/` (in worktree `C:/Users/Hasee/Desktop/projekt/Game-UnifiedMatterCore`, branch `terralab/spf-am-unified-matter-core-1`).
- Baseline: master `edf378e7f6949f5e3a51b5ea863ffaf34461367d`. Frozen SPEC commit `4ded723fab83da829b8a3f2b9662e8a154a02635` (pre-implementation). Content/manifest/handoff commit SHAs are recorded in `HANDOFF-COMMIT.txt` and `manifest.json` (`content_sha`, file hashes).
- Only package files changed (`git diff --stat edf378e7..HEAD -- Game/Source Game/Config Game/Content` is empty). No UE/UBT/Editor/RHI/GPU/Monolith run. Foreign worktrees untouched.

## 2. Offline reproduce (safe now, no UE slot)

```powershell
Set-Location Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1
python tools\run_all.py                 # expected exit 0; rewrites evidence/*.json and summary.json
python -m unittest discover -s tests -v # expected exit 0
```
Environment: Python 3.14.7 stdlib + psutil 7.2.2 (bench memory); clang++ 17+ at `C:\Program Files\LLVM\bin\clang++.exe`; SPF external repo at `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` (pin `f57118e...`; module sha256 `3e38b06e...`). Exit codes: run_all 0 iff every gate PASS_SCOPED; gate scripts 0 on completion, verdict inside JSON; gate_g returns nonzero if clang compile/parity fails. See `REPRODUCE.md`.

## 3. What Codex should read first

1. `REPORT.md` (RU, gate verdicts + owner decisions + Alpha14 minimal list).
2. `SPEC.md` / `SPEC.json` (frozen criteria/holdout) and `evidence/summary.json`.
3. `PROPERTY-SOURCE-SPLIT.md`, `AUTHORITY-MATRIX.csv` (owner-gated property/init issues).
4. `STATE-CONTRACT-CANDIDATE.md` (EXISTING / PROPOSED / BLOCKED; `mc.state.v1` candidate).
5. `RUNE-CAUSE-MATRIX.csv`, `evidence/gate-e.json` (Fehu/Isa/Raidho parity + R2 observation explanation: 11Q chain vs 1Q1Q separate casts; R2 is observation not law).
6. `evidence/gate-c.json`, `gate-d.json`, `gate-g.json` (numbers, separation reuse, parity/bench/mutations).
7. `OPEN-BLOCKERS.json` and `manifest.json` (hashes raw/LF + git blob; manifest commit note).

## 4. Reuse / integration constraints

- Reused existing SPF matter separation core (`spf.matter_separation`, pinned) — no duplicate geometry core; merge/join/MCS/tombstone/transaction are prototype additions only.
- Existing Game APIs were not modified. Proposed `mc.state.v1` is a candidate, no self-ratification; single-owner transaction tests pass only in prototype.
- SPF property catalog/CSV approved as target authority by AM-SPH freeze decision; migration not implemented here. Water split and legacy lazy-init defect remain owner decisions.
- AM/SPF/SAR/ARS/SMS/WGS/WMS statuses must stay as pinned: AM-SPH frozen with open blockers + production SPH stepping OFF; SAR observe-only `SAR_SCHEMA_MATCH=false`, `actuator_grant=NONE`; ARS representation only/open blockers; SMS `REVIEW_PENDING` Gate B/C FAIL, solver not selected; WGS TEST_ONLY candidate; WMS `WMS_INTEGRATION_READY_BLOCKED`, confirmed scope only.
- External R2/R3 observations are from Codex worktree `Game-CentralIntegration` @ `7abb51be` read-only (report/ORDER-INPUT hashes recorded in `evidence/gate-ab.json`); baseline `edf378e7` does not contain them. Do not merge that worktree from here.
- R2 numbers: 1 kg water 293→260.17572→293 K; 11Q=queue [Fehu,Fehu] one cast=375.06073 K Gas; 1Q1Q=two separate Fehu casts=358.64856 K Liquid; from ice 342.23645 K; Fehu/Raidho 342.23642 vs Raidho/Fehu 335.67157; token Q=cast key per external ORDER-INPUT.

## 5. Next steps (separate owner/UE gates)

1. Owner decisions: Water property authority/variant + legacy migration; Copper `t_boil`; initialization/refusal contract; state contract ratification; WMS water provider/quiescence; SPH bundle; ARS/SAR read-only bridges; SMS stays REVIEW_PENDING.
2. Under explicit UE slot/lease: build `GameEditor`, add UE tests for property/init fixes (no assert weakening), re-baseline AM/SPH candidate; keep production stepping OFF until owner decision.
3. Independent read-only review of exact final commit (status stays `REVIEW_PENDING` until external review; self-review not independent).
4. Rollback: remove `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/` to return to baseline `edf378e7`; future features default OFF, atomic, never roll back WMS newer revision/tombstone.
