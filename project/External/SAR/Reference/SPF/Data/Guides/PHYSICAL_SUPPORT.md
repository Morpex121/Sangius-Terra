# PHYSICAL_SUPPORT

Source findings (TERRAIN-SUPPORT-1, BLOCKED, base 7c610885, work snapshot aa5f2536):
- Baseline when Near collision removed: ActiveOutsideNear finalZ=-7782.2 falls; SleepingOutsideNear sleepBefore=1 sleepAfter=0 awakeSeen=1; WakeWithSupport lacks support.
- Draft collision-proxy experiment: hidden UProceduralMeshComponent, Near 17x17 heightfield 289 verts/chunk, swept bounds velocity*1.0 s + 100 cm heuristic, residency from physical necessity. This heuristic is experimental, not a universal physical contract.
- 6/8 support tests pass: ActiveBodyOutsideNear, WakeWithSupport, CrossChunkSupport, MultipleBodies, SupportRelease, ReplayAndRegression.
- Open: SleepingBodyOutsideNear (awakeSeen=1 both swap orders), TerrainBudget (maxObservedCollision=41 > 40 transient).
- 81/81 pre-existing terrain regression tests pass.
- Measured draft (automation/NullRHI, NOT RHI performance evidence): maxSupportBuildMs=1.805, maxSupportUpdateMs=0.056, maxSupportChunks=4, maxSupportVerts=1156, maxVisualVerts=41285.
- Full RHI acceptance for TERRAIN-SUPPORT-1 was not performed.
- LAKE-CONTACT-1A verified limited scenario (RescueCount=0, RHI walk/body), but near-entry readiness interval nonzero (walk 0.53 s, jump 2.34 s), backlog pendingMax=334, outside-Near support release; continuous support NOT complete.
- LAKE-CONTACT-TUNNEL-1 remains historical blocker; root cause not isolated.

Candidate solutions A1 (preserve collider identity + visual-only geometry), A2 (defer visual ring rebuild while resident), B (controlled dormant restore) are NOT accepted contracts; historical docs record A1 as most interesting independent future candidate. Do not implement automatically.
