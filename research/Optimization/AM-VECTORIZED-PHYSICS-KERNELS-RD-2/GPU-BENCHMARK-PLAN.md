# GPU-BENCHMARK-PLAN — AM-VECTORIZED-PHYSICS-KERNELS-RD-2 (NOT_RUN)

Status: **PLAN ONLY / NOT_RUN**. No D3D12/compute dispatch, timestamp query, GPU kernel, or
FPS measurement was executed (no exclusive GPU/UE slot). CPU results are not extrapolated to
GPU; RTX 3060 Laptop 6 GB and future RTX 5080 / Ryzen 9950 (exact SKU to be verified) / 64 GB
DDR5-6000 results are **NOT_RUN**. No tensor-core availability is assumed for arbitrary solvers.

## Future D3D12 compute benchmark design (to run only in an approved exclusive slot)
1. **Toolchain/hardware capture:** GPU model/SKU, driver, D3D12 feature level, shader model/ISA
   (SM86 for RTX 3060 Laptop Ampere; verify SM for RTX 5080/Blackwell at run time), clocks,
   power limit, ECC/VRAM, queue type (compute direct queue), CPU/OS metadata.
2. **Kernels (identical mathematical tasks as CPU harness):**
   - central force/integration: FP32 FMA, FP64 FMA, native FP16 (only if `CheckFeatureSupport`
     confirms shader FP16 support; report `NOT_SUPPORTED` otherwise; do not emulate as native),
     INT32 fixed multiply/rescale (explicit widening/shift cost), rsqrt vs `1/sqrt` with
     Newton 0/1/2 and explicit range guard.
   - N-body pairwise direct: pair counted once; threadgroup over i for each j; shared tiles,
     bank conflicts, reduction tree, deterministic order vs atomics (explicitly label mode).
   - SPH density/pressure pair kernel and neighbor grid build (separate dispatch), thermal
     weak-heat accumulate, structural bar/mixed-material update, local-frame origin rebase
     (no false impulse check).
   - Compare against CPU-side same-input results; accuracy budgets strict RD1 and candidate
     separately; GPU does not auto-promote physics.
3. **Measurement protocol:**
   - D3D12 timestamp queries before/after each dispatch (GPU kernel time), command-list
     CPU submit time, fence wait, `GetTimestampFrequency`; end-to-end wall time separately.
   - Dispatch overhead measured with/without no-op kernel; workload sizes small/cache/large;
     repeated warmup and >=30 samples; p50/p95/p99, spread, thermal/frequency drift note.
   - Occupancy/register/barrier counters via PIX or vendor tooling if approved; memory
     bandwidth separate from compute (working set L2/L1 vs VRAM streaming); report bytes moved
     and arithmetic intensity; never report peak SIMD width as speedup.
   - Determinism: fixed reduction order or explicit nondeterministic mode; bit parity not
     required across CPU/GPU/ISA, but accuracy vs independent oracles is.
4. **Outputs on future run:** `GPU-BENCHMARKS.csv`, `GPU-ACCURACY.csv`, raw timestamp dumps,
   shader ISA/assembly, occupancy logs, driver/compiler commands, failure/NOT_SUPPORTED rows.
   Separate verdicts: arithmetic, stability, physical correctness, performance, scope.
5. **Safety/rollback:** default OFF, isolated R&D worktree, no production/Config/Content edits,
   no Monolith/UE without separate slot approval; GPU plan is not a claim of FPS or 33.33 ms
   feasibility. CPU conditional budget in `evidence/e2e-summary.json` is illustrative only and
   does not sum parallel stages as sequential evidence.
