# TERRALAB-CRITICAL-PATH

**Audit type:** independent READ-ONLY sequencing plan (no production work executed)
**HEAD:** `d268c93d6eef6b95ab1912edb1f7b2675d7947a2`
**Date:** 2026-12-15
**Question answered:** in what order should the project close the gap between "TerraLab exists and has deep systemic magic in code/fixtures" and "a person can launch TerraLab, interact without technical commands, and enjoy the developed systemic magic"?

This path is ordered by **player-visible blocking power vs cost/risk**, and every stage names the owning gates/tests and stop conditions. It deliberately does not duplicate Qwen physics research or Codex production work; it points at the existing gates instead of starting new research threads.

---

## Stage overview

| Stage | Theme | Goal | Exit proof |
|---|---|---|---|
| **A. Truth & entry / core world integrity** | Make the product reachable and physically coherent | Player can launch TerraLab without dev commands; spawn/walk works; lake bed supports non-pawn bodies during normal play | Entry scenario A pass; `LAKE-CONTACT-1` runtime pass; no bodies below bed in RHI PIE; performance baseline |
| **B. First-contact playability & magic UX** | Make the magic discoverable and honest | New player can cast all core verbs (including Claw/Gebo) and understand feedback/failures/progression; preview matches result | Scenarios C/D/E/H pass with first-time tester; UX gaps closed |
| **C. Systemic depth acceptance & hardening** | Make the developed systems demonstrate cleanly under load and persist | Claw SLICE cut, thermal/fracture visuals, lake freeze, gravity/cosmic fields, combos, persistence, final 30 fps acceptance | Scenarios F/G (freeze)/I/J pass; all perf scenes within p95 ≤33.3 ms; acceptance run filled |

Stages are sequential where they share the same terrain/collision and UX surfaces; some Stage B UX items can proceed in parallel with Stage A **only** on disjoint files. Stage C depends on both A and B evidence.

---

## Stage A — Truth, entry, and world integrity (must be first)

### A0. Immediate evidence hygiene (small, zero-risk)
Before any code change or new build, fix the ledger's truthfulness:
- Do not change any gate status; instead, record in `LAKE-CONTACT-PROPOSED-GATE.md` style evidence which logs currently exist and which historical log paths (e.g. `C:/Temp/ue-runs/grove-115718.log`) are missing; future gate entries must cite only existing paths.
- Confirm the audit baseline: HEAD moved from `24ac777e` to `d268c93d...`; Codex/Qwen work in the working tree is not yours; use `tools/ue/snapshot.ps1` before builds per `AGENTS.md`.

### A1. Deterministic diagnosis of lake contact (`LAKE-CONTACT-1`, owner: Terrain/Water mix; currently deferred)
Use `LAKE-CONTACT-PROPOSED-GATE.md` as the working spec. Do **diagnose before rewrite**:
1. Instrument (Probe P1): per-focus-update queue depth, per-lake-chunk ring + collision flag + cooked collision presence, bed sweep hit/no-hit, bodies below bed. Run in RHI PIE on the reference laptop with a scripted approach from spawn to lake and a cube batch drop.
2. Decide between hypotheses from evidence:
   - collision-flag-before-cooked-mesh / delayed queue (expected main cause of `SIMLOAD-RHI` cube fall-through);
   - long-frame tunneling on thin complex-as-simple collision (`TERRA-VIS-2` note);
   - `ApplyZoneSections` clear/recreate gap (probably minor, prove or clear);
   - outside-Near policy for bodies thrown into lake from afar.
3. Confirm the decisive hypothesis with Probe P1 output before any production change.

