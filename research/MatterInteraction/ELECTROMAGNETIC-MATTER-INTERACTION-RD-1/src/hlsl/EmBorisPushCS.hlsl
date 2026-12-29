// ELECTROMAGNETIC-MATTER-INTERACTION-RD-1 — D3D12 HLSL compute candidate (NOT compiled, GPU_NOT_MEASURED).
// Boris particle pusher over structured particle SoA buffers in uniform/local E,B fields.
// Real algorithm matching Python/C++ E06 model; deterministic ordering by particle index.

cbuffer EmBorisParams : register(b0)
{
    uint  ParticleCount;
    float Dt;           // [s]
    float ChargeC;      // [C]
    float MassKg;       // [kg]
    float3 ElectricVPerM;
    float  Reserved0;
    float3 MagneticT;
    float  Reserved1;
};

StructuredBuffer<float3> PositionIn  : register(t0); // [m]
StructuredBuffer<float3> VelocityIn  : register(t1); // [m/s]
RWStructuredBuffer<float3> PositionOut : register(u0);
RWStructuredBuffer<float3> VelocityOut : register(u1);
RWStructuredBuffer<float>  EnergyOut   : register(u2); // kinetic energy [J]

[numthreads(64, 1, 1)]
void CSMain(uint3 DispatchId : SV_DispatchThreadID)
{
    const uint i = DispatchId.x;
    if (i >= ParticleCount)
        return;

    const float3 x = PositionIn[i];
    const float3 v = VelocityIn[i];
    if (any(isnan(x)) || any(isinf(x)) || any(isnan(v)) || any(isinf(v)))
    {
        PositionOut[i] = x;
        VelocityOut[i] = v;
        EnergyOut[i] = 0.0f;
        return;
    }

    const float qom = ChargeC / MassKg;
    const float3 vMinus = v + (0.5f * Dt * qom) * ElectricVPerM;
    const float3 t = (0.5f * Dt * qom) * MagneticT;
    const float t2 = dot(t, t);
    const float3 vPrime = vMinus + cross(vMinus, t);
    const float3 vPlus = vMinus + cross(vPrime, (2.0f / (1.0f + t2)) * t);
    const float3 vNew = vPlus + (0.5f * Dt * qom) * ElectricVPerM;
    const float3 xNew = x + Dt * vNew;

    // finite guard: reject non-finite update, keep previous state
    if (any(isnan(vNew)) || any(isinf(vNew)) || any(isnan(xNew)) || any(isinf(xNew)))
    {
        PositionOut[i] = x;
        VelocityOut[i] = v;
        EnergyOut[i] = 0.0f;
        return;
    }
    PositionOut[i] = xNew;
    VelocityOut[i] = vNew;
    EnergyOut[i] = 0.5f * MassKg * dot(vNew, vNew);
}
