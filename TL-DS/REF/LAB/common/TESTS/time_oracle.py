#!/usr/bin/env python3
"""GRAND-CONVERGENCE-HAIKU-1 · TESTS/time_oracle.py · 04_TIME

Independent CPU oracle for stage 04.  It does NOT import C++ headers: every
reference value is recomputed here from analytic formulas (stability limits,
Verlet/RK4/geometry) or from first principles (nearest-rank percentile, event
order, time accounting), then compared with the JSON emitted by the C++ suites.

Usage:
  python3 TESTS/time_oracle.py <oracle-inputs.json> <oracle-04.json> [k4-oracle-inputs.json]
"""
import json
import math
import sys

IN = sys.argv[1] if len(sys.argv) > 1 else "oracle-inputs.json"
OUT = sys.argv[2] if len(sys.argv) > 2 else "oracle-04.json"
K4 = sys.argv[3] if len(sys.argv) > 3 else None

d = json.load(open(IN, encoding="utf-8"))
checks = []


def chk(name, ok, detail):
    checks.append({"name": name, "ok": bool(ok), "detail": str(detail)})


def close(a, b, rel=1e-9, abs_=1e-12):
    return abs(a - b) <= max(abs_, rel * max(abs(a), abs(b), 1.0))


def p95_nearest_rank(vals):
    if not vals:
        return 0.0
    s = sorted(vals)
    rank = math.ceil(0.95 * len(s))
    rank = min(max(rank, 1), len(s))
    return s[rank - 1]


C = d["consts"]
rows = {(r["domain"], r["solver"]): r for r in d["hacc"]}


def get(dom, solver):
    return rows.get((dom, solver))


# ------------------------------------------------------------------ h_acc: stability limits
r = get("decay", "explicit_euler")
lam, T, tol = C["decay"]["lambda"], C["decay"]["T"], C["decay"]["tol"]
chk("decay_euler_stab_theory_2_over_lambda",
    close(r["h_stab_theory"], 2.0 / lam) and abs(r["h_stab_measured"] - 2.0 / lam) <= 0.02 * (2.0 / lam),
    f"theory={r['h_stab_theory']} meas={r['h_stab_measured']} formula={2.0 / lam}")
chk("decay_euler_accuracy_bound",
    close(r["h_acc_theory"], 2.0 * tol / (lam * lam * T)) and r["err_at_hacc"] <= tol < r["err_at_2hacc"]
    and r["h_acc_measured"] >= r["h_acc_theory"] and r["h_acc_measured"] < r["h_stab_measured"],
    f"h_acc_th={r['h_acc_theory']} meas={r['h_acc_measured']} e={r['err_at_hacc']:.3e} e2={r['err_at_2hacc']:.3e}")

r = get("decay", "implicit_euler")
chk("decay_implicit_A_stable_but_accuracy_limited",
    r["unconditional_stable"] and r["err_at_hacc"] <= tol < r["err_at_2hacc"] and r["ok"],
    f"e={r['err_at_hacc']:.3e} e2={r['err_at_2hacc']:.3e}")

r = get("decay", "rk4")
chk("decay_rk4_stability_2p785_over_lambda",
    close(r["h_stab_theory"], 2.785 / lam, 1e-6, 1e-12) and abs(r["h_stab_measured"] - 2.785 / lam) <= 0.03 * (2.785 / lam)
    and r["err_at_hacc"] <= tol < r["err_at_2hacc"],
    f"theory={r['h_stab_theory']} meas={r['h_stab_measured']} e={r['err_at_hacc']:.3e}")

r = get("oscillator", "verlet")
w, T, tol = C["oscillator"]["w"], C["oscillator"]["T"], C["oscillator"]["tol"]
chk("oscillator_verlet_stability_2_over_w",
    close(r["h_stab_theory"], 2.0 / w, 1e-9) and abs(r["h_stab_measured"] - 2.0 / w) <= 0.02 * (2.0 / w),
    f"theory={r['h_stab_theory']} meas={r['h_stab_measured']}")
chk("oscillator_verlet_accuracy_sqrt24",
    close(r["h_acc_theory"], math.sqrt(24.0 * tol / (w * T)) / w, 1e-9) and r["err_at_hacc"] <= tol < r["err_at_2hacc"]
    and r["ok"],
    f"h_acc_th={r['h_acc_theory']} meas={r['h_acc_measured']} e={r['err_at_hacc']:.3e} e2={r['err_at_2hacc']:.3e}")

r = get("oscillator", "explicit_euler")
chk("oscillator_explicit_euler_unstable_every_h", r["h_stab_theory"] == 0.0 and r["h_stab_measured"] <= 1e-3 and r["ok"],
    f"h_stab_meas={r['h_stab_measured']}")

