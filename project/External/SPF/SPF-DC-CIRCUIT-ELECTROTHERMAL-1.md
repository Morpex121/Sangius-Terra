# SPF-DC-CIRCUIT-ELECTROTHERMAL-1 — Gate C report

**Status: `REFERENCE_VERIFIED_SCOPED` + `NATIVE_PARITY_VERIFIED_SCOPED`** (bounded lumped DC graph + explicit thermal coupling; no production/UE/Game/SAR integration).

- Baseline commit: `8d181cd0975ca89f8368b0898fbaabb07354162c` (Gate B commit; parent `91db8fe92db5d5fcd39862dc76ef542a4a9e359e`); SPF-SAR-2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged, `NEW_SPF_PIN=null`.
- Predeclared spec (created before implementation, `change_log=[]`): `Data/Reference/spf_dc_circuit_electrothermal_spec.json`, SHA-256 `3f6ccd4a008d1602eba921286e60511d7b2f8bd95c3dbf4594f27c77c5f3b0d1`.
- Evidence: `Evidence/spf-dc-circuit-electrothermal-1.json`; raw benchmark `Evidence/spf-dc-circuit-benchmark-raw.json`; seeded corpus `Evidence/spf-dc-circuit-corpus.json`; shared scout `Evidence/spf-em-technology-scout.json`.

## Scope / signs / units

Lumped graph of passive linear resistors and ideal DC voltage/current sources solved by dense MNA; one reference node per independent component. SI units: V, A, ohm, ohm m, m, m², 1/K, K, W, J, s, J/K, kg.

- Resistor `(node_a,node_b,R)`: current a→b `(V_a−V_b)/R`; power `I²R`.
- Ideal voltage source `(node_a,node_b,V)`: `V_a−V_b=V`; branch current a→b through source; delivered power into network `−V·Ibranch` (simple V=10/R=2 gives −5 A branch, +50 W delivered).
- Ideal current source `(node_a,node_b,I)`: injects `+I` into node_a, withdraws from node_b; delivered power `(V_a−V_b)·I`.
- Reference: auto deterministic lexicographically smallest node per component when `ground_nodes` omitted; explicit `ground_nodes` must contain exactly one per component (multi/missing/unknown/duplicate refused).
- Conductors: `R = rho_e·L/A`; linear `R(T)=rho_ref·L/A·(1+alpha(T−T_ref))` only with explicit fixture rho/alpha/T_ref/valid range. Material catalogue audit: `elec` is catalog conductivity class (not SI S/m), `dielectric_strength` catalog unit; no verified SI rho/alpha columns → **UNKNOWN_NOT_INFERRED**; explicit fixtures only, 5286 rows unchanged. Missing fixture refused `REFUSED_MATERIAL_ELECTRICAL_PROPERTY_UNKNOWN`.
- Ideal sources have explicit external authority (open system, no free-energy/closed-system claim); no finite source storage model added (declared NOT_IMPLEMENTED).
- Excluded: automatic mesh contact extraction, AC/full Maxwell, RLC/motors/generators, arcs/semiconductors/breakdown/electrochemistry, spatial heat transport/radiation/convection/ambient losses, production topology/cutting-law integration. Optional RC transient deferred `DEFERRED_NOT_IMPLEMENTED`. ngspice comparator `NOT_RUN_NOT_INSTALLED`.

## Verification (actual)

