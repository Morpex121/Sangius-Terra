# COMMANDS.md — reproduced commands and results

Working directory: `Game/docs/SMS-RD1-RD2-REMEDIATION-1/` (branch
`terralab/sms-rd1-rd2-remediation-1`, base `cd4ef79000e6faf0c218873d0d374866a318cf06`).

| Command | Exit | Output | Notes |
|---|---|---|---|
| `python tools/provenance.py` | 0 | `results/A_provenance.json` | committed raw/LF hashes; 22/69 & 27/75 raw; 69/69 & 75/75 worktree; adversarial checks |
| `python tools/reproduce_baseline.py` | 0 | `results/A_baseline_reproduction.json`, `results/logs/A_*.log` | isolated temp worktree; RD1/RD2 exit 0; deterministic diffs 0/0; timing diffs 127/83 separately |
| `python tools/run_all.py` | 0 | `results/summary.json`, `results/summary.csv`, gate JSONs, `results/logs/run_all.log` | CPU only; gate validation; wall ~155 s; exact numbers in JSON |
| `python tools/run_mutations.py` | 0 | `results/E_mutations.json`, `results/logs/E_mut_*.log` | 9/9 real-code isolated-copy mutations CAUGHT; baseline pass |
| `python tools/contracts_check.py` | 0 | `results/F_contracts.json` | read-only external/master contract checks; observed heads recorded |
| `python tools/make_closure.py` | 0 | `FINDINGS-CLOSURE.json` | 28 entries HIGH/MED/LOW/R; statuses from raw evidence |
| `python tools/gen_manifest.py` | 0 | `manifest.json` | run only after content commit; manifest committed separately; content SHA in manifest |
| `python tools/verify_manifest.py` | 0 | stdout JSON | run after manifest commit: artifacts/ancestry/worktree clean check |

Environment: Python 3.14.7, NumPy 2.5.2, SciPy 1.18.1, Matplotlib 3.11.2, psutil 7.2.2;
Windows 10 CPU-only. UE/UBT/Editor/Monolith/GPU/RHI/lease **NOT_RUN**. No merge/push; no
production/config/asset/canon edits; RD-1/RD-2/RD-3/central untouched.
