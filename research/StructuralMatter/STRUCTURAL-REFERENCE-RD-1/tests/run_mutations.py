"""Real-code mutation harness: mutate isolated copies of src/structural_ref, expect focused checks to catch."""
from __future__ import annotations

import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"

MUTATIONS: List[Dict[str, str]] = [
    {
        "id": "M1_wrong_bond_stiffness_oracle",
        "file": "structural_ref/oracles.py",
        "old": "    C11 = 2.0 * W(e_xx)\n",
        "new": "    C11 = 2.0 * W(e_xx) * 1.1\n",
        "check": "from structural_ref import lattice as L\nr=L.affine_patch_test()\nassert r['stress_rel_error']<=1e-8, r['stress_rel_error']\n",
    },
    {
        "id": "M2_fem_epsc_scaled_half",
        "file": "structural_ref/fem.py",
        "old": "    return float(r * eps0)\n",
        "new": "    return float(0.5 * r * eps0)\n",
        "check": "from structural_ref import fem as F, oracles as O\nE=30e9; eps0=1e-3; Gc=300e3\nfor h in (0.05,0.03,0.02):\n    e=F.epsc_from_energy_consistency(E,eps0,Gc,h)\n    d=O.exact_one_element_dissipation(E,eps0,e)\n    assert abs(d['closed_form']-Gc/h)/(Gc/h)<=1e-10, (h,d)\n",
    },
    {
        "id": "M3_nodebeam_break_energy_dropped",
        "file": "structural_ref/nodebeam.py",
        "old": "                self.E_frac += E_frac_inc\n",
        "new": "                self.E_frac += 0.0\n",
        "check": "from structural_ref import nodebeam as NB\nr=NB.run_impact(a=0.02,v_impact=150.0,dt_factor=1.0,n_steps=400,break_strain=0.02)\nassert r['bonds_broken']>0 and r['closure_rel']<=1e-3, r['closure_rel']\n",
    },
    {
        "id": "M4_fragment_mass_loss",
        "file": "structural_ref/lifecycle.py",
        "old": "        M = float(np.sum(mi))\n",
        "new": "        M = float(np.sum(mi) * 0.99)\n",
        "check": "import numpy as np\nfrom structural_ref import lifecycle as L\nx=np.array([[0.,0.],[1.,0.2],[0.1,1.],[1.3,1.1]]); v=np.zeros_like(x)+0.5; m=np.array([1.,2.,1.5,.8]); e=np.array([[0,1],[2,3]])\nc=L.conservation_from_edges(x,v,m,e)\nassert c['mass_rel_error']<=1e-12, c['mass_rel_error']\n",
    },
    {
        "id": "M5_collision_ignores_restitution",
        "file": "structural_ref/lifecycle.py",
        "old": "    j = -(1.0 + e) * vn / (1.0 / m1 + 1.0 / m2)\n",
        "new": "    j = -(1.0 + 0.0) * vn / (1.0 / m1 + 1.0 / m2)\n",
        "check": "import numpy as np\nfrom structural_ref import lifecycle as L\nc=L.disk_collision(2.,1.,.5,.5,np.array([0.,0.]),np.array([5.,0.]),np.array([1.,0.]),np.array([-3.,0.]),e=0.8)\nassert c['p_conserved_rel']<=1e-12 and c['KE_loss_rel_error']<=1e-10, c['KE_loss_rel_error']\n",
    },
    {
        "id": "M6_graph_local_no_relabel",
        "file": "structural_ref/connectivity.py",
        "old": "        for x in side_exhausted:\n            self.comp[x] = new_label\n",
        "new": "        for x in side_exhausted:\n            self.comp[x] = self.comp[x]\n",
        "check": "import numpy as np\nfrom structural_ref import connectivity as C\nn=20; edges=np.array([[i,i+1] for i in range(n-1)]); loc=C.LocalGraphConnectivity(n,edges)\nloc.remove_edge(9,10)\nlab,nc=C.components_full(n,np.array([[i,i+1] for i in range(n-1) if i!=9]))\nassert loc.ncomp==2 and nc==2 and np.array_equal(C.canonical_partition(loc.comp),C.canonical_partition(lab))\n",
    },
    {
        "id": "M7_voxel_local_no_relabel",
        "file": "structural_ref/connectivity.py",
        "old": "            for (cx, cy, cz) in comp_set:\n                self.comp[cx, cy, cz] = new_label\n",
        "new": "            for (cx, cy, cz) in comp_set:\n                self.comp[cx, cy, cz] = old_label\n",
        "check": "import numpy as np\nfrom structural_ref import connectivity as C\nloc=C.LocalVoxelConnectivity(np.ones((5,5,5),bool))\nfor y in range(5):\n    for z in range(5):\n        loc.remove(2,y,z)\nlab,nc=C.voxel_full_components(loc.active)\nassert loc.ncomp==2 and nc==2\n# canonical equality check using the same canonical transform on both\nout=np.full_like(lab,-1)\nfor l in np.unique(lab):\n    if l<0: continue\n    idx=np.nonzero(lab==l); out[idx]=int(np.ravel_multi_index(idx,lab.shape).min())\nassert np.array_equal(loc.canonical(),out)\n",
    },
    {
        "id": "M8_nodebeam_force_sign_double",
        "file": "structural_ref/nodebeam.py",
        "old": "        np.add.at(f, j, -fvec)\n",
        "new": "        np.add.at(f, j, fvec)\n",
        "check": "from structural_ref import nodebeam as NB\nr=NB.run_impact(a=0.02,v_impact=150.0,dt_factor=1.0,n_steps=400,break_strain=0.02)\nassert r['momentum_rel_error']<=1e-12, r['momentum_rel_error']\n",
    },
    {
        "id": "M9_lifecycle_sleep_immediate",
        "file": "structural_ref/lifecycle.py",
        "old": "                if b.sleep_steps >= self.sleep_dwell:\n",
        "new": "                if b.sleep_steps >= 0:\n",
        "check": "from structural_ref import lifecycle as L\nlm=L.LifecycleManager(sleep_speed=0.1,sleep_dwell=5,wake_impulse=0.5)\nb=lm.add_body('b',2.,.1,[0.,0.1],[0.05,0.],state='dynamic')\nlm.step(0.01)\nassert b.state=='dynamic', b.state\n",
    },
]


