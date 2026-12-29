// CL-001 · CPU port of the WaterSph FCore cycle (WaterSphCore.cpp @ 09ca678c).
// No UE, no UObject. Standalone C++17. Mirrors:
//   ComputeDensityPressure / PressureOf (Tait + free-surface clamp)
//   StepForces (poly6 pair pressure, pairwise viscosity, semi-implicit Euler)
//   LiquidStepLimit (CFL acoustic + viscous bound)
//   ResolveCells (X then Y then Z axis order, restitution only for real impacts)
//   TransferBedShear (cloud-in-cell bed film, laminar sink)
//   StepSleep (sleep criteria + residual budgets + SleepToVolume ledger)
//
// Flags: --case <json> --mode {baseline|fix} --out <json> [--trace <csv>]
// The fix is a candidate for Codex, NOT applied to production.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace sphport {

static constexpr float KINDA_SMALL_NUMBER = 1.e-4f;
static constexpr double PI = 3.14159265358979323846;
static constexpr int HARD_PARTICLE_LIMIT = 4096;

struct Params {
    float RestDensityKgM3 = 1000.f;
    float StiffnessPa = 2000.f;
    float PolyGamma = 7.f;
    bool bViscousBed = true;
    float Viscosity = 0.018f;
    float GravityCmS2 = 980.f;
    float FixedDtS = 1.f / 60.f;
    float GrainRadiusNearCm = 2.f;
    int ActiveCapLocal = 512;
    float WakeImpactSpeedCmS = 100.f;
    float BoundaryRestitution = 0.2f;
    float MicroSpeedCmS = 1.f;
    float SleepEnergyJ = 50.f;
    int SleepFramesRequired = 30;
    int SleepCooldownFrames = 60;
    float LatentFusionJPerKg = 350016.f;
};

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(double X, double Y, double Z) : x(X), y(Y), z(Z) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    double SizeSquared() const { return x * x + y * y + z * z; }
    double Size() const { return std::sqrt(SizeSquared()); }
    bool IsZero() const { return x == 0 && y == 0 && z == 0; }
};

struct FParticle {
    Vec3 Pos, Vel;
    float MassKg = 0.f;
    float RadiusCm = 0.f;
    float DensityKgM3 = 1000.f;
    float PressurePa = 0.f;
    float EnergyJ = 0.f;
    double TemperatureK = 293.15;
    int LowEnergyFrames = 0;
    int CooldownFrames = 0;
    uint64_t Id = 0;
};

struct FBox {
    Vec3 Min, Max;
    bool Valid = false;
    bool IsInsideOrOn(const Vec3& P) const {
        return P.x >= Min.x && P.x <= Max.x && P.y >= Min.y && P.y <= Max.y && P.z >= Min.z && P.z <= Max.z;
    }
    Vec3 GetSize() const { return Max - Min; }
};

struct FVolume {
    double MassKg = 0.0;
    float DensityKgM3 = 1000.f;
    float SurfaceZCm = 0.f;
    double TemperatureK = 293.15;
    bool bWellMixed = true;
    bool bFrozen = false;
    bool BoundsValid = false;
};

struct FCoreParams : Params {};

struct Ledger { int SleepToVolume = 0; double SleepMassKg = 0.0; };

struct Core {
    FCoreParams Params;
    FVolume Volume;
    FBox Boundary;
    bool bHasBoundary = false;
    std::vector<FParticle> Particles;
    Ledger LedgerEntries;
    double SleepLossJ = 0, SleepLossP = 0, SleepLossL = 0;
    double BedLossJ = 0, WallLossJ = 0, WallCorrectionJ = 0;
    // CLOUD-LAB-CAMPAIGN-2 additions (extended boundary conditions + audit)
    double GravityX = 0.0;              // cm/s^2 horizontal gravity component (tilted gravity / inclined floor)
    double BodyAccelX = 0.0;            // cm/s^2 external body acceleration along x (wind / slope)
    double BedVelX = 0.0;               // cm/s tangential velocity of the bed (moving belt)
    double BedWorkJ = 0.0;              // work done BY the bed ON the fluid (J)
    double SleptPotentialJ = 0.0, SleptKineticJ = 0.0;
    double AnalyticS = 0.0;             // simulated seconds added by the analytic advance
    int SlowTriggers = 0;
    bool BedDisplace = false;           // analytic advance also moves positions (ux * tau)
    std::map<uint64_t, Vec3> SleptPos;
    std::map<uint64_t, Vec3> SleptVel;
    Vec3 WallImpulse, WallMoment, BedImpulse, BedMoment;
    int PeakSleepCells = 0;
    int LastSubsteps = 0;
    int64_t Refusals = 0;
    uint64_t NextId = 1;
    uint64_t WatchId = 0;
    int Frame = -1;
    bool WatchDump = false;

    // --- fix switches (baseline: all false) ---
    bool FixSleepBudgetReset = false;   // candidate fix: budget window is per-frame, not lifetime
    int WallShearVariant = 0;           // 0 off, 1 no-slip walls (fix), 2 x-walls only, 3 over-damped
    // OPUS-INDEPENDENT-RD-1: physically derived wall closures (see SPH-BOUNDARY-RESEARCH.md)
    double WallC = 2.0;                 // dimensionless closure coefficient
    double WallL = 0.02;                // wall-normal cell length (m)
    bool FixSleepLossPerCell = false;   // candidate fix: budget per simultaneous cell
    bool FixSupportedByPressure = false;

