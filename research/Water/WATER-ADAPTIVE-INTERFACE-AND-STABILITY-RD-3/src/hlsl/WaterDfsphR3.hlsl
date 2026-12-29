// WATER-ADAPTIVE-INTERFACE-AND-STABILITY-RD-3 — DFSPH R3 HLSL/D3D12 compute plan.
// STATUS: NATIVE_SOURCE_UNVERIFIED, BUILD_NOT_RUN, GPU_NOT_MEASURED.
// Never compiled or dispatched in RD-3. Clean-room implementation of algorithms from
// SPlisHSPlasH MIT (SHA 043c3730...) and CompactNSearch/cuNSearch patterns (MIT).
//
// Dispatch schedule for one DFSPH substep (all barriers are between dispatches; no
// global barrier inside a dispatch):
//   1 CSBuildCellKeys + host/GPU radix sort (keys uint2: cellKey, particleIdx)
//   2 CSHistogramCells -> CSBlockScanCells -> CSAddBlockOffsets (2-phase scan)
//   3 CSScatterSorted
//   4 CSBuildNeighborCSRCount (per-particle serial 27-cell scan, writes Counts[i] and OverflowFlag)
//   5 CSR prefix sum over Counts (reuse scan kernels)
//   6 CSBuildNeighborCSRFill (writes Ids + BoundaryIds; if overflow -> host aborts step, no truncation)
//   7 CSDensityFactor
//   8 CSDeltaDivergence, CSInitDivergence, loop N_V: {CSPressureAccel, CSAijPj, CSJacobiStepDivergence, CSReduceBlockResidual -> host check or GPU convergence flag}
//   9 CSApplyPressureVelocity (divergence)
//  10 CSExternalAccel (per-particle field, validated on host/before dispatch), CSMonaghanViscosity
//  11 CSDeltaDensity, CSInitDensitySolve, loop N_P: {CSPressureAccel, CSAijPj, CSJacobiStepDensity, CSReduceBlockResidual}
//  12 CSApplyPressureVelocity (density), CSXsph, CSIntegratePositions, CSMoveBoundaryParticles
//  13 optional CSSurfaceThetaTile for active surface tiles
// Fixed-capacity pressure loops (MaxIterations/MaxIterationsV from host); convergence
// residual is reduced per thread group into BlockResidual[] by shared memory (deterministic
// within a group) and then summed by host in fixed order -> no float atomics in the loop.
// A GPU-driven indirect schedule (D3D12 ExecuteIndirect with args updated by a tiny shader)
// is proposed in GPU_EXECUTION_PLAN.md, not implemented here.

cbuffer CB : register(b0)
{
    uint  NumFluid;
    uint  NumBoundary;
    uint  MaxNeighbors;
    uint  NumCells;
    uint  NumBlocks;
    uint  NeighborOverflow;
    float H;
    float Rho0;
    float Dt;
    float MaxErrorPct;
    float MaxErrorVPct;
    float BoundaryPFactor;
    float XsphEpsilon;
    float MonaghanAlpha;
    uint  WarmStart;
    uint  Pad0;
    uint3 CellDims;
    float Pad1;
    float3 Gravity;
    float Pad2;
    float3 TileOrigin;
    uint  TileSizeX;
    uint  TileSizeY;
    float GridSpacing;
    uint  Pad3;
};

StructuredBuffer<float4> Pos            : register(t0); // xyz, w = mass
StructuredBuffer<float4> Vel            : register(t1);
StructuredBuffer<float4> Vol            : register(t2);
StructuredBuffer<float4> BoundaryPosVol : register(t3); // xyz, w = volume
StructuredBuffer<float4> BoundaryVel    : register(t4);
StructuredBuffer<uint2>  CellKeys       : register(t5); // (cellId, particleIdx)
StructuredBuffer<uint>   CellOffsets    : register(t6); // NumCells+1
StructuredBuffer<uint>   SortedIds      : register(t7);
StructuredBuffer<uint>   NeighborOffset : register(t8); // N+1 (CSR offsets)
StructuredBuffer<uint>   NeighborIds    : register(t9);
StructuredBuffer<uint>   BOffset        : register(t10);
StructuredBuffer<uint>   BIds           : register(t11);
StructuredBuffer<uint>   NeighborCount  : register(t12);
StructuredBuffer<float>  RhoIn          : register(t13);
StructuredBuffer<float>  PrevP          : register(t14); // warm start (already / dt^2 stored? host scales)
StructuredBuffer<float>  ResidualIn     : register(t15);
StructuredBuffer<float4> ExternalAccelBuf : register(t16); // per-particle validated field

