# Sangius Terra — TerraLab technical mirror (DeepSeek Stage 01-04 update)

Published: 2027-01-01 · branch `cloud-lab` · source worktree `Game-DeepSeek`
DeepSeek source commit: `7686d82fb19262e3f4fbbc24ca475987e31cfcb2` (`terralab/deepseek-integration-01`)
Previous mirror commit: `f132c645b7267795a6d0b3a5455479fab439d946` (fast-forward update, history preserved; `master` untouched)
Previous production baseline: `1ef838b7f3d6ef8d5c07f0bad166cf97290baa70`

This is a compact, self-contained technical mirror for cloud research agents (Haiku, Opus, Qwen).
It is not a runnable Unreal project: heavy Content/assets, Binaries, Intermediate, Saved,
DerivedDataCache, vendor plugins and generated executables are deliberately excluded.

## DeepSeek integration status (autonomous UE automation only)

- Stage 01: 7/7 new + 2/2 existing PASS (`WMS.Persistence.*`, `WMS.01C.*`).
- Stage 02: 9/9 PASS (`Game.WorldSim.*`, `Game.CrossSystem.Native.*`).
- Stage 03: 17/17 PASS (UCT/AM/Materials/Enthalpy/Contact).
- Stage 04: 25/25 PASS (Casting/Runes/Fields/Room/Gravity).
- `REGION`, `ALLOY`, `R04` — PARTIAL.
- `ADAPT`, `CHEM` — no separate new test yet.
- Stage 05–10 — TODO (see `TL-DS/TASKS/05.txt` … `10.txt`).
- GPU — NOT_RUN; PIE/Full episode — NOT_RUN; Codex fresh-process verification pending.

These successes cover the named autonomous tests only; they do not confirm the whole game
simulation, GPU path, packaged build or the TerraLab playable episode.

## Layout

- `TL-DS/` — Stage 01–10 task files, RULES, `WORK/HANDOFF.md`, `WORK/STATE.tsv`,
  patches `stage01..04-final.patch`, build/test logs, reference audit/evidence (no `REF/ORIGINAL`).
- `project/Source`, `project/Config`, `project/Contracts`, `project/Documentation`,
  `project/BuildMetadata` — sources/configs/contracts/docs at DeepSeek commit `7686d82fb19262e3f4fbbc24ca475987e31cfcb2`.
- `research/`, `tasks/`, `tests/`, `tools/`, `project/External/` — preserved previous mirror
  (DeepSeek, Qwen, Haiku, Opus, Codex research packages and harnesses).
- `INTEGRATION-STATUS.csv`, `LIMITATIONS.md`, `NEXT.md`, `PUBLICATION-REPORT.md`,
  `MANIFEST.json`, `SHA256SUMS` — publication metadata for cloud agents.

## Quick start for cloud agents

```bash
git clone --depth 1 --single-branch --branch cloud-lab https://github.com/Morpex121/Sangius-Terra.git terra-mirror
cd terra-mirror
sha256sum -c SHA256SUMS
python3 -c "import csv; print(sum(1 for _ in open('INTEGRATION-STATUS.csv')))"
```

Read `TL-DS/WORK/HANDOFF.md`, `TL-DS/WORK/STATE.tsv`, `TL-DS/TASKS/05.txt` and `LIMITATIONS.md`
before starting Stage 05–10. Do not run the full Unreal Engine build from this mirror.

## Navigation

- [Status CSV](INTEGRATION-STATUS.csv) · [Limitations](LIMITATIONS.md) · [Next](NEXT.md)
- [System map](SYSTEM-MAP.md) · [Canon](CANON.md) · [Publication report](PUBLICATION-REPORT.md)
- [DeepSeek handoff](TL-DS/WORK/HANDOFF.md) · [DeepSeek state](TL-DS/WORK/STATE.tsv)
- [Manifests](manifests/MANIFEST.json) · [Provenance](manifests/PROVENANCE.csv)
