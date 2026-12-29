"""Gate E real-code mutation harness in isolated source copies (same production functions)."""
from __future__ import annotations
import json, shutil, subprocess, sys, tempfile, time
from pathlib import Path

PKG = Path(__file__).resolve().parents[1]
SRC = PKG / "src"

MUTS = [
    ("a_nominal", "structural_rd/pd2.py",
     [("A_nom = max(float(mesh.get(\"Ly\", Ly_dom)) - float(notch_tip_y), 1e-12) * thickness",
       "A_nom = max((y1 - y0 - (float(notch_tip_y) - y0)), 1e-12) * thickness")],
     "from structural_rd import pd2\n"
     "m=pd2.build_strip2(0.6,0.3,0.04,0.12,crack={'p0':(0.3,0.3),'p1':(0.3,0.15)})\n"
     "cal=pd2.calibration_fracture(0.04,0.12,30e9,300e3)\n"
     "r,_=pd2.run_traction2(m,2500.0,cal['c'],cal['s_c'],time_max=1e-12,max_steps=1,notch_tip_y=0.15)\n"
     "a=float(r['A_nominal_m2']); print(json.dumps({'measured':a,'oracle_pass':bool(abs(a-0.15)<1e-9)}))",
     "A_nominal must be SPEC 0.15 for all dx"),
    ("s_c_calibration", "structural_rd/pd2.py",
     [("s_c = float(np.sqrt(2.0 * np.pi * G_c * Acell / (V * V * S2)))",
       "s_c = float(np.sqrt(2.0 * np.pi * G_c * Acell / (V * V * S2))) * 2.0")],
     "from structural_rd import pd2\n"
     "r=pd2.calibration_fracture(0.025,0.075,30e9,300e3)\n"
     "g=r['G_theory_mean']; print(json.dumps({'measured':g,'oracle_pass':abs(g-300e3)/300e3<=1e-4}))",
     "G_theory_mean must match G_c=300 kJ/m2 within 1e-4"),
    ("fem_epsc_dlaw", "structural_rd/damage_fem.py",
     [("    ec = e0 * r\n", "    ec = legacy\n")],
     "from structural_rd import rem_b\n"
     "r=rem_b.run_fem_unit_oracles(); new=[x for x in r['scalar_integrals'] if x['variant']=='new_exact']\n"
     "ok=all(abs(x['ratio_to_target']-1.0)<=1e-6 for x in new)\n"
     "print(json.dumps({'measured':[x['ratio_to_target'] for x in new],'oracle_pass':ok}))",
     "new exact eps_c one-element integral ratio=1; legacy eps_c gives 1.01/1.16/1.44"),
    ("sri_stabilization", "structural_rd/fem_quad.py",
     [("Ke += V * c_stab * mu * w * np.outer(d, d)",
       "Ke += 0.0 * V * c_stab * mu * w * np.outer(d, d)")],
     "from structural_rd import fem, fem_quad\n"
     "nl,tl=fem.box_mesh(0.5,0.25,0.25,1,1,1)\n"
     "nq,tq=fem_quad.quad_mesh_from_linear(nl,tl)\n"
     "r=fem_quad.rigid_mode_check(nq,tq,mode='sri')\n"
     "z=r['n_zero_eigen']; print(json.dumps({'measured':z,'oracle_pass':z==6}))",
     "stabilized SRI must have exactly 6 zero modes (unstabilized 7)"),
    ("d2_localization_loading", "structural_rd/rem_c.py",
     [("notch_tip_y=None, surface_correction=surf, strain_stop=None,",
       "notch_tip_y=None, surface_correction=None, strain_stop=None,")],
     "from structural_rd import pd2, rem_c\n"
     "dx,delta=0.025,0.075; hole={'cx':0.25,'cy':0.25,'r':0.125}\n"
     "m=pd2.build_strip2(0.5,0.5,dx,delta,hole=hole)\n"
     "r=rem_c._dyn_case(m,hole,dx,300e6,1.6e-3,max_steps=30000,log_every=100000)\n"
     "print(json.dumps({'measured':[r['broken'],r['first5_within_1.5dx_of_hole']],\n"
     "'oracle_pass':bool(r['first5_within_1.5dx_of_hole'])}))",
     "volume-corrected cavity at 300MPa must localize first 5 breaks at hole (<=1.5dx)"),
    ("adaptive_hidden_state", "structural_rd/adaptive.py",
     [("    if not compact:\n", "    if True:\n"),
      ("    ch = _make_compact_history(fes) if compact else None\n", "    ch = None\n")],
     "from structural_rd import rem_d\n"
     "r=rem_d.run_adaptive_study(); h=r['baseline_hidden_history']\n"
     "ok=h['compact_FineElement_objects_in_coarse']==0 and r['status']=='PASS'\n"
     "print(json.dumps({'measured':[h['compact_FineElement_objects_in_coarse'],r['status']],\n"
     "'oracle_pass':ok}))",
     "compact mode must retain zero FineElement objects and preserve invariants"),
    ("hardcoded_verdict", "structural_rd/rem_c.py",
     [("    affine_ok = bool(u_err <= 1e-3 and abs(sxx_v - 1.0) <= 0.05)",
       "    affine_ok = True")],
     "from structural_rd import rem_c\n"
     "r=rem_c.run_state_based_checks()\n"
     "exp_pass=bool(r['u_rel_err_vs_affine']<=1e-3 and abs(r['sxx_over_Eeps_virial_from_forces']-1.0)<=0.05)\n"
     "ok=(r['status']=='PASS')==exp_pass\n"
     "print(json.dumps({'measured':[r['status'],exp_pass],'oracle_pass':ok}))",
     "verdict must be derived from measured affine errors, not hardcoded"),
    ("missing_invariant_plastic", "structural_rd/adaptive.py",
     [("damage=D, plastic=pls[k], broken=bros[k])",
       "damage=D, plastic=0.0, broken=bros[k])")],
     "from structural_rd import rem_d\n"
     "r=rem_d.run_adaptive_study()\n"
     "ok=r['status']=='PASS' and r['invariant_verdict']['plastic_history']\n"
     "print(json.dumps({'measured':[r['status'],r['invariant_verdict']['plastic_history']],\n"
     "'oracle_pass':ok}))",
     "plastic history must be preserved and included in adaptation verdict"),
    ("double_count_interface", "structural_rd/hybrid.py",
     [("        if interface_mass_bug:\n            # mutation: double-count the interface half-cell from the PD side\n            self.m[nf] += 0.5 * rho * A * h_p\n",
       "        self.m[nf] += 0.5 * rho * A * h_p\n")],
     "from structural_rd import rem_hybrid, hybrid\n"
     "r=rem_hybrid.double_count_oracle(hybrid.HybridRod1D())\n"
     "print(json.dumps({'measured':r,'oracle_pass':bool(r['pass'])}))",
     "double-count oracle must pass exact mass/energy and reject doubled interface mass"),
]