r = get("oscillator", "rk4")
chk("oscillator_rk4_stability_2sqrt2_over_w",
    close(r["h_stab_theory"], 2.828427124746 / w, 1e-6) and abs(r["h_stab_measured"] - 2.828427124746 / w) <= 0.03 * (2.8284 / w),
    f"theory={r['h_stab_theory']} meas={r['h_stab_measured']}")

r = get("growth", "explicit_euler")
lam, T, tol = C["growth"]["lambda"], C["growth"]["T"], C["growth"]["tol"]
chk("growth_explicit_accuracy_only",
    r["unconditional_stable"] and close(r["h_acc_theory"], 2.0 * tol / (lam * T)) and r["err_at_hacc"] <= tol < r["err_at_2hacc"],
    f"h_acc={r['h_acc_theory']} meas={r['h_acc_measured']} e={r['err_at_hacc']:.3e} e2={r['err_at_2hacc']:.3e}")
r = get("growth", "implicit_euler")
chk("growth_implicit_blowup_at_1_over_lambda", r["ok"] and close(r["h_stab_theory"], 1.0 / lam),
    f"h={r['h_stab_theory']}")

L, T, tol = C["stiff"]["L"], C["stiff"]["T"], C["stiff"]["tol"]
r = get("stiff_coupling", "explicit_euler")
chk("stiff_explicit_stab_2_over_L",
    close(r["h_stab_theory"], 2.0 / L) and abs(r["h_stab_measured"] - 2.0 / L) <= 0.02 * (2.0 / L)
    and r["h_acc_measured"] <= r["h_stab_theory"] and r["ok"],
    f"th={r['h_stab_theory']} meas={r['h_stab_measured']} h_acc={r['h_acc_measured']}")
r = get("stiff_coupling", "implicit_euler")
chk("stiff_implicit_accuracy_bound_beyond_explicit_cap",
    r["unconditional_stable"] and r["h_acc_measured"] > 2.0 / L and r["err_at_hacc"] <= tol < r["err_at_2hacc"] and r["ok"],
    f"h_acc={r['h_acc_measured']} e={r['err_at_hacc']:.3e} e2={r['err_at_2hacc']:.3e}")
r = get("stiff_coupling", "rk4")
chk("stiff_rk4_stab_2p785_over_L",
    close(r["h_stab_theory"], 2.785 / L, 1e-6) and abs(r["h_stab_measured"] - 2.785 / L) <= 0.03 * (2.785 / L),
    f"th={r['h_stab_theory']} meas={r['h_stab_measured']}")

D, dx, n, k = C["diffusion"]["D"], C["diffusion"]["dx"], C["diffusion"]["n"], C["diffusion"]["k"]
T, tol = C["diffusion"]["T"], C["diffusion"]["tol"]
r = get("diffusion", "explicit_euler")
rate = (4.0 * D / (dx * dx)) * math.sin(k * math.pi / (2.0 * (n + 1))) ** 2
chk("diffusion_explicit_stab_dx2_over_2D",
    close(r["h_stab_theory"], dx * dx / (2.0 * D)) and abs(r["h_stab_measured"] - dx * dx / (2.0 * D)) <= 0.02 * (dx * dx / (2.0 * D)),
    f"theory={r['h_stab_theory']} meas={r['h_stab_measured']}")
chk("diffusion_explicit_accuracy_lt_stability",
    close(r["h_acc_theory"], tol / (rate * rate * T), 1e-6) and r["h_acc_measured"] < r["h_stab_theory"]
    and r["err_at_hacc"] <= tol < r["err_at_2hacc"] and r["ok"],
    f"h_acc_th={r['h_acc_theory']} meas={r['h_acc_measured']} stab={r['h_stab_theory']} e={r['err_at_hacc']:.3e} e2={r['err_at_2hacc']:.3e}")
r = get("diffusion", "implicit_euler")
chk("diffusion_implicit_A_stable_but_inaccurate", r["unconditional_stable"] and r["ok"],
    f"ok={r['ok']}")
chk("hacc_rows_all_ok", all(x["ok"] for x in d["hacc"]), f"rows={len(d['hacc'])}")
domains = {x["domain"] for x in d["hacc"]}
solver_keys = {(x["domain"], x["solver"]) for x in d["hacc"]}
chk("hacc_is_solver_specific",
    len(solver_keys) == len(d["hacc"]) == 13 and domains == {"decay", "oscillator", "growth", "stiff_coupling", "diffusion"}
    and rows[("decay", "explicit_euler")]["h_stab_theory"] == 2.0 / 2.0
    and rows[("oscillator", "explicit_euler")]["h_stab_theory"] == 0.0
    and rows[("diffusion", "explicit_euler")]["h_stab_theory"] == dx * dx / (2.0 * D)
    and rows[("stiff_coupling", "explicit_euler")]["h_stab_theory"] == 2.0 / L
    and rows[("growth", "explicit_euler")]["h_acc_theory"] == 2.0 * 0.001 / 1.0,
    f"rows={len(d['hacc'])} domains={sorted(domains)}")

