# CROSS-SYSTEM-COUPLING-NATIVE-3 (source-only remediation-2 successor)

Branch `terralab/cross-system-coupling-native-3`, based on
`7ad3a5fe5e89b9d212842d00f323a383c7770c35` (CROSS-SYSTEM-COUPLING-NATIVE-2).
Owned files: this package only; default OFF; no production callsites; no UE/UBT/C++
compilation, no runtime activation.

Purpose: carry the confirmed Gate F transaction invariants (F-AUD-08) into an
isolated C++17 candidate for future Codex compile/test:

- atomic multi-object transfer: validate-all-before-write, reserve, rollback exact,
  injected failure after reserve, idempotency key + payload conflict, stale epoch;
- cross-owner transfer conservation mass/momentum/angular momentum/enthalpy/volume/
  species, overdraw rejection;
- canonical serialize/restore incl. pending transactions/journal;
- authoritative energy event commit (one commit per event id; payload conflict);
- portal clock test policy: crossing once, cooldown, stale epoch, topology reject,
  unsupported policy reject;
- topology split: parent removal, children creation, stable IDs, conservation,
  duplicate parent reject;
- deterministic budget deferral with backlog and continuation token.

`src/cpp/Remediation2Contracts.h/.cpp` are standard C++17 (no UE headers), source-only.
`src/cpp/Remediation2NativeTests.cpp` contains source-only contract tests with suggested
UE automation names `Game.CrossSystem.Native.Remediation2.E17..E24`.

Status: `NATIVE_SOURCE_UNVERIFIED`; `BUILD=NOT_RUN`; `CPP_TEST=NOT_RUN`;
`UE=NOT_RUN`; `RUNTIME=NOT_RUN`; `PRODUCTION_ACCEPTANCE=false`.
No claim of compilation or execution. Independent review remains required.

Lineage: F-AUD-08 / audit SHA 66c54f00d8e12eae023ea9c7719d8ec8fca9283d.
