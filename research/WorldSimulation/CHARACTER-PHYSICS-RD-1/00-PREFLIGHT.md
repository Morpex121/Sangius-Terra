# CHARACTER-PHYSICS-RD-1 — preflight (baseline and rights)

Status: IN_PROGRESS (offline R&D only; no UE build, no production edits, no merge/push).

## Baseline

- Repository: `C:/Users/Hasee/Desktop/projekt/Game` (git worktree root).
- Branch created for this work: `terralab/character-physics-rd-1` in separate worktree
  `C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysics-RD-1`.
- Baseline commit: `edf378e7f6949f5e3a51b5ea863ffaf34461367d`
  (`2026-12-18 13:24:18 +0500`, `master`, subject
  `AM-SPH-PREFLIGHT-1: archive independent review verdict, resolve notes, freeze handoff manifest (docs-only)`).
- Worktree created with `git worktree add -b terralab/character-physics-rd-1 <path> edf378e7f6949f5e3a51b5ea863ffaf34461367d`;
  `git status` in the new worktree was clean at start.
- Baseline tree in the main worktree was **not** clean: only foreign/untracked paths were observed
  (`Saved/Logs/MonolithCalls.jsonl` modified, `.codex-attachments/`, `.orch/`, `.qwen/tmp/*`,
  `Game/Plugins/Source`, `TERRALAB-VISUAL-*-REPORT.txt`, `docs/`, `opencode.json`). They were not
  touched, staged, or committed. They are foreign to this R&D package.
- Only this package directory is committed on the R&D branch:
  `Game/docs/CHARACTER-PHYSICS-RD-1/`. Production `Source`, `Config`, `Content`, `.uproject`,
  `Build.cs`, existing contracts and central integration are untouched. No merge/push performed.

## Environment (offline measurements)

- OS: Windows, PowerShell shell; date of access for external sources: 2026-12-24.
- CPU: `Intel(R) Core(TM) i5-10200H CPU @ 2.40GHz` (target machine class).
- RAM: 31.8 GB reported by `Win32_ComputerSystem.TotalPhysicalMemory`.
- GPU: `NVIDIA GeForce RTX 3060 Laptop GPU` (reported adapter RAM ~4 GB; target is 6 GB SKU)
  and Intel UHD; GPU is **not used** by this package (all experiments are offline CPU Python).
- Python: 3.14.7 (CPython, stdlib only; no third-party packages used for the model/experiments).
- git: 2.55.0.windows.5; node v24.20.0 (not used for experiments).
- UE: engine directory `C:/Program Files/Epic Games/UE_5.8` exists; the `PhysicsControl`,
  `ControlRig`, `IKRig` plugin directories exist. UE/UBT/Editor/Monolith were **not launched**
  (no lease requested; no build/test run claimed). UE engine inspection is read-only existence
  checks only.

## Resource / permission constraints applied

- No production code, content, config, build files or existing gate contracts changed.
- No UE/UBT/GPU run; no GPU claim. GPU cost statements in the report are estimates or NOT_RUN.
- All experiments live under this directory (`tools/`, `tests/`, `raw/`, `scripts/`).
- External sources were read as data only; no external code or assets were copied into the
  package or repository. Licenses are mapped in `LICENSE_MATRIX.md`.
- Offline CPU only; results are **not** production acceptance.

## External repository pins (read-only, observed 2026-12-24)

- `WolfireGames/overgrowth`: commit `245fe4828631c84c0023d29d1525f5716ccb6106` (default `main`),
  Apache-2.0 code, game data not included in repository (README).
- `WolfireGames/lugaru`: commit `6a58b62858d9c3c3630abf00bf43075f65a09d38` (default `master`),
  GPL-2.0 code (`COPYING.txt`, per-file headers), assets CC-BY-SA (section in
  `CONTENT-LICENSE.txt`). Read-only; GPL code not copied.
- Exanima / Bare Mettle: closed source; official public pages only (Steam store page, Bare Mettle
  site). No source inspection; internal algorithms UNKNOWN.
- Toribash / Nabi Studios: closed source; official site and Steam store page only. No source
  inspection; internal solver UNKNOWN.
- Rain World / Videocult: closed source; official `rainworldgame.com` page only. No source
  inspection; internal algorithm UNKNOWN.
- UE documentation: official Epic Developer Community pages (rendered 5.9 docs on access date;
  project targets UE 5.8; docs-level evidence only). Installed UE 5.8 plugin/header existence
  checked read-only for `PhysicsControl`, `ControlRig`, `IKRig`.

## Gate status at preflight

| Gate | Status | Note |
|---|---|---|
| A — evidence | PASS (offline, sources mapped) | See `GATE-A.md`, `SOURCE_MAP.md`, `LICENSE_MATRIX.md` |
| B — frozen spec | PENDING in this commit; frozen in next commit | `SPEC.json`, `GATE-B.md` |
| C — experiments | NOT_RUN at preflight | Offline CPU only |
| D — architecture | NOT_RUN at preflight | Read-only source inspection |
| E — handoff | NOT_RUN at preflight | Manifest/verifier after candidate freeze |

