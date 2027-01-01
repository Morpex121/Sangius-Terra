#!/usr/bin/env python3
"""Independent Python reference (exact Fraction arithmetic, integer units) for C1.
Written from the spec, not from the C++ code: brute-force tick simulation plus a
closed-form segment evaluation. Used to cross-check the C++ implementation.
"""
from fractions import Fraction as F
import json, sys, math

def scenarios():
    return {
        "S1_event_183": dict(stock0=6000, cap=12000, inflow0=100, inflow1=220,
                             consume=160, grant=2500, T=F(183), tick=F(1)),
        "S2_event_182_5_early_exhaust": dict(stock0=6000, cap=12000, inflow0=100, inflow1=220,
                                             consume=160, grant=2500, T=F(365, 2), tick=F(1, 2)),
        "S3_event_182_5_late_exhaust": dict(stock0=8000, cap=12000, inflow0=180, inflow1=80,
                                            consume=160, grant=2500, T=F(365, 2), tick=F(1, 2)),
    }

def fmt(x):
    if isinstance(x, F):
        return str(x.numerator) if x.denominator == 1 else f"{x.numerator}/{x.denominator}"
    return str(x)

def apply_segment(s, p, t0, dur, rate):
    d = int(dur * rate)
    assert F(d) == dur * rate, "non-integer quantity"
    if d >= 0:
        raw = s["stock"] + d
        if raw > p["cap"]:
            s["spilled"] += raw - p["cap"]
            s["stock"] = p["cap"]
        else:
            s["stock"] = raw
    else:
        need = -d
        if s["stock"] > need:
            s["stock"] -= need
        elif s["stock"] == need:
            s["stock"] = 0
            if not s["depleted"]:
                s["depleted"] = True
                s["dep_time"] = t0 + dur
        else:
            s["unmet"] += need - s["stock"]
            if not s["depleted"]:
                s["depleted"] = True
                s["dep_time"] = t0 + F(s["stock"], -rate)
            s["stock"] = 0

def apply_grant(s, p):
    raw = s["stock"] + p["grant"]
    if raw > p["cap"]:
        s["spilled"] += raw - p["cap"]
        s["stock"] = p["cap"]
    else:
        s["stock"] = raw

def new_state(p):
    return dict(stock=p["stock0"], spilled=0, unmet=0, depleted=False,
                dep_time=None, steps=0)

def stepped(p, H):
    N = int(F(H) / p["tick"])
    s = new_state(p)
    for j in range(N):
        t0 = p["tick"] * j
        if t0 == p["T"]:
            apply_grant(s, p)
        rate = (p["inflow0"] - p["consume"]) if t0 < p["T"] else (p["inflow1"] - p["consume"])
        apply_segment(s, p, t0, p["tick"], rate)
        s["steps"] += 1
    if F(H) == p["T"]:
        apply_grant(s, p)
    return s

def event_driven(p, H):
    """Closed-form transitions at the nearest event boundary: horizon, event instant T,
    capacity hit, exhaustion instant. Steps = transitions applied (incl. grant)."""
    s = new_state(p)
    H = F(H); T = p["T"]
    t = F(0)
    rate = p["inflow0"] - p["consume"]
    while t < H:
        seg_end = H
        if t < T < H:
            seg_end = T
        stop = seg_end
        internal = False
        if rate > 0 and s["stock"] < p["cap"]:
            cand = t + F(p["cap"] - s["stock"], rate)
            if cand < seg_end:
                stop = cand; internal = True
        elif rate < 0 and s["stock"] > 0:
            cand = t + F(s["stock"], -rate)
            if cand < seg_end:
                stop = cand; internal = True
        apply_segment(s, p, t, stop - t, rate)
        s["steps"] += 1
        t = stop
        if internal:
            continue
        if t == T and t < H:
            apply_grant(s, p); s["steps"] += 1
            rate = p["inflow1"] - p["consume"]
            continue
        if t == T and t == H:
            apply_grant(s, p); s["steps"] += 1
            break
        break
    return s

def state_tuple(s):
    return (s["stock"], s["spilled"], s["unmet"], bool(s["depleted"]),
            fmt(s["dep_time"]) if s["depleted"] else None)

def main():
    out = {"scenarios": {}, "rows": [], "sweep": {}, "diffs_vs_cpp": []}
    for name, p in scenarios().items():
        hs = [F(1), F(30), F(365), p["T"]]
        if name == "S1_event_183":
            hs += [F(100), F(101)]
        elif name == "S2_event_182_5_early_exhaust":
            hs += [F(100)]
        else:
            hs += [F(665, 2)]
        out["scenarios"][name] = {k: fmt(v) if isinstance(v, F) else v for k, v in p.items()}
        for H in hs:
            for mode, fn in (("stepped", stepped), ("event", event_driven)):
                s = fn(p, H)
                out["rows"].append(dict(scenario=name, horizon=fmt(H), mode=mode,
                                        stock=s["stock"], spilled=s["spilled"], unmet=s["unmet"],
                                        steps=s["steps"], depleted=bool(s["depleted"]),
                                        dep_time=fmt(s["dep_time"]) if s["depleted"] else ""))
        # sweep tick grid up to 365*4 ticks for first state divergence
        first = None
        n = int(F(365) / p["tick"])
        for j in range(n + 1):
            H = p["tick"] * j
            a, b = stepped(p, H), event_driven(p, H)
            if state_tuple(a) != state_tuple(b):
                first = dict(horizon=fmt(H), stepped=state_tuple(a), event=state_tuple(b))
                break
        out["sweep"][name] = dict(first_divergence=first)
    json.dump(out, sys.stdout, indent=1, sort_keys=True)
    print()
    return 0

if __name__ == "__main__":
    sys.exit(main())
