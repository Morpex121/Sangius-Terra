# DEEPSEEK_AUDIT_BRIEF — MASTER-REMEDIATION-1

Compact evidence index for independent audit:
- Lock: `INPUT_LOCK.json`, `raw/evidence_provenance.json`.
- Criteria: `SPEC.json`, `SPEC.md`.
- Before/after defect table: `REMEDIATION_MATRIX.json`, `ROOT_CAUSE.md`.
- Raw: `raw/before/*.json`, `raw/after/*.json`, `raw/oracle/*.json`,
  `raw/mutations/*.json`, `raw/run_summary.json`.
- Open failures: `OPEN_BLOCKERS.json`, `ACCEPTANCE_MATRIX.json`, `PORT_MATRIX.json`.
- Replay: `python -B scripts/run_remediation.py`; manifest:
  `python -B scripts/verify_manifest.py`.
Disputed points deliberately left open: Water S1/S5-mixed, C8, WATER_PROFILE_OPEN,
S06 original FAIL, nonconvex/volume topology, HIGH04 native, native build/UE/GPU.
Verdicts are separated: CPU_REFERENCE PASS only for scoped harness; NATIVE_SOURCE static;
BUILD/CPP_TEST/UE/RUNTIME NOT_RUN; GPU_NOT_MEASURED; PRODUCTION_ACCEPTANCE=false.
