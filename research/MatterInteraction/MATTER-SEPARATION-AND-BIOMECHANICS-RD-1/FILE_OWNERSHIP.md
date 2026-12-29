# FILE_OWNERSHIP — MATTER-SEPARATION-AND-BIOMECHANICS-RD-1

Baseline worktree: `C:/Users/Hasee/Desktop/projekt/Game-MatterSeparationRD1`
Branch: `terralab/matter-separation-and-biomechanics-rd-1`
Baseline commit: `7abb51be6d543091abc9835c6a63f0f2b225ccae` (`codex/central-integration-1`).

## Owned paths (only files this task may create or modify)

- `Game/docs/MATTER-SEPARATION-AND-BIOMECHANICS-RD-1/**` (all documents, `src/`, `tests/`,
  `scripts/`, `raw/`, `manifest.json`).

## Read-only (never modified by this task)

- Everything else in the repository, including `Game/Source/**`, `Game/Build.cs`,
  `Game/Game.uproject`, `Game/Config/**`, `Game/Content/**`, `AGENTS.md`, `Game/docs/CANON.md`,
  `Game/docs/STATUS.md`, `Game/docs/NEXT.md`, and all other docs.
- All other worktrees and branches (`Game-*` worktrees listed by `git worktree list`,
  including the Native candidate branches and RD-1/RD-2/RD-3 branches). They were read via
  their own worktrees or `git show` at exact SHAs only; no writes, no cherry-pick, no merge.
- Public repositories listed in `SOURCE_MAP.md`: fetched read-only as text evidence into
  `raw/open_source_evidence.json`; no external source code was copied into `src/` or `tests/`.

## Explicit prohibitions honoured in this session

- No compiler, no UBT/UHT/UnrealEditor/Monolith/cook, no GPU/RHI, no C++ test execution.
- No production call-site, Build.cs, Config, Content or `.uproject` edits.
- No `git push`, no `git merge`, no branch switching in any other worktree.
- No code from incompatible or unclear-license sources copied; only algorithms re-derived
  and small original research code written in Python/C++ under this package.

## Commit sequence (atomic)

1. FILE_OWNERSHIP.md + SPEC.md + SPEC.json V1 frozen BEFORE implementation.
2. Python research package `src/matter_rd/*`, `scripts/*`, `tests/*`.
3. Raw CPU results `raw/*`, experiment runner, mutation harness.
4. Isolated C++ research sources `src/cpp/*` + static check script (BUILD=NOT_RUN).
5. Reports/contracts/acceptance/blockers (`REPORT.md`, `CURRENT_SYSTEM_AUDIT.md`,
   `SOURCE_MAP.md`, `LICENSE_MATRIX.md`, `MODEL_COMPARISON.md`, `CHANGELOG.md`,
   `TOPOLOGY_CONTRACT.md`, `FUNCTIONAL_GRAPH_CONTRACT.md`, `INTEGRATION_HANDOFF.md`,
   `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json`).
6. `manifest.json` generated against the artifact commit SHA, then verified by
   `scripts/verify_manifest.py`.

No merge/push is performed. The worktree is expected clean after the final commit.
