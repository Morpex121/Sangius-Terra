#!/usr/bin/env python3
"""Independent oracle/unit checks (fast). Writes raw/tests.json; exit 0 on all pass."""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "src"))

from matter_rd import geometry, topology, mechanics, thermal, functional, contact, wms, handoff  # noqa: E402
from matter_rd.common import sha256_hex  # noqa: E402

checks = []


def check(name, cond, detail=None):
    checks.append({"name": name, "ok": bool(cond), "detail": detail})
    if not cond:
        print("FAIL", name, detail)


def main():
    # F01 analytic oracle: plane-stress C on affine patch
    r = mechanics.run_f01()
    check("F01_affine_u", all(v["u_rel_err"] <= 1e-10 for v in r["affine"].values()))
    check("F01_rigid_zero", r["rigid_rotation_energy_ratio"] <= 1e-12, r["rigid_rotation_energy_ratio"])
    # F02 analytic P_NH vs FD
    r2 = mechanics.run_f02()
    check("F02_fd", max(r2["fd_P_NH_rel"]) <= 1e-6 and max(r2["fd_P_fiber_rel"]) <= 1e-6)
    # F04 cube volume + hull
    cube = geometry.cube(1.0)
    check("F04_cube_volume", abs(geometry.volume(cube) - 1.0) <= 1e-12)
    a, b, f = geometry.clip_by_plane(cube, (0, 0, 0), (1, 1, 1))
    check("F04_half", f == "None" and abs(geometry.volume(a) - 0.5) <= 1e-10)
    check("F04_closed", geometry.is_closed_oriented(a)[0] and geometry.is_closed_oriented(b)[0])
    # F04 tangent fail closed
    a, b, f = geometry.clip_by_plane(cube, (0.5, 0.5, 0.5), (1, 1, 1))
    check("F04_tangent_nosplit", a is None and f in ("NoSplit", "NoSplitDegenerate"), f)
    # F05 ledger
    p = topology.MaterialBody(cube, 2500.0, (1, -2, 0.5), (0.2, -0.1, 0.3), 320.0)
    kids, info, fl = topology.split_with_ledger(p, (0.1, 0, 0), (1, 0, 0))
    check("F05_transfer", fl == "None" and info["diag"]["mass_rel"] <= 1e-12 and
          info["diag"]["angular_residual"] <= 1e-9 and info["diag"]["inertia_rel_residual"] <= 1e-10)
    # F07 analytic enthalpy
    mat = thermal.PhaseMaterial()
    T, ph, sf = mat.from_enthalpy(mat.h_melt0 + 0.25 * mat.lf)
    check("F07_plateau", abs(T - mat.tm) <= 1e-12 and abs(sf - 0.75) <= 1e-12)
    # F08 independent oracle agreement
    org = functional.Organism()
    ok = all(functional.available(n, org.nodes, org.edges) ==
             functional.oracle_available(n, org.nodes, org.edges) for n in org.nodes)
    check("F08_oracle", ok)
    # F10 canonical hash stable
    st = wms.new_state()
    check("F10_hash_stable", wms.hash_state(st) == wms.hash_state(wms.new_state()))
    # F11 analytic KE loss
    c = contact.run_f11()
    check("F11_loss", c["KE_loss_rel_err"] <= 1e-12 and c["equal_opposite"])
    # F09 modes orthonormal
    phi, w2 = handoff.analytic_modes()
    h = handoff.run_f09()
    check("F09_modes", h["mode_oracle"]["orthonormality_max"] <= 1e-12 and h["mode_oracle"]["eigen_residual"] <= 1e-9)
    out = {"schema": "matter.separation.tests.v1", "total": len(checks),
           "passed": sum(c["ok"] for c in checks), "checks": checks}
    (ROOT / "raw" / "tests.json").write_text(json.dumps(out, indent=1, sort_keys=True) + "\n",
                                             encoding="utf-8", newline="\n")
    print(f"TESTS {out['passed']}/{out['total']} PASS")
    return 0 if out["passed"] == out["total"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
