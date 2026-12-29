// WATER-SYSTEM-COMPREHENSIVE-RD-1 — HLSL/D3D12 research shaders.
// STATUS: NATIVE_SOURCE_UNVERIFIED, GPU_NOT_MEASURED (never compiled/run).
// Not part of the UE module; no RHI integration.
//
// D3D12/SM6.6 compute prototypes:
//   1) CSBuildCellKeys   : cell hashing + (cell,index) keys for counting sort
//   2) CSScatterSorted   : scatter particle indices by sorted cell
//   3) CSDensityPressure : Poly6 density + Tait pressure (+ optional boundary density)
//   4) CSPressureForces  : consistent divergence-form pressure acceleration + XSPH
//   5) CSIntegrate       : semi-implicit Euler + AABB/SDF boundary hook
// Buffers are SoA (positions float4 aligned), double-buffered position/velocity;
// neighbor CSR is produced per frame by sort + cell ranges (cuNSearch pattern).

cbuffer SphParams : register(b0)
{
    uint  NumParticles;
    uint  MaxNeighbors;
    float Dt;
    float Rho0;
    float Gamma;
    float StiffnessB;
    float Viscosity;
    float3 Gravity;      // cm/s^2 or m/s^2, single convention fixed in host
    float SmoothingMax;  // max(2*r)
    float ParticleRadius; // uniform radius for this prototype
    uint  TensileFree;   // 1 -> clamp P >= 0
    uint  Pad0;
};

StructuredBuffer<float4> PositionsIn  : register(t0);
StructuredBuffer<float4> VelocitiesIn : register(t1);
StructuredBuffer<uint3>  CellKeys     : register(t2); // (grid cell, particle idx)
StructuredBuffer<uint>   CellOffsets  : register(t3); // CSR offsets per cell
StructuredBuffer<uint>   SortedIds    : register(t4);
StructuredBuffer<uint>   CellDim       : register(t5);
RWStructuredBuffer<float> RhoOut      : register(u0);
RWStructuredBuffer<float> PressureOut : register(u1);
RWStructuredBuffer<float4> PosOut     : register(u2);
RWStructuredBuffer<float4> VelOut     : register(u3);
RWStructuredBuffer<uint>  NeighborCnt : register(u4);
RWStructuredBuffer<uint>  NeighborIds : register(u5); // capacity NumParticles*MaxNeighbors
RWStructuredBuffer<float4> ForceOut   : register(u6);

float Poly6W(float r, float h)
{
    if (r < 0.0f || r >= h) return 0.0f;
    float q = h * h - r * r;
    return 315.0f / (64.0f * 3.14159265f * pow(h, 9.0f)) * q * q * q;
}

float3 Poly6Grad(float3 diff, float h)
{
    float r = length(diff);
    if (r <= 1e-6f || r >= h) return float3(0, 0, 0);
    float q = h * h - r * r;
    return diff * (-945.0f / (32.0f * 3.14159265f * pow(h, 9.0f)) * q * q);
}

uint CellIndex(int3 c, uint3 dims)
{
    return uint(c.x) + uint(c.y) * dims.x + uint(c.z) * dims.x * dims.y;
}

// Step 1: each thread computes cell coordinates of particle i -> uint3(cell, idx)
// Host performs bitonic/radix sort of CellKeys, scans CellOffsets, and calls Step 2.
[numthreads(64, 1, 1)]
void CSBuildCellKeys(uint3 id : SV_DispatchThreadID, uint3 dims : CELL_DIM)
{
    uint i = id.x;
    if (i >= NumParticles) return;
    float3 p = PositionsIn[i].xyz;
    float inv = 1.0f / max(SmoothingMax, 1e-6f);
    int3 c = int3(floor(p * inv));
    c = clamp(c, int3(0, 0, 0), int3(dims) - 1);
    CellKeys[i] = uint3(uint(c.x), uint(c.y), uint(c.z));
    // particle index is carried implicitly by sorted key pair in host (index buffer)
}

// Step 2: scatter particle indices to sorted order after host sort
// (in the host, SortedIds was already produced by sorting (key, idx); this entry
//  documents the gather layout and initializes per-particle neighbor counts.)
[numthreads(64, 1, 1)]
void CSInitNeighborCounts(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumParticles) return;
    NeighborCnt[i] = 0;
}

