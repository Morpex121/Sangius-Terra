# CODEX_HANDOFF — CROSS-SYSTEM-COUPLING-NATIVE-2

Successor to `ca49a8b7` after `MASTER-REMEDIATION-1@7016de18`. It refreshes lock,
matrices/contracts and harness: E01-E16 + 16 mutations + E17-E24. No C++ compiled,
no UE/GPU/runtime, no production callsites; all adapters default OFF. Codex must
still do the build/test/UE/GPU steps and owner decisions listed in
`MASTER-REMEDIATION-1/OPEN_BLOCKERS.json` and `CODEX_HANDOFF.md`. Port order and
feature flags unchanged from coupling; rollback deletes this new package.
