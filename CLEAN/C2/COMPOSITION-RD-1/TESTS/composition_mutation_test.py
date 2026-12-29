#!/usr/bin/env python3
"""Mutation testing for COMPOSITION-RD-1: each single-edit mutant of composition.hpp
must make composition_tests fail (return code != 0)."""
import os, shutil, subprocess, json, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "SOURCE", "composition.hpp")
TEST = os.path.join(HERE, "composition_tests.cpp")
INC = [os.path.join(ROOT, "SOURCE"), os.path.join(ROOT, "..", "UCT-CORE", "SOURCE"),
       os.path.join(ROOT, "..", "ANALYTIC-ADVANCE", "SOURCE"),
       os.path.join(ROOT, "..", "THERMO", "SOURCE"),
       os.path.join(ROOT, "..", "ELECTROMAGNETIC-CORE", "SOURCE")]

MUTANTS = [
    ("C01_body_mass_includes_fluid",
     "w.body.mass_kg = w.tp.piston_mass;",
     "w.body.mass_kg = w.tp.piston_mass + thermo::total_mass(w.ts);"),
    ("C02_body_internal_not_synced",
     "w.body.internal_energy_J = w.ts.U;",
     "w.body.internal_energy_J = 0.0;"),
    ("C03_body_momentum_not_synced",
     "w.body.momentum_kgms = uct::Vec3(w.tp.piston_mass * w.ts.v, 0.0, 0.0);",
     "w.body.momentum_kgms = uct::Vec3(0.0, 0.0, 0.0);"),
    ("C04_film_heat_not_passed",
     "Q_heat_frame += qf;",
     "Q_heat_frame += 0.0 * qf;"),
    ("C05_joule_not_passed",
     "double Q_heat_frame = cr.dE_joule;",
     "double Q_heat_frame = 0.0 * cr.dE_joule;"),
    ("C06_sink_not_credited",
     "w.sink.internal_energy_J += r.Q_out;      // fluid -> sink block",
     "w.sink.internal_energy_J += 0.0;      // fluid -> sink block"),
    ("C07_wext_channel_dropped",
     "w.ch.W_ext += r.W_ext;",
     "w.ch.W_ext += 0.0 * r.W_ext;"),
    ("C08_edrag_channel_dropped",
     "w.ch.E_drag += r.E_drag;",
     "w.ch.E_drag += 0.0 * r.E_drag;"),
    ("C09_estop_channel_dropped",
     "w.ch.E_stop += r.E_stop;",
     "w.ch.E_stop += 0.0 * r.E_stop;"),
    ("C10_source_not_counted",
     "w.ch.E_source += cr.dE_source;",
     "w.ch.E_source += 0.0 * cr.dE_source;"),
    ("C11_qenv_not_counted",
     "if (sr.applied) w.ch.Q_env = w.sink.heat_to_env_J;",
     "if (sr.applied) w.ch.Q_env = 0.0;"),
    ("C12_no_substepping",
     "if (speed > 1e-12) h_cfl = std::min(h_cfl, 0.02 * std::max(w.ts.x, 1e-6) / speed);",
     "if (speed > 1e-12) h_cfl = dt_frame;"),
    ("C13_body_not_resynced",
     "    sync_body(w);\n    w.frames++;",
     "    w.frames++;"),
    ("C14_film_heat_not_cleared",
     "w.film.internal_energy_J = 0.0;",
     "w.film.internal_energy_J = 0.0; w.film.internal_energy_J += qf;"),
    ("C15_sink_ref_temp_shifted",
     "w.T_sink_ref = 293.15;",
     "w.T_sink_ref = 300.0;"),
]

def main():
    base = open(SRC).read()
    tmp = tempfile.mkdtemp(prefix="comp_mut_")
    shutil.copy(TEST, tmp)
    inc_flags = []
    for d in INC: inc_flags += ["-I", d]
    results = []; killed = survived = 0
    for name, old, new in MUTANTS:
        if old not in base:
            results.append({"mutant": name, "status": "INVALID"}); continue
        open(os.path.join(tmp, "composition.hpp"), "w").write(base.replace(old, new, 1))
        exe = os.path.join(tmp, "t")
        c = subprocess.run(["g++", "-std=c++20", "-O2"] + inc_flags + ["-I", tmp, "-o", exe,
                            os.path.join(tmp, "composition_tests.cpp")], capture_output=True, text=True)
        if c.returncode != 0:
            results.append({"mutant": name, "status": "COMPILE_ERROR", "stderr": c.stderr[-300:]}); continue
        r = subprocess.run([exe, os.path.join(tmp, "o.json")], capture_output=True, text=True)
        ok = (r.returncode == 0)
        killed += (not ok); survived += ok
        results.append({"mutant": name, "status": "SURVIVED" if ok else "KILLED", "stdout": r.stdout.strip()[:120]})
    shutil.rmtree(tmp, ignore_errors=True)
    json.dump({"killed": killed, "survived": survived, "mutants": results},
              open(os.path.join(ROOT, "RESULTS", "mutation.json"), "w"), indent=1)
    print(json.dumps({"killed": killed, "survived": survived}))
    for m in results: print(" ", m["mutant"], m["status"])

if __name__ == "__main__":
    main()
