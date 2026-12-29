#!/usr/bin/env python3
"""UCT-CORE · mutation testing.

Each mutant is a single textual change of uct.hpp.  A mutant is KILLED when the
independent test suite fails (non-zero exit or a failing test in its JSON).
Every mutant must be killed: survivors point at a test gap.
"""
from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "SOURCE" / "uct.hpp"
TESTS = ROOT / "TESTS" / "uct_tests.cpp"

MUTANTS = [
    ("charge_double", "c.charge_C = specs[i].weight * parent.charge_C;", "c.charge_C = parent.charge_C;"),
    ("momentum_drop_spin", "const Vec3 vi = pd.velocity_m_s + w_child.cross(d[i]);",
     "const Vec3 vi = pd.velocity_m_s;"),
    ("angular_drop_spin", "c.angular_momentum_kgm2s = c.com_m.cross(c.momentum_kgms) + c.inertia_kgm2 * w_child;",
     "c.angular_momentum_kgm2s = c.com_m.cross(c.momentum_kgms);"),
    ("mass_equal_split", "c.mass_kg = specs[i].weight * parent.mass_kg;",
     "c.mass_kg = parent.mass_kg / double(specs.size());"),
    ("internal_not_weighted", "c.internal_energy_J = specs[i].weight * internal_total;",
     "c.internal_energy_J = internal_total;"),
    ("weight_normalization_unchecked", "if (std::abs(wsum - 1.0) > tol) { res.code = \"weights_not_normalized\"; return res; }",
     "if (false) { res.code = \"weights_not_normalized\"; return res; }"),
    ("inertia_psd_unchecked", "if (e[0] < -rel_tol * scale) return \"inertia_not_psd\";", "if (false) return \"inertia_not_psd\";"),
    ("energy_channel_not_booked", "double internal_total = parent.internal_energy_J - dKE;",
     "double internal_total = parent.internal_energy_J;"),
    ("merge_dissipation_dropped", "m.internal_energy_J += dissipated;", "m.internal_energy_J += 0.0;"),
    ("ownership_source_not_emptied", "    from.state = State{};\n    from.valid = false;", "    from.state = State{};"),
    ("exchange_mass_doubled", "    t.mass_kg += ex.mass_kg;", "    t.mass_kg += 2.0 * ex.mass_kg;"),
    ("negative_internal_energy_accepted", "if (!std::isfinite(s.internal_energy_J) || s.internal_energy_J < 0.0) return \"internal_energy_negative\";",
     "if (!std::isfinite(s.internal_energy_J)) return \"internal_energy_negative\";"),
    ("composition_not_checked", "if (!s.composition.empty() &&\n        std::abs(sum - s.mass_kg) > rel_tol * std::max(1.0, s.mass_kg)) return \"composition_mass_mismatch\";",
     "if (false) return \"composition_mass_mismatch\";"),
    ("center_mismatch_allowed_silently", "if (!has(policy, Policy::AllowCenterRelax)) { res.code = \"center_mismatch\"; return res; }",
     "if (false) { res.code = \"center_mismatch\"; return res; }"),
]


def run_one(name: str, old: str, new: str) -> dict:
    text = SRC.read_text(encoding="utf-8")
    if old not in text:
        return {"name": name, "killed": False, "status": "NOT_APPLIED"}
    with tempfile.TemporaryDirectory() as td:
        td = Path(td)
        (td / "uct.hpp").write_text(text.replace(old, new, 1), encoding="utf-8")
        shutil.copy(TESTS, td / "uct_tests.cpp")
        exe = td / "uct_tests"
        c = subprocess.run(["g++", "-std=c++20", "-O1", "-I", str(td), str(td / "uct_tests.cpp"), "-o", str(exe)],
                           capture_output=True, text=True)
        if c.returncode != 0:
            return {"name": name, "killed": True, "status": "COMPILE_ERROR"}
        r = subprocess.run([str(exe), str(td / "res.json")], capture_output=True, text=True, timeout=600)
        failed = []
        try:
            d = json.loads((td / "res.json").read_text(encoding="utf-8"))
            failed = [t["name"] for t in d["tests"] if not t["ok"]]
            n_fail = d["fail"]
        except Exception:
            n_fail = -1
        killed = r.returncode != 0 or n_fail > 0
        return {"name": name, "killed": killed, "status": "KILLED" if killed else "SURVIVED",
                "failed_tests": failed[:8], "n_failed": n_fail}


def main() -> int:
    out = []
    for name, old, new in MUTANTS:
        r = run_one(name, old, new)
        out.append(r)
        print(f"{name:38s} {r['status']:14s} failed={r.get('n_failed')}", flush=True)
    killed = sum(1 for r in out if r["killed"])
    res = {"total": len(out), "killed": killed, "survived": len(out) - killed, "mutants": out}
    (ROOT / "RESULTS" / "mutation.json").write_text(json.dumps(res, indent=1), encoding="utf-8")
    print(f"mutation score: {killed}/{len(out)}")
    return 0 if killed == len(out) else 1


if __name__ == "__main__":
    sys.exit(main())
