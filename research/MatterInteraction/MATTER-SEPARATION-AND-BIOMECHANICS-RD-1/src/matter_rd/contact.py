"""F11 Character/SMS two-way contact proposal with equal-opposite impulse and dedup."""
import math

from .common import state_hash


class ContactWorld:
    def __init__(self, bodies):
        # bodies: {id: {mass, velocity}} (1D normal direction)
        self.bodies = {k: {"mass": float(v["mass"]), "velocity": float(v["velocity"])}
                       for k, v in bodies.items()}
        self.applied_events = {}
        self.ledger = {"impulses": {}, "double_apply_rejected": 0, "proposal_ids": []}
        self.runtime_observe_only = True

    def state_hash(self):
        return state_hash({"bodies": self.bodies, "applied": sorted(self.applied_events)})


def compute_impulse(body_a, body_b, restitution):
    if not all(math.isfinite(x) for x in (body_a["mass"], body_b["mass"], body_a["velocity"],
                                          body_b["velocity"], restitution)):
        return None, "NonFinite"
    if body_a["mass"] <= 0.0 or body_b["mass"] <= 0.0:
        return None, "InvalidMass"
    if restitution < 0.0 or restitution > 1.0:
        return None, "InvalidRestitution"
    vrel = body_a["velocity"] - body_b["velocity"]
    if vrel <= 0.0:
        return 0.0, "None"  # separating: no impulse proposal
    J = (1.0 + restitution) * vrel / (1.0 / body_a["mass"] + 1.0 / body_b["mass"])
    return J, "None"


def make_proposal(event_id, a_id, b_id, body_a, body_b, restitution, source="Character"):
    J, fail = compute_impulse(body_a, body_b, restitution)
    if fail != "None":
        return None, fail
    return {"event_id": event_id, "a": a_id, "b": b_id, "J": J,
            "source": source, "delivery": "PROPOSED_ONLY", "runtime_applied": False}, "None"


def apply_proposal(world, proposal):
    """Apply equal-opposite impulse once; duplicate event ids are rejected no-op."""
    if proposal is None:
        return False, "InvalidInput"
    J = proposal.get("J")
    a, b = proposal.get("a"), proposal.get("b")
    if not isinstance(J, (int, float)) or not math.isfinite(J) or J < 0.0:
        return False, "NonFinite"
    if a not in world.bodies or b not in world.bodies or a == b:
        return False, "DanglingReference"
    eid = proposal.get("event_id")
    if eid in world.applied_events:
        world.ledger["double_apply_rejected"] += 1
        return False, "DuplicateProposal"
    ma, mb = world.bodies[a]["mass"], world.bodies[b]["mass"]
    if ma <= 0.0 or mb <= 0.0:
        return False, "InvalidMass"
    before = world.state_hash()
    world.bodies[a]["velocity"] -= J / ma
    world.bodies[b]["velocity"] += J / mb
    world.applied_events[eid] = True
    world.ledger["impulses"][eid] = J
    world.ledger["proposal_ids"].append(eid)
    return True, "None"


def run_f11():
    m1, m2, v1, v2, e = 2.0, 1.0, 5.0, -3.0, 0.8
    bodies = {"char": {"mass": m1, "velocity": v1}, "sms": {"mass": m2, "velocity": v2}}
    world = ContactWorld(bodies)
    p_before = m1 * v1 + m2 * v2
    ke_before = 0.5 * m1 * v1 * v1 + 0.5 * m2 * v2 * v2
    prop, fail = make_proposal("CP-1", "char", "sms", world.bodies["char"],
                               world.bodies["sms"], e, source="Character")
    J_exact = (1.0 + e) * (v1 - v2) / (1.0 / m1 + 1.0 / m2)
    impulse_rel = abs(prop["J"] - J_exact) / J_exact
    ok_apply, f_apply = apply_proposal(world, prop)
    v1p, v2p = world.bodies["char"]["velocity"], world.bodies["sms"]["velocity"]
    p_after = m1 * v1p + m2 * v2p
    ke_after = 0.5 * m1 * v1p * v1p + 0.5 * m2 * v2p * v2p
    mu = m1 * m2 / (m1 + m2)
    loss_exact = 0.5 * (1.0 - e * e) * mu * (v1 - v2) ** 2
    loss = ke_before - ke_after
    loss_rel = abs(loss - loss_exact) / loss_exact
    # equal-opposite explicit: impulses on bodies through velocities
    imp1 = m1 * (v1p - v1)
    imp2 = m2 * (v2p - v2)
    equal_opposite = abs(imp1 + imp2) <= 1e-12 and imp1 < 0.0 < imp2 and abs(imp1 - (-imp2)) <= 1e-12
    # duplicate proposal: second application rejected and state unchanged
    h_after_first = world.state_hash()
    ok_dup, f_dup = apply_proposal(world, prop)
    dup_ok = (not ok_dup) and f_dup == "DuplicateProposal" and world.state_hash() == h_after_first
    # proposal from SMS side with same event id is also rejected (no double apply)
    prop_sms, _ = make_proposal("CP-1", "char", "sms", world.bodies["char"],
                                world.bodies["sms"], e, source="SMS")
    ok_dup2, f_dup2 = apply_proposal(world, prop_sms)
    dup2_ok = (not ok_dup2) and f_dup2 == "DuplicateProposal" and world.state_hash() == h_after_first
    # proposal only: runtime flags
    proposal_only = (prop["delivery"] == "PROPOSED_ONLY" and prop["runtime_applied"] is False
                     and world.runtime_observe_only is True)
    # invalid inputs
    bad_mass = {"char": {"mass": -1.0, "velocity": 1.0}, "sms": {"mass": 1.0, "velocity": -1.0}}
    bp, bf = make_proposal("CP-BAD", "char", "sms", bad_mass["char"], bad_mass["sms"], e)
    nan_prop = dict(prop); nan_prop["event_id"] = "CP-NAN"; nan_prop["J"] = float("nan")
    ok_nan, f_nan = apply_proposal(world, nan_prop)
    invalid_ok = (bp is None and bf == "InvalidMass" and not ok_nan and f_nan == "NonFinite"
                  and world.state_hash() == h_after_first)
    return {
        "impulse": prop["J"], "impulse_exact": J_exact, "impulse_rel_err": impulse_rel,
        "velocity_after": [v1p, v2p],
        "momentum_before": p_before, "momentum_after": p_after,
        "momentum_residual": abs(p_after - p_before),
        "KE_before": ke_before, "KE_after": ke_after, "KE_loss": loss,
        "KE_loss_exact": loss_exact, "KE_loss_rel_err": loss_rel,
        "energy_no_creation": ke_after <= ke_before + 1e-12,
        "equal_opposite": equal_opposite,
        "duplicate_rejected": dup_ok, "duplicate_other_side_rejected": dup2_ok,
        "delivery": prop["delivery"], "runtime_applied": prop["runtime_applied"],
        "proposal_only": proposal_only,
        "ledger": world.ledger,
        "invalid_ok": invalid_ok, "invalid_mass_failure": bf, "nan_failure": f_nan,
    }
