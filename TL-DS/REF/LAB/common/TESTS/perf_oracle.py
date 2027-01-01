#!/usr/bin/env python3
"""GRAND-CONVERGENCE-HAIKU-1 · TESTS/perf_oracle.py · stage 05_PERFORMANCE

Independent Python oracle (does not call C++ code):
  * active-set brute force over the exported update/query stream (ids sorted,
    FNV-1a hash, count) for uniform/cluster/corridor;
  * SIM-LOAD governor re-simulation: p95 window, rise/fall hysteresis,
    transitions, sample count;
  * LiquidStepBudget formula;
  * SPH: Tait pressure, mass total, pair symmetry residual;
  * CL-001 / wall / deep basin / force / wake cascade accounting invariants;
  * independent wall fixed-point loop (old bounce vs sticky e=0).

Usage: python3 TESTS/perf_oracle.py active-inputs.json sph-inputs.json out.json
"""
import json
import math
import sys

checks = []


def chk(name, ok, detail=""):
    checks.append({"name": name, "ok": bool(ok), "detail": str(detail)})
    print(("PASS " if ok else "FAIL ") + name + (" — " + str(detail) if detail else ""))


MASK = (1 << 64) - 1
FNV_OFF = 1469598103934665603
FNV_PRIME = 1099511628211


def fnv_ids(ids):
    h = FNV_OFF
    for i in ids:
        h ^= (i + 1) & MASK
        h = (h * FNV_PRIME) & MASK
    return h


def dist2(a, b):
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2


def active_oracle(d):
    ok_all = True
    for case in d.get("active_cases", []):
        pos = [list(p) for p in case["init"]]
        n = case["n"]
        act = case["active"]
        r2 = case["radius"] ** 2
        bad = 0
        for fr in case["frames"]:
            for u in fr["updates"]:
                idx = u[0]
                pos[idx] = [u[1], u[2], u[3]]
            for q in fr["queries"]:
                c = q["center"]
                ids = [i for i in range(min(act, n)) if dist2(pos[i], c) <= r2]
                ids.sort()
                if len(ids) != q["count"] or fnv_ids(ids) != q["hash"]:
                    bad += 1
        chk("active_%s" % case["dist"], bad == 0,
            "frames=%d bad_queries=%d" % (len(case["frames"]), bad))
        ok_all = ok_all and bad == 0
    return ok_all


def p95_nearest(vals):
    if not vals:
        return 0.0
    v = sorted(vals)
    idx = int(math.ceil(0.95 * len(v))) - 1
    idx = max(0, min(idx, len(v) - 1))
    return v[idx]


class Gov:
    FrameBudgetMs = 33.3
    CalmP95Ms = 28.0
    WindowSeconds = 2.0
    MinWindowFrames = 8
    MaxWindowSamples = 2048
    EvalIntervalSeconds = 0.25
    WindowsToRise = 2
    CalmHoldSeconds = 8.0
    MinSecondsBetweenTransitions = 3.0
    MaxLevel = 3

    def __init__(self):
        self.samples = []
        self.now = 0.0
        self.last_eval = 0.0
        self.p95 = 0.0
        self.calm_since = -1.0
        self.last_transition = -1e9
        self.level = 0
        self.transitions = 0
        self.over_streak = 0

    def feed(self, ms):
        self.samples.append((self.now, ms))
        self.now += ms / 1000.0
        while len(self.samples) > self.MaxWindowSamples:
            self.samples.pop(0)
        while len(self.samples) > self.MinWindowFrames and self.samples[0][0] < self.now - self.WindowSeconds:
            self.samples.pop(0)
        self.p95 = p95_nearest([s[1] for s in self.samples])
        if self.now - self.last_eval >= self.EvalIntervalSeconds - 1e-12:
            self.evaluate()
            self.last_eval = self.now

    def evaluate(self):
        over = self.p95 > self.FrameBudgetMs
        if over:
            self.calm_since = -1.0
            self.over_streak += 1
            if self.over_streak >= self.WindowsToRise:
                self.over_streak = 0
                if self.level < self.MaxLevel and self.now - self.last_transition >= self.MinSecondsBetweenTransitions:
                    self.level += 1
                    self.last_transition = self.now
                    self.transitions += 1
            return
        self.over_streak = 0
        if self.p95 >= self.CalmP95Ms or self.level == 0:
            self.calm_since = -1.0
            return
        if self.calm_since < 0.0:
            self.calm_since = self.now
            return
        if self.now - self.calm_since >= self.CalmHoldSeconds and self.now - self.last_transition >= self.MinSecondsBetweenTransitions:
            self.level -= 1
            self.last_transition = self.now
            self.calm_since = -1.0
            self.transitions += 1