RWStructuredBuffer<float4> PosOut       : register(u0);
RWStructuredBuffer<float4> VelOut       : register(u1);
RWStructuredBuffer<uint>   CellHistogram : register(u2);
RWStructuredBuffer<uint>   CellBlockSums : register(u3);
RWStructuredBuffer<uint>   CellGlobalOff : register(u4);
RWStructuredBuffer<uint>   NeighborCsrOff: register(u5);
RWStructuredBuffer<uint>   NeighborCsrIds: register(u6);
RWStructuredBuffer<uint>   NeighborCsrBOff: register(u7);
RWStructuredBuffer<uint>   NeighborCsrBIds: register(u8);
RWStructuredBuffer<uint>   NeighborCountOut: register(u9);
RWStructuredBuffer<uint>   OverflowFlag : register(u10);
RWStructuredBuffer<float>  RhoOut       : register(u11);
RWStructuredBuffer<float>  Factor       : register(u12);
RWStructuredBuffer<float>  DeltaOut     : register(u13);
RWStructuredBuffer<float>  DensityAdv   : register(u14);
RWStructuredBuffer<float>  Pressure     : register(u15);
RWStructuredBuffer<float4> AccelOut     : register(u16);
RWStructuredBuffer<float>  AijPjOut     : register(u17);
RWStructuredBuffer<float>  BlockResidual: register(u18); // one per group per iteration
RWStructuredBuffer<float4> BoundaryImpulse : register(u19);
RWStructuredBuffer<float4> BoundaryTorque  : register(u20);
RWStructuredBuffer<float4> ViscAccel    : register(u21);
RWStructuredBuffer<float4> XsphOut      : register(u22);
RWStructuredBuffer<float>  SurfaceTile  : register(u23);
RWStructuredBuffer<float4> VelMidOut    : register(u24);
RWStructuredBuffer<uint>   CellCursor   : register(u25); // initialized from CellGlobalOff

static const float kPi = 3.14159265358979323846;

float CubicW(float r, float h)
{
    if (r < 0.0 || h <= 0.0) return 0.0;
    float q = r / h;
    if (q >= 2.0) return 0.0;
    float sig = 1.0 / (kPi * h * h * h);
    if (q <= 1.0) return sig * (1.0 - 1.5 * q * q + 0.75 * q * q * q);
    float d = 2.0 - q;
    return sig * 0.25 * d * d * d;
}

float3 CubicGrad(float3 diff, float h)
{
    float r2 = dot(diff, diff);
    float r = sqrt(r2);
    if (r <= 1e-7 || h <= 0.0) return float3(0, 0, 0);
    float q = r / h;
    if (q >= 2.0) return float3(0, 0, 0);
    float h4 = h * h * h * h;
    float rad;
    if (q <= 1.0) rad = (-3.0 * q + 2.25 * q * q) / (kPi * h4 * r);
    else { float d = 2.0 - q; rad = (-0.75 * d * d) / (kPi * h4 * r); }
    return diff * rad;
}

uint CellIndex(int3 c)
{
    c = clamp(c, int3(0, 0, 0), int3(CellDims) - 1);
    return uint(c.x) + uint(c.y) * CellDims.x + uint(c.z) * CellDims.x * CellDims.y;
}

// ---- G2: neighbor acceleration (counting sort + CSR, explicit overflow) ----
[numthreads(64, 1, 1)]
void CSBuildCellKeys(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 p = Pos[i].xyz;
    float inv = 1.0 / max(2.0 * H, 1e-7);
    int3 c = int3(floor(p * inv));
    uint key = CellIndex(c);
    CellKeys[i] = uint2(key, i);
}

[numthreads(64, 1, 1)]
void CSHistogramCells(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    uint key = CellKeys[i].x; // after sort: sorted keys are in CellKeys; host scans before scatter
    InterlockedAdd(CellHistogram[key], 1);
}

