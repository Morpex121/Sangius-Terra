# STATE-CONTRACT-CANDIDATE — proposed, NOT ratified

Status: `CANDIDATE / REVIEW_PENDING / NOT_RATIFIED_BY_AGENT`. This document separates EXISTING API, PROPOSED API and BLOCKED items. Nothing here is a contract ratification or production acceptance.

## 1. Authority map (verified against pinned documents; evidence/gate-f.json)

| Subsystem | Current pinned status / role | Existing scope (verified markers) | Proposed use in unified core | BLOCKED / not claimed |
|---|---|---|---|---|
| SPF (`f57118e`) | properties/laws within real contract; reference verified scoped | `MATTER_SEPARATION_REFERENCE=VERIFIED`; `NATIVE_STATEFUL_FACADE=VERIFIED_SCOPED`; `PRODUCTION_INTEGRATION=NOT_STARTED_OFF`; property functions core verified, no UE | property record authority target (CSV), matter-separation core reuse, transaction envelope pattern (`spf.state.v1` prepare/commit/abort/replay) | UE/production integration, mixed resolution SPH, universal SPH stepping; no invented laws |
| AM/SPH (`de40b0c4`, candidate `37700454`) | computational owner candidate only after verification | AM-SPH frozen for central integration with open blockers; production SPH stepping OFF; mixed-resolution unsupported; local CFL candidate verified offline | consumer of core state; candidate C1/C2 policy reference | production stepping, REST non-termination fix, merge/split Uc compensation, terrain contact, UE port |
| SMS (`0313e4eb`) | structural remediation evidence; REVIEW_PENDING | Gate B FAIL (PD primary NOT_REACHED, FEM FAIL), Gate C FAIL, D/E/F PARTIAL, 9/9 mutations caught | optional damage/plasticity fields in state model; no universal strength; mechanical join != mixing | fracture objectivity open; no solver selected; no production integration; not UE verified |
| WGS (`4da50c0d`) | stable entity generation, TEST_ONLY offline candidate | `WGS_INTEGRATION_CANDIDATE_READY` (offline TEST_ONLY); no production/runtime grant; region replay refuses edited/deleted; WMS unavailable fails closed | entity ID/lineage namespace for future generated bodies (e.g. `mc:*` separate from WMS tree IDs) | production generation, runtime actuator, WMS/SPF/ARS/SAR grant; no WMS tree ID rewrite |
| WMS (`d46865db`) | persistence in confirmed scope only | `WMS_INTEGRATION_READY_BLOCKED`; accepted historical code `89026028`; current candidate `ca098220` blocked review; copper v1 scope; not universal persistence | storage owner for versioned envelope when a water/wider provider is separately ratified | water provider, quiescence contract, cold restore for all bodies, tombstone/forget runtime, universal persistence; never rewrite tree IDs |
| ARS (`f7a0f533`) | representation only, not physics source | ARS integration partial / frozen with open blockers; 22/22 native CPU automation; external contracts NOT_VERIFIED; owner visual acceptance PENDING; no production source changes | read-only visual snapshot/invalidation port from canonical state | physics authority, D3D12 full matrix, runtime LOD transitions, production acceptance |
| SAR (`20b3162c`) | observe-only MEMORY/MB, not actuator | `SAR_REMEDIATION_VERIFIED_LOCAL`; `SAR_SCHEMA_MATCH=false`; `actuator_grant=NONE_IN_THIS_GATE`; `automatic_actuator=false`; contract-only, MEMORY/MB only, no runtime bridge/physics/actuator | read-only telemetry/budget proposals to existing `SimLoadGovernor` later | actuator, runtime bridge, physics law, independent acceptance (still local) |

## 2. Proposed state envelope `mc.state.v1` (solver-optional fields explicit)

Canonical units: SI double (kg, m, s, K, J, J/(kg·K), J/kg, kg·m/s, kg·m²/s, Pa). No UE cm inside core; adapters convert at boundary.

Required envelope fields:
- `schema_version` = `"mc.state.v1"`, `state_id` (stable string), `revision` (uint monotonically increasing), `owner` (single authoritative owner token), `units` = `"SI"`.
- `components[]`: `{material_id, mass_kg, specific_enthalpy_J_per_kg, source in {approved,legacy}, damage[0..1], plastic_deformation>=0}`; sum mass > 0; mass fractions sum 1 ± 1e-12.
- `mass_kg`, `volume_m3`, `density_kg_m3=mass/volume`, `total_enthalpy_J=sum(m_i*h_i)`.
- `com_m[3]`, `momentum_kg_m_s[3]`, `spin_L_kg_m2_s[3]`, `inertia_kg_m2[3]`, `omega_rad_s[3]`; derived `angular_momentum_about_origin = com × p + spin_L`, `kinetic_energy = p²/(2m)+½ω·Iω`.
- Derived thermal readout: `temperature_K`, `phase` in {Solid,Liquid,Gas,Plasma}, `solid_fraction/liquid_fraction/gas_fraction` sum 1 ± 1e-12 (partial phases allowed; Plasma NOT_MODELED).
- `lineage[]`, `bonds[]` (`{a,b,kind in {CONTACT,BOND,SEPARATE}, strength:"NOT_MODELED"}`), `ledger[]` entries `{event, source, delta_energy_J, delta_mass_kg, revision_before, revision_after, operation_id}`.

