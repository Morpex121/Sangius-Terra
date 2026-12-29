# SPF-NEXT — follow-up gates after SPF-CLIENT-1 + CORE-EXPANSION (2026-12-16)

0. **Completed in this session**: SPF-CLIENT-1 (real OpenCode CLI v2.4.5 MCP session), isolated MCP venv/lock/config, thermal edge audit + SPF-THERMAL-SNAPSHOT-1, historical owner provenance + expanded external registry (26 techs/11 categories), SPF-MATERIAL-FUNCTIONS-1 (C++ evaluator + versioned extension + Python oracle + CLI/MCP), SPF-SPH-REFERENCE-1 (8-case research corpus/oracles, production OFF), SPF-REP-3D-RESEARCH, UE plugin compile/load/runtime verification for catalog-only scope in isolated test project. Verify suite: 82 Python tests + 63 C++ tests PASS; `Evidence/verify-all-summary.json`.

1. **Thermal/material next (low risk)**
   - Extend property-function extension with real sourced temperature/composition functions only when provenance + uncertainty exist; do not invent curves. Optional active-property skip optimization only after real consumers exist.
   - Persistence layer around thermal snapshots (save/restore bytes, version migration) is a separate gate; v1 JSON contract is core-only.
   - Add a second thermal solver backend only with an independent oracle and snapshot/replay parity; current solver remains adapted lumped float32 enthalpy.

2. **SPH research next (blockers remain; production OFF)**
   - Use SPF-SPH-REFERENCE-1 oracles for a dedicated `SPH-PRESSURE-ENERGY-1` formulation comparison gate; do not enable production SPH stepping, do not modify known-red REST tests, do not claim CFL/resolution/REST acceptance.
   - Follow up mixed-resolution interface finding: Gaussian 3D interface density jump ~4.6% amplified by Tait gamma=7 to ~0.375*B pressure difference; evaluate consistent normalization/variable-h contract before production claims.
   - Full 2D dam-break reference-data comparison, wall/rigid-body impulse transfer and performance per active grain remain future reference work.
   - Keep `SPH-PRESSURE-SI-1` BLOCKED, `LakeSleepReturnsMass`/`SphLedgerThawLatticeStep`/`SphSleepFullPath` known-red, and all Terra gates untouched.

3. **Representation / residency next**
   - Promote 3D cells + dormant-state support + aging fairness from Python research model (`SPF-REPRESENTATION-3D-RESEARCH.md`) into a bounded C++ SPF-REP gate only on owner request; still policy-only, not a solver.
   - Real UE/Chaos verification of candidate A1 collider identity under visual LOD changes remains required; Chaos collider-swap wake is engine-level risk. No UE runtime bridge exists in plugin yet.
   - Editor panel (Sangius Physics Lab) still not implemented.

4. **UE plugin next (now runtime-verified catalog-only)**
   - Current verified scope: isolated project compile/load, module startup logs, catalog loader/API parity automation (`SangiusPhysics.Catalog.CanonicalCsvParity`, 5286 rows derived from CSV, Water/Copper values, source commit). No original-game connection.
   - Next: thermal state bridge + automation parity against `spf-core` snapshot contract, then controlled representation/Chaos adapter research. Keep Unity-build and source-provenance rules.
   - Re-run `Tools/build_ue_plugin.ps1` only when UE processes are free; record every attempt/conflict without stopping others' processes.

5. **Client / docs next**
   - Optional GUI session check for OpenCode desktop app (current evidence is real CLI `--standalone` independent session, not GUI). Keep project-local config; never modify global config/credentials.
   - `opencode --standalone mcp list` exits before async MCP startup; document/use `opencode run` or authenticated `/api/mcp` wait as verification path (already recorded).
   - Maintain `SOURCE-MANIFEST.json`, `Data/Knowledge/evidence.json`, and `Evidence/verify-all-summary.json` after each gate; no automatic sync/overwrite of original Sangius Terra source.

6. **Still intentionally absent / blocked**
   - `physics_inspect_matter`, `physics_inspect_support` live backends; production SPH; fields/combustion; SLICE/fracture; terrain support; persistence runtime; adaptive governor; UE thermal/Chaos bridge; editor panel.
   - No external code/data copied; no commercial SDK connected; no GPL/LGPL code used; registry licenses remain research metadata, not legal advice.