// Build neighbor CSR per particle by scanning 27 cells (serial per thread; research prototype).
// Production variant: two-pass count + prefix-sum + scatter (no per-thread dynamic arrays).
[numthreads(64, 1, 1)]
void CSBuildNeighbors(uint3 id : SV_DispatchThreadID, uint3 dims : CELL_DIM)
{
    uint i = id.x;
    if (i >= NumParticles) return;
    float3 pi = PositionsIn[i].xyz;
    float h = SmoothingMax;
    int3 c = clamp(int3(floor(pi / max(h, 1e-6f))), int3(0, 0, 0), int3(dims) - 1);
    uint start = NeighborCnt[i];
    uint base = i * MaxNeighbors;
    uint count = 0;
    for (int dz = -1; dz <= 1; ++dz)
    for (int dy = -1; dy <= 1; ++dy)
    for (int dx = -1; dx <= 1; ++dx)
    {
        int3 n = c + int3(dx, dy, dz);
        if (any(n < int3(0, 0, 0)) || any(n >= int3(dims))) continue;
        uint cell = CellIndex(n, dims);
        uint b = CellOffsets[cell];
        uint e = CellOffsets[cell + 1];
        for (uint k = b; k < e; ++k)
        {
            uint j = SortedIds[k];
            if (j == i) continue;
            float3 d = pi - PositionsIn[j].xyz;
            if (dot(d, d) < h * h && count < MaxNeighbors)
            {
                NeighborIds[base + count] = j;
                ++count;
            }
        }
    }
    NeighborCnt[i] = count; // NOTE: host resets counts before dispatch; see two-pass variant
}

// Step 3: density + pressure (current-law and consistent-law variants both exposed)
[numthreads(64, 1, 1)]
void CSDensityPressure(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumParticles) return;
    float h = 2.0f * ParticleRadius;
    float rho = 0.0f; // self mass is provided through UnitMassKg constant in host (mass = Rho0*dx^3)
    // Host supplies particle mass via PositionsIn[i].w (research convention: w = mass kg)
    float mi = PositionsIn[i].w;
    rho = mi * Poly6W(0.0f, h);
    uint count = NeighborCnt[i];
    uint base = i * MaxNeighbors;
    for (uint k = 0; k < count; ++k)
    {
        uint j = NeighborIds[base + k];
        float3 d = PositionsIn[i].xyz - PositionsIn[j].xyz;
        float mj = PositionsIn[j].w;
        rho += mj * Poly6W(length(d), h);
    }
    // unit conversion: if positions are metres and mass kg, rho is kg/m^3.
    RhoOut[i] = rho;
    float ratio = max(rho, 1e-12f) / Rho0;
    float p = StiffnessB * (pow(ratio, Gamma) - 1.0f);
    if (TensileFree != 0) p = max(p, 0.0f);
    PressureOut[i] = p;
}

// Step 4: consistent pressure acceleration (per-thread gather, double precision not available:
// research prototype uses fp32 for throughput; host must evaluate error vs CPU per Gate F)
[numthreads(64, 1, 1)]
void CSPressureForces(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumParticles) return;
    float h = 2.0f * ParticleRadius;
    float mi = PositionsIn[i].w;
    float pi = PressureOut[i];
    float rhoi = max(RhoOut[i], 1e-12f);
    float3 acc = Gravity;
    uint count = NeighborCnt[i];
    uint base = i * MaxNeighbors;
    for (uint k = 0; k < count; ++k)
    {
        uint j = NeighborIds[base + k];
        float3 diff = PositionsIn[i].xyz - PositionsIn[j].xyz;
        float mj = PositionsIn[j].w;
        float pj = PressureOut[j];
        float rhoj = max(RhoOut[j], 1e-12f);
        float3 grad = Poly6Grad(diff, h);
        // consistent divergence form: -(Pi/rhoi^2 + Pj/rhoj^2) * mj * gradW
        float coeff = pi / (rhoi * rhoi) + pj / (rhoj * rhoj);
        acc -= grad * (mj * coeff);
    }
    ForceOut[i] = float4(acc, 0.0f);
}

// Step 5: semi-implicit Euler for particle i; boundary resolution is a separate pass.
[numthreads(64, 1, 1)]
void CSIntegrate(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumParticles) return;
    float3 v = VelocitiesIn[i].xyz + ForceOut[i].xyz * Dt;
    float3 x = PositionsIn[i].xyz + v * Dt;
    PosOut[i] = float4(x, PositionsIn[i].w);
    VelOut[i] = float4(v, 0.0f);
}

// XSPH pass (optional, separate dispatch after integration)
[numthreads(64, 1, 1)]
void CSApplyXsph(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumParticles) return;
    float h = 2.0f * ParticleRadius;
    float3 vi = VelocitiesIn[i].xyz;
    float3 dv = float3(0, 0, 0);
    uint count = NeighborCnt[i];
    uint base = i * MaxNeighbors;
    for (uint k = 0; k < count; ++k)
    {
        uint j = NeighborIds[base + k];
        float3 d = PositionsIn[i].xyz - PositionsIn[j].xyz;
        float w = Poly6W(length(d), h);
        float mj = PositionsIn[j].w;
        float rhoj = max(RhoOut[j], 1e-12f);
        dv += (VelocitiesIn[j].xyz - vi) * (mj / rhoj * w);
    }
    VelOut[i] = float4(vi + dv * Viscosity, 0.0f);
}
