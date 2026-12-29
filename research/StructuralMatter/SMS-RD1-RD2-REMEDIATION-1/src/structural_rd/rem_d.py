"""Gate D remediation: adaptive memory/compact history/serialization/invariants."""
from __future__ import annotations
import copy, gc, pickle, tempfile, time, tracemalloc
from pathlib import Path
import numpy as np
from . import adaptive as ad
from .rem_b import _j


def inv_equal(a, b, skip=("dof",)):
    out = {}
    for k in a:
        if k in skip:
            continue
        if k in ("ids", "broken_ids"):
            out[k] = a[k] == b[k]
        elif k in ("com", "momentum"):
            out[k] = bool(np.allclose(a[k], b[k], rtol=1e-12, atol=1e-12))
        elif isinstance(a[k], float):
            den = max(abs(b[k]), 1e-30)
            out[k] = abs(a[k] - b[k]) <= (1e-10 if k == "enthalpy" else 1e-12) * max(den, 1.0)
        else:
            out[k] = a[k] == b[k]
    return out, all(out.values())


def _tracemalloc_run(factory):
    gc.collect()
    tracemalloc.start()
    t0 = time.perf_counter()
    obj = factory()
    dt = time.perf_counter() - t0
    cur, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    return obj, {"current_bytes": int(cur), "peak_bytes": int(peak), "create_s": dt}


def _serialized_bytes(segs):
    return len(pickle.dumps(segs, protocol=4))


