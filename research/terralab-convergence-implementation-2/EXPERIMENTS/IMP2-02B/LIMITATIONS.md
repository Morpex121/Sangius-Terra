# LIMITATIONS — IMP2-02B

1. UE_NOT_RUN / GPU_NOT_RUN / CHAOS_NOT_RUN / WINDOWS_NOT_RUN. Standalone g++ 14.2.0 only.
2. Call sites are modelled line-for-line in drivers; the contract headers are real branch code.
3. R-05 is ANALYSIS ONLY: no automatic policy, no version migration, no save-schema change, no
   default change. `TryMigrateLegacyToCanon` is opt-in and requires the caller to supply the
   original baseline EC; the legacy stored EC is path dependent, so the baseline is NOT recoverable
   from the stored state alone. D-2 remains OPEN.
4. R-07: refused heat is not applied, not released, not carried. No debt queue introduced
   (debt ownership is C). Telemetry counters are descriptive only.
5. R-09: magical conductivity stays a separate contract with its own 0.5*Ox coefficient and its own
   (legacy default) model switch; it is NOT unified with the electrical contract. Canon magical
   model is compile-time only, default 0.
6. Untagged callers (RuneFieldSI.h:17, MaterialContactReactions.cpp:327,
   RunePhysicsWorldSubsystem.cpp:615) still have no duplicate/revision guard; wiring FTxnKey is a
   cross-owner change not performed here.
7. FAtomicLedger remains derived/bounded/in-memory, not durable; A owns the journal, C owns debt.
   No second journal was created. No A/C file was edited.
8. Charge/impulse: the material heat contract has no charge or impulse fields; no claim is made
   beyond mass/energy conservation for this contract. Coarse/fine and active/remote were checked on
   the modelled energy path only.
9. The 01B zip was recovered as a byte-identical copy `TL-IMP2-01B-RECOVERED.zip` (outer SHA
   db98d3ee8256ddad1804978818dd27567c87b7fbb051fc24b3f2963bb8e17f86); tests were not re-run.
10. Push not attempted (final stage 04 only).
