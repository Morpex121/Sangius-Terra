// WATER-SYSTEM-COMPREHENSIVE-RD-2 — experimental DFSPH HLSL/D3D12 compute shaders.
// STATUS: NATIVE_SOURCE_UNVERIFIED, GPU_NOT_MEASURED (never compiled/dispatched).
// Algorithm: clean-room port of SPlisHSPlasH DFSPH (MIT, SHA 043c3730..., see
// LICENSE_NOTICES.md): cubic B-spline h=dx, factor = 1/(sum|V gradW|^2 + |sum V gradW|^2),
// divergence Jacobi solve and constant-density Jacobi solve, static boundary particles.
// SoA layout, float4 aligned; double-buffered positions/velocities; CSR neighbor lists
// produced by a counting-sort cell pass (CompactNSearch/cuNSearch pattern, not included here).

cbuffer DfsphCB : register(b0)
{
    uint  NumFluid;
    uint  NumBoundary;
    uint  MaxNeighbors;
    uint  MaxBoundaryNeighbors;
    float H;                  // smoothing length (support = 2H)
    float Rho0;
    float Dt;                 // substep dt
    float MaxErrorPct;        // 0.01
    float MaxErrorVPct;       // 0.1
    float BoundaryPFactor;    // 1.0 literal SPlisHSPlasH boundary term
    float ViscAlpha;          // Monaghan alpha (0 = off)
    float Pad0;
    float3 Gravity;
    float Pad1;
};

StructuredBuffer<float4> Pos            : register(t0); // xyz, w = mass
StructuredBuffer<float4> Vel            : register(t1); // xyz
StructuredBuffer<float4> Vol            : register(t2); // x = volume (h^3)
StructuredBuffer<float4> BoundaryPosVol : register(t3); // xyz, w = boundary volume
StructuredBuffer<uint>   NeighborOffset : register(t4); // N+1
StructuredBuffer<uint>   NeighborIds    : register(t5);
StructuredBuffer<uint>   BOffset        : register(t6); // N+1
StructuredBuffer<uint>   BIds           : register(t7);
StructuredBuffer<uint>   NeighborCount  : register(t8);

RWStructuredBuffer<float>  RhoOut       : register(u0);
RWStructuredBuffer<float>  Factor       : register(u1);
RWStructuredBuffer<float>  Delta        : register(u2);
RWStructuredBuffer<float>  PressureRho2 : register(u3); // pressure-like specific pressure (m^2/s^2)
RWStructuredBuffer<float4> Accel        : register(u4);
RWStructuredBuffer<float>  AijPj        : register(u5);
RWStructuredBuffer<float>  DensityAdv   : register(u6);
RWStructuredBuffer<float>  DensityErr   : register(u7); // single-element atomic sum
RWStructuredBuffer<float4> PosOut       : register(u8);
RWStructuredBuffer<float4> VelOut       : register(u9);
RWStructuredBuffer<float4> BoundaryImpulse : register(u10); // atomic accumulation

float CubicW(float r, float h)
{
    if (r < 0.0f || h <= 0.0f) return 0.0f;
    float q = r / h;
    if (q >= 2.0f) return 0.0f;
    float sig = 1.0f / (3.14159265358979323846f * h * h * h);
    if (q <= 1.0f) return sig * (1.0f - 1.5f * q * q + 0.75f * q * q * q);
    float d = 2.0f - q;
    return sig * 0.25f * d * d * d;
}

float3 CubicGrad(float3 diff, float h)
{
    float r2 = dot(diff, diff);
    float r = sqrt(r2);
    if (r <= 1e-7f || h <= 0.0f) return float3(0, 0, 0);
    float q = r / h;
    if (q >= 2.0f) return float3(0, 0, 0);
    float h4 = h * h * h * h;
    float radial;
    if (q <= 1.0f) radial = (-3.0f * q + 2.25f * q * q) / (3.14159265358979323846f * h4 * r);
    else { float d = 2.0f - q; radial = (-0.75f * d * d) / (3.14159265358979323846f * h4 * r); }
    return diff * radial;
}

