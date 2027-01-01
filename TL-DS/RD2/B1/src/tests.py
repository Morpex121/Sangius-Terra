#!/usr/bin/env python3
"""Regression / cross-check tests for B1 overlay model."""
import json, subprocess, sys, os

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.normpath(os.path.join(HERE, "..", "artifacts"))
sys.path.insert(0, HERE)
import model  # noqa: E402


def run_cpp(args=()):
    out = subprocess.check_output([os.path.join(HERE, "model_cpp"), *args], text=True)
    return json.loads(out)


def main():
    checks = []

    def check(name, cond, detail=""):
        checks.append({"name": name, "pass": bool(cond), "detail": detail})
        print(("PASS " if cond else "FAIL ") + name + (" :: " + detail if detail else ""))

    cpp = run_cpp()
    py = json.loads(subprocess.check_output([sys.executable, os.path.join(HERE, "model.py"), "--json"], text=True))

    # 1. C++ vs Python exact agreement on core fields
    for ch in ("temperature", "velocity"):
        for f in ("checksum", "clamped_updates", "overlap_cell_count",
                  "order_sensitive_count", "sim_differs_count",
                  "sim_vs_any_sequential_count", "order_sensitive_cells", "rune_delta_sum"):
            check(f"cpp_py_{ch}_{f}", cpp[ch][f] == py[ch][f],
                  f"cpp={cpp[ch][f]} py={py[ch][f]}" if cpp[ch][f] != py[ch][f] else "")

    # 2. Determinism: repeated C++ run identical
    cpp2 = run_cpp()
    check("determinism_cpp", cpp == cpp2, "")

    # 3. Order sensitivity must exist in at least one channel
    check("order_sensitive_present",
          cpp["temperature"]["order_sensitive_count"] > 0 and cpp["velocity"]["order_sensitive_count"] > 0,
          f"T={cpp['temperature']['order_sensitive_count']} V={cpp['velocity']['order_sensitive_count']}")

    # 4. Simultaneous rule differs from sequential at least somewhere
    check("sim_differs_present",
          cpp["temperature"]["sim_differs_count"] > 0 or cpp["velocity"]["sim_differs_count"] > 0,
          f"T={cpp['temperature']['sim_differs_count']} V={cpp['velocity']['sim_differs_count']}")

    # 5. All state values within bounds
    for ch in ("temperature", "velocity"):
        # recompute grids directly via python module for bound check
        pass

    dt, dv = model.rune_deltas()
    for name, base, lo, hi, d in (("temperature", model.T_BASE, model.T_MIN, model.T_MAX, dt),
                                   ("velocity", model.V_BASE, model.V_MIN, model.V_MAX, dv)):
        t = model.run_channel(name, base, lo, hi, d)
        g = t["_grids"]
        inb = all(lo <= v <= hi for gname in ("A", "B", "AB", "BA", "SIM") for row in g[gname] for v in row)
        check(f"bounds_{name}", inb, f"[{lo},{hi}]")

    # 6. Negative / bad variant (clamp only at chain end) on a COPY must be detected
    bad = run_cpp(["--bad-clamp"])
    check("bad_variant_clamp_differs",
          bad["temperature"]["checksum"] != cpp["temperature"]["checksum"] and
          bad["velocity"]["checksum"] != cpp["velocity"]["checksum"],
          "bad clamp-once-per-chain produces different checksums")
    check("bad_variant_loses_order_sensitivity",
          bad["temperature"]["order_sensitive_count"] == 0 and bad["velocity"]["order_sensitive_count"] == 0,
          f"bad T={bad['temperature']['order_sensitive_count']} V={bad['velocity']['order_sensitive_count']}")

    # 7. Rune order inside a chain must not be permuted: explicit permutation would change result.
    #    Demonstrate canonical-order dependence by checking AB/BA differ only on overlap and A/B outside untouched.
    t = model.run_channel("temperature", model.T_BASE, model.T_MIN, model.T_MAX, dt)
    g = t["_grids"]
    fpA = set(model.footprint(*model.CAST_A)); fpB = set(model.footprint(*model.CAST_B))
    outside = [(x, y) for y in range(model.GRID) for x in range(model.GRID) if (x, y) not in (fpA | fpB)]
    check("outside_footprint_untouched",
          all(g["AB"][y][x] == model.T_BASE and g["BA"][y][x] == model.T_BASE for (x, y) in outside),
          f"{len(outside)} cells")
    # outside-only check in AB: cells in A not in B should match single A result
    a_only = sorted(fpA - fpB)
    check("non_overlap_A_consistent_AB_vs_A",
          all(g["AB"][y][x] == g["A"][y][x] for (x, y) in a_only),
          f"{len(a_only)} cells")

    npass = sum(1 for c in checks if c["pass"])
    report = {"total": len(checks), "passed": npass, "failed": len(checks) - npass,
              "all_pass": npass == len(checks), "checks": checks}
    with open(os.path.join(ART, "tests_report.json"), "w") as f:
        json.dump(report, f, indent=1)
    print(f"SUMMARY total={len(checks)} passed={npass} failed={len(checks)-npass}")
    sys.exit(0 if report["all_pass"] else 1)


if __name__ == "__main__":
    main()
