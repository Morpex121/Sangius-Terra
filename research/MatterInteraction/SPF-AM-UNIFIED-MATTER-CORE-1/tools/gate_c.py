"""Gate C numerical experiments -> evidence/gate-c.json. All pass flags computed."""
from __future__ import annotations

import json
import math
import pathlib
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import matter_core as mc
import analytic_oracle as oracle

EVID = HERE.parent / "evidence"


def approx(a: float, b: float, rel: float = 1e-9, abs_tol: float = 1e-9) -> bool:
    return abs(a - b) <= max(abs_tol, rel * max(abs(a), abs(b), 1.0))


def legacy_mirror():
    """Faithful mirror of Game baseline MaterialProfile defaults + MakeWaterProfile (master edf378e7)."""
    class Legacy:
        def __init__(self):
            self.MaterialName = "Water"
            self.temp = 293.0
            self.phase = "Solid"
            self.solid_fraction = 1.0
            self.E = 0.0
            self.mass = 1.0
            self.P = mc.LEGACY_WATER
        def add_heat_energy(self, Q, mass):
            if self.E <= 0.0 and self.temp > 0.0:
                self.E = mass * mc.enthalpy_of_temperature(self.temp, self.P)
            h0 = self.E
            self.E = max(0.0, self.E + Q)
            h = self.E / max(mass, 1e-8)
            s = mc.state_from_enthalpy(h, self.P)
            self.temp = s["temperature_K"]
            self.phase = s["phase"]
            A = mc._anchors(self.P)
            lf = A["hm1"] - A["hm0"]
            if lf > 1e-8:
                self.solid_fraction = min(1.0, max(0.0, (A["hm1"] - h) / lf))
            else:
                self.solid_fraction = 1.0 if self.phase == "Solid" else 0.0
            return self.E - h0
    return Legacy()


