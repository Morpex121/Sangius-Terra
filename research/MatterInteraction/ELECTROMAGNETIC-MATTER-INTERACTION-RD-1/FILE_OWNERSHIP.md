# FILE_OWNERSHIP — ELECTROMAGNETIC-MATTER-INTERACTION-RD-1

- ID: `ELECTROMAGNETIC-MATTER-INTERACTION-RD-1`
- Branch: `terralab/electromagnetic-matter-interaction-rd-1`
- Worktree: `C:/Users/Hasee/Desktop/projekt/Game-ElectromagneticMatterRD1`
- Base: `codex/central-integration-1` @ `7abb51be6d543091abc9835c6a63f0f2b225ccae` (ancestor `edf378e7` verified)
- Scope: ONLY `Game/docs/ELECTROMAGNETIC-MATTER-INTERACTION-RD-1/**`.
- No production file, `Build.cs`, `Config`, `Content` or `.uproject` is edited.
- No merge, no push, no runtime activation.
- No C++/HLSL compilation, no UBT/UHT, no Editor, no cook, no GPU/RHI, no heavy engine test.

## Write zones (single writer = this session)

| Zone | Owner | Notes |
|---|---|---|
| `Game/docs/ELECTROMAGNETIC-MATTER-INTERACTION-RD-1/**` | this package | all docs, scripts, raw, src, manifest |
| `Game/Source/**` (outside package) | NOT TOUCHED | read-only audit only |
| `Game/docs/data/materials.csv` | NOT TOUCHED | read-only reference |
| `Game/Config`, `Content`, `Game.uproject` | NOT TOUCHED | forbidden by task |

## Read-only inspected baselines (git object reads only, no checkout of foreign worktrees)

| Ref | SHA | Status |
|---|---|---|
| codex/central-integration-1 | 7abb51be6d543091abc9835c6a63f0f2b225ccae | BASE |
| terralab/am-numerical-core-native-1 | 72763a869ccb2e389324a36182cabd0811cfb9cf | READ_ONLY |
| terralab/matter-interaction-native-1 | e781300f8fdd00273754effaecbd5ed22f3efcef | READ_ONLY |
| terralab/character-physics-native-1 | 5d6dea12112d840958645c4a3f20b6a023241b51 | READ_ONLY |
| terralab/world-simulation-native-1 | acce73593d514351014e3eaf91b3cd29ee588485 | READ_ONLY |
| terralab/structural-matter-native-1 | 6f23e8ea053966f849fe56a5455922e5de360998 | READ_ONLY |
| terralab/water-system-comprehensive-rd-2 | 021b09293a4fc14e98d69517fb16bba51f3cb20c | READ_ONLY |
| terralab/water-adaptive-interface-and-stability-rd-3 | b51c5ea7ffdfee5ab50e67fe00222ff0438707aa | READ_ONLY |
| terralab/matter-separation-and-biomechanics-rd-1 | f6082f32c19552b3a48a5218226bf84466d843ee | READ_ONLY |
| terralab/physical-crafting-and-manufacturing-rd-1 | 84bee5b0e666a9d4793b08fbceccc934ec4dc1cc | READ_ONLY |
| terralab/spf-am-unified-matter-core-1 | b9582e2bd83840fd21ba852cd843882cf9cf3415 | READ_ONLY |
| terralab/ars-foundation-1 | 2f6ccceace997fecb9ed2b31d3299443ca014e69 | READ_ONLY |
| terralab/wgs-genesis-foundation-1 | 4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa | READ_ONLY |
| Cross-System Coupling | UNKNOWN | branch not created in this repo; not waited for, not modified |

## Commit plan

1. `ownership+spec`: FILE_OWNERSHIP.md, SPEC.md, SPEC.json, CHANGELOG.md, .gitattributes.
2. `experiments`: scripts/, tests/, raw/.
3. `source`: src/cpp/, src/hlsl/, PORT_MATRIX.json, GPU_ARCHITECTURE.md.
4. `handoff`: audit, contracts, comparison, performance, integration handoff, acceptance, blockers.
5. `manifest`: manifest.json + verify script output (manifest self-exclusion: manifest.json and raw/verify_output.json are excluded from their own hash list where documented; all other files hashed).
