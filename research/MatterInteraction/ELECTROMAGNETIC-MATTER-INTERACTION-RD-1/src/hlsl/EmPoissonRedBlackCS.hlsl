// ELECTROMAGNETIC-MATTER-INTERACTION-RD-1 — D3D12 HLSL compute candidate (NOT compiled, GPU_NOT_MEASURED).
// Red-black SOR/Jacobi smoother for a structured 2D conservative electroquasistatic /
// Poisson field patch:  -div(sigma grad phi) = rho  on an N x N cell grid.
// One dispatch handles one parity (Parity cbuffer); red neighbors are black cells so
// reads of the opposite parity are race-free within a pass. Halo tile is loaded into
// groupshared memory before the update; barrier after load only.
// Field buffers are float for GPU bandwidth; FP64 ledger/residual stays on CPU.

cbuffer EmPoissonParams : register(b0)
{
    uint  Width;
    uint  Height;
    uint  Parity;          // 0 = red cells, 1 = black cells
    float Omega;           // SOR relaxation, 0 < Omega < 2
    float H;               // cell size [m]
    float SourceScale;     // domain-specific conversion to (rho/eps0) or manufactured source
    float Reserved0;
    float Reserved1;
};

StructuredBuffer<float>   SigmaCell : register(t0); // conductivity scale [S/m], per cell
StructuredBuffer<float>   RhoSource : register(t1); // source term, per cell (already scaled)
RWStructuredBuffer<float> Potential : register(u0); // phi [V], current iterate
RWStructuredBuffer<float> Residual  : register(u1); // per-cell residual for convergence check

groupshared float Tile[18][18]; // 16x16 tile + 1-cell halo

[numthreads(16, 16, 1)]
void CSMain(uint3 GroupId : SV_GroupID, uint3 GroupThread : SV_GroupThreadID, uint3 DispatchId : SV_DispatchThreadID)
{
    const int gx = (int)GroupThread.x;
    const int gy = (int)GroupThread.y;
    const int baseX = (int)GroupId.x * 16;
    const int baseY = (int)GroupId.y * 16;

    // cooperative halo load with clamp boundary (Dirichlet mask can replace clamp)
    const int lx = clamp(baseX + gx - 1, 0, (int)Width - 1);
    const int ly = clamp(baseY + gy - 1, 0, (int)Height - 1);
    Tile[gy][gx] = Potential[ly * Width + lx];
    GroupMemoryBarrierWithGroupSync();

    const uint x = DispatchId.x;
    const uint y = DispatchId.y;
    if (x >= Width || y >= Height)
        return;
    if (((x + y) & 1u) != Parity)
        return;

    const uint idx = y * Width + x;
    const int xm = max((int)x - 1, 0);
    const int xp = min((int)x + 1, (int)Width - 1);
    const int ym = max((int)y - 1, 0);
    const int yp = min((int)y + 1, (int)Height - 1);

    auto Harm = [](float a, float b) { return (a + b) > 1e-30f ? 2.0f * a * b / (a + b) : 0.0f; };
    const float sC = SigmaCell[idx];
    const float gW = Harm(sC, SigmaCell[y * Width + xm]);
    const float gE = Harm(sC, SigmaCell[y * Width + xp]);
    const float gS = Harm(sC, SigmaCell[ym * Width + x]);
    const float gN = Harm(sC, SigmaCell[yp * Width + x]);
    const float diag = gW + gE + gS + gN;
    const float invH2 = 1.0f / (H * H);
    const float src = RhoSource[idx] * SourceScale * invH2;

    // neighbors from tile halo (opposite parity, not written in this pass)
    const float phiW = Tile[gy + 1][gx];
    const float phiE = Tile[gy + 1][gx + 2];
    const float phiS = Tile[gy][gx + 1];
    const float phiN = Tile[gy + 2][gx + 1];

    float phiNew = Potential[idx];
    if (diag > 1e-30f)
    {
        const float sum = gW * phiW + gE * phiE + gS * phiS + gN * phiN;
        const float phiJacobi = (sum + src) / diag;
        phiNew = (1.0f - Omega) * Potential[idx] + Omega * phiJacobi;
    }
    if (!isfinite(phiNew))
        phiNew = Potential[idx];
    Potential[idx] = phiNew;

    const float sumAll = gW * phiW + gE * phiE + gS * phiS + gN * phiN;
    Residual[idx] = diag * phiNew - sumAll - src;
}
