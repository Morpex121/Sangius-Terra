#!/usr/bin/env python3
"""MASTER-REMEDIATION-1 CPU reference run (scoped, not native acceptance)."""
from __future__ import annotations
import hashlib, json, os, sys, time

PKG = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(PKG, "src", "python"))
import remediation_lib as L  # noqa: E402

ROOT = r"C:\Users\Hasee\Desktop\projekt"

def w(rel, obj):
    p = os.path.join(PKG, "raw", rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w", encoding="utf-8", newline="\n") as f:
        json.dump(obj, f, ensure_ascii=False, indent=2, sort_keys=True)
        f.write("\n")

def sha256_file(p):
    if not os.path.exists(p):
        return None
    return hashlib.sha256(open(p, "rb").read()).hexdigest()

def main() -> int:
    t0 = time.perf_counter()
    results = {}
    for name, fn in [("sms_crack_band", L.run_crack), ("sms_pd_high04_07", L.run_pd_suite),
                     ("water_am", L.run_water), ("matter_em_thermal", L.run_matter_em),
                     ("spacetime_s06", L.run_spacetime),
                     ("native_static", lambda: L.run_native_static(ROOT)),
                     ("new_inter_system_scenarios", L.run_new_scenarios)]:
        r = fn()
        results[name] = r
        if "before" in r: w("before/" + name + ".json", r["before"])
        if "after" in r: w("after/" + name + ".json", r["after"])
        if "oracle" in r: w("oracle/" + name + ".json", r["oracle"])
        if "mutations" in r: w("mutations/" + name + ".json", r["mutations"])
        print(name, "PASS" if r.get("pass") else "FAIL",
              [] if r.get("pass") else [k for k, v in r.get("checks", {}).items() if not v])
    # provenance snapshot hashes from read-only candidates
    prov = {}
    for label, p in [
        ("rd3_results", r"C:\Users\Hasee\Desktop\projekt\Game-WaterAdaptiveRD3\Game\docs\WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3\raw\rd3_results.json"),
        ("s06_raw", r"C:\Users\Hasee\Desktop\projekt\Game-SpacetimeFieldsRD1\Game\docs\SPACETIME-AND-GRAVITATIONAL-FIELDS-RD-1\raw\S06.json"),
        ("materials_csv", r"C:\Users\Hasee\Desktop\projekt\Game-WaterAdaptiveRD3\Game\docs\data\materials.csv"),
        ("TerraWaterCatalog", r"C:\Users\Hasee\Desktop\projekt\Game-WaterAdaptiveRD3\Game\Source\Game\Materials\TerraWaterCatalog.h"),
        ("MaterialProfile", r"C:\Users\Hasee\Desktop\projekt\Game-WaterAdaptiveRD3\Game\Source\Game\Materials\MaterialProfile.h"),
    ]:
        prov[label] = {"path": p, "exists": os.path.exists(p), "sha256": sha256_file(p)}
    w("evidence_provenance.json", prov)
    summary = {"status": "PASS" if all(r.get("pass") for r in results.values()) else "FAIL",
               "elapsed_s": round(time.perf_counter() - t0, 4), "seed": L.GLOBAL_SEED,
               "sections": {k: {"pass": bool(v.get("pass")),
                                "failed_checks": [c for c, ok in v.get("checks", {}).items() if not ok]}
                            for k, v in results.items()},
               "scope": "CPU_REFERENCE_SCOPED; BUILD=NOT_RUN; TEST_EXECUTION_CPP=NOT_RUN; UE_NOT_RUN; GPU_NOT_MEASURED; RUNTIME_NOT_RUN; PRODUCTION_ACCEPTANCE=false"}
    w("run_summary.json", summary)
    print("OVERALL", summary["status"], summary["elapsed_s"])
    return 0 if summary["status"] == "PASS" else 1

if __name__ == "__main__":
    raise SystemExit(main())
