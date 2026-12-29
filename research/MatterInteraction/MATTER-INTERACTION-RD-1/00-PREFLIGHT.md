# MATTER-INTERACTION-RD-1 · Preflight

Date: 2026-12-24 (access date for all external sources below).
Task: independent offline R&D on matter interaction rules, sparse active regions, thermal transport,
atmospheric networks, phase transitions, chemical reactions and inter-system event queues.

## Baseline and ownership

- Main checkout: `C:/Users/Hasee/Desktop/projekt/Game`, branch `master`, baseline HEAD
  `edf378e7f6949f5e3a51b5ea863ffaf34461367d` ("AM-SPH-PREFLIGHT-1: archive independent review
  verdict, resolve notes, freeze handoff manifest (docs-only)").
- Main checkout dirty state observed before work (left untouched): 66 paths total = 1 tracked
  modification (`Saved/Logs/MonolithCalls.jsonl`) + 65 untracked foreign paths (`.orch/`,
  `.qwen/tmp/`, `.codex-attachments/`, `Game/Plugins/Source`, root `docs/`, `TERRALAB-*.txt`,
  `opencode.json`, etc.). No reset/checkout/stash/clean was performed in the main checkout.
- R&D worktree: `C:/Users/Hasee/Desktop/projekt/Game-MatterInteraction-RD-1`,
  branch `terralab/matter-interaction-rd-1`, created from exact baseline
  `edf378e7f6949f5e3a51b5ea863ffaf34461367d`.
- Production files, `Source`, `Config`, `Content`, `Build.cs`, `.uproject`, existing contracts and
  central integration are NOT modified. All R&D files live under
  `Game/docs/MATTER-INTERACTION-RD-1/`. No merge/push.

## Available resources (observed on host)

- CPU: Intel Core i5-10200H @ 2.40 GHz, 4 cores / 8 logical processors.
- RAM: `TotalVisibleMemorySize = 33,373,556 KiB` (~31.83 GiB); free at preflight ~20.9 GiB.
- Disk C: ~487.9 GB used, ~23.5 GB free.
- GPU: NVIDIA GeForce RTX 3060 Laptop GPU (reported 4,293,918,720 bytes adapter RAM; 6 GB class),
  Intel UHD Graphics. No GPU/UE/RHI measurement is performed in this pass.
- Python: 3.14.7 (MSC v.1944 64-bit), Windows-10-10.0.19045-SP0.
- Git: 2.55.0.windows.5.
- Offline code uses Python standard library only. UE binaries, UBT, editor, Monolith, GPU and
  leases are NOT invoked. UE evidence is historical/reference only; no fresh UE evidence is claimed.

## External read-only pins (all current at access date 2026-12-24)

| Alias | Repository / worktree | Commit / tag | Cleanliness |
|---|---|---|---|
| TPT | `The-Powder-Toy/The-Powder-Toy` | `302ef02aa7712f4da5b6621a82f8249c96b92913` (master, 2026-12-23) | reference-only remote |
| SS14 | `space-wizards/space-station-14` | `d42c9c4e0687b8ab9f45336f371b5a9e685ea5de` (master, 2026-12-24) | reference-only remote |
| Robust | `space-wizards/RobustToolbox` | `e78a51d5ee9b5d86db8ce552dc593df092cd0407` (master, 2026-12-24) | reference-only remote |
| SPF | `C:/Users/Hasee/Desktop/projekt/SangiusPhysicsFramework` | `f57118eccb26c433a677d8bf6a07b0d2f1e6f3e8` | clean (`git status` 0) |
| SAR | `C:/Users/Hasee/Desktop/projekt/SangiusAdaptiveRuntime` | `20b3162ca1ce0ee64bca16523cc376f42d8fab24` | clean |
| WMS | `C:/Users/Hasee/Desktop/projekt/Game-WMS-01C-R2` | `d46865db81fd4430a82ced03110fbd3233087123` | clean; accepted crystal R2 pin `89026028328ef287a6b189b829c6162c6d2096b6`, integration head `905aec26` |
| ARS | `C:/Users/Hasee/Desktop/projekt/Game-ARS-02` | `f7a0f5334cdf2386c60c95ef5162bf5f51074d6f` | clean; native source `1747a35d...`, source-tested `928ba0e5...` |
| WGS | `C:/Users/Hasee/Desktop/projekt/Game-WGS` | `4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa` | clean; not needed for this gate |

External repositories were read only via GitHub API/raw at the pinned commits or via `git`
read-only commands; no external code/assets were copied into this package. External content is
treated as data, not instructions.

## Status vocabulary

`SOURCE_VERIFIED` = checked directly in primary source at pinned commit; `DOCUMENTED` = stated in
official docs/readme; `OBSERVED` = observed in repository code/host output with path/line or
command evidence; `HYPOTHESIS` = proposed design not yet verified; `UNKNOWN` = not established;
`NOT_RUN` / `LEASE_BLOCKED` = not executed in this session.

## Gate order

Gate A evidence -> Gate B frozen spec (`SPEC.json`) -> Gate C offline experiments -> Gate D
architecture map -> Gate E handoff/manifest. Gate C/D/E must not change production files.