def run_check(pythonpath: Path, code: str, timeout: int = 120):
    env = dict(os.environ)
    env["PYTHONPATH"] = str(pythonpath)
    p = subprocess.run([sys.executable, "-c", code], env=env, capture_output=True, text=True, timeout=timeout)
    return {"returncode": p.returncode, "stdout": p.stdout[-500:], "stderr": p.stderr[-1200:]}


def main() -> int:
    results = []
    tmp_root = Path(tempfile.mkdtemp(prefix="structural_ref_mut_"))
    try:
        for m in MUTATIONS:
            base = run_check(SRC, m["check"])
            work = tmp_root / m["id"]
            shutil.copytree(SRC, work)
            target = work / m["file"]
            text = target.read_text(encoding="utf-8")
            if m["old"] not in text:
                results.append({"id": m["id"], "status": "HARNESS_ERROR", "reason": "old string not found", "baseline": base})
                continue
            mutated = text.replace(m["old"], m["new"], 1)
            target.write_text(mutated, encoding="utf-8", newline="\n")
            mut = run_check(work, m["check"])
            caught = (base["returncode"] == 0 and mut["returncode"] != 0)
            results.append({
                "id": m["id"], "file": m["file"], "baseline_returncode": base["returncode"],
                "mutant_returncode": mut["returncode"], "status": "CAUGHT" if caught else "MISSED",
                "baseline_stderr_tail": base["stderr"][-300:], "mutant_stderr_tail": mut["stderr"][-500:],
            })
    finally:
        shutil.rmtree(tmp_root, ignore_errors=True)
    ok = all(r["status"] == "CAUGHT" for r in results)
    out = {"status": "PASS" if ok else "FAIL", "caught": sum(r["status"] == "CAUGHT" for r in results), "total": len(results), "mutations": results}
    out_path = ROOT / "results" / "raw" / "mutations.json"
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(out, indent=2, ensure_ascii=True) + "\n", encoding="utf-8", newline="\n")
    for r in results:
        print(r["status"], r["id"])
    print("MUTATIONS", out["status"], out["caught"], "/", out["total"])
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