    static float Poly6W(float DistCm, float H) {
        if (DistCm < 0.f || DistCm >= H) return 0.f;
        const float T = 315.f / (64.f * (float)PI * std::pow(H, 9.f));
        const float Q = (H * H - DistCm * DistCm);
        return T * Q * Q * Q;
    }
    static Vec3 Poly6GradW(const Vec3& Diff, float H) {
        const double Dist = Diff.Size();
        if (Dist <= (double)KINDA_SMALL_NUMBER || Dist >= (double)H) return Vec3();
        const float T = -945.f / (32.f * (float)PI * std::pow(H, 9.f));
        const float Q = (float)((double)H * (double)H - Dist * Dist);
        return Diff * (double)(T * Q * Q);
    }
    float PressureOf(float DensityKgM3) const {
        const float Rho = std::max(DensityKgM3, KINDA_SMALL_NUMBER);
        const float R0 = Params.RestDensityKgM3;
        const float GaugePa = Params.StiffnessPa * (std::pow(Rho / R0, Params.PolyGamma) - 1.f);
        const bool FreeSurface = bHasBoundary && Volume.BoundsValid && !Volume.bFrozen;
        return (FreeSurface && GaugePa < 0.f) ? 0.f : GaugePa;
    }
    void ComputeDensityPressure() {
        const int N = (int)Particles.size();
        for (int i = 0; i < N; ++i) {
            FParticle& Pit = Particles[i];
            const float H = 2.f * Pit.RadiusCm;
            float Rho = Pit.MassKg * Poly6W(0.f, H);
            for (int j = 0; j < N; ++j) {
                if (j == i) continue;
                const FParticle& Pj = Particles[j];
                const float Distance = (float)(Pit.Pos - Pj.Pos).Size();
                Rho += Pj.MassKg * Poly6W(Distance, 2.f * Pj.RadiusCm);
            }
            Pit.DensityKgM3 = Rho * 1e6f;
            Pit.PressurePa = PressureOf(Pit.DensityKgM3);
        }
    }
    double LiquidStepLimit() const {
        const double Rho0 = Params.RestDensityKgM3;
        if (!(Rho0 > 0. && Params.PolyGamma > 0.f && Params.StiffnessPa > 0.f && Params.Viscosity >= 0.f)) return 0.;
        double H = 1.7976931348623157e308, V = 0., Rho = Rho0;
        for (const auto& P : Particles) {
            if (!(P.RadiusCm > 0.f && P.DensityKgM3 > 0.f) || !std::isfinite(P.PressurePa)) return 0.;
            H = std::min(H, .02 * P.RadiusCm);
            V = std::max(V, .01 * P.Vel.Size());
            Rho = std::max(Rho, (double)P.DensityKgM3);
        }
        const double Sound = std::sqrt((double)Params.StiffnessPa * Params.PolyGamma / Rho0 *
                                       std::pow(Rho / Rho0, Params.PolyGamma - 1.0));
        if (!(Sound > 0.) || !std::isfinite(Sound) || Particles.empty()) return 0.;
        const double Nu = Params.Viscosity / Rho0;
        const double Acoustic = .4 * H / std::max(Sound, V);
        return Nu > 0. ? std::min(Acoustic, .125 * H * H / Nu) : Acoustic;
    }
    void StepForces(float DtS) {
        const int N = (int)Particles.size();
        std::vector<Vec3> Accel(N);
        for (int i = 0; i < N; ++i) Accel[i] = Vec3(GravityX + BodyAccelX, 0.f, -Params.GravityCmS2);
        for (int i = 0; i < N; ++i) {
            const FParticle& Pit = Particles[i];
            const float H = 2.f * Pit.RadiusCm;
            for (int j = 0; j < N; ++j) {
                if (j <= i) continue;
                const FParticle& Pj = Particles[j];
                const Vec3 Diff = Pit.Pos - Pj.Pos;
                const float Dist = (float)Diff.Size();
                const float Hj = 2.f * Pj.RadiusCm;
                const float PairH = std::max(H, Hj);
                if (!(Dist > KINDA_SMALL_NUMBER && Dist < PairH)) continue;
                const float POverRho = (Pit.PressurePa + Pj.PressurePa) / (Pit.DensityKgM3 * Pj.DensityKgM3) * 1e10f;
                const Vec3 Gradient = Poly6GradW(Diff, PairH);
                if (Pit.MassKg == Pj.MassKg) {
                    const Vec3 Common = Gradient * (double)(Pit.MassKg * POverRho);
                    Accel[i] -= Common;
                    Accel[j] += Common;
                } else if (Pit.MassKg > 0 && Pj.MassKg > 0) {
                    const Vec3 Force = Gradient * ((double)Pit.MassKg * (double)Pj.MassKg * (double)POverRho);
                    Accel[i] -= Force / (double)Pit.MassKg;
                    Accel[j] += Force / (double)Pj.MassKg;
                }
            }
        }
        for (int i = 0; i < N; ++i) {
            for (int j = i + 1; j < N; ++j) {
                const Vec3 Diff = Particles[i].Pos - Particles[j].Pos;
                const float Dist = (float)Diff.Size();
                const float H = 2.f * std::max(Particles[i].RadiusCm, Particles[j].RadiusCm);
                if (Dist < H && Dist > KINDA_SMALL_NUMBER) {
                    const Vec3 Rel = Particles[j].Vel - Particles[i].Vel;
                    const float W = Poly6W(Dist, H);
                    const Vec3 Damp = Rel * (double)(Params.Viscosity * 10.f * W);
                    Accel[i] += Damp / (double)std::max(Particles[i].MassKg, KINDA_SMALL_NUMBER);
                    Accel[j] -= Damp / (double)std::max(Particles[j].MassKg, KINDA_SMALL_NUMBER);
                }
            }
        }
        for (int i = 0; i < N; ++i) {
            FParticle& Pit = Particles[i];
            Pit.Vel += Accel[i] * (double)DtS;
            Pit.Pos += Pit.Vel * (double)DtS;
            Pit.EnergyJ = (float)MechanicalJ(Pit);
        }
    }
    double PotentialJ(const FParticle& C) const {
        return .0001 * C.MassKg * (Params.GravityCmS2 * std::max(0., C.Pos.z)
                                   - GravityX * (C.Pos.x - Boundary.Min.x));
    }
    double MechanicalJ(const FParticle& C) const {
        return .00005 * C.MassKg * C.Vel.SizeSquared() + PotentialJ(C);
    }
    int ResolveCells(double IntegratedS) {
        if (!bHasBoundary) return 0;
        int Hits = 0;
        const float Rest = Params.BoundaryRestitution;
        const float ImpactMin = Params.WakeImpactSpeedCmS;
        auto ResolveAxis = [&](double& PosC, double& VelC, double WallMin, double WallMax, double R) {
            if (PosC < WallMin + R) {
                PosC = WallMin + R;
                if (VelC < 0.) {
                    ++Hits;
                    const double In = -VelC;
                    VelC = (In >= ImpactMin) ? In * Rest : 0.;
                }
            }
            if (PosC > WallMax - R) {
                PosC = WallMax - R;
                if (VelC > 0.) {
                    ++Hits;
                    const double In = VelC;
                    VelC = (In >= ImpactMin) ? -In * Rest : 0.;
                }
            }
        };
        for (FParticle& P : Particles) {
            const Vec3 StartPos = P.Pos, StartVel = P.Vel;
            ResolveAxis(P.Pos.x, P.Vel.x, Boundary.Min.x, Boundary.Max.x, P.RadiusCm);
            ResolveAxis(P.Pos.y, P.Vel.y, Boundary.Min.y, Boundary.Max.y, P.RadiusCm);
            ResolveAxis(P.Pos.z, P.Vel.z, Boundary.Min.z, Boundary.Max.z, P.RadiusCm);
            if (StartPos.x != P.Pos.x || StartPos.y != P.Pos.y || StartPos.z != P.Pos.z) {
                const double M = P.MassKg;
                WallImpulse += (StartVel - P.Vel) * (.01 * M);
                const Vec3 c1(StartPos.y * StartVel.z - StartPos.z * StartVel.y,
                              StartPos.z * StartVel.x - StartPos.x * StartVel.z,
                              StartPos.x * StartVel.y - StartPos.y * StartVel.x);
                const Vec3 c2(P.Pos.y * P.Vel.z - P.Pos.z * P.Vel.y,
                              P.Pos.z * P.Vel.x - P.Pos.x * P.Vel.z,
                              P.Pos.x * P.Vel.y - P.Pos.y * P.Vel.x);
                WallMoment += (c1 - c2) * (.0001 * M);
                const double FreeFall = -double(Params.GravityCmS2) * IntegratedS;
                const double FromZ = StartPos.z - FreeFall * IntegratedS;
                const bool Supported = IntegratedS > 0. && P.Vel.z == 0. && StartVel.z == FreeFall &&
                                       P.Pos.z == Boundary.Min.z + P.RadiusCm &&
                                       std::fabs(FromZ - P.Pos.z) < 1.e-8;
                const double Lost = Supported
                    ? (StartVel.x * StartVel.x + StartVel.y * StartVel.y) - (P.Vel.x * P.Vel.x + P.Vel.y * P.Vel.y)
                    : StartVel.SizeSquared() - P.Vel.SizeSquared();
                WallLossJ += .00005 * M * Lost;
                if (!Supported)
                    WallCorrectionJ += .0001 * M * Params.GravityCmS2 *
                                       (std::max(0., P.Pos.z) - std::max(0., StartPos.z));
            }
            P.EnergyJ = (float)MechanicalJ(P);
        }
        return Hits;
    }
    void TransferBedShear(double Dt) {
        if (!bHasBoundary || !(Dt > 0.) || !(Params.Viscosity > 0.f) || Particles.empty()) return;
        const double Rho = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
        const double Pitch = 2. * Params.GrainRadiusNearCm;
        const Vec3 Span = Boundary.GetSize();
        if (!(Rho > 0. && Pitch > 0. && Span.x > 0. && Span.y > 0.) ||
            std::max(Span.x, Span.y) / Pitch > 1.e8) return;
        const int Nx = std::max(1, (int)std::ceil(Span.x / Pitch));
        const int Ny = std::max(1, (int)std::ceil(Span.y / Pitch));
        const double Dx = Span.x / Nx, Dy = Span.y / Ny;
        const double KgPerM = Rho * Dx * Dy * 1.e-4;
        const double NuDt = double(Params.Viscosity) * Dt / Rho;
        if (!(KgPerM > 0. && NuDt > 0.) || !std::isfinite(KgPerM + NuDt)) return;
        struct Row { int Particle; int Count = 0; int Cell[4]{}; double Weight[4]{}; };
        std::map<std::pair<int, int>, int> BedIndex;
        std::vector<double> BedDepth;
        std::vector<Row> BedRows;
        auto Supported = [this](const FParticle& P) {
            return P.MassKg > 0 && P.RadiusCm > 0 && P.Vel.z == 0. &&
                   P.Pos.z <= Boundary.Min.z + P.RadiusCm && std::isfinite(P.Pos.x + P.Pos.y + P.Pos.z);
        };
        auto Clamp = [](double v, double lo, double hi) { return std::max(lo, std::min(hi, v)); };
        for (int I = 0; I < (int)Particles.size(); ++I) {
            const FParticle& P = Particles[I];
            if (!Supported(P)) continue;
            Row* R = nullptr;
            if (P.Vel.x != 0. || P.Vel.y != 0.) {
                BedRows.push_back(Row{});
                R = &BedRows.back();
                R->Particle = I;
            }
            const double X = Clamp((P.Pos.x - Boundary.Min.x) / Dx - .5, 0., double(Nx - 1));
            const double Y = Clamp((P.Pos.y - Boundary.Min.y) / Dy - .5, 0., double(Ny - 1));
            const int I0 = (int)std::floor(X), J0 = (int)std::floor(Y);
            const double U = X - I0, V = Y - J0;
            auto Visit = [&](int Ix, int Iy, double W) {
                auto Key = std::make_pair(Ix, Iy);
                auto it = BedIndex.find(Key);
                int Slot;
                if (it == BedIndex.end()) {
                    Slot = (int)BedDepth.size();
                    BedIndex[Key] = Slot;
                    BedDepth.push_back(0.);
                } else Slot = it->second;
                BedDepth[Slot] += W * P.MassKg / KgPerM;
                if (R && R->Count < 4) { R->Cell[R->Count] = Slot; R->Weight[R->Count++] = W; }
            };
            Visit(I0, J0, (1. - U) * (1. - V));
            if (U > 0.) Visit(I0 + 1, J0, U * (1. - V));
            if (V > 0.) Visit(I0, J0 + 1, (1. - U) * V);
            if (U > 0. && V > 0.) Visit(I0 + 1, J0 + 1, U * V);
        }
        for (const Row& R : BedRows) {
            FParticle& P = Particles[R.Particle];
            double H = 0.;
            for (int J = 0; J < R.Count; ++J) H += R.Weight[J] * BedDepth[R.Cell[J]];
            if (!(H > 0.) || !std::isfinite(H)) continue;
            const double Factor = std::exp(-3. * NuDt / (H * H));
            const bool WallX = (P.Pos.x == Boundary.Min.x + P.RadiusCm) || (P.Pos.x == Boundary.Max.x - P.RadiusCm);
            const bool WallY = (P.Pos.y == Boundary.Min.y + P.RadiusCm) || (P.Pos.y == Boundary.Max.y - P.RadiusCm);
            // OPUS-INDEPENDENT-RD-1: the wall closure is a SEPARATE factor so that its
            // impulse and energy are booked to the wall, not to the bed.
            double Gx = 1.0, Gy = 1.0;
            if (WallShearVariant == 1 || WallShearVariant == 3) {
                const double WF = (WallShearVariant == 3) ? Factor * Factor : Factor;
                if (WallY) Gx *= WF;
                if (WallX) Gy *= WF;
            } else if (WallShearVariant == 2) {
                if (WallX) Gy *= Factor;
            } else if (WallShearVariant == 10) {
                // OPUS model A: wall-normal cell closure, gamma = C*nu/Delta_x^2 (geometry independent)
                const double WF = std::exp(-WallC * NuDt / (WallL * WallL));
                if (WallY) Gx *= WF;
                if (WallX) Gy *= WF;
            } else if (WallShearVariant == 11) {
                // OPUS model B: wall-distance closure, gamma = C*nu/d^2, d = distance centre->wall plane
                const double dX = std::min(P.Pos.x - Boundary.Min.x, Boundary.Max.x - P.Pos.x) * 0.01;
                const double dY = std::min(P.Pos.y - Boundary.Min.y, Boundary.Max.y - P.Pos.y) * 0.01;
                if (WallY && dY > 0.) Gx *= std::exp(-WallC * NuDt / (dY * dY));
                if (WallX && dX > 0.) Gy *= std::exp(-WallC * NuDt / (dX * dX));
            }
            if (WatchDump && P.Id == WatchId)
                fprintf(stderr, "watch frame=%d id=%llu H_m=%.6f factor=%.8f v=(%.5f,%.5f,%.5f) cells=%d\n",
                        Frame, (unsigned long long)P.Id, H, Factor, P.Vel.x, P.Vel.y, P.Vel.z, R.Count);
            const Vec3 Before(P.Vel.x, P.Vel.y, 0.);
            // CLOUD-LAB-CAMPAIGN-2: bed closure towards the bed velocity (moving belt).
            // v' = v_b + (v - v_b) * F  ->  v_b = 0 reproduces the baseline exactly.
            P.Vel.x = BedVelX + (P.Vel.x - BedVelX) * Factor;
            P.Vel.y = P.Vel.y * Factor;
            const Vec3 Mid(P.Vel.x, P.Vel.y, 0.);
            P.Vel.x *= Gx;
            P.Vel.y *= Gy;
            const Vec3 After(P.Vel.x, P.Vel.y, 0.);
            const Vec3 BedReact = (Before - Mid) * (.01 * P.MassKg);
            if (BedVelX != 0.0) {
                const double dvx = Before.x - BedVelX, dvy = Before.y;
                const double heat = .00005 * P.MassKg * (1. - Factor * Factor) * (dvx * dvx + dvy * dvy);
                const double dK = .00005 * P.MassKg * (Mid.SizeSquared() - Before.SizeSquared());
                BedWorkJ += dK + heat;   // work delivered by the bed to the fluid
            }
            if (BedDisplace) {
                // exact displacement of the linear decay:
                //   dx = v0 * tau * (1 - exp(-dt/tau)),  tau = H^2/(3 nu)
                const double nu = (double)Params.Viscosity / Rho;
                if (nu > 0.) {
                    const double slope = H * H * (1. - Factor) / (3. * nu);
                    P.Pos.x += (Before.x - BedVelX) * slope;
                    P.Pos.y += Before.y * slope;
                }
            }
            const Vec3 WallReact = (Mid - After) * (.01 * P.MassKg);
            BedImpulse += BedReact;
            BedMoment += Vec3(P.Pos.y * BedReact.z - P.Pos.z * BedReact.y,
                              P.Pos.z * BedReact.x - P.Pos.x * BedReact.z,
                              P.Pos.x * BedReact.y - P.Pos.y * BedReact.x);
            BedLossJ += .00005 * P.MassKg * (Before.SizeSquared() - Mid.SizeSquared());
            WallImpulse += WallReact;
            WallMoment += Vec3(P.Pos.y * WallReact.z - P.Pos.z * WallReact.y,
                               P.Pos.z * WallReact.x - P.Pos.x * WallReact.z,
                               P.Pos.x * WallReact.y - P.Pos.y * WallReact.x);
            WallLossJ += .00005 * P.MassKg * (Mid.SizeSquared() - After.SizeSquared());
            P.EnergyJ = (float)(.00005 * P.MassKg * P.Vel.SizeSquared() +
                                .0001 * P.MassKg * Params.GravityCmS2 * std::max(P.Pos.z, 0.));
        }
    }
    struct SleepRefusal { uint64_t Id; std::string Reason; };
    std::vector<SleepRefusal> LastRefusals;

