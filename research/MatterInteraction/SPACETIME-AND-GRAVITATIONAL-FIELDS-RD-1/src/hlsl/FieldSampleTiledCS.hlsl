// FieldSampleTiledCS.hlsl — SOURCE/DESIGN ONLY (GATE F/G). NOT compiled, GPU_NOT_MEASURED.
// GPU is only a candidate for batched field sampling (query points x analytic primitives);
// it is NOT a GPU physics solver and must never own the authoritative ledger.
// D3D12 usage sketch:
//   root constants: NumQueries, NumPrimitives, bWantGradient
//   t0: StructuredBuffer<FFieldPrimitive>  (32 bytes each)
//   u0: RWStructuredBuffer<FFieldOut>       (5 floats + 1 uint status)
// Dispatch: groups = ceil(NumQueries / 64); thread group (64,1,1).
// Barriers: one UAV barrier between this dispatch and the consumer readback/collision pass.
// Readback: copy output SRV buffer to a READBACK heap; FP64 CPU ledger reconciles work.

struct FFieldPrimitiveGPU
{
    float3 CenterOrAccel; // point: center (m); uniform: acceleration (m/s^2)
    float  Mu;            // point: mu (m^3/s^2); uniform: 0
    float  Softening;     // point: eps > 0 (m); uniform: ignored
    uint   Kind;          // 0 = uniform, 1 = softened point
    float  Pad0;
    float  Pad1;
};

struct FFieldOutGPU
{
    float3 Accel;
    float  Phi;
    float3x3 Tidal; // s^-2
    uint   Status;  // 0 = ok, 1 = non-finite/invalid primitive
};

cbuffer FieldParams : register(b0)
{
    uint NumQueries;
    uint NumPrimitives;
    uint WantGradient;
    uint Pad;
};

StructuredBuffer<FFieldPrimitiveGPU> Primitives : register(t0);
RWStructuredBuffer<FFieldOutGPU> Output : register(u0);

// Shared-memory tile of primitives so each group loads a chunk once.
#define TILE_PRIMS 32
groupshared FFieldPrimitiveGPU SharedPrims[TILE_PRIMS];

[numthreads(64, 1, 1)]
void CSMain(uint3 DispatchThreadId : SV_DispatchThreadID,
            uint3 GroupId : SV_GroupID,
            uint GroupThread : SV_GroupIndex)
{
    const uint QueryIndex = DispatchThreadId.x;
    // Query positions are passed in a second SRV in the full design; layout sketched here.
    // float3 X = QueryPositions[QueryIndex];
    float3 X = float3(0.0, 0.0, 0.0);
    float3 Accel = float3(0.0, 0.0, 0.0);
    float Phi = 0.0;
    float3x3 Tidal = (float3x3)0;
    uint Status = 0;

    // Loop over primitive tiles with a group barrier per tile.
    for (uint Base = 0; Base < NumPrimitives; Base += TILE_PRIMS)
    {
        if (GroupThread < TILE_PRIMS)
        {
            uint Idx = Base + GroupThread;
            if (Idx < NumPrimitives)
            {
                SharedPrims[GroupThread] = Primitives[Idx];
            }
        }
        GroupMemoryBarrierWithGroupSync();

        const uint TileCount = min(TILE_PRIMS, NumPrimitives - Base);
        for (uint k = 0; k < TileCount; ++k)
        {
            const FFieldPrimitiveGPU P = SharedPrims[k];
            if (P.Kind == 0u)
            {
                if (!(isfinite(P.CenterOrAccel.x) && isfinite(P.CenterOrAccel.y) && isfinite(P.CenterOrAccel.z)))
                {
                    Status = 1u;
                    continue;
                }
                Accel += P.CenterOrAccel;
            }
            else
            {
                if (!(P.Softening > 0.0) || !(P.Mu >= 0.0) || !isfinite(P.Mu) ||
                    !isfinite(P.CenterOrAccel.x) || !isfinite(P.CenterOrAccel.y) ||
                    !isfinite(P.CenterOrAccel.z) || !isfinite(P.Softening))
                {
                    Status = 1u;
                    continue;
                }
                const float3 R = X - P.CenterOrAccel;
                const float S = dot(R, R) + P.Softening * P.Softening;
                const float InvSqrt = rsqrt(S);
                const float InvS15 = InvSqrt / S;
                const float InvS25 = InvS15 / S;
                Phi += -P.Mu * InvSqrt;
                Accel += R * (-P.Mu * InvS15);
                if (WantGradient != 0u)
                {
                    // T_ij = -mu [ delta_ij s^-3/2 - 3 R_i R_j s^-5/2 ]
                    const float3x3 Outer = float3x3(
                        R.x * R.x, R.x * R.y, R.x * R.z,
                        R.y * R.x, R.y * R.y, R.y * R.z,
                        R.z * R.x, R.z * R.y, R.z * R.z);
                    Tidal += -P.Mu * ((float3x3)InvS15 - 3.0 * InvS25 * Outer);
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (!(isfinite(Accel.x) && isfinite(Accel.y) && isfinite(Accel.z) && isfinite(Phi)))
    {
        Status = 1u;
    }

    if (QueryIndex < NumQueries)
    {
        FFieldOutGPU O;
        O.Accel = Accel;
        O.Phi = Phi;
        O.Tidal = Tidal;
        O.Status = Status;
        Output[QueryIndex] = O;
    }
}