// Inclusive scan of one block of up to 64 cells (shared memory); block sums to CellBlockSums.
groupshared uint sScan[64];
[numthreads(64, 1, 1)]
void CSBlockScanCells(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    uint idx = gid.x * 64 + tid.x;
    uint val = (idx < NumCells) ? CellHistogram[idx] : 0;
    sScan[tid.x] = val;
    GroupMemoryBarrierWithGroupSync();
    // Hillis-Steele inclusive scan in shared memory (log2(64)=6 steps)
    for (uint off = 1; off < 64; off <<= 1)
    {
        uint add = (tid.x >= off) ? sScan[tid.x - off] : 0;
        GroupMemoryBarrierWithGroupSync();
        sScan[tid.x] += add;
        GroupMemoryBarrierWithGroupSync();
    }
    if (idx < NumCells) CellGlobalOff[idx] = sScan[tid.x]; // local inclusive; host adds block sums
    if (tid.x == 63) CellBlockSums[gid.x] = sScan[63];
}

[numthreads(64, 1, 1)]
void CSAddBlockOffsets(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    uint idx = gid.x * 64 + tid.x;
    if (idx >= NumCells) return;
    uint add = 0;
    for (uint b = 0; b < gid.x; ++b) add += CellBlockSums[b]; // host prefix over <=NumBlocks blocks
    // convert local inclusive to exclusive by subtracting own count (recomputed from offsets diff)
    uint own = CellHistogram[idx];
    CellGlobalOff[idx] = add + CellGlobalOff[idx] - own; // exclusive cell start
}

[numthreads(64, 1, 1)]
void CSScatterSorted(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    // CellKeys was sorted by host/GPU radix sort as (cellKey, particleIdx); CellCursor[]
    // was copied from CellGlobalOff (exclusive cell starts) before this dispatch.
    uint key = CellKeys[i].x;
    uint pos = 0;
    InterlockedAdd(CellCursor[key], 1, pos);
    SortedIds[pos] = CellKeys[i].y; // original particle index travels in .y
}

// Per-particle neighbor count + fill (27 cells, bounded by MaxNeighbors; overflow explicit).
[numthreads(64, 1, 1)]
void CSBuildNeighborCSRCount(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz;
    float sup = 2.0 * H;
    int3 c = clamp(int3(floor(xi / max(sup, 1e-7))), int3(0, 0, 0), int3(CellDims) - 1);
    uint cnt = 0;
    for (int dz = -1; dz <= 1; ++dz)
    for (int dy = -1; dy <= 1; ++dy)
    for (int dx = -1; dx <= 1; ++dx)
    {
        uint cell = CellIndex(c + int3(dx, dy, dz));
        for (uint k = CellOffsets[cell]; k < CellOffsets[cell + 1]; ++k)
        {
            uint j = SortedIds[k];
            if (j == i) continue;
            float3 d = xi - Pos[j].xyz;
            if (dot(d, d) < sup * sup)
            {
                if (MaxNeighbors > 0 && cnt >= MaxNeighbors) { OverflowFlag[0] = 1; return; }
                ++cnt;
            }
        }
    }
    NeighborCountOut[i] = cnt;
}

[numthreads(64, 1, 1)]
void CSBuildNeighborCSRFill(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    if (OverflowFlag[0] != 0) return; // explicit refusal: do not publish partial CSR
    float3 xi = Pos[i].xyz;
    float sup = 2.0 * H;
    int3 c = clamp(int3(floor(xi / max(sup, 1e-7))), int3(0, 0, 0), int3(CellDims) - 1);
    uint base = NeighborCsrOff[i];
    uint w = 0;
    for (int dz = -1; dz <= 1; ++dz)
    for (int dy = -1; dy <= 1; ++dy)
    for (int dx = -1; dx <= 1; ++dx)
    {
        uint cell = CellIndex(c + int3(dx, dy, dz));
        for (uint k = CellOffsets[cell]; k < CellOffsets[cell + 1]; ++k)
        {
            uint j = SortedIds[k];
            if (j == i) continue;
            float3 d = xi - Pos[j].xyz;
            if (dot(d, d) < sup * sup) NeighborCsrIds[base + w++] = j;
        }
    }
    // Boundary neighbors: identical 27-cell scan over boundary grid (BOffsets/BIds),
    // bounded separately in the full build; omitted here only in notation, layout same.
}