    void StepSleep(float DtS) {
        PeakSleepCells = std::max(PeakSleepCells, std::min((int)Particles.size(), HARD_PARTICLE_LIMIT));
        LastRefusals.clear();
        std::vector<int> Retired;
        const int N = (int)Particles.size();
        for (int i = N - 1; i >= 0; --i) {
            FParticle& P = Particles[i];
            if (P.CooldownFrames > 0) { --P.CooldownFrames; }
            if (P.CooldownFrames == 0) {
                if (P.EnergyJ < Params.SleepEnergyJ && P.Vel.Size() < Params.MicroSpeedCmS) {
                    if (++P.LowEnergyFrames >= Params.SleepFramesRequired) {
                        const Vec3 Impulse = P.Vel * (.01 * P.MassKg);
                        const double K = .00005 * P.MassKg * P.Vel.SizeSquared();
                        const Vec3 Moment(P.Pos.y * Impulse.z - P.Pos.z * Impulse.y,
                                          P.Pos.z * Impulse.x - P.Pos.x * Impulse.z,
                                          P.Pos.x * Impulse.y - P.Pos.y * Impulse.x);
                        const double L = Moment.Size();
                        const bool ToBed = bHasBoundary && Params.bViscousBed && Params.Viscosity > 0.f &&
                            !Volume.bFrozen && DtS > 0.f && P.MassKg > 0.f && P.RadiusCm > 0.f &&
                            P.Vel.z == 0. && P.Pos.z == Boundary.Min.z + P.RadiusCm &&
                            Boundary.IsInsideOrOn(P.Pos);
                        const double ResidualK = ToBed ? 0. : K;
                        const double ResidualP = ToBed ? 0. : Impulse.Size();
                        const double ResidualL = ToBed ? 0. : L;
                        if (!std::isfinite(K + L) || ResidualK > 1.e-6 || ResidualP > 1.e-4 || ResidualL > 1.e-4 ||
                            SleepLossJ + ResidualK > PeakSleepCells * 1.e-6 ||
                            SleepLossP + ResidualP > PeakSleepCells * 1.e-4 ||
                            SleepLossL + ResidualL > PeakSleepCells * 1.e-4) {
                            P.LowEnergyFrames = 0;
                            LastRefusals.push_back({P.Id, "sleep_residual_budget"});
                            continue;
                        }
                        if (!Volume.bFrozen && P.TemperatureK != Volume.TemperatureK) {
                            const double Tm = P.TemperatureK, Tv = Volume.TemperatureK;
                            const auto Liquid = [](double Kk) { return Kk > 273.15 && Kk < 373.15; };
                            if (!Volume.bWellMixed || !Liquid(Tm) || (Volume.MassKg > 0. && !Liquid(Tv))) {
                                P.LowEnergyFrames = 0;
                                LastRefusals.push_back({P.Id, "temperature_mixing_refused"});
                                continue;
                            }
                            Volume.TemperatureK = Volume.MassKg > 0.
                                ? Volume.TemperatureK + (P.TemperatureK - Volume.TemperatureK) *
                                    (P.MassKg / (Volume.MassKg + P.MassKg))
                                : P.TemperatureK;
                        }
                        SleptPotentialJ += PotentialJ(P);
                        SleptKineticJ += .00005 * P.MassKg * P.Vel.SizeSquared();
                        SleptPos[P.Id] = P.Pos;
                        SleptVel[P.Id] = P.Vel;
                        if (ToBed) { BedImpulse += Impulse; BedMoment += Moment; BedLossJ += K; }
                        else { SleepLossJ += K; SleepLossP += Impulse.Size(); SleepLossL += L; }
                        LedgerEntries.SleepToVolume += 1;
                        LedgerEntries.SleepMassKg += P.MassKg;
                        Volume.MassKg += P.MassKg;
                        Retired.push_back(i);
                    }
                } else {
                    P.LowEnergyFrames = 0;
                }
            }
        }
        if (!Retired.empty()) {
            int Skip = (int)Retired.size() - 1;
            int Write = Retired[Skip];
            for (int Read = Write; Read < N; ++Read) {
                if (Skip >= 0 && Read == Retired[Skip]) { --Skip; continue; }
                Particles[Write++] = Particles[Read];
            }
            Particles.resize(Write);
        }
    }
    void Step(float DtS) {
        if (!(DtS > 0.f) || !std::isfinite(DtS)) return;
        ComputeDensityPressure();
        LastSubsteps = 0;
        double Remaining = DtS;
        while (Remaining > 0. && !Particles.empty()) {
            const double Limit = LiquidStepLimit();
            if (!(Limit > 0.) || !std::isfinite(Limit)) { ++Refusals; return; }
            const double Divisions = std::ceil(Remaining / Limit);
            float DtSub = (float)(Remaining / Divisions);
            if ((double)DtSub > Limit) DtSub = std::nextafter(DtSub, 0.f);
            if (!(DtSub > 0.f) || Remaining - (double)DtSub == Remaining) { ++Refusals; return; }
            Remaining -= (double)DtSub;
            ++LastSubsteps;
            StepForces(DtSub);
            ResolveCells((double)DtSub);
            if (Params.bViscousBed) TransferBedShear((double)DtSub);
            if (Remaining > 0.) ComputeDensityPressure();
        }
        StepSleep(DtS);
    }
    uint64_t AddLatticeGrain(const Vec3& Pos, const Vec3& Vel, float DxCm) {
        const float Rho0 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
        const float M = Rho0 * DxCm * DxCm * DxCm * 1e-6f;
        if ((int)Particles.size() >= HARD_PARTICLE_LIMIT) { ++Refusals; return 0; }
        FParticle P;
        P.Pos = Pos;
        P.Vel = Vel;
        P.MassKg = M;
        P.RadiusCm = Params.GrainRadiusNearCm;
        P.DensityKgM3 = Volume.DensityKgM3 > 0.f ? Volume.DensityKgM3 : Params.RestDensityKgM3;
        P.PressurePa = 0.f;
        P.EnergyJ = 0.5f * M * (float)Vel.SizeSquared() / 10000.f;
        P.TemperatureK = Volume.TemperatureK > 0.f ? Volume.TemperatureK : 293.15;
        P.Id = NextId++;
        P.RadiusCm = DxCm;
        Particles.push_back(P);
        return P.Id;
    }
};

}  // namespace sphport

