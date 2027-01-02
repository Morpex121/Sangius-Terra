# TERRALAB-CONVERGENCE-IMPLEMENTATION-2
Снимок 2027-01-02T13:27:49+05:00; база 0c4a83f4f4d2c227c5c6eacb695287c810329f9a.

**12 проверенных архивов, 12/12 заданий с артефактами.** 3/3 новых cumulative patch применимы статически, 13 путей, 0 прямых пересечений.

- **A**: IMP2-04A, PASS, commit 1a7e519d9c0775d61d80e794669e6970c6f46348, GitHub NOT_PUBLISHED_REF_ABSENT.
- **B**: IMP2-04B, PASS, commit 17336c50bffaf7be4c6281a0febb0f84bfa1dfaa, GitHub NOT_PUBLISHED_REF_ABSENT.
- **C**: IMP2-04C, PASS, commit 90ca8b95a7724813835c436000a534d5fa701a8c, GitHub NOT_PUBLISHED_REF_ABSENT.

Статусы:
- IMP2-01A: AUTONOMOUS_PASS_PARTIAL — Recovered exact sender SHA, 21 hashes and cumulative apply --check PASS; 1M 17/17 and regressions, +20,016 KiB vs +403,572, disk 454 MiB; O(N/64) remains; old generation kept until ack.
- IMP2-01B: AUTONOMOUS_PASS_PARTIAL — Recovered exact outer SHA, 37 payload hashes, cumulative diff apply check rc0. 16/16 canon 5/5 legacy, 5/5 pre-fix, prior regressions identical. Real contract, modeled actual calls; untagged callers lack duplicate/revision guard; ledger not durable.
- IMP2-01C: AUTONOMOUS_PASS_PARTIAL — 45 payload hashes, cumul patch apply check rc0. 35/35 resident bound tests, 41/41 +5/5 regressions, default OFF, O(V) fixed arrays + O(N) age scan; true whole-memory bound/actual production retry not proven. UE/GPU NOT_RUN.
- IMP2-02A: AUTONOMOUS_PASS_PARTIAL — Recovered exact sender SHA and 27 internal hashes; original snapshot differs only REPORT.md and SHA256SUMS, actual sources/logs identical. 42/42 twice; 120k queue cap8192, 11465 durable/108535 refused, RSS delta4164 KiB, async worker not wired. Review P0 open until 04A; Windows shim only.
- IMP2-02B: AUTONOMOUS_PASS_PARTIAL — 52 hashes; cumulative apply --check rc0. 18/18 canon/mlegacy +18/18 legacy/mlegacy, five pre-fix negatives confirmed. Migration requires original baseline, not recoverable from stored EC; opt-in not default. Refused heat not applied/released/carried; magic separate. Energy/mass model only beyond actual contract, charge/impulse fields absent, no UE/Windows.
- IMP2-02C: AUTONOMOUS_PASS_PARTIAL — 46 hashes; cumulative apply --check rc0; 34/34 + prior35/35,41/41,5/5,4 repro. Payload bytes excludes allocator overhead, O(V) fixed arrays with no graph-size cap, default OFF, native SliceRouter not wired; ARS/governor/remote/visual model-only. UE/GPU NOT_RUN.
- IMP2-03A: REVIEW_COMPLETE_FINDINGS — 36 hashes, reproduced 18/18 both. 2 P0 (ledger receipt before effect, cross-restart double apply), 3 P1 (step invariance, untagged/duplicate payload, TSan race), 5 P2.
- IMP2-03B: REVIEW_COMPLETE_FINDINGS — 98 hashes, reproduced 34/34. P0 stale ResumeBits causes 32/5000 mismatch, proposed copy fix 0/5000, counters may diverge; 4 P1, 3 P2. LIMITATIONS.md absent, scope in REPORT.
- IMP2-03C: REVIEW_COMPLETE_FINDINGS — 38 hashes, 6/6 source exact claimed, 42/42 twice, 8 PASS/2 FAIL independent probes. P0 duplicate-only batch stuck retry/shutdown; 4 P1 and 6 P2. No native Windows/UE/GPU.
- IMP2-04A: AUTONOMOUS_PASS_PARTIAL — 33 hashes, P0 duplicate-only retry/shutdown fixed; 24/24 neg4 and 10/10 reviewer re-run, 42/42 20k/120k/1M. 1M submissions 28161 admitted/durable, 971839 refused, delta RSS7260 KiB (not full 1M persisted). Caller retry 2000/2000 523 retries. Rebuild still O(N), opt-in cap; Stats race partial, WMS wiring absent, Windows syntax shim only; no GitHub auth.
- IMP2-04B: AUTONOMOUS_PASS_PARTIAL — 52 hashes, 19/19 each mode, TSan zero warnings; two-phase reserve/finalize candidate addresses receipt-effect ordering only with new API; legacy one-shot still reproduces defect; durable adapter seam only, cross-restart blocked on A, untagged callers not wired. Scope overflow fail-closed, conflicting payload detected. Old 15/16 canon regression retained (C6 previous alias semantics), no UE/GPU. No GitHub auth.
- IMP2-04C: AUTONOMOUS_PASS_PARTIAL — 54 hashes, P0 stale bits corrected on owner branch: 32/5000 -> 0/5000 same seed, 200k drained all, max residents64, max deferred199873, max accepted/drain127. 34/35/41/5/11 checks reported pass. Rewalk extra repeats, O(V) graph/age, cap default OFF, native SliceRouter retry blocked. C local mirror push only, not GitHub.

UE/GPU/Chaos NOT_RUN. Открытые решения и конкретные ограничения в LIMITATIONS/REQUIRED-FIXES/OWNER-DECISIONS. Сырые доказательства в RAW-LOGS/EXPERIMENTS.