Optional (only where a solver actually owns them; not mandatory for all): `deformation`/`plastic_deformation`, `damage`, `inertia_tensor_kgm2` full tensor (SPF separation supplies exact), `specific_charge_C_per_kg` (charge only if known for all regions), per-component phase/temperature entries (mixture regions hold own T, never summed). Reference state: `h_i(0 K)=0`; piecewise linear cp_solid/cp_liquid/cp_gas plus latent plateaus. No pressure/EOS dependence is claimed unless a valid model exists; pV work / internal-vs-enthalpy difference is `NOT_MODELED` for condensed prototype (reported explicitly); U and H are distinct concepts in report/contract, not conflated. Cast/Contact/Cooling tags are accounting labels only, never additive physical energy.

## 3. Transaction contract candidate (tested in prototype; not ratified)

Single owner per canonical state_id. Operations: `prepare(tx_id, base_revision, payload)` -> deterministic payload hash; `commit(tx_id)` -> atomic apply or refusal; `abort(tx_id)` discards; exact replay `(tx_id, same hash)` returns `NOOP_EXACT_REPLAY`; same tx_id different payload -> `REFUSED_TX_CONFLICT`; stale `base_revision != current.revision` -> `REFUSED_STALE_REVISION`; invariant violation/negative enthalpy/unknown source -> refusal with state byte-unchanged (copy-on-write). Measured tests (evidence/gate-f.json, gate-d.json): commit/replay/conflict/stale/negative rollback/abort/merge replay all pass; envelope validates schema/state_id/revision/owner/units/mass/source/enthalpy; legacy adaptation converts UE cm/s -> SI m/s explicitly and refuses unknown units.

Existing API (do not rename/rebind): Game `FMaterialProfile::EnthalpyJPerKgAtTemperature/GetStateFromEnthalpy/AddHeatEnergy`, `UMaterialStateComponent::ApplyHeatEnergy`, `URuneEffectSolver::BuildEffectPackage`, `URunePhysicsComponent::ApplyCast`, `WaterSph::FCore`/`FVolume`/`FLedgerEntry`, `ZoneBodyPersistence::SnapshotBody`, SPF `matter_separation.compute_cut/validate_proposal/ReferenceLedger`, SPF `StatefulFacade` prepare/commit/abort, WMS contract candidate, WGS test-only adapters, ARS read-only representation, SAR recommendation-only.

Proposed API (new, under this R&D only; future integration requires owner approval): `mc.state.v1` envelope + `mc_transfer.prepare/commit/abort` with the above invariants; `state_from_material_record(record, T, mass)` explicit property provenance; adapter `from_ue_cm_legacy(record)` explicit conversion; property source registry refusing unknown ids; solver capability tags (which optional fields are required by AM/SPH/SMS solver).

BLOCKED: production state transfer without owner-ratified single owner (AM/SPH execution owner still blocked by production stepping OFF and open physics blockers); WMS water provider and quiescence; ARS/SAR runtime bridges; SMS damage/fracture solver adoption (REVIEW_PENDING, Gate B FAIL); any actuator grant; UE verification (no UE/UBT/GPU/Monolith run here); contract ratification. No self-ratification by agent.

## 4. Integration order (minimal, future separate gates) and rollback

1. Owner ratification of property authority + Water variant + Copper t_boil anomaly; implement resolver + initialization fix with tests (separate UE slot for UE tests).
2. Ratify `mc.state.v1` semantics mapping onto SPF `spf.state.v1` envelope; WMS water provider schema/quiescence separate gate.
3. AM/SPH integration only after owner SPH model bundle decision and UE re-baseline; keep production SPH stepping OFF until then.
4. ARS read-only snapshot port; SAR observe-only telemetry/budget mapping (never actuator).
5. SMS stays evidence-only REVIEW_PENDING; no solver selection; WGS entity generation stays TEST_ONLY until production gate.
6. Rollback: this package is isolated under `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1/`; removing that directory returns to baseline `edf378e7`. Future features must default OFF, single-owner atomic, and never roll back WMS newer revisions/tombstones.
