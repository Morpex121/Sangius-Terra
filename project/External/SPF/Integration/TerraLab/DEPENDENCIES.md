# TerraLab Handoff — Dependencies, Toolchain and Provenance

**Gate:** `SPF-INTEGRATION-READINESS-1`  
**Baseline:** `7b8a8d79edf616a963dea2d266817f728838c3b2`; parent `37e777aeda037f182b985b2f0f29a46fe9edd7f3`; required ancestor `d737d47a310926d629fcc4bb116c65addcd1e052`.

## Exact repository pins observed (read-only where foreign)

| Repo/path | Observed commit/head | Branch/status | Gate C access |
|---|---|---|---|
| `SangiusPhysicsFramework` (this repo) | baseline `7b8a8d79edf616a963dea2d266817f728838c3b2` | `master`; Gate C candidate commit/head recorded in final report | read/write Gate C only |
| `C:/Users/Hasee/Desktop/projekt/Game` | `edf378e7f6949f5e3a51b5ea863ffaf34461367d` | master; observed dirty only `Saved/Logs/MonolithCalls.jsonl` (not touched) | read-only audit; no UE/UBT/editor run |
| `SangiusAdaptiveRuntime` (SAR) | `20b3162ca1ce0ee64bca16523cc376f42d8fab24` | main; clean observed | read-only audit; canonical SAR 2.1 pin `433341086bc3736dafd903958c085bda9c60a774` unchanged; no new pin |
| `Game-WGS` | `4da50c0d1ef1611cf7d5e9463a0f1f04c8acaafa` | terralab/wgs-genesis-foundation-1 | read-only handoff audited |
| `Game-WMS-01C-R2` | `d46865db81fd4430a82ced03110fbd3233087123` | terralab/wms-01c-r2 | read-only handoff audited |
| `Game-AM-SPH-CANDIDATE` | `de40b0c4aa66c237bbd8961d499fc17f162c620d` | terralab/am-sph-physical-candidate-1 | read-only handoff audited |
| `Game-ARS-Native` | `b4a310523c372507e0b9da545ebf70b6881b49a0` | terralab/ars-01-native | read-only handoff audited |
| `SPF-UE-Lab` | not a git repo at observed path | untouched | read-only audit; no UE run |

No WMS repo at `projekt/SangiusWorldModel` or WGS repo at `projekt/SangiusWorldGeneration` was present at those exact paths; WGS/WMS handoffs were read only from observed `Game-WGS` / `Game-WMS-01C-R2` worktrees.

## Observed handoff/evidence hashes used by boundary map

| Artifact | SHA-256 |
|---|---|
| `Data/Reference/spf_integration_readiness_spec.json` (Gate C predeclared spec) | `0e880e78875f61b5f9708748dcbc5cf87a909bb922f19fad68eaf63bbdee4131` |
| `Data/Materials/materials.csv` | `4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69` |
| `Integration/SAR/spf-sar-normative-decision-register-2.json` | `9d21e15541fe67946af0907387d8eb69398c8cfd64440b6372646da4062132d5` |
| `Integration/SAR/spf-sar-contract.v2.1.schema.json` | `880c6fa2593dc821d268d53f4972679853057fe798872ec0e534dbca6462242c` |
| `Integration/SAR/spf-sar-semantic-spec.v2.1.json` | `4421c6761fbf5fa3e5b25e1f5314daacbbb290ecece7fffa2d7a2ae8f8b7ce04` |
| `Game-WGS/.../WGS-INTEGRATION-READY-1/INTEGRATION_HANDOFF.md` | `53b256ad7f6453b231e753e085aa3d5140add9f96b4c5baa8e03d62c86c08580` |
| `Game-WGS/.../WGS-REFERENCE-REMEDIATION-1/WATER-SHAPE-CONTRACT-CANDIDATE.md` | `6c0836de07d52685c1a2b84b2a0c157bd2ca5174042d404147aa9b9423a89460` |
| `Game-WMS-01C-R2/.../WMS-INTEGRATION-READY-1/INTEGRATION_HANDOFF.md` | `fa6cf52c9ca1c6f922573aa621c250ff34fb28a10bb5ffcfb0d23c72d268fc89` |
| `Game-AM-SPH-CANDIDATE/.../INTEGRATION_HANDOFF.md` | `1e1d566a19dc7ca9c3e3ca28aae31e8f7b03c7422fec8ebc05b0f87cdaeae94c` |
| `Game-ARS-Native/.../ARS-ART-HANDOFF.md` | `35b72723e713b6fa125ba65025667e2db6e8f8ba159866c5ca26fb79327906bf` |