def simload_oracle(d):
    for case in d.get("simload_cases", []):
        g = Gov()
        for seg in case["segments"]:
            for _ in range(seg["count"]):
                g.feed(seg["ms"])
        ok = (g.level == case["level"] and g.transitions == case["transitions"]
              and abs(g.p95 - case["p95"]) <= 1e-9 and len(g.samples) == case["samples"])
        chk("simload_" + case["name"], ok,
            "py(level=%d,tr=%d,p95=%.6f,n=%d) cpp(level=%d,tr=%d,p95=%.6f,n=%d)" %
            (g.level, g.transitions, g.p95, len(g.samples), case["level"], case["transitions"], case["p95"], case["samples"]))
    for b in d.get("budget", []):
        load, debt, frame, age = b["load"], b["debt"], b["frame"], b["age"]
        if not (debt >= 0 and frame > 0) or load < 0 or load > 3:
            out = 0
        else:
            tier = min(load, 2)
            if age and debt >= 2.0 * frame:
                tier = max(0, tier - 1)
            if age and debt >= 8.0 * frame:
                tier = 0
            out = 12 if tier == 0 else (6 if tier == 1 else 3)
        chk("budget_load%d_debt%.3g_age%d" % (load, debt, int(age)), out == b["out"], "py=%d cpp=%d" % (out, b["out"]))