- Fixed-R analytic: V=10/R=2 → V=10, I=5, P=50 W, source 50 W, KCL/KVL/power residuals ≤1e-10; series 2+3 Ω divider → I=2, Vmid=6, P=8+12=20 W; current source 1 A into 2 Ω → V=2, load 2 W, source delivered 2 W; multi-source network (10 V, 4 V, 2 Ω, 6 Ω) matches analytic branch currents/powers (source V2 absorbs −12 W, total source delivered = load = 34.667 W), KCL/KVL residual ≤1e-10.
- Topology/guards: per-component deterministic auto-grounds (`m0`,`n0`), explicit grounds valid, two-ground/missing-ground refused, element/node permutation invariant, stale revision refused; contradictory voltage-source loops (parallel/three-source KVL) refused `REFUSED_CONTRADICTORY_IDEAL_SOURCES`; consistent redundant ideal loops refused `REFUSED_SINGULAR_IDEAL_SOURCE_LOOP`; open current source refused contradictory; zero-current open source refused singular; negative/zero R, nonfinite value, unknown/unused node, self-loop, duplicate element ID, invalid revision, budget, stale revision refused atomically with no partial fields/input mutation.
- Open circuit: ideal V source alone → V present, current 0, load 0, source power 0.
- **Coupling to existing verified thermal API (audit = callable/supported):** C++ native test initializes `FThermalSession` for catalogue `Copper` (0.2 kg, 300 K) and applies Joule heat from V=10/R=2 (P=50 W, dt=0.01 s → Q=0.5 J) once via `ApplyThermalEnergy`: ledger energy conserved, applied 0.5 J, temperature rises; second 0.5 J step raises temperature further (no reset) with internal energy increment equal to Q. Python cumulative adapter `CoreThermalSink` over existing `run_thermal`/`spf-core` CLI: two 0.01 s steps (0.5 J each) final state matches direct API call with total 1.0 J (T=300.005615 K, E=53341 J, Copper solid, ledger `CONSERVED`), matches one 0.02 s request (1.0 J), each accepted request invokes API once, electrically integrated work = Joule heat, thermal internal energy change = heat, residuals ~0, declared losses 0, compensation 0.
- Fixed-R constant-C analytic fixture: C=10 J/K, V=10/R=2, 10×0.1 s steps → Q=50 J, T=305 K exact, electrical work=heat=50 J.
- Variable R(T) pure reference fixture (explicit non-catalogue R0=2 Ω, α=0.003/K, C=10 J/K, T0=300 K, valid [280,400], fixed I=1 A): analytic `T(10s)=302.006012018021 K`; forward-Euler staggered coupling errors 2.4141e-4 / 1.2071e-4 / 6.0359e-5 K at dt 0.4/0.2/0.1 s; observed orders 0.9999 / 0.9999; stability limit refusal when index >1 (`REFUSED_COUPLING_STABILITY_LIMIT`, no mutation).
- Thermal runaway outside valid material model: high power 2000 J step into C=10 J/K, valid max 400 K → `REFUSED_OUT_OF_VALID_TEMPERATURE_RANGE`; temperature stays 300 K, revision/journal/state unchanged; no undocumented clamp.
- Request journal/rollback: same request_id + same payload returns `idempotent_replay=true` with no second thermal update; same request_id + different dt → `REFUSED_REQUEST_ID_CONFLICT`; stale expected revision and invalid dt refused; state dict/counters unchanged on all refusals.
- Sever/revision event (Python reference only): series V=10, R1=2 Ω, R2=3 Ω (I=2 A) → sever R2 creates revision 2; solving old circuit with expected revision 2 refused stale; solving new circuit gives R1 current 0, node n1=10 V, load 0 W, source delivered 0 W; no hidden path; unknown element/stale sever refused.
- Seeded differential corpus seed `20261222`: 32 cases (24 valid, 8 refusal), 501 numeric checks, 8/8 refusal matches, **0 mismatches**, worst error/tolerance `7.10e-06`; Python repeat semantic exact; C++ driver repeat semantic exact.
- Negative controls: 15/15 detected (voltage/current/power mutations, contradictory/redundant loops, open current source, negative R, missing fixture, nonfinite, unused node, stale, atomic no partial fields, conflict, replay no double apply, runaway no clamp).
- Benchmark (CPython dense MNA reference; 5 warmup + 30 repeats; raw values in raw JSON; `UE_SPEEDUP=NOT_MEASURED`):
  - 4 nodes / 6 elements: median 0.1116 ms (p95 0.1574, max 0.6618), tracemalloc peak 4,656 B; KCL ≤2.33e-15 A, KVL 0, power residual ≤7.11e-15 W; deterministic repeat exact.
  - 16 nodes / 30 elements: median 0.4528 ms (p95 0.7328, max 0.7961), peak 27,912 B; KCL ≤1.33e-15 A, power residual ≤3.55e-15 W.
  - 64 nodes / 126 elements: median 4.3756 ms (p95 5.0961, max 5.3061), peak 209,816 B; KCL ≤1.33e-15 A, power residual ≤2.84e-14 W.
- Native C++17 `Core/include/spf/Circuits.h`, `Core/src/Circuits.cpp`, line-protocol `Core/cli/circuit_driver.cpp`, native tests `Core/tests/test_circuit.cpp` 29/29 PASS (`/W4 /permissive- /utf-8`), built offline via additive `Tools/build_em_core.ps1`. Gate runner `Tools/run_circuit_gate.py`; tests `Tests/test_circuits.py`; allowlisted CLI/MCP suite `dc_circuit_electrothermal` (MCP tool count unchanged 21).

## Capability matrix / limits

| Capability | Status |
|---|---|
| Lumped DC resistor/source graph MNA (Python+C++) | `REFERENCE_VERIFIED_SCOPED` / `NATIVE_PARITY_VERIFIED_SCOPED` |
| Explicit conductor R=ρL/A + linear R(T) fixture | `REFERENCE_VERIFIED_SCOPED` (catalogue properties UNKNOWN, explicit fixture only) |
| Joule heating to existing verified thermal API | `REFERENCE_VERIFIED_SCOPED` (C++ stateful FThermalSession test + Python cumulative adapter; ledger conserved) |
| Variable R(T) coupled convergence | `PURE_REFERENCE_CONSTANT_HEAT_CAPACITY_FIXTURE_VERIFIED` (not catalogue thermal model) |
| Circuit sever/revision event | `REFERENCE_ONLY_PYTHON` |
| Optional RC transient | `DEFERRED_NOT_IMPLEMENTED` |
| AC/full Maxwell/RLC/motors | `NOT_IMPLEMENTED` / excluded by DC gate |
| ngspice external comparator | `NOT_RUN_NOT_INSTALLED` |
| Production topology integration | `NOT_STARTED_OFF` |

Not spatial conductor physics, not AC/transient, not electrochemistry/arcs/breakdown, not spatial thermal transport; lumped graph only; ideal sources external authority; no physical cutting-law/actuator/UE integration; owner/independent review pending. Pack A/B/C implementation complete; future gate planning E applies (recommended next bounded step documented in final pack summary).
