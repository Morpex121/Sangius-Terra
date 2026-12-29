# CHANGELOG — MASTER-REMEDIATION-1

## 2026-12-24
- Froze SPEC/criteria before remediation run (see SPEC.json).
- Recorded baseline reproductions in raw/before/ from read-only candidates at exact SHAs.
- Implemented Python reference minimal fixes and independent oracles; recorded raw/after/,
  raw/oracle/, raw/mutations/ and raw/run_summary.json.
- No old criterion weakened. Water S1/S5-mixed and S06 original FAIL are retained.
- Native candidates untouched; no UE/UBT/C++ compile/GPU/cook/merge/push.