// Pass 1: density, DFSPH factor, neighbor count guard. One thread per fluid particle.
[numthreads(64, 1, 1)]
void CSDensityFactor(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz;
    float mi = Pos[i].w;
    float Vi = Vol[i].x;
    float rho = mi * CubicW(0.0f, H);
    float g2sum = 0.0f;
    float3 gsum = float3(0, 0, 0);
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        float3 d = xi - Pos[j].xyz;
        float r = length(d);
        rho += Pos[j].w * CubicW(r, H);
        float3 vg = CubicGrad(d, H) * Vol[j].x;
        g2sum += dot(vg, vg);
        gsum += vg;
    }
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        float3 d = xi - BoundaryPosVol[b].xyz;
        rho += Rho0 * BoundaryPosVol[b].w * CubicW(length(d), H);
        gsum += CubicGrad(d, H) * (BoundaryPFactor * BoundaryPosVol[b].w);
    }
    RhoOut[i] = rho;
    float diag = g2sum + dot(gsum, gsum);
    Factor[i] = (diag > 1e-20f) ? 1.0f / diag : 0.0f;
}

// Pass 2: delta_i = V_i sum_f (v_i-v_j).grad + sum_b V_b v_i.grad (1/s)
// (used both for divergence solve and constant-density solve)
[numthreads(64, 1, 1)]
void CSDelta(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz;
    float3 vi = Vel[i].xyz;
    float sum = 0.0f;
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        sum += dot(vi - Vel[j].xyz, CubicGrad(xi - Pos[j].xyz, H));
    }
    float delta = Vol[i].x * sum;
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        delta += BoundaryPosVol[b].w * dot(vi, CubicGrad(xi - BoundaryPosVol[b].xyz, H));
    }
    Delta[i] = delta;
}

// Pass 3: pressure acceleration from PressureRho2 (pvec) using CSR gather.
[numthreads(64, 1, 1)]
void CSPressureAccel(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz;
    float pi = PressureRho2[i];
    float3 a = float3(0, 0, 0);
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        float3 d = xi - Pos[j].xyz;
        float psum = pi + PressureRho2[j];
        a -= CubicGrad(d, H) * (Vol[j].x * psum);
    }
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        float3 d = xi - BoundaryPosVol[b].xyz;
        a -= CubicGrad(d, H) * (BoundaryPFactor * BoundaryPosVol[b].w * pi);
    }
    Accel[i] = float4(a, 0.0f);
}

// Pass 4: (A p)_i = V_i sum_f (a_i - a_j).gradW + sum_b V_b a_i.gradW
[numthreads(64, 1, 1)]
void CSAijPj(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 xi = Pos[i].xyz;
    float3 ai = Accel[i].xyz;
    float sum = 0.0f;
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        sum += dot(ai - Accel[j].xyz, CubicGrad(xi - Pos[j].xyz, H));
    }
    float val = Vol[i].x * sum;
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        val += BoundaryPosVol[b].w * dot(ai, CubicGrad(xi - BoundaryPosVol[b].xyz, H));
    }
    AijPj[i] = val;
}

// Pass 5: Jacobi pressure update for the constant-density solve.
// DensityAdv[i] = rho/rho0 + Dt * Delta[i]; s = 1 - DensityAdv;
// resid = min(s - Dt^2 * AijPj, 0); p = max(p - 0.5 * (s - Dt^2*AijPj) * Factor/Dt^2, 0)
[numthreads(64, 1, 1)]
void CSPressureJacobiStep(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float factorP = Factor[i] / (Dt * Dt);
    float s0 = 1.0f - DensityAdv[i];
    float aij = AijPj[i] * Dt * Dt;
    float p = max(PressureRho2[i] - 0.5f * (s0 - aij) * factorP, 0.0f);
    PressureRho2[i] = p;
    float resid = min(s0 - aij, 0.0f);
    // atomic accumulate across particles; host clears DensityErr[0] before dispatch
    InterlockedAdd(DensityErr[0], -Rho0 * resid);
}