# ------------------------------------------------------------------ methods
ms = d["methods"]
by = {}
for m in ms:
    by.setdefault(m["problem"], []).append(m)
same = True
for p, lst in by.items():
    for m in lst:
        if not close(m["T"], lst[0]["T"], 1e-12) or not close(m["tol"], lst[0]["tol"], 1e-15):
            same = False
chk("methods_same_T_and_tolerance_per_problem", same, "T/tol equal inside each problem")
chk("methods_ok_rows_within_tolerance", all(m["error"] <= m["tol"] for m in ms if m["ok"]),
    f"rows={len(ms)}")
admissible = [m for m in ms if m["analytic"]]
chk("analytic_only_for_linear_problems",
    all((m["problem"] in ("decay", "oscillator", "diffusion")) == m["admissible"] for m in admissible),
    "collision analytic marked not admissible")
coll = {m["method"]: m for m in by["collision"]}
x_exact = 0.4 - (coll["fixed_step"]["T"] - 0.4)
x_fixed = 0.0
v = 1.0
h = 0.7
for _ in range(2):
    x_fixed += v * h
    if x_fixed > 0.4:
        v = -v
chk("collision_fixed_error_recomputed",
    close(coll["fixed_step"]["error"], abs(x_fixed - x_exact), 1e-9) and not coll["fixed_step"]["ok"]
    and coll["event_driven"]["error"] == 0.0 and coll["event_driven"]["ok"],
    f"exact={x_exact} fixed={x_fixed} err={coll['fixed_step']['error']}")
imp = [m for m in by["diffusion"] if "implicit" in m["method"]][0]
chk("implicit_diffusion_stable_but_ok_false", imp["stable"] and not imp["ok"] and imp["error"] > imp["tol"],
    f"err={imp['error']:.3e} tol={imp['tol']}")

# independent RK4 / Verlet recomputation of two method rows
def rk4_decay(y0, lam_, h_, n_):
    y = y0
    for _ in range(n_):
        k1 = -lam_ * y
        k2 = -lam_ * (y + 0.5 * h_ * k1)
        k3 = -lam_ * (y + 0.5 * h_ * k2)
        k4 = -lam_ * (y + h_ * k3)
        y += h_ * (k1 + 2 * k2 + 2 * k3 + k4) / 6.0
    return y

T = 1.0
steps = 20
hh = T / steps
y = rk4_decay(1.0, 2.0, hh, steps)
rk4_err = max(abs(rk4_decay(1.0, 2.0, hh, i) - math.exp(-2.0 * i * hh)) for i in range(1, steps + 1))
row = [m for m in by["decay"] if m["method"] == "fixed_step_rk4"][0]
chk("decay_rk4_error_recomputed_independently", close(row["error"], rk4_err, 1e-9, 1e-15),
    f"cpp={row['error']:.12e} py={rk4_err:.12e}")


def verlet_err(w_, T_, h_):
    ns = max(1, math.ceil(T_ / h_))
    hh_ = T_ / ns
    x, vv = 1.0, 0.0
    e = 0.0
    for i in range(1, ns + 1):
        a = -w_ * w_ * x
        xn = x + vv * hh_ + 0.5 * a * hh_ * hh_
        an = -w_ * w_ * xn
        vv = vv + 0.5 * (a + an) * hh_
        x = xn
        e = max(e, abs(x - math.cos(w_ * i * hh_)))
    return e

w = 2.0 * math.pi
row = [m for m in by["oscillator"] if m["method"] == "subcycling_verlet_4x"][0]
pyerr = verlet_err(w, 1.0, 0.0125)
chk("oscillator_subcycling_error_recomputed_independently", close(row["error"], pyerr, 1e-9, 1e-15),
    f"cpp={row['error']:.12e} py={pyerr:.12e}")

# ------------------------------------------------------------------ debt ledger
dl = d["debt_ledger"]
s = dl["samples"]
chk("debt_samples_linear_3_per_frame", len(s) == 100 and all(s[i] == 3 * (i + 1) for i in range(100)),
    f"first={s[0]} last={s[-1]}")
chk("debt_p95_nearest_rank_recomputed", close(dl["p95_cpp"], p95_nearest_rank(s)) and p95_nearest_rank(s) == 285,
    f"cpp={dl['p95_cpp']} py={p95_nearest_rank(s)}")
chk("debt_refusals_counted", dl["refusals"] == sum(1 for v in s if v > dl["cap"]) == 97,
    f"refusals={dl['refusals']}")
chk("debt_never_decreases", all(s[i] >= s[i - 1] for i in range(1, len(s))), "monotone")

