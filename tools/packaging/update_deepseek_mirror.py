#!/usr/bin/env python3
"""Refresh the cloud-lab technical mirror with the DeepSeek Stage 01-04 worktree.

Read-only for Game-DeepSeek and TL-DS; writes staged files into this mirror worktree.
No push is performed by this script.
"""
import csv
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import tarfile
from collections import Counter, defaultdict
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROJEKT = ROOT.parents[1] if ROOT.parent.name == ".cloud-lab-tmp" else Path(r"C:\Users\Hasee\Desktop\projekt")
# ROOT is ...\projekt\.cloud-lab-tmp\deepseek-mirror-2027-01-01
PROJEKT = ROOT.parents[1]
GAME_WT = PROJEKT / "Game-DeepSeek"
TLDS = PROJEKT / "TL-DS"
SOURCE_REF = "7686d82fb19262e3f4fbbc24ca475987e31cfcb2"
PREVIOUS_CLOUD = "f132c645b7267795a6d0b3a5455479fab439d946"
PREVIOUS_PRODUCTION = "1ef838b7f3d6ef8d5c07f0bad166cf97290baa70"
NOW = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")

ALLOWED = {".cpp", ".h", ".hpp", ".inl", ".cs", ".py", ".md", ".txt", ".csv", ".json",
           ".ini", ".ps1", ".cmd", ".sh", ".yml", ".yaml", ".cmake", ".hlsl", ".usf",
           ".ush", ".toml", ".cfg", ".uproject", ".uplugin", ".sha256", ".html",
           ".gitignore", ".gitattributes", ".editorconfig", ".tsv", ".patch", ".diff",
           ".js", ".fixture", ".example"}
FORBIDDEN = {".exe", ".dll", ".pyd", ".obj", ".lib", ".pdb", ".uasset", ".umap", ".png",
             ".jpg", ".jpeg", ".gif", ".bmp", ".blend", ".fbx", ".wav", ".mp4", ".pyc",
             ".zip", ".7z", ".tar", ".gz", ".bak", ".backup", ".ndjson", ".jsonl",
             ".pak", ".ucas", ".utoc", ".so", ".a", ".o", ".class", ".jar", ".nupkg"}
EXCLUDE_NAMES = {"DefaultEditorPerProjectUserSettings.ini", "FicusElastica07.png"}
EXCLUDE_SUBSTR = ("Monolith-v0.24.0-UE5.8", "DccMcpUnreal", ".git/", "__pycache__")
MAX_FILE = 2_000_000
SECRET_RX = re.compile(
    r"-----BEGIN (?:RSA |EC |OPENSSH )?PRIVATE KEY-----|\bsk-[A-Za-z0-9_\-]{20,}|"
    r"\bghp_[A-Za-z0-9]{30,}|\bgithub_pat_[A-Za-z0-9_]{30,}|\bAKIA[0-9A-Z]{16}|"
    r"(?i:\b(api[_-]?key|secret[_-]?key|access[_-]?token|password)\b\s*[:=]\s*[\"'][^\"'\s]{12,}[\"'])")


def sha(b):
    return hashlib.sha256(b).hexdigest()


def ok_file(rel, size):
    p = Path(rel)
    norm = rel.replace("\\", "/")
    if p.name in EXCLUDE_NAMES or any(s in norm for s in EXCLUDE_SUBSTR):
        return False
    if p.name in {"CMakeLists.txt", "SHA256SUMS", "LICENSE", "Makefile"}:
        return size <= MAX_FILE
    ext = p.suffix.lower()
    if ext in FORBIDDEN:
        return False
    if ext == ".json" and "/Data/Reference/" in "/" + norm:
        return size <= 5_000_000
    if ext == ".log":
        return size <= 1_000_000 and (norm.startswith("TL-DS/") or any(
            s in "/" + norm for s in ("/evidence/", "/raw/", "/results/", "/Evidence/")))
    if ext == ".html" and size > 500_000:
        return False
    if size > MAX_FILE:
        return False
    return ext in ALLOWED or p.name in {".gitattributes", ".gitignore", ".editorconfig",
                                       "CMakeLists.txt", "SHA256SUMS", "LICENSE", "Makefile"}