**Candidate fix shape (after diagnosis only):** see `LAKE-CONTACT-PROPOSED-GATE.md` §3 options:
- collision-safe ring handoff in `StTerrainWorld.cpp` (`EnqueueFocusRebuilds`/`DrainFocusQueue`/`RebuildChunkAt`): never enable collision on an unbuilt Near chunk, never strip old collision before replacement; priority for lake footprint and awake-body chunks; maintain `≤40` collision chunks / `≤45000` verts budgets or get explicit owner budget decision;
- evaluate in-place/double-buffered `ApplyZoneSections` recreate;
- outside-Near active-body promotion policy or explicit bounded policy (no invisible plane);
- separate CCD/substep gate only if long-frame tunneling is independently proven.
4. Add the proposed deterministic tests (`LakeBedSettlesBody`, `LakeBedSupportsBodyDuringFocusApproach`, `FocusRingHandoffNoCollisionGap`, `LakeBedSurvivesLongFrame`) in the owning Terrain test file, following project test conventions (`LoadObject`, `++GFrameCounter` before `World->Tick`, `ATestRoomPlayerCharacter` not abstract `APlayerCharacter`, etc.).
5. Pass criteria: 0 bodies below −700 cm in RHI PIE cube batch; bed rest at `-600 ± tolerance`; `RescueCount==0`; sweep continuous after pawn in Near; budgets/hash green. Move `LAKE-CONTACT-1` and any linked gate (`TERRA-GROVE-LAKE` fall-through, `SIMLOAD-RHI` lake contact) only with fresh evidence.

**Stop condition:** two attempts of same check fail ⇒ record both and stop session (ANTI-LOOP).

### A2. Performance baseline after A1 (separate evidence, could run alongside A1 instrumentation)
- Run `TERRALAB-ACCEPTANCE.md` §2 scenes S1–S4 on the reference machine (GI/reflection off, throttle off, real wall clock). Establish current p95 walk/lake and hitch sources.
- `PERF-HITCH` already refuted PMC collision cook as the 125 ms hitch cause (nullrhi avg 0.614 ms/max 0.937 ms per chunk); keep 125 ms hitch investigation separate from lake collision and measure after ISM fix (`PERF-ISM`).
- Do not claim combined 30 fps from old `RENDER-BUDGET` (pre-fix walk/lake evidence) alone; record a new table with HEAD and settings.

### A3. Player-facing entry (owner: GameMode/UI or Project Config; decision needed)
Currently **no** way for a non-technical player to reach TerraLab without opening the map in editor. Decision needed from owner:
- **Option 1 (minimal shipping path):** change `GameDefaultMap`/game mode to `L_TerraLab` (or a tiny menu map that loads it) for the player build; keep editor default separate if needed.
- **Option 2:** add a simple main menu / "Enter TerraLab" front-end that loads `L_TerraLab` and shows controls (can double as onboarding, see B1).
- Acceptance: Scenario A passes from a cold launch with zero console commands; startup time recorded; if standalone `.exe` packaging exists, verify it. No need for a deep front-end before Stage B; minimal entry is enough to unblock real player tests.

**Why Stage A is first:** everything in Stage B/C is judged by a player who must first launch and trust the ground/world. The lake contact gap also directly poisons the magic showcase (cut pieces/well debris vanish through the bed). Entry and lake are the only S0 blockers in `TERRALAB-PLAYABILITY-MATRIX.md`.

---

## Stage B — First-contact playability & magic UX (parallelizable pieces, disjoint files)

### B1. Onboarding/help text for controls and Chain Builder
- Add discoverable in-game help (first-spawn panel or toggle key) explaining: move/look/jump/sprint/dash/grapple (`WASD/mouse/Space/Shift/V or double-Shift/C`), `1–5` add socket rune, `Q` cast, `Tab` chain builder, `Backspace` clear, socket picker semantics, `Apply` semantics, working of the 500 cm area thermal effect, quick-cast using first 3 sockets at base resonance.
- Acceptance: Scenario C first-time tester succeeds unaided and can explain the HUD.

### B2. Make Claw and Gebo reachable from second minute
The default socket order `{Fehu, Isa, Raidho, Claw, Gebo}` combined with base quick-cast using only first `GetMaxChainLength()`=3 sockets hides two core verbs. Options (owner/design decision):
- **Option a:** reorder default sockets so the first 3 include a cut rune (`Claw`), e.g. `{Fehu, Isa, Claw, Raidho, Gebo}` or explain/teach socket swap; or
- **Option b (contract change):** make quick-cast cycle/use all sockets the player has (or a separate key for full-socket cast) while keeping chain-length cast limit for accepted runes — needs design owner sign-off because it changes `CastAtCursor` contract and `Resonance->GetMaxChainLength` semantics; or
- **Option c (UX-led):** require no code change to quick-cast but make socket swap and chain-building a first-minute taught step; verify by Scenario C.
Pick the least risky: reordering default sockets is cheap, but check default chain effects and tests that pin `{Fehu,Isa,Raidho,Claw,Gebo}` order. Do not silently change quick-cast logic without updating the gate's contract tests.

