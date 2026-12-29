# SOURCE_MAP — MASTER-REMEDIATION-2

- Base/successor: `7ad3a5fe5e89b9d212842d00f323a383c7770c35` (CROSS-SYSTEM-COUPLING-NATIVE-2).
- Historical inputs read-only: remediation `7016de18...` (MASTER-REMEDIATION-1),
  predecessor `ca49a8b7...`, audit `66c54f00d8e12eae023ea9c7719d8ec8fca9283d` (MASTER-INDEPENDENT-AUDIT-1),
  Structural Reference RD1 `61db3d35...`, Structural Matter Native `6f23e8ea...`,
  Water RD2 `021b0929...` + RD3 `b51c5ea7...`, Spacetime RD1 `70bbb4de...`,
  Character Native `5d6dea12...`, Matter Native `e781300f...`, others in INPUT_LOCK.
- Own Python harness: `src/python/{common,registry,aggregator,gate_a,gate_b_structural,
  gate_c_water,gate_d_matter,gate_e_spacetime,gate_f_transactions,gate_g_native}.py`.
- Own scripts: `scripts/{run_all,finalize,run_gate_h,gen_manifest,verify_manifest,build_handoff}.py`.
- Own native source-only successor: `Game-CrossSystemCouplingNative-3` branch
  `terralab/cross-system-coupling-native-3` @ `936af04d38f6b6d16365742e57046db44d6715df`
  (`Game/docs/CROSS-SYSTEM-COUPLING-NATIVE-3/src/cpp/Remediation2Contracts.h/.cpp`,
  `Remediation2NativeTests.cpp`).
- Raw canonical evidence: `raw/deterministic/gate_A..H.json`,
  `run_meta.json`, `final_acceptance.json`; telemetry: `raw/telemetry/timings.json`.
