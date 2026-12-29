#!/usr/bin/env python3
"""Mutation testing for ELECTROMAGNETIC-CORE (each single-edit mutant must make em_tests fail)."""
import os, shutil, subprocess, json, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "SOURCE", "em_core.hpp")
TEST = os.path.join(HERE, "em_tests.cpp")

MUTANTS = [
    ("M01_coulomb_constant", "constexpr double K_E = 1.0 / (4.0 * PI * EPS0);", "constexpr double K_E = 2.0 / (4.0 * PI * EPS0);"),
    ("M02_capacitor_energy", "if (c.C > 0.0) e += c.q * c.q / (2.0 * c.C);", "if (c.C > 0.0) e += 0.0;"),
    ("M03_source_work", "r.dE_source = Vsrc * r.I_mid * dt;", "r.dE_source = 0.0 * Vsrc * r.I_mid * dt;"),
    ("M04_joule_heat", "r.dE_joule = c.R * r.I_mid * r.I_mid * dt;", "r.dE_joule = 0.0;"),
    ("M05_trapezoid_den", "const double den = 1.0 + (dt / c.L) * (0.5 * c.R + 0.25 * dt * invC);", "const double den = 1.0 + (dt / c.L) * (0.5 * c.R);"),
    ("M06_biot_savart", "return I_dl.cross(r) * (K_M / (rn2 * std::sqrt(rn2)));", "return I_dl.cross(r) * (K_M / rn2);"),
    ("M07_dipole_field", "return (rh * (3.0 * m.dot(rh)) - m) * (K_M / (rn * rn * rn));", "return (rh * (m.dot(rh)) - m) * (K_M / (rn * rn * rn));"),
    ("M08_dipole_energy_sign", "return K_M * (m1.dot(m2) - 3.0 * m1.dot(rh) * m2.dot(rh)) / (rn * rn * rn);", "return K_M * (m1.dot(m2) + 3.0 * m1.dot(rh) * m2.dot(rh)) / (rn * rn * rn);"),
    ("M09_dipole_force_sign", "return grad3(U, r12, h) * -1.0;", "return grad3(U, r12, h) * 1.0;"),
    ("M10_sphere_alpha", "return 4.0 * PI * a * a * a * (mu_r - 1.0) / (mu_r + 2.0) / MU0;", "return 4.0 * PI * a * a * a * (mu_r - 1.0) / (mu_r + 1.0) / MU0;"),
    ("M11_boris_rotation", "const V3 vplus = vminus + vprime.cross(s);", "const V3 vplus = vminus;"),
    ("M12_loop_emf_sign", "return -loop_dflux_dx(l, x) * v;", "return loop_dflux_dx(l, x) * v;"),
    ("M13_loop_force", "return I * loop_dflux_dx(l, x);", "return loop_dflux_dx(l, x);"),
    ("M14_lorentz_magnetic", "return E * q + v.cross(B) * q;", "return E * q;"),
    ("M15_electric_power", "return q * E.dot(v);", "return 0.0 * q * E.dot(v);"),
]

def main():
    base = open(SRC).read()
    tmp = tempfile.mkdtemp(prefix="em_mut_")
    shutil.copy(TEST, tmp)
    results = []; killed = survived = 0
    for name, old, new in MUTANTS:
        if old not in base:
            results.append({"mutant": name, "status": "INVALID"}); continue
        open(os.path.join(tmp, "em_core.hpp"), "w").write(base.replace(old, new, 1))
        exe = os.path.join(tmp, "t")
        c = subprocess.run(["g++", "-std=c++20", "-O2", "-I" + tmp, "-o", exe,
                            os.path.join(tmp, "em_tests.cpp")], capture_output=True, text=True)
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