def git_archive(repo, paths):
    out = {}
    for src in paths:
        p = subprocess.run(["git", "-C", str(repo), "-c", "core.autocrlf=false", "-c", "core.eol=lf",
                            "archive", "--format=tar", "HEAD", "--", src], capture_output=True)
        if p.returncode != 0:
            continue
        with tarfile.open(fileobj=io.BytesIO(p.stdout)) as tf:
            for m in tf.getmembers():
                if not m.isfile():
                    continue
                rel = m.name
                if rel.startswith(src + "/"):
                    rel = rel[len(src) + 1:]
                elif rel == src:
                    rel = Path(src).name
                out[rel] = tf.extractfile(m).read()
    return out


def write_mapped(planned, mirror_prefix, src_map, source_repo, source_ref, source_path_prefix,
                 prov_rows, skip_stats):
    # src_map: rel -> bytes for a source root
    for rel, data in src_map.items():
        mrel = f"{mirror_prefix}/{rel}" if mirror_prefix else rel
        norm = mrel.replace("\\", "/")
        if not ok_file(norm, len(data)):
            skip_stats["filtered"] += 1
            continue
        text = data.decode("utf-8", errors="replace")
        if SECRET_RX.search(text):
            skip_stats["secret"] += 1
            continue
        dest = ROOT / mrel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
        planned[mrel] = data
        prov_rows[mrel] = {
            "mirror_path": mrel, "source_repo": source_repo, "source_ref": source_ref,
            "source_path": f"{source_path_prefix}/{rel}" if source_path_prefix else rel,
            "sha256": sha(data), "bytes": len(data),
        }


def remove_old_tree(mirror_prefix, planned):
    base = ROOT / mirror_prefix
    if not base.exists():
        return
    prefix = mirror_prefix.rstrip("/") + "/"
    for p in sorted(base.rglob("*"), reverse=True):
        if p.is_file() or p.is_symlink():
            rel = p.relative_to(ROOT).as_posix()
            if rel not in planned:
                p.unlink()
        elif p.is_dir():
            try:
                p.rmdir()
            except OSError:
                pass
    if base.exists() and not any(base.iterdir()):
        base.rmdir()