def sph_oracle(d):
    s = d.get("sph", {})
    B, gamma, rho0 = s["B"], s["gamma"], s["rho0"]
    p0 = B * ((1000.0 / rho0) ** gamma - 1.0)
    p0 = max(0.0, p0)  # no-tension
    p1 = B * ((1100.0 / rho0) ** gamma - 1.0)
    p2 = B * ((900.0 / rho0) ** gamma - 1.0)
    p2 = max(0.0, p2)
    chk("sph_tait_p1000", abs(p0 - s["p_at_rho0"]) <= 1e-9, "py=%.9g cpp=%.9g" % (p0, s["p_at_rho0"]))
    chk("sph_tait_p1100", abs(p1 - s["p_at_1100"]) <= 1e-6, "py=%.9g cpp=%.9g" % (p1, s["p_at_1100"]))
    chk("sph_tait_p900_notension", abs(p2 - s["p_at_900"]) <= 1e-9, "py=%.9g cpp=%.9g" % (p2, s["p_at_900"]))
    chk("sph_mass_total", abs(s["n"] * s["mass"] - s["mass_total"]) <= 1e-12,
        "py=%.12g cpp=%.12g" % (s["n"] * s["mass"], s["mass_total"]))
    chk("sph_pair_symmetry", abs(s["pair_symmetry_error"]) <= 1e-12, "err=%.3g" % s["pair_symmetry_error"])
    chk("sph_rho_max_within_25pct", 750.0 <= s["rho_max"] <= 1250.0, "rho_max=%.6f" % s["rho_max"])

    c = d.get("cl001", {})
    m = c.get("grain_mass", 0.008)
    chk("cl001_result_0_512", c["remaining"] == 0 and c["sleep_count"] == 512,
        "remaining=%d sleep=%d" % (c["remaining"], c["sleep_count"]))
    chk("cl001_mass_accounting", abs(c["returned_mass"] - c["sleep_count"] * m) <= 1e-9 and
        abs(c["volume_mass"] - (4000.0 + c["returned_mass"])) <= 1e-6,
        "returned=%.12g expected=%.12g" % (c["returned_mass"], c["sleep_count"] * m))
    chk("cl001_residual", abs(c["residual"]) <= 1e-6, "residual=%.3g" % c["residual"])
    chk("cl001_substeps", c["max_substeps"] >= 2 and c["first_sleep_frame"] >= 0,
        "sub=%d first=%d" % (c["max_substeps"], c["first_sleep_frame"]))

    wo, wf = d.get("wall_old", {}), d.get("wall_fixed", {})
    fp = 0.2 * 980.0 * (1.0 / 60.0) / 1.2
    chk("wall_fixed_point_formula", abs(wo["steady_speed"] - fp) <= 0.01,
        "py=%.6f cpp=%.6f" % (fp, wo["steady_speed"]))
    chk("wall_old_never_sleeps", wo["sleep_count"] == 0 and wo["remaining"] == 1,
        "sleep=%d rem=%d" % (wo["sleep_count"], wo["remaining"]))
    chk("wall_fixed_sleeps", wf["sleep_count"] == 1 and wf["remaining"] == 0 and abs(wf["residual"]) <= 1e-12,
        "sleep=%d rem=%d first=%d" % (wf["sleep_count"], wf["remaining"], wf["first_sleep"]))

    # independent wall loop in Python
    def wall_loop(fixed):
        z, vz = 2.0, 0.0
        low, cd, slept = 0, 0, 0
        steady = 0.0
        for f in range(400):
            vz -= 980.0 * (1.0 / 60.0)
            z += vz * (1.0 / 60.0)
            if z < 2.0:
                z = 2.0
                if vz < 0:
                    inn = -vz
                    vz = inn * 0.2 if (not fixed or inn >= 100.0) else 0.0
            if cd > 0:
                cd -= 1
            if cd == 0:
                energy = 0.00005 * 0.008 * vz * vz + 0.0001 * 0.008 * 980.0 * max(0.0, z)
                if energy < 50.0 and abs(vz) < 1.0:
                    low += 1
                    if low >= 30:
                        slept += 1
                        break
                else:
                    low = 0
            if f > 200:
                steady = abs(vz)
        return slept, steady

    so, sso = wall_loop(False)
    sf, ssf = wall_loop(True)
    chk("wall_python_loop_matches_cpp", so == wo["sleep_count"] and sf == wf["sleep_count"] and
        abs(sso - wo["steady_speed"]) <= 0.01,
        "py(old=%d,fix=%d,steady=%.4f) cpp(old=%d,fix=%d)" % (so, sf, sso, wo["sleep_count"], wf["sleep_count"]))

    deep = d.get("deep_basin", {})
    chk("deep_basin_all_sleep", deep["remaining"] == 0 and deep["sleep_count"] == 512 and not deep["leaked"],
        "rem=%d sleep=%d leaked=%s" % (deep["remaining"], deep["sleep_count"], deep["leaked"]))
    chk("deep_basin_mass", abs(deep["returned_mass"] - 512 * 0.008) <= 1e-9 and abs(deep["residual"]) <= 1e-6,
        "returned=%.12g residual=%.3g" % (deep["returned_mass"], deep["residual"]))

    fo, fn = d.get("force_off", {}), d.get("force_on", {})
    chk("force_sleep_off_on", fo["sleep_count"] == 1 and fo["remaining"] == 0 and fn["sleep_count"] == 0 and
        fn["remaining"] == 1, "off=%s on=%s" % (fo, fn))

    ca = d.get("cascade", {})
    chk("cascade_no_lost", ca["lost"] == 0 and ca["processed"] == ca["enqueued"] and ca["deterministic"] and
        0 < ca["woken"] <= 512, "woken=%d enq=%d proc=%d lost=%d" % (ca["woken"], ca["enqueued"], ca["processed"], ca["lost"]))

    k = d.get("constants", {})
    chk("sleep_thresholds_unchanged",
        k.get("sleep_energy") == 50 and k.get("sleep_frames") == 30 and k.get("cooldown") == 60 and
        k.get("micro") == 1 and k.get("impact_min") == 100 and k.get("restitution") == 0.2, str(k))


def main():
    if len(sys.argv) < 4:
        print("usage: perf_oracle.py active-inputs.json sph-inputs.json out.json")
        return 2
    active = json.load(open(sys.argv[1], encoding="utf-8"))
    sph = json.load(open(sys.argv[2], encoding="utf-8"))
    active_oracle(active)
    simload_oracle(active)
    sph_oracle(sph)
    fails = [c for c in checks if not c["ok"]]
    out = {"stage": "05_PERFORMANCE", "oracle": "TESTS/perf_oracle.py",
           "checks": checks, "checks_pass": len(checks) - len(fails), "checks_fail": len(fails)}
    json.dump(out, open(sys.argv[3], "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    print("oracle: PASS %d FAIL %d" % (out["checks_pass"], out["checks_fail"]))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