// ------------------------------- JSON input --------------------------------
// Tiny parser sufficient for the case.json fixtures (numbers, nested arrays, strings).
namespace mini {
struct J {
    enum T { NUL, NUM, BOOL, STR, ARR, OBJ } t = NUL;
    double num = 0;
    bool b = false;
    std::string s;
    std::vector<J> arr;
    std::map<std::string, J> obj;
    double get(const std::string& k, double def) const {
        auto it = obj.find(k);
        return it == obj.end() ? def : it->second.num;
    }
    const J* at(const std::string& k) const { auto it = obj.find(k); return it == obj.end() ? nullptr : &it->second; }
};
static void SkipWs(const std::string& s, size_t& i) { while (i < s.size() && isspace((unsigned char)s[i])) ++i; }
static J Parse(const std::string& s, size_t& i) {
    SkipWs(s, i);
    J v;
    if (s[i] == '{') {
        v.t = J::OBJ; ++i; SkipWs(s, i);
        if (s[i] == '}') { ++i; return v; }
        while (true) {
            SkipWs(s, i);
            ++i;  // opening quote
            size_t a = i; while (s[i] != '"') ++i; std::string key = s.substr(a, i - a); ++i;
            SkipWs(s, i); if (s[i] == ':') ++i;
            v.obj[key] = Parse(s, i);
            SkipWs(s, i);
            if (s[i] == ',') { ++i; continue; }
            if (s[i] == '}') { ++i; break; }
        }
    } else if (s[i] == '[') {
        v.t = J::ARR; ++i; SkipWs(s, i);
        if (s[i] == ']') { ++i; return v; }
        while (true) {
            v.arr.push_back(Parse(s, i));
            SkipWs(s, i);
            if (s[i] == ',') { ++i; continue; }
            if (s[i] == ']') { ++i; break; }
        }
    } else if (s[i] == '"') {
        v.t = J::STR; size_t a = i + 1; ++i; while (s[i] != '"') ++i; v.s = s.substr(a, i - a); ++i;
    } else if (s.compare(i, 4, "true") == 0) { v.t = J::BOOL; v.b = true; i += 4; }
    else if (s.compare(i, 5, "false") == 0) { v.t = J::BOOL; v.b = false; i += 5; }
    else if (s.compare(i, 4, "null") == 0) { v.t = J::NUL; i += 4; }
    else { v.t = J::NUM; char* e = nullptr; v.num = strtod(s.c_str() + i, &e); i = (size_t)(e - s.c_str()); }
    return v;
}
}  // namespace mini