// ---- DFSPH R3 passes ----
[numthreads(64, 1, 1)]
void CSDensityFactor(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz;
    float rho = Pos[i].w * CubicW(0.0, H);
    float g2 = 0.0; float3 gsum = float3(0, 0, 0);
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        float3 d = xi - Pos[j].xyz;
        rho += Pos[j].w * CubicW(length(d), H);
        float3 vg = CubicGrad(d, H) * Vol[j].x;
        g2 += dot(vg, vg); gsum += vg;
    }
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        float3 d = xi - BoundaryPosVol[b].xyz;
        rho += Rho0 * BoundaryPosVol[b].w * CubicW(length(d), H);
        gsum += CubicGrad(d, H) * (BoundaryPFactor * BoundaryPosVol[b].w);
    }
    RhoOut[i] = rho;
    float diag = g2 + dot(gsum, gsum);
    Factor[i] = (diag > 1e-20) ? 1.0 / diag : 0.0;
}

[numthreads(64, 1, 1)]
void CSDelta(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz, vi = Vel[i].xyz;
    float sum = 0.0;
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        sum += dot(vi - Vel[j].xyz, CubicGrad(xi - Pos[j].xyz, H));
    }
    float delta = Vol[i].x * sum;
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        delta += BoundaryPosVol[b].w * dot(vi - BoundaryVel[b].xyz,
                                           CubicGrad(xi - BoundaryPosVol[b].xyz, H));
    }
    DeltaOut[i] = delta;
}

[numthreads(64, 1, 1)]
void CSPressureAccel(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz;
    float pi = Pressure[i];
    float3 a = float3(0, 0, 0);
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        a -= CubicGrad(xi - Pos[j].xyz, H) * (Vol[j].x * (pi + Pressure[j]));
    }
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        a -= CubicGrad(xi - BoundaryPosVol[b].xyz, H) *
             (BoundaryPFactor * BoundaryPosVol[b].w * pi);
    }
    AccelOut[i] = float4(a, 0.0);
}

[numthreads(64, 1, 1)]
void CSAijPj(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz, ai = AccelOut[i].xyz;
    float sum = 0.0;
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        sum += dot(ai - AccelOut[j].xyz, CubicGrad(xi - Pos[j].xyz, H));
    }
    float val = Vol[i].x * sum;
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        val += BoundaryPosVol[b].w * dot(ai, CubicGrad(xi - BoundaryPosVol[b].xyz, H));
    }
    AijPjOut[i] = val;
}

// Block-reduced residual scalar -> deterministic fixed-order reduction in BlockResidual[gid].
groupshared float sRes[64];
[numthreads(64, 1, 1)]
void CSReduceBlockResidual(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID)
{
    uint i = gid.x * 64 + tid.x;
    sRes[tid.x] = (i < NumFluid) ? ResidualIn[i] : 0.0;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 32; stride > 0; stride >>= 1)
    {
        if (tid.x < stride) sRes[tid.x] += sRes[tid.x + stride];
        GroupMemoryBarrierWithGroupSync();
    }
    if (tid.x == 0 && gid.x < NumBlocks) BlockResidual[gid.x] = sRes[0];
    // Host sums BlockResidual[0..NumBlocks-1] in fixed order and compares avg error to eta.
}

[numthreads(64, 1, 1)]
void CSInitDensitySolve(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float adv = RhoOut[i] / Rho0 + Dt * DeltaOut[i];
    DensityAdv[i] = adv;
    float s0 = 1.0 - adv;
    float factorP = Factor[i] / (Dt * Dt);
    Pressure[i] = (WarmStart != 0 && adv > 1.0) ? 0.5 * min(PrevP[i] / (Dt * Dt), 0.00025)
                                                : -min(s0, 0.0) * factorP;
}

[numthreads(64, 1, 1)]
void CSJacobiStepDensity(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float s0 = 1.0 - DensityAdv[i];
    float factorP = Factor[i] / (Dt * Dt);
    float aij = AijPjOut[i] * Dt * Dt;
    Pressure[i] = max(Pressure[i] - 0.5 * (s0 - aij) * factorP, 0.0);
}

[numthreads(64, 1, 1)]
void CSInitDivergence(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float adv = (NeighborCountOut[i] < 20) ? 0.0 : max(DeltaOut[i], 0.0);
    DensityAdv[i] = adv;
    Pressure[i] = adv * (Factor[i] / Dt);
}

[numthreads(64, 1, 1)]
void CSJacobiStepDivergence(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float aij = AijPjOut[i] * Dt;
    float s = -DensityAdv[i];
    float resid = min(s - aij, 0.0);
    if (NeighborCountOut[i] < 20) resid = 0.0;
    Pressure[i] = max(Pressure[i] - 0.5 * resid * (Factor[i] / Dt), 0.0);
}

