# FILE_OWNERSHIP — PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1

## Scope of writes

All new and modified files are confined to:

`Game/docs/PHYSICAL-CRAFTING-AND-MANUFACTURING-RD-1/` (including `src/cpp/`, `scripts/`, `tests/`, `raw/`).

No existing source file, `Build.cs`, `Config`, `Content`, `.uproject`, or foreign worktree is modified. No UE/UBT/UHT/Editor/C++ compile/GPU/editor process is started by this package.

## Baseline and worktree

- Baseline ref: `codex/central-integration-1`
- Baseline SHA: `7abb51be6d543091abc9835c6a63f0f2b225ccae` (verified present; ancestry of `edf378e7` verified, exit 0)
- Worktree: `C:\Users\Hasee\Desktop\projekt\Game-PhysicalCraftingRD1`
- Research branch: `terralab/physical-crafting-and-manufacturing-rd-1`
- Baseline worktree `C:\Users\Hasee\Desktop\projekt\Game` was not modified.
- `CROSS-SYSTEM-COUPLING-NATIVE-1`: no local ref found by `git show-ref`/`git branch -a`; not touched (UNAVAILABLE, see OPEN_BLOCKERS.json).

## Ownership inside the package

| Path | Writer | Contents |
|---|---|---|
| `FILE_OWNERSHIP.md`, `REPORT.md`, `CURRENT_CRAFTING_AUDIT.md`, `OWNERSHIP_MATRIX.md`, `MODEL_COMPARISON.md` | RD-1 package | Gate A/C/H documents |
| `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `LICENSE_NOTICES.md`, `raw/source_evidence.json` | RD-1 package | Gate B evidence |
| `SPEC.md`, `SPEC.json`, `CHANGELOG.md` | RD-1 package | Gate D frozen specification |
| `CAPABILITY_MATRIX.json`, `ROOT_CAUSE_MATRIX.json`, `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json`, `PORT_MATRIX.json` | RD-1 package | Machine-readable audit/acceptance |
| `PROCESS_GRAPH_CONTRACT.md`, `MATERIAL_HISTORY_CONTRACT.md`, `JOINING_CONTRACT.md`, `GAMEPLAY_AND_AUTOMATION.md`, `MINIMAL_TERRALAB_SLICE.md`, `INTEGRATION_HANDOFF.md`, `PERFORMANCE.md` | RD-1 package | Gate F/G/H contracts |
| `scripts/craftexp/*.py`, `tests/*.py`, `raw/results.json`, `raw/mutations.json`, `raw/runs.json` | RD-1 package | Gate E CPU experiments |
| `src/cpp/*.h`, `src/cpp/CraftNativeTests.cpp` | RD-1 package | Gate G source-only candidate (NOT compiled) |
| `manifest.json`, `scripts/verify_manifest.py` | RD-1 package | Gate I reproducibility |

## Prohibitions observed

- No merge, no push, no PR, no rebase of the baseline.
- No C++ compilation, UBT/UHT, Unreal Editor, cook, GPU/RHI, or runtime activation.
- No background process left running; mutation runs use a temporary copy removed afterwards.
- No external code copied into the package; see `LICENSE_MATRIX.md` and `LICENSE_NOTICES.md`.
- New contracts are `PROPOSED`, default OFF.
