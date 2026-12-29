# FILE_OWNERSHIP — CROSS-SYSTEM-COUPLING-NATIVE-1 (frozen before code)

Task branch `terralab/cross-system-coupling-native-1`, worktree
`Game-CrossSystemCouplingNative-1`, baseline `7abb51be6d543091abc9835c6a63f0f2b225ccae`.
The task owns ONLY new files under `Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-1/`.
No production source, config, content, Build.cs, tests or docs outside this
package were modified. Other worktrees untouched. Candidate branches are
read-only inputs; nothing was copied wholesale.

| Path in package | Owner role | Notes |
|---|---|---|
| `REPORT.md` | task author | RU summary, honest verdict |
| `INPUT_LOCK.json`, `SOURCE_MAP.md`, `LICENSE_MATRIX.md` | preflight lock | read-only input SHAs/pointers |
| `FILE_OWNERSHIP.md` | preflight lock | this file, fixed before code |
| `OWNERSHIP_MATRIX.json`, `COLLISION_MATRIX.json` | Gate B | quantity owner/collision decisions |
| `SPEC.md`, `SPEC.json`, `CHANGELOG.md`, `UNIT_CONTRACT.md`, `ENERGY_LEDGER.md`, `TRANSACTION_CONTRACT.md`, `FIELD_CLOCK_CONTRACT.md`, `TOPOLOGY_ID_CONTRACT.md` | Gate C | contracts frozen before first harness run |
| `src/cpp/*` | Gate D | new clean-room C++17 DTO/adapters, default-OFF, no UE headers |
| `tests/harness/*` | Gate E | Python reference harness (not C++/UE) |
| `scripts/run_all.py`, `scripts/run_mutations.py`, `scripts/gen_manifest.py`, `scripts/verify_manifest.py` | Gate E/H | replay, mutations, manifest |
| `raw/*` | Gate E output | immutable first run evidence |
| `ADAPTER_MATRIX.json`, `INTEGRATION_DAG.json`, `PORT_MATRIX.json`, `PERFORMANCE.md`, `MEMORY_BUDGET.json`, `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json` | Gate F/H | handoff matrices |
| `QWEN_AUDIT_BRIEF.md`, `CODEX_HANDOFF.md` | Gate G | audit/integration handoff |
| `manifest.json` | Gate H | self-excluded, raw SHA256 + git blob SHA1, LF-only |

No file outside this package is in task ownership. `Game.uproject`, Build.cs,
Source, Config, Content, Tools, and other docs packages are untouched.
