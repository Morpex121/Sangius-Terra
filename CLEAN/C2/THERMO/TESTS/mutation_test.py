#!/usr/bin/env python3
"""THERMO · mutation testing.

Each mutant is a single textual change of thermo_cycle.hpp.  A mutant is KILLED
when the independent test suite fails (non-zero exit or a failing test in its JSON).
Every mutant must be killed: survivors point at a test gap.
"""
from __future__ import annotations

import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "SOURCE" / "thermo_cycle.hpp"
TESTS = ROOT / "TESTS" / "thermo_tests.cpp"

# (name, old_text, new_text)
MUTANTS = [
    # --- latent / phase bookkeeping -------------------------------------------------
    ("latent_double_debit_evap",
     "        const double dm = mv - mv0;\n        r.dm += dm;\n        if (dm > 0.0) s.m_evap_total += dm; else s.m_cond_total += -dm;\n        s.T = temperature_from_U(p, s.U, mt, s.m_v);\n    }\n\n    // ---- 3.",
     "        const double dm = mv - mv0;\n        r.dm += dm;\n        if (dm > 0.0) { s.m_evap_total += dm; s.U -= dm * p.L0; } else s.m_cond_total += -dm;\n        s.T = temperature_from_U(p, s.U, mt, s.m_v);\n    }\n\n    // ---- 3."),
    ("energy_floor_cap_removed",
     "        const double mv_cap = std::max(0.0, (s.U - mt * p.c_l * (p.T_min - p.T0)) / p.L0);\n        if (mv > mv_cap) { mv = mv_cap; r.limited_by_energy = true; }\n        mv = std::min(std::max(mv, 0.0), mt);\n        s.m_v = mv; s.m_l = mt - mv;\n        const double dm = mv - mv0;\n        r.dm += dm;\n        if (dm > 0.0) s.m_evap_total += dm; else s.m_cond_total += -dm;\n        s.T = temperature_from_U(p, s.U, mt, s.m_v);\n    }\n\n    // ---- 3.",
     "        mv = std::min(std::max(mv, 0.0), mt);\n        s.m_v = mv; s.m_l = mt - mv;\n        const double dm = mv - mv0;\n        r.dm += dm;\n        if (dm > 0.0) s.m_evap_total += dm; else s.m_cond_total += -dm;\n        s.T = temperature_from_U(p, s.U, mt, s.m_v);\n    }\n\n    // ---- 3."),
    # --- T_min / T_max clipping -----------------------------------------------------
    ("tmin_clip_creates_energy",
     "    const double qc = std::min(Q_cool, std::max(0.0, s.U - w.U_floor));\n    s.U -= qc; s.Q_out += qc;\n    r.Q_out = qc; r.Q_rejected_lo = Q_cool - qc;",
     "    const double qc = Q_cool;\n    s.U -= qc; s.Q_out += qc;\n    r.Q_out = qc; r.Q_rejected_lo = 0.0;\n    if (s.U < w.U_floor) { s.U = w.U_floor; }"),
    ("tmax_ceiling_guard_removed",
     "    const double qh = std::min(Q_heater, std::max(0.0, w.U_ceil - s.U));\n    s.U += qh; s.Q_in += qh;\n    r.Q_in = qh; r.Q_rejected_hi = Q_heater - qh;",
     "    const double qh = Q_heater;\n    s.U += qh; s.Q_in += qh;\n    r.Q_in = qh; r.Q_rejected_hi = 0.0;"),
    # --- mechanics -------------------------------------------------------------------
    ("explicit_euler_dx",
     "    double dx = 0.5 * (v0 + v1) * dt;      // trapezoid: dKE = F*dx exactly",
     "    double dx = v1 * dt;                   // explicit Euler (old, non-exact)"),
    ("gas_work_not_debited",
     "    s.U -= Wg;\n    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += Wd;",
     "    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += Wd;"),
    ("gas_work_debited_twice",
     "    s.U -= Wg;\n    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += Wd;",
     "    s.U -= 2.0 * Wg;\n    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += Wd;"),
    ("drag_channel_dropped",
     "    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += Wd;",
     "    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += 0.0;"),
    ("wext_channel_dropped",
     "    s.W_gas += Wg; s.W_ext += Wext; s.E_drag += Wd;",
     "    s.W_gas += Wg; s.W_ext += 0.0; s.E_drag += Wd;"),
    ("stop_energy_not_booked",
     "            r.E_stop = ke_arr;\n            r.clamped_piston = true;",
     "            r.E_stop = 0.0;\n            r.clamped_piston = true;"),
    ("stop_heat_channel_dropped",
     "    if (p.stop_heat_to_fluid && r.Q_stop > 0.0) { s.U += r.Q_stop; s.Q_stop += r.Q_stop; }",
     "    (void)p.stop_heat_to_fluid;"),
    # --- window refusal --------------------------------------------------------------
    ("out_of_window_refusal_removed",
     "        if (T_test < p.T_min || T_test > p.T_max) return refuse(\"out_of_window\");",
     "        (void)T_test;"),
    ("entry_window_check_removed",
     "        const double T_in = temperature_from_U(p, s.U, mt, s.m_v);\n        if (T_in > p.T_max) return refuse(\"state_above_window\");\n        if (T_in < p.T_min) return refuse(\"state_below_window\");",
     "        (void)0;"),
    ("negative_dt_accepted",
     "    if (!(dt > 0.0) || !std::isfinite(dt)) { r.ok = false; r.reason = \"bad_dt\"; return r; }",
     "    (void)dt;"),
    # --- equilibrium solve -----------------------------------------------------------
    ("phase_solve_returns_guess",
     "        double mv = solve_phase(p, s.U, mt, V, s.m_v);",
     "        double mv = s.m_v;"),
    ("phase_derivative_sign_flip",
     "        const double fp = 1.0 + dms * (p.L0 / (m_tot * p.c_l));          // d phi / d m_v  (>= 1)",
     "        const double fp = 1.0 - dms * (p.L0 / (m_tot * p.c_l));"),
]