## Build platform and toolchain requirements

- **OS/arch verified:** Windows 10.0.19045, x64 AMD64; host observed in Gate C preflight: 8 logical CPUs, `Intel64 Family 6 Model 165 Stepping 2, GenuineIntel`.
- **C++:** C++17, MSVC compiler `19.51.36260.0` (`_MSC_VER=1951` in raw benchmarks), CMake `4.3.1-msvc1`, Visual Studio 18/2026 generator `Visual Studio 18 2026 -A x64`, Windows SDK `10.0.26100.0` observed in configure.
- **Python (test/reference/CLI/MCP only):** Python `3.14.7` (`MSC v.1944 64 bit AMD64`) used for tests/suites/oracles; not on native consumer critical path.
- **Core default build:** `Core/CMakeLists.txt` builds static library `spf_core` (alias `spf::core`) + existing drivers/tests/benches; **no third-party C++ dependency in default build**; offline default; no network downloads; `spf_core` exported/installable with headers and `share/spf/materials.csv`.
- **Optional matter separation backend:** `SPF_ENABLE_MATTER_SEPARATION_BACKEND` default **OFF**. If ON, requires explicit pinned local cache variables `SPF_MATTER_BACKEND_MANIFOLD_SOURCE_DIR` and `SPF_MATTER_BACKEND_MANIFOLD_LIBRARY`; Manifold v4.0.0 Apache-2.0 license notice in `Experiments/MatterSeparationBackend/LICENSE-manifold-Apache-2.0.txt` / `NOTICE-manifold.txt`; Shewchuk predicate probe public-domain notice `LICENSE-shewchuk-public-domain.txt`. No external SDK/code copied into Core default. Optional CMake option remained OFF in Gate C.
- **Python/MCP requirements (separate, not native):** `MCP/Server/requirements.txt` (mcp==1.30.0) and lock file exist; `Integration/SAR/requirements-contract.txt` for contract tests; hashes in Gate C preflight evidence (`Evidence/spf-integration-readiness-gate-c-preflight.json`). These are not linked into `spf_core`.
- **External independent solvers unavailable:** `ngspice` and `Magpylib` `NOT_RUN_NOT_INSTALLED`; no external oracle claim.
- **Sanitizer toolchain:** clang-cl available at `C:/Program Files/LLVM/bin/clang-cl.exe` (Gate B ASan PASS 28/28; UBSan NOT_RUN exact reason in Gate C/B evidence). No full-suite/fuzzing claim.

## Toolchain prerequisites for offline archive extraction and consumer build

1. Extract archive twice and compare bytes offline (no network).
2. Need CMake >=3.20 and a compatible MSVC C++17 toolchain/windows SDK (verified MSVC 19.51 / VS 18 2026 x64) for configure/build; Python only needed for tests/evidence, not consumer executable.
3. Build `spf_core` Release/Debug and install to a clean prefix (`cmake --install ... --prefix ...`), or consume via `-DSPF_SOURCE_DIR=<extracted-root>`; build clean external consumer directory (`Integration/TerraLab/consumer`) using `find_package(SangiusPhysicsCore CONFIG REQUIRED)` or source mode; run with `<prefix>/share/spf/materials.csv` or extracted `Data/Materials/materials.csv`.
4. No install/network fetch is performed by default; no absolute build paths are embedded in installed CMake target include dirs (`BUILD_INTERFACE`/`INSTALL_INTERFACE`); consumer prints deterministic output and exits 0 only all checks pass (`CONSUMER_STATUS=PASS`, `CONSUMER_CHECKS=28 FAILURES=0`).

## Build flags and optional dependencies inventory

- `spf_core`: MSVC `/W4 /permissive- /utf-8`; non-MSVC `-Wall -Wextra -Wpedantic`; C++17 extensions OFF.
- Existing drivers/tests/benches use same warning flags; optional matter backend additionally `/fp:precise` and `psapi` on Windows.
- Gate C public consumer adds `/W4 /permissive- /utf-8` for MSVC; benchmark links `psapi` on Windows for process memory.
- Existing public/private targets: `Core/CMakeLists.txt` (library `spf_core` + optional backend; existing drivers/tests/benches and Gate B/B/C targets); full inventory captured in Gate C preflight evidence.
- No UE build/UBT/editor/GPU-heavy execution occurred. Existing UE plugin staging (`Tools/sync_spf_core_to_ue.py`) is unchanged and not extended by Gate C; UE R1 `PARTIAL_RUNTIME_VERIFIED_SCOPED` preserved, `UE_CORE_RUNTIME_VERIFIED_SCOPED` not awarded.
