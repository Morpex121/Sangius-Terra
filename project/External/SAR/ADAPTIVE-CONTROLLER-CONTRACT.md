# ADAPTIVE-CONTROLLER-CONTRACT

Status: CURRENT_CORE_CONTRACT. Implementation: `Core/include/sar/AdaptiveController.h`, `Core/src/AdaptiveController.cpp`.

## Cycle

collect -> normalize -> diagnose -> protect mandatory work -> choose admissible actions -> reserve transition resources -> dispatch -> ack -> observe -> update estimates.

## Lanes

1. **Fast admission lane** — hard caps/critical thresholds; one bounded step down per evaluation with `fast_cooldown_ms`; never physical caps.
2. **Slow feedback lane** — evaluated every `eval_interval_ms` (250 ms) on time-window p95 (2000 ms, >=8 samples): sustained pressure `dwell_windows` (2) + cooldown `min_transition_interval_ms` (3000 ms) -> one reversible quality step down. Calm/headroom/cooldown/calm_hold_ms (8000 ms after downgrade, 4000 ms between upgrades) -> one gradual step up within user min/max range.

## Diagnosis & protection

- Pressuring resource only: CPU-only overload acts on CPU quota; GPU/render overload acts on GPU decorative quality; VRAM budget shrink acts on VRAM streaming; VFX pool full acts only on VFX admission. No cross-resource coupling by default.
- VFX pool full is a count threshold for separate VFX admission, not automatic GPU/frame escalation. With no registered actuator it emits explicit `UNRESOLVED` + `missing_actuator:vfx_admission`; CPU/GPU/SPH caps unchanged. Historical BASELINE_MODEL still escalates L0-L3 on VFX full; trace D demonstrates the contrast.
- Physical caps/support are never changed (`physical_caps_modified=false`); SAR records physical pressure observations only.
- If frame p95 exceeds target but no valid resource scope is above soft target, SAR records unattributed pressure event and takes no unsafe action.

## Telemetry safety

- NaN/Inf/negative/absurd metric -> invalid metric counted, excluded; resource Unknown holds (no pressure/upgrade decision).
- Reordered/non-increasing timestamp -> snapshot ignored, counted.
- Duplicate/non-increasing sequence -> snapshot ignored, counted.
- `telemetry_age_ms > max_telemetry_age_ms` (500 ms) -> stale hold; calm dwell restarts; no upgrades.
- Calm upgrades require fresh telemetry, calm thresholds, headroom projection and reserve; stale telemetry never upgrades.

## ACK semantics

- `APPLIED`: level updated once; VRAM credits freed amount once.
- `PENDING`: level not updated yet; resource not credited; subsequent decisions for that actuator blocked until completion.
- `FAILED/REFUSED`: old level retained; decision status UNRESOLVED/obligation recorded; cooldown/unresolved repeat 5000 ms; no infinite retry spam.
- Duplicate decision id/ACK ignored; owner conflict refused; missing actuator explicit UNRESOLVED.
- Decision ids deterministic (`d<seq>-<action>-<from>to<to>`), ordering deterministic; replay hash in evidence.

## SHADOW / recommendation-only mode (SAR-UE-SHADOW-1)

- `AdaptiveController::SetRecommendationOnly(true)` (default false) runs the exact same diagnosis/hysteresis/ladder policy but never dispatches to an actuator and never mutates real settings. Decision status becomes `RECOMMENDED_NOT_APPLIED` for quality steps; at minimum quality floor or impossible constraints it remains explicit `UNRESOLVED` with reason. Internal recommended levels are exposed as recommendations only (`applied_by_shadow:false`).
- Plugin runtime attaches no actuator registry, keeps bounded recommendation/telemetry rings, labels every recommendation with resource cause, evidence window/p95, reason, estimated benefit/unit, validity expiry, expected provider and action status; actual actions applied = 0.
- Fail-closed: if the UE telemetry provider is unavailable, shadow runtime records timing only and produces no recommendation.

## Legacy compatibility baseline

`LegacyGovernor` is a standalone `BASELINE_MODEL` port of SIM-LOAD-C2 policy (time-window p95 ring 2048, min 8 samples, eval 0.25 s, rise 2 windows, calm 8 s p95<28, cooldown 3 s, L0..L3, caps 512/4096 scaling 0.5/0.25, grain pressure 90%, VFX full/body triggers, unresolved warning 5 s). It is NOT the original UE runtime; historical UE passes remain historical evidence.
