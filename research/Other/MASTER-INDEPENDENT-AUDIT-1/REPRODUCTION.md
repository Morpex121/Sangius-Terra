# REPRODUCTION — MASTER-INDEPENDENT-AUDIT-1

All commands run on Windows with Python 3.14.7. Checked worktrees are read-only.
Replays use disposable copies extracted with `git archive` from exact commits
under `C:\Users\Hasee\AppData\Local\Temp\opencode\audit-replay-exact`.

## Commands (from this audit package directory)

```powershell
python -B scripts/verify_lock.py
python -B scripts/replay_compare.py
python -B scripts/independent_checks.py
python -B scripts/audit_mutations_e17_e24.py
python -B scripts/build_artifacts.py
python -B scripts/verify_manifest.py
```

## What was reproduced

1. **Lock/manifests** (`raw/lock/lock_manifest_verification.json`)
   - 19 locked nodes: 16 original candidates + coupling-1 + remediation +
     coupling-2. Heads match; worktrees clean.
   - 16/16 candidate manifests verified under each manifest's declared policy
     (raw or canonical-LF bytes, raw SHA256, git blob SHA1, sizes).
   - Remediation manifest 44 files and successor manifest 70 files verified
     before replay: LF-only, no fallback, self-excluded, no bad paths/symlinks.
   - Remediation/successor commit diffs contain only `Game/docs/...` additions;
     no production/config/assets changed.

2. **Disposable exact-commit replay** (`raw/replay/replay_compare.json`)
   - `git archive` of `7016de18` and `7ad3a5fe` extracted to temp.
   - Remediation replay: exit 0, OVERALL PASS 0.82 s. Compare to committed raw:
     22 raw files byte-identical, 3 timing-only diffs (`elapsed_s` in
     `raw/before/sms_pd_high04_07.json`, `raw/after/sms_pd_high04_07.json`,
     `raw/run_summary.json`).
   - Successor replay: `run_all.py` exit 0, PASS 24/24, 0.064 s;
     `run_mutations.py` exit 0, 16/16 killed. Compare: 25 raw files
     byte-identical, 1 timing-only diff (`raw/all_results.json`: `elapsed_s`,
     `python`).
   - Excluded nondeterministic fields: wall-clock `elapsed_s` (and Python version
     metadata in `all_results.json`). Numeric state fields compare exactly.
   - `verify_manifest.py` after replay exits 1 because timing-bearing raw files
     changed; originals were not restored or edited to hide this.

3. **Independent P0 checks** (`raw/independent_checks.json`)
   - R01: original E3 parameters vs remediation SPEC; exact closed form; circular
     ledger; mutation argument ignored (`normal == mutated` True).
   - R02: all 3 raw PD rows own verdict FAIL; independent energy closure from raw;
     independent initial KE/p; HIGH05/06/07 source inspection and absence from raw.
   - R03: RD3 raw baseline extraction; controlled kernel variants show Shepard
     no-op; independent reduced-mass 16.8 J; tautological error-path checks.
   - R04: CSV line 3400 values/SHA; TerraWaterCatalog lines; MaterialProfile.h
     lines 174-188, 278-294; MaterialProfile.cpp has 289 lines and no 334000;
     production consumer counts; independent stoichiometry and MNA/RC checks.
   - R05: original S06 raw; independent direct sum on remediation cloud and three
     audit adversarial clouds; percentile index audit; mutation/aggregator audit.
   - R06: six native dirs static token scan; bStaminaResourcePresent=false lines;
     Reaper comment only; unordered containers 0; no production adapter callsites.

4. **E17–E24 audit-only mutations** (`raw/e17_e24_mutations.json`)
   - Audit-only copies of the original assertion logic with real state/side
     effects and independent oracles; original package untouched.
   - Results: E17 partial write KILLED; E18 duplicate side effect SURVIVED;
     E19 dual ownership SURVIVED; E20 save drops pending SURVIVED; E21 energy
     twice in state SURVIVED; E22 clock/portal mismatch SURVIVED; E23 momentum/L
     lost SURVIVED; E24 identity corruption with same counts SURVIVED.
     Negative controls for stale rejection, mass leak, epoch corruption, ledger
     duplicate heat, portal double accept, mass loss, backlog drop, deferred
     duplicate were KILLED. 7 SURVIVED total.

## Not run / limitations

- No UE, UBT, C++, UHT, cook, RHI, GPU, PIE, or runtime execution.
- No general re-derivation of every E01–E16 criterion formula; E01–E16 were
  replayed and their 16 old mutations reproduced from raw. Their physical scope
  remains CPU reference only (E05/E06 hydro and E16 UE gameplay NOT_RUN).
- WMS copper-only, SAR/SPF schema mismatch, ARS/GPU lease and water profile
  save migration were not independently executed; recorded as OPEN/owner decision
  consistent with locked packages.
- License review is package-level (licenses/notices present, no wholesale copied
  third-party code identified in remediation Python stdlib harness); not a legal
  opinion.
