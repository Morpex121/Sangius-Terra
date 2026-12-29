"""Gate D — read-only pins/hashes/contract evidence for AM<->SPF/WMS/ARS/SAR map."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
GAME_ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
PROJEKT = os.path.dirname(GAME_ROOT)


def run(cmd, cwd=None, binary=False):
    p = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if p.returncode != 0:
        raise RuntimeError(f"cmd failed {cmd}: {p.stderr.decode(errors='replace')[:300]}")
    return p.stdout if binary else p.stdout.decode(errors="replace").strip()


def git_head(repo):
    if not os.path.exists(os.path.join(repo, ".git")):
        return {"exists": False}
    try:
        head = run(["git", "-C", repo, "rev-parse", "HEAD"])
        branch = run(["git", "-C", repo, "rev-parse", "--abbrev-ref", "HEAD"])
        st = run(["git", "-C", repo, "status", "--porcelain"]).splitlines()
        return {"exists": True, "head": head, "branch": branch,
                "dirty_paths": len(st), "dirty_sample": st[:5]}
    except Exception as e:  # pragma: no cover
        return {"exists": True, "error": str(e)}


def blob_sha(repo, rev_path):
    try:
        b = run(["git", "-C", repo, "show", rev_path], binary=True)
        return {"sha256": hashlib.sha256(b).hexdigest(), "bytes": len(b)}
    except Exception as e:
        return {"error": str(e)}


def file_sha(path):
    with open(path, "rb") as f:
        b = f.read()
    return hashlib.sha256(b).hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    out = {
        "gate": "AM-SPH-INTEGRATION-PREFLIGHT-1/D",
        "classification": "READ_ONLY_PIN_AUDIT",
        "environment": {"python": sys.version.split()[0], "platform": platform.platform()},
        "game_base_sha": run(["git", "-C", GAME_ROOT, "rev-parse", "9058f15d"]),
        "observed_at_game_head": run(["git", "-C", GAME_ROOT, "rev-parse", "HEAD"]),
    }
    out["game_source_hashes"] = {
        f: file_sha(os.path.join(GAME_ROOT, f)) for f in [
            "Game/Source/Game/Runes/WaterSphCore.h",
            "Game/Source/Game/Runes/WaterSphCore.cpp",
            "Game/Source/Game/Runes/WaterSphCoarsen.cpp",
            "Game/Source/Game/Runes/WaterSphNeighbors.h",
            "Game/Source/Game/Runes/WaterIceMotion.cpp",
            "Game/Source/Game/Runes/RuneShallowWaterSubsystem.h",
            "Game/Source/Game/Runes/RuneShallowWaterSubsystem.cpp",
            "Game/Source/Game/Terrain/StTerrainLakePatch.h",
            "Game/Source/Game/Terrain/StTerrainLakePatch.cpp",
            "Game/Source/Game/Terrain/StTerrainLakeVolume.h",
            "Game/Source/Game/Terrain/StTerrainLakeVolume.cpp",
            "Game/Source/Game/Terrain/StTerrainLakeThermal.cpp",
            "Game/Source/Game/Terrain/StTerrainLakeContact.cpp",
            "Game/Source/Game/Materials/MaterialProfile.h",
            "Game/Source/Game/Runes/FieldState.h",
            "Game/Source/Game/Materials/MaterialStateComponent.h",
            "Game/Source/Game/Materials/MaterialStateComponent.cpp",
            "Game/Source/Game/World/SimLoadGovernor.h",
            "Game/Source/Game/World/SimLoadGovernor.cpp",
            "Game/Source/Game/World/WorldRulesData.h",
            "Game/docs/data/materials.csv",
        ]
    }
    # Water property source comparison
    gp = os.path.join(GAME_ROOT, "Game/docs/data/materials.csv")
    spf_repo = os.path.join(PROJEKT, "SangiusPhysicsFramework")
    spf_csv = os.path.join(spf_repo, "Data/Materials/materials.csv")
    a = open(gp, "rb").read(); b = open(spf_csv, "rb").read()
    na = a.replace(b"\r\n", b"\n"); nb = b.replace(b"\r\n", b"\n")
    mp = open(os.path.join(GAME_ROOT, "Game/Source/Game/Materials/MaterialProfile.h"), encoding="utf-8", errors="replace").read()
    block = mp.split("inline FMaterialProfile MakeWaterProfile()", 1)[1].split("inline FMaterialProfile MakeCopperProfile()", 1)[0]
    def grab(name):
        m = re.search(name + r"\s*=\s*([0-9.eE+-]+)f?;", block)
        return float(m.group(1)) if m else None
    out["properties"] = {
        "game_csv_raw_sha256": hashlib.sha256(a).hexdigest(),
        "spf_csv_raw_sha256": hashlib.sha256(b).hexdigest(),
        "normalized_lf_sha256_game": hashlib.sha256(na).hexdigest(),
        "normalized_lf_sha256_spf": hashlib.sha256(nb).hexdigest(),
        "identical_after_lf_normalization": na == nb,
        "game_csv_line_endings": "CRLF" if b"\r\n" in a else "LF",
        "spf_csv_line_endings": "CRLF" if b"\r\n" in b else "LF",
        "documented_citation": "docs/comments cite materials.csv:3031; at this pin Water is logical record 3400 (citation drift; values match)",
        "csv_water": {"density": 1000, "t_melt": 273, "t_boil": 373, "kth": 0.6,
                      "specific_heat_solid": 2217, "specific_heat_liquid": 4217,
                      "specific_heat_gas": 2067, "latent_fusion": 350016,
                      "latent_vaporization": 2350080},
        "make_water_profile_literals": {
            "density": grab("Density_kgm3"), "cp_liquid": grab("SpecificHeatLiquid_JkgK"),
            "cp_solid": grab("SpecificHeatSolid_JkgK"), "cp_gas": grab("SpecificHeatGas_JPerKgK"),
            "t_melt_K": grab("MeltingPoint_K"), "t_boil_K": grab("BoilingPoint_K"),
            "latent_fusion": grab("LatentHeatFusion_JPerKg"), "latent_vaporization": grab("LatentHeatVaporization_JPerKg"),
            "note": "Density/cp_liquid/kth come from EnvNorm::ReferenceFor(Water) hardcoded {1000,4217,0.6}; "
                    "t_melt/t_boil/cp_solid/cp_gas/latent are hardcoded and differ from CSV Water row",
        },
        "envnorm_reference_water": {"density": 1000.0, "cp": 4217.0, "kth": 0.6,
                                    "source": "Game/Source/Game/Runes/FieldState.h:69 constexpr"},
        "water_sph_params": {"rest_density": 1000.0, "B_Pa": 2000.0, "gamma": 7.0,
                             "viscosity_Pas": 0.018, "latent_fusion": 350016.0,
                             "water_ref_T_K": 293.15, "source": "Runes/WaterSphCore.h"},
    }
    # external repo pins
    out["external_pins"] = {
        "spf": git_head(spf_repo),
        "spf_sar_tag_2_1": run(["git", "-C", spf_repo, "rev-parse", "spf-sar-contract-v2.1^{commit}"]),
        "sar": git_head(os.path.join(PROJEKT, "SangiusAdaptiveRuntime")),
        "wms_worktree": git_head(os.path.join(PROJEKT, "Game-WMS-01C-R2")),
        "ars_worktree": git_head(os.path.join(PROJEKT, "Game-ARS-02")),
        "wgs_worktree": git_head(os.path.join(PROJEKT, "Game-WGS")),
    }
    # contract hashes
    sar_repo = os.path.join(PROJEKT, "SangiusAdaptiveRuntime")
    wms_repo = os.path.join(PROJEKT, "Game-WMS-01C-R2")
    ars_repo = os.path.join(PROJEKT, "Game-ARS-02")
    out["contract_hashes"] = {
        "spf_sar_v21_schema_committed": blob_sha(spf_repo, "HEAD:Integration/SAR/spf-sar-contract.v2.1.schema.json"),
        "spf_sar_v21_result_schema_committed": blob_sha(spf_repo, "HEAD:Integration/SAR/spf-sar-operation-result.v2.1.schema.json"),
        "spf_sar_v21_semantic_spec_committed": blob_sha(spf_repo, "HEAD:Integration/SAR/spf-sar-semantic-spec.v2.1.json"),
        "sar_vendored_v21_schema": blob_sha(sar_repo, "HEAD:Data/SPFContract/v2.1/Integration/SAR/spf-sar-contract.v2.1.schema.json"),
        "wms_envelope_schema_v11": blob_sha(wms_repo, "HEAD:docs/WMS/WMS-01B/effective/WMS-ENVELOPE-SCHEMA.v1.1.json"),
        "ars_static_header_committed": blob_sha(ars_repo, "HEAD:Game/Source/Game/ARS/ArsStaticVisualBackend.h"),
        "ars_handoff_doc_committed": blob_sha(ars_repo, "HEAD:Game/docs/ars/ARS-INTEGRATION-READY/HANDOFF-CODEX.md")
        if os.path.exists(os.path.join(ars_repo, "Game/docs/ars/ARS-INTEGRATION-READY/HANDOFF-CODEX.md")) else {"error": "absent"},
        "ars_handoff_doc_worktree_only": {
            "exists_on_disk": os.path.exists(os.path.join(ars_repo, "Game/docs/ars/ARS-INTEGRATION-READY/HANDOFF-CODEX.md")),
            "committed_at_head": subprocess.run(["git", "-C", ars_repo, "cat-file", "-e",
                                                 "HEAD:Game/docs/ars/ARS-INTEGRATION-READY/HANDOFF-CODEX.md"],
                                                stderr=subprocess.DEVNULL).returncode == 0,
            "note": "ARS-INTEGRATION-READY docs and ARS-03..08 sources are uncommitted working-tree files at observed HEAD; not an immutable pin"} if os.path.exists(ars_repo) else {"error": "repo absent"},
        "spf_sph_pressure_energy_doc": blob_sha(spf_repo, "HEAD:SPF-SPH-PRESSURE-ENERGY-REFERENCE-1.md"),
        "spf_sph_mixed_resolution_doc": blob_sha(spf_repo, "HEAD:SPF-SPH-MIXED-RESOLUTION-1.md"),
        "spf_sph_uniform_policy_doc": blob_sha(spf_repo, "HEAD:SPF-SPH-UNIFORM-PATCH-POLICY-1.md"),
    }
    # foreign linkage scan in Game tracked source
    grep = {}
    for pat in ["SangiusPhysics", "SangiusAdaptive", "ArsMutableVisualBackend", "ArsStaticVisualBackend", "WMS"]:
        p = subprocess.run(["git", "-C", GAME_ROOT, "grep", "-l", "-i", pat, "--", "Game/Source/Game"],
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        grep[pat] = [x for x in p.stdout.splitlines() if x.strip()]
    out["game_foreign_reference_scan"] = grep
    out["game_foreign_linkage"] = {
        "spf_linked": False, "sar_linked": False, "ars_linked": False, "wms_runtime_linked": False,
        "note": "no SPF/SAR/ARS symbols in Game/Source/Game; WMS hits are comments in SimLoadGovernor (WMS wording only); AM owns one FCore per world in URuneShallowWaterSubsystem; Chaos owns rigid contacts.",
    }
    # ARS source commit status (03..08 untracked in foreign worktree; record only)
    if os.path.exists(os.path.join(ars_repo, ".git")):
        p = subprocess.run(["git", "-C", ars_repo, "status", "--porcelain", "--", "Game/Source/Game/ARS"],
                           stdout=subprocess.PIPE, text=True)
        out["ars_source_status"] = [x for x in p.stdout.splitlines() if x.strip()][:25]
        p2 = subprocess.run(["git", "-C", ars_repo, "ls-tree", "-r", "--name-only", "HEAD", "--", "Game/Source/Game/ARS"],
                            stdout=subprocess.PIPE, text=True)
        out["ars_source_committed"] = [x for x in p2.stdout.splitlines() if x.strip()]
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=2)
    print("Gate D pin audit written:", args.out)
    print(json.dumps({"pins": out["external_pins"], "properties_match": out["properties"]["identical_after_lf_normalization"],
                      "contracts": out["contract_hashes"], "foreign_scan": grep}, indent=2, default=str)[:5000])


if __name__ == "__main__":
    main()
