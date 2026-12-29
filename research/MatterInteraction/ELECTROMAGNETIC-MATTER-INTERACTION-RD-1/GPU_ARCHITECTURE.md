# GPU_ARCHITECTURE — source/design only (D3D12/HLSL candidate; GPU_NOT_MEASURED)

Status: NOT compiled, NOT dispatched, NOT measured. No FPS promise. Target shared GPU budget context:
RTX 3060 Laptop 6 GB total for the whole game, i5 10th gen, 32 GB RAM. Candidates provided:
`src/hlsl/EmPoissonRedBlackCS.hlsl`, `src/hlsl/EmBorisPushCS.hlsl`.

## 1. Which models fit GPU (and which do not)

- FIT (candidate): structured-grid local EQS/thermal stencil (2D/3D Poisson/red-black SOR, Joule
  thermal update), particle Boris push (streaming SoA buffers), magnetic diffusion CN stencil.
- DO NOT PUT ON GPU for alpha: small circuit graph MNA (CPU banded/sparse faster, latency-bound),
  adaptive mesh management/remesh decisions (CPU control plane, deterministic ordering, hysteresis),
  energy ledger/transaction dedup (CPU FP64 authoritative).
- Deferred/not designed: full 3D FDTD, PIC, MHD.

## 2. D3D12 / HLSL design

1. **EmPoissonRedBlackCS.hlsl** (2D conservative stencil):
   - Buffers: `SigmaCell` (SRV float), `RhoSource` (SRV float), `Potential` (UAV RWStructuredBuffer),
     `Residual` (UAV). Root constants/cbuffer: Width, Height, Parity, Omega, H, SourceScale.
   - Algorithm: groupshared 18x18 halo tile load + `GroupMemoryBarrierWithGroupSync()`; one dispatch per
     parity (red, then black) so opposite-parity neighbor reads are race-free across passes; harmonic
     face conductivity; SOR update with finite guard; residual buffer for CPU convergence gate.
   - Dispatch: `groups = (ceil(W/16), ceil(H/16), 1)`, `[numthreads(16,16,1)]`.
   - Barriers: between red and black dispatches use UAV barrier (`ResourceBarrier` UAV->UAV or
     `ID3D12GraphicsCommandList::ResourceBarrier` with D3D12_RESOURCE_BARRIER_TYPE_UAV); same-buffer
     read/write across dispatches must not overlap without barrier. Tile barrier only within group.
   - Buffer lifetime: upload/init via staging buffer; resident ping-pong potential buffers; readback of
     Residual only on convergence check (small buffer, async readback with fences, no per-frame stall).
   - Precision: float32 fields for bandwidth; FP64 energy/residual/ledger computed on CPU from
     readback or from CPU authoritative state. Mixed precision error bounds must be tracked; if a
     material contrast or residual makes float32 insufficient, fall back to CPU FP64 solver.
   - Convergence/error: CPU checks scaled residual <= tol; non-convergence -> status/backlog, not clamp.
   - VRAM estimate (design only, 2 fields + sigma + source + residual = 5 float buffers per 1M cells):
     5 * 4 MB = 20 MB for 1M cells (1024x1024), plus overhead < 40 MB. For local patches (16k-65k
     cells) buffers are < 1.5 MB. Well inside 6 GB shared budget if limited to a few active patches.
   - Estimated work: O(cells) per red/black pair; no measured throughput claimed.
2. **EmBorisPushCS.hlsl** (particles):
   - Buffers: PositionIn/VelocityIn (SRV float3), PositionOut/VelocityOut (UAV float3), EnergyOut (UAV
     float); cbuffer Dt, ChargeC, MassKg, E/B. `[numthreads(64,1,1)]`, dispatch ceil(N/64).
   - Algorithm: Boris rotation, finite guard (NaN/Inf keeps previous state, EnergyOut=0), deterministic
     index order. Double-buffer ping-pong or in-place if not read by other work; barrier between steps.
   - VRAM: 4 float3 + 1 float per particle = 52 bytes/particle; 100k particles ~ 5.2 MB.
   - Source reservoir caveat: fixed external E/B is an open momentum/energy reservoir (E06e); ledger on
     CPU.
3. **Magnetic diffusion / thermal CN** (optional GPU candidate): tridiagonal implicit solves are
   latency/bandwidth-limited on GPU; batch many independent 1D rods across threads with cyclic
   reduction or keep on CPU. Not implemented as HLSL here (no fake shader).
4. **Readback / determinism**: GPU reductions (residual, total energy) must use deterministic
   reductions (ordered blocks/two-pass fixed tree) to reproduce ledger; FP64 accumulation on CPU;
   atomics avoided for ledger (non-deterministic ordering).
5. **Rollback/backlog**: GPU job submit is a transaction plan; on failure/timeout/readback mismatch
   rollback to last CPU snapshot; if budget/VRAM tight defer refinement/particle work (backlog), never
   drop state.

## 3. Why not FDTD/MHD on GPU now

1D FDTD reference (E12) is in Python only; production wave mode is DEFERRED with explicit contract.
MHD is low-Rm 1D/coupled; no full 3D plasma solver. Adding shaders for those without validated CPU
contracts would be premature.