// Pass 6: divergence Jacobi update. DensityAdv holds max(Delta,0) (deficient particles
// zeroed on host or in CSInitDivergence); scale factor = Factor/Dt; resid in 1/s.
[numthreads(64, 1, 1)]
void CSDivergenceJacobiStep(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float factorV = Factor[i] / Dt;
    float aij = AijPj[i] * Dt;
    float s = -DensityAdv[i];
    float resid = min(s - aij, 0.0f);
    if (NeighborCount[i] < 20) resid = 0.0f;
    PressureRho2[i] = max(PressureRho2[i] - 0.5f * resid * factorV, 0.0f);
    InterlockedAdd(DensityErr[0], -Rho0 * resid);
}

// Pass 7: init constant-density solve (no warm start): s0 = 1 - rho/rho0 - Dt*Delta
[numthreads(64, 1, 1)]
void CSInitDensitySolve(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float adv = RhoOut[i] / Rho0 + Dt * Delta[i];
    DensityAdv[i] = adv;
    float s0 = 1.0f - adv;
    PressureRho2[i] = -min(s0, 0.0f) * (Factor[i] / (Dt * Dt));
}

// Pass 8: final velocity update from pressure + boundary impulse ledger (per particle)
[numthreads(64, 1, 1)]
void CSApplyPressureVelocity(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    float3 v = Vel[i].xyz + Dt * Accel[i].xyz;
    VelOut[i] = float4(v, 0.0f);
    // boundary reaction impulse on boundary particles (bookkeeping, no motion for static walls)
    float3 xi = Pos[i].xyz;
    float3 ab = float3(0, 0, 0);
    for (uint k = BOffset[i]; k < BOffset[i + 1]; ++k)
    {
        uint b = BIds[k];
        float3 d = xi - BoundaryPosVol[b].xyz;
        ab -= CubicGrad(d, H) * (BoundaryPFactor * BoundaryPosVol[b].w * PressureRho2[i]);
    }
    float m = Pos[i].w;
    InterlockedAdd(BoundaryImpulse[0].x, -m * ab.x * Dt);
    InterlockedAdd(BoundaryImpulse[0].y, -m * ab.y * Dt);
    InterlockedAdd(BoundaryImpulse[0].z, -m * ab.z * Dt);
}

// Pass 9: integrate positions (double-buffered)
[numthreads(64, 1, 1)]
void CSIntegratePositions(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    PosOut[i] = float4(Pos[i].xyz + VelOut[i].xyz * Dt, Pos[i].w);
}

// Optional pass: Monaghan artificial viscosity (non-pressure force, applied before the
// constant-density solve). Pair force Fi = -m_i m_j Pi gradW, Fi -> i, -Fi -> j.
StructuredBuffer<float> DeltaVisc : register(t9);
RWStructuredBuffer<float4> ViscAccel : register(u11);
[numthreads(64, 1, 1)]
void CSMonaghanViscosity(uint3 id : SV_DispatchThreadID)
{
    uint i = id.x;
    if (i >= NumFluid) return;
    if (ViscAlpha <= 0.0f) { ViscAccel[i] = float4(0, 0, 0, 0); return; }
    float3 xi = Pos[i].xyz;
    float3 vi = Vel[i].xyz;
    float3 a = float3(0, 0, 0);
    for (uint k = NeighborOffset[i]; k < NeighborOffset[i + 1]; ++k)
    {
        uint j = NeighborIds[k];
        float3 d = xi - Pos[j].xyz;
        float r2 = dot(d, d);
        float r = sqrt(r2);
        float hh = 2.0f * H;
        if (r <= 1e-7f || r2 >= hh * hh) continue;
        float vdotr = dot(vi - Vel[j].xyz, d);
        if (vdotr >= 0.0f) continue;
        // lab-compatible c(rho) scaling; production host supplies per-particle sound speed
        float c = sqrt(2000.0f * 7.0f / Rho0 * pow(max(RhoOut[i], 1e-6f) / Rho0, 3.0f));
        float cbar = c; // symmetric neighbour c approximated from i; host variant averages pair
        float rhobar = 0.5f * (RhoOut[i] + RhoOut[j]);
        float eps2 = 0.0001f * hh * hh;
        float pi = -ViscAlpha * cbar * hh * vdotr / max(rhobar * (r2 + eps2), 1e-20f);
        float3 grad = CubicGrad(d, H);
        float mj = Pos[j].w;
        a -= grad * (mj * pi); // F_i/m_i
    }
    ViscAccel[i] = float4(a, 0.0f);
}