def run_adaptive_study():
    N = 64
    # exact audit-style baseline (full members) + our steady/resident measurements
    def make_fine():
        f = ad.make_fine_chain(n=N, rng=np.random.default_rng(20261219), generic_micro=True)
        f[5].fine.damage = 0.2; f[12].fine.plastic = 0.0012
        f[20].fine.damage = 0.55; f[41].fine.plastic = 0.0004
        return f
    fine_obj, fine_mem = _tracemalloc_run(make_fine)
    full_obj, full_mem = _tracemalloc_run(lambda: ad.coarsen(make_fine(), 8, 28, compact=False))
    comp_obj, comp_mem = _tracemalloc_run(lambda: ad.coarsen(make_fine(), 8, 28, compact=True))
    # clean resident bytes after deleting originals (factory returns only result)
    def make_full_only():
        f = make_fine(); c = ad.coarsen(f, 8, 28, compact=False); del f; return c
    def make_comp_only():
        f = make_fine(); c = ad.coarsen(f, 8, 28, compact=True); del f; return c
    full_obj2, full_res = _tracemalloc_run(make_full_only)
    comp_obj2, comp_res = _tracemalloc_run(make_comp_only)
    full_retained = sum(s.n_members for s in full_obj2)
    comp_retained = sum(s.n_members for s in comp_obj2)
    # hidden O(N) count: FineElement objects held in full history
    full_fine_objects = sum(len(s.members) for s in full_obj2 if s.kind == "coarse")
    comp_fine_objects = sum(len(s.members) for s in comp_obj2 if s.kind == "coarse")
    # reconstruction tests: multiple seeds/patterns including heterogeneous damage
    multi = []
    for seed in [20261219, 7, 123]:
        f = ad.make_fine_chain(n=64, rng=np.random.default_rng(seed), generic_micro=True)
        for i, d in [(3, 0.15), (17, 0.45), (29, 0.8), (45, 0.3)]:
            f[i].fine.damage = d
        for i, p in [(6, 0.001), (22, 0.0005), (50, 0.002)]:
            f[i].fine.plastic = p
        iv0 = ad.invariants(f)
        cf = ad.coarsen(copy.deepcopy(f), 8, 28, compact=False)
        cc = ad.coarsen(copy.deepcopy(f), 8, 28, compact=True)
        ivf = ad.invariants(cf); ivc = ad.invariants(cc)
        eqf, okf = inv_equal(iv0, ivf); eqc, okc = inv_equal(iv0, ivc)
        # refines: one coarse segment to 20 fine
        rf = ad.refine(copy.deepcopy(cf), 8); rc = ad.refine(copy.deepcopy(cc), 8)
        eqr, okr = inv_equal(iv0, ad.invariants(rf))
        eqrc, okc_r = inv_equal(iv0, ad.invariants(rc))
        obs = {"pos": max(s.observed_error_pos for s in cf if s.kind == "coarse"),
               "vel": max(s.observed_error_vel for s in cf if s.kind == "coarse"),
               "temp": max(s.observed_error_temp for s in cf if s.kind == "coarse")}
        multi.append({"seed": seed, "full_invariants_ok": okf, "compact_invariants_ok": okc,
                      "refine_full_ok": okr, "refine_compact_ok": okc_r,
                      "observed_error": obs, "bound_type": "observed_error_not_a_priori_bound",
                      "failed_fields_compact": [k for k, v in eqc.items() if not v]})
    # broken/crack information preservation and no-healing
    f3 = ad.make_fine_chain(n=16, rng=np.random.default_rng(3))
    f3[7].fine.broken = True
    ivb = ad.invariants(f3)
    refused = False
    try:
        ad.coarsen(copy.deepcopy(f3), 4, 10, compact=True)
    except ValueError:
        refused = True
    c3 = ad.coarsen(copy.deepcopy(f3), 8, 12, compact=True)
    r3 = ad.refine(copy.deepcopy(c3), 8)
    _, no_heal_crack = inv_equal(ivb, ad.invariants(r3))
    # 50 cycles compact with damage/plastic
    base = ad.make_fine_chain(n=48, rng=np.random.default_rng(20261219), generic_micro=True)
    base[10].fine.damage = 0.3; base[15].fine.plastic = 0.0007
    inv0 = ad.invariants(base)
    cur = copy.deepcopy(base); maxdiff = {}; mono = True
    t0 = time.perf_counter()
    for _ in range(50):
        db = [s.fine.damage for s in cur]
        c2 = ad.coarsen(cur, 8, 28, compact=True)
        c2 = ad.refine(c2, 8)
        da = [s.fine.damage for s in c2]
        if any(da[i] < db[i] - 1e-15 for i in range(len(db))):
            mono = False
        iv = ad.invariants(c2)
        for k in ["mass", "enthalpy", "damage_integral", "damage_max", "plastic_total",
                  "strength_min", "k_eff_series"]:
            den = max(abs(inv0[k]), 1e-30)
            d = abs(iv[k] - inv0[k]) / den if isinstance(inv0[k], float) else iv[k] != inv0[k]
            maxdiff[k] = max(maxdiff.get(k, 0.0), float(d) if isinstance(d, float) else float(d))
        maxdiff["com"] = max(maxdiff.get("com", 0.0), float(np.max(np.abs(iv["com"] - inv0["com"]))))
        maxdiff["momentum"] = max(maxdiff.get("momentum", 0.0), float(np.linalg.norm(iv["momentum"] - inv0["momentum"])))
        maxdiff["L"] = max(maxdiff.get("L", 0.0), abs(iv["L"] - inv0["L"]))
        if iv["ids"] != inv0["ids"] or iv["broken_ids"] != inv0["broken_ids"]:
            mono = False
        cur = c2
    cycles_wall = time.perf_counter() - t0
    # auto-refine compact vs fine brittle chain
    fc = ad.make_fine_chain(n=64, m=1.0, k=1.0e6, l0=0.05, strength=1000.0)
    for i, seg in enumerate(fc):
        seg.fine.strength = 1000.0 * (1.05 + 0.10 * ((i * 13) % 7) / 7.0)
    fc[37].fine.strength = 650.0
    ref = ad.solve_elastic_brittle_static(fc, 0.10, auto_refine=False)
    adp = [copy.deepcopy(s) for s in fc]
    for start in range(60, 7, -4):
        adp = ad.coarsen(adp, start, start + 4, compact=True)
    adpr = ad.solve_elastic_brittle_static(adp, 0.10, auto_refine=True)
    auto_ok = (ref["fractured"] and adpr["fractured"] and ref["member_id"] == adpr["member_id"] and
               abs(ref["position"] - adpr["position"]) <= 0.05 + 1e-12 and
               abs(ref["load"] - adpr["load"]) <= 0.02 * abs(ref["load"]) and adpr["refines"] >= 1)
    # external storage mock: pickle write/read + recover invariants
    inv64 = ad.invariants(fine_obj)
    full_bytes = _serialized_bytes(full_obj2)
    comp_bytes = _serialized_bytes(comp_obj2)
    with tempfile.TemporaryDirectory() as td:
        p = Path(td) / "compact.json.bin"
        t0 = time.perf_counter(); p.write_bytes(pickle.dumps(comp_obj2, protocol=4))
        blob = p.read_bytes(); loaded = pickle.loads(blob); io_s = time.perf_counter() - t0
        rl = ad.refine(copy.deepcopy(loaded), 8)
        _, io_inv_ok = inv_equal(inv64, ad.invariants(rl))
    # scaling N
    scaling = []
    for n in [64, 256, 1024]:
        def make(n=n):
            f = ad.make_fine_chain(n=n, rng=np.random.default_rng(1), generic_micro=True)
            for i in range(0, n, max(1, n // 8)):
                f[i].fine.damage = 0.4
            return f
        t0 = time.perf_counter(); f = make(); cf = ad.coarsen(copy.deepcopy(f), 8, n - 8, compact=False)
        tf = time.perf_counter() - t0; flen = time.perf_counter()
        full_b = _serialized_bytes(cf)
        iv = ad.invariants(cf)
        t0 = time.perf_counter(); cc = ad.coarsen(copy.deepcopy(f), 8, n - 8, compact=True)
        tc = time.perf_counter() - t0; comp_b = _serialized_bytes(cc)
        t0 = time.perf_counter(); rc = ad.refine(copy.deepcopy(cc), 8); tr = time.perf_counter() - t0
        _, oks = inv_equal(ad.invariants(f), ad.invariants(rc))
        scaling.append({"N": n, "full_serialized_bytes": full_b,
                        "compact_serialized_bytes": comp_b,
                        "compact_ratio_vs_full": comp_b / max(full_b, 1),
                        "full_coarsen_s": tf, "compact_coarsen_s": tc,
                        "compact_refine_s": tr, "compact_invariants_ok": oks})
    # computed verdicts
    obs_ok = all(r["full_invariants_ok"] and r["compact_invariants_ok"] and
                 r["refine_full_ok"] and r["refine_compact_ok"] for r in multi)
    def md(k, tol):
        return maxdiff.get(k, 0.0) <= tol
    inv_verdict = {
        "mass": md("mass", 1e-12), "com": md("com", 1e-12),
        "momentum": md("momentum", 1e-12), "L": md("L", 1e-12),
        "enthalpy": md("enthalpy", 1e-10),
        "damage_history": all(r["compact_invariants_ok"] for r in multi) and
                          md("damage_integral", 1e-12) and md("damage_max", 1e-12) and mono,
        "plastic_history": md("plastic_total", 1e-12),
        "strength_history": md("strength_min", 1e-12),
        "elastic_series_k": md("k_eff_series", 1e-12),
        "ids_lineage_topology": all(r["compact_invariants_ok"] for r in multi) and mono,
        "no_healing": no_heal_crack and refused, "reload_50_cycles": mono,
        "auto_refine": auto_ok, "external_storage_recovery": io_inv_ok and oks,
        "crack_info_preserved": refused and no_heal_crack}
    inv_pass = all(inv_verdict.values()) and obs_ok
    return _j({
        "baseline_hidden_history": {
            "fine_N": N, "full_retained_members": full_retained,
            "compact_retained_members": comp_retained,
            "full_FineElement_objects_in_coarse": full_fine_objects,
            "compact_FineElement_objects_in_coarse": comp_fine_objects,
            "audit_reference_peak_approx": {"fine_peak": 80304, "coarsen_peak": 97748},
            "fine_mem_audit_style": fine_mem, "full_mem_audit_style": full_mem,
            "compact_mem_audit_style": comp_mem,
            "full_resident": full_res, "compact_resident": comp_res},
        "multi_seed": multi, "crack_no_heal": {"coarsen_across_broken_refused": refused,
            "broken_id_preserved": no_heal_crack},
        "cycles_50_compact": {"max_diff": maxdiff, "damage_monotone": mono,
                              "wall_s": cycles_wall},
        "auto_refine": {"fine": {"load": ref["load"], "member_id": ref["member_id"],
                                 "position": ref["position"]},
                        "compact_adaptive": {"load": adpr["load"], "member_id": adpr["member_id"],
                                             "position": adpr["position"], "refines": adpr["refines"]},
                        "ok": bool(auto_ok)},
        "serialized_external_mock": {"full_bytes": full_bytes, "compact_bytes": comp_bytes,
                                     "compact_ratio": comp_bytes / max(full_bytes, 1),
                                     "io_time_s": io_s, "readback_invariants_ok": io_inv_ok,
                                     "kind": "stdlib_pickle_tempfile_mock_not_WMS"},
        "scaling": scaling, "invariant_verdict": inv_verdict,
        "status": "PASS" if inv_pass else "FAIL",
        "bound_note": "observed_error_* are post-hoc reconstruction errors; no a priori "
                      "pointwise bound claimed; O(N) exact history acknowledged and measured"})