def run_probe(src_dir, probe_code, probe_path, log_path):
    probe_path.write_text("import sys,json\nsys.path.insert(0,sys.argv[1])\n" + probe_code,
                          encoding="utf-8")
    p = subprocess.run([sys.executable, str(probe_path), str(src_dir)],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    log_path.write_text("STDOUT:\n" + (p.stdout or "") + "\nSTDERR:\n" + (p.stderr or ""),
                        encoding="utf-8")
    if p.returncode != 0:
        return {"error": p.stderr[-2000:], "oracle_pass": False, "measured": None}
    lines = [l for l in (p.stdout or "").splitlines() if l.strip()]
    return json.loads(lines[-1])


def main():
    outdir = PKG / "results"; logdir = outdir / "logs"; logdir.mkdir(parents=True, exist_ok=True)
    td = Path(tempfile.mkdtemp(prefix="sms-rem-mut-"))
    rows = []
    try:
        for name, relfile, reps, code, criterion in MUTS:
            base_src = td / f"{name}_base_src"
            shutil.copytree(SRC, base_src)
            probe_path = td / f"{name}_probe.py"
            logb = logdir / f"E_mut_{name}_baseline.log"
            logm = logdir / f"E_mut_{name}_mutant.log"
            b = run_probe(base_src, code, probe_path, logb)
            mut_src = td / f"{name}_mut_src"
            shutil.copytree(SRC, mut_src)
            ok_apply = True
            for old, new in reps:
                pth = mut_src / relfile
                txt = pth.read_text(encoding="utf-8")
                if old not in txt:
                    ok_apply = False; break
                pth.write_text(txt.replace(old, new, 1), encoding="utf-8")
            if not ok_apply:
                rows.append({"mutation": name, "file": relfile, "status": "ERROR",
                             "error": "mutation anchor not found", "criterion": criterion})
                continue
            m = run_probe(mut_src, code, probe_path, logm)
            diff = (b.get("measured") != m.get("measured"))
            caught = bool(b.get("oracle_pass") is True and m.get("oracle_pass") is False and diff)
            rows.append({"mutation": name, "file": relfile, "status": "CAUGHT" if caught else "ERROR",
                         "criterion": criterion, "baseline": b, "mutant": m,
                         "changed_path_executed": bool(diff),
                         "oracle_baseline_pass": bool(b.get("oracle_pass") is True),
                         "oracle_mutant_pass": bool(m.get("oracle_pass") is True)})
            print(name, rows[-1]["status"], "baseline", b.get("measured"),
                  "mutant", m.get("measured"), flush=True)
    finally:
        shutil.rmtree(td, ignore_errors=True)
    out = {"schema": "sms-remediation-mutations.v1",
           "mutations": rows,
           "all_baseline_pass": all(r.get("oracle_baseline_pass") for r in rows),
           "all_mutants_caught": all(r["status"] == "CAUGHT" for r in rows),
           "uncovered_gates": ["full PD sweep not re-run for every mutant (targeted same "
                               "production functions/oracles used)", "GD3 RD3 not accepted",
                               "AM/SPH/ARS/SAR/WMS contracts not runtime-tested"],
           "isolation": "isolated temp copy of src per mutant; same functions/oracles"}
    (outdir / "E_mutations.json").write_text(json.dumps(out, indent=1), encoding="utf-8")
    print("mutation suite", out["all_baseline_pass"], out["all_mutants_caught"])


if __name__ == "__main__":
    main()
