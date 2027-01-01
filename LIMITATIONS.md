# LIMITATIONS — technical mirror (2027-01-01)

- This mirror is a source/evidence snapshot, not a runnable Unreal project. Content maps/assets
  (`Game/Content`, textures, models, video, audio), `Binaries`, `Intermediate`, `Saved`,
  `DerivedDataCache`, vendor plugins (`DccMcpUnreal`, `Monolith-v0.24.0-UE5.8`) are excluded.
- `TL-DS/REF/ORIGINAL` (14 MB raw nested archive) is excluded as a duplicate archive; all other
  TL-DS materials (tasks, rules, work logs, patches, audit/findings, lab sources/probes/evidence)
  are included.
- No secrets/API keys are intentionally included; `DefaultEditorPerProjectUserSettings.ini` is
  excluded. Textual evidence may contain local Windows paths already documented in prior mirror.
- Test evidence is UE Editor automation (`GameEditor Development Win64`):
  Stage 01 = 7/7 new + 2/2 existing PASS; Stage 02 = 9/9; Stage 03 = 17/17; Stage 04 = 25/25.
  `REGION`, `ALLOY`, `R04` are PARTIAL; `ADAPT`, `CHEM` have no separate new test; Stage 05–10
  are TODO. GPU, PIE, RHI visual, packaged Win64 and full player episode were NOT_RUN.
- Stage 05–10 require local Unreal Editor, game content, isolated slots and real execution by
  Codex/owner; cloud agents can read/design/produce CPU-side code and tests from this mirror but
  cannot run the UE project or GPU checks here.
- Previous mirror commits/evidence are preserved; old `manifests/*.json` statuses are historical
  baseline metadata. Use root `INTEGRATION-STATUS.csv` and `TL-DS/WORK/STATE.tsv` for current
  DeepSeek status.
- Source commit: `7686d82fb19262e3f4fbbc24ca475987e31cfcb2`. Mirror branch: `cloud-lab`. Previous mirror commit: `f132c645b7267795a6d0b3a5455479fab439d946`.
