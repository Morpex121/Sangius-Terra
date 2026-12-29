# SOURCE_MAP — CROSS-SYSTEM-COUPLING-NATIVE-2

- Baseline native `7abb51be6d543091abc9835c6a63f0f2b225ccae`; ancestry `edf378e7`.
- Predecessor coupling `ca49a8b7b7cafe372bc7dc6d412b109415dceff6` (historical package
  `Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-1/`, untouched).
- Remediation source `7016de18` (`Game/docs/MASTER-REMEDIATION-1/`):
  `src/python/remediation_lib.py` (run_new_scenarios, crack/PD/water/matter/EM/spacetime/native),
  `raw/before`, `raw/after`, `raw/oracle`, `raw/mutations`, `REMEDIATION_MATRIX.json`.
- Successor harness: `tests/harness/{core,systems,scenarios,successor}.py`;
  `scripts/run_all.py` emits E01-E24 raw; `scripts/run_mutations.py` 16 mutations.
- Native adapter candidates referenced by `src/cpp/CrossSystem*.h/.cpp` and mapped in
  `ADAPTER_MATRIX.json` / `PORT_MATRIX.json`; no candidate compiled here.
