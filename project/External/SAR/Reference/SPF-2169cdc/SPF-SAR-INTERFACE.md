# SPF <-> SAR INTERFACE CONTRACT v1

Status: **CONTRACT ONLY** (`Integration/SAR/spf-sar-interface.schema.json`, fixture `spf-sar-interface.fixture.json`).
No automatic physics actuator is granted in SPF-THERMAL-BRIDGE-1. SAR is not modified.

## Observed external state

`C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime` exists and was read READ-ONLY. At observation time it had no git commit (`git log` reported no commits yet; files were untracked), including `SPF-UE-INTERFACE.md`, `RESOURCE-BUDGET-CONTRACT.md`, `ADAPTIVE-CONTROLLER-CONTRACT.md`, `WORK-SCHEDULER-CONTRACT.md`, and `ACTUATOR-REGISTRY.json`. Because no pinned committed interface exists, SPF prepares this minimal versioned schema/fixture without changing SAR. The observed SAR contracts agree on the ownership split used here: SPF owns physical admissibility/state/required support; SAR owns planning/budget/priority/queues; Unreal/Chaos owns native execution/collision lifecycle.

## Authority split

- **SPF** describes available physical operations, admissibility predicates, read-only physical hard caps, protected state/support, validity epoch, transition preconditions, and accepts/refuses/pends/unresolves SAR proposals.
- **SAR** may propose budget envelopes, soft targets, priority and optional adaptation options; it cannot mutate physical caps, matter/solver state, or required support.
- **Unreal/Chaos** remains owner of rigid/contact/collision lifecycle. No physics actuator is implemented by this contract.
- Residency policy is **not duplicated**: the 3D protected-support/aging policy remains in SPF research/evidence, and SAR only receives admission status/allowed optional capacity through the contract.

## Protected-support invariant (regression fixture)

`Core/python/spf/representation_3d.py` now implements and tests:
1. Mandatory required support (including dormant/sleeping bodies) is admitted deterministically every tick and is **never aged, rotated, preempted or silently released**.
2. Aging/round-robin applies **only** to optional/preload cells in remaining capacity after mandatory support.
3. If mandatory required cells exceed the hard cap, admission is explicitly `REFUSED` with reason `MANDATORY_REQUIRED_OVER_HARD_CAP`; all unsatisfied required cells are reported, optional admission is zero, and no silent release occurs.
4. Fixture metrics: 20 mandatory + 80 optional, budget 40 → mandatory stable, aging grants all 80 optional (max optional wait 3 ticks) while FIFO starves 60 optional; mandatory=60 over cap=40 → REFUSED, 60 unsatisfied required, 0 optional admitted.

## Contract fields

Schema version `1.0`: authority, validity_epoch, physical_operations, safe_adaptation_options, hard_resource_caps (read-only physical caps), soft_targets, protected_state (SPF/solver-owned, immune to SAR mutation), protected_support, transition_preconditions, decision (`ACCEPTED/REFUSED/PENDING/UNRESOLVED`, explicit accepted/refused/pending/unresolved options, `physical_caps_modified=false`, `protected_support_released=false`). Costs carry explicit units and estimated/measured status; temporary peaks and locality are explicit. No automatic physical actuator (`automatic_actuator=false`, `actuator_grant=NONE_IN_THIS_GATE`).

## Limits

- Contract/fixture only; no SAR integration, no runtime trust/protocol transport.
- No packaged-runtime/UE actuator claim; thermal bridge is a direct native API (`DIRECT_API_ONLY` in fixture).
- The fixture's 40-chunk/33.3 ms values are project fixture/example inputs, not universal SPF laws or measured UE timing.