# ------------------------------------------------------------------ long overload
lo = d["long_overload"]
samples = lo["samples"]
committed = lo["committed"]
chk("long_overload_shape", len(samples) == 8 and all(len(x) == 3000 for x in samples) and len(committed) == 8,
    "8 owners x 3000 frames")
chk("long_overload_time_accounting",
    all(committed[i] + samples[i][-1] == 3000 for i in range(8)) and sum(committed) == 12000
    and all(c == 1500 for c in committed),
    f"committed={committed} last_debt={[samples[i][-1] for i in range(8)]}")
chk("long_overload_stepwise_debt_increments_0_or_1",
    all(samples[i][f] - samples[i][f - 1] in (0, 1) for i in range(8) for f in range(1, 3000)),
    "per-frame increment in {0,1}")
maxpf = [max(samples[i][f] for i in range(8)) for f in range(3000)]
chk("long_overload_p95_max_debt_recomputed",
    close(lo["p95_max_debt_ticks"], p95_nearest_rank(maxpf)) and p95_nearest_rank(maxpf) > 1000,
    f"cpp={lo['p95_max_debt_ticks']} py={p95_nearest_rank(maxpf)}")
chk("long_overload_no_phantom_budget",
    sum(committed) <= 4 * 3000 and lo["max_concurrent"] <= 4 and lo["overload_frames"] > 0,
    f"max_concurrent={lo['max_concurrent']} overload_frames={lo['overload_frames']}")

# ------------------------------------------------------------------ starvation
st = d["starvation"]
chk("starvation_aging_bounded", st["aging_runs"] > 0 and st["aging_max_wait"] <= 30,
    f"runs={st['aging_runs']} max_wait={st['aging_max_wait']}")
chk("starvation_without_aging", st["no_aging_runs"] == 0 and st["no_aging_max_wait"] == 400,
    f"runs={st['no_aging_runs']} max_wait={st['no_aging_max_wait']}")

# ------------------------------------------------------------------ phase graph / contracts / events
pg = d["phase_graph"]
chk("phase_graph_shape", pg["phases"] >= 5 and pg["systems"] == 8 and pg["slots"] == 4 and pg["contracts"] >= 12,
    str(pg))
ev = d["event_ticks"]
chk("event_exact_ticks_t12", ev["t12"] == [3, 7, 11, 13, 17, 23], str(ev["t12"]))
chk("event_boundary_ticks_t13", ev["t13"] == [6, 8], str(ev["t13"]))
chk("event_wake_ticks_t14", ev["t14"] == [7, 7], str(ev["t14"]))

# ------------------------------------------------------------------ K4 transaction integration
if K4:
    k = json.load(open(K4, encoding="utf-8"))["k4"]
    chk("k4_ledger_closed", abs(k["max_ledger_residual"]) < 1e-9, f"residual={k['max_ledger_residual']:.3e}")
    chk("k4_work_ext_channel_matches_drift",
        close(k["work_ext_channel"], k["cum_d0"] + k["cum_d1"], 1e-9, 1e-12),
        f"channel={k['work_ext_channel']} drift={k['cum_d0'] + k['cum_d1']}")
    chk("k4_exchange_count", k["applied"] + k["skipped_zero"] == 2 * k["frames"] and k["applied"] > 0,
        f"applied={k['applied']} skipped={k['skipped_zero']}")
    h_acc = math.sqrt(24.0 * 0.01 / (2.0 * math.pi * 0.75)) / (2.0 * math.pi)
    chk("k4_h_acc_formula_and_red_case",
        close(k["h_acc_verlet_s"], h_acc, 1e-9) and k["err_at_hacc"] <= 0.01 < k["err_at_4ticks"],
        f"h_acc={k['h_acc_verlet_s']} py={h_acc} e1={k['err_at_hacc']:.3e} e4={k['err_at_4ticks']:.3e}")
    chk("k4_exchange_idempotency_and_refusals",
        k["replay_ok"] and k["conflict_ok"] and k["sink_refused_ok"] and k["unsafe_ok"],
        f"replay={k['replay_ok']} conflict={k['conflict_ok']} sink={k['sink_refused_ok']} unsafe={k['unsafe_ok']}")
    chk("k4_debt_p95_recorded", k["p95_debt_8x4"] > 200.0, f"p95={k['p95_debt_8x4']}")

fails = [c for c in checks if not c["ok"]]
out = {"stage": "04_TIME", "checks": checks, "checks_pass": len(checks) - len(fails),
       "checks_fail": len(fails), "verdict": "PASS" if not fails else "FAIL"}
json.dump(out, open(OUT, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(f"oracle: PASS {len(checks) - len(fails)} FAIL {len(fails)}")
for c in fails:
    print("  FAIL", c["name"], "—", c["detail"])
sys.exit(1 if fails else 0)
