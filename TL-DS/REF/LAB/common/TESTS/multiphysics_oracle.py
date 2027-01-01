#!/usr/bin/env python3
"""GRAND-CONVERGENCE-HAIKU-1 · TESTS/multiphysics_oracle.py · 03_MULTIPHYSICS

Independent CPU oracle for stage 03.  It does NOT import C++ headers: every
reference number below is computed from analytic formulas / standard
thermochemistry constants, then compared with the JSON emitted by the C++
multiphysics_tests.  Usage:
  python3 TESTS/multiphysics_oracle.py <oracle-inputs.json> <oracle-03.json>
"""
import json
import math
import sys

IN = sys.argv[1] if len(sys.argv) > 1 else "oracle-inputs.json"
OUT = sys.argv[2] if len(sys.argv) > 2 else "oracle-03.json"

d = json.load(open(IN, encoding="utf-8"))
checks = []


def chk(name, ok, detail):
    checks.append({"name": name, "ok": bool(ok), "detail": str(detail)})


def close(a, b, rel=1e-9, abs_=1e-12):
    return abs(a - b) <= max(abs_, rel * max(abs(a), abs(b), 1.0))


# ------------------------------------------------------------------ K1/K1b/K2
k1 = d["k1"]
chk("K1_energy_balance", abs(k1["balance"]) < 1e-8, f"balance={k1['balance']:.3e} J")
chk("K1_closure", abs(k1["closure"]) < 1e-10, f"closure={k1['closure']:.3e} J")
chk("K1_temperature", close(k1["T_end"], 376.149787864, 1e-6, 1e-6), f"T_end={k1['T_end']}")
chk("K1_work_stop", close(k1["W_ext"], 98.0271990092, 1e-6, 1e-6) and close(k1["E_stop"], 34833.2020899, 1e-6, 1e-5),
    f"W_ext={k1['W_ext']} E_stop={k1['E_stop']}")
k1b = d["k1b"]
chk("K1b_sink_and_balance", abs(k1b["Q_out"] - 100.0) < 1e-6 and abs(k1b["balance"]) < 1e-8,
    f"Q_out={k1b['Q_out']} balance={k1b['balance']:.3e}")
k2 = d["k2"]
chk("K2_free_fall_ledger", abs(k2["balance"]) < 1e-9 and k2["mass_defect"] < 1e-12 and
    abs(k2["charge"] - 2.0) < 1e-12 and abs(k2["mass"] - 6.0) < 1e-12,
    f"dE={k2['balance']:.3e} mass_defect={k2['mass_defect']:.3e} charge={k2['charge']} mass={k2['mass']}")

# ------------------------------------------------------------------ reactions (independent stoichiometry)
# molar masses, g/mol
M = {"Fe": 55.845, "O2": 31.998, "Fe2O3": 159.687, "Cu": 63.546, "CuO": 79.545,
     "CH4": 16.043, "CO2": 44.009, "H2O": 18.015, "C": 12.011}
exp = {
    "r_fe": dict(extent=1.0, energy=2 * 824200.0, mass=4 * M["Fe"] + 3 * M["O2"], O=6.0),
    "r_cu": dict(extent=1.0, energy=2 * 157300.0, mass=2 * M["Cu"] + M["O2"], O=2.0),
    "r_ch4": dict(extent=1.0, energy=393510.0 + 2 * 241826.0 - 74870.0, mass=M["CH4"] + 2 * M["O2"], O=4.0),
    "r_coal": dict(extent=1.0, energy=393510.0, mass=M["C"] + M["O2"], O=2.0),
    "r_melt": dict(extent=1.0, energy=-6305.5, mass=M["H2O"], O=1.0),
    "r_vap": dict(extent=1.0, energy=-42339.0, mass=M["H2O"], O=1.0),
    "r_elec": dict(extent=1.0, energy=-285830.0, mass=M["H2O"], O=1.0),
    "r_ch4_limited": dict(extent=0.75, energy=0.75 * (393510.0 + 2 * 241826.0 - 74870.0), mass=M["CH4"] + 1.5 * M["O2"], O=3.0),
}
for key, e in exp.items():
    r = d[key]
    mass_before = e["mass"] / 1000.0
    ok = (r["ok"] and close(r["extent"], e["extent"], 1e-12, 1e-12) and
          close(r["energy_J"], e["energy"], 1e-9, 1e-6) and
          close(r["mass_before"], mass_before, 1e-9, 1e-12) and
          close(r["mass_after"], mass_before, 1e-9, 1e-12) and
          close(r["O_before"], e["O"], 1e-12, 1e-12) and close(r["O_after"], e["O"], 1e-12, 1e-12) and
          r["element_res"] < 1e-12)
    chk("reaction_" + key, ok,
        f"extent={r['extent']} energy={r['energy_J']} mass={r['mass_before']} O={r['O_before']}->{r['O_after']}")

