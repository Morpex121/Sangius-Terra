"""Write raw CSV traces for key scenarios (deterministic, offline)."""
from __future__ import annotations

import csv
import math
import pathlib
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "tools"))
from awlib import oracles as O
from awlib.sph import SphCore
from awlib.swe import ShallowWater1D
from awlib.phase import StefanSynthetic, stefan_enthaply_1d

OUT = HERE.parent / "evidence" / "raw"


def write_csv(path, header, rows):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="", encoding="utf-8") as f:
        w = csv.writer(f); w.writerow(header); w.writerows(rows)


def main():
    # B3 finest profile
    s = ShallowWater1D(1600, 10.0); s.set_dam_break(5.0, 1.0, 0.0)
    while s.t < 0.4 - 1e-12:
        s.step(min(0.05, 0.4 - s.t), cfl=0.4)
    h, q = s.snapshot_state()
    u = np.where(h > 1e-14, q / np.maximum(h, 1e-300), 0.0)
    xr = s.x - 5.0
    hr, ur = O.ritter_dry_bed(xr, 0.4, 1.0)
    rows = [[float(xr[i]), float(h[i]), float(u[i]), float(hr[i]), float(ur[i])]
            for i in range(len(xr))]
    write_csv(OUT / "b3-dam-profile-finest.csv",
              ["x_rel_dam_m", "h_swe_m", "u_swe_m_s", "h_ritter_m", "u_ritter_m_s"], rows)

    # B4 SPH final particles
    c = SphCore(); c.p.gravity_cm_s2 = 980.0; c.y_periodic = 2.0
    c.set_boundary([0, -1e6, 0], [60, 1e6, 30])
    c.add_lattice_block([1, 0, 1], 10, 1, 5, 2.0)
    for _ in range(14):
        c.step(1.0 / 240.0)
    rows = []
    for i in range(c.n):
        rows.append([c.ids[i], *c.pos[i].tolist(), *c.vel[i].tolist(),
                     float(c.density[i]), float(c.pressure[i])])
    write_csv(OUT / "b4-sph-dam-final.csv",
              ["id", "x_cm", "y_cm", "z_cm", "vx_cm_s", "vy_cm_s", "vz_cm_s",
               "density_kg_m3", "pressure_pa"], rows)

    # B2 bath trace
    c = SphCore(); c.p.gravity_cm_s2 = 980.0
    c.set_boundary([-100, -100, 0], [100, 100, 100])
    c.add_lattice_block([-2, -2, 1], 3, 3, 3, 2.0)
    rows = []
    for frame in range(120):
        c.step(1.0 / 60.0)
        m = c.metrics()
        rows.append([frame + 1, float(c.mass.sum()), m["vmax_cm_s"], m["ke_j"],
                     m["pe_j"], m["uc_j"], m["pressure_min"], m["pressure_max"]])
    write_csv(OUT / "b2-sph-bath-trace.csv",
              ["frame", "mass_kg", "vmax_cm_s", "ke_j", "pe_j", "uc_j",
               "pressure_min_pa", "pressure_max_pa"], rows)

    # D2 boundary flux trace (subsampled)
    s = ShallowWater1D(200, 10.0); s.set_dam_break(2.0, 1.0, 0.2)
    ml = float(np.sum(s.h[s.x < 5.0]) * s.dx)
    rows = []
    k = 0
    while s.t < 7.0 - 1e-12:
        s.step(min(0.02, 7.0 - s.t), cfl=0.4)
        m = float(np.sum(s.h[s.x < 5.0]) * s.dx)
        if k % 5 == 0:
            rows.append([float(s.t), m, m - ml, float(s.steps)])
        ml = m; k += 1
    write_csv(OUT / "d2-boundary-flux.csv",
              ["t_s", "mass_left_zone", "delta_mass_step", "solver_steps"], rows)

    # E5 Stefan profile
    mat = StefanSynthetic()
    r = stefan_enthaply_1d(mat, 200, 0.001, 10.0, 1000.0)
    rows = [[float(r["centers"][i]), float(r["frac"][i]), float(r["H"][i])]
            for i in range(len(r["centers"]))]
    write_csv(OUT / "e5-stefan-profile-calibration.csv",
              ["x_m", "liquid_fraction", "H_j_m3"], rows)
    print("traces written to", OUT)


if __name__ == "__main__":
    main()