### B3. Honest cast feedback and menu semantics
- Add visible UI feedback (short toast/text in HUD/Chain Builder) for: no hit (`RUNECAST-ABORT nohit`), chain exceeds limits (`exceeds limits`), invalid chain, no-effect cast on valid target (distinguish from success), save failure blocking grove.
- Fix the `ChainBuilderWidget` semantics:
  - `Apply` disabled with empty chain while Q casts quick-cast sockets — either label/enable it to match player expectation or clarify in UI; make failed Apply keep menu open **with reason text**, not silence;
  - socket picker mutation is immediate: add clear label ("Editing Socket N: <rune>") or explicit Apply; at minimum show which socket is selected clearly;
  - make clear that `Clear` clears pending chain, not sockets;
- Address Fehu/Isa pre-pass VFX firing before admission: either admit partial VFX as intended and explain, or move VFX after `bCast` so VFX always means success; choose one contract and document it (this is a behaviour change — likely in `RuneCasterComponent.cpp` owned by Runes/CS zone, verify with existing tests `P1*`, `CastSpeedTests`, etc. — do not touch `RuneMatrix.cpp` pairs/triples or `RuneFieldChaos` per LOG-40).
- Hide/protect debug-only HUD affordances (`Spawn Dummy`) from normal player view or gate behind a dev flag (owner decision; useful for tests).
- HUD polish: `Speed: None` with empty chain could show the quick-cast speed that Q will use; show next resonance threshold/unlock; target readout refresh cadence stable.

### B4. Resonance/economy contract alignment with design owner
- `ResonanceComponent.h` stale comments vs current non-depleting `.cpp`; `ZeroChannel()` no-op, no burn/overload implemented, `MakeLimits` thresholds 100/200/400. Confirm with owner whether current "progression never depletes, Void only" is final; if yes update stale comments/canon docs (not this audit) and present thresholds in HUD; if not, scope a separate gate (do not mix with playability polish). The audit found no player fail from depletion; the only real friction is the ~30 accepted 3-rune casts to unlock all 5 quick-cast sockets — measure in Scenario E and decide pacing.

### B5. Visual acceptance of thermal/fracture basics at grove
- Run Scenarios D/E/H in RHI PIE on reference machine with screenshots and camera proof. Close any visual gap found (e.g., not-rendered fragments under RHI, missing shock readability) in the owning Materials/Runes slice gate. `PIE-CLAW-DIAG` warning: never trust `-nullrhi` flags.

**Stage B exit:** Scenarios C, D, E, H pass with a first-time tester or documented owner exceptions; no silent failure path for normal player actions.

---

## Stage C — Systemic depth acceptance & hardening

### C1. Claw SLICE cut live acceptance and stall/mass fix (gate `TERRA-GROVE-LAKE`, `CLAW-LINEAGE`)
- Re-run Scenario F at HEAD in RHI PIE: measure single-cut stall, spawn-vs-router mass ledger, piece settle, visibility, lake-adjacent cut after A1.
- Historical blockers to close: 20.844 s stall on tree cut, mass mismatch (1408.768 vs 1287.477 kg), pieces `Actor_8/9` below −1657 cm in 2 s (the fall-through part should be resolved by A1 if causal; re-measure), `PIE-CLAW-DIAG` invisibility of runtime GC fragments (ensure SLICE path pieces render; GC remains for shatter per canon).
- Acceptance: no cut-frame hitch >1 s on reference laptop; mass ledger within recorded tolerance; visible pieces settling; zero fall-through; paste exact evidence into gate.
- Owner zone: Slice/Rune world owners; do not mass-refactor Runes.

