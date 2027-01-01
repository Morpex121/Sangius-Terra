# PUBLICATION-REPORT — TerraLab technical mirror (2027-01-01)

## Identity

- Repository: https://github.com/Morpex121/Sangius-Terra
- Branch: `cloud-lab` (fast-forward update; history preserved; `master` unchanged)
- Previous mirror commit: `f132c645b7267795a6d0b3a5455479fab439d946`
- DeepSeek source worktree: `C:\Users\Hasee\Desktop\projekt\Game-DeepSeek`
- DeepSeek source branch: `terralab/deepseek-integration-01`
- DeepSeek source commit: `7686d82fb19262e3f4fbbc24ca475987e31cfcb2`
- Previous production baseline: `1ef838b7f3d6ef8d5c07f0bad166cf97290baa70`
- Mirror publication commit: recorded in owner publication receipt / branch HEAD after push
- Generated UTC: 2027-01-01T08:46:57Z

## Included

- Actual C++/headers, tests, scripts, configs, `.uproject` from DeepSeek source commit.
- `TL-DS/` integration materials: TASKS 01–10, RULES, HANDOFF.md, STATE.tsv, patches
  `stage01-final.patch`…`stage04-final.patch`, build/test logs, REF/AUDIT and lab sources/evidence
  (excluding `REF/ORIGINAL`).
- Preserved research packages (`research/`, `tasks/`, `tests/`, `tools/`, `project/External/`)
  from previous cloud-lab mirror (DeepSeek/Qwen/Haiku/Opus/Codex materials).
- Root agent docs: README.md, SYSTEM-MAP.md, INTEGRATION-STATUS.csv, LIMITATIONS.md, NEXT.md,
  PUBLICATION-REPORT.md, MANIFEST.json, SHA256SUMS.

## Explicit status

- Stage 01: 7/7 new + 2/2 existing PASS.
- Stage 02: 9/9 PASS (`REGION` PARTIAL; `ADAPT` no separate new test).
- Stage 03: 17/17 PASS (`ALLOY`, `R04` PARTIAL; `CHEM` no separate new test).
- Stage 04: 25/25 PASS.
- Stage 05–10: TODO.
- GPU: NOT_RUN. PIE/full episode/packaged Win64: NOT_RUN.
- Autonomous tests do not prove the whole game system; see `LIMITATIONS.md`.

## Exclusions

Binaries, Intermediate, DerivedDataCache, Saved, heavy Content/assets, vendor plugins, nested .git,
API keys/secrets, duplicate archives (`TL-DS/REF/ORIGINAL`), generated executables and
uncommitted DccMcpUnreal artifacts are excluded from the mirror only; local project untouched.

## Verification

See final owner report for remote shallow-clone check, SHA256SUMS check, file count/size and
exact published HEAD SHA. Mirror includes `SHA256SUMS` and `MANIFEST.json` at root.
