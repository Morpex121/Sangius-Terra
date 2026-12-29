# 00-PREFLIGHT — CHARACTER-PHYSICS-NATIVE-1

Date: 2026-12-24. Repository root: `C:/Users/Hasee/Desktop/projekt/Game`.

## Central baseline decision

- `git rev-parse master` = `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (old baseline; dirty
  main worktree: modified `Saved/Logs/MonolithCalls.jsonl` + untracked `.orch/`,
  `.codex-attachments/`, `.qwen/tmp/*`, ~66 status lines).
- `git -C Game-CentralIntegration log -1` = `7abb51be6d543091abc9835c6a63f0f2b225ccae`
  `2026-12-21 17:00:44 +0500 auto: 2026-12-21 17:00:44`; branch
  `codex/central-integration-1` in `Game-CentralIntegration` worktree (also pointed by
  `terralab/am-numerical-core-native-1`). Selected as agreed central baseline: newest
  central integration branch in `git for-each-ref`; `git merge-base --is-ancestor edf378e7
  7abb51be` exit 0; `git diff --stat edf378e7 7abb51be` = 431 files, +366808/-104.
  Central worktree itself has pre-existing dirty plugin binaries (~22 status lines) — not
  touched by this task.
- RD source branch `terralab/character-physics-rd-1` @
  `03fc96a02edade606e3ccca1b7a0670df1194962` (`terralab/character-physics-rd-1` worktree
  `Game-CharacterPhysics-RD-1`); ancestor of master `edf378e7` exit 0; read only via
  `git show/ls-tree` at exact SHA. Review #1 REJECT `f7c52ec4`; corrected `78d1fc31`;
  review #2 ACCEPT_WITH_NOTES recorded in final `03fc96a0`.

## Task isolation

- New worktree: `C:/Users/Hasee/Desktop/projekt/Game-CharacterPhysicsNative-1`
  (`git worktree add -b terralab/character-physics-native-1 <path> 7abb51be...`).
- New branch: `terralab/character-physics-native-1` at `7abb51be...`.
- Status at creation: clean (only pre-existing repo-level untracked dirs remain in main
  worktree; none copied into this worktree). `git worktree list` shows 40 worktrees; none
  of the others were modified, merged, reset, stashed or pushed.
- RD packages read only through `git show/ls-tree`; not cherry-picked and not edited.
- No assets/Content/caches copied. New files only under `Game/Source/Game/CharacterPhysics/`
  and `Game/docs/CHARACTER-PHYSICS-NATIVE-1/`.
