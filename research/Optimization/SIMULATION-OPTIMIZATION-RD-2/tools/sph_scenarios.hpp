// SIMULATION-OPTIMIZATION-RD-2: deterministic benchmark scenarios.
#pragma once
#include "sph_baseline.hpp"
#include "sph_csr.hpp"
#include "sph_verlet.hpp"
#include <string>

namespace SphModel
{
struct LayoutSpec { std::string Name; int32 N; int32 Layout; float Dt; };

inline void FillLayout(BaselineCore& C, int32 N, int32 Layout)
{
    for (int32 I = 0; I < N; ++I)
    {
        const int32 J = Layout == 1 ? I % 32 : I;
        Vec3 X(2.0 * (J % 16), 2.0 * ((J / 16) % 16), 2.0 * (J / 256));
        if (Layout == 1) X.X += 60.0 * (I / 32);
        if (Layout == 3) X = Vec3(0, 0, 0);
        const float Dx = (Layout == 2 && I % 7 == 0) ? 4.f : 2.f;
        C.AddLatticeGrain(X, Vec3(I % 5, 0, 0), Dx);
    }
}

inline void FillLayout(CsrCore& C, int32 N, int32 Layout)
{
    for (int32 I = 0; I < N; ++I)
    {
        const int32 J = Layout == 1 ? I % 32 : I;
        Vec3 X(2.0 * (J % 16), 2.0 * ((J / 16) % 16), 2.0 * (J / 256));
        if (Layout == 1) X.X += 60.0 * (I / 32);
        if (Layout == 3) X = Vec3(0, 0, 0);
        const float Dx = (Layout == 2 && I % 7 == 0) ? 4.f : 2.f;
        C.AddLatticeGrain(X, Vec3(I % 5, 0, 0), Dx);
    }
    C.Grid = CsrGrid();
    C.bCacheValid = false;
}

inline void FillLayout(VerletCore& C, int32 N, int32 Layout)
{
    for (int32 I = 0; I < N; ++I)
    {
        const int32 J = Layout == 1 ? I % 32 : I;
        Vec3 X(2.0 * (J % 16), 2.0 * ((J / 16) % 16), 2.0 * (J / 256));
        if (Layout == 1) X.X += 60.0 * (I / 32);
        if (Layout == 3) X = Vec3(0, 0, 0);
        const float Dx = (Layout == 2 && I % 7 == 0) ? 4.f : 2.f;
        C.AddLatticeGrain(X, Vec3(I % 5, 0, 0), Dx);
    }
    C.Grid = CsrGrid();
    C.bListValid = false;
}

inline int SideFor(int32 N)
{
    int S = 1;
    while (S * S * S < N) ++S;
    return S;
}

template <class Core>
inline void FillDynamic(Core& C, int32 N, double VelAmp, double Gravity, int32 Seed, float StiffnessPa = 2000.f)
{
    const int32 S = SideFor(N);
    C.P.GravityCmS2 = static_cast<float>(Gravity);
    C.P.RestDensityKgM3 = 1000.f;
    C.P.StiffnessPa = StiffnessPa;
    int32 I = 0;
    for (int32 Z = 0; Z < S && I < N; ++Z)
    for (int32 Y = 0; Y < S && I < N; ++Y)
    for (int32 X = 0; X < S && I < N; ++X, ++I)
    {
        const double A = 0.37 * I + 0.11 * Seed;
        Vec3 V(VelAmp * std::sin(A), VelAmp * std::sin(1.3 * A + 0.7), VelAmp * std::sin(2.1 * A + 1.9));
        C.AddLatticeGrain(Vec3(2.0 * X + 10.0, 2.0 * Y + 10.0, 2.0 * Z + 10.0), V, 2.f);
    }
    C.P.FixedDtS = 1.f / 60.f;
    Box B; B.Valid = true;
    B.Min = Vec3(-50, -50, -500); B.Max = Vec3(S * 2.0 + 70, S * 2.0 + 70, 2000);
    C.SetBoundary(B);
}

// Run frames through public Step (CFL substeps internal), compare exact state
// every frame. Returns frames run; diffFrame = first mismatch frame or -1.
template <class A, class B>
inline int CompareFrames(A& Ref, B& Opt, int32 Frames, float Dt, bool& bParity, int& DiffFrame)
{
    bParity = true; DiffFrame = -1;
    for (int32 F = 0; F < Frames; ++F)
    {
        Ref.Step(Dt);
        Opt.Step(Dt);
        if (FirstStateDiff(Ref.Particles, Opt.Particles) != -1)
        {
            bParity = false; DiffFrame = F; return F + 1;
        }
        if (HashState(Ref.Particles) != HashState(Opt.Particles)) { bParity = false; DiffFrame = F; return F + 1; }
    }
    return Frames;
}

inline void CopyParticles(const std::vector<Particle>& Src, BaselineCore& Dst)
{
    Dst.Particles = Src;
    Dst.bHasBoundary = false;
}
inline void CopyParticles(const std::vector<Particle>& Src, CsrCore& Dst)
{
    Dst.Particles = Src; Dst.bCacheValid = false;
}
inline void CopyParticles(const std::vector<Particle>& Src, VerletCore& Dst)
{
    Dst.Particles = Src; Dst.bListValid = false;
}
}