### C2. Lake freeze/thaw production path (gate `AM-03B`, `SPH-PRESSURE-FORM-1` pending acceptance, `TERRA-GROVE-LAKE`)
- Resolve the energy anomaly seen historically (charged 434988 J vs injection −30067199574016 J; entire lake freezing from one cast).
- Verify normal player Isa cast reaches the lake volume/patch path through `ApplyWorldThermalEffects` / direct-hit thermal path; verify local bounded freeze region, `BlockAll` ice support, thaw restore, ledger closure, performance.
- Acceptance: Scenario G freeze part passes; no astronomical energy logs; reproducible local freeze; no SPH solver edits used as shortcut.
- Note: `AM-03B` was already blocked with MovingFreeze history/diagnostic opt-in; coordinate with Qwen/owner research rather than redoing physics research in this path.

### C3. Cosmic/gravity fields, combos, and stress visuals
- Verify Scenarios H/I with VFX and physics on dynamic bodies; check `SpawnWell` static target effect expectations; run S7 well + debris perf within budget.
- Fix rendering/visibility gaps if any; capture camera-verified screenshots.

### C4. Persistence acceptance for all claimed targets
- Only Copper `AM-02` is accepted today. Extend acceptance to tree/rock thermal/cut persistence per actual design contract; verify save failure UI (B3) and reload performance (S8).
- Acceptance: Scenario J passes for each claimed persistent target; save errors no longer silently blank the grove (or produce visible message).

### C5. Final combined performance acceptance & gate closeout
- Run full `TERRALAB-ACCEPTANCE.md` §2 S1–S8 and the 30–60 min script on the final commit in RHI PIE/standalone, reference laptop, GI/reflection off, throttle off.
- Close gates only with actual evidence: `LAKE-CONTACT-1` (after A1), `W3b`/`SIMLOAD-RHI`/`TERRA-VIS-2`/`TERRA-GROVE-LAKE`/`PERF-HITCH` as appropriate, `AM-03B`, and owner visual acceptances (`GROVE-UNDERGROWTH`, `TREE-VIS` etc. as applicable).
- Produce one release-readiness summary mapping matrix capabilities 1–20 to pass/blocked with evidence links.

---

## Dependency graph (text)

```
A0 evidence hygiene ──► A1 lake contact diagnosis+fix ──► A2 perf baseline ──► C1 cut live (lake-adjacent)
   │                          │                                               │
   │                          └──────────────► G lake acceptance ────────────► C2 freeze
   ▼
A3 player entry ──► B1 onboarding ──► B2 Claw/Gebo reachability ──► B3 feedback/menu ──► C3 fields/combos ──► C5 final perf
                          │                      │
                          └────► B4 economy contract ──► B5 thermal visuals ──► C4 persistence
```

A1 and A3 are parallelizable (different owners/files) and together form the S0 gate. B2 contract decisions must go to design owner before code.

## What is explicitly NOT on the critical path

- SPH solver research/tuning (`SPH-PRESSURE-FORM-1` etc.) — separate physics work, not needed for bed contact because bed collision belongs to terrain, not SPH.
- Whole-repo cleanup/refactors, new biomes/front-end art, replication/network, Niagara particle feed beyond existing VFX assets — after playable loop.
- Making liquid water solid or adding a fake lake-bottom plane — rejected non-solutions.
- Making all terrain collision everywhere — budget says Near-only is intentional; fix the handoff and define an honest policy for bodies outside Near rather than removing the LOD budget.

## Definition of done for the player question

A person who has never seen the repository launches the game from a desktop build/launcher (no console, no editor), appears on the spawn terrace with visible HUD/help, learns to move and cast within minutes, uses Fehu/Isa/Rhaidho/Claw/Gebo/TheOne/Cosmos via clear UI, sees honest success/failure feedback, cuts/shatters/heats/freezes targets and watches pieces settle (including into the lake bed), casts wells that visibly move debris, persists changes across a fresh session, and the game sustains p95 ≤ 33.3 ms on the reference laptop — with each claim backed by RHI evidence paths in the gate ledger.