def main():
    planned = {}
    prov_rows = {}
    skip = Counter()
    # ---- game sources from DeepSeek worktree HEAD ----
    mappings = [
        ("Game/Source", "project/Source", "project/Source"),
        ("Game/Config", "project/Config", "project/Config"),
        ("Game/Game.uproject", "project/Config", "project/Config"),
        ("Game/docs/specs", "project/Contracts/specs", "project/Contracts/specs"),
        ("Game/Source/Game/R3Contracts", "project/Contracts/R3Contracts", "project/Contracts/R3Contracts"),
        ("Game/docs", "project/Documentation", "project/Documentation"),
        ("AGENTS.md", "project/BuildMetadata", "project/BuildMetadata"),
        (".gitattributes", "project/BuildMetadata", "project/BuildMetadata"),
        (".gitignore", "project/BuildMetadata", "project/BuildMetadata"),
        ("tools", "tools/ue-reference", "tools/ue-reference"),
        ("tools/central", "tests/standalone/central-harness", "tests/standalone/central-harness"),
    ]
    # replace synced dirs first (tracked planned files only within each)
    sync_roots = ["project/Source", "project/Config", "project/Contracts", "project/Documentation",
                  "project/BuildMetadata", "tools/ue-reference", "tests/standalone/central-harness"]
    # Remove old contents by collecting source maps and then deleting outside planned.
    for src, mirror_prefix, _ in mappings:
        data = git_archive(GAME_WT, [src])
        write_mapped(planned, mirror_prefix, data, "Game-DeepSeek", SOURCE_REF,
                     src, prov_rows, skip)
        print(f"mapped {src} -> {mirror_prefix}: {len(data)} raw files")

    # ---- TL-DS integration materials (exclude nested archive REF/ORIGINAL) ----
    tl_excluded_roots = {"REF/ORIGINAL"}
    for dirpath, dirnames, filenames in os.walk(TLDS):
        dirnames[:] = [d for d in dirnames if d not in {"__pycache__", ".git"}]
        for fn in sorted(filenames):
            if fn.endswith((".pyc", ".pyo")):
                continue
            f = Path(dirpath) / fn
            rel = f.relative_to(TLDS).as_posix()
            if any(rel == x or rel.startswith(x + "/") for x in tl_excluded_roots):
                skip["tl_excluded_original"] += 1
                continue
            data = f.read_bytes()
            mrel = f"TL-DS/{rel}"
            if not ok_file(mrel, len(data)):
                skip["filtered"] += 1
                continue
            if SECRET_RX.search(data.decode("utf-8", errors="replace")):
                skip["secret"] += 1
                continue
            dest = ROOT / mrel
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(data)
            planned[mrel] = data
            prov_rows[mrel] = {
                "mirror_path": mrel, "source_repo": "TL-DS", "source_ref": "LOCAL@2027-01-01",
                "source_path": rel, "sha256": sha(data), "bytes": len(data),
            }
    print(f"mapped TL-DS: {sum(1 for k in planned if k.startswith('TL-DS/'))} files")

    # Remove stale files in replaced trees (keep existing research/tasks/tests/tools except mapped)
    for pref in sync_roots:
        remove_old_tree(pref, planned)

    # Root CANON update from current docs
    canon = GAME_WT / "Game/docs/CANON.md"
    if canon.exists():
        data = canon.read_bytes()
        (ROOT / "CANON.md").write_bytes(data)
        planned["CANON.md"] = data
        prov_rows["CANON.md"] = {"mirror_path": "CANON.md", "source_repo": "Game-DeepSeek",
            "source_ref": SOURCE_REF, "source_path": "Game/docs/CANON.md",
            "sha256": sha(data), "bytes": len(data)}

    # ---- new/updated root agent docs ----
    state_rows = []
    try:
        with (TLDS / "WORK/STATE.tsv").open(encoding="utf-8") as fh:
            state_rows = list(csv.DictReader(fh, delimiter="\t"))
    except Exception:
        state_rows = []
    with (ROOT / "INTEGRATION-STATUS.csv").open("w", encoding="utf-8", newline="") as fh:
        fields = ["stage", "kind", "id", "code", "CPU", "UE", "GPU", "path_symbol", "evidence", "next"]
        w = csv.DictWriter(fh, fieldnames=fields)
        w.writeheader()
        for r in state_rows:
            w.writerow({k: r.get(k, "") for k in fields})
    planned["INTEGRATION-STATUS.csv"] = (ROOT / "INTEGRATION-STATUS.csv").read_bytes()

    readme = f"""# Sangius Terra — TerraLab technical mirror (DeepSeek Stage 01-04 update)

Published: 2027-01-01 · branch `cloud-lab` · source worktree `Game-DeepSeek`
DeepSeek source commit: `{SOURCE_REF}` (`terralab/deepseek-integration-01`)
Previous mirror commit: `{PREVIOUS_CLOUD}` (fast-forward update, history preserved; `master` untouched)
Previous production baseline: `{PREVIOUS_PRODUCTION}`

This is a compact, self-contained technical mirror for cloud research agents (Haiku, Opus, Qwen).
It is not a runnable Unreal project: heavy Content/assets, Binaries, Intermediate, Saved,
DerivedDataCache, vendor plugins and generated executables are deliberately excluded.

## DeepSeek integration status (autonomous UE automation only)

- Stage 01: 7/7 new + 2/2 existing PASS (`WMS.Persistence.*`, `WMS.01C.*`).
- Stage 02: 9/9 PASS (`Game.WorldSim.*`, `Game.CrossSystem.Native.*`).
- Stage 03: 17/17 PASS (UCT/AM/Materials/Enthalpy/Contact).
- Stage 04: 25/25 PASS (Casting/Runes/Fields/Room/Gravity).
- `REGION`, `ALLOY`, `R04` — PARTIAL.
- `ADAPT`, `CHEM` — no separate new test yet.
- Stage 05–10 — TODO (see `TL-DS/TASKS/05.txt` … `10.txt`).
- GPU — NOT_RUN; PIE/Full episode — NOT_RUN; Codex fresh-process verification pending.

These successes cover the named autonomous tests only; they do not confirm the whole game
simulation, GPU path, packaged build or the TerraLab playable episode.

## Layout

- `TL-DS/` — Stage 01–10 task files, RULES, `WORK/HANDOFF.md`, `WORK/STATE.tsv`,
  patches `stage01..04-final.patch`, build/test logs, reference audit/evidence (no `REF/ORIGINAL`).
- `project/Source`, `project/Config`, `project/Contracts`, `project/Documentation`,
  `project/BuildMetadata` — sources/configs/contracts/docs at DeepSeek commit `{SOURCE_REF}`.
- `research/`, `tasks/`, `tests/`, `tools/`, `project/External/` — preserved previous mirror
  (DeepSeek, Qwen, Haiku, Opus, Codex research packages and harnesses).
- `INTEGRATION-STATUS.csv`, `LIMITATIONS.md`, `NEXT.md`, `PUBLICATION-REPORT.md`,
  `MANIFEST.json`, `SHA256SUMS` — publication metadata for cloud agents.

## Quick start for cloud agents

```bash
git clone --depth 1 --single-branch --branch cloud-lab https://github.com/Morpex121/Sangius-Terra.git terra-mirror
cd terra-mirror
sha256sum -c SHA256SUMS
python3 -c "import csv; print(sum(1 for _ in open('INTEGRATION-STATUS.csv')))"
```

Read `TL-DS/WORK/HANDOFF.md`, `TL-DS/WORK/STATE.tsv`, `TL-DS/TASKS/05.txt` and `LIMITATIONS.md`
before starting Stage 05–10. Do not run the full Unreal Engine build from this mirror.

## Navigation

- [Status CSV](INTEGRATION-STATUS.csv) · [Limitations](LIMITATIONS.md) · [Next](NEXT.md)
- [System map](SYSTEM-MAP.md) · [Canon](CANON.md) · [Publication report](PUBLICATION-REPORT.md)
- [DeepSeek handoff](TL-DS/WORK/HANDOFF.md) · [DeepSeek state](TL-DS/WORK/STATE.tsv)
- [Manifests](manifests/MANIFEST.json) · [Provenance](manifests/PROVENANCE.csv)
"""
    (ROOT / "README.md").write_text(readme, encoding="utf-8")
    planned["README.md"] = (ROOT / "README.md").read_bytes()

    old_next = (ROOT / "NEXT.md").read_text(encoding="utf-8") if (ROOT / "NEXT.md").exists() else ""
    next_doc = f"""# NEXT — 2027-01-01 (DeepSeek Stage 01-04 update)

Source commit: `{SOURCE_REF}` · mirror branch: `cloud-lab` · Stage 05–10: TODO.

## Codex / owner queue (first priority)

1. Fresh-process rerun of Stage 01-04 filters in `TL-DS/WORK/HANDOFF.md` (GameEditor Development Win64).
2. Verify partial rows: `REGION` (wire contract move scheduler to `FTerraSystemLinks::TransferLot/MovePacked`),
   `ALLOY` (standalone TerraBlend gameplay probe), `R04` (decide 0006 diagnostic switch/no 0007),
   `ADAPT`/`CHEM` (add dedicated tests).
3. Execute Stage 05: TerraLab clearing episode (ignite near side, optional clearing tree cut,
   leave/save/restart/return; far side changes) with isolated slots, fresh-process restore and
   repeated input/tick checks. Then continue Stage 06–10 in order (`TL-DS/TASKS/05.txt`…`10.txt`).
4. GPU/PIE test, Win64 packaging, full episode evidence. Current evidence is autonomous
   Editor automation/CPU only; no PIE/GPU/RHI claims.

## Historical cloud-lab backlog (preserved)

{old_next}
"""
    (ROOT / "NEXT.md").write_text(next_doc, encoding="utf-8")
    planned["NEXT.md"] = (ROOT / "NEXT.md").read_bytes()

    old_map = (ROOT / "SYSTEM-MAP.md").read_text(encoding="utf-8") if (ROOT / "SYSTEM-MAP.md").exists() else ""
    sysmap = f"""# SYSTEM-MAP — DeepSeek update 2027-01-01

Source commit: `{SOURCE_REF}` (`terralab/deepseek-integration-01`, based on `679de37b` / peak `{PREVIOUS_PRODUCTION}`).
Current truthful status: see `INTEGRATION-STATUS.csv`; limitations in `LIMITATIONS.md`.

## DeepSeek Stage 01-04 additions

- Stage 01 persistence: `project/Source/Game/WMS/WmsCoherenceTests.cpp`? -> `WmsPersistenceTests.cpp`
  (`WMS.Persistence.*`), test seam in `WmsCopperRuntime.h/.cpp`.
- Stage 02 causality: `World/TerraWorldCausalityTests.cpp` (`Game.WorldSim.*`, `Game.Casting.DispatcherBoundary`),
  `WorldSimNativeEvents.*`, `R3Contracts/Remediation2Contracts.*`, `R3Contracts/CrossSystemClock.h`,
  `World/TerraSystemLinks.cpp::Ledger`.
- Stage 03 matter/energy: `AM/Convergence/uct.hpp`, `AM/Convergence/UctContractsTests.cpp`,
  `Materials/MaterialEnthalpyTests.cpp` canonical `TerraWaterCatalog` expectations.
- Stage 04 runes/casts: `Casting/CastDispatcher.cpp`, `Runes/RuneMatrix.*` (`TryApplyChain`).
- Integration materials: `TL-DS/WORK/HANDOFF.md`, `STATE.tsv`, `logs/`, patches, `TASKS/`.

## Historical system map (prior snapshot; preserve context)

{old_map}
"""
    (ROOT / "SYSTEM-MAP.md").write_text(sysmap, encoding="utf-8")
    planned["SYSTEM-MAP.md"] = (ROOT / "SYSTEM-MAP.md").read_bytes()

    limitations = f"""# LIMITATIONS — technical mirror (2027-01-01)

- This mirror is a source/evidence snapshot, not a runnable Unreal project. Content maps/assets
  (`Game/Content`, textures, models, video, audio), `Binaries`, `Intermediate`, `Saved`,
  `DerivedDataCache`, vendor plugins (`DccMcpUnreal`, `Monolith-v0.24.0-UE5.8`) are excluded.
- `TL-DS/REF/ORIGINAL` (14 MB raw nested archive) is excluded as a duplicate archive; all other
  TL-DS materials (tasks, rules, work logs, patches, audit/findings, lab sources/probes/evidence)
  are included.
- No secrets/API keys are intentionally included; `DefaultEditorPerProjectUserSettings.ini` is
  excluded. Textual evidence may contain local Windows paths already documented in prior mirror.
- Test evidence is UE Editor automation (`GameEditor Development Win64`):
  Stage 01 = 7/7 new + 2/2 existing PASS; Stage 02 = 9/9; Stage 03 = 17/17; Stage 04 = 25/25.
  `REGION`, `ALLOY`, `R04` are PARTIAL; `ADAPT`, `CHEM` have no separate new test; Stage 05–10
  are TODO. GPU, PIE, RHI visual, packaged Win64 and full player episode were NOT_RUN.
- Stage 05–10 require local Unreal Editor, game content, isolated slots and real execution by
  Codex/owner; cloud agents can read/design/produce CPU-side code and tests from this mirror but
  cannot run the UE project or GPU checks here.
- Previous mirror commits/evidence are preserved; old `manifests/*.json` statuses are historical
  baseline metadata. Use root `INTEGRATION-STATUS.csv` and `TL-DS/WORK/STATE.tsv` for current
  DeepSeek status.
- Source commit: `{SOURCE_REF}`. Mirror branch: `cloud-lab`. Previous mirror commit: `{PREVIOUS_CLOUD}`.
"""
    (ROOT / "LIMITATIONS.md").write_text(limitations, encoding="utf-8")
    planned["LIMITATIONS.md"] = (ROOT / "LIMITATIONS.md").read_bytes()

    pub_report = f"""# PUBLICATION-REPORT — TerraLab technical mirror (2027-01-01)

## Identity

- Repository: https://github.com/Morpex121/Sangius-Terra
- Branch: `cloud-lab` (fast-forward update; history preserved; `master` unchanged)
- Previous mirror commit: `{PREVIOUS_CLOUD}`
- DeepSeek source worktree: `C:\\Users\\Hasee\\Desktop\\projekt\\Game-DeepSeek`
- DeepSeek source branch: `terralab/deepseek-integration-01`
- DeepSeek source commit: `{SOURCE_REF}`
- Previous production baseline: `{PREVIOUS_PRODUCTION}`
- Mirror publication commit: recorded in owner publication receipt / branch HEAD after push
- Generated UTC: {NOW}

## Included

- Actual C++/headers, tests, scripts, configs, `.uproject` from DeepSeek source commit.
- `TL-DS/` integration materials: TASKS 01–10, RULES, HANDOFF.md, STATE.tsv, patches
  `stage01-final.patch`…`stage04-final.patch`, build/test logs, REF/AUDIT and lab sources/evidence
  (excluding `REF/ORIGINAL`).
- Preserved research packages (`research/`, `tasks/`, `tests/`, `tools/`, `project/External/`)
  from previous cloud-lab mirror (DeepSeek/Qwen/Haiku/Opus/Codex materials).
- Root agent docs: README.md, SYSTEM-MAP.md, INTEGRATION-STATUS.csv, LIMITATIONS.md, NEXT.md,
  PUBLICATION-REPORT.md, MANIFEST.json, SHA256SUMS.

## Explicit status

- Stage 01: 7/7 new + 2/2 existing PASS.
- Stage 02: 9/9 PASS (`REGION` PARTIAL; `ADAPT` no separate new test).
- Stage 03: 17/17 PASS (`ALLOY`, `R04` PARTIAL; `CHEM` no separate new test).
- Stage 04: 25/25 PASS.
- Stage 05–10: TODO.
- GPU: NOT_RUN. PIE/full episode/packaged Win64: NOT_RUN.
- Autonomous tests do not prove the whole game system; see `LIMITATIONS.md`.

## Exclusions

Binaries, Intermediate, DerivedDataCache, Saved, heavy Content/assets, vendor plugins, nested .git,
API keys/secrets, duplicate archives (`TL-DS/REF/ORIGINAL`), generated executables and
uncommitted DccMcpUnreal artifacts are excluded from the mirror only; local project untouched.

## Verification

See final owner report for remote shallow-clone check, SHA256SUMS check, file count/size and
exact published HEAD SHA. Mirror includes `SHA256SUMS` and `MANIFEST.json` at root.
"""
    (ROOT / "PUBLICATION-REPORT.md").write_text(pub_report, encoding="utf-8")
    planned["PUBLICATION-REPORT.md"] = (ROOT / "PUBLICATION-REPORT.md").read_bytes()

    # ---- provenance rebuild ----
    old_prov_path = ROOT / "manifests/PROVENANCE.csv"
    old_prov = {}
    if old_prov_path.exists():
        with old_prov_path.open(encoding="utf-8") as fh:
            for row in csv.DictReader(fh):
                old_prov[row["mirror_path"]] = row
    # Collect all files present (excluding VCS and self manifests/sums handled below)
    all_files = []
    for p in sorted(ROOT.rglob("*")):
        if not p.is_file() or any(part in {".git", "__pycache__"} for part in p.parts):
            continue
        rel = p.relative_to(ROOT).as_posix()
        if rel in {"manifests/PROVENANCE.csv", "manifests/MANIFEST.json", "manifests/SHA256SUMS",
                   "SHA256SUMS", "MANIFEST.json"}:
            continue
        all_files.append(rel)
    # provenance: keep valid old rows, add/update new
    new_prov = {}
    for rel in sorted(all_files):
        data = (ROOT / rel).read_bytes()
        if rel in prov_rows:
            row = prov_rows[rel]
        elif rel in old_prov and old_prov[rel].get("sha256") == sha(data) and int(old_prov[rel].get("bytes", -1)) == len(data):
            row = old_prov[rel]
        elif rel in old_prov:
            row = dict(old_prov[rel]); row["sha256"] = sha(data); row["bytes"] = len(data)
        else:
            row = {"mirror_path": rel, "source_repo": "cloud-lab-mirror",
                   "source_ref": "2027-01-01", "source_path": rel,
                   "sha256": sha(data), "bytes": len(data)}
        new_prov[rel] = row
    with old_prov_path.open("w", encoding="utf-8", newline="") as fh:
        w = csv.DictWriter(fh, fieldnames=["mirror_path", "source_repo", "source_ref", "source_path", "sha256", "bytes"])
        w.writeheader()
        for rel in sorted(new_prov):
            w.writerow(new_prov[rel])

    # Update manifests baseline/control/integration metadata
    bl_path = ROOT / "manifests/SOURCE-BASELINE.json"
    bl = json.loads(bl_path.read_text(encoding="utf-8")) if bl_path.exists() else {}
    bl.update({
        "generated_utc": NOW,
        "previous_cloud": PREVIOUS_CLOUD,
        "production_branch": "terralab/deepseek-integration-01",
        "production_commit": SOURCE_REF,
        "previous_production": PREVIOUS_PRODUCTION,
        "deepseek_commit": SOURCE_REF,
        "deepseek_base": "679de37b0391a9519df8b5c59a4a62fbda7cef8e",
        "mirror_branch": "cloud-lab",
        "deepseek_stage_status": {
            "stage01": "7/7 new + 2/2 existing PASS",
            "stage02": "9/9 PASS; REGION PARTIAL; ADAPT no separate new test",
            "stage03": "17/17 PASS; ALLOY/R04 PARTIAL; CHEM no separate new test",
            "stage04": "25/25 PASS",
            "stage05_10": "TODO",
            "GPU": "NOT_RUN"
        },
        "scope": "CurrentDeepSeek Stage 01-04 snapshot plus preserved previous research; see INTEGRATION-STATUS.csv and TL-DS/WORK/HANDOFF.md.",
    })
    bl_path.write_text(json.dumps(bl, ensure_ascii=False, indent=1), encoding="utf-8")
    for name in ("CONTROL.json", "INTEGRATION-STATUS.json"):
        p = ROOT / "manifests" / name
        if p.exists():
            obj = json.loads(p.read_text(encoding="utf-8"))
            obj["production_commit"] = SOURCE_REF
            obj["snapshot_note"] = "DeepSeek Stage 01-04 update; see root INTEGRATION-STATUS.csv and TL-DS/WORK/STATE.tsv for current statuses"
            p.write_text(json.dumps(obj, ensure_ascii=False, indent=1), encoding="utf-8")

    # Recompute PROVENANCE? manifests/PROVENANCE.csv itself excluded; metadata changes don't affect it.
    # ---- root MANIFEST / SHA256SUMS and manifests/SHA256SUMS / manifests/MANIFEST.json ----
    def tracked_hashes(exclude):
        rows = []
        for p in sorted(ROOT.rglob("*")):
            if not p.is_file() or any(part in {".git", "__pycache__"} for part in p.parts):
                continue
            rel = p.relative_to(ROOT).as_posix()
            if rel in exclude:
                continue
            rows.append((rel, p.read_bytes()))
        return rows

    # root MANIFEST counts all files except the four self-referential manifest/sum files
    self_files = {"SHA256SUMS", "MANIFEST.json", "manifests/SHA256SUMS", "manifests/MANIFEST.json"}
    counted = tracked_hashes(self_files)
    groups = defaultdict(lambda: {"files": 0, "bytes": 0})
    for rel, data in counted:
        g = rel.split("/")[0]
        groups[g]["files"] += 1
        groups[g]["bytes"] += len(data)
    manifest_obj = {
        "name": "Sangius Terra TerraLab technical mirror (DeepSeek Stage 01-04 update)",
        "generated_utc": NOW,
        "source_commit_deepseek": SOURCE_REF,
        "source_branch_deepseek": "terralab/deepseek-integration-01",
        "previous_production": PREVIOUS_PRODUCTION,
        "previous_cloud": PREVIOUS_CLOUD,
        "mirror_branch": "cloud-lab",
        "scope": "counts exclude self-referential manifest/sum files; see INTEGRATION-STATUS.csv, TL-DS/WORK/HANDOFF.md, LIMITATIONS.md",
        "files": len(counted),
        "bytes": sum(len(d) for _, d in counted),
        "groups": {k: groups[k] for k in sorted(groups)},
        "status": bl["deepseek_stage_status"],
        "excluded": ["Binaries", "Intermediate", "Saved", "DerivedDataCache", "Content assets",
                     "vendor plugins", "generated executables", "TL-DS/REF/ORIGINAL", "secrets"],
    }
    (ROOT / "MANIFEST.json").write_text(json.dumps(manifest_obj, ensure_ascii=False, indent=1), encoding="utf-8")
    (ROOT / "manifests/MANIFEST.json").write_text(json.dumps({**manifest_obj,
        "production_commit": SOURCE_REF,
        "tasks": 23,
        "engineering_bytes": groups.get("project", {}).get("bytes", 0),
    }, ensure_ascii=False, indent=1), encoding="utf-8")

    # manifests/SHA256SUMS covers all files except manifests/SHA256SUMS and root SHA256SUMS
    man_hash_rows = tracked_hashes({"manifests/SHA256SUMS", "SHA256SUMS"})
    (ROOT / "manifests/SHA256SUMS").write_text(
        "".join(f"{sha(d)}  {r}\n" for r, d in man_hash_rows), encoding="utf-8")
    # root SHA256SUMS covers all files except root SHA256SUMS (including manifests/SHA256SUMS)
    root_hash_rows = tracked_hashes({"SHA256SUMS"})
    (ROOT / "SHA256SUMS").write_text(
        "".join(f"{sha(d)}  {r}\n" for r, d in root_hash_rows), encoding="utf-8")

    # update report/manifest after sums? report counts accurate without self sums.
    report = {k: v for k, v in manifest_obj.items()}
    report["skipped_counts"] = dict(skip)
    (ROOT / "tools/packaging/results/deepseek-update-report.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=1), encoding="utf-8")
    # regenerate root/manifests sums one final time to include the update report
    man_hash_rows = tracked_hashes({"manifests/SHA256SUMS", "SHA256SUMS"})
    (ROOT / "manifests/SHA256SUMS").write_text(
        "".join(f"{sha(d)}  {r}\n" for r, d in man_hash_rows), encoding="utf-8")
    root_hash_rows = tracked_hashes({"SHA256SUMS"})
    (ROOT / "SHA256SUMS").write_text(
        "".join(f"{sha(d)}  {r}\n" for r, d in root_hash_rows), encoding="utf-8")
    print(f"files={manifest_obj['files']} bytes={manifest_obj['bytes']} skipped={dict(skip)}")
    print("root sums lines", len(root_hash_rows), "manifest sums lines", len(man_hash_rows))


if __name__ == "__main__":
    main()
