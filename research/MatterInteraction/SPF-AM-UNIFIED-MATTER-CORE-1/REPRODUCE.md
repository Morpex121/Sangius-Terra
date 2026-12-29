# REPRODUCE — exact commands, exit codes, limitations

Worktree: `C:/Users/Hasee/Desktop/projekt/Game-UnifiedMatterCore` (branch `terralab/spf-am-unified-matter-core-1`, baseline `master @ edf378e7f6949f5e3a51b5ea863ffaf34461367d`). Package: `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1`.

## Requirements observed

- Windows, PowerShell. Python 3.14.7 (stdlib; `psutil 7.2.2` used only for RSS memory in Gate G bench). clang++ at `C:\Program Files\LLVM\bin\clang++.exe` (C++17).
- Pinned external read-only sources:
  - SPF repo `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` @ `f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8`; `Core/python/spf/matter_separation.py` sha256 `3e38b06ea53aa9471fc4b8a82668e85bd3786389a738f62ed5de0b544675bb30`.
  - External read-only R2/R3 observations in `C:/Users/Hasee/Desktop/projekt/Game-CentralIntegration/Game/docs/TERRALAB-R2-PHYSICS-RUNE-AUDIT-1/` and `TERRALAB-R3-PHYSICS-ACTIVATION-1/` (observed HEAD `7abb51be`; not modified, not merged).
  - Handoff docs for contract markers: `SangiusAdaptiveRuntime/SAR-STATUS.md`; worktrees `Game-AM-SPH-CANDIDATE`, `Game-ARS-02`, `Game-SMS-RD1-RD2-REMEDIATION-1`, `Game-WGS`, `Game-WMS-01C-R2` (read-only).
- No UE/UBT/Editor/RHI/GPU/Monolith runs; no production/Config/Content edits.

## Commands and expected exit codes

Run from `Game/docs/R&D/SPF-AM-UNIFIED-MATTER-CORE-1`:

```powershell
python tools\run_all.py
# runs gate_ab.py, gate_c.py, gate_d.py, gate_e.py, gate_f.py, gate_g.py, unittest
# exit 0 iff all gates PASS_SCOPED; writes evidence/*.json, evidence/summary.json, evidence/gate-c-summary.csv, evidence/gate-e-rune-cases.csv
python -m unittest discover -s tests -v    # exit 0 (5 unit tests)
python tools\gate_ab.py                    # exit 0; prints gate A/B verdicts; writes evidence/gate-ab.json
python tools\gate_c.py                     # exit 0; writes evidence/gate-c.json (Gate C PASS_SCOPED)
python tools\gate_d.py                     # exit 0; writes evidence/gate-d.json (needs SPF module path)
python tools\gate_e.py                     # exit 0; writes evidence/gate-e.json + RUNE-CAUSE-MATRIX.csv
python tools\gate_f.py                     # exit 0; writes evidence/gate-f.json
python tools\gate_g.py                     # exit 0; compiles C++ (clang++ ... -Werror), writes evidence/gate-g.json
```

Individual gate scripts exit 0 on completion regardless of verdict; read `verdict`/`criteria` in their JSON. `run_all.py` exits 1 if any gate verdict is not PASS_SCOPED. If clang++ missing, `gate_g.py` sets `G1_cpp_compiles_clean=false`, verdict FAIL and exits 0 with evidence; restore clang++ and rerun. If SPF module missing, `gate_d.py` returns BLOCKED (no guessed reconstruction).

C++ compile command (also run inside gate_g):
```powershell
& "C:\Program Files\LLVM\bin\clang++.exe" -std=c++17 -O2 -Wall -Wextra -Werror -o tools\matter_core.exe tools\matter_core.cpp tools\cpp_main.cpp
tools\matter_core.exe --parity    # JSON grid; deterministic 3x hash 11dcc6ab142e4d7c0bf1e5570363f1d92dde28daba0ea35175dc5a367a859837
tools\matter_core.exe --bench 1000 7
tools\matter_core.exe --merge-selftest
```

Manifest/verification:
```powershell
python tools\gen_manifest.py --verify   # checks committed manifest hashes (raw bytes, LF-normalized, git blob ids)
```
See `HANDOFF-COMMIT.txt` for exact content commit, manifest commit, final head and clean status.

## Raw semantics / hash definitions

- `raw_sha256`: SHA-256 of file bytes as stored on disk (CRLF preserved).
- `lf_sha256`: SHA-256 of bytes after replacing CRLF (`\r\n`) with LF (`\n`); binary files flagged `binary=true` and only raw hash is authoritative.
- `git_blob_sha1`: git blob object id `sha1("blob " + len + "\0" + raw bytes)`, cross-checked with `git hash-object`.
- Encoding: text files UTF-8; PowerShell console may mangle Cyrillic display only (source files are valid UTF-8; verify with `[IO.File]::ReadAllText(path, [Text.Encoding]::UTF8)` or Python).

## Limitations

- All PASS are research/reference offline scope only; no UE acceptance, no production readiness, no contract ratification, REVIEW_PENDING.
- R2/R3 numbers are external read-only observations from Codex worktree; baseline does not include them.
- No GPU/FPS measurements; no extrapolation of GPU FPS from CPU timings.
- Pressure/pV/EOS not modeled; chemical mixing/reaction and universal bond strength not claimed; SMS solver not selected; WMS water provider not ratified.
- Mutation tests deliberately inject faults via explicit `fault=` parameters only on the prototype path (default None real path); they are not production code.
