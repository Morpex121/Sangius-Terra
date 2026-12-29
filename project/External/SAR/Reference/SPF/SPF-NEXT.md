# SPF-NEXT — follow-up gates after SPF-BOOTSTRAP-1 + SPF-EXTERNAL-TECH-1

0. **SPF-EXTERNAL-TECH-1 completed (partial scope)**
   - Done: registry of 9 external technologies + 7 docs (comparison, representation mapping, solver coupling, physical residency, SPH reference plan, material functions, adaptive indicators), MCP `physics_reference_search`/`physics_reference_inspect`, isolated C++ prototype SPF-REP-1 with independent Python oracle and measured synthetic cost.
   - Not done by design: no global Coupler, no SPH solver/benchmark implementation yet, no material property-function evaluator, no adaptive scheduler runtime, no SOFA/AGX/Newton/etc code adoption, no commercial SDK connection.
   - Next candidate after UE plugin gate: (a) if UE build becomes available, verify SPF-REP-1 candidate A1 policy in real UE/Chaos with collider identity preserved under visual LOD change; (b) implement SPF-MATERIAL-FUNCTIONS schema/evaluator as a catalog-preserving module; (c) implement SPF-SPH-REFERENCE-PLAN benchmark oracle only (no production SPH stepping) for `SPH-PRESSURE-ENERGY-1`.

1. **UE plugin compile/load gate (J continuation)**
   - Retry `Tools/build_ue_plugin.ps1` only when `UnrealEditor`, `UnrealEditor-Cmd`, `LiveCodingConsole`, `UnrealBuildTool` are not running.
   - Evidence to capture: build log, `Result: Succeeded`, module DLL presence, then load editor/commandlet and log `SangiusPhysicsRuntime`/`SangiusPhysicsEditor` module start and catalog count = canonical CSV rows.
   - Add UE automation test for `USangiusMaterialCatalog` count/id parity against canonical `Data/Materials/materials.csv`; then update status COMPILED / LOADED / RUNTIME_VERIFIED with evidence. Do not connect to original game.

2. **UE runtime thermal bridge (next real capability)**
   - Expose adapted lumped thermal state in plugin (UMaterialStateComponent-like UObject) calling shared C++ core or a plugin-contained adaptation with parity test against `spf-core` JSON.
   - Only after runtime test mark `INTEGRATION_VERIFIED`/`RUNTIME_VERIFIED`; keep `unreal_runtime` capability blocked until proven.

3. **Port next verified modules (one gate per session)**
   - First consider promoting SPF-REP-1 policy into the SPF/UE integration layer once UE plugin compile/load works; keep it as representation/lifecycle controller, not a second solver.
   - Material property functions (`SPF-MATERIAL-FUNCTIONS.md`) and Newton-style snapshot/replay interface are low-risk next standalone modules; fields/gravity constants next, then thermal contact graph (requires Chaos adapter), then SLICE geometry (needs geometry dependency; keep separate from Core).
   - SPH pressure-energy reference benchmark per `SPF-SPH-REFERENCE-PLAN.md` is research-only until a formulation passes the oracle; keep production SPH stepping off.
   - Each port requires: source manifest entry, local modifications list, independent unit tests, oracle/parity evidence, capability/evidence update.
   - Do not port SPH production stepping while SPH-PRESSURE-SI-1 BLOCKED. Track external Terra gate SPH-PRESSURE-ENERGY-1; if tackled in SPF, do so as a dedicated research gate with independent oracle, not bootstrap.

4. **Optional MCP backends not implemented (intentionally absent, no stubs)**
   - `physics_inspect_matter` (needs persistent/request-scoped matter state store)
   - `physics_inspect_support` (needs real terrain/support backend or live UE diagnostic bridge)
   - Keep read-only security; no arbitrary shell/filesystem.

5. **UE Editor panel — Sangius Physics Lab (future)**
   - Material Browser, Matter Inspector, Capability Inspector, Energy/Phase/Representation/Collision Support Inspector, Chaos diagnostics, Field Visualization, Experiment/Benchmark Runner, Evidence Browser.
   - Must use real data (catalog/capabilities/evidence) and display reasons for limitations; no fake parameters.

6. **Research/architecture candidates (do not implement automatically)**
   - A1 (preserve collider identity, visual-only geometry) / A2 / B from TERRAIN-SUPPORT-1 are unverified candidates; any work needs independent gate and owner decision.
   - Volume planet contract: volumetric material chunks, geological layers, cavities, local destruction, phase change, adaptive refinement, non-global gravity. Design only; no implementation in bootstrap.

7. **Source provenance maintenance**
   - Run `python Tools/check_provenance.py` read-only before planning ports; never auto-sync or overwrite source.
   - If source moves past `de595b56`, record observed HEAD and decide deliberately whether to adopt a new snapshot (new manifest, re-verification).
