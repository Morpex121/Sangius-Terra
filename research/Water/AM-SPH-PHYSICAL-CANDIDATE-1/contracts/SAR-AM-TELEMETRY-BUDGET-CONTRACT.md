# SAR ↔ AM read-only telemetry and budget proposal contract (v1, proposal only)

Status: **CONTRACT_PROPOSAL_ONLY** — no SAR or Game runtime bridge/edit. SAR observed head
`20b3162ca1ce0ee64bca16523cc376f42d8fab24` (`SAR-SPF-AUDIT-REMEDIATION-1` local verified;
`SAR_SCHEMA_MATCH=false`; `runtime_integration=false`; `actuator_grant=NONE_IN_THIS_GATE`;
`automatic_actuator=false`); SPF-SAR-2.1 contract pin
`433341086bc3736dafd903958c085bda9c60a774`. This contract only specifies what AM may expose
read-only and what SAR may propose; it does not grant SAR any physical mutation or actuator.

## Authority and hard prohibitions

- **AM/SimLoadGovernor owns** physical stepping, CFL parameters, caps, particle state, REST/wake/
  merge semantics. Existing local authority remains `USimLoadGovernorSubsystem` +
  `WaterSph::FCore` (`ActiveCapLocal 512`, `ActiveCapGlobal 4096`, `HardParticleLimit 4096`,
  FrameBudgetMs 33.3, levels 0..3, cap scales 1/0.5/0.25).
- **SAR owns** budget/priority/optional proposals only; SAR proposals are advisory soft targets,
  never hard limits. `automatic_actuator=false`, `actuator_grant=NONE_IN_THIS_GATE`,
  `physical_caps_modified=false`, `protected_support_released=false`.
- **CFL cannot be overridden by budget**: proposal schema requires `cfl_override=false`; any
  request to change `CflSafety`, acoustic/advective/viscous/acceleration coefficients,
  `MaxSubsteps`/`MaxPairVisits` refusal policy, or force dt above CFL limit is refused
  `CFL_OVERRIDE_FORBIDDEN`. If work budget is exhausted, candidate returns explicit
  `CFL_WORK_EXHAUSTED`; budget never increases dt or bypasses the post acoustic check.
- Budget proposals map only to existing SimLoadGovernor graduation levels 0..3; they cannot
  change `FCore.Params` directly, cannot delete/sleep matter, cannot relax REST criteria. A level
  change only lowers/restores `ActiveCapLocal/Global` through existing `EnforceCaps` path and
  telemetry only for VfxCapScale.
- Units/statuses follow SPF-SAR-2.1 vocabulary: every telemetry component has explicit
  `kind/unit/status/value/confidence/sample_age_s/environment`; non-measured/unknown/not-applicable
  require null value/confidence/sample_age; absence is never zero or savings. Current SAR
  accounting accepts MEMORY/MB only; proposal resource vector is therefore restricted to
  `kind=MEMORY, unit=MB`, `is_hard_limit=false`; unsupported dimensions fail closed.

## Telemetry payload (AM → SAR, read-only)

`contract_version="sar-am-telemetry-budget.v1"`, `provider="AM_WATER"`, `authority{...}`,
`epoch{epoch,generation,state_revision,material_revision,solver_revision}`,
`telemetry{cfl_state{read-only coefficients/safety/max_substeps/max_pair_visits},
caps{active_cap_local,active_cap_global,hard_particle_limit,read_only_physical_cap:true},
governor{frame_budget_ms,calm_p95_ms,levels,cap_scales,eval_interval_s},
counters{grains,substeps,pair_visits,cfl_refusals,work_exhausted},
resource_vector[]}`. Example measured values are standalone/offline diagnostic only and carry
`status="MEASURED_STANDALONE"`, `environment="STANDALONE"`; no UE/FPS claim. `NOT_MEASURED`/
`NOT_APPLICABLE` components use null values. No per-turn credentials/transport/auth claimed.

## Proposal payload (SAR → AM, advisory only)

`proposal{proposal_id, epoch{...}, locality{world_id,zone_id,body_id}, requested_level 0..3,
soft_target{kind:"MEMORY",unit:"MB",value_mb,is_hard_limit:false}, cfl_override:false,
physical_caps_modified:false, protected_support_released:false, automatic_actuator:false,
actuator_grant:"NONE_IN_THIS_GATE", decision enum REQUESTED/ACCEPTED/REFUSED/PENDING/UNRESOLVED}`.
Validation rules: stale epoch/generation/revision -> `STALE_EPOCH`; duplicate proposal_id ->
idempotent no double credit; any true override/actuator/caps modification -> refused typed;
requested level maps to existing governor level only. No runtime bridge/transport implemented.

Machine schema/fixtures/tests: `sar_am_telemetry_budget.v1.schema.json`,
`contracts/sar_am_fixtures.json`, `tools/sar_contract_check.py`; evidence
`evidence/sar-contract.json`.
