# AM-SPH-PHYSICAL-CANDIDATE-1 — Preflight

Date: 2026-12-18. Owner decision received: accept AM-SPH-INTEGRATION-PREFLIGHT-1 as diagnostic
package (`BLOCKED_WITH_REPRODUCER`) and authorize this bounded candidate gate. This is **not**
production acceptance; production SPH stepping remains **OFF**; no merge/push.

## Worktree / branch / ancestry

- Isolated worktree created from current main HEAD after preflight:
  `C:/Users/Hasee/Desktop/projekt/Game-AM-SPH-CANDIDATE`
- Branch: `terralab/am-sph-physical-candidate-1`
- Base commit: `edf378e7f6949f5e3a51b5ea863ffaf34461367d` (main `master`; preflight package
  `AM-SPH-INTEGRATION-PREFLIGHT-1` archived here).
- Base main worktree observed unchanged (`edf378e7`, foreign dirty files untouched). No existing
  worktree path or branch conflict (`Game-AM-SPH-CANDIDATE` did not exist, branch list empty for
  `terralab/am-sph*`). No merge/push/checkout of historical SHAs.
- Ownership: all new files in this gate go under `Game/docs/AM-SPH-PHYSICAL-CANDIDATE-1/` in this
  worktree; production `Game/Source/Game` files are not modified in this gate unless separately
  verified (UE build slot unavailable -> standalone C++17 candidate + native lightweight tests).

## Environment / lease

- Foreign heavy processes observed at preflight: `MSBuild.exe` instances only (no active
  `cl.exe`/`dotnet.exe`/UnrealEditor/LiveCodingConsole at sample); shared machine remains shared ->
  **no UE/UBT/RHI/Monolith slot granted: LEASE_BLOCKED** for heavy runs. Lightweight standalone
  C++17 native compile + Python reference checks are allowed (no UE build mutex, no editor).
- Tools: Python 3.14.7 + NumPy 2.5.2; MSVC 14.50 / 14.51 available via VS 18 Community
  `vcvars64.bat` for a tiny standalone native test binary (outputs in temp; no repo binaries).
- No modification of foreign worktrees (`SangiusPhysicsFramework`, `SangiusAdaptiveRuntime`,
  `Game-WMS-01C-R2`, `Game-ARS-02`, `Game-WGS`); only read-only `git show HEAD:`/status.

## External pins observed at start of this gate (read-only)

| System | Observed HEAD / pin | Notes |
|---|---|---|
| SPF | `d737d47a310926d629fcc4bb116c65addcd1e052` (dirty 104 paths foreign) | committed blobs only; SPH reference commits `9d61d19`, `09c25ba`, `b5b0c35`; uniform policy blob `774ea384...`, mixed-resolution blob `e3412e69...` |
| SPF-SAR contract | tag `spf-sar-contract-v2.1` -> `433341086bc3736dafd903958c085bda9c60a774` | current contract v2.1 schema committed in SPF; unchanged pin |
| SAR | `20b3162ca1ce0ee64bca16523cc376f42d8fab24` (`main`, clean) | contract-only; actuator NONE; `SAR_SCHEMA_MATCH=false` |
| WMS | worktree observed `d46865db81fd4430a82ced03110fbd3233087123` | external head moved since preflight (`905aec26` -> `d46865db`); read-only |
| ARS | worktree observed `538e9766975d4d771d898a1ace9628dba06d08b1` | external head moved since preflight (`7b42032c` -> `538e9766`); read-only |
| WGS | not required; observed previously `4da50c0d` | untouched |

## Baseline evidence references

- Preflight package: `Game/docs/AM-SPH-INTEGRATION-PREFLIGHT-1/` (committed at base).
- Blockers accepted for this gate: `SPH-B1..B5`, `PROPERTY_SOURCE_SPLIT`, missing WMS/ARS/SAR
  contracts. Allowed scope: OPT-M2 (C2 uniform-patch policy), OPT-F1 (C1 force inside uniform
  patch), OPT-C1/C2 (local CFL), plus separate research of REST non-termination and merge/split
  Uc jump, and contract preparation for material catalog migration / WMS / ARS / SAR.
- Not allowed without new owner decision: full mixed-resolution SPH, EOS change, integrator change,
  tolerance weakening, artificial zeroing/damping/clamps for PASS, production stepping ON,
  foreign repository edits, merge/push.

## Predeclaration rule

`SPEC.json` / `MATH-SPEC.md` are frozen before implementation; `SPEC.sha256` pins `SPEC.json`.
Any later change to model/tolerances/criteria would require an explicit amendment recorded in
`evidence/spec-amendments.json`; no post-hoc tuning to make tests pass.