struct Case {
    int side = 8;
    double dx_cm = 2;
    double basin[6] = {-100, -100, 0, 100, 100, 100};
    double volume_kg = 4000;
    int frames = 600;
    double micro_cm_s = 1;
};

static std::string LoadFile(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss; ss << f.rdbuf(); return ss.str();
}

int main(int argc, char** argv) {
    std::string casePath, mode = "baseline", outPath, tracePath;
    unsigned long long watchId = 0;
    unsigned long long shuffleSeed = 0;
    double dtOverride = 0.0;
    int framesOverride = -1;
    double wallC = 2.0, wallL = 0.02;
    double tiltDeg = 0.0, bodyAccelX = 0.0, bedVelX = 0.0, shiftCm = 0.0, viscosity = -1.0;
    std::string dumpPosPath;
    for (int a = 1; a < argc; ++a) {
        std::string k = argv[a];
        if (k == "--case" && a + 1 < argc) casePath = argv[++a];
        else if (k == "--mode" && a + 1 < argc) mode = argv[++a];
        else if (k == "--out" && a + 1 < argc) outPath = argv[++a];
        else if (k == "--trace" && a + 1 < argc) tracePath = argv[++a];
        else if (k == "--watch" && a + 1 < argc) { watchId = strtoull(argv[++a], nullptr, 10); }
        else if (k == "--shuffle" && a + 1 < argc) { shuffleSeed = strtoull(argv[++a], nullptr, 10); }
        else if (k == "--dt" && a + 1 < argc) { dtOverride = atof(argv[++a]); }
        else if (k == "--frames" && a + 1 < argc) { framesOverride = atoi(argv[++a]); }
        else if (k == "--wallc" && a + 1 < argc) { wallC = atof(argv[++a]); }
        else if (k == "--walll" && a + 1 < argc) { wallL = atof(argv[++a]); }
        else if (k == "--tilt-deg" && a + 1 < argc) { tiltDeg = atof(argv[++a]); }
        else if (k == "--bodyaccel-x" && a + 1 < argc) { bodyAccelX = atof(argv[++a]); }
        else if (k == "--bedvel-x" && a + 1 < argc) { bedVelX = atof(argv[++a]); }
        else if (k == "--shift-cm" && a + 1 < argc) { shiftCm = atof(argv[++a]); }
        else if (k == "--viscosity" && a + 1 < argc) { viscosity = atof(argv[++a]); }
        else if (k == "--dump-pos" && a + 1 < argc) { dumpPosPath = argv[++a]; }
    }
    if (casePath.empty()) { std::cerr << "usage: sph_core_port --case case.json --mode baseline|fix --out out.json\n"; return 2; }
    std::string text = LoadFile(casePath);
    size_t pos = 0;
    mini::J j = mini::Parse(text, pos);
    Case c;
    c.side = (int)j.get("side", 8);
    c.dx_cm = j.get("dx_cm", 2);
    if (auto* b = j.at("basin_cm")) {
        if (b->t == mini::J::ARR && b->arr.size() == 2) {
            for (int i = 0; i < 3; ++i) { c.basin[i] = b->arr[0].arr[i].num; c.basin[3 + i] = b->arr[1].arr[i].num; }
        }
    }
    c.volume_kg = j.get("volume_kg", 4000);
    c.frames = (int)j.get("frames", 600);
    c.micro_cm_s = j.get("micro_cm_s", 1);

    sphport::Core core;
    core.Params.MicroSpeedCmS = (float)c.micro_cm_s;
    core.Boundary.Min = sphport::Vec3(c.basin[0], c.basin[1], c.basin[2]);
    core.Boundary.Max = sphport::Vec3(c.basin[3], c.basin[4], c.basin[5]);
    core.Boundary.Valid = true;
    core.bHasBoundary = true;
    core.Volume.MassKg = c.volume_kg;
    core.Volume.DensityKgM3 = 1000.f;
    core.Volume.SurfaceZCm = (float)c.basin[5];
    core.Volume.TemperatureK = 293.15;
    core.Volume.BoundsValid = true;
    core.WallShearVariant = (mode == "fix") ? 1 : (mode == "variant2" ? 2 : (mode == "variant3" ? 3 : 0));
    if (mode == "wall_dx") core.WallShearVariant = 10;
    if (mode == "wall_d") core.WallShearVariant = 11;
    const bool slowMode = (mode == "slowmode");
    const bool slowMode2 = (mode == "slowmode2");
    core.WallC = wallC; core.WallL = wallL;
    core.BodyAccelX = bodyAccelX; core.BedVelX = bedVelX;
    if (tiltDeg != 0.0) {
        const double th = tiltDeg * 3.14159265358979323846 / 180.0;
        core.GravityX = 980.0 * std::sin(th);
        core.Params.GravityCmS2 = (float)(980.0 * std::cos(th));
    }
    if (viscosity >= 0.0) core.Params.Viscosity = (float)viscosity;
    core.WatchId = watchId; core.WatchDump = watchId != 0;

    const float Dx = (float)c.dx_cm;
    const int S = c.side;
    for (int ix = 0; ix < S; ++ix)
        for (int iy = 0; iy < S; ++iy)
            for (int iz = 0; iz < S; ++iz)
                core.AddLatticeGrain(sphport::Vec3(shiftCm - 7.0 + Dx * ix, shiftCm - 7.0 + Dx * iy, Dx + Dx * iz), sphport::Vec3(), Dx);
    if (shuffleSeed != 0) {
        // deterministic permutation (xorshift) to test particle-order independence
        unsigned long long st = shuffleSeed * 6364136223846793005ULL + 1442695040888963407ULL;
        for (int i = (int)core.Particles.size() - 1; i > 0; --i) {
            st ^= st << 13; st ^= st >> 7; st ^= st << 17;
            int j = (int)(st % (unsigned long long)(i + 1));
            std::swap(core.Particles[i], core.Particles[j]);
        }
    }
    if (dtOverride > 0.0) core.Params.FixedDtS = (float)dtOverride;
    if (framesOverride > 0) c.frames = framesOverride;
    const int N0 = (int)core.Particles.size();
    double mass0 = 0, pot0 = 0;
    for (auto& p : core.Particles) {
        mass0 += p.MassKg;
        pot0 += core.PotentialJ(p);
    }

    std::ofstream trace;
    if (!tracePath.empty()) { trace.open(tracePath); trace << "frame,n,vmax_cm_s,substeps,sleep_total,volume_kg\n"; }
    int firstSleepFrame = -1, maxSub = 1;
    double maxSpeedAll = 0, peakP = 0, peakRho = 0;
    for (int f = 0; f < c.frames; ++f) {
        core.Frame = f;
        core.Step(core.Params.FixedDtS);
        // OPUS-INDEPENDENT-RD-1 "slow mode" (mode=slowmode): when every grain is already
        // below the micro-speed band, the remaining motion is the linear bed-damping mode
        // v(t)=v0*exp(-3*nu*t/H^2).  Advance that mode analytically by whole seconds of
        // simulated time instead of waiting for it frame by frame.  Energy still goes to
        // the bed ledger (TransferBedShear books it).
        if (slowMode) {
            bool allSlow = !core.Particles.empty();
            for (auto& p : core.Particles) {
                if (p.Vel.Size() >= 3.0 * c.micro_cm_s) { allSlow = false; break; }
            }
            if (allSlow) {
                for (int it = 0; it < 60; ++it) {
                    double vm = 0.0;
                    for (auto& p : core.Particles) vm = std::max(vm, p.Vel.Size());
                    if (vm < 0.5 * c.micro_cm_s) break;
                    core.TransferBedShear(2.0);
                }
            }
        }
        if (slowMode2) {
            // CLOUD-LAB-CAMPAIGN-2 admissible analytic advance:
            //   * only when EVERY remaining particle is in the linear bed-film mode
            //     (supported on the floor, |v| < 3 v_micro, no driving force along the film);
            //   * advances BOTH velocity and position by the exact solution of
            //     dv/dt = -gamma v, dx/dt = v,  gamma = 3 nu / H^2;
            //   * refuses (no-op) if any admissibility condition fails.
            bool admissible = !core.Particles.empty();
            double vmax = 0.0;
            for (auto& p : core.Particles) {
                const bool supported = (p.Vel.z == 0. && p.Pos.z <= core.Boundary.Min.z + p.RadiusCm + 1e-9);
                if (!supported) { admissible = false; break; }
                vmax = std::max(vmax, p.Vel.Size());
            }
            if (admissible && core.GravityX == 0.0 && core.BodyAccelX == 0.0 && core.BedVelX == 0.0
                && vmax < 3.0 * c.micro_cm_s) {
                // snapshot for an atomic rollback (event-horizon / clearance violation)
                const auto snapP = core.Particles;
                const double sBedLoss = core.BedLossJ, sBedWork = core.BedWorkJ, sAn = core.AnalyticS;
                const sphport::Vec3 sBedImp = core.BedImpulse, sBedMom = core.BedMoment;
                core.SlowTriggers++;
                core.BedDisplace = true;
                for (int it = 0; it < 60; ++it) {
                    double vm = 0.0;
                    for (auto& p : core.Particles) vm = std::max(vm, p.Vel.Size());
                    if (vm < 0.5 * c.micro_cm_s) break;
                    core.TransferBedShear(2.0);
                    core.AnalyticS += 2.0;
                }
                core.BedDisplace = false;
                // clearance check: the analytic displacement must not push any grain
                // into a wall (that would be an event inside the skipped window).
                bool clear = true;
                for (const auto& p : core.Particles) {
                    if (!(p.Pos.x > core.Boundary.Min.x + p.RadiusCm - 1e-9 &&
                          p.Pos.x < core.Boundary.Max.x - p.RadiusCm + 1e-9 &&
                          p.Pos.y > core.Boundary.Min.y + p.RadiusCm - 1e-9 &&
                          p.Pos.y < core.Boundary.Max.y - p.RadiusCm + 1e-9)) { clear = false; break; }
                }
                if (!clear) {
                    core.Particles = snapP; core.BedLossJ = sBedLoss; core.BedWorkJ = sBedWork;
                    core.AnalyticS = sAn; core.BedImpulse = sBedImp; core.BedMoment = sBedMom;
                    core.SlowTriggers--;  // count only accepted advances
                }
            }
        }
        maxSub = std::max(maxSub, core.LastSubsteps);
        double vmax = 0, pm = 0, rm = 0;
        for (auto& p : core.Particles) {
            vmax = std::max(vmax, p.Vel.Size());
            pm = std::max(pm, (double)p.PressurePa);
            rm = std::max(rm, (double)p.DensityKgM3);
        }
        maxSpeedAll = std::max(maxSpeedAll, vmax); peakP = std::max(peakP, pm); peakRho = std::max(peakRho, rm);
        if (firstSleepFrame < 0 && core.LedgerEntries.SleepToVolume > 0) firstSleepFrame = f;
        if (trace.is_open())
            trace << f << "," << core.Particles.size() << "," << vmax << "," << core.LastSubsteps << ","
                  << core.LedgerEntries.SleepToVolume << "," << core.Volume.MassKg << "\n";
    }
    // Residual diagnostics: why each surviving grain did not sleep.
    std::map<std::string, int> reasons;
    std::vector<std::string> detail;
    for (auto& p : core.Particles) {
        std::string r;
        if (p.CooldownFrames > 0) r = "cooldown";
        else if (!(p.EnergyJ < core.Params.SleepEnergyJ)) r = "energy_above_threshold";
        else if (!(p.Vel.Size() < core.Params.MicroSpeedCmS)) r = "speed_above_micro";
        else if (p.LowEnergyFrames < core.Params.SleepFramesRequired) r = "low_energy_frames_short";
        else r = "other";
        reasons[r]++;
        char buf[512];
        snprintf(buf, sizeof(buf),
                 "{\"id\":%llu,\"pos\":[%.6f,%.6f,%.6f],\"vel\":[%.6f,%.6f,%.6f],\"speed\":%.6f,"
                 "\"energy_J\":%.9f,\"low_energy_frames\":%d,\"cooldown\":%d,\"z_minus_radius\":%.9f,\"reason\":\"%s\"}",
                 (unsigned long long)p.Id, p.Pos.x, p.Pos.y, p.Pos.z, p.Vel.x, p.Vel.y, p.Vel.z, p.Vel.Size(),
                 (double)p.EnergyJ, p.LowEnergyFrames, p.CooldownFrames, p.Pos.z - p.RadiusCm, r.c_str());
        detail.push_back(buf);
    }
    std::ostringstream o;
    o.precision(17);
    o << "{\n";
    o << " \"mode\":\"" << mode << "\",\n";
    o << " \"side\":" << S << ",\"dx_cm\":" << c.dx_cm << ",\"frames\":" << c.frames << ",\n";
    o << " \"particles_start\":" << N0 << ",\"mass_start_kg\":" << mass0 << ",\n";
    o << " \"initial_potential_J\":" << pot0 << ",\n";
    o << " \"residual\":" << core.Particles.size() << ",\n";
    o << " \"sleep_to_volume\":" << core.LedgerEntries.SleepToVolume << ",\n";
    o << " \"sleep_mass_kg\":" << core.LedgerEntries.SleepMassKg << ",\n";
    o << " \"volume_mass_kg\":" << core.Volume.MassKg << ",\n";
    o << " \"first_sleep_frame\":" << firstSleepFrame << ",\n";
    o << " \"max_substeps\":" << maxSub << ",\n";
    o << " \"max_speed_cm_s\":" << maxSpeedAll << ",\n";
    o << " \"peak_pressure_Pa\":" << peakP << ",\"peak_density_kg_m3\":" << peakRho << ",\n";
    o << " \"refusals\":" << core.Refusals << ",\n";
    o << " \"sleep_loss_J\":" << core.SleepLossJ << ",\"sleep_loss_P\":" << core.SleepLossP << ",\"sleep_loss_L\":" << core.SleepLossL << ",\n";
    o << " \"peak_sleep_cells\":" << core.PeakSleepCells << ",\n";
    o << " \"bed_impulse_Ns\":[" << core.BedImpulse.x << "," << core.BedImpulse.y << "," << core.BedImpulse.z << "],\n";
    o << " \"wall_impulse_Ns\":[" << core.WallImpulse.x << "," << core.WallImpulse.y << "," << core.WallImpulse.z << "],\n";
    o << " \"bed_loss_J\":" << core.BedLossJ << ",\"wall_loss_J\":" << core.WallLossJ
      << ",\"wall_correction_J\":" << core.WallCorrectionJ << ",\n";
    {
        const double timedOn = c.frames * (double)core.Params.FixedDtS + core.AnalyticS;
        o << " \"bed_work_J\":" << core.BedWorkJ << ",\"slept_potential_J\":" << core.SleptPotentialJ
          << ",\"slept_kinetic_J\":" << core.SleptKineticJ << ",\n";
        o << " \"analytic_s\":" << core.AnalyticS << ",\"slow_triggers\":" << core.SlowTriggers
          << ",\"sim_time_s\":" << timedOn << ",\n";
        o << " \"gravity_x_cm_s2\":" << core.GravityX << ",\"body_accel_x\":" << core.BodyAccelX
          << ",\"bed_vel_x\":" << core.BedVelX << ",\"viscosity\":" << core.Params.Viscosity << ",\n";
    }
    {
        sphport::Vec3 psum, psum0; double ekin = 0, epot = 0;
        for (const auto& q : core.Particles) {
            psum += q.Vel * (.01 * q.MassKg);
            ekin += .00005 * q.MassKg * q.Vel.SizeSquared();
            epot += core.PotentialJ(q);
        }
        o << " \"residual_momentum_Ns\":[" << psum.x << "," << psum.y << "," << psum.z << "],\n";
        o << " \"residual_kinetic_J\":" << ekin << ",\"residual_potential_J\":" << epot << ",\n";
    }
    o << " \"sleep_loss_budget_J\":" << core.PeakSleepCells * 1e-6 << ",\"sleep_loss_budget_P\":" << core.PeakSleepCells * 1e-4
      << ",\"sleep_loss_budget_L\":" << core.PeakSleepCells * 1e-4 << ",\n";
    o << " \"residual_reasons\":{";
    bool first = true;
    for (auto& kv : reasons) { if (!first) o << ","; o << "\"" << kv.first << "\":" << kv.second; first = false; }
    o << "},\n";
    o << " \"residual_detail\":[\n";
    for (size_t i = 0; i < detail.size(); ++i) o << "  " << detail[i] << (i + 1 < detail.size() ? "," : "") << "\n";
    o << " ]\n}\n";
    if (!outPath.empty()) { std::ofstream f(outPath); f << o.str(); }
    if (!dumpPosPath.empty()) {
        std::ofstream d(dumpPosPath);
        for (auto& kv : core.SleptPos) {
            const auto& q = core.SleptVel.at(kv.first);
            d << kv.first << " " << kv.second.x << " " << kv.second.y << " " << kv.second.z << " 1 "
              << q.x << " " << q.y << " " << q.z << "\n";
        }
        for (auto& q : core.Particles) d << q.Id << " " << q.Pos.x << " " << q.Pos.y << " " << q.Pos.z << " 0 "
                                         << q.Vel.x << " " << q.Vel.y << " " << q.Vel.z << "\n";
    }
    std::cout << "mode=" << mode << " residual=" << core.Particles.size()
              << " sleep_to_volume=" << core.LedgerEntries.SleepToVolume
              << " first_sleep_frame=" << firstSleepFrame << " max_substeps=" << maxSub
              << " max_speed=" << maxSpeedAll << " refusals=" << core.Refusals << "\n";
    return 0;
}