def run_one(name: str, old: str, new: str) -> dict:
    text = SRC.read_text(encoding="utf-8")
    if old not in text:
        return {"name": name, "killed": False, "status": "NOT_APPLIED"}
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "thermo_cycle.hpp").write_text(text.replace(old, new, 1), encoding="utf-8")
        exe = td / "thermo_tests"
        c = subprocess.run(["g++", "-std=c++20", "-O1", "-I", str(td), str(TESTS), "-o", str(exe)],
                           capture_output=True, text=True)
        if c.returncode != 0:
            return {"name": name, "killed": True, "status": "COMPILE_ERROR"}
        res = td / "r.json"
        r = subprocess.run([str(exe), str(res)], capture_output=True, text=True, timeout=600)
        failed = []
        try:
            d = json.loads(res.read_text())
            failed = [t["name"] for t in d["tests"] if not t["ok"]]
            if r.returncode != 0 and not failed:
                failed = ["<exit code>"]
        except Exception:
            if r.returncode != 0:
                failed = ["<crash>"]
        killed = r.returncode != 0 or bool(failed)
        return {"name": name, "killed": killed, "status": "KILLED" if killed else "SURVIVED",
                "failed_tests": failed, "n_failed": len(failed)}


def main() -> int:
    out = []
    for name, old, new in MUTANTS:
        rec = run_one(name, old, new)
        out.append(rec)
        print(f"{rec['status']:10s} {name}  {rec.get('n_failed', 0)} failing tests")
    killed = sum(1 for r in out if r["killed"])
    result = {"total": len(out), "killed": killed, "survived": len(out) - killed, "mutants": out}
    dest = ROOT / "RESULTS" / "mutation.json"
    dest.write_text(json.dumps(result, indent=1), encoding="utf-8")
    print(f"total={len(out)} killed={killed} survived={len(out)-killed}")
    return 0 if killed == len(out) else 1


if __name__ == "__main__":
    sys.exit(main())
