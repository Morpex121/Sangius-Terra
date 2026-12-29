"""Minimal portable SI reference core interface for SMS research (RD-3 Gate E).

Pure-Python reference (NumPy/SciPy); deterministic test vectors; no production
integration, no WMS/ARS/SAR/AM/SPH bridges. All quantities SI; 2D thickness=1 m.
See SmsCore.hpp for the matching C++ interface/pseudocode.
"""
from __future__ import annotations

import hashlib
import json
import time
import tracemalloc

import numpy as np

from . import contact as ct
from . import hybrid
from . import phase

SMS_CORE_VERSION = "sms.core.reference.v1"
MATERIAL_SYN = {"name": "S_SYN_synthetic", "rho_kgm3": 2500.0, "E_Pa": 30e9,
                "nu": 1.0 / 3.0, "Gc_target_Jm2": 300e3,
                "ell_phasefield_m": 0.04, "note": "synthetic parameter; not universal"}
PHASE_SYN = {"name": "S_PHASE_synthetic", "m_kg": 2.0, "cp_s_JkgK": 800.0,
             "cp_l_JkgK": 1000.0, "T_m_K": 1000.0, "L_f_Jkg": 200000.0,
             "v_m_s": 3.0, "T_init_K": 900.0}


def state_hash(state: dict) -> str:
    """Deterministic SHA-256 of canonical numeric state (order fixed)."""
    h = hashlib.sha256()
    for k in sorted(state.keys()):
        h.update(k.encode("utf-8"))
        v = state[k]
        if isinstance(v, np.ndarray):
            arr = np.ascontiguousarray(v, dtype=np.float64)
            h.update(np.asarray(arr.shape, dtype=np.int64).tobytes())
            h.update(arr.tobytes())
        elif isinstance(v, (int, float, np.floating, np.integer)):
            h.update(np.float64(v).tobytes())
        elif isinstance(v, str):
            h.update(v.encode("utf-8"))
        else:
            h.update(json.dumps(v, sort_keys=True).encode("utf-8"))
    return h.hexdigest()


def vector_hybrid_rod():
    """1D FEM<->PD shared-interface reference vector (SI)."""
    hyb = hybrid.HybridRod1D(E=30e9, rho=2500.0, A=1e-4, L=1.2, h_f=0.04, h_p=0.02)
    delta = 1e-5
    st = hyb.static_solve(0.0, delta)
    w = hyb.run_wave(t_end=1.3e-4, v0=1e-5, x0=0.3, w=0.06)
    fine = hybrid.FinePD1D()
    wf = fine.run_wave(t_end=1.3e-4, v0=1e-5, x0=0.3, w=0.06)
    state = {"u": st["u"], "v": hyb.v}
    return {
        "name": "hybrid_rod_1d",
        "inputs": {"E_Pa": 30e9, "rho_kgm3": 2500.0, "A_m2": 1e-4, "L_m": 1.2,
                   "h_f_m": 0.04, "h_p_m": 0.02, "right_u_m": delta},
        "outputs": {"static_energy_J": st["energy"],
                    "energy_analytic_J": (30e9 * 1e-4 * delta / 1.2) ** 2 * 1.2 / (2 * 30e9 * 1e-4),
                    "total_mass_kg": hyb.total_mass(),
                    "mass_expected_kg": 2500.0 * 1e-4 * 1.2,
                    "interface_u_m": float(st["u"][hyb.i_interface]),
                    "interface_u_expected_m": 0.5 * delta,
                    "wave_T_fraction": w["T_fraction"],
                    "wave_T_fraction_fine_oracle": wf["T_fraction"],
                    "wave_R_fraction": w["R_fraction"],
                    "wave_energy_drift_rel": w["energy_drift_rel"],
                    "wave_momentum_change": w["momentum_abs_change"],
                    "node_count": w["N"], "steps": w["steps"], "dt_s": w["dt"]},
        "state_hash": state_hash(state),
        "tolerances": {"static_energy_rel": 1e-9, "mass_rel": 1e-12,
                       "interface_u_rel": 1e-6, "wave_T_abs": 0.05,
                       "wave_R_max": 0.05, "energy_drift": 1e-4, "momentum": 1e-9},
    }


def vector_phase_enthalpy():
    mat = phase.PhaseMaterial()
    r = phase.simulate_phase(mat, Q_power=20000.0, dt=0.05, mode="heat_to_liquid")
    return {
        "name": "phase_enthalpy_synthetic",
        "inputs": dict(PHASE_SYN),
        "outputs": {"Q_in_J": r["Q_in"],
                    "H_expected_J": mat.enthalpy_from_T(1100.0) - mat.enthalpy_from_T(900.0),
                    "enthalpy_error_J": r["enthalpy_balance_error"],
                    "T_final_K": r["T_final"], "mass_kg": r["mass"],
                    "momentum_kg_m_s": r["momentum_final"],
                    "plateau_holds_at_Tm": all(
                        abs(h["T"] - mat.T_m) <= 1e-9
                        for h in r["history"] if 0 < h["liquid_fraction"] < 1)},
        "tolerances": {"enthalpy_rel": 1e-9, "T_final_rel": 1e-9,
                       "mass_rel": 1e-15, "plateau": 0},
    }


def vector_contact():
    s = ct.simulate_headon(m1=2.0, m2=1.0, r1=0.1, r2=0.1, v1=5.0, v2=-3.0, e=0.8)
    an = s["analytic"]
    return {
        "name": "contact_headon_restitution",
        "inputs": {"m1": 2.0, "m2": 1.0, "r1": 0.1, "r2": 0.1, "v1": 5.0, "v2": -3.0, "e": 0.8},
        "outputs": {"momentum_after_x": s["momentum_after"][0],
                    "momentum_before_x": s["momentum_before"][0],
                    "dKE_measured_J": s["dKE_measured"], "dKE_analytic_J": an["dKE"],
                    "vrel_ratio": s["vrel_ratio"], "t_toi_s": s["t_toi"]},
        "tolerances": {"momentum_rel": 1e-12, "dKE_rel": 1e-9, "vrel_abs": 1e-9},
    }


def run_test_vectors():
    return [vector_hybrid_rod(), vector_phase_enthalpy(), vector_contact()]


def benchmark_core(repeats=7):
    """CPU p50/p95 for portable reference kernels + tracemalloc/array memory."""
    hyb_times = []
    for _ in range(repeats):
        t0 = time.perf_counter()
        hybrid.HybridRod1D().run_wave(t_end=1.3e-4, v0=1e-5, x0=0.3, w=0.06)
        hyb_times.append((time.perf_counter() - t0) * 1e3)
    tracemalloc.start()
    w = hybrid.HybridRod1D().run_wave(t_end=1.3e-4, v0=1e-5, x0=0.3, w=0.06)
    cur, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    # memory model for 2D PD/phase-field particle arrays: bytes per particle/bond
    mem_model = {
        "particle_bytes_x_v_d_g_H_phi_state_est": 2 * 8 + 2 * 8 + 4 * 8 + 16,
        "bond_bytes_state_est": 2 * 8 + 8 + 8 + 8 + 1,
        "note": "ESTIMATE_NOT_MEASURED_GPU; CPU struct-size estimate only",
        "gpu_estimate_label": "ESTIMATE_NOT_MEASURED",
    }
    return {"hybrid_wave_ms": {"p50": float(np.percentile(hyb_times, 50)),
                               "p95": float(np.percentile(hyb_times, 95)),
                               "repeat": repeats},
            "hybrid_wave_peak_traced_bytes": int(peak), "hybrid_wave_nodes": w["N"],
            "memory_model": mem_model}