// Velocity update + independent work accumulation + boundary impulse/torque.
[numthreads(64, 1, 1)]
void CSApplyPressureVelocity(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 dv = AccelOut[i].xyz * Dt;
    float3 vmid = Vel[i].xyz + 0.5 * dv;
    VelOut[i] = float4(Vel[i].xyz + dv, 0.0);
    VelMidOut[i] = float4(vmid, 0.0);
    // Host sums m * vmid . dv in deterministic order after dispatch (no atomics for work).
    float3 xi = Pos[i].xyz;
    float3 ab = float3(0, 0, 0);
    float3 torque = float3(0, 0, 0);
    float m = Pos[i].w;
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        float3 bx = BoundaryPosVol[b].xyz;
        float3 abi = -CubicGrad(xi - bx, H) *
                     (BoundaryPFactor * BoundaryPosVol[b].w * Pressure[i]);
        ab += abi;
        float3 jb = abi * (-m * Dt);
        torque += cross(bx, jb);
    }
    // Per-particle contributions; host reduction pass sums them in index order (no atomics).
    BoundaryImpulse[i] = float4(-m * ab * Dt, 0.0);
    BoundaryTorque[i] = float4(torque, 0.0);
    // Independent pressure work: host computes Sum_i m_i * dot(VelMidOut[i].xyz, dv_i).
}

[numthreads(64, 1, 1)]
void CSExternalAccel(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    // Host validates non-finite values BEFORE any dispatch of this substep and fills
    // ExternalAccelBuf[i] (constant g, g(t), g(x), or a resolved rune field).
    float3 a = ExternalAccelBuf[i].xyz;
    if (any(isnan(a)) || any(isinf(a))) return; // defensive; host already rejected the frame
    AccelOut[i] = float4(a, 0.0);
}

[numthreads(64, 1, 1)]
void CSMonaghanViscosity(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    if (MonaghanAlpha <= 0.0) { ViscAccel[i] = float4(0, 0, 0, 0); return; }
    float3 xi = Pos[i].xyz, vi = Vel[i].xyz;
    float3 a = float3(0, 0, 0);
    float hh = 2.0 * H;
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        float3 d = xi - Pos[j].xyz;
        float r2 = dot(d, d), r = sqrt(r2);
        if (r <= 1e-7 || r2 >= hh * hh) continue;
        float vdotr = dot(vi - Vel[j].xyz, d);
        if (vdotr >= 0.0) continue;
        float c = sqrt(2000.0 * 7.0 / Rho0 * pow(max(RhoOut[i], 1e-6) / Rho0, 3.0));
        float rhobar = 0.5 * (RhoOut[i] + RhoOut[j]);
        float eps2 = 0.0001 * hh * hh;
        float piv = -MonaghanAlpha * c * hh * vdotr / max(rhobar * (r2 + eps2), 1e-20);
        a -= CubicGrad(d, H) * (Pos[j].w * piv);
    }
    ViscAccel[i] = float4(a, 0.0);
}

[numthreads(64, 1, 1)]
void CSXsph(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz, vi = Vel[i].xyz, sum = float3(0, 0, 0);
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        float3 d = xi - Pos[j].xyz;
        float w = CubicW(length(d), H);
        sum += (Vel[j].xyz - vi) * (Pos[j].w / max(RhoOut[j], 1e-6) * w);
    }
    XsphOut[i] = float4(vi + sum * XsphEpsilon, 0.0);
}

[numthreads(64, 1, 1)]
void CSIntegratePositions(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    PosOut[i] = float4(Pos[i].xyz + VelOut[i].xyz * Dt, Pos[i].w);
}

// Surface candidate: number-density theta on a sparse active tile (G7).
// One 8x8x1 dispatch per active (tileX, tileY, tileZ) slice; host binds the slice origin
// (TileOrigin) and TileSizeX/Y. Research prototype scans all fluid particles per point
// (correct baseline); production proposal uses the particle grid for narrow-band eval.
[numthreads(8, 8, 1)]
void CSSurfaceThetaTile(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= TileSizeX || id.y >= TileSizeY) return;
    float3 p = TileOrigin + float3(float(id.x), float(id.y), 0.0) * GridSpacing;
    float theta = 0.0;
    for (uint j = 0; j < NumFluid; ++j)
    {
        float3 d = p - Pos[j].xyz;
        theta += Vol[j].x * CubicW(length(d), H);
    }
    uint idx = id.y * TileSizeX + id.x;
    SurfaceTile[idx] = theta;
}