# ------------------------------------------------------------------ phase model (analytic)
ph = d["phase"]
cp_s, cp_l, T_m, L_f = 2217.0, 4217.0, 273.0, 350016.0
h250 = cp_s * 250.0
h300 = cp_s * T_m + L_f + cp_l * (300.0 - T_m)
h_melt = cp_s * T_m
chk("phase_water_250", close(ph["water_h_250"], h250, 1e-12, 1e-9), f"{ph['water_h_250']} vs {h250}")
chk("phase_water_300", close(ph["water_h_300"], h300, 1e-12, 1e-9), f"{ph['water_h_300']} vs {h300}")
chk("phase_plateau", close(ph["water_h_melt"], h_melt, 1e-12, 1e-9) and
    close(ph["water_h_melt_plus"], h_melt + 0.5 * L_f, 1e-12, 1e-9),
    f"h_melt={ph['water_h_melt']} +0.5L={ph['water_h_melt_plus']}")
chk("phase_T_inverse", close(ph["water_T_300"], 300.0, 1e-9, 1e-9), f"{ph['water_T_300']}")
chk("phase_iron", close(ph["iron_h_1811"], 830.0 * 1811.0, 1e-12, 1e-6) and close(ph["iron_L"], 356000.0, 1e-12, 1e-9),
    f"h={ph['iron_h_1811']} L={ph['iron_L']}")

# ------------------------------------------------------------------ stiff RK4
st = d["stiff"]
exact = math.exp(-10.0)
chk("stiff_rk4_stable", abs(st["I_after"] - exact) / exact < 1e-2 and abs(st["residual"]) < 1e-5,
    f"I={st['I_after']} exact={exact} rel={abs(st['I_after'] - exact) / exact:.3e} residual={st['residual']:.3e}")

# ------------------------------------------------------------------ K6 extended ledger
k6 = d["k6"]
chem_released = -k6["chemical"]
expected_chem = 8200 * 1e-6 * 802292.0
chk("K6_steps", k6["steps"] >= 8000 and k6["open_events"] == 1 and k6["power_fail_events"] == 1 and
    k6["restores"] == 2, f"steps={k6['steps']} open={k6['open_events']} pf={k6['power_fail_events']} restores={k6['restores']}")
chk("K6_chemical_energy", close(chem_released, expected_chem, 1e-9, 1e-6),
    f"released={chem_released} expected={expected_chem}")
# accepted heat = Joule + chemical - rejected at T_max (Q_cool = 0)
rhs = k6["em_joule"] + chem_released - k6["heat_rejected_hi"]
chk("K6_heat_accounting", close(k6["heat_in"], rhs, 1e-8, 1e-6),
    f"heat_in={k6['heat_in']} em_joule+chem-rejected={rhs}")
chk("K6_ledger_residual", abs(k6["residual"]) < 1e-7, f"residual={k6['residual']:.3e} J")
chk("K6_spark_and_source", k6["spark"] > 0.0 and k6["em_source"] > 0.0,
    f"spark={k6['spark']} em_source={k6['em_source']}")

out = {
    "stage": "03_MULTIPHYSICS",
    "oracle": "independent analytic/thermochemical formulas; no C++ headers imported",
    "input": IN,
    "checks_total": len(checks),
    "checks_pass": sum(1 for c in checks if c["ok"]),
    "checks_fail": sum(1 for c in checks if not c["ok"]),
    "checks": checks,
    "verdict": "PASS" if all(c["ok"] for c in checks) else "FAIL",
}
json.dump(out, open(OUT, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
print(f"oracle: PASS {out['checks_pass']} FAIL {out['checks_fail']}")
for c in checks:
    if not c["ok"]:
        print("  FAIL", c["name"], c["detail"])
sys.exit(0 if out["checks_fail"] == 0 else 1)
