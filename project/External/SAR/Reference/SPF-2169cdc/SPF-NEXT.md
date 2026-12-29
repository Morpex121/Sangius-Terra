# SPF-NEXT ? after SPF-THERMAL-BRIDGE-1 (2026-12-16)

0. **Completed in SPF-THERMAL-BRIDGE-1** (commit pending this gate; baseline parent `14141044b42d0a6eda2624c422c681e3a8d4e615`):
   - Single canonical thermal implementation integrated into isolated UE plugin via exact-byte staged Core TUs with SHA-256 fail-on-drift; UE native `FSangiusThermalBridge` API (lookup/revision, create state, atomic signed-energy apply, read state, snapshot/restore/replay, restore+apply).
   - Thermal snapshot v1 enhanced with canonicalization/field order/units/revision_id/ledger fields, real restore/replay/continuation and stale revision/tamper rejection; 28 C++ snapshot tests; core CLI/Python/MCP restore paths.
   - 23-scenario parity corpus across Core CLI, real MCP backend, Python API and independent Python oracle PASS; UE native automation `SangiusPhysics.ThermalBridge.Parity` 23/23 PASS in isolated nullrhi commandlet; catalog parity PASS.
   - MCP protocol tests cover all 21 advertised tools with valid/structured scenarios; real independent OpenCode CLI full onboarding session PASS (13 MCP tools exercised; raw transcript kept).
   - SAR interface contract v1 schema/fixture + protected mandatory-support invariant regression fixture (no automatic actuator; SAR untouched/read-only).
   - Verification: 92 Python tests + C++ 16 thermal + 8 representation + 39 property + 28 thermal snapshot = 91 C++ checks; verify_all PASS.

1. **Proposed next gate: SPF-SPH-PRESSURE-ENERGY-REFERENCE-1 (bounded, not run here)**
   - Independent numerical reference solver/corpus (not production SPH, no Terra edits) checking discrete pressure work, enthalpy/barotropic energy consistency, dt/h convergence, mixed-resolution interface behavior (follow up measured ~4.6% density jump amplified by Tait gamma=7 to ~0.375*B pressure amplitude), CFL/substep stability.
   - Keep production SPH stepping OFF; all SPH/REST/terrain blockers and known-red tests preserved. 8/8 research corpus from SPF-SPH-REFERENCE-1 is not solved production SPH.

2. **Material data extension (separate from evaluator and coupling)**
   - Add temperature/composition/phase property functions only from confirmed open sources with explicit provenance, uncertainty and license/NOTICE; do not invent curves.
   - Do not wire property evaluator (e.g. cp(T)) into the thermal integrator until a separate enthalpy-consistency/energy-ledger gate is defined and verified; current lumped solver constants remain canonical.

3. **UE bridge continuation (separate gates)**
   - Optional packaged-runtime verification with separate evidence (edition currently only isolated editor commandlet nullrhi; no packaging PASS claim).
   - Optional Blueprint invocation fixture if Blueprint exposure is added/claimed; current bridge is native C++ only.
   - Future Chaos/representation adapter (candidate A1 collider identity) remains blocked/unverified; do not merge into thermal bridge.
   - Editor panel (Sangius Physics Lab) not implemented.

4. **SAR / adaptive**
   - Contract only in this gate. Any real SAR adapter/actuator requires separate owner-approved gate; protected mandatory support invariant must remain (never age/rotate required support; explicit refusal over cap; no silent release).
   - No duplication of residency policy in SAR.

5. **Client**
   - OpenCode CLI full onboarding verified; GUI session optional/not claimed. Keep project-local config; never modify global config/credentials. All 21 MCP tools remain available; existing server is single authority; do not create a second MCP server with duplicated physics.

6. **Blockers unchanged / intentionally absent**
   - `SPH-PRESSURE-SI-1` BLOCKED; open CFL/resolution/energy/REST; `TERRAIN-SUPPORT-1`, `LAKE-CONTACT-TUNNEL-1`, `AM-03B`, collective matter, fields/conduction/combustion, SLICE/fracture, persistence runtime, adaptive governor, automatic physics actuator, Chaos/SPH/fields UE adapter, editor panel all remain unchanged/unimplemented.
   - No external code/data copied; no commercial SDK; no GPL/LGPL code used.