def run_gate_c() -> dict:
    out = {"gate": "C", "criteria": {}, "experiments": {}}

    # --- C-F: initial state before first read + legacy defect mirror ---
    s293 = mc.MatterState.from_temperature("Water", 1.0, 293.0)
    th = s293.thermal_summary()
    leg = legacy_mirror()
    legacy_before = {"temp": leg.temp, "phase": leg.phase, "solid_fraction": leg.solid_fraction, "E": leg.E}
    # direct enthalpy state check: H(293) matches approved
    h293_expected = oracle.oracle_h(293.0, oracle.WATER)
    leg.add_heat_energy(0.0, 1.0)
    legacy_after = {"temp": leg.temp, "phase": leg.phase, "solid_fraction": leg.solid_fraction, "E": leg.E}
    invalid_errors = {}
    for label, fn in [
        ("unknown_material", lambda: mc.MatterState.from_temperature("Unobtainium", 1.0, 293.0)),
        ("unknown_source", lambda: mc.MatterState.from_temperature("Water", 1.0, 293.0, "guess")),
        ("negative_temperature", lambda: mc.MatterState.from_temperature("Water", 1.0, -1.0)),
        ("zero_mass", lambda: mc.MatterState.from_temperature("Water", 0.0, 293.0)),
    ]:
        try:
            fn(); invalid_errors[label] = "NO_ERROR"
        except mc.MatterError as ex:
            invalid_errors[label] = ex.code
    out["experiments"]["initial_state"] = {
        "core_before_first_read": {"phase": th["components"][0]["phase"], "solid_fraction": th["components"][0]["solid_fraction"],
                                   "temperature_K": th["temperature_K"], "enthalpy_J": th["total_enthalpy_J"]},
        "legacy_make_water_profile_before_first_heat": legacy_before,
        "legacy_after_add_heat_0": legacy_after,
        "invalid_state_errors": invalid_errors,
    }
    out["criteria"]["C_initial_liquid_293_solid0"] = (th["components"][0]["phase"] == "Liquid" and th["components"][0]["solid_fraction"] == 0.0 and approx(th["total_enthalpy_J"], h293_expected))
    out["criteria"]["C_legacy_defect_reproduced_no_silent_fallback"] = (
        legacy_before["phase"] == "Solid" and legacy_before["solid_fraction"] == 1.0 and legacy_before["E"] == 0.0
        and legacy_after["phase"] == "Liquid" and invalid_errors == {"unknown_material": "UNKNOWN_MATERIAL", "unknown_source": "INVALID_PROPERTY_SOURCE",
                                                                       "negative_temperature": "INVALID_TEMPERATURE", "zero_mass": "INVALID_MASS"})

    # --- C-A: R2 regression 293 -> 260.17572 -> 293 ---
    T0, T1 = 293.0, 260.17572
    h0 = mc.enthalpy_of_temperature(T0, mc.APPROVED_PROPERTIES["Water"])
    h1 = mc.enthalpy_of_temperature(T1, mc.APPROVED_PROPERTIES["Water"])
    Q_cool = h1 - h0
    st = mc.MatterState.from_temperature("Water", 1.0, T0)
    initial_phase = st.thermal_summary()["components"][0]
    st.add_heat(Q_cool, "Cast(Isa-observation-regression)", "r2-cool")
    mid = st.thermal_summary()["components"][0]
    st.add_heat(-Q_cool, "Cast(Fehu-observation-regression)", "r2-heat")
    end = st.thermal_summary()["components"][0]
    oh0, oh1 = oracle.oracle_h(T0, oracle.WATER), oracle.oracle_h(T1, oracle.WATER)
    o_mid = oracle.oracle_T_of_h(oh1, oracle.WATER)
    o_end = oracle.oracle_T_of_h(oh0, oracle.WATER)
    # Legacy property set comparison (side-by-side, not tuning)
    lh0 = mc.enthalpy_of_temperature(T0, mc.LEGACY_WATER)
    lh1 = mc.enthalpy_of_temperature(T1, mc.LEGACY_WATER)
    legacy_compare = {
        "approved_h293_J_per_kg": h0, "approved_h260_J_per_kg": h1, "approved_Q_cool_J": Q_cool,
        "legacy_h293_J_per_kg": lh0, "legacy_h260_J_per_kg": lh1, "legacy_Q_cool_J": lh1 - lh0,
        "legacy_minus_approved_Q_J": (lh1 - lh0) - Q_cool,
        "observed_R2_E_293": 1039597.0, "observed_R2_E_260": 576809.5625,
        "model_approved_E_293": h0, "model_approved_E_260": h1,
    }
    out["experiments"]["C_A_r2_regression"] = {
        "T_start": T0, "T_mid": T1, "T_end": T0, "Q_cool_J": Q_cool,
        "initial": initial_phase, "mid": mid, "end": end, "oracle_mid": {"T": o_mid[0], "phase": o_mid[1], "solid": o_mid[2]},
        "oracle_end": {"T": o_end[0], "phase": o_end[1]}, "legacy_compare": legacy_compare,
        "note": "R2 observation is regression target, not physical standard; approved property row used, no tuning.",
    }
    out["criteria"]["C_A_r2_regression"] = (
        initial_phase["phase"] == "Liquid" and initial_phase["solid_fraction"] == 0.0
        and mid["phase"] == "Solid" and mid["solid_fraction"] == 1.0 and approx(mid["temperature_K"], T1, 1e-9, 1e-9)
        and end["phase"] == "Liquid" and end["solid_fraction"] == 0.0 and approx(end["temperature_K"], T0, 1e-9, 1e-9)
        and abs(st.enthalpy_J() - h0) <= 1e-9 and approx(h0, oracle.oracle_h(T0, oracle.WATER), 1e-12)
        and approx(h1, oracle.oracle_h(T1, oracle.WATER), 1e-12)
        and abs(mid["temperature_K"] - o_mid[0]) <= 1e-9 and mid["phase"] == o_mid[1]
        and abs(end["temperature_K"] - o_end[0]) <= 1e-9)

    # --- C-B: melting / boiling partial phase ---
    P = mc.APPROVED_PROPERTIES["Water"]
    A = mc._anchors(P)
    melt_mid_h = 0.5 * (A["hm0"] + A["hm1"])
    boil_mid_h = 0.5 * (A["hb0"] + A["hb1"])
    s_melt_mid = mc.state_from_enthalpy(melt_mid_h, P)
    s_boil_mid = mc.state_from_enthalpy(boil_mid_h, P)
    # heating through melting 260 -> 300 with 200 increments
    st = mc.MatterState.from_temperature("Water", 1.0, 260.0)
    total_q = mc.enthalpy_of_temperature(300.0, P) - mc.enthalpy_of_temperature(260.0, P)
    prev_T = st.temperature_K(); prev_h = st.components[0].specific_enthalpy_J_per_kg
    monotone_ok = True; saw_partial = False
    for i in range(200):
        st.add_heat(total_q / 200.0, "Heater", f"melt-{i}")
        tt = st.thermal_summary()["components"][0]
        hh = tt["specific_enthalpy_J_per_kg"]
        if hh < prev_h - 1e-12:
            monotone_ok = False
        if abs(tt["temperature_K"] - 273.0) < 1e-9 and 0.0 < tt["solid_fraction"] < 1.0:
            saw_partial = True
        prev_h = hh; prev_T = tt["temperature_K"]
    melt_end = st.thermal_summary()["components"][0]
    st.add_heat(-total_q, "Cooler", "melt-reverse")
    melt_rev = st.thermal_summary()["components"][0]
    # boiling 360 -> 380
    st2 = mc.MatterState.from_temperature("Water", 1.0, 360.0)
    total_q2 = mc.enthalpy_of_temperature(380.0, P) - mc.enthalpy_of_temperature(360.0, P)
    prev_h2 = st2.components[0].specific_enthalpy_J_per_kg
    saw_gas_partial = False; mono2 = True
    for i in range(200):
        st2.add_heat(total_q2 / 200.0, "Heater", f"boil-{i}")
        tt = st2.thermal_summary()["components"][0]
        if tt["specific_enthalpy_J_per_kg"] < prev_h2 - 1e-12:
            mono2 = False
        if abs(tt["temperature_K"] - 373.0) < 1e-9 and 0.0 < tt["gas_fraction"] < 1.0 and tt["liquid_fraction"] > 0:
            saw_gas_partial = True
        prev_h2 = tt["specific_enthalpy_J_per_kg"]
    boil_end = st2.thermal_summary()["components"][0]
    # monotonic H(T) sampling
    prev = -1.0; h_mono = True
    for k in range(0, 501):
        Tt = k * 1.0
        hv = mc.enthalpy_of_temperature(Tt, P)
        if hv < prev:
            h_mono = False
        prev = hv
    out["experiments"]["C_B_melting_boiling"] = {
        "anchors": A, "mid_fusion_state": s_melt_mid, "mid_vaporization_state": s_boil_mid,
        "melt_end": melt_end, "melt_reverse": melt_rev, "boil_end": boil_end,
        "monotone_heating_steps": monotone_ok, "saw_partial_solid_liquid": saw_partial,
        "monotone_boiling_steps": mono2, "saw_partial_liquid_gas": saw_gas_partial, "H_of_T_monotone": h_mono,
    }
    out["criteria"]["C_B_melting_boiling"] = (
        approx(s_melt_mid["temperature_K"], 273.0) and s_melt_mid["phase"] == "Solid"
        and approx(s_melt_mid["solid_fraction"], 0.5) and approx(s_melt_mid["liquid_fraction"], 0.5)
        and approx(s_boil_mid["temperature_K"], 373.0) and approx(s_boil_mid["gas_fraction"], 0.5)
        and approx(s_boil_mid["liquid_fraction"], 0.5) and s_boil_mid["phase"] == "Liquid"
        and melt_end["phase"] == "Liquid" and approx(melt_end["temperature_K"], 300.0)
        and boil_end["phase"] == "Gas" and approx(boil_end["temperature_K"], 380.0)
        and monotone_ok and saw_partial and mono2 and saw_gas_partial and h_mono
        and abs(melt_rev["temperature_K"] - 260.0) <= 1e-9
        and abs(melt_rev["specific_enthalpy_J_per_kg"] - mc.enthalpy_of_temperature(260.0, P)) <= max(1e-9, 1e-12 * abs(mc.enthalpy_of_temperature(260.0, P))))

    # --- C-C: 50 freeze/thaw cycles ---
    cyc = mc.MatterState.from_temperature("Water", 1.0, 293.0)
    h_init = cyc.enthalpy_J(); mass_init = cyc.mass_kg()
    max_dev = 0.0; all_phases = True; nonfinite = False
    cool_Q = mc.enthalpy_of_temperature(260.17572, P) - mc.enthalpy_of_temperature(293.0, P)
    for i in range(50):
        cyc.add_heat(cool_Q, "Cast(Cooling)", f"cyc-{i}-cool")
        s_mid = cyc.thermal_summary()["components"][0]
        if not (s_mid["phase"] == "Solid" and abs(s_mid["temperature_K"] - 260.17572) <= 1e-9):
            all_phases = False
        cyc.add_heat(-cool_Q, "Cast(Heating)", f"cyc-{i}-heat")
        s_end = cyc.thermal_summary()["components"][0]
        if not (s_end["phase"] == "Liquid" and abs(s_end["temperature_K"] - 293.0) <= 1e-9):
            all_phases = False
        max_dev = max(max_dev, abs(cyc.enthalpy_J() - h_init))
        if not math.isfinite(cyc.enthalpy_J()) or cyc.mass_kg() < 0:
            nonfinite = True
    out["experiments"]["C_C_50_cycles"] = {"cycles": 50, "max_enthalpy_dev_J": max_dev, "final": cyc.thermal_summary()["components"][0],
                                            "mass_initial": mass_init, "mass_final": cyc.mass_kg(), "ledger_entries": len(cyc.ledger)}
    out["criteria"]["C_C_50_cycles"] = (max_dev <= 1e-9 and all_phases and abs(cyc.mass_kg() - mass_init) <= 1e-12 * mass_init and not nonfinite and len(cyc.ledger) == 100)

    # --- C-D: contact two isolated bodies ---
    def run_contact(mat_a, mat_b, mA, mB, TA, TB, dt, total_time, K):
        a = mc.MatterState.from_temperature(mat_a, mA, TA, state_id="a")
        b = mc.MatterState.from_temperature(mat_b, mB, TB, state_id="b")
        H0 = a.enthalpy_J() + b.enthalpy_J()
        n = int(round(total_time / dt))
        min_sum = H0; max_sum = H0
        for i in range(n):
            mc.contact_step(a, b, dt, K, f"contact-{i}")
            hs = a.enthalpy_J() + b.enthalpy_J()
            min_sum = min(min_sum, hs); max_sum = max(max_sum, hs)
        return a, b, H0, min_sum, max_sum

    contact_cases = []
    # D1 water 1kg 350 + water 2kg 300: analytic exact linear ODE at fixed t=50s
    Teq1, res1 = oracle.oracle_contact_equilibrium([1.0, 2.0], [oracle.WATER, oracle.WATER], [350.0, 300.0])
    Ca1, Cb1 = 1.0 * oracle.WATER["cl"], 2.0 * oracle.WATER["cl"]
    texact1 = 50.0; k1 = 100.0
    Ta_exact, Tb_exact = oracle.oracle_contact_linear_exact(350.0, 300.0, Ca1, Cb1, k1, texact1)
    errs1 = []
    for dt in [0.5, 0.25, 0.125]:
        a, b, H0, hmin, hmax = run_contact("Water", "Water", 1.0, 2.0, 350.0, 300.0, dt, texact1, k1)
        drift = max(abs(hmax - H0), abs(hmin - H0))
        errs1.append({"dt": dt, "Ta": a.temperature_K(), "Tb": b.temperature_K(),
                      "abs_T_err_K": max(abs(a.temperature_K() - Ta_exact), abs(b.temperature_K() - Tb_exact)),
                      "enthalpy_sum_drift_J": drift, "H0_J": H0, "conservation_ok": drift <= max(1e-9, 1e-12 * abs(H0))})
    # D2 zero flux equal T
    a = mc.MatterState.from_temperature("Water", 1.0, 300.0, state_id="a"); b = mc.MatterState.from_temperature("Water", 2.0, 300.0, state_id="b")
    before = a.to_json() + b.to_json()
    r0 = mc.contact_step(a, b, 1.0, 100.0, "equal-T")
    after = a.to_json() + b.to_json()
    zero_flux_ok = (r0["Q_hot_to_cold_J"] == 0.0 and before == after)
    # D3 hot Copper 1kg 500 + Water 1kg 260.17572 crossing fusion -> T_eq=273, partial water liquid
    total_H3 = 1.0 * oracle.oracle_h(500.0, oracle.COPPER) + 1.0 * oracle.oracle_h(260.17572, oracle.WATER)
    h_cu_at_273 = oracle.oracle_h(273.0, oracle.COPPER)
    h_w_needed = total_H3 - h_cu_at_273
    w_hm0 = oracle.WATER["cs"] * oracle.WATER["tm"]
    w_hm1 = w_hm0 + oracle.WATER["lf"]
    expected_sf = (w_hm1 - h_w_needed) / oracle.WATER["lf"]
    Teq3, res3 = oracle.oracle_contact_equilibrium([1.0, 1.0], [oracle.COPPER, oracle.WATER], [500.0, 260.17572])
    errs3 = []
    for dt in [2.0, 1.0, 0.5]:
        a, b, H0, hmin, hmax = run_contact("Copper", "Water", 1.0, 1.0, 500.0, 260.17572, dt, 1000.0, 50.0)
        w = b.thermal_summary()["components"][0]
        drift = max(abs(hmax - H0), abs(hmin - H0))
        errs3.append({"dt": dt, "T_copper": a.temperature_K(), "T_water": b.temperature_K(), "water_phase": w["phase"],
                      "water_solid_fraction": w["solid_fraction"], "abs_T_err_K": abs(b.temperature_K() - Teq3),
                      "abs_T_err_cu_K": abs(a.temperature_K() - Teq3),
                      "enthalpy_sum_drift_J": drift, "H0_J": H0, "conservation_ok": drift <= max(1e-9, 1e-12 * abs(H0))})
    out["experiments"]["C_D_contact"] = {
        "D1_water_350_300": {"T_eq_oracle": Teq1, "oracle_residual_J": res1,
                             "exact_at_t50": {"t_s": texact1, "k_W_per_K": k1, "Ta": Ta_exact, "Tb": Tb_exact}, "refinements": errs1},
        "D2_equal_T_zero_flux": {"Q": r0["Q_hot_to_cold_J"], "unchanged": before == after},
        "D3_copper_water_phase": {"T_eq_oracle": Teq3, "oracle_residual_J": res3,
                                  "expected_water_solid_fraction": expected_sf, "refinements": errs3},
    }
    crit_d = (zero_flux_ok
              and all(r["conservation_ok"] for r in errs1 + errs3)
              and errs1[2]["abs_T_err_K"] < errs1[1]["abs_T_err_K"] < errs1[0]["abs_T_err_K"]
              and errs1[2]["abs_T_err_K"] < 0.05
              and all(r["abs_T_err_K"] <= 1e-9 and r["abs_T_err_cu_K"] <= 1e-9 for r in errs3)
              and all(r["water_phase"] == "Solid" and abs(r["water_solid_fraction"] - expected_sf) <= 1e-9 for r in errs3))
    out["criteria"]["C_D_contact"] = crit_d

    # --- C-E: 1D diffusion 3 grids ---
    alpha = P["kth"] / (P["density_kg_m3"] * P["cp_liquid"])  # liquid at ~300K; documented constant alpha
    t_end = 5.0e4
    diff = []
    for N in [10, 20, 40]:
        dx = 1.0 / N
        dt = 0.2 * dx * dx / alpha
        steps = int(math.ceil(t_end / dt))
        u = [math.sin(math.pi * i * dx) for i in range(N + 1)]
        u[0] = u[N] = 0.0
        for _ in range(steps):
            un = u[:]
            for i in range(1, N):
                un[i] = u[i] + alpha * dt / (dx * dx) * (u[i - 1] - 2 * u[i] + u[i + 1])
            u = un
        amp = math.exp(-alpha * math.pi * math.pi * steps * dt)
        err2 = math.sqrt(sum((u[i] - amp * math.sin(math.pi * i * dx)) ** 2 for i in range(1, N)) * dx)
        nonfinite = any(not math.isfinite(x) for x in u)
        diff.append({"N": N, "dx": dx, "dt": dt, "steps": steps, "L2_error": err2, "nonfinite": nonfinite})
    order = [math.log2(diff[i]["L2_error"] / diff[i + 1]["L2_error"]) for i in range(2)]
    out["experiments"]["C_E_diffusion"] = {"alpha_m2_s": alpha, "t_end_s": t_end, "grids": diff, "observed_orders": order}
    out["criteria"]["C_E_diffusion"] = (all(not g["nonfinite"] for g in diff) and diff[2]["L2_error"] < diff[1]["L2_error"] < diff[0]["L2_error"] and min(order) >= 1.5)

    # Global: no NaN/negative mass/spontaneous energy (conservation checks above + scan)
    all_numbers_finite = True
    for exp in out["experiments"].values():
        txt = json.dumps(exp, allow_nan=False)
    out["criteria"]["C_no_nan_negative_mass_spontaneous_energy"] = all(out["criteria"].values())

    out["verdict"] = "PASS_SCOPED" if all(out["criteria"].values()) else "FAIL"
    return out


if __name__ == "__main__":
    EVID.mkdir(parents=True, exist_ok=True)
    t0 = time.perf_counter()
    res = run_gate_c()
    res["elapsed_s"] = time.perf_counter() - t0
    (EVID / "gate-c.json").write_text(json.dumps(res, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps({"gate": "C", "verdict": res["verdict"], "criteria": res["criteria"], "elapsed_s": res["elapsed_s"]}, indent=2))
