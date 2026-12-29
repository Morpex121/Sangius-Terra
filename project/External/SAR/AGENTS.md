# SAR AGENTS.md — rules for AI agents

Repository: `C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime`. Read `SAR-STATUS.md`, `SAR-NEXT.md`, `Data/Guides/START_HERE.md`, and the contract docs before changing anything.

## Iron rules

1. **Original `Game` and `SPF` are READ-ONLY.** Allowed: read files, `git log/show/ls-tree/cat-file/status/rev-parse`. Forbidden: writes, commits, checkout/reset/clean/stash, snapshot, config/MCP changes, moving files, hardlinks/symlinks to originals. Never build/attach plugins to the original game from SAR.
2. **Reference snapshots are historical.** `Reference/`, `HistoricalResearch/`, `SOURCE-MANIFEST.json` are committed-source baselines; never silently update them when source repos advance. Parallel source commits are not SAR work.
3. **No second physics engine / second Unreal scheduler / competing governor.** SPF owns physical admissibility; Unreal owns native execution/GPU/Chaos/local controllers; SAR owns budgets/priorities/options/queues. SAR never mutates physical caps, support, CFL, collider identity or Chaos sleep/merge.
4. **Honesty over green.** Keep DATA != IMPLEMENTED != VERIFIED != AVAILABLE. Never present synthetic model timing as game FPS/RHI evidence. Never fabricate PASS or measured results. Historical PASS is not current runtime PASS.
5. **Do not weaken asserts/tests to make green.** Add tests for fixes, disclose harness edits, ANTI-LOOP: two failed attempts of one cause -> record evidence and stop.
6. **Core is standalone C++17 + standard library only.** No UObject/UE headers/GPU API/SPF internals/Python runtime in `Core/`. UE adapter skeletons stay separate and clearly marked SOURCE_CREATED until separately built/tested.
7. **MCP/CLI safety.** No arbitrary shell, no arbitrary paths, no CVar writes/runtime control of originals. Traces restricted to `Data/Traces` size/row bounded; profiles/suites allowlisted. stdout JSON-RPC only; diagnostics stderr.
8. **Dependencies.** Open-source/UE research is allowed per owner brief, but pin version/commit, verify license/notices and add to registry before adoption. No credentials/private data/caches/UE assets copied. No paid dependencies/global OS changes.
9. **Generated evidence must be real.** `Evidence/` files come from actually executed runs; paths must exist. One writer per repo.
10. **No secrets** in repo/config examples; no telemetry/exfiltration. Do not add a license file for SAR/SPF/Game without owner decision.
